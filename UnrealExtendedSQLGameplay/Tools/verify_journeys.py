"""Check the runtime evidence and report release gaps for five paired journeys."""
import argparse
from collections import Counter
from contextlib import closing
from copy import deepcopy
from hashlib import sha256
import zlib
import json
from pathlib import Path
import re
import sqlite3
import subprocess
import sys

import convert_actions
import convert_loot
import verify_automation
import verify_world

# The same read-only audits used by the live test drivers. Never import code
# from a user-supplied report directory or launch any processes.
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Tests"))
import ESGInventoryProbe as inventory
import ESGNarrativeProbe as narrative
import ESGNetProbe as actions
import ESGWorldProbe as world


CASES = {
    "research": (
        "Progression.ImportedRoutes DynamicActions.PrivateMatrix DynamicActions.HeldSweep "
        "DynamicActions.CheckpointSQL DynamicActions.MiningReceipt DynamicActions.TriggerPointSQL "
        "DynamicActions.ReactionFramesSQL Expedition.Survey",
        ["mining", "survey"],
        ["No single purchased build links the private route, weapon, hit list and pending checkpoint.",
         "The survey pays a drill award. It does not apply the research route to several sites."]),
    "workshop": (
        "Items.PaidTargetsSQL Items.NestedAttemptSQL Items.AttemptRaceSQL Items.AttemptRefundSQL "
        "Rules.PortableVisit Rules.TwoFileTransfer Scenarios.TravelBarrier Interactions.ItemCustodySQL",
        ["transfer", "custody"],
        ["The visit returns a stake in a separate ledger. It does not carry a paid upgrade and its protection.",
         "No private bench or public certification attempt spans both files."]),
    "extraction": (
        "Loot.PrivateReplay Loot.WeightedPitySQL Loot.SharedSourceSQL Loot.StreamVersionsSQL "
        "Scenarios.ProjectWorld Scenarios.PrivateAbandonment Scenarios.VoyageSettlement "
        "Director.HandoffSQL Director.SessionLossSQL Expedition.Survey",
        ["private_survey", "survey"],
        ["The save-copy, shared counters and survivor handoff run separately.",
         "Neither network trace links one participant's extraction to the spawner and both inventory copies."]),
    "settlement": (
        "Dialogue.CatalogReplay Dialogue.ControllerRebind Dialogue.LostSettlement Dialogue.UncertainHandoff "
        "Quests.CatalogReplay Quests.DepotEvidence Quests.HistoricalRecount Quests.PriorClaims "
        "Quests.ThousandHistories Simulation.ProjectTown Simulation.ShiftReplaySQL Simulation.FreightJourney",
        ["service", "town", "depot"],
        ["The interrupted ticket, payroll, controller transfer and prior claim use separate fixtures.",
         "No crafted sale crosses controller transfer, calendar close, recount and repeat redemption."]),
    "relocation": (
        "Interactions.SupportRecovery Interactions.Support Simulation.ProjectTown Simulation.ProductionRecovery "
        "Simulation.RestoredDepotSQL Simulation.StockRace Simulation.ProductionHolds Items.ProductionSQL",
        ["town", "depot", "custody"],
        ["The route and withdrawal run together. Support removal and a failed flush are separate tests.",
         "No shared relocation record proves custody across changed geometry. Editor checks remain outside this runtime run."]),
}
DEFAULTS = dict(report="LabAll6/index.json", trace="WorldTrace.json", survey="CoopPackaged",
                actions="Netlisten0Travel", narrative="Narrativelisten1B", public_inventory="Inventorylisten0B",
                private_inventory="Inventorydedicated1B", world="Worldlisten0Latest")
PREFIX = "UnrealExtendedSQLGameplay."


class EvidenceError(ValueError):
    """Safe, locally defined check names only."""


def require(ok, why):
    if not ok:
        raise EvidenceError(why)


def read(path):
    return decode(path.read_bytes())


def decode(raw):
    def distinct(pairs):
        data = dict(pairs)
        require(len(data) == len(pairs), "duplicate JSON key")
        return data
    return json.loads(raw, object_pairs_hook=distinct)


