"""Run the matching editor's PerfSentinel extractor and check a completed PlanTrial inventory run."""
import argparse
from contextlib import closing
import json
import math
import os
from pathlib import Path
import re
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


def check_asset_links(events, run_id, phases):
    # The two Harbor phases share a hold. A release followed by a pause creates two holds.
    keys = list(dict.fromkeys(row["transition"] for row in phases))
    requests = [row for row in events if row.get("stage") == "Requested" and row.get("group") == "PlanInventory"]
    if len(requests) != len(keys):
        raise ValueError("Inventory request count and captured transitions disagree")
    for step, (request, key) in enumerate(zip(requests, keys), 1):
        if (request.get("playtest") != run_id or request.get("step") != step
                or key != f"I1_A{request['attempt']}_T{request['transitionId']}"):
            raise ValueError("Inventory request and PerfSentinel transition disagree")


def check_asset_counters(db, session_id, hold_count):
    # Other groups may also report events. Check the minimum population for the confirmed holds.
    counts = dict(db.execute(
        "SELECT metric_id, SUM(value) FROM metric_records WHERE session_id=? AND domain='FoundationAssets' "
        "AND metric_id IN ('RequestCount','ReadyCount','LeaseReleaseCount') GROUP BY metric_id", (session_id,)))
    if len(counts) != 3 or any(value is None or value < hold_count for value in counts.values()):
        raise ValueError("Missing Foundation request, ready or lease-release telemetry")


def check_report(report, metadata, asset_trace=None):
    findings = read(report / "findings.json")
    context = findings["context"]
    if any(context.get(key) != metadata[key] for key in ("run_id", "session_id", "process_role")):
        raise ValueError("PerfSentinel report belongs to another capture")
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
        if asset_trace:
            check_asset_links(read(asset_trace)["events"], metadata["run_id"], phases)
            check_asset_counters(db, metadata["session_id"], len({row["transition"] for row in phases}))
    window = findings.get("capture_window", {})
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
    args = parser.parse_args()
    if not re.fullmatch(r"Run_[0-9a-f]{32}", args.run_id):
        parser.error("Expected a run_playtest.py run ID")
    project = args.project.resolve(strict=True)
    saved = (args.saved or project.parent / "Saved").resolve(strict=True)
    run = saved / "ExtendedDebug" / "Runs" / args.run_id
    result = read(run / "result.json")
    paths = list((saved / "PerfSentinel" / args.run_id).glob("*/*.metadata.json"))
    if len(paths) != 1:
        raise ValueError("Missing or ambiguous PerfSentinel capture")
    metadata = read(paths[0])
    trace = paths[0].with_name(paths[0].name.removesuffix(".metadata.json") + ".utrace")
    if (result.get("run_id") != args.run_id or result.get("complete") is not True or result.get("outcome") != "passed"
            or metadata.get("scenario") not in SCENARIOS or result["scenario"]["id"] != metadata["scenario"]
            or metadata.get("run_id") != args.run_id or metadata.get("process_role") != "standalone"
            or not metadata.get("session_id") or metadata.get("duration_seconds", 0) <= 0
            or not trace.stat().st_size or Path(metadata["trace_file"]).resolve() != trace.resolve()):
        raise ValueError("Expected a passing standalone inventory test and its matching capture")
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
        subprocess.run([sys.executable, "-B", str(analyzer), "--trace", str(trace), "--metadata", str(paths[0]),
                        "--native-evidence", str(evidence), "--out", str(report), "--frame-budget-ms",
                        str(budgets["frame_budget_ms"]), "--hitch-threshold-ms", threshold],
                       check=True, timeout=1200, stdout=log, stderr=subprocess.STDOUT)
    check_report(report, metadata, run / "asset-trace.json" if result.get("asset_trace") else None)


if __name__ == "__main__":
    main()
