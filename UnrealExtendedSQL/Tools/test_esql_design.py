"""Managed tables: the exact generated text, and every change to a design with its rows, references, metadata and refusals."""
from contextlib import closing
from copy import deepcopy
import sqlite3
import unittest

from esql_schema import ddl, expression, generated, managed, normal
from esql_source import cell, parse, read_tree
from esql_testing import Project, column, link, must, project_files

GOLDEN = '''-- esql-design: {"checks":["length(title) > 0"],"columns":[{"name":"pilot_id","type":"TEXT"},{"name":"number","type":"INTEGER"},{"name":"title","not_null":true,"type":"TEXT","unique":true},{"indexed":true,"name":"mission_id","not_null":true,"type":"TEXT"},{"name":"crew_id","type":"TEXT"},{"default":{"type":"integer","value":"0"},"max":"3","min":"0","name":"stars","not_null":true,"type":"INTEGER"},{"default":{"type":"real","value":"1.0"},"max":"1.5","min":"0.0","name":"speed","not_null":true,"type":"REAL"},{"choices":["Easy","Pilot's own"],"default":{"type":"text","value":"Easy"},"name":"rank","not_null":true,"type":"TEXT"},{"default":{"type":"integer","value":"0"},"name":"done","not_null":true,"type":"BOOLEAN"},{"default":{"type":"text","value":"{\\"lap\\":1}"},"name":"state","not_null":true,"type":"JSON"},{"json":true,"name":"old_state","type":"TEXT"},{"default":{"type":"blob","value":"00ff"},"name":"photo","type":"BLOB"},{"default":{"type":"text","value":"One\\n\\"two\\" é"},"name":"note","type":"TEXT"}],"keys":["pilot_id","number"],"references":[{"columns":["mission_id"],"table":"mission","target":["id"]},{"columns":["crew_id"],"table":"crew","target":["id"]}],"table":"voyage"}
CREATE TABLE "voyage" (
    "pilot_id" TEXT NOT NULL,
    "number" INTEGER NOT NULL,
    "title" TEXT NOT NULL UNIQUE,
    "mission_id" TEXT NOT NULL,
    "crew_id" TEXT,
    "stars" INTEGER NOT NULL DEFAULT (0) CHECK ("stars" >= 0) CHECK ("stars" <= 3),
    "speed" REAL NOT NULL DEFAULT (1.0) CHECK ("speed" >= 0.0) CHECK ("speed" <= 1.5),
    "rank" TEXT NOT NULL DEFAULT ('Easy') CHECK ("rank" IN ('Easy', 'Pilot''s own')),
    "done" INTEGER NOT NULL DEFAULT (0) CHECK ("done" IN (0, 1)),
    "state" TEXT NOT NULL DEFAULT ('{"lap":1}') CHECK (json_valid("state")),
    "old_state" TEXT,
    "photo" BLOB DEFAULT (X'00FF'),
    "note" TEXT DEFAULT ('One'||char(10)||'"two" é'),
    PRIMARY KEY ("pilot_id", "number"),
    FOREIGN KEY ("crew_id") REFERENCES "crew" ("id"),
    CHECK (length(title) > 0)
) STRICT;
CREATE INDEX "ix_voyage__mission_id" ON "voyage" ("mission_id");
'''


def voyage():
    return dict(table="voyage", keys=["pilot_id", "number"], checks=["length(title) > 0"], columns=[
        column("pilot_id"), column("number", "INTEGER"), must("title", unique=True, indexed=False), must("mission_id", indexed=True),
        column("crew_id", not_null=False), must("stars", "INTEGER", default=cell(0), min="0", max="3"),
        must("speed", "REAL", default=cell(1), min="0", max="1.5"), must("rank", choices=["Easy", "Pilot's own"], default=cell("Easy")),
        must("done", "BOOLEAN", default=cell(0)), must("state", "JSON", default=cell('{"lap":1}')), column("old_state", json=True),
        column("photo", "BLOB", default=cell(b"\0\xff")), column("note", default=cell('One\n"two" é'), choices=[])],
        references=[link("mission_id", "mission", "id"), link("crew_id", "crew", "id")])


