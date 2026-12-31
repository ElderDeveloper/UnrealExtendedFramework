"""Any SQLite file, opened, edited and saved without a project.

The opened file is only read. Its private copy is version 0 in a session folder, and every edit writes a further version, so undo
is a change of the number and a read never meets an edit. Only save touches the original."""
from contextlib import closing, nullcontext, suppress
from decimal import Decimal
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import sqlite3
import time
import uuid

from esql_json import document
from esql_file_schema import plan
from esql_later import Later
from esql_publish import lock_file, patiently, private_folder
from esql_source import decode, quote, require, statements

SIDECARS = ("-wal", "-shm", "-journal")
MAGIC = b"SQLite format 3\0"
SHOWN = 262144  # Longer texts stay out of a page. The cell inspector reads them.
FULL_CHECK = 32 * 1024**2  # An integrity check of 180 MiB takes 12 seconds, a quick one half a second.
BACKUPS = 10
NOT_NAMED = re.compile(r"^(?:[\s;]|--[^\n]*(?:\n|$)|/\*[\s\S]*?\*/)+")
WRITES = "INSERT UPDATE DELETE REPLACE ALTER CREATE DROP".split()


def version_path(work, number):
    require(type(number) is int and number >= 0, "Unknown version")
    return work / f"{number}.db"


def connect(path, later, write=False):
    """A version never changes after it was written, so a reader needs no locks."""
    db = sqlite3.connect(path.as_uri() + ("?mode=rw" if write else "?mode=ro&immutable=1"), uri=True, isolation_level=None,
                         check_same_thread=False, timeout=0)
    db.text_factory = lambda data: data.decode("utf-8", "replace")
    db.execute("PRAGMA trusted_schema=OFF")
    if not write:
        db.execute("PRAGMA query_only=ON")
    later.db = db
    require(not later.cancelled, "Cancelled")
    return db


class Work(Later):
    """Cancelling also stops the parts that are not SQL, at the next call of stop."""

    def stop(self):
        require(not self.cancelled, "Cancelled")


def one(db, sql, *args):
    row = db.execute(sql, args).fetchone()
    return row[0] if row else None


# ---- What is in the file ----

def affinity(declared):
    text = declared.upper()
    if "INT" in text:
        return "INTEGER"
    if re.search("CHAR|CLOB|TEXT", text):
        return "TEXT"
    if not text or "BLOB" in text:
        return "BLOB"
    return "REAL" if re.search("REAL|FLOA|DOUB", text) else "NUMERIC"


def json_hint(column, declared, sql):
    if declared.strip().upper() == "JSON":
        return "Declared JSON"
    if re.search(r'json_valid\s*\(\s*["`\[]?' + re.escape(column) + r'["`\]]?\s*[,)]', sql, re.I):
        return "json_valid constraint"
    return "Column name" if re.search("(?:^|_)json$", column, re.I) else ""


def relation(db, objects, title, kind, without_rowid, strict, counted=True):
    sql = objects.get((kind, title), "")
    columns = []
    for column, declared, required, default, place, hidden in db.execute(
            'SELECT name,type,"notnull",dflt_value,pk,hidden FROM pragma_table_xinfo(?,\'main\') ORDER BY cid', (title,)).fetchall():
        if hidden == 1:
            continue
        storage, hint = affinity(declared or ""), json_hint(column, declared or "", sql)
        flag = re.fullmatch("BOOL(EAN)?", declared or "", re.I) or storage == "INTEGER" and re.search(
            r'CHECK\s*\(\s*["`\[]?' + re.escape(column) + r'["`\]]?\s+IN\s*\(\s*0\s*,\s*1\s*\)\s*\)', sql, re.I)
        columns.append(dict(name=column, declared=declared or "", affinity=storage, type="JSON" if hint else "BOOLEAN" if flag else storage,
                            hint=hint, key=place, required=bool(required), default=default, hidden=hidden))
    keys = [c["name"] for c in sorted((c for c in columns if c["key"]), key=lambda c: c["key"])]
    links = [dict(zip(("id", "seq", "target", "from", "to", "update", "delete"), row)) for row in db.execute(
        'SELECT id,seq,"table","from","to",on_update,on_delete FROM pragma_foreign_key_list(?,\'main\') ORDER BY id,seq', (title,))]
    indexes = []
    for index, unique, origin, partial in db.execute('SELECT name,"unique",origin,partial FROM pragma_index_list(?,\'main\')', (title,)).fetchall():
        parts = db.execute("SELECT name,desc,coll FROM pragma_index_xinfo(?,'main') WHERE key=1 ORDER BY seqno", (index,))
        indexes.append(dict(name=index, unique=bool(unique), origin=origin, partial=bool(partial), sql=objects.get(("index", index), ""),
                            columns=[dict(name=c, desc=bool(d), collation=k) for c, d, k in parts]))
    count, problem = None, "Views have no declared primary key." if kind == "view" else "" if keys else "No declared primary key."
    if kind == "table" and counted:
        count = one(db, f"SELECT count(*) FROM main.{quote(title)}")
        loose = [c["name"] for c in columns if c["key"] and not c["required"]]
        if loose and one(db, f"SELECT 1 FROM main.{quote(title)} WHERE {' OR '.join(quote(k) + ' IS NULL' for k in keys)} LIMIT 1"):
            problem = "The primary key contains NULL."
    taken = {c["name"].lower() for c in columns}
    rowid = next((k for k in ("_rowid_", "rowid", "oid") if k not in taken), "") if kind == "table" and not without_rowid else ""
    alias = len(keys) == 1 and not without_rowid and not any(i["origin"] == "pk" for i in indexes) and next(
        (c["name"] for c in columns if c["key"] and c["declared"].lower() == "integer"), "") or ""
    return dict(name=title, kind=kind, sql=sql, without_rowid=bool(without_rowid), strict=bool(strict), columns=columns, keys=keys, links=links,
                indexes=indexes, count=count, key_problem=problem, rowid=rowid, alias=alias)


