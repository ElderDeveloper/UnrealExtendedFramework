#!/usr/bin/env python3
# Copyright Moon Punch Games. All Rights Reserved.
"""Prepare fresh Analytics Studio on/off hosts. Only --run launches UE 5.8 or 5.9 on Win64."""
from __future__ import annotations

import argparse
from collections import Counter
import filecmp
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
ENGINE_VERSIONS = ("5.8", "5.9")
DEFAULT_ENGINE_VERSION = "5.8"
DISABLED_TESTS = ["ExtendedFoundation.Analytics.ConsentAndBatching"]
EDITOR_TESTS = ["UnrealExtendedAnalytics.Editor.Settings", "UnrealExtendedAnalytics.Editor.Blueprint",
                "UnrealExtendedAnalytics.Editor.ReportDefinitions", "UnrealExtendedAnalytics.Editor.ReportLayout",
                "UnrealExtendedFoundation.Editor.Menu"]
PIE_TESTS = {"Capture": "AnalyticsTrial.PIE.Capture", "Reopen": "AnalyticsTrial.PIE.Reopen",
             "Travel": "AnalyticsTrial.PIE.Travel"}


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


def installed_engine(engine):
    metadata = read_json(engine / "Engine/Build/Build.version")
    major = metadata.get("MajorVersion")
    minor = metadata.get("MinorVersion")
    require(type(major) is int and type(minor) is int,
            "Build.version requires integer MajorVersion and MinorVersion")
    version = f"{major}.{minor}"
    require(version in ENGINE_VERSIONS, f"Unsupported UE {version}. Expected UE 5.8 or 5.9")
    return version, metadata


def select_engine_version(engine, requested, *, running):
    # Keep dry runs usable with a placeholder installation path. Actual builds always need metadata.
    if running or (engine and (engine / "Engine/Build/Build.version").exists()):
        version, _ = installed_engine(engine)
        require(requested is None or requested == version,
                f"Requested UE {requested} does not match UE {version} in Build.version")
        return version
    return requested or DEFAULT_ENGINE_VERSION


def required_foundation():
    """The oldest Foundation that the runtime module compiles with."""
    source = (ROOT / "Source/ExtendedAnalytics/Private/ExtendedAnalytics.cpp").read_text(encoding="utf-8-sig")
    match = re.search(r"EF_REQUIRE_FOUNDATION_VERSION\((\d+), (\d+), ", source)
    require(match, "ExtendedAnalytics.cpp states no required Foundation")
    return int(match[1]), int(match[2])


def foundation_version(folder):
    descriptor = read_json(folder / (FOUNDATION + ".uplugin"))
    version = descriptor.get("VersionName")
    match = re.fullmatch(r"(\d+)\.(\d+)\.\d+", version) if isinstance(version, str) else None
    major, minor = required_foundation()
    require(match and int(match[1]) == major and int(match[2]) >= minor,
            f"Use Foundation {major}.{minor} or a newer {major}.x release. Found {version}")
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


