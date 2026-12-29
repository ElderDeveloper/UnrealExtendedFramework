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
    """Create an empty catalog table and a world with the requested persistence."""
    file_id(profile)
    require(source.name == profile and source.parent.name == "Database" and source.resolve() == source,
            "Expected Database/<profile> under the project")
    require(type(durable) is bool and type(preview) is bool, "Invalid SQL starter options")
    storage = "durable" if durable else "memory"
    table = table or "entry"
    project = dict(format=1, id=profile, databases=dict(
        catalog=dict(storage="image", tables=[table]), world=dict(storage=storage, tables=[], attach=["catalog"])))
    files = {"profile.json": json.dumps(project, ensure_ascii=False, indent=2) + "\n", **first_table(table)}
    compile_tree(files)
    existing = create_folder(source, files, preview)
    return dict(files=sorted(files), source_revision=manifest(files)["revision"], existing=existing)
