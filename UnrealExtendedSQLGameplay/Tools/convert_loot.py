"""Build a private resolver fixture from trusted catalog scripts and the Edition 4 archive.

Both JSON files are private and must remain outside the plugin and the catalog.
No live game, user save or project database is opened.
"""
import argparse
import hashlib
import html
import json
import math
from pathlib import Path
import random
import re
import sqlite3
import struct


TABLES = ("loot_table", "loot_table_entry", "loot_table_tier", "loot_table_entry_tier",
          "loot_item_chance", "item_def", "rarity_def", "config")
ARCHIVE = "e06d6b5980dc602a93811218e7dc5ab026904bb53aac2d103056f36746b89357"


def require(test, reason):
    if not test:
        raise ValueError(reason)


def historical(document):
    text = document.read_text(encoding="utf-8")
    files = {f: html.unescape(s) for f, q, s in
             re.findall(r'FILES\["(loot(?:/[^"]+|\.py))"\] = r("""|\'\'\')(.*?)\2', text, re.S)}
    digest = hashlib.sha256("".join(k + "\0" + v for k, v in sorted(files.items())).encode()).hexdigest()
    # Never run changed embedded code. Review a changed archive separately.
    require(digest == ARCHIVE, "Edition 4 archive missing or changed")
    env = {}
    exec(compile(files["loot.py"], "edition4/loot.py", "exec"), env)
    roller = env["roll"]

    class Tape(random.Random):
        def random(self):
            self.calls += 1
            return 0.6

        def randint(self, low, high):
            require(low == high, "Unexpected historical range")
            return low

    def run(row, **kwargs):
        tape = Tape(42)
        tape.calls = 0
        base = {"entries": [{"id": "old", "chance": 1, **row}]}
        out = roller({"probe": base}, "probe", tape, **kwargs)
        return out, tape.calls

    empty, calls = run({"reward": []})
    luck, _ = run({"chance": 0.5}, luck=1)
    inf = False
    try:
        run({"value": 1})
    except OverflowError:
        inf = True
    child = {"entries": [{"id": "child", "chance": 1, "value": 10}], "most_value": 20}
    parent = {"entries": [{"id": "call", "chance": 1, "reward": {"do": "loot_roll", "table": "child"}}],
              "most_value": 1}
    nested = roller({"child": child, "parent": parent}, "parent", random.Random(42))
    db = sqlite3.connect(":memory:")
    now = 0
    db.create_function("esql_now", 0, lambda: now)
    try:
        for name in ("loot_tally", "loot_roll"):
            db.executescript(files["loot/schema/" + name + ".sql"])
        db.execute("CREATE TABLE rule_event(type,player_id,subject,data,at)")

        def command(name, **params):
            sql = files["loot/commands/loot_" + name + ".sql"]
            for query in sql.split(";"):
                if query.strip():
                    db.execute(query, params)

        old = dict(roll="chest", table="old", holder="player", seed=42, result="[]", choose=0, seconds=1)
        command("open", **old)
        now = 1
        command("pay", roll="chest", picked="[]")
        late = db.execute("SELECT picked FROM loot_roll").fetchone()[0] == "[]"
        command("forget", rolls="[]")
        command("open", **{**old, "seed": 13})
        reopened = db.execute("SELECT seed FROM loot_roll").fetchone()[0] == 13
        for _ in range(2):
            command("note", rows=json.dumps([dict(holder="player", counter="pity", was=0, now=0, hits=1)]))
        aba = db.execute("SELECT hits FROM loot_tally").fetchone()[0] == 2
    finally:
        db.close()
    cases = dict(fixed_gate_calls=calls, empty_counts=bool(empty), fractional_luck=bool(luck),
                 uncapped_overflow=inf, nested_overspend=bool(nested), stale_note=aba,
                 expired_payment=late, key_reused=reopened)
    require(calls == 2 and all(cases.values()), "Historical cases changed " + str(cases))
    return dict(digest=digest, **cases)


