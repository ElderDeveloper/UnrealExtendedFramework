"""Source checks exercise the same compiler used to publish an Extended SQL profile."""
from pathlib import Path
from contextlib import closing
import json
import re
import shutil
import sqlite3
import tempfile
import unittest
import gameplay as game
from test_frames import embedded

EXAMPLE = game.ROOT / "Samples/Saltmere/Saltmere.db"


class GameplaySource(unittest.TestCase):
    def test_prior_world_identities(self):
        # Digests of the exact pre-attribute generated World.sql documents.
        for tables, expected in (
                (game.record_schema(), "61caa572365f948bb1c9b9a9b51115c9a3b12e3b897d5abf21d59627cf60638b"),
                (game.attachment_schema(), "c3fc24e66010377efdef8e47aaff1abd2e2d70fa3baf25d3d83284582b444abf")):
            ddl = "".join(tables[key] for key in sorted(tables))
            self.assertEqual(game.sha256(ddl.encode()).hexdigest(), expected)
        self.assertEqual(game.world_release(game.compose(["attributes"])), 4)

    def migrate_attributes(self, db, rows, header='{"owners":{},"serial":3}'):
        owner = (game.ROOT / "Source/ExtendedSQLRules/Private/ESGReleases.cpp").read_text(encoding="utf-8")
        _, split_check, migration, checks = embedded("ExtendedSQLRules/Private/ESGReleases.cpp")
        keep = re.search(r'Copy\.KeepWhere = TEXT\("([^"]+)"\)', owner)[1]
        db.executescript("".join(game.schema().values()))
        db.execute("ATTACH ':memory:' AS old")
        db.executescript("".join(s.replace("CREATE TABLE ", "CREATE TABLE old.", 1)
                                 for s in game.attachment_schema().values()))
        db.execute("INSERT INTO old.rule_scope VALUES('port',7,112)")
        db.execute("INSERT INTO old.rule_scope VALUES('harbor',1,1)")
        db.execute("INSERT INTO old.rule_receipt VALUES ('port','ada','won','{}','{}')")
        db.execute("INSERT INTO old.sql_attachment_index VALUES ('seal',1,'stamp',1)")
        db.execute("INSERT INTO old.sql_attachment_data VALUES ('seal',X'01')")
        if header is not None:
            db.execute("INSERT INTO old.rule_state VALUES('port','attributes',2,?)", (header,))
        db.execute("INSERT INTO old.rule_record VALUES('port','attributes','relations','crew',?)", ('{"v":{}}',))
        db.executemany("INSERT INTO old.rule_record VALUES('port','attributes','owners',?,?)",
                       [(key, data if isinstance(data, str) else json.dumps(dict(v=data))) for key, data in rows.items()])
        for table in game.attachment_schema():
            suffix = " WHERE " + keep if table == "rule_record" else ""
            db.execute(f"INSERT INTO main.{table} SELECT * FROM old.{table} AS old_row" + suffix)
        db.executescript(migration)
        for check in (split_check + checks).split(";"):
            if check.strip() and db.execute(check).fetchone() is not None:
                raise ValueError("rejected by release validation")

    def test_attribute_projection_roundtrip(self):
        hp = dict(changes=8, amount=12.25, rounded=12.25, units=1225, share=0.6125,
                  kind="pool", scale=100, maximum=20, writer="resource")
        fame = dict(changes=4, amount=-3.125, rounded=-3.125, writer="open",
                    available=True, tags=[False, 0, None, "null", "café"], limit=1e100)
        bonus = dict(sequence=5, parts=[dict(attribute="fame", key="rare", amount=-1.125, op="add")])
        live = dict(generation=1, changes=12, attributes=dict(hp=hp, fame=fame), sequence=5,
                    sources={"effects/boost": bonus}, readers={"hp": ["fame"]})
        archived = dict(live, generation=2, changes=13, set_id="district", pending_version=2,
                        quarantine=live["attributes"], attributes={})
        owners = dict(ada=live, visitor=archived, crew=dict(generation=3, changes=1, attributes={"hp": hp}))
        with closing(sqlite3.connect(":memory:")) as db:
            self.migrate_attributes(db, owners)
            for table in ("attribute_owner", "attribute_value", "attribute_source"):
                self.assertEqual(db.execute("SELECT wr,strict FROM pragma_table_list WHERE name=?",
                                            (table,)).fetchone(), (1, 1))
            self.assertEqual(db.execute("SELECT family,entity FROM rule_record").fetchall(), [("relations", "crew")])
            rebuilt = {}
            for k, gen, rev, body in db.execute("SELECT owner,generation,changes,body FROM attribute_owner"):
                parent = json.loads(body)
                self.assertFalse({"changes", "generation"} & parent.keys())
                self.assertEqual(parent["attributes"], {})
                self.assertEqual(parent.get("sources", {}), {})
                rebuilt[k] = dict(parent, changes=rev, generation=gen)
            for _, k, field, rev, amount, rounded, units, share, body in db.execute("SELECT * FROM attribute_value"):
                raw = json.loads(body)
                self.assertFalse({"changes", "amount", "rounded", "units", "share"} & raw.keys())
                value = dict(raw, changes=rev, amount=amount, rounded=rounded)
                if units is not None:
                    value["units"] = units
                if share is not None:
                    value["share"] = share
                rebuilt[k]["attributes"][field] = value
            for _, k, provider, source, seq, body in db.execute("SELECT * FROM attribute_source"):
                self.assertNotIn("sequence", json.loads(body))
                rebuilt[k]["sources"][provider + "/" + source] = dict(json.loads(body), sequence=seq)
            self.assertEqual(rebuilt, owners)
            self.assertEqual(db.execute("SELECT count(*) FROM old.rule_record").fetchone(), (4,))
            queries = game.queries()
            for key, params, expected in (
                    ("attribute_owner_read", {}, (1, 12)),
                    ("attribute_value_read", dict(field="hp"), (8, 12.25, 12.25, 1225, 0.6125)),
                    ("attribute_value_read", dict(field="fame"), (4, -3.125, -3.125, None, None)),
                    ("attribute_source_read", dict(provider="effects", source="boost"), (5,))):
                sql, spec = queries[key]
                args = dict(scope="port", owner="ada", **params)
                self.assertEqual(db.execute(sql, args).fetchone()[:-1], expected)
                self.assertIn("PRIMARY KEY", db.execute("EXPLAIN QUERY PLAN " + sql, args).fetchone()[-1])
                self.assertEqual({x["name"] for x in spec["parameters"]}, args.keys())
                for field in args:
                    self.assertEqual(db.execute(sql, {**args, field: "absent"}).fetchall(), [])

    def test_attribute_upgrade_scope_limit(self):
        # A single v3 owner can expand to 513 rows. Keep the other scope,
        # receipts and attachments out of the gameplay snapshot row budget.
        field = dict(amount=1, rounded=1, changes=1)
        rows = {f"hero_{i}": dict(generation=i+1, changes=1, attributes={
            f"field_{j}": field for j in range(512 if i < 15 else 493)}) for i in range(16)}
        with closing(sqlite3.connect(":memory:")) as db:
            self.migrate_attributes(db, rows, '{"owners":{},"relations":{},"serial":16}')
            self.assertEqual(db.execute("SELECT count(*) FROM attribute_value").fetchone(), (8192-19,))
        rows["hero_15"]["attributes"]["extra"] = field
        with closing(sqlite3.connect(":memory:")) as db, self.assertRaisesRegex(ValueError, "rejected"):
            self.migrate_attributes(db, rows, '{"owners":{},"relations":{},"serial":16}')

    def test_attribute_corruption_refused(self):
        value = dict(amount=1, changes=2, rounded=1)
        owner = dict(generation=1, changes=2, attributes=dict(fame=value))
        part = dict(attribute="fame", key="rare", amount=1, op="add")
        source = dict(sequence=2, parts=[part])
        errors = [dict(owner, changes=0), dict(owner, generation=True), dict(owner, attributes=None),
                  dict(owner, sources=[]), dict(owner, sources={"rules/": source}),
                  dict(owner, sources={"a/b/c": source}), dict(owner, sources={"bad": source}),
                  dict(owner, sources={"effects/boost": dict(source, sequence=0)}),
                  dict(owner, sources={"effects/boost": dict(source, parts=[dict(part, attribute="missing")])}),
                  dict(owner, pending_version=2, quarantine=owner["attributes"]),
                  dict(owner, attributes={}, pending_version=2, quarantine={"x": []}),
                  dict(owner, attributes={"bad.key": value}), dict(owner, attributes={"x": 7}),
                  '{"v":{"generation":1,"changes":2,"attributes":{},"changes":5}}',
                  json.dumps(dict(v=owner, unexpected=0))]
        for bad in [dict(amount=1, changes=1), dict(value, units=None), dict(value, share=False),
                    dict(value, rounded="5"), dict(value, units=1.5), dict(value, changes=-1)]:
            errors.append(dict(owner, attributes={"x": bad}))
        for entry in errors:
            with self.subTest(record=entry), closing(sqlite3.connect(":memory:")) as db:
                with self.assertRaises((ValueError, sqlite3.DatabaseError)):
                    self.migrate_attributes(db, {"ada": entry})
        for header in (None, "{}", '{"owners":{"ada":{}}}'):
            with self.subTest(header=header), closing(sqlite3.connect(":memory:")) as db:
                with self.assertRaisesRegex(ValueError, "rejected"):
                    self.migrate_attributes(db, {"ada": owner}, header)

    def test_upgrade_and_indexed_reads(self):
        # Read the actual release text so the same fixture exercises Unreal and the SQL compiler.
        migration, check = embedded("ExtendedSQLRules/Private/ESGReleases.cpp")[:2]
        with closing(sqlite3.connect(":memory:")) as db:
            db.executescript("".join(game.schema().values()))
            db.execute("ATTACH ':memory:' AS old")
            db.execute("CREATE TABLE old.rule_state(scope TEXT,module TEXT,version INTEGER,body TEXT)")
            history = {str(i): dict(seq=i, at=200+i, event="visit", actor="ada") for i in range(1, 78)}
            body = dict(facts={"ada": {"gold": 55}}, history=history, seq=77, trimmed=0, enabled=False,
                        members={"crew": {"leader": "ada", "ready": True}},
                        values={"flags": [True, False, None, "null"], "x": "a.b/!?", "other": 0.25})
            db.execute("INSERT INTO old.rule_state VALUES ('camp','rules',1,?)", (json.dumps(body),))
            # The base migrator copies these unchanged tables before running the release script.
            db.execute("INSERT INTO rule_scope VALUES ('camp',9,277)")
            db.execute("INSERT INTO rule_receipt VALUES ('camp','ada','won','{}','{}')")
            db.executescript(migration)
            self.assertFalse(db.execute(check).fetchall())
            sql = game.queries()

            def read(key, **args):
                return db.execute(sql[key][0], {"scope": "camp", **args}).fetchall()

            self.assertEqual(read("rule_scope_read"), [(9, 277)])
            self.assertEqual(read("rule_receipt_read", issuer="ada", request="won"), [("{}",)])
            self.assertEqual(read("rule_fact_value", owner="ada", fact="gold"), [(55,)])
            self.assertEqual(read("rule_fact_value", owner="bob", fact="gold"), [])
            self.assertEqual(read("rule_history_range"), [(0, 77)])
            page = read("rule_events_after", after=0, through=77)
            self.assertEqual(len(page), 64)
            page += read("rule_events_after", after=page[-1][0], through=77)
            self.assertEqual([json.loads(r[3]) for r in page], list(history.values()))
            for field in ("values", "members"):
                for entity, original in body[field].items():
                    rows = read("rule_entity_read", module="rules", family=field, entity=entity)
                    self.assertEqual(json.loads(rows[0][0]), {"v": original})
            header, = db.execute("SELECT body FROM rule_state").fetchone()
            self.assertIs(json.loads(header)["enabled"], False)
            self.assertEqual(json.loads(header)["history"], {})
            db.execute("DELETE FROM rule_event WHERE seq=5")
            self.assertTrue(db.execute(check).fetchall())
            # Restoring the count with an out-of-window key must still fail final validation.
            db.execute("INSERT INTO rule_event SELECT scope,78,event,clock_ms,json_set(payload,'$.seq',78) "
                       "FROM rule_event WHERE seq=77")
            self.assertTrue(db.execute(check).fetchall())

    def test_plan_audit(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "guards"
            game.create(path, ["items"], "guards")
            price = dict(do="rule_define", name="custom_price", version=1, params=dict(cost="int"),
                         actions=[dict(do="rule_change", key="coins", amount="$cost")])
            call = dict(do="custom_price", version=1, cost=-5)
            near = dict(ask="rule_world", name="distance", target="forge", version=2, at_most=30)
            body = dict(when=near, do=[call, dict(do="item_give", to="bag", item="ore")])
            rows = [dict(id=key, scope="town", runs_on="server", plan=plan)
                    for key, plan in [("install", price), ("purchase", body)]]
            document = dict(rows=rows, world_facts=[dict(name="distance", version=2)])
            result = game.audit(path, document)
            self.assertEqual(result["definitions"], 1)
            self.assertEqual(result["uses"]["coins"], ["install.plan.actions[0].key"])
            self.assertEqual(result["uses"]["custom_price"], ["purchase.plan.do[0].do"])
            self.assertEqual(result["uses"]["ore"], ["purchase.plan.do[1].item"])
            self.assertEqual(result["uses"]["distance"], ["purchase.plan.when.name"])
            from plancheck import audit
            registry = game.manifests()
            for obj, key, value, diagnostic in [
                    (call, "cost", True, "expected int"), (call, "version", 7, "custom_price version 7"),
                    (near, "version", 3, "unknown world fact"), (rows[1], "scope", "lake", "custom_price version 1"),
                    (near, "ask", "rule_change", "not a question"), (rows[1], "runs_on", "client", "server authority"),
                    (body["do"][1], "do", "loot_roll", "unavailable operation loot_roll"),
                    (body["do"][1], "do", "typo", r"purchase.plan.do\[1\].do"),
                    (price["actions"][0], "amount", "$typo", "install.plan.actions")]:
                before, obj[key] = obj[key], value
                with self.subTest(key=key, value=value), self.assertRaisesRegex(ValueError, diagnostic):
                    audit(document, registry, ["rules", "items"])
                obj[key] = before

    def test_contracts(self):
        for key, manifest in game.manifests().items():
            self.assertEqual((game.ROOT / "Features" / (key+".json")).read_text(encoding="utf-8"), game.encode(manifest))

    def test_optional_provider_inventory(self):
        from verify_automation import inventory, verify
        core = inventory()
        all_cases = inventory(interaction_provider=True)
        provider, = all_cases - core
        self.assertEqual(provider, "UnrealExtendedSQLGameplay.Interactions.GameplayProviderSQL")
        tests = [dict(fullTestPath=key, state="Success", entries=[]) for key in core]
        report = dict(tests=tests, succeeded=len(core), failed=0, succeededWithWarnings=0, notRun=0, inProcess=0)
        with self.assertRaisesRegex(ValueError, "missing from report"):
            verify(report, interaction_provider=True)
        tests.append(dict(fullTestPath=provider, state="Success", entries=[]))
        report["succeeded"] += 1
        self.assertEqual(verify(report, interaction_provider=True)["gameplay_executed"], len(all_cases))

    def test_native_test_discovery(self):
        from verify_automation import inventory, verify
        cases = inventory()
        # One name in full, one from the macro of its module, one from a macro in a header and one played file.
        for name in ("Rules.PageRollback", "Attributes.ACheckNamesTheFieldAndThePath",
                     "DynamicActions.StepConditions", "Played.dialogue.step_with_the_rights_of_a_player"):
            self.assertIn("UnrealExtendedSQLGameplay." + name, cases)
        self.assertFalse([key for key in cases if key.endswith(".") or key == "UnrealExtendedSQLGameplay.Played"])
        tests = [dict(fullTestPath=key, state="Success", entries=[]) for key in cases]
        report = dict(tests=tests, succeeded=len(cases), failed=0, succeededWithWarnings=0, notRun=0, inProcess=0)
        self.assertEqual(verify(report, require_fixtures=True)["gameplay_executed"], len(cases))
        removed = tests.pop()
        with self.assertRaisesRegex(ValueError, "missing from report"):
            verify(report)
        tests.append(removed)
        removed["entries"] = [{"event": {"message": "Requires Items."}}]
        with self.assertRaisesRegex(ValueError, "Skipped optional module"):
            verify(report)
        removed["entries"] = [{"event": {"message": "Private project fixture unavailable. Supply -ESGAttributeDefs=<file>."}}]
        removed["entries"] *= 2
        self.assertEqual(verify(report)["external_skipped"], [removed["fullTestPath"]])
        self.assertEqual(verify(report)["gameplay_executed"], len(cases) - 1)
        with self.assertRaisesRegex(ValueError, "Missing external fixtures"):
            verify(report, require_fixtures=True)
        removed["state"] = "Fail"
        with self.assertRaisesRegex(ValueError, "unsuccessful test"):
            verify(report)

    def test_hidden_branches_and_thresholds(self):
        from plancheck import audit
        registry = game.manifests()
        grant = dict(do="item_give", item="ore", to="bag")
        bound = dict(ask="rule_read", key="guard", plus=2)
        check = dict(ask="rule_read", key="trust", at_least=bound)
        branch = {"when": {"not": check}, "then": [grant], "else": []}
        row = dict(id="gate", runs_on="server", scope="camp", plan=dict(do=[dict(do="rule_read", key="coins"), branch]))
        doc = dict(references={"item": ["ore"]}, rows=[row])
        def run():
            return audit(doc, registry, ["rules", "items"])
        self.assertEqual(run()["uses"]["ore"], ["gate.plan.do[1].then[0].item"])
        for obj, key, invalid, error in [
            (grant, "item", "typo", r"gate.plan.do\[1\].then\[0\].item unresolved"),
            (bound, "plus", True, "at_least.plus expected number"),
            (check, "at_least", dict(ask="rule_read", key="guard", is_value=2, at_most=3), "without comparisons"),
            (branch, "when", {"not": check, "any": []}, "expected one condition"),
            (branch, "when", {"all": [check] * 128}, "condition budget"),
            (branch, "else", [{"do": "missing"}], r"else\[0\].do unavailable"),
            (branch, "then", [dict(do="rule_change", when=check)], "expected branch actions"),
            (branch, "then", [dict(do="rule_branch")], "internal handler")]:
            old, obj[key] = obj[key], invalid
            with self.subTest(error=error), self.assertRaisesRegex(ValueError, error):
                run()
            obj[key] = old

    def test_implicit_dependency_order(self):
        requested = ["items", "effects", "loot", "progression", "dynamic_actions", "director",
                     "interactions", "scenarios"]
        explicit = ["rules", "attributes", *reversed(requested)]
        self.assertEqual(game.compose(requested), game.compose(explicit))
        with tempfile.TemporaryDirectory() as tmp:
            profile = Path(tmp) / "roguelike"
            game.create(profile, requested, "probe")
            self.assertEqual(game.check(profile), len(explicit))

    def test_profiles(self):
        for features in [[], ["effects"], ["items", "loot"], ["quests", "dialogue"], set(game.NUMBERS)-{"editor"}]:
            with self.subTest(features=features), tempfile.TemporaryDirectory() as tmp:
                source = Path(tmp) / "probe"
                n = game.create(source, features, "probe")
                self.assertEqual(n, len(set(features) | {"rules"} | ({"attributes"} if "effects" in features else set())))
                self.assertEqual(n, game.check(source))
                self.assertEqual(json.loads((source / "profile.json").read_text())["budgets"], {
                    "command_steps": 1000000, "max_rows": 8192, "max_statements": 256, "read_steps": 600000, "read_timeout_ms": 1000})
                with self.assertRaises(ValueError):
                    game.create(source, features, "probe")
                (source / "schema/rule_scope.sql").write_text("CREATE TABLE other(id INTEGER);")
                with self.assertRaisesRegex(ValueError, "rule_scope"):
                    game.check(source)

    def test_release_review(self):
        with tempfile.TemporaryDirectory() as tmp:
            old, new = Path(tmp) / "old", Path(tmp) / "new"
            game.create(old, ["items", "loot"], "probe")
            game.create(new, ["items", "effects"], "probe")
            original = game.installed(old)
            self.assertFalse(game.review(old, old)["changed_files"])
            result = game.review(old, new)
            self.assertEqual(result["world"]["mode"], "same_world_schema")
            self.assertEqual(result["world"]["removed_features"], ["loot"])
            self.assertTrue(result["review_save_migration"])
            self.assertEqual(set(result["modules"]), {"attributes", "effects", "loot"})
            self.assertTrue(result["modules"]["loot"]["removed_operations"])
            self.assertTrue(result["modules"]["effects"]["added_operations"])
            self.assertEqual(original, game.installed(old))
            (new / "features/effects/feature.json").write_text("{}")
            with self.assertRaisesRegex(ValueError, "effects/feature"):
                game.review(old, new)

    def test_review_world_upgrade(self):
        with tempfile.TemporaryDirectory() as tmp:
            old, new = Path(tmp) / "old", Path(tmp) / "new"
            game.create(new, ["items"], "probe")
            for release in (1, 2, 3, None):
                old = Path(tmp) / f"source-{release}"
                files = game.compose(["items"], "probe")
                profile = json.loads(files["profile.json"])
                tables = (sorted(game.attachment_schema()) if release == 3 else sorted(game.record_schema())
                          if release == 2 else ["rule_scope", "rule_state", "rule_receipt"])
                profile["databases"]["world"]["tables"] = tables
                files["profile.json"] = game.encode(profile)
                for key in set(game.schema()) - set(tables):
                    del files[f"schema/{key}.sql"]
                if release is None:
                    files["schema/rule_state.sql"] += "-- project release\n"
                files["features/lock.json"] = game.encode({k: game.sha256(v.encode()).hexdigest()
                                                           for k, v in files.items() if k != "features/lock.json"})
                for key, value in files.items():
                    path = old / key
                    path.parent.mkdir(exist_ok=True, parents=True)
                    path.write_text(value, encoding="utf-8", newline="\n")
                report = game.review(old, new)
                self.assertTrue(report["review_save_migration"])
                plan = report["world"]
                self.assertEqual(plan["previous"], release)
                self.assertEqual(plan["proposed"], 4)
                if release:
                    self.assertEqual(plan["mode"], "upgrade_to_fresh_slot")
                    self.assertEqual(plan["migrations"], ["0002_split_records.sql", "0003_attachments.sql",
                                                         "0004_attribute_rows.sql"][release-1:])
                else:
                    self.assertEqual(plan["mode"], "project_migration_required")
                    self.assertNotIn("migration", plan)

    def test_staged_catalog(self):
        with tempfile.TemporaryDirectory() as tmp:
            content = Path(tmp) / "content"
            result = game.stage(content, ["effects"], "probe")
            self.assertFalse(game.stage(content, ["effects"], "probe")["changed"])
            folder = Path(result["directory"]) / result["generation"]
            world = game.schema()
            self.assertEqual("".join(world[key] for key in sorted(world)),
                             (folder / "World.sql").read_text(encoding="utf-8"))
            staged = [json.loads(p.read_text(encoding="utf-8")) for p in folder.glob("binding_*.contract.json")]
            self.assertEqual({spec["id"] for spec in staged}, game.queries().keys())
            for spec in staged:
                self.assertEqual((spec["runs_on"], spec["mode"]), ("server", "read"))
                if spec["id"].startswith("attribute_"):
                    self.assertEqual((spec["cardinality"], spec["budget"]["max_rows"]), ("optional", 1))
                    self.assertEqual(spec["columns"], game.queries()[spec["id"]][1]["columns"])
            registry = game.manifests()
            with closing(sqlite3.connect((folder / "Catalog.db").as_uri()+"?mode=ro", uri=True)) as db:
                rows = db.execute("SELECT id, version, operations FROM rule_feature ORDER BY id").fetchall()
                self.assertEqual(rows, [(k, game.CATALOG, ",".join(registry[k]["operations"]))
                                        for k in ("attributes", "effects", "rules")])

    def edited(self, folder, *statements):
        """A copy of the example as somebody saved it in the Gameplay editor."""
        path = Path(folder) / f"edited-{len(list(Path(folder).glob('edited-*')))}.db"
        shutil.copyfile(EXAMPLE, path)
        with closing(sqlite3.connect(path)) as db:
            for sql in statements:
                db.execute(sql)
            db.commit()
        return path

    def test_staged_content(self):
        every = [k for k in game.NUMBERS if k not in ("editor", "rules")]
        with tempfile.TemporaryDirectory() as tmp:
            result = game.stage(Path(tmp) / "content", every, "probe", source_file=EXAMPLE)
            self.assertFalse(game.stage(Path(tmp) / "content", every, "probe", source_file=EXAMPLE)["changed"])
            catalog = Path(result["directory"]) / result["generation"] / "Catalog.db"
            named = {t for f in game.manifests().values() for t in f.get("content_tables", [])}
            with closing(sqlite3.connect(catalog.as_uri() + "?mode=ro", uri=True)) as staged, \
                    closing(sqlite3.connect(EXAMPLE.as_uri() + "?mode=ro", uri=True)) as source:
                tables = {n for (n,) in staged.execute("SELECT name FROM sqlite_master WHERE type='table'")}
                self.assertEqual(tables, named | {"rule_feature"})
                self.assertEqual(len(named), 42)
                for table in sorted(named):
                    # The rows lie there as they are. Nobody has translated anything.
                    ask = f'SELECT * FROM "{table}"'
                    self.assertEqual([c[0] for c in staged.execute(ask).description], [c[0] for c in source.execute(ask).description])
                    self.assertEqual(sorted(map(repr, staged.execute(ask))), sorted(map(repr, source.execute(ask))), table)

    def test_content_of_some_features(self):
        with tempfile.TemporaryDirectory() as tmp:
            files = game.definitions(EXAMPLE, ["items"])
            tables = {Path(p).stem for p in files if p.startswith("schema/")}
            self.assertIn("item_def", tables)
            self.assertIn("rule_fact_def", tables)
            self.assertFalse(tables & {"dialogue", "effect_def", "item_stack", "editor_desk", "attribute_owner"})
            with self.assertRaisesRegex(ValueError, "has no table my_shops"):
                game.definitions(EXAMPLE, ["items"], ["my_shops"])
            own = self.edited(tmp, "CREATE TABLE my_shops(shop TEXT PRIMARY KEY, sells TEXT NOT NULL) STRICT", "INSERT INTO my_shops VALUES('quay','rope')")
            self.assertIn("rows/my_shops.rows.sql", game.definitions(own, ["items"], ["my_shops"]))
            empty = Path(tmp) / "empty.db"
            with closing(sqlite3.connect(empty)) as db:
                db.execute("CREATE TABLE notes(text TEXT)")
                db.commit()
            with self.assertRaisesRegex(ValueError, "holds nothing"):
                game.definitions(empty, ["items"])
            with self.assertRaisesRegex(ValueError, "Missing content file"):
                game.definitions(Path(tmp) / "nowhere.db", ["items"])
            clash = self.edited(tmp, "CREATE TABLE rule_record(x TEXT)", "INSERT INTO rule_record VALUES('mine')")
            with self.assertRaisesRegex(ValueError, "name of a world table"):
                game.compose(["items"], "probe", game.definitions(clash, ["items"], ["rule_record"]))

    def test_changed_content_is_no_migration(self):
        with tempfile.TemporaryDirectory() as tmp:
            old, new = Path(tmp) / "old", Path(tmp) / "new"
            game.create(old, ["items"], "probe", game.definitions(EXAMPLE, ["items"]))
            self.assertEqual(game.check(old), 2)
            later = self.edited(tmp, "UPDATE item_def SET weight=9 WHERE item_id='rope'", "DELETE FROM item_def WHERE item_id='tide_map'")
            game.create(new, ["items"], "probe", game.definitions(later, ["items"]))
            report = game.review(old, new)
            self.assertFalse(report["review_save_migration"])
            self.assertEqual(report["world"]["mode"], "same_world_schema")
            self.assertEqual(report["content"], {"item_def": {"rows_before": 2, "rows_after": 1}})
            # A profile that lost its lock on a table is not one of ours any more.
            rows = new / "rows/item_def.rows.sql"
            rows.write_text(rows.read_text(encoding="utf-8").replace("'rope'", "'cord'"), encoding="utf-8", newline="\n")
            with self.assertRaisesRegex(ValueError, "Changed gameplay source rows/item_def"):
                game.check(new)

    def test_invalid(self):
        for feature in ["editor", "../items", "unknown"]:
            with self.assertRaisesRegex(ValueError, "Unknown runtime feature"):
                game.compose([feature])
        registry = game.manifests()
        registry["rules"]["depends_on"].append("items")
        with self.assertRaisesRegex(ValueError, "cycle"):
            game.ordered([], registry)


if __name__ == "__main__":
    unittest.main()
