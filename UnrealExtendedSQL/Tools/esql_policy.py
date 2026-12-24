"""What the Replication tab needs of a draft: the world's schema, every rule and the real rows."""
from contextlib import closing
from pathlib import Path
import sqlite3

from esql_live import world_schema
from esql_publish import install
from esql_source import digest, encoded, require, work_image

FOLDER, ENDING = "policies/", ".policy.json"


def rules(files):
    return {path[len(FOLDER):-len(ENDING)]: text for path, text in files.items() if path.startswith(FOLDER)}


def do_policy_data(s):
    """The rows go into a private database at `path`, because a large table is slow as JSON.
    `rows` names their state. A caller that already has this state gets no new file."""
    from esql_work import pack
    built = s.built()
    rows = digest(encoded([s.base["digest"], pack(s.state, s.original)]))
    with closing(sqlite3.connect(":memory:", isolation_level=None)) as db:
        db.execute("ATTACH ':memory:' AS catalog")
        schema = world_schema(db, s.files, [t for t, info in s.state["tables"].items() if info.get("storage") == "world"]) or "\n"
    result = dict(s.summary(), rows=rows, written=s.req.get("rows") != rows, schema=schema,
                  policies=rules(s.files), published=rules(s.source_files))
    if result["written"]:
        path = Path(s.req["path"]).resolve()
        require(not path.is_relative_to(s.source) and not path.is_relative_to(s.work), "Choose a file outside of the project and its workspace")
        install(path, work_image(built))
    return result
