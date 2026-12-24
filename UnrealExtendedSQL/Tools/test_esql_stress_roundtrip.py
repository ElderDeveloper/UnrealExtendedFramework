"""Random schemas and hostile values through export, a clean checkout and a second export.

Set ESQL_SEED for other data and ESQL_SCALE for longer runs. Every failure names the seed and the step."""
from contextlib import closing
import json
import os
from pathlib import Path
import random
import sqlite3
import subprocess
import sys
import tempfile
import unittest

from esql_source import cell, encoded, quote
from esql_work import execute

SEED = int(os.environ.get("ESQL_SEED", 20561))
SCALE = float(os.environ.get("ESQL_SCALE", 1))
COLUMNS = ["id", "Max Health", "order", 'a"b', "çığ", "select", "x-y", "1st", "`t`", "[k]", "per cent%", "emoji😀",
           "UPPER", "semi;colon", "dash--dash", "/*c*/", "q'uote", "new\nline", "tab\t"]
INTEGERS = [0, 1, -1, 2**63 - 1, -2**63, 2**53 + 1]
REALS = [0.0, 1.5, -2.25, 1e-40, 1e100, 0.1, 1 / 3, 123456789.125]
TEXTS = ["", " ", "\\N", "\\", "\\text:a", "'", '"', "a\nb", "\r\n", "\r", ";", "--", "/*", "é", "e\u0301", "\ufeff", "\u2028",
         "😀", "NULL", "1", "1.0", "0x10", "%d", ":p", "?1", "$a", "@b", "\x1a", "<<<<<<< a\n=======\n>>>>>>> b"]


def project(root, tables, rows=None):
    """Write a format-1 source folder. tables maps a name to its CREATE statement."""
    for folder in ("schema", "rows"):
        (root / folder).mkdir(parents=True)
    (root / "profile.json").write_bytes(encoded(dict(format=1, id="stress", databases=dict(
        catalog=dict(storage="image", tables=sorted(tables))))))
    for table, ddl in tables.items():
        (root / "schema" / f"{table}.sql").write_bytes(ddl.encode())
    for table, text in (rows or {}).items():
        (root / "rows" / f"{table}.rows.sql").write_bytes(text.encode())
    return root


