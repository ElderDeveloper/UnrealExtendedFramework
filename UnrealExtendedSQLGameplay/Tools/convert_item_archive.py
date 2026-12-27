"""Regenerate the pinned Edition 4 item histories for the UE SQLiteCore replay.

Requires Python 3.13 with SQLite 3.49.1 and assertions enabled. Writes one new
scratch file. No project content, save, editor or installed database is opened.
"""
import argparse
from collections import Counter
from contextlib import contextmanager
import hashlib
import html
from io import BytesIO
from pathlib import Path
import sqlite3
from struct import pack
import sys
from time import monotonic
from types import SimpleNamespace


ARCHIVE = "23b09e349c82e24f6c8ddc526f73ab3624d641d7f5a0558df4fed41a1fd42b73"


def require(ok, why):
    if not ok:
        raise ValueError(why)


@contextmanager
def history(document):
    """Load only the reviewed archive revision. Use its own SQL expansion and model."""
    markup = document.read_text(encoding="utf-8")
    source = html.unescape(markup.split('<details id="regression-source"')[1].split('<code>', 1)[1].split('</code>')[0])
    require(hashlib.sha256(source.encode()).hexdigest() == ARCHIVE, "Missing or changed Edition 4 listing")
    names = ("lab", "probe_files", "test_items")
    require(not any(name in sys.modules for name in names), "Run from a clean interpreter")
    old = sys.meta_path.copy()
    try:
        scope = {"__name__": "edition4"}
        exec(compile(source, "edition4.py", "exec"), scope)
        import lab
        import test_items
        yield lab, test_items, scope["PLAN"]["items"]
    finally:
        sys.meta_path[:] = old
        for name in names:
            sys.modules.pop(name, None)


def string(s):
    b = s.encode()
    return pack("<I", len(b)) + b


def scalar(v):
    if v is None:
        return b"\0"
    if isinstance(v, str):
        return b"\1" + string(v)
    if isinstance(v, int):
        return pack("<Bq", 2, v)
    return pack("<Bd", 3, v)


class Trace:
    """Capture expanded SQL once and retain typed bindings, clocks and exact read witnesses."""
    def __init__(self, timeout):
        self.sql = {}
        self.data = BytesIO()
        self.deadline = monotonic() + timeout
        self.now = 0.0
        self.comparing_dump = False
        self.stats = Counter()

    def deadline_check(self):
        require(monotonic() < self.deadline, "Item archive generation timed out")

    def code(self, sql):
        return self.sql.setdefault(sql, len(self.sql))

    def snapshot(self):
        return (b"ESGITEM4" + pack("<H", len(self.sql)) + b"".join(map(string, self.sql))
                + self.data.getvalue() + b"\0")

    def install(self, lab, items):
        recorder = self

        class Database(sqlite3.Connection):
            def set_progress_handler(self, handler, n):
                # The item histories have no instruction limit. Coarsen only
                # diagnostic sampling, preserving every state and model check.
                super().set_progress_handler((lambda: monotonic() >= recorder.deadline) if n else None, 10000 if n else 0)

            def executescript(self, sql):
                result = super().executescript(sql)
                recorder.data.write(pack("<BH", 3, recorder.code(sql)))
                return result

            def execute(self, sql, parameters=()):
                result = super().execute(sql, parameters)
                if recorder.comparing_dump or sql == "ATTACH ':memory:' AS catalog":
                    return result
                # SQLiteCore opens and attaches fresh memory databases on its side.
                rows = result.fetchall() if result.description else []
                out = recorder.data.write
                out(pack("<BHdB", 4, recorder.code(sql), recorder.now, len(parameters)))
                if isinstance(parameters, dict):
                    for k, v in parameters.items():
                        name = (":" + k).encode()
                        out(pack("B", len(name)) + name + scalar(v))
                else:
                    for v in parameters:
                        out(b"\0" + scalar(v))
                out(pack("<iHB", result.rowcount, len(rows), len(result.description or ())))
                for row in rows:
                    out(b"".join(map(scalar, row)))
                recorder.stats["statements"] += 1
                recorder.stats["savepoints"] += sql == "SAVEPOINT work"
                recorder.stats["rollbacks"] += sql == "ROLLBACK TO work"
                recorder.stats["read_rows"] += len(rows)
                if result.description:
                    return SimpleNamespace(rowcount=result.rowcount, fetchall=lambda: rows,
                                           fetchone=lambda: rows[0] if rows else None)
                return result

        class World(lab.World):
            @lab.World.now.setter
            def now(self, value):
                lab.World.now.fset(self, value)
                recorder.now = self.now

            def reopen(self):
                recorder.data.write(b"\2")
                recorder.stats["reopens"] += 1
                return super().reopen()

            def dump(self):
                # The original Python assertion still compares full before/after
                # dumps on refusal. The UE witness already includes the independent
                # model's state, events, pins, grants and quantity checks per step.
                recorder.comparing_dump = True
                try:
                    return super().dump()
                finally:
                    recorder.comparing_dump = False

        def memory(file, **args):
            require(file == ":memory:", "The archive only supports isolated memory databases")
            return sqlite3.connect(file, factory=Database, **args)

        lab.sqlite3 = SimpleNamespace(connect=memory, complete_statement=sqlite3.complete_statement,
                                      OperationalError=sqlite3.OperationalError)
        items.World = World


def generate(document, timeout=300):
    require(__debug__, "The archived model uses assert. Remove -O or PYTHONOPTIMIZE.")
    require(sys.version_info[:2] == (3, 13) and sqlite3.sqlite_version == "3.49.1", "Use Python 3.13 and SQLite 3.49.1")
    recorder = Trace(timeout)
    with history(document) as (lab, items, plan):
        require(plan == (160, 200), "Different item archive plan")
        recorder.install(lab, items)
        for seed in range(plan[0]):
            recorder.deadline_check()
            recorder.data.write(pack("<BH", 1, seed))
            items.run(seed, plan[1])
            recorder.stats["seeds"] += 1
            recorder.stats["steps"] += plan[1]
    return recorder.snapshot(), recorder.stats


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("document", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--timeout", type=int, default=300)
    args = parser.parse_args()
    require(not args.output.exists() and args.output.parent.is_dir(), "Choose a new path inside your scratch folder")
    data, stats = generate(args.document, args.timeout)
    with args.output.open("xb") as out:
        out.write(data)
    print(dict(stats), len(data), hashlib.sha1(data).hexdigest())


if __name__ == "__main__":
    main()
