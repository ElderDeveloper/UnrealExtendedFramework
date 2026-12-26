"""Compile private quest travel projections and in-memory site draws for Quests.RiftRecovery."""
import argparse
from collections import defaultdict
import json
from pathlib import Path

from narrative_fixture import read_scripts, snake, translate_step

MASK = (1 << 32) - 1


def stream(seed):
    value = 2166136261
    for octet in b"challenge":
        value = ((value ^ octet) * 16777619) & MASK
    state = value ^ seed
    while True:
        state = (state + 0x6D2B79F5) & MASK
        mixed = ((state ^ (state >> 15)) * (state | 1)) & MASK
        mixed ^= (mixed + ((mixed ^ (mixed >> 7)) * (mixed | 61))) & MASK
        yield (mixed ^ (mixed >> 14)) / (1 << 32)


def plan(routes, sites, count, spacing, seed):
    """Independent one-slot, unit-weight specialization of the private project's challenge planner."""
    random = stream(seed)
    main = [r for r in routes if not r["boss"]]
    boss = [r for r in routes if r["boss"]]
    count = min(count, len(main))

    def draw(pool, limit, used, gap):
        result = []
        while pool and len(result) < limit:
            entry = pool.pop(int(next(random) * len(pool)))
            choices = [i for i, site in enumerate(sites) if site["tag"] == entry["tag"] and i not in used
                       and all(abs(site["m"] - sites[j]["m"]) >= gap for j in used)]
            if choices:
                next(random)  # One fitting card still consumes a weight draw.
                index = choices[0 if len(choices) == 1 else int(next(random) * len(choices))]
                used.add(index)
                result.append((entry, index))
        return result

    best = []
    for _ in range(8):
        attempt = draw(main[:], count, set(), spacing)
        if len(attempt) > len(best):
            best = attempt
        if len(best) == count:
            break
    best += draw(boss, 1, {i for _, i in best}, 0)
    return [f"{r['quest']}/{r['card']}/{i}" for r, i in best]


def travel(rows):
    # Project an already-open tracker, where the host has passed the parents.
    by_destination = defaultdict(list)
    quiet = []
    for quest in rows:
        for objective in json.loads(quest["objectives_json"]):
            fields = objective["config_json"]
            if isinstance(fields, str):
                fields = json.loads(fields)
            step, _ = translate_step(objective, fields)
            case = dict(quest_id=snake(quest["quest_def_id"]), step=dict(step, optional=False, needs=[]))
            if fields.get("quiet_until_done"):
                quiet.append(case)
            elif not step["quiet"] and not step["hidden"] and "board" in step.get("poi", ""):
                by_destination[step["poi"], step["quest_step_id"]].append(case)
    for (point, _), group in sorted(by_destination.items()):
        if len(group) >= 2 and quiet and group[0]["quest_id"] != group[1]["quest_id"]:
            return dict(point=point, visible=group[:2], quiet=quiet)
    raise ValueError("Missing shared board objectives or quiet tracker entries")


def compile_routes(source):
    rows, digest = read_scripts(source, ("rift_challenge", "config", "fame_milestone", "quest"))
    cfg = {r["config_key"]: r["value"] for r in rows["config"]}
    count = int(cfg["rift.challenge.quests_per_run"])
    spacing = float(cfg["rift.challenge.min_site_spacing_m"])
    quests = [q for q in rows["rift_challenge"] if q["kind"] == "quest"]
    cards = [c for c in rows["rift_challenge"] if c["kind"] == "card"]
    ids = sorted({c["rift_id"] for c in cards if c["quest_type"] == "boss" and c["rift_id"]})
    if not ids or not 1 <= count <= 16 or not 0 < spacing < 10000:
        raise ValueError("Missing boss routes or invalid challenge configuration")
    trials = []
    for location in ids:
        routes = []
        # Rank zero only. Explicitly fail if the reviewed single-card specialization changes.
        for quest in quests:
            if (quest["quest_type"] in ("rescue", "captive", "tutorial") or quest["min_difficulty_rank"] > 0
                    or quest["rift_id"] not in ("", location)):
                continue
            name = quest["challenge_id"]
            matched = [c for c in cards if name in json.loads(c["fits_json"]) and c["min_difficulty_rank"] <= 0
                       and c["rift_id"] in ("", location)]
            if len(matched) != 1 or quest["slots"] != 1 or quest["weight"] != 1 or matched[0]["weight"] != 1:
                raise ValueError(f"Unsupported route {name}")
            card = matched[0]
            tags = json.loads(card["site_tags_json"])
            if len(tags) != 1:
                raise ValueError(f"Expected one site class for {name}")
            routes.append(dict(quest=name, card=card["challenge_id"], tag=tags[0], boss=quest["quest_type"] == "boss"))
        if len(routes) <= count or sum(r["boss"] for r in routes) != 1:
            raise ValueError("Missing main or boss candidates")
        tags = sorted({r["tag"] for r in routes})
        for sparse in [False, True]:
            # Synthetic, sorted marker positions. Scarcity forces all eight attempts.
            sites = [dict(tag=tag, m=(2 if sparse else 30) * i)
                     for i, tag in enumerate(tags if sparse else tags * 3)]
            draws = [dict(seed=seed, stops=plan(routes, sites, count, spacing, seed)) for seed in range(1, 65)]
            trials.append(dict(location=location, sparse=sparse, routes=routes, sites=sites, draws=draws))
    return dict(version=1, digest=digest, quests=len(quests), cards=len(cards), count=count, spacing=spacing,
                trials=trials, travel=travel(rows["quest"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    source, out = args.catalog.resolve(strict=True), args.output.resolve()
    if out.suffix.lower() != ".json" or source in out.parents or Path(__file__).resolve().parents[1] in out.parents:
        parser.error("Use a private scratch JSON file outside the catalog and plugin")
    data = compile_routes(source)
    out.write_text(json.dumps(data, separators=(",", ":")) + "\n", encoding="utf-8")
    print(f"{data['quests']} quests, {data['cards']} cards, {len(data['trials'])} site layouts, "
          f"{sum(len(t['draws']) for t in data['trials'])} draws, {len(data['travel']['quiet'])} quiet steps.")


if __name__ == "__main__":
    main()
