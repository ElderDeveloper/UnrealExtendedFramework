"""Rows of both databases: insert, update with cascades, delete, references, and pages against a plain model."""
import json
import random
import unittest

from esql_memory import Pieces
from esql_rows import SEARCHABLE, generated_rows, key_order, ordered
from esql_source import cell, decode, encoded, encoded_state, inserts, literal
from esql_testing import Project, project_files


class Rows(Project):
    def test_insert_fills_defaults_and_checks_every_fact(self):
        reply = self.apply("insert", "mission", id="cavern", title="Explore", region="frost")
        self.assertEqual(reply["key"], [cell("cavern")])
        self.assertEqual(self.row("mission", "cavern"),
                         dict(id="cavern", title="Explore", region="frost", reward="0", level="Easy", active="1", goals="[]", weight=""))
        self.assertEqual([row[0] for row in self.table("mission")], ["beacon", "cavern", "relay", "survey"])
        base = dict(id="x", title="X", region="dusk")
        for reason, values in [
                ("already has a row beacon", dict(base, id="beacon")), ("title requires a value", dict(id="x", region="dusk")),
                ("part of the key|id requires", dict(title="X", region="dusk")), ("reward must be at least 0", dict(base, reward=-1)),
                ("weight must be at most 9.5", dict(base, weight=9.75)), ("level takes one of Easy, Hard", dict(base, level="Mad")),
                ("active takes 0 or 1", dict(base, active=2)), ("Incompatible text", dict(base, reward="many")),
                ("Line 1, column 2: Expected a value", dict(base, goals="[")), ("Unknown column nothing", dict(base, nothing=1)),
                ("mission refers to a missing row of region: region = nowhere", dict(base, region="nowhere"))]:
            with self.subTest(reason=reason):
                self.refuse(reason, "row_apply", table="mission", op="insert", values={k: cell(v) for k, v in values.items()})
        self.assertEqual(self.call("page", table="mission")["total"], 4)

    def test_a_number_key_counts_on(self):
        self.assertEqual(self.apply("insert", "log", text="Third")["key"], [cell(3)])
        self.apply("delete", "log", 1), self.apply("delete", "log", 2), self.apply("delete", "log", 3)
        self.assertEqual(self.apply("insert", "log", text="First again")["key"], [cell(1)])

    def test_a_reference_into_the_other_database_is_checked(self):
        self.refuse("progress refers to a missing row of mission: mission_id = nope", "row_apply", table="progress", op="insert",
                    values=dict(pilot_id=cell("bo"), mission_id=cell("nope")))
        self.apply("insert", "progress", pilot_id="bo", mission_id="relay")
        self.assertEqual(self.row("progress", "bo", "relay")["stars"], "0")

    def test_update_keeps_other_cells_and_refuses_stale_ones(self):
        reply = self.apply("update", "mission", "beacon", dict(reward=120), reward=130)
        self.assertEqual((reply["key"], self.row("mission", "beacon")["title"]), ([cell("beacon")], "Light the beacon"))
        for reason, request in [
                ("mission.reward changed since", dict(expected=dict(reward=cell(120)), values=dict(reward=cell(1)))),
                ("no longer has the row gone", dict(key=[cell("gone")], values={})),
                ("already has a row relay", dict(values=dict(id=cell("relay")))),
                ("title requires a value", dict(values=dict(title=cell(None))))]:
            with self.subTest(reason=reason):
                self.refuse(reason, "row_apply", **dict(dict(table="mission", op="update", key=[cell("beacon")]), **request))
        self.refuse("Unknown row operation", "row_apply", table="mission", op="upsert", key=[cell("beacon")])
        self.refuse("Unknown table nothing", "row_apply", table="nothing", op="insert", values={})
        self.assertFalse(self.apply("update", "mission", "beacon", reward=120)["draft"], "The published value is no change")

    def test_a_new_key_moves_its_references_in_both_databases_as_one_step(self):
        before = {t: self.table(t) for t in ("mission", "progress", "pilot", "log")}
        self.apply("update", "mission", "beacon", id="zz_lamp")
        self.assertEqual([r[:2] for r in self.table("progress")], [["ada", "relay"], ["ada", "zz_lamp"], ["bo", "zz_lamp"]])
        self.apply("update", "pilot", "ada", id="zoe")
        self.assertEqual([r[:2] for r in self.table("progress")], [["bo", "zz_lamp"], ["zoe", "relay"], ["zoe", "zz_lamp"]])
        self.assertEqual([r[2] for r in self.table("log")], ["zoe", ""])
        self.call("undo"), self.call("undo")
        self.assertEqual({t: self.table(t) for t in before}, before)
        self.assertFalse(self.call("page")["draft"])
        self.call("redo")
        published = self.publish()
        self.assertIn("'bo','zz_lamp',3", published["seeds/progress.rows.sql"])
        self.assertIn("'zz_lamp','Light the beacon'", published["rows/mission.rows.sql"])

    def test_without_cascade_a_used_key_stays(self):
        self.refuse(r"mission beacon is still used by progress ada / beacon \(mission_id\), progress bo / beacon", "row_apply",
                    table="mission", op="update", key=[cell("beacon")], values=dict(id=cell("lamp")), cascade=False)
        self.call("row_apply", table="mission", op="update", key=[cell("survey")], values=dict(id=cell("ice")), cascade=False)

    def test_delete_names_what_still_uses_the_row(self):
        for table, key, names in [("mission", "beacon", "progress ada / beacon .*progress bo / beacon"), ("pilot", "ada", "progress .*log 1"),
                                  ("region", "frost", r"mission survey \(region\)"), ("crew", "orion", r"pilot ada \(crew_id\)")]:
            with self.subTest(table=table):
                self.refuse("still used by .*" + names, "row_apply", table=table, op="delete", key=[cell(key)])
        self.assertEqual(self.apply("delete", "crew", "zenith")["key"], [cell("orion")], "The reply points at the row nearby")
        self.apply("delete", "log", 1), self.apply("delete", "log", 2)
        published = self.publish()
        self.assertNotIn("seeds/log.rows.sql", published, "A table without rows has no file")
        self.assertEqual(self.call("page", table="log")["total"], 0)

    def test_references_of_a_row(self):
        reply = self.call("row_references", table="pilot", key=[cell("ada")])
        self.assertEqual([(r["table"], r["column"], r["label"]) for r in reply["references"]],
                         [("progress", "pilot_id", "ada / beacon"), ("progress", "pilot_id", "ada / relay"), ("log", "pilot_id", "1")])
        self.assertEqual(self.call("row_references", table="mission", key=[cell("survey")])["references"], [])
        self.assertEqual(self.call("row_references", table="pilot", key=[cell("ada")], limit=1)["total"], 3)
        self.assertEqual([r["index"] for r in reply["references"]], [0, 1, 0], "The place in the table opens the row")
        self.assertEqual((reply["values"], reply["total_values"]), ([], 0))
        self.refuse("Unknown row key", "row_references", table="pilot", key=[cell("nobody")])

    def test_references_inside_json_values(self):
        path = self.src / "columns/mission.json"
        path.write_text(json.dumps(dict(table="mission", columns=dict(goals=dict(type="json")), relationships=[
            dict(column="goals", target="pilot", path="[*].who", optional=True), dict(column="id", target="mission")])), newline="\n")
        self.call("sync")
        for mission in ("relay", "survey"):
            self.apply("update", "mission", mission, goals='[{"who":"bo"},{"who":"ada"}]')
        self.apply("update", "mission", "beacon", goals='[{"who":"bo"}]')
        reply = self.call("row_references", table="pilot", key=[cell("ada")], limit=1)
        self.assertEqual((reply["values"], reply["total_values"]), (["mission['relay'].goals[1].who"], 2))
        self.assertEqual(self.call("row_references", table="mission", key=[cell("relay")])["values"], [], "A whole column is not a value")

    def test_marks_show_what_the_draft_changed(self):
        def marks(table):
            page = self.call("page", table=table, marks=True)
            return [page["rows"][i][0]["value"] for i in page["marked"]]
        self.assertEqual(marks("mission"), [])
        self.assertNotIn("marked", self.call("page", table="mission"))
        self.apply("insert", "mission", id="cavern", title="Explore", region="frost")
        self.apply("update", "mission", "relay", reward=81)
        self.apply("delete", "log", 1)
        self.assertEqual((marks("mission"), marks("log")), (["cavern", "relay"], []))
        self.apply("update", "mission", "relay", reward=80)
        self.assertEqual(marks("mission"), ["cavern"], "The published value is no change")
        design = self.design("mission")
        design["columns"].append(dict(name="note", type="TEXT"))
        self.change(design)
        self.assertEqual(marks("mission"), ["cavern"], "A new empty column changes no row")
        self.publish()
        self.assertEqual(marks("mission"), [])

    def test_the_reply_can_show_the_written_row(self):
        page = self.call("row_apply", table="mission", op="update", key=[cell("beacon")], values=dict(id=cell("zulu")), find=[], limit=2)
        self.assertEqual((page["found"], page["offset"], page["rows"][0][0]), (2, 2, cell("zulu")))
        page = self.call("row_apply", table="mission", op="delete", key=[cell("survey")], find=[], limit=2)
        self.assertEqual((page["found"], page["key"]), (1, [cell("zulu")]))

    def test_a_paste_lists_the_changed_cells(self):
        page = self.call("page", table="mission")
        targets = [dict(key=[row[0]], cells=row) for row in page["rows"]]
        paste = dict(table="mission", column="title", targets=targets, tsv="Light the beacon\tfrost\nMend\tdusk")
        reply = self.call("paste", validate_only=True, **paste)
        self.assertEqual(reply["cells"], [["mission", "beacon", "region", cell("dusk"), cell("frost")], ["mission", "relay", "title", cell("Repair the relay"), cell("Mend")]])
        self.assertEqual(reply["changed"], 2)
        self.assertEqual(self.row("mission", "relay")["title"], "Repair the relay", "A review writes nothing")
        for reason, column, text in [("Enter a valid INTEGER for reward", "reward", "x"), ("reward requires a value", "reward", r"\N"), ("reward must be at least 0", "reward", "-4"),
                                     ("level takes one of", "level", "Mad"), ("primary key", "id", "x"), ("Invalid paste rectangle", "goals", "[]\t1\t2")]:
            with self.subTest(reason=reason):
                self.refuse(reason, "paste", table="mission", column=column, targets=targets, tsv=text)
        self.call("paste", **paste, expected_revision=reply["revision"])
        self.assertEqual(self.row("mission", "relay")["title"], "Mend")


