"""Starting rows of world tables: the shipped seed, merges, older workspaces and an interrupted publication."""
from contextlib import closing
import json
import shutil
import sqlite3
import unittest

from esql_publish import BASE, DRAFT, RECORD, read
from esql_source import build, cell, compile_tree, digest, encoded, inserts, parse, read_tree
from esql_testing import Project, project_files
from test_esql import child


class World(Project):
    def test_the_seed_makes_a_world_and_can_run_again(self):
        self.apply("update", "crew", "orion", wins=9)
        self.apply("insert", "pilot", id="aa", name="First", crew_id="zenith")
        built = build(self.publish())
        ddl, seed = (built.bundle[name].decode() for name in ("World.sql", "seed.sql"))
        self.assertEqual((ddl + seed).split(), built.ddl.split())
        with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
            # The runtime checks foreign keys on each insert of a memory world that a probe loads from this text.
            db.execute("PRAGMA foreign_keys=ON")
            db.executescript(ddl + seed)
            self.assertEqual(db.execute("SELECT id, wins FROM crew ORDER BY id").fetchall(), [("orion", 9), ("zenith", 4)])
            db.execute("UPDATE crew SET wins=50 WHERE id='orion'")
            db.execute("INSERT INTO log VALUES(9,'played',NULL)")
            db.executescript(seed)
            self.assertEqual(db.execute("SELECT wins FROM crew WHERE id='orion'").fetchone(), (50,), "A second run must keep what a player did")
            self.assertEqual(db.execute("SELECT count(*) FROM log").fetchone(), (3,))
            self.assertEqual(db.execute("PRAGMA foreign_key_check").fetchall(), [])
        with closing(sqlite3.connect(":memory:")) as db:
            db.deserialize(built.image)
            names = {row[0] for row in db.execute("SELECT name FROM sqlite_schema")}
        self.assertFalse(names & {"crew", "pilot", "progress", "log"}, "The shipped catalog must not hold the world")

    def test_rules_for_seed_files(self):
        files = project_files()
        for reason, change in [
                ("has rows from seeds/world.sql", {"seeds/world.sql": "INSERT INTO crew VALUES('nova',1);\n"}),
                ("Missing or unowned", {"seeds/mission.rows.sql": "INSERT INTO mission VALUES(1);\n"}),
                ("Missing or unowned", {"rows/crew.rows.sql": files["seeds/crew.rows.sql"]}),
                ("seeds/log.rows.sql: .*(no such column|syntax)", {"seeds/log.rows.sql": "INSERT INTO log VALUES(nothing);\n"}),
                ("not authorized|prohibited", {"seeds/log.rows.sql": "DELETE FROM crew;\n"}),
                ("pilot refers to a missing row of crew: crew_id = orion", {"seeds/crew.rows.sql": "INSERT INTO crew VALUES('other',1);\n"}),
                ("progress refers to a missing row of mission: mission_id = nothing",
                 {"seeds/progress.rows.sql": "INSERT INTO progress VALUES('ada','nothing',1);\n"})]:
            with self.subTest(reason=reason), self.assertRaisesRegex((ValueError, sqlite3.Error), reason):
                build(dict(files, **change))
        files["profile.json"] = files["profile.json"].replace('"log"', '"log",\n        "loose"')
        files["schema/loose.sql"] = "CREATE TABLE loose(a TEXT) STRICT;\n"
        build(files)
        with self.assertRaisesRegex(ValueError, "loose needs a primary key"):
            build(dict(files, **{"seeds/loose.rows.sql": "INSERT INTO loose VALUES('x');\n"}))

    def test_compile_tree_still_returns_the_catalog_alone(self):
        state, _, ddl = compile_tree(read_tree(self.src))
        self.assertEqual(set(state["tables"]), {"region", "mission"})
        self.assertFalse([row for row in state["schema"] if row[2] in ("crew", "pilot", "progress", "log")])
        self.assertIn('INSERT INTO "crew"', ddl)

    def test_another_program_edits_the_working_file(self):
        self.apply("update", "crew", "orion", wins=7)
        self.external("UPDATE crew SET wins=5 WHERE id='zenith'", "INSERT INTO log VALUES(7,'by hand',NULL)")
        self.assertEqual(self.table("crew"), [["orion", "7"], ["zenith", "5"]])
        self.assertTrue(self.call("overview")["external"])
        self.external("UPDATE crew SET wins=8 WHERE id='orion'")
        conflict, = self.call("preview")["conflicts"]
        self.assertEqual((conflict["table"], conflict["column"], conflict["local"], conflict["source"]), ("crew", "wins", "7", "8"))
        self.call("sync", choices={conflict["id"]: "source"})
        self.assertIn("'orion',8", read_tree(self.src)["seeds/crew.rows.sql"])
        self.external("ALTER TABLE crew ADD COLUMN extra TEXT")
        with self.assertRaisesRegex(ValueError, "Incompatible schema"):
            self.call("preview")

    def test_a_teammate_changes_world_rows_and_schema(self):
        rows = self.src / "seeds/crew.rows.sql"
        self.apply("update", "crew", "orion", wins=7)
        rows.write_bytes(rows.read_bytes().replace(b"'zenith',4", b"'zenith',44").replace(b"'orion',6", b"'orion',66"))
        conflict, = self.call("preview")["conflicts"]
        self.assertEqual((conflict["base"], conflict["local"], conflict["source"]), ("6", "7", "66"))
        self.call("sync", choices={conflict["id"]: "local"})
        self.assertEqual(self.table("crew"), [["orion", "7"], ["zenith", "44"]])
        # A table nobody edited here takes its new columns over, and one with edits stops the merge.
        (self.src / "schema/log.generated.sql").unlink()
        (self.src / "schema/log.sql").write_text("CREATE TABLE log(event INTEGER PRIMARY KEY, text TEXT, pilot_id TEXT, mood TEXT) STRICT;\n")
        (self.src / "seeds/log.rows.sql").write_text("INSERT INTO log VALUES(1,'New',NULL,'calm');\n")
        self.assertEqual(self.call("overview")["incoming"], ["schema/log.generated.sql", "schema/log.sql", "seeds/log.rows.sql"])
        self.assertEqual(self.call("sync")["files"], [])
        self.assertEqual(self.table("log"), [["1", "New", "", "calm"]])
        self.apply("update", "log", 1, mood="wild")
        (self.src / "schema/log.sql").write_text("CREATE TABLE log(event INTEGER PRIMARY KEY, text TEXT) STRICT;\n")
        (self.src / "seeds/log.rows.sql").write_text("INSERT INTO log VALUES(1,'New');\n")
        with self.assertRaisesRegex(ValueError, "source files changed log, which has edited rows"):
            self.call("preview")

    def test_a_workspace_from_before_world_rows_goes_on(self):
        edited = self.call("edit", table="mission", key=[cell("beacon")], column="reward", value=cell(5))
        base, draft = parse(read(self.work / BASE)), parse(read(self.work / DRAFT))
        world = {"crew", "pilot", "progress", "log"}

        def older(state):
            return dict(schema=[row for row in state["schema"] if row[2] not in world],
                        tables={t: info for t, info in state["tables"].items() if t not in world})

        base["state"] = older(base["state"])
        base["digest"] = digest(encoded(base["state"]))
        del base["format"]
        image = build(read_tree(self.src)).image
        base["image"] = digest(image)
        (self.work / "work.db").write_bytes(image)
        (self.work / BASE).write_bytes(encoded(base))
        for key in ("before", "after"):
            draft[key] = older(draft[key])
        frames = [dict(state=older(frame["state"]), designs={}, visuals={}, accepted={}) for frame in draft["undo"]]
        (self.work / DRAFT).write_bytes(encoded(dict(before=draft["before"], after=draft["after"], designs={}, visuals={}, accepted={},
                                                     undo=frames, redo=[], source_revision=draft["source_revision"])))
        page = self.call("page", table="mission")
        self.assertEqual((page["rows"], page["sql"], page["can_undo"]), (edited["rows"], edited["sql"], True))
        self.assertEqual(self.table("crew"), [["orion", "6"], ["zenith", "4"]])
        self.apply("update", "crew", "orion", wins=1)
        self.call("undo"), self.call("undo")
        self.assertEqual(self.row("mission", "beacon")["reward"], "120")
        self.call("redo"), self.call("redo")
        published = self.publish()
        self.assertIn("'orion',1", published["seeds/crew.rows.sql"])
        self.assertEqual(parse(read(self.work / BASE))["format"], 2)
        self.assertEqual(self.call("sync")["files"], [])

    def test_the_first_draft_format_with_a_design_and_a_suggestion(self):
        design = dict(table="badge", columns=[dict(name="id", type="TEXT"), dict(name="data", type="TEXT", json=True)], keys=["id"], references=[])
        state = parse(read(self.work / BASE))["state"]
        after = json.loads(json.dumps(state))
        from esql_schema import ddl
        after["schema"] = sorted(after["schema"] + [["table", "badge", "badge", ddl(design).strip().rstrip(";")]], key=lambda r: r[:2])
        after["tables"]["badge"] = dict(columns=["id", "data"], types=["TEXT", "TEXT"], keys=["id"], rows=[[cell("a"), cell("{}")]])
        old = dict(designs={}, visuals={}, accepted={})
        (self.work / "drafts").mkdir(exist_ok=True)
        (self.work / DRAFT).write_bytes(encoded(dict(
            before=state, after=after, designs=dict(badge=design), visuals={}, accepted=dict(region=dict(name=dict(type="localized", namespace="R"))),
            undo=[dict(old, state=state)], redo=[], source_revision=self.call("status") and self.call_revision())))
        self.assertEqual(self.table("badge"), [["a", "{}"]])
        published = self.publish()
        self.assertIn('"json":true', published["schema/badge.generated.sql"])
        self.assertEqual(parse(published["columns/region.json"])["columns"], {"name": {"type": "localized", "namespace": "R"}})
        self.assertEqual(parse(published["profile.json"])["databases"]["catalog"]["tables"], ["region", "mission", "badge"])

    def call_revision(self):
        from esql_source import manifest
        return manifest(read_tree(self.src))["revision"]


