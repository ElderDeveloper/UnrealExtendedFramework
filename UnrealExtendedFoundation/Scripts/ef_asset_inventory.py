#!/usr/bin/env python3
"""Produce an inventory from cooked records and explicit container listings of one build."""
from __future__ import annotations

import argparse
import csv
import json
import re
import tempfile
from pathlib import Path

from ef_asset_cook import _integer, _read_manifest, package_key, publish, read_json


def package_id(value):
    if value is None or value == "":
        return None
    text = str(value).strip()
    if not re.fullmatch(r"(?:0[xX][0-9A-Fa-f]+|[0-9]+)", text):
        raise ValueError("Expected decimal or 0x-prefixed package ID")
    ident = int(text, 16 if text.lower().startswith("0x") else 10)
    if ident >= 1 << 64:
        raise ValueError("Package ID exceeds 64 bits")
    return ident


def listing_filename(line):
    """Extract an asset path from a single UnrealPak or staged file list entry."""
    match = re.search(r'"([^"]+\.(?:uasset|umap))"', line, re.I)
    if not match and "LogPakFile:" in line:
        match = re.search(r'(?:^|\s)([^\s"]+\.(?:uasset|umap))(?=\s|$)', line, re.I)
    name = (match.group(1) if match else line.strip().split("\t")[0]).replace("\\", "/")
    return name if name.lower().endswith((".umap", ".uasset")) else None


def listing(path):
    """Read UnrealPak -List log, staged file list or a normalized IoStore/Pak CSV."""
    if path.stat().st_size > 128 * 1024 * 1024:
        raise ValueError("Container listing exceeds 128 MiB")
    with path.open(encoding="utf-8-sig") as stream:
        if path.suffix.lower() == ".csv":
            reader = csv.DictReader(stream)
            if not set(reader.fieldnames or []) & {"PackageName", "PackageId", "Filename"}:
                raise ValueError("Unrecognized container CSV")
            for item in reader:
                yield item.get("PackageName"), item.get("PackageId"), item.get("Filename"), item.get("Chunk")
        else:
            for line in stream:
                name = listing_filename(line)
                if name:
                    yield None, None, name, None


def produce(cook, sources, complete, mounts):
    if not cook.get("buildId") or not isinstance(cook.get("packages"), list):
        raise ValueError("Cook records require buildId and packages")
    result = dict(cook, version=2)
    gaps = list(cook.get("gaps", []))
    if not sources:
        gaps.append("No container listings")
    rows, ids = {}, {}
    for item in cook["packages"]:
        key = package_key(item["package"])
        if key in rows:
            raise ValueError("Duplicate cook record")
        rows[key] = dict(item, cooked=True, distributed=None, chunks=set())
        if item.get("id") is not None:
            ident = package_id(item["id"])
            if ident in ids:
                raise ValueError("Ambiguous package ID")
            ids[ident] = key
    prefixes = sorted(mounts, key=len, reverse=True)
    for path, build, chunk in sources:
        if build != cook["buildId"]:
            raise ValueError("Container and cook build IDs differ")
        seen = failures = 0
        try:
            for name, ident, filename, override in listing(path):
                ident = package_id(ident)
                if not name and ident in ids:
                    name = rows[ids[ident]]["package"]
                if not name and filename:
                    filename = filename.replace("\\", "/")
                    if not filename.lower().endswith((".umap", ".uasset")):
                        continue
                    for prefix in prefixes:
                        if filename.startswith(prefix):
                            name = mounts[prefix] + filename[len(prefix):].rsplit(".", 1)[0]
                            break
                if not name:
                    failures += 1
                    continue
                key = package_key(name)
                if ident in ids and ids[ident] != key:
                    raise ValueError("Package ID conflicts with name")
                row = rows.setdefault(key, dict(package=name, bytes=None, cooked=False, distributed=True, chunks=set()))
                row["distributed"] = True
                row["chunks"].add(_integer(int(override or chunk), "chunk"))
                seen += 1
        except (OSError, UnicodeError, csv.Error) as error:
            gaps.append(f"Unreadable listing {path.name} ({type(error).__name__})")
        if not seen:
            gaps.append(f"No packages recognized in {path.name}")
        if failures:
            gaps.append(f"{failures} unresolved package IDs or paths in {path.name}")
    result["complete"] = bool(complete and not gaps)
    result["gaps"] = gaps
    result["packages"] = []
    for key, row in sorted(rows.items()):
        if row["distributed"] is None and result["complete"]:
            row["distributed"] = False
        result["packages"].append(dict(row, chunks=sorted(row["chunks"])))
    return result


def manifest_v1(inventory):
    missing = [r["package"] for r in inventory["packages"] if r.get("bytes") is None]
    if missing:
        raise ValueError("Missing byte measurements for " + ", ".join(missing))
    return dict(version=1, **{k: inventory[k] for k in ("platform", "compression", "packaging")},
                packages=[{k: row[k] for k in ("package", "bytes", "compressed_bytes", "chunks") if k in row}
                          for row in inventory["packages"]])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cook", type=Path)
    parser.add_argument("--listing", action="append", nargs=3, default=[], metavar=("PATH", "BUILD_ID", "CHUNK"))
    parser.add_argument("--mount", action="append", nargs=2, default=[], metavar=("PREFIX", "MOUNT"))
    parser.add_argument("--complete", action="store_true", help="All expected containers, including DLC, are listed")
    parser.add_argument("--v1", action="store_true")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        sources = [(Path(path), build, chunk) for path, build, chunk in args.listing]
        if args.out.resolve() in [p.resolve() for p in [args.cook, *(s[0] for s in sources)]]:
            raise ValueError("Output would replace an input")
        data = produce(read_json(args.cook), sources, args.complete, dict(args.mount))
        if args.v1:
            data = manifest_v1(data)
        with tempfile.TemporaryDirectory() as temp:
            check = Path(temp) / "inventory.json"
            document = json.dumps(data, allow_nan=False, sort_keys=True)
            publish(check, document)
            _read_manifest(check)
            publish(args.out, document)
    except (ValueError, KeyError, TypeError, OSError) as error:
        parser.error(str(error))