class Labels(Project):
    """A column with the display "image" shows the label of the row it refers to."""

    def files(self):
        files = project_files()
        files["columns/mission.json"] = encoded(dict(table="mission", columns=dict(goals=dict(type="json"), region=dict(display={"as": "image"})))).decode()
        files["columns/region.json"] = encoded(dict(table="region", label="name", columns={})).decode()
        return files

    def test_labels_are_sent_and_found(self):
        page = self.call("page", table="mission")
        self.assertEqual(page["labels"], dict(region=[["dusk", "Dusk"], ["frost", "Frost"]]))
        self.assertEqual(self.call("page", table="mission", limit=1)["labels"], dict(region=[["dusk", "Dusk"]]), "Only what the page shows")
        self.apply("update", "region", "frost", name="Winter")
        page = self.call("page", table="mission", search="wint")
        self.assertEqual([row[0]["value"] for row in page["rows"]], ["survey"])
        self.assertNotIn("labels", self.call("page", table="region"))


class Handwritten(Project):
    """Rows that a script or a person writes."""

    def files(self):
        files = project_files()
        files["seeds/world.sql"] = "INSERT INTO crew (id, wins) VALUES ('nova', 1);\n"
        del files["seeds/crew.rows.sql"], files["seeds/pilot.rows.sql"], files["seeds/progress.rows.sql"], files["seeds/log.rows.sql"]
        files["rows/region.rows.sql"] = "-- Climate zones\n\nINSERT INTO region VALUES('dusk','Dusk'),\n  ('frost', 'Frost');\n"
        files["rows/mission.rows.sql"] = files["rows/mission.rows.sql"].replace("120", "100+20")
        return files

    def test_the_reason_is_told_and_plain_rows_can_still_be_edited(self):
        reasons = {t["name"]: (t["editable"], t["reason"]) for t in self.call("overview")["tables"]}
        self.assertEqual(reasons["crew"], (False, "Created by seeds/world.sql"))
        self.assertEqual(reasons["pilot"], (True, ""))
        self.assertIn("written by hand", reasons["mission"][1])
        self.refuse("crew cannot be edited. Created by seeds/world.sql", "row_apply", table="crew", op="delete", key=[cell("nova")])
        self.refuse("written by hand", "edit", table="mission", key=[cell("beacon")], column="reward", value=cell(1))
        self.apply("insert", "pilot", id="ada", name="Ada", crew_id="nova")
        self.refuse("crew cannot be edited", "row_apply", table="crew", op="update", key=[cell("nova")], values=dict(id=cell("nora")))
        self.apply("update", "region", "dusk", name="Dawn")
        published = self.publish()
        self.assertEqual(published["rows/region.rows.sql"], "-- Climate zones\n\n"
                         "INSERT INTO \"region\" (\"id\",\"name\") VALUES ('dusk','Dawn');\nINSERT INTO \"region\" (\"id\",\"name\") VALUES ('frost','Frost');\n")
        self.assertEqual(published["seeds/world.sql"], self.files()["seeds/world.sql"])

    def test_what_counts_as_plain_rows(self):
        plain = ["", "-- note\n", "INSERT INTO a VALUES(1);", 'INSERT INTO "a b" ("c--d") VALUES (\'x;--\',-1.5e+22,X\'00\',NULL);',
                 "INSERT INTO a(b,c) VALUES ('it''s'||char(10)||'', 2),\n (1, .5);".replace(" .5", " 0.5"),
                 inserts("t", dict(columns=["a"], rows=[[cell("x\n" * 600)], [cell(b"\1")], [cell(1e-7)]]))]
        special = ["INSERT INTO a VALUES(1+2);", "INSERT INTO a VALUES(1); -- why", "INSERT INTO a SELECT 1;", "INSERT INTO a VALUES(abs(1));",
                   "INSERT OR REPLACE INTO a VALUES(1);", "INSERT INTO a VALUES(1) ON CONFLICT DO NOTHING;", "INSERT INTO a VALUES(/* x */1);",
                   "INSERT INTO a VALUES((SELECT 1));", "INSERT INTO a VALUES(x);"]
        self.assertEqual([generated_rows(t) for t in plain], [True] * len(plain))
        self.assertEqual([generated_rows(t) for t in special], [False] * len(special))


