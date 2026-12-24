"""Random visual query graphs. The generated SQL is compared with an evaluator that never sees it."""
from contextlib import closing
from decimal import Decimal
from functools import cmp_to_key
import math
import os
import random
import re
import sqlite3
import unittest

from esql_source import build, cell, decode, encoded
from esql_visual import compile_design, relations

TABLES = {
    "item": ("catalog", dict(id="TEXT NOT NULL", grp="TEXT", score="INTEGER", ratio="REAL", note="TEXT NOT NULL"), ["id"]),
    "tag": ("catalog", dict(item_id="TEXT NOT NULL", name="TEXT NOT NULL", weight="INTEGER"), ["item_id", "name"]),
    "owned": ("main", dict(item_id="TEXT NOT NULL", owner="INTEGER NOT NULL", held="INTEGER"), ["item_id", "owner"]),
}
WORDS = ["", "a", "A", "ab", "aB", "b", "_", "%", "a_", "a%b", "é", "雪", "10", "9", " a", "None"]
KIND = {"TEXT": str, "INTEGER": int, "REAL": float}


def like(text, pattern):
    fold = lambda s: "".join(chr(ord(c) + 32) if "A" <= c <= "Z" else c for c in s)
    expression = "".join(".*" if c == "%" else "." if c == "_" else re.escape(c) for c in fold(pattern))
    return re.fullmatch(expression, fold(text), re.S) is not None


def order(a, b):
    """SQLite's order for one storage class with NULL first."""
    if a is None or b is None:
        return (a is not None) - (b is not None)
    if isinstance(a, str):
        a, b = a.encode(), b.encode()
    return (a > b) - (a < b)


def holds(value, op, wanted):
    if op == "IS NULL":
        return value is None
    if op == "IS NOT NULL":
        return value is not None
    if value is None or wanted is None:
        return False
    if op == "LIKE":
        return like(value, wanted)
    sign = order(value, wanted)
    return dict([("=", sign == 0), ("!=", sign != 0), ("<", sign < 0), ("<=", sign <= 0), (">", sign > 0), (">=", sign >= 0)])[op]


def aggregate(function, values):
    values = [v for v in values if v is not None]
    if function == "COUNT":
        return len(values)
    if not values:
        return None
    if function in ("MIN", "MAX"):
        return (min if function == "MIN" else max)(values, key=cmp_to_key(order))
    total = sum(map(Decimal, values)) if isinstance(values[0], float) else sum(values)
    return float(total / len(values)) if function == "AVG" else float(total) if isinstance(values[0], float) else total


def evaluate(design, data, params):
    """The meaning of the graph as the workbench describes it, from Python rows alone."""
    joins = [dict(design["join"], side="right")] if design.get("join") else []
    joins += design.get("joins", [])
    side = lambda spec: spec.get("side", "left")
    pick = lambda pair, spec: None if pair[side(spec)] is None else pair[side(spec)][spec["column"]]
    conditions = design.get("filters", [])
    fits = lambda pair, c: holds(pick(pair, c), c["op"], decode(c["value"]) if "value" in c else params.get(c.get("name")))
    pairs = [dict(left=left) for left in data[design["table"]]]
    for join in joins:
        # A condition on the first table belongs to the first join, every other one to the join of its table.
        own = [c for c in conditions if c.get("on") and side(c) in (join["side"], "left" if join["side"] == "right" else "")]
        found = []
        for pair in pairs:
            start = pair[join.get("from", "left")]
            near = [dict(pair, **{join["side"]: row}) for row in data[join["table"]]
                    if start is not None and all(start[p["left"]] is not None and start[p["left"]] == row[p["right"]] for p in join["pairs"])]
            near = [n for n in near if all(fits(n, c) for c in own)]
            found += near or ([dict(pair, **{join["side"]: None})] if join["kind"] == "LEFT" else [])
        pairs = found
    pairs = [p for p in pairs if all(fits(p, c) for c in conditions if not c.get("on"))]
    shown = [c for c in design["columns"] if not c.get("hidden")]
    if not any(c.get("aggregate") for c in shown):
        return [[pick(p, c) for c in shown] for p in pairs]
    plain = [c for c in shown if not c.get("aggregate")]
    groups = {} if plain else {(): []}
    for p in pairs:
        groups.setdefault(tuple(pick(p, c) for c in plain), []).append(p)
    return [[aggregate(c["aggregate"], [pick(p, c) for p in members]) if c.get("aggregate") else pick(members[0], c)
             for c in shown] for members in groups.values()]


