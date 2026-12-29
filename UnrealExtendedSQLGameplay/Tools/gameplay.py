"""Build and check a standalone Extended SQL source profile for selected gameplay features."""
import argparse
from contextlib import closing
from hashlib import sha256
import json
from pathlib import Path
import re
import sqlite3
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / "UnrealExtendedSQL" / "Tools"))
from esql_source import cell, compile_tree, literal, name, parse, quote, read_tree, require
from operations import operations as declared_operations

# The editor entry describes the module of the Unreal Editor. It cannot enter runtime closure.
NUMBERS = {"items": 1, "attributes": 2, "effects": 3, "dialogue": 4, "quests": 5, "loot": 6,
           "rules": 7, "editor": 8, "progression": 9, "dynamic_actions": 10, "director": 11,
           "interactions": 12, "scenarios": 13, "simulation": 14}


# Raise it together with ESG::CheckCatalog when operations change their meaning.
CATALOG = 4


def encode(obj):
    return json.dumps(obj, indent=2, sort_keys=True) + "\n"


def queries():
    """Indexed authority reads. Only the plan executor can mutate these records."""
    specs = {}

    def declare(key, sql, inputs, outputs, cardinality="optional"):
        def pin(field, side):
            label, kind = field.split(":")
            return dict(id=("in_" if side == "name" else "out_") + label, type=kind, **{side: label})

        contract = dict(id=key, version=1, mode="read", runs_on="server", cardinality=cardinality,
                        parameters=[pin(f, "name") for f in inputs.split()],
                        columns=[pin(f, "alias") for f in outputs.split()],
                        budget={"class": "interaction", "max_rows": 64 if cardinality == "many" else 1,
                                "max_steps": 8000})
        specs[key] = (sql + ";\n", contract)

    declare("rule_scope_read", "SELECT revision,clock_ms FROM rule_scope WHERE scope=:scope",
            "scope:text", "revision:int64 clock_ms:int64")
    declare("rule_fact_value", "SELECT amount FROM rule_fact WHERE scope=:scope AND owner=:owner AND fact=:fact",
            "scope:text owner:text fact:text", "amount:int64")
    declare("rule_entity_read", "SELECT body FROM rule_record WHERE scope=:scope AND module=:module "
            "AND family=:family AND entity=:entity", "scope:text module:text family:text entity:text", "body:text")
    declare("rule_receipt_read", "SELECT outcome FROM rule_receipt WHERE scope=:scope AND issuer=:issuer AND request=:request",
            "scope:text issuer:text request:text", "outcome:text")
    declare("rule_history_range", "SELECT coalesce(json_extract(body,'$.trimmed'),0) AS trimmed,"
            "coalesce(json_extract(body,'$.seq'),0) AS latest FROM rule_state WHERE scope=:scope AND module='rules'",
            "scope:text", "trimmed:int64 latest:int64")
    declare("rule_events_after", "SELECT seq,event,clock_ms,payload FROM rule_event "
            "WHERE scope=:scope AND seq>:after AND seq<=:through ORDER BY seq LIMIT 64",
            "scope:text after:int64 through:int64", "seq:int64 event:text clock_ms:int64 payload:text", "many")
    declare("attribute_owner_read", "SELECT generation,changes,body FROM attribute_owner "
            "WHERE scope=:scope AND owner=:owner",
            "scope:text owner:text", "generation:int64 changes:int64 body:text")
    declare("attribute_value_read", "SELECT changes,amount,rounded,units,share,body FROM attribute_value "
            "WHERE scope=:scope AND owner=:owner AND field=:field",
            "scope:text owner:text field:text",
            "changes:int64 amount:double rounded:double units:int64? share:double? body:text")
    declare("attribute_source_read", "SELECT sequence,body FROM attribute_source "
            "WHERE scope=:scope AND owner=:owner AND provider=:provider AND source=:source",
            "scope:text owner:text provider:text source:text", "sequence:int64 body:text")
    return specs


