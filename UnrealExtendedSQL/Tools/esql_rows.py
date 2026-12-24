"""Rows of a state: lookup, three-way merge, pages and edits. A state shares its rows, so a changed row is a new list."""
from bisect import bisect_left, bisect_right
from functools import lru_cache
from itertools import chain
import re

from esql_memory import Pieces, Same, remembered
from esql_relationships import validate as validate_relationships
from esql_schema import default, managed, typed
from esql_source import RANKS, cell, decode, digest, encoded, fork, inserts, key, key_order, literal, parse, quote, require, rows_path


def row_id(values):
    """Keep the type and the exact text of each key component."""
    return tuple([(v["type"], v["value"]) for v in values])


def key_cells(token):
    return [dict(type=kind, value=value) for kind, value in token]


def in_order(tokens):
    """The order of the rows themselves, so that 2 comes before 10."""
    return sorted(tokens, key=lambda token: key_order(key_cells(token)))


def index(table):
    rows = {row_id(key(row, table)): row for row in table["rows"]}
    require(table["keys"] and len(rows) == len(table["rows"]), "A unique, non-null BINARY primary key is required")
    return rows


def place(table, values):
    """Where the row with this key is, or -1. States keep their rows in key order."""
    require(table["keys"], "A unique, non-null BINARY primary key is required")
    rows = table["rows"]
    at = bisect_left(rows, key_order(values), key=lambda row: key_order(key(row, table)))
    return at if at < len(rows) and key(rows[at], table) == values else -1


def split(before, after):
    """Count the equal rows at both ends and return what lies between. An edit then costs its own size, not its table's."""
    old, new = before["rows"], after["rows"]
    start, end, shorter = 0, 0, min(len(old), len(new))
    if old is new:
        start = shorter
    while start + 1024 <= shorter and old[start:start + 1024] == new[start:start + 1024]:
        start += 1024
    while start < shorter and old[start] == new[start]:
        start += 1
    while end + 1024 <= shorter - start and old[len(old) - end - 1024:len(old) - end] == new[len(new) - end - 1024:len(new) - end]:
        end += 1024
    while end < shorter - start and old[-1 - end] == new[-1 - end]:
        end += 1
    return [start, end], dict(before, rows=old[start:len(old) - end]), dict(after, rows=new[start:len(new) - end])


def sorted_rows(rows, table):
    return sorted(rows.values(), key=lambda row: key_order(key(row, table)))


def row_text(row):
    return "(" + ", ".join(map(literal, row)) + ")" if row else "(absent)"


def shape_of(info):
    return {k: v for k, v in info.items() if k not in ("rows", "seeded")}


def shape(state, table):
    """Everything about a table except its rows. A view or an index of the project has a shape as well."""
    info = state["tables"].get(table)
    return info and shape_of(info), [r for r in state["schema"] if r[2] == table]


