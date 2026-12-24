"""Compare two ESQLProbe builds on Win64 with optional concurrent in-memory SQLite reads."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
import json
import math
from pathlib import Path
import sqlite3
from threading import Event

from Release import FLAGS, HEADLESS
from Samples import require, run
from StressProbe import PHASES, SERIES, summarize, verify, verify_frames


MODES = ("control", "full", "frames")
POLLING = {"sleep": "-ESQLStressPoll", "timer": "-ESQLStressTimedPoll"}
ROWS = 4096


def with_readers(workers, invoke):
    if workers == 0:
        invoke()
        return []

    stop = Event()
    ready = [Event() for _ in range(workers)]
    counts = [0] * workers

    def reader(index):
        with closing(sqlite3.connect(":memory:")) as db:
            db.execute("CREATE TABLE data(value INTEGER)")
            db.executemany("INSERT INTO data VALUES (?)", ((i,) for i in range(ROWS)))
            db.commit()
            while not stop.is_set():
                total, = db.execute("SELECT SUM(value) FROM data").fetchone()
                require(total == ROWS * (ROWS - 1) // 2, "Invalid SQLite load result")
                counts[index] += 1
                if counts[index] == 1:
                    ready[index].set()

    with ThreadPoolExecutor(max_workers=workers, thread_name_prefix="ESQLRead") as pool:
        try:
            jobs = [pool.submit(reader, i) for i in range(workers)]
            for event, job in zip(ready, jobs):
                if not event.wait(15):
                    if job.done():
                        job.result()
                    raise RuntimeError("SQLite load failed to start")
            start = counts.copy()
            invoke()
            scans = [end - begin for begin, end in zip(start, counts)]
        finally:
            stop.set()
        for job in jobs:
            job.result()
    require(min(scans) > 0, "Idle SQLite reader during stress probe")
    return scans


def measure(editor, project, directory, mode, cycles, workers):
    directory.mkdir()
    frames = mode == "frames"
    flags = (["-ESQLStressFrames", *FLAGS, "-RenderOffScreen", "-ResX=1280", "-ResY=720"]
             if frames else [*HEADLESS, *(["-ESQLStressSmall"] if mode != "full" else [])])
    if mode in POLLING:
        flags.append(POLLING[mode])
    command = [editor, project, "-game", "/Engine/Maps/Entry", "-ESQLStress", *flags,
               f"-ESQLStressCycles={cycles}", f"-UserDir={directory}", f"-abslog={directory}/Engine.log"]
    scans = with_readers(workers, lambda: run(command, directory / "Startup.log", timeout=180 + 30 * cycles))
    saved = directory / "Saved" / ("ESQLStressFrames" if frames else "ESQLStress")
    reports = []
    for cycle in range(cycles):
        report = json.loads((saved / str(cycle) / "Results.json").read_bytes())
        if frames:
            verify_frames(report)
        else:
            verify(report, mode != "full")
            method = mode if mode in POLLING else None
            require(report.get("poll_interval_ms") == int(method is not None) and report.get("poll_method") == method,
                    "Unexpected polling method or interval")
        reports.append(report)
    return reports, scans


def distribution(values):
    ordered = sorted(values)
    return dict(samples=len(values), values=values, max=ordered[-1],
                **{f"p{p}": ordered[math.ceil(p * len(values) / 100) - 1] for p in (50, 95, 100)})


def aggregate(mode, reports):
    if mode != "frames":
        summary = summarize(reports)
        for key in SERIES:
            values = [x for report in reports for x in report["microseconds"][key]]
            summary["microseconds"][key].update(values=values, max=max(values))
        if mode in POLLING:
            summary["poll_waits"] = {}
            for phase in ("host", *PHASES):
                waits = [report["poll_waits"][phase] for report in reports]
                durations = [t for wait in waits for t in wait["microseconds"]]
                summary["poll_waits"][phase] = dict(counts=[w["count"] for w in waits],
                                                    microseconds=distribution(durations) if durations else None)
        return summary

    # Tick and poll counts depend on scheduling. Wire and row accounting must be identical.
    phases = ("host", *PHASES)
    counters = []
    for report in reports:
        row = {k: v for k, v in report.items() if k not in phases}
        for phase in phases:
            row[phase] = {k: v for k, v in report[phase].items()
                          if not k.endswith("_us") and k not in ("ticks", "polls")}
        counters.append(row)
    require(all(row == counters[0] for row in counters), "Non-repeatable rendered counters")
    times, frames = {}, {}
    for phase in phases:
        for name, key in (("game_thread", "total_game_thread_us"), ("peak_game_thread", "max_game_thread_us"),
                          ("worker", "worker_us"), ("wall", "wall_us"), ("max_frame_gap", "max_frame_gap_us")):
            if key in reports[0][phase]:
                times[f"{phase}_{name}"] = distribution([report[phase][key] for report in reports])
        for key in ("ticks", "polls", "fragments"):
            if key in reports[0][phase]:
                frames[f"{phase}_{key}"] = distribution([report[phase][key] for report in reports])
        if phase != "host":
            # The final recorded gap leads to a separate verification tick,
            # after the guest has published. The worker is submitted on the
            # last delivery tick. Its duration overlaps the remaining gaps.
            samples = [report[phase] for report in reports]
            delivery = [sum(s["frame_gap_us"][:s["ticks"] - s["polls"] - 1]) for s in samples]
            times[f"{phase}_delivery"] = distribution(delivery)
            times[f"{phase}_through_publication"] = distribution(
                [s["wall_us"] - elapsed for s, elapsed in zip(samples, delivery)])
            times[f"{phase}_max_gap_to_publication"] = distribution(
                [max(s["frame_gap_us"][:-1]) for s in samples])
    return dict(counters[0], runs=len(reports), microseconds=times, frames=frames)


def comparable(reports):
    """Two builds must send and store the same. Their SQL steps may differ, because that is what a change can improve."""
    return [{k: v for k, v in report.items() if k != "max_watch_steps"} for report in reports]


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("editor", "before_project", "after_project", "root"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--cycles", type=int, default=10, choices=range(1, 11))
    parser.add_argument("--pairs", type=int, default=4, choices=range(1, 11))
    parser.add_argument("--workers", type=int, default=4, choices=range(17),
                        help="Concurrent SQLite readers (default 4, use 0 for no added readers)")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--polling", action="store_true",
                       help="Compare 256-row 1 ms sleeps and high-resolution timers on both builds")
    modes.add_argument("--control-only", action="store_const", dest="selected", const=("control",),
                       help="Only repeat the 256-row event-driven headless workload")
    modes.add_argument("--full-only", action="store_const", dest="selected", const=("full",),
                       help="Only repeat the 8,192-row headless workload")
    modes.add_argument("--frames-only", action="store_const", dest="selected", const=("frames",),
                       help="Only repeat the 8,192-row rendered workload")
    parser.set_defaults(selected=MODES)
    return parser.parse_args(argv)


def main():
    args = parse_args()
    editor = args.editor.resolve(strict=True)
    projects = {"before": args.before_project.resolve(strict=True), "after": args.after_project.resolve(strict=True)}
    for project in projects.values():
        require((project.parent / ".esql-acceptance-host").is_file(), "Use the independent ESQLProbe host")
    root = args.root.resolve()
    root.mkdir(parents=True)
    result = dict(cycles=args.cycles, pairs=args.pairs, workers=args.workers, rows_per_reader=ROWS,
                  projects={k: str(v) for k, v in projects.items()}, invocations=[], before={}, after={})
    groups = [tuple(POLLING)] if args.polling else [(mode,) for mode in args.selected]
    for group in groups:
        runs = {mode: {version: [] for version in projects} for mode in group}
        for pair in range(args.pairs):
            for position, version in enumerate(reversed(projects) if pair % 2 else projects):
                # Alternate the first build and the first timer in each process pair.
                for mode in (reversed(group) if (position + pair // 2) % 2 else group):
                    directory = root / f"{mode}_{pair + 1}_{version}"
                    reports, scans = measure(editor, projects[version], directory, mode, args.cycles, args.workers)
                    runs[mode][version].extend(reports)
                    result["invocations"].append(dict(directory=directory.name, reader_scans=scans, reports=reports))
                    summary = aggregate(mode, reports)["microseconds"]
                    print(directory.name, "reader scans", scans, "host / replacement wall p50 us",
                          summary["host_wall"]["p50"], summary["replacement_wall"]["p50"], flush=True)
        for mode, cases in runs.items():
            aggregate(mode, comparable(cases["before"] + cases["after"]))
            for version, reports in cases.items():
                result[version][mode] = aggregate(mode, reports)
        if args.polling:
            # Only the timer differs between these runs. Check all non-timing fields together.
            summarize([{k: v for k, v in report.items() if k != "poll_method"}
                       for cases in runs.values() for reports in cases.values() for report in reports])
    (root / "Results.json").write_text(json.dumps(result, indent=2, allow_nan=False) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
