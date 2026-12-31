#!/usr/bin/env python3
"""Foundation Asset Inspector and EFAssetAudit shared offline analysis."""
from __future__ import annotations

import argparse
import html
import json
import sqlite3
import sys
from collections import defaultdict
from pathlib import Path

from ef_asset_cook import _integer, compare_cook_manifests, package_key, publish, read_json
from ef_asset_usage import load_usage

SCHEMA = "Extended.AssetReport.1"


def cycles(nodes, forward, reverse):
    """Iterative Kosaraju traversal. A deep or cyclic project must not exhaust the Python stack."""
    order, seen = [], set()
    for node in nodes:
        todo = [(node, False)]
        while todo:
            current, done = todo.pop()
            if done:
                order.append(current)
            elif current not in seen:
                seen.add(current)
                todo.append((current, True))
                todo.extend((n, False) for n in forward.get(current, ()))
    seen.clear()
    groups = []
    for node in reversed(order):
        if node in seen:
            continue
        group, stack = [], [node]
        while stack:
            current = stack.pop()
            if current not in seen:
                group.append(current)
                seen.add(current)
                stack.extend(reverse.get(current, ()))
        if len(group) > 1 or node in forward.get(node, ()):
            groups.append(sorted(group))
    return sorted(groups)


def reach(roots, forward):
    visited, stack = set(), list(roots)
    while stack:
        key = stack.pop()
        if key not in visited:
            visited.add(key)
            stack.extend(forward.get(key, ()))
    return visited


def strings(obj, key):
    values = obj.get(key, [])
    if not isinstance(values, list) or not all(isinstance(v, str) and v for v in values):
        raise ValueError(f"Invalid {key}")
    return values


def graph_data(doc, profile):
    old = doc.get("schema") == "Extended.AssetAudit.1"
    if not old and doc.get("schema") != "Extended.AssetGraph.1":
        raise ValueError("Unsupported dependency graph")
    if not isinstance(doc.get("packages"), list) or not isinstance(doc.get("gaps"), list):
        raise ValueError("Incomplete graph")
    if not old and not all(isinstance(doc.get(k), list) for k in ("edges", "roots", "activeSources")):
        raise ValueError("Incomplete graph")
    gaps = set(strings(doc, "gaps"))
    if old:
        gaps.add("Legacy chains cannot establish full graph coverage")
    if doc.get("candidates"):
        gaps.add("Candidate filter limits report rows")
    for name in set(strings(profile, "expectedSources")) - set(strings(doc, "activeSources")):
        gaps.add(f"Missing source: {name}")
    roots = {package_key(row["package"]): dict(row) for row in doc.get("roots", [])}
    required = {package_key(s) for s in strings(profile, "required")}
    for key, row in roots.items():
        row["required"] = key in required
    for root in strings(profile, "roots"):
        if package_key(root) not in roots:
            gaps.add("Missing root: " + root)
    if not roots:
        gaps.add("No verified graph roots")
    edges = {}
    forward, reverse = defaultdict(set), defaultdict(set)
    for edge in doc.get("edges", []):
        a, b = package_key(edge["from"]), package_key(edge["to"])
        if edge["kind"] not in {"Hard", "Soft", "Manage"} or edge.get("scope", "Unknown") not in {"Game", "Editor", "Unknown"}:
            raise ValueError("Unsupported dependency kind or scope")
        edges[a, b, edge["kind"], edge.get("scope", "Unknown")] = edge
        forward[a].add(b)
        reverse[b].add(a)
    visited = reach(roots, forward)
    if not old and (len(visited) != doc.get("visitedPackages") or forward.keys() - visited):
        raise ValueError("Incomplete graph or inconsistent package count")
    return roots, [edges[k] for k in sorted(edges)], forward, reverse, visited, gaps


