#!/usr/bin/env python3
# Copyright Moon Punch Games. All Rights Reserved.
"""Compile isolated production code with Foundation headers and minimal Unreal stand-ins."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT/"Tests"/"Runtime"
CORE = ROOT/"Source"/"ExtendedMeta"
FOUNDATION = ROOT.parent/"UnrealExtendedFoundation"/"Source"/"ExtendedFoundation"/"Public"


def extract_requests(out):
    # Keep the source of truth in the plugin. Preserve line numbers for diagnostics.
    path = CORE/"Private"/"EMetaSubsystem.cpp"
    source = path.read_text(encoding="utf-8")
    blocks = ["namespace EMeta {\n"]
    for start, stop in (
        ("    static bool MeasurementOperation", "UEMetaSubsystem* UEMetaSubsystem::Get"),
        ("FGuid UEMetaSubsystem::Execute", "bool UEMetaSubsystem::IsMeasurementActive"),
    ):
        first = source.index(start)
        end = source.index(stop, first)
        line = source.count("\n", 0, first) + 1
        blocks.append(f'#line {line} "EMetaSubsystem.cpp"\n' + source[first:end])
    (out/"Requests.inl").write_text("".join(blocks), encoding="utf-8")
    # Use Foundation's actual kind selection, lookup and provider-id fallback.
    provider = FOUNDATION.parent/"Private"/"Platform"/"EFPlatformProvider.cpp"
    source = provider.read_text(encoding="utf-8")
    start = source.index("const TArray<FEFPlatformCatalogEntry>& UEFPlatformCatalog::GetEntries")
    end = source.index("FName UEFPlatformCatalog::FromProviderId", start)
    (out/"Catalog.inl").write_text(source[start:end], encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxx", default=os.environ.get("CXX","c++"))
    parser.add_argument("--sanitize", action="store_true", help="Use AddressSanitizer and UBSan on Linux")
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="emeta-runtime-") as directory:
        out = Path(directory)
        for header in ("EFAnalyticsTypes","EFResult","EMetaTypes","EFAssetLoadTypes","EFPlatformCatalog"):
            (out/(header+".generated.h")).touch()
        # CatalogFixture.h supplies the small part of the engine and loader used by this test.
        for name in ("EMetaSubsystem", "Assets/EFAssetLoadSubsystem", "Engine/GameInstance", "Engine/DataAsset",
                     "Platform/EFPlatformSettings", "Platform/EFPlatformTypes", "UObject/SoftObjectPath"):
            header = out/(name+".h")
            header.parent.mkdir(parents=True, exist_ok=True)
            header.touch()
        extract_requests(out)
        flags = ["-std=c++20","-Wall","-Wextra","-Werror","-Wno-unused-parameter"]
        if options.sanitize:
            flags += ["-fsanitize=address,undefined","-fno-sanitize-recover=all","-no-pie"]
        flags += ["-I"+str(path) for path in (out, FIXTURES, CORE/"Private", CORE/"Public", FOUNDATION)]
        for test, shipping in (("Sink",0),("Lifecycle",0),("Lifecycle",1)):
            exe = out/(test+str(shipping))
            subprocess.run([options.cxx,*flags,f"-DUE_BUILD_SHIPPING={shipping}",FIXTURES/(test+".cpp"),"-o",exe], check=True)
            subprocess.run([exe],check=True)
            print(test, f"UE_BUILD_SHIPPING={shipping} passed with standalone test doubles",flush=True)


if __name__ == "__main__":
    main()
