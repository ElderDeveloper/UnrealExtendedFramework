"""Offline investigations over retained observations. Preserve native clocks and explicit owner evidence."""
from __future__ import annotations

import re
from bisect import bisect_left, bisect_right
from collections import Counter, defaultdict
from typing import Any

from perf_sentinel_contract import number

Row = dict[str, Any]
_MARK = re.compile(r"^(?:PerfSentinel:\s*)?(I\d+_A\d+_T\d+)_([A-Za-z0-9_]*?)"
                   r"(TravelStart|MapLoaded|ScreenHidden|InventorySyncStart|InventorySyncEnd|FrameworkTimeout)$")
_PSO = re.compile(r"Create(?:Graphics|Compute|RayTracing)?PipelineState|PipelineStateCache.*(?:Compile|Create)|PSO.*Compile", re.I)


def rows(data: Row, key: str) -> list[Row]:
    return [row for row in (data.get(key) or []) if isinstance(row, dict)]


def elapsed_ms(start: float | None, end: float | None) -> float | None:
    return round((end - start) * 1000, 4) if start is not None and end is not None and end >= start else None


def display(value: Any, digits: int = 2) -> str:
    observed = number(value)
    return f"{observed:.{digits}f}" if observed is not None else "unavailable"


def total(data: list[Row], field: str) -> float | None:
    values = [number(row.get(field)) for row in data]
    return sum(values) if values and None not in values else None


def hitch_details(native: Row, attribution: list[Row]) -> list[Row]:
    windows = {row.get("frame_index"): row for row in rows(native, "hitch_windows")}
    result = []
    for frame in attribution:
        window = windows.get(frame["frame_index"], {})
        if window.get("events_truncated") or (not windows and native.get("timing_events_truncated")):
            status = "truncated"
        elif not frame["top_contributors"]:
            status = "no_retained_scopes" if window else "window_unavailable"
        else:
            status = "retained_scopes"
        result.append({**frame, "status": status,
                       "label": f"Frame {frame['frame_index']}   {frame['duration_ms']:.2f} ms   {frame['dominant_thread']}   {status}"})
    return result


