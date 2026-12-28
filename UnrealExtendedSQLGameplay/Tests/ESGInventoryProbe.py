"""Run the two-guest controller race, then audit the closed durable host independently."""
import argparse
from contextlib import closing
import json
from pathlib import Path
import re
import socket
import sqlite3
import time

from ESGNetProbe import launch


def need(condition, message):
    if not condition:
        raise RuntimeError(message)


def step(action, **args):
    return dict(do=action, **args)


def content(private):
    if not private:
        return ("parcel_box", "test_latch",
                dict(item="brass_key", weight=0, max_stack=1),
                dict(item="sample", weight=0.25, max_stack=10))
    # Read only the authored source files, never a project's save. The private
    # comparison maps its placed chest, actual recipe material, a one-use key
    # and press verb onto the same test-controlled state machine as the public run.
    with closing(sqlite3.connect(":memory:")) as db:
        db.set_authorizer(lambda op, *_: sqlite3.SQLITE_DENY if op in
                          (sqlite3.SQLITE_ATTACH, sqlite3.SQLITE_DETACH, sqlite3.SQLITE_PRAGMA) else sqlite3.SQLITE_OK)
        for name in ("item_def", "world_object_kind"):
            db.executescript((private / name / (name + ".sql")).read_text(encoding="utf-8-sig"))
        chest, traits = db.execute("""SELECT item_def_id,traits_json FROM item_def
            WHERE item_type='Furniture' AND json_extract(traits_json,'$.Placeable.actorClass') LIKE '%Chest%'
            AND json_type(traits_json,'$.Recipe.ingredients')='array' ORDER BY item_def_id""").fetchone()
        ingredients = json.loads(traits)["Recipe"]["ingredients"]
        part = next(v["itemDefId"]["value"] for v in ingredients if v["quantity"] == 2 and v["bConsumed"])
        key = db.execute("""SELECT item_def_id FROM item_def WHERE item_type='QuestItem' AND max_stack=1
            AND item_def_id GLOB 'key_*' ORDER BY length(item_def_id),item_def_id""").fetchone()[0]
        verbs, = db.execute("""SELECT verbs_json FROM world_object_kind
            WHERE json_extract(binds_json,'$.place_kind')='door' AND reach_m>0 ORDER BY kind_id""").fetchone()
        door = next(v["verb"] for v in json.loads(verbs) if v["class"] == "press")
        def definition(name):
            weight, cap = db.execute("SELECT weight,max_stack FROM item_def WHERE item_def_id=?", (name,)).fetchone()
            return dict(item=name, weight=weight, max_stack=cap)
        need(all(re.fullmatch("[a-z][a-z_0-9]{0,63}", n) for n in (chest, door, key, part)), "Bad catalog IDs")
        need(definition(part)["max_stack"] >= 2, "The selected material can no longer stack")
        return chest, door, definition(key), definition(part)


def fixture(private=None):
    chest, door, fee, product = content(private)
    key, ore = fee["item"], product["item"]
    def leaf(name):
        return step("interaction_register", object=name, state="locked",
                    verbs={door: dict(state="locked", hold=20, ttl=100, costs={"both": 1})})
    def press(side, activation, binding=1):
        return step("interaction_input", object=side, generation=1, binding=binding, revision=1,
                    activation=activation, edge="press", hold=door, verified=True)
    leaves = dict(
        register=step([step("interaction_resource", resource="both", capacity=1), leaf("left"), leaf("right")]),
        hold=press("left", "keeper_left"), opposite=press("right", "blocked"), agent=press("right", "worker"),
        lost=step("interaction_disconnect", attempt="keeper_left", fence=1),
        replace=step("interaction_rebind", object="left", generation=1, revision=1, binding=1),
        next=press("right", "successor"),
        late=step("interaction_input", activation="keeper_left", edge="release", verified=True),
        check=press("left", "replacement", 2),
        cancel=step("interaction_disconnect", attempt="successor", fence=2))
    def bag(name, owner, shared=False):
        return step("item_container_add", container=name, owner=owner, slots=1, shared=shared)
    def access(generation):
        return {"access": {"store": generation}, "verified": True}
    def unlock():
        return step("item_open", container="store", verified=True, ttl=100)
    def close(generation):
        return step("item_close", container="store", generation=generation)
    def transfer(role, state, bag_id):
        return dict(role=role, state=state, next="empty", actions=[
            step("item_move", stack="lot", to=bag_id, **{"from": "store"}, **access(2)), close(2)])
    verbs = dict(
        service=dict(role="worker", state="locked", hold=50),
        unlock=dict(role="owner", state="locked", next="unlocked", actions=[
            step("item_take", item=key, **{"from": "keyring"}), unlock()]),
        break_lock=dict(role="raider", state="locked", next="broken", actions=[unlock(),
            step("item_take", item=ore, count=1, **{"from": "store"}, **access(2))]),
        left=transfer("owner", "unlocked", "left_bag"), right=transfer("raider", "broken", "right_bag"),
        restock=dict(role="worker", state="empty", next="locked", restock=True, actions=[unlock(),
            step("item_move", stack="refill", to="store", **{"from": "stockroom"}, **access(3)), close(3)]),
        private_action=dict(state="locked", hidden=True))
    stock = step([
        step("item_define", **fee), step("item_define", **product),
        bag("keyring", "alice"), bag("left_bag", "alice"), bag("right_bag", "bob"),
        bag("stockroom", "keeper"), bag("store", "keeper", True),
        step("item_give", item=key, stack="payment", to="keyring"),
        step("item_give", item=ore, stack="refill", count=2, to="stockroom"), unlock(),
        step("item_give", item=ore, stack="lot", count=2, to="store", **access(1)), close(1),
        step("interaction_register", object=chest, state="locked",
             audience=dict(alice="owner", bob="raider", keeper="worker"), verbs=verbs),
        step("interaction_delegate", object=chest, generation=1, revision=1, principal="keeper",
             performer="porter", assignment="shift", version=0)])
    return dict(door=leaves, stock=stock, object=chest, item=ore, key=key)