def analyze(graph=None, profile=None, inventory=None, baseline=None, traces=()):
    profile = profile or {}
    for key in ("sourcesComplete", "allTargetsCovered", "usageComplete"):
        if key in profile and type(profile[key]) is not bool:
            raise ValueError(f"Invalid {key}")
    for key, low, high in (("maxDepth", 0, 32), ("maxPackages", 1, 50000), ("maxEdges", 1, 500000)):
        if key in profile and not low <= _integer(profile[key], key) <= high:
            raise ValueError(f"Invalid {key}")
    if type(profile.get("version", 1)) is not int or profile.get("version", 1) != 1:
        raise ValueError("Unsupported profile version")
    if baseline and not inventory:
        raise ValueError("Baseline needs a current inventory")
    comparison = compare_cook_manifests(inventory, baseline) if inventory else {}
    target = comparison.get("context", {})
    build = target.get("buildId", "")
    graph = graph if graph is not None else dict(schema="Extended.AssetGraph.1", packages=[], roots=[], edges=[],
                          visitedPackages=0, gaps=["No dependency graph"], activeSources=[])
    roots, edges, forward, reverse, visited, gaps = graph_data(graph, profile)
    graph_id = graph.get("buildId", "")
    if profile.get("buildId") and (graph_id or build) and profile["buildId"] != (graph_id or build):
        gaps.add("Profile and scan build IDs differ")
    same = bool(build and graph_id == build)
    if inventory and not same:
        gaps.add("Graph and inventory have no verified common build")
    graph_complete = bool(same and target.get("complete") and not gaps and profile.get("sourcesComplete") is True)
    if not inventory:
        gaps.add("No distribution inventory")
    if inventory and not target["complete"]:
        gaps.add("Incomplete distribution inventory")
        gaps.update(target["gaps"])
    if baseline and not comparison["budgetEligible"]:
        gaps.add("Baseline lacks compatible, complete measurements")
    if comparison.get("summary", {}).get("unknown_sizes"):
        gaps.add("Unknown package sizes")
    if baseline:
        gaps.update(comparison["baseline"]["gaps"])
    for key in ("platform", "configuration", "packaging", "distribution", "compression", "engine", "method", "buildId"):
        # A v1 manifest lacks target metadata. Retain its informative totals while
        # forbidding budget decisions and never inferring missing metadata from a profile.
        if key in profile and key in target and target[key] != profile[key]:
            raise ValueError(f"Target profile mismatch for {key}")
    if not profile.get("sourcesComplete") and inventory:
        gaps.add("Target source coverage is unconfirmed")

    packages, findings = {}, []
    def package(name):
        return packages.setdefault(package_key(name), dict(package=name, bytes=None, compressed_bytes=None,
                                                           cooked=None, distributed=None, chunks=[], usage=[]))

    def finding(code, level, name, reason, action, verify, **extra):
        findings.append(dict(code=code, severity=level, package=name, reason=reason, action=action, verify=verify, **extra))

    for row in graph["packages"]:
        data = package(row["package"])
        for field in ("source", "chain", "status"):
            data[field] = row.get(field, "")
    for root in roots.values():
        package(root["package"])
    for edge in edges:
        package(edge["from"])
        package(edge["to"])
    for name, classes in graph.get("classes", {}).items():
        package(name)["classes"] = classes
    current = {}
    for index, row in enumerate(comparison.get("rows", [])):
        data = package(row["package"])
        data.update(comparison=index, change=row["status"], delta_bytes=row["delta_bytes"])
        if row["status"] != "removed":
            current[package_key(row["package"])] = data
            data.update({k: row[k] for k in ("bytes", "compressed_bytes", "cooked", "distributed", "chunks")})
    for name in strings(profile, "sourcePackages"):
        package(name)["inSource"] = True
    for key, data in packages.items():
        data["reachable"] = key in visited if graph.get("schema") == "Extended.AssetGraph.1" else None
        if key not in current and target.get("complete"):
            data.update(cooked=False, distributed=False)

    observed = False
    usage = []
    for trace in traces:
        stream = load_usage(trace)
        gaps.update(stream["gaps"])
        usage.append(stream)
        stream_id = len(usage) - 1
        context = stream.get("context", {})
        for table in ("events", "package_loads", "export_loads", "cook_packages"):
            for i, row in enumerate(stream.get(table, [])):
                same_build = bool(build and row.get("buildId", context.get("buildId")) == build)
                if not same_build:
                    gaps.add("Usage or archive lacks a matching build ID")
                for item in row["items"] if table == "events" else (row,):
                    name = item.get("package")
                    if not name or row.get("match") == "unresolved":
                        continue
                    if same_build and (table == "package_loads" or (table == "events" and row["stage"] in {"Completed", "Sync"} and item.get("code") in {"Ready", "Success"})):
                        observed = True
                    ref = dict(stream=stream_id, table=table, row=i, sameBuild=same_build)
                    package(name)["usage"].append(ref)
                    if table == "package_loads" and row["total_ms"] >= 10:
                        finding("asset_loading", "warning", name, f'{row["total_ms"]:.2f} ms summed thread time',
                                "Inspect package and export timings", "Repeat the capture in the same window", evidence=ref)

    for group_id, group in enumerate(cycles(sorted(visited), forward, reverse)):
        for key in group:
            packages[key]["cycle"] = group_id
    for name in strings(profile, "required"):
        row = package(name)
        if target.get("complete") and row.get("distributed") is not True:
            row["distributed"] = False
            finding("required_missing", "error", name, "Absent from complete distribution",
                    "Check cook and staging rules", "Rebuild and inspect every target container")
    for name in strings(profile, "forbidden"):
        if target.get("configuration") == "Shipping" and current.get(package_key(name), {}).get("distributed"):
            finding("forbidden_shipping", "error", name, "Forbidden package shipped",
                    "Remove its dependency or cook rule", "Check final Shipping inventory")
    if graph_complete:
        for key, row in packages.items():
            if key in visited:
                continue
            if row["distributed"]:
                finding("unexplained", "warning", row["package"], "No recorded path from configured roots",
                        "Inspect dynamic loads and packaging settings", "Rescan with external roots")
            elif (row.get("inSource") and not row["usage"] and not gaps and observed
                  and profile.get("allTargetsCovered") is True and profile.get("usageComplete") is True):
                finding("cleanup_candidate", "info", row["package"], "No path, shipment or observed use",
                        "Review manually with the content owner", "Verify all targets and playtests before editing")
    for root, limit in profile.get("rootBudgets", {}).items():
        key = package_key(root)
        _integer(limit, "root budget")
        if not same or key not in roots:
            gaps.add("No matching root budget measurements for " + root)
            continue
        group = reach([key], forward)
        sizes = [packages[k]["bytes"] for k in group]
        known = sum(n or 0 for n in sizes)
        roots[key].update(knownBytes=known, unknownSizes=sizes.count(None), packageCount=len(group))
        if None in sizes:
            gaps.add("Missing measurements below " + root)
        if known > limit:
            finding("root_budget", "error", root, f"{known} known bytes exceed {limit}",
                    "Inspect shared packages and expensive edges", "Repeat reachability analysis after cook")
    if "growthBudget" in profile:
        limit = _integer(profile["growthBudget"], "growthBudget")
        delta = comparison.get("summary", {}).get("delta_bytes")
        if not comparison.get("budgetEligible") or delta is None:
            gaps.add("No eligible growth measurement")
        elif delta > limit:
            finding("growth_budget", "error", "", f"Growth of {delta} bytes exceeds {limit}",
                    "Inspect package deltas", "Compare the next build against the same baseline")
    for reason in sorted(gaps):
        finding("incomplete", "info", "", reason, "Restore the missing inputs", "Run again with complete coverage")
    context = dict(profile=profile, graphBuildId=graph_id, buildId=build, sameBuild=same)
    coverage = dict(gaps=sorted(gaps), notes=graph.get("notes", []), activeSources=sorted(graph.get("activeSources", [])),
                    **{k: graph.get(k) for k in ("candidates", "maxDepth", "maxPackages", "maxEdges")})
    return dict(schema=SCHEMA, context=context, coverage=coverage, roots=[roots[k] for k in sorted(roots)],
                packages=[packages[k] for k in sorted(packages)], edges=edges, usage=usage, comparison=comparison,
                findings=sorted(findings, key=lambda f: (f["code"], f["package"], f["reason"])))


