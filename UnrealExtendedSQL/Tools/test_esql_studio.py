"""Isolated integration tests for generated catalogs and full-draft analysis."""
from pathlib import Path
import unittest
from unittest.mock import patch

from esql_source import cell, compile_tree, encoded, manifest, parse, read_tree
from esql_studio import stage_catalog
import test_esql


class Studio(unittest.TestCase):
    setUp = test_esql.Workspace.setUp
    call = test_esql.Workspace.call
    edit = test_esql.Workspace.edit

    def test_setup_project_preview_create_and_retry(self):
        from esql_setup import setup_project
        for durable, profile in ((False, "session_data"), (True, "saved_data")):
            source = self.root / "Database" / profile
            preview = setup_project(source, profile, durable, True)
            self.assertFalse(source.exists())
            created = setup_project(source, profile, durable, False)
            self.assertEqual(preview, created)
            stage = stage_catalog(source, self.root / "Content", created["source_revision"])
            self.assertTrue(stage["changed"])
            self.assertTrue(setup_project(source, profile, durable, False)["existing"])
            self.assertEqual(created["files"], ["columns/entry.json", "profile.json", "schema/entry.generated.sql"])
            state, _, ddl = compile_tree(read_tree(source))
            self.assertEqual(state["tables"]["entry"]["rows"], [])
            self.assertNotIn("INSERT", ddl)
            changed = source / "schema/entry.generated.sql"
            changed.write_text("-- project edits")
            with self.assertRaisesRegex(ValueError, "Preserving"):
                setup_project(source, profile, durable, False)
            self.assertEqual(changed.read_text(), "-- project edits")
        with self.assertRaises(ValueError):
            setup_project(self.root / "unsafe", "../unsafe", False, False)

    def test_setup_honors_an_explicit_table_name(self):
        from esql_setup import setup_project
        source = self.root / "Database" / "custom"
        setup_project(source, "custom", True, False, table="records")
        state, _, _ = compile_tree(read_tree(source))
        self.assertEqual(list(state["tables"]), ["records"])
        self.assertEqual(state["tables"]["records"]["rows"], [])

    def test_catalog_freshness_and_source_isolation(self):
        revision = self.call("init")["source_revision"]
        self.edit()
        content = self.root / "Content"
        result = stage_catalog(self.src, content, revision)
        target = Path(result["directory"])
        self.assertEqual(target, content / "ExtendedSQLGenerated/workspace")
        base = target
        target /= result["generation"]
        self.assertTrue(result["changed"])
        _, image, ddl = compile_tree(read_tree(self.src))
        self.assertEqual((target / "Catalog.db").read_bytes(), image)
        self.assertEqual(((target / "World.sql").read_text() + (target / "seed.sql").read_text()).strip(), ddl.strip())
        self.assertEqual(parse((target / "profile.json").read_bytes())["databases"]["world"]["attach"], ["catalog"])
        names = (target / "contracts.txt").read_text().splitlines()[1:]
        self.assertIn("list_missions", [parse((target / (n + ".contract.json")).read_bytes())["id"] for n in names])
        self.assertFalse(stage_catalog(self.src, content, revision)["changed"])
        (target / "Catalog.db").write_bytes(b"wrong")
        repair = stage_catalog(self.src, content, revision)
        self.assertEqual(repair["outputs"], ["Manifest.json", "Catalog.db"])
        self.assertEqual((base / repair["generation"] / "Catalog.db").read_bytes(), image)
        self.rows.write_text(self.rows.read_text().replace("120", "125"))
        with self.assertRaisesRegex(ValueError, "changed"):
            stage_catalog(self.src, content, revision)
        latest = manifest(read_tree(self.src))["revision"]
        update = stage_catalog(self.src, content, latest)
        self.assertTrue(update["changed"])
        self.assertNotEqual((base / update["generation"] / "Catalog.db").read_bytes(), image)
        (base / "Manifest.json").unlink()
        with self.assertRaisesRegex(ValueError, "unmanaged"):
            stage_catalog(self.src, content, latest)

    def test_removed_contracts_and_unmanaged_files(self):
        content = self.root / "Content"

        def stage():
            return stage_catalog(self.src, content, manifest(read_tree(self.src))["revision"])

        first = stage()
        target = Path(first["directory"]) / first["generation"]
        listing = target / "contracts.txt"
        previous = listing.read_text().splitlines()[1:]
        for suffix in (".sql", ".contract.json"):
            (self.src / "queries" / ("list_missions" + suffix)).unlink()
        second = stage()
        target = Path(second["directory"]) / second["generation"]
        listing = target / "contracts.txt"
        self.assertEqual(len(listing.read_text().splitlines()[1:]), len(previous) - 1)
        self.assertFalse((target / (previous[-1] + ".sql")).exists())
        stray = target / "notes.txt"
        stray.write_text("Preserve")
        with self.assertRaisesRegex(ValueError, "Unmanaged"):
            stage()
        self.assertEqual(stray.read_text(), "Preserve")

    def test_generation_switch_and_interruption(self):
        import os
        content = self.root / "Content"

        def stage():
            return stage_catalog(self.src, content, manifest(read_tree(self.src))["revision"])

        current = stage()
        base = Path(current["directory"])
        marker = base / "Manifest.json"
        previous = marker.read_bytes()
        old = base / current["generation"] / "Catalog.db"
        image = old.read_bytes()
        self.rows.write_text(self.rows.read_text().replace("120", "123"))
        replace = os.replace

        def refuse(src, dest):
            if dest == marker:
                self.assertEqual(marker.read_bytes(), previous)
                self.assertEqual(old.read_bytes(), image)
                raise OSError("interrupted")
            replace(src, dest)

        with patch("esql_deploy.os.replace", refuse), self.assertRaisesRegex(OSError, "interrupted"):
            stage()
        self.assertEqual(marker.read_bytes(), previous)
        self.assertEqual(old.read_bytes(), image)

        def crash(*args):
            if (base.parent / ".publish-workspace/pending.json").exists():
                raise OSError("cleanup interrupted")

        with patch("esql_deploy._recover", crash), self.assertRaisesRegex(OSError, "cleanup interrupted"):
            stage()
        active = base / parse(marker.read_bytes())["generation"]
        replacement = (active / "Catalog.db").read_bytes()
        self.assertNotEqual(replacement, image)
        (active / "Catalog.db").write_bytes(b"modified outside the builder")
        with self.assertRaisesRegex(ValueError, "Active catalog changed"):
            stage()
        self.assertEqual(old.read_bytes(), image)
        (active / "Catalog.db").write_bytes(replacement)
        self.assertFalse(stage()["changed"])
        self.assertFalse(old.exists())
        self.assertEqual(set(base.iterdir()), {marker, active})

    def test_flat_bundle_upgrade(self):
        content = self.root / "Content"
        revision = manifest(read_tree(self.src))["revision"]
        first = stage_catalog(self.src, content, revision)
        base = Path(first["directory"])
        marker = base / "Manifest.json"
        legacy = parse(marker.read_bytes())
        folder = base / legacy.pop("generation")
        for filename in legacy["generated"]:
            (folder / filename).rename(base / filename)
        folder.rmdir()
        marker.write_bytes(encoded(legacy))
        result = stage_catalog(self.src, content, revision)
        self.assertTrue(result["changed"])
        self.assertEqual(parse(marker.read_bytes())["generated"], legacy["generated"])
        self.assertEqual(set(base.iterdir()), {marker, base / result["generation"]})

    def test_review_selection_undo_redo_publish(self):
        self.call("init")
        rules = [dict(pattern="*", type="localized", bound="Titles")]
        req = dict(table="mission", rules=rules)
        override = [dict(pattern="ti*", type="ignore"), *rules]
        self.assertEqual(self.call("suggest_columns", table="mission", rules=override)["suggestions"], [])
        reply = self.call("suggest_columns", **req)
        self.assertEqual([p["column"] for p in reply["suggestions"]], ["title"])
        self.edit()
        with self.assertRaisesRegex(ValueError, "Review"):
            self.call("apply_suggestions", **req, review=reply["review"], selected=["title"])
        token = self.call("suggest_columns", **req)["review"]
        with self.assertRaisesRegex(ValueError, "Select"):
            self.call("apply_suggestions", **req, review=token, selected=["id"])
        applied = self.call("apply_suggestions", **req, review=token, selected=["title"])
        self.assertIn("columns/mission.json", applied["sql"])
        self.assertEqual(self.call("suggest_columns", **req)["suggestions"], [])
        self.assertFalse((self.src / "columns/mission.json").exists())
        self.assertEqual(self.call("undo", table="mission")["metadata"]["columns"], {})
        self.assertEqual(self.call("redo", table="mission")["metadata"], applied["metadata"])
        plan = self.call("preview")
        self.call("sync", expected_revision=plan["revision"], checked_out=plan["files"])
        meta = parse((self.src / "columns/mission.json").read_bytes())
        self.assertEqual(meta["columns"], {"title": {"type": "localized", "namespace": "Titles"}})
        self.assertFalse(self.call("page")["draft"])

    def test_profiles_use_entire_draft(self):
        self.call("init")
        self.call("import", table="mission", columns=["id", "title", "reward"], insert=True,
                  rows=[[cell(f"x{n}"), cell("Common"), cell(100)] for n in range(120)])
        self.edit(value=cell(900))
        report = self.call("profile_table", table="mission", group="title", bins=5)
        self.assertEqual(report["rows"], 122)
        stats = report["columns"][2]
        self.assertEqual(stats["baseline"]["mean"], 100)
        self.assertEqual(stats["median"], 100)
        self.assertEqual(stats["histogram"], [121, 0, 0, 0, 1])
        self.assertEqual(stats["outliers"][0], dict(key=[cell("a1")], value=900))
        self.assertEqual(len(stats["groups"]), 3)
        with self.assertRaisesRegex(ValueError, "bins"):
            self.call("profile_table", table="mission", bins=0)


if __name__ == "__main__":
    unittest.main()