def read(root):
    db = sqlite3.connect(":memory:")
    db.row_factory = sqlite3.Row
    db.set_authorizer(lambda op, *_: sqlite3.SQLITE_DENY if op in
                      (sqlite3.SQLITE_ATTACH, sqlite3.SQLITE_DETACH, sqlite3.SQLITE_PRAGMA) else sqlite3.SQLITE_OK)
    data, digest = {}, hashlib.sha256()
    try:
        for name in TABLES:
            data_bytes = (root / name / (name + ".sql")).read_bytes()
            digest.update(name.encode() + b"\0" + hashlib.sha256(data_bytes).digest())
            db.executescript(data_bytes.decode("utf-8-sig"))
            data[name] = [dict(r) for r in db.execute(f"SELECT * FROM {name} ORDER BY 1,2")]
        blocked = {s.strip() for s in db.execute("SELECT value FROM config WHERE config_key='demo.items_out'").fetchone()[0].split(",")}
        blocked.update(row[0] for row in db.execute("""
          SELECT item_def_id FROM item_def d WHERE d.item_type='Potion' OR EXISTS(
            SELECT 1 FROM item_def p WHERE p.item_def_id=json_extract(d.traits_json,'$.LearnRecipe.itemDefId.value')
            AND p.item_type='Potion')"""))
        return data, blocked, digest.hexdigest()
    finally:
        db.close()


def item_traits(row):
    traits = json.loads(row["traits_json"] or "{}")
    require("NoDrop" not in traits and row["item_type"].lower() != "tool", "Ineligible item " + row["item_def_id"])
    return traits


def convert(table, entries, data, items, grades, rules):
    ref = table["loot_table_id"]
    require(table["is_enabled"], "Disabled table " + ref)
    plan = dict(do="loot_roll", roll="probe", exact_tier=True, picks=table["pool_rolls_min"],
                max_picks=table["pool_rolls_max"], entries=[], qualities={
                    str(k): g["default_drop_weight"] for k, g in grades.items()})
    for t in data["loot_table_tier"]:
        if t["loot_table_id"] != ref:
            continue
        override = dict(gate=t["table_drop_chance"], multiplier=t["quantity_multiplier"], quality_bias=t["rarity_bias"])
        cap = t["max_total_loot_cost"]
        if cap is not None and cap >= 0:
            override["most_value"] = round(100 * cap)
        for source, target in (("pool_rolls_min_override", "picks"), ("pool_rolls_max_override", "max_picks")):
            if t[source] is not None:
                override[target] = t[source]
        plan.setdefault("by_level", {})[str(t["difficulty_tier"])] = override
    for e in entries:
        key, item = e["entry_id"], e["item_def_id"]
        require(e["is_enabled"] and e["min_difficulty_tier"] == 0 and e["max_difficulty_tier"] == 4,
                "Unsupported eligibility window " + key)
        require(bool(e["chance"]) != bool(e["weight"]), "Ambiguous mechanism " + key)
        rarity = item_traits(items[item]).get("Rarity", {})
        lo = e["rarity_min"] or rarity.get("min", 1)
        hi = e["rarity_max"] or e["rarity_min"] or max(rarity.get("min", 1), rarity.get("max", 1))
        hi = max(lo, hi)
        row = dict(id=key, group=item, scope="recipient", pity_scope="party",
                   min=e["quantity_min"], max=e["quantity_max"], divisible=True,
                   quality_min=lo, quality_max=hi, quality_values={str(q): round(100 * items[item]["base_value"] *
                       grades[q]["value_multiplier"]) for q in range(lo, hi + 1)},
                   actions=[dict(do="rule_emit", event="awarded", item=item, use_count=True)])
        if e["weight"]:
            row["weight"] = e["weight"]
        else:
            row["chance"] = e["chance"]
            if item in rules:
                row.update(party_step=rules[item]["party_step"], help_step=rules[item]["pity_step"])
        for t in data["loot_table_entry_tier"]:
            if t["entry_id"] != key:
                continue
            patch = {}
            for source, target in (("quantity_min", "min"), ("quantity_max", "max"), ("chance", "chance"), ("weight", "weight")):
                if t[source + "_override"] is not None:
                    require(target in row, "Changed selection mechanism " + key)
                    patch[target] = t[source + "_override"]
            row.setdefault("by_level", {})[str(t["difficulty_tier"])] = patch
        plan["entries"].append(row)
    if not entries:
        plan["entries"] = [dict(id="filtered", chance=1, eligible=False, actions=[])]
    return plan


