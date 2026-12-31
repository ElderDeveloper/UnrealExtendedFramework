from __future__ import annotations

import json
import sqlite3
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from test_perf_sentinel_analyze import ANALYZER, MODULE, QUERY, native_evidence

sys.path.insert(0, str(ANALYZER.parent))
try:
    import perf_sentinel_studies as studies
finally:
    sys.path.pop(0)


def mark(t: float, text: str) -> dict:
    return {"time_seconds": t, "text": text if text.startswith("PerfSentinel.") else f"PerfSentinel: {text}"}


def transitions() -> dict:
    native = native_evidence()
    native["bookmarks"] = [
        mark(0, "PerfSentinel.CaptureStart"), mark(.1, "I1_A1_T7_StaleTravelStart"),
        mark(.5, "PerfSentinel.CaptureStop"), mark(.8, "PerfSentinel.CaptureStart"),
        mark(.8, "I1_A1_T7_HarborTravelStart"), mark(1.2, "I1_A1_T7_InventorySyncStart"),
        mark(2, "I1_A1_T7_HarborMapLoaded"), mark(4, "I1_A1_T7_InventorySyncEnd"),
        mark(5, "I1_A1_T7_HarborScreenHidden"), mark(3.01, "PerfSentinel.Unfocused.Begin"),
        mark(3.2, "PerfSentinel.Unfocused.End"), mark(6, "PerfSentinel.CaptureStop"),
        mark(6.1, "I1_A1_T7_HarborScreenHidden"), mark(9, "PerfSentinel.CaptureStop")]
    native["timing_events"].append({"frame_index": 2, "thread": "GPU", "timeline_index": 3, "timer": "DrawScene",
                                    "start_seconds": 2, "end_seconds": 2.06, "depth": 0})
    return native


