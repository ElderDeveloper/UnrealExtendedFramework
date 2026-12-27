"""Overview, change review and revert, single files, checks, exports and migration rehearsals."""
from contextlib import closing
import json
import sqlite3
import unittest

from esql_checks import check_policy
from esql_publish import DRAFT, read
from esql_review import json_difference
from esql_source import build, cell, manifest, parse, read_tree
from esql_studio import stage_catalog
from esql_testing import POLICY, Project, column, must, project_files


class Overview(Project):
    def files(self):
        files = project_files()
        files["columns/mission.json"] = ('{"table":"mission","label":"title","columns":{"goals":{"type":"json"},"title":{"label":"Name",'
                                         '"display":{"as":"title","with":"level"}},"level":{"display":{"as":"badge","colors":{"Easy":"#68d9a5"}}}}}')
        files["schema/old_log.sql"] = ("CREATE TABLE old_log(id INTEGER PRIMARY KEY, at TEXT DEFAULT CURRENT_TIMESTAMP, n INTEGER DEFAULT 5, "
                                       "ok INT CHECK (ok IN (0, 1)), data TEXT CHECK(json_valid(data)), low TEXT UNIQUE);\nCREATE INDEX by_n ON old_log(n);\n")
        files["profile.json"] = files["profile.json"].replace('"mission"\n', '"mission",\n        "old_log"\n', 1)
        files["commands/win.sql"] = "UPDATE crew SET wins = wins + 1 WHERE id = :id;\n"
        files["commands/win.contract.json"] = json.dumps(dict(id="win", version=1, mode="write", expect_rows=[1],
                                                              parameters=[dict(id="a", name="id", type="text")]))
        return files

    def test_a_reference_of_several_columns(self):
        pair = "pilot_id TEXT NOT NULL, mission_id TEXT NOT NULL"
        (self.src / "schema/rating.sql").write_text(f"CREATE TABLE rating({pair}, PRIMARY KEY(pilot_id, mission_id), "
                                                    "FOREIGN KEY(mission_id, pilot_id) REFERENCES progress(mission_id, pilot_id));\n")
        profile = self.src / "profile.json"
        profile.write_text(profile.read_text().replace('"log"\n', '"log",\n        "rating"\n', 1))
        self.call("sync")
        links = {t["name"]: t["references"] for t in self.call("overview")["tables"]}
        self.assertEqual(links["rating"], [dict(columns=["mission_id", "pilot_id"], table="progress", target=["mission_id", "pilot_id"])])
        self.assertEqual([r["columns"] for r in links["progress"]], [["pilot_id"], ["mission_id"]])

    def test_every_fact(self):
        reply = self.call("overview")
        self.assertEqual([(t["name"], t["storage"], t["rows"], t["managed"]) for t in reply["tables"]],
                         [("region", "catalog", 2, True), ("mission", "catalog", 3, True), ("old_log", "catalog", 0, False), ("crew", "world", 2, True),
                          ("pilot", "world", 2, True), ("progress", "world", 3, True), ("log", "world", 2, True)])
        tables = {t["name"]: {c["name"]: c for c in t["columns"]} for t in reply["tables"]}
        self.assertEqual({k: v for k, v in tables["mission"]["reward"].items() if v not in (None, "", False, {})},
                         dict(name="reward", type="INTEGER", declared="INTEGER", required=True, default=cell(0), min="0"))
        self.assertEqual((tables["mission"]["level"]["choices"], tables["mission"]["level"]["display"]["as"]), (["Easy", "Hard"], "badge"))
        self.assertEqual((tables["mission"]["title"]["label"], tables["mission"]["region"]["ref"], tables["mission"]["region"]["indexed"]),
                         ("Name", dict(table="region", column="id"), True))
        self.assertEqual([tables["mission"][c]["type"] for c in ("active", "goals", "weight")], ["BOOLEAN", "JSON", "REAL"])
        self.assertTrue(tables["region"]["name"]["unique"])
        self.assertEqual(tables["progress"]["mission_id"]["ref"], dict(table="mission", column="id"), "A reference into the other database counts")
        old = tables["old_log"]
        self.assertEqual([(old[c]["type"], old[c]["default"], old[c]["default_sql"]) for c in ("id", "at", "n", "ok", "data")],
                         [("INTEGER", None, ""), ("TEXT", None, "CURRENT_TIMESTAMP"), ("INTEGER", cell(5), ""), ("BOOLEAN", None, ""), ("JSON", None, "")])
        self.assertEqual((old["n"]["indexed"], old["low"]["unique"], old["n"]["unique"]), (True, True, False))
        self.assertEqual(reply["views"], [dict(name="board", path="views/board.sql", columns=["id", "title", "region"],
                                               sql=project_files()["views/board.sql"].strip().rstrip(";"))])
        self.assertEqual([(q["id"], q["kind"], q["draft"]) for q in reply["queries"]], [("win", "command", False), ("rewards", "query", False)])
        self.assertEqual((reply["policies"], reply["migrations"], reply["storage"], reply["title"], reply["draft"], reply["conflicts"]),
                         (["pilot"], [], "durable", "Adventure", False, 0))
        self.assertEqual(self.apply("insert", "old_log", low="x")["rows"][0][2], cell(5), "A handwritten default fills in as well")

    def test_the_last_build(self):
        content = self.root / "Content"
        self.assertEqual(self.call("overview", content=str(content))["build"], dict(revision="", current=False))
        stage_catalog(self.src, content, manifest(read_tree(self.src))["revision"])
        self.assertTrue(self.call("overview", content=str(content))["build"]["current"])
        self.apply("update", "crew", "orion", wins=1)
        self.publish()
        build_info = self.call("overview", content=str(content))["build"]
        self.assertEqual((build_info["current"], len(build_info["revision"])), (False, 64))
        seeds = [p.read_text() for p in content.rglob("seed.sql")]
        self.assertIn("'orion',6) ON CONFLICT DO NOTHING;", seeds[0])


