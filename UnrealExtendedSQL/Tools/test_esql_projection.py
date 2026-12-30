"""The projection transport uses SQLite in memory. The regular Workbench owns every published byte."""
import base64
from contextlib import closing
import json
import sqlite3
import unittest

from esql_publish import DRAFT, RECORD
from esql_testing import Project, project_files

BLANK = """
CREATE TABLE zone(id TEXT PRIMARY KEY, name TEXT NOT NULL) STRICT;
CREATE TABLE entry(id TEXT PRIMARY KEY, title TEXT NOT NULL, region TEXT REFERENCES zone(id),
    reward INTEGER, weight REAL, goals TEXT CHECK(json_valid(goals))) STRICT;
CREATE TABLE scratch(id INTEGER PRIMARY KEY);
"""

VIEWS = """
CREATE VIEW bridge_entry AS SELECT id,title,region,reward,weight,goals FROM mission;
CREATE TRIGGER bridge_insert INSTEAD OF INSERT ON bridge_entry BEGIN
    INSERT INTO mission(id,title,region,reward,weight,goals) VALUES(NEW.id,NEW.title,NEW.region,NEW.reward,NEW.weight,json(NEW.goals));
END;
CREATE TRIGGER bridge_change INSTEAD OF UPDATE ON bridge_entry WHEN NEW.title <> 'ignored' BEGIN
    UPDATE mission SET title=NEW.title,region=NEW.region,reward=NEW.reward,weight=NEW.weight,goals=json(NEW.goals) WHERE id=OLD.id;
END;
CREATE TRIGGER bridge_delete INSTEAD OF DELETE ON bridge_entry BEGIN
    DELETE FROM mission WHERE id=OLD.id;
END;
"""


def image(sql, initial=None):
    with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
        if initial:
            db.deserialize(base64.b64decode(initial))
        db.executescript(sql)
        return base64.b64encode(db.serialize()).decode("ascii")


