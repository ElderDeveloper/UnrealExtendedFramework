"""Put a draft on top of what somebody else changed meanwhile, table by table and cell by cell.

The files on disk become the published state, or the edits of another program the state of the working database. The draft
keeps its own changes, and where both sides changed the same thing it keeps its value and lists a conflict. "Use theirs" is
then an ordinary edit with undo, and "keep mine" only closes the entry."""
from esql_design import converted, edit_profile, forget, list_table
import esql_rows as rows
from esql_schema import default, managed, owners, typed
from esql_source import cell, decode, digest, encoded, key, parse, require

MINE, THEIRS = "local", "source"
OWN = ("schema/{0}.generated.sql", "schema/{0}.sql")


def rebase(s, base, theirs, disk):
    """Move the draft from one state to another. Returns sentences about changes of the draft that have no place any more.
    disk is false for the working database, which cannot change a file."""
    merge = Merge(s, base, theirs, disk)
    merge.other_files()
    merge.tables()
    merge.profile()
    s.files = dict(sorted(merge.files.items()))
    s.state = dict(schema=merge.theirs["schema"], tables={t: merge.state[t] for t in owners(s.files)})
    s.moves, s.pending = merge.moves, s.pending + merge.conflicts
    return merge.notes


def merged_values(base, mine, theirs):
    """Merge two edited JSON objects. None when both changed the same member."""
    result = dict(theirs)
    for name in base.keys() | mine.keys():
        before, a, b = (side.get(name) for side in (base, mine, theirs))
        if a == before or a == b:
            continue
        if b != before:
            a = merged_values(before or {}, a, b) if isinstance(a, dict) and isinstance(b, dict) else None
            if a is None:
                return None
        if a is None:
            result.pop(name, None)
        else:
            result[name] = a
    return result


def conflict(kind, table="", identity=(), column="", values=(None, None, None), columns=()):
    """Before, mine and theirs are cells, rows, texts by path or, for a table, its SQL."""
    return dict(id=digest(encoded([kind, table, list(identity), column, list(values)])), kind=kind, table=table, key=list(identity),
                column=column, columns=list(columns), label=" / ".join(v["value"] for v in identity),
                before=values[0], mine=values[1], theirs=values[2])


def of_rows(entry, columns):
    """The conflict of a row merge, for a cell or for a row that only one side still has."""
    whole = entry["column"] == "(row)"
    values = tuple(dict(zip(columns, v)) if whole and v else v for v in entry["values"])
    return conflict("row" if whole else "cell", entry["table"], entry["key"], "" if whole else entry["column"], values,
                    columns if whole else ())


