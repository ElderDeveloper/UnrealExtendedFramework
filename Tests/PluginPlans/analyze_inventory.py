"""Run the matching editor's PerfSentinel extractor and check a completed PlanTrial inventory run."""
import argparse
from contextlib import closing
import json
import math
import os
from pathlib import Path
import re
import runpy
import sqlite3
import subprocess
import sys

import validate


SCENARIOS = {
    "InventorySameMap": [("same_map", True)],
    "InventoryMenu": [("same_map", True)],
    "InventoryHoldLifecycle": [("same_map", False), ("same_map", True)],
    "InventoryHarbor": [("map_load", True), ("post_load", True)],
}


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def check_phases(scenario, phases):
    expected = SCENARIOS[scenario]
    if len(phases) != len(expected):
        raise ValueError(f"Expected {len(expected)} phases for {scenario}, found {len(phases)}")
    for row, (phase, timeout) in zip(phases, expected):
        if (row.get("status") != "complete" or row.get("phase") != phase or not row.get("transition")
                or row.get("framework_timeout_reported") is not timeout
                or "missing_capture_stop" in row.get("issues", ())):
            raise ValueError(f"Incomplete or unrelated {phase} markers")
        for key in ("duration_ms", "inventory_overlap_ms"):
            value = row.get(key)
            if type(value) not in (float, int) or not math.isfinite(value) or value <= 0:
                raise ValueError(f"Missing {phase} {key}")
    if scenario == "InventoryHarbor":
        travel, ready = phases
        if (travel["transition"] != ready["transition"] or travel.get("end_seconds") is None
                or travel["end_seconds"] != ready.get("start_seconds")):
            raise ValueError("Harbor phases must share the same transition and map-loaded boundary")
    if scenario == "InventoryHoldLifecycle" and phases[0]["transition"] == phases[1]["transition"]:
        raise ValueError("Releasing and pausing must use distinct transitions")


def read_inventory(project, saved, run_id, require_assets):
    # Use the same verifier and Foundation reader shipped with this project. Never load code from Saved.
    runner = runpy.run_path(str(project.parent / "Plugins/UnrealExtendedDebug/Scripts/run_playtest.py"))
    run = saved / "ExtendedDebug" / "Runs" / run_id
    result = runner["read_json"](run / "result.json", 4 * 1024 * 1024)
    scenario = result["scenario"]["id"]
    if (result.get("run_id") != run_id or result.get("complete") is not True
            or result.get("outcome") != "passed" or scenario not in SCENARIOS):
        raise ValueError("Expected a passing standalone inventory test")
    path, trace, metadata = runner["verify_capture"](saved, run_id, scenario)
    requests = None
    if require_assets or "asset_trace" in result or (run / "asset-trace.json").exists():
        requests = runner["verify_asset_trace"](result, run, run_id, inventory_example=True, capture=metadata)
    return path, trace, metadata, requests


def check_asset_links(requests, metadata, phases, window):
    # Both Harbor phases share a hold. A release followed by a pause creates two holds.
    keys = list(dict.fromkeys(row["transition"] for row in phases))
    if len(requests) != len(keys):
        raise ValueError("Inventory request count and captured transitions disagree")
    # The perf report uses trace seconds. Anchor platform seconds at CaptureStart and
    # use the stop bookmark to measure uncertainty, as in PerfSentinel's alignment.
    start, stop = window.get("capture_start_seconds"), window.get("capture_stop_seconds")
    if (not all(type(t) in (int, float) and math.isfinite(t) for t in (start, stop))
            or not 0 <= start < stop):
        raise ValueError("Missing or reversed trace clock anchors")
    offset = start - metadata["capture_start_bookmark_platform_seconds"]
    uncertainty = max(.001, abs(stop - metadata["capture_stop_bookmark_platform_seconds"] - offset))
    for step, (request, key) in enumerate(zip(requests, keys), 1):
        if (request["playtest"] != metadata["run_id"] or request["step"] != step
                or key != f"I1_A{request['attempt']}_T{request['transitionId']}"):
            raise ValueError("Inventory request and PerfSentinel transition disagree")
        # Harbor requests the texture before TravelStart, inside InventorySync.
        stamp = request["platformSeconds"] + offset
        for phase in phases:
            if phase["transition"] != key:
                continue
            marks = phase.get("marker_times", {})
            begin, end = marks.get("InventorySyncStart"), marks.get("InventorySyncEnd")
            if (not all(isinstance(mark, list) and len(mark) == 1 and type(mark[0]) in (int, float)
                        and math.isfinite(mark[0]) for mark in (begin, end))
                    or not start <= begin[0] < end[0] <= stop or uncertainty >= end[0] - begin[0]
                    or not begin[0] - uncertainty <= stamp <= end[0] + uncertainty):
                raise ValueError("Inventory request does not match the recorded InventorySync interval")


