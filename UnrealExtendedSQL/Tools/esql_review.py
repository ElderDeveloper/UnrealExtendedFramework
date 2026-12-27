"""What a project holds and what a draft changes: overview, change review, revert, single files, checks and exports."""
from contextlib import closing, suppress
from functools import lru_cache
from io import BytesIO
import json
from pathlib import Path
import re
import sqlite3
from zipfile import ZIP_DEFLATED, ZipFile

from esql_contract import contract_text
from esql_design import converted, edit_profile, shown
from esql_memory import Same
from esql_publish import RECORD, install, read
import esql_cache as cache
from esql_json import read as read_json
import esql_rows as rows
from esql_schema import MARKER, default_cell, managed, owners, structures
from esql_source import (cell, described as column_file, digest, encoded, file_id, guard, inserts, key, name, parse, quote, require, rows_path, statements,
                         work_image)
from esql_work import structural

EDITABLE = {"queries": (".sql", ".contract.json"), "commands": (".sql", ".contract.json"), "views": (".sql",),
            "policies": (".policy.json",), "migrations": (".sql",)}


def table_sql(files, table):
    """The SQL of a table without the line that holds its design."""
    text = files.get(f"schema/{table}.sql", files.get(f"schema/{table}.generated.sql", ""))
    return text.partition("\n")[2] if text.startswith(MARKER) else text


def script(s, base):
    """The draft as SQL against another state, with every other changed file after it."""
    sql, overlay = [], s.overlay()
    for table in owners(s.files):
        target, source = s.state["tables"][table], base["tables"].get(table)
        if f"schema/{table}.generated.sql" in overlay:
            sql += [table_sql(s.files, table).rstrip(), inserts(table, target).rstrip()]
        elif source is not None and source != target:
            sql += rows.row_sql(table, source, target)
    sql += [f"DROP TABLE {quote(table)};" for table in base["tables"] if table not in s.state["tables"]]
    for path, (_, text) in overlay.items():
        if path.startswith("schema/") or path.endswith(".rows.sql") or path == "profile.json":
            continue
        body = "-- deleted" if text is None else "-- " + text.strip().replace("\n", "\n-- ") if path.endswith(".json") else text.rstrip()
        sql.append(f"-- {path}\n{body}")
    return "\n".join(part for part in sql if part)


# Overview


CHECKED = {
    "BOOLEAN": r"CHECK\s*\(\s*[\"`\[]?{0}[\"`\]]?\s+IN\s*\(\s*0\s*,\s*1\s*\)\s*\)",
    "JSON": r"json_valid\s*\(\s*[\"`\[]?{0}[\"`\]]?\s*[,)]"}


def affinity(declared):
    kind = declared.upper()
    if "INT" in kind:
        return "INTEGER"
    if any(part in kind for part in ("CHAR", "CLOB", "TEXT")):
        return "TEXT"
    if any(part in kind for part in ("REAL", "FLOA", "DOUB")):
        return "REAL"
    return "BLOB" if "BLOB" in kind else "ANY"


def described_columns(s, table, item, links):
    """The facts of every column, from the design of a managed table or from SQLite for a handwritten one. Callers share the result."""
    refs = tuple((link["columns"][0], link["table"], link["target"][0])
                 for link in reversed(links) if link["child"] == table and len(link["columns"]) == 1)
    return column_facts(Same(item), Same(managed(s.files, table)), Same(column_file(s.files, table)), tuple(s.state["tables"][table]["keys"]), refs)


