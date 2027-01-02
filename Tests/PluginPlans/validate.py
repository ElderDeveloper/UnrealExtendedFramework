"""Run Foundation, Framework, Debug and PerfSentinel checks in a project or isolated Unreal trial."""
import argparse
import csv
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "UnrealExtendedFoundation/Scripts"))
try:
    from ef_asset_inventory import listing_filename
finally:
    sys.path.pop(0)


# Keep a floor for each suite. A stale editor or a disabled plugin can otherwise look green.
SUITES = {
    "ExtendedFoundation.Messages": "Routing Reentrancy Contracts Refusals SourceRouting Observation AssetResult PlayerNotice Benchmark BlueprintNode",
    "ExtendedFoundation.Analytics": "ConsentAndBatching ForwardedMessages",
    "ExtendedFoundation.Assets": (
        "LegacyContract LegacyStream SyncMetrics EngineStream Batch Lifetime Deadlines Scope Reentry Blueprint "
        "Diagnostics Inspector Audit Scheduling Estimates Metrics TraceIdentity Report"
    ),
    "ExtendedFoundation.Platform": (
        "MessageLifecycle WorkerCompletion AlsoSendTo QueuedWrites QueuedWriteAccounts QueuedWritesBetweenSessions CloudFileAtOnce Lobbies.Rules Lobbies.CreateFindJoin Lobbies.Access Lobbies.KickAndPromote "
        "Lobbies.KickAndPromoteWithoutStoreHelp Lobbies.ClosesWithOwner Lobbies.AnnounceServer Lobbies.Invites "
        "Lobbies.OverlappingCalls Lobbies.GameEndsInLobby Lobbies.Nodes"
    ),
    "ExtendedFoundation.GameplayTrace": "Dispatch Playtest Continuation Json History Messages",
    "UnrealExtendedFramework.Input": (
        "Defaults BindingIdentity BindingConflicts BindingChords BindingDraft Prompts ModifierAxes ModifierShape ModifierTime "
        "Preferences Calibration Devices DeviceProfileSave PlayerStorage ControlsPerformance EditorValidation InspectorReflection"
    ),
    "UnrealExtendedFramework.Rendering": "ResolutionMath Recommendations ModePolicy ModularRows Inspector",
    "UnrealExtendedFramework.AudioMix": "Profile Focus InspectorDevices",
    "UnrealExtendedFramework.ModularSettings": (
        "HardwareRuleDisplay OverallQualityAlone HeldValue UnreadableFile WithoutDefault UnconfirmedChange Row LocalBeforeWorld "
        "PlayerOwnership PlayerReplication PlayerSaving PlayerConfirm PlayerProfile FieldOfView UIScale Language "
        "MonitorModes LocalPersistence LocalEdits Listeners CommitMessages ScopedCommits "
        "WorldConfirm RowSources WriteQueue Session EditorValidation Inspector"
    ),
    "UnrealExtendedFramework.Subtitle": "Routing Reentry",
    "UnrealExtendedFramework.LoadingScreen": (
        "Messages HoldsAndReadiness TravelFailure TransitionLifecycle BlueprintWait Profile PlayerNotices ProfileValidation ModalInput TrackedAssets"
    ),
    "UnrealExtendedDebug": (
        "Disabled Cheats Watches Input Scenario Runner GameplayTrace AssetTrace Recording Inspection VisualComparison"
    ),
    "PerfSentinel": (
        "Settings.CaptureProfiles Settings.BudgetProfiles Analysis.BaselineScenario "
        "Analysis.ProcessEvents Analysis.ReportBudgetRows Analysis.DashboardNavigation Analysis.StudyInputs Analysis.InspectorSelection"
    ),
}
EXPECTED = {f"{group}.{name}" for group, names in SUITES.items() for name in names.split()}
# Do not select the whole AudioDevices prefix. OutputRecovers intentionally disconnects an active mixer.
DEVICE_TESTS = tuple("UnrealExtendedFramework." + name for name in (
    "Audio.AccessibilitySubmix", "AudioDevices.MeterDemand", "AudioDevices.Options",
    "AudioDevices.OutputRoute", "AudioDevices.VoiceRoute", "AudioDevices.LocalTests",
))
EXPECTED.update(DEVICE_TESTS)
MANUAL = [
    "Two local players, profile changes during edits, chord conflict cancellation, gamepad disconnect and reconnect",
    "Check hardware, voice session recovery, permission revocation, stereo submix and handheld performance separately",
    "In a host with Gameplay and SQL, run UnrealExtendedGameplay.Placement.TrackedPreview, UnrealExtendedSQL.Assets, UnrealExtendedSQL.Stress.Assets and UnrealExtendedSQL.Editor.CookPackages",
    "Single and multi-client PIE, seamless and server travel, streaming and World Partition",
    "MoviePlayer, viewport, split-screen focus, audio and real RHI screenshot comparisons",
    "Cook, package and launch Development and Shipping, verify Shipping Debug exclusions",
    "Cold/warm performance captures and live network measurements",
]


