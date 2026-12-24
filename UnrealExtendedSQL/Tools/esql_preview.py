"""What the query page asks while somebody writes a query: its SQL and inputs, a short run, its cost, and its contract when it is saved."""
import re
import sqlite3
from time import perf_counter

from esql_contract import contract_text
from esql_later import Later
from esql_query import budget, checked, checked_default, private, workspace
from esql_schema import managed, owners
from esql_source import cell, decode, encoded, file_id, guard, name, parse, quote, require, statements
from esql_visual import baseline, compile_design, relations, sides_of

# A run shows this much, then it stops. The HTML editor has the same limits.
ROWS, LETTERS, SECONDS = 200, 256_000, 4
FRAME_ROWS, CHOICES = 100, 500
KINDS = {"TEXT": "text", "JSON": "text", "INTEGER": "int64", "INT": "int64", "BOOLEAN": "bool", "REAL": "double", "BLOB": "bytes"}
SHOWN = {"text": "TEXT", "int64": "INTEGER", "int32": "INTEGER", "bool": "BOOLEAN", "double": "REAL", "bytes": "BLOB"}
TITLES = {"text": "String", "int64": "Int64", "int32": "Int32", "bool": "Boolean", "double": "Double", "bytes": "Bytes"}
CELLS = {"text": "text", "int64": "integer", "int32": "integer", "bool": "integer", "double": "real", "bytes": "blob"}
READS, WRITES = ("SELECT", "WITH", "VALUES"), ("INSERT", "UPDATE", "DELETE", "REPLACE")
RESERVED = ("scratch", "json_path")

# SQL split at comments, texts and quoted names. The pieces with an even index are code.
_OTHER = re.compile(r"""(--[^\n]*|/\*[\s\S]*?(?:\*/|\Z)|'(?:''|[^'])*'|"(?:""|[^"])*"|`(?:``|[^`])*`|\[[^\]]*\])""")
_PARAMETER = re.compile(r":([A-Za-z_]\w*)", re.A)


def pieces(sql):
    return _OTHER.split(sql)


def parameter_names(sql):
    return list(dict.fromkeys(m for part in pieces(sql)[::2] for m in _PARAMETER.findall(part)))


def without_parameters(sql):
    return "".join(part if i % 2 else _PARAMETER.sub("NULL", part) for i, part in enumerate(pieces(sql)))


def first_word(sql):
    found = re.match(r"(?:\s|;|--[^\n]*(?:\n|$)|/\*[\s\S]*?\*/)*([a-z]+)", sql, re.I)
    return found[1].upper() if found else ""


def next_id(prefix, used):
    """An ID never passes to another pin, so the next one follows the highest that was ever used."""
    numbers = [int(i[len(prefix):]) for i in used if re.fullmatch(prefix + r"\d+", i)]
    used.append(f"{prefix}{max([0, *numbers]) + 1:02d}")
    return used[-1]


def refusal(exc):
    """What SQLite's refusal means for somebody who writes a query."""
    text = str(exc)
    function = re.search(r"(?:not authorized to use|no such) function: (\w+)", text)
    if function:
        return f"The game has no SQL function {function[1]}."
    return "A query only reads. Save it as a command to change data." if text.startswith("not authorized") else text


