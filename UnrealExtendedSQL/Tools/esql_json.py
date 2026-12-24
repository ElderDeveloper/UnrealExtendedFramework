"""JSON field and rectangular paste operations on a private, typed workbench candidate."""
import csv
import io
import json
import math
import re

from esql_memory import remembered
from esql_source import cell, decode, described, key, require

MAX_BYTES = 1024 * 1024
MAX_DEPTH = 64
PAGE = 48
SAFE = 2**53 - 1
UNSAFE = "Unsafe JSON integer. Use a string for exact identifiers"
LOSSY = "Lossy JSON number. Quote exact decimals"
LARGE = "JSON must be text up to 1 MiB"


def exact(token):
    """Digits and power of ten without zeros at the ends. 1.10 and 11e-1 are both ("11", -1)."""
    body, _, power = token.lstrip("-").lower().partition("e")
    whole, _, part = body.partition(".")
    digits = (whole + part).lstrip("0")
    short = digits.rstrip("0")
    if len(power.lstrip("+-0")) > 9:
        power = power[:1].replace("+", "") + "9" * 9  # Far outside of every range. Longer texts are not worth reading.
    return short, int(power or 0) - len(part) + len(digits) - len(short) if short else 0


def number(token):
    # A tree round trip must agree with a binary64 consumer. Keep the actual
    # source token in storage, even for values that have an equivalent spelling.
    value = float(token)
    if len(token) < 16 and (token.isdigit() or repr(value) == token and abs(value) <= SAFE):
        return value  # Exact already, like almost every number in a game's data.
    digits, power = exact(token)
    if digits and power >= 0:
        require(len(digits) + power <= 16 and int(digits) * 10**power <= SAFE, UNSAFE)
    elif digits:
        require(math.isfinite(value) and exact(repr(value)) == (digits, power), LOSSY)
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
DIGITS = re.compile(r"[0-9]+")
HEX = re.compile(r"[0-9a-fA-F]{4}")


def document(raw):
    require(isinstance(raw, str), LARGE)
    try:
        return decoded(raw)
    except (ValueError, RecursionError):
        read(raw)  # Says what is wrong and where.
        raise


def decoded(raw):
    require(len(raw.encode("utf-8")) <= MAX_BYTES, LARGE)
    root = DECODER.decode(raw)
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


class Node:
    """A value and where its text stands. An entry of an object also knows its key."""

    def __init__(self, kind, start):
        self.kind, self.start, self.end, self.items = kind, start, start, []
        self.key, self.key_start, self.key_end = None, -1, -1


