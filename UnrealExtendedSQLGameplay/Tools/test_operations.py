"""The declarations of the native modules, the typed nodes made from them and the checks of authored plans."""
from pathlib import Path
import re
import unittest

import gameplay
import typednodes
from operations import ROOT, TEXT, declaration, literal, operations
from plancheck import audit


class Declarations(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.registry = gameplay.manifests()
        cls.found, cls.events = operations()

    def plan(self, *plans, keys=("rules",)):
        rows = [dict(id=f"row_{i}", scope="town", runs_on="server", plan=p) for i, p in enumerate(plans)]
        return audit(dict(rows=rows), self.registry, list(keys))

    def refuse(self, message, *plans):
        with self.assertRaisesRegex(ValueError, message):
            self.plan(*plans)

    def test_grammar(self):
        spec = declaration("ask live item:id count:count=1 mode:add|set? ... > left:int stacks:ids?")
        self.assertTrue(spec["question"] and spec["live"] and spec["open"] and not spec["view"])
        self.assertEqual(spec["arguments"], [
            dict(name="item", type="id", optional=False), dict(name="count", type="count", optional=True, default="1"),
            dict(name="mode", type="choice", choices=["add", "set"], optional=True)])
        self.assertEqual([e["name"] for e in spec["answer"]], ["left", "stacks"])
        for bad in ("item", "item:", "item:thing", "item:id item:id", "mode:add|add", "Item:id", "a:id > b:id > c:id"):
            with self.subTest(bad), self.assertRaises(ValueError):
                declaration(bad)

    def test_native_and_tool_agree_on_names(self):
        # A declaration that the reader misses would leave an operation without checks and nodes.
        native = set()
        for path in (ROOT / "Source").glob("*/Private/*.cpp"):
            if not path.name.endswith("Tests.cpp"):
                native.update(re.findall(r'FESGContext::Register\(\s*TEXT\("\w+"\),\s*TEXT\("(\w+)"\)', path.read_text(encoding="utf-8")))
        self.assertEqual(native, set(self.found))
        self.assertTrue(all(self.registry[owner]["runtime"] for owner in {spec["feature"] for spec in self.events.values()}))

    def test_typed_nodes_are_current(self):
        self.assertEqual(typednodes.main("check"), [])

    def test_arguments(self):
        pay = {"do": "rule_change", "key": "coins", "amount": 1}
        self.plan(pay)
        self.refuse(r"unknown arguments \['cuont'\]", {**pay, "cuont": 5})
        self.refuse(r"amount expected int", {**pay, "amount": 1.5})
        self.refuse(r"job missing", {"do": "rule_cancel"})
        self.refuse(r"missed expected one of replay, latest, skip",
                    {"do": "rule_schedule", "job": "a", "duration": 1, "missed": "never", "actions": [pay]})
        # The arm that is not taken and the steps inside a definition count too.
        trigger = {"do": "rule_trigger", "trigger": "bells", "event": "rung", "revision": 0, "count": 3,
                   "actions": [{"when": {"chance": 0.5}, "then": [pay], "else": [{**pay, "amuont": 1}]}]}
        self.refuse(r"unknown arguments \['amuont'\]", trigger)
        self.refuse(r"count expected a positive integer", {**trigger, "actions": [pay], "count": 0})

    def test_conditions(self):
        pay = {"do": "rule_change", "key": "coins", "amount": 1}
        each = {"each": {"ask": "rule_read", "owner": "@member", "key": "level", "at_least": 5}, "group": "crew", "at_least": 3}
        self.plan({"when": {"all": [{"chance": 0.25, "slot": "luck"}, each]}, "do": [pay]})
        self.plan({"bind": {"buyer": "ada"}, "do": [{**pay, "owner": "@buyer"}]})
        self.refuse("chance expected a number from 0 to 1", {"when": {"chance": 7}, "do": [pay]})
        self.refuse("expected a group or members", {"when": {**each, "members": ["ada"]}, "do": [pay]})
        self.refuse("expected every with empty, or a count", {"when": {"each": each["each"], "group": "crew", "every": True}, "do": [pay]})

    def test_viewer_of_loops_and_chances(self):
        level = {"ask": "rule_read", "owner": "@member", "key": "level", "at_least": 5}
        plan = {"when": {"all": [{"chance": 0.5}, {"each": level, "members": ["ada", "bo"], "at_least": 1}]}, "do": "rule_evaluate"}
        row = dict(id="look", scope="town", runs_on="server", plan=plan, viewer=dict(issuer="ada", grants=[{**level, "owner": "ada"}]))
        seen = audit(dict(rows=[row]), self.registry, ["rules"])["viewers"]["look"]
        self.assertEqual([gap["path"] for gap in seen["gaps"]], ["look.plan.when.all[1].each[bo]"])
        self.plan({"do": [{"do": "rule_explain", "when": {"ask": "rule_read", "key": "gold", "is": 1}}]})

    def test_misspelled_parts(self):
        pay = {"do": "rule_change", "key": "coins", "amount": 1}
        when = {"ask": "rule_read", "key": "coins", "is": 0}
        self.plan({"_note": "for the author", "when": {"not": when, "_why": "start"}, "do": [{"when": when, "then": [pay], "_x": 1}]})
        self.refuse(r"plan.do\[0\] unknown fields \['esle'\]", {"do": [{"when": when, "then": [pay], "esle": [pay]}]})
        self.refuse(r"plan.when unknown fields \['at_leest'\]", {"when": {"any": [when], "at_leest": 1}, "do": [pay]})
        self.refuse(r"plan unknown fields \['wehn'\]", {"wehn": when, "do": [pay]})
        self.refuse(r"unknown fields \['evry'\]", {"when": {"each": when, "group": "crew", "evry": True}, "do": [pay]})
        self.refuse(r"steps\[0\] unknown arguments", {"do": "rule_each", "group": "crew", "steps": [{**pay, "amuont": 2}]})

    def test_committed_message_domains(self):
        # An optional module may be disabled. The selected durable kinds must still name the
        # producer that owns them, never a similarly named project event.
        rules = ROOT / "Source/ExtendedSQLRules/Private"
        kinds = (rules / "ESGCommitEvents.h").read_text(encoding="utf-8")
        group = re.compile(r'Add\(TEXT\("(\w+)"\), ([\w |]+), TEXT\("SQL\.\w+"\),\s*(' + TEXT + r')\);')
        owners, domains = {}, set()
        for owner, flags, names in group.findall(kinds):
            domains.update(flags.split(" | "))
            for name in literal(names).split():
                self.assertNotIn(name, owners)
                self.assertEqual(self.events[name]["feature"], owner, name)
                owners[name] = owner
        self.assertEqual(set(owners.values()), {v["feature"] for v in self.events.values()})
        self.assertFalse({"effect_tick", "effect_refused", "effect_cue", "rule_noted"} & owners.keys())
        plan = (rules / "ESGPlan.cpp").read_text(encoding="utf-8")
        channels = re.findall(r'Events\.Changes & FCommitEvents::(\w+)\) Publish\(ESGMessages::(\w+)\)', plan)
        self.assertCountEqual(domains, [flag for flag, tag in channels])
        module = (rules / "ExtendedSQLRulesModule.cpp").read_text(encoding="utf-8")
        contracts = re.findall(r'EFMessages::Register<FESGCommitMessage>\(TEXT\("Extended.SQLGameplay\.(\w+)"\)', module)
        self.assertCountEqual(contracts, [tag for flag, tag in channels])

    def test_events(self):
        pay = {"do": "rule_change", "key": "coins", "amount": 1}
        trigger = {"do": "rule_trigger", "trigger": "bells", "event": "rung", "revision": 0, "actions": [pay]}
        self.refuse("is reported by a feature", {"do": "rule_emit", "event": "fact_changed"})
        self.assertEqual(self.plan(trigger)["unknown_events"], {"rung": "row_0.plan.event"})
        self.assertNotIn("unknown_events", self.plan(trigger, {"do": "rule_emit", "event": "rung", "tower": "north"}))
        self.assertNotIn("unknown_events", self.plan({**trigger, "event": "job_finished"}))


if __name__ == "__main__":
    unittest.main()
