"""The drivers around Unreal: what they leave running, what they leave on disk and what they do not run at all."""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

SQL = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SQL / "Tests"))
import Samples

HEARTBEAT = """import os, pathlib, sys, time
beat = pathlib.Path(sys.argv[1])
beat.with_suffix(".pid").write_text(str(os.getpid()))
for number in range(600):
    beat.write_text(str(number))
    time.sleep(0.05)
"""


class Drivers(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-stress-", ignore_cleanup_errors=True)
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()

    @unittest.skipUnless(os.name == "nt", "The drivers run on Windows")
    def test_nothing_keeps_running_after_a_timeout(self):
        # Build.bat and RunUAT.bat run the compiler or the cooker as a child of cmd.exe.
        (self.root / "tool.py").write_text(HEARTBEAT, encoding="utf-8")
        beat = self.root / "beat"
        batch = self.root / "Build.bat"
        batch.write_text(f'@echo off\n"{sys.executable}" "{self.root / "tool.py"}" "{beat}"\n', encoding="utf-8")

        def end():
            pid = beat.with_suffix(".pid")
            if pid.exists():
                subprocess.run(["taskkill", "/F", "/PID", pid.read_text()], capture_output=True)

        self.addCleanup(end)
        with self.assertRaises(subprocess.TimeoutExpired):
            Samples.run([batch], self.root / "Build.log", timeout=6)
        self.assertTrue(beat.exists(), "The tool never started")
        last = beat.read_text()
        time.sleep(1)
        self.assertEqual(beat.read_text(), last, "The tool behind the batch file is still running")

    @unittest.skipUnless(os.name == "nt" and shutil.which("pwsh"), "Needs PowerShell 7 on Windows")
    def test_a_host_prepared_again_has_no_file_the_plugin_dropped(self):
        framework, host = self.root / "framework", self.root / "Host"
        for plugin in ("UnrealExtendedFoundation", "UnrealExtendedSQL"):
            (framework / plugin / "Source/Module").mkdir(parents=True)
            shutil.copy2(SQL.parent / plugin / f"{plugin}.uplugin", framework / plugin)
        # The rest of the plugin that the script needs. A few source files stand for all of them.
        for part in ("Tests/Host", "Tools", "Samples/BlankSQL/Content/SQL/campaign", "Samples/Expedition"):
            shutil.copytree(SQL / part, framework / "UnrealExtendedSQL" / part, ignore=shutil.ignore_patterns("__pycache__"))
        for script in ("PrepareHost.ps1", "BuildExpedition.ps1"):
            shutil.copy2(SQL / "Tests" / script, framework / "UnrealExtendedSQL/Tests")
        module = framework / "UnrealExtendedSQL/Source/Module"
        for name in ("ESQLKept.cpp", "ESQLRenamed.cpp"):
            (module / name).write_text("// Source\n", encoding="utf-8")

        def prepare():
            script = framework / "UnrealExtendedSQL/Tests/PrepareHost.ps1"
            done = subprocess.run(["pwsh", "-NoProfile", "-File", script, "-Destination", host], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stderr[-600:])
            return {p.relative_to(host / "Plugins").as_posix() for p in (host / "Plugins").rglob("*") if p.is_file()}

        def expected():
            return {p.relative_to(framework).as_posix() for plugin in framework.iterdir() for p in plugin.rglob("*") if p.is_file()
                    and (p.relative_to(plugin).parts[0] in (f"{plugin.name}.uplugin", "Source", "Config", "Resources", "Tools")
                         or p.relative_to(plugin).as_posix().startswith("Samples/Expedition/"))}

        self.assertEqual(prepare(), expected())
        (module / "ESQLRenamed.cpp").unlink()
        self.assertEqual(prepare() - expected(), set(), "These files would still be compiled")

    def test_every_test_file_runs_its_tests_when_started_directly(self):
        files = sorted([*(SQL / "Tools").glob("test_*.py"), *(SQL / "Tests").glob("test_*.py")])
        self.assertGreater(len(files), 8)

        def start(path):
            done = subprocess.run([sys.executable, "-B", path, "-k", "no_test_has_this_name"], cwd=path.parent,
                                  capture_output=True, text=True)
            return "Ran 0 tests" in done.stderr

        with ThreadPoolExecutor(4) as pool:
            silent = [path.name for path, ran in zip(files, pool.map(start, files)) if not ran]
        self.assertEqual(silent, [], "python <file> ends with success and runs nothing")


if __name__ == "__main__":
    unittest.main()