class Interrupted(Project):
    def draft(self):
        """World rows, a deleted file, a new table, a query and a policy in one publication."""
        self.apply("update", "crew", "orion", wins=77)
        self.apply("delete", "log", 1), self.apply("delete", "log", 2)
        self.change(dict(table="badge", columns=[dict(name="id", type="TEXT")], keys=["id"]), storage="world")
        self.call("file_save", files=[dict(path="queries/crews.sql", text="SELECT id FROM crew;"), dict(
            path="queries/crews.contract.json", text=json.dumps(dict(id="crews", version=2, mode="read", cardinality="many", parameters=[],
                                                                   columns=[dict(id="a", alias="id", type="text", pin="localized")])))])
        self.call("file_save", path="policies/pilot.policy.json", text=None)
        self.call("file_save", path="migrations/0002_badge.sql", text="CREATE TABLE badge(id TEXT PRIMARY KEY) STRICT;")

    def test_every_step_can_be_finished(self):
        self.draft()
        shutil.copytree(self.root, self.root.parent / (self.root.name + "-start"))
        start = self.root.parent / (self.root.name + "-start")
        self.addCleanup(shutil.rmtree, start, True)
        expected, step = self.publish(), 0
        self.assertNotIn("seeds/log.rows.sql", expected)
        self.assertNotIn("policies/pilot.policy.json", expected)
        self.assertIn("migrations/0002_badge.sql", expected)
        steps = 12
        for step in range(1, steps + 1):
            with self.subTest(step=step):
                for folder in (self.src, self.work):
                    shutil.rmtree(folder)
                    shutil.copytree(start / folder.name, folder)
                child("""
import os, sys
from pathlib import Path
from esql_work import execute
execute("sync", Path(sys.argv[1]), Path(sys.argv[2]), {}, lambda i: os._exit(83) if i == int(sys.argv[3]) else None)
""", self.src, self.work, str(step), code=83)
                self.assertEqual(len(parse(read(self.work / RECORD))["changes"]), steps)
                self.assertTrue(self.call("overview")["pending"])
                with self.assertRaisesRegex(ValueError, "Recover"):
                    self.call("page")
                self.call("recover")
                self.assertEqual(read_tree(self.src), expected)
                self.assertEqual(self.table("crew")[0], ["orion", "77"])
                self.assertEqual(self.call("preview")["files"], [])


