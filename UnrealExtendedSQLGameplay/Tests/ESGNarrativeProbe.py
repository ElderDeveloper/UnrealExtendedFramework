"""Interrupt a live guest service after the ticket office commits. Verify recovery and quest credit."""

import argparse
from contextlib import closing
import json
from pathlib import Path
import socket
import sqlite3
import subprocess
import time
import uuid

from ESGNetProbe import launch


def issue(path, request):
    if request != dict(operation="ticket", player="alice", dispatch="crossing", fare=5):
        raise RuntimeError(f"Wrong service request {request}")
    with closing(sqlite3.connect(path)) as db, db:
        db.execute("""CREATE TABLE tickets(dispatch TEXT PRIMARY KEY, player TEXT NOT NULL,
                    fare INTEGER NOT NULL, receipt TEXT UNIQUE NOT NULL)""")
        db.execute("INSERT INTO tickets VALUES(:dispatch,:player,:fare,'seat_one')", request)


def lookup(path):
    with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
        db.row_factory = sqlite3.Row
        rows = db.execute("SELECT dispatch,player,fare,receipt FROM tickets").fetchall()
    if len(rows) != 1:
        raise RuntimeError("The external office did not issue exactly one ticket")
    return dict(rows[0])


def check_world(path, saved, request, recovered):
    """Use a separate read-only connection after each abrupt process exit."""
    with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
        revision, = db.execute("SELECT revision FROM rule_scope WHERE scope='voyage'").fetchone()
        rows = db.execute("SELECT issuer,request,input,outcome FROM rule_receipt WHERE scope='voyage'")
        receipts = sorted((json.loads(outcome)["revision"], actor, key, body, json.loads(outcome))
                          for actor, key, body, outcome in rows)
        events = [(key, json.loads(value)) for key, value in db.execute(
            "SELECT event,payload FROM rule_event WHERE scope='voyage' ORDER BY seq")]
        records = {(module, family, key): json.loads(body)["v"] for module, family, key, body in db.execute(
            "SELECT module,family,entity,body FROM rule_record WHERE scope='voyage'")}
        gold, = db.execute("SELECT amount FROM rule_fact WHERE scope='voyage' AND owner='alice' AND fact='gold'").fetchone()

    expected = ["setup", "offer", "dialogue_choose", "dispatch"]
    if recovered:
        expected += ["rejoin", "settle", "observer", "paid", "dialogue_continue", "advance", "credit"]
    if revision != len(expected) or len(receipts) != revision:
        raise RuntimeError(f"Wrong number of commits. Revision {revision}, receipts {len(receipts)}")
    for index, (number, actor, key, body, answer) in enumerate(receipts, start=1):
        verb = expected[index - 1]
        if number != index or not answer["accepted"] or actor != ("bob" if verb == "observer" else "alice"):
            raise RuntimeError(f"Wrong actor, order or outcome at {verb}")
        if verb.startswith("dialogue_"):
            offered, encoded = body.split("/", 1)
            intent = json.loads(encoded)
            world = intent.pop("world", "")
            if (not key.startswith("guest_") or int(offered) != number - 1 or not world
                    or intent != dict(verb=verb, target="ferry", selection=0, version=1)):
                raise RuntimeError("Guest selected more than the offered action")
            if verb == "dialogue_choose" and (key.lower() != f"guest_{saved['epoch']}_{request}"
                                             or saved["revision"] != int(offered)):
                raise RuntimeError("Wrong saved guest choice")
        elif key != verb:
            raise RuntimeError(f"Expected {verb}, found {key}")

    # A finished talk leaves the open ones and keeps only its result.
    talk = records["dialogue", "finished" if recovered else "sessions", "ferry"]
    run = records["quests", "runs", "board"]
    if (talk["dispatch"] != "crossing" or talk["dispatches"] != {"crossing": 1}
            or talk["phase"] != ("closed" if recovered else "reconciling")
            or talk.get("receipt") != ("seat_one" if recovered else None) or gold != (14 if recovered else 19)):
        raise RuntimeError("Service dispatch, debit or settlement diverged")
    if run["status"] != ("done" if recovered else "active"):
        raise RuntimeError("The quest did not follow completion")
    if sum(key == "dialogue_option_selected" for key, _ in events) != 1:
        raise RuntimeError("Offer was not selected exactly once")
    for key in ["dialogue_completed", "quest_done"]:
        matches = [event for kind, event in events if kind == key]
        if len(matches) != int(recovered) or any(event["actor"] != "alice" for event in matches):
            raise RuntimeError(f"Wrong attribution or count for {key}")
    return dict(revision=revision, receipts=len(receipts), gold=gold, phase=talk["phase"],
                dispatches=len(talk["dispatches"]), quest=run["status"], events=len(events))


