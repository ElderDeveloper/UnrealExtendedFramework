"""Build the optional private Scenarios and Simulation fixture from trusted SQL scripts.

Only the in-memory script database is opened. Keep the result and any test
traces outside the source trees, cooked game and distributable plugin.
"""
import argparse
from collections import Counter
from decimal import Decimal
import hashlib
import json
from pathlib import Path
import sqlite3
from contextlib import closing

TABLES = ("rift_challenge", "city_minigame", "city_chapter_limit", "config",
          "town_routine", "town_role", "town_slot_type", "town_slot")


def read(root):
    digest = hashlib.sha256()
    with closing(sqlite3.connect(":memory:")) as db:
        db.row_factory = sqlite3.Row
        db.set_authorizer(lambda op, *args: sqlite3.SQLITE_DENY if op in
                          (sqlite3.SQLITE_ATTACH, sqlite3.SQLITE_DETACH, sqlite3.SQLITE_PRAGMA) else sqlite3.SQLITE_OK)
        for table in TABLES:
            raw = (root / table / (table + ".sql")).read_bytes()
            digest.update(table.encode("ascii") + b"\0" + hashlib.sha256(raw).digest())
            db.executescript(raw.decode("utf-8-sig"))
        return {table: [dict(row) for row in db.execute(f'SELECT * FROM "{table}" ORDER BY 1')]
                for table in TABLES}, digest.hexdigest()


def action(name, **params):
    return dict(do=name, **params)


def change(amount, owner="alice", key="gold"):
    return action("rule_change", key=key, owner=owner, amount=amount)


def case(name, kind):
    steps = []

    def add(key, *plans, actor="alice", at=0, deny="", expect=None, shuffle=None, restart=False):
        plan = plans[0] if len(plans) == 1 else dict(do=plans)
        step = dict(key=key, actor=actor, now=at, reason=deny, expect=expect or {}, restart=restart,
                    plan=json.dumps(plan, separators=(",", ":")))
        if shuffle is not None:
            step["shuffled"] = json.dumps(shuffle, separators=(",", ":"))
        steps.append(step)

    return dict(name=name, kind=kind, steps=steps), add


