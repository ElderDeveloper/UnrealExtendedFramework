"""JSON field and rectangular paste operations on a private, typed workbench candidate."""
import csv
from decimal import Decimal, InvalidOperation
import io
import json
import math
import re

from esql_source import cell, decode, parse, require

MAX_BYTES = 1024 * 1024
MAX_DEPTH = 64
PAGE = 48


def number(token):
    # A tree round trip must agree with a binary64 consumer. Keep the actual
    # source token in storage, even for values that have an equivalent spelling.
    value = float(token)
    if len(token) < 16 and (token.isdigit() or repr(value) == token):
        return value  # Exact already, like almost every number in a game's data.
    try:
        exact = Decimal(token)
        require(exact != exact.to_integral_value() or exact.copy_abs() <= 2**53 - 1,
                "Unsafe JSON integer. Use a string for exact identifiers")
        value = float(exact)
        require(math.isfinite(value) and Decimal(str(value)) == exact, "Lossy JSON number. Quote exact decimals")
    except InvalidOperation as exc:
        raise ValueError("Invalid JSON number") from exc
    return value


def unique(pairs):
    obj = dict(pairs)
    require(len(pairs) == len(obj), "Duplicate JSON member")
    return obj


def invalid(token):
    raise ValueError(f"Invalid JSON constant {token}")


DECODER = json.JSONDecoder(parse_int=number, parse_float=number, parse_constant=invalid, object_pairs_hook=unique)
KINDS = {list: "array", dict: "object", str: "string", float: "number", bool: "boolean", type(None): "null"}
SPACE = re.compile(r"[ \t\r\n]*")


def document(raw):
    require(isinstance(raw, str) and len(raw.encode("utf-8")) <= MAX_BYTES, "JSON must be text up to 1 MiB")
    try:
        root = DECODER.decode(raw)
    except RecursionError as exc:
        raise ValueError("Excessive JSON nesting") from exc
    pending = [(root, 1)]
    while pending:
        value, depth = pending.pop()
        require(depth <= MAX_DEPTH, "Excessive JSON nesting")
        if isinstance(value, dict):
            for name, child in value.items():
                require("\0" not in name, "Embedded zero in a JSON key")
                name.encode("utf-8")
                pending.append((child, depth + 1))
        elif isinstance(value, list):
            pending.extend((child, depth + 1) for child in value)
        elif isinstance(value, str):
            value.encode("utf-8")
    return root


def fields(files, table):
    return parse(files.get(f"columns/{table}.json", "{}")).get("columns", {})


def validate(state, files):
    """Apply the same policy on builds, imports, edits and publication."""
    for table, info in state["tables"].items():
        for column, meta in fields(files, table).items():
            if meta.get("type") != "json":
                continue
            pos = info["columns"].index(column)
            require(info["types"][pos] == "TEXT", f"{table}.{column} must store JSON as TEXT")
            shape = meta.get("shape")
            require(shape is None or shape in KINDS.values(), f"Invalid JSON shape for {table}.{column}")
            for row in info["rows"]:
                raw = decode(row[pos])
                if raw is not None:  # SQL NULL is separate from the JSON literal null.
                    try:
                        root = document(raw)
                        require(shape is None or KINDS[type(root)] == shape, f"Expected a JSON {shape}")
                    except ValueError as exc:
                        raise ValueError(f"{table}.{column}: {exc}") from exc


def children(raw, start, node):
    """Find source spans with the standard decoder, after validating the entire document."""
    if not isinstance(node, (dict, list)):
        return
    pos = start + 1
    for index in range(len(node)):
        if index:
            pos = SPACE.match(raw, pos).end() + 1
        pos = SPACE.match(raw, pos).end()
        name = str(index)
        if isinstance(node, dict):
            name, pos = DECODER.raw_decode(raw, pos)
            pos = SPACE.match(raw, pos).end() + 1
            pos = SPACE.match(raw, pos).end()
        child, end = DECODER.raw_decode(raw, pos)
        yield name, pos, end, child
        pos = end


def locate(raw, path):
    root = document(raw)
    start = SPACE.match(raw).end()
    end = len(raw.rstrip(" \r\n\t"))
    for part in path:
        hit = next((item for item in children(raw, start, root) if item[0] == part), None)
        require(hit is not None, "The selected JSON path no longer exists")
        _, start, end, root = hit
    return start, end, root


def tree(raw, path, offset):
    require(type(offset) is int and offset >= 0, "Invalid JSON page")
    if raw is None:
        require(not path, "SQL NULL has no children")
        return dict(kind="SQL NULL", raw="", children=[], more=False)
    start, end, node = locate(raw, path)
    entries = []
    for i, (name, left, right, value) in enumerate(children(raw, start, node)):
        if i >= offset + PAGE:
            break
        if i >= offset:
            summary = f"{len(value)} entries" if isinstance(value, (dict, list)) else raw[left:right][:90]
            entries.append(dict(name=name, kind=KINDS[type(value)], summary=summary))
    return dict(kind=KINDS[type(node)], raw=raw[start:end] if path else raw, children=entries,
                more=isinstance(node, (list, dict)) and len(node) > offset + PAGE)


