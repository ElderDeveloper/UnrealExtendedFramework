"""Compile a format-1 authoring tree. Never open a project's working database here."""
from contextlib import closing
from decimal import Decimal, InvalidOperation
from hashlib import sha256
import json
import math
import os
from pathlib import Path
import re
import sqlite3
import subprocess


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def digest(data):
    return sha256(data).hexdigest()


def encoded(value):
    return (json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":"), allow_nan=False) + "\n").encode()


def real_value(text):
    try:
        value = float(text)
        require(math.isfinite(value), "Non-finite real")
        require(Decimal(text) == Decimal(str(value)), "Lossy real value. Use TEXT for exact decimals")
        return value
    except InvalidOperation as exc:
        raise ValueError("Invalid real value") from exc


def parse(data):
    def unique(pairs):
        obj = dict(pairs)
        require(len(obj) == len(pairs), "Duplicate JSON field")
        return obj
    return json.loads(data, object_pairs_hook=unique, parse_float=real_value, parse_constant=real_value)


def name(value):
    require(isinstance(value, str) and re.fullmatch("[a-z][a-z0-9_]{0,63}", value), f"Invalid SQL id {value!r}")
    return value


def file_id(value):
    """A new ID that names its own files. Git for Windows cannot add a file named after a device, whatever its suffix."""
    require(not re.fullmatch("con|prn|aux|nul|com[1-9]|lpt[1-9]", name(value)),
            f"Windows reserves the name {value}. Choose another ID")
    return value


def quote(identifier):
    return '"' + identifier.replace('"', '""') + '"'


STORAGE = {int: "integer", float: "real", str: "text", bytes: "blob"}
RANKS = {"null": 0, "integer": 1, "real": 1, "text": 2, "blob": 3}
INTEGER = re.compile(r"-?(0|[1-9][0-9]*)")


def cell(value):
    if value is None:
        return {"type": "null", "value": ""}
    kind = STORAGE[type(value)]
    if kind == "text":
        require("\0" not in value, "Embedded zero in text requires a blob")
        return {"type": kind, "value": value}
    if kind == "real":
        require(math.isfinite(value), "Non-finite real")
    return {"type": kind, "value": value.hex() if kind == "blob" else str(value)}


def decode(item):
    kind, text = item["type"], item["value"]
    require(isinstance(text, str), "Cells must carry exact text representations")
    if kind == "text":
        require("\0" not in text, "Embedded zero in text")
        return text
    if kind == "integer":
        require(INTEGER.fullmatch(text), "Expected decimal integer")
        value = int(text)
        require(-(2**63) <= value < 2**63, "Integer outside signed 64-bit range")
        return value
    if kind == "real":
        return real_value(text)
    if kind == "blob":
        require(re.fullmatch(r"([0-9A-Fa-f]{2})*", text), "Expected blob in hex")
        return bytes.fromhex(text)
    require(kind == "null" and text == "", "Invalid NULL or unsupported cell type")
    return None


def literal(item):
    # Cells hold exact text already, and a rebuild compares every value it wrote. Do not decode them again.
    kind, text = item["type"], item["value"]
    if kind in ("integer", "real"):
        return text
    if kind == "text":
        return text_literal(text)
    return "NULL" if kind == "null" else "X'" + text.upper() + "'"


def text_literal(value):
    # SQLite refuses more than 1000 nested operators, and every break below adds two. Balance longer texts.
    if value.count("\r") + value.count("\n") > 499:
        parts = [text_literal(part) for part in re.findall("(?:[^\r\n]*[\r\n]){1,256}|[^\r\n]+", value)]
        while len(parts) > 1:
            pairs = ["(" + a + ")||(" + b + ")" for a, b in zip(parts[::2], parts[1::2])]
            parts = pairs + parts[len(pairs) * 2:]
        return parts[0]
    # Never let Git or a text editor reinterpret a newline that belongs to a cell.
    return "'" + value.replace("'", "''").replace("\r", "'||char(13)||'").replace("\n", "'||char(10)||'") + "'"


def key(row, table):
    return [row[table["columns"].index(k)] for k in table["keys"]]


def key_order(values):
    # SQLite's BINARY order. Each key component keeps its own type and boundaries.
    return tuple([(RANKS[v["type"]], decode(v)) for v in values])