def manifests():
    registry = {"editor": dict(id="editor", number=8, runtime=False, version=1, status="editor_only",
                               module="ExtendedSQLGameplayEditor")}
    declared, events = declared_operations()
    actions = {}
    for mod in json.loads((ROOT / "UnrealExtendedSQLGameplay.uplugin").read_text())["Modules"]:
        module = mod["Name"]
        if mod["Type"] == "Editor":
            require(module == registry["editor"]["module"], f"Unknown editor module {module}")
            continue
        feature = name(re.sub(r"(?<!^)([A-Z])", r"_\1", module.removeprefix("ExtendedSQL")).lower())
        require(feature not in registry, f"Duplicate feature {feature}")
        verbs, signals = [], set()
        for path in sorted((ROOT / "Source" / module / "Private").glob("*.cpp")):
            if path.name.endswith("Tests.cpp"):
                continue
            code = path.read_text(encoding="utf-8")
            for owner, action in re.findall(r'FESGContext::Register\(TEXT\("(\w+)"\),\s*TEXT\("(\w+)"\)', code):
                require(name(owner) == feature, f"{path.name} registers {action} for {owner}")
                require(name(action) not in actions, f"{action} already owned by {actions.get(action)}")
                actions[action] = owner
                verbs.append(action)
            signals.update(re.findall(r'\.Emit(?:Owned)?\(TEXT\("(\w+)"\)', code))
        require(verbs, f"Missing providers for {module}")
        deps = [] if feature == "rules" else ["rules"]
        if feature == "effects":
            deps.append("attributes")
        registry[feature] = dict(id=feature, number=NUMBERS[feature], runtime=True, module=module,
            version=CATALOG, catalog_version=CATALOG, depends_on=deps, operations=sorted(verbs),
            literal_events=sorted(signals), events=sorted(e for e, spec in events.items() if spec["feature"] == feature),
            views=sorted(v for v in verbs if declared[v]["view"]),
            declarations={v: {k: declared[v][k] for k in ("live", "open", "arguments", "answer")}
                          for v in sorted(verbs) if declared[v]["declared"]},
            state=dict(table="rule_record", key=feature, header="rule_state", writer=module, clock="world_ms",
                       durability="transaction", visibility="host", export="deny", schema=3,
                       recovery="reopen", migration="split_records_v2", downgrade="refuse"),
            limits=dict(depth=16, events_per_plan=256, calls_per_plan=256))
        if tables := content_tables(module):
            registry[feature]["content_tables"] = tables
        if subjects := {e: spec["subject"] for e, spec in sorted(events.items()) if spec["feature"] == feature and spec["subject"]}:
            registry[feature]["event_subjects"] = subjects
        if fields := {e: spec["fields"] for e, spec in sorted(events.items()) if spec["feature"] == feature and spec["fields"]}:
            registry[feature]["event_fields"] = fields
    questions = {q for q, spec in declared.items() if spec["question"]} | {"rule_fact"}
    for feature in registry.values():
        if feature["runtime"]:
            feature["questions"] = sorted(questions.intersection(feature["operations"]))
            feature["authority"] = "server"
    registry["rules"]["queries"] = sorted(queries())
    registry["rules"]["world_tables"] = sorted(schema())
    registry["rules"]["catalog_tables"] = ["rule_feature"]
    registry["rules"]["state"]["additional_relations"] = {
        "rule_scope": ["scope"], "rule_receipt": ["scope", "issuer", "request"],
        "rule_fact": ["scope", "owner", "fact"], "rule_event": ["scope", "seq"],
        "sql_attachment_index": ["attachment_key"], "sql_attachment_data": ["attachment_key"]}
    registry["attributes"]["state"].update(table="attribute_owner", key=["scope", "owner"],
                                            migration="attribute_rows_v4", other_records="rule_record")
    registry["rules"]["state"]["additional_relations"].update({
        "attribute_owner": ["scope", "owner"], "attribute_value": ["scope", "owner", "field"],
        "attribute_source": ["scope", "owner", "provider", "source"]})
    registry["rules"]["world_release"] = 4
    require(set(registry) == set(NUMBERS), "Module map differs from descriptor")
    return registry


