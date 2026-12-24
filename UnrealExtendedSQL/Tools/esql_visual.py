"""Compile a visual read against the current draft of both databases."""
from copy import deepcopy
import re

import esql_schema
from esql_query import budget as check_budget
from esql_source import cell, decode, literal, name, parse, quote, require


TYPES = {"TEXT": "text", "INT": "int64", "INTEGER": "int64", "BLOB": "bytes", "REAL": "double"}
COMPARE = ("=", "!=", "<", "<=", ">", ">=", "LIKE", "IS NULL", "IS NOT NULL")
AGGREGATES = ("", "COUNT", "MIN", "MAX", "SUM", "AVG")
NARROWER = {"int64": ("int32", "bool")}  # The runtime reads these from the same storage.
CELLS = {"text": "text", "int64": "integer", "double": "real", "bytes": "blob"}


def relations(state, files):
    """Keep the SQL schema qualifier explicit even when only one database has a given name."""
    metadata = esql_schema.metadata(files, state)
    targets = {}
    for item in esql_schema.parents(state):
        targets.setdefault(item["table"], []).append(item["target"])
    tables = {}
    for table, info in sorted(state["tables"].items(), key=lambda item: (item[1].get("storage", ""), item[0])):
        # Non-strict primary keys can admit NULL. The schema model omits such keys.
        fields = {field: dict(type=TYPES.get(declared.upper(), ""), nullable=field in metadata[table]["optional"])
                  for field, declared in zip(info["columns"], info["types"])}
        tables[table] = dict(database="main" if info.get("storage") == "world" else "catalog", fields=fields, keys=info["keys"],
                             targets=targets.get(table, []), links=[])
    for table, meta in metadata.items():
        for fk in meta["foreign_keys"]:
            parent = fk["table"]
            if parent not in tables:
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


def baseline(identity, published, files, tables):
    """The graph that a query is compared with: the published one, or the draft's when a rename took names of the published one away.
    The draft's graph has followed the rename with the same pins."""
    before = existing(published).get(identity)
    for design in (before, existing(files).get(identity)):
        if before and design:
            known = {side: tables.get(table, {}).get("fields", {}) for side, (_, table) in sides_of(design).items()}
            used = [(pin.get("side", "left"), pin["column"]) for pin in design["columns"] + design.get("filters", [])]
            for join in [design["join"], *design.get("joins", [])] if design.get("join") else []:
                for pair in join["pairs"]:
                    used += [(join.get("from", "left"), pair["left"]), (join.get("side", "right"), pair["right"])]
            if all(column in known[side] for side, column in used):
                return design
    return None


def sides_of(design):
    """The table behind every side of a graph, with the alias that the SQL gives it."""
    first = {"left": ("a", design["table"]), **({"right": ("b", design["join"]["table"])} if design.get("join") else {})}
    return {**first, **{j["side"]: (j["side"], j["table"]) for j in design.get("joins", [])}}


def any_name(value):
    require(isinstance(value, str) and value and "\0" not in value, f"Invalid SQL id {value!r}")
    return value


