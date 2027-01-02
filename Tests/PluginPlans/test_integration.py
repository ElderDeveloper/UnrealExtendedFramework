"""Check the integration report gates without launching an editor."""
import unittest

import integration


class IntegrationReport(unittest.TestCase):
    def setUp(self):
        self.report = {
            "succeeded": 1, "succeededWithWarnings": 0,
            "tests": [{"fullTestPath": "Trial.Group.One", "state": "Success", "entries": []}],
        }

    def test_group_or_exact_name(self):
        self.assertEqual(integration.verify(self.report, ("Trial.Group", "Trial.Group.One")), 1)
        for missing in ("Trial.Grou", "Trial.Group.Two"):
            with self.assertRaises(ValueError):
                integration.verify(self.report, (missing,))

    def test_asset_checks_require_new_foundation_and_consumer_tests(self):
        self.assertIn("UnrealExtendedGameplay.Assets", integration.GROUPS)
        tests = [dict(fullTestPath=name, state="Success") for name in integration.REQUIRED]
        report = dict(self.report, tests=tests, succeeded=len(tests))
        self.assertEqual(integration.verify(report, integration.REQUIRED), len(tests))
        for name in ("ExtendedFoundation.Assets.TraceIdentity", "ExtendedFoundation.Assets.Report",
                     "ExtendedFoundation.Assets.Metrics", "UnrealExtendedSQL.Assets.FoundationLease",
                     "UnrealExtendedGameplay.Assets.MontageCancellation", "UnrealExtendedGameplay.Assets.ChessContentGroups"):
            with self.subTest(missing=name), self.assertRaisesRegex(ValueError, name):
                partial = [row for row in tests if row["fullTestPath"] != name]
                integration.verify(dict(report, tests=partial, succeeded=len(partial)), integration.REQUIRED)

    def test_filter_includes_every_required_case_and_rejects_stale_builds(self):
        for name in integration.REQUIRED:
            self.assertTrue(any(name == group or name.startswith(group + ".") for group in integration.GROUPS), name)
        for case in ("SteamQuitDuringASave", "SteamCrashDuringADelete", "SteamLostList", "SaveNowInTheQueue",
                     "MalformedSlot", "InterruptedIndex", "NewGameSupersedesPendingWork", "DelayedSaveTarget",
                     "SynchronousSaveReentry", "ValueBounds", "RegistrationCallbacks", "SteamFileOwnership",
                     "ProfileSaveReentry", "ProfileBackupSurvivesRecovery", "NativeFileOwnership", "PendingFileCheck",
                     "InterruptedSteamAdoption", "SaveNowAnswersWaiting", "NumericMigration", "SteamUploadIntegrity",
                     "SteamPrefixPersistence", "IndexFileOwnership", "StaleSlotRotation", "ChangedDuringCapture", "LostSingleCopyIndex",
                     "CollectionMigration", "SteamStaleIndex", "RemoteProfileReset", "WorldRestoreReentry",
                     "VerifiedFileReads", "LargeSlotRotation", "UserIndexDuringSave", "PackForWrite", "LargeSlotTakeover",
                     "AutosaveKeepsSlot", "SlotThumbnails", "StateOfTheCall", "SaveInsideCallback", "BlankFiles", "ListFileHeld"):
            self.assertIn("UnrealExtendedSave." + case, integration.SAVE_TESTS)
        for missing in integration.SAVE_TESTS + ("UnrealExtendedFramework.ModularSettings.LocalEdits",
                                                 "UnrealExtendedFramework.ModularSettings.Listeners",
                                                 "UnrealExtendedFramework.ModularSettings.Session",
                                                 "UnrealExtendedFramework.ModularSettings.WriteQueue",
                                                 "UnrealExtendedFramework.ModularSettings.WorldConfirm",
                                                 "UnrealExtendedFramework.ModularSettings.RowSources",
                                                 "UnrealExtendedFramework.ModularSettings.EditorValidation",
                                                 "UnrealExtendedFramework.ModularSettings.Inspector",
                                                 "UnrealExtendedFramework.Input.BindingDraft"):
            cases = [{"fullTestPath": name, "state": "Success"} for name in integration.REQUIRED if name != missing]
            with self.assertRaisesRegex(ValueError, missing):
                integration.verify({"tests": cases, "succeeded": len(cases), "succeededWithWarnings": 0},
                                   integration.REQUIRED)

    def test_old_or_skipped_message_tests_cannot_satisfy_suite(self):
        for name in ("ExtendedFoundation.Messages.SourceRouting", "UnrealExtendedFramework.ModularSettings.ScopedCommits",
                     "UnrealExtendedFramework.AudioDevices.Options", "UnrealExtendedFramework.AudioDevices.VoiceRoute",
                     "QuestPlugin.Actions.DirectiveMessages", "UnrealExtendedGameplay.Actions.LegacyInteraction",
                     "UnrealExtendedPlayFab.Messages.Routing", "UnrealExtendedFirebase.Client.MessageRouting", "UnrealExtendedSQLGameplay.Rules.DomainMessages",
                     "PlanTrial.Messages.Catalog", "ExtendedFoundation.Platform.MessageLifecycle",
                     "ExtendedFoundation.Platform.WorkerCompletion", "QuestPlugin.Actions.FactMessages", "UnrealExtendedEOS.Messages.Lifecycle",
                     "UnrealExtendedSteam.Messages.Lifecycle", "UnrealExtendedPlayFab.AnalyticsSink.LoginOwnership",
                     "ExtendedFoundation.Messages.Contracts", "ExtendedFoundation.Messages.Reentrancy",
                     "ExtendedFoundation.Messages.Routing", "ExtendedFoundation.GameplayTrace.Messages"):
            self.assertIn(name, integration.REQUIRED)
            for change in ({"fullTestPath": name + ".Other"}, {"state": "Skipped"}, {"errors": 1}):
                case = dict(self.report["tests"][0], fullTestPath=name)
                case.update(change)
                with self.subTest(change=change), self.assertRaises(ValueError):
                    integration.verify(dict(self.report, tests=[case]), (name,))

    def test_reject_partial_duplicate_and_error(self):
        for update in ({"notRun": 1}, {"succeeded": 2}, {"tests": self.report["tests"] * 2, "succeeded": 2}):
            with self.assertRaises(ValueError):
                integration.verify({**self.report, **update}, ("Trial",))
        self.report["tests"][0]["entries"].append({"event": {"type": "Error"}})
        with self.assertRaises(ValueError):
            integration.verify(self.report, ("Trial",))


if __name__ == "__main__":
    unittest.main()