CHEST_PLUGINS = ("UnrealExtendedQuest", "UnrealExtendedSQL", "UnrealExtendedSQLGameplay", "UnrealExtendedSave")
CHEST_TESTS = ("PlanTrial.Chest.SingleReward", "PlanTrial.Chest.EventCompatibility", "UnrealExtendedSave.GameplayTrace", "UnrealExtendedSQLGameplay.Rules.Inspector",
               "QuestPlugin.Actions.Trace", "QuestPlugin.IO.AtomicGraphImport", "QuestPlugin.IO.RejectMalformedEdge")


CONTROL_ASSETS = {"IA_Trial", "IMC_Trial", "SC_Trial", "Mix_Trial", "DA_TrialAudio", "DA_TrialSettings"}
TRIAL_MAPS = {"L_DepotTest", "L_Menu", "L_Harbor"}


def prepare_trial_tags(directory):
    # A cold commandlet constructs the settings defaults before StartupModule writes this file.
    source = directory / "Plugins/UnrealExtendedFramework/Source/UnrealExtendedFramework/ModularSettings/Tags/ExtendedSettingTags.csv"
    with source.open(encoding="utf-8-sig", newline="") as stream:
        tags = [row["Tag"].strip() for row in csv.DictReader(stream)]
    if not tags or any(not re.fullmatch(r"[a-zA-Z0-9_]+(?:\.[a-zA-Z0-9_]+)+", tag) for tag in tags):
        raise ValueError("Invalid or empty ExtendedSettingTags.csv")
    target = directory / "Config/Tags/ExtendedSettingsTags.ini"
    target.parent.mkdir(parents=True, exist_ok=True)
    with target.open("x", encoding="utf-8") as stream:
        stream.write(";METADATA=(Diff=true, UseCommands=true)\n\n[/Script/GameplayTags.GameplayTagsList]\n")
        for tag in dict.fromkeys(tags):
            stream.write(f'GameplayTagList=(Tag="{tag}",DevComment="")\n')


def prepare_trial(root, directory, chest=False, controls=False):
    """Copy the host and selected plugins into a fresh directory. Never build inside the source tree."""
    template = root / "Tests" / "PluginPlans" / "Trial"
    plugins = ("UnrealExtendedFoundation", "UnrealExtendedFramework", "UnrealExtendedDebug", "UnrealExtendedPerfSentinel")
    if directory == root or root in directory.parents:
        raise ValueError("Select a fresh trial directory outside the repository")
    ignore = shutil.ignore_patterns("Binaries", "Intermediate", "DerivedDataCache", "Saved", "__pycache__", "*.pyc", ".vs")
    directory.mkdir(parents=True, exist_ok=False)
    for name in ("Config", "Source"):
        shutil.copytree(template / name, directory / name, ignore=ignore)
    shutil.copy2(template / "PlanTrial.uproject", directory)
    (directory / "Content").mkdir()
    if controls:
        with (directory / "Config" / "DefaultGame.ini").open("a", encoding="utf-8") as settings:
            settings.write("\n[/Script/UnrealExtendedFramework.EFModularProjectSettings]\n"
                           "bEnableRenderSettings=True\n"
                           "+LocalSettingsContainers=/Game/Controls/DA_TrialSettings.DA_TrialSettings\n"
                           "AudioMixProfile=/Game/Controls/DA_TrialAudio.DA_TrialAudio\n"
                           "\n[/Script/UnrealEd.ProjectPackagingSettings]\n"
                           '+DirectoriesToAlwaysCook=(Path="/Game/Controls")\n'
                           "bUsePakFile=True\nbUseIoStore=False\nbUseZenStore=False\n")
    if chest:
        plugins += CHEST_PLUGINS
        project = directory / "PlanTrial.uproject"
        descriptor = json.loads(project.read_text(encoding="utf-8"))
        descriptor["Plugins"].extend({"Name": name, "Enabled": True} for name in CHEST_PLUGINS)
        project.write_text(json.dumps(descriptor, indent=2) + "\n", encoding="utf-8")
        shutil.copy2(template.parent / "Chest" / "PlanTrialChest.cpp", directory / "Source" / "PlanTrialEditor")
        with (directory / "Config" / "DefaultGame.ini").open("a", encoding="utf-8") as settings:
            settings.write("\n[ExtendedSQLGameplay]\n+Features=items\n+Features=loot\n"
                           "\n[/Script/ExtendedFoundation.EFPlatformSettings]\nbLocalProviderCloudStorage=True\n")
    for plugin in plugins:
        shutil.copytree(root / plugin, directory / "Plugins" / plugin, ignore=ignore)
    prepare_trial_tags(directory)


