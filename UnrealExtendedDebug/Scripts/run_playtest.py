"""Launch an isolated Development game and verify only this invocation's report."""

import argparse
import json
import math
from pathlib import Path
import re
import runpy
import subprocess
import sys
import uuid


class InvalidReport(ValueError):
    pass


def require(ok, message):
    if not ok:
        raise InvalidReport(message)


def identifier(text):
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]{0,63}", text):
        raise argparse.ArgumentTypeError("Use a short ASCII identifier")
    return text


def unique_keys(pairs):
    result = {}
    for key, value in pairs:
        require(key not in result, "Duplicate JSON key")
        result[key] = value
    return result


def json_number(token):
    # UE stores JSON numbers as doubles and can emit whole numbers as 1.0.
    value = float(token)
    require(math.isfinite(value), "Nonfinite JSON number")
    return int(value) if value.is_integer() else value


def read_json(path, limit):
    with path.open("rb") as stream:
        data = stream.read(limit + 1)
    require(0 < len(data) <= limit, "Empty or oversized JSON document")
    value = json.loads(data.decode("utf-8-sig"), object_pairs_hook=unique_keys,
                       parse_float=json_number, parse_constant=json_number)
    require(isinstance(value, dict), "Expected a JSON object")
    return value


def equivalent(left, right):
    """Treat JSON booleans and numbers separately, including nested checks."""
    if isinstance(left, dict):
        return (isinstance(right, dict) and left.keys() == right.keys()
                and all(equivalent(value, right[key]) for key, value in left.items()))
    if isinstance(left, list):
        return (isinstance(right, list) and len(left) == len(right)
                and all(equivalent(a, b) for a, b in zip(left, right)))
    return type(left) is type(right) and left == right


def verify(report, plan, run_id, exit_code, door_fault=False, windows_game=False):
    require(type(report.get("schema")) is int and report["schema"] == 1
            and report.get("complete") is True and report.get("run_id") == run_id, "Incomplete or stale result")
    require(equivalent(report.get("scenario"), plan), "Wrong scenario in result")
    require(all(isinstance(report.get(k), str) and report[k].strip() for k in ("platform", "build", "engine")),
            "Missing build conditions")
    outcome = report.get("outcome")
    # Windows standalone and packaged games can exit 0 after RequestExitWithStatus(false, 1).
    # Only the injected demo has an independently verifiable mismatch down to the exact observation.
    # UE 5.8 reports WindowsEditor when launched with UnrealEditor -game.
    graceful_fault = (windows_game and report["platform"] in ("Windows", "WindowsEditor") and door_fault
                      and exit_code == 0 and outcome == "mismatch")
    require(outcome in ("passed", "mismatch", "rejected", "timeout")
            and (exit_code == int(outcome != "passed") or graceful_fault),
            f"Unexpected result {outcome!r} or process exit code {exit_code}")
    require(type(report.get("player")) is int and report["player"] == 0
            and type(report.get("seed")) is int and -(2**31) <= report["seed"] < 2**31
            and equivalent(report["seed"], plan.get("seed", report["seed"])), "Wrong run conditions")
    if door_fault:
        require(plan["id"] == "DepotDoor" and plan["repeats"] == 3 and len(plan["steps"]) == 2
                and equivalent(plan["steps"][1]["expect"], {"KeyCount": 0, "Door.Open": True}),
                "Unexpected fault injection plan")
        require(report.get("first_mismatch") == "Attempt 2, block 2, Door.Open expected true, observed false",
                "Missing injected door failure")
    if outcome == "passed":
        require(report.get("first_mismatch") == "", "Successful run reported a mismatch")

    timeline = report.get("timeline")
    dropped = report.get("dropped_events")
    require(type(dropped) is int and dropped >= 0 and isinstance(timeline, list) and 0 < len(timeline) <= 2048
            and (not dropped or len(timeline) == 2048), "Missing or truncated timeline")
    for sequence, event in enumerate(timeline, dropped + 1):
        require(isinstance(event, dict) and type(event.get("sequence")) is int and event["sequence"] == sequence,
                "Out-of-order timeline")
    require((dropped or timeline[0].get("event") == "start" and timeline[0].get("field") == plan["id"])
            and timeline[-1].get("event") == "finish" and timeline[-1].get("field") == outcome,
            "Missing start or terminal event")

    attempts = report.get("attempts")
    require(isinstance(attempts, list) and len(attempts) == plan["repeats"] and attempts, "Missing attempts")
    first_failure = None
    for index, attempt in enumerate(attempts, 1):
        status = attempt.get("outcome")
        require(type(attempt.get("attempt")) is int and attempt["attempt"] == index and attempt.get("cleaned") is True
                and status in ("passed", "mismatch", "rejected", "timeout"), "Invalid or unclean attempt")
        if status != "passed" and first_failure is None:
            first_failure = status
        if door_fault:
            require(status == ("mismatch" if index == 2 else "passed"), "Wrong faulted attempt")
        steps = attempt.get("steps")
        # Failed attempts stop immediately after the first failing block.
        require(isinstance(steps, list) and 0 < len(steps) <= len(plan["steps"])
                and (status != "passed" and not door_fault or len(steps) == len(plan["steps"])),
                "Missing scenario steps")
        for number, (step, expected) in enumerate(zip(steps, plan["steps"]), 1):
            step_outcome = status if number == len(steps) else "passed"
            require(type(step.get("step")) is int and step["step"] == number
                    and step.get("outcome") == step_outcome, "Unexpected or skipped block")
            checks = step.get("checks")
            require(isinstance(checks, dict) and checks.keys() == expected["expect"].keys() and checks,
                    "Missing checks")
            different = False
            for key, value in expected["expect"].items():
                check = checks[key]
                require(isinstance(check, dict) and "observed" in check and equivalent(check.get("expected"), value),
                        "Missing or changed expectation")
                actual = check["observed"]
                require(actual is None or type(actual) is type(value), "Unexpected observation type")
                different |= not equivalent(actual, value)
                if door_fault or step_outcome == "passed":
                    injected = door_fault and index == 2 and number == 2 and key == "Door.Open"
                    require(equivalent(actual, False if injected else value), "Observation mismatch")
            if step_outcome == "mismatch":
                require(different and report.get("first_mismatch"), "Failure lacks a mismatched observation")
    require((first_failure or "passed") == outcome, "Run outcome disagrees with attempts")
    return int(outcome != "passed")