class DerivedSeed(Project):
    def files(self):
        files = project_files()
        del files["seeds/log.rows.sql"]
        files["seeds/world.sql"] = (
            "INSERT INTO log(event,text) SELECT row_number() OVER (ORDER BY id),name FROM catalog.region;\n")
        return files

    def test_catalog_edit_recalculates_seed_without_authoring_a_second_row(self):
        self.apply("insert", "region", id="vale", name="Vale")
        self.apply("update", "region", "vale", name="Valley")
        self.call("undo", table="region")
        self.call("redo", table="region")
        plan = self.call("preview")
        self.assertEqual(plan["files"], [str(self.src / "rows/region.rows.sql")])
        published = self.publish()
        self.assertNotIn("seeds/log.rows.sql", published)
        self.assertEqual(published["seeds/world.sql"], self.files()["seeds/world.sql"])
        self.assertEqual(self.row("log", 3)["text"], "Valley")
        self.assertEqual(self.call("preview")["files"], [])
        with closing(sqlite3.connect(self.work / "work.db")) as db:
            self.assertEqual(db.execute("SELECT text FROM log WHERE event=3").fetchone(), ("Valley",))
        self.apply("delete", "region", "vale")
        self.publish()
        self.assertIsNone(self.row("log", 3))

    def test_external_seed_edits_are_still_refused(self):
        self.external("UPDATE log SET text='external' WHERE event=1")
        with self.assertRaisesRegex(ValueError, "Created by seeds/world.sql"):
            self.call("preview")


