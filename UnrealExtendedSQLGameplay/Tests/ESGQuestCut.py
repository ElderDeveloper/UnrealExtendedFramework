"""Interrupt an isolated quest, furnace or staged upgrade and recover in a second Unreal process."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import time


CASE = "UnrealExtendedSQLGameplay.Quests.ThousandHistories"


def run(editor: Path, project: Path, output: Path, timeout: float, *, furnace=False, upgrade=False):
    case_name = "UnrealExtendedSQLGameplay.Rules.Scheduler.FurnaceSQL" if furnace else CASE
    switch = "ESGFurnaceCut" if furnace else "ESGQuestCut"
    if upgrade:
        if furnace:
            raise ValueError("Use only one interruption mode")
        case_name = "UnrealExtendedSQLGameplay.Rules.UpgradeRecovery"
        switch = "ESGUpgradeCut"
    editor, project, output = editor.resolve(strict=True), project.resolve(strict=True), output.resolve()
    if (project.name != "ESQLProbe.uproject" or not (project.parent / ".esql-acceptance-host").is_file()
            or editor.name.lower() != "unrealeditor-cmd.exe" or not 30 <= timeout <= 1800):
        raise ValueError("Use a prepared ESQLProbe, UnrealEditor-Cmd and a 30 to 1800 second timeout")
    output.mkdir(parents=True, exist_ok=False)
    root = output / "Saved" / switch
    root.mkdir(parents=True)
    snapshots = {}
    for phase in ("write", "read"):
        (root / "arm").write_text(phase, encoding="ascii")
        cmd = [str(editor), str(project), "-unattended", "-nop4", "-nosound", "-nullrhi", "-NoSplash",
               "-NoSteam", "-NoCrashDialog", "-UDPMESSAGING_TRANSPORT_ENABLE=false",
               f"-{switch}={phase}", f"-UserDir={output.as_posix()}",
               f"-ExecCmds=Automation RunTests {case_name};Quit", "-TestExit=Automation Test Queue Empty",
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
                        raise RuntimeError("Missing active database or checkpoint")
                    if upgrade:
                        for name in ("world.db", "mid.db"):
                            image = (root / name).read_bytes()
                            if not image.startswith(b"SQLite format 3\0"):
                                raise RuntimeError("Invalid staged image")
                            snapshots[name] = hashlib.sha256(image).hexdigest()
                        if len(set(snapshots.values())) != 2 or child.poll() is not None:
                            raise RuntimeError("Missing distinct live staged images")
                    child.kill()
                    if child.wait(timeout=20) == 0:
                        raise RuntimeError("Writer exited cleanly before interruption")
                elif child.wait(timeout=timeout) != 0:
                    raise RuntimeError("Recovery failed. See read.log")
            finally:
                if child.poll() is None:
                    child.kill()
                    child.wait(timeout=20)
    report = json.loads((output / "read/index.json").read_bytes())
    case, = report["tests"]
    marker = ("ESGFurnaceCut recovered=1 heated=1 fuel=1 ingots=1" if furnace else
              "ESGQuestCut recovered=1000 runs=3000 matching_receipts=2000")
    if upgrade:
        marker = "ESGUpgradeCut recovered=4 paused=1 paid=1"
    if (report["succeeded"] != 1 or case["fullTestPath"] != case_name or case["state"] != "Success"
            or any(report[k] for k in ("failed", "succeededWithWarnings", "notRun", "inProcess"))
            or sum(entry["event"]["message"] == marker for entry in case["entries"]) != 1):
        raise RuntimeError("Incomplete recovery report")
    proof = dict(passed=True, interrupted_after_commit=True)
    if upgrade:
        if any(hashlib.sha256((root / name).read_bytes()).hexdigest() != digest
               for name, digest in snapshots.items()):
            raise RuntimeError("Recovery modified a closed source image")
        proof.update(interrupted_between_releases=True, source_version=1, staged_version=2,
                     recovered_versions=[1, 2, 3, 4], resumed_once_per_version=True,
                     source_preserved=True, sha256=snapshots)
    elif furnace:
        proof.update(heated=1, fuel=1, ingots=1, blocked_replay=True)
    else:
        proof.update(histories=1000, runs=3000, matching_receipts=2000)
    (output / "Results.json").write_text(json.dumps(proof, indent=2) + "\n", encoding="utf-8")
    return proof


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("editor", "project", "output"):
        parser.add_argument(key, type=Path)
    parser.add_argument("--timeout", default=300, type=float)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--furnace", action="store_true", help="Interrupt a two-lane furnace at a full bag")
    mode.add_argument("--upgrade", action="store_true", help="Interrupt a staged upgrade after v2")
    args = parser.parse_args()
    print(json.dumps(run(args.editor, args.project, args.output, args.timeout,
                         furnace=args.furnace, upgrade=args.upgrade)))
