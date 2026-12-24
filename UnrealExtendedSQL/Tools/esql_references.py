"""Review exact object, package and generated-class paths. Apply through the ordinary paste history."""
import json
import re
from esql_json import children, document, fields, SPACE
from esql_source import cell, decode, digest, encoded, key, require


def path_review(state, files, request):
    # The editor reports a moved folder as one list. Every stored path is replaced at most once.
    batch = request.get("moves")
    moves, problems = {}, []
    for old, new in batch or [(request["old_path"], request["new_path"])]:
        for path in (old, new):
            require(isinstance(path, str) and re.fullmatch(r"(?:/[^./'\s]+){2,}\.[^./'\s]+", path),
                    "Supply full object paths such as /Game/Foo.Foo")
        require(old != new, "Supply two different paths")
        moves.update({old: new, old + "_C": new + "_C", old.split(".")[0]: new.split(".")[0]})

    def replace(value):
        if value in moves:
            return moves[value]
        prefix, quote, path = value.partition("'")
        if quote and re.fullmatch(r"[\w./]+", prefix) and path.endswith("'") and path[:-1] in moves:
            return prefix + "'" + moves[path[:-1]] + "'"
        return value

    def walk(raw, start, end, node, location):
        if isinstance(node, str):
            updated = replace(node)
            if updated != node:
                hits.append(f"{location}   {node} -> {updated}")
                yield start, end, json.dumps(updated, ensure_ascii=False)
        for name, pos, stop, child in children(raw, start, node):
            suffix = f"[{name}]" if isinstance(node, list) else f"[{json.dumps(name)}]"
            yield from walk(raw, pos, stop, child, location + suffix)

    edits, hits = [], []
    for table, info in sorted(state["tables"].items()):
        for column, desc in sorted(fields(files, table).items()):
            if desc.get("type") not in ("json", "asset", "class"):
                continue
            pos = info["columns"].index(column)
            for row in info["rows"]:
                raw = decode(row[pos])
                if not isinstance(raw, str):
                    continue
                keys = key(row, info)
                location = f"{table}{[decode(k) for k in keys]}.{column}"
                if desc["type"] == "json":
                    parts, offset = [], 0
                    for start, end, value in walk(raw, SPACE.match(raw).end(), len(raw.rstrip()), document(raw), location):
                        parts.extend((raw[offset:start], value))
                        offset = end
                    parts.append(raw[offset:])
                    updated = "".join(parts)
                else:
                    updated = replace(raw)
                    if updated != raw:
                        hits.append(f"{location}   {raw} -> {updated}")
                if updated != raw and (not keys or column in info["keys"]):
                    problems.append(f"A key migration is required for {location}")
                    require(batch, problems[0])
                elif updated != raw:
                    edits.append(dict(table=table, column=column, key=keys, expected_cell=row[pos], value=cell(updated)))
    return dict(edits=edits, hits=hits, problems=problems, review=digest(encoded(edits)))


def do_path_review(s):
    return dict(path_review(s.state, s.files, s.req), revision=s.revision, profile=s.spec["id"])