def same(a, b):
    if isinstance(a, float) and isinstance(b, float):
        return math.isclose(a, b, rel_tol=1e-9, abs_tol=1e-12)
    return type(a) is type(b) and a == b


class VisualModel(unittest.TestCase):
    def random_value(self, r, table, column):
        kind = TABLES[table][1][column].split()[0]
        if kind == "TEXT":
            return r.choice(self.ids) if column in ("id", "item_id") else r.choice(WORDS)
        return r.choice([-2, -1, 0, 1, 2, 3, 2**53 + 1]) if kind == "INTEGER" else r.choice([-1.5, -0.0, 0.0, 0.25, 1.5, 1e-9, 3e10])

    def random_design(self, r, number):
        tables = list(TABLES)
        base = r.choice(tables)
        design = dict(id=f"random_{number}", table=base, columns=[], filters=[], order=[])
        sides = {"left": base}
        if r.random() < .7:
            other = r.choice([t for t in tables if t != base])
            names = ("id", "item_id") if base == "item" else ("item_id", "id") if other == "item" else None
            if names:
                sides["right"] = other
                design["join"] = dict(table=other, kind=r.choice(["LEFT", "INNER"]), pairs=[dict(left=names[0], right=names[1])])
        for name in "cd" if "join" in design and r.random() < .5 else "":
            start = r.choice(list(sides))
            other = r.choice(["tag", "owned"]) if sides[start] == "item" else "item"
            names = ("id", "item_id") if sides[start] == "item" else ("item_id", "id")
            design.setdefault("joins", []).append({"side": name, "from": start, "table": other, "kind": r.choice(["LEFT", "INNER"]),
                                                   "pairs": [dict(left=names[0], right=names[1])]})
            sides[name] = other
        serial, params = 0, {}
        grouped = r.random() < .5
        for _ in range(r.randint(1, 5)):
            serial += 1
            side = r.choice(list(sides))
            column = r.choice(list(TABLES[sides[side]][1]))
            number_column = not TABLES[sides[side]][1][column].startswith("TEXT")
            function = r.choice(["COUNT", "MIN", "MAX"] + ["SUM", "AVG"] * number_column) if grouped and r.random() < .6 else ""
            # An alias may repeat the name of another column, which must not change what ORDER BY or GROUP BY mean.
            alias = r.choice([f"out_{serial}", *TABLES[base][1]])
            if any(c["alias"] == alias for c in design["columns"]):
                alias = f"out_{serial}"
            design["columns"].append(dict(id=f"out_{serial}", side=side, column=column, alias=alias, member=f"M{serial}",
                                          aggregate=function, hidden=r.random() < .15))
        if all(c["hidden"] for c in design["columns"]):
            design["columns"][0]["hidden"] = False
        keys = {j.get("side", "right"): j["pairs"][0]["right"] for j in [design.get("join"), *design.get("joins", [])] if j}
        keys["left"] = design["join"]["pairs"][0]["left"] if "join" in design else ""
        for _ in range(r.randint(0, 3)):
            serial += 1
            side = r.choice(list(sides))
            column = r.choice(list(TABLES[sides[side]][1]))
            text = TABLES[sides[side]][1][column].startswith("TEXT")
            op = r.choice(["=", "!=", "<", "<=", ">", ">=", "IS NULL", "IS NOT NULL"] + ["LIKE"] * text)
            on = "right" in sides and r.random() < .5
            if on and op == "=" and column == keys[side]:
                on = False
            item = dict(id=f"in_{serial}", side=side, column=column, op=op, on=on)
            design["filters"].append(item)
            if op.startswith("IS "):
                continue
            value = self.random_value(r, sides[side], column)
            if r.random() < .4:
                item["value"] = cell(value)
            else:
                item["name"] = f"p{serial}"
                params[item["name"]] = value
        visible = [c for c in design["columns"] if not c["hidden"]]
        for c in r.sample(visible, r.randint(0, len(visible))):
            design["order"].append(dict(id=c["id"], direction=r.choice(["ASC", "DESC"])))
        return design, params

    def test_generated_sql_matches_the_graph(self):
        seed, scale = int(os.environ.get("ESQL_SEED", 20261223)), int(os.environ.get("ESQL_SCALE", 1))
        r = random.Random(seed)
        self.ids = ["a", "A", "b", "é", "10", "9"]
        files = {"profile.json": encoded(dict(format=1, id="visual_model", databases=dict(
            catalog=dict(storage="image", tables=["item", "tag"]), world=dict(storage="memory", tables=["owned"])))).decode()}
        for table, (_, columns, keys) in TABLES.items():
            fields = ",".join(f"{n} {t}" for n, t in columns.items())
            link = ",FOREIGN KEY(item_id) REFERENCES item(id)" if table == "tag" else ""
            files[f"schema/{table}.sql"] = f"CREATE TABLE {table}({fields},PRIMARY KEY({','.join(keys)}){link}) STRICT;\n"
        tables = relations(build(files).state, files)
        checked = rows_seen = 0
        for round_ in range(12 * scale):
            data = {t: [] for t in TABLES}
            for table, (_, columns, keys) in TABLES.items():
                known = set()
                for _ in range(r.randint(0, 9)):
                    row = {c: None if "NOT NULL" not in t and r.random() < .3 else self.random_value(r, table, c) for c, t in columns.items()}
                    key = tuple(row[k] for k in keys)
                    if key not in known:
                        known.add(key)
                        data[table].append(row)
            with closing(sqlite3.connect(":memory:")) as db:
                db.execute("ATTACH ':memory:' AS catalog")
                for table, (schema, columns, keys) in TABLES.items():
                    fields = ",".join(f"{n} {t}" for n, t in columns.items())
                    db.execute(f"CREATE TABLE {schema}.{table}({fields},PRIMARY KEY({','.join(keys)})) STRICT")
                    db.executemany(f"INSERT INTO {schema}.{table} VALUES({','.join('?' * len(columns))})",
                                   [tuple(row.values()) for row in data[table]])
                for number in range(120):
                    design, params = self.random_design(r, number)
                    where = f"seed {seed} round {round_} design {number}: {design} {params}"
                    compiled = compile_design(design, tables)
                    actual = [list(row) for row in db.execute(compiled["sql"], params)]
                    expected = evaluate(design, data, params)
                    self.assertEqual(len(actual), len(expected), where)
                    left = list(expected)
                    for row in actual:
                        match = next((i for i, e in enumerate(left) if all(map(same, row, e))), None)
                        self.assertIsNotNone(match, f"{where}\n{compiled['sql']}\nunexpected {row}, left {left[:5]}")
                        left.pop(match)
                    shown = [c for c in design["columns"] if not c["hidden"]]
                    for before, after in zip(actual, actual[1:]):
                        for sort in design["order"]:
                            i = next(i for i, c in enumerate(shown) if c["id"] == sort["id"])
                            sign = order(before[i], after[i]) * (1 if sort["direction"] == "ASC" else -1)
                            self.assertLessEqual(sign, 0, where + "\n" + compiled["sql"])
                            if sign:
                                break
                    # The declared pins must describe the values that arrive.
                    for i, pin in enumerate(compiled["contract"]["columns"]):
                        kind = dict(text=str, int64=int, double=float)[pin["type"].rstrip("?")]
                        for row in actual:
                            self.assertTrue(type(row[i]) is kind or row[i] is None and pin["type"].endswith("?"), f"{where} {pin} {row[i]!r}")
                    count = compiled["contract"]["cardinality"]
                    self.assertTrue(count == "many" or len(actual) == 1, where)
                    checked += 1
                    rows_seen += len(actual)
        self.assertGreater(rows_seen, checked, "The fixture should return rows")


if __name__ == "__main__":
    unittest.main()
