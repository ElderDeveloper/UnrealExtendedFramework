"""Private, read-only comparison of a trusted authored action catalog.

Builds a disposable graph fixture, an independent source walk and a separate
inspection report. Effects, contacts and provider callbacks here are samples.
No game database or running save is opened.
"""
import argparse
from collections import Counter
import hashlib
import json
import math
from pathlib import Path
import re
import sqlite3


TABLES = ("weapon_node", "weapon_modifier", "talent_weapon_modifier", "effect_weapon_modifier", "item_def")
SLOTS = ("trigger", "costs", "run", "onHit", "onImpact", "onExpire", "onMiss", "onEmit", "onScopeHit",
         "then", "else", "onTick", "onSpawn", "onPulse", "onEnd", "onTether")
DEFAULTS = dict(damage=0, clipSize=0, reloadSpeed=1, projectileCount=1, projectileSpeed=0, fireRate=0,
                spread=0, criticalChance=0, criticalDamageMultiplier=1, range=0, recoil=1)


def read(root):
    db = sqlite3.connect(":memory:")
    db.row_factory = sqlite3.Row
    db.set_authorizer(lambda op, *_: sqlite3.SQLITE_DENY if op in
                      (sqlite3.SQLITE_ATTACH, sqlite3.SQLITE_DETACH, sqlite3.SQLITE_PRAGMA) else sqlite3.SQLITE_OK)
    digest = hashlib.sha256()
    try:
        for name in TABLES:
            data = (root / name / (name + ".sql")).read_bytes()
            digest.update(name.encode("ascii") + b"\0" + hashlib.sha256(data).digest())
            db.executescript(data.decode("utf-8-sig"))
        return {t: [dict(row) for row in db.execute(f'SELECT * FROM "{t}" ORDER BY 1,2')] for t in TABLES}, digest.hexdigest()
    finally:
        db.close()


