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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxx", default=os.environ.get("CXX","c++"))
    parser.add_argument("--sanitize", action="store_true", help="Use AddressSanitizer and UBSan on Linux")
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="emeta-runtime-") as directory:
        out = Path(directory)
        for header in ("EFAnalyticsTypes","EFResult","EMetaTypes"):
            (out/(header+".generated.h")).touch()
        extract_requests(out)
        flags = ["-std=c++20","-Wall","-Wextra","-Werror","-Wno-unused-parameter"]
        if options.sanitize:
            flags += ["-fsanitize=address,undefined","-fno-sanitize-recover=all","-no-pie"]
        flags += ["-I"+str(path) for path in (out, FIXTURES, CORE/"Private", CORE/"Public", FOUNDATION)]
        for test in ("Sink","Lifecycle"):
            exe = out/test
            subprocess.run([options.cxx,*flags,FIXTURES/(test+".cpp"),"-o",exe], check=True)
            subprocess.run([exe],check=True)
            print(test, "production code passed with standalone test doubles",flush=True)


if __name__ == "__main__":
    main()
