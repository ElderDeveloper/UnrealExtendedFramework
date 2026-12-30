#!/usr/bin/env python3
"""PerfSentinel offline trace analyzer.

This script is intentionally project-agnostic. It consumes a .utrace, metadata
sidecar, optional spike/fallback NDJSON files, and optional UnrealInsights.exe,
then writes LLM-readable JSON and Markdown findings.
"""

from __future__ import annotations

import argparse
import csv
import json
import math
import re
import sqlite3
import statistics
import subprocess
import sys
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

from perf_sentinel_contract import atomic_write_json, comparison_readiness, finalize_agent_contract, persist_agent_contract, publish_agent_contract
from perf_sentinel_brief import compute_time_alignment, write_llm_brief
from perf_sentinel_studies import build_studies, dashboard_projection, share_summary


ANALYZER_NAME = "perf_sentinel_analyze.py"
SCHEMA_VERSION = 4

OBJECT_TIMER_PATTERNS = [
    re.compile(r"\b(?P<target>[A-Za-z][A-Za-z0-9_]*_C_UAID_[A-Fa-f0-9]+)\b"),
    re.compile(r"\bExecuteUbergraph_(?P<target>[A-Za-z][A-Za-z0-9_]*)\b"),
    re.compile(r"\b(?P<target>(?:BP|WBP|UI|Widget)_[A-Za-z][A-Za-z0-9_]*(?:_C)?)\b"),
]


def utc_now_iso() -> str:
    return datetime.now(timezone.utc).replace(microsecond=0).isoformat().replace("+00:00", "Z")


def ue_cli_path(path: Path) -> str:
    return str(path.resolve()).replace("\\", "/")


