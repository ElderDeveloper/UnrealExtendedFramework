"""The sample of both editors is an ordinary project. Every file has the text that the tools generate."""
from pathlib import Path
import unittest

from esql_schema import managed, owners
from esql_source import build, inserts, parse, read_tree
from test_esql import Workspace as _Fixture

SAMPLE = Path(__file__).resolve().parents[1] / "Samples/Expedition"


class Sample(unittest.TestCase):
    setUp = _Fixture.setUp
    call = _Fixture.call

    def test_every_file_is_generated_text(self):
        files = read_tree(SAMPLE)
        state = build(files).state
        self.assertEqual({"mission", "region", "pilot", "progress", "crew_state", "audit_log"}, set(state["tables"]))
        for table, database in owners(files).items():
            self.assertIsNotNone(managed(files, table), table)
            folder = "rows" if database == "catalog" else "seeds"
            self.assertEqual(inserts(table, state["tables"][table]), files[f"{folder}/{table}.rows.sql"])
        self.assertIn("visual", parse(files["queries/list_missions.contract.json"]))

    def test_the_editors_can_change_everything(self):
        self.src = SAMPLE
        self.work = self.root / "sample"
        view = self.call("overview")
        self.assertEqual("", view["problem"])
        self.assertEqual([True] * 6, [t["managed"] and t["editable"] for t in view["tables"]])
        self.assertEqual({"rows": 0, "schema": 0, "files": 0, "total": 0}, view["changes"])
        self.assertEqual(["mission_board", "region_totals"], [v["name"] for v in view["views"]])
        self.assertEqual(5, len(view["queries"]))


del _Fixture


if __name__ == "__main__":
    unittest.main()
