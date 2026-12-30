"""What one process keeps between requests must never change an answer: random edits against a complete build each time."""
from contextlib import closing, suppress
import json
import os
import random
import shutil
import sqlite3
import sys
import threading
import time
import unittest
from unittest.mock import patch

import esql_cache as cache
from esql_live import Live, possible
from esql_memory import Memory, remembered
from esql_source import build, cell, fork, index_entries, read_tree
from esql_testing import POLICY, Project, project_files
import esql_work


def forgetful():
    """A process that knows nothing yet."""
    return patch.multiple(cache, **{name: Memory(4) for name in ("TREES", "INDEXES", "HELD", "BASES", "LOCALS", "DRAFTS", "LIVES", "SOURCES", "BODIES", "CHANGED")})


class Random(Project):
    def files(self):
        files = project_files()
        files["schema/fan.sql"] = ("CREATE TABLE fan(id TEXT PRIMARY KEY NOT NULL, region TEXT REFERENCES region(name), data TEXT) STRICT;\n"
                                   "CREATE TRIGGER fan_new BEFORE INSERT ON fan WHEN NEW.data = '{\"a\":[]}' AND EXISTS(SELECT 1 FROM region WHERE name = 'New')\n"
                                   "BEGIN SELECT RAISE(ABORT, 'no such fan'); END;\n")
        files["rows/fan.rows.sql"] = "INSERT INTO \"fan\" (\"id\",\"region\",\"data\") VALUES ('f','Dusk','{}');\n"
        files["columns/fan.json"] = '{"table":"fan","columns":{"data":{"type":"json","shape":"object"}}}'
        files["schema/note.sql"] = ("CREATE TABLE note(id TEXT PRIMARY KEY NOT NULL) STRICT;\n"
                                    "CREATE VIEW noted AS SELECT id, length(id) AS size FROM note;\n")
        files["seeds/world.sql"] = "INSERT INTO note SELECT id FROM catalog.region;\n"
        # It has no rows, so its trigger never runs in a build and holds nothing up.
        files["schema/deal.sql"] = ("CREATE TABLE deal(id TEXT PRIMARY KEY NOT NULL) STRICT;\nCREATE TRIGGER deal_once BEFORE INSERT ON deal\n"
                                    "WHEN EXISTS(SELECT 1 FROM crew c JOIN pilot p JOIN log l) BEGIN SELECT RAISE(ABORT, 'held'); END;\n")
        files["profile.json"] = files["profile.json"].replace('"log"\n', '"log",\n        "note",\n        "deal"\n', 1)
        files["profile.json"] = files["profile.json"].replace('"mission"\n', '"mission",\n        "fan"\n', 1)
        files["checks/enough.sql"] = "SELECT id FROM mission WHERE reward = 13;\n"
        files["columns/log.json"] = '{"table":"log","columns":{},"relationships":[{"column":"pilot_id","target":"pilot","optional":true}]}'
        return files

    def edit(self, r):
        """One request that can fail for any of the reasons that a build checks."""
        if r.random() < .15:
            return self.rule(r)
        if r.random() < .15:
            return self.statement(r)
        ids = dict(region=["dusk", "frost", "x"], mission=["beacon", "relay", "survey", "x", "y"], crew=["orion", "zenith", "x"],
                   pilot=["ada", "bo", "x"], log=[1, 2, 3], fan=["f", "x"])
        table = r.choice(["region", "mission", "mission", "crew", "pilot", "progress", "log", "fan"])
        values = dict(
            fan=dict(region=r.choice([None, "Dusk", "Frost", "New"]), data=r.choice([None, "{}", '{"a":[]}', "[]", "{"])),
            region=dict(name=r.choice(["Dusk", "Frost", "New"])),
            mission=dict(title=r.choice(["A", "B\nC"]), region=r.choice(ids["region"]), reward=r.choice([1, 13, -1]), weight=r.choice([None, 1.5, 99.0, -0.0]),
                         level=r.choice(["Easy", "Bad"]), goals=r.choice(["[]", '{"a":1}', "{"])),
            crew=dict(wins=r.randrange(9)), pilot=dict(name="N", crew_id=r.choice([None, *ids["crew"]])),
            progress=dict(stars=r.choice([0, 3, 4])), log=dict(text="T", pilot_id=r.choice([None, *ids["pilot"]])))[table]
        key = dict(pilot_id=r.choice(ids["pilot"]), mission_id=r.choice(ids["mission"])) if table == "progress" else (
            dict(event=r.choice(ids["log"])) if table == "log" else dict(id=r.choice(ids[table])))
        if r.random() < .25:  # A single cell goes past the rules of the design, so only the build can refuse it.
            column = r.choice(sorted(values))
            return "edit", dict(table=table, key=[cell(v) for v in key.values()], column=column, value=cell(values[column]))
        op = r.choice(["insert", "insert", "update", "update", "update", "delete"])
        chosen = {k: values[k] for k in r.sample(sorted(values), r.randint(1, len(values)))}
        if op == "insert":
            chosen = {**values, **key}
        elif op == "update" and r.random() < .4:
            chosen.update({k: r.choice(ids.get(k.removesuffix("_id"), ids.get(table, [1]))) for k in key})
        return "row_apply", dict(table=table, op=op, key=[cell(v) for v in key.values()], values={k: cell(v) for k, v in chosen.items()})

    def statement(self, r):
        """A query, a command or a migration, right or wrong in one of the ways that a build checks."""
        if r.random() < .2:
            path = r.choice(["migrations/0002_more.sql", "migrations/0002_other.sql", "migrations/0003_last.sql"])
            return "file_save", dict(path=path, text=r.choice(["SELECT 1;", "-- nothing", "SELECT", None]))
        write, title = r.random() < .4, r.choice(["rewards", "extra", "extra"])
        path = ("commands/" if write else "queries/") + title
        contract = dict(id=title, version=1, mode="read", cardinality="many", parameters=[dict(id="in_01", name="least", type="int64")],
                        columns=[dict(id="out_01", alias="id", type="text")])
        sql = f"SELECT id FROM {r.choice(['mission', 'mission', 'fan', 'nothing'])} WHERE {r.choice(['1', 'id'])} >= :least;"
        if write:
            contract = dict(id=title, version=1, mode="write", expect_rows=[1], parameters=[dict(id="in_01", name="least", type="int64")])
            sql = f"UPDATE {r.choice(['crew', 'crew', 'mission'])} SET {r.choice(['wins', 'wins', 'reward'])} = :least WHERE id = 'orion';"
        contract.update(r.choice([{}, {}, {}, dict(id="other"), dict(version=0), dict(parameters=[]), dict(budget={"class": "frame"})]))
        texts = r.choice([(sql, json.dumps(contract))] * 6 + [(None, None), (None, None), (sql, None)])
        both = [dict(path=path + end, text=text) for end, text in zip((".sql", ".contract.json"), texts)]
        return "file_save", r.choice([dict(files=both)] * 5 + [both[0], both[1]])

    def rule(self, r):
        """A replication rule, right or wrong in one of the ways that a build checks."""
        table = r.choice(["pilot", "pilot", "pilot", "crew", "region", "nobody"])
        rule = dict(POLICY, version=r.randrange(1, 99))
        if table == "crew":
            rule = dict(table="crew", version=1, key=["id"], columns=["id", "wins"], column_audiences=dict(wins="everyone"), audience=dict(kind="everyone"))
        rule.update(r.choice([{}, {}, {}, dict(version=0), dict(key=["name"]), dict(columns=["id", "bogus"]), dict(table="log"), dict(more=1),
                              dict(audience=dict(kind="owner", owner_column="name"))]))
        text = r.choice([json.dumps(rule)] * 9 + [None, "{", "[]"])
        return "file_save", dict(path=f"policies/{table}.policy.json", text=text)

    def test_random_edits_against_complete_builds(self):
        seed, scale = int(os.environ.get("ESQL_SEED", 20261224)), int(os.environ.get("ESQL_SCALE", 1))
        r = random.Random(seed)
        moved, refused, with_edit = [], set(), 0
        move = Live.move

        def counted(live, files, state):
            result = move(live, files, state)
            moved.append(result is not None)
            return result

        for step in range(300 * scale):
            action, request = self.edit(r) if r.random() < .8 else (r.choice(["undo", "redo", "overview"]), {})
            if action != "overview":
                request["overview"] = {}
            draft = self.work / "drafts/changes.json"
            before = draft.read_bytes() if draft.exists() else None
            answers = []
            for kept in (False, True):
                draft.unlink(missing_ok=True)
                if before is not None:
                    draft.parent.mkdir(exist_ok=True)
                    draft.write_bytes(before)
                try:
                    if kept:
                        with patch.object(Live, "move", counted):
                            reply = self.call(action, **request)
                    else:
                        with forgetful(), patch.object(esql_work, "possible", lambda *_: False):
                            reply = self.call(action, **request)
                    answers.append((reply, draft.read_bytes() if draft.exists() else None))
                    if kept and "overview" in reply:
                        self.assertEqual(reply["overview"], self.call("overview"), "The overview of an edit is the one that a request of its own gets")
                        with_edit += 1
                except (ValueError, sqlite3.Error) as error:
                    answers.append("refused")
                    refused.add(str(error).split(":")[0][:30])
            self.assertEqual(answers[0], answers[1], f"seed {seed} step {step}: {action} {request}")
            if step % 40 == 0:
                self.call("overview")  # Let it keep a build again.
        self.assertGreater(sum(moved), 60 * scale, "Most edits should use the open databases")
        self.assertGreater(with_edit, 60 * scale)
        self.assertGreater(len(refused), 6, "The model should meet many different refusals")
        self.publish()

    def test_random_publications_against_complete_builds(self):
        """The files of a publication from the open databases are those of a compiled one, and its working file holds the same rows."""
        r, compiled, real = random.Random(20261225), [], build
        saved = self.root / "saved"

        def told(folder):
            return {p.relative_to(folder).as_posix(): p.read_bytes() for p in sorted(folder.rglob("*")) if p.is_file()}

        def stored():
            with closing(sqlite3.connect(self.work / "work.db")) as db:
                return sorted(db.iterdump()), db.execute("PRAGMA integrity_check").fetchall()

        for step in range(30):
            for _ in range(r.randint(1, 5)):
                with suppress(ValueError, sqlite3.Error):
                    action, request = self.edit(r)
                    self.call(action, **request)
            shutil.rmtree(saved, ignore_errors=True)
            shutil.copytree(self.root, saved, ignore=shutil.ignore_patterns("saved"))
            with forgetful(), patch.object(esql_work.Session, "canonical", lambda *_: False):
                whole = self.call("sync"), told(self.src), stored()
            for name in ("src", "work"):
                shutil.rmtree(self.root / name)
                shutil.copytree(saved / name, self.root / name)
            with patch.object(esql_work, "build", lambda files: (compiled.append(1), real(files))[1]):
                self.assertEqual((self.call("sync"), told(self.src), stored()), whole, f"step {step}")
        self.assertLess(len(compiled), 6, "Nearly all publications should use the open databases")
        with forgetful():
            self.assertEqual(self.call("overview")["changes"]["total"], 0)

    def test_a_row_file_in_another_form_is_compiled_whole(self):
        path = self.src / "rows/region.rows.sql"
        own = "-- Ours\n" + path.read_text().split("\n", 1)[0].replace(") VALUES (", ")  VALUES  (") + "\n" + path.read_text().split("\n", 1)[1]
        path.write_text(own, newline="\n")
        self.call("sync")
        self.assertEqual(path.read_text(), own, "Rows that nobody changed keep their text")
        self.apply("update", "region", "frost", name="Ice")
        compiled, real = [], build
        with patch.object(esql_work, "build", lambda files: (compiled.append(1), real(files))[1]):
            self.call("sync")
        self.assertEqual(len(compiled), 1)
        self.assertEqual(path.read_text(), "-- Ours\nINSERT INTO \"region\" (\"id\",\"name\") VALUES ('dusk','Dusk');\n"
                                           "INSERT INTO \"region\" (\"id\",\"name\") VALUES ('frost','Ice');\n")

    def test_a_publication_reads_every_file_once_more(self):
        """Some programs give a changed file its old time. Its size can be the same too."""
        path = self.src / "rows/region.rows.sql"
        old = time.time_ns() - 10**10
        os.utime(path, ns=(old, old))
        self.call("overview")
        self.apply("update", "mission", "beacon", reward=5)
        plan = self.call("preview")
        path.write_bytes(path.read_bytes().replace(b"'Frost'", b"'Hills'"))
        os.utime(path, ns=(old, old))
        self.refuse("Tracked source changed during review", "sync", expected_revision=plan["revision"])

    def test_a_refused_edit_leaves_the_open_databases_alone(self):
        self.call("overview")
        self.refuse("Failed check", "row_apply", table="mission", op="update", key=[cell("beacon")], values=dict(reward=cell(13)))
        self.refuse("refers to a missing row", "row_apply", table="mission", op="insert", values=dict(id=cell("z"), title=cell("Z"), region=cell("no")))
        live = cache.LIVES.recall(self.work)
        self.assertEqual(live.db.execute("SELECT id, reward FROM mission").fetchall(), [("beacon", 120), ("relay", 80), ("survey", 200)])
        self.apply("update", "mission", "beacon", reward=14)
        self.assertEqual(live.db.execute("SELECT reward FROM mission WHERE id='beacon'").fetchone(), (14,))
        self.assertIs(cache.LIVES.recall(self.work), live, "The edit compiled everything again")

    def test_a_negative_zero_becomes_what_sqlite_stores(self):
        self.call("overview")
        self.assertEqual(self.apply("update", "mission", "beacon", weight=-0.0)["rows"][0][-1], cell(0.0))

    def test_a_working_file_that_is_behind_the_source_is_not_enough(self):
        view = self.src / "views/board.sql"
        view.write_text("CREATE VIEW board AS SELECT id AS other FROM mission;\n")
        with forgetful():
            reply = self.call("overview")
        self.assertEqual((reply["incoming"], reply["views"][0]["columns"]), (["views/board.sql"], []))
        self.assertIn("changed on disk first: views/board.sql", reply["problem"])
        self.publish()
        self.assertEqual(self.call("overview")["views"][0]["columns"], ["other"])

    def test_a_publication_after_its_review_compiles_nothing_twice(self):
        self.apply("update", "mission", "beacon", weight=2.5)
        plan, compiled, real = self.call("preview"), [], build
        with patch.object(esql_work, "build", lambda files: (compiled.append(1), real(files))[1]):
            self.call("sync", expected_revision=plan["revision"])
            self.assertEqual(compiled, [])
            self.apply("update", "mission", "beacon", weight=3.5)
            rows_file = self.src / "rows/region.rows.sql"
            rows_file.write_bytes(rows_file.read_bytes().replace(b"'Frost'", b"'Arctic'"))
            for _ in range(3):
                self.assertEqual(self.call("changes")["incoming"], ["rows/region.rows.sql"])
            self.assertEqual(len(compiled), 1, "The changed source is compiled once")
            self.call("sync")
            self.assertGreater(len(compiled), 1, "Another draft needs a complete build of its own")
        self.assertEqual(self.row("region", "frost")["name"], "Arctic")

    def test_the_working_file_is_as_good_as_a_build(self):
        self.apply("update", "crew", "orion", wins=1)
        self.publish()
        with forgetful(), patch.object(esql_work, "build", side_effect=AssertionError("compiled everything")):
            view = self.call("overview")
            self.assertEqual((view["problem"], [v["columns"] for v in view["views"]]), ("", [["id", "title", "region"]]))
            self.apply("update", "crew", "orion", wins=2)
            self.refuse("refers to a missing row", "edit", table="mission", key=[cell("beacon")], column="region", value=cell("no"))
            opened = cache.LIVES.recall(self.work)
            moved = opened.move(opened.files, opened.state)
            image, ddl, bundle = moved.image, moved.ddl, moved.bundle
        files = read_tree(self.src)
        built = build(files)
        self.assertEqual({name: data.replace(b"'orion',2", b"'orion',1") for name, data in bundle.items()}, built.bundle)
        self.assertEqual((opened.usage, opened.views, opened.world), (built.usage, built.views, built.world))
        with closing(sqlite3.connect(":memory:")) as mine, closing(sqlite3.connect(":memory:")) as theirs:
            for db, data in ((mine, image), (theirs, built.image)):
                db.execute("ATTACH ':memory:' AS catalog")
                db.deserialize(data, name="catalog")
            for sql in ("SELECT type, name, sql FROM catalog.sqlite_schema ORDER BY 1, 2", "SELECT * FROM mission", "SELECT * FROM board"):
                self.assertEqual(mine.execute(sql).fetchall(), theirs.execute(sql).fetchall(), sql)
            mine.executescript(ddl), theirs.executescript(built.ddl.replace("'orion',1", "'orion',2"))
            for sql in ("SELECT * FROM crew", "SELECT * FROM note", "SELECT * FROM progress"):
                self.assertEqual(mine.execute(sql).fetchall(), theirs.execute(sql).fetchall(), sql)

    def test_open_databases_catch_up_with_many_changes(self):
        """The kept databases stand still while another process edits. They then take several rows of several tables at once."""
        self.call("overview")
        live = cache.LIVES.recall(self.work)
        with forgetful():
            for mission in ("beacon", "relay", "survey"):
                self.apply("update", "mission", mission, reward=7, title=mission)
            self.apply("update", "crew", "orion", id="lyra")
            self.apply("insert", "mission", id="cavern", title="C", region="dusk")
            self.apply("delete", "log", 2)
        with patch.object(esql_work, "build", side_effect=AssertionError("compiled everything")):
            self.call("overview")
        self.assertIs(cache.LIVES.recall(self.work), live)
        for table in ("region", "mission", "fan", "crew", "pilot", "progress", "log"):
            columns = ",".join(self.call("page", table=table)["columns"])
            held = [["" if v is None else str(v) for v in row] for row in live.db.execute(f"SELECT {columns} FROM {table} ORDER BY 1, 2")]
            self.assertEqual(held, self.table(table), table)

    def test_the_overview_of_an_edit_after_another_program_wrote(self):
        self.call("file_save", path="queries/rewards.sql", text="SELECT id, reward FROM catalog.mission WHERE reward > :least ORDER BY id;")
        with closing(sqlite3.connect(self.work / "work.db")) as db:
            db.execute("UPDATE pilot SET name = 'Bobby' WHERE id = 'bo'")
            db.commit()
        self.assertTrue(self.call("overview")["behind"])
        reply = self.call("row_apply", table="mission", op="update", key=[cell("relay")], values=dict(reward=cell(6)), overview={})
        self.assertEqual(reply["overview"], self.call("overview"))
        self.assertFalse(reply["overview"]["behind"], "The saved draft starts from the new state")

    def test_a_query_needs_no_complete_build(self):
        self.call("overview")
        design = dict(id="heads", table="mission", columns=[dict(id="out_01", column="id", alias="id", side="left")])
        sql = self.call("file_read", paths=["queries/rewards.sql"])["files"]["queries/rewards.sql"]
        with patch.object(esql_work, "build", side_effect=AssertionError("compiled everything")):
            self.call("file_save", path="queries/rewards.sql", text=sql.replace("ORDER BY id", "ORDER BY reward, id"))
            with self.assertRaisesRegex(sqlite3.Error, "no such column: nowhere"):
                self.call("file_save", path="queries/rewards.sql", text=sql.replace("reward >=", "nowhere >="))
            self.call("query_save", id="heads", new=True, design=design)
            self.assertEqual({q["id"] for q in self.call("overview")["queries"]}, {"rewards", "heads"})
            with self.assertRaisesRegex(ValueError, "heads differs from its graph"):
                self.call("file_save", path="queries/heads.sql", text="SELECT id FROM mission WHERE 1;")
            self.call("file_save", path="migrations/0001_first.sql", text="SELECT 1;")
            self.call("undo"), self.call("undo")
            self.assertEqual({q["id"] for q in self.call("overview")["queries"]}, {"rewards"})
            with self.assertRaisesRegex(ValueError, "rewards"):  # The usage of the changed text is known.
                self.call("table_drop", table="mission")

    def test_a_rule_needs_no_complete_build(self):
        self.call("overview")
        path = "policies/pilot.policy.json"
        with patch.object(esql_work, "build", side_effect=AssertionError("compiled everything")):
            self.call("file_save", path=path, text=json.dumps(dict(POLICY, version=2)))
            with self.assertRaisesRegex(ValueError, "Give pilot.name an index"):
                self.call("file_save", path=path, text=json.dumps(dict(POLICY, audience=dict(kind="owner", owner_column="name"))))
            self.call("row_apply", table="pilot", op="update", key=[cell("bo")], values=dict(name=cell("Bobby")))
            self.call("file_save", path=path, text=None)
            self.call("undo")
        self.assertEqual(2, json.loads(self.call("policy_data", path=str(self.root / "rows.db"))["policies"]["pilot"])["version"])

    def test_what_needs_a_complete_build(self):
        files = read_tree(self.src)
        state = build(files).state
        self.assertTrue(possible(files, state))
        for change in ({"scripts/a.sql": "UPDATE mission SET reward=1;"}, {"seeds/benchmark.sql": "INSERT INTO crew VALUES('b',1);"},
                       {"profile.json": files["profile.json"].replace('"tracked"', '"sizes":{"world.crew":{"expect":1}},"tracked"')},
                       {"queries/rewards.contract.json": files["queries/rewards.contract.json"].replace('"columns"', '"budget":{"class":"frame",'
                        '"fixtures":[{"least":{"type":"integer","value":"0"}}]},"columns"')}):
            with self.subTest(change=list(change)):
                other = {**files, **change}
                self.assertFalse(possible(other, build(other).state))
        # A trigger only holds up the tables that it meets.
        files["views/t.sql"] = ("CREATE VIEW rich AS SELECT id FROM mission WHERE reward > 1;\nCREATE TRIGGER t AFTER INSERT ON region "
                                "WHEN EXISTS(SELECT 1 FROM rich) BEGIN DELETE FROM region WHERE id='x'; END;\n")
        built = build(files)
        self.assertTrue(possible(files, built.state))
        live = Live.built(files, built, built.state)
        for table, needed in dict(region=True, mission=True, crew=False, log=False).items():
            with self.subTest(table=table):
                after = fork(built.state)
                after["tables"][table]["rows"] = after["tables"][table]["rows"][:-1]
                with suppress(ValueError):  # Some other row still uses it.
                    self.assertEqual(live.move(files, after) is None, needed)
        del files["views/t.sql"]
        files["seeds/world.sql"] = "INSERT INTO crew SELECT id, 1 FROM catalog.region;"
        del files["seeds/crew.rows.sql"], files["seeds/pilot.rows.sql"], files["seeds/progress.rows.sql"], files["seeds/log.rows.sql"]
        built = build(files)
        live = Live.built(files, built, built.state)
        after = fork(built.state)
        after["tables"]["region"]["rows"] = after["tables"]["region"]["rows"][:1]
        after["tables"]["mission"]["rows"] = after["tables"]["mission"]["rows"][:2]
        self.assertIsNone(live.move(files, after), "The script fills crew from region")


