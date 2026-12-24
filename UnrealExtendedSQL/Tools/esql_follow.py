"""Queries, views and scripts follow a renamed table or column. SQLite itself says which words of a text mean it:
a new text is right when it compiles to the same program as the old one did."""
from contextlib import closing
from copy import deepcopy
from itertools import combinations
import re
import sqlite3

from esql_schema import owners
from esql_source import apply_script, encoded, parse, quote, require, statements

# White space and comments, then parameters and numbers, names, and everything else.
WORDS = re.compile(r"""(?P<space>\s+|--[^\n]*|/\*.*?(?:\*/|$))|(?P<value>'(?:''|[^'])*'|[:@$][A-Za-z0-9_]+|[0-9][A-Za-z0-9_.]*)"""
                   r"""|(?P<name>"(?:""|[^"])*"|`(?:``|[^`])*`|\[[^\]]*\]|[A-Za-z_\x80-\uffff][A-Za-z0-9_$\x80-\uffff]*)|(?P<sign>.)""", re.S)
CLAUSES = {"select", "from", "where", "group", "order", "having", "limit", "returning", "set", "values", "on", "into", "window",
           "union", "except", "intersect"}
# A name after any other name is an alias without its AS.
BEFORE = CLAUSES | {"distinct", "all", "and", "or", "not", "by", "when", "then", "else", "case", "between", "in", "like", "glob", "is", "exists",
                    "join", "update", "offset", "collate", "escape", "filter", "over", "partition", "do"}
FOLDERS = ("scripts/", "seeds/world.sql", "seeds/benchmark.sql", "queries/", "commands/", "checks/")  # In the order of the build.
SCRATCH = "esql_moved"


def connect():
    # EXPLAIN never notices that the schema changed, so a statement must not come from the cache.
    db = sqlite3.connect(":memory:", isolation_level=None, cached_statements=0)
    db.execute("PRAGMA trusted_schema=OFF")
    return db


def sources(files, *folders):
    return [path for folder in folders for path in sorted(files) if path.startswith(folder) and path.endswith(".sql")]


def tables_of(files, kind, db, changes):
    """The tables of one database without rows, after some renames."""
    own = owners(files)
    for table in sorted(t for t in own if own[t] == kind):
        apply_script(db, files.get(f"schema/{table}.sql", files.get(f"schema/{table}.generated.sql", "")), "schema")
    for table, change in changes:
        if own[table] == kind:
            db.execute(f"ALTER TABLE {quote(table)} RENAME {change}")
    return db


def joined(files, catalog, changes=()):
    """Both databases as the game attaches them."""
    db = connect()
    db.execute("ATTACH ':memory:' AS catalog")
    db.deserialize(catalog.serialize(), name="catalog")
    return tables_of(files, "world", db, changes)


def program(db, text):
    """What SQLite runs for every statement. The number of schema changes is the only part that a rename alone changes."""
    names = dict.fromkeys(re.findall(r"[:@$](\w+)", text))
    return [[(op, a, b, 0 if op == "Transaction" else c) for _, op, a, b, c, *_ in db.execute("EXPLAIN " + part, names)]
            for part in statements(text)]


def shape(db, text):
    """Runs a file with views. Returns what its views and indexes mean, and the names that the views give to their columns."""
    known = {row[0] for row in db.execute("SELECT name FROM sqlite_schema")}
    apply_script(db, text, "schema")
    result = []
    for kind, title in db.execute("SELECT type,name FROM sqlite_schema ORDER BY rowid").fetchall():
        if title in known:
            continue
        if kind == "view":
            result.append([row[1] for row in db.execute("SELECT * FROM pragma_table_info(?)", (title,))])
            result.append(program(db, f"SELECT * FROM {quote(title)};"))
        elif kind == "index":
            result.append(db.execute("SELECT cid,coll FROM pragma_index_xinfo(?)", (title,)).fetchall())
    return result


def words(text):
    return [(match.lastgroup, match[0]) for match in WORDS.finditer(text)]


