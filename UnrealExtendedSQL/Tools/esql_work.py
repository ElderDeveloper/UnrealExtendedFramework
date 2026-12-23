"""The CLI and the Unreal workbench share one retained base, draft and reconciliation path."""
from bisect import bisect_left, bisect_right
from copy import deepcopy
import csv
from io import StringIO
import json
from pathlib import Path
import re
import esql_schema as schema
import esql_query as query
import esql_studio as studio

from esql_publish import (BASE, DB_FILES, DRAFT, RECORD, fingerprint, hold_database, hold_source, inspect,
                          install, lock_file, publish, read, recover, require_settled, status, sweep)
from esql_source import (cell, compile_tree, decode, digest, encoded, fork, inserts, key, key_order, literal,
                         manifest, name, parse, quote, read_tree, require)

# An export writes cells of any length. The default stops an import or a paste at 128 KiB for each cell.
csv.field_size_limit(2**31 - 1)


class ExchangeConflict(ValueError):
    """Name the cells in the message, and carry the list that a preview returns, so the caller can send its choices."""

    def __init__(self, conflicts):
        places = [f"{c['column']} of {row_text(c['key'])} is {c['local'][:80]} in the file and {c['source'][:80]} in the draft"
                  for c in conflicts[:5]]
        super().__init__(f"The file and the draft changed the same {len(conflicts)} place(s) in {conflicts[0]['table']}. "
                         + ". ".join(places))
        self.conflicts = conflicts


def row_id(values):
    """Keep the type and the exact text of each key component."""
    return tuple([(v["type"], v["value"]) for v in values])


def key_cells(token):
    return [dict(type=kind, value=value) for kind, value in token]


def in_order(tokens):
    return sorted(tokens, key=lambda token: encoded(key_cells(token)))


def index(table):
    rows = {row_id(key(row, table)): row for row in table["rows"]}
    require(table["keys"] and len(rows) == len(table["rows"]), "A unique, non-null BINARY primary key is required")
    return rows


def locate(table, values):
    """Find one row by its key. States keep their rows in key order."""
    require(table["keys"], "A unique, non-null BINARY primary key is required")
    rows = table["rows"]
    at = bisect_left(rows, key_order(values), key=lambda row: key_order(key(row, table)))
    return rows[at] if at < len(rows) and key(rows[at], table) == values else None


def split(before, after):
    """Count the equal rows at both ends and return what lies between. An edit then costs its own size, not its table's."""
    old, new = before["rows"], after["rows"]
    start, end, shorter = 0, 0, min(len(old), len(new))
    while start < shorter and old[start] == new[start]:
        start += 1
    while end < shorter - start and old[-1 - end] == new[-1 - end]:
        end += 1
    return [start, end], dict(before, rows=old[start:len(old) - end]), dict(after, rows=new[start:len(new) - end])


def sorted_rows(rows, table):
    return sorted(rows.values(), key=lambda row: key_order(key(row, table)))


def row_text(row):
    return "(" + ", ".join(map(literal, row)) + ")" if row else "(absent)"


def merge(base, local, source, choices, conflicts, stage):
    """Keep type and component boundaries for both keys and values. Never infer a rename."""
    require(base["schema"] == local["schema"] == source["schema"], "Incompatible schema. Supply a migration before merging")
    merged = fork(source)
    for table, info in base["tables"].items():
        left, right = local["tables"][table], source["tables"][table]
        if left == info:
            continue
        ours = index(left)
        if right == info:  # Nothing came in from the source, so there is nothing to compare.
            merged["tables"][table]["rows"] = [list(row) for row in left["rows"]]
            continue
        old, theirs = index(info), index(right)
        shared_deletes = old.keys() - ours.keys() - theirs.keys()
        additions = ours.keys() - old.keys()
        incoming = theirs.keys() - old.keys()
        require(not shared_deletes or not additions or not incoming or additions == incoming,
                f"Ambiguous rename in {table}. Supply a migration before merging")
        # A row this side left alone follows the source. Only its own changes need a decision.
        rows = dict(theirs)
        for token in in_order(t for t in old.keys() | ours.keys() if old.get(t) != ours.get(t)):
            before, a, b = old.get(token), ours.get(token), theirs.get(token)

            def resolve(x, y, z, column=""):
                if x == y:
                    return z
                if x == z or y == z:
                    return y
                conflict_id = digest(encoded([stage, table, encoded(key_cells(token)).hex(), column, x, y, z]))
                chosen = choices.get(conflict_id)
                if chosen in ("local", "source"):
                    return y if chosen == "local" else z
                display = literal if column else row_text
                conflicts.append(dict(id=conflict_id, table=table, key=key_cells(token), column=column or "(row)",
                                      base=display(x), local=display(y), source=display(z), stage=stage))
                return y

            if before and a and b:
                row = [resolve(x, y, z, col) for x, y, z, col in zip(before, a, b, info["columns"])]
            else:
                row = resolve(before, a, b)
            if row is not None:
                rows[token] = row
            else:
                rows.pop(token, None)
        # The caller goes on to edit this state. A row taken over whole must not stay the same list as in its source,
        # or the edit also changes the saved original, no longer counts as a change and is lost.
        merged["tables"][table]["rows"] = [list(row) for row in sorted_rows(rows, info)]
    return merged


