"""Create, change, rename, move, duplicate and drop managed tables. Each step rewrites the files of its tables in the draft."""
from collections import Counter
from copy import deepcopy
import json
import re

from esql_follow import follow_check, redraw, rename, users
from esql_rows import header
from esql_json import document
from esql_schema import COUNTED, MARKER, STORED, TYPES, clause, describe, fact, generated, is_json, managed, normal, owners, parents, structures, typed
from esql_source import cell, decode, encoded, file_id, key, key_order, name, parse, quote, require, rows_path


def edit_profile(files, change):
    profile = parse(files["profile.json"])
    before = encoded(profile)
    change(profile)
    if encoded(profile) != before:
        files["profile.json"] = json.dumps(profile, ensure_ascii=False, indent=2, allow_nan=False) + "\n"


def list_table(profile, table, storage, old=""):
    """Add, rename, move or, without a storage, remove a table everywhere in the profile."""
    databases, source = profile["databases"], old or table
    if storage == "world":
        databases.setdefault("world", {"storage": "memory", "tables": [], "attach": ["catalog"]})
    for kind, database in databases.items():
        tables = database.get("tables", [])
        if source in tables and kind == storage:
            tables[tables.index(source)] = table
        elif source in tables:
            tables.remove(source)
        if kind == storage and table not in tables:
            tables.append(table)
    names, target = {f"{kind}.{source}" for kind in databases}, f"{storage}.{table}"
    if "resident" in profile:
        profile["resident"] = [dict(entry, table=target) if entry["table"] in names else entry
                               for entry in profile["resident"] if storage or entry["table"] not in names]
    if "tracked" in profile:  # Only a world table can be tracked.
        profile["tracked"] = [target if entry in names else entry for entry in profile["tracked"]
                              if storage == "world" or entry not in names]
    if "sizes" in profile:
        profile["sizes"] = {target if k in names else k: v for k, v in profile["sizes"].items() if storage or k not in names}


def rename_lists(profile, target, columns):
    """The lists that a resident table keeps in memory follow its columns."""
    for entry in profile.get("resident", []):
        if entry["table"] == target and "lists" in entry:
            entry["lists"] = [columns[c] for c in entry["lists"] if c in columns]


def forget(files, table):
    for path in (f"schema/{table}.generated.sql", f"schema/{table}.sql", f"rows/{table}.rows.sql", f"seeds/{table}.rows.sql",
                 f"columns/{table}.json", f"policies/{table}.policy.json"):
        files.pop(path, None)


def dependents(s, table):
    """The files whose SQL reads or writes this table, and the policies that follow it."""
    found = {path for path, used in s.built().usage.items() if table in used}
    for path, text in s.files.items():
        if path.startswith("policies/") and parse(text)["audience"].get("table") == table:
            found.add(path)
    return sorted(found)


def describe_columns(files, design, old, origin):
    """columns/<table>.json follows renamed and removed columns, and the JSON declaration follows the design."""
    table = design["table"]
    doc = deepcopy(parse(files.get(f"columns/{old or table}.json", "{}")))
    previous = managed(files, old) if old else None
    was_json = {f["name"] for f in previous["columns"] if is_json(f)} if previous else set()
    known = doc.get("columns", {})
    fields = {column: known[source] for column, source in origin.items() if source in known}
    for field in design["columns"]:
        column = field["name"]
        meta = fields.get(column, {})
        if is_json(field):
            require(meta.get("type") in (None, "json"), f"Preserve existing semantics for {table}.{column}")
            fields[column] = dict(meta, type="json")
        elif meta.get("type") == "json" and (field.get("json") is False or origin.get(column) in was_json):
            fields[column] = {k: v for k, v in meta.items() if k not in ("type", "shape")}
            if not fields[column]:
                del fields[column]
    renamed = {source: column for column, source in origin.items()}
    for meta in fields.values():
        if "with" in meta.get("display", {}):
            beside = renamed.get(meta["display"].pop("with"))
            if beside:
                meta["display"]["with"] = beside
    doc.update(table=table, columns=fields)
    if doc.get("label") in renamed:
        doc["label"] = renamed[doc["label"]]
    elif old:
        doc.pop("label", None)
    if doc.get("relationships"):  # A rule goes with its column.
        doc["relationships"] = [dict(rule, column=renamed[rule["column"]]) for rule in doc["relationships"] if rule["column"] in renamed]
    path = f"columns/{table}.json"
    if path not in files or parse(files[path]) != doc:
        files[path] = encoded(doc).decode()