class WorldView(Project):
    """A handwritten world table can bring a view and a trigger. They belong to its script and not to the views of the catalog."""

    def files(self):
        files = project_files()
        files["schema/deal.sql"] = ("CREATE TABLE deal(id TEXT PRIMARY KEY NOT NULL, held TEXT);\n"
                                    "CREATE VIEW deal_held AS SELECT id, held FROM deal WHERE held IS NOT NULL;\n" + self.trigger)
        files["profile.json"] = files["profile.json"].replace('"log"\n', '"log",\n        "deal"\n', 1)
        return files

    # With a trigger the tool compiles every state anew. Without one it keeps the databases open.
    trigger = ("CREATE TRIGGER deal_once BEFORE INSERT ON deal WHEN EXISTS(SELECT 1 FROM deal_held h WHERE h.held = NEW.held)\n"
               "BEGIN SELECT RAISE(ABORT, 'held already'); END;\n")

    def test_only_the_views_of_the_catalog(self):
        reply = self.call("overview")
        self.assertEqual((reply["problem"], [v["name"] for v in reply["views"]]), ("", ["board"]))
        self.assertIn("deal", [t["name"] for t in reply["tables"]])
        self.assertEqual(self.call("page", view="board")["columns"], ["id", "title", "region"])
        self.refuse("Unknown view deal_held", "page", view="deal_held")
        # The shipped catalog has only its own view, also when it comes from the databases that a publication left open.
        for wins in (1, 2):
            self.apply("update", "crew", "orion", wins=wins)
            self.publish()
            self.assertEqual(self.call("overview")["problem"], "")
        stage_catalog(self.src, self.root / "Content", manifest(read_tree(self.src))["revision"])
        with closing(sqlite3.connect(next((self.root / "Content").rglob("Catalog.db")))) as db:
            self.assertEqual(db.execute("SELECT name FROM sqlite_schema WHERE type='view'").fetchall(), [("board",)])


class WorldViewAlone(WorldView):
    trigger = ""