def changes(before, after, designs=None, visuals=None, files=None, accepted=None):
    sql = []
    for table, target in after["tables"].items():
        if table in (designs or {}):
            sql.append(schema.ddl(designs[table]).rstrip())
            sql.append(inserts(table, target).rstrip())
            continue
        source = before["tables"][table]
        if source == target:
            continue
        left, right = map(index, split(source, target)[1:])
        for k in in_order(k for k in left.keys() | right.keys() if left.get(k) != right.get(k)):
            old, row = left.get(k), right.get(k)
            where = " AND ".join(f"{quote(c)}={literal(v)}" for c, v in zip(target["keys"], key_cells(k)))
            if row is None:
                sql.append(f"DELETE FROM {quote(table)} WHERE {where};")
            elif old is None:
                sql.append(inserts(table, dict(target, rows=[row])).rstrip())
            else:
                sets = [f"{quote(c)}={literal(b)}" for c, a, b in zip(target["columns"], old, row) if a != b]
                sql.append(f"UPDATE {quote(table)} SET {', '.join(sets)} WHERE {where};")
    for identity in sorted(visuals or {}):
        sql.append(f"-- queries/{identity}.sql\n" + files[f"queries/{identity}.sql"])
    for table in sorted(accepted or {}):
        sql.append(f"-- columns/{table}.json\n-- " + encoded(accepted[table]).decode().strip())
    return "\n".join(sql)


def page(req, state, sql, draft):
    tables = sorted(state["tables"])
    table = req.get("table") or tables[0]
    info = state["tables"][table]
    rows = info["rows"]
    limit = req.get("limit", 100)
    require(type(limit) is int and 1 <= limit <= 1000, "Page limit must be 1 to 1000")
    if req.get("after"):
        cursor = req["after"]
        require(info["keys"] and len(cursor) == len(info["keys"]), "Invalid key cursor")
        rows = rows[bisect_right(rows, key_order(cursor), key=lambda r: key_order(key(r, info))):]
    if not info["keys"]:
        rows = rows[req.get("offset", 0):]
    items = rows[:limit]
    editable = [c for c in info["columns"] if info["keys"] and c not in info["keys"]]
    return dict(info, table=table, tables=tables, editable=editable, rows=items, more=len(rows) > limit,
                next=key(items[-1], info) if items else [], sql=sql, draft=draft)


def csv_cell(item, declared):
    kind, value = item["type"], item["value"]
    if kind == "null":
        return r"\N"
    if kind == "text" and declared == "TEXT":
        return "\\" + value if value.startswith("\\") else value
    if (kind, declared) in (("real", "REAL"), ("integer", "INTEGER"), ("integer", "INT")):
        return value
    return "\\" + kind + ":" + value


def parse_csv(text, declared):
    if text == r"\N":
        return cell(None)
    if declared == "TEXT":
        return cell(text[1:] if text.startswith("\\\\") else text)
    if text.startswith("\\") and ":" in text:
        kind, payload = text[1:].split(":", 1)
        return cell(decode(dict(type=kind, value=payload)))
    if text == "":
        return cell(None)
    require(declared in ("INT", "INTEGER", "REAL"), "Expected a typed CSV value")
    return cell(decode(dict(type="real" if declared == "REAL" else "integer", value=text)))


