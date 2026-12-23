"""Kill only the Win64 test children launched here. Every database lives under a fresh temp directory."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import random
import shutil
import sqlite3
import subprocess
import tempfile
import time


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def run_process(args, directory, mode, operation=0, delay=None):
    case = directory / "Saved" / "ESQLProbe"
    case.mkdir(parents=True, exist_ok=True)
    (case / "Probe.marker").touch()
    for result in ("Failure.txt", "Opened.txt", "Ack.txt", "Operations.txt"):
        (case / result).unlink(missing_ok=True)
    command = [str(args.executable)]
    if args.project:
        command.extend([str(args.project), "-game", f"-abslog={case.as_posix()}/{mode}.log"])
    command.extend(["-ESQLProbeCrash", f"-ESQLMode={mode}", f"-ESQLOp={operation}",
                    "-nullrhi", "-nosound", "-unattended", "-nosplash", "-nop4",
                    "-NoCrashDialog", "-NoAnalytics", "-NoSteam", f"-UserDir={directory.as_posix()}"])
    began = time.monotonic()
    proc = subprocess.Popen(command, cwd=args.executable.parent, creationflags=subprocess.CREATE_NO_WINDOW)
    try:
        if delay is not None:
            marker = case / "Ack.txt"
            while proc.poll() is None and time.monotonic() - began < 60:
                if marker.exists() and marker.stat().st_size >= 2:
                    break
                time.sleep(0.002)
            else:
                failure = case / "Failure.txt"
                reason = failure.read_text("utf-8") if failure.exists() else str(proc.poll())
                raise RuntimeError(f"No acknowledged transaction before kill at {directory.name}: {reason}")
            time.sleep(delay)
            require(proc.poll() is None, "Worker exited on its own before the kill")
            proc.kill()
        code = proc.wait(timeout=60)
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=30)
    failure = case / "Failure.txt"
    if failure.exists():
        raise RuntimeError(f"{directory.name} {mode} failed: {failure.read_text('utf-8')}")
    expected = 83 if mode == "stop" and operation else 0
    # On Windows Python's Popen.kill() uses TerminateProcess with return code 1.
    if code != (1 if delay is not None else expected):
        log = case / f"{mode}.log"
        if log.exists():
            print(log.read_text(encoding="utf-8", errors="replace")[-2400:], flush=True)
        raise RuntimeError(f"{directory.name} {mode} unexpected exit {code}, operation {operation}")
    return case


def check_database(case):
    """Use a fresh physical copy so SQLite on the host PC never recovers the game's database."""
    with tempfile.TemporaryDirectory(dir=case) as temp:
        path = Path(temp) / "Crash.db"
        require((case / "Crash.db").is_file(), f"Missing world at {case}")
        for suffix in ("", "-wal", "-journal", "-shm"):
            source = case / ("Crash.db" + suffix)
            if source.exists():
                shutil.copyfile(source, Path(temp) / source.name)
        db = sqlite3.connect(path.as_uri() + "?mode=rw", uri=True)
        try:
            check = db.execute("PRAGMA integrity_check").fetchall()
            require(check == [("ok",)], f"{case.name} failed integrity_check: {check[:5]}")
            count, first, last, low, high = db.execute("""
                SELECT count(*),min(revision),max(revision),min(id),max(id) FROM counter
                WHERE padding=printf('%0500d',id)
            """).fetchone()
            require((count, low, high) == (128, 1, 128) and first == last, f"Partial transaction at {case}")
            return first
        finally:
            db.close()


def check_commit(case, previous, must_ack=False):
    ack = case / "Ack.txt"
    # A final line without a newline was interrupted before the acknowledgment was published.
    values = [int(line) for line in ack.read_bytes().splitlines(True) if line.endswith(b"\n")] if ack.exists() else []
    require(values or not must_ack, f"No complete acknowledgment at {case}")
    require(all(value == previous + i + 1 for i, value in enumerate(values)), f"Skipped acknowledgment at {case}")
    acknowledged = values[-1] if values else previous
    recovered = check_database(case)
    # At most one transaction can finish before the writer publishes its next acknowledgment.
    require(acknowledged <= recovered <= acknowledged + 1,
            f"{case} recovered {recovered}, last acknowledgment {acknowledged}")
    return recovered, len(values)


def verify_game(args, directory, expected):
    case = run_process(args, directory, "verify")
    require(int((case / "Opened.txt").read_text()) == expected, "Engine recovery differs from independent SQLite")


