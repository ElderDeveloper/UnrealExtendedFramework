"""Terminate a freight guest after a debit, reconnect and verify both authorities."""
import argparse
import json
import socket
import sqlite3
import time
from contextlib import closing
from pathlib import Path

from ESGNetProbe import launch


def verify(results):
    host = results["host"]
    initial, returned = results["lost"]["views"], results["guest"]["views"]
    if len(initial) != 1 or len(returned) != 2 or host["views"] != initial + returned:
        raise RuntimeError("Projected views differ from the two receiving processes")
    if not host["disconnected"] or host["connections"] != 2 or host["withdrawals"] != 1:
        raise RuntimeError("Reconnect failed to reuse the first withdrawal")
    if results["terminated_pid"] == results["guest_pid"]:
        raise RuntimeError("The client was not replaced")
    samples = host["sample_ms"]
    if (len(samples) != 3 or not samples[0] < samples[1] < samples[2] or
            samples[1] - samples[0] + 1 < results["offline_ms"]):
        raise RuntimeError("The host world clock stopped while the client was offline")
    if results.get("travel"):
        wanted = dict(checkpoint=2, balance=20, status="home")
        if ("return" in results["lost"] or host.get("return") != wanted or
                results["guest"].get("return") != wanted):
            raise RuntimeError("The receiver must see exactly one approved return confirmation")
    fields = {"agent", "generation", "revision", "token", "value", "start", "end", "segment", "position"}
    x = 0
    for index, row in enumerate(host["views"]):
        if set(row) != fields | ({"goal"} if index < 2 else set()):
            raise RuntimeError(f"Unsafe projection at sample {index}")
        if (row["agent"] != "train" or row["value"] != "travelling" or row["token"] != 2
                or row["segment"] != 1 or row["generation"] != 1 or row["revision"] != (2 if index == 2 else 1)
                or row["start"] != initial[0]["start"] or row["end"] != row["start"] + 120000):
            raise RuntimeError(f"Route changed across reconnect at sample {index}")
        point = row["position"]
        elapsed = samples[index] - row["start"]
        if (set(point) != {"x", "y", "z"} or not 0 <= elapsed < 120000 or point["x"] != 1200 * elapsed // 120000
                or point["x"] < x or (index == 1 and point["x"] == x) or point["y"] or point["z"]):
            raise RuntimeError(f"Invalid route sample {point}")
        x = point["x"]
        if index < 2 and row["goal"] != dict(x=1200, y=0, z=0):
            raise RuntimeError("Wrong member destination")


def audit(path):
    with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
        rows = db.execute("SELECT family,entity,body FROM rule_record WHERE scope='depot' AND module='simulation'")
        records = {(family, key): json.loads(body)["v"] for family, key, body in rows}
        balance = records["production", "tray"]
        # The receipts of a stream lie in pages of their own, so the row of the tray does not grow.
        receipts = {k: v for (family, key), page in records.items() if family == "receipts" and key.startswith("tray|")
                    for k, v in page.items()}
        grants = records["audience", "train"]
        if (balance["balance"] != 11 or balance["pending"] or not balance["closed"]
                or balance["applied"] != 2 or balance["admitted"] != 2 or balance["journal"]
                or set(receipts) != {"first", "delivery", "tail", "end"} or receipts["delivery"]["delivered"] != 4
                or records["credits", "crew"]["packages"] != 4):
            raise RuntimeError("Expected 4 delivered, 11 retained, no outstanding deposit")
        if grants["revision"] != 3 or grants["viewers"]:
            raise RuntimeError("Audience was not withdrawn")
        events = db.execute("SELECT payload FROM rule_event WHERE scope='depot' AND event='production_changed'")
        amounts = [json.loads(row[0])["delivered"] for row in events]
        if len(amounts) != 4 or sum(amounts) != 4:
            raise RuntimeError("Unexpected number of committed withdrawals")
        receipts, = db.execute("SELECT count(*) FROM rule_receipt WHERE scope='depot' AND issuer='crew' "
                               "AND request='withdraw'").fetchone()
        if receipts != 1:
            raise RuntimeError("Withdrawal receipt missing")
        return dict(delivered=4, retained=11, access_revision=3, withdrawals=receipts)