def merge(base, local, source, choices, conflicts, stage, twice=None):
    """Keep type and component boundaries for both keys and values. Never infer a rename.
    twice(table) hears of a possible rename on both sides. Without it such a table is refused."""
    require(base["schema"] == local["schema"], "Incompatible schema. Supply a migration before merging")
    merged = fork(source)
    for table, left in local["tables"].items():
        info, right = base["tables"].get(table), source["tables"].get(table)
        if left["rows"] is (info or {}).get("rows") or left == info:
            continue
        require(shape(base, table) == shape(source, table),
                f"Incompatible schema. The source files changed {table}, which has edited rows. Supply a migration before merging")
        require(left["keys"], "A unique, non-null BINARY primary key is required")
        if right == info:  # Nothing came in from the source, so there is nothing to compare.
            merged["tables"][table] = dict(right, rows=left["rows"])
            continue
        ours, old, theirs = index(left), index(info), index(right)
        shared_deletes = old.keys() - ours.keys() - theirs.keys()
        additions = ours.keys() - old.keys()
        incoming = theirs.keys() - old.keys()
        if shared_deletes and additions and incoming and additions != incoming:
            require(twice, f"Ambiguous rename in {table}. Supply a migration before merging")
            twice(table)
        # A row this side left alone follows the source. Only its own changes need a decision.
        rows = dict(theirs)
        for token in in_order(t for t in old.keys() | ours.keys() if old.get(t) != ours.get(t)):
            before, a, b = old.get(token), ours.get(token), theirs.get(token)

            def resolve(x, y, z, column=""):
                if x == y:
                    return z
                if x == z or y == z:
                    return y
                conflict_id = digest(encoded([stage, table, encoded(key_cells(token)).hex(), column, x, y, z]))
                chosen = choices.get(conflict_id)
                if chosen in ("local", "source"):
                    return y if chosen == "local" else z
                display = literal if column else row_text
                conflicts.append(dict(id=conflict_id, table=table, key=key_cells(token), column=column or "(row)",
                                      base=display(x), local=display(y), source=display(z), values=[x, y, z], stage=stage))
                return y

            if before and a and b:
                row = [resolve(x, y, z, col) for x, y, z, col in zip(before, a, b, info["columns"])]
            else:
                row = resolve(before, a, b)
            if row is not None:
                rows[token] = row
            else:
                rows.pop(token, None)
        merged["tables"][table]["rows"] = sorted_rows(rows, info)
    return merged


def row_sql(table, source, target):
    """The statements that turn one set of rows into the other."""
    sql = []
    left, right = map(index, split(source, target)[1:])
    for k in in_order(k for k in left.keys() | right.keys() if left.get(k) != right.get(k)):
        old, row = left.get(k), right.get(k)
        where = " AND ".join(f"{quote(c)}={literal(v)}" for c, v in zip(target["keys"], key_cells(k)))
        if row is None:
            sql.append(f"DELETE FROM {quote(table)} WHERE {where};")
        elif old is None:
            sql.append(inserts(table, dict(target, rows=[row])).rstrip())
        else:
            sets = [f"{quote(c)}={literal(b)}" for c, a, b in zip(target["columns"], old, row) if a != b]
            sql.append(f"UPDATE {quote(table)} SET {', '.join(sets)} WHERE {where};")
    return sql


def insert(info, row):
    """Keep the rows in key order."""
    info["rows"].insert(bisect_left(info["rows"], key_order(key(row, info)), key=lambda r: key_order(key(r, info))), row)


def drop_negative_zero(info, first=0, last=None):
    """SQLite cannot store the sign of zero in a column with REAL affinity. Unreal's floats often carry one."""
    info["rows"] = list(info["rows"])
    for position, kind in enumerate(info["types"]):
        if re.search("REAL|FLOA|DOUB", kind.upper()) and not re.search("INT|CHAR|CLOB|TEXT|BLOB", kind.upper()):
            for at, row in enumerate(info["rows"][first:last], first):
                if row[position] == {"type": "real", "value": "-0.0"}:
                    info["rows"][at] = [*row[:position], cell(0.0), *row[position + 1:]]


def label_of(info, values):
    return " / ".join(v["value"] for v in values) if values else "(no key)"


# Pages


# One lower-case text for each row. BLOBs are not text.
SEARCHABLE = Pieces(lambda rows: ["\0".join([v["value"] for v in row if v["type"] != "blob"]).lower() for row in rows], 64 * 1024**2)


def ordered(rows, at, descending):
    """SQLite's order of one column, first by type and then by value. Equal rows keep their order in both directions."""
    groups = [], [], [], []
    for row in rows:
        groups[RANKS[row[at]["type"]]].append(row)
    keys = (None, lambda row: int(row[at]["value"]) if row[at]["type"] == "integer" else float(row[at]["value"]),
            lambda row: row[at]["value"], lambda row: bytes.fromhex(row[at]["value"]))
    parts = [sorted(group, key=key, reverse=descending) if key else group for group, key in zip(groups, keys)]
    return [row for part in (reversed(parts) if descending else parts) for row in part]