class Proof(Project):
    def test_an_unchanged_file_is_read_once_and_a_changed_one_again(self):
        path = self.src / "rows/region.rows.sql"
        old = time.time_ns() - 60 * 10**9
        for file in self.src.rglob("*.*"):
            os.utime(file, ns=(old, old))
        cache.tree(self.src)
        read = []
        source = cache.esql_source.read_source
        with patch("esql_source.read_source", lambda rel, entry: (read.append(rel), source(rel, entry))[1]):
            first = cache.tree(self.src)
            self.assertEqual(read, [])
            text = path.read_bytes().replace(b"'Dusk'", b"'Dawn'")
            path.write_bytes(text)
            os.utime(path, ns=(old + 1000, old + 1000))
            self.assertIn("'Dawn'", cache.tree(self.src)["rows/region.rows.sql"])
            self.assertEqual(read, ["rows/region.rows.sql"])
            # A file from this moment can change again without a new time, so it is read until it is old enough.
            path.write_bytes(text)
            cache.tree(self.src), cache.tree(self.src)
            self.assertEqual(len(read), 3)
            path.unlink()
            self.assertNotIn("rows/region.rows.sql", cache.tree(self.src))
            (self.src / "loose.sql").write_text("ignored")
        self.assertIs(first["profile.json"], cache.tree(self.src)["profile.json"], "An unchanged text should be the same object")

    def test_git_queries_do_not_inherit_the_editor_input_pipe(self):
        import subprocess
        # The editor can stay open while the profile gets its own repository.
        subprocess.run(["git", "-C", str(self.root), "init", "-q"], check=True)
        self.assertEqual(cache.unmerged(self.src), [])
        subprocess.run(["git", "-C", str(self.src), "init", "-q"], check=True)
        with patch("subprocess.run", wraps=subprocess.run) as run:
            self.assertEqual(cache.unmerged(self.src), [])
        self.assertEqual([call.args[0][4] for call in run.call_args_list], ["rev-parse", "ls-files"])
        for call in run.call_args_list:
            self.assertEqual(call.kwargs.get("stdin"), subprocess.DEVNULL)

    def test_an_unresolved_merge_is_seen_at_once(self):
        import subprocess
        git = lambda *args, **kw: subprocess.run(["git", "-C", str(self.src), "-c", "user.name=t", "-c", "user.email=t@t", *args],
                                                 capture_output=True, check=kw.get("check", True), text=True)
        self.assertEqual(cache.unmerged(self.src), [])
        git("init", "-q", "-b", "one")
        git("add", "."), git("commit", "-qm", "a")
        index = self.src / ".git/index"
        old = time.time_ns() - 60 * 10**9
        os.utime(index, ns=(old, old))
        self.assertEqual(cache.unmerged(self.src), [])
        with patch("esql_source.index_entries", side_effect=AssertionError("asked again")):
            self.assertEqual(cache.unmerged(self.src), [])
        path = self.src / "rows/region.rows.sql"
        for branch, name in (("two", "Dawn"), ("one", "Noon")):
            git("checkout", "-q", *(["-b"] if branch == "two" else []), branch)
            path.write_text(path.read_text().replace("'Dusk'", f"'{name}'"))
            git("commit", "-qam", name)
        git("merge", "two", check=False)
        self.assertEqual(len(cache.unmerged(self.src)), 3)
        self.assertEqual(cache.unmerged(self.src), index_entries(self.src))
        os.utime(index, ns=(old + 1000, old + 1000))
        self.assertEqual([len(cache.unmerged(self.src)) for _ in range(2)], [3, 3], "An unresolved index has to be asked every time")
        with self.assertRaisesRegex(ValueError, "Git index stages"):
            self.call("page")
        git("checkout", "--ours", "."), git("add", ".")
        self.assertEqual(cache.unmerged(self.src), [])


