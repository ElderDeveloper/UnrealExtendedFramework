"""Random Data Table, CSV and JSON exchanges against a model. A table that left the workbench long ago may not undo newer
edits, and an edit that only survives in the exported table has to come back."""
import csv
import os
from pathlib import Path
import random
import tempfile
import unittest

from esql_source import cell, encoded
from esql_work import execute

COLUMNS = ["id", "a", "b"]
MISSING = object()


class ExchangeModel(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-exchange-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()

    def call(self, action, **request):
        return execute(action, self.source, self.work, request)

    def fill(self, rows, **request):
        """Without an export ID an import simply writes the given rows, which makes it a fast bulk edit."""
        table = [[cell(key), *map(cell, values)] for key, values in sorted(rows.items())]
        return self.call("import", table="item", columns=COLUMNS, rows=table, **request)

    def take(self, rows, kind, path, **request):
        """Import what the user made of the exported table."""
        if kind == "typed":
            return self.fill(rows, **request)
        items = [(key, *values) for key, values in sorted(rows.items())]
        if kind == "json":
            path.write_bytes(encoded([dict(zip(COLUMNS, map(cell, item))) for item in items]))
        else:
            with path.open("w", encoding="utf-8", newline="") as stream:
                csv.writer(stream).writerows([COLUMNS, *([r"\N" if v is None else v for v in item] for item in items)])
        return self.call("import", table="item", format=kind, path=str(path))

    def rows(self):
        return {row[0]["value"]: tuple(None if c["type"] == "null" else c["value"] for c in row[1:])
                for row in self.call("page", table="item", limit=200)["rows"]}

    def change(self, r, rows, amount=.4, new=True):
        """Change some cells and add a row now and then."""
        result = {}
        for key, values in rows.items():
            updated = tuple(r.choice(self.words) if r.random() < .5 else v for v in values) if r.random() < amount else values
            if updated != values:
                result[key] = updated
        if new and r.random() < .4:
            result[f"k{r.randrange(9)}"] = (r.choice(self.words), None)
        return result

    def expect(self, saved, exported, now, table):
        """Decide every cell on its own. Returns the merged rows and the cells that changed on both sides."""
        result, conflicts = {}, set()
        for key in sorted(now.keys() | table.keys()):
            merged = []
            old, before, theirs, mine = (rows.get(key, (MISSING,) * 2) for rows in (saved, exported, now, table))
            if key not in table:
                result[key] = theirs
                continue
            if key not in now or key not in exported or key not in saved:
                # Whole rows: a key that the draft lost, or that only one side knows.
                if key not in now:
                    # Lost with a discarded edit, it returns. The workbench cannot delete a saved row.
                    merged = mine
                elif key not in exported:
                    if theirs != mine:
                        conflicts.add((key, "(row)"))
                    merged = mine
                else:
                    merged = []
                    for column, e, n, t in zip(COLUMNS[1:], before, theirs, mine):
                        if t == e or t == n:
                            merged.append(n)
                        else:
                            merged.append(t)
                            if n != e:
                                conflicts.add((key, column))
                result[key] = tuple(merged)
                continue
            for column, s, e, n, t in zip(COLUMNS[1:], old, before, theirs, mine):
                if n == t or n in (s, e):
                    merged.append(t)
                elif t == e:
                    merged.append(n)
                else:
                    merged.append(t)
                    conflicts.add((key, column))
            result[key] = tuple(merged)
        return result, conflicts

    def test_older_table_never_undoes_a_newer_edit(self):
        seed, scale = int(os.environ.get("ESQL_SEED", 20261223)), int(os.environ.get("ESQL_SCALE", 1))
        r = random.Random(seed)
        self.words = ["", "one", "two", "three", None]
        kinds = dict(kept=0, returned=0, conflict=0, table=0)
        for number in range(18 * scale):
            where = f"seed {seed} round {number}"
            self.source, self.work = self.root / str(number) / "src", self.root / str(number) / "work"
            (self.source / "schema").mkdir(parents=True)
            (self.source / "profile.json").write_bytes(encoded(dict(format=1, id="exchange_model", databases=dict(
                catalog=dict(storage="image", tables=["item"])))))
            (self.source / "schema/item.sql").write_text("CREATE TABLE item(id TEXT PRIMARY KEY NOT NULL,a TEXT,b TEXT) STRICT;\n")
            self.call("init")
            self.fill({f"k{i}": (r.choice(self.words), r.choice(self.words)) for i in range(5)})
            self.call("sync")
            saved = self.rows()
            edits = self.change(r, saved)
            if edits:
                self.fill(edits)
            exported = self.rows()
            kind = r.choice(["typed", "typed", "csv", "json"])
            path = self.root / str(number) / ("item." + kind)
            export = self.call("export", table="item", format=kind, **({} if kind == "typed" else dict(path=str(path))))
            identity = {k: export[k] for k in ("export_id",) if k in export}  # Older tools give none.

            # The draft moves on: nothing, a discard, an undo, more edits or a publication.
            step = r.choice(["nothing", "discard", "undo", "edit", "edit", "publish", "discard and edit"])
            if step.startswith("discard"):
                self.call("discard", table="item")
            if step == "undo" and edits:
                self.call("undo", table="item")
            if step == "publish":
                self.call("sync")
            if step.endswith("edit") or step == "publish":
                later = self.change(r, self.rows())
                if later:
                    self.fill(later)
            table = dict(exported)
            table.update(self.change(r, exported, .3))
            if number % 5 == 4:
                both = r.choice(sorted(exported.keys() & self.rows().keys()))
                self.fill({both: ("draft side", None)})
                table[both] = ("table side", None)
            now = self.rows()
            if r.random() < .3 and len(table) > 1 and number % 5 != 4:
                table.pop(r.choice(sorted(table)))  # A filtered table leaves other rows alone.

            wanted, conflicts = self.expect(saved, exported, now, table)
            detail = f"{where} ({kind}, {step})\nsaved {saved}\nexported {exported}\nnow {now}\ntable {table}"
            if conflicts:
                with self.assertRaises(ValueError, msg=detail) as caught:
                    self.take(table, kind, path, **identity)
                reported = getattr(caught.exception, "conflicts", None)
                self.assertIsNotNone(reported, "The refusal names no cells")
                self.assertEqual({(c["key"][0]["value"], c["column"]) for c in reported}, conflicts, detail)
                self.assertEqual(self.rows(), now, detail)
                kinds["conflict"] += 1
                continue
            self.take(table, kind, path, **identity)
            self.assertEqual(self.rows(), wanted, detail)
            kinds["kept"] += any(wanted[k] != table[k] for k in table)
            kinds["returned"] += any(wanted[k] != now.get(k) and table[k] == exported.get(k) for k in table)
            kinds["table"] += any(wanted[k] != now.get(k) and table[k] != exported.get(k) for k in table)
        self.assertTrue(all(kinds.values()), f"{where}: every outcome should occur, got {kinds}")


if __name__ == "__main__":
    unittest.main()
