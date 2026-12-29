"""Launch an isolated Development game and verify only this invocation's report."""

import argparse
import json
from pathlib import Path
import re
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


def read_json(path, limit):
    with path.open("rb") as stream:
        data = stream.read(limit + 1)
    require(0 < len(data) <= limit, "Empty or oversized JSON document")
    value = json.loads(data.decode("utf-8-sig"), object_pairs_hook=unique_keys)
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
    return isinstance(left, bool) == isinstance(right, bool) and left == right


def verify(report, plan, run_id, exit_code, door_fault=False):
    require(report.get("schema") == 1 and report.get("complete") is True
            and report.get("run_id") == run_id, "Incomplete or stale result")
    require(equivalent(report.get("scenario"), plan), "Wrong scenario in result")
    outcome = report.get("outcome")
    if not door_fault and outcome in ("mismatch", "rejected", "timeout"):
        require(exit_code == 1, "Game exit code disagrees with failure")
        return 1
    if door_fault:
        require(plan["id"] == "DepotDoor" and plan["repeats"] == 3 and len(plan["steps"]) == 2
                and equivalent(plan["steps"][1]["expect"], {"KeyCount": 0, "Door.Open": True}),
                "Unexpected fault injection plan")
    expected_outcome = "mismatch" if door_fault else "passed"
    require(outcome == expected_outcome and exit_code == int(door_fault), "Unexpected execution or process outcome")
    attempts = report.get("attempts")
    require(isinstance(attempts, list) and len(attempts) == plan["repeats"] and attempts,
            "Missing attempts")
    mismatch = "Attempt 2, block 2, Door.Open expected true, observed false" if door_fault else ""
    require(report.get("first_mismatch") == mismatch and report.get("player") == 0
            and isinstance(report.get("seed"), int) and not isinstance(report["seed"], bool)
            and report["seed"] == plan.get("seed", report["seed"]), "Wrong run conditions")
    timeline = report.get("timeline")
    require(isinstance(timeline, list) and timeline and timeline[-1].get("event") == "finish"
            and timeline[-1].get("field") == expected_outcome, "Missing terminal event")
    for index, attempt in enumerate(attempts, 1):
        faulty_attempt = door_fault and index == 2
        require(attempt.get("attempt") == index and attempt.get("cleaned") is True
                and attempt.get("outcome") == ("mismatch" if faulty_attempt else "passed"), "Attempt failed or did not clean up")
        steps = attempt.get("steps")
        require(isinstance(steps, list) and len(steps) == len(plan["steps"]) and steps,
                "Missing scenario steps")
        for number, (step, expected) in enumerate(zip(steps, plan["steps"]), 1):
            faulty_step = faulty_attempt and number == 2
            require(step.get("step") == number and step.get("outcome") == ("mismatch" if faulty_step else "passed"),
                    "Failed or skipped block")
            checks = step.get("checks")
            require(isinstance(checks, dict) and checks.keys() == expected["expect"].keys()
                    and checks, "Missing checks")
            for key, value in expected["expect"].items():
                observed = False if faulty_step and key == "Door.Open" else value
                require(equivalent(checks[key].get("expected"), value)
                        and equivalent(checks[key].get("observed"), observed), "Observation mismatch")
    return int(door_fault)


def launch(args):
    root = args.saved.resolve() / "ExtendedDebug"
    scenario = root / "Scenarios" / (args.scenario + ".json")
    if args.depot_example:
        require(args.scenario == "DepotDoor" and args.map == "L_DepotTest", "Unexpected demo map or scenario")
    if args.inventory_example:
        require(args.scenario in ("InventorySameMap", "InventoryMenu", "InventoryHarbor") and args.map == "L_Menu",
                "Unexpected inventory map or scenario")
    require(not args.inject_door_fault or args.depot_example, "Fault injection requires the demo")
    if args.depot_example or args.inventory_example:
        if not scenario.exists():
            fixture = Path(__file__).resolve().parents[1] / "Tests" / "Fixtures" / scenario.name
            scenario.parent.mkdir(parents=True, exist_ok=True)
            with scenario.open("xb") as stream:
                stream.write(fixture.read_bytes())
    plan = read_json(scenario, 16384)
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
    command.extend(["-unattended", "-nosplash", "-EDbgScenario=" + args.scenario, "-EDbgRunId=" + run_id, "-EDbgQuit"])
    if args.depot_example:
        command.append("-EDbgDepotExample")
    if args.inventory_example:
        command.append("-PlanInventory")
    if args.inject_door_fault:
        command.append("-EDbgDoorFault")
    print("Starting", run_id, flush=True)
    result = subprocess.run(command, timeout=args.timeout, check=False)
    report_path = folder / "result.json"
    report = read_json(report_path, 4 * 1024 * 1024)
    status = verify(report, plan, run_id, result.returncode, args.inject_door_fault)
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
    parser.add_argument("--inject-door-fault", action="store_true")
    args = parser.parse_args(argv)
    if args.timeout <= 0:
        parser.error("Timeout must be positive")
    try:
        return launch(args)
    except (OSError, ValueError, TypeError, KeyError, AttributeError, RecursionError, subprocess.TimeoutExpired) as exc:
        print("Playtest infrastructure error", exc, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