def summary_html(report):
    """Static local summary. Render only report values and never embed executable trace data."""
    def escape(value):
        return html.escape(str(value)) if value is not None else "Unknown"

    def size(value, *, signed=False):
        if value is None:
            return "Unknown"
        if abs(value) < 1024:
            return (f"{value:+,}" if signed else f"{value:,}") + " B"
        unit, scale = ("MiB", 1 << 20) if abs(value) >= 1 << 20 else ("KiB", 1024)
        amount = value / scale
        return (f"{amount:+,.2f}" if signed else f"{amount:,.2f}") + " " + unit

    comparison = report["comparison"]
    target = comparison.get("context", {})
    totals = comparison.get("summary", {})
    lines = ['''<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Foundation Asset Inspector</title>
<style>
body{font:15px/1.5 system-ui,sans-serif;background:#111820;color:#e4edf5;max-width:1100px;margin:3rem auto;padding:0 4%}
main{display:flex;flex-wrap:wrap;gap:1px;margin:2rem 0}section{background:#1c2835;padding:1rem;flex:1 0 155px}
b{display:block;font:600 1.4rem/2 system-ui;color:#85dcd3}small,section{color:#aec3d5}
h1{font-size:2rem;line-height:1.1;margin:.5rem 0}h2{font-size:1.1rem;margin:2rem 0 .4rem}
table{border-collapse:collapse;width:100%;font-variant-numeric:tabular-nums}th,td{text-align:left;padding:.65rem;border-bottom:1px solid #304153}
td:first-child{overflow-wrap:anywhere}th{color:#aec3d5}div{overflow:auto}.error{color:#ff9b93}.warning{color:#ffd18a}
</style><small>UNREAL EXTENDED FOUNDATION</small><h1>Asset Inspector</h1>''']
    lines.append(" · ".join(escape(target.get(key)) for key in ("buildId", "platform", "configuration", "packaging")))
    cards = [("Inventory", size(totals.get("total_bytes"))), ("Growth", size(totals.get("delta_bytes"), signed=True)),
             ("Known packages", len(report["packages"])), ("Coverage gaps", len(report["coverage"]["gaps"]))]
    lines.append("<main>" + "".join(f"<section>{label}<b>{value}</b></section>" for label, value in cards) + "</main>")
    lines.append("<h2>Findings</h2>")
    if not report["findings"]:
        lines.append("<p>No findings for this profile.</p>")
    for finding in report["findings"][:100]:
        level = finding["severity"]
        lines.append(f'<p><strong class="{escape(level)}">{escape(level)} · {escape(finding["code"])}</strong> '
                     + escape(finding["package"]) + "<br>" + escape(finding["reason"]) + "<br><small>"
                     + escape(finding["action"]) + " · " + escape(finding["verify"]) + "</small></p>")
    if len(report["findings"]) > 100:
        lines.append("<p>Showing 100 findings. Review the full JSON for remaining results.</p>")
    rows = sorted(comparison.get("rows", []), key=lambda r: -abs(r["delta_bytes"] or 0))
    if rows:
        lines.append("<h2>Packages by absolute change</h2><div><table><tr><th>Package</th><th>Status</th>"
                     "<th>Previous</th><th>Current</th><th>Change</th><th>Chunks</th></tr>")
        for row in rows[:100]:
            cells = (row["package"], row["status"], size(row["baseline_bytes"]), size(row["bytes"]),
                     size(row["delta_bytes"], signed=True), ", ".join(map(str, row["chunks"])))
            lines.append("<tr>" + "".join(f"<td>{escape(v)}</td>" for v in cells) + "</tr>")
        lines.append("</table></div>")
    lines.append("<p><small>Up to 100 packages shown. Totals count shared packages once. "
                 "Open the JSON report in Foundation for paths, requests and measurement coverage.</small></p></html>")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("graph", "profile", "inventory", "baseline", "html"):
        parser.add_argument("--" + arg, type=Path)
    parser.add_argument("--trace", type=Path, action="append", default=[])
    parser.add_argument("--report", type=Path, required=True)
    parser.add_argument("--fail-on-policy", action="store_true")
    parser.add_argument("--require-complete", action="store_true")
    args = parser.parse_args()
    try:
        if not (args.graph or args.inventory or args.trace):
            raise ValueError("Provide a graph, inventory or trace")
        paths = [args.graph, args.profile, args.inventory, args.baseline, *args.trace]
        outputs = [args.report] + ([args.html] if args.html else [])
        if (len({p.resolve() for p in outputs}) != len(outputs)
                or any(out.resolve() == p.resolve() for p in paths if p for out in outputs)):
            raise ValueError("Output would replace another file")
        report = analyze(read_json(args.graph) if args.graph else None, read_json(args.profile) if args.profile else None,
                         args.inventory, args.baseline, args.trace)
        text = json.dumps(report, sort_keys=True, separators=(",", ":"), ensure_ascii=False, allow_nan=False)
        publish(args.report, text)
        if args.html:
            publish(args.html, summary_html(report))
        if (args.require_complete and report["coverage"]["gaps"]
                or args.fail_on_policy and any(f["severity"] == "error" for f in report["findings"])):
            return 1
        return 0
    except (ValueError, TypeError, KeyError, AttributeError, OSError, sqlite3.Error, OverflowError, RecursionError) as error:
        print(f"Asset audit failed: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
