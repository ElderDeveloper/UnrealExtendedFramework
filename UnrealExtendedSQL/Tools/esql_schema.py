"""Managed DDL of both databases. A design is editable only while its entire generated file round-trips."""
from contextlib import closing
from copy import deepcopy
from functools import lru_cache
import re
import sqlite3

from esql_source import apply_script, cell, decode, described, encoded, file_id, guard, literal, name, parse, quote, require

MARKER = "-- esql-design: "
STORED = {"BOOLEAN": "INTEGER", "JSON": "TEXT", "INT": "INTEGER"}  # What SQLite keeps for a managed type.
TYPES = ("INT", "INTEGER", "REAL", "TEXT", "BLOB", "ANY", "BOOLEAN", "JSON")
COUNTED = ("INT", "INTEGER", "REAL")


def is_json(field):
    """Files from before the JSON type say TEXT with a flag, and have no check in their SQL."""
    return field["type"] == "JSON" or bool(field.get("json"))


@lru_cache(maxsize=64)
def _owners(profile):
    databases = parse(profile)["databases"]
    return {table: kind for kind in ("catalog", "world") for table in databases.get(kind, {}).get("tables", [])}


def owners(files):
    """The database of every table. The result is shared, so callers only read it."""
    return _owners(files["profile.json"])


def fact(field, text):
    """A bound or a choice carries its exact text. The column's type says how to read it."""
    return positive_zero(cell(decode(dict(type=STORED.get(field["type"], field["type"]).lower(), value=text))))


def positive_zero(value):
    """SQLite cannot store the sign of zero in a REAL column."""
    return cell(0.0) if value == {"type": "real", "value": "-0.0"} else value


def allowed(native, field):
    """The same rules as the CHECK clauses, with a message a designer can act on."""
    column = field["name"]
    if field["type"] == "BOOLEAN":
        require(native in (0, 1), f"{column} takes 0 or 1")
    if "choices" in field:
        require(any(native == decode(fact(field, c)) for c in field["choices"]),
                f"{column} takes one of " + ", ".join(c or '""' for c in field["choices"]))
    if "min" in field:
        require(native >= decode(fact(field, field["min"])), f"{column} must be at least {field['min']}")
    if "max" in field:
        require(native <= decode(fact(field, field["max"])), f"{column} must be at most {field['max']}")


def typed(value, field):
    """Permit a type migration only when the existing value remains exact."""
    native = decode(value)
    kind = STORED.get(field["type"], field["type"])
    if native is None:
        require(not field.get("not_null"), f"{field['name']} requires a value or a default")
    elif kind == "REAL" and type(native) is int and native == float(native):
        native = float(native)
    elif kind == "INTEGER" and type(native) is float and native.is_integer() and -(2**63) <= native < 2**63:
        native = int(native)
    elif kind != "ANY":
        require(value["type"].upper() == kind, f"Incompatible {value['type']} value for {field['name']} ({field['type']})")
    if native is not None:
        if is_json(field):
            from esql_json import document
            document(native)
        allowed(native, field)
    return cell(native)


def names(values):
    require(isinstance(values, list) and values and len({name(v) for v in values}) == len(values),
            "Expected distinct, ordered column names")
    return ", ".join(map(quote, values))


def clause(f, key):
    """One column. Every fact beyond the first format adds text only where it is used."""
    column, kind = quote(f["name"]), f["type"]
    require(set(f) <= {"name", "type", "not_null", "default", "json", "unique", "indexed", "min", "max", "choices"},
            "Unknown column property")
    require(all(type(f.get(flag, False)) is bool for flag in ("not_null", "json", "unique", "indexed")), "Expected boolean flags")
    require(kind in TYPES, "Expected a STRICT SQL storage type, BOOLEAN or JSON")
    require(not f.get("json") or kind == "TEXT", "JSON requires TEXT storage")
    require(not key or kind not in ("BOOLEAN", "JSON"), "Use TEXT or INTEGER for the primary key")
    require(kind in COUNTED or not {"min", "max"} & set(f), f"{f['name']} needs a number type for a minimum or maximum")
    require("choices" not in f or kind in (*COUNTED, "TEXT") and not f.get("json") and type(f["choices"]) is list and f["choices"]
            and len(set(f["choices"])) == len(f["choices"]), f"{f['name']} needs distinct choices for text or numbers")
    sql = column + " " + (STORED[kind] if kind in ("BOOLEAN", "JSON") else kind)
    required = f.get("not_null") or key
    if required:
        sql += " NOT NULL"
    if f.get("unique"):
        sql += " UNIQUE"
    if "default" in f:
        sql += " DEFAULT (" + literal(typed(f["default"], dict(f, not_null=bool(required)))) + ")"
    if kind == "JSON":
        sql += f" CHECK (json_valid({column}))"
    if kind == "BOOLEAN":
        sql += f" CHECK ({column} IN (0, 1))"
    if "choices" in f:
        sql += f" CHECK ({column} IN (" + ", ".join(literal(fact(f, c)) for c in f["choices"]) + "))"
    for bound, sign in (("min", ">="), ("max", "<=")):
        if bound in f:
            sql += f" CHECK ({column} {sign} {literal(fact(f, f[bound]))})"
    return sql