def transition_phases(native: Row, capture: Row, hitches: list[Row], threshold: float) -> list[Row]:
    """One half-open population per phase. A hold is an overlap, never a second frame population."""
    start, stop = number(capture.get("capture_start_seconds")), number(capture.get("capture_stop_seconds"))
    if start is None:
        return []
    marks = defaultdict(lambda: defaultdict(list))
    routes = defaultdict(set)
    for mark in rows(native, "bookmarks"):
        t = number(mark.get("time_seconds"))
        if t is None or t < start or (stop is not None and t > stop):
            continue
        match = _MARK.fullmatch(str(mark.get("text", "")).strip())
        if match:
            key, route, stage = match.groups()
            marks[key][stage].append(t)
            if route:
                routes[key].add(route)
    if not marks:
        return []
    frames = sorted((row for row in rows(native, "game_frames") if number(row.get("start_seconds")) is not None
                     and number(row.get("duration_ms")) is not None), key=lambda row: float(row["start_seconds"]))
    times = [float(row["start_seconds"]) for row in frames]
    by_id = {frame["frame_index"]: frame for frame in hitches}
    last_frame = max((number(row.get("end_seconds")) or 0 for row in frames), default=0)
    result = []
    for key, stages in sorted(marks.items(), key=lambda item: min(min(x) for x in item[1].values())):
        def single(stage: str) -> float | None:
            values = stages.get(stage, [])
            return values[0] if len(values) == 1 else None

        begin, loaded, hidden = (single(name) for name in ("TravelStart", "MapLoaded", "ScreenHidden"))
        hold, release = single("InventorySyncStart"), single("InventorySyncEnd")
        # A single-map hold has no travel pair. Its observed interval begins at the hold.
        same_map = begin is None and loaded is None and hold is not None
        if same_map:
            begin = hold
        common = {"transition": key, "route": next(iter(routes[key])) if len(routes[key]) == 1 else None,
                  "framework_timeout_reported": single("FrameworkTimeout") is not None,
                  "marker_times": {stage: values[:3] for stage, values in stages.items()}}
        ordered = [t for t in (begin, loaded, single("FrameworkTimeout"), hidden) if t is not None]
        if (any(len(values) != 1 for values in stages.values()) or len(routes[key]) > 1 or ordered != sorted(ordered)
                or (hold is not None and release is not None and release < hold)):
            result.append({**common, "status": "conflicting_markers", "label": f"{key}   conflicting markers, no phase assigned"})
            continue
        if begin is None:
            result.append({**common, "status": "missing_start", "label": f"{key}   missing TravelStart"})
            continue
        observed_end = stop if stop is not None else max(last_frame, max(max(x) for x in stages.values()))
        phases = [("same_map" if same_map else "transition", begin, hidden)] if loaded is None else [
            ("map_load", begin, loaded), ("post_load", loaded, hidden)]
        for phase, left, right in phases:
            end = right if right is not None else observed_end
            population = frames[bisect_left(times, left):bisect_left(times, end)]
            values = sorted(float(row["duration_ms"]) for row in population)
            slow = [row for row in population if float(row["duration_ms"]) >= threshold]
            retained = [by_id[row.get("index")] for row in slow if row.get("index") in by_id]
            top = sorted(({**scope, "frame_index": frame["frame_index"]} for frame in retained
                          for scope in frame["top_contributors"]), key=lambda row: row["self_ms"], reverse=True)

            def quantile(fraction: float) -> float | None:
                if not values:
                    return None
                position = (len(values) - 1) * fraction
                lo = int(position)
                return round(values[lo] + (values[min(lo + 1, len(values) - 1)] - values[lo]) * (position - lo), 4)

            overlap = None
            if hold is not None and release is not None:
                overlap = round(1000 * max(0, min(end, release) - max(left, hold)), 4)
            status = "missing_end" if right is None else "missing_map_loaded" if phase == "transition" else "complete"
            duration, observed = elapsed_ms(left, right), elapsed_ms(left, end)
            p95, p99 = quantile(.95), quantile(.99)
            issues = [] if stop is not None else ["missing_capture_stop"]
            if phase == "transition":
                issues.append("missing_map_loaded")
            if (hold is None) != (release is None):
                issues.append("incomplete_inventory_pair")
            if len(retained) != len(slow) or any(frame["status"] != "retained_scopes" for frame in retained):
                issues.append("partial_hitch_scopes")
            result.append({**common, "phase": phase, "status": status, "issues": issues,
                           "start_seconds": left, "end_seconds": end, "duration_ms": duration, "observed_ms": observed,
                           "inventory_overlap_ms": overlap, "map_loaded_seconds": loaded, "frame_count": len(values),
                           "p95_ms": p95, "p99_ms": p99, "hitch_count": len(slow) if values else None,
                           "top_contributors": top[:10],
                           "label": f"{key}   {phase}   {display(observed)} ms observed   {status}   {len(values)} frames   "
                                    f"P95 {display(p95)} ms   P99 {display(p99)} ms   InventorySync overlap {display(overlap)} ms"})
    return result


def phase_memory(phases: list[Row], counters: list[Row], alignment: Row) -> list[Row]:
    """Retain timestamped physical memory only. A trace-wide allocation delta cannot be divided by phase."""
    offset = number(alignment.get("offset_seconds"))
    if offset is None:
        return []
    samples = sorted((t + offset, value) for row in counters if row.get("app_foreground") is not False
                     and (t := number(row.get("platform_seconds"))) is not None
                     and (value := number(row.get("memory_used_physical_bytes"))) is not None)
    times = [t for t, _ in samples]
    result = []
    for phase in phases:
        if "start_seconds" not in phase:
            continue
        points = samples[bisect_left(times, phase["start_seconds"]):bisect_left(times, phase["end_seconds"])]
        phase["physical_sample_count"] = len(points)
        phase["physical_growth_mib"] = round((points[-1][1] - points[0][1]) / 1048576, 4) if len(points) >= 2 else None
        for t, value in points:
            result.append({"transition": phase["transition"], "phase": phase["phase"], "time_seconds": t, "physical_bytes": value,
                           "alignment": alignment["status"], "uncertainty_ms": alignment.get("uncertainty_ms"),
                           "label": f"{phase['transition']}   {phase['phase']}   {t:.3f} s   {value / 1048576:.2f} MiB physical"})
    return result


