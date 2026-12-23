"""Fixture and result gate checks that do not launch Unreal."""
from contextlib import closing
import json
from pathlib import Path
import sqlite3
from tempfile import TemporaryDirectory
import unittest

import TemplateProbe as probe


class TemplateProbeTests(unittest.TestCase):
    def setUp(self):
        scratch = TemporaryDirectory(prefix="ESQL-TemplateTests-")
        self.addCleanup(scratch.cleanup)
        self.folder = Path(scratch.name) / "small"
        self.info = probe.generate(self.folder, "small")

    def test_generated_image_and_world(self):
        self.assertEqual(self.info["rows_per_table"], 1000)
        self.assertGreater(self.info["longest_json_chars"], 3072)
        with closing(sqlite3.connect(self.folder / "world.db")) as db:
            db.execute("ATTACH ? AS catalog", (str(self.folder / "catalog.db"),))
            self.assertEqual(db.execute("SELECT count(*) FROM stock s JOIN catalog.items i "
                                        "ON i.id=s.zone*1000+s.slot").fetchone(), (1000,))
            self.assertEqual(db.execute("SELECT count(*) FROM stock INDEXED BY flagged_stock "
                                        "WHERE flagged=1").fetchone(), (10,))
        with self.assertRaises(FileExistsError):
            probe.generate(self.folder, "small")

    def test_nearest_rank_requires_complete_finite_samples(self):
        self.assertEqual(probe.percentile_series(list(range(100, 0, -1))), {"p50": 50, "p95": 95, "p99": 99})
        for series in ([1] * 99, [1] * 99 + [float("nan")], [True] * 100, [0] * 100):
            with self.assertRaises(RuntimeError):
                probe.percentile_series(series)

    def test_read_phases_follow_the_slowest_wall_sample(self):
        report = {"cold_queued_us": [0] * probe.SAMPLES, "cold_execution_us": list(range(1, 101)),
                  "cold_delivery_us": [1] * probe.SAMPLES}
        wall = [110] * probe.SAMPLES
        wall[3] = 125
        report["cold_queued_us"][3] = 115
        result = probe.read_phases(report, "cold", wall)
        self.assertEqual(result["execution"], {"p50": 50, "p95": 95, "p99": 99, "max": 100})
        self.assertEqual(result["slowest"], {"sample": 4, "wall": 125, "queued": 115,
                                             "execution": 4, "delivery": 1, "other": 5})
        self.assertEqual(report, {})

    def test_editor_rejects_missing_or_impossible_read_phases(self):
        for phase, value in (("queued", -1), ("delivery", float("nan")), ("execution", 0),
                             ("delivery", 4), ("queued", None)):
            report = {f"warm_{key}_us": [1] * probe.SAMPLES for key in ("queued", "execution", "delivery")}
            key = f"warm_{phase}_us"
            if value is None:
                del report[key]
            else:
                report[key][-1] = value
            with self.subTest(phase=phase, value=value), self.assertRaises(RuntimeError):
                probe.read_phases(report, "warm", [4] * probe.SAMPLES)

    @staticmethod
    def stream_report():
        return {
            "guests_measured": 1,
            "baseline_guest_bytes": 14636, "baseline_ack_bytes": 189, "baseline_fragments": 8,
            "changes_200_guest_bytes": 7894, "changes_200_ack_bytes": 105, "changes_200_fragments": 4,
            "transfers": [{"update": i, "interval_seconds": 1.0, "guest_bytes": 7894,
                           "ack_bytes": 105, "fragments": 4} for i in range(1, probe.UPDATES + 1)]
        }

    def test_peak_counts_all_replies_and_excludes_the_initial_join(self):
        result = probe.bandwidth(self.stream_report())
        self.assertEqual(result["baseline_two_way_bytes"], 14825)
        self.assertEqual(result["peak_bytes_per_second"], 7999)
        self.assertEqual(result["two_way_bytes"], 79990)
        self.assertEqual(result["average_bytes_per_second"], 7999)
        self.assertEqual(result["updates"] * result["rows_per_update"], 2000)

    def test_over_budget_batch_cannot_hide_behind_a_slow_tick_or_low_average(self):
        for amount, replies, fragments in ((7895, 105, 4), (10978, 147, 6)):
            report = self.stream_report()
            report["transfers"][-1].update(interval_seconds=10.0, guest_bytes=amount,
                                             ack_bytes=replies, fragments=fragments)
            with self.assertRaisesRegex(RuntimeError, "8000 B/s"):
                probe.bandwidth(report)

    def test_incomplete_or_invalid_transfers_fail(self):
        for changes in ({"fragments": 5}, {"ack_bytes": 84}, {"guest_bytes": True},
                        {"interval_seconds": 0.25}, {"interval_seconds": float("inf")}, {"update": 1}):
            report = self.stream_report()
            report["transfers"][-1].update(changes)
            with self.subTest(changes=changes), self.assertRaises(RuntimeError):
                probe.bandwidth(report)
        report = self.stream_report()
        report["transfers"].pop()
        with self.assertRaisesRegex(RuntimeError, "Missing sustained"):
            probe.bandwidth(report)
        report = self.stream_report()
        report["changes_200_guest_bytes"] -= 1
        with self.assertRaisesRegex(RuntimeError, "Mismatched first"):
            probe.bandwidth(report)

    def test_swapped_amounts_fail_even_when_the_total_matches(self):
        report = dict(self.stream_report(), size="medium", failure="", memory_world=False, null_rhi=False,
                      completed_frame_reads=110, process_peak_bytes=4096, process_before_bytes=2048)
        for key in probe.TIMES:
            report[key + "_us"] = [1.25] * probe.SAMPLES
        for key in probe.READ_WRITE:
            report[key + "_steps"] = [20 if key in ("scan", "batch_16") else 2] * probe.SAMPLES
        (self.folder / "Samples.json").write_text(json.dumps(report), encoding="utf-8")
        with closing(sqlite3.connect(self.folder / "world.db")) as db:
            db.executescript("UPDATE stock SET amount=10 WHERE slot<200;"
                             "UPDATE stock SET amount=amount+100 WHERE slot<16;"
                             "UPDATE stock SET amount=amount+100 WHERE slot=0;")
            probe.verify(self.folder, "medium", True)
            db.executescript("UPDATE stock SET amount=110 WHERE slot=0;"
                             "UPDATE stock SET amount=210 WHERE slot=1;")
            with self.assertRaisesRegex(RuntimeError, "guest rows differ"):
                probe.verify(self.folder, "medium", True)

    def test_incomplete_frames_and_persisting_a_memory_world_are_rejected(self):
        report = {
            "size": "small", "failure": "", "memory_world": True, "null_rhi": False,
            "completed_frame_reads": 109, "process_peak_bytes": 4096, "process_before_bytes": 2048,
            "guests_measured": 0
        }
        for key in probe.TIMES:
            report[key + "_us"] = [1.25] * probe.SAMPLES
        for key in probe.READ_WRITE:
            report[key + "_steps"] = [20 if key in ("scan", "batch_16") else 2] * probe.SAMPLES
        path = self.folder / "Samples.json"
        path.write_text(json.dumps(report), encoding="utf-8")
        with self.assertRaisesRegex(RuntimeError, "frame read"):
            probe.verify(self.folder, "small", True)
        report["completed_frame_reads"] += 1
        report["cold_steps"][0] = 1501
        path.write_text(json.dumps(report), encoding="utf-8")
        with self.assertRaisesRegex(RuntimeError, "instruction budget"):
            probe.verify(self.folder, "small", True)
        report["cold_steps"][0] = 2
        path.write_text(json.dumps(report), encoding="utf-8")
        runtime = probe.verify(self.folder, "small", True)
        self.assertNotIn("read_phases_us", runtime)
        report["editor_build"] = True
        for label in ("cold", "warm"):
            for phase in ("queued", "execution", "delivery"):
                report[f"{label}_{phase}_us"] = [0.25] * probe.SAMPLES
        path.write_text(json.dumps(report), encoding="utf-8")
        editor = probe.verify(self.folder, "small", True)
        self.assertEqual(editor["microseconds"], runtime["microseconds"])
        self.assertEqual(set(editor["read_phases_us"]), {"cold", "warm"})
        with closing(sqlite3.connect(self.folder / "world.db")) as db:
            db.execute("UPDATE stock SET amount=1 WHERE zone=0 AND slot=1")
            db.commit()
        with self.assertRaisesRegex(RuntimeError, "Reopened world"):
            probe.verify(self.folder, "small", True)


if __name__ == "__main__":
    unittest.main()
