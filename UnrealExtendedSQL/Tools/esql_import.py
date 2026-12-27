"""Make a project folder from any SQLite file. What the generator can express becomes managed, everything else stays as it is."""
from contextlib import closing
from fnmatch import fnmatchcase
import json
from pathlib import Path
import re
import sqlite3

from esql_design import project
from esql_json import document
from esql_publish import private_folder, write_new
from esql_schema import default_cell, generated, normal, strict, structure
from esql_setup import create_folder
from esql_source import build, cell, encoded, file_id, inserts, key, key_order, manifest, name, quote, require, rows_path

LABELS = ("title", "display_name", "name", "label")
TOKENS = re.compile(r"""--[^\n]*|/\*.*?\*/|'(?:[^']|'')*'|"(?:[^"]|"")*"|`(?:[^`]|``)*`|\[[^\]]*\]|[A-Za-z_][A-Za-z0-9_$]*|[0-9][0-9.]*(?:[eE][+-]?[0-9]+)?|\s+|\|\||[<>=!]=|<>|.""", re.S)
# An operand begins after these. An END there is a column with that name, not the end of a CASE.
BEFORE_OPERAND = set("CASE WHEN THEN ELSE AND OR NOT IS IN LIKE GLOB MATCH REGEXP BETWEEN ESCAPE COLLATE DISTINCT FROM ( , . = == < > <= >= <> != + - * / % & | ~ ||".split())


class Unsupported(ValueError):
    """The reason why a table keeps its own SQL."""


def tokens(sql):
    return [t for t in TOKENS.findall(sql) if not t.isspace() and not t.startswith(("--", "/*"))]


def plain(token):
    """A name without its quotes, in lower case."""
    return token.strip('"`[]').lower() if token[:1] in "\"`[" else token.lower()


def outside(parts):
    """The places and words outside of any brackets. CASE and END are a pair of brackets too."""
    opened, before = [], ""
    for place, token in enumerate(parts):
        word = token.upper()
        if opened and (word == ")" or word == "END" and opened[-1] == "CASE" and before not in BEFORE_OPERAND):
            opened.pop()
        elif word in ("(", "CASE"):
            opened.append(word)
        elif not opened:
            yield place, word
        before = word


def outer(parts):
    """The words outside of any brackets."""
    return [word for _, word in outside(parts)]


def closing_at(parts, at):
    """Where the bracket that opens at this place ends."""
    depth = 0
    for end in range(at, len(parts)):
        depth += (parts[end] == "(") - (parts[end] == ")")
        if depth == 0:
            return end
    raise Unsupported("Its SQL has unbalanced brackets")


def conditions(sql):
    """Every CHECK of a table. One without an OR is split at its ANDs, because each part has to hold on its own."""
    parts, result, at = tokens(sql), [], 0
    while at < len(parts) - 1:
        if parts[at].upper() != "CHECK" or parts[at + 1] != "(":
            at += 1
            continue
        end = closing_at(parts, at + 1)
        result += split(parts[at + 2:end])
        at = end
    return result


def split(body):
    """The parts between the ANDs outside of any brackets. The AND of a BETWEEN and a condition with an OR stay together."""
    result, start, between = [], 0, 0
    for place, word in outside(body) if "OR" not in outer(body) else ():
        if word == "BETWEEN":
            between += 1
        elif word == "AND" and between:
            between -= 1
        elif word == "AND":
            result.append(body[start:place])
            start = place + 1
    return result + [body[start:]]


def text_of(parts):
    """Readable SQL again. Brackets and commas stay close to their neighbours."""
    sql = " ".join(parts)
    sql = re.sub(r"\s+([),])", r"\1", re.sub(r"\(\s+", "(", sql))
    sql = re.sub(r"(^|[(,=<>]\s*|\b(?:AND|OR|NOT|IN|BETWEEN|WHEN|THEN|ELSE)\s+)- (?=[0-9])", r"\1-", sql, flags=re.I)
    return re.sub(r"\b([a-z_][a-z0-9_]*) \(", lambda m: m[0] if m[1].upper() in ("IN", "AND", "OR", "NOT", "THEN", "ELSE", "WHEN") else m[1] + "(", sql, flags=re.I)


def number(parts):
    sign = "-" if parts[:1] == ["-"] else ""
    body = parts[1:] if sign else parts
    return sign + body[0] if len(body) == 1 and re.fullmatch(r"[0-9][0-9.]*(?:[eE][+-]?[0-9]+)?", body[0]) else None


