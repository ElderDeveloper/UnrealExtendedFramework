"""Prepare an isolated Win64 PlanTrial project or verify its integration reports."""
import argparse
import json
from pathlib import Path
import shutil
import sys

import validate


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "UnrealExtendedSave/Scripts"))
try:
    from check_engines import expected_tests as expected_save_tests
finally:
    sys.path.pop(0)

EXTRA_PLUGINS = ("UnrealExtendedGameplay", "UnrealExtendedSteam", "UnrealExtendedEOS", "UnrealExtendedFirebase")
FEATURES = ("attributes", "dialogue", "director", "dynamic_actions", "effects", "interactions",
            "progression", "quests", "scenarios", "simulation")
GROUPS = (
    "UnrealExtendedGameplay.Placement",
    "UnrealExtendedGameplay.Assets",
    "ExtendedFoundation.Assets",
    "UnrealExtendedSQL.Assets",
    "UnrealExtendedSQL.Stress.Assets",
    "UnrealExtendedSQL.Editor.CookPackages",
    "PlanTrial.Chest.SingleReward",
    "PlanTrial.Chest.EventCompatibility",
    "ExtendedFoundation.Messages",
    "ExtendedFoundation.Analytics",
    "UnrealExtendedFramework.LoadingScreen.Messages",
    "UnrealExtendedSQL.Stress.Events.Messages",
    "UnrealExtendedSQLGameplay.Rules.AlarmMessages",
    "UnrealExtendedSQLGameplay.Rules.CommitMessages",
    "UnrealExtendedSave",
    "UnrealExtendedFramework.ModularSettings",
    "UnrealExtendedFirebase.Blueprints.ListenersAndLibrary",
    "UnrealExtendedFirebase.Client.RealtimeRemoteConfig",
    "UnrealExtendedFirebase.Blueprints.RemoteConfigUpdates",
    "UnrealExtendedSQLGameplay.Rules.Inspector",
    "UnrealExtendedSQLGameplay.Rules.NamedProjectSQL",
    "UnrealExtendedSQLGameplay.Items.ClearVariant",
    "UnrealExtendedSQLGameplay.Loot.GrantVariant",
    "QuestPlugin.Actions",
    "QuestPlugin.IO.AtomicGraphImport",
    "QuestPlugin.IO.RejectMalformedEdge",
    "QuestPlugin.Editor.ActionRoutes",
    "UnrealExtendedSteam.Platform",
    "UnrealExtendedSteam.Storage.OfflineState",
    "UnrealExtendedEOS.Platform",
    "UnrealExtendedEOS.Lobbies",
    "UnrealExtendedGameplay.Animation.Melee.ValidationAndReentrancy",
    "UnrealExtendedGameplay.InteractionSystem.Regression",
    "UnrealExtendedGameplay.SoftCollision",
    "UnrealExtendedGameplay.Chess.InputLifetime",
    "UnrealExtendedGameplay.Targeting.SwitchAndRelease",
    "ExtendedFoundation.GameplayTrace",
    "ExtendedFoundation.Platform",
    "UnrealExtendedSQL.Execution.Contracts",
    "UnrealExtendedSQL.Session",
    "UnrealExtendedSQL.Stress.Mapping",
    "UnrealExtendedSQL.Editor.ProjectSetup",
    "UnrealExtendedSQL.Editor.ToolHost",
    "UnrealExtendedSQL.Editor.WorldRows",
    "UnrealExtendedSQL.Window.Publication",
    "UnrealExtendedSQL.Network.Attachments",
    "UnrealExtendedSQL.Network.GuestCheckpoints",
)
# Match the standalone Save runner so a stale editor cannot silently miss a regression.
SAVE_TESTS = tuple(sorted(expected_save_tests(ROOT / "UnrealExtendedSave")))
# Require individual tests even when the Automation filter selects a whole suite.
FOUNDATION_CASES = tuple(sorted(test for test in validate.EXPECTED if test.startswith(
    ("ExtendedFoundation.Assets.", "ExtendedFoundation.Messages.", "ExtendedFoundation.Analytics."))))