def load_request_costs(native: Row) -> list[Row]:
    packages = defaultdict(list)
    for row in rows(native, "package_loads"):
        if row.get("request_id") is not None:
            packages[str(row["request_id"])].append(row)
    requests = rows(native, "load_requests")
    counts = Counter(str(row.get("id")) for row in requests)
    limits = native.get("export_limits") or {}
    truncated = any((limits.get(key) or {}).get("truncated") for key in ("package_loads", "load_requests"))
    result = []
    for request in requests:
        raw = request.get("id")
        request_id = str(raw)
        valid = raw is not None and bool(request_id) and counts[request_id] == 1
        group = packages.get(request_id, []) if valid else []
        expected = number(request.get("package_count"))
        status = "ambiguous" if not valid else ("partial" if truncated or expected != len(group) else "complete")
        main, asynchronous = total(group, "main_thread_ms"), total(group, "async_loading_thread_ms")
        work = main + asynchronous if main is not None and asynchronous is not None else None
        elapsed, start = number(request.get("duration_ms")), number(request.get("start_seconds"))
        result.append({"request_id": raw, "name": request.get("name"), "status": status, "start_seconds": start,
                       "end_seconds": start + elapsed / 1000 if start is not None and elapsed is not None else None,
                       "elapsed_ms": elapsed, "main_thread_ms": main, "async_loading_thread_ms": asynchronous,
                       "observed_work_ms": work, "serialized_bytes": total(group, "serialized_bytes"),
                       "observed_packages": len(group), "expected_packages": expected, "export_truncated": bool(truncated),
                       "packages": [row.get("package") for row in group[:20]], "package_list_truncated": len(group) > 20,
                       "label": f"{request.get('name') or request_id}   {len(group)}/{display(expected, 0)} packages   {status}   "
                                f"{display(work)} ms work   {display(elapsed)} ms elapsed"})
    return result


def class_trends(events: list[Row], counters: list[Row], window: float) -> list[Row]:
    """Compare the last three visits with one complete post-GC census per exit, before the next entry."""
    visits, entered, gc = defaultdict(list), set(), []
    for event in sorted(events, key=lambda item: number(item.get("platform_seconds")) or 0):
        t = number(event.get("platform_seconds"))
        if t is None:
            continue
        kind = event.get("event")
        if kind == "gc":
            end = number(event.get("end_platform_seconds"))
            duration = number(event.get("duration_ms"))
            if end is None and duration is not None:
                end = t + duration / 1000
            if end is not None and end >= t:
                gc.append((t, end))
        world, level = str(event.get("world") or ""), str(event.get("level") or "")
        if not level or level == "<all levels>":
            continue
        key = world, level
        if kind == "level_added":
            if visits[key]:
                visits[key][-1][1] = min(visits[key][-1][1], t)
            entered.add(key)
        if kind == "level_removed" and key in entered:
            visits[key].append([t, t + window])
            entered.remove(key)
    census = []
    for row in counters:
        if row.get("world_inventory_status") != "observed" or row.get("has_class_breakdown") is not True:
            continue
        started = number(row.get("world_census_start_platform_seconds"))
        finished = number(row.get("world_census_end_platform_seconds"))
        if started is not None and finished is not None and started <= finished:
            census.append((started, finished, row))
    census.sort(key=lambda item: item[1])
    result = []
    for (world, level), exits in visits.items():
        if len(exits) < 3:
            continue
        snapshots = []
        for exit_time, limit in exits[-3:]:
            gc_end = next((end for start, end in gc if exit_time <= start <= end <= limit), None)
            sample = next(((finished, row) for start, finished, row in census if gc_end is not None
                           and start >= gc_end and finished <= limit and row.get("map_name") == world), None)
            snapshots.append({"exit": exit_time, "gc_end": gc_end, "census_end": sample[0] if sample else None,
                              "classes": {(group, item.get("class")): number(item.get("count"))
                                          for group in ("actor_classes", "component_classes", "uobject_classes")
                                          for item in rows(sample[1], group) if item.get("class")} if sample else {}})
        keys = sorted({key for snap in snapshots for key in snap["classes"]})
        for group, name in keys or [(None, None)]:
            values = [snap["classes"].get((group, name)) for snap in snapshots]
            if None in values:
                status = "inconclusive"
            elif values[0] < values[1] < values[2]:
                status = "investigate_growth"
            else:
                status = "no_sustained_growth"
            result.append({"world": world, "level": level, "group": group, "class": name, "counts": values,
                           "window_seconds": window, "status": status, "timebase": "process_platform_seconds",
                           "samples": [{k: snap[k] for k in ("exit", "gc_end", "census_end")} for snap in snapshots],
                           "label": f"{level}   {name or 'No complete census'}   {values}   {status}"})
    return sorted(result, key=lambda row: row["status"] != "investigate_growth")


