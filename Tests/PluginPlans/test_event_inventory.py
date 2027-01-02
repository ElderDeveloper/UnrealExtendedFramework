"""Failures must be actionable without an Unreal checkout."""
import json
import re
import shutil
import subprocess
import tempfile
from pathlib import Path
import unittest

import event_inventory as events


class EventInventory(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        plugin = self.root / "Example"
        module = plugin / "Source" / "ExampleRuntime"
        module.mkdir(parents=True)
        self.descriptor = plugin / "Example.uplugin"
        self.descriptor.write_text(json.dumps({"Modules": [{"Name": "ExampleRuntime", "Type": "Runtime"}]}))
        (module / "ExampleRuntime.Build.cs").touch()
        self.code = module / "Progress.cpp"
        self.sample = """
            UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag, "Extended.Example.Progress");
            EFMessages::Register<FProgress>(TEXT("Extended.Example.Progress"), TEXT("ExampleRuntime"));
            EFMessages::UnregisterOwner(TEXT("ExampleRuntime"));
            FProgress Progress;
            Bus->PublishFrom(this, Tag, Progress);
            // Bus->PublishFrom(this, Tag, Progress);
        """
        self.code.write_text(self.sample)
        self.reviewed = events.scan(self.root)
        self.assertEqual(sum(row.startswith("channel ") for row in self.reviewed), 1)

    def test_duplicate_site_wrong_contract_or_missing_plugin(self):
        for edit in (self.sample + "OldUI->PublishFrom(this, Tag, Progress);",
                     self.sample.replace("FProgress Progress", "FUnrelated Progress"),
                     self.sample.replace("<FProgress>", "<FOther>"),
                     self.sample.replace("Extended.Example.Progress", "Extended.Example.Score"),
                     self.sample.replace("Register<FProgress>", "RegisterSignal")):
            with self.subTest(edit=edit), self.assertRaises(ValueError):
                self.code.write_text(edit)
                events.verify(events.scan(self.root), self.reviewed)
        self.descriptor.unlink()
        with self.assertRaises(ValueError):
            events.verify(events.scan(self.root), self.reviewed)

    def test_owners_native_tags_shutdown_and_second_bus(self):
        for edit in (self.sample.replace("ExampleRuntime", "OwnerMissing"),
                     self.sample.replace("UE_DEFINE_GAMEPLAY_TAG_STATIC", "UNDEFINED"),
                     self.sample.replace("UnregisterOwner", "Ignore"),
                     self.sample * 2, self.sample + "class UOtherMessageBus : public UObject {};",
                     self.sample + "class UGameplayEventDispatcher final : public UObject {};"):
            with self.subTest(edit=edit), self.assertRaises(ValueError):
                self.code.write_text(edit)
                events.scan(self.root)

    def test_source_filters_and_legacy_hooks(self):
        extra = """
            Bus->RegisterListenerFrom<FProgress>(Detector, Tag, Callback, this);
            Detector->OnDeviceChanged.AddUObject(this, &Widget::Refresh);
            Audio->OnVoiceRouteChanged.AddUniqueDynamic(this, &Settings::Refresh);
            Audio->OnActiveAudioDeviceChanged.AddDynamic(this, &Inspector::Changed);
            Platform->NotifyMatchFound(TEXT("Example"));
            DispatchListenerMessage(EFBTags::Updated, Progress);
        """
        self.code.write_text(self.sample + extra)
        reviewed = events.scan(self.root)
        for token in ("RegisterListenerFrom", "compat:OnDeviceChanged", "compat:OnVoiceRouteChanged",
                      "compat:OnActiveAudioDeviceChanged", "NotifyMatchFound", "DispatchListenerMessage"):
            self.assertEqual(sum(token in row for row in reviewed), 1)
        wrapped = extra.replace("Detector, Tag", "\n                Detector,\n                Tag")
        self.code.write_text(self.sample + wrapped)
        events.verify(events.scan(self.root), reviewed)
        for change in (extra.replace("Detector, Tag", "Other, Tag"),
                       wrapped.replace("Tag, Callback", "OtherTag, Callback"),
                       extra + "Detector->OnDeviceChanged.AddLambda(Handler);"):
            with self.assertRaises(ValueError):
                self.code.write_text(self.sample + change)
                events.verify(events.scan(self.root), reviewed)
        self.code.write_text(self.sample + """
            class UQuestSignals {
                void Subscribe(const FGameplayTagQuery& Query, FCallback Callback);
                void Dispatch(FGuid Run, const FEvent& Event);
            };
        """)
        with self.assertRaisesRegex(ValueError, "independent tag subscriptions"):
            events.scan(self.root)

    def test_bridge_calls_and_embedded_test_code(self):
        self.code.write_text(self.sample + """
            #if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
            #if WITH_EDITOR
            Bus->PublishFrom(this, Tag, TestOnly);
            #endif
            #else
            Publish(ESGMessages::QuestChanged);
            #endif
            EFLoadingTransitions::Publish(this, EFFrameworkMessages::LoadingFinished, Done);
        """)
        rows = events.scan(self.root)
        self.assertFalse(any("TestOnly" in row for row in rows))
        self.assertTrue(any("QuestChanged" in row for row in rows))
        self.assertTrue(any("LoadingFinished" in row for row in rows))

    def test_signals_aliases_and_platform_bridges(self):
        signal = self.sample.replace("Register<FProgress>", "RegisterSignal").replace(", Progress);", ", FInstancedStruct());")
        self.code.write_text(signal + """
            Platform->NotifyOverlayChanged(TEXT("Example"), true);
            EFPlatformPrivate::SendOnBus(*this, Platform::Channel,
                FPayload{ Name, Value });
        """)
        rows = events.scan(self.root)
        self.assertIn("channel Extended.Example.Progress ExampleRuntime Signal", rows)
        self.assertTrue(any("NotifyOverlayChanged(" in row for row in rows))
        self.assertTrue(any("SendOnBus(*this,Platform::Channel,FPayload{" in row for row in rows))
        for edit in (signal + self.sample, signal + self.sample.replace("Example.Progress", "Example.PROGRESS"),
                     signal.replace('TEXT("Extended.Example.Progress")', "Dynamic"),
                     signal + 'UE_DEFINE_GAMEPLAY_TAG_STATIC(Alias, "Extended.Example.Progress");',
                     signal + "class UEventHub : public UObject {};"):
            with self.subTest(edit=edit), self.assertRaises(ValueError):
                self.code.write_text(edit)
                events.scan(self.root)

    def test_version_and_shipping_boundary(self):
        foundation = events.ROOT / "UnrealExtendedFoundation"
        plugin = json.loads((foundation / "UnrealExtendedFoundation.uplugin").read_text())
        header = (foundation / "Source/ExtendedFoundation/Public/EFFoundationVersion.h").read_text()
        self.assertEqual(len(plugin["VersionName"].split(".")), 3)
        for suffix, part in zip(("MAJOR", "MINOR", "PATCH"), plugin["VersionName"].split(".")):
            self.assertRegex(header, rf"#define EF_FOUNDATION_VERSION_{suffix} {part}\b")
        types = {entry["Name"]: entry["Type"] for entry in plugin["Modules"]}
        self.assertEqual(types["ExtendedFoundationNodes"], "UncookedOnly")
        self.assertEqual(types["ExtendedFoundationEditor"], "Editor")
        trace = (foundation / "Source/ExtendedFoundation/Public/Messages/EFGameplayTrace.h").read_text()
        self.assertLess(trace.index("#if !UE_BUILD_SHIPPING"), trace.index("struct FEFGameplayTraceEntry"))

    def test_plugins_require_their_foundation_once(self):
        """A plugin is built with the Foundation beside it. It keeps no code for older ones."""
        for plugin in sorted(events.ROOT.glob("UnrealExtended*")):
            if plugin.name in {"UnrealExtendedFoundation", "UnrealExtendedSave"}:
                continue
            with self.subTest(plugin=plugin.name):
                code = [path.read_text(encoding="utf-8-sig", errors="replace") for path in (plugin / "Source").rglob("*")
                        if path.suffix in {".cpp", ".h", ".inl"}]
                self.assertFalse(any("EF_FOUNDATION_VERSION_AT_LEAST" in text for text in code))
                required = {found for text in code for found in re.findall(r"EF_REQUIRE_FOUNDATION_VERSION\((\d+, \d+), ", text)}
                self.assertEqual(len(required), 1)

    @unittest.skipUnless(shutil.which("c++"), "C++ compiler required for the portable RPC policy")
    def test_real_notice_policy(self):
        source = self.root / "test.cpp"
        source.write_text("""
            #include "EFNoticePolicy.h"
            #include <cassert>
            int main() {
                using namespace EFNoticePolicy;
                assert(!Accept(false, true, 1, 1, 0));
                assert(!Accept(true, false, 1, 1, 0));
                assert(!Accept(true, true, Version + 1, 1, 0));
                for (long long value = -1; value < 5; ++value)
                    assert(Accept(true, true, Version, value, 2) == (value > 2));
                int count = 0;
                double start = 0;
                for (int i = 0; i < PerSecond; ++i) assert(Reserve(0.5, start, count));
                assert(!Reserve(0.999, start, count));
                assert(Reserve(1., start, count) && count == 1);
                assert(Accept(true, true, Version, 1, 0));
            }
        """)
        folder = events.ROOT / "UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Messages"
        binary = self.root / "policy"
        subprocess.run(["c++", "-std=c++17", "-Wall", "-Werror", "-I", str(folder),
                        str(source), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    unittest.main()
