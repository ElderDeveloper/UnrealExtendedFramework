"""Run with python -B Tools/test_esql.py. Every database lives under a private temporary path."""
from contextlib import closing
from pathlib import Path
import json
import sqlite3
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from esql_publish import BASE, DRAFT, RECORD, DB_FILES, beside, fingerprint, read
from esql_source import cell, compile_tree, encoded, manifest, parse, read_tree
from esql_testing import write_tree
from esql_work import execute

TOOLS = Path(__file__).resolve().parent


def workspace(root):
    """Create private input for tests of editing, publication and command rehearsal."""
    profile = dict(format=1, id="workspace", budgets=dict(image_mb=64), databases=dict(
        catalog=dict(storage="image", tables=["mission", "perk"]),
        world=dict(storage="memory", tables=["wallet", "owned_perk"], attach=["catalog"])))
    read = dict(id="list_missions", version=1, mode="read", cardinality="many", budget={"class": "interaction"},
                parameters=[dict(id="p", name="minimum", type="int64")],
                columns=[dict(id=k, alias=k, type=v) for k, v in (("id", "text"), ("title", "text"), ("reward", "int64"))])
    write = dict(id="buy_perk", version=1, mode="write", expect_rows=[1, 1], parameters=[dict(id="p", name="perk_id", type="text")])
    write_tree(root, {
        "profile.json": json.dumps(profile, indent=2) + "\n",
        "schema/mission.sql": "CREATE TABLE mission(id TEXT PRIMARY KEY, title TEXT NOT NULL, reward INTEGER NOT NULL) STRICT;\n",
        "schema/perk.sql": "CREATE TABLE perk(id TEXT PRIMARY KEY, cost INTEGER NOT NULL) STRICT;\n",
        "schema/wallet.sql": "CREATE TABLE wallet(id INTEGER PRIMARY KEY, credits INTEGER NOT NULL) STRICT;\n",
        "schema/owned_perk.sql": "CREATE TABLE owned_perk(perk_id TEXT PRIMARY KEY) STRICT;\n",
        "rows/mission.rows.sql": 'INSERT INTO "mission" ("id","title","reward") VALUES (\'a1\',\'First\',120);\n'
                                 'INSERT INTO "mission" ("id","title","reward") VALUES (\'a2\',\'Second\',80);\n',
        "rows/perk.rows.sql": 'INSERT INTO "perk" ("id","cost") VALUES (\'k\',75);\n',
        "seeds/world.sql": "INSERT INTO wallet VALUES(1,100);\n",
        "queries/list_missions.sql": "SELECT id,title,reward FROM catalog.mission WHERE reward >= :minimum ORDER BY id;\n",
        "queries/list_missions.contract.json": encoded(read).decode(),
        "commands/buy_perk.sql": "UPDATE wallet SET credits=credits-cost FROM catalog.perk WHERE perk.id=:perk_id;\n"
                                 "INSERT INTO owned_perk VALUES(:perk_id);\n",
        "commands/buy_perk.contract.json": encoded(write).decode(),
    })


def child(script, *args, code=0):
    result = subprocess.run([sys.executable, "-B", "-c", script, *args], cwd=TOOLS,
                            capture_output=True, timeout=30)
    if result.returncode != code:
        raise AssertionError(result.stderr.decode(errors="replace"))


