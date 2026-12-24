"""The HTML editor and the tools write the same bytes, and the parity tools find what differs.
Skipped without Node 22 or a browser. dev.py and Tests/test_editor_parity.py run this file."""
from contextlib import closing, redirect_stdout
from copy import deepcopy
import html
from io import StringIO
import json
import os
from pathlib import Path
import random
import re
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import unittest
from zipfile import ZipFile

HERE = Path(__file__).resolve().parent
PLUGIN = HERE.parents[1]
SAMPLE = PLUGIN / "Samples/Expedition"
sys.path[:0] = [str(HERE), str(PLUGIN / "Tools")]
sys.dont_write_bytecode = True

import compare
import databases
import embed
import esql_schema
from esql_import import project_from_db
from esql_source import build, cell, encoded, manifest, read_tree, text_literal
from esql_work import execute
from test_esql_file import Session

BROWSERS = ("C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe", "C:/Program Files/Microsoft/Edge/Application/msedge.exe",
            "C:/Program Files/Google/Chrome/Application/chrome.exe")


def missing():
    if not embed.PAGE.exists():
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
        run = subprocess.run(["node", str(HERE / "html.mjs"), str(embed.PAGE), str(path), str(self.root / out), *map(str, args)],
                             capture_output=True, text=True, encoding="utf-8", timeout=300)
        self.assertEqual(code, run.returncode, run.stdout + run.stderr)
        result = self.root / out / "result.json"
        return json.loads(result.read_text(encoding="utf-8")) if result.exists() else run.stderr


class Sample(unittest.TestCase):
    @unittest.skipUnless(embed.PAGE.exists(), "The HTML editor is not in this checkout")
    def test_the_document_shows_real_files(self):
        """The examples in the research document are what the editors write for the sample."""
        text = html.unescape((embed.PAGE.parent / "UnrealExtendedSQL.html").read_text(encoding="utf-8"))
        shown = []
        for block in re.findall(r"<pre><code>(\{.*?\})</code></pre>", text, re.S):
            try:
                shown.append(json.loads(block))
            except ValueError:
                pass  # Some examples show several objects.
        files = read_tree(SAMPLE)
        contract = json.loads(files["queries/list_missions.contract.json"])
        del contract["visual"]
        self.assertIn(contract, shown)
        self.assertIn(json.loads(files["policies/progress.policy.json"]), shown)

    @unittest.skipUnless(embed.PAGE.exists(), "The HTML editor is not in this checkout")
    def test_the_page_holds_the_sample_folder(self):
        with redirect_stdout(StringIO()):
            self.assertEqual(0, embed.main(["--check"]), "Run Tests/EditorParity/embed.py")

    @unittest.skipUnless(embed.PAGE.exists(), "The HTML editor is not in this checkout")
    def test_an_old_sample_is_found(self):
        with tempfile.TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            page = Path(temp) / "page.html"
            page.write_bytes(embed.PAGE.read_bytes().replace(b"Light the beacon", b"Light a beacon"))
            self.assertEqual(1, embed.main(["--check", str(page)]))
            self.assertEqual(0, embed.main([str(page)]))
            self.assertEqual(embed.PAGE.read_bytes(), page.read_bytes())


