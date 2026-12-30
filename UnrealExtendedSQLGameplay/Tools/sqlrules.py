"""Author project Rules contracts from named Extended SQL files, on disposable databases only."""
import argparse
from pathlib import Path
import re
import sqlite3
import sys

import gameplay
from esql_contract import contract_text
from esql_import import tokens, plain
from esql_publish import install, write_new
from esql_query import measure, private
from esql_source import (COMMON_FUNCTIONS, build, cell, decode, digest, encoded, file_id,
                         name, parse, read_tree, require, statements)

DESCRIPTOR = "gameplay_rules.json"
MAX_RULES = 1024
COMMON = {"owner", "version", "label", "scope", "budget", "callers", "bind", "pick", "types", "fixture"}
RESERVED = {"ask", "do", "version", "when", "at_least", "at_most", "is", "field", "times", "plus"}
TYPES = {"INTEGER": "int64", "INT": "int64", "TEXT": "text"}


def fields(value, allowed, path):
    require(type(value) is dict, f"{path} expected object")
    for key in value:
        require(key in allowed, f"{path}.{key} unknown field")


def inspect_sql(db, sql):
    """EXPLAIN invokes SQLite's authorizer for each relation, including trigger effects."""
    parts = list(statements(sql))
    require(len(parts) == 1 and len(sql.encode()) <= 65536, "Expected one named SQL statement up to 65536 bytes")
    words = tokens(parts[0])
    names = list(dict.fromkeys(name(t) for i, t in enumerate(words) if i and words[i-1] == ":"))
    require(0 < len(names) <= 32 and all(len(n) <= 61 and n not in RESERVED for n in names),
            "Expected 1 to 32 non-reserved parameters, at most 61 characters each")
    reads, writes, columns = set(), set(), set()
    denied = []

    def authorize(op, table, col, schema, trigger):
        if op in (sqlite3.SQLITE_SELECT, sqlite3.SQLITE_RECURSIVE):
            return sqlite3.SQLITE_OK
        if op == sqlite3.SQLITE_FUNCTION and (col or "").lower() in COMMON_FUNCTIONS - {"esql_call", "esql_now", "esql_now_us"}:
            return sqlite3.SQLITE_OK
        if op == sqlite3.SQLITE_READ:
            reads.add(table)
            columns.add((table, col))
            return sqlite3.SQLITE_OK
        if op in (sqlite3.SQLITE_INSERT, sqlite3.SQLITE_UPDATE, sqlite3.SQLITE_DELETE) and schema == "main":
            writes.add(table)
            return sqlite3.SQLITE_OK
        denied.append(f"Unsupported SQL operation {table or col or op}")
        return sqlite3.SQLITE_DENY

    db.set_authorizer(authorize)
    try:
        db.execute("EXPLAIN " + parts[0], dict.fromkeys(names)).fetchall()
    except sqlite3.Error as exc:
        raise ValueError(denied[0] if denied else str(exc)) from exc
    finally:
        db.set_authorizer(None)
    return words, names, sorted(reads), sorted(writes), columns


def infer(info, state):
    """Only use columns actually referenced by this statement. Expressions need confirmation."""
    words, names, _, _, columns = info
    kinds = {}
    for table, col in columns:
        schema = state["tables"].get(table)
        if schema and col in schema["columns"]:
            sqltype = schema["types"][schema["columns"].index(col)]
            kinds.setdefault(col, set()).add(TYPES.get(sqltype))
    known = {col: next(iter(k)) for col, k in kinds.items() if len(k) == 1}
    candidates = {n: set() for n in names}
    for i, t in enumerate(words):
        if t != ":":
            continue
        for op, index in ((i-1, i-2), (i+2, i+3)):
            if 0 <= index < len(words) and words[op] in ("=", "==", "<", ">", ">=", "<="):
                typ = known.get(plain(words[index]))
                if typ:
                    candidates[words[i+1]].add(typ)
    for n, types in candidates.items():
        require(len(types) < 2, f"parameters.{n} conflicting compared column types")
    # Direct scalar projection and the common COALESCE((SELECT col ...), 0) idiom.
    lower = list(map(plain, words))
    result = None
    if lower[:1] == ["select"] and lower[2:4] == ["as", "answer"]:
        result = known.get(lower[1])
    if lower[:5] == ["select", "coalesce", "(", "(", "select"] and lower[6:7] == ["from"] and \
            lower[-7:] == [")", ",", "0", ")", "as", "answer", ";"]:
        result = "int64" if known.get(lower[5]) == "int64" else None
    return {n: next(iter(v)) for n, v in candidates.items() if v}, result


