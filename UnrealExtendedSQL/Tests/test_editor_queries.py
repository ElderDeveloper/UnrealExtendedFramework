"""The HTML editor and Tools/esql_preview.py answer the same for every query: SQL, problem, inputs, rows, cost and contract."""
from copy import deepcopy
import json
from pathlib import Path
import random
import shutil
import sys
import unittest

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE / "EditorParity"), str(HERE.parent / "Tools")]

from esql_later import Later
from esql_source import COMMON_FUNCTIONS, READ_FUNCTIONS, build, cell, read_tree
from esql_work import execute
from test_parity import SAMPLE, Folder

# One case after the other through the page's own functions.
ASK = """(async cases => {
 const out = [];
 for (const c of cases) {
  const r = {};
  openFirstQuery(); tab = 'query'; paramValues = {...c.values}; cost = {key: ''}; benchmark = false;
  if (c.design) { vq = vqBuffers[c.design.id] = fullDesign(c.design); useMode = 'visual'; queryName = vq.id }
  else { customSQL = savedSQL.scratch = c.sql; queryName = 'scratch'; useMode = 'sql' }
  if (c.design) { const found = compileQuery(vq); r.sql = found.sql; r.problem = found.problem; r.contract = compact(found.contract) + '\\n' }
  r.inputs = openParams().map(k => { const {strict, ...x} = queryInput(k); return x });
  await execute(false);
  r.run = queryResult.error ? {error: queryResult.error} : {columns: queryResult.columns, types: queryResult.meta || null, rows: queryResult.out, more: queryResult.more, wrong: queryResult.wrong || {}};
  await checkCost(liveSQL());
  r.cost = cost.error ? {error: true} : {problems: cost.problems, writes: cost.writes, fix: cost.fix || '', add: cost.add || []};
  if (c.sql !== undefined) try { r.saved = contractText(await contractFor(c.id, c.sql, !!c.write, true)) } catch (e) { r.saved = {error: e.message} }
  out.push(r)
 }
 return JSON.stringify(out)
})(%s)"""

SQL = [
    "SELECT id, title, reward FROM mission ORDER BY id;",
    "SELECT * FROM mission WHERE region = :region AND reward >= :minimum",
    "SELECT m.id, m.objectives, m.optional, count(*) AS entries, max(m.reward) AS top FROM mission m LEFT JOIN progress p ON p.mission_id = m.id GROUP BY m.id",
    "SELECT * FROM mission_board WHERE reward > 100",
    "SELECT pilot_id, avg(stars) AS mean, 1.0 AS one, 1e20 AS large, 0.1 + 0.2 AS odd FROM progress GROUP BY pilot_id",
    "SELECT id, x'00ff' AS raw, NULL AS nothing, upper(title) AS shout FROM mission WHERE id = :mission_id",
    "SELECT o.key AS at, json_extract(o.value, '$.kind') AS kind, o.value AS part FROM mission AS m, json_each(m.objectives) AS o WHERE m.id = :mission",
    "WITH best AS (SELECT mission_id, max(stars) AS stars FROM progress GROUP BY mission_id) SELECT * FROM best ORDER BY stars",
    "SELECT title FROM catalog.mission WHERE title LIKE :title -- :comment\n/* :block */",
    "SELECT id FROM mission WHERE id = :mission_id UNION ALL SELECT ':text' AS id",
    "VALUES (1, 'a'), (2, NULL)",
    "SELECT max(reward) AS m FROM mission", "SELECT id FROM mission LIMIT 10", "SELECT id FROM mission LIMIT 101", "SELECT id FROM mission WHERE id > :id",
    "SELECT DISTINCT difficulty FROM mission", "SELECT p.stars, q.stars AS other FROM progress p JOIN progress q ON q.stars = p.stars",
    "SELECT CAST(reward AS TEXT) AS words, reward / 2.0 AS half FROM mission WHERE difficulty = :difficulty",
    "SELECT payload FROM audit_log", "SELECT profile, loadout, display_name FROM pilot WHERE id = :pilot_id",
    "WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x + 1 FROM n WHERE x < 250) SELECT x, 'row ' || x AS name FROM n",
    "WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x + 1 FROM n WHERE x < 9) SELECT printf('%.*c', 100000, 'x') AS long FROM n"]
# What a person types by mistake. Both editors explain it in the same words.
WRONG = ["", "-- nothing", "DELETE FROM pilot", "INSERT INTO pilot DEFAULT VALUES", "WITH a AS (SELECT 1) DELETE FROM pilot", "PRAGMA table_info(mission)", "EXPLAIN SELECT 1",
         "SELECT 1 AS a; SELECT 2 AS b", "SELECT nope(1) AS a", "SELECT sqlite_compileoption_used('X') AS a", "SELECT nope FROM mission", "SELECT id FROM nope", "SELECT 1 AS \"Bad Name\"",
         "SELECT id FROM mission WHERE reward > :least"]
