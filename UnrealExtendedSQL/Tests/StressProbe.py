"""Run the channel, SQLite replica and resident watcher stress cases in a fresh Win64 probe."""
import argparse
import json
import math
from pathlib import Path

from Release import FLAGS, HEADLESS
from Samples import require, run


PHASES = {"initial": 1, "sparse": 33, "replacement": 1}
METRICS = ("submit_game_thread", "publish_game_thread", "peak_pump", "game_thread", "worker", "wall")
SERIES = {"watch_game_thread": 16, "unchanged_publish": 32, "sparse_publish": 32,
          "sparse_apply": 33, "queued_publish": 128,
          "host_sync_game_thread": 1, "host_game_thread": 1, "host_peak_game_thread": 1,
          "host_worker": 1, "host_wall": 1,
          **{f"{phase}_{metric}": count for phase, count in PHASES.items() for metric in METRICS}}


def verify(report, small):
    watched, rows = (256, 256) if small else (1024, 8192)
    require(report["passed"] is True and report["stage"] == "complete", f"Failed at {report['stage']}")
    counters = {"projection_rows": rows, "watched_rows": watched, "row_notifications": watched * 16,
                "host_rows_checked": rows, "host_hidden_rows": rows // 2,
                "list_entries_and_exits": watched * 32, "table_notifications": 16, "queued_edits": 128,
                "applied_transactions": 35, "replica_rows_checked": rows * 34,
                "replacement_transactions": 1, "replacement_rows_checked": rows}
    for name, expected in counters.items():
        require(type(report[name]) is int and report[name] == expected, f"Unexpected {name}")
    require(0 < report["max_watch_steps"] <= (30000 if small else 120000), "Journal step regression")
    require(0 < report["max_outstanding_packets"] <= 32 and 0 < report["max_outstanding_bytes"] <= 65536,
            "Oversized send window")
    require(report["guest_bytes"] > 0 and report["ack_bytes"] >= 35 * 42 and report["ack_bytes"] % 21 == 0,
            "Incomplete packet accounting")
    replacement = report["replacement_guest_bytes"]
    require(replacement > (2048 if small else 65536) and
            report["replacement_ack_bytes"] == 21 * (math.ceil(replacement / 2048) + 1),
            "Incomplete replacement accounting")
    times = report["microseconds"]
    for name, count in SERIES.items():
        values = times.get(name, [])
        require(len(values) == count and all(type(x) in (float, int) and math.isfinite(x) and x > 0 for x in values),
                f"Missing or invalid {name} samples")
    # Worker and game-thread intervals can overlap. Each must fit inside the elapsed time.
    for phase in PHASES:
        for submit, publish, peak, active, worker, wall in zip(*(times[f"{phase}_{k}"] for k in METRICS)):
            require(publish <= peak and submit + peak <= active + 0.001 and
                    max(active, worker) <= wall + 0.001, f"Inconsistent {phase} timing")
    require(times["sparse_apply"] == times["sparse_game_thread"], "Incorrect sparse apply samples")
    require(times["host_peak_game_thread"][0] <= times["host_game_thread"][0] and
            max(times["host_game_thread"][0], times["host_worker"][0]) <= times["host_wall"][0] + 0.001,
            "Inconsistent host timing")
    verify_polling(report)


def verify_polling(report):
    if report.get("poll_interval_ms", 0) == 0:
        require("poll_waits" not in report and "poll_method" not in report, "Unexpected sleeps in event mode")
        return
    require(report["poll_interval_ms"] == 1 and report.get("poll_method") in ("timer", "sleep"),
            "Unexpected polling method")
    waits = report.get("poll_waits", {})
    times = report["microseconds"]
    require(isinstance(waits, dict) and set(waits) == {"host", *PHASES}, "Missing poll phases")
    for phase, stats in waits.items():
        values = stats.get("microseconds") if isinstance(stats, dict) else None
        # The host always waits after submission. A guest may finish before its first pump.
        require(isinstance(values, list) and type(stats.get("count")) is int and stats["count"] == len(values)
                and (phase != "host" or values) and all(type(x) in (float, int) and math.isfinite(x) and x > 0
                                                       for x in values), f"Invalid {phase} poll samples")
        require(sum(values) + sum(times[f"{phase}_game_thread"]) <= sum(times[f"{phase}_wall"]) + 0.001,
                f"Inconsistent {phase} wait duration")


def summarize(runs):
    counts = [{k: v for k, v in report.items() if k not in ("microseconds", "poll_waits")} for report in runs]
    require(all(row == counts[0] for row in counts), "Non-repeatable counters")
    timings = {}
    for name in SERIES:
        values = sorted(x for report in runs for x in report["microseconds"][name])
        timings[name] = {"samples": len(values), **{
            f"p{p}": round(values[math.ceil(p * len(values) / 100) - 1], 3) for p in (50, 95, 100)}}
    return dict(counts[0], runs=len(runs), microseconds=timings)