class Review(Project):
    def test_rows_with_json_and_their_revert(self):
        self.apply("update", "mission", "beacon", reward=130, goals='[{"count":2,"a b":null},true]')
        self.apply("insert", "mission", id="cavern", title="Explore", region="frost")
        self.apply("delete", "log", 2)
        reply = self.call("changes")
        self.assertEqual([(r["table"], r["label"], r["kind"], r["columns"]) for r in reply["rows"]], [
            ("mission", "beacon", "Edited", ["reward", "goals"]), ("mission", "cavern", "Inserted", []), ("log", "2", "Deleted", [])])
        beacon, cavern, log = reply["rows"]
        self.assertEqual(beacon["json"], [dict(column="goals", more=False, edits=[
            ["$[0].count", "1", "2"], ['$[0]."a b"', "(missing)", "null"], ["$[1]", "(missing)", "true"]])])
        self.assertEqual((beacon["before"]["reward"], beacon["after"]["reward"]), (cell(120), cell(130)))
        self.assertIn("'Light the beacon','dusk',120", beacon["sql_before"])
        self.assertEqual((cavern["before"], cavern["sql_before"], log["after"], log["sql_after"]), (None, "", None, ""))
        self.assertEqual(reply["changes"], dict(rows=3, schema=0, files=0, total=3))
        self.assertEqual(self.call("changes", limit=1, offset=1)["rows"], [cavern])
        for row in (cavern, log, beacon):
            self.call("change_revert", id=row["id"])
            self.refuse("no longer exists", "change_revert", id=row["id"])
        self.assertEqual(self.call("preview")["files"], [])
        self.call("undo")
        self.assertEqual(self.row("mission", "beacon")["reward"], "130")
        self.refuse("Unknown change", "change_revert", id="nonsense")

    def test_reverting_a_used_row_is_refused(self):
        self.apply("insert", "crew", id="nova")
        self.apply("insert", "pilot", id="cy", name="Cy", crew_id="nova")
        crew = next(r for r in self.call("changes")["rows"] if r["table"] == "crew")
        self.refuse(r"crew nova is still used by pilot cy \(crew_id\)", "change_revert", id=crew["id"])

    def test_a_pure_schema_edit_lists_no_rows(self):
        design = self.design("mission")
        design["columns"][1]["name"] = "headline"
        design["columns"].insert(2, must("mood", default=cell("calm")))
        self.call("file_save", path="views/board.sql", text=None)
        self.change(design, renames=dict(headline="title"))
        reply = self.call("changes")
        self.assertEqual((reply["rows"], reply["schema"][0]["items"]), ([], ["title → headline", "Add mood · TEXT"]))
        self.apply("update", "mission", "relay", mood="wild")
        row, = self.call("changes")["rows"]
        self.assertEqual((row["columns"], "mood" in row["before"], "'wild'" in row["sql_after"]), (["mood"], False, True))
        self.call("change_revert", id=row["id"])
        self.assertEqual(self.row("mission", "relay")["mood"], "calm")
        self.assertEqual([f["id"] for f in self.call("changes")["files"]], ["file:views/board.sql"])

    def test_a_new_index_changes_no_rows(self):
        design = self.design("crew")
        design["columns"][1]["indexed"] = True
        self.change(design)
        reply = self.call("changes")
        self.assertEqual((reply["rows"], reply["schema"][0]["items"]), ([], ["Change index of wins"]))
        self.apply("update", "crew", "zenith", wins=5)
        self.assertEqual([(r["label"], r["kind"]) for r in self.call("changes")["rows"]], [("zenith", "Edited")])

    def test_json_difference(self):
        self.assertEqual(json_difference('{"a":1.0,"b":[1,2],"c":"x"}', '{"b":[1],"a":true,"c":"y","d":{ }}'),
                         [["$.a", "1.0", "true"], ["$.b[1]", "2", "(missing)"], ["$.c", '"x"', '"y"'], ["$.d", "(missing)", "{}"]])
        self.assertEqual(json_difference('{"b": 1.1, "2": 100, "a": "A"}', '{ "2":1e2,"b":1.10,\n"a":"\\u0041","n":[1.50, {"x" : null}]}'),
                         [["$.b", "1.1", "1.10"], ['$."2"', "100", "1e2"], ["$.a", '"A"', '"\\u0041"'], ["$.n", "(missing)", '[1.50,{"x":null}]']])
        self.assertEqual(json_difference('[1, {"a":2}]', '[1,{"a" : 2}]'), [])


