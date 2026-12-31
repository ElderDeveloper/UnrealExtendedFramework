#!/usr/bin/env python3
"""Compare offline package manifests. Shared chunks contribute just once to install size."""
from __future__ import annotations

import argparse
import json
import re
import os
import tempfile
from pathlib import Path
from typing import Any

_MAX_BYTES = 128 * 1024 * 1024
_MAX_INTEGER = (1 << 63) - 1


def _integer(value: Any, field: str) -> int:
    if type(value) is not int or not 0 <= value <= _MAX_INTEGER:
        raise ValueError(f"{field} must be a nonnegative integer")
    return value


def _unique(pairs: list[tuple[str, Any]]) -> dict:
    row = dict(pairs)
    if len(row) != len(pairs):
        raise ValueError("Repeated field in cook manifest")
    return row


def _invalid(value):
    raise ValueError(f"Invalid number {value}")


def read_json(path: Path) -> dict:
    with path.open("rb") as stream:
        data = stream.read(_MAX_BYTES + 1)
    if len(data) > _MAX_BYTES:
        raise ValueError("File exceeds 128 MiB")
    try:
        raw = json.loads(data.decode("utf-8-sig"), object_pairs_hook=_unique, parse_constant=_invalid)
    except RecursionError as exc:
        raise ValueError("Document nesting is too deep") from exc
    if not isinstance(raw, dict):
        raise ValueError("Expected JSON object")
    return raw


def publish(path: Path, text: str):
    data = text.encode("utf-8")
    if len(data) > 64 * 1024 * 1024:
        raise ValueError("Report exceeds 64 MiB")
    path.parent.mkdir(parents=True, exist_ok=True)
    stream = tempfile.NamedTemporaryFile(dir=path.parent, delete=False)
    try:
        with stream:
            stream.write(data)
        os.replace(stream.name, path)
    finally:
        Path(stream.name).unlink(missing_ok=True)


def package_key(name: str) -> str:
    if (not isinstance(name, str) or len(name) > 1024 or not name.startswith("/")
            or any(not segment or not all(c.isalnum() or c in "_-" for c in segment)
                   for segment in name[1:].split("/"))):
        raise ValueError(f"Expected a mounted Unreal package name, got {str(name)[:128]}")
    return name.casefold()


TARGET = ("platform", "compression", "packaging", "configuration", "distribution", "engine", "method")


def _read_manifest(path: Path) -> tuple[dict, dict[str, dict]]:
    raw = read_json(path)
    version = _integer(raw.get("version"), "version")
    if version not in (1, 2):
        raise ValueError("Expected inventory version 1 or 2")
    context = {}
    for field in (TARGET + ("buildId",) if version == 2 else TARGET[:3]):
        value = raw.get(field)
        if not isinstance(value, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._+ /:-]{0,159}", value):
            raise ValueError(f"Invalid {field} identifier")
        context[field] = value
    context.update(version=version, gaps=[], complete=False)
    if version == 2:
        if type(raw.get("complete")) is not bool or not isinstance(raw.get("gaps"), list) or not all(isinstance(g, str) for g in raw["gaps"]):
            raise ValueError("Expected explicit inventory coverage")
        context.update(complete=raw["complete"] and not raw["gaps"], gaps=raw["gaps"], revision=raw.get("revision", ""))
    if not isinstance(raw.get("packages"), list):
        raise ValueError("Expected a packages array")
    packages: dict[str, dict] = {}
    for index, item in enumerate(raw["packages"]):
        name = item.get("package") if isinstance(item, dict) else None
        key = package_key(name)
        size = _integer(item.get("bytes"), "bytes") if version == 1 or item.get("bytes") is not None else None
        cooked = item.get("cooked", True)
        distributed = item.get("distributed") if version == 2 else None
        if type(cooked) is not bool or (distributed is not None and type(distributed) is not bool):
            raise ValueError("Invalid cook or distribution status")
        if version == 2 and context["complete"] and distributed is None:
            raise ValueError("Complete inventory requires explicit distribution status")
        packed = item.get("compressed_bytes")
        if packed is not None:
            packed = _integer(packed, "compressed_bytes")
        chunks = item.get("chunks", [])
        if not isinstance(chunks, list):
            raise ValueError("chunks must be an array of numeric chunk IDs")
        row = packages.setdefault(key, {"package": name, "bytes": size, "compressed_bytes": packed,
                                            "chunks": set(), "cooked": cooked, "distributed": distributed})
        if row["cooked"] != cooked or row["distributed"] != distributed:
            raise ValueError("Conflicting cook or distribution status")
        if size != row["bytes"] or (packed is not None and row["compressed_bytes"] not in (None, packed)):
            raise ValueError(f"Conflicting package sizes at record {index}")
        if packed is not None:
            row["compressed_bytes"] = packed
        row["chunks"].update(_integer(chunk, "chunk") for chunk in chunks)
    return context, packages