class Merge:
    def __init__(self, s, base, theirs, disk):
        self.s, self.overlay, self.disk = s, s.drafted, disk
        self.base, self.mine, self.theirs = base["tables"], s.state["tables"], theirs
        self.files, self.state, self.moves = dict(s.source_files), {}, {}
        self.conflicts, self.notes, self.listing = [], [], []

    def conflict(self, *facts, **more):
        self.conflicts.append(conflict(*facts, **more))

    # Files that belong to no table

    def other_files(self):
        """A query and its contract only make sense together, so they are one decision."""
        groups = {}
        for path in self.overlay:
            if path.startswith(("schema/", "columns/")) or path.endswith(".rows.sql") or path == "profile.json":
                continue
            stem = path.replace(".contract.json", ".sql") if path.startswith(("queries/", "commands/")) else path
            groups.setdefault(stem, []).append(path)
        for stem, paths in groups.items():
            if stem.startswith(("queries/", "commands/")):
                paths = [stem, stem[:-4] + ".contract.json"]
            now = {p: self.files.get(p) for p in paths}
            before = {p: self.overlay[p][0] if p in self.overlay else now[p] for p in paths}
            after = {p: self.overlay[p][1] if p in self.overlay else now[p] for p in paths}
            if now == after:
                continue
            if any(self.changed_on_disk(p) for p in paths) and now != before:
                differ = [p for p in paths if len({before[p], after[p], now[p]}) > 1]
                self.conflict("file", column=stem, values=tuple({p: side[p] for p in differ} for side in (before, after, now)))
            self.put(after)

    def changed_on_disk(self, path):
        return self.disk and path in self.s.incoming

    def put(self, texts):
        for path, text in texts.items():
            if text is None:
                self.files.pop(path, None)
            else:
                self.files[path] = text

    # Tables

    def tables(self):
        theirs, claimed = self.theirs["tables"], set()
        listed = list(owners(self.s.files))  # The order of the profile. A table that is gone there comes last.
        for table, mine in sorted(self.mine.items(), key=lambda item: (listed.index(item[0]) if item[0] in listed else len(listed), item[0])):
            source, origin = self.s.published(table)
            claimed.add(source)
            redesigned = f"schema/{table}.generated.sql" in self.overlay
            before, now = self.base.get(source), theirs.get(source)
            if not source or redesigned and not now:
                self.own_table(table, source, origin, mine)
            elif not now:
                if mine["rows"] != before["rows"]:
                    self.notes.append(f"{table} was deleted on disk. Your changes to its rows are gone.")
            elif redesigned:
                self.redesigned(table, source, origin, before, mine, now)
            else:
                self.state[table] = self.rows(table, before, mine, now)
                self.columns_file(table)
        for source, before in sorted(self.base.items()):
            now = theirs.get(source)
            if source in claimed or not now:
                continue
            # The draft dropped this table.
            if now != before or any(self.changed_on_disk(p.format(source)) for p in OWN):
                self.conflict("table", source, values=(None, None, self.sql(source, now)))
            forget(self.files, source)
            self.listing.append(("", source, ""))
        for table, now in theirs.items():
            if table not in self.base and table not in self.state:
                self.state[table] = now

    def sql(self, table, info):
        from esql_review import table_sql
        return table_sql(self.s.source_files, table) or f"{len(info['rows'])} rows"

    def own_files(self, table):
        """The files of a table as the draft has them."""
        paths = [p for p in self.overlay if p in (f"schema/{table}.generated.sql", f"columns/{table}.json", f"policies/{table}.policy.json")]
        self.put({p: self.overlay[p][1] for p in paths})

    def own_table(self, table, source, origin, mine):
        """A table that only the draft has. The other side can have made one of the same name, or deleted its original."""
        now, path = self.theirs["tables"].get(table), f"schema/{table}.generated.sql"
        if now and self.files.get(path) == self.overlay[path][1] and rows.shape_of(now) == rows.shape_of(mine):
            # Both sides made the same table, for example by the same new name. Only the rows can differ.
            before = dict(mine, rows=[])
            if source:
                before = reshaped(self.base[source], mine, origin, lambda column, _: default(self.theirs, table, column))
            self.state[table] = self.rows(table, before, mine, now)
            self.columns_file(table)
            return
        if now or source:
            self.conflict("table", table, values=(None, self.overlay[path][1].partition("\n")[2], self.sql(table, now) if now else None))
        kept = {p: text for p, text in self.files.items() if p in (f"rows/{table}.rows.sql", f"seeds/{table}.rows.sql")}
        forget(self.files, table)
        self.files.update(kept)  # The check of the whole draft writes this file again where the rows differ.
        self.own_files(table)
        self.state[table] = mine
        shared = {c: c for c in mine["columns"] if now and c in now["columns"]}
        self.moves[table] = dict(table=table if now else "", columns=shared)
        self.listing.append((table, table if now else "", mine.get("storage", "catalog")))

    def redesigned(self, table, source, origin, before, mine, now):
        """The draft's design holds, and the rows of both sides are brought into it."""
        if any(self.changed_on_disk(p.format(source)) for p in OWN):
            old = self.overlay.get(f"schema/{source}.generated.sql", [None])[0] or ""
            after = self.overlay[f"schema/{table}.generated.sql"][1]
            self.conflict("table", table, values=(old.partition("\n")[2] or None, after.partition("\n")[2], self.sql(source, now)))
        fields = {f["name"]: f for f in (managed(self.s.files, table) or {}).get("columns", [])}
        shapes = [reshaped(side, mine, origin, lambda column, _: fields.get(column, {}).get("default", cell(None)), fields)
                  for side in (before, now)]
        self.state[table] = self.rows(table, shapes[0], mine, shapes[1])
        described, path = self.files.get(f"columns/{source}.json"), f"columns/{table}.json"
        if described and self.changed_on_disk(f"columns/{source}.json") and path in self.overlay and described != self.overlay[path][1]:
            self.conflict("file", column=path, values=tuple({path: text} for text in (*self.overlay[path], described)))
        if source != table:
            policy = self.files.get(f"policies/{source}.policy.json")
            forget(self.files, source)
            if policy and f"policies/{table}.policy.json" not in self.overlay:
                self.files[f"policies/{table}.policy.json"] = policy
        if described and path not in self.overlay:
            self.files[path] = described
        self.files.pop(f"schema/{table}.sql", None)
        self.own_files(table)
        self.moves[table] = dict(table=source, columns={c: old for c, old in origin.items() if old in now["columns"]})
        self.listing.append((table, source, mine.get("storage", "catalog")))

    def rows(self, table, before, mine, now):
        """The rows of both sides in one shape."""
        if mine["rows"] == before["rows"]:
            return now
        if rows.shape_of(before) != rows.shape_of(now):
            before, mine = self.follow_design(table, before, mine, now)
        found = []

        def pack(info):
            return dict(schema=[], tables={table: info})
        result = rows.merge(pack(before), pack(mine), pack(now), {}, found, "source", self.twice)["tables"][table]
        self.conflicts += [of_rows(entry, now["columns"]) for entry in found]
        return result

    def twice(self, table):
        self.notes.append(f"Both sides deleted the same row of {table} and added other rows. Look for a double entry.")

    def follow_design(self, table, before, mine, now):
        """The other side changed the columns, the draft only rows. Its values move into the new columns."""
        old = rows.index(before)
        for column in [c for c in before["columns"] if c not in now["columns"]]:
            at = before["columns"].index(column)
            lost = sum(1 for t, row in rows.index(mine).items() if row[at] != (old[t][at] if t in old else cell(None)))
            if lost:
                self.notes.append(f"{table}.{column} no longer exists on disk. {lost} of your values in it are gone.")
        require(set(now["keys"]) <= set(before["columns"]),
                f"The key of {table} changed on disk, and the draft has changed rows of it. Revert these rows, then merge again")
        known = rows.index(now)
        origin = {c: c for c in now["columns"] if c in before["columns"]}

        def missing(column, row):
            identity = rows.row_id([row[before["columns"].index(k)] for k in now["keys"]])
            theirs = known.get(identity)
            return theirs[now["columns"].index(column)] if theirs else default(self.theirs, table, column)
        return [reshaped(side, now, origin, missing) for side in (before, mine)]

    def columns_file(self, table):
        path = f"columns/{table}.json"
        if path not in self.overlay:
            return
        before, after = self.overlay[path]
        now = self.files.get(path)
        if now != before and now != after:
            both = merged_values(*(parse(text or "{}") for text in (before, after, now)))
            if both is None:
                self.conflict("file", column=path, values=({path: before}, {path: after}, {path: now}))
            else:
                after = now if both == parse(now or "{}") else encoded(both).decode()
        self.put({path: after})

    def profile(self):
        """The tables that the draft adds, renames and drops, in the profile as it is on disk."""
        if "profile.json" not in self.overlay:
            return
        if not self.changed_on_disk("profile.json"):
            self.files["profile.json"] = self.overlay["profile.json"][1]
            return
        for table, source, storage in self.listing:
            edit_profile(self.files, lambda profile: list_table(profile, table or source, storage, source if table else ""))


