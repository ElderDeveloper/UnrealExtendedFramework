"""Typed named-query previews and measured fixture gates on disposable SQLite connections."""
from contextlib import closing, contextmanager
import math
import sqlite3
from time import perf_counter

from esql_later import Later
from esql_source import (apply_script, cell, configure_functions, decode, digest, encoded, file_id, guard, name, parse,
                         positive_limit, quote, require, snapshot, statements)


def qualified(db, table):
    owner, sep, alias = table.partition(".")
    require(sep and owner in ("world", "catalog"), f"Expected world.table or catalog.table, got {table}")
    schema = "main" if owner == "world" else "catalog"
    relation = db.execute('SELECT "strict" FROM pragma_table_list WHERE schema=? AND name=? AND type=?',
                          (schema, name(alias), "table")).fetchone()
    require(relation, f"Unknown table {table}")
    return schema, alias, relation[0]


def validate_resident(db, profile):
    seen = set()
    resident = profile.get("resident", [])
    require(isinstance(resident, list), "Expected resident table array")
    for entry in resident:
        table = entry["table"]
        schema, alias, strict = qualified(db, table)
        require(strict and alias not in seen, f"Resident table must be unique and STRICT: {table}")
        seen.add(alias)
        fields = db.execute("SELECT name,pk FROM pragma_table_xinfo(?,?)", (alias, schema)).fetchall()
        require(any(pk for _, pk in fields), f"Resident table needs a primary key: {table}")
        groups = entry.get("lists", [])
        require(type(groups) is list and len(set(groups)) == len(groups) and
                {name(group) for group in groups} <= {field for field, _ in fields}, f"Invalid resident lists for {table}")
    tracked = profile.get("tracked", [])
    require(isinstance(tracked, list), "Expected tracked table array")
    for table in tracked:
        require(isinstance(table, str) and table.startswith("world."), "Expected tracked world.table")
        schema, alias, strict = qualified(db, table)
        require(strict and alias not in seen and not alias.startswith("esql_"),
                f"Tracked table must be unique, STRICT and outside the resident set: {table}")
        seen.add(alias)
        require(any(row[0] for row in db.execute("SELECT pk FROM pragma_table_xinfo(?,?)", (alias, schema))),
                f"Tracked table needs a primary key: {table}")


def validate_sizes(db, profile):
    for table, size in profile.get("sizes", {}).items():
        schema, alias, _ = qualified(db, table)
        positive_limit(size, "expect")
        if "expect" in size:
            actual = db.execute(f"SELECT count(*) FROM {schema}.{quote(alias)}").fetchone()[0]
            require(actual >= size["expect"], f"Undersized fixture {table}: {actual} of {size['expect']} rows")


def budget(spec, profile):
    limits = profile.get("budgets", {})
    write = spec["mode"] == "write"
    opts = spec.get("budget", {"class": "command" if write else "interaction"})
    require(isinstance(opts, dict) and "class" in opts and set(opts) <= {"class", "max_rows", "max_steps", "fixtures"},
            f"Invalid budget options for {spec['id']}")
    kind = opts["class"]
    require(kind == "command" if write else kind in ("frame", "interaction", "background"),
            f"Unsupported query budget for {spec['id']}")
    positive_limit(opts, "max_rows")
    positive_limit(opts, "max_steps")
    rows = limits.get("max_rows", 200)
    steps = limits.get("command_steps", 30000) if write else limits.get("read_steps", 60000)
    fixtures = opts.get("fixtures", [])
    require(type(fixtures) is list and all(type(f) is dict for f in fixtures), "Expected fixture parameter maps")
    if kind == "frame":
        require(fixtures, f"Frame query {spec['id']} requires a fixture")
        positive_limit(opts, "max_rows", 100)
        positive_limit(opts, "max_steps", 1500)
        rows, steps = min(rows, 100), min(steps, 1500)
    return {"class": kind, "max_rows": min(rows, opts.get("max_rows", rows)),
            "max_steps": min(steps, opts.get("max_steps", steps))}


def checked(pin, value):
    """Match SQLiteCore ExtractRow validation and charge, even outside the visible preview."""
    kind = pin["type"].removesuffix("?")
    label = pin.get("name") or pin["alias"]
    reason = f"Expected {pin['type']} for {label}"
    if value is None:
        require(pin["type"].endswith("?"), reason)
        return 1
    storage = {"bool": int, "int32": int, "int64": int, "double": float, "text": str, "bytes": bytes}
    require(type(value) is storage[kind], reason)
    if kind == "bool":
        require(value in (0, 1), reason)
    if kind == "int32":
        require(-2**31 <= value < 2**31, reason)
    if kind == "double":
        require(math.isfinite(value), f"Non-finite SQL result for {label}")
    if kind == "text":
        require("\0" not in value, f"Embedded zero in {label}")
    if kind in ("text", "bytes"):
        size = len(value.encode("utf-8")) if kind == "text" else len(value)
        require(size <= min(pin.get("max_bytes", 2**20), 2**20), f"Value too large for {label}")
        return max(1, size)
    return 8