def _sum(rows: list[dict], key: str) -> int | None:
    if any(row[key] is None for row in rows):
        return None
    return _integer(sum(row[key] for row in rows), "aggregate size")


def _diff(current: int | None, previous: int | None) -> int | None:
    return current - previous if current is not None and previous is not None else None


def _sizes(current: list[dict], baseline: list[dict] | None) -> dict:
    size = _sum(current, "bytes")
    packed = _sum(current, "compressed_bytes")
    old_size = _sum(baseline, "bytes") if baseline is not None else None
    old_packed = _sum(baseline, "compressed_bytes") if baseline is not None else None
    return {"known_bytes": _integer(sum(row["bytes"] or 0 for row in current), "known bytes"),
            "unknown_sizes": sum(row["bytes"] is None for row in current),
            "known_compressed_bytes": _integer(sum(row["compressed_bytes"] or 0 for row in current), "packed bytes"),
            "unknown_compressed_sizes": sum(row["compressed_bytes"] is None for row in current),
            "bytes": size, "baseline_bytes": old_size, "delta_bytes": _diff(size, old_size),
            "compressed_bytes": packed, "baseline_compressed_bytes": old_packed,
            "delta_compressed_bytes": _diff(packed, old_packed)}


def _chunks(packages: dict[str, dict]) -> dict[int, list[dict]]:
    by_id: dict[int, list[dict]] = {}
    for package in packages.values():
        for chunk in package["chunks"]:
            by_id.setdefault(chunk, []).append(package)
    return by_id


def compare_cook_manifests(current: Path, baseline: Path | None = None) -> dict:
    context, now = _read_manifest(current)
    before: dict[str, dict] = {}
    comparing = baseline is not None
    previous_context = None
    if baseline is not None:
        previous_context, before = _read_manifest(baseline)
        if any(context.get(k) != previous_context.get(k) for k in TARGET[:3]):
            raise ValueError("Cannot compare different platforms, compression or packaging configurations")
        if context["version"] != previous_context["version"] or any(
                context.get(k) != previous_context.get(k) for k in ("configuration", "distribution")):
            raise ValueError("Incompatible build scopes or manifest versions")
    summary = _sizes(list(now.values()), list(before.values()) if comparing else None)
    summary["total_bytes"] = summary.pop("bytes")
    summary.update(package_count=len(now), baseline_package_count=len(before) if comparing else None)
    summary.update({key: 0 if comparing else None for key in ("added", "removed", "grown", "reduced", "unchanged", "moved", "unknown")})
    rows = []
    for key in sorted(now.keys() | before.keys()):
        new, old = now.get(key), before.get(key)
        row = _sizes([new] if new else [], ([old] if old else []) if comparing else None)
        status = "present"
        if comparing:
            status = ("added" if not old else "removed" if not new else "unknown" if row["delta_bytes"] is None
                      else "grown" if row["delta_bytes"] > 0
                      else "reduced" if row["delta_bytes"] < 0
                      else "moved" if new["chunks"] != old["chunks"] else "unchanged")
            summary[status] += 1
        row.update(package=(new or old)["package"], status=status,
                   cooked=new["cooked"] if new else False, distributed=new["distributed"] if new else None,
                   chunks=sorted(new["chunks"]) if new else [],
                   baseline_chunks=sorted(old["chunks"]) if old else [])
        rows.append(row)
    chunks, previous_chunks = _chunks(now), _chunks(before)
    chunk_rows = [{"chunk": key, **_sizes(chunks.get(key, []), previous_chunks.get(key, []) if comparing else None)}
                  for key in sorted(chunks.keys() | previous_chunks.keys())]
    # Inventory totals count logical packages. Also report verified distribution separately
    # so a cooked-but-not-shipped package cannot be mistaken for installation growth.
    if context["version"] == 2:
        distributed = [r for r in now.values() if r["distributed"]]
        previous = [r for r in before.values() if r["distributed"]] if comparing else None
        summary["distribution"] = _sizes(distributed, previous)
        summary["distribution"]["complete"] = context["complete"]
        if not context["complete"] or (comparing and not previous_context["complete"]):
            summary["distribution"].update(delta_bytes=None, delta_compressed_bytes=None)
    compatible = bool(previous_context and context["complete"] and previous_context["complete"]
                      and all(context.get(k) == previous_context.get(k) for k in TARGET))
    return {"summary": summary, "rows": rows, "chunks": chunk_rows, "context": context,
            "baseline": previous_context, "budgetEligible": compatible}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("current", type=Path)
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(compare_cook_manifests(args.current, args.baseline), indent=2, allow_nan=False))
    except (ValueError, OSError) as error:
        parser.error(str(error))