def catalog(db):
    listed = db.execute("SELECT name,type,wr,strict FROM pragma_table_list WHERE schema='main' AND name NOT GLOB 'sqlite_*' "
                        "ORDER BY type,name COLLATE NOCASE").fetchall()
    require(len(listed) <= 1500, "This editor supports up to 1,500 relations.")
    rows = db.execute("SELECT type,name,tbl_name,sql FROM main.sqlite_schema WHERE sql IS NOT NULL AND name NOT GLOB 'sqlite_*'").fetchall()
    objects, relations, skipped = {(kind, title): sql for kind, title, _, sql in rows}, [], 0
    broken = broken_views(db)  # A view on a missing table cannot be read. The rest of the file can.
    for title, kind, without_rowid, strict in listed:
        skipped += kind not in ("table", "view") or not title
        if kind in ("table", "view") and title and title not in broken:
            relations.append(relation(db, objects, title, kind, without_rowid, strict))
            relations[-1]["triggers"] = [dict(name=n, sql=sql) for k, n, table, sql in rows if k == "trigger" and table == title]
    # What a foreign key can refer to: the only key column, or a column with a unique index of its own.
    targets = [[r["name"], c["name"]] for r in relations if r["kind"] == "table" for c in r["columns"] if r["keys"] == [c["name"]] or any(
        i["unique"] and not i["partial"] and [k["name"] for k in i["columns"]] == [c["name"]] for i in r["indexes"])]
    return dict(relations=relations, targets=targets, skipped=skipped, broken=broken, revision=one(db, "PRAGMA main.user_version"),
                encoding=one(db, "PRAGMA main.encoding"), application=one(db, "PRAGMA main.application_id"),
                sqlite=sqlite3.sqlite_version)


def find(db, title):
    """The relation with exactly this name, without counting its rows."""
    row = db.execute("SELECT name,type,wr,strict FROM pragma_table_list WHERE schema='main' AND name=?", (title,)).fetchone()
    require(row and row[1] in ("table", "view"), f"{title} is no longer in this database.")
    objects = {(kind, n): sql for kind, n, sql in db.execute("SELECT type,name,sql FROM main.sqlite_schema WHERE sql IS NOT NULL")}
    columns = [r[0] for r in db.execute("SELECT name FROM pragma_table_xinfo(?,'main') WHERE hidden<>1 ORDER BY cid", (title,))]
    return row, objects, columns


# ---- Rows ----

def number(value):
    """A real number as the page writes it, without a needless fraction."""
    if not math.isfinite(value):
        return "NaN" if math.isnan(value) else "Infinity" if value > 0 else "-Infinity"
    if value == 0:
        return "0"
    sign, digits, power = Decimal(repr(value)).normalize().as_tuple()
    digits, place = "".join(map(str, digits)), len(digits) + power
    if len(digits) <= place <= 21:
        text = digits.ljust(place, "0")
    elif 0 < place <= 21:
        text = digits[:place] + "." + digits[place:]
    elif -6 < place <= 0:
        text = "0." + "0" * -place + digits
    else:
        text = digits[0] + ("." + digits[1:] if len(digits) > 1 else "") + "e" + ("+" if place > 0 else "-") + str(abs(place - 1))
    return ("-" if sign else "") + text


def summary(value):
    if not isinstance(value, (dict, list)):
        return json.dumps(value, ensure_ascii=False)[:48]
    return f"{len(value)} {'key' if isinstance(value, dict) else 'item'}{'' if len(value) == 1 else 's'}"


def words(value):
    return value if isinstance(value, str) else number(value) if isinstance(value, float) else str(value)


def selection(req, title, info, columns):
    """The rows that the user has filtered and sorted, for a page and for one value of it."""
    names, rowid = list(map(quote, columns)), quote(info["rowid"]) if info["rowid"] else ""
    source, args, search, sort = f" FROM main.{quote(title)}", [], req.get("search", ""), req.get("sort", "")
    if search:
        source += " WHERE " + " OR ".join(f"(typeof({k})!='blob' AND instr(lower(CAST({k} AS TEXT)),lower(?1))>0)" for k in names)
        args = [search]
    require(not sort or sort in columns, f"{sort} is no longer in {title}.")
    order = ([quote(sort) + (" ASC" if req.get("ascending", True) else " DESC")] if sort else []) + [quote(k) for k in info["keys"]] + ([rowid] if rowid else [])
    return source, args, " ORDER BY " + ", ".join(order) if order else ""


