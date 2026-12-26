"""Boundaries shared by gameplay contracts, compilation and rehearsal."""
from contextlib import closing
from pathlib import Path
import sqlite3
import tempfile
import unittest

from esql_deploy import _managed
from esql_query import measure
from esql_source import build, contracts, encoded, manifest, read_tree
from esql_studio import stage_catalog


class ContractLimits(unittest.TestCase):
    def test_minimum_and_exact_changes(self):
        with closing(sqlite3.connect(":memory:")) as db:
            db.executescript("CREATE TABLE bag(n INTEGER); INSERT INTO bag VALUES (1),(2);")
            sql = "DELETE FROM bag;"
            spec = dict(id="take", version=1, mode="write", parameters=[], refused_as=["short"])
            for expected in (2, {"min": 1}, {"min": 0}, {"min": 2}, 1, {"min": 3}):
                spec["expect_rows"] = [expected]
                files = {"commands/take.sql": sql, "commands/take.contract.json": encoded(spec).decode()}
                contracts(db, files, "commands", {}, None, {})
                if expected in (1, {"min": 3}):
                    with self.assertRaisesRegex(ValueError, "statement 1: short"):
                        measure(db, {}, spec, [sql], {})
                else:
                    self.assertEqual(measure(db, {}, spec, [sql], {})["affected"], [2])
                self.assertEqual(db.execute("SELECT count(*) FROM bag").fetchone(), (2,))
            for invalid in (True, -1, 2**31, {}, {"min": False}, {"min": -1}, {"min": 1.5},
                            {"min": 2**31}, {"min": 1, "extra": 2}, {"max": 1}):
                spec["expect_rows"] = [invalid]
                files["commands/take.contract.json"] = encoded(spec).decode()
                with self.subTest(invalid=invalid), self.assertRaisesRegex(ValueError, "Expected changes"):
                    contracts(db, files, "commands", {}, None, {})

    def test_statement_limit(self):
        with closing(sqlite3.connect(":memory:")) as db:
            db.execute("CREATE TABLE bag(n INTEGER)")
            for profile, size in (({}, 32), ({"budgets": {"max_statements": 256}}, 256)):
                for count in (size, size+1):
                    spec = dict(id="take", version=1, mode="write", parameters=[], expect_rows=[0]*count)
                    files = {"commands/take.sql": "DELETE FROM bag;\n"*count,
                             "commands/take.contract.json": encoded(spec).decode()}
                    if count == size:
                        contracts(db, files, "commands", profile, None, {})
                    else:
                        with self.assertRaisesRegex(ValueError, "too large"):
                            contracts(db, files, "commands", profile, None, {})

    def test_compiler_counts_queries_and_commands_together(self):
        profile = dict(format=1, id="capacity", databases={
            "catalog": dict(storage="image", tables=["item"]),
            "world": dict(storage="memory", tables=["bag"])})
        files = {"profile.json": encoded(profile).decode(),
                 "schema/item.sql": "CREATE TABLE item(id INTEGER PRIMARY KEY) STRICT;",
                 "schema/bag.sql": "CREATE TABLE bag(id INTEGER PRIMARY KEY) STRICT;"}
        for i in range(1024):
            spec = dict(id=f"read_{i}", version=1, mode="read", parameters=[], cardinality="many",
                        columns=[dict(id="output", alias="id", type="int64")])
            files[f"queries/read_{i}.sql"] = "SELECT id FROM bag;"
            files[f"queries/read_{i}.contract.json"] = encoded(spec).decode()
        with tempfile.TemporaryDirectory() as tmp:
            source, content = Path(tmp).resolve() / "database", Path(tmp).resolve() / "content"
            for rel, text in files.items():
                file = source / rel
                file.parent.mkdir(exist_ok=True, parents=True)
                file.write_text(text, encoding="utf-8", newline="\n")
            revision = manifest(read_tree(source))["revision"]
            result = stage_catalog(source, content, revision)
            staged = Path(result["directory"]) / result["generation"]
            listing = (staged / "contracts.txt").read_text(encoding="utf-8").splitlines()
            self.assertEqual(len(listing), 1025)  # One comment plus every contract.
            self.assertEqual(listing[-1], "binding_1023")
            self.assertTrue((staged / "binding_1023.contract.json").is_file())
            self.assertFalse(_managed("binding_1024.sql"))
            self.assertFalse(_managed("binding_0001.sql"))
        files["commands/take.sql"] = "DELETE FROM bag;"
        spec = dict(id="take", version=1, mode="write", parameters=[], expect_rows=[0])
        files["commands/take.contract.json"] = encoded(spec).decode()
        with self.assertRaisesRegex(ValueError, "1024 contracts"):
            build(files)


if __name__ == "__main__":
    unittest.main()