def converted(value, field):
    """An agreed change of type keeps the value if its text says the same in the new type."""
    kind = STORED.get(field["type"], field["type"])
    if value["type"] == "null" or value["type"].upper() == kind or kind == "ANY":
        return value
    text = value["value"].strip()
    if kind == "TEXT" and value["type"] != "blob":
        return cell(value["value"])
    if kind in ("INTEGER", "REAL") and value["type"] != "blob":
        for source in ("integer", "real"):
            try:
                native = decode(dict(type=source, value=text))
            except ValueError:
                continue
            if kind == "REAL" or native == int(native):
                return cell(float(native) if kind == "REAL" else int(native))
    raise ValueError(f"{field['name']} cannot turn '{text[:40]}' into {field['type']}")


def project(info, design, origin, convert=()):
    """The rows of a table under another design. Refuse a value that would be lost and a key that is not unique."""
    table, keys = design["table"], design["keys"]
    fields = [dict(f, not_null=f.get("not_null") or f["name"] in keys) for f in design["columns"]]
    result = dict(columns=[f["name"] for f in fields], keys=keys, rows=[],
                  types=[STORED[f["type"]] if f["type"] in ("BOOLEAN", "JSON") else f["type"] for f in fields])
    places = [info["columns"].index(origin[f["name"]]) if f["name"] in origin else None for f in fields]
    seen = set()
    for number, row in enumerate(info["rows"], 1):
        mapped = []
        for field, at in zip(fields, places):
            value = cell(None) if at is None else row[at]
            if value["type"] == "null" and "default" in field and (at is None or field["not_null"]):
                value = field["default"]
            try:
                mapped.append(typed(converted(value, field) if field["name"] in convert else value, field))
            except ValueError as exc:
                where = f"{field['name']} is no valid JSON. " if str(exc).startswith("Line ") else ""  # The JSON reader knows only the place in the text.
                raise ValueError(f"Row {number} of {table}: {where}{exc}") from exc
        identity = key(mapped, result)
        require(not any(v["type"] == "null" for v in identity), "NULL primary key after migration")
        token = key_order(identity)
        require(token not in seen, f"Duplicate key after migration in {table}: {' / '.join(v['value'] for v in identity)}")
        seen.add(token)
        result["rows"].append(mapped)
    for at, field in enumerate(fields):
        values = [encoded(row[at]) for row in result["rows"] if row[at]["type"] != "null"] if field.get("unique") else []
        twice = next((v for v, count in Counter(values).items() if count > 1), None)
        require(twice is None, f"Two rows of {table} have the same {field['name']}: {parse(twice)['value'][:60] if twice else ''}")
    result["rows"].sort(key=lambda row: key_order(key(row, result)))
    return result