class Reader:
    """The same rules as decoded(), one character at a time. It is slow, but it knows every place in the text.
    ESQLJson.cpp and the HTML editor hold the same reader. Tools/json_cases.json keeps the three alike."""

    def __init__(self, raw):
        self.raw, self.at = raw, 0

    def fail(self, at, why):
        lines = re.split("\r\n|\r|\n", self.raw[:at])
        raise ValueError(f"Line {len(lines)}, column {len(lines[-1]) + 1}: {why}")

    def peek(self):
        return self.raw[self.at:self.at + 1]

    def space(self):
        self.at = SPACE.match(self.raw, self.at).end()

    def document(self):
        require(len(self.raw.encode("utf-8", "surrogatepass")) <= MAX_BYTES, LARGE)
        self.space()
        require(self.peek(), 'Empty text is not JSON. Use "" for an empty JSON string')
        root = self.value(1)
        self.space()
        if self.peek():
            self.fail(self.at, "Unexpected text after the value")
        return root

    def value(self, depth):
        if depth > MAX_DEPTH:
            self.fail(self.at, f"Excessive JSON nesting. The limit is {MAX_DEPTH} levels")
        start, first = self.at, self.peek()
        if first in ("{", "["):
            return self.container(Node("object" if first == "{" else "array", start), depth)
        node = Node("string", start)
        if first == '"':
            self.string()
        elif first in tuple("-0123456789") and not self.raw.startswith("-Infinity", start):
            node.kind = "number"
            self.number()
        else:
            word = next((w for w in ("true", "false", "null", "NaN", "Infinity", "-Infinity") if self.raw.startswith(w, start)), "")
            if word[-1:] in ("N", "y"):
                self.fail(start, f"Invalid JSON constant {word}")
            if not word:
                self.fail(start, "Use double quotes for a text" if first == "'" else "Expected a value")
            node.kind = "null" if word == "null" else "boolean"
            self.at += len(word)
        node.end = self.at
        return node

    def container(self, node, depth):
        close = "}" if node.kind == "object" else "]"
        self.at += 1
        self.space()
        names = set()
        while not (self.peek() == close and not node.items):
            start = key_end = self.at
            name = None
            if close == "}":
                if self.peek() != '"':
                    self.fail(start, "Expected a key in double quotes")
                name = self.string()
                key_end = self.at
                if "\0" in name:
                    self.fail(start, "Embedded zero in a JSON key")
                if name in names:
                    self.fail(start, "Duplicate JSON member")
                names.add(name)
                self.space()
                if self.peek() != ":":
                    self.fail(self.at, "Expected a colon after the key")
                self.at += 1
                self.space()
            child = self.value(depth + 1)
            if name is not None:
                child.key, child.key_start, child.key_end = name, start, key_end
            node.items.append(child)
            self.space()
            if self.peek() == close:
                break
            if self.peek() != ",":
                self.fail(self.at, f"Expected a comma or {close}")
            comma = self.at
            self.at += 1
            self.space()
            if self.peek() == close:
                self.fail(comma, f"Remove the comma before {close}")
        self.at += 1
        node.end = self.at
        return node

    def string(self):
        raw, start = self.raw, self.at
        self.at += 1
        while self.peek() != '"':
            at, sign = self.at, self.peek()
            if not sign:
                self.fail(start, "The closing quote is missing")
            if sign < " ":
                self.fail(at, "Write this character as an escape such as \\n")
            if "\ud800" <= sign <= "\udfff":
                self.fail(at, "Lone surrogate. Write both halves of the character")
            self.at += 1
            if sign != "\\":
                continue
            kind = self.peek()
            self.at += 1
            if kind == "u":
                code = self.hex(at)
                if 0xD800 <= code <= 0xDFFF:
                    if code >= 0xDC00 or raw[self.at:self.at + 2] != "\\u" or not HEX.match(raw, self.at + 2) \
                            or not 0xDC00 <= int(raw[self.at + 2:self.at + 6], 16) <= 0xDFFF:
                        self.fail(at, "Lone surrogate. Write both halves of the character")
                    self.at += 6
            elif not kind:
                self.fail(start, "The closing quote is missing")
            elif kind not in '"\\/bfnrt':
                self.fail(at, "Unknown escape. Write \\\\ for a backslash")
        self.at += 1
        return DECODER.decode(raw[start:self.at])

    def hex(self, start):
        found = HEX.match(self.raw, self.at)
        if not found:
            self.fail(start, "\\u needs four hex digits")
        self.at += 4
        return int(found[0], 16)

    def number(self):
        start = self.at

        def digits(why):
            found = DIGITS.match(self.raw, self.at)
            if not found:
                self.fail(self.at, why)
            self.at = found.end()

        self.at += self.peek() == "-"
        whole = self.at
        digits("Expected a digit after the minus sign")
        if self.raw[whole] == "0" and self.at > whole + 1:
            self.fail(start, "A number cannot start with 0")
        if self.peek() == ".":
            self.at += 1
            digits("Expected a digit after the decimal point")
        if self.peek() in ("e", "E"):
            self.at += 1
            self.at += self.peek() in ("+", "-")
            digits("Expected a digit in the exponent")
        try:
            number(self.raw[start:self.at])
        except ValueError as exc:
            self.fail(start, exc)


def read(raw):
    """The tree with the place of every value, or an error with its place."""
    return Reader(raw).document()


def fields(files, table):
    return described(files, table).get("columns", {})


@remembered(200000, 256 * 1024**2)
def shape_of(raw):
    """The kind of a document. Most of them are checked again and again, because every build looks at all rows."""
    return KINDS[type(document(raw))]


def validate(state, files):
    """Apply the same policy on builds, imports, edits and publication."""
    for table, info in state["tables"].items():
        validate_rows(table, info, info["rows"], files)


