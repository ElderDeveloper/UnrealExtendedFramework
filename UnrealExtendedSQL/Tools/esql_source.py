"""Compile a format-1 authoring tree. Never open a project's working database here."""
from collections import namedtuple
from contextlib import closing
from decimal import Decimal, InvalidOperation
from hashlib import sha256
import json
import math
import os
from pathlib import Path
import re
import sqlite3
import stat
import subprocess

from esql_memory import Pieces, remembered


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


def parse(data, real=real_value):
    """A file that a person wrote must hold exact numbers. For a request pass float: Unreal writes 0.1 with 17 digits."""
    def unique(pairs):
        obj = dict(pairs)
        require(len(obj) == len(pairs), "Duplicate JSON field")
        return obj
    return json.loads(data, object_pairs_hook=unique, parse_float=real, parse_constant=real_value)


@remembered(4096)
def parsed(text):
    """The same document again without parsing it again. Everybody shares it, so nobody may change it."""
    return parse(text)


def described(files, table):
    """columns/<table>.json, or an empty document. It is shared like every result of parsed."""
    return parsed(files.get(f"columns/{table}.json", "{}"))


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


NULL = {"type": "null", "value": ""}  # Nobody changes a cell, so all empty ones can be the same.
STORAGE = {int: "integer", float: "real", str: "text", bytes: "blob"}
RANKS = {"null": 0, "integer": 1, "real": 1, "text": 2, "blob": 3}
INTEGER = re.compile(r"-?(0|[1-9][0-9]*)")


def cell(value):
    if value is None:
        return NULL
    kind = STORAGE[type(value)]
    if kind == "text":
        require("\0" not in value, "Embedded zero in text requires a blob")
        return {"type": kind, "value": value}
    if kind == "real":
        require(math.isfinite(value), "Non-finite real")
    return {"type": kind, "value": value.hex() if kind == "blob" else str(value)}


def cells(row):
    """A whole row at once. A table can have a hundred thousand of them, and nearly all values are of these three kinds."""
    return [NULL if v is None else {"type": "text", "value": v} if type(v) is str and "\0" not in v
            else {"type": "integer", "value": str(v)} if type(v) is int else cell(v) for v in row]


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
        return text_literal(text) if "\n" in text or "\r" in text else "'" + text.replace("'", "''") + "'"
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
    """Copy a state for changes. Both sides share all rows. Before a table is changed, esql_rows.writable copies its list."""
    return dict(state, tables={table: dict(info) for table, info in state["tables"].items()})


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
        rows = [cells(row) for row in db.execute(sql)]
        if not keys:
            rows.sort(key=encoded)
        table_info["rows"] = rows
        tables[table] = table_info
    return dict(schema=schema, tables=tables)


def insert_lines(rows, start, end):
    # The two common kinds without a call for each value. literal knows all of them.
    return "".join([start + ",".join([v["value"] if v["type"] == "integer" else "'" + v["value"].replace("'", "''") + "'"
                                      if v["type"] == "text" and "\n" not in v["value"] and "\r" not in v["value"] else literal(v)
                                      for v in row]) + end for row in rows])


INSERTS = Pieces(insert_lines, 96 * 1024**2)


def insert_head(table, info):
    return f"INSERT INTO {quote(table)} ({','.join(map(quote, info['columns']))}) VALUES ("


def inserts(table, info, tail=""):
    return "".join(INSERTS(info["rows"], insert_head(table, info), ")" + tail + ";\n"))


ENCODED = Pieces(lambda rows: json.dumps(rows, ensure_ascii=False, sort_keys=True, separators=(",", ":"), allow_nan=False)[1:-1],
                 192 * 1024**2)


def encoded_state(state):
    """The same bytes as encoded(state), without encoding rows again that were encoded before."""
    tables = []
    for table, info in sorted(state["tables"].items()):
        fields = [f'"{k}":[{",".join(ENCODED(v))}]' if k == "rows" else encoded({k: v}).decode()[1:-2] for k, v in sorted(info.items())]
        tables.append(encoded(table).decode()[:-1] + ":{" + ",".join(fields) + "}")
    others = {k: v for k, v in state.items() if k != "tables"}
    require(all(k < "tables" for k in others), "A state has only a schema and tables")
    head = encoded(others).decode()[:-2]
    return (head + ("," if others else "") + '"tables":{' + ",".join(tables) + "}}\n").encode()


def rows_path(table, info):
    """Generated rows of the shipped catalog, or the starting rows of a world table."""
    return f"seeds/{table}.rows.sql" if info.get("storage") == "world" else f"rows/{table}.rows.sql"