def automation(report, catalog, trace):
    """Check named cases and actual fixture markers even when UE reports a skipped test as Success."""
    selected = {key for names, _, _ in CASES.values() for key in names.split()}
    rows = report["tests"]
    require(all(report[k] == 0 for k in ("failed", "succeededWithWarnings", "notRun", "inProcess"))
            and report["succeeded"] == len(rows) == len({r["fullTestPath"] for r in rows})
            and all(r["state"] == "Success" and not r["errors"] and not r["warnings"] for r in rows),
            "incomplete, duplicate or unsuccessful automation result")
    messages = {}
    for row in rows:
        path = row["fullTestPath"]
        name = path.removeprefix(PREFIX)
        if path.startswith(PREFIX) and name in selected:
            messages[name] = [e["event"]["message"] for e in row["entries"]]
            require(not any(re.search(r"(?i)^skipped |requires |supply -esg|fixture unavailable", msg)
                            for msg in messages[name]), name + " skipped")
    require(selected == set(messages), "missing tests " + ", ".join(sorted(selected - messages.keys())))

    def marker(key, pattern):
        require(sum(bool(re.fullmatch(pattern, msg)) for msg in messages[key]) == 1, "missing or duplicate marker " + key)

    _, digest = convert_actions.read(catalog)
    marker("DynamicActions.PrivateMatrix", r"Projection " + digest + r"\. 726 builds, 424 eligible, 418 matched, "
           r"31 direct modifiers, 11 mixed pairs, 33 delayed SQL callback probes\.")
    marker("DynamicActions.PrivateMatrix", "ESGActionEdits changed=408 other_slot=4 missing_kind=2 unchanged_value=10 neutral_dispatches=16")
    marker("Progression.ImportedRoutes", "Compared 2660 routes through 666 nodes, longest 15 steps")
    for prior, total in ((0, 563476), (1, 582992), (10, 758636), (25, 1051376)):
        marker("Progression.ImportedRoutes", f"Prior paid {prior}, first-rank sum {total}")
    marker("Interactions.ItemCustodySQL", r"Six submission orders, 3 unlocks, 3 breaks, peak [1-9]\d* SQL steps / [1-9]\d* bound bytes")
    marker("DynamicActions.ReactionFramesSQL", "ReactionFramesSQL frames=4 deliveries=2 reopen=1 nonterminal_retry=1 terminal_retry=1 replays=2")
    marker("Loot.PrivateReplay", r"Private loot " + convert_loot.read(catalog)[2] +
           r"\. 56 tables, 192 full and 181 demo entries, 5600 independent replay cases\. Eight archived contrasts\.")
    marker("Dialogue.CatalogReplay", r"1112 variants in 488 groups including review-only rows, 4 unresolved routes blocked\.")
    marker("Quests.CatalogReplay", r"Admission filters 218, past 94, interrupted SQL recounts 31\.")
    marker("Quests.CatalogReplay", r"Quest [0-9a-f]{64}\. 118 definitions, 218 objectives, 84 host-bound, pages 1/3/8, 12/12 SQL cases\.")
    audit = verify_world.verify(catalog, trace)
    marker("Scenarios.ProjectWorld", "ProjectWorld quests=12 cards=13 games=16 house=4 draws=10 decisions=238 reopened=97 source=" + audit["source"])
    require((audit["decisions"], audit["games"], audit["town_events"]) == (238, 16, 13), "world history size")
    for fps in (0, 15, 30, 60, 120):
        marker("Simulation.ProjectTown", f"ProjectTown fps={fps} alternatives=7 decisions=4 paid=15 debt=7 stock=0 "
               r"late_ms=(?:\d\d?|1[0-6]\d) steps=[1-9]\d* bound_bytes=[1-9]\d* view_bytes=[1-9]\d* elapsed_ms=\d+(?:\.\d+)?")
    return dict(routes=2660, action_builds=726, changed=408, no_target=6, unchanged_value=10, loot_replays=5600,
                dialogue_blocked_routes=4, host_bound_objectives=84, quest_sweep=verify_automation.quest_sweep(report))


def network(folder, mode, iris, guests=("guest",)):
    data = read(folder / "Results.json")
    require(data["passed"] is True and data["mode"] == mode and data["iris"] is iris
            and data["packet_loss_percent"] == 5 and data["packet_lag_ms"] == 60, "transport configuration")
    for name in ("host", *guests):
        endpoint = data[name]
        require(endpoint["passed"] is True and endpoint["iris"] is iris and
                endpoint["role"] == (mode if name == "host" else "guest"), "wrong endpoint")
    return data, folder / "host/Saved/ESGNet"


