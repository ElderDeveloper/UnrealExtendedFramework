#!/usr/bin/env python3
# Copyright Moon Punch Games. All Rights Reserved.
"""Create an isolated consuming project or run engine automation in a prepared one."""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import platform
import shutil
import subprocess
import sys

PLUGIN = Path(__file__).resolve().parents[1]
TESTS = {"UnrealExtendedMeta.Runtime.Lifecycle", "UnrealExtendedMeta.Analytics.PermissionWindow",
         "UnrealExtendedMeta.Quest.InputBoundaries"}

def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text,encoding="utf-8")

def prepare(folder, profile, root=PLUGIN.parent):
    folder = folder.resolve()
    if folder.exists() or root.resolve() in folder.parents:
        raise ValueError("Use a new trial directory outside the repository.")
    plugins = ("UnrealExtendedFoundation","UnrealExtendedMeta")
    for name in plugins:
        if not (root/name/(name+".uplugin")).is_file():
            raise ValueError("Provide a full checkout with both plugin descriptors.")
    for name in plugins:
        shutil.copytree(root/name,folder/"Plugins"/name,
                        ignore=shutil.ignore_patterns("Binaries","Intermediate","Saved",".git","__pycache__"))
    write(folder/"MetaTrial.uproject",json.dumps({
        "FileVersion":3, "EngineAssociation":"5.8",
        "Modules":[{"Name":"MetaTrial","Type":"Runtime","LoadingPhase":"Default"}],
        "Plugins":[{"Name":n,"Enabled":True} for n in plugins]
    },indent=2))
    source = folder/"Source"
    for suffix,target in [("Editor","Editor"),("","Game")]:
        variant = {"Off":"","Mobile":"MetaPhone","Quest":"MetaQuest"}[profile]
        rules = ""
        if not suffix:
            rules = """
        if (Platform == UnrealTargetPlatform.Android || Platform == UnrealTargetPlatform.IOS)
        {
            CustomConfig = "%s";
            %sPlugins.Add("OculusPlatform");
        }""" % (variant,"Enable" if profile=="Quest" else "Disable")
        write(source/("MetaTrial"+suffix+".Target.cs"),f'''using UnrealBuildTool;
public class MetaTrial{suffix}Target : TargetRules
{{
    public MetaTrial{suffix}Target(TargetInfo Target) : base(Target)
    {{
        Type = TargetType.{target};
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        ExtraModuleNames.Add("MetaTrial");{rules}
    }}
}}
''')
    module = source/"MetaTrial"
    write(module/"MetaTrial.Build.cs",'''using UnrealBuildTool;
public class MetaTrial : ModuleRules
{
    public MetaTrial(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core","CoreUObject","Engine","ExtendedMeta","ExtendedMetaQuest" });
    }
}
''')
    write(module/"MetaTrial.cpp",'''#include "MetaTrialInstance.h"
#include "Modules/ModuleManager.h"
#include "EMetaQuestLibrary.h"
IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, MetaTrial, "MetaTrial");
void UMetaTrialInstance::OvrPlatformSubsystemStarted(bool bSuccess)
{
    UEMetaQuestLibrary::PlatformStarted(this,bSuccess);
}
''')
    write(module/"MetaTrialInstance.h",'''#pragma once
#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "MetaTrialInstance.generated.h"

UCLASS()
class UMetaTrialInstance : public UGameInstance
{
    GENERATED_BODY()
public:
    UFUNCTION()
    void OvrPlatformSubsystemStarted(bool bSuccess);
};
''')
    (folder/"Content").mkdir()
    write(folder/"Config/DefaultEngine.ini",'''[/Script/EngineSettings.GameMapsSettings]
GameInstanceClass=/Script/MetaTrial.MetaTrialInstance
GameDefaultMap=/Engine/Maps/Entry

[/Script/AndroidRuntimeSettings.AndroidRuntimeSettings]
bBuildForArm64=True
''')
    if profile != "Off":
        template = "Phone" if profile == "Mobile" else "Quest"
        settings = (root/"UnrealExtendedMeta"/"Resources/Targets"/(template+".ini.example")).read_text(encoding="utf-8")
        write(folder/"Config"/"Custom"/("Meta"+template)/"DefaultEngine.ini",settings)
    return folder/"MetaTrial.uproject"

def check_report(index):
    doc = json.loads(index.read_text(encoding="utf-8-sig"))
    tests = doc.get("tests",[])
    passed = {r["fullTestPath"] for r in tests if r.get("state")=="Success"}
    missing = TESTS - passed
    bad = [r.get("fullTestPath","unnamed") for r in tests if r.get("state")!="Success"]
    if missing or bad or doc.get("failed") or doc.get("notRun"):
        raise ValueError(f"Missing or unsuccessful tests {sorted(missing)} {bad}")
    return len(passed)

def commands(engine,project,output,system):
    osname,ext,script = {"Windows":("Win64",".exe","Build.bat"), "Linux":("Linux","","Linux/Build.sh"),
                         "Darwin":("Mac","","Mac/Build.sh")}[system]
    build = str(engine/"Engine/Build/BatchFiles"/script)
    cmd = str(engine/"Engine/Binaries"/osname/("UnrealEditor"+("-Cmd" if system=="Windows" else "")+ext))
    return [[build,project.stem+suffix,osname,config,"-Project="+str(project),"-WaitMutex","-NoHotReload"]
            for suffix,config in [("Editor","Development"),("","Development"),("","Shipping")]] + [
        [cmd,str(project),"-unattended","-nop4","-NullRHI","-nosound","-ExecCmds=Automation RunTests UnrealExtendedMeta",
         "-TestExit=Automation Test Queue Empty","-ReportExportPath="+str(output)]]

def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("directory",type=Path)
    args.add_argument("--profile",choices=["Off","Mobile","Quest"],default="Off")
    args.add_argument("--engine",type=Path,help="UE_5.8 installation containing Engine/")
    args.add_argument("--existing",action="store_true",help="Keep the snapshot in an existing trial directory")
    args.add_argument("--print-only",action="store_true",help="Print commands without running the engine")
    opt = args.parse_args()
    folder = opt.directory.resolve()
    project = folder/"MetaTrial.uproject" if opt.existing else prepare(folder,opt.profile)
    print(project)
    if opt.engine:
        output = folder/"Saved"/"MetaReport"
        if not opt.print_only and output.exists():
            raise ValueError("Use a fresh report directory. Keep the prior evidence separately.")
        for command in commands(opt.engine.resolve(),project,output,platform.system()):
            print(subprocess.list2cmdline(command),flush=True)
            if not opt.print_only:
                subprocess.run(command,check=True,timeout=7200)
        if not opt.print_only:
            print("Passing engine tests",check_report(output/"index.json"))

if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
