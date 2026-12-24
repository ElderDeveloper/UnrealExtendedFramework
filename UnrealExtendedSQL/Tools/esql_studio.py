"""Read-only analysis, reviewed column metadata and derived catalog output."""
from collections import Counter
from fnmatch import fnmatchcase
from statistics import median, fmean
import re

from esql_deploy import deploy
from esql_publish import hold_source, require_settled
from esql_schema import metadata
from esql_source import (compile_tree, decode, digest, encoded, key, manifest, name, parse,
                         read_tree, require)


def stage_catalog(source, content, revision):
    """Only write to a reserved generated folder. Refuse stale previews or unrelated files."""
    with hold_source(source):
        require_settled(source)
        files = read_tree(source)
    spec = manifest(files)
    require(spec["revision"] == revision, "Source changed after validation. Rebuild the catalog")
    target = content.resolve() / "ExtendedSQLGenerated" / name(spec["id"])
    require(target.resolve() == target and not target.is_relative_to(source.resolve())
            and not source.resolve().is_relative_to(target), "Separate generated catalog and source directories")
    outputs = {}
    _, image, _ = compile_tree(files, bundle=outputs)
    outputs["Catalog.db"] = image
    profile = parse(files["profile.json"])
    world = profile["databases"].setdefault("world", {"storage": "memory", "tables": []})
    world.setdefault("attach", ["catalog"])
    outputs["profile.json"] = encoded(profile)
    # Keep command/query ids inside contracts. Stable, reserved basenames avoid collisions with world/seed.
    contracts = [path for path in sorted(files) if path.startswith(("queries/", "commands/")) and path.endswith(".sql")]
    require(len(contracts) <= 256, "Runtime bundles support at most 256 contracts")
    listing = ["# Generated Extended SQL contracts"]
    for index, path in enumerate(contracts):
        base = f"binding_{index:03}"
        listing.append(base)
        for suffix in (".sql", ".contract.json"):
            outputs[base + suffix] = files[path[:-4] + suffix].encode()
    outputs["contracts.txt"] = ("\n".join(listing) + "\n").encode()
    return deploy(source, target, spec, outputs)


def summarize(info, column, rows, bins):
    position = info["columns"].index(column)
    pairs = [(decode(row[position]), row) for row in rows if row[position]["type"] != "null"]
    values = [value for value, _ in pairs]
    counts = Counter(values)
    stats = dict(column=column, count=len(values), nulls=len(rows) - len(values), distinct=len(counts),
                 duplicates=len(values) - len(counts))
    if not values or not all(type(value) in (int, float) for value in values):
        return stats
    ordered = sorted(values)
    low, high = ordered[0], ordered[-1]
    half = max(1, len(ordered) // 2)
    q1, q3 = median(ordered[:half]), median(ordered[-half:])
    spread = (q3 - q1) * 1.5
    histogram = [0] * (1 if high == low else bins)
    outliers = []
    for value, row in pairs:
        index = int(((value - low) / (high - low)) * bins) if high != low else 0
        histogram[min(index, len(histogram) - 1)] += 1
        if value < q1 - spread or value > q3 + spread:
            outliers.append(dict(key=key(row, info), value=value))
    return dict(stats, minimum=low, maximum=high, mean=fmean(values), median=median(ordered),
                histogram=histogram, outlier_count=len(outliers), outliers=outliers[:50])


def profile_table(state, baseline, req):
    table = req["table"]
    info = state["tables"][table]
    previous = baseline["tables"].get(table)
    bins = req.get("bins", 10)
    require(type(bins) is int and 1 <= bins <= 100, "Histogram requires 1 to 100 bins")
    group = req.get("group", "")
    groups = {}
    if group:
        position = info["columns"].index(group)
        for row in info["rows"]:
            groups.setdefault(encoded(row[position]), []).append(row)
            require(len(groups) <= 200, "Group by a column with at most 200 categories")
    fields = []
    for column in info["columns"]:
        stats = summarize(info, column, info["rows"], bins)
        if previous and column in previous["columns"]:
            stats["baseline"] = summarize(previous, column, previous["rows"], bins)
        if groups and "mean" in stats:
            stats["groups"] = [dict(summarize(info, column, rows, bins), group=parse(label))
                               for label, rows in groups.items()]
        fields.append(stats)
    return dict(table=table, rows=len(info["rows"]), columns=fields)


DEFAULTS = [
    ("*_class_ref", "class"), ("*_class_path", "class"), ("*_asset_path", "asset"),
    ("*_ref", "asset"), ("*_json", "json"), ("*_tag", "tag"), ("display_name", "localized"),
]


def descriptor(kind, bound, table):
    require(kind in ("asset", "class", "tag", "enum", "localized", "json"), "Unknown suggested type")
    field = {"asset": "class", "class": "base", "enum": "enum", "localized": "namespace", "tag": "root"}.get(kind)
    if kind == "enum":
        require(bound, "Specify the Unreal enum path")
    result = {"type": kind}
    if field and (bound or kind == "localized"):
        result[field] = bound or table
    return result


def suggestions(files, state, req):
    table = req["table"]
    info = state["tables"][table]
    meta = metadata(files, state)[table]
    skip = set(info["keys"]) | set(meta["columns"])
    for ref in meta["foreign_keys"]:
        skip.update(ref["columns"])
    rules = list(req.get("rules", []))
    if req.get("defaults", True):
        rules.extend(dict(pattern=p, type=t) for p, t in DEFAULTS)
    result = []
    for column, sql_type in zip(info["columns"], info["types"]):
        if column in skip or not any(token in sql_type.upper() for token in ("TEXT", "CHAR", "CLOB")):
            continue
        for rule in rules:
            if fnmatchcase(column, rule["pattern"]):
                if rule["type"] != "ignore":
                    result.append(dict(column=column, pattern=rule["pattern"],
                                       descriptor=descriptor(rule["type"], rule.get("bound", ""), table)))
                break
    return result


def apply_metadata(files, accepted):
    result = dict(files)
    for table, additions in accepted.items():
        path = f"columns/{name(table)}.json"
        doc = parse(files.get(path, "{}"))
        doc["table"] = table
        fields = doc.setdefault("columns", {})
        for column, spec in additions.items():
            require(name(column) not in fields, f"Existing metadata for {table}.{column}")
            fields[column] = spec
        result[path] = encoded(doc).decode()
    return result


def do_profile_table(s):
    return profile_table(s.state, s.original, s.req)


def reviewed_suggestions(s):
    proposals = suggestions(s.files, s.state, s.req)
    return proposals, digest(encoded([s.revision, s.req["table"], proposals]))


def do_suggest_columns(s):
    proposals, review = reviewed_suggestions(s)
    return dict(review=review, suggestions=proposals)


def do_apply_suggestions(s):
    proposals, review = reviewed_suggestions(s)
    require(s.req.get("review") == review, "Review the current suggestions before accepting")
    selected, choices = s.req["selected"], {p["column"]: p["descriptor"] for p in proposals}
    require(type(selected) is list and selected and set(selected) <= set(choices), "Select suggested columns")
    s.files = apply_metadata(s.files, {s.req["table"]: {col: choices[col] for col in selected}})