def database(net, file="host.db"):
    return closing(sqlite3.connect((net / file).resolve(strict=True).as_uri() + "?mode=ro", uri=True))


def ledger(db, scope, requests, events, failures=()):
    """Check commit order, failure dispositions and ordered event bodies. Never publish arbitrary input."""
    require(db.execute("PRAGMA quick_check").fetchall() == [("ok",)], "damaged database")
    require(db.execute("SELECT epoch FROM esql_meta").fetchall() == [(1,)] and
            db.execute("SELECT DISTINCT version FROM rule_state WHERE scope=?", (scope,)).fetchall() == [(2,)],
            "world epoch or module record version")
    committed, denied = [], []
    for key, raw in db.execute("SELECT request,outcome FROM rule_receipt WHERE scope=?", (scope,)):
        result = json.loads(raw)
        if result["accepted"] is True and not result["reason"]:
            committed.append((result["revision"], "guest" if key.startswith("guest_") else key))
        else:
            require(result["accepted"] is False and 0 <= result["revision"] <= len(requests), "bad refusal")
            denied.append((key, result["reason"]))
    require(sorted(committed) == list(enumerate(requests, 1)) and Counter(denied) == Counter(failures) and
            db.execute("SELECT revision FROM rule_scope WHERE scope=?", (scope,)).fetchall() == [(len(requests),)],
            scope + " receipts")
    rows = [(n, e, json.loads(p)) for n, e, p in db.execute(
        "SELECT seq,event,payload FROM rule_event WHERE scope=? ORDER BY seq", (scope,))]
    require([e for n, e, p in rows] == events and all(n == i == p["seq"] and e == p["event"]
            for i, (n, e, p) in enumerate(rows, 1)), scope + " event order")
    times = [p["at"] for _, _, p in rows]
    require(times == sorted(times) and all(type(t) is int and t >= 0 for t in times), scope + " event clock")
    facts, _ = verify_world.reconstruct([p for _, _, p in rows], scope)
    stored = {(k, f): n for k, f, n in db.execute("SELECT owner,fact,amount FROM rule_fact WHERE scope=?", (scope,))}
    require(facts == stored, scope + " fact ledger")
    return dict(epoch=1, record_version=2, committed=requests, denied=sorted(failures),
                events=events, logical_ms=sorted(set(times)))


def record(db, scope, module, family, key):
    return json.loads(db.execute("SELECT body FROM rule_record WHERE scope=? AND module=? AND family=? AND entity=?",
                                 (scope, module, family, key)).fetchone()[0])["v"]


def packaged(folder):
    result, net = network(folder, "listen", False)
    require(result["packaged"] and result["expedition"] and result["crew"] == 2 and result["receipts"] == 12 and
            all((e["balance"], e["calls"], e["public_reason"]) == (3, 2, "vein") for e in (result["host"], result["guest"])),
            "packaged acknowledgements")
    events = ("item_container_changed item_given fact_changed quest_started dialogue_started scenario_started "
              "effect_applied dialogue_ended dialogue_completed claim_released dynamic_started fact_changed "
              "production_changed dynamic_pulse_settled dynamic_completed object_used state_changed quest_step_done "
              "quest_done item_taken fact_changed item_given loot_paid quest_rewarded quest_reward_paid effect_expired "
              "effect_ended participant_resolved participant_resolved production_changed discovery_added scenario_settled").split()
    with database(net) as db:
        proof = ledger(db, "expedition", "camp crew confirm depart drill advance eat award finish".split(), events,
                       [("early", "hold_incomplete"), ("full", "no_room"), ("already_paid", "claim_unavailable")])
        run = record(db, "expedition", "scenarios", "runs", "survey")
        party = actions.crew_of(db, "expedition", "survey")
        roll = record(db, "expedition", "loot", "rolls", "survey_cache")
        require(result["events"] == events and proof["logical_ms"] == [0, 100, 200, 201, 203, 204, 2100]
                and run["success"] and run["state"] == "closed" and run["roster"] == 5 and
                {k: v["player"] for k, v in party.items()} == {"scout": "ada", "guide": "bob"}
                and all(v["state"] == "extracted" and v["ready"] == 3 for v in party.values()), "survey outcome")
        require(roll["seed"] == roll["start_stream"] == roll["stream"] == 42 and roll["draws"] == 0 and
                roll["stream_version"] == 1 and roll["status"] == "paid" and roll["receipt"]["request"] == "award"
                and db.execute("SELECT fact,amount FROM rule_fact WHERE scope='expedition' ORDER BY fact").fetchall()
                == [("energy", 0), ("gold", 5)], "award or random state")
    return dict(proof, stream_version=1, seed=42, draws=0, crew_extracted=2, gold=5, energy=0)