def fork(state):
    """Copy a state for changes. Cells are only ever replaced, so both sides share them."""
    return dict(state, tables={table: dict(info, rows=[list(row) for row in info["rows"]])
                               for table, info in state["tables"].items()})


def snapshot(db):
    schema = [list(row) for row in db.execute(
        "SELECT type,name,tbl_name,sql FROM sqlite_schema WHERE name NOT GLOB 'sqlite_*' ORDER BY type,name")]
    tables = {}
    for _, table, kind, _, without_rowid, _ in db.execute("PRAGMA main.table_list"):
        if table.startswith("sqlite_") or kind == "view":
            continue
        name(table)
        require(kind == "table", f"{table} requires an adapter for {kind} tables")
        fields = [f for f in db.execute("SELECT * FROM pragma_table_xinfo(?)", (table,)) if f[6] == 0]
        columns = [f[1] for f in fields]
        pk = sorted((f for f in fields if f[5]), key=lambda f: f[5])
        keys = [f[1] for f in pk]
        indexes = db.execute("SELECT name FROM pragma_index_list(?) WHERE origin='pk'", (table,)).fetchall()
        if indexes:
            collations = db.execute('SELECT coll FROM pragma_index_xinfo(?) WHERE "key"=1', indexes[0])
            if any(coll != "BINARY" for coll, in collations) or any(not f[3] for f in pk):
                keys = []  # Nullable or non-binary keys stay browsable, but never auto-merge.
        table_info = dict(columns=columns, types=[f[2] for f in fields], keys=keys)
        sql = "SELECT " + ",".join(map(quote, columns)) + " FROM " + quote(table)
        if keys:  # The same order as key_order, usually straight from the primary key's index.
            sql += " ORDER BY " + ",".join(quote(k) + " COLLATE BINARY" for k in keys)
        rows = [[cell(v) for v in row] for row in db.execute(sql)]
        if not keys:
            rows.sort(key=encoded)
        table_info["rows"] = rows
        tables[table] = table_info
    return dict(schema=schema, tables=tables)


def inserts(table, info):
    columns = ",".join(map(quote, info["columns"]))
    start = f"INSERT INTO {quote(table)} ({columns}) VALUES ("
    return "".join(start + ",".join(map(literal, row)) + ");\n" for row in info["rows"])


def index_entries(source):
    if not any((p / ".git").exists() for p in (source, *source.parents)):
        return []
    try:
        result = subprocess.run(["git", "--no-optional-locks", "-C", str(source), "ls-files", "-u", "-z", "--", "."],
                                capture_output=True, timeout=30)
    except FileNotFoundError as exc:
        raise ValueError("Git is not on PATH. It is needed to find unresolved merges in the repository of this profile") from exc
    require(result.returncode == 0,
            "Could not verify Git index for this profile. " + result.stderr.decode("utf-8", "replace").strip())
    return [v.decode("utf-8", "replace") for v in result.stdout.split(b"\0") if v]


MARKERS = ("<<<<<<<", "|||||||", "=======", ">>>>>>>")
FOLDERS = ("schema", "columns", "rows", "views", "scripts", "seeds", "checks", "queries", "commands")


def source_text(data):
    return None if data is None else data.decode("utf-8-sig").replace("\r\n", "\n")


def source_files(folder, prefix):
    """A resolved folder with plain entries leaves no link, so no file needs a path lookup of its own."""
    require(folder.resolve() == folder and folder.is_dir(), f"Invalid folder {prefix}")
    with os.scandir(folder) as entries:
        for entry in entries:
            rel = f"{prefix}/{entry.name}"
            if entry.is_dir(follow_symlinks=False):
                yield from source_files(folder / entry.name, rel)
            elif os.path.splitext(entry.name)[1] in (".sql", ".json"):
                require(entry.is_file(follow_symlinks=False), f"Invalid source file {entry.path}")
                yield rel, Path(entry.path)


