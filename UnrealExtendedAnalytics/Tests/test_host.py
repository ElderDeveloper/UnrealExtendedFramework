# Copyright Moon Punch Games. All Rights Reserved.
"""Offline staging, receipt and automation tests. No Unreal process is launched."""
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Scripts"))
import verify_host as host

MAJOR, MINOR = host.required_foundation()
OLDEST = f"{MAJOR}.{MINOR}.0"
NEWER = f"{MAJOR}.{MINOR + 1}.2"


class TrialHostTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.engine = self.root / "UE 5.8"
        self.index = self.root / "index.json"
        self.trial = self.root / "Trial with spaces"
        self.foundation = self.root / host.FOUNDATION
        self.tests = ["UnrealExtendedAnalytics.Editor.Playback", "UnrealExtendedAnalytics.Runtime.Permissions"]

    def fake_foundation(self, version=OLDEST):
        host.write(self.foundation / (host.FOUNDATION + ".uplugin"), json.dumps({"VersionName": version}))
        header = self.foundation / "Source/ExtendedFoundation/Public/EFFoundationVersion.h"
        host.write(header, "".join(f"#define EF_FOUNDATION_VERSION_{key} {part}\n"
                                   for key, part in zip(("MAJOR", "MINOR", "PATCH"), version.split("."))))
        return header

    def report(self, data):
        self.index.write_text(json.dumps(data), encoding="utf-8-sig")
        return host.verify_report(self.index, self.tests)

    def cli(self, *args):
        argv = ["verify_host.py", str(self.trial), "--foundation", str(self.foundation), *map(str, args)]
        output = io.StringIO()
        with patch.object(sys, "argv", argv), redirect_stdout(output):
            host.main()
        return output.getvalue()

    def check_engine(self, version):
        for state in ("Enabled", "Disabled"):
            project = self.trial / state / "AnalyticsTrial.uproject"
            self.assertEqual(host.read_json(project)["EngineAssociation"], version)
        settings = (self.trial / "Enabled/Config/DefaultGame.ini").read_text(encoding="utf-8")
        self.assertIn("BuildLabel=host-" + version.replace(".", "") + "\n", settings)
        evidence = host.read_json(self.trial / "evidence.json")
        self.assertEqual(evidence["engineVersion"], version)
        return evidence

    def test_engine_dry_runs(self):
        self.fake_foundation()
        for version, args in (("5.8", ()), ("5.9", ("--engine-version", "5.9"))):
            self.trial = self.root / ("Preview " + version)
            with self.subTest(version=version), patch.object(host.subprocess, "run") as launch:
                output = self.cli(*args, "--pie", "--packages")
                launch.assert_not_called()
                for tool in ("UnrealBuildTool.exe", "UnrealEditor-Cmd.exe", "AutomationTool.exe"):
                    self.assertTrue(any("UE_" + version in line and tool in line for line in output.splitlines()))
                evidence = self.check_engine(version)
                self.assertEqual(evidence["status"], "prepared")
                self.assertEqual(evidence["commandsPassed"], 0)

    def test_unavailable_unsupported_and_mismatched_engines(self):
        self.fake_foundation()
        metadata = self.engine / "Engine/Build/Build.version"
        with patch.object(host.subprocess, "run") as launch:
            with self.assertRaises(FileNotFoundError):
                self.cli("--engine", self.engine, "--run", "--engine-version", "5.9")
            metadata.parent.mkdir(parents=True)
            for major, minor in ((5, 7), (5, 10), (6, 0), ("5", 9), (5, 9.0), (5, None)):
                metadata.write_text(json.dumps({"MajorVersion": major, "MinorVersion": minor}))
                with self.subTest(major=major, minor=minor), self.assertRaisesRegex(ValueError, "Build.version|Unsupported"):
                    self.cli("--engine", self.engine, "--run")
            metadata.write_text('{"MajorVersion":5,"MinorVersion":8}')
            for args in ((), ("--run",)):
                with self.assertRaisesRegex(ValueError, "does not match"):
                    self.cli("--engine", self.engine, "--engine-version", "5.9", *args)
            launch.assert_not_called()
        self.assertFalse(self.trial.exists())

    def test_recheck_project_associations_before_build(self):
        self.fake_foundation()
        projects, _, names = host.prepare(self.trial, self.foundation, engine_version="5.9")
        report = self.trial / "Automation"
        actions = host.commands(self.engine, projects, names, report)
        host.write(self.engine / "Engine/Build/Build.version", '{"MajorVersion":5,"MinorVersion":9}')
        with patch.object(host.platform, "system", return_value="Windows"), patch.object(host.subprocess, "run") as launch:
            for state, project in projects.items():
                original = project.read_text()
                project.write_text(json.dumps({**json.loads(original), "EngineAssociation": "5.8"}))
                with self.assertRaisesRegex(ValueError, state + " project does not match"):
                    host.run(self.engine, projects, names, report, actions, {})
                project.write_text(original)
            launch.assert_not_called()

    def test_run_detects_engine_from_build_version(self):
        self.fake_foundation(NEWER)
        binaries = self.engine / "Engine/Binaries"
        for tool in ("DotNET/UnrealBuildTool/UnrealBuildTool.exe", "Win64/UnrealEditor-Cmd.exe"):
            host.write(binaries / tool, "dummy")
        metadata = self.engine / "Engine/Build/Build.version"
        metadata.parent.mkdir()

        def simulate(action, *, check, timeout, shell):
            self.assertTrue(check and timeout > 0 and not shell)
            if action[0].endswith("UnrealEditor-Cmd.exe"):
                prefix = "-ExecCmds=Automation RunTests "
                names = next(arg[len(prefix):] for arg in action if arg.startswith(prefix)).split("+")
                folder = Path(next(arg.split("=", 1)[1] for arg in action if arg.startswith("-ReportExportPath=")))
                host.write(folder / "index.json", json.dumps({
                    "tests": [{"fullTestPath": name, "state": "Success"} for name in names]}))
            elif action[1] == host.TARGET:
                root = Path(next(arg.split("=", 1)[1] for arg in action if arg.startswith("-Project="))).parent
                config = action[3]
                enabled = root.name == "Enabled"
                host.write(root / "Binaries/Win64" / (config + ".target"), json.dumps({
                    "TargetName": host.TARGET, "Configuration": config, "Platform": "Win64",
                    "BuildProducts": [{"Type": "Executable", "Path": "AnalyticsTrial.exe"}],
                    "RuntimeDependencies": [], "Plugins": {host.ANALYTICS: enabled}}))
                plugins = root.as_posix() + "/Plugins"
                lines = f'"{plugins}/UnrealExtendedFoundation/Intermediate/EF.obj"\n'
                if enabled:
                    lines += (f'"{plugins}/UnrealExtendedAnalytics/Intermediate/Build/Win64/x64/'
                              f'UnrealGame/{config}/ExtendedAnalytics/Recording.obj"\n')
                host.write(root / "Intermediate/Build/Win64/x64/AnalyticsTrial" / config / "AnalyticsTrial.exe.rsp", lines)

        for minor in (8, 9):
            version = f"5.{minor}"
            self.trial = self.root / ("Run " + version)
            metadata.write_text(json.dumps({"MajorVersion": 5, "MinorVersion": minor, "PatchVersion": 2,
                                            "Changelist": 1234}), encoding="utf-8-sig")
            with self.subTest(version=version), patch.object(host.platform, "system", return_value="Windows"), \
                    patch.object(host.subprocess, "run", side_effect=simulate) as launch:
                self.cli("--engine", self.engine, "--run", "--pie")
                self.assertEqual(launch.call_count, 11)
                evidence = self.check_engine(version)
                self.assertEqual(evidence["foundation"], NEWER)
                self.assertEqual(evidence["status"], "built-and-checked")
                self.assertEqual((evidence["enginePatch"], evidence["engineChangelist"]), (2, 1234))
                self.assertEqual(evidence["testsPassed"], len(evidence["expectedTests"]) + 4)
                self.assertEqual(len(evidence["receiptChecks"]), 2)

    def test_stage_isolated_pair(self):
        self.fake_foundation()
        projects, version, names = host.prepare(self.trial, self.foundation)
        self.assertEqual(version, OLDEST)
        required = {"Editor.FoundationFormat", "Editor.Library", "Editor.Playback",
                    "Runtime.Instrumentation", "Runtime.Permissions", "Runtime.Recording",
                    "Runtime.ActionOwners", "Runtime.ProviderCoexistence"}
        self.assertTrue({"UnrealExtendedAnalytics." + name for name in required}.issubset(names))
        for state, project in projects.items():
            descriptor = host.read_json(project)
            self.assertTrue(descriptor["DisableEnginePluginsByDefault"])
            self.assertEqual(descriptor["Plugins"][1], {"Name": host.ANALYTICS, "Enabled": state == "Enabled"})
            config = (project.parent / "Config/DefaultGame.ini").read_text(encoding="utf-8")
            for flag in ("bLogSink=False", "bFileSink=False", "HttpEndpoint=\n", "bRequireConsent=True"):
                self.assertIn(flag, config)
            self.assertEqual("bEnableLocalRecording=True" in config, state == "Enabled")
            for plugin in (host.ANALYTICS, host.FOUNDATION):
                self.assertTrue((project.parent / "Plugins" / plugin / "Source").is_dir())
                self.assertFalse((project.parent / "Plugins" / plugin / "Binaries").exists())
        commands = host.commands(self.engine, projects, names, self.trial / "Automation")
        self.assertEqual(len(commands), 8)
        self.assertEqual([cmd[3] for cmd in commands[:-2]], ["Development", "Development", "Shipping"] * 2)
        self.assertEqual(commands[-2][1], str(projects["Disabled"]))
        self.assertIn("-ReportExportPath=" + str(self.trial / "DisabledAutomation"), commands[-2])
        self.assertIn("-ExecCmds=Automation RunTests " + "+".join(host.DISABLED_TESTS), commands[-2])
        self.assertEqual(commands[-1][1], str(projects["Enabled"]))
        self.assertIn("-ReportExportPath=" + str(self.trial / "Automation"), commands[-1])
        self.assertIn("-ExecCmds=Automation RunTests " + "+".join(names + host.EDITOR_TESTS), commands[-1])
        self.assertIn("-TestExit=Automation Test Queue Empty", commands[-1])
        self.assertIn("-NullRHI", commands[-1])
        with self.assertRaises(ValueError):
            host.commands(self.engine, projects, ["UnrealExtendedAnalytics.Unsafe;Quit"], self.trial / "Automation")
        with self.assertRaises(ValueError):
            host.prepare(self.trial, self.foundation)

    def test_reject_unsafe_destinations_before_writing(self):
        self.fake_foundation()
        blocked = self.foundation / "DoNotCreate"
        with self.assertRaises(ValueError):
            host.prepare(blocked, self.foundation)
        self.assertFalse(blocked.exists())
        self.trial.mkdir()
        sentinel = self.trial / "untouched"
        sentinel.write_text("kept")
        with self.assertRaises(ValueError):
            host.prepare(self.trial, self.foundation)
        self.assertEqual(sentinel.read_text(), "kept")

    def test_isolated_pie_fixture(self):
        self.fake_foundation()
        projects, _, names = host.prepare(self.trial, self.foundation, pie=True)
        fixtures = list(self.trial.rglob("EAStudioPIETests.cpp"))
        self.assertEqual(len(fixtures), 1)
        self.assertTrue(fixtures[0].is_relative_to(self.trial / "Enabled/Plugins" / host.ANALYTICS /
                                                  "Source/ExtendedAnalyticsEditor"))
        checks = host.commands(self.engine, projects, names, self.trial / "Automation", pie=True)
        self.assertEqual(len(checks), 11)
        for action, phase in zip(checks[-3:], ("Capture", "Reopen", "Travel")):
            self.assertIn("-StudioTrial", action)
            self.assertIn("-ExecCmds=Automation RunTests AnalyticsTrial.PIE." + phase, action)
            self.assertIn("-ReportExportPath=" + str(self.trial / ("PIE" + phase)), action)
        self.assertFalse(any("-StudioTrial" in command for command in checks[:-3]))

    def test_expected_tests_exclude_ui_and_comments(self):
        sample = self.root / "Source/Demo.cpp"
        host.write(sample, '''
        // IMPLEMENT_SIMPLE_AUTOMATION_TEST(Ignored, "UnrealExtendedAnalytics.Fake", EAutomationTestFlags::CommandletContext)
        IMPLEMENT_SIMPLE_AUTOMATION_TEST(UI, "UnrealExtendedAnalytics.UI.Demo", EAutomationTestFlags::EditorContext)
        IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTest,
           "UnrealExtendedAnalytics.Runtime.Check",
           EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext)
        ''')
        self.assertEqual(host.expected_tests(self.root), ["UnrealExtendedAnalytics.Runtime.Check"])
        sample.write_text("// no real test")
        with self.assertRaises(ValueError):
            host.expected_tests(self.root)

    def test_version_guard_mismatch(self):
        header = self.fake_foundation()
        self.assertEqual(host.foundation_version(self.foundation), OLDEST)
        header.write_text(f"#define EF_FOUNDATION_VERSION_MINOR {MINOR + 1}\n")
        with self.assertRaisesRegex(ValueError, "disagree"):
            host.prepare(self.trial, self.foundation)
        for version in (f"{MAJOR}.{MINOR - 1}.9", f"{MAJOR + 1}.{MINOR}.0", f"{MAJOR}.{MINOR}", "invalid", None):
            self.foundation = self.root / f"Foundation {version}"
            host.write(self.foundation / (host.FOUNDATION + ".uplugin"), json.dumps({"VersionName": version}))
            with self.subTest(version=version), self.assertRaisesRegex(ValueError, f"Use Foundation {MAJOR}.{MINOR} "):
                host.prepare(self.trial, self.foundation)
        self.assertFalse(self.trial.exists())

    def test_report_complete(self):
        entries = [{"fullTestPath": name, "state": "Success", "errors": 0} for name in self.tests]
        self.assertEqual(self.report({"tests": entries, "failed": 0, "notRun": 0}), 2)

    def test_report_incomplete_duplicate_failed_skipped(self):
        entries = [{"fullTestPath": name, "state": "Success"} for name in self.tests]
        for bad in ({}, {"tests": []}, {"tests": entries[1:]}, {"tests": entries + [entries[0]]},
                    {"tests": entries, "notRun": 1}, {"tests": entries, "failed": 1},
                    {"tests": [entries[0], dict(entries[1], errors=1)]},
                    {"tests": [entries[0], dict(entries[1], state="Fail")]},
                    {"tests": [entries[0], dict(entries[1], state="Skipped")]}):
            with self.subTest(data=bad), self.assertRaises(ValueError):
                self.report(bad)

    def receipt(self, name, extra=(), enabled=False):
        path = self.root / (name + ".target")
        path.write_text(json.dumps({
            "TargetName": host.TARGET, "Configuration": "Shipping", "Platform": "Win64",
            "Plugins": {host.ANALYTICS: enabled},
            "BuildProducts": [{"Path": "$(ProjectDir)/Binaries/Win64/AnalyticsTrial.exe", "Type": "Executable"}],
            "RuntimeDependencies": [{"Path": dependency} for dependency in extra]
        }))
        return path

    def test_receipt_differences(self):
        before = self.receipt("baseline")
        after = self.receipt("current", enabled=True)
        result = host.compare_receipts(before, after, "Shipping")
        self.assertEqual(result["configuration"], "Shipping")
        with self.assertRaises(ValueError):
            host.compare_receipts(before, after, "Development")
        with self.assertRaises(ValueError):
            host.compare_receipts(before, before, "Shipping")
        for leak in ("SQLiteCore.dll", "ExtendedAnalyticsEditor.dll", "Plugins/Analytics/Resources/Samples/Extra.csv",
                     "GameAnalytics.dll", "FirebaseAnalytics.dll", "AnalyticsUploader.exe", "UnknownPlugin.dll"):
            with self.subTest(leak=leak), self.assertRaises(ValueError):
                host.compare_receipts(before, self.receipt("leak", [leak], True), "Shipping")
        with self.assertRaises(ValueError):
            host.compare_receipts(self.receipt("old", ["sqlite3.dll"]),
                                  self.receipt("new", ["sqlite3.dll", "SQLiteCore.dll"], True), "Shipping")

    def test_ubt_build_plugins(self):
        baseline, candidate = self.receipt("baseline"), self.receipt("candidate")
        data = host.read_json(candidate)
        data["BuildPlugins"] = [host.ANALYTICS]
        candidate.write_text(json.dumps(data))
        host.compare_receipts(baseline, candidate, "Shipping")
        data["BuildPlugins"].append("UnexpectedSync")
        candidate.write_text(json.dumps(data))
        with self.assertRaises(ValueError):
            host.compare_receipts(baseline, candidate, "Shipping")

    def test_linker_evidence(self):
        projects = {}
        for state in ("Disabled", "Enabled"):
            root = self.root / state
            projects[state] = root / "AnalyticsTrial.uproject"
            response = root / "Intermediate/Build/Win64/x64/AnalyticsTrial/Shipping/AnalyticsTrial-Win64-Shipping.exe.rsp"
            base = f'"{root.as_posix()}/Plugins/'
            lines = base + 'UnrealExtendedFoundation/Intermediate/EF.obj"\n"Shared.lib"\n'
            host.write(response, lines)
        with self.assertRaises(ValueError):
            host.compare_links(projects, "Shipping")
        runtime = base + 'UnrealExtendedAnalytics/Intermediate/Build/Win64/x64/UnrealGame/Shipping/ExtendedAnalytics/'
        lines += runtime + 'EAStudioSubsystem.cpp.obj"\n'
        response.write_text(lines)
        self.assertEqual(host.compare_links(projects, "Shipping")["analyticsRuntimeObjects"], 1)
        for problem in ('"SQLiteCore.lib"', '"GameAnalytics.obj"', '@extra.rsp', '"Shared.lib"',
                        runtime.replace('/ExtendedAnalytics/', '/ExtendedAnalyticsEditor/') + 'Preview.cpp.obj"'):
            with self.subTest(problem=problem), self.assertRaises(ValueError):
                response.write_text(lines + problem)
                host.compare_links(projects, "Shipping")
        response.write_text(lines.replace('"Shared.lib"', ''))
        with self.assertRaises(ValueError):
            host.compare_links(projects, "Shipping")

    def test_stale_report_blocks_automation(self):
        self.fake_foundation()
        projects, _, names = host.prepare(self.trial, self.foundation)
        report = self.trial / "Automation"
        report.mkdir()
        actions = host.commands(self.engine, projects, names, report)
        host.write(self.engine / "Engine/Build/Build.version", '{"MajorVersion":5,"MinorVersion":8}')
        for tool in (actions[0][0], actions[-1][0]):
            host.write(Path(tool), "dummy")
        with patch.object(host.platform, "system", return_value="Windows"), patch.object(host.subprocess, "run") as launch:
            with self.assertRaisesRegex(ValueError, "fresh"):
                host.run(self.engine, projects, names, report, actions, {"commandsPassed": 0})
            launch.assert_not_called()


    def test_packages_require_runtime_only_and_matching_executables(self):
        projects = {s: self.trial / s / "AnalyticsTrial.uproject" for s in ("Enabled", "Disabled")}
        for config in host.CONFIGURATIONS:
            for state, project in projects.items():
                command = host.package_command(self.engine, project, config)
                self.assertIn("-iostore", command)
                self.assertIn("-cook" if config == "Development" else "-skipcook", command)
                output = project.parent / ("Packaged" + config) / "Windows"
                name = "AnalyticsTrial.exe" if config == "Development" else "AnalyticsTrial-Win64-Shipping.exe"
                binary = Path("Binaries/Win64") / name
                host.write(project.parent / binary, state)
                host.write(output / "AnalyticsTrial" / binary, state)
                for suffix in ("pak", "ucas", "utoc"):
                    host.write(output / f"AnalyticsTrial/Content/Paks/AnalyticsTrial-Windows.{suffix}", "container")
                host.write(output / "Manifest_NonUFSFiles_Win64.txt", "AnalyticsTrial/" + binary.as_posix())
                entries = "Engine/Content/material\tdate\n"
                if state == "Enabled":
                    entries += "AnalyticsTrial/Plugins/UnrealExtendedAnalytics/UnrealExtendedAnalytics.uplugin\tdate\n"
                    enabled = output
                host.write(output / "Manifest_UFSFiles_Win64.txt", entries)
            self.assertEqual(host.compare_packages(projects, config)["sharedUFS"], 1)
            with (enabled / "Manifest_UFSFiles_Win64.txt").open("a", encoding="utf-8") as extra:
                extra.write("AnalyticsTrial/Resources/Samples/Acceptance.jsonl\tdate\n")
            with self.assertRaisesRegex(ValueError, "cooked dependency"):
                host.compare_packages(projects, config)
            (enabled / "AnalyticsTrial" / binary).write_bytes(b"stale")
            with self.assertRaisesRegex(ValueError, "executable"):
                host.compare_packages(projects, config)


if __name__ == "__main__":
    unittest.main()