def bare(word):
    """The name that a word stands for."""
    return word[1:-1].replace(word[0] * 2, word[0]) if word[0] in "\"`" else word[1:-1] if word[0] == "[" else word


def places(text, old, is_table):
    """Every word that can mean the table or column, whether it names a result, and its group. Words with the same owner,
    or in the same clause of the same query, mean the same thing."""
    tokens = words(text)
    solid = [i for i, (kind, _) in enumerate(tokens) if kind != "space"]

    def at(n):
        return tokens[solid[n]] if 0 <= n < len(solid) else ("", "")

    def plain(n):
        kind, word = at(n)
        return word.lower() if kind == "name" and word[0] not in "\"`[" else word if kind == "sign" else ""

    found, clause = [], [""]
    for n, i in enumerate(solid):
        word = plain(n)
        if word == "(":
            clause.append("")
        elif word == ")" and len(clause) > 1:
            clause.pop()
        elif word in CLAUSES:
            clause[-1] = word
        if tokens[i][0] != "name" or bare(tokens[i][1]).lower() != old.lower() or plain(n - 1) == "as" or (
                at(n - 1)[0] in ("name", "value") and plain(n - 1) not in BEFORE or plain(n - 1) == ")"):
            continue
        after = plain(n + 1)
        owner = bare(at(n - 2)[1]).lower() if plain(n - 1) == "." and at(n - 2)[0] == "name" else ""
        if is_table:
            found.append((i, "db " + owner if owner else "owner" if after == "." else "", False))
        elif after not in (".", "(") and not at(n + 1)[1].startswith("'"):
            first = n
            while plain(first - 1) == "." and at(first - 2)[0] == "name":
                first -= 2
            before = plain(first - 1)
            alone = after in CLAUSES or after in (",", ";", ")", "")
            depth, part = next(((d, c) for d, c in reversed(list(enumerate(clause))) if c), (0, ""))
            found.append((i, owner or f"{part} {depth}", clause[-1] in ("select", "returning") and alone and before in (",", "select", "distinct", "all", "returning")))
    return tokens, found


def rewrite(tokens, found, chosen, new, quoted):
    result = [word for _, word in tokens]
    for i, group, is_result in found:
        if group in chosen:
            word = result[i]
            end = "]" if word[0] == "[" else word[0]
            fresh = word[0] + new + end if word[0] in "\"`[" else quote(new) if quoted else new
            result[i] = fresh + (" AS " + word if is_result else "")  # A result keeps its name.
    return "".join(result)


def follow(text, old, new, is_table, wanted, meaning):
    """A text that means the same as before under the new name. None when there is none."""
    tokens, found = places(text, old, is_table)
    groups = sorted({group for _, group, _ in found})
    sizes = range(len(groups) + 1) if len(groups) <= 10 else ()
    choices = [chosen for size in sizes for chosen in combinations(groups, size)]
    if not is_table:  # A column's own name is clearer than a result that happens to have it. Sorting goes by the result.
        solid = [word.lower() for kind, word in tokens if kind != "space"]
        named = any(a == "as" and bare(b) == old.lower() for a, b in zip(solid, solid[1:]))
        choices.sort(key=lambda chosen: (len([g for g in groups if g not in chosen and not (named and g.startswith("order "))]), len(chosen)))
    for quoted in (False, True):
        for chosen in choices:
            candidate = rewrite(tokens, found, chosen, new, quoted)
            try:
                if meaning(candidate) == wanted:
                    return candidate
            except (sqlite3.Error, ValueError):
                continue
    return None


def follow_check(text, columns, known):
    """A condition of a table under the new names of its columns. None when it needs a column that is gone.
    Every name in it that is no function is a column, so nothing has to be tried."""
    tokens = words(text)
    solid = [i for i, (kind, _) in enumerate(tokens) if kind != "space"]
    known = {column.lower(): column for column in known}
    result = [word for _, word in tokens]
    for n, i in enumerate(solid):
        column = known.get(bare(tokens[i][1]).lower()) if tokens[i][0] == "name" else None
        if column is None or n + 1 < len(solid) and tokens[solid[n + 1]][1] in ("(", "."):
            continue
        if column not in columns:
            return None
        if columns[column] != column:
            result[i] = quote(columns[column])
    return "".join(result)


