"""A compiled draft that stays open. An edit of some rows then costs its own size, not that of the project.

A publication uses it too if the generated files hold exactly the lines that their rows give (Session.canonical)."""
from contextlib import closing, suppress
import re
import sqlite3

from esql_checks import check_policies
from esql_json import validate_rows
from esql_relationships import validate as validate_relationships
import esql_rows as rows
from esql_schema import managed, structures
from esql_source import (apply_script, cell, contracts, decode, fork, guard, insert_head, insert_lines, inserts, labelled, lost_partner,
                         check_migrations, parents_first, parse, quote, require, rows_path, statements)
from esql_visual import verify_saved


def is_rows(path):
    return path.endswith(".rows.sql")


def path_table(path):
    """The table of a replication rule, None for any other file."""
    return path[len("policies/"):-len(".policy.json")] if path.startswith("policies/") else None


CONTRACT = ".contract.json"


def query_path(path):
    """queries/name for both files of a query, commands/name for those of a command, None for any other file."""
    base = path.removesuffix(CONTRACT).removesuffix(".sql")
    return base if path.startswith(("queries/", "commands/")) and path in (base + CONTRACT, base + ".sql") else None


def simple_query(base, files):
    """Both of its files or none, a name of its own, and no measurements. Else a full build finds the words for what is wrong."""
    folder, title = base.split("/")
    other = {"queries": "commands", "commands": "queries"}[folder]
    return ((base + ".sql" in files) == (base + CONTRACT in files) and '"fixtures"' not in files.get(base + CONTRACT, "")
            and f"{other}/{title}.sql" not in files)


def world_schema(db, files, tables):
    """The tables of the world as the game creates them. The text goes through db, which has the catalog attached."""
    return "".join(apply_script(db, files.get(f"schema/{t}.sql", files.get(f"schema/{t}.generated.sql")), "schema") for t in sorted(tables))


def made_views(script):
    """The views that a script makes."""
    with closing(sqlite3.connect(":memory:")) as db:
        for part in statements(script):
            with suppress(sqlite3.OperationalError):  # An index or a trigger needs its table. Only views count here.
                db.execute(part)
        return [name for name, in db.execute("SELECT name FROM sqlite_schema WHERE type='view'")]


def possible(files, state):
    """Without these, a row of the result depends on nothing but its own line in its own file."""
    if "sizes" in parse(files["profile.json"]):
        return False
    return not any(p.startswith("scripts/") or p == "seeds/benchmark.sql" or p.endswith(".contract.json") and '"fixtures"' in text
                   for p, text in files.items())


def words(sql):
    return set(re.findall(r"[\w$\x80-\uffff]+", sql.lower()))


def watched(state, scripted):
    """The names that a trigger can meet while a build runs. Only a full build knows what a change of such a table does.
    A build inserts rows and does nothing else, so a trigger of a table without rows never runs. scripted are the tables that
    seeds/world.sql uses."""
    found, views = set(), {}
    for kind, title, table, sql in state["schema"]:
        if kind == "view":
            views[title.lower()] = words(sql)
        elif kind == "trigger":
            info = state["tables"].get(table)
            found |= words(sql) if not info or info["rows"] or table in scripted else {table.lower()}
    while more := {word for view, used in views.items() if view in found for word in used} - found:
        found |= more
    return found