class Memories(unittest.TestCase):
    def test_old_and_heavy_entries_go(self):
        memory = Memory(3)
        for number in range(5):
            memory.keep(number, str(number))
            memory.recall(2) if number > 2 else None
        self.assertEqual(list(memory), [3, 4, 2] if memory.recall(2) else [])
        calls = []
        length = remembered(100, 1000)(lambda text: (calls.append(text), len(text))[1])
        self.assertEqual([length("a" * 400), length("b" * 400), length("a" * 400), length("c" * 400), length("a" * 400), length("b" * 400)], [400] * 6)
        self.assertEqual([c[0] for c in calls], ["a", "b", "c", "b"])

    def test_two_threads_can_share_one(self):
        half, wrong = remembered(5)(lambda text: text[: len(text) // 2]), []

        def work(seed):
            r = random.Random(seed)
            try:
                for _ in range(20000):
                    text = str(r.randrange(12)) * 6
                    if half(text) != text[: len(text) // 2]:
                        wrong.append(text)
            except Exception as error:  # A thread would only print it.
                wrong.append(repr(error))

        threads = [threading.Thread(target=work, args=(n,)) for n in range(4)]
        interval = sys.getswitchinterval()
        sys.setswitchinterval(1e-6)
        try:
            [t.start() for t in threads], [t.join() for t in threads]
        finally:
            sys.setswitchinterval(interval)
        self.assertEqual(wrong, [])


if __name__ == "__main__":
    unittest.main()
