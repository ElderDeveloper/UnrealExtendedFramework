"""One table changed in the grid, in the working database and in the source text, in random order, against a model.

The three sides never touch the same cell, so nothing may conflict, and no accepted change may ever disappear.
Set ESQL_SEED for another sequence and ESQL_SCALE for longer ones."""
from contextlib import closing
from pathlib import Path
import random
import sqlite3
import tempfile
import unittest

from esql_source import cell, compile_tree, decode, inserts, read_tree
from esql_work import execute
from test_esql_stress_roundtrip import SCALE, SEED, project

COLUMNS = ["zone", "slot", "name", "amount", "note"]
FIELDS = COLUMNS[2:]


class Merge(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-stress-")
        self.addCleanup(temp.cleanup)
        root = Path(temp.name).resolve()
        self.source = project(root / "source", {"t": "CREATE TABLE t(zone TEXT NOT NULL, slot INTEGER NOT NULL, name TEXT, "
                                                     "amount INTEGER, note TEXT, PRIMARY KEY(zone, slot)) STRICT;"})
        self.work = root / "work"

    def call(self, action, **request):
        return execute(action, self.source, self.work, dict(request, table="t", limit=1000))

    @staticmethod
    def typed(rows):
        return [[cell(v) for v in (*key, *(row[f] for f in FIELDS))] for key, row in sorted(rows.items())]

    @staticmethod
    def plain(rows):
        return {(decode(r[0]), decode(r[1])): dict(zip(FIELDS, map(decode, r[2:]))) for r in rows}

    def test_no_side_ever_loses_a_change(self):
        for run in range(max(1, int(2 * SCALE))):
            with self.subTest(seed=SEED + run):
                self.exercise(random.Random(SEED + run), 45)

    def test_a_spreadsheet_that_changed_the_same_cell_names_it(self):
        text = {("zone", n): dict(name=f"row {n}", amount=n, note=None) for n in range(40)}
        (self.source / "rows/t.rows.sql").write_bytes(inserts("t", dict(columns=COLUMNS, rows=self.typed(text))).encode())
        self.call("init")
        exchange = dict(format="csv", path=str(self.source.parent / "t.csv"))
        self.call("export", **exchange)
        self.call("edit", key=[cell("zone"), cell(23)], column="name", value=cell("from the grid"))
        path = Path(exchange["path"])
        path.write_bytes(path.read_bytes().replace(b"row 23,", b"from the file,").replace(b"row 7,", b"also new,"))
        with self.assertRaisesRegex(ValueError, "name of .*'zone', 23.*'from the file'.*'from the grid'") as refused:
            self.call("import", **exchange)
        conflict, = refused.exception.conflicts
        for choice, name in (("source", "from the grid"), ("local", "from the file")):
            reply = self.call("import", choices={conflict["id"]: choice}, **exchange)
            self.assertEqual([decode(reply["rows"][n][2]) for n in (7, 23)], ["also new", name])
            self.call("undo")

    def exercise(self, rng, steps):
        counter = iter(range(10**6))
        fresh = lambda: dict(name=rng.choice(["", "a'b", "é\n", None]), amount=next(counter), note=f"note {next(counter)}")
        new_key = lambda: (rng.choice(["a", "A", "a|b", "ä"]), next(counter) - 50)
        text = {new_key(): fresh() for _ in range(6)}  # The source files.
        rows = self.source / "rows/t.rows.sql"
        save = lambda: rows.write_bytes(inserts("t", dict(columns=COLUMNS, rows=self.typed(text))).encode())
        save()
        if self.work.exists():
            for path in sorted(self.work.rglob("*"), reverse=True):
                path.rmdir() if path.is_dir() else path.unlink()
        self.call("init")
        database = {k: dict(v) for k, v in text.items()}
        grid = {k: dict(v) for k, v in text.items()}  # What the grid shows: the database and the draft on top of it.
        owner = {}  # Who changed a cell, or a whole row, since the last publication.
        history = []

        def free(rows, side, whole=False):
            """Cells of existing rows that no other side changed. whole picks rows nobody touched at all."""
            return [(k, f) for k in sorted(rows) for f in FIELDS if owner.get((k, None), side) == side and
                    (all((k, x) not in owner for x in FIELDS) and (k, None) not in owner if whole else
                     owner.get((k, f), side) == side)]

        for step in range(steps):
            action = rng.choice(["grid"] * 6 + ["insert"] + ["database"] * 4 + ["text"] * 3 + ["delete", "publish"])
            side = {"text": "text", "database": "database"}.get(action, "grid")
            if action == "delete":  # The grid cannot delete a row.
                side = rng.choice(["text", "database"])
            target = dict(grid=grid, database=database, text=text)[side]
            history.append(action)
            label = f"step {step} of {history}"
            if action in ("insert", "delete") or side != "grid" and rng.random() < 0.5:
                if action == "delete":
                    choices = free(target, side, whole=True)
                    if not choices:
                        continue
                    key = rng.choice(choices)[0]
                    values = None
                else:
                    key, values = new_key(), fresh()
                owner[key, None] = side
            elif action != "publish":
                # A row that one side added belongs to it until the others have seen it. The grid sees the database at once.
                choices = free(target, side)
                added = [(k, f) for k in sorted(grid) for f in FIELDS if owner.get((k, None)) == "database"
                         and owner.get((k, f), "grid") == "grid"] if side == "grid" else []
                if not choices and not added:
                    continue
                key, field = rng.choice(added if added and (not choices or rng.random() < 0.4) else choices)
                values = dict(target[key], **{field: fresh()[field]})
                owner[key, field] = side

            if action == "publish":
                plan = self.call("preview")
                self.assertEqual(plan["conflicts"], [], label)
                self.call("sync", expected_revision=plan["revision"])
                wanted = {k: dict(v) for k, v in text.items()}
                for (key, field), side in owner.items():
                    if side == "text":
                        continue
                    if key not in grid:
                        wanted.pop(key, None)
                    elif field is None:
                        wanted[key] = dict(grid[key])
                    elif key in wanted:
                        wanted[key][field] = grid[key][field]
                self.assertEqual(self.plain(compile_tree(read_tree(self.source))[0]["tables"]["t"]["rows"]), wanted, label)
                text, database, grid = ({k: dict(v) for k, v in wanted.items()} for _ in range(3))
                owner.clear()
            elif side == "grid":
                if key in grid:
                    reply = self.call("edit", key=[cell(v) for v in key], column=field, value=cell(values[field]))
                else:
                    reply = self.call("import", columns=COLUMNS, insert=True, rows=self.typed({key: values}))
                grid[key] = values
                self.assertEqual(self.plain(reply["rows"]), grid, label)
            elif side == "database":
                with closing(sqlite3.connect(self.work / "work.db")) as db:
                    db.execute("DELETE FROM t WHERE zone=? AND slot=?", key)
                    if values is None:
                        del database[key], grid[key]
                    else:
                        db.execute("INSERT INTO t VALUES(?,?,?,?,?)", (*key, *(values[f] for f in FIELDS)))
                        shown = grid.get(key, {})
                        grid[key] = {f: shown[f] if owner.get((key, f)) == "grid" else values[f] for f in FIELDS}
                        database[key] = values
                    db.commit()
            else:
                text.pop(key) if values is None else text.update({key: values})
                save()
            self.assertEqual(self.plain(self.call("page")["rows"]), grid, label)


if __name__ == "__main__":
    unittest.main()
