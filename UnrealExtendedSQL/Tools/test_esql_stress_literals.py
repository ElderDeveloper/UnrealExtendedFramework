"""Named SQL with random BLOB and text literals, which the game accepts, has to pass the authoring tool as well."""
import os
import random
import unittest

from esql_source import compile_tree, encoded


class Literals(unittest.TestCase):
    def test_named_sql_accepts_every_blob_literal(self):
        seed, scale = int(os.environ.get("ESQL_SEED", 20261223)), int(os.environ.get("ESQL_SCALE", 1))
        r = random.Random(seed)
        files = {
            "profile.json": encoded(dict(format=1, id="literals", databases=dict(
                catalog=dict(storage="image", tables=["entry"]), world=dict(storage="memory", tables=["held"])))).decode(),
            "schema/entry.sql": "CREATE TABLE entry(id TEXT PRIMARY KEY NOT NULL,data BLOB) STRICT;\n",
            "schema/held.sql": "CREATE TABLE held(id INTEGER PRIMARY KEY,data BLOB,note TEXT) STRICT;\n"}
        for number in range(40 * scale):
            raw = bytes(r.randrange(256) for _ in range(r.randint(0, 12)))
            blob, text = "x'" + raw.hex() + "'", r.choice(["'plain'", "'it''s'", "'雪 %'", "'x''ff'''"])
            write = number % 2
            sql = r.choice([
                f"UPDATE held SET data={blob},note={text} WHERE id=1", f"INSERT INTO held(data) VALUES({blob})",
                f"DELETE FROM held WHERE data={blob} AND note<>{text}"] if write else [
                f"SELECT {blob} AS data FROM catalog.entry", f"SELECT data FROM catalog.entry WHERE data>={blob}",
                f"SELECT data FROM held WHERE data={blob} OR note={text}", f"SELECT coalesce(data,{blob}) AS data FROM held"])
            name = f"sql_{number}"
            contract = dict(id=name, version=1, mode="write" if write else "read", parameters=[])
            contract.update(dict(expect_rows=[1]) if write else dict(cardinality="many", columns=[dict(id="out", alias="data", type="bytes?")]))
            path = ("commands/" if write else "queries/") + name
            case = dict(files, **{path + ".sql": sql + ";\n", path + ".contract.json": encoded(contract).decode()})
            with self.subTest(f"seed {seed} number {number}: {sql}"):
                compile_tree(case)


if __name__ == "__main__":
    unittest.main()
