"""Drive controller replay, mining actions, chest races, attribute publication or effect timers over isolated loopback."""
import argparse
from contextlib import closing
import json
from pathlib import Path
import socket
import sqlite3
import subprocess
import time
import uuid


def crew_of(db, scope, run):
    """Every admission of a run by its participant ID."""
    return {key.split("/", 1)[1]: json.loads(body)["v"] for key, body in db.execute(
        "SELECT entity,body FROM rule_record WHERE scope=? AND module='scenarios' AND family='members' "
        "AND entity>?||'/' AND entity<?||'0' ORDER BY entity", (scope, run, run))}


def launch(editor, project, directory, flags, iris):
    (directory / "Saved/ESGNet").mkdir(parents=True)
    command = [str(editor), *([str(project)] if project else []), *flags, "-ESGNetProbe", f"-UseIrisReplication={iris}",
               "-unattended", "-NoSplash", "-NoP4", "-NullRHI", "-NoSound", "-NoSteam",
               "-NoAnalytics", "-NoCrashDialog", "-ddc=InstalledNoZenLocalFallback",
               f"-UserDir={directory.as_posix()}", f"-abslog={directory.as_posix()}/Engine.log"]
    with (directory / "Startup.log").open("wb") as log:
        return subprocess.Popen(command, cwd=editor.parent, creationflags=subprocess.CREATE_NO_WINDOW,
                                stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)


