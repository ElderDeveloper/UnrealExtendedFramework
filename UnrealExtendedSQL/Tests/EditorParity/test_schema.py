"""The table designers of both editors: the same change gives the same report, the same refusal and the same files.
Each case is one change of a design. Python sends what the Unreal window sends, the page runs its own designer."""
from copy import deepcopy
import json
import shutil
import unittest

from test_parity import HERE, SAMPLE, SKIP, Folder
from esql_source import cell, read_tree
from esql_work import execute

CELLS = dict(INTEGER="integer", BOOLEAN="integer", REAL="real", BLOB="blob")
PAGE = """(async cases=>{const out=[];for(const c of cases){
 await startDesign(c.table||c.copy||'',c.copy?'copy':'edit');const d=design;
 if(c.name!==undefined)d.name=c.name;if(c.storage)d.catalog=c.storage==='catalog';d.withRows=!!c.rows;
 const f=k=>d.fields.find(x=>x.name===k);
 d.fields=d.fields.filter(x=>!(c.drop||[]).includes(x.name));
 for(const [k,to] of c.rename||[])d.fields.find(x=>x.origin===k).name=to;
 for(const x of c.add||[])d.fields.push({...newField(),name:x});
 for(const [k,v] of Object.entries(c.set||{})){const x=f(k),{type,choices,...rest}=v;if(type)Object.assign(x,{type,dft:null,ref:'',min:'',max:'',choices:'',raw:undefined});Object.assign(x,rest);if(choices)x.choices=choices.map(choiceLine).join('\\n')}
 if(c.keys)for(const x of d.fields){x.pk=c.keys.includes(x.name);x.pkOrd=x.pk?c.keys.indexOf(x.name)+1:undefined;if(x.pk)x.required=true}
 for(const l of c.links||[])d.links.push({...l,columns:l.columns.map(k=>f(k).id)});
 if(c.order)d.fields=c.order.map(f);
 try{const plan=await designReview();out.push({report:plan.report,risks:plan.risks,files:projectFiles(plan.s)})}catch(e){out.push({error:e.message})}
}return out})(%s)"""

CHAIN = dict(
    id="chain", table="progress", node="Chain", row="FChain", version=1, filters=[], order=[],
    columns=[dict(id="out_01", side="left", column="stars", alias="stars"), dict(id="out_02", side="right", column="title", alias="title"), dict(id="out_03", side="c", column="name", alias="region")],
    join=dict(table="mission", kind="INNER", pairs=[dict(left="mission_id", right="id")]),
    joins=[{"side": "c", "from": "right", "table": "region", "kind": "LEFT", "pairs": [dict(left="region", right="id")]}])