class Text(unittest.TestCase):
    storage = dict(voyage="world", crew="world", mission="catalog")

    def test_every_fact_has_one_exact_text(self):
        text = generated(normal(voyage()), self.storage)
        self.assertEqual(text, GOLDEN)
        files = {"schema/voyage.generated.sql": text, "profile.json":
                 '{"databases":{"catalog":{"tables":["mission"]},"world":{"tables":["voyage","crew"]}}}'}
        self.assertEqual(managed(files, "voyage"), normal(voyage()))
        files["profile.json"] = files["profile.json"].replace('["voyage","crew"]', '["voyage"]').replace('["mission"]', '["mission","crew"]')
        self.assertIsNone(managed(files, "voyage"), "The clause of a parent depends on where that parent lives")
        self.assertEqual(normal(dict(voyage(), columns=[column("a", "REAL", min="-0.0", default=cell(-0.0))]))["columns"][0],
                         column("a", "REAL", min="0.0", default=cell(0.0)))

    def test_a_design_of_the_first_format_keeps_its_bytes(self):
        old = dict(table="links", keys=["id"], columns=[dict(name="id", type="TEXT", not_null=False), dict(name="n", type="INT", default=cell(3)),
                                                        dict(name="data", type="TEXT", json=True), dict(name="any", type="ANY")])
        self.assertEqual(generated(old), '-- esql-design: {"columns":[{"name":"id","not_null":false,"type":"TEXT"},{"default":{"type":"integer",'
                         '"value":"3"},"name":"n","type":"INT"},{"json":true,"name":"data","type":"TEXT"},{"name":"any","type":"ANY"}],"keys":["id"],'
                         '"table":"links"}\nCREATE TABLE "links" (\n    "id" TEXT NOT NULL,\n    "n" INT DEFAULT (3),\n    "data" TEXT,\n    "any" ANY,\n'
                         '    PRIMARY KEY ("id")\n) STRICT;\n')

    def test_sqlite_enforces_what_the_text_says(self):
        with closing(sqlite3.connect(":memory:")) as db:
            db.executescript(ddl(normal(voyage()), self.storage))
            good = dict(pilot_id="a", number=1, title="T", mission_id="m")
            insert = lambda row: db.execute(f"INSERT INTO voyage({','.join(row)}) VALUES({','.join('?' * len(row))})", list(row.values()))
            insert(good)
            self.assertEqual(db.execute("SELECT stars,speed,rank,done,state,photo,note FROM voyage").fetchone(),
                             (0, 1.0, "Easy", 0, '{"lap":1}', b"\0\xff", 'One\n"two" é'))
            for bad in (dict(stars=4), dict(stars=-1), dict(speed=1.6), dict(rank="Hard"), dict(done=2), dict(state="{"), dict(title="")):
                with self.subTest(bad=bad), self.assertRaisesRegex(sqlite3.IntegrityError, "CHECK"):
                    insert(dict(good, number=2, **dict(dict(title="U"), **bad)))
            with self.assertRaisesRegex(sqlite3.IntegrityError, "UNIQUE"):
                insert(dict(good, number=3))

    def test_refused_designs(self):
        for reason, change in [
                ("Use TEXT or INTEGER for the primary key", dict(columns=[column("id", "JSON")])),
                ("number type", dict(columns=[column("id"), column("a", min="1")])),
                ("distinct choices", dict(columns=[column("id"), column("a", choices=["x", "x"])])),
                ("distinct choices", dict(columns=[column("id"), column("a", "BLOB", choices=["00"])])),
                ("a takes one of x", dict(columns=[column("id"), column("a", choices=["x"], default=cell("y"))])),
                ('a takes one of "", x', dict(columns=[column("id"), column("a", choices=["", "x"], default=cell("y"))])),
                ("a must be at most 1", dict(columns=[column("id"), column("a", "INTEGER", max="1", default=cell(2))])),
                ("decimal integer", dict(columns=[column("id"), column("a", "INTEGER", max="many")])),
                ("STRICT SQL storage", dict(columns=[column("id"), column("a", "VARCHAR")])),
                ("Unknown column property", dict(columns=[column("id"), column("a", collate="x")])),
                ("Unknown design property", dict(extra=1)), ("Invalid SQL id", dict(table="A")), ("ordered column", dict(keys=[]))]:
            with self.subTest(reason=reason), self.assertRaisesRegex((ValueError, KeyError), reason):
                ddl(normal(dict(dict(table="t", columns=[column("id")], keys=["id"]), **change)))

    def test_a_check_cannot_leave_its_brackets(self):
        for good in ("a > 1", "a IN ('x;--', \")\")", "(a) - (b) / 2", "a <> 'it''s'"):
            self.assertEqual(expression(good), good)
        for bad in ("1); DROP TABLE t; --", "a) OR (b", "a -- why", "a /* b */", "a;b", "'open", "", " a", "((a)"):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                expression(bad)