def stage_project(folder, enabled, foundation, analytics, engine_version):
    plugins = folder / "Plugins"
    copy_plugin(foundation, FOUNDATION, plugins)
    copy_plugin(analytics, ANALYTICS, plugins)
    project = folder / (TARGET + ".uproject")
    write(project, json.dumps({
        "FileVersion": 3, "EngineAssociation": engine_version, "DisableEnginePluginsByDefault": True,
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
        game += f'''
[/Script/ExtendedAnalytics.EAStudioSettings]
bEnableLocalRecording=True
ProjectId=analytics-trial
BuildLabel=host-{engine_version.replace(".", "")}
EnvironmentLabel=QA
'''
    write(folder / "Config/DefaultGame.ini", game)
    (folder / "Content").mkdir()
    return project


def prepare(directory, foundation, analytics=ROOT, *, pie=False, engine_version=DEFAULT_ENGINE_VERSION):
    require(engine_version in ENGINE_VERSIONS, "Expected UE 5.8 or 5.9")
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
    projects = {state: stage_project(target / state, state == "Enabled", foundation, analytics, engine_version)
                for state in ("Disabled", "Enabled")}
    if pie:
        # Test-only editor code. Never add the two-world fixture to the shipped plugin or game target.
        fixture = analytics / "Tests/Host/EAStudioPIETests.cpp"
        destination = target / "Enabled/Plugins" / ANALYTICS / "Source/ExtendedAnalyticsEditor/Private/Tests"
        write(destination / fixture.name, fixture.read_text(encoding="utf-8"))
    return projects, version, tests


def commands(engine, projects, tests, report, *, pie=False):
    # Use executable entry points directly and restrict the only arguments embedded in ExecCmds.
    require(tests and all(re.fullmatch(r"UnrealExtendedAnalytics\.[A-Za-z0-9_.]+", name) for name in tests),
            "Unsafe automation filter")
    binaries = engine / "Engine/Binaries"
    tool = binaries / "DotNET/UnrealBuildTool/UnrealBuildTool.exe"
    editor = binaries / "Win64/UnrealEditor-Cmd.exe"
    result = []
    for project in projects.values():
        for suffix, configuration in (("Editor", "Development"), ("", "Development"), ("", "Shipping")):
            log = project.parent / (TARGET + suffix + "-" + configuration + ".log")
            result.append([str(tool), TARGET + suffix, "Win64", configuration, "-Project=" + str(project),
                           "-WaitMutex", "-NoHotReload", "-Log=" + str(log)])
    for state, names, destination in suites(tests, report, pie):
        action = [str(editor), str(projects[state]), "-unattended", "-NullRHI", "-NoSplash", "-NoSound",
                  "-NoAnalytics", "-nop4", "-NoSaveConfig", "-ExecCmds=Automation RunTests " + "+".join(names),
                  "-TestExit=Automation Test Queue Empty", "-ReportExportPath=" + str(destination)]
        if names[0] in PIE_TESTS.values():
            action.append("-StudioTrial")
        result.append(action)
    return result


def suites(tests, report, pie):
    yield "Disabled", DISABLED_TESTS, report.with_name("DisabledAutomation")
    yield "Enabled", tests + EDITOR_TESTS, report
    if pie:
        for phase, name in PIE_TESTS.items():
            yield "Enabled", [name], report.with_name("PIE" + phase)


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
    for key in ("Plugins", "EnabledPlugins", "BuildPlugins", "Modules"):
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
    additions = set(candidate) - set(baseline)
    permitted = {"unrealextendedanalytics", "extendedanalytics",
                 "$(projectdir)/plugins/unrealextendedanalytics/unrealextendedanalytics.uplugin"}
    require(additions <= permitted and not set(baseline) - set(candidate),
            "Unexpected change in the game receipt outside Analytics Studio")
    return {"configuration": configuration, "disabledReferences": len(baseline), "enabledReferences": len(candidate),
            "baselineSQLite": mentions(baseline, "sqlite")}


def link_inputs(project, configuration):
    """Read Win64 UBT's monolithic linker response, including statically linked objects omitted by receipts."""
    build = project.parent / "Intermediate/Build/Win64"
    responses = list(build.glob(f"*/{TARGET}/{configuration}/{TARGET}*.exe.rsp"))
    require(len(responses) == 1, "Expected one Win64 game linker response for " + configuration)
    base = project.parent.resolve().as_posix().lower() + "/"
    inputs = Counter()
    for raw in responses[0].read_text(encoding="utf-8-sig").splitlines():
        line = raw.strip().replace("\\", "/").lower()
        if line.startswith(("/out:", "/pdb:")):
            continue
        require(not line.startswith("@"), "Nested linker responses require review")
        if line:
            inputs[line.replace(base, "$(projectdir)/")] += 1
    require(any("/unrealextendedfoundation/" in line and ".obj" in line for line in inputs),
            "No Foundation object in linker inputs")
    return inputs


def compare_links(projects, configuration):
    baseline = link_inputs(projects["Disabled"], configuration)
    candidate = link_inputs(projects["Enabled"], configuration)
    require(not any("extendedanalytics" in line for line in baseline), "Disabled game links Analytics Studio")
    added = candidate - baseline
    require(added and not baseline - candidate, "Unexpected removal or absence of Analytics linker inputs")
    prefix = '"$(projectdir)/plugins/unrealextendedanalytics/intermediate/build/win64/'
    runtime = rf"x64/unrealgame/{configuration.lower()}/extendedanalytics/[a-z0-9_.-]+\.obj\""
    for line in added:
        require(line.startswith(prefix) and re.fullmatch(runtime, line[len(prefix):]),
                "Unexpected non-runtime Analytics linker input: " + line)
    return {"sharedLinkInputs": baseline.total(), "analyticsRuntimeObjects": added.total()}


def find_receipt(project, configuration):
    paths = []
    for path in (project.parent / "Binaries/Win64").glob("*.target"):
        data = read_json(path)
        if data.get("TargetName") == TARGET and data.get("Configuration") == configuration:
            paths.append(path)
    require(len(paths) == 1, "Expected exactly one fresh game receipt for " + configuration)
    return paths[0]


def run(engine, projects, tests, report, actions, evidence, *, pie=False):
    require(platform.system() == "Windows", "Win64 builds must run on Windows")
    checks = list(suites(tests, report, pie))
    for _, _, folder in checks:
        require(not folder.exists() and not folder.is_symlink(), "Automation output must be fresh")
    version, metadata = installed_engine(engine)
    for project in projects.values():
        require(read_json(project).get("EngineAssociation") == version,
                f"{project.parent.name} project does not match UE {version} in Build.version")
    evidence["engineVersion"] = version
    evidence["enginePatch"] = metadata.get("PatchVersion")
    evidence["engineChangelist"] = metadata.get("Changelist")
    automation_start = len(actions) - len(checks)
    for number, action in enumerate(actions):
        require(Path(action[0]).is_file(), "Missing engine tool " + Path(action[0]).name)
        if number >= automation_start:
            _, names, folder = checks[number - automation_start]
            require(not folder.exists() and not folder.is_symlink(), "Automation output must be fresh")
        subprocess.run(action, check=True, timeout=7200, shell=False)
        evidence["commandsPassed"] += 1
        if number >= automation_start:
            evidence.setdefault("reports", {})[folder.name] = verify_report(folder / "index.json", names)
    evidence["testsPassed"] = sum(evidence["reports"].values())
    for config in CONFIGURATIONS:
        receipts = [find_receipt(projects[state], config) for state in ("Disabled", "Enabled")]
        evidence["receiptChecks"].append({**compare_receipts(*receipts, config), **compare_links(projects, config)})


def package_command(engine, project, configuration):
    tool = engine / "Engine/Binaries/DotNET/AutomationTool/AutomationTool.exe"
    stage = project.parent / ("Packaged" + configuration)
    return [str(tool), "-NoCompile", "-NoCompileUAT", "-utf8output", "-NoP4", "BuildCookRun", "-installed",
            "-project=" + str(project), "-platform=Win64", "-clientconfig=" + configuration,
            "-target=" + TARGET, "-skipbuild", "-skipbuildeditor", "-nocompileeditor",
            "-cook" if configuration == "Development" else "-skipcook", "-map=/Engine/Maps/Entry",
            "-AdditionalCookerOptions=-NullRHI -NoAnalytics -NoSound -NoSteam", "-stage", "-pak", "-iostore",
            "-nodebuginfo", "-nobootstrapexe", "-stagingdirectory=" + str(stage), "-unattended"]


def compare_packages(projects, configuration):
    """Compare staged paths and require the actual game and its cooked containers on both sides."""
    require(configuration in CONFIGURATIONS, "Unknown game configuration")
    descriptor = f"{TARGET}/Plugins/{ANALYTICS}/{ANALYTICS}.uplugin"
    binary = Path("Binaries/Win64") / (TARGET + ("" if configuration == "Development" else "-Win64-Shipping") + ".exe")
    manifests = {}
    for state in ("Disabled", "Enabled"):
        project = projects[state].parent
        stage = project / ("Packaged" + configuration) / "Windows"
        for kind in ("UFS", "NonUFS"):
            source = stage / f"Manifest_{kind}Files_Win64.txt"
            lines = source.read_text(encoding="utf-8-sig").splitlines()
            names = {line.split("\t", 1)[0].replace("\\", "/") for line in lines}
            require(names and "" not in names and len(lines) == len(names), "Empty or duplicate staged paths")
            manifests[state, kind] = names
        game = stage / TARGET / binary
        require(f"{TARGET}/{binary.as_posix()}" in manifests[state, "NonUFS"] and game.stat().st_size > 0 and
                filecmp.cmp(project / binary, game, shallow=False), "Staged executable differs from build")
        for extension in ("pak", "utoc", "ucas"):
            container = stage / TARGET / "Content/Paks" / f"{TARGET}-Windows.{extension}"
            require(container.is_file() and container.stat().st_size > 0, "Missing cooked " + extension)
    baseline = manifests["Disabled", "UFS"]
    require(manifests["Disabled", "NonUFS"] == manifests["Enabled", "NonUFS"], "Unexpected loose dependency")
    require(not any("extendedanalytics" in name.lower() for kind in ("UFS", "NonUFS")
                    for name in manifests["Disabled", kind]), "Disabled package includes Analytics")
    require(manifests["Enabled", "UFS"] == baseline | {descriptor}, "Unexpected cooked dependency or missing descriptor")
    return {"configuration": configuration, "sharedUFS": len(baseline),
            "sharedNonUFS": len(manifests["Disabled", "NonUFS"]), "added": descriptor}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="New directory for both hosts and verification evidence")
    parser.add_argument("--foundation", type=Path, default=ROOT.parent / FOUNDATION, help="Foundation plugin directory")
    parser.add_argument("--engine", type=Path, help="UE 5.8 or 5.9 installation containing Engine/")
    parser.add_argument("--engine-version", choices=ENGINE_VERSIONS,
                        help="Select a dry-run version (default 5.8) or require a matching installed engine")
    parser.add_argument("--run", action="store_true", help="Actually build and run automation on Windows")
    parser.add_argument("--pie", action="store_true", help="Also exercise two local PIE instances and restart the editor")
    parser.add_argument("--packages", action="store_true", help="Cook Entry and compare Development and Shipping packages")
    args = parser.parse_args()
    if args.run and not args.engine:
        parser.error("--run requires --engine")
    engine = args.engine.resolve() if args.engine else None
    engine_version = select_engine_version(engine, args.engine_version, running=args.run)
    projects, version, tests = prepare(args.directory, args.foundation, pie=args.pie, engine_version=engine_version)
    root = args.directory.resolve()
    report = root / "Automation"
    engine = engine or Path("UE_" + engine_version)
    actions = commands(engine, projects, tests, report, pie=args.pie)
    evidence = {"status": "prepared", "foundation": version, "engineVersion": engine_version,
                "expectedTests": tests + EDITOR_TESTS,
                "disabledTests": DISABLED_TESTS,
                "pieTests": list(PIE_TESTS.values()) if args.pie else [],
                "commandsPassed": 0, "receiptChecks": []}
    print("UE", engine_version, "Foundation", version, "expected enabled tests", len(evidence["expectedTests"]),
          "disabled tests", len(DISABLED_TESTS))
    for action in actions:
        print(subprocess.list2cmdline(action), flush=True)
    package_actions = [package_command(engine, project, config) for config in CONFIGURATIONS
                       for project in projects.values()] if args.packages else []
    for action in package_actions:
        print(subprocess.list2cmdline(action), flush=True)
    try:
        if args.run:
            evidence["status"] = "failed"
            run(engine, projects, tests, report, actions, evidence, pie=args.pie)
            if args.packages:
                for action in package_actions:
                    subprocess.run(action, check=True, timeout=7200, shell=False)
                    evidence["commandsPassed"] += 1
                evidence["packageChecks"] = [compare_packages(projects, config) for config in CONFIGURATIONS]
            evidence["status"] = "built-and-checked"
    finally:
        write(root / "evidence.json", json.dumps(evidence, indent=2))
    print("Host status", evidence["status"])


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
