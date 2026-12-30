#!/usr/bin/env python3
# Copyright Moon Punch Games. All Rights Reserved.
"""Prepare fresh Analytics Studio on/off hosts. Only --run launches UE 5.8 on Win64."""
from __future__ import annotations

import argparse
import json
import platform
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FOUNDATION = "UnrealExtendedFoundation"
ANALYTICS = "UnrealExtendedAnalytics"
TARGET = "AnalyticsTrial"
CONFIGURATIONS = ("Development", "Shipping")
MATRIX = ("1.9.0", "1.10.0", "1.11.0", "1.12.0")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read_json(path):
    value = json.loads(path.read_text(encoding="utf-8-sig"))
    require(isinstance(value, dict), "Expected a JSON object")
    return value


def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("x", encoding="utf-8", newline="\n") as output:
        output.write(text)


def foundation_version(folder):
    descriptor = read_json(folder / (FOUNDATION + ".uplugin"))
    version = descriptor.get("VersionName")
    require(version in MATRIX, "Use an unmodified Foundation checkout from " + ", ".join(MATRIX))
    header = (folder / "Source/ExtendedFoundation/Public/EFFoundationVersion.h").read_text(encoding="utf-8-sig")
    for name, number in zip(("MAJOR", "MINOR", "PATCH"), version.split(".")):
        definitions = re.findall(rf"(?m)^[ \t]*#define[ \t]+EF_FOUNDATION_VERSION_{name}[ \t]+([0-9]+)\b", header)
        require(definitions == [number], "Foundation descriptor and header disagree")
    return version


def expected_tests(folder):
    """Only static tests explicitly tagged for commandlets belong in the unattended list."""
    names = set()
    pattern = re.compile(
        r'IMPLEMENT_(?:SIMPLE|CUSTOM_SIMPLE)_AUTOMATION_TEST\s*\(\s*\w+\s*,\s*'
        r'"(UnrealExtendedAnalytics\.[A-Za-z0-9_.]+)"\s*,([^)]*)\)', re.S)
    for path in sorted((folder / "Source").rglob("*.cpp")):
        text = path.read_text(encoding="utf-8-sig")
        text = re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.S)
        for name, flags in pattern.findall(text):
            if "EAutomationTestFlags::CommandletContext" in flags:
                require(name not in names, "Duplicate unattended automation test")
                names.add(name)
    require(names, "No commandlet-compatible Analytics Studio tests discovered")
    return sorted(names)


def verify_report(index, expected):
    doc = read_json(index)
    tests = doc.get("tests")
    require(isinstance(tests, list) and tests, "Automation report contains no results")
    require(not any(doc.get(key) for key in ("failed", "notRun", "skipped", "inProcess")),
            "Automation report contains failed or unfinished tests")
    seen = set()
    for entry in tests:
        require(isinstance(entry, dict), "Malformed automation result")
        name = entry.get("fullTestPath")
        require(isinstance(name, str) and name in expected, "Unexpected automation test in isolated report")
        require(name not in seen, "Duplicate result for " + name)
        require(entry.get("state") == "Success" and not entry.get("errors"), "Unsuccessful test " + name)
        seen.add(name)
    missing = set(expected) - seen
    require(not missing, "Missing automation tests " + ", ".join(sorted(missing)))
    return len(seen)


def copy_plugin(source, name, plugins):
    # Copy only build inputs and resources. Do not follow directory links into another checkout.
    destination = plugins / name
    destination.mkdir(parents=True)
    descriptor = source / (name + ".uplugin")
    require(not descriptor.is_symlink(), "Plugin descriptors must be regular files")
    shutil.copyfile(descriptor, destination / descriptor.name)
    for part in ("Source", "Config", "Resources"):
        item = source / part
        if part != "Source" and not item.exists():
            continue
        require(item.is_dir() and not item.is_symlink() and
                all(not child.is_symlink() for child in item.rglob("*")), "Expected a self-contained plugin tree")
        shutil.copytree(item, destination / part, ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))