def timer_costs(native: Row) -> list[Row]:
    result = []
    for timer in rows(native, "timing_scope_totals"):
        calls, self_ms = number(timer.get("instance_count")), number(timer.get("exclusive_ms"))
        if calls is None and self_ms is None:
            continue
        name = str(timer.get("timer") or "<unnamed>")
        path = timer.get("asset_path")
        attribution = "explicit_provider" if path else ("name_candidate" if re.search(r"\b(?:BP_|WBP_|ExecuteUbergraph_)", name) else "unknown")
        result.append({"timer": name, "kind": timer.get("kind"), "calls": calls, "self_ms": self_ms,
                       "asset_path": path, "attribution": attribution,
                       "label": f"{name}   {display(self_ms)} ms self   {display(calls, 0)} calls   {attribution}"})
    for rank, row in enumerate(sorted(result, key=lambda item: item["calls"] if item["calls"] is not None else -1, reverse=True), 1):
        row["calls_rank"] = rank
    return sorted(result, key=lambda item: item["self_ms"] if item["self_ms"] is not None else -1, reverse=True)


def owner_metrics(telemetry: list[Row]) -> list[Row]:
    result = []
    for event in telemetry:
        for spec in rows(event, "metrics"):
            if spec.get("owner_attribution_status") != "observed_live_object":
                continue
            result.append({"metric_id": spec.get("metric_id"), "value": number(spec.get("value")), "unit": spec.get("unit"),
                           "asset_path": spec.get("asset_path") or spec.get("class_asset_path"), "class": spec.get("class_path"),
                           "attribution": "observed_live_object", "event_id": event.get("event_id"),
                           "label": f"{spec.get('metric_id')}   {display(spec.get('value'))} {spec.get('unit')}   {spec.get('class_path')}"})
    return result


def pipeline_activity(native: Row, hitches: list[Row], counters: list[Row], telemetry: list[Row], alignment: Row,
                      cache_state: str) -> list[Row]:
    """Queue depth is a sample, never a per-material GPU measurement."""
    result = []
    ordered = sorted(hitches, key=lambda row: row["start_seconds"])
    starts = [row["start_seconds"] for row in ordered]
    retained = {row["frame_index"] for row in ordered}
    offset = number(alignment.get("offset_seconds"))
    for row in rows(native, "timing_events"):
        if row.get("frame_index") not in retained or not _PSO.search(str(row.get("timer", ""))):
            continue
        result.append({"source": "timing_events", "timer": row.get("timer"), "frame_index": row.get("frame_index"),
                       "start_seconds": row.get("start_seconds"), "end_seconds": row.get("end_seconds"),
                       "cache_state": cache_state, "label": f"Frame {row['frame_index']}   {row.get('timer')}   {cache_state} cache"})
    for source, inputs in (("runtime_counters", counters), ("telemetry_events", telemetry)):
        for row in inputs:
            depth = number(row.get("shader_jobs_remaining"))
            precache = number(row.get("pso_precache_requests_active"))
            if source == "runtime_counters" and max(depth or 0, precache or 0) <= 0:
                continue
            if source == "telemetry_events" and row.get("event_type") != "pipeline_state_created":
                continue
            platform = number(row.get("platform_seconds"))
            end = platform + offset if offset is not None and platform is not None else None
            duration = number(row.get("duration_ms")) if source == "telemetry_events" else None
            start = end - (duration or 0) / 1000 if end is not None else None
            matches = []
            if start is not None:
                # A duration ending at a frame boundary does not overlap the following frame.
                stop = bisect_left(starts, end) if end > start else bisect_right(starts, end)
                for i in range(max(0, bisect_right(starts, start) - 1), stop):
                    if ordered[i]["end_seconds"] > start:
                        matches.append(ordered[i]["frame_index"])
            state = row.get("cache_state") or cache_state
            result.append({"source": source, "start_seconds": start, "end_seconds": end, "duration_ms": duration,
                           "shader_jobs_remaining": depth if depth is not None and depth >= 0 else None,
                           "precache_active": precache if precache is not None and precache >= 0 else None, "cache_state": state, "asset_path": row.get("material_asset_path"),
                           "attribution": "explicit_provider" if row.get("material_asset_path") else "unknown",
                           "hitch_frames": matches[:20], "hitch_frames_truncated": len(matches) > 20,
                           "alignment": alignment.get("status"), "uncertainty_ms": alignment.get("uncertainty_ms"),
                           "label": f"{state} cache   {source}   " + (f"hitches {matches[:5]}" if matches else "no verified hitch overlap")})
    return result


