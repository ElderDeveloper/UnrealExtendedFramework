"""Builds and tests the Save plugin in real Unreal versions.

    python UnrealExtendedSave/Scripts/check_engines.py --work D:/Trials/SaveCheck --engine D:/UE_5.6 --engine D:/UE_5.9

For every engine it makes a small project of its own in the work folder, so no game is touched. It builds the
editor, runs the tests UnrealExtendedSave.*, packages a Development game and runs Extended.Save.Check in that too.

The engines go from the oldest to the newest, whatever order they are given in: every run also loads the saves
of the runs before it, and a save only ever moves to a newer Unreal. The reports go to a new folder in
<work>/Results, and summary.txt there has the outcome. Running it again builds only what changed.

Needs Python 3.9 and what Unreal needs to build C++. Runs on Windows.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import time

NAME = "SaveCheck"
PLUGINS = ("UnrealExtendedFoundation", "UnrealExtendedSave")
GENERATED = shutil.ignore_patterns("Binaries", "Intermediate", "Saved", "__pycache__")

TARGET = """using UnrealBuildTool;

public class {name}Target : TargetRules
{{
	public {name}Target(TargetInfo Target) : base(Target)
	{{
		Type = TargetType.{type};
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("SaveCheck");
	}}
}}
"""
PROJECT = {
    f"{NAME}.uproject": json.dumps({
        "FileVersion": 3,
        "Modules": [{"Name": NAME, "Type": "Runtime", "LoadingPhase": "Default"}],
        "Plugins": [{"Name": plugin, "Enabled": True} for plugin in PLUGINS],
    }, indent="\t") + "\n",
    "Config/DefaultEngine.ini": "[/Script/EngineSettings.GameMapsSettings]\n"
                                "GameDefaultMap=/Engine/Maps/Entry\nEditorStartupMap=/Engine/Maps/Entry\n",
    f"Source/{NAME}.Target.cs": TARGET.format(name=NAME, type="Game"),
    f"Source/{NAME}Editor.Target.cs": TARGET.format(name=NAME + "Editor", type="Editor"),
    f"Source/{NAME}/{NAME}.Build.cs": "using UnrealBuildTool;\n\npublic class SaveCheck : ModuleRules\n{\n"
                                      "\tpublic SaveCheck(ReadOnlyTargetRules Target) : base(Target)\n\t{\n"
                                      "\t\tPrivateDependencyModuleNames.AddRange(new[] { \"Core\", \"CoreUObject\", \"Engine\" });\n\t}\n}\n",
    f"Source/{NAME}/{NAME}.cpp": "#include \"Modules/ModuleManager.h\"\n\n"
                                 "IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, SaveCheck, \"SaveCheck\");\n",
}

# What is called what on the machine that builds.
HOSTS = {
    "win32": dict(platform="Win64", build="Build.bat", package="RunUAT.bat", editor="Win64/UnrealEditor-Cmd.exe",
                  game=f"Windows/{NAME}/Binaries/Win64/{NAME}.exe"),
    # Only for the tests of this script.
    "linux": dict(platform="Linux", build="Linux/Build.sh", package="RunUAT.sh", editor="Linux/UnrealEditor-Cmd",
                  game=f"Linux/{NAME}/Binaries/Linux/{NAME}"),
}


class StepFailed(Exception):
    pass


def read_version(engine):
    data = json.loads((engine / "Build" / "Build.version").read_text(encoding="utf-8-sig"))
    return data["MajorVersion"], data["MinorVersion"], data["PatchVersion"]


def write_if_changed(path, text):
    # An untouched file keeps its time, and Unreal does not build it again.
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")


def make_project(repository, folder):
    for name, text in PROJECT.items():
        write_if_changed(folder / name, text)
    (folder / "Content").mkdir(exist_ok=True)
    for plugin in PLUGINS:
        target = folder / "Plugins" / plugin
        # Sources that are gone from the plugin must not stay here. What Unreal built stays.
        for part in ("Source", "Config", "Resources"):
            shutil.rmtree(target / part, ignore_errors=True)
        shutil.copytree(repository / plugin, target, ignore=GENERATED, dirs_exist_ok=True)


def unreal_command_line(command):
    """Unreal reads the raw command line itself and wants the quotes of -Key="a value" behind the equals sign."""
    parts = []
    for item in command:
        key, equals, value = item.partition("=")
        parts.append(f'{key}="{value}"' if item.startswith("-") and equals else subprocess.list2cmdline([item]))
    return " ".join(parts)


def execute(command, log, timeout, is_unreal=False):
    if is_unreal and os.name == "nt":
        command = unreal_command_line(command)
    log.parent.mkdir(parents=True, exist_ok=True)
    with log.open("wb") as stream:
        child = subprocess.Popen(command, stdout=stream, stderr=subprocess.STDOUT, start_new_session=os.name != "nt")
        try:
            code = child.wait(timeout=timeout)
        except (subprocess.TimeoutExpired, KeyboardInterrupt) as error:
            if os.name == "nt":
                subprocess.run(["taskkill", "/T", "/F", "/PID", str(child.pid)], stdout=stream, stderr=subprocess.STDOUT)
            else:
                os.killpg(child.pid, signal.SIGKILL)
            child.wait()
            if isinstance(error, KeyboardInterrupt):
                raise
            raise StepFailed(f"stopped after {timeout} seconds, see {log}") from None
    if code != 0:
        raise StepFailed(f"exit code {code}, see {log}")


def expected_tests(plugin):
    """Use the source snapshot that was built, including the value check outside Tests/."""
    pattern = re.compile(r'IMPLEMENT_SIMPLE_AUTOMATION_TEST\s*\(\s*\w+\s*,\s*"(UnrealExtendedSave\.[\w.]+)"')
    names = []
    for path in (plugin / "Source").rglob("*.cpp"):
        text = re.sub(r"/\*.*?\*/|//[^\n]*", "", path.read_text(encoding="utf-8-sig"), flags=re.S)
        names.extend(pattern.findall(text))
    if "UnrealExtendedSave.Values" not in names or len(names) != len(set(names)):
        raise StepFailed("the source is missing the Values test or contains duplicate test names")
    return set(names)


def read_tests(folder, expected):
    """The tests that passed, and what the others said."""
    report = folder / "index.json"
    if not report.is_file():
        raise StepFailed("the editor wrote no test report")
    passed, failed, seen = 0, [], set()
    data = json.loads(report.read_text(encoding="utf-8-sig"))
    for test in data.get("tests", []):
        name = test.get("fullTestPath")
        if name not in expected or name in seen:
            raise StepFailed(f"unexpected or duplicate test: {name}")
        seen.add(name)
        messages = [entry["event"].get("message", "") for entry in test.get("entries", []) if entry.get("event", {}).get("type") == "Error"]
        if test.get("state") in ("Success", "SuccessWithWarnings") and not test.get("errors") and not messages:
            passed += 1
            continue
        failed.append(f"{test.get('fullTestPath')}: {test.get('state')}. {' | '.join(messages[:3])}")
    if seen != expected:
        raise StepFailed("missing tests: " + ", ".join(sorted(expected - seen)))
    if not failed and any(data.get(k) for k in ("notRun", "inProcess", "failed", "skipped")):
        raise StepFailed("automation summary has unfinished or failed tests")
    if not failed and data.get("succeeded", 0) + data.get("succeededWithWarnings", 0) != passed:
        raise StepFailed("automation summary disagrees with the test results")
    return passed, failed


def read_result(results, version, kind, previous):
    """Verify the result and each snapshot the current engine should have read."""
    sample = f"{'.'.join(map(str, version))}_{kind}"
    report = results / f"Report_{sample}.txt"
    if not report.is_file():
        raise StepFailed(f"the check wrote no {report.name}")
    lines = report.read_text(encoding="utf-8-sig").strip().splitlines()
    if not lines or lines[-1] != "RESULT: PASSED":
        return lines[-1] if lines and lines[-1] == "RESULT: FAILED" else "no valid final result"
    if any(line.startswith("FAILED") for line in lines):
        raise StepFailed(f"{report.name} has failed checks despite its final result")
    for stem in [*previous, sample]:
        path = results / f"{stem}.save"
        if not path.is_file() or not path.stat().st_size:
            raise StepFailed(f"missing or empty sample {path.name}")
        if f"ok      The file of Unreal {stem.replace('_', ' ')}" not in lines:
            raise StepFailed(f"{report.name} did not confirm loading {path.name}")
    previous.append(sample)
    return lines[-1]


def run_engine(engine, version, args, host, results, note, samples):
    label = ".".join(map(str, version))
    folder = args.work / f"{NAME}_{version[0]}.{version[1]}"
    project = folder / f"{NAME}.uproject"
    logs = results / "Logs" / label
    batch = engine / "Build" / "BatchFiles"
    unreal = ["-unattended", "-nop4", "-nosplash", "-NullRHI", "-NoSound", "-NoAnalytics", f"-SaveCheckDir={results}"]
    make_project(args.repository, folder)

    # An installed engine already has UBT. Its own mutex serializes builds of that engine.
    # Use Build.bat for a source checkout that still has to bootstrap UBT.
    ubt = engine / "Binaries/DotNET/UnrealBuildTool/UnrealBuildTool.exe"
    build = ubt if host["platform"] == "Win64" and ubt.is_file() else batch / host["build"]
    execute([str(build), f"{NAME}Editor", host["platform"], "Development", f"-Project={project}",
             "-WaitMutex", "-NoHotReloadFromIDE", f"-Log={logs / 'ubt_editor.log'}"],
            logs / "build_editor.log", args.timeout)
    note(f"{label} editor: built")

    tests = results / "Tests" / label
    editor_failed = False
    try:
        execute([str(engine / "Binaries" / host["editor"]), str(project), "-ExecCmds=Automation RunTests UnrealExtendedSave",
                 "-TestExit=Automation Test Queue Empty", f"-ReportExportPath={tests}", f"-abslog={logs / 'editor.log'}", *unreal],
                logs / "editor_output.log", args.timeout, is_unreal=True)
    except StepFailed:
        # The editor also ends with an error code when a test failed. The report says more.
        if not (tests / "index.json").is_file():
            raise
        editor_failed = True
    passed, failed = read_tests(tests, expected_tests(folder / "Plugins" / "UnrealExtendedSave"))
    note(f"{label} editor: {passed} tests passed, {len(failed)} failed")
    for line in failed:
        note(f"  {line}")
    editor_result = read_result(results, version, "editor", samples)
    note(f"{label} editor: {editor_result}")
    if editor_failed and not failed:
        raise StepFailed("editor exited unsuccessfully after writing the report")
    editor_ok = not failed and editor_result == "RESULT: PASSED"

    if args.skip_packaging:
        return editor_ok
    packaged = folder / "Packaged"
    shutil.rmtree(packaged, ignore_errors=True)
    execute([str(batch / host["package"]), "BuildCookRun", f"-project={project}", f"-platform={host['platform']}", "-clientconfig=Development",
             "-build", "-ubtargs=-WaitMutex", "-cook", "-stage", "-pak", "-archive", f"-archivedirectory={packaged}",
             "-skipbuildeditor", "-nop4", "-unattended", "-utf8output"],
            logs / "package.log", args.timeout)
    note(f"{label} packaged: built")
    execute([str(packaged / host["game"]), "-ExecCmds=Extended.Save.Check, Quit", f"-abslog={logs / 'game.log'}", *unreal],
            logs / "game_output.log", args.timeout, is_unreal=True)
    result = read_result(results, version, "packaged", samples)
    note(f"{label} packaged: {result}")
    return editor_ok and result == "RESULT: PASSED"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--engine", required=True, action="append", type=Path, help="folder of an Unreal version; give it once for each")
    parser.add_argument("--work", required=True, type=Path, help="folder for the projects and results, outside the repository")
    parser.add_argument("--skip-packaging", action="store_true", help="only the editor")
    parser.add_argument("--timeout", type=int, default=7200, help="seconds each step may take")
    args = parser.parse_args(argv)
    args.repository = Path(__file__).resolve().parents[2]
    args.work = args.work.resolve()
    if args.work == args.repository or args.repository in args.work.parents:
        parser.error("--work has to be outside the repository")
    host = HOSTS.get(sys.platform)
    if not host:
        parser.error("this script runs on Windows")

    engines = []
    for path in args.engine:
        engine = path.resolve() / "Engine" if (path / "Engine").is_dir() else path.resolve()
        try:
            engines.append((read_version(engine), engine))
        except (OSError, ValueError, KeyError):
            parser.error(f"no Unreal in {path}")
    engines.sort()

    # A new folder every time: the check reads every save file it finds next to its own.
    results = args.work / "Results" / time.strftime("%Y-%m-%d_%H-%M-%S")
    results.mkdir(parents=True)
    summary = []

    def note(line):
        summary.append(line)
        print(line, flush=True)
        (results / "summary.txt").write_text("\n".join(summary) + "\n", encoding="utf-8")

    succeeded = True
    samples = []
    for version, engine in engines:
        try:
            succeeded &= run_engine(engine, version, args, host, results, note, samples)
        except (StepFailed, OSError, json.JSONDecodeError) as error:
            succeeded = False
            note(f"{'.'.join(map(str, version))}: STOPPED, {error}")
    note("PASSED everywhere" if succeeded else "FAILED, see above")
    print(f"Reports are in {results}")
    return 0 if succeeded else 1


if __name__ == "__main__":
    sys.exit(main())