COMMANDS = ["UPDATE progress SET stars = 3 WHERE pilot_id = :pilot_id AND mission_id = :mission_id;",
            "INSERT INTO progress (pilot_id, mission_id) VALUES (:pilot_id, :mission_id);\nUPDATE pilot SET display_name = :display_name WHERE id = :pilot_id;"]


class Queries(Folder):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        cls.state = build(read_tree(SAMPLE)).state

    def setUp(self):
        super().setUp()
        self.src, self.work = Path(shutil.copytree(SAMPLE, self.root / "Expedition")), self.root / "work"
        self.tool("overview")

    def tool(self, action, **request):
        reply = execute(action, self.src, self.work, request)
        return reply() if isinstance(reply, Later) else reply

    def ask(self, cases):
        steps = [{"eval": ASK % json.dumps(cases[i:i + 12]), "wait": 0} for i in range(0, len(cases), 12)]
        result = self.page(steps, "--project", SAMPLE)
        for step in result:
            self.assertNotIn("error", step)
        return [answer for step in result for answer in json.loads(step["value"])]

    def answer(self, case):
        """The tool's answers in the form of the page's."""
        request = {k: case[k] for k in ("design", "sql", "values") if k in case}
        cost = self.tool("query_cost", **request)
        found = {}
        if "design" in case:
            from esql_source import encoded
            found.update(sql=cost["sql"], problem=cost["problem"], contract=encoded(cost["contract"]).decode())
        found["inputs"] = cost["inputs"]
        found["cost"] = {"error": True} if cost.get("error") else dict(
            problems=cost["problems"], writes=cost["writes"], fix=(cost["fix"] or {}).get("sql", ""), add=[[a["table"], a["column"]] for a in (cost["fix"] or {}).get("add", [])])
        try:
            run = self.tool("query_preview", **request)
            rows = [[None if c["type"] == "null" else f"BLOB · {c['size']} bytes" if "size" in c else c["value"] for c in row] for row in run["rows"]]
            types = [c["type"] for c in run["columns"]]
            found["run"] = dict(columns=[c["name"] for c in run["columns"]], types=types if any(types) else None, rows=rows, more=run["more"], wrong=run["wrong"])
        except (ValueError, OSError) as exc:
            found["run"] = dict(error=str(exc))
        if "sql" in case:
            try:
                self.tool("query_save", id=case["id"], new=True, kind="command" if case.get("write") else "query", sql=case["sql"], values=case.get("values", {}))
                folder = "commands" if case.get("write") else "queries"
                path = f"{folder}/{case['id']}.contract.json"
                found["saved"] = self.tool("file_read", paths=[path])["files"][path]
                self.tool("undo")
            except ValueError as exc:
                found["saved"] = dict(error=str(exc))
        return found

    def compare(self, cases):
        for number, (case, page) in enumerate(zip(cases, self.ask(cases))):
            tool = self.answer(case)
            for part in tool:
                with self.subTest(number=number, part=part, case=json.dumps(case)[:900]):
                    self.assertEqual(tool[part], page[part])

    def test_the_functions_of_the_game(self):
        """The page has its own list, because the browser's SQLite knows more functions than the game."""
        page = self.page([{"eval": "JSON.stringify(gameFunctions)"}])
        self.assertEqual(COMMON_FUNCTIONS | READ_FUNCTIONS, set(json.loads(page[0]["value"])))

    def test_handwritten_sql(self):
        self.compare([dict(id=f"case_{i}", sql=sql, values={}) for i, sql in enumerate(SQL)] + [
            dict(id="case_typed", sql="SELECT id FROM mission WHERE reward > :least AND difficulty = :difficulty", values=dict(least="150", difficulty="Hard")),
            dict(id="case_text", sql="SELECT :n AS n, :pilot_id AS p", values=dict(n="5 apples", pilot_id="bo")),
            dict(id="case_quote", sql="SELECT title FROM mission WHERE title <> :title", values=dict(title="it's \"é\"\n雪"))])

    def test_mistakes_get_the_same_words(self):
        cases = [dict(id=f"case_{i}", sql=sql, values={}) for i, sql in enumerate(WRONG)]
        cases += [dict(id="case_value", sql="SELECT id FROM mission WHERE reward = :reward", values=dict(reward=value)) for value in ("x", "", "1.5", "0x10", "1e3", "007", str(2**63))]
        for case, page in zip(cases, self.ask(cases)):
            tool = self.answer(case)
            for part in ("run", "saved", "inputs", "cost"):
                with self.subTest(sql=case["sql"], values=case["values"], part=part):
                    self.assertEqual(tool[part], page[part])

    def test_commands_get_the_same_contract(self):
        cases = [dict(id=f"case_{i}", sql=sql, values={}, write=True) for i, sql in enumerate(COMMANDS)]
        for case, page in zip(cases, self.ask(cases)):
            self.assertEqual(self.answer(case)["saved"], page["saved"])

    def graph(self, dice, number):
        """A random graph on the sample with joins, totals, fixed values and conditions inside a join."""
        tables = self.state["tables"]
        from esql_checks import links
        known = links(read_tree(SAMPLE), self.state)
        design = dict(id=f"graph_{number}", table=dice.choice(sorted(tables)), columns=[], filters=[], order=[])
        sides = {"left": design["table"]}
        for i in range(dice.choice([0, 0, 1, 1, 2, 3])):
            start = dice.choice(list(sides))
            near = [(l["table"], [(l["columns"][0], l["target"][0])]) for l in known if l["child"] == sides[start]] + [
                (l["child"], [(l["target"][0], l["columns"][0])]) for l in known if l["table"] == sides[start]]
            if not near or i == 0 and start != "left":
                continue
            other, pairs = dice.choice(near)
            spec = dict(table=other, kind=dice.choice(["LEFT", "INNER"]), pairs=[dict(left=a, right=b) for a, b in pairs])
            if "join" not in design:
                design["join"], sides["right"] = spec, other
            else:
                side = "cdef"[len(sides) - 2]
                sides[side] = other
                design.setdefault("joins", []).append(dict(spec, side=side, **({} if start == "left" else {"from": start})))
        total = dice.random() < .3
        for i in range(dice.randint(1, 6)):
            side = dice.choice(list(sides))
            facts = self.facts[sides[side]]
            column = dice.choice(sorted(facts))
            item = dict(id=f"out_{i + 1:02d}", column=column, alias=f"{column}_{i}" if dice.random() < .8 else column)
            if side != "left":
                item["side"] = side
            if total and dice.random() < .6:
                item["aggregate"] = dice.choice(["COUNT", "MIN", "MAX", "SUM", "AVG"])
            elif facts[column]["type"] == "JSON" and dice.random() < .5:
                item["length"] = True
            elif facts[column]["type"] == "BOOLEAN" and dice.random() < .7:
                item["type"] = "bool"
            if dice.random() < .15:
                item["hidden"] = True
            design["columns"].append(item)
        for i in range(dice.randint(0, 3)):
            side = dice.choice(list(sides))
            facts = self.facts[sides[side]]
            column = dice.choice([c for c in sorted(facts) if facts[c]["type"] != "BLOB"])
            kind = {"INTEGER": "integer", "BOOLEAN": "integer", "REAL": "real"}.get(facts[column]["type"], "text")
            rule = dict(id=f"in_{i + 1:02d}", column=column, op=dice.choice(["=", "!=", ">", ">=", "<", "<=", "IS NULL", "IS NOT NULL", *(["LIKE"] if kind == "text" else [])]))
            if side != "left":
                rule["side"] = side
            if not rule["op"].startswith("IS "):
                if dice.random() < .4:
                    rule["value"] = cell({"integer": dice.randint(-1, 300), "real": .5, "text": dice.choice(["beacon", "%a%", "it's", "", "two\nlines"])}[kind])
                else:
                    rule["name"] = f"{column}_{i}"
            if "join" in design and dice.random() < .3:
                rule["on"] = True
            design["filters"].append(rule)
        shown = [c["id"] for c in design["columns"] if not c.get("hidden")]
        design["order"] = [dict(id=i, direction=dice.choice(["ASC", "DESC"])) for i in dice.sample(shown, min(len(shown), dice.randint(0, 2)))]
        return design

    def test_random_graphs(self):
        self.facts = {t["name"]: {c["name"]: c for c in t["columns"]} for t in self.tool("overview")["tables"]}
        dice = random.Random(20261224)
        self.compare([dict(design=self.graph(dice, i), values={}) for i in range(72)])

    def test_the_saved_graph_and_its_changes(self):
        """Pins that the published query has keep their types and IDs, or both editors ask for a new version."""
        saved = next(e for e in self.tool("query_info")["entries"] if e["contract"]["id"] == "list_missions")["contract"]["visual"]
        cases = [saved]
        for change in (lambda d: d["join"].update(kind="INNER"), lambda d: d["columns"].pop(3), lambda d: d["columns"][2].update(type="int32"),
                       lambda d: (d["columns"][2].update(type="int32"), d.update(version=2)), lambda d: d["columns"][1].update(alias="mission_id"),
                       lambda d: d["filters"].pop(0), lambda d: d["columns"][1].update(hidden=True), lambda d: d["filters"][1].update(column="time_limit_sec"),
                       lambda d: d["filters"][1].update(value=cell(100), name=None), lambda d: d.update(budget={"class": "frame", "max_rows": 100}),
                       lambda d: d.update(retired=["out_09"]), lambda d: d.update(node=" "), lambda d: d.update(row="Mission"),
                       lambda d: d["join"]["pairs"].__setitem__(0, dict(left="title", right="mission_id"))):
            design = deepcopy(saved)
            change(design)
            for rule in design["filters"]:
                if rule.get("name", "") is None:
                    del rule["name"], rule["default"]
            cases.append(design)
        self.compare([dict(design=d, values=dict(pilot="bo")) for d in cases])


del Folder

if __name__ == "__main__":
    unittest.main()