def page(work, req, later):
    """Some rows of a table or view. Cells that a page cannot hold are named in omitted and say why instead."""
    with closing(connect(version_path(work, req["version"]), later)) as db:
        (title, kind, without_rowid, _), objects, columns = find(db, req["table"])
        require(len(columns) <= 800, "This table exceeds the 800-column grid limit. Select specific columns in Queries.")
        info = relation_keys(db, title, kind, without_rowid, columns)
        names, rowid = list(map(quote, columns)), quote(info["rowid"]) if info["rowid"] else ""
        limit = req["limit"]
        require(type(limit) is int and 0 < limit <= 500, "Choose up to 500 rows per page.")
        source, args, ordered = selection(req, title, info, columns)
        count = db.execute("SELECT COUNT(*)" + source, args).fetchone()[0]
        start, selected = max(0, req.get("offset", 0)), -1
        if start >= count:
            start = max(0, (count - 1) // limit * limit)
        focus = req.get("focus") or {}
        match = [rowid] if "rowid" in focus and rowid else [quote(k) for k in focus.get("columns", [])]
        if match and ordered:
            sought = [int(focus["rowid"])] if "rowid" in focus and rowid else [decode(c) for c in focus["cells"]]
            ranked = f"SELECT ROW_NUMBER() OVER({ordered.strip()}) - 1 AS pos, " + ", ".join(f"{k} AS k{i}" for i, k in enumerate(match)) + source
            place = db.execute(f"SELECT pos FROM ({ranked}) WHERE " + " AND ".join(f"k{i} IS ?{i + 2}" for i in range(len(match))) + " LIMIT 1",
                               [req.get("search", ""), *sought]).fetchone()
            if place:
                start = place[0] // limit * limit
                selected = place[0] - start
        shown = ", ".join(f"CASE WHEN typeof({k})='blob' THEN length({k}) WHEN typeof({k})='text' AND (length(CAST({k} AS BLOB))>{SHOWN} "
                          f"OR instr({k},char(0))>0) THEN NULL ELSE {k} END" for k in names)
        sql = f"SELECT {shown}, {', '.join(f'typeof({k})' for k in names)}{', ' + rowid if rowid else ''}{source}{ordered} LIMIT {limit} OFFSET {start}"
        rows, size, wanted = [], 0, set(req.get("json", []))
        found = {}
        for raw in db.execute(sql, args):
            later.stop()
            row = one_row(raw, columns, info, wanted, found)
            size += sum(len(v) for v in row["values"] if v)
            require(size <= 8000000, "Page exceeds the text limit. Choose a smaller page size or query specific fields.")
            rows.append(row)
    # A column without a hint counts as JSON as soon as one object or array was seen in it.
    structured = {c: s for c, s in found.items() if c in wanted or s["containers"]}
    for row in rows:
        row["json"] = {str(i): text for i, text in row["json"].items() if columns[i] in structured}
    return dict(table=title, columns=columns, rows=rows, count=count, start=start, selected=selected, structured=structured)


def relation_keys(db, title, kind, without_rowid, columns):
    fields = db.execute("SELECT name,pk FROM pragma_table_xinfo(?,'main') WHERE pk>0 ORDER BY pk", (title,)).fetchall()
    taken = {c.lower() for c in columns}
    rowid = next((k for k in ("_rowid_", "rowid", "oid") if k not in taken), "") if kind == "table" and not without_rowid else ""
    return dict(keys=[f[0] for f in fields], rowid=rowid, table=kind == "table")


def one_row(raw, columns, info, wanted, found):
    n = len(columns)
    values, types, omitted, trees = [], list(raw[n:2 * n]), [], {}
    for i, value in enumerate(raw[:n]):
        kind, column = types[i], columns[i]
        if kind == "blob":
            omitted.append(i)
            value = f"BLOB · {value} bytes"
        elif value is None and kind != "null":
            omitted.append(i)
            value = "Large or binary text"
        elif value is not None:
            if kind == "real" and not math.isfinite(value):
                omitted.append(i)
            value = words(value)
        values.append(value)
        if kind == "null" or i in omitted and kind != "text":
            continue
        stats = found.setdefault(column, dict(containers=0, blank=0, broken=0))
        if kind != "text":
            stats["broken"] += 1
        elif i not in omitted and not value.strip():
            stats["blank"] += 1
        elif i not in omitted and (column in wanted or value.lstrip()[:1] in ("{", "[")):
            try:
                tree = document(value)
                stats["containers"] += isinstance(tree, (dict, list))
                trees[i] = summary(tree)
            except ValueError:
                stats["broken"] += 1
    return dict(values=values, types=types, omitted=omitted, json=trees, identity=identity(raw, columns, info, types, omitted))


def identity(raw, columns, info, types, omitted):
    """What names this row in an edit. Null for a view and for a row without a usable key."""
    if not info["table"]:
        return None
    places = [columns.index(k) for k in info["keys"]]
    if places and all(types[i] != "null" and i not in omitted for i in places):
        return dict(columns=info["keys"], cells=[dict(type=types[i], value=str(raw[i])) for i in places])
    return dict(rowid=str(raw[2 * len(columns)])) if info["rowid"] else None


def where(item, table_info):
    if "rowid" in item:
        require(table_info["rowid"], "This row has no usable key or rowid.")
        return f"{quote(table_info['rowid'])}=?", [int(item["rowid"])]
    return " AND ".join(quote(k) + " IS ?" for k in item["columns"]), [decode(c) for c in item["cells"]]


def cell(work, req, later):
    """One whole value for the inspector: its text, and its bytes as the file holds them."""
    limit = 1024**2
    with closing(connect(version_path(work, req["version"]), later)) as db:
        (title, kind, without_rowid, _), _, columns = find(db, req["table"])
        require(req["column"] in columns, f"{req['column']} is no longer in {title}.")
        info, k = relation_keys(db, title, kind, without_rowid, columns), quote(req["column"])
        read = f"SELECT typeof({k}), length(CAST({k} AS BLOB)), substr(CAST({k} AS BLOB),1,{limit}), CASE WHEN typeof({k})='blob' THEN NULL ELSE {k} END"
        if req.get("identity"):
            condition, args = where(req["identity"], info)
            row = db.execute(f"{read} FROM main.{quote(title)} WHERE {condition}", args).fetchone()
        else:  # A row of a view has nothing but its place in the list that is shown.
            source, args, ordered = selection(req, title, info, columns)
            row = db.execute(f"{read}{source}{ordered} LIMIT 1 OFFSET {int(req['place'])}", args).fetchone()
        require(row, "This row is no longer in the table.")
        kind, size, data, value = row
        encoding = one(db, "PRAGMA main.encoding")
    text = None if kind in ("null", "blob") else words(value)
    if text is not None:
        text = text[:limit]
    return dict(type=kind, size=size or 0, text=text, hex=(data or b"")[:65536].hex(), encoding=encoding,
                cut=(size or 0) > limit, hex_cut=(size or 0) > 65536)


def lookup(work, req, later):
    """Keys of the table that a foreign key refers to."""
    with closing(connect(version_path(work, req["version"]), later)) as db:
        target = one(db, "SELECT name FROM pragma_table_list WHERE schema='main' AND type='table' AND lower(name)=lower(?)", req["target"])
        column = req.get("column") or target and one(db, "SELECT name FROM pragma_table_xinfo(?,'main') WHERE pk=1", target)
        require(target and column, "Referenced key unavailable.")
        k = quote(column)
        text = f"CAST({k} AS TEXT)"
        rows = db.execute(f"SELECT {k},typeof({k}) FROM main.{quote(target)} WHERE {k} IS NOT NULL AND typeof({k})<>'blob' AND instr({text},char(0))=0 "
                          f"AND instr({text},char(13))=0 AND instr(lower({text}),lower(?))>0 ORDER BY 1 LIMIT 100", (req.get("search", ""),)).fetchall()
    return dict(target=target, column=column, keys=[words(v) for v, _ in rows])


def scan(work, req, later):
    """Every kind of value at every path of the JSON texts, over the whole relation."""
    known, keys, inferred, size, characters, invalid, checked = set(req.get("json", [])), {}, {}, 0, 0, 0, 0
    with closing(connect(version_path(work, req["version"]), later)) as db:
        _, _, columns = find(db, req["table"])
        require(len(columns) <= 800, "Select specific columns in Queries for relations with more than 800 columns.")
        shown = ",".join(f"CASE WHEN typeof({k})='text' AND instr({k},char(0))=0 THEN {k} END" for k in map(quote, columns))
        for row in db.execute(f"SELECT {shown} FROM main.{quote(req['table'])}"):
            checked += 1
            require(checked <= 250000, "Scan exceeds 250,000 rows. Review paths on individual pages.")
            later.stop()
            for column, value in zip(columns, row):
                if value is None or column not in known and value.lstrip()[:1] not in ("{", "["):
                    continue
                size += len(value)
                require(size <= 32000000, "Scan exceeds 32 million characters. Review paths on individual pages.")
                try:
                    tree = document(value)
                except ValueError:
                    invalid += column in known
                    continue
                if column not in known and not isinstance(tree, (dict, list)):
                    continue
                inferred[column] = True
                for path, kind in leaves(tree):
                    key = json.dumps([column, path, kind], ensure_ascii=False, separators=(",", ":"))
                    if key not in keys:
                        keys[key] = True
                        characters += len(key)
                require(len(keys) <= 1500 and characters <= 500000, "Too many distinct paths for one scan. Review paths on individual pages.")
    return dict(checked=checked, invalid=invalid, inferred=list(inferred), keys=list(keys))


def leaves(tree):
    pending = [(tree, [])]
    while pending:
        value, path = pending.pop()
        if isinstance(value, dict):
            pending.extend((child, [*path, name]) for name, child in reversed(value.items()))
        elif isinstance(value, list):
            pending.extend((child, [*path, None]) for child in reversed(value))
        else:
            yield path, "null" if value is None else "boolean" if isinstance(value, bool) else "string" if isinstance(value, str) else "number"


def check(work, req, later):
    with closing(connect(version_path(work, req["version"]), later)) as db:
        return dict(checks=[row[0] for row in db.execute("PRAGMA main.quick_check(10)")],
                    issues=[[None if v is None else str(v) for v in row] for row in db.execute("SELECT * FROM pragma_foreign_key_check LIMIT 11")])


# ---- Edits ----

def problems(db, small):
    """What SQLite finds wrong. A fault that the file had before is no reason to refuse an edit."""
    wrong = {f"Foreign key violation in {t} referencing {parent}." for t, _, parent, _ in db.execute("SELECT DISTINCT \"table\",0,parent,0 FROM pragma_foreign_key_check")}
    count = one(db, "SELECT count(*) FROM pragma_foreign_key_check") if wrong else 0
    checks = {row[0] for row in db.execute(f"PRAGMA main.{'integrity' if small else 'quick'}_check(100)")} - {"ok"}
    return wrong, count, {f"SQLite integrity check failed. {text}" for text in checks}


def verify(db, before, later):
    small = one(db, "PRAGMA main.page_count") * one(db, "PRAGMA main.page_size") <= FULL_CHECK
    links, count, damage = problems(db, small)
    if links or damage:
        with closing(connect(before, later)) as old:
            old_links, old_count, old_damage = problems(old, small)
        later.db = db
        new = sorted(links - old_links) or count > old_count and sorted(links) or sorted(damage - old_damage)
        require(not new, new and new[0])
    broken = broken_views(db)
    if broken:
        with closing(connect(before, later)) as old:
            known = broken_views(old)
        later.db = db
        new = sorted(broken.keys() - known.keys())
        require(not new, new and f"View {new[0]} · {broken[new[0]]}")


def broken_views(db):
    found = {}
    for view, in db.execute("SELECT name FROM main.sqlite_schema WHERE type='view'").fetchall():
        try:
            db.execute(f"SELECT * FROM {quote(view)} LIMIT 0").close()
        except sqlite3.OperationalError as exc:
            found[view] = str(exc)
    return found


def single(db, sql, args=(), limit=1):
    """Run statements that write. The caller owns the transaction."""
    require("\0" not in sql, "SQL contains a NUL character.")
    count, operation, parts = 0, "", list(statements(sql))
    if parts and not sql.endswith(parts[-1]):
        parts[-1] = parts[-1].removesuffix("\n;")  # Added for a text without an end. SQLite would keep the line feed in its schema.
    for part in parts:
        text = NOT_NAMED.sub("", part)
        if not text:
            continue
        operation = re.match("[a-z]*", text, re.I)[0].upper()
        reads = "Apply CREATE, ALTER, DROP, INSERT, UPDATE or DELETE statements without RETURNING. Use Queries for SELECT."
        require((operation in WRITES or operation == "WITH") and not re.match(r"CREATE\s+(TEMP(ORARY)?|VIRTUAL)\b", text, re.I), reads)
        count += 1
        require(count <= limit, "Too many statements in this operation.")
        with closing(db.execute(part, args)) as cursor:  # An open cursor would keep the file of a refused edit open.
            require(operation != "WITH" or cursor.description is None, reads)
            require(operation not in WRITES[:4] or cursor.description is None, "Remove RETURNING from the edit statement.")
            cursor.fetchall()  # ALTER TABLE can return columns of its own checks.
    require(count, "Enter a SQL statement.")
    return operation


def copy_version(source, target, later):
    with source.open("rb") as old, target.open("xb") as new:
        while data := old.read(4 * 1024**2):
            later.stop()
            new.write(data)


def edit(work, req, later):
    """Write the next version. On any error it is deleted again, and the shown version was never touched."""
    before, after, extra = version_path(work, req["version"]), version_path(work, req["to"]), {}
    require(before != after, "An edit needs a version of its own.")
    keep = {version_path(work, n).name for n in req["keep"]} | {before.name}
    for old in work.glob("*.db"):
        if old.name not in keep:
            patiently(old.unlink)
    try:
        copy_version(before, after, later)
        with closing(connect(after, later, True)) as db:
            require(one(db, "PRAGMA main.journal_mode=DELETE") == "delete", "Could not create a standalone database.")
            db.execute("PRAGMA synchronous=OFF")  # A crash loses the session, not the original.
            plan = req.get("plan") or {}
            db.execute(f"PRAGMA foreign_keys={'OFF' if plan.get('rebuild') else 'ON'}")
            db.execute("BEGIN IMMEDIATE")
            if req.get("row"):
                extra = edit_row(db, req["row"])
            elif plan.get("rebuild"):
                rebuild(db, plan)
            elif plan:
                single(db, plan["sql"])
            else:
                single(db, req["sql"], limit=100)
            require(not one(db, "SELECT COUNT(*) FROM temp.sqlite_schema WHERE name NOT GLOB 'sqlite_*'"), "Temporary objects cannot be saved in the database.")
            db.execute("COMMIT")
        with closing(connect(after, later)) as db:
            verify(db, before, later)
            return dict(catalog(db), size=after.stat().st_size, **extra)
    except BaseException:
        for suffix in ("", *SIDECARS):
            with suppress(OSError):
                patiently(Path(str(after) + suffix).unlink)
        raise


def typed(kind, text):
    """The typed text of one field as the value to store."""
    require("\0" not in text, "Embedded zero bytes require a BLOB.")
    if kind == "INTEGER":
        require(re.fullmatch(r"\s*[+-]?[0-9]+\s*", text) and -2**63 <= int(text) < 2**63, "Enter a signed 64-bit integer.")
        return int(text)
    if kind == "JSON":
        document(text)
        return text
    if kind == "BLOB":
        require(re.fullmatch("([0-9A-Fa-f]{2})*", text), "Use pairs of hex digits.")
        return bytes.fromhex(text)
    if kind == "BOOLEAN":
        value = {"true": "1", "false": "0"}.get(text.strip().lower(), text.strip())
        require(value in ("0", "1"), "Enter 0 or 1.")
        return int(value)
    if kind == "REAL":
        try:
            value = float(text) if "_" not in text else math.nan
        except ValueError:
            value = math.nan
        require(math.isfinite(value), "Enter a valid number.")
        # The column decides how it is stored. One without a type keeps a small whole number as INTEGER, as the page does.
        return int(value) if value.is_integer() and -2**31 <= value < 2**31 else value
    return text


def edit_row(db, req):
    """Insert, change, copy or delete exactly one row. set holds {column: {kind, text}} or {column: null} for the fields the user filled."""
    (title, kind, without_rowid, _), _, columns = find(db, req["table"])
    require(kind == "table", "A view shows the rows of its tables.")
    info, target, mode = relation_keys(db, title, kind, without_rowid, columns), "main." + quote(title), req["mode"]
    condition, args = where(req["identity"], info) if mode != "insert" else ("", [])
    if mode == "delete":
        expect_one(db.execute(f"DELETE FROM {target} WHERE {condition}", args).rowcount)
        return {}
    given = {}
    for column, value in req["set"].items():
        require(column in columns, f"{column} is no longer in {title}.")
        try:
            given[column] = None if value is None else typed(value["kind"], value["text"])
        except ValueError as exc:
            raise ValueError(f"{column} · {exc}") from exc
    ordered = [c for c in columns if c in given]
    stored = [k for k in [*info["keys"], *([info["rowid"]] if info["rowid"] else [])]]
    back = " RETURNING " + ", ".join(f"{quote(k)}, typeof({quote(k)})" for k in stored)
    if mode == "edit":
        require(ordered, "Nothing was changed.")
        sql = f"UPDATE OR ABORT {target} SET {', '.join(quote(c) + '=?' for c in ordered)} WHERE {condition}"
        args = [given[c] for c in ordered] + args
    elif mode == "copy":
        hidden = {r[0] for r in db.execute("SELECT name FROM pragma_table_xinfo(?,'main') WHERE hidden>0", (title,))}
        left = {c for c in req.get("default", [])}
        copied = [c for c in columns if c not in hidden and c not in left]
        sql = (f"INSERT OR ABORT INTO {target} ({', '.join(map(quote, copied))}) SELECT "
               f"{', '.join('?' if c in given else quote(c) for c in copied)} FROM {target} WHERE {condition}")
        args = [given[c] for c in copied if c in given] + args
        if not copied:
            sql, args = f"INSERT OR ABORT INTO {target} DEFAULT VALUES", []
    else:
        require(mode == "insert", "Unknown edit")
        sql = f"INSERT OR ABORT INTO {target} " + (f"({', '.join(map(quote, ordered))}) VALUES ({', '.join('?' * len(ordered))})" if ordered else "DEFAULT VALUES")
        args = [given[c] for c in ordered]
    rows = db.execute(sql + back, args).fetchall()
    expect_one(len(rows))
    values, types = rows[0][::2], rows[0][1::2]
    if info["rowid"]:
        return dict(focus=dict(rowid=str(values[-1])))
    return dict(focus=dict(columns=info["keys"], cells=[dict(type=t, value=v.hex() if t == "blob" else "" if v is None else str(v)) for v, t in zip(values, types)]))


def expect_one(count):
    require(count == 1, "Expected exactly one affected row. Check the key and constraints.")


def rebuild(db, plan):
    """Replace a table by one with another column declaration. Every stored value has to survive."""
    name, temp, columns = plan["rebuild"]["name"], plan["rebuild"]["temp"], plan["rebuild"]["columns"]
    table, new, listed = quote(name), quote(temp), ", ".join(map(quote, columns))
    counted = one(db, "SELECT 1 FROM sqlite_schema WHERE name='sqlite_sequence'")
    sequence = one(db, "SELECT seq FROM sqlite_sequence WHERE name=?", name) if counted else None
    single(db, plan["sql"])
    fields = lambda title: db.execute("SELECT name,pk,hidden,type FROM pragma_table_xinfo(?) ORDER BY cid", (title,)).fetchall()
    key_index = lambda title: one(db, "SELECT count(*) FROM pragma_index_list(?) WHERE origin='pk'", title)
    old, now = fields(name), fields(temp)
    require([f[:3] for f in old] == [f[:3] for f in now] and key_index(name) == key_index(temp),
            "This change would alter column identity, generation or primary keys. Use the dedicated schema actions instead.")
    db.execute(f"INSERT OR ABORT INTO {new} ({listed}) SELECT {listed} FROM {table}")
    require(one(db, f"SELECT COUNT(*) FROM {new}") == one(db, f"SELECT COUNT(*) FROM {table}"), "Table copy lost rows.")
    require(sequence is None or one(db, "SELECT 1 FROM sqlite_sequence WHERE name=?", temp),
            "This would remove AUTOINCREMENT and allow old IDs to be reused. Preserve the key definition.")
    # The copy includes a hidden rowid unless the declared key is the identity.
    keys = [f[0] for f in old if f[1]] if columns[0] in [f[0] for f in old] else columns[:1]
    match = " AND ".join(f"a.{quote(k)} = b.{quote(k)}" for k in keys)
    for (column, _, hidden, kind), after in zip(old, now):
        if hidden or kind == after[3]:
            continue
        a, b = "a." + quote(column), "b." + quote(column)
        # Unary + removes the affinity. Compare numbers directly and require text to round-trip.
        equal = f"CASE WHEN typeof({a})='text' THEN CAST({b} AS TEXT) WHEN typeof({b})='text' THEN CAST({b} AS NUMERIC) ELSE {b} END"
        lost = one(db, f"SELECT 1 FROM {table} a LEFT JOIN {new} b ON {match} WHERE b.{quote(keys[0])} IS NULL OR +{a} COLLATE BINARY IS NOT ({equal}) LIMIT 1")
        require(not lost, f"Changing {column} would lose a stored value. Convert it explicitly with Edit SQL first.")
    db.execute("PRAGMA legacy_alter_table=ON")
    db.execute(f"DROP TABLE {table}")
    db.execute(f"ALTER TABLE {new} RENAME TO {table}").fetchall()
    db.execute("PRAGMA legacy_alter_table=OFF")
    if sequence is not None and not db.execute("UPDATE sqlite_sequence SET seq=max(seq,?) WHERE name=?", (sequence, name)).rowcount:
        db.execute("INSERT INTO sqlite_sequence(name,seq) VALUES(?,?)", (name, sequence))
    for sql in plan["rebuild"]["dependencies"]:
        single(db, sql)


# ---- The original file ----

def sidecar(path, suffix):
    return Path(str(path) + suffix)


def file_print(path, later=None, target=None):
    """Size and digest of the file and of what other programs have not merged into it yet. Copies the bytes on the way."""
    result = {}
    for suffix in ("", "-wal", "-journal"):
        part = sidecar(path, suffix)
        if not part.exists():
            continue
        seen, size = hashlib.sha256(), 0
        with part.open("rb") as stream:
            out = sidecar(target, suffix).open("xb") if target else None
            try:
                while data := stream.read(4 * 1024**2):
                    if later:
                        later.stop()
                    seen.update(data)
                    size += len(data)
                    if out:
                        out.write(data)
            finally:
                if out:
                    out.close()
        if size or not suffix:
            result[suffix] = [size, seen.hexdigest()]
    return result


def stamp(path):
    """Cheap signs of a change while the copy is made."""
    return {s: (p.stat().st_size, p.stat().st_mtime_ns) for s in ("", "-wal", "-journal") if (p := sidecar(path, s)).exists()}


def open_file(source, work, req, later):
    """Copy the last committed state of a database into a new session. The original gets no lock file, no index and no other byte."""
    require(source.is_file(), f"Cannot find {source}")
    with source.open("rb") as stream:
        head = stream.read(100)
    require(len(head) == 100, "Empty or incomplete SQLite file. Select a populated database or a standalone backup.")
    require(head[:16] == MAGIC, "The header is not SQLite 3. Choose a complete, unencrypted .db file. SQL text, WAL files and sidecars cannot be opened on their own.")
    require(not work.exists() or all(p.name == "lock" for p in work.iterdir()), "This session is already in use.")
    work.mkdir(parents=True, exist_ok=True)
    target = version_path(work, 0)
    for _ in range(5):  # Another program can write at this moment. Then the copy is a mixture and starts again.
        before = stamp(source)
        found = file_print(source, later, target)
        if stamp(source) == before:
            break
        for suffix in ("", "-wal", "-journal"):
            sidecar(target, suffix).unlink(missing_ok=True)
        time.sleep(0.2)
    else:
        raise ValueError("Another program keeps writing to this file. Close it there and open it again.")
    if len(found) > 1:
        shutil.copyfile(target, work / "original")  # Version 0 takes in the journal. These are the bytes as they were.
    with closing(connect(target, later, True)) as db:
        db.execute("PRAGMA locking_mode=EXCLUSIVE")
        try:
            db.execute("SELECT count(*) FROM sqlite_schema").fetchone()  # Takes in a WAL, or rolls back an unfinished write.
            wal = one(db, "PRAGMA main.journal_mode") == "wal"
            require(not wal or one(db, "PRAGMA main.journal_mode=DELETE") == "delete", "Could not read the write-ahead log.")
        except sqlite3.DatabaseError as exc:
            raise ValueError(f"This database cannot be read. {exc}") from exc
    remember(work, dict(path=str(source), print=found, wal=wal))
    with closing(connect(target, later)) as db:
        return dict(catalog(db), size=target.stat().st_size, wal=wal, merged=len(found) > 1)


def remember(work, session):
    (work / "session.json").write_text(json.dumps(session), encoding="utf-8")


def reopen(work, req, later):
    path = version_path(work, req["version"])
    with closing(connect(path, later)) as db:
        return dict(catalog(db), size=path.stat().st_size)


def replace(target, candidate):
    """Exchange a file and keep its access rights, its attributes and its date of creation."""
    if os.name != "nt" or not target.exists():
        return os.replace(candidate, target)
    import ctypes
    from ctypes import wintypes
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.ReplaceFileW.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.DWORD, wintypes.LPVOID, wintypes.LPVOID]
    if not kernel.ReplaceFileW(str(target), str(candidate), None, 0, None, None):
        raise ctypes.WinError(ctypes.get_last_error())


