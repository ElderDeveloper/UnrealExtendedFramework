"""What one process keeps between requests. Each piece is reused only while its input is proven to be the same."""
import os
import subprocess
import time
from threading import local

from esql_memory import Memory, remembered
import esql_source
from esql_source import digest, encoded

SETTLED = 2 * 10**9  # Two writes within one tick of a file system's clock can leave the same time. An older file cannot hide one.


class Connections(local):
    """Keep both use and disposal of a live draft on its SQLite connection's thread."""
    def __init__(self, size):
        memory = Memory(size)
        self.recall, self.keep, self.drop = memory.recall, memory.keep, memory.drop


TREES, INDEXES, HELD, BASES, LOCALS = Memory(4), Memory(4), Memory(8), Memory(2), Memory(1)
DRAFTS, LIVES, SOURCES, BODIES, CHANGED = Memory(8), Connections(2), Memory(1), Memory(1), Memory(2)


def signature(path):
    """The size and the time of one version of a file, or None if there is none. An entry of a folder has them already."""
    try:
        stat = path.stat(follow_symlinks=False) if isinstance(path, os.DirEntry) else (
            os.fstat(path.fileno()) if hasattr(path, "fileno") else os.stat(path))
    except FileNotFoundError:
        return None
    return stat.st_size, stat.st_mtime_ns


def proven(known, now):
    """known is the signature from before the content was read, and when that was."""
    seen, at = known
    return now is not None and seen == now and now[1] + SETTLED < at


def tree(source):
    """The same files as read_tree. An unchanged file keeps its text, and everything that was derived from that text."""
    known = TREES.recall(source) or {}
    kept = {}

    def load(rel, path):
        now, at = signature(path), time.time_ns()
        entry = known.get(rel)
        if entry and proven(entry[0], now):
            kept[rel] = entry
            return entry[1]
        text = esql_source.read_source(rel, path)
        kept[rel] = (now, at), entry[1] if entry and entry[1] == text else text
        return kept[rel][1]

    files = esql_source.read_tree(source, load, unmerged)
    TREES.keep(source, kept)
    return files


def repository_of(source):
    """A nested checkout may have appeared since the last editor request.

    Its parent's index can still exist and look unchanged. Only cache index
    results after resolving the closest repository for this request.
    """
    return next((p / ".git" for p in (source, *source.parents) if (p / ".git").exists()), None)


def unmerged(source):
    """Git replaces its index file with every change. While that file is the same, so is the answer."""
    repository = repository_of(source)
    if not repository:
        return []
    entry = INDEXES.recall((source, repository))
    if entry is None:
        # The server's input pipe belongs to its listener. Git for Windows can
        # block on that handle while the editor waits for our first reply.
        found = subprocess.run(["git", "--no-optional-locks", "-C", str(source), "rev-parse", "--git-path", "index"],
                               stdin=subprocess.DEVNULL, capture_output=True, timeout=30)
        if found.returncode:
            return esql_source.index_entries(source)
        entry = INDEXES.keep((source, repository), dict(path=source / os.fsdecode(found.stdout.rstrip(b"\r\n")), known=None))
    now, at = signature(entry["path"]), time.time_ns()
    if entry["known"] and proven(entry["known"], now):
        return []
    stages = esql_source.index_entries(source)
    entry["known"] = None if stages else (now, at)
    return stages


@remembered(8192, 64 * 1024**2)
def text_digest(text):
    return digest(text.encode())


def manifest(files):
    """The same as esql_source.manifest. Text that was hashed before is not hashed again."""
    hashes = {rel: text_digest(text) for rel, text in files.items()}
    return {"format": 1, "id": esql_source.parse(files["profile.json"])["id"], "files": hashes, "revision": digest(encoded(hashes))}


def base(work, path, load):
    """The retained base, parsed once for each version of its file."""
    known, now, at = BASES.recall(work), signature(path), time.time_ns()
    if known and proven(known[0], now):
        return known[2]
    data = path.read_bytes()
    mark = digest(data)
    parsed = known[2] if known and known[1] == mark else load(data)
    BASES.keep(work, ((now, at), mark, parsed))
    return parsed


def wrote_base(work, data, parsed):
    """The next request still reads the file and compares its hash. It only does not have to parse what this process knows."""
    BASES.keep(work, (((), 0), digest(data), parsed))


def body(state):
    """encoded_state for the digests and the base of one publication, which all need the same bytes."""
    known = BODIES.recall(0)
    if not known or known[0] != state:
        known = BODIES.keep(0, (esql_source.fork(state), esql_source.encoded_state(state)))
    return known[1]


def held(path, handle, compute):
    """The fingerprint of a file that nobody can write while the caller holds it."""
    known, now, at = HELD.recall(path), signature(handle), time.time_ns()
    if not known or not proven(known[0], now):
        known = HELD.keep(path, ((now, at), compute()))
    return known[1]


def local(work, hashes, base, load):
    """The state of a working database that another program changed. It stays the same until the next change."""
    known = LOCALS.recall(work)
    if not known or known[0] != (hashes, base["digest"]):
        known = LOCALS.keep(work, ((hashes, base["digest"]), load()))
    return known[1]