def compile_design(raw, tables, previous=None, *, pin_types=None, problems=None, free=False):
    """The SQL and the contract of a graph. With a list for problems, one that cannot be saved yet still shows its SQL.
    free is for an opened file: it can hold any name and any type, its keys are its own business, and nothing is saved."""
    design, title_of = deepcopy(raw), any_name if free else name

    def expect(condition, reason):
        if problems is None:
            require(condition, reason)
        elif not condition:
            problems.append(reason)

    if pin_types is None:
        pin_types = {}
    require(set(design) <= {"id", "table", "join", "joins", "columns", "filters", "order", "budget", "retired", "node", "row", "version"},
            "Unknown visual query option")
    query = title_of(design["id"])
    title, struct, version = design.get("node", query), design.get("row", "FRow"), design.get("version", 1)
    expect(isinstance(title, str) and title.strip() and len(title) <= 64, "Give the Blueprint node a title")
    expect(isinstance(struct, str) and re.fullmatch("F[A-Z][A-Za-z0-9_]{0,62}", struct), "Use a struct name such as FMissionRow")
    require(type(version) is int and version >= 1, "The version is a whole number from 1")
    base = title_of(design["table"])
    join = design.get("join")
    # "left" is the table itself, "right" the first join. Every further join names its own side, which is also its alias.
    sides, aliases, joins = {"left": base}, {"left": "a"}, {}
    if "join" in design:
        require(isinstance(join, dict) and set(join) == {"table", "kind", "pairs"} and join["kind"] in ("INNER", "LEFT"),
                "Select a LEFT or INNER join and map its columns")
        sides["right"], aliases["right"], joins["right"] = title_of(join["table"]), "b", dict(join, **{"from": "left"})
    more = design.get("joins", [])
    require(isinstance(more, list) and len(more) <= 24 and (not more or join), "Further joins follow a first one")
    for spec in more:
        require(isinstance(spec, dict) and {"side", "table", "kind", "pairs"} <= set(spec) <= {"side", "from", "table", "kind", "pairs"}
                and spec["kind"] in ("INNER", "LEFT"), "Select a LEFT or INNER join and map its columns")
        side, origin = spec["side"], spec.get("from", "left")
        require(isinstance(side, str) and re.fullmatch("[c-z]", side) and side not in sides, "A further join needs a side of its own from c to z")
        require(origin in sides, "A join starts from a table before it")
        sides[side], aliases[side], joins[side] = title_of(spec["table"]), side, dict(spec, **{"from": origin})
    for table in sides.values():
        require(table in tables, f"Missing table {table}. Refresh the query design")

    def source(side):
        table = sides[side]
        return (quote(tables[table]["database"]) + "." if tables[table]["database"] else "") + quote(table) + " AS " + aliases[side]

    def field(column, side):
        require(side in sides, f"Missing {side} side of query")
        table = sides[side]
        spec = tables[table]["fields"].get(column)
        require(spec is not None, f"Missing column {table}.{column}")
        kind = spec["type"]
        expect(kind or free, f"{table}.{column} has no fixed storage type. Use an explicit SQL contract")
        nullable = spec["nullable"] or (side in joins and joins[side]["kind"] == "LEFT")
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
        require(set(spec) <= {"id", "side", "column", "alias", "member", "aggregate", "hidden", "pin", "type", "nullable", "length"},
                "Unknown projection option")
        identity = pin(spec)
        require(all(type(spec.get(flag, False)) is bool for flag in ("hidden", "nullable", "length")), "Invalid projection flag")
        expr, kind, nullable = field(spec["column"], spec.get("side", "left"))
        aggregate = spec.get("aggregate", "")
        require(aggregate in AGGREGATES, f"Unsupported aggregate {aggregate}")
        if aggregate:
            if aggregate in ("SUM", "AVG"):
                expect(kind in ("int64", "double"), f"{aggregate} requires a numeric column")
            # Every aggregate except COUNT can yield NULL on an empty set.
            kind = {"COUNT": "int64", "AVG": "double"}.get(aggregate, kind)
            nullable = aggregate != "COUNT"
            expr = f"{aggregate}({expr})"
        if spec.get("length"):
            require(kind == "text" and not aggregate, f"The number of entries of {spec['column']} needs a JSON column")
            expr = (f"CASE WHEN json_valid({expr}) THEN CASE WHEN json_type({expr}) = 'array' "
                    f"THEN json_array_length({expr}) END END")
            kind, nullable = "int64", True
        if "type" in spec:
            require(spec["type"] in NARROWER.get(kind, ()), f"{spec['column']} cannot become a {spec['type']} pin")
            kind = spec["type"]
        nullable = nullable or spec.get("nullable", False)
        declared = kind + ("?" if nullable else "")
        # A Blueprint pin is a String, a Text or a JSON value. Its wires break when that changes, as with any other type.
        pin_types[identity] = f"{declared} {spec['pin']}" if "pin" in spec else declared
        if spec.get("hidden"):
            continue
        alias = title_of(spec["alias"])
        expect(kind, f"Choose a type for {alias}. SQLite reports none for a computed column.")
        expect(alias not in orderable.values(), f"Duplicate result alias {alias}")
        member = spec.get("member") or "".join(part.capitalize() for part in alias.split("_"))
        expect(isinstance(member, str) and re.fullmatch("[A-Za-z][A-Za-z0-9_]{0,63}", member),
               f"Invalid Blueprint member {member}")
        expect(member.lower() not in members, f"Duplicate Blueprint member {member}")
        members.add(member.lower())
        if aggregate:
            grouped = True
        else:
            groups.append(expr)
        selected.append(f"{expr} AS {quote(alias)}")
        orderable[identity] = alias
        output = dict(id=identity, alias=alias, member=member, type=declared)
        if "pin" in spec:
            require(spec["pin"] in ("localized", "json") and kind == "text", f"{alias} cannot be a {spec['pin']} pin")
            output["pin"] = spec["pin"]
        outputs.append(output)
    expect(outputs, "Select at least one visible output")

    params, predicates = [], []
    on = {side: [] for side in joins}
    covered = {side: {"left": set(), "right": set()} for side in joins}  # The columns that a join compares with one value.
    for condition in items("filters"):
        require(set(condition) <= {"id", "side", "column", "op", "name", "on", "default", "value"}, "Unknown filter option")
        side = condition.get("side", "left")
        expr, kind, _ = field(condition["column"], side)
        kind = kind or ("text" if free else "")  # An untyped column is compared with a text.
        op = condition["op"]
        require(op in COMPARE, "Unsupported filter operator")
        expect(op != "LIKE" or kind == "text", "LIKE requires text")
        attachment = condition.get("on", False)
        require(type(attachment) is bool and (not attachment or join), "ON filter needs a join")
        sql = f"{expr} {op}"
        identity = pin(condition)
        # A condition in a join belongs to the join of its own table. One on the first table belongs to the first join.
        owner, part = (side, "right") if side in joins else ("right", "left")
        fixed = "value" in condition
        pin_types[identity] = None if fixed or op.startswith("IS ") else kind
        if fixed:
            value = condition["value"]
            require(not op.startswith("IS ") and not {"name", "default"} & set(condition), "A fixed value has no name and no default")
            expect(value.get("type") == CELLS.get(kind), f"Enter a {kind} for {condition['column']}")
            condition["value"] = cell(decode(value))
            sql += " " + literal(condition["value"])
            if op == "=" and attachment:
                covered[owner][part].add(condition["column"])
        elif not op.startswith("IS "):
            parameter = name(condition["name"])
            expect(all(p["name"] != parameter for p in params), f"Duplicate input name {parameter}")
            params.append(dict(id=identity, name=parameter, type=kind, **{k: condition[k] for k in ("default",) if k in condition}))
            sql += " :" + parameter
            if op == "=" and attachment:
                covered[owner][part].add(condition["column"])
        (on[owner] if attachment else predicates).append(sql)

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
    for side, spec in joins.items():
        origin, keys = spec["from"], covered[side]
        pairs, links = [], []
        for pair in items("pairs", spec):
            require(set(pair) == {"left", "right"}, "Map both sides of every join key")
            left, right = pair["left"], pair["right"]
            a, kind, _ = field(left, origin)
            b, other, _ = field(right, side)
            expect(kind == other, f"Join storage types differ for {left} and {right}")
            expect(left not in keys["left"] and right not in keys["right"], "Duplicate join key component")
            keys["left"].add(left)
            keys["right"].add(right)
            pairs.append((left, right))
            links.append(f"{a} = {b}")
        expect(pairs, "Map the join columns")
        declared = [{(p["left"], p["right"]) for p in link["pairs"]} for link in tables[sides[origin]]["links"]
                    if link["table"] == spec["table"]]
        overlapping = [key for key in declared if key.intersection(pairs)]
        if free:
            pass
        elif overlapping:
            expect(any(key.issubset(pairs) for key in overlapping), "Map every part of the composite foreign key")
        else:
            expect(any(set(key) <= keys[part] for part, table in (("left", sides[origin]), ("right", spec["table"])) for key in tables[table]["targets"]),
                   "A manual join must cover a full primary or unique key")
        lines.append(spec["kind"] + " JOIN " + source(side) + "\n  ON " + " AND ".join(links + on[side]))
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
        expect(version >= saved["version"], f"The version of {query} cannot go back")
        if version == saved["version"]:  # A new version tells every user of the query to look again.
            expect(saved["cardinality"] == cardinality, "Cardinality changed. Raise the version or choose another query name")
            for identity in sorted(old_types.keys() & pin_types.keys()):
                expect(old_types[identity] == pin_types[identity], f"Pin {identity} changed type or nullability. "
                       "Raise the version or choose another query name")
    contract = dict(id=query, version=version, mode="read", parameters=params, columns=outputs,
                    budget=budget, cardinality=cardinality, visual=design, **{k: design[k] for k in ("node", "row") if k in design})
    try:
        check_budget(contract, {})
    except ValueError as exc:
        expect(False, str(exc))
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
