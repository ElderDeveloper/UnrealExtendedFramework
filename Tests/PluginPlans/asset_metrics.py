"""Compare two local Extended.Assets.1 exports without performance thresholds."""
import argparse
from collections import defaultdict
import json
import math
from pathlib import Path
from statistics import median


def read_export(path):
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    if not isinstance(data, dict) or data.get("schema") != "Extended.Assets.1":
        raise ValueError(f"{path} requires Extended.Assets.1")
    dropped, events = data.get("droppedEvents"), data.get("events")
    if type(dropped) is not int or dropped < 0 or not isinstance(events, list):
        raise ValueError(f"{path} has invalid droppedEvents or events")
    samples = defaultdict(list)
    for i, row in enumerate(events):
        if not isinstance(row, dict) or not isinstance(row.get("stage"), str):
            raise ValueError(f"{path} has an invalid event at index {i}")
        if row["stage"] == "Sync" and row.get("scope") == "Process":
            prefix = ("processSync",)
        elif row["stage"] == "Completed":
            if not isinstance(row.get("group"), str):
                raise ValueError(f"{path} has no group at index {i}")
            prefix = ("completedByGroup", row["group"])
        else:
            continue
        code = row.get("code")
        if not isinstance(code, str) or not code:
            raise ValueError(f"{path} has no outcome at index {i}")
        for field in ("durationMs", "queueMs"):
            if field == "queueMs" and ("queueMs" not in row or row["stage"] != "Completed"):
                continue
            value = row.get(field)
            if type(value) not in (int, float) or not math.isfinite(value) or value < 0:
                raise ValueError(f"{path} has invalid {field} at index {i}")
            samples[prefix + (field,)].append(value)
            if field == "durationMs":
                samples[prefix + ("byOutcomeMs", code)].append(value)
    return dropped, samples


def summarize(values):
    ordered = sorted(values)
    count = len(values)
    stats = {"count": count, "median": median(ordered),
             "p95": ordered[(95 * count - 1) // 100], "worst": ordered[-1]}
    if count < 20:
        stats["samples"] = values
    return stats


def compare(baseline, candidate):
    inputs = {"baseline": read_export(baseline), "candidate": read_export(candidate)}
    dropped = {name: data[0] for name, data in inputs.items()}
    limits = []
    result = {"droppedEvents": dropped, "limits": limits}
    if any(dropped.values()):
        limits.append("Dropped events make counts and distributions incomplete.")
    for name, (_, samples) in inputs.items():
        for kind in ("processSync", "completedByGroup"):
            if not any(key[0] == kind for key in samples):
                limits.append(f"{name} has no {kind} samples.")
    paths = set().union(*(samples.keys() for _, samples in inputs.values()))
    for path in sorted(paths):
        metric = result
        for key in path:
            metric = metric.setdefault(key, {})
        for name, (_, samples) in inputs.items():
            if path in samples:
                metric[name] = summarize(samples[path])
        if len(metric) == 2:
            metric["candidateMinusBaseline"] = {
                key: metric["candidate"][key] - metric["baseline"][key]
                for key in ("count", "median", "p95", "worst")}
        else:
            metric["missing"] = "baseline" if "candidate" in metric else "candidate"
    if any(len(values) < 20 for _, samples in inputs.values() for values in samples.values()):
        limits.append("Below 20 samples, nearest-rank p95 equals the maximum. Raw samples included.")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(compare(args.baseline, args.candidate), indent=2, allow_nan=False))
    except (OSError, ValueError, OverflowError, RecursionError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