@lru_cache(maxsize=2048)
def column_facts(item, design, own, keys, refs):
    item, design, meta = item.value, design.value, own.value.get("columns", {})
    fields = {f["name"]: f for f in design["columns"]} if design else {}
    single = [index for index in item["indexes"] if len(index["parts"]) == 1 and not index["partial"]]
    refs = {column: dict(table=parent, column=target) for column, parent, target in refs}
    result = []
    for raw in item["fields"]:
        column = raw["name"]
        if raw["hidden"]:
            continue
        field, own = fields.get(column), meta.get(column, {})
        kind = shown(field) if field else affinity(raw["type"])
        if not field:
            for special, pattern in CHECKED.items():
                if kind == {"BOOLEAN": "INTEGER", "JSON": "TEXT"}[special] and re.search(pattern.format(re.escape(column)), item["sql"], re.I):
                    kind = special
        if own.get("type") == "json" and kind == "TEXT":
            kind = "JSON"
        constant, text = default_cell(raw["type"], raw["default"], item["sql"])
        facts = field or {}
        result.append(dict(
            name=column, type=kind, declared=raw["type"], key=column in keys,
            required=raw["not_null"] or column in keys,
            unique=any(index["unique"] and index["origin"] != "pk" and index["parts"][0][0] == column for index in single),
            indexed=any(not index["unique"] and index["parts"][0][0] == column for index in single),
            default=constant, default_sql=text, min=facts.get("min"), max=facts.get("max"), choices=facts.get("choices"),
            ref=refs.get(column), label=own.get("label"), display=own.get("display"), json=kind == "JSON", meta=own))
    return result


def do_overview(s):
    profile = s.profile
    links, items = s.links(), structures(s.state)
    tables = []
    for table in owners(s.files):
        info = s.state["tables"].get(table)
        if not info or table not in items:
            continue  # A file on disk that the draft does not know yet. Merging brings it in.
        reason = rows.locked(s, table)
        tables.append(dict(
            name=table, storage=info.get("storage", "catalog"), rows=len(info["rows"]), managed=managed(s.files, table) is not None
            and table not in profile["databases"]["catalog"].get("manual_tables", []), editable=not reason, reason=reason,
            keys=info["keys"], references=[{k: link[k] for k in ("columns", "table", "target")} for link in links if link["child"] == table],
            label=column_file(s.files, table).get("label"),
            columns=described_columns(s, table, items[table], links)))
    problem = ""
    views = [dict(name=view, sql=sql, columns=[], path="") for kind, view, _, sql in s.state["schema"] if kind == "view"]
    try:
        paths = s.built().views
        with s.catalog() as db:
            # A world view belongs to the script of its table, which shows it.
            own = {view for view, in db.execute("SELECT name FROM catalog.sqlite_schema WHERE type='view'")}
            views = [view for view in views if view["name"] in own]
            for view in views:
                view.update(columns=[d[0] for d in db.execute(f"SELECT * FROM catalog.{quote(view['name'])} LIMIT 0").description],
                            path=paths.get(view["name"], ""))
    except (ValueError, sqlite3.Error) as exc:
        problem = str(exc)
    queries = []
    for path, text in s.files.items():
        if path.endswith(".contract.json"):
            base = path[:-len(".contract.json")]
            queries.append(dict(id=base.split("/")[1], kind="query" if path.startswith("queries/") else "command",
                                visual="visual" in parse(text), draft=any(
                                    s.files.get(base + end) != s.source_files.get(base + end) for end in (".sql", ".contract.json"))))
    review = Review(s)
    if problem and review.incoming:
        problem = f"Take in the files that changed on disk first: {', '.join(review.incoming[:5])}"
    return dict(
        s.summary(), profile=profile["id"], title=profile.get("title") or profile["id"].replace("_", " ").capitalize(),
        sqlite=sqlite3.sqlite_version, storage=profile["databases"].get("world", {}).get("storage", "memory"),
        changes=review.counts(), conflicts=len(review.conflicts), pending=False, problem=problem or review.problem,
        incoming=review.incoming, behind=s.behind, external=s.local != s.original, build=built_revision(s), tables=tables, views=views, queries=queries,
        benchmark=bool(s.files.get("seeds/benchmark.sql", "").strip()),
        migrations=[path[len("migrations/"):-len(".sql")] for path in s.files if path.startswith("migrations/")],
        policies=[path[len("policies/"):-len(".policy.json")] for path in s.files if path.startswith("policies/")])


def built_revision(s):
    """The shipped catalog says in its manifest which source files it was built from."""
    if not s.req.get("content"):
        return dict(revision="", current=False)
    marker = read((Path(s.req["content"]).resolve() / "ExtendedSQLGenerated" / name(s.spec["id"]) / "Manifest.json"))
    revision = parse(marker).get("revision", "") if marker else ""
    return dict(revision=revision, current=revision == s.spec["revision"])


