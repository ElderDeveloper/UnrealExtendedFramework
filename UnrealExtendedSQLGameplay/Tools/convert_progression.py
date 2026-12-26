"""Build an external first-rank route oracle from private talent SQL scripts.

The comparison uses path-length layers and paid ranks. It is independent of
the native priority queue and never opens a project save.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import sqlite3


def load_tables(path, grant=None):
    sql = sqlite3.connect(":memory:")
    sql.row_factory = sqlite3.Row
    digest = hashlib.sha256()

    def authorize(op, first, second, schema, origin):
        if op in (sqlite3.SQLITE_ATTACH, sqlite3.SQLITE_DETACH, sqlite3.SQLITE_PRAGMA):
            return sqlite3.SQLITE_DENY
        return sqlite3.SQLITE_OK

    try:
        sql.set_authorizer(authorize)
        for name in ("talent_tree", "talent"):
            blob = (path / name / (name + ".sql")).read_bytes()
            digest.update(hashlib.sha256(blob).digest())
            sql.executescript(blob.decode("utf-8-sig"))
        trees = {r["talent_tree_id"]: r["category"] for r in sql.execute("SELECT * FROM talent_tree")}
        rows = list(sql.execute("SELECT * FROM talent ORDER BY region_key, talent_id"))
    finally:
        sql.close()
    if not rows:
        raise ValueError("No talents in selected catalog")
    names = {row["talent_id"]: f"node_{i:05d}" for i, row in enumerate(rows)}
    categories = {value: f"category_{i}" for i, value in enumerate(sorted(set(trees.values())))}
    if not grant:
        roots = [row["talent_id"] for row in rows if row["unlocked_by_default"] and row["point_cost"] == 0]
        if len(roots) != 1:
            raise ValueError("Specify the single initial grant with --grant")
        grant, = roots
    if grant not in names:
        raise ValueError("Initial grant not present")
    nodes, parts = {}, {}
    for row in rows:
        key = names[row["talent_id"]]
        tree = row["region_key"]
        links = []
        for field in ("connected_node_ids_json", "prerequisite_ids_json"):
            values = json.loads(row[field])
            if not isinstance(values, list) or not all(isinstance(v, str) for v in values):
                raise ValueError("Malformed connection or prerequisite list for " + key)
            links.extend(values)
        center = "__Center" in links
        parents = list(dict.fromkeys(names[k] for k in links if k != "__Center"))
        weight, cap = row["point_cost"], row["max_rank"]
        if not isinstance(weight, int) or not 0 <= weight <= 10000 or not isinstance(cap, int) or not 1 <= cap <= 256:
            raise ValueError("Invalid cap or nonintegral pricing policy for " + key)
        nodes[key] = {"category": categories[trees[tree]], "cap": cap,
                      "entry": bool(row["unlocked_by_default"] or center),
                      "from": parents, "price": weight * 100, "increase": weight * 4}
        parts[key] = tree
    if any(parts[key] != parts[prev] for key, row in nodes.items() for prev in row["from"]):
        raise ValueError("A first-rank connection leaves the destination tree")
    return nodes, names[grant], digest.hexdigest()


def oracle(nodes, root, offset):
    """Minimize total price, then length, then the sequence of source-row ordinals."""
    best = {}
    frontier = {(root, 0): (0, ())}
    children = {k: [] for k in nodes}
    for name, row in nodes.items():
        for prev in row["from"]:
            children[prev].append(name)
    entries = [k for k, d in nodes.items() if d["entry"] or root in d["from"]]
    for length in range(1, min(len(nodes), 256) + 1):
        upcoming = {}
        for (last, paid), (cost, route) in frontier.items():
            for name in entries if length == 1 else children[last]:
                if name == root or name in route:
                    continue
                base = nodes[name]["price"]
                due = min(2147483647, math.floor(base * (1.0 + .04 * (offset + paid)) + .5))
                key = name, paid + int(base > 0)
                candidate = cost + due, route + (name,)
                if candidate[0] > 2147483647:
                    continue
                if key not in upcoming or candidate < upcoming[key]:
                    upcoming[key] = candidate
                answer = candidate[0], length, candidate[1]
                if name not in best or answer < best[name]:
                    best[name] = answer
        frontier = upcoming
        if not frontier:
            break
    if set(best) != set(nodes) - {root}:
        raise ValueError("Some first ranks are unreachable under the declared gate and price rules")
    return {"offset": offset, "total": sum(r[0] for r in best.values()),
            "answers": {n: {"cost": c, "path": path} for n, (c, _, path) in sorted(best.items())}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--grant")
    args = parser.parse_args()
    out = args.output.resolve()
    if out.suffix.lower() != ".json" or out.is_relative_to(args.catalog.resolve()) or out.is_relative_to(Path(__file__).resolve().parents[1]):
        parser.error("Supply an external .json destination outside the catalog and plugin.")
    nodes, root, digest = load_tables(args.catalog, args.grant)
    cases = [oracle(nodes, root, offset) for offset in (0, 1, 10, 25)]
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(dict(nodes=nodes, grant=root, cases=cases, digest=digest), separators=(",", ":")), encoding="utf-8")
    print("Source digest:", digest)
    print(len(nodes), "nodes,", sum(len(c["answers"]) for c in cases), "routes, sums",
          [c["total"] for c in cases], "longest", max(len(a["path"]) for c in cases for a in c["answers"].values()))


if __name__ == "__main__":
    main()
