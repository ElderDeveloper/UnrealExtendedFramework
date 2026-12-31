"""Normalize Foundation event streams, Insights load-time tables and read-only legacy evidence."""
from __future__ import annotations

import json
import math
import sqlite3
from collections import defaultdict
from contextlib import closing

from ef_asset_cook import _integer, _unique, package_key, read_json

TABLES = ("load_requests", "package_loads", "export_loads", "cook_packages")
IDENTITY = ("buildId", "runId", "sessionId", "processId")


def legacy(path):
    result = {table: [] for table in TABLES}
    # Only these four tables of evidence belong in an asset report. Never follow paths from metadata.
    with closing(sqlite3.connect(path.resolve().as_uri() + "?mode=ro&immutable=1", uri=True)) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        db.execute("PRAGMA query_only=ON")
        if not db.execute("SELECT 1 FROM sqlite_master WHERE name='evidence_items' AND type='table'").fetchone():
            raise ValueError("Missing legacy evidence_items table")
        rows = db.execute("""SELECT table_name, session_id, run_id, process_id, row_json FROM evidence_items
                             WHERE table_name IN (?,?,?,?) ORDER BY table_name, row_index LIMIT 150001""", TABLES)
        size = 0
        for i, (table, session, run, process, payload) in enumerate(rows):
            size += len(payload)
            if i >= 150000 or size > 64 * 1024 * 1024:
                raise ValueError("Legacy import exceeds limit")
            row = json.loads(payload, object_pairs_hook=_unique)
            result[table].append(dict(row, sessionId=session or "", runId=run or "",
                                      processId=str(process) if process is not None else ""))
    return dict(result, schema="Extended.AssetLoads.1", gaps=["Legacy archive has partial coverage"])


def identity(row, context):
    return tuple(str(row.get(k, context.get(k, ""))) for k in IDENTITY)


def seconds(value):
    if type(value) not in (float, int) or not math.isfinite(value) or value < 0:
        raise ValueError("Invalid trace time")
    return value


def _runtime_count(value, field):
    # An Unreal JSON round trip may encode a counter as 2.0. Never coerce IDs or fractional samples.
    if type(value) is float and value.is_integer() and abs(value) < 2**53:
        value = int(value)
    return _integer(value, field)


def runtime_usage(data):
    """Normalize an already decoded Foundation runtime trace, including bounded playtest input."""
    if not isinstance(data, dict) or data.get("schema") != "Extended.Assets.1":
        raise ValueError("Unsupported runtime trace schema")
    gaps = []
    if not isinstance(data.get("events"), list):
        raise ValueError("Missing events")
    dropped = _runtime_count(data.get("droppedEvents", 0), "droppedEvents")
    if dropped:
        gaps.append("Dropped runtime events")
    for event in data["events"]:
        if not isinstance(event, dict):
            raise ValueError("Invalid runtime event")
        omitted = _runtime_count(event.get("omittedItems", 0), "omittedItems")
        if omitted:
            gaps.append("Omitted runtime items")
        if not isinstance(event.get("items"), list) or not isinstance(event.get("stage"), str) or not event["stage"]:
            raise ValueError("Incomplete runtime event")
        for field in ("requestId", "leaseId"):
            if field in event and (not isinstance(event[field], str) or not event[field].isascii() or not event[field].isdigit()):
                raise ValueError(f"Invalid {field}")
        for field in ("durationMs", "queueMs", "platformSeconds", "captureElapsedSeconds"):
            if field in event:
                seconds(event[field])
        total = len(event["items"]) + omitted
        if _runtime_count(event.get("totalItems", total), "totalItems") != total:
            raise ValueError("Inconsistent runtime item counts")
        for item in event["items"]:
            if not isinstance(item, dict) or not isinstance(item.get("path", ""), str):
                raise ValueError("Invalid runtime item")
            name = item.get("path", "").split(".", 1)[0]
            try:
                package_key(name)
            except ValueError:
                gaps.append("Unresolved object path")
                continue
            item["package"] = name
    return dict(events=data["events"], gaps=sorted(set(gaps)), droppedEvents=dropped)


def load_usage(path):
    data = legacy(path) if path.suffix.lower() == ".sqlite" else read_json(path)
    if data.get("schema") == "Extended.Assets.1":
        return runtime_usage(data)

    if data.get("schema") != "Extended.AssetLoads.1":
        raise ValueError("Unsupported load trace schema")
    if not all(isinstance(data.get(table), list) for table in TABLES[:3]):
        raise ValueError("Incomplete load tables")
    context = data.get("context", {})
    gaps = list(data.get("gaps", []))
    requests, packages = defaultdict(list), defaultdict(list)
    for i, row in enumerate(data["load_requests"]):
        seconds(row["start_seconds"])
        seconds(row["duration_ms"])
        row["packages"] = []
        if str(row.get("id", "")) not in ("", "0"):
            requests[identity(row, context), str(row["id"])].append(i)
    for i, row in enumerate(data["package_loads"]):
        try:
            name = package_key(row["package"])
        except ValueError:
            row["match"] = "unresolved"
            gaps.append("Unresolved package names")
            continue
        seconds(row["total_ms"])
        capture = identity(row, context)
        matches = requests[capture, str(row.get("request_id", ""))]
        row["match"] = "matched" if len(matches) == 1 else "ambiguous" if matches else "unmatched"
        row["exports"] = []
        row["requestIndex"] = matches[0] if len(matches) == 1 else None
        packages[capture, name].append(i)
        if len(matches) == 1:
            data["load_requests"][matches[0]]["packages"].append(i)
        else:
            gaps.append("Ambiguous or unmatched package requests")
    for request in data["load_requests"]:
        request["partial"] = len(request["packages"]) != _integer(request["package_count"], "package_count")
        if request["partial"]:
            gaps.append("Partial load requests")
    for i, row in enumerate(data["export_loads"]):
        try:
            name = package_key(row["package"])
        except ValueError:
            row["match"] = "unresolved"
            gaps.append("Unresolved export names")
            continue
        matches = packages[identity(row, context), name]
        if row.get("package_id") is not None:
            matches = [j for j in matches if str(data["package_loads"][j].get("id")) == str(row["package_id"])]
        row["match"] = "matched" if len(matches) == 1 else "ambiguous" if matches else "unmatched"
        if len(matches) == 1:
            data["package_loads"][matches[0]]["exports"].append(i)
        else:
            gaps.append("Ambiguous or unmatched exports")
    data["gaps"] = sorted(set(gaps))
    return data