def keep_backup(path, folder):
    """A complete copy of what is about to be replaced, with its journal. The last ones of each file stay."""
    folder.mkdir(parents=True, exist_ok=True)
    mark = hashlib.sha256(os.path.normcase(path).encode("utf-8", "surrogatepass")).hexdigest()[:8]
    stem = f"{path.stem}-{mark}"
    title = f"{stem}-{time.strftime('%Y%m%d-%H%M%S')}-{uuid.uuid4().hex[:4]}{path.suffix}"
    for suffix in ("", "-wal", "-journal"):
        if sidecar(path, suffix).exists():
            shutil.copyfile(sidecar(path, suffix), sidecar(folder / title, suffix))
    same = [p for p in folder.glob(f"{glob_text(stem)}-*") if p.suffix == path.suffix]
    for old in sorted(same, key=lambda p: p.stat().st_mtime_ns)[:-BACKUPS]:
        for suffix in ("", "-wal", "-journal"):
            with suppress(OSError):
                sidecar(old, suffix).unlink(missing_ok=True)
    return folder / title


def glob_text(text):
    return re.sub(r"([*?\[])", r"[\1]", text)


def settle(path):
    """Merge a journal that a crashed program left. Beside a new file it would destroy that one."""
    if not any(sidecar(path, s).exists() for s in SIDECARS):
        return
    try:
        with closing(sqlite3.connect(path.as_uri() + "?mode=rw", uri=True, isolation_level=None, timeout=0)) as db:
            db.execute("PRAGMA locking_mode=EXCLUSIVE")
            db.execute("SELECT count(*) FROM sqlite_schema").fetchone()
            require(one(db, "PRAGMA main.journal_mode=DELETE") == "delete", f"Another program has {path.name} open. Close it there and save again.")
    except sqlite3.OperationalError as exc:
        raise ValueError(f"Another program has {path.name} open. Close it there and save again.") from exc
    for suffix in SIDECARS:
        sidecar(path, suffix).unlink(missing_ok=True)


