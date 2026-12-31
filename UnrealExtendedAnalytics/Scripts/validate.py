"""Exercise the production analytics model, journal and SQLite index with a C++20 toolchain."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import sys
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

sys.dont_write_bytecode = True
import verify_recorder
import report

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
    require(plugin["Plugins"] == [{"Name": "UnrealExtendedFoundation", "Enabled": True},
            {"Name": "SQLiteCore", "Enabled": True, "TargetAllowList": ["Editor"]}],
            "SQLiteCore must be Editor only")
    editor = (ROOT / "Source/ExtendedAnalyticsEditor/ExtendedAnalyticsEditor.Build.cs").read_text(encoding="utf-8")
    require("PrivateDependencyModuleNames" in editor and '"SQLiteCore"' in editor, "Check Editor linkage")
    require([(m["Name"], m["Type"]) for m in plugin["Modules"]] ==
            [("ExtendedAnalytics", "Runtime"), ("ExtendedAnalyticsEditor", "Editor")],
            "Check module boundaries")
    rules = (ROOT / "Source/ExtendedAnalytics/ExtendedAnalytics.Build.cs").read_text(encoding="utf-8")
    provider = re.search(r"if\s*\(Target\.bBuildEditor\)\s*\{([^{}]*)\}", rules)
    require(provider and set(re.findall(r'"([^"]+)"', provider[1])) == {"Analytics", "AnalyticsLog"},
            "Keep provider coexistence tests editor-only")
    runtime = rules[:provider.start()] + rules[provider.end():]
    require(set(re.findall(r'"([^"]+)"', runtime)) ==
            {"Core", "CoreUObject", "Engine", "DeveloperSettings", "GameplayTags", "ExtendedFoundation"},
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
    parser.add_argument("--benchmark", action="store_true", help="Also measure a synthetic 100,000-event journal")
    parser.add_argument("--jobs", type=int, default=2, help="Number of simultaneous compiler jobs")
    args = parser.parse_args()
    require(1 <= args.jobs <= 16, "Use 1 to 16 compiler jobs")
    if args.preview:
        sources = [p.absolute() for p in args.preview]
        require(len(sources) <= 16 and all(p.is_file() and p.suffix.lower() == ".jsonl" and
                p.resolve() == p and p.stat().st_nlink == 1 and not report.managed(p) for p in sources),
                "Select 1 to 16 regular JSONL files outside the managed store")
        require(sum(p.stat().st_size for p in sources) <= 32 << 20, "Select at most 32 MiB")
    check_plugin()
    subprocess.run([sys.executable, "-B", ROOT / "Tests/test_host.py"], cwd=ROOT, check=True)
    runtime = ROOT / "Source/ExtendedAnalytics"
    compiler = os.environ.get("CXX", "cl" if os.name == "nt" else "c++")
    msvc = Path(compiler).stem.lower() in ("cl", "clang-cl")
    if msvc:
        require(not args.sanitize, "--sanitize requires a GCC or Clang toolchain on Linux")
        flags = [compiler, "/nologo", "/std:c++20", "/O2", "/EHsc", "/utf-8", "/DEA_INDEX_HOST=1",
                 "/DEA_RECORDER_STANDALONE=1", "/I", MODEL, "/I", runtime / "Private", "/I", runtime / "Public"]
        link = ["winsqlite3.lib", "psapi.lib"]
    else:
        flags = [compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wshadow",
                 "-pedantic", "-fno-rtti", "-fno-exceptions", "-pthread", "-DEA_INDEX_HOST=1",
                 "-DEA_RECORDER_STANDALONE=1", "-I", MODEL, "-I", runtime / "Private", "-I", runtime / "Public"]
        link = ["-l:libsqlite3.so.0" if sys.platform.startswith("linux") else "-lsqlite3"]
        if args.sanitize:
            flags += ["-O1", "-g1", "-fno-omit-frame-pointer", "-fno-sanitize-recover=all", "-fsanitize=address,undefined"]
            link.append("-no-pie")
        else:
            flags.append("-O2")
    with tempfile.TemporaryDirectory(prefix="analytics-tests-") as tmp:
        build = Path(tmp)
        cases = ["ReaderTests", "ImportTests", "Preview", "ReportTests", "RecorderTests", "IndexTests", "StudioTests"]
        model = sorted(MODEL.glob("EA*.cpp")) + [runtime / "Private/Recording/EAJournal.cpp"]
        tests = [ROOT / "Tests" / (name + ".cpp") for name in cases]
        cases.append("StudioReport")
        tests.append(ROOT / "Scripts/StudioReport.cpp")

        def compile_source(path):
            obj = build / (path.stem + (".obj" if msvc else ".o"))
            output = ["/c", path, "/Fo:" + str(obj)] if msvc else ["-c", path, "-o", obj]
            # libstdc++ installs the decimal-comma facet via dynamic_cast. Keep RTTI
            # local to its test translation unit, never the production reader.
            compile_flags = flags
            if not msvc and path == ROOT / "Tests/ReaderTests.cpp":
                compile_flags = [flag for flag in flags if flag != "-fno-rtti"]
            subprocess.run([*compile_flags, *output], cwd=build, check=True)
            return obj

        print("Compiling portable model and tests", flush=True)
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            objects = list(pool.map(compile_source, model + tests))
        for name, obj in zip(cases, objects[len(model):]):
            binary = build / (name + (".exe" if os.name == "nt" else ""))
            output = ["/Fe:" + str(binary)] if msvc else ["-o", binary]
            subprocess.run([*flags, obj, *objects[:len(model)], *link, *output], cwd=build, check=True)
            argv = {"Preview": ["sample", "", SAMPLE], "IndexTests": [build],
                    "RecorderTests": [build / "capture"], "StudioTests": ["--benchmark"] if args.benchmark else []}
            if name == "StudioReport":
                sample = ROOT / "Resources/Samples/Acceptance.jsonl"
                dashboard = report.data(binary, sample, "", ["A", "B"])
                require(dashboard["reports"][0]["events"] == 21, "Reference HTML event count")
                require(dashboard["reports"][0]["tables"][0][4]["windows"] == [0, 1], "Failure drill-down")
                require("+16.7 pp" in dashboard["comparison"]["tables"][5][-1]["detail"], "HTML comparison")
                text = report.render(dashboard)
                require("/*REPORT_DATA*/" not in text and "ea000001-" not in text, "HTML identity filtering")
                require("</script><script" not in report.render({"value": "</script><script"}), "HTML escaping")
                require(report.managed(build / "Saved/UnrealExtendedAnalytics/demo/file.jsonl"), "Journal path guard")
            elif name == "RecorderTests":
                verify_recorder.exercise(binary, build)
            else:
                subprocess.run([binary, *argv.get(name, [])], check=True, cwd=ROOT)
            print(name, "passed", flush=True)
        binary = build / ("Preview.exe" if os.name == "nt" else "Preview")
        if args.preview:
            print("Selected recordings", flush=True)
            result = subprocess.run([binary, "live" if args.live else "sealed", args.legacy_project, *args.preview])
            raise SystemExit(result.returncode)


if __name__ == "__main__":
    main()
