"""Synthetic checks for private fixture generation and archived balance verification."""
import json
import unittest

import verify_world
import world_fixture as world


class WorldFixture(unittest.TestCase):
    def test_payout_rounding(self):
        config = {"edge": "0.10", "limit": "2.50"}
        games = [
            (dict(game="symbols", pays=[3]), 40),
            (dict(game="wheel", segments=[dict(pays=0), dict(pays=1)]), 20),
            (dict(game="race", chances=[0.3], margin=dict(config="edge"), round_to=0.25), 30),
            (dict(game="ladder", ranks=8, copies=2, edge=dict(config="edge"),
                  max_mult=dict(config="limit"), round_to=0.25), 15),
        ]
        for rules, expected in games:
            with self.subTest(game=rules["game"]):
                self.assertEqual(world.house(rules, 10, config), expected)
        with self.assertRaises(ValueError):
            world.house({"game": "other"}, 10, {})

    def test_independent_prices(self):
        row = dict(minigame_id="practice", stake_policy="pool", rules_json='{"ante":{"config":"cost"}}',
                   is_enabled=True, max_seats=2, round_seconds=60, entry_gold=3)
        cfg = {"cost": "20", "city.pool_rake": "0.075"}
        limits = dict(max_stake=20, period_win_cap=35)
        case = world.tournament(row, cfg, limits)
        expected = {r["key"]: r["expect"] for r in case["steps"]}
        self.assertEqual(expected["settled"], dict(claims=39, fee=1, retained=0))
        self.assertEqual(expected["balance"]["value"], 1016)
        self.assertEqual(expected["bank"]["value"], 980)
        self.assertEqual(expected["free"]["value"], 0)
        self.assertFalse(expected["owed"]["delivered"])
        for changed in ({"max_stake": 19}, {"period_win_cap": 18}):
            with self.assertRaises(ValueError):
                world.tournament(row, cfg, {**limits, **changed})

    def test_quest_assignment_snapshot(self):
        rows = [dict(kind="quest", challenge_id="goal", quest_type="visit", slots=1)]
        for name in ("required", "shared", "last"):
            rows.append(dict(kind="card", challenge_id=name, quest_type="visit", fits_json='["goal"]',
                             start="enter", done="leave", site_tags_json='["supported"]',
                             rift_id="island" if name == "required" else ""))
        steps = {step["key"]: step for step in world.challenge(rows)["steps"]}
        self.assertNotIn("fallback", json.loads(steps["missing"]["plan"])["sites"])
        assignment = json.loads(steps["assign"]["plan"])
        shuffled = json.loads(steps["assign"]["shuffled"])
        self.assertEqual(assignment, shuffled)
        self.assertEqual(list(reversed(assignment["sites"])), list(shuffled["sites"]))
        self.assertEqual(steps["previous"]["reason"], "stale_attempt")
        rows[0]["slots"] = 2
        with self.assertRaises(ValueError):
            world.challenge(rows)

    def test_archive_rejects_event_gap_and_double_payment(self):
        first = dict(event="fact_changed", seq=1, owner="crew", key="funds", before=0, value=10)
        last = dict(first, seq=2, before=10, value=20)
        amounts, counts = verify_world.reconstruct([first, last], "test")
        self.assertEqual(amounts["crew", "funds"], 20)
        self.assertEqual(counts["fact_changed"], 2)
        for invalid in (dict(last, seq=3), dict(last, before=5), first):
            with self.assertRaises(ValueError):
                verify_world.reconstruct([first, invalid], "test")

    def test_archive_rejects_rewritten_receipt(self):
        case, add = world.case("solo", "none")
        add("enter", world.change(5), expect={"value": 5})
        event = dict(event="fact_changed", seq=1, owner="alice", key="gold", before=0, value=5)
        first = dict(request="enter", revision=1, reason="", output=dict(value=9), events=[event])
        with self.assertRaisesRegex(ValueError, "enter value"):
            verify_world.competition(case, [first])
        first["revision"] = 2
        with self.assertRaisesRegex(ValueError, "revision mismatch"):
            verify_world.competition(case, [first])


if __name__ == "__main__":
    unittest.main()
