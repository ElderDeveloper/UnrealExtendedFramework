"""Synthetic evidence for inventory capture checks. No engine or actual trace required."""
import json
from pathlib import Path
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

import analyze_inventory


class InventoryEvidence(unittest.TestCase):
    def setUp(self):
        self.travel = dict(phase="map_load", transition="I1_A1_T2", status="complete", start_seconds=1,
                           end_seconds=2, duration_ms=1000, inventory_overlap_ms=990, frame_count=2,
                           framework_timeout_reported=True,
                           marker_times={"InventorySyncStart": [.6], "InventorySyncEnd": [2.99]})
        self.ready = dict(self.travel, phase="post_load", start_seconds=2, end_seconds=3)
        self.metadata = dict(run_id="run", session_id="capture", process_id=42, process_role="standalone",
                             build_id="test", scenario="InventoryHarbor", local_clock_monotonic_seconds=999.9,
                             capture_start_bookmark_platform_seconds=1000, capture_stop_bookmark_platform_seconds=1004)
        self.window = dict(capture_start_seconds=.5, capture_stop_seconds=4.5)

    def test_harbor_needs_a_single_contiguous_transition(self):
        analyze_inventory.check_phases("InventoryHarbor", [self.travel, self.ready])
        for change in (dict(transition="I1_A1_T3"), dict(start_seconds=2.001), dict(status="missing_end"),
                       dict(inventory_overlap_ms=None), dict(inventory_overlap_ms=float("nan")),
                       dict(issues=["missing_capture_stop"]), dict(framework_timeout_reported=False)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                analyze_inventory.check_phases("InventoryHarbor", [self.travel, dict(self.ready, **change)])

    def test_release_followed_by_a_new_paused_hold(self):
        release = dict(self.travel, phase="same_map", framework_timeout_reported=False)
        pause = dict(self.ready, phase="same_map", transition="I1_A1_T3")
        analyze_inventory.check_phases("InventoryHoldLifecycle", [release, pause])
        for rows in ([release], [release, release], [pause, release], [release, dict(pause, transition="I1_A1_T2")]):
            with self.subTest(rows=rows), self.assertRaises(ValueError):
                analyze_inventory.check_phases("InventoryHoldLifecycle", rows)

    def test_harbor_uses_one_request_for_both_phases(self):
        request = dict(playtest="run", step=1, attempt=1, transitionId="2", platformSeconds=1000.1)
        phases = [self.travel, self.ready]
        analyze_inventory.check_asset_links([request], self.metadata, phases, self.window)
        for change in (dict(playtest="other"), dict(step=2), dict(attempt=2), dict(transitionId="3"),
                       dict(platformSeconds=1000.01), dict(platformSeconds=1003)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                analyze_inventory.check_asset_links([request | change], self.metadata, phases, self.window)
        for bad in ([], [request, request]):
            with self.assertRaisesRegex(ValueError, "count"):
                analyze_inventory.check_asset_links(bad, self.metadata, phases, self.window)
        for bad in ({}, dict(capture_start_seconds=5), dict(capture_stop_seconds=30)):
            with self.subTest(window=bad), self.assertRaises(ValueError):
                window = self.window | bad if bad else {}
                analyze_inventory.check_asset_links([request], self.metadata, phases, window)
        with self.assertRaisesRegex(ValueError, "InventorySync"):
            bad = dict(self.ready, marker_times={})
            analyze_inventory.check_asset_links([request], self.metadata, [self.travel, bad], self.window)

    def test_another_runs_evidence_cannot_complete_a_partial_report(self):
        metadata = dict(run_id="r", session_id="s", process_role="standalone", scenario="InventoryHarbor")
        with tempfile.TemporaryDirectory() as name:
            report = Path(name).resolve()
            (report / "findings.json").write_text(json.dumps({"context": metadata}))
            for path in ("llm_brief.md", "share_summary.json", "agent_overview.json", "metric_catalog.json"):
                (report / path).write_text("{}")
            db = sqlite3.connect(report / "evidence.sqlite")
            try:
                db.executescript("""
                    CREATE TABLE metric_records(session_id TEXT);
                    INSERT INTO metric_records VALUES ('s');
                    CREATE TABLE evidence_items(table_name, run_id, session_id, start_seconds, row_json);
                """)
                db.executemany("INSERT INTO evidence_items VALUES ('transition_phases', ?, 's', ?, ?)",
                               [("r", 1, json.dumps(self.travel)), ("unrelated", 2, json.dumps(self.ready))])
                db.commit()
            finally:
                db.close()
            with self.assertRaisesRegex(ValueError, "Expected 2 phases"):
                analyze_inventory.check_report(report, metadata)
            with self.assertRaisesRegex(ValueError, "another capture"):
                analyze_inventory.check_report(report, dict(metadata, session_id="old"))

class CopiedTrial(unittest.TestCase):
    """Use the copied playtest verifier, Foundation reader and performance analyzer together."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.project = self.root / "Plan Trial.uproject"
        self.project.write_text("{}")
        self.saved = self.root / "Packaged" / "Saved"
        source = Path(__file__).resolve().parents[2]
        for plugin in ("UnrealExtendedDebug", "UnrealExtendedFoundation", "UnrealExtendedPerfSentinel"):
            scripts = self.root / "Plugins" / plugin / "Scripts"
            scripts.mkdir(parents=True)
            for script in (source / plugin / "Scripts").glob("*.py"):
                shutil.copyfile(script, scripts / script.name)

        self.run_id = "Run_" + "b" * 32
        self.run = self.saved / "ExtendedDebug/Runs" / self.run_id
        self.run.mkdir(parents=True)
        self.result = dict(run_id=self.run_id, scenario=dict(id="InventoryHarbor", repeats=1, steps=[{}]),
                           complete=True, outcome="passed")
        (self.run / "result.json").write_text(json.dumps(self.result))
        capture = self.saved / "PerfSentinel" / self.run_id / "Trial_001"
        capture.mkdir(parents=True)
        trace = capture / "Trial_001.utrace"
        trace.write_bytes(b"fake")
        self.metadata = dict(run_id=self.run_id, session_id="capture", process_id=42, process_role="standalone",
                             build_id="", scenario="InventoryHarbor", local_clock_monotonic_seconds=999.9,
                             capture_start_bookmark_platform_seconds=1000, capture_stop_bookmark_platform_seconds=1004,
                             trace_file=str(trace), duration_seconds=4.1, engine_version="5.8.0",
                             budgets=dict(frame_budget_ms=16.67, hitch_threshold_ms=50))
        (capture / "Trial_001.metadata.json").write_text(json.dumps(self.metadata))

    def read(self, require_assets=False):
        return analyze_inventory.read_inventory(self.project, self.saved, self.run_id, require_assets)[-1]

    def assets(self):
        item = dict(path="/Engine/EngineResources/DefaultTexture.DefaultTexture", required=True, code="Ready")
        base = dict(playtest=self.run_id, runId=self.run_id, session="loader", captureSessionId="capture",
                    buildId="", processId=42, timebase="process_platform_seconds", attempt=1, step=1,
                    requestId="5", leaseId="5", transitionId="2", group="PlanInventory",
                    totalItems=1.0, omittedItems=0.0, items=[item])
        events = [dict(base, stage="Requested", leaseId="0", platformSeconds=1000.1, captureElapsedSeconds=.2),
                  dict(base, stage="Completed", code="Ready", platformSeconds=1000.2, captureElapsedSeconds=.3),
                  dict(base, stage="Released", code="Explicit", platformSeconds=1000.2, captureElapsedSeconds=.3)]
        info = dict(file="asset-trace.json", rows=3, dropped=0)
        (self.run / "result.json").write_text(json.dumps(self.result | dict(asset_trace=info)))
        trace = dict(schema="Extended.Assets.1", events=events, droppedEvents=0)
        (self.run / info["file"]).write_text(json.dumps(trace))
        return trace

    def test_optional_trace_is_verified_whenever_present(self):
        self.assertIsNone(self.read())
        with self.assertRaisesRegex(ValueError, "Missing tracked"):
            self.read(require_assets=True)
        trace = self.assets()
        self.assertEqual(self.read()[0]["requestId"], "5")
        for index, change in ((1, dict(code="Failed")), (2, dict(leaseId="8")), (1, dict(items=[])),
                              (0, dict(captureSessionId="stale")), (2, dict(captureElapsedSeconds=2)),
                              (0, dict(totalItems=2, omittedItems=1)), (2, dict(durationMs=-1))):
            events = trace["events"].copy()
            events[index] = events[index] | change
            (self.run / "asset-trace.json").write_text(json.dumps(trace | dict(events=events)))
            with self.subTest(change=change), self.assertRaises(ValueError):
                self.read()
        (self.run / "result.json").write_text(json.dumps(self.result))
        with self.assertRaisesRegex(ValueError, "Missing tracked"):
            self.read()
        self.assets()
        (self.root / "Plugins/UnrealExtendedFoundation/Scripts/ef_asset_usage.py").unlink()
        with self.assertRaisesRegex(ValueError, "Missing Foundation"):
            self.read()

    def test_cli_matches_foundation_requests_to_real_performance_report(self):
        self.assets()
        version = self.root / "Engine/Build/Build.version"
        version.parent.mkdir(parents=True)
        version.write_text(json.dumps(dict(MajorVersion=5, MinorVersion=8)))
        out = self.root / "out"
        args = ["analyze_inventory.py", "--engine-root", str(self.root), "--project", str(self.project),
                "--saved", str(self.saved), "--run-id", self.run_id, "--out", str(out), "--require-assets"]
        run = subprocess.run

        def extract(command, **options):
            if command[0] == sys.executable:
                return run(command, **options)
            if isinstance(command, str):
                self.assertIn(' -run="PerfSentinelAnalyze" ', command)
            else:
                self.assertIn("-run=PerfSentinelAnalyze", command)
            # Simulate only the native UE extractor. The Python analyzer and its SQLite output are real.
            marks = [(.5, "PerfSentinel.CaptureStart"), (.6, "PerfSentinel: I1_A1_T2_InventorySyncStart"),
                     (1, "PerfSentinel: I1_A1_T2_HarborTravelStart"), (2, "PerfSentinel: I1_A1_T2_HarborMapLoaded"),
                     (2.9, "PerfSentinel: I1_A1_T2_FrameworkTimeout"), (2.99, "PerfSentinel: I1_A1_T2_InventorySyncEnd"),
                     (3, "PerfSentinel: I1_A1_T2_HarborScreenHidden"), (4.5, "PerfSentinel.CaptureStop")]
            native = dict(schema_version=2, duration_seconds=5,
                          bookmarks=[dict(time_seconds=t, text=text) for t, text in marks],
                          game_frames=[dict(index=i, start_seconds=i, end_seconds=i + .016, duration_ms=16)
                                       for i in (1, 2)])
            (out / "native_evidence.json").write_text(json.dumps(native))
            return subprocess.CompletedProcess(command, 0)

        with patch.object(sys, "argv", args), patch.object(subprocess, "run", side_effect=extract):
            analyze_inventory.main()
        requests = self.read(True)
        for bad in (dict(process_id=456), dict(build_id="stale"), dict(local_clock_monotonic_seconds=999.7)):
            with self.assertRaisesRegex(ValueError, "another capture"):
                analyze_inventory.check_report(out / "report", self.metadata | bad, requests)
        db = sqlite3.connect(out / "report/evidence.sqlite")
        try:
            db.execute("DELETE FROM metric_records")
            db.commit()
        finally:
            db.close()
        with self.assertRaisesRegex(ValueError, "No metrics"):
            analyze_inventory.check_report(out / "report", self.metadata, requests)


if __name__ == "__main__":
    unittest.main()
