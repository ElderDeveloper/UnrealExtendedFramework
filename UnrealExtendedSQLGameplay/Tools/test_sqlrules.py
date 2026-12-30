"""End-to-end project contract generation, dry runs and publication checks."""
from contextlib import redirect_stderr, redirect_stdout
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import gameplay
import sqlrules as tool
from esql_source import build, manifest, parse, read_tree
from esql_studio import stage_catalog
from esql_query import private

READ = "queries/reputation_with.sql"
WRITE = "commands/earn_reputation.sql"
QUERY = """SELECT COALESCE((SELECT points FROM reputation
  WHERE player_id = :player AND guild_id = :guild), 0) AS answer;"""
COMMAND = """INSERT INTO reputation(player_id, guild_id, points)
SELECT :player, :guild, 1
WHERE :player <> '' AND EXISTS (
  SELECT 1 FROM catalog.guild WHERE guild_id = :guild
)
ON CONFLICT(player_id, guild_id) DO UPDATE
SET points = points + 1 WHERE points < 100;"""


class ProjectRules(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # Scan the actual modules once for this process.
        cls.native = gameplay.manifests()
        cls.builtins = gameplay.schema()

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve() / "guilds"
        self.root.mkdir()
        self.output = self.root.parent / "registry.json"
        self.enterContext(patch.object(gameplay, "manifests", return_value=self.native))
        self.enterContext(patch.object(gameplay, "schema", return_value=self.builtins))
        self.profile = dict(id="guilds", format=1, databases={
            "catalog": dict(storage="image", tables=["guild"]),
            "world": dict(storage="durable", tables=["reputation"])})
        self.put("profile.json", self.profile)
        self.put("schema/guild.sql", "CREATE TABLE guild(guild_id TEXT PRIMARY KEY) STRICT, WITHOUT ROWID;")
        self.put("rows/guild.rows.sql", "INSERT INTO guild VALUES('couriers');")
        self.put("schema/reputation.sql", """CREATE TABLE reputation(
            player_id TEXT NOT NULL, guild_id TEXT NOT NULL, points INTEGER NOT NULL CHECK(points BETWEEN 0 AND 100),
            PRIMARY KEY(player_id, guild_id)) STRICT, WITHOUT ROWID;""")
        self.put("seeds/reputation.rows.sql", "INSERT INTO reputation VALUES('ada','couriers',2);")
        self.put(READ, QUERY)
        self.put(WRITE, COMMAND)
        self.question = dict(query="reputation_with", label="Reputation with {guild}", owner="project",
                             missing="You need {need} with {guild}. You have {have}.",
                             callers=["rules"], bind={"player": "issuer"}, pick={"guild": "guild.guild_id"},
                             version=1, scope="*", budget=1000)
        self.action = dict(self.question, command="earn_reputation", label="Earn a point with {guild}",
                           expect_rows=1, refused_as="award_unavailable")
        del self.action["query"], self.action["missing"]
        self.rules = [self.question, self.action]

    def put(self, path, value):
        target = self.root / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(value if type(value) is str else gameplay.encode(value), encoding="utf-8")

    def run_tool(self, generate=True, replace=False):
        self.put(tool.DESCRIPTOR, dict(version=1, rules=self.rules))
        return tool.compile_rules(self.root, generate=generate, replace=replace)

    def test_project_plan(self):
        self.run_tool()
        query = dict(query="reputation_with", version=1, params={"guild": "couriers"})
        command = dict(do="rule_command", command="earn_reputation", version=1, params={"guild": "couriers"})
        condition = dict(ask="rule_scalar", key="standing", at_most=99)
        branch = {"when": condition, "then": [], "else": [command]}
        plan = dict(sql_reads={"standing": query}, do=[branch])
        data = dict(rows=[dict(id="delivery", runs_on="server", scope="forge", plan=plan)])
        report = tool.audit_project(self.root, data)
        self.assertEqual(report["uses"]["earn_reputation"], ["delivery.plan.do[0].else[0].command"])
        for target, key, value, reason in [
            (command, "version", 2, r"else\[0\].version stale"),
            (command, "params", {"player": "ada", "guild": "couriers"}, "private or unknown"),
            (command, "params", {"guild": "bad"}, "params.guild unknown catalog"),
            (query, "query", "earn_reputation", "unknown SQL query"),
            (condition, "key", "absent", "unknown SQL read"),
        ]:
            original = target[key]
            target[key] = value
            with self.subTest(reason=reason), self.assertRaisesRegex(ValueError, reason):
                tool.audit_project(self.root, data)
            target[key] = original

    def test_guild(self):
        question = tool.draft(self.root, READ, "Reputation with {guild}")
        self.assertEqual(question["answer"], "int64")
        self.assertEqual(question["bind"], {"player": "issuer"})
        self.assertEqual(question["pick"], {"guild": None})
        self.assertIsNone(question["scope"])
        self.assertIsNone(tool.draft(self.root, WRITE, "Award")["expect_rows"])
        registry = self.run_tool()
        self.assertEqual(self.run_tool(False), registry)
        self.assertEqual(registry["rules"][0]["choices"], {"guild": ["couriers"]})
        self.assertEqual(registry["rules"][0]["parameters"], {"guild": "text", "player": "text"})
        self.assertEqual(registry["rules"][1]["reads"], ["guild", "reputation"])
        self.assertEqual(registry["rules"][1]["writes"], ["reputation"])
        files = read_tree(self.root)
        query = parse(files["queries/reputation_with.contract.json"])
        self.assertEqual(query["columns"], [{"id": "out_answer", "alias": "answer", "type": "int64"}])
        self.assertEqual(query["runs_on"], "server")
        self.assertEqual(registry["rules"][0]["gameplay_source"], query["gameplay_source"])
        cmd = parse(files["commands/earn_reputation.contract.json"])
        self.assertEqual(cmd["expect_rows"], [1])
        self.assertEqual(cmd["refused_as"], ["award_unavailable"])
        self.assertEqual(cmd["budget"], {"max_rows": 1, "max_steps": 1000, "class": "command"})
        built = build(files)
        with private(built.image, built.ddl, files, self.profile) as db:
            who = dict(player="ada", guild="couriers")
            self.assertEqual(db.execute(QUERY, who).fetchone(), (2,))
            self.assertEqual(db.execute(COMMAND, who).rowcount, 1)
            self.assertEqual(db.execute(QUERY, who).fetchone(), (3,))
            db.execute("UPDATE reputation SET points=100")
            self.assertEqual(db.execute(COMMAND, who).rowcount, 0)
            self.assertEqual(db.execute(COMMAND, dict(who, guild="unlisted")).rowcount, 0)
            self.assertEqual(db.execute(QUERY, dict(who, player="other")).fetchone(), (0,))

    def test_metadata_errors(self):
        for n, k, v, why in [
            (0, "owner", "unknown", "owner"), (0, "callers", ["quests"], "callers"),
            (0, "callers", ["rules", "rules"], "callers"), (1, "scope", "bad.scope", "Invalid SQL id"),
            (0, "version", True, "version"), (0, "budget", 60001, "budget"),
            (0, "budget", 1, "step budget"), (1, "bind", {}, "issuer"),
            (0, "pick", {"guild": "reputation.guild_id"}, "catalog TEXT"),
            (0, "pick", {"guild": "guild.typo"}, "catalog TEXT"),
            (0, "pick", {"player": "guild.guild_id"}, "bindings are private"),
            (0, "pick", {}, "pick.guild"), (1, "label", "{player}", "private placeholder"),
            (0, "missing", "{amount}", "private placeholder"), (0, "answer", "text", "answer"),
            (0, "types", {"guild": "int64"}, "conflicts"), (0, "types", {"typo": "text"}, "unknown field"),
            (0, "default", {"guild": "couriers"}, "unknown field"),
            (1, "expect_rows", 0, "expect_rows"), (1, "expect_rows", True, "expect_rows"),
            (0, "fixture", {"guild": "typo"}, "fixture.guild"),
            (0, "fixture", {"extra": 1}, "fixture.extra"), (1, "runs_on", "client", "unknown field")]:
            before = self.rules[n]
            self.rules[n] = dict(before, **{k: v})
            with self.subTest(field=k, value=v), self.assertRaisesRegex(ValueError, why):
                self.run_tool()
            self.rules[n] = before
            self.assertFalse(list(self.root.glob("*/*.contract.json")))

    def test_checked_refusal(self):
        self.put("seeds/reputation.rows.sql", "INSERT INTO reputation VALUES('ada','couriers',100);")
        self.action["fixture"] = {"player": "ada"}
        with self.assertRaisesRegex(ValueError, "award_unavailable"):
            self.run_tool()
        self.assertFalse((self.root / "queries/reputation_with.contract.json").exists())

    def test_ambiguous_scalar(self):
        self.put(READ, "SELECT :delta + length(:player) AS answer; -- :guild\n")
        self.question["pick"] = {}
        self.question["label"] = "Amount"
        del self.question["missing"]
        self.assertIsNone(tool.draft(self.root, READ, "Amount")["answer"])
        with self.assertRaisesRegex(ValueError, "types.delta"):
            self.run_tool()
        self.question["types"] = {"delta": "int64"}
        with self.assertRaisesRegex(ValueError, "answer"):
            self.run_tool()
        self.question["answer"] = "text"
        with self.assertRaisesRegex(ValueError, "Expected text for answer"):
            self.run_tool()
        self.question["answer"] = "int64"
        self.assertEqual(self.run_tool()["rules"][0]["parameters"], {"player": "text", "delta": "int64"})

    def test_review_bump(self):
        self.question["answer"] = "int64"
        self.run_tool()
        self.put(READ, QUERY.replace("), 0)", "), 1)"))
        with self.assertRaisesRegex(ValueError, "stale"):
            self.run_tool(False)
        with self.assertRaisesRegex(ValueError, "higher version"):
            self.run_tool(replace=True)
        self.question.update(version=2, answer="int64")
        with self.assertRaisesRegex(ValueError, "--replace"):
            self.run_tool()
        self.assertEqual(self.run_tool(replace=True)["rules"][0]["version"], 2)
        spec = self.root / "commands/earn_reputation.contract.json"
        modified = parse(spec.read_bytes())
        modified["expect_rows"] = [0]
        self.put(spec, modified)
        with self.assertRaisesRegex(ValueError, "stale"):
            self.run_tool(False)

    def test_registry_size(self):
        for index in range(255):
            name = f"rating_{index}"
            self.rules.append(dict(self.question, query=name))
            self.put(f"queries/{name}.sql", QUERY)
        self.assertEqual(len(self.run_tool()["rules"]), 257)
        self.rules.extend([self.question] * (1025 - len(self.rules)))
        with self.assertRaisesRegex(ValueError, "1..1024 entries"):
            self.run_tool()

    def test_registry(self):
        self.run_tool()
        with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()) as errors:
            verify = ["check", str(self.root), "--registry", str(self.output)]
            self.assertEqual(tool.main(["build", str(self.root), "--out", str(self.output)]), 0)
            self.assertEqual(tool.main(verify), 0)
            self.put("rows/guild.rows.sql", "INSERT INTO guild VALUES('couriers'); INSERT INTO guild VALUES('farmers');")
            self.assertEqual(tool.main(verify), 1)
            self.assertIn("Missing or stale", errors.getvalue())
            previous = parse(self.output.read_bytes())
            latest = self.run_tool(True, True)
            self.assertNotEqual(previous["rules"][0]["gameplay_source"], latest["rules"][0]["gameplay_source"])
            self.assertEqual(tool.main(verify), 1)
            self.assertIn("Registry differs", errors.getvalue())
            self.put("rows/guild.rows.sql", "INSERT INTO guild VALUES('farmers');")
            removed = self.run_tool(True, True)
            self.assertEqual(removed["rules"][0]["choices"], {"guild": ["farmers"]})
            self.assertNotEqual(removed["rules"][0]["gameplay_source"], latest["rules"][0]["gameplay_source"])
            self.assertEqual(tool.main(["build", str(self.root), "--out", str(self.root / "profile.json")]), 1)

    def test_sql_validation(self):
        self.question["answer"] = "int64"
        for sql, reason in [
                ("SELECT :player AS answer; SELECT 1;", "one named"),
                ("SELECT random()+length(:player) AS answer;", "Unsupported SQL"),
                ("DELETE FROM reputation WHERE player_id=:player;", "mode"),
                (QUERY.replace("AS answer", "AS wrong"), "aliases"),
                (QUERY.replace("reputation", "misspelled"), "no such table")]:
            self.put(READ, sql)
            with self.subTest(sql=sql), self.assertRaisesRegex(ValueError, reason):
                self.run_tool()

    def test_scope(self):
        self.put(READ, "SELECT length(:scope) + length(:player) AS answer;")
        self.question.update(bind={"player": "issuer", "scope": "scope"}, pick={}, scope="town",
                             label="Scoped amount", answer="int64", fixture={"scope": "island"})
        del self.question["missing"]
        with self.assertRaisesRegex(ValueError, "wrong scope"):
            self.run_tool()
        self.question["fixture"]["scope"] = "town"
        self.assertEqual(self.run_tool()["rules"][0]["scope"], "town")

    def test_duplicate_provider(self):
        self.rules.append(self.question)
        with self.assertRaisesRegex(ValueError, r"rules\[2\].*Duplicate"):
            self.run_tool()
        self.rules[2] = dict(self.question, query="rule_emit")
        with self.assertRaisesRegex(ValueError, "native operation"):
            self.run_tool()

    def project_profile(self):
        gameplay_files = gameplay.compose(["quests"], "guilds")
        profile = parse(gameplay_files.pop("profile.json"))
        for db in ("catalog", "world"):
            profile["databases"][db]["tables"].extend(self.profile["databases"][db]["tables"])
        self.put("profile.json", profile)
        for path, contents in gameplay_files.items():
            if not path.startswith("features/"):
                self.put(path, contents)
        self.question["callers"].append("quests")

    def test_extended_bundle(self):
        self.project_profile()
        registry = self.run_tool()
        self.assertEqual(registry["rules"][0]["callers"], ["rules", "quests"])
        files = read_tree(self.root)
        revision = manifest(files)["revision"]
        destination = self.root.parent / "Content"
        deployed = stage_catalog(self.root, destination, revision)
        generation = Path(deployed["directory"]) / deployed["generation"]
        ddl = (generation / "World.sql").read_text()
        self.assertIn("CREATE TABLE reputation", ddl)
        self.assertIn("CREATE TABLE rule_scope", ddl)
        specs = {parse(p.read_bytes())["id"] for p in generation.glob("binding_*.contract.json")}
        self.assertEqual(specs, {"reputation_with", "earn_reputation"} | gameplay.queries().keys())
        image = (generation / "Catalog.db").read_bytes()
        with private(image, ddl, files, parse(files["profile.json"])) as db:
            self.assertEqual(db.execute("SELECT guild_id FROM catalog.guild").fetchone(), ("couriers",))
            self.assertEqual(db.execute("SELECT id FROM catalog.rule_feature ORDER BY id").fetchall(), [("quests",), ("rules",)])
            params = dict(player="ada", guild="couriers")
            self.assertEqual(db.execute(COMMAND, params).rowcount, 1)
            self.assertEqual(db.execute(QUERY, params).fetchone(), (1,))
        self.assertFalse(stage_catalog(self.root, destination, revision)["changed"])

    def test_duplicate_table_writer(self):
        self.project_profile()
        self.rules.append(dict(self.action, command="another", owner="quests"))
        self.put("commands/another.sql", COMMAND)
        with self.assertRaisesRegex(ValueError, "Table reputation already owned by project"):
            self.run_tool()

    def test_gameplay_table_protected(self):
        self.project_profile()
        self.put(READ, "SELECT COUNT(*) AS answer FROM rule_record WHERE scope = :player;")
        with self.assertRaisesRegex(ValueError, "private gameplay tables"):
            self.run_tool()

    def test_oversized_catalog(self):
        self.put("rows/guild.rows.sql", "".join(f"INSERT INTO guild VALUES('a{i}');\n" for i in range(4097)))
        with self.assertRaisesRegex(ValueError, "4096 choices"):
            self.run_tool()


if __name__ == "__main__":
    unittest.main()
