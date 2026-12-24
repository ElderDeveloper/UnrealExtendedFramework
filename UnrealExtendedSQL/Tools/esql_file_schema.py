"""The schema forms of an opened file. Each one becomes statements that the user reads before they run.

SQLite's own text of a table stays the source. A changed column replaces one declaration in it, and everything else keeps its bytes."""
import re
import time

from esql_json import document
from esql_source import literal, quote, require

# Commas inside expressions, quoted names, texts and comments do not separate two declarations.
TOKENS = re.compile(r"""--[^\n]*|/\*[\s\S]*?\*/|'(?:''|[^'])*'|"(?:""|[^"])*"|`(?:``|[^`])*`|\[[^\]]*\]|\s+|[(),]|[^(),\s'"`\[\]/*-]+|.""")
CLAUSE = re.compile("(CONSTRAINT|NOT|NULL|DEFAULT|UNIQUE|PRIMARY|CHECK|REFERENCES|COLLATE|GENERATED|AS)", re.I)
TYPES = ("TEXT", "INTEGER", "REAL", "BLOB", "JSON", "BOOLEAN")
ACTIONS = ("NO ACTION", "RESTRICT", "CASCADE", "SET NULL", "SET DEFAULT")


def definition(info, place):
    """One column of the original CREATE TABLE text, taken apart for the form."""
    text, parts, words, depth, start, first, group = info["sql"], [], [], 0, -1, -1, 0
    for match in TOKENS.finditer(text):
        s, a, b = match[0], match.start(), match.end()
        if s.isspace() or s.startswith(("--", "/*")):
            continue
        if s == "(":
            if not depth:
                first, start = a, b
            if depth == 1:
                group = a
            depth += 1
        elif s == ")" and depth > 1:
            depth -= 1
            if depth == 1:
                words.append((text[group:b], group, b))
        elif depth == 1 and s in "),":
            parts.append((start, a, words))
            start, words = b, []
            if s == ")":
                break
        elif depth == 1:
            words.append((s, a, b))
    column = info["columns"][place]
    require(first >= 0 and place < len(parts) and parts[place][2], "The original definition could not be isolated. Use Edit SQL.")
    _, end, (title, *terms) = parts[place]
    name = title[0]
    if name[:1] in "'\"`[":
        name = name[1:-1].replace(name[0] * 2, name[0])
    require(name == column["name"], "The original column name could not be verified. Use Edit SQL.")
    cut = next((a for s, a, _ in terms if CLAUSE.fullmatch(s)), end)
    declared = text[title[2]:cut].strip()
    # Named and complex constraints stay in the text that the user edits. Only simple ones become fields of the form.
    required, default, logical, removed, at = False, "", "", [], 0
    said = lambda i, word: 0 <= i < len(terms) and terms[i][0].upper() == word
    while at < len(terms):
        s, a, b = terms[at]
        if a < cut or said(at - 2, "CONSTRAINT"):
            pass
        elif said(at, "NOT") and said(at + 1, "NULL") and not said(at + 2, "ON") and not said(at - 1, "IS"):
            at += 1
            required = True
            removed.append((a, terms[at][2]))
        elif said(at, "DEFAULT") and not said(at - 1, "SET") and at + 1 < len(terms):
            at += 1
            value = terms[at]
            if at + 1 < len(terms) and (value[0] in "+-" or value[0].lower() == "x" and terms[at + 1][0].startswith("'")):
                at += 1
            default = text[value[1]:terms[at][2]]
            removed.append((a, terms[at][2]))
        elif said(at, "CHECK") and at + 1 < len(terms) and terms[at + 1][0] in checks(column["name"]):
            logical = checks(column["name"])[terms[at + 1][0]]
            at += 1
            removed.append((a, terms[at][2]))
        at += 1
    extra = text[cut:end]
    for a, b in reversed(removed):
        extra = extra[:a - cut] + extra[b - cut:]
    require(not re.search(r"[\r\n]", default) and not any(m[0][:1] in "'\"`[" and "\r" in m[0] for m in TOKENS.finditer(extra)),
            "This declaration contains line breaks that the form cannot preserve. Use Edit SQL.")
    return dict(prefix=text[first:title[2]], suffix=text[end:], before=text[title[1]:end], declared=declared, logical=logical,
                required=required, default=default, extra=extra.strip())


