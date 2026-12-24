"""Acceptance checks for the delivery example, spanning separate workbench processes."""
import csv
import io
import json
from pathlib import Path
import random
import subprocess
import sys
import unittest

from esql_json import decoded, document, patch, quoted, read, tree
from esql_publish import DRAFT
from esql_source import cell, encoded, parse, read_tree
from test_esql import TOOLS, Workspace as _Fixture

ROUTE = ' {\n  "a/b": [0, {"雪": 3.00, "keep":"\\u0041"}], "":false\n} '
CARGO = '[{"item":"O\'Brien","price":0.10},null]'
DELIVERY = dict(table="delivery", keys=["id"], columns=[
    dict(name="id", type="TEXT"),
    dict(name="mission_id", type="TEXT", not_null=True),
    dict(name="quantity", type="INTEGER", default=cell(1)),
    dict(name="route", type="TEXT", json=True, default=cell(ROUTE)),
    dict(name="cargo", type="TEXT", json=True, default=cell(CARGO)),
], references=[dict(columns=["mission_id"], table="mission", target=["id"])])


class Authoring(unittest.TestCase):
    call = _Fixture.call
    setup_fixture = _Fixture.setUp

    def apply(self, design):
        return self.call("schema_apply", design=design,
                         expected_revision=self.call("schema_preview", design=design)["revision"])

    def setUp(self):
        self.setup_fixture()
        self.initial = read_tree(self.src)
        self.call("init")
        self.apply(DELIVERY)
        self.page = self.call("import", table="delivery", columns=["id", "mission_id"], insert=True,
                              rows=[[cell(x), cell("beacon")] for x in ("a", "b")])
        self.draft = self.work / DRAFT
        self.field = dict(table="delivery", key=[cell("a")], column="route", expected_cell=cell(ROUTE))
        self.targets = [dict(key=[row[0]], cells=row) for row in self.page["rows"]]

    def test_independent_json_fields_and_atomic_paste(self):
        path = ["a/b", "1", "雪"]
        leaf = self.call("json_tree", **self.field, path=path)
        self.assertEqual((leaf["kind"], leaf["raw"]), ("number", "3.00"))
        self.assertEqual(self.call("json_tree", **self.field, path=[""])["raw"], "false")
        route = self.call("json_edit", **self.field, path=path, raw="7")
        self.assertEqual(route["rows"][0][3:], [cell(ROUTE.replace("3.00", "7")), cell(CARGO)])
        with self.assertRaisesRegex(ValueError, "changed"):
            self.call("json_edit", **self.field, raw="{}")
        raw = self.call("json_edit", table="delivery", key=[cell("a")], column="cargo", raw='["fragile"]')
        self.assertEqual(raw["rows"][0][3:], [route["rows"][0][3], cell('["fragile"]')])
        self.assertEqual(raw["rows"][1], self.page["rows"][1])
        block = io.StringIO(newline="")
        csv.writer(block, delimiter="\t").writerows([["2", '{"via":"town"}', "[1]"], ["3", "null", r"\N"]])
        targets = [dict(key=[row[0]], cells=row) for row in raw["rows"]]
        paste = dict(table="delivery", column="quantity", targets=targets, tsv=block.getvalue())
        changed = self.call("paste", **paste)
        self.assertEqual(changed["rows"][0][2:], [cell(2), cell('{"via":"town"}'), cell("[1]")])
        self.assertEqual(changed["rows"][1][2:], [cell(3), cell("null"), cell(None)])
        with self.assertRaisesRegex(ValueError, "changed"):
            self.call("paste", **paste)
        self.assertEqual(self.call("undo", table="delivery")["rows"], raw["rows"])
        self.assertEqual(self.call("redo", table="delivery")["rows"], changed["rows"])
        self.assertEqual(self.call("json_tree", table="delivery", key=[cell("b")], column="route")["kind"], "null")
        self.assertEqual(self.call("json_tree", table="delivery", key=[cell("b")], column="cargo")["kind"], "SQL NULL")

    def test_tree_structure_operations(self):
        def edit(path, operation, **kw):
            result = self.call("json_edit", table="delivery", key=[cell("a")], column="route",
                               path=path, operation=operation, **kw)
            self.assertEqual(result["rows"][0][4], cell(CARGO))
            return document(result["rows"][0][3]["value"])
        self.assertEqual(edit(["a/b"], "add", raw="42")["a/b"][2], 42)
        self.assertEqual(edit(["a/b", "2"], "up")["a/b"][1], 42)
        self.assertEqual(edit(["a/b", "1"], "down")["a/b"][2], 42)
        self.assertEqual(len(edit(["a/b", "2"], "remove")["a/b"]), 2)
        self.assertEqual(edit(["a/b"], "rename", member="a~b")["a~b"][0], 0)
        self.assertEqual(edit([], "add", member="text", raw='"hi"')["text"], "hi")
        self.assertEqual(tree(str(list(range(100))), [], 48)["children"][0]["name"], "48")
        self.assertFalse(tree(str(list(range(100))), [], 96)["more"])

    def test_page_shows_only_the_wanted_columns(self):
        page = self.call("page", table="delivery", only=["id"])
        self.assertEqual((page["columns"], page["types"], page["rows"]), (["id"], ["TEXT"], [[cell("a")], [cell("b")]]))
        self.assertEqual(page["saved_keys"], self.call("page", table="delivery")["saved_keys"])
        page = self.call("page", table="delivery", only=["cargo"], find=[cell("b")], limit=1)
        self.assertEqual((page["found"], page["offset"], page["rows"]), (1, 1, [[cell(CARGO)]]))
        with self.assertRaisesRegex(ValueError, "Unknown column"):
            self.call("page", table="delivery", only=["missing"])

    def test_refusals_are_byte_preserving(self):
        before = self.draft.read_bytes()
        with self.assertRaisesRegex(ValueError, "Unsafe JSON integer"):
            self.call("json_edit", **self.field, raw="[9007199254740993]")
        with self.assertRaisesRegex(ValueError, "Lossy JSON number"):
            self.call("json_edit", **self.field, raw="[0.10000000000000001]")
        for value in ('{"a":1,"\\u0061":2}', '9007199254740992', '0.10000000000000001', '1e9999',
                      '1e-999', 'NaN', 'Infinity', '"\\ud800"', '[]{}', '[1,]', '['*64 + '0' + ']'*64):
            with self.subTest(value=value), self.assertRaises(ValueError):
                self.call("json_edit", **self.field, raw=value)
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            self.call("json_edit", **self.field, operation="rename", path=["a/b"], member="")
        for column, text in (("quantity", "2\t{}\n3\t[1,]"), ("id", "overwrite"), ("quantity", "7\n9\n10"),
                             ("route", "1\n2\t3"), ("cargo", "[]\t[]"), ("quantity", "1\n9223372036854775808")):
            with self.subTest(text=text), self.assertRaises(ValueError):
                self.call("paste", table="delivery", column=column, targets=self.targets, tsv=text)
        with self.assertRaisesRegex(ValueError, "Duplicate key"):
            self.call("schema_preview", design=dict(DELIVERY, keys=["mission_id"]))
        self.assertEqual(before, self.draft.read_bytes())
        self.assertEqual(read_tree(self.src), self.initial)

    def test_process_reopen_and_rebuild(self):
        self.call("json_edit", **self.field, path=["a/b", "1", "雪"], raw="4.25")
        columns = list(DELIVERY["columns"])
        columns[2] = dict(name="quantity", type="REAL", default=cell(1.5))
        design = dict(DELIVERY, keys=["mission_id", "id"], columns=columns)
        self.apply(design)
        approved = self.call("preview", include_candidate=True)
        rows = approved["candidate"]["tables"]["delivery"]["rows"]
        self.assertEqual(rows[0][2:], [cell(1.0), cell(ROUTE.replace("3.00", "4.25")), cell(CARGO)])

        def fresh(action, **request):
            path = self.root / "request.json"
            path.write_bytes(encoded(request))
            result = subprocess.run([sys.executable, "-B", str(TOOLS / "esql.py"), action, "--source", self.src,
                                     "--work", self.work, "--request", path], capture_output=True, timeout=45)
            self.assertEqual(result.returncode, 0, (result.stdout, result.stderr))
            return parse(result.stdout)

        page = fresh("init", table="delivery")
        self.assertTrue(page["draft"] and page["can_undo"])
        self.assertEqual(page["keys"], design["keys"])
        self.assertEqual(page["metadata"]["foreign_keys"], design["references"])
        self.assertEqual(page["rows"], rows)
        self.assertEqual(fresh("schema_info", table="delivery")["design"], design)
        reopened = fresh("preview", include_candidate=True)
        for field in ("candidate", "candidate_metadata", "sql", "digest", "revision"):
            self.assertEqual(approved[field], reopened[field])
        self.assertEqual(read_tree(self.src), self.initial)
        fresh("sync", expected_revision=approved["revision"], checked_out=approved["files"])
        clean = fresh("preview", include_candidate=True)
        self.assertEqual(clean["files"], [])
        self.assertEqual(clean["candidate"], approved["candidate"])
        for name, value in self.initial.items():
            if name != "profile.json":
                self.assertEqual(read_tree(self.src)[name], value)


