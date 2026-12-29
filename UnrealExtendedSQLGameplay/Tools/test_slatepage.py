"""The Unreal window of the gameplay editor is made from the HTML page. These tests say when it has to be made again."""
import json
import os
from pathlib import Path
import sqlite3
import sys
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.dont_write_bytecode = True

import slatepage
from slatejs import PageError

PLUGIN = HERE.parent
CODE = PLUGIN / "Source/ExtendedSQLGameplayEditor/Private"
PAGE = Path(os.environ.get("ESG_PAGE", PLUGIN.parents[2] / "Documents/UnrealExtendedSQLGameplayEditor.html"))
FIRST = "const HOST = window.esgHost || null;"


@unittest.skipUnless(PAGE.exists(), "The HTML editor is not in this checkout")
class Page(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sys.setrecursionlimit(20000)
        cls.html = PAGE.read_text(encoding="utf-8")
        cls.files = slatepage.make(cls.html, CODE)

    def test_the_window_is_up_to_date(self):
        old = [name for name, text in self.files.items()
               if not (PLUGIN / name).is_file() or (PLUGIN / name).read_text(encoding="utf-8") != text]
        stale = [f.name for f in (CODE / "Page").glob("*.gen.*") if f"Source/ExtendedSQLGameplayEditor/Private/Page/{f.name}" not in self.files]
        self.assertEqual([], old + stale, "Run python -B Tools/slatepage.py with the page")

    def test_what_the_window_lacks_is_refused_with_its_line(self):
        """A page that uses something new must fail here and not when somebody presses the button in Unreal."""
        for script, reason in [("const wrong = parseInt('3');", "no parseInt"),
                               ("const wrong = new Worker('x.js');", "cannot make this"),
                               ("const wrong = [1].reduceRight((a, b) => a);", r"\.reduceRight"),
                               ("const wrong = S.ui.modul;", r"\.modul\b"),
                               ("function wrong() { return arguments.length; }", "no arguments"),
                               ("class Wrong {}", "")]:
            with self.subTest(script=script), self.assertRaisesRegex(PageError, reason) as caught:
                slatepage.make(self.html.replace(FIRST, script + " " + FIRST, 1), CODE)
            self.assertIn("line", str(caught.exception))

    def test_new_database_has_schema_without_content(self):
        db = sqlite3.connect(":memory:")
        try:
            for statement in slatepage.database_schema(self.html):
                db.execute(statement)
            tables = {row[0] for row in db.execute("SELECT name FROM sqlite_master WHERE type='table'")}
            required = {table for path in (PLUGIN / "Features").glob("*.json")
                        for table in json.loads(path.read_text(encoding="utf-8")).get("content_tables", [])}
            self.assertTrue({"item_def", "attribute_def", "quest_def"} <= required)
            self.assertFalse((required | {"editor_desk"}) - tables)
            for table in tables:
                self.assertIsNone(db.execute(f'SELECT 1 FROM "{table}" LIMIT 1').fetchone(), table)
            self.assertEqual([], db.execute("PRAGMA foreign_key_check").fetchall())
        finally:
            db.close()


if __name__ == "__main__":
    unittest.main()