class Query:
    """The query of a request: a graph, or SQL with the contract that belongs to it if there is one."""

    def __init__(self, s):
        self.s, self.design, self.problem, self.known = s, None, "", {}
        if "design" in s.req:
            problems = []
            identity, tables = s.req["design"]["id"] if s.free else name(s.req["design"]["id"]), s.graph()
            before = None if s.free else baseline(identity, s.source_files, s.files, tables)
            compiled = compile_design(s.req["design"], tables, before, problems=problems, free=s.free)
            self.design, self.sql, self.contract = compiled["design"], compiled["sql"], compiled["contract"]
            self.problem = problems[0] if problems else ""
        else:
            self.sql, self.contract = s.req["sql"], s.req.get("contract")
            require(isinstance(self.sql, str) and "\0" not in self.sql and len(self.sql.encode()) <= 65536, "The SQL is longer than 64 kB")
        self.write = (self.contract or {}).get("mode") == "write"
        rules = self.design.get("filters", []) if self.design else []
        self.inputs = [self.input(n) for n in ([f["name"] for f in rules if "name" in f] if self.design else parameter_names(self.sql))]

    def tables(self):
        """In the order of the project."""
        return [t for t in owners(self.s.files) if t in self.s.state["tables"]]

    def facts(self, table):
        """What the project says about each column of a table."""
        if table not in self.known:
            self.known[table] = {c["name"]: c for c in self.s.facts(table)}
        return self.known[table]

    def key_of(self, table):
        info = self.s.state["tables"].get(table)
        return (table, info["keys"][0]) if info and len(info["keys"]) == 1 else None

    def target(self, parameter):
        """The column whose values an input takes, and the filter of the graph that uses it. SQL tells it only by the name."""
        if self.design:
            rule = next(f for f in self.design["filters"] if f.get("name") == parameter)
            return (sides_of(self.design)[rule.get("side", "left")][1], rule["column"]), rule
        if self.s.free:
            return None, None  # Names say nothing about each other in a file that somebody else made.
        hit = self.key_of(parameter) or self.key_of(re.sub("_id$", "", parameter))
        hit = hit or next(((t, parameter) for t in self.tables() if self.facts(t).get(parameter, {}).get("ref")), None)
        return hit or next(((t, parameter) for t in self.named_tables() if parameter in self.facts(t)), None), None

    def input(self, parameter):
        """How the page asks for one value: its type, its choices and what it holds before somebody changes it."""
        s = self.s
        at, rule = self.target(parameter)
        fact = self.facts(at[0])[at[1]] if at else None
        pin = next((p for p in (self.contract or {}).get("parameters", []) if p["name"] == parameter), None)
        given = s.req.get("values", {})
        if pin:
            kind = pin["type"].removesuffix("?")
        elif fact:
            kind = KINDS.get(fact["type"], "text")
        else:
            kind = "int64" if re.fullmatch(r"\s*[+-]?\d+\s*", given.get(parameter) or "") else "text"
        choices = None
        if kind == "bool" or rule and fact["type"] == "BOOLEAN":
            choices = [["0", "False"], ["1", "True"]]
        elif fact and not (rule and rule["op"] == "LIKE"):
            source = (fact["ref"]["table"], fact["ref"]["column"]) if fact["ref"] else at if self.key_of(at[0]) == at else None
            if source and 0 < len(s.state["tables"][source[0]]["rows"]) <= CHOICES:
                choices = self.labelled(*source)
            elif fact["choices"]:
                choices = [[c, c] for c in fact["choices"]]
        if parameter in given:
            value = given[parameter]
        elif pin and "default" in pin:
            default = checked_default(pin)
            value = None if default["type"] == "null" else default["value"]
        elif choices:
            value = choices[0][0]
        else:
            value = (self.first_value(*at) if rule else None) or ("0" if kind in ("int64", "int32", "double") else "")
        return dict(name=parameter, type=kind, optional=bool(pin) and pin["type"].endswith("?"), choices=choices, value=value)

    def labelled(self, table, column):
        info = self.s.state["tables"][table]
        label = parse(self.s.files.get(f"columns/{table}.json", "{}")).get("label")
        at = info["columns"].index(column)
        shown = info["columns"].index(label) if label in info["columns"] else at
        return [[row[at]["value"], row[at if row[shown]["type"] == "null" else shown]["value"]] for row in info["rows"]]

    def first_value(self, table, column):
        info = self.s.state["tables"][table]
        value = info["rows"][0][info["columns"].index(column)] if info["rows"] else cell(None)
        return None if value["type"] in ("null", "blob") else value["value"]

    def values(self):
        """The inputs as SQLite takes them."""
        result = {}
        for item in self.inputs:
            kind, text = item["type"], item["value"]
            if text is None:
                require(item["optional"] or not self.contract, f":{item['name']} cannot be NULL.")
                result[item["name"]] = None
                continue
            try:
                value = decode(dict(type=CELLS[kind], value=text if kind == "text" else text.strip().removeprefix("+")))
                require((kind != "bool" or value in (0, 1)) and (kind != "int32" or -2**31 <= value < 2**31), "")
            except ValueError:
                raise ValueError(f"Enter a valid {TITLES[kind]} for :{item['name']}.") from None
            result[item["name"]] = value
        return result

    def reply(self, **more):
        graph = dict(design=self.design, contract=self.contract) if self.design else {}
        return {"sql": self.sql, "inputs": self.inputs, "problem": self.problem, "revision": self.s.revision, **graph, **more}

    # The contract of SQL

    def named_tables(self):
        """Every table whose name occurs in the SQL."""
        words = set(re.findall(r"\w+", re.sub(r"--[^\n]*|/\*[\s\S]*?(?:\*/|\Z)|'(?:''|[^'])*'", " ", self.sql)))
        return [t for t in self.tables() if t in words]

    def describe(self, columns=(), declared=(), rows=()):
        """The pins for this SQL. A known pin keeps its ID and type. A new one gets the type of its column, else of its values."""
        old = self.contract or {}
        used = [p["id"] for p in old.get("parameters", []) + old.get("columns", [])]
        kept = {p["name"]: p for p in old.get("parameters", [])}
        parameters = [kept.get(i["name"]) or dict(id=next_id("in_", used), name=i["name"], type=i["type"]) for i in self.inputs]
        kept = {p["alias"]: p for p in old.get("columns", [])}
        outer = re.search(r"\b(?:LEFT|RIGHT|FULL)\b", " ".join(pieces(self.sql)[::2]), re.I)
        outputs = []
        for i, (alias, kind) in enumerate(zip(columns, declared)):
            require(self.s.free or re.fullmatch("[a-z][a-z0-9_]{0,63}", alias), f"Name the output {alias} with AS and a lower_case name.")
            if alias in kept:
                outputs.append(kept[alias])
                continue
            seen = {row[i]["type"] for row in rows} - {"null"}
            # SQLite calls a column without a type BLOB. A declared type counts only if the values agree with it.
            if kind == "BLOB" or seen - {CELLS.get(KINDS.get(kind))}:
                kind = ""
            facts = [self.facts(t)[alias] for t in self.named_tables() if alias in self.facts(t)] if kind or seen == {"blob"} else []
            shown = facts[0]["type"] if facts and all(f["type"] == facts[0]["type"] for f in facts) else kind
            pin = dict(id=next_id("out_", used), alias=alias, type=KINDS.get(shown) or (
                "double" if "real" in seen else "int64" if "integer" in seen else "bytes" if seen == {"blob"} else "text"))
            if not facts or outer or not all(f["required"] for f in facts):
                pin["type"] += "?"
            if shown == "JSON":
                pin["pin"] = "json"
            outputs.append(pin)
        return parameters, outputs