def repository_of(source):
    """Ignore empty .git placeholders, but keep looking for an enclosing checkout."""
    for folder in (source, *source.parents):
        marker = folder / ".git"
        try:
            info = marker.lstat()
        except FileNotFoundError:
            continue
        # A worktree uses a file. Let Git inspect it, links and any nonempty
        # directory. A permission error must stop publication.
        if stat.S_ISDIR(info.st_mode) and not getattr(info, "st_reparse_tag", 0):
            with os.scandir(marker) as entries:
                if next(entries, None) is None:
                    continue
        return marker
    return None


def index_entries(source):
    if repository_of(source) is None:
        return []
    try:
        result = subprocess.run(["git", "--no-optional-locks", "-C", str(source), "ls-files", "-u", "-z", "--", "."],
                                stdin=subprocess.DEVNULL, capture_output=True, timeout=30)
    except FileNotFoundError as exc:
        raise ValueError("Git is not on PATH. It is needed to find unresolved merges in the repository of this profile") from exc
    require(result.returncode == 0,
            "Could not verify Git index for this profile. " + result.stderr.decode("utf-8", "replace").strip())
    return [v.decode("utf-8", "replace") for v in result.stdout.split(b"\0") if v]


MARKERS = ("<<<<<<<", "|||||||", "=======", ">>>>>>>")
FOLDERS = ("schema", "columns", "rows", "views", "scripts", "seeds", "checks", "queries", "commands", "policies", "migrations")


def source_text(data):
    return None if data is None else data.decode("utf-8-sig").replace("\r\n", "\n")


def source_files(folder, prefix):
    """The folder around it holds no link. If the folder is plain itself, no file needs a path lookup of its own."""
    found = folder.stat(follow_symlinks=False)  # A junction counts as a folder in there.
    junction = os.name == "nt" and getattr(found, "st_reparse_tag", 0) == stat.IO_REPARSE_TAG_MOUNT_POINT
    require(stat.S_ISDIR(found.st_mode) and not junction, f"Invalid folder {prefix}")
    with os.scandir(folder) as entries:
        for entry in entries:
            rel = f"{prefix}/{entry.name}"
            if entry.is_dir(follow_symlinks=False):
                yield from source_files(entry, rel)
            elif os.path.splitext(entry.name)[1] in (".sql", ".json"):
                require(entry.is_file(follow_symlinks=False), f"Invalid source file {entry.path}")
                yield rel, entry


def read_source(rel, entry):
    data = source_text(Path(entry).read_bytes())
    require(not any(marker in data and re.search("(?m)^" + re.escape(marker), data) for marker in MARKERS),
            f"Resolve conflict markers in {rel}")
    return data


def read_tree(source, load=None, entries=None):
    """Every source file by its name. esql_cache passes its own way to load a file and to ask Git."""
    stages = (entries or index_entries)(source)
    require(not stages, f"Resolve Git index stages first. {stages}")
    profile = source / "profile.json"
    require(profile.resolve() == profile and profile.is_file(), f"Invalid source file {profile}")
    paths = {"profile.json": profile}
    with os.scandir(source) as entries:
        for entry in entries:
            if entry.name.lower() in FOLDERS:
                paths.update(source_files(entry, entry.name.lower()))
    return {rel: (load or read_source)(rel, paths[rel]) for rel in sorted(paths)}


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
esql_now esql_now_us esql_call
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


def guard(db, phase, owner=None, json_usage=None, used=None):
    # Only the builder itself may attach files, alter storage or manage transactions.
    def authorize(op, first, second, schema, trigger):
        if used is not None and op in (sqlite3.SQLITE_READ, sqlite3.SQLITE_INSERT, sqlite3.SQLITE_UPDATE, sqlite3.SQLITE_DELETE):
            used.add(first)
        if phase in ("query", "command"):
            if op == sqlite3.SQLITE_READ and (first or "").lower().startswith("esql_feed_"):
                return sqlite3.SQLITE_DENY
            if op == sqlite3.SQLITE_FUNCTION:
                function = (second or "").lower()
                if trigger and function in {"esql_now", "esql_now_us", "esql_call"}:
                    return sqlite3.SQLITE_DENY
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


def apply_script(db, script, phase, owner=None, used=None):
    guard(db, phase, owner, used=used)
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
    broken = db.execute("PRAGMA foreign_key_check").fetchone()
    require(broken is None, broken and lost_partner(db, *broken))