def verify_capture(saved, run_id, scenario, expected_rhi=None):
    # Check only the invocation's directory. Never follow an arbitrary metadata path to a trace.
    folder = saved / "PerfSentinel" / run_id
    metadata = list(folder.glob("*/*.metadata.json"))
    require(len(metadata) == 1, "Missing or ambiguous PerfSentinel capture")
    data = read_json(metadata[0], 4 * 1024 * 1024)
    trace = metadata[0].with_name(metadata[0].name[:-len(".metadata.json")] + ".utrace")
    require(data.get("run_id") == run_id and data.get("scenario") == scenario
            and data.get("process_role") == "standalone"
            and isinstance(data.get("session_id"), str) and data["session_id"].strip()
            and type(data.get("duration_seconds")) in (float, int) and data["duration_seconds"] > 0
            and trace.is_file() and trace.stat().st_size > 0
            and Path(data.get("trace_file", "")).resolve() == trace.resolve(), "Incomplete or unrelated trace")
    if expected_rhi:
        context = read_json(trace.with_name("runtime_context.json"), 4 * 1024 * 1024)
        require(context.get("session") == trace.stem and context.get("rhi") == expected_rhi,
                f"Capture did not confirm {expected_rhi} for this session")
    print("PerfSentinel", metadata[0], flush=True)
    return metadata[0], trace, data


def verify_trace(report, folder, run_id):
    info = report.get("gameplay_trace")
    require(isinstance(info, dict) and info.get("file") == "gameplay-trace.json",
            "Missing Gameplay Event Inspector artifact")
    # Read a fixed sibling only. A report cannot point the runner to an arbitrary file.
    path = folder / "gameplay-trace.json"
    trace = read_json(path, 16 * 1024 * 1024)
    events = trace.get("events")
    require(equivalent(trace.get("version"), 1) and isinstance(events, list) and 0 < len(events) <= 1024
            and equivalent(info.get("rows"), len(events))
            and type(info.get("dropped")) is int and info["dropped"] >= 0
            and equivalent(trace.get("dropped"), info["dropped"]), "Invalid gameplay trace counts or version")
    for row in events:
        require(isinstance(row, dict) and row.get("playtest") == run_id
                and row.get("scope", "Game") == "Game"
                and type(row.get("attempt")) is int and 0 <= row["attempt"] <= report["scenario"]["repeats"]
                and type(row.get("step")) is int and 0 <= row["step"] <= len(report["scenario"]["steps"]),
                "Wrong gameplay trace context")
    require(events[-1].get("stage") == "Playtest.Finish"
            and events[-1].get("detail", "").split(" ", 1)[0] == report["outcome"],
            "Missing or inconsistent gameplay trace finish")
    print(path, len(events), "rows,", info["dropped"], "dropped")


