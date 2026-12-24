"""A small project with every managed column fact in both databases, for the tests of the authoring tools."""
from contextlib import closing
import json
from pathlib import Path
import sqlite3
import tempfile
import unittest

from esql_publish import beside
from esql_schema import generated, normal
from esql_source import cell, encoded, inserts, read_tree
from esql_work import execute


def column(name, type="TEXT", **facts):
    return dict(name=name, type=type, **facts)


def must(name, type="TEXT", **facts):
    return column(name, type, not_null=True, **facts)


def link(columns, table, target):
    return dict(columns=[columns], table=table, target=[target])


CATALOG = dict(
    region=dict(columns=[column("id"), must("name", unique=True)], keys=["id"]),
    mission=dict(columns=[column("id"), must("title"), must("region", indexed=True), must("reward", "INTEGER", default=cell(0), min="0"),
                          must("level", choices=["Easy", "Hard"], default=cell("Easy")), must("active", "BOOLEAN", default=cell(1)),
                          must("goals", "JSON", default=cell("[]")), column("weight", "REAL", max="9.5")],
                 keys=["id"], references=[link("region", "region", "id")]))
WORLD = dict(
    crew=dict(columns=[column("id"), must("wins", "INTEGER", default=cell(0))], keys=["id"]),
    pilot=dict(columns=[column("id"), must("name"), column("crew_id", indexed=True)], keys=["id"], references=[link("crew_id", "crew", "id")]),
    progress=dict(columns=[column("pilot_id"), column("mission_id"), must("stars", "INTEGER", default=cell(0), min="0", max="3")],
                  keys=["pilot_id", "mission_id"],
                  references=[link("pilot_id", "pilot", "id"), link("mission_id", "mission", "id")]),
    log=dict(columns=[column("event", "INTEGER"), must("text"), column("pilot_id")], keys=["event"], references=[link("pilot_id", "pilot", "id")]))
ROWS = dict(
    region=[("dusk", "Dusk"), ("frost", "Frost")],
    mission=[("beacon", "Light the beacon", "dusk", 120, "Easy", 1, '[{"count":1}]', 1.5), ("relay", "Repair the relay", "dusk", 80, "Hard", 0, "[]", None),
             ("survey", "Survey the ice", "frost", 200, "Hard", 1, "[]", None)],
    crew=[("orion", 6), ("zenith", 4)], pilot=[("ada", "Ada", "orion"), ("bo", "Bo", None)],
    progress=[("ada", "beacon", 2), ("ada", "relay", 0), ("bo", "beacon", 3)], log=[(1, "Started", "ada"), (2, "Ended", None)])
POLICY = dict(table="pilot", version=1, key=["id"], columns=["id", "name"], column_audiences=dict(name="everyone"),
              audience=dict(kind="everyone", owner_column="id", group_columns=dict(crew="crew_id")))


def project_files():
    storage = {**dict.fromkeys(CATALOG, "catalog"), **dict.fromkeys(WORLD, "world")}
    files = {"profile.json": json.dumps(dict(format=1, id="adventure", databases=dict(
        catalog=dict(storage="image", tables=list(CATALOG)), world=dict(storage="durable", tables=list(WORLD), attach=["catalog"])),
        resident=[dict(table="catalog.mission"), dict(table="world.progress", lists=["mission_id"])], tracked=["world.log"]), indent=2) + "\n"}
    for table, spec in {**CATALOG, **WORLD}.items():
        design = normal(dict(spec, table=table))
        files[f"schema/{table}.generated.sql"] = generated(design, storage)
        files[f"columns/{table}.json"] = encoded(dict(table=table, columns={f["name"]: dict(type="json") for f in spec["columns"]
                                                                          if f["type"] == "JSON"})).decode()
        rows = [[cell(v) for v in row] for row in ROWS[table]]
        path = f"seeds/{table}.rows.sql" if storage[table] == "world" else f"rows/{table}.rows.sql"
        files[path] = inserts(table, dict(columns=[f["name"] for f in spec["columns"]], rows=rows))
    files["views/board.sql"] = "CREATE VIEW board AS SELECT m.id, m.title, r.name AS region FROM mission m JOIN region r ON r.id = m.region;\n"
    files["queries/rewards.sql"] = "SELECT id, reward FROM catalog.mission WHERE reward >= :least ORDER BY id;\n"
    files["queries/rewards.contract.json"] = json.dumps(dict(
        id="rewards", version=1, mode="read", cardinality="many", parameters=[dict(id="in_01", name="least", type="int64")],
        columns=[dict(id="out_01", alias="id", type="text"), dict(id="out_02", alias="reward", type="int64")]), indent=2) + "\n"
    files["policies/pilot.policy.json"] = json.dumps(POLICY, indent=2) + "\n"
    return files


def write_tree(root, files):
    for path, text in files.items():
        target = root / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(text.encode())
    return root


class Project(unittest.TestCase):
    """Each test gets its own copy of the project and an initialized workspace."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="esql-project-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.src, self.work = self.root / "src", self.root / "work"
        write_tree(self.src, self.files())
        self.addCleanup(lambda: beside(self.src, ".pending").unlink(missing_ok=True))
        self.call("init")

    def files(self):
        return project_files()

    def call(self, action, **request):
        result = execute(action, self.src, self.work, request)
        return result() if callable(result) else result

    def refuse(self, reason, action, **request):
        """A refusal must name its reason and leave the draft as it was."""
        draft = self.work / "drafts/changes.json"
        before = draft.read_bytes() if draft.exists() else None
        with self.assertRaisesRegex((ValueError, sqlite3.Error), reason):
            self.call(action, **request)
        self.assertEqual(draft.read_bytes() if draft.exists() else None, before, "A refused edit changed the draft")

    def row(self, table, *key):
        """One row of the draft as plain text by column, or None."""
        page = self.call("page", table=table, find=[cell(k) for k in key], limit=1)
        return dict(zip(page["columns"], [v["value"] for v in page["rows"][0]])) if page["found"] >= 0 else None

    def table(self, table):
        return [[v["value"] for v in row] for row in self.call("page", table=table, limit=1000)["rows"]]

    def apply(self, op, table, key=None, expected=None, **values):
        request = dict(table=table, op=op, values={k: cell(v) for k, v in values.items()})
        if key is not None:
            request["key"] = [cell(k) for k in (key if isinstance(key, tuple) else (key,))]
        if expected:
            request["expected"] = {k: cell(v) for k, v in expected.items()}
        return self.call("row_apply", **request)

    def design(self, table):
        return self.call("schema_info", table=table)["design"]

    def change(self, design, **options):
        plan = self.call("schema_preview", design=design, **options)
        return self.call("schema_apply", design=design, expected_revision=plan["revision"], **options)

    def publish(self):
        plan = self.call("preview")
        self.assertEqual(plan["conflicts"], [])
        self.call("sync", expected_revision=plan["revision"], checked_out=plan["files"])
        return read_tree(self.src)

    def external(self, *sql):
        with closing(sqlite3.connect(self.work / "work.db", isolation_level=None)) as db:
            for statement in sql:
                db.execute(statement)
