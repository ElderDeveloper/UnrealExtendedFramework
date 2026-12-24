"""Managed catalog DDL. A design is editable only while its entire generated file round-trips."""
from contextlib import closing
import json
import sqlite3

from esql_source import (apply_script, cell, decode, encoded, file_id, key, key_order, literal, name, parse,
                         quote, require)

MARKER = "-- esql-design: "


def typed(value, field):
    """Permit a type migration only when the existing value remains exact."""
    native = decode(value)
    kind = field["type"]
    if native is None:
        require(not field.get("not_null"), f"{field['name']} requires a value or a default")
    elif kind == "REAL" and type(native) is int and native == float(native):
        return cell(float(native))
    elif kind in ("INT", "INTEGER") and type(native) is float and native.is_integer() and -(2**63) <= native < 2**63:
        return cell(int(native))
    elif kind != "ANY":
        expected = "INTEGER" if kind == "INT" else kind
        require(value["type"].upper() == expected, f"Incompatible {value['type']} value for {field['name']} ({kind})")
    if native is not None and field.get("json"):
        from esql_json import document
        document(native)
    return cell(native)


def names(values):
    require(isinstance(values, list) and values and len({name(v) for v in values}) == len(values),
            "Expected distinct, ordered column names")
    return ", ".join(map(quote, values))


def ddl(design):
    require(set(design) <= {"table", "columns", "keys", "references"}, "Unknown design property")
    table = name(design["table"])
    fields, keys = design["columns"], design["keys"]
    columns = [f["name"] for f in fields]
    names(columns)
    primary = names(keys)
    require(set(keys) <= set(columns), "Unknown primary key column")
    clauses = []
    for f in fields:
        require(set(f) <= {"name", "type", "not_null", "default", "json"}, "Unknown column property")
        require(type(f.get("not_null", False)) is bool and type(f.get("json", False)) is bool, "Expected boolean flags")
        kind = f["type"]
        require(kind in ("INT", "INTEGER", "REAL", "TEXT", "BLOB", "ANY"), "Expected a STRICT SQL storage type")
        require(not f.get("json") or kind == "TEXT", "JSON requires TEXT storage")
        clause = quote(f["name"]) + " " + kind
        required = f.get("not_null") or f["name"] in keys
        if required:
            clause += " NOT NULL"
        if "default" in f:
            default = typed(f["default"], dict(f, not_null=bool(required)))
            clause += " DEFAULT (" + literal(default) + ")"
        clauses.append(clause)
    clauses.append("PRIMARY KEY (" + primary + ")")
    for ref in design.get("references", []):
        require(set(ref) == {"columns", "table", "target"}, "Unknown reference property")
        left, right = names(ref["columns"]), names(ref["target"])
        require(set(ref["columns"]) <= set(columns) and len(ref["columns"]) == len(ref["target"]),
                "Unknown or mismatched foreign key columns")
        clauses.append(f"FOREIGN KEY ({left}) REFERENCES {quote(name(ref['table']))} ({right})")
    return f"CREATE TABLE {quote(table)} (\n    " + ",\n    ".join(clauses) + "\n) STRICT;\n"


def generated(design):
    return MARKER + encoded(design).decode() + ddl(design)


def managed(files, table):
    sql = files.get(f"schema/{table}.generated.sql", "")
    if sql.startswith(MARKER):
        try:
            design = parse(sql[len(MARKER):].partition("\n")[0])
            if design["table"] == table and generated(design) == sql:
                return design
        except (ValueError, TypeError, KeyError, AttributeError):
            pass  # An edited header confers no ownership over valid manual SQL.
    return None


def metadata(files, state):
    """Expose real SQLite relationships, including those in hand-written tables."""
    result = {}
    with closing(sqlite3.connect(":memory:")) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        for kind, table, _, sql in state["schema"]:
            if kind != "table":
                continue
            apply_script(db, sql, "schema")
            meta = parse(files.get(f"columns/{table}.json", "{}"))
            refs = {}
            for i, seq, parent, source, target, *_ in db.execute("SELECT * FROM pragma_foreign_key_list(?)", (table,)):
                ref = refs.setdefault(i, dict(columns=[], table=parent, target=[]))
                ref["columns"].append(source)
                if target is None:
                    keys = state["tables"][parent]["keys"]
                    target = keys[seq] if seq < len(keys) else ""
                ref["target"].append(target)
            # SQLite can store NULL in an ordinary rowid table's composite primary key.
            # snapshot already excludes such keys and recognizes the INTEGER rowid alias.
            optional = [r[1] for r in db.execute("SELECT * FROM pragma_table_info(?)", (table,))
                        if not r[3] and r[1] not in state["tables"][table]["keys"]]
            result[table] = {"columns": {}, **meta, "table": table, "foreign_keys": list(reversed(refs.values())),
                             "optional": optional}
    return result