def read_tree(source):
    stages = index_entries(source)
    require(not stages, f"Resolve Git index stages first. {stages}")
    profile = source / "profile.json"
    require(profile.resolve() == profile and profile.is_file(), f"Invalid source file {profile}")
    paths = {"profile.json": profile}
    for folder in FOLDERS:
        if (source / folder).exists():
            paths.update(source_files(source / folder, folder))
    files = {}
    for rel, path in sorted(paths.items()):
        data = source_text(path.read_bytes())
        require(not any(marker in data and re.search("(?m)^" + re.escape(marker), data) for marker in MARKERS),
                f"Resolve conflict markers in {rel}")
        files[rel] = data
    return files


def manifest(files):
    hashes = {rel: digest(text.encode()) for rel, text in files.items()}
    return {"format": 1, "id": parse(files["profile.json"])["id"], "files": hashes, "revision": digest(encoded(hashes))}


# Comments, quoted text and names, or a semicolon outside of them.
_TOKEN = re.compile(r"""--[^\n]*|/\*.*?(?:\*/|$)|'[^']*(?:''[^']*)*'|"[^"]*(?:""[^"]*)*"|`[^`]*(?:``[^`]*)*`|\[[^\]]*\]|;""", re.S)


def statements(script):
    start = 0
    for match in _TOKEN.finditer(script):
        end = match.end()
        # Only a trigger has more semicolons of its own. Testing those inside long text would take quadratic time.
        if match[0] == ";" and sqlite3.complete_statement(script[start:end]):
            yield script[start:end]
            start = end
    tail = script[start:].strip()
    if tail and not re.fullmatch(r"(?s)(?:\s|--[^\n]*(?:\n|$)|/\*.*?\*/)*", tail):
        require(sqlite3.complete_statement(tail + "\n;"), "Incomplete SQL")
        yield tail + "\n;"


# Keep the standalone builder usable without engine sources. The tooling tests
# compare these names to PermittedFunction in ESQLExecution.cpp.
COMMON_FUNCTIONS = frozenset("""
abs avg ceil ceiling char coalesce concat concat_ws count floor
format glob group_concat hex ifnull iif instr length like likely
likelihood lower ltrim max min nullif octet_length pow power printf
quote replace round rtrim sign sqrt string_agg substr substring sum
total trim trunc typeof unicode unhex unlikely upper zeroblob
json json_array json_array_length json_error_position json_extract json_group_array
json_group_object json_insert json_object json_patch json_quote json_remove
json_replace json_set json_type json_valid -> ->>
row_number rank dense_rank percent_rank cume_dist ntile lag lead first_value last_value nth_value
""".split())
READ_FUNCTIONS = frozenset("""
date time datetime julianday unixepoch strftime timediff current_date
current_time current_timestamp random randomblob sqlite_version sqlite_source_id
""".split())


def guard(db, phase, owner=None, json_usage=None):
    # Only the builder itself may attach files, alter storage or manage transactions.
    def authorize(op, first, second, schema, trigger):
        if phase in ("query", "command"):
            if op == sqlite3.SQLITE_READ and (first or "").lower().startswith("esql_feed_"):
                return sqlite3.SQLITE_DENY
            if op == sqlite3.SQLITE_FUNCTION:
                function = (second or "").lower()
                if function not in COMMON_FUNCTIONS and (phase != "query" or function not in READ_FUNCTIONS):
                    return sqlite3.SQLITE_DENY
        if json_usage is not None:
            if op == sqlite3.SQLITE_FUNCTION and (second or "").lower().startswith(("json", "->")):
                json_usage.add(second)
            if op == sqlite3.SQLITE_READ and (first or "").lower() in ("json_each", "json_tree"):
                json_usage.add(first)
        if op in {sqlite3.SQLITE_ATTACH, sqlite3.SQLITE_DETACH, sqlite3.SQLITE_PRAGMA,
                  sqlite3.SQLITE_TRANSACTION, sqlite3.SQLITE_SAVEPOINT}:
            return sqlite3.SQLITE_DENY
        if op in {sqlite3.SQLITE_READ, sqlite3.SQLITE_SELECT, sqlite3.SQLITE_RECURSIVE, sqlite3.SQLITE_FUNCTION}:
            return sqlite3.SQLITE_OK
        if phase == "schema":
            if op in {sqlite3.SQLITE_CREATE_TABLE, sqlite3.SQLITE_CREATE_INDEX, sqlite3.SQLITE_CREATE_VIEW,
                      sqlite3.SQLITE_CREATE_TRIGGER, sqlite3.SQLITE_REINDEX} or first == "sqlite_master":
                return sqlite3.SQLITE_OK
        if phase == "rows" and op == sqlite3.SQLITE_INSERT and first == owner:
            return sqlite3.SQLITE_OK
        if phase == "fixture" and op == sqlite3.SQLITE_INSERT and schema in ("main", "catalog"):
            return sqlite3.SQLITE_OK
        if phase == "command" and (first or "").lower().startswith(("sqlite_", "esql_")):
            return sqlite3.SQLITE_DENY
        if phase in ("script", "command") and op in {sqlite3.SQLITE_INSERT, sqlite3.SQLITE_DELETE, sqlite3.SQLITE_UPDATE} and schema == "main":
            return sqlite3.SQLITE_OK
        return sqlite3.SQLITE_DENY
    db.set_authorizer(authorize)