def explain(s, raw, table, old):
    """Everything a designer can get wrong, in words that name the place. The generator checks all of it again."""
    require(is_name(table), "Use a lower_case table name that starts with a letter")
    if table != old:
        taken = s.state["tables"].keys() | {row[1] for row in s.state["schema"] if row[0] == "view"} | {
            path.split("/")[1][:-len(".sql")] for path in s.files if path.startswith(("queries/", "commands/")) and path.endswith(".sql")}
        require(table not in taken, f"{table} already exists. Choose another name")
    columns = raw["columns"]
    for number, field in enumerate(columns, 1):
        require(is_name(field.get("name")), f"Column {number} needs a lower_case name that starts with a letter")
    names = [field["name"] for field in columns]
    for column in names:
        require(names.count(column) == 1, f"Two columns have the name {column}")
    require(raw["keys"], f"{table} needs a primary key to track rows across edits. Tick Key on one or more columns")
    for field in columns:
        column, kind = field["name"], field.get("type")
        require(column not in raw["keys"] or kind in ("TEXT", "INTEGER", "INT", "ANY"), f"Use TEXT or INTEGER for the primary key {column}")
        for value, what in [(field.get("min"), "minimum"), (field.get("max"), "maximum"), *((c, "choice") for c in field.get("choices") or [])]:
            if value is not None and kind in STORED | dict.fromkeys(TYPES):
                try:
                    fact(field, value)
                except ValueError:
                    raise ValueError(f"The {what} {value} of {column} is no {kind} value") from None
        if field.get("min") is not None and field.get("max") is not None and kind in COUNTED:
            require(decode(fact(field, field["min"])) <= decode(fact(field, field["max"])), f"The minimum of {column} is above its maximum")
        try:
            require((field.get("default") or {}).get("type") != "real" or NUMBER.fullmatch(field["default"]["value"]), "Invalid real value")
            value = decode(field["default"]) if field.get("default") else None
            if value is not None and is_json(field):
                document(value)
        except ValueError as exc:
            lossy = ". Lossy real value. Use TEXT for exact decimals" if "Lossy" in str(exc) else ""
            raise ValueError(f"The default of {column} is no {shown(field)} value{lossy}") from None


NUMBER = re.compile(r"[+-]?(\d+(\.\d*)?|\.\d+)([eE][+-]?\d+)?")


def is_name(value):
    return isinstance(value, str) and re.fullmatch(r"[a-z][a-z0-9_]{0,63}", value) is not None and not value.startswith("sqlite_")


def shown(field):
    return "JSON" if is_json(field) else field["type"]


class Plan:
    """A checked request: which table it starts from, where every column comes from, and what gets lost."""

    def __init__(self, s, req):
        raw = req["design"]
        self.table = table = raw.get("table")
        # An empty source asks for a new table. Without one, the design's own name says which table it changes.
        self.source = source = req.get("source", table if table in s.state["tables"] and not req.get("copy") else "")
        explain(s, raw, table, source)
        self.copy = "" if source else req.get("copy") or ""
        self.old = old = source or self.copy
        require(not old or old in s.state["tables"], f"Unknown table {old}")
        if source != table:
            file_id(table)
        self.before = s.state["tables"].get(old) or dict(columns=[], types=[], keys=[], rows=[])
        self.previous = managed(s.files, old) if old else None
        require(not source or self.previous, f"schema/{source}.sql is written by hand. Change it there or in a migration")
        meta = parse(s.files.get(f"columns/{old}.json", "{}")).get("columns", {})
        self.design = normal(raw, meta)
        columns = [name(f.get("name")) for f in self.design["columns"]]
        self.fields = {f["name"]: f for f in describe(s.files, s.state, old)["design"]["columns"]} if old else {}
        renames, self.convert = req.get("renames", {}), req.get("convert", [])
        require(set(renames) <= set(columns) and set(renames.values()) <= set(self.fields)
                and len(set(renames.values())) == len(renames), "A rename maps a new column name to an old one")
        drops = req.get("drops", [])  # A new column can take the name of a dropped one.
        self.origin = {c: renames.get(c, c) for c in columns
                       if c in renames or c in self.fields and c not in renames.values() and c not in drops}
        self.lost = [c for c in self.fields if c not in self.origin.values()]
        self.converted = [source for c, source in self.origin.items() if shown(self.fields[source]) != shown(
            next(f for f in self.design["columns"] if f["name"] == c))]
        self.lost_checks = []
        if old:
            now = {source: c for c, source in self.origin.items()}
            before, checks = self.previous.get("checks", []) if self.previous else [], []
            for text in self.design.get("checks", []):
                fresh = follow_check(text, now, self.fields) if text in before else text
                (checks if fresh is not None else self.lost_checks).append(fresh or text)
            self.design["checks"] = checks
            if not checks:
                del self.design["checks"]
        surprise = [c for c in self.lost if c not in drops]
        require(self.copy or not surprise, f"{', '.join(surprise)} would be lost with all values. "
                "Renames or drops require an explicit migration. Name them under renames or drops")
        self.was = self.before.get("storage", "catalog")
        self.storage = req.get("storage") or self.was
        require(self.storage in ("catalog", "world"), "Choose catalog or world")
        self.with_rows = bool(source or req.get("with_rows"))
        self.renamed = bool(source) and source != table
        self.moved = bool(source) and self.storage != self.was


