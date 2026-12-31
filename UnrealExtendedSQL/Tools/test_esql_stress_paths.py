"""Projects behind a junction, in folders with unusual names, and with IDs that Windows reserves."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from esql_setup import setup_project
from esql_source import cell, encoded, manifest, read_tree, repository_of
from esql_work import execute
from test_esql_stress_roundtrip import project

TABLE = {"t": "CREATE TABLE t(id INTEGER PRIMARY KEY, s TEXT) STRICT;"}
ROW = {"t": """INSERT INTO "t" ("id","s") VALUES (1,'one');\n"""}


def link(target, path):
    if os.name == "nt":
        import _winapi
        _winapi.CreateJunction(str(target), str(path))
    else:
        path.symlink_to(target, target_is_directory=True)


class Paths(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-stress-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()

    def cli(self, action, source, work=None, **request):
        path = self.root / "request.json"
        path.write_bytes(encoded(request))
        command = [sys.executable, "-B", Path(__file__).with_name("esql.py"), action, "--source", source, "--request", path]
        reply = json.loads(subprocess.run(command + (["--work", work] if work else []), capture_output=True).stdout)
        self.assertTrue(reply["ok"], reply.get("error"))
        return reply

    def test_a_linked_project_can_be_created_edited_and_published(self):
        # The editor refuses files that are not below the folder it opened (ESQLCheckout.cpp).
        (self.root / "real/Database").mkdir(parents=True)
        given = self.root / "link"
        link(self.root / "real", given)
        self.addCleanup(lambda: os.rmdir(given) if os.name == "nt" else given.unlink())
        with self.subTest(action="setup_project"):
            self.cli("setup_project", given / "Database/starter", profile="starter", durable=True, preview=False)
            self.assertTrue((self.root / "real/Database/starter/profile.json").is_file())
        project(self.root / "real/Database/stress", TABLE, ROW)
        source, work = given / "Database/stress", given / "Saved/work"
        self.cli("init", source, work)
        self.cli("edit", source, work, table="t", key=[cell(1)], column="s", value=cell("two"))
        plan = self.cli("preview", source, work)
        self.assertEqual([str(p) for p in plan["files"]], [str(source / "rows/t.rows.sql")])
        self.assertEqual(self.cli("sync", source, work, checked_out=plan["files"])["files"], plan["files"])
        self.assertIn(b"'two'", (self.root / "real/Database/stress/rows/t.rows.sql").read_bytes())

        # The same for a publication that stopped and is recovered.
        self.cli("edit", source, work, table="t", key=[cell(1)], column="s", value=cell("three"))

        def stop(_):
            raise RuntimeError("stopped")

        with self.assertRaisesRegex(RuntimeError, "stopped"):
            execute("sync", source.resolve(), work.resolve(), {}, stop)
        self.assertEqual(self.cli("status", source, work)["files"], plan["files"])
        self.assertEqual(self.cli("recover", source, work, checked_out=plan["files"])["files"], plan["files"])
        self.assertIn(b"'three'", (self.root / "real/Database/stress/rows/t.rows.sql").read_bytes())

    def test_a_linked_folder_inside_a_project_is_refused(self):
        source = self.root / "stress"
        project(source, TABLE, ROW)
        (source / "rows").rename(self.root / "rows")
        link(self.root / "rows", source / "rows")
        self.addCleanup(lambda: os.rmdir(source / "rows") if os.name == "nt" else (source / "rows").unlink())
        with self.assertRaisesRegex(ValueError, "Invalid folder rows"):
            read_tree(source)

    def test_unusual_folder_names(self):
        for name in ("Müşteri Köşesi", "プロジェクト 雪", "emoji 😀", "it's 100% [x] #1 & co"):
            with self.subTest(name=name):
                source, work = project(self.root / name / "Database/stress", TABLE, ROW), self.root / name / "Saved/work"
                self.cli("init", source, work)
                self.cli("edit", source, work, table="t", key=[cell(1)], column="s", value=cell(name))
                self.assertEqual(self.cli("sync", source, work)["files"], [str(source / "rows/t.rows.sql")])
                revision = manifest(read_tree(source))["revision"]
                self.assertTrue(self.cli("stage_catalog", source, content=str(self.root / name / "Content"),
                                         source_revision=revision)["changed"])

    @unittest.skipUnless(shutil.which("git"), "Needs Git")
    def test_the_reply_says_why_git_could_not_answer(self):
        # Many artists have a repository from a graphical client, and no git on PATH.
        source = project(self.root / "source", TABLE, ROW)
        subprocess.run(["git", "init", "--quiet", str(self.root)], check=True, capture_output=True)
        read_tree(source)
        # Restoring all of os.environ with patch.dict deletes empty Git config values
        # on Windows. Change only PATH so the damaged-index check still reaches Git.
        previous = os.environ["PATH"]
        try:
            os.environ["PATH"] = str(self.root)
            with self.subTest(case="no git"), self.assertRaisesRegex(ValueError, "Git is not on PATH"):
                read_tree(source)
        finally:
            os.environ["PATH"] = previous
        (self.root / ".git/index").write_bytes(b"damaged")
        with self.subTest(case="damaged index"), self.assertRaisesRegex(ValueError, "Could not verify Git index.*index file"):
            read_tree(source)

    def test_only_empty_git_directories_are_ignored(self):
        source = project(self.root / "source", TABLE, ROW)
        before = repository_of(source)
        marker = source / ".git"
        marker.mkdir()
        self.assertEqual(repository_of(source), before)
        with patch("os.scandir", side_effect=PermissionError), self.assertRaises(PermissionError):
            repository_of(source)
        outer = self.root / ".git"
        outer.mkdir()
        (outer / "HEAD").write_text("broken")
        self.assertEqual(repository_of(source), outer)
        (marker / "index").write_bytes(b"damaged")
        self.assertEqual(repository_of(source), marker)
        (marker / "index").unlink()
        marker.rmdir()
        marker.write_text("gitdir: missing")
        self.assertEqual(repository_of(source), marker)

    def test_ids_that_windows_reserves_are_refused_before_there_is_data(self):
        source, work = project(self.root / "source", TABLE, ROW), self.root / "work"
        execute("init", source, work, {})

        def table(identity):
            design = dict(table=identity, columns=[dict(name="id", type="TEXT")], keys=["id"], references=[])
            return execute("schema_preview", source, work, dict(design=design))["files"]

        def query(identity):
            columns = [dict(id="value", column="s", alias="value")]
            return execute("visual_compile", source, work, dict(design=dict(id=identity, table="t", columns=columns)))["sql"]

        def profile(identity):
            return setup_project(self.root / "Database" / identity, identity, True, True)["files"]

        for create in (table, query, profile):
            for identity in ("con", "aux", "nul", "prn", "com1", "lpt9"):
                with self.subTest(kind=create.__name__, id=identity), self.assertRaisesRegex(ValueError, "reserves"):
                    create(identity)
            for identity in ("con_", "auxiliary", "com0", "lpt10", "null"):
                with self.subTest(kind=create.__name__, id=identity):
                    self.assertTrue(create(identity))


if __name__ == "__main__":
    unittest.main()