def checked_default(pin):
    raw, kind = pin["default"], pin["type"].removesuffix("?")
    if raw is not None:
        if type(raw) is bool:
            require(kind == "bool", "Boolean default requires a bool pin")
            raw = int(raw)
        elif type(raw) in (int, float):
            if kind == "double":
                require(raw == float(raw), "Inexact real default")
                raw = float(raw)
            else:
                require(abs(raw) <= 2**53 - 1 and raw == int(raw), "Inexact integer default")
                raw = int(raw)
    checked(pin, raw)
    return cell(raw)


def bindings(spec, params):
    fields = spec["parameters"]
    expected = {f["name"] for f in fields}
    require(type(params) is dict and set(params) <= expected, "Unexpected query parameters")
    values = {}
    for pin in fields:
        key = pin["name"]
        require(key in params or "default" in pin, f"Missing parameter {key}")
        value = decode(params[key] if key in params else checked_default(pin))
        checked(pin, value)
        values[key] = value
    return values


def measure(db, profile, spec, parts, params, limit=0, *, clock_us=0):
    """Count VM instructions via the standard SQLite progress callback at interval one.
    Plans, setup, copying, diffing and cleanup run outside the measured section."""
    bounds = budget(spec, profile)
    values = bindings(spec, params)
    configure_functions(db, profile, spec, parts, executing=True, clock_us=clock_us)
    write = spec["mode"] == "write"
    identity = spec["id"]
    steps = count = size = 0
    elapsed = 0.0
    plan, rows, affected = [], [], []
    byte_limit = profile.get("budgets", {}).get("max_result_bytes", 4 * 1024**2)
    preview_limit = min(byte_limit, 4 * 1024**2)
    # Finish modest overruns to show the measured cost. Always cap exploratory work.
    hard_stop = max(1_000_000, bounds["max_steps"])

    def progress():
        nonlocal steps
        steps += 1
        return steps > hard_stop

    if write:
        db.execute("SAVEPOINT rehearsal")
        if limit:
            before = snapshot(db)
    try:
        for i, sql in enumerate(parts):
            guard(db, "command" if write else "query")
            try:
                plan.extend(row[3] for row in db.execute("EXPLAIN QUERY PLAN " + sql, values))
                start = perf_counter()
                db.set_progress_handler(progress, 1)
                cursor = db.execute(sql, values)
                if write and (not spec.get("columns") or i != len(parts) - 1):
                    require(cursor.description is None, "Unexpected command result")
                else:
                    pins = spec["columns"]
                    require(cursor.description and [p[0] for p in cursor.description] == [p["alias"] for p in pins],
                            f"Output aliases differ for {identity}")
                    for row in cursor:
                        count += 1
                        require(count <= bounds["max_rows"],
                                f"{identity}: row budget exceeded ({count} > {bounds['max_rows']})")
                        for pin, value in zip(pins, row):
                            size += checked(pin, value)
                        require(size <= byte_limit, f"{identity}: result byte budget exceeded")
                        if count <= limit and size <= preview_limit:
                            rows.append([cell(v) for v in row])
                elapsed += (perf_counter() - start) * 1000
            except sqlite3.OperationalError as exc:
                if steps > hard_stop:
                    raise ValueError(f"{identity}: step budget exceeded, stopped at {steps} steps") from exc
                raise
            finally:
                db.set_progress_handler(None, 0)
                db.set_authorizer(None)
            if write:
                changes = db.execute("SELECT changes()").fetchone()[0]
                expected = spec["expect_rows"][i]
                if (changes < expected["min"] if isinstance(expected, dict) else changes != expected):
                    reason = spec["refused_as"][i] if "refused_as" in spec else "affected row check failed"
                    raise ValueError(f"{identity} statement {i + 1}: {reason}")
                affected.append(changes)
        if not write or spec.get("columns"):
            card = spec["cardinality"]
            require(card == "many" or count == 1 or card == "optional" and count == 0,
                    f"{identity}: unexpected result count {count} for {card}")
        require(steps <= bounds["max_steps"],
                f"{identity}: step budget exceeded ({steps} > {bounds['max_steps']}). {' | '.join(plan)}")
        result = dict(id=identity, mode=spec["mode"], budget=bounds, steps=steps, elapsed_ms=round(elapsed, 4),
                      count=count, affected=affected, plan=plan)
        if write:
            require(not db.execute("PRAGMA foreign_key_check").fetchone(), "Command violated foreign key")
            if limit:
                from esql_rows import row_sql
                after = snapshot(db)["tables"]
                result["diff"] = "\n".join(line for table, info in before["tables"].items() if info != after[table]
                                           for line in row_sql(table, info, after[table]))
                require(len(result["diff"].encode()) <= preview_limit, "Command diff exceeds preview limit")
        if limit:
            result.update(columns=spec.get("columns", []), rows=rows, more=count > len(rows), limit=limit)
        return result
    finally:
        # An interrupted statement or RAISE(ROLLBACK) can end the transaction itself.
        if write and db.in_transaction:
            db.execute("ROLLBACK TO rehearsal")
            db.execute("RELEASE rehearsal")