def expression(text):
    """One complete condition. It is written into the table as it is, so it must not be able to end its clause."""
    require(isinstance(text, str) and text.strip() == text and text, "A check needs an SQL condition")
    depth = 0
    for token in re.findall(r"""'(?:[^']|'')*'|"(?:[^"]|"")*"|--|/\*|[();'"\0]|[^();'"\0/-]+|.""", text, re.S):
        require(token not in ("--", "/*", ";", "'", '"', "\0"), f"Write the check without comments and semicolons: {text}")
        depth += (token == "(") - (token == ")")
        require(depth >= 0, f"Unbalanced brackets in the check {text}")
    require(depth == 0, f"Unbalanced brackets in the check {text}")
    return text


def ddl(design, storage=None):
    """storage names the database of every table. A reference into the other one is checked by the tools instead."""
    require(set(design) <= {"table", "columns", "keys", "references", "checks"}, "Unknown design property")
    table = name(design["table"])
    fields, keys = design["columns"], design["keys"]
    columns = [f["name"] for f in fields]
    names(columns)
    primary = names(keys)
    require(set(keys) <= set(columns), "Unknown primary key column")
    clauses = [clause(f, f["name"] in keys) for f in fields]
    clauses.append("PRIMARY KEY (" + primary + ")")
    storage = storage or {}
    for ref in design.get("references", []):
        require(set(ref) == {"columns", "table", "target"}, "Unknown reference property")
        left, right = names(ref["columns"]), names(ref["target"])
        require(set(ref["columns"]) <= set(columns) and len(ref["columns"]) == len(ref["target"]),
                "Unknown or mismatched foreign key columns")
        parent = name(ref["table"])
        if storage.get(parent, storage.get(table)) == storage.get(table):
            clauses.append(f"FOREIGN KEY ({left}) REFERENCES {quote(parent)} ({right})")
    clauses += [f"CHECK ({expression(text)})" for text in design.get("checks", [])]
    sql = f"CREATE TABLE {quote(table)} (\n    " + ",\n    ".join(clauses) + "\n) STRICT;\n"
    for f in fields:
        if f.get("indexed") and not f.get("unique"):
            sql += f"CREATE INDEX {quote('ix_' + table + '__' + f['name'])} ON {quote(table)} ({quote(f['name'])});\n"
    return sql


def generated(design, storage=None):
    return MARKER + encoded(design).decode() + ddl(design, storage)


def normal(design, meta=None):
    """The one spelling of a new design. Flags that say nothing go, and numbers get their exact text."""
    result = dict(design, columns=[], references=design.get("references", []))
    for field in design["columns"]:
        f = {k: v for k, v in field.items() if v is not False and v is not None and v != []}
        if field.get("json") is False and (meta or {}).get(f.get("name"), {}).get("type") == "json":
            f["json"] = False  # This drops a JSON declaration that only the column's metadata makes.
        for bound in ("min", "max"):
            if bound in f:
                f[bound] = fact(f, f[bound])["value"]
        if "choices" in f:
            f["choices"] = [fact(f, c)["value"] for c in f["choices"]]
        if "default" in f and f.get("type") in TYPES:
            f["default"] = positive_zero(typed(f["default"], f))
        result["columns"].append(f)
    if not result.get("checks"):
        result.pop("checks", None)
    return result


def managed(files, table):
    """The design in the header of a generated file. It is shared, so callers copy it before they change it."""
    sql = files.get(f"schema/{table}.generated.sql", "")
    return _managed(table, sql, files["profile.json"]) if sql.startswith(MARKER) else None


@lru_cache(maxsize=4096)
def _managed(table, sql, profile):
    try:
        design = parse(sql[len(MARKER):].partition("\n")[0])
        if design["table"] == table and generated(design, _owners(profile)) == sql:
            return design
    except (ValueError, TypeError, KeyError, AttributeError):
        pass  # An edited header confers no ownership over valid manual SQL.
    return None


@lru_cache(maxsize=8)
def structure(schema):
    """The columns, foreign keys and indexes of every table, as SQLite reads them from the schema of one database."""
    result = {}
    with closing(sqlite3.connect(":memory:")) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        for item in ("table", "index"):
            for kind, _, _, sql in schema:
                if kind == item:
                    apply_script(db, sql, "schema")
        for kind, table, _, sql in schema:
            if kind != "table":
                continue
            refs = {}
            for i, seq, parent, source, target, *_ in db.execute("SELECT * FROM pragma_foreign_key_list(?)", (table,)):
                ref = refs.setdefault(i, dict(columns=[], table=parent, target=[]))
                ref["columns"].append(source)
                ref["target"].append(target)
            indexes = []
            for _, idx, unique, origin, partial in db.execute("SELECT * FROM pragma_index_list(?)", (table,)).fetchall():
                parts = db.execute('SELECT name,coll FROM pragma_index_xinfo(?) WHERE "key" ORDER BY seqno', (idx,)).fetchall()
                indexes.append(dict(name=idx, unique=bool(unique), origin=origin, partial=bool(partial), parts=parts))
            fields = [dict(name=f[1], type=f[2], not_null=bool(f[3]), default=f[4], key=f[5], hidden=f[6])
                      for f in db.execute("SELECT * FROM pragma_table_xinfo(?)", (table,))]
            result[table] = dict(sql=sql, fields=fields, references=list(reversed(refs.values())), indexes=indexes)
    return result


