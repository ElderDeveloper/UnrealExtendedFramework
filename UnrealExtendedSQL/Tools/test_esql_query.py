"""Named-query parity, isolated command rehearsal and fixture-based budget checks."""
from contextlib import closing
from copy import deepcopy
import re
import sqlite3
import unittest

from esql_publish import DRAFT
from esql_query import measure
from esql_source import COMMON_FUNCTIONS, READ_FUNCTIONS, cell, compile_tree, encoded, parse, read_tree
from test_esql import TOOLS, Workspace as _Fixture


def fixture(indexed=False):
    """50,000 records, 500 equally populated parties, deterministic key order."""
    profile = dict(format=1, id="benchmark", sizes={"world.score": {"expect": 50000}}, databases={
        "catalog": dict(storage="image", tables=["season"]),
        "world": dict(storage="memory", tables=["score"], attach=["catalog"]),
    })
    schema = "CREATE TABLE score(id INTEGER PRIMARY KEY, party INTEGER NOT NULL, points INTEGER NOT NULL) STRICT;"
    if indexed:
        schema += "\nCREATE INDEX score_party ON score(party);"
    spec = dict(id="leaderboard", version=1, mode="read", cardinality="many",
                parameters=[dict(id="in_01", name="target", type="int64")],
                columns=[dict(id="out_01", alias="id", type="int64"), dict(id="out_02", alias="points", type="int64")],
                budget={"class": "frame", "max_rows": 100, "max_steps": 1500, "fixtures": [dict(target=cell(17))]})
    return {
        "profile.json": encoded(profile).decode(),
        "schema/season.sql": "CREATE TABLE season(id TEXT NOT NULL PRIMARY KEY) STRICT;",
        "schema/score.sql": schema,
        "seeds/benchmark.sql": """WITH RECURSIVE seq(n) AS (
            SELECT 1 UNION ALL SELECT n+1 FROM seq WHERE n<50000
        ) INSERT INTO score SELECT n, n%500, (n*37)%4096 FROM seq;""",
        "queries/leaderboard.sql": "SELECT id, points FROM score WHERE party=:target ORDER BY id;",
        "queries/leaderboard.contract.json": encoded(spec).decode(),
    }


