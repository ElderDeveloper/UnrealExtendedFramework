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


def asset_capture(run_id):
    return dict(run_id=run_id, session_id="recorder", build_id="", process_id=22,
                local_clock_monotonic_seconds=1000, capture_start_bookmark_platform_seconds=1000.01,
                capture_stop_bookmark_platform_seconds=1001.5)


def inventory_hold(run_id, step=1):
    item = dict(path="/Engine/EngineResources/DefaultTexture.DefaultTexture", required=True, code="Ready")
    base = dict(group="PlanInventory", playtest=run_id, attempt=1, step=step, session="game",
                requestId=str(step), transitionId=str(step + 1), leaseId=str(step), totalItems=1.0,
                omittedItems=0.0, items=[item], processId=22, buildId="", runId=run_id,
                captureSessionId="recorder", timebase="process_platform_seconds", durationMs=0.0)
    rows = [dict(base, stage="Requested", leaseId="0", items=[dict(item, code="")]),
            dict(base, stage="Completed", code="Ready"), dict(base, stage="Released", code="Explicit")]
    for index, row in enumerate(rows):
        elapsed = step / 2 + index * .01
        row.update(platformSeconds=1000 + elapsed, captureElapsedSeconds=elapsed)
    return rows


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
            "platform": "Linux", "build": "Development", "engine": "5.6", "dropped_events": 0,
            "timeline": [{"event": "start", "field": "DepotDoor", "sequence": 1},
                         {"event": "finish", "field": "passed", "sequence": 2}],
            "attempts": [{"attempt": n, "outcome": "passed", "cleaned": True, "steps": copy.deepcopy(blocks)}
                         for n in range(1, 4)],
        }

    def test_fixture_pass(self):
        self.assertEqual(cli.verify(self.report, self.plan, "Run_Test", 0), 0)

    def test_non_passing_process(self):
        self.report["outcome"] = self.report["timeline"][-1]["field"] = "mismatch"
        with self.assertRaises(cli.InvalidReport):
            cli.verify(self.report, self.plan, "Run_Test", 1)
        self.report["first_mismatch"] = "Door.Open did not match"
        attempt = self.report["attempts"][1]
        attempt["outcome"] = attempt["steps"][1]["outcome"] = "mismatch"
        attempt["steps"][1]["checks"]["Door.Open"]["observed"] = False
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
            lambda r: r.update(schema=True),
            lambda r: r.update(player=False),
            lambda r: r.update(platform=""),
            lambda r: r["attempts"][0].update(attempt=True),
            lambda r: r["timeline"][-1].update(sequence=3),
            lambda r: r.update(dropped_events=1),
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
        with self.assertRaises(cli.InvalidReport):
            cli.verify(self.report, self.plan, "Run_Test", 0, True, windows_game=True)
        for platform in ("Windows", "WindowsEditor"):
            self.report["platform"] = platform
            self.assertEqual(cli.verify(self.report, self.plan, "Run_Test", 0, True, windows_game=True), 1)
        for code, windows in ((0, False), (2, True), (-1, True)):
            with self.assertRaises(cli.InvalidReport):
                cli.verify(self.report, self.plan, "Run_Test", code, True, windows_game=windows)
        step["checks"]["KeyCount"]["observed"] = 1
        with self.assertRaises(cli.InvalidReport):
            cli.verify(self.report, self.plan, "Run_Test", 1, True)

    def test_refuse_modified_example_without_overwriting_it(self):
        with tempfile.TemporaryDirectory() as folder:
            saved = Path(folder) / "ExtendedDebug/Scenarios/DepotDoor.json"
            saved.parent.mkdir(parents=True)
            altered = json.dumps(self.plan | {"repeats": 1})
            saved.write_text(altered)
            with patch.object(cli.subprocess, "run") as process:
                self.assertEqual(cli.main(["--executable", sys.executable, "--saved", folder,
                                          "--scenario", "DepotDoor", "--map", "L_DepotTest", "--depot-example"]), 2)
                process.assert_not_called()
            self.assertEqual(saved.read_text(), altered)

    def test_trace_must_match_run_and_scenario(self):
        with tempfile.TemporaryDirectory() as folder:
            base = Path(folder)
            capture = base / "PerfSentinel/Run_Test/Trial_001"
            capture.mkdir(parents=True)
            metadata = capture / "Trial_001.metadata.json"
            trace = capture / "Trial_001.utrace"
            record = {"scenario": "InventoryMenu", "run_id": "Run_Test", "session_id": "123",
                      "process_role": "standalone", "trace_file": str(trace), "duration_seconds": 1.1}
            metadata.write_text(json.dumps(record))
            with self.assertRaises(cli.InvalidReport):
                cli.verify_capture(base, "Run_Test", "InventoryMenu")
            trace.write_bytes(b"fake")
            cli.verify_capture(base, "Run_Test", "InventoryMenu")
            context = capture / "runtime_context.json"
            context.write_text(json.dumps({"session": trace.stem, "rhi": "D3D12"}))
            cli.verify_capture(base, "Run_Test", "InventoryMenu", "D3D12")
            with self.assertRaises(cli.InvalidReport):
                cli.verify_capture(base, "Run_Test", "InventoryMenu", "D3D11")
            context.write_text(json.dumps({"session": "older", "rhi": "D3D12"}))
            with self.assertRaises(cli.InvalidReport):
                cli.verify_capture(base, "Run_Test", "InventoryMenu", "D3D12")
            for change in ({"scenario": "InventoryHarbor"}, {"run_id": "Old"}, {"trace_file": str(metadata)},
                           {"duration_seconds": 0}, {"duration_seconds": True}, {"process_role": "server"}):
                metadata.write_text(json.dumps(record | change))
                with self.assertRaises(cli.InvalidReport):
                    cli.verify_capture(base, "Run_Test", "InventoryMenu")

    def test_gameplay_trace_contract(self):
        with tempfile.TemporaryDirectory() as folder:
            args = ["--executable", sys.executable, "--saved", folder, "--scenario", "DepotDoor",
                    "--map", "L_DepotTest", "--depot-example", "--gameplay-trace"]

            def launch(command, timeout, check):
                self.assertIn("-EDbgGameplayTrace", command)
                run_id = next(arg.split("=")[1] for arg in command if arg.startswith("-EDbgRunId="))
                out = Path(folder) / "ExtendedDebug" / "Runs" / run_id
                out.mkdir(parents=True)
                info = {"file": "gameplay-trace.json", "rows": 1, "dropped": 2}
                report = self.report | {"run_id": run_id, "gameplay_trace": info}
                (out / "result.json").write_text(json.dumps(report), encoding="utf-8")
                if fault != "missing":
                    row = {"playtest": run_id, "attempt": 3, "step": 2, "stage": "Playtest.Finish", "detail": "passed"}
                    trace = {"version": 1, "dropped": 2, "events": [row]}
                    if fault == "foreign":
                        row["playtest"] = "Run_Other"
                    if fault in ("Editor", "Process"):
                        row["scope"] = fault
                    if fault == "step":
                        row["step"] = 3
                    if fault == "terminal":
                        row["detail"] = "mismatch"
                    if fault == "rows":
                        trace["events"].clear()
                    if fault == "dropped":
                        trace["dropped"] = 1
                    (out / "gameplay-trace.json").write_text(json.dumps(trace), encoding="utf-8")
                return subprocess.CompletedProcess(command, 0)

            with patch.object(cli.subprocess, "run", side_effect=launch):
                for fault in (None, "foreign", "Editor", "Process", "step", "terminal", "rows", "dropped", "missing"):
                    with self.subTest(fault=fault):
                        self.assertEqual(cli.main(args), 2 if fault else 0)

    def test_asset_trace_contract(self):
        with tempfile.TemporaryDirectory() as folder:
            args = ["--executable", sys.executable, "--saved", folder, "--scenario", "DepotDoor",
                    "--map", "L_DepotTest", "--depot-example", "--asset-trace"]

            def launch(command, timeout, check):
                self.assertIn("-EDbgAssetTrace", command)
                self.assertNotIn("-EDbgGameplayTrace", command)
                run_id = next(arg.split("=")[1] for arg in command if arg.startswith("-EDbgRunId="))
                out = Path(folder) / "ExtendedDebug" / "Runs" / run_id
                out.mkdir(parents=True)
                row = {"playtest": run_id, "attempt": 1, "step": 2, "stage": "Requested", "session": "Test",
                       "requestId": "1", "totalItems": 0, "omittedItems": 0, "items": []}
                events = [] if case == "empty" else [row, row | {"stage": "Completed"}]
                info = {"file": "asset-trace.json", "rows": len(events), "dropped": 0}
                report = self.report | {"run_id": run_id, "asset_trace": info}
                data = {"schema": "Extended.Assets.1", "droppedEvents": 0, "events": events}
                if case == "schema":
                    data["schema"] = "Extended.AssetLoads.1"
                if case == "duration":
                    row["durationMs"] = -1
                if case == "foreign":
                    row["playtest"] = "Other"
                if case == "session":
                    row["session"] = "Another"
                if case == "process":
                    row["stage"] = "Sync"
                if case == "step":
                    row["step"] = 3
                if case == "items":
                    row["totalItems"] = 1
                if case == "dropped":
                    info["dropped"] = 1
                if case == "rows":
                    info["rows"] = 0
                if case == "redirect":
                    info["file"] = "../asset-trace.json"
                (out / "result.json").write_text(json.dumps(report), encoding="utf-8")
                if case != "missing":
                    (out / "asset-trace.json").write_text(json.dumps(data), encoding="utf-8")
                return subprocess.CompletedProcess(command, 0)

            with patch.object(cli.subprocess, "run", side_effect=launch):
                for case in ("valid", "empty", "foreign", "session", "process", "step", "items",
                             "dropped", "rows", "redirect", "missing", "schema", "duration"):
                    with self.subTest(case=case):
                        self.assertEqual(cli.main(args), 0 if case in ("valid", "empty") else 2)

    def test_each_inventory_hold_owns_one_request_and_lease(self):
        scenario = {"repeats": 1, "steps": [{}, {}]}
        rows = inventory_hold("run") + inventory_hold("run", 2)
        requests = cli.verify_inventory_assets(rows, scenario, asset_capture("run"))
        self.assertEqual(requests, [rows[0], rows[3]])
        for index, change in ((4, {"step": 1}), (4, {"attempt": 2}), (2, {"stage": "Abandoned"}),
                              (5, {"transitionId": "2"}), (3, {"requestId": "1"}), (1, {"code": "TypeMismatch"}),
                              (4, {"items": []}), (5, {"leaseId": "1"}), (0, {"leaseId": "1"}),
                              (2, {"items": [dict(rows[2]["items"][0], path="/Game/Wrong.Wrong")]})):
            altered = rows.copy()
            altered[index] = rows[index] | change
            with self.subTest(index=index, change=change), self.assertRaises(cli.InvalidReport):
                cli.verify_inventory_assets(altered, scenario)
        for altered in ([], rows[:-1], rows * 2, rows[3:] + rows[:3]):
            with self.assertRaises(cli.InvalidReport):
                cli.verify_inventory_assets(altered, scenario)

    def test_inventory_capture_identity_and_coverage(self):
        capture = asset_capture("run")
        info = dict(file="asset-trace.json", rows=3, dropped=0)
        report = dict(scenario=dict(repeats=1, steps=[{}]), asset_trace=info)
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / info["file"]

            def verify(rows, dropped=0, metadata=capture):
                info["dropped"] = dropped
                data = dict(schema="Extended.Assets.1", events=rows, droppedEvents=dropped)
                path.write_text(json.dumps(data))
                return cli.verify_asset_trace(report, path.parent, "run", True, metadata)

            rows = inventory_hold("run")
            self.assertEqual(verify(rows)[0]["items"][0]["package"], "/Engine/EngineResources/DefaultTexture")
            # Blank capture build IDs allow a consistent Foundation launch ID, never an explicit mismatch.
            launch = [dict(row, buildId="launch") for row in rows]
            self.assertEqual(verify(launch)[0]["buildId"], "launch")
            verify(launch, metadata=dict(capture, build_id="launch"))
            for events in (launch, rows):
                with self.assertRaisesRegex(cli.InvalidReport, "another capture"):
                    verify(events, metadata=dict(capture, build_id="stale"))
            for index, change in ((0, dict(captureSessionId="game")), (2, dict(buildId="other")),
                                  (1, dict(processId=12)), (0, dict(runId="other")), (1, dict(session="stale")),
                                  (0, dict(captureElapsedSeconds=.52)), (1, dict(timebase="trace_seconds")),
                                  (0, dict(platformSeconds=1000, captureElapsedSeconds=0)),
                                  (2, dict(platformSeconds=1002, captureElapsedSeconds=2)),
                                  (1, dict(platformSeconds=1000.1, captureElapsedSeconds=.1)),
                                  (2, dict(omittedItems=1, totalItems=2)), (0, dict(leaseId=0))):
                bad = rows.copy()
                bad[index] = rows[index] | change
                with self.subTest(index=index, change=change), self.assertRaises(ValueError):
                    verify(bad)
            with self.assertRaisesRegex(cli.InvalidReport, "Incomplete"):
                verify(rows, dropped=1)
            for field in ("local_clock_monotonic_seconds", "capture_stop_bookmark_platform_seconds", "process_id"):
                with self.subTest(field=field), self.assertRaises(cli.InvalidReport):
                    verify(rows, metadata=capture | {field: None})
            for bad_json in ('{"events":[],"events":[]}', " " * (4 * 1024 * 1024) + "{}"):
                path.write_text(bad_json)
                with self.assertRaisesRegex(cli.InvalidReport, "Duplicate|oversized"):
                    cli.verify_asset_trace(report, path.parent, "run", True, capture)

    def test_inventory_examples(self):
        with tempfile.TemporaryDirectory() as folder:
            project = Path(folder) / "PlanTrial.uproject"
            project.write_text("{}")
            for name in ("InventorySameMap", "InventoryHoldLifecycle", "InventoryMenu", "InventoryHarbor"):
                args = ["--executable", sys.executable, "--saved", folder, "--scenario", name,
                        "--map", "L_Menu", "--inventory-example", "--editor-project", str(project)]
                if name == "InventoryHarbor":
                    args.extend(["--capture", "--gameplay-trace", "--asset-trace"])

                def success(command, timeout, check):
                    self.assertEqual(command[1:4], [str(project.resolve()), "L_Menu", "-game"])
                    self.assertIn("-PlanInventory", command)
                    self.assertNotIn("-EDbgDepotExample", command)
                    run_id = next(arg.split("=")[1] for arg in command if arg.startswith("-EDbgRunId="))
                    root = Path(folder) / "ExtendedDebug"
                    if name == "InventoryHarbor":
                        self.assertIn("-PlanInventoryCapture", command)
                        self.assertIn("-tracetailmb=0", command)
                        self.assertIn("-EDbgAssetTrace", command)
                        settings = next(arg for arg in command if arg.startswith("-ini:Game:"))
                        self.assertIn(":CaptureProfile=LightweightBaseline", settings)
                        self.assertIn("[/Script/ExtendedFoundation.EFAssetSettings]:bEnableAssetMetrics=True", settings)
                        self.assertIn("-PerfSentinelRunId=" + run_id, command)
                        self.assertIn("-PerfSentinelRole=standalone", command)
                        capture = root.parent / "PerfSentinel" / run_id / "Trial_001"
                        capture.mkdir(parents=True)
                        trace = capture / "Trial_001.utrace"
                        trace.write_bytes(b"example")
                        (capture / "Trial_001.metadata.json").write_text(json.dumps({
                            **asset_capture(run_id), "scenario": name, "process_role": "standalone",
                            "trace_file": str(trace), "duration_seconds": 1.5
                        }))
                    else:
                        self.assertNotIn("-PlanInventoryCapture", command)
                    plan = cli.read_json(root / "Scenarios" / (name + ".json"), 16384)
                    self.assertEqual(plan["steps"][0].get("arrival_map"), "L_Harbor" if name == "InventoryHarbor" else None)
                    self.assertEqual(plan["repeats"], 1)
                    if name == "InventoryHoldLifecycle":
                        self.assertEqual([s["action"] for s in plan["steps"]], ["ReleaseInventory", "PauseWithInventory"])
                        self.assertEqual([s["expect"]["Loading.TimedOut"] for s in plan["steps"]], [False, True])
                    steps = [{"step": index, "outcome": "passed",
                              "checks": {k: {"expected": v, "observed": v} for k, v in step["expect"].items()}}
                             for index, step in enumerate(plan["steps"], 1)]
                    report = self.report | {"run_id": run_id, "scenario": plan, "attempts": [{
                        "attempt": 1, "outcome": "passed", "cleaned": True,
                        "steps": steps}]}
                    report["timeline"][0]["field"] = name
                    out = root / "Runs" / run_id
                    out.mkdir(parents=True)
                    if name == "InventoryHarbor":
                        self.assertIn("-EDbgGameplayTrace", command)
                        report["gameplay_trace"] = {"file": "gameplay-trace.json", "rows": 1, "dropped": 0}
                        report["asset_trace"] = {"file": "asset-trace.json", "rows": 3, "dropped": 0}
                        assets = inventory_hold(run_id)
                        (out / "asset-trace.json").write_text(json.dumps(
                            {"schema": "Extended.Assets.1", "events": assets, "droppedEvents": 0}))
                        event = {"playtest": run_id, "attempt": 1, "step": 1, "stage": "Playtest.Finish", "detail": "passed"}
                        (out / "gameplay-trace.json").write_text(json.dumps({"version": 1, "dropped": 0, "events": [event]}))
                    else:
                        self.assertNotIn("-EDbgGameplayTrace", command)
                        self.assertFalse(any("bEnableAssetMetrics" in arg for arg in command))
                    (out / "result.json").write_text(json.dumps(report), encoding="utf-8")
                    return subprocess.CompletedProcess(command, 0)

                with patch.object(cli.subprocess, "run", side_effect=success):
                    self.assertEqual(cli.main(args), 0)

    def test_packaged_renderer_is_explicit_and_cannot_hide_a_crash(self):
        with tempfile.TemporaryDirectory() as folder:
            args = ["--executable", sys.executable, "--saved", folder, "--scenario", "InventoryHarbor",
                    "--map", "L_Menu", "--inventory-example", "--capture"]
            with patch.object(cli.sys, "platform", "win32"), patch.object(cli.subprocess, "run") as run:
                run.return_value = subprocess.CompletedProcess([], 777003)
                self.assertEqual(cli.main(args), 2)
                self.assertNotIn("-dx11", run.call_args.args[0])
                self.assertNotIn("-dx12", run.call_args.args[0])
                self.assertEqual(cli.main(args + ["--dx12"]), 2)
                self.assertIn("-dx12", run.call_args.args[0])
                self.assertNotIn("-dx11", run.call_args.args[0])
                self.assertEqual(cli.main(args + ["--dx11"]), 2)
                self.assertIn("-dx11", run.call_args.args[0])
            with patch.object(cli.sys, "platform", "linux"), patch.object(cli.subprocess, "run") as run:
                self.assertEqual(cli.main(args + ["--dx11"]), 2)
                self.assertEqual(cli.main(args + ["--dx12"]), 2)
                run.assert_not_called()

    def test_launch_fresh_result_and_reject_crash(self):
        with tempfile.TemporaryDirectory() as folder:
            args = ["--executable", sys.executable, "--saved", folder, "--scenario", "DepotDoor",
                    "--map", "L_DepotTest", "--depot-example", "--timeout", "3"]

            def success(command, timeout, check):
                self.assertEqual(timeout, 3)
                self.assertNotIn("-EDbgAssetTrace", command)
                self.assertNotIn("-EDbgGameplayTrace", command)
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