def held(path):
    """Use exclusive sharing on Windows and the writer's advisory locks on POSIX."""
    try:
        return patiently(lock_file, path)
    except OSError as exc:
        raise ValueError(f"Another program has {path.name} open. Close it there and save again.") from exc


def save_file(work, req, later):
    """Write a version over the original, or as a copy to another place."""
    session = json.loads((work / "session.json").read_text(encoding="utf-8"))
    version, original = version_path(work, req["version"]), Path(session["path"])
    target = Path(req.get("path") or original).resolve()
    ours = os.path.normcase(target) == os.path.normcase(original)
    require(target.parent.is_dir(), f"The folder {target.parent} does not exist.")
    require(not target.exists() or os.access(target, os.W_OK), f"{target.name} is read-only.")
    if ours:
        require(target.exists(), f"{target.name} was moved or deleted. Save a copy instead.")
    if target.exists():
        held(target).close()  # Refuse before opening another descriptor or writing a backup.
    if ours:
        require(file_print(target) == session["print"], f"Another program changed {target.name} after you opened it. Save a copy, then open the file again.")
    candidate = target.with_name(f".esql-{uuid.uuid4().hex}")
    backup = None
    try:
        copy_version(version, candidate, later)
        if ours and session["wal"]:
            with closing(connect(candidate, later, True)) as db:
                require(one(db, "PRAGMA main.journal_mode=WAL") == "wal", "Could not keep the journal mode of the file.")
        with candidate.open("rb+") as stream:
            os.fsync(stream.fileno())
        later.stop()
        if target.exists():
            backup = keep_backup(target, Path(req["backups"]))
            settle(target)
        if ours and len(session["print"]) > 1:  # A failed save can retry against the merged file.
            session["print"] = file_print(target)
            remember(work, session)
        written = file_print(candidate)
        with (held(target) if ours or target.exists() else nullcontext()) as stream:
            if ours:
                seen, size = hashlib.sha256(), 0
                while data := stream.read(4 * 1024**2):
                    seen.update(data)
                    size += len(data)
                require([size, seen.hexdigest()] == session["print"][""], f"Another program changed {target.name} after you opened it. Save a copy, then open the file again.")
            if stream and os.name == "nt":
                stream.close()  # ReplaceFileW requires us to release our own handle.
            try:
                patiently(replace, target, candidate)
            except PermissionError as exc:
                raise ValueError(f"Another program has {target.name} open. Close it there and save again.") from exc
    finally:
        for suffix in ("", *SIDECARS):
            with suppress(OSError):
                patiently(lambda: sidecar(candidate, suffix).unlink(missing_ok=True))
    if ours:
        session["print"] = written
        remember(work, session)
    return dict(path=str(target), backup=str(backup) if backup else "", size=target.stat().st_size)


