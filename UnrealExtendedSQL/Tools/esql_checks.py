"""What SQLite does not know about a project: column metadata, JSON, policies and references into the other database."""
import re

from esql_source import decode, described, name, parse, require

LOOKS = ("title", "icon", "badge", "amount", "image")
POLICY = {"table", "version", "key", "columns", "audience", "column_audiences", "json_columns", "fields", "branch_limits", "rows"}


def check_facts(files, state):
    if not any(p.startswith(("columns/", "policies/")) or p.endswith(".generated.sql") for p in files):
        return
    from esql_json import validate as validate_columns
    from esql_relationships import validate as validate_relationships
    from esql_schema import is_json, managed
    for table, info in state["tables"].items():
        meta = described(files, table)
        fields = meta.get("columns", {})
        require(meta.get("table", table) == table and type(fields) is dict
                and set(fields) <= set(info["columns"]) and all(type(v) is dict for v in fields.values()),
                f"Invalid column metadata for {table}")
        require("label" not in meta or meta["label"] in info["columns"], f"Unknown label column for {table}")
        design = managed(files, table)
        if design:
            for column in design["columns"]:
                if is_json(column):
                    require(fields.get(column["name"], {}).get("type") == "json",
                            f"Missing managed JSON declaration for {table}.{column['name']}")
        for column, field in fields.items():
            if field.get("type") == "extension":
                name(field["id"])
                require(type(field["version"]) is int and field["version"] >= 1, "Invalid extension version")
            require(isinstance(field.get("label", ""), str), f"The label of {table}.{column} must be text")
            if "display" in field:
                check_display(f"{table}.{column}", field["display"], info["columns"])
    validate_columns(state, files)
    validate_relationships(state, files)
    check_links(files, state)
    for path, text in files.items():
        if path.startswith("policies/"):
            check_policy(path, text, state)


def check_display(place, hint, columns):
    require(type(hint) is dict and set(hint) <= {"as", "icon", "colors", "with"} and hint.get("as") in LOOKS,
            f"The display hint of {place} needs \"as\" with one of " + ", ".join(LOOKS))
    require(isinstance(hint.get("icon", ""), str), f"The icon of {place} must be text")
    require("with" not in hint or hint["with"] in columns, f"The display hint of {place} names an unknown column")
    colors = hint.get("colors", {})
    require(type(colors) is dict and all(isinstance(c, str) and re.fullmatch("#[0-9a-fA-F]{6}", c) for c in colors.values()),
            f"Colors of {place} look like #68d9a5")


def check_policy(path, text, state):
    """What can be told without the runtime. FESQLPolicy::Compile decides the rest."""
    from esql_schema import structures
    policy = parse(text)
    require(type(policy) is dict and set(policy) <= POLICY, f"{path} has a member that the runtime does not know")
    table = policy.get("table")
    require(path == f"policies/{table}.policy.json", f"{path} must name its own table")
    info = state["tables"][table]
    require(info.get("storage") == "world", f"{table} ships with the game, so every player has it. A policy needs a world table")
    require(type(policy.get("version")) is int and policy["version"] >= 1, f"{path} needs a positive version")
    require(policy.get("key") == info["keys"], f"{path} must list the key of {table} in order: " + ", ".join(info["keys"]))
    columns, audience = policy.get("columns"), policy.get("audience")
    require(type(columns) is list and len(set(columns)) == len(columns), f"{path} needs a list of columns")
    require(type(audience) is dict and type(policy.get("column_audiences")) is dict, f"{path} needs an audience and column_audiences")
    named = [*columns, *policy["column_audiences"], *policy.get("json_columns", [])]
    named += [rule.get("column") for key in ("fields", "branch_limits") for rule in policy.get(key, [])]
    for column in named:
        require(column in info["columns"], f"{path} names the unknown column {column}")
        require(column in columns or column in info["keys"], f"{path} has a rule for {column}, which it does not publish")
    # The host looks rows up by these columns on every change.
    leading = info["keys"][:1] + [index["parts"][0][0] for index in structures(state)[table]["indexes"] if not index["partial"]]
    lookups = [audience.get("owner_column"), *(audience.get("group_columns") or {}).values()]
    if audience.get("kind") == "same_as":
        lookups.append(audience.get("column"))
    for column in lookups:
        if column and column != "$owner":
            require(column in info["columns"], f"{path} names the unknown column {column}")
            require(column in leading, f"{path} finds players by {column}. Give {table}.{column} an index")


def links(files, state):
    """Every way in which one row names another: foreign keys, references into the other database, and rules on a whole column."""
    from esql_schema import metadata, owners
    result, known = [], metadata(files, state)
    for table in owners(files):
        meta = known.get(table, {"foreign_keys": []})
        for ref in meta["foreign_keys"]:
            if ref["table"] in state["tables"]:
                result.append(dict(ref, child=table))
        for rule in meta.get("relationships", []):
            target = state["tables"].get(rule.get("target"))
            if not rule.get("path") and target and len(target["keys"]) == 1:
                ref = dict(child=table, columns=[rule["column"]], table=rule["target"], target=target["keys"])
                if ref not in result:
                    result.append(ref)
    return result


def check_links(files, state):
    """SQLite looks for a parent in the database of the child, so these references have no clause of their own."""
    from esql_schema import managed, parents
    for table, info in state["tables"].items():
        design = managed(files, table)
        for ref in design.get("references", []) if design else ():
            parent = state["tables"].get(ref["table"])
            require(parent and set(ref["target"]) <= set(parent["columns"]),
                    f"{table}.{', '.join(ref['columns'])} refers to {ref['table']}.{', '.join(ref['target'])}, which does not exist")
            if parent.get("storage") == info.get("storage"):
                continue
            unique = ref["target"] == parent["keys"] or dict(table=ref["table"], target=ref["target"]) in parents(state)
            require(unique, f"{table} refers to {ref['table']}.{', '.join(ref['target'])}, which is not unique")
            known = {tuple(values) for values in picked(parent, ref["target"])}
            for values in picked(info, ref["columns"]):
                require(None in values or tuple(values) in known,
                        f"{table} refers to a missing row of {ref['table']}: "
                        + ", ".join(f"{c} = {v}" for c, v in zip(ref["columns"], values)))


def picked(info, columns):
    """The plain values of some columns, row by row."""
    places = [info["columns"].index(c) for c in columns]
    return ([decode(row[p]) for p in places] for row in info["rows"])
