"""Random draft edits, refused edits, undo, redo, discard and publication against an independent history."""
from copy import deepcopy
import json
import os
from pathlib import Path
import random
import tempfile
import unittest

from esql_publish import DRAFT
from esql_source import cell, encoded
from esql_work import execute

COLUMNS = ["id", "name", "amount", "data"]
DEPTH = 16


class UndoModel(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-undo-")
        self.addCleanup(temp.cleanup)
        root = Path(temp.name).resolve()
        self.source, self.work = root / "src", root / "work"
        for folder in ("schema", "columns"):
            (self.source / folder).mkdir(parents=True)
        (self.source / "profile.json").write_bytes(encoded(dict(format=1, id="undo_model", databases=dict(
            catalog=dict(storage="image", tables=["item"])))))
        (self.source / "schema/item.sql").write_text(
            "CREATE TABLE item(id TEXT PRIMARY KEY NOT NULL,name TEXT NOT NULL,amount INTEGER,data TEXT) STRICT;\n")
        (self.source / "columns/item.json").write_text('{"table":"item","columns":{"data":{"type":"json"}}}')

    def call(self, action, **request):
        return execute(action, self.source, self.work, dict(dict(table="item"), **request))

    def observe(self):
        page = self.call("page", limit=200)
        rows = {row[0]["value"]: row[1:] for row in page["rows"]}
        return rows, page["can_undo"], page["can_redo"], page["draft"]

    def test_history_matches_the_model(self):
        seed, scale = int(os.environ.get("ESQL_SEED", 20261223)), int(os.environ.get("ESQL_SCALE", 1))
        r = random.Random(seed)
        self.call("init")
        rows, undo, redo, published = {}, [], [], {}
        counts, refused = {}, 0
        names = ["", "it's", "two\nlines", "雪", "\\N", "NULL", "a\tb"]
        for step in range(110 * scale):
            kinds = ["edit"] * 4 + ["paste"] * 2 + ["json"] * 2 + ["import"] * 2 + ["undo"] * 5 + ["redo"] * 3 + ["discard", "publish", "trial"]
            kind = r.choice(kinds) if rows else "import"
            before, proposed, failing = deepcopy(rows), deepcopy(rows), False
            key = r.choice(sorted(rows)) if rows else None

            def change(target):
                position, value = r.choice([(0, cell(r.choice(names))), (1, cell(r.choice([None, 0, -1, 2**63 - 1, r.randrange(100)])))])
                edit = dict(column=COLUMNS[position + 1], key=[cell(target)], expected_cell=proposed[target][position], value=value)
                fault = r.random()
                if fault < .08:
                    edit["expected_cell"] = cell("somebody else's edit")
                elif fault < .14:
                    edit["value"] = cell(None) if position == 0 else cell("not a number")
                elif fault < .18:
                    edit["key"] = [cell("missing")]
                elif fault < .22:
                    edit["column"] = "id"
                else:
                    return edit, (target, position, value), False
                return edit, None, True

            request, action = {}, kind
            if kind in ("edit", "trial"):
                action = "edit"
                request, applied, failing = change(key)
                if applied and kind == "edit":
                    proposed[applied[0]][applied[1]] = applied[2]
                if kind == "trial":
                    request["validate_only"] = True
            elif kind == "paste":
                edits, seen = [], set()
                for target in r.sample(sorted(rows), r.randint(1, min(4, len(rows)))):
                    edit, applied, bad = change(target)
                    failing |= bad
                    edits.append(dict(edit, table="item"))
                    if applied:
                        proposed[applied[0]][applied[1]] = applied[2]
                request = dict(edits=edits)  # One bad cell refuses the whole block.
            elif kind == "json":
                action = "json_edit"
                old = proposed[key][2]
                document = json.loads(old["value"]) if old["type"] == "text" else None
                request = dict(column="data", key=[cell(key)], expected_cell=old)
                if document is None or r.random() < .2:
                    raw = r.choice(['{"a":1,"b":[1,2]}', '{"a":{"x":"y"},"b":[]}'])
                    request.update(path=[], operation="replace", raw=raw)
                    proposed[key][2] = cell(raw)
                else:
                    raw = r.choice(["7", '"text"', "[1, 2]"])
                    request.update(path=["a"], operation="replace", raw=raw)
                    document["a"] = json.loads(raw)
                    proposed[key][2] = document  # Compared as a value, because the tool keeps the author's spacing.
                if r.random() < .15:
                    request["raw"], failing = '{"broken"', True
            elif kind == "import":
                table = []
                for number in range(r.randint(1, 4)):
                    target = f"k{r.randrange(8)}"
                    if any(row[0]["value"] == target for row in table):
                        continue
                    values = [cell(r.choice(names)), cell(r.randrange(50)), cell(None)]
                    table.append([cell(target), *values])
                    proposed[target] = values
                if r.random() < .15:
                    table[-1][1], failing = cell(None), True
                request = dict(columns=COLUMNS, rows=table)
            elif kind == "undo":
                failing = not undo
                proposed = undo[-1] if undo else proposed
            elif kind == "redo":
                failing = not redo
                proposed = redo[-1] if redo else proposed
            elif kind == "discard":
                proposed = deepcopy(published)
            elif kind == "publish":
                action = "sync"

            where = f"seed {seed} step {step} {kind}: {request}"
            draft = (self.work / DRAFT).read_bytes() if (self.work / DRAFT).exists() else None
            try:
                self.call(action, **request)
                self.assertFalse(failing, where + " should be refused")
            except ValueError as error:
                if not failing:
                    raise AssertionError(where) from error
                refused += 1
                now = (self.work / DRAFT).read_bytes() if (self.work / DRAFT).exists() else None
                self.assertEqual(now, draft, where + " was refused and still changed the draft")
                proposed = before
            except Exception as error:  # SQLite and type errors reach the editor as text as well.
                if not failing:
                    raise AssertionError(where) from error
                refused += 1
                proposed = before
            else:
                counts[kind] = counts.get(kind, 0) + 1

            actual, can_undo, can_redo, drafted = self.observe()
            for target, values in proposed.items():
                if isinstance(values[2], dict) and "type" not in values[2]:
                    self.assertEqual(json.loads(actual[target][2]["value"]), values[2], where)
                    values[2] = actual[target][2]
            self.assertEqual(actual, proposed, where)
            if not failing:
                if kind == "undo":
                    undo.pop()
                    redo = (redo + [before])[-DEPTH:]
                elif kind == "redo":
                    redo.pop()
                    undo = (undo + [before])[-DEPTH:]
                elif kind == "publish":
                    published, undo, redo = deepcopy(proposed), [], []
                elif kind == "discard":
                    undo, redo = [], []
                elif proposed != before:
                    undo, redo = (undo + [before])[-DEPTH:], []
            rows = proposed
            self.assertEqual((can_undo, can_redo), (bool(undo), bool(redo)), where)
        self.assertGreater(refused, 5)
        self.assertTrue(set(counts) >= {"edit", "paste", "json", "import", "undo", "redo", "discard", "publish"}, counts)


if __name__ == "__main__":
    unittest.main()
