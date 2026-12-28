"""Audit the same projected watch and event shapes used by native Rules."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import gameplay
from plancheck import audit


def row(label, plan, **extra):
    return dict(id=label, scope="town", runs_on="server", plan=plan, **extra)


class RuleChecks(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.registry = gameplay.manifests()

    def check(self, *rows):
        return audit(dict(rows=list(rows)), self.registry, ["rules"])

    def watch(self, condition, grants, *before, strict=False):
        viewer = dict(issuer="ada", grants=grants, require_complete=strict)
        read = row("read", dict(do="rule_evaluate", when=condition), viewer=viewer)
        return self.check(*before, read)["viewers"]["read"]

    def test_hidden_negative_and_bound(self):
        bound = dict(ask="rule_read", key="cost", plus=1)
        leaf = dict(ask="rule_read", key="coins", at_least=bound)
        secret = {"ask": "rule_read", "key": "debt", "is": 0}
        test = {"any": [leaf, {"not": secret}]}
        result = self.watch(test, [leaf])
        self.assertFalse(result["complete"])
        self.assertEqual(result["gaps"], [
            dict(path="read.plan.when.any[0].at_least", reason="missing_grant"),
            dict(path="read.plan.when.any[1].not", reason="missing_grant")])
        self.assertTrue(self.watch(test, [leaf, dict(plus=1.0, key="cost", ask="rule_read"), secret],
                                   strict=True)["complete"])
        with self.assertRaisesRegex(ValueError, "read.plan.when.*at_least missing_grant"):
            self.watch(test, [leaf], strict=True)
        with self.assertRaisesRegex(ValueError, r"read.viewer.grants\[0\] grant does not match"):
            self.watch(test, [{"ask": "rule_read", "key": "debt", "is": False}])
        with self.assertRaisesRegex(ValueError, "duplicate grant"):
            self.watch(test, [leaf, leaf])

    def test_bound_custom_question(self):
        body = {"ask": "rule_read", "key": "$token", "is": 1, "_memo": "$$value"}
        spec = row("bind", dict(do="rule_define", name="custom_match", version=2,
                                params=dict(token="id"), condition=body))
        nested = dict(ask="custom_match", version=2, token="$name")
        outer = row("wrapper", dict(do="rule_define", name="custom_outer", version=1,
                                     params=dict(name="id"), condition=nested))
        call = dict(ask="custom_outer", version=1, name="badge")
        inner = dict(nested, token="badge")
        granted = self.watch(call, [call, inner], spec, outer)
        self.assertEqual(granted["gaps"][0]["path"], "read.plan.when.custom_outer.condition.custom_match.condition")
        resolved = {"ask": "rule_read", "key": "badge", "is": 1, "_memo": "$value"}
        self.assertTrue(self.watch(call, [call, inner, resolved], spec, outer, strict=True)["complete"])
        with self.assertRaisesRegex(ValueError, "does not match"):
            self.watch(call, [call, inner, {**resolved, "_memo": "$Value"}], spec, outer)

    def test_bounded_expansion(self):
        call = dict(ask="rule_read", key="coins", at_least=0)
        rows = []
        for i in range(9):
            name = f"custom_pair_{i}"
            rows.append(row(name, dict(do="rule_define", name=name, version=1, params={},
                                       condition=dict(all=[call, call]))))
            call = dict(ask=name, version=1)
        with self.assertRaisesRegex(ValueError, "viewer condition budget"):
            self.watch(call, [], *rows)

    def setUp(self):
        self.define = row("type", dict(do="rule_register_event", type="earned", producer="rules", version=1,
                                        subject_kind="item", unit="coins", credit="roster",
                                        fields=dict(ask="text", do="integer", rare="boolean")))
        self.note = dict(do="rule_note", type="earned", version=1, occurrence="trade", ordinal=0,
                         subject="ore", roster=["ada", "bob", "ada"], quantity=3, delta=-1,
                         payload=dict(ask="data", do=0, rare=False))
        self.total = dict(ask="rule_total", type="earned", version=1, measure="signed", unit="coins",
                          select="one", subject="ore", at_least=-2)

    def test_event_data_and_ownership(self):
        note = row("earned", self.note)
        result = self.check(self.define, note)
        self.assertNotIn("data", result["uses"])
        self.assertEqual(result["uses"]["earned"], ["type.plan.type", "earned.plan.type"])
        self.assertTrue(self.watch(self.total, [self.total], self.define, note)["complete"])
        other = dict(self.total, holder="bob")
        self.assertEqual(self.watch(other, [other], self.define)["gaps"],
                         [dict(path="read.plan.when", reason="private_holder")])
        with self.assertRaisesRegex(ValueError, "earned.plan.type unknown event"):
            self.check(self.define, dict(note, scope="elsewhere"))
        with self.assertRaisesRegex(ValueError, "reserved"):
            self.check(row("spoof", dict(do="rule_emit", event="rule_noted")))

    def test_staging_checks_before_publication(self):
        with TemporaryDirectory() as folder:
            content = Path(folder) / "Content"
            content.mkdir()
            leaf = dict(ask="rule_read", key="badge", at_least=1)
            viewer = dict(issuer="ada", require_complete=True, grants=[leaf])
            plans = dict(rows=[row("gate", dict(do="rule_evaluate", when=leaf), viewer=viewer)])
            old = gameplay.stage(content, ["rules"], "sample", plans=plans)
            self.assertTrue(old["audit"]["viewers"]["gate"]["complete"])
            snapshot = {f: f.read_bytes() for f in content.rglob("*") if f.is_file()}
            viewer["grants"].clear()
            with self.assertRaisesRegex(ValueError, "gate.plan.when missing_grant"):
                gameplay.stage(content, ["effects"], "sample", plans=plans)
            self.assertEqual(snapshot, {f: f.read_bytes() for f in content.rglob("*") if f.is_file()})
            leaf["ask"] = "rule_typo"
            with self.assertRaisesRegex(ValueError, "gate.plan.when.ask unavailable"):
                gameplay.stage(content, ["effects"], "sample", plans=plans)
            self.assertEqual(snapshot, {f: f.read_bytes() for f in content.rglob("*") if f.is_file()})

    def test_type_and_lifetime_guards(self):
        condition = {"ask": "rule_read", "key": "coins", "is": False}
        with self.assertRaisesRegex(ValueError, "read.plan.when.is expected number"):
            self.watch(condition, [condition])
        custom = dict(do="rule_define", name="custom_later", version=1, params={},
                      actions=[self.define["plan"]])
        with self.assertRaisesRegex(ValueError, "unconditional row"):
            self.check(row("install", custom), row("use", self.note))
        custom["actions"] = [dict(do="rule_emit", event="tick", payload=list(range(997)))]*2
        with self.assertRaisesRegex(ValueError, "definition budget"):
            self.check(row("install", custom))
        good = dict(ask="rule_read", key="coins", at_least=1)
        self.assertTrue(self.watch(dict(all=[good]*127), [good], strict=True)["complete"])
        self.assertIn("rule_noted", self.registry["rules"]["literal_events"])

    def test_invalid_evidence(self):
        for patch, path in [(dict(ordinal=0.1), "ordinal"), (dict(version=True), "version"),
                            (dict(payload=dict(self.note["payload"], do=True)), "payload.do"),
                            (dict(payload=dict(self.note["payload"], ask="é"*2048)), "payload exceeds"),
                            (dict(roster=[]), "roster"), (dict(quantity=0), "quantity")]:
            with self.subTest(path=path), self.assertRaisesRegex(ValueError, "credit.plan." + path):
                self.check(self.define, row("credit", dict(self.note, **patch)))
        for field, error in [("unit", "mismatched"), ("measure", "invalid"), ("select", "incompatible")]:
            patch = {field: "all"}
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, error):
                self.watch(dict(self.total, **patch), [], self.define)
