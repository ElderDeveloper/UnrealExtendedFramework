"""Work and storage that must not grow with the wrong thing. Counters only, because clocks lie on a busy machine.

ESQL_SCALE multiplies the number of rows and tables."""
import cProfile
from pathlib import Path
import pstats
import sqlite3
import tempfile
import unittest
from unittest.mock import patch

from esql_source import cell, compile_tree, encoded, inserts, parse, read_tree
from esql_work import execute
from test_esql_stress_roundtrip import SCALE, project

COLUMNS = ["id", "name", "price", "weight", "note"]
SCHEMA = "CREATE TABLE {0}(id TEXT PRIMARY KEY NOT NULL, name TEXT NOT NULL, price INTEGER NOT NULL, weight REAL, note TEXT) STRICT;"


def rows(table, count):
    return inserts(table, dict(columns=COLUMNS, rows=[[cell(f"item_{n:06}"), cell(f"Item {n}"), cell(n % 997), cell(n / 7),
                                                       cell(None)] for n in range(count)]))


def calls(action):
    """Count Python and C function calls. The number is the same in every run."""
    profile = cProfile.Profile()
    profile.runcall(action)
    return pstats.Stats(profile).total_calls


class Scale(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-stress-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()

    def opened(self, count):
        source, work = project(self.root / f"s{count}", {"t": SCHEMA.format("t")}, {"t": rows("t", count)}), self.root / f"w{count}"
        execute("init", source, work, {})
        return lambda action, **request: execute(action, source, work, dict(request, table="t", limit=32)), work

    def test_calls_for_each_row(self):
        small, large = 500, int(4000 * max(1, SCALE))
        cost = {}
        for count in (small, large):
            call, _ = self.opened(count)
            edit = lambda n, call=call: call("edit", key=[cell(f"item_{n:06}")], column="price", value=cell(5555))
            cost[count] = dict(open=calls(lambda: call("page")), edit=calls(lambda: edit(5)), edit_again=calls(lambda: edit(400)),
                               open_draft=calls(lambda: call("page")), publish=calls(lambda: call("sync")))
        # The first version made 382, 588, 699, 538 and 757 calls for each row, this one 0, 48, 51, 3 and 54.
        for action, limit in dict(open=20, edit=150, edit_again=150, open_draft=40, publish=200).items():
            with self.subTest(action=action):
                each = (cost[large][action] - cost[small][action]) / (large - small)
                self.assertLess(each, limit, f"{action} makes {each:.0f} calls for each row of the table")

    def test_a_page_and_a_draft_hold_what_was_asked_for(self):
        sizes = {}
        for count in (500, int(4000 * max(1, SCALE))):
            call, work = self.opened(count)
            page = call("page")
            self.assertEqual([page["rows"][n][0] for n in range(32)], [key[0] for key in page["saved_keys"][:32]])
            call("edit", key=[cell("item_000123")], column="price", value=cell(5555))
            call("edit", key=[cell("item_000124")], column="price", value=cell(5555))
            sizes[count] = len(encoded(page)), (work / "drafts/changes.json").stat().st_size
        (small_page, small_draft), (page, draft) = sizes.values()
        self.assertLess(page, small_page + 1000, "A page of 32 rows carries something for every other row")
        self.assertLess(draft, small_draft + 1000, "A draft of two cells carries the whole table")

    def test_a_workspace_of_the_first_version_keeps_its_draft(self):
        # Its base does not name the database image, and its draft holds complete tables.
        call, work = self.opened(40)
        for number in (3, 30):
            edited = call("edit", key=[cell(f"item_{number:06}")], column="price", value=cell(5555))
        base = parse((work / "base/state.json").read_bytes())
        draft = parse((work / "drafts/changes.json").read_bytes())
        complete = base["state"]["tables"]["t"]["rows"]
        for state in (draft["before"], draft["after"], *(frame["state"] for frame in draft["undo"] + draft["redo"])):
            table = state["tables"]["t"]
            if "kept" in table:
                start, end = table.pop("kept")
                table["rows"] = complete[:start] + table["rows"] + complete[len(complete) - end:]
            self.assertEqual(len(table["rows"]), 40)
        base.pop("image", None)
        (work / "base/state.json").write_bytes(encoded(base))
        (work / "drafts/changes.json").write_bytes(encoded(draft))
        page = call("page")
        self.assertEqual((page["rows"], page["sql"], page["can_undo"]), (edited["rows"], edited["sql"], True))
        self.assertEqual(call("undo")["rows"][3][2], cell(5555))
        self.assertEqual(call("undo")["rows"][3][2], cell(3))
        self.assertEqual(call("redo")["rows"][3][2], cell(5555))
        call("sync")
        self.assertEqual(call("page")["rows"][3][2], cell(5555))

    def test_a_folder_is_resolved_once_for_all_its_files(self):
        tables = [f"t{n:03}" for n in range(int(200 * max(1, SCALE)))]
        source = project(self.root / "source", {t: SCHEMA.format(t) for t in tables}, {t: rows(t, 1) for t in tables})
        resolved = []
        resolve = Path.resolve
        with patch.object(Path, "resolve", lambda path, *args, **kw: (resolved.append(path), resolve(path, *args, **kw))[1]):
            self.assertEqual(len(read_tree(source)), 2 * len(tables) + 1)
        self.assertLess(len(resolved), 20)

    def test_semicolons_inside_text_cost_nothing_extra(self):
        text = "word; " * int(4000 * max(1, SCALE))
        source = project(self.root / "source", {"t": "CREATE TABLE t(id INTEGER PRIMARY KEY, s TEXT) STRICT;"},
                         {"t": inserts("t", dict(columns=["id", "s"], rows=[[cell(1), cell(text)]]))})
        (source / "scripts").mkdir()
        (source / "scripts/copy.sql").write_text(f"INSERT INTO t VALUES(2,'{text}');\n", encoding="utf-8")
        read = []
        complete = sqlite3.complete_statement
        with patch("sqlite3.complete_statement", lambda sql: (read.append(len(sql)), complete(sql))[1]):
            state, _, _ = compile_tree(read_tree(source))
        self.assertEqual([row[1]["value"] == text for row in state["tables"]["t"]["rows"]], [True, True])
        self.assertLess(sum(read), 10 * len(text), f"{sum(read)} characters scanned for {2 * len(text)} characters of SQL")


if __name__ == "__main__":
    unittest.main()
