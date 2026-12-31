"""Keep Extended plugins on Foundation's streamable manager and review new legacy calls."""

from collections import Counter
from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[2]
BACKEND = "UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Assets/EFAssetLoading.cpp"

# The compatibility cases and their lifetimes are described in Foundation/Docs/AssetCallers.md.
LEGACY = {
    "EFPlatformSubsystem.cpp": 1,
    "EFLoadingScreenSubsystem.cpp": 1,
    "EFLoadingTransitions.cpp": 2,
    "EFObjectPoolSubsystem.cpp": 1,
    "EFSubtitleSubsystem.cpp": 3,
    "EFSubtitleAudioPlayer.cpp": 1,
    "EFSubtitleSettingsHelpers.cpp": 1,
    "EELocContextWidgets.cpp": 1,
    "EELocalizationContextProviders.cpp": 1,
    "EGASAbilitySystemComponent.cpp": 1,
    "EGAnimationSet.cpp": 1,
    "EGInteractionComponent.cpp": 1,
    "EGSoftCollisionSubsystem.cpp": 1,
    "EGPlacementSessionComponent.cpp": 1,
    "ESQLAssets.cpp": 1,
    "EAnimAssetLoading.cpp": 1,
}

DIRECT = re.compile(
    r"\bFStreamableManager\b|\b(?:GetStreamableManager|RequestAsyncLoad|LoadPackageAsync|"
    r"LoadAssetList|LoadPrimaryAssets?)\s*\("
)
PRELOAD = re.compile(r"\bEFAssets\s*::\s*Preload\s*\(")
NON_CODE = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"', re.DOTALL)


def sources():
    for plugin in sorted(ROOT.glob("UnrealExtended*")):
        if plugin.name == "UnrealExtendedSave":
            continue
        for file in (plugin / "Source").rglob("*"):
            if file.suffix.lower() not in {".cpp", ".h", ".hpp", ".inl", ".mm"}:
                continue
            if any(part.lower() in {"thirdparty", "third_party"} for part in file.parts):
                continue
            yield file, NON_CODE.sub(" ", file.read_text(encoding="utf-8-sig"))


class AssetCallerTests(unittest.TestCase):
    def test_one_streamable_manager(self):
        direct = {}
        calls = Counter()
        for file, code in sources():
            name = file.relative_to(ROOT).as_posix()
            if DIRECT.search(code):
                direct[name] = len(re.findall(r"\bRequestAsyncLoad\s*\(", code))
            if name == BACKEND or "Test" in file.stem or "Tests" in file.parts:
                continue
            count = len(PRELOAD.findall(code))
            if count:
                calls[file.name] += count
        self.assertEqual(direct, {BACKEND: 1}, "Route owned work through UEFAssetLoadSubsystem.RequestAssets")
        self.assertEqual(dict(calls), LEGACY, "Review process-scope exceptions in AssetCallers.md")

    def test_inventory_covers_legacy_sources_and_links(self):
        doc = ROOT / "UnrealExtendedFoundation/Docs/AssetCallers.md"
        body = doc.read_text(encoding="utf-8")
        for name in LEGACY:
            self.assertIn(name, body)
        for link in re.findall(r"\]\(([^)]+)\)", body):
            self.assertTrue((doc.parent / link).is_file(), link)

    def test_guard_detects_bypasses(self):
        self.assertIsNone(DIRECT.search(NON_CODE.sub(" ", '// GetStreamableManager()\nTEXT("RequestAsyncLoad(")')))
        for code in ("static FStreamableManager Extra;", "Manager->GetStreamableManager();",
                     "Auto.RequestAsyncLoad\n(Items);", "LoadPackageAsync(Url);"):
            self.assertRegex(code, DIRECT)


if __name__ == "__main__":
    unittest.main()