class StudyTests(unittest.TestCase):
    def phases(self, native: dict) -> list[dict]:
        capture = MODULE.apply_capture_window(native)
        details = studies.hitch_details(native, MODULE.build_frame_attribution(native, 50))
        return studies.transition_phases(native, capture, details, 50)

    def test_last_capture_first_stop_focus_and_boundary_ownership(self):
        native = transitions()
        before, after = self.phases(native)
        self.assertEqual(before["duration_ms"], 1200)
        self.assertEqual(after["duration_ms"], 3000)
        self.assertEqual(after["inventory_overlap_ms"], 2000)
        self.assertEqual((before["frame_count"], after["frame_count"]), (1, 1))
        self.assertEqual((after["p95_ms"], after["p99_ms"], after["hitch_count"]), (80, 80, 1))
        self.assertEqual([row["kind"] for row in after["top_contributors"]], ["gpu", "cpu", "cpu"])
        self.assertEqual([row["self_ms"] for row in after["top_contributors"]], [60, 50, 20])
        self.assertFalse(after["framework_timeout_reported"])
        samples = [{"platform_seconds": 10 + t, "memory_used_physical_bytes": value * 1048576}
                   for t, value in ((1.9, 8), (2, 20), (3, 23), (5, 80))]
        self.assertEqual(studies.phase_memory([before, after], samples, {}), [])
        points = studies.phase_memory([before, after], samples, {"offset_seconds": -10, "status": "anchored"})
        self.assertEqual(len(points), 3)
        self.assertIsNone(before["physical_growth_mib"])
        self.assertEqual(after["physical_growth_mib"], 3)

    def test_incomplete_conflicting_and_parallel_instances_do_not_mix(self):
        native = transitions()
        native["bookmarks"] += [mark(1, "I2_A1_T7_HarborTravelStart"), mark(4, "I2_A1_T7_FrameworkTimeout"),
                                mark(1, "I3_A1_T7_HarborTravelStart"), mark(2, "I3_A1_T7_HarborTravelStart"),
                                mark(2, "I2_A2_T7_HarborScreenHidden")]
        rows = self.phases(native)
        second = next(row for row in rows if row["transition"] == "I2_A1_T7")
        self.assertIsNone(second["duration_ms"])
        self.assertIsNone(second["map_loaded_seconds"])
        self.assertEqual(second["observed_ms"], 5000)
        self.assertTrue(second["framework_timeout_reported"])
        self.assertEqual({row["status"] for row in rows}, {"complete", "missing_end", "missing_start", "conflicting_markers"})
        self.assertEqual(self.phases(native_evidence()), [])

    def test_single_map_inventory_hold_has_no_invented_travel_or_timeout(self):
        native = native_evidence()
        native["bookmarks"] = [mark(0, "PerfSentinel.CaptureStart"), mark(1, "I1_A1_T7_InventorySyncStart"),
                               mark(2, "I1_A1_T7_FrameworkTimeout"), mark(2.5, "I1_A1_T7_InventorySyncEnd"),
                               mark(3, "I1_A1_T7_HarborScreenHidden"), mark(4, "PerfSentinel.CaptureStop")]
        row, = self.phases(native)
        self.assertEqual(row["phase"], "same_map")
        self.assertIsNone(row["map_loaded_seconds"])
        self.assertEqual(row["inventory_overlap_ms"], 1500)
        self.assertEqual(row["duration_ms"], 2000)
        self.assertTrue(row["framework_timeout_reported"])
        native["bookmarks"].pop(2)
        self.assertFalse(self.phases(native)[0]["framework_timeout_reported"])

    def test_incomplete_travel_and_out_of_order_timeout(self):
        native = transitions()
        native["bookmarks"] = [event for event in native["bookmarks"] if "MapLoaded" not in event["text"]]
        phase, = self.phases(native)
        self.assertEqual(phase["status"], "missing_map_loaded")
        self.assertIsNone(phase["map_loaded_seconds"])
        self.assertEqual(phase["duration_ms"], 4200)
        native["bookmarks"].append(mark(5.7, "I1_A1_T7_FrameworkTimeout"))
        conflict, = self.phases(native)
        self.assertEqual(conflict["status"], "conflicting_markers")
        self.assertNotIn("hitch_count", conflict)

    def test_pipeline_duration_uses_half_open_frame_intervals(self):
        frames = [{"frame_index": 1, "start_seconds": 1.0, "end_seconds": 2.0},
                  {"frame_index": 2, "start_seconds": 2.0, "end_seconds": 3.0}]
        counter = {"platform_seconds": 2.0, "shader_jobs_remaining": 3, "pso_precache_requests_active": -1}
        event = {"platform_seconds": 2.0, "event_type": "pipeline_state_created", "duration_ms": 50}
        point, span = studies.pipeline_activity({}, frames, [counter], [event], {"offset_seconds": 0}, "cold")
        self.assertEqual(point["hitch_frames"], [2])
        self.assertEqual(span["hitch_frames"], [1])
        self.assertIsNone(point["precache_active"])

    def test_top_classes_missing_from_any_census_are_not_zero(self):
        def census(**classes):
            return {"has_class_breakdown": True, "uobject_classes": [
                {"class": name, "count": count} for name, count in classes.items()]}
        rows = [census(Gone=5, Rare=3, Seen=1), census(Seen=1), census(Rare=30, New=99, Seen=4)]
        self.assertEqual(MODULE.class_breakdown_delta(rows, "uobject_classes"),
                         [{"class": "Seen", "start": 1, "end": 4, "delta": 3}])
        self.assertEqual(MODULE.class_breakdown_delta(rows[:1], "uobject_classes"), [])
        self.assertEqual(MODULE.class_breakdown_delta(rows + [census()], "uobject_classes"), [])

    def test_hitches_distinguish_dropped_windows_from_truncated_scopes(self):
        native = transitions()
        native["hitch_windows"] = [{"frame_index": 2, "events_truncated": True}]
        attribution = MODULE.build_frame_attribution(native, 50)
        self.assertEqual(studies.hitch_details(native, attribution)[0]["status"], "truncated")
        native["hitch_windows"] = []
        native["timing_events"] = []
        missing = studies.hitch_details(native, MODULE.build_frame_attribution(native, 50))
        self.assertEqual(missing[0]["status"], "window_unavailable")
        self.assertIn("partial_hitch_scopes", self.phases(native)[1]["issues"])

    def test_three_post_gc_visits_need_fresh_censuses_and_continuous_class_coverage(self):
        events, counts = [], []
        for i in range(3):
            start = i * 10
            for offset, name in [(0, "level_added"), (1, "level_removed"), (2, "gc")]:
                events.append({"event": name, "level": "Dock", "world": "Harbor", "platform_seconds": start + offset, "duration_ms": 10})
            counts.append({"map_name": "Harbor", "world_inventory_status": "observed", "has_class_breakdown": True,
                           "world_census_start_platform_seconds": start + 3, "world_census_end_platform_seconds": start + 4,
                           "actor_classes": [{"class": "Ship", "count": i + 1}]})
        trend = studies.class_trends(events, counts, 5)[0]
        self.assertEqual(trend["counts"], [1, 2, 3])
        self.assertEqual(trend["status"], "investigate_growth")
        self.assertEqual(studies.class_trends(events, counts, 1)[0]["status"], "inconclusive")
        counts[1]["actor_classes"] = []
        self.assertEqual(studies.class_trends(events, counts, 5)[0]["counts"], [1, None, 3])
        counts[0]["world_census_start_platform_seconds"] = 0
        self.assertIsNone(studies.class_trends(events, counts, 5)[0]["counts"][0])

    def test_explicit_cell_visits_and_uncertain_pipeline_alignment(self):
        events = []
        for route in ("A", "B"):
            for i, stage in enumerate(("requested", "loaded", "activated", "removed")):
                events.append({"event_type": "world_partition_cell", "cell_id": "Pier", "stage": stage, "process_id": 2,
                               "run_id": "r", "session_id": "s", "route": route, "occurrence_id": route, "platform_seconds": i * 0.25})
        self.assertEqual([row["request_to_active_ms"] for row in studies.world_cells(events)], [500, 500])
        events.pop(2)
        self.assertIsNone(studies.world_cells(events)[0]["request_to_active_ms"])
        events.append(events[-2])
        self.assertEqual(studies.world_cells(events)[1]["status"], "conflicting")
        hitch = MODULE.build_frame_attribution(transitions(), 50)
        counters = [{"platform_seconds": 22.01, "shader_jobs_remaining": 18}]
        telemetry = [{"event_type": "pipeline_state_created", "duration_ms": 20, "platform_seconds": 22.09}]
        alignment = {"offset_seconds": -20, "status": "anchored", "uncertainty_ms": 1}
        cold = studies.pipeline_activity({}, hitch, counters, telemetry, alignment, "cold")
        self.assertEqual([row["hitch_frames"] for row in cold], [[2], [2]])
        self.assertNotIn("asset_path", cold[1])
        warm = studies.pipeline_activity({}, hitch, counters, telemetry, {}, "warm")
        self.assertEqual(warm[1]["hitch_frames"], [])
        self.assertNotEqual(warm[0]["cache_state"], cold[0]["cache_state"])

    def test_reset_intervals_and_transport_amounts(self):
        samples = [{"worlds": [{"drivers": [{"total_rpcs_called": count, "connections": [
            {"counter_status": "counter_reset", "sample_interval_seconds": 1, "out_bytes_per_second": 5120, "avg_rtt_ms": 200}]}]}]}
                   for count in (80, 1)]
        network = MODULE.build_network_report({}, samples, {})
        self.assertIsNone(network["metrics"]["peak_outgoing_kib_per_second"])
        self.assertEqual(network["metrics"]["peak_rtt_ms"], 200)
        summary = network["runtime_drivers"][0]["total_rpcs_called"]
        self.assertEqual(summary["counter_reset_count"], 1)
        self.assertIsNone(summary["observed_increment"])


class DashboardTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.report = self.root / "capture"

    def analyze(self, name="capture", role="standalone", telemetry=None):
        base = self.root
        native = transitions()
        native["hitch_threshold_ms"] = 70
        native["timing_scope_totals"] = [{"timer": "BP_Boss", "instance_count": 20, "exclusive_ms": 100, "kind": "cpu"},
                                         {"timer": "Other", "instance_count": 40, "exclusive_ms": 1, "kind": "cpu"}]
        if telemetry is None:
            telemetry = [{"event_type": "instrumented_metrics", "metrics": [{"owner_attribution_status": "observed_live_object",
                          "metric_id": "Tick", "class_asset_path": "/Game/Boat.Boat", "value": 3, "unit": "ms"}]}]
        records = [{**row, "session_id": name, "process_role": role, "run_id": "Route42"} for row in telemetry]
        sidecar = base / "telemetry.ndjson"
        sidecar.write_text("".join(json.dumps(item) + "\n" for item in records))
        meta = {"budgets": {"hitch_threshold_ms": 80}, "scenario": "SecretAccountID", "trace_file": "/home/user/secret", "auth_token": "password",
                "payload": "PrivateBody", "channels": ["frame", "bookmark", "cpu"], "session_id": name,
                "run_id": "Route42", "process_role": role, "telemetry_events_file": str(sidecar)}
        for file, data in (("trace.metadata.json", meta), ("native.json", native)):
            (base / file).write_text(json.dumps(data))
        (base / "trace.utrace").write_bytes(b"placeholder")
        result = subprocess.run([sys.executable, str(ANALYZER), "--trace", str(base / "trace.utrace"),
                                 "--metadata", str(base / "trace.metadata.json"), "--native-evidence", str(base / "native.json"),
                                 "--telemetry-events", str(sidecar), "--out", str(base / name),
                                 "--cache-state", "cold",
                                 "--frame-budget-ms", "33.33", "--hitch-threshold-ms", "50"], text=True, capture_output=True)
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)

    def query(self, op, **kwargs):
        return QUERY.dispatch(self.root, {"operation": op, "session_id": "capture", **kwargs})

    def test_compact_dashboard_and_inspections_match_database_and_safe_export(self):
        self.analyze()
        dashboard = self.query("dashboard")
        self.assertFalse(dashboard["legacy"])
        self.assertTrue(dashboard["indexed"])
        self.assertEqual(dashboard["report"]["budgets"]["hitch_threshold_ms"], 50)
        self.assertTrue(dashboard["report"]["studies"]["hitch_threshold_mismatch"])
        self.assertEqual(self.query("evidence", table="hitch_details", frame_index=2)["rows"][0]["record"]["frame_index"], 2)
        self.assertNotIn("cook", dashboard["report"]["studies"])
        self.assertEqual(dashboard["context"]["run_id"], "Route42")
        self.assertEqual(dashboard["trace_name"], "trace.utrace")
        work = self.query("evidence", table="loading_work")["rows"][0]["record"]
        self.assertEqual((work["main_thread_ms"], work["async_loading_thread_ms"]), (18, 24))
        elapsed = self.query("evidence", table="load_requests")["rows"][0]["record"]
        self.assertEqual(elapsed, {"id": "99", "start_seconds": 1.8, "end_seconds": 1.865, "duration_ms": 65})
        self.assertEqual(dashboard["tables"]["transition_phases"], 2)
        scopes = self.query("evidence", table="timing_events", frame_index=2)
        self.assertEqual(len(scopes["rows"]), 3)
        self.assertEqual(self.query("evidence", table="timer_costs", sort_by="calls")["rows"][0]["record"]["timer"], "Other")
        first = self.query("evidence", table="timer_costs")["rows"][0]["record"]
        self.assertNotIn("asset_path", first)
        self.assertNotIn("attribution", first)
        self.assertNotIn("blueprint_owners", dashboard["tables"])
        self.assertNotIn("/Game/Boat", (self.report / "evidence.sqlite").read_bytes().decode("utf-8", "ignore"))
        row = self.query("metrics", metric_id="frame.duration.p99")["rows"][0]
        source = self.query("evidence", evidence_id=row["record"]["source"]["evidence_ids"][0])
        self.assertEqual(source["rows"][0]["record"]["table_name"], "game_frames")
        self.assertEqual(row["value"], dashboard["report"]["summary"]["p99_frame_ms"])
        shared = (self.report / "share_summary.json").read_text()
        self.assertEqual(json.loads(shared)["frame"]["p99"], row["value"])
        for secret in ("SecretAccountID", "password", "/home/", "127.0.0.1", "PrivateBody", str(self.root), "Route42"):
            self.assertNotIn(secret, shared)
        # A new dashboard does not load the full report into Slate.
        (self.report / "findings.json").write_text("{")
        self.assertEqual(self.query("dashboard"), dashboard)

    def test_nested_metadata_and_old_measurements_do_not_republish_content(self):
        event = {"event_type": "instrumented_metrics", "material_asset_path": "/Game/Mat.Mat", "metrics": [
            {"domain": "FoundationAssets", "metric_id": "RetiredCounter", "value": 7},
            {"domain": "gameplay", "metric_id": "TickCost", "value": 2, "unit": "ms", "instance_id": "/Game/Owner",
             "scope": {"level": "asset", "identity": "/Game/Thing"}, "raw": {"package": "/Game/Other"}}]}
        self.analyze(telemetry=[event])
        for operation in ("metrics", "evidence"):
            result = json.dumps(self.query(operation, limit=200))
            self.assertNotIn("/Game/", result)
            self.assertNotIn("RetiredCounter", result)
            self.assertIn("TickCost", result)
        self.assertEqual(MODULE.project_evidence("runtime_counters", {"asset_compiles_remaining": 3}),
                         {"asset_compiles_remaining": 3})

    def test_v4_read_only_projection_keeps_timing_and_blocks_content(self):
        fixture = ANALYZER.parents[2] / "Tests/PluginPlans/Fixtures/PerfSentinelV4"
        self.report.mkdir()
        for filename in ("agent_overview.json", "evidence_index.json"):
            (self.report / filename).write_bytes((fixture / filename).read_bytes())
        database = self.report / "evidence.sqlite"
        with sqlite3.connect(database) as db:
            db.executescript((fixture / "evidence.sql").read_text())
        db.close()
        before = {f.name: f.read_bytes() for f in self.report.iterdir()}
        self.assertEqual(self.query("dashboard")["report"]["summary"]["worst_frame_ms"], 80)
        self.assertEqual(self.query("evidence", table="game_frames")["rows"][1]["record"]["duration_ms"], 80)
        self.assertEqual(self.query("evidence", table="load_requests")["rows"][0]["record"]["duration_ms"], 65)
        for op in ("overview", "coverage", "dashboard", "evidence", "metrics"):
            data = json.dumps(self.query(op, limit=200))
            for forbidden in ("/Game/Boat", "/Game/Boss", "BossArena", "asset_path", "package_loads",
                              "export_loads", "asset_loading", "cook_chunks", "cook_packages", "load_request_costs"):
                self.assertNotIn(forbidden, data, op)
        for filter_ in ({"table": "package_loads"}, {"table": "cook_packages"},
                        {"evidence_id": "ev:capture:package_loads:95b27126b6fe8c5705a5495bf78afe39"}):
            self.assertFalse(self.query("evidence", **filter_)["rows"])
        with self.assertRaisesRegex(QUERY.QueryError, "Foundation"):
            self.query("evidence", asset_path="/Game/Boss")
        self.assertEqual(before, {f.name: f.read_bytes() for f in self.report.iterdir()})

    def test_retired_command_guides_migration(self):
        fixture = ANALYZER.parents[2] / "Tests/PluginPlans/Fixtures/PerfSentinelV4"
        args = (fixture / "invocation.txt").read_text().split()[2:]
        result = subprocess.run([sys.executable, str(ANALYZER), *args], cwd=self.root, text=True, capture_output=True)
        self.assertEqual(result.returncode, 2)
        self.assertIn("EFAssetAudit", result.stderr)
        self.assertFalse(self.report.exists())

    def test_generation_pinning_legacy_and_corrupt_reports(self):
        self.analyze()
        first = self.query("evidence", table="game_frames", limit=1)
        self.assertEqual(first["next_offset"], 1)
        previous = first["report_generation_id"]
        second = self.query("evidence", table="game_frames", limit=1, offset=1, expected_generation_id=previous)
        self.assertNotEqual(first["rows"][0]["evidence_id"], second["rows"][0]["evidence_id"])
        self.analyze()
        for op in ("dashboard", "metrics", "evidence"):
            with self.assertRaises(QUERY.PublicationChanged):
                self.query(op, expected_generation_id=previous)
        index = self.report / "evidence_index.json"
        current = json.loads(index.read_text())
        current["report_generation_id"] = previous
        index.write_text(json.dumps(current))
        with self.assertRaises(QUERY.PublicationChanged):
            self.query("dashboard")
        legacy = self.root / "legacy"
        legacy.mkdir()
        findings = legacy / "findings.json"
        findings.write_text(json.dumps({"summary": {"p99_frame_ms": 20}, "scenario": "Legacy", "findings": [{"confidence": .7}]}))
        old = self.query("dashboard", session_id="legacy")
        self.assertTrue(old["legacy"])
        self.assertEqual(old["report"]["findings"][0]["confidence"], .7)
        self.assertFalse(old["indexed"])
        findings.write_text("{")
        with self.assertRaises(json.JSONDecodeError):
            self.query("dashboard", session_id="legacy")
        with self.assertRaises(QUERY.QueryError):
            self.query("dashboard", session_id="../legacy")

    def test_session_listing_detects_insertion_and_isolates_bad_utf8(self):
        self.analyze()
        legacy = self.root / "BadCase"
        legacy.mkdir()
        (legacy / "agent_overview.json").write_bytes(b"\xff")
        sessions = self.query("list_sessions")
        self.assertEqual({row["session_id"]: row["status"] for row in sessions["rows"]},
                         {"capture": "available", "BadCase": "unavailable"})
        self.analyze("NewCapture")
        with self.assertRaises(QUERY.PublicationChanged):
            self.query("list_sessions", expected_listing_id=sessions["listing_id"], offset=1)

    def test_inspector_run_identity_survives_paging_and_dashboard_lookup(self):
        self.analyze("capture")
        self.analyze("peer", role="server")
        # Even a directory named exactly after the run is not evidence of a match.
        legacy = self.root / "Route42"
        legacy.mkdir()
        (legacy / "findings.json").write_text(json.dumps({"summary": {}}))
        matches = []
        page = self.query("list_sessions", limit=1)
        while True:
            for row in page["rows"]:
                if row["run_id"] == "Route42":
                    matches.append(row["session_id"])
                    dashboard = self.query("dashboard", session_id=row["session_id"],
                                           expected_generation_id=row["report_generation_id"])
                    self.assertEqual(dashboard["run_id"], "Route42")
                    self.assertEqual(dashboard["session_id"], row["session_id"])
            if not page["has_more"]:
                break
            page = self.query("list_sessions", limit=1, offset=page["next_offset"],
                              expected_listing_id=page["listing_id"])
        self.assertCountEqual(matches, ["capture", "peer"])

    def test_timeline_cursor_and_origin_survive_only_unchanged_inputs(self):
        events = [{"event_type": "gameplay_operation", "operation": "Door", "process_id": 7,
                   "occurrence_id": "door", "platform_seconds": n, "stage": f"stage{n}"} for n in range(8)]
        self.analyze(telemetry=events)
        generation = self.query("dashboard")["report_generation_id"]
        first = self.query("run_timeline", run_id="Route42", limit=1, origin_generation_id=generation)
        self.assertFalse(first["event_scan_truncated"])
        self.assertEqual(first["events_scanned"], 8)
        second = self.query("run_timeline", run_id="Route42", limit=1, offset=first["next_offset"],
                            origin_generation_id=generation, expected_generation_id=first["report_generation_id"])
        self.assertEqual(second["rows"][0]["local_delta_ms"], 1000)
        self.analyze(telemetry=events)
        with self.assertRaises(QUERY.PublicationChanged):
            self.query("run_timeline", run_id="Route42", origin_generation_id=generation)

    def test_payload_trimming_retains_generation_even_on_a_formerly_last_page(self):
        response = {"ok": True, "data": {"rows": [{"label": "X" * 16000}] * 40, "next_cursor": None,
                                        "offset": 50, "report_generation_id": "pinned", "has_more": False}}
        result = json.loads(QUERY.bounded_response(response))["data"]
        self.assertTrue(result["has_more"])
        self.assertEqual(result["next_cursor"], {"offset": 50 + len(result["rows"]), "report_generation_id": "pinned"})

    def test_shared_occurrence_only_has_local_durations_and_pinned_run_pages(self):
        def step(pid, t, stage):
            return {"event_type": "gameplay_operation", "operation": "InventorySync", "occurrence_id": "sample-guid",
                    "process_id": pid, "platform_seconds": t, "stage": stage}
        self.analyze("client", "client", [step(1, 100, "request"), step(1, 101.5, "client_applied")])
        self.analyze("server", "server", [step(2, 20, "server_accepted")])
        run = self.query("run_timeline", run_id="Route42", occurrence_id="sample-guid")
        self.assertFalse(run["cross_process_durations_available"])
        self.assertEqual(len(run["rows"]), 3)
        deltas = {row["stage"]: row.get("local_delta_ms") for row in run["rows"]}
        self.assertEqual(deltas, {"request": None, "client_applied": 1500.0, "server_accepted": None})
        self.analyze("server", "server", [step(2, 20, "server_accepted")])
        with self.assertRaises(QUERY.PublicationChanged):
            self.query("run_timeline", run_id="Route42", occurrence_id="sample-guid", expected_generation_id=run["report_generation_id"])


if __name__ == "__main__":
    unittest.main()