def check_chest_trace(path):
    """Require one complete winning action in the exported trace, even if the editor reported success."""
    if not path.is_file() or path.stat().st_size > 16 * 1024 * 1024:
        raise ValueError("Missing or oversized ChestTrial.json")
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    if (not isinstance(data, dict) or data.get("version") != 1 or data.get("dropped") != 0 or
            not isinstance(data.get("events"), list) or not all(isinstance(e, dict) for e in data["events"])):
        raise ValueError("Invalid or truncated chest trace")
    events = data["events"]
    winners = [e.get("id") for e in events if e.get("stage") == "SQL.Reward" and e.get("outcome") == "Changed"]
    if len(winners) != 1 or not isinstance(winners[0], str) or not re.fullmatch("[1-9][0-9]{0,19}", winners[0]):
        raise ValueError("Expected one committed chest reward")
    chain = [e for e in events if e.get("id") == winners[0]]
    if any((e.get("playtest"), e.get("attempt"), e.get("step")) != ("ChestTrial", 1, 2) for e in chain):
        raise ValueError("Chest callbacks lost their originating step")
    for stage, outcome in (("Quest.Objective", "Changed"), ("SQL.Result", "Changed"), ("SQL.Result", "Duplicate"),
                           ("SQL.Inventory", "Changed"), ("Save.Local", "Changed"), ("Cloud.Result", "Changed")):
        matches = [e for e in chain if e.get("stage") == stage and e.get("outcome") == outcome]
        if not matches or (stage != "SQL.Inventory" and len(matches) != 1):
            raise ValueError(f"Unexpected chest trace count for {stage} {outcome}")
    # Receipt ids identify operations. Nested messages have separate ids and share the action's chain.
    channels = ("Extended.Message.GameplayAction", "Extended.Quest.RunChanged",
                "Extended.SQLGameplay.RewardCommitted", "Extended.SQLGameplay.InventoryChanged")
    publications = set()
    parent = "0"
    for channel in channels:
        deliveries = [e for e in events if e.get("stage") == "Bus" and e.get("channel") == channel
                      and e.get("chainId") == winners[0]]
        if len(deliveries) != 1:
            raise ValueError(f"Missing or duplicate bus outcome for {channel}")
        row = deliveries[0]
        publication = row.get("publicationId")
        if (row.get("originVersion") != 1 or row.get("scope") != "Game" or
                (row.get("playtest"), row.get("attempt"), row.get("step")) != ("ChestTrial", 1, 2) or
                row.get("outcome") != "Accepted" or type(row.get("delivered")) is not int or row["delivered"] < 1 or
                row.get("parentPublicationId") != parent or not isinstance(publication, str) or
                not re.fullmatch("[1-9][0-9]{0,18}", publication) or publication in publications):
            raise ValueError(f"Invalid delivery or late result for {channel}")
        publications.add(publication)
        if channel == channels[0]:
            if row.get("player") != "Remote" or row.get("id") != winners[0]:
                raise ValueError("Wrong player or action in chest trace")
            parent = publication
    return winners[0]


def check_report(path, extra=()):
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    if not isinstance(data, dict) or not isinstance(data.get("tests"), list) or not data["tests"]:
        raise ValueError("Automation report has no test records")
    passed = set()
    for row in data["tests"]:
        if not isinstance(row, dict) or not isinstance(row.get("fullTestPath"), str):
            raise ValueError("Automation report has an invalid test record")
        name = row["fullTestPath"]
        if not name.strip() or name in passed:
            raise ValueError(f"Empty or duplicate test name {name!r}")
        if row.get("state") not in ("Success", "SuccessWithWarnings") or row.get("errors", 0) != 0 or any(
                entry.get("event", {}).get("type") == "Error" for entry in row.get("entries", [])):
            raise ValueError(f"{name} did not pass ({row.get('state')}, {row.get('errors', 0)} errors)")
        passed.add(name)
    if any(data.get(key, 0) != 0 for key in ("failed", "notRun", "inProcess", "skipped")):
        raise ValueError("Automation totals contain failed or incomplete tests")
    if "succeeded" in data:
        counts = (data["succeeded"], data.get("succeededWithWarnings", 0))
        if any(type(c) is not int or c < 0 for c in counts) or sum(counts) != len(data["tests"]):
            raise ValueError("Automation totals do not match the successful records")
    missing = (EXPECTED | set(extra)) - passed
    if missing:
        raise ValueError("Missing required tests: " + ", ".join(sorted(missing)))
    return sorted(passed)