def redesign(s, req):
    """Apply a design to the draft. The reply says what happens, and which stored data it can cost."""
    plan = Plan(s, req)
    table, source, design, files = plan.table, plan.source, plan.design, s.files
    require(not plan.before.get("seeded") or not (plan.renamed or plan.moved),
            f"Rows of {source} are created by seeds/world.sql. Change that script first")
    if plan.renamed or plan.moved:
        used = [path for path in dependents(s, source) if plan.moved or path.startswith("policies/")]
        require(not used, f"{source} is used by {', '.join(used)}. Change these files first")
    designs = {t: managed(files, t) for t in s.state["tables"]}
    columns = {old: new for new, old in plan.origin.items()}
    followed, used = {}, {}
    if source:
        for child, design_of in designs.items():
            for ref in design_of.get("references", []) if design_of and child != source else ():
                gone = [c for c in ref["target"] if c in plan.lost and ref["table"] == source]
                require(not gone, f"{child}.{', '.join(ref['columns'])} still references {source}.{', '.join(gone)}. Remove the link first")
        used = users(files, source, plan.lost + plan.converted)
        for column in plan.lost:
            require(column not in used, f"{source}.{column} is used by {', '.join(used.get(column, []))}. Take it out of these files first")
        if plan.renamed or any(old != new for old, new in columns.items()):
            followed = rename(files, source, columns, table, plan.lost)
    handwritten = [t for t, item in structures(s.state).items() if t != source and not designs[t]
                   and any(ref["table"] == source for ref in item["references"])]
    report, risks = summary(plan)

    describe_columns(files, design, plan.old, plan.origin)
    policy = f"policies/{source}.policy.json"
    if policy in files and (
            plan.renamed or plan.moved or plan.previous["keys"] != design["keys"] or plan.lost
            or any(plan.origin.get(f["name"], f["name"]) != f["name"] or f["name"] in plan.fields
                   and shown(plan.fields[f["name"]]) != shown(f) for f in design["columns"])):
        del files[policy]
        report.append("Visibility resets to Server only. Review the fields before sharing again.")
    if plan.renamed or plan.moved:
        head = header(files.pop(rows_path(source, plan.before), ""))
        if head:
            files[rows_path(table, dict(storage=plan.storage))] = head
    if plan.renamed:
        forget(files, source)
    edit_profile(files, lambda profile: list_table(profile, table, plan.storage, source))
    if source:
        edit_profile(files, lambda profile: rename_lists(profile, f"{plan.storage}.{table}", columns))

    info = project(plan.before if plan.with_rows else dict(plan.before, rows=[]), design, plan.origin, plan.convert)
    if plan.storage == "world":
        info["storage"] = "world"
    if plan.before.get("seeded") and source:
        info["seeded"] = True
    s.state["tables"].pop(source, None)
    s.state["tables"][table] = info
    s.record_move(table, source, plan.origin)
    report += relink(s, plan, designs, handwritten)
    files.update(followed)
    if source:
        redrawn = redraw(files, s.state, source, table, columns)
        files.update(redrawn)
        changed = sorted(path for path in {**followed, **redrawn} if path.endswith(".sql"))
        if changed:
            report.append(f"Update {', '.join(changed)}")
        risks += [f"Check {', '.join(used[c])}, which use {columns[c]}" for c in plan.converted if c in used]
    incoming = sum(ref["table"] == table for t in s.state["tables"] for ref in (managed(files, t) or {}).get("references", []))
    report.append(f"{len(info['rows'])} rows · {' + '.join(design['keys'])} · {incoming} incoming relationships")
    if source and plan.previous["keys"] != design["keys"]:
        risks.append(f"Key changes from {' + '.join(plan.previous['keys'])} to {' + '.join(design['keys'])}. "
                     "Review queries and replication.")
    return dict(report=report, risks=risks)