def structures(state):
    """Both databases. The same index name can exist in each of them."""
    world = {table for table, info in state["tables"].items() if info.get("storage") == "world"}
    split = [], []
    for row in state["schema"]:
        if row[0] in ("table", "index") and row[2] in state["tables"]:
            split[row[2] in world].append(tuple(row))
    return {**structure(tuple(split[0])), **structure(tuple(split[1]))}


def metadata(files, state):
    """Expose real SQLite relationships, including those in hand-written tables."""
    result = {}
    for table, item in structures(state).items():
        meta = described(files, table)
        refs = []
        for ref in item["references"]:
            keys = state["tables"].get(ref["table"], {}).get("keys", [])
            refs.append(dict(ref, target=[(keys[i] if i < len(keys) else "") if t is None else t
                                          for i, t in enumerate(ref["target"])]))
        for ref in (managed(files, table) or {}).get("references", []):
            if state["tables"].get(ref["table"], {}).get("storage") != state["tables"][table].get("storage"):
                refs.append(ref)  # It leads into the other database, so SQLite does not know it.
        # SQLite can store NULL in an ordinary rowid table's composite primary key.
        # snapshot already excludes such keys and recognizes the INTEGER rowid alias.
        optional = [f["name"] for f in item["fields"] if f["hidden"] == 0 and not f["not_null"]
                    and f["name"] not in state["tables"][table]["keys"]]
        result[table] = {"columns": {}, **meta, "table": table, "foreign_keys": refs, "optional": optional}
    return result


def parents(state):
    targets = []
    for table, item in sorted(structures(state).items()):
        info = state["tables"][table]
        keys = [info["keys"]] if info["keys"] else []
        for index in item["indexes"]:
            if not index["unique"] or index["partial"]:
                continue
            fields = [n for n, collation in index["parts"] if n in info["columns"] and collation == "BINARY"]
            if fields and len(fields) == len(index["parts"]) and fields not in keys:
                keys.append(fields)
        targets.extend(dict(table=table, target=fields) for fields in keys)
    return targets


@lru_cache(maxsize=1024)
def default_value(kind, sql, is_strict):
    with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
        db.execute(f"CREATE TABLE d(k INTEGER PRIMARY KEY, c {kind} DEFAULT ({sql}))" + " STRICT" * is_strict)
        guard(db, "rows", "d")
        db.execute("INSERT INTO d(k) VALUES(1)")
        return cell(db.execute("SELECT c FROM d").fetchone()[0])


def strict(sql):
    return bool(re.search(r"\bSTRICT\b[^()]*$", sql, re.I))


def default(state, table, column):
    """What SQLite would store for a column that an insert leaves out."""
    item = structures(state)[table]
    field = next(f for f in item["fields"] if f["name"] == column)
    return cell(None) if field["default"] is None else default_value(field["type"], field["default"], strict(item["sql"]))


def default_cell(kind, sql, table_sql):
    """The value of a default for display, and its text if it is an expression with a new value each time."""
    if sql is None:
        return None, ""
    if re.search(r"(?i)\b(random|current_|date|time|now)", re.sub(r"'(?:[^']|'')*'", "", sql)):
        return None, sql
    try:
        return default_value(kind, sql, strict(table_sql)), ""
    except (ValueError, sqlite3.Error):
        return None, sql


def describe(files, state, table):
    """The design of a managed table, or what can be read from a handwritten one."""
    if table:
        name(table)
    manual = parse(files["profile.json"])["databases"]["catalog"].get("manual_tables", [])
    info = state["tables"].get(table)
    design = managed(files, table) if info and table not in manual else None
    if not info:
        if table:
            file_id(table)
        design = dict(table=table, columns=[], keys=[], references=[])
    editable = design is not None
    if not editable:
        meta = metadata(files, state)[table]
        fields = [dict(name=c, type=t, json=meta["columns"].get(c, {}).get("type") == "json")
                  for c, t in zip(info["columns"], info["types"])]
        design = dict(table=table, columns=fields, keys=info["keys"], references=meta["foreign_keys"])
    sql = files.get(f"schema/{table}.sql", files.get(f"schema/{table}.generated.sql", ""))
    return dict(design=deepcopy(design), managed=editable, sql=sql, tables=sorted(state["tables"]),
                storage=(info or {}).get("storage", "catalog"))
