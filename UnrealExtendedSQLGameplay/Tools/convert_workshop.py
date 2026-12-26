"""Extract one protected, single-material upgrade from trusted authored SQL.

The fixture contains private catalog IDs. Keep it in disposable host storage.
"""
import argparse
from contextlib import closing
from decimal import Decimal, ROUND_FLOOR, ROUND_HALF_DOWN
import hashlib
import json
import math
from pathlib import Path
import re
import sqlite3


def extract(db):
    config = dict(db.execute("SELECT config_key,value FROM config WHERE config_key LIKE 'rune_bench.%'"))
    target = config["rune_bench.lesson_rune"]
    seal = config["rune_bench.warding_seal_item_def_id"]
    level = int(config["rune_bench.warding_seal_min_level"])
    if not 0 < level < 64 or int(config["rune_bench.warding_seal_max_per_attempt"]) != 1:
        raise ValueError("Need exactly one protection item at a positive level")
    recipe = db.execute("""
        SELECT f.gold_cost,f.bar_item_def_id,f.bar_quantity
        FROM item_def i JOIN rune_family f ON f.rune_family_id=json_extract(i.traits_json,'$.Rune.family.value')
        WHERE i.item_def_id=? AND i.item_type='Rune' AND i.max_stack=1
        AND f.can_upgrade=1 AND f.material_quantity=0""", (target,)).fetchone()
    if not recipe:
        raise ValueError("Need an upgradable lesson item with one material")
    gold_base, material, bar_base = recipe
    if len({target, seal, material}) != 3:
        raise ValueError("Distinct identities required")

    def charge(base, key, mode):
        multiplier = Decimal(config["rune_bench." + key])
        if not Decimal("0") < multiplier <= Decimal("10"):
            raise ValueError("Invalid growth")
        return int((base * multiplier ** (level + 1)).to_integral_value(rounding=mode))

    gold = charge(gold_base, "upgrade_gold_growth", ROUND_FLOOR)
    units = charge(bar_base, "upgrade_bar_growth", ROUND_HALF_DOWN)
    odds = db.execute("SELECT base_success,destroy_share FROM rune_upgrade_odds "
                      "WHERE from_level<=? ORDER BY from_level DESC LIMIT 1", (level,)).fetchone()
    if not odds or not 0 < odds[0] < 1 or not 0 < odds[1] <= 1:
        raise ValueError("No destructive outcome for the selected starting level")
    if not 1 <= gold <= 1_000_000 or not 1 <= units < 5:
        raise ValueError("Need a partial fee from the five-piece test lot")

    def definition(name):
        row = db.execute("SELECT weight,max_stack FROM item_def WHERE item_def_id=?", (name,)).fetchone()
        if not row or not re.fullmatch("[a-z][a-z_0-9]{0,63}", name):
            raise ValueError("Invalid or missing definition")
        weight, cap = row
        if not math.isfinite(weight) or weight < 0 or cap < (5 if name == material else 1):
            raise ValueError("Unsuitable stack for the test")
        return dict(do="item_define", item=name, weight=weight, max_stack=cap)

    return dict(object=target, key=seal, item=material, target=definition(target),
                stock={"do": [definition(seal), definition(material)]},
                upgrade=dict(level=level, gold=gold, bars=units, chance=odds[0], destroy_share=odds[1]))


def fixture(catalog):
    digest = hashlib.sha256()
    with closing(sqlite3.connect(":memory:")) as db:
        db.set_authorizer(lambda op, *_: sqlite3.SQLITE_DENY if op in
                          (sqlite3.SQLITE_ATTACH, sqlite3.SQLITE_DETACH, sqlite3.SQLITE_PRAGMA) else sqlite3.SQLITE_OK)
        for name in ("config", "item_def", "rune_family", "rune_upgrade_odds"):
            data = (catalog / name / (name + ".sql")).read_bytes()
            digest.update(hashlib.sha256(data).digest())
            db.executescript(data.decode("utf-8-sig"))
        return dict(extract(db), digest=digest.hexdigest())


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("catalog", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    output = args.output.resolve()
    if output.suffix.lower() != ".json" or output.is_relative_to(args.catalog.resolve()) or output.is_relative_to(Path(__file__).resolve().parents[1]):
        cli.error("Use a new private .json file outside the plugin and catalog")
    encoded = json.dumps(fixture(args.catalog.resolve(strict=True)), allow_nan=False, separators=(",", ":"))
    with output.open("x", encoding="utf-8") as stream:
        stream.write(encoded)


if __name__ == "__main__":
    main()
