"""Guard against coincidentally equal or stale native pair reports."""
from copy import deepcopy
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
import zlib

import verify_journeys as proof


class PairedJourneys(unittest.TestCase):
    def setUp(self):
        history = dict(events=[dict(event="paid", at=20, seq=1)],
                       receipts=[dict(request="test", issuer="pilot", at=20, revision=1, accepted=True,
                                      events=1, reason="", input={"do": "test"}, output="{}")],
                       facts=dict(shipments=1, inventory=4, production=dict(balance=11, admitted=2,
                                  applied=2, pending=0, credited=4, closed=False)))
        self.variant = dict(control=history, interrupted=deepcopy(history), version=1, initial="empty",
                            random="none", checks=dict(retry=True, reopen=True, late_observer=True, missing_provider=True))

    def test_evidence_needs_both_observation_and_ledger(self):
        self.assertEqual(proof.paired_variant("relocation", self.variant)["outcome"]["retained"], 11)
        for key in self.variant["checks"]:
            variant = deepcopy(self.variant)
            variant["checks"][key] = False
            with self.subTest(key=key), self.assertRaises(proof.EvidenceError):
                proof.paired_variant("relocation", variant)
        for key, value in (("events", []), ("receipts", []), ("facts", {})):
            with self.subTest(key=key), self.assertRaises(proof.EvidenceError):
                proof.paired_variant("relocation", dict(self.variant,
                                     interrupted=dict(self.variant["interrupted"], **{key: value})))
        self.variant["interrupted"]["receipts"][0]["accepted"] = 1
        with self.assertRaisesRegex(proof.EvidenceError, "histories differ"):
            proof.paired_variant("relocation", self.variant)

    def test_matching_wrong_answers_are_rejected(self):
        for key in ("wrong_clock", "wrong_balance", "miscount", "duplicate"):
            variant = deepcopy(self.variant)
            for side in ("control", "interrupted"):
                history = variant[side]
                if key == "wrong_clock":
                    history["events"][0]["at"] += 1
                elif key == "wrong_balance":
                    history["facts"]["production"]["balance"] = 12
                elif key == "miscount":
                    history["receipts"][0]["events"] = 0
                else:
                    history["receipts"].append(dict(history["receipts"][0], events=0))
            with self.subTest(key=key), self.assertRaises(proof.EvidenceError):
                proof.paired_variant("relocation", variant)

    def test_reference_contains_ten_complete_paired_timelines(self):
        record = proof.read(Path(__file__).resolve().parents[1] / "Tests/JourneyEvidence.json")
        self.assertEqual(set(record["journeys"]), set(proof.PAIRED_TESTS))
        for pair in record["journeys"].values():
            self.assertEqual(set(pair), {"public", "private"})
            for run in pair.values():
                self.assertEqual(run["control_sha256"], run["interrupted_sha256"])
                self.assertEqual(sum(len(row[-1]) for row in run["timeline"]), run["events"])
                self.assertEqual(sum(not row[4] for row in run["timeline"]), run["refusals"])
                self.assertEqual(len(run["timeline"]), run["receipts"])

    def test_prepare_refuses_an_existing_scratch_file(self):
        with TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / "project"
            source.mkdir()
            plan = root / "plan.html"
            plan.write_text("reserved", encoding="utf-8")
            with self.assertRaisesRegex(proof.EvidenceError, "empty directory"):
                proof.prepare(root, source, plan)
            self.assertEqual(plan.read_text(encoding="utf-8"), "reserved")

    def test_native_report_binds_the_exact_trace(self):
        path = proof.PAIRED_TESTS["relocation"]
        raw = json.dumps(dict(public=self.variant, private=dict(self.variant, initial="import"))).encode()
        entry = dict(event=dict(message=f"ESGJourney1 public=1 private=1 crc32={zlib.crc32(raw):08x}"))
        test = dict(fullTestPath=proof.PREFIX + path, errors=0, warnings=0, state="Success", entries=[entry])
        report = dict(succeeded=1, failed=0, notRun=0, inProcess=0, succeededWithWarnings=0, tests=[test])
        with TemporaryDirectory() as root, patch.object(proof, "PAIRED_TESTS", {"relocation": path}):
            prefix = Path(root) / "pair"
            file = prefix.with_suffix(".1.json")
            file.write_bytes(raw)
            self.assertEqual(proof.paired(report, prefix)["runtime_pairs"], "verified")
            file.write_bytes(raw + b" ")
            with self.assertRaisesRegex(proof.EvidenceError, "unmatched"):
                proof.paired(report, prefix)
            file.write_bytes(raw)
            test["entries"].append(entry)
            with self.assertRaisesRegex(proof.EvidenceError, "unmatched"):
                proof.paired(report, prefix)
        with self.assertRaisesRegex(proof.EvidenceError, "duplicate JSON"):
            proof.decode(b'{"a": 1, "a": 1}')