class Projection(Project):
    def files(self):
        files = project_files()
        profile = json.loads(files["profile.json"])
        profile["projections"] = {"bridge_": {"sources": {"zone": "region"}}}
        files["profile.json"] = json.dumps(profile) + "\n"
        files["views/bridge.sql"] = VIEWS
        return files

    def setUp(self):
        super().setUp()
        self.request = dict(prefix="bridge_", template=image(BLANK))
        self.opened = self.call("projection_open", **self.request)
        self.save = dict(self.request, expected_revision=self.opened["revision"])

    def edit(self, sql):
        return image(sql, self.opened["image"])

    def test_first_open_and_no_changes(self):
        self.work = self.root / "another"
        opened = self.call("projection_open", **self.request)
        with closing(sqlite3.connect(":memory:")) as db:
            db.deserialize(base64.b64decode(opened["image"]))
            self.assertEqual((120, 1.5), db.execute("SELECT reward,weight FROM entry WHERE id='beacon'").fetchone() or ())
        reply = self.call("projection_apply", **self.request, expected_revision=opened["revision"], image=opened["image"])
        self.assertEqual((0, [], opened["revision"]), (reply["changed_rows"], reply["changed_tables"], reply["revision"]))
        self.assertFalse((self.work / DRAFT).exists())

    def test_one_undoable_draft_then_publish(self):
        before = (self.src / "rows/mission.rows.sql").read_bytes()
        changed = self.edit("""
            INSERT INTO zone VALUES('sea','Sea');
            UPDATE entry SET title='A new name', weight=2, goals='[ { "count": 2 } ]' WHERE id='beacon';
            INSERT INTO entry VALUES('island','Go','sea',17,NULL,'[]');
            DELETE FROM entry WHERE id='survey';
        """)
        trial = self.call("projection_apply", **self.save, image=changed, validate_only=True)
        self.assertFalse((self.work / DRAFT).exists())
        result = self.call("projection_apply", **self.save, image=changed)
        self.assertEqual(4, trial["changed_rows"])
        self.assertEqual(["mission", "region"], result["changed_tables"])
        self.assertEqual(before, (self.src / "rows/mission.rows.sql").read_bytes())
        self.assertEqual("2.0", self.row("mission", "beacon")["weight"])
        self.assertIsNone(self.row("mission", "survey"))
        self.call("undo")
        self.assertIsNone(self.row("mission", "island"))
        self.assertIsNone(self.row("region", "sea"))
        self.assertIsNotNone(self.row("mission", "survey"))
        redone = self.call("redo")
        self.refuse("pending changes", "projection_open", **self.request)
        done = self.call("sync", expected_revision=redone["revision"])
        after = self.call("projection_open", **self.request)
        self.assertEqual(after["source_revision"], done["published_revision"])
        self.assertEqual("sea", self.row("mission", "island")["region"])
        self.assertNotEqual(before, (self.src / "rows/mission.rows.sql").read_bytes())

    def test_stale_or_unreviewed(self):
        self.refuse("revision", "projection_apply", **self.request, image=self.opened["image"])
        changed = self.edit("UPDATE entry SET reward=21")
        saved = self.apply("update", "mission", "relay", reward=31)
        self.refuse("inputs changed", "projection_apply", **self.save, image=changed)
        self.refuse("pending changes", "projection_apply", **self.request, expected_revision=saved["revision"], image=changed)

    def change_source(self):
        path = self.src / "rows/region.rows.sql"
        content = path.read_bytes().replace(b"'Dusk'", b"'Sunset'")
        self.assertIn(b"'Sunset'", content)
        path.write_bytes(content)
        return path, content

    def test_open_refreshes_clean_workspace_only(self):
        path, changed = self.change_source()
        self.refuse("inputs changed", "projection_apply", **self.save, image=self.opened["image"])
        fresh = self.call("projection_open", **self.request)
        self.assertNotEqual(self.opened["revision"], fresh["revision"])
        self.assertEqual(self.call("init")["revision"], fresh["revision"])
        with closing(sqlite3.connect(":memory:")) as db:
            db.deserialize(base64.b64decode(fresh["image"]))
            self.assertEqual(("Sunset",), db.execute("SELECT name FROM zone WHERE id='dusk'").fetchone())
        self.assertEqual(path.read_bytes(), changed)
        self.assertFalse((self.work / DRAFT).exists())
        saved = self.call("projection_apply", **self.request, expected_revision=fresh["revision"],
                          image=image("UPDATE zone SET name='Night' WHERE id='dusk'", fresh["image"]))
        self.assertEqual(["region"], saved["changed_tables"])

    def test_source_changes_leave_existing_draft_in_place(self):
        self.apply("update", "mission", "relay", reward=31)
        self.change_source()
        before = (self.work / "work.db").read_bytes()
        self.refuse("pending changes", "projection_open", **self.request)
        self.assertEqual(before, (self.work / "work.db").read_bytes())

    def test_trigger_cannot_edit_a_locked_backing_table(self):
        path = self.src / "profile.json"
        profile = json.loads(path.read_bytes())
        profile["databases"]["catalog"]["manual_tables"] = ["mission"]
        path.write_text(json.dumps(profile) + "\n", encoding="utf-8")
        current = self.call("projection_open", **self.request)
        self.refuse("manual_tables", "projection_apply", **self.request, expected_revision=current["revision"],
                    image=image("UPDATE entry SET reward=4", current["image"]))

    def test_no_op_when_a_view_normalizes_json(self):
        result = self.call("projection_apply", **self.save, image=self.edit(
            """UPDATE entry SET goals='[ { "count": 1 } ]' WHERE id='beacon'"""))
        self.assertEqual(0, result["changed_rows"])
        self.assertFalse((self.work / DRAFT).exists())

    def test_modified_working_database(self):
        with closing(sqlite3.connect(self.work / "work.db", isolation_level=None)) as db:
            db.execute("UPDATE mission SET reward=15 WHERE id='beacon'")
        self.refuse("pending changes", "projection_open", **self.request)
        self.refuse("inputs changed", "projection_apply", **self.save, image=self.opened["image"])
        self.change_source()
        self.refuse("pending changes", "projection_open", **self.request)

    def test_pending_publication(self):
        (self.work / RECORD).write_text(json.dumps(dict(format=1, root=str(self.src), changes=[])), encoding="utf-8")
        self.refuse("Recover", "projection_open", **self.request)
        self.refuse("Recover", "projection_apply", **self.save, image=self.opened["image"])

    def test_invalid_inputs(self):
        self.refuse("No catalog relations", "projection_open", prefix="other_", template=self.request["template"])
        self.refuse("standalone SQLite", "projection_open", prefix="bridge_", template="YmFk")
        self.refuse("empty", "projection_open", prefix="bridge_", template=self.opened["image"])
        self.refuse("schema changed", "projection_apply", **self.save, image=self.edit("CREATE TABLE extra(id)"))
        self.refuse("unmapped", "projection_apply", **self.save, image=self.edit("INSERT INTO scratch VALUES(1)"))
        self.refuse("missing row", "projection_apply", **self.save, image=self.edit("DELETE FROM zone"))
        self.refuse("round-trip", "projection_apply", **self.save, image=self.edit("UPDATE entry SET title='ignored'"))
        self.refuse("CHECK", "projection_apply", **self.save, image=self.edit("UPDATE entry SET reward=-2"))


if __name__ == "__main__":
    unittest.main()