REQUIRED = GROUPS + SAVE_TESTS + FOUNDATION_CASES + (
    "ExtendedFoundation.Platform.AlsoSendTo",
    "ExtendedFoundation.Platform.Lobbies.CreateFindJoin",
    "ExtendedFoundation.Platform.Lobbies.Invites",
    "QuestPlugin.Actions.Routing",
    "ExtendedFoundation.GameplayTrace.Messages",
    "UnrealExtendedFramework.ModularSettings.CommitMessages",
    "UnrealExtendedGameplay.Assets.MontageCancellation",
    "UnrealExtendedGameplay.Assets.ChessContentGroups",
    "UnrealExtendedSQL.Assets.FoundationLease",
    "UnrealExtendedFramework.ModularSettings.UnreadableFile",
    "UnrealExtendedFramework.ModularSettings.PlayerSaving",
    "UnrealExtendedFramework.ModularSettings.LocalBeforeWorld",
    "UnrealExtendedFramework.ModularSettings.LocalEdits",
    "UnrealExtendedFramework.ModularSettings.Listeners",
    "UnrealExtendedSQL.Session.ProfileAndLifecycle",
    "ExtendedFoundation.Platform.CloudFileAtOnce",
    "UnrealExtendedGameplay.Placement.Geometry",
    "UnrealExtendedGameplay.Placement.Decision",
    "UnrealExtendedGameplay.Placement.PreviewComparison",
    "ExtendedFoundation.Platform.Lobbies",
    "ExtendedFoundation.Platform.Lobbies.OverlappingCalls",
    "QuestPlugin.Actions.Trace",
    "UnrealExtendedGameplay.Placement.EditorFit",
    "UnrealExtendedGameplay.Placement.InputLifetime",
    "UnrealExtendedGameplay.Placement.TrackedPreview",
    "UnrealExtendedGameplay.SoftCollision.World",
    "UnrealExtendedEOS.Lobbies.Switch",
    "UnrealExtendedEOS.Lobbies.Lifecycle",
    "UnrealExtendedEOS.Lobbies.Lifecycle.ConfirmCreationPermission",
)
PIE = "PlanTrial.Placement.PIE"
NETWORK = "PlanTrial.Messages.NetworkPIE"


def prepare(directory):
    # The chest host already enables Rules, Items and Loot and uses local cloud storage.
    directory = directory.resolve()
    validate.prepare_trial(ROOT, directory, chest=True)
    project = directory / "PlanTrial.uproject"
    descriptor = json.loads(project.read_text(encoding="utf-8"))
    for name in EXTRA_PLUGINS:
        shutil.copytree(ROOT / name, directory / "Plugins" / name, ignore=shutil.ignore_patterns(
            "Binaries", "Intermediate", "Saved", "DerivedDataCache", "*.pyc", "__pycache__", ".vs"))
        descriptor["Plugins"].append({"Name": name, "Enabled": True})
    project.write_text(json.dumps(descriptor, indent=2) + "\n", encoding="utf-8")
    shutil.copy2(Path(__file__).parent / "Placement/PlanTrialPlacement.cpp", directory / "Source/PlanTrialEditor")
    with (directory / "Config/DefaultGame.ini").open("a", encoding="utf-8") as config:
        config.write("\n[ExtendedSQLGameplay]\n" + "".join(f"+Features={name}\n" for name in FEATURES))
    with (directory / "Config/DefaultEngine.ini").open("a", encoding="utf-8") as config:
        config.write("\n[OnlineSubsystem]\nDefaultPlatformService=Null\n\n[OnlineSubsystemSteam]\nbEnabled=False\n"
                     "\n[OnlineSubsystemEOS]\nbEnabled=False\n")
    return project


def verify(report, required):
    seen = set()
    for test in report["tests"]:
        name = test["fullTestPath"]
        if not name or name in seen or test["state"] != "Success" or test.get("errors") or any(
                entry["event"]["type"] == "Error" for entry in test.get("entries", [])):
            raise ValueError(f"Duplicate or unsuccessful test {name}")
        seen.add(name)
    if any(report.get(field, 0) for field in ("failed", "notRun", "inProcess", "skipped")) or (
            report["succeeded"] + report["succeededWithWarnings"] != len(seen)):
        raise ValueError("Automation summary disagrees with successful tests")
    missing = [key for key in required if key not in seen and (key in validate.EXPECTED or not any(n.startswith(key + ".") for n in seen))]
    if missing:
        raise ValueError(f"Missing integration tests {missing}")
    return len(seen)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    actions.add_parser("prepare").add_argument("directory", type=Path)
    actions.add_parser("filter")
    check = actions.add_parser("check")
    check.add_argument("index", type=Path)
    check.add_argument("trace", type=Path, help="ChestTrial.json from the same run")
    actions.add_parser("check-pie").add_argument("index", type=Path)
    actions.add_parser("check-network").add_argument("index", type=Path)
    args = parser.parse_args()
    try:
        if args.action == "prepare":
            print(prepare(args.directory))
        elif args.action == "filter":
            print("+".join(GROUPS))
        else:
            report = json.loads(args.index.read_text(encoding="utf-8-sig"))
            required = {"check-pie": (PIE,), "check-network": (NETWORK,)}.get(args.action, REQUIRED)
            count = verify(report, required)
            if args.action == "check":
                validate.check_chest_trace(args.trace)
            print(f"{count} tests passed, {report['succeededWithWarnings']} with warnings")
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