class QueryWorkbench(unittest.TestCase):
    setUp = _Fixture.setUp
    call = _Fixture.call
    edit = _Fixture.edit

    def test_preview_caps_keep_counts_and_validate_every_value(self):
        self.call("init")
        before = self.call("query_info")
        read = dict(id="list_missions", params=dict(minimum=cell(0)), limit=1)
        result = self.call("query_run", **read)
        self.assertEqual(result["rows"], [[cell("beacon"), cell("Light the beacon"), cell(120)]])
        self.assertEqual(result["count"], 2)
        self.assertTrue(result["more"] and result["steps"] > 0 and result["plan"])
        self.assertEqual(result["revision"], before["revision"])
        for params in ({}, dict(minimum=cell("0")), dict(minimum=cell(None)),
                       dict(minimum=cell(0), extra=cell("unknown"))):
            with self.assertRaises(ValueError):
                self.call("query_run", id="list_missions", params=params)
        self.edit()
        with self.assertRaisesRegex(ValueError, "changed"):
            self.call("query_run", **read, expected_revision=before["revision"])
        self.assertEqual(self.call("query_run", **read)["rows"][0][-1], cell(150))
        with self.assertRaisesRegex(ValueError, "limit"):
            self.call("query_run", **dict(read, limit=201))
        self.assertEqual(self.call("query_run", id="list_missions", params=dict(minimum=cell(200)))["count"], 0)

    def test_returning_only_on_final_checked_statement(self):
        sql = self.src / "commands/buy_perk.sql"
        contract = self.src / "commands/buy_perk.contract.json"
        spec = parse(contract.read_text(encoding="utf-8"))
        sql.write_text(sql.read_text(encoding="utf-8").rstrip()[:-1] + " RETURNING perk_id;", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "RETURNING"):
            compile_tree(read_tree(self.src))
        spec.update(cardinality="one", columns=[dict(id="new_perk", alias="perk_id", type="text")])
        contract.write_bytes(encoded(spec))
        self.call("init")
        for _ in range(2):
            result = self.call("query_run", id="buy_perk", params={"perk_id": cell("pathfinder")})
            self.assertEqual(result["rows"], [[cell("pathfinder")]])
            self.assertEqual(result["affected"], [1, 1])

    def test_command_rehearsal_isolated_with_diff_and_refusal(self):
        self.call("init")
        self.edit(table="perk", key=[cell("pathfinder")], column="cost", value=cell(60))
        draft, world = (self.work / DRAFT).read_bytes(), self.db.read_bytes()
        source = read_tree(self.src)
        for _ in range(2):
            result = self.call("query_run", id="buy_perk", params={"perk_id": cell("pathfinder")})
            self.assertEqual(result["affected"], [1, 1])
            self.assertIn('"credits"=40', result["diff"])
            self.assertIn('INTO "owned_perk"', result["diff"])
        with self.assertRaisesRegex(ValueError, "statement 1"):
            self.call("query_run", id="buy_perk", params={"perk_id": cell("unlisted")})
        self.assertEqual((self.work / DRAFT).read_bytes(), draft)
        self.assertEqual(self.db.read_bytes(), world)
        self.assertEqual(read_tree(self.src), source)

    def test_parameters_defaults_nullability_and_cardinality(self):
        query = "SELECT :label AS shown, :enabled AS accepted, :raw AS data, :amount AS value;"
        spec = dict(id="inspect", version=1, mode="read", cardinality="one", parameters=[
            dict(id="in_1", name="label", type="text?", default=None),
            dict(id="in_2", name="enabled", type="bool", default=True),
            dict(id="in_3", name="raw", type="bytes", max_bytes=2),
            dict(id="in_4", name="amount", type="int64")],
            columns=[dict(id="out_1", alias="shown", type="text?"), dict(id="out_2", alias="accepted", type="bool"),
                     dict(id="out_3", alias="data", type="bytes"), dict(id="out_4", alias="value", type="int64")])
        path = self.src / "queries/inspect.contract.json"
        sql = self.src / "queries/inspect.sql"
        path.write_bytes(encoded(spec))
        sql.write_text(query, encoding="utf8")
        self.call("init")
        params = dict(raw=cell(b"\0\xff"), amount=cell(2**63 - 1))
        actual = self.call("query_run", id="inspect", params=params)
        self.assertEqual(actual["rows"], [[cell(None), cell(1), cell(b"\0\xff"), cell(2**63 - 1)]])
        with self.assertRaisesRegex(ValueError, "too large"):
            self.call("query_run", id="inspect", params=dict(params, raw=cell(b"abc")))
        with self.assertRaisesRegex(ValueError, "bool"):
            self.call("query_run", id="inspect", params=dict(params, enabled=cell(2)))
        spec["columns"][0]["type"] = "text"
        path.write_bytes(encoded(spec))
        with self.assertRaisesRegex(ValueError, "Expected text"):
            self.call("query_run", id="inspect", params=params)
        sql.write_text(query[:-1] + " UNION ALL SELECT 'extra',0,X'',1;", encoding="utf8")
        with self.assertRaisesRegex(ValueError, "result count"):
            self.call("query_run", id="inspect", params=dict(params, label=cell("ok")), limit=1)
        sql.write_text(query.replace(":label", "@label"), encoding="utf8")
        with self.assertRaisesRegex(ValueError, ":name"):
            compile_tree(read_tree(self.src))

    def test_named_function_policy_matches_runtime_with_and_without_fixtures(self):
        execution = (TOOLS.parent / "Source/ExtendedSQL/Private/ESQLExecution.cpp").read_text(encoding="utf8")
        for array, expected in (("Common", COMMON_FUNCTIONS), ("Reads", READ_FUNCTIONS)):
            body = re.search(rf"\b{array}\[\]\s*=\s*\{{([^}}]+)\}};", execution)
            self.assertIsNotNone(body)
            self.assertEqual(set(re.findall(r'"([^"]+)"', body.group(1))), expected)
        files = read_tree(self.src)
        read = dict(id="probe", version=1, mode="read", cardinality="one", parameters=[],
                    columns=[dict(id="out_1", alias="n", type="int64")])
        write = dict(id="probe", version=1, mode="write", parameters=[], expect_rows=[1])
        for folder, spec, sql in (("queries", read, "SELECT sqlite_compileoption_used('XYZ') AS n;"),
                                  ("commands", write, "UPDATE wallet SET credits=random();")):
            for measured in (False, True):
                item = deepcopy(spec)
                if measured:
                    item["budget"] = {"class": "interaction" if folder == "queries" else "command", "fixtures": [{}]}
                extra = {folder + "/probe.contract.json": encoded(item).decode(), folder + "/probe.sql": sql}
                with self.subTest(sql=sql, measured=measured), self.assertRaisesRegex(sqlite3.DatabaseError, "authorized"):
                    compile_tree({**files, **extra})
        compile_tree({**files, "queries/probe.contract.json": encoded(read).decode(),
                      "queries/probe.sql": "SELECT RANDOM() AS n;"})

    def test_validate_all_rows_and_charge_every_cell(self):
        files = read_tree(self.src)
        profile = parse(files["profile.json"])
        spec = dict(id="probe", version=1, mode="read", cardinality="many", parameters=[],
                    budget={"class": "interaction", "fixtures": [{}]})
        for kind, first, second, message in (("text", "'ok'", "char(0)", "Embedded zero"),
                                             ("double", "1.0", "1e999", "Non-finite")):
            spec["columns"] = [dict(id="out_1", alias="n", type=kind)]
            files["queries/probe.sql"] = f"SELECT {first} AS n UNION ALL SELECT {second};"
            files["queries/probe.contract.json"] = encoded(spec).decode()
            with self.subTest(kind=kind), self.assertRaisesRegex(ValueError, message):
                compile_tree(files)
        for kind, expr in (("text", "''"), ("text?", "NULL"), ("bytes", "X''")):
            spec["columns"] = [dict(id="out_1", alias="n", type=kind)]
            files["queries/probe.contract.json"] = encoded(spec).decode()
            files["queries/probe.sql"] = f"SELECT {expr} AS n UNION ALL SELECT {expr};"
            profile["budgets"]["max_result_bytes"] = 1
            files["profile.json"] = encoded(profile).decode()
            with self.subTest(kind=kind), self.assertRaisesRegex(ValueError, "result byte budget"):
                compile_tree(files)
            profile["budgets"]["max_result_bytes"] = 2
            files["profile.json"] = encoded(profile).decode()
            compile_tree(files)

    def test_large_result_can_exceed_the_editor_preview(self):
        files = read_tree(self.src)
        profile = parse(files["profile.json"])
        profile["budgets"]["max_result_bytes"] = 8 * 1024**2
        files["profile.json"] = encoded(profile).decode()
        spec = dict(id="probe", version=1, mode="read", cardinality="many", parameters=[],
                    columns=[dict(id="out_1", alias="n", type="bytes")],
                    budget={"class": "interaction", "fixtures": [{}]})
        files["queries/probe.contract.json"] = encoded(spec).decode()
        sql = " UNION ALL ".join(["SELECT zeroblob(1048576) AS n"] * 5) + ";"
        files["queries/probe.sql"] = sql
        checks = []
        compile_tree(files, checks)
        self.assertEqual(next(c["count"] for c in checks if c["id"] == "probe"), 5)
        with closing(sqlite3.connect(":memory:")) as db:
            preview = measure(db, profile, spec, [sql], {}, limit=10)
        self.assertEqual((preview["count"], len(preview["rows"]), preview["more"]), (5, 4, True))

    def test_frame_budget_and_index(self):
        with self.assertRaisesRegex(ValueError, r"step budget exceeded \((\d+) > 1500\).*SCAN score"):
            compile_tree(fixture())
        checks = []
        _, _, world_ddl = compile_tree(fixture(True), checks)
        self.assertEqual(len(checks), 1)
        result = checks[0]
        self.assertEqual(result["count"], 100)
        self.assertTrue(0 < result["steps"] <= 1500)
        self.assertIn("score_party", str(result["plan"]))
        self.assertNotIn("50000", world_ddl)

    def test_fixture_rows_and_frame_safety(self):
        files = fixture(True)
        query = "queries/leaderboard.sql"
        contract = "queries/leaderboard.contract.json"
        profile = parse(files["profile.json"])
        bad = deepcopy(profile)
        bad["sizes"]["world.score"]["expect"] = 50001
        with self.assertRaisesRegex(ValueError, "Undersized"):
            compile_tree(dict(files, **{"profile.json": encoded(bad).decode()}))
        with self.assertRaisesRegex(ValueError, "JSON functions"):
            compile_tree(dict(files, **{query: files[query].replace("points", "json_array(points) AS points")}))
        for table in ("json_each", "json_tree"):
            sql = files[query].replace("party=:target", f"party IN (SELECT value FROM {table}(:target))")
            with self.assertRaisesRegex(ValueError, "JSON functions"):
                compile_tree(dict(files, **{query: sql}))
        for limits, reason in [({"fixtures": []}, "requires a fixture"), ({"max_rows": 99}, "row budget"),
                               ({"max_step": 10}, "Invalid budget options"),
                               ({"max_steps": 1501}, "Invalid limit"), ({"fixtures": [{}]}, "Missing parameter")]:
            spec = parse(files[contract])
            spec["budget"].update(limits)
            with self.subTest(limits=limits), self.assertRaisesRegex(ValueError, reason):
                compile_tree(dict(files, **{contract: encoded(spec).decode()}))
        with self.assertRaises(sqlite3.DatabaseError):
            compile_tree(dict(files, **{"seeds/benchmark.sql": "DELETE FROM score;"}))

    def test_tracked_metadata(self):
        files = fixture(True)
        profile = parse(files["profile.json"])
        profile["tracked"] = ["world.score"]
        compile_tree(dict(files, **{"profile.json": encoded(profile).decode()}))
        for names in [["world.score"] * 2, ["catalog.score"], ["world.absent"], "world.score", [1]]:
            with self.subTest(names=names), self.assertRaises(ValueError):
                compile_tree(dict(files, **{"profile.json": encoded(dict(profile, tracked=names)).decode()}))
        profile["resident"] = [dict(table="world.score")]
        with self.assertRaisesRegex(ValueError, "resident set"):
            compile_tree(dict(files, **{"profile.json": encoded(profile).decode()}))

    def test_resident_metadata(self):
        files = fixture(True)
        profile = parse(files["profile.json"])
        for groups in [["missing"], ["party", "party"]]:
            profile["resident"] = [dict(table="world.score", lists=groups)]
            with self.assertRaisesRegex(ValueError, "resident lists"):
                compile_tree(dict(files, **{"profile.json": encoded(profile).decode()}))
        profile["resident"] = [dict(table="world.score", lists=["party"])]
        compile_tree(dict(files, **{"profile.json": encoded(profile).decode()}))
        profile["budgets"] = {"resident_mb": 0}
        with self.assertRaisesRegex(ValueError, "resident_mb"):
            compile_tree(dict(files, **{"profile.json": encoded(profile).decode()}))


del _Fixture

if __name__ == "__main__":
    unittest.main()