def read_json(path):
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (FileNotFoundError, PermissionError, json.JSONDecodeError):
        return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path)
    parser.add_argument("project", type=Path)
    parser.add_argument("root", type=Path, help="Fresh, disposable output directory")
    parser.add_argument("--mode", choices=("listen", "dedicated"), default="listen")
    parser.add_argument("--iris", choices=(0, 1), type=int, default=0)
    parser.add_argument("--timeout", type=int, default=240)
    args = parser.parse_args()
    editor = args.editor.resolve(strict=True)
    project = args.project.resolve(strict=True)
    root = args.root.resolve()
    root.mkdir(parents=True, exist_ok=False)
    net = root / "host/Saved/ESGNet"
    office = root / "office.db"
    request = uuid.uuid4().hex
    results = dict(passed=False, mode=args.mode, iris=bool(args.iris), request=request,
                   packet_loss_percent=5, packet_lag_ms=60)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    level = "/Engine/Maps/Entry?game=/Script/ESQLProbe.ESGProbeMode"
    host = [level + "?listen", "-game"] if args.mode == "listen" else [level, "-server"]
    common = ["-ESGNarrative", "-ExecCmds=t.MaxFPS 60"]
    host.extend([f"-port={port}", "-MULTIHOME=127.0.0.1", *common])
    guest = [f"127.0.0.1:{port}", "-game", f"-ESGRequest={request}", *common]
    children = {}
    until = time.monotonic() + args.timeout

    def wait(path, text=False):
        while time.monotonic() < until:
            for name, process in children.items():
                answer = read_json(root / name / "Saved/ESGNet/Result.json")
                if answer and not answer.get("passed"):
                    raise RuntimeError(f"{name} reported {answer}")
                if process.poll() is not None:
                    raise RuntimeError(f"{name} exited with {process.returncode}. See {root / name}")
            value = path.exists() if text else read_json(path)
            if value:
                return value
            time.sleep(.08)
        raise TimeoutError(f"Waiting for {path}")

    def stop():
        for process in children.values():
            if process.poll() is None:
                process.kill()
        for process in children.values():
            process.wait(timeout=30)
        children.clear()

    try:
        children["host"] = launch(editor, project, root / "host", host, args.iris)
        restart = [*children["host"].args, "-ESGRecoverTicket"]
        wait(net / "Ready.txt", text=True)
        children["first"] = launch(editor, project, root / "first", guest, args.iris)
        dispatch = wait(net / "Dispatched.json")
        saved = wait(root / "first/Saved/ESGNet/Intent.json")
        results["cut"] = dict(host=children["host"].pid, guest=children["first"].pid)
        issue(office, dispatch)
        stop()
        results["pending"] = check_world(net / "host.db", saved, request, False)
        results["office"] = lookup(office)
        (net / "Lookup.json").write_text(json.dumps(results["office"]), encoding="utf-8")
        (net / "Ready.txt").unlink()
        (net / "Dispatched.json").rename(net / "Original.json")
        (root / "host/Engine.log").rename(root / "host/BeforeCut.log")
        with (root / "host/Restart.log").open("wb") as log:
            children["host"] = subprocess.Popen(restart, cwd=editor.parent, creationflags=subprocess.CREATE_NO_WINDOW,
                                                stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
        wait(net / "Ready.txt", text=True)
        guest.extend(["-ESGRecoverTicket", f"-ESGSavedWorld={saved['world']}", f"-ESGSavedEpoch={saved['epoch']}"])
        children["guest"] = launch(editor, project, root / "guest", guest, args.iris)
        for name in ("guest", "host"):
            result = results[name] = wait(root / name / "Saved/ESGNet/Result.json")
            if (result["role"] != (args.mode if name == "host" else "guest") or result["iris"] != bool(args.iris)
                    or result["public_reason"] != "aboard" or result["calls"] != int(name == "host")):
                raise RuntimeError(f"Wrong transport or policy coverage for {name}")
        stop()
        if (net / "Dispatched.json").exists() or lookup(office) != results["office"]:
            raise RuntimeError("Recovery dispatched a second service request")
        results["settled"] = check_world(net / "host.db", saved, request, True)
        results["passed"] = True
        print(f"Passed {args.mode} with a forced service cut, one ticket, one debit and one quest credit.")
    finally:
        stop()
        (root / "Results.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