def catalog_choices(catalog, pick):
    choices, size = {}, 0
    for pin, ref in pick.items():
        require(isinstance(ref, str) and ref.count(".") == 1, f"pick.{pin} expected table.column")
        table, col = map(name, ref.split("."))
        schema = catalog["tables"].get(table)
        require(schema and schema["keys"] == [col] and schema["types"][schema["columns"].index(col)] == "TEXT",
                f"pick.{pin} expected a catalog TEXT primary key, got {ref}")
        size += len(schema["rows"])
        require(schema["rows"] and size <= 4096, f"pick.{pin} empty catalog or exceeded 4096 choices")
        index = schema["columns"].index(col)
        choices[pin] = sorted(name(decode(row[index])) for row in schema["rows"])
    return choices


def check_label(label, allowed, path):
    require(type(label) is str and label.strip() and len(label) <= 512 and "\0" not in label, f"{path} invalid label")
    rest = re.sub(r"\{([a-z]\w*)\}", lambda m: "" if m[1] in allowed else m[0], label)
    require(not ("{" in rest or "}" in rest), f"{path} unknown or private placeholder")


def describe(entry, enabled, protected, info, built, profile, sql):
    _, names, reads, writes, _ = info
    write = "command" in entry
    key = entry["command" if write else "query"]
    fields(entry, COMMON | ({"command", "expect_rows", "refused_as"} if write else {"query", "answer", "missing"}), key)
    require(bool(writes) == write, f"{key} SQL must match declared mode")
    require(not (set(reads + writes) & protected), f"{key} may not access private gameplay tables")
    require(entry.get("owner") in (*enabled, "project"), f"{key}.owner unknown or disabled provider")
    version = entry.get("version")
    require(type(version) is int and 0 < version <= 2147483647, f"{key}.version expected positive integer")
    scope = entry.get("scope")
    require(scope == "*" or type(scope) is str and name(scope), f"{key}.scope expected an ID or *")
    callers = entry.get("callers")
    require(type(callers) is list and callers and all(type(c) is str and c in enabled for c in callers)
            and len(set(callers)) == len(callers), f"{key}.callers expected unique enabled features")
    limit = entry.get("budget")
    cap = profile.get("budgets", {}).get("command_steps", 30000) if write else profile.get("budgets", {}).get("read_steps", 60000)
    require(type(limit) is int and 0 < limit <= min(100000, cap), f"{key}.budget expected 1..{min(100000, cap)} steps")
    bind, pick, types = (entry.get(k, {}) for k in ("bind", "pick", "types"))
    for field, mapping in (("bind", bind), ("pick", pick), ("types", types)):
        fields(mapping, names, f"{key}.{field}")
    require(all(type(v) is str for v in bind.values()) and sorted(bind.values()) in (["issuer"], ["issuer", "scope"]),
            f"{key}.bind one issuer and optional scope required")
    require(not bind.keys() & pick.keys(), f"{key}.pick host bindings are private")
    for n in names:
        if n in ("issuer", "player", "player_id", "scope"):
            require(bind.get(n) == ("scope" if n == "scope" else "issuer"), f"{key}.bind.{n} required host binding")
    editable = set(names) - bind.keys()
    check_label(entry.get("label"), editable, f"{key}.label")
    if "missing" in entry:
        check_label(entry["missing"], editable | {"need", "have"}, f"{key}.missing")
    choices = catalog_choices(built.catalog, pick)
    known, answer = infer(info, built.state)
    pins = {}
    for n in names:
        path = f"{key}.types.{n}"
        implicit = "text" if n in bind or n in pick else None
        typ = types.get(n, known.get(n, implicit))
        require(typ in ("text", "int64"), f"{path} confirm text or int64")
        require(known.get(n, typ) == typ and (implicit or typ) == typ, f"{path} conflicts with schema or binding")
        require(typ != "text" or implicit, f"{key}.pick.{n} expected a catalog reference")
        pins[n] = typ

    fixture = entry.get("fixture", {})
    fields(fixture, names, f"{key}.fixture")
    values = {}
    for n in names:
        first = choices[n][0] if n in pick else ("probe" if n in bind else 1)
        if bind.get(n) == "scope" and scope != "*":
            first = scope
        v = fixture.get(n, first)
        require((n in pick and v in choices[n]) or (n in bind and name(v))
                or (pins[n] == "int64" and type(v) is int and abs(v) < 2**53), f"{key}.fixture.{n} invalid sample")
        require(bind.get(n) != "scope" or scope in ("*", v), f"{key}.fixture.{n} wrong scope")
        values[n] = cell(v)

    rule = {k: v for k, v in entry.items() if k not in {"fixture", "types", "answer", "expect_rows", "refused_as"}}
    rule.update(bind=bind, pick=pick, choices=choices, parameters=pins, reads=reads, writes=writes)
    contract = dict(id=key, version=version, mode="write" if write else "read", runs_on="server",
                    parameters=[dict(id="in_"+n, name=n, type=pins[n]) for n in names],
                    budget={"class": "command" if write else "interaction", "max_steps": limit, "max_rows": 1})
    if write:
        require(type(entry.get("expect_rows")) is int and entry["expect_rows"] == 1, f"{key}.expect_rows confirm exactly 1")
        require("refused_as" in entry, f"{key}.refused_as missing public refusal code")
        contract.update(expect_rows=[1], refused_as=[name(entry["refused_as"])])
    else:
        typ = entry.get("answer", answer)
        require(typ in ("int64", "text") and (answer or typ) == typ, f"{key}.answer confirm int64 or text matching schema")
        rule.update(type=typ)
        contract.update(cardinality="scalar", columns=[dict(id="out_answer", alias="answer", type=typ)])
    semantic = {k: v for k, v in entry.items() if k not in {"fixture", "label", "missing"}}
    contract["gameplay_definition"] = digest(encoded([sql, semantic]))
    contract["gameplay_source"] = digest(encoded([contract["gameplay_definition"], choices]))
    rule["gameplay_source"] = contract["gameplay_source"]
    return rule, contract, values