def lost_partner(db, table, row, parent, number):
    """The sentence for a row that names a missing one. A table WITHOUT ROWID does not tell which row it is."""
    columns = [f[3] for f in db.execute(f"PRAGMA foreign_key_list({quote(table)})") if f[0] == number]
    text = f"{table} refers to a missing row of {parent}"
    if row is None:
        return f"{text} in {', '.join(columns)}"
    values = db.execute(f"SELECT {','.join(map(quote, columns))} FROM {quote(table)} WHERE rowid=?", (row,)).fetchone()
    return f"{text}: " + ", ".join(f"{c} = {v}" for c, v in zip(columns, values))


def positive_limit(obj, field, maximum=2**31 - 1):
    if field in obj:
        value = obj[field]
        require(type(value) is int and 0 < value <= maximum, f"Invalid limit {field}")


# Python bindings discard the prefix and newer SQLite releases omit it from
# EXPLAIN's Variable opcode. Ignore comments and quoted SQL before checking.
_NON_CODE = re.compile(r"""--[^\n]*|/\*.*?(?:\*/|$)|'(?:''|[^'])*'|"(?:""|[^"])*"|`(?:``|[^`])*`|\[[^\]]*\]""", re.S)


_CALL_TOKENS = re.compile(_NON_CODE.pattern + r"|\w+|[^\s]", re.S)
_CALCULATIONS = {}


def register_calculation(key, calculation):
    """A trusted host may supply an equivalent pure implementation for native fixtures."""
    require(callable(calculation) and name(key) not in _CALCULATIONS, f"Invalid or duplicate calculation {key}")
    _CALCULATIONS[key] = calculation


def unregister_calculation(key):
    return _CALCULATIONS.pop(key, None) is not None


def configure_functions(db, profile, spec, parts, *, executing=False, clock_us=0):
    """Validate referenced providers before EXPLAIN and scope callbacks to this contract."""
    require(type(clock_us) is int and 0 <= clock_us <= 2**63 - 1, "Invalid world clock")
    keys = profile.get("calculations", [])
    require(isinstance(keys, list) and len({name(k) for k in keys}) == len(keys), "Invalid profile calculations")
    declared = spec.get("calculations", [])
    require(isinstance(declared, list) and len({name(k) for k in declared}) == len(declared) <= 128,
            "Invalid contract calculations")
    allowed = set(declared)
    for sql in parts:
        if "esql_call" not in sql.lower():
            continue
        tokens = [t for t in _CALL_TOKENS.findall(sql) if not t.startswith(("--", "/*"))]
        for i, token in enumerate(tokens[:-2]):
            if token.lower().strip('"\x60[]') != "esql_call" or tokens[i + 1] != "(":
                continue
            first = tokens[i + 2]
            if first.startswith("'") and tokens[i + 3:i + 4] == [","]:
                key = name(first[1:-1])
                require(not declared or key in declared, f"Unexpected calculation ID {key}")
                allowed.add(key)
            else:
                require(declared, "Dynamic esql_call requires a calculations list")
    for key in allowed:
        require(key in keys, f"Unregistered calculation {key} in {spec['id']}")
        if executing:
            require(key in _CALCULATIONS, f"Missing fixture calculation {key}")

    def invoke(key, known, given):
        require(key in allowed and key in _CALCULATIONS, "Unknown calculation")
        require(all(type(v) is str and "\0" not in v and len(v.encode()) <= 1024**2 for v in (known, given)),
                "Invalid calculation arguments")
        out = _CALCULATIONS[key](known, given)
        require(out is None or type(out) is int or (type(out) is float and math.isfinite(out))
                or (type(out) is str and "\0" not in out), "Invalid calculation result")
        return out

    db.create_function("esql_call", 3, invoke, deterministic=True)
    db.create_function("esql_now", 0, lambda: float(clock_us) / 1000000.0)
    db.create_function("esql_now_us", 0, lambda: clock_us)


