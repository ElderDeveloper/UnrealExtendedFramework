# Copyright Moon Punch Games. All Rights Reserved.
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"Scripts"))
import check_foundation
import trial
import validate

MAJOR, MINOR = check_foundation.required()
OLDEST = f"{MAJOR}.{MINOR}.0"

class TrialTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)
        self.root = self.path/"Repo"
        trial.write(self.root/"UnrealExtendedMeta/UnrealExtendedMeta.uplugin","{}")
        self.foundation(OLDEST)
        for name in ("Phone","Quest"):
            trial.write(self.root/"UnrealExtendedMeta/Resources/Targets"/(name+".ini.example"),name)

    def foundation(self, version, header_version=None):
        folder = self.root/"UnrealExtendedFoundation"
        trial.write(folder/"UnrealExtendedFoundation.uplugin", json.dumps({"VersionName":version}))
        header = folder/"Source/ExtendedFoundation/Public/EFFoundationVersion.h"
        parts = (header_version or version).split(".")
        trial.write(header, "".join(f"#define EF_FOUNDATION_VERSION_{name} {value}\n"
                                    for name,value in zip(("MAJOR","MINOR","PATCH"),parts)))
        return header

    def test_foundation_versions(self):
        for version in (OLDEST, f"{MAJOR}.{MINOR}.8", f"{MAJOR}.{MINOR + 1}.0"):
            with self.subTest(version=version):
                self.foundation(version)
                self.assertTrue(trial.prepare(self.path/version, "Off", self.root).is_file())
        for version in ("1.6.0", f"{MAJOR}.{MINOR - 1}.99", f"{MAJOR + 1}.0.0", "invalid"):
            with self.subTest(version=version):
                self.foundation(version)
                with self.assertRaisesRegex(ValueError, "Foundation"):
                    trial.prepare(self.path/version, "Off", self.root)
                self.assertFalse((self.path/version).exists())
                with patch.object(validate, "root", self.root/"UnrealExtendedMeta"):
                    with self.assertRaisesRegex(ValueError, "Foundation"):
                        validate.structure()

    def test_inconsistent_foundation_copy(self):
        header = self.foundation(OLDEST, f"{MAJOR}.{MINOR - 1}.0")
        with self.assertRaisesRegex(ValueError, "EF_FOUNDATION_VERSION_MINOR"):
            trial.prepare(self.path/"Mixed", "Off", self.root)
        header.unlink()
        with self.assertRaisesRegex(ValueError, "EFFoundationVersion.h"):
            trial.prepare(self.path/"Incomplete", "Off", self.root)

    def test_existing_snapshot(self):
        out = self.path/"Existing"
        trial.prepare(out, "Off", self.root)
        self.root = out/"Plugins"
        self.foundation(f"{MAJOR}.{MINOR - 1}.0")
        with patch.object(sys,"argv",["trial.py",str(out),"--existing","--print-only"]):
            with self.assertRaisesRegex(ValueError, f"Foundation {MAJOR}.{MINOR} "):
                trial.main()

    def test_generate(self):
        for profile in ["Mobile","Quest","Off","Server"]:
            out = self.path/profile
            project = trial.prepare(out,profile,self.root)
            self.assertTrue((out/"Source/MetaTrial/MetaTrialCatalog.cpp").is_file())
            self.assertEqual(len(json.loads(project.read_text())["Plugins"]),2)
            rules = (out/"Source/MetaTrial.Target.cs").read_text()
            self.assertEqual("EnablePlugins" in rules,profile=="Quest")
            self.assertEqual("DisablePlugins" in rules,profile!="Quest")
            self.assertEqual((out/"Config/Custom/MetaPhone/DefaultEngine.ini").is_file(),profile=="Mobile")
            self.assertEqual((out/"Config/Custom/MetaServer/DefaultEngine.ini").is_file(),profile=="Server")
            if profile=="Server":
                config=(out/"Config/Custom/MetaServer/DefaultEngine.ini").read_text()
                self.assertIn("bConversions=False",config)
                self.assertIn("bVerifyPurchases=False",config)
                self.assertIn("TargetType.Server",(out/"Source/MetaTrialServer.Target.cs").read_text())
            with self.assertRaises(ValueError):
                trial.prepare(out, profile,self.root)
            for os in ("Linux","Windows","Darwin"):
                cmds = trial.commands(self.root,project,out,os)
                self.assertEqual(len(cmds),4)
                self.assertEqual(cmds[1][1],"MetaTrialServer" if profile=="Server" else "MetaTrial")
                self.assertIn("Shipping",cmds[2])

    def test_saved_catalog_audit(self):
        project = trial.prepare(self.path/"Host", "Off", self.root)
        output = project.parent/"Saved/MetaReport"
        build, editor, audit = trial.commands(self.root, project, output, "Windows",
                                              catalog=True, editor_only=True)
        self.assertEqual(build[1], "MetaTrialEditor")
        self.assertIn("-MetaTrialCatalog", editor)
        for command in (editor, audit):
            self.assertIn("-NoAnalytics", command)
            self.assertIn("-NoSaveConfig", command)
        self.assertIn("-run=EFAssetAudit", audit)
        self.assertIn("-Providers", audit)
        self.assertIn("-RequireComplete", audit)
        self.assertFalse(any(arg.startswith("-Roots=") for arg in audit))
        self.assertIn("-Report="+str(output/"catalog.json"), audit)
        row = {"package":trial.CATALOG,"status":"Referenced","chain":trial.CATALOG,
               "source":"Meta / Extended Platform catalog"}
        report = {"schema":"Extended.AssetAudit.1", "gaps":[], "packages":[row]}
        file = self.path/"catalog.json"
        file.write_text(json.dumps(report))
        trial.check_catalog(file)
        for bad in (dict(report, schema="other"), dict(report, gaps=["incomplete"]),
                    dict(report, packages=[]), dict(report, packages=[row, row]),
                    dict(report, packages=[dict(row, source="Explicit")]),
                    dict(report, packages=[dict(row, chain="dependency")])):
            with self.subTest(report=bad), self.assertRaises(ValueError):
                file.write_text(json.dumps(bad))
                trial.check_catalog(file)

    def test_desktop_provider_trial(self):
        folder = self.path/"Providers"
        with self.assertRaisesRegex(ValueError, "Off"):
            trial.prepare(folder, "Quest", self.root, providers=True)
        with self.assertRaisesRegex(ValueError, "descriptor"):
            trial.prepare(folder, "Off", self.root, providers=True)
        self.assertFalse(folder.exists())
        for name in trial.PEERS:
            trial.write(self.root/name/(name+".uplugin"), "{}")
        for name in trial.EXAMPLES:
            trial.write(self.root/"UnrealExtendedMeta/Resources/Identity"/name, "fixture")
        def source(group):
            plugin = group.split(".")[0]
            if plugin == "ExtendedFoundation":
                plugin = "UnrealExtendedFoundation"
            return self.root/plugin/"Source"/(group+".cpp")
        for group in (*trial.OFFLINE, "UnrealExtendedFirebase.Emulator", "UnrealExtendedFirebase.Live"):
            trial.write(source(group), 'IMPLEMENT_SIMPLE_AUTOMATION_TEST(\n FCase, "'+group+'.Check", Flags)')
        project = trial.prepare(folder, "Off", self.root, providers=True)
        self.assertEqual(len(json.loads(project.read_text())["Plugins"]),5)
        names = trial.peer_tests(folder/"Plugins")
        self.assertEqual(names,{g+".Check" for g in trial.OFFLINE} | trial.EXAMPLE_TESTS)
        self.assertTrue(all((folder/"Source/MetaTrial/Private"/name).is_file() for name in trial.EXAMPLES))
        _,editor = trial.commands(self.root,project,self.path/"output","Windows",editor_only=True,providers=True)
        filters = next(arg for arg in editor if arg.startswith("-ExecCmds="))
        self.assertNotIn("UnrealExtendedFirebase.Emulator",filters)
        self.assertNotIn("UnrealExtendedFirebase.Live",filters)
        report = self.path/"index.json"
        data = [{"fullTestPath":name,"state":"Success"} for name in trial.TESTS]
        report.write_text(json.dumps({"tests":data}))
        with self.assertRaises(ValueError):
            trial.check_report(report,peers=names)
        source(trial.OFFLINE[0]).unlink()
        with self.assertRaisesRegex(ValueError,"Missing offline suite"):
            trial.peer_tests(self.root)

    def test_report(self):
        report = self.path/"index.json"
        names = ("Runtime.Lifecycle", "Analytics.PermissionWindow", "Quest.InputBoundaries",
                 "Quest.NoSdkRegistration", "Editor.CatalogAudit", "Runtime.Catalog", "Runtime.Trace")
        data = [{"fullTestPath":"UnrealExtendedMeta."+name,"state":"Success"} for name in names]
        report.write_text(json.dumps({"tests":data}))
        self.assertEqual(trial.check_report(report),len(names))
        with self.assertRaises(ValueError):
            trial.check_report(report, catalog=True)
        audit = data + [{"fullTestPath":name, "state":"Success"} for name in (trial.FIXTURE, trial.QUEUE)]
        report.write_text(json.dumps({"tests":audit}))
        self.assertEqual(trial.check_report(report, catalog=True), len(audit))
        skipped = dict(audit[0], entries=[{"event":{"message":"Skipped missing emulator flag"}}])
        for bad in ({"tests":audit,"inProcess":1},{"tests":[dict(audit[0], errors=1),*audit[1:]]},
                    {"tests":[skipped,*audit[1:]]},
                    {"tests":[*audit, {"fullTestPath":"UnrealExtendedFirebase.Live.SmokeGate","state":"Success"}]}):
            report.write_text(json.dumps(bad))
            with self.assertRaises(ValueError):
                trial.check_report(report, catalog=True)
        for index,name in enumerate(names):
            with self.subTest(missing=name):
                report.write_text(json.dumps({"tests":data[:index]+data[index+1:]}))
                with self.assertRaisesRegex(ValueError,name):
                    trial.check_report(report)
        for bad in [[],data+[data[0]],data+[{"state":"Skipped","fullTestPath":"missing"}]]:
            report.write_text(json.dumps({"tests":bad}))
            with self.assertRaises(ValueError):
                trial.check_report(report)