class Pages(Project):
    def files(self):
        files = project_files()
        r = random.Random(7)
        self.items = sorted([f"m{n:03}", r.choice(["Älter", "alpha", "Beta %", "gamma"]) + str(n), "dusk", r.randrange(50), r.choice(["Easy", "Hard"]),
                             1, "[]", r.choice([None, 0.5, 2.0, 9.25])] for n in range(300))
        columns = ["id", "title", "region", "reward", "level", "active", "goals", "weight"]
        files["rows/mission.rows.sql"] = inserts("mission", dict(columns=columns, rows=[[cell(v) for v in row] for row in self.items]))
        for table in ("progress", "log", "pilot"):
            del files[f"seeds/{table}.rows.sql"]
        self.columns = columns
        return files

    def test_pages_match_a_model(self):
        r = random.Random(11)
        rank = lambda v: (v is not None, v if v is not None else 0)
        for step in range(120):
            rows, request = list(self.items), dict(table="mission", limit=r.choice([1, 7, 50, 1000]))
            if r.random() < .5:
                text = r.choice(["ALPHA", "ä", "%", "m00", "hard", "zzz", "9.2"])
                request["search"] = text
                rows = [row for row in rows if any(text.lower() in ("" if v is None else str(v)).lower() for v in row)]
            filters = []
            for _ in range(r.randrange(3)):
                name, op, value = r.choice([("reward", "greater", "25"), ("reward", "less", "10"), ("reward", "equals", "7"), ("reward", "equals", "x"),
                                            ("level", "equals", "easy"), ("title", "contains", "beta"), ("weight", "null", None),
                                            ("weight", "greater", "1"), ("title", "less", "b")])
                filters.append(dict(column=name, op=op, value=value))
                at = self.columns.index(name)
                rows = [row for row in rows if self.matches(row[at], op, value)]
            if filters:
                request["filter"] = filters[0] if len(filters) == 1 else filters
            if r.random() < .6:
                name, down = r.choice(["reward", "title", "weight"]), r.random() < .5
                request["sort"] = dict(column=name, descending=down)
                at = self.columns.index(name)
                rows = sorted(rows, key=lambda row: rank(row[at]) if name != "title" else row[at], reverse=down)
            request["offset"] = r.choice([0, 0, 3, 100, 5000])
            with self.subTest(step=step, request=request):
                page = self.call("page", **request)
                shown = rows[request["offset"]:request["offset"] + request["limit"]]
                self.assertEqual([[decode(v) for v in row] for row in page["rows"]], shown)
                self.assertEqual((page["matched"], page["total"], page["more"]),
                                 (len(rows), 300, len(rows) > request["offset"] + request["limit"]))
                if rows:
                    wanted = r.choice(rows)
                    del request["offset"]
                    found = self.call("page", **request, find=[cell(wanted[0])])
                    self.assertEqual(found["found"], rows.index(wanted))
                    self.assertIn([cell(v) for v in wanted], found["rows"], "The page must hold the row that was looked for")

    @staticmethod
    def matches(value, op, wanted):
        if op == "null" or value is None:
            return op == "null" and value is None
        if isinstance(value, str):
            a, b = value.lower(), wanted.lower()
            return b in a if op == "contains" else a == b if op == "equals" else a > b if op == "greater" else a < b
        try:
            number = float(wanted)
        except ValueError:
            return False
        return value == number if op == "equals" else value > number if op == "greater" else value < number

    def test_views_and_wrong_requests(self):
        page = self.call("page", view="board", search="m01", sort=dict(column="title"), limit=3)
        self.assertEqual((page["columns"], page["keys"], page["total"], page["matched"]), (["id", "title", "region"], [], 300, 10))
        self.apply("update", "region", "dusk", name="Dawn")
        self.assertEqual(self.call("page", view="board", limit=1)["rows"][0][2], cell("Dawn"), "A view shows the draft")
        for reason, request in [("Unknown view", dict(view="nothing")), ("Unknown column", dict(sort=dict(column="x"))),
                                ("Unknown filter", dict(filter=dict(column="id", op="like", value="x"))), ("Page limit", dict(limit=0)),
                                ("0 or later", dict(offset=-1)), ("Use offset", dict(search="m", after=[cell("m001")])), ("Unknown table", dict(table="x"))]:
            with self.subTest(reason=reason):
                self.refuse(reason, "page", **dict(dict(table="mission"), **request))
        self.assertEqual(self.call("page", table="mission", find=[cell("nothing")])["found"], -1)
        for op, value, wanted in [("equals", "Hard", [r for r in self.items if r[4] == "Hard"]), ("null", None, [r for r in self.items if r[7] is None]),
                                  ("greater", "49", []), ("less", "0.6", [r for r in self.items if r[3] < .6 or r[7] == .5])]:
            page = self.call("page", table="mission", filter=dict(op=op, value=value), limit=1000)
            if op != "greater":  # Text also compares as text there.
                self.assertTrue({r[0] for r in wanted} <= {row[0]["value"] for row in page["rows"]}, op)
            if op in ("equals", "null"):
                self.assertEqual(page["matched"], len(wanted), op)