CASES = [
    dict(table="mission", rename=[["region", "place"]], name="quest"),
    dict(table="region", rename=[["id", "code"], ["name", "label"]], name="area"),
    dict(table="mission", rename=[["reward", "credits"]]),
    dict(table="mission", rename=[["reward", "time_limit_sec"], ["time_limit_sec", "reward"]]),
    dict(table="mission", rename=[["id", "code"], ["title", "name"]], name="quest"),
    dict(table="mission", rename=[["title", "order"], ["region", "place"], ["icon", "picture"]]),
    dict(table="mission", drop=["difficulty", "icon"], add=["difficulty"], set=dict(difficulty=dict(type="INTEGER", dft="4", required=True, indexed=True, min="1", max="9"))),
    dict(table="mission", add=["priority", "speed", "note"], set=dict(priority=dict(type="INTEGER", dft="3", required=True), speed=dict(type="REAL", dft="1.5", min="0", max="2e1"),
                                                                      note=dict(choices=["One", "It's two"], dft="It's two"))),
    dict(table="mission", order=["icon", "id", "title", "region", "reward", "difficulty", "repeatable", "objectives", "rewards", "time_limit_sec", "optional"]),
    dict(table="mission", set=dict(difficulty=dict(choices=["Easy", "Standard", "Hard", "Elite", "Mad"]), reward=dict(max="500"), title=dict(unique=False, indexed=True))),
    dict(table="mission", set=dict(time_limit_sec=dict(type="TEXT", dft="180"), repeatable=dict(type="INTEGER"))),
    dict(table="mission", set=dict(repeatable=dict(type="TEXT"), difficulty=dict(type="JSON"))),
    dict(table="mission", set=dict(reward=dict(type="REAL"))),
    dict(table="mission", set=dict(title=dict(required=False))),
    dict(table="mission", drop=["reward"]),
    dict(table="mission", set=dict(reward=dict(max="100"))),
    dict(table="mission", set=dict(difficulty=dict(choices=["Easy"]))),
    dict(table="mission", set=dict(region=dict(unique=True))),
    dict(table="mission", set=dict(difficulty=dict(ref="region.id"))),
    dict(table="mission", set=dict(reward=dict(ref="region.id"))),
    dict(table="mission", keys=["region"]),
    dict(table="mission", keys=["id", "region"]),
    dict(table="mission", add=["priority"], set=dict(priority=dict(type="INTEGER", required=True))),
    dict(table="mission", storage="world"),
    dict(table="region", rename=[["id", "code"]], name="zone"),
    dict(table="region", rename=[["name", "title"]]),
    dict(table="region", rename=[["name", "id"], ["id", "name"]], drop=["weather"]),
    dict(table="region", keys=["name"]),
    dict(table="region", drop=["id"], keys=["name"]),
    dict(table="pilot", rename=[["display_name", "name"], ["id", "who"]]),
    dict(table="pilot", name="flyer", set=dict(profile=dict(type="TEXT"))),
    dict(table="crew_state", name="crew", rename=[["crew_id", "id"], ["wins", "won"]]),
    dict(table="crew_state", storage="catalog"),
    dict(table="crew_state", set=dict(level=dict(min="2"))),
    dict(table="progress", keys=["mission_id", "pilot_id"]),
    dict(table="progress", rename=[["mission_id", "quest"], ["stars", "points"]], name="results"),
    dict(table="progress", set=dict(stars=dict(type="TEXT"))),
    dict(table="audit_log", storage="catalog", drop=["payload"]),
    dict(table="audit_log", set=dict(event_id=dict(type="TEXT"))),
    dict(table="audit_log", set=dict(action=dict(type="INTEGER"))),
    dict(copy="region", name="region_copy", rows=True, add=["extra"], set=dict(extra=dict(dft="x"), weather=dict(type="TEXT"))),
    dict(copy="progress", name="old_progress", drop=["state"], storage="catalog", rows=True),
    dict(copy="mission", name="mission_empty"),
    dict(name="voyage", storage="world", add=["pilot_id", "mission_id", "done", "photo"], keys=["mission_id", "pilot_id"], links=[dict(columns=["pilot_id", "mission_id"], table="progress", target=["pilot_id", "mission_id"])],
         set=dict(done=dict(type="BOOLEAN", dft="1", required=True), photo=dict(type="BLOB", dft="00fF"), mission_id=dict(ref="mission.id"))),
    *(dict(name=name, storage="catalog") for name in ("", "Voyage", "sqlite_x", "mission", "mission_board", "pilot_scores", "con")),
    dict(name="a", add=[""]), dict(name="a", add=["id"]), dict(name="a", add=["B"]), dict(name="a", keys=[]), dict(name="a", set=dict(id=dict(type="JSON"))),
    *(dict(name="a", add=["n"], set=dict(n=dict(type=kind, **facts))) for kind, facts in [
        ("INTEGER", dict(dft="x")), ("INTEGER", dict(dft="")), ("INTEGER", dict(dft="05")), ("INTEGER", dict(dft="9223372036854775808")), ("INTEGER", dict(dft="9223372036854775807", max="9223372036854775807")),
        ("INTEGER", dict(min="low")), ("INTEGER", dict(max="1.5")), ("INTEGER", dict(min="5", max="1")), ("INTEGER", dict(choices=["1", "x"])), ("INTEGER", dict(dft="3", min="5")),
        ("INTEGER", dict(dft="3", choices=["1", "2"])), ("REAL", dict(dft="1,5")), ("REAL", dict(dft="1e999")), ("REAL", dict(dft="9007199254740993.0")), ("REAL", dict(dft="9", max="5")), ("REAL", dict(dft=".5", min="-1")),
        ("BLOB", dict(dft="0")), ("JSON", dict(dft="{x")), ("JSON", dict(dft='{"a":[1,2.50]}')), ("TEXT", dict(choices=["a", "a"])), ("TEXT", dict(dft="c", choices=["a", "b"])), ("BOOLEAN", dict(dft="0", unique=True))]),
]