def world_cells(telemetry: list[Row]) -> list[Row]:
    grouped = defaultdict(list)
    for event in telemetry:
        if event.get("event_type") != "world_partition_cell":
            continue
        key = tuple(str(event.get(field) or "") for field in ("run_id", "session_id", "process_id", "route", "cell_id", "occurrence_id"))
        if all(key):
            grouped[key].append(event)
    result = []
    for (run, session, process, route, cell, occurrence), observations in grouped.items():
        phases = ("requested", "loaded", "activated", "removed")
        times = {stage: [number(row.get("platform_seconds")) for row in observations if row.get("stage") == stage] for stage in phases}
        marks = [time for values in times.values() for time in values if time is not None]
        conflict = any(len(values) > 1 for values in times.values()) or marks != sorted(marks)
        stages = {stage: values[0] if len(values) == 1 else None for stage, values in times.items()}
        duration = None if conflict else elapsed_ms(stages["requested"], stages["activated"])
        status = "conflicting" if conflict else "complete" if all(t is not None for t in stages.values()) else "incomplete"
        result.append({"run_id": run, "session": session, "process": process, "route": route, "cell_id": cell,
                       "occurrence_id": occurrence, "status": status, "stage_times": stages, "timebase": "process_platform_seconds",
                       "request_to_active_ms": duration, "label": f"{route}   {cell}   {display(duration)} ms request to activation   {status}"})
    return result


def build_studies(native: Row, capture: Row, hitches: list[Row], threshold: float, events: list[Row], counters: list[Row],
                  telemetry: list[Row], metadata: Row, alignment: Row, window: float, cache_state: str,
                  cook: Row | None = None) -> tuple[Row, Row]:
    # Sidecars can contain bounded pre-capture history. It remains queryable in telemetry_events.
    current = [row for row in telemetry if (not metadata.get("session_id") or row.get("session_id") == metadata["session_id"])
               and (number(row.get("capture_elapsed_seconds")) or 0) >= 0]
    details = hitch_details(native, hitches)
    phases = transition_phases(native, capture, details, threshold)
    tables = {"transition_phases": phases, "phase_memory": phase_memory(phases, counters, alignment),
              "hitch_details": details, "load_request_costs": load_request_costs(native),
              "class_trends": class_trends(events, counters, window), "timer_costs": timer_costs(native),
              "blueprint_owners": owner_metrics(current), "world_cells": world_cells(current),
              "pipeline_activity": pipeline_activity(native, details, counters, current, alignment, cache_state),
              "runtime_engine_events": events, "cook_packages": (cook or {}).get("rows", []),
              "cook_chunks": (cook or {}).get("chunks", [])}
    native_threshold = number(native.get("hitch_threshold_ms"))
    summary = {"native_hitch_threshold_ms": native_threshold,
               "hitch_threshold_mismatch": native_threshold is not None and abs(native_threshold - threshold) > 1e-4,
               "table_counts": {key: len(value) for key, value in tables.items()}, "cache_state": cache_state,
               "capture_has_start": capture.get("capture_start_seconds") is not None,
               "capture_has_stop": capture.get("capture_stop_seconds") is not None,
               "scope_status_counts": dict(Counter(row["status"] for row in details)),
               "hitch_window_limit": native.get("hitch_windows_limit"), "windows_truncated": bool(native.get("hitch_windows_truncated")),
               "census_window_seconds": window, "cook": {key: cook[key] for key in ("context", "summary")} if cook else None}
    return summary, tables


