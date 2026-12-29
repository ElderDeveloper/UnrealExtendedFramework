"""Check a full gameplay run without copying machine identifiers or project data."""
import argparse
import json
import math
import re
from pathlib import Path

from gameplay import ROOT, encode, require


# A module with many tests names its group once, in a macro that takes the rest of the name.
GROUP = re.compile(r'#define (\w+_TEST)\(Class, ?Name\)[\s\\]+IMPLEMENT_SIMPLE_AUTOMATION_TEST\(Class, ?'
                   r'"(UnrealExtendedSQLGameplay\.\w+\.)" Name')
PLAYED = "UnrealExtendedSQLGameplay.Played"


def inventory(*, scenarios=None):
    # Unreal's hierarchical test tree can hide a leaf behind another test group.
    sources = list((ROOT / "Source").rglob("*.cpp"))
    texts = [path.read_text(encoding="utf-8") for path in sources]
    shared = [path.read_text(encoding="utf-8") for path in (ROOT / "Source").rglob("*.h")]
    cases = [key for text in texts for key in re.findall(r'"(UnrealExtendedSQLGameplay\.[\w.]*\w)"', text)]
    for macro, group in {pair for text in texts + shared for pair in GROUP.findall(text)}:
        cases += [group + name for text in texts for name in re.findall(rf'^\s*{macro}\(\w+, ?"([\w.]+)"\)', text, re.M)]
    # Every scenario file is a test of its own.
    require(cases.count(PLAYED) == 1, "The test that plays the scenario files is missing")
    cases.remove(PLAYED)
    if scenarios is not None:
        plays = Path(scenarios)
        files = list(plays.rglob("*.json"))
        require(files, f"No scenario files under {plays}")
        cases += [".".join((PLAYED, *path.relative_to(plays).with_suffix("").parts)) for path in files]
    require(cases and len(set(cases)) == len(cases), "Empty or duplicate gameplay test inventory")
    groups = {key[:dot] for key in cases for dot, letter in enumerate(key) if letter == "."}
    require(not groups & set(cases), f"Test case hidden by group {sorted(groups & set(cases))}")
    return set(cases)


def verify(report, *, require_fixtures=False, scenarios=None):
    require(isinstance(report, dict) and isinstance(report.get("tests"), list), "Expected Unreal automation index.json")
    cases = inventory(scenarios=scenarios)
    passed, skipped = set(), set()
    for test in report["tests"]:
        require(isinstance(test, dict) and isinstance(test.get("fullTestPath"), str), "Missing test name")
        key = test["fullTestPath"]
        require(key not in passed and test.get("state") == "Success", f"Duplicate or unsuccessful test {key}")
        passed.add(key)
        if key.startswith("UnrealExtendedSQLGameplay."):
            require(key in cases, f"Test missing from current source {key}")
            for entry in test["entries"]:
                message = entry["event"]["message"].lower()
                require("requires " not in message, f"Skipped optional module case {key}")
                if message.startswith("skipped"):
                    require(key == "UnrealExtendedSQLGameplay.Quests.OldWorlds" and "-esgquestoldworlds" in message,
                            f"Skipped case {key}")
                    skipped.add(key)
    require(cases <= passed, f"Tests missing from report {sorted(cases - passed)}")
    require(report.get("succeeded") == len(passed) and all(report.get(k) == 0 for k in
            ("failed", "succeededWithWarnings", "notRun", "inProcess")), "Incomplete automation summary")
    require(not require_fixtures or not skipped, f"Missing external fixtures for {sorted(skipped)}")
    return dict(succeeded=len(passed), gameplay_executed=len(cases)-len(skipped), external_skipped=sorted(skipped))


def frame_report(report, *, require_budget=False):
    """Read all nine samples from the checked native test, including slow frames."""
    path = "UnrealExtendedSQLGameplay.Attributes.Frame300"
    cases = [test for test in report["tests"] if test["fullTestPath"] == path]
    require(len(cases) == 1 and cases[0]["state"] == "Success", f"Missing successful {path}")
    samples = []
    fields = {"frame", "read", "write", "bytes", "worker_us", "callbacks_and_submit_us", "publish_us",
              "latency_ms", "read_us", "projection_us", "write_us"}
    for item in cases[0]["entries"]:
        message = item["event"]["message"]
        if not message.startswith("Frame300 "):
            continue
        pairs = [part.split("=", 1) for part in message.split()[1:]]
        require(len(pairs) == len(fields) and all(len(pair) == 2 for pair in pairs)
                and set(dict(pairs)) == fields, "Malformed Frame300 sample")
        sample = {k: int(v) if k in {"frame", "read", "write", "bytes"} else float(v) for k, v in pairs}
        require(sample["frame"] == len(samples) and all(math.isfinite(v) and v >= 0 for v in sample.values())
                and all(sample[k] > 0 for k in ("read", "write", "bytes", "worker_us", "latency_ms")),
                "Unexpected Frame300 measurement or order")
        samples.append(sample)
    require(len(samples) == 9, "Expected 9 Frame300 samples")
    limits = dict(worker_us=5000, callbacks_and_submit_us=300)
    over = {k: [s["frame"] for s in samples if s[k] > limit or (k == "worker_us" and s[k] == limit)]
            for k, limit in limits.items()}
    within = not any(over.values())
    require(not require_budget or within, f"Frame300 budget exceeded at zero-based frames {over}")
    return dict(samples=samples, limits=limits, over=over, within_budget=within)


def quest_sweep(report):
    """Require the optional durable comparisons from the actual model test."""
    path = "UnrealExtendedSQLGameplay.Quests.ThousandHistories"
    cases = [case for case in report["tests"] if case["fullTestPath"] == path]
    require(len(cases) == 1 and cases[0]["state"] == "Success", "Missing successful quest model test")
    expected = dict(histories=1000, runs=3000, session_reopens=64, preview_rollbacks=1000, receipt_replays=2000)
    samples = [entry["event"]["message"] for entry in cases[0]["entries"]
               if entry["event"]["message"].startswith("ESGQuestSweep ")]
    require(len(samples) == 1, "Expected one durable quest sweep, pass -ESGQuestSweep to Unreal")
    fields = samples[0].split()[1:]
    require(len(fields) == len(expected) and set(fields) == {f"{key}={n}" for key, n in expected.items()},
            "Incomplete durable quest sweep")
    return expected


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("index", type=Path)
    parser.add_argument("--require-fixtures", action="store_true", help="Require the optional saved quest worlds comparison")
    parser.add_argument("--require-quest-sweep", action="store_true",
                        help="Require all 3,000 optionally persisted quest runs and their receipt checks")
    parser.add_argument("--frame-report", action="store_true", help="Include all measured 100-hit frames and overruns")
    parser.add_argument("--require-frame-budget", action="store_true",
                        help="Also fail on any worker or game-thread submission overrun")
    parser.add_argument("--scenarios", type=Path, help="The same folder passed to -ESGScenarios")
    args = parser.parse_args()
    try:
        report = json.loads(args.index.read_text(encoding="utf-8-sig"))
        result = verify(report, require_fixtures=args.require_fixtures, scenarios=args.scenarios)
        if args.require_quest_sweep:
            result["quest_sweep"] = quest_sweep(report)
        if args.frame_report or args.require_frame_budget:
            result["frame_report"] = frame_report(report, require_budget=args.require_frame_budget)
        print(encode(result), end="")
    except (OSError, ValueError, KeyError, TypeError, OverflowError) as error:
        parser.error(str(error))