def apply_script(db, script, phase, owner=None):
    guard(db, phase, owner)
    try:
        if phase == "rows":  # One insert for each row. SQLite splits them itself, whatever their text contains.
            db.executescript(script)
            return script
        parts = list(statements(script))
        for part in parts:
            db.execute(part)
        return "\n".join(parts) + "\n"
    finally:
        db.set_authorizer(None)


def validate(db):
    require(db.execute("PRAGMA integrity_check").fetchall() == [("ok",)], "Integrity check failed")
    require(db.execute("PRAGMA foreign_key_check").fetchone() is None, "Foreign key violation")


def positive_limit(obj, field, maximum=2**31 - 1):
    if field in obj:
        value = obj[field]
        require(type(value) is int and 0 < value <= maximum, f"Invalid limit {field}")


# Python bindings discard the prefix and newer SQLite releases omit it from
# EXPLAIN's Variable opcode. Ignore comments and quoted SQL before checking.
_NON_CODE = re.compile(r"""--[^\n]*|/\*.*?(?:\*/|$)|'(?:''|[^'])*'|"(?:""|[^"])*"|`(?:``|[^`])*`|\[[^\]]*\]""", re.S)


def contracts(db, files, folder, profile, checks):
    from esql_query import budget, checked_default, measure
    write = folder == "commands"
    for path in sorted(files):
        if not path.startswith(folder + "/") or not path.endswith(".sql"):
            continue
        spec = parse(files[path[:-4] + ".contract.json"])
        require(spec["id"] == name(Path(path).stem) and type(spec["version"]) is int and spec["version"] == 1 and
                spec["mode"] == ("write" if write else "read"), f"Invalid contract for {path}")
        require(spec.get("runs_on", "server") == "server", f"Unsupported execution target for {path}")
        params = spec["parameters"]
        outputs = spec.get("columns", [])
        fields = params + outputs
        require(len({name(v["id"]) for v in fields}) == len(fields), f"Duplicate pin IDs in {path}")
        samples = {"int64": 0, "int32": 0, "bool": 0, "double": 0.0, "bytes": b"", "text": ""}
        for pin in fields:
            require(pin["type"].removesuffix("?") in samples, f"Unsupported field type in {path}")
            require("from" not in pin, f"Derived parameters are unavailable in {path}")
            positive_limit(pin, "max_bytes")
            if "default" in pin:
                checked_default(pin)
        for output in outputs:
            name(output["alias"])
            require("default" not in output, "Only parameters accept defaults")
        names = set()

        class Bindings(dict):
            def __getitem__(self, parameter):
                names.add(parameter)
                return super().__getitem__(parameter)

        values = Bindings({name(v["name"]): samples[v["type"].removesuffix("?")] for v in params})
        require(len(values) == len(params), f"Duplicate parameters in {path}")
        parts = list(statements(files[path]))
        require(parts, f"Missing SQL for {path}")
        require(len(parts) <= 32 and len(files[path].encode()) <= 65536, f"Contract SQL too large for {path}")
        bounds = budget(spec, profile)
        if write:
            expected = spec["expect_rows"]
            require(len(parts) == len(expected) and all(type(n) is int and 0 <= n < 2**31 for n in expected),
                    f"Expected changes do not cover {path}")
            if "refused_as" in spec:
                reasons = spec["refused_as"]
                require(isinstance(reasons, list) and len(parts) == len(reasons)
                        and all(isinstance(s, str) and s for s in reasons), f"Invalid refusal codes in {path}")
        else:
            require(len(parts) == 1 and outputs, f"Expected a single read with columns in {path}")
        if outputs:
            require(len({v["alias"] for v in outputs}) == len(outputs), f"Duplicate output aliases in {path}")
            require(spec.get("cardinality") in ("many", "one", "scalar", "optional"), f"Invalid cardinality for {path}")
            require(spec["cardinality"] != "scalar" or len(outputs) == 1, f"{path} is not a scalar")
        json_usage = set()
        guard(db, "command" if write else "query", json_usage=json_usage)
        db.text_factory = lambda raw: raw.decode("utf-8", "replace")  # EXPLAIN shows a BLOB literal as raw bytes.
        try:
            for index, part in enumerate(parts):
                require(not re.search(r"[@?]|(?<![\w$])\$", _NON_CODE.sub(" ", part)), f"Use :name parameters in {path}")
                code = db.execute("EXPLAIN " + part, values).fetchall()
                if bounds["class"] == "frame":
                    require(not json_usage, f"JSON functions are unavailable in frame queries ({path})")
                if write:
                    returning = bool(outputs) and index == len(parts) - 1
                    require(any(p[1] == "ResultRow" for p in code) == returning and
                            any(p[1] == "Transaction" and p[3] == 1 for p in code),
                            f"Expected world DML with RETURNING only for declared final outputs in {path}")
                if not write:
                    # Describe a read without evaluating a potentially expensive first row.
                    columns = [d[0] for d in db.execute("SELECT * FROM (\n" + part.rstrip()[:-1] + "\n) LIMIT 0", values).description]
                    require(columns == [v["alias"] for v in outputs] and len(columns) == len(set(columns)),
                            f"Read output aliases differ in {path}")
            require(names == set(values), f"Bound parameters differ in {path}")
        finally:
            db.text_factory = str
            db.set_authorizer(None)
        for fixture in spec.get("budget", {}).get("fixtures", []):
            result = measure(db, profile, spec, parts, fixture)
            if checks is not None:
                checks.append(result)


