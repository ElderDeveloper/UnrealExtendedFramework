"""Write Saltmere.db into the gameplay HTML editor, so that the page works offline from one file.
  embed.py [page.html]            replace the copy that the page carries
  embed.py --check [page.html]    exit 1 if the page carries another database than this folder
ESG_PAGE names another page."""
import base64
from contextlib import closing
import gzip
import os
from pathlib import Path
import sqlite3
import sys

HERE = Path(__file__).resolve().parent
DATABASE = HERE / "Saltmere.db"
PAGE = Path(os.environ.get("ESG_PAGE", HERE.parents[4] / "Documents/UnrealExtendedSQLGameplayEditor.html"))
START, END = f'<script id="example" type="application/octet-stream" data-name="{DATABASE.name}">', "</script>"


def sound(path):
    """The bytes of the database, once SQLite has found nothing wrong with it."""
    data = path.read_bytes()
    if data[18:20] != b"\x01\x01":
        raise SystemExit(f"{path.name} is in write-ahead mode. Close the program that uses it and run PRAGMA journal_mode = DELETE.")
    with closing(sqlite3.connect(path.as_uri() + "?mode=ro&immutable=1", uri=True)) as db:
        faults = [row[0] for row in db.execute("PRAGMA integrity_check") if row[0] != "ok"]
        faults += [f"{table} {rowid} points at a missing row of {parent}" for table, rowid, parent, _ in db.execute("PRAGMA foreign_key_check")]
    if faults:
        raise SystemExit("\n".join([f"{path.name} is not sound:", *faults[:10]]))
    return data


def main(args):
    check = "--check" in args
    page = Path(next((a for a in args if a != "--check"), PAGE))
    text = page.read_bytes().decode("utf-8")
    start = text.index(START) + len(START)
    end = text.index(END, start)
    data = sound(DATABASE)
    if gzip.decompress(base64.b64decode(text[start:end])) == data:
        print("The page carries this database.")
        return 0
    if check:
        print("The page carries another version of the example. Run embed.py")
        return 1
    packed = base64.b64encode(gzip.compress(data, 9, mtime=0)).decode("ascii")
    draft = page.with_suffix(".tmp")
    draft.write_bytes((text[:start] + packed + text[end:]).encode("utf-8"))
    os.replace(draft, page)
    print(f"Embedded {len(data)} bytes as {len(packed)}.")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
