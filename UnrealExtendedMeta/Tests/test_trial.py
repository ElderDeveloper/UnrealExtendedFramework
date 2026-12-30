# Copyright Moon Punch Games. All Rights Reserved.
import json
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"Scripts"))
import trial

class TrialTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)
        self.root = self.path/"Repo"
        for name in ["UnrealExtendedFoundation","UnrealExtendedMeta"]:
            trial.write(self.root/name/(name+".uplugin"),"{}")
        for name in ("Phone","Quest"):
            trial.write(self.root/"UnrealExtendedMeta/Resources/Targets"/(name+".ini.example"),name)
    def test_generate(self):
        for profile in ["Mobile","Quest","Off"]:
            out = self.path/profile
            project = trial.prepare(out,profile,self.root)
            self.assertEqual(len(json.loads(project.read_text())["Plugins"]),2)
            rules = (out/"Source/MetaTrial.Target.cs").read_text()
            self.assertEqual("EnablePlugins" in rules,profile=="Quest")
            self.assertEqual("DisablePlugins" in rules,profile!="Quest")
            self.assertEqual((out/"Config/Custom/MetaPhone/DefaultEngine.ini").is_file(),profile=="Mobile")
            with self.assertRaises(ValueError):
                trial.prepare(out, profile,self.root)
            for os in ("Linux","Windows","Darwin"):
                cmds = trial.commands(self.root,project,out,os)
                self.assertEqual(len(cmds),4)
                self.assertIn("Shipping",cmds[2])
    def test_report(self):
        report = self.path/"index.json"
        data = [{"fullTestPath":t,"state":"Success"} for t in trial.TESTS]
        report.write_text(json.dumps({"tests":data}))
        trial.check_report(report)
        for bad in [[],data[1:],data+[{"state":"Skipped","fullTestPath":"missing"}]]:
            report.write_text(json.dumps({"tests":bad}))
            with self.assertRaises(ValueError):
                trial.check_report(report)