def snake(key):
    out = re.sub("[^a-z0-9]+", "_", re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", key).lower()).strip("_")
    if not re.fullmatch("[a-z][a-z0-9_]{0,63}", out):
        raise ValueError("Unmappable key " + key)
    return out


def expr(value):
    return {"base": value.get("base", 0), "per_stack": value["perStack"]} if isinstance(value, dict) else value


def calc(value, count):
    return value.get("base", 0) + value["perStack"] * count if isinstance(value, dict) else value


def properties(raw, traits, rank=None):
    if isinstance(raw, list):
        return [properties(v, traits, rank) for v in raw]
    if not isinstance(raw, dict):
        return raw
    if "stat" in raw:
        family, field = raw["stat"].split(".")
        values = traits.get(family, {})
        field_value = values.get("stats", values).get(field)
        if field_value is None:
            if "fallback" in raw:
                return raw["fallback"]
            raise ValueError("Missing stat " + raw["stat"])
        return min(raw.get("max", math.inf), max(raw.get("min", -math.inf), field_value * raw.get("scale", 1)))
    if "perStack" in raw:
        if set(raw) - {"base", "perStack"}:
            raise ValueError("Unknown expression fields")
        return calc(raw, rank) if rank is not None else {"stack_value": expr(raw)}
    return {snake(k): properties(v, traits, rank) for k, v in raw.items()}


def tree(value, catalog, slot, reached, stack=()):
    """Expand the source template plus its field replacements before mapping nodes."""
    if value == "$wrapped":
        return value
    if isinstance(value, str):
        value = {"use": value}
    name = value.get("use")
    if name:
        if name in stack or len(stack) >= 16:
            raise ValueError("Cyclic template use at " + name)
        stack += (name,)
        reached.add(name)
        base = catalog[name]
        kind = base["node_type"]
        fields = json.loads(base["params_json"])
        fields.update(value.get("with", {}))
        tags = fields.pop("tags", json.loads(base["tags_json"]))
    else:
        fields = dict(value)
        kind = fields.pop("type")
        tags = fields.pop("tags", [])
    children = []
    for field in SLOTS:
        if field not in fields:
            continue
        raw = fields.pop(field)
        for i, item in enumerate(raw if isinstance(raw, list) else [raw]):
            child = tree(item, catalog, slot, reached, stack)
            children.append((snake(field) + "_" + str(i), child, None))
    for i, entry in enumerate(fields.pop("entries", [])):
        child = tree(entry["run"], catalog, slot, reached, stack)
        if set(fields.get("excludeTags", [])) & set(child["tags"]):
            continue
        children.append(("entry_" + str(i), child, entry["weight"]))
    return dict(name=name, kind=kind, tags=tags, props=fields, slot=slot, children=children)


def node(raw, edge, traits, mark="", rank=None):
    if raw == "$wrapped":
        return raw
    kind = raw["kind"]
    tags = ["kind_" + snake(kind)] + ["tag_" + snake(k) for k in raw["tags"]]
    if raw["slot"]:
        tags.append("slot_" + snake(raw["slot"]))
    name = snake(raw["name"]) if raw["name"] else "inline_" + snake(kind)
    body = dict(id=name, edge=edge, tags=tags)
    props = properties(raw["props"], traits, rank)
    children = []
    for name, sub, weight in raw["children"]:
        child = node(sub, name, traits, mark, rank)
        if weight is not None:
            child["weight"] = weight
        children.append(child)
    if kind == "Weighted":
        body.update(type="weighted")
    elif kind == "EveryNth":
        period = raw["props"]["n"]
        frequency = max(1, calc(period, rank)) if rank else expr(period)
        body.update(type="periodic", params={"frequency": frequency})
    elif kind == "Condition" and raw["props"].get("test") == "targetHealth":
        # Project the host observation as whole millionths. Missing samples
        # withhold the bonus. Strictly below excludes equality.
        threshold = raw["props"]["below"]
        cap = round(calc(threshold, rank) * 1e6) - 1 if rank else {"stack_value": {
            "base": round(threshold["base"] * 1e6) - 1, "per_stack": round(threshold["perStack"] * 1e6)}}
        body.update(type="branch", when={"all": [{"ask": "rule_read", "key": "known", "is": 1},
                                                {"ask": "rule_read", "key": "health", "at_most": cap}]})
        children.append(dict(type="action", id="withheld", params=dict(do="rule_emit", event="withheld")))
    else:
        # Use the real provider command with an instrumented outcome payload.
        # All child callbacks are sampled as successful unless a probe isolates one.
        call = dict(do="rule_emit", event="sample", kind=snake(kind), data=props)
        if mark:
            call["marker"] = mark
        if "interval" in props:
            call["interval"] = props.pop("interval")
        body.update(type="action", provider="rules", params=call)
        if kind == "Action":
            body["event"] = "fire"
        elif kind == "Damage":
            body["event"] = "hit"
    if children:
        body["children"] = children
    return body


def selector(raw, path=False):
    if isinstance(raw, str):
        return {"id": snake(raw)}
    if set(raw) - {"id", "type", "slot", "tags"}:
        raise ValueError("Unsupported selector " + repr(raw))
    result = {}
    if "id" in raw:
        result["id"] = snake(raw["id"])
    tags = []
    for field, prefix in (("type", "kind_"), ("slot", "slot_")):
        if field in raw:
            tags.append(prefix + snake(raw[field]))
    if tags:
        result["all_tags"] = tags
    if raw.get("tags"):
        group = "path_tags" if path else "all_tags"
        result.setdefault(group, []).extend("tag_" + snake(t) for t in raw["tags"])
    return result


def operation(op, mark, catalog, traits, extra, rank=None):
    action = op["op"]
    out = dict(op=action, key=mark)
    if action == "stat":
        local = "where" in op
        out["target"] = selector(op["where"], True) if local else {"id": "program"}
        out["mode"] = {"mul": "multiply", "div": "divide", "add": "add", "set": "set"}[op["operation"]]
        out["field"] = ("data." if local else "stats.") + ".".join(snake(p) for p in op["field"].split("."))
        out["value"] = expr(op["value"])
        return out
    if action == "rule":
        out["event"] = snake(op["on"])
        out["generation"] = op.get("maxGeneration", 0)
        out["factor"] = op.get("childCoefficient", 1)
        out["frequency"] = expr(op.get("everyNth", 1))
        out["chance"] = expr(op.get("chance", 1))
        filters = selector(op.get("source", {})).get("all_tags", [])
        filters += ["tag_" + snake(t) for t in op.get("where", {}).get("tags", [])]
        if filters:
            out["path_tags"] = filters
        raw = op["run"]
    elif action == "entry":
        out["target"] = selector(op["selector"])
        raw = op["run"]
    elif action == "child":
        out["target"] = selector(op["to"])
        raw = op["node"]
    elif action in ("wrap", "replace"):
        out["target"] = selector(op["node"])
        raw = op["with"]
        if isinstance(raw, dict) and raw.get("type") == "Burst":
            out["inherit"] = ["interval"]
    else:
        raise ValueError("Unsupported modifier " + action)
    out["node"] = node(tree(raw, catalog, "", extra), mark, traits, mark, rank)
    if action in ("replace", "wrap"):
        del out["node"]["edge"]
    if action == "entry":
        out["node"]["weight"] = op["weight"]
    return out


def walk(raw, address=(), path=()):
    path = path + tuple(raw["tags"])
    yield raw, address, path
    for edge, child, _ in raw["children"]:
        yield from walk(child, address + (edge,), path)


def selector_miss(raw, ops):
    """Locate the missing structural selector before mapping types to graph tags."""
    if len(ops) != 1 or ops[0]["op"] not in ("replace", "wrap"):
        raise ValueError("Review newly eligible operation without a target")
    target = ops[0]["node"]
    if not isinstance(target, dict) or set(target) != {"type", "slot"}:
        raise ValueError("Review new unmatched selector")
    nodes = [n for n, _, _ in walk(raw)]
    locations = sorted({n["slot"] for n in nodes if n["kind"] == target["type"]})
    if target["slot"] in locations:
        raise ValueError("Source walk missed a legal target")
    return dict(reason="other_slot" if locations else "missing_kind", selector=target, available_in=locations,
                requested_slot_types=sorted({n["kind"] for n in nodes if n["slot"] == target["slot"]}))


def effective(program, check):
    """A matching selector can produce the same value, especially when scaling zero."""
    if check["kind"] in ("rule", "child", "entry"):
        return True
    current = program
    for edge in check["path"]:
        current = next(n for n in current["children"] if n["edge"] == edge)
    if check["kind"] != "stat":
        return current != check["node"]
    value = current["params"]
    for segment in check["field"]:
        value = value[segment]
    return not math.isclose(value, check["value"], abs_tol=1e-9, rel_tol=0)


def matches(raw, spec, tags):
    if isinstance(spec, str):
        return raw["name"] == spec
    return (raw["kind"] == spec.get("type", raw["kind"]) and raw["slot"] == spec.get("slot", raw["slot"])
            and raw["name"] == spec.get("id", raw["name"]) and set(spec.get("tags", [])).issubset(tags))


def expected(op, mark, raw, traits, count, catalog):
    """Reference comparisons use source fields, not compiled native predicates."""
    kind = op["op"]
    if kind == "rule":
        return [dict(kind=kind, key=mark, frequency=max(1, calc(op.get("everyNth", 1), count)),
                     chance=calc(op.get("chance", 1), count), event=snake(op["on"]),
                     generation=op.get("maxGeneration", 0), factor=op.get("childCoefficient", 1),
                     node=operation(op, mark, catalog, traits, set(), count)["node"])]
    result = []
    for item, path, tags in walk(raw):
        if kind == "stat":
            if "where" in op:
                if not matches(item, op["where"], tags):
                    continue
                current = item["props"]
                field = ["data"]
            else:
                if path:
                    continue
                current = traits["WeaponStats"]["stats"]
                field = ["stats"]
            for name in op["field"].split("."):
                field.append(snake(name))
                current = current[name]
            arg = calc(op["value"], count)
            times = 1 if isinstance(op["value"], dict) else count
            mode = op["operation"]
            value = (current * arg ** times if mode == "mul" else current / arg ** times
                     if mode == "div" else arg if mode == "set" else current + arg * times)
            result.append(dict(kind=kind, path=path, field=field, value=value))
            continue
        source = {"entry": "selector", "child": "to", "replace": "node", "wrap": "node"}[kind]
        if not matches(item, op[source], item["tags"]):
            continue
        inserted = operation(op, mark, catalog, traits, set(), count)["node"]
        original = node(item, path[-1], traits)
        if kind in ("replace", "wrap"):
            inserted["edge"] = path[-1]
            if kind == "wrap":
                inserted["children"] = [original if c == "$wrapped" else c for c in inserted["children"]]
            elif inserted["params"]["kind"] == "burst" and "interval" in original["params"]:
                inserted["params"].setdefault("interval", original["params"]["interval"])
        else:
            path = path + (mark,)
        result.append(dict(kind=kind, path=path, node=inserted))
    return result


def draw(seed, ordinal, purpose, limit=1000000):
    """Independent implementation of the version-two host's integer draw."""
    word = 2166136261
    for letter in f"probe|{seed}|{ordinal}|{purpose}|1":
        word = ((word ^ ord(letter)) * 16777619) & 0xffffffff
    word = ((word ^ (word >> 16)) * 0x7feb352d) & 0xffffffff
    word = ((word ^ (word >> 15)) * 0x846ca68b) & 0xffffffff
    return ((word ^ (word >> 16)) * limit) >> 32


def exercise(probe, mod, programs, first):
    """Prepare expected callback output, using the original source's first-rank edits."""
    mode = probe["mode"]
    probe["seed"] = 19
    probe["expect"] = [True]
    if mode == "reaction":
        purpose = probe["modifier"] + "|" + probe["marker"] + "|root|origin|alice|0|0"
        frequency, chance = probe["frequency"], probe["chance"]
        if probe["threshold"]:
            gate = next(op for op in mod["ops"] if op["op"] == "rule")["node"]["when"]["all"][1]
            limit = gate["at_most"]["stack_value"]
            boundary = limit["base"] + limit["per_stack"] + 1
            probe["health"] = [-1, boundary, boundary - 1]
            probe["expect"] = [False, False, True]
        elif chance < 1:
            probe["seed"] = next(seed for seed in range(10000)
                                 if draw(seed, 1, purpose) < chance * 1e6 <= draw(seed, 2, purpose))
            probe["expect"] = [True, False]
        else:
            probe["expect"] = [False] * (frequency - 1) + [True]
        probe["rolls"] = [draw(probe["seed"], i, purpose) if i % frequency == 0 else -1
                          for i in range(1, len(probe["expect"]) + 1)]
        return
    if mode == "isolated":
        return
    check = first["checks"][0]
    if mode == "wrap":
        period = check["node"]["params"]["frequency"]
        probe["expect"] = [False] * (period - 1) + [True, False]
    if mode == "stat":
        probe["field"], probe["value"] = check["field"], check["value"]
        if not check["path"]:
            return
    if mode not in ("entry", "stat"):
        return
    # Exercise a weighted entry and any nested field edits by choosing a host
    # seed that visits the intended branch. Keep the real weights unchanged.
    path = check["path"]
    current = programs[probe["program"]]
    prefix = ["root", current["edge"]]
    for edge in path:
        if current["type"] == "weighted":
            weights = {item["edge"]: item["weight"] for item in current["children"]}
            if mode == "entry":
                weights[edge] = check["node"]["weight"]
            before = sum(list(weights.values())[:list(weights).index(edge)])
            purpose = "|".join([*prefix, "alice"])
            probe["seed"] = next(seed for seed in range(10000)
                                 if before <= draw(seed, 1, purpose, sum(weights.values())) < before + weights[edge])
            break
        current = next(row for row in current.get("children", []) if row["edge"] == edge)
        prefix.append(edge)
    else:
        raise ValueError("Expected weighted target in source")


def compile_fixture(root):
    data, digest = read(root)
    catalog = {n["node_id"]: n for n in data["weapon_node"]}
    mods, records = {}, {}
    for i, row in enumerate(data["weapon_modifier"]):
        key = "m_%03d" % i
        if row["modifier_id"] in mods:
            raise ValueError("Duplicate modifier")
        mods[row["modifier_id"]] = key
        records[key] = (json.loads(row["applies_json"]), json.loads(row["ops_json"]), row["priority"])
    if any(r["modifier_id"] not in mods for t in TABLES[2:4] for r in data[t]):
        raise ValueError("Unresolved modifier link")
    if any(not isinstance(r["min_rank"], int) or r["min_rank"] < 1 for r in data["talent_weapon_modifier"]):
        raise ValueError("Invalid minimum rank")
    reached, extra, direct = set(), set(), set()
    items = [(row["item_def_id"], json.loads(row["traits_json"]), json.loads(row["keywords_json"]))
             for row in data["item_def"] if "WeaponProgram" in json.loads(row["traits_json"])]
    programs, cases, probes, diagnostics = [], [], [], []
    counts = Counter()
    heal = next(t["HealRifleStats"] for _, t, _ in items if "HealRifleStats" in t)
    for index, (_, traits, keywords) in enumerate(items):
        # Same supplemental catalog for every compilation. An unmatched
        # healer-only replacement cannot read a missing stat at runtime.
        traits.setdefault("HealRifleStats", heal)
        stats = traits.setdefault("WeaponStats", {}).setdefault("stats", {})
        for field, default in DEFAULTS.items():
            stats.setdefault(field, default)
        entries = traits["WeaponProgram"]["actions"]
        raw = dict(name="program", kind="Program", slot="", tags=[], props={}, children=[
            (snake(slot), tree(name, catalog, slot, reached), None) for slot, name in entries.items()])
        tags = {tag for n, _, _ in walk(raw) for tag in n["tags"]}
        base = node(raw, "program", traits)
        base["params"]["stats"] = properties(stats, traits)
        base["tags"].extend("keyword_" + snake(k) for k in keywords)
        programs.append(base)
        counts["reload"] += "Reload" in entries
        for key, (criteria, operations, _) in records.items():
            ok = ((not criteria.get("keywords") or bool(set(keywords) & set(criteria["keywords"])))
                  and (not criteria.get("nodeTags") or bool(tags & set(criteria["nodeTags"]))))
            for rank in (1, 20):
                checks = []
                if ok:
                    for j, op in enumerate(operations):
                        checks += expected(op, key + "_" + str(j), raw, traits, rank, catalog)
                if checks:
                    direct.add(key)
                changed = any(effective(base, check) for check in checks)
                case = dict(program=index, modifier=key, count=rank, eligible=ok, checks=checks, changed=changed)
                if ok and not changed:
                    details = (dict(reason="unchanged_value", fields=[c["field"] for c in checks])
                               if checks else selector_miss(raw, operations))
                    diagnostic = dict(item=items[index][0], modifier=next(k for k, v in mods.items() if v == key),
                                      count=rank, eligibility=criteria, **details)
                    diagnostics.append(diagnostic)
                    case["reason"] = details["reason"]
                    counts[case["reason"]] += 1
                cases.append(case)
                counts["eligible"] += ok
                counts["matched"] += bool(checks)
                counts["changed"] += changed

    modifiers = {}
    for key, (criteria, operations, priority) in records.items():
        if set(criteria) - {"keywords", "nodeTags"} or (criteria.get("keywords") and criteria.get("nodeTags")):
            raise ValueError("Review new combined eligibility criteria on " + key)
        clauses = (["keyword_" + snake(k) for k in criteria.get("keywords", [])] +
                   ["tag_" + snake(k) for k in criteria.get("nodeTags", [])])
        out = {"priority": priority, "ops": []}
        if clauses:
            out["applies"] = {"any_tags": clauses}
        for j, op in enumerate(operations):
            action = operation(op, key + "_" + str(j), catalog, traits, extra)
            out["ops"].append(action)
        modifiers[key] = out

    # Use a real native callback after admission for each positive representative.
    # Synthetic event signals stand in for contacts that only a game can report.
    for key, (criteria, operations, _) in records.items():
        representative = next((case for case in cases if case["modifier"] == key and case["checks"]), None)
        rule = next((op for op in modifiers[key]["ops"] if op["op"] == "rule"), None)
        if rule:
            tags = list(dict.fromkeys(modifiers[key].get("applies", {}).get("any_tags", []) + rule.get("path_tags", [])))
            trigger = dict(type="action", id="origin", tags=tags, event=rule["event"], params=dict(do="rule_emit", event="provider"))
            frequency = rule["frequency"]
            frequency = max(1, int(frequency["base"] + frequency["per_stack"])) if isinstance(frequency, dict) else frequency
            chance = rule["chance"]
            chance = chance["base"] + chance["per_stack"] if isinstance(chance, dict) else chance
            probes.append(dict(modifier=key, root=trigger, mode="reaction", frequency=frequency, chance=chance,
                               threshold=rule["node"]["type"] == "branch", marker=rule["key"]))
        elif representative:
            probes.append(dict(modifier=key, program=representative["program"], mode=operations[0]["op"],
                               marker=modifiers[key]["ops"][0]["key"]))
        else:
            # A structural edit with no authored target must also have a positive
            # isolated control, preserving the eligibility list and local selector.
            target = modifiers[key]["ops"][0]["target"]
            tags = modifiers[key]["applies"]["any_tags"]
            nodes = [dict(type="action", id=s, tags=[("slot_" + s if t.startswith("slot_") else t)
                         for t in target["all_tags"]], params=dict(do="rule_emit", event="original"))
                     for s in ("primary", "secondary")]
            probes.append(dict(modifier=key, mode="isolated", root=dict(type="sequence", id="both", tags=tags, children=nodes),
                               marker=modifiers[key]["ops"][0]["key"]))
        exercise(probes[-1], modifiers[key], programs, representative)

    # Find a rule that makes another eligible by introducing a tag.
    pairs = []
    for later in sorted(set(records) - direct):
        required = set(modifiers[later]["applies"]["any_tags"])
        def provides(node_row):
            return (bool(required.intersection(node_row.get("tags", []))) or
                    any(provides(c) for c in node_row.get("children", []) if isinstance(c, dict)))
        for earlier, mod in modifiers.items():
            if earlier == later:
                continue
            if any(op["op"] == "rule" and provides(op["node"]) for op in mod["ops"]):
                pairs.append({"first": earlier, "last": later})
    counts.update(programs=len(items), templates=len(catalog), modifiers=len(mods), direct=len(direct),
                  base=len(reached), additions=len(extra - reached), unlinked=len(set(catalog) - extra - reached),
                  talents=len(data[TABLES[2]]), effects=len(data[TABLES[3]]), builds=len(cases), probes=len(probes))
    audit = dict(digest=digest, totals=counts, entries=[name for name, _, _ in items], ids=mods, diagnostics=diagnostics,
                 base=sorted(reached), added=sorted(extra - reached), unlinked=sorted(set(catalog) - extra - reached),
                 no_direct_target=sorted(set(records) - direct), operation_counts=Counter(
                     op["op"] for _, ops, _ in records.values() for op in ops),
                 talent_links=data["talent_weapon_modifier"], effect_links=data["effect_weapon_modifier"],
                 limits=["Successful callback samples", "No project physics, presentation, network or live saves",
                         "Actual hit and kill signals are supplied by the host adapter",
                         "Only the target-health condition uses live facts. Other project slot tests are sampled."])
    return dict(version=2, digest=digest, programs=programs, modifiers=modifiers, cases=cases, probes=probes,
                pairs=pairs, stats=counts), audit


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    out = args.output.resolve()
    if out.suffix.lower() != ".json" or out.is_relative_to(args.catalog.resolve()) or out.is_relative_to(Path(__file__).resolve().parents[1]):
        parser.error("Use a private .json destination outside the catalog and plugin")
    replay, audit = compile_fixture(args.catalog)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(replay, separators=(",", ":"), allow_nan=False), encoding="utf-8")
    out.with_suffix(".audit.json").write_text(json.dumps(audit, indent=2), encoding="utf-8")
    print("Source digest:", audit["digest"])
    print("Totals:", dict(audit["totals"]))
    print("Operations:", dict(audit["operation_counts"]), "positive dependencies:", len(replay["pairs"]))


if __name__ == "__main__":
    main()