class LargeTables(unittest.TestCase):
    """The fast ways through many rows against the plain ones."""

    def rows(self, r, count):
        values = lambda: r.choice([None, r.randint(-5, 5), 2**62 + r.randint(-3, 3), r.random(), 0.0, -0.0, "", "a", "It's Σ", "two\nlines", "ÄΣ", b"", b"\xff\0", 3.0])
        return [[cell(n), cell(values()), cell(values())] for n in range(count)]

    def test_pieces_equal_the_whole(self):
        r = random.Random(5)
        info = dict(columns=["id", "a", "b"], types=["INTEGER", "ANY", "ANY"], keys=["id"], rows=self.rows(r, 12000))
        for step in range(12):
            plain = "".join(f'INSERT INTO "t" ("id","a","b") VALUES ({",".join(map(literal, row))});\n' for row in info["rows"])
            self.assertTrue(inserts("t", info) == plain, f"Text, step {step}")
            state = dict(schema=[["table", "t", "t", "CREATE TABLE t"]], tables=dict(t=info, empty=dict(info, rows=[], storage="world")))
            self.assertTrue(encoded_state(state) == encoded(state), f"JSON, step {step}")
            texts = ["\0".join(v["value"].lower() for v in row if v["type"] != "blob") for row in info["rows"]]
            self.assertTrue([text for part in SEARCHABLE(info["rows"]) for text in part] == texts, f"Search, step {step}")
            rows = info["rows"] = list(info["rows"])
            for _ in range(r.randint(1, 200)):  # Freed rows give their identity to new ones.
                at = r.randrange(len(rows))
                rows[at:at + r.randint(0, 2)] = self.rows(r, r.randint(0, 2))

    def test_a_small_change_makes_few_pieces_again(self):
        made = []
        pieces = Pieces(lambda rows: (made.append(len(rows)), "x" * len(rows))[1], 1 << 20)
        rows = [[n] for n in range(50000)]
        self.assertEqual(sum(map(len, pieces(rows))), 50000)
        made.clear()
        rows.insert(20000, ["new"])
        rows[40000] = ["other"]
        self.assertEqual(sum(map(len, pieces(rows))), 50001)
        self.assertLess(sum(made), 20000)

    def test_a_column_sorts_as_sqlite_does(self):
        rows = self.rows(random.Random(6), 3000)
        for descending in (False, True):
            plain = sorted(rows, key=lambda row: key_order([row[1]]), reverse=descending)
            self.assertEqual([row[0] for row in ordered(rows, 1, descending)], [row[0] for row in plain])


if __name__ == "__main__":
    unittest.main()