def mining(folder):
    data, net = network(folder, "listen", False)
    require(data["actions"] and data["reconnect"], "mining control")
    actions.verify_action_views(data, data["guest"]["request"].lower())
    before = deepcopy(data["durable"])
    actions.verify_action_storage(net / "host.db", data)
    require(data["durable"] == before, "mining or domain outcomes changed")
    with database(net) as db:
        proof = ledger(db, "quarry", ["setup", "guest", "remove", "settle"], ["fact_changed", "dynamic_started"] +
                       ["fact_changed"] * 4 + ["dynamic_pulse_settled", "dynamic_completed"])
        require(proof["logical_ms"] == [0], "mining clock")
    return dict(proof, source_revisions=[3, 4], swings=2, ore=6, gems=1, energy=2, other_activations=9)


def visit(folder):
    data, net = network(folder, "listen", False)
    require(data["travel"] is True, "two files required")
    world.verify(data)
    require(world.audit(net / "host.db") == data["durable"] and world.audit_transfer(net) == data["transfer"],
            "travel or production outcomes changed")
    f, t = ["fact_changed"], ["transfer_changed"]
    with database(net, "home.db") as home, database(net) as db:
        origin = ledger(home, "home", "seed depart space return balance".split(), f*4 + t + f*6 + t,
                        [("old", "stale_checkpoint"), ("blocked", "insufficient")])
        remote = ledger(db, "harbor", "occupy local admit pay void export".split(),
                        f*2 + ["scenario_started"] + f*2 + t + f*3 + t + ["round_settled"] + f*2 + t,
                        [("collision", "invalid_projection"), ("duplicate", "duplicate_login"), ("stale", "stale_writer")])
        depot = ledger(db, "depot", "start withdraw demote close".split(), ["activity_changed"] + ["production_changed"]*4)
    return (dict(origin=origin, destination=remote, wallet=20, checkpoint=2, refunded=5),
            dict(depot, delivered=4, retained=11, withdrawn_once=True, offline_motion_checked=True))


def custody(folder, catalog):
    private = catalog is not None
    data, net = network(folder, "dedicated" if private else "listen", private, ("seat0", "seat1"))
    fixture = inventory.fixture(catalog)
    require(data["private"] is private and read(net / "Inventory.json") == fixture, "inventory source")
    before = deepcopy(data["durable"])
    inventory.audit(net / "host.db", fixture, data)
    require(data["durable"] == before, "inventory outcome changed")
    ordered, outcomes = [], {}
    with database(net) as db:
        leaves = ledger(db, "leaves", "register hold lost replace next cancel".split(), ["claim_released"] * 2,
                        [(key, "resource_busy") for key in ("opposite", "agent", "check")] + [("late", "closed_input")])
        for index, actor in enumerate(data["durable"]["winners"]):
            scope = f"inventory_{index}"
            setup = db.execute("SELECT input FROM rule_receipt WHERE scope=? AND request='setup'", (scope,)).fetchone()[0]
            require(json.loads(setup.split("/", 1)[1]) == fixture["stock"], "different inventory definitions")
            unlock = actor == "alice"
            payment = ["item_taken", "item_opened"] if unlock else ["item_opened", "item_taken"]
            events = (["item_container_changed"]*5 + ["item_given"]*2 + ["item_opened", "item_given", "item_closed",
                      "claim_released"] + payment + ("object_used state_changed claim_released item_moved item_closed "
                      "object_used state_changed claim_released item_opened item_moved item_closed object_used state_changed").split())
            failures = [("open", "stale_revision"), ("open", "stale_offer" if index >= 4 else "stale_revision"),
                        ("stock", "access_expired"), ("old_take", "stale_offer")] + [("stale_stock", "access_expired")]*2
            case = ledger(db, scope, "setup open stock take refill sweep".split(), events, failures)
            require(case["logical_ms"] == [0], "inventory clock")
            outcome = "unlock" if unlock else "break"
            ordered.append(outcome)
            outcomes[outcome] = case["events"]
    require(ordered == ["unlock", "unlock", "break", "break", "unlock", "break"], "arbitration differs")
    return dict(disconnect=leaves, winners=ordered, events=outcomes, committed=case["committed"], receipts_per_round=12,
                replayed=6, authorized_views=48, live_leases=0, logical_ms=[0])