def base(source):
    files = read_tree(source)
    schema = {path: data for path, data in files.items() if not path.startswith(("queries/", "commands/"))}
    return files, parse(files["profile.json"]), build(schema)


def draft(source, relative, label):
    """Produce an editable entry. Only generation and verification may publish a rule."""
    files, profile, built = base(source)
    require(re.fullmatch(r"(queries|commands)/[a-z][a-z0-9_]*\.sql", relative) and relative in files,
            f"Unknown named SQL {relative}")
    with private(built.image, built.ddl, files, profile) as db:
        info = inspect_sql(db, files[relative])
    _, names, _, writes, _ = info
    require(bool(writes) == relative.startswith("commands/"), f"{relative} folder differs from mode")
    known, answer = infer(info, built.state)
    entry = dict(owner="project", version=1, label=label, callers=["rules"], scope=None, budget=1000, bind={}, pick={}, types={})
    for n in names:
        if n in ("player", "issuer", "player_id", "scope"):
            entry["bind"][n] = "scope" if n == "scope" else "issuer"
        elif known.get(n) == "text":
            entry["pick"][n] = None
        else:
            entry["types"][n] = known.get(n)
    key = file_id(Path(relative).stem)
    if writes:
        entry.update(command=key, expect_rows=None, refused_as=None)
    else:
        entry.update(query=key, answer=answer)
    return entry