def declared_types(db, sql, count):
    """A view reports the declared type of every plain column, and nothing for an expression."""
    try:
        db.execute("CREATE TEMP VIEW esql_describe AS " + re.sub(r";\s*$", "", without_parameters(sql).strip()))
        found = [row[0].upper() for row in db.execute("SELECT type FROM pragma_table_xinfo('esql_describe') ORDER BY cid")]
        db.execute("DROP VIEW temp.esql_describe")
    except sqlite3.Error:
        found = []
    return found if len(found) == count else [""] * count


# A short run


def shown_cell(value):
    if isinstance(value, bytes):
        return dict(type="blob", value=value[:32].hex(), size=len(value))
    return cell(value.replace("\0", "\u2400") if isinstance(value, str) else value)


def single(sql):
    word = first_word(sql)
    require(word, "Enter a single query that returns columns.")
    require(word not in WRITES, "A query only reads. Save it as a command to change data.")
    require(word in READS, "Start a query with SELECT, WITH or VALUES.")
    parts = list(statements(sql))
    require(len(parts) == 1, "Run one statement at a time.")
    return parts[0]


def read(db, sql, values, every, stop):
    """The first rows, and how often SQLite reported progress."""
    calls = 0

    def progress():
        nonlocal calls
        calls += 1
        return perf_counter() > stop

    db.set_progress_handler(progress, every)
    try:
        cursor = db.execute(sql, values)
        rows, size, more = [], 0, False
        for row in cursor:
            cells = [shown_cell(v) for v in row]
            size += sum(len(f"BLOB · {c['size']} bytes" if "size" in c else c["value"]) for c in cells)
            if len(rows) >= ROWS or size > LETTERS:
                more = True
                break
            rows.append(cells)
        return [d[0] for d in cursor.description or ()], rows, more, calls
    except sqlite3.OperationalError as exc:
        require("interrupted" not in str(exc) or perf_counter() <= stop, f"Preview stopped at the {SECONDS} second limit.")
        raise
    finally:
        db.set_progress_handler(None, 0)