def host_tools(engine):
    if sys.platform == "win32":
        host, build = "Win64", "Build.bat"
        editors = ["UnrealEditor-Cmd.exe"]
    elif sys.platform in ("darwin", "linux"):
        host = "Mac" if sys.platform == "darwin" else "Linux"
        build = f"{host}/Build.sh"
        editors = ["UnrealEditor-Cmd", "UnrealEditor", "UnrealEditor.app/Contents/MacOS/UnrealEditor"]
    else:
        raise ValueError(f"Unsupported host {sys.platform}")
    binaries = engine / "Binaries" / host
    editor = next((binaries / e for e in editors if (binaries / e).is_file()), binaries / editors[0])
    return host, engine / "Build" / "BatchFiles" / build, editor


def windows_editor_command(command):
    # The editor parses WinMain's raw command line. Keep the quote after the option's '='.
    tokens = []
    for item in command:
        key, sep, value = item.partition("=")
        tokens.append(f'{key}="{value}"' if item.startswith("-") and sep else subprocess.list2cmdline([item]))
    return " ".join(tokens)


def trial_games(project, engine, host, timeout, capture):
    # Standalone game processes need a real RHI. Keep them separate from NullRHI automation.
    binary = {"Win64": "UnrealEditor.exe", "Linux": "UnrealEditor",
              "Mac": "UnrealEditor.app/Contents/MacOS/UnrealEditor"}[host]
    runner = project.parent / "Plugins/UnrealExtendedDebug/Scripts/run_playtest.py"
    base = [sys.executable, "-B", str(runner), "--executable", str(engine / "Binaries" / host / binary),
            "--editor-project", str(project), "--saved", str(project.parent / "Saved"), "--timeout", str(timeout)]
    depot = base + ["--map", "L_DepotTest", "--scenario", "DepotDoor", "--depot-example"]
    inventory = base + ["--map", "L_Menu", "--inventory-example", "--scenario"]
    yield ("door-fault", depot + ["--inject-door-fault"])
    yield ("door", depot)
    for scenario in ("InventorySameMap", "InventoryHoldLifecycle", "InventoryMenu", "InventoryHarbor"):
        yield (scenario, inventory + [scenario])
    if capture:
        yield ("InventoryHarbor-trace", inventory + ["InventoryHarbor", "--capture"])


def is_trial_game(path, host, config):
    """Check the staged game binary. The launcher at the archive root is shared across configs."""
    names = {f"PlanTrial-{host}-{config}"}
    if config == "Development":
        names.add("PlanTrial")
    if host == "Mac":
        # UAT can rename the outside of the app bundle while keeping the UBT binary name.
        return (len(path.parts) >= 4 and path.parts[-3:-1] == ("Contents", "MacOS")
                and path.parts[-4] in ("PlanTrial.app", f"PlanTrial-{host}-{config}.app")
                and path.name in names)
    extension = ".exe" if host == "Win64" else ""
    return (path.parts[-4:-1] == ("PlanTrial", "Binaries", host)
            and path.name in {name + extension for name in names})


def listed_trial_content(lines):
    """Resolve full and mount-relative UnrealPak names for one pak, under /Game only."""
    entries = {f"controls/{name}.uasset".lower(): (name, None) for name in CONTROL_ASSETS}
    entries.update({f"maps/{name}.umap".lower(): (None, name) for name in TRIAL_MAPS})
    mount = ""
    for line in lines:
        root = re.search(r'Mount point:?\s+"?([^"\s]+)', line, re.IGNORECASE)
        if root:
            mount = root[1].replace("\\", "/").rstrip("/") + "/"
            continue
        name = listing_filename(line)
        if not name:
            continue
        if not name.lower().startswith(("../", "plantrial/")):
            name = mount + name
        match = re.fullmatch(r"(?:\.\./)*plantrial/content/(.+)", name.lower())
        if match and match[1] in entries:
            yield entries[match[1]]


def check_packaged_controls(step, files, folder):
    """Inspect the cooked payload itself. An archive containing only engine assets must fail."""
    found = set()
    maps = set()
    listing = folder / (step["name"] + "-pak.log")
    step["pak_log"] = str(listing)
    with listing.open("w+b") as out:
        for pak in sorted(f for f in files if f.suffix.lower() == ".pak"):
            start = out.tell()
            result = subprocess.run([step["unrealpak"], str(pak), "-List"], stdout=out,
                                    stderr=subprocess.STDOUT, timeout=120)
            if result.returncode:
                raise ValueError(f"UnrealPak could not list {pak.name} ({result.returncode})")
            if out.tell() > 128 * 1024 * 1024:
                raise ValueError("Container listing exceeds 128 MiB")
            out.seek(start)
            for control, level in listed_trial_content(line.decode("utf-8", errors="replace") for line in out):
                if control:
                    found.add(control)
                if level in TRIAL_MAPS:
                    maps.add(level)
    step["packaged_controls"] = sorted(CONTROL_ASSETS & found)
    step["packaged_trial_maps"] = sorted(maps)
    if missing := CONTROL_ASSETS - found:
        raise ValueError("Missing cooked controls: " + ", ".join(sorted(missing)))
    if step["name"] == "package-Shipping":
        if maps:
            raise ValueError("Test maps in Shipping: " + ", ".join(sorted(maps)))
    elif missing := TRIAL_MAPS - maps:
        raise ValueError("Missing Development maps: " + ", ".join(sorted(missing)))