def compile_rules(source, *, generate=False, replace=False):
    files, profile, built = base(source)
    descriptor = source / DESCRIPTOR
    require(descriptor.resolve() == descriptor and descriptor.is_file(), f"Missing or linked {DESCRIPTOR}")
    config = parse(descriptor.read_text(encoding="utf-8-sig"))
    fields(config, {"version", "rules"}, DESCRIPTOR)
    require(type(config.get("version")) is int and config["version"] == 1, f"{DESCRIPTOR}.version expected 1")
    entries = config.get("rules")
    require(type(entries) is list and 1 <= len(entries) <= MAX_RULES, f"{DESCRIPTOR}.rules expected 1..{MAX_RULES} entries")
    available = gameplay.manifests()
    enabled = {n for n, f in available.items() if f["runtime"]}
    native = {op for n in enabled for op in available[n]["operations"]}
    installed = built.catalog["tables"].get("rule_feature")
    if installed:
        index = installed["columns"].index("id")
        enabled &= {decode(row[index]) for row in installed["rows"]}
    else:
        enabled = {"rules"}
    protected = set(gameplay.schema()) | {"rule_feature"}
    checks, changes, published, seen, owners = [], {}, [], set(), {}
    with private(built.image, built.ddl, files, profile) as db:
        for i, entry in enumerate(entries):
            where = f"{DESCRIPTOR}.rules[{i}]"
            require(type(entry) is dict and len(entry.keys() & {"query", "command"}) == 1, f"{where} expected query or command")
            try:
                key = file_id(entry.get("command", entry.get("query")))
                require(key not in seen and key not in native, f"Duplicate or native operation {key}")
                seen.add(key)
                path = ("commands/" if "command" in entry else "queries/") + key + ".sql"
                where += f" ({path})"
                require(path in files, "Missing named SQL")
                sql = files[path]
                info = inspect_sql(db, sql)
                rule, contract, values = describe(entry, enabled, protected, info, built, profile, sql)
                for table in rule["writes"]:
                    owner = owners.setdefault(table, rule["owner"])
                    require(owner == rule["owner"], f"Table {table} already owned by {owner}")
                spec = path[:-4] + ".contract.json"
                existing = parse(files[spec]) if spec in files else None
                if encoded(existing) != encoded(contract):
                    require(generate, f"Missing or stale {spec}. Review and generate contracts")
                    if spec in files:
                        # Catalog choices are external to the authored SQL interface. Updating their
                        # snapshot still requires explicit replacement and invalidates the old registry.
                        choices_only = type(existing) is dict and {**existing, "gameplay_source": contract["gameplay_source"]} == contract
                        require(replace and type(existing) is dict and type(existing.get("version")) is int and
                                (choices_only or existing["version"] < contract["version"]),
                                f"{spec} requires --replace and a higher version for definition changes")
                    changes[spec] = (files.get(spec), contract_text(contract))
                    files[spec] = changes[spec][1]
                published.append(rule)
                checks.append((path, contract, values))
            except (TypeError, ValueError, sqlite3.Error) as exc:
                raise ValueError(f"{where} {exc}") from exc

    # Validate the exact proposed profile and execute each rule on benchmark data.
    # measure() wraps every write in a savepoint and rolls it back, even on refusal.
    built = build(files)
    with private(built.image, built.ddl, files, profile, benchmark=True) as db:
        for path, contract, values in checks:
            try:
                measure(db, profile, contract, list(statements(files[path])), values)
            except (ValueError, sqlite3.Error) as exc:
                raise ValueError(f"{path} fixture failed: {exc}") from exc
    result = {"version": 1, "rules": published}
    require(len(encoded(result)) <= 4194304, f"{DESCRIPTOR} registry exceeds 4 MiB")
    for path, (before, after) in changes.items():
        dest = source / path
        require(dest.resolve() == dest, f"Refusing linked path {path}")
        if before is None:
            write_new(dest, after.encode())
        else:
            def unchanged():
                require(dest.read_text(encoding="utf-8-sig") == before, f"{path} changed during generation")
            install(dest, after.encode(), unchanged)
    return result


def audit_project(source, document):
    """Resolve plan references against the exact project profile, including its checked SQL registry."""
    from plancheck import audit
    registry = compile_rules(source)
    _, _, built = base(source)
    features = built.catalog["tables"].get("rule_feature")
    enabled = {"rules"}
    if features:
        index = features["columns"].index("id")
        enabled = {decode(row[index]) for row in features["rows"]}
    return audit(document, gameplay.manifests(), enabled, registry)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    subs = parser.add_subparsers(dest="mode", required=True)
    for key in ("draft", "generate", "build", "check", "audit"):
        cmd = subs.add_parser(key)
        cmd.add_argument("source", type=Path)
        if key == "draft":
            cmd.add_argument("sql", help="Relative queries/name.sql or commands/name.sql")
            cmd.add_argument("--label", required=True)
        if key == "generate":
            cmd.add_argument("--replace", action="store_true", help="Permit a reviewed contract version increase")
        if key == "build":
            cmd.add_argument("--out", required=True, type=Path)
        if key == "audit":
            cmd.add_argument("plans", type=Path)
        if key == "check":
            cmd.add_argument("--registry", type=Path)
    args = parser.parse_args(argv)
    source = args.source.resolve()
    try:
        if args.mode == "audit":
            print(gameplay.encode(audit_project(source, parse(args.plans.read_bytes()))), end="")
            return 0
        if args.mode == "draft":
            print(gameplay.encode(draft(source, args.sql, args.label)), end="")
            return 0
        result = compile_rules(source, generate=args.mode == "generate", replace=getattr(args, "replace", False))
        if args.mode == "build":
            output = args.out.absolute()
            require(output.resolve() == output and output.suffix == ".json" and not output.is_relative_to(source),
                    "--out must be an unlinked JSON path outside the source profile")
            if output.exists():
                prior = parse(output.read_bytes())
                require(type(prior) is dict and prior.keys() == result.keys() and type(prior["rules"]) is list,
                        "Output already contains unrelated data")
            install(output, encoded(result))
        if args.mode == "check" and args.registry:
            require(encoded(parse(args.registry.read_bytes())) == encoded(result), "Registry differs from checked source")
        print(f"Verified {len(result['rules'])} SQL rules.")
        return 0
    except (ValueError, TypeError, OSError, KeyError, sqlite3.Error) as exc:
        print(f"{source}: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
