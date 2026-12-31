import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import asset_metrics as metrics


class AssetMetricsTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.file = Path(folder.name) / "trace.json"

    def export(self, rows, **changes):
        data = {"schema": "Extended.Assets.1", "events": rows, "droppedEvents": 0}
        self.file.write_text(json.dumps(data | changes), encoding="utf-8-sig")
        return self.file

    def test_compare_cli(self):
        row = dict(stage="Completed", group="Loading.Required", code="Ready", durationMs=6)
        sync = dict(stage="Sync", scope="Process", code="NotFound", durationMs=2)
        before = self.export([row | {"durationMs": i} for i in range(1, 21)] +
                             [sync, sync | {"scope": "World"}, row | {"stage": "Released"}], droppedEvents=2)
        baseline = before.rename(before.with_name("before.json"))
        after = self.export([row | {"queueMs": 0}, row | {"code": "Cancelled", "durationMs": 4}])
        output = subprocess.check_output([sys.executable, metrics.__file__, baseline, after])
        report = json.loads(output)
        self.assertEqual(report["droppedEvents"], {"baseline": 2, "candidate": 0})
        self.assertEqual(report["processSync"]["durationMs"]["baseline"]["count"], 1)
        group = report["completedByGroup"]["Loading.Required"]
        duration = group["durationMs"]
        self.assertEqual(duration["baseline"], dict(count=20, median=10.5, p95=19, worst=20))
        self.assertEqual(duration["candidateMinusBaseline"]["median"], -5.5)
        self.assertEqual(group["byOutcomeMs"]["Cancelled"]["candidate"]["samples"], [4])
        self.assertEqual(group["queueMs"], {"candidate": metrics.summarize([0]), "missing": "baseline"})

    def test_empty(self):
        report = metrics.compare(self.export([]), self.file)
        self.assertEqual(set(report), {"droppedEvents", "limits"})
        self.assertTrue(report["limits"])

    def test_foundation_trace_validation(self):
        row = dict(stage="Completed", group="PlanInventory", code="Ready", durationMs=2,
                   items=[dict(path="/Game/Test.Test")], totalItems=1, requestId="9007199254740993")
        self.assertEqual(metrics.read_export(self.export([row], droppedEvents=1.0))[0], 1)
        for patch in (dict(requestId=42), dict(totalItems=2), dict(omittedItems=True)):
            with self.assertRaises(ValueError):
                metrics.read_export(self.export([row | patch]))

    def test_invalid(self):
        row = dict(stage="Completed", group="Placement", code="Ready", durationMs=1)
        for bad in (True, -1, None, float("nan"), float("inf")):
            for field in ("durationMs", "queueMs"):
                with self.assertRaises(ValueError):
                    metrics.read_export(self.export([row | {field: bad}]))
        for invalid in ({"schema": "Other"}, {"droppedEvents": -1}, {"events": [None]}):
            with self.assertRaises(ValueError):
                metrics.read_export(self.export([], **invalid))