def checks(column):
    k = quote(column)
    return {f"({k} IS NULL OR json_valid({k}))": "JSON", f"({k} IN (0,1))": "BOOLEAN"}


def column_tail(column, old, req):
    choice, k = req.get("type", "keep"), quote(column)
    kind = old["logical"] if choice == "keep" else choice
    declared = {"JSON": "TEXT", "BOOLEAN": "INTEGER"}.get(kind, kind or old["declared"])
    condition = {"JSON": f"CHECK ({k} IS NULL OR json_valid({k}))", "BOOLEAN": f"CHECK ({k} IN (0,1))"}.get(kind, "")
    default = req["default"].strip()
    return "\n  ".join(part for part in (declared, req["extra"].strip(), "NOT NULL" if req["required"] else "", default and "DEFAULT " + default, condition) if part)


def edit_column(info, req, relations):
    place = req["place"]
    column, old = info["columns"][place], definition(info, place)
    form = {k: old[k] for k in ("required", "default", "extra")} | dict(type="keep") | {k: req[k] for k in ("type", "required", "default", "extra") if k in req}
    tail = column_tail(column["name"], old, form)
    result = dict(form, before=old["before"], preview=f"{quote(column['name'])} {tail}", known=old["logical"] or old["declared"])
    if req.get("preview"):
        return result
    require(form["type"] != "keep" or any(form[k].strip() != old[k] if k != "required" else form[k] != old[k] for k in ("required", "default", "extra")),
            "Change at least one setting before reviewing.")
    temp = f"__uesql_edit_{time.time_ns() // 1000000}"
    listed = [c["name"] for c in info["columns"] if not c["hidden"]]
    if not info["without_rowid"] and not info["alias"]:
        require(info["rowid"], "All rowid aliases are shadowed. Use an explicit SQL migration.")
        listed.insert(0, info["rowid"])
    needed = [x["sql"] for x in [*info["indexes"], *reversed(info["triggers"])] if x["sql"]]
    return dict(table=info["name"], label=f"Edit {info['name']}.{column['name']}", danger=True,
                sql=f"CREATE TABLE {quote(temp)} {old['prefix']} {tail}\n{old['suffix']};",
                impact=f"Rebuild {info['count']} rows in a private transaction. The designer checks for loss of stored values during conversion. "
                       f"{len(needed)} explicit indexes and triggers will be recreated. Review the replacement table below.",
                rebuild=dict(name=info["name"], temp=temp, columns=listed, dependencies=needed))


def new_name(value, kind, taken):
    name = value.strip()
    require(name and not re.search(r"[\x00-\x1f]", name), f"Enter a {kind} name without control characters.")
    require(kind == "column" or not name.lower().startswith("sqlite_"), "SQLite reserves names beginning with sqlite_.")
    require(name.lower() not in {n.lower() for n in taken}, f"The name {name} is already used. Choose another {kind} name.")
    return name


