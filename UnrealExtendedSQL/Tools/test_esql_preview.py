"""The query page's requests: a graph or SQL that runs as it is typed, its inputs, its cost, its contract and saving it."""
from copy import deepcopy
import json
import unittest

import esql_preview
from esql_source import cell, parse
from esql_testing import Project, read_tree

ENDLESS = "WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM n) SELECT count(*) AS total FROM n;"


def out(number, column, **more):
    return dict(dict(id=f"out_{number:02d}", column=column, alias=column), **more)


def graph(**more):
    return dict(dict(id="rich", table="mission", columns=[out(1, "id"), out(2, "reward")],
                     filters=[dict(id="in_01", column="reward", op=">=", name="least", default=100)],
                     order=[dict(id="out_02", direction="DESC")]), **more)


def chain():
    """progress with three joins, one of which starts from the first."""
    return dict(id="results", table="progress", join=dict(table="mission", kind="INNER", pairs=[dict(left="mission_id", right="id")]),
                joins=[dict(side="c", table="region", kind="LEFT", pairs=[dict(left="region", right="id")], **{"from": "right"}),
                       dict(side="d", table="pilot", kind="INNER", pairs=[dict(left="pilot_id", right="id")])],
                columns=[out(1, "name", side="d", alias="pilot"), out(2, "title", side="right"), out(3, "name", side="c", alias="region"), out(4, "stars")],
                order=[dict(id="out_04", direction="DESC")])


