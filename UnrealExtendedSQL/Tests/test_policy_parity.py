"""The HTML editor and the game decide the same about every rule, row and viewer."""
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
PAGE = HERE.parents[3] / "Documents/UnrealExtendedSQLEditor.html"
CASES = HERE.parent / "Tools/test_policy_cases.json"

# One line of the page's rules and what a careless edit would make of it. The cases must notice every one.
WRONG = (
    ("if(limit&&!grants.has(limit))return;", ""),
    ("if(!grants.has(kind))continue", ""),
    ("if(!grants.has(r.gates[k]))continue;", ""),
    ("if(owner&&owner===viewer.player)", "if(owner&&fold(owner)===fold(viewer.player))"),
    ("if(owner&&owner===viewer.player)", "if(owner===viewer.player)"),
    ("if(mine&&mine===", "if(mine==="),
    ("||!visible[r.parent].has(row[r.by].type+row[r.by].value))continue", ")continue"),
    ("if(r.flag&&(", "if(false&&("),
    ("return items.length?{type:'array',items}:undefined", "return {type:'array',items}"),
    ("return found.length?{type:'object',", "return {type:'object',"),
    (" found.sort((a,b)=>a[0]<b[0]?-1:1);", ""),
    ("||seen.has(same)", ""),
    ("return limit?v:undefined", "return v"),
    ("(!json[k]||hasVisibleField(json[k]))", "true"),
    ("node.any||node.named.get(n)", "node.named.get(n)"),
    ("if(up&&(up.info.keys.length!==1||", "if(up&&("),
    ("if(!info.lookups.has(id))", "if(false)"),
)


def run(page):
    return subprocess.run(["node", str(HERE / "EditorParity/policy.mjs"), str(page), str(CASES)], capture_output=True, text=True, encoding="utf-8")


class PolicyParity(unittest.TestCase):
    def test_the_page_answers_like_the_runtime(self):
        result = run(PAGE)
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        cases, refused, rows = map(int, re.search(r"(\d+) cases, (\d+) refused, (\d+) rows, 0 differences", result.stdout).groups())
        self.assertGreater(cases, 100)
        self.assertGreater(refused, 15)
        self.assertGreater(rows, 300)

    def test_a_wrong_page_is_found(self):
        text = PAGE.read_text(encoding="utf-8")
        for right, wrong in WRONG:
            self.assertEqual(1, text.count(right), right)
            with tempfile.TemporaryDirectory() as folder:
                page = Path(folder) / "page.html"
                page.write_text(text.replace(right, wrong), encoding="utf-8")
                self.assertEqual(1, run(page).returncode, right)


if __name__ == "__main__":
    unittest.main()