def view_rows(s, view):
    """The rows of a catalog view in the current draft, as a table without a key."""
    with s.catalog() as db:
        require(db.execute("SELECT 1 FROM catalog.sqlite_schema WHERE type='view' AND name=?", (view,)).fetchone(), f"Unknown view {view}")
        guard(db, "read")
        try:
            with closing(db.execute(f"SELECT * FROM catalog.{quote(view)}")) as cursor:
                found = cursor.fetchmany(100001)
                columns = [d[0] for d in cursor.description]
        finally:
            db.set_authorizer(None)
    require(len(found) <= 100000, f"{view} returns more than 100,000 rows. Use a query with a limit")
    return dict(columns=columns, types=[""] * len(columns), keys=[], rows=[[cell(v) for v in row] for row in found])


# Review


def json_text(raw, node):
    """One value as its text has it, without the space between the parts."""
    if not node:
        return "(missing)"
    if node.kind not in ("object", "array"):
        return raw[node.start:node.end]
    parts = [(raw[n.key_start:n.key_end] + ":" if n.key is not None else "") + json_text(raw, n) for n in node.items]
    return ("{%s}" if node.kind == "object" else "[%s]") % ",".join(parts)


def json_path(path):
    return "$" + "".join(f"[{p}]" if type(p) is int else "." + p if re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", p)
                         else "." + json.dumps(p, ensure_ascii=False) for p in path)


def json_difference(before, after):
    """Every value that differs, as it is written on both sides. 1.1 and 1.10 differ, spaces between the parts do not."""
    edits = []

    def compare(a, b, path):
        if a and b and a.kind == b.kind and a.kind in ("object", "array"):
            left, right = ({n.key if a.kind == "object" else i: n for i, n in enumerate(side.items)} for side in (a, b))
            for step in [*left, *(k for k in right if k not in left)]:
                compare(left.get(step), right.get(step), (*path, step))
        elif (texts := (json_text(before, a), json_text(after, b))) and texts[0] != texts[1]:
            edits.append([json_path(path), *texts])

    compare(read_json(before), read_json(after), ())
    return edits


