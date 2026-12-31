"""The long-lived tool process: its replies, its end, slow reads beside others, and what it may keep between two requests."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

from esql_publish import lock_file
from esql_source import cell, read_tree
from esql_testing import project_files, write_tree

TOOL = Path(__file__).resolve().with_name("esql.py")
ENDLESS = "WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x + 1 FROM n) SELECT count(*) AS total FROM n;"


class Server:
    def __init__(self, source, work, *wrap):
        self.source, self.work, self.last = str(source), str(work), 0
        self.process = subprocess.Popen([sys.executable, *wrap, "-B", str(TOOL), "serve"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=subprocess.DEVNULL)

    def send(self, action, **request):
        self.last += 1
        self.write(dict(call=self.last, action=action, source=self.source, work=self.work, request=request))
        return self.last

    def write(self, message):
        self.process.stdin.write((message if isinstance(message, str) else json.dumps(message)).encode() + b"\n")
        self.process.stdin.flush()

    def read(self):
        return json.loads(self.process.stdout.readline())

    def call(self, action, **request):
        identity = self.send(action, **request)
        reply = self.read()
        assert reply.pop("call") == identity, reply
        return reply

    def close(self):
        self.process.kill()
        self.process.wait()
        self.process.stdin.close()
        self.process.stdout.close()


class Serve(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-serve-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.src, self.work = write_tree(self.root / "src", project_files()), self.root / "work"
        self.server = Server(self.src, self.work)
        self.addCleanup(self.server.close)

    def single(self, action, source, work, **request):
        (self.root / "request.json").write_text(json.dumps(request))
        run = subprocess.run([sys.executable, "-B", str(TOOL), action, "--source", str(source), "--work", str(work),
                              "--request", str(self.root / "request.json")], capture_output=True)
        return json.loads(run.stdout)

    def test_the_same_replies_as_single_processes(self):
        """Two equal projects, one served and one from the command line. Every reply and every published byte has to agree."""
        other, other_work = shutil.copytree(self.src, self.root / "b/src"), self.root / "b/work"
        design = dict(table="badge", columns=[dict(name="id", type="TEXT")], keys=["id"], references=[])
        steps = [("init", {}), ("overview", {}), ("page", dict(table="mission", search="re", sort=dict(column="reward"))),
                 ("row_apply", dict(table="mission", op="update", key=[cell("beacon")], values=dict(id=cell("lamp"), reward=cell(3)))),
                 ("row_apply", dict(table="mission", op="insert", values=dict(id=cell("x")))), ("page", dict(table="progress")),
                 ("schema_apply", dict(design=design, storage="world")), ("row_apply", dict(table="badge", op="insert", values=dict(id=cell("a")))),
                 ("changes", {}), ("undo", dict(table="badge")), ("overview", {}), ("page", dict(view="board")), ("redo", {}), ("validate", {}),
                 ("query_run", dict(id="rewards", params=dict(least=cell(0)))), ("nothing", {}), ("preview", {}), ("sync", {}), ("overview", {}),
                 ("page", dict(table="mission")), ("undo", {}), ("migration_run", dict(sql="PRAGMA user_version=3;")),
                 ("merge", {}), ("release_info", {}), ("discard", {}), ("merge", {})]
        volatile = ("elapsed_ms", "files")

        def plain(value):
            if isinstance(value, dict):
                return {k: plain(v) for k, v in value.items() if k not in volatile}
            return [plain(v) for v in value] if isinstance(value, list) else value

        for number, (action, request) in enumerate(steps):
            with self.subTest(number=number, action=action):
                served, alone = dict(request), dict(request)
                if action == "schema_apply":
                    served["expected_revision"] = self.server.call("schema_preview", **request)["revision"]
                    alone["expected_revision"] = self.single("schema_preview", other, other_work, **request)["revision"]
                    self.assertEqual(served, alone)
                mine = self.server.call(action, **served)
                if action == "nothing":
                    self.assertIn("Unknown action", mine["error"])
                    continue
                self.assertEqual(plain(mine), plain(self.single(action, other, other_work, **alone)))
        self.assertEqual(read_tree(self.src), read_tree(other))
        self.assertEqual((self.work / "base/state.json").read_bytes(), (other_work / "base/state.json").read_bytes())

    def test_changes_by_others_are_seen_at_once(self):
        self.server.call("init")
        rows = self.src / "rows/region.rows.sql"
        for name in ("Dawn", "Noon", "Rain"):  # The same length, within the same second.
            rows.write_bytes(rows.read_bytes().replace(b"'Dusk'", b"'%s'" % name.encode()).replace(b"'Dawn'", b"'%s'" % name.encode())
                             .replace(b"'Noon'", b"'%s'" % name.encode()))
            self.assertTrue(self.server.call("sync")["ok"])
            self.assertEqual(self.server.call("page", table="region")["rows"][0][1], cell(name))
        single = self.single("row_apply", self.src, self.work, table="region", op="update", key=[cell("dusk")], values=dict(name=cell("Snow")))
        self.assertTrue(single["ok"])
        self.assertEqual(self.server.call("page", table="region")["rows"][0][1], cell("Snow"), "Another process changed the draft")
        rows.write_bytes(b"<<<<<<< a\n" + rows.read_bytes())
        self.assertIn("conflict markers", self.server.call("page")["error"])

    def test_nothing_is_locked_between_requests(self):
        self.server.call("overview")
        for path in (self.work / "work.db", self.work / ".lock", self.work / "base/state.json"):
            with lock_file(path):
                pass
        with lock_file(self.work / "work.db"):
            self.assertIn("Busy", self.server.call("page")["error"])
        self.assertTrue(self.server.call("page")["ok"])
        shutil.rmtree(self.work)
        self.assertIn("Retained base is missing", self.server.call("page")["error"])

    def test_nonsense_does_not_end_it(self):
        for line in ("nonsense", "[]", "{}", '{"call":7}', '{"call":8,"action":"build","source":".","work":".","request":{}}',
                     '{"call":9,"action":"page","source":".","work":".","request":[]}'):
            self.server.write(line)
            self.assertFalse(self.server.read()["ok"], line)
        self.assertTrue(self.server.call("init")["ok"])

    def slow_query(self):
        contract = dict(id="slow", version=1, mode="read", cardinality="many", parameters=[], columns=[dict(id="a", alias="total", type="int64")])
        files = [dict(path="queries/slow.sql", text=ENDLESS), dict(path="queries/slow.contract.json", text=json.dumps(contract))]
        self.assertTrue(self.server.call("init")["ok"])
        self.assertTrue(self.server.call("file_save", files=files)["ok"])
        # The step limit would end this query after a million steps. Here it has to run until somebody stops it.
        profile = json.loads((self.src / "profile.json").read_text())
        profile["budgets"] = dict(read_steps=2**31 - 1)
        self.server.call("sync")
        (self.src / "profile.json").write_text(json.dumps(profile))
        self.server.call("sync")
        return self.server.send("query_run", id="slow")

    def test_the_query_page_in_the_background(self):
        """A run and a cost check work in their own thread, after an edit too, when the kept databases have moved on."""
        self.server.call("init")
        design = dict(id="rich", table="mission", columns=[dict(id="out_01", column="id", alias="id")], filters=[dict(id="in_01", column="reward", op=">", value=cell(100))])
        for wanted in (["beacon", "survey"], ["beacon", "relay", "survey"]):
            run = self.server.call("query_preview", design=design)
            self.assertEqual(wanted, sorted(row[0]["value"] for row in run["rows"]), run)
            self.assertEqual(["It reads every row of mission."], self.server.call("query_cost", design=design)["problems"])
            self.assertTrue(self.server.call("row_apply", table="mission", op="update", key=[cell("relay")], values=dict(reward=cell(300)))["ok"])
        command = dict(id="win", version=1, mode="write", parameters=[], expect_rows=[2])
        run = self.server.call("query_preview", sql="UPDATE crew SET wins = wins + 1", contract=command)
        self.assertEqual([2], run.get("affected"), run)

    def test_a_number_as_unreal_writes_it(self):
        """Unreal writes 17 digits. The contract holds the short number again."""
        self.server.call("init")
        contract = '{"parameters":[{"id":"in_01","name":"least","type":"double","default":0.10000000000000001}],"columns":[]}'
        self.server.write('{"call":2,"action":"query_save","source":%s,"work":%s,"request":{"id":"heavy","new":true,"sql":%s,"contract":%s}}' % (
            json.dumps(str(self.src)), json.dumps(str(self.work)), json.dumps("SELECT id FROM mission WHERE weight > :least"), contract))
        self.assertEqual("heavy", self.server.read().get("saved"))
        self.server.last = 2
        files = self.server.call("file_read", paths=["queries/heavy.contract.json"])["files"]
        self.assertIn('"default": 0.1\n', files["queries/heavy.contract.json"])

    def test_a_slow_read_runs_beside_others_and_can_be_cancelled(self):
        slow = self.slow_query()
        page = self.server.send("page", table="crew")
        self.assertEqual(self.server.read()["call"], page, "The page waited for the query")
        self.assertTrue(self.single("page", self.src, self.work)["ok"], "The query still holds the workspace")
        self.server.write(dict(cancel=slow))
        reply = self.server.read()
        self.assertEqual((reply["call"], reply["error"]), (slow, "Cancelled"))
        self.assertTrue(self.server.call("page")["ok"])
        self.server.write(dict(cancel=slow))  # Too late is not an error.
        self.server.write(dict(cancel=self.server.last + 1))
        self.server.send("query_run", id="slow")
        self.assertEqual(self.server.read()["error"], "Cancelled", "A cancel can overtake its own request")

    def ends(self, seconds=10):
        self.server.process.stdin.close()
        self.server.process.wait(seconds)

    def test_it_ends_with_its_caller(self):
        self.server.call("overview")
        self.ends()
        self.assertEqual(self.server.process.returncode, 0)

    def test_a_slow_read_or_a_stuck_script_does_not_outlive_its_caller(self):
        self.slow_query()
        self.ends()
        write_tree(self.src, {"scripts/stuck.sql": "INSERT INTO region SELECT id || 'x', name || 'x' FROM region WHERE (" + ENDLESS[:-1] + ") > 0;"})
        self.server = Server(self.src, self.root / "other")
        self.addCleanup(self.server.close)
        self.server.send("init")
        time.sleep(1.5)
        self.assertIsNone(self.server.process.poll())
        self.ends()

    def test_a_request_that_starts_after_its_caller_left(self):
        other = write_tree(self.root / "stuck", {**project_files(), "scripts/stuck.sql":
                           "INSERT INTO region SELECT id || 'x', name || 'x' FROM region WHERE (" + ENDLESS[:-1] + ") > 0;"})
        self.server.call("init")
        self.server.call("row_apply", table="crew", op="update", key=[cell("orion")], values=dict(wins=cell(77)))
        self.server.send("sync")  # The end of the input arrives while this one runs, and the next one still waits.
        self.server.write(dict(call=99, action="init", source=str(other), work=str(self.root / "late"), request={}))
        self.ends()
        self.assertIn("'orion',77", (self.src / "seeds/crew.rows.sql").read_text())

    def test_a_publication_is_finished_first(self):
        self.server.call("init")
        self.server.call("row_apply", table="crew", op="update", key=[cell("orion")], values=dict(wins=cell(77)))
        self.server.send("sync")
        time.sleep(0.02)
        self.ends()
        self.assertIn("'orion',77", (self.src / "seeds/crew.rows.sql").read_text())
        self.assertFalse((self.work / "recovery.json").exists())

    def test_it_ends_when_its_caller_is_killed(self):
        script = ("import subprocess, sys; p = subprocess.Popen([sys.executable, '-B', sys.argv[1], 'serve'], stdin=subprocess.PIPE); "
                  "print(p.pid, flush=True); p.wait()")
        parent = subprocess.Popen([sys.executable, "-c", script, str(TOOL)], stdout=subprocess.PIPE)
        self.addCleanup(parent.stdout.close)
        child = int(parent.stdout.readline())
        time.sleep(0.5)
        parent.kill()
        parent.wait()
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline and alive(child):
            time.sleep(0.05)
        self.assertFalse(alive(child), "A tool process is left over")


def alive(pid):
    if os.name != "nt":
        # A container's PID 1 can leave a dead orphan in /proc until it reaps it.
        try:
            return Path(f"/proc/{pid}/stat").read_bytes().rsplit(b") ", 1)[1].split()[0] != b"Z"
        except FileNotFoundError:
            return False
    import ctypes
    handle = ctypes.windll.kernel32.OpenProcess(0x00100000, False, pid)
    if not handle:
        return False
    try:
        return ctypes.windll.kernel32.WaitForSingleObject(handle, 0) != 0
    finally:
        ctypes.windll.kernel32.CloseHandle(handle)


if __name__ == "__main__":
    unittest.main()