def challenge(rows):
    quests = {row["challenge_id"]: row for row in rows if row["kind"] == "quest"}
    cards = {row["challenge_id"]: row for row in rows if row["kind"] == "card"}
    fits, needs, sites = {}, {}, {}
    for card, row in cards.items():
        quest, = json.loads(row["fits_json"])
        if (quests[quest]["quest_type"] != row["quest_type"] or quests[quest]["slots"] != 1
                or row["start"] not in ("enter", "use") or not row["done"]):
            raise ValueError(f"Unsupported quest binding {card}")
        # The project accepts any one site tag. Exercise one permitted tag and
        # constrain the rift-specific cards to their own deployment.
        tags = json.loads(row["site_tags_json"])[:1]
        if row["rift_id"]:
            tags.append(row["rift_id"])
        if not tags:
            raise ValueError(f"Missing site tag {card}")
        fits[card] = dict(quest=quest, start=row["start"], done=row["done"], tags=tags)
        needs[card] = dict(tags=tags, shuffle=True)
        sites["s_" + card] = dict(tags=tags)
    if set(q["quest"] for q in fits.values()) != set(quests):
        raise ValueError("Every quest needs coverage")
    lost = next(c for c, row in cards.items() if row["rift_id"])
    del sites["s_" + lost]
    needs[lost]["alternate"] = ["spare"]
    fork = action("scenario_fork", run="survey", fork="qualifiers", sequence=40, checks=2048,
                  branches={c: 1 for c in cards}, needs=needs, sites=sites,
                  on_success=[change(1, key="completed")])
    record, add = case("survey", "survey")
    record.update(bindings=fits, lost=lost, quests=len(quests))
    add("roster", action("scenario_create", run="survey", seed=772, seats=3, late_phase="camp", version=1),
        action("scenario_join", run="survey", participant="pilot", roster=1))
    add("observer", action("scenario_join", run="survey", participant="viewer", role="spectator", roster=2),
        action("scenario_ready", run="survey", participant="viewer", roster=3), actor="bob")
    add("launch", action("scenario_ready", run="survey", participant="pilot", roster=3),
        action("scenario_start", run="survey", roster=3, sequence=40))
    add("missing", fork, deny="no_assignment")
    sites["fallback"] = dict(tags=["spare"])
    add("assign", fork, shuffle=dict(fork, sites=dict(reversed(list(sites.items())))),
        expect={f"branches.{lost}.alternate": True, f"branches.{lost}.site": "fallback"}, restart=True)
    add("checkpoint", action("scenario_checkpoint", run="survey"))
    names = list(cards)
    # Shared expedition credit includes the spectator. A newly admitted member
    # may receive subsequent credit only. The host owns these participant sets.
    def report(card, index, actors, epoch):
        return [action("scenario_evidence", run="survey", fork="qualifiers", branch=card, epoch=epoch,
                       cause=41 + index, success=True, attempt=1),
                *[change(1, owner, "earned") for owner in actors]]
    early = report(names[0], 0, ["alice", "bob"], 1)
    add("earned", *early, restart=True)
    add("late_entry", action("scenario_join", run="survey", participant="mate", roster=3,
                             phase="camp", sequence=42), actor="carol")
    add("upgrade", action("scenario_checkpoint", run="survey", resume=True, number=1, to_version=2,
                          rename={"qualifiers": {names[-1]: "relocated"}}), restart=True,
        expect={"version": 2, "epoch": 2, "forks.qualifiers.last_cause": 41,
                f"forks.qualifiers.branches.{names[0]}.state": "success"})
    add("previous", *report(names[0], 0, ["alice", "bob"], 2), deny="stale_attempt")
    add("seal", action("scenario_evidence", run="survey", fork="qualifiers", epoch=2, seal=True,
                      cause=40 + len(names)))
    names[-1] = "relocated"
    add("finish", *(step for i, card in enumerate(names[1:], 1)
                    for step in report(card, i, ["alice", "bob", "carol"], 2)), restart=True)
    add("resolve", action("scenario_settle", run="survey", epoch=2, success=True), restart=True)
    add("review", action("scenario_inspect", run="survey"))
    for actor in ("alice", "bob", "carol"):
        add(actor, action("rule_read", owner=actor, key="earned"), expect={"value": len(cards) - (actor == "carol")})
    add("one", action("rule_read", key="completed"), expect={"value": 1})
    return record


