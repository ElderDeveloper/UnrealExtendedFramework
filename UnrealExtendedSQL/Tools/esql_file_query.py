"""The query page on a version of an opened file: tables, keys, a run, and what a query costs.

The rules are those of esql_preview.py. A file has no contracts, no budgets and no game, so names, types and functions are free."""
from contextlib import closing, contextmanager
from functools import lru_cache
import json
import sqlite3

from esql_file import FULL_CHECK, broken_views, connect, relation, version_path, words
from esql_later import Later
from esql_preview import do_query_cost, do_query_preview
from esql_source import digest, quote, require

CHOICES = 501  # A key with more values is typed, not chosen.
KINDS = {"TEXT": "text", "JSON": "text", "INTEGER": "int64", "BOOLEAN": "int64", "REAL": "double", "BLOB": "bytes"}


class Rows(dict):
    """A table whose first rows are read when somebody needs them."""

    def __init__(self, path, title, columns, keys, types):
        super().__init__(columns=columns, keys=keys, types=types, storage="world")
        self.path, self.title = path, title

    def __missing__(self, field):
        require(field == "rows", field)
        self["rows"] = read_rows(self.path, self.title, self["columns"], self["keys"], CHOICES)
        return self["rows"]


def cells(row):
    """Typed cells that hold any value. A text with a zero byte is shown like binary data."""
    result = []
    for value in row:
        if value is None:
            result.append(dict(type="null", value=""))
        elif isinstance(value, bytes):
            result.append(dict(type="blob", value=value[:32].hex(), size=len(value)))
        else:
            kind = "text" if isinstance(value, str) else "real" if isinstance(value, float) else "integer"
            result.append(dict(type=kind, value=str(value).replace("\0", "\u2400")))
    return result


def read_rows(path, title, columns, keys, limit):
    with closing(connect(path, Later(None))) as db:
        order = f" ORDER BY {', '.join(map(quote, keys))}" if keys else ""
        return [cells(row) for row in db.execute(f"SELECT {', '.join(map(quote, columns))} FROM main.{quote(title)}{order} LIMIT {int(limit)}")]


@lru_cache(4)
def described(path, stamp):
    """What a version holds, without its rows and without counting them. A version never changes, so it is read once."""
    with closing(connect(path, Later(None))) as db:
        schema = [list(row) for row in db.execute("SELECT type,name,tbl_name,sql FROM main.sqlite_schema WHERE sql IS NOT NULL AND name NOT GLOB 'sqlite_*'")]
        objects = {(kind, title): sql for kind, title, _, sql in schema}
        lost, found = broken_views(db), {}
        for title, kind, without_rowid, strict in db.execute("SELECT name,type,wr,strict FROM pragma_table_list WHERE schema='main' AND name NOT GLOB 'sqlite_*' "
                                                             "ORDER BY type,name COLLATE NOCASE").fetchall():
            if kind in ("table", "view") and title and title not in lost:
                found[title] = relation(db, objects, title, kind, without_rowid, strict, counted=False)
    return schema, found


class FileSession:
    free = True
    source_files = {}

    def __init__(self, path, req):
        self.req, self.path = req, path
        schema, self.found = described(path, path.stat().st_mtime_ns)
        tables = {t: Rows(path, t, [c["name"] for c in r["columns"]], r["keys"], [c["declared"] for c in r["columns"]]) for t, r in self.found.items()}
        self.state, self.revision = dict(schema=schema, tables=tables), f"file {digest(str(path).encode())[:12]}"
        self.files = {"profile.json": json.dumps(dict(databases=dict(world=dict(tables=list(tables)))))}
        self.profile = {"databases": {}}

    def kind(self, column):
        """Text, whole number, real or bytes. An untyped column can hold anything, so it has none until the user chooses."""
        return "" if column["type"] == "BLOB" and not column["declared"] else KINDS.get(column["type"], "")

    def graph(self):
        tables = {}
        for title, info in self.found.items():
            fields = {c["name"]: dict(type=self.kind(c), nullable=not c["required"] and c["name"] != info["alias"]) for c in info["columns"]}
            tables[title] = dict(database="", fields=fields, keys=info["keys"], targets=[info["keys"]] if info["keys"] else [], links=[])
        for title, table, columns, target in self.references():
            pairs = [dict(left=a, right=b) for a, b in zip(columns, target)]
            tables[title]["links"].append(dict(table=table, pairs=pairs))
            tables[table]["links"].append(dict(table=title, pairs=[dict(left=p["right"], right=p["left"]) for p in pairs]))
        return tables

    def references(self):
        """Every foreign key whose table exists: (child, parent, columns, target)."""
        names, result = {t.lower(): t for t in self.found}, []
        for title, info in self.found.items():
            groups = {}
            for link in info["links"]:
                groups.setdefault(link["id"], []).append(link)
            for group in groups.values():
                parent = names.get(group[0]["target"].lower())
                keys = self.found[parent]["keys"] if parent else []
                target = [link["to"] or (keys[link["seq"]] if link["seq"] < len(keys) else "") for link in group]
                if parent and all(target):
                    result.append((title, parent, [link["from"] for link in group], target))
        return result

    def facts(self, table):
        refs = {columns[0]: dict(table=parent, column=target[0]) for child, parent, columns, target in self.references() if child == table and len(columns) == 1}
        info = self.found[table]
        return [dict(name=c["name"], type=c["type"], ref=refs.get(c["name"]), choices=None, required=c["required"] or c["name"] in info["keys"]) for c in info["columns"]]

    def copy(self, benchmark=False):
        path = self.path

        @contextmanager
        def opened(later=None):
            # An index can only be tried on a copy. A large file is read where it is.
            with closing(connect(path, later or Later(None))) as db:
                if path.stat().st_size <= FULL_CHECK:
                    with closing(sqlite3.connect(":memory:", isolation_level=None, check_same_thread=False)) as memory:
                        memory.execute("PRAGMA trusted_schema=OFF")
                        memory.deserialize(path.read_bytes())
                        if later:
                            later.db = memory
                        yield memory
                else:
                    yield db
        return opened

    def can_try_indexes(self):
        return self.path.stat().st_size <= FULL_CHECK


def visual_info(s):
    return dict(tables=s.graph(), designs={}, revision=s.revision)


def page(s):
    """The first rows as typed cells, for the choices of a filter."""
    table, limit = s.req["table"], s.req["limit"]
    require(table in s.found, f"{table} is no longer in this database.")
    require(type(limit) is int and 0 < limit <= 500, "Choose up to 500 rows per page.")
    info = s.state["tables"][table]
    return dict(table=table, columns=info["columns"], rows=read_rows(s.path, table, info["columns"], info["keys"], limit), revision=s.revision)


READS = dict(visual_info=visual_info, page=page, query_cost=do_query_cost, query_preview=do_query_preview)


def query(work, req, later):
    """One question of the query page about a version. do names it, ask holds what a project would get as the request."""
    require(req.get("do") in READS, f"Unknown query action {req.get('do')}")
    answer = READS[req["do"]](FileSession(version_path(work, req["version"]), req.get("ask", {})))
    return answer.call(later) if isinstance(answer, Later) else answer
