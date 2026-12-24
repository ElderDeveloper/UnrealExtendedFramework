"""Opt-in references and DAG checks on typed authoring snapshots."""
import re

from esql_json import document
from esql_schema import managed
from esql_source import decode, described, require


def steps(path):
    require(isinstance(path, str), "Expected a relationship path string")
    if not path:
        return []
    require(re.fullmatch(r"(?:[^.\[\]]+|\[\*\])(?:\[\*\]|\.[^.\[\]]+)*", path),
            f"Invalid relationship path {path!r}")
    return re.findall(r"[^.\[\]]+|\[\*\]", path)


def references(raw, path, optional, location):
    if raw is None and optional:
        return
    if path:
        try:
            raw = document(raw)
        except ValueError as error:
            raise ValueError(f"{location}: {error}") from error
    found = [(raw, location)]
    for step in path:
        children = []
        for item, where in found:
            if optional and item is None:
                continue
            if step == "[*]":
                require(type(item) is list, f"{where}: expected an array")
                children.extend((value, f"{where}[{i}]") for i, value in enumerate(item))
            else:
                require(type(item) is dict, f"{where}: expected an object")
                require(optional or step in item, f"{where}.{step}: missing member")
                if step in item:
                    children.append((item[step], f"{where}.{step}"))
        found = children
    for value, where in found:
        if optional and value is None:
            continue
        if path and type(value) is float and value.is_integer():
            value = int(value)
        require(type(value) in (int, str), f"{where}: expected a text or integer reference")
        yield value, where


def label(node):
    return f"{node[0]}[{node[1]!r}]"


def check_graph(group, graph):
    """Iterative DFS. Retain longest suffixes so shared children cannot hide a deep path."""
    edges = graph["edges"]
    depth_limit = graph.get("max_depth", 0)
    width_limit = graph.get("max_children", 0)
    heights, longest = {}, {}
    roots = graph["roots"]
    for node in roots:
        require(node in edges, f"{group}: unknown root {label(node)}")
    for start in roots or edges:
        if start in heights:
            continue
        visiting = {}
        stack = [(start, False)]
        while stack:
            node, done = stack.pop()
            if node in heights:
                continue
            children = edges[node]
            if done:
                del visiting[node]
                heights[node] = 0
                if children:
                    child = longest[node] = max(children, key=heights.get)
                    heights[node] = heights[child] + 1
                if depth_limit and heights[node] > depth_limit:
                    route = [node]
                    while route[-1] in longest:
                        route.append(longest[route[-1]])
                    raise ValueError(f"{group}: depth exceeds {depth_limit} at " + " -> ".join(map(label, route)))
                continue
            if node in visiting:
                route = list(visiting)[visiting[node]:] + [node]
                raise ValueError(f"{group}: cycle " + " -> ".join(map(label, route)))
            require(not width_limit or len(children) <= width_limit,
                    f"{group}: {label(node)} exceeds {width_limit} children")
            visiting[node] = len(visiting)
            stack.append((node, True))
            stack.extend((child, False) for child in reversed(children))
    for node in edges:
        require(node in heights, f"{group}: unreachable {label(node)}")


def validate(state, files, extra=(), visitor=None):
    tables = state["tables"]
    rules = []
    for table in tables:
        items = described(files, table).get("relationships", [])
        require(type(items) is list, f"{table}: expected a list of relationships")
        for item in items:
            require(type(item) is dict and "table" not in item, f"{table}: invalid relationship declaration")
            rules.append(dict(item, table=table))
    rules.extend(extra)
    keys, graphs = {}, {}
    count = 0
    for rule in rules:
        require(type(rule) is dict and {"table", "column", "target"} <= rule.keys() and
                set(rule) <= {"table", "column", "target", "path", "optional", "graph", "max_depth",
                              "max_children", "roots"}, f"Invalid relationship rule {rule!r}")
        source, column, target = rule["table"], rule["column"], rule["target"]
        for table in (source, target):
            if table in keys:
                continue
            require(table in tables and len(tables[table]["keys"]) == 1,
                    f"Relationship requires a single primary key in {table}")
            data = tables[table]
            idx = data["columns"].index(data["keys"][0])
            keys[table] = [decode(row[idx]) for row in data["rows"]]
            require(all(type(k) in (int, str) for k in keys[table]), f"{table}: expected integer or text keys")
        require(column in tables[source]["columns"], f"Unknown relationship column {source}.{column}")
        pos = tables[source]["columns"].index(column)
        path = steps(rule.get("path", ""))
        optional = rule.get("optional", False)
        group = rule.get("graph", "")
        require(type(optional) is bool and type(group) is str, f"Invalid relationship options in {source}.{column}")
        require(group or not {"max_depth", "max_children", "roots"}.intersection(rule),
                "Name a graph for depth, fan-out or reachability checks")
        if group:
            graph = graphs.setdefault(group, dict(edges={}, roots=[]))
            for limit in ("max_depth", "max_children"):
                if limit in rule:
                    value = rule[limit]
                    require(type(value) is int and value > 0 and graph.setdefault(limit, value) == value,
                            f"{group}: conflicting or invalid {limit}")
            roots = rule.get("roots", [])
            require(type(roots) is list and all(type(k) in (int, str) for k in roots), f"{group}: invalid roots")
            graph["roots"].extend((source, k) for k in roots)
            for table in (source, target):
                for key in keys[table]:
                    graph["edges"].setdefault((table, key), [])
        allowed = set(keys[target])
        for key, row in zip(keys[source], tables[source]["rows"]):
            node = (source, key)
            for value, where in references(decode(row[pos]), path, optional, f"{label(node)}.{column}"):
                require(value in allowed, f"{where}: missing {label((target, value))}")
                if visitor:
                    visitor(target, value, where, bool(path))
                if group:
                    graph["edges"][node].append((target, value))
                count += 1
    for group, graph in graphs.items():
        check_graph(group, graph)
    return dict(rules=len(rules), graphs=len(graphs), references=count)


def do_relationships(s):
    """The references between tables count too. The compile has checked them already."""
    result = validate(s.state, s.files, s.req.get("rules", []))
    for table, info in s.state["tables"].items():
        for ref in (managed(s.files, table) or {}).get("references", []):
            places = [info["columns"].index(column) for column in ref["columns"]]
            result["rules"] += 1
            result["references"] += sum(all(row[i]["type"] != "null" for i in places) for row in info["rows"])
    return result