def stage_project(folder, enabled, foundation, analytics):
    plugins = folder / "Plugins"
    copy_plugin(foundation, FOUNDATION, plugins)
    copy_plugin(analytics, ANALYTICS, plugins)
    project = folder / (TARGET + ".uproject")
    write(project, json.dumps({
        "FileVersion": 3, "EngineAssociation": "5.8", "DisableEnginePluginsByDefault": True,
        "Modules": [{"Name": TARGET, "Type": "Runtime", "LoadingPhase": "Default"}],
        "Plugins": [{"Name": FOUNDATION, "Enabled": True}, {"Name": ANALYTICS, "Enabled": enabled}]
    }, indent=2))
    for suffix, target_type in (("", "Game"), ("Editor", "Editor")):
        name = TARGET + suffix
        write(folder / "Source" / (name + ".Target.cs"), f'''using UnrealBuildTool;
public class {name}Target : TargetRules
{{
    public {name}Target(TargetInfo Target) : base(Target)
    {{
        Type = TargetType.{target_type};
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        ExtraModuleNames.Add("{TARGET}");
    }}
}}
''')
    module = folder / "Source" / TARGET
    write(module / (TARGET + ".Build.cs"), '''using UnrealBuildTool;
public class AnalyticsTrial : ModuleRules
{
    public AnalyticsTrial(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
    }
}
''')
    write(module / (TARGET + ".cpp"), '''#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, AnalyticsTrial, "AnalyticsTrial");
''')
    write(folder / "Config/DefaultEngine.ini", '''[/Script/EngineSettings.GameMapsSettings]
GameDefaultMap=/Engine/Maps/Entry
EditorStartupMap=/Engine/Maps/Entry
''')
    game = '''[/Script/ExtendedFoundation.EFAnalyticsSettings]
bEnabled=True
bRequireConsent=True
bRememberConsent=False
bLogSink=False
bFileSink=False
HttpEndpoint=
bPersistUnsentHttpBatches=False
!ForwardedMessageChannels=ClearArray
!DisabledSinks=ClearArray
+DisabledSinks=Log
+DisabledSinks=File
+DisabledSinks=Http
+DisabledSinks=PlayFab
+DisabledSinks=Firebase
+DisabledSinks=MetaAppEvents
'''
    if enabled:
        game += '''
[/Script/ExtendedAnalytics.EAStudioSettings]
bEnableLocalRecording=True
ProjectId=analytics-trial
BuildLabel=host-58
EnvironmentLabel=QA
'''
    write(folder / "Config/DefaultGame.ini", game)
    (folder / "Content").mkdir()
    return project


def prepare(directory, foundation, analytics=ROOT):
    target = directory.resolve()
    require(not directory.is_symlink() and not target.exists(), "Choose a new, unused destination")
    for source in (foundation, analytics):
        require(source.resolve() not in target.parents, "Place hosts outside both plugin trees")
    version = foundation_version(foundation)
    tests = expected_tests(analytics)
    descriptor = read_json(analytics / (ANALYTICS + ".uplugin"))
    plugins = {item["Name"]: item for item in descriptor["Plugins"]}
    require(set(plugins) == {FOUNDATION, "SQLiteCore"} and plugins[FOUNDATION].get("Enabled") is True and
            plugins["SQLiteCore"].get("Enabled") is True and plugins["SQLiteCore"].get("TargetAllowList") == ["Editor"],
            "Check Foundation and editor-only SQLiteCore plugin references")
    target.mkdir(parents=True, exist_ok=False)
    projects = {state: stage_project(target / state, state == "Enabled", foundation, analytics)
                for state in ("Disabled", "Enabled")}
    return projects, version, tests


def commands(engine, projects, tests, report):
    # Use executable entry points directly and restrict the only arguments embedded in ExecCmds.
    require(tests and all(re.fullmatch(r"UnrealExtendedAnalytics\.[A-Za-z0-9_.]+", name) for name in tests),
            "Unsafe automation filter")
    binaries = engine / "Engine/Binaries"
    tool = binaries / "DotNET/UnrealBuildTool/UnrealBuildTool.exe"
    editor = binaries / "Win64/UnrealEditor-Cmd.exe"
    result = []
    for project in projects.values():
        for suffix, configuration in (("Editor", "Development"), ("", "Development"), ("", "Shipping")):
            result.append([str(tool), TARGET + suffix, "Win64", configuration, "-Project=" + str(project),
                           "-WaitMutex", "-NoHotReload"])
    result.append([str(editor), str(projects["Enabled"]), "-unattended", "-NullRHI",
                   "-NoSplash", "-ExecCmds=Automation RunTest " + "+".join(tests) + ";Quit",
                   "-ReportExportPath=" + str(report)])
    return result


def receipt_evidence(path, configuration):
    receipt = read_json(path)
    require(receipt.get("TargetName") == TARGET and receipt.get("Platform") == "Win64" and
            receipt.get("Configuration") == configuration, "Wrong game receipt target, platform or configuration")
    products = receipt.get("BuildProducts")
    dependencies = receipt.get("RuntimeDependencies")
    require(isinstance(products, list) and isinstance(dependencies, list) and
            any(isinstance(p, dict) and p.get("Type") == "Executable" and p.get("Path") for p in products),
            "Missing executable or runtime dependency evidence")
    values = []
    for item in products + dependencies:
        require(isinstance(item, dict) and isinstance(item.get("Path"), str), "Malformed receipt entry")
        values.append(item["Path"].replace("\\", "/").lower())
    for prop in receipt.get("AdditionalProperties", []):
        require(isinstance(prop, dict), "Malformed receipt property")
        for field in ("Name", "Value"):
            if isinstance(prop.get(field), str):
                values.append(prop[field].replace("\\", "/").lower())
    for key in ("Plugins", "EnabledPlugins", "Modules"):
        entries = receipt.get(key, [])
        if isinstance(entries, dict):
            values.extend(name.lower() for name, enabled in entries.items() if enabled)
        elif isinstance(entries, list):
            for entry in entries:
                if isinstance(entry, str):
                    values.append(entry.lower())
                elif isinstance(entry, dict) and entry.get("Enabled", True):
                    values.append(str(entry.get("Name", "")).lower())
    return values


