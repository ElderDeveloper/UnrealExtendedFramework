# Copyright Moon Punch Games. All Rights Reserved.
"""Audit a local UE5 Platform SDK archive without installing or executing it."""

import argparse
import hashlib
import json
import re
import subprocess
import tempfile
import zipfile
from pathlib import Path

EXPECTED = "618fb52cbcba2a7b89167ff1247e259d40a7b7783528726ecd800282df6e66b5"
SDK = "MetaXRPlatform/Source/Thirdparty/OVRPlatformSDK/LibOVRPlatform/"
SOURCE = Path(__file__).resolve().parents[2] / "Source" / "ExtendedMetaQuest"


def check(archive, readelf, cxx=None):
    if hashlib.sha256(archive.read_bytes()).hexdigest() != EXPECTED:
        raise ValueError("Unexpected Platform SDK archive. Recheck the version and reviewed digest.")
    with zipfile.ZipFile(archive) as package:
        desc = json.loads(package.read("MetaXRPlatform/OculusPlatform.uplugin"))
        if (desc["VersionName"], desc["EngineVersion"]) != ("1.210.0", "5.8.0"):
            raise ValueError("Unexpected plugin descriptor")
        headers = "\n".join(
            package.read(name).decode("utf-8")
            for name in package.namelist()
            if name.startswith(SDK + "include/") and name.endswith(".h")
        )
        lib = package.read(SDK + "lib/arm64-v8a/libovrplatformloader.so")
        if cxx:
            with tempfile.TemporaryDirectory() as directory:
                for name in package.namelist():
                    if name.startswith(SDK+"include/") and name.endswith(".h"):
                        (Path(directory)/Path(name).name).write_bytes(package.read(name))
                probe = Path(__file__).with_name("platform_api.cpp.txt")
                subprocess.run([cxx,"-std=c++17","-x","c++","-fsyntax-only","-I",directory,str(probe)], check=True)
                print("Quest Platform SDK argument counts and enum checks passed.", flush=True)
                executable = Path(directory) / "quest_guard_tests"
                guards = Path(__file__).with_name("quest_guard_tests.cpp")
                subprocess.run([cxx, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-DEMETA_TEST_SDK",
                                "-I", directory, str(guards), "-o", str(executable)], check=True)
                subprocess.run([str(executable)], check=True)
    code = "\n".join(
        file.read_text(encoding="utf-8")
        for file in SOURCE.rglob("*")
        if file.suffix in (".h", ".cpp")
    )
    functions = set(re.findall(r"\b(ovr_\w+)\s*\(", code))
    probe_source = Path(__file__).with_name("platform_api.cpp.txt").read_text(encoding="utf-8")
    enums = set(re.findall(r"\bovr[A-Za-z]\w+_\w+", code))
    unchecked = (functions | enums) - set(re.findall(r"\bovr\w+", probe_source))
    if unchecked:
        raise ValueError(f"Add API assertions for {sorted(unchecked)}")
    forbidden = functions.intersection({"ovr_PopMessage", "ovr_FreeMessage", "ovr_IAP_ConsumePurchase"})
    if forbidden or len(functions) < 50:
        raise ValueError(f"Unexpected native surface ({len(functions)} calls), forbidden {sorted(forbidden)}")
    with tempfile.TemporaryDirectory() as scratch:
        loader = Path(scratch) / "loader.so"
        loader.write_bytes(lib)
        symbols = subprocess.check_output([readelf, "-Ws", str(loader)], text=True)
    exported = {line.split()[-1] for line in symbols.splitlines() if " GLOBAL " in line and " UND " not in line}
    missing = functions - exported
    missing.update(functions - set(re.findall(r"\b(ovr_\w+)\s*\(", headers)))
    if missing:
        raise ValueError(f"Missing declarations or exports: {sorted(missing)}")
    print(f"UE5 Platform 210.0 digest and descriptor OK. {len(functions)} API names declared and exported for ARM64.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--readelf", default="readelf", help="GNU readelf or NDK llvm-readelf")
    parser.add_argument("--cxx", help="Optional host C++ compiler for C header assertions and offline guard tests")
    args = parser.parse_args()
    check(args.archive, args.readelf, args.cxx)
