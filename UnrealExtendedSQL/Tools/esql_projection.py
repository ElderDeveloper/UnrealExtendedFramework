"""A specialized editor borrows a catalog through a blank SQLite schema.

Only the project decides which catalog relations to expose. Changes flow through
those relations (including their INSTEAD OF triggers) on a private copy. The
ordinary workbench owns the resulting draft, validation, checkout and publication.
"""
import base64
from contextlib import closing
import json
import re
import sqlite3
from typing import NamedTuple

import esql_rows as rows
from esql_source import cells, encoded, guard, name, quote, require, validate

MAX_BYTES = 64 * 1024**2


class Relation(NamedTuple):
    table: str
    source: str
    columns: tuple
    keys: tuple
    documents: frozenset


def clean(s):
    require(not (s.start is not None or s.pending or s.behind or s.unpublished() or s.local != s.original),
            "Finish pending changes in the SQL Workbench before opening or saving this editor")


def receive(db, payload):
    require(isinstance(payload, str) and len(payload) <= 4 * ((MAX_BYTES + 2) // 3), "Expected a bounded SQLite image")
    data = base64.b64decode(payload, validate=True)
    require(100 <= len(data) <= MAX_BYTES and data.startswith(b"SQLite format 3\0") and data[18:20] == b"\1\1",
            "Expected a standalone SQLite image in DELETE journal mode")
    db.deserialize(data)
    db.setlimit(sqlite3.SQLITE_LIMIT_ATTACHED, 0)
    db.setlimit(sqlite3.SQLITE_LIMIT_LENGTH, 16 * 1024**2)
    db.setlimit(sqlite3.SQLITE_LIMIT_SQL_LENGTH, 1024**2)
    steps = iter(range(10000))
    db.set_progress_handler(lambda: next(steps, None) is None, 10000)
    db.executescript("PRAGMA trusted_schema=OFF; PRAGMA temp_store=MEMORY; PRAGMA cell_size_check=ON;")
    page_size = db.execute("PRAGMA page_size").fetchone()[0]
    db.execute(f"PRAGMA max_page_count={MAX_BYTES // page_size}")
    require(all(kind in ("table", "view") for _, _, kind, *_ in db.execute("PRAGMA main.table_list")),
            "Virtual tables are not supported in an editor image")
    validate(db)
    return db.execute("SELECT type,name,tbl_name,sql FROM sqlite_schema ORDER BY type,name").fetchall()


def relations(s, catalog, blank, schema):
    prefix = name(s.req["prefix"])
    projections = s.profile.get("projections", {})
    require(isinstance(projections, dict) and isinstance(projections.get(prefix, {}), dict),
            "Expected projection options keyed by prefix")
    config = projections.get(prefix, {})
    sources = config.get("sources", {})
    require(isinstance(sources, dict), "Expected projection sources keyed by editor table")
    available = dict(catalog.execute("SELECT name,type FROM sqlite_schema WHERE type IN ('table','view')"))
    tables = {t: sql for kind, t, _, sql in schema if kind == "table" and not t.startswith("sqlite_")}
    require(sources.keys() <= tables.keys(), "A projection source names a missing editor table")
    result = []
    for table, ddl in tables.items():
        require(not blank.execute(f"SELECT 1 FROM {quote(table)} LIMIT 1").fetchone(),
                f"The template must be empty: {table}")
        source = name(sources[table]) if table in sources else prefix + table
        if source not in available:
            require(table not in sources, f"Missing projection source {source}")
            continue
        fields = blank.execute(f"PRAGMA table_xinfo({quote(table)})").fetchall()
        columns = tuple(f[1] for f in fields if not f[6])
        keys = tuple(f[1] for f in sorted(fields, key=lambda f: f[5]) if f[5])
        require(keys and len(fields) == len(columns), f"{table} needs a primary key and ordinary columns")
        actual = catalog.execute(f"SELECT * FROM {quote(source)} LIMIT 0").description
        require(set(columns) <= {f[0] for f in actual}, f"Columns of {source} do not match {table}")
        docs = frozenset(re.findall(r'(?i)\bjson_valid\s*\(\s*"?(\w+)"?\s*\)', ddl))
        result.append(Relation(table, source, columns, keys, docs))
    require(result, "No catalog relations match this projection")
    require(len({r.source for r in result}) == len(result), "Duplicate projection sources")
    # Views over ordinary tables run next, and views supplying extra editor metadata last.
    return sorted(result, key=lambda r: (available[r.source] == "view", r.table in sources, r.table))


def fields(names):
    return ",".join(map(quote, names))


def records(db, relation, source=False):
    table = relation.source if source else relation.table
    positions = [relation.columns.index(k) for k in relation.keys]
    result = {}
    for row in db.execute(f"SELECT {fields(relation.columns)} FROM {quote(table)}"):
        key = tuple(row[i] for i in positions)
        require(None not in key and key not in result, f"Missing or duplicate key in {table}")
        result[key] = row
    return result


def insert_sql(table, columns):
    return f"INSERT INTO {quote(table)} ({fields(columns)}) VALUES ({','.join('?' for _ in columns)})"


def populate(blank, catalog, mapped):
    if hasattr(blank, "setconfig"):
        blank.setconfig(sqlite3.SQLITE_DBCONFIG_ENABLE_TRIGGER, False)
    blank.execute("BEGIN")
    guard(blank, "command")
    try:
        for r in mapped:
            blank.executemany(insert_sql(r.table, r.columns), records(catalog, r, True).values())
    finally:
        blank.set_authorizer(None)
    validate(blank)
    for r in mapped:
        require(records(blank, r) == records(catalog, r, True), f"The editor changed values while loading {r.table}")
    blank.commit()
    data = blank.serialize()
    require(len(data) <= MAX_BYTES, "Editor image exceeds the size limit")
    return base64.b64encode(data).decode("ascii")


def do_projection_open(s):
    with closing(sqlite3.connect(":memory:")) as blank, closing(sqlite3.connect(":memory:")) as catalog:
        schema = receive(blank, s.req["template"])
        if s.incoming:
            s.merge(refresh=True)
        clean(s)
        catalog.deserialize(s.built().image)
        catalog.execute("PRAGMA trusted_schema=OFF")
        mapped = relations(s, catalog, blank, schema)
        return dict(image=populate(blank, catalog, mapped), revision=s.revision, source_revision=s.spec["revision"])


def changes(catalog, edited, mapped):
    updates, deletes, desired = [], [], {}
    for r in mapped:
        old = records(catalog, r, True)
        new = desired[r] = records(edited, r)
        where = " AND ".join(f"{quote(k)}=?" for k in r.keys)
        for key, row in new.items():
            if key not in old:
                updates.append((insert_sql(r.source, r.columns), row))
            elif row != old[key]:
                changed = [(c, v) for c, v, was in zip(r.columns, row, old[key]) if v != was]
                assignments = ",".join(quote(c) + "=?" for c, _ in changed)
                updates.append((f"UPDATE {quote(r.source)} SET {assignments} WHERE {where}",
                                tuple(v for _, v in changed) + key))
        for key in old:
            if key not in new:
                deletes.append((f"DELETE FROM {quote(r.source)} WHERE {where}", key))
    return updates + deletes[::-1], desired


def same_row(r, left, right):
    # A view can construct the same JSON document in a different member order.
    for column, a, b in zip(r.columns, left, right):
        if a == b:
            continue
        if column not in r.documents or not isinstance(a, str) or not isinstance(b, str):
            return False
        if json.dumps(json.loads(a), sort_keys=True) != json.dumps(json.loads(b), sort_keys=True):
            return False
    return True


def stage(s, catalog, statements, desired):
    if not statements:
        return []
    catalog.executescript("PRAGMA foreign_keys=ON; BEGIN; PRAGMA defer_foreign_keys=ON;")
    touched = set()
    guard(catalog, "command", used=touched)
    try:
        for sql, params in statements:
            catalog.execute(sql, params)
    finally:
        catalog.set_authorizer(None)
    catalog.commit()
    validate(catalog)
    for relation, expected in desired.items():
        actual = records(catalog, relation, True)
        require(actual.keys() == expected.keys() and all(same_row(relation, row, actual[k]) for k, row in expected.items()),
                f"Projection did not round-trip through {relation.source}")

    changed = []
    for table in sorted(touched.intersection(s.profile["databases"]["catalog"]["tables"])):
        info = s.state["tables"][table]
        query = f"SELECT {fields(info['columns'])} FROM {quote(table)}"
        if info["keys"]:
            query += " ORDER BY " + ",".join(quote(k) + " COLLATE BINARY" for k in info["keys"])
        fresh = [cells(row) for row in catalog.execute(query)]
        if not info["keys"]:
            fresh.sort(key=encoded)
        if fresh != info["rows"]:
            rows.writable(s, table)["rows"] = fresh
            changed.append(table)
    return changed


def do_projection_apply(s):
    require(s.req.get("expected_revision") == s.revision, "A current workbench revision is required")
    clean(s)
    with closing(sqlite3.connect(":memory:")) as blank, closing(sqlite3.connect(":memory:")) as edited, \
            closing(sqlite3.connect(":memory:")) as catalog:
        schema = receive(blank, s.req["template"])
        require(receive(edited, s.req["image"]) == schema, "Editor schema changed. Reopen the projection")
        catalog.deserialize(s.built().image)
        catalog.execute("PRAGMA trusted_schema=OFF")
        mapped = relations(s, catalog, blank, schema)
        exposed = {r.table for r in mapped}
        for kind, table, _, _ in schema:
            if kind == "table" and not table.startswith("sqlite_") and table not in exposed:
                require(not edited.execute(f"SELECT 1 FROM {quote(table)} LIMIT 1").fetchone(),
                        f"Cannot publish changes to unmapped editor table {table}")
        statements, desired = changes(catalog, edited, mapped)
        changed = stage(s, catalog, statements, desired)
        return dict(changed_rows=len(statements) if changed else 0, changed_tables=changed)