class Live:
    """Both databases as one connection, the world as main and the catalog beside it."""

    def __init__(self, files, state, world, usage, views, catalog):
        """state is what the databases will hold. Later states share its rows."""
        self.files = {p: text for p, text in files.items() if not is_rows(p)}
        self.state, self.world, self.usage, self.views = fork(state), world, usage, views
        self.db = sqlite3.connect(":memory:", isolation_level=None)
        self.db.execute("PRAGMA trusted_schema=OFF")
        self.db.execute("ATTACH ':memory:' AS catalog")
        self.db.deserialize(catalog, name="catalog")
        self.budget = parse(files["profile.json"]).get("budgets", {}).get("image_mb", 64) * 1024**2
        self.linked = any('"relationships"' in text for p, text in files.items() if p.startswith("columns/"))

    @classmethod
    def built(cls, files, built, state):
        """From a build a moment ago. Its state equals this one."""
        live = cls(files, state, built.world, built.usage, built.views, built.image)
        live.db.executescript(built.ddl)
        return live

    @classmethod
    def published(cls, files, state, image):
        """From the working file of the last publication, if neither it nor the source changed since. It was compiled from exactly
        these files, so only the names that each statement uses have to be found again."""
        profile = parse(files["profile.json"])
        tables = {t for t, info in state["tables"].items() if info.get("storage") == "world"}
        # The script of a world table can also make views. They stay with the world.
        own = {view for t in tables for view in made_views(files.get(f"schema/{t}.sql", ""))}
        world = [row for row in state["schema"] if row[2] in tables or row[1] in own]
        usage, views = {"seeds/world.sql": set()}, {}
        live = cls(files, state, world, usage, views, image)
        live.db.deserialize(image, name="main")
        for kind, name, table, _ in state["schema"]:
            if kind == "view":
                live.db.execute(f"DROP VIEW {'catalog' if name in own else 'main'}.{quote(name)}")
            elif kind == "table":
                live.db.execute(f"DROP TABLE {'catalog' if table in tables else 'main'}.{quote(name)}")
        for path, text in files.items():
            if path == "seeds/world.sql":
                guard(live.db, "script", used=usage[path])
                try:
                    for part in statements(text):
                        live.db.execute("EXPLAIN " + part)
                finally:
                    live.db.set_authorizer(None)
            elif path.startswith("views/"):
                views.update((name, path) for name in made_views(text))
        for view, path in views.items():
            guard(live.db, "read", used=usage.setdefault(path, set()))
            live.db.execute(f"SELECT * FROM {quote(view)} LIMIT 0").close()
            live.db.set_authorizer(None)
        for path, text in files.items():
            if path.startswith("checks/"):
                guard(live.db, "read", used=usage.setdefault(path, set()))
                live.db.execute("EXPLAIN " + text).close()
                live.db.set_authorizer(None)
        for folder in ("queries", "commands"):
            contracts(live.db, files, folder, profile, None, usage)
        return live

    def __del__(self):
        self.db.close()

    def move(self, files, state):
        """Bring the open databases to this state and check what changed. None means that only a full build can tell."""
        texts = {p: text for p, text in files.items() if not is_rows(p)}
        edits = [p for p in texts.keys() | self.files.keys() if texts.get(p) != self.files.get(p)]
        # None of these changes the tables or the rows. They only have to fit them.
        queries = {base for p in edits if (base := query_path(p)) and simple_query(base, texts)}
        fits = lambda p: query_path(p) in queries or path_table(p) in state["tables"] or p.startswith("migrations/")
        if state["schema"] != self.state["schema"] or not all(map(fits, edits)):
            return None
        check_migrations(texts)
        if any(map(path_table, edits)):
            check_policies(texts, state)
        usage = self.check_queries(queries, texts, state)
        changed = {}
        for table, info in state["tables"].items():
            old = self.state["tables"][table]
            if info["rows"] is old["rows"] or info == old:
                continue
            if info.get("seeded") or old.get("seeded"):
                return None
            changed[table] = old, info
        scripted = self.usage.get("seeds/world.sql", set())
        if changed.keys() & scripted:
            return None  # The script can read these rows.
        if changed and {table.lower() for table in changed} & watched(state, scripted):
            return None
        self.db.execute("SAVEPOINT edit")
        try:
            for table, (old, info) in changed.items():
                self.apply(table, old, info, files)
            self.check(changed, files, state)
        except BaseException:
            self.db.execute("ROLLBACK TO edit")
            self.db.execute("RELEASE edit")
            raise
        self.db.execute("RELEASE edit")
        self.files, self.usage = texts, usage
        self.state = fork(state)  # The caller goes on to change its own copy.
        return Moved(self, files, self.state)

    def check_queries(self, changed, files, state):
        """The tables that each statement uses, after the changed ones were read as a build reads them."""
        usage = {p: used for p, used in self.usage.items() if p.removesuffix(".sql") not in changed}
        for folder in ("queries", "commands"):
            own = {p: text for p, text in files.items() if p.startswith(folder + "/") and query_path(p) in changed}
            for path, text in own.items():
                if folder == "queries" and path.endswith(CONTRACT) and "visual" in parse(text):
                    verify_saved(path[len("queries/"):-len(CONTRACT)], state, files)
            contracts(self.db, own, folder, parse(files["profile.json"]), None, usage)
        return usage

    def apply(self, table, old, info, files):
        """Run the lines that differ and read the rows back. The text of the others was compiled before."""
        start, end = rows.split(old, info)[0]
        rows.drop_negative_zero(info, start, len(info["rows"]) - end)
        left, right = map(rows.index, rows.split(old, info)[1:])
        gone = [k for k, row in left.items() if right.get(k) != row]
        come = [k for k, row in right.items() if left.get(k) != row]
        where = " AND ".join(quote(c) + "=?" for c in info["keys"])
        bind = lambda k: [decode(v) for v in rows.key_cells(k)]
        self.db.executemany(f"DELETE FROM {quote(table)} WHERE {where}", map(bind, gone))
        path, head = rows_path(table, info), insert_head(table, info)
        for k in come:
            labelled(path, self.db.execute, insert_lines([right[k]], head, ");\n"))
        columns = ",".join(map(quote, info["columns"]))
        for k in come:
            stored = self.db.execute(f"SELECT {columns} FROM {quote(table)} WHERE {where}", bind(k)).fetchone()
            require(stored and [cell(v) for v in stored] == right[k], "Rebuild differs from intended schema or typed rows. No files published")
        validate_rows(table, info, [right[k] for k in come], files)

    def check(self, changed, files, state):
        """The references of every changed table and of the tables that refer to it, then the project's own rules."""
        known = structures(state)
        for table, info in state["tables"].items():
            database = "main" if info.get("storage") == "world" else "catalog"
            refs = known[table]["references"]
            if refs and (table in changed or any(ref["table"] in changed for ref in refs)):
                broken = self.db.execute(f"PRAGMA {database}.foreign_key_check({quote(table)})").fetchone()
                require(broken is None, broken and lost_partner(self.db, *broken))
            for ref in (managed(files, table) or {}).get("references", []):
                parent = state["tables"][ref["table"]]
                if parent.get("storage") == info.get("storage") or not {table, ref["table"]} & changed.keys():
                    continue
                given = " AND ".join(f"c.{quote(a)} IS NOT NULL" for a in ref["columns"])
                same = " AND ".join(f"p.{quote(b)}=c.{quote(a)}" for a, b in zip(ref["columns"], ref["target"]))
                lost = self.db.execute(f"SELECT {','.join('c.' + quote(a) for a in ref['columns'])} FROM {quote(table)} c WHERE {given} "
                                       f"AND NOT EXISTS (SELECT 1 FROM {quote(ref['table'])} p WHERE {same}) LIMIT 1").fetchone()
                require(not lost, lost and f"{table} refers to a missing row of {ref['table']}: "
                        + ", ".join(f"{c} = {v}" for c, v in zip(ref["columns"], lost)))
        if self.linked:
            validate_relationships(state, files)
        pages, size = (self.db.execute(f"PRAGMA catalog.{name}").fetchone()[0] for name in ("page_count", "page_size"))
        require(pages * size <= self.budget, "Catalog exceeds its image budget")
        for path, sql in files.items():
            if path.startswith("checks/"):
                guard(self.db, "read")
                try:
                    require(labelled(path, self.db.execute, sql).fetchone() is None, f"Failed check {path}")
                finally:
                    self.db.set_authorizer(None)


