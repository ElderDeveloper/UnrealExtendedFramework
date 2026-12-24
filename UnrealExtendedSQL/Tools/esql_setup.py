"""A reproducible, editable catalog and world for a newly enabled project."""
import json

from esql_publish import patiently, private_folder, write_new
from esql_source import compile_tree, encoded, file_id, manifest, read_tree, require


def create_folder(source, files, preview):
    """Write a complete project folder or nothing. An identical one is kept, and any other one is left alone."""
    if source.exists():
        require((source / "profile.json").is_file() and read_tree(source) == files,
                f"Preserving existing directory {source}. Choose another profile ID")
        return True
    if not preview:
        source.parent.mkdir(parents=True, exist_ok=True)
        with private_folder(dir=source.parent, prefix=".sql-setup-") as temp:
            candidate = temp / source.name
            for rel, text in files.items():
                path = candidate / rel
                path.parent.mkdir(parents=True, exist_ok=True)
                write_new(path, text.encode())
            require(read_tree(candidate) == files and not source.exists(), "SQL starter directory changed")
            patiently(candidate.rename, source)
    return False


def first_table(table):
    """The smallest table that the designer can go on with."""
    from esql_schema import generated
    file_id(table)
    return {f"schema/{table}.generated.sql": generated(dict(table=table, columns=[dict(name="id", type="TEXT")], keys=["id"], references=[])),
            f"columns/{table}.json": encoded(dict(table=table, columns={})).decode()}


def setup_project(source, profile, durable, preview, table=None):
    """The starter with its counter and its two operations, or one empty table of the given name."""
    file_id(profile)
    require(source.name == profile and source.parent.name == "Database" and source.resolve() == source,
            "Expected Database/<profile> under the project")
    require(type(durable) is bool and type(preview) is bool, "Invalid SQL starter options")
    storage = "durable" if durable else "memory"
    if table:
        project = dict(format=1, id=profile, databases=dict(
            catalog=dict(storage="image", tables=[table]), world=dict(storage=storage, tables=[], attach=["catalog"])))
        files = {"profile.json": json.dumps(project, ensure_ascii=False, indent=2) + "\n", **first_table(table)}
        compile_tree(files)
        return dict(files=sorted(files), source_revision=manifest(files)["revision"], existing=create_folder(source, files, preview))
    project = dict(
        format=1, id=profile, databases=dict(
            catalog=dict(storage="image", tables=["entry"]),
            world=dict(storage=storage, tables=["counter"], attach=["catalog"])),
        resident=[dict(table="catalog.entry"), dict(table="world.counter")])
    lookup = dict(id="read_counter", version=1, mode="read", cardinality="optional",
                  parameters=[dict(id="entry_id", name="id", type="text")],
                  columns=[dict(id="entry_label", alias="label", type="text"),
                           dict(id="current_value", alias="value", type="int64")])
    increment = dict(id="increment_counter", version=1, mode="write", cardinality="one",
                     expect_rows=[1], refused_as=["unknown_entry"],
                     parameters=lookup["parameters"], columns=[dict(id="new_value", alias="value", type="int64")])
    files = {
        "profile.json": encoded(project).decode(),
        "schema/entry.sql": "CREATE TABLE entry(id TEXT PRIMARY KEY NOT NULL,label TEXT NOT NULL) STRICT;\n",
        "schema/counter.sql": "CREATE TABLE counter(id TEXT PRIMARY KEY NOT NULL,value INTEGER NOT NULL) STRICT;\n",
        "rows/entry.rows.sql": "INSERT INTO entry(id,label) VALUES('example','Example');\n",
        "seeds/world.sql": "INSERT INTO counter(id,value) VALUES('example',0) ON CONFLICT(id) DO NOTHING;\n",
        "queries/read_counter.sql": ("SELECT e.label,c.value FROM counter c JOIN catalog.entry e ON e.id=c.id "
                                     "WHERE c.id=:id;\n"),
        "queries/read_counter.contract.json": encoded(lookup).decode(),
        "commands/increment_counter.sql": "UPDATE counter SET value=value+1 WHERE id=:id RETURNING value;\n",
        "commands/increment_counter.contract.json": encoded(increment).decode(),
    }
    compile_tree(files)
    existing = create_folder(source, files, preview)
    return dict(files=sorted(files), source_revision=manifest(files)["revision"], existing=existing)
