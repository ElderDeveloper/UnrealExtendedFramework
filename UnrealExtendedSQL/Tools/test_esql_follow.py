"""Queries, views, commands and scripts after a table or column got another name. Each case names the exact text that must come out."""
import json
import sqlite3
import unittest

from esql_follow import places, rename, users
from esql_source import build, cell, parse
from esql_testing import Project, project_files


def contract(identity, *columns, parameters=(), write=False):
    pins = lambda kind, items: [dict(id=f"{kind}_{n:02}", type="text", **{("alias" if kind == "out" else "name"): item}) for n, item in enumerate(items, 1)]
    return json.dumps(dict(id=identity, version=1, mode="write" if write else "read", parameters=pins("in", parameters),
                           **(dict(columns=pins("out", columns), cardinality="many") if columns else {}), **(dict(expect_rows=[1]) if write else {})))


class Texts(unittest.TestCase):
    def check(self, before, after, table="mission", columns=None, new_table="", path="queries/case.sql", unused=()):
        files = dict(project_files(), **{path: before + ";\n"})
        if path.startswith(("queries/", "commands/")):
            files[path[:-4] + ".contract.json"] = "{}"
        result = rename(files, table, columns if columns is not None else {} if new_table else dict(reward="credits"), new_table, unused)
        self.assertEqual(result.get(path, files[path]), after + ";\n")

    def test_only_the_words_that_mean_the_column_change(self):
        for before, after in [
                ("SELECT m.reward AS r FROM mission m", "SELECT m.credits AS r FROM mission m"),
                ("SELECT id, reward FROM mission", "SELECT id, credits AS reward FROM mission"),
                ('SELECT "reward" FROM mission WHERE "mission"."reward" > 1', 'SELECT "credits" AS "reward" FROM mission WHERE "mission"."credits" > 1'),
                ("SELECT [reward], `reward` + 1 AS n FROM mission", "SELECT [credits] AS [reward], `credits` + 1 AS n FROM mission"),
                ("SELECT max(reward, 1) AS reward FROM mission ORDER BY reward", "SELECT max(credits, 1) AS reward FROM mission ORDER BY reward"),
                ("SELECT m.reward AS reward FROM mission m ORDER BY reward", "SELECT m.credits AS reward FROM mission m ORDER BY reward"),
                ("SELECT 'reward' AS a, /* reward */ id FROM mission -- reward\nWHERE reward = :reward",
                 "SELECT 'reward' AS a, /* reward */ id FROM mission -- reward\nWHERE credits = :reward"),
                ("SELECT x.reward FROM (SELECT reward FROM mission) AS x", "SELECT x.reward FROM (SELECT credits AS reward FROM mission) AS x"),
                ("WITH best AS (SELECT id, reward FROM mission) SELECT id, best.reward FROM best",
                 "WITH best AS (SELECT id, credits AS reward FROM mission) SELECT id, best.reward FROM best"),
                ("SELECT region, SUM(reward) AS total FROM mission GROUP BY region HAVING SUM(reward) > 5",
                 "SELECT region, SUM(credits) AS total FROM mission GROUP BY region HAVING SUM(credits) > 5"),
                ("SELECT m.reward reward, 1 reward2 FROM mission m WHERE reward > 1", "SELECT m.credits reward, 1 reward2 FROM mission m WHERE credits > 1"),
                ("SELECT reward - 1 AS reward FROM mission ORDER BY reward + 1", "SELECT credits - 1 AS reward FROM mission ORDER BY credits + 1"),
                ("SELECT REWARD FROM Mission", "SELECT credits AS REWARD FROM Mission"),
                ("SELECT id FROM mission ORDER BY CASE WHEN reward > 1 THEN 1 END", "SELECT id FROM mission ORDER BY CASE WHEN credits > 1 THEN 1 END"),
                ("SELECT DISTINCT reward FROM mission UNION SELECT reward FROM mission", "SELECT DISTINCT credits AS reward FROM mission UNION SELECT credits AS reward FROM mission")]:
            with self.subTest(before=before):
                self.check(before, after)

    def test_the_same_name_in_another_table_stays(self):
        self.check("SELECT m.id, r.id AS other FROM mission m JOIN region r ON r.id = m.region", "SELECT m.code AS id, r.id AS other FROM mission m JOIN region r ON r.id = m.region",
                   columns=dict(id="code"))
        self.check("SELECT id FROM region", "SELECT id FROM region", columns=dict(id="code"))
        self.check("SELECT title FROM mission WHERE EXISTS (SELECT 1 FROM region WHERE region.id = mission.region AND region.name > '')",
                   "SELECT title FROM mission WHERE EXISTS (SELECT 1 FROM region WHERE region.id = mission.place AND region.name > '')", columns=dict(region="place"))

    def test_a_reserved_word_is_quoted(self):
        self.check("SELECT m.reward AS r FROM mission m WHERE reward > 1", 'SELECT m."order" AS r FROM mission m WHERE "order" > 1', columns=dict(reward="order"))

    def test_two_columns_change_their_names(self):
        swap = dict(id="title", title="id")
        self.check("SELECT id, title FROM mission", "SELECT title AS id, id AS title FROM mission", columns=swap)
        self.check("SELECT m.reward AS a, m.weight AS b, m.level AS c FROM mission m", "SELECT m.weight AS a, m.level AS b, m.reward AS c FROM mission m",
                   columns=dict(reward="weight", weight="level", level="reward"))
        self.check("SELECT m.reward AS a FROM mission m", "SELECT m.weight AS a FROM mission m", columns=dict(reward="weight"), unused=("weight",))

    def test_a_table_gets_another_name(self):
        for before, after in [
                ("SELECT mission.id AS a FROM mission", "SELECT quest.id AS a FROM quest"),
                ("SELECT mission.id AS mission FROM mission", "SELECT quest.id AS mission FROM quest"),
                ('SELECT id FROM "catalog"."mission" AS mission WHERE mission.id > 1', 'SELECT id FROM "catalog"."quest" AS mission WHERE mission.id > 1'),
                ("SELECT m.id FROM catalog.mission m, mission", "SELECT m.id FROM catalog.quest m, quest"),
                ("WITH mission AS (SELECT * FROM catalog.mission) SELECT id FROM mission", "WITH mission AS (SELECT * FROM catalog.quest) SELECT id FROM mission")]:
            with self.subTest(before=before):
                self.check(before, after, new_table="quest")
        self.check("INSERT INTO log(event, text) VALUES (1, 'log')", "INSERT INTO journal(event, text) VALUES (1, 'log')", "log", new_table="journal", path="commands/note.sql")

    def test_commands_follow(self):
        for before, after in [
                ("INSERT INTO crew(id, wins) VALUES (:id, 1) ON CONFLICT(id) DO UPDATE SET wins = wins + excluded.wins",
                 "INSERT INTO crew(id, won) VALUES (:id, 1) ON CONFLICT(id) DO UPDATE SET won = won + excluded.won"),
                ("UPDATE main.crew SET wins = :wins WHERE id = :id RETURNING wins", "UPDATE main.crew SET won = :wins WHERE id = :id RETURNING won AS wins"),
                ("DELETE FROM crew WHERE wins = 0", "DELETE FROM crew WHERE won = 0")]:
            with self.subTest(before=before):
                self.check(before, after, "crew", dict(wins="won"), path="commands/case.sql")

    def test_views_keep_their_columns_and_their_readers(self):
        files = dict(project_files(), **{"views/a_pay.sql": "-- reward\nCREATE VIEW pay AS SELECT id, reward FROM mission;\nCREATE INDEX by_pay ON mission(reward);\n",
                                         "views/b_top.sql": "CREATE VIEW top AS SELECT id, reward FROM pay WHERE reward > 90;\n",
                                         "queries/pay.sql": "SELECT reward FROM top;\n", "queries/pay.contract.json": contract("pay", "reward")})
        result = rename(files, "mission", dict(reward="credits"))
        self.assertEqual(result["views/a_pay.sql"], "-- reward\nCREATE VIEW pay AS SELECT id, credits AS reward FROM mission;\nCREATE INDEX by_pay ON mission(credits);\n")
        self.assertEqual(set(result), {"views/a_pay.sql", "queries/rewards.sql"})
        self.assertEqual(users(files, "mission", ["reward", "level"]), dict(reward=["queries/pay.sql", "queries/rewards.sql", "views/a_pay.sql", "views/b_top.sql"]))

    def test_a_text_that_cannot_follow_is_named(self):
        for path, text in [("queries/case.sql", "SELECT pilot.name FROM pilot JOIN progress ON pilot.id = progress.pilot_id JOIN log USING (pilot_id)"),
                           ("views/case.sql", "CREATE VIEW v AS SELECT 1 AS a;\nCREATE TRIGGER t INSTEAD OF INSERT ON v BEGIN DELETE FROM mission WHERE reward = 1; END")]:
            files = dict(project_files(), **{path: text + ";\n", "queries/case.contract.json": "{}"})
            table, columns = ("log", dict(pilot_id="who")) if path.startswith("queries") else ("mission", dict(reward="credits"))
            with self.subTest(path=path), self.assertRaisesRegex(ValueError, f"is used by {path} in a way that the editor cannot rewrite"):
                rename(files, table, columns)

    def test_groups_of_words(self):
        self.assertEqual([group for _, group, _ in places("SELECT a.x, main.t.x, x, x(1), x.y AS x FROM t", "x", False)[1]], ["a", "t", "select 0"])
        self.assertEqual([group for _, group, _ in places("SELECT t.a FROM main.t JOIN t", "t", True)[1]], ["owner", "db main", ""])