def summary(plan):
    report, risks = [], []
    if not plan.source:
        report.append(f"Duplicate {plan.copy} as {plan.table}" if plan.copy else f"Create {plan.table}")
    if plan.renamed:
        report.append(f"Rename {plan.source} → {plan.table}")
    if plan.moved:
        risks.append("Catalog files are readable by every player. Remove private content before distributing."
                     if plan.storage == "catalog" else "Review replication permissions for the new world table.")
    if plan.source:
        report += [f"{old} → {new}" for new, old in plan.origin.items() if new != old]
        risks += [f"Drop {plan.source}.{c} and its stored values" for c in plan.lost]
        risks += [f"Drop the check {text}" for text in plan.lost_checks]
    else:
        report += [f"Leave out the check {text}" for text in plan.lost_checks]
    for field in plan.design["columns"]:
        prior = plan.fields.get(plan.origin.get(field["name"]))
        if not prior:
            report.append(f"Add {field['name']} · {shown(field)}")
        elif shown(prior) != shown(field):
            risks.append(f"Convert {field['name']} from {shown(prior)} to {shown(field)}")
    return report, risks


def project_row(row, info, columns):
    return [row[info["columns"].index(c)] for c in columns]


def relink(s, plan, designs, handwritten):
    """The references to a changed table follow it. Then write every file whose clauses depend on where a table lives."""
    files, table, source, report = s.files, plan.table, plan.source, []
    renamed = {old: new for new, old in plan.origin.items()}

    def follow(child, ref):
        own = child == source
        if not source or ref["table"] != source:
            return ref
        gone = [c for c in ref["target"] if c not in renamed and not (own and c in plan.origin)]
        require(not gone, f"{child}.{', '.join(ref['columns'])} still references {source}.{', '.join(gone)}. Remove the link first")
        target = [c if own and c in plan.origin else renamed[c] for c in ref["target"]]
        result = dict(ref, table=table, target=target)
        if result != ref and not own:
            report.append(f"Relink {child}.{', '.join(ref['columns'])} → {table}.{', '.join(target)}")
        return result

    storage = owners(files)
    for child, design in designs.items():
        if child != source and design:
            if design.get("references"):
                design = dict(design, references=[follow(child, ref) for ref in design["references"]])
            files[f"schema/{child}.generated.sql"] = generated(design, storage)
    report.sort()
    unique = [plan.design["keys"]] + [[f["name"]] for f in plan.design["columns"] if f.get("unique")]
    for child, design in designs.items():
        for ref in (managed(files, child) or {}).get("references", []) if child != source and design else ():
            require(ref["table"] != table or ref["target"] in unique,
                    f"{child}.{', '.join(ref['columns'])} refers to {table}.{', '.join(ref['target'])}. Keep it a key or unique")
    own = dict(plan.design, references=[follow(source, ref) for ref in plan.design["references"]])
    for ref in own["references"]:
        target = s.state["tables"].get(ref["table"])
        place = f"{table}.{', '.join(ref['columns'])}"
        require(target and set(ref["target"]) <= set(target["columns"]), "Missing foreign key target. "
                f"Check {place} → {ref['table']}.{', '.join(ref['target'])}")
        for column, there in zip(ref["columns"], ref["target"]):
            mine, theirs = (info["types"][info["columns"].index(c)] for info, c in ((s.state["tables"][table], column), (target, there)))
            require(STORED.get(mine, mine) == STORED.get(theirs, theirs) or theirs not in TYPES,
                    f"{table}.{column} must use {theirs} to refer to {ref['table']}.{there}")
        known = {encoded(project_row(row, target, ref["target"])) for row in target["rows"]}
        for row in s.state["tables"][table]["rows"]:
            value = project_row(row, s.state["tables"][table], ref["columns"])
            require(any(v["type"] == "null" for v in value) or encoded(value) in known,
                    f"{place} refers to a missing row of {ref['table']}: {' / '.join(v['value'] for v in value)}")
    files.pop(f"schema/{table}.sql", None)
    files[f"schema/{table}.generated.sql"] = generated(own, storage)
    if source and (plan.renamed or plan.moved or plan.lost or any(a != b for a, b in renamed.items())):
        require(not handwritten, f"{', '.join(handwritten)} refers to {source} and is written by hand. Change that file first")
    if plan.renamed:
        for path, text in list(files.items()):
            if path.startswith("columns/") and "relationships" in text:
                doc = deepcopy(parse(text))
                for rule in doc.get("relationships", []):
                    if rule.get("target") == source:
                        rule["target"] = table
                if doc != parse(text):
                    files[path] = encoded(doc).decode()
    return report