def origin(data, table, info):
    """The draft that an exported table was written from, or the current one when this workspace did not export it."""
    known = parse(data) if data else {}
    draft, saved = known.get("draft", known), known.get("saved")
    if not draft or known.get("table", table) != table:
        return info
    require(all(draft[k] == info[k] for k in ("columns", "keys", "types")), "Exchange schema changed")
    # An edit that was discarded or undone since the export comes back with the table. Any other difference is newer.
    before = index(saved) if saved and saved["columns"] == draft["columns"] else {}
    now, rows = index(info), []
    for token, row in index(draft).items():
        old, current = before.get(token), now.get(token)
        if old == current:
            row = old
        elif old and current:
            row = [o if c == o else v for v, o, c in zip(row, old, current)]
        if row:
            rows.append(row)
    return dict(draft, rows=rows)


def exchange(action, source, work, req, state, conflicts, active, local):
    table = req["table"]
    info = state["tables"][table]
    columns = info["columns"]
    kind = req.get("format", "typed")
    require(kind in ("typed", "csv", "json"), "Unsupported exchange format")
    retained = encoded(dict(table=table, draft=info, saved=local["tables"].get(table))) if action == "export" else None
    if kind == "typed":
        if action == "export":
            # The table keeps this ID, so its import can tell its own edits from newer ones in the draft.
            identity = digest(retained)
            install(work / "exchange" / (identity + ".json"), retained)
            return dict(info, table=table, export_id=identity)
        rows = req["rows"]
        if req.get("insert"):
            selected = req["columns"]
            require(len(set(selected)) == len(selected) and set(selected) <= set(columns),
                    "Unknown or duplicate column")
            fields = (schema.managed(active, table) or {}).get("columns", [])
            defaults = {f["name"]: schema.typed(f["default"], f) for f in fields if "default" in f}
            expanded = []
            for row in rows:
                require(len(row) == len(selected), "Column count differs")
                values = dict(zip(selected, row))
                expanded.append([values.get(c, defaults.get(c, cell(None))) for c in columns])
            rows = expanded
        else:
            require(req["columns"] == columns, "Data Table columns differ")
        identity = req.get("export_id")
        known = isinstance(identity, str) and re.fullmatch("[0-9a-f]{64}", identity)
        data = read(work / "exchange" / (identity + ".json")) if known else None
        require(not data or digest(data) == identity, "Damaged exchange base")
        base = origin(data, table, info)
    else:
        path = Path(req["path"]).resolve()
        require(not path.is_relative_to(source) and path.suffix.lower() == "." + kind
                and (not path.is_relative_to(work) or path.parent == work and path.name != RECORD),
                "Use a separate .csv or .json file outside source and workspace internals")
        baseline = work / "exchange" / (digest(encoded([str(path), table])) + ".json")
        if action == "export":
            if kind == "csv":
                buf = StringIO(newline="")
                writer = csv.writer(buf)
                writer.writerow(columns)
                for row in info["rows"]:
                    writer.writerow([csv_cell(item, t) for item, t in zip(row, info["types"])])
                data = buf.getvalue().encode()
            else:
                data = encoded([dict(zip(columns, row)) for row in info["rows"]])
            install(path, data)
            install(baseline, retained)
            return dict(path=str(path), count=len(info["rows"]))
        base = origin(read(baseline), table, info)
        if kind == "csv":
            with path.open(encoding="utf-8-sig", newline="") as f:
                reader = csv.reader(f, strict=True)
                try:
                    require(next(reader, None) == columns, "CSV headings do not match")
                    rows = []
                    for cells in reader:
                        require(len(cells) == len(columns), "CSV column count differs")
                        rows.append([parse_csv(text, declared) for text, declared in zip(cells, info["types"])])
                except csv.Error as exc:
                    raise ValueError(f"Invalid CSV in line {reader.line_num}: {exc}") from exc
        else:
            items = parse(path.read_text(encoding="utf-8-sig"))
            require(isinstance(items, list), "Expected a JSON array")
            rows = []
            for obj in items:
                require(set(obj) == set(columns), "JSON fields do not match")
                rows.append([obj[c] if isinstance(obj[c], dict) else cell(obj[c]) for c in columns])

    imported = {}
    for row in rows:
        require(len(row) == len(columns), "Column count differs")
        row = [cell(decode(v)) for v in row]
        token = row_id(key(row, info))
        require(token not in imported, "Duplicate input key")
        imported[token] = row
    # An import upserts explicit rows. Absent rows, including filtered spreadsheet rows, are preserved.
    original = index(base)
    if req.get("insert"):
        require(imported and not imported.keys() & index(info).keys(), "Insert needs a new, unique primary key")
    incoming = dict(original)
    incoming.update(imported)
    incoming = dict(info, rows=sorted_rows(incoming, info))
    pack = lambda data: dict(schema=[], tables={table: data})
    result = merge(pack(base), pack(incoming), pack(info), req.get("choices", {}), conflicts, "exchange")
    state["tables"][table] = result["tables"][table]