def exercise(args, root, report):
    baseline = run_process(args, root / "seed", "seed")
    require(check_database(baseline) == 0, "Seed must start at revision zero")
    require(not (baseline / "Crash.db-wal").exists() or (baseline / "Crash.db-wal").stat().st_size == 0,
            "Seed has an uncheckpointed WAL")

    def new_case(name):
        directory = root / name
        case = directory / "Saved" / "ESQLProbe"
        case.mkdir(parents=True)
        shutil.copyfile(baseline / "Crash.db", case / "Crash.db")
        return directory

    def stop(operation):
        directory = new_case(f"stop-{operation}")
        case = run_process(args, directory, "stop", operation)
        recovered, commits = check_commit(case, 0)
        require(recovered in (0, 1) and commits <= 1, f"Unexpected revision at file operation {operation}")
        verify_game(args, directory, recovered)
        return recovered

    def lane(worker):
        directory = new_case(f"worker-{worker}")
        rng = random.Random(args.seed + worker)
        previous = 0
        total = 0
        for _ in range(worker, args.kills, args.jobs):
            case = run_process(args, directory, "loop", delay=rng.uniform(0.002, 0.040))
            require(int((case / "Opened.txt").read_text()) == previous, "Engine lost a commit during recovery")
            previous, acknowledged = check_commit(case, previous, True)
            total += acknowledged
        verify_game(args, directory, previous)
        return total

    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        if not args.skip_stops:
            count = run_process(args, new_case("count"), "stop")
            operations = int((count / "Operations.txt").read_text())
            require(0 < operations <= 10000 and check_commit(count, 0, True) == (1, 1),
                    "Invalid reference trace or no committed update")
            report["file_operations"] = operations
            print(f"Interrupting {operations} operations", flush=True)
            for number, _ in enumerate(pool.map(stop, range(1, operations + 1)), 1):
                report["stops_verified"] = number
                if number % 25 == 0 or number == operations:
                    print(f"Verified {number}/{operations} stops", flush=True)
        if args.kills:
            print(f"Starting {args.kills} random process kills", flush=True)
            report["acknowledged_writes"] = sum(pool.map(lane, range(min(args.kills, args.jobs))))
            report["kills_verified"] = args.kills


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path, help="Staged game binary under Binaries/Win64, or UnrealEditor-Cmd.exe")
    parser.add_argument("--project", type=Path, help="ESQLProbe.uproject for editor runs")
    parser.add_argument("--jobs", type=int, default=1, choices=range(1, 9))
    parser.add_argument("--kills", type=int, default=150)
    parser.add_argument("--skip-stops", action="store_true", help="Run the random kills only")
    parser.add_argument("--seed", type=int, default=12345)
    parser.add_argument("--report", type=Path, required=True, help="A new JSON file")
    args = parser.parse_args()
    args.executable = args.executable.resolve(strict=True)
    if args.project:
        args.project = args.project.resolve(strict=True)
        require(args.project.name == "ESQLProbe.uproject" and args.executable.name.lower() == "unrealeditor-cmd.exe",
                "Use UnrealEditor-Cmd.exe with the ESQLProbe.uproject test host")
    else:
        require(args.executable.name in ("ESQLProbe-Win64-Shipping.exe", "ESQLProbe.exe")
                and args.executable.parent.name == "Win64", "Use the actual game executable under Binaries/Win64")
    require(args.kills >= 0 and (args.kills or not args.skip_stops), "No crash trials requested")
    require(not args.report.exists(), "Use a new report file")
    report = dict(passed=False, executable=args.executable.name, kills_requested=args.kills,
                  seed=args.seed, jobs=args.jobs, kills_verified=0, stops_verified=0, sqlite=sqlite3.sqlite_version)
    with args.executable.open("rb") as binary:
        report["executable_sha256"] = hashlib.file_digest(binary, "sha256").hexdigest()
    began = time.monotonic()
    try:
        with tempfile.TemporaryDirectory(prefix="esql-crash-") as temp:
            exercise(args, Path(temp).resolve(), report)
        report["passed"] = True
    except Exception as exc:
        report["failure"] = str(exc)
        raise
    finally:
        report["seconds"] = round(time.monotonic() - began, 3)
        with args.report.open("x", encoding="utf-8") as output:
            json.dump(report, output, indent=2)
        print(json.dumps(report), flush=True)


if __name__ == "__main__":
    main()
