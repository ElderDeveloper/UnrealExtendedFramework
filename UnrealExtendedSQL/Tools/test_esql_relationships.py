"""Typed links, graph diagnostics and retained simulation inputs."""
import unittest

from esql_relationships import validate
from esql_source import cell, encoded, parse
from test_esql import Workspace as _Fixture


class Relationships(unittest.TestCase):
    def inspect(self, links, **options):
        rows = [[cell(key), cell(encoded(dict(items=[dict(child=v) for v in refs])).decode())]
                for key, refs in links.items()]
        rule = dict(column="payload", target="part", path="items[*].child", graph="components", **options)
        return validate(dict(tables=dict(part=dict(columns=["id", "payload"], keys=["id"], rows=rows))),
                        {"columns/part.json": encoded(dict(relationships=[rule]))})

    def test_shared_suffix_and_depth(self):
        values = {"A": ["b", "c"], "b": ["c"], "c": ["d"], "d": []}
        self.assertEqual(self.inspect(values, roots=["A"], max_depth=3, max_children=2),
                         dict(rules=1, references=4, graphs=1))
        with self.assertRaisesRegex(ValueError, r"depth exceeds 2.*'A'.*'b'.*'c'.*'d'"):
            self.inspect(values, max_depth=2)
        with self.assertRaisesRegex(ValueError, "unreachable"):
            self.inspect(values, roots=["b"])
        with self.assertRaisesRegex(ValueError, "exceeds 1 children"):
            self.inspect(values, max_children=1)
        values["d"] = ["A"]
        with self.assertRaisesRegex(ValueError, r"cycle .*'A'.*'d'.*'A'"):
            self.inspect(values)

    def test_iterative_walk_and_exact_json_keys(self):
        sequence = {n: [n + 1] for n in range(2000)}
        sequence[2000] = []
        self.assertEqual(self.inspect(sequence)["references"], 2000)
        for value in ("b", 1):
            with self.assertRaisesRegex(ValueError, r"payload.items\[0\].child: missing"):
                self.inspect({"a": [value], "B": [], "1": []})
        with self.assertRaisesRegex(ValueError, "expected a text or integer"):
            self.inspect({"a": [True]})
        self.assertEqual(self.inspect({"a": [None]}, optional=True)["references"], 0)

    def test_multi_table_graph(self):
        table = lambda one, other: dict(columns=["id", "other"], keys=["id"], rows=[[cell(one), cell(other)]])
        state = dict(tables={"x": table("a", "b"), "y": table("b", "a")})
        rules = [dict(table=a, column="other", target=b, graph="xy") for a, b in [("x", "y"), ("y", "x")]]
        with self.assertRaisesRegex(ValueError, r"cycle x.*y.*x"):
            validate(state, {}, rules)
        rules[0]["graph"] = ""
        self.assertEqual(validate(state, {}, rules)["references"], 2)


class Draft(unittest.TestCase):
    call = _Fixture.call
    edit = _Fixture.edit
    setUp = _Fixture.setUp

    def test_snapshot_and_persistent_checks(self):
        self.rows.write_text(self.rows.read_text().replace("Light the beacon", "relay")
                             .replace("Repair the relay", "beacon"))
        path = self.src / "columns/mission.json"
        path.parent.mkdir(exist_ok=True)
        metadata = parse(path.read_bytes()) if path.exists() else {}
        metadata["relationships"] = [dict(column="title", target="mission")]
        path.write_bytes(encoded(metadata))
        self.call("init")
        said = self.call("relationships")
        self.assertEqual([said["rules"], said["graphs"], said["references"]], [1, 0, 2])
        with self.assertRaisesRegex(ValueError, "missing"):
            self.edit(column="title", value=cell("not_found"))
        self.edit()
        snapshot = self.call("properties", compare_base=True)
        self.assertEqual(snapshot["baseline"]["tables"]["mission"]["rows"][0][2], cell(120))
        draft = next(item for item in snapshot["draft"]["pages"] if item["table"] == "mission")
        self.assertEqual(draft["rows"][0][2], cell(150))


del _Fixture



if __name__ == "__main__":
    unittest.main()