def drop_negative_zero(info):
    """SQLite cannot store the sign of zero in a column with REAL affinity. Unreal's floats often carry one."""
    for position, kind in enumerate(info["types"]):
        if re.search("REAL|FLOA|DOUB", kind.upper()) and not re.search("INT|CHAR|CLOB|TEXT|BLOB", kind.upper()):
            for row in info["rows"]:
                if row[position] == {"type": "real", "value": "-0.0"}:
                    row[position] = cell(0.0)


def rebuild(files, tracked, merged, designs=None, rehearse=False, visuals=None, preview=False, accepted=None):
    result = studio.apply_metadata(schema.sources(files, designs or {}), accepted or {})
    result = query.visual_sources(result, merged, visuals)
    manual = parse(files["profile.json"])["databases"]["catalog"].get("manual_tables", [])
    for table, info in merged["tables"].items():
        if info == tracked["tables"].get(table):
            continue
        require(table not in manual, f"{table} is manually owned")
        drop_negative_zero(info)
        path = f"rows/{table}.rows.sql"
        text = files.get(path, "")
        # Preserve headers. Stop if a manually maintained expression, comment or script
        # is found in a file the generator would otherwise overwrite.
        lines = text.splitlines(keepends=True)
        header = ""
        while lines and (lines[0].lstrip().startswith("--") or not lines[0].strip()):
            header += lines.pop(0)
        if lines:
            require("".join(lines).strip() == inserts(table, tracked["tables"][table]).strip(),
                    f"Noncanonical {path}. Preserve manual SQL in scripts/ before generating rows")
        result[path] = header + inserts(table, info)
    state, image, ddl = compile_tree(result)
    if rehearse:
        merged["schema"] = state["schema"]
    require(state == merged, "Rebuild differs from intended schema or typed rows. No files published")
    return (result, image, ddl) if preview else (result, image)


STATE = b',"state":'


def checkpoint(state, files, image):
    """The same bytes as encoding all four at once, without encoding a large state twice."""
    body = encoded(state)
    head = encoded(dict(digest=digest(body), image=digest(image), manifest=manifest(files)))
    return head[:-2] + STATE + body[:-1] + b"}\n"


def retained(data):
    """Read the base. Its digest covers the exact text of the state, so encode it again only if somebody reformatted it."""
    base = json.loads(data)
    require(base["digest"] == digest(data.partition(STATE)[2][:-2] + b"\n") or
            base["digest"] == digest(encoded(base["state"])), "Damaged retained base")
    return base


def pack(state, base):
    """Store only the rows between the first and the last difference from the retained base."""
    tables = {}
    for table, info in state["tables"].items():
        if table in base["tables"]:
            kept, _, info = split(base["tables"][table], info)
            info["kept"] = kept
        tables[table] = info
    return dict(state, tables=tables)


def unpack(state, base):
    tables = {}
    for table, info in state["tables"].items():
        if "kept" in info:
            (start, end), rows = info["kept"], base["tables"][table]["rows"]
            info = dict(info, rows=rows[:start] + info["rows"] + rows[len(rows) - end:])
            del info["kept"]
        tables[table] = info
    return dict(state, tables=tables)