def parents(state):
    targets = []
    with closing(sqlite3.connect(":memory:")) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        for kind in ("table", "index"):
            for item, _, _, sql in state["schema"]:
                if item == kind:
                    apply_script(db, sql, "schema")
        for table, info in sorted(state["tables"].items()):
            keys = [info["keys"]] if info["keys"] else []
            for _, idx, unique, _, partial in db.execute("SELECT * FROM pragma_index_list(?)", (table,)):
                if not unique or partial:
                    continue
                parts = db.execute('SELECT name,coll FROM pragma_index_xinfo(?) WHERE "key" ORDER BY seqno', (idx,)).fetchall()
                fields = [n for n, collation in parts if n in info["columns"] and collation == "BINARY"]
                if fields and len(fields) == len(parts) and fields not in keys:
                    keys.append(fields)
            targets.extend(dict(table=table, target=fields) for fields in keys)
    return targets


def describe(files, state, table):
    if table:
        name(table)
    manual = parse(files["profile.json"])["databases"]["catalog"].get("manual_tables", [])
    design = managed(files, table) if table not in manual else None
    info = state["tables"].get(table)
    if not info:
        require(f"schema/{table}.sql" not in files and f"schema/{table}.generated.sql" not in files,
                "Name already belongs to another database")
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
    return dict(design=design, managed=editable, sql=sql, tables=sorted(state["tables"]))


def sources(files, designs):
    """Recreate only owned files. Never trust arbitrary file paths or SQL in a draft."""
    result = dict(files)
    profile = parse(files["profile.json"])
    catalog = profile["databases"]["catalog"]
    added = []
    for table, design in sorted(designs.items()):
        require(name(table) == design["table"], "Table renames require a migration")
        path = f"schema/{table}.generated.sql"
        if table in catalog["tables"]:
            require(table not in catalog.get("manual_tables", []) and managed(files, table),
                    f"{table} contains manual SQL. Review a migration instead")
        else:
            require(path not in files and f"schema/{table}.sql" not in files, "Name already in use")
            added.append(table)
        result[path] = generated(design)
        path = f"columns/{table}.json"
        doc = parse(files.get(path, "{}"))
        fields = doc.setdefault("columns", {})
        doc["table"] = table
        for field in design["columns"]:
            col = field["name"]
            previous = fields.get(col, {}).get("type")
            if field.get("json"):
                require(previous in (None, "json"), f"Preserve existing semantics for {table}.{col}")
                fields.setdefault(col, {})["type"] = "json"
            elif previous == "json" and field.get("json") is False:
                require(set(fields[col]) == {"type"}, f"Preserve JSON metadata for {table}.{col}")
                del fields[col]
        if path not in files or parse(files[path]) != doc:
            result[path] = encoded(doc).decode()
    if added:
        catalog["tables"].extend(added)
        result["profile.json"] = json.dumps(profile, ensure_ascii=False, indent=2, allow_nan=False) + "\n"
    return result


def migrate(state, design):
    """Project by name. Reject destructive proposals and ambiguous or NULL identities."""
    table = design["table"]
    fields = design["columns"]
    before = state["tables"].get(table, {"columns": [], "rows": []})
    columns = [f["name"] for f in fields]
    require(set(before["columns"]) <= set(columns), "Renames or drops require an explicit migration")
    info = dict(columns=columns, types=[f["type"] for f in fields], keys=design["keys"], rows=[])
    seen = set()
    for row in before["rows"]:
        values = dict(zip(before["columns"], row))
        mapped = [typed(values.get(f["name"], f.get("default", cell(None))), f) for f in fields]
        identity = key(mapped, info)
        require(not any(v["type"] == "null" for v in identity), "NULL primary key after migration")
        token = key_order(identity)
        require(token not in seen, f"Duplicate key after migration in {table}")
        seen.add(token)
        info["rows"].append(mapped)
    info["rows"].sort(key=lambda row: key_order(key(row, info)))
    state["tables"][table] = info