def audit(path, data, results):
    """Read the actual world after the host exits. Derive the expected views from durable outcomes."""
    host = results["host"]
    need(host["connections"] == 3 and host["recovered"] == 6, "Disconnect or retry missed")
    for n in range(2):
        client = results[f"seat{n}"]
        need(client["seat"] == n and len(client["views"]) == 24, "Incomplete guest stream")
    winners = []
    with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
        need(db.execute("PRAGMA integrity_check").fetchall() == [("ok",)], "World integrity")
        def rows(scope, module, family):
            return {k: json.loads(v)["v"] for k, v in db.execute(
                "SELECT entity,body FROM rule_record WHERE scope=? AND module=? AND family=?", (scope, module, family))}
        def replies(scope):
            return {(who, key): json.loads(body) for who, key, body in db.execute(
                "SELECT issuer,request,outcome FROM rule_receipt WHERE scope=?", (scope,))}
        def idle(scope):
            # A use has a row of its own only while it is open. Its places and its key belong to that row.
            need(rows(scope, "interactions", "attempts") == {}, "Leaked lease")
        def outcomes(scope):
            return {v["attempt"]: v for own in rows(scope, "interactions", "outcomes").values() for v in own["last"]}
        idle("leaves")
        actions = replies("leaves")
        need(actions["alice", "late"]["reason"] == "closed_input" and
             actions["keeper", "check"]["reason"] == "resource_busy", "Late release altered the successor")
        doors = rows("leaves", "interactions", "instances")
        need(doors["left"]["binding"] == 2 and doors["right"]["binding"] == 1, "Door replacement")
        attempts = outcomes("leaves")
        need(set(attempts) == {"keeper_left", "successor"} and attempts["keeper_left"]["fence"] == 1 and
             attempts["successor"]["fence"] == 2, "Door claim generation")
        for i in range(6):
            scope = f"inventory_{i}"
            actions = replies(scope)
            won = [actor for actor in ("alice", "bob", "keeper") if actions[actor, "open"]["accepted"]]
            need(len(won) == 1 and won[0] != "keeper", "There must be one legal opener")
            winner = won[0]
            winners.append(winner)
            broken = winner == "bob"
            disposition = "broken" if broken else "unlocked"
            need(json.loads(actions[winner, "open"]["output"])["result"] == disposition and
                 actions[winner, "old_take"]["reason"] == "stale_offer", "Replay or stale transfer")
            need(actions[winner, "stock"]["accepted"] and
                 actions["alice" if broken else "bob", "stock"]["reason"] == "access_expired" and
                 all(actions[v, "stale_stock"]["reason"] == "access_expired" for v in ("alice", "bob")),
                 "Unauthorized item copy")
            idle(scope)
            obj = rows(scope, "interactions", "instances")[data["object"]]
            need((obj["cycle"], obj["revision"], obj["state"]) == (2, 4, "locked"), "Incorrect restock")
            attempts = outcomes(scope)
            need(set(attempts) == {"open", "take", "refill"} and
                 all(a["status"] == "committed" for a in attempts.values()), "Orphaned attempt")
            events = [json.loads(v) for v, in db.execute(
                "SELECT payload FROM rule_event WHERE scope=? AND event='object_used' ORDER BY seq", (scope,))]
            need([(e["holder"], e["verb"]) for e in events] == [
                (winner, "break_lock" if broken else "unlock"), (winner, "right" if broken else "left"),
                ("keeper", "restock")] and events[-1]["performer"] == "porter", "Duplicated or wrong actor event")
            stacks = rows(scope, "items", "stacks")
            expected = {"lot": (data["item"], "right_bag" if broken else "left_bag", 1 if broken else 2),
                        "refill": (data["item"], "store", 2)}
            if broken:
                expected["payment"] = (data["key"], "keyring", 1)
            need({k: (v["item"], v["container"], v["count"]) for k, v in stacks.items()} == expected,
                 "Payment or custody diverged")
            bags = rows(scope, "items", "containers")
            need(not bags["store"].get("access") and bags["left_bag"]["owner"] == "alice" and
                 bags["right_bag"]["owner"] == "bob" and bags["store"]["owner"] == "keeper", "Access or ownership")
            for n in range(2):
                held = n == int(broken)
                locked = "break_lock" if n else "unlock"
                expected = [dict(choice=locked, cycle=1),
                            dict(choice=("right" if n else "left") if held else "", cycle=1),
                            dict(choice="", cycle=1), dict(choice=locked, cycle=2)]
                if held:
                    expected[-1]["receipt"] = disposition
                need(results[f"seat{n}"]["views"][i*4:i*4+4] == expected, "Guest projection leak or omission")
    need(host["broken"] == winners.count("bob") and set(winners) == {"alice", "bob"}, "Both outcomes required")
    results["durable"] = dict(rounds=6, lost_replies=6, verified_guest_views=48, leases=0,
                               key_payments=winners.count("alice"), broken=winners.count("bob"), winners=winners)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path)
    parser.add_argument("project", type=Path)
    parser.add_argument("root", type=Path)
    parser.add_argument("--mode", choices=["listen", "dedicated"], default="listen")
    parser.add_argument("--iris", type=int, choices=[0, 1], default=0)
    parser.add_argument("--timeout", default=180, type=int)
    parser.add_argument("--private", type=Path, help="Map local authored SQL/Database rows onto the same fixture")
    args = parser.parse_args()
    editor, project = args.editor.resolve(strict=True), args.project.resolve(strict=True)
    data = fixture(args.private)
    root = args.root.resolve()
    root.mkdir(parents=True, exist_ok=False)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as endpoint:
        endpoint.bind(("127.0.0.1", 0))
        port = endpoint.getsockname()[1]
    level = "/Engine/Maps/Entry?game=/Script/ESQLProbe.ESGProbeMode"
    flags = [level + "?listen", "-game"] if args.mode == "listen" else [level, "-server"]
    common = ["-ESGInventory", "-ExecCmds=t.MaxFPS 30"]
    flags.extend([f"-port={port}", "-MULTIHOME=127.0.0.1", *common])
    net = root / "host/Saved/ESGNet"
    results = dict(passed=False, mode=args.mode, iris=bool(args.iris), private=bool(args.private),
                   packet_loss_percent=5, packet_lag_ms=60)
    processes = {}

    def guest(index, name):
        processes[name] = launch(editor, project, root / name, [f"127.0.0.1:{port}", "-game", *common,
                                                               f"-ESGSeat={index}"], args.iris)
    try:
        processes["host"] = launch(editor, project, root / "host", flags, args.iris)
        deadline = time.monotonic() + args.timeout
        while True:
            for name, process in processes.items():
                path = root / name / "Saved/ESGNet/Result.json"
                if name not in results and path.is_file():
                    try:
                        row = json.loads(path.read_bytes())
                    except (OSError, UnicodeError, json.JSONDecodeError):
                        continue
                    results[name] = row
                    need(row["passed"] and row["role"] == (args.mode if name == "host" else "guest")
                         and row["iris"] == bool(args.iris), f"{name} failed {row}")
                need(process.poll() is None, f"{name} exited unexpectedly. Inspect Engine.log")
            if all(name in results for name in ("host", "seat0", "seat1")):
                processes["host"].terminate()
                processes["host"].wait(timeout=30)
                audit(net / "host.db", data, results)
                results["passed"] = True
                print(json.dumps(results["durable"]))
                return
            if "seat1" not in processes and (net / "Ready.txt").is_file():
                (net / "Inventory.json").write_text(json.dumps(data, separators=(",", ":")), encoding="utf-8")
                guest(0, "lost")
                guest(1, "seat1")
            if "lost" in processes and (net / "Holding.txt").is_file():
                victim = processes.pop("lost")
                victim.terminate()
                victim.wait(timeout=30)
                results["terminated_pid"] = victim.pid
            if "seat0" not in processes and (net / "Recovered.txt").is_file():
                guest(0, "seat0")
            need(time.monotonic() < deadline, f"Timeout. Inspect Engine.log under {root}")
            time.sleep(.2)
    finally:
        for process in processes.values():
            if process.poll() is None:
                process.terminate()
        for process in processes.values():
            process.wait(timeout=30)
        (root / "Results.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