def patch(raw, path, req):
    op = req.get("operation", "replace")
    if op == "sql_null":
        require(not path, "SQL NULL applies only to a whole field")
        return None
    if op in ("replace", "add"):
        document(req["raw"])
        if op == "replace" and not path:
            return req["raw"]
    require(raw is not None, "Set the JSON root before editing a child")
    if op == "replace":
        start, end, _ = locate(raw, path)
        return raw[:start] + req["raw"] + raw[end:]
    require(op in ("add", "remove", "rename", "up", "down") and (path or op == "add"), "Invalid tree operation")
    start, end, parent = locate(raw, path if op == "add" else path[:-1])
    require(isinstance(parent, (dict, list)), "Select an object or array")
    items = [(name, raw[a:b]) for name, a, b, _ in children(raw, start, parent)]
    if op != "add":
        index = next((i for i, item in enumerate(items) if item[0] == path[-1]), None)
        require(index is not None, "Missing JSON member")
    if op == "add":
        items.append((req.get("member", ""), req["raw"]))
    elif op == "remove":
        items.pop(index)
    elif op == "rename":
        require(isinstance(parent, dict), "Only object keys can be renamed")
        items[index] = req["member"], items[index][1]
    else:
        other = index + (1 if op == "down" else -1)
        require(isinstance(parent, list) and 0 <= other < len(items), "Cannot move this array entry")
        items[index], items[other] = items[other], items[index]
    if isinstance(parent, dict):
        require(all(isinstance(name, str) for name, _ in items), "JSON member name must be text")
        new = "{" + ",".join(json.dumps(name, ensure_ascii=False) + ":" + value for name, value in items) + "}"
    else:
        new = "[" + ",".join(value for _, value in items) + "]"
    return raw[:start] + new + raw[end:]


def rectangle(req, info):
    from esql_work import parse_csv
    text = req["tsv"]
    require(isinstance(text, str) and len(text.encode()) <= MAX_BYTES, "Paste up to 1 MiB at a time")
    try:
        block = list(csv.reader(io.StringIO(text, newline=""), delimiter="\t", strict=True))
    except csv.Error as exc:
        raise ValueError(str(exc)) from exc
    require(block and block[0] and len(block) <= len(req["targets"]), "Select enough visible rows for the paste")
    first = info["columns"].index(req["column"])
    width = len(block[0])
    require(first + width <= len(info["columns"]) and all(len(line) == width for line in block), "Invalid paste rectangle")
    for target, values in zip(req["targets"], block):
        for pos, text in enumerate(values, first):
            item = parse_csv(text, info["types"][pos])
            yield dict(table=req["table"], column=info["columns"][pos], key=target["key"],
                       expected_cell=target["cells"][pos], value=item)


def execute(action, req, state, files):
    from esql_work import index, row_id
    tables = state["tables"]
    if action == "paste":
        edits = list(rectangle(req, tables[req["table"]])) if "tsv" in req else req["edits"]
    else:
        edits = [req]
    require(isinstance(edits, list) and 0 < len(edits) <= 4096, "Expected 1 to 4096 changes")
    indexes, touched, updates = {}, set(), []
    for edit in edits:
        table, column = edit["table"], edit["column"]
        info = tables[table]
        if table not in indexes:
            indexes[table] = index(info)
        token = row_id([cell(decode(v)) for v in edit["key"]])
        pos = info["columns"].index(column)
        require(token in indexes[table], "Row key no longer exists")
        row = indexes[table][token]
        old = row[pos]
        if "expected_cell" in edit:
            require(old == edit["expected_cell"], "Cell changed. Refresh before editing")
        if action.startswith("json_"):
            require(fields(files, table).get(column, {}).get("type") == "json", "Select a declared JSON column")
            path = edit.get("path", [])
            require(isinstance(path, list) and all(isinstance(s, str) for s in path), "Invalid JSON path")
            if action == "json_tree":
                return tree(decode(old), path, edit.get("offset", 0))
            replacement = patch(decode(old), path, edit)
            if replacement is not None:
                document(replacement)
            value = cell(replacement)
        else:
            value = cell(decode(edit["value"]))
        target = table, token, pos
        require(target not in touched and column not in info["keys"], "Duplicate cell or primary key edit")
        touched.add(target)
        updates.append((row, pos, value))
    for row, pos, value in updates:
        row[pos] = value
    validate(state, files)
