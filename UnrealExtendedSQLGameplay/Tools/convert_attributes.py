"""Build optional native comparison fixtures from a trusted legacy SQL export.

Run python convert_attributes.py <database-directory> <temporary-output-directory>.
Only the numeric and weapon-link contracts exercised by the two catalog tests are
translated. This is a comparison harness, not a live save or content migration.
"""
import argparse
import json
import math
import re
import sqlite3
from pathlib import Path


def require(ok, context):
    if not ok:
        raise ValueError(context)


def unique(pairs):
    result = {}
    for name, value in pairs:
        require(name not in result, f"Duplicate name {name}")
        result[name] = value
    return result


def flat(name):
    key = re.sub(r"(?<!^)(?=[A-Z])", "_", name).lower()
    require(re.fullmatch("[a-z][a-z0-9_]*", key), name)
    return key


def attributes(db):
    rows = db.execute("SELECT * FROM attribute_def")
    names = [col[0] for col in rows.description]
    require(len(names) == 19, names)
    fields = set(names[1:10])
    sets = {}
    for row in rows:
        held = {key: row[key] for key in names[1:10] if row[key] is not None}
        for group in row[10:]:
            if group is None:
                continue
            values = json.loads(group, object_pairs_hook=unique)
            require(isinstance(values, dict), row[0])
            require(not (held.keys() & values.keys()) and not (set(names[1:10]) & values.keys()), row[0])
            held.update(values)
        require(all(type(n) in (int, float) and math.isfinite(n) for n in held.values()), row[0])
        require(row[0] not in sets, row[0])
        fields.update(held)
        sets[row[0]] = held
    mapping = {key: flat(key) for key in fields}
    require(len(mapping) == len(set(mapping.values())), "Ambiguous field rename")
    return dict(mapping=mapping, sets=sets)


def baseline(key):
    return 200 if key == "max_health" else 100


def magnitude(mag, inputs, level, fields):
    kind = mag["kind"]
    if kind == "constant":
        return mag["value"], mag["value"]
    expr = dict(times=mag["coefficient"], before=mag.get("preAdd", 0), plus=mag.get("postAdd", 0))
    if kind == "effect_level":
        expr["level"] = 1
        operand = level
    else:
        require(kind == "backing_attribute", kind)
        source = mag["backing"]
        require(source["capture"] == "snapshot", source)
        if source["providerId"] == "item":
            key = f"input_{len(inputs)}"
            inputs[key] = operand = 1.25
            expr.update(given=key, when="start")
        else:
            require(source["providerId"] == "attribute" and source["context"] == "target", source)
            key = flat(source["attribute"]["attributeId"])
            fields.add(key)
            operand = baseline(key)
            expr.update(attribute=key, when="start")
    return expr, expr["times"] * (operand + expr["before"]) + expr["plus"]


def effects(db):
    links = unique(db.execute("SELECT effect_id, modifier_id FROM effect_weapon_modifier"))
    programs = []
    fields = set()
    operations = {"add": "add", "add_mul": "percent", "add_div": "percent_less",
                  "override": "set", "mul": "multiply"}
    for row in db.execute("SELECT * FROM effect_def"):
        name = row["effect_id"]
        lifetime = row["duration_policy"]
        d = dict(effect=name, lifetime="endless" if lifetime == "infinite" else lifetime,
                 at_once=bool(row["execute_on_apply"]))
        if row["duration_ms"]:
            d.update(duration_ms=row["duration_ms"])
        if row["period_ms"]:
            d.update(period_ms=row["period_ms"], final_tick="expiry_first")
        stack = json.loads(row["stacking_json"])
        if stack.get("mode") == "by_target":
            require(stack["overflow"] in ("reject", "refresh_only"), stack)
            d["stacking"] = dict(by="target", max=stack["maxStacks"],
                                 full="refuse" if stack["overflow"] == "reject" else "refresh",
                                 again=stack.get("durationRefresh", "restart"))
        modifiers = json.loads(row["modifiers_json"])
        # Exercise division at four levels, percentage bonuses at two, and links at three.
        level = {"add_div": 4, "add_mul": 2}.get(modifiers[0]["operation"], 3) if modifiers else 3
        inputs, expected = {}, {}
        for source in modifiers:
            field = flat(source["attributeId"])
            require(source["phase"] in ("continuous", "execute") and field not in expected, source)
            active = source["phase"] == "continuous"
            fields.add(field)
            op = operations[source["operation"]]
            amount, value = magnitude(source["magnitude"], inputs, level, fields)
            if op in ("percent", "percent_less"):
                require(active and isinstance(amount, dict), source)
                amount["plus"] -= 1
            d.setdefault("while_active" if active else "on_tick", []).append(
                dict(attribute=field, amount=amount, op=op, per_stack=False, per_copy=False))
            if row["period_ms"]:
                require(op == "add" and not active, source)
                hits = (row["duration_ms"] - 1) // row["period_ms"] + int(d["at_once"])
                value *= hits
            n = float(baseline(field))
            if op == "add":
                expected[field] = n + value
            elif op == "set":
                expected[field] = value
            elif op == "percent_less":
                expected[field] = n / value
            else:
                expected[field] = n * value
        programs.append(dict(definition=d, inputs=inputs, expected=expected, weapon=links.pop(name, ""), level=level))
    require(not links, links)
    owner = {key: dict(amount=baseline(key)) for key in fields}
    if "health" in owner:
        owner["health"].update(kind="pool", cap_id="max_health")
    return dict(programs=programs, attributes=owner)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    db = sqlite3.connect(":memory:")
    db.row_factory = sqlite3.Row
    try:
        for table in ("attribute_def", "effect_def", "effect_weapon_modifier"):
            db.executescript((args.database / table / (table + ".sql")).read_text(encoding="utf-8-sig"))
        catalogs = {"AttributeDefs": attributes(db), "EffectDefs": effects(db)}
    finally:
        db.close()
    args.output.mkdir(parents=True, exist_ok=True)
    for name, catalog in catalogs.items():
        path = args.output / (name + ".json")
        path.write_text(json.dumps(catalog, sort_keys=True, separators=(",", ":"), allow_nan=False), encoding="utf-8")
        print(path, path.stat().st_size)


if __name__ == "__main__":
    main()
