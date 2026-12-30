#!/usr/bin/env python3
# Copyright Moon Punch Games. All Rights Reserved.
"""Create an isolated consuming project or run engine automation in a prepared one."""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys

if __package__:
    from .check_foundation import require_foundation
else:
    from check_foundation import require_foundation

PLUGIN = Path(__file__).resolve().parents[1]
TESTS = {"UnrealExtendedMeta.Runtime.Lifecycle", "UnrealExtendedMeta.Analytics.PermissionWindow",
         "UnrealExtendedMeta.Quest.InputBoundaries", "UnrealExtendedMeta.Quest.NoSdkRegistration",
         "UnrealExtendedMeta.Editor.CatalogAudit",
         "UnrealExtendedMeta.Runtime.Catalog", "UnrealExtendedMeta.Runtime.Trace"}
CATALOG = "/Game/MetaTrialCatalog"
FIXTURE = "MetaTrial.CatalogFixture"
QUEUE = "ExtendedFoundation.Platform.QueuedWriteAccounts"
PEERS = ("UnrealExtendedFirebase", "UnrealExtendedPlayFab", "UnrealExtendedDiscord")
EXAMPLES = ("EMetaFacebookInput.h", "EMetaFirebaseExample.h", "EMetaFirebaseExampleTests.cpp",
            "EMetaPlayFabExample.h", "EMetaPlayFabExample.cpp")
EXAMPLE_TESTS = {"UnrealExtendedMeta.Example.Firebase", "UnrealExtendedMeta.Example.PlayFab"}
# Restrict Firebase to its offline suites. The emulator and live gates return
# Success with a skip notice on an unconfigured host.
OFFLINE = ("ExtendedFoundation.Platform", "UnrealExtendedDiscord", "UnrealExtendedPlayFab") + tuple(
    "UnrealExtendedFirebase." + group for group in (
        "Admin", "Analytics", "Blueprints", "Client", "Editor", "Native", "Platform",
        "Privacy", "Rest", "Runtime", "Shared"))

def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text,encoding="utf-8")