def execute(step, folder, timeout):
    log = folder / (step["name"] + ".log")
    step.update(status="running", log=str(log), timeout_seconds=timeout)
    started = time.monotonic()
    try:
        with log.open("wb") as stream:
            command = step["command"]
            if os.name == "nt" and step["name"] in ("assets", "automation", "profiles", "controls"):
                command = windows_editor_command(command)
            child = subprocess.Popen(command, stdout=stream, stderr=subprocess.STDOUT,
                                     start_new_session=os.name != "nt")
            try:
                step["exit_code"] = child.wait(timeout=timeout)
            except (subprocess.TimeoutExpired, KeyboardInterrupt):
                try:
                    if os.name == "nt":
                        subprocess.run(["taskkill", "/T", "/F", "/PID", str(child.pid)],
                                       timeout=10, stdout=stream, stderr=subprocess.STDOUT)
                    else:
                        os.killpg(child.pid, signal.SIGKILL)
                finally:
                    if child.poll() is None:
                        child.kill()
                    child.wait(timeout=10)
                raise
        if step["exit_code"] != step.get("expected_exit", 0):
            raise ValueError(f"Exit code {step['exit_code']}")
        if step.get("game"):
            # In particular, a Python crash also exits with code 1. Require verified result evidence.
            outcome = "mismatch" if step["expected_exit"] else "passed"
            with log.open(encoding="utf-8", errors="replace") as stream:
                found = [line.strip() for line in stream if line.rstrip().endswith("result.json " + outcome)]
            if len(found) != 1:
                raise ValueError("Missing verified game result")
            step["result"] = found[0]
        if step["name"] == "assets":
            with log.open(encoding="utf-8", errors="replace") as stream:
                count = 4 + (len(CONTROL_ASSETS) if "-Controls" in step["command"] else 0)
                if not any(f"PlanTrialAssets complete. Created {count}, preserved 0." in line for line in stream):
                    raise ValueError("Missing fresh PlanTrial maps or transition profile or controls")
        if step["name"] == "asset-report":
            evidence = Path(step["evidence"])
            result = json.loads((evidence / "Results.json").read_text(encoding="utf-8"))
            if (not isinstance(result, dict) or result.get("editor") != "passed"
                    or result.get("exitCodes") != [0, 0, 1, 1, 2]
                    or result.get("deltaBytes") != 64 * 1024 * 1024
                    or any(not (evidence / name).stat().st_size for name in ("AssetReport.json", "AssetSummary.html"))):
                raise ValueError("Incomplete Foundation asset report evidence")
            step["asset_result"] = result
        if step["name"] == "automation":
            step["passed_tests"] = check_report(folder / "automation" / "index.json", step.get("extra_tests", ()))
            if "chest_trace" in step:
                step["chest_chain"] = check_chest_trace(Path(step["chest_trace"]))
        if step["name"] == "controls":
            with log.open(encoding="utf-8", errors="replace") as stream:
                checked = next((m.groups() for line in stream if (m := re.search(
                    r"Checked (\d+) rows, (\d+) contexts, (\d+) modifier uses, (\d+) audio profiles, 0 errors\.", line))), None)
            if not checked or ("-RequireInput" in step["command"] and (int(checked[2]) == 0 or int(checked[3]) == 0)):
                raise ValueError("Missing successful EFValidateControls evidence")
            if step.get("trial_controls") and (not all(map(int, checked)) or int(checked[2]) < 2):
                raise ValueError("The trial needs a settings row, mapping context, two modifier uses and an audio profile")
            step["checked"] = dict(zip(("rows", "contexts", "modifiers", "profiles"), map(int, checked)))
        if step.get("archive"):
            archive = Path(step["archive"])
            files = [f for f in archive.rglob("*") if f.is_file() and f.stat().st_size > 0]
            if any(f.name.lower().startswith(("perf_sentinel_cook.", "ef_asset_"))
                   and f.suffix.lower() in (".py", ".pyc", ".pyo") for f in files):
                raise ValueError("Editor-only asset analysis tool in game archive")
            if not any(f.suffix.lower() in (".pak", ".ucas") for f in files):
                raise ValueError("Missing packaged content")
            binary = next((f for f in files if is_trial_game(f.relative_to(archive), step["host"], step["config"])), None)
            if not binary:
                raise ValueError(f'Missing packaged game executable for {step["host"]} {step["config"]}')
            step["game_binary"] = str(binary)
            step["archive_bytes"] = sum(f.stat().st_size for f in files)
            check_packaged_controls(step, files, folder)
        if step["name"] == "profiles":
            with log.open(encoding="utf-8", errors="replace") as stream:
                count = next((m[1] for line in stream
                              if (m := re.search(r"Checked (\d+) loading profiles, 0 errors\.", line))), None)
            if count is None or (int(count) == 0 and "-RequireProfiles" in step["command"]):
                raise ValueError("Missing successful EFValidateTransitions evidence")
            step["profiles_checked"] = int(count)
        step["status"] = "passed"
    except KeyboardInterrupt:
        step.update(status="failed", reason="Interrupted")
        raise
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        step.update(status="failed", reason=str(error))
    finally:
        step["seconds"] = round(time.monotonic() - started, 3)


