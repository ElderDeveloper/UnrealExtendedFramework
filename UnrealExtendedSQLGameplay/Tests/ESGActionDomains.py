"""Independent read-only verification of the controller's four additional action domains."""
from collections import Counter
import json


def verify(db, results):
    def need(test, note):
        if not test:
            raise RuntimeError("Action domains. " + note)

    host, guest = results["host"], results["guest"]
    names = ["fish"] * 2 + ["harvest"] * 3 + ["cast"] * 2 + ["manufacture"] * 2
    need(host["domain_calls"] == len(names) and host["domain_replays"] == 39 and guest["domain_replays"] == len(names),
         "Missing host or guest retry")
    views = guest["domains"]
    need(host["domains"] == views and len(views) == len(names), "Missing or mismatched guest completion")
    revision, = db.execute("SELECT revision FROM rule_scope WHERE scope='domains'").fetchone()
    facts = {(owner, key): value for owner, key, value in db.execute(
        "SELECT owner,fact,amount FROM rule_fact WHERE scope='domains'")}
    expected = {("miner", name): 4 - visits for name, visits in Counter(names).items()}
    expected["miner", "heat"] = 12
    need(facts == expected, "Incorrect charge or spell reward")
    records = {(family, key): json.loads(value)["v"] for family, key, value in db.execute(
        "SELECT family,entity,body FROM rule_record WHERE scope='domains' AND module='dynamic_actions'")}
    kit = records["sources", "miner|host|kit"]
    need(records["holders", "miner"]["input_revision"] == 18 and kit["revision"] == 18 and not kit.get("grants"), "A gear change failed")
    receipts = {key: (data, json.loads(answer)) for key, data, answer in db.execute(
        "SELECT request,input,outcome FROM rule_receipt WHERE scope='domains' AND issuer='miner'")}
    ordered = ["setup"]
    activations = {f"{name}_{i}" for i, name in enumerate(names)}
    # An ended action leaves a small result. Nothing of it runs or waits any more.
    need({k for family, k in records if family == "closed"} == activations, "Missing or duplicate activation")
    need(not any(family == "activations" for family, _ in records), "An ended action is still there")
    for i, (name, view) in enumerate(zip(names, views)):
        key = f"{name}_{i}"
        if i:
            ordered.append("restore_" + key)
        original = [k for k in receipts if k.startswith("guest_") and k.split("_")[-1].lower() == view["request"].lower()]
        need(len(original) == 1, key + " original request")
        version, data = receipts[original[0]][0].split("/", 1)
        intent = json.loads(data)
        need(int(version) == len(ordered) and intent.pop("world", "") and
             intent == dict(verb="dynamic_start", target=name, version=1, selection=i+1), key + " bad slot or stale input")
        ordered.extend([original[0], "remove_" + key, "resolve_" + key])
        jobs = 6 if name == "cast" else 0
        ordered.extend(f"job_{key}_{j}" for j in range(jobs))
        need(view["revision"] == len(ordered) and view["sequence"] == i+1, key + " late owner view")
        row = records["closed", key]
        fields = dict(issuer="miner", phase="completed", revision=2, input_slot="tool", input_generation=4, sequence=i+1,
                      ordinal=1, settled=1, definition_revision=1, input_revision=2*i+1)
        need(all(row.get(k) == v for k, v in fields.items()) and row.get("through", 0) == row.get("queued", 0) == jobs
             and not any(row.get(k) for k in ("build", "branches", "pending", "outbox", "budgets")),
             key + " pinned build, settlement or child queue")
    need(len(receipts) == revision == len(ordered) == 48 and set(ordered) == set(receipts), "Wrong number of commits")
    for i, key in enumerate(ordered, 1):
        answer = receipts[key][1]
        need(answer["accepted"] and answer["revision"] == i, key + " receipt order")
    log = [(e, json.loads(body)) for e, body in db.execute(
        "SELECT event,payload FROM rule_event WHERE scope='domains' ORDER BY seq")]
    counts = Counter(e for e, _ in log)
    for event in ("dynamic_started", "dynamic_completed", "dynamic_pulse_settled"):
        need(counts[event] == 9, event + " count")
    signals = [e for e, _ in log if e in names or e == "bonus"]
    need(signals == ["fish"] * 4 + ["harvest"] * 4 + ["bonus", "harvest"] + ["cast"] * 4 + ["manufacture"] * 4,
         "Wrong double reward or fifth harvest")
    for event in ("dynamic_trigger_queued", "dynamic_trigger_settled"):
        need([v["event_id"] for e, v in log if e == event] == list(range(1, 7)) * 2, event + " order")
    need([v["generation"] for e, v in log if e == "dynamic_trigger_queued"] == [1, 1, 2, 2, 3, 3] * 2,
         "Deferred generations escaped their activation")
    results["durable"]["domains"] = dict(revision=revision, activations=len(names), charges=len(names), calls=counts["dynamic_started"],
                                         host_replays=39, guest_replays=9, signals=dict(Counter(signals)),
                                         deferred=counts["dynamic_trigger_settled"], heat=facts["miner", "heat"])
