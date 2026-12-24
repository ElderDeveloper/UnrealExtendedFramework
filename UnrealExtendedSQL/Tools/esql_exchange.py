"""Whole tables in and out of the draft: typed rows for Unreal, CSV and JSON files."""
import csv
import json
from io import StringIO
from pathlib import Path
import re

import esql_schema as schema
from esql_publish import RECORD, install, read
from esql_rows import index, key_cells, merge, row_id, row_text, sorted_rows, writable
from esql_source import cell, decode, digest, encoded, key, parse, require

# An export writes cells of any length. The default stops an import or a paste at 128 KiB for each cell.
csv.field_size_limit(2**31 - 1)


class ExchangeConflict(ValueError):
    """Name the cells in the message, and carry the list that a preview returns, so the caller can send its choices."""

    def __init__(self, conflicts):
        places = [f"{c['column']} of {row_text(c['key'])} is {c['local'][:80]} in the file and {c['source'][:80]} in the draft"
                  for c in conflicts[:5]]
        super().__init__(f"The file and the draft changed the same {len(conflicts)} place(s) in {conflicts[0]['table']}. "
                         + ". ".join(places))
        self.conflicts = conflicts


def csv_cell(item, declared):
    kind, value = item["type"], item["value"]
    if kind == "null":
        return r"\N"
    if kind == "text" and declared == "TEXT":
        return "\\" + value if value.startswith("\\") else value
    if (kind, declared) in (("real", "REAL"), ("integer", "INTEGER"), ("integer", "INT")):
        return value
    return "\\" + kind + ":" + value


def parse_csv(text, declared):
    if text == r"\N":
        return cell(None)
    if declared == "TEXT":
        return cell(text[1:] if text.startswith("\\\\") else text)
    if text.startswith("\\") and ":" in text:
        kind, payload = text[1:].split(":", 1)
        return cell(decode(dict(type=kind, value=payload)))
    if text == "":
        return cell(None)
    require(declared in ("INT", "INTEGER", "REAL"), "Expected a typed CSV value")
    return cell(decode(dict(type="real" if declared == "REAL" else "integer", value=text)))


def origin(data, table, info):
    """The draft that an exported table was written from, or the current one when this workspace did not export it."""
    known = parse(data) if data else {}
    draft, saved = known.get("draft", known), known.get("saved")
    if not draft or known.get("table", table) != table:
        return info
    require(all(draft[k] == info[k] for k in ("columns", "keys", "types")), "Exchange schema changed")
    # An edit that was discarded or undone since the export comes back with the table. Any other difference is newer.
    before = index(saved) if saved and saved["columns"] == draft["columns"] else {}
    now, rows = index(info), []
    for token, row in index(draft).items():
        old, current = before.get(token), now.get(token)
        if old == current:
            row = old
        elif old and current:
            row = [o if c == o else v for v, o, c in zip(row, old, current)]
        if row:
            rows.append(row)
    return dict(draft, rows=rows)


def heading(text, columns):
    """A spreadsheet writes semicolons or tabs in some languages. Take the separator whose first line names the columns best."""
    lines = {mark: next(csv.reader(StringIO(text), delimiter=mark), []) for mark in ",;\t"}
    return max(lines.items(), key=lambda item: len(set(item[1]) & set(columns)))


def csv_rows(text, table, info):
    """The place and the cells of every row. The columns can stand in any order."""
    columns, places = info["columns"], []
    mark, head = heading(text, columns)
    missing, unknown = [c for c in columns if c not in head], [c for c in head if c not in columns]
    require(not missing, f"The first line must name every column of {table}. It lacks {', '.join(missing)}")
    require(not unknown and len(head) == len(columns), f"{table} has no column {', '.join(unknown)}" if unknown else "The first line names a column twice")
    order = [head.index(c) for c in columns]
    reader = csv.reader(StringIO(text), delimiter=mark, strict=True)
    next(reader)
    while True:
        line = reader.line_num + 1
        try:
            cells = next(reader, None)
        except csv.Error as exc:
            raise ValueError(f"Line {line} is not valid CSV: {exc}") from exc
        if cells is None:
            return places
        if not cells:
            continue  # An empty line, as some programs leave at the end.
        require(len(cells) == len(columns), f"Line {line} has {len(cells)} values. Expected {len(columns)}")
        row = []
        for column, declared, at in zip(columns, info["types"], order):
            value = cells[at]
            if mark == ";" and declared == "REAL":
                value = re.sub(r"^(-?[0-9]+),([0-9]+)$", r"\1.\2", value)  # The decimal comma of the same languages.
            try:
                row.append(parse_csv(value, declared))
            except (ValueError, KeyError) as exc:
                raise ValueError(f"Line {line}, {column}: {exc}") from exc
        places.append((f"Line {line}", row))