def contracts(db, files, folder, profile, checks, usage):
    from esql_query import budget, checked_default, measure
    write = folder == "commands"
    for path in sorted(files):
        if not path.startswith(folder + "/") or not path.endswith(".sql"):
            continue
        spec = parse(files[path[:-4] + ".contract.json"])
        require(spec["id"] == name(Path(path).stem) and type(spec["version"]) is int and spec["version"] >= 1 and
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
            require("pin" not in pin or pin["pin"] in ("localized", "json") and pin["type"].removesuffix("?") == "text",
                    f"Only a text pin can be localized or json in {path}")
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
        require(len(parts) <= profile.get("budgets", {}).get("max_statements", 32) and len(files[path].encode()) <= 65536, f"Contract SQL too large for {path}")
        bounds = budget(spec, profile)
        if write:
            expected = spec["expect_rows"]
            def valid_count(n):
                if isinstance(n, dict) and set(n) == {"min"}:
                    n = n["min"]
                return type(n) is int and 0 <= n < 2**31
            require(isinstance(expected, list) and len(parts) == len(expected) and all(map(valid_count, expected)),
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
        configure_functions(db, profile, spec, parts)
        guard(db, "command" if write else "query", json_usage=json_usage, used=usage.setdefault(path, set()))
        db.text_factory = lambda raw: raw.decode("utf-8", "replace")  # EXPLAIN shows a BLOB literal as raw bytes.
        try:
            for index, part in enumerate(parts):
                require(not re.search(r"[@?]|(?<![\w$])\$", _NON_CODE.sub(" ", part)), f"Use :name parameters in {path}")
                code = labelled(path, db.execute, "EXPLAIN " + part, values).fetchall()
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


# usage names the tables that each view, query, command and check reads or writes. views names the file of each view.
# world is the part of the schema that belongs to the world.
Build = namedtuple("Build", "state catalog world image ddl bundle usage views")


def labelled(path, call, *args):
    """SQLite names neither the file nor the statement."""
    try:
        return call(*args)
    except sqlite3.Error as exc:
        raise type(exc)(f"{path}: {exc}") from exc


def parents_first(db, tables):
    """A world can check its foreign keys on every single insert."""
    result = []

    def visit(table, path):
        if table in result or table in path or table not in tables:
            return
        for parent, in db.execute('SELECT DISTINCT "table" FROM pragma_foreign_key_list(?) ORDER BY 1', (table,)).fetchall():
            visit(parent, path + (table,))
        result.append(table)

    for table in sorted(tables):
        visit(table, ())
    return result


def work_image(built):
    """The working file holds both databases, so another SQLite tool sees every starting row."""
    world = {t: info for t, info in built.state["tables"].items() if info.get("storage") == "world"}
    if not world:
        return built.image
    with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        db.deserialize(built.image)
        db.execute("BEGIN")
        for kind in ("table", "index", "view", "trigger"):
            for item, title, _, sql in built.world:
                if item == kind:
                    try:
                        db.execute(sql)
                    except sqlite3.OperationalError as exc:
                        raise ValueError(f"The catalog and the world cannot share one working file. {exc}. Rename {title}") from exc
            if kind == "table":
                for table, info in world.items():
                    columns = ",".join(map(quote, info["columns"]))
                    db.executemany(f"INSERT INTO {quote(table)} ({columns}) VALUES ({','.join('?' * len(info['columns']))})",
                                   [[decode(v) for v in row] for row in info["rows"]])
        db.execute("COMMIT")
        return db.serialize()


def compile_tree(files, checks=None, bundle=None):
    """The shipped catalog. Its state leaves out the world, whose starting rows are in the returned script only."""
    built = build(files, checks)
    if bundle is not None:
        bundle.update(built.bundle)
    return built.catalog, built.image, built.ddl


def check_migrations(files):
    migrations = [path for path in files if path.startswith("migrations/")]
    for path in migrations:
        require(re.fullmatch(r"migrations/\d{4}_[a-z][a-z0-9_]{0,63}\.sql", path), f"Name a migration like 0002_add_column.sql, not {path}")
        require(list(statements(files[path])), f"Missing SQL for {path}")
    require(len({path[:15] for path in migrations}) == len(migrations), "Two migrations have the same number")
    return migrations


def build(files, checks=None):
    """Both databases in one state. A world table says storage, and seeded if only a handwritten script fills it."""
    from esql_checks import check_facts
    usage, owner_of = {}, {}
    profile = parse(files["profile.json"])
    name(profile["id"])
    require(type(profile["format"]) is int and profile["format"] == 1, "Unsupported profile format")
    databases = profile["databases"]
    budgets = profile.get("budgets", {})
    require(type(budgets) is dict, "Expected an object for budgets")
    for field, cap in (("queue_depth", 65536), ("image_mb", 1024), ("max_rows", 1000000),
                       ("max_result_bytes", 256 * 1024**2), ("read_steps", 2**31 - 1),
                       ("max_statements", 256), ("command_steps", 2**31 - 1), ("read_timeout_ms", 2**31 - 1), ("resident_mb", 1024)):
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
    require(len(identities) <= 1024, "Runtime bundles support at most 1024 contracts")
    expected.update(f"rows/{t}.rows.sql" for t in catalog["tables"] if f"rows/{t}.rows.sql" in files)
    expected.update(f"seeds/{t}.rows.sql" for t in world["tables"] if f"seeds/{t}.rows.sql" in files)
    for table in names:
        expected.update({f"columns/{table}.json", f"policies/{table}.policy.json"} & set(files))
    expected.update(set(files) & {"seeds/world.sql", "seeds/benchmark.sql"})
    expected.update(check_migrations(files))
    require(expected == set(files), f"Missing or unowned files {sorted(expected ^ set(files))}")

    with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        for table in sorted(catalog["tables"]):
            labelled(f"schema/{table}", apply_script, db, schemas[table], "schema")
            require(db.execute("SELECT 1 FROM sqlite_schema WHERE type='table' AND name=?", (table,)).fetchone(),
                    f"Incorrect schema owner {table}")
        for table in sorted(catalog["tables"]):
            labelled(f"rows/{table}.rows.sql", apply_script, db, files.get(f"rows/{table}.rows.sql", ""), "rows", table)
        for path in sorted(files):
            if path.startswith("views/"):
                labelled(path, apply_script, db, files[path], "schema")
                for view, in db.execute("SELECT name FROM sqlite_schema WHERE type='view'"):
                    owner_of.setdefault(view, path)
        for path in sorted(files):
            if path.startswith("scripts/"):
                labelled(path, apply_script, db, files[path], "script", None, usage.setdefault(path, set()))
        for view, in db.execute("SELECT name FROM sqlite_schema WHERE type='view'").fetchall():
            path = owner_of.get(view, view)
            guard(db, "read", used=usage.setdefault(path, set()))
            try:
                labelled(path, db.execute, "SELECT * FROM " + quote(view) + " LIMIT 0")
            finally:
                db.set_authorizer(None)
        validate(db)
        shipped = snapshot(db)
        require(set(shipped["tables"]) == set(catalog["tables"]), "Undeclared catalog table")
        image = db.serialize()
        require(len(image) <= budgets.get("image_mb", 64) * 1024**2, "Catalog exceeds its image budget")

    with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        db.execute("ATTACH ':memory:' AS catalog")
        db.deserialize(image, name="catalog")
        ddl = "".join(labelled(f"schema/{t}", apply_script, db, schemas[t], "schema") for t in sorted(world["tables"]))
        require(set(snapshot(db)["tables"]) == set(world["tables"]), "Undeclared world table")
        seed = labelled("seeds/world.sql", apply_script, db, files.get("seeds/world.sql", ""), "script", None,
                        usage.setdefault("seeds/world.sql", set()))
        order = parents_first(db, world["tables"])
        for table in order:
            path = f"seeds/{table}.rows.sql"
            if path in files:
                require(not db.execute("SELECT 1 FROM " + quote(table) + " LIMIT 1").fetchone(),
                        f"{table} has rows from seeds/world.sql. Keep them there or in {path}, not in both")
                labelled(path, apply_script, db, files[path], "rows", table)
        validate(db)
        start = snapshot(db)
        for table in order:
            info = start["tables"][table]
            info["storage"] = "world"
            path = f"seeds/{table}.rows.sql"
            if path in files:
                require(info["keys"], f"{table} needs a primary key for the rows in {path}")
                # The runtime runs the seed again after an upgrade. Rows that a player already has must stay.
                seed += inserts(table, info, " ON CONFLICT DO NOTHING")
            elif info["rows"]:
                info["seeded"] = True
        outputs = {"World.sql": (ddl or "\n").encode(), "seed.sql": seed.strip().encode()}
        ddl += seed
        state = dict(schema=sorted(shipped["schema"] + start["schema"], key=lambda row: row[:2]),
                     tables={**shipped["tables"], **start["tables"]})
        check_facts(files, state)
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
            labelled("seeds/benchmark.sql", apply_script, db, files["seeds/benchmark.sql"], "fixture", None,
                     usage.setdefault("seeds/benchmark.sql", set()))
            validate(db)
        validate_sizes(db, profile)
        for folder in ("queries", "commands"):
            contracts(db, files, folder, profile, checks, usage)
        db.execute("ROLLBACK TO benchmark")
        db.execute("RELEASE benchmark")
        for path in files:
            if path.startswith("checks/"):
                guard(db, "read", used=usage.setdefault(path, set()))
                try:
                    require(labelled(path, db.execute, files[path]).fetchone() is None, f"Failed check {path}")
                finally:
                    db.set_authorizer(None)
    return Build(state, shipped, start["schema"], image, ddl, outputs, usage, owner_of)