def content_tables(module):
    """The tables of the Gameplay editor that the reader of a module names."""
    found = set()
    for path in sorted((ROOT / "Source" / module / "Private").glob("*Content.cpp")):
        code = path.read_text(encoding="utf-8")
        for block in re.findall(r'\.Tables = ((?:\s*TEXT\("[^"]*"\))+);', code):
            found.update(re.findall(r"(\w+)\(", "".join(re.findall(r'TEXT\("([^"]*)"\)', block))))
    return sorted(found)


def ordered(features, registry):
    visiting, done = set(), []

    def visit(key):
        require(key in registry and registry[key]["runtime"], f"Unknown runtime feature {key}")
        require(key not in visiting, f"Dependency cycle through {key}")
        if key in done:
            return
        visiting.add(key)
        for dep in registry[key]["depends_on"]:
            visit(dep)
        visiting.remove(key)
        done.append(key)

    visit("rules")
    for feature in sorted(set(features)):
        visit(feature)
    # A checked installation names every dependency. Generate the same order
    # when the caller leaves one implicit, even across independent modules.
    closure = sorted(done)
    done.clear()
    visit("rules")
    for feature in closure:
        visit(feature)
    return done


def ddl(source, signature, expected):
    code = source.read_text(encoding="utf-8")
    block = code.split(signature, 1)[1].split("}", 1)[0]
    text = "".join(re.findall(r'TEXT\("([^"]+)"\)', block))
    tables = {name(s.split("(")[0].split()[2]): s+";\n" for s in text.split(";") if s}
    require(set(tables) == expected, f"Unexpected tables in {signature}")
    return tables


def record_schema():
    return ddl(ROOT / "Source/ExtendedSQLRules/Private/ESGPlan.cpp", "FString Storage::RecordSchema()",
               {"rule_scope", "rule_state", "rule_receipt", "rule_fact", "rule_event", "rule_record"})


def attachment_schema():
    attachments = ROOT.parent / "UnrealExtendedSQL/Source/ExtendedSQLNet/Private/ESQLAttachmentStore.cpp"
    return {**record_schema(), **ddl(attachments, "FString FESQLAttachmentStore::Schema()",
                                      {"sql_attachment_index", "sql_attachment_data"})}


def schema():
    return {**attachment_schema(), **ddl(ROOT / "Source/ExtendedSQLRules/Private/ESGReleases.cpp",
            "FString ESG::Storage::AttributeSchema()", {"attribute_owner", "attribute_value", "attribute_source"})}


def session_limits():
    """The budgets of ESG::SetSessionLimits, which the sandbox and the tests use."""
    code = (ROOT / "Source/ExtendedSQLRules/Private/ESGPlan.cpp").read_text(encoding="utf-8")
    block = code.split("void SetSessionLimits(", 1)[1].split("\n\t}", 1)[0]
    constants = dict(re.findall(r"constexpr int32 (\w+) = (\d+);", code))
    limits = dict(re.findall(r"Limits\.(\w+) = (\w+);", block))
    names = dict(MaxStatements="max_statements", MaxRows="max_rows", MaxReadSteps="read_steps",
                 MaxCommandSteps="command_steps", ReadTimeoutMs="read_timeout_ms")
    require(limits.keys() == names.keys(), "Unexpected limits of a session")
    return {names[k]: int(constants.get(v, v)) for k, v in sorted(limits.items())}