def service(folder):
    data, net = network(folder, "listen", True)
    require(data["pending"] == dict(revision=4, receipts=4, gold=19, phase="reconciling", dispatches=1, quest="active", events=5)
            and read(net / "Original.json") == dict(dispatch="crossing", operation="ticket", player="alice", fare=5)
            and not (net / "Dispatched.json").exists() and narrative.lookup(folder / "office.db") == data["office"]
            == dict(dispatch="crossing", player="alice", fare=5, receipt="seat_one"), "service interruption")
    saved = read(folder / "first/Saved/ESGNet/Intent.json")
    require(all(data[name]["public_reason"] == "aboard" and data[name]["calls"] == int(name == "host")
                for name in ("guest", "host")) and
            narrative.check_world(net / "host.db", saved, data["request"], True) == data["settled"], "service outcome")
    with database(net) as db:
        require(db.execute("SELECT world_id,epoch FROM esql_meta").fetchall() == [(saved["world"], saved["epoch"])],
                "service rebound to another world")
        proof = ledger(db, "voyage", "setup offer guest dispatch rejoin settle observer paid guest advance credit".split(),
                       ("fact_changed quest_started dialogue_started dialogue_started dialogue_option_selected fact_changed "
                        "dialogue_ended dialogue_ended dialogue_completed quest_step_done quest_step_skipped quest_step_skipped quest_done").split())
    return dict(proof, dispatches=1, balance_before=19, balance_after=14, quest="done")


def scenario(trace):
    rows = read(trace)["histories"]["survey"]
    final = next(r["output"] for r in rows if r["request"] == "resolve")
    samples = [r["output"]["value"] for r in rows[-4:]]
    events = [e for step in rows for e in step["events"]]
    expected = ["scenario_started", "phase_entered"] + ["fact_changed"]*2 + ["checkpoint_resumed"] + \
        ["fact_changed"]*33 + ["phase_resolved"] + ["fact_changed"]*4 + ["participant_resolved"]*3 + ["scenario_settled"]
    require([e["event"] for e in events] == expected and all(e["at"] == 0 for e in events) and
            final["definition"]["seed"] == 772 and final["epoch"] == 2 and samples == [13, 13, 12, 1], "survey trace")
    town = [e for e in read(Path(str(trace)+".town.json")) if "event" in e]
    payroll = ["fact_changed"] + ["activity_changed"]*5 + ["fact_changed", "simulation_boundary"] + \
        ["activity_changed", "simulation_boundary"]*2 + ["interval_settled"]
    require([e["event"] for e in town] == payroll, "production and payroll order")
    return (dict(decisions=len(rows), events=expected, seed=772, versions=[1, 2], sites=13, credits=samples[:3],
                 logical_ms=[0], blocked=["no_assignment", "stale_attempt"]),
            dict(events=payroll, logical_ms=[0, 100, 200, 300], paid=15, debt=7, remaining=0))


def verify(paths, catalog):
    metrics = automation(read(paths["report"]), catalog, paths["trace"])
    imported, town = scenario(paths["trace"])
    proof = dict(private_survey=imported, town=town, survey=packaged(paths["survey"]),
                 mining=mining(paths["actions"]), service=service(paths["narrative"]))
    proof["transfer"], proof["depot"] = visit(paths["world"])
    proof["custody"] = custody(paths["public_inventory"], None)
    require(proof["custody"] == custody(paths["private_inventory"], catalog), "public and imported custody differ")
    return dict(format=1, component_checks="verified", release_ready=False, markers=metrics, evidence=proof,
                journeys={name: dict(tests=tests.split(), evidence=refs, gaps=gaps)
                          for name, (tests, refs, gaps) in CASES.items()},
                common_gaps=["No paired complete event histories with interruption and uninterrupted controls.",
                             "No full-journey late observer or unavailable provider comparison.",
                             "No gameplay project playback or remote platform verification."])