def original(work, req, later):
    """The bytes of the file as they were when it was opened."""
    target = Path(req["path"]).resolve()
    kept = work / "original"
    require(target != Path(json.loads((work / "session.json").read_text(encoding="utf-8"))["path"]), "Choose another name than the opened file.")
    with private_folder(prefix="ESQL-original-", dir=target.parent) as temp:
        copy_version(kept if kept.exists() else version_path(work, 0), temp / "copy", later)
        patiently(os.replace, temp / "copy", target)
    return dict(path=str(target))


def close_file(work, req, later):
    """Forget a session, and those that a crashed editor left beside it."""
    def forget(folder):
        with suppress(OSError):
            marker = folder / "lock"
            if os.name != "nt" and marker.exists():
                with lock_file(marker):
                    patiently(shutil.rmtree, folder)
            else:
                marker.unlink(missing_ok=True)  # Windows refuses while the editor holds it open.
                patiently(shutil.rmtree, folder)
    if req.get("session", True):
        forget(work)
    for folder in work.parent.iterdir() if work.parent.is_dir() else ():
        if folder != work and re.fullmatch("[0-9A-F]{32}", folder.name) and (folder / "session.json").exists():
            forget(folder)
    return {}


def plan_change(work, req, later):
    """What a schema form would run, for the user to read."""
    with closing(connect(version_path(work, req["version"]), later)) as db:
        return plan(catalog(db)["relations"], req)


def query_file(work, req, later):
    from esql_file_query import query
    return query(work, req, later)


ACTIONS = dict(db_open=open_file, db_query=query_file, db_catalog=reopen, db_page=page, db_cell=cell, db_lookup=lookup, db_scan=scan, db_check=check,
               db_plan=plan_change, db_edit=edit, db_save=save_file, db_original=original, db_close=close_file)


def perform(action, source, work, req):
    require(work is not None, "Specify --work for the session")
    work, call = work.resolve(), ACTIONS[action]
    return Work(lambda later: call(source, work, req, later) if call is open_file else call(work, req, later))