class Defaults(unittest.TestCase):
    def test_parents_come_first_and_circles_do_not_hang(self):
        files = {"profile.json": encoded(dict(format=1, id="order", databases=dict(
            catalog=dict(storage="image", tables=["a"]), world=dict(storage="memory", tables=["b_child", "c_parent", "x", "y"])))).decode(),
            "schema/a.sql": "CREATE TABLE a(id TEXT PRIMARY KEY NOT NULL) STRICT;",
            "schema/b_child.sql": "CREATE TABLE b_child(id TEXT PRIMARY KEY NOT NULL, up TEXT REFERENCES c_parent(id)) STRICT;",
            "schema/c_parent.sql": "CREATE TABLE c_parent(id TEXT PRIMARY KEY NOT NULL) STRICT;",
            "schema/x.sql": "CREATE TABLE x(id TEXT PRIMARY KEY NOT NULL, y TEXT REFERENCES y(id)) STRICT;",
            "schema/y.sql": "CREATE TABLE y(id TEXT PRIMARY KEY NOT NULL, x TEXT REFERENCES x(id)) STRICT;"}
        for table, row in dict(b_child=("b", "c"), c_parent=("c",), x=("1", "1"), y=("1", "1")).items():
            columns = dict(b_child=["id", "up"], c_parent=["id"], x=["id", "y"], y=["id", "x"])[table]
            files[f"seeds/{table}.rows.sql"] = inserts(table, dict(columns=columns, rows=[[cell(v) for v in row]]))
        seed = build(files).bundle["seed.sql"].decode()
        self.assertLess(seed.index('"c_parent"'), seed.index('"b_child"'))


if __name__ == "__main__":
    unittest.main()
