"""Compile private authored SQLite scripts into a disposable host replay and a row audit.

Run with a trusted local catalog. No source connection or game save is opened.
Keep both outputs outside the game, plugin, and distributable host.
"""
import argparse
import hashlib
import json
import re
import sqlite3
from collections import Counter, defaultdict
from pathlib import Path

TABLES = ("dialogue", "dialogue_folder", "dialogue_section", "dialogue_node", "dialogue_text",
          "dialogue_edge", "dialogue_vocab", "loc_culture", "loc_text", "fame_milestone", "quest")


def read_scripts(root, tables=TABLES):
    db = sqlite3.connect(":memory:")
    # The compiler accepts schema and data statements only in the in-memory database.
    def authorize(op, first, second, schema, origin):
        if op in (sqlite3.SQLITE_ATTACH, sqlite3.SQLITE_DETACH, sqlite3.SQLITE_PRAGMA):
            return sqlite3.SQLITE_DENY
        return sqlite3.SQLITE_OK

    digest = hashlib.sha256()
    try:
        db.set_authorizer(authorize)
        db.row_factory = sqlite3.Row
        for name in tables:
            data = (root / name / (name + ".sql")).read_bytes()
            digest.update(name.encode("ascii") + b"\0" + hashlib.sha256(data).digest())
            db.executescript(data.decode("utf-8-sig"))
        return {name: [dict(row) for row in db.execute(f'SELECT * FROM "{name}" ORDER BY 1')]
                for name in tables}, digest.hexdigest()
    finally:
        db.close()


