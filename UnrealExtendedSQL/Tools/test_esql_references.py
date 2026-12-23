"""Read-only published lookups, typed JSON links and a reversible draft move."""
import subprocess
import sys
import unittest

from esql_references import path_review
from esql_source import cell, encoded, parse, read_tree
from test_esql import TOOLS, Workspace as _Fixture


class References(unittest.TestCase):
    call = _Fixture.call
    edit = _Fixture.edit
    setup_fixture = _Fixture.setUp

    def setUp(self):
        self.setup_fixture()
        self.route = r'{ "weight": 3.00, "targets": [{"id":"relay","ref":"\/Game\/A.A"},{"id":"beacon","ref":"/Game/A.A_C"}], "note":"keep /Game/A.A"}'
        self.rows.write_text(self.rows.read_text().replace("Light the beacon", self.route)
                             .replace("Repair the relay", '{"targets":[]}'))
        path = self.src / "columns/mission.json"
        path.parent.mkdir(exist_ok=True)
        path.write_bytes(encoded(dict(columns=dict(title=dict(type="json")),
                                      relationships=[dict(column="title", path="targets[*].id", target="mission")])))
        self.initial = read_tree(self.src)

    def test_published_links(self):
        req = self.root / "request.json"
        req.write_bytes(encoded(dict(include_links=True)))
        result = subprocess.run([sys.executable, "-B", TOOLS / "esql.py", "published_properties",
                                 "--request", req, "--source", self.src], capture_output=True, timeout=30)
        response = parse(result.stdout)
        self.assertTrue(response["ok"], response)
        self.assertEqual(response["links"][0], dict(table="mission", key=[cell("relay")],
                                                   location="mission['beacon'].title.targets[0].id"))
        self.assertEqual(len(response["links"]), 2)
        self.assertFalse(self.work.exists())
        self.assertEqual(self.initial, read_tree(self.src))

    def test_review_then_edit(self):
        self.call("init")
        request = dict(old_path="/Game/A.A", new_path="/Game/B.B")
        preview = self.call("path_review", **request)
        self.assertEqual(len(preview["hits"]), 2)
        self.assertEqual(len(preview["edits"]), 1)
        expected = self.route.replace(r"\/Game\/A.A", "/Game/B.B").replace("/Game/A.A_C", "/Game/B.B_C")
        self.assertEqual(preview["edits"][0]["value"], cell(expected))
        self.edit()
        with self.assertRaisesRegex(ValueError, "changed"):
            self.call("paste", edits=preview["edits"], expected_revision=preview["revision"])
        preview = self.call("path_review", **request)
        result = self.call("paste", edits=preview["edits"], expected_revision=preview["revision"])
        self.assertFalse(self.call("path_review", **request)["hits"])
        self.call("undo", expected_revision=result["revision"])
        with self.assertRaisesRegex(ValueError, "changed"):
            self.call("undo", expected_revision=result["revision"])
        self.assertEqual(self.call("path_review", **request)["review"], preview["review"])
        self.assertEqual(self.initial, read_tree(self.src))

    def test_class_package_export_and_key_guard(self):
        request = dict(old_path="/Game/A.A", new_path="/Game/B.B")
        files = {"columns/t.json": encoded(dict(columns=dict(bp=dict(type="class"), icon=dict(type="asset"),
                                                             data=dict(type="json"))))}
        row = [cell(7), cell("/Game/A.A_C"), cell("/Game/A"),
               cell("""["Texture2D'/Game/A.A'","keep '/Game/A.A'","/Game/A.A_extra"]""")]
        table = dict(keys=["id"], columns=["id", "bp", "icon", "data"], rows=[row])
        state = dict(tables=dict(t=table))
        result = path_review(state, files, request)
        self.assertEqual(len(result["hits"]), 3)
        values = {e["column"]: e["value"]["value"] for e in result["edits"]}
        self.assertEqual(values["bp"], "/Game/B.B_C")
        self.assertEqual(values["icon"], "/Game/B")
        self.assertEqual(values["data"], """["Texture2D'/Game/B.B'","keep '/Game/A.A'","/Game/A.A_extra"]""")
        table["keys"] = ["bp"]
        with self.assertRaisesRegex(ValueError, "key migration"):
            path_review(state, files, request)


del _Fixture


if __name__ == "__main__":
    unittest.main()
