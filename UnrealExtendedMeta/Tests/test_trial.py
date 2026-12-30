# Copyright Moon Punch Games. All Rights Reserved.
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"Scripts"))
import trial
import validate

class TrialTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)
        self.root = self.path/"Repo"
        trial.write(self.root/"UnrealExtendedMeta/UnrealExtendedMeta.uplugin","{}")
        self.foundation("1.9.0")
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
        for version in ("1.9.0", "1.9.8", "1.10.0"):
            with self.subTest(version=version):
                self.foundation(version)
                self.assertTrue(trial.prepare(self.path/version, "Off", self.root).is_file())
        for version in ("1.6.0", "1.8.99", "2.0.0", "invalid"):
            with self.subTest(version=version):
                self.foundation(version)
                with self.assertRaisesRegex(ValueError, "Foundation"):
                    trial.prepare(self.path/version, "Off", self.root)
                self.assertFalse((self.path/version).exists())
                with patch.object(validate, "root", self.root/"UnrealExtendedMeta"):
                    with self.assertRaisesRegex(ValueError, "Foundation"):
                        validate.structure()

    def test_inconsistent_foundation_copy(self):
        header = self.foundation("1.9.0", "1.8.0")
        with self.assertRaisesRegex(ValueError, "EF_FOUNDATION_VERSION_MINOR"):
            trial.prepare(self.path/"Mixed", "Off", self.root)
        header.unlink()
        with self.assertRaisesRegex(ValueError, "EFFoundationVersion.h"):
            trial.prepare(self.path/"Incomplete", "Off", self.root)

    def test_existing_snapshot(self):
        out = self.path/"Existing"
        trial.prepare(out, "Off", self.root)
        self.root = out/"Plugins"
        self.foundation("1.8.0")
        with patch.object(sys,"argv",["trial.py",str(out),"--existing","--print-only"]):
            with self.assertRaisesRegex(ValueError, "Foundation 1.9"):
                trial.main()

    def test_generate(self):
        for profile in ["Mobile","Quest","Off","Server"]:
            out = self.path/profile
            project = trial.prepare(out,profile,self.root)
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
    def test_report(self):
        report = self.path/"index.json"
        names = ("Runtime.Lifecycle", "Analytics.PermissionWindow", "Quest.InputBoundaries",
                 "Editor.CatalogAudit", "Runtime.Catalog", "Runtime.Trace")
        data = [{"fullTestPath":"UnrealExtendedMeta."+name,"state":"Success"} for name in names]
        report.write_text(json.dumps({"tests":data}))
        self.assertEqual(trial.check_report(report),len(names))
        for index,name in enumerate(names):
            with self.subTest(missing=name):
                report.write_text(json.dumps({"tests":data[:index]+data[index+1:]}))
                with self.assertRaisesRegex(ValueError,name):
                    trial.check_report(report)
        for bad in [[],data+[data[0]],data+[{"state":"Skipped","fullTestPath":"missing"}]]:
            report.write_text(json.dumps({"tests":bad}))
            with self.assertRaises(ValueError):
                trial.check_report(report)
