"""Generate the three reusable profiles and benchmark them with the isolated ESQLProbe host."""
import argparse
from contextlib import closing
import json
import math
from pathlib import Path
import sqlite3
import subprocess


SIZES = {"small": (1_000, 5), "medium": (100_000, 64), "large": (1_000_000, 384)}
READ_WRITE = ("cold", "warm", "indexed", "scan", "single", "batch_16")
TIMES = ("open", *READ_WRITE, "game_thread", "frame_interval")
SAMPLES = 100
UPDATES = 10
ROWS_PER_UPDATE = 200
GUEST_BUDGET = 8_000


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def generate(folder, size):
    """Refuse existing folders, including old test results and player files."""
    rows, limit = SIZES[size]
    folder.mkdir(parents=True)
    profile = {
        "id": size, "format": 1,
        "databases": {"catalog": {"storage": "image"},
                      "world": {"storage": "memory" if size == "small" else "durable",
                                "attach": ["catalog"]}},
        "budgets": {"image_mb": limit, "read_timeout_ms": 30_000, "read_steps": 10_000_000}
    }
    (folder / "profile.json").write_text(json.dumps(profile, indent=2) + "\n", encoding="utf-8")
    catalog, world = folder / "catalog.db", folder / "world.db"
    series = f"""WITH RECURSIVE ids(n) AS
        (SELECT 0 UNION ALL SELECT n+1 FROM ids WHERE n+1<{rows})"""
    with closing(sqlite3.connect(catalog)) as db:
        db.executescript(f"""
            CREATE TABLE items(id INTEGER PRIMARY KEY, price INTEGER NOT NULL, details TEXT NOT NULL);
            {series}
            INSERT INTO items SELECT n, 1+n%997,
                printf('{{"id":"item_%d","description":"%.*c"}}', n,
                       CASE WHEN n%128=0 THEN 3072 ELSE 160 END, 'x') FROM ids;
            ANALYZE;
        """)
        count, longest = db.execute("SELECT count(*), max(length(details)) FROM items").fetchone()
        require(count == rows and longest > 3072, f"{size} catalog generation failed")
        require(db.execute("PRAGMA quick_check").fetchone() == ("ok",), "Invalid catalog")
    with closing(sqlite3.connect(world)) as db:
        db.executescript(f"""
            CREATE TABLE stock(zone INTEGER NOT NULL, slot INTEGER NOT NULL,
                amount INTEGER NOT NULL, flagged INTEGER NOT NULL, PRIMARY KEY(zone,slot));
            {series}
            INSERT INTO stock SELECT n/1000, n%1000, 0, n%100=0 FROM ids;
            CREATE INDEX flagged_stock ON stock(flagged) WHERE flagged=1;
            ANALYZE;
        """)
        require(db.execute("SELECT count(*), sum(flagged) FROM stock").fetchone() ==
                (rows, rows // 100), f"{size} world generation failed")
        require(db.execute("PRAGMA quick_check").fetchone() == ("ok",), "Invalid world")
    require(catalog.stat().st_size <= limit * 1024**2, "Image exceeds profile")
    return {"rows_per_table": rows, "catalog_bytes": catalog.stat().st_size,
            "world_initial_bytes": world.stat().st_size, "longest_json_chars": longest}


def percentile_series(values, *, allow_zero=False):
    require(isinstance(values, list) and len(values) == SAMPLES and
            all(type(x) in (int, float) and math.isfinite(x) and (x >= 0 if allow_zero else x > 0)
                for x in values), "Invalid measurement series")
    ordered = sorted(values)
    return {f"p{p}": round(ordered[math.ceil(p / 100 * len(ordered)) - 1], 3) for p in (50, 95, 99)}


def read_phases(summary, label, wall):
    """Pair each editor read with its own end-to-end time before sorting components."""
    phases = {name: summary.pop(f"{label}_{name}_us", None) for name in ("queued", "execution", "delivery")}
    result = {}
    for name, series in phases.items():
        result[name] = percentile_series(series, allow_zero=name != "execution")
        result[name]["max"] = round(max(series), 3)
    slowest = wall.index(max(wall))
    for i, elapsed in enumerate(wall):
        other = elapsed - sum(series[i] for series in phases.values())
        # Allow for rounding in the exported microseconds.
        require(other >= -0.1, f"{label} read {i + 1} phases exceed wall time")
        if i == slowest:
            result["slowest"] = {"sample": i + 1, "wall": round(elapsed, 3),
                                 **{name: round(series[i], 3) for name, series in phases.items()},
                                 "other": round(max(0, other), 3)}
    return result


def bandwidth(summary):
    """Charge every steady-state batch against a full second, even if the host stalled longer."""
    def counts(entry, prefix=""):
        sent, received, fragments = (entry.get(prefix + name) for name in ("guest_bytes", "ack_bytes", "fragments"))
        require(all(type(n) is int and n > 0 for n in (sent, received, fragments)), "Missing guest counters")
        # ESQLStream fills each 2,048-byte packet except the last. Every packet includes a
        # 29-byte header and gets one receipt. One extra confirmation follows the final fragment.
        require((fragments - 1) * 2048 + 29 < sent <= fragments * 2048, "Invalid fragment accounting")
        require(received == (fragments + 1) * 21, "Missing receipt or applied confirmation")
        return sent, received, fragments

    require(summary["guests_measured"] == 1, "Expected one guest")
    initial = counts(summary, "baseline_")
    first = counts(summary, "changes_200_")
    samples = summary.pop("transfers", [])
    require(isinstance(samples, list) and len(samples) == UPDATES, "Missing sustained guest updates")
    for i, entry in enumerate(samples, start=1):
        require(isinstance(entry, dict) and entry.get("update") == i, "Out-of-order guest update")
        interval = entry.get("interval_seconds")
        require(type(interval) in (int, float) and math.isfinite(interval) and interval >= 1.0, "Burst or missing interval")
        sent, received, fragments = counts(entry)
        require(i != 1 or (sent, received, fragments) == first, "Mismatched first guest update")
        entry["two_way_bytes"] = sent + received
        require(entry["two_way_bytes"] < GUEST_BUDGET, f"Guest update {i} reached the {GUEST_BUDGET} B/s budget")

    elapsed = sum(item["interval_seconds"] for item in samples)
    guest = sum(item["guest_bytes"] for item in samples)
    ack = sum(item["ack_bytes"] for item in samples)
    return {"budget_bytes_per_second": GUEST_BUDGET, "rows_per_update": ROWS_PER_UPDATE,
            "baseline_two_way_bytes": initial[0] + initial[1], "updates": UPDATES,
            "elapsed_seconds": round(elapsed, 6), "guest_bytes": guest, "ack_bytes": ack,
            "two_way_bytes": guest + ack, "average_bytes_per_second": round((guest + ack) / elapsed, 3),
            "peak_bytes_per_second": max(item["two_way_bytes"] for item in samples), "samples": samples}


def verify(folder, size, rendered):
    summary = json.loads((folder / "Samples.json").read_text(encoding="utf-8"))
    failure = summary.pop("failure")
    require(not failure, f"{size} host assertion failed, {failure}")
    require(summary["size"] == size and summary["memory_world"] == (size == "small"),
            "Profile loading mismatch")
    require(summary["null_rhi"] == (not rendered), "Render configuration mismatch")
    require(summary["completed_frame_reads"] == SAMPLES + 10, "Missing asynchronous frame read")
    require(summary["process_peak_bytes"] >= summary["process_before_bytes"] > 0, "Missing memory data")
    times = {key: summary.pop(key + "_us") for key in TIMES}
    summary["microseconds"] = {key: percentile_series(series) for key, series in times.items()}
    if summary.get("editor_build"):
        summary["read_phases_us"] = {key: read_phases(summary, key, times[key]) for key in ("cold", "warm")}
    steps = {}
    for key in READ_WRITE:
        series = summary.pop(key + "_steps")
        require(len(series) == SAMPLES and all(type(n) in (int, float) and float(n).is_integer() and n > 0
                                               for n in series),
                f"Missing VM instruction counts for {key}")
        steps[key] = int(max(series))
    require(steps["indexed"] < steps["scan"] and steps["batch_16"] > steps["single"],
            "Expected separate indexed, scan, single and batch paths")
    require(max(steps["cold"], steps["warm"]) <= 1500 and max(steps["single"], steps["batch_16"]) <= 30000,
            "Keyed read or command exceeded the VM instruction budget")
    summary["max_steps"] = steps
    if size == "small":
        require(summary["guests_measured"] == 0, "Replication must be off")
        expected = 0
    else:
        summary["bandwidth"] = bandwidth(summary)
        expected = SAMPLES * 17 + ROWS_PER_UPDATE * UPDATES
    with closing(sqlite3.connect((folder / "world.db").as_uri() + "?mode=ro", uri=True)) as db:
        require(db.execute("SELECT sum(amount) FROM stock").fetchone() == (expected,),
                "Reopened world does not match acknowledged writes")
        if size != "small":
            actual = db.execute("SELECT slot,amount FROM stock WHERE zone=0 AND slot<? ORDER BY slot",
                                (ROWS_PER_UPDATE,)).fetchall()
            require(actual == [(slot, UPDATES + SAMPLES * ((slot < 16) + (slot == 0)))
                               for slot in range(ROWS_PER_UPDATE)], "Reopened guest rows differ")
    return summary


def run(args, size):
    directory = args.destination / size
    folder = directory / "Saved/ESQLBenchmark"
    print(f"Generating {size}", flush=True)
    result = generate(folder, size)
    if not args.executable:
        return result
    command = [str(args.executable)]
    if args.project:
        command.extend([str(args.project), "-game", "-ddc=InstalledNoZenLocalFallback"])
    command += ["/Engine/Maps/Entry", "-ESQLBenchmark", "-nosound", "-nop4", "-nosplash", "-unattended",
                "-NoCrashDialog", "-NoAnalytics", "-NoSteam", f"-UserDir={directory.as_posix()}",
                f"-abslog={directory.as_posix()}/Engine.log"]
    if size == "small":
        command.append("-ESQLMemory")
    command += ["-RenderOffScreen", "-ResX=1280", "-ResY=720"] if args.render else ["-nullrhi"]
    print(f"Benchmarking {size}", flush=True)
    with (directory / "Startup.log").open("wb") as out:
        child = subprocess.run(command, cwd=args.executable.parent, stdin=subprocess.DEVNULL,
                               stdout=out, stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW,
                               timeout=args.timeout)
    if child.returncode:
        report = folder / "Samples.json"
        reason = json.loads(report.read_text(encoding="utf-8"))["failure"] if report.exists() else "no report"
        raise RuntimeError(f"{size} host exited with {child.returncode}, {reason}. See {directory}")
    result.update(verify(folder, size, args.render))
    print(f"{size} passed, cold/warm p99 {result['microseconds']['cold']['p99']}"
          f"/{result['microseconds']['warm']['p99']} us", flush=True)
    if "bandwidth" in result:
        stream = result["bandwidth"]
        print(f"{size} guest peak {stream['peak_bytes_per_second']} B/s including replies "
              f"over {stream['updates']} updates", flush=True)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", nargs="?", type=Path, help="Omit to only generate templates")
    parser.add_argument("destination", type=Path, help="Fresh scratch directory")
    parser.add_argument("--project", type=Path, help="ESQLProbe.uproject when running UnrealEditor-Cmd")
    parser.add_argument("--size", choices=SIZES, help="Run a single template for diagnosis")
    parser.add_argument("--render", action="store_true", help="Request offscreen rendering at 1280x720")
    parser.add_argument("--timeout", type=int, default=900, help="Seconds per host process")
    args = parser.parse_args()
    args.destination = args.destination.resolve()
    if args.executable:
        args.executable = args.executable.resolve(strict=True)
    if args.project:
        args.project = args.project.resolve(strict=True)
    if (args.project or args.render) and not args.executable:
        parser.error("A host executable is required for --project or --render")
    args.destination.mkdir(parents=True)
    selected = (args.size,) if args.size else SIZES
    name = "Results" if args.executable else "Fixtures"
    filename = f"{name}-{args.size}.json" if args.size else f"{name}.json"
    report = {"generator_sqlite": sqlite3.sqlite_version, "samples_per_series": SAMPLES,
              "render_request": ("1280x720 offscreen" if args.render else "NullRHI") if args.executable else None,
              "templates": {}}
    for size in selected:
        report["templates"][size] = run(args, size)
        (args.destination / size / filename).write_text(
            json.dumps(report["templates"][size], indent=2) + "\n", encoding="utf-8")
    (args.destination / filename).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