def reshaped(info, target, origin, missing, fields=None):
    """The rows in the columns of another design. missing(column, row) fills a column that they do not have."""
    places = [(c, info["columns"].index(origin[c]) if origin.get(c) in info["columns"] else -1) for c in target["columns"]]
    result = {}
    for row in info["rows"]:
        values = []
        for column, at in places:
            value, field = row[at] if at >= 0 else missing(column, row), (fields or {}).get(column)
            if field:
                if value["type"] == "null" and field.get("not_null") and "default" in field:
                    value = field["default"]
                try:
                    value = converted(value, field)
                except ValueError:
                    pass  # The check of the whole draft names the value.
            values.append(value)
        result[rows.row_id(key(values, target))] = values
    return dict(target, rows=rows.sorted_rows(result, target))


def do_resolve(s):
    """Close conflicts, for a list of ids or for all of them. side says whose value stays."""
    side, wanted = s.req["side"], s.req.get("ids")
    require(side in (MINE, THEIRS), "Choose local or source")
    chosen = [c for c in s.pending if wanted is None or c["id"] in wanted]
    require(chosen and (wanted is None or len(chosen) == len(set(wanted))), "This conflict no longer exists. Refresh the review")
    s.pending = [c for c in s.pending if c not in chosen]
    if side == THEIRS:
        # A whole table takes its rows along, so it comes first and closes their conflicts too.
        for entry in sorted(chosen, key=lambda c: c["kind"] != "table"):
            take(s, entry)
    if s.req.get("table") not in s.state["tables"]:
        s.show(None)
    return dict(resolved=len(chosen), conflicts=len(s.pending))


