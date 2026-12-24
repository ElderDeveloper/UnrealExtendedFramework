"""Exercise the actual UE listen server, four clients, a late join, ownership, disconnect and crash recovery."""
import argparse
import hashlib
import json
from pathlib import Path
import random
import shutil
import sqlite3
import time

from NetworkProbe import free_port, launch, require


def read(path):
    try:
        return path.read_text(encoding="utf-8").strip()
    except OSError:
        return ""


def expected(seed, step):
    total = 0
    for i in range(1, step + 1):
        bits = ((seed ^ (i * 2654435761)) * 1664525 + 1013904223) & 0xffffffff
        total += (bits >> 12) % 99 + 1
    return f"{step}|p{step % 4 + 1}|{total}"


def verify_save(server, target, seed, first, last):
    # The process has exited. Keep its original WAL untouched for UE to recover on restart.
    target.mkdir()
    for name in ("Soak.db", "Soak.db-wal"):
        file = server / "Saved" / name
        if file.exists():
            shutil.copyfile(file, target / name)
    db = sqlite3.connect((target / "Soak.db").as_uri() + "?mode=rw", uri=True)
    try:
        require(db.execute("pragma integrity_check").fetchall() == [("ok",)], "Integrity failed")
        step, owner, total = db.execute("select step,holder,total from relay where id=1").fetchone()
        require(first <= step <= last, "Reopened state lost an acknowledged command or advanced too far")
        require(db.execute("select owner from badge").fetchall() == [(owner,)], "Split owner update")
        state = expected(seed, step)
        require(state == f"{step}|{owner}|{total}", "Random command stream diverged")
        return step, state
    finally:
        db.close()


def cycle(args, folder, seed, count, kill_at, previous=None):
    # Each handle is owned by this call. Never search for or stop another engine process.
    case = dict(mode="listen", port=free_port(), iris=False,
                extra_flags=["-ESQLSoak", f"-SoakSeed={seed}", f"-SoakCount={count}", "-ExecCmds=t.MaxFPS 30"])
    children = {}
    host = folder / "host"
    clients = [folder / f"guest_{i}" for i in range(1, 5)]
    marker = Path("Saved/ESQLNet")
    initial = previous[1] if previous else 0
    if previous:
        (host / "Saved").mkdir(parents=True)
        for suffix in ("", "-wal"):
            file = previous[0] / "Saved" / ("Soak.db" + suffix)
            if file.exists():
                shutil.copyfile(file, host / "Saved" / file.name)

    def wait(predicate, reason, dropping=False):
        deadline = time.monotonic() + args.timeout
        while time.monotonic() < deadline:
            for path, child in children.items():
                if dropping and path == clients[-1]:
                    continue
                failure = read(path / marker / "Failure.txt")
                require(not failure, f"{path.name} reported {failure}")
                require(child.poll() is None, f"{path.name} exited unexpectedly")
            value = predicate()
            if value:
                return value
            time.sleep(0.08)
        raise TimeoutError(reason)

    def confirmed(step):
        return read(host / marker / f"State-{step}.txt") == expected(seed, step)

    try:
        children[host] = launch(args, host, case, True)
        wait(lambda: read(host / marker / "Initial.txt") == expected(seed, initial), "Host did not recover")
        for path in clients[:3]:
            children[path] = launch(args, path, case, False)
        wait(lambda: confirmed(initial + 1), "No three-player revision")
        children[clients[-1]] = launch(args, clients[-1], case, False)
        step = initial + (kill_at or count)
        wait(lambda: confirmed(step), "Late join or replication failed")
        if kill_at:
            # Kill during normal play, with the writer and connection owners still live.
            children[host].kill()
        else:
            state = expected(seed, step)
            def caught_up():
                states = [read(p / marker / f"State-{step}.txt") for p in clients]
                if sorted(states) != sorted([state + "|0"] * 3 + [state + "|1"]):
                    return False
                return confirmed(step)
            wait(caught_up, "Guest projection, ownership or logical state differs")
            (host / marker / "Disconnect.txt").write_text("drop", encoding="ascii")
            wait(lambda: read(host / marker / "Finished.txt") == state, "Lost connection not observed", True)
            children[host].kill()
    finally:
        for process in children.values():
            if process.poll() is None:
                process.terminate()
        for process in children.values():
            process.wait(timeout=60)
    actual, state = verify_save(host, folder / "Reopen", seed, step, initial + count)
    digest = hashlib.sha256(state.encode("ascii")).hexdigest()
    return host, actual, digest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path)
    parser.add_argument("project", type=Path)
    parser.add_argument("root", type=Path)
    parser.add_argument("--seed", type=int, default=71023)
    parser.add_argument("--timeout", type=int, default=600)
    parser.add_argument("--overnight", action="store_true", help="Require at least eight hours")
    args = parser.parse_args()
    args.editor = args.editor.resolve(strict=True)
    args.project = args.project.resolve(strict=True)
    args.root = args.root.resolve()
    args.root.mkdir(parents=True)
    began = time.monotonic()
    rng = random.Random(args.seed)
    report = dict(seed=args.seed, overnight=False, passed=False, rounds=[])
    try:
        while True:
            seed = rng.randrange(1, 2**31)
            count = rng.randrange(200, 1501) if args.overnight else 32
            kill_at = rng.randrange(4, count - 3)
            folder = args.root / str(len(report["rounds"]))
            record = dict(seed=seed, commands=count, kill_at=kill_at)
            report["rounds"].append(record)
            print(f"Playing {folder.name} with {record}", flush=True)
            prior = cycle(args, folder / "Kill", seed, count, kill_at)
            record.update(recovered=prior[1], first_digest=prior[2])
            print(f"Recovering from step {prior[1]}", flush=True)
            _, final, digest = cycle(args, folder / "Recover", seed, count, 0, prior)
            record.update(final=final, common_digest=digest, guests=4, late_join=True, owner_change=True,
                          disconnected=True, server_kills=2, verified_reopen=True)
            report["elapsed_seconds"] = round(time.monotonic() - began, 3)
            report["overnight"] = args.overnight and time.monotonic() - began >= 8 * 3600
            if not args.overnight or report["overnight"]:
                report["passed"] = True
                break
            (args.root / "Results.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    except BaseException as exc:
        report["failure"] = str(exc) or type(exc).__name__
        raise
    finally:
        (args.root / "Results.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
