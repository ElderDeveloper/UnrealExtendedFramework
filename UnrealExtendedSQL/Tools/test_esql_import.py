"""A project folder from an existing SQLite file: what becomes managed, what stays by hand, and that no value changes."""
from contextlib import closing
from pathlib import Path
import sqlite3
import tempfile
import unittest

from esql_import import conditions, project_from_db, text_of
from esql_source import build, cell, decode, parse, read_tree
from esql_work import execute

SQL = """
CREATE TABLE zone (id TEXT PRIMARY KEY, name TEXT NOT NULL UNIQUE, data_json TEXT);
CREATE TABLE item (
  -- comments and odd spacing
  id INTEGER PRIMARY KEY, title VARCHAR(40) NOT NULL DEFAULT 'it''s', zone TEXT REFERENCES zone(id) ON DELETE CASCADE,
  price REAL NOT NULL DEFAULT 1 CHECK(price >= 0 AND price <= 100.5), kind TEXT CHECK (kind IN ('a','b')), live BOOLEAN DEFAULT 0,
  flag INTEGER NOT NULL DEFAULT 0 CHECK (flag IN (0,1)), n INTEGER CHECK (n IS NULL OR n BETWEEN -1 AND 9),
  tags TEXT NOT NULL CHECK (json_valid(tags) AND json_type(tags) = 'array'), code TEXT, CHECK (length(title) > 0 AND instr(title, '.') = 0),
  CHECK (kind = 'a' OR price > 1 AND n > 0));
CREATE INDEX item_code ON item(code);
CREATE INDEX item_two ON item(kind, price);
CREATE TABLE pair (a TEXT NOT NULL, b INTEGER NOT NULL, c TEXT, UNIQUE(b, c), PRIMARY KEY (a, b)) WITHOUT ROWID;
CREATE TABLE stamped (id TEXT PRIMARY KEY, at TEXT DEFAULT CURRENT_TIMESTAMP);
CREATE TABLE folded (id TEXT COLLATE NOCASE PRIMARY KEY, x TEXT);
CREATE TABLE loose (x, y TEXT);
CREATE TABLE mixed (id TEXT PRIMARY KEY, n INTEGER);
CREATE TABLE summed (id INTEGER PRIMARY KEY, twice INTEGER AS (id * 2));
CREATE TABLE lost (id TEXT PRIMARY KEY, zone TEXT REFERENCES zone(id));
CREATE TABLE save_slot (id INTEGER PRIMARY KEY, item INTEGER REFERENCES item(id), note TEXT);
CREATE TABLE "Bad Name" (id TEXT PRIMARY KEY);
CREATE TRIGGER touched AFTER INSERT ON item BEGIN UPDATE zone SET name = name; END;
CREATE VIEW cheap AS SELECT id, title FROM item WHERE price < 5;
CREATE VIEW saved AS SELECT id FROM save_slot;
CREATE VIEW broken AS SELECT gone FROM item;
"""
ROWS = dict(zone=[("dusk", "Dusk", '{"a":1}'), ("ice", "Ice", None)],
            item=[(1, "Lamp", "dusk", 2.0, "a", 1, 0, None, "[1]", "x"), (2, "Rope\nlong", None, 7.25, "b", 0, 1, 3, "[]", None)],
            pair=[("é", 1, "x"), ("a", 2, None)], stamped=[("s", "now")], folded=[("A", "1")], loose=[(1, "a"), (b"\1", None)],
            mixed=[("m", "text"), ("a", 1)], lost=[("l", "nowhere")], save_slot=[(1, 2, "n")])