class Review:
    """The draft against the published files, as a publication would write it."""

    def __init__(self, s):
        self.s, self.problem, self.conflicts = s, "", [*s.pending, *s.conflicts]
        self.incoming = s.incoming
        self.base, self.after = s.original, s.state
        if self.incoming and not self.conflicts and not any(map(structural, s.drafted)):
            try:
                self.base = s.tracked()
                self.after = rows.merge(s.original, s.state, self.base, s.choices, self.conflicts, "source")
            except (ValueError, sqlite3.Error) as exc:
                self.problem = str(exc)
                self.base = s.original
        self.overlay, self.found = s.overlay(), None

    def redesigned(self, table):
        return f"schema/{table}.generated.sql" in self.overlay

    def mapped(self, table):
        """The published rows as the new design would hold them, each with the published row it comes from."""
        info = self.after["tables"][table]
        source, origin = self.s.published(table)
        before = self.base["tables"].get(source)
        if not before:
            return {}, None
        if not self.redesigned(table):
            _, old, _ = rows.split(before, info)
            return {rows.row_id(key(row, info)): (row, row) for row in old["rows"]}, before
        fields = {f["name"]: f for f in (managed(self.s.files, table) or {}).get("columns", [])}
        result = {}
        for row in before["rows"]:
            values = []
            for column in info["columns"]:
                field = fields.get(column, {})
                value = row[before["columns"].index(origin[column])] if column in origin else field.get("default", cell(None))
                if value["type"] == "null" and field.get("not_null") and "default" in field:
                    value = field["default"]
                try:
                    values.append(converted(value, field) if field else value)
                except ValueError:
                    values.append(value)
            result[rows.row_id(key(values, info))] = values, row
        return result, before

    def changed(self):
        """The changed rows of each table without their order. It is found once for every state of the project."""
        if self.found is None:
            token = self.s.work, self.s.revision, digest(encoded(self.s.choices))
            known = cache.CHANGED.recall(token)
            self.found = cache.CHANGED.keep(token, list(self.find())) if known is None else known
        return self.found

    def rows(self, start=0, end=None):
        """One record for each changed row from start to end, in table and key order."""
        for table, source, old, new, published, tokens in self.changed():
            if start < len(tokens) and (end is None or end > 0):
                for token in rows.in_order(tokens)[start:end]:
                    yield Change(self, table, source, token, old.get(token), new.get(token), published)
            start, end = max(0, start - len(tokens)), None if end is None else end - len(tokens)

    def find(self):
        for table in owners(self.s.files):
            info = self.after["tables"].get(table)
            if not info:
                continue
            source = self.s.published(table)[0]
            before = self.base["tables"].get(source)
            if not info or not info["keys"] or before is info or before == info:
                continue
            old, published = self.mapped(table)
            if self.redesigned(table) or not published:
                new = rows.index(info)
            else:
                new = {rows.row_id(key(row, info)): row for row in rows.split(published, info)[2]["rows"]}
            changed = [t for t in old.keys() | new.keys() if old.get(t, (None,))[0] != new.get(t)]
            if changed:
                yield table, source, old, new, published, changed

    def schema(self):
        """One record for each table whose design changed."""
        current = {}
        for table in owners(self.s.files):
            source = self.s.published(table)[0]
            current[source or table] = table
            if self.redesigned(table) and table in self.after["tables"]:
                yield dict(self.design_items(table, source), id=f"schema:{table}", table=table, old=source,
                           before=table_sql(self.s.source_files, source) if source else "", after=table_sql(self.s.files, table),
                           storage_before=self.storage(self.base, source), storage_after=self.storage(self.after, table))
        for table, info in sorted(self.base["tables"].items()):
            if table not in current:
                yield dict(id=f"dropped:{table}", table=table, old=table, kind="Dropped", items=[f"Drop {table} and its {len(info['rows'])} rows"],
                           before=table_sql(self.s.source_files, table), after="", rows=len(info["rows"]),
                           storage_before=self.storage(self.base, table), storage_after="")

    @staticmethod
    def storage(state, table):
        return state["tables"][table].get("storage", "catalog") if table in state["tables"] else ""

    def design_items(self, table, source):
        new = managed(self.s.files, table)
        count = len(self.after["tables"][table]["rows"])
        if not source:
            return dict(kind="Created", items=[f"Create {table}"], rows=count)
        origin = self.s.published(table)[1]
        old = managed(self.s.source_files, source)
        fields = {f["name"]: f for f in old["columns"]}
        items = [f"Rename {source} → {table}"] if source != table else []
        if self.storage(self.base, source) != self.storage(self.after, table):
            items.append(f"Move to the {self.storage(self.after, table)}")
        for field in new["columns"]:
            column, prior = field["name"], fields.get(origin.get(field["name"]))
            if not prior:
                items.append(f"Add {column} · {shown(field)}")
                continue
            if prior["name"] != column:
                items.append(f"{prior['name']} → {column}")
            if shown(prior) != shown(field):
                items.append(f"Convert {column} from {shown(prior)} to {shown(field)}")
            for fact, title in (("not_null", "required"), ("unique", "unique"), ("indexed", "index"), ("default", "default"),
                                ("min", "minimum"), ("max", "maximum"), ("choices", "choices")):
                if prior.get(fact) != field.get(fact):
                    items.append(f"Change {title} of {column}")
        items += [f"Drop {c}" for c in fields if c not in origin.values()]
        if old["keys"] != [origin.get(k, k) for k in new["keys"]]:
            items.append(f"Key {' + '.join(old['keys'])} → {' + '.join(new['keys'])}")
        if old.get("references", []) != new.get("references", []):
            items.append("Change references")
        return dict(kind="Changed", items=items or ["Change the order of columns"], rows=count)

    def files(self):
        """Every other changed file of the draft."""
        moved = {row[side] for row in self.schema() for side in ("table", "old")} - {""}  # A new table has no old name.
        for path, (before, after) in self.overlay.items():
            table = path[len("columns/"):-len(".json")] if path.startswith("columns/") else ""
            if path.startswith("schema/") or path.endswith(".rows.sql") or table in moved or path == "profile.json" and moved:
                continue
            yield dict(id=f"file:{path}", path=path, before=before, after=after)

    def written(self):
        """The files that a publication writes, without making their texts."""
        found = {path: (before is not None, after is not None) for path, (before, after) in self.overlay.items() if not path.endswith(".rows.sql")}
        for table, info in self.after["tables"].items():
            path = rows_path(table, info)
            if self.base["tables"].get(table) is not info and self.base["tables"].get(table) != info:
                found[path] = path in self.s.source_files, bool(info["rows"] or rows.header(self.s.files.get(path, "")))
        for table, info in self.base["tables"].items():
            path, now = rows_path(table, info), self.after["tables"].get(table)
            if not now or rows_path(table, now) != path:
                found[path] = path in self.s.source_files, False
        return [[path, "Changed" if was and now else "New" if now else "Deleted"] for path, (was, now) in sorted(found.items()) if was or now]

    def counts(self):
        counts = dict(rows=sum(len(entry[-1]) for entry in self.changed()), schema=sum(1 for _ in self.schema()), files=sum(1 for _ in self.files()))
        return dict(counts, total=sum(counts.values()))


