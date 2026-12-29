"""The HTML editor and the tools write the same bytes, and the parity tools find what differs.
Browser tests require Node 22 or later and Edge or Chrome."""
from contextlib import closing, redirect_stdout
from copy import deepcopy
from io import StringIO
import json
import os
from pathlib import Path
import random
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parents[1]
PAGE = Path(os.environ.get("ESQL_PAGE", PLUGIN.parents[2] / "Documents/UnrealExtendedSQLEditor.html"))
sys.path[:0] = [str(HERE), str(PLUGIN / "Tools")]
sys.dont_write_bytecode = True

import compare
import databases
import esql_schema
from esql_import import project_from_db
from esql_setup import setup_project
from esql_source import cell, encoded, manifest, read_tree, text_literal
from esql_work import execute
from test_esql_file import Session

BROWSERS = ("C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe", "C:/Program Files/Microsoft/Edge/Application/msedge.exe",
            "C:/Program Files/Google/Chrome/Application/chrome.exe")


def missing():
    if not PAGE.exists():
        return "The HTML editor is not in this checkout"
    if not any(Path(b).exists() for b in BROWSERS):
        return "Needs Edge or Chrome"
    node = shutil.which("node")
    if not node:
        return "Needs Node"
    version = subprocess.run([node, "--version"], capture_output=True, text=True).stdout.strip()
    return "" if version[1:].split(".")[0].isdigit() and int(version[1:].split(".")[0]) >= 22 else f"Needs Node 22, not {version}"


SKIP = missing()