def verify_chest(results, duration):
    host = results["host"]
    moves = host["moves"]
    if (not host["closed"] or not host["replayed"] or host["connections"] != 5
            or moves < 8 or moves % 2 or host["elapsed"] < duration
            or host["stale"] != (moves // 2) * 3 - 1 or host["copies"] != 4 * (moves + 1) - 2):
        raise RuntimeError(f"Chest coverage or arbitration mismatch. {host}")
    copies = 1  # The interrupted guest verified turn zero before submitting.
    for seat in range(5):
        data = results[f"guest{seat}"] if seat else host
        if data["seat"] != seat or data["moves"] != moves or data["bags"] != 1 or data["ore"] != 7:
            raise RuntimeError(f"Conservation mismatch. {data}")
        if not seat:
            continue
        expected = moves + 1 - {1: 1, 4: 2}.get(seat, 0)
        if data["copies"] != expected or data["closed"] != (seat == 4):
            raise RuntimeError(f"Unexpected guest view history. {data}")
        copies += data["copies"]
    if copies != host["copies"]:
        raise RuntimeError("Host and guest copy counts diverged")


def verify_chest_storage(path, results):
    """Independently check persisted ownership and every attempted move after the exclusive host exits."""
    moves = results["host"]["moves"]
    with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
        rows = db.execute("SELECT family,entity,body FROM rule_record WHERE scope='market' AND module='items'")
        records = {(family, key): json.loads(body)["v"] for family, key, body in rows}
        stacks = {key: data for (family, key), data in records.items() if family == "stacks"}
        if set(stacks) != {"satchel", "cargo"}:
            raise RuntimeError("Missing or extra stack identity after host restart")
        bag, ore = stacks["satchel"], stacks["cargo"]
        if ((bag["item"], bag["container"], bag["inner"], bag["count"], bag["revision"]) !=
                ("bag", "chest", "inside", 1, moves + 2)
                or (ore["item"], ore["container"], ore["count"]) != ("ore", "inside", 7)
                or records["containers", "inside"]["parent"] != "satchel"):
            raise RuntimeError("Stored contents, revision or custody diverged")
        revision, = db.execute("SELECT revision FROM rule_scope WHERE scope='market'").fetchone()
        if revision != moves + 9:  # Setup, four initial opens and two close/open pairs.
            raise RuntimeError("Unexpected extra or missing commit")
        entries = db.execute("SELECT issuer, request, outcome FROM rule_receipt WHERE scope='market'")
        receipts = {(issuer, request): json.loads(body) for issuer, request, body in entries}
        if receipts["guest_4", "closed"]["reason"] != "access_expired":
            raise RuntimeError("Stale permission was not denied")
        expected = 0
        for turn in range(moves):
            owner = 1 + turn // 2 % 4
            contenders = (owner,) if turn % 2 else range(1, 4 if turn == 2 else 5)
            for seat in contenders:
                receipt = receipts[f"guest_{seat}", f"move_{turn}"]
                expected += 1
                if receipt["accepted"] != (owner == seat) or receipt["reason"] != ("" if owner == seat else "stale_revision"):
                    raise RuntimeError(f"Unaccounted disposition at turn {turn} for seat {seat}")
        if len(receipts) != expected + 10:  # Nine setup/lease commits plus the stale access check.
            raise RuntimeError("Unexpected number of stored receipts")
        results["durable"] = dict(revision=revision, receipts=len(receipts), bags=1, ore=7, location="chest")


def verify_attribute_views(results):
    """Independently reconstruct the permitted rows and delivered changes for all three guest lifetimes."""
    host = results["host"]
    if (host["connections"] != 3 or not host["disconnected"] or host["phase"] != 18 or
            host["seat"] != 0 or host["revision"] != 18 or len(host["batches"]) != 9):
        raise RuntimeError(f"Missing arena coverage. {host}")
    for batch, sample in enumerate(host["batches"]):
        if (sample["batch"] != batch or sample["watch_reads"] != 1 or
                min(sample["read_steps"], sample["write_steps"], sample["watch_steps"]) <= 0 or
                min(sample["scope_publish_us"], sample["watch_worker_us"], sample["watch_callback_us"]) < 0 or
                not 0 < sample["commit_ms"] <= sample["view_ms"] <= sample["ack_ms"]):
            raise RuntimeError(f"Incomplete publication timing. {sample}")
    totals = dict(rows=0, tombstones=0, events=0, refused=0, explained=0)
    for name, seat, first, last in [("lost", 1, 0, 10), ("observer", 2, 0, 18), ("guest", 1, 11, 18)]:
        data = results[name]
        if (not data["passed"] or data["role"] != "guest" or data["iris"] is not results["iris"] or
                data["seat"] != seat or data["phase"] != last or data["bindings"] != 1 + (name == "lost")):
            raise RuntimeError(f"Unexpected recipient or identity changes. {data}")
        hp = [100] * 300
        previous = {}
        expected = dict.fromkeys(totals, 0)
        wave = 0
        for phase in range(last + 1):
            if phase in (1, 2, 3, 8, 9, 10, 13, 14, 15):
                for i in range(wave % 3, 300, 3):
                    hp[i] -= 1
                wave += 1
            elif phase == 16:
                hp[1] = 67
            elif phase == 18:
                hp[1] = 0
            if phase < first:
                continue
            owner = (0 if phase < 4 else 1) if seat == 1 else None
            nearby = phase != 5 if seat == 1 else phase >= 5
            approved = set(range(300)) if nearby else {299}
            if 7 <= phase < 12:
                approved.difference_update({0, 1} - {owner})
            if phase == 16:
                approved.remove(1)  # New generation is still unapproved.
            current = {i: (hp[i], i == owner) for i in approved}
            expected["tombstones"] += len(previous.keys() - approved)
            expected["rows"] += sum(previous.get(i) != current.get(i) for i in previous.keys() | approved)
            expected["events"] += sum(previous[i][0] != current[i][0] for i in previous.keys() & approved)
            expected["explained"] += seat == 1 and phase in (0, 17)
            expected["refused"] += phase in (4, 5, 7, 11)
            previous = current
        if data["owners"] != len(previous) or data["health"] != sum(row[0] for row in previous.values()):
            raise RuntimeError(f"Guest health diverged. {data}")
        for field, count in expected.items():
            if data[field] != count:
                raise RuntimeError(f"{name} expected {count} {field}, saw {data[field]}")
            totals[field] += count
    if any(host[field] != count for field, count in totals.items()):
        raise RuntimeError(f"Host publication totals diverged from {totals}")


def verify_attribute_storage(path, results):
    """Check reopened authority records, private outcomes and the retained tail of ordered events."""
    with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
        revision, = db.execute("SELECT revision FROM rule_scope WHERE scope='arena'").fetchone()
        owners = dict(db.execute("SELECT owner,generation FROM attribute_owner WHERE scope='arena'"))
        records = db.execute("SELECT owner,field,amount FROM attribute_value WHERE scope='arena'")
        values = {(owner, field): amount for owner, field, amount in records}
        if revision != results["host"]["revision"] or len(owners) != 300 or len(values) != 900:
            raise RuntimeError("Missing owners, unexpected field count or unexpected commit")
        for i in range(300):
            owner = f"wolf_{i}"
            if (owners[owner] != (301 if i == 1 else i + 1) or
                    values[owner, "health"] != (0 if i == 1 else 97) or
                    values[owner, "focus"] != (15 if i == 1 else 40 + i) or
                    values[owner, "private"] != (790 if i == 0 else 777)):
                raise RuntimeError(f"Unexpected stored values for owner {i}")
        entries = db.execute("SELECT issuer,request,outcome FROM rule_receipt WHERE scope='arena'")
        receipts = {(issuer, request): json.loads(body) for issuer, request, body in entries}
        private = [(who, outcome) for (who, _), outcome in receipts.items() if who != "server"]
        denials = sorted((who, item["reason"]) for who, item in private if not item["accepted"])
        approved = sorted((who, json.loads(item["output"])["amount"]) for who, item in private if item["accepted"])
        if (len(receipts) != 26 or json.loads(receipts["server", "offline_focus"]["output"])["amount"] != 42 or
                len(private) != 10 or approved != [("ada", 40), ("bob", 15)] or
                denials != [("bob", "denied")] * 2 + [("bob", "too_expensive")] * 2 + [("cam", "denied")] * 4):
            raise RuntimeError("Authorization, private denial or explanation history diverged")
        tail = db.execute("SELECT seq,event,payload FROM rule_event WHERE scope='arena' ORDER BY seq")
        events = [(seq, event, json.loads(body)) for seq, event, body in tail]
        if len(events) != 512 or events[-1][0] != 905:
            raise RuntimeError("Expected 900 hits, one private change and four final events")
        for n, (seq, event, body) in enumerate(events, 394):
            if seq != n or body["attribute"] != "health":
                raise RuntimeError(f"Wrong event order at {n}")
            if seq <= 901:
                wave, hit = divmod(seq - 2, 100)
                owner, after = (3 * hit + wave) % 300, 99 - wave // 3
            else:
                owner, after = 1, (66, 64, 0, 0)[seq - 902]
            if (event != ("attribute_empty" if seq == 905 else "attribute_changed") or
                    body["owner"] != f"wolf_{owner}" or body["after"] != after):
                raise RuntimeError(f"Unexpected settled event at {seq}")
        results["durable"] = dict(owners=len(owners), revision=revision, receipts=len(receipts),
                                  hits=903, visible_health=299 * 97, retained_events=len(events))


def verify_effect_views(results):
    """Compare independent process logs. The guest gets only the authority's world timestamps over RPC."""
    host, guest = results["host"], results["guest"]
    if (host["calls"] != 3 or guest["replies"] != 5 or host["exchanges"] != 7 or guest["exchanges"] != 7 or
            not host["revoked"] or not guest["revoked"] or host["origin_ms"] <= 0 or guest["origin_ms"] != 0):
        raise RuntimeError("Missing action, rejection, replay, clock synchronization or withdrawal")
    if len(host["trace"]) != 3 or len(guest["trace"]) != 36 or len(guest["latency"]) != 12:
        raise RuntimeError("Incomplete timer or transport measurements")
    # Windows FPlatformTime::Seconds in both local processes uses the OS performance counter.
    # The origin never travels to the guest. Only this post-run check knows the exact offset.
    errors = []
    for stage, anchor in enumerate(host["trace"], 1):
        observed = guest["trace"][(stage - 1) * 12:stage * 12]
        if anchor["stage"] != stage or anchor["paused"] != (stage == 2) or not 0 < anchor["remaining_ms"] <= 20000:
            raise RuntimeError(f"Bad host anchor. {anchor}")
        if observed[-1]["stamp_ms"] - observed[0]["stamp_ms"] < 300:
            raise RuntimeError("Timer was not sampled over live frames")
        for i, sample in enumerate(observed):
            elapsed = sample["stamp_ms"] - host["origin_ms"] - anchor["stamp_ms"]
            expected = anchor["remaining_ms"] - (0 if stage == 2 else elapsed)
            if (elapsed < 0 or sample["stage"] != stage or sample["paused"] != anchor["paused"] or
                    (i and sample["stamp_ms"] < observed[i - 1]["stamp_ms"]) or
                    (i and sample["remaining_ms"] > observed[i - 1]["remaining_ms"])):
                raise RuntimeError(f"Guest sample out of order. {sample}")
            error = abs(expected - sample["remaining_ms"])
            if expected <= 0 or error > (0 if stage == 2 else 100):
                raise RuntimeError(f"Effect timer drift of {error} ms. {sample} expected {expected} ms")
            errors.append(error)
    rates = guest["latency"]
    if min(rates) <= 0:
        raise RuntimeError("Missing network latency")
    results["timing"] = dict(max_error_ms=max(errors), samples=len(errors), best_exchange_ms=min(rates[:7]),
                             activation_ms=rates[7], activation_replay_ms=rates[8], refusal_ms=rates[9],
                             cancel_ms=rates[10], cancel_replay_ms=rates[11])


def verify_effect_storage(path, results):
    """Prove both the activation charge and the cancellation through a fresh SQLite connection."""
    with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
        revision, = db.execute("SELECT revision FROM rule_scope WHERE scope='dash_trial'").fetchone()
        rows = db.execute("SELECT module,family,entity,body FROM rule_record WHERE scope='dash_trial' AND module='effects'")
        records = {(module, family, key): json.loads(body)["v"] for module, family, key, body in rows}
        attrs = dict(db.execute("SELECT field,amount FROM attribute_value WHERE scope='dash_trial' AND owner='ada'"))
        if (revision != 5 or attrs != {"stamina": 8, "private": 777} or
                any(m == "effects" and f == "live" for m, f, _ in records)):
            raise RuntimeError("Wrong balance, private field or surviving effect")
        rows = db.execute("SELECT issuer,outcome FROM rule_receipt WHERE scope='dash_trial'")
        receipts = [(who, json.loads(outcome)) for who, outcome in rows]
        outcomes = sorted((item["revision"], item["accepted"], item["reason"]) for who, item in receipts if who == "ada")
        if len(receipts) != 6 or outcomes != [(2, False, "resting"), (2, True, ""), (5, True, "")]:
            raise RuntimeError(f"Unexpected player dispositions. {outcomes}")
        rows = db.execute("SELECT event,clock_ms,payload FROM rule_event WHERE scope='dash_trial' ORDER BY seq")
        events = [(key, stamp, json.loads(payload)) for key, stamp, payload in rows]
        selected = [(key, stamp, body) for key, stamp, body in events if key in (
            "effect_used", "effect_held", "effect_resumed", "effect_ended", "effect_use_cancelled")]
        if [row[0] for row in selected] != [
                "effect_used", "effect_held", "effect_resumed", "effect_ended", "effect_use_cancelled"]:
            raise RuntimeError(f"Unexpected effect lifetime. {selected}")
        started, frozen, resumed, ended, cancelled = selected
        if (started[2]["occurrence"] != 1 or cancelled[2]["occurrence"] != 1 or ended[2]["use_occurrence"] != 1 or
                records["effects", "cooldowns", "ada"] != dict(generation=1, rests=dict(dash=started[1] + 30000))):
            raise RuntimeError("Action occurrence or retained cooldown diverged")
        initial_end = started[1] + 20000
        first, held, final = results["host"]["trace"]
        if (first["stamp_ms"] + first["remaining_ms"] != initial_end or
                held["remaining_ms"] != initial_end - frozen[1] or
                final["stamp_ms"] + final["remaining_ms"] != initial_end + resumed[1] - frozen[1]):
            raise RuntimeError("Published timer disagrees with durable activation, pause or resume")
        results["durable"] = dict(revision=revision, receipts=len(receipts), stamina=8, activations=1,
                                  cancellations=1, cooldown_ms=30000, frozen_ms=resumed[1] - frozen[1])


def verify_action_views(results, request):
    host, guest = results["host"], results["guest"]
    if (results.get("terminated_pid") in (None, results["guest_pid"]) or
            host.get("connections") != 2 or not host.get("disconnected") or
            host.get("calls") != 1 or guest.get("replays") != 1 or not host.get("settlement_replay")):
        raise RuntimeError("The miner did not reconnect and recover both receipts exactly once")
    expected = [dict(revision=2, action_revision=1, sequence=7, pulse=0, phase=1),
                dict(revision=4, action_revision=2, sequence=7, pulse=1, phase=2)]
    for endpoint in (host, guest):
        if (endpoint["request"].lower() != request or endpoint["trace"] != expected or
                not all(endpoint.get(flag) for flag in ("revoked", "corrected", "spectator_cue"))):
            raise RuntimeError(f"Incorrect owner trace, request or cue on {endpoint['role']}")
    if not host.get("pending_read_denied") or not host.get("spectator_read_denied"):
        raise RuntimeError("A revoked or spectator binding could read the activation")


def verify_action_storage(path, results):
    """Reopen the host's committed world without the gameplay process or its caches."""
    with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
        revision, = db.execute("SELECT revision FROM rule_scope WHERE scope='quarry'").fetchone()
        totals = {(actor, key): amount for actor, key, amount in db.execute(
            "SELECT owner,fact,amount FROM rule_fact WHERE scope='quarry'")}
        if revision != 4 or totals != {("miner", "energy"): 2, ("miner", "ore"): 6, ("miner", "gems"): 1}:
            raise RuntimeError("One charge and the pinned double swing did not survive restart")
        records = {(family, key): json.loads(body)["v"] for family, key, body in db.execute(
            "SELECT family,entity,body FROM rule_record WHERE scope='quarry' AND module='dynamic_actions'")}
        if [(family, key) for family, key in records if family in ("activations", "closed")] != [("closed", "dig_one")]:
            raise RuntimeError("Expected a single mining activation that has ended")
        final = records["closed", "dig_one"]
        expected = dict(issuer="miner", phase="completed", revision=2, input_slot="pick", input_generation=3,
                        sequence=7, ordinal=1, settled=1, input_revision=3, definition_revision=1)
        if any(final.get(key) != value for key, value in expected.items()) or "build" in final:
            raise RuntimeError("Wrong action revision, input, settlement or retained build")
        charm = records["sources", "miner|host|charm"]
        if (records["holders", "miner"]["input_revision"] != 4 or charm["revision"] != 2 or charm.get("grants") or
                records["memory", "owner|miner|mine"]["reactions"]["bonus|gem"]["count"] != 2):
            raise RuntimeError("The charm was not removed or the two pinned swings were miscounted")
        receipts = {key: (data, json.loads(answer)) for key, data, answer in db.execute(
            "SELECT request,input,outcome FROM rule_receipt WHERE scope='quarry' AND issuer='miner'")}
        guest = [key for key in receipts if key.startswith("guest_")]
        if len(guest) != 1 or guest[0].split("_")[-1].lower() != results["guest"]["request"].lower():
            raise RuntimeError("Missing original mining intent receipt")
        keys = ["setup", guest[0], "remove", "settle"]
        if set(receipts) != set(keys) or any(not receipts[k][1]["accepted"] or receipts[k][1]["revision"] != i
                                            for i, k in enumerate(keys, 1)):
            raise RuntimeError("Unexpected number or revision of mining receipts")
        prefix, intent = receipts[guest[0]][0].split("/", 1)
        intent = json.loads(intent)
        if (prefix != "1" or not intent.pop("world", "") or
                intent != dict(verb="dynamic_start", target="pick", version=1, selection=7)):
            raise RuntimeError("The guest must submit a bounded slot and sequence")
        events = [key for key, in db.execute("SELECT event FROM rule_event WHERE scope='quarry' ORDER BY seq")]
        if [key for key in events if key in ("dynamic_started", "dynamic_pulse_settled", "dynamic_completed")] != [
                "dynamic_started", "dynamic_pulse_settled", "dynamic_completed"] or events.count("fact_changed") != 5:
            raise RuntimeError("Missing or duplicate mining events")
        results["durable"] = dict(revision=revision, receipts=len(receipts), ore=6, gems=1, energy=2,
                                  swings=2, activations=1, input_revision=3, current_revision=4)
        from ESGActionDomains import verify
        verify(db, results)


def verify_views(results, path):
    """The guest saw every version of its own purse, nothing else, and paid for exactly what it saw."""
    host, guest = results["host"], results["guest"]
    if (guest["bought"] != 12 or guest["unknown"] != 1 or guest["gold"] != 77 or host["beats"] < 20 or not host["visible"] or
            guest["updates"] > host["visible"] + 12 + 2 or not 12 <= host["asked"] <= 12 + guest["stale"]):
        raise RuntimeError(f"The view missed or repeated something. {host} {guest}")
    with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
        facts = {(owner, key): amount for owner, key, amount in db.execute("SELECT owner,fact,amount FROM rule_fact WHERE scope='camp'")}
        answers = [json.loads(body) for body, in db.execute("SELECT outcome FROM rule_receipt WHERE scope='camp' AND issuer='ada'")]
        accepted = sum(a["accepted"] for a in answers)
        stale = sum(a["reason"] == "stale_offer" for a in answers)
        if (facts["ada", "lamps"] != 12 or facts["ada", "gold"] != 100 + host["visible"] - 60 or accepted != 12 or
                stale != guest["stale"] or len(answers) != accepted + stale):
            raise RuntimeError(f"Stored purchases differ from the guest's. {facts} {answers}")
        results["durable"] = dict(lamps=12, gold=facts["ada", "gold"], commits=host["beats"], stale=stale)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path, help="UnrealEditor-Cmd.exe or a packaged Development game with --packaged")
    parser.add_argument("project", type=Path, help="Prepared ESQLProbe.uproject")
    parser.add_argument("root", type=Path, help="A new, empty output path")
    parser.add_argument("--mode", choices=("listen", "dedicated"), default="listen")
    parser.add_argument("--iris", type=int, choices=(0, 1), default=0)
    case = parser.add_mutually_exclusive_group()
    build = parser.add_mutually_exclusive_group()
    build.add_argument("--packaged", action="store_true", help="Launch a prepared Development game executable")
    build.add_argument("--packaged-client", type=Path, metavar="ESQLProbe.exe",
                       help="Use packaged Win64 Development guests with an editor host")
    case.add_argument("--expedition", action="store_true", help="Complete the two-person Expedition survey")
    case.add_argument("--lane", action="store_true", help="Saturate ordered mining and restore online")
    case.add_argument("--views", action="store_true",
                      help="Watch the own state and buy from it while the host writes twenty times a second")
    case.add_argument("--reconnect", action="store_true", help="Lose the first answer and reconnect from a fresh process")
    case.add_argument("--scenarios", action="store_true", help="Revoke a survey view during transfer and before display")
    case.add_argument("--actions", action="store_true",
                      help="Lose a mining reply, reconnect, settle a pinned double swing and switch to spectator")
    case.add_argument("--attributes", action="store_true",
                      help="Publish 300 owners to two changing viewers and restart the owner process")
    case.add_argument("--effects", action="store_true",
                      help="Measure an authenticated dash, guest countdown, freeze, resume, cancellation and replay")
    case.add_argument("--chest-seconds", type=int, metavar="N",
                      help="Run four guests including a process restart and access revocation. Use 600 for the soak")
    parser.add_argument("--timeout", type=int, default=180)
    args = parser.parse_args()
    if args.actions:
        args.reconnect = True
    if (args.chest_seconds is not None and not 1 <= args.chest_seconds <= 86400) or args.timeout < 1:
        parser.error("Use 1 to 86400 seconds for a chest race and a positive timeout")
    editor = args.editor.resolve(strict=True)
    project = args.project.resolve(strict=True)
    if args.packaged:
        if (args.mode != "listen" or project.name != "ESQLProbe.uproject" or
                not (project.parent / ".esql-acceptance-host").is_file() or editor.name != "ESQLProbe.exe"):
            parser.error("Use a prepared probe and its packaged Win64 Development listen executable")
        project = None
    client, client_project = editor, project
    if args.packaged_client:
        client = args.packaged_client.resolve(strict=True)
        if (project.name != "ESQLProbe.uproject" or not (project.parent / ".esql-acceptance-host").is_file()
                or not client.is_file() or client.name != "ESQLProbe.exe"):
            parser.error("Use a prepared host and its packaged Win64 Development client executable")
        client_project = None
    root = args.root.resolve()
    root.mkdir(parents=True, exist_ok=False)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as endpoint:
        endpoint.bind(("127.0.0.1", 0))
        port = endpoint.getsockname()[1]

    level = "/Engine/Maps/Entry?game=/Script/ESQLProbe.ESGProbeMode"
    flags = [level + "?listen", "-game"] if args.mode == "listen" else [level, "-server"]
    flags.extend([f"-port={port}", "-MULTIHOME=127.0.0.1"])
    guest = [f"127.0.0.1:{port}", "-game"]
    if args.expedition:
        for options in (flags, guest):
            options.extend(["-ESGExpedition", "-ExecCmds=t.MaxFPS 60"])
    if args.lane:
        for options in (flags, guest):
            options.extend(["-ESGLane", "-ExecCmds=t.MaxFPS 60"])
    if args.views:
        for options in (flags, guest):
            options.extend(["-ESGViews", "-ExecCmds=t.MaxFPS 60"])
    if args.scenarios:
        for options in (flags, guest):
            options.extend(["-ESGScenarios", "-ExecCmds=t.MaxFPS 60"])
    if args.actions:
        for options in (flags, guest):
            options.extend(["-ESGActions", "-ExecCmds=t.MaxFPS 60"])
    if args.reconnect:
        request = uuid.uuid4().hex
        flags.append("-ESGReconnect")
        guest.extend(["-ESGReconnect", f"-ESGRequest={request}"])
    if args.chest_seconds:
        for options in (flags, guest):
            options.extend([f"-ESGChestSeconds={args.chest_seconds}", "-ExecCmds=t.MaxFPS 30"])
    if args.attributes:
        for options in (flags, guest):
            options.extend(["-ESGAttributes", "-ExecCmds=t.MaxFPS 30"])
    if args.effects:
        for options in (flags, guest):
            options.extend(["-ESGEffects", "-ExecCmds=t.MaxFPS 60"])
    processes = {}
    results = dict(passed=False, mode=args.mode, iris=bool(args.iris), port=port,
                   packet_loss_percent=5, packet_lag_ms=60, reconnect=args.reconnect or bool(args.chest_seconds))
    results["packaged"] = args.packaged
    results["packaged_clients"] = client_project is None
    net = root / "host/Saved/ESGNet"
    if args.chest_seconds:
        results.update(chest_seconds=args.chest_seconds, guest_pids={})
    if args.attributes:
        results.update(attributes=True, reconnect=True, guest_pids={})
    if args.effects:
        results.update(effects=True)
    if args.actions:
        results.update(actions=True)

    def launch_seat(seat, name, *extra):
        processes[name] = launch(client, client_project, root / name, [*guest, f"-ESGSeat={seat}", *extra], args.iris)
        results["guest_pids"][name] = processes[name].pid

    try:
        processes["host"] = launch(editor, project, root / "host", flags, args.iris)
        deadline = time.monotonic() + args.timeout
        while True:
            for name, process in processes.items():
                folder = root / name
                report = folder / "Saved/ESGNet/Result.json"
                if name not in results and report.is_file():
                    try:
                        data = json.loads(report.read_bytes())
                    except (OSError, UnicodeError, json.JSONDecodeError):
                        pass  # The producer may still be writing.
                    else:
                        results[name] = data
                        if data.get("passed") is not True:
                            raise RuntimeError(f"{name} failed. {data}")
                        if (data["iris"] is not results["iris"] or
                                data["role"] != (args.mode if name == "host" else "guest")):
                            raise RuntimeError(f"Wrong replication driver or role. {data}")
                if process.poll() is not None:
                    raise RuntimeError(f"{name} exited early. See {folder / 'Engine.log'}")
            if args.chest_seconds and all(name in results for name in ("host", "guest1", "guest2", "guest3", "guest4")):
                verify_chest(results, args.chest_seconds)
                processes["host"].terminate()
                processes["host"].wait(timeout=30)
                verify_chest_storage(net / "host.db", results)
                results["passed"] = True
                print(f"Passed {args.mode} with four guests. {results['host']['moves']} transfers, one bag and seven ore.")
                return
            if args.attributes:
                if all(name in results for name in ("host", "guest", "observer", "lost")):
                    verify_attribute_views(results)
                    processes["host"].terminate()
                    processes["host"].wait(timeout=30)
                    verify_attribute_storage(net / "host.db", results)
                    results["passed"] = True
                    print(f"Passed {args.mode} with 300 owners, 903 hits and two viewers. "
                          f"{results['host']['rows']} verified updates including revocation and reconnect.")
                    return
                partial = root / "lost/Saved/ESGNet/Partial.json"
                if "lost" not in processes and "lost" not in results and (net / "Ready.txt").is_file():
                    launch_seat(1, "lost")
                    deadline = time.monotonic() + args.timeout
                if "observer" not in processes and (net / "Owner.txt").is_file():
                    launch_seat(2, "observer")
                    deadline = time.monotonic() + args.timeout
                if "lost" in processes and partial.is_file() and (net / "Committed.txt").is_file():
                    results["lost"] = json.loads(partial.read_bytes())
                    victim = processes["lost"]
                    victim.terminate()
                    victim.wait(timeout=30)
                    del processes["lost"]
                    results["terminated_pid"] = victim.pid
                    deadline = time.monotonic() + args.timeout
                if "guest" not in processes and "terminated_pid" in results and (net / "Logout.txt").is_file():
                    launch_seat(1, "guest", "-ESGReturn")
                    deadline = time.monotonic() + args.timeout
                if time.monotonic() >= deadline:
                    raise TimeoutError(f"Incomplete arena publication. Inspect Engine.log under {root}")
                time.sleep(.2)
                continue
            if "host" in results and "guest" in results:
                break
            if args.chest_seconds and "guest2" not in processes and (net / "Ready.txt").is_file():
                launch_seat(1, "lost")
                for seat in range(2, 5):
                    launch_seat(seat, f"guest{seat}")
                deadline = time.monotonic() + args.timeout
            if args.reconnect and "lost" not in processes and "terminated_pid" not in results and (net / "Ready.txt").is_file():
                processes["lost"] = launch(client, client_project, root / "lost", [*guest, "-ESGLostGuest"], args.iris)
                deadline = time.monotonic() + args.timeout
            armed = args.chest_seconds or (root / "lost/Saved/ESGNet/Waiting.txt").is_file()
            if "lost" in processes and armed and (net / "Committed.txt").is_file():
                victim = processes["lost"]
                victim.terminate()
                victim.wait(timeout=30)
                if (root / "lost/Saved/ESGNet/Result.json").exists():
                    raise RuntimeError("The interrupted guest received a reply")
                results["terminated_pid"] = victim.pid
                del processes["lost"]
                deadline = time.monotonic() + args.timeout
            ready = (net / "Ready.txt").is_file()
            if args.reconnect:
                ready = "terminated_pid" in results and (net / "Logout.txt").is_file()
            if args.chest_seconds:
                if "guest1" not in processes and "terminated_pid" in results and (net / "Logout.txt").is_file():
                    launch_seat(1, "guest1", "-ESGReturn")
                    deadline = time.monotonic() + args.timeout + args.chest_seconds
            elif "guest" not in processes and ready:
                processes["guest"] = launch(client, client_project, root / "guest", guest, args.iris)
                results["guest_pid"] = processes["guest"].pid
                deadline = time.monotonic() + args.timeout
            if time.monotonic() >= deadline:
                raise TimeoutError(f"Missing readiness or receipt. Inspect Engine.log under {root}")
            time.sleep(.2)
        if args.expedition:
            processes["host"].terminate()
            processes["host"].wait(timeout=30)
            if any((r["calls"], r["balance"], r["public_reason"]) != (2, 3, "vein")
                   for r in (results["host"], results["guest"])):
                raise RuntimeError("Wrong Expedition acknowledgement")
            path = net / "host.db"
            with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
                run = json.loads(db.execute("SELECT body FROM rule_record WHERE module='scenarios' "
                                            "AND scope='expedition' AND family='runs' AND entity='survey'").fetchone()[0])["v"]
                party = crew_of(db, "expedition", "survey")
                members = {seat: row["player"] for seat, row in party.items()}
                events = [event for event, in db.execute("SELECT event FROM rule_event WHERE scope='expedition' ORDER BY seq")]
                receipts = {key: (actor, json.loads(row)["accepted"]) for key, actor, row in db.execute(
                    "SELECT request,issuer,outcome FROM rule_receipt WHERE scope='expedition'")}
                if (members != {"scout": "ada", "guide": "bob"} or run["roster"] != 5
                        or not run["success"] or run["state"] != "closed"
                        or any(row["ready"] != 3 or row["state"] != "extracted" for row in party.values())
                        or receipts["crew"] != ("bob", True) or receipts["full"] != ("ada", False)
                        or receipts["award"] != ("ada", True) or receipts["already_paid"] != ("ada", False)
                        or any(events.count(k) != 1 for k in ("dynamic_completed", "scenario_settled", "discovery_added"))):
                    raise RuntimeError(f"Expedition settlement mismatch {members} {events}")
            results.update(expedition=True, passed=True, crew=len(members), receipts=len(receipts), events=events)
            print("Passed co-op Expedition. Two crew, two reopens, one paid award and one discovery.")
            return
        if args.views:
            processes["host"].terminate()
            processes["host"].wait(timeout=30)
            verify_views(results, net / "host.db")
            results.update(views=True, passed=True)
            print(f"Passed {args.mode}. {results['guest']['updates']} updates for {results['host']['beats']} commits, twelve lamps, "
                  f"{results['guest']['stale']} stale offers, longest answer {results['guest']['longest_ms']:.0f} ms.")
            return
        if args.lane:
            processes["host"].terminate()
            processes["host"].wait(timeout=30)
            guest_result = results["guest"]
            if (guest_result["busy"] < 1 or guest_result["saturation_attempts"] != 120
                    or guest_result["committed"] != 16 or results["host"]["resolutions"] != 16):
                raise RuntimeError("Missing saturation or ordered commit")
            previous = None
            for name, epoch in (("host.db", 1), ("restored.db", 2)):
                path = net / name
                with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
                    world, generation, clock = db.execute("SELECT world_id,epoch,clock FROM esql_meta").fetchone()
                    facts = dict(db.execute("SELECT fact,amount FROM rule_fact WHERE scope='quarry' AND owner='miner'"))
                    records = db.execute("SELECT request,input,outcome FROM rule_receipt WHERE scope='quarry' ORDER BY request").fetchall()
                    revisions = sorted(json.loads(body)["revision"] for _, _, body in records if json.loads(body)["accepted"])
                    if (generation != epoch or clock != 123456789 or revisions != list(range(1, 18)) or len(records) != 32
                            or facts != {"energy": 4} or db.execute(
                                "SELECT count(*) FROM rule_record WHERE scope='quarry' AND family='closed' "
                                "AND json_extract(body,'$.v.phase')='cancelled'").fetchone() != (8,) or any(
                                key != "setup" and not key.startswith("guest_1_") for key, _, _ in records)):
                        raise RuntimeError(f"Ordered settlement mismatch in {name}, {revisions}, {facts}, {len(records)}")
                    if previous and previous != (world, records):
                        raise RuntimeError("Restore changed world identity or receipt set")
                    previous = world, records
            results.update(lane=True, passed=True, durable=dict(epoch=2, clock_us=clock, facts=facts, receipts=len(records)))
            print(f"Passed {args.mode}. {guest_result['busy']} busy retries, restored 8 paid starts and cancellations and blocked the missing receipt.")
            return
        if args.scenarios:
            host, guest_result = results["host"], results["guest"]
            if (host["chunks"] != guest_result["chunks"] or host["chunks"] < 7
                    or any(r["applied"] != 2 or r["withdrawn"] != 2 for r in (host, guest_result))):
                raise RuntimeError("Survey revocation or application count mismatch")
            processes["host"].terminate()
            processes["host"].wait(timeout=30)
            path = net / "host.db"
            with closing(sqlite3.connect(path.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
                body, = db.execute("SELECT body FROM rule_record WHERE scope='voyage' AND module='scenarios' "
                                   "AND family='runs' AND entity='survey'").fetchone()
                run = json.loads(body)["v"]
                revision, = db.execute("SELECT revision FROM rule_scope WHERE scope='voyage'").fetchone()
                party = crew_of(db, "voyage", "survey")
                if (party["pilot"]["team"] != "sea" or party["mate"]["team"] != "land"
                        or run["roster"] != 4 or revision != 3):
                    raise RuntimeError("Stale team after survey reopen")
                results.update(scenarios=True, passed=True, durable=dict(roster=4, revision=revision))
            print(f"Passed {args.mode}. Two survey views applied and two revoked in {host['chunks']} chunks.")
            return
        if args.actions:
            verify_action_views(results, request)
            processes["host"].terminate()
            processes["host"].wait(timeout=30)
            verify_action_storage(net / "host.db", results)
            results["passed"] = True
            print(f"Passed {args.mode}. Reconnected miner, one energy spent, six ore, one gem and a cue-only spectator.")
            return
        if args.effects:
            verify_effect_views(results)
            processes["host"].terminate()
            processes["host"].wait(timeout=30)
            verify_effect_storage(net / "host.db", results)
            results["passed"] = True
            print(f"Passed {args.mode} with one debit, one cancellation and two replays. "
                  f"Maximum countdown error {results['timing']['max_error_ms']} ms.")
            return
        if (results["host"]["calls"] != 2 or results["host"]["balance"] != 1 or
                results["guest"]["calls"] != 3 or results["guest"]["public_reason"] != "refused"):
            raise RuntimeError("Unexpected request, replay, balance or refusal")
        if args.reconnect and (results["host"]["connections"] != 2 or not results["host"]["disconnected"]):
            raise RuntimeError("The host did not observe a disconnect and fresh login")
        results["passed"] = True
        detail = "Lost reply, reconnect, replay, denial and revocation." if args.reconnect else "One grant, replay and redacted refusal."
        print(f"Passed {args.mode} on 127.0.0.1:{port}. {detail}")
    finally:
        # Close only the isolated child processes created by this run.
        for process in processes.values():
            if process.poll() is None:
                process.terminate()
        for process in processes.values():
            process.wait(timeout=30)
        (root / "Results.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