def prepare(folder, profile, root=PLUGIN.parent, providers=False):
    folder = folder.resolve()
    if folder.exists() or root.resolve() in folder.parents:
        raise ValueError("Use a new trial directory outside the repository.")
    require_foundation(root)
    plugins = ("UnrealExtendedFoundation","UnrealExtendedMeta")
    if providers:
        if profile != "Off":
            raise ValueError("The desktop provider trial requires the Off profile.")
        plugins += PEERS
    for name in plugins:
        if not (root/name/(name+".uplugin")).is_file():
            raise ValueError("Missing plugin descriptor for "+name)
    for name in plugins:
        shutil.copytree(root/name,folder/"Plugins"/name,
                        ignore=shutil.ignore_patterns("Binaries","Intermediate","Saved",".git","__pycache__","node_modules"))
    write(folder/"MetaTrial.uproject",json.dumps({
        "FileVersion":3, "EngineAssociation":"5.8",
        "DisableEnginePluginsByDefault":providers,
        "Modules":[{"Name":"MetaTrial","Type":"Runtime","LoadingPhase":"Default"}],
        "Plugins":[{"Name":n,"Enabled":True} for n in plugins]
    },indent=2))
    source = folder/"Source"
    targets = [("Editor","Editor"),("","Game")]
    if profile == "Server":
        targets.append(("Server","Server"))
    for suffix,target in targets:
        variant = {"Off":"","Mobile":"MetaPhone","Quest":"MetaQuest","Server":""}[profile]
        rules = ""
        if not suffix:
            rules = """
        if (Platform == UnrealTargetPlatform.Android || Platform == UnrealTargetPlatform.IOS)
        {
            CustomConfig = "%s";
            %sPlugins.Add("OculusPlatform");
        }""" % (variant,"Enable" if profile=="Quest" else "Disable")
        elif suffix=="Server":
            rules = '\n        CustomConfig = "MetaServer";'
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
    identity = ""
    if providers:
        (module/"Private").mkdir(parents=True)
        for name in EXAMPLES:
            shutil.copyfile(folder/"Plugins/UnrealExtendedMeta/Resources/Identity"/name, module/"Private"/name)
        identity = '''
        PrivateDependencyModuleNames.AddRange(new[] { "ExtendedFirebase", "ExtendedFirebaseShared",
            "UnrealExtendedPlayFab", "Json", "HTTP", "DeveloperSettings" });'''
    write(module/"MetaTrial.Build.cs",'''using UnrealBuildTool;
public class MetaTrial : ModuleRules
{
    public MetaTrial(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core","CoreUObject","Engine","ExtendedFoundation","ExtendedMeta" });
        PrivateDependencyModuleNames.Add(Target.Type == TargetType.Server ? "ExtendedMetaServer" : "ExtendedMetaQuest");%s
    }
}
''' % identity)
    write(module/"MetaTrial.cpp",'''#include "MetaTrialInstance.h"
#include "Modules/ModuleManager.h"
#if !UE_SERVER
#include "EMetaQuestLibrary.h"
#endif
IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, MetaTrial, "MetaTrial");
void UMetaTrialInstance::OvrPlatformSubsystemStarted(bool bSuccess)
{
#if !UE_SERVER
    UEMetaQuestLibrary::PlatformStarted(this,bSuccess);
#endif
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
    shutil.copyfile(PLUGIN/"Tests/Trial/MetaTrialCatalog.cpp", module/"MetaTrialCatalog.cpp")
    (folder/"Content").mkdir()
    write(folder/"Config/DefaultEngine.ini",'''[/Script/EngineSettings.GameMapsSettings]
GameInstanceClass=/Script/MetaTrial.MetaTrialInstance
GameDefaultMap=/Engine/Maps/Entry

[/Script/AndroidRuntimeSettings.AndroidRuntimeSettings]
bBuildForArm64=True
''')
    if profile == "Server":
        write(folder/"Config/Custom/MetaServer/DefaultEngine.ini", """[/Script/ExtendedMeta.EMetaSettings]
bVerifyPurchases=False
bConversions=False
""")
    elif profile != "Off":
        template = "Phone" if profile == "Mobile" else "Quest"
        settings = (root/"UnrealExtendedMeta"/"Resources/Targets"/(template+".ini.example")).read_text(encoding="utf-8")
        write(folder/"Config"/"Custom"/("Meta"+template)/"DefaultEngine.ini",settings)
    return folder/"MetaTrial.uproject"

def peer_tests(plugins):
    # Read names from the exact source snapshot used for the build. Require
    # every selected group so a missing test module never produces a pass.
    pattern = re.compile(r'IMPLEMENT_(?:CUSTOM_)?SIMPLE_AUTOMATION_TEST\s*\(\s*\w+\s*,\s*"([\w.]+)"')
    names = set()
    for plugin in ("UnrealExtendedFoundation", *PEERS):
        for path in (plugins/plugin/"Source").rglob("*.cpp"):
            for name in pattern.findall(path.read_text(encoding="utf-8-sig")):
                if any(name.startswith(group+".") for group in OFFLINE):
                    names.add(name)
    for group in OFFLINE:
        if not any(name.startswith(group+".") for name in names):
            raise ValueError("Missing offline suite "+group)
    return names | EXAMPLE_TESTS

def check_report(index, catalog=False, peers=()):
    doc = json.loads(index.read_text(encoding="utf-8-sig"))
    tests = doc.get("tests",[])
    def successful(row):
        # Firebase's opt-in suites emit a skip message and return true when
        # launched without their flag. A green row alone is insufficient.
        return row.get("state") == "Success" and not row.get("errors") and not any(
            entry.get("event", {}).get("message", "").lstrip().startswith("Skipped ")
            for entry in row.get("entries", []))
    passed = {r["fullTestPath"] for r in tests if successful(r)}
    expected = TESTS.union(peers) | ({FIXTURE, QUEUE} if catalog else set())
    missing = expected - passed
    unexpected = passed - expected
    bad = [r.get("fullTestPath","unnamed") for r in tests if not successful(r)]
    if missing or unexpected or bad or len(passed)!=len(tests) or any(doc.get(k) for k in ("failed","notRun","skipped","inProcess")):
        raise ValueError(f"Missing tests {sorted(missing)}, unexpected tests {sorted(unexpected)}, unsuccessful tests {bad}")
    return len(passed)

def check_catalog(report):
    doc = json.loads(report.read_text(encoding="utf-8-sig"))
    matches = [row for row in doc.get("packages", []) if row.get("package") == CATALOG]
    if (doc.get("schema") != "Extended.AssetAudit.1" or doc.get("gaps") != [] or len(matches) != 1
            or matches[0].get("status") != "Referenced" or matches[0].get("chain") != CATALOG
            or "Meta / Extended Platform catalog" not in matches[0].get("source", "").split(", ")):
        raise ValueError("Meta did not expose the saved catalog as a complete audit root")

def commands(engine,project,output,system,catalog=False,editor_only=False,providers=False):
    osname,ext,script = {"Windows":("Win64",".exe","Build.bat"), "Linux":("Linux","","Linux/Build.sh"),
                         "Darwin":("Mac","","Mac/Build.sh")}[system]
    build = str(engine/"Engine/Build/BatchFiles"/script)
    cmd = str(engine/"Engine/Binaries"/osname/("UnrealEditor"+("-Cmd" if system=="Windows" else "")+ext))
    suffix = "Server" if (project.parent/"Source"/(project.stem+"Server.Target.cs")).is_file() else ""
    targets = [("Editor","Development")]
    if not editor_only:
        targets += [(suffix,"Development"),(suffix,"Shipping")]
    result = [[build,project.stem+target,osname,config,"-Project="+str(project),"-WaitMutex","-NoHotReload"]
              for target,config in targets]
    base = [cmd,str(project),"-unattended","-nop4","-NullRHI","-nosound","-NoSaveConfig","-NoAnalytics","-NoSplash"]
    groups = ["UnrealExtendedMeta"]
    if providers:
        groups.extend(OFFLINE)
    elif catalog:
        groups.append(QUEUE)
    if catalog:
        groups.append(FIXTURE)
    result.append(base + ["-ExecCmds=Automation RunTests "+"+".join(groups), "-TestExit=Automation Test Queue Empty",
                          "-ReportExportPath="+str(output)] + (["-MetaTrialCatalog"] if catalog else []))
    if catalog:
        result.append(base + ["-run=EFAssetAudit", "-Providers", "-RequireComplete",
            "-ini:Game:[/Script/ExtendedFoundation.EFPlatformSettings]:Catalog="+CATALOG+".MetaTrialCatalog",
            "-Report="+str(output/"catalog.json")])
    return result

def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("directory",type=Path)
    args.add_argument("--profile",choices=["Off","Mobile","Quest","Server"],default="Off")
    args.add_argument("--engine",type=Path,help="UE_5.8 installation containing Engine/")
    args.add_argument("--existing",action="store_true",help="Keep the snapshot in an existing trial directory")
    args.add_argument("--editor-only",action="store_true",help="Build and test only the Editor target")
    args.add_argument("--catalog-audit",action="store_true",help="Save a trial catalog and verify the Meta audit root")
    args.add_argument("--with-providers",action="store_true",help="Add offline Discord, Firebase, PlayFab and Foundation platform checks to an Off host")
    args.add_argument("--print-only",action="store_true",help="Print commands without running the engine")
    opt = args.parse_args()
    folder = opt.directory.resolve()
    if opt.existing:
        require_foundation(folder/"Plugins")
        project = folder/"MetaTrial.uproject"
    else:
        project = prepare(folder,opt.profile,providers=opt.with_providers)
    peers = peer_tests(folder/"Plugins") if opt.with_providers else set()
    print(project)
    if opt.engine:
        output = folder/"Saved"/"MetaReport"
        if not opt.print_only and (output.exists() or
                (opt.catalog_audit and (folder/"Content/MetaTrialCatalog.uasset").exists())):
            raise ValueError("Use a fresh report directory. Keep the prior evidence separately.")
        for command in commands(opt.engine.resolve(),project,output,platform.system(),opt.catalog_audit,opt.editor_only,opt.with_providers):
            print(subprocess.list2cmdline(command),flush=True)
            if not opt.print_only:
                subprocess.run(command,check=True,timeout=7200)
        if not opt.print_only:
            print("Passing engine tests",check_report(output/"index.json",opt.catalog_audit,peers))
            if opt.catalog_audit:
                check_catalog(output/"catalog.json")
                print("Meta catalog audit passed")

if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
