"""Release gate unit tests. Synthetic records cannot qualify a build."""
from copy import deepcopy
from pathlib import Path
import tempfile
import threading
import time
import unittest
from unittest.mock import Mock, patch

from Release import compare, discover_assets
from esql_source import compile_tree, read_tree
from FaultProbe import expected
from LoadProbe import aggregate, comparable, parse_args as parse_load_args, with_readers
from StressProbe import PHASES, SERIES, summarize, verify, verify_frames, verify_polling


class ReleaseTests(unittest.TestCase):
    def test_comparison(self):
        a = dict(format=1, platform="Win64", engine=[5,6,1], machine="1"*64, source="a"*64, logical="b"*64,
                 assets=["asset"], native=["test"], shipping=dict(Probe=True, Buy=True, Resume=True))
        b = dict(a, machine="2"*64)
        self.assertEqual(compare(a, b), a["logical"])
        for key, value in (("machine", a["machine"]), ("source", "c"*64), ("logical", "d"*64), ("native", []),
                           ("platform", "Linux"), ("assets", ["changed"]), ("shipping", {}), ("engine", [5,6,0])):
            other = deepcopy(b)
            other[key] = value
            with self.subTest(key=key), self.assertRaises(RuntimeError):
                compare(a, other)

    def test_cook_requires_resolved_assets(self):
        import sqlite3
        with tempfile.TemporaryDirectory(prefix="ESQLRelease-") as scratch:
            root = Path(scratch)
            host = root / "Host"
            for path in ("Config", "Content/Probe", "Content/Starter"):
                (host / path).mkdir(parents=True)
            config = host / "Config/DefaultGame.ini"
            config.write_text("[/Script/UnrealEd.ProjectPackagingSettings]\n", encoding="utf-8")
            sqlite3.connect(host / "Content/Probe/Catalog.db").close()
            with self.assertRaisesRegex(RuntimeError, "Unmarked"):
                discover_assets(root)
            (host / ".esql-acceptance-host").touch()
            with self.assertRaisesRegex(RuntimeError, "Missing"):
                discover_assets(root)
            for asset in ("BP_Receipt", "BP_Starter"):
                (host / f"Content/Starter/{asset}.uasset").touch()
            self.assertEqual(discover_assets(root), ["/Game/Starter/BP_Receipt.BP_Receipt_C"])
            discover_assets(root)
            # The cook would check the sample's Blueprint against the profiles of the host.
            self.assertEqual([path.name for path in (host / "Content/Starter").iterdir()], ["BP_Receipt.uasset"])
            self.assertNotIn("DirectoriesToAlwaysCook", config.read_text())
            settings = (host / "Config/DefaultEditor.ini").read_text()
            self.assertEqual(settings.count("+SourceDirectories=Database/ReleaseAssets"), 1)
            candidate, _, _ = compile_tree(read_tree(host / "Database/ReleaseAssets"))
            rows = candidate["tables"]["release_asset"]["rows"]
            self.assertEqual([row[1]["value"] for row in rows], ["/Game/Starter/BP_Receipt.BP_Receipt_C"])

    def test_fault_oracle(self):
        self.assertEqual(expected(1671960877, 0), "0|p1|0")
        self.assertEqual(expected(1671960877, 4), "4|p1|200")

    def test_load_modes(self):
        paths = ["editor", "before", "after", "root"]
        defaults = parse_load_args(paths)
        self.assertEqual(defaults.workers, 4)
        self.assertEqual(defaults.selected, ("control", "full", "frames"))
        for mode in defaults.selected:
            args = parse_load_args([*paths, "--workers", "0", f"--{mode}-only"])
            self.assertEqual(args.workers, 0)
            self.assertEqual(args.selected, (mode,))
            self.assertFalse(args.polling)
        with patch("sys.stderr"):
            for flags in (["--workers", "-1"], ["--polling", "--frames-only"], ["--control-only", "--full-only"]):
                with self.subTest(flags=flags), self.assertRaises(SystemExit):
                    parse_load_args(paths + flags)

    def test_load_compares_builds_with_other_sql_work(self):
        timings = {name: [1.0, 2.0] for name in SERIES}
        before = dict(max_watch_steps=91149, guest_bytes=2223, microseconds=timings, poll_waits=None)
        after = dict(before, max_watch_steps=63501)
        self.assertEqual(aggregate("control", comparable([before, after]))["guest_bytes"], 2223)
        for changed in (dict(after, guest_bytes=2224), dict(after, watched_rows=1)):
            with self.subTest(changed=changed), self.assertRaisesRegex(RuntimeError, "Non-repeatable"):
                aggregate("control", comparable([before, changed]))

    def test_load_without_readers(self):
        with patch("LoadProbe.ThreadPoolExecutor") as pool, patch("LoadProbe.sqlite3.connect") as connect:
            invoke = Mock()
            self.assertEqual(with_readers(0, invoke), [])
            invoke.assert_called_once_with()
            invoke.side_effect = RuntimeError("probe failed")
            with self.assertRaisesRegex(RuntimeError, "probe failed"):
                with_readers(0, invoke)
            pool.assert_not_called()
            connect.assert_not_called()

    def test_load_readers_stop_on_failure(self):
        def fail_probe():
            raise RuntimeError("probe failed")

        scans = with_readers(2, lambda: time.sleep(0.1))
        self.assertEqual(len(scans), 2)
        self.assertGreater(min(scans), 0)
        with self.assertRaisesRegex(RuntimeError, "probe failed"):
            with_readers(2, fail_probe)
        self.assertFalse(any(t.name.startswith("ESQLRead") for t in threading.enumerate()))

    def test_rendered_phases_require_all_ticks_and_publication(self):
        full = dict(ticks=3, polls=1, fragments=34, ack_bytes=735, guest_bytes=69000,
                    max_outstanding_packets=32, max_outstanding_bytes=65536,
                    game_thread_us=[30, 50, 10], frame_gap_us=[300, 500, 400], worker_us=250,
                    wall_us=810, max_game_thread_us=50, max_frame_gap_us=500, total_game_thread_us=90)
        sparse = dict(full, ticks=2, fragments=1, ack_bytes=42, guest_bytes=49,
                      game_thread_us=[50, 10], frame_gap_us=[500, 400], total_game_thread_us=60,
                      max_outstanding_packets=1, max_outstanding_bytes=49)
        sample = dict(passed=True, stage="complete", requested_width=1280, requested_height=720,
                      projection_rows=8192, replica_rows_checked=24576, applied_transactions=3,
                      host=dict(ticks=2, rows_checked=8192, hidden_rows=4096, game_thread_us=[50, 10],
                                total_game_thread_us=60, max_game_thread_us=50, worker_us=200, wall_us=300),
                      initial=full, sparse=sparse, replacement=full.copy())
        verify_frames(sample)
        slower = deepcopy(sample)
        slower["replacement"].update(ticks=4, polls=2, game_thread_us=[30, 50, 10, 0],
                                     frame_gap_us=[300, 500, 400, 200], wall_us=1010)
        verify_frames(slower)
        summary = aggregate("frames", [slower, sample])
        self.assertEqual(summary["frames"]["replacement_ticks"]["values"], [4, 3])
        self.assertEqual(summary["microseconds"]["replacement_delivery"]["values"], [300, 300])
        self.assertEqual(summary["microseconds"]["replacement_through_publication"]["values"], [710, 510])
        self.assertEqual(summary["microseconds"]["sparse_delivery"]["values"], [0, 0])
        verify_late = deepcopy(sample)
        verify_late["replacement"].update(frame_gap_us=[300, 500, 5000], max_frame_gap_us=5000)
        verify_frames(verify_late)
        times = aggregate("frames", [verify_late])["microseconds"]
        self.assertEqual(times["replacement_max_gap_to_publication"]["max"], 500)
        self.assertEqual(times["replacement_max_frame_gap"]["max"], 5000)
        self.assertEqual(summary["microseconds"]["replacement_wall"],
                         dict(samples=2, values=[1010, 810], p50=810, p95=1010, p100=1010, max=1010))
        slower["replacement"]["guest_bytes"] += 1
        verify_frames(slower)
        with self.assertRaisesRegex(RuntimeError, "rendered counters"):
            aggregate("frames", [slower, sample])
        for key, value in (("rows_checked", 8191), ("hidden_rows", 4095), ("game_thread_us", [5]),
                           ("total_game_thread_us", 58), ("max_game_thread_us", 60), ("worker_us", 0), ("wall_us", 100)):
            bad = deepcopy(sample)
            bad["host"][key] = value
            with self.subTest(key=key), self.assertRaises(RuntimeError):
                verify_frames(bad)
        for key, value in (("applied_transactions", 2), ("replica_rows_checked", 24575), ("sparse", full),
                           ("replacement", sparse)):
            with self.subTest(key=key), self.assertRaises(RuntimeError):
                verify_frames(dict(sample, **{key: value}))
        for phase in PHASES:
            for key, value in (("polls", 0), ("ticks", 1), ("worker_us", 0), ("max_game_thread_us", 10),
                               ("ack_bytes", 714), ("wall_us", 200)):
                bad = deepcopy(sample)
                bad[phase][key] = value
                with self.subTest(phase=phase, key=key), self.assertRaises(RuntimeError):
                    verify_frames(bad)

    def test_polling_timers_record_actual_waits(self):
        times = {name: [1] * count for name, count in SERIES.items()}
        waits = {}
        for phase in ("host", *PHASES):
            times[f"{phase}_wall"] = [2300]
            waits[phase] = dict(count=1, microseconds=[1200])
        sample = dict(poll_interval_ms=1, poll_method="timer", poll_waits=waits, microseconds=times)
        legacy = dict(sample, poll_method="sleep")
        verify_polling(sample)
        verify_polling(legacy)
        other = deepcopy(sample)
        other["poll_waits"]["initial"] = dict(count=0, microseconds=[])
        other["poll_waits"]["host"] = dict(count=2, microseconds=[1100, 1100])
        verify_polling(other)
        summary = summarize([sample, other])
        self.assertNotIn("poll_waits", summary)
        self.assertEqual(summary["poll_method"], "timer")
        combined = aggregate("timer", [sample, other])["poll_waits"]
        self.assertEqual(combined["host"]["counts"], [1, 2])
        self.assertEqual(combined["host"]["microseconds"]["p50"], 1100)
        self.assertEqual(combined["initial"]["microseconds"]["samples"], 1)
        self.assertIsNone(aggregate("timer", [other])["poll_waits"]["initial"]["microseconds"])
        with self.assertRaises(RuntimeError):
            summarize([sample, legacy])
        for change in (dict(poll_interval_ms=0), dict(poll_interval_ms=2), dict(poll_method="unknown"),
                       dict(poll_waits={}), dict(poll_waits=dict(waits, host=dict(count=0, microseconds=[])))):
            with self.assertRaises(RuntimeError):
                verify_polling(dict(sample, **change))
        for count, values in ((2, [1000]), (1, [float("nan")]), (1, [-1]), (1, [2300])):
            bad = dict(waits, sparse=dict(count=count, microseconds=values))
            with self.assertRaises(RuntimeError):
                verify_polling(dict(sample, poll_waits=bad))

    def test_stress_requires_complete_and_repeatable_work(self):
        control = dict(passed=True, stage="complete", projection_rows=256, watched_rows=256,
                       host_rows_checked=256, host_hidden_rows=128,
                       row_notifications=4096, list_entries_and_exits=8192, table_notifications=16,
                       max_watch_steps=30000, queued_edits=128, applied_transactions=35,
                       replica_rows_checked=8704, guest_bytes=5810, ack_bytes=1491,
                       replacement_transactions=1, replacement_rows_checked=256,
                       replacement_guest_bytes=3256, replacement_ack_bytes=63,
                       max_outstanding_packets=1, max_outstanding_bytes=2048,
                       microseconds={name: list(range(1, count+1)) for name, count in SERIES.items()})
        for phase, count in PHASES.items():
            for key, value in (("submit_game_thread", 2), ("publish_game_thread", 3), ("peak_pump", 4),
                               ("game_thread", 9), ("worker", 550), ("wall", 1100)):
                control["microseconds"][f"{phase}_{key}"] = [value] * count
        control["microseconds"]["sparse_apply"] = [9] * 33
        control["microseconds"]["host_wall"] = [20]
        verify(control, True)
        summary = aggregate("control", [control, control])
        self.assertEqual(summary["microseconds"]["host_wall"]["values"], [20, 20])
        self.assertEqual(summary["microseconds"]["replacement_worker"]["max"], 550)
        self.assertEqual(summarize([control, control])["microseconds"]["queued_publish"],
                         dict(samples=256, p50=64, p95=122, p100=128))
        for change in (dict(max_watch_steps=30001), dict(replica_rows_checked=8703), dict(queued_edits=0),
                       dict(host_rows_checked=250), dict(host_hidden_rows=0),
                       dict(max_outstanding_packets=33), dict(ack_bytes=0), dict(applied_transactions=34),
                       dict(passed=False), dict(list_entries_and_exits=8191), dict(replacement_transactions=0),
                       dict(replacement_rows_checked=255), dict(replacement_ack_bytes=42)):
            with self.subTest(change=change), self.assertRaises(RuntimeError):
                verify(dict(control, **change), True)
        with self.assertRaises(RuntimeError):
            summarize([control, dict(control, guest_bytes=5811)])
        for metric, bad in (("initial_worker", []), ("initial_worker", [0]), ("initial_wall", [float("nan")]),
                            ("host_worker", [0]), ("host_worker", [21]), ("host_peak_game_thread", [2]),
                            ("host_sync_game_thread", []), ("host_game_thread", [21]),
                            ("initial_wall", [549]), ("initial_game_thread", [5]), ("initial_game_thread", [1101]),
                            ("initial_publish_game_thread", [5]), ("initial_peak_pump", [0]),
                            ("sparse_worker", [550] * 32), ("sparse_wall", [1100] * 32 + [549]),
                            ("replacement_worker", [0]), ("replacement_wall", [549])):
            sample = deepcopy(control)
            sample["microseconds"][metric] = bad
            with self.subTest(metric=metric, value=bad), self.assertRaises(RuntimeError):
                verify(sample, True)


if __name__ == "__main__":
    unittest.main()