def shown(column):
    return "JSON" if column.get("json") else column["type"]


def request(call, case):
    """What FTableDesigner::Request builds from the same input."""
    source, copy = case.get("table", ""), case.get("copy", "")
    info = call("schema_info", table=source or copy)
    design = deepcopy(info["design"])
    if not (source or copy):
        design["columns"], design["keys"] = [dict(name="id", type="TEXT")], ["id"]
    fields, links = [dict(c, origin=c["name"] if source or copy else "") for c in design["columns"]], []
    refs = {r["columns"][0]: r for r in design["references"]}
    dropped = [f["origin"] for f in fields if f["name"] in case.get("drop", [])]
    fields = [f for f in fields if f["name"] not in case.get("drop", [])]
    for old, new in case.get("rename", []):
        next(f for f in fields if f["origin"] == old)["name"] = new
    fields += [dict(name=n, type="TEXT", origin="") for n in case.get("add", [])]
    keys = case.get("keys")
    if keys is None:
        keys = [f["name"] for k in design["keys"] for f in fields if (f["origin"] or f["name"]) == k]
    new_refs, convert = {}, []
    for f in fields:
        facts = dict(case.get("set", {}).get(f["name"], {}))
        kind = facts.pop("type", None)
        if kind:
            if f["origin"] and shown(f) != kind:
                convert.append(f["name"])
            for fact in ("default", "min", "max", "choices", "json"):
                f.pop(fact, None)
            f["type"] = kind
            refs.pop(f["origin"], None)
        if f["name"] in keys and f["origin"] not in design["keys"]:
            f.pop("not_null", None)
            f.pop("default", None)
        elif f["name"] not in keys and (f["origin"] or f["name"]) in design["keys"]:
            f["not_null"] = True
        for fact, value in facts.items():
            if fact == "dft":
                f["default"] = dict(type=CELLS.get(f["type"], "text"), value=value)
            elif fact == "ref":
                new_refs[f["name"]] = dict(columns=[f["name"]], table=value.split(".")[0], target=[value.split(".")[1]])
            else:
                f["not_null" if fact == "required" else fact] = value
    if case.get("order"):
        fields.sort(key=lambda f: case["order"].index(f["name"]))
    by_origin = {f["origin"]: f["name"] for f in fields if f["origin"]}
    kept = [dict(refs[o], columns=[by_origin[o]]) for r in design["references"] for o in r["columns"] if o in refs and o in by_origin and by_origin[o] not in new_refs]
    design.update(table=case.get("name", source), columns=[{k: v for k, v in f.items() if k != "origin"} for f in fields], keys=keys,
                  references=kept + case.get("links", []) + [new_refs[f["name"]] for f in fields if f["name"] in new_refs])
    result = dict(design=design, source=source, storage=case.get("storage", info["storage"] if source or copy else "world"), drops=dropped, convert=convert,
                  renames={f["name"]: f["origin"] for f in fields if f["origin"] and f["origin"] != f["name"]})
    if copy:
        result.update(copy=copy, with_rows=case.get("rows", False))
    return result