def history(frames, old, base):
    # A bulk paste or a whole schema migration is one undo step. Budget snapshots
    # together so each finite draft cannot grow without bound as editing continues.
    result, size = [], 0
    for frame in reversed(frames[-15:] + [dict(old, state=pack(old["state"], base))]):
        size += len(encoded(frame))
        if result and size > 8 * 1024**2:
            break
        result.insert(0, frame)
    return result


def decorate(result, state, files, req):
    result["profile"] = parse(files["profile.json"])["id"]
    result["candidate_metadata"] = schema.metadata(files, state)
    if req.get("include_candidate"):
        result["candidate"] = state
        result["candidate_digest"] = digest(encoded(state))
    return result


def describe_page(req, state, files, base, sql, revision, undo, redo, all_tables=False):
    result = decorate(dict(revision=revision, can_undo=bool(undo), can_redo=bool(redo)), state, files, req)

    def context(table, shown=None):
        info = state["tables"][table]
        original = base["tables"].get(table)
        saved = []
        if original and original["keys"] == info["keys"] and info["keys"]:
            # The caller marks the rows it shows. A page does not need the keys of all others.
            saved = [key(row, original) for row in original["rows"]] if shown is None else [
                values for values in (key(row, info) for row in shown) if locate(original, values)]
        return dict(metadata=result["candidate_metadata"][table], saved_keys=saved)

    if all_tables:
        tables = sorted(state["tables"])
        result["pages"] = [dict(state["tables"][t], table=t, tables=tables, **context(t)) for t in tables]
        if req.get("include_links"):
            from esql_relationships import validate as validate_relationships
            links = result["links"] = []
            validate_relationships(state, files, visitor=lambda target, value, where:
                                   links.append(dict(table=target, key=[cell(value)], location=where)))
    else:
        result.update(page(req, state, sql, bool(sql)))
        result.update(context(result["table"], result["rows"]))
    return result


def execute(action, source, work, req, after_replace=None):
    work.mkdir(parents=True, exist_ok=True)
    with lock_file(work / ".lock", create=True):
        if action == "status":
            return status(source, work)
        for folder in (work, work / "base", work / "drafts", work / "exchange"):
            sweep(folder)
        if action == "recover":
            with hold_source(source), hold_database(work) as data:
                return recover(source, work, req, data, after_replace)
        require(not status(source, work)["pending"], "Recover the interrupted publication before reopening")
        with hold_database(work) as data:
            if action == "handoff":
                require(data["work.db"], "Initialize the working database first")
                return dict(path=str(work / "work.db"), draft=(work / DRAFT).exists())
            with hold_source(source):
                files = read_tree(source)
            spec = manifest(files)
            if action == "init" and not (work / BASE).exists():
                require(not any(v is not None for v in data.values()) and not (work / DRAFT).exists(),
                        "Missing retained base. Never rebuild over an unpublished working file")
                local, image, _ = compile_tree(files)
                updates = {"work.db": image, BASE: checkpoint(local, files, image)}
                publish(source, work, req, files, data, updates, spec["revision"], after_replace)
                data["work.db"] = image
            require((work / BASE).exists(), "Retained base is missing. Recover it before reconciling")
            base = retained(read(work / BASE))
            require(spec["id"] == base["manifest"]["id"], "Different profile")
            local = inspect(data, req.get("recovered"), base)
            result = session(action, source, work, req, after_replace, data, local, files, spec, base)
            if action == "discard":
                (work / DRAFT).unlink(missing_ok=True)
            return result


