"""Cross-module publication checks through the ordinary gameplay plan audit."""
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
import gameplay
import plancheck


class GrantAudit(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.modules = gameplay.manifests()

    def run_audit(self, *plans, features=("items", "rules", "attributes", "effects")):
        rows = [dict(id=f"seed_{index}", scope="town", runs_on="server", plan=body)
                for index, body in enumerate(plans)]
        return plancheck.audit(dict(rows=rows), self.modules, features)

    def setUp(self):
        self.effect = dict(do="effect_define", effect="light", lifetime="endless", stacking=dict(by="source"))
        self.ring = dict(do="item_define", item="ring", gives=[dict(effect="light")])

    def test_independent_sources(self):
        for policy in (None, dict(by="source"), dict(by="none"), dict(max=5, numbers="each")):
            effect = dict(self.effect)
            if policy is None:
                del effect["stacking"]
            else:
                effect["stacking"] = policy
            with self.subTest(policy=policy):
                report = self.run_audit(effect, self.ring)
                self.assertIn("seed_1.plan.gives[0].effect", report["uses"]["light"])
        self.run_audit(dict(do="item_define", item="bag"), features=("rules", "items"))
        with self.assertRaisesRegex(ValueError, "requires Effects"):
            self.run_audit(self.ring, features=("rules", "items"))

    def test_grant_declaration_order_and_republication(self):
        for bad in (dict(self.effect, lifetime="instant"), dict(self.effect, lifetime="timed"),
                    dict(self.effect, stacking=dict(max=5)), dict(self.effect, stacking=dict(by="target")),
                    dict(self.effect, stacking=dict(numbers="newest"))):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, r"seed_1.plan.gives\[0\].effect incompatible"):
                self.run_audit(bad, self.ring)
            with self.subTest(replace=bad), self.assertRaisesRegex(ValueError, r"seed_2.plan .* used by seed_1.plan.gives"):
                self.run_audit(self.effect, self.ring, bad)
        with self.assertRaisesRegex(ValueError, "seed_0.plan.stacking expected object"):
            self.run_audit(dict(self.effect, stacking=None), self.ring)
        with self.assertRaisesRegex(ValueError, "missing preceding definition"):
            self.run_audit(self.ring, self.effect)
        with self.assertRaisesRegex(ValueError, "duplicate grant"):
            self.run_audit(self.effect, dict(self.ring, gives=self.ring["gives"]*2))
        self.run_audit(self.effect, dict(self.ring, gives=[{"effect": "light", "as": "a"},
                                                          {"effect": "light", "as": "b"}]))

    def test_numbers_of_the_item(self):
        blade = dict(do="item_define", item="blade", fields=dict(charge=dict(type="int"), maker=dict(type="id")),
                     gives=[dict(effect="light", level=dict(state="charge", times=2), copies=dict(of="count"), inputs=dict(power=dict(trait="rune", field="power")))])
        self.run_audit(self.effect, blade)
        for bad, reason in ((dict(level=dict(state="maker")), "needs a declared number maker"), (dict(level=dict(state="chrage")), "needs a declared number chrage"),
                            (dict(level=dict(state="charge", of="count")), "expected one of"), (dict(copies=dict(of="weight")), "expected quality or count")):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, reason):
                self.run_audit(self.effect, dict(blade, gives=[dict(effect="light", **bad)]))

    def test_places_from_a_kind(self):
        kind = dict(do="item_container_define", kind="gear", revision=0, slot_names=[dict(name="hand", accepts=["weapon"])])
        gear = dict(do="item_container_add", container="worn", owner="ann", kind="gear")
        sword = dict(do="item_define", item="sword", tags=["weapon"])
        self.run_audit(kind, gear, sword, dict(do="item_give", item="sword", to="worn", slot_name="hand"))
        with self.assertRaisesRegex(ValueError, "unknown slot head"):
            self.run_audit(kind, gear, sword, dict(do="item_give", item="sword", to="worn", slot_name="head"))

    def test_batch_and_scope(self):
        row = dict(effect_id="light", lifetime="endless", stacking=dict(numbers="each", max=5))
        batch = dict(do="effect_compile", effects=[row])
        self.run_audit(dict(do=[batch, self.ring]))
        doc = dict(rows=[dict(id="source", runs_on="server", scope="a", plan=batch),
                         dict(id="consumer", runs_on="server", scope="b", plan=self.ring)])
        with self.assertRaisesRegex(ValueError, "consumer.plan.gives.*in b"):
            plancheck.audit(doc, self.modules, ["rules", "items", "effects", "attributes"])
        with self.assertRaisesRegex(ValueError, "missing preceding definition"):
            self.run_audit(dict(batch, do="effect_check"), self.ring)
        row["stacking"] = dict(max=5)
        with self.assertRaisesRegex(ValueError, r"seed_0.plan.do\[1\].gives\[0\].effect.*effects\[0\].*each source"):
            self.run_audit(dict(do=[batch, self.ring]))

    def test_checked_profile(self):
        with TemporaryDirectory() as tmp:
            profile = Path(tmp) / "source"
            gameplay.create(profile, ["items", "effects"], "equipment")
            document = dict(rows=[dict(id="install", scope="town", runs_on="server",
                                       plan=dict(do=[self.effect, self.ring]))])
            self.assertEqual(gameplay.audit(profile, document)["rows"], 1)
            self.effect["stacking"] = dict(max=5)
            with self.assertRaisesRegex(ValueError, r"install.plan.do\[1\].gives\[0\].effect.*each source"):
                gameplay.audit(profile, document)

    def test_named_slots(self):
        bow = dict(do="item_define", item="bow", tags=["weapon"], also_fills=["off_hand"])
        main = dict(name="main_hand", accepts=["weapon"])
        other = dict(name="off_hand", accepts=["weapon", "shield"])
        bag = dict(do="item_container_add", owner="alice", container="gear", slot_names=[main, other])
        give = dict(do="item_give", item="bow", to="gear", slot_name="main_hand")
        self.run_audit(bow, bag, give)
        for slots, line, message in [
                ([main, main], give, "duplicate slot"),
                ([main], give, "missing secondary"),
                ([main, dict(other, accepts=["shield"])], give, "tags incompatible"),
                ([main, other], dict(give, slot_name="off_hand"), "cannot also"),
                ([main, other], dict(give, slot=0), "conflicts"),
                ([main, other], dict(do="item_move", moves=[dict(to="gear", slot_name="absent")]), "unknown slot")]:
            with self.subTest(message=message), self.assertRaisesRegex(ValueError, message):
                self.run_audit(bow, dict(bag, slot_names=slots), line)


if __name__ == "__main__":
    unittest.main()