class Change:
    """One changed row. The details are made only when somebody asks for them."""

    def __init__(self, review, table, source, token, old, new, published):
        self.review, self.table, self.source, self.token = review, table, source, token
        self.mapped, self.before = old or (None, None)
        self.after, self.published = new, published

    @property
    def id(self):
        return f"row:{self.table}:{digest(encoded(rows.key_cells(self.token)))[:16]}"

    def record(self):
        info = self.review.after["tables"][self.table]
        columns = info["columns"]
        changed = [c for c, a, b in zip(columns, self.mapped, self.after) if a != b] if self.mapped and self.after else []
        declared = column_file(self.review.s.files, self.table).get("columns", {})
        details = []
        for column in changed:
            at = columns.index(column)
            if declared.get(column, {}).get("type") != "json" or "null" in (self.mapped[at]["type"], self.after[at]["type"]):
                continue
            edits = []
            with suppress(ValueError):  # A text that is no JSON shows as a changed text.
                edits = json_difference(*(row[at]["value"] for row in (self.mapped, self.after)))
            details.append(dict(column=column, edits=edits[:100], more=len(edits) > 100))
        old = self.published or {}
        return dict(
            id=self.id, table=self.table, key=rows.key_cells(self.token), label=" / ".join(value for _, value in self.token),
            kind="Edited" if self.mapped and self.after else "Inserted" if self.after else "Deleted",
            before=dict(zip(old["columns"], self.before)) if self.before else None,
            after=dict(zip(columns, self.after)) if self.after else None, columns=changed, json=details,
            sql_before=inserts(self.source, dict(old, rows=[self.before])).strip() if self.before else "",
            sql_after=inserts(self.table, dict(info, rows=[self.after])).strip() if self.after else "")


def do_changes(s):
    review = Review(s)
    limit, offset = s.req.get("limit", 500), s.req.get("offset", 0)
    require(type(limit) is int and 1 <= limit <= 5000 and type(offset) is int and offset >= 0, "Ask for 1 to 5000 changes")
    schema, files, counts = list(review.schema()), list(review.files()), review.counts()
    return dict(s.summary(), rows=[c.record() for c in review.rows(offset, offset + limit)], rows_total=counts["rows"], schema=schema,
                written=review.written(),
                files=files, conflicts=review.conflicts, incoming=review.incoming, problem=review.problem,
                changes=counts)


