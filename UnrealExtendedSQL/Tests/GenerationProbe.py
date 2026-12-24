"""Exercise a staged ESQLProbe executable with private, disposable user directories."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
import json
from pathlib import Path
import random
import sqlite3
import subprocess


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def run(exe, directory, *flags, expected=0):
    root = directory / "Saved" / "ESQLProbe"
    root.mkdir(parents=True, exist_ok=True)
    (root / "Generation.marker").touch()
    process = subprocess.run([str(exe), *flags, "-nullrhi", "-unattended", "-nosound", "-nop4",
                              "-NoSteam", "-NoAnalytics", "-NoCrashDialog", f"-UserDir={directory.as_posix()}"],
                             cwd=exe.parent, creationflags=subprocess.CREATE_NO_WINDOW, timeout=300)
    if process.returncode != expected:
        reasons = [(p.relative_to(root).as_posix(), p.read_text(encoding="utf-8-sig")) for p in root.rglob("*Failure.txt")]
        raise RuntimeError(f"{directory.name} {flags} exit {process.returncode}, expected {expected}. {reasons}")
    return root


def validate(path):
    with closing(sqlite3.connect(path.as_uri() + "?mode=ro&immutable=1", uri=True)) as db:
        require(db.execute("PRAGMA integrity_check").fetchall() == [("ok",)], f"Integrity {path}")
        require(not db.execute("PRAGMA foreign_key_check").fetchall(), f"References {path}")
        return db.execute("SELECT credits, x, revision FROM pilot, esql_meta").fetchall()


def audit_recovery(root, seed):
    """Check durable acknowledgments even when the stopped child could not write an outcome."""
    trace = (root / "error_0/Saved/ESQLProbe/Trace.txt").read_text().splitlines()
    # The host waits for each reply before these hooks. Fault ordinals start at one.
    purchase, suspend, publish = (trace.index(hook) + 1 for hook in
                                  ("suspend.begin", "suspend.end", "slot.published"))
    require(purchase < suspend < publish, "Unexpected barrier order")
    counts = Counter()
    for kind in ("error", "stop"):
        for index in range(1, len(trace) + 1):
            name = f"{kind}_{index}"
            case = root / "batch/Saved/ESQLProbe" / name / "Saved/ESQLProbe"
            saved = json.loads((case / "Verified.json").read_text(encoding="utf-8-sig"))
            require(saved["seed"] == seed, f"{name}: different seed")
            revision = saved["active_revision"]
            if index >= purchase:
                require(saved["credits"] == 65 and revision >= 1, f"{name}: lost acknowledged debit")
                counts["acknowledged_debits"] += 1
            if index >= suspend:
                require(saved["x"] == seed and revision >= 2, f"{name}: lost checkpointed position")
                counts["checkpointed_positions"] += 1
            if index >= publish:
                require(saved["generation"] == 3 and saved["revision"] == revision == 3,
                        f"{name}: did not reopen the published pair")
                counts["published_pairs"] += 1
            elif kind == "stop":
                require(saved["generation"] == 2 and saved["revision"] == 0,
                        f"{name}: exposed an unpublished generation")
                counts["stops_before_publication"] += 1
            if index < purchase and saved["credits"] == 100:
                counts["debits_not_applied"] += 1
    require(counts["debits_not_applied"] > 0, "No interrupted debit rolled back")
    return dict(counts)


def exercise(args, report):
    batch = args.root / "batch"
    cases = batch / "Saved" / "ESQLProbe"
    flags = ["-ESQLGeneration", f"-ESQLSeed={args.seed}"]

    def transfer(stop):
        directory = args.root / f"transfer_{stop}"
        run(args.exe, directory, f"-ESQLTransfer={stop}", expected=85)
        case = run(args.exe, directory, "-ESQLTransferVerify")
        info = json.loads((case / "Transfer.json").read_text(encoding="utf-8-sig"))
        require(info["passed"] and info["source"] == 65 and info["destination"] == 135, str(info))
        return info

    def trial(index, kill=False, corrupt=False):
        directory = (cases if index else args.root) / ("corrupt" if corrupt else f"{'stop' if kill else 'error'}_{index}")
        case = directory / "Saved" / "ESQLProbe"
        if not index:
            run(args.exe, directory, *flags, "-ESQLBoundary=0")
        trace = [] if kill else (case / "Trace.txt").read_text().splitlines()
        if index and not kill:
            require(trace[:index] == baseline[:index], f"Boundary changed at {index}: {trace}")
        previous = case / "slot" / Path((case / "Previous.txt").read_text()).name
        before = previous.read_bytes()
        require(validate(previous) == [(100, 0, 0)], f"Previous generation modified at {directory.name}")
        if corrupt:
            newest = max((case / "slot").glob("g*.db"))
            require(newest != previous, "Expected a newer generation")
            # Change a real SQL value while leaving the SQLite structure healthy.
            with closing(sqlite3.connect(newest)) as db:
                db.execute("UPDATE pilot SET credits=credits+1")
                db.commit()
            require(validate(newest)[0][0] == 66, "Damage fixture was ineffective")
        if not index:
            run(args.exe, directory, *flags, "-ESQLVerifySlot")
        verified = json.loads((case / "Verified.json").read_text(encoding="utf-8-sig"))
        require(verified["seed"] == args.seed and previous.read_bytes() == before, "Recovery changed predecessor")
        if corrupt:
            require(verified["generation"] == 2 and newest.exists(), "Failed to quarantine damaged generation")
        if not (index or corrupt):
            require(verified["generation"] == 3 and verified["credits"] == 65 and verified["x"] == args.seed,
                    f"Baseline mismatch {verified}")
        if verified["generation"] == 3:
            require(validate(max((case / "slot").glob("g*.db"))) == [(65, args.seed, 3)], "Unverified pair")
        reply = "killed" if kill else (case / "Outcome.txt").read_text()
        if not kill:
            purchase = reply.split()[0]
            if purchase == "ok":
                require(verified["credits"] == 65, "Lost acknowledged purchase")
            if purchase == "refused":
                require(verified["credits"] == 100, "Rolled-back purchase was applied")
        return trace, reply, verified

    report["transfers"] = [transfer(i) for i in range(4)]
    baseline, _, report["baseline"] = trial(0)
    report["boundaries"] = dict(Counter(baseline))
    require({"vfs.write", "vfs.sync", "slot.rename", "slot.delete", "suspend.begin", "suspend.end"} <= set(baseline),
            f"Incomplete operation trace {baseline}")
    report["corrupt"] = trial(0, corrupt=True)[2]
    order = list(range(1, len(baseline) + 1))
    random.Random(args.seed).shuffle(order)
    print(f"Exercising {2 * len(order)} cases across {len(baseline)} mutation boundaries", flush=True)
    for index in order:
        destination = cases / f"error_{index}" / "Saved" / "ESQLProbe"
        destination.mkdir(parents=True)
        (destination / "Generation.marker").touch()
    run(args.exe, batch, *flags, f"-ESQLBatch={len(order)}")
    fingerprints = {}
    for index in order:
        case = cases / f"error_{index}" / "Saved" / "ESQLProbe"
        trace = (case / "Trace.txt").read_text().splitlines()
        require(trace[:index] == baseline[:index], f"Error boundary changed at {index}. {(case / 'Reason.txt').read_text()} {trace}")
        fingerprints[case] = (case / "slot" / Path((case / "Previous.txt").read_text()).name).read_bytes()
    print("Every injected error reached its intended operation. Starting process exits.", flush=True)

    def stop(index):
        case = run(args.exe, cases / f"stop_{index}", *flags, f"-ESQLBoundary={index}", "-ESQLKill", expected=84)
        previous = case / "slot" / Path((case / "Previous.txt").read_text()).name
        return case, previous.read_bytes()

    with ThreadPoolExecutor(max_workers=args.workers) as pool:
        fingerprints.update(pool.map(stop, order))
    run(args.exe, batch, *flags, f"-ESQLBatch={len(order)}", "-ESQLVerifySlot")
    for case, previous in fingerprints.items():
        path = case / "slot" / Path((case / "Previous.txt").read_text()).name
        require(path.read_bytes() == previous, f"Reopening changed {path}")
    results = [trial(index, kill) for index in order for kill in (False, True)]
    report["errors_injected"] = len(baseline)
    report["forced_exits"] = len(baseline)
    report["reopened"] = len(results)
    report["exit_order"] = order
    report["outcomes"] = dict(Counter(reply for _, reply, _ in results))
    report["selected_generations"] = dict(Counter(verified["generation"] for _, _, verified in results))
    require(any("unknown" in reply for reply in report["outcomes"]), "No uncertain outcome exercised")
    require(any("refused" in reply for reply in report["outcomes"]), "No rejected operation exercised")
    report["barriers"] = audit_recovery(args.root, args.seed)
    report["passed"] = True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("root", type=Path)
    parser.add_argument("--seed", type=int, default=50217)
    parser.add_argument("--workers", type=int, choices=range(1, 5), default=2)
    args = parser.parse_args()
    args.exe = args.exe.resolve(strict=True)
    args.root = args.root.resolve()
    args.root.mkdir(parents=True, exist_ok=False)
    report = dict(seed=args.seed, passed=False)
    try:
        exercise(args, report)
    except Exception as exc:
        report["failure"] = str(exc)
        raise
    finally:
        (args.root / "Results.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