def number(value):
    try:
        return float(value)
    except ValueError:
        return None


def test(op, wanted):
    """A filter compares a number with a number and any other value by its text, without regard to case."""
    require(op in ("contains", "equals", "greater", "less", "null"), f"Unknown filter {op}")
    text, amount = str(wanted or "").lower(), number(wanted) if wanted not in (None, "") else None

    def check(item):
        if op == "null" or item["type"] == "null":
            return op == "null" and item["type"] == "null"
        if op == "contains":
            return item["type"] != "blob" and text in item["value"].lower()
        if item["type"] in ("integer", "real"):
            if amount is None:
                return False
            value = decode(item)
            return value == amount if op == "equals" else value > amount if op == "greater" else value < amount
        value = item["value"].lower()
        return value == text if op == "equals" else value > text if op == "greater" else value < text
    return check


@lru_cache(maxsize=32)
def names(same, key_at, label_at):
    """The label of every row by the text of its key."""
    return {row[key_at]["value"]: row[label_at]["value"] for row in same.value if row[label_at]["type"] != "null"}


def labels(s, table):
    """What the editors show in a column with the display "image": the label of the row it refers to, by the stored key."""
    def meta(name):
        return parse(s.files.get(f"columns/{name}.json", "{}"))
    shown = [column for column, facts in meta(table).get("columns", {}).items() if facts.get("display", {}).get("as") == "image"]
    result = {}
    for link in s.links() if shown else ():
        parent, label = s.state["tables"][link["table"]], meta(link["table"]).get("label")
        if link["child"] == table and len(link["columns"]) == 1 and link["columns"][0] in shown and label in parent["columns"]:
            result[link["columns"][0]] = names(Same(parent["rows"]), parent["columns"].index(link["target"][0]), parent["columns"].index(label))
    return result


def marked(s, table, shown):
    """The places of the shown rows that differ from the published ones."""
    from esql_review import Review
    info, review = s.state["tables"][table], Review(s)
    if not info["keys"]:
        return []
    if review.redesigned(table):
        published = {token: row for token, (row, _) in review.mapped(table)[0].items()}
        return [i for i, row in enumerate(shown) if published.get(row_id(key(row, info))) != row]
    before = review.base["tables"].get(table)
    places = [place(before, key(row, info)) if before else -1 for row in shown]
    return [i for i, (at, row) in enumerate(zip(places, shown)) if at < 0 or before["rows"][at] != row]


def select(info, req, shown=None):
    """The rows that a search and the filters leave, in the order the caller asked for. A search also finds the shown labels."""
    wanted = {k: req[k] for k in ("search", "filter", "sort") if req.get(k)}
    if "search" in wanted:
        text = wanted["search"].lower()
        wanted["also"] = {column: sorted(value for value, label in known.items() if text in label.lower()) for column, known in (shown or {}).items()}
    return arranged(Same(info["rows"]), tuple(info["columns"]), encoded(wanted)) if wanted else info["rows"]


@lru_cache(maxsize=32)
def arranged(same, columns, wanted):
    """Scrolling asks for one page after the other. Only the first one searches and sorts."""
    rows, wanted = same.value, parse(wanted)

    def position(column):
        require(column in columns, f"Unknown column {column}")
        return columns.index(column)

    if "search" in wanted:
        text = wanted["search"].lower()
        also = [(position(column), set(values)) for column, values in wanted["also"].items() if values]
        rows = [row for row, own in zip(rows, chain.from_iterable(SEARCHABLE(rows))) if text in own or any(row[at]["value"] in values for at, values in also)]
    filters = wanted.get("filter", [])
    for item in [filters] if isinstance(filters, dict) else filters:
        check = test(item["op"], item.get("value"))
        if item.get("column"):
            at = position(item["column"])
            rows = [row for row in rows if check(row[at])]
        else:  # Any column.
            rows = [row for row in rows if any(map(check, row))]
    if "sort" in wanted:
        at = position(wanted["sort"]["column"])
        rows = ordered(rows, at, bool(wanted["sort"].get("descending")))
    return rows