def compare_receipts(disabled, enabled, configuration):
    baseline = receipt_evidence(disabled, configuration)
    candidate = receipt_evidence(enabled, configuration)
    def mentions(items, marker):
        return any(marker in value for value in items)
    require(not mentions(baseline, "extendedanalytics"), "Disabled game receipt still references Analytics Studio")
    require(mentions(candidate, "extendedanalytics"), "Enabled receipt lacks Analytics Studio evidence. Inspect link inputs.")
    for marker in ("extendedanalyticseditor", "/resources/samples/", "acceptance.jsonl", "twosessions.jsonl", "funnel.jsonl"):
        require(not mentions(candidate, marker), "Editor or sample resource in game receipt")
    for marker in ("sqlite", "gameanalytics", "firebaseanalytics", "fbsdk", "metaappevents", "playfab", "analyticsuploader"):
        existing = {item.rsplit("/", 1)[-1] for item in baseline if marker in item}
        added = {item.rsplit("/", 1)[-1] for item in candidate if marker in item} - existing
        require(not added, "New runtime dependency requires review: " + marker)
    return {"configuration": configuration, "disabledReferences": len(baseline), "enabledReferences": len(candidate),
            "baselineSQLite": mentions(baseline, "sqlite")}


def find_receipt(project, configuration):
    paths = []
    for path in (project.parent / "Binaries/Win64").glob("*.target"):
        data = read_json(path)
        if data.get("TargetName") == TARGET and data.get("Configuration") == configuration:
            paths.append(path)
    require(len(paths) == 1, "Expected exactly one fresh game receipt for " + configuration)
    return paths[0]


def run(engine, projects, tests, report, actions, evidence):
    require(platform.system() == "Windows", "Win64 builds must run on Windows")
    require(not report.exists() and not report.is_symlink(), "Automation output must be fresh")
    version = read_json(engine / "Engine/Build/Build.version")
    require((version.get("MajorVersion"), version.get("MinorVersion")) == (5, 8), "Expected UE 5.8")
    evidence["enginePatch"] = version.get("PatchVersion")
    evidence["engineChangelist"] = version.get("Changelist")
    for number, action in enumerate(actions):
        require(Path(action[0]).is_file(), "Missing engine tool " + Path(action[0]).name)
        if number == len(actions) - 1:
            require(not report.exists() and not report.is_symlink(), "Automation output must be fresh")
        subprocess.run(action, check=True, timeout=7200, shell=False)
        evidence["commandsPassed"] += 1
    evidence["testsPassed"] = verify_report(report / "index.json", tests)
    for config in CONFIGURATIONS:
        receipts = [find_receipt(projects[state], config) for state in ("Disabled", "Enabled")]
        evidence["receiptChecks"].append(compare_receipts(*receipts, config))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="New directory for both hosts and verification evidence")
    parser.add_argument("--foundation", type=Path, default=ROOT.parent / FOUNDATION, help="Foundation plugin directory")
    parser.add_argument("--engine", type=Path, help="UE 5.8 installation containing Engine/")
    parser.add_argument("--run", action="store_true", help="Actually build and run automation on Windows")
    args = parser.parse_args()
    if args.run and not args.engine:
        parser.error("--run requires --engine")
    projects, version, tests = prepare(args.directory, args.foundation)
    root = args.directory.resolve()
    report = root / "Automation"
    engine = args.engine.resolve() if args.engine else Path("UE_5.8")
    actions = commands(engine, projects, tests, report)
    evidence = {"status": "prepared", "foundation": version, "expectedTests": tests,
                "commandsPassed": 0, "receiptChecks": []}
    print("Foundation", version, "expected unattended tests", len(tests))
    for action in actions:
        print(subprocess.list2cmdline(action), flush=True)
    try:
        if args.run:
            evidence["status"] = "failed"
            run(engine, projects, tests, report, actions, evidence)
            evidence["status"] = "built-and-checked"
    finally:
        write(root / "evidence.json", json.dumps(evidence, indent=2))
    print("Host status", evidence["status"])


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