def do_change_revert(s):
    """Take one entry of the review back to the published state, as an undo step of its own."""
    identity = s.req["id"]
    kind, _, target = identity.partition(":")
    if kind == "file":
        require(target in s.overlay(), "This change no longer exists. Refresh the review")
        stem = re.sub(r"\.(contract\.json|sql)$", "", target)  # A query and its contract only make sense together.
        for path in (stem + ".sql", stem + ".contract.json") if target.startswith(("queries/", "commands/")) else (target,):
            put(s.files, path, s.source_files.get(path))
        return dict(reverted=identity)
    review = Review(s)
    require(not review.incoming, "The source files changed. Publish or merge them first")
    if kind == "row":
        change = next((c for c in review.rows() if c.id == identity), None)
        require(change, "This change no longer exists. Refresh the review")
        info = rows.writable(s, change.table)
        if change.after:
            at = rows.place(info, key(change.after, info))
            row = info["rows"].pop(at)
            if not change.mapped:
                used = rows.users(s, change.table, row)
                require(not used, f"{change.table} {rows.label_of(info, key(row, info))} is still used by {rows.described(s, used)}")
        if change.mapped:
            rows.insert(info, change.mapped)
        if s.req.get("table") is None:
            s.show(change.table)
        return dict(reverted=identity)
    require(kind in ("schema", "dropped"), "Unknown change")
    entry = next((e for e in review.schema() if e["id"] == identity), None)
    require(entry, "This change no longer exists. Refresh the review")
    restore_table(s, entry["table"] if kind == "schema" else "", entry["old"])
    return dict(reverted=identity)


def put(files, path, text):
    if text is None:
        files.pop(path, None)
    else:
        files[path] = text


def restore_table(s, table, source):
    """Put one table back as published, with its rows, files and place in the profile. References to it follow."""
    from esql_design import forget, list_table, relink_children
    require(source or not [link for link in s.links() if link["table"] == table and link["child"] != table],
            f"{table} is still used by other tables. Revert or remove their references first")
    require(not source or source == table or source not in s.state["tables"], f"{source} exists again. Rename or drop it first")
    origin = s.published(table)[1] if table else {}
    if table:
        forget(s.files, table)
        del s.state["tables"][table]
        s.moves = {k: v for k, v in s.moves.items() if k != table}
    published = s.source_files["profile.json"]
    if source:
        info = s.original["tables"][source]
        s.state["tables"][source] = dict(info, rows=list(info["rows"]))
        for path, text in s.source_files.items():
            if path in (f"schema/{source}.sql", f"schema/{source}.generated.sql", f"columns/{source}.json",
                        f"policies/{source}.policy.json", rows_path(source, info)):
                s.files[path] = text
    storage = s.original["tables"][source].get("storage", "catalog") if source else ""
    edit_profile(s.files, lambda profile: list_table(profile, source or table, storage, table if source else ""))
    edit_profile(s.files, lambda profile: in_order_of(profile, parse(published), source))
    if parse(s.files["profile.json"]) == parse(published):
        s.files["profile.json"] = published
    relink_children(s, table, source, origin)
    s.show(source or None)


def in_order_of(profile, published, source):
    """Entries that the published profile has go back to its order, with what it said about this table."""
    for kind, database in profile["databases"].items():
        known = published["databases"].get(kind, {}).get("tables", [])
        database["tables"] = [t for t in known if t in database["tables"]] + [t for t in database["tables"] if t not in known]
    own = {f"{kind}.{source}" for kind in profile["databases"]}
    for part, title in (("resident", lambda e: e["table"]), ("tracked", str)):
        if part in published:
            now = {title(e): e for e in profile.get(part, []) if title(e) not in own}
            now.update({title(e): e for e in published[part] if title(e) in own})
            order = [title(e) for e in published[part]]
            profile[part] = [now[t] for t in order if t in now] + [e for t, e in now.items() if t not in order]
    if "sizes" in published:
        now = {t: v for t, v in profile.get("sizes", {}).items() if t not in own}
        now.update({t: v for t, v in published["sizes"].items() if t in own})
        profile["sizes"] = {t: now[t] for t in [*(t for t in published["sizes"] if t in now), *(t for t in now if t not in published["sizes"])]}


# Single files


def do_file_read(s):
    """The text of the draft's files, for a list of paths or a whole folder."""
    folder, paths = s.req.get("folder"), s.req.get("paths")
    require(folder is None or folder in EDITABLE, f"Unknown folder {folder}")
    for path in paths or []:
        require(path in s.files, f"{path} does not exist")
    chosen = paths if paths is not None else [p for p in s.files if p.partition("/")[0] == folder or folder is None and p.partition("/")[0] in EDITABLE]
    return dict(revision=s.revision, files={p: s.files[p] for p in chosen})


