"""A reproducible, editable catalog and world for a newly enabled project."""
from esql_publish import patiently, private_folder, write_new
from esql_source import compile_tree, encoded, file_id, manifest, read_tree, require


def setup_project(source, profile, durable, preview):
    file_id(profile)
    require(source.name == profile and source.parent.name == "Database" and source.resolve() == source,
            "Expected Database/<profile> under the project")
    require(type(durable) is bool and type(preview) is bool, "Invalid SQL starter options")
    storage = "durable" if durable else "memory"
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
    existing = source.exists()
    if existing:
        require((source / "profile.json").is_file() and read_tree(source) == files,
                f"Preserving existing directory {source}. Choose another profile ID")
    elif not preview:
        source.parent.mkdir(parents=True, exist_ok=True)
        with private_folder(dir=source.parent, prefix=".sql-setup-") as temp:
            candidate = temp / profile
            for rel, text in files.items():
                path = candidate / rel
                path.parent.mkdir(parents=True, exist_ok=True)
                write_new(path, text.encode())
            require(read_tree(candidate) == files and not source.exists(), "SQL starter directory changed")
            patiently(candidate.rename, source)
    return dict(files=sorted(files), source_revision=manifest(files)["revision"], existing=existing)