def validate_rows(table, info, rows, files):
    for column, meta in fields(files, table).items():
        if meta.get("type") != "json":
            continue
        pos = info["columns"].index(column)
        require(info["types"][pos] == "TEXT", f"{table}.{column} must store JSON as TEXT")
        shape = meta.get("shape")
        require(shape is None or shape in KINDS.values(), f"Invalid JSON shape for {table}.{column}")
        for row in rows:
            raw = decode(row[pos])
            if raw is not None:  # SQL NULL is separate from the JSON literal null.
                try:
                    require(shape_of(raw) == (shape or shape_of(raw)), f"Expected a JSON {shape}")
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
    """The text after one change. Everything the change does not touch keeps its bytes, spaces included."""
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
    require(op in ("add", "copy", "remove", "rename", "up", "down") and (path or op == "add"), "Invalid tree operation")
    document(raw)
    parent = read(raw)
    for part in path if op == "add" else path[:-1]:
        parent = next((item for name, item in named(parent) if name == part), None)
        require(parent is not None, "The selected JSON path no longer exists")
    require(parent.kind in ("object", "array"), "Select an object or array")
    if op == "add":
        return added(raw, parent, req.get("member", ""), req["raw"])
    items = parent.items
    index = next((i for i, (name, _) in enumerate(named(parent)) if name == path[-1]), None)
    require(index is not None, "Missing JSON member")
    item = items[index]
    if op == "copy":
        text = raw[item.start:item.end]
        return added(raw, parent, req["member"], text) if parent.kind == "object" else inserted(raw, parent, index, text)
    if op == "remove":
        if len(items) == 1:
            start, end = parent.start + 1, parent.end - 1
        elif index:
            start, end = items[index - 1].end, item.end
        else:
            start, end = first(item), first(items[1])
        return raw[:start] + raw[end:]
    if op == "rename":
        require(parent.kind == "object", "Only object keys can be renamed")
        return raw[:item.key_start] + quoted(req["member"]) + raw[item.key_end:]
    other = index + (1 if op == "down" else -1)
    require(parent.kind == "array" and 0 <= other < len(items), "Cannot move this array entry")
    left, right = items[min(index, other)], items[max(index, other)]
    return raw[:left.start] + raw[right.start:right.end] + raw[left.end:right.start] + raw[left.start:left.end] + raw[right.end:]


def named(node):
    return [(item.key if node.kind == "object" else str(i), item) for i, item in enumerate(node.items)]


def first(item):
    return item.start if item.key is None else item.key_start


def quoted(name):
    require(isinstance(name, str), "JSON member name must be text")
    return json.dumps(name, ensure_ascii=False)


def added(raw, parent, name, text):
    """A new last entry, spaced like the one before it."""
    if parent.kind == "object":
        last = parent.items[-1] if parent.items else None
        text = quoted(name) + (raw[last.key_end:last.start] if last else ":") + text
    if not parent.items:
        return raw[:parent.start + 1] + text + raw[parent.end - 1:]
    return inserted(raw, parent, len(parent.items) - 1, text)


def inserted(raw, parent, index, text):
    """After the entry with this index."""
    items = parent.items
    start = raw.index(",", items[-2].end) + 1 if len(items) > 1 else parent.start + 1
    end = items[index].end
    return raw[:end] + "," + raw[start:first(items[-1])] + text + raw[end:]


def rectangle(req, info):
    from esql_exchange import parse_csv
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
            try:
                item = parse_csv(text, info["types"][pos])
            except ValueError as exc:
                raise ValueError(f"Enter a valid {info['types'][pos]} for {info['columns'][pos]}.") from exc
            yield dict(table=req["table"], column=info["columns"][pos], key=target["key"],
                       expected_cell=target["cells"][pos], value=item)


def execute(action, s):
    from esql_rows import label_of, place, set_cell, writable
    from esql_schema import managed, typed
    req, state, files = s.req, s.state, s.files
    tables = state["tables"]
    if action == "paste":
        edits = list(rectangle(req, tables[req["table"]])) if "tsv" in req else req["edits"]
    else:
        edits = [req]
    require(isinstance(edits, list) and 0 < len(edits) <= 4096, "Expected 1 to 4096 changes")
    touched, updates, designs = set(), [], {}
    for edit in edits:
        table, column = edit["table"], edit["column"]
        info = tables[table] if action == "json_tree" else writable(s, table)
        at = place(info, [cell(decode(v)) for v in edit["key"]])
        pos = info["columns"].index(column)
        require(at >= 0, "Row key no longer exists")
        old = info["rows"][at][pos]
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
            if table not in designs:
                designs[table] = {f["name"]: f for f in (managed(files, table) or {}).get("columns", [])}
            value, field = cell(decode(edit["value"])), designs[table].get(column)
            if field:  # The same messages as for one row.
                value = typed(value, field)
        target = table, at, pos
        require(target not in touched and column not in info["keys"], "Duplicate cell or primary key edit")
        touched.add(target)
        updates.append((info, at, pos, value))
    changed = [[edit["table"], label_of(info, key(info["rows"][at], info)), info["columns"][pos], info["rows"][at][pos], value]
               for edit, (info, at, pos, value) in zip(edits, updates) if info["rows"][at][pos] != value]
    for update in updates:
        set_cell(*update)
    for table in dict.fromkeys(edit["table"] for edit in edits):
        info = tables[table]
        validate_rows(table, info, [info["rows"][at] for at in dict.fromkeys(at for changed, at, *_ in updates if changed is info)], files)
    return changed


def do_json_tree(s):
    return dict(execute("json_tree", s), revision=s.revision)


def do_json_edit(s):
    execute("json_edit", s)


def do_paste(s):
    """The reply lists the first changed cells as [table, row, column, before, after]."""
    changed = execute("paste", s)
    return dict(cells=changed[:200], changed=len(changed))