class RoundTrip(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-stress-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()

    def value(self, rng, kind):
        if rng.random() < 0.12:
            return None
        characters = [chr(rng.choice([rng.randrange(1, 0xd800), rng.randrange(0xe000, 0x110000)])) for _ in range(rng.randrange(12))]
        choices = [[*INTEGERS, rng.randrange(-10**6, 10**6)], [*REALS, rng.uniform(-1e6, 1e6), rng.random() * 10**rng.uniform(-40, 99)],
                   [*TEXTS, "".join(characters), "x" * rng.randrange(300)], [b"", b"\0", rng.randbytes(rng.randrange(40))]]
        return rng.choice(choices[{"INTEGER": 0, "INT": 0, "REAL": 1, "TEXT": 2, "BLOB": 3}.get(kind, rng.randrange(4))])

    def table(self, rng, name):
        strict = rng.random() < 0.7
        kinds = ["INTEGER", "INT", "REAL", "TEXT", "BLOB"] + (["ANY"] if strict else ["", "VARCHAR(20)", "NUMERIC", "DOUBLE"])
        columns = [(c, rng.choice(kinds)) for c in rng.sample(COLUMNS, rng.randrange(1, 9))]
        keys = [c for c, _ in rng.sample(columns, min(len(columns), rng.choice([1, 1, 2, 3])))]
        parts = [f"{quote(c)} {kind}{' NOT NULL' if c in keys else ''}" for c, kind in columns]
        if rng.random() < 0.3:
            parts.append(f"derived TEXT GENERATED ALWAYS AS (typeof({quote(columns[0][0])})) {rng.choice(['VIRTUAL', 'STORED'])}")
        parts.append(f"PRIMARY KEY ({','.join(map(quote, keys))})")
        options = ["STRICT"] * strict + ["WITHOUT ROWID"] * (rng.random() < 0.3)
        return f"CREATE TABLE {name} ({', '.join(parts)}) {', '.join(options)};\n", columns

    def contents(self, path, tables):
        with closing(sqlite3.connect(path)) as db:
            return {t: sorted(repr(row) for row in db.execute("SELECT " + ",".join(
                f"{quote(c)},typeof({quote(c)})" for c, _ in columns) + f" FROM {t}")) for t, (_, columns) in tables.items()}

    def test_random_schemas_and_rows_export_to_identical_text(self):
        for step in range(max(1, int(10 * SCALE))):
            seed = SEED + step
            rng = random.Random(seed)
            tables = {f"t{i}": self.table(rng, f"t{i}") for i in range(rng.randrange(1, 4))}
            root = self.root / str(step)
            source = project(root / "source", {t: ddl for t, (ddl, _) in tables.items()})
            with self.subTest(seed=seed, step=step, schema=[ddl for ddl, _ in tables.values()]):
                execute("init", source, root / "work", {})
                with closing(sqlite3.connect(root / "work/work.db", isolation_level=None)) as db:
                    for table, (_, columns) in tables.items():
                        insert = f"INSERT INTO {table} ({','.join(quote(c) for c, _ in columns)}) VALUES ({','.join('?' * len(columns))})"
                        for _ in range(rng.randrange(12)):
                            try:
                                db.execute(insert, [self.value(rng, kind) for _, kind in columns])
                            except sqlite3.IntegrityError:
                                pass  # A repeated or missing key.
                written = self.contents(root / "work/work.db", tables)
                execute("sync", source, root / "work", {})
                first = {p.name: p.read_bytes() for p in (source / "rows").iterdir()}
                if rng.random() < 0.5:  # Git for Windows may check out CRLF.
                    for path in (source / "rows").iterdir():
                        path.write_bytes(path.read_bytes().replace(b"\n", b"\r\n"))
                execute("init", source, root / "clean", {})
                self.assertEqual(self.contents(root / "clean/work.db", tables), written)
                for work in ("clean", "work"):
                    self.assertEqual(execute("sync", source, root / work, {})["files"], [])
                self.assertEqual({p.name: p.read_bytes().replace(b"\r\n", b"\n") for p in (source / "rows").iterdir()}, first)

    def test_text_with_many_line_breaks(self):
        # A formatted JSON document, a dialogue or a script easily has 500 lines.
        source = project(self.root / "source", {"t": "CREATE TABLE t(id INTEGER PRIMARY KEY, s TEXT NOT NULL) STRICT;"})
        work = self.root / "work"
        execute("init", source, work, {})
        texts = ["\n" * 499, "\n" * 500, "it's; -- \r\n" * 700, "\r" * 20000 + "end"]
        for step, text in enumerate(texts):
            with self.subTest(step=step, breaks=text.count("\n") + text.count("\r")):
                execute("import", source, work, dict(table="t", columns=["id", "s"], rows=[[cell(step), cell(text)]]))
                execute("sync", source, work, {})
                clean = self.root / f"clean{step}"
                rows = execute("init", source, clean, dict(table="t"))["rows"]
                self.assertEqual(rows[-1], [cell(step), cell(text)])
                self.assertEqual(execute("sync", source, clean, {})["files"], [])

    def test_a_negative_zero_does_not_stop_an_import(self):
        # The editor sends -0 for a float of -0.0 in a Data Table. SQLite stores 0.0 in such a column.
        tables = {"strict": "CREATE TABLE strict(id INTEGER PRIMARY KEY, r REAL, a ANY) STRICT;",
                  "loose": "CREATE TABLE loose(id INTEGER PRIMARY KEY, r DOUBLE, a BLOB);"}
        source, work = project(self.root / "source", tables), self.root / "work"
        execute("init", source, work, {})
        zero, minus = cell(0.0), dict(type="real", value="-0")
        for table in tables:
            with self.subTest(table=table):
                rows = [[cell(1), minus, minus], [cell(2), cell(-1.5), zero]]
                reply = execute("import", source, work, dict(table=table, columns=["id", "r", "a"], rows=rows))
                expected = [[cell(1), zero, cell(-0.0)], [cell(2), cell(-1.5), zero]]
                self.assertEqual(reply["rows"], expected)
                edit = dict(table=table, key=[cell(2)], column="r", value=minus)
                self.assertEqual(execute("edit", source, work, edit)["rows"][1][1], zero)
        execute("sync", source, work, {})
        self.assertEqual(execute("init", source, self.root / "clean", dict(table="strict"))["rows"][0], [cell(1), zero, cell(-0.0)])
        self.assertEqual(execute("sync", source, self.root / "clean", {})["files"], [])

    def test_exported_cells_of_any_length_import_again(self):
        source = project(self.root / "source", {"t": "CREATE TABLE t(id INTEGER PRIMARY KEY, s TEXT, b BLOB) STRICT;"})
        work = self.root / "work"
        execute("init", source, work, {})
        rows = [[cell(step), cell("x" * size), cell(bytes(size // 2))] for step, size in enumerate((131072, 131073, 400000))]
        execute("import", source, work, dict(table="t", columns=["id", "s", "b"], rows=rows))
        for kind in ("csv", "json"):
            with self.subTest(kind=kind):
                request = dict(table="t", format=kind, path=str(self.root / f"t.{kind}"))
                execute("export", source, work, request)
                execute("init", source, self.root / kind, {})
                self.assertEqual(execute("import", source, self.root / kind, request)["rows"], rows)
        with self.subTest(kind="paste"):
            page = execute("page", source, work, dict(table="t"))
            targets = [dict(key=[page["rows"][0][0]], cells=page["rows"][0])]
            reply = execute("paste", source, work, dict(table="t", column="s", tsv="y" * 200000, targets=targets))
            self.assertEqual(reply["rows"][0][1], cell("y" * 200000))

    def test_every_call_answers_with_one_json_object(self):
        source = project(self.root / "source", {"t": "CREATE TABLE t(id INTEGER PRIMARY KEY, s TEXT) STRICT;"})
        execute("init", source, self.root / "work", {})
        for name, data in (("quote", b'id,s\r\n1,"a"b\r\n'), ("open", b'id,s\r\n1,"a'), ("latin", b"id,s\r\n1,caf\xe9\r\n")):
            (self.root / f"{name}.csv").write_bytes(data)
        (self.root / "deep.json").write_bytes(b"[" * 100000)
        requests = {name: encoded(dict(table="t", format=name.split(".")[1], path=str(self.root / name)))
                    for name in ("quote.csv", "open.csv", "latin.csv", "deep.json")}
        requests["nested request"] = b'{"key":' + b"[" * 100000 + b"]" * 100000 + b"}"
        requests["truncated request"] = b'{"table":"t'
        for name, request in requests.items():
            (self.root / "request.json").write_bytes(request)
            reply = subprocess.run([sys.executable, "-B", Path(__file__).with_name("esql.py"), "import", "--source", source,
                                    "--work", self.root / "work", "--request", self.root / "request.json"], capture_output=True)
            with self.subTest(input=name):
                self.assertEqual(reply.returncode, 1)
                self.assertTrue(reply.stdout, reply.stderr[-300:])
                answer = json.loads(reply.stdout)
                self.assertIs(answer["ok"], False)
                self.assertTrue(answer["error"])


if __name__ == "__main__":
    unittest.main()
