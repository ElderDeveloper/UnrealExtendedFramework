from __future__ import annotations

import json
import sqlite3
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


ANALYZER = Path(__file__).resolve().parents[1] / "perf_sentinel_analyze.py"
sys.path.insert(0, str(ANALYZER.parent))
try:
    import perf_sentinel_analyze as MODULE
    import perf_sentinel_query as QUERY
finally:
    sys.path.pop(0)


def coverage_entry(count: int = 1) -> dict[str, object]:
    return {"available": True, "count": count}


def native_evidence(frame_scale: float = 1.0) -> dict[str, object]:
    frames = [
        {"index": 1, "start_seconds": 1.0, "end_seconds": 1.016, "duration_ms": 16.0 * frame_scale},
        {"index": 2, "start_seconds": 2.0, "end_seconds": 2.080, "duration_ms": 80.0 * frame_scale},
        {"index": 3, "start_seconds": 3.0, "end_seconds": 3.020, "duration_ms": 20.0 * frame_scale},
    ]
    return {
        "schema_version": 2,
        "duration_seconds": 60.0,
        "game_frames": frames,
        "render_frames": [],
        "threads": [{"id": 1, "name": "GameThread", "group": "Game"}],
        "timing_events": [
            {
                "frame_index": 2,
                "thread_id": 1,
                "thread": "GameThread",
                "timer_id": 10,
                "timer": "UWorld_Tick",
                "start_seconds": 2.0,
                "end_seconds": 2.070,
                "duration_ms": 70.0,
                "depth": 0,
            },
            {
                "frame_index": 2,
                "thread_id": 1,
                "thread": "GameThread",
                "timer_id": 11,
                "timer": "BP_EnemyManager_C::Tick",
                "start_seconds": 2.010,
                "end_seconds": 2.060,
                "duration_ms": 50.0,
                "depth": 1,
            },
        ],
        "counters": [{"id": 1, "name": "Objects", "group": "Memory", "sample_count": 2, "first": 100, "last": 120, "min": 100, "max": 120, "delta": 20}],
        "bookmarks": [{"time_seconds": 1.5, "text": "BossSpawn", "callstack_id": 0}],
        "tasks": [{"id": "42", "name": "StreamingTask", "queue_delay_ms": 12.0, "execution_ms": 4.0, "prerequisite_count": 1, "nested_count": 0}],
        "file_activity": [{"path": "Content/Paks/Test.pak", "operation_count": 2, "failure_count": 0, "actual_bytes": 4096, "total_ms": 18.0, "max_ms": 15.0}],
        "loading_work": {"main_thread_ms": 18.0, "async_loading_thread_ms": 24.0},
        # Prior native extractors carried these details. Re-analysis must discard them.
        "package_loads": [{"id": 5, "package": "/Game/Boss", "request_id": "99", "serialized_bytes": 4194304, "header_bytes": 4096, "export_count": 12, "export_bytes": 4190208, "main_thread_ms": 18.0, "async_loading_thread_ms": 24.0, "total_ms": 42.0}],
        "export_loads": [{"id": 7, "package": "/Game/Boss", "class": "SkeletalMesh", "event": "Serialize", "serialized_bytes": 2097152, "main_thread_ms": 12.0, "async_loading_thread_ms": 10.0, "total_ms": 22.0}],
        "load_requests": [{"id": "99", "name": "BossArena", "start_seconds": 1.8, "duration_ms": 65.0, "package_count": 3}],
        "logs": [{"time_seconds": 2.0, "category": "LogStreaming", "message": "slow load", "verbosity": 3}],
        "context_switches": [{"thread_id": 1, "thread": "GameThread", "switch_count": 4, "running_ms": 45.0, "scheduled_ratio": 0.75}],
        "stack_frames": [{"timer_id": 100, "address": "0x1234", "module": "PerfSentinelTests", "symbol": "TickBoss", "file": "Boss.cpp", "line": 42}],
        "stack_sample_events": [{"frame_index": 2, "system_thread_id": 1, "thread": "GameThread", "timer_id": 100, "symbol": "TickBoss", "module": "PerfSentinelTests", "start_seconds": 2.02, "end_seconds": 2.021, "duration_ms": 1.0, "depth": 0}],
        "memory_tags": [{"tracker": "Default", "tag": "Textures", "tag_id": "7", "sample_count": 3, "first_bytes": 0, "last_bytes": 67108864, "peak_bytes": 67108864, "growth_bytes": 67108864}],
        "allocation_summary": {"first_bytes": 104857600, "last_bytes": 188743680, "peak_bytes": 188743680, "growth_bytes": 83886080, "has_allocation_events": True},
        "object_snapshots": [
            {"id": 0, "start_seconds": 0.0, "end_seconds": 1.0, "object_count": 10000, "object_array_size": 12000, "reference_count": 20000, "traced_object_count": 10000, "has_total_memory_sizes": True},
            {"id": 1, "start_seconds": 50.0, "end_seconds": 60.0, "object_count": 12000, "object_array_size": 14000, "reference_count": 25000, "traced_object_count": 12000, "has_total_memory_sizes": True},
        ],
        "object_classes": [{"class": "Texture2D", "count": 600, "system_bytes": 104857600, "video_bytes": 209715200, "total_bytes": 314572800}],
        "network_connections": [{"instance": "Server", "server": True, "connection": "Client1", "address": "127.0.0.1", "mode": "outgoing", "packet_count": 10, "total_bytes": 4096, "max_packet_bytes": 900, "dropped_packets": 2}],
        "coverage": {
            "frames": coverage_entry(3),
            "timing": coverage_entry(2),
            "counters": coverage_entry(),
            "bookmarks": coverage_entry(),
            "tasks": coverage_entry(),
            "file_activity": coverage_entry(),
            "load_time": coverage_entry(),
            "logs": coverage_entry(),
            "context_switches": coverage_entry(),
            "stack_samples": coverage_entry(),
            "memory_tags": coverage_entry(),
            "allocations": coverage_entry(),
            "objects": coverage_entry(2),
            "network": coverage_entry(),
            "screenshots": coverage_entry(0),
        },
    }