def page(req, state, sql, draft, view=None, shown=None):
    tables = sorted(state["tables"])
    table = req.get("table") or tables[0]
    if view:
        info = view
    else:
        require(table in state["tables"], f"Unknown table {table}")
        info = state["tables"][table]
    limit = req.get("limit", 100)
    require(type(limit) is int and 1 <= limit <= 1000, "Page limit must be 1 to 1000")
    offset = req.get("offset", 0)
    require(type(offset) is int and offset >= 0, "A page starts at 0 or later")
    matched = rows = select(info, req, shown)
    if req.get("after"):
        cursor = req["after"]
        require(info["keys"] and len(cursor) == len(info["keys"]), "Invalid key cursor")
        require(rows is info["rows"], "Use offset with a search, a filter or an order")
        offset = bisect_right(rows, key_order(cursor), key=lambda r: key_order(key(r, info)))
    extra = {}
    if "find" in req:
        wanted = cells(req["find"] or [])
        extra["found"] = -1
        if wanted and info["keys"]:
            extra["found"] = place(info, wanted) if matched is info["rows"] else next(
                (i for i, row in enumerate(matched) if key(row, info) == wanted), -1)
        if extra["found"] >= 0 and "offset" not in req:
            offset = extra["found"] // limit * limit
    items = rows[offset:offset + limit]
    if shown:
        extra["labels"] = {column: [[v, known[v]] for v in dict.fromkeys(row[info["columns"].index(column)]["value"] for row in items) if v in known]
                           for column, known in shown.items()}
    editable = [c for c in info["columns"] if info["keys"] and c not in info["keys"]]
    return dict(info, table=table, tables=tables, editable=editable, rows=items, more=len(rows) > offset + limit,
                next=key(items[-1], info) if items else [], sql=sql, draft=draft, storage=info.get("storage", "catalog"),
                total=len(info["rows"]), matched=len(matched), offset=offset, **extra)


def narrow(page, only):
    """Leave out the cells that the caller does not show. A picker of rows needs no documents of 1 MiB."""
    require(isinstance(only, list) and set(only) <= set(page["columns"]), "Unknown column in only")
    at = [page["columns"].index(c) for c in only]
    return dict(page, columns=only, types=[page["types"][i] for i in at], rows=[[row[i] for i in at] for row in page["rows"]])


# Edits


def writable(s, table):
    """Say why the generator cannot own the rows of a table."""
    info = s.state["tables"].get(table)
    require(info is not None, f"Unknown table {table}")
    reason = locked(s, table)
    require(not reason, f"{table} cannot be edited. {reason}")
    if table not in s.owned:
        s.owned.add(table)
        info["rows"] = list(info["rows"])
    return info


def locked(s, table):
    """An empty text, or the reason why rows of this table are read-only."""
    info = s.state["tables"][table]
    if info.get("seeded"):
        return "Created by seeds/world.sql"
    if table in s.profile["databases"]["catalog"].get("manual_tables", []):
        return "Listed under manual_tables in profile.json"
    if not info["keys"]:
        return "It has no primary key that is unique, not null and compared as binary"
    path = rows_path(table, info)
    return "" if generated_rows(s.files.get(path, "")) else f"{path} is written by hand. Move its SQL to a script first"


# What the generator writes and plain handwritten rows share. Quoted text is reduced to '' and quoted names to "" first.
_PLAIN = re.compile(r"""INSERT INTO (?:""|\w+) ?(?:\((?:""|\w+)(?:,(?:""|\w+))*\) ?)?VALUES ?|\bchar\([0-9]+\)|\bNULL\b|\bX''|''|
(?<=[(,])-?[0-9]+(?:\.[0-9]*)?(?:E[+-]?[0-9]+)?|\|\||[(),;]""".replace("\n", ""), re.I)


