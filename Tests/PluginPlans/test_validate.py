"""Offline checks. Real subprocesses write synthetic UE reports into temporary directories."""
import contextlib
import io
import json
from pathlib import Path
import shlex
import sys
import tempfile
import unittest
from unittest.mock import patch

import validate


TOOL = """
import json, pathlib, sys, time
mode = pathlib.Path(__file__).with_name("mode").read_text()
args = sys.argv[1:]
if "--scenario" in args:
    fault = "--inject-door-fault" in args
    if not fault or mode != "door-crash":
        print("Saved/ExtendedDebug/Runs/Run_Test/result.json", "mismatch" if fault else "passed")
    sys.exit(int(fault))
elif args[0] == "-B" and args[1].endswith("asset_acceptance.py"):
    assert "--editor" in args and "--project" in args
    folder = pathlib.Path(args[args.index("--output") + 1])
    folder.mkdir()
    result = dict(editor="not run" if mode == "no-editor-evidence" else "passed",
                  exitCodes=[0, 0, 1, 1, 2], deltaBytes=64 * 1024 * 1024)
    (folder / "Results.json").write_text(json.dumps(result))
    (folder / "AssetReport.json").write_text(json.dumps({"schema": "Extended.AssetReport.1"}))
    if mode != "missing-summary":
        (folder / "AssetSummary.html").write_text("<html></html>")
elif "-run=PlanTrialAssets" in args:
    if mode != "no-assets":
        count = 10 if "-Controls" in args and mode != "no-controls-created" else 4
        print(f"PlanTrialAssets complete. Created {count}, preserved 0.")
elif "-run=EFValidateControls" in args:
    if mode == "empty-controls":
        print("Checked 0 rows, 0 contexts, 0 modifier uses, 0 audio profiles, 0 errors.")
    elif mode == "one-modifier":
        print("Checked 1 rows, 1 contexts, 1 modifier uses, 1 audio profiles, 0 errors.")
    elif mode != "no-controls":
        print("Checked 1 rows, 1 contexts, 2 modifier uses, 1 audio profiles, 0 errors.")
elif "-List" in args:
    print('LogPakFile: Display: Mount point ../../../PlanTrial/Content/')
    for asset in ("IA_Trial", "IMC_Trial", "SC_Trial", "Mix_Trial", "DA_TrialAudio", "DA_TrialSettings"):
        if mode == "uncooked" and asset == "IMC_Trial":
            print('LogPakFile: Display: "../../../PlanTrial/Plugins/Other/Content/Controls/IMC_Trial.uasset" offset 64')
            continue
        print(f'LogPakFile: Display: "Controls/{asset}.uasset" offset 64')
    if "Development" in pathlib.Path(args[0]).parts or mode == "shipping-map":
        for name in ("L_DepotTest", "L_Menu", "L_Harbor"):
            if mode == "missing-harbor" and name == "L_Harbor":
                print('LogPakFile: Display: "../../../Other/Content/Maps/L_Harbor.umap" offset 64')
            else:
                print(f'LogPakFile: Display: "Maps/{name}.umap" offset 64')
elif "BuildCookRun" in args:
    folder = pathlib.Path(next(a.split("=", 1)[1] for a in args if a.startswith("-archivedirectory=")))
    host = next(a.split("=", 1)[1] for a in args if a.startswith("-platform="))
    config = next(a.split("=", 1)[1] for a in args if a.startswith("-clientconfig="))
    root = folder / ("Windows" if host == "Win64" else host)
    root.mkdir(parents=True)
    (root / ("PlanTrial.exe" if host == "Win64" else "PlanTrial.sh")).write_bytes(b"launcher")
    name = "PlanTrial"
    if config == "Shipping" and mode != "wrong-config":
        name += f"-{host}-Shipping"
    if host == "Mac":
        binary = root / "PlanTrial.app/Contents/MacOS" / name
    else:
        binary = root / "PlanTrial/Binaries" / host / (name + (".exe" if host == "Win64" else ""))
    if mode != "launcher-only":
        binary.parent.mkdir(parents=True)
        binary.write_bytes(b"synthetic")
    if mode == "leaked-editor-tool":
        (folder / "ef_asset_report.py").write_text("tool")
    if mode != "no-content":
        pak = root / "PlanTrial/Content/Paks" / f"PlanTrial-{host}.pak"
        pak.parent.mkdir(parents=True)
        pak.write_bytes(b"synthetic")
elif "-run=EFValidateTransitions" in args:
    if mode != "no-commandlet":
        print("LogEFValidateTransitions: Display: Checked 1 loading profiles, 0 errors.")
elif any(a.startswith("-ReportExportPath=") for a in args):
    dest = pathlib.Path(next(a.split("=", 1)[1] for a in args if a.startswith("-ReportExportPath=")))
    dest.mkdir(parents=True, exist_ok=True)
    if mode == "timeout":
        time.sleep(30)
    if mode == "no-report":
        sys.exit(0)
    tests = [{"fullTestPath": name, "state": "Success", "errors": 0} for name in NAMES]
    if mode == "partial":
        tests.pop()
    if mode == "duplicate":
        tests.append(tests[0])
    if mode == "skipped":
        tests[-1]["state"] = "Skipped"
    if mode == "errors":
        tests[-1]["errors"] = 1
    data = {"tests": tests, "failed": int(mode == "failed"), "succeeded": 0 if mode == "mismatch" else len(tests)}
    (dest / "index.json").write_text("{" if mode == "broken" else json.dumps(data), encoding="utf-8-sig")
elif args[0] == "DemoEditor" and mode == "editor-error":
    sys.exit(7)
elif args[2] == "Shipping" and mode == "shipping-error":
    sys.exit(8)
"""


class DriverTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name) / "Host with spaces"
        self.engine = self.base / "UE" / "Engine"
        self.version = self.engine / "Build" / "Build.version"
        self.version.parent.mkdir(parents=True)
        self.set_version(6)
        self.project = self.base / "Demo.uproject"
        self.project.write_text('{"FileVersion":3}')
        self.tool = self.base / "fake.py"
        self.tool.write_text("NAMES = " + repr(sorted(validate.EXPECTED)) + "\n" + TOOL)
        self.output = self.base / "reports"
        self.args = ["--engine-root", str(self.engine.parent), "--project", str(self.project),
                     "--editor-target", "DemoEditor", "--game-target", "Demo", "--output", str(self.output)]

    def set_version(self, minor):
        self.version.write_text(json.dumps({"MajorVersion": 5, "MinorVersion": minor}), encoding="utf-8-sig")

    def invoke(self, mode, *options, failed=False):
        (self.base / "mode").write_text(mode)
        before = set(self.output.glob("*/summary.json"))
        original = validate.subprocess.Popen

        def substitute(command, **kwargs):
            if isinstance(command, str):
                command = shlex.split(command)
            if command[0] == "taskkill":
                return original(command, **kwargs)
            return original([sys.executable, str(self.tool), *command[1:]], **kwargs)

        with patch.object(validate.subprocess, "Popen", side_effect=substitute) as tool, \
             contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            result = validate.main(self.args + list(options))
        self.assertEqual(result, int(failed))
        paths = set(self.output.glob("*/summary.json")) - before
        self.assertEqual(len(paths), 1)
        report = json.loads(paths.pop().read_text(encoding="utf-8"))
        self.assertEqual(self.project.read_text(), '{"FileVersion":3}')
        self.assertEqual(report["status"] == "failed", failed)
        return report, tool.call_count

    def use_trial(self):
        trial = self.base / "PlanTrial"
        self.args = ["--engine-root", str(self.engine.parent), "--trial-dir", str(trial),
                     "--output", str(self.output)]
        return trial

    def test_isolated_trial(self):
        trial = self.use_trial()
        self.set_version(8)
        report, count = self.invoke("success")
        self.assertEqual(count, 6)
        self.assertEqual(report["steps"][3]["name"], "assets")
        self.assertIn("-RequireProfiles", report["steps"][-1]["command"])
        descriptor = json.loads((trial / "PlanTrial.uproject").read_text())
        for module in descriptor["Modules"]:
            name = module["Name"]
            self.assertTrue((trial / "Source" / name / (name + ".Build.cs")).is_file())
        for plugin in descriptor["Plugins"]:
            name = plugin["Name"]
            self.assertTrue((trial / "Plugins" / name / (name + ".uplugin")).is_file())
        self.assertFalse(list(trial.rglob("__pycache__")))
        self.assertTrue((trial / "Plugins/UnrealExtendedDebug/Tests/Integration/ExtendedInventoryTest.h").is_file())
        tags = (trial / "Config/Tags/ExtendedSettingsTags.ini").read_text()
        self.assertIn('Tag="Settings.Display.DisplayMode"', tags)
        self.assertIn('Tag="Settings.Audio.MasterVolume"', tags)
        self.assertEqual(tags.count('Tag="Settings.Controls.MouseSensitivity"'), 1)
        self.assertEqual(tags.count('Tag="Settings.Controls.MouseSensitivityX"'), 1)
        (trial / "Config/DefaultGame.ini").write_text("preserve")
        _, count = self.invoke("success", failed=True)
        self.assertEqual(count, 0)
        self.assertEqual((trial / "Config/DefaultGame.ini").read_text(), "preserve")

    def test_chest_adds_isolated_host_and_requires_real_results(self):
        trial = self.use_trial()
        with patch.object(validate, "host_tools", return_value=("Win64", Path("Build.bat"), Path("UnrealEditor-Cmd.exe"))):
            report, _ = self.invoke("success", "--chest", failed=True)
        self.assertIn("PlanTrial.Chest.SingleReward", report["steps"][4]["reason"])
        self.assertIn("UnrealExtendedSQLGameplay.Rules.Inspector", report["steps"][4]["reason"])
        descriptor = json.loads((trial / "PlanTrial.uproject").read_text())
        names = {plugin["Name"] for plugin in descriptor["Plugins"] if plugin["Enabled"]}
        self.assertTrue(set(validate.CHEST_PLUGINS) <= names)
        self.assertTrue((trial / "Source/PlanTrialEditor/PlanTrialChest.cpp").is_file())
        self.assertIn("bLocalProviderCloudStorage=True", (trial / "Config/DefaultGame.ini").read_text())
        self.assertFalse({"UnrealExtendedSteam", "UnrealExtendedEOS", "UnrealExtendedFirebase"} & names)

    def test_chest_proof_rejects_split_chains_and_repeated_payout(self):
        path = self.base / "ChestTrial.json"
        with self.assertRaises(ValueError):
            validate.check_chest_trace(path)
        rows = [dict(id="9007199254740993", stage=stage, playtest="ChestTrial", attempt=1, step=2, outcome="Changed")
                for stage in ("Quest.Objective", "SQL.Result", "SQL.Reward", "SQL.Inventory", "Save.Local", "Cloud.Result")]
        for number, channel in enumerate(("Extended.Message.GameplayAction", "Extended.Quest.RunChanged",
                                          "Extended.SQLGameplay.RewardCommitted", "Extended.SQLGameplay.InventoryChanged"), 1):
            rows.append(dict(rows[0], stage="Bus", chainId=rows[0]["id"], originVersion=1, scope="Game",
                             player="Remote", channel=channel, outcome="Accepted", delivered=1,
                             publicationId=str(number), parentPublicationId="0" if number == 1 else "1"))
        rows.append(dict(rows[1], outcome="Duplicate"))

        def check(events, dropped=0):
            path.write_text(json.dumps(dict(version=1, dropped=dropped, events=events)))
            return validate.check_chest_trace(path)

        self.assertEqual(check(rows), "9007199254740993")
        for change in (dict(player="Local.0"), dict(delivered=0), dict(parentPublicationId="4"),
                       dict(step=3), dict(scope="Editor"), dict(chainId="123"), dict(outcome="Rejected")):
            with self.subTest(change=change), self.assertRaises(ValueError):
                check(rows[:6] + [dict(rows[6], **change)] + rows[7:])
        for broken in (rows[:6] + rows[7:], rows + [rows[7]], rows[:-1], rows + [rows[2]], rows[:-1] + [dict(rows[-1], id="3")],
                       rows[:-1] + [dict(rows[-1], step=3)]):
            with self.assertRaises(ValueError):
                check(broken)
        with self.assertRaises(ValueError):
            check(rows, dropped=1)

    def test_trial_requires_generated_maps(self):
        trial = self.use_trial()
        self.invoke("success", "--dry-run")
        self.assertFalse(trial.exists())
        report, count = self.invoke("no-assets", "--playtests", failed=True)
        self.assertEqual(count, 6)
        self.assertEqual(report["steps"][-1]["status"], "skipped")
        self.assertEqual(report["steps"][3]["status"], "failed")

    def test_asset_report_compares_editor_and_standalone_results(self):
        report, _ = self.invoke("success", "--asset-report")
        step = report["steps"][-1]
        self.assertEqual(step["name"], "asset-report")
        self.assertEqual(step["asset_result"]["editor"], "passed")
        self.assertEqual(step["command"][step["command"].index("--project") + 1], str(self.project))
        for mode in ("no-editor-evidence", "missing-summary"):
            with self.subTest(mode=mode):
                report, _ = self.invoke(mode, "--asset-report", "--skip-build", failed=True)
                self.assertEqual(report["steps"][-1]["status"], "failed")

    def test_missing_asset_evidence_blocks_packaging(self):
        self.use_trial()
        report, _ = self.invoke("no-editor-evidence", "--asset-report", "--package-controls", failed=True)
        self.assertEqual([s["status"] for s in report["steps"][-2:]], ["skipped", "skipped"])

    def test_no_editor_analysis_scripts_in_game(self):
        self.use_trial()
        report, _ = self.invoke("leaked-editor-tool", "--package-controls", failed=True)
        self.assertIn("Editor-only asset analysis tool", report["steps"][-2]["reason"])

    def test_asset_trace_is_independent_of_gameplay_trace(self):
        self.use_trial()
        report, _ = self.invoke("success", "--playtests", "--asset-trace")
        for step in report["steps"]:
            self.assertEqual("--asset-trace" in step["command"], bool(step.get("game")))
            self.assertNotIn("--gameplay-trace", step["command"])

    def test_gameplay_trace_uses_each_standalone_run(self):
        self.use_trial()
        report, _ = self.invoke("success", "--playtests", "--capture-inventory", "--gameplay-trace")
        for step in report["steps"]:
            self.assertEqual("--gameplay-trace" in step["command"], bool(step.get("game")))
        self.assertIn("--capture", report["steps"][-1]["command"])

    def test_trial_games_with_separate_capture(self):
        self.use_trial()
        report, count = self.invoke("success", "--playtests", "--capture-inventory")
        self.assertEqual(count, 13)
        games = report["steps"][6:]
        self.assertEqual([s["name"] for s in games], ["door-fault", "door", "InventorySameMap", "InventoryHoldLifecycle",
                                                     "InventoryMenu", "InventoryHarbor", "InventoryHarbor-trace"])
        self.assertEqual(games[0]["exit_code"], 1)
        self.assertIn("mismatch", games[0]["result"])
        self.assertTrue(all("-NullRHI" not in s["command"] for s in games))
        self.assertTrue(all("--gameplay-trace" not in s["command"] for s in games))
        self.assertEqual([s["name"] for s in games if "--capture" in s["command"]], ["InventoryHarbor-trace"])

    def test_door_crash_cannot_impersonate_the_expected_mismatch(self):
        self.use_trial()
        report, _ = self.invoke("door-crash", "--playtests", failed=True)
        self.assertEqual(report["steps"][6]["exit_code"], 1)
        self.assertEqual(report["steps"][6]["status"], "failed")

    def test_controls_require_evidence(self):
        report, _ = self.invoke("success", "--require-controls", "--input-budget-us", "5", "--audio-budget-us", "100")
        self.assertEqual(report["steps"][-1]["checked"]["modifiers"], 2)
        cmd = report["steps"][3]["command"]
        self.assertIn("-EFInputBudgetUs=5", cmd)
        self.assertIn("-EFAudioBudgetUs=100", cmd)
        self.assertNotIn("UnrealExtendedFramework.AudioDevices.OutputRecovers", " ".join(cmd))
        self.invoke("no-controls", "--controls", failed=True)

    def test_controls_archive_both(self):
        trial = self.use_trial()
        report, _ = self.invoke("success", "--package-controls")
        self.assertEqual([s["name"] for s in report["steps"][-2:]], ["package-Development", "package-Shipping"])
        self.assertTrue(all(s.get("archive_bytes", 0) for s in report["steps"][-2:]))

        self.assertIn("-Controls", report["steps"][3]["command"])
        self.assertIn("-RequireAudio", report["steps"][-3]["command"])
        self.assertIn("-AllSettings", report["steps"][-3]["command"])
        self.assertIn("bEnableRenderSettings=True", (trial / "Config/DefaultGame.ini").read_text())
        self.assertIn("DA_TrialAudio.DA_TrialAudio", (trial / "Config/DefaultGame.ini").read_text())
        self.assertIn("bUseIoStore=False\nbUseZenStore=False", (trial / "Config/DefaultGame.ini").read_text())
        for step in report["steps"][-2:]:
            self.assertEqual(set(step["packaged_controls"]), validate.CONTROL_ASSETS)
            self.assertTrue(Path(step["game_binary"]).is_file())
            maps = next(arg for arg in step["command"] if arg.startswith("-map="))
            expected = validate.TRIAL_MAPS if step["name"] == "package-Development" else set()
            self.assertEqual(set(step["packaged_trial_maps"]), expected)
            self.assertEqual(set(maps[5:].split("+")), {"/Engine/Maps/Entry"} | {"/Game/Maps/" + m for m in expected})

    def test_controls_game_paths(self):
        for host, directory, ext in (
            ("Win64", "Windows/PlanTrial/Binaries/Win64", ".exe"),
            ("Linux", "Linux/PlanTrial/Binaries/Linux", ""),
            ("Mac", "Mac/PlanTrial.app/Contents/MacOS", ""),
        ):
            with self.subTest(host=host):
                dev = Path(directory) / ("PlanTrial" + ext)
                ship = Path(directory) / (f"PlanTrial-{host}-Shipping" + ext)
                self.assertTrue(validate.is_trial_game(dev, host, "Development"))
                self.assertTrue(validate.is_trial_game(ship, host, "Shipping"))
                self.assertFalse(validate.is_trial_game(dev, host, "Shipping"))
                self.assertFalse(validate.is_trial_game(ship, host, "Development"))
                self.assertFalse(validate.is_trial_game(Path(ship.name), host, "Shipping"))

    def test_controls_reject_windows_launcher_alone(self):
        self.use_trial()
        with patch.object(validate, "host_tools", return_value=("Win64", Path("Build.bat"), Path("UnrealEditor-Cmd.exe"))):
            report, _ = self.invoke("launcher-only", "--package-controls", failed=True)
        self.assertIn("Missing packaged game executable for Win64 Development", report["steps"][-2]["reason"])

    def test_controls_reject_development_binary_in_shipping(self):
        self.use_trial()
        report, _ = self.invoke("wrong-config", "--package-controls", failed=True)
        self.assertEqual(report["steps"][-2]["status"], "passed")
        self.assertIn("Shipping", report["steps"][-1]["reason"])

    def test_controls_only_match_project_content(self):
        listing = [
            'LogPakFile: Display: "../../../PlanTrial/Content/Controls/IA_Trial.uasset" offset 64',
            'LogPakFile: Display: "PlanTrial/Content/Controls/IMC_Trial.uasset" offset 64',
            'LogPakFile: Display: "../../../PlanTrial/Content/Maps/L_Menu.umap" offset 64',
            'LogPakFile: Display: Mount point: "../../../PlanTrial/Content/"',
            'LogPakFile: Display: controls/sc_trial.uasset offset 64',
            r'LogPakFile: Display: "Maps\L_Harbor.umap" offset 64',
            'LogPakFile: Display: Mount point ../../../Other/Content/',
            'LogPakFile: Display: "Controls/Mix_Trial.uasset" offset 64',
            'LogPakFile: Display: "../../../PlanTrial/Plugins/Other/Content/Controls/Mix_Trial.uasset" offset 64',
            'LogPakFile: Display: "Maps/L_DepotTest.umap" offset 64',
        ]
        self.assertEqual(list(validate.listed_trial_content(listing)), [
            ("IA_Trial", None), ("IMC_Trial", None), (None, "L_Menu"),
            ("SC_Trial", None), (None, "L_Harbor"),
        ])

    def test_controls_do_not_share_mount_points_across_paks(self):
        step = {"name": "package-Shipping", "unrealpak": "UnrealPak"}
        paks = [self.base / "a.pak", self.base / "b.pak"]

        def list_pak(command, stdout, **kwargs):
            if command[1] == str(paks[0]):
                stdout.write(b"Mount point ../../../PlanTrial/Content/\n")
            else:
                for name in validate.CONTROL_ASSETS:
                    stdout.write(f'"Controls/{name}.uasset" offset 64\n'.encode())
            return validate.subprocess.CompletedProcess(command, 0)

        with patch.object(validate.subprocess, "run", side_effect=list_pak):
            with self.assertRaisesRegex(ValueError, "Missing cooked controls"):
                validate.check_packaged_controls(step, paks, self.base)
        self.assertEqual(step["packaged_controls"], [])

    def test_controls_require_two_modifier_uses_only_in_trial(self):
        report, _ = self.invoke("one-modifier", "--require-controls")
        self.assertEqual(report["steps"][-1]["checked"]["modifiers"], 1)
        self.use_trial()
        report, _ = self.invoke("one-modifier", "--controls", failed=True)
        self.assertIn("two modifier uses", report["steps"][-1]["reason"])

    def test_trial_maps_only_ship_in_development(self):
        self.use_trial()
        report, _ = self.invoke("shipping-map", "--package-controls", failed=True)
        self.assertIn("Test maps in Shipping", report["steps"][-1]["reason"])

    def test_missing_development_map_blocks_shipping(self):
        self.use_trial()
        report, _ = self.invoke("missing-harbor", "--package-controls", failed=True)
        self.assertIn("Missing Development maps: L_Harbor", report["steps"][-2]["reason"])
        self.assertEqual(report["steps"][-1]["status"], "skipped")

    def test_controls_reject_archive_without_cooked_mapping(self):
        self.use_trial()
        report, _ = self.invoke("uncooked", "--package-controls", failed=True)
        self.assertIn("IMC_Trial", report["steps"][-2]["reason"])

    def test_controls_reject_an_empty_trial(self):
        self.use_trial()
        report, _ = self.invoke("empty-controls", "--package-controls", failed=True)
        self.assertEqual(report["steps"][-3]["status"], "failed")
        self.assertEqual(report["steps"][-2]["status"], "skipped")

    def test_controls_reject_missing_generated_fixtures(self):
        self.use_trial()
        report, _ = self.invoke("no-controls-created", "--controls", failed=True)
        self.assertEqual(report["steps"][3]["status"], "failed")

    def test_controls_archive_rejects_missing_content(self):
        self.use_trial()
        report, _ = self.invoke("no-content", "--package-controls", failed=True)
        self.assertIn("Missing packaged content", report["steps"][-2]["reason"])
        self.assertEqual(report["steps"][-1]["status"], "skipped")

    def test_render_and_device_checks_share_the_validation_plan(self):
        required = {
            "UnrealExtendedFramework.ModularSettings." + name
            for name in ("MonitorModes", "UnconfirmedChange", "LocalPersistence", "LocalEdits", "Listeners", "PlayerConfirm", "PlayerProfile",
                         "FieldOfView", "UIScale", "Language", "WorldConfirm", "RowSources", "WriteQueue",
                         "Session", "EditorValidation", "Inspector")
        }
        required.add("UnrealExtendedFramework.Input.PlayerStorage")
        required.add("UnrealExtendedFramework.Input.BindingDraft")
        required.update("UnrealExtendedFramework.Rendering." + name for name in
                        ("ResolutionMath", "Recommendations", "ModePolicy", "ModularRows", "Inspector"))
        self.assertFalse(required - validate.EXPECTED, required - validate.EXPECTED)

    def test_suite_floor_matches_declared_automation(self):
        root = Path(__file__).resolve().parents[2]
        files = [path for plugin in ("Foundation", "Framework", "PerfSentinel", "Debug")
                 for path in (root / ("UnrealExtended" + plugin) / "Source").rglob("*.cpp")]
        source = "\n".join(path.read_text(encoding="utf-8-sig") for path in files)
        for name in validate.EXPECTED:
            self.assertIn('"' + name + '"', source, name)

    def test_complete_build_and_evidence(self):
        report, count = self.invoke("success", "--require-profiles")
        self.assertEqual(count, 5)
        steps = report["steps"]
        self.assertEqual([s["command"][1:4] for s in steps[:3]], [
            ["DemoEditor", report["host"], "Development"],
            ["Demo", report["host"], "Development"],
            ["Demo", report["host"], "Shipping"],
        ])
        self.assertIn("-Project=" + str(self.project), steps[0]["command"])
        for step in steps[:3]:
            self.assertIn("-Log=" + str(Path(step["log"]).with_name(step["name"] + "-ubt.txt")), step["command"])
        self.assertEqual(set(steps[3]["passed_tests"]), validate.EXPECTED)
        self.assertIn("-NullRHI", steps[3]["command"])
        self.assertIn("-RequireProfiles", steps[4]["command"])
        self.assertEqual(steps[4]["profiles_checked"], 1)
        self.assertTrue(report["manual_checks"])

    def test_skip_and_dry_run(self):
        self.set_version(8)
        report, count = self.invoke("success", "--skip-build")
        self.assertEqual(count, 2)
        self.assertEqual([x["status"] for x in report["steps"][:3]], ["skipped"] * 3)
        report, count = self.invoke("success", "--dry-run")
        self.assertEqual(count, 0)
        self.assertEqual(report["status"], "planned")
        self.assertTrue(all(s["status"] == "planned" for s in report["steps"]))

    def test_ue59_build_plan(self):
        self.set_version(9)
        report, count = self.invoke("success", "--dry-run")
        self.assertEqual(count, 0)
        self.assertEqual(report["version"]["MinorVersion"], 9)
        self.assertEqual([s["command"][3] for s in report["steps"][:3]],
                         ["Development", "Development", "Shipping"])

    def test_preflight(self):
        self.set_version(7)
        report, count = self.invoke("success", failed=True)
        self.assertEqual(count, 0)
        self.assertTrue(all(s["status"] == "skipped" for s in report["steps"]))
        self.set_version(8)
        for options in (["--project", "missing.uproject"], ["--editor-target=-Bad=Argument"]):
            with self.subTest(options=options):
                _, count = self.invoke("success", *options, failed=True)
                self.assertEqual(count, 0)

    def test_windows_quoting(self):
        text = validate.windows_editor_command(["Editor Cmd.exe", "A Project.uproject",
                                                "-ExecCmds=Automation RunTests Group", "-NullRHI"])
        self.assertEqual(text, '"Editor Cmd.exe" "A Project.uproject" -ExecCmds="Automation RunTests Group" -NullRHI')

    def test_zero_exit_does_not_hide_missing_evidence(self):
        self.invoke("success", "--skip-build")
        for mode in ("no-report", "partial", "duplicate", "broken", "skipped", "errors", "failed", "mismatch", "no-commandlet"):
            with self.subTest(mode=mode):
                report, _ = self.invoke(mode, "--skip-build", failed=True)
                step = report["steps"][4 if mode == "no-commandlet" else 3]
                self.assertEqual(step["exit_code"], 0)
                self.assertEqual(step["status"], "failed")

    def test_build_failure_does_not_run_stale_editor(self):
        report, count = self.invoke("editor-error", failed=True)
        self.assertEqual(count, 3)
        self.assertEqual(report["steps"][0]["exit_code"], 7)
        self.assertEqual(report["steps"][-1]["status"], "skipped")
        report, count = self.invoke("shipping-error", failed=True)
        self.assertEqual(count, 5)
        self.assertEqual(report["steps"][-1]["status"], "passed")

    def test_deadline(self):
        report, _ = self.invoke("timeout", "--skip-build", "--editor-timeout", "1", failed=True)
        self.assertIn("timed out", report["steps"][3]["reason"])
        self.assertEqual(report["steps"][4]["status"], "passed")


if __name__ == "__main__":
    unittest.main()