def json_rows(text, table, info):
    """The place and the cells of every entry. A plain value stands for a cell of its own type."""
    items, columns = parse(text), info["columns"]
    require(isinstance(items, list), "Expected a JSON list with one object for each row")
    places, at, line, decoder = [], text.find("[") + 1, 1, json.JSONDecoder()
    several = "\n" in text.strip()
    for number, obj in enumerate(items, 1):
        where = f"Entry {number}"
        if several:
            start = re.compile(r"[\s,]*").match(text, at).end()
            line += text.count("\n", at, start)
            where, at = f"Line {line}", decoder.raw_decode(text, start)[1]
            line += text.count("\n", start, at)
        require(isinstance(obj, dict), f"{where} is not an object")
        wrong = sorted(set(obj) ^ set(columns))
        require(not wrong, f"{where} does not have exactly the columns of {table}. Check {', '.join(wrong)}")
        row = []
        for column in columns:
            value = obj[column]
            try:
                row.append(cell(decode(value)) if isinstance(value, dict) else cell(int(value) if type(value) is bool else value))
            except (ValueError, KeyError) as exc:
                raise ValueError(f"{where}, {column}: {exc}") from exc
        places.append((where, row))
    return places


def file_path(s):
    kind, path = s.req["format"], Path(s.req["path"]).resolve()
    require(not path.is_relative_to(s.source) and path.suffix.lower() == "." + kind
            and (not path.is_relative_to(s.work) or path.parent == s.work and path.name != RECORD),
            "Use a separate .csv or .json file outside source and workspace internals")
    return path, s.work / "exchange" / (digest(encoded([str(path), s.req["table"]])) + ".json")


def do_export(s):
    table, kind = s.req["table"], s.req.get("format", "typed")
    require(table in s.state["tables"], f"Unknown table {table}")
    require(kind in ("typed", "csv", "json"), "Unsupported exchange format")
    info = s.state["tables"][table]
    retained = encoded(dict(table=table, draft=info, saved=s.local["tables"].get(table)))
    if kind == "typed":
        # The table keeps this ID, so its import can tell its own edits from newer ones in the draft.
        identity = digest(retained)
        install(s.work / "exchange" / (identity + ".json"), retained)
        return dict(info, table=table, export_id=identity)
    path, baseline = file_path(s)
    columns = info["columns"]
    if kind == "csv":
        buf = StringIO(newline="")
        writer = csv.writer(buf)
        writer.writerow(columns)
        for row in info["rows"]:
            writer.writerow([csv_cell(item, t) for item, t in zip(row, info["types"])])
        data = buf.getvalue().encode()
    else:
        data = encoded([dict(zip(columns, row)) for row in info["rows"]])
    install(path, data)
    install(baseline, retained)
    return dict(path=str(path), count=len(info["rows"]))


def given(s, table, info):
    """The rows to import, each with its place in the file, and the draft that they were exported from."""
    req, columns = s.req, info["columns"]
    kind = req.get("format", "typed")
    require(kind in ("typed", "csv", "json"), "Unsupported exchange format")
    if kind != "typed":
        path, baseline = file_path(s)
        try:
            text = path.read_bytes().decode("utf-8-sig")
        except UnicodeDecodeError as exc:
            raise ValueError("The file is not UTF-8 text. In a spreadsheet choose CSV UTF-8 when you save it") from exc
        return (csv_rows if kind == "csv" else json_rows)(text, table, info), origin(read(baseline), table, info)
    rows = req["rows"]
    if req.get("insert"):
        selected = req["columns"]
        require(len(set(selected)) == len(selected) and set(selected) <= set(columns), "Unknown or duplicate column")
        fields = (schema.managed(s.files, table) or {}).get("columns", [])
        defaults = {f["name"]: schema.typed(f["default"], f) for f in fields if "default" in f}
        expanded = []
        for row in rows:
            require(len(row) == len(selected), "Column count differs")
            values = dict(zip(selected, row))
            expanded.append([values.get(c, defaults.get(c, cell(None))) for c in columns])
        rows = expanded
    else:
        require(req["columns"] == columns, "Data Table columns differ")
    require(all(len(row) == len(columns) for row in rows), "Column count differs")
    identity = req.get("export_id")
    known = isinstance(identity, str) and re.fullmatch("[0-9a-f]{64}", identity)
    data = read(s.work / "exchange" / (identity + ".json")) if known else None
    require(not data or digest(data) == identity, "Damaged exchange base")
    return [(f"Row {i}", [cell(decode(v)) for v in row]) for i, row in enumerate(rows, 1)], origin(data, table, info)


