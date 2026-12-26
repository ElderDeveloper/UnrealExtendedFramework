"""Interrupt an isolated Unreal quest writer and verify its saved receipts in a second process."""
import argparse
import json
from pathlib import Path
import subprocess
import time


CASE = "UnrealExtendedSQLGameplay.Quests.ThousandHistories"


def run(editor: Path, project: Path, output: Path, timeout: float):
    editor, project, output = editor.resolve(strict=True), project.resolve(strict=True), output.resolve()
    if (project.name != "ESQLProbe.uproject" or not (project.parent / ".esql-acceptance-host").is_file()
            or editor.name.lower() != "unrealeditor-cmd.exe" or not 30 <= timeout <= 1800):
        raise ValueError("Use a prepared ESQLProbe, UnrealEditor-Cmd and a 30 to 1800 second timeout")
    output.mkdir(parents=True, exist_ok=False)
    root = output / "Saved/ESGQuestCut"
    root.mkdir(parents=True)
    for phase in ("write", "read"):
        (root / "arm").write_text(phase, encoding="ascii")
        cmd = [str(editor), str(project), "-unattended", "-nop4", "-nosound", "-nullrhi", "-NoSplash",
               "-NoSteam", "-NoCrashDialog", "-UDPMESSAGING_TRANSPORT_ENABLE=false",
               f"-ESGQuestCut={phase}", f"-UserDir={output.as_posix()}",
               f"-ExecCmds=Automation RunTests {CASE};Quit", "-TestExit=Automation Test Queue Empty",
               f"-ReportExportPath={output.as_posix()}/{phase}", f"-abslog={output.as_posix()}/{phase}.log"]
        start = time.monotonic()
        with (output / f"{phase}.txt").open("wb") as log, subprocess.Popen(
                cmd, cwd=editor.parent, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                creationflags=subprocess.CREATE_NO_WINDOW) as child:
            try:
                if phase == "write":
                    ready = root / "ready"
                    while not ready.is_file() or ready.stat().st_size < 5:
                        if child.poll() is not None or time.monotonic() - start > timeout:
                            raise RuntimeError("Writer did not reach the committed checkpoint. See write.log")
                        time.sleep(.05)
                    if (ready.read_bytes() != b"ready" or not (root / "world.db").is_file()
                            or child.poll() is not None):
                        raise RuntimeError("Missing active quest database or checkpoint")
                    child.kill()
                    if child.wait(timeout=20) == 0:
                        raise RuntimeError("Writer exited cleanly before interruption")
                elif child.wait(timeout=timeout) != 0:
                    raise RuntimeError("Quest recovery failed. See read.log")
            finally:
                if child.poll() is None:
                    child.kill()
                    child.wait(timeout=20)
    report = json.loads((output / "read/index.json").read_bytes())
    case, = report["tests"]
    marker = "ESGQuestCut recovered=1000 runs=3000 matching_receipts=2000"
    if (report["succeeded"] != 1 or case["fullTestPath"] != CASE or case["state"] != "Success"
            or any(report[k] for k in ("failed", "succeededWithWarnings", "notRun", "inProcess"))
            or sum(entry["event"]["message"] == marker for entry in case["entries"]) != 1):
        raise RuntimeError("Incomplete quest recovery report")
    proof = dict(passed=True, interrupted_after_commit=True, histories=1000, runs=3000, matching_receipts=2000)
    (output / "Results.json").write_text(json.dumps(proof, indent=2) + "\n", encoding="utf-8")
    return proof


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("editor", "project", "output"):
        parser.add_argument(key, type=Path)
    parser.add_argument("--timeout", default=300, type=float)
    args = parser.parse_args()
    print(json.dumps(run(args.editor, args.project, args.output, args.timeout)))