def run_query(db, sql, values, plan=False, phase="query"):
    """Run a query within the limits. The steps are exact below a million, else rounded to a thousand."""
    sql = ("EXPLAIN QUERY PLAN " if plan else "") + single(sql)
    db.text_factory = lambda raw: raw.decode("utf-8", "replace")
    guard(db, phase)
    try:
        start = perf_counter()
        columns, rows, more, calls = read(db, sql, values, 1000, start + SECONDS)
        elapsed, steps = (perf_counter() - start) * 1000, calls * 1000
        if steps < 1_000_000:
            steps = read(db, sql, values, 1, start + 3 * SECONDS)[3]
    except sqlite3.DatabaseError as exc:
        if "interrupted" in str(exc):
            raise
        raise ValueError(refusal(exc)) from exc
    finally:
        db.set_authorizer(None)
    return dict(columns=columns, rows=rows, more=more, steps=steps, elapsed_ms=round(elapsed, 2))


def mismatches(pins, rows):
    """Where the values differ from the contract, one sentence for each pin."""
    found = {}
    for row in rows:
        for pin, value in zip(pins, row):
            if pin["id"] not in found and pin["type"].strip("?") and "size" not in value:
                try:
                    checked(pin, decode(value))
                except ValueError as exc:
                    found[pin["id"]] = str(exc)
    return found


def limits(contract, profile, write=False):
    """The budget of a query, also of one whose budget cannot be saved yet."""
    spec = dict(contract, id=contract.get("id", ""), mode="write" if write else "read")
    try:
        return budget(spec, profile)
    except ValueError:
        frame = spec.get("budget", {}).get("class") == "frame"
        return budget(dict(spec, budget={"class": "frame", "fixtures": [{}]} if frame else {"class": "command" if write else "interaction"}), profile)


def output_type(pin):
    kind = pin["type"].removesuffix("?")
    return ("JSON" if pin.get("pin") == "json" else SHOWN.get(kind, "computed")) + pin["type"][len(kind):]


def do_query_preview(s):
    """Run the query of the page on a private copy of the draft. A command is rehearsed and taken back."""
    query = Query(s)
    if query.write:
        return rehearse(s, query)
    values, plan = query.values(), bool(s.req.get("plan"))
    # The slow part runs in a thread of its own. Take everything of the session before.
    open_copy, profile, free = s.copy(bool(s.req.get("benchmark"))), s.profile, s.free

    def work(later):
        with open_copy(later) as db:
            result = run_query(db, query.sql, values, plan, "read" if free else "query")
            columns = result["columns"]
            if plan:  # Without "notused", which holds nothing for people.
                rows = [[c for i, c in enumerate(row) if i != 2] for row in result["rows"]]
                return query.reply(**dict(result, rows=rows, columns=[dict(name=c, type="") for c in ("id", "parent", "detail")]), plan=True)
            contract, problem = query.contract or {}, query.problem
            if not query.design:
                try:
                    parameters, outputs = query.describe(columns, declared_types(db, query.sql, len(columns)), result["rows"])
                    contract = dict(contract, parameters=parameters, columns=outputs)
                except ValueError as exc:
                    contract, problem = dict(contract, columns=[]), "" if free else str(exc)
            pins = contract.get("columns", [])
            pins = pins if len(pins) == len(columns) else []
            types = [output_type(p) for p in pins] or [""] * len(columns)
            return query.reply(**dict(
                result, problem=problem, contract=contract, wrong=mismatches(pins, result["rows"]), plan=False,
                budget=limits(contract, profile),
                columns=[dict(name=c, type=t) for c, t in zip(columns, types)]))

    return Later(work)


