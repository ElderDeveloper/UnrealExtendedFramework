"""Stop or fail single changes on disk during a publication and a deployment, then look at what is left.

A default run picks some of them. ESQL_SCALE=10 covers every change. ESQL_SEED picks others."""
import builtins
from contextlib import closing
import io
import os
from pathlib import Path
import random
import shutil
import sqlite3
import tempfile
import threading
import unittest
from unittest.mock import patch

import esql_publish
from esql_source import cell, compile_tree, decode, digest, manifest, parse, read_tree
from esql_studio import stage_catalog
from esql_work import execute
from test_esql_stress_roundtrip import SCALE, SEED, project

CHANGES = ("replace", "rename", "unlink", "remove", "rmdir", "mkdir", "fsync")
TABLES = {name: f"CREATE TABLE {name}(id INTEGER PRIMARY KEY, s TEXT) STRICT;" for name in ("t", "u")}
ROWS = {name: f"""INSERT INTO "{name}" ("id","s") VALUES (1,'one');\n""" for name in TABLES}


class Stop(BaseException):
    """The process ends here. Nothing after it reaches the disk, not even a finally block."""


class Disk:
    """Count the changes on disk. Fail one of them, or stop the process there. A stopped write leaves half its data."""

    def __init__(self, at=0, stop=False):
        self.at, self.stop, self.dead, self.log = at, stop, False, []

    def step(self, label):
        if self.dead:
            raise Stop(label)
        self.log.append(label)
        if len(self.log) == self.at:
            self.dead = self.stop
            raise Stop(label) if self.stop else OSError(f"No space left on device ({label})")

    def __enter__(self):
        self.saved = {name: getattr(os, name) for name in CHANGES}
        self.open = io.open
        for name, call in self.saved.items():
            setattr(os, name, lambda *args, name=name, call=call, **kw: (self.step(
                " ".join([name, *(Path(a).name for a in args if isinstance(a, (str, Path)))])), call(*args, **kw))[1])
        io.open = builtins.open = self.opened
        return self

    def __exit__(self, *_):
        for name, call in self.saved.items():
            setattr(os, name, call)
        io.open = builtins.open = self.open

    def opened(self, file, mode="r", *args, **kw):
        if isinstance(file, int) or not set(mode) & set("wxa+"):
            return self.open(file, mode, *args, **kw)
        name = Path(file).name
        self.step(f"open {name}")
        stream = self.open(file, mode, *args, **kw)
        write = stream.write

        class Writer:
            def __enter__(proxy):
                return proxy

            def __exit__(proxy, *_):
                stream.close()

            def __getattr__(proxy, attribute):
                return getattr(stream, attribute)

            def write(proxy, data):
                try:
                    self.step(f"write {name}")
                except BaseException:
                    write(data[:len(data) // 2])
                    raise
                return write(data)
        return Writer()


def files(folder):
    return {p.relative_to(folder).as_posix(): p.read_bytes() for p in folder.rglob("*") if p.is_file()}


def values(source):
    tables = compile_tree(read_tree(source))[0]["tables"]
    return {name: decode(info["rows"][0][1]) for name, info in tables.items()}


class Crash(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-stress-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        # A stopped process cannot clean up. Its private copies and notes go with this folder.
        (self.root / "temp").mkdir()
        system = patch("tempfile.tempdir", str(self.root / "temp"))
        system.start()
        self.addCleanup(system.stop)
        self.source = project(self.root / "case/source", TABLES, ROWS)
        self.work = self.root / "case/work"

    def call(self, action, **request):
        return execute(action, self.source, self.work, request)

    def edit(self, table="t", value="two"):
        return self.call("edit", table=table, key=[cell(1)], column="s", value=cell(value))

    def interrupt(self, action, check, count):
        """Repeat the action from the same start with one fault each time. check gets the error the caller saw."""
        shutil.copytree(self.root / "case", self.root / "start")
        with Disk() as disk:
            action()
        faults = [(at, stop) for at in range(1, len(disk.log) + 1) for stop in (True, False)]
        for at, stop in random.Random(SEED).sample(faults, min(len(faults), int(count * SCALE))):
            shutil.rmtree(self.root / "case")
            shutil.copytree(self.root / "start", self.root / "case")
            told = None
            with self.subTest(seed=SEED, step=at, change=disk.log[at - 1].split(" ")[0], stop=stop):
                try:
                    with Disk(at, stop):
                        action()
                except (Stop, OSError, ValueError) as exc:
                    told = exc
                check(told)

    def test_an_interrupted_publication_finishes_or_changes_nothing(self):
        self.call("init")
        self.edit("t")
        self.edit("u")
        old, new = dict(t="one", u="one"), dict(t="two", u="two")

        def check(told):
            if self.call("status")["pending"]:
                self.assertIsNotNone(told)
                self.call("recover")
            elif values(self.source) == new:
                self.assertTrue(told is None or isinstance(told, Stop), f"Published, but the caller was told {told}")
            else:
                self.assertEqual(values(self.source), old)
                self.assertTrue((self.work / esql_publish.DRAFT).exists(), "The edits are gone")
                self.call("sync")
            self.assertEqual(values(self.source), new)
            # The next publication clears what an earlier one left. Nothing may pile up in the project.
            self.edit("t", "three")
            self.call("sync")
            self.assertEqual(sorted(files(self.source)), ["profile.json", "rows/t.rows.sql", "rows/u.rows.sql",
                                                          "schema/t.sql", "schema/u.sql"])
            self.assertEqual(sorted(files(self.work)), [".lock", "base/state.json", "work.db"])

        self.interrupt(lambda: self.call("sync"), check, 14)

    def test_an_interrupted_deployment_leaves_one_complete_generation(self):
        content = self.root / "case/content"
        target = content / "ExtendedSQLGenerated/stress"

        def stage():
            return stage_catalog(self.source, content, manifest(read_tree(self.source))["revision"])

        def seen():
            """What a game reads. A generation counts only if every file of it is there and unchanged."""
            selected = parse((target / "Manifest.json").read_bytes())
            self.assertEqual({k: digest(v) for k, v in files(target / selected["generation"]).items()}, selected["generated"])
            return selected["revision"]

        def check(told):
            active = seen()
            self.assertIn(active, (old, new))
            self.assertTrue(active == old or told is None or isinstance(told, Stop), f"Active, but the caller was told {told}")
            stage()
            self.assertEqual(seen(), new)
            self.assertEqual({p.name for p in target.iterdir()},
                             {"Manifest.json", parse((target / "Manifest.json").read_bytes())["generation"]})
            self.assertEqual([p.name for p in (target.parent / ".publish-stress").iterdir()], ["writer.lock"])

        stage()
        old = seen()
        (self.source / "rows/t.rows.sql").write_bytes(ROWS["t"].replace("one", "two").encode())
        new = manifest(read_tree(self.source))["revision"]
        self.interrupt(stage, check, 30)

    @unittest.skipUnless(os.name == "nt", "Only Windows keeps an open file in place")
    def test_a_program_that_reads_the_old_generation_does_not_block_new_ones(self):
        content = self.root / "content"
        target = content / "ExtendedSQLGenerated/stress"

        def stage(value):
            (self.source / "rows/t.rows.sql").write_bytes(ROWS["t"].replace("one", value).encode())
            stage_catalog(self.source, content, manifest(read_tree(self.source))["revision"])
            return target / parse((target / "Manifest.json").read_bytes())["generation"]

        def stored(generation):
            with closing(sqlite3.connect((generation / "Catalog.db").as_uri() + "?mode=ro&immutable=1", uri=True)) as db:
                return db.execute("SELECT s FROM t").fetchone()[0]

        with patch("time.sleep"):  # The holder never lets go, so there is nothing to wait for.
            first = stage("one")
            with (first / "Catalog.db").open("rb"):
                for value in ("two", "three", "one", "four"):  # "one" has the name of the generation that is held.
                    with self.subTest(value=value):
                        self.assertEqual(stored(stage(value)), value)
            self.assertEqual(stored(stage("four")), "four")
        self.assertEqual(len(list(target.iterdir())), 2, "Old generations are still there after the program closed them")

    @unittest.skipUnless(os.name == "nt", "Only Windows keeps an open file in place")
    def test_a_scanner_that_opens_fresh_files_for_a_moment_is_waited_for(self):
        held = []
        create = esql_publish.write_new

        def scanned(path, data):
            create(path, data)
            held.append(path.open("rb"))

        def pause(_):
            while held:
                held.pop().close()

        self.call("init")
        self.edit()
        with patch("esql_publish.write_new", scanned), patch("esql_deploy.write_new", scanned), patch("time.sleep", pause):
            self.addCleanup(pause, 0)
            self.call("sync")
            stage_catalog(self.source, self.root / "content", manifest(read_tree(self.source))["revision"])
        self.assertEqual(values(self.source), dict(t="two", u="one"))
        self.assertFalse(self.call("status")["pending"])


class Concurrent(unittest.TestCase):
    setUp = Crash.setUp

    def test_a_build_never_mixes_the_two_sides_of_a_stopped_publication(self):
        # The editor builds the catalogs when it starts, also after it died during a publication.
        execute("init", self.source, self.work, {})
        for table in TABLES:
            execute("edit", self.source, self.work, dict(table=table, key=[cell(1)], column="s", value=cell("two")))

        def stop(step):
            raise Stop  # The first of the two text files is replaced.

        other = self.root / "case/other"
        execute("init", self.source, other, {})
        execute("import", self.source, other, dict(table="u", insert=True, columns=["id", "s"], rows=[[cell(2), cell("three")]]))
        with self.assertRaises(Stop):
            execute("sync", self.source, self.work, {}, stop)

        def build():
            page = execute("init", self.source, self.root / "cook", {})
            stage_catalog(self.source, self.root / "content", page["source_revision"])
            return values(self.source)

        for name, action in (("build", build), ("publish", lambda: execute("sync", self.source, other, {}))):
            with self.subTest(action=name), self.assertRaisesRegex(ValueError, "Recover the interrupted publication in .*work"):
                action()
        execute("recover", self.source, self.work, {})
        execute("sync", self.source, other, {})
        self.assertEqual(build(), dict(t="two", u="two"))
        self.assertIn(b"'three'", (self.source / "rows/u.rows.sql").read_bytes())

    def test_a_file_saved_during_a_publication_is_not_overwritten(self):
        rows = self.source / "rows/t.rows.sql"
        saved = ROWS["t"].replace("one", "saved by somebody else").encode()
        create, held = esql_publish.write_new, []

        def slow(path, data):
            if path.parent == rows.parent:  # A text editor or git writes the file while its replacement is written.
                rows.write_bytes(saved)
            create(path, data)

        def busy(path, data):
            if path.parent == rows.parent:
                held.append(rows.open("rb"))
            create(path, data)

        def pause(_):
            while held:  # The program that kept the file open saves it and lets go.
                held.pop().close()
                rows.write_bytes(saved)

        for name, write in (("while the replacement is written", slow), ("while the publication waits", busy)):
            with self.subTest(saved=name):
                rows.write_bytes(ROWS["t"].encode())
                work = self.root / name
                execute("init", self.source, work, {})
                execute("edit", self.source, work, dict(table="t", key=[cell(1)], column="s", value=cell("two")))
                with patch("esql_publish.write_new", write), patch("time.sleep", pause), self.assertRaises((ValueError, OSError)):
                    execute("sync", self.source, work, {})
                pause(0)
                self.assertEqual(rows.read_bytes(), saved)
                rows.write_bytes(ROWS["t"].encode())  # Put the expected file back, so the publication can finish.
                execute("recover", self.source, work, {})

    def test_two_workspaces_publish_into_one_source(self):
        works = [self.root / "case/first", self.root / "case/second"]
        for work, table in zip(works, TABLES):
            execute("init", self.source, work, {})
            execute("edit", self.source, work, dict(table=table, key=[cell(1)], column="s", value=cell("two")))
        errors, waits = [], threading.Event()

        def second():
            try:
                execute("sync", self.source, works[1], {})
            except (ValueError, OSError) as exc:
                errors.append(exc)
            waits.set()

        thread = threading.Thread(target=second)
        self.addCleanup(thread.join)

        def after_replace(step):
            if step == 1:  # The first text file is replaced, the rest is not. Let the other workspace run.
                thread.start()
                waits.wait(2)

        try:
            execute("sync", self.source, works[0], {}, after_replace)
        except ValueError as exc:
            errors.append(exc)
        thread.join()
        self.assertTrue(waits.is_set(), "Second worker must finish or report a publication conflict")
        for work in works:
            self.assertFalse(execute("status", self.source, work, {})["pending"], f"A workspace is stuck. {errors}")
            execute("sync", self.source, work, {})
        self.assertEqual(values(self.source), dict(t="two", u="two"))


if __name__ == "__main__":
    unittest.main()