def check_report(report, metadata, requests=None):
    findings = read(report / "findings.json")
    context = findings["context"]
    if any(context.get(key) != metadata[key] for key in ("run_id", "session_id", "process_role")):
        raise ValueError("PerfSentinel report belongs to another capture")
    if requests is not None:
        clock = context.get("clock", {})
        if (context.get("process_id") != metadata["process_id"]
                or context.get("build_id") != (metadata["build_id"] or "unknown")
                or clock.get("timebase") != "process_platform_seconds"
                or clock.get("local_clock_monotonic_seconds") != metadata["local_clock_monotonic_seconds"]):
            raise ValueError("PerfSentinel identity or clock belongs to another capture")
    for name in ("llm_brief.md", "share_summary.json", "agent_overview.json", "metric_catalog.json"):
        if not (report / name).stat().st_size:
            raise ValueError(f"Empty {name}")
    with closing(sqlite3.connect((report / "evidence.sqlite").as_uri() + "?mode=ro", uri=True)) as db:
        metrics = db.execute("SELECT COUNT(*) FROM metric_records WHERE session_id=?",
                             (metadata["session_id"],)).fetchone()[0]
        if not metrics:
            raise ValueError("No metrics retained for this capture")
        phases = [json.loads(row[0]) for row in db.execute(
            "SELECT row_json FROM evidence_items WHERE table_name='transition_phases' AND run_id=? "
            "AND session_id=? ORDER BY start_seconds", (metadata["run_id"], metadata["session_id"]))]
        check_phases(metadata["scenario"], phases)
    window = findings.get("capture_window", {})
    if requests is not None:
        check_asset_links(requests, metadata, phases, window)
    if not window.get("frames_analyzed"):
        print("No in-focus frames analyzed. Do not infer frame times or hitch rates.")
    print(f"{metadata['run_id']}  {metadata['scenario']}  {metrics} metric records")
    for phase in phases:
        print(phase["transition"], phase["phase"], phase["duration_ms"], "ms",
              phase["frame_count"], "frames", "InventorySync", phase["inventory_overlap_ms"], "ms")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine-root", type=Path, required=True)
    parser.add_argument("--project", type=Path, required=True)
    parser.add_argument("--saved", type=Path, help="Packaged game's Saved directory, if applicable")
    parser.add_argument("--run-id", required=True, help="Run_... printed by run_playtest.py")
    parser.add_argument("--out", type=Path, required=True, help="A new output directory")
    parser.add_argument("--require-assets", action="store_true",
                        help="Require matching Foundation asset evidence for every inventory hold")
    args = parser.parse_args()
    if not re.fullmatch(r"Run_[0-9a-f]{32}", args.run_id):
        parser.error("Expected a run_playtest.py run ID")
    project = args.project.resolve(strict=True)
    saved = (args.saved or project.parent / "Saved").resolve(strict=True)
    path, trace, metadata, requests = read_inventory(project, saved, args.run_id, args.require_assets)
    engine = args.engine_root.resolve(strict=True) / "Engine"
    version = read(engine / "Build" / "Build.version")
    if not metadata["engine_version"].startswith(f"{version['MajorVersion']}.{version['MinorVersion']}."):
        raise ValueError("Editor version does not match this trace")
    editor = validate.host_tools(engine)[2]
    analyzer = project.parent / "Plugins/UnrealExtendedPerfSentinel/Scripts/perf_sentinel_analyze.py"
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    evidence, report = out / "native_evidence.json", out / "report"
    budgets = metadata["budgets"]
    threshold = str(float(budgets["hitch_threshold_ms"]))
    command = [str(editor), str(project), "-run=PerfSentinelAnalyze", "-unattended", "-NullRHI", "-nosplash",
               "-nop4", "-NoSaveConfig", "-stdout", "-FullStdOutLogOutput", f"-Trace={trace}", f"-Out={evidence}",
               f"-HitchThresholdMs={threshold}"]
    with (out / "extract.log").open("wb") as log:
        subprocess.run(validate.windows_editor_command(command) if os.name == "nt" else command,
                       check=True, timeout=1200, stdout=log, stderr=subprocess.STDOUT)
    with (out / "analysis.log").open("wb") as log:
        subprocess.run([sys.executable, "-B", str(analyzer), "--trace", str(trace), "--metadata", str(path),
                        "--native-evidence", str(evidence), "--out", str(report), "--frame-budget-ms",
                        str(budgets["frame_budget_ms"]), "--hitch-threshold-ms", threshold],
                       check=True, timeout=1200, stdout=log, stderr=subprocess.STDOUT)
    check_report(report, metadata, requests)


if __name__ == "__main__":
    main()