class PerfSentinelAnalyzerTests(unittest.TestCase):
    def test_legacy_cpu_percentages_use_machine_and_one_core_units(self) -> None:
        rows = [
            {"process_cpu_percent": 506.14, "process_cpu_one_core_percent": 31.63375},
            {"process_cpu_percent": 80.0, "process_cpu_one_core_percent": 10.0},
            {"process_cpu_percent": 23.0, "process_cpu_one_core_percent": 368.0},
            {"process_cpu_percent": 0.0, "process_cpu_one_core_percent": 0.0},
            {"process_cpu_percent": 90.0},
            {"process_cpu_percent": 39.5, "process_cpu_one_core_percent": 17.0},
        ]
        unchanged = [dict(row) for row in rows[2:]]
        self.assertEqual(MODULE.normalize_process_cpu_units(rows), 2)
        self.assertEqual(rows[0], {"process_cpu_percent": 31.63375, "process_cpu_one_core_percent": 506.14})
        self.assertEqual(rows[1], {"process_cpu_percent": 10.0, "process_cpu_one_core_percent": 80.0})
        self.assertEqual(rows[2:], unchanged)
        self.assertEqual(MODULE.normalize_process_cpu_units(rows), 0)

    def run_analyzer(self, root: Path, native: dict[str, object], *extra: str, comparable: bool = False,
                     scenario: str | int | None = "HitchFixture") -> subprocess.CompletedProcess[str]:
        trace = root / "capture.utrace"
        metadata = root / "capture.metadata.json"
        native_path = root / "native_evidence.json"
        out = root / "report"
        trace.write_bytes(b"synthetic trace placeholder")
        fields: dict[str, object] = {
            "project": "PerfSentinelTests",
            "channels": ["frame", "cpu", "gpu", "counters", "bookmark", "task", "file", "loadtime", "log", "contextswitch", "stacksampling", "memory", "metadata", "assetmetadata", "net"],
            "required_launch_arguments": ["-trace=default,memory,net"],
            "budgets": {"frame_budget_ms": 33.33, "hitch_threshold_ms": 50.0, "severe_frame_budget_ms": 66.66},
        }
        if scenario is not None:
            fields["scenario"] = scenario
        if comparable:
            # Everything comparison_readiness requires, so a baseline comparison can actually happen.
            context = root / "runtime_context.json"
            context.write_text(json.dumps({"map_name": "FixtureMap", "cpu_brand": "FixtureCPU", "gpu_brand": "FixtureGPU", "rhi": "D3D12",
                                           "platform": "Windows", "viewport_width": 1920, "viewport_height": 1080}), encoding="utf-8")
            fields.update({"runtime_context_file": str(context), "capture_profile": 1, "process_role": "standalone",
                           "build_configuration": "Development", "build_target": "Game", "engine_build_version": "fixture-1"})
        metadata.write_text(json.dumps(fields), encoding="utf-8")
        native_path.write_text(json.dumps(native), encoding="utf-8")
        command = [
            sys.executable,
            str(ANALYZER),
            "--trace",
            str(trace),
            "--metadata",
            str(metadata),
            "--native-evidence",
            str(native_path),
            "--out",
            str(out),
            "--frame-budget-ms",
            "33.33",
            "--hitch-threshold-ms",
            "50",
            *extra,
        ]
        return subprocess.run(command, text=True, capture_output=True, check=False)

    def test_native_evidence_report_database_and_baseline(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            baseline = root / "baselines"
            result = self.run_analyzer(root, native_evidence(), "--baseline-dir", str(baseline), "--baseline-key", "Hitch Fixture", "--update-baseline")
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

            report = json.loads((root / "report" / "findings.json").read_text(encoding="utf-8"))
            self.assertEqual(report["schema_version"], 5)
            self.assertEqual(report["contract_version"], "5.0.0")
            self.assertEqual(report["summary"]["status"], "native")
            self.assertEqual(report["summary"]["worst_frame_ms"], 80.0)
            self.assertTrue(report["coverage"]["complete_for_requested_profile"])
            categories = {finding["category"] for finding in report["findings"]}
            self.assertTrue({"frame_scope_attribution", "task_queue_delay", "stack_sampling", "file_io", "load_request_latency", "memory_tag_growth", "object_snapshot_growth", "network_packet_loss"}.issubset(categories))
            self.assertEqual(report["frame_attribution"][0]["dominant_thread"], "GameThread")
            self.assertAlmostEqual(report["frame_attribution"][0]["top_contributors"][0]["self_ms"], 50.0)
            self.assertTrue((baseline / "Hitch_Fixture.json").exists())
            self.assertIn("PerfSentinel analyzer started", (root / "report" / "analysis.log").read_text(encoding="utf-8"))

            database = sqlite3.connect(root / "report" / "evidence.sqlite")
            try:
                self.assertEqual(database.execute("SELECT COUNT(*) FROM game_frames").fetchone()[0], 3)
                self.assertGreaterEqual(database.execute("SELECT COUNT(*) FROM findings").fetchone()[0], 5)
                self.assertEqual(database.execute("SELECT dropped_packets FROM network_connections").fetchone()[0], 2)
                self.assertEqual(database.execute("SELECT duration_ms FROM load_requests").fetchone()[0], 65.0)
                self.assertEqual(database.execute("SELECT actual_bytes FROM file_activity").fetchone()[0], 4096)
                dump = "\n".join(database.iterdump())
                for retired in ("package_loads", "export_loads", "BossArena", "/Game/Boss", "Test.pak", "asset_path"):
                    self.assertNotIn(retired, dump)
                self.assertNotIn("asset_loading", categories)
                self.assertEqual(database.execute("SELECT class_name FROM object_classes").fetchone()[0], "Texture2D")
            finally:
                database.close()

    def test_ci_returns_nonzero_for_regression_and_budget_failures(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            baseline = root / "baselines"
            seed = self.run_analyzer(root, native_evidence(0.5), "--baseline-dir", str(baseline), "--baseline-key", "ci", "--update-baseline", comparable=True)
            self.assertEqual(seed.returncode, 0, seed.stdout + seed.stderr)

            result = self.run_analyzer(
                root,
                native_evidence(2.0),
                "--baseline-dir",
                str(baseline),
                "--baseline-key",
                "ci",
                "--ci",
                "--max-p99-regression-percent",
                "5",
                "--max-hitches-per-minute",
                "0.5",
                "--max-memory-growth-mb",
                "10",
                comparable=True,
            )
            self.assertEqual(result.returncode, 10, result.stdout + result.stderr)
            report = json.loads((root / "report" / "findings.json").read_text(encoding="utf-8"))
            self.assertEqual(report["regression"]["status"], "compared")
            self.assertFalse(report["ci"]["passed"])
            failed = {gate["name"] for gate in report["ci"]["gates"] if not gate["passed"]}
            self.assertIn("p99_regression_percent", failed)
            self.assertIn("hitches_per_minute", failed)
            self.assertIn("memory_growth_mb", failed)
            self.assertEqual(report["regression"]["deltas"]["p99"]["percent"], 300.0)
            overview = QUERY.overview_or_coverage(root / "report", False)["overview"]
            self.assertEqual(overview["ci"], report["ci"])
            self.assertEqual(overview["budgets"], report["budgets"])
            self.assertEqual(overview["regression"]["baseline_key"], "ci")
            self.assertEqual(overview["regression"]["deltas"], report["regression"]["deltas"])
            self.assertEqual(overview["regression"]["network_deltas"], report["regression"]["network_deltas"])
            self.assertNotIn("baseline_path", overview["regression"])

    def test_passing_ci_candidate_cannot_overwrite_its_reference(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            args = ("--baseline-dir", str(root / "baselines"), "--baseline-key", "fixed", "--update-baseline")
            seed = self.run_analyzer(root, native_evidence(.5), *args, comparable=True)
            self.assertEqual(seed.returncode, 0, seed.stdout + seed.stderr)
            reference = root / "baselines" / "fixed.json"
            before = reference.read_bytes()
            candidate = self.run_analyzer(root, native_evidence(.4), *args, "--ci", comparable=True)
            self.assertEqual(candidate.returncode, 0, candidate.stdout + candidate.stderr)
            self.assertEqual(reference.read_bytes(), before)
            overview = QUERY.overview_or_coverage(root / "report", False)["overview"]
            self.assertFalse(overview["regression"]["baseline_updated"])
            self.assertTrue(overview["ci"]["passed"])

    def test_zero_baseline_preserves_absolute_delta_and_fails_only_relative_gate(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            args = ("--baseline-dir", str(root / "baselines"), "--baseline-key", "Zero reference")
            seed = self.run_analyzer(root, native_evidence(0.0), *args, "--update-baseline", comparable=True)
            self.assertEqual(seed.returncode, 0, seed.stdout + seed.stderr)
            (root / "report").rename(root / "reference")
            result = self.run_analyzer(root, native_evidence(), *args, "--ci", "--max-hitches-per-minute", "1000", comparable=True)
            self.assertEqual(result.returncode, 10, result.stdout + result.stderr)
            report = json.loads((root / "report" / "findings.json").read_text(encoding="utf-8"))
            self.assertEqual(report["regression"]["deltas"]["p99"],
                             {"baseline": 0.0, "current": 78.8, "absolute_ms": 78.8, "percent": None})
            failed = [gate for gate in report["ci"]["gates"] if not gate["passed"]]
            self.assertEqual([gate["name"] for gate in failed], ["p99_regression_percent"])
            self.assertEqual(failed[0]["status"], "unavailable")
            self.assertIsNone(failed[0]["value"])
            overview = QUERY.overview_or_coverage(root / "report", False)["overview"]
            self.assertEqual(overview["regression"]["baseline_key"], "Zero_reference")
            self.assertEqual(overview["regression"]["deltas"], report["regression"]["deltas"])
            self.assertEqual(overview["ci"], report["ci"])
            markdown = (root / "report" / "findings.md").read_text(encoding="utf-8")
            self.assertIn("p99: 78.800 ms (relative delta unavailable), baseline 0.000 ms, change +78.800 ms", markdown)
            self.assertIn("FAIL p99_regression_percent: unavailable", markdown)
            self.assertIn("fps unavailable", (root / "reference" / "llm_brief.md").read_text(encoding="utf-8"))
            indexed = QUERY.compare(root, root / "report", {"baseline_session_id": "reference", "domain": "frame", "metric_id": "frame.duration.p99"})
            self.assertEqual(indexed["rows"][0]["delta"], 78.8)
            self.assertIsNone(indexed["rows"][0]["delta_percent"])

    def test_incompatible_baseline_overview_explains_failure_without_paths_or_context_copies(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            args = ("--baseline-dir", str(root / "baselines"), "--baseline-key", "hardware")
            seed = self.run_analyzer(root, native_evidence(), *args, "--update-baseline", comparable=True)
            self.assertEqual(seed.returncode, 0, seed.stdout + seed.stderr)
            path = root / "baselines" / "hardware.json"
            baseline = json.loads(path.read_text(encoding="utf-8"))
            baseline["metrics"]["capture_context"]["cpu_brand"] = "OtherCPU"
            path.write_text(json.dumps(baseline), encoding="utf-8")
            result = self.run_analyzer(root, native_evidence(), *args, "--ci", comparable=True)
            self.assertEqual(result.returncode, 10, result.stdout + result.stderr)
            report = json.loads((root / "report" / "findings.json").read_text(encoding="utf-8"))
            overview = QUERY.overview_or_coverage(root / "report", False)["overview"]
            self.assertEqual(overview["ci"], report["ci"])
            self.assertEqual(overview["regression"], {"status": "incompatible_context", "baseline_key": "hardware",
                                                      "reason": report["regression"]["reason"], "deltas": {}})

    def test_incompatible_update_preserves_baseline_when_scenario_names_collide(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            args = ("--baseline-dir", str(root / "baselines"), "--update-baseline", "--baseline-key")
            path = root / "baselines" / "Harbor_Entry.json"
            for name, scale, updated in (("Harbor Entry", 0.5, True), ("Harbor_Entry", 1.0, False), ("Harbor Entry", 1.0, True)):
                before = path.read_bytes() if path.exists() else None
                result = self.run_analyzer(root, native_evidence(scale), *args, name, comparable=True, scenario=name)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                report = json.loads((root / "report" / "findings.json").read_text(encoding="utf-8"))
                self.assertEqual(report["regression"]["baseline_updated"], updated)
                overview = QUERY.overview_or_coverage(root / "report", False)["overview"]
                self.assertEqual(overview["regression"]["baseline_updated"], updated)
                self.assertEqual(path.read_bytes() != before, updated)
                self.assertEqual(json.loads(path.read_text(encoding="utf-8"))["scenario"], "Harbor Entry")
                if not updated:
                    self.assertEqual(report["regression"]["status"], "incompatible_context")
                    self.assertIn("Baseline update: skipped", (root / "report" / "findings.md").read_text(encoding="utf-8"))

    def test_unknown_scenario_does_not_identify_an_indexed_session_or_seed_a_baseline(self) -> None:
        for scenario in (None, 123, "  "):
            with self.subTest(scenario=scenario), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                args = ("--baseline-dir", str(root / "baselines"), "--update-baseline")
                for run in range(2):
                    result = self.run_analyzer(root, native_evidence(), *args, comparable=True, scenario=scenario)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    overview = QUERY.overview_or_coverage(root / "report", False)["overview"]
                    self.assertIn("scenario", overview["comparison_readiness"]["unknown_required_fields"])
                    self.assertFalse(overview["regression"]["baseline_updated"])
                    if run == 0:
                        (root / "report").rename(root / "reference")
                self.assertFalse((root / "baselines" / "default.json").exists())
                indexed = QUERY.compare(root, root / "report", {"baseline_session_id": "reference", "domain": "frame"})
                self.assertEqual(indexed["status"], "not_comparable", indexed)
                if scenario is None:
                    result = self.run_analyzer(root, native_evidence(), *args, "--baseline-key", "Explicit", comparable=True, scenario=None)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    self.assertTrue((root / "baselines" / "Explicit.json").exists())

    def test_standalone_frame_comparisons_agree_without_network_observations(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            args = ("--baseline-dir", str(root / "baselines"), "--baseline-key", "offline")
            for scale, flags in ((0.5, ("--update-baseline",)), (1.0, ())):
                native = native_evidence(scale)
                native.pop("network_connections")
                native["coverage"]["network"] = coverage_entry(0)
                result = self.run_analyzer(root, native, *args, *flags, comparable=True)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                if flags:
                    (root / "report").rename(root / "reference")
            report = json.loads((root / "report" / "findings.json").read_text(encoding="utf-8"))
            self.assertEqual(report["regression"]["status"], "compared")
            indexed = QUERY.compare(root, root / "report", {"baseline_session_id": "reference", "domain": "frame", "metric_id": "frame.duration.p99"})
            self.assertEqual(indexed["status"], "compared", indexed)
            self.assertEqual(indexed["rows"][0]["status"], "comparable")
            self.assertAlmostEqual(indexed["rows"][0]["delta_percent"], report["regression"]["deltas"]["p99"]["percent"])
            self.assertNotIn("observed_connection_workload", report["comparison_readiness"]["required_fields"])
            overview = QUERY.overview_or_coverage(root / "report", False)["overview"]
            self.assertEqual(overview["ci"], report["ci"])
            self.assertFalse(overview["ci"]["enabled"])
            self.assertTrue(overview["ci"]["passed"])
            self.assertFalse(overview["ci"]["advisory_all_passed"])

    def test_role_and_domain_requirements_preserve_measured_zero_and_unknowns(self) -> None:
        build = {"platform": "Windows", "build_configuration": "Development", "build_target": "Game", "engine_build_version": "fixture-1"}
        capture = {**build, "map_name": "Map", "cpu_brand": "FixtureCPU", "capture_profile": 0, "scenario": "Entry", "process_role": "Editor"}
        fingerprint = {**build, "capture_context": capture, "collector_status": {}}
        self.assertTrue(MODULE.comparison_readiness(capture)["ready"])
        self.assertEqual(QUERY.unknown_comparison_fields(fingerprint, "cpu"), [])
        self.assertIn("capture_context.gpu_brand", QUERY.unknown_comparison_fields(fingerprint, "gpu"))
        capture["process_role"] = "client"
        self.assertFalse(MODULE.comparison_readiness(capture)["ready"])
        self.assertEqual(QUERY.unknown_comparison_fields(fingerprint, "frame"), ["capture_context.connection_workload"])
        capture["peak_connection_workload"] = 0
        self.assertTrue(MODULE.comparison_readiness(capture)["ready"])
        self.assertEqual(QUERY.unknown_comparison_fields(fingerprint, "frame"), ["capture_context.connection_workload"])
        fingerprint["collector_status"]["runtime.network"] = "measured"
        self.assertEqual(QUERY.unknown_comparison_fields(fingerprint, "frame"), [])
        capture["cpu_brand"] = "unavailable"
        self.assertFalse(MODULE.comparison_readiness(capture)["ready"])
        self.assertEqual(QUERY.unknown_comparison_fields(fingerprint, "frame"), ["capture_context.cpu_brand"])

    def test_ue56_unsupported_providers_survive_analysis_catalog_and_query(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            native = native_evidence()
            for key in ("object_snapshots", "object_classes", "stack_frames", "stack_sample_events"):
                native.pop(key)
            for key in ("objects", "stack_samples"):
                native["coverage"][key] = {"available": False, "status": "not_applicable"}
            result = self.run_analyzer(root, native)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            report = json.loads((root / "report" / "findings.json").read_text(encoding="utf-8"))
            coverage = report["coverage"]
            self.assertTrue(coverage["complete_for_requested_profile"])
            self.assertFalse(coverage["missing_requested_providers"])
            indexed = QUERY.overview_or_coverage(root / "report", True)
            markdown = (root / "report" / "findings.md").read_text(encoding="utf-8")
            for key in ("objects", "stack_samples"):
                self.assertEqual(coverage["providers"][key]["status"], "not_applicable")
                self.assertIn(f"| native.{key} | unsupported | unavailable |", markdown)
                for catalog in (report["collector_catalog"], indexed["collectors"]):
                    collector = next(item for item in catalog if item["collector_id"] == "native." + key)
                    self.assertEqual(collector["status"], "unsupported")
                    self.assertIsNone(collector["observed_count"])
            metadata = {"channels": ["stacksampling", "contextswitch"],
                        "unavailable_channel_reasons": {"stacksampling": "process_not_elevated", "contextswitch": "process_not_elevated"}}
            native["coverage"]["context_switches"] = coverage_entry(0)
            providers = MODULE.build_coverage_manifest(metadata, native)["providers"]
            self.assertEqual(providers["stack_samples"]["status"], "not_applicable")
            self.assertEqual(providers["context_switches"]["status"], "unavailable_not_elevated")

    def test_network_costs_preserve_direction_unknown_status_and_runtime_latency(self) -> None:
        native = native_evidence()
        native["network_connections"] = [{"identity": "server/client/outgoing", "mode": "outgoing", "packet_count": 10,
                                           "total_bytes": 4096, "delivered_packets": 6, "dropped_packets": 2, "unknown_packets": 2,
                                           "capture_duration_seconds": 60.0}]
        native["network_time_bins"] = [{"identity": "server/client/outgoing", "mode": "outgoing", "bytes_per_second": 10240}]
        native["network_content_costs"] = [{"name": "SomeSerializedScope", "mode": "outgoing", "event_count": 4,
                                             "inclusive_bits": 800, "exclusive_bits": 200}]
        samples = [{"capture_elapsed_seconds": 1.0, "worlds": [{"world_id": "W", "net_mode": "Client", "map_name": "Lobby",
                    "drivers": [{"driver_id": "D", "connections": [{"connection_id": 1, "state": "open", "counter_status": "valid",
                    "sample_interval_seconds": 1.0, "out_packets_notified_delta": 100, "out_packets_lost_delta": 3,
                    "out_bytes_per_second": 20480, "avg_rtt_ms": 450, "out_loss_percent": 3.0, "reliable_outstanding_bunches": 12}]}]}]}]
        network = MODULE.build_network_report(native, samples, {"network_budgets": {"max_rtt_ms": 300}})
        self.assertEqual(network["metrics"]["peak_outgoing_kib_per_second"], 20.0)
        self.assertEqual(network["metrics"]["peak_rtt_ms"], 450)
        self.assertEqual(network["connections"][0]["trace_reported_drop_percent"], 25.0)
        self.assertEqual(network["unknown_packets"], 2)
        self.assertEqual(network["top_content_costs"][0]["exclusive_bits"], 200)
        self.assertIn("without confirming an ACK", " ".join(network["limitations"]))
        builder = MODULE.FindingBuilder()
        MODULE.add_network_findings(builder, network)
        self.assertTrue(any(row["category"] == "network_budget" for row in builder.findings))
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            runtime_rows = MODULE.flatten_runtime_network(samples)
            paths = MODULE.write_network_csv(root, native, runtime_rows)
            self.assertTrue(Path(paths["runtime_network_samples"]).exists())
            MODULE.write_evidence_database(root / "evidence.sqlite", {**native, "runtime_network_samples": runtime_rows}, {"network": network})
            database = sqlite3.connect(root / "evidence.sqlite")
            try:
                self.assertEqual(database.execute("SELECT json_extract(row_json,'$.avg_rtt_ms') FROM runtime_network_samples").fetchone()[0], 450)
                self.assertEqual(database.execute("SELECT json_extract(row_json,'$.exclusive_bits') FROM network_content_costs").fetchone()[0], 200)
            finally:
                database.close()

    def test_missing_metrics_and_empty_requested_providers_are_unavailable(self) -> None:
        coverage = MODULE.build_coverage_manifest({"channels": ["frame", "net"]}, {"coverage": {"frames": coverage_entry(0), "network": coverage_entry(0)}})
        self.assertFalse(coverage["complete_for_requested_profile"])
        self.assertEqual(coverage["providers"]["network"]["status"], "empty")
        metrics = MODULE.build_performance_metrics({}, [], 50)
        self.assertFalse(metrics["frame_metrics_available"])
        self.assertIsNone(metrics["memory_growth_mb"])
        args = MODULE.argparse.Namespace(ci=True, max_p99_regression_percent=15, max_hitches_per_minute=3, max_memory_growth_mb=200)
        ci = MODULE.evaluate_ci_gates(args, metrics, {"status": "compared"}, {"budgets": {"max_rtt_ms": 400}, "metrics": {"peak_rtt_ms": None}})
        self.assertFalse(ci["passed"])
        self.assertTrue(any(gate["name"] == "peak_rtt_ms" and gate["status"] == "unavailable" and not gate["passed"] for gate in ci["gates"]))

    def test_timing_attribution_clips_scope_to_frame(self) -> None:
        native = native_evidence()
        native["timing_events"] = [{"frame_index": 2, "thread": "Worker", "timer": "LongBackgroundScope", "start_seconds": 2.01,
                                    "end_seconds": 10, "depth": 0, "duration_ms": 7990},
                                   {"frame_index": 2, "thread": "Scheduler", "timer": "OpenSinceStartup", "start_seconds": 0,
                                    "end_seconds": 10, "depth": 0, "duration_ms": 10000}]
        attribution = MODULE.build_frame_attribution(native, 50)
        self.assertAlmostEqual(attribution[0]["top_contributors"][0]["inclusive_ms"], 70.0)
        self.assertEqual(attribution[0]["dominant_thread"], "Worker")
        self.assertNotIn("OpenSinceStartup", [row["timer"] for row in attribution[0]["top_contributors"]])
        self.assertIn("does not prove", attribution[0]["attribution_limit"])

    def test_spikes_do_not_bias_regular_frame_percentiles(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            fallback = root / "fallback.ndjson"
            spikes = root / "spikes.ndjson"
            fallback.write_text(json.dumps({"frame_time_ms": 10.0}) + "\n", encoding="utf-8")
            spikes.write_text(json.dumps({"frame_time_ms": 500.0}) + "\n", encoding="utf-8")
            result = self.run_analyzer(root, {}, "--fallback-stats", str(fallback), "--spikes", str(spikes))
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            report = json.loads((root / "report" / "findings.json").read_text(encoding="utf-8"))
            self.assertEqual(report["metrics"]["sample_count"], 1)
            self.assertEqual(report["metrics"]["frame_ms"]["p99"], 10.0)
            self.assertEqual(report["summary"]["worst_frame_ms"], 500.0)

    def test_baseline_rejects_different_capture_context(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            args = MODULE.argparse.Namespace(baseline_dir=Path(temporary), baseline_key="run")
            (Path(temporary) / "run.json").write_text(json.dumps({"metrics": {"capture_context": {"roles": ["server"]}}}), encoding="utf-8")
            comparison, _ = MODULE.compare_baseline(args, {"capture_context": {"roles": ["client"]}}, MODULE.AnalyzerLog())
            self.assertEqual(comparison["status"], "incompatible_context")


if __name__ == "__main__":
    unittest.main()
