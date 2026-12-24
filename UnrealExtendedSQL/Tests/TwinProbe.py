"""Compile and exercise a synthetic format-1 project using anonymous catalog counts."""
import argparse
from contextlib import closing
import json
from pathlib import Path
import sqlite3
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "Tools"))
from esql_source import (cell, compile_tree, digest, encoded, inserts, manifest, name, parse, quote,
                         read_tree, require, snapshot, validate)


def footprint(db, tables):
    """Report only anonymous counts. Treat object/array text as documents, whatever the column name."""
    result = []
    for table in tables:
        identifier = quote(table)
        rows = db.execute(f"SELECT count(*) FROM {identifier}").fetchone()[0]
        fields = []
        for column, in db.execute("SELECT name FROM pragma_table_xinfo(?)", (table,)):
            col = "r." + quote(column)
            docs, paths, nodes = db.execute(f"""
                SELECT count(*) FILTER(WHERE j.parent IS NULL),
                       count(DISTINCT j.fullkey) FILTER(WHERE j.parent IS NOT NULL),
                       count(*) FILTER(WHERE j.parent IS NOT NULL)
                FROM {identifier} AS r, json_tree(CASE WHEN typeof({col})='text' AND json_valid({col})
                    THEN CASE WHEN json_type({col}) IN ('object','array') THEN {col} END END) AS j
            """).fetchone()
            if docs:
                fields.append([docs, paths, nodes])
        result.append([rows, sorted(fields)])
    return sorted(result)


def measure(path, prefix):
    """Optional local calibration. Include auxiliary catalog tables and schema-only world owners."""
    path = path.resolve(strict=True)
    owners = [name(p.name) for p in path.parent.iterdir() if p.is_dir() and (p / (p.name + ".sql")).is_file()]
    catalog = sorted(t for t in owners if not t.startswith(prefix))
    require(catalog and len(catalog) < len(owners), "Expected catalog and schema-only world owners")
    stat = path.stat()

    def stable():
        require(not any(Path(str(path) + suffix).exists() for suffix in ("-wal", "-shm", "-journal")),
                "Use a closed standalone catalog without sidecars")
        after = path.stat()
        require((stat.st_size, stat.st_mtime_ns, stat.st_ino) == (after.st_size, after.st_mtime_ns, after.st_ino),
                "Catalog changed during calibration")

    stable()
    with closing(sqlite3.connect(path.as_uri() + "?mode=ro&immutable=1", uri=True)) as db:
        db.executescript("PRAGMA query_only=ON; PRAGMA trusted_schema=OFF; PRAGMA temp_store=MEMORY;")
        require(db.execute("PRAGMA quick_check").fetchall() == [("ok",)], "Invalid reference image")
        tables = {name(row[0]) for row in db.execute(
            "SELECT name FROM sqlite_schema WHERE type='table' AND name NOT GLOB 'sqlite_*'")}
        require(set(catalog) <= tables, "Missing source-owned catalog tables")
        require(not any(t.startswith(prefix) for t in tables), "Expected an authored catalog without world data")
        result = footprint(db, sorted(tables))
    stable()
    return {"format": 1, "world": len(owners) - len(catalog), "catalog": result}


def totals(counts):
    fields = [field for _, columns in counts["catalog"] for field in columns]
    return dict(catalog_tables=len(counts["catalog"]), world_tables=counts["world"],
                catalog_rows=sum(n for n, _ in counts["catalog"]), json_columns=len(fields),
                documents=sum(f[0] for f in fields), distinct_paths=sum(f[1] for f in fields),
                occurrences=sum(f[2] for f in fields))