class Stream:
    def __init__(self, seed):
        self.state = seed
        self.draws = []

    def take(self, kind):
        self.state = (self.state * 196314165 + 907633515) & 0xffffffff
        self.draws.append(kind)
        return (self.state >> 9) / 8388608

    def span(self, lo, hi):
        if lo == hi:
            return lo
        return lo + int(struct.unpack("f", struct.pack("f", self.take("range") * (hi - lo + 1)))[0])

    def weighted(self, choices, kind):
        x = self.take(kind) * sum(weight for _, weight in choices)
        for key, weight in choices:
            x -= weight
            if x < 0:
                return key
        return choices[-1][0]


def resolve(table, entries, data, items, grades, rules, level, seed, prior, party, fortune, mult):
    # Independent, raw-source order. The normalized plan never enters this calculation.
    rng = Stream(seed)
    tier = next((t for t in data["loot_table_tier"] if (t["loot_table_id"], t["difficulty_tier"]) ==
                 (table["loot_table_id"], level)), {})
    value, grants = 0, []
    pity = {item: prior for item, r in rules.items() if r["pity_step"] > 0}
    cap = tier.get("max_total_loot_cost")
    scale = mult * tier.get("quantity_multiplier", 1)
    raw = []
    for entry in sorted(entries, key=lambda e: e["entry_id"]):
        row = dict(entry)
        for t in data["loot_table_entry_tier"]:
            if (t["entry_id"], t["difficulty_tier"]) == (entry["entry_id"], level):
                row.update({k.removesuffix("_override"): v for k, v in t.items() if k.endswith("_override") and v is not None})
        raw.append(row)

    def add(e):
        nonlocal value
        name = e["item_def_id"]
        item = items[name]
        amount = scale * rng.span(e["quantity_min"], e["quantity_max"])
        n = math.floor(amount + 1e-9)
        if amount - n > 1e-9 and rng.take("fraction") < amount - n:
            n += 1
        n = max(n, 1)
        suggested = json.loads(item["traits_json"] or "{}").get("Rarity", {})
        low = e["rarity_min"] or suggested.get("min") or 1
        high = e["rarity_max"] or e["rarity_min"] or max(suggested.get("max", 1), suggested.get("min", 1))
        q = low
        if low < high:
            weights = [(i, grades[i]["default_drop_weight"] * tier.get("rarity_bias", 1) ** (i - low))
                       for i in range(low, high + 1)]
            if sum(w for _, w in weights):
                q = rng.weighted(weights, "quality")
        unit = item["base_value"] * grades[q]["value_multiplier"]
        if unit and cap is not None and cap >= 0:
            n = min(n, int(max(0, cap - value) / unit))
        if n:
            value += unit * n
            grants.append(dict(entry=e["entry_id"], item=name, count=n, quality=q, value=round(unit * 100) * n))
            if name in pity:
                pity[name] = 0

    gate = tier.get("table_drop_chance", 1)
    if gate == 1 or gate > 0 and rng.take("gate") < gate:
        for e in raw:
            if e["weight"]:
                continue
            item = e["item_def_id"]
            chance = e["chance"]
            if 0 < chance < 1:
                r = rules.get(item, {})
                chance += pity.get(item, 0) * r.get("pity_step", 0)
                chance *= 1 + r.get("party_step", 0) * (party - 1)
                if fortune and chance < 1:
                    chance = 1 - (1 - chance) ** (1 + fortune / 100)
                if rng.take("chance") >= chance:
                    if item in pity:
                        pity[item] += 1
                    continue
            if chance:
                add(e)
        pool = [(e, e["weight"]) for e in raw if e["weight"] > 0]
        limits = [tier.get(k + "_override") if tier.get(k + "_override") is not None else table[k]
                  for k in ("pool_rolls_min", "pool_rolls_max")]
        if pool and limits[1]:
            for _ in range(min(len(pool), rng.span(*limits))):
                chosen = rng.weighted(pool, "weight")
                pool.remove((chosen, chosen["weight"]))
                add(chosen)
    return dict(level=level, seed=seed, party=party, fortune=fortune, multiplier=mult, prior=prior,
                stream=(rng.state + 2**31) % 2**32 - 2**31, trace=rng.draws, grants=grants, pity=pity)


