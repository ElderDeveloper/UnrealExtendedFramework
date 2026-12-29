"""Handwritten contracts as both editors write them."""
import json
from pathlib import Path
import tempfile
import unittest

from esql_contract import contract_text
from esql_source import parse
from esql_testing import project_files, write_tree
from esql_work import execute

PATH = "queries/rewards.contract.json"


class Contracts(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-contract-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        files = project_files()
        files[PATH] = contract_text(parse(files[PATH]))
        self.source = write_tree(self.root / "src", files)

    def call(self, action, **request):
        return execute(action, self.source, self.root / "work", request)

    def test_the_order_does_not_depend_on_the_caller(self):
        spec = dict(columns=[dict(type="text", pin="json", member="Goals", alias="goals", id="out_01")], id="goals", x_note="own", mode="read", row="FGoal",
                    parameters=[dict(default=1.0, type="double", name="least", id="in_01")], budget=dict(max_rows=5, **{"class": "interaction"}), version=1, node="Goals")
        text = contract_text(spec)
        self.assertEqual(["id", "version", "mode", "node", "row", "budget", "parameters", "columns", "x_note"], list(json.loads(text)))
        self.assertIn('"id": "in_01",\n      "name": "least",\n      "type": "double",\n      "default": 1\n', text)
        self.assertIn('"alias": "goals",\n      "member": "Goals",\n      "type": "text",\n      "pin": "json"', text)
        self.assertEqual(text, contract_text(dict(reversed(spec.items()))))

    def test_an_unchanged_contract_keeps_its_bytes(self):
        old = '{"version":1, "id":"goals","parameters":[{"id":"in_01","name":"least","type":"double","default":1.0}]}'
        self.assertEqual(old, contract_text(parse(old), old))
        self.assertNotEqual(old, contract_text(dict(parse(old), version=2), old))

    def test_save_through_the_draft(self):
        self.call("init")
        before = (self.source / PATH).read_text(encoding="utf-8")
        contract = parse(before)
        self.assertEqual(before, contract_text(contract))
        contract["columns"][0].update(member="MissionId")
        contract["node"] = "Mission numbers"
        self.call("file_save", path=PATH, contract=contract, expected=before)
        self.assertEqual("Mission numbers", parse(self.call("file_read", paths=[PATH])["files"][PATH])["node"])
        for change, reason in ((dict(type="blob"), "Unsupported field type"), (dict(alias="wrong"), "aliases differ"), (dict(type="int64", pin="json"), "Only a text pin")):
            broken = parse(before)
            broken["columns"][0].update(change)
            self.assertRaisesRegex(ValueError, reason, self.call, "file_save", path=PATH, contract=broken)
        self.assertRaisesRegex(ValueError, "changed since it was opened", self.call, "file_save", path=PATH, contract=contract, expected=before)
        self.call("sync")
        self.assertIn('"version": 1,\n  "mode": "read",\n  "node": "Mission numbers",\n  "cardinality"', (self.source / PATH).read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