def do_file_save(s):
    """Write or delete one file, or several that only make sense together, such as a query and its contract.
    An item has a text, or for a contract its document."""
    items = s.req.get("files") or [s.req]
    require(type(items) is list and items and len({i["path"] for i in items}) == len(items), "Expected different files")
    for item in items:
        path = item["path"]
        text = contract_text(item["contract"], s.files.get(path)) if "contract" in item else item["text"]
        folder, _, title = path.partition("/")
        ending = next((e for e in EDITABLE.get(folder, ()) if title.endswith(e)), None)
        require(ending and "/" not in title, f"{path} is not a file that the editor writes")
        identity = title[:-len(ending)]
        if folder == "migrations":
            require(re.fullmatch(r"\d{4}_[a-z][a-z0-9_]{0,63}", identity), "Name a migration like 0002_add_column")
        elif path in s.files:
            name(identity)
        else:
            file_id(identity)
        require(item.get("expected", s.files.get(path)) == s.files.get(path), f"{path} changed since it was opened. Open it again before saving")
        if text is None:
            require(path in s.files, f"{path} does not exist")
            del s.files[path]
            continue
        require(isinstance(text, str) and "\0" not in text, f"{path} must be text")
        text = text.replace("\r\n", "\n").replace("\r", "\n")
        require(not re.search(r"(?m)^(<<<<<<<|\|\|\|\|\|\|\||=======|>>>>>>>)", text), f"Resolve the conflict markers in {path}")
        s.files[path] = text if text.endswith("\n") else text + "\n"
    s.files = dict(sorted(s.files.items()))
    return dict(paths=[item["path"] for item in items])


# Checks, exports and rehearsals


def do_validate(s):
    """The checks that a build makes, as a list for people. A failure is an error with its reason."""
    built = s.built()
    loose = [t for t, item in structures(s.state).items() if not re.search(r"\bSTRICT\b[^()]*$", item["sql"], re.I)]
    values = 0
    for table, info in s.state["tables"].items():
        for column, meta in column_file(s.files, table).get("columns", {}).items():
            values += len(info["rows"]) if meta.get("type") == "json" else 0
    with closing(sqlite3.connect(":memory:")) as db:
        db.deserialize(work_image(built))
        integrity = db.execute("PRAGMA integrity_check").fetchone()[0]
        foreign = len(db.execute("PRAGMA foreign_key_check").fetchmany(1001))
    require(integrity == "ok" and not foreign, f"Integrity check failed. {integrity}")
    count = {folder: sum(1 for p in s.files if p.startswith(folder + "/") and not p.endswith(".contract.json"))
             for folder in ("queries", "commands", "policies")}
    return dict(s.summary(), sqlite=sqlite3.sqlite_version, checks=[
        ["STRICT schema", "Passed" if not loose else f"{len(loose)} tables without STRICT"], ["Tables", str(len(s.state["tables"]))],
        ["JSON values checked", str(values)], ["Queries and commands", str(count["queries"] + count["commands"])],
        ["Replication rules", str(count["policies"])], ["Foreign key violations", str(foreign)], ["Integrity check", "OK"]])


def do_release_info(s):
    """The world of the draft as a release needs it: its tables, and the rows that a new save starts with."""
    bundle = s.compiled()[1].bundle
    return dict(schema=bundle["World.sql"].decode(), seed=bundle["seed.sql"].decode(), profile=s.spec["id"])


def whole_script(s):
    """The draft as one SQL file for any SQLite tool."""
    order = sorted(s.state["tables"])
    parts = ["PRAGMA foreign_keys = ON;", "BEGIN;", "PRAGMA defer_foreign_keys = ON;"]
    parts += [table_sql(s.files, t).rstrip() for t in order]
    parts += [inserts(t, s.state["tables"][t]).rstrip() for t in order]
    parts += [text.rstrip() for path, text in s.files.items() if path.startswith("views/")]
    return "\n\n".join(p for p in [*parts, "COMMIT;"] if p) + "\n"