class Files(Project):
    contract = dict(id="crews", version=3, mode="read", cardinality="many", parameters=[], columns=[dict(id="a", alias="id", type="text", pin="json")])

    def query(self, sql="SELECT id FROM crew ORDER BY id;", **change):
        return [dict(path="queries/crews.sql", text=sql), dict(path="queries/crews.contract.json", text=json.dumps(dict(self.contract, **change)))]

    def test_save_check_undo_and_publish(self):
        reply = self.call("file_save", files=self.query())
        self.assertEqual((reply["paths"], reply["can_undo"]), (["queries/crews.sql", "queries/crews.contract.json"], True))
        self.assertTrue(next(q for q in self.call("overview")["queries"] if q["id"] == "crews")["draft"])
        self.assertEqual(self.call("query_run", id="crews")["count"], 2)
        self.assertEqual(self.call("file_read", paths=["queries/crews.sql"])["files"], {"queries/crews.sql": "SELECT id FROM crew ORDER BY id;\n"})
        self.assertEqual(set(self.call("file_read", folder="policies")["files"]), {"policies/pilot.policy.json"})
        self.call("undo")
        self.refuse("does not exist", "file_read", paths=["queries/crews.sql"])
        self.call("redo")
        self.assertEqual(self.call("changes")["changes"], dict(rows=0, schema=0, files=2, total=2))
        self.assertEqual(self.publish()["queries/crews.sql"], "SELECT id FROM crew ORDER BY id;\n")
        self.call("file_save", files=[dict(path=i["path"], text=None) for i in self.query()])
        self.assertNotIn("queries/crews.sql", self.publish())

    def test_refusals(self):
        good = json.dumps(POLICY)
        for reason, request in [
                ("queries/crews.sql: no such table", dict(files=self.query("SELECT id FROM absent;"))), ("contract", dict(files=self.query()[:1])),
                ("Only a text pin", dict(files=self.query("SELECT wins AS id FROM crew;", columns=[dict(id="a", alias="id", type="int64", pin="json")]))),
                ("Invalid contract", dict(files=self.query(version=0))), ("Expected different files", dict(files=self.query()[:1] * 2)),
                ("not a file that the editor writes", dict(path="schema/crew.sql", text="x")), ("not a file that", dict(path="views/a/b.sql", text="x")),
                ("not a file that", dict(path="../views/a.sql", text="x")), ("Invalid SQL id", dict(path="views/Bad.sql", text="x")),
                ("reserves the name", dict(path="views/con.sql", text="x")), ("does not exist", dict(path="views/none.sql", text=None)),
                ("changed since it was opened", dict(path="views/board.sql", text="x", expected="old")),
                ("changed since it was opened", dict(path="views/board.sql", text="x", expected=None)),
                ("conflict markers", dict(path="views/board.sql", text="<<<<<<< a\n")), ("0002_add_column", dict(path="migrations/add.sql", text="SELECT 1;")),
                ("Incomplete SQL|Missing SQL", dict(path="migrations/0002_x.sql", text="-- nothing")),
                ("views/board.sql: ", dict(path="views/board.sql", text="CREATE VIEW board AS SELECT nothing FROM mission;")),
                ("not authorized", dict(path="views/board.sql", text="DROP TABLE mission;")),
                ("name its own table", dict(path="policies/log.policy.json", text=good))]:
            with self.subTest(reason=reason):
                self.refuse(reason, "file_save", **request)
        self.call("file_save", path="migrations/0002_x.sql", text="SELECT 1;")
        self.refuse("same number", "file_save", path="migrations/0002_y.sql", text="SELECT 1;")

    def test_policies(self):
        state = build(read_tree(self.src)).state
        check = lambda **change: check_policy("policies/pilot.policy.json", json.dumps({**POLICY, **change}), state)
        check(json_columns=[], rows="open = 1")
        for reason, change in [("does not know", dict(extra=1)), ("positive version", dict(version=0)), ("list the key", dict(key=["name"])),
                               ("unknown column x", dict(columns=["id", "x"])), ("does not publish", dict(column_audiences=dict(crew_id="owner"))),
                               ("Give pilot.name an index", dict(audience=dict(kind="owner", owner_column="name"))),
                               ("needs an audience", dict(audience=None)), ("does not publish", dict(fields=[dict(column="crew_id")]))]:
            with self.subTest(reason=reason), self.assertRaisesRegex(ValueError, reason):
                check(**change)
        with self.assertRaisesRegex(ValueError, "ships with the game"):
            check_policy("policies/region.policy.json", json.dumps(dict(POLICY, table="region")), state)

    def test_a_file_that_both_sides_changed(self):
        view = self.src / "views/board.sql"
        mine = "CREATE VIEW board AS SELECT id AS mine FROM mission;\n"
        self.call("file_save", path="policies/pilot.policy.json", text=json.dumps(dict(POLICY, version=2)))
        path = self.src / "policies/pilot.policy.json"
        path.write_text(json.dumps(dict(POLICY, version=9)))
        conflict, = self.call("preview")["conflicts"]
        self.assertEqual((conflict["stage"], conflict["column"], '"version": 9' in conflict["source"]), ("file", "policies/pilot.policy.json", True))
        self.assertEqual(self.call("changes")["conflicts"], [conflict])
        self.assertEqual(self.call("overview")["conflicts"], 1)
        with self.assertRaisesRegex(ValueError, "Resolve all"):
            self.call("sync")
        self.call("sync", choices={conflict["id"]: "local"})
        self.assertEqual(parse(path.read_bytes())["version"], 2)
        # A changed view is structure. It has to meet the files on disk before anything else can go on.
        self.call("file_save", path="views/board.sql", text=mine)
        view.write_text(view.read_text() + "-- note\n")
        with self.assertRaisesRegex(ValueError, "Merge the changes first"):
            self.call("page")
        self.assertEqual(self.call("merge")["conflicts"], 1)
        self.assertEqual(self.call("page")["draft"], True)
        self.assertEqual([c["column"] for c in self.call("changes")["conflicts"]], ["views/board.sql"])
        self.assertFalse(self.call("discard")["draft"])
        self.assertIsNone(read(self.work / DRAFT))