class Moved:
    """What a build returns, made from the open databases when somebody asks for it."""

    def __init__(self, live, files, state):
        self.live, self.files, self.state = live, files, state
        self.world, self.usage, self.views = live.world, live.usage, live.views

    @property
    def image(self):
        if self.live.state is not self.state:
            self.live.move(self.files, self.state)
        free, pages = (self.live.db.execute(f"PRAGMA catalog.{name}").fetchone()[0] for name in ("freelist_count", "page_count"))
        if free > pages // 10:  # Deleted rows leave empty pages, and this image goes into the working file.
            self.live.db.execute("VACUUM catalog")
        return self.live.db.serialize(name="catalog")

    @property
    def ddl(self):
        return "".join(self.world_scripts())

    @property
    def bundle(self):
        schema, seed = self.world_scripts()
        return {"World.sql": (schema or "\n").encode(), "seed.sql": seed.strip().encode()}

    def world_scripts(self):
        """The world's schema and its starting rows, as build writes them."""
        world = {t: info for t, info in self.state["tables"].items() if info.get("storage") == "world"}
        with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
            db.execute("ATTACH ':memory:' AS catalog")
            schema = world_schema(db, self.files, world)
            order = parents_first(db, world)
        return schema, "\n".join(statements(self.files.get("seeds/world.sql", ""))) + "\n" + "".join(
            inserts(t, world[t], " ON CONFLICT DO NOTHING") for t in order if not world[t].get("seeded"))