def rehearse(s, query):
    """The text on the page takes the place of the saved one, so all checks of a build come first."""
    identity = name(query.contract["id"])
    values = {k: cell(v) for k, v in query.values().items()}
    path = f"commands/{identity}"
    s.files = dict(s.files, **{path + ".sql": closed(query.sql), path + ".contract.json": encoded(query.contract).decode()})
    image, ddl = s.built().image, s.built().ddl
    request = dict(id=identity, params=values, limit=ROWS, benchmark=bool(s.req.get("benchmark")))

    def work(later):
        result = workspace("query_run", request, s.state, s.files, image, ddl, s.revision, later)
        return query.reply(**dict(result, columns=[dict(name=p["alias"], type=output_type(p)) for p in result["columns"]]))

    return Later(work)


# What it costs


def plan_steps(db, sql, names):
    return [row[3] for row in db.execute("EXPLAIN QUERY PLAN " + sql, dict.fromkeys(names, 0))]


def cost_problems(steps, writes, sql, aliases, known, views):
    """What a plan says about a query that should run in every frame. The HTML editor has the same rules (costProblems)."""
    # The plan of a view uses the names inside of the view.
    text = " ".join([sql, *(body for view, body in views.items() if re.search(rf"\b{view}\b", sql, re.I))])
    if writes:
        return ["It changes data. A change is a command and runs on the writer."]
    if first_word(sql) not in READS:
        return ["It is not a query."]

    def source(alias):
        if aliases:
            return aliases.get(alias, alias)
        found = re.fullmatch(r"\w+", alias, re.A) and re.search(
            r'\b(?:from|join)\s+(?:"?\w+"?\s*\.\s*)?(?:"([^"]+)"|(\w+))\s+(?:as\s+)?"?' + alias + r'"?(?!\w)', text, re.I | re.A)
        return found[1] or found[2] if found else alias

    def label(alias):
        return source(alias) if source(alias) in known else f"the table that the plan calls {alias}"

    built = {m[1] for m in (re.match(r"(?:CO-ROUTINE|MATERIALIZE) (.+)$", step) for step in steps) if m}  # Few rows are left of these.
    # Words in comments, texts and quoted names do not count. A limit above the frame limit does not help.
    bare = " ".join(pieces(sql)[::2])
    last = re.search(r"\bLIMIT\s+(\d+)\s*;?\s*$", bare, re.I)
    limit = bool(last) and 0 < int(last[1]) <= FRAME_ROWS
    # Only a plain list stops at its LIMIT. A filter, a group or a total reads on.
    stops = limit and not re.search(
        r"\b(?:WHERE|ON|USING|NATURAL|GROUP|HAVING|DISTINCT|OVER)\b|"
        r"\b(?:count|sum|total|avg|min|max|group_concat|string_agg|jsonb?_group_\w+)\s*\(", bare, re.I) and not any("TEMP B-TREE" in x for x in steps)
    found = []
    for step in steps:
        scan = re.match(r"SCAN (.+?)(?= USING | VIRTUAL TABLE | LEFT-JOIN|$)", step)
        if scan and not re.search("VIRTUAL TABLE|CONSTANT ROW|VALUES CLAUSE", step):
            if not (scan[1] in built or source(scan[1]) in built or stops):
                found.append(f"It reads every row of {label(scan[1])}.")
        elif re.match(r"SEARCH (?!.* USING )", step):  # max() and min() without an index still read the whole table.
            found.append(f"It reads every row of {label(step[7:])}.")
        elif re.match(r"SEARCH .*[<>]\?\)", step) and not limit:
            found.append("It reads a range. The widest values can match many rows.")
        elif re.search("USE TEMP B-TREE FOR (?:LAST|RIGHT PART)", step):
            found.append("It sorts rows that share a value.")
        elif "TEMP B-TREE" in step:
            found.append("It sorts or groups the result in temporary memory.")
        elif "AUTOMATIC" in step:
            found.append("It builds a temporary index on every run.")
    return list(dict.fromkeys(found))