class AnalyzerLog:
    def __init__(self, path: Path | None = None) -> None:
        self.path = path

    def write(self, message: str) -> None:
        line = f"[{utc_now_iso()}] {message}"
        if self.path:
            try:
                with self.path.open("a", encoding="utf-8") as stream:
                    stream.write(line + "\n")
            except OSError:
                pass
        try:
            print(line)
        except UnicodeEncodeError:
            encoding = sys.stdout.encoding or "utf-8"
            print(line.encode(encoding, errors="replace").decode(encoding, errors="replace"))
        except OSError:
            pass


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Analyze a PerfSentinel Unreal trace capture.")
    parser.add_argument("--trace", required=True, type=Path)
    parser.add_argument("--metadata", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--frame-budget-ms", required=True, type=float)
    parser.add_argument("--hitch-threshold-ms", required=True, type=float)
    parser.add_argument("--fallback-stats", type=Path)
    parser.add_argument("--spikes", type=Path)
    parser.add_argument("--runtime-counters", type=Path)
    parser.add_argument("--network-samples", type=Path)
    parser.add_argument("--telemetry-events", type=Path)
    parser.add_argument("--insights-exe", type=Path)
    parser.add_argument("--native-evidence", type=Path)
    parser.add_argument("--baseline-dir", type=Path)
    parser.add_argument("--baseline-key", help="Baseline filename key. Only an explicit key can stand in for a missing scenario.")
    parser.add_argument("--update-baseline", action="store_true")
    parser.add_argument("--cook-manifest", type=Path, help="Offline current build package inventory")
    parser.add_argument("--baseline-cook-manifest", type=Path, help="Optional matching platform/packaging inventory")
    parser.add_argument("--cache-state", choices=("cold", "warm", "unknown"), help="Declared PSO cache state")
    parser.add_argument("--post-gc-window-seconds", type=float, default=30.0)
    parser.add_argument("--ci", action="store_true")
    parser.add_argument("--max-p99-regression-percent", type=float, default=15.0)
    parser.add_argument("--max-hitches-per-minute", type=float, default=3.0)
    parser.add_argument("--max-memory-growth-mb", type=float, default=200.0)
    parser.add_argument(
        "--trace-time-offset",
        type=float,
        default=0.0,
        help="Seconds added to wall-clock spike offsets to map them into Unreal Insights trace time.",
    )
    args = parser.parse_args()
    if args.baseline_cook_manifest and not args.cook_manifest:
        parser.error("--baseline-cook-manifest requires --cook-manifest")
    if not math.isfinite(args.post_gc_window_seconds) or args.post_gc_window_seconds <= 0:
        parser.error("--post-gc-window-seconds must be positive and finite")
    return args


def load_json_file(path: Path, log: AnalyzerLog) -> dict[str, Any]:
    if not path.exists():
        log.write(f"metadata file missing: {path}")
        return {}
    try:
        value = json.loads(path.read_text(encoding="utf-8-sig"))
        return value if isinstance(value, dict) else {}
    except Exception as exc:
        log.write(f"failed to parse metadata file {path}: {exc}")
        return {}


def percentile(values: list[float], percentile_value: float) -> float:
    if not values:
        return 0.0
    ordered = sorted(values)
    if len(ordered) == 1:
        return ordered[0]
    position = (len(ordered) - 1) * max(0.0, min(100.0, percentile_value)) / 100.0
    lower = int(math.floor(position))
    upper = int(math.ceil(position))
    if lower == upper:
        return ordered[lower]
    weight = position - lower
    return ordered[lower] * (1.0 - weight) + ordered[upper] * weight


def safe_baseline_key(value: str) -> str:
    sanitized = re.sub(r"[^A-Za-z0-9_.-]+", "_", value.strip())
    return sanitized.strip("._") or "default"


def load_ndjson(path: Path | None, log: AnalyzerLog) -> list[dict[str, Any]]:
    if not path:
        return []
    if not path.exists():
        log.write(f"ndjson file missing: {path}")
        return []

    rows: list[dict[str, Any]] = []
    for line_number, line in enumerate(path.read_text(encoding="utf-8-sig").splitlines(), start=1):
        stripped = line.strip()
        if not stripped:
            continue
        try:
            value = json.loads(stripped)
        except Exception as exc:
            log.write(f"skipping invalid ndjson line {path}:{line_number}: {exc}")
            continue
        if isinstance(value, dict):
            rows.append(value)
    return rows


def parse_iso_datetime(value: Any) -> datetime | None:
    text = str(value or "").strip()
    if not text:
        return None
    try:
        return datetime.fromisoformat(text.replace("Z", "+00:00"))
    except ValueError:
        return None


def find_spike_output_dir(report_dir: Path, spike: dict[str, Any]) -> Path:
    frame_number = str(spike.get("frame_number") or "").strip()
    if frame_number:
        matches = sorted((report_dir / "spikes").glob(f"*frame_{frame_number}"))
        if matches:
            return matches[0]
        return report_dir / "spikes" / f"spike_frame_{frame_number}"
    return report_dir / "spikes" / "spike_unknown"


def spike_offset_seconds(spike: dict[str, Any], metadata: dict[str, Any], started_at: datetime | None) -> float | None:
    """Seconds from capture start to this spike, preferring monotonic platform time over wall clock."""
    capture_start = float_or_none(metadata.get("capture_start_platform_seconds"))
    spike_platform = float_or_none(spike.get("platform_seconds"))
    if capture_start is not None and spike_platform is not None:
        return max(0.0, spike_platform - capture_start)

    if started_at is not None:
        spike_at = parse_iso_datetime(spike.get("timestamp"))
        if spike_at is not None:
            return max(0.0, (spike_at - started_at).total_seconds())

    return None


def build_spike_timing_event_commands(
    report_dir: Path,
    metadata: dict[str, Any],
    spikes: list[dict[str, Any]],
    trace_time_offset: float = 0.0,
) -> list[str]:
    started_at = parse_iso_datetime(metadata.get("started_at"))
    if not spikes:
        return []

    commands: list[str] = []
    for index, spike in enumerate(spikes, start=1):
        spike_seconds = spike_offset_seconds(spike, metadata, started_at)
        if spike_seconds is None:
            continue
        spike_seconds = max(0.0, spike_seconds + trace_time_offset)
        frame_ms = float_or_none(spike.get("frame_time_ms")) or 0.0
        pre_seconds = max(0.5, (frame_ms / 1000.0) + 0.25)
        post_seconds = 0.25
        start_seconds = max(0.0, spike_seconds - pre_seconds)
        end_seconds = spike_seconds + post_seconds

        spike_dir = find_spike_output_dir(report_dir, spike)
        spike_dir.mkdir(parents=True, exist_ok=True)
        output_csv = spike_dir / "timing_events.csv"
        commands.append(
            f'TimingInsights.ExportTimingEvents "{ue_cli_path(output_csv)}" '
            '-columns=ThreadId,ThreadName,TimerId,TimerName,StartTime,EndTime,Duration,Depth '
            '-threads="GameThread,RenderThread,RHIThread,*GPU*,ActualRenderingThread" '
            f"-startTime={start_seconds:.6f} -endTime={end_seconds:.6f}"
        )

    return commands


def classify_target(target: str) -> str:
    if target.startswith("WBP_") or target.startswith("UI_") or "Widget" in target:
        return "widget"
    if "_C_UAID_" in target or target.startswith("BP_"):
        return "actor_or_blueprint"
    return "object"


def normalize_target_name(target: str) -> str:
    return target.strip().strip("\"'")


def extract_object_targets(timer_name: str) -> list[str]:
    targets: list[str] = []
    for pattern in OBJECT_TIMER_PATTERNS:
        for match in pattern.finditer(timer_name):
            target = normalize_target_name(match.group("target"))
            if target and target not in targets:
                targets.append(target)
    return targets


def timing_event_duration_ms(row: dict[str, Any]) -> float:
    duration = float_or_none(row.get("Duration"))
    if duration is not None:
        return duration * 1000.0

    start = float_or_none(row.get("StartTime"))
    end = float_or_none(row.get("EndTime"))
    if start is not None and end is not None and end >= start:
        return (end - start) * 1000.0

    return 0.0


def add_target_evidence(target: dict[str, Any], spike: dict[str, Any], timing_csv: Path, row: dict[str, Any], duration_ms: float) -> None:
    target["total_time_ms"] += duration_ms
    target["max_event_time_ms"] = max(target["max_event_time_ms"], duration_ms)
    target["event_count"] += 1

    frame_number = spike.get("frame_number")
    spike_key = str(frame_number or "unknown")
    per_spike = target.setdefault("_per_spike", {})
    spike_entry = per_spike.setdefault(
        spike_key,
        {
            "frame_number": frame_number,
            "timestamp": spike.get("timestamp", ""),
            "frame_time_ms": spike.get("frame_time_ms", 0),
            "timing_events_csv": str(timing_csv),
            "total_time_ms": 0.0,
            "max_event_time_ms": 0.0,
            "event_count": 0,
            "sample_events": [],
        },
    )
    spike_entry["total_time_ms"] += duration_ms
    spike_entry["max_event_time_ms"] = max(spike_entry["max_event_time_ms"], duration_ms)
    spike_entry["event_count"] += 1

    sample_events = spike_entry["sample_events"]
    if len(sample_events) < 8:
        sample_events.append(
            {
                "timer_name": row.get("TimerName") or row.get("Name") or "",
                "thread": row.get("ThreadName") or "",
                "duration_ms": round(duration_ms, 6),
                "start_time": row.get("StartTime", ""),
                "end_time": row.get("EndTime", ""),
                "depth": row.get("Depth", ""),
            }
        )


def build_game_stats(report_dir: Path, metadata: dict[str, Any], spikes: list[dict[str, Any]], log: AnalyzerLog) -> Path:
    targets: dict[str, dict[str, Any]] = {}

    for spike in spikes:
        spike_dir = find_spike_output_dir(report_dir, spike)
        timing_csv = spike_dir / "timing_events.csv"
        if not timing_csv.exists():
            continue

        try:
            with timing_csv.open("r", encoding="utf-8-sig", newline="") as handle:
                reader = csv.DictReader(handle)
                for row in reader:
                    timer_name = str(row.get("TimerName") or row.get("Name") or "").strip()
                    if not timer_name:
                        continue

                    duration_ms = timing_event_duration_ms(row)
                    if duration_ms <= 0.0:
                        continue

                    for target_name in extract_object_targets(timer_name):
                        target = targets.setdefault(
                            target_name,
                            {
                                "target": target_name,
                                "kind": classify_target(target_name),
                                "kind_semantics": "scope-name token heuristic; object type and identity are unverified",
                                "cost_status": "scope_name_hypothesis",
                                "evidence_level": "hypothesis",
                                "attribution": "The timer name contains this token. It does not establish an actor, widget, asset or instance owner.",
                                "total_time_ms": 0.0,
                                "max_event_time_ms": 0.0,
                                "event_count": 0,
                                "spike_count": 0,
                                "suspicion": False,
                                "suspicion_evidence": [],
                                "spikes": [],
                            },
                        )
                        add_target_evidence(target, spike, timing_csv, row, duration_ms)
        except Exception as exc:
            log.write(f"failed to parse spike timing events {timing_csv}: {exc}")

    target_list: list[dict[str, Any]] = []
    for target in targets.values():
        per_spike = target.pop("_per_spike", {})
        spike_entries = list(per_spike.values())
        spike_entries.sort(key=lambda item: (float(item["max_event_time_ms"]), float(item["total_time_ms"])), reverse=True)

        target["spike_count"] = len(spike_entries)
        target["spikes"] = [
            {
                **entry,
                "total_time_ms": round(float(entry["total_time_ms"]), 6),
                "max_event_time_ms": round(float(entry["max_event_time_ms"]), 6),
            }
            for entry in spike_entries
        ]
        target["total_time_ms"] = round(float(target["total_time_ms"]), 6)
        target["max_event_time_ms"] = round(float(target["max_event_time_ms"]), 6)

        suspicion = target["max_event_time_ms"] >= 1.0 or target["total_time_ms"] >= 5.0 or target["spike_count"] >= 3
        target["suspicion"] = suspicion
        if suspicion:
            evidence: list[str] = []
            if target["max_event_time_ms"] >= 1.0:
                evidence.append(f"max_event_time_ms={target['max_event_time_ms']}")
            if target["total_time_ms"] >= 5.0:
                evidence.append(f"total_time_ms={target['total_time_ms']}")
            if target["spike_count"] >= 3:
                evidence.append(f"spike_count={target['spike_count']}")
            target["suspicion_evidence"] = evidence

        target_list.append(target)

    target_list.sort(key=lambda item: (bool(item["suspicion"]), float(item["max_event_time_ms"]), float(item["total_time_ms"])), reverse=True)

    offline_status = "scope_name_hypotheses" if target_list else "no_events_in_window_check_timebase"

    offline_block = {
        "schema_version": 1,
        "generated_at": utc_now_iso(),
        "source": "per_spike_timing_events",
        "status": offline_status,
        "trace": str(metadata.get("trace_file") or ""),
        "scenario": metadata.get("scenario", ""),
        "target_count": len(target_list),
        "timing_semantics": "Inclusive named scope observations in retained spike windows; nested scopes, repeated windows and matching name tokens can overlap. Totals are not owned-object CPU costs.",
        "targets": target_list,
    }

    output_path = report_dir / "GameStats.json"

    # Merge into the C++-written inventory (actors/widgets/runtime_stats) instead of overwriting it.
    merged: dict[str, Any] = {}
    if output_path.exists():
        try:
            existing = json.loads(output_path.read_text(encoding="utf-8-sig"))
            if isinstance(existing, dict):
                merged = existing
        except Exception as exc:
            log.write(f"could not read existing GameStats.json, writing offline-only: {exc}")

    merged["offline_cost"] = offline_block
    merged.setdefault("generated_at", utc_now_iso())
    merged.setdefault("scenario", metadata.get("scenario", ""))
    if "cost_source" not in merged:
        # No C++ inventory present; the offline export is the only cost source in this file.
        merged["cost_source"] = "offline_timing_events" if target_list else "unavailable"

    atomic_write_json(output_path, merged)
    if not target_list:
        log.write(
            "offline per-spike timing export returned no events for any spike window; "
            "runtime stats (cost_source in GameStats.json) are the reliable cost source. "
            "See trace_time_offset if offline per-instance cost is required."
        )
    log.write(f"wrote {output_path}")
    return output_path


def write_export_response_file(
    rsp_path: Path,
    timer_csv: Path,
    threads_csv: Path,
    timers_csv: Path,
    counters_csv: Path,
    spike_timing_event_commands: list[str],
) -> None:
    rsp_path.write_text(
        "\n".join(
            [
                f'TimingInsights.ExportTimerStatistics "{ue_cli_path(timer_csv)}"',
                f'TimingInsights.ExportThreads "{ue_cli_path(threads_csv)}"',
                f'TimingInsights.ExportTimers "{ue_cli_path(timers_csv)}"',
                f'TimingInsights.ExportCounters "{ue_cli_path(counters_csv)}"',
                *spike_timing_event_commands,
                "",
            ]
        ),
        encoding="utf-8",
    )


def ensure_csv_placeholders(timer_csv: Path, threads_csv: Path) -> None:
    if not timer_csv.exists():
        timer_csv.write_text("Name,Count,Incl,I.Min,I.Max,I.Avg,I.Med,Excl,E.Min,E.Max,E.Avg,E.Med\n", encoding="utf-8")
    if not threads_csv.exists():
        threads_csv.write_text("Id,Name,Group\n", encoding="utf-8")


def export_unreal_insights(
    insights_exe: Path | None,
    trace_path: Path,
    metadata: dict[str, Any],
    spikes: list[dict[str, Any]],
    report_dir: Path,
    csv_dir: Path,
    log: AnalyzerLog,
    trace_time_offset: float = 0.0,
) -> tuple[Path, Path, Path]:
    csv_dir.mkdir(parents=True, exist_ok=True)
    insights_log = csv_dir / "UnrealInsightsExport.log"
    rsp_path = csv_dir / "export_commands.rsp"
    timer_csv = csv_dir / "TimerStatistics.csv"
    threads_csv = csv_dir / "Threads.csv"
    timers_csv = csv_dir / "Timers.csv"
    counters_csv = csv_dir / "Counters.csv"

    # Re-analysis reuses the report directory. Remove only files owned by this
    # exporter before launch, so missing/failed Insights cannot reuse old costs.
    # A cleanup error aborts this analysis rather than presenting stale evidence.
    for owned_path in (timer_csv, threads_csv, timers_csv, counters_csv, insights_log, rsp_path):
        owned_path.unlink(missing_ok=True)
    for owned_path in (report_dir / "spikes").glob("*/timing_events.csv"):
        owned_path.unlink(missing_ok=True)

    if not insights_exe:
        insights_log.write_text("UnrealInsights executable was not provided.\n", encoding="utf-8")
        ensure_csv_placeholders(timer_csv, threads_csv)
        log.write("UnrealInsights executable was not provided; trace data export is not_available.")
        return timer_csv, threads_csv, insights_log

    insights_exe = insights_exe.resolve()
    if not insights_exe.exists():
        insights_log.write_text(f"UnrealInsights executable was not found: {insights_exe}\n", encoding="utf-8")
        ensure_csv_placeholders(timer_csv, threads_csv)
        log.write(f"UnrealInsights executable was not found: {insights_exe}")
        return timer_csv, threads_csv, insights_log

    spike_timing_event_commands = build_spike_timing_event_commands(report_dir, metadata, spikes, trace_time_offset)
    write_export_response_file(rsp_path, timer_csv, threads_csv, timers_csv, counters_csv, spike_timing_event_commands)
    cmd = [
        str(insights_exe),
        f"-OpenTraceFile={ue_cli_path(trace_path)}",
        "-NoUI",
        "-AutoQuit",
        f"-ABSLOG={ue_cli_path(insights_log)}",
        "-log",
        f"-ExecOnAnalysisCompleteCmd=@={ue_cli_path(rsp_path)}",
    ]
    log.write("running UnrealInsights export:")
    log.write(" ".join(cmd))

    try:
        completed = subprocess.run(
            cmd,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            stdin=subprocess.DEVNULL,
            timeout=1800,
        )
    except subprocess.TimeoutExpired as exc:
        log.write(f"UnrealInsights export timed out: {exc}")
        with insights_log.open("a", encoding="utf-8") as handle:
            handle.write("\nPerfSentinel wrapper timeout.\n")
        ensure_csv_placeholders(timer_csv, threads_csv)
        return timer_csv, threads_csv, insights_log
    except Exception as exc:
        log.write(f"UnrealInsights export failed to launch: {exc}")
        with insights_log.open("a", encoding="utf-8") as handle:
            handle.write(f"\nPerfSentinel wrapper launch failure: {exc}\n")
        ensure_csv_placeholders(timer_csv, threads_csv)
        return timer_csv, threads_csv, insights_log
    finally:
        try:
            rsp_path.unlink(missing_ok=True)
        except OSError as exc:
            log.write(f"could not remove temporary UnrealInsights response file {rsp_path}: {exc}")

    log.write(f"UnrealInsights exit code: {completed.returncode}")
    if completed.stdout:
        log.write("UnrealInsights stdout:")
        log.write(completed.stdout.rstrip())
    if completed.stderr:
        log.write("UnrealInsights stderr:")
        log.write(completed.stderr.rstrip())

    if not insights_log.exists():
        insights_log.write_text(
            "UnrealInsights did not create an ABSLOG file. See the Unreal editor log for captured analyzer output.\n",
            encoding="utf-8",
        )

    ensure_csv_placeholders(timer_csv, threads_csv)
    return timer_csv, threads_csv, insights_log


def float_or_none(value: Any) -> float | None:
    if value is None:
        return None
    text = str(value).strip()
    if not text or text == "-":
        return None
    try:
        value = float(text.replace(",", ""))
        return value if math.isfinite(value) else None
    except ValueError:
        return None


def int_or_zero(value: Any) -> int:
    numeric = float_or_none(value)
    return int(numeric) if numeric is not None else 0


def metric(row: dict[str, Any], specs: list[tuple[str, float]]) -> float | None:
    for column_name, multiplier in specs:
        if column_name in row:
            value = float_or_none(row.get(column_name))
            if value is not None:
                return value * multiplier
    return None


def format_measurement(value: Any, digits: int = 3) -> str:
    observed = float_or_none(value)
    return f"{observed:.{digits}f}" if observed is not None else "unavailable"


def parse_timer_statistics(path: Path, log: AnalyzerLog) -> list[dict[str, Any]]:
    if not path.exists():
        log.write(f"TimerStatistics.csv missing: {path}")
        return []

    timers: list[dict[str, Any]] = []
    try:
        with path.open("r", encoding="utf-8-sig", newline="") as handle:
            reader = csv.DictReader(handle)
            for row in reader:
                name = (row.get("Name") or "").strip()
                if not name:
                    continue
                timers.append(
                    {
                        "name": name,
                        "count": int(float_or_none(row.get("Count"))) if float_or_none(row.get("Count")) is not None else None,
                        "total_time_ms": metric(row, [("Incl", 1000.0), ("TotalMs", 1.0), ("TotalTime", 1.0), ("Total", 1.0)]),
                        "min_time_ms": metric(row, [("I.Min", 1000.0), ("MinMs", 1.0), ("MinTime", 1.0), ("Min", 1.0)]),
                        "max_time_ms": metric(row, [("I.Max", 1000.0), ("MaxMs", 1.0), ("MaxTime", 1.0), ("Max", 1.0)]),
                        "avg_time_ms": metric(row, [("I.Avg", 1000.0), ("AvgMs", 1.0), ("AvgTime", 1.0), ("Avg", 1.0)]),
                        "exclusive_total_time_ms": metric(row, [("Excl", 1000.0), ("ExclusiveTotalMs", 1.0), ("ExclusiveTotal", 1.0)]),
                    }
                )
    except Exception as exc:
        log.write(f"failed to parse TimerStatistics.csv: {exc}")
        return []

    timers.sort(key=lambda item: (item["max_time_ms"] if item["max_time_ms"] is not None else -1, item["total_time_ms"] if item["total_time_ms"] is not None else -1), reverse=True)
    log.write(f"parsed {len(timers)} timer statistic row(s)")
    return timers


def timers_from_native(native: dict[str, Any]) -> list[dict[str, Any]]:
    """Timer rows in the TimerStatistics.csv shape, from the native windowed totals, for the Top Timers table and rules."""
    rows = []
    for row in native.get("timing_scope_totals", []) or []:
        if not isinstance(row, dict) or row.get("kind") != "cpu":
            continue
        rows.append({"name": row.get("timer"), "count": int_or_zero(row.get("instance_count")), "total_time_ms": float_or_none(row.get("inclusive_ms")),
                     "min_time_ms": None, "max_time_ms": float_or_none(row.get("max_inclusive_ms")), "avg_time_ms": float_or_none(row.get("mean_inclusive_ms")),
                     "exclusive_total_time_ms": float_or_none(row.get("exclusive_ms")), "source": "native_windowed_totals"})
    rows.sort(key=lambda item: (item["max_time_ms"] or -1.0, item["total_time_ms"] or -1.0), reverse=True)
    return rows


def parse_threads(path: Path, log: AnalyzerLog) -> list[dict[str, Any]]:
    if not path.exists():
        log.write(f"Threads.csv missing: {path}")
        return []

    threads: list[dict[str, Any]] = []
    try:
        with path.open("r", encoding="utf-8-sig", newline="") as handle:
            reader = csv.DictReader(handle)
            for row in reader:
                thread_id = (row.get("Id") or "").strip()
                name = (row.get("Name") or "").strip()
                group = (row.get("Group") or "").strip()
                if thread_id or name or group:
                    threads.append({"id": thread_id, "name": name, "group": group})
    except Exception as exc:
        log.write(f"failed to parse Threads.csv: {exc}")
        return []

    log.write(f"parsed {len(threads)} thread row(s)")
    return threads


def get_number(row: dict[str, Any], *keys: str) -> float | None:
    for key in keys:
        if key in row:
            value = float_or_none(row.get(key))
            if value is not None:
                return value
    return None


def normalize_perf_rows(rows: list[dict[str, Any]]) -> list[dict[str, Any]]:
    normalized: list[dict[str, Any]] = []
    for row in rows:
        normalized_row = dict(row)
        aliases = {
            "frame_time_ms": ("frame_time_ms", "frame_ms", "FrameTimeMs"),
            "game_thread_ms": ("game_thread_ms", "game_thread_time_ms", "GameThreadMs"),
            "render_thread_ms": ("render_thread_ms", "render_thread_time_ms", "RenderThreadMs"),
            "rhi_thread_ms": ("rhi_thread_ms", "rhi_thread_time_ms", "RHIThreadMs"),
            "gpu_ms": ("gpu_ms", "gpu_time_ms", "GpuMs"),
        }
        for canonical, possible_keys in aliases.items():
            value = get_number(row, *possible_keys)
            if value is not None:
                normalized_row[canonical] = value
        normalized.append(normalized_row)
    return normalized


def screenshot_list(spikes: list[dict[str, Any]]) -> list[str]:
    screenshots: list[str] = []
    for row in spikes:
        screenshot = str(row.get("screenshot") or row.get("screenshot_path") or "").strip()
        if screenshot and screenshot not in screenshots:
            screenshots.append(screenshot)
    return screenshots


def normalize_process_cpu_units(counters: list[dict[str, Any]]) -> int:
    """Repair paired counters from older captures in memory, before indexing or reporting."""
    repaired = 0
    for row in counters:
        total = float_or_none(row.get("process_cpu_percent"))
        single = float_or_none(row.get("process_cpu_one_core_percent"))
        # Old monitors swapped FCPUTime members. Confirm the ratio is a logical core count,
        # even when both values are under 100. Never guess from a single missing sample.
        if total is None or single is None or not 0 < single < total:
            continue
        ratio = total / single
        if math.isfinite(ratio) and round(ratio) > 1 and math.isclose(ratio, round(ratio), rel_tol=1e-5):
            row["process_cpu_percent"], row["process_cpu_one_core_percent"] = single, total
            repaired += 1
    return repaired


def numeric_series(counters: list[dict[str, Any]], key: str) -> list[tuple[float, float]]:
    points: list[tuple[float, float]] = []
    for row in counters:
        timestamp = float_or_none(row.get("platform_seconds"))
        value = float_or_none(row.get(key))
        if timestamp is not None and value is not None:
            points.append((timestamp, value))
    points.sort(key=lambda item: item[0])
    return points


def linear_slope(points: list[tuple[float, float]]) -> float:
    """Least-squares slope (value per second). 0 when undefined."""
    n = len(points)
    if n < 2:
        return 0.0
    t0 = points[0][0]
    xs = [p[0] - t0 for p in points]
    ys = [p[1] for p in points]
    mean_x = sum(xs) / n
    mean_y = sum(ys) / n
    denom = sum((x - mean_x) ** 2 for x in xs)
    if denom <= 0.0:
        return 0.0
    num = sum((xs[i] - mean_x) * (ys[i] - mean_y) for i in range(n))
    return num / denom


def series_stats(points: list[tuple[float, float]]) -> dict[str, Any] | None:
    if not points:
        return None
    values = [p[1] for p in points]
    duration = max(1e-6, points[-1][0] - points[0][0])
    return {
        "start": values[0],
        "end": values[-1],
        "min": min(values),
        "max": max(values),
        "delta": values[-1] - values[0],
        "slope_per_second": linear_slope(points),
        "samples": len(points),
        "duration_seconds": round(duration, 3),
    }


def class_breakdown_delta(counters: list[dict[str, Any]], field: str, top: int = 15) -> list[dict[str, Any]]:
    # Each row lists only the largest classes. Falling off the list is not a measured zero.
    snapshots = [row for row in counters if row.get("has_class_breakdown") is True or isinstance(row.get(field), list)]
    if len(snapshots) < 2:
        return []
    observed = []
    for row in snapshots:
        counts = {}
        for entry in row.get(field) or []:
            if not isinstance(entry, dict):
                continue
            name = str(entry.get("class") or "").strip()
            count = float_or_none(entry.get("count"))
            if name and count is not None and count >= 0 and count.is_integer():
                counts[name] = int(count)
        observed.append(counts)
    common = set(observed[0]).intersection(*observed[1:])
    deltas = [{"class": name, "start": observed[0][name], "end": observed[-1][name],
               "delta": observed[-1][name] - observed[0][name]} for name in common]
    return sorted(deltas, key=lambda item: (-item["delta"], item["class"]))[:top]


def summarize_counters(counters: list[dict[str, Any]]) -> dict[str, Any]:
    if not counters:
        return {}

    summary: dict[str, Any] = {"sample_count": len(counters)}
    for key in ("actor_count", "component_count", "uobject_count", "memory_used_physical_bytes"):
        stats = series_stats(numeric_series(counters, key))
        if stats is not None:
            summary[key] = stats

    gc_points = numeric_series(counters, "gc_count")
    if gc_points:
        summary["gc_count_total"] = int(gc_points[-1][1])

    actor_growth = class_breakdown_delta(counters, "actor_classes")
    if actor_growth:
        summary["actor_class_growth"] = actor_growth
    object_growth = class_breakdown_delta(counters, "uobject_classes")
    if object_growth:
        summary["uobject_class_growth"] = object_growth
    return summary


def generate_counter_findings(builder: "FindingBuilder", counters: list[dict[str, Any]]) -> None:
    if not counters:
        return

    rows = [row for row in counters if float_or_none(row.get("platform_seconds")) is not None]
    rows.sort(key=lambda row: float_or_none(row.get("platform_seconds")) or 0.0)
    if len(rows) < 2:
        return

    mb = 1024.0 * 1024.0

    # --- Memory growth / leak heuristic ---
    mem_points = numeric_series(rows, "memory_used_physical_bytes")
    mem_stats = series_stats(mem_points)
    if mem_stats is not None and mem_stats["start"] > 0:
        growth_mb = mem_stats["delta"] / mb
        growth_pct = mem_stats["delta"] / mem_stats["start"]
        not_reclaimed = mem_stats["end"] >= mem_stats["max"] * 0.95
        gc_total = int(numeric_series(rows, "gc_count")[-1][1]) if numeric_series(rows, "gc_count") else 0
        if growth_mb > 100.0 and growth_pct > 0.15 and not_reclaimed:
            severity = "error" if growth_mb > 500.0 else "warning"
            builder.add(
                severity=severity,
                category="memory_leak_suspected",
                title="Physical memory grew; retained memory needs confirmation",
                evidence=[
                    f"Used physical memory rose {growth_mb:.0f} MB ({growth_pct * 100:.0f}%) over {mem_stats['duration_seconds']:.0f}s.",
                    f"Growth rate ~{mem_stats['slope_per_second'] / mb:.2f} MB/s; ended at {mem_stats['end'] / mb:.0f} MB (peak {mem_stats['max'] / mb:.0f} MB).",
                    f"{gc_total} garbage collection(s) occurred during capture but memory did not return to baseline.",
                ],
                suggested_next_step="Capture with the 'memory' insights channel or use 'obj list'/'memreport -full' around the growth window to identify the retaining class.",
            )

    # --- UObject count growth ---
    obj_points = numeric_series(rows, "uobject_count")
    obj_stats = series_stats(obj_points)
    if obj_stats is not None and obj_stats["start"] > 0:
        obj_delta = obj_stats["delta"]
        if obj_delta > 2000 and (obj_delta / obj_stats["start"]) > 0.05:
            growth = class_breakdown_delta(rows, "uobject_classes", top=8)
            top_text = "; ".join(f"{g['class']} +{g['delta']}" for g in growth if g["delta"] > 0) or "per-class breakdown unavailable"
            builder.add(
                severity="warning",
                category="object_growth",
                title="UObject count grew significantly during capture",
                evidence=[
                    f"UObject count rose by {int(obj_delta)} ({obj_delta / obj_stats['start'] * 100:.0f}%), from {int(obj_stats['start'])} to {int(obj_stats['end'])}.",
                    f"Top growing classes: {top_text}.",
                ],
                suggested_next_step="Check whether the top growing classes are expected to persist; if not, they may be leaking or not being garbage collected.",
            )

    # --- Actor churn / streaming unload not reclaimed ---
    actor_points = numeric_series(rows, "actor_count")
    if len(actor_points) >= 2:
        peak_value = max(p[1] for p in actor_points)
        peak_index = next(i for i, p in enumerate(actor_points) if p[1] == peak_value)
        final_value = actor_points[-1][1]
        drop = peak_value - final_value
        if drop >= max(20.0, 0.3 * peak_value) and peak_index < len(actor_points) - 1:
            # A meaningful actor unload happened after the peak. Was memory reclaimed?
            mem_at_peak = None
            mem_at_end = None
            if mem_points:
                peak_time = actor_points[peak_index][0]
                mem_at_peak = min(mem_points, key=lambda p: abs(p[0] - peak_time))[1]
                mem_at_end = mem_points[-1][1]

            if mem_at_peak is not None and mem_at_end is not None and mem_at_peak > 0 and mem_at_end >= mem_at_peak * 0.95:
                builder.add(
                    severity="warning",
                    category="streaming_unload_not_reclaimed",
                    title="Actors were unloaded but memory was not reclaimed",
                    evidence=[
                        f"Actor count dropped {int(drop)} (from peak {int(peak_value)} to {int(final_value)}).",
                        f"Used physical memory stayed at {mem_at_end / mb:.0f} MB (was {mem_at_peak / mb:.0f} MB at the actor peak).",
                    ],
                    suggested_next_step="Inspect references kept alive after the unload (delegates, timers, soft refs, editor-only references) preventing GC of the unloaded actors.",
                )
            else:
                builder.add(
                    severity="info",
                    category="actor_churn",
                    title="Significant actor load/unload churn observed",
                    evidence=[
                        f"Actor count dropped {int(drop)} from a peak of {int(peak_value)} to {int(final_value)} during capture.",
                    ],
                    suggested_next_step="Confirm the churn aligns with an intended level streaming or spawn/despawn event.",
                )


def compute_event_self_times(native: dict[str, Any]) -> list[dict[str, Any]]:
    """Compute best-effort self time from nested events in each frame/thread hierarchy."""
    frames = {int_or_zero(row.get("index")): row for row in native.get("game_frames", []) if isinstance(row, dict)}
    events: list[dict[str, Any]] = []
    for row in native.get("timing_events", []):
        if not isinstance(row, dict):
            continue
        frame = frames.get(int_or_zero(row.get("frame_index")))
        if frame:
            frame_start = float_or_none(frame.get("start_seconds")) or 0.0
            frame_end = float_or_none(frame.get("end_seconds")) or frame_start
            # The native extractor clips scopes to the frame and keeps where they really opened.
            event_start = float_or_none(row.get("original_scope_start_seconds"))
            if event_start is None:
                event_start = float_or_none(row.get("start_seconds"))
            # A scope opened well before this frame (a scheduler loop or a long wait on its own thread)
            # overlaps every frame it spans; clamped to the frame it would be credited with all of it.
            if event_start is not None and event_start < frame_start - max(frame_end - frame_start, 0.0):
                continue
        events.append(dict(row))
    groups: dict[tuple[int, str], list[dict[str, Any]]] = {}
    for event in events:
        frame = frames.get(int_or_zero(event.get("frame_index")))
        if frame:
            start = max(float_or_none(event.get("start_seconds")) or 0.0, float_or_none(frame.get("start_seconds")) or 0.0)
            end = min(float_or_none(event.get("end_seconds")) or start, float_or_none(frame.get("end_seconds")) or start)
            event.update({"start_seconds": start, "end_seconds": max(start, end), "duration_ms": max(0.0, end - start) * 1000.0})
        # Thread ids, not names: several threads share a name (six "TBB" threads), and GPU queues have no id.
        thread_id = event.get("thread_id")
        thread_key = f"id:{int(thread_id)}" if isinstance(thread_id, (int, float)) and thread_id >= 0 else f"{event.get('thread') or ''}#{event.get('timeline_index', '')}"
        key = (int_or_zero(event.get("frame_index")), thread_key)
        groups.setdefault(key, []).append(event)

    for group in groups.values():
        group.sort(key=lambda row: (float_or_none(row.get("start_seconds")) or 0.0, int_or_zero(row.get("depth"))))
        for index, event in enumerate(group):
            start = float_or_none(event.get("start_seconds")) or 0.0
            end = float_or_none(event.get("end_seconds")) or start
            depth = int_or_zero(event.get("depth"))
            child_intervals: list[tuple[float, float]] = []
            # Index walk: no copy of the rest of the group per event, and the break below stops at the first later sibling.
            for child_index in range(index + 1, len(group)):
                child = group[child_index]
                child_start = float_or_none(child.get("start_seconds")) or 0.0
                if child_start >= end:
                    break
                child_depth = int_or_zero(child.get("depth"))
                if child_depth == depth + 1:
                    child_end = min(end, float_or_none(child.get("end_seconds")) or child_start)
                    if child_end > child_start:
                        child_intervals.append((max(start, child_start), child_end))
            merged = 0.0
            cursor_start: float | None = None
            cursor_end = 0.0
            for child_start, child_end in sorted(child_intervals):
                if cursor_start is None:
                    cursor_start, cursor_end = child_start, child_end
                elif child_start <= cursor_end:
                    cursor_end = max(cursor_end, child_end)
                else:
                    merged += cursor_end - cursor_start
                    cursor_start, cursor_end = child_start, child_end
            if cursor_start is not None:
                merged += cursor_end - cursor_start
            duration_ms = max(0.0, (end - start) * 1000.0)
            event["self_time_ms"] = round(max(0.0, duration_ms - merged * 1000.0), 6)
    return events


CAPTURE_START_BOOKMARK = "PerfSentinel.CaptureStart"
CAPTURE_STOP_BOOKMARK = "PerfSentinel.CaptureStop"
UNFOCUSED_BEGIN_BOOKMARK = "PerfSentinel.Unfocused.Begin"
UNFOCUSED_END_BOOKMARK = "PerfSentinel.Unfocused.End"


def apply_capture_window(native: dict[str, Any]) -> dict[str, Any]:
    """Limit native frames to the capture itself and to time the process had focus.

    A trace file opens with the trace system's buffered tail from before StartCapture, and frames recorded
    while another application had focus measure OS scheduling and background throttling, not the game.
    Both are counted and reported, then left out of the frame population every metric, rule and attribution reads.
    Captures without PerfSentinel bookmarks keep the whole trace.
    """
    frames = [row for row in native.get("game_frames", []) if isinstance(row, dict)]
    bookmarks = sorted(
        (time, str(row.get("text") or ""))
        for row in native.get("bookmarks", [])
        if isinstance(row, dict) and (time := float_or_none(row.get("time_seconds"))) is not None
    )
    starts = [time for time, text in bookmarks if text == CAPTURE_START_BOOKMARK]
    # The buffered history at the head of a trace can hold an earlier capture's markers: this capture is the last start.
    capture_start = starts[-1] if starts else None
    stops = [time for time, text in bookmarks if text == CAPTURE_STOP_BOOKMARK and (capture_start is None or time >= capture_start)]
    capture_stop = stops[0] if stops else None
    trace_end = max((float_or_none(row.get("end_seconds")) or 0.0 for row in frames), default=None)

    unfocused: list[tuple[float, float]] = []
    open_since: float | None = None
    for time, text in bookmarks:
        if capture_start is not None and time < capture_start:
            continue
        if capture_stop is not None and time > capture_stop:
            break
        if text == UNFOCUSED_BEGIN_BOOKMARK and open_since is None:
            open_since = time
        elif text == UNFOCUSED_END_BOOKMARK and open_since is not None:
            unfocused.append((open_since, time))
            open_since = None
    if open_since is not None:
        # The trace stops before the monitor can write the closing bookmark.
        end = capture_stop if capture_stop is not None else trace_end
        if end is not None and end > open_since:
            unfocused.append((open_since, end))

    kept: list[dict[str, Any]] = []
    before = after = unfocused_frames = 0
    for frame in frames:
        start = float_or_none(frame.get("start_seconds"))
        end = float_or_none(frame.get("end_seconds"))
        if start is None or end is None:
            kept.append(frame)
        elif capture_start is not None and start < capture_start:
            before += 1
        elif capture_stop is not None and start >= capture_stop:
            after += 1
        elif any(start < span_end and end > span_start for span_start, span_end in unfocused):
            unfocused_frames += 1
        else:
            kept.append(frame)

    def analysed(start: float | None, end: float | None) -> bool:
        if start is None or end is None:
            return True
        if (capture_start is not None and start < capture_start) or (capture_stop is not None and start >= capture_stop):
            return False
        return not any(start < span_end and end > span_start for span_start, span_end in unfocused)

    native["game_frames"] = kept
    native["render_frames"] = [row for row in native.get("render_frames", []) if isinstance(row, dict)
                               and analysed(float_or_none(row.get("start_seconds")), float_or_none(row.get("end_seconds")))]
    # Rates (hitches per minute) divide by analysed frame time. duration_seconds is process uptime at the end
    # of the trace (trace time counts from process start), never a capture length, so it is not a fallback.
    if kept:
        native["analyzed_duration_seconds"] = sum(float_or_none(row.get("duration_ms")) or 0.0 for row in kept) / 1000.0
    return {
        "source": "perfsentinel_bookmarks" if (starts or stops or unfocused) else "whole_trace",
        "capture_start_seconds": capture_start,
        "capture_stop_seconds": capture_stop,
        "timebase": "trace_seconds",
        "frames_total": len(frames),
        "frames_analyzed": len(kept),
        "frames_before_capture": before,
        "frames_after_capture": after,
        "frames_unfocused": unfocused_frames,
        "analyzed_seconds": round(sum(float_or_none(row.get("duration_ms")) or 0.0 for row in kept) / 1000.0, 3),
        "unfocused_seconds": round(sum(span_end - span_start for span_start, span_end in unfocused), 3),
        "unfocused_intervals": [{"start_seconds": round(span_start, 6), "end_seconds": round(span_end, 6)} for span_start, span_end in unfocused],
        "scope_totals_note": "Whole-session scope totals come from the full trace, including time left out here.",
    }


def drop_unfocused_samples(rows: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """Runtime frame samples carry app_foreground; older captures without it keep every row."""
    return [row for row in rows if row.get("app_foreground") is not False]


def build_frame_attribution(native: dict[str, Any], hitch_threshold_ms: float,
                            events: list[dict[str, Any]] | None = None) -> list[dict[str, Any]]:
    if events is None:
        events = compute_event_self_times(native)
    by_frame: dict[int, list[dict[str, Any]]] = {}
    for event in events:
        by_frame.setdefault(int_or_zero(event.get("frame_index")), []).append(event)

    frames = [row for row in native.get("game_frames", []) if isinstance(row, dict)]
    results: list[dict[str, Any]] = []
    for frame in frames:
        duration_ms = float_or_none(frame.get("duration_ms")) or 0.0
        if duration_ms < hitch_threshold_ms:
            continue
        frame_index = int_or_zero(frame.get("index"))
        frame_events = by_frame.get(frame_index, [])
        contributors = sorted(
            frame_events,
            key=lambda row: (float_or_none(row.get("self_time_ms")) or 0.0, float_or_none(row.get("duration_ms")) or 0.0),
            reverse=True,
        )[:20]
        thread_root: dict[str, float] = {}
        for event in frame_events:
            if int_or_zero(event.get("depth")) == 0:
                thread = str(event.get("thread") or "Unknown")
                thread_root[thread] = thread_root.get(thread, 0.0) + (float_or_none(event.get("duration_ms")) or 0.0)
        dominant_thread = max(thread_root, key=thread_root.get) if thread_root else "unknown"
        results.append(
            {
                "frame_index": frame_index,
                "start_seconds": float_or_none(frame.get("start_seconds")) or 0.0,
                "end_seconds": float_or_none(frame.get("end_seconds")) or 0.0,
                "duration_ms": duration_ms,
                "dominant_thread": dominant_thread,
                "attribution_limit": "Longest traced root scope overlap; this does not prove a CPU/GPU dependency critical path.",
                "thread_root_ms": dict(sorted(thread_root.items(), key=lambda item: item[1], reverse=True)),
                "top_contributors": [
                    {
                        "timer": row.get("timer") or "<unnamed>",
                        "thread": row.get("thread") or "",
                        "kind": "gpu" if row.get("timeline_index") is not None or row.get("kind") == "gpu" else "cpu",
                        "thread_id": row.get("thread_id"), "timeline_index": row.get("timeline_index"),
                        "inclusive_ms": round(float_or_none(row.get("duration_ms")) or 0.0, 4),
                        "self_ms": round(float_or_none(row.get("self_time_ms")) or 0.0, 4),
                        "depth": int_or_zero(row.get("depth")),
                    }
                    for row in contributors
                ],
            }
        )
    results.sort(key=lambda row: row["duration_ms"], reverse=True)
    return results


def build_coverage_manifest(metadata: dict[str, Any], native: dict[str, Any]) -> dict[str, Any]:
    requested = {str(value).lower() for value in metadata.get("channels", [])}
    provider_map = {
        "frames": {"frame"},
        "timing": {"cpu", "gpu", "slate", "animation"},
        "counters": {"counters", "stats"},
        "bookmarks": {"bookmark", "region"},
        "tasks": {"task"},
        "file_activity": {"file"},
        "load_time": {"loadtime"},
        "logs": {"log"},
        "context_switches": {"contextswitch"},
        "stack_samples": {"stacksampling"},
        "memory_tags": {"memory", "memtag"},
        "allocations": {"memory", "memalloc"},
        "objects": {"metadata", "assetmetadata"},
        "network": {"net"},
        "screenshots": {"screenshot"},
    }
    native_coverage = native.get("coverage") if isinstance(native.get("coverage"), dict) else {}
    # The capture names requested channels it knew could not record (context switches and stack sampling without an
    # elevated process). Those are known gaps with a reason, not providers that went missing unexpectedly.
    raw_reasons = metadata.get("unavailable_channel_reasons")
    channel_reasons = {str(key).lower(): str(value) for key, value in raw_reasons.items()} if isinstance(raw_reasons, dict) else {}
    providers: dict[str, Any] = {}
    missing_requested: list[str] = []
    unavailable_requested: list[dict[str, Any]] = []
    for provider, channels in provider_map.items():
        requested_here = bool(requested & channels)
        raw = native_coverage.get(provider) if isinstance(native_coverage.get(provider), dict) else {}
        available = bool(raw.get("available"))
        # TraceServices registers providers even when their channels emitted no events.
        # A present but empty provider is a coverage gap, not a zero-cost measurement.
        # Some counts are only the exported subset (timing: scopes in slow frames; logs before this extractor
        # version: warnings; load_time: packages), so zero there means a clean capture, not a missing provider.
        exported_subset = bool(raw.get("count_is_exported_subset")) or provider in ("timing", "logs", "load_time")
        empty = available and raw.get("count") == 0 and not exported_subset
        status = "empty" if empty else ("available" if available else ("missing" if requested_here else "not_requested"))
        # Older TraceServices versions explicitly mark providers they cannot expose.
        if raw.get("status") == "not_applicable":
            status = "not_applicable"
        reasons = sorted({channel_reasons[channel] for channel in requested & channels if channel in channel_reasons})
        if requested_here and status in ("missing", "empty") and reasons and all(channel in channel_reasons for channel in requested & channels):
            status = "unavailable_not_elevated" if reasons == ["process_not_elevated"] else "unavailable"
        providers[provider] = {"status": status, "requested_channels": sorted(requested & channels), "count": raw.get("count")}
        if reasons and status.startswith("unavailable"):
            providers[provider]["unavailable_reasons"] = reasons
            unavailable_requested.append({"provider": provider, "reasons": reasons})
        if requested_here and status in ("missing", "empty"):
            missing_requested.append(provider)
    launch_requirements_satisfied = bool(metadata.get("launch_requirements_satisfied", True))
    return {
        "native_extractor_available": bool(native),
        "requested_channels": sorted(requested),
        "required_launch_arguments": metadata.get("required_launch_arguments", []),
        "enabled_channels": metadata.get("enabled_channels", []),
        "active_channels": metadata.get("active_channels", []),
        "unavailable_channels": metadata.get("unavailable_channels", []),
        "network_trace_compiled": metadata.get("network_trace_compiled"),
        "network_trace_verbosity": metadata.get("network_trace_verbosity"),
        "launch_requirements_satisfied": launch_requirements_satisfied,
        "providers": providers,
        "missing_requested_providers": missing_requested,
        "unavailable_requested_providers": unavailable_requested,
        "process_elevated": metadata.get("process_elevated"),
        "complete_for_requested_profile": bool(native) and not missing_requested and not unavailable_requested and launch_requirements_satisfied,
    }


def build_performance_metrics(native: dict[str, Any], fallback_rows: list[dict[str, Any]], hitch_threshold_ms: float,
                              runtime_counters: list[dict[str, Any]] | None = None) -> dict[str, Any]:
    native_values = [float_or_none(row.get("duration_ms")) for row in native.get("game_frames", []) if isinstance(row, dict)]
    frame_values = [value for value in native_values if value is not None]
    if not frame_values:
        frame_values = [
            float(row["frame_time_ms"])
            for row in normalize_perf_rows(fallback_rows)
            if get_number(row, "frame_time_ms") is not None
        ]
    # Never native duration_seconds: trace time counts from process start, so it is uptime, not capture length.
    duration_seconds = float_or_none(native.get("analyzed_duration_seconds")) or 0.0
    if duration_seconds <= 0.0 and frame_values:
        duration_seconds = sum(frame_values) / 1000.0
    hitch_count = sum(1 for value in frame_values if value >= hitch_threshold_ms)
    allocation = native.get("allocation_summary") if isinstance(native.get("allocation_summary"), dict) else {}
    memory_growth = float_or_none(allocation.get("growth_bytes"))
    memory_source = "allocation_trace" if memory_growth is not None else "unavailable"
    if memory_growth is None:
        physical_memory = [value for row in runtime_counters or [] if (value := float_or_none(row.get("memory_used_physical_bytes"))) is not None]
        if len(physical_memory) >= 2:
            memory_growth = physical_memory[-1] - physical_memory[0]
            memory_source = "runtime_process_physical_memory"
    memory_growth_mb = memory_growth / (1024.0 * 1024.0) if memory_growth is not None else None
    return {
        "sample_count": len(frame_values),
        "frame_metrics_available": bool(frame_values),
        "frame_source": "native_frames" if any(value is not None for value in native_values) else ("runtime_frame_samples" if frame_values else "unavailable"),
        "duration_seconds": round(duration_seconds, 3) if duration_seconds > 0 else None,
        "frame_ms": {
            "mean": round(statistics.fmean(frame_values), 4) if frame_values else None,
            "median": round(statistics.median(frame_values), 4) if frame_values else None,
            "p90": round(percentile(frame_values, 90), 4) if frame_values else None,
            "p95": round(percentile(frame_values, 95), 4) if frame_values else None,
            "p99": round(percentile(frame_values, 99), 4) if frame_values else None,
            "p99_9": round(percentile(frame_values, 99.9), 4) if frame_values else None,
            "max": round(max(frame_values), 4) if frame_values else None,
        },
        "hitch_count": hitch_count if frame_values else None,
        "hitches_per_minute": round(hitch_count / max(duration_seconds / 60.0, 1e-9), 4) if duration_seconds and frame_values else None,
        "memory_growth_mb": round(memory_growth_mb, 4) if memory_growth_mb is not None else None,
        "memory_source": memory_source,
    }


def number_distribution(values: list[float]) -> dict[str, Any]:
    values = [value for value in values if math.isfinite(value) and value >= 0]
    if not values:
        return {"available": False, "sample_count": 0, "mean": None, "p95": None, "max": None}
    return {"available": True, "sample_count": len(values), "mean": round(statistics.fmean(values), 4),
            "p95": round(percentile(values, 95), 4), "max": round(max(values), 4)}


def flatten_runtime_network(samples: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """Retain world/driver/connection identity; never combine client and server observations."""
    rows: list[dict[str, Any]] = []
    for sample in samples:
        for world in sample.get("worlds", []):
            if not isinstance(world, dict):
                continue
            for driver in world.get("drivers", []):
                if not isinstance(driver, dict):
                    continue
                for connection in driver.get("connections", []):
                    if not isinstance(connection, dict):
                        continue
                    row = dict(connection)
                    interval = float_or_none(row.get("sample_interval_seconds"))
                    row["interval_measurement_valid"] = row.get("counter_status") == "valid" and interval is not None and interval > 0
                    # Preserve reported values in the evidence rows, but only valid
                    # counter intervals can contribute rates or loss to summaries.
                    for field in ("in_bytes_per_second", "out_bytes_per_second", "in_packets_per_second", "out_packets_per_second",
                                  "in_loss_percent", "out_loss_percent"):
                        row[f"reported_{field}"] = row.get(field)
                        if not row["interval_measurement_valid"]:
                            row[field] = None
                    notified = float_or_none(row.get("out_packets_notified_delta"))
                    outgoing_lost = float_or_none(row.get("out_packets_lost_delta"))
                    # NAKs refer to previously sent packets, which can still be in
                    # flight for several sampling intervals. Sent delta is never
                    # a valid denominator for ACK/NAK notification-based loss.
                    row["out_loss_percent"] = None
                    if not row["interval_measurement_valid"]:
                        row["out_loss_status"] = "invalid_or_unverified_interval"
                    elif notified is None:
                        row["out_loss_status"] = "legacy_sidecar_missing_ack_nak_denominator"
                    elif notified <= 0:
                        row["out_loss_status"] = "no_ack_nak_notifications"
                    elif outgoing_lost is None or outgoing_lost < 0 or outgoing_lost > notified:
                        row["out_loss_status"] = "invalid_notification_counters"
                    else:
                        row["out_loss_percent"] = 100.0 * outgoing_lost / notified
                        row["out_loss_status"] = "measured_ack_nak_notifications"
                    for key in ("timestamp", "capture_elapsed_seconds", "frame_number"):
                        row[key] = sample.get(key)
                    row.update({key: world.get(key) for key in ("world_id", "map_name", "world_type", "net_mode")})
                    row.update({key: driver.get(key) for key in ("driver_id", "driver_name", "driver_class", "native_game_instance_id")})
                    row["process_id"] = sample.get("process_id")
                    row["identity"] = f"world:{row.get('world_id')}/driver:{row.get('driver_id')}/connection:{row.get('connection_id')}"
                    rows.append(row)
    return rows


def flatten_runtime_drivers(samples: list[dict[str, Any]]) -> list[dict[str, Any]]:
    rows: list[dict[str, Any]] = []
    for sample in samples:
        for world in sample.get("worlds", []):
            if not isinstance(world, dict):
                continue
            for driver in world.get("drivers", []):
                if not isinstance(driver, dict):
                    continue
                row = {key: value for key, value in driver.items() if key != "connections"}
                row.update({key: world.get(key) for key in ("world_id", "map_name", "world_type", "net_mode")})
                row.update({key: sample.get(key) for key in ("timestamp", "capture_elapsed_seconds", "frame_number", "process_id")})
                row["identity"] = f"world:{row.get('world_id')}/driver:{row.get('driver_id')}"
                row["observed_connections"] = len(driver.get("connections", []))
                rows.append(row)
    return rows


def build_network_report(native: dict[str, Any], samples: list[dict[str, Any]], metadata: dict[str, Any]) -> dict[str, Any]:
    connections = [dict(row) for row in native.get("network_connections", []) if isinstance(row, dict)]
    bins = [dict(row) for row in native.get("network_time_bins", []) if isinstance(row, dict)]
    content = [dict(row) for row in native.get("network_content_costs", []) if isinstance(row, dict)]
    runtime_rows = flatten_runtime_network(samples)
    runtime_drivers = flatten_runtime_drivers(samples)
    driver_groups: dict[str, list[dict[str, Any]]] = {}
    for row in runtime_drivers:
        driver_groups.setdefault(row["identity"], []).append(row)
    driver_summary: list[dict[str, Any]] = []
    for identity, rows in driver_groups.items():
        summary = {key: rows[0].get(key) for key in ("world_id", "map_name", "net_mode", "driver_id", "driver_name", "driver_class", "uses_iris", "net_server_max_tick_rate", "packet_simulation")}
        summary.update({"identity": identity, "sample_count": len(rows), "max_observed_connections": max(row["observed_connections"] for row in rows)})
        for counter in ("total_rpcs_called", "total_reliable_bunches_sent"):
            values = [value for row in rows if (value := float_or_none(row.get(counter))) is not None]
            increments = [right - left for left, right in zip(values, values[1:]) if right >= left]
            summary[counter] = {"first_lifetime_total": values[0] if values else None, "last_lifetime_total": values[-1] if values else None,
                                "observed_increment": sum(increments) if increments else None, "valid_intervals": len(increments),
                                "counter_reset_count": sum(right < left for left, right in zip(values, values[1:]))}
        driver_summary.append(summary)
    runtime_streams: dict[str, list[dict[str, Any]]] = {}
    for row in runtime_rows:
        runtime_streams.setdefault(row["identity"], []).append(row)
    runtime_summary: list[dict[str, Any]] = []
    for identity, rows in runtime_streams.items():
        summary = {key: rows[0].get(key) for key in ("world_id", "map_name", "net_mode", "driver_id", "driver_name", "connection_id", "native_game_instance_id", "native_connection_id", "process_id")}
        summary.update({"identity": identity, "sample_count": len(rows), "last_state": rows[-1].get("state"),
                        "counter_reset_count": sum(row.get("counter_status") == "reset" for row in rows)})
        notified_rows = [row for row in rows if row.get("out_loss_status") == "measured_ack_nak_notifications"]
        notified_packets = sum(float_or_none(row.get("out_packets_notified_delta")) or 0.0 for row in notified_rows)
        outgoing_naks = sum(float_or_none(row.get("out_packets_lost_delta")) or 0.0 for row in notified_rows)
        summary.update({"out_ack_nak_notified_packets": notified_packets if notified_rows else None,
                        "out_nak_packets": outgoing_naks if notified_rows else None,
                        "out_notified_loss_percent": 100.0 * outgoing_naks / notified_packets if notified_packets > 0 else None,
                        "legacy_out_loss_samples": sum(row.get("out_loss_status") == "legacy_sidecar_missing_ack_nak_denominator" for row in rows),
                        "invalid_interval_samples": sum(not row.get("interval_measurement_valid") for row in rows)})
        for field in ("in_bytes_per_second", "out_bytes_per_second", "avg_rtt_ms", "raw_ping_ms", "jitter_ms",
                      "in_loss_percent", "out_loss_percent", "reliable_outstanding_bunches", "max_channel_reliable_backlog",
                      "pending_incoming_bunches", "open_channels", "actor_channels"):
            summary[field] = number_distribution([value for row in rows if (value := float_or_none(row.get(field))) is not None])
        summary["not_ready_samples"] = sum(row.get("is_net_ready") is False for row in rows)
        runtime_summary.append(summary)

    for row in connections:
        row.setdefault("identity", f"instance:{row.get('instance_index', row.get('instance', 'unknown'))}/connection:{row.get('connection_index', row.get('connection', 'unknown'))}/direction:{row.get('mode')}")
        duration = float_or_none(row.get("capture_duration_seconds"))
        if duration is None:
            duration = float_or_none(native.get("duration_seconds"))
        if row.get("mean_bytes_per_second") is None and duration and duration > 0:
            row["mean_bytes_per_second"] = int_or_zero(row.get("total_bytes")) / duration
        delivered = float_or_none(row.get("delivered_packets"))
        dropped = int_or_zero(row.get("dropped_packets"))
        row["trace_reported_drop_percent"] = 100.0 * dropped / (delivered + dropped) if delivered is not None and delivered + dropped > 0 else None
        row["status_resolved_percent"] = 100.0 * (delivered + dropped) / int_or_zero(row.get("packet_count")) if delivered is not None and int_or_zero(row.get("packet_count")) else None

    def measured_max(values: list[float | None]) -> float | None:
        measured = [value for value in values if value is not None and math.isfinite(value)]
        return round(max(measured), 4) if measured else None

    def rates(direction: str, runtime_field: str) -> list[float | None]:
        # Connection peaks are useful budgets. Summing both endpoints would double-count wire traffic.
        values = [float_or_none(row.get("bytes_per_second")) for row in bins if row.get("mode", row.get("direction")) == direction]
        values += [float_or_none(row.get(runtime_field)) for row in runtime_rows]
        return [value / 1024.0 if value is not None else None for value in values]

    metrics = {
        "peak_outgoing_kib_per_second": measured_max(rates("outgoing", "out_bytes_per_second")),
        "peak_incoming_kib_per_second": measured_max(rates("incoming", "in_bytes_per_second")),
        "peak_rtt_ms": measured_max([float_or_none(row.get("avg_rtt_ms")) for row in runtime_rows]),
        "peak_loss_percent": measured_max([float_or_none(row.get(field)) for row in runtime_rows for field in ("in_loss_percent", "out_loss_percent")]
                                           + [float_or_none(row.get("trace_reported_drop_percent")) for row in connections]
                                           + [value * 100.0 for row in bins if (value := float_or_none(row.get("status_drop_ratio"))) is not None]),
        "peak_reliable_backlog": measured_max([float_or_none(row.get("reliable_outstanding_bunches")) for row in runtime_rows]),
    }
    packet_count = sum(int_or_zero(row.get("packet_count")) for row in connections)
    observed_worlds = [world for sample in samples for world in sample.get("worlds", []) if isinstance(world, dict)]
    network_not_applicable = bool(observed_worlds) and all("standalone" in str(world.get("net_mode", "")).lower() and not world.get("drivers") for world in observed_worlds)
    limitations = [
        "Trace byte counts are traced Unreal packet bits rounded to bytes. Socket/wire headers, encryption, retransmits and EOS/voice/backend costs are not guaranteed to be included; instrumented application payload and explicitly measured wire bytes remain separate.",
        "Incoming/outgoing and client/server views remain separate; adding both endpoints counts the same traffic twice.",
        "Named packet scopes are nested; inclusive bits overlap. Exclusive bits attribute serialized content without inventing RPC/property classifications.",
        "NetProfiler has no ACK timestamp or RTT. RTT/jitter and reliable queues require the runtime sidecar; they cannot be derived from packet spacing.",
        "UE 5.8 NetTrace marks packet-event Delivered without confirming an ACK. Trace-reported dropped share includes zero-byte incoming sequence-gap placeholders and is not an end-to-end delivery measurement.",
        "Runtime rates and queue values are interval samples and can miss short bursts. queued_bits is bandwidth budget debt, not queued payload bytes.",
        "Outgoing runtime loss divides NAK notifications by ACK+NAK-notified packets from valid counter intervals, never by packets sent in that interval. Older sidecars missing this denominator retain reported values as legacy evidence and exclude outgoing loss from budgets.",
        "Packet drops or high RTT alone do not prove a missed gameplay event. Correlate application request IDs and durable state with bookmarks.",
        "Runtime native_game_instance_id/native_connection_id can match trace instance_id/connection_id within the same process. Native trace time and capture_elapsed_seconds remain separate timebases unless their capture anchors are verified.",
    ]
    native_summary = native.get("network_summary") if isinstance(native.get("network_summary"), dict) else {}
    if native_summary.get("truncated") or any(value is True for key, value in native_summary.items() if "truncated" in key) or any(isinstance(value, dict) and value.get("truncated") for value in native_summary.values()):
        limitations.append("Native network detail reached an extraction limit; see native network_summary limits and counts before extrapolating truncated tables.")
    # Full data stays in evidence.sqlite and CSV; JSON/Slate keeps bounded summaries.
    whole_session_scopes = [row for row in native.get("timing_scope_totals", []) if isinstance(row, dict)]
    cpu_scopes = [row for row in (whole_session_scopes or native.get("timing_events", [])) if isinstance(row, dict) and row.get("kind", "cpu") == "cpu"
                  and re.search(r"(?:NetDriver|Replicat|ProcessRemoteFunction|ReceivedRPC|TickDispatch|TickFlush)", str(row.get("timer", "")), re.I)]
    return {
        "status": "measured" if packet_count or runtime_rows else ("not_applicable" if network_not_applicable else "not_available"),
        "packet_trace_available": packet_count > 0, "runtime_connection_metrics_available": bool(runtime_rows),
        "runtime_sample_count": len(samples), "runtime_connection_sample_count": len(runtime_rows),
        "collector_overhead_ms": number_distribution([value for row in samples if (value := float_or_none(row.get("collector_overhead_ms"))) is not None]),
        "runtime_truncated_samples": sum(bool(row.get("truncated")) for row in samples),
        "disconnects": [row for sample in samples for row in sample.get("disconnected_connections", []) if isinstance(row, dict)][:200],
        "packet_count": packet_count, "total_socket_bytes": sum(int_or_zero(row.get("total_bytes")) for row in connections),
        "traced_packet_bytes": sum(int_or_zero(row.get("total_bytes")) for row in connections),
        "byte_semantics": "traced Unreal packet bits rounded to bytes; total_socket_bytes is a legacy field name, not verified full transport wire cost",
        "delivered_packets": sum(int_or_zero(row.get("delivered_packets")) for row in connections),
        "dropped_packets": sum(int_or_zero(row.get("dropped_packets")) for row in connections),
        "unknown_packets": sum(int_or_zero(row.get("unknown_packets")) for row in connections),
        "metrics": metrics, "budgets": metadata.get("network_budgets", {}),
        "connections": connections, "runtime_connections": runtime_summary,
        "runtime_drivers": driver_summary,
        "top_content_costs": sorted(content, key=lambda row: int_or_zero(row.get("exclusive_bits")), reverse=True)[:50],
        "hitch_activity": native.get("network_hitch_activity", [])[:200],
        "network_named_cpu_scopes": sorted(cpu_scopes, key=lambda row: float_or_none(row.get("exclusive_ms", row.get("duration_ms"))) or 0.0, reverse=True)[:25],
        "network_cpu_scope_coverage": "whole_session_named_scope_candidates" if whole_session_scopes else native.get("timing_events_scope", "hitch_windows_only"),
        "native_extraction": native_summary, "limitations": limitations,
    }


def add_network_findings(builder: FindingBuilder, network: dict[str, Any]) -> None:
    budgets = network.get("budgets") if isinstance(network.get("budgets"), dict) else {}
    metrics = network.get("metrics", {})
    rules = (
        ("max_outgoing_kib_per_second", "peak_outgoing_kib_per_second", "Outgoing connection bandwidth", "KiB/s"),
        ("max_incoming_kib_per_second", "peak_incoming_kib_per_second", "Incoming connection bandwidth", "KiB/s"),
        ("max_rtt_ms", "peak_rtt_ms", "Connection round-trip time", "ms"),
        ("max_loss_percent", "peak_loss_percent", "Trace/runtime reported packet loss", "%"),
        ("max_reliable_backlog", "peak_reliable_backlog", "Outstanding reliable bunches", "bunches"),
    )
    for budget, metric, label, unit in rules:
        limit = float_or_none(budgets.get(budget))
        value = float_or_none(metrics.get(metric))
        if not limit or limit <= 0:
            continue
        if value is None:
            builder.add("warning", "network_coverage", f"{label} budget could not be evaluated",
                        [f"Configured limit is {limit:g} {unit}; no corresponding measurement is available."],
                        "Capture a connected multiplayer session with net tracing and the runtime network sampler enabled.", confidence=1.0)
        elif value > limit:
            builder.add("warning", "network_budget", f"{label} exceeded its budget",
                        [f"Measured connection peak {value:.3f} {unit}; limit {limit:g} {unit}."],
                        "Inspect per-connection timeline and named serialized scopes; correlate the interval with replication/RPC CPU work and reliable queues.",
                        confidence=0.95, evidence_ids=[f"network.metrics:{metric}"])
    if not network.get("packet_trace_available") and network.get("status") != "not_applicable":
        builder.add("warning", "network_coverage", "Packet and replication content costs are unavailable",
                    ["No network trace packets were extracted. Runtime counters alone cannot attribute bandwidth to actors, properties, or RPC scopes."],
                    "Launch every multiplayer process with the profiling arguments, enable the net channel and NetTrace verbosity, connect clients, then recapture.", confidence=1.0)


def write_network_csv(directory: Path, native: dict[str, Any], runtime_rows: list[dict[str, Any]], runtime_drivers: list[dict[str, Any]] | None = None) -> dict[str, str]:
    directory.mkdir(parents=True, exist_ok=True)
    paths: dict[str, str] = {}
    for key in ("network_connections", "network_time_bins", "network_content_costs", "network_hitch_activity", "network_packet_samples", "runtime_network_samples", "runtime_network_drivers"):
        rows = runtime_rows if key == "runtime_network_samples" else (runtime_drivers or [] if key == "runtime_network_drivers" else native.get(key, []))
        rows = [row for row in rows if isinstance(row, dict)]
        path = directory / f"{key}.csv"
        if not rows:
            path.unlink(missing_ok=True)
            continue
        fields = sorted({key for row in rows for key, value in row.items() if not isinstance(value, (dict, list))})
        with path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=fields, extrasaction="ignore")
            writer.writeheader()
            writer.writerows(rows)
        paths[key] = str(path)
    return paths


def compare_baseline(args: argparse.Namespace, metrics: dict[str, Any], log: AnalyzerLog) -> tuple[dict[str, Any], Path | None]:
    if not args.baseline_dir:
        return {"status": "disabled"}, None
    args.baseline_dir.mkdir(parents=True, exist_ok=True)
    baseline_path = args.baseline_dir / f"{safe_baseline_key(args.baseline_key or 'default')}.json"
    comparison: dict[str, Any] = {"status": "missing", "baseline_path": str(baseline_path), "deltas": {}}
    if baseline_path.exists():
        baseline = load_json_file(baseline_path, log)
        previous_metrics = baseline.get("metrics") if isinstance(baseline.get("metrics"), dict) else {}
        previous_context = previous_metrics.get("capture_context")
        current_context = metrics.get("capture_context")
        readiness = comparison_readiness(current_context or {})
        previous_readiness = comparison_readiness(previous_context if isinstance(previous_context, dict) else {})
        if not readiness["ready"] or not previous_readiness["ready"]:
            return {"status": "incompatible_context", "baseline_path": str(baseline_path), "deltas": {},
                    "reason": "Unknown required map, hardware, role or workload fields do not establish comparable captures.",
                    "current_readiness": readiness, "baseline_readiness": previous_readiness}, baseline_path
        if not previous_context or not current_context or previous_context != current_context:
            return {"status": "incompatible_context", "baseline_path": str(baseline_path), "deltas": {},
                    "reason": "Baseline context is missing or the map, roles, profile, hardware, or connection workload changed.",
                    "baseline_context": previous_context, "current_context": current_context}, baseline_path
        previous_frame = previous_metrics.get("frame_ms") if isinstance(previous_metrics.get("frame_ms"), dict) else {}
        current_frame = metrics.get("frame_ms") if isinstance(metrics.get("frame_ms"), dict) else {}
        deltas: dict[str, Any] = {}
        for key in ("median", "p95", "p99", "max"):
            previous = float_or_none(previous_frame.get(key))
            current = float_or_none(current_frame.get(key))
            if previous is None or current is None:
                continue
            deltas[key] = {
                "baseline": previous,
                "current": current,
                "absolute_ms": round(current - previous, 4),
                "percent": round((current - previous) / previous * 100.0, 3) if previous > 0 else None,
            }
        network_deltas: dict[str, Any] = {}
        for key, current in (metrics.get("network") or {}).items():
            previous = float_or_none((previous_metrics.get("network") or {}).get(key))
            current = float_or_none(current)
            if previous is not None and current is not None:
                network_deltas[key] = {"baseline": previous, "current": current, "absolute": round(current - previous, 4),
                                       "percent": round((current - previous) / previous * 100.0, 3) if previous > 0 else (0.0 if current == 0 else None),
                                       "newly_nonzero": previous == 0 and current > 0}
        comparison = {"status": "compared", "baseline_path": str(baseline_path), "deltas": deltas, "network_deltas": network_deltas}
    return comparison, baseline_path


def evaluate_ci_gates(args: argparse.Namespace, metrics: dict[str, Any], regression: dict[str, Any], network: dict[str, Any] | None = None) -> dict[str, Any]:
    gates: list[dict[str, Any]] = []
    if args.ci:
        baseline_available = regression.get("status") == "compared"
        gates.append({"name": "baseline_available", "value": 1 if baseline_available else 0, "limit": 1, "passed": baseline_available})
        frame_available = bool(metrics.get("frame_metrics_available"))
        gates.append({"name": "frame_metrics_available", "value": 1 if frame_available else 0, "limit": 1, "passed": frame_available})
    p99_delta = float_or_none(((regression.get("deltas") or {}).get("p99") or {}).get("percent"))
    gates.append({"name": "p99_regression_percent", "value": p99_delta, "limit": args.max_p99_regression_percent,
                  "status": "measured" if p99_delta is not None else "unavailable", "passed": p99_delta is not None and p99_delta <= args.max_p99_regression_percent})
    hitch_rate = float_or_none(metrics.get("hitches_per_minute"))
    gates.append({"name": "hitches_per_minute", "value": hitch_rate, "limit": args.max_hitches_per_minute,
                  "status": "measured" if hitch_rate is not None else "unavailable", "passed": hitch_rate is not None and hitch_rate <= args.max_hitches_per_minute})
    memory_growth = float_or_none(metrics.get("memory_growth_mb"))
    gates.append({"name": "memory_growth_mb", "value": memory_growth, "limit": args.max_memory_growth_mb,
                  "status": "measured" if memory_growth is not None else "unavailable", "passed": memory_growth is not None and memory_growth <= args.max_memory_growth_mb})
    network = network or {}
    for budget, metric in (("max_outgoing_kib_per_second", "peak_outgoing_kib_per_second"),
                           ("max_incoming_kib_per_second", "peak_incoming_kib_per_second"), ("max_rtt_ms", "peak_rtt_ms"),
                           ("max_loss_percent", "peak_loss_percent"), ("max_reliable_backlog", "peak_reliable_backlog")):
        limit = float_or_none((network.get("budgets") or {}).get(budget))
        if limit is not None and limit > 0:
            value = float_or_none((network.get("metrics") or {}).get(metric))
            gates.append({"name": metric, "value": value, "limit": limit, "status": "measured" if value is not None else "unavailable",
                          "passed": value is not None and value <= limit})
    regression_limit = float_or_none((network.get("budgets") or {}).get("max_network_regression_percent"))
    if regression_limit is not None and regression_limit > 0:
        deltas = regression.get("network_deltas") or {}
        for metric in (network.get("metrics") or {}):
            if (network.get("metrics") or {}).get(metric) is None:
                continue
            value = float_or_none((deltas.get(metric) or {}).get("percent"))
            newly_nonzero = bool((deltas.get(metric) or {}).get("newly_nonzero"))
            gates.append({"name": f"{metric}_regression_percent", "value": value, "limit": regression_limit,
                          "status": "newly_nonzero" if newly_nonzero else ("measured" if value is not None else "unavailable"),
                          "passed": not newly_nonzero and value is not None and value <= regression_limit})
    # Without --ci the gates are advisory: report them, but never claim a CI failure that was not requested.
    all_passed = all(gate["passed"] for gate in gates)
    return {"enabled": bool(args.ci), "passed": all_passed if args.ci else True, "advisory_all_passed": all_passed, "gates": gates}


def write_evidence_database(path: Path, native: dict[str, Any], report: dict[str, Any]) -> None:
    if path.exists():
        path.unlink()
    connection = sqlite3.connect(path)
    try:
        # This database is built at a fresh temporary path, then atomically published.
        # A self-contained rollback journal database avoids publishing pending WAL data.
        connection.execute("PRAGMA journal_mode=DELETE")
        connection.execute("CREATE TABLE session (key TEXT PRIMARY KEY, value_json TEXT NOT NULL)")
        for key in ("schema_version", "extractor", "trace", "duration_seconds", "hitch_threshold_ms", "coverage"):
            connection.execute("INSERT INTO session VALUES (?, ?)", (key, json.dumps(native.get(key))))

        table_specs: dict[str, tuple[str, tuple[str, ...]]] = {
            "game_frames": ("CREATE TABLE game_frames (frame_index INTEGER, start_seconds REAL, end_seconds REAL, duration_ms REAL)", ("index", "start_seconds", "end_seconds", "duration_ms")),
            "render_frames": ("CREATE TABLE render_frames (frame_index INTEGER, start_seconds REAL, end_seconds REAL, duration_ms REAL)", ("index", "start_seconds", "end_seconds", "duration_ms")),
            "timing_events": ("CREATE TABLE timing_events (frame_index INTEGER, thread_id INTEGER, thread TEXT, timer_id INTEGER, timer TEXT, start_seconds REAL, end_seconds REAL, duration_ms REAL, depth INTEGER)", ("frame_index", "thread_id", "thread", "timer_id", "timer", "start_seconds", "end_seconds", "duration_ms", "depth")),
            "counters": ("CREATE TABLE counters (counter_id INTEGER, name TEXT, group_name TEXT, sample_count INTEGER, first_value REAL, last_value REAL, min_value REAL, max_value REAL, delta REAL)", ("id", "name", "group", "sample_count", "first", "last", "min", "max", "delta")),
            "bookmarks": ("CREATE TABLE bookmarks (time_seconds REAL, text TEXT, callstack_id INTEGER)", ("time_seconds", "text", "callstack_id")),
            "tasks": ("CREATE TABLE tasks (task_id TEXT, name TEXT, created_seconds REAL, scheduled_seconds REAL, started_seconds REAL, finished_seconds REAL, queue_delay_ms REAL, execution_ms REAL, prerequisite_count INTEGER, nested_count INTEGER)", ("id", "name", "created_seconds", "scheduled_seconds", "started_seconds", "finished_seconds", "queue_delay_ms", "execution_ms", "prerequisite_count", "nested_count")),
            "file_activity": ("CREATE TABLE file_activity (path TEXT, operation_count INTEGER, failure_count INTEGER, actual_bytes INTEGER, total_ms REAL, max_ms REAL)", ("path", "operation_count", "failure_count", "actual_bytes", "total_ms", "max_ms")),
            "package_loads": ("CREATE TABLE package_loads (package_id INTEGER, package TEXT, request_id TEXT, serialized_bytes INTEGER, header_bytes INTEGER, export_count INTEGER, export_bytes INTEGER, main_thread_ms REAL, async_loading_thread_ms REAL, total_ms REAL)", ("id", "package", "request_id", "serialized_bytes", "header_bytes", "export_count", "export_bytes", "main_thread_ms", "async_loading_thread_ms", "total_ms")),
            "export_loads": ("CREATE TABLE export_loads (export_id INTEGER, package TEXT, class_name TEXT, event TEXT, serialized_bytes INTEGER, main_thread_ms REAL, async_loading_thread_ms REAL, total_ms REAL)", ("id", "package", "class", "event", "serialized_bytes", "main_thread_ms", "async_loading_thread_ms", "total_ms")),
            "load_requests": ("CREATE TABLE load_requests (request_id TEXT, name TEXT, start_seconds REAL, duration_ms REAL, package_count INTEGER)", ("id", "name", "start_seconds", "duration_ms", "package_count")),
            "logs": ("CREATE TABLE logs (time_seconds REAL, category TEXT, message TEXT, verbosity INTEGER)", ("time_seconds", "category", "message", "verbosity")),
            "context_switches": ("CREATE TABLE context_switches (thread_id INTEGER, thread TEXT, switch_count INTEGER, running_ms REAL, scheduled_ratio REAL)", ("thread_id", "thread", "switch_count", "running_ms", "scheduled_ratio")),
            "stack_frames": ("CREATE TABLE stack_frames (timer_id INTEGER, address TEXT, module TEXT, symbol TEXT, file TEXT, line INTEGER)", ("timer_id", "address", "module", "symbol", "file", "line")),
            "stack_sample_events": ("CREATE TABLE stack_sample_events (frame_index INTEGER, system_thread_id INTEGER, thread TEXT, timer_id INTEGER, symbol TEXT, module TEXT, start_seconds REAL, end_seconds REAL, duration_ms REAL, depth INTEGER)", ("frame_index", "system_thread_id", "thread", "timer_id", "symbol", "module", "start_seconds", "end_seconds", "duration_ms", "depth")),
            "memory_tags": ("CREATE TABLE memory_tags (tracker TEXT, tag TEXT, tag_id TEXT, sample_count INTEGER, first_bytes INTEGER, last_bytes INTEGER, peak_bytes INTEGER, growth_bytes INTEGER)", ("tracker", "tag", "tag_id", "sample_count", "first_bytes", "last_bytes", "peak_bytes", "growth_bytes")),
            "object_snapshots": ("CREATE TABLE object_snapshots (snapshot_id INTEGER, start_seconds REAL, end_seconds REAL, object_count INTEGER, object_array_size INTEGER, reference_count INTEGER, traced_object_count INTEGER, has_total_memory_sizes INTEGER)", ("id", "start_seconds", "end_seconds", "object_count", "object_array_size", "reference_count", "traced_object_count", "has_total_memory_sizes")),
            "object_classes": ("CREATE TABLE object_classes (class_name TEXT, instance_count INTEGER, system_bytes INTEGER, video_bytes INTEGER, total_bytes INTEGER)", ("class", "count", "system_bytes", "video_bytes", "total_bytes")),
            "network_connections": ("CREATE TABLE network_connections (instance TEXT, server INTEGER, connection_name TEXT, address TEXT, mode TEXT, packet_count INTEGER, total_bytes INTEGER, max_packet_bytes INTEGER, dropped_packets INTEGER, identity TEXT, delivered_packets INTEGER, unknown_packets INTEGER, capture_duration_seconds REAL, mean_bytes_per_second REAL)", ("instance", "server", "connection", "address", "mode", "packet_count", "total_bytes", "max_packet_bytes", "dropped_packets", "identity", "delivered_packets", "unknown_packets", "capture_duration_seconds", "mean_bytes_per_second")),
        }
        for table, (create_sql, columns) in table_specs.items():
            connection.execute(create_sql)
            placeholders = ",".join("?" for _ in columns)
            rows = native.get(table, [])
            if isinstance(rows, list):
                connection.executemany(
                    f"INSERT INTO {table} VALUES ({placeholders})",
                    [tuple(row.get(column) for column in columns) for row in rows if isinstance(row, dict)],
                )
        connection.execute("CREATE INDEX idx_frames_duration ON game_frames(duration_ms DESC)")
        connection.execute("CREATE INDEX idx_timing_frame_thread ON timing_events(frame_index, thread, depth)")
        connection.execute("CREATE INDEX idx_timing_timer ON timing_events(timer)")
        connection.execute("CREATE INDEX idx_stack_samples_frame ON stack_sample_events(frame_index, thread, symbol)")
        connection.execute("CREATE INDEX idx_package_load_time ON package_loads(total_ms DESC)")
        connection.execute("CREATE INDEX idx_export_load_time ON export_loads(total_ms DESC)")
        connection.execute("CREATE INDEX idx_object_class_bytes ON object_classes(total_bytes DESC)")
        # Keep complete rows beside indexed common columns so newly added engine fields
        # remain queryable without silently losing evidence at a schema boundary.
        for table in ("network_time_bins", "network_content_costs", "network_hitch_activity", "network_packet_samples", "runtime_network_samples", "runtime_network_drivers", "timing_scope_totals"):
            connection.execute(f"CREATE TABLE {table} (identity TEXT, time_seconds REAL, row_json TEXT NOT NULL)")
            connection.executemany(f"INSERT INTO {table} VALUES (?, ?, ?)",
                                  [(row.get("identity"), row.get("start_seconds", row.get("time_seconds", row.get("capture_elapsed_seconds"))), json.dumps(row))
                                   for row in native.get(table, []) if isinstance(row, dict)])
            connection.execute(f"CREATE INDEX idx_{table}_identity_time ON {table}(identity,time_seconds)")
        connection.execute("CREATE TABLE network_report (report_json TEXT NOT NULL)")
        connection.execute("INSERT INTO network_report VALUES (?)", (json.dumps(report.get("network", {})),))
        connection.execute("CREATE TABLE findings (id TEXT PRIMARY KEY, severity TEXT, category TEXT, confidence REAL, title TEXT, finding_json TEXT)")
        for finding in report.get("findings", []):
            connection.execute(
                "INSERT INTO findings VALUES (?, ?, ?, ?, ?, ?)",
                (finding.get("id"), finding.get("severity"), finding.get("category"), finding.get("confidence"), finding.get("title"), json.dumps(finding)),
            )
        connection.commit()
    finally:
        connection.close()


class FindingBuilder:
    def __init__(self) -> None:
        self.findings: list[dict[str, Any]] = []

    def add(
        self,
        severity: str,
        category: str,
        title: str,
        evidence: list[str],
        suggested_next_step: str,
        screenshots: list[str] | None = None,
        time_range: dict[str, Any] | None = None,
        confidence: float = 0.75,
        attribution: str = "",
        evidence_ids: list[str] | None = None,
        alternative_explanations: list[str] | None = None,
    ) -> None:
        finding: dict[str, Any] = {
            "id": f"PS-{len(self.findings) + 1:04d}",
            "severity": severity,
            "category": category,
            "title": title,
            "evidence": evidence,
            "suggested_next_step": suggested_next_step,
            # Kept nullable for legacy readers; rule/evidence levels replace an
            # uncalibrated numeric probability in schema v4.
            "confidence": None,
            "attribution": attribution,
            "evidence_ids": evidence_ids or [],
            "alternative_explanations": alternative_explanations or [],
        }
        if screenshots:
            finding["screenshots"] = screenshots
        if time_range:
            finding["time_range"] = time_range
        self.findings.append(finding)


def add_native_findings(builder: FindingBuilder, native: dict[str, Any], attribution: list[dict[str, Any]], coverage: dict[str, Any]) -> None:
    if attribution:
        worst = attribution[0]
        contributors = worst.get("top_contributors", [])[:5]
        contributor_text = "; ".join(
            f"{row.get('timer')} [{row.get('thread')}] self={float(row.get('self_ms', 0)):.2f}ms incl={float(row.get('inclusive_ms', 0)):.2f}ms"
            for row in contributors
        )
        builder.add(
            severity="error" if float(worst.get("duration_ms", 0)) >= 66.66 else "warning",
            category="frame_scope_attribution",
            title="Native trace analysis identified long scopes overlapping a hitch",
            evidence=[
                f"Frame {worst.get('frame_index')} took {float(worst.get('duration_ms', 0)):.2f} ms.",
                f"Longest traced thread/queue overlap: {worst.get('dominant_thread', 'unknown')}.",
                f"Top self-time contributors: {contributor_text or 'no named timing scopes were available'}.",
            ],
            suggested_next_step="Open the trace at the recorded start/end interval and inspect the named scopes and their callers/callees.",
            time_range={"start_seconds": worst.get("start_seconds"), "end_seconds": worst.get("end_seconds"), "frame_index": worst.get("frame_index")},
            confidence=0.95 if contributors else 0.65,
            attribution=f"{worst.get('dominant_thread', 'unknown')} has the greatest traced root-scope overlap; dependencies and waits must be checked before claiming a critical path.",
            evidence_ids=[f"game_frames:{worst.get('frame_index')}", f"timing_events:frame={worst.get('frame_index')}"],
            alternative_explanations=["Untraced work, driver stalls, or OS scheduling may contribute when the corresponding provider is unavailable."],
        )

    tasks = [row for row in native.get("tasks", []) if isinstance(row, dict)]
    queue_delays = [row for row in tasks if (float_or_none(row.get("queue_delay_ms")) or 0.0) >= 5.0]
    if queue_delays:
        queue_delays.sort(key=lambda row: float_or_none(row.get("queue_delay_ms")) or 0.0, reverse=True)
        worst = queue_delays[0]
        builder.add(
            severity="warning",
            category="task_queue_delay",
            title="Task scheduling delay contributed measurable latency",
            evidence=[
                f"{len(queue_delays)} task(s) waited at least 5 ms between scheduling and execution.",
                f"Worst task was {worst.get('name') or worst.get('id')} at {float(worst.get('queue_delay_ms', 0)):.2f} ms queue delay.",
            ],
            suggested_next_step="Inspect prerequisites, worker saturation, and waits around the slowest task in Task Graph Insights.",
            confidence=0.9,
            attribution="Task provider timestamps directly measure scheduled-to-start latency.",
            evidence_ids=[f"tasks:{worst.get('id')}"],
        )

    stack_events = [row for row in native.get("stack_sample_events", []) if isinstance(row, dict)]
    if stack_events:
        symbol_counts = Counter(
            (str(row.get("module") or ""), str(row.get("symbol") or "<unresolved>"), str(row.get("thread") or ""))
            for row in stack_events
        )
        (module, symbol, thread), sample_count = symbol_counts.most_common(1)[0]
        builder.add(
            severity="info",
            category="stack_sampling",
            title="Stack samples corroborate code active during hitch windows",
            evidence=[
                f"Captured {len(stack_events)} stack-sample event(s) across hitch windows.",
                f"Most frequent sampled frame: {module}!{symbol} on {thread} ({sample_count} sample(s)).",
            ],
            suggested_next_step="Use the sampled symbol as a caller-level lead, then confirm its inclusive and self time in Timing Insights before optimizing it.",
            confidence=0.8,
            attribution="The stack sampler observed this symbol most frequently during frame intervals already classified as hitches.",
            evidence_ids=[f"stack_sample_events:{module}!{symbol}"],
            alternative_explanations=["Sampling frequency is statistical and can overrepresent long waits or commonly active callers."],
        )

    files = [row for row in native.get("file_activity", []) if isinstance(row, dict)]
    slow_files = [row for row in files if (float_or_none(row.get("max_ms")) or 0.0) >= 5.0]
    if slow_files:
        slow_files.sort(key=lambda row: float_or_none(row.get("max_ms")) or 0.0, reverse=True)
        worst = slow_files[0]
        builder.add(
            severity="warning",
            category="file_io",
            title="Slow file activity was present in the trace",
            evidence=[
                f"{len(slow_files)} file(s) had an operation lasting at least 5 ms.",
                f"Worst path: {worst.get('path')} max={float(worst.get('max_ms', 0)):.2f} ms total={float(worst.get('total_ms', 0)):.2f} ms.",
            ],
            suggested_next_step="Correlate the file interval with hitch frames and replace unexpected synchronous loads with preloading or asynchronous streaming.",
            confidence=0.85,
            attribution="FileActivity provider measured the I/O operation duration.",
            evidence_ids=[f"file_activity:{worst.get('path')}"],
        )

    package_loads = [row for row in native.get("package_loads", []) if isinstance(row, dict)]
    slow_packages = [row for row in package_loads if (float_or_none(row.get("total_ms")) or 0.0) >= 10.0]
    if slow_packages:
        slow_packages.sort(key=lambda row: float_or_none(row.get("total_ms")) or 0.0, reverse=True)
        worst = slow_packages[0]
        builder.add(
            severity="warning",
            category="asset_loading",
            title="Package loading consumed significant traced thread time",
            evidence=[
                f"{len(slow_packages)} package(s) consumed at least 10 ms across the main and async loading threads.",
                f"Worst package: {worst.get('package')} total={float(worst.get('total_ms', 0)):.2f} ms, main={float(worst.get('main_thread_ms', 0)):.2f} ms, async={float(worst.get('async_loading_thread_ms', 0)):.2f} ms.",
                f"Serialized {(float(worst.get('serialized_bytes', 0)) / (1024 * 1024)):.2f} MB across {int_or_zero(worst.get('export_count'))} export(s).",
            ],
            suggested_next_step="Inspect the matching load request and export rows; move avoidable main-thread serialization/post-load work out of the hitch window and preload recurring packages.",
            confidence=0.9,
            attribution="LoadTimeProfiler directly aggregated package work on the main and async loading threads.",
            evidence_ids=[f"package_loads:{worst.get('id')}"],
        )

    load_requests = [row for row in native.get("load_requests", []) if isinstance(row, dict)]
    slow_requests = [row for row in load_requests if (float_or_none(row.get("duration_ms")) or 0.0) >= 20.0]
    if slow_requests:
        slow_requests.sort(key=lambda row: float_or_none(row.get("duration_ms")) or 0.0, reverse=True)
        worst = slow_requests[0]
        builder.add(
            severity="warning",
            category="load_request_latency",
            title="A load request remained active long enough to affect responsiveness",
            evidence=[
                f"{len(slow_requests)} load request(s) lasted at least 20 ms.",
                f"Worst request: {worst.get('name') or worst.get('id')} duration={float(worst.get('duration_ms', 0)):.2f} ms packages={int_or_zero(worst.get('package_count'))}.",
            ],
            suggested_next_step="Correlate this request with package and file rows to separate storage latency from serialization, dependency expansion, and post-load work.",
            confidence=0.9,
            attribution="LoadTimeProfiler request start and duration fields directly describe request lifetime.",
            evidence_ids=[f"load_requests:{worst.get('id')}"],
        )

    memory_tags = [row for row in native.get("memory_tags", []) if isinstance(row, dict)]
    growing_tags = [row for row in memory_tags if (float_or_none(row.get("growth_bytes")) or 0.0) >= 50 * 1024 * 1024]
    if growing_tags:
        growing_tags.sort(key=lambda row: float_or_none(row.get("growth_bytes")) or 0.0, reverse=True)
        worst = growing_tags[0]
        builder.add(
            severity="warning",
            category="memory_tag_growth",
            title="Memory trace recorded substantial unreclaimed tag growth",
            evidence=[
                f"{worst.get('tracker')} / {worst.get('tag')} grew by {(float(worst.get('growth_bytes', 0)) / (1024 * 1024)):.1f} MB.",
                f"Peak was {(float(worst.get('peak_bytes', 0)) / (1024 * 1024)):.1f} MB across {int_or_zero(worst.get('sample_count'))} samples.",
            ],
            suggested_next_step="Query allocations in the growth interval by tag, asset metadata, and callstack to identify surviving owners.",
            confidence=0.9,
            attribution="LLM tag samples show end-minus-start growth; retention still requires allocation/callstack confirmation.",
            evidence_ids=[f"memory_tags:{worst.get('tracker')}:{worst.get('tag_id')}"],
            alternative_explanations=["The scenario may intentionally warm caches or retain streamed content."],
        )

    object_snapshots = [row for row in native.get("object_snapshots", []) if isinstance(row, dict)]
    if len(object_snapshots) >= 2:
        first_count = int_or_zero(object_snapshots[0].get("object_count"))
        last_count = int_or_zero(object_snapshots[-1].get("object_count"))
        growth = last_count - first_count
        if growth >= max(1000, int(first_count * 0.05)):
            top_classes = [row for row in native.get("object_classes", []) if isinstance(row, dict)][:5]
            top_text = "; ".join(
                f"{row.get('class')} count={int_or_zero(row.get('count'))} memory={(float(row.get('total_bytes', 0)) / (1024 * 1024)):.1f}MB"
                for row in top_classes
            )
            builder.add(
                severity="warning",
                category="object_snapshot_growth",
                title="Object trace snapshots grew materially during the scenario",
                evidence=[
                    f"Traced object count grew by {growth}, from {first_count} to {last_count}.",
                    f"Largest final-snapshot classes: {top_text or 'class memory metadata unavailable'}.",
                ],
                suggested_next_step="Compare snapshots in Object/Memory Insights and inspect references retaining the growing classes after the scenario cleanup point.",
                confidence=0.85,
                attribution="ObjectProvider snapshot counts measure live traced objects; final class totals identify investigation targets but not ownership by themselves.",
                evidence_ids=[f"object_snapshots:{object_snapshots[0].get('id')}->{object_snapshots[-1].get('id')}"],
                alternative_explanations=["Cache warmup, intentionally persistent subsystems, and streamed content can produce legitimate growth."],
            )

    network = [row for row in native.get("network_connections", []) if isinstance(row, dict)]
    dropped = [row for row in network if int_or_zero(row.get("dropped_packets")) > 0]
    if dropped:
        total_dropped = sum(int_or_zero(row.get("dropped_packets")) for row in dropped)
        builder.add(
            severity="warning",
            category="network_packet_loss",
            title="Network trace reported dropped packet statuses",
            evidence=[f"{total_dropped} dropped status(es) were recorded across {len(dropped)} connection/direction stream(s); incoming sequence gaps can be zero-byte placeholders."],
            suggested_next_step="Inspect packet content, RPC/property contributors, reliable backlog, and connection conditions in Networking Insights.",
            confidence=0.95,
            attribution="Networking Insights recorded Dropped statuses; Delivered is not proof of ACK confirmation in UE 5.8.",
            evidence_ids=["network_connections:dropped_packets>0"],
        )

    missing = coverage.get("missing_requested_providers", [])
    if missing:
        builder.add(
            severity="warning",
            category="trace_coverage",
            title="Requested trace providers were missing from the capture",
            evidence=[f"Missing requested providers: {', '.join(str(value) for value in missing)}."],
            suggested_next_step="Relaunch with the profile's required command-line arguments and verify the channel manifest before trusting absence-of-evidence conclusions.",
            confidence=1.0,
            attribution="Coverage validation compared requested channels with providers actually materialized by TraceServices.",
            evidence_ids=["coverage:missing_requested_providers"],
        )

    not_elevated = [row.get("provider") for row in coverage.get("unavailable_requested_providers", []) or []
                    if isinstance(row, dict) and "process_not_elevated" in (row.get("reasons") or [])]
    if not_elevated:
        builder.add(
            severity="info",
            category="trace_coverage",
            title="Context switches and stack samples need an elevated process",
            evidence=[f"The capture left out {', '.join(str(value) for value in not_elevated)} because the process was not elevated; it said so when it started."],
            suggested_next_step="Run the editor or game as administrator when thread scheduling or sampled call stacks are needed; Windows supplies them through ETW.",
            confidence=1.0,
            attribution="The capture checked the process token's elevation before enabling the OS event channels.",
            evidence_ids=["metadata:unavailable_channel_reasons"],
        )

    if not coverage.get("launch_requirements_satisfied", True):
        required = coverage.get("required_launch_arguments", [])
        builder.add(
            severity="warning",
            category="trace_launch_requirements",
            title="Capture started without the selected profile's startup-only providers",
            evidence=[f"Required process arguments were not present: {' '.join(str(value) for value in required)}."],
            suggested_next_step="Use Extended Framework > PerfSentinel > Launch Profile Session or add the copied profile arguments to the packaged-build launcher, then recapture.",
            confidence=1.0,
            attribution="The capture metadata compared the active process command line with the profile's declared launch requirements.",
            evidence_ids=["metadata:launch_requirements_satisfied=false"],
        )


def generate_findings(
    spikes: list[dict[str, Any]],
    fallback_rows: list[dict[str, Any]],
    timers: list[dict[str, Any]],
    frame_budget_ms: float,
    hitch_threshold_ms: float,
    severe_frame_budget_ms: float,
    counters: list[dict[str, Any]] | None = None,
    native: dict[str, Any] | None = None,
    frame_attribution: list[dict[str, Any]] | None = None,
    coverage: dict[str, Any] | None = None,
    network: dict[str, Any] | None = None,
) -> list[dict[str, Any]]:
    builder = FindingBuilder()
    all_frame_rows = normalize_perf_rows(spikes + fallback_rows)

    spike_rows = [row for row in normalize_perf_rows(spikes) if get_number(row, "frame_time_ms") is not None]
    hitch_spikes = [row for row in spike_rows if float(row["frame_time_ms"]) >= hitch_threshold_ms]
    if hitch_spikes:
        worst = max(hitch_spikes, key=lambda row: float(row["frame_time_ms"]))
        severity = "error" if float(worst["frame_time_ms"]) >= severe_frame_budget_ms else "warning"
        builder.add(
            severity=severity,
            category="frame_hitch",
            title="Frame-time spike captured during trace",
            evidence=[
                f"{len(hitch_spikes)} spike event(s) met or exceeded the {hitch_threshold_ms:.2f} ms hitch threshold.",
                f"Worst captured frame was {float(worst['frame_time_ms']):.2f} ms on frame {worst.get('frame_number', 'unknown')}.",
            ],
            screenshots=screenshot_list(hitch_spikes),
            time_range={"timestamp": worst.get("timestamp")} if worst.get("timestamp") else None,
            suggested_next_step="Open the trace near the spike timestamp/frame and inspect Game Thread, Render Thread, RHI Thread, and GPU timing tracks.",
        )

    fallback_frame_rows = [row for row in normalize_perf_rows(fallback_rows) if get_number(row, "frame_time_ms") is not None]
    over_budget = [row for row in fallback_frame_rows if float(row["frame_time_ms"]) > frame_budget_ms]
    if fallback_frame_rows and len(over_budget) >= max(5, int(len(fallback_frame_rows) * 0.2)):
        worst = max(over_budget, key=lambda row: float(row["frame_time_ms"]))
        builder.add(
            severity="warning",
            category="frame_budget",
            title="Sustained frame time exceeded the target budget",
            evidence=[
                f"{len(over_budget)} of {len(fallback_frame_rows)} fallback frame sample(s) exceeded {frame_budget_ms:.2f} ms.",
                f"Worst fallback frame was {float(worst['frame_time_ms']):.2f} ms.",
            ],
            time_range={"timestamp": worst.get("timestamp")} if worst.get("timestamp") else None,
            suggested_next_step="Use the timer statistics and timing tracks to identify which recurring scopes dominate over-budget frames.",
        )

    thread_rules = [
        ("game_thread_ms", "game_thread", "Game thread spike detected", "Inspect high Game Thread timer scopes and gameplay/update work around the spike."),
        ("render_thread_ms", "render_thread", "Render thread spike detected", "Inspect Render Thread scopes, scene updates, visibility, and draw submission around the spike."),
        ("rhi_thread_ms", "rhi_thread", "RHI thread spike detected", "Inspect RHI submission, resource creation, and driver-facing work around the spike."),
        ("gpu_ms", "gpu", "GPU frame spike detected", "Inspect GPU timing, passes, materials, shadows, translucency, and resolution-dependent work around the spike."),
    ]
    for key, category, title, next_step in thread_rules:
        rows_with_value = [row for row in all_frame_rows if get_number(row, key) is not None]
        # A thread cannot spend far longer than the frame it belongs to; such a value is stale state
        # (the first sample after activation once reported 8175 ms in an 8 ms frame), not a spike.
        def plausible(row: dict[str, Any]) -> bool:
            frame = float_or_none(row.get("frame_time_ms"))
            return frame is None or float(row[key]) <= frame * 2.0 + 50.0
        exceeding = [row for row in rows_with_value if float(row[key]) >= hitch_threshold_ms and plausible(row)]
        if not exceeding:
            continue
        worst = max(exceeding, key=lambda row: float(row[key]))
        builder.add(
            severity="warning",
            category=category,
            title=title,
            evidence=[
                f"{len(exceeding)} sample(s) reported {key} at or above {hitch_threshold_ms:.2f} ms.",
                f"Worst {key} value was {float(worst[key]):.2f} ms.",
            ],
            screenshots=screenshot_list(exceeding),
            time_range={"timestamp": worst.get("timestamp")} if worst.get("timestamp") else None,
            suggested_next_step=next_step,
        )

    # A scope open for seconds (a scheduler loop such as Houdini's, or a thread's lifetime) is not a frame cost;
    # whole-session exports also include the trace history from before the capture.
    expensive_timers = [timer for timer in timers
                        if hitch_threshold_ms < (float_or_none(timer.get("max_time_ms")) or 0) < 5000.0]
    if expensive_timers:
        top = expensive_timers[:5]
        builder.add(
            severity="warning",
            category="timer_scope",
            title="Timer scope exceeded hitch threshold",
            evidence=[
                f"{len(expensive_timers)} timer scope(s) reported max inclusive time above {hitch_threshold_ms:.2f} ms.",
                "Top scopes: "
                + "; ".join(
                    f"{timer['name']} max={format_measurement(timer['max_time_ms'], 2)} ms avg={format_measurement(timer['avg_time_ms'], 2)} ms calls={timer['count'] if timer['count'] is not None else 'unavailable'}"
                    for timer in top
                ),
            ],
            suggested_next_step="Open the most expensive timer scopes in Unreal Insights and confirm whether the high max values align with captured frame spikes.",
        )

    generate_counter_findings(builder, counters or [])

    if native:
        add_native_findings(builder, native, frame_attribution or [], coverage or {})
    if network is not None:
        add_network_findings(builder, network)

    if not builder.findings:
        builder.add(
            severity="info",
            category="summary",
            title="No generic performance findings crossed configured thresholds",
            evidence=[
                f"No spike, fallback, or timer-statistics rule crossed the {hitch_threshold_ms:.2f} ms hitch threshold.",
            ],
            suggested_next_step="If the session still felt slow, capture a longer trace or add more precise scenario markers before drawing conclusions.",
        )

    return builder.findings


def severity_counts(findings: list[dict[str, Any]]) -> dict[str, int]:
    return dict(Counter(str(finding.get("severity", "unknown")) for finding in findings))


def build_report(
    args: argparse.Namespace,
    metadata: dict[str, Any],
    status: str,
    spikes: list[dict[str, Any]],
    fallback_rows: list[dict[str, Any]],
    timers: list[dict[str, Any]],
    threads: list[dict[str, Any]],
    findings: list[dict[str, Any]],
    artifacts: dict[str, str],
    counters: list[dict[str, Any]] | None = None,
    coverage: dict[str, Any] | None = None,
    metrics: dict[str, Any] | None = None,
    frame_attribution: list[dict[str, Any]] | None = None,
    regression: dict[str, Any] | None = None,
    ci_gates: dict[str, Any] | None = None,
    network: dict[str, Any] | None = None,
) -> dict[str, Any]:
    normalized_spikes = normalize_perf_rows(spikes)
    normalized_fallback = normalize_perf_rows(fallback_rows)
    frame_values = [
        float(row["frame_time_ms"])
        for row in normalized_spikes + normalized_fallback
        if get_number(row, "frame_time_ms") is not None
    ]
    native_worst_frame_ms = float_or_none(((metrics or {}).get("frame_ms") or {}).get("max"))
    observed_frames = frame_values + ([native_worst_frame_ms] if native_worst_frame_ms is not None else [])
    worst_frame_ms = max(observed_frames) if observed_frames else None
    spike_screenshots = screenshot_list(normalized_spikes)

    budgets = dict(metadata.get("budgets") or {})
    # Re-opened traces may carry older settings. Report the thresholds used for this analysis.
    budgets["frame_budget_ms"] = args.frame_budget_ms
    budgets["hitch_threshold_ms"] = args.hitch_threshold_ms

    return {
        "schema_version": SCHEMA_VERSION,
        "generated_at": utc_now_iso(),
        "analyzer": ANALYZER_NAME,
        "project": metadata.get("project", ""),
        "scenario": metadata.get("scenario", args.trace.stem),
        "trace": {
            "path": str(args.trace),
            "started_at": metadata.get("started_at", ""),
            "stopped_at": metadata.get("stopped_at", ""),
            "duration_seconds": metadata.get("duration_seconds"),
            "engine_version": metadata.get("engine_version", ""),
            "channels": metadata.get("channels", []),
        },
        "budgets": budgets,
        "summary": {
            "status": status,
            "finding_count": len(findings),
            "severity_counts": severity_counts(findings),
            "spike_count": len(spikes),
            "worst_frame_ms": round(worst_frame_ms, 3) if worst_frame_ms is not None else None,
            "p99_frame_ms": float_or_none(((metrics or {}).get("frame_ms") or {}).get("p99")),
            "hitches_per_minute": float_or_none((metrics or {}).get("hitches_per_minute")),
        },
        "artifacts": {
            **artifacts,
            "metadata": artifacts.get("metadata", ""),
            "analysis_log": artifacts.get("analysis_log", ""),
            "unreal_insights_log": artifacts.get("unreal_insights_log", ""),
            "timer_statistics_csv": artifacts.get("timer_statistics_csv", ""),
            "threads_csv": artifacts.get("threads_csv", ""),
            "timers_csv": artifacts.get("timers_csv", ""),
            "counters_csv": artifacts.get("counters_csv", ""),
            "game_stats_json": artifacts.get("game_stats_json", ""),
            "native_evidence_json": artifacts.get("native_evidence_json", ""),
            "evidence_database": artifacts.get("evidence_database", ""),
            "baseline": artifacts.get("baseline", ""),
            "spike_screenshots": spike_screenshots,
        },
        "spike_analysis": {
            "spike_count": len(spikes),
            "fallback_sample_count": len(fallback_rows),
            "worst_frame_ms": round(worst_frame_ms, 3) if worst_frame_ms is not None else None,
        },
        "counters_summary": summarize_counters(counters or []),
        "coverage": coverage or {},
        "metrics": metrics or {},
        "network": network or {},
        "frame_attribution": (frame_attribution or [])[:50],
        "regression": regression or {"status": "disabled"},
        "ci": ci_gates or {"enabled": False, "passed": True, "gates": []},
        "top_timers": timers[:25],
        "thread_summary": threads,
        "findings": findings,
    }


def md_escape(value: Any) -> str:
    return str(value).replace("|", "\\|").replace("\n", " ")


def render_markdown(report: dict[str, Any]) -> str:
    summary = report["summary"]
    lines: list[str] = []
    lines.append("# PerfSentinel Findings")
    lines.append("")
    if (report.get("artifacts") or {}).get("llm_brief_md"):
        lines.append("Start with `llm_brief.md`: it summarises this capture in priority order (observations, frame time and bound, timeline, hitch causes, per-thread costs, memory, loading, networking).")
        lines.append("")
    lines.append(f"- Project: {report.get('project') or '-'}")
    lines.append(f"- Scenario: {report.get('scenario') or '-'}")
    lines.append(f"- Trace: `{report['trace'].get('path') or '-'}`")
    lines.append(f"- Trace Data: {summary.get('status', 'not_available')}")
    lines.append(f"- Findings: {summary.get('finding_count', 0)}")
    lines.append(f"- Spike Count: {summary.get('spike_count', 0)}")
    worst_frame = float_or_none(summary.get("worst_frame_ms"))
    lines.append(f"- Worst Frame: {worst_frame:.2f} ms" if worst_frame is not None else "- Worst Frame: unavailable")
    frame_metrics_available = bool(report.get("metrics", {}).get("frame_metrics_available"))
    p99 = float_or_none(summary.get("p99_frame_ms"))
    hitch_rate = float_or_none(summary.get("hitches_per_minute"))
    lines.append(f"- P99 Frame: {p99:.2f} ms" if frame_metrics_available and p99 is not None else "- P99 Frame: unavailable")
    lines.append(f"- Hitches/minute: {hitch_rate:.2f}" if frame_metrics_available and hitch_rate is not None else "- Hitches/minute: unavailable")
    lines.append(f"- Memory trend source: {report.get('metrics', {}).get('memory_source', 'unavailable')}. Process physical memory and allocation-trace bytes measure different costs.")
    if report.get("context"):
        context = report["context"]
        lines.append(f"- Session / run / role: `{context.get('session_id')}` / `{context.get('run_id')}` / {context.get('process_role')}")
        lines.append(f"- Build ID: `{context.get('build_id')}`; report generation: `{report.get('report_generation_id')}`")
    lines.append("")

    window = report.get("capture_window") or {}
    if window:
        lines.append("## Capture Window")
        lines.append("")
        if window.get("source") == "whole_trace":
            lines.append("- This trace has no PerfSentinel capture bookmarks (recorded by an older PerfSentinel), so every frame in the file is analysed, including the trace's buffered history from before the capture started.")
        else:
            lines.append(f"- Frames analysed: {window.get('frames_analyzed')} of {window.get('frames_total')} ({float_or_none(window.get('analyzed_seconds')) or 0.0:.1f} s)")
            lines.append(f"- Before the capture started (trace history): {window.get('frames_before_capture')} frames")
            lines.append(f"- After the capture stopped: {window.get('frames_after_capture')} frames")
            lines.append(f"- While another application had focus: {window.get('frames_unfocused')} frames, {float_or_none(window.get('unfocused_seconds')) or 0.0:.1f} s in {len(window.get('unfocused_intervals') or [])} stretch(es)")
        lines.append("- Frame statistics, hitch rules and frame attribution read only the analysed frames. Whole-session scope totals still cover the full trace.")
        lines.append("")

    coverage = report.get("coverage", {})
    lines.append("## Trace Coverage")
    lines.append("")
    lines.append(f"- Native extractor: {'available' if coverage.get('native_extractor_available') else 'not available'}")
    lines.append(f"- Complete for requested profile: {'yes' if coverage.get('complete_for_requested_profile') else 'no'}")
    missing = coverage.get("missing_requested_providers", [])
    lines.append(f"- Missing requested providers: {', '.join(missing) if missing else 'none'}")
    unavailable = [row for row in coverage.get("unavailable_requested_providers", []) or [] if isinstance(row, dict)]
    if unavailable:
        lines.append("- Known unavailable providers: " + ", ".join(f"{row.get('provider')} ({', '.join(row.get('reasons') or [])})" for row in unavailable))
    if coverage.get("active_channels"):
        lines.append(f"- Active writer channels: {', '.join(coverage['active_channels'])}. Pre-enabled channels can add capture cost beyond the requested profile.")
    lines.append("")
    if report.get("collector_catalog"):
        lines.append("## Collector Coverage")
        lines.append("")
        lines.append("| Collector | Status | Observations |")
        lines.append("| --- | --- | ---: |")
        for collector in report["collector_catalog"]:
            lines.append(f"| {md_escape(collector.get('collector_id'))} | {md_escape(collector.get('status'))} | {format_measurement(collector.get('observed_count'), 0)} |")
        lines.append("")
        lines.append("Metric records keep nullable values, units, aggregation, timebase, scope and evidence IDs. Zero is a measurement; unavailable, disabled, unsupported and truncated remain distinct. Indexed row lookup uses evidence.sqlite; the compact evidence_index.json describes its tables.")
        lines.append("")

    network = report.get("network", {})
    lines.append("## Network Costs")
    lines.append("")
    lines.append(f"- Status: {network.get('status', 'not_available')}")
    lines.append(f"- Trace packets/status entries: {network.get('packet_count', 0)}; traced Unreal packet bytes: {network.get('traced_packet_bytes', network.get('total_socket_bytes', 0))}")
    lines.append(f"- Trace-reported statuses: Delivered {network.get('delivered_packets', 0)}, Dropped {network.get('dropped_packets', 0)}, Unknown {network.get('unknown_packets', 0)}. Delivered does not confirm an ACK.")
    for key, value in (network.get("metrics") or {}).items():
        lines.append(f"- {key}: {value:.3f}" if value is not None else f"- {key}: unavailable")
    lines.append("")
    lines.append("| Connection/direction | Packets | Traced packet bytes | Mean KiB/s | Trace drop share % |")
    lines.append("| --- | ---: | ---: | ---: | ---: |")
    for row in network.get("connections", []):
        rate = float_or_none(row.get("mean_bytes_per_second"))
        loss = float_or_none(row.get("trace_reported_drop_percent"))
        lines.append(f"| {md_escape(row.get('identity', '-'))} | {int_or_zero(row.get('packet_count'))} | {int_or_zero(row.get('total_bytes'))} | "
                     + (f"{rate / 1024.0:.3f}" if rate is not None else "unavailable") + " | "
                     + (f"{loss:.3f}" if loss is not None else "unavailable") + " |")
    lines.append("")
    lines.append("| Named packet scope | Direction | Calls | Exclusive bits | Inclusive bits (overlap) |")
    lines.append("| --- | --- | ---: | ---: | ---: |")
    for row in network.get("top_content_costs", [])[:25]:
        lines.append(f"| {md_escape(row.get('name', '-'))} | {md_escape(row.get('mode', row.get('direction', '-')))} | "
                     f"{int_or_zero(row.get('event_count', row.get('instance_count')))} | {int_or_zero(row.get('exclusive_bits'))} | {int_or_zero(row.get('inclusive_bits'))} |")
    lines.append("")
    lines.append("| Runtime connection | RTT p95 ms | Outgoing p95 KiB/s | Outgoing NAK/notified % | Reliable backlog max | Not-ready samples |")
    lines.append("| --- | ---: | ---: | ---: | ---: | ---: |")
    for row in network.get("runtime_connections", []):
        def runtime_metric(field: str, metric: str, scale: float = 1.0) -> str:
            value = float_or_none((row.get(field) or {}).get(metric))
            return f"{value / scale:.3f}" if value is not None else "unavailable"
        notified_loss = float_or_none(row.get("out_notified_loss_percent"))
        lines.append(f"| {md_escape(row.get('identity', '-'))} | {runtime_metric('avg_rtt_ms', 'p95')} | "
                     f"{runtime_metric('out_bytes_per_second', 'p95', 1024.0)} | "
                     + (f"{notified_loss:.3f}" if notified_loss is not None else "unavailable")
                     + f" | {runtime_metric('reliable_outstanding_bunches', 'max')} | {row.get('not_ready_samples', 0)} |")
    lines.append("")
    lines.append("| Runtime driver | Role | Iris | Server tick Hz | Observed RPC counter increment | Reliable bunch counter increment |")
    lines.append("| --- | --- | --- | ---: | ---: | ---: |")
    for row in network.get("runtime_drivers", []):
        rpc_increment = (row.get("total_rpcs_called") or {}).get("observed_increment")
        reliable_increment = (row.get("total_reliable_bunches_sent") or {}).get("observed_increment")
        lines.append(f"| {md_escape(row.get('identity', '-'))} | {md_escape(row.get('net_mode', '-'))} | {row.get('uses_iris')} | "
                     f"{row.get('net_server_max_tick_rate', 'unavailable')} | {rpc_increment if rpc_increment is not None else 'unavailable'} | "
                     f"{reliable_increment if reliable_increment is not None else 'unavailable'} |")
    lines.append("")
    for row in network.get("runtime_drivers", []):
        if row.get("packet_simulation"):
            lines.append(f"- {row.get('identity')}: packet simulation {json.dumps(row['packet_simulation'], sort_keys=True)}")
    lines.append("")
    overhead = network.get("collector_overhead_ms", {})
    if overhead.get("available"):
        lines.append(f"- Network collector overhead: mean {overhead.get('mean'):.3f} ms, max {overhead.get('max'):.3f} ms; truncated runtime samples {network.get('runtime_truncated_samples', 0)}.")
        lines.append("")
    for limitation in network.get("limitations", []):
        lines.append(f"- Coverage: {limitation}")
    lines.append("")

    lines.append("## Findings")
    lines.append("")
    for finding in report.get("findings", []):
        lines.append(f"### {finding['id']} {finding['title']}")
        lines.append("")

        lines.append(f"- Severity: {finding.get('severity', '-')}")
        lines.append(f"- Category: {finding.get('category', '-')}")
        lines.append(f"- Evidence level: {finding.get('evidence_level', 'legacy_unclassified')}")
        if finding.get("rule_id"):
            lines.append(f"- Rule: {finding['rule_id']} v{finding.get('rule_version')} ({finding.get('rule_expression')})")
        # A long ID list buries the evidence text; findings.json keeps every ID.
        evidence_ids = finding.get("evidence_ids", [])
        for evidence_id in evidence_ids[:3]:
            lines.append(f"- Evidence ID: `{evidence_id}`")
        if len(evidence_ids) > 3:
            lines.append(f"- Evidence IDs: {len(evidence_ids) - 3} more in findings.json")
        if finding.get("attribution"):
            lines.append(f"- Attribution: {finding.get('attribution')}")
        for evidence in finding.get("evidence", []):
            lines.append(f"- Evidence: {evidence}")
        if finding.get("screenshots"):
            for screenshot in finding["screenshots"]:
                lines.append(f"- Screenshot: `{screenshot}`")
        lines.append(f"- Suggested next step: {finding.get('suggested_next_step', '-')}")
        lines.append("")

    if report.get("causal_operations"):
        lines.append("## Instrumented Gameplay Operations")
        lines.append("")
        lines.append("| Operation | Occurrence | Stages | Status |")
        lines.append("| --- | --- | --- | --- |")
        for operation in report["causal_operations"][:100]:
            lines.append(f"| {md_escape(operation.get('operation'))} | {md_escape(operation.get('occurrence_id'))} | {md_escape(', '.join(operation.get('observed_stages', [])))} | {operation.get('completion_status')} |")
        lines.append("")
        lines.append("Occurrence IDs establish logical stage relationships. Missing terminal observations can reflect capture boundaries. Cross-process latency requires explicitly synchronized clocks and known uncertainty.")
        lines.append("")

    attribution = report.get("frame_attribution", [])
    if attribution:
        lines.append("## Worst Frame Attribution")
        lines.append("")
        lines.append("| Frame | Duration ms | Longest traced overlap | Top contributor | Self ms | Inclusive ms |")
        lines.append("| ---: | ---: | --- | --- | ---: | ---: |")
        for frame in attribution[:20]:
            top = (frame.get("top_contributors") or [{}])[0]
            lines.append(
                f"| {int(frame.get('frame_index', 0))} | {float(frame.get('duration_ms', 0)):.3f} | "
                f"{md_escape(frame.get('dominant_thread', '-'))} | {md_escape(top.get('timer', '-'))} | "
                f"{float(top.get('self_ms', 0)):.3f} | {float(top.get('inclusive_ms', 0)):.3f} |"
            )
        lines.append("")
    lines.append("## Whole Session Scope Costs")
    lines.append("")
    lines.append("Inclusive totals overlap; exclusive totals measure instrumented CPU/GPU scope time, which can exceed wall time across parallel threads/queues.")
    lines.append("")
    lines.append("| Kind | Scope | Calls | Exclusive ms | Inclusive ms | Maximum inclusive ms |")
    lines.append("| --- | --- | ---: | ---: | ---: | ---: |")
    for row in report.get("whole_session_scope_costs", [])[:25]:
        lines.append(f"| {md_escape(row.get('kind', '-'))} | {md_escape(row.get('timer', '-'))} | {int_or_zero(row.get('instance_count'))} | "
                     f"{float_or_none(row.get('exclusive_ms')) or 0.0:.3f} | {float_or_none(row.get('inclusive_ms')) or 0.0:.3f} | {float_or_none(row.get('max_inclusive_ms')) or 0.0:.3f} |")
    if not report.get("whole_session_scope_costs"):
        lines.append("| unavailable | - | - | - | - | - |")
    lines.append("")
    if report.get("scenario_bookmarks"):
        lines.append("## Scenario Bookmarks")
        lines.append("")
        for row in report["scenario_bookmarks"][:50]:
            lines.append(f"- {float_or_none(row.get('time_seconds')) or 0.0:.3f}s: {row.get('text', '')}")
        lines.append("")

    if report.get("studies"):
        lines.extend(["## Evidence inspections", "", "Open these tables in the report tab or query evidence.sqlite by table name.", ""])
        for table, count in report["studies"]["table_counts"].items():
            lines.append(f"- {table}: {count} retained rows")
        lines.append("")
    regression = report.get("regression", {})
    lines.append("## Regression")
    lines.append("")
    lines.append(f"- Status: {regression.get('status', 'disabled')}")
    if regression.get("baseline_path"):
        lines.append(f"- Baseline: `{regression.get('baseline_path')}`")
    if regression.get("reason"):
        lines.append(f"- Comparability: {regression.get('reason')}")
    if "baseline_updated" in regression:
        lines.append("- Baseline update: " + ("saved" if regression["baseline_updated"] else "skipped"))
    for key, delta in (regression.get("deltas") or {}).items():
        percent = float_or_none(delta.get("percent"))
        relative = f"{percent:+.2f}% vs baseline" if percent is not None else "relative delta unavailable"
        change = float_or_none(delta.get("absolute_ms"))
        absolute = f"{change:+.3f} ms" if change is not None else "unavailable"
        lines.append(f"- {key}: {format_measurement(delta.get('current'))} ms ({relative}), "
                     f"baseline {format_measurement(delta.get('baseline'))} ms, change {absolute}")
    for key, delta in (regression.get("network_deltas") or {}).items():
        percent = float_or_none(delta.get("percent"))
        lines.append(f"- {key}: {delta.get('current')} ({percent:+.2f}% vs baseline)" if percent is not None else f"- {key}: {delta.get('current')} (relative delta unavailable from zero baseline)")
    lines.append("")

    ci = report.get("ci", {})
    if ci.get("enabled"):
        lines.append("## CI Gates")
        lines.append("")
        lines.append(f"- Overall: {'PASS' if ci.get('passed') else 'FAIL'}")
        for gate in ci.get("gates", []):
            lines.append(
                f"- {'PASS' if gate.get('passed') else 'FAIL'} {gate.get('name')}: "
                + (f"{float(gate['value']):.3f}" if gate.get('value') is not None else "unavailable")
                + f" (limit {float(gate.get('limit', 0)):.3f})"
            )
        lines.append("")

    counters_summary = report.get("counters_summary", {})
    if counters_summary:
        lines.append("## Runtime Counters & Leak Summary")
        lines.append("")
        lines.append(f"- Samples: {counters_summary.get('sample_count', 0)}")
        if "gc_count_total" in counters_summary:
            lines.append(f"- Garbage collections: {counters_summary.get('gc_count_total')}")
        lines.append("")
        lines.append("| Counter | Start | End | Min | Max | Δ |")
        lines.append("| --- | ---: | ---: | ---: | ---: | ---: |")

        def fmt_metric(key: str, scale: float = 1.0, label: str | None = None) -> None:
            stats = counters_summary.get(key)
            if not isinstance(stats, dict):
                return
            name = label or key
            lines.append(
                f"| {md_escape(name)} | {stats['start'] / scale:.1f} | {stats['end'] / scale:.1f} | "
                f"{stats['min'] / scale:.1f} | {stats['max'] / scale:.1f} | {stats['delta'] / scale:+.1f} |"
            )

        fmt_metric("actor_count", label="actor_count")
        fmt_metric("component_count", label="component_count")
        fmt_metric("uobject_count", label="uobject_count")
        fmt_metric("memory_used_physical_bytes", scale=1024.0 * 1024.0, label="memory_used (MB)")
        lines.append("")

        object_growth = [g for g in counters_summary.get("uobject_class_growth", []) if g.get("delta", 0) > 0]
        if object_growth:
            lines.append("Top growing UObject classes:")
            lines.append("")
            lines.append("| Class | Start | End | Δ |")
            lines.append("| --- | ---: | ---: | ---: |")
            for entry in object_growth[:10]:
                lines.append(
                    f"| {md_escape(entry.get('class', '-'))} | {int(entry.get('start', 0))} | "
                    f"{int(entry.get('end', 0))} | {int(entry.get('delta', 0)):+d} |"
                )
            lines.append("")

    lines.append("## Top Timers")
    lines.append("")
    lines.append("| Timer | Total ms | Avg ms | Max ms | Calls |")
    lines.append("| --- | ---: | ---: | ---: | ---: |")
    top_timers = report.get("top_timers", [])[:20]
    if top_timers:
        for timer in top_timers:
            lines.append(
                f"| {md_escape(timer.get('name', '-'))} | "
                f"{format_measurement(timer.get('total_time_ms'))} | "
                f"{format_measurement(timer.get('avg_time_ms'))} | "
                f"{format_measurement(timer.get('max_time_ms'))} | "
                f"{timer.get('count') if timer.get('count') is not None else 'unavailable'} |"
            )
    else:
        lines.append("| - | - | - | - | - |")
    lines.append("")

    lines.append("## Thread Summary")
    lines.append("")
    lines.append("| Id | Thread | Group |")
    lines.append("| ---: | --- | --- |")
    threads = report.get("thread_summary", [])
    if threads:
        for thread in threads:
            lines.append(f"| {md_escape(thread.get('id', '-'))} | {md_escape(thread.get('name', '-'))} | {md_escape(thread.get('group', '-'))} |")
    else:
        lines.append("| - | - | - |")
    lines.append("")

    lines.append("## Artifacts")
    lines.append("")
    artifacts = report.get("artifacts", {})
    for key in report.get("artifacts", {}):
        value = artifacts.get(key)
        if value:
            lines.append(f"- {key}: `{value}`")
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    args = parse_args()
    args.trace = args.trace.resolve()
    args.metadata = args.metadata.resolve()
    args.out = args.out.resolve()
    if args.fallback_stats:
        args.fallback_stats = args.fallback_stats.resolve()
    if args.spikes:
        args.spikes = args.spikes.resolve()
    if args.runtime_counters:
        args.runtime_counters = args.runtime_counters.resolve()
    if args.network_samples:
        args.network_samples = args.network_samples.resolve()
    if args.telemetry_events:
        args.telemetry_events = args.telemetry_events.resolve()
    if args.insights_exe:
        args.insights_exe = args.insights_exe.resolve()
    if args.native_evidence:
        args.native_evidence = args.native_evidence.resolve()
    if args.baseline_dir:
        args.baseline_dir = args.baseline_dir.resolve()

    args.out.mkdir(parents=True, exist_ok=True)
    # Optional aggregate output must disappear when this run has no such data.
    (args.out / "timing_scope_totals.csv").unlink(missing_ok=True)
    log = AnalyzerLog(args.out / "analysis.log")
    log.write(f"PerfSentinel analyzer started: {ANALYZER_NAME}")

    metadata = load_json_file(args.metadata, log)
    cache_state = args.cache_state or metadata.get("pipeline_cache_state")
    if cache_state not in ("cold", "warm"):
        cache_state = "unknown"
    cook = None
    if args.cook_manifest:
        from perf_sentinel_cook import compare_cook_manifests
        try:
            cook = compare_cook_manifests(args.cook_manifest, args.baseline_cook_manifest)
        except (OSError, ValueError) as error:
            log.write(f"invalid cook manifest: {error}")
            return 2
    native = load_json_file(args.native_evidence, log) if args.native_evidence else {}
    spikes_path = args.spikes
    if not spikes_path and metadata.get("spike_events_file"):
        spikes_path = Path(str(metadata["spike_events_file"])).resolve()
    fallback_path = args.fallback_stats
    if not fallback_path and metadata.get("fallback_stats_file"):
        fallback_path = Path(str(metadata["fallback_stats_file"])).resolve()
    counters_path = args.runtime_counters
    if not counters_path and metadata.get("runtime_counters_file"):
        counters_path = Path(str(metadata["runtime_counters_file"])).resolve()

    trace_time_offset = float(getattr(args, "trace_time_offset", 0.0) or 0.0)
    if not trace_time_offset and metadata.get("trace_time_offset_seconds") is not None:
        trace_time_offset = float_or_none(metadata.get("trace_time_offset_seconds")) or 0.0

    spikes = load_ndjson(spikes_path, log)
    counters = load_ndjson(counters_path, log)
    if repaired := normalize_process_cpu_units(counters):
        log.write(f"Corrected reversed process CPU percentages in {repaired} legacy samples.")
    network_path = args.network_samples
    if not network_path and metadata.get("network_samples_file"):
        network_path = Path(str(metadata["network_samples_file"])).resolve()
    network_samples = load_ndjson(network_path, log)
    telemetry_path = args.telemetry_events
    if not telemetry_path and metadata.get("telemetry_events_file"):
        telemetry_path = Path(str(metadata["telemetry_events_file"])).resolve()
    telemetry_events = load_ndjson(telemetry_path, log)
    declared_catalog = load_json_file(Path(str(metadata["collector_catalog_file"])).resolve(), log) if metadata.get("collector_catalog_file") else {}
    if not trace_time_offset and native:
        # Spike times are seconds from capture start; the CaptureStart bookmark is that moment in trace time.
        alignment = compute_time_alignment(native, metadata)
        if alignment.get("capture_start_trace_seconds") is not None:
            trace_time_offset = float(alignment["capture_start_trace_seconds"])
    csv_dir = args.out / "csv_export"
    # The Insights export re-analyses the whole trace to produce timer totals the native extractor already has
    # (windowed and per thread). Skip it then: it costs as much as the extraction and pushes long captures past
    # the runner's timeout. Spike windows still need it for their per-spike timing CSVs.
    native_timing = bool(native.get("timing_scope_totals"))
    insights_exe = None if native_timing and not spikes else args.insights_exe
    timer_csv, threads_csv, insights_log = export_unreal_insights(
        insights_exe, args.trace, metadata, spikes, args.out, csv_dir, log, trace_time_offset
    )
    if insights_exe is None and args.insights_exe:
        log.write("Unreal Insights export skipped: native evidence carries the timer totals (windowed and per thread).")
    game_stats_path = build_game_stats(args.out, metadata, spikes, log)

    exported_timers = parse_timer_statistics(timer_csv, log)
    timers = exported_timers or timers_from_native(native)
    threads = parse_threads(threads_csv, log) or [{"id": row.get("id"), "name": row.get("name"), "group": row.get("group")}
                                                 for row in native.get("threads", []) if isinstance(row, dict)]
    status = "native+exported" if native and exported_timers else ("native" if native else ("exported" if exported_timers else "not_available"))

    fallback_rows = drop_unfocused_samples(load_ndjson(fallback_path, log))
    severe_frame_budget_ms = float((metadata.get("budgets") or {}).get("severe_frame_budget_ms", max(args.hitch_threshold_ms, args.frame_budget_ms * 2.0)))
    capture_window = apply_capture_window(native) if native else {}
    if capture_window:
        log.write(
            f"capture window ({capture_window['source']}): analysing {capture_window['frames_analyzed']} of {capture_window['frames_total']} frames; "
            f"left out {capture_window['frames_before_capture']} before capture, {capture_window['frames_after_capture']} after, "
            f"{capture_window['frames_unfocused']} unfocused ({capture_window['unfocused_seconds']} s)"
        )
    self_events = compute_event_self_times(native) if native else []
    frame_attribution = build_frame_attribution(native, args.hitch_threshold_ms, self_events) if native else []
    coverage = build_coverage_manifest(metadata, native)
    # Spike rows intentionally oversample slow frames. Use full frame samples or
    # the regular fallback stream for percentiles, never append spikes to either.
    frame_samples = drop_unfocused_samples(load_ndjson(Path(str(metadata["frame_samples_file"])).resolve(), log)) if metadata.get("frame_samples_file") else []
    metrics = build_performance_metrics(native, frame_samples or fallback_rows, args.hitch_threshold_ms, counters)
    if metrics["frame_source"] == "runtime_frame_samples" and not frame_samples:
        metrics["frame_source"] = "regular_fallback_samples"
        metrics["hitches_per_minute"] = None
        metrics["hitch_rate_unavailable_reason"] = "Regular fallback rows sample frames; they do not count all hitches in a complete frame population."
        # Sparse intervals do not measure frame time. Native duration_seconds is process uptime.
        metrics["duration_seconds"] = None
    network = build_network_report(native, network_samples, metadata)
    if network.get("status") == "not_applicable":
        coverage["providers"]["network"]["status"] = "not_applicable"
        coverage["missing_requested_providers"] = [provider for provider in coverage["missing_requested_providers"] if provider != "network"]
        coverage["complete_for_requested_profile"] = (bool(native) and not coverage["missing_requested_providers"]
                                                      and not coverage.get("unavailable_requested_providers") and coverage["launch_requirements_satisfied"])
    runtime_rows = flatten_runtime_network(network_samples)
    runtime_drivers = flatten_runtime_drivers(network_samples)
    runtime_context = load_json_file(Path(str(metadata["runtime_context_file"])).resolve(), log) if metadata.get("runtime_context_file") else {}
    def stable_map(value: Any) -> str:
        return re.sub(r"UEDPIE_\d+_", "", str(value or ""))
    worlds = sorted({(stable_map(world.get("map_name")), str(world.get("net_mode", "")), str(world.get("world_type", "")))
                     for sample in network_samples for world in sample.get("worlds", []) if isinstance(world, dict)})
    peak_connections = max((sum(len([connection for connection in driver.get("connections", []) if isinstance(connection, dict) and connection.get("state") != "disconnected"])
                                for world in sample.get("worlds", []) if isinstance(world, dict)
                                for driver in world.get("drivers", []) if isinstance(driver, dict)) for sample in network_samples if sample.get("worlds")), default=None)
    viewport_width, viewport_height = float_or_none(runtime_context.get("viewport_width")), float_or_none(runtime_context.get("viewport_height"))
    resolution_source = "viewport"
    if not viewport_width or not viewport_height:
        viewport_width, viewport_height = float_or_none(runtime_context.get("system_resolution_width")), float_or_none(runtime_context.get("system_resolution_height"))
        resolution_source = "system_resolution"
    render_resolution = [int(viewport_width), int(viewport_height)] if viewport_width and viewport_height and viewport_width > 0 and viewport_height > 0 else None
    metrics["capture_context"] = {
        "project": metadata.get("project"), "scenario": metadata.get("scenario", args.baseline_key),
        "engine_version": metadata.get("engine_version"), "capture_profile": metadata.get("capture_profile"),
        "engine_build_version": metadata.get("engine_build_version"), "build_configuration": metadata.get("build_configuration"),
        "build_target": metadata.get("build_target"), "process_role": metadata.get("process_role"),
        "requested_channels": sorted(metadata.get("channels", [])), "active_channels": sorted(metadata.get("active_channels", [])), "worlds": [list(world) for world in worlds],
        "peak_connection_workload": peak_connections,
        "trace_roles": sorted({"server" if row.get("server") else "client" for row in network["connections"]}),
        "trace_connection_workload": len({(str(row.get("instance_index", row.get("instance"))), str(row.get("connection_index", row.get("connection")))) for row in network["connections"]}) if network["packet_trace_available"] else None,
        "driver_configurations": [json.loads(value) for value in sorted({json.dumps({key: row.get(key) for key in ("driver_class", "net_mode", "uses_iris", "net_server_max_tick_rate", "packet_simulation")}, sort_keys=True) for row in runtime_drivers})],
        **{key: runtime_context.get(key, metadata.get(key)) for key in ("platform", "cpu_brand", "gpu_brand", "rhi", "world_type")},
        "map_name": stable_map(runtime_context.get("map_name")),
        "render_resolution": render_resolution, "render_resolution_source": resolution_source if render_resolution else "unavailable",
        "render_resolution_semantics": "captured output viewport/system dimensions; internal dynamic resolution scale was not measured",
        "metric_sources": {"frame": metrics["frame_source"], "memory": metrics["memory_source"]},
    }
    if cache_state != "unknown":
        metrics["capture_context"]["pipeline_cache_state"] = cache_state
    metrics["network"] = network["metrics"]
    regression, baseline_path = compare_baseline(args, metrics, log)
    ci_gates = evaluate_ci_gates(args, metrics, regression, network)
    findings = generate_findings(
        spikes,
        fallback_rows,
        timers,
        args.frame_budget_ms,
        args.hitch_threshold_ms,
        severe_frame_budget_ms,
        counters,
        native,
        frame_attribution,
        coverage,
        network,
    )

    evidence_database = args.out / "evidence.sqlite"
    network_csv = write_network_csv(args.out / "network_csv", native, runtime_rows, runtime_drivers)
    network_summary_path = args.out / "network_summary.json"

    report = build_report(
        args=args,
        metadata=metadata,
        status=status,
        spikes=spikes,
        fallback_rows=fallback_rows,
        timers=timers,
        threads=threads,
        findings=findings,
        counters=counters,
        artifacts={
            "metadata": str(args.metadata),
            "analysis_log": str(args.out / "analysis.log"),
            "unreal_insights_log": str(insights_log),
            "timer_statistics_csv": str(timer_csv),
            "threads_csv": str(threads_csv),
            "timers_csv": str(csv_dir / "Timers.csv"),
            "counters_csv": str(csv_dir / "Counters.csv"),
            "game_stats_json": str(game_stats_path),
            "native_evidence_json": str(args.native_evidence) if args.native_evidence else "",
            "evidence_database": str(evidence_database),
            "baseline": str(baseline_path) if baseline_path else "",
            "network_summary_json": str(network_summary_path),
            "network_samples": str(network_path) if network_path else "",
            "telemetry_events": str(telemetry_path) if telemetry_path else "",
            "agent_overview_json": str(args.out / "agent_overview.json"),
            "evidence_index_json": str(args.out / "evidence_index.json"),
            "metric_catalog_json": str(args.out / "metric_catalog.json"),
            **network_csv,
        },
        coverage=coverage,
        metrics=metrics,
        frame_attribution=frame_attribution,
        regression=regression,
        ci_gates=ci_gates,
        network=network,
    )
    report["capture_window"] = capture_window
    report["scenario_bookmarks"] = [row for row in native.get("bookmarks", []) if isinstance(row, dict)][:200]
    # Scopes that stay open for seconds (scheduler loops, thread lifetimes) would top this table without being frame costs.
    report["whole_session_scope_costs"] = sorted([row for row in native.get("timing_scope_totals", []) if isinstance(row, dict)
                                                  and (float_or_none(row.get("max_inclusive_ms")) or 0.0) < 5000.0],
                                                 key=lambda row: float_or_none(row.get("exclusive_ms")) or 0.0, reverse=True)[:100]
    report["whole_session_scope_coverage"] = native.get("timing_scope_summary", {})
    scope_rows = native.get("timing_scope_totals", [])
    if scope_rows:
        scope_path = args.out / "timing_scope_totals.csv"
        fields = sorted({key for row in scope_rows if isinstance(row, dict) for key in row})
        with scope_path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=fields)
            writer.writeheader()
            writer.writerows(row for row in scope_rows if isinstance(row, dict))
        report["artifacts"]["timing_scope_totals_csv"] = str(scope_path)

    events_path = Path(str(metadata["events_file"])).resolve() if metadata.get("events_file") else None
    engine_events = load_ndjson(events_path, log) if events_path else []
    report["studies"], study_rows = build_studies(native, capture_window, frame_attribution, args.hitch_threshold_ms,
                                                  engine_events, counters, telemetry_events, metadata, compute_time_alignment(native, metadata),
                                                  args.post_gc_window_seconds, cache_state, cook)
    report["artifacts"]["share_summary_json"] = str(args.out / "share_summary.json")
    report["studies"]["profile"] = metadata.get("capture_profile_name") or metadata.get("capture_profile")
    report["studies"]["dropped_screenshot_requests"] = metadata.get("dropped_screenshot_requests")
    report["studies"]["dropped_event_rows"] = metadata.get("dropped_event_rows")
    try:
        brief_md, brief_json = write_llm_brief(
            args.out, report=report, native=native, metadata=metadata, runtime_context=runtime_context,
            frame_samples=frame_samples or fallback_rows, counters=counters, events=engine_events, network_samples=network_samples,
            self_events=self_events, capture_window=capture_window,
            hitch_threshold_ms=args.hitch_threshold_ms, frame_budget_ms=args.frame_budget_ms)
        report["artifacts"]["llm_brief_md"] = str(brief_md)
        report["artifacts"]["llm_brief_json"] = str(brief_json)
        if events_path:
            report["artifacts"]["engine_events"] = str(events_path)
        log.write(f"wrote {brief_md}")
    except Exception as error:  # The brief is a view; never lose the other reports because of it.
        log.write(f"llm brief failed: {type(error).__name__}: {error}")

    findings_json = args.out / "findings.json"
    findings_md = args.out / "findings.md"
    bundle = finalize_agent_contract(report, native, metadata, {
        **study_rows,
        # The fallback stream is the same file as the frame samples in current captures; store it once.
        "runtime_frame_samples": frame_samples, "regular_fallback_samples": [] if frame_samples and fallback_path and metadata.get("frame_samples_file") and Path(str(metadata["frame_samples_file"])).resolve() == fallback_path else fallback_rows,
        "runtime_counters": counters,
        "runtime_network_samples": runtime_rows, "runtime_network_drivers": runtime_drivers,
        "network_runtime_connection_summaries": network.get("runtime_connections", []),
        "spikes": spikes, "runtime_context": runtime_context, "telemetry_events": telemetry_events,
        "runtime_collector_catalog": declared_catalog,
        # Native windowed totals already carry these timers; exported rows collapse by name (three "Frame" timers become one).
        "timer_statistics": exported_timers if not native_timing else [], "thread_summary": threads,
    })
    temporary_database = evidence_database.with_name(f".evidence.{report['report_generation_id']}.sqlite.tmp")
    try:
        write_evidence_database(temporary_database, {**native, "runtime_network_samples": runtime_rows, "runtime_network_drivers": runtime_drivers}, report)
        persist_agent_contract(temporary_database, report, bundle)
        temporary_database.replace(evidence_database)
    finally:
        temporary_database.unlink(missing_ok=True)
    # Metric records live in evidence.sqlite (metric_records) once persisted; embedded they made findings.json
    # about 11 MB per minute of capture, which the editor's report view parses on the game thread.
    report["metric_records"] = {"count": len(report.get("metric_records") or []), "stored_in": "evidence.sqlite table metric_records"}

    # Different scenarios can normalize to the same filename. An advisory run must
    # never replace a reference that the comparison itself rejected.
    if args.update_baseline:
        regression["baseline_updated"] = False
        if args.ci:
            log.write("baseline update skipped because CI comparisons are read-only")
        elif not baseline_path or regression["status"] not in {"missing", "compared"}:
            log.write("baseline update skipped because comparison is disabled or the capture context is incompatible")
        elif "scenario" in report["comparison_readiness"]["unknown_required_fields"]:
            log.write("baseline update skipped because the scenario is unknown")
        else:
            baseline_payload = {
                "schema_version": SCHEMA_VERSION,
                "updated_at": utc_now_iso(),
                "scenario": metrics["capture_context"]["scenario"],
                "trace": str(args.trace),
                "metrics": metrics,
            }
            atomic_write_json(baseline_path, baseline_payload)
            regression["baseline_updated"] = True
            log.write(f"updated baseline {baseline_path}")
        bundle["overview"]["regression"]["baseline_updated"] = regression["baseline_updated"]

    # Re-render after database/baseline generation so every referenced artifact is guaranteed to exist.
    atomic_write_json(network_summary_path, {**network, "report_generation_id": report["report_generation_id"], "session_id": report["context"]["session_id"]})
    dashboard = dashboard_projection(report)
    dashboard["budget_sources"] = [
        {"metric_id": row["metric_id"], "unit": row["unit"], "value": row["value"],
         "status": row["status"], "window": row["window"], "collector": row["source"]["collector_id"]}
        for row in bundle["overview"]["metrics"]
        if row["metric_id"] in {"frame.duration.p99", "frame.hitch.rate", "memory.growth"} or row["metric_id"].startswith("network.peak_")
    ]
    bundle["overview"]["dashboard"] = dashboard
    atomic_write_json(args.out / "share_summary.json", share_summary(report))
    atomic_write_json(findings_json, report)
    findings_md.write_text(render_markdown(report), encoding="utf-8")
    publish_agent_contract(args.out, bundle)
    log.write(f"wrote {findings_json}")
    log.write(f"wrote {findings_md}")
    if args.ci and not ci_gates.get("passed", True):
        log.write("one or more CI performance gates failed")
        return 10
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
