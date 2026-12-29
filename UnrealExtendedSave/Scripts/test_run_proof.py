"""Tests run_proof.py without Unreal: a small script plays its tools.

    python -B -m unittest discover -s UnrealExtendedSave/Scripts -v
"""
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

import run_proof

# Plays Build, RunUAT, the editor and the game, and notes what it was asked.
TOOL = r"""
import json, pathlib, sys
tool, args = pathlib.Path(sys.argv[1]), sys.argv[2:]
base = pathlib.Path(__file__).parent
mode = (base / "mode").read_text()
engine = next(p.name for p in tool.parents if p.name.startswith("UE_") or p.name.startswith("SaveProof_"))
minor = engine[-1]
with (base / "calls").open("a") as calls:
    calls.write(json.dumps([engine, tool.stem, *args]) + "\n")
value = lambda key: next(a.split("=", 1)[1] for a in args if a.startswith("-" + key + "="))

def report(kind, result):
    (pathlib.Path(value("ProofDir")) / f"Report_5.{minor}.1_{kind}.txt").write_text("table\n\nRESULT: " + result + "\n")

if tool.stem == "Build":
    sys.exit(6 if mode == "broken build " + minor else 0)
elif tool.stem == "RunUAT":
    game = pathlib.Path(value("archivedirectory")) / GAME
    game.parent.mkdir(parents=True)
    game.write_text("")
elif tool.stem == "UnrealEditor-Cmd":
    folder = pathlib.Path(value("ReportExportPath"))
    folder.mkdir(parents=True)
    tests = [{"fullTestPath": "UnrealExtendedSave.Seal", "state": "Success"}, {"fullTestPath": "UnrealExtendedSave.Proof", "state": "Success"}]
    if mode == "failed test":
        tests[0].update(state="Fail", entries=[{"event": {"type": "Error", "message": "Expected 'x' to be true."}}])
    if mode != "no report":
        (folder / "index.json").write_text(json.dumps({"tests": tests}), encoding="utf-8-sig")
    report("editor", "PASSED with own.")
    sys.exit(255 if mode == "failed test" else 0)
elif tool.stem == "SaveProof":
    if mode != "game crashed":
        report("packaged", "FAILED, no way." if mode == "failed game" else "PASSED with switched.")
"""


class RunProofTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        self.runs = 0
        self.host = run_proof.HOSTS.get(sys.platform, run_proof.HOSTS["linux"])
        (self.base / "tool.py").write_text(TOOL.replace("GAME", repr(self.host["game"])))
        for minor in (6, 8, 9):
            file = self.base / f"UE_5.{minor}" / "Engine" / "Build" / "Build.version"
            file.parent.mkdir(parents=True)
            file.write_text(json.dumps({"MajorVersion": 5, "MinorVersion": minor, "PatchVersion": 1}), encoding="utf-8-sig")

    def run_script(self, mode="", engines=(9, 6), options=()):
        (self.base / "mode").write_text(mode)
        (self.base / "calls").write_text("")
        real = run_proof.subprocess.Popen

        def play(command, **kwargs):
            return real([sys.executable, str(self.base / "tool.py"), *command], **kwargs)

        arguments = ["--work", str(self.base / "Work here"), *options]
        for minor in engines:
            arguments += ["--engine", str(self.base / f"UE_5.{minor}")]
        self.runs += 1
        with patch.object(run_proof.subprocess, "Popen", side_effect=play), patch.object(run_proof, "unreal_command_line", side_effect=list), \
                patch.object(run_proof.time, "strftime", return_value=f"run {self.runs}"), contextlib.redirect_stdout(io.StringIO()):
            code = run_proof.main(arguments)
        self.calls = [json.loads(line) for line in (self.base / "calls").read_text().splitlines()]
        self.results = self.base / "Work here" / "Results" / f"run {self.runs}"
        self.summary = (self.results / "summary.txt").read_text()
        return code

    def test_oldest_engine_first_editor_before_game(self):
        self.assertEqual(self.run_script(), 0)
        self.assertEqual([call[1] for call in self.calls], ["Build", "UnrealEditor-Cmd", "RunUAT", "SaveProof"] * 2)
        self.assertEqual([call[0][-1] for call in self.calls], list("66669999"))
        self.assertEqual(self.summary.splitlines()[-1], "PASSED everywhere")
        self.assertIn("5.9.1 packaged: RESULT: PASSED with switched.", self.summary)
        game = self.calls[3]
        self.assertIn("-ExecCmds=Extended.Save.Proof, Quit", game)
        self.assertIn(f"-ProofDir={self.results}", game)
        self.assertIn("-ExecCmds=Automation RunTests UnrealExtendedSave", self.calls[1])

    def test_failures(self):
        for mode, text in {
            "failed test": "UnrealExtendedSave.Seal: Fail. Expected 'x' to be true.",
            "failed game": "5.6.1 packaged: RESULT: FAILED, no way.",
            "game crashed": "5.6.1: STOPPED, the proof wrote no Report_5.6.1_packaged.txt",
            "no report": "5.6.1: STOPPED, the editor wrote no test report",
            "broken build 6": "5.6.1: STOPPED, exit code 6",
        }.items():
            with self.subTest(mode):
                self.assertEqual(self.run_script(mode), 1)
                self.assertIn(text, self.summary)
                self.assertEqual(self.summary.splitlines()[-1], "FAILED, see above")
        # The newer engine still had its turn.
        self.assertEqual([call[1] for call in self.calls], ["Build", "Build", "UnrealEditor-Cmd", "RunUAT", "SaveProof"])

    def test_editor_only(self):
        self.assertEqual(self.run_script(engines=(8,), options=["--skip-packaging"]), 0)
        self.assertEqual([call[1] for call in self.calls], ["Build", "UnrealEditor-Cmd"])

    def test_project_is_kept_and_follows_the_plugin(self):
        folder = self.base / "Project"
        repository = self.base / "Repository"
        for plugin in run_proof.PLUGINS:
            (repository / plugin / "Source").mkdir(parents=True)
            (repository / plugin / "Source" / "A.cpp").write_text("a")
            (repository / plugin / "Binaries").mkdir()
        run_proof.make_project(repository, folder)
        plugin = folder / "Plugins" / "UnrealExtendedSave"
        self.assertFalse((plugin / "Binaries").exists())
        (plugin / "Binaries").mkdir()
        (plugin / "Source" / "Gone.cpp").write_text("gone")
        project = folder / "SaveProof.uproject"
        before = project.stat().st_mtime_ns
        run_proof.make_project(repository, folder)
        self.assertEqual(project.stat().st_mtime_ns, before)
        self.assertTrue((plugin / "Binaries").exists())
        self.assertFalse((plugin / "Source" / "Gone.cpp").exists())
        self.assertEqual(json.loads(project.read_text())["Plugins"][1]["Name"], "UnrealExtendedSave")

    def test_quotes_stand_behind_the_equals_sign(self):
        self.assertEqual(run_proof.unreal_command_line(["C:/My Engine/Editor.exe", "-ExecCmds=A, B", "-NullRHI"]),
                         '"C:/My Engine/Editor.exe" -ExecCmds="A, B" -NullRHI')

    def test_wrong_folders(self):
        repository = Path(run_proof.__file__).resolve().parents[2]
        for arguments in (["--work", str(repository / "Trial"), "--engine", str(self.base / "UE_5.6")],
                          ["--work", str(self.base / "Work"), "--engine", str(self.base)]):
            with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
                run_proof.main(arguments)
        self.assertFalse((repository / "Trial").exists())


if __name__ == "__main__":
    unittest.main()
