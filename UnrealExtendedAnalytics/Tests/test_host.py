# Copyright Moon Punch Games. All Rights Reserved.
"""Offline staging, receipt and automation tests. No Unreal process is launched."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Scripts"))
import verify_host as host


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

    def fake_foundation(self, version="1.10.0"):
        host.write(self.foundation / (host.FOUNDATION + ".uplugin"), json.dumps({"VersionName": version}))
        header = self.foundation / "Source/ExtendedFoundation/Public/EFFoundationVersion.h"
        host.write(header, "".join(f"#define EF_FOUNDATION_VERSION_{key} {part}\n"
                                   for key, part in zip(("MAJOR", "MINOR", "PATCH"), version.split("."))))
        return header

    def report(self, data):
        self.index.write_text(json.dumps(data), encoding="utf-8-sig")
        return host.verify_report(self.index, self.tests)

    def test_stage_isolated_pair(self):
        self.fake_foundation("1.12.0")
        projects, version, names = host.prepare(self.trial, self.foundation)
        self.assertEqual(version, "1.12.0")
        required = {"Editor.FoundationFormat", "Editor.Library", "Editor.Playback",
                    "Runtime.Instrumentation", "Runtime.Permissions", "Runtime.Recording"}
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
        self.assertEqual(len(commands), 7)
        self.assertEqual([cmd[3] for cmd in commands[:-1]], ["Development", "Development", "Shipping"] * 2)
        self.assertEqual(commands[-1][1], str(projects["Enabled"]))
        self.assertIn("-ReportExportPath=" + str(self.trial / "Automation"), commands[-1])
        self.assertIn("-ExecCmds=Automation RunTest " + "+".join(names) + ";Quit", commands[-1])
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
        header = self.fake_foundation("1.9.0")
        self.assertEqual(host.foundation_version(self.foundation), "1.9.0")
        header.write_text("#define EF_FOUNDATION_VERSION_MINOR 11\n")
        with self.assertRaises(ValueError):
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
                     "GameAnalytics.dll", "FirebaseAnalytics.dll", "AnalyticsUploader.exe"):
            with self.subTest(leak=leak), self.assertRaises(ValueError):
                host.compare_receipts(before, self.receipt("leak", [leak], True), "Shipping")
        with self.assertRaises(ValueError):
            host.compare_receipts(self.receipt("old", ["sqlite3.dll"]),
                                  self.receipt("new", ["sqlite3.dll", "SQLiteCore.dll"], True), "Shipping")

    def test_stale_report_blocks_automation(self):
        self.fake_foundation("1.11.0")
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


if __name__ == "__main__":
    unittest.main()