def definitions(database, features, also=()):
    """The definitions of a file of the Gameplay editor as sources of the catalog, exactly as they lie there. Only the
    tables come along that the readers of these features name, and those of a project in "also". The desk, the test
    worlds and the saves of the editor stay behind."""
    database = Path(database).resolve()
    require(database.is_file(), f"Missing content file {database}")
    registry = manifests()
    wanted = {t for k in ordered(features, registry) for t in registry[k].get("content_tables", [])}
    files = {}
    with closing(sqlite3.connect(database.as_uri() + "?mode=ro", uri=True)) as db:
        known = dict(db.execute("SELECT name,sql FROM sqlite_master WHERE type='table' AND sql IS NOT NULL"))
        missing = sorted(set(also) - known.keys())
        require(not missing, f"{database.name} has no table {', '.join(missing)}")
        for table in sorted((wanted | set(also)) & known.keys()):
            files[f"schema/{name(table)}.sql"] = known[table].replace("\r\n", "\n").strip() + ";\n"
            rows = db.execute(f"SELECT * FROM {quote(table)}")
            columns = ",".join(quote(c[0]) for c in rows.description)
            lines = sorted(f"INSERT INTO {quote(table)}({columns}) VALUES({','.join(literal(cell(v)) for v in row)});\n" for row in rows)
            if lines:
                files[f"rows/{table}.rows.sql"] = "".join(lines)
    require(any(p.startswith("rows/") for p in files), f"{database.name} holds nothing that these features read")
    return files


def content_of(files):
    """The part of an installed profile that came from a file of the editor."""
    tables = set(json.loads(files["profile.json"])["databases"]["catalog"]["tables"]) - {"rule_feature"}
    return {p: files[p] for t in sorted(tables) for p in (f"schema/{name(t)}.sql", f"rows/{t}.rows.sql") if p in files}


def compose(features, identity="gameplay", content=None):
    registry = manifests()
    keys = ordered(features, registry)
    tables = schema()
    content = content or {}
    defined = sorted(p[len("schema/"):-len(".sql")] for p in content if p.startswith("schema/"))
    require(not set(defined) & (tables.keys() | {"rule_feature"}), "A content table has the name of a world table")
    profile = dict(id=name(identity), format=1, databases={
        "catalog": {"storage": "image", "tables": ["rule_feature", *defined]},
        "world": {"storage": "durable", "tables": sorted(tables), "attach": ["catalog"]}},
        tracked=["world.rule_scope"], resident=[{"table": "catalog.rule_feature"}], budgets=session_limits())
    files = {"profile.json": encode(profile),
             "schema/rule_feature.sql": "CREATE TABLE rule_feature(id TEXT PRIMARY KEY, version INTEGER NOT NULL, operations TEXT NOT NULL) STRICT, WITHOUT ROWID;\n",
             "rows/rule_feature.rows.sql": "".join(
                 f"INSERT INTO rule_feature VALUES('{k}',{registry[k]['catalog_version']},'{','.join(registry[k]['operations'])}');\n"
                 for k in keys)}
    files.update({f"schema/{k}.sql": v for k, v in tables.items()})
    files.update(content)
    for key, (sql, contract) in queries().items():
        files[f"queries/{key}.sql"] = sql
        files[f"queries/{key}.contract.json"] = encode(contract)
    files.update({f"features/{k}/feature.json": encode(registry[k]) for k in keys})
    files["features/DefaultGame.ini"] = "[ExtendedSQLGameplay]\n" + "".join(f"+Features={k}\n" for k in keys if k != "rules")
    files["features/lock.json"] = encode({p: sha256(data.encode()).hexdigest() for p, data in files.items()})
    return files


def installed(path):
    """Read generated inputs without trusting paths inside a lock file."""
    path = path.resolve()
    files = read_tree(path)
    features = path / "features"
    require(features.resolve() == features and features.is_dir(), "Missing gameplay features")
    keys = sorted(name(p.name) for p in features.iterdir() if p.is_dir())
    for rel in ["features/DefaultGame.ini", "features/lock.json",
                *(f"features/{k}/feature.json" for k in keys)]:
        file = path / rel
        require(file.resolve() == file and file.is_file(), f"Missing gameplay source {rel}")
        files[rel] = file.read_text(encoding="utf-8")
    locked = json.loads(files["features/lock.json"])
    require(isinstance(locked, dict) and set(locked) == set(files) - {"features/lock.json"},
            "Gameplay source inventory differs from lock")
    for rel, checksum in locked.items():
        require(sha256(files[rel].encode()).hexdigest() == checksum, f"Changed gameplay source {rel}")
    return files, keys


