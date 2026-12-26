"""Use the generated feature registry to check host-authored Effects batches."""
import unittest

import gameplay
import plancheck


class EffectSettlementAudit(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.registry = gameplay.manifests()

    def check(self, steps, features=("rules", "attributes", "effects")):
        doc = dict(rows=[dict(id="arrival", scope="town", runs_on="server",
                              plan=dict(do="effect_settle", steps=steps))])
        return plancheck.audit(doc, self.registry, features)

    def test_ordered_repeated_target(self):
        guard = dict(do="effect_apply", owner="ada", effect="ward", generation=1)
        hit = dict(do="effect_hit", owner="ada", attribute="health", amount=-1.5)
        result = self.check([hit, guard, hit])
        self.assertEqual(result["uses"]["effect_hit"], ["arrival.plan.steps[0].do", "arrival.plan.steps[2].do"])
        self.assertEqual(len(self.check([hit] * 64)["uses"]["ada"]), 64)
        with self.assertRaisesRegex(ValueError, "unavailable operation effect_settle"):
            self.check([guard], features=("rules", "attributes"))

    def test_reject_invalid_entries_before_admission(self):
        hit = dict(do="effect_hit", owner="ada", attribute="health", amount=-1)
        for rows in (None, [], [hit] * 65, "hit", [42], [dict(do="rule_change", key="debt", amount=1)],
                     [dict(do="effect_apply", owner="ada")], [dict(hit, amount=True)],
                     [dict(hit, owner="bad.id")], [dict(hit, generation=0.5)], [dict(hit, generation=-1)],
                     [dict(hit, when={})],
                     [dict(hit, attribute=None)], [dict(hit, do=["effect_hit"])]):
            with self.subTest(rows=rows), self.assertRaisesRegex(ValueError, r"arrival\.plan\.steps"):
                self.check(rows)