class Folder(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-parity-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()

    def page(self, steps, *args, out="out", code=0):
        path = steps if isinstance(steps, Path) else self.root / "steps.json"
        if not isinstance(steps, Path):
            path.write_text(json.dumps(steps), encoding="utf-8")
        run = subprocess.run(["node", str(HERE / "html.mjs"), str(PAGE), str(path), str(self.root / out), *map(str, args)],
                             capture_output=True, text=True, encoding="utf-8", timeout=300)
        self.assertEqual(code, run.returncode, run.stdout + run.stderr)
        result = self.root / out / "result.json"
        return json.loads(result.read_text(encoding="utf-8")) if result.exists() else run.stderr


@unittest.skipIf(SKIP, SKIP)
class Page(Folder):
    def lint(self, change=lambda text: text):
        page = self.root / "page.html"
        page.write_bytes(change(PAGE.read_bytes()))
        run = subprocess.run(["node", "--expose-internals", str(HERE / "lint.mjs"), str(page)], capture_output=True, text=True, encoding="utf-8")
        return run.returncode, run.stdout + run.stderr

    def test_no_button_and_no_name_is_missing(self):
        code, said = self.lint()
        self.assertEqual(0, code, said)
        anchor = b"function pickRow(i){"
        self.assertIn(anchor, PAGE.read_bytes())
        for broken, reason in ((b"let lostSlot=nobody;", "nobody is not declared"), (b"function tell(){}", "tell is already declared"),
                               (b"btn('noSuchCommand','x');", "No command answers to noSuchCommand"), (b"Object.assign(commands,{undo(){}});", "undo is registered twice")):
            code, said = self.lint(lambda text: text.replace(anchor, broken + anchor))
            self.assertEqual(1, code)
            self.assertIn(reason, said)

    def test_start_without_a_project_then_create_reopen_and_remove_one(self):
        state = "[project.key,tables,esqlProject.changed(),document.querySelector('[data-act=build]').disabled]"
        result = self.page([{"eval": state}, {"click": "workspace"}, {"click": "newProject"}, {"type": "data", "into": "#dbName"},
                            {"click": "createProject"}, {"click": "createProject:go"}, {"eval": state}, {"reload": True}, {"eval": state},
                            {"click": "workspace"}, {"click": "forgetProject"}, {"click": "forgetOk", "wait": 800}, {"eval": state}])
        empty, started = ["", [], [], True], ["data", ["items"], [], False]
        self.assertEqual([empty, started, started, empty], [r["value"] for r in result if "value" in r])

    def test_reopening_an_uploaded_folder_restores_its_draft(self):
        folder = "openFolder(newProjectFiles('data','entries',true),'data',null)"
        state = "[project.key,tables,records.entries.map(r=>r.id),changeCount()]"
        result = self.page([{"eval": folder}, {"click": "new"}, {"type": "row", "into": "entry:id"}, {"click": "addRecord"},
                            {"eval": state}, {"eval": folder}, {"eval": state}])
        self.assertEqual([["data", ["entries"], ["row"], 1]] * 2, [r["value"] for r in result if "value" in r])

    def test_an_untouched_project_has_no_changes(self):
        source = self.root / "Database/game_data"
        setup_project(source, "game_data", True, False, "items")
        result = self.page(HERE / "steps/blank.json", "--files", self.root / "files")
        self.assertFalse(any(r.get("error") or r.get("exceptions") for r in result))
        self.assertEqual(read_tree(source), read_tree(self.root / "files"))
        self.assertEqual(manifest(read_tree(source))["revision"], self.page([{"eval": "revisionOf(project.files)"}], "--project", source)[0]["value"])

    def test_the_page_writes_the_text_of_the_tools(self):
        """Random designs, numbers and texts through both generators."""
        rng = random.Random(24)
        word = lambda: "".join(rng.choice("ab '\"\\\n\r\té\U0001f600\uffee0;-") for _ in range(rng.randrange(9)))
        value = {"TEXT": word, "INTEGER": lambda: rng.choice([0, -5, 2**63 - 1, -2**63, 2**53 + 1]), "BOOLEAN": lambda: rng.randrange(2), "BLOB": lambda: rng.randbytes(3),
                 "REAL": lambda: rng.choice([0.0, 0.1, 1e16, 1e-5, 1e22, 120.0, 5e-324, rng.uniform(-9, 9), 1.2345678901234568e17]), "JSON": lambda: json.dumps([word()], ensure_ascii=False)}
        designs = []
        for _ in range(150):
            columns = [dict(name="c0", type=rng.choice(["TEXT", "INTEGER"]))]
            for i in range(1, rng.randrange(2, 7)):
                kind = rng.choice(list(value))
                column = dict(name=f"c{i}", type=kind, **{flag: True for flag in ("not_null", "unique", "indexed") if rng.random() < .3})
                if rng.random() < .5:
                    column["default"] = cell(value[kind]())
                elif kind in ("INTEGER", "REAL"):
                    column["min"] = cell(-abs(value[kind]()) + (0 if kind == "INTEGER" else 0.0))["value"] if kind == "REAL" else "-5"
                elif kind == "TEXT":
                    column["choices"] = list(dict.fromkeys(word() for _ in range(3)))
                columns.append(column)
            references = [dict(columns=[c["name"]], table=rng.choice(["here", "there"]), target=["id"]) for c in columns if rng.random() < .3]
            design = esql_schema.normal(dict(table="sample", columns=columns, keys=["c0"], references=references))
            designs.append([design, esql_schema.generated(design, dict(sample="world", here="world", there="catalog"))])
        reals = [cell(value["REAL"]())["value"] for _ in range(200)]
        texts = [word() * 3 for _ in range(100)] + ["a\n" * 500, "\r\nb" * 700 + "tail"]
        steps = [{"eval": f"{json.dumps([d for d, _ in designs])}.map(d=>generatedSQL(tableDesign('sample',{{sample:designFields(d)}}),t=>t!=='there'))"},
                 {"eval": f"{json.dumps(reals)}.map(t=>realText(Number(t)))"}, {"eval": f"{json.dumps(texts)}.map(textLiteral)"},
                 {"eval": f"{json.dumps(texts)}.sort(byPoint)"}, {"eval": f"[{json.dumps(designs[0][0])}].map(compact)"}]
        got = [r.get("value") for r in self.page(steps)]
        for (design, expected), actual in zip(designs, got[0]):
            self.assertEqual(expected, actual)
        self.assertEqual(reals, got[1])
        self.assertEqual([text_literal(t) for t in texts], got[2])
        self.assertEqual(sorted(texts), got[3])
        self.assertEqual(encoded(designs[0][0]).decode(), got[4][0] + "\n")

    def test_rows_with_an_empty_text_in_their_key(self):
        """They are found in real databases, so they can be edited. A new row still needs a key."""
        with closing(sqlite3.connect(self.root / "keys.db")) as db:
            db.executescript("CREATE TABLE rule(action TEXT NOT NULL, part TEXT NOT NULL DEFAULT '', amount INTEGER, PRIMARY KEY(action, part));"
                             "CREATE TABLE word(id TEXT PRIMARY KEY NOT NULL, amount INTEGER);"
                             "INSERT INTO rule VALUES('open','',1),('open','door',2); INSERT INTO word VALUES('',5),('a',6);")
        source, work = self.root / "keys", self.root / "work"
        project_from_db(source, dict(database=str(self.root / "keys.db"), profile="keys", preview=False))
        result = self.page([{"click": "open:rule"}, {"type": "7", "into": "record:amount"}, {"click": "applyRecord"}, {"click": "open:word"}, {"type": "8", "into": "record:amount"},
                            {"click": "applyRecord"}, {"click": "new"}, {"click": "addRecord"}, {"click": "dismiss"}, {"click": "row:1"}, {"type": " ", "into": "record:id"}, {"click": "applyRecord"},
                            {"click": "discardRow"}, {"click": "tab:sync"}, {"click": "sync", "wait": 300}, {"click": "syncOk", "wait": 300}], "--project", source, "--files", self.root / "files")
        self.assertEqual(["Enter a primary key for id."] * 2, [result[7]["message"], result[11]["message"]])
        execute("init", source, work, {})
        for table, key, amount in (("rule", ["open", ""], 7), ("word", [""], 8)):
            execute("row_apply", source, work, dict(table=table, op="update", key=[cell(k) for k in key], values=dict(amount=cell(amount))))
        execute("sync", source, work, {})
        self.assertEqual(read_tree(source), read_tree(self.root / "files"))

    def test_the_short_way_is_the_full_compile(self):
        """Random edits, right and wrong. The kept databases, views, files, undo steps and drafts are those of a full compile."""
        script = (HERE / "chains.js").read_text(encoding="utf-8")
        seen = dict(moved=0, full=0, accepted=0, refused=0, undo=0, reopen=0, publish=0)
        for kind, seed in (("plain", 11), ("watched", 12), ("numbered", 13)):
            with self.subTest(kind=kind, seed=seed):
                said = self.page([{"eval": script + ";0"}, {"eval": f"chains({{kind:'{kind}',seed:{seed},steps:45}})"}])[1]["value"]
                self.assertEqual([], said["faults"])
                for what in seen:
                    seen[what] += {**said["seen"], **said["compiles"]}.get(what, 0)
        self.assertTrue(all(seen.values()), seen)

    def test_the_side_panels_keep_the_width_that_was_drawn(self):
        width = "['explorer','inspector'].map(x=>Math.round($(x).getBoundingClientRect().width))"
        usual, wide, again, least, back, last = [r["value"] for r in self.page([
            {"eval": width}, {"drag": "grip:left", "by": [90, 0]}, {"drag": "grip:right", "by": [-70, 0]}, {"eval": width}, {"reload": True}, {"eval": width},
            {"drag": "grip:left", "by": [-900, 0]}, {"eval": width}, {"click": "grip:left", "double": True}, {"click": "grip:right", "double": True}, {"eval": width}, {"reload": True}, {"eval": width}]) if "value" in r]
        self.assertEqual([usual[0] + 90, usual[1] + 70], wide)
        self.assertEqual(wide, again)
        self.assertEqual([140, wide[1]], least)
        self.assertEqual([usual, usual], [back, last])

    def test_a_database_becomes_the_same_project(self):
        steps = []
        for name in databases.make(self.root):
            steps += [{"file": name + ".db", "into": "#databaseFile", "wait": 500}, {"click": "fileInfo"}, {"click": "newProject"}, {"type": name + "_db", "into": "#dbName"},
                      {"click": "createProject", "wait": 500}, {"eval": "newProjectPlan.files"}, {"click": "createProject:go", "wait": 600}]
        found = [r["value"] for r in self.page(steps) if "value" in r]
        for name, files in zip(databases.SCRIPTS, found):
            target = self.root / f"{name}_db"
            project_from_db(target, dict(database=str(self.root / f"{name}.db"), profile=target.name, preview=False))
            expected = read_tree(target)
            self.assertEqual(sorted(expected), sorted(files))
            for path, wanted in expected.items():
                with self.subTest(database=name, path=path):
                    self.assertEqual(wanted, files[path])

    def test_two_databases_are_compared_row_by_row(self):
        """Random tables in two files against a plain comparison in memory. UnrealExtendedSQL.PIE.Compare does the same with the runtime."""
        rng, names, sides = random.Random(8), ["a", "B", "ab", "é", "z", "", "Z", "\U0001f600", "\uffe0"], [{}, {}]
        for n in range(12):
            for side in sides:
                side[f"t{n:02}"] = {(rng.choice(names), rng.randint(-2, 2)): rng.choice([None, 0, 1, 2**63 - 1, "", "1", b"1", 1.5]) for _ in range(rng.randrange(14))}
        for name, side in zip(("a.db", "b.db"), sides):
            with closing(sqlite3.connect(self.root / name)) as db:
                for table, rows in side.items():
                    db.execute(f"CREATE TABLE {table}(name TEXT, part INTEGER, v ANY, PRIMARY KEY(name, part)) STRICT")
                    db.executemany(f"INSERT INTO {table} VALUES(?,?,?)", [(*k, v) for k, v in rows.items()])
                db.commit()
        steps = [{"eval": "esqlProject.load(newProjectFiles('data','entries',true))"}, {"click": "tab:pie"}, {"click": "pieDiff"}]
        for side, name in (("a", "a.db"), ("b", "b.db")):
            steps += [{"click": "pieOpen:" + side}, {"file": name, "into": "#pieFile", "wait": 600}]
        steps.append({"eval": "Promise.all(pieTables.map(async t=>[t,(await pieWork({table:t.name,limit:99})).detail]))"})
        steps += [{"click": "pieDraft:a", "wait": 600}, {"click": "pieDraft:b", "wait": 600}, {"eval": "[pieTables.length,pieTables.every(pieSame)]"}]
        result = self.page(steps)
        self.assertEqual("B holds Current draft.", result[-2]["message"])
        self.assertEqual([1, True], result[-1]["value"])
        found = result[-4]["value"]
        self.assertEqual(sorted(sides[0]), [t["name"] for t, _ in found])
        same = lambda x, y: type(x) is type(y) and x == y
        order = lambda key: (key[0].encode(), key[1])
        for (counts, detail), old, new in zip(found, *(side.values() for side in sides)):
            expected = [(kind, [k[0], str(k[1])]) for k in sorted(old.keys() | new.keys(), key=order)
                        for kind in ["added" if k not in old else "removed" if k not in new else "" if same(old[k], new[k]) else "changed"] if kind]
            self.assertEqual(expected, [(r["kind"], (r["before"] or r["after"])[:2]) for r in detail["rows"]])
            self.assertEqual([len(old), len(new)] + [sum(k == kind for k, _ in expected) for kind in ("added", "removed", "changed")],
                             [counts[k] for k in ("rowsA", "rowsB", "added", "removed", "changed")])

    def save_as(self, name):
        """The page asks whether the download has arrived, because it cannot know."""
        return [{"click": "dbSaveAs"}, {"type": name, "into": "#dbOutputName"}, {"click": "dbDownload", "wait": 600},
                {"eval": "document.querySelector('[data-act=dbConfirmDownload]').click()"}]

    def test_an_opened_file_gets_the_same_content(self):
        """steps/file.json in the page, and the same edits in the tool."""
        databases.make(self.root)
        steps = shutil.copy(HERE / "steps/file.json", self.root)
        before = (self.root / "shop.db").read_bytes()
        self.page(Path(steps))
        s = Session(self.root, self.root / "shop.db")
        s.row("product", "edit", 1, price=("REAL", "8.5"))
        s.row("product", "copy", 1, sku=("TEXT", "d"), brand_id=("INTEGER", "1"), data_json=("JSON", "null"))
        s.row("product", "insert", sku=("TEXT", "e"), price=None, raw=("BLOB", "00ff"))
        field = dict(key=False, required=False, unique=False, default=None)
        for form in (dict(form="add_column", table="product", fields=[dict(field, name="stock", type="INTEGER", default="3")]),
                     dict(form="edit_column", table="product", place=2, default="2.5"),
                     dict(form="create_table", name="crew", strict=True, without_rowid=False, fields=[
                         dict(field, name="id", type="TEXT", key=True, required=True), dict(field, name="data", type="JSON", default="{}")])):
            s.edit(plan=s.call("db_plan", **form))
        s.edit(sql="INSERT INTO crew VALUES('ada','{}'); UPDATE product SET note=NULL WHERE sku='b';")
        self.assertEqual(compare.content(self.root / "out/exports/result.db"), compare.content(s.work / f"{s.version}.db"))
        self.assertEqual(before, (self.root / "shop.db").read_bytes())

    def test_typed_values_are_stored_alike(self):
        """Every kind of field, with texts that JavaScript, Python and SQLite read in their own way."""
        databases.make(self.root)
        edits = dict(values=("v", [("r", "5"), ("r", "1e22"), ("r", "-0"), ("r", ".1"), ("i", "-9223372036854775808"), ("i", "9007199254740993"), ("b", "ABcd"), ("t", "it's \u20ac"),
                                   ("t", ""), ("data_json", '{"b":1.10,"a":[]}')]),
                     checks=("item", [("ratio", "0.25"), ("weight", "007"), ("weight", "text"), ("level", "+12"), ("made", "1"), ("other", "x y")]),
                     shop=("product", [("note", "5"), ("note", "5.0"), ("price", "3")]))
        for name, (table, changes) in edits.items():
            with self.subTest(name):
                s = Session(self.root, self.root / f"{name}.db")
                names = [r["name"] for r in s.catalog["relations"]]
                columns = [c for r in s.catalog["relations"] if r["name"] == table for c in r["columns"]]
                steps = [{"click": "openFile", "file": f"{name}.db", "wait": 400}, {"click": f"fileTable:{names.index(table)}"}]
                for n, (column, text) in enumerate(changes):
                    place = next(i for i, c in enumerate(columns) if c["name"] == column)
                    row = n % len(s.page(table)["rows"])
                    steps += [{"click": f"filePick:{row}"}, {"click": "dbRowEdit"}, {"type": text, "into": f"#dbValue{place}"}, {"click": "dbRowSave", "wait": 300}]
                    kind = columns[place]["type"] if columns[place]["declared"] else "TEXT"
                    s.row(table, "edit", row, **{column: (kind, text)})
                (self.root / f"{name}.json").write_text(json.dumps(steps + self.save_as(f"{name}-new.db")), encoding="utf-8")
                result = self.page(self.root / f"{name}.json", out=name)
                self.assertEqual([], [r["error"] for r in result if "error" in r])
                self.assertEqual(compare.content(self.root / name / f"exports/{name}-new.db"), compare.content(s.work / f"{s.version}.db"))

    def test_copied_text_stays_in_the_driver(self):
        """A test must not replace what the user of this PC has copied."""
        source = self.root / "Database/data"
        setup_project(source, "data", True, False, "entries")
        result = self.page([{"eval": "navigator.clipboard.readText()"}, {"click": "tab:query"}, {"click": "copyQuery"}, {"eval": "navigator.clipboard.readText().then(text=>[text,liveSQL().trimEnd()+'\\n'])"}], "--project", source)
        self.assertEqual("", result[0]["value"])
        self.assertEqual("SQL copied.", result[2]["message"])
        copied, shown = result[3]["value"]
        self.assertIn("SELECT", copied)
        self.assertEqual(shown, copied)

    def test_the_driver_reports_what_it_cannot_do(self):
        result = self.page([{"click": "no_such_control"}, {"eval": "setTimeout(()=>{throw Error('late')})"},
                            {"click": "undo"}], code=1)
        self.assertIn("No control no_such_control", result[0]["error"])
        self.assertIn("late", result[1]["exceptions"][0])
        self.assertIn("undo is disabled", result[2]["error"])


class Compare(Folder):
    RESULT = [{"step": {"list": True, "shot": "one"}, "message": "Saved", "controls": [
        {"area": "toolbar", "kind": "button", "id": "undo", "label": "Undo", "disabled": True}, {"area": "toolbar", "kind": "button", "id": "redo", "label": "Redo"},
        {"area": "details", "kind": "select", "id": "record:rank", "label": "rank", "value": "Easy", "options": ["Easy", "Hard"]}, {"area": "modal", "kind": "button", "id": "simulate", "label": "Run"}],
        "grids": [{"columns": ["#", "ID"], "rows": [["1", "a"], ["2", "b"]]}],
        "texts": {"details": "Cost check It reads every row. Steps Up to 60000"}}]

    def run_compare(self, change=lambda r: None, files=None, entries=()):
        other = deepcopy(self.RESULT)
        change(other)
        for name, data in (("a", self.RESULT), ("b", other)):
            (self.root / name).mkdir(exist_ok=True)
            (self.root / name / "result.json").write_text(json.dumps(data), encoding="utf-8")
        (self.root / "list.json").write_text(json.dumps(list(entries)), encoding="utf-8")
        out = StringIO()
        with redirect_stdout(out):
            code = compare.main([str(self.root / "a"), str(self.root / "b"), "--differences", str(self.root / "list.json"), "--report", str(self.root / "report.html"),
                                 *(["--files", *map(str, files)] if files else [])])
        return code, out.getvalue()

    def test_equal_results(self):
        self.assertEqual((0, "1 steps, 0 differences, 0 listed ones\n"), self.run_compare())

    def test_every_kind_of_difference_is_found(self):
        def control(i, **change):
            return lambda r: r[0]["controls"][i].update(change)
        cases = [("missing", lambda r: r[0]["controls"].pop(1)), ("order", lambda r: r[0]["controls"].insert(0, r[0]["controls"].pop(1))), ("label", control(0, label="Back")),
                 ("kind", control(0, kind="check")), ("disabled", control(0, disabled=False)), ("value", control(2, value="Hard")), ("options", control(2, options=["Easy"])),
                 ("grid", lambda r: r[0]["grids"][0]["rows"][1].__setitem__(1, "c")), ("grid", lambda r: r[0]["grids"][0]["rows"].pop()),
                 ("text", lambda r: r[0]["texts"].update(details="Cost check It reads some rows. Steps Up to 60000")), ("text", lambda r: r[0].update(texts={})), ("message", lambda r: r[0].update(message="")), ("error", lambda r: r[0].update(error="No control"))]
        for what, change in cases:
            with self.subTest(what=what):
                code, said = self.run_compare(change)
                self.assertEqual(1, code, said)
                self.assertIn(f"step 1: {what} ", said)

    def test_a_note_that_both_have_shown_may_fade(self):
        steps = lambda *notes: [dict(step={"click": str(i)}, message=note) for i, note in enumerate(notes)]
        found = lambda a, b: [d.step for d in compare.compare_results(steps(*a), steps(*b))]
        self.assertEqual([], found(["Saved", "Saved", ""], ["Saved", "", "Saved"]))
        self.assertEqual([0], found(["Saved", ""], ["", ""]))
        self.assertEqual([1], found(["Saved", "Dropped"], ["Saved", "Saved"]))

    def test_one_missing_control_is_one_difference(self):
        _, said = self.run_compare(lambda r: r[0]["controls"].pop(0))
        self.assertIn(" 1 differences", said)

    def test_a_listed_text_hides_only_its_own_words(self):
        entry = dict(text=r"Steps (Up to|\d+ of) \d+", reason="The browser cannot count steps")
        steps, more = (lambda r: r[0]["texts"].update(details="It reads every row. Cost Check Steps 88 of 60000")), (lambda r: r[0]["texts"].update(details="Cost check It reads two rows. Steps 88 of 60000"))
        self.assertEqual(1, self.run_compare(steps)[0])
        self.assertEqual(0, self.run_compare(steps, entries=[entry])[0])
        code, said = self.run_compare(more, entries=[entry])
        self.assertEqual(1, code)
        self.assertIn("text details words | html: every row | unreal: two rows", said)
        self.assertEqual(2, self.run_compare(steps, entries=[dict(entry, reason="")])[0])

    def test_a_listed_difference_needs_its_reason(self):
        drop = lambda r: r[0]["controls"].pop(3)
        entry = dict(id="sim*", only="html", reason="Needs the Unreal Editor")
        self.assertEqual(0, self.run_compare(drop, entries=[entry])[0])
        self.assertIn("Needs the Unreal Editor", (self.root / "report.html").read_text(encoding="utf-8"))
        self.assertEqual(1, self.run_compare(drop, entries=[dict(entry, only="unreal")])[0])
        self.assertEqual(1, self.run_compare(drop, entries=[dict(entry, what=["label"])])[0])
        self.assertEqual(2, self.run_compare(drop, entries=[dict(id="sim*", reason="")])[0])

    def test_published_files_are_compared_by_their_bytes(self):
        left, right = self.root / "Database/data", self.root / "right"
        setup_project(left, "data", True, False, "entries")
        shutil.copytree(left, right)
        self.assertEqual(0, self.run_compare(files=(left, right))[0])
        path = right / "schema/entries.generated.sql"
        path.write_bytes(path.read_bytes().replace(b"\n", b"\r\n"))
        (right / "columns/entries.json").unlink()
        code, said = self.run_compare(files=(left, right))
        self.assertEqual(1, code)
        self.assertIn("schema/entries.generated.sql line 1", said)
        self.assertIn("columns/entries.json", said)
        self.assertIn(" 2 differences", said)

    def test_saved_databases_are_compared_by_their_content(self):
        sides = [self.root / side for side in ("html", "unreal")]
        for side, extra in zip(sides, ("", "UPDATE brand SET name='New' WHERE id=2; DROP VIEW cheap; CREATE TABLE more(a);")):
            (side / "exports").mkdir(parents=True)
            for name in ("one.db", "two.db"):
                with closing(sqlite3.connect(side / "exports" / name)) as db:
                    db.executescript(databases.SCRIPTS["shop"] + (extra if name == "two.db" else "VACUUM;" if extra else ""))
        found = compare.compare_databases(*sides, 7)
        self.assertEqual(["two.db rows of brand", "two.db cheap", "two.db more"], [d.where for d in found])
        (sides[1] / "exports/one.db").unlink()
        self.assertEqual("one.db", compare.compare_databases(*sides, 7)[0].where)

    def test_the_list_is_short_and_explained(self):
        entries = compare.load_list(HERE / "differences.json")
        # Controls that work on one side only, and words that name a place, a version or a measured time.
        words = [e for e in entries if "text" in e]
        self.assertLess(len(entries) - len(words), 23)
        self.assertLess(len(words), 15)
        for entry in entries:
            self.assertGreater(len(entry["reason"].split()), 2, entry)


if __name__ == "__main__":
    unittest.main()
