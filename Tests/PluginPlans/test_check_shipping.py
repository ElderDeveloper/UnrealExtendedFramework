import tempfile
from pathlib import Path
import unittest
import uuid

from check_shipping import check_proof


class ShippingCheck(unittest.TestCase):
    def test_only_a_live_viewport_for_this_invocation_counts(self):
        with tempfile.TemporaryDirectory() as name:
            saved = Path(name)
            token = uuid.uuid4()
            marker = saved / f"PlanTrialShipping-{token}.txt"
            for text in ("Shipping Entry 960 540", "Shipping Entry 0 540 Messages=1",
                         "Development Entry 960 540 Messages=1", "Shipping L_Menu 960 540 Messages=1"):
                marker.write_text(text)
                with self.assertRaises(ValueError):
                    check_proof(saved, token)
            marker.write_text("Shipping Entry 960 540 Messages=1")
            self.assertEqual(check_proof(saved, token), (960, 540))
            (saved / "gameplay-trace.json").write_text("{}")
            with self.assertRaisesRegex(ValueError, "gameplay trace"):
                check_proof(saved, token)
            with self.assertRaises(ValueError):
                check_proof(saved, uuid.uuid4())

    def test_debug_or_capture_artifacts_fail_even_with_valid_viewport(self):
        for name in ("ExtendedDebug", "PerfSentinel", "Assets", "GameplayTrace", "ExtendedFoundation/GameplayTrace"):
            with self.subTest(name=name), tempfile.TemporaryDirectory() as root:
                saved = Path(root)
                token = uuid.uuid4()
                (saved / f"PlanTrialShipping-{token}.txt").write_text("Shipping Entry 960 540 Messages=1")
                (saved / name / "nested").mkdir(parents=True)
                (saved / name / "nested" / "artifact").write_bytes(b"")
                with self.assertRaises(ValueError):
                    check_proof(saved, token)