def house(rules, amount, config):
    """One winning source-defined outcome. Stake and payout are whole units."""
    game = rules["game"]
    if game == "symbols":
        return amount * (1 + rules["pays"][0])
    if game == "wheel":
        segment = next(s for s in rules["segments"] if s["pays"] > 0)
        return amount * (1 + segment["pays"])
    if game == "race":
        p = Decimal(str(rules["chances"][0]))
        edge = Decimal(config[rules["margin"]["config"]])
    elif game == "ladder":
        # First card is the middle rank. Call higher and cash out after a win.
        high = rules["ranks"] - rules["ranks"] // 2
        p = Decimal(high * rules["copies"]) / (rules["ranks"] * rules["copies"] - 1)
        edge = Decimal(config[rules["edge"]["config"]])
    else:
        raise ValueError(f"Unknown house outcome {game}")
    step = Decimal(str(rules["round_to"]))
    multiple = ((1 - edge) / p // step) * step
    if game == "ladder":
        multiple = min(multiple, Decimal(config[rules["max_mult"]["config"]]))
    return int(multiple * amount)


def tournament(row, config, limit):
    name, policy = row["minigame_id"], row["stake_policy"]
    rules = json.loads(row["rules_json"])
    if not row["is_enabled"] or policy not in {"none", "pool", "house"}:
        raise ValueError(f"Unhandled game {name}")
    record, add = case(name, policy)
    entry = row["entry_gold"]
    seats = row["max_seats"]
    add("enter", change(1000), change(1000, "bank"),
        action("scenario_create", run=name, seats=seats, admission=[change(-entry)] if entry else []),
        action("scenario_join", run=name, roster=1, participant="pilot"))
    if seats > 1:
        add("tie", action("scenario_join", run=name, roster=2, participant="other"),
            action("scenario_ready", run=name, participant="other", roster=3), actor="bob")
    roster = 3 if seats > 1 else 2
    add("ready", action("scenario_ready", run=name, participant="pilot", roster=roster),
        action("scenario_start", run=name, roster=roster))
    duration = max(1, round(1000 * rules.get("bet_seconds", row["round_seconds"])))
    if policy == "none":
        add("heat", action("scenario_fork", run=name, fork="heat", branches={"finish": 1}, duration=duration))
        add("result", action("scenario_evidence", run=name, fork="heat", branch="finish", cause=1, attempt=1,
                             success=True), at=duration, expect={"state": "success"}, restart=True)
        add("complete", action("scenario_settle", run=name, success=True), at=duration, restart=True)
        add("balance", action("rule_read", key="gold"), at=duration, expect={"value": 1000 - entry})
        return record
    ante = rules.get("ante", 10)
    if isinstance(ante, dict):
        ante = int(config[ante["config"]]) if "config" in ante else limit[ante["chapter"]]
    if not 0 < ante <= limit["max_stake"]:
        raise ValueError(f"Invalid stake {name}")
    rate = int(Decimal(config["city.pool_rake"]) * 10000) if policy == "pool" else 0
    sponsor = ante if policy == "pool" else house(rules, ante, config) - ante
    payout = ante + sponsor - ante * rate // 10000
    if sponsor < 0 or payout - ante > limit["period_win_cap"]:
        raise ValueError(f"Unaffordable prize {name}")

    def stake(key, heat, paid):
        return action("scenario_stake", run=name, round=heat, participant="pilot", stake=key,
                      debit="d_" + key, amount=ante, choice="red", **({"payment": [change(-ante)]} if paid else {}))

    def claim(key, amount, blocked=False):
        return action("scenario_claim", stake=key, asset="gold", amount=amount,
                      payment=[change(amount)] + ([change(-1, key="space")] if blocked else []))

    add("stake", action("scenario_open_round", run=name, round="heat", cutoff=duration, asset="gold",
                        fee_bps=rate, sponsor=sponsor, funding=[change(-sponsor, "bank")]),
        stake("first", "heat", True))
    add("settled", action("scenario_settle_round", run=name, round="heat", winners=["red", "free"]),
        at=duration, expect={"claims": payout, "fee": ante * rate // 10000, "retained": 0}, restart=True)
    add("win", claim("first", payout), at=duration, restart=True)
    add("later", action("scenario_open_round", run=name, round="another", cutoff=duration * 2, asset="gold"),
        stake("held", "another", True), stake("pending", "another", False), at=duration)
    add("closed", action("scenario_lock_round", run=name, round="another"), at=duration * 2, restart=True)
    add("late", change(-ante), action("scenario_confirm_debit", stake="pending", debit="d_pending",
                                    participant="pilot", amount=ante, paid=True),
        at=duration * 2, expect={"state": "refund_due", "claim": ante}, restart=True)
    add("void", action("scenario_member", run=name, action="disconnect", participant="pilot", life=1),
        action("scenario_void_round", run=name, round="another"), at=duration * 2,
        expect={"claims": ante, "late_refunds": ante}, restart=True)
    add("blocked", claim("held", ante, True), at=duration * 2, deny="insufficient", restart=True)
    add("owed", action("scenario_claim_status", stake="held"), at=duration * 2,
        expect={"state": "refund_due", "delivered": False, "claim": ante})
    add("return", action("scenario_member", run=name, action="reconnect", participant="pilot", life=1),
        claim("held", ante), claim("pending", ante), at=duration * 2, restart=True)
    add("duplicate", claim("first", payout), at=duration * 2, deny="claim_unavailable")
    add("complete", action("scenario_settle", run=name, success=True), at=duration * 2, restart=True)
    add("balance", action("rule_read", key="gold"), at=duration * 2, expect={"value": 1000 - entry - ante + payout})
    add("bank", action("rule_read", key="gold", owner="bank"), at=duration * 2, expect={"value": 1000 - sponsor})
    add("free", action("rule_read", key="gold", owner="bob"), at=duration * 2, expect={"value": 0})
    return record


def town(db, config):
    jobs = {r["role_id"]: json.loads(r["job_json"]) for r in db["town_role"] if r["source"] == "staff"}
    role, = [k for k, v in jobs.items() if v["pay"].get("cut") == "staff.cut_clerk"]
    job = jobs[role]
    worker = job["from_roles"][0]
    rows = [r for r in db["town_routine"] if r["role_id"] == worker]
    steps = sorted({r["step"] for r in rows})
    if steps != list(range(1, len(steps) + 1)) or len(steps) != 4 or any(json.loads(r["gate_json"]) for r in rows):
        raise ValueError("Expected a four-step ungated hire routine")
    groups = [{} for _ in steps]
    rename = {}
    types = {r["slot_type"] for r in db["town_slot_type"]}
    places = {r["slot_id"]: r for r in db["town_slot"]}
    supported = set()
    for row in rows:
        key = row["routine_id"]
        weight, chance = round(1000 * row["weight"]), round(1000000 * row["chance"])
        if not 0 < weight <= 1000000 or not 0 <= chance <= 1000000:
            raise ValueError(f"Invalid weights {key}")
        groups[row["step"] - 1][key] = dict(weight=weight, chance=chance)
        rename[key] = key + "_updated"
        supported.update(json.loads(row["slot_types_json"]))
    if not supported <= types:
        raise ValueError("Missing slot type")
    for key, row in places.items():
        other = places.get(row["pair_slot"])
        if (row["slot_type"] in supported and other and other["pair_slot"] == key
                and row["slot_type"] == other["slot_type"] and not json.loads(row["gate_json"])
                and not json.loads(other["gate_json"])):
            pair = [key, row["pair_slot"]]
            break
    else:
        raise ValueError("No reciprocal pair for this hire")
    pay = int(100 * Decimal(config[job["pay"]["cut"]]))
    return dict(role=role, source=worker, routine=groups, rename=rename, seats=pair, commission=pay,
                post=job["post"], duty=job["duties"][0], rows=len(rows))


def compile_world(root):
    db, digest = read(root)
    config = {r["config_key"]: r["value"] for r in db["config"]}
    limit = max(db["city_chapter_limit"], key=lambda r: r["chapter"])
    games = [tournament(row, config, limit) for row in db["city_minigame"]]
    run = challenge(db["rift_challenge"])
    stats = Counter(g["kind"] for g in games)
    if (len(games), stats["house"], run["quests"], len(run["bindings"])) != (16, 4, 12, 13):
        raise ValueError("Review current world coverage before changing the matrix")
    return dict(version=1, source=digest, cases=[run, *games], town=town(db, config))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Trusted SQL/Database directory")
    parser.add_argument("output", type=Path, help="New private JSON file outside the game and plugin")
    args = parser.parse_args()
    source = args.source.resolve(strict=True)
    output = args.output.resolve()
    if any(output.is_relative_to(root) for root in (source.parent.parent, Path(__file__).resolve().parents[1])):
        parser.error("Place private comparison data outside the game and plugin")
    result = compile_world(source)
    with output.open("x", encoding="utf-8") as stream:
        json.dump(result, stream, separators=(",", ":"), allow_nan=False)
    print(f"12 quests, 13 cards, 16 games, {result['town']['rows']} hire routines. Source {result['source']}")


if __name__ == "__main__":
    main()