class Import(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-import-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.db, self.out = self.root / "old.sqlite", self.root / "Database/imported"
        with closing(sqlite3.connect(self.db, isolation_level=None)) as db:
            db.executescript(SQL)
            for table, rows in ROWS.items():
                db.executemany(f"INSERT INTO {table}({','.join(self.columns(db, table))}) VALUES({','.join('?' * len(rows[0]))})", rows)

    @staticmethod
    def columns(db, table):
        return [row[1] for row in db.execute(f"PRAGMA table_info({table})")]

    def run_import(self, **options):
        return project_from_db(self.out, dict(dict(database=str(self.db), profile="imported", preview=False), **options))

    def test_managed_and_handwritten_tables(self):
        original = self.db.read_bytes()
        plan = self.run_import(preview=True, world=["save_*"])
        self.assertFalse(self.out.exists())
        reply = self.run_import(world=["save_*"])
        self.assertEqual((plan["files"], plan["tables"], plan["notes"]), (reply["files"], reply["tables"], reply["notes"]))
        self.assertEqual({t["name"]: t["reason"] for t in reply["tables"] if not t["managed"]}, dict(
            folded="It has a collation", loose="It has no usable primary key", mixed="Row 2 of mixed: Incompatible text value for n (INTEGER)",
            stamped="The default of at is calculated", summed="It has calculated columns"))
        self.assertEqual({t["name"] for t in reply["tables"] if t["managed"]}, {"zone", "item", "pair", "lost", "save_slot"})
        files = read_tree(self.out)
        text = files["schema/item.generated.sql"]
        for line in ('"title" TEXT NOT NULL DEFAULT (\'it\'\'s\'),', '"price" REAL NOT NULL DEFAULT (1.0) CHECK ("price" >= 0.0) CHECK ("price" <= 100.5),',
                     '"kind" TEXT CHECK ("kind" IN (\'a\', \'b\')),', '"live" INTEGER DEFAULT (0) CHECK ("live" IN (0, 1)),',
                     '"flag" INTEGER NOT NULL DEFAULT (0) CHECK ("flag" IN (0, 1)),', '"n" INTEGER CHECK ("n" >= -1) CHECK ("n" <= 9),',
                     '"tags" TEXT NOT NULL CHECK (json_valid("tags")),', 'FOREIGN KEY ("zone") REFERENCES "zone" ("id"),',
                     "CHECK (json_type(tags) = 'array'),", "CHECK (length(title) > 0),", "CHECK (instr(title, '.') = 0),",
                     "CHECK (kind = 'a' OR price > 1 AND n > 0)", 'CREATE INDEX "ix_item__code"'):
            self.assertIn(line, text)
        self.assertIn('"data_json":{"type":"json"}', files["columns/zone.json"])
        self.assertEqual(parse(files["columns/item.json"])["label"], "title")
        self.assertIn("CREATE INDEX item_two", files["views/item_objects.sql"])
        self.assertIn("CREATE TRIGGER touched", files["views/item_objects.sql"])
        self.assertIn('CREATE UNIQUE INDEX "ux_pair__b_c"', files["views/pair_objects.sql"])
        self.assertIn("views/cheap.sql", files)
        notes = "\n".join(reply["notes"])
        for note in ("Bad Name is left out", "lost.zone → zone is left out as a reference. 1 rows point nowhere", "view broken is left out",
                     "view saved is left out. It reads the world table save_slot"):
            self.assertIn(note, notes)
        self.assertEqual(self.db.read_bytes(), original)

    def test_no_value_changes_and_everything_with_a_key_is_editable(self):
        self.run_import(world=["save_*"])
        state = build(read_tree(self.out)).state["tables"]
        for table, rows in ROWS.items():
            held = [tuple(decode(v) for v in row) for row in state[table]["rows"]]
            self.assertEqual(sorted(held, key=repr), sorted(rows, key=repr), table)
        work = self.root / "work"
        call = lambda action, **request: execute(action, self.out, work, request)
        editable = {t["name"] for t in call("overview")["tables"] if t["editable"]}
        self.assertEqual(editable, set(state) - {"loose", "folded"})
        call("row_apply", table="mixed", op="update", key=[cell("m")], values=dict(n=cell(4)))
        call("row_apply", table="item", op="update", key=[cell(2)], values=dict(id=cell(9)))
        call("sync")
        self.assertIn("(1,9,'n')", read_tree(self.out)["seeds/save_slot.rows.sql"])

    def test_every_rows_file_is_in_key_order(self):
        self.run_import()
        mixed = read_tree(self.out)["rows/mixed.rows.sql"]
        self.assertLess(mixed.index("('a',1)"), mixed.index("('m','text')"), "A table that keeps its own SQL has the same order")

    def test_references_into_the_other_database(self):
        with closing(sqlite3.connect(self.db, isolation_level=None)) as db:
            db.executescript("""
CREATE TABLE save_update (id TEXT PRIMARY KEY, item INTEGER NOT NULL REFERENCES item(id) ON UPDATE CASCADE ON DELETE SET NULL, note TEXT);
CREATE TABLE save_hand (id TEXT NOT NULL, mood TEXT COLLATE NOCASE, item INTEGER NOT NULL CONSTRAINT why REFERENCES "item"(id) ON DELETE NO ACTION DEFERRABLE INITIALLY DEFERRED,
  slot INTEGER, zone TEXT, PRIMARY KEY (id), CONSTRAINT z FOREIGN KEY (zone) REFERENCES zone(id) ON UPDATE CASCADE, FOREIGN KEY (slot) REFERENCES save_slot(id));
CREATE TABLE save_child (id TEXT PRIMARY KEY NOT NULL, slot INTEGER REFERENCES save_slot(id) ON DELETE CASCADE);
INSERT INTO save_update VALUES('u', 1, 'x'); INSERT INTO save_child VALUES('c', 1);
INSERT INTO save_hand VALUES('h', NULL, 2, 1, 'ice');
CREATE TABLE save_fold (id TEXT COLLATE NOCASE PRIMARY KEY); INSERT INTO save_fold VALUES('A');""")
        reply = self.run_import(world=["save_*"])
        self.assertEqual({t["name"]: t["reason"] for t in reply["tables"] if t["storage"] == "world"},
                         dict(save_fold="It has a collation", save_child="It has ON DELETE", save_hand="It has a collation", save_slot="", save_update=""))
        self.assertIn("The rows of save_fold are left out. A world table needs a primary key that is compared as binary", reply["notes"])
        files = read_tree(self.out)
        hand = files["schema/save_hand.sql"]
        self.assertNotIn("item\"(id)", hand)
        self.assertNotIn("REFERENCES zone", hand)
        self.assertIn("FOREIGN KEY (slot) REFERENCES save_slot(id)", hand)
        self.assertEqual(parse(files["columns/save_hand.json"])["relationships"],
                         [dict(column="item", target="item", optional=True), dict(column="zone", target="zone", optional=True)])
        self.assertIn("ON DELETE CASCADE", files["schema/save_child.sql"])
        with self.assertRaisesRegex(ValueError, "missing item"):
            build({**files, "seeds/save_hand.rows.sql": files["seeds/save_hand.rows.sql"].replace("'h',NULL,2", "'h',NULL,77")})
        with self.assertRaisesRegex(ValueError, "save_update refers to a missing row of item"):
            build({**files, "seeds/save_update.rows.sql": files["seeds/save_update.rows.sql"].replace("'u',1", "'u',77")})

    def test_the_last_commit_of_a_running_database_counts(self):
        with closing(sqlite3.connect(self.db, isolation_level=None)) as db:
            db.execute("PRAGMA journal_mode=WAL")
            db.execute("PRAGMA wal_autocheckpoint=0")
            db.execute("UPDATE zone SET name='Night' WHERE id='dusk'")
            self.run_import()
        self.assertIn("'Night'", read_tree(self.out)["rows/zone.rows.sql"])

    def test_refusals_and_repeats(self):
        first = self.run_import()
        self.assertFalse(first["existing"])
        self.assertTrue(self.run_import()["existing"], "The same import again changes nothing")
        (self.out / "views/cheap.sql").write_text("CREATE VIEW cheap AS SELECT 1 AS a;\n")
        for reason, options in [("Preserving existing", {}), ("must be named other", dict(profile="other")), ("Cannot find", dict(database=str(self.root / "no.db"))),
                                ("Invalid SQL id", dict(profile="Imported")), ("one catalog table", dict(world=["*"]))]:
            with self.subTest(reason=reason), self.assertRaisesRegex(ValueError, reason):
                self.run_import(**options)
        self.db.write_bytes(b"not a database" * 100)
        with self.assertRaises(sqlite3.Error):
            self.run_import()

    def test_conditions_keep_their_meaning(self):
        read = lambda check: [text_of(part) for part in conditions(f"CREATE TABLE t(a, CHECK ({check}), b)")]
        self.assertEqual(read("a > 1 AND b < 2"), ["a > 1", "b < 2"])
        self.assertEqual(read("a > 1 AND b < 2 OR c = 3"), ["a > 1 AND b < 2 OR c = 3"])
        self.assertEqual(read("a BETWEEN 1 AND 2 AND (b OR c AND d) AND x <> 'AND'"), ["a BETWEEN 1 AND 2", "(b OR c AND d)", "x <> 'AND'"])
        self.assertEqual(read("upper(a) IN ('x', 'y') -- AND\n AND length(trim(a)) > 0"), ["upper(a) IN ('x', 'y')", "length(trim(a)) > 0"])

    def test_a_case_is_one_condition(self):
        """What stands between CASE and END belongs together. END is no keyword where an operand begins, so a column can have that name."""
        read = lambda check: [text_of(part) for part in conditions(f"CREATE TABLE t(a, CHECK ({check}), b)")]
        for whole in ("CASE a WHEN 'x' THEN b > 0 ELSE a IS NOT NULL AND b IS NOT NULL END", "case when a and b then 1 else c or d end OR b = 2",
                      "CASE WHEN end THEN end AND a ELSE - end END", "a COLLATE end = CASE WHEN b THEN CASE WHEN c THEN 1 AND 2 END AND d END"):
            self.assertEqual(read(whole), [whole])
        self.assertEqual(read("CASE WHEN a THEN b OR c ELSE d AND b END AND a >= 0"), ["CASE WHEN a THEN b OR c ELSE d AND b END", "a >= 0"])
        self.assertEqual(read("a BETWEEN CASE WHEN b THEN 1 AND 1 END AND 5 AND (CASE WHEN c THEN d AND a END) AND b"),
                         ["a BETWEEN CASE WHEN b THEN 1 AND 1 END AND 5", "(CASE WHEN c THEN d AND a END)", "b"])
        self.assertEqual(read("end > a AND a >= 0 AND (end < 9 OR b) AND end <> 4"), ["end > a", "a >= 0", "(end < 9 OR b)", "end <> 4"])

    def test_a_table_with_a_case_is_managed(self):
        with closing(sqlite3.connect(self.db, isolation_level=None)) as db:
            db.executescript("""
CREATE TABLE shift (id TEXT PRIMARY KEY NOT NULL, kind TEXT NOT NULL, start INTEGER, end INTEGER, weight INTEGER,
  CHECK (CASE kind WHEN 'duty' THEN start < end ELSE weight IS NOT NULL AND start IS NULL END), CHECK (start >= 0 AND end <= 1440));
INSERT INTO shift VALUES('early', 'duty', 60, 120, NULL), ('free', 'idle', NULL, NULL, 3);""")
        reply = self.run_import()
        self.assertEqual([(t["managed"], t["reason"]) for t in reply["tables"] if t["name"] == "shift"], [(True, "")])
        files = read_tree(self.out)
        for line in ("CHECK (CASE kind WHEN 'duty' THEN start < end ELSE weight IS NOT NULL AND start IS NULL END)", 'CHECK ("start" >= 0)', 'CHECK ("end" <= 1440)'):
            self.assertIn(line, files["schema/shift.generated.sql"])
        rows = files["rows/shift.rows.sql"]
        self.assertEqual([[decode(v) for v in row] for row in build(files).state["tables"]["shift"]["rows"]], [["early", "duty", 60, 120, None], ["free", "idle", None, None, 3]])
        for good, bad in (("60,120", "60,20"), ("NULL,NULL,3", "NULL,NULL,NULL"), ("60,120", "60,1500")):
            with self.subTest(bad=bad), self.assertRaisesRegex(Exception, "CHECK constraint failed"):
                self.assertIn(good, rows)
                build({**files, "rows/shift.rows.sql": rows.replace(good, bad)})


if __name__ == "__main__":
    unittest.main()
