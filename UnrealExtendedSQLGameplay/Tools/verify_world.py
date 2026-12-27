"""Reconcile the optional project archives with the source SQL and each event ledger."""
import argparse
from collections import Counter
import json
from pathlib import Path

import world_fixture


def require(ok, label):
    if not ok:
        raise ValueError(label)


def reconstruct(events, label):
    facts, count = {}, Counter()
    for seq, event in enumerate(events, 1):
        require(event["seq"] == seq, f"{label} event gap {seq}")
        count[event["event"]] += 1
        if event["event"] != "fact_changed":
            continue
        key = event["owner"], event["key"]
        require(event["before"] == facts.get(key, 0), f"{label} lost update {seq}")
        facts[key] = event["value"]
    return facts, count


def competition(case, rows):
    label = case["name"]
    require(len(rows) == len(case["steps"]), f"{label} incomplete history")
    outcomes, events, revision = {}, [], 0
    for step, row in zip(case["steps"], rows):
        key = row["request"]
        here = f"{label} {key}"
        require(key == step["key"] and key not in outcomes, f"{here} request mismatch")
        require(row["reason"] == step["reason"], f"{here} refusal")
        if row["reason"]:
            require(not row["events"] and not row["output"], f"{here} leaked failed consequences")
        else:
            revision += 1
        require(revision == row["revision"], f"{here} revision mismatch")
        outcomes[key] = row["output"]
        events.extend(row["events"])
        for path, wanted in step["expect"].items():
            value = row["output"]
            for part in path.split("."):
                value = value[part]
            require(value == wanted, f"{here} {path}")
    facts, count = reconstruct(events, label)
    require(count["scenario_settled"] == 1, f"{label} settlement count")
    if case["kind"] == "survey":
        start = outcomes["assign"]["branches"]
        end = outcomes["resolve"]["forks"]["qualifiers"]["branches"]
        require(len(start) == len(end) == len(case["bindings"]) == 13, "Survey coverage")
        require(len({v["site"] for v in start.values()}) == len(start), "Survey shared site")
        require(count["phase_resolved"] == count["checkpoint_resumed"] == 1, "Survey duplicate reward")
        for index, card in enumerate(case["bindings"], 1):
            original = start[card]
            decision = end[card if index < len(start) else "relocated"]
            require(decision["state"] == "success" and decision["cause"] == 40 + index
                    and decision["site"] == original["site"]
                    and decision["draw"] == original["draw"], f"Changed decision {card}")
        recipients = [row["owner"] for row in events
                      if row["event"] == "fact_changed" and row["key"] == "earned"]
        require(recipients == ["alice", "bob"] + ["alice", "bob", "carol"] * 12, "Credit crossed admission")
        for actor in ("alice", "bob", "carol"):
            require(facts[actor, "earned"] == outcomes[actor]["value"], f"Lost survey credit for {actor}")
        return 0
    require(facts["alice", "gold"] == outcomes["balance"]["value"], f"{label} wallet")
    if case["kind"] == "none":
        require(count["round_settled"] == 0, f"{label} unexpected stake")
        return 0
    first, last = outcomes["settled"], outcomes["void"]
    ante = outcomes["stake"]["amount"]
    require(first["claims"] + first["fee"] == ante + first["sponsor"] and first["retained"] == 0
            and outcomes["win"]["claim"] == first["claims"] and outcomes["win"]["delivered"],
            f"{label} initial pot")
    require(last["claims"] + last["late_refunds"] == 2 * ante and count["round_settled"] == 2
            and outcomes["return"]["delivered"] and not outcomes["owed"]["delivered"],
            f"{label} interrupted refund")
    setup = json.loads(case["steps"][0]["plan"])
    entry = -sum(step["amount"] for step in setup["do"][2]["admission"])
    require(facts["bank", "gold"] == outcomes["bank"]["value"] and not facts.get(("bob", "gold"))
            and facts["alice", "gold"] + facts["bank", "gold"] + first["fee"] + entry == 2000,
            f"{label} conservation")
    return int(first["claims"])


def verify_town(town, trace):
    events = [row for row in trace if "event" in row]
    facts, count = reconstruct(events, "town")
    require(facts["alice", "stock"] == trace[-1]["value"] == 0, "Stock not conserved")
    hire = [row for row in events if row.get("agent") == "hire"]
    require([row["logical_at"] for row in hire] == [0, 0, 100, 200, 300]
            and hire[0]["duty"] == "waiting" and hire[-1]["duty"] == "idle"
            and not hire[0].get("post") and not hire[-1].get("post")
            and all(row["post"] == town["post"] for row in hire[1:4])
            and [row["token"] for row in hire] == [2, 4, 5, 7, 8]
            and all(row["duty"] in town["rename"] for row in hire[1:3])
            and hire[3]["duty"] in town["rename"].values(), "Duty replay or migration mismatch")
    occupancy = [(row["reserved"], row["occupied"], row["value"]) for row in trace if "capacity" in row]
    require(occupancy == [(1, 0, 0)] * 2 + [(0, 1, 0)] * 4 + [(0, 0, 1)] * 2, "Paired occupancy mismatch")
    result = trace[-2]
    boundaries = [row for row in events if row["event"] == "simulation_boundary"]
    gross = sum(row["gross"] for row in boundaries)
    cut = town["commission"]
    require([(row["logical_at"], row["day"], row["paid"], row["income"], row["debt"]) for row in boundaries]
            == [(100, 1, cut, 100 - cut, 0), (200, 2, 5, 0, 7), (300, 2, 0, 0, 7)], "Changed wage order")
    require(result["closed"] and result["cursor"] == 300 and count["simulation_boundary"] == 3
            and result["sales"] == 1 and gross == 105 == result["paid"] + result["income"]
            and result["paid"] + result["debt"] == town["commission"] + 12, "Town revenue or debt mismatch")
    return len(events)


def verify(root, trace):
    source = world_fixture.compile_world(root)
    archive = json.loads(trace.read_bytes())
    require(source["source"] == archive["source"], "Different source release")
    history = archive["histories"]
    require(set(history) == {c["name"] for c in source["cases"]}, "Missing scenario")
    paid = sum(competition(case, history[case["name"]]) for case in source["cases"])
    events = verify_town(source["town"], json.loads(Path(str(trace) + ".town.json").read_bytes()))
    return {"decisions": sum(map(len, history.values())), "games": len(history) - 1, "first_heat_payouts": paid,
            "town_events": events, "source": source["source"]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Trusted SQL/Database directory")
    parser.add_argument("trace", type=Path, help="Private trace path used for both native tests")
    args = parser.parse_args()
    print(json.dumps(verify(args.source, args.trace)))