@unittest.skipIf(SKIP, SKIP)
class Page(Folder):
    def lint(self, change=lambda text: text):
        page = self.root / "page.html"
        page.write_bytes(change(embed.PAGE.read_bytes()))
        run = subprocess.run(["node", "--expose-internals", str(HERE / "lint.mjs"), str(page)], capture_output=True, text=True, encoding="utf-8")
        return run.returncode, run.stdout + run.stderr

    def test_no_button_and_no_name_is_missing(self):
        code, said = self.lint()
        self.assertEqual(0, code, said)
        anchor = b"function pickRow(i){"
        self.assertIn(anchor, embed.PAGE.read_bytes())
        for broken, reason in ((b"let lostSlot=nobody;", "nobody is not declared"), (b"function tell(){}", "tell is already declared"),
                               (b"btn('noSuchCommand','x');", "No command answers to noSuchCommand"), (b"Object.assign(commands,{undo(){}});", "undo is registered twice")):
            code, said = self.lint(lambda text: text.replace(anchor, broken + anchor))
            self.assertEqual(1, code)
            self.assertIn(reason, said)

    def test_an_untouched_project_has_no_changes(self):
        result = self.page([{"eval": "[esqlProject.changed(), changeCount(), Object.keys(esqlProject.files()).length]"}], "--project", SAMPLE, "--files", self.root / "files")
        self.assertEqual([[], 0, len(read_tree(SAMPLE))], result[0]["value"])
        self.assertEqual(read_tree(SAMPLE), read_tree(self.root / "files"))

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

    def test_the_same_edits_publish_the_same_bytes(self):
        result = self.page(HERE / "steps/edits.json", "--project", SAMPLE, "--files", self.root / "files")
        self.assertRegex(result[-1]["message"], r"^Published \d+ files?\.$")
        source, work = self.root / "Expedition", self.root / "work"
        shutil.copytree(SAMPLE, source)

        def call(action, **request):
            return execute(action, source, work, request)

        def row(table, op, **request):
            for name in ("key", "values"):
                if name in request:
                    items = request[name]
                    request[name] = [cell(v) for v in items] if name == "key" else {k: cell(v) for k, v in items.items()}
            call("row_apply", table=table, op=op, **request)

        def design(table, change, **request):
            current = deepcopy(call("schema_info", **({"table": table} if table else {}))["design"])
            change(current)
            if table:
                request["source"] = table
            review = call("schema_preview", design=current, **request)
            call("schema_apply", design=current, expected_revision=review["revision"], **request)

        call("init")
        row("mission", "update", key=["array"], values=dict(reward=150))
        row("mission", "update", key=["array"], values=dict(rewards='[{"item":"alloy","amount":2},{"item":"ice\'s core","amount":1.5}]'))
        row("region", "insert", values=dict(id="gulf", name='The "Abyss"', weather="{}"))
        row("mission", "delete", key=["flare"])
        row("pilot", "update", key=["ada"], values=dict(id="zed"))

        def cargo(d):
            d.update(table="cargo", keys=["id"], references=[dict(columns=["mission_id"], table="mission", target=["id"])], columns=[
                dict(name="id", type="TEXT"), dict(name="weight", type="REAL", not_null=True, default=cell(2.5)), dict(name="mission_id", type="TEXT", indexed=True)])
        design("", cargo, storage="world")
        row("cargo", "insert", values=dict(id="crate"))
        design("mission", lambda d: d["columns"].append(dict(name="priority", type="INTEGER", not_null=True, default=cell(3))))
        files = read_tree(source)
        sql = files["queries/pilot_scores.sql"].replace("stars DESC", "attempts DESC")
        call("file_save", path="queries/pilot_scores.sql", text=sql)
        policy = json.loads(files["policies/crew_state.policy.json"])
        policy["columns"].remove("level")
        del policy["column_audiences"]["level"]
        call("file_save", path="policies/crew_state.policy.json", text=json.dumps(policy, indent=2, ensure_ascii=False) + "\n")
        call("sync", expected_revision=call("preview")["revision"])
        for path, expected in read_tree(source).items():
            self.assertEqual(expected, read_tree(self.root / "files").get(path), path)
        self.assertEqual(read_tree(source), read_tree(self.root / "files"))
        build(read_tree(self.root / "files"))

    def test_the_steps_of_the_data_tab_publish_the_same_bytes(self):
        """Edits, a new key with its references, new and deleted rows, undo, redo and a pasted block, repeated with the tools."""
        result = self.page(HERE / "steps/data.json", "--project", SAMPLE, "--files", self.root / "files")
        self.assertRegex(result[-1]["message"], r"^Published \d+ files?\.$")
        source, work = self.root / "Expedition", self.root / "work"
        shutil.copytree(SAMPLE, source)

        def call(action, **request):
            return execute(action, source, work, request)

        def row(table, op, key=None, **values):
            call("row_apply", table=table, op=op, **({"key": [cell(k) for k in key]} if key else {}), values={k: cell(v) for k, v in values.items()})

        call("init")
        row("mission", "update", ["beacon"], title="Light the \"old\" beacon's fire", reward=125, difficulty="Hard")
        row("mission", "update", ["beacon"], id="lighthouse")
        row("mission", "update", ["array"], optional=1)
        for name, title in (("meteor", "Catch a meteor"), ("meteor_copy", "Catch a meteor_copy")):
            row("mission", "insert", id=name, title=title, region="dusk")
        row("mission", "delete", ["meteor_copy"])
        row("progress", "delete", ["ada", "relay"])
        call("undo"), call("undo"), call("redo")
        rows = call("page", table="mission", limit=2)["rows"]
        call("paste", table="mission", column="reward", tsv="111\tHard\n321\tElite", targets=[dict(key=r[:1], cells=r) for r in rows])
        call("sync", expected_revision=call("preview")["revision"])
        published = read_tree(source)
        self.assertEqual(published, read_tree(self.root / "files"))
        self.assertIn("('ada','lighthouse',2,", published["seeds/progress.rows.sql"])

    def test_the_same_merge_in_both_editors(self):
        """Random drafts under random files of somebody else. Both sides find the same conflicts, and every choice publishes the same bytes."""
        cases, steps, seen = [], [], set()
        for number in range(int(14 * float(os.environ.get("ESQL_SCALE", 1)))):
            rng = random.Random(int(os.environ.get("ESQL_SEED", 100)) + number)
            source, work = self.root / f"p{number}/Expedition", self.root / f"p{number}/work"
            shutil.copytree(SAMPLE, source)

            def edits(folder, own, count, words):
                def call(action, **request):
                    return execute(action, folder, own, request)
                call("overview")
                for _ in range(count):
                    tables = [t["name"] for t in call("overview")["tables"]]
                    what = rng.choice(["cell"] * 5 + ["title", "delete", "insert", "rename", "column", "query", "drop", "policy", "policy"])
                    try:
                        if what in ("cell", "title") and "mission" in tables:
                            column, value = ("reward", rng.randrange(9)) if what == "cell" else ("title", f"{words} {rng.randrange(99)}")
                            call("row_apply", table="mission", op="update", key=[cell(rng.choice(["array", "beacon", "relay"]))], values={column: cell(value)})
                        elif what == "delete":
                            call("row_apply", table="audit_log", op="delete", key=[call("page", table="audit_log")["rows"][-1][0]])
                        elif what == "insert":
                            call("row_apply", table="region", op="insert", values=dict(id=cell(rng.choice(["abyss", "bay"])), name=cell(f"{words} {rng.randrange(3)}")))
                        elif what == "rename":
                            call("table_rename", table="audit_log", to=rng.choice(["journal", "history"]))
                        elif what == "column":
                            table = rng.choice(["mission", "crew_state"])
                            design = call("schema_info", table=table)["design"]
                            design["columns"].append(dict(name=rng.choice(["rank", "tier"]), type="INTEGER", not_null=True, default=cell(rng.randrange(4))))
                            plan = call("schema_preview", design=design, source=table)
                            call("schema_apply", design=design, source=table, expected_revision=plan["revision"])
                        elif what == "query":
                            path = "queries/region_rewards.sql"
                            text = call("file_read", paths=[path])["files"][path]
                            call("file_save", path=path, text=text.replace("total_reward DESC", rng.choice(["total_reward ASC", "missions DESC"])))
                        elif what == "drop":
                            call("table_drop", table="audit_log")
                        elif what == "policy":
                            path = f"policies/{rng.choice(['pilot', 'progress'])}.policy.json"
                            policy = json.loads(call("file_read", paths=[path])["files"][path])
                            policy["version"] = rng.randrange(2, 5)
                            call("file_save", path=path, text=json.dumps(policy, indent=2, ensure_ascii=False) + "\n")
                    except (ValueError, KeyError, IndexError, sqlite3.Error):
                        pass  # A refusal of a random edit.
                return call
            other = self.root / f"p{number}/other/Expedition"
            shutil.copytree(source, other)
            mine = edits(source, work, rng.randrange(1, 6), "Mine")
            before = read_tree(source)
            draft = json.loads((work / "drafts/changes.json").read_text(encoding="utf-8")) if (work / "drafts/changes.json").exists() else dict(moves={})
            # The draft as files, and the published names that the files do not tell.
            zipped = self.root / f"p{number}/draft.zip"
            mine("export_file", what="project_zip", path=str(zipped))
            with ZipFile(zipped) as archive:
                drafted = {n.partition("/")[2]: archive.read(n).decode() for n in archive.namelist()}
            renamed = {table: [move["table"] or None, {c: old for c, old in move["columns"].items() if c != old}] for table, move in draft["moves"].items()}
            for table, move in draft["moves"].items():
                columns = json.loads(drafted[f"schema/{table}.generated.sql"].partition("\n")[0].partition(": ")[2])["columns"] if f"schema/{table}.generated.sql" in drafted else []
                renamed[table][1].update({c["name"]: None for c in columns if move["table"] and c["name"] not in move["columns"]})
            edits(other, self.root / f"p{number}/otherwork", rng.randrange(1, 5), "Theirs")("sync")
            theirs = read_tree(other)
            shutil.rmtree(source)
            shutil.copytree(other, source)
            try:
                mine("merge")
                found, refused = mine("changes")["conflicts"], ""
            except (ValueError, sqlite3.Error) as exc:
                found, refused = [], str(exc)
            sides = [rng.choice(["local", "source"]) for _ in found]
            diff = {path: drafted.get(path) for path in sorted(drafted.keys() | before.keys()) if drafted.get(path) != before.get(path)}
            steps += [{"eval": f"""(async()=>{{conflicts=[];const before={json.dumps(before)};
                await openProject(before,{{key:'case{number}',title:'case',kind:'folder',folder:memoryFolder(before),draft:{json.dumps(diff)},renamed:{json.dumps(renamed)}}});
                project.folder.files={json.dumps(theirs)};await lookAtFolder(true);const found=conflicts.map(c=>[c.kind,c.table,c.label,c.column,c.kind==='cell'?[c.before,c.mine,c.theirs]:c.kind==='row'?[c.before,c.mine,c.theirs].map(r=>!!r):0]);
                const sides={json.dumps(sides)};let closed=0;
                for(const side of sides){{const c=conflicts[0];if(!c)break;closed++;try{{await resolveConflicts([c],side)}}catch(e){{await resolveConflicts([c],'local')}}}}
                return [found,diskProblem,projectFiles(),mergeNotes,closed]}})()"""}]
            for side in sides:
                left = mine("changes")["conflicts"]
                if not left:
                    break
                try:
                    mine("resolve", side=side, ids=[left[0]["id"]])
                except (ValueError, sqlite3.Error):
                    mine("resolve", side="local", ids=[left[0]["id"]])
            if not refused:
                mine("sync")
            cases.append((number, found, refused, read_tree(source)))
            seen |= {c["kind"] for c in found}
        for (number, found, refused, files), result in zip(cases, self.page(steps)):
            with self.subTest(case=number):
                here, problem, texts, notes, _ = result["value"]
                self.assertEqual([[c["kind"], c["table"], c["label"], c["column"], [c["before"], c["mine"], c["theirs"]] if c["kind"] == "cell" else
                                   [c[k] is not None for k in ("before", "mine", "theirs")] if c["kind"] == "row" else 0] for c in found], here)
                self.assertEqual(bool(refused), bool(problem), refused or problem)
                if not refused:
                    for path in sorted(files.keys() | texts.keys()):
                        self.assertEqual(files.get(path), texts.get(path), path)
        self.assertLessEqual({"cell", "table", "file"}, seen)

    def test_tables_travel_between_the_editors(self):
        """CSV and JSON of one editor go into the other, with every kind of value, and both write the same bytes."""
        source, work = self.root / "Expedition", self.root / "work"
        shutil.copytree(SAMPLE, source)

        def call(action, **request):
            return execute(action, source, work, request)
        call("overview")
        design = dict(table="odd", keys=["id"], columns=[dict(name="id", type="TEXT"), dict(name="n", type="INTEGER"), dict(name="r", type="REAL"), dict(name="b", type="BLOB"), dict(name="t", type="TEXT"),
                                                        dict(name="ok", type="BOOLEAN"), dict(name="j", type="JSON")])
        call("schema_apply", design=design, storage="catalog", expected_revision=call("schema_preview", design=design, storage="catalog")["revision"])
        single = dict(table="single", keys=["id"], columns=[dict(name="id", type="TEXT")])
        call("schema_apply", design=single, storage="catalog", expected_revision=call("schema_preview", design=single, storage="catalog")["revision"])
        rows = [["a", 2**63 - 1, 0.1, b"\x00\xff", 'say "hi", ok; \\N', 1, '{"a": [1, 2.50]}'], ["b", -2**63, 1e22, b"", "two\nlines\r\nand é \U0001f600", 0, "[]"], ["c", None, None, None, None, None, None],
                ["\\N", 0, -1.5e-7, None, "\\text:x", None, '"x"'], [" space ", 2**53 + 1, 120.0, b"a", "", 1, "null"]]
        call("import", table="odd", columns=[c["name"] for c in design["columns"]], rows=[[cell(v) for v in row] for row in rows])
        call("import", table="single", columns=["id"], rows=[[cell(v)] for v in ("", "x", "\\x", "a,b")])
        call("sync", expected_revision=call("preview")["revision"])
        names = ["odd.csv", "odd.json", "single.csv", "single.json"]
        for name in names:
            call("export", table=name.split(".")[0], format=name.split(".")[1], path=str(self.root / name))
        steps = [step for name in names for step in ({"click": "export"}, {"pick": name.split(".")[0], "into": "bind:exportTable"}, {"click": "exportTable:" + name.split(".")[1], "wait": 300})]
        self.page(steps, "--project", source)
        for name in names:
            self.assertEqual((self.root / name).read_bytes(), (self.root / "out/exports" / name).read_bytes(), name)
        # A changed file of each side goes into the other one.
        change = lambda data: data.replace(b"two\nlines", b"three\nlines").replace(b"two\\nlines", b"three\\nlines").replace(b"a,b", b"b,a")
        for number, name in enumerate(names):
            with self.subTest(file=name):
                table = name.split(".")[0]
                (self.root / "in").mkdir(exist_ok=True)
                (self.root / "in" / name).write_bytes(change((self.root / "out/exports" / name).read_bytes()))
                result = self.page([{"click": "menu:File"}, {"click": "importData"}, {"click": "importFile", "file": f"in/{name}", "wait": 400}, {"click": "importOk", "wait": 500},
                                    {"eval": "projectFiles()"}], "--project", source, out=f"in{number}")
                call("import", table=table, format=name.split(".")[1], path=str(self.root / "in" / name))
                call("export_file", what="project_zip", path=str(self.root / "draft.zip"))
                with ZipFile(self.root / "draft.zip") as archive:
                    self.assertEqual({n.partition("/")[2]: archive.read(n).decode() for n in archive.namelist()}, result[-1]["value"])
                self.assertEqual(1, call("overview")["changes"]["rows"] if table == "odd" else 1)
                call("undo")

    def test_a_publication_that_stops_halfway(self):
        """The browser closes in the middle. The next start finds the rest and writes it."""
        result = self.page([
            {"click": "tab:sync"}, {"click": "example"}, {"click": "resolve:example:source", "wait": 300}, {"click": "tab:migration"}, {"type": "PRAGMA user_version=9;", "into": "#migrationText"},
            {"click": "tab:sync", "wait": 300},
            {"eval": "{const f=project.folder,write=f.write;f.write=async function(diff){const [first]=Object.entries(diff);await write.call(f,Object.fromEntries([first]));f.write=write;throw Error('The disk is full.')}}"},
            {"click": "sync", "wait": 300}, {"click": "syncOk", "wait": 500, "list": True},
            {"eval": "[Object.keys(fileDiff(project.files,project.folder.files)),fileChanges(project.folder.files,projectFiles())]"},
            {"click": "dismiss"}, {"eval": "(async()=>{let said='';try{await applyEdit(capture())}catch(e){said=e.message}await saveDraft();return [said,Object.keys((await storage.get(project.key)).publication.now)]})()"},
            {"click": "sync", "wait": 300, "list": True}, {"click": "recoverOk", "wait": 500, "list": True}, {"eval": "[changeCount(),fileChanges(project.files,project.folder.files),interrupted]"}],
            "--project", SAMPLE, "--files", self.root / "files")
        self.assertIn("The publication stopped. The disk is full.", result[8]["message"])
        self.assertIn("recoverOk", [c["id"] for c in result[8]["controls"]])
        self.assertEqual([["migrations/0008_schema_update.sql"], ["rows/mission.rows.sql"]], result[9]["value"], "Half of the files are new")
        self.assertEqual(["A publication stopped halfway. Recover it first.", ["migrations/0008_schema_update.sql", "rows/mission.rows.sql"]], result[11]["value"], "A save keeps what Recover needs")
        self.assertIn("recoverOk", [c["id"] for c in result[12]["controls"]], "Publishing again leads to Recover")
        self.assertEqual("The publication is complete.", result[13]["message"])
        self.assertEqual([0, [], None], result[14]["value"])
        files = read_tree(self.root / "files")
        self.assertEqual("PRAGMA user_version=9;\n", files["migrations/0008_schema_update.sql"])
        self.assertIn("'Align the array','dusk',135,", files["rows/mission.rows.sql"])

    def test_a_renamed_table_names_itself_in_its_rows(self):
        """Its rows are the published ones, whose text is known already under the old name."""
        result = self.page([{"eval": """(async()=>{projectFiles();const s=capture();s.schema=Object.fromEntries(Object.entries(s.schema).map(([t,info])=>[t==='audit_log'?'journal':t,info]));
            s.records.journal=s.records.audit_log;delete s.records.audit_log;await applyEdit(s);return [projectFiles()['seeds/journal.rows.sql'],project.files['seeds/audit_log.rows.sql']]})()"""}])
        after, before = result[0]["value"]
        self.assertEqual(before.replace('INTO "audit_log"', 'INTO "journal"'), after)

    def test_a_rehearsal_says_the_same_in_both_editors(self):
        source, work = self.root / "Expedition", self.root / "work"
        shutil.copytree(SAMPLE, source)
        execute("overview", source, work, {})
        scripts = ["PRAGMA user_version=9;", "-- one\nUPDATE region SET name = name;\n/* two */ PRAGMA user_version = 4; -- end", "ALTER TABLE nowhere ADD COLUMN x INTEGER;",
                   "UPDATE region SET name = name; UPDATE region SET nothing = 1;", "BEGIN; UPDATE region SET name = 'x'; COMMIT;", "UPDATE region SET name = 'x';\n-- note\ncommit;", "SAVEPOINT a;",
                   "ATTACH ':memory:' AS other;", "PRAGMA foreign_keys=OFF;", "PRAGMA foreign_key_check; PRAGMA main.user_version=2;", "UPDATE region SET name = 'same';", "SELEC 1;", "DELETE FROM region WHERE id = 'dusk';"]

        def tool(sql):
            try:
                return execute("migration_run", source, work, dict(sql=sql))["after"]["revision"]
            except (ValueError, sqlite3.Error) as exc:
                return str(exc)
        page = self.page([{"eval": f"(async()=>{{const said=[];for(const sql of {json.dumps(scripts)})said.push(await runDB('migration',sql).then(r=>r.after.revision,e=>e.message));return said}})()"}], "--project", SAMPLE)
        self.assertEqual([[sql, tool(sql)] for sql in scripts], [list(pair) for pair in zip(scripts, page[0]["value"])])

    def test_input_survives_files_that_change_on_disk(self):
        """The window comes back and finds other files. Nothing that somebody has typed gets lost, and the click that brought it back counts."""
        look = """window.other=n=>{const f=project.folder.files,p='rows/region.rows.sql';f[p]=f[p].replace(/Frost Basin\\d*/,'Frost Basin'+n)};
            window.back=()=>{window.dispatchEvent(new Event('focus'));return new Promise(ok=>setTimeout(ok,700))};window.regionName=()=>records.region.find(r=>r.id==='frost').name"""
        result = self.page([
            {"eval": look}, {"type": "150", "into": "record:reward"}, {"eval": "(other(1),back().then(()=>[document.querySelector('[data-record=reward]').value,regionName()]))"},
            {"click": "applyRecord"}, {"eval": "back().then(()=>[records.mission[0].reward,regionName()])"},
            {"click": "tab:migration"}, {"eval": "(async()=>{const el=document.getElementById('migrationText');el.focus();el.value='-- mine';el.dispatchEvent(new Event('input'));other(2);await back();return [document.getElementById('migrationText').value,regionName()]})()"},
            {"click": "newTable"}, {"eval": "(other(3),back().then(()=>[document.getElementById('modal').open,regionName()]))"}, {"click": "dismiss"},
            {"eval": "(async()=>{document.activeElement?.blur();other(4);project.folder.read=(read=>async function(){const files=await read.call(this);setTimeout(()=>document.querySelector('.tabs [data-act$=query]').click(),1);return files})(project.folder.read);await back();await new Promise(ok=>setTimeout(ok,500));return [tab,regionName()]})()"}],
            "--project", SAMPLE, "--files", self.root / "files")
        self.assertEqual(["150", "Frost Basin"], result[2]["value"], "The row form")
        self.assertEqual([150, "Frost Basin1"], result[4]["value"], "After the input is applied, the files come in")
        self.assertEqual(["-- mine", "Frost Basin1"], result[6]["value"], "The text of a migration")
        self.assertEqual([True, "Frost Basin1"], result[8]["value"], "An open dialog")
        self.assertEqual(["query", "Frost Basin4"], result[10]["value"], "The tab that was clicked meanwhile")

    def test_a_long_list_of_changes_grows_while_it_is_read(self):
        """The first screen has few cards and no SQL that nobody has opened. Every change comes once, in order, and a revert stays at its place."""
        cards = "[...document.querySelectorAll('#changeList .card h3')].map(h=>h.textContent)"
        result = self.page([
            {"eval": """(async()=>{const s=capture(),one=s.records.region[0];s.records.region=[...s.records.region,...Array.from({length:150},(_,i)=>({...one,id:'r'+String(i).padStart(3,'0'),name:'Region '+i}))];await applyEdit(s);
                project.folder=null;await settle(projectFiles());const n=capture();n.records.region=n.records.region.map(r=>r.id.startsWith('r0')||r.id.startsWith('r1')?{...r,name:r.name+' !'}:r);await applyEdit(n)})()"""},
            {"click": "tab:sync"}, {"eval": f"[{cards}.length,document.querySelectorAll('#changeList pre').length]"},
            {"eval": "(async()=>{const d=document.querySelector('[data-change=\"3\"]');d.open=true;await new Promise(ok=>setTimeout(ok,50));return [...d.querySelectorAll('pre')].map(p=>p.textContent.includes('r003'))})()"},
            {"eval": f"(async()=>{{const el=document.getElementById('changeList');for(let i=0;i<9;i++){{el.scrollTop=el.scrollHeight;await new Promise(ok=>setTimeout(ok,60))}}return [{cards},el.scrollTop>3000]}})()"},
            {"click": "revert:120", "wait": 300}, {"eval": f"[{cards}.length,{cards}.includes('region / r120'),document.getElementById('changeList').scrollTop>3000]"},
            {"click": "tab:data"}, {"click": "tab:sync"}, {"eval": f"{cards}.length"}], "--project", SAMPLE)
        self.assertEqual([40, 0], result[2]["value"])
        self.assertEqual([True, True], result[3]["value"])
        self.assertEqual([[f"region / r{i:03}" for i in range(150)], True], result[4]["value"])
        self.assertEqual([149, False, True], result[6]["value"])
        self.assertEqual(40, result[9]["value"])

    def test_the_build_has_the_number_of_the_tools(self):
        result = self.page([{"click": "build", "wait": 600, "list": True}, {"eval": "built.revision"}, {"click": "build", "wait": 400}, {"click": "tab:sync"}, {"click": "example"}, {"click": "resolve:example:source", "wait": 300},
                            {"click": "build", "list": True}, {"click": "buildPublish", "wait": 400}, {"click": "syncOk", "wait": 900}, {"eval": "built.revision"}], "--project", SAMPLE, "--files", self.root / "files")
        first, second = manifest(read_tree(SAMPLE))["revision"], manifest(read_tree(self.root / "files"))["revision"]
        self.assertEqual([first, second], [result[1]["value"], result[9]["value"]])
        self.assertEqual([f"Built revision {first[:8]}.", f"The catalog is up to date. Revision {first[:8]}.", f"Built revision {second[:8]}."], [result[i]["message"] for i in (0, 2, 8)])
        self.assertIn("buildPublished", [c["id"] for c in result[6]["controls"]])

    def test_filters_and_numbers_are_those_of_the_tools(self):
        """The same rows for every filter, and a whole number of a REAL column shows its fraction in both editors."""
        with closing(sqlite3.connect(self.root / "sizes.db")) as db:
            db.execute("CREATE TABLE size(id INTEGER PRIMARY KEY, weight REAL, count INTEGER, words TEXT)")
            db.executemany("INSERT INTO size VALUES(?,?,?,?)", [(1, 90, 5, "90"), (2, 9.5, 90, "Nine"), (3, None, None, None), (4, -90, 0, ""), (5, 1e20, 2**62, "90.0"), (6, 0, 9, "nine")])
            db.commit()
        source, work = self.root / "sizes", self.root / "work"
        project_from_db(source, dict(database=str(self.root / "sizes.db"), profile="sizes", preview=False))
        cases = [dict(column=c, op=op, value=v) for c in ("", "weight", "count", "words") for op in ("contains", "equals", "greater", "less", "null") for v in ("90", "90.0", "9", "nine", "0", "-90")]
        look = ("(()=>%s.map(c=>{filterColumn=c.column;filterMode=c.op;search=c.op==='null'?'':c.value;drawRows(false);return shown.map(r=>r.id)}))()" % json.dumps(cases))
        result = self.page([{"click": "open:size"}, {"list": True}, {"type": "91", "into": "record:weight"}, {"click": "applyRecord", "list": True}, {"type": "90", "into": "record:weight"}, {"click": "applyRecord"}, {"eval": look}],
                           "--project", source)
        self.assertEqual(["90.0", "9.5"], [row[1] if len(row) == 4 else row[2] for row in result[1]["grids"][0]["rows"][:2]])
        self.assertEqual(["90.0", "91.0"], [next(c["value"] for c in result[at]["controls"] if c["id"] == "record:weight") for at in (1, 3)])
        for case, found in zip(cases, result[6]["value"]):
            wanted = execute("page", source, work, dict(table="size", filter={k: v for k, v in case.items() if v})) if work.exists() else (
                execute("init", source, work, {}), execute("page", source, work, dict(table="size", filter={k: v for k, v in case.items() if v})))[1]
            with self.subTest(case=case):
                self.assertEqual([int(row[0]["value"]) for row in wanted["rows"]], found)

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

    def test_handwritten_files_keep_their_bytes(self):
        source = PLUGIN / "Tests/Host/Database/Expedition"
        result = self.page([{"eval": "[esqlProject.changed(), tables.map(lockedDesign).every(Boolean), lockedTable('wallet'), commandIds]"}, {"type": "125", "into": "record:reward"},
                            {"click": "applyRecord"}, {"click": "tab:sync"}, {"click": "sync", "wait": 300}, {"click": "syncOk", "wait": 300}], "--project", source, "--files", self.root / "files")
        self.assertEqual([[], True, "Created by seeds/world.sql", ["buy_perk", "set_progress"]], result[0]["value"])
        before, after = read_tree(source), read_tree(self.root / "files")
        self.assertEqual(["rows/mission.rows.sql"], [p for p in before if before[p] != after.get(p)])
        self.assertEqual(before["rows/mission.rows.sql"].replace("120", "125"), after["rows/mission.rows.sql"])

    def test_a_change_on_disk_is_merged_value_by_value(self):
        change = """(()=>{const f=project.folder.files,p='rows/mission.rows.sql';
            f[p]=f[p].replace("'Align the array','dusk',110","'Align the arrays','dusk',999").replace("'Scale the ridge'","'Climb the ridge'")})()"""
        shown = "[conflicts.map(c=>[c.table,c.column,...[c.before,c.mine,c.theirs].map(v=>+v.value)]),records.mission.slice(0,2).map(r=>[r.title,r.reward])]"
        result = self.page([{"type": "150", "into": "record:reward"}, {"click": "applyRecord"}, {"eval": change}, {"click": "tab:sync", "wait": 300}, {"eval": shown},
                            {"click": "resolve:0:local"}, {"click": "sync", "wait": 400}, {"click": "syncOk", "wait": 400}, {"eval": "[esqlProject.changed(), historyBack.length]"}], "--project", SAMPLE, "--files", self.root / "files")
        self.assertEqual("1 file changed on disk. Choose a version for 1 conflict in Changes.", result[3]["message"])
        self.assertEqual([[["mission", "reward", 110, 150, 999]], [["Align the arrays", 150], ["Climb the ridge", 320]]], result[4]["value"])
        self.assertEqual([[], 0], result[8]["value"])
        rows = read_tree(self.root / "files")["rows/mission.rows.sql"]
        self.assertIn("'Align the arrays','dusk',150", rows)
        self.assertIn("'Climb the ridge'", rows)

    def test_the_draft_survives_a_reload(self):
        result = self.page([{"type": "151", "into": "record:reward"}, {"click": "applyRecord"}, {"click": "build", "wait": 200}, {"click": "buildPublish", "wait": 200}, {"click": "syncOk", "wait": 600}, {"click": "tab:data"}, {"type": "152", "into": "record:reward"},
                            {"click": "applyRecord"}, {"reload": True}, {"eval": "[records.mission[0].reward, changeCount(), built.records.mission[0].reward, built.revision===revisionOf(project.files)]"},
                            {"click": "tab:sync"}, {"click": "discard"}, {"click": "discardOk"}, {"eval": "[records.mission[0].reward, changeCount()]"}])
        self.assertEqual([152, 1, 151, True], result[9]["value"])
        self.assertEqual([151, 0], result[13]["value"])

    def test_the_build_revision_is_the_one_of_the_tools(self):
        self.assertEqual(manifest(read_tree(SAMPLE))["revision"], self.page([{"eval": "revisionOf(project.files)"}], "--project", SAMPLE)[0]["value"])

    def test_drafts_of_the_old_page_come_back(self):
        older = json.loads((HERE / "older_drafts.json").read_text(encoding="utf-8"))
        store = "".join(f"localStorage.setItem({json.dumps(k)},{json.dumps(json.dumps(v, ensure_ascii=False))});" for k, v in older.items())
        seen = "({files:esqlProject.draft(),policies:Object.keys(policies),items:records.items,mission:records.mission?.find(r=>r.id==='beacon'),pilots:records.pilot?.length,kept:olderDrafts().length})"
        steps = [{"eval": store}]
        for key in ("expedition", "shop", "first"):
            steps += [{"click": "workspace"}, {"click": "older:" + key}, {"click": "olderOk:" + key, "wait": 600}, {"eval": seen}]
        new, shop, first = [r["value"] for r in self.page(steps)[1:] if "value" in r]
        for draft in (new, shop, first):
            build(draft["files"])  # The tools accept every converted project.
            self.assertEqual(3, draft["kept"])
        self.assertEqual((777, 4), (new["mission"]["reward"], new["pilots"]))
        self.assertEqual({"pilot", "progress", "crew_state", "audit_log"}, set(new["policies"]))
        self.assertIn("LIMIT 5", new["files"]["queries/top_five.sql"])
        self.assertEqual([None, 2], [r["price"] for r in shop["items"]])
        self.assertEqual((778, 77), (first["mission"]["reward"], first["mission"]["time_limit_sec"]))

    def test_triggers_on_new_rows_are_judged_as_in_the_tools(self):
        """The chains compare the page with itself, so here the tools say what a row file may set off."""
        files = read_tree(SAMPLE)
        files["profile.json"] = files["profile.json"].replace('"mission",', '"mission",\n        "trail",', 1)
        trail = 'CREATE TABLE trail(nr INTEGER PRIMARY KEY, "update" TEXT) STRICT;\nCREATE TRIGGER watch '
        after = "AFTER INSERT ON mission "
        cases = {name: files | {"schema/trail.sql": trail + trigger + " END;\n"} for name, trigger in {
            "another table": after + 'BEGIN INSERT INTO trail("update") VALUES(new.id);',
            "deletes": after + "BEGIN DELETE FROM trail;",
            "updates its own table": "BEFORE INSERT ON mission BEGIN UPDATE mission SET reward = 1 WHERE id = new.id;",
            "a later statement": after + 'BEGIN SELECT 1; REPLACE INTO "trail"("update") VALUES(new.id);',
            "only looks": after + """BEGIN SELECT RAISE(ABORT, 'update or delete into trail') FROM trail WHERE "update" = new.id;""",
            "its own table": after + "WHEN new.id = 'x' BEGIN INSERT INTO [Mission] SELECT * FROM mission WHERE 0;",
            "not for inserts": 'AFTER UPDATE OF reward ON mission BEGIN INSERT INTO trail("update") VALUES(new.id);',
            "no row file": "AFTER INSERT ON trail BEGIN DELETE FROM trail;",
            "rows arrive alone": after + "WHEN changes() <> 1 AND (SELECT count(*) FROM mission) > 1 BEGIN SELECT RAISE(ABORT, 'joined');"}.items()}
        wanted = {}
        for name, case in cases.items():
            try:
                wanted[name] = bool(build(case))
            except sqlite3.DatabaseError:
                wanted[name] = False
        self.assertEqual([False] * 4 + [True] * 5, list(wanted.values()))
        asked = "(async()=>{const said={};for(const [name,files] of Object.entries(" + json.dumps(cases) + "))said[name]=await readProject(files).then(()=>true,()=>false);return said})()"
        self.assertEqual(wanted, self.page([{"eval": asked}])[0]["value"])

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

    def test_the_work_of_one_edit_does_not_grow_with_the_table(self):
        """Counted, not timed: rows sent to the database, rows in the undo step and bytes in the browser's storage."""
        count = 6000
        steps = [{"eval": "(async()=>{const s=capture(),like=records.mission[0];s.records.mission=[...records.mission,...Array.from({length:%d},(_,i)=>({...like,id:'m'+i,title:'Mission '+i}))];"
                          "await applyEdit(s);publishDialog();await publish();await saving;return values('mission').length})()" % count},
                 {"eval": "{const put=IDBObjectStore.prototype.put;window.wrote=[];IDBObjectStore.prototype.put=function(v){wrote.push(JSON.stringify(v).length);return put.call(this,v)};"
                          "const post=Worker.prototype.postMessage;window.sent=[];Worker.prototype.postMessage=function(v,...r){sent.push([v.mode,JSON.stringify(v.wasm?0:v).length]);return post.call(this,v,...r)}};0"},
                 {"eval": "(async()=>{const full=compiles.full,moved=compiles.moved;for(const at of [4000,4001]){const s=capture(),l=rowsOf(s,'mission');l[at]={...l[at],reward:at};await applyEdit(s);await saving}"
                          "return {full:compiles.full-full,moved:compiles.moved-moved,sent,wrote,steps:historyBack.map(h=>[h.records.mission,Object.values(h.steps).flat().map(x=>x[2].length)]),changes:changeCount()}})()"},
                 {"reload": True}, {"eval": "[changeCount(),values('mission').filter(r=>r.reward===4000||r.reward===4001).length,values('mission').length]"}]
        result = self.page(steps)
        self.assertEqual(count + 16, result[0]["value"])
        said = result[2]["value"]
        self.assertEqual([0, 2, 2], [said["full"], said["moved"], said["changes"]])
        self.assertEqual({"move"}, {mode for mode, _ in said["sent"]})
        self.assertLess(max(size for _, size in said["sent"]), 2000)
        self.assertLess(max(said["wrote"]), 4000)
        self.assertEqual([[None, [1]]] * 2, said["steps"])
        self.assertEqual([2, 2, count + 16], result[4]["value"])

    def test_a_full_browser_says_what_is_at_risk(self):
        edit = "(async()=>{const s=capture(),l=rowsOf(s,'mission');l[0]={...l[0],reward:%d};await applyEdit(s);await saving;return [draftNote,$('modal').innerText.includes('The draft is not saved'),$('modal').open]})()"
        result = self.page([{"eval": "{const put=IDBObjectStore.prototype.put;IDBObjectStore.prototype.put=function(v){if(window.full)throw new DOMException('Full','QuotaExceededError');return put.call(this,v)}};window.full=true"},
                            {"eval": edit % 1}, {"click": "dismiss"}, {"eval": edit % 2}, {"eval": "$('status').innerText.includes('Not saved')"}, {"click": "whyNotSaved"}, {"eval": "window.full=false"},
                            {"click": "saveAgain", "wait": 300}, {"eval": "[draftNote,$('modal').open]"}, {"reload": True}, {"eval": "[changeCount(),values('mission')[0].reward]"}])
        self.assertEqual(["Not saved", True, True], result[1]["value"])
        self.assertEqual("Not saved", result[3]["value"][0])
        self.assertFalse(result[3]["value"][2], "One dialog is enough. The status bar goes on saying it")
        self.assertTrue(result[4]["value"])
        self.assertEqual(["Draft saved in this browser", False], result[8]["value"])
        self.assertEqual([1, 2], result[10]["value"])

    def test_a_draft_that_was_saved_whole_comes_back(self):
        """The page before this one kept all texts of a project in one record."""
        old = ("(async()=>{const s=capture(),l=rowsOf(s,'mission');l[0]={...l[0],reward:4321};s.schema.region.fields.push(col('climate','TEXT'));s.records.region=records.region.map(r=>({...r,climate:null}));"
               "await applyEdit(s);await saving;const files={...project.files},record={key:project.key,id:project.id,title:project.title,files,folder:null,kind:'sample',draft:fileDiff(files,projectFiles()),renamed:renames(),built:null,view:{table:'region'},time:5};"
               "await new Promise((ok,no)=>{const r=indexedDB.deleteDatabase('extended-sql');r.onsuccess=ok;r.onerror=no});"
               "await new Promise((ok,no)=>{const r=indexedDB.open('extended-sql',1);r.onupgradeneeded=()=>r.result.createObjectStore('projects',{keyPath:'key'}).put(record);r.onsuccess=()=>{r.result.close();ok()};r.onerror=no});return Object.keys(record.draft)})()")
        seen = "[changeCount(),values('mission')[0].reward,names('region').includes('climate'),table,Object.keys(stored.rows)]"
        result = self.page([{"eval": old}, {"reload": True}, {"eval": seen}, {"reload": True}, {"eval": seen}])
        self.assertIn("rows/mission.rows.sql", result[0]["value"])
        self.assertEqual([2, 4321, True, "region", ["mission", "region"]], result[2]["value"])
        self.assertEqual(result[2]["value"], result[4]["value"])

    def test_the_shown_query_is_marked_and_a_dialog_starts_in_its_first_field(self):
        marked = "[...document.querySelectorAll('#objects .chosen')].map(e=>e.textContent)"
        steps = [{"click": "open:objective_list"}, {"click": "tab:bp", "wait": 600}, {"eval": marked}, {"click": "tab:query"}, {"eval": marked},
                 {"click": "tab:migration"}, {"click": "newMigration"}, {"eval": "[document.activeElement.id]"}, {"click": "dismiss"},
                 {"click": "menu:File"}, {"click": "export"}, {"eval": "[document.activeElement.dataset.act]"}]
        self.assertEqual([["objective_list"], ["objective_list"], ["migrationName"], ["dismiss"]], [r["value"] for r in self.page(steps) if "value" in r])

    def test_a_warning_leaves_the_control_in_use_in_view(self):
        seen = "(e=>{const a=e.getBoundingClientRect(),b=e.closest('.scroll').getBoundingClientRect();return [!$('bpIssue').hidden,e===document.activeElement,a.top>=b.top&&a.bottom<=b.bottom]})(document.querySelector('[data-bp=\"type:objective_index\"]'))"
        steps = [{"click": "open:objective_list"}, {"click": "tab:bp", "wait": 600}, {"pick": "String", "into": "bp:type:objective_index", "wait": 900}, {"eval": seen}]
        self.assertEqual([True, True, True], self.page(steps, "--size", "1600x960")[-1]["value"])

    def test_a_narrow_toolbar_keeps_the_name_of_the_project_whole(self):
        whole = "(e=>{const width=()=>e.getBoundingClientRect().width,shown=width();e.style.flexShrink=0;return [changeCount(),e.textContent,shown>=width()]})(document.querySelector('#actions .where'))"
        steps = [{"type": "275", "into": "record:reward"}, {"click": "applyRecord", "wait": 300}, {"eval": whole}]
        self.assertEqual([1, "Expedition.db", True], self.page(steps, "--size", "900x800")[-1]["value"])

    def test_a_query_keeps_its_scroll_place_when_a_value_is_typed(self):
        places = "[$('builder').scrollTop>60,$('inspector').querySelector('.scroll').scrollTop>60]"
        steps = [{"click": "open:list_missions", "wait": 800}, {"click": "vqFilter", "wait": 600}, {"click": "vqFilter", "wait": 600}, {"pick": "a.reward", "into": "vq:where:3", "wait": 600},
                 {"pick": "value", "into": "vq:by:3", "wait": 600}, {"eval": "$('builder').scrollTop=$('inspector').querySelector('.scroll').scrollTop=9999;" + places},
                 {"type": "1", "into": "vq:value:3", "wait": 900}, {"eval": places}, {"click": "open:objective_list"}, {"click": "open:list_missions", "wait": 600}, {"eval": places}]
        self.assertEqual([[True, True], [True, True], [False, False]], [r["value"] for r in self.page(steps, "--size", "1280x800") if "value" in r])

    def test_both_count_the_same_relationships(self):
        source = self.root / "Expedition"
        shutil.copytree(SAMPLE, source)
        execute("init", source, self.root / "work.db", {})
        said = execute("relationships", source, self.root / "work.db", {})
        page = self.page([{"eval": "(({rules,graphs,count,problems})=>[rules,graphs,count,problems])(checkRelationships())"}])[0]["value"]
        self.assertEqual([said["rules"], said["graphs"], said["references"], []], page)
        self.assertGreater(said["references"], 30)

    def test_the_side_panels_keep_the_width_that_was_drawn(self):
        width = "['explorer','inspector'].map(x=>Math.round($(x).getBoundingClientRect().width))"
        usual, wide, again, least, back, last = [r["value"] for r in self.page([
            {"eval": width}, {"drag": "grip:left", "by": [90, 0]}, {"drag": "grip:right", "by": [-70, 0]}, {"eval": width}, {"reload": True}, {"eval": width},
            {"drag": "grip:left", "by": [-900, 0]}, {"eval": width}, {"click": "grip:left", "double": True}, {"click": "grip:right", "double": True}, {"eval": width}, {"reload": True}, {"eval": width}]) if "value" in r]
        self.assertEqual([usual[0] + 90, usual[1] + 70], wide)
        self.assertEqual(wide, again)
        self.assertEqual([140, wide[1]], least)
        self.assertEqual([usual, usual], [back, last])

    def test_two_columns_that_point_into_the_other_database(self):
        """SQLite cannot follow such a reference, so the editor checks it, also when the parent loses a row."""
        told = ("(()=>{const s=capture(),told=[];s.schema.progress.links=[{at:9,columns:['pilot_id','mission_id'],table:'mission',target:['title','id']}];"
                "s.records.progress=records.progress.map(r=>({...r,pilot_id:records.mission.find(m=>m.id===r.mission_id).title}));const look=()=>{try{checkReferences(s);told.push('fine')}catch(e){told.push(e.message)}};"
                "look();const used=s.records.progress[0].mission_id;rowsOf(s,'mission').splice(records.mission.findIndex(m=>m.id===used),1);look();return [told,s.records.progress[0]]})()")
        (first, second), row = self.page([{"eval": told}])[0]["value"]
        self.assertEqual("fine", first)
        self.assertTrue(second.startswith("progress.") and second.endswith(row["mission_id"] + ", which does not exist."), second)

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

    def test_rules_publish_the_same_bytes(self):
        """The rules of steps/replication.json, written again with the tools and published by both."""
        steps = json.loads((HERE / "steps/replication.json").read_text(encoding="utf-8"))
        result = self.page(steps, "--project", SAMPLE, "--files", self.root / "files")
        self.assertRegex(result[-1]["message"], r"^Published 4 files\.$")
        source, work = self.root / "Expedition", self.root / "work"
        shutil.copytree(SAMPLE, source)

        def save(table, change):
            path = f"policies/{table}.policy.json"
            rule = json.loads(read_tree(source).get(path, "{}"))
            change(rule)
            execute("file_save", source, work, dict(path=path, text=json.dumps(rule, indent=2, ensure_ascii=False) + "\n"))

        def pilot(rule):
            rule["version"] = 2
            rule["audience"]["kind"] = "everyone"
            rule["columns"].remove("display_name")
            del rule["column_audiences"]["display_name"]
            rule["column_audiences"]["loadout"] = "server_only"  # Its fields wait in the file.
            next(f for f in rule["fields"] if f["path"] == ["stats", "rank"])["audience"] = "everyone"
            rule["branch_limits"].append(dict(column="profile", path=["stats"], type="object", audience="crew"))

        def crew(rule):
            rule["columns"].append("perks")
            rule["column_audiences"]["perks"] = "everyone"
            rule["json_columns"].append("perks")
            rule["fields"].append(dict(column="perks", path=["perks", None, "id"], type="string", audience="crew"))

        execute("init", source, work, {})
        save("pilot", pilot)
        save("crew_state", crew)
        save("progress", lambda rule: rule["audience"].update(kind="crew"))
        save("audit_log", lambda rule: rule.update(
            table="audit_log", version=1, key=["event_id"], columns=["event_id", "action"], audience=dict(kind="owner", owner_column="pilot_id", group_columns={}),
            column_audiences=dict(action="everyone"), json_columns=[], fields=[], branch_limits=[]))
        execute("sync", source, work, dict(expected_revision=execute("preview", source, work, {})["revision"]))
        self.assertEqual(read_tree(source), read_tree(self.root / "files"))

    def test_the_blueprint_tab_publishes_the_same_bytes(self):
        """The contracts of steps/blueprint.json, written again with the tools and published by both."""
        steps = json.loads((HERE / "steps/blueprint.json").read_text(encoding="utf-8"))
        result = self.page(steps, "--project", SAMPLE, "--files", self.root / "files")
        self.assertRegex(result[-1]["message"], r"^Published 3 files\.$")
        source, work = self.root / "Expedition", self.root / "work"
        shutil.copytree(SAMPLE, source)
        design = json.loads(read_tree(source)["queries/list_missions.contract.json"])["visual"]
        columns, filters = ({x["id"]: x for x in design[k]} for k in ("columns", "filters"))
        design.update(node="Mission board", row="FBoardRow", version=2, budget=dict(design.get("budget", {"class": "interaction"}), max_rows=50))
        columns["out_03"].update(member="Reward", type="int32")
        columns["out_04"]["hidden"] = True
        filters["in_01"]["default"] = "bo"
        filters["in_02"].pop("default")
        design["columns"] = [columns[k] for k in ("out_02", "out_01", "out_03", "out_04")]
        texts = read_tree(source)
        execute("init", source, work, {})
        execute("query_save", source, work, dict(id="list_missions", design=design,
                                                 opened={kind: texts["queries/list_missions." + end] for kind, end in (("sql", "sql"), ("contract", "contract.json"))}))
        path = "queries/objective_list.contract.json"
        contract = json.loads(read_tree(source)[path])
        outputs = {x["alias"]: x for x in contract["columns"]}
        contract.update(node="List objectives", budget=dict(contract["budget"], max_rows=40))
        contract["parameters"][0].pop("default")
        outputs["kind"]["member"] = "Goal"
        outputs["target"]["pin"] = "localized"
        outputs["objective_index"]["type"], outputs["required_count"]["type"] = "int64?", "int32?"
        execute("file_save", source, work, dict(path=path, contract=contract))
        execute("sync", source, work, dict(expected_revision=execute("preview", source, work, {})["revision"]))
        self.assertEqual(read_tree(source), read_tree(self.root / "files"))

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
        steps = [{"click": "tab:pie"}, {"click": "pieDiff"}]
        for side, name in (("a", "a.db"), ("b", "b.db")):
            steps += [{"click": "pieOpen:" + side}, {"file": name, "into": "#pieFile", "wait": 600}]
        steps.append({"eval": "Promise.all(pieTables.map(async t=>[t,(await pieWork({table:t.name,limit:99})).detail]))"})
        steps += [{"click": "pieDraft:a", "wait": 600}, {"click": "pieDraft:b", "wait": 600}, {"eval": "[pieTables.length,pieTables.every(pieSame)]"}]
        result = self.page(steps)
        self.assertEqual("B holds Current draft.", result[-2]["message"])
        self.assertEqual([6, True], result[-1]["value"])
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

    def test_a_long_table_has_only_the_visible_rows(self):
        """5,000 rows, a list of parents that is searched in a dialog, and a value of any type."""
        source = self.root / "Long"
        shutil.copytree(SAMPLE, source)
        profile = (source / "profile.json").read_text(encoding="utf-8").replace('"mission",', '"mission",\n        "part",\n        "piece",', 1)
        for path, content in {
                "profile.json": profile, "schema/part.sql": "CREATE TABLE part(id INTEGER PRIMARY KEY, name TEXT NOT NULL) STRICT;\n",
                "columns/part.json": '{"columns":{},"label":"name","table":"part"}\n',
                "schema/piece.sql": "CREATE TABLE piece(id INTEGER PRIMARY KEY, part INTEGER NOT NULL REFERENCES part(id), extra ANY) STRICT;\n",
                "rows/part.rows.sql": "".join(f"INSERT INTO \"part\" (\"id\",\"name\") VALUES ({i},'Part {i * 7 % 5000}');\n" for i in range(5000)),
                "rows/piece.rows.sql": "INSERT INTO \"piece\" (\"id\",\"part\",\"extra\") VALUES (1,4999,5);\n"}.items():
            (source / path).write_bytes(content.encode())
        seen = "[document.querySelectorAll('#grid [data-row]').length,rowNow().name,$('grid').querySelector('.sel')?.dataset.row,$('gridFoot').firstChild.textContent]"
        steps = [{"click": "open:part"}, {"eval": seen}, {"click": "row:3"}, {"key": "End"}, {"eval": seen}, {"type": "part 424", "into": "#gridFind"}, {"eval": seen}, {"click": "clearFilters"},
                 {"click": "sort:name"}, {"click": "row:0"}, {"eval": seen}, {"click": "open:piece"}, {"click": "pick:part"}, {"type": "part 77", "into": "#pickFind"}, {"click": "picked:0"},
                 {"pick": "TEXT", "into": "kind:extra"}, {"type": "five", "into": "record:extra"}, {"click": "applyRecord"}, {"click": "tab:sync"}, {"click": "sync", "wait": 300}, {"click": "syncOk", "wait": 600}]
        values = [r["value"] for r in self.page(steps, "--project", source, "--files", self.root / "files") if "value" in r]
        for drawn, *_ in values:
            self.assertLess(drawn, 120)
        self.assertEqual([["Part 0", "0", "5000 of 5000 rows"], ["Part 4993", "4999", "5000 of 5000 rows"], ["Part 4242", "0", "11 of 5000 rows"], ["Part 0", "0", "5000 of 5000 rows"]],
                         [value[1:] for value in values])
        self.assertIn("VALUES (1,11,'five');", read_tree(self.root / "files")["rows/piece.rows.sql"])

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
        result = self.page([{"eval": "navigator.clipboard.readText()"}, {"click": "tab:query"}, {"click": "copyQuery"}, {"eval": "navigator.clipboard.readText().then(text=>[text,liveSQL().trimEnd()+'\\n'])"}])
        self.assertEqual("", result[0]["value"])
        self.assertEqual("SQL copied.", result[2]["message"])
        copied, shown = result[3]["value"]
        self.assertIn("SELECT", copied)
        self.assertEqual(shown, copied)

    def test_the_driver_reports_what_it_cannot_do(self):
        result = self.page([{"click": "no_such_control"}, {"pick": "nothing", "into": "record:difficulty"}, {"eval": "setTimeout(()=>{throw Error('late')})"},
                            {"click": "undo"}], code=1)
        self.assertIn("No control no_such_control", result[0]["error"])
        self.assertIn("No choice nothing", result[1]["error"])
        self.assertIn("late", result[2]["exceptions"][0])
        self.assertIn("undo is disabled", result[3]["error"])