def do_export_file(s):
    path, what = Path(s.req["path"]).resolve(), s.req["what"]
    require(not path.is_relative_to(s.source) and (not path.is_relative_to(s.work) or path.parent == s.work and path.name != RECORD
                                                   and not path.name.startswith("work.db")),
            "Choose a file outside of the source folder and the workspace")
    require(what in ("draft_db", "published_db", "draft_sql", "built_db", "project_zip", "draft_catalog", "table_sql", "table_rows"), f"Unknown export {what}")
    if what.startswith("table_"):
        table = s.req["table"]
        require(table in s.state["tables"], f"Unknown table {table}")
        own = [p for p in (f"schema/{table}.sql", f"schema/{table}.generated.sql") if p in s.files]
        data = (s.files[own[0]] if what == "table_sql" else inserts(table, s.state["tables"][table])).encode()
    elif what == "draft_sql":
        s.built()
        data = whole_script(s).encode()
    elif what == "built_db":
        folder = Path(s.req["content"]).resolve() / "ExtendedSQLGenerated" / name(s.spec["id"])
        marker = read(folder / "Manifest.json")
        require(marker, "Nothing is built yet")
        data = read(folder / parse(marker).get("generation", "") / "Catalog.db")
        require(data, "The built catalog is missing. Build again")
    elif what == "project_zip":
        packed = BytesIO()
        with ZipFile(packed, "w", ZIP_DEFLATED) as archive:
            for rel, text in s.compiled()[0].items():
                archive.writestr(f"{s.spec['id']}/{rel}", text)
        data = packed.getvalue()
    elif what == "draft_catalog":  # Only what the game ships, for a session that is already running.
        data = s.built().image
    else:
        data = work_image(s.built() if what == "draft_db" else s.tracked_build())
    install(path, data)
    return dict(path=str(path), size=len(data))


# ALTER TABLE itself uses quick_check on a STRICT table.
HARMLESS = {"user_version", "quick_check", "integrity_check", "foreign_key_check", "foreign_key_list", "table_info", "table_xinfo",
            "table_list", "index_list", "index_info", "index_xinfo"}


def do_migration_run(s):
    """Run migration SQL on a private copy of the draft. Nothing of it stays."""
    sql = s.req["sql"]
    require(isinstance(sql, str) and sql.strip(), "Enter SQL before running the rehearsal.")

    def look(db):
        objects = db.execute("SELECT type,name,sql FROM sqlite_schema WHERE sql IS NOT NULL AND name NOT GLOB 'sqlite_*' ORDER BY type,name")
        return dict(objects=[list(row) for row in objects], revision=db.execute("PRAGMA user_version").fetchone()[0],
                    writes=db.execute("SELECT total_changes()").fetchone()[0])

    def allow(op, first, second, *_):
        if op in (sqlite3.SQLITE_ATTACH, sqlite3.SQLITE_DETACH, sqlite3.SQLITE_TRANSACTION, sqlite3.SQLITE_SAVEPOINT):
            return sqlite3.SQLITE_DENY
        return sqlite3.SQLITE_DENY if op == sqlite3.SQLITE_PRAGMA and first.lower() not in HARMLESS else sqlite3.SQLITE_OK

    with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
        db.deserialize(work_image(s.built()))
        db.execute("PRAGMA trusted_schema=OFF")
        before = look(db)
        db.execute("BEGIN")
        db.set_authorizer(allow)
        try:
            for number, part in enumerate(statements(sql), 1):
                try:
                    db.execute(part).fetchall()
                except sqlite3.DatabaseError as exc:
                    reason = "The runner owns the transaction. Omit BEGIN, COMMIT, ATTACH and every PRAGMA but user_version" if "not authorized" in str(exc) else str(exc)
                    raise ValueError(f"Statement {number}: {reason}") from exc
        finally:
            db.set_authorizer(None)
        db.execute("COMMIT")
        foreign = db.execute("PRAGMA foreign_key_check").fetchone()
        require(not foreign, f"Foreign key check failed on {foreign and foreign[0]} referencing {foreign and foreign[2]}.")
        integrity = db.execute("PRAGMA integrity_check").fetchone()[0]
        require(integrity == "ok", f"Integrity check failed. {integrity}")
        after = look(db)
    return dict(before=before, after=after, sqlite=sqlite3.sqlite_version,
                checks=[[title, "Passed"] for title in ("Apply SQL on copy", "Foreign key check", "Integrity check")])