class Preview(Project):
    def show(self, **request):
        return self.call("query_preview", **request)

    def values(self, **request):
        return [[c["value"] for c in row] for row in self.show(**request)["rows"]]

    def costs(self, **request):
        return self.call("query_cost", **request)

    def save(self, identity, **request):
        return self.call("query_save", id=identity, new=True, **request)

    def opened(self, identity, folder="queries"):
        """The texts that an editor holds while it changes a query."""
        paths = [f"{folder}/{identity}{end}" for end in (".sql", ".contract.json")]
        files = self.call("file_read", paths=paths)["files"]
        return dict(sql=files[paths[0]], contract=files[paths[1]])

    def saved(self, identity):
        return next(e for e in self.call("query_info")["entries"] if e["contract"]["id"] == identity)

    def test_a_graph_runs_with_its_defaults_and_with_typed_values(self):
        reply = self.show(design=graph())
        self.assertEqual([["survey", "200"], ["beacon", "120"]], [[c["value"] for c in row] for row in reply["rows"]])
        self.assertEqual([dict(name="least", type="int64", optional=False, choices=None, value="100")], reply["inputs"])
        self.assertEqual(["TEXT", "INTEGER"], [c["type"] for c in reply["columns"]])
        self.assertTrue(reply["steps"] > 0 and not reply["more"] and not reply["wrong"] and reply["problem"] == "")
        self.assertEqual([["survey", "200"]], self.values(design=graph(), values=dict(least=" 150 ")))
        for wrong in ("", "x", "1.5", "1e3", str(2**63)):
            self.assertRaisesRegex(ValueError, "Enter a valid Int64 for :least", self.show, design=graph(), values=dict(least=wrong))
        self.assertRaisesRegex(ValueError, ":least cannot be NULL", self.show, design=graph(), values=dict(least=None))

    def test_a_fixed_value_is_part_of_the_sql_and_makes_no_pin(self):
        design = graph(filters=[dict(id="in_01", column="level", op="=", value=cell("Ha'rd\n")), dict(id="in_02", column="reward", op=">", value=cell(80))])
        reply = self.show(design=design)
        self.assertIn("""WHERE a."level" = 'Ha''rd'||char(10)||'' AND a."reward" > 80""", reply["sql"])
        self.assertEqual(([], []), (reply["inputs"], reply["contract"]["parameters"]))
        design["filters"][0]["value"] = cell("Hard")
        self.assertEqual([["survey", "200"]], self.values(design=design))
        for change, reason in ((dict(value=cell(1)), "Enter a text"), (dict(column="reward", value=dict(type="integer", value="1; DROP")), "decimal integer"),
                               (dict(name="level"), "no name"), (dict(op="IS NULL"), "no name")):
            changed = deepcopy(design)
            changed["filters"][0].update(change)
            self.assertRaisesRegex(ValueError, reason, self.call, "visual_compile", design=changed)

    def test_several_joins_from_different_tables(self):
        reply = self.show(design=chain())
        self.assertIn('LEFT JOIN "catalog"."region" AS c\n  ON b."region" = c."id"\nINNER JOIN "main"."pilot" AS d\n  ON a."pilot_id" = d."id"', reply["sql"])
        self.assertEqual([["Bo", "Light the beacon", "Dusk", "3"], ["Ada", "Light the beacon", "Dusk", "2"], ["Ada", "Repair the relay", "Dusk", "0"]],
                         [[c["value"] for c in row] for row in reply["rows"]])
        self.assertEqual(["text", "text", "text?", "int64"], [c["type"] for c in reply["contract"]["columns"]])
        with_rule = chain()
        with_rule["filters"] = [dict(id="in_01", side="c", column="name", op="=", name="place", on=True)]
        reply = self.show(design=with_rule, values=dict(place="Frost"))
        self.assertIn('AS c\n  ON b."region" = c."id" AND c."name" = :place\nINNER', reply["sql"])
        self.assertEqual({""}, {row[2]["value"] for row in reply["rows"]})
        for change, reason in ((dict(side="right"), "side of its own"), (dict(side="cc"), "side of its own"), ({"from": "d"}, "a table before it"),
                               (dict(kind="FULL"), "LEFT or INNER"), (dict(pairs=[dict(left="title", right="id")], **{"from": "right"}), "")):
            changed = chain()
            changed["joins"][0].update(change)
            if reason:
                self.assertRaisesRegex(ValueError, reason, self.call, "visual_compile", design=changed)
            else:
                self.call("visual_compile", design=changed)
        loose = chain()
        loose["joins"][1]["pairs"] = [dict(left="mission_id", right="name")]
        self.assertRaisesRegex(ValueError, "full primary or unique key", self.call, "visual_compile", design=loose)
        del loose["join"]
        self.assertRaisesRegex(ValueError, "follow a first one", self.call, "visual_compile", design=loose)

    def test_a_graph_that_is_not_finished_still_shows_sql_and_rows(self):
        design = graph(columns=[out(1, "id"), out(2, "reward", alias="id")], order=[])
        reply = self.show(design=design)
        self.assertEqual("Duplicate result alias id", reply["problem"])
        self.assertEqual(2, len(reply["rows"]))
        self.assertRaisesRegex(ValueError, "Duplicate result alias", self.save, "rich", design=design)

    def test_inputs_offer_the_rows_or_choices_they_can_hold(self):
        def ask(**request):
            return {i["name"]: (i["type"], [c[0] for c in i["choices"] or ()], i["value"]) for i in self.costs(**request)["inputs"]}
        rules = [dict(id="in_01", column="region", op="=", name="region"), dict(id="in_02", column="id", op="=", name="mission"),
                 dict(id="in_03", column="level", op="=", name="level"), dict(id="in_04", column="active", op="=", name="active"),
                 dict(id="in_05", column="title", op="LIKE", name="title"), dict(id="in_06", column="region", op="LIKE", name="part")]
        found = ask(design=graph(filters=rules))
        self.assertEqual(("text", ["dusk", "frost"], "dusk"), found["region"])
        self.assertEqual(("text", ["beacon", "relay", "survey"], "beacon"), found["mission"])
        self.assertEqual(("text", ["Easy", "Hard"], "Easy"), found["level"])
        self.assertEqual(("int64", ["0", "1"], "0"), found["active"])
        self.assertEqual(("text", [], "Light the beacon"), found["title"])
        self.assertEqual(("text", [], "dusk"), found["part"])
        sql = "SELECT id FROM mission WHERE id = :mission_id AND region = :region AND reward > :reward AND level = :level AND id <> ':no' -- :nor"
        found = ask(sql=sql)
        self.assertEqual(["mission_id", "region", "reward", "level"], list(found))
        self.assertEqual([3, 2, 0, 2], [len(i[1]) for i in found.values()])
        self.assertEqual(("int64", [], "0"), found["reward"])
        self.assertEqual("int64", ask(sql="SELECT :n AS n", values=dict(n="5"))["n"][0])
        labels = self.costs(sql="SELECT id FROM pilot WHERE id = :pilot")["inputs"][0]["choices"]
        self.assertEqual([["ada", "ada"], ["bo", "bo"]], labels)

    def test_refusals_say_what_to_do(self):
        for sql, reason in (("DELETE FROM pilot", "only reads"), ("WITH a AS (SELECT 1) DELETE FROM pilot", "only reads"), ("PRAGMA user_version", "Start a query"),
                            ("SELECT 1 AS a; SELECT 2 AS b", "one statement"), ("", "single query"), ("-- nothing", "single query"),
                            ("SELECT load_extension('x') AS a", "no SQL function load_extension"), ("SELECT nope FROM mission", "no such column")):
            with self.subTest(sql=sql):
                self.assertRaisesRegex(ValueError, reason, self.show, sql=sql)
        self.assertEqual("INSERT", esql_preview.first_word("/* a */ -- b\n ; insert into x"))
        before = (self.work / "work.db").read_bytes()
        self.show(sql="SELECT id FROM mission")
        self.assertEqual(before, (self.work / "work.db").read_bytes())
        self.assertFalse((self.work / "drafts/changes.json").exists())

    def test_limits_of_rows_letters_and_time(self):
        numbers = "WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM n WHERE x < {}) SELECT {} AS x FROM n"
        reply = self.show(sql=numbers.format(200, "x"))
        self.assertEqual((200, False), (len(reply["rows"]), reply["more"]))
        reply = self.show(sql=numbers.format(201, "x"))
        self.assertEqual((200, True), (len(reply["rows"]), reply["more"]))
        reply = self.show(sql=numbers.format(9, "printf('%.*c', 100000, 'x')"))
        self.assertEqual((2, True), (len(reply["rows"]), reply["more"]))
        limit, esql_preview.SECONDS = esql_preview.SECONDS, 1
        try:
            self.assertRaisesRegex(ValueError, "stopped at the 1 second limit", self.show, sql=ENDLESS)
        finally:
            esql_preview.SECONDS = limit
        reply = self.show(sql="SELECT zeroblob(5) AS b, NULL AS n, 1.0 AS r, char(65, 0, 66) AS t")
        self.assertEqual([dict(type="blob", value="0000000000", size=5), cell(None), cell(1.0), cell("A\u2400B")], reply["rows"][0])
        exact = self.show(sql="SELECT id FROM mission ORDER BY id")["steps"]
        self.assertEqual(exact, self.show(sql="SELECT id FROM mission ORDER BY id")["steps"])
        self.assertTrue(0 < exact < 1000)

    def test_the_plan_is_a_table_of_its_own(self):
        reply = self.show(design=graph(), plan=True)
        self.assertEqual(["id", "parent", "detail"], [c["name"] for c in reply["columns"]])
        self.assertIn("SCAN a", [row[2]["value"] for row in reply["rows"]])
        self.assertTrue(reply["plan"])

    def test_cost_names_the_problem_and_proposes_only_an_index_that_helps(self):
        plain = graph(filters=[], order=[])
        self.assertEqual(["It reads every row of mission."], self.costs(design=plain)["problems"])
        self.assertIsNone(self.costs(design=plain)["fix"])
        by_level = graph(filters=[dict(id="in_01", column="level", op="=", name="level")], order=[])
        self.assertEqual(dict(sql='CREATE INDEX "ix_mission__level" ON "mission" ("level");', add=[dict(table="mission", column="level")]),
                         self.costs(design=by_level)["fix"])
        by_level["order"] = [dict(id="out_01", direction="ASC")]
        self.assertEqual(dict(sql='CREATE INDEX "mission_by_level_id" ON "mission" ("level", "id");', add=[]), self.costs(design=by_level)["fix"])
        indexed = graph(filters=[dict(id="in_01", column="region", op="=", name="region")], order=[])
        self.assertEqual([], self.costs(design=indexed)["problems"])
        self.assertEqual(dict({"class": "interaction"}, max_rows=100, max_steps=60000), self.costs(design=indexed)["budget"])

    def test_cost_of_handwritten_sql(self):
        for sql, problems in (
                ("SELECT m.id FROM mission AS m", ["It reads every row of mission."]), ("SELECT id FROM catalog.mission x", ["It reads every row of mission."]),
                ("SELECT id FROM board", ["It reads every row of mission."]), ("SELECT id FROM mission WHERE id = :id", []),
                ("SELECT id FROM mission LIMIT 10", []), ("SELECT id FROM mission LIMIT 101", ["It reads every row of mission."]),
                ("SELECT id FROM mission WHERE reward > 1 LIMIT 10", ["It reads every row of mission."]),
                ("SELECT max(reward) AS m FROM mission", ["It reads every row of mission."]),
                ("SELECT id FROM mission WHERE id > :id", ["It reads a range. The widest values can match many rows."]),
                ("DELETE FROM pilot", ["It changes data. A change is a command and runs on the writer."]), ("PRAGMA user_version", ["It is not a query."])):
            with self.subTest(sql=sql):
                self.assertEqual(problems, self.costs(sql=sql)["problems"])
        self.assertIn("syntax error", self.costs(sql="SELECT FROM WHERE")["error"])

    def test_saving_sql_makes_a_contract_that_the_build_accepts(self):
        self.save("hard", sql="SELECT m.id, m.goals, m.active, m.weight, count(*) AS entries, max(m.reward) AS top\r\nFROM mission AS m WHERE m.level = :level AND m.reward > :least GROUP BY m.id  \n\n",
                  values=dict(level="Hard", least="5"))
        entry = self.saved("hard")
        self.assertTrue(entry["sql"].endswith("GROUP BY m.id\n") and "\r" not in entry["sql"])
        contract = entry["contract"]
        self.assertEqual([("in_01", "level", "text"), ("in_02", "least", "int64")], [(p["id"], p["name"], p["type"]) for p in contract["parameters"]])
        self.assertEqual([("id", "text"), ("goals", "text"), ("active", "bool"), ("weight", "double?"), ("entries", "int64?"), ("top", "int64?")],
                         [(c["alias"], c["type"]) for c in contract["columns"]])
        self.assertEqual("json", contract["columns"][1]["pin"])
        files = self.publish()
        self.assertEqual(json.dumps(contract, indent=2, ensure_ascii=False) + "\n", files["queries/hard.contract.json"])
        self.assertEqual(["id", "version", "mode", "cardinality", "budget", "parameters", "columns"], list(parse(files["queries/hard.contract.json"])))

    def test_saving_again_keeps_ids_and_what_the_author_decided(self):
        old = self.saved("rewards")
        contract = deepcopy(old["contract"])
        contract["parameters"][0]["default"] = 90
        contract["budget"] = {"class": "background", "max_rows": 50}
        opened = self.opened("rewards")
        sql = "SELECT reward, id, title FROM catalog.mission WHERE reward >= :least AND level = :level ORDER BY id;"
        self.call("query_save", id="rewards", sql=sql, contract=contract, opened=opened, values=dict(level="Easy"))
        new = self.saved("rewards")["contract"]
        self.assertEqual([("out_02", "reward"), ("out_01", "id"), ("out_03", "title")], [(c["id"], c["alias"]) for c in new["columns"]])
        self.assertEqual([("in_01", 90), ("in_02", None)], [(p["id"], p.get("default")) for p in new["parameters"]])
        self.assertEqual(50, new["budget"]["max_rows"])
        self.refuse("changed since it was opened", "query_save", id="rewards", sql=sql, contract=contract, opened=opened)
        self.call("undo")
        self.assertEqual(old, self.saved("rewards"))
        text = read_tree(self.src)["queries/rewards.contract.json"]
        self.call("query_save", id="rewards", sql=old["sql"] + "\n\n", contract=old["contract"], opened=opened)
        self.assertEqual(0, self.call("overview")["changes"]["total"], "An unchanged contract keeps its text: " + text)

    def test_names_that_are_taken_or_not_allowed(self):
        for identity in ("rewards", "mission", "board", "scratch"):
            self.refuse("already used", "query_save", id=identity, new=True, sql="SELECT 1 AS a")
        for identity in ("Rich", "1a", "a-b", "", "a" * 65):
            self.refuse("lower-case letters", "query_save", id=identity, new=True, sql="SELECT 1 AS a")
        self.refuse("Windows reserves", "query_save", id="con", new=True, sql="SELECT 1 AS a")
        self.refuse("Name the output Top", "query_save", id="top", new=True, sql="SELECT 1 AS Top")
        self.refuse("does not exist any more", "query_save", id="gone", sql="SELECT 1 AS a", opened=dict(sql="", contract=""))

    def test_a_published_graph_needs_a_new_version_for_a_breaking_change_and_a_draft_does_not(self):
        self.save("rich", design=graph())
        opened = self.opened("rich")
        counted = graph(columns=[out(1, "id"), out(2, "reward", aggregate="AVG")])
        self.call("query_save", id="rich", design=counted, opened=opened)
        self.publish()
        opened = self.opened("rich")
        self.assertIn("Raise the version", self.show(design=graph())["problem"])
        self.refuse("Raise the version", "query_save", id="rich", design=graph(), opened=opened)
        self.call("query_save", id="rich", design=graph(version=2), opened=opened)
        self.publish()

    def test_the_contract_shows_where_the_values_do_not_fit(self):
        contract = dict(id="x", version=1, mode="read", parameters=[], columns=[dict(id="out_01", alias="a", type="int64"), dict(id="out_02", alias="b", type="text")])
        reply = self.show(sql="SELECT 'one' AS a, 'two' AS b UNION ALL SELECT 2, NULL", contract=contract)
        self.assertEqual({"out_01": "Expected int64 for a", "out_02": "Expected text for b"}, reply["wrong"])
        self.assertEqual(2, len(reply["rows"]))

    def test_a_command_is_rehearsed_and_taken_back(self):
        sql = "UPDATE progress SET stars = 3 WHERE pilot_id = :pilot_id AND mission_id = :mission_id;"
        self.save("finish", kind="command", sql=sql)
        entry = self.saved("finish")
        self.assertEqual(("write", [1]), (entry["contract"]["mode"], entry["contract"]["expect_rows"]))
        reply = self.show(sql=sql, contract=entry["contract"], values=dict(pilot_id="ada", mission_id="relay"))
        self.assertEqual([1], reply["affected"])
        self.assertIn('UPDATE "progress" SET "stars"=3', reply["diff"])
        self.assertEqual("0", self.row("progress", "ada", "relay")["stars"])
        self.assertRaisesRegex(ValueError, "statement 1", self.show, sql=sql, contract=entry["contract"], values=dict(pilot_id="bo", mission_id="relay"))
        twice = dict(entry["contract"], expect_rows=[1, 1])
        self.assertRaisesRegex(ValueError, "changes do not cover", self.show, sql=sql, contract=twice)
        self.call("query_save", id="finish", kind="command", sql=sql + "\nDELETE FROM log WHERE event = :event;", contract=dict(entry["contract"], refused_as=["no_result"]),
                  opened=self.opened("finish", "commands"))
        contract = self.saved("finish")["contract"]
        self.assertEqual(([1, 1], ["no_result", "refused"], "in_03"), (contract["expect_rows"], contract["refused_as"], contract["parameters"][2]["id"]))
        self.assertTrue(self.costs(sql=sql, contract=contract)["writes"])


if __name__ == "__main__":
    unittest.main()