def recognize(parts, fields):
    """Turn one condition into a fact of its column. False leaves it as a check of the table."""
    words = [t.upper() for t in parts]
    column = plain(parts[0])
    if column in fields and words[1:4] == ["IS", "NULL", "OR"] and len(parts) > 4 and "OR" not in outer(parts[4:]):
        inner = parts[4:]  # A NULL passes every check of its own column anyway.
        if inner[0] == "(" and closing_at(inner, 0) == len(inner) - 1:
            inner = inner[1:-1]
        trial = {column: dict(fields[column])}
        if not all(recognize(part, trial) for part in split(inner)):
            return False
        fields[column].update(trial[column])
        return True
    if words[:2] == ["JSON_VALID", "("] and len(parts) == 4 and plain(parts[2]) in fields:
        field = fields[plain(parts[2])]
        if field["type"] != "TEXT":
            return False
        field["type"] = "JSON"
        return True
    field = fields.get(column)
    if not field or len(parts) < 3:
        return False
    if field["type"] in ("INTEGER", "REAL"):
        if words[1] in (">=", "<=") and number(parts[2:]):
            bound = "min" if words[1] == ">=" else "max"
            if bound in field:
                return False
            field[bound] = number(parts[2:])
            return True
        if words[1] == "BETWEEN" and "AND" in words and not {"min", "max"} & set(field):
            at = words.index("AND")
            low, high = number(parts[2:at]), number(parts[at + 1:])
            if low and high:
                field.update(min=low, max=high)
                return True
    if words[1:3] == ["IN", "("] and words[-1] == ")" and "choices" not in field:
        items = parts[3:-1]
        values = [item for item in items if item != ","]
        if items != [x for v in values for x in (v, ",")][:-1]:
            return False
        if field["type"] == "INTEGER" and values == ["0", "1"]:
            field["type"] = "BOOLEAN"
            return True
        texts = [v[1:-1].replace("''", "'") for v in values if v.startswith("'")] if field["type"] == "TEXT" else [v for v in values if number([v])]
        if values and len(texts) == len(values) == len(set(texts)) and field["type"] in ("TEXT", "INTEGER", "REAL"):
            field["choices"] = texts
            return True
    return False


def without_references(sql, outside):
    """The table's own SQL without the clauses that lead into the other database, where SQLite cannot follow them."""
    found = [m for m in TOKENS.finditer(sql) if not m[0].isspace() and not m[0].startswith(("--", "/*"))]
    parts, cuts = [m[0] for m in found], []
    for at, token in enumerate(parts):
        if token.upper() != "REFERENCES" or plain(parts[at + 1]) not in outside:
            continue
        start, end = at, at + 1
        if parts[end + 1] == "(":
            end = closing_at(parts, end + 1)
        while parts[end + 1].upper() in ("ON", "MATCH", "DEFERRABLE", "NOT", "INITIALLY"):
            if parts[end + 1].upper() == "NOT" and parts[end + 2].upper() != "DEFERRABLE":
                break
            end += 2 if parts[end + 1].upper() in ("MATCH", "INITIALLY", "NOT") else 1 if parts[end + 1].upper() == "DEFERRABLE" else (
                4 if parts[end + 3].upper() in ("SET", "NO") else 3)
        if parts[at - 1] == ")":  # FOREIGN KEY (...) REFERENCES ... is a clause of the table, with the comma before it.
            while parts[start].upper() != "FOREIGN":
                start -= 1
            if parts[start - 2].upper() == "CONSTRAINT":
                start -= 2
            start -= 1
        cuts.append((found[start].start(), found[end].end()))
    for start, end in reversed(cuts):
        sql = sql[:start].rstrip() + sql[end:]
    return sql