def verify_frames(report):
    require(report["passed"] is True and report["stage"] == "complete", "Incomplete rendered run")
    expected = dict(requested_width=1280, requested_height=720, projection_rows=8192,
                    replica_rows_checked=8192 * 3, applied_transactions=3)
    require(all(report[k] == v for k, v in expected.items()), "Unexpected rendered fixture")
    require("host" in report, "Missing rendered host projection")
    host = report["host"]
    active = host["game_thread_us"]
    require(host["rows_checked"] == 8192 and host["hidden_rows"] == 4096 and
            len(active) == host["ticks"] >= 2 and all(math.isfinite(x) and x >= 0 for x in active) and
            0 < max(active) == host["max_game_thread_us"] and
            math.isclose(sum(active), host["total_game_thread_us"], abs_tol=0.001) and
            math.isfinite(host["wall_us"]) and sum(active) <= host["wall_us"] + 0.001 and
            0 < host["worker_us"] <= host["wall_us"], "Invalid rendered host projection")
    for phase in PHASES:
        require(phase in report, f"Missing rendered {phase}")
        verify_phase(report[phase], phase == "sparse")


def verify_phase(report, sparse):
    active, gaps = report["game_thread_us"], report["frame_gap_us"]
    require(len(active) == len(gaps) == report["ticks"] and 0 < report["polls"] < len(active),
            "Missing submission or completion tick")
    require(report["fragments"] == math.ceil(report["guest_bytes"] / 2048) and
            0 < report["max_outstanding_packets"] <= 32 and
            0 < report["max_outstanding_bytes"] <= (16384 if sparse else 65536) and
            report["ack_bytes"] == 21 * (report["fragments"] + 1), "Unexpected rendered transfer")
    if sparse:
        require(report["fragments"] == 1 and 0 < report["guest_bytes"] <= 2048 and
                len(active) == report["polls"] + 1, "Unexpected sparse transfer")
    else:
        require(report["fragments"] > 32 and report["guest_bytes"] > 65536 and
                len(active) - report["polls"] >= math.ceil(report["fragments"] / 32), "Incomplete baseline")
    require(all(math.isfinite(x) and x >= 0 for x in active) and
            all(math.isfinite(x) and x > 0 for x in gaps) and
            0 < report["worker_us"] <= report["wall_us"] and math.isfinite(report["wall_us"]) and
            0 < max(active) == report["max_game_thread_us"] and max(gaps) == report["max_frame_gap_us"] and
            math.isclose(sum(active), report["total_game_thread_us"], abs_tol=0.001) and
            sum(active) <= report["wall_us"] + 0.001, "Invalid rendered timing")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path)
    parser.add_argument("project", type=Path)
    parser.add_argument("root", type=Path)
    parser.add_argument("--repeat", type=int, default=2, choices=range(1, 11))
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--frames", action="store_true", help="Measure rendered joins, deltas and replacements on engine ticks")
    mode.add_argument("--poll", action="store_true", help="Reproduce the older 1 ms headless polling interval")
    mode.add_argument("--timed-poll", action="store_true", help="Poll every 1 ms using a high-resolution Win64 timer")
    args = parser.parse_args()
    method = "timer" if args.timed_poll else ("sleep" if args.poll else None)
    root = args.root.resolve()
    project = args.project.resolve(strict=True)
    editor = args.editor.resolve(strict=True)
    require((project.parent / ".esql-acceptance-host").is_file(), "Use the independent ESQLProbe host")
    root.mkdir(parents=True)
    if args.frames:
        frames = []
        for number in range(args.repeat):
            directory = root / f"frames_{number + 1}"
            directory.mkdir()
            run([editor, project, "-game", "/Engine/Maps/Entry", "-ESQLStress", "-ESQLStressFrames", *FLAGS,
                 "-RenderOffScreen", "-ResX=1280", "-ResY=720", f"-UserDir={directory}",
                 f"-abslog={directory}/Engine.log"], directory / "Startup.log", timeout=180)
            report = json.loads((directory / "Saved/ESQLStressFrames/Results.json").read_bytes())
            verify_frames(report)
            frames.append(report)
            print(directory.name, "peak game thread microseconds",
                  {name: report[name]["max_game_thread_us"] for name in (*PHASES, "host")}, flush=True)
        (root / "Results.json").write_text(json.dumps(frames, indent=2) + "\n", encoding="utf-8")
        return
    results = {}
    for label, small in (("control", True), ("full", False)):
        runs = []
        for number in range(args.repeat):
            directory = root / f"{label}_{number + 1}"
            directory.mkdir()
            run([editor, project, "-game", "/Engine/Maps/Entry", "-ESQLStress", *HEADLESS,
                 *(["-ESQLStressPoll"] if args.poll else []),
                 *(["-ESQLStressTimedPoll"] if args.timed_poll else []),
                 *(["-ESQLStressSmall"] if small else []), f"-UserDir={directory}",
                 f"-abslog={directory}/Engine.log"], directory / "Startup.log", timeout=180)
            report = json.loads((directory / "Saved/ESQLStress/Results.json").read_bytes())
            verify(report, small)
            require(report.get("poll_interval_ms") == int(method is not None) and report.get("poll_method") == method,
                    "Unexpected headless completion mode")
            runs.append(report)
        results[label] = summarize(runs)
        print(label, results[label], flush=True)
    (root / "Results.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
