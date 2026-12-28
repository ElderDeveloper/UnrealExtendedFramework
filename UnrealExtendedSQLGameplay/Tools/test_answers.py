"""The answer of a question is often the next plan: a host sets "do" and sends the whole object back."""
import unittest

from operations import operations

# The question, then the operations that naturally follow from its answer.
NEXT = {
    "attribute_relation": ["attribute_relation_change", "attribute_relation_advance"],
    "attribute_sync": ["attribute_sync"],
    "progression_knowledge": ["progression_discover", "progression_claim"],
    "progression_meter": ["progression_add", "progression_spend", "progression_claim"],
    "progression_preview_grant": ["progression_grant"],
    "progression_preview_reset": ["progression_reset"],
    "progression_quote": ["progression_buy"],
    "progression_rank": ["progression_refund", "progression_revoke", "progression_retry_grant"],
    "progression_research": ["progression_complete", "progression_cancel", "progression_pause", "progression_resume",
                             "progression_rush"],
    "progression_season": ["progression_rollover", "progression_add", "progression_claim"],
}
# What an argument takes beside its own type.
TAKES = {"any": None, "number": {"int", "count"}, "int": {"count"}, "text": {"id"}, "array": {"ids", "steps"}}


class Answers(unittest.TestCase):
    def test_a_whole_answer_may_come_back(self):
        found, _ = operations()
        for question, steps in NEXT.items():
            for step in steps:
                takes = {e["name"]: e for e in found[step]["arguments"]}
                for entry in found[question]["answer"]:
                    with self.subTest(f"{question}.{entry['name']} in {step}"):
                        self.assertIn(entry["name"], takes)
                        kind = takes[entry["name"]]["type"]
                        self.assertTrue(kind in ("any", entry["type"]) or entry["type"] in TAKES.get(kind, ()),
                                        f"{entry['type']} does not fit {kind}")


if __name__ == "__main__":
    unittest.main()