# The usual lines of the generator, checked without a call for each value. Anything else takes the slower way above.
_TEXT, _NAME = r"'[^'\n]*+(?:''[^'\n]*+)*+'", r'"[^"]*+(?:""[^"]*+)*+"'
_CELL = rf"(?:{_TEXT}(?:\|\|char\(1[03]\)\|\|{_TEXT})*+|-?[0-9]++(?:\.[0-9]++)?+(?:e[+-][0-9]++)?+|NULL|X'[0-9A-F]*+')"
_GENERATED = re.compile(rf"(?:INSERT INTO {_NAME} \({_NAME}(?:,{_NAME})*+\) VALUES \({_CELL}(?:,{_CELL})*+\);\n)*+")


_HEADER = re.compile(r"(?:[^\S\n]*(?:--[^\n]*)?(?:\n|\Z))*")


def header(text):
    """The comment lines at the top of a file belong to the author."""
    return _HEADER.match(text)[0]


@remembered(4096)
def generated_rows(text):
    """Only plain values. An expression, a comment or a condition below the header would be lost in a generated file."""
    if _GENERATED.fullmatch(text, len(header(text))):
        return True
    # Text and names in one pass, because each may hold the quotes of the other.
    body = re.sub(r"""'[^']*(?:''[^']*)*'|"[^"]*(?:""[^"]*)*\"""", lambda m: m[0][0] * 2, text[len(header(text)):])
    if "--" in body or "/*" in body:
        return False
    body = re.sub(r"\s*([(),;|])\s*", r"\1", re.sub(r"\s+", " ", body))
    return not _PLAIN.sub("", body).strip()


def set_cell(info, at, position, value):
    row = list(info["rows"][at])
    row[position] = value
    info["rows"][at] = row


def cells(values):
    return [cell(decode(v)) for v in values]


def do_edit(s):
    info = writable(s, s.req["table"])
    column = s.req["column"]
    require(column in info["columns"], f"Unknown column {column}")
    require(column not in info["keys"], "A key edit requires explicit identity migration")
    at = place(info, cells(s.req["key"]))
    require(at >= 0, "Unknown row key")
    position = info["columns"].index(column)
    if "expected_cell" in s.req:
        require(info["rows"][at][position] == cell(decode(s.req["expected_cell"])),
                "The selected cell changed since the page was loaded. Refresh before editing")
    set_cell(info, at, position, cell(decode(s.req["value"])))


def users(s, table, row):
    """The rows that name this row, each with the table, the column and its own key."""
    info, result = s.state["tables"][table], []
    for link in s.links():
        if link["table"] != table:
            continue
        wanted = [row[info["columns"].index(c)] for c in link["target"]]
        if any(v["type"] == "null" for v in wanted):
            continue
        child = s.state["tables"][link["child"]]
        places = [child["columns"].index(c) for c in link["columns"]]
        for at, other in enumerate(child["rows"]):
            if [other[p] for p in places] == wanted:
                result.append((link, at, other))
    return result


def follow(s, table, before, after):
    """Give every row that names a changed row its new values, level by level, also across both databases."""
    pending, moved = [(table, before, after)], set()
    while pending:
        table, old, new = pending.pop()
        info = s.state["tables"][table]
        for link, at, other in users(s, table, old):
            values = [new[info["columns"].index(c)] for c in link["target"]]
            child = s.state["tables"][link["child"]]
            row = list(child["rows"][at])
            if values == [row[child["columns"].index(c)] for c in link["columns"]]:
                continue
            writable(s, link["child"])  # This gives the table a list of its own.
            for column, value in zip(link["columns"], values):
                row[child["columns"].index(column)] = value
            previous, child["rows"][at] = child["rows"][at], row
            pending.append((link["child"], previous, row))
            if set(link["columns"]) & set(child["keys"]):
                moved.add(link["child"])
    for table in moved:
        info = s.state["tables"][table]
        info["rows"].sort(key=lambda row: key_order(key(row, info)))