def visual_sources(files, state, visuals):
    """Only a reviewed graph can own a query pair. Recompile it from the schema on every use."""
    if not visuals:
        return files
    import esql_visual
    proposed = dict(files)
    for identity, design in sorted(visuals.items()):
        require(design["id"] == name(identity), "Mismatched query ID")
        path = "queries/" + identity
        if path + ".sql" in files or path + ".contract.json" in files:
            esql_visual.verify_saved(identity, state, files)
        result = esql_visual.execute("visual_compile", dict(design=design), state, files)
        proposed[path + ".sql"] = result["sql"]
        proposed[path + ".contract.json"] = encoded(result["contract"]).decode()
    return proposed


def visual(action, req, state, files, revision):
    import esql_visual
    if action == "visual_compile" and req["design"]["id"] not in esql_visual.existing(files):
        file_id(req["design"]["id"])
    result = esql_visual.execute(action, req, state, files)
    if action == "visual_compile":
        revision = digest(encoded([revision, result["design"]]))
    return dict(result, revision=revision)


@contextmanager
def private(image, ddl, files, profile, later=None, benchmark=False):
    """A disposable copy of both databases, attached as in the game. The seeded world is part of its script."""
    with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
        if later:
            later.db = db
        db.execute("PRAGMA trusted_schema=OFF")
        db.execute("ATTACH ':memory:' AS catalog")
        db.deserialize(image, name="catalog")
        db.executescript(ddl)
        db.execute("PRAGMA foreign_keys=ON")
        db.execute("PRAGMA recursive_triggers=ON")
        if benchmark:
            apply_script(db, files.get("seeds/benchmark.sql", ""), "fixture")
            validate_sizes(db, profile)
        require(not (later and later.cancelled), "Cancelled")
        yield db


def workspace(action, req, state, files, image, ddl, revision, later=None):
    profile = parse(files["profile.json"])
    if "design" in req:
        item = visual("visual_compile", req, state, files, revision)
        require(req.get("visual_revision", item["revision"]) == item["revision"], "Visual query changed. Review again")
    else:
        entries = {}
        for path, source in sorted(files.items()):
            if not path.startswith(("queries/", "commands/")) or not path.endswith(".contract.json"):
                continue
            contract = parse(source)
            identity = contract["id"]
            require(identity not in entries, f"Duplicate query ID {identity}")
            entries[identity] = dict(sql=files[path[:-len(".contract.json")] + ".sql"], contract=contract,
                                     defaults={p["name"]: checked_default(p) for p in contract["parameters"]
                                               if "default" in p})
        if action == "query_info":
            return dict(entries=list(entries.values()), revision=revision)
        require(req["id"] in entries, "Unknown named query")
        item = entries[req["id"]]
    limit = req.get("limit", 50)
    require(type(limit) is int and 1 <= limit <= 200, "Preview limit must be 1 to 200")
    with private(image, ddl, files, profile, later, req.get("benchmark")) as db:
        spec = item["contract"]
        result = measure(db, profile, spec, list(statements(item["sql"])), req.get("params", {}), limit,
                         clock_us=req.get("clock_us", 0))
        return dict(result, revision=revision, sql=item["sql"])


def do_visual_info(s):
    return visual("visual_info", s.req, s.state, s.files, s.revision)


def do_visual_compile(s):
    return visual("visual_compile", s.req, s.state, s.files, s.revision)


def do_visual_save(s):
    """Save a reviewed graph as the pair of files that it makes."""
    design = s.req["design"]
    result = visual("visual_compile", s.req, s.state, s.files, s.revision)
    require(design == result["design"], "Review the complete visual query before saving")
    s.files = visual_sources(s.files, s.state, {name(design["id"]): design})


def do_query_info(s):
    return run(s, "query_info")


def do_query_run(s):
    return run(s, "query_run")


def run(s, action):
    require(s.tracked() == s.original, "Reconcile source changes before running queries")
    built = s.built()
    image, ddl = built.image, built.ddl
    return Later(lambda later: workspace(action, s.req, s.state, s.files, image, ddl, s.revision, later))
