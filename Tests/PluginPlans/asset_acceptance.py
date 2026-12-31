"""Compare the installed Foundation tools with an isolated copy. Optionally exercise the built editor."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import tracemalloc

from validate import windows_editor_command

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "UnrealExtendedFoundation/Scripts"
FIXTURES = TOOLS / "tests/fixtures"


def exercise(target, editor=None, project=None):
    target.mkdir(exist_ok=False, parents=True)
    result = dict(editor="not run", exitCodes=[])
    with tempfile.TemporaryDirectory() as temp:
        isolated = Path(temp) / "Foundation Only"
        isolated.mkdir()
        for script in TOOLS.glob("ef_asset_*.py"):
            shutil.copy2(script, isolated)
        cases = {"graph": "graph", "profile": "profile", "inventory": "current", "baseline": "baseline", "trace": "runtime"}
        inputs = {key: FIXTURES / (name + ".json") for key, name in cases.items()}
        report = target / "AssetReport.json"
        html = target / "AssetSummary.html"

        def run(directory, expected, files, output, *flags):
            cmd = [sys.executable, "-B", "-E", "-s", str(directory / "ef_asset_report.py"), "--report", str(output), *flags]
            for key, path in files.items():
                cmd.extend(["--" + key, str(path)])
            proc = subprocess.run(cmd, cwd=isolated, text=True, capture_output=True, timeout=90)
            if proc.returncode != expected:
                raise RuntimeError(f"Expected {expected}, got {proc.returncode}. {proc.stderr}")
            result["exitCodes"].append(expected)

        run(TOOLS, 0, inputs, report, "--require-complete", "--fail-on-policy", "--html", str(html))
        standalone = isolated / "Report.json"
        run(isolated, 0, inputs, standalone)
        original = report.read_bytes()
        if original != standalone.read_bytes():
            raise ValueError("Standalone analysis differs")
        data = json.loads(original)
        result["buildId"] = data["context"]["buildId"]
        result["deltaBytes"] = data["comparison"]["summary"]["delta_bytes"]
        if result["deltaBytes"] != 64 * 1024 * 1024 or data["coverage"]["gaps"]:
            raise ValueError("Fixture comparison changed")
        run(isolated, 1, {"graph": inputs["graph"]}, standalone, "--require-complete")
        strict = isolated / "Strict.json"
        strict.write_text(json.dumps(dict(data["context"]["profile"], growthBudget=0)), encoding="utf-8")
        run(isolated, 1, dict(inputs, profile=strict), standalone, "--fail-on-policy")
        run(isolated, 2, dict(inputs, graph=strict), report)
        if report.read_bytes() != original:
            raise ValueError("Invalid input overwrote a complete report")
        if editor:
            # Never write fixture files in the engine or plugin install. Honor the project's Saved-only policy.
            saved = project.parent / "Saved"
            saved.mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(dir=saved) as child:
                work = Path(child)
                cmd = [str(editor), str(project), "-run=EFAssetAudit", "-Unified", "-NullRHI", "-unattended",
                       "-NoSaveConfig", "-RequireComplete", "-FailOnPolicy", f"-Report={work / 'Result.json'}"]
                for key, flag in zip(cases, ("Graph", "Profile", "BuildInventory", "BaselineInventory", "AssetTrace")):
                    path = work / inputs[key].name
                    shutil.copy2(inputs[key], path)
                    cmd.append(f"-{flag}={path}")
                command = windows_editor_command(cmd) if sys.platform == "win32" else cmd
                subprocess.run(command, check=True, timeout=900)
                if json.loads((work / "Result.json").read_bytes()) != data:
                    raise ValueError("Editor and CLI produced different reports")
                result["editor"] = "passed"

    sys.path.insert(0, str(TOOLS))
    try:
        from ef_asset_report import analyze
    finally:
        sys.path.pop(0)
    count = 20000
    names = [f"/Game/Bench/N{i}" for i in range(count)]
    edges = [{"from": name, "to": names[(i + stride) % count], "kind": "Hard"}
             for i, name in enumerate(names) for stride in (1, 5, 41)]
    graph = dict(schema="Extended.AssetGraph.1", roots=[dict(package=names[0], source="Bench")], packages=[],
                 visitedPackages=count, activeSources=["Bench"], edges=edges, gaps=[])
    tracemalloc.start()
    start = time.perf_counter()
    measured = analyze(graph=graph)
    result["scale"] = dict(nodes=len(measured["packages"]), edges=len(measured["edges"]),
                           elapsedSeconds=time.perf_counter() - start, pythonPeakBytes=tracemalloc.get_traced_memory()[1])
    tracemalloc.stop()
    if result["scale"]["nodes"] != count or result["scale"]["edges"] != len(edges) or any(
            row.get("cycle") != 0 for row in measured["packages"]):
        raise ValueError("Cyclic graph coverage changed")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True, help="New artifact directory")
    parser.add_argument("--editor", type=Path)
    parser.add_argument("--project", type=Path)
    args = parser.parse_args()
    if bool(args.editor) != bool(args.project):
        parser.error("Use --editor and --project together")
    dest = args.output.resolve()
    results = exercise(dest, args.editor.resolve() if args.editor else None, args.project.resolve() if args.project else None)
    text = json.dumps(results, indent=2)
    (dest / "Results.json").write_text(text + "\n", encoding="utf-8")
    print(text)
