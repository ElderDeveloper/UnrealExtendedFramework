"""Exercise the native frame projection and both updates against the shipped SQL schema."""
import json
import re
import sqlite3
import unittest

import gameplay


def embedded(path):
    """The statements of a native file, with the row layouts that the runtime puts in."""
    numbers = (gameplay.ROOT / "Source/ExtendedSQLRules/Private/ESGStorage.h").read_text(encoding="utf-8")
    oldest, newest = re.search(r"OldestLayout = (\d+), NewestLayout = (\d+)", numbers).groups()
    return [text.replace("@layout", f"version BETWEEN {oldest} AND {newest}").replace("@newest", newest)
            for text in re.findall(r'R"SQL\((.*?)\)SQL"', (gameplay.ROOT / "Source" / path).read_text(encoding="utf-8"), re.S)]


class FrameStatements(unittest.TestCase):
    def test_quest_sweep_proof(self):
        from verify_automation import quest_sweep
        message = "ESGQuestSweep histories=1000 runs=3000 session_reopens=64 preview_rollbacks=1000 receipt_replays=2000"
        entries = []
        report = dict(tests=[dict(fullTestPath="UnrealExtendedSQLGameplay.Quests.ThousandHistories",
                                  state="Success", entries=entries)])
        with self.assertRaises(ValueError):
            quest_sweep(report)
        entries.append(dict(event=dict(message=message)))
        self.assertEqual(quest_sweep(report)["runs"], 3000)
        entries[0]["event"]["message"] = message.replace("runs=3000", "runs=2999")
        with self.assertRaises(ValueError):
            quest_sweep(report)

    def test_frame_measurements(self):
        from verify_automation import frame_report
        def sample(index, worker=4999.9, caller=300):
            text = (f"Frame300 frame={index} read=1 write=2 bytes=3 worker_us={worker} "
                    f"callbacks_and_submit_us={caller} publish_us=5 latency_ms=6 read_us=1 projection_us=2 write_us=4")
            return dict(event=dict(message=text))

        rows = [sample(i) for i in range(9)]
        report = dict(tests=[dict(fullTestPath="UnrealExtendedSQLGameplay.Attributes.Frame300",
                                  state="Success", entries=rows)])
        self.assertTrue(frame_report(report, require_budget=True)["within_budget"])
        rows[8] = sample(8, worker=5000)
        rows[1] = sample(1, caller=300.1)
        self.assertEqual(frame_report(report)["over"], dict(worker_us=[8], callbacks_and_submit_us=[1]))
        with self.assertRaisesRegex(ValueError, "budget exceeded"):
            frame_report(report, require_budget=True)
        for bad in [sample(8, worker="nan"), sample(8, caller=-1), sample(7)]:
            rows[8] = bad
            with self.assertRaisesRegex(ValueError, "measurement or order"):
                frame_report(report)
        rows.pop()
        with self.assertRaisesRegex(ValueError, "9 Frame300"):
            frame_report(report)

    def setUp(self):
        source = "ExtendedSQLRules/Private/ESGFrame.inl"
        active, totals, tail = embedded(source)
        cached = re.search(r'Reuse = Active \+ TEXT\("([^"]+)"\) \+ Tail',
                           (gameplay.ROOT / "Source" / source).read_text(encoding="utf-8"))[1]
        projection, self.uniform, self.shared_revision, self.owners, self.values = embedded("ExtendedSQLAttributes/Private/ESGAttributeFrames.cpp")
        self.query = active + totals + tail + projection
        self.cached = active + cached + tail + projection
        db = self.db = sqlite3.connect(":memory:")
        self.addCleanup(db.close)
        db.executescript("".join(gameplay.schema().values()))
        db.execute("INSERT INTO rule_scope VALUES('arena',5,10)")
        db.execute("""INSERT INTO rule_state VALUES('arena','attributes',2,'{"owners":{},"serial":300}')""")
        self.health = dict(kind="pool", writer="resource", whole=True, minimum=-50,
                           maximum=100, limit=100, available=True)
        inputs, patches, owners = [], {}, {}
        for i in range(300):
            key = f"wolf_{i}"
            db.execute("INSERT INTO attribute_owner VALUES ('arena',?,?,3,?)",
                       (key, i + 1, json.dumps(dict(readers={}, attributes={}, sources={}))))
            db.execute("INSERT INTO attribute_value VALUES ('arena',?,'health',2,100,100,100,1,?)",
                       (key, json.dumps(self.health)))
            db.execute("""INSERT INTO attribute_value VALUES ('arena',?,'private',1,777,777,NULL,NULL,'{}')""", (key,))
            if i % 3 == 0:
                inputs.append(dict(do="attribute_change", attribute="health", owner=key, amount=-1))
                patches[key] = ["health", 100, 99, -50, 150, 2]
                owners[key] = [i+1, 3]
        db.execute("""INSERT INTO attribute_source VALUES ('arena','wolf_0','item','charm',7,'{"parts":[]}')""")
        db.execute("""INSERT INTO attribute_owner VALUES ('other','wolf_0',1,3,'{}')""")
        db.execute("""INSERT INTO attribute_value VALUES ('other','wolf_0','health',2,100,100,100,1,'{}')""")
        self.params = dict(scope="arena", issuer="ada", request="batch", value_limit=1048576,
                           plan=json.dumps(dict(do="attribute_settle", steps=inputs)),
                           deltas=json.dumps(patches), owners=json.dumps(owners))
        self.common, bindings = self.bind_owners(owners)
        self.params.update(bindings)

    def bind_owners(self, owners):
        slots = (len(owners) + 15) // 16 * 16
        ordered = sorted(owners) + [None] * (slots - len(owners))
        args = {f"o{i}": key for i, key in enumerate(ordered)}
        return self.uniform.replace("@keys", ",".join(":" + key for key in args)), args

    def test_uniform_owner_bindings_across_shrinking_batches(self):
        db = self.db
        # Reuse each prepared statement with successively more NULL slots.
        for count in range(128, 1, -1):
            owners = [f"wolf_{i}" for i in reversed(range(count))]
            sql, args = self.bind_owners(owners)
            db.execute("SAVEPOINT update_batch")
            try:
                params = dict(args, scope="arena", f="health", n=99, low=-50, span=150, rev=2, prior=100)
                self.assertEqual(db.execute(sql, params).rowcount, count)
                actual = db.execute("SELECT scope,owner,field FROM attribute_value WHERE units=99 ORDER BY owner")
                self.assertEqual(actual.fetchall(), [("arena", owner, "health") for owner in sorted(owners)])
                self.assertEqual(db.execute(sql, params).rowcount, 0)
            finally:
                db.execute("ROLLBACK TO update_batch")
                db.execute("RELEASE update_batch")

    def test_uniform_changes_match_distinct_updates(self):
        p = dict(self.params, f="health", n=99, low=-50, span=150, rev=2, prior=100)
        plan = " ".join(row[-1] for row in self.db.execute("EXPLAIN QUERY PLAN " + self.common, p))
        self.assertIn("SEARCH v USING PRIMARY KEY (scope=? AND owner=? AND field=?)", plan)

        def run(update):
            self.db.execute("SAVEPOINT verify")
            try:
                counts = [self.db.execute(q, p).rowcount for q in (update, self.owners)]
                return counts, list(self.db.execute("SELECT * FROM attribute_value ORDER BY scope,owner,field"))
            finally:
                self.db.execute("ROLLBACK TO verify")
                self.db.execute("RELEASE verify")

        self.assertEqual(run(self.common), run(self.values))
        self.db.execute("UPDATE attribute_owner SET generation=999 WHERE scope='arena' AND owner='wolf_3'")
        self.db.execute("UPDATE attribute_value SET units=97 WHERE scope='arena' AND owner='wolf_6'")
        self.db.execute("UPDATE attribute_value SET changes=9 WHERE scope='arena' AND owner='wolf_9'")
        self.assertEqual(run(self.common), run(self.values))
        self.assertEqual(run(self.common)[0], [98, 99])

    def test_shared_owner_revision_preserves_the_generation_fence(self):
        owners = json.loads(self.params["owners"])
        compact = dict(self.params, owner_rev=3, owners=json.dumps({k: v[0] for k, v in owners.items()}))
        db = self.db
        plan = " ".join(r[-1] for r in db.execute("EXPLAIN QUERY PLAN " + self.shared_revision, compact))
        self.assertIn("SEARCH a USING PRIMARY KEY (scope=? AND owner=?)", plan)
        self.assertNotIn("MATERIALIZE", plan)

        def run(sql, args):
            db.execute("SAVEPOINT compare")
            try:
                count = db.execute(sql, args).rowcount
                return count, db.execute("SELECT * FROM attribute_owner ORDER BY scope,owner").fetchall()
            finally:
                db.execute("ROLLBACK TO compare")
                db.execute("RELEASE compare")

        for n in (100, 99, 98):
            if n == 99:
                db.execute("UPDATE attribute_owner SET generation=998 WHERE scope='arena' AND owner='wolf_0'")
            if n == 98:
                db.execute("UPDATE attribute_owner SET changes=4 WHERE scope='arena' AND owner='wolf_3'")
            result = run(self.shared_revision, compact)
            self.assertEqual(result[0], n)
            self.assertEqual(result, run(self.owners, self.params))

    def test_reused_totals_preserve_live_rows_and_events(self):
        db, params = self.db, self.params
        cold = db.execute(self.query, params).fetchall()
        self.assertEqual(cold[0][4], 902)
        db.execute("""INSERT INTO rule_state VALUES('arena','rules',2,'{"seq":2,"trimmed":0}')""")
        payloads = ['{"name":"\u00e9"}', '{"name":"longer"}']
        db.executemany("INSERT INTO rule_event VALUES('arena',?,'change',10,?)", enumerate(payloads, 1))
        db.execute("UPDATE attribute_value SET amount=81,units=81,rounded=81 WHERE owner='wolf_0' AND field='health'")
        fresh = db.execute(self.query, params).fetchall()
        warm = db.execute(self.cached, params).fetchall()
        self.assertEqual(fresh[0][4:7], cold[0][4:7])
        self.assertEqual(warm[0][4:7], (0, 0, 0))
        self.assertEqual(warm[0][:4] + cold[0][4:7] + warm[0][7:], fresh[0])
        self.assertEqual(warm[1:], fresh[1:])
        self.assertEqual(warm[1][6], 81)
        self.assertEqual(warm[0][7:10], (2, 1, 2))
        self.assertEqual(warm[0][11], sum(len(p.encode()) + 112 for p in payloads))
        for sql in (self.query, self.cached):
            small = dict(params, value_limit=255 + max(len(p.encode()) for p in payloads))
            self.assertNotIn(-1, [r[0] for r in db.execute(sql, small)])
        # A custom trigger can change storage costs during a numeric update.
        db.execute("""CREATE TRIGGER change_metadata AFTER UPDATE ON attribute_owner
                      BEGIN UPDATE attribute_source SET body='{}' WHERE owner=new.owner; END""")
        self.assertNotIn(-1, [r[0] for r in db.execute(self.query, params)])

    def test_indexed_owners_and_eligibility(self):
        db, params = self.db, self.params
        rows = db.execute(self.query, params).fetchall()
        # An absent rules header is distinct from an existing empty JSON object.
        self.assertEqual(rows[0][:5], (-1, 5, 10, None, 902))
        self.assertEqual([r[1] for r in rows[1:]], list(json.loads(params["deltas"])))
        self.assertEqual(rows[-1][:9], (99, "wolf_297", "health", 298, 3, 2, 100, -50, 100))
        self.assertEqual(json.loads(rows[-1][9]), self.health)
        self.assertTrue(all(not r[9] for r in rows[1:-1]))
        # The budget CTE totals the whole scope. The joins and updates must
        # use the complete primary keys for the requested owners and fields.
        owner_key = "SEARCH a USING PRIMARY KEY (scope=? AND owner=?)"
        value_key = "SEARCH v USING PRIMARY KEY (scope=? AND owner=? AND field=?)"
        for statement, keys in ((self.query, [owner_key, value_key]),
                                (self.values, [value_key]), (self.owners, [owner_key])):
            explain = "\n".join(row[-1] for row in db.execute("EXPLAIN QUERY PLAN " + statement, params))
            for key in keys:
                self.assertIn(key, explain)
        self.assertEqual(db.execute(self.values, params).rowcount, 100)
        self.assertEqual(db.execute(self.owners, params).rowcount, 100)
        self.assertEqual(db.execute(self.values, params).rowcount, 0)
        self.assertEqual(db.execute(self.owners, params).rowcount, 0)
        for row in db.execute("""SELECT a.scope,a.owner,a.changes,v.changes,v.amount,v.rounded,v.units,v.share
                                  FROM attribute_owner a JOIN attribute_value v USING(scope,owner)
                                  WHERE v.field='health'"""):
            scope, owner, revision, changes, amount, rounded, units, share = row
            changed = scope == "arena" and int(owner[5:]) % 3 == 0
            self.assertEqual(revision, 3 + changed)
            self.assertEqual(changes, 2 + changed)
            self.assertEqual((amount, rounded, units), (100-changed,)*3)
            self.assertAlmostEqual(share, (150-changed)/150)
        self.assertEqual(db.execute("""SELECT count(*) FROM attribute_value WHERE field='private'
                                       AND amount=777 AND units IS NULL AND share IS NULL AND changes=1""").fetchone(), (300,))
        self.assertEqual(db.execute("SELECT sequence,body FROM attribute_source").fetchall(), [(7, '{"parts":[]}')])
        self.assertEqual(db.execute("""SELECT count(*) FROM attribute_value WHERE scope='arena' AND field='health'
                                       AND body=?""", (json.dumps(self.health),)).fetchone(), (300,))

    def test_atomic_revision_guards(self):
        db, params = self.db, self.params
        for table, assignment, counts in [
                ("attribute_value", "changes=3", (99, 100)),
                ("attribute_value", "units=90", (99, 100)),
                ("attribute_owner", "changes=4", (100, 99)),
                ("attribute_owner", "generation=99", (100, 99))]:
            db.execute("SAVEPOINT stale")
            db.execute(f"UPDATE {table} SET {assignment} WHERE scope='arena' AND owner='wolf_3'")
            db.execute("SAVEPOINT frame")
            self.assertEqual(tuple(db.execute(q, params).rowcount for q in (self.values, self.owners)), counts)
            # Rules requires 100 changes on both statements. Reject the whole
            # transaction even when only the second statement misses a row.
            db.execute("ROLLBACK TO frame")
            self.assertEqual(db.execute("SELECT count(*) FROM attribute_value WHERE amount=99").fetchone(), (0,))
            self.assertEqual(db.execute("""SELECT changes FROM attribute_owner WHERE scope='arena'
                                           AND owner='wolf_0'""").fetchone(), (3,))
            db.execute("ROLLBACK TO stale")
            db.execute("RELEASE stale")

    def test_shared_metadata_requires_a_valid_first_row(self):
        db, params = self.db, self.params
        ordinary = db.execute(self.query, params).fetchall()
        db.execute("""UPDATE attribute_owner SET body='{"attributes":{},"readers":{},"sources":{}}'
                      WHERE scope='arena'""")
        compact = db.execute(self.query, params).fetchall()
        self.assertEqual(ordinary[1:], compact[1:])
        self.assertEqual(len(compact), 101)

        # All requested bodies can match and still be unusable. Step zero
        # must qualify independently. Missing indices force the C++ fallback.
        for update in [
                "UPDATE attribute_value SET body=json_set(body,'$.cap_id','cap') WHERE field='health'",
                "UPDATE attribute_value SET body=json_set(body,'$.available',json('false')) WHERE field='health'",
                "UPDATE attribute_value SET share=NULL WHERE owner='wolf_0'",
                "UPDATE attribute_owner SET body=json_set(body,'$.readers.health',json('{}')) WHERE owner='wolf_0'",
                "DELETE FROM attribute_value WHERE owner='wolf_0' AND field='health'"]:
            db.execute("SAVEPOINT bad_first")
            db.execute(update)
            result = db.execute(self.query, params).fetchall()
            self.assertNotIn(0, [r[0] for r in result], update)
            self.assertLess(len(result), len(compact))
            db.execute("ROLLBACK TO bad_first")
            db.execute("RELEASE bad_first")

        # Private readers and other field metadata on a later owner cannot
        # piggyback on the valid first row. Equal bodies never share numbers.
        db.execute("""UPDATE attribute_owner SET body=json_set(body,'$.readers.health',json('{}'))
                      WHERE owner='wolf_6'""")
        db.execute("""UPDATE attribute_value SET body=json_set(body,'$.formula',json('{}'))
                      WHERE owner='wolf_9' AND field='health'""")
        db.execute("""UPDATE attribute_value SET units=81,amount=81,rounded=81,changes=7
                      WHERE owner='wolf_12' AND field='health'""")
        rows = db.execute(self.query, params).fetchall()
        self.assertEqual([r[0] for r in rows], [-1, 0, 1, *range(4, 100)])
        self.assertEqual(rows[3][5:7], (7, 81))

    def test_ineligible_rows_force_full_evaluation(self):
        db, params = self.db, self.params
        for table, assignment in [
                ("attribute_owner", "body=json_set(body,'$.readers.health',json('{}'))"),
                ("attribute_owner", "body=json_set(body,'$.quarantine',1)"),
                ("attribute_owner", "body=json_remove(body,'$.readers')"),
                ("attribute_owner", "body=json_remove(body,'$.attributes')"),
                ("attribute_owner", "body=json_set(body,'$.attributes.health',json('{}'))"),
                ("attribute_owner", "body=json_set(body,'$.sources','{}')"),
                ("attribute_owner", "body=json_set(body,'$.generation',1)"),
                ("attribute_value", "body=json_set(body,'$.units',100)"),
                ("attribute_value", "body=json_set(body,'$.share',NULL)"),
                ("attribute_value", "body=json_set(body,'$.absorbed_by','ward')"),
                ("attribute_value", "body=json_set(body,'$.writer','external')"),
                ("attribute_value", "body=json_set(body,'$.cap_id','capacity')"),
                ("attribute_value", "body=json_set(body,'$.formula',json('{}'))"),
                ("attribute_value", "body=json_set(body,'$.whole',json('false'))"),
                ("attribute_value", "body=json_set(body,'$.available',json('false'))"),
                ("attribute_value", "body=json_set(body,'$.scale',10)"),
                ("attribute_value", "amount=83"), ("attribute_value", "units=NULL"),
                ("attribute_value", "rounded=80"), ("attribute_value", "share=NULL")]:
            db.execute("SAVEPOINT invalid")
            db.execute(f"UPDATE {table} SET {assignment} WHERE scope='arena' AND owner='wolf_3'")
            self.assertEqual(len(db.execute(self.query, params).fetchall()), 100, assignment)
            db.execute("ROLLBACK TO invalid")
            db.execute("RELEASE invalid")
        db.execute("DELETE FROM attribute_value WHERE scope='arena' AND owner='wolf_0' AND field='health'")
        self.assertEqual(len(db.execute(self.query, params).fetchall()), 100)
        for insert in ["INSERT INTO rule_record VALUES('arena','rules','readers','review','{}')",
                       "INSERT INTO rule_record VALUES('arena','attributes','owners','old','{}')",
                       "INSERT INTO rule_receipt VALUES('arena','ada','batch','{}','{}')"]:
            db.execute("SAVEPOINT inactive")
            db.execute(insert)
            self.assertEqual(db.execute(self.query, params).fetchall(), [])
            db.execute("ROLLBACK TO inactive")
            db.execute("RELEASE inactive")


if __name__ == "__main__":
    unittest.main()
