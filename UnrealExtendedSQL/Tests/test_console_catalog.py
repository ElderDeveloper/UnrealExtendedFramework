"""Check the UFS catalog against the fixture used by portable automation."""
import base64
from contextlib import closing
from pathlib import Path
import re
import sqlite3
import unittest
import zlib


HERE = Path(__file__).resolve().parent
CATALOG = HERE / "Fixtures" / "goods.db"
AUTOMATION = HERE.parent / "Source/ExtendedSQL/Private/Tests/ESQLPortableTests.cpp"


class ConsoleCatalog(unittest.TestCase):
    def test_matches_portable_fixture(self):
        source = AUTOMATION.read_text(encoding="utf-8")
        encoded = source.split("const FString Encoded =", 1)[1].split(";", 1)[0]
        chunks = re.findall(r'TEXT\("([A-Za-z0-9+/=]+)"\)', encoded)
        self.assertEqual(CATALOG.read_bytes(), zlib.decompress(base64.b64decode("".join(chunks), validate=True)))

    def test_standalone_goods(self):
        self.assertEqual(CATALOG.read_bytes()[18:20], b"\x01\x01")
        with closing(sqlite3.connect(CATALOG.as_uri() + "?mode=ro&immutable=1", uri=True)) as db:
            self.assertEqual(db.execute("PRAGMA quick_check").fetchall(), [("ok",)])
            self.assertEqual(db.execute("SELECT id, price FROM goods").fetchall(), [(1, 37)])


if __name__ == "__main__":
    unittest.main()