def transfer_rows(path, scope):
    with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
        if db.execute("PRAGMA quick_check").fetchall() != [("ok",)]:
            raise RuntimeError(f"Damaged {scope} profile")
        facts = dict(db.execute("SELECT fact,amount FROM rule_fact WHERE scope=? AND owner='crew'", (scope,)))
        receipts = {key: json.loads(body) for key, body in db.execute(
            "SELECT request,outcome FROM rule_receipt WHERE scope=? AND issuer='crew'", (scope,))}
        records = {(module, family, key): json.loads(body)["v"] for module, family, key, body in db.execute(
            "SELECT module,family,entity,body FROM rule_record WHERE scope=? AND entity<>''", (scope,))}
        return facts, receipts, records


def audit_transfer(net):
    local, origin, kept = transfer_rows(net / "home.db", "home")
    remote, destination, visited = transfer_rows(net / "host.db", "harbor")
    if (local != dict(wallet=20, sea=1, pack=1, position=73, gem=1, shore=1, space=0)
            or remote != dict(wallet=15, power=0, quest=2, shop=3, exported=5, occupied_pack=0)):
        raise RuntimeError(f"Home and visit state diverged. {local}, {remote}")

    def check(outcomes, accepted, refused):
        if set(outcomes) != set(accepted) | set(refused):
            raise RuntimeError(f"Unexpected keys {sorted(outcomes)}")
        for key, row in outcomes.items():
            if row["accepted"] != (key in accepted) or row["reason"] != refused.get(key, ""):
                raise RuntimeError(f"Unexpected receipt {key}")

    check(origin, {"seed", "depart", "space", "return", "balance"},
          {"old": "stale_checkpoint", "blocked": "insufficient"})
    check(destination, {"occupy", "local", "admit", "pay", "void", "export"},
          {"collision": "invalid_projection", "duplicate": "duplicate_login", "stale": "stale_writer"})
    active = visited["rules", "transfers", "pilot"]
    returned = kept["rules", "transfers", "pilot"]
    paid = visited["scenarios", "stakes", "race"]
    claim = kept["rules", "transfer_claims", "pilot/race"]
    # Home notes the time as well, so that the claim can leave with the cleaning one day.
    if not isinstance(claim.pop("settled_at", None), int):
        raise RuntimeError("The refund has no time")
    projected = json.loads(json.loads(destination["export"]["output"])["payload"])
    if (active["status"] != "fenced" or returned["status"] != "home" or returned["checkpoint"] != 2
            or active["records"] != projected or returned["records"] != projected or projected["refund"] != claim
            or projected["pocket"]["revision"] != 7 or projected["gem"]["refs"] != ["pocket"]
            or active["source_revision"] != origin["depart"]["revision"]
            or returned["source_revision"] != destination["export"]["revision"]
            or origin["blocked"]["revision"] >= origin["return"]["revision"]
            or paid["state"] != "refunded" or not paid["delivered"] or paid["claim"] != 5
            or paid["debit"] != claim["payment"] or paid["stake"] != claim["claim"]
            or claim["data"]["amount"] != paid["amount"] or claim["owner"] != "pilot"):
        raise RuntimeError("The transfer, stake and refund records do not reconcile")
    return dict(checkpoint=returned["checkpoint"], wallet=local["wallet"], stake=paid["amount"],
                refund=claim["data"]["amount"], home_receipts=len(origin), host_receipts=len(destination),
                withheld=origin["blocked"]["reason"], released_at=origin["return"]["revision"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path)
    parser.add_argument("project", type=Path)
    parser.add_argument("root", type=Path)
    parser.add_argument("--mode", choices=("listen", "dedicated"), default="listen")
    parser.add_argument("--iris", type=int, choices=(0, 1), default=0)
    parser.add_argument("--timeout", type=int, default=180)
    parser.add_argument("--travel", action="store_true", help="Include a two-file live character visit with Scenarios")
    parser.add_argument("--fps", type=int, choices=(15, 30, 60, 120), default=60)
    args = parser.parse_args()
    editor, project = args.editor.resolve(strict=True), args.project.resolve(strict=True)
    root = args.root.resolve()
    root.mkdir(parents=True, exist_ok=False)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as endpoint:
        endpoint.bind(("127.0.0.1", 0))
        port = endpoint.getsockname()[1]
    level = "/Engine/Maps/Entry?game=/Script/ESQLProbe.ESGProbeMode"
    host = [level + "?listen", "-game"] if args.mode == "listen" else [level, "-server"]
    host.extend([f"-port={port}", "-MULTIHOME=127.0.0.1"])
    guest = [f"127.0.0.1:{port}", "-game"]
    flags = ["-ESGWorldProbe", "-ESGReconnect", f"-ExecCmds=t.MaxFPS {args.fps}"]
    if args.travel:
        flags.append("-ESGTravel")
    net = root / "host/Saved/ESGNet"
    results = dict(passed=False, mode=args.mode, iris=bool(args.iris), port=port, fps_cap=args.fps,
                   packet_loss_percent=5, packet_lag_ms=60, travel=args.travel)
    processes = {}

    def start(name, options):
        processes[name] = launch(editor, project, root / name, options + flags, args.iris)
        return time.monotonic() + args.timeout

    def stop(name):
        child = processes.pop(name)
        if child.poll() is None:
            child.terminate()
        child.wait(timeout=30)
        return child.pid

    try:
        offline_since = None
        deadline = start("host", host)
        while True:
            for name, child in processes.items():
                folder = root / name
                if child.poll() is not None:
                    raise RuntimeError(f"Unexpected {name} exit. Inspect {folder / 'Engine.log'}")
                if name in results:
                    continue
                directory = folder / "Saved/ESGNet"
                report = directory / "Result.json"
                if name == "lost" and not report.is_file():
                    report = directory / "Waiting.json"
                try:
                    data = json.loads(report.read_bytes())
                except (OSError, UnicodeError, json.JSONDecodeError):
                    continue
                if (data.get("passed") is not True or data.get("iris") is not results["iris"]
                        or data["role"] != (args.mode if name == "host" else "guest")):
                    raise RuntimeError(f"{name} verification failed. {data}")
                results[name] = data
            if "host" in results and "guest" in results:
                break
            if "lost" not in results and "lost" not in processes and (net / "Ready.txt").is_file():
                deadline = start("lost", [*guest, "-ESGLostGuest"])
            if "lost" in processes and "lost" in results and (net / "Committed.txt").is_file():
                offline_since = time.monotonic()
                results["terminated_pid"] = stop("lost")
                deadline = time.monotonic() + args.timeout
            if "terminated_pid" in results and "guest" not in processes and (net / "Logout.txt").is_file():
                results["offline_ms"] = int((time.monotonic() - offline_since) * 1000)
                deadline = start("guest", guest)
                results["guest_pid"] = processes["guest"].pid
            if time.monotonic() > deadline:
                raise TimeoutError(f"Missing login, delivery or revocation. Inspect Engine.log under {root}")
            time.sleep(.2)
        verify(results)
        stop("host")
        results["durable"] = audit(net / "host.db")
        if args.travel:
            results["transfer"] = audit_transfer(net)
            print("Approved return to the home profile after replay. Paid 5 once and refunded 5 once.")
        results["passed"] = True
        print(f"Passed {args.mode} Iris {args.iris}. Reconnected freight crew, 4 delivered, 11 retained.")
    finally:
        for name in list(processes):
            stop(name)
        (root / "Results.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