def check(path):
    files, keys = installed(path)
    expected = compose(keys, json.loads(files["profile.json"])["id"], content_of(files))
    require(expected.keys() == files.keys(), "Incompatible gameplay file inventory")
    for rel, content in expected.items():
        require(files[rel] == content, f"Incompatible gameplay source {rel}")
    compile_tree({k: v for k, v in files.items() if not k.startswith("features/")})
    return len(keys)


def world_release(files):
    """Identify the exact installed world DDL, including newlines. Never infer from a feature number."""
    profile = json.loads(files["profile.json"])
    tables = profile["databases"]["world"]["tables"]
    require(isinstance(tables, list) and all(isinstance(key, str) for key in tables), "Invalid world table list")
    parts = [files.get(f"schema/{name(key)}.sql") for key in sorted(tables)]
    require(all(parts), "Missing installed world schema")
    installed_ddl = "".join(parts)
    source = (ROOT / "Source/ExtendedSQLRules/Private/ESGReleases.cpp").read_text(encoding="utf-8")
    frozen = source.split("First.Schema =", 1)[1].split("FESQLRelease Split", 1)[0]
    original = "".join(json.loads(s) for s in re.findall(r'TEXT\(("[^"]+")\)', frozen))
    if installed_ddl == original:
        return 1
    for version, current in ((2, record_schema()), (3, attachment_schema()), (4, schema())):
        if installed_ddl == "".join(current[key] for key in sorted(current)):
            return version
    return None


def review(existing, candidate):
    """Compare a locked installation to a separately prepared, current-runtime candidate."""
    before, old = installed(existing)
    check(candidate)
    after, new = installed(candidate)
    identity = json.loads(before["profile.json"])["id"]
    require(identity == json.loads(after["profile.json"])["id"], "Different profile IDs")
    changes = {}
    for key in sorted(set(old) | set(new)):
        rel = f"features/{key}/feature.json"
        if before.get(rel) == after.get(rel):
            continue
        a = json.loads(before.get(rel, "{}"))
        b = json.loads(after.get(rel, "{}"))
        changes[key] = dict(previous=a.get("version"), proposed=b.get("version"),
                            removed_operations=sorted(set(a.get("operations", [])) - set(b.get("operations", []))),
                            added_operations=sorted(set(b.get("operations", [])) - set(a.get("operations", []))))
    diff = sorted(k for k in set(before) | set(after) if before.get(k) != after.get(k))
    # New definitions reach a save by themselves when it opens. They are no migration.
    had, has = content_of(before), content_of(after)
    content = {}
    for table in sorted({Path(p).name.split(".")[0] for p in had.keys() | has.keys()}):
        old_rows, new_rows = (set(c.get(f"rows/{table}.rows.sql", "").splitlines()) for c in (had, has))
        if old_rows != new_rows or had.get(f"schema/{table}.sql") != has.get(f"schema/{table}.sql"):
            content[table] = dict(rows_before=len(old_rows - new_rows), rows_after=len(new_rows - old_rows))
    previous, proposed = world_release(before), world_release(after)
    require(proposed == 4, "Unknown target gameplay world schema")
    plan = dict(previous=previous, proposed=proposed, removed_features=sorted(set(old)-set(new)))
    if previous in (1, 2, 3):
        migrations = ["0002_split_records.sql", "0003_attachments.sql", "0004_attribute_rows.sql"][previous-1:]
        plan.update(mode="upgrade_to_fresh_slot", migration=migrations[0], migrations=migrations,
                    steps=["drain_and_close", "stage_matching_catalog", "upgrade_gameplay_world",
                           "open_candidate_without_creation", "verify_project_records", "retain_source_for_rollback"])
    elif previous is None:
        plan.update(mode="project_migration_required")
    else:
        plan.update(mode="same_world_schema")
    return dict(profile=identity, modules=changes, changed_files=diff, content=content,
                world=plan, review_save_migration=bool(previous != proposed or set(old) - set(new) or
                    any(p.startswith("schema/") and p not in had and p not in has for p in diff) or set(old).intersection(changes)))