def checked(s, table, info, imported, places):
    """Find what SQLite would refuse, and say where it stands in the file."""
    fields = {f["name"]: f for f in (schema.managed(s.files, table) or {}).get("columns", [])}
    current, problems = index(info), []
    fresh = [token for token, row in imported.items() if current.get(token) != row]
    for token in fresh:
        for at, column in enumerate(info["columns"]):
            if column in fields:
                try:
                    imported[token][at] = schema.typed(imported[token][at], dict(
                        fields[column], not_null=fields[column].get("not_null") or column in info["keys"]))
                except ValueError as exc:
                    problems.append(f"{places[token]}: {exc}")
    for link in s.links():
        if link["child"] != table or link["table"] not in s.state["tables"]:
            continue
        parent = s.state["tables"][link["table"]]
        spots = [parent["columns"].index(c) for c in link["target"]]
        rows = [*parent["rows"], *(imported.values() if link["table"] == table else ())]
        known = {row_id([row[i] for i in spots]) for row in rows}
        own = [info["columns"].index(c) for c in link["columns"]]
        for token in fresh:
            values = [imported[token][i] for i in own]
            if all(v["type"] != "null" for v in values) and row_id(values) not in known:
                problems.append(f"{places[token]}: {', '.join(link['columns'])} refers to {link['table']} "
                                f"{' / '.join(v['value'] for v in values)}, which does not exist")
    require(not problems, "\n".join(problems[:10]) + (f"\nand {len(problems) - 10} more" if len(problems) > 10 else ""))


def take_in(s):
    """Merge the given rows into the draft of this session. Returns the table as it was and the imported keys."""
    table = s.req["table"]
    require(table in s.state["tables"], f"Unknown table {table}")
    info = writable(s, table)
    rows, base = given(s, table, info)
    imported, places = {}, {}
    for where, row in rows:
        token = row_id(key(row, info))
        require(token not in imported, f"{where} has the key {row_label(token)} again. {places.get(token)} has it first")
        imported[token], places[token] = row, where
    if s.req.get("insert"):
        require(imported and not imported.keys() & index(info).keys(), "Insert needs a new, unique primary key")
    checked(s, table, info, imported, places)
    # An import upserts explicit rows. Absent rows, including filtered spreadsheet rows, are preserved.
    incoming = dict(index(base))
    incoming.update(imported)
    incoming = dict(info, rows=sorted_rows(incoming, info))

    def pack(data):
        return dict(schema=[], tables={table: data})
    result = merge(pack(base), pack(incoming), pack(info), s.req.get("choices", {}), s.conflicts, "exchange")
    s.state["tables"][table] = dict(info, rows=result["tables"][table]["rows"])
    return info, imported


def row_label(token):
    return " / ".join(value for _, value in token)


def do_import(s):
    take_in(s)
    if s.conflicts:
        raise ExchangeConflict(s.conflicts)


def do_import_preview(s):
    """What an import would do. The draft stays as it is."""
    from esql_merge import of_rows
    before, imported = take_in(s)
    table = s.req["table"]
    old, new = index(before), index(s.state["tables"][table])
    changed = [token for token in new if old.get(token) != new[token]]
    inserted = sum(1 for token in changed if token not in old)
    conflicts = []
    for entry in s.conflicts:
        conflicts.append(dict(of_rows(entry, before["columns"]), id=entry["id"]))
    if not conflicts:
        s.built()  # A rule of the project can still refuse the rows.
    limit = s.req.get("limit", 100)
    return dict(
        table=table, total=len(imported), inserted=inserted, changed=len(changed) - inserted,
        same=len(imported.keys() - set(changed)), columns=before["columns"], conflicts=conflicts, rows=[dict(
            key=key_cells(token), label=row_label(token), kind="Edited" if token in old else "Inserted",
            before=old.get(token), after=new[token]) for token in changed[:limit]])
