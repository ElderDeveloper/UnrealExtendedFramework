"""Workshop adapter tests using invented, in-memory catalog rows."""
import sqlite3
import unittest

from convert_workshop import extract


class WorkshopAdapter(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(":memory:")
        self.addCleanup(self.db.close)
        self.db.executescript("""
        CREATE TABLE item_def(item_def_id, item_type, weight, max_stack, traits_json);
        INSERT INTO item_def VALUES
            ('lesson','Rune',0.25,1,'{"Rune":{"family":{"value":"tools"}}}'),
            ('shield','Material',0,10,'{}'), ('ingot','Material',0.5,6,'{}');
        CREATE TABLE rune_family(rune_family_id, gold_cost, bar_item_def_id, bar_quantity, can_upgrade, material_quantity);
        INSERT INTO rune_family VALUES('tools',11,'ingot',1,1,0);
        CREATE TABLE rune_upgrade_odds(from_level,base_success,destroy_share);
        INSERT INTO rune_upgrade_odds VALUES(0,1,0),(2,0.8,0.3),(5,0.5,0.4);
        CREATE TABLE config(config_key,value);
        INSERT INTO config VALUES('rune_bench.lesson_rune','lesson'),
            ('rune_bench.warding_seal_item_def_id','shield'),
            ('rune_bench.warding_seal_min_level','3'),
            ('rune_bench.warding_seal_max_per_attempt','1'),
            ('rune_bench.upgrade_gold_growth','1.2'),
            ('rune_bench.upgrade_bar_growth','1.3');
        """)

    def test_recipe_uses_starting_level_and_family_link(self):
        data = extract(self.db)
        self.assertEqual(data["upgrade"], dict(level=3, gold=22, bars=3, chance=0.8, destroy_share=0.3))
        self.assertEqual(data["target"], dict(do="item_define", item="lesson", weight=0.25, max_stack=1))
        self.assertEqual(data["stock"]["do"], [
            dict(do="item_define", item="shield", weight=0, max_stack=10),
            dict(do="item_define", item="ingot", weight=0.5, max_stack=6)])

    def test_exact_half_rounds_down(self):
        self.db.executescript("""
            UPDATE config SET value='1' WHERE config_key LIKE '%min_level';
            UPDATE config SET value='0.5' WHERE config_key LIKE '%bar_growth';
            UPDATE rune_family SET bar_quantity=10;
            UPDATE rune_upgrade_odds SET from_level=1 WHERE from_level=2;
        """)
        self.assertEqual(extract(self.db)["upgrade"]["bars"], 2)

    def test_rejects_unsupported_recipe_or_invalid_protection(self):
        for statement in (
            "UPDATE rune_family SET material_quantity=2",
            "UPDATE rune_family SET can_upgrade=0",
            "UPDATE rune_upgrade_odds SET destroy_share=0",
            "UPDATE item_def SET max_stack=3 WHERE item_def_id='ingot'",
            "DELETE FROM item_def WHERE item_def_id='shield'",
            "UPDATE config SET value='ingot' WHERE config_key LIKE '%seal_item_def_id'",
            "UPDATE config SET value='2' WHERE config_key LIKE '%per_attempt'",
        ):
            with self.subTest(statement=statement):
                self.db.execute(statement)
                with self.assertRaises(ValueError):
                    extract(self.db)
                self.db.rollback()


if __name__ == "__main__":
    unittest.main()