@unittest.skipIf(SKIP, SKIP)
class Designer(Folder):
    maxDiff = None

    def sample(self):
        """The sample with conditions on a table, which only an imported project has, choices that no line can hold, and a visual query of three tables."""
        root = shutil.copytree(SAMPLE, self.root / "sample")
        call = lambda action, **req: execute(action, root, self.root / "sample_work", req)
        call("init")
        design = call("schema_info", table="region")["design"]
        design["columns"].append(dict(name="mood", type="TEXT", not_null=True, default=cell(""), choices=["", "calm", '"so"', "two\nlines", " x "]))
        design.update(checks=["length(name) > 0", "id <> 'name' OR \"weather\" <> name"])
        call("schema_apply", design=design, expected_revision=call("schema_preview", design=design)["revision"])
        revision = call("visual_compile", design=CHAIN)["revision"]
        call("visual_save", design=CHAIN, expected_revision=revision, visual_revision=revision)
        call("sync", expected_revision=call("preview")["revision"])
        return root

    def tools(self, number, case):
        root = self.root / str(number)
        shutil.copytree(self.root / "sample", root / "src")
        call = lambda action, **req: execute(action, root / "src", root / "work", req)
        call("init")
        try:
            sent = request(call, case)
            plan = call("schema_preview", **sent)
            call("schema_apply", expected_revision=plan["revision"], **sent)
        except Exception as exc:
            return dict(error=str(exc))
        call("sync", expected_revision=call("preview")["revision"])
        return dict(report=plan["report"], risks=plan["risks"], files=read_tree(root / "src"))

    def test_every_change_ends_the_same_way(self):
        got = self.page([{"eval": PAGE % json.dumps(CASES), "wait": 100}], "--project", self.sample())[0]
        self.assertNotIn("error", got)
        self.assertEqual(len(CASES), len(got["value"]))
        refused = 0
        for number, (case, page) in enumerate(zip(CASES, got["value"])):
            with self.subTest(case=case):
                tools = self.tools(number, case)
                refused += "error" in tools
                for part in ("error", "report", "risks"):
                    self.assertEqual(tools.get(part), page.get(part))
                files, other = tools.get("files", {}), page.get("files", {})
                self.assertEqual(sorted(files), sorted(other))
                for path in files:
                    self.assertEqual(files[path], other[path], path)
        self.assertGreater(refused, 30)

    def test_the_workflow_publishes_the_same_bytes(self):
        """steps/schema.json: create, change, rename, duplicate, drop, undo everything, redo, publish."""
        result = self.page(HERE / "steps/schema.json", "--project", SAMPLE, "--files", self.root / "files")
        self.assertRegex(result[-1]["message"], r"^Published \d+ files\.$")
        shutil.copytree(SAMPLE, self.root / "src")
        call = lambda action, **req: execute(action, self.root / "src", self.root / "work", req)

        def change(table, edit, **request):
            design = deepcopy(call("schema_info", table=table)["design"])
            edit(design)
            request.setdefault("source", table)
            plan = call("schema_preview", design=design, **request)
            call("schema_apply", design=design, expected_revision=plan["revision"], **request)

        def voyage(d):
            column = lambda name, type="TEXT", **facts: dict(name=name, type=type, **facts)
            d.update(table="voyage", keys=["mission_id", "pilot_id"], columns=[
                column("pilot_id"), column("mission_id"), column("done", "BOOLEAN", not_null=True, default=cell(0)),
                column("rank", not_null=True, default=cell("B"), choices=["A", "B", "Pilot's own", ""]), column("log", "JSON", default=cell("{}")),
                column("stars", "INTEGER", indexed=True, min="0", max="3")],
                references=[dict(columns=["pilot_id"], table="pilot", target=["id"]), dict(columns=["mission_id"], table="mission", target=["id"])])

        def points(d):
            d["columns"][2]["name"] = "points"
            d["columns"].pop(3)
        call("init")
        change("", voyage, storage="world")
        call("row_apply", table="voyage", op="insert", values=dict(pilot_id=cell("ada"), mission_id=cell("beacon"), done=cell(1), rank=cell("Pilot's own"), log=cell('{"lap":[1,2.50]}')))
        call("row_apply", table="voyage", op="insert", values=dict(pilot_id=cell("bo"), mission_id=cell("array"), stars=cell(3)))
        change("mission", lambda d: d["columns"].append(dict(name="priority", type="INTEGER", not_null=True, default=cell(3))))
        change("mission", lambda d: d["columns"][3].update(name="credits"), renames=dict(credits="reward"))
        change("progress", points, renames=dict(points="stars"), drops=["state"])
        change("region", lambda d: d.update(table="region_copy"), source="", copy="region", with_rows=True)
        call("table_drop", table="region_copy")
        change("crew_state", lambda d: d.update(table="crew"))
        for _ in range(9):
            call("undo")
        self.assertEqual(call("overview")["changes"]["total"], 0)
        for _ in range(9):
            call("redo")
        call("sync", expected_revision=call("preview")["revision"])
        self.assertEqual(read_tree(self.root / "src"), read_tree(self.root / "files"))


if __name__ == "__main__":
    unittest.main()
