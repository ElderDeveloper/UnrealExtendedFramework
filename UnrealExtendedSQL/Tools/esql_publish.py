"""Private SQLite recovery, publication records and conservative roll-forward."""
from contextlib import closing, contextmanager, ExitStack, suppress
import os
from pathlib import Path
import shutil
import sqlite3
import tempfile
import time
import uuid

import esql_cache as cache
from esql_cache import manifest, tree
from esql_source import digest, encoded, name, parse, read_tree, require, snapshot, source_text, validate

DB_FILES = ("work.db", "work.db-wal", "work.db-shm", "work.db-journal")
BASE = "base/state.json"
DRAFT = "drafts/changes.json"
RECORD = "recovery.json"


def write_new(path, data):
    with path.open("xb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())


def patiently(call, *args):
    """Windows cannot replace or delete an open file. A virus scanner or an indexer closes it within about a second."""
    for pause in (0.01, 0.04, 0.15, 0.3, 0.5) if os.name == "nt" else ():
        try:
            return call(*args)
        except PermissionError:
            time.sleep(pause)
    return call(*args)


@contextmanager
def private_folder(**options):
    """A temporary folder. Wait for a scanner that still reads a fresh file. Never fail a finished action over it."""
    folder = tempfile.mkdtemp(**options)
    try:
        yield Path(folder)
    finally:
        with suppress(OSError):
            patiently(shutil.rmtree, folder)


def install(path, data, check=None):
    """Replace or delete one file. check runs directly before each attempt, after everything that takes time."""
    def exchange(stage):
        # POSIX rename/unlink ignore open files. Keep an advisory lock across the
        # exchange and reject edits between the caller's check and taking the lock.
        with ExitStack() as handles:
            before = path.stat() if check and os.name != "nt" and path.exists() else None
            if before:
                reject_local_open(path, before)
            if check:
                check()
            if before:
                held = handles.enter_context(lock_file(path))
                current = os.fstat(held.fileno())
                require(os.path.samestat(before, current) and before.st_ctime_ns == current.st_ctime_ns,
                        f"Changed during publication {path}")
            if stage is None:
                path.unlink()
            else:
                os.replace(stage, path)

    if data is None:
        patiently(exchange, None)
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    stage = path.with_name(".esql-" + uuid.uuid4().hex)
    try:
        write_new(stage, data)
        patiently(exchange, stage)
    finally:
        with suppress(OSError):
            stage.unlink(missing_ok=True)


def sweep(folder):
    """Remove the unfinished files of a stopped process. The caller holds the lock of this folder."""
    for stray in folder.glob(".esql-*"):
        with suppress(OSError):
            stray.unlink()


def reject_local_open(path, target):
    """POSIX record locks belong to a process. Closing a second fd can drop SQLite's own locks."""
    if not Path("/dev/fd").is_dir():
        return
    for entry in os.listdir("/dev/fd"):
        if entry.isdecimal():
            try:
                opened = os.fstat(int(entry))
            except OSError:  # The directory's own descriptor has already closed.
                continue
            if os.path.samestat(opened, target):
                raise OSError(f"Busy or unavailable {path} (already open in this process)")


def lock_file(path, create=False):
    """Deny simultaneous SQLite readers and writers until the individual replacement."""
    require(path.resolve() == path, f"Refusing a linked path {path}")
    if os.name == "nt":
        import ctypes
        from ctypes import wintypes
        import msvcrt
        windows = ctypes.WinDLL("kernel32", use_last_error=True)
        open_file = windows.CreateFileW
        open_file.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID,
                              wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
        open_file.restype = wintypes.HANDLE
        handle = open_file(str(path), 0x80000000, 0, None, 4 if create else 3, 128, None)
        if handle == wintypes.HANDLE(-1).value:
            error = ctypes.get_last_error()
            raise OSError(f"Busy or unavailable {path} (Windows error {error})")
        return os.fdopen(msvcrt.open_osfhandle(handle, os.O_RDONLY | os.O_BINARY), "rb")
    # flock separates open handles. lockf also conflicts with SQLite's byte-range locks.
    import fcntl
    if path.exists():
        reject_local_open(path, path.stat())
    stream = path.open("a+b" if create else "r+b")
    try:
        fcntl.flock(stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
        fcntl.lockf(stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
        return stream
    except OSError as exc:
        stream.close()
        raise OSError(f"Busy or unavailable {path} ({exc})") from exc


def beside(source, suffix):
    """Notes about a source folder live with the system's temporary files. The tracked folder itself gets none."""
    return Path(tempfile.gettempdir()).resolve() / f"ESQL-source-{digest(os.fsencode(os.path.normcase(source)))[:16]}{suffix}"


@contextmanager
def hold_source(source):
    """Read or publish a source folder while no other workspace publishes into it."""
    lock = beside(source, ".lock")
    deadline = time.monotonic() + 10
    while True:
        try:
            stream = lock_file(lock, create=True)
            break
        except OSError:
            if time.monotonic() > deadline:
                raise
            time.sleep(0.05)
    try:
        with stream:
            yield
    finally:
        if os.name == "nt":  # Nobody can delete the file while another workspace holds it.
            with suppress(OSError):
                lock.unlink()


def require_settled(source, work=None):
    """A publication that stopped halfway leaves a mixture that no build and no other workspace may take for the source."""
    note = read(beside(source, ".pending"))
    owner = Path(os.fsdecode(note)) if note else work
    require(owner == work or not (owner / RECORD).exists(), f"Recover the interrupted publication in {owner} first")


class HeldFiles:
    """The working database and its sidecars, closed for every other program. Their content is read when somebody needs it."""

    def __init__(self, work):
        self.work, self.handles, self.content, self.prints = work, {}, {}, {}

    def __getitem__(self, entry):
        if entry not in self.content:
            handle = self.handles.get(entry)
            if handle:
                handle.seek(0)
            self.content[entry] = handle.read() if handle else None
        return self.content[entry]

    def __setitem__(self, entry, data):
        self.content[entry], self.prints[entry] = data, fingerprint(data)

    def fingerprints(self):
        for entry in DB_FILES:
            if entry not in self.prints:
                handle = self.handles.get(entry)
                self.prints[entry] = cache.held(self.work / entry, handle, lambda: fingerprint(self[entry])) if handle else None
        return dict(self.prints)


@contextmanager
def hold_database(work):
    with ExitStack() as handles:
        data = HeldFiles(work)
        for entry in DB_FILES:
            path = work / entry
            if path.exists():
                data.handles[entry] = handles.enter_context(lock_file(path))
        yield data


def fingerprint(data):
    return None if data is None else digest(data)


def inspect(data, recovered=None, base=None):
    hashes = data.fingerprints()
    require(hashes["work.db"], "Missing working database")
    require(recovered is None or hashes == recovered["files"], "Working database or sidecars changed after recovery")
    if base and hashes == {**dict.fromkeys(DB_FILES), "work.db": base.get("image")}:
        return base["state"]  # Byte for byte what the last publication wrote, with its state beside it.
    with private_folder(prefix="ESQL-snapshot-") as temp:
        path = temp / "work.db"
        if recovered is not None:
            candidate = Path(recovered["path"])
            require(candidate.is_absolute(), "Expected absolute path for the private snapshot")
            write_new(path, candidate.read_bytes())
        else:
            for entry in DB_FILES:
                if data[entry] is not None:
                    write_new(temp / entry, data[entry])
        with closing(sqlite3.connect(path.as_uri() + "?mode=rw", uri=True, isolation_level=None, timeout=0)) as db:
            db.execute("PRAGMA trusted_schema=OFF")
            db.execute("PRAGMA locking_mode=EXCLUSIVE")
            db.execute("SELECT count(*) FROM sqlite_schema").fetchone()  # Roll back a hot journal on the copy.
            require(db.execute("PRAGMA journal_mode=DELETE").fetchone()[0] == "delete", "Cannot checkpoint private copy")
            validate(db)
            state = snapshot(db)
    for table, info in state["tables"].items():  # The file itself does not tell which database a table belongs to.
        known = base["state"]["tables"].get(table, {}) if base else {}
        info.update({k: known[k] for k in ("storage", "seeded") if k in known})
    return state


def read(path):
    if not os.path.lexists(path):
        return None
    require(path.resolve() == path, f"Refusing a linked path {path}")
    return path.read_bytes() if path.exists() else None


# Every kind of source file that a publication may write or delete. The part between belongs to one table or query.
WRITTEN = {"queries": (".contract.json", ".sql"), "commands": (".contract.json", ".sql"), "views": (".sql",),
           "policies": (".policy.json",), "migrations": (".sql",), "columns": (".json",),
           "rows": (".rows.sql",), "seeds": (".rows.sql",), "schema": (".generated.sql", ".sql")}


def tracked_path(rel):
    """True for a source file, False for a file of the workspace. Never trust a path from a draft or a record."""
    if rel == "profile.json":
        return True
    folder, _, title = rel.partition("/")
    if folder in WRITTEN:
        ending = next((e for e in WRITTEN[folder] if title.endswith(e)), None)
        require(ending, f"Invalid publication target {rel}")
        identity = title[:-len(ending)]
        name(identity[5:] if folder == "migrations" and identity[:4].isdigit() and identity[4:5] == "_" else identity)
        return True
    require(rel in (*DB_FILES, BASE, DRAFT), "Unknown publication target")
    return False


def destination(source, work, rel):
    root = source if tracked_path(rel) else work
    dest = root / rel
    require(dest.resolve() == dest, f"Refusing a linked target {dest}")
    return dest


def checkout(source, changes, req):
    paths = [source / rel for rel in changes if tracked_path(rel)]
    if "checked_out" in req:
        approved = {Path(p).resolve() for p in req["checked_out"]}
        require(set(paths).issubset(approved), "Source control checkout does not cover this publication")
    for path in paths:
        parent = path.parent if path.parent.exists() else source
        require(os.access(path if path.exists() else parent, os.W_OK), f"Checkout required for {path}")


def status(source, work):
    data = read(work / RECORD)
    if data is None:
        return dict(pending=False, files=[])
    record = parse(data)
    require(record["format"] == 1 and record["root"] == str(source), "Publication belongs to a different profile")
    paths = [str(destination(source, work, c["path"])) for c in record["changes"] if tracked_path(c["path"])]
    return dict(pending=True, files=paths)


def staged(work, txn, index, kind):
    require(uuid.UUID(hex=txn).hex == txn, "Invalid transaction ID")
    path = work / "stages" / txn / f"{index}.{kind}"
    require(path.resolve() == path, "Refusing a linked publication stage")
    return path


def recover(source, work, req, database, after_replace=None):
    if not status(source, work)["pending"]:
        return dict(pending=False, files=[])
    record = parse(read(work / RECORD))
    changes = record["changes"]
    paths = [c["path"] for c in changes]
    require(len(set(paths)) == len(changes) and paths[-1] == BASE, "Incomplete publication record")
    checkout(source, paths, req)
    now = manifest(tree(source))["files"]
    tracked = {p: h for p, h in now.items() if p not in paths}
    require(tracked == record["unchanged"], "An unrelated source file changed during publication")
    for entry in DB_FILES:
        if entry not in paths:
            require(database.fingerprints()[entry] == record["database"][entry], f"Unexpected change in {entry}")
    if DRAFT not in paths:
        require(fingerprint(read(work / DRAFT)) == record["draft"], "An unrelated draft changed")

    # Validate *all* stages and destinations before touching any of them. A staged
    # file is retained even after its destination has been replaced.
    pending = []
    for index, item in enumerate(changes):
        rel = item["path"]
        dest = destination(source, work, rel)
        current = database.fingerprints()[rel] if rel in DB_FILES else fingerprint(read(dest))
        require(current in (item["old"], item["new"]), f"Unknown destination hash for {dest}")
        values = {}
        for kind in ("old", "new"):
            path = staged(work, record["txn"], index, kind)
            values[kind] = read(path)
            require(fingerprint(values[kind]) == item[kind], f"Missing or damaged stage {path}")
        if current != item["new"]:
            pending.append((dest, item, values["new"]))
    for folder in {destination(source, work, rel).parent for rel in paths}:
        sweep(folder)

    def verify_all(include_base):
        # A successful individual rename does not guarantee its destination is still
        # ours. Recheck the complete result at both publication boundaries.
        expected = dict(record["database"])
        expected[DRAFT] = record["draft"]
        expected.update({item["path"]: item["new"] for item in changes})
        for rel, wanted in expected.items():
            if rel == BASE and not include_base:
                continue
            path = destination(source, work, rel)
            handle = database.handles.get(rel)
            if handle is not None and not handle.closed:
                # Win64 denies even our own second open. Read the claimed handle.
                require(path.exists(), f"Missing claimed file {path}")
                handle.seek(0)
                actual = fingerprint(handle.read())
            else:
                actual = fingerprint(read(path))
            require(actual == wanted, f"Changed during publication {path}")
        require(manifest(tree(source))["revision"] == record["revision"], "Published source revision differs")

    published = any(map(tracked_path, paths))
    if published:
        install(beside(source, ".pending"), os.fsencode(work))
    for index, (dest, item, payload) in enumerate(pending, 1):
        if item["path"] == BASE:
            verify_all(False)
        if item["path"] in database.handles:
            # Windows MoveFileEx cannot replace an open destination. Keep the main
            # handle until its own replacement, after all of its sidecars.
            database.handles[item["path"]].close()
        # A file that somebody saves while its replacement is being written, or waited for, must survive.
        install(dest, payload, lambda: require(fingerprint(read(dest)) == item["old"], f"Changed during publication {dest}"))
        require(fingerprint(read(dest)) == item["new"], f"Could not verify replacement {dest}")
        if after_replace:
            after_replace(index)
    verify_all(True)
    patiently((work / RECORD).unlink)
    if published:
        with suppress(OSError):  # Without a record in its workspace the note has no effect.
            beside(source, ".pending").unlink()
    # The publication is complete. The next one removes a stage that another program still reads.
    shutil.rmtree(work / "stages", ignore_errors=True)
    return dict(pending=False, files=[str(source / rel) for rel in paths if tracked_path(rel)])


def publish(source, work, req, files, database, updates, revision, after_replace=None):
    require(not (work / RECORD).exists(), "Recover the pending publication first")
    originals = {rel: database[rel] if rel in DB_FILES else read(destination(source, work, rel)) for rel in updates}
    # Never adopt a late edit (or a newly created sidecar) as our reviewed original.
    for rel, data in originals.items():
        if tracked_path(rel):
            require(source_text(data) == files.get(rel), f"Tracked source changed during review: {rel}")
    # This once every file is read, however unchanged it looks.
    require(read_tree(source) == files, "Tracked source changed during review")
    updates = {rel: payload for rel, payload in updates.items() if payload != originals[rel]}
    if not updates:
        return
    # The base is the last commit marker, even for a sidecar-only cleanup.
    if BASE not in updates:
        updates[BASE] = originals[BASE]
    checkout(source, updates, req)
    unchanged = {p: h for p, h in manifest(files)["files"].items() if p not in updates}
    record = dict(format=1, txn=uuid.uuid4().hex, root=str(source), revision=revision, unchanged=unchanged,
                  database=database.fingerprints(),
                  draft=fingerprint(read(work / DRAFT)), changes=[])
    folder = staged(work, record["txn"], 0, "old").parent
    # Without a record nothing is pending, so stages of an attempt that failed before it wrote one are of no use.
    shutil.rmtree(folder.parent, ignore_errors=True)
    folder.mkdir(parents=True)
    try:
        for i, (rel, data) in enumerate(updates.items()):
            entry = dict(path=rel)
            for kind, value in (("old", originals[rel]), ("new", data)):
                entry[kind] = fingerprint(value)
                if value is not None:
                    write_new(staged(work, record["txn"], i, kind), value)
            record["changes"].append(entry)
        install(work / RECORD, encoded(record))
    except BaseException:
        if not (work / RECORD).exists():
            shutil.rmtree(folder.parent, ignore_errors=True)
        raise
    recover(source, work, req, database, after_replace)