# Ordering here is the published case number in the runtime plan.
PAIRED_TESTS = {
    "research": "Journeys.ResearchSQL",
    "workshop": "Journeys.WorkshopSQL",
    "extraction": "Scenarios.JourneyExtraction",
    "settlement": "Rules.JourneySettlement",
    "relocation": "Simulation.JourneyMachine",
}


def paired_outcome(case, variant, facts):
    """Check business invariants independently of the two histories agreeing."""
    if case == "research":
        rounds = variant["initial"]["ammo"]
        require(facts["rank"]["purchased"] == 1 and facts["ammo"]["units"] == rounds - 1
                and facts["ammo"]["generation"] == 2 and facts["status"]["settled"] == 1
                and facts["status"]["phase"] == "released" and facts["signal_pooled"] == 0
                and all(facts["signal_" + k] > 0 for k in ("alpha", "beta", "gamma"))
                and facts["gold_alice"] == 20 and facts["energy_alice"] == 0, "purchase or targeting mismatch")
        return dict(targets=3, recycled_hits=facts["signal_pooled"], rounds_used=rounds - facts["ammo"]["units"])
    if case == "workshop":
        price = variant["upgrade"]
        bars = price["bars"]
        require(facts["blade"]["container"] == "bag" and facts["ward"]["container"] == "tray"
                and facts["ward"]["cost"] == 4 and facts["ward"]["count"] == 1
                and facts["lot"]["count"] == 5 - bars and facts["blade"]["quality"] == price["level"]
                and facts["stack_1"]["count"] == bars and facts["stack_1"]["cost"] == 17 * bars // 5
                and facts["lot"]["cost"] + facts["stack_1"]["cost"] == 17
                and facts["gold"] == price["gold"] and facts["claim"]["status"] == "refunded"
                and facts["moved"]["status"] == "forfeited" and facts["moved"]["reason"] == "target_changed"
                and "draw" not in facts["moved"], "portable custody or fee mismatch")
        return dict(gold_returned=facts["gold"], fee_units_returned=facts["stack_1"]["count"], protection_cost=facts["ward"]["cost"],
                    moved_target_rolled="draw" in facts["moved"])
    if case == "extraction":
        live, copy = facts["live"], facts["copy"]
        require(live["inventory"] == 6 and copy["inventory"] == 2 and live["day"] == 1 and copy["day"] == 0
                and live["owner"] != copy["owner"] and live["cargo"] == "claimable"
                and copy["cargo"] == "forfeited", "save-copy custody or handoff mismatch")
        return dict(live=live["inventory"], save_copy=copy["inventory"], handoff=live["owner"] != copy["owner"])
    if case == "settlement":
        commission = variant["initial"]["commission"]
        require(facts["sales"] == 1 and facts["debt"] == 7 and facts["paid"] == 15 + commission
                and facts["income"] == 90 - commission and facts["vouchers"] == 3
                and facts["repeat_pending"] is True and facts["buyer_funds"] == 0
                and facts["delivered"] == 1 and facts["prior_claim"] == "voucher" and facts["receipt"] == "sale_once",
                "payroll, recount or repeat mismatch")
        return {k: facts[k] for k in ("sales", "debt", "paid", "income", "vouchers", "repeat_pending")}
    require(case == "relocation", "unknown journey")
    end = facts["production"]
    require(facts["shipments"] == 1 and facts["inventory"] == 4 and end["balance"] == 11
            and end["applied"] == end["admitted"] == 2 and end["credited"] == 4
            and not end.get("pending") and not end.get("closed"), "relocated machine custody mismatch")
    return dict(shipments=facts["shipments"], delivered=facts["inventory"], retained=end["balance"])


def canonical(value):
    # Python considers True and 1 equal. Compare JSON types as well as values.
    return json.dumps(value, sort_keys=True, allow_nan=False, separators=(",", ":")).encode()