def index_ideas(s, design):
    """Sets of indexes that may help a graph. First those of one column, which the table designer can add, then one for each table
    with the filtered column, the sort order and the key."""
    tables, sides = s.state["tables"], sides_of(design)
    taken = {row[1].lower() for row in s.state["schema"]}
    by_hand = s.profile["databases"].get("catalog", {}).get("manual_tables", [])

    def wide(table, *parts):
        parts = [p for i, p in enumerate([*parts, *((k, False) for k in tables[table]["keys"])]) if p[0]]
        parts = [p for i, p in enumerate(parts) if p[0] not in [q[0] for q in parts[:i]]]
        root = title = f"{table}_by_{'_'.join(c for c, _ in parts)}"
        number = 2
        while title.lower() in taken:
            title, number = f"{root}_{number}", number + 1
        return dict(table=table, name=title, parts=", ".join(quote(c) + " DESC" * down for c, down in parts))

    def narrow(table, column):
        field = next((f for f in (managed(s.files, table) or {}).get("columns", []) if f["name"] == column), None)
        if field and table not in by_hand and not field.get("indexed") and not field.get("unique"):
            return dict(table=table, name=f"ix_{table}__{column}", parts=quote(column), add=column)

    rule = next((f["column"] for f in design.get("filters", []) if not f.get("on") and f.get("side", "left") == "left"), "")
    first = next(iter(design.get("order", [])), None)
    output = next((c for c in design["columns"] if first and c["id"] == first["id"]), {})
    down = bool(first) and first["direction"] == "DESC"
    order = output.get("column", "") if output.get("side", "left") == "left" and not output.get("length") and not output.get("aggregate") else ""
    simple, full = [], []
    if rule or order:
        simple.append(narrow(design["table"], rule or order))
        full.append(wide(design["table"], (rule, False), (order, down)) if rule and rule != order else wide(design["table"], (order or rule, bool(order) and down)))
    for join in [j for j in (design.get("join"), *design.get("joins", [])) if j and j["pairs"]]:
        simple.append(narrow(join["table"], join["pairs"][0]["right"]))
        full.append(wide(join["table"], *((p["right"], False) for p in join["pairs"])))
    sets = []
    for group in (simple, full):
        group = list({i["name"]: i for i in group if i}.values())  # A table can be joined twice.
        sets += [[i] for i in group] + ([group] if len(group) > 1 else [])
    return sets


def do_query_cost(s):
    """What SQLite plans to do for the query, and an index that would help. The query does not run."""
    query = Query(s)
    contract = dict(query.contract or {})
    allowed = limits(contract, s.profile, query.write)
    if query.write:
        return query.reply(writes=True, problems=[], fix=None, budget=allowed)
    open_copy = s.copy()
    views = {row[1]: row[3] for row in s.state["schema"] if row[0] == "view"}
    known = {*s.state["tables"], *views}
    ideas = index_ideas(s, query.design) if query.design and s.can_try_indexes() else []
    storage = {t: "main" if i.get("storage") == "world" else "catalog" for t, i in s.state["tables"].items()}
    names = [i["name"] for i in query.inputs]
    aliases = dict(sides_of(query.design).values()) if query.design else None

    def judge(db, sql, writes=False):
        return cost_problems(plan_steps(db, sql, names), writes, query.sql, aliases, known, views)

    def helps(db, sql, option):
        """Only an index with which SQLite has planned this query without a warning is worth a proposal."""
        db.execute("SAVEPOINT trial")
        try:
            for i in option:
                db.execute(f"CREATE INDEX {storage[i['table']]}.{quote(i['name'])} ON {quote(i['table'])} ({i['parts']})")
            return not judge(db, sql)
        finally:
            db.execute("ROLLBACK TO trial")
            db.execute("RELEASE trial")

    def work(later):
        with open_copy(later) as db:
            try:
                parts = list(statements(query.sql))
                require(parts, "Enter a query.")
                require(len(parts) == 1, "Check one statement at a time.")
                # EXPLAIN only compiles the statement. The Transaction step says whether it would write.
                writes = any(row[1] == "Transaction" and row[3] > 0 for row in db.execute("EXPLAIN " + parts[0], dict.fromkeys(names, 0)))
                problems = judge(db, parts[0], writes)
            except (ValueError, sqlite3.Error) as exc:
                return query.reply(error=str(exc), writes=False, problems=[], fix=None, budget=allowed)
            fix = next((o for o in ideas if helps(db, parts[0], o)), None) if problems and not writes else None
            return query.reply(writes=writes, problems=problems, budget=allowed, tried=bool(ideas), fix=fix and dict(
                sql="\n".join(f"CREATE INDEX {quote(i['name'])} ON {quote(i['table'])} ({i['parts']});" for i in fix),
                add=[dict(table=i["table"], column=i["add"]) for i in fix] if all("add" in i for i in fix) else []))

    return Later(work)