def names_it(text, old):
    return any(kind == "name" and bare(word).lower() == old.lower() for kind, word in words(text))


def hides(text, old):
    """SQLite reads the body of a trigger only when it runs, so a wrong name in it would stay unnoticed."""
    return bool(re.search(r"(?i)\btrigger\b", text)) and names_it(text, old)


def step(files, table, old, new, done):
    """One rename. old is None for the table itself. done holds the renames before this one. Returns the changed texts."""
    word, is_table = old or table, old is None
    change = (table, f"TO {quote(new)}" if is_table else f"COLUMN {quote(old)} TO {quote(new)}")
    reason = f"{table if is_table else f'{table}.{old}'} is used by {{}} in a way that the editor cannot rewrite. Take it out of these files first"
    result = {}
    stuck = [path for path in sources(files, "schema/") if not path.endswith(".generated.sql") and hides(files[path], word)]

    def update(path, wanted, meaning):
        text = follow(files[path], word, new, is_table, wanted, meaning)
        if text is None or hides(files[path], word):
            stuck.append(path)
        elif text != files[path]:
            result[path] = text

    with closing(tables_of(files, "catalog", connect(), done)) as before, closing(tables_of(files, "catalog", connect(), [*done, change])) as after:
        for path in sources(files, "views/"):
            wanted = shape(before, files[path])

            def attempt(text):
                found = None
                after.execute("SAVEPOINT attempt")
                try:
                    found = shape(after, text)
                    return found
                finally:  # The right text stays, because later views can read these.
                    if found != wanted:
                        after.execute("ROLLBACK TO attempt")
                    after.execute("RELEASE attempt")
            update(path, wanted, attempt)
        require(not stuck, reason.format(", ".join(stuck)))
        with closing(joined(files, before, done)) as old_game, closing(joined(files, after, [*done, change])) as new_game:
            for path in sources(files, *FOLDERS):
                if names_it(files[path], word) and not is_visual(files, path):
                    update(path, program(old_game, files[path]), lambda text: program(new_game, text))
    require(not stuck, reason.format(", ".join(stuck)))
    return change, result


def rename(files, table, columns, new_table="", unused=()):
    """The new text of every file that names a renamed table or column. columns maps old names to new ones.
    unused columns go away in the same edit and leave their names to others."""
    texts, done = dict(files), []
    waiting = {column: f"{SCRATCH}_{n}" for n, column in enumerate(unused) if column in columns.values()}
    waiting.update((a, b) for a, b in columns.items() if a != b)
    final = {}
    while waiting:
        old = next((a for a, b in waiting.items() if b not in waiting), None)
        if old is None:  # Two columns take each other's name.
            old = next(iter(waiting))
            final[SCRATCH] = waiting[old]
            waiting[old] = SCRATCH
        new = waiting.pop(old)
        change, changed = step(texts, table, old, new, done)
        done.append(change)
        texts.update(changed)
        if new in final:
            waiting[new] = final.pop(new)
    if new_table and new_table != table:
        texts.update(step(texts, table, None, new_table, done)[1])
    return {path: text for path, text in texts.items() if text != files[path]}


