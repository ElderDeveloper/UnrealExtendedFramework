"""Compile the actual Analytics Studio reader and run the portable tests with GCC or Clang."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / "Source/ExtendedAnalyticsEditor/Private/Model"
SAMPLE = ROOT / "Resources/Samples/TwoSessions.jsonl"


def require(ok, message):
    if not ok:
        raise SystemExit(message)


def check_plugin():
    plugin = json.loads((ROOT / "UnrealExtendedAnalytics.uplugin").read_text(encoding="utf-8"))
    require(plugin["EnabledByDefault"] is False and plugin["IsExperimentalVersion"] is True,
            "Expected an opt-in experimental plugin")
    require(plugin["Plugins"] == [{"Name": "UnrealExtendedFoundation", "Enabled": True}],
            "Unexpected plugin dependencies")
    require([(m["Name"], m["Type"]) for m in plugin["Modules"]] ==
            [("ExtendedAnalytics", "Runtime"), ("ExtendedAnalyticsEditor", "Editor")],
            "Check module boundaries")
    rules = (ROOT / "Source/ExtendedAnalytics/ExtendedAnalytics.Build.cs").read_text(encoding="utf-8")
    require(set(re.findall(r'"([^"]+)"', rules)) == {"Core", "CoreUObject", "Engine", "ExtendedFoundation"},
            "Review the runtime dependency list")
    foundation = ROOT.parent / "UnrealExtendedFoundation/UnrealExtendedFoundation.uplugin"
    if foundation.exists():
        version = json.loads(foundation.read_text(encoding="utf-8-sig"))["VersionName"]
        major, minor, *_ = map(int, version.split("."))
        require(major == 1 and minor >= 10, "Expected Foundation 1.10 or later in the 1.x series")
        print("Foundation descriptor", version, flush=True)
    else:
        print("Sibling Foundation descriptor absent. Running standalone checks only.", flush=True)
    rows = [json.loads(line) for line in SAMPLE.read_bytes().splitlines()]
    require(len(rows) == 11 and all(not row.get("userId") for row in rows), "Review the synthetic sample")
    require(all(isinstance(row["sequence"], str if "schemaVersion" in row else int) for row in rows),
            "Incorrect sequence encoding")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sanitize", action="store_true", help="Use Linux ASan and UBSan")
    parser.add_argument("--preview", nargs="+", type=Path, help="Also print counts for selected .jsonl files")
    parser.add_argument("--legacy-project", default="", help="Project for legacy rows without a project")
    parser.add_argument("--live", action="store_true", help="Defer final unterminated rows in selected files")
    args = parser.parse_args()
    if args.preview:
        require(len(args.preview) <= 16 and all(p.is_file() and p.suffix.lower() == ".jsonl" for p in args.preview),
                "Select 1 to 16 regular JSONL files")
    check_plugin()
    flags = [os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wshadow",
             "-pedantic", "-fno-rtti", "-fno-exceptions", "-I", MODEL]
    link = []
    if args.sanitize:
        flags += ["-O1", "-g", "-fno-omit-frame-pointer", "-fno-sanitize-recover=all", "-fsanitize=address,undefined"]
        link.append("-no-pie")
    else:
        flags.append("-O2")
    with tempfile.TemporaryDirectory(prefix="analytics-tests-") as tmp:
        objects = []
        for source in ("EASessionReader", "EASessionImport"):
            obj = Path(tmp) / (source + ".o")
            subprocess.run([*flags, "-c", MODEL / (source + ".cpp"), "-o", obj], check=True)
            objects.append(obj)
        for name in ("ReaderTests", "ImportTests", "Preview"):
            binary = Path(tmp) / name
            subprocess.run([*flags, ROOT / "Tests" / (name + ".cpp"), *objects, *link, "-o", binary], check=True)
            sample = ["sample", "", SAMPLE] if name == "Preview" else []
            subprocess.run([binary, *sample], check=True)
            print(name, "passed", flush=True)
        if args.preview:
            print("Selected recordings", flush=True)
            result = subprocess.run([binary, "live" if args.live else "sealed", args.legacy_project, *args.preview])
            raise SystemExit(result.returncode)


if __name__ == "__main__":
    main()