def default_literal(name, kind, text):
    wrong = f"Enter a valid {kind} for {name}."
    if kind == "JSON":
        try:
            document(text)
        except ValueError as exc:
            raise ValueError(f"{name} · {exc}") from exc
    elif kind == "BLOB":
        require(re.fullmatch("([0-9A-Fa-f]{2})*", text), f"Use pairs of hex digits for {name}.")
        return f"X'{text.upper()}'"
    elif kind in ("INTEGER", "BOOLEAN"):
        text = {"true": "1", "false": "0"}.get(text.lower(), text) if kind == "BOOLEAN" else text
        require(re.fullmatch(r"\s*[+-]?[0-9]+\s*", text) and -2**63 <= int(text) < 2**63 and (kind != "BOOLEAN" or int(text) in (0, 1)), wrong)
        return str(int(text))
    elif kind == "REAL":
        require(re.fullmatch(r"\s*[+-]?([0-9]+\.?[0-9]*|\.[0-9]+)([eE][+-]?[0-9]+)?\s*", text) and abs(float(text)) != float("inf"), wrong)
        return repr(float(text) + 0.0)
    require("\0" not in text, "Use a BLOB for embedded zero bytes.")
    sql = literal(dict(type="text", value=text))
    return f"({sql})" if re.search(r"[\r\n]", text) else sql


def column_definition(field, single):
    k, kind, key = quote(field["name"]), field["type"], field["key"]
    require(kind in TYPES, f"Unknown type {kind}")
    sql = f"{k} {dict(BOOLEAN='INTEGER', JSON='TEXT').get(kind, kind)}{' PRIMARY KEY' if key and single else ''}"
    sql += f"{' NOT NULL' if key or field['required'] else ''}{' UNIQUE' if field['unique'] else ''}"
    if field["default"] is not None and not key:
        sql += " DEFAULT " + default_literal(field["name"], kind, field["default"])
    if kind == "JSON":
        sql += f" CHECK ({k} IS NULL OR json_valid({k}))"
    return sql + (f" CHECK ({k} IN (0,1))" if kind == "BOOLEAN" else "")


def design(info, req, relations):
    """A new table, or one more column of this one."""
    create = info is None
    tables = [r["name"] for r in relations]
    table = new_name(req["name"], "table", tables) if create else info["name"]
    used, keys, parts = [] if create else [c["name"] for c in info["columns"]], [f for f in req["fields"] if f["key"]], []
    for given in req["fields"]:
        field = dict(given, name=new_name(given["name"], "column", used))
        used.append(field["name"])
        require(not field["key"] or field["type"] in ("TEXT", "INTEGER"), f"Choose TEXT or INTEGER for the key {field['name']}.")
        require(create or not field["required"] or field["default"] is not None or not info["count"],
                f"A required column needs a default for the {info and info['count']} existing rows.")
        target = field.get("target")
        require(create or not target or field["default"] is None, "Add a nullable reference without a default. Fill it after adding the column.")
        sql = column_definition(field, len(keys) == 1)
        if target:
            update, delete = field["on_update"], field["on_delete"]
            require(update in ACTIONS and delete in ACTIONS, "Unknown foreign key action")
            require(not (field["required"] or field["key"]) or "SET NULL" not in (update, delete), f"{field['name']} is required and cannot use SET NULL.")
            sql += f" REFERENCES {quote(target[0])}({quote(target[1])}) ON UPDATE {update} ON DELETE {delete}"
        parts.append(sql)
    if not create:
        return dict(table=table, label=f"Add column {used[-1]}", sql=f"ALTER TABLE {quote(table)} ADD COLUMN {parts[0]};",
                    impact=f"{info['count']} existing rows will read the new column’s {'NULL value.' if req['fields'][0]['default'] is None else 'default value.'}")
    require(not req["without_rowid"] or keys, "WITHOUT ROWID requires a primary key.")
    if len(keys) > 1:
        parts.append(f"PRIMARY KEY ({', '.join(quote(f['name'].strip()) for f in keys)})")
    flags = ", ".join(word for word, on in (("WITHOUT ROWID", req["without_rowid"]), ("STRICT", req["strict"])) if on)
    order = " + ".join(f["name"].strip() for f in keys)
    return dict(table=table, label=f"Create table {table}", sql=f"CREATE TABLE {quote(table)} (\n  " + ",\n  ".join(parts) + "\n)" + (flags and " " + flags) + ";",
                impact=f"{len(req['fields'])} columns · " + (f"Key order · {order}" if keys else "No primary key."))


