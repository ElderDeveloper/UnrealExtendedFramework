"""Managed calculation and clock contract regressions."""
from contextlib import closing
import sqlite3
import unittest

from esql_source import configure_functions, contracts, encoded, register_calculation, unregister_calculation


class CalculationTests(unittest.TestCase):
    def test_world_time_and_typed_callback(self):
        with closing(sqlite3.connect(":memory:")) as db:
            register_calculation("double_test", lambda known, given: int(known) * int(given))
            self.addCleanup(unregister_calculation, "double_test")
            profile = {"calculations": ["double_test"]}
            sql = """SELECT esql_now_us(),esql_now(),esql_call(/*name*/'double_test','4','2'),
                     'esql_call(''fake'')' -- esql_call('also_fake')
                     """
            configure_functions(db, profile, {"id": "probe"}, [sql], executing=True, clock_us=1729871)
            self.assertEqual(db.execute(sql).fetchone()[:3], (1729871, 1.729871, 8))
            with self.assertRaisesRegex(ValueError, "duplicate"):
                register_calculation("double_test", lambda a, b: 0)
            with self.assertRaisesRegex(ValueError, "clock"):
                configure_functions(db, profile, {"id": "probe"}, [sql], clock_us=-1)
            with self.assertRaisesRegex(ValueError, "Unregistered"):
                configure_functions(db, {}, {"id": "probe"}, [sql])

    def test_dynamic_whitelist(self):
        with closing(sqlite3.connect(":memory:")) as db:
            profile = {"calculations": ["declared", "extra"]}
            sql = "SELECT esql_call(:id,'{}','{}') AS result;"
            spec = dict(id="probe", version=1, mode="read", cardinality="one",
                        parameters=[dict(id="in_id", name="id", type="text")],
                        columns=[dict(id="out_data", alias="result", type="text")])
            files = {"queries/probe.sql": sql, "queries/probe.contract.json": encoded(spec).decode()}
            with self.assertRaisesRegex(ValueError, "Dynamic"):
                contracts(db, files, "queries", profile, None, {})
            spec["calculations"] = ["declared"]
            files["queries/probe.contract.json"] = encoded(spec).decode()
            contracts(db, files, "queries", profile, None, {})
            with self.assertRaisesRegex(ValueError, "Missing fixture"):
                configure_functions(db, profile, spec, [sql], executing=True)
            for key in profile["calculations"]:
                register_calculation(key, lambda known, given: "001")
                self.addCleanup(unregister_calculation, key)
            configure_functions(db, profile, spec, [sql], executing=True)
            self.assertEqual(db.execute(sql, dict(id="declared")).fetchone(), ("001",))
            with self.assertRaises(sqlite3.OperationalError):
                db.execute(sql, dict(id="extra")).fetchone()


if __name__ == "__main__":
    unittest.main()