def ordered_trace(control):
    # Archive only protocol labels and relative ordinals. Never publish payloads,
    # issuer identities, inputs, world IDs, private reasons or imported rows.
    issuers, branches = {}, {}
    cursor, timeline = 0, []
    for row in control["receipts"]:
        issuer = issuers.setdefault(row["issuer"], len(issuers))
        branch = row.get("branch", row.get("scope"))
        ledger = branches.setdefault(branch, len(branches))
        end = cursor + row["events"]
        names = [e["event"] for e in control["events"][cursor:end]]
        require(all(re.fullmatch(r"[a-z][a-z0-9_]{0,63}", name) for name in names), "invalid event name")
        timeline.append([row["at"], ledger, issuer, row["revision"], row["accepted"], names])
        cursor = end
    return timeline


def paired_variant(case, variant):
    control, interrupted = variant["control"], variant["interrupted"]
    checks = variant["checks"]
    require(all(checks.get(k) is True for k in ("retry", "reopen", "late_observer", "missing_provider"))
            and all(v is True for v in checks.values()), case + " missing interruption evidence")
    require(canonical(control) == canonical(interrupted), case + " ordered histories differ")
    require(all(variant.get(k, control.get(k)) for k in ("version", "initial", "random")),
            case + " missing replay metadata")
    events, receipts, facts = (control[k] for k in ("events", "receipts", "facts"))
    require(isinstance(events, list) and events and isinstance(receipts, list) and receipts
            and isinstance(facts, dict) and facts, case + " empty comparison")
    require(all(isinstance(row, dict) and row.get("request") and type(row.get("at")) is int and row["at"] >= 0
                and type(row.get("revision")) is int and row["revision"] >= 0 and type(row.get("accepted")) is bool
                and row["accepted"] == (row.get("reason") == "") and "output" in row for row in receipts),
            case + " invalid receipt")
    require(all(isinstance(row, dict) and row.get("event") and type(row.get("at")) is int and row["at"] >= 0
                and type(row.get("seq")) is int and row["seq"] > 0 for row in events), case + " invalid event")
    # Scopes and save branches have independent revisions. Never impose a global sequence on them.
    cursor = 0
    requests = set()
    for receipt in receipts:
        count = receipt["events"]
        require(type(count) is int and 0 <= count <= len(events) - cursor and (receipt["accepted"] or not count),
                case + " inconsistent event count")
        key = (receipt.get("branch"), receipt.get("scope"), receipt["issuer"], receipt["request"])
        require(key not in requests and receipt["input"], case + " duplicate or missing intent")
        requests.add(key)
        for event in events[cursor:cursor + count]:
            require(event["at"] == receipt["at"] and event.get("journey_request", key[-1]) == key[-1]
                    and event.get("journey_branch", key[0]) == key[0], case + " event attributed to wrong receipt")
        cursor += count
    require(cursor == len(events), case + " missing receipt")
    if case == "settlement":
        require([e["seq"] for e in events] == list(range(1, len(events) + 1)), "sale event order")
    return dict(events=len(events), receipts=len(receipts), refusals=sum(not r["accepted"] for r in receipts),
                timeline=ordered_trace(control), control_sha256=sha256(canonical(control)).hexdigest(),
                interrupted_sha256=sha256(canonical(interrupted)).hexdigest(),
                outcome=paired_outcome(case, variant, facts))


def paired(report, prefix):
    rows = report["tests"]
    require(report["succeeded"] == len(rows) == len({row["fullTestPath"] for row in rows})
            and all(report[k] == 0 for k in ("failed", "succeededWithWarnings", "notRun", "inProcess"))
            and all(row["state"] == "Success" and not row["errors"] and not row["warnings"] for row in rows),
            "incomplete or duplicate automation result")
    by_path = {row["fullTestPath"]: row for row in rows}
    result = {}
    for number, (case, path) in enumerate(PAIRED_TESTS.items(), 1):
        test = by_path.get(PREFIX + path)
        require(test is not None, case + " test missing")
        raw = Path(f"{prefix}.{number}.json").read_bytes()
        messages = [e["event"]["message"] for e in test["entries"]]
        marker = f"ESGJourney{number} public=1 private=1 crc32={zlib.crc32(raw):08x}"
        require([s for s in messages if s.startswith("ESGJourney")] == [marker]
                and not any(re.search(r"(?i)skipped |requires |supply -esg|fixture unavailable", m) for m in messages),
                case + " unmatched report or skipped input")
        data = decode(raw)
        require(set(data) == {"public", "private"} and data["public"] != data["private"],
                case + " expected two distinct inputs")
        result[case] = {key: paired_variant(case, data[key]) for key in ("public", "private")}
    return dict(format=2, runtime_pairs="verified", cases=len(result), variants=2 * len(result),
                timeline_columns=["at_ms", "ledger", "issuer", "revision", "accepted", "ordered_events"],
                histories=4 * len(result), journeys=result, release_ready=False,
                scope="One-machine Unreal runtime. Private catalog adapters and public examples. "
                      "Platform networking, live project maps, editor geometry and production approval remain separate.")


