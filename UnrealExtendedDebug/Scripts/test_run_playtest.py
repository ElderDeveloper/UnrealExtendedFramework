"""Offline contract tests for the CI entry point."""

import copy
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

import run_playtest as cli


class PlaytestTests(unittest.TestCase):
    def setUp(self):
        fixture = Path(__file__).resolve().parents[1] / "Tests" / "Fixtures" / "DepotDoor.json"
        self.plan = cli.read_json(fixture, 16384)
        blocks = [
            {"step": number, "outcome": "passed",
             "checks": {key: {"expected": value, "observed": value} for key, value in step["expect"].items()}}
            for number, step in enumerate(self.plan["steps"], 1)
        ]
        self.report = {
            "schema": 1, "run_id": "Run_Test", "scenario": copy.deepcopy(self.plan), "complete": True,
            "outcome": "passed", "player": 0, "seed": 42, "first_mismatch": "",
            "timeline": [{"event": "finish", "field": "passed"}],
            "attempts": [{"attempt": n, "outcome": "passed", "cleaned": True, "steps": copy.deepcopy(blocks)}
                         for n in range(1, 4)],
        }

    def test_fixture_pass(self):
        self.assertEqual(cli.verify(self.report, self.plan, "Run_Test", 0), 0)

    def test_non_passing_process(self):
        self.report["outcome"] = "mismatch"
        self.assertEqual(cli.verify(self.report, self.plan, "Run_Test", 1), 1)
        for outcome in ("cancelled", "cleanup_error", "setup_error", "passed"):
            self.report["outcome"] = outcome
            with self.assertRaises(cli.InvalidReport):
                cli.verify(self.report, self.plan, "Run_Test", 1)

    def test_reject_stale_or_truncated_success(self):
        for edit in (
            lambda r: r.update(run_id="Run_Old"),
            lambda r: r.update(complete=False),
            lambda r: r.update(seed=123),
            lambda r: r["timeline"].clear(),
            lambda r: r["attempts"].pop(),
            lambda r: r["attempts"][1].update(cleaned=False),
            lambda r: r["attempts"][1]["steps"].pop(),
            lambda r: r["attempts"][1]["steps"][1]["checks"]["Door.Open"].update(observed=False),
            lambda r: r["attempts"][1]["steps"][1]["checks"]["Door.Open"].update(observed=1),
            lambda r: r["scenario"]["steps"][0]["expect"].update(KeyCount=True),
        ):
            changed = copy.deepcopy(self.report)
            edit(changed)
            with self.assertRaises(cli.InvalidReport):
                cli.verify(changed, self.plan, "Run_Test", 0)

    def test_exact_second_attempt_door_fault(self):
        with self.assertRaises(cli.InvalidReport):
            cli.verify(self.report, self.plan, "Run_Test", 0, True)
        self.report["outcome"] = self.report["timeline"][-1]["field"] = "mismatch"
        self.report["first_mismatch"] = "Attempt 2, block 2, Door.Open expected true, observed false"
        attempt = self.report["attempts"][1]
        step = attempt["steps"][1]
        attempt["outcome"] = step["outcome"] = "mismatch"
        step["checks"]["Door.Open"]["observed"] = False
        self.assertEqual(cli.verify(self.report, self.plan, "Run_Test", 1, True), 1)
        step["checks"]["KeyCount"]["observed"] = 1
        with self.assertRaises(cli.InvalidReport):
            cli.verify(self.report, self.plan, "Run_Test", 1, True)

    def test_inventory_examples(self):
        with tempfile.TemporaryDirectory() as folder:
            project = Path(folder) / "PlanTrial.uproject"
            project.write_text("{}")
            for name in ("InventorySameMap", "InventoryMenu", "InventoryHarbor"):
                args = ["--executable", sys.executable, "--saved", folder, "--scenario", name,
                        "--map", "L_Menu", "--inventory-example", "--editor-project", str(project)]

                def success(command, timeout, check):
                    self.assertEqual(command[1:4], [str(project.resolve()), "L_Menu", "-game"])
                    self.assertIn("-PlanInventory", command)
                    self.assertNotIn("-EDbgDepotExample", command)
                    run_id = next(arg.split("=")[1] for arg in command if arg.startswith("-EDbgRunId="))
                    root = Path(folder) / "ExtendedDebug"
                    plan = cli.read_json(root / "Scenarios" / (name + ".json"), 16384)
                    self.assertEqual(plan["steps"][0].get("arrival_map"), "L_Harbor" if name == "InventoryHarbor" else None)
                    self.assertEqual(plan["repeats"], 1)
                    checks = {k: {"expected": v, "observed": v} for k, v in plan["steps"][0]["expect"].items()}
                    report = self.report | {"run_id": run_id, "scenario": plan, "attempts": [{
                        "attempt": 1, "outcome": "passed", "cleaned": True,
                        "steps": [{"step": 1, "outcome": "passed", "checks": checks}]}]}
                    out = root / "Runs" / run_id
                    out.mkdir(parents=True)
                    (out / "result.json").write_text(json.dumps(report), encoding="utf-8")
                    return subprocess.CompletedProcess(command, 0)

                with patch.object(cli.subprocess, "run", side_effect=success):
                    self.assertEqual(cli.main(args), 0)

    def test_launch_fresh_result_and_reject_crash(self):
        with tempfile.TemporaryDirectory() as folder:
            args = ["--executable", sys.executable, "--saved", folder, "--scenario", "DepotDoor",
                    "--map", "L_DepotTest", "--depot-example", "--timeout", "3"]

            def success(command, timeout, check):
                self.assertEqual(timeout, 3)
                run_id = next(arg.split("=")[1] for arg in command if arg.startswith("-EDbgRunId="))
                out = Path(folder) / "ExtendedDebug" / "Runs" / run_id
                out.mkdir(parents=True)
                (out / "result.json").write_text(json.dumps(self.report | {"run_id": run_id}), encoding="utf-8")
                return subprocess.CompletedProcess(command, 0)

            with patch.object(cli.subprocess, "run", side_effect=success):
                self.assertEqual(cli.main(args), 0)
            with patch.object(cli.subprocess, "run", return_value=subprocess.CompletedProcess([], -1)):
                self.assertEqual(cli.main(args), 2)
            with patch.object(cli.subprocess, "run", side_effect=subprocess.TimeoutExpired("game", 3)):
                self.assertEqual(cli.main(args), 2)


if __name__ == "__main__":
    unittest.main()