class Changes(Project):
    def files(self):
        files = project_files()
        files["columns/crew.json"] = '{"table":"crew","label":"id","columns":{"wins":{"label":"Victories","display":{"as":"amount","with":"id"}}}}'
        files["columns/log.json"] = '{"table":"log","columns":{},"relationships":[{"column":"pilot_id","target":"pilot","optional":true}]}'
        return files

    def test_a_new_world_table_with_a_reference_into_the_catalog(self):
        design = dict(table="badge", columns=[column("id"), column("mission_id")], keys=["id"], references=[link("mission_id", "mission", "id")])
        plan = self.call("schema_preview", design=design, storage="world")
        self.assertNotIn("FOREIGN KEY", plan["sql"])
        self.assertEqual(plan["report"], ["Create badge", "Add id · TEXT", "Add mission_id · TEXT", "0 rows · id · 0 incoming relationships"])
        self.assertFalse((self.work / "drafts/changes.json").exists(), "A preview changed the draft")
        self.refuse("Reviewed inputs changed", "schema_apply", design=design, storage="catalog", expected_revision=plan["revision"])
        self.refuse("Review the proposed change", "schema_apply", design=design, storage="world")
        page = self.call("schema_apply", design=design, storage="world", expected_revision=plan["revision"])
        self.assertEqual((page["table"], page["storage"], page["total"]), ("badge", "world", 0))
        self.refuse("badge refers to a missing row of mission", "row_apply", table="badge", op="insert", values=dict(id=cell("a"), mission_id=cell("x")))
        self.apply("insert", "badge", id="a", mission_id="beacon")
        self.refuse("used by .*badge.mission_id", "table_drop", table="mission")
        published = self.publish()
        self.assertEqual(parse(published["profile.json"])["databases"]["world"]["tables"][-1], "badge")
        self.assertEqual(self.call("changes")["changes"]["total"], 0)
        for reason, request in [("already exists", dict(design=dict(design, table="crew"), copy="badge")),
                                ("Missing foreign key target", dict(design=dict(design, table="x", references=[link("mission_id", "gone", "id")]))),
                                ("not unique", dict(design=dict(design, table="x", references=[link("mission_id", "mission", "title")]), storage="world")),
                                ("reserves the name", dict(design=dict(design, table="aux", references=[])))]:
            with self.subTest(reason=reason):
                self.refuse(reason, "schema_preview", **request)

    def test_rename_a_table_with_everything_that_names_it(self):
        reply = self.call("table_rename", table="crew", to="team")
        self.assertIn("Relink pilot.crew_id → team.id", reply["report"])
        self.assertEqual(self.design("pilot")["references"], [link("crew_id", "team", "id")])
        self.call("table_rename", table="pilot", to="flyer")
        files = self.publish()
        self.assertEqual({p for p in files if "crew" in p or "pilot" in p}, set())
        self.assertEqual(parse(files["columns/team.json"])["columns"]["wins"]["label"], "Victories")
        self.assertEqual(parse(files["columns/log.json"])["relationships"][0]["target"], "flyer")
        self.assertIn('REFERENCES "team" ("id")', files["schema/flyer.generated.sql"])
        self.assertEqual(parse(files["profile.json"])["databases"]["world"]["tables"], ["team", "flyer", "progress", "log"])
        self.assertEqual(self.table("team"), [["orion", "6"], ["zenith", "4"]])

    def test_rename_and_drop_name_their_dependents(self):
        design = self.design("mission")
        self.refuse("mission is used by queries/rewards.sql, views/board.sql", "schema_preview", design=design, storage="world")
        self.assertIn("Update queries/rewards.sql, views/board.sql", self.call("table_rename", table="mission", to="quest")["report"])
        self.call("undo")
        self.refuse("region is used by mission.region, views/board.sql", "table_drop", table="region")
        self.refuse(r"pilot is used by progress.pilot_id, log.pilot_id", "table_drop", table="pilot")
        self.refuse("Unknown table", "table_drop", table="nothing")
        self.refuse("already exists", "table_rename", table="crew", to="log")
        for table in ("progress", "log"):
            self.call("table_drop", table=table)
        profile = parse(self.publish()["profile.json"])
        self.assertEqual((profile["resident"], profile["tracked"]), ([dict(table="catalog.mission")], []))
        self.call("file_save", files=[dict(path=p, text=None) for p in ("queries/rewards.sql", "queries/rewards.contract.json", "views/board.sql")])
        self.call("table_drop", table="mission")
        self.refuse("needs one catalog table", "table_drop", table="region")

    def test_rename_drop_and_convert_columns(self):
        design = self.design("log")
        design["columns"] = [design["columns"][0], must("note"), column("pilot_id", indexed=True)]
        self.refuse("text would be lost", "schema_preview", design=design)
        reply = self.change(design, renames=dict(note="text"))
        self.assertEqual([r[:2] for r in self.table("log")], [["1", "Started"], ["2", "Ended"]])
        self.assertIn("text → note", reply["report"])
        design["columns"][1]["type"] = "INTEGER"
        self.refuse("Incompatible text", "schema_preview", design=design)
        self.refuse("cannot turn 'Started' into INTEGER", "schema_preview", design=design, convert=["note"])
        self.apply("update", "log", 1, note="17"), self.apply("update", "log", 2, note="18.0")
        self.assertEqual(self.change(design, convert=["note"])["risks"], ["Convert note from TEXT to INTEGER"])
        self.assertEqual([r[1] for r in self.table("log")], ["17", "18"])
        design["columns"].pop(1)
        self.assertEqual(self.change(design, drops=["note"])["risks"], ["Drop log.note and its stored values"])
        self.assertEqual(self.call("changes")["schema"][0]["items"], ["Change index of pilot_id", "Drop text"])
        for _ in range(5):
            self.call("undo")
        self.assertEqual(self.table("log"), [["1", "Started", "ada"], ["2", "Ended", ""]])

    def test_a_renamed_key_relinks_and_a_lost_one_stops(self):
        design = self.design("crew")
        design["columns"][0]["name"], design["keys"] = "crew_id", ["crew_id"]
        self.change(design, renames=dict(crew_id="id"))
        self.assertEqual(self.design("pilot")["references"], [link("crew_id", "crew", "crew_id")])
        meta = parse(self.publish()["columns/crew.json"])
        self.assertEqual((meta["label"], meta["columns"]["wins"]["display"]["with"]), ("crew_id", "crew_id"))
        gone = dict(design, columns=[column("wins", "INTEGER")], keys=["wins"])
        self.refuse("pilot.crew_id still references crew.crew_id", "schema_preview", design=gone, drops=["crew_id"])

    def test_a_table_moves_to_the_other_database(self):
        design = self.design("crew")
        self.assertIn("FOREIGN KEY", self.call("schema_info", table="pilot")["sql"])
        reply = self.change(design, storage="catalog")
        self.assertRegex(reply["risks"][0], "readable by every player")
        self.assertEqual(reply["storage"], "catalog")
        self.assertNotIn("FOREIGN KEY", self.call("schema_info", table="pilot")["sql"])
        self.refuse("pilot refers to a missing row of crew", "row_apply", table="pilot", op="update", key=[cell("bo")], values=dict(crew_id=cell("x")))
        files = self.publish()
        self.assertIn("rows/crew.rows.sql", files)
        self.assertNotIn("seeds/crew.rows.sql", files)
        self.assertEqual(parse(files["profile.json"])["databases"]["catalog"]["tables"], ["region", "mission", "crew"])
        self.change(design, storage="world")
        self.assertIn("FOREIGN KEY", self.call("schema_info", table="pilot")["sql"])

    def test_a_policy_falls_when_its_columns_change(self):
        design = self.design("pilot")
        design["columns"].append(column("mood"))
        self.change(design)
        self.assertEqual(self.call("overview")["policies"], ["pilot"], "A new column publishes nothing by itself")
        design["columns"][1]["name"] = "title"
        self.assertIn("Visibility resets to Server only. Review the fields before sharing again.", self.change(design, renames=dict(title="name"))["report"])
        self.assertEqual(self.call("overview")["policies"], [])

    def test_duplicate_with_and_without_rows(self):
        design = dict(self.design("mission"), table="mission_copy")
        self.assertEqual(self.change(design, copy="mission", with_rows=True)["total"], 3)
        self.assertEqual(self.change(dict(design, table="mission_empty"), copy="mission")["total"], 0)
        self.assertEqual(self.call("changes")["changes"], dict(rows=3, schema=2, files=0, total=5))

    def test_every_schema_change_can_be_reverted_byte_by_byte(self):
        source = read_tree(self.src)

        def crew():
            design = self.design("crew")
            design["columns"][0]["name"], design["keys"] = "crew_id", ["crew_id"]
            self.change(design, renames=dict(crew_id="id"))
            self.apply("update", "crew", "orion", wins=1)

        def both():
            self.call("table_rename", table="crew", to="team")
            self.change(self.design("team"), storage="catalog")

        steps = [(crew, "schema:crew"), (lambda: self.call("table_rename", table="crew", to="team"), "schema:team"), (both, "schema:team"),
                 (lambda: self.call("table_drop", table="progress"), "dropped:progress"),
                 (lambda: self.change(dict(table="extra", columns=[column("id")], keys=["id"])), "schema:extra")]
        for number, (change, identity) in enumerate(steps):
            with self.subTest(number=number, identity=identity):
                change()
                self.assertGreater(self.call("changes")["changes"]["schema"], 0)
                self.call("change_revert", id=identity)
                self.assertEqual(self.call("preview")["files"], [], "Something of the change is left")
                self.assertFalse(self.call("overview")["draft"])
                self.call("undo")
                self.assertGreater(len(self.call("preview")["files"]), 0)
                self.call("discard")
        self.assertEqual(read_tree(self.src), source)
        self.call("table_rename", table="crew", to="team")
        self.refuse("no longer exists", "change_revert", id="schema:crew")


class Manual(Project):
    def files(self):
        files = project_files()
        files["schema/pilot.sql"] = files.pop("schema/pilot.generated.sql").partition("\n")[2]
        return files

    def test_a_handwritten_neighbour_is_never_rewritten(self):
        self.refuse("pilot refers to crew and is written by hand", "table_rename", table="crew", to="team")
        self.refuse("pilot.sql is written by hand", "table_rename", table="pilot", to="flyer")
        self.assertTrue(self.call("schema_preview", design=self.design("pilot"))["manual"])
        self.apply("insert", "pilot", id="cy", name="Cy")
        design = deepcopy(self.design("crew"))
        design["columns"].append(column("note"))
        self.change(design)
        self.publish()
        facts = {c["name"]: c for t in self.call("overview")["tables"] if t["name"] == "pilot" for c in t["columns"]}
        self.assertEqual((facts["crew_id"]["ref"], facts["crew_id"]["indexed"], facts["name"]["required"]),
                         (dict(table="crew", column="id"), True, True))


if __name__ == "__main__":
    unittest.main()
