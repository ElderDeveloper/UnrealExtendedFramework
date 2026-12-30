#!/usr/bin/env python3
# Copyright Moon Punch Games. All Rights Reserved.
"""Run source checks and the offline tests. No SDK installation or live traffic."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

if __package__:
    from .check_foundation import require_foundation
else:
    from check_foundation import require_foundation

root=Path(__file__).resolve().parents[1]
def run(*cmd):
    subprocess.run([str(c) for c in cmd],check=True,cwd=root)

def require(ok, msg):
    if not ok:
        raise ValueError(msg)

def structure():
    print("Using UnrealExtendedFoundation", require_foundation(root.parent), flush=True)
    descriptor=json.loads((root/"UnrealExtendedMeta.uplugin").read_text())
    mods={m["Name"]:m for m in descriptor["Modules"]}
    require(not descriptor["EnabledByDefault"] and descriptor["IsExperimentalVersion"],"release gate changed")
    require(mods["ExtendedMetaServer"]["TargetAllowList"]==["Server"],"server target")
    for name in ("ExtendedMetaMobile","ExtendedMetaQuest"):
        require("Server" in mods[name]["TargetDenyList"], name+" on server target")
    require(mods["ExtendedMetaTesting"]["TargetAllowList"]==["Editor"],"testing outside editor")
    require(len(mods)==7 and len(descriptor["Modules"])==7,"unexpected module set")
    dependencies={p["Name"]:p for p in descriptor["Plugins"]}
    require(set(dependencies)=={"UnrealExtendedFoundation","OculusPlatform"},"unexpected dependency")
    require(dependencies["UnrealExtendedFoundation"].get("Enabled") is True, "Foundation dependency disabled")
    oculus=dependencies["OculusPlatform"]
    require(oculus["Optional"] and oculus["PlatformAllowList"]==["Android"]
            and set(oculus["TargetAllowList"])=={"Game","Client"},"vendor dependency isolation")
    require(mods["ExtendedMetaTesting"]["Type"]=="UncookedOnly","test target")
    require(mods["ExtendedMetaEditor"]["Type"]=="Editor","editor target")
    require({d.name for d in (root/"Source").iterdir() if d.is_dir()}==set(mods),"module list mismatch")
    for name in mods:
        mod=root/"Source"/name
        require((mod/(name+".Build.cs")).is_file(),name+" has no build rules")
        source="\n".join(f.read_text(encoding="utf8") for f in mod.rglob("*.cpp"))
        require(re.search(r"IMPLEMENT_MODULE\([^,]+,\s*"+name+r"\)",source),name+" has no module entry")
        for path in mod.rglob("*.h"):
            text=path.read_text(encoding="utf8")
            if "Public" in path.parts:
                require(not re.search(r'^#(?:include|import)\s+[<"](?:OVR|FBSDK|facebook/)',text,re.M),str(path)+" public vendor dependency")
            if "GENERATED_BODY()" in text:
                headers=re.findall(r'#include "(.+)"',text)
                require(headers[-1]==path.stem+".generated.h",str(path)+" generated include")
    for path in (root/"Source").rglob("*.xml"):
        ET.parse(path)
    for path in root.rglob("*.py"):
        compile(path.read_text(encoding="utf8"),str(path),"exec")
    print("Descriptor, module entry points, public header checks, Python and XML syntax passed.",flush=True)

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--quest-archive",type=Path)
    parser.add_argument("--identity",action="store_true",help="Include the optional trusted verifier tests (requires Resources/Identity/requirements.txt)")
    parser.add_argument("--rules",action="store_true",help="Run .NET 8 fixture tests for all module rules")
    parser.add_argument("--dotnet",default="dotnet",help="Path to .NET 8 SDK executable")
    parser.add_argument("--android-cache",type=Path,help="Local SDK inputs for five Java compile variants")
    parser.add_argument("--ios-sdk",type=Path,help="Local iOS 19.1.0 framework folder")
    parser.add_argument("--sanitize",action="store_true",help="Use Linux ASan and UBSan for the isolated runtime")
    parser.add_argument("--cxx",default=os.environ.get("CXX","c++"))
    args=parser.parse_args()
    structure()
    run(sys.executable,"-B","Resources/Mobile/check_mobile.py")
    apple = ["--ios-sdk",args.ios_sdk.resolve()] if args.ios_sdk else []
    android = ["--android-cache",args.android_cache.resolve()] if args.android_cache else []
    if apple or android:
        run(sys.executable,"-B","Resources/Mobile/verify_sdk.py", *apple, *android)
    if args.rules:
        run(sys.executable,"-B","Scripts/check_rules.py","--dotnet",args.dotnet,*apple)
    for path in ("Tests","Resources/Server"):
        run(sys.executable,"-B","-m","unittest","discover","-s",path)
    if args.identity:
        run(sys.executable,"-B","-m","unittest","discover","-s","Resources/Identity")
    with tempfile.TemporaryDirectory() as d:
        out=Path(d)/("policy.exe" if os.name=="nt" else "policy")
        run(args.cxx,"-std=c++17","-Wall","-Wextra","-Werror","-pedantic","Tests/policy.cpp","-o",out)
        run(out)
        print("Portable policy assertions passed.",flush=True)
        run(args.cxx,"-std=c++17","-Wall","-Wextra","-Werror","-pedantic","Resources/Quest/quest_guard_tests.cpp","-o",out)
        run(out)
    run(sys.executable,"-B","Scripts/check_runtime.py","--cxx",args.cxx,*(["--sanitize"] if args.sanitize else []))
    if args.quest_archive:
        run(sys.executable,"-B","Resources/Quest/check_sdk.py",args.quest_archive.resolve(),"--cxx",args.cxx)