class SharedRules(unittest.TestCase):
    """The table that the Unreal window and the HTML editor answer too."""

    @classmethod
    def setUpClass(cls):
        cls.cases = json.loads((Path(__file__).parent / "json_cases.json").read_text("ascii"))

    def said(self, call, *args):
        try:
            return call(*args), None
        except ValueError as exc:
            return None, str(exc)

    def test_documents(self):
        for case in self.cases["documents"]:
            text = case["text"] + case.get("repeat", "") * case.get("times", 0) + case.get("end", "")
            with self.subTest(text=text[:80]):
                self.assertEqual(self.said(document, text)[1], case["error"])

    def test_edits(self):
        for case in self.cases["edits"]:
            with self.subTest(**case):
                result, error = self.said(patch, case["text"], [str(step) for step in case["path"]], case)
                if not error:
                    result, error = result, self.said(document, result)[1]
                self.assertEqual(error, case.get("error"))
                if not error:
                    self.assertEqual(result, case["result"])

    def test_quotes(self):
        for case in self.cases["quotes"]:
            self.assertEqual(quoted(case["words"]), case["quoted"])

    def test_decoder_and_reader_agree(self):
        """decoded() decides, read() explains. A text that only one of them takes would have no message or a wrong one."""
        parts = random.Random(5)
        atoms = """{ } [ ] , : "a" "b" "\\u0061" "\\ud83d\\ude00" "\\ud800" "\\udc00" "\\x" "\\u12g4" "\\u0000" 1 -0 01 1.10 1. .5 1E+2 1e 1e400 1e-400 1e22 1e+22
            9007199254740991 9007199254740992 0.1 0.10000000000000001 5e-324 2.5e-324 1e99999999999999999999 0e99999999999999999999 true false null nul NaN -Infinity - 'a' " \\""".split()
        atoms += [" ", "\n", "\r\n", "\ufeff", '"\ud800"', '"\U0001f600"', '"\t"', "1" + "0" * 400 + ".5"]
        agreed = 0
        for _ in range(20000):
            text = "".join(parts.choice(atoms) for _ in range(parts.randrange(1, 9)))
            fast, slow = self.said(decoded, text)[1], self.said(read, text)[1]
            self.assertEqual(fast is None, slow is None, ascii(text))
            agreed += fast is None
        self.assertGreater(agreed, 500)


del _Fixture

if __name__ == "__main__":
    unittest.main()