class Compare(Folder):
    RESULT = [{"step": {"list": True, "shot": "one"}, "message": "Saved", "controls": [
        {"area": "toolbar", "kind": "button", "id": "undo", "label": "Undo", "disabled": True}, {"area": "toolbar", "kind": "button", "id": "redo", "label": "Redo"},
        {"area": "details", "kind": "select", "id": "record:rank", "label": "rank", "value": "Easy", "options": ["Easy", "Hard"]}, {"area": "modal", "kind": "button", "id": "simulate", "label": "Run"}],
        "grids": [{"columns": ["#", "ID"], "rows": [["1", "beacon"], ["2", "relay"]]}],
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
                 ("grid", lambda r: r[0]["grids"][0]["rows"][1].__setitem__(1, "survey")), ("grid", lambda r: r[0]["grids"][0]["rows"].pop()),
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
        left, right = self.root / "left", self.root / "right"
        shutil.copytree(SAMPLE, left)
        shutil.copytree(SAMPLE, right)
        self.assertEqual(0, self.run_compare(files=(left, right))[0])
        path = right / "rows/region.rows.sql"
        path.write_bytes(path.read_bytes().replace(b"\n", b"\r\n"))
        (right / "columns/pilot.json").unlink()
        code, said = self.run_compare(files=(left, right))
        self.assertEqual(1, code)
        self.assertIn("rows/region.rows.sql line 1", said)
        self.assertIn("columns/pilot.json", said)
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
