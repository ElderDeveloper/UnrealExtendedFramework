"""Compile a visual read against the current catalog draft and the project's world schema."""
from contextlib import closing
from copy import deepcopy
import re
import sqlite3

import esql_schema
from esql_query import budget as check_budget
from esql_source import apply_script, name, parse, quote, require, snapshot


TYPES = {"TEXT": "text", "INT": "int64", "INTEGER": "int64", "BLOB": "bytes", "REAL": "double"}
COMPARE = ("=", "!=", "<", "<=", ">", ">=", "LIKE", "IS NULL", "IS NOT NULL")
AGGREGATES = ("", "COUNT", "MIN", "MAX", "SUM", "AVG")


def relations(state, files):
    """Keep the SQL schema qualifier explicit even when only one database has a given name."""
    profile = parse(files["profile.json"])
    with closing(sqlite3.connect(":memory:")) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        for table in sorted(profile["databases"].get("world", {}).get("tables", [])):
            path = f"schema/{table}"
            apply_script(db, files.get(path + ".sql", files.get(path + ".generated.sql")), "schema")
        world = snapshot(db)

    tables = {}
    for namespace, data in (("catalog", state), ("main", world)):
        metadata = esql_schema.metadata(files, data)
        targets = esql_schema.parents(data)
        for table, info in sorted(data["tables"].items()):
            require(table not in tables, f"Ambiguous table {table}")
            fields = {}
            for field, declared in zip(info["columns"], info["types"]):
                # Non-strict primary keys can admit NULL. The schema model omits such keys.
                optional = field in metadata[table]["optional"]
                fields[field] = dict(type=TYPES.get(declared.upper(), ""), nullable=optional)
            tables[table] = dict(database=namespace, fields=fields, keys=info["keys"],
                                 targets=[k["target"] for k in targets if k["table"] == table], links=[])
        for table, meta in metadata.items():
            for fk in meta["foreign_keys"]:
                parent = fk["table"]
                if parent not in data["tables"]:
                    continue
                pairs = [dict(left=a, right=b) for a, b in zip(fk["columns"], fk["target"])]
                reverse = [dict(left=p["right"], right=p["left"]) for p in pairs]
                tables[table]["links"].append(dict(table=parent, pairs=pairs))
                tables[parent]["links"].append(dict(table=table, pairs=reverse))
    return tables


def existing(files):
    result = {}
    for path, text in files.items():
        if path.startswith("queries/") and path.endswith(".contract.json"):
            contract = parse(text)
            if isinstance(contract.get("visual"), dict):
                result[contract["id"]] = contract["visual"]
    return result