def create(path, features, identity, content=None):
    files = compose(features, identity, content)
    path = path.resolve()
    require(not path.exists(), f"Choose a fresh destination. Existing profile left intact at {path}")
    with TemporaryDirectory(dir=path.parent) as scratch:
        draft = Path(scratch) / "draft"
        for rel, body in files.items():
            target = draft / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(body, encoding="utf-8", newline="\n")
        count = check(draft)
        draft.rename(path)
    return count


def stage(content, features, identity, *, plans=None, source_file=None, also=()):
    """Publish the selected version through Extended SQL's generated catalog workflow. source_file is a file of the
    Gameplay editor whose definitions go along."""
    from esql_source import manifest
    from esql_studio import stage_catalog
    with TemporaryDirectory() as tmp:
        source = Path(tmp).resolve() / "source"
        create(source, features, identity, definitions(source_file, features, also) if source_file else None)
        coverage = audit(source, plans) if plans is not None else None
        result = stage_catalog(source, content, manifest(read_tree(source))["revision"])
        if coverage is not None:
            result["audit"] = coverage
        return result


def audit(path, document):
    """Use only the declared operations of a checked source installation."""
    from plancheck import audit as check_plans
    check(path)
    _, keys = installed(path)
    return check_plans(document, manifests(), keys)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("operation", choices=["create", "check", "manifests", "review", "stage", "audit"])
    parser.add_argument("destination", type=Path)
    parser.add_argument("features", nargs="*")
    parser.add_argument("--id", default="gameplay")
    parser.add_argument("--plans", type=Path, help="Audit host plans before staging a generated catalog")
    parser.add_argument("--content", type=Path, help="A database of the Gameplay editor. Its definitions go into the catalog")
    parser.add_argument("--table", action="append", default=[], help="A table of your own in that database, for a reader of the project")
    a = parser.parse_args()
    if a.plans and a.operation != "stage":
        parser.error("--plans is only valid for stage")
    if a.content and a.operation not in ("stage", "create"):
        parser.error("--content is only valid for stage and create")
    if a.table and not a.content:
        parser.error("--table needs --content")
    if a.operation == "audit":
        if len(a.features) != 1:
            parser.error("audit requires a checked profile and one JSON plan document")
        try:
            print(encode(audit(a.destination, parse(Path(a.features[0]).read_bytes()))), end="")
        except (OSError, ValueError) as error:
            parser.error(str(error))
    elif a.operation == "stage":
        try:
            plans = parse(a.plans.read_bytes()) if a.plans else None
            require(not a.plans or isinstance(plans, dict), "Expected a plan document")
            print(encode(stage(a.destination, a.features, a.id, plans=plans, source_file=a.content, also=a.table)), end="")
        except (OSError, ValueError, sqlite3.Error) as error:
            parser.error(str(error))
    elif a.operation == "review":
        if len(a.features) != 1:
            parser.error("review requires the existing profile and a new candidate directory")
        print(encode(review(a.destination, Path(a.features[0]))), end="")
    elif a.operation == "manifests":
        a.destination.mkdir(exist_ok=True)
        for key, value in manifests().items():
            (a.destination / (key+".json")).write_text(encode(value), encoding="utf-8", newline="\n")
    elif a.operation == "check":
        print(check(a.destination), "runtime features verified")
    else:
        try:
            print(create(a.destination, a.features, a.id, definitions(a.content, a.features, a.table) if a.content else None), "runtime features verified")
        except (OSError, ValueError, sqlite3.Error) as error:
            parser.error(str(error))