def positive(value):
    if int(value) <= 0:
        raise argparse.ArgumentTypeError("Timeout must be a positive number of seconds")
    return int(value)


def check_perf_boundary(plugin, *, staged=False):
    """Inspect the shipping script list as well as code, without importing plugins."""
    if not plugin.is_dir():
        raise ValueError(f"Missing PerfSentinel directory: {plugin}")
    removed = re.compile(
        r"perf_sentinel_cook|compare_cook_manifests|PerfSentinelAssetMetrics|bEnableFoundationAssetMetrics|"
        r"EFAssets\s*::\s*(?:OnAssetEvent|OnAssetMetric|GetMetrics)|CookManifest|--(?:baseline-)?cook-manifest|"
        r"ReadLoadTimeProfilerProvider|CreatePackageDetailsTable|CreateExportDetailsTable|CreateRequestsTable|"
        r"cook_packages|cook_chunks|package_loads|export_loads|load_request_costs|blueprint_owners|"
        r"Packages for this request|\bOpenAsset\s*\(|\bTryLoad\s*\(|\bAssetPath\b|\basset_loading\b",
        re.IGNORECASE)
    violations = []
    found = False
    for file in plugin.rglob("*"):
        if not file.is_file():
            continue
        parts = file.relative_to(plugin).parts
        if not staged and any(name in parts for name in ("Binaries", "Intermediate", "__pycache__")):
            continue
        if file.name in ("UnrealExtendedPerfSentinel.uplugin", "perf_sentinel_analyze.py"):
            found = True
        if removed.search(file.name):
            violations.append(str(file))
            continue
        if "tests" in parts or file.suffix.lower() not in {".py", ".cs", ".cpp", ".h", ".ini", ".uplugin"}:
            continue
        for line, source in enumerate(file.read_text(encoding="utf-8-sig").splitlines(), 1):
            if removed.search(source) or (file.name.endswith(".Build.cs") and '"cook"' in source):
                violations.append(f"{file}:{line}")
                break
    if violations:
        raise ValueError("Retired PerfSentinel asset inspection code: " + ", ".join(violations))
    if not found:
        raise ValueError(f"No PerfSentinel plugin or script bundle in {plugin}")