def compile_design(raw, tables, previous=None, *, pin_types=None):
    design = deepcopy(raw)
    if pin_types is None:
        pin_types = {}
    require(set(design) <= {"id", "table", "join", "columns", "filters", "order", "budget", "retired"},
            "Unknown visual query option")
    query = name(design["id"])
    base = name(design["table"])
    join = design.get("join")
    sides = {"left": base}
    if "join" in design:
        require(isinstance(join, dict) and set(join) == {"table", "kind", "pairs"} and join["kind"] in ("INNER", "LEFT"),
                "Select a LEFT or INNER join and map its columns")
        sides["right"] = name(join["table"])
    for table in sides.values():
        require(table in tables, f"Missing table {table}. Refresh the query design")

    def source(side):
        table = sides[side]
        return quote(tables[table]["database"]) + "." + quote(table) + " AS " + aliases[side]

    aliases = {"left": "a", "right": "b"}

    def field(column, side):
        require(side in sides, f"Missing {side} side of query")
        table = sides[side]
        spec = tables[table]["fields"].get(column)
        require(spec is not None, f"Missing column {table}.{column}")
        kind = spec["type"]
        require(kind, f"{table}.{column} has no fixed storage type. Use an explicit SQL contract")
        nullable = spec["nullable"] or (side == "right" and join["kind"] == "LEFT")
        return aliases[side] + "." + quote(column), kind, nullable

    def items(key, obj=design):
        result = obj.get(key, [])
        require(isinstance(result, list) and len(result) <= 128, f"Expected up to 128 {key}")
        return result

    pins = set()

    def pin(obj):
        identity = name(obj["id"])
        require(identity not in pins, f"Duplicate pin ID {identity}")
        pins.add(identity)
        return identity

    outputs, selected, groups, orderable, members = [], [], [], {}, set()
    grouped = False
    for spec in items("columns"):
        require(set(spec) <= {"id", "side", "column", "alias", "member", "aggregate", "hidden"},
                "Unknown projection option")
        identity = pin(spec)
        require(type(spec.get("hidden", False)) is bool, "Invalid hidden flag")
        expr, kind, nullable = field(spec["column"], spec.get("side", "left"))
        aggregate = spec.get("aggregate", "")
        require(aggregate in AGGREGATES, f"Unsupported aggregate {aggregate}")
        if aggregate:
            if aggregate in ("SUM", "AVG"):
                require(kind in ("int64", "double"), f"{aggregate} requires a numeric column")
            # Every aggregate except COUNT can yield NULL on an empty set.
            kind = {"COUNT": "int64", "AVG": "double"}.get(aggregate, kind)
            nullable = aggregate != "COUNT"
            expr = f"{aggregate}({expr})"
        pin_types[identity] = kind + ("?" if nullable else "")
        if spec.get("hidden"):
            continue
        alias = name(spec["alias"])
        require(alias not in orderable.values(), f"Duplicate result alias {alias}")
        member = spec.get("member") or "".join(part.capitalize() for part in alias.split("_"))
        require(isinstance(member, str) and re.fullmatch("[A-Za-z][A-Za-z0-9_]{0,63}", member),
                f"Invalid Blueprint member {member}")
        require(member.lower() not in members, f"Duplicate Blueprint member {member}")
        members.add(member.lower())
        if aggregate:
            grouped = True
        else:
            groups.append(expr)
        selected.append(f"{expr} AS {quote(alias)}")
        orderable[identity] = alias
        outputs.append(dict(id=identity, alias=alias, member=member, type=pin_types[identity]))
    require(outputs, "Select at least one visible output")

    params, predicates, on, on_keys = [], [], [], {"left": set(), "right": set()}
    for condition in items("filters"):
        require(set(condition) <= {"id", "side", "column", "op", "name", "on"}, "Unknown filter option")
        side = condition.get("side", "left")
        expr, kind, _ = field(condition["column"], side)
        op = condition["op"]
        require(op in COMPARE, "Unsupported filter operator")
        require(op != "LIKE" or kind == "text", "LIKE requires text")
        attachment = condition.get("on", False)
        require(type(attachment) is bool and (not attachment or join), "ON filter needs a join")
        sql = f"{expr} {op}"
        identity = pin(condition)
        pin_types[identity] = None if op.startswith("IS ") else kind
        if not op.startswith("IS "):
            parameter = name(condition["name"])
            require(all(p["name"] != parameter for p in params), f"Duplicate input name {parameter}")
            params.append(dict(id=identity, name=parameter, type=kind))
            sql += " :" + parameter
            if op == "=" and attachment:
                on_keys[side].add(condition["column"])
        (on if attachment else predicates).append(sql)

    # Removed pins remain reserved even after closing the designer or publishing.
    require(isinstance(design.get("retired", []), list), "Invalid deleted pin IDs")
    retired = set(map(name, design.get("retired", [])))
    if previous:
        retired.update(previous.get("retired", []))
        retired.update(p["id"] for k in ("columns", "filters") for p in previous.get(k, []) if p["id"] not in pins)
        for old, new in (("columns", "filters"), ("filters", "columns")):
            reserved = {p["id"] for p in previous.get(old, [])}
            require(not reserved.intersection(p["id"] for p in design.get(new, [])),
                    "Existing pin IDs cannot switch direction")
    require(not retired.intersection(pins), "A deleted pin ID cannot be reused")
    if retired:
        design["retired"] = sorted(retired)

    lines = ["SELECT " + ",\n       ".join(selected), "FROM " + source("left")]
    if join:
        pairs, links = [], []
        for pair in items("pairs", join):
            require(set(pair) == set(sides), "Map both sides of every join key")
            left, right = pair["left"], pair["right"]
            a, kind, _ = field(left, "left")
            b, other, _ = field(right, "right")
            require(kind == other, f"Join storage types differ for {left} and {right}")
            require(left not in on_keys["left"] and right not in on_keys["right"], "Duplicate join key component")
            on_keys["left"].add(left)
            on_keys["right"].add(right)
            pairs.append((left, right))
            links.append(f"{a} = {b}")
        require(pairs, "Map the join columns")
        declared = [{(p["left"], p["right"]) for p in link["pairs"]} for link in tables[base]["links"]
                    if link["table"] == join["table"]]
        overlapping = [key for key in declared if key.intersection(pairs)]
        if overlapping:
            require(any(key.issubset(pairs) for key in overlapping), "Map every part of the composite foreign key")
        else:
            require(any(set(key) <= on_keys[side] for side, table in sides.items() for key in tables[table]["targets"]),
                    "A manual join must cover a full primary or unique key")
        lines.append(join["kind"] + " JOIN " + source("right") + "\n  ON " + " AND ".join(links + on))
    if predicates:
        lines.append("WHERE " + " AND ".join(predicates))
    if grouped and groups:
        lines.append("GROUP BY " + ", ".join(groups))
    order, used = [], set()
    for sort in items("order"):
        require(set(sort) == {"id", "direction"} and sort["id"] in orderable, "Order by a visible output")
        require(sort["direction"] in ("ASC", "DESC") and sort["id"] not in used, "Invalid or repeated sort")
        used.add(sort["id"])
        order.append(quote(orderable[sort["id"]]) + " " + sort["direction"])
    if order:
        lines.append("ORDER BY " + ", ".join(order))

    budget = design.get("budget", {"class": "interaction", "max_rows": 100})
    cardinality = "many" if not grouped or groups else ("scalar" if len(outputs) == 1 else "one")
    if previous:
        # Hidden pins keep their type even while absent from the generated SELECT.
        old_types = {}
        saved = compile_design(previous, tables, pin_types=old_types)["contract"]
        require(saved["cardinality"] == cardinality, "Cardinality changed. Choose another query name")
        for identity in sorted(old_types.keys() & pin_types.keys()):
            require(old_types[identity] == pin_types[identity],
                    f"Pin {identity} changed type or nullability. Choose another query name")
    contract = dict(id=query, version=1, mode="read", parameters=params, columns=outputs,
                    budget=budget, cardinality=cardinality, visual=design)
    check_budget(contract, {})
    return dict(sql="\n".join(lines) + ";\n", contract=contract, design=design)


def verify_saved(identity, state, files):
    design = existing(files).get(identity)
    path = "queries/" + name(identity)
    require(design, f"{identity} is handwritten. Choose another query name")
    result = compile_design(design, relations(state, files))
    require(result["sql"] == files.get(path + ".sql") and result["contract"] == parse(files[path + ".contract.json"]),
            f"{identity} differs from its graph. Preserve manual edits and choose another query name")


def execute(action, req, state, files):
    tables = relations(state, files)
    designs = existing(files)
    if action == "visual_info":
        return dict(tables=tables, designs=designs)
    require(action == "visual_compile", "Unknown visual query operation")
    design = req["design"]
    require(f"commands/{name(design['id'])}.contract.json" not in files,
            "A command already uses this name. Choose another query name")
    return compile_design(design, tables, designs.get(design["id"]))
