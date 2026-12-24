"""The data of the Replication tab, and replication rules as files of a draft."""
from contextlib import closing
import json
from pathlib import Path
import sqlite3
import unittest

from esql_source import build, read_tree
from test_esql import Workspace as _Fixture

SAMPLE = Path(__file__).resolve().parents[1] / "Samples/Expedition"
PILOT = "policies/pilot.policy.json"


class Policies(unittest.TestCase):
    setUp = _Fixture.setUp
    call = _Fixture.call

    def sample(self):
        self.src, self.work = SAMPLE, self.root / "sample"
        self.db = self.root / "rows.db"
        self.call("overview")

    def data(self, **req):
        return self.call("policy_data", path=str(self.db), **req)

    def save(self, change, table="pilot"):
        path = f"policies/{table}.policy.json"
        rule = json.loads(self.call("file_read", paths=[path])["files"][path])
        change(rule)
        return self.call("file_save", path=path, text=json.dumps(rule, indent=2) + "\n")

    def test_rules_schema_and_rows_come_together(self):
        self.sample()
        reply = self.data()
        self.assertEqual({"pilot", "progress", "crew_state"}, set(reply["policies"]))
        self.assertEqual(reply["policies"], reply["published"])
        self.assertIn('CREATE TABLE "pilot"', reply["schema"])
        self.assertNotIn('CREATE TABLE "mission"', reply["schema"])  # Only the world is replicated.
        self.assertNotIn("INSERT", reply["schema"])
        self.assertEqual(build(read_tree(SAMPLE)).bundle["World.sql"].decode(), reply["schema"])  # What the game compiles its rules with.
        with closing(sqlite3.connect(self.db)) as db:
            self.assertEqual([("ada",), ("bo",), ("mina",)], db.execute("SELECT id FROM pilot ORDER BY id").fetchall())
            self.assertEqual(16, db.execute("SELECT count(*) FROM mission").fetchone()[0])

    def test_known_rows_are_not_written_again(self):
        self.sample()
        first = self.data()
        self.db.unlink()
        self.save(lambda rule: rule.update(version=2))
        second = self.data(rows=first["rows"])
        self.assertEqual((first["rows"], False), (second["rows"], second["written"]))
        self.assertFalse(self.db.exists())
        self.assertNotEqual(first["revision"], second["revision"])
        self.assertEqual(2, json.loads(second["policies"]["pilot"])["version"])
        self.assertEqual(1, json.loads(second["published"]["pilot"])["version"])
        self.call("row_apply", table="pilot", op="update", key=[dict(type="text", value="bo")],
                  values=dict(display_name=dict(type="text", value="Bobby")))
        third = self.data(rows=first["rows"])
        self.assertTrue(third["written"])
        with closing(sqlite3.connect(self.db)) as db:
            self.assertEqual("Bobby", db.execute("SELECT display_name FROM pilot WHERE id='bo'").fetchone()[0])
        self.call("undo")
        self.assertEqual(first["rows"], self.data()["rows"])

    def test_the_file_stays_out_of_the_project(self):
        self.sample()
        for path in (SAMPLE / "rows.db", self.work / "rows.db"):
            with self.assertRaisesRegex(ValueError, "outside of the project"):
                self.call("policy_data", path=str(path))
            self.assertFalse(path.exists())

    def test_a_rule_is_checked_before_it_becomes_a_draft(self):
        self.sample()
        for change, reason in (
                (lambda r: r["audience"].update(owner_column="display_name"), "Give pilot.display_name an index"),
                (lambda r: r.update(preview_only=True), "a member that the runtime does not know"),
                (lambda r: r.update(version=0), "positive version"),
                (lambda r: r.update(key=["crew_id"]), "must list the key"),
                (lambda r: r["columns"].append("bogus"), "unknown column bogus")):
            with self.assertRaisesRegex(ValueError, reason):
                self.save(change)
        self.assertEqual(0, self.call("overview")["changes"]["total"])

    def test_undo_redo_and_a_rule_for_a_table_without_one(self):
        self.sample()
        rule = dict(table="audit_log", version=1, key=["event_id"], columns=["event_id"],
                    audience=dict(kind="owner", owner_column="pilot_id", group_columns={}),
                    column_audiences={}, json_columns=[], fields=[], branch_limits=[])
        path = "policies/audit_log.policy.json"
        self.call("file_save", path=path, text=json.dumps(rule, indent=2) + "\n", expected=None)
        self.assertIn("audit_log", self.data()["policies"])
        self.assertNotIn("audit_log", self.data()["published"])
        self.call("undo")
        self.assertNotIn("audit_log", self.data()["policies"])
        self.call("redo")
        self.assertIn("audit_log", self.data()["policies"])
        with self.assertRaisesRegex(ValueError, "changed since it was opened"):
            self.call("file_save", path=path, text=None, expected="something else")
        self.call("file_save", path=path, text=None)
        self.assertEqual(0, self.call("overview")["changes"]["total"])


del _Fixture


if __name__ == "__main__":
    unittest.main()