# Saving


def closed(sql):
    """The text of the file, with one line end and no other blanks after it."""
    return sql.replace("\r\n", "\n").replace("\r", "\n").rstrip() + "\n"


def taken(s, identity):
    return identity in RESERVED or identity in s.state["tables"] or any(row[1] == identity for row in s.state["schema"]) or any(
        f"{folder}/{identity}.contract.json" in s.files for folder in ("queries", "commands"))


def do_query_save(s):
    """Write a graph, or SQL with its contract, as the two files of a query. The contract always follows the SQL."""
    identity, folder = s.req["id"], "commands" if s.req.get("kind") == "command" else "queries"
    path = f"{folder}/{identity}"
    if s.req.get("new"):
        require(isinstance(identity, str) and re.fullmatch("[a-z][a-z0-9_]{0,63}", identity), "Use lower-case letters, digits and _, and start with a letter.")
        file_id(identity)
        require(not taken(s, identity), f"{identity} is already used. Choose another name.")
    else:
        opened = s.req["opened"]
        require(path + ".sql" in s.files, f"{name(identity)} does not exist any more. Save it under a new name")
        require((opened["sql"], opened["contract"]) == (s.files[path + ".sql"], s.files[path + ".contract.json"]),
                f"{identity} changed since it was opened. Open it again before saving")
    if "design" in s.req:
        require(s.req["design"]["id"] == identity and folder == "queries", "Mismatched query ID")
        tables = relations(s.state, s.files)
        result = compile_design(s.req["design"], tables, baseline(identity, s.source_files, s.files, tables))
        sql, before = result["sql"], s.files.get(path + ".contract.json")
        text = before if before and parse(before) == result["contract"] else encoded(result["contract"]).decode()
    else:
        sql, contract = described(s, identity, folder == "commands")
        text = contract_text(contract, s.files.get(path + ".contract.json"))
    s.files = dict(sorted({**s.files, path + ".sql": sql, path + ".contract.json": text}.items()))
    return dict(saved=identity)


def described(s, identity, write):
    """Run a query once to learn its outputs, then bring the contract up to date with the SQL."""
    query = Query(s)
    sql, old = closed(query.sql), {k: v for k, v in (query.contract or {}).items() if k != "visual"}
    if write:
        parts = list(statements(sql))
        require(parts, "Enter a SQL statement.")

        def fitted(key, default):
            return [old[key][i] if i < len(old.get(key, [])) else default for i in range(len(parts))]

        contract = {**(dict(id=identity, version=1, mode="write") if s.req.get("new") else {}), **old}
        contract.update(id=identity, mode="write", parameters=query.describe()[0], expect_rows=fitted("expect_rows", 1))
        if "refused_as" in old:
            contract["refused_as"] = fitted("refused_as", "refused")
        return sql, contract
    built = s.built()
    with private(built.image, built.ddl, s.files, s.profile) as db:
        result = run_query(db, sql, query.values())
        parameters, outputs = query.describe(result["columns"], declared_types(db, sql, len(result["columns"])), result["rows"])
    start = dict(id=identity, version=1, mode="read", cardinality="many", budget={"class": "interaction", "max_rows": 200})
    contract = {**(start if s.req.get("new") else {}), **old}
    contract.update(id=identity, mode="read", parameters=parameters, columns=outputs)
    return sql, contract