def relink_children(s, table, source, origin):
    """A table went back to its published name and columns. Managed tables that refer to it follow."""
    storage = owners(s.files)
    for child in s.state["tables"]:
        path = f"schema/{child}.generated.sql"
        if child == source or path not in s.files:
            continue
        design = parse(s.files[path][len(MARKER):].partition("\n")[0]) if s.files[path].startswith(MARKER) else None
        if design and any(ref["table"] in (table, source) for ref in design.get("references", [])):
            refs = [dict(ref, table=source, target=[origin.get(c, c) for c in ref["target"]]) if ref["table"] == table else ref
                    for ref in design["references"]]
            s.files[path] = generated(dict(design, references=refs), storage)


def do_schema_info(s):
    """uses asks for the files that use each column, because a designer cannot remove these columns."""
    table = s.req.get("table", "")
    result = dict(describe(s.files, s.state, table), revision=s.revision, profile=s.spec["id"], parents=parents(s.state))
    if table in s.state["tables"]:
        result["clauses"] = clauses(s, table, result["design"])
        if s.req.get("uses"):
            result["uses"] = users(s.files, table, s.state["tables"][table]["columns"])
            result["used_by"] = dependents(s, table)
    return result


def clauses(s, table, design):
    """What the SQL of a table says about each column."""
    if managed(s.files, table):
        return {f["name"]: clause(f, f["name"] in design["keys"])[len(quote(f["name"])) + 1:] for f in design["columns"]}
    return {f["name"]: f["type"] + " NOT NULL" * f["not_null"] + (f" DEFAULT {f['default']}" if f["default"] is not None else "")
            for f in structures(s.state)[table]["fields"]}


def handwritten(s):
    source = s.req.get("source") or s.req["design"].get("table")
    return source in s.state["tables"] and not s.req.get("copy") and not describe(s.files, s.state, source)["managed"]


def do_schema_preview(s):
    """The same work as schema_apply, up to the point where the draft would be saved."""
    s.only_review = True
    if handwritten(s):
        sql = generated(normal(s.req["design"])).partition("\n")[2]
        s.reply = dict(sql="-- Manual object. Migration proposal only.\n" + sql, revision="", manual=True)
        return None
    report = redesign(s, s.req)
    return dict(report, manual=False, sql=s.files[f"schema/{s.req['design']['table']}.generated.sql"].partition("\n")[2])


def do_schema_apply(s):
    require(not handwritten(s), "Manual schema requires a migration")
    s.show(s.req["design"].get("table"))
    return redesign(s, s.req)


def do_table_rename(s):
    table, target = s.req["table"], s.req["to"]
    require(table in s.state["tables"], f"Unknown table {table}")
    design = managed(s.files, table)
    require(design, f"schema/{table}.sql is written by hand. Rename it there or in a migration")
    s.show(target)
    return redesign(s, dict(design=dict(design, table=target), source=table))


def do_table_drop(s):
    table = s.req["table"]
    require(table in s.state["tables"], f"Unknown table {table}")
    used = [f"{link['child']}.{', '.join(link['columns'])}" for link in s.links()
            if link["table"] == table and link["child"] != table] + dependents(s, table)
    require(not used, f"{table} is used by {', '.join(used)}. Remove these references first")
    count = len(s.state["tables"].pop(table)["rows"])
    forget(s.files, table)
    edit_profile(s.files, lambda profile: list_table(profile, table, ""))
    require(parse(s.files["profile.json"])["databases"]["catalog"]["tables"],
            "A project needs one catalog table. Create another one before you drop this one")
    s.moves.pop(table, None)
    s.show(None)
    return dict(report=[f"Drop {table} and its {count} rows"], risks=[])