class Drafts(Project):
    def files(self):
        files = project_files()
        files["queries/stars.sql"] = "SELECT mission_id, SUM(stars) AS stars FROM progress GROUP BY mission_id;\n"
        files["queries/stars.contract.json"] = contract("stars", "mission_id", "stars").replace('"alias": "stars"', '"alias": "stars", "x": 0').replace(', "x": 0', "")
        files["commands/win.sql"] = "UPDATE crew SET wins = wins + 1 WHERE id = :crew;\n"
        files["commands/win.contract.json"] = contract("win", parameters=("crew",), write=True)
        return files

    def visual(self):
        design = dict(id="top", table="mission", join=dict(table="progress", kind="LEFT", pairs=[dict(left="id", right="mission_id")]),
                      columns=[dict(id="out_01", column="title", alias="title"), dict(id="out_02", column="stars", alias="stars", side="right")],
                      filters=[dict(id="in_01", column="reward", op=">=", name="least")])
        reply = self.call("visual_compile", design=design)
        self.call("visual_save", design=design, expected_revision=reply["revision"], visual_revision=reply["revision"])

    def renamed(self, table, new_table="", **columns):
        design = self.design(table)
        swap = lambda c: columns.get(c, c)
        for column in design["columns"]:
            column["name"] = swap(column["name"])
        design.update(table=new_table or table, keys=[swap(k) for k in design["keys"]],
                      references=[dict(r, columns=[swap(c) for c in r["columns"]]) for r in design["references"]])
        return dict(design=design, source=table, renames={new: old for old, new in columns.items()})

    def text(self, path):
        return self.call("file_read", paths=[path])["files"][path]

    def test_a_renamed_column_takes_every_kind_of_file_along(self):
        self.visual()
        change = self.renamed("mission", reward="credits", title="name")
        plan = self.call("schema_preview", **change)
        self.assertEqual(plan["report"], ["title → name", "reward → credits", "Update queries/rewards.sql, queries/top.sql, views/board.sql", "3 rows · id · 1 incoming relationships"])
        self.call("schema_apply", expected_revision=plan["revision"], **change)
        self.change(dict(table="extra", columns=[dict(name="id", type="TEXT")], keys=["id"], references=[]))
        self.assertEqual(self.call("changes")["changes"], dict(rows=0, schema=2, files=4, total=6), "A new table hides the other files")
        self.assertEqual(self.text("queries/rewards.sql"), "SELECT id, credits AS reward FROM catalog.mission WHERE credits >= :least ORDER BY id;\n")
        self.assertIn("m.name AS title", self.text("views/board.sql"))
        self.assertIn('a."credits" >= :least', self.text("queries/top.sql"))
        visual = parse(self.text("queries/top.contract.json"))["visual"]
        self.assertEqual((visual["columns"][0]["column"], visual["columns"][0]["alias"], visual["filters"][0]["column"]), ("name", "title", "credits"))
        self.assertEqual(self.call("overview")["problem"], "")
        files = self.publish()
        self.assertEqual(parse(files["queries/top.contract.json"])["columns"][0]["type"], "text")
        self.call("change_revert", id="schema:mission") if self.call("changes")["schema"] else None

    def test_one_undo_takes_all_of_it_back(self):
        change = self.renamed("mission", new_table="quest", reward="credits")
        plan = self.call("schema_preview", **change)
        self.call("schema_apply", expected_revision=plan["revision"], **change)
        self.assertIn("FROM catalog.quest", self.text("queries/rewards.sql"))
        self.call("undo")
        self.assertEqual(self.call("preview")["files"], [])
        self.call("redo")
        self.assertIn("FROM quest m", self.text("views/board.sql"))
        self.assertEqual(parse(self.publish()["profile.json"])["resident"][0], dict(table="catalog.quest"))

    def test_world_tables_commands_and_lists(self):
        change = self.renamed("progress", mission_id="quest_id")
        plan = self.call("schema_preview", **change)
        self.call("schema_apply", expected_revision=plan["revision"], **change)
        self.assertEqual(self.text("queries/stars.sql"), "SELECT quest_id AS mission_id, SUM(stars) AS stars FROM progress GROUP BY quest_id;\n")
        change = self.renamed("crew", new_table="team", wins="won")
        plan = self.call("schema_preview", **change)
        self.call("schema_apply", expected_revision=plan["revision"], **change)
        self.assertEqual(self.text("commands/win.sql"), "UPDATE team SET won = won + 1 WHERE id = :crew;\n")
        self.assertEqual(parse(self.publish()["profile.json"])["resident"][1], dict(table="world.progress", lists=["quest_id"]))

    def test_a_used_column_stays(self):
        design = self.design("mission")
        design["columns"] = [c for c in design["columns"] if c["name"] != "reward"]
        self.refuse("mission.reward is used by queries/rewards.sql. Take it out of these files first", "schema_preview", design=design, drops=["reward"])
        info = self.call("schema_info", table="mission", uses=True)
        self.assertEqual(info["uses"], dict(id=["queries/rewards.sql", "views/board.sql"], title=["views/board.sql"], region=["views/board.sql"], reward=["queries/rewards.sql"]))
        self.assertEqual(info["used_by"], ["queries/rewards.sql", "views/board.sql"])
        self.assertEqual(info["clauses"]["reward"], 'INTEGER NOT NULL DEFAULT (0) CHECK ("reward" >= 0)')
        self.assertNotIn("uses", self.call("schema_info", table="mission"))

    def test_a_new_column_can_take_the_name_of_a_dropped_one(self):
        design = self.design("mission")
        design["columns"] = [c for c in design["columns"] if c["name"] != "level"] + [dict(name="level", type="INTEGER", default=cell(7))]
        plan = self.call("schema_preview", design=design, source="mission", drops=["level"])
        self.assertIn("Add level · INTEGER", plan["report"])
        self.assertEqual(plan["risks"], ["Drop mission.level and its stored values"])
        self.call("schema_apply", design=design, source="mission", drops=["level"], expected_revision=plan["revision"])
        self.assertEqual({row[-1] for row in self.table("mission")}, {"7"})
        design = self.design("mission")
        design["columns"] = [dict(c, name="level") if c["name"] == "weight" else c for c in design["columns"] if c["name"] != "level"]
        plan = self.call("schema_preview", design=design, source="mission", renames=dict(level="weight"), drops=["level"])
        self.assertIn("weight → level", plan["report"])

    def test_pins_of_blueprints_keep_their_type(self):
        self.visual()
        for column, facts, reason in [("title", dict(not_null=False), "pin title as text, and this change makes it optional text"),
                                      ("reward", dict(type="TEXT", default=cell("0"), min=None), "pin least as int64, and this change makes it text")]:
            design = self.design("mission")
            design["columns"] = [dict(c, **facts) if c["name"] == column else c for c in design["columns"]]
            with self.subTest(column=column):
                self.refuse(reason, "schema_preview", design=design, convert=[column])
        self.call("file_save", files=[dict(path=f"queries/top{end}", text=None) for end in (".sql", ".contract.json")])
        design = self.design("mission")
        design["columns"] = [dict(c, type="TEXT", default=cell("0"), min=None) if c["name"] == "reward" else c for c in design["columns"]]
        self.assertEqual(self.call("schema_preview", design=design, convert=["reward"])["risks"],
                         ["Convert reward from INTEGER to TEXT", "Check queries/rewards.sql, which use reward"])

    def test_refusals_name_their_place(self):
        base = self.design("mission")

        def changed(name, **facts):
            return dict(design=dict(base, columns=[dict(c, **facts) if c["name"] == name else c for c in base["columns"]]))
        new = lambda **facts: dict(source="", design=dict(dict(table="fresh", columns=[dict(name="id", type="TEXT")], keys=["id"]), **facts))
        for reason, request in [
                ("Use a lower_case table name", new(table="Fresh")), ("Use a lower_case table name", new(table="")), ("Use a lower_case table name", new(table="sqlite_a")),
                ("mission already exists. Choose another name", new(table="mission")), ("board already exists", new(table="board")), ("win already exists", new(table="win")),
                ("fresh needs a primary key", new(keys=[])), ("Two columns have the name id", new(columns=[dict(name="id", type="TEXT")] * 2)),
                ("Column 2 needs a lower_case name", new(columns=[dict(name="id", type="TEXT"), dict(name="", type="TEXT")])),
                ("Use TEXT or INTEGER for the primary key id", new(columns=[dict(name="id", type="JSON")])),
                ("The default of reward is no INTEGER value", changed("reward", default=dict(type="integer", value="x"))),
                ("The default of goals is no JSON value", changed("goals", default=cell("{x"))),
                ("The minimum low of reward is no INTEGER value", changed("reward", min="low")),
                ("The minimum of reward is above its maximum", changed("reward", min="5", max="1")),
                ("The choice x of reward is no INTEGER value", changed("reward", choices=["1", "x"])),
                ("Row 1 of mission: reward must be at most 100", changed("reward", max="100")),
                ("Two rows of mission have the same region: dusk", changed("region", unique=True, indexed=False)),
                ("mission.level refers to a missing row of region: Easy", dict(design=dict(base, references=[dict(columns=["level"], table="region", target=["id"])]))),
                ("mission.region refers to region.id. Keep it a key or unique", dict(design=dict(table="region", keys=["name"], references=[], columns=[
                    dict(name="id", type="TEXT", not_null=True), dict(name="name", type="TEXT")]))),
                ("mission.reward must use TEXT to refer to region.id", dict(design=dict(base, references=[dict(columns=["reward"], table="region", target=["id"])])))]:
            with self.subTest(reason=reason):
                self.refuse(reason, "schema_preview", **request)

    def test_a_visual_query_of_three_tables_follows(self):
        design = dict(id="chain", table="progress", node="Chain", row="FChain", version=1, filters=[], order=[],
                      columns=[dict(id="out_01", side="left", column="stars", alias="stars"), dict(id="out_02", side="right", column="title", alias="title"),
                               dict(id="out_03", side="c", column="name", alias="region")],
                      join=dict(table="mission", kind="INNER", pairs=[dict(left="mission_id", right="id")]),
                      joins=[{"side": "c", "from": "right", "table": "region", "kind": "LEFT", "pairs": [dict(left="region", right="id")]}])
        made = self.call("visual_compile", design=design)
        self.call("visual_save", design=design, expected_revision=made["revision"], visual_revision=made["revision"])
        self.change(self.renamed("region", id="code", name="label")["design"], source="region", renames=dict(code="id", label="name"))
        self.change(self.renamed("mission", region="place")["design"], source="mission", renames=dict(place="region"))
        text, graph = self.text("queries/chain.sql"), json.loads(self.text("queries/chain.contract.json"))["visual"]
        self.assertIn('AS c\n  ON b."place" = c."code"', text)
        self.assertIn('c."label" AS "region"', text)
        self.assertEqual(graph["joins"][0]["pairs"], [dict(left="place", right="code")])

    def test_a_published_query_opens_after_its_table_got_a_new_name(self):
        """Queries compares a graph with the published one, whose names are gone now."""
        self.visual()
        self.call("sync", expected_revision=self.call("preview")["revision"])
        self.change(self.renamed("mission", "quest", reward="credits")["design"], source="mission", renames=dict(credits="reward"))
        path = "queries/top"
        contract = self.text(path + ".contract.json")
        graph = json.loads(contract)["visual"]
        self.assertEqual(graph["table"], "quest")
        self.assertEqual(self.call("query_preview", design=graph)["problem"], "")
        opened = dict(sql=self.text(path + ".sql"), contract=contract)
        graph["columns"] = [dict(c, column="credits") if c["column"] == "title" else c for c in graph["columns"]]
        self.refuse("changed type or nullability", "query_save", id="top", design=graph, opened=opened)

    def test_conditions_of_a_table_follow(self):
        design = self.design("mission")
        design["checks"] = ["length(title) > 0", "reward <> 13 OR \"level\" = 'reward'", "title <> region"]
        self.change(design)
        change = self.renamed("mission", title="order", level="title")
        change["design"]["columns"] = [c for c in change["design"]["columns"] if c["name"] != "region"]
        change["design"]["references"] = []
        self.call("file_save", path="views/board.sql", text=None)
        plan = self.call("schema_preview", drops=["region"], **change)
        self.assertEqual(plan["risks"], ["Drop mission.region and its stored values", "Drop the check title <> region"])
        self.assertIn("CHECK (length(\"order\") > 0),\n    CHECK (reward <> 13 OR \"title\" = 'reward')\n", plan["sql"])
        self.call("schema_apply", drops=["region"], expected_revision=plan["revision"], **change)
        self.assertEqual(self.design("mission")["checks"], ['length("order") > 0', "reward <> 13 OR \"title\" = 'reward'"])
        twin = dict(self.design("mission"), table="twin")
        self.assertEqual(self.change(twin, copy="mission")["risks"], [])
        self.assertEqual(len(self.design("twin")["checks"]), 2)

    def test_exports_of_one_table(self):
        for what, path, name in (("table_sql", "schema/mission.generated.sql", "a.sql"), ("table_rows", "rows/mission.rows.sql", "b.sql")):
            reply = self.call("export_file", what=what, table="mission", path=str(self.root / name))
            self.assertEqual((self.root / name).read_bytes(), (self.src / path).read_bytes())
            self.assertGreater(reply["size"], 100)
        self.refuse("Unknown table", "export_file", what="table_sql", table="nothing", path=str(self.root / "c.sql"))
        links = {t["name"]: t["references"] for t in self.call("overview")["tables"]}
        self.assertEqual(links["progress"], [dict(columns=["pilot_id"], table="pilot", target=["id"]), dict(columns=["mission_id"], table="mission", target=["id"])])


if __name__ == "__main__":
    unittest.main()