def compile_fixture(root, document):
    data, blocked, digest = read(root)
    items = {x["item_def_id"]: x for x in data["item_def"]}
    grades = {x["rarity_id"]: x for x in data["rarity_def"]}
    rules = {x["item_def_id"]: x for x in data["loot_item_chance"]}
    tests, excluded, counts = [], [], {}
    entries = data["loot_table_entry"]
    counts.update(tables=len(data["loot_table"]), entries=len(entries), weighted=sum(bool(e["weight"]) for e in entries),
                  table_tiers=len(data["loot_table_tier"]), overrides=len(data["loot_table_entry_tier"]),
                  chances=len(rules))
    counts["independent"] = len(entries) - counts["weighted"]
    counts["demo_entries"] = sum(e["item_def_id"] not in blocked for e in entries)
    params = [(42, 10, 4, 100, 1), (1, 10, 4, 100, 1), (1, 370, 4, 100, 1),
              (42, 0, 1, 0, 1), (1, 0, 1, 0, 1), (252, 0, 1, 0, 1.05),
              (75, 4, 3, 33, 1.25), (1979, 8, 2, 91, 2), (0, 0, 1, 0, 1), (957, 0, 1, 0, 1.5)]
    special = {}
    for demo in (False, True):
        for i, table in enumerate(data["loot_table"]):
            key = table["loot_table_id"]
            rows = [r for r in entries if r["loot_table_id"] == key]
            if demo:
                excluded.extend(e["entry_id"] for e in rows if e["item_def_id"] in blocked)
                rows = [e for e in rows if e["item_def_id"] not in blocked]
            plan = convert(table, rows, data, items, grades, rules)
            args = (table, rows, data, items, grades, rules)
            trials = [resolve(*args, level, *spec) for level in range(5) for spec in params]
            tests.append(dict(table=i, demo=demo, plan=plan, cases=trials))
            if not demo and [r["chance"] for r in rows] == [0.03, 0.12]:
                special["helper"] = i
                require([r["stream"] for r in trials[:2]] == [905216364, 1372837771], "Helper stream changed")
                require([len(r["grants"]) for r in trials[:3]] == [2, 1, 2], "Helper grants changed")
            if not demo and len(rows) == 1 and rows[0]["weight"] and rows[0]["item_def_id"] in rules:
                special["chest"] = i
                marker = next(resolve(*args, 0, n, 0, 1, 0, 1) for n in range(2000)
                              if resolve(*args, 0, n, 0, 1, 0, 1)["grants"][0]["quality"] == 5)
                special["marker"] = marker
            if not demo and any(t["difficulty_tier"] == 3 and t["quantity_min_override"] == 70
                                and t["quantity_max_override"] == 100 and
                                t["entry_id"] in {row["entry_id"] for row in rows} for t in data["loot_table_entry_tier"]):
                special["forge"] = i
    require(len(special) == 4, "Missing worked tier, helper or marker examples")
    require(all(len(x["trace"]) <= 96 for t in tests for x in t["cases"]), "Native trace budget exceeded")
    rejected = {}
    for kind, item in (("tool", dict(item_type="Tool", item_def_id="probe")),
                       ("protected", dict(item_type="", item_def_id="probe", traits_json='{"NoDrop":{}}'))):
        try:
            item_traits({"traits_json": "{}", **item})
        except ValueError:
            rejected[kind] = True
        require(kind in rejected, "Invalid item accepted " + kind)
    old = historical(document)
    counts["trials"] = sum(len(t["cases"]) for t in tests)
    counts["empty_demo"] = sum(t["demo"] and t["plan"]["entries"][0]["id"] == "filtered" for t in tests)
    report = dict(digest=digest, counts=counts, old=old, excluded=excluded, rejected=rejected,
                  tables=[r["loot_table_id"] for r in data["loot_table"]],
                  limits=["Snapshot projection, no live game connections", "Core rolls compare party inputs supplied by host",
                          "Values expressed in hundredths", "Empty demo tables use one statically excluded row"])
    return dict(version=1, digest=digest, counts=counts, tests=tests, old=old, special=special), report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("archive", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    out = args.output.resolve()
    if out.suffix.lower() != ".json" or out.is_relative_to(args.catalog.resolve()) or out.is_relative_to(Path(__file__).resolve().parents[1]):
        parser.error("Choose a private output .json outside the catalog and plugin")
    fixture, audit = compile_fixture(args.catalog, args.archive)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(fixture, allow_nan=False, separators=(",", ":")), encoding="utf-8")
    out.with_suffix(".audit.json").write_text(json.dumps(audit, indent=2), encoding="utf-8")
    print(fixture["digest"], fixture["counts"])
    print("Archive", fixture["old"])


if __name__ == "__main__":
    main()