def design_of(table, item, rows, storage, refs, deleting):
    """A managed design with the same meaning, or the reason why there is none."""
    sql, words = item["sql"], [t.upper() for t in tokens(item["sql"])]
    pairs = set(zip(words, words[1:]))
    for problem, found in (
            ("a collation", "COLLATE" in words), ("calculated columns", any(f["hidden"] for f in item["fields"])),
            ("ON CONFLICT", ("ON", "CONFLICT") in pairs), ("AUTOINCREMENT", storage == "world" and "AUTOINCREMENT" in words),
            ("ON DELETE", storage == "world" and deleting),
            ("no primary key", not rows["keys"])):
        if found:
            raise Unsupported(f"It has {problem}" if problem != "no primary key" else "It has no usable primary key")
    try:
        name(table)
        for column in rows["columns"]:
            name(column)
    except ValueError as exc:
        raise Unsupported(str(exc)) from exc
    fields = {}
    for raw in item["fields"]:
        kind = raw["type"].upper()
        stored = ("INTEGER" if "INT" in kind or "BOOL" in kind else "TEXT" if any(p in kind for p in ("CHAR", "CLOB", "TEXT", "DATE", "TIME"))
                  else "BLOB" if "BLOB" in kind else "REAL" if any(p in kind for p in ("REAL", "FLOA", "DOUB", "NUM", "DEC")) else
                  "TEXT" if kind == "JSON" else "ANY")
        if stored == "ANY" and not (kind == "ANY" and strict(sql)):
            raise Unsupported(f"{raw['name']} has no fixed type")
        field = fields[raw["name"]] = dict(name=raw["name"], type=stored)
        if raw["not_null"] and not raw["key"]:
            field["not_null"] = True
        if raw["default"] is not None:
            value, calculated = default_cell(raw["type"], raw["default"], sql)
            if calculated or value is None:
                raise Unsupported(f"The default of {raw['name']} is calculated")
            if value["type"] != "null":
                field["default"] = value
    checks = [text_of(parts) for parts in conditions(sql) if not recognize(parts, fields)]
    if any("BOOL" in f["type"].upper() for f in item["fields"]):
        for raw in item["fields"]:
            if "BOOL" in raw["type"].upper() and all(row[rows["columns"].index(raw["name"])]["value"] in ("", "0", "1") for row in rows["rows"]):
                fields[raw["name"]]["type"] = "BOOLEAN"
    extra = []
    for index in item["indexes"]:
        parts = [n for n, _ in index["parts"]]
        simple = len(parts) == 1 and not index["partial"] and parts[0] in fields and index["parts"][0][1] == "BINARY"
        if index["origin"] == "pk":
            continue
        if simple and index["unique"]:
            fields[parts[0]]["unique"] = True
        elif simple:
            fields[parts[0]]["indexed"] = True
        elif index["origin"] == "u":
            extra.append(f"CREATE UNIQUE INDEX {quote('ux_' + table + '__' + '_'.join(parts))} ON {quote(table)} (" + ", ".join(map(quote, parts)) + ");\n")
        else:
            extra.append(index["name"])
    if extra and storage == "world":
        raise Unsupported("It has an index over several columns")
    for column, field in fields.items():
        if field["type"] == "TEXT" and "choices" not in field and column.endswith("_json") and holds_json(rows, column):
            field["type"] = "JSON"
    design = normal(dict(table=table, columns=list(fields.values()), keys=rows["keys"], references=refs, checks=checks))
    return design, extra


def holds_json(rows, column):
    at = rows["columns"].index(column)
    try:
        for row in rows["rows"]:
            if row[at]["type"] != "null":
                document(row[at]["value"])
    except ValueError:
        return False
    return bool(rows["rows"])


def read_table(db, table, item):
    columns = [f["name"] for f in item["fields"] if f["hidden"] == 0]
    found = [[cell(v) for v in row] for row in db.execute(f"SELECT {','.join(map(quote, columns))} FROM {quote(table)}")]
    keys = [f["name"] for f in sorted(item["fields"], key=lambda f: f["key"]) if f["key"]]
    places = [columns.index(k) for k in keys]
    folded = any(coll != "BINARY" for index in item["indexes"] if index["origin"] == "pk" for _, coll in index["parts"])
    if folded or any(row[p]["type"] == "null" for row in found for p in places):
        keys = []
    info = dict(columns=columns, types=[f["type"] for f in item["fields"] if f["hidden"] == 0], keys=keys, rows=found)
    if keys:
        info["rows"].sort(key=lambda row: key_order(key(row, info)))
    return info