class Candidate(Project):
    def test_the_editor_can_ask_for_the_tables_it_checks(self):
        whole = self.call("preview", include_candidate=True)
        self.assertEqual(set(whole["candidate"]["tables"]), {"region", "mission", "crew", "pilot", "progress", "log"})
        (self.src / "columns/region.json").write_text('{"table":"region","columns":{"name":{"type":"localized","namespace":"R"}}}')
        part = self.call("preview", include_candidate=True, candidate_tables="declared")
        self.assertEqual(set(part["candidate"]["tables"]), {"region"}, "A JSON column is checked by the tools")
        self.assertEqual(part["candidate_digest"], whole["candidate_digest"], "The digest stands for the whole draft")


class Outputs(Project):
    def test_validate(self):
        self.assertEqual(self.call("validate")["checks"], [["STRICT schema", "Passed"], ["Tables", "6"], ["JSON values checked", "3"], ["Queries and commands", "1"], ["Replication rules", "1"],
                                                          ["Foreign key violations", "0"], ["Integrity check", "OK"]])

    def test_exports_hold_the_whole_draft(self):
        self.apply("update", "crew", "orion", wins=99)
        self.change(dict(table="extra", columns=[column("id")], keys=["id"]))
        wins = {}
        for what, name in (("draft_db", "draft.db"), ("published_db", "published.db"), ("draft_sql", "draft.sql")):
            path = self.root / name
            reply = self.call("export_file", what=what, path=str(path))
            self.assertEqual(reply["size"], path.stat().st_size)
            with closing(sqlite3.connect(":memory:")) as db:
                if what == "draft_sql":
                    db.executescript(path.read_text(encoding="utf-8"))
                else:
                    db.deserialize(path.read_bytes())
                tables = db.execute("SELECT count(*) FROM sqlite_schema WHERE type='table'").fetchone()[0]
                wins[what] = tables, db.execute("SELECT wins FROM crew WHERE id='orion'").fetchone()[0], db.execute("SELECT count(*) FROM board").fetchone()[0]
        self.assertEqual(wins, dict(draft_db=(7, 99, 3), published_db=(6, 6, 3), draft_sql=(7, 99, 3)))
        for reason, request in [("outside", dict(what="draft_db", path=str(self.src / "x.db"))), ("outside", dict(what="draft_db", path=str(self.work / "work.db"))),
                                ("outside", dict(what="draft_db", path=str(self.work / "base/state.json"))), ("Unknown export", dict(what="all", path=str(self.root / "x")))]:
            with self.subTest(reason=reason):
                self.refuse(reason, "export_file", **request)

    def test_a_migration_runs_on_a_copy(self):
        before = (self.work / "work.db").read_bytes()
        reply = self.call("migration_run", sql="ALTER TABLE mission ADD COLUMN mood TEXT;\nUPDATE mission SET reward=1;\nPRAGMA user_version=8;")
        self.assertEqual((reply["before"]["revision"], reply["after"]["revision"], reply["after"]["writes"] - reply["before"]["writes"]), (0, 8, 3))
        changed = [b[1] for a, b in zip(reply["before"]["objects"], reply["after"]["objects"]) if a != b]
        self.assertEqual((changed, [c[1] for c in reply["checks"]]), (["mission"], ["Passed"] * 3))
        self.assertEqual((self.work / "work.db").read_bytes(), before)
        self.assertNotIn("mood", self.call("page", table="mission")["columns"])
        for reason, sql in [("Enter SQL", " "), ("owns the transaction", "COMMIT;"), ("owns the transaction", "ATTACH 'x' AS y;"),
                            ("owns the transaction", "PRAGMA journal_mode=WAL;"), ("Statement 2: no such table", "SELECT 1; DELETE FROM absent;"),
                            ("Foreign key check failed on pilot referencing crew", "DELETE FROM crew;"), ("syntax error", "ALTER nothing;")]:
            with self.subTest(sql=sql):
                self.refuse(reason, "migration_run", sql=sql)


if __name__ == "__main__":
    unittest.main()