def prepare(root, catalog, plan):
    """Use the owning converters. No extraction path is part of a distributed test."""
    tools = Path(__file__).resolve().parent
    root = root.resolve()
    source = catalog.resolve(strict=True)
    document = plan.resolve(strict=True)
    require(source.is_dir() and document.is_file() and not root.is_relative_to(tools.parent)
            and not root.is_relative_to(source), "use a private scratch directory outside plugin and catalog")
    root.mkdir(parents=True, exist_ok=True)
    require(not any(root.iterdir()), "use an empty directory for journey inputs")
    for tool, output in (("convert_progression", "Atlas"), ("convert_actions", "Actions"),
                         ("convert_workshop", "Workshop"), ("narrative_fixture", "Narrative"),
                         ("convert_loot", "Loot"), ("world_fixture", "World")):
        args = [sys.executable, "-B", str(tools / (tool + ".py")), str(source)]
        if tool == "convert_loot":
            args.append(str(document))
        status = subprocess.run([*args, str(root / (output + ".json"))],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        require(status.returncode == 0, "could not prepare " + output + ". Run " + tool + ".py privately for details")
    with (root / "Inventory.json").open("x", encoding="utf-8") as stream:
        json.dump(inventory.fixture(source), stream, allow_nan=False, separators=(",", ":"))


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("root", type=Path, help="Disposable acceptance directory")
    cli.add_argument("--catalog", type=Path, help="Trusted SQL/Database directory for the component checks")
    cli.add_argument("--prepare", type=Path, metavar="PLAN.html", help="Extract the seven private inputs into an empty root")
    cli.add_argument("--paired", type=Path, metavar="PREFIX", help="Check all five native pairs from an ESGJourneyTrace prefix")
    cli.add_argument("--reference", type=Path, help="Compare all paired outcomes and trace digests with a saved reference")
    cli.add_argument("--out", type=Path, help="Create a new sanitized JSON file outside source control")
    for name, default in DEFAULTS.items():
        cli.add_argument("--" + name.replace("_", "-"), type=Path, default=Path(default), help=f"Default {default}")
    args = cli.parse_args()
    try:
        if args.prepare:
            if not args.catalog or args.paired or args.out or args.reference:
                cli.error("--prepare needs --catalog and cannot verify an existing run")
            prepare(args.root, args.catalog, args.prepare)
            print("Prepared seven private journey inputs.")
            return
        paths = {name: args.root / getattr(args, name) for name in DEFAULTS}
        if args.paired:
            result = paired(read(paths["report"]), args.root / args.paired)
            if args.reference:
                require(canonical(result) == canonical(read(args.reference)), "paired reference differs")
        else:
            if args.reference:
                cli.error("--reference requires --paired")
            if not args.catalog:
                cli.error("component checks require --catalog")
            result = verify(paths, args.catalog)
        body = json.dumps(result, indent=2, allow_nan=False) + "\n"
        if args.out:
            with args.out.open("x", encoding="utf-8") as output:
                output.write(body)
            if args.paired:
                print("Verified all five paired runtime journeys across ten variants and twenty histories.")
            else:
                print("Verified the evidence for five partial journeys. See the remaining gaps in the output.")
        else:
            print(body, end="")
    except EvidenceError as error:
        cli.error(str(error))
    except (OSError, ValueError, RuntimeError, KeyError, TypeError, IndexError, AttributeError, sqlite3.Error) as error:
        # Private paths, catalog names, IDs and request bodies can be embedded in
        # the original exception. Surface only the failing check's location.
        where = error.__traceback__
        while where.tb_next:
            where = where.tb_next
        cli.error(f"Evidence rejected by {where.tb_frame.f_code.co_name} at line {where.tb_lineno} ({type(error).__name__})")


if __name__ == "__main__":
    main()
