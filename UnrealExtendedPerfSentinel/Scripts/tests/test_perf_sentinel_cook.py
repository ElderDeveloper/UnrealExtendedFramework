from __future__ import annotations

import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
try:
    from perf_sentinel_cook import compare_cook_manifests
finally:
    sys.path.pop(0)


class CookComparisonTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def manifest(self, name, packages, **overrides):
        path = self.root / name
        data = dict(version=1, platform="Win64", compression="Oodle", packaging="IoStore", packages=packages)
        data.update(overrides)
        path.write_text(json.dumps(data), encoding="utf-8-sig")
        return path

    def test_deduplicated_totals_and_signed_delta(self):
        ref = self.manifest("old", [
            dict(package="/Game/Shared", bytes=100, chunks=[1], compressed_bytes=64),
            dict(package="/Game/Removed", bytes=70, chunks=[3], compressed_bytes=23),
            dict(package="/Plugin/Smaller", bytes=10, compressed_bytes=8)])
        cur = self.manifest("new", [
            dict(package="/Game/Shared", bytes=130, chunks=[1, 1], compressed_bytes=98),
            dict(package="/Game/SHARED", bytes=130, chunks=[2]),
            dict(package="/Game/New", bytes=50, chunks=[2], compressed_bytes=31),
            dict(package="/Plugin/Smaller", bytes=9, compressed_bytes=7)])
        result = compare_cook_manifests(cur, ref)
        totals = result["summary"]
        self.assertEqual(totals["total_bytes"], 189)
        self.assertEqual(totals["delta_bytes"], 9)
        self.assertEqual(totals["delta_compressed_bytes"], 136 - 95)
        self.assertEqual(sum(row["delta_bytes"] for row in result["rows"]), 9)
        self.assertEqual([row["status"] for row in result["rows"]], ["added", "removed", "grown", "reduced"])
        self.assertEqual([row["delta_bytes"] for row in result["chunks"]], [30, 180, -70])
        self.assertEqual(result["rows"][2]["chunks"], [1, 2])

    def test_missing_and_zero(self):
        cur = self.manifest("cur", [dict(package="/Game/Missing", bytes=10), dict(package="/Game/Zero", bytes=0, compressed_bytes=0)])
        result = compare_cook_manifests(cur)
        self.assertIsNone(result["summary"]["delta_bytes"])
        self.assertIsNone(result["summary"]["compressed_bytes"])
        self.assertEqual(result["rows"][1]["compressed_bytes"], 0)
        self.assertIsNone(compare_cook_manifests(cur, cur)["summary"]["delta_compressed_bytes"])
        self.assertEqual(compare_cook_manifests(cur, cur)["summary"]["unchanged"], 2)

    def test_mismatches_and_invalid_inputs(self):
        good = self.manifest("old", [])
        for field in ("platform", "compression", "packaging"):
            with self.assertRaises(ValueError):
                compare_cook_manifests(good, self.manifest("bad", [], **{field: "Different"}))
        row = dict(package="/Game/Asset", bytes=10)
        for patch in ({"bytes": 11}, {"bytes": True}, {"bytes": -1}, {"package": "C:/Project"},
                      {"chunks": ["1"]}, {"compressed_bytes": 4.5}, {"package": "/Game/../invalid"}):
            with self.subTest(patch=patch), self.assertRaises(ValueError):
                compare_cook_manifests(self.manifest("bad", [row, {**row, **patch}]))
        good.write_text('{"version":1,"version":1}', encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "Repeated field"):
            compare_cook_manifests(good)