def payload(row, spec):
    docs, paths, nodes = spec
    if row >= docs:
        return None
    # The first document covers the entire path set. Distribute the rest over its prefixes.
    if row == 0:
        width = paths
    else:
        each, extra = divmod(nodes - paths, docs - 1)
        width = each + (row <= extra)
    items = [{"amount": (row * 19 + index) % 997} for index in range(width // 2)]
    if width % 2:
        items.append({})
    return encoded(items).decode().strip()


def generate(counts, source):
    require(counts["format"] == 1 and type(counts["world"]) is int and 0 < counts["world"] <= 1024 and
            0 < len(counts["catalog"]) <= 1024, "Invalid fixture dimensions")
    catalog = [f"atlas_{i:03}" for i in range(len(counts["catalog"]))]
    world = [f"visit_{i:03}" for i in range(counts["world"])]
    for folder in ("schema", "rows", "columns"):
        (source / folder).mkdir(parents=True)
    profile = dict(id="twin", format=1, databases={
        "catalog": dict(storage="image", tables=catalog),
        "world": dict(storage="memory", tables=world, attach=["catalog"])})
    (source / "profile.json").write_bytes(encoded(profile))
    for table, (count, fields) in zip(catalog, counts["catalog"]):
        require(type(count) is int and 0 <= count <= 1_000_000, "Invalid row count")
        for docs, paths, occurrences in fields:
            require(0 < docs <= count and 0 <= paths <= occurrences <= docs * paths,
                    "Inconsistent JSON dimensions")
        columns = [f"route_{j}" for j in range(len(fields))]
        ddl = ["id TEXT PRIMARY KEY", "label TEXT NOT NULL"] + [f"{col} TEXT" for col in columns]
        (source / "schema" / f"{table}.sql").write_bytes(
            f"CREATE TABLE {table} ({','.join(ddl)}) STRICT;\n".encode())
        if columns:
            metadata = dict(table=table, columns={c: dict(type="json", shape="array") for c in columns})
            (source / "columns" / f"{table}.json").write_bytes(encoded(metadata))
        rows = ([cell(f"site_{i:07}"), cell(f"Waypoint {i}"), *(cell(payload(i, spec)) for spec in fields)]
                for i in range(count))
        data = inserts(table, dict(columns=["id", "label", *columns], rows=rows))
        (source / "rows" / f"{table}.rows.sql").write_bytes(data.encode())
    for table in world:
        ddl = f"CREATE TABLE {table} (id TEXT PRIMARY KEY, score INTEGER NOT NULL CHECK(score>=0)) STRICT;\n"
        (source / "schema" / f"{table}.sql").write_bytes(ddl.encode())
    return catalog, world


def audit_queries(catalog, counts):
    """Independently count the nested arrays with ordinary runtime SQL scalar functions."""
    parts = []
    for table, (_, fields) in zip(catalog, counts["catalog"]):
        docs, distinct, nodes = ["0"], ["0"], ["0"]
        for i in range(len(fields)):
            column = f"route_{i}"
            size = f"json_array_length({column})"
            # One path per array element, plus one per nonempty object. Only the last can be empty.
            width = f"2*{size}-({size}>0 AND json_type({column},'$[#-1].amount') IS NULL)"
            docs.append(f"count({column})")
            distinct.append(f"coalesce(max({width}),0)")
            nodes.append(f"coalesce(sum({width}),0)")
        parts.append(f"SELECT count(*) AS n,{'+'.join(docs)} AS d,{'+'.join(distinct)} AS p,"
                     f"{'+'.join(nodes)} AS o FROM catalog.{table}")
    # Keep each offline read independently bounded, even with a busy build on the same machine.
    return ["SELECT count(*) AS tables_seen,sum(n) AS row_count,sum(d) AS documents,"
            "sum(p) AS paths,sum(o) AS occurrences FROM (" + " UNION ALL ".join(parts[i:i + 4]) + ");"
            for i in range(0, len(parts), 4)]


def exercise(root, counts):
    source = root / "Source"
    catalog, world = generate(counts, source)
    files = read_tree(source)
    state, image, ddl = compile_tree(files)
    (root / "Manifest.json").write_bytes(encoded(manifest(files)))
    (root / "Catalog.db").write_bytes(image)
    (root / "World.sql").write_bytes(ddl.encode())
    audits = audit_queries(catalog, counts)
    (root / "Audit.sql").write_bytes(("\n".join(audits) + "\n").encode())
    with closing(sqlite3.connect((root / "Catalog.db").as_uri() + "?mode=ro&immutable=1", uri=True)) as db:
        db.executescript("PRAGMA query_only=ON; PRAGMA trusted_schema=OFF; PRAGMA temp_store=MEMORY;")
        validate(db)
        require(snapshot(db) == state, "The reopened catalog does not match the compiled state")
        require(footprint(db, catalog) == counts["catalog"], "Generated table, row or JSON path counts differ")
    with closing(sqlite3.connect(":memory:")) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        db.execute("ATTACH ':memory:' AS catalog")
        db.deserialize(image, name="catalog")
        db.executescript(ddl)
        before = snapshot(db)
        require(set(before["tables"]) == set(world), "Wrong world table count")
        db.execute("SAVEPOINT visit")
        for i, table in enumerate(world):
            db.execute(f"INSERT INTO {table} VALUES(?,?)", ("traveler", i))
            require(db.execute(f"SELECT score FROM {table}").fetchall() == [(i,)], "World readback failed")
        db.execute("ROLLBACK TO visit")
        db.execute("RELEASE visit")
        validate(db)
        require(snapshot(db) == before, "World rollback changed the initial state")
        rows = sum(db.execute(f"SELECT count(*) FROM catalog.{table}").fetchone()[0] for table in catalog)
        expected = totals(counts)
        require(rows == expected["catalog_rows"], "Attached catalog mismatch")
        batches = [db.execute(sql).fetchone() for sql in audits]
        require(tuple(map(sum, zip(*batches))) == (len(catalog), rows, expected["documents"],
                                                 expected["distinct_paths"], expected["occurrences"]),
                "Runtime scalar JSON census differs from the independent tree walk")
    result = dict(**totals(counts), sqlite=sqlite3.sqlite_version, counts_digest=digest(encoded(counts)),
                  logical_digest=digest(encoded([state, before])), world_rollback=True, reopened=True)
    (root / "Results.json").write_bytes(encoded(result))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="New directory under the system temporary directory")
    parser.add_argument("--counts", type=Path, default=HERE / "TwinCounts.json")
    parser.add_argument("--reference", type=Path, help="Calibrate from a closed catalog beside table owner folders")
    parser.add_argument("--world-prefix", help="Folder prefix of schema-only world tables during calibration")
    args = parser.parse_args()
    root = args.destination.resolve()
    require(Path(tempfile.gettempdir()).resolve() in root.parents, "Use a dedicated temporary directory")
    require(bool(args.reference) == bool(args.world_prefix), "Specify both --reference and --world-prefix")
    counts = measure(args.reference, args.world_prefix) if args.reference else parse(args.counts.read_bytes())
    root.mkdir(parents=True, exist_ok=False)
    (root / "Counts.json").write_bytes(encoded(counts))
    print(json.dumps(exercise(root, counts), sort_keys=True))


if __name__ == "__main__":
    main()
