"""Files on disk, the working database and the draft change at the same time. The draft moves on top of the others, and
where both sides changed the same place the user decides. Every decision can be undone, and nothing is lost silently."""
import json
import os
from pathlib import Path
import random
import shutil
import sqlite3
import unittest
from zipfile import ZipFile

from esql_merge import merged_values
from esql_publish import DRAFT, RECORD, read
from esql_source import build, cell, parse, read_tree
from esql_testing import POLICY, Project, column, must
from esql_work import execute


class Merge(Project):
    def setUp(self):
        super().setUp()
        self.mine = self.src, self.work
        self.other = self.root / "other"

    def elsewhere(self, *edits):
        """Somebody else makes these edits in a copy of the published project, publishes them, and the files arrive here."""
        mine = self.mine
        shutil.rmtree(self.other, ignore_errors=True)
        shutil.copytree(self.src, self.other / "src")
        self.src, self.work = self.other / "src", self.other / "work"
        try:
            self.call("init")
            for edit in edits:
                edit()
            self.publish()
        finally:
            theirs, (self.src, self.work) = self.src, mine
        shutil.rmtree(self.src)
        shutil.copytree(theirs, self.src)

    def merge(self):
        before = read_tree(self.src)
        reply = self.call("merge")
        self.assertEqual(read_tree(self.src), before, "A merge writes no source file")
        view = self.call("overview")
        self.assertEqual((view["incoming"], view["behind"], view["problem"], view["conflicts"]), ([], False, "", reply["conflicts"]))
        return reply

    def conflicts(self):
        return self.call("changes")["conflicts"]

    def add(self, table, *columns):
        design = self.design(table)
        design["columns"] += columns
        return self.change(design, source=table)

    def test_two_cells_conflict_and_everything_else_merges(self):
        self.apply("update", "mission", "beacon", reward=150, title="Mine")
        self.apply("update", "mission", "relay", reward=81)
        self.elsewhere(lambda: self.apply("update", "mission", "beacon", reward=175, title="Theirs", weight=2.5),
                       lambda: self.apply("update", "mission", "survey", reward=205), lambda: self.apply("update", "region", "dusk", name="Dawn"))
        self.assertEqual(self.merge()["conflicts"], 2)
        found = self.conflicts()
        self.assertEqual([(c["kind"], c["table"], c["label"], c["column"], c["before"], c["mine"], c["theirs"]) for c in found],
                         [("cell", "mission", "beacon", "title", cell("Light the beacon"), cell("Mine"), cell("Theirs")),
                          ("cell", "mission", "beacon", "reward", cell(120), cell(150), cell(175))])
        self.assertEqual([self.row("mission", k)["reward"] for k in ("beacon", "relay", "survey")], ["150", "81", "205"], "The draft keeps its own values")
        self.assertEqual((self.row("mission", "beacon")["weight"], self.row("region", "dusk")["name"]), ("2.5", "Dawn"))
        for action, request in (("row_apply", dict(table="region", op="delete", key=[cell("frost")])), ("sync", {}), ("table_drop", dict(table="log"))):
            self.refuse("Resolve the conflicts in Changes first", action, **request)
        self.refuse("no longer exists", "resolve", side="source", ids=["unknown"])
        self.refuse("Choose local or source", "resolve", side="both")
        self.call("resolve", side="source", ids=[found[1]["id"]])
        self.assertEqual((self.row("mission", "beacon")["reward"], self.row("mission", "beacon")["title"], len(self.conflicts())), ("175", "Mine", 1))
        self.call("undo")
        self.assertEqual((self.row("mission", "beacon")["reward"], self.conflicts()), ("150", found), "Undo brings the question back")
        self.call("redo")
        self.call("resolve", side="local")
        changes = self.call("changes")
        self.assertEqual(([(r["label"], r["columns"]) for r in changes["rows"]], changes["conflicts"]), ([("beacon", ["title"]), ("relay", ["reward"])], []))
        files = self.publish()
        self.assertEqual([self.row("mission", k)["reward"] for k in ("beacon", "relay", "survey")], ["175", "81", "205"])
        self.assertIn("'Mine','dusk',175,", files["rows/mission.rows.sql"])

    def test_without_a_draft_the_files_are_simply_loaded(self):
        self.assertEqual(self.call("merge"), dict(incoming=[], conflicts=0, notes=[]))
        self.elsewhere(lambda: self.apply("update", "crew", "orion", wins=9), lambda: self.add("crew", must("rank", "INTEGER", default=cell(1))))
        self.assertTrue(self.call("overview")["behind"])
        self.assertEqual(self.merge()["incoming"], ["schema/crew.generated.sql", "seeds/crew.rows.sql"])
        self.assertEqual((self.row("crew", "orion"), read(self.work / DRAFT)), (dict(id="orion", wins="9", rank="1"), None))

    def test_a_new_table_on_disk_does_not_stop_the_editor(self):
        self.apply("update", "mission", "relay", reward=81)
        self.elsewhere(lambda: self.change(dict(table="bonus", columns=[column("id")], keys=["id"])))
        self.assertNotIn("bonus", [t["name"] for t in self.call("overview")["tables"]])
        self.merge()
        view = self.call("overview")
        self.assertIn("bonus", [t["name"] for t in view["tables"]])
        self.assertEqual((view["changes"]["total"], self.row("mission", "relay")["reward"]), (1, "81"))

    def test_table_changes_of_both_sides_meet(self):
        self.call("table_rename", table="log", to="journal")
        self.change(dict(table="mine", columns=[column("id")], keys=["id"]), storage="world")
        self.apply("insert", "mine", id="x")
        self.elsewhere(lambda: self.apply("insert", "log", event=3, text="From outside"),
                       lambda: self.change(dict(table="theirs", columns=[column("id")], keys=["id"])))
        self.refuse("Merge the changes first", "page")
        self.assertEqual(self.merge()["conflicts"], 0)
        self.assertEqual([row[1] for row in self.table("journal")], ["Started", "Ended", "From outside"])
        self.publish()
        profile = parse(read_tree(self.src)["profile.json"])
        self.assertEqual((profile["databases"]["catalog"]["tables"][-1], profile["databases"]["world"]["tables"][-2:], profile["tracked"]),
                         ("theirs", ["journal", "mine"], ["world.journal"]))
        self.assertEqual(self.table("mine"), [["x"]])

    def test_my_columns_and_their_rows(self):
        self.add("mission", must("tier", "INTEGER", default=cell(3)))
        self.apply("update", "mission", "beacon", tier=9)
        self.elsewhere(lambda: self.apply("update", "mission", "beacon", reward=175), lambda: self.apply("insert", "mission", id="new", title="New", region="dusk"))
        self.assertEqual(self.merge()["conflicts"], 0)
        self.assertEqual([(self.row("mission", k)["tier"], self.row("mission", k)["reward"]) for k in ("beacon", "new")], [("9", "175"), ("3", "0")])
        self.assertEqual([(r["label"], r["columns"]) for r in self.call("changes")["rows"]], [("beacon", ["tier"])])
        self.publish()

    def test_their_columns_and_my_rows(self):
        def redesign():
            design = self.design("mission")
            design["columns"] = [c for c in design["columns"] if c["name"] != "weight"] + [must("tier", "INTEGER", default=cell(1))]
            self.change(design, source="mission", drops=["weight"])
            self.apply("update", "mission", "relay", tier=4)
        self.apply("update", "mission", "relay", reward=81, weight=7.5)
        self.apply("insert", "mission", id="new", title="New", region="dusk")
        self.elsewhere(redesign)
        reply = self.merge()
        self.assertEqual((reply["conflicts"], reply["notes"]), (0, ["mission.weight no longer exists on disk. 1 of your values in it are gone."]))
        self.assertEqual([(self.row("mission", k)["tier"], self.row("mission", k)["reward"]) for k in ("relay", "new")], [("4", "81"), ("1", "0")])
        self.publish()

    def test_two_designs_of_one_table(self):
        self.add("crew", must("rank", "INTEGER", default=cell(1)))
        self.elsewhere(lambda: self.add("crew", column("motto")), lambda: self.apply("update", "crew", "orion", motto="Up", wins=8))
        self.merge()
        entry, = self.conflicts()
        self.assertEqual((entry["kind"], entry["table"], '"rank"' in entry["mine"], '"motto"' in entry["theirs"], '"motto"' in entry["before"]),
                         ("table", "crew", True, True, False))
        self.assertEqual(self.row("crew", "orion"), dict(id="orion", wins="8", rank="1"))
        self.call("resolve", side="source")
        self.assertEqual((self.row("crew", "orion"), self.call("overview")["changes"]["total"]), (dict(id="orion", wins="8", motto="Up"), 0))
        self.call("undo")
        self.call("resolve", side="local")
        self.publish()
        self.assertEqual(self.row("crew", "orion"), dict(id="orion", wins="8", rank="1"))

    def test_dropped_tables(self):
        self.apply("update", "log", 1, text="Mine")
        self.elsewhere(lambda: self.call("table_drop", table="log"))
        self.assertEqual(self.merge()["notes"], ["log was deleted on disk. Your changes to its rows are gone."])
        self.assertEqual(self.call("overview")["changes"]["total"], 0)

        self.call("table_drop", table="progress")
        self.elsewhere(lambda: self.apply("update", "progress", ("ada", "relay"), stars=1))
        self.merge()
        self.assertEqual([(c["kind"], c["table"], c["mine"]) for c in self.conflicts()], [("table", "progress", None)])
        self.call("resolve", side="source")
        self.assertEqual((self.row("progress", "ada", "relay")["stars"], self.call("overview")["changes"]["total"]), ("1", 0))
        self.call("undo")
        self.call("resolve", side="local")
        self.assertNotIn("schema/progress.generated.sql", self.publish())

    def test_a_table_that_both_made(self):
        spec = dict(table="extra", columns=[column("id"), column("mine")], keys=["id"])
        self.change(spec)
        self.apply("insert", "extra", id="a", mine="1")
        self.elsewhere(lambda: self.change(dict(spec, columns=[column("id"), column("theirs")])), lambda: self.apply("insert", "extra", id="b"))
        self.merge()
        self.assertEqual([(c["kind"], c["table"]) for c in self.conflicts()], [("table", "extra")])
        self.call("resolve", side="source")
        self.assertEqual((self.table("extra"), self.call("overview")["changes"]["total"]), ([["b", ""]], 0))
        self.call("undo")
        self.call("resolve", side="local")
        self.publish()
        self.assertEqual(self.table("extra"), [["a", "1"]])

    def test_the_same_table_on_both_sides_is_no_question(self):
        self.call("table_rename", table="log", to="journal")
        self.apply("update", "journal", 1, text="Mine")
        self.elsewhere(lambda: self.call("table_rename", table="log", to="journal"), lambda: self.apply("update", "journal", 2, text="Theirs"))
        self.assertEqual(self.merge()["conflicts"], 0)
        self.assertEqual(([row[1] for row in self.table("journal")], self.call("overview")["changes"]), (["Mine", "Theirs"], dict(rows=1, schema=0, files=0, total=1)))
        self.publish()
        spec = dict(table="extra", columns=[column("id"), column("a")], keys=["id"])
        self.change(spec)
        self.apply("insert", "extra", id="x", a="mine")
        self.elsewhere(lambda: self.change(spec), lambda: self.apply("insert", "extra", id="x", a="theirs"), lambda: self.apply("insert", "extra", id="y"))
        self.merge()
        self.assertEqual([(c["kind"], c["label"]) for c in self.conflicts()], [("row", "x")])
        self.call("resolve", side="source")
        self.assertEqual((self.table("extra"), self.call("overview")["changes"]["total"]), ([["x", "theirs"], ["y", ""]], 0))

    def test_a_deleted_row_against_a_changed_one(self):
        for mine, theirs in (("delete", "update"), ("update", "delete")):
            with self.subTest(mine=mine):
                act = dict(delete=lambda: self.apply("delete", "log", 2), update=lambda: self.apply("update", "log", 2, text="Changed"))
                act[mine]()
                self.elsewhere(act[theirs])
                self.merge()
                entry, = self.conflicts()
                self.assertEqual((entry["kind"], entry["columns"], entry["mine"] is None, entry["theirs"] is None),
                                 ("row", ["event", "text", "pilot_id"], mine == "delete", theirs == "delete"))
                self.call("resolve", side="source")
                self.assertEqual(self.row("log", 2) is None, theirs == "delete")
                self.call("undo")
                self.call("resolve", side="local")
                self.assertEqual(self.row("log", 2) is None, mine == "delete")
                self.call("discard")
                self.apply(*(("insert", "log") if self.row("log", 2) is None else ("update", "log", 2)), text="Ended", **({} if self.row("log", 2) else dict(event=2)))
                self.publish()

    def test_a_query_and_its_contract_are_one_decision(self):
        sql, contract = "queries/rewards.sql", "queries/rewards.contract.json"
        texts = self.call("file_read", paths=[sql, contract])["files"]

        def rename(alias):
            self.call("file_save", files=[dict(path=sql, text=texts[sql].replace("SELECT id, reward", f"SELECT id, reward AS {alias}")),
                                          dict(path=contract, text=texts[contract].replace('"alias": "reward"', f'"alias": "{alias}"'))])
        rename("mine")
        self.elsewhere(lambda: rename("theirs"))
        self.merge()
        entry, = self.conflicts()
        self.assertEqual((entry["kind"], entry["column"], sorted(entry["theirs"])), ("file", sql, [contract, sql]))
        self.call("resolve", side="source")
        self.assertEqual(self.call("overview")["changes"]["total"], 0)
        self.call("undo")
        self.call("resolve", side="local")
        self.assertIn("AS mine", self.publish()[sql])

    def test_number_keys_come_in_their_own_order(self):
        for n in (10, 9, 100):
            self.apply("insert", "log", event=n, text="x")
        self.assertEqual([r["label"] for r in self.call("changes")["rows"]], ["9", "10", "100"])

    def test_column_notes_merge_member_by_member(self):
        self.assertEqual(merged_values(dict(a=1, b=dict(c=1, d=1)), dict(a=2, b=dict(c=1)), dict(a=1, b=dict(c=5, d=1), e=3)), dict(a=2, b=dict(c=5), e=3))
        self.assertIsNone(merged_values(dict(a=1), dict(a=2), dict(a=3)))
        self.assertIsNone(merged_values(dict(a=dict(b=1)), dict(), dict(a=dict(b=2))))

    def test_edits_of_another_program(self):
        self.call("table_rename", table="log", to="journal")
        self.apply("update", "mission", "relay", reward=81)
        self.external("UPDATE mission SET reward=99, title='Outside' WHERE id='relay'", "UPDATE log SET text='Outside' WHERE event=1")
        self.assertTrue(self.call("overview")["behind"])
        self.assertEqual(self.merge()["conflicts"], 1)
        self.assertEqual((self.row("mission", "relay")["title"], self.row("journal", 1)["text"]), ("Outside", "Outside"))
        self.assertEqual([(c["column"], c["before"], c["mine"], c["theirs"]) for c in self.conflicts()], [("reward", cell(80), cell(81), cell(99))])
        self.call("resolve", side="source")
        self.publish()
        self.assertEqual((self.row("mission", "relay")["reward"], self.row("journal", 1)["text"]), ("99", "Outside"))

        self.apply("update", "mission", "relay", reward=1)
        self.external("UPDATE mission SET reward=2 WHERE id='relay'")
        self.assertEqual(self.merge()["conflicts"], 1)
        self.call("resolve", side="local")
        self.publish()
        self.assertEqual(self.row("mission", "relay")["reward"], "1")

    def test_files_that_do_not_fit(self):
        self.apply("insert", "mission", id="new", title="New", region="frost")
        path = self.src / "rows/region.rows.sql"
        good = path.read_bytes()
        path.write_bytes(good.replace(b"INSERT", b"INSRT"))
        draft = read(self.work / DRAFT)
        self.assertIn("rows/region.rows.sql", self.call("overview")["problem"])
        self.refuse("rows/region.rows.sql", "merge")
        path.write_bytes(good)
        self.elsewhere(lambda: self.apply("delete", "mission", "survey"), lambda: self.apply("delete", "region", "frost"))
        self.refuse("mission refers to a missing row of region: region = frost", "merge")
        self.assertEqual(read(self.work / DRAFT), draft)

    def test_a_merge_that_stops_halfway(self):
        self.apply("update", "mission", "beacon", reward=150)
        self.elsewhere(lambda: self.apply("update", "mission", "beacon", reward=175))
        published = read_tree(self.src)

        class Stop(BaseException):
            pass

        def stop(index):
            if index == 1:
                raise Stop
        with self.assertRaises(Stop):
            execute("merge", self.src, self.work, {}, stop)
        self.assertTrue((self.work / RECORD).exists())
        self.assertEqual(self.call("overview"), dict(pending=True, files=[]))
        self.call("recover")
        self.assertEqual((len(self.conflicts()), read_tree(self.src)), (1, published))

    def test_the_example_changes_nothing(self):
        entry = self.call("conflict_example")
        self.assertEqual((entry["table"], entry["column"], entry["before"], entry["mine"], entry["theirs"], entry["example"]),
                         ("mission", "reward", cell(120), cell(130), cell(145), True))
        self.assertEqual((self.call("overview")["changes"]["total"], read(self.work / DRAFT)), (0, None))
        self.apply("update", "progress", ("ada", "beacon"), stars=3)
        entry = self.call("conflict_example")
        self.assertEqual((entry["table"], entry["label"], entry["mine"], entry["theirs"]), ("progress", "ada / beacon", cell(3), cell(1)))

    def test_what_a_release_needs(self):
        self.apply("insert", "crew", id="nova", wins=1)
        info = self.call("release_info")
        self.assertIn('CREATE TABLE "crew"', info["schema"])
        self.assertNotIn('CREATE TABLE "mission"', info["schema"])
        self.assertIn("'nova'", info["seed"])
        self.assertEqual(info["profile"], "adventure")
        path = self.root / "whole.zip"
        self.call("export_file", what="project_zip", path=str(path))
        with ZipFile(path) as archive:
            files = {n.partition("/")[2]: archive.read(n).decode() for n in archive.namelist()}
        self.assertEqual(files, self.publish())
        self.refuse("Nothing is built yet", "export_file", what="built_db", path=str(self.root / "b.db"), content=str(self.root / "Content"))

    def test_random_drafts_on_random_files(self):
        """Whatever both sides do, the merge ends in a project that compiles, and the review names exactly the files that change."""
        seed, scale = int(os.environ.get("ESQL_SEED", 20261224)), float(os.environ.get("ESQL_SCALE", 1))
        kinds = set()
        for number in range(int(8 * scale)):
            r = random.Random(seed + number)
            with self.subTest(seed=seed + number):
                self.work = self.mine[1].with_name(f"work{number}")
                self.mine = self.src, self.work
                self.call("init")
                marks = iter(range(1000))

                def edit(what=""):
                    """One random edit. A refusal, for example of a table that is still used, is no fault here."""
                    n, tables = next(marks), [t["name"] for t in self.call("overview")["tables"]]
                    table = r.choice(tables)
                    try:
                        what = what or r.choice(["cell"] * 6 + ["insert", "delete", "rename", "add", "drop", "create", "query"])
                        if what == "cell":
                            rows = [t for t in ("mission", "crew") if t in tables]
                            if rows:
                                table = r.choice(rows)
                                field = dict(mission="reward", crew="wins")[table]
                                self.apply("update", table, r.choice(self.table(table))[0], **{field: r.randrange(50)})
                        elif what == "insert" and "crew" in tables:
                            self.apply("insert", "crew", id=f"c{r.randrange(6)}", wins=n)
                        elif what == "delete" and "crew" in tables:
                            self.apply("delete", "crew", r.choice(self.table("crew"))[0])
                        elif what == "rename":
                            self.call("table_rename", table=table, to=f"t{r.randrange(900)}")
                        elif what == "add":
                            self.add(table, must(f"extra{r.randrange(4)}", "INTEGER", default=cell(n)))
                        elif what == "drop":
                            self.call("table_drop", table=table)
                        elif what == "create":
                            self.change(dict(table=f"made{r.randrange(3)}", columns=[column("id"), column(f"n{n}")], keys=["id"]), storage=r.choice(["catalog", "world"]))
                        elif what == "query":
                            self.call("file_save", path="policies/pilot.policy.json", text=json.dumps(dict(POLICY, version=n + 2)))
                    except (ValueError, KeyError, IndexError, sqlite3.Error):
                        return
                    kinds.add(what)
                same = number % 2 and "crew" in [t["name"] for t in self.call("overview")["tables"]] and self.table("crew")
                if same:  # Both sides change this cell for sure.
                    self.apply("update", "crew", same[0][0], wins=100)
                for _ in range(r.randrange(1, 6)):
                    edit()
                clash = [lambda: self.apply("update", "crew", same[0][0], wins=200)] if same else []
                self.elsewhere(*clash, *[edit] * r.randrange(1, 5))
                try:
                    self.merge()
                except ValueError as exc:
                    # Rows that lost their partner, or files of a table that the other side renamed. The reason has to name a place.
                    self.assertRegex(str(exc), r"[a-z]+[ ./_]")
                    self.call("discard")
                    self.merge()
                while self.conflicts():
                    entry = r.choice(self.conflicts())
                    kinds.add("conflict " + entry["kind"])
                    try:
                        self.call("resolve", side=r.choice(["local", "source"]), ids=[entry["id"]])
                    except (ValueError, sqlite3.Error):
                        self.call("resolve", side="local", ids=[entry["id"]])
                plan = self.call("preview")
                self.assertEqual(self.call("changes")["written"], plan["written"])
                self.assertEqual([str(self.src / path) for path, _ in plan["written"]], plan["files"])
                build(self.publish())
        self.assertLessEqual({"cell", "rename", "add", "create", "conflict cell"}, kinds)


