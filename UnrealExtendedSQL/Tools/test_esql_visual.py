"""Visual graph integration using the same typed candidate as the grid and named SQL."""
from contextlib import closing
from copy import deepcopy
import sqlite3
import unittest

from esql_source import cell, compile_tree, decode, encoded, parse, read_tree
from esql_visual import compile_design
from test_esql import Workspace as _Fixture


def missions():
    return dict(
        id="mission_stars", table="mission",
        join=dict(kind="LEFT", table="progress", pairs=[dict(left="id", right="mission_id")]),
        columns=[
            dict(id="out_01", alias="mission_id", column="id"),
            dict(id="out_02", alias="credits", member="Credits", column="reward"),
            dict(id="out_03", alias="stars", column="stars", side="right"),
        ],
        filters=[
            dict(id="in_01", column="pilot_id", side="right", op="=", name="pilot", on=True),
            dict(id="in_02", column="reward", op=">=", name="minimum"),
        ],
        order=[dict(id="out_02", direction="DESC"), dict(id="out_01", direction="ASC")],
    )


class Visual(unittest.TestCase):
    setup_fixture = _Fixture.setUp
    call = _Fixture.call

    def setUp(self):
        self.setup_fixture()
        self.src = self.root / "visual"
        for folder in ("schema", "seeds", "queries", "rows"):
            (self.src / folder).mkdir(parents=True)
        path = self.src / "profile.json"
        profile = dict(format=1, id="visual_fixture",
                       databases=dict(catalog=dict(storage="image", tables=["mission"]),
                                      world=dict(storage="memory", tables=[])))
        (self.src / "schema/mission.sql").write_text(
            "CREATE TABLE mission(id TEXT PRIMARY KEY NOT NULL,reward INTEGER NOT NULL) STRICT;\n", encoding="utf8")
        (self.src / "rows/mission.rows.sql").write_text(
            'INSERT INTO "mission" ("id","reward") VALUES (\'beacon\',120);\n'
            'INSERT INTO "mission" ("id","reward") VALUES (\'relay\',80);\n', encoding="utf8")
        (self.src / "queries/list_missions.sql").write_text(
            "SELECT id FROM catalog.mission ORDER BY id;\n", encoding="utf8")
        (self.src / "queries/list_missions.contract.json").write_bytes(encoded(
            dict(id="list_missions", mode="read", version=1, cardinality="many", parameters=[],
                 columns=[dict(id="p", type="text", alias="id")])))
        schemas = dict(
            progress="(mission_id TEXT NOT NULL, pilot_id TEXT NOT NULL, stars INTEGER NOT NULL,"
                     "PRIMARY KEY(mission_id,pilot_id)) STRICT",
            district="(realm TEXT NOT NULL, zone TEXT NOT NULL, PRIMARY KEY(realm,zone)) STRICT",
            station="(id INTEGER PRIMARY KEY, realm TEXT, zone TEXT, points INTEGER,"
                    "FOREIGN KEY(realm,zone) REFERENCES district(realm,zone)) STRICT",
            legacy="(code TEXT PRIMARY KEY, title TEXT NOT NULL)",
        )
        for table, definition in schemas.items():
            profile["databases"]["world"]["tables"].append(table)
            (self.src / "schema" / (table + ".sql")).write_text(f"CREATE TABLE {table}{definition};\n", encoding="utf8")
        path.write_bytes(encoded(profile))
        with (self.src / "seeds" / "world.sql").open("a", encoding="utf8") as stream:
            stream.write("""
INSERT INTO progress VALUES ('beacon','ada',0),('relay','bo',3);
INSERT INTO district VALUES ('A','west'),('B','west'),('B','east');
INSERT INTO station VALUES (1,'A','west',2),(2,'A','west',3),(3,'B','west',10);
INSERT INTO legacy VALUES (NULL,'Null identity');
""")
        self.call("init")

    def query(self, design, **params):
        compiled = self.call("visual_compile", design=design)
        run = self.call("query_run", design=compiled["design"], visual_revision=compiled["revision"],
                        params={key: cell(value) for key, value in params.items()})
        self.assertEqual(compiled["sql"], run["sql"])
        self.assertEqual(compiled["contract"]["columns"], run["columns"])
        return [[decode(item) for item in row] for row in run["rows"]]

    def save(self, design):
        result = self.call("visual_compile", design=design)
        self.call("visual_save", design=result["design"], expected_revision=result["revision"])
        return result

    def test_composite_parent_and_child_join_sort_and_group(self):
        tables = self.call("visual_info")["tables"]
        self.assertTrue(tables["legacy"]["fields"]["code"]["nullable"])
        self.assertFalse(tables["station"]["fields"]["id"]["nullable"])
        link = tables["district"]["links"][0]
        self.assertEqual(link["pairs"], [dict(left="realm", right="realm"), dict(left="zone", right="zone")])
        graph = dict(id="scores", table="district", join=dict(kind="LEFT", **link),
                     columns=[dict(id="area", alias="realm", column="realm"),
                              dict(id="zone", alias="zone", column="zone"),
                              dict(id="hits", alias="stations", side="right", column="id", aggregate="COUNT"),
                              dict(id="points", alias="total", side="right", column="points", aggregate="SUM")],
                     order=[dict(id="points", direction="DESC")])
        result = self.call("visual_compile", design=graph)
        self.assertEqual([item["type"] for item in result["contract"]["columns"]],
                         ["text", "text", "int64", "int64?"])
        self.assertEqual(self.query(graph), [["B", "west", 1, 10], ["A", "west", 2, 5], ["B", "east", 0, None]])
        graph["join"]["pairs"].pop()
        with self.assertRaisesRegex(ValueError, "every part"):
            self.call("visual_compile", design=graph)
        graph["table"] = "station"
        graph["join"] = dict(kind="INNER", **tables["station"]["links"][0])
        graph["columns"] = [dict(id="id", column="id", alias="id")]
        graph["order"] = [dict(id="id", direction="ASC")]
        self.assertEqual(self.query(graph), [[1], [2], [3]])

    def test_left_on_filter_keeps_null_zero_and_empty_contract(self):
        design = missions()
        self.assertEqual(self.query(design, pilot="ada", minimum=0), [["beacon", 120, 0], ["relay", 80, None]])
        self.assertEqual(self.query(design, pilot="bo", minimum=0), [["beacon", 120, None], ["relay", 80, 3]])
        self.assertEqual(self.query(design, pilot="ada", minimum=201), [])
        self.assertEqual(self.call("visual_compile", design=design)["contract"]["columns"][2]["type"], "int64?")
        design["join"]["kind"] = "INNER"
        self.assertEqual(self.query(design, pilot="ada", minimum=0), [["beacon", 120, 0]])
        self.assertEqual(self.call("visual_compile", design=design)["contract"]["columns"][2]["type"], "int64")
        graph = dict(table="station", id="means",
                     columns=[dict(id="mean", alias="average", aggregate="AVG", column="points")],
                     filters=[dict(id="threshold", name="low", column="points", op=">")])
        self.assertEqual(self.query(graph, low=10), [[None]])
        self.assertEqual(self.query(graph, low=1), [[5.0]])
        self.assertEqual(self.call("visual_compile", design=graph)["contract"]["cardinality"], "scalar")

    def test_review_revision_and_incompatible_pins(self):
        opening = self.call("visual_info")["revision"]
        self.save(missions())
        self.assertRaisesRegex(ValueError, "Reviewed inputs changed", self.call,
                               "visual_compile", design=missions(), expected_revision=opening)
        changed = missions()
        changed["join"]["kind"] = "INNER"
        for hidden in (False, True):
            changed["columns"][2]["hidden"] = hidden
            self.assertRaisesRegex(ValueError, "out_03 changed type", self.call, "visual_compile", design=changed)
        changed = missions()
        changed["filters"][1]["column"] = "id"
        self.assertRaisesRegex(ValueError, "in_02 changed type", self.call, "visual_compile", design=changed)
        graph = dict(id="points", table="station", columns=[dict(id="key", alias="k", column="id")])
        self.save(graph)
        graph["columns"][0]["aggregate"] = "COUNT"
        self.assertRaisesRegex(ValueError, "Cardinality changed", self.call, "visual_compile", design=graph)

    def test_stable_pins_after_reopen_rename_hide_reorder_and_publish(self):
        first = self.save(missions())
        draft = self.call("visual_info")["designs"]["mission_stars"]
        self.assertEqual(draft, first["design"])
        swapped = deepcopy(draft)
        swapped["columns"][0]["id"], swapped["filters"][0]["id"] = "in_01", "out_01"
        self.assertRaisesRegex(ValueError, "switch direction", self.call, "visual_compile", design=swapped)
        draft["columns"][0].update(alias="key", member="MissionKey")
        draft["columns"][2].update(alias="earned", member="EarnedStars")
        draft["columns"][1]["hidden"] = True
        draft["columns"].reverse()
        draft["filters"][1]["name"] = "threshold"
        self.assertRaisesRegex(ValueError, "visible output", self.call, "visual_compile", design=draft)
        draft["order"].pop(0)
        self.assertEqual([p["id"] for p in self.call("visual_compile", design=draft)["contract"]["columns"]],
                         ["out_03", "out_01"])
        draft["columns"][1]["hidden"] = False
        compiled = self.save(draft)
        self.assertEqual([p["id"] for p in compiled["contract"]["columns"]], ["out_03", "out_02", "out_01"])
        self.assertEqual(compiled["contract"]["parameters"][1]["id"], "in_02")
        self.assertIn('ORDER BY "key" ASC', compiled["sql"])
        self.call("undo")
        self.assertEqual(self.call("visual_info")["designs"]["mission_stars"], first["design"])
        self.call("redo")
        self.call("sync")
        files = read_tree(self.src)
        self.assertEqual(files["queries/mission_stars.sql"], compiled["sql"])
        stored = parse(files["queries/mission_stars.contract.json"])
        self.assertEqual(stored, compiled["contract"])
        self.assertFalse(self.call("preview")["files"])
        named = self.call("query_run", id="mission_stars", params=dict(pilot=cell("ada"), threshold=cell(0)))
        self.assertEqual(named["rows"], [[cell(0), cell(120), cell("beacon")], [cell(None), cell(80), cell("relay")]])
        files["queries/mission_stars.sql"] += "-- manual change\n"
        self.assertRaisesRegex(ValueError, "differs from its graph", compile_tree, files)
        draft["columns"].pop(0)
        narrowed = self.save(draft)
        self.assertEqual(narrowed["design"]["retired"], ["out_03"])
        self.assertRaisesRegex(ValueError, "deleted pin ID", self.call, "visual_compile", design=missions())

    def test_reject_ambiguous_graphs_and_handwritten_overwrite(self):
        before = read_tree(self.src)
        original = missions()
        for path, field, value in [
            ("columns", "id", "in_01"), ("columns", "alias", "credits"), ("columns", "member", "CREDITS"),
            ("columns", "column", 'id" OR 1'), ("columns", "aggregate", "SUM"), ("columns", "alias", "bad.dot"),
            ("filters", "op", "= 0 --"), ("filters", "name", "minimum"), ("order", "direction", "ASC; DROP"),
        ]:
            with self.subTest(path=path, field=field, value=value), self.assertRaises(ValueError):
                graph = deepcopy(original)
                graph[path][0][field] = value
                self.call("visual_compile", design=graph)
        with self.assertRaisesRegex(ValueError, "handwritten"):
            self.save(dict(original, id="list_missions"))
        stale = self.call("visual_compile", design=original)
        changed = dict(original, id="unreviewed")
        with self.assertRaisesRegex(ValueError, "changed"):
            self.call("visual_save", design=changed, expected_revision=stale["revision"])
        self.assertEqual(read_tree(self.src), before)

    def test_blueprint_members_live_in_the_design(self):
        design = missions()
        design.update(node="Mission stars", row="FMissionStars")
        design["columns"][0]["pin"] = "localized"
        design["columns"][1].update(type="int32", nullable=True)
        design["filters"][1]["default"] = 90
        contract = self.call("visual_compile", design=design)["contract"]
        self.assertEqual(("Mission stars", "FMissionStars", 1), (contract["node"], contract["row"], contract["version"]))
        self.assertEqual(["text", "int32?", "int64?"], [c["type"] for c in contract["columns"]])
        self.assertEqual(["localized", None, None], [c.get("pin") for c in contract["columns"]])
        self.assertEqual([None, 90], [p.get("default") for p in contract["parameters"]])
        for change, reason in ((dict(node=" "), "title"), (dict(row="Mission"), "struct name"), (dict(version=0), "version")):
            self.assertRaisesRegex(ValueError, reason, self.call, "visual_compile", design=dict(design, **change))
        for spec, reason in ((dict(pin="localized"), "cannot be a localized"), (dict(type="double"), "cannot become"),
                             (dict(length=True), "needs a JSON column"), (dict(nullable=1), "flag")):
            changed = deepcopy(design)
            changed["columns"][1] = dict(id="out_02", alias="credits", column="reward", **spec)
            self.assertRaisesRegex(ValueError, reason, self.call, "visual_compile", design=changed)

    def test_a_raised_version_allows_a_breaking_change(self):
        compiled = self.call("visual_compile", design=missions())
        self.call("visual_save", design=compiled["design"], expected_revision=compiled["revision"])
        narrow = missions()
        narrow["columns"][1]["type"] = "int32"
        self.assertRaisesRegex(ValueError, "Raise the version", self.call, "visual_compile", design=narrow)
        text = missions()
        text["columns"][0]["pin"] = "localized"
        self.assertRaisesRegex(ValueError, "out_01 changed type", self.call, "visual_compile", design=text)
        self.assertEqual("text", self.call("visual_compile", design=dict(text, version=2))["contract"]["columns"][0]["type"])
        narrow["version"] = 2
        compiled = self.call("visual_compile", design=narrow)
        self.assertEqual(2, compiled["contract"]["version"])
        self.call("visual_save", design=compiled["design"], expected_revision=compiled["revision"])
        self.assertRaisesRegex(ValueError, "cannot go back", self.call, "visual_compile", design=missions())

    def test_number_of_json_entries(self):
        with closing(sqlite3.connect(":memory:")) as db:
            tables = {"note": dict(database="main", fields={"body": dict(type="text", nullable=False)}, keys=["body"], targets=[["body"]], links=[])}
            design = dict(id="lengths", table="note", columns=[dict(id="out_01", column="body", alias="entries", length=True)])
            result = compile_design(design, tables)
            self.assertEqual("int64?", result["contract"]["columns"][0]["type"])
            db.execute("CREATE TABLE note(body TEXT)")
            db.executemany("INSERT INTO note VALUES (?)", [("[1,2,3]",), ('{"a":1}',), ("broken",)])
            self.assertEqual([(3,), (None,), (None,)], db.execute(result["sql"]).fetchall())


del _Fixture

if __name__ == "__main__":
    unittest.main()
