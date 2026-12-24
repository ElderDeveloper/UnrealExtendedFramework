"""Files that are no project: opening beside another program, edits that keep everything else, and a save that can be trusted."""
from contextlib import closing
import hashlib
import json
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

from esql import perform

SCHEMA = """
CREATE TABLE region(id TEXT PRIMARY KEY, title TEXT NOT NULL);
CREATE TABLE mission(id TEXT PRIMARY KEY NOT NULL, region TEXT REFERENCES region(id), reward INTEGER NOT NULL DEFAULT 5, big INTEGER,
 share REAL, notes_json TEXT, picture BLOB, double_reward INTEGER GENERATED ALWAYS AS (reward*2) VIRTUAL, CHECK (reward>=0));
CREATE INDEX mission_region ON mission(region) WHERE region IS NOT NULL;
CREATE TABLE log(text TEXT /* a, comment */, at INTEGER);
CREATE TABLE pair(a INTEGER, b TEXT, v, PRIMARY KEY(a,b)) WITHOUT ROWID;
CREATE TABLE counter(id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT DEFAULT 'it''s, new', flag INTEGER CHECK ("flag" IN (0,1)));
CREATE TABLE audit(line TEXT);
CREATE TRIGGER mission_log AFTER UPDATE ON mission BEGIN INSERT INTO audit VALUES(old.id||' '||old.reward||' '||new.reward); END;
CREATE VIEW rich AS SELECT id,reward FROM mission WHERE reward>10;
INSERT INTO region VALUES('dusk','Dusk Valley'),('ember','Ember Peak');
INSERT INTO mission(id,region,reward,big,share,notes_json,picture) VALUES('array','dusk',110,9223372036854775807,1.0,'{"a":[1,2],"b":null}',x'00ff10'),
 ('beacon','ember',7,-5,0.1,'[ ]',NULL),('cavern',NULL,20,NULL,1e300,'not json',zeroblob(300000));
INSERT INTO log VALUES('one',1),('two',2),('one',1);
INSERT INTO pair VALUES(1,'x',1.5),(1,'y','text'),(2,'x',x'aa');
INSERT INTO counter(id,name,flag) VALUES(7,'seven',1);
DELETE FROM counter;
INSERT INTO counter(name,flag) VALUES('eight',0);
"""


def content(path):
    """Every object and every row, for a comparison by content."""
    with closing(sqlite3.connect(path)) as db:
        names = [r[0] for r in db.execute("SELECT name FROM sqlite_schema WHERE type='table' ORDER BY name")]
        rows = {n: sorted(map(repr, db.execute(f'SELECT * FROM "{n}"'))) for n in names}
        return db.execute("SELECT type,name,tbl_name,sql FROM sqlite_schema ORDER BY type,name").fetchall(), rows


class Session:
    def __init__(self, root, path):
        self.work, self.path, self.version, self.last = root / "Files" / hashlib.md5(str(path).encode()).hexdigest().upper(), path, 0, 0
        self.backups = root / "Backups"
        self.catalog = self.call("db_open")

    def call(self, action, **req):
        return perform(action, self.path, self.work, dict(dict(version=getattr(self, "version", 0)), **req))()

    def edit(self, **req):
        self.last += 1
        result = self.call("db_edit", to=self.last, keep=list(range(self.last)), **req)
        self.version = self.last
        return result

    def table(self, name):
        return next(r for r in self.call("db_catalog")["relations"] if r["name"] == name)

    def page(self, table, **req):
        return self.call("db_page", table=table, **dict(dict(limit=100, offset=0), **req))

    def row(self, table, mode, place=0, **fields):
        identity = self.page(table)["rows"][place]["identity"] if mode != "insert" else None
        given = {k: None if v is None else dict(kind=v[0], text=v[1]) for k, v in fields.items()}
        return self.edit(row=dict(table=table, mode=mode, identity=identity, set=given))

    def save(self, path=None):
        return self.call("db_save", backups=str(self.backups), **(dict(path=str(path)) if path else {}))