def compile_tree(files, checks=None, bundle=None):
    profile = parse(files["profile.json"])
    name(profile["id"])
    require(type(profile["format"]) is int and profile["format"] == 1, "Unsupported profile format")
    databases = profile["databases"]
    budgets = profile.get("budgets", {})
    require(type(budgets) is dict, "Expected an object for budgets")
    for field, cap in (("queue_depth", 65536), ("image_mb", 1024), ("max_rows", 1000000),
                       ("max_result_bytes", 256 * 1024**2), ("read_steps", 2**31 - 1),
                       ("command_steps", 2**31 - 1), ("read_timeout_ms", 2**31 - 1), ("resident_mb", 1024)):
        positive_limit(budgets, field, cap)
    catalog = databases["catalog"]
    world = databases.get("world", {"storage": "memory", "tables": []})
    require(catalog["storage"] == "image" and world["storage"] in ("durable", "memory"), "Unsupported storage")
    require(world.get("attach", ["catalog"]) == ["catalog"], "Unsupported attachment")
    names = catalog["tables"] + world["tables"]
    require(isinstance(names, list) and isinstance(catalog.get("manual_tables", []), list)
            and set(catalog.get("manual_tables", [])).issubset(catalog["tables"]), "Invalid table ownership")
    require(len({name(v) for v in names}) == len(names) and catalog["tables"], "Duplicate ownership or empty catalog")
    expected = {"profile.json"}
    schemas = {}
    for table in names:
        matches = [p for p in (f"schema/{table}.sql", f"schema/{table}.generated.sql") if p in files]
        require(len(matches) == 1, f"Expected one owner for {table}")
        schemas[table] = files[matches[0]]
        expected.add(matches[0])
    identities = set()
    for path in files:
        if path.endswith(".sql") and path.split("/")[0] in ("scripts", "views", "checks", "queries", "commands"):
            expected.add(path)
            if path.split("/")[0] in ("queries", "commands"):
                identity = name(Path(path).stem)
                require(identity not in identities, f"Duplicate query ID {identity}")
                identities.add(identity)
                expected.add(path[:-4] + ".contract.json")
    expected.update(f"rows/{t}.rows.sql" for t in catalog["tables"] if f"rows/{t}.rows.sql" in files)
    expected.update(f"columns/{t}.json" for t in catalog["tables"] if f"columns/{t}.json" in files)
    expected.update(set(files) & {"seeds/world.sql", "seeds/benchmark.sql"})
    require(expected == set(files), f"Missing or unowned files {sorted(expected ^ set(files))}")

    with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        for table in sorted(catalog["tables"]):
            apply_script(db, schemas[table], "schema")
            require(db.execute("SELECT 1 FROM sqlite_schema WHERE type='table' AND name=?", (table,)).fetchone(),
                    f"Incorrect schema owner {table}")
        for table in sorted(catalog["tables"]):
            apply_script(db, files.get(f"rows/{table}.rows.sql", ""), "rows", table)
        for path in sorted(files):
            if path.startswith("views/"):
                apply_script(db, files[path], "schema")
        for path in sorted(files):
            if path.startswith("scripts/"):
                apply_script(db, files[path], "script")
        for view, in db.execute("SELECT name FROM sqlite_schema WHERE type='view'"):
            db.execute("SELECT * FROM " + quote(view) + " LIMIT 0")
        validate(db)
        state = snapshot(db)
        require(set(state["tables"]) == set(catalog["tables"]), "Undeclared catalog table")
        if any(p.startswith("columns/") or p.endswith(".generated.sql") for p in files):
            from esql_json import validate as validate_columns
            from esql_schema import managed
            for table, info in state["tables"].items():
                meta = parse(files.get(f"columns/{table}.json", "{}"))
                fields = meta.get("columns", {})
                require(meta.get("table", table) == table and type(fields) is dict
                        and set(fields) <= set(info["columns"]) and all(type(v) is dict for v in fields.values()),
                        f"Invalid column metadata for {table}")
                require("label" not in meta or meta["label"] in info["columns"], f"Unknown label column for {table}")
                design = managed(files, table)
                if design:
                    for column in design["columns"]:
                        if column.get("json"):
                            require(fields.get(column["name"], {}).get("type") == "json",
                                    f"Missing managed JSON declaration for {table}.{column['name']}")
                for field in fields.values():
                    if field.get("type") == "extension":
                        name(field["id"])
                        require(type(field["version"]) is int and field["version"] >= 1, "Invalid extension version")
            validate_columns(state, files)
            from esql_relationships import validate as validate_relationships
            validate_relationships(state, files)
        image = db.serialize()
        require(len(image) <= budgets.get("image_mb", 64) * 1024**2, "Catalog exceeds its image budget")

    with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        db.execute("ATTACH ':memory:' AS catalog")
        db.deserialize(image, name="catalog")
        ddl = "".join(apply_script(db, schemas[t], "schema") for t in sorted(world["tables"]))
        require(set(snapshot(db)["tables"]) == set(world["tables"]), "Undeclared world table")
        seed = apply_script(db, files.get("seeds/world.sql", ""), "script")
        if bundle is not None:
            bundle.update({"World.sql": (ddl or "\n").encode(), "seed.sql": seed.strip().encode()})
        ddl += seed
        validate(db)
        from esql_query import validate_resident, validate_sizes
        validate_resident(db, profile)
        for path, raw in files.items():
            if path.startswith("queries/") and path.endswith(".contract.json") and "visual" in parse(raw):
                from esql_visual import verify_saved
                verify_saved(name(path[len("queries/"):-len(".contract.json")]), state, files)
        db.execute("PRAGMA foreign_keys=ON")
        db.execute("PRAGMA recursive_triggers=ON")
        db.execute("SAVEPOINT benchmark")
        if "seeds/benchmark.sql" in files:
            apply_script(db, files["seeds/benchmark.sql"], "fixture")
            validate(db)
        validate_sizes(db, profile)
        for folder in ("queries", "commands"):
            contracts(db, files, folder, profile, checks)
        db.execute("ROLLBACK TO benchmark")
        db.execute("RELEASE benchmark")
        for path in files:
            if path.startswith("checks/"):
                guard(db, "read")
                try:
                    require(db.execute(files[path]).fetchone() is None, f"Failed check {path}")
                finally:
                    db.set_authorizer(None)
    return state, image, ddl