def project_from_db(source, req):
    database, profile = Path(req["database"]).resolve(), file_id(req["profile"])
    require(type(req.get("preview", True)) is bool, "Expected preview to be true or false")
    require(source.name == profile and source.resolve() == source, f"The new folder must be named {profile}")
    require(database.is_file(), f"Cannot find {database}")
    worlds = req.get("world", [])
    notes, report = [], []
    with private_folder(prefix="ESQL-import-") as temp:
        # The original is only read. A copy with its journal gives the last committed state.
        for end in ("", "-wal", "-shm", "-journal"):
            part = Path(str(database) + end)
            if part.exists():
                write_new(temp / ("import.db" + end), part.read_bytes())
        with closing(sqlite3.connect((temp / "import.db").as_uri() + "?mode=rw", uri=True, isolation_level=None)) as db:
            db.execute("PRAGMA trusted_schema=OFF")
            require(db.execute("PRAGMA quick_check(1)").fetchone()[0] == "ok", "The database is damaged")
            files = convert(db, profile, req, worlds, notes, report)
    built = build(files)
    image = len(built.image)
    if image > 48 * 1024**2:
        spec = json.loads(files["profile.json"])
        spec["budgets"] = dict(image_mb=min(1024, image // 1024**2 * 2))
        files["profile.json"] = json.dumps(spec, ensure_ascii=False, indent=2) + "\n"
    existing = create_folder(source, files, req.get("preview", True))
    return dict(files=sorted(files), source_revision=manifest(files)["revision"], existing=existing, tables=report, notes=notes)


def require_key(sql, item, rows):
    """An ordinary SQLite table lets a key be NULL, and then no row can be edited safely. No row here has one, so rule it out."""
    keys = [f for f in item["fields"] if f["key"]]
    if len(keys) != 1 or keys[0]["not_null"] or not rows["keys"] or keys[0]["type"].upper() == "INTEGER":
        return sql
    found = [m for m in TOKENS.finditer(sql) if not m[0].isspace() and not m[0].startswith(("--", "/*"))]
    words = [m[0].upper() for m in found] + ["", ""]
    for at in range(len(found) - 1):
        if words[at:at + 2] == ["PRIMARY", "KEY"] and words[at + 2] != "(":
            end = found[at + 1].end()
            return sql[:end] + " NOT NULL" + sql[end:]
    return sql


def convert(db, profile, req, worlds, notes, report):
    schema = [list(row) for row in db.execute(
        "SELECT type,name,tbl_name,sql FROM sqlite_schema WHERE sql IS NOT NULL AND name NOT GLOB 'sqlite_*' ORDER BY type,name")]
    kinds = {row[0]: row[1] for row in db.execute("SELECT name,type FROM pragma_table_list WHERE schema='main'")}
    tables, held = [], {}
    items = structure(tuple(tuple(row) for row in schema if row[0] in ("table", "index") and kinds.get(row[2]) == "table"))
    for table, item in items.items():
        try:
            name(table)
            held[table] = read_table(db, table, item)
            tables.append(table)
        except (ValueError, sqlite3.Error) as exc:
            notes.append(f"{table} is left out. {exc}")
    notes += [f"{table} is left out. The project cannot hold a {kind} table" for table, kind in sorted(kinds.items())
              if kind not in ("table", "view") and not table.startswith("sqlite_")]
    require(tables, "The database has no table that a project can hold")
    storage = {t: "world" if any(fnmatchcase(t, pattern) for pattern in worlds) else "catalog" for t in tables}
    require("catalog" in storage.values(), "A project needs one catalog table")
    broken = {}
    for table, _, parent, number in db.execute("PRAGMA foreign_key_check"):
        broken.setdefault((table, parent), 0)
        broken[table, parent] += 1
    databases = dict(catalog=dict(storage="image", tables=[t for t in tables if storage[t] == "catalog"]),
                     world=dict(storage="durable" if req.get("durable", True) else "memory",
                                tables=[t for t in tables if storage[t] == "world"], attach=["catalog"]))
    files = {"profile.json": json.dumps(dict(format=1, id=profile, databases=databases), ensure_ascii=False, indent=2) + "\n"}
    unique = {(t, tuple(held[t]["keys"])) for t in tables} | {
        (t, tuple(n for n, _ in index["parts"])) for t in tables for index in items[t]["indexes"] if index["unique"] and not index["partial"]}
    for table in tables:
        item, rows = items[table], held[table]
        refs = []
        for ref in item["references"]:
            parent = ref["table"]
            target = [t if t is not None else k for t, k in zip(ref["target"], held.get(parent, {}).get("keys", [""] * len(ref["target"])))]
            place = f"{table}.{', '.join(ref['columns'])} → {parent}"
            if (table, parent) in broken:
                notes.append(f"{place} is left out as a reference. {broken[table, parent]} rows point nowhere")
            elif parent not in held or (parent, tuple(target)) not in unique:
                notes.append(f"{place} is left out as a reference. Its target is missing or not unique")
            else:
                refs.append(dict(columns=ref["columns"], table=parent, target=target))
        own = [row for row in schema if row[2] == table and row[0] in ("index", "trigger")]
        outside = {ref["table"] for ref in item["references"] if storage.get(ref["table"], storage[table]) != storage[table]}
        actions = db.execute('SELECT "table",on_update,on_delete FROM pragma_foreign_key_list(?)', (table,)).fetchall()
        deleting = any(delete not in ("NO ACTION", "RESTRICT") for parent, _, delete in actions if parent not in outside)
        if any(update not in ("NO ACTION", "RESTRICT") for _, update, _ in actions):
            notes.append(f"{table}: ON UPDATE is left out. The editor changes references itself when a key changes")
        meta = dict(table=table, columns={})
        try:
            design, extra = design_of(table, item, rows, storage[table], refs, deleting)
            if storage[table] == "world" and any(row[0] == "trigger" for row in own):
                raise Unsupported("It has a trigger")
            rows = project(rows, design, {c: c for c in rows["columns"]})
            files[f"schema/{table}.generated.sql"] = generated(design, storage)
            names = {row[1]: row[3] for row in own if row[0] == "index"}
            more = [names[e] + ";\n" if e in names else e for e in extra] + [row[3] + ";\n" for row in own if row[0] == "trigger"]
            if more:
                files[f"views/{table}_objects.sql"] = "".join(more)
            meta["columns"] = {f["name"]: dict(type="json") for f in design["columns"] if f["type"] == "JSON"}
            reason = ""
        except (Unsupported, ValueError) as exc:
            reason = str(exc)
            if any(t == table for t, _ in broken):
                raise ValueError(f"{table} keeps its own SQL ({reason}), and some of its rows point nowhere. Repair them first") from exc
            own_sql = without_references(require_key(item["sql"], item, rows), outside)
            if own_sql != item["sql"]:
                notes.append(f"The key of {table} is now NOT NULL, so its rows can be edited")
            files[f"schema/{table}.sql"] = own_sql + ";\n" + "".join(row[3] + ";\n" for row in own if row[0] == "index")
            triggers = "".join(row[3] + ";\n" for row in own if row[0] == "trigger")
            if triggers and storage[table] == "catalog":
                files[f"views/{table}_objects.sql"] = triggers
            elif triggers:
                files[f"schema/{table}.sql"] += triggers
            meta["columns"] = {c: dict(type="json") for c in rows["columns"] if c.endswith("_json") and holds_json(rows, c)
                               and rows["types"][rows["columns"].index(c)] == "TEXT"}
            rules = [dict(column=ref["columns"][0], target=ref["table"], optional=True) for ref in refs
                     if ref["table"] in outside and len(ref["columns"]) == 1 and ref["target"] == held[ref["table"]]["keys"]]
            if rules:
                meta["relationships"] = rules
        label = next((c for c in LABELS if c in rows["columns"] and c not in rows["keys"]), None)
        if label:
            meta["label"] = label
        if not reason or len(meta) > 2 or meta["columns"]:
            files[f"columns/{table}.json"] = encoded(meta).decode()
        if storage[table] == "world":
            rows["storage"] = "world"
        if rows["rows"]:
            if not rows["keys"] and storage[table] == "world":
                notes.append(f"The rows of {table} are left out. A world table needs a primary key that is compared as binary")
            else:
                files[rows_path(table, rows)] = inserts(table, rows)
        report.append(dict(name=table, storage=storage[table], managed=not reason, reason=reason, rows=len(rows["rows"])))
    for kind, view, _, sql in schema:
        if kind != "view":
            continue
        path = "views/" + re.sub(r"[^a-z0-9_]", "_", view.lower()).lstrip("_0123456789")[:60] + ".sql"
        trial = dict(files, **{path: sql + ";\n"})
        try:
            require(path not in files, "Its file name is taken")
            check_view(db, view, storage)
            files = trial
        except (ValueError, sqlite3.Error) as exc:
            notes.append(f"The view {view} is left out. {exc}")
    return files


def check_view(db, view, storage):
    """A catalog view reads the catalog alone."""
    used = set()

    def look(op, first, *_):
        if op == sqlite3.SQLITE_READ:
            used.add(first)
        return sqlite3.SQLITE_OK

    db.set_authorizer(look)
    try:
        db.execute(f"SELECT * FROM {quote(view)} LIMIT 0")
    finally:
        db.set_authorizer(None)
    outside = sorted(t for t in used if storage.get(t) == "world")
    require(not outside, f"It reads the world table {', '.join(outside)}")