def session(action, source, work, req, after_replace, data, local, files, spec, base):
    draft = read(work / DRAFT)
    if action == "discard":
        draft = None
    saved = json.loads(draft) if draft else {}
    original = base["state"]
    conflicts, choices = [], req.get("choices", {})
    inputs = [spec, base["digest"], {k: fingerprint(v) for k, v in data.items()}, choices]
    revision = digest(encoded([inputs, fingerprint(draft)]))
    if action in ("schema_apply", "visual_save"):
        revision = digest(encoded([revision, req["design"]]))
        require("expected_revision" in req, "Review the proposed change first")
    require(req.get("expected_revision", revision) == revision, "Reviewed inputs changed")
    designs = saved.get("designs", {})
    visuals = saved.get("visuals", {})
    accepted = saved.get("accepted", {})
    start = unpack(saved["before"], original) if draft else None
    current = start == local and saved.get("source_revision") == spec["revision"]
    undo = saved.get("undo", []) if current else []
    redo = saved.get("redo", []) if current else []
    if designs or visuals or accepted:
        require(current, "Source or database changed during design. Review or discard the draft")
        state = fork(unpack(saved["after"], original))
    elif draft:
        state = merge(start, unpack(saved["after"], original), local, choices, conflicts, "draft")
    else:
        state = fork(local)

    def compiled():
        """The base was compiled from exactly the files its manifest lists. Build only if they changed since."""
        return original if spec == base["manifest"] else compile_tree(files)[0]

    if action in ("sync", "preview"):
        tracked = compiled()
        if designs:
            require(original == tracked, "Reconcile the source before changing schema")
            merged = state
        else:
            merged = merge(original, state, tracked, choices, conflicts, "source")
        result = dict(revision=revision, conflicts=conflicts, files=[], sql=changes(tracked, merged, designs),
                      digest=digest(encoded(merged)))
        if conflicts:
            require(action != "sync", "Resolve all field conflicts before publishing")
            return result
        proposed, image = rebuild(files, tracked, merged, designs, visuals=visuals, accepted=accepted)
        if visuals or accepted:
            result["sql"] = changes(tracked, merged, designs, visuals, proposed, accepted)
        updates = {rel: text.encode() for rel, text in proposed.items() if text != files.get(rel)}
        result["files"] = [str(source / rel) for rel in updates]
        decorate(result, merged, proposed, req)
        if action == "sync":
            if any(c.get("type") == "extension" for meta in result["candidate_metadata"].values()
                   for c in meta["columns"].values()):
                require(req.get("extensions_validated_revision") == revision,
                        "Validate project extensions in the editor or its commandlet before sync")
            updates.update({k: None for k in DB_FILES[1:]})
            updates.update({"work.db": image, DRAFT: None, BASE: checkpoint(merged, proposed, image)})
            with hold_source(source):
                require_settled(source, work)
                publish(source, work, req, files, data, updates, manifest(proposed)["revision"], after_replace)
        return result

    require(not conflicts, "The draft conflicts with disk. Review the merge first")
    active = query.visual_sources(studio.apply_metadata(schema.sources(files, designs), accepted), state, visuals)
    if action == "profile_table":
        return studio.profile_table(state, original, req)
    if action in ("suggest_columns", "apply_suggestions"):
        proposals = studio.suggestions(active, state, req)
        review = digest(encoded([revision, req["table"], proposals]))
        if action == "suggest_columns":
            return dict(review=review, suggestions=proposals)
        require(req.get("review") == review, "Review the current suggestions before accepting")
    if action == "relationships":
        from esql_relationships import validate as validate_relationships
        return validate_relationships(state, active, req.get("rules", []))
    if action == "path_review":
        from esql_references import path_review
        return dict(path_review(state, active, req), revision=revision, profile=spec["id"])
    if action == "properties" and req.get("compare_base"):
        # Fetch both immutable inputs under the same workspace lock.
        return dict(draft=describe_page(req, state, active, original, "", revision, undo, redo, True),
                    baseline=original, profile=spec["id"])
    if action in ("visual_info", "visual_compile"):
        return query.visual(action, req, state, active, revision)
    if action in ("query_info", "query_run"):
        tracked = compiled()
        require(tracked == original, "Reconcile source changes before running queries")
        proposed, image, ddl = rebuild(files, tracked, state, designs, visuals=visuals, preview=True, accepted=accepted)
        return query.workspace(action, req, state, proposed, image, ddl, revision)
    if action in ("init", "page", "properties", "discard"):
        if action == "discard" and req.get("table") not in state["tables"]:
            req = dict(req, table=None, after=None)
        sql = changes(local, state, designs, visuals, active, accepted)
        result = describe_page(req, state, active, original, sql, revision, undo, redo, action == "properties")
        return dict(result, source_revision=spec["revision"])
    before = dict(state=fork(state), **deepcopy(dict(designs=designs, visuals=visuals, accepted=accepted)))
    if action in ("undo", "redo"):
        stack = undo if action == "undo" else redo
        require(stack, f"Nothing available to {action}")
        frame = stack.pop()
        if action == "undo":
            redo = history(redo, before, original)
        else:
            undo = history(undo, before, original)
        state, designs = fork(unpack(frame["state"], original)), frame["designs"]
        visuals = frame.get("visuals", {})
        accepted = frame.get("accepted", {})
        if req.get("table") not in state["tables"]:
            req = dict(req, table=None, after=None)
    elif action == "apply_suggestions":
        selected = req["selected"]
        choices = {p["column"]: p["descriptor"] for p in proposals}
        require(type(selected) is list and selected and set(selected) <= set(choices), "Select suggested columns")
        accepted.setdefault(req["table"], {}).update({col: choices[col] for col in selected})
    elif action == "visual_save":
        design = req["design"]
        identity = name(design["id"])
        result = query.visual("visual_compile", req, state, active, revision)
        require(design == result["design"], "Review the complete visual query before saving")
        visuals[identity] = design
    elif action in ("schema_preview", "schema_apply", "schema_info"):
        if action == "schema_info":
            return dict(schema.describe(active, state, req.get("table", "")), revision=revision, profile=spec["id"],
                        parents=schema.parents(state))
        design = req["design"]
        sql = schema.ddl(design)
        table = design["table"]
        described = schema.describe(active, state, table)
        if not described["managed"]:
            require(action != "schema_apply", "Manual schema requires a migration")
            return dict(sql="-- Manual object. Migration proposal only.\n" + sql, revision="", manual=True)
        require(local["schema"] == original["schema"], "Reconcile the working schema first")
        schema.migrate(state, design)
        designs[table] = design
        req = dict(req, table=table, after=None)
    elif action in ("import", "export"):
        result = exchange(action, source, work, req, state, conflicts, active, local)
        if action == "export":
            return result
        if conflicts:
            raise ExchangeConflict(conflicts)
    elif action in ("json_tree", "json_edit", "paste"):
        from esql_json import execute as execute_field
        result = execute_field(action, req, state, active)
        if action == "json_tree":
            return dict(result, revision=revision)
    elif action == "edit":
        info = state["tables"][req["table"]]
        column = req["column"]
        require(column not in info["keys"], "A key edit requires explicit identity migration")
        row = locate(info, [cell(decode(v)) for v in req["key"]])
        require(row, "Unknown row key")
        position = info["columns"].index(column)
        if "expected_cell" in req:
            require(row[position] == cell(decode(req["expected_cell"])),
                    "The selected cell changed since the page was loaded. Refresh before editing")
        row[position] = cell(decode(req["value"]))
    else:
        raise ValueError("Unknown action")

    tracked = compiled()
    if designs:
        require(tracked == original, "Reconcile the source before changing schema")
        for design in designs.values():
            for ref in design.get("references", []):
                parent = state["tables"].get(ref["table"])
                require(parent and set(ref["target"]) <= set(parent["columns"]), "Missing foreign key target")
    else:
        require(state["schema"] == tracked["schema"], "Incompatible schema")
    active, _ = rebuild(files, tracked, state, designs, action.startswith("schema_"), visuals, accepted=accepted)
    if "expected_candidate_digest" in req:
        require(req["expected_candidate_digest"] == digest(encoded(state)), "Candidate changed after validation")
    if action == "schema_preview":
        result = dict(sql=sql, revision=digest(encoded([revision, design])), manual=False,
                      files=[str(source / rel) for rel in active if active[rel] != files.get(rel)])
        return decorate(result, state, active, req)
    updated = before != dict(state=state, designs=designs, visuals=visuals, accepted=accepted)
    if action not in ("undo", "redo") and updated:
        undo, redo = history(undo, before, original), []
    pending = None
    if updated and not req.get("validate_only"):
        pending = encoded(dict(before=pack(local, original), after=pack(state, original), designs=designs, visuals=visuals,
                               accepted=accepted, undo=undo, redo=redo, source_revision=spec["revision"]))
        revision = digest(encoded([inputs, fingerprint(pending)]))
    sql = changes(local, state, designs, visuals, active, accepted)
    result = describe_page(req, state, active, original, sql, revision, undo, redo)
    if pending:
        install(work / DRAFT, pending)
    return result
