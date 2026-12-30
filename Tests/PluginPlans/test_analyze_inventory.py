"""Synthetic evidence for inventory capture checks. No engine or actual trace required."""
import json
from pathlib import Path
import sqlite3
import tempfile
import unittest

import analyze_inventory


class InventoryEvidence(unittest.TestCase):
    def setUp(self):
        self.travel = dict(phase="map_load", transition="I1_A1_T2", status="complete", start_seconds=1,
                           end_seconds=2, duration_ms=1000, inventory_overlap_ms=990, frame_count=2,
                           framework_timeout_reported=True)
        self.ready = dict(self.travel, phase="post_load", start_seconds=2, end_seconds=3)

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
        request = dict(playtest="run", step=1, attempt=1, stage="Requested", group="PlanInventory", transitionId="2")
        phases = [self.travel, self.ready]
        analyze_inventory.check_asset_links([request, dict(request, stage="Completed")], "run", phases)
        for change in (dict(playtest="other"), dict(step=2), dict(attempt=2), dict(transitionId="3")):
            with self.subTest(change=change), self.assertRaises(ValueError):
                analyze_inventory.check_asset_links([dict(request, **change)], "run", phases)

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

    def test_asset_telemetry_needs_all_three_counters_in_the_same_session(self):
        db = sqlite3.connect(":memory:")
        self.addCleanup(db.close)
        db.execute("CREATE TABLE metric_records(session_id, domain, metric_id, value)")
        db.executemany("INSERT INTO metric_records VALUES (?, 'FoundationAssets', ?, 1)",
                       [("s", "RequestCount"), ("s", "ReadyCount"), ("old", "LeaseReleaseCount")])
        with self.assertRaises(ValueError):
            analyze_inventory.check_asset_counters(db, "s", 1)
        db.execute("INSERT INTO metric_records VALUES ('s', 'FoundationAssets', 'LeaseReleaseCount', 1)")
        analyze_inventory.check_asset_counters(db, "s", 1)
        with self.assertRaises(ValueError):
            analyze_inventory.check_asset_counters(db, "s", 2)


if __name__ == "__main__":
    unittest.main()