def dashboard_projection(report: Row) -> Row:
    """Bound the Slate summary. The SQLite index resolves individual records and evidence IDs."""
    coverage, network, metrics = (report.get(key) or {} for key in ("coverage", "network", "metrics"))
    result = {key: report.get(key) for key in ("scenario", "summary", "budgets", "ci", "studies", "report_generation_id")}
    result["coverage"] = {key: coverage.get(key) for key in ("launch_requirements_satisfied", "missing_requested_providers",
                                                             "unavailable_requested_providers", "complete_for_requested_profile")}
    result["coverage"]["unsupported"] = [key for key, item in (coverage.get("providers") or {}).items()
                                             if isinstance(item, dict) and item.get("status") == "not_applicable"]
    result["metrics"] = {key: metrics.get(key) for key in ("frame_metrics_available", "frame_source", "memory_source", "duration_seconds",
                                                          "memory_growth_mb", "hitch_count", "sample_count")}
    context = metrics.get("capture_context") or {}
    result["metrics"]["capture_context"] = {key: context.get(key) for key in ("map_name", "process_role", "build_configuration",
                                                                             "capture_profile", "platform", "engine_build_version")}
    result["network"] = {key: network.get(key) for key in ("status", "packet_count", "total_socket_bytes", "delivered_packets",
                                                          "dropped_packets", "unknown_packets", "metrics", "runtime_sample_count")}
    result["network"]["top_content_costs"] = rows(network, "top_content_costs")[:15]
    result["network"]["runtime_truncated_samples"] = network.get("runtime_truncated_samples")
    result["regression"] = {key: value for key, value in (report.get("regression") or {}).items()
                            if key in {"status", "reason", "deltas", "baseline_updated"}}
    result["findings"] = []
    for row in rows(report, "findings")[:24]:
        entry = {key: row.get(key) for key in ("severity", "title", "category", "evidence_level", "rule_id", "suggested_next_step")}
        if number(row.get("confidence")) is not None:
            entry["confidence"] = number(row["confidence"])
        entry["evidence"] = [str(item)[:256] for item in (row.get("evidence") or [])[:4]]
        entry["evidence_ids"] = (row.get("evidence_ids") or [])[:4]
        result["findings"].append(entry)
    return result


def share_summary(report: Row) -> Row:
    """Only fixed keys, numeric observations and booleans may leave the local report directory."""
    metrics = report.get("metrics") or {}
    ci = report.get("ci") or {}
    regression = report.get("regression") or {}
    p99 = (regression.get("deltas") or {}).get("p99") or {}
    network = (report.get("network") or {}).get("metrics") or {}
    return {"schema_version": 1,
            "frame": {key: number((metrics.get("frame_ms") or {}).get(key)) for key in ("median", "p95", "p99", "max")},
            "p99_delta": {key: number(p99.get(key)) for key in ("absolute_ms", "percent")},
            "sample_count": number(metrics.get("sample_count")), "hitches_per_minute": number(metrics.get("hitches_per_minute")),
            "memory_growth_mib": number(metrics.get("memory_growth_mb")),
            "network": {key: number(network.get(key)) for key in ("peak_outgoing_kib_per_second", "peak_incoming_kib_per_second",
                                                                 "peak_rtt_ms", "peak_loss_percent", "peak_reliable_backlog")},
            "ci": {key: ci.get(key) if isinstance(ci.get(key), bool) else None for key in ("enabled", "passed", "advisory_all_passed")},
            "complete_for_requested_profile": bool((report.get("coverage") or {}).get("complete_for_requested_profile"))}
