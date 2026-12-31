"""Regression fixtures for schema rehearsal, mixed drafts and publication recovery."""
from pathlib import Path
import os
import sqlite3
import unittest
from unittest.mock import patch

from esql_publish import DRAFT
from esql_source import cell, compile_tree, decode, encoded, parse, read_tree
from test_esql import Workspace as _Fixture


def linked():
    return dict(table="links", columns=[
        dict(name="id", type="TEXT"),
        dict(name="mission", type="TEXT", not_null=True),
        dict(name="settings", type="TEXT", json=True, default=cell('{"test":[1, 2]}')),
        dict(name="details", type="TEXT", json=True, default=cell('{"untouched":true}')),
    ], keys=["id"], references=[dict(columns=["mission"], table="mission", target=["id"])])


class Schema(unittest.TestCase):
    setUp = _Fixture.setUp
    call = _Fixture.call
    edit = _Fixture.edit

    def apply(self, design):
        review = self.call("schema_preview", design=design)
        return self.call("schema_apply", design=design, expected_revision=review["revision"])

    def create(self):
        self.call("init")
        self.apply(linked())
        return self.call("import", table="links", columns=["id", "mission"], insert=True,
                         rows=[[cell(x), cell("a1")] for x in ("a", "b")])

    def test_rehearsal_draft_history_and_clean_export(self):
        pristine = read_tree(self.src)
        page = self.create()
        self.assertIn(dict(table="mission", target=["id"]), self.call("schema_info")["parents"])
        self.assertEqual(page["metadata"]["foreign_keys"], linked()["references"])
        self.assertEqual(page["rows"][0][3], cell('{"untouched":true}'))
        self.assertEqual(page["saved_keys"], [])
        self.assertEqual(self.call("page", table="links")["revision"], page["revision"])
        edited = self.call("json_edit", table="links", key=[cell("a")], column="settings", path=["test", "1"], raw="5")
        self.assertEqual(edited["rows"][0][2], cell('{"test":[1, 5]}'))
        self.assertEqual(edited["rows"][0][3], page["rows"][0][3])
        design = linked()
        design["keys"] = ["mission", "id"]
        design["columns"].append(dict(name="status", type="TEXT", not_null=True, default=cell("Iâ€™m 'ready'")))
        migrated = self.apply(design)
        self.assertTrue(migrated["can_undo"])
        self.assertEqual(migrated["rows"][0][-1], cell("Iâ€™m 'ready'"))
        self.assertEqual(self.call("undo", table="links")["rows"], edited["rows"])
        self.assertTrue(self.call("init")["can_redo"])
        self.assertEqual(self.call("redo", table="links")["rows"], migrated["rows"])
        self.assertEqual(read_tree(self.src), pristine)
        plan = self.call("preview", include_candidate=True)
        self.assertEqual({Path(p).name for p in plan["files"]},
                         {"links.generated.sql", "links.rows.sql", "links.json", "profile.json"})
        self.assertEqual(plan["candidate"]["tables"]["links"]["rows"], migrated["rows"])
        with self.assertRaisesRegex(ValueError, "checkout"):
            self.call("sync", checked_out=plan["files"][1:])
        self.call("sync", expected_revision=plan["revision"], checked_out=plan["files"])
        after = read_tree(self.src)
        for path, text in pristine.items():
            if path != "profile.json":
                self.assertEqual(after[path], text)
        self.assertEqual(self.call("schema_info", table="links")["design"], design)
        self.assertEqual(self.call("sync")["files"], [])
        self.assertEqual(read_tree(self.src), after)
        self.assertEqual(len(self.call("page", table="links")["saved_keys"]), 2)
        self.assertFalse(self.call("page")["can_undo"])

    def test_failed_changes_leave_draft_exact(self):
        page = self.create()
        draft = self.work / DRAFT
        content = draft.read_bytes()
        for case in ("duplicate", "type", "drop", "foreign", "default", "missing"):
            design = linked()
            if case == "duplicate":
                design["keys"] = ["mission"]
            elif case == "type":
                design["columns"][0]["type"] = "INTEGER"
            elif case == "drop":
                design["columns"].pop()
            elif case == "foreign":
                design["references"][0]["target"] = ["title"]
            elif case == "default":
                design["columns"][2]["default"] = cell("invalid")
            elif case == "missing":
                design["references"][0]["table"] = "absent"
            with self.subTest(case=case), self.assertRaises((ValueError, sqlite3.Error)):
                self.call("schema_preview", design=design)
            self.assertEqual(draft.read_bytes(), content)
        for key, parent in (("a", "a2"), ("c", "unknown")):
            with self.assertRaises((ValueError, sqlite3.Error)):
                self.call("import", table="links", columns=["id", "mission"], insert=True, rows=[[cell(key), cell(parent)]])
            self.assertEqual(draft.read_bytes(), content)
        with self.assertRaises(ValueError):
            self.call("edit", table="links", key=[cell("a")], column="details", value=cell("{"))
        self.assertEqual(draft.read_bytes(), content)
        self.assertEqual(self.call("page", table="links")["rows"], page["rows"])

    def test_existing_table_keeps_dependent_objects_and_converts_exact_numbers(self):
        self.create()
        design = linked()
        design["columns"].extend([dict(name="perk", type="TEXT", default=cell("k")),
                                  dict(name="weight", type="INTEGER", default=cell(3))])
        self.apply(design)
        self.call("sync")
        view = self.src / "views" / "weights.sql"
        view.parent.mkdir(exist_ok=True)
        manual = (b"CREATE VIEW weights AS SELECT id, weight FROM links;\n"
                  b"CREATE INDEX links_weight ON links(weight); -- property of the project\n")
        view.write_bytes(manual)
        # The new project-owned objects are part of this author's retained base.
        self.work = self.root / "with_dependencies"
        self.call("init")
        design["columns"][-1].update(type="REAL", default=cell(5.5))
        design["references"].append(dict(columns=["perk"], table="perk", target=["id"]))
        design["keys"] = ["mission", "id"]
        revised = self.apply(design)
        self.assertEqual(revised["rows"][0][-1], cell(3.0))
        self.assertEqual(revised["metadata"]["foreign_keys"], design["references"])
        self.call("import", table="links", columns=["id", "mission"], insert=True, rows=[[cell("c"), cell("a2")]])
        candidate = self.call("preview", include_candidate=True)["candidate"]
        self.assertEqual(candidate["tables"]["links"]["rows"][-1][-1], cell(5.5))
        self.call("sync")
        self.assertEqual(view.read_bytes(), manual)
        self.assertEqual(self.call("init", table="links")["keys"], ["mission", "id"])
        self.assertEqual(self.call("preview", include_candidate=True)["candidate"], candidate)
        self.assertEqual(self.call("sync")["files"], [])

    def test_manual_objects_and_stale_review(self):
        path = self.src / "schema" / "mission.sql"
        original = path.read_bytes() + b"\nCREATE INDEX mission_title ON mission(title);\n"
        path.write_bytes(original)
        self.call("init")
        manual = self.call("schema_info", table="mission")
        self.assertFalse(manual["managed"])
        proposal = self.call("schema_preview", design=manual["design"])
        self.assertTrue(proposal["manual"])
        with self.assertRaisesRegex(ValueError, "changed"):
            self.call("schema_apply", design=manual["design"], expected_revision=proposal["revision"])
        design = linked()
        review = self.call("schema_preview", design=design)
        self.edit()
        with self.assertRaisesRegex(ValueError, "changed"):
            self.call("schema_apply", design=design, expected_revision=review["revision"])
        self.apply(design)
        self.call("sync")
        self.assertEqual(path.read_bytes(), original)
        generated = self.src / "schema" / "links.generated.sql"
        generated.write_bytes(generated.read_bytes() + b"-- keep this comment\n")
        self.assertFalse(self.call("schema_info", table="links")["managed"])

    def test_trial_edits_extensions_and_stopped_publication(self):
        path = self.src / "columns" / "mission.json"
        path.parent.mkdir()
        path.write_bytes(encoded(dict(table="mission", columns={
            "reward": dict(type="extension", id="credits", version=1)})))
        initial = self.call("init")
        trial = self.edit(validate_only=True, include_candidate=True)
        self.assertEqual(trial["revision"], initial["revision"])
        self.assertEqual(trial["candidate"]["tables"]["mission"]["rows"][0][-1], cell(150))
        self.assertFalse((self.work / DRAFT).exists())
        with self.assertRaisesRegex(ValueError, "Candidate changed"):
            self.edit(expected_revision=trial["revision"], expected_candidate_digest=trial["candidate_digest"], value=cell(99))
        changed = self.edit(expected_revision=trial["revision"], expected_candidate_digest=trial["candidate_digest"])
        self.assertNotEqual(changed["revision"], trial["revision"])
        self.apply(linked())
        plan = self.call("preview")
        with self.assertRaisesRegex(ValueError, "Validate project extensions"):
            self.call("sync")

        def stop(index):
            if index == 2:
                raise RuntimeError("simulated interruption")

        with self.assertRaisesRegex(RuntimeError, "interruption"):
            from esql_work import execute
            execute("sync", self.src, self.work, {"extensions_validated_revision": plan["revision"]}, stop)
        self.assertEqual(set(self.call("status")["files"]), set(plan["files"]))
        self.call("recover", checked_out=plan["files"])
        self.assertEqual(self.call("preview")["files"], [])
        self.assertEqual(self.call("page", table="links")["rows"], [])

    def test_creation_undo_redo_and_branch(self):
        self.call("init")
        self.apply(linked())
        undone = self.call("undo", table="links")
        self.assertFalse(undone["draft"])
        self.assertNotIn("links", undone["tables"])
        self.assertTrue(self.call("init")["can_redo"])
        self.assertIn("links", self.call("redo")["tables"])
        self.call("undo")
        self.assertFalse(self.edit()["can_redo"])
        with self.assertRaisesRegex(ValueError, "Nothing"):
            self.call("redo")

    def test_exact_real_defaults_and_untyped_exchange(self):
        self.call("init")
        design = linked()
        design["columns"].append(dict(name="distance", type="REAL", default=cell(90)))
        self.apply(design)
        insert = dict(table="links", columns=["id", "mission"], insert=True, rows=[[cell("a"), cell("a1")]])
        page = self.call("import", **insert)
        self.assertEqual(page["rows"][0][-1], cell(90.0))
        draft = self.work / DRAFT
        saved = draft.read_bytes()
        path = self.root / "exchange.json"
        for raw in ("1e-999", "9007199254740993.0"):
            value = dict(type="real", value=raw)
            for parser, arg in ((decode, value), (parse, raw)):
                with self.assertRaisesRegex(ValueError, "Lossy"):
                    parser(arg)
            design["columns"][-1]["default"] = value
            with self.assertRaisesRegex(ValueError, "Lossy"):
                self.call("schema_preview", design=design)
            with self.assertRaisesRegex(ValueError, "Lossy"):
                self.call("edit", table="links", key=[cell("a")], column="distance", value=value)
            with self.assertRaisesRegex(ValueError, "Lossy"):
                self.call("import", table="links", columns=page["columns"], rows=[page["rows"][0][:-1] + [value]])
            row = dict(zip(page["columns"], page["rows"][0]))
            row["distance"] = "replace_me"
            path.write_bytes(encoded([row]).replace(b'"replace_me"', raw.encode()))
            with self.assertRaisesRegex(ValueError, "Lossy"):
                self.call("import", table="links", format="json", path=str(path))
            self.assertEqual(draft.read_bytes(), saved)

    def test_managed_json_metadata_cannot_disappear(self):
        self.create()
        self.call("sync")
        files = read_tree(self.src)
        missing = "columns/links.json"
        meta = parse(files.pop(missing))
        with self.assertRaisesRegex(ValueError, "Missing managed JSON"):
            compile_tree(files)
        del meta["columns"]["settings"]
        files[missing] = encoded(meta).decode()
        with self.assertRaisesRegex(ValueError, "Missing managed JSON"):
            compile_tree(files)

    def test_late_sidecar_never_becomes_the_reviewed_original(self):
        self.create()
        late = self.src / "columns" / "links.json"
        payload = encoded(dict(table="links", label="mission"))
        original = read_tree(self.src)

        def read_then_change(source):
            snapshot = read_tree(source)
            if not late.exists():
                late.parent.mkdir(exist_ok=True)
                late.write_bytes(payload)
            return snapshot

        with patch("esql_publish.read_tree", side_effect=read_then_change):
            with self.assertRaisesRegex(ValueError, "Unknown destination hash"):
                self.call("sync")
        self.assertEqual(late.read_bytes(), payload)
        self.assertEqual(read_tree(self.src), dict(original, **{"columns/links.json": payload.decode()}))
        self.assertTrue(self.call("status")["pending"])

    @unittest.skipUnless(os.name == "nt" or Path("/dev/fd").is_dir(), "Requires local open-file detection")
    def test_busy_discard_preserves_draft(self):
        self.create()
        draft = self.work / DRAFT
        saved = draft.read_bytes()
        with self.db.open("rb"), self.assertRaisesRegex(OSError, "Busy"):
            self.call("discard")
        self.assertEqual(draft.read_bytes(), saved)
        self.assertFalse(self.call("discard", table="links")["draft"])
        self.assertFalse(draft.exists())


del _Fixture

if __name__ == "__main__":
    unittest.main()