def users(files, table, columns):
    """The files that use each column, also through a view. They no longer mean the same once the column has another name."""
    result = {}
    with closing(tables_of(files, "catalog", connect(), ())) as catalog:
        views = {}
        for path in sources(files, "views/"):
            known = {row[0] for row in catalog.execute("SELECT name FROM sqlite_schema")}
            apply_script(catalog, files[path], "schema")
            views.update((row[0], path) for row in catalog.execute("SELECT name FROM sqlite_schema WHERE type<>'table'") if row[0] not in known)
        with closing(joined(files, catalog)) as db:
            db.execute("PRAGMA legacy_alter_table=ON")  # A view that breaks is an answer here and no error.
            own = ("catalog." if owners(files)[table] == "catalog" else "") + quote(table)
            texts = sources(files, *FOLDERS)
            reads = {title: f"SELECT * FROM catalog.{quote(title)};" for title, in db.execute("SELECT name FROM catalog.sqlite_schema WHERE type='view'")}
            shown = {title: program(db, sql) for title, sql in reads.items()}
            for column in columns:
                paths = [path for path in texts if names_it(files[path], column)]
                wanted = {path: program(db, files[path]) for path in paths}
                before = dict(db.execute("SELECT name,sql FROM catalog.sqlite_schema"))
                db.execute("SAVEPOINT probe")
                db.execute(f"ALTER TABLE {own} RENAME COLUMN {quote(column)} TO {SCRATCH}")
                found = {views[title] for title, sql in db.execute("SELECT name,sql FROM catalog.sqlite_schema") if title in views and sql != before[title]}
                found.update(views[title] for title, sql in reads.items() if not same(db, sql, shown[title]))
                found.update(path for path in paths if hides(files[path], column) or not same(db, files[path], wanted[path]))
                db.execute("ROLLBACK TO probe")
                db.execute("RELEASE probe")
                if found:
                    result[column] = sorted(found)
    return result


def same(db, text, wanted):
    try:
        return program(db, text) == wanted
    except sqlite3.Error:
        return False


# A visual query is a graph. It follows by its names, and its SQL is written again.


def is_visual(files, path):
    contract = files.get(path[:-len(".sql")] + ".contract.json", "") if path.startswith("queries/") else ""
    return '"visual"' in contract and isinstance(parse(contract).get("visual"), dict)


def redraw(files, state, source, table, columns):
    """The files of every visual query that reads a changed table. Its pins must stay as they are, because Blueprints use them."""
    from esql_visual import compile_design, existing, relations, sides_of
    result, tables = {}, None
    for identity, design in sorted(existing(files).items()):
        sides = {side: name for side, (_, name) in sides_of(design).items()}
        if source not in sides.values():
            continue
        design = deepcopy(design)

        def renamed(item, key, side):
            if sides[side] == source:
                item[key] = columns.get(item[key], item[key])
        for item in design.get("columns", []) + design.get("filters", []):
            renamed(item, "column", item.get("side", "left"))
        for join in [design["join"], *design.get("joins", [])] if design.get("join") else []:
            for pair in join["pairs"]:
                renamed(pair, "left", join.get("from", "left"))
                renamed(pair, "right", join.get("side", "right"))
            if join["table"] == source:
                join["table"] = table
        if sides["left"] == source:
            design["table"] = table
        path = f"queries/{identity}"
        saved = parse(files[path + ".contract.json"])
        tables = tables or relations(renewed(files, state), files)
        try:
            made = compile_design(design, tables)
        except ValueError as exc:
            raise ValueError(f"{path}.sql uses {source}. {exc}. Change the query first") from exc
        for old, new in zip(saved["parameters"] + saved["columns"], made["contract"]["parameters"] + made["contract"]["columns"]):
            require(old["type"] == new["type"], f"{path}.sql has the Blueprint pin {old.get('alias', old.get('name'))} as {old['type'].strip('?')}, "
                    f"and this change makes it {'optional ' * new['type'].endswith('?')}{new['type'].strip('?')}. Change the query first")
        result[path + ".sql"] = made["sql"]
        result[path + ".contract.json"] = encoded(made["contract"]).decode()
    return {path: text for path, text in result.items() if text != files[path]}


def renewed(files, state):
    """The state with the tables that the files describe now. Queries need nothing else of a schema."""
    with closing(tables_of(files, "catalog", connect(), ())) as catalog, closing(joined(files, catalog)) as db:
        rows = [list(row) for name in ("catalog", "main") for row in db.execute(
            f"SELECT type,name,tbl_name,sql FROM {name}.sqlite_schema WHERE name NOT GLOB 'sqlite_*'")]
    return dict(state, schema=sorted(rows, key=lambda row: row[:2]))