def foundation_usage(trace):
    # Use the matching sibling plugin in a checkout or a copied project's Plugins directory.
    # No dependency on the optional reader for playtests that do not request an asset trace.
    scripts = Path(__file__).resolve().parents[2] / "UnrealExtendedFoundation" / "Scripts"
    require(all((scripts / name).is_file() for name in ("ef_asset_usage.py", "ef_asset_cook.py")),
            f"Missing Foundation asset reader in {scripts}")
    previous = sys.modules.pop("ef_asset_cook", None)
    sys.path.insert(0, str(scripts))
    try:
        reader = runpy.run_path(str(scripts / "ef_asset_usage.py"))
        return reader["runtime_usage"](trace)
    finally:
        sys.path.pop(0)
        sys.modules.pop("ef_asset_cook", None)
        if previous is not None:
            sys.modules["ef_asset_cook"] = previous


def verify_asset_capture(rows, capture):
    # The loader's session identifies its game instance. captureSessionId identifies the recorder.
    origin = capture.get("local_clock_monotonic_seconds")
    start = capture.get("capture_start_bookmark_platform_seconds")
    stop = capture.get("capture_stop_bookmark_platform_seconds")
    require(all(type(t) in (int, float) and math.isfinite(t) for t in (origin, start, stop))
            and 0 <= origin <= start < stop, "Missing or reversed capture clock anchors")
    require(type(capture.get("process_id")) is int and capture["process_id"] > 0
            and isinstance(capture.get("build_id"), str), "Missing capture identity")
    # A blank recorder build ID permits Foundation's launch ID. Never mix builds within a run.
    build = capture["build_id"] or rows[0].get("buildId")
    require(isinstance(build, str), "Missing Foundation build identity")
    previous = start
    for row in rows:
        require(row["runId"] == capture["run_id"] and row.get("captureSessionId") == capture["session_id"]
                and equivalent(row.get("processId"), capture["process_id"])
                and row.get("buildId") == build, "Inventory assets belong to another capture")
        # Foundation validates nonnegative, finite timestamps. Do not compare against wall-clock duration.
        require(row.get("timebase") == "process_platform_seconds" and "captureElapsedSeconds" in row
                and "platformSeconds" in row and previous <= row["platformSeconds"] <= stop
                and abs(row["platformSeconds"] - origin - row["captureElapsedSeconds"]) <= 0.001,
                "Inventory asset timestamps disagree with the capture")
        previous = row["platformSeconds"]


