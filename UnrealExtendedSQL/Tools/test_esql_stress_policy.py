"""The source builder and the live draft must agree on restrictive parent policies."""
import json
from pathlib import Path
import unittest

from esql_source import build, read_tree
from test_esql import Workspace as _Fixture


SAMPLE = Path(__file__).resolve().parents[1] / "Samples/Expedition"
PILOT = "policies/pilot.policy.json"
PROGRESS = "policies/progress.policy.json"


class ParentAudience(unittest.TestCase):
    setUp = _Fixture.setUp
    call = _Fixture.call

    def test_build(self):
        files = read_tree(SAMPLE)
        child = json.loads(files[PROGRESS])
        parent = dict(kind="same_as", table="pilot", column="pilot_id")
        rule = dict(id="mission_visible", version=2, inputs=["mission_id", "stars"])
        combined = dict(parent, rule=rule)

        def compile_rule(audience, **changes):
            build({**files, PROGRESS: json.dumps(dict(child, audience=audience, **changes))})

        compile_rule(parent)
        compile_rule(combined, column_audiences=dict(stars="server_only"))
        compile_rule(dict(kind="custom", rule=rule))
        for bad in (dict(combined, extra=True), dict(combined, owner_column="pilot_id"), dict(parent, rule=None),
                    dict(kind="custom"), dict(kind="everyone", rule=rule), dict(kind="server_only", rule=rule),
                    dict(parent, table="progress"), dict(parent, table="missing"), dict(parent, column="stars")):
            with self.subTest(audience=bad), self.assertRaises(ValueError):
                compile_rule(bad)
        for change in (dict(extra=True), dict(id=""), dict(version=True), dict(version=0), dict(version=2**31),
                       dict(inputs=["unknown"]), dict(inputs=["stars", "stars"]), dict(inputs="stars")):
            with self.subTest(rule=change), self.assertRaises(ValueError):
                compile_rule(dict(parent, rule=dict(rule, **change)))
        for grant in (None, "owner", "custom", "mission_visible"):
            with self.subTest(grant=grant), self.assertRaises(ValueError):
                compile_rule(combined, column_audiences=dict(stars=grant))
        with self.assertRaisesRegex(ValueError, "unknown member in fields"):
            compile_rule(combined, fields=[dict(column="stars", type="number", path=[], audience="everyone", rule=rule)])

    def test_live_parent_edits(self):
        self.src, self.work = SAMPLE, self.root / "sample"
        self.call("overview")
        files = read_tree(SAMPLE)
        child = json.loads(files[PROGRESS])
        child["audience"] = dict(kind="same_as", table="pilot", column="pilot_id",
                                 rule=dict(id="mission_visible", version=2, inputs=["mission_id"]))
        self.call("file_save", path=PROGRESS, text=json.dumps(child))
        pilot = json.loads(files[PILOT])
        pilot["audience"]["kind"] = "server_only"
        for text in (None, json.dumps(pilot)):
            with self.subTest(text=text), self.assertRaisesRegex(ValueError, "published policy"):
                self.call("file_save", path=PILOT, text=text)
        crew = "policies/crew_state.policy.json"
        state = json.loads(files[crew])
        state["audience"] = dict(kind="same_as", table="crew_state", column="crew_id")
        with self.assertRaisesRegex(ValueError, "Cyclic policy"):
            self.call("file_save", path=crew, text=json.dumps(state))


del _Fixture


if __name__ == "__main__":
    unittest.main()