def described(s, uses):
    names = [f"{link['child']} {label_of(s.state['tables'][link['child']], key(row, s.state['tables'][link['child']]))}"
             f" ({', '.join(link['columns'])})" for link, _, row in uses]
    return ", ".join(names[:5]) + (f" and {len(names) - 5} more" if len(names) > 5 else "")


def do_row_apply(s):
    """Insert, update or delete one row as one undo step. A request with "find" gets the page around the written row."""
    result = apply_row(s)
    if "find" in s.req:
        s.req = dict(s.req, find=result["key"])
    return result


def apply_row(s):
    table, op = s.req["table"], s.req["op"]
    info = writable(s, table)
    require(op in ("insert", "update", "delete"), f"Unknown row operation {op}")
    columns, values = info["columns"], s.req.get("values", {})
    require(set(values) <= set(columns), "Unknown column " + ", ".join(sorted(set(values) - set(columns))))
    fields = {f["name"]: f for f in (managed(s.files, table) or {}).get("columns", [])}
    at = -1
    if op != "insert":
        identity = cells(s.req["key"])
        at = place(info, identity)
        require(at >= 0, f"{table} no longer has the row {label_of(info, identity)}. Refresh before editing")
        for column, expected in s.req.get("expected", {}).items():
            require(column in columns and info["rows"][at][columns.index(column)] == cell(decode(expected)),
                    f"{table}.{column} changed since the row was loaded. Refresh before editing")
    if op == "delete":
        row = info["rows"].pop(at)
        uses = users(s, table, row)
        require(not uses, f"{table} {label_of(info, key(row, info))} is still used by {described(s, uses)}")
        near = min(at, len(info["rows"]) - 1)
        return dict(key=key(info["rows"][near], info) if near >= 0 else [])
    row = []
    for position, column in enumerate(columns):
        field = fields.get(column, {})
        if column in values:
            value = cell(decode(values[column]))
        elif op == "update":
            value = info["rows"][at][position]
        else:
            value = field.get("default") or default(s.state, table, column)
            if value["type"] == "null" and info["keys"] == [column] and info["types"][position] == "INTEGER":
                value = cell(max([decode(r[position]) for r in info["rows"][-1:]], default=0) + 1)
        row.append(typed(value, dict(field, not_null=field.get("not_null") or column in info["keys"])) if field else value)
    for column, value in zip(info["keys"], key(row, info)):
        require(value["type"] != "null", f"{table}.{column} is part of the key and needs a value")
    before = info["rows"].pop(at) if op == "update" else None
    require(place(info, key(row, info)) < 0, f"{table} already has a row {label_of(info, key(row, info))}")
    insert(info, row)
    if before is not None and s.req.get("cascade", True):
        follow(s, table, before, row)
    elif before is not None:
        gone = [use for use in users(s, table, before) if [row[columns.index(c)] for c in use[0]["target"]]
                != [before[columns.index(c)] for c in use[0]["target"]]]
        require(not gone, f"{table} {label_of(info, key(before, info))} is still used by {described(s, gone)}")
    return dict(key=key(row, info))


def do_row_references(s):
    table = s.req["table"]
    require(table in s.state["tables"], f"Unknown table {table}")
    info = s.state["tables"][table]
    at = place(info, cells(s.req["key"]))
    require(at >= 0, "Unknown row key")
    found = []
    for link, place_of, row in users(s, table, info["rows"][at]):
        child = s.state["tables"][link["child"]]
        found.append(dict(table=link["child"], column=", ".join(link["columns"]), key=key(row, child), label=label_of(child, key(row, child)), index=place_of))
    values, own = [], info["rows"][at][info["columns"].index(info["keys"][0])] if len(info["keys"]) == 1 else None
    validate_relationships(s.state, s.files, visitor=lambda target, value, where, inside:
                           inside and target == table and cell(value) == own and values.append(where))
    limit = s.req.get("limit", 1000)
    return dict(references=found[:limit], total=len(found), values=values[:limit], total_values=len(values))