def create_index(info, req, relations):
    name = new_name(req["name"], "index", [r["name"] for r in relations] + [i["name"] for r in relations for i in r["indexes"]])
    require(req["columns"], "Select at least one column.")
    listed = ", ".join(f"{quote(c['name'])} {'DESC' if c['desc'] else 'ASC'}" for c in req["columns"])
    return dict(table=info["name"], label=f"Create index {name}", sql=f"CREATE {'UNIQUE ' if req['unique'] else ''}INDEX {quote(name)} ON {quote(info['name'])} ({listed});",
                impact=f"Build an index over {info['count']} rows." + (" SQLite rejects duplicate non-null keys." if req["unique"] else ""))


def drop_index(info, req, relations):
    index = next((i for i in info["indexes"] if i["name"] == req["name"] and i["origin"] == "c"), None)
    require(index, "No user-created indexes on this table.")
    return dict(table=info["name"], label=f"Drop index {index['name']}", sql=f"DROP INDEX {quote(index['name'])};", danger=True,
                impact=("Removes the uniqueness check. " if index["unique"] else "") + "Rows remain in place. Queries using this index may run slower.")


def incoming(info, relations):
    """Foreign keys of other tables that end here, with the column they mean."""
    return [(f"{r['name']}.{link['from']}", link["to"] or (info["keys"][link["seq"]] if link["seq"] < len(info["keys"]) else ""))
            for r in relations if r is not info for link in r["links"] if link["target"].lower() == info["name"].lower()]


def alter(info, req, relations):
    drop, place = req["form"].startswith("drop"), req.get("place")
    column = info["columns"][place] if place is not None else None
    old = column["name"] if column else info["name"]
    label = f"{'Drop' if drop else 'Rename'} {'column' if column else 'table'} {old}"
    links = [source for source, target in incoming(info, relations) if not column or target.lower() == old.lower()]
    prefix, table = f"ALTER TABLE {quote(info['name'])}", info["name"]
    if drop:
        require(not links, f"Remove the incoming references first. Used by {', '.join(links)}.")
        if not column:
            return dict(table="", label=label, sql=f"DROP TABLE {quote(table)};", danger=True,
                        impact=f"Removes {info['count']} rows, {len(info['indexes'])} indexes and {len(info['triggers'])} triggers from the working copy.")
        require(not column["key"] and len(info["columns"]) > 1, "Cannot drop a primary key or the only column.")
        users = [i["name"] for i in info["indexes"] if any(c["name"] == old for c in i["columns"])]
        require(not users, f"Review dependent indexes or constraints first. Used by {', '.join(users)}.")
        return dict(table=table, label=label, sql=f"{prefix} DROP COLUMN {quote(old)};", danger=True,
                    impact=f"Removes {old} from {info['count']} rows. Review related queries.")
    taken = [c["name"] for c in info["columns"]] if column else [r["name"] for r in relations]
    new = new_name(req["name"], "column" if column else "table", [n for n in taken if n != old])
    require(new != old, "Enter a different name.")
    return dict(table=table if column else new, label=f"{label} → {new}", sql=f"{prefix} RENAME {f'COLUMN {quote(old)} ' if column else ''}TO {quote(new)};",
                impact=f"Preserves {info['count']} rows. Review saved queries." + (f" Incoming references from {', '.join(links)}." if links else ""))


FORMS = dict(edit_column=edit_column, create_table=design, add_column=design, create_index=create_index, drop_index=drop_index,
             rename_table=alter, rename_column=alter, drop_table=alter, drop_column=alter)


def plan(relations, req):
    info = next((r for r in relations if r["name"] == req.get("table")), None)
    require(req["form"] == "create_table" or info and info["kind"] == "table", "This table is no longer in the database.")
    return FORMS[req["form"]](None if req["form"] == "create_table" else info, req, relations)