class Files(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="esql-file-", ignore_cleanup_errors=True)
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        self.path = self.root / "game data.db"
        with closing(sqlite3.connect(self.path)) as db:
            db.executescript(SCHEMA)

    def open(self):
        return Session(self.root, self.path)

    def refuse(self, words, call, *args, **req):
        with self.assertRaises(Exception) as caught:
            call(*args, **req)
        self.assertIn(words, str(caught.exception))

    # ---- Reading ----

    def test_the_catalog_names_every_object(self):
        s = self.open()
        found = {r["name"]: r for r in s.catalog["relations"]}
        self.assertEqual(sorted(found), ["audit", "counter", "log", "mission", "pair", "region", "rich"])
        mission = found["mission"]
        self.assertEqual([c["type"] for c in mission["columns"]], ["TEXT", "TEXT", "INTEGER", "INTEGER", "REAL", "JSON", "BLOB", "INTEGER"])
        self.assertEqual((mission["columns"][7]["hidden"], mission["count"], mission["rowid"], mission["alias"]), (2, 3, "_rowid_", ""))
        self.assertEqual([t["name"] for t in mission["triggers"]], ["mission_log"])
        self.assertTrue(mission["indexes"][0]["partial"] or mission["indexes"][1]["partial"])
        self.assertEqual((found["counter"]["alias"], found["counter"]["columns"][2]["type"]), ("id", "BOOLEAN"))
        self.assertEqual((found["pair"]["keys"], found["pair"]["rowid"], found["rich"]["count"]), (["a", "b"], "", None))
        self.assertIn(["region", "id"], s.catalog["targets"])

    def test_a_page_shows_values_as_they_are_stored(self):
        s = self.open()
        page = s.page("mission", json=["notes_json"])
        array, beacon, cavern = page["rows"]
        self.assertEqual(array["values"], ["array", "dusk", "110", "9223372036854775807", "1", '{"a":[1,2],"b":null}', "BLOB · 3 bytes", "220"])
        self.assertEqual((array["json"], beacon["json"], cavern["json"]), ({"5": "2 keys"}, {"5": "0 items"}, {}))
        self.assertEqual((cavern["values"][4], cavern["omitted"], beacon["types"][6]), ("1e+300", [6], "null"))
        self.assertEqual(page["structured"]["notes_json"], dict(containers=2, blank=0, broken=1))
        self.assertEqual(s.page("rich")["rows"][0]["identity"], None)
        found = s.page("mission", search="EMBER")
        self.assertEqual((found["count"], found["rows"][0]["values"][0]), (1, "beacon"))
        ordered = s.page("mission", sort="reward", ascending=False, limit=1, focus=beacon["identity"])
        self.assertEqual((ordered["start"], ordered["selected"], ordered["rows"][0]["values"][0]), (2, 0, "beacon"))
        self.assertEqual(s.page("mission", offset=50, limit=2)["start"], 2)
        s.edit(sql="UPDATE log SET text=printf('%.*c',262145,'x') WHERE at=2; UPDATE log SET text='a'||char(0)||'b' WHERE at=1")
        self.assertEqual([(r["values"][0], r["omitted"]) for r in s.page("log")["rows"]], [("Large or binary text", [0])] * 3)

    def test_a_cell_shows_its_whole_value(self):
        s = self.open()
        rows = s.page("mission")["rows"]
        cell = lambda row, column: s.call("db_cell", table="mission", column=column, identity=rows[row]["identity"])
        self.assertEqual((cell(0, "picture")["hex"], cell(0, "picture")["text"]), ("00ff10", None))
        large = cell(2, "picture")
        self.assertEqual((large["size"], len(large["hex"]), large["hex_cut"], large["cut"]), (300000, 131072, True, False))
        self.assertEqual((cell(0, "big")["text"], cell(0, "notes_json")["hex"][:4]), ("9223372036854775807", "7b22"))
        self.assertEqual(s.call("db_cell", table="rich", column="reward", place=1)["text"], "20")
        self.assertEqual(s.call("db_cell", table="rich", column="reward", place=0, sort="reward", ascending=False)["text"], "110")
        self.assertEqual(s.call("db_cell", table="rich", column="reward", place=0, search="CAV")["text"], "20")

    def test_scan_check_and_lookup(self):
        s = self.open()
        result = s.call("db_scan", table="mission", json=["notes_json"])
        self.assertEqual((result["checked"], result["invalid"], result["inferred"]), (3, 1, ["notes_json"]))
        self.assertEqual(result["keys"], ['["notes_json",["a",null],"number"]', '["notes_json",["b"],"null"]'])
        self.assertEqual(s.call("db_check"), dict(checks=["ok"], issues=[]))
        self.assertEqual(s.call("db_lookup", target="REGION", column=None, search="us")["keys"], ["dusk"])

    # ---- Edits ----

    def test_an_edit_writes_only_its_own_cell(self):
        s = self.open()
        before = content(self.path)
        result = s.row("mission", "edit", reward=("INTEGER", " 131 "))
        self.assertEqual(result["focus"], dict(rowid="1"))
        after = content(s.work / "1.db")
        self.assertEqual(before[0], after[0])
        self.assertEqual(after[1]["audit"], ["('array 110 131',)"])
        self.assertEqual([t for t in before[1] if before[1][t] != after[1][t]], ["audit", "mission"])
        self.assertEqual([a for a, b in zip(sorted(before[1]["mission"]), sorted(after[1]["mission"])) if a != b and "array" not in a], [])
        self.assertEqual(content(self.path), before)

    def test_rows_without_a_key_and_with_two(self):
        s = self.open()
        s.row("log", "edit", 2, text=("TEXT", "three"))
        self.assertEqual([r["values"][0] for r in s.page("log")["rows"]], ["one", "two", "three"])
        result = s.row("pair", "edit", 1, b=("TEXT", "z"), v=None)
        self.assertEqual(result["focus"]["cells"][1]["value"], "z")
        self.assertEqual(s.page("pair", focus=result["focus"], limit=1)["rows"][0]["values"], ["1", "z", None])
        s.row("pair", "copy", 2, a=("INTEGER", "3"))
        self.assertEqual(s.page("pair")["rows"][3]["types"], ["integer", "text", "blob"])
        s.row("pair", "delete", 0)
        self.assertEqual(s.page("pair")["count"], 3)
        s.edit(sql="CREATE TABLE loose(id TEXT PRIMARY KEY, v); INSERT INTO loose VALUES(NULL,1),(NULL,2),('x',3)")
        self.assertEqual([r["identity"] for r in s.page("loose")["rows"]], [dict(rowid="1"), dict(rowid="2"), dict(columns=["id"], cells=[dict(type="text", value="x")])])
        s.row("loose", "delete", 1)
        self.assertEqual([r["values"] for r in s.page("loose")["rows"]], [[None, "1"], ["x", "3"]])

    def test_defaults_generated_values_and_automatic_ids(self):
        s = self.open()
        result = s.row("counter", "insert")
        self.assertEqual(s.page("counter", focus=result["focus"])["rows"][1]["values"], ["9", "it's, new", None])
        s.row("mission", "copy", 2, id=("TEXT", "copy"))
        copied = s.page("mission")["rows"][3]
        self.assertEqual((copied["values"][0], copied["values"][6], copied["values"][7]), ("copy", "BLOB · 300000 bytes", "40"))

    def test_a_refused_edit_leaves_nothing_behind(self):
        s = self.open()
        self.refuse("CHECK constraint failed", s.row, "mission", "edit", reward=("INTEGER", "-1"))
        self.refuse("FOREIGN KEY constraint failed", s.row, "mission", "edit", region=("TEXT", "nowhere"))
        self.refuse("reward · Enter a signed 64-bit integer.", s.row, "mission", "edit", reward=("INTEGER", "9223372036854775808"))
        self.refuse("Use Queries for SELECT", s.edit, sql="SELECT 1")
        self.refuse("Remove RETURNING", s.edit, sql="DELETE FROM log RETURNING text")
        self.refuse("Apply CREATE", s.edit, sql="ATTACH 'x.db' AS x")
        self.refuse("Apply CREATE", s.edit, sql="CREATE TEMP TABLE t(a)")
        self.refuse("Temporary objects", s.edit, sql="CREATE TABLE temp.t(a)")
        gone = dict(columns=["id"], cells=[dict(type="text", value="gone")])
        for mode in ("edit", "copy", "delete"):
            self.refuse("Expected exactly one affected row", s.edit, row=dict(table="mission", mode=mode, identity=gone, set=dict(share=None)))
        self.refuse("View rich", s.edit, sql="ALTER TABLE mission RENAME TO task; DROP TABLE task")
        self.assertEqual(sorted(p.name for p in s.work.iterdir()), ["0.db", "session.json"])

    def test_old_faults_of_a_file_do_not_block_other_edits(self):
        with closing(sqlite3.connect(self.path)) as db:
            db.executescript("INSERT INTO mission(id,region) VALUES('lost','gone'); CREATE VIEW broken AS SELECT * FROM missing;")
        s = self.open()
        self.assertEqual((list(s.catalog["broken"]), [r["name"] for r in s.catalog["relations"] if r["name"] == "broken"]), (["broken"], []))
        s.row("log", "edit", text=("TEXT", "changed"))
        self.refuse("Foreign key violation in mission", s.edit, plan=dict(sql="CREATE TABLE t(id TEXT PRIMARY KEY, title TEXT NOT NULL)", rebuild=dict(
            name="region", temp="t", columns=["_rowid_", "id", "title"], dependencies=["DELETE FROM region WHERE id='ember'"])))

    def test_old_versions_go_when_nobody_keeps_them(self):
        s = self.open()
        for text in ("a", "b", "c"):
            s.row("log", "edit", text=("TEXT", text))
        s.call("db_edit", to=9, keep=[2], sql="DELETE FROM log")
        self.assertEqual(sorted(p.name for p in s.work.glob("*.db")), ["2.db", "3.db", "9.db"])
        self.assertEqual(s.call("db_page", version=2, table="log", limit=10)["rows"][0]["values"][0], "b")

    # ---- Schema forms ----

    def apply(self, s, **form):
        plan = s.call("db_plan", **form)
        s.edit(plan=plan)
        return plan

    def test_a_changed_column_keeps_the_rest_of_the_table(self):
        s = self.open()
        before = content(self.path)[1]
        form = s.call("db_plan", form="edit_column", table="counter", place=1, preview=True)
        self.assertEqual((form["known"], form["default"], form["required"]), ("TEXT", "'it''s, new'", False))
        self.refuse("Change at least one setting", s.call, "db_plan", form="edit_column", table="counter", place=1)
        plan = self.apply(s, form="edit_column", table="counter", place=1, default="'other'", required=True)
        self.assertIn("AUTOINCREMENT", plan["sql"])
        counter = s.table("counter")
        self.assertEqual((counter["columns"][1]["default"], counter["columns"][1]["required"], counter["columns"][2]["type"]), ("'other'", True, "BOOLEAN"))
        self.assertEqual(content(s.work / "1.db")[1]["sqlite_sequence"], before["sqlite_sequence"])
        s.edit(sql="DELETE FROM counter")
        self.apply(s, form="edit_column", table="counter", place=1, default="'third'")
        self.assertEqual(s.row("counter", "insert")["focus"], dict(rowid="9"))  # An old ID never comes back, not even in an empty table.
        self.apply(s, form="edit_column", table="mission", place=2, type="REAL")
        mission = s.table("mission")
        self.assertIn("CREATE INDEX mission_region ON mission(region) WHERE region IS NOT NULL", [i["sql"] for i in mission["indexes"]])
        self.assertEqual((mission["columns"][2]["declared"], [t["name"] for t in mission["triggers"]], len(mission["indexes"])), ("REAL", ["mission_log"], 2))
        self.assertEqual(s.page("mission")["rows"][0]["values"], self.open_again().page("mission")["rows"][0]["values"])
        s.row("log", "edit", text=("TEXT", "007"))
        plan = s.call("db_plan", form="edit_column", table="log", place=0, type="INTEGER")
        self.refuse("Changing text would lose a stored value", s.edit, plan=plan)

    def open_again(self):
        return Session(self.root / "again", self.path)

    def field(self, name, kind="TEXT", **more):
        return dict(dict(name=name, type=kind, key=False, required=False, unique=False, default=None), **more)

    def test_a_new_table_and_its_columns(self):
        s = self.open()
        fields = [self.field("id", key=True, required=True), self.field("data", "JSON", default="{}"), self.field("on", "BOOLEAN", default="1"),
                  self.field("region", target=["region", "id"], on_update="CASCADE", on_delete="SET NULL"), self.field("note", default="a\nb")]
        plan = self.apply(s, form="create_table", name="crew", strict=True, without_rowid=True, fields=fields)
        self.assertTrue(plan["sql"].endswith(") WITHOUT ROWID, STRICT;"))
        s.row("crew", "insert", id=("TEXT", "ada"), region=("TEXT", "dusk"))
        self.assertEqual(s.page("crew")["rows"][0]["values"], ["ada", "{}", "1", "dusk", "a\nb"])
        self.refuse("CHECK constraint failed", s.edit, sql="UPDATE crew SET data='{'")
        self.refuse("CHECK constraint failed", s.edit, sql='UPDATE crew SET "on"=2')
        for kind, value, words in (("BLOB", "0", "pairs of hex digits"), ("INTEGER", "1.5", "valid INTEGER"), ("BOOLEAN", "2", "valid BOOLEAN"), ("REAL", "x", "valid REAL"), ("JSON", "{", "f · Line 1")):
            self.refuse(words, s.call, "db_plan", form="add_column", table="crew", fields=[self.field("f", kind, default=value)])
        self.refuse("The name CREW is already used", s.call, "db_plan", form="create_table", name="CREW", strict=False, without_rowid=False, fields=fields)
        self.refuse("needs a default for the 1 existing", s.call, "db_plan", form="add_column", table="crew", fields=[self.field("rank", required=True)])
        self.apply(s, form="add_column", table="crew", fields=[self.field("rank", "REAL", required=True, default="2")])
        self.assertEqual(s.table("crew")["columns"][5]["default"], "2.0")

    def test_indexes_names_and_removal(self):
        s = self.open()
        self.apply(s, form="create_index", table="log", name="log_text", unique=False, columns=[dict(name="at", desc=True), dict(name="text", desc=False)])
        self.assertEqual([(c["name"], c["desc"]) for c in s.table("log")["indexes"][0]["columns"]], [("at", True), ("text", False)])
        self.refuse("indexes or constraints first. Used by log_text", s.call, "db_plan", form="drop_column", table="log", place=0)
        self.apply(s, form="drop_index", table="log", name="log_text")
        self.apply(s, form="drop_column", table="log", place=0)
        self.apply(s, form="rename_column", table="region", place=0, name="key")
        self.assertEqual(s.table("mission")["links"][0]["to"], "key")
        plan = self.apply(s, form="rename_table", table="region", name="place")
        self.assertEqual((plan["table"], s.table("mission")["links"][0]["target"]), ("place", "place"))
        self.refuse("Used by mission.region", s.call, "db_plan", form="drop_table", table="place")
        self.apply(s, form="drop_table", table="log")
        self.assertNotIn("log", [r["name"] for r in s.call("db_catalog")["relations"]])

    # ---- Queries ----

    def ask(self, s, do, **req):
        return s.call("db_query", do=do, ask=req)

    def test_a_query_reads_the_shown_version(self):
        s = self.open()
        s.row("mission", "edit", reward=("INTEGER", "131"))
        result = self.ask(s, "query_preview", sql="SELECT id, reward, picture FROM mission WHERE region=:region", values=dict(region="dusk"))
        self.assertEqual([[c["value"] for c in row] for row in result["rows"]], [["array", "131", "00ff10"]])
        self.assertEqual((result["inputs"][0]["choices"], result["problem"]), (None, ""))
        self.assertEqual(s.call("db_query", version=0, do="query_preview", ask=dict(sql="SELECT max(reward) FROM mission"))["rows"][0][0]["value"], "110")
        plan = self.ask(s, "query_preview", sql="SELECT * FROM mission WHERE region=:region", values=dict(region="dusk"), plan=True)
        self.assertIn("mission_region", plan["rows"][0][2]["value"])
        # The game does not know this function, but a file has no game.
        self.assertEqual(self.ask(s, "query_preview", sql="SELECT date('2026-01-01') AS \"A day\"")["columns"][0]["name"], "A day")
        self.assertEqual([c["type"] for c in self.ask(s, "query_preview", sql="SELECT id, notes_json, count(*) FROM mission")["columns"]], ["TEXT", "JSON?", "INTEGER?"])

    def test_a_query_of_a_file_only_reads(self):
        s = self.open()
        before = (s.work / "0.db").read_bytes()
        for sql in ("DELETE FROM log", "WITH x AS (SELECT 1) DELETE FROM log", "PRAGMA user_version=5", "ATTACH 'x.db' AS x", "SELECT 1; SELECT 2", "SELECT nothing FROM log"):
            with self.subTest(sql), self.assertRaises(ValueError):
                self.ask(s, "query_preview", sql=sql)
        self.assertEqual((s.work / "0.db").read_bytes(), before)

    def test_a_graph_reads_any_name(self):
        with closing(sqlite3.connect(self.path)) as db:
            db.executescript("""CREATE TABLE "Two Words"("a b" TEXT PRIMARY KEY, "Mission" TEXT REFERENCES mission, free, size VARCHAR(5));
                INSERT INTO "Two Words" VALUES('x','beacon',5,'big');""")
        s = self.open()
        info = self.ask(s, "visual_info")["tables"]["Two Words"]
        self.assertEqual((info["fields"]["size"]["type"], info["fields"]["free"]["type"], info["links"]), ("text", "", [dict(table="mission", pairs=[dict(left="Mission", right="id")])]))
        out = lambda n, column, side="left", **more: dict(id=f"out_{n:02d}", side=side, column=column, alias=f"{side} {column}", member=f"M{n}", **more)
        design = dict(id="select_Two Words", table="Two Words", join=dict(table="mission", kind="LEFT", pairs=[dict(left="Mission", right="id")]),
                      columns=[out(1, "a b"), out(2, "reward", "right")], filters=[], order=[dict(id="out_01", direction="DESC")])
        result = self.ask(s, "query_preview", design=design)
        self.assertTrue(result["sql"].startswith('SELECT a."a b" AS "left a b"'), result["sql"])
        self.assertIn('FROM "Two Words" AS a', result["sql"])
        self.assertEqual([[c["value"] for c in row] for row in result["rows"]], [["x", "7"]])
        design["columns"].append(out(3, "free"))
        self.assertIn("Choose a type for left free", self.ask(s, "query_cost", design=design)["problem"])
        design["filters"] = [dict(id="in_01", column="free", op="=", name="free")]  # A column without a type is compared with a text.
        self.assertEqual(self.ask(s, "query_preview", design=design, values=dict(free="5"))["inputs"][0]["type"], "text")

    def test_the_cost_names_an_index_that_helps(self):
        s = self.open()
        design = dict(id="log", table="log", columns=[dict(id="out_01", column="text", alias="text")], order=[],
                      filters=[dict(id="in_01", column="at", op="=", name="at")])
        cost = self.ask(s, "query_cost", design=design)
        self.assertEqual((cost["problems"], cost["fix"]["sql"], cost["fix"]["add"]), (["It reads every row of log."], 'CREATE INDEX "log_by_at" ON "log" ("at");', []))
        self.assertEqual(cost["inputs"][0]["type"], "int64")
        design = dict(id="m", table="mission", columns=[dict(id="out_01", column="id", alias="id")], order=[], filters=[dict(id="in_01", column="region", op="=", name="region")])
        self.assertEqual(self.ask(s, "query_cost", design=design)["inputs"][0]["choices"], [["dusk", "dusk"], ["ember", "ember"]])
        self.refuse("Choose up to 500 rows", self.ask, s, "page", table="region", limit=501)
        self.assertEqual(self.ask(s, "page", table="region", limit=1)["rows"], [[dict(type="text", value="dusk"), dict(type="text", value="Dusk Valley")]])

    # ---- The original ----

    def test_save_replaces_the_file_and_keeps_a_backup(self):
        s = self.open()
        before = self.path.read_bytes()
        s.row("mission", "edit", reward=("INTEGER", "131"))
        self.assertEqual(self.path.read_bytes(), before)
        result = s.save()
        self.assertEqual(content(self.path), content(s.work / "1.db"))
        self.assertEqual(Path(result["backup"]).read_bytes(), before)
        s.row("log", "delete")
        s.save()
        self.assertEqual(content(self.path), content(s.work / "2.db"))
        self.assertEqual(sorted(p.name for p in self.root.iterdir()), ["Backups", "Files", "game data.db"])
        with mock.patch("esql_file.BACKUPS", 2):
            for text in ("a", "b"):
                s.row("log", "edit", text=("TEXT", text))
                last = s.save()["backup"]
        self.assertEqual(len(list(s.backups.iterdir())), 2)
        self.assertEqual(content(last), content(s.work / "3.db"))

    def test_a_change_during_the_save_is_not_lost(self):
        """Another program writes after the first look and before the exchange, or opens the file in the last moment."""
        s = self.open()
        s.row("log", "delete")

        def meanwhile(path, folder):
            with closing(sqlite3.connect(path)) as other:
                other.execute("INSERT INTO log VALUES('other',9)")
                other.commit()
            return folder / "none"

        with mock.patch("esql_file.replace", side_effect=PermissionError):
            self.refuse("Another program has game data.db open", s.save)
        self.assertEqual(self.path.read_bytes(), (s.work / "0.db").read_bytes())
        with mock.patch("esql_file.keep_backup", side_effect=meanwhile):
            self.refuse("Another program changed game data.db", s.save)
        self.assertIn("('other', 9)", content(self.path)[1]["log"])
        self.assertEqual(sorted(p.name for p in self.root.iterdir()), ["Backups", "Files", "game data.db"])

    def test_save_refuses_a_file_that_changed_or_is_open(self):
        s = self.open()
        s.row("log", "delete")
        with closing(sqlite3.connect(self.path)) as other:
            other.execute("SELECT * FROM log").fetchone()
            self.refuse("Another program has game data.db open", s.save)
            other.execute("INSERT INTO log VALUES('other',9)")
            other.commit()
        now = self.path.read_bytes()
        self.refuse("Another program changed game data.db", s.save)
        self.assertEqual(self.path.read_bytes(), now)
        self.assertEqual(sorted(p.name for p in self.root.iterdir()), ["Files", "game data.db"])
        copy = self.root / "copy.db"
        self.assertEqual(s.save(copy)["backup"], "")
        self.assertEqual(content(copy), content(s.work / "1.db"))

    def test_a_read_only_or_missing_file_is_refused(self):
        s = self.open()
        s.row("log", "delete")
        self.path.chmod(0o444)
        self.refuse("read-only", s.save)
        self.path.chmod(0o666)
        self.path.unlink()
        self.refuse("moved or deleted", s.save)

    def test_a_write_ahead_log_belongs_to_the_file(self):
        script = ("import sqlite3,sys,os\ndb=sqlite3.connect(sys.argv[1])\ndb.execute('PRAGMA journal_mode=WAL')\ndb.execute('PRAGMA wal_autocheckpoint=0')\n"
                  "db.execute(\"INSERT INTO log VALUES('in the log',4)\")\ndb.commit()\nos._exit(0)")
        subprocess.run([sys.executable, "-c", script, str(self.path)], check=True)
        parts = {p.name: p.read_bytes() for p in self.root.glob("game*") if not p.name.endswith("-shm")}
        self.assertTrue(parts["game data.db-wal"])
        s = self.open()
        self.assertTrue(s.catalog["merged"])
        self.assertEqual(s.page("log")["count"], 4)
        self.assertEqual({p.name: p.read_bytes() for p in self.root.glob("game*") if not p.name.endswith("-shm")}, parts)
        self.assertEqual(s.call("db_original", path=str(self.root / "raw.db"))["path"], str(self.root / "raw.db"))
        self.assertEqual((self.root / "raw.db").read_bytes(), parts["game data.db"])
        s.row("log", "delete")
        result = s.save()
        self.assertFalse(Path(str(self.path) + "-wal").exists())
        self.assertEqual(self.path.read_bytes()[18:20], b"\2\2")
        self.assertEqual(content(self.path)[1]["log"], content(s.work / "1.db")[1]["log"])
        self.assertEqual(content(result["backup"])[1]["log"], ["('in the log', 4)", "('one', 1)", "('one', 1)", "('two', 2)"])

    def test_an_unfinished_write_is_rolled_back_in_the_copy_only(self):
        script = ("import sqlite3,sys,os\ndb=sqlite3.connect(sys.argv[1],isolation_level=None)\ndb.execute('PRAGMA cache_size=1')\ndb.execute('BEGIN')\n"
                  "db.execute(\"UPDATE mission SET picture=zeroblob(400000)\")\nos._exit(0)")
        subprocess.run([sys.executable, "-c", script, str(self.path)], check=True)
        journal = Path(str(self.path) + "-journal")
        self.assertTrue(journal.exists() and journal.stat().st_size)
        before = self.path.read_bytes(), journal.read_bytes()
        s = self.open()
        self.assertEqual(s.page("mission")["rows"][0]["values"][6], "BLOB · 3 bytes")
        self.assertEqual((self.path.read_bytes(), journal.read_bytes()), before)
        s.row("log", "delete")
        s.save()
        self.assertFalse(journal.exists())
        self.assertEqual(content(self.path), content(s.work / "1.db"))

    def test_only_databases_open(self):
        for data, words in ((b"", "Empty or incomplete"), (b"x" * 200, "header is not SQLite 3"), (b"SQLite format 3\0" + b"\1" * 5000, "cannot be read")):
            self.path.write_bytes(data)
            self.refuse(words, Session, self.root / str(len(data)), self.path)

    def test_close_forgets_the_session_and_what_a_crash_left(self):
        s, crashed = self.open(), self.root / "Files" / ("A" * 32)
        crashed.mkdir()
        (crashed / "session.json").write_text("{}")
        kept = self.root / "Files" / ("B" * 32)
        kept.mkdir()
        for name in ("0.db", "session.json"):
            (kept / name).write_text("{}")
        with (kept / "lock").open("w"):
            s.call("db_close")
            self.assertEqual([p.name for p in (self.root / "Files").iterdir()], ["B" * 32])
            self.assertEqual(sorted(p.name for p in kept.iterdir()), ["0.db", "lock", "session.json"])


if __name__ == "__main__":
    unittest.main()