def asset_checks(argv):
    parser = argparse.ArgumentParser(description="Offline asset tests and PerfSentinel distribution checks")
    parser.add_argument("--distribution", type=Path, help="Extracted PerfSentinel plugin or script bundle")
    args = parser.parse_args(argv)
    root = Path(__file__).resolve().parents[2]
    try:
        check_perf_boundary(root / "UnrealExtendedPerfSentinel")
        if args.distribution:
            check_perf_boundary(args.distribution.resolve(), staged=True)
        for tests in (root / "UnrealExtendedFoundation/Scripts/tests",
                      root / "UnrealExtendedPerfSentinel/Scripts/tests",
                      root / "UnrealExtendedDebug/Scripts"):
            if not any(tests.glob("test_*.py")):
                raise ValueError(f"No tests in {tests}")
            subprocess.run([sys.executable, "-B", "-m", "unittest", "discover", "-s", str(tests)],
                           cwd=root, check=True)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv and argv[0] == "--asset-checks":
        return asset_checks(argv[1:])
    parser = argparse.ArgumentParser(description=__doc__, epilog="Use --asset-checks for offline asset validation.")
    parser.add_argument("--engine-root", required=True, type=Path)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--project", type=Path)
    source.add_argument("--trial-dir", type=Path, help="Create the PlanTrial project in a new directory")
    parser.add_argument("--editor-target")
    parser.add_argument("--game-target")
    parser.add_argument("--output", type=Path, default=Path(tempfile.gettempdir()) / "PluginPlans")
    parser.add_argument("--build-timeout", type=positive, default=3600)
    parser.add_argument("--editor-timeout", type=positive, default=1200)
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--controls", action="store_true", help="Audit all configured Modular Settings scopes, device rules, input and audio assets")
    parser.add_argument("--require-controls", action="store_true", help="Require an active audio profile and input modifiers")
    parser.add_argument("--package-controls", action="store_true", help="Cook and archive both configurations in an isolated trial")
    parser.add_argument("--input-budget-us", type=positive, help="p95 batch mean per modifier chain")
    parser.add_argument("--audio-budget-us", type=positive, help="p95 batch mean per stereo block")
    parser.add_argument("--require-profiles", action="store_true")
    parser.add_argument("--playtests", action="store_true", help="Run standalone PlanTrial games using a real viewport")
    parser.add_argument("--asset-report", action="store_true", help="Compare the unified EFAssetAudit commandlet with standalone Foundation")
    parser.add_argument("--asset-trace", action="store_true", help="Record instance-scoped asset activity for each standalone playtest")
    parser.add_argument("--gameplay-trace", action="store_true", help="Save local Gameplay Event Inspector traces for each standalone playtest")
    parser.add_argument("--capture-inventory", action="store_true", help="Add a separate PerfSentinel capture to --playtests")
    parser.add_argument("--chest", action="store_true", help="Add Win64 two-player Quest, SQL reward, Save and local cloud automation")
    parser.add_argument("--game-timeout", type=positive, default=180)
    args = parser.parse_args(argv)
    if args.package_controls and not args.trial_dir:
        parser.error("--package-controls requires a fresh --trial-dir")
    if args.asset_trace and not args.playtests:
        parser.error("--asset-trace requires --playtests")
    if args.chest and not args.trial_dir:
        parser.error("--chest needs a fresh --trial-dir")
    if args.gameplay_trace and not args.playtests:
        parser.error("--gameplay-trace requires --playtests")
    if args.capture_inventory and not args.playtests:
        parser.error("--capture-inventory requires --playtests")
    if args.playtests and not args.trial_dir:
        parser.error("--playtests needs an isolated --trial-dir")
    if args.trial_dir:
        if args.skip_build or args.editor_target or args.game_target:
            parser.error("--trial-dir creates a new project with fixed targets and needs a build")
        args.project = args.trial_dir / "PlanTrial.uproject"
        args.editor_target, args.game_target = "PlanTrialEditor", "PlanTrial"
        args.require_profiles = True
    elif not args.editor_target or not args.game_target:
        parser.error("--project requires --editor-target and --game-target")
    args.output.mkdir(parents=True, exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="run-", dir=str(args.output.resolve())))
    path = folder / "summary.json"
    project, engine = args.project.resolve(), args.engine_root.resolve()
    if (engine / "Engine").is_dir():
        engine /= "Engine"
    steps = [{"name": name, "status": "skipped", "reason": "preflight or earlier interruption"}
             for name in ("editor", "development", "shipping", "automation", "profiles")]
    if args.trial_dir:
        steps.insert(3, {"name": "assets", "status": "skipped", "reason": "preflight or earlier interruption"})
    report = dict(status="failed", project=str(project), engine=str(engine), steps=steps,
                  manual_checks=MANUAL, rendering="NullRHI", dry_run=args.dry_run)
    try:
        check_perf_boundary(Path(__file__).resolve().parents[2] / "UnrealExtendedPerfSentinel")
        version = json.loads((engine / "Build" / "Build.version").read_text(encoding="utf-8-sig"))
        report["version"] = version
        if not isinstance(version, dict) or (version.get("MajorVersion"), version.get("MinorVersion")) not in ((5, 6), (5, 8), (5, 9)):
            raise ValueError("Expected UE 5.6, 5.8 or 5.9 in Engine/Build/Build.version")
        if not args.trial_dir and (project.suffix.lower() != ".uproject" or not project.is_file()):
            raise ValueError(f"Expected an existing host .uproject: {project}")
        if any(not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", t) for t in (args.editor_target, args.game_target)):
            raise ValueError("Use target names only, without extensions or build arguments")
        host, build, editor = host_tools(engine)
        report["host"] = host
        if args.chest and host != "Win64":
            raise ValueError("--chest requires Win64 for SQL Gameplay")
        if host == "Win64" and re.search(r'[&|<>^%!"]', str(build) + str(project) + str(folder)):
            raise ValueError("Windows batch build paths cannot contain shell metacharacters")
        for step in steps[:3]:
            target = args.editor_target if step["name"] == "editor" else args.game_target
            config = "Shipping" if step["name"] == "shipping" else "Development"
            # Different engine versions can build concurrently and share UBT's default Log.txt.
            build_log = folder / (step["name"] + "-ubt.txt")
            step["command"] = [str(build), target, host, config, f"-Project={project}", "-WaitMutex",
                               "-NoHotReloadFromIDE", f"-Log={build_log}"]
        base = [str(editor), str(project), "-unattended", "-nop4", "-NullRHI", "-nosplash",
                "-NoSaveConfig", "-stdout", "-FullStdOutLogOutput"]
        trial_controls = bool(args.trial_dir and (args.controls or args.require_controls or args.package_controls))
        if args.trial_dir:
            if not args.dry_run:
                prepare_trial(Path(__file__).resolve().parents[2], project.parent, args.chest, trial_controls)
            steps[3]["command"] = base + ["-run=PlanTrialAssets"] + (["-Controls"] if trial_controls else [])
        extra = CHEST_TESTS if args.chest else ()
        if args.chest:
            steps[-2]["extra_tests"] = extra
            steps[-2]["chest_trace"] = str(project.parent / "Saved" / "ChestTrial.json")
        steps[-2]["command"] = base + ["-ExecCmds=Automation RunTests " + "+".join((*SUITES, *DEVICE_TESTS, *extra)),
                                     "-TestExit=Automation Test Queue Empty",
                                     f"-ReportExportPath={folder / 'automation'}"]
        if args.input_budget_us:
            steps[-2]["command"].append(f"-EFInputBudgetUs={args.input_budget_us}")
        if args.audio_budget_us:
            steps[-2]["command"].append(f"-EFAudioBudgetUs={args.audio_budget_us}")
        steps[-1]["command"] = base + ["-run=EFValidateTransitions"]
        if args.require_profiles:
            steps[-1]["command"].append("-RequireProfiles")
        if args.asset_report:
            evidence = folder / "AssetEvidence"
            command = [sys.executable, "-B", str(Path(__file__).resolve().with_name("asset_acceptance.py")),
                       "--editor", str(editor), "--project", str(project), "--output", str(evidence)]
            steps.append(dict(name="asset-report", evidence=str(evidence), command=command,
                              status="skipped", reason="earlier interruption"))
        if args.controls or args.require_controls or args.package_controls:
            command = base + ["-run=EFValidateControls", "-AllSettings"]
            if args.require_controls or trial_controls:
                command += ["-RequireInput", "-RequireAudio"]
            steps.append(dict(name="controls", trial_controls=trial_controls, status="skipped", reason="earlier interruption", command=command))
        if args.package_controls:
            uat = engine / "Build/BatchFiles" / ("RunUAT.bat" if host == "Win64" else "RunUAT.sh")
            unrealpak = engine / "Binaries" / host / ("UnrealPak.exe" if host == "Win64" else "UnrealPak")
            for config in ("Development", "Shipping"):
                archive = folder / config
                maps = ["/Engine/Maps/Entry"]
                if config == "Development":
                    maps.extend("/Game/Maps/" + name for name in sorted(TRIAL_MAPS))
                command = [str(uat), "BuildCookRun", f"-project={project}", "-unattended", "-nop4",
                           f"-platform={host}", f"-clientconfig={config}", "-map=" + "+".join(maps),
                           "-build", "-cook", "-stage", "-pak",
                           "-skipiostore", "-package", "-archive", f"-archivedirectory={archive}"]
                steps.append(dict(name="package-" + config, host=host, config=config,
                                  archive=str(archive), unrealpak=str(unrealpak), status="skipped",
                                  reason="earlier interruption", command=command))
        if args.playtests:
            report["rendering"] = "NullRHI automation and standalone game viewport"
            for name, command in trial_games(project, engine, host, args.game_timeout, args.capture_inventory):
                if args.asset_trace:
                    command.append("--asset-trace")
                if args.gameplay_trace:
                    command.append("--gameplay-trace")
                steps.append(dict(name=name, status="skipped", reason="earlier interruption", command=command,
                                  game=True, expected_exit=int(name == "door-fault")))
        for index, step in enumerate(steps):
            if index < 3 and args.skip_build:
                step["reason"] = "--skip-build"
            elif index >= 3 and steps[0]["status"] == "failed":
                step["reason"] = "Editor build failed"
            elif step.get("archive") and any(s["status"] == "failed" for s in steps[:index]):
                step["reason"] = "Pre-package validation failed"
            elif step.get("game") and steps[3]["status"] == "failed":
                step["reason"] = "Trial asset generation failed"
            else:
                del step["reason"]
                if args.dry_run:
                    step["status"] = "planned"
                    print(json.dumps(step["command"]))
                else:
                    timeout = args.build_timeout if index < 3 or step.get("archive") else args.editor_timeout
                    execute(step, folder, args.game_timeout + 30 if step.get("game") else timeout)
            print(step["name"], step["status"], step.get("reason", ""), flush=True)
        if not any(step["status"] == "failed" for step in steps):
            report["status"] = "planned" if args.dry_run else "passed"
    except (OSError, ValueError, KeyboardInterrupt) as error:
        report["error"] = str(error) or "Interrupted"
        print(report["error"], file=sys.stderr)
    finally:
        path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(f"Summary {path}", flush=True)
    return 1 if report["status"] == "failed" else 0


if __name__ == "__main__":
    sys.exit(main())