class Workspace(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql2-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.src = self.root / "src"
        workspace(self.src)
        self.work = self.root / "work"
        self.rows = self.src / "rows" / "mission.rows.sql"
        self.db = self.work / "work.db"
        # Two tests end with an interrupted publication. The note about it lies outside of the workspace.
        self.addCleanup(lambda: beside(self.src, ".pending").unlink(missing_ok=True))

    def call(self, action, **kw):
        result = execute(action, self.src, self.work, kw)
        return result() if callable(result) else result

    def edit(self, **kwargs):
        return self.call("edit", **dict({"table": "mission", "key": [cell("a1")],
                                         "column": "reward", "value": cell(150)}, **kwargs))

    def external(self, sql):
        with closing(sqlite3.connect(self.db, isolation_level=None)) as db:
            db.execute(sql)

    def test_rebuild_is_deterministic_and_never_exports_world_rows(self):
        files = read_tree(self.src)
        state, image, ddl = compile_tree(files)
        self.assertIn("INSERT INTO wallet", ddl)
        self.assertEqual(set(state["tables"]), {"mission", "perk"})
        self.rows.write_bytes(self.rows.read_bytes().replace(b"\n", b"\r\n"))
        again = read_tree(self.src)
        self.assertEqual(manifest(files), manifest(again))
        self.assertEqual(compile_tree(again), (state, image, ddl))
        self.call("init")
        self.assertEqual(self.call("sync")["files"], [])
        self.assertEqual(self.call("sync")["files"], [])
        self.assertEqual(files, read_tree(self.src))

    def test_invalid_manifests_scripts_query_contracts_and_index(self):
        original = read_tree(self.src)
        indexed = dict(original)
        indexed["schema/mission.sql"] += "\nCREATE INDEX reward_idx ON mission(reward);"
        self.assertIn("reward_idx", [s[1] for s in compile_tree(indexed)[0]["schema"]])
        query = "queries/list_missions.contract.json"
        for path, sql in [
            ("profile.json", original["profile.json"].replace('"format": 1', '"format": 2')),
            ("profile.json", original["profile.json"].replace('"image_mb": 64', '"image_mb": 0')),
            (query, original[query].replace('"interaction"', '"frame"')),
            (query, original[query].replace('"many"', '"scalar"')),
            ("views/broken.sql", "CREATE VIEW broken AS SELECT value FROM missing;"),
            ("schema/unknown.sql", "CREATE TABLE extra(id INTEGER);"),
            ("rows/mission.rows.sql", "INSERT INTO perk VALUES('steal',4);"),
            ("queries/list_missions.sql", "SELECT 1 AS wrong;"),
            ("queries/list_missions.sql", original["queries/list_missions.sql"].replace(":minimum", "0")),
            ("scripts/unsafe.sql", "ATTACH ':memory:' AS other;"),
            ("checks/fail.sql", "SELECT 1;"),
        ]:
            with self.subTest(path=path):
                with self.assertRaises((ValueError, sqlite3.Error)):
                    compile_tree(dict(original, **{path: sql}))
        self.rows.write_text("<<<<<<< unresolved\n", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "markers"):
            read_tree(self.src)
        # Missing stage 2 is a delete conflict. Never infer a winner from stages 1 and 3.
        with patch("esql_source.index_entries", return_value=["1 mission", "3 mission"]):
            with self.assertRaisesRegex(ValueError, "index stages"):
                read_tree(self.src)

    def test_draft_handoff_external_edit_checkout_revalidation(self):
        first = self.call("init", limit=1)
        self.assertEqual(first["next"], [cell("a1")])
        self.assertEqual(self.call("page", after=first["next"])["rows"][0][0], cell("a2"))
        edit = self.edit()
        self.assertIn('UPDATE "mission"', edit["sql"])
        self.assertEqual(self.call("handoff")["path"], str(self.db))
        self.external("UPDATE mission SET title='External' WHERE id='a1'")
        with self.assertRaisesRegex(ValueError, "selected cell changed"):
            self.edit(column="title", expected_cell=cell("First"), value=cell("stale"))
        self.assertEqual(self.call("page")["rows"][0][1:], [cell("External"), cell(150)])
        plan = self.call("preview")
        before = self.rows.read_bytes()
        with self.assertRaisesRegex(ValueError, "checkout"):
            self.call("sync", checked_out=[])
        self.assertEqual(self.rows.read_bytes(), before)
        self.external("UPDATE mission SET title='New' WHERE id='a1'")
        with self.assertRaisesRegex(ValueError, "changed"):
            self.call("sync", checked_out=plan["files"], expected_revision=plan["revision"])
        self.call("sync", checked_out=plan["files"])
        self.assertIn(b"'New',150", self.rows.read_bytes())
        self.assertFalse((self.work / DRAFT).exists())
        self.assertEqual(self.call("sync")["files"], [])

    def test_field_conflicts_delete_insert_and_incompatible_schema(self):
        self.call("init")
        self.external("UPDATE mission SET reward=130 WHERE id='a1'")
        data = self.rows.read_bytes()
        self.rows.write_bytes(data.replace(b"First", b"Revised").replace(b"120", b"145"))
        issue, = self.call("preview")["conflicts"]
        self.assertEqual((issue["column"], issue["base"], issue["local"], issue["source"]), ("reward", "120", "130", "145"))
        with self.assertRaisesRegex(ValueError, "Resolve"):
            self.call("sync")
        self.call("sync", choices={issue["id"]: "local"})
        self.assertIn(b"'Revised',130", self.rows.read_bytes())
        self.external("DELETE FROM mission WHERE id='a1'")
        self.rows.write_bytes(self.rows.read_bytes().replace(b"130", b"150"))
        conflict, = self.call("preview")["conflicts"]
        self.assertEqual(conflict["local"], "(absent)")
        self.call("sync", choices={conflict["id"]: "source"})
        self.external("INSERT INTO mission VALUES('x','ours',50)")
        self.rows.write_bytes(self.rows.read_bytes() + b"INSERT INTO mission VALUES('x','theirs',40);\n")
        self.assertEqual(self.call("preview")["conflicts"][0]["base"], "(absent)")
        self.external("ALTER TABLE mission ADD COLUMN changed TEXT")
        with self.assertRaisesRegex(ValueError, "Incompatible schema"):
            self.call("preview")

    def test_ambiguous_key_rename_blocks_publication(self):
        self.call("init")
        self.external("UPDATE mission SET id='torch' WHERE id='a1'")
        self.rows.write_bytes(self.rows.read_bytes().replace(b"'a1'", b"'lamp'"))
        with self.assertRaisesRegex(ValueError, "Ambiguous rename"):
            self.call("sync")
        self.assertNotIn(b"torch", self.rows.read_bytes())

    def test_draft_conflict_and_missing_base(self):
        self.call("init")
        self.edit()
        self.external("UPDATE mission SET reward=170 WHERE id='a1'")
        conflict, = self.call("preview")["conflicts"]
        self.assertEqual(conflict["stage"], "draft")
        self.call("sync", choices={conflict["id"]: "local"})
        self.assertIn(b",150", self.rows.read_bytes())
        (self.work / BASE).unlink()
        before = self.db.read_bytes()
        with self.assertRaisesRegex(ValueError, "base"):
            self.call("init")
        self.assertEqual(self.db.read_bytes(), before)

    def test_composite_key_typed_exchange(self):
        path = self.src / "profile.json"
        profile = parse(path.read_bytes())
        profile["databases"]["catalog"]["tables"].append("sample")
        path.write_bytes(encoded(profile))
        (self.src / "schema" / "sample.generated.sql").write_bytes(
            b"CREATE TABLE sample(a TEXT NOT NULL,b TEXT NOT NULL,n INTEGER,t TEXT,v BLOB,r REAL,"
            b"derived INTEGER GENERATED ALWAYS AS(length(t)), PRIMARY KEY(a,b)) STRICT;")
        self.call("init")
        columns = ["a", "b", "n", "t", "v", "r"]
        rows = [[cell(v) for v in row] for row in [
            ("a", "b|c", -(2**63), "", b"", 1.5),
            ("a|b", "c", 2**63-1, None, b"\x00\xff", 2.0),
            ("x", "y", 0, "L'ÃƒÂ©tÃƒÂ©\r\nÃ©â€ºÂª, \"quoted\"", None, -0.125),
            ("x", "z", None, "\\N", b"\0", None),
        ]]
        self.call("import", table="sample", columns=columns, rows=rows)
        self.assertEqual(self.call("export", table="sample", format="typed")["rows"], rows)
        for kind in ("csv", "json"):
            args = dict(table="sample", format=kind, path=str(self.root / ("sample." + kind)))
            self.call("export", **args)
            other = self.root / kind
            execute("init", self.src, other, {})
            self.assertEqual(execute("import", self.src, other, args)["rows"], rows)
        self.call("sync")
        output = (self.src / "rows" / "sample.rows.sql").read_bytes()
        self.assertNotIn(b"derived", output)
        self.assertNotIn(b"\r", output)
        self.assertIn(b"char(13)", output)
        self.assertEqual(self.call("sync")["files"], [])
        rows[0][2] = cell(2**63)
        with self.assertRaisesRegex(ValueError, "64-bit"):
            self.call("import", table="sample", columns=columns, rows=rows)

    def test_busy_wal_and_verified_candidate(self):
        self.call("init")
        with closing(sqlite3.connect(self.db)) as owner:
            owner.execute("BEGIN EXCLUSIVE")
            with self.assertRaises(OSError):
                self.call("preview")
            # On POSIX even opening and closing an unrelated descriptor for the same
            # inode would silently drop the transaction's locks in this process.
            child("""
import sqlite3, sys
with sqlite3.connect(sys.argv[1], timeout=0) as other:
    try:
        other.execute("BEGIN IMMEDIATE")
    except sqlite3.OperationalError as exc:
        assert exc.sqlite_errorcode & 255 == sqlite3.SQLITE_BUSY, exc
    else:
        raise AssertionError("Refused preview released the owner's SQLite lock")
""", self.db)
        child("""
import os, sqlite3, sys
db = sqlite3.connect(sys.argv[1], isolation_level=None)
assert db.execute("PRAGMA journal_mode=WAL").fetchone()[0] == "wal"
db.execute("UPDATE mission SET reward=222 WHERE id='a1'")
os._exit(0)
""", self.db)
        before = {k: fingerprint(read(self.work / k)) for k in DB_FILES}
        self.assertTrue(before["work.db-wal"])
        self.assertIn("222", self.call("preview")["sql"])
        self.assertEqual(before, {k: fingerprint(read(self.work / k)) for k in DB_FILES})
        with self.assertRaisesRegex(ValueError, "changed"):
            self.call("preview", recovered={"files": {}, "path": str(self.db)})
        self.call("sync")
        self.assertIn(b",222", self.rows.read_bytes())
        self.assertFalse(any((self.work / k).exists() for k in DB_FILES[1:]))

    def test_hot_journal_private_rollback(self):
        self.call("init")
        child("""
import os, sqlite3, sys
db=sqlite3.connect(sys.argv[1],isolation_level=None)
db.executescript("PRAGMA cache_size=2; BEGIN IMMEDIATE; UPDATE mission SET reward=333;")
for i in range(60):
    db.execute("INSERT INTO mission VALUES(?,?,0)",(str(i),'x'*4096))
os._exit(0)
""", self.db)
        journal = self.work / "work.db-journal"
        original = journal.read_bytes()
        self.assertTrue(any(original[:8]))
        self.assertEqual(self.call("page")["rows"][0][2], cell(120))
        self.assertEqual(original, journal.read_bytes())
        self.call("sync")
        self.assertFalse(journal.exists())

    def interrupt(self, step):
        self.edit()
        self.edit(table="perk", key=[cell("k")], column="cost", value=cell(60))
        child("""
import os, sys
from pathlib import Path
from esql_testing import write_tree
from esql_work import execute
execute("sync", Path(sys.argv[1]), Path(sys.argv[2]), {}, lambda i: os._exit(83) if i == int(sys.argv[3]) else None)
""", self.src, self.work, str(step), code=83)
        self.assertTrue(self.call("status")["pending"])

    def test_exit_after_every_replacement(self):
        for step in range(1, 6):
            with self.subTest(step=step):
                # Two text files, the database, the draft and the retained base.
                self.work = self.root / f"local{step}"
                self.db = self.work / "work.db"
                self.src = self.root / f"source{step}"
                workspace(self.src)
                self.call("init")
                self.interrupt(step)
                self.assertEqual(len(parse(read(self.work / RECORD))["changes"]), 5)
                with self.assertRaisesRegex(ValueError, "Recover"):
                    self.call("page")
                self.call("recover")
                self.assertEqual(self.call("page")["rows"][0][2], cell(150))
                self.assertEqual(self.call("sync")["files"], [])
                self.assertFalse(self.call("status")["pending"])

    def test_mid_publication_mutation_blocks_base_and_retains_recovery(self):
        self.call("init")
        self.edit()
        base = read(self.work / BASE)

        def interfere(step):
            if step == 2:
                self.external("UPDATE mission SET reward=444 WHERE id='a1'")

        with self.assertRaisesRegex(ValueError, "Changed during publication"):
            execute("sync", self.src, self.work, {}, interfere)
        self.assertEqual(read(self.work / BASE), base)
        self.assertTrue(self.call("status")["pending"])
        with self.assertRaisesRegex(ValueError, "Unknown"):
            self.call("recover")

    def test_unknown_hash_and_missing_stage_stop_every_replacement(self):
        self.call("init")
        self.interrupt(1)
        before = self.db.read_bytes()
        target = self.work / BASE
        original = target.read_bytes()
        target.write_bytes(b"unknown")
        with self.assertRaisesRegex(ValueError, "Unknown"):
            self.call("recover")
        self.assertEqual(before, self.db.read_bytes())
        target.write_bytes(original)
        record = parse(read(self.work / RECORD))
        stage = self.work / "stages" / record["txn"] / "4.new"
        stage.unlink()
        with self.assertRaisesRegex(ValueError, "stage"):
            self.call("recover")
        self.assertEqual(before, self.db.read_bytes())
        self.assertTrue((self.work / DRAFT).exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