def snake(value):
    key = re.sub("[^a-z0-9]+", "_", re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", value).lower()).strip("_")
    if not key or not key[0].isalpha():
        raise ValueError(f"Unmappable identifier {value!r}")
    return key


def natural(value):
    return [int(part) if part.isdigit() else part for part in re.split("([0-9]+)", value.casefold())]


def chips(row):
    return [c for c in json.loads(row["when_json"]) if "is" in c]


def answer(question, params):
    # Sample host observations. These are never bound to a running game.
    if question == "building_level":
        return "yes" if params.get("level", 0) <= 1 else "no"
    return {"first_time": "yes", "in_trade": "yes", "trade_outcome": "none",
            "objective_status": "active", "quest_status": "done", "patience_out": "yes",
            "npc_knowledge_at_least": "yes", "tip": "yes", "temperament": "plain",
            "move_result": "neutral", "mood": "neutral", "insist_roll": "win"}.get(question)


def dialogue(data, audit):
    nodes = {n["node_id"]: n for n in data["dialogue_node"]}
    specs = {k: json.loads(n["data_json"]) for k, n in nodes.items()}
    quests = {q["quest_def_id"] for q in data["quest"]}
    vocab = {(r["family"], r["name"]): r for r in data["dialogue_vocab"]}
    domains = {n: [v["value"] for v in json.loads(r["answers_json"])]
               for (kind, n), r in vocab.items() if kind == "question"}
    missing = {k for k, spec in specs.items() if spec.get("params", {}).get("quest", "") not in quests | {""}}
    problems = [{"source": k, "issue": "missing_quest"} for k in sorted(missing)]
    outgoing, interrupts = defaultdict(list), defaultdict(list)
    edges = {}
    for row in data["dialogue_edge"]:
        src, dst, style = row["from_node"], row["to_node"], row["style"]
        if style == "note":
            status = "editor"
        elif nodes[src]["kind"] == "note" or nodes[dst]["kind"] == "note":
            problems.append({"source": row["edge_id"], "issue": "note_link"})
            status = "review"
        elif style in ("flow", "interrupt"):
            (outgoing if style == "flow" else interrupts)[src].append(row)
            status = style
        else:
            raise ValueError("Unknown edge style " + style)
        edges[row["edge_id"]] = status

    def order(e):
        target = nodes[e["to_node"]]
        return not chips(e), target["x"], target["y"], natural(e["edge_id"])

    for group in (outgoing, interrupts):
        for items in group.values():
            items.sort(key=order)

    def reachable(roots):
        visited, stack = set(), list(roots)
        while stack:
            key = stack.pop()
            if key not in visited:
                visited.add(key)
                stack.extend(e["to_node"] for e in outgoing[key] + interrupts[key])
        return visited

    starts = [k for k, n in nodes.items() if n["kind"] == "start"]
    uses = [k for k, spec in specs.items() if "used_as" in spec]
    active, known = reachable(starts), reachable(starts + uses)
    node_status = {}
    for key, n in nodes.items():
        kind = n["kind"]
        status = "editor" if kind == "note" else "entry" if key in active else "ambient" if key in known else "review"
        if status == "review":
            problems.append({"source": key, "issue": "unbound_" + kind})
        node_status[key] = status

    profiles = {}
    def test(key, chip):
        q = chip.get("q", specs[key].get("question"))
        params = chip.get("params", specs[key].get("params", {}))
        domain = domains[q]
        value = answer(q, params) or domain[0]
        profile_key = json.dumps([q, params], sort_keys=True)
        profiles[profile_key] = (domain.index(value), domain)
        return profile_key, [domain.index(v) for v in chip["is"]]

    def matches(key, terms):
        for term in terms:
            index, choices = test(key, term)
            if profiles[index][0] not in choices:
                return False
        return True

    catalog, groups, raw_texts = {}, defaultdict(lambda: defaultdict(list)), {}
    for row in sorted(data["dialogue_text"], key=lambda t: (t["sort"], natural(t["text_id"]))):
        ident, raw = row["text_id"], row["text"]
        namespace, key, words = json.loads("[" + raw.removeprefix("NSLOCTEXT(").removesuffix(")") + "]")
        if ident != key:
            raise ValueError(f"Localization key changed for {ident}")
        raw_texts[ident] = {"namespace": namespace, "key": key, "source": words}
        # Keep original strings and full groups in the private audit. The host fixture
        # supplies deterministic stand-ins for runtime-only formatting arguments.
        catalog[ident] = {"en": re.sub(r"\{([A-Za-z0-9_]+)\}", r"sample_\1", words)}
        tags = json.dumps([tag for tag in json.loads(row["tag_json"]) if "is" in tag], sort_keys=True)
        groups[row["node_id"], row["slot"]][tags].append(ident)

    unmatched = []
    def candidates(key, slot):
        sets = groups[key, slot]
        for tags, ids in sorted(sets.items(), key=lambda pair: -len(json.loads(pair[0]))):
            if matches(key, json.loads(tags)):
                return ids
        if sets:
            unmatched.append([key, slot])
        return []

    pages, libraries, captions, refusals = [], [], [], []
    def render(ids):
        return {t: catalog[t] for t in ids if catalog[t]["en"]}

    for page in data["dialogue"]:
        ident = page["dialogue_id"]
        entries = [k for k in starts if nodes[k]["dialogue_id"] == ident]
        if not entries:
            libraries.append(ident)
        for key in sorted(known - active):
            if nodes[key]["dialogue_id"] != ident or nodes[key]["kind"] != "line":
                continue
            ids = candidates(key, "line")
            if ids:
                captions.append({"occurrence": key, "key": key, "listener": "alice", "variants": ids,
                                 "seed": 13, "texts": render(ids)})
        for root in entries:
            flow = reachable([root])
            graph, translations, facts, fact_map = {}, {}, {}, {}
            def condition(key, terms):
                if key in missing:
                    # A question that is valid but that nobody answers. The page can be installed, and this way is
                    # refused when somebody reaches it, instead of falling through to another one.
                    return {"ask": "rule_world", "name": "unmapped_reference", "version": 1, "target": "quest", "at_least": 1}
                clauses = []
                for chip in terms:
                    tag, choices = test(key, chip)
                    storage = fact_map.setdefault(tag, "answer_" + str(len(fact_map)))
                    facts[storage] = profiles[tag][0]
                    clauses.append({"ask": "rule_read", "key": storage, "is": choices})
                return clauses[0] if len(clauses) == 1 else {"all": clauses}

            def routes(key, source):
                tests = []
                fallback = None
                for j, edge in enumerate(source):
                    if chips(edge):
                        tests.append({"priority": j, "when": condition(key, chips(edge)), "to": edge["to_node"]})
                    elif fallback is None:
                        fallback = edge["to_node"]
                    else:
                        raise ValueError("Ambiguous fallback " + key)
                return tests, fallback

            def branch(key, row):
                tests, fallback = routes(key, outgoing[key])
                if fallback is None:
                    fallback = "unmapped_answer"
                    graph[fallback] = {"type": "end", "outcome": fallback}
                row.update(tests=tests, no=fallback)

            def speech(key, slot):
                """Every tagged group with its conditions. The runtime picks the group with the most chips that
                match, as the source prescribes, and the expected route below picks it independently."""
                rows, ranked = [], sorted(groups[key, slot].items(), key=lambda pair: -len(json.loads(pair[0])))
                for tags, ids in ranked:
                    terms = json.loads(tags)
                    when = {"when": [condition(key, [term]) for term in terms]} if terms else {}
                    rows += [dict(text=t, **when) if when else t for t in ids]
                    translations.update(render(ids))
                if not rows:
                    return {}
                line = {"variants": rows, "picks": "best"}
                # The tags of these groups cover every answer. The runtime still asks for something to fall back to.
                if json.loads(ranked[-1][0]):
                    line["fallback"] = ranked[-1][1][0]
                return line

            for key in sorted(flow):
                row, details, links = nodes[key], specs[key], outgoing[key]
                kind = row["kind"]
                node = graph.setdefault(key, {})
                node["type"] = kind
                if kind == "end":
                    node.update(outcome=key)
                elif kind == "check":
                    branch(key, node)
                    if key in missing:
                        refusals.append({"origin": key, "when": node["tests"][0]["when"]})
                elif kind == "line":
                    node.update(speech(key, "line"))
                    if row["speaker"]:
                        node["speaker"] = snake(row["speaker"])
                    if interrupts[key]:
                        node["interrupts"] = routes(key, interrupts[key])[0]
                    if all(nodes[e["to_node"]]["kind"] == "option" for e in links):
                        node["options"] = [e["to_node"] for e in links]
                        for edge in links:
                            terms = chips(edge)
                            if not terms:
                                continue
                            graph.setdefault(edge["to_node"], {})["when"] = condition(key, terms)
                    elif len(links) == 1 and not chips(links[0]):
                        node["next"] = links[0]["to_node"]
                    else:
                        node["next"] = "route_" + key
                        extra = graph[node["next"]] = {"type": "check"}
                        branch(key, extra)
                else:
                    edge, = links
                    node["next"] = edge["to_node"]
                    if kind == "option":
                        ids = candidates(key, "button")
                        if not ids or not catalog[ids[0]]["en"]:
                            raise ValueError("Empty reachable button " + key)
                        node["button"] = ids[0]
                        translations.update(render(ids))
                        for slot in ("says", "locked"):
                            if groups[key, slot]:
                                node[slot] = next(iter(groups[key, slot].values()))[0]
                                translations.update(render([node[slot]]))
                        if "move" in details:
                            if ("move", details["move"]) not in vocab:
                                raise ValueError("Unknown service move " + key)
                            extra = "service_" + key
                            graph[extra] = {"type": "step", "operation": details["move"], "service": "adapter", "next": node["next"]}
                            node["next"] = extra
                    elif kind == "step":
                        action, = details["actions"]
                        if ("action", action["name"]) not in vocab:
                            raise ValueError("Unknown service action " + key)
                        node.update(service="adapter", operation=action["name"])
            # Compute the expected path from the source links, independently of the compiled tests.
            def trace(move):
                key, steps, visited = root, [], set()
                for _ in range(128):
                    if key in visited or key in missing:
                        return None
                    visited.add(key)
                    kind = nodes[key]["kind"]
                    if kind == "end":
                        return {"steps": steps, "end": key}
                    links = [e for e in outgoing[key] if matches(key, chips(e))]
                    if not links:
                        return None
                    next_key = links[0]["to_node"]
                    if kind == "line":
                        event = {"node": key, "texts": candidates(key, "line")}
                        if nodes[next_key]["kind"] == "option":
                            options = [e["to_node"] for e in links]
                            if move:
                                next_key = next((o for o in options if specs[o].get("move") == move), next_key)
                            else:
                                next_key = next((o for o in options if nodes[outgoing[o][0]["to_node"]]["kind"] == "end"), options[-1])
                            event.update(options=options, choose=next_key)
                        for stop in interrupts[key]:
                            if matches(key, chips(stop)):
                                next_key = stop["to_node"]
                                event["interrupt"] = next_key
                                break
                        steps.append(event)
                    elif kind == "option" and "move" in specs[key]:
                        steps.append({"operation": specs[key]["move"]})
                    elif kind == "step":
                        steps.append({"operation": specs[key]["actions"][0]["name"]})
                    key = next_key
                return None

            moves = [specs[e["from_node"]]["move"] for k in flow if interrupts[k] for e in data["dialogue_edge"]
                     if e["to_node"] == k and "move" in specs[e["from_node"]]]
            samples = [trace("accept" if moves else None)] + [trace(m) for m in sorted(moves)]
            if any(not sample for sample in samples):
                raise ValueError("No safe projected route for " + root)
            opening = {"do": "dialogue_start", "entry": root, "membership": "host", "session": "talk",
                       "members": [{"player": "guest", "membership": "visitor", "observer": True}],
                       "seed": 47, "nodes": graph, "texts": translations}
            pages.append({"id": ident, "open": opening, "facts": facts, "traces": samples})
    variants, bindings = [], []
    for (node, slot), tagged_groups in sorted(groups.items()):
        for tag, ids in sorted(tagged_groups.items(), key=lambda pair: -len(json.loads(pair[0]))):
            bindings.append({"node": node, "slot": slot, "tag": json.loads(tag), "texts": ids})
            if slot == "line":
                variants.append({"key": node, "variants": ids, "texts": render(ids)})
    audit["dialogue"] = {"diagnostics": problems, "unmatched_projection": unmatched, "node_status": node_status,
                         "edge_status": edges, "texts": raw_texts, "answer_profiles": profiles, "libraries": libraries,
                         "groups": bindings, "limitations": ["Fixed host answer profile per entry",
                             "Unbound lines tested as text groups only", "Placeholder values are samples",
                             "The first spoken reply and lock reason stand for their groups",
                             "No service, encounter, or speaker actor is contacted"],
                         "source_rows": {n: data[n] for n in TABLES[:9]}}
    return {"pages": pages, "libraries": libraries, "captions": captions, "groups": variants,
            "refusals": refusals, "diagnostics": len(problems)}


# Event names of a project that a gameplay module uses for a report of its own. An authored plan cannot send those,
# so the project's event gets another name here.
OWN_NAME = {"dialogue_ended": "talk_finished"}
EVENTS = {
    "complete_dialogue_event": ["talk_finished"], "complete_fixed_customer_sale": ["item_sold"],
    "talk_to_npc": ["npc_talked", "talk_finished"], "enter_rift": ["rift_entered"],
    "stock_shelf": ["shelf_stocked"], "kill_named_enemy": ["enemy_killed"],
    "prepare_item_for_sale": ["item_prepared_for_sale", "merchandise_created"],
    "complete_shop_transaction": ["item_sold"], "sell_item": ["item_sold"],
    "complete_quest": ["quest_completed"], "ensure_inventory_item": ["inventory_item_added", "item_crafted"],
    "reach_location": ["location_entered"],
}
EXACT = {"npc_id", "role", "district", "happening", "item_def_id", "quest_def_id", "enemy_id",
         "dialogue_id", "outcome", "trade_category", "station_type", "from_container_type", "created_by",
         "upgraded", "countered", "via", "success", "product_craft"}
META = {"count_past_events", "reconcile_history_on_resume", "poi_id", "marker_text", "hide_count", "quiet_until_done",
        "goob_line", "contact_line", "ui_guidance", "guest_line", "deliver_label", "activation_notice"}
MAPPED = EXACT | META | {"event_type_id", "event_type_ids", "subject_id", "subject_ids", "subject_prefix",
                          "after_event_type", "after_event_subject", "only_after_start", "progress_per_event",
                          "min_rift_tier", "min_target_rarity", "min_rarity", "min_sold_rarity", "talent_ids",
                          "runtime_subject", "crafted_copy", "lesson_copies", "excluded_item_ids"}


def translate_step(o, c):
    kind = o["objective_type"]
    primary = c.get("event_type_id")
    events = ([primary] if primary else []) + c.get("event_type_ids", []) + EVENTS.get(kind, [])
    events = list(dict.fromkeys(OWN_NAME.get(name, name) for name in events))
    if not events or c.get("progress_per_event", 1) != 1:
        raise ValueError(f"Missing event projection for {kind}/{o['objective_id']}")
    fields = {k: v for k, v in c.items() if k in EXACT}
    if c.get("subject_id"):
        fields["subject"] = c["subject_id"]
    if c.get("subject_ids"):
        fields["subject"] = {"in": c["subject_ids"]}
    if c.get("subject_prefix"):
        fields["subject"] = {"prefix": c["subject_prefix"]}
    if c.get("excluded_item_ids"):
        fields["item_def_id"] = {"exclude": c["excluded_item_ids"]}
    if c.get("talent_ids"):
        fields["talent_id"] = {"in": c["talent_ids"]}
    for metric in ("rift_tier", "target_rarity", "rarity", "sold_rarity"):
        if "min_" + metric in c:
            fields[metric] = {"min": c["min_" + metric]}
    if kind == "reach_location":
        fields["subject"] = c["poi_id"]
    if kind == "complete_dialogue_event":
        fields["subject"] = c["dialogue_id"]
    if c.get("crafted_copy"):
        fields["crafter"] = "alice"
    if c.get("runtime_subject"):
        fields["subject"] = "bound_product"
    # Context predicates that require game-owned logic stay gated on host evidence.
    unavailable = sorted(set(c) - MAPPED)
    if unavailable:
        fields["host_verified"] = True
    topics = [{"event": name, "filter": fields} for name in events]
    links = o.get("parent_objective_ids") or [o.get("parent_objective_id")]
    step = {"quest_step_id": snake(o["objective_id"]), "needs": [snake(p) for p in links if p],
            "since_admission": not bool(c.get("count_past_events")) or bool(c.get("only_after_start")),
            "target": o["target_count"], "hidden": bool(o.get("is_hidden")),
            "quiet": not o["visible_in_tracker"] or bool(c.get("quiet_until_done")),
            "optional": bool(o.get("is_optional")) or not o["blocks_quest_flow"],
            **topics[0], "also": topics[1:]}
    if c.get("lesson_copies"):
        step.update(counts="different", count_key="copy")
    if c.get("poi_id"):
        step["poi"] = snake(c["poi_id"])
    return step, unavailable


def witness(step, index):
    # Use normalized, typed observations. They are not historical player records.
    names = [step["event"]] + [s["event"] for s in step.get("also", [])]
    row = {"do": "rule_emit", "event": names[index % len(names)], "actor": "alice" if not index % 2 else "bob"}
    for key, rule in step.get("filter", {}).items():
        if not isinstance(rule, dict):
            row[key] = rule
        elif "min" in rule:
            row[key] = rule["min"]
        elif "in" in rule:
            row[key] = rule["in"][0]
        elif "prefix" in rule:
            row[key] = rule["prefix"] + "_example"
        elif "exclude" in rule:
            row[key] = "eligible_example"
    if step.get("count_key") == "copy":
        row.update(copy=f"lot_{index}")
    return row


def quests(data, audit):
    cases, ledger, special, cutovers = [], [], [], []
    stats = Counter()
    for q in data["quest"]:
        steps = []
        source_id = q["quest_def_id"]
        for o in json.loads(q["objectives_json"]):
            c = o["config_json"]
            if isinstance(c, str):
                c = json.loads(c)
                stats["string_config"] += 1
            step, unresolved = translate_step(o, c)
            if c.get("after_event_type"):
                opening = {"quest_step_id": "gate_" + step["quest_step_id"], "event": OWN_NAME.get(c["after_event_type"], c["after_event_type"]),
                           "filter": {"subject": c["after_event_subject"]}, "target": 1,
                           "needs": [], "hidden": True}
                steps.append(opening)
                step["needs"].append(opening["quest_step_id"])
                special.append({"kind": "after", "steps": [opening, step], "events": [witness(step, 0), witness(opening, 0), witness(step, 0)]})
            if c.get("runtime_subject") and c.get("crafted_copy"):
                event = witness(step, 0)
                special.append({"kind": "craft", "steps": [step],
                                "events": [dict(event, crafter="stranger"), dict(event, subject="other"), event]})
            if c.get("min_rift_tier"):
                event = witness(step, 0)
                bad = dict(event)
                del bad["rift_tier"]
                special.append({"kind": "minimum", "steps": [dict(step, needs=[])], "events": [bad, event]})
            if c.get("lesson_copies") and len(step["needs"]) > 1:
                parents = [dict(s, needs=[]) for s in steps if s["quest_step_id"] in step["needs"]]
                if len(parents) != len(step["needs"]):
                    raise ValueError("Missing lesson dependency")
                copies = [witness(step, i) for i in range(step["target"])]
                duplicate = dict(copies[0], actor="bob", event=step["also"][0]["event"])
                special.append({"kind": "copies", "steps": [*parents, step],
                                "events": [copies[0], *[witness(p, 0) for p in reversed(parents)], copies[0], duplicate, *copies[1:]]})
            if c.get("only_after_start") and c.get("trade_category") == "gear" and q["deadline_days"]:
                special.append({"kind": "calendar", "steps": [step], "days": q["deadline_days"],
                                "rest": q["cooldown_days"], "events": [dict(witness(step, i), amount=99) for i in range(step["target"])]})
            if o["objective_type"] == "complete_dialogue_event":
                special.append({"kind": "completion", "steps": [dict(step, needs=[])], "events": [witness(step, 0)]})
            stats["objectives"] += 1
            stats["past"] += bool(c.get("count_past_events"))
            stats["recount"] += bool(c.get("reconcile_history_on_resume"))
            stats["host_bound"] += bool(unresolved)
            # Isolate each filter and admission policy. Keep the attempt open during
            # reconciliation even on goals that normally complete on their first hit.
            cutovers.append({"quest": snake(source_id), "step": dict(step, target=2, needs=[], optional=False),
                             "event": witness(step, 0), "recount": bool(c.get("reconcile_history_on_resume"))})
            ledger.append({"quest": source_id, "source": o["objective_id"], "step": step["quest_step_id"],
                           "requires_host": unresolved, "config": c})
            steps.append(step)
        pending = {s["quest_step_id"]: s for s in steps}
        if len(pending) != len(steps):
            raise ValueError("Step ID collision in " + source_id)
        order, done = [], set()
        while pending:
            next_step = next((s for s in pending.values() if done.issuperset(s["needs"])), None)
            if not next_step:
                raise ValueError("Unresolved prerequisite in " + source_id)
            key = next_step["quest_step_id"]
            del pending[key]
            done.add(key)
            order.append(next_step)
        events = [witness(s, i) for s in order for i in range(s["target"])]
        cases.append({"start": {"do": "quest_start", "run": "run", "quest_id": snake(source_id), "steps": steps},
                      "events": events})
    stats["definitions"] = len(cases)
    stats["local_ids"] = len({r["source"] for r in ledger})
    audit["quests"] = {"objectives": ledger, "definitions": data["quest"], "stats": dict(stats),
                       "limits": ["Normalized evidence only", "Game-owned reward, hook, UI and restoration logic excluded",
                                  "History flags audited independently of forward graph traces"]}
    return {"cases": cases, "probes": special, "cutovers": cutovers, "stats": dict(stats)}


def build(source):
    data, digest = read_scripts(source)
    audit = {"digest": digest, "rows": {name: len(rows) for name, rows in data.items()}}
    result = {"version": 1, "digest": digest, "dialogue": dialogue(data, audit), "quests": quests(data, audit)}
    return result, audit


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("catalog", type=Path)
    p.add_argument("output", type=Path)
    args = p.parse_args()
    out = args.output.resolve()
    if out.suffix.lower() != ".json" or out.is_relative_to(args.catalog.resolve()) or out.is_relative_to(Path(__file__).resolve().parents[1]):
        p.error("Use an external .json path, outside the catalog and plugin.")
    result, audit = build(args.catalog)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    out.with_suffix(".audit.json").write_text(json.dumps(audit, ensure_ascii=False, indent=2), encoding="utf-8")
    print("Source digest:", result["digest"])
    print("Entries, libraries, ambient, diagnostics:", *[len(result["dialogue"][k]) for k in ("pages", "libraries", "captions")],
          result["dialogue"]["diagnostics"])
    print("Quests:", result["quests"]["stats"])
    print("Line groups and blocked reference probes:", len(result["dialogue"]["groups"]), len(result["dialogue"]["refusals"]))
    print("Probes:", dict(Counter(row["kind"] for row in result["quests"]["probes"])))


if __name__ == "__main__":
    main()