def verify_inventory_assets(events, scenario, capture=None):
    """PlanTrial requests one engine texture at the start of every inventory hold."""
    rows = [row for row in events if row.get("group") == "PlanInventory"]
    require(type(scenario.get("repeats")) is int and scenario["repeats"] > 0
            and isinstance(scenario.get("steps"), list) and scenario["steps"]
            and len(rows) == 3 * scenario["repeats"] * len(scenario["steps"]),
            "Missing or extra PlanInventory events")
    seen_requests = set()
    seen_transitions = set()
    for index in range(len(rows) // 3):
        attempt, step = divmod(index, len(scenario["steps"]))
        batch = rows[index * 3:index * 3 + 3]
        request, completion, release = batch
        request_id = request["requestId"]
        transition = request.get("transitionId")
        require([row["stage"] for row in batch] == ["Requested", "Completed", "Released"]
                and all(row["attempt"] == attempt + 1 and row["step"] == step + 1 and row["requestId"] == request_id
                        and row.get("transitionId") == transition and row.get("runId") == row["playtest"]
                        for row in batch)
                and request_id not in seen_requests and isinstance(transition, str)
                and re.fullmatch(r"[1-9][0-9]*", transition) and transition not in seen_transitions,
                "Wrong inventory request, transition or step")
        seen_requests.add(request_id)
        seen_transitions.add(transition)
        require(all(len(row["items"]) == 1 and row["items"][0].get("required") is True and
                    row["items"][0].get("path") == "/Engine/EngineResources/DefaultTexture.DefaultTexture"
                    for row in batch)
                and completion.get("code") == "Ready" and completion["items"][0].get("code") == "Ready"
                and release.get("code") == "Explicit" and release["items"][0].get("code") == "Ready"
                and request.get("leaseId") == "0" and completion.get("leaseId") == release.get("leaseId") == request_id,
                "Inventory texture did not resolve and release its lease")
    if capture is not None:
        verify_asset_capture(rows, capture)
    return rows[::3]


def verify_asset_trace(report, folder, run_id, inventory_example=False, capture=None):
    info = report.get("asset_trace")
    require(isinstance(info, dict) and info.get("file") == "asset-trace.json",
            "Missing tracked asset artifact")
    path = folder / "asset-trace.json"
    trace = read_json(path, 4 * 1024 * 1024)
    usage = foundation_usage(trace)
    events = usage["events"]
    # A custom scenario or DepotDoor can legitimately issue no tracked asset requests.
    require(len(events) <= 256 and equivalent(info.get("rows"), len(events))
            and type(info.get("dropped")) is int and info["dropped"] >= 0
            and equivalent(trace.get("droppedEvents"), info["dropped"]), "Invalid asset trace counts")
    session = None
    for row in events:
        require(row.get("playtest") == run_id
                and type(row.get("attempt")) is int and 0 <= row["attempt"] <= report["scenario"]["repeats"]
                and type(row.get("step")) is int and 0 <= row["step"] <= len(report["scenario"]["steps"])
                and (row["attempt"] or not row["step"]), "Wrong asset trace context")
        require(row.get("stage") in ("Requested", "Completed", "Released", "Abandoned")
                and isinstance(row.get("session"), str) and row["session"].strip()
                and row["session"] == (session or row["session"])
                and re.fullmatch(r"[1-9][0-9]*", row.get("requestId", "")), "Invalid asset request or session")
        session = row["session"]
        require(len(row["items"]) <= 64 and "totalItems" in row and "omittedItems" in row,
                "Invalid asset item counts")
    requests = None
    if inventory_example:
        require(not usage["gaps"], "Incomplete inventory asset trace")
        requests = verify_inventory_assets(events, report["scenario"], capture)
    print(path, len(events), "events,", info["dropped"], "dropped")
    return requests


def launch(args):
    root = args.saved.resolve() / "ExtendedDebug"
    scenario = root / "Scenarios" / (args.scenario + ".json")
    if args.depot_example:
        require(args.scenario == "DepotDoor" and args.map == "L_DepotTest", "Unexpected demo map or scenario")
    if args.inventory_example:
        require(args.scenario in ("InventorySameMap", "InventoryMenu", "InventoryHarbor", "InventoryHoldLifecycle") and args.map == "L_Menu",
                "Unexpected inventory map or scenario")
    require(not args.inject_door_fault or args.depot_example, "Fault injection requires the demo")
    require(not args.capture or args.inventory_example, "Capture requires the PlanTrial inventory example")
    require(not args.rhi or (args.capture and sys.platform == "win32" and not args.editor_project),
            "An explicit Direct3D version is only for packaged Windows inventory captures")
    if args.depot_example or args.inventory_example:
        fixture = Path(__file__).resolve().parents[1] / "Tests" / "Fixtures" / scenario.name
        if not scenario.exists():
            scenario.parent.mkdir(parents=True, exist_ok=True)
            with scenario.open("xb") as stream:
                stream.write(fixture.read_bytes())
    plan = read_json(scenario, 16384)
    if args.depot_example or args.inventory_example:
        require(equivalent(plan, read_json(fixture, 16384)),
                "Saved scenario differs from the selected example. Use a fresh Saved directory or a custom scenario.")
    require(plan["id"] == args.scenario and plan["map"] == args.map, "Wrong test map or scenario")
    # The runtime omits optional defaults when serializing the validated plan.
    for step in plan["steps"]:
        if step.get("wait") is False:
            del step["wait"]
    run_id = "Run_" + uuid.uuid4().hex
    folder = root / "Runs" / run_id
    require(not folder.exists(), "Run folder already exists")
    command = [str(args.executable.resolve(strict=True))]
    if args.editor_project:
        project = args.editor_project.resolve(strict=True)
        require(project.suffix.lower() == ".uproject" and project.is_file(), "Invalid editor game project")
        command.extend([str(project), args.map, "-game", "-windowed", "-NoSaveConfig"])
    else:
        command.append(args.map)
        if args.depot_example or args.inventory_example:
            command.extend(["-windowed", "-NoSaveConfig"])
    command.extend(["-unattended", "-nosplash", "-EDbgScenario=" + args.scenario, "-EDbgRunId=" + run_id, "-EDbgQuit"])
    if args.depot_example:
        command.append("-EDbgDepotExample")
    if args.inventory_example:
        command.append("-PlanInventory")
    if args.capture:
        require(not (root.parent / "PerfSentinel" / run_id).exists(), "Trace folder already exists")
        command.extend(["-PlanInventoryCapture", "-PerfSentinelRunId=" + run_id, "-PerfSentinelRole=standalone",
                        "-tracetailmb=0"])
        if args.rhi:
            command.append("-dx12" if args.rhi == "D3D12" else "-dx11")
        # The game starts this trace mid-session. UE 5.6 cannot restore earlier metadata stacks.
        settings = "[/Script/UnrealExtendedPerfSentinel.PerfSentinelSettings]:"
        overrides = [settings + "CaptureProfile=LightweightBaseline"]
        if args.asset_trace:
            overrides.append("[/Script/ExtendedFoundation.EFAssetSettings]:bEnableAssetMetrics=True")
        command.append("-ini:Game:" + ",".join(overrides))
    if args.inject_door_fault:
        command.append("-EDbgDoorFault")
    if args.gameplay_trace:
        command.append("-EDbgGameplayTrace")
    if args.asset_trace:
        command.append("-EDbgAssetTrace")
    print("Starting", run_id, flush=True)
    result = subprocess.run(command, timeout=args.timeout, check=False)
    report_path = folder / "result.json"
    report = read_json(report_path, 4 * 1024 * 1024)
    status = verify(report, plan, run_id, result.returncode, args.inject_door_fault,
                    windows_game=sys.platform == "win32")
    capture = None
    if args.capture:
        _, _, capture = verify_capture(root.parent, run_id, args.scenario, args.rhi)
    if args.gameplay_trace:
        verify_trace(report, folder, run_id)
    if args.asset_trace:
        verify_asset_trace(report, folder, run_id, args.inventory_example, capture)
    print(report_path, report["outcome"])
    return status


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", type=Path, required=True)
    parser.add_argument("--editor-project", type=Path, help="Use UnrealEditor in standalone -game mode")
    parser.add_argument("--saved", type=Path, required=True, help="This test game's actual Saved directory")
    parser.add_argument("--scenario", type=identifier, required=True)
    parser.add_argument("--map", type=identifier, required=True)
    parser.add_argument("--timeout", type=int, default=120, help="External process timeout in seconds")
    example = parser.add_mutually_exclusive_group()
    example.add_argument("--depot-example", action="store_true")
    example.add_argument("--inventory-example", action="store_true", help="Enable the PlanTrial inventory adapter")
    parser.add_argument("--capture", action="store_true", help="Require a matching PerfSentinel trace for PlanTrial inventory")
    renderer = parser.add_mutually_exclusive_group()
    renderer.add_argument("--dx11", dest="rhi", action="store_const", const="D3D11", help="Require Direct3D 11 in a packaged Windows capture")
    renderer.add_argument("--dx12", dest="rhi", action="store_const", const="D3D12", help="Require Direct3D 12 in a packaged Windows capture")
    parser.add_argument("--inject-door-fault", action="store_true")
    parser.add_argument("--gameplay-trace", action="store_true",
                        help="Save local Gameplay Event Inspector evidence and check run correlation")
    parser.add_argument("--asset-trace", action="store_true",
                        help="Save and verify the local tracked asset trace for this run")
    args = parser.parse_args(argv)
    if args.timeout <= 0:
        parser.error("Timeout must be positive")
    try:
        return launch(args)
    except (OSError, ValueError, TypeError, KeyError, AttributeError, RecursionError, OverflowError, ImportError,
            subprocess.TimeoutExpired) as exc:
        print("Playtest infrastructure error", exc, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