class Imports(Project):
    """A file of another program goes into the draft. The preview tells what happens, and an error names the line."""

    def file(self, name, text):
        path = self.root / name
        path.write_bytes(text if isinstance(text, bytes) else text.encode())
        return dict(table="mission", format=Path(name).suffix[1:], path=str(path))

    HEAD = "id,title,region,reward,level,active,goals,weight\r\n"

    def test_the_preview_counts_and_changes_nothing(self):
        request = self.file("a.csv", self.HEAD + 'beacon,Light the beacon,dusk,120,Easy,1,"[{""count"":1}]",1.5\r\nrelay,Repaired,dusk,81,Hard,0,[],\\N\r\n'
                                                 "new,New,frost,5,Hard,1,[],2.5\r\n")
        plan = self.call("import_preview", **request)
        self.assertEqual((plan["total"], plan["inserted"], plan["changed"], plan["same"], plan["conflicts"]), (3, 1, 1, 1, []))
        self.assertEqual([(r["label"], r["kind"], r["before"] and r["before"][1]["value"], r["after"][1]["value"]) for r in plan["rows"]],
                         [("new", "Inserted", None, "New"), ("relay", "Edited", "Repair the relay", "Repaired")])
        self.assertIsNone(read(self.work / DRAFT))
        self.call("import", **request)
        self.assertEqual((self.row("mission", "relay")["reward"], self.row("mission", "new")["weight"]), ("81", "2.5"))
        self.call("undo")
        self.assertEqual(self.call("overview")["changes"]["total"], 0)

    def test_what_spreadsheets_write(self):
        body = [("relay", "Semi; colon", "dusk", "81", "Hard", "0", "[]", "7,5"), ("survey", "Survey the ice", "frost", "200", "Hard", "1", "[]", "")]
        order = [7, 0, 1, 2, 3, 4, 5, 6]  # Another order of the columns.
        head = self.HEAD.strip().split(",")
        quoted = ["\ufeff" + ";".join(head[i] for i in order)] + [";".join(f'"{row[i]}"' if ";" in row[i] else row[i] for i in order) for row in body]
        self.call("import", **self.file("b.csv", "\r\n".join(quoted) + "\r\n\r\n"))
        self.assertEqual((self.row("mission", "relay")["title"], self.row("mission", "relay")["weight"]), ("Semi; colon", "7.5"))
        self.assertEqual(len(self.call("changes")["rows"]), 1)

    def test_every_error_names_its_line(self):
        good = "beacon,Light the beacon,dusk,120,Easy,1,[],1.5\r\n"
        for reason, text in (
                ("Line 3 has 2 values. Expected 8", self.HEAD + good + "relay,Two\r\n"),
                ("Line 5, reward: ", self.HEAD + '"beacon","Light\r\nthe\r\nbeacon",dusk,120,Easy,1,[],1.5\r\nrelay,x,dusk,many,Easy,1,[],1\r\n'),
                ("Line 3 has the key beacon again. Line 2 has it first", self.HEAD + good + good),
                ("Line 2: .*region.*|Line 2: region refers to region moon, which does not exist", self.HEAD + good.replace("dusk", "moon")),
                ("Line 2: .*level", self.HEAD + good.replace("Easy", "Awful")),
                ("Line 2: .*reward", self.HEAD + good.replace("120", "-1")),
                ("Line 2: .*title requires a value", self.HEAD + good.replace("Light the beacon", r"\N")),
                ("Line 3 is not valid CSV", self.HEAD + good + '"open'),
                ("It lacks reward", self.HEAD.replace("reward,", "") + "x\r\n"),
                ("mission has no column note", self.HEAD.replace("\r\n", ",note\r\n")),
                ("not UTF-8", (self.HEAD + good).encode() + b"\xfe\r\n")):
            with self.subTest(reason=reason):
                request = self.file("c.csv", text)
                self.refuse(reason, "import_preview", **request)
                self.refuse(reason, "import", **request)

    def test_json_errors_name_the_line_or_the_entry(self):
        rows = [dict(id="beacon", title="A", region="dusk", reward=1, level="Easy", active=True, goals="[]", weight=2),
                dict(id="relay", title="B", region="dusk", reward="many", level="Easy", active=1, goals="[]", weight=None)]
        self.refuse("Entry 2: .*reward", "import", **self.file("d.json", json.dumps(rows)))
        self.refuse("Line 12: .*reward", "import", **self.file("d.json", json.dumps(rows, indent=1)))
        self.refuse("Entry 2 does not have exactly the columns of mission. Check reward", "import",
                    **self.file("d.json", json.dumps([rows[0], {k: v for k, v in rows[1].items() if k != "reward"}])))
        self.refuse("line 1 column", "import", **self.file("d.json", "[{]"))
        self.call("import", **self.file("d.json", json.dumps(rows[:1])))
        self.assertEqual((self.row("mission", "beacon")["active"], self.row("mission", "beacon")["weight"]), ("1", "2.0"))

    def test_a_conflict_waits_for_a_choice(self):
        request = self.file("e.csv", "")
        self.call("export", **request)
        path = Path(request["path"])
        self.apply("update", "mission", "beacon", reward=1)
        path.write_bytes(path.read_bytes().replace(b",120,", b",2,"))
        entry, = self.call("import_preview", **request)["conflicts"]
        self.assertEqual((entry["label"], entry["column"], entry["before"], entry["mine"], entry["theirs"]), ("beacon", "reward", cell(120), cell(2), cell(1)))
        for side, value in (("source", "1"), ("local", "2")):
            self.call("import", choices={entry["id"]: side}, **request)
            self.assertEqual(self.row("mission", "beacon")["reward"], value)


if __name__ == "__main__":
    unittest.main()