def take(s, entry):
    """Give one place of the draft the value that the files on disk have."""
    from esql_review import put, restore_table
    table, theirs = entry["table"], entry["theirs"]
    if entry["kind"] == "file":
        for path, text in theirs.items():
            put(s.files, path, text)
        return
    if entry["kind"] == "table":
        drafted = table in s.state["tables"]
        restore_table(s, table if drafted else "", s.published(table)[0] if drafted else table)
        s.pending = [c for c in s.pending if c["table"] != table]
        return
    if table not in s.state["tables"] or theirs is None and entry["kind"] == "cell":
        return
    info = rows.writable(s, table)
    at = rows.place(info, entry["key"])
    if entry["kind"] == "cell":
        require(at >= 0, f"{table} no longer has the row {entry['label']}")
        rows.set_cell(info, at, info["columns"].index(entry["column"]), theirs)
        return
    if at >= 0:
        del info["rows"][at]
    if theirs:
        rows.insert(info, [theirs[c] for c in info["columns"]])


def do_conflict_example(s):
    """A cell that somebody else could have changed too, to try the choices. Nothing on disk or in the draft changes."""
    from esql_review import Review
    review = Review(s)
    for change in review.rows():
        if change.mapped and change.after:
            info = s.state["tables"][change.table]
            for at, column in enumerate(info["columns"]):
                before, after = change.mapped[at], change.after[at]
                theirs = before != after and other_value(s, change.table, column, before, after)
                if theirs:
                    return example(change.table, key(change.after, info), column, before, after, theirs)
    for table in owners(s.files):
        info = s.state["tables"].get(table)
        if not info or not info["rows"] or rows.locked(s, table):
            continue
        for at, column in enumerate(info["columns"]):
            before = info["rows"][0][at]
            mine = other_value(s, table, column, before, before)
            theirs = mine and other_value(s, table, column, before, mine)
            if theirs:
                return example(table, key(info["rows"][0], info), column, before, mine, theirs)
    raise ValueError("The example needs a managed table with a row and a number column")


def example(table, identity, column, before, mine, theirs):
    return dict(conflict("cell", table, identity, column, (before, mine, theirs)), example=True)


def other_value(s, table, column, *taken):
    """A number that the column accepts and nobody has yet, or None."""
    info = s.state["tables"][table]
    field = next((f for f in (managed(s.files, table) or {}).get("columns", []) if f["name"] == column), None)
    if not field or field["type"] not in ("INTEGER", "REAL") or field.get("choices") or field.get("unique") or column in info["keys"] \
            or any(column in link["columns"] for link in s.links() if link["child"] == table):
        return None
    if taken[0]["type"] not in ("integer", "real"):
        return None
    for step in (10, 25, 1, 2, -1, -2):
        value = cell(decode(taken[0]) + step)
        try:
            if value not in taken and typed(value, field) == value:
                return value
        except ValueError:
            pass
    return None
