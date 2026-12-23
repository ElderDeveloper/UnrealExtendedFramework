"""Generate the probe's tiny, reproducible SQLite fixture in the host copy before building."""
from pathlib import Path
import sqlite3

target = Path(__file__).resolve().parent / "Content" / "Probe" / "Catalog.db"
target.parent.mkdir(parents=True, exist_ok=True)
with sqlite3.connect(":memory:") as db:
    db.executescript("""
        PRAGMA page_size=4096;
        CREATE TABLE mission(id TEXT PRIMARY KEY, title TEXT NOT NULL, reward INTEGER NOT NULL) STRICT;
        INSERT INTO mission VALUES('beacon', 'Light the beacon', 120), ('relay', 'Repair the relay', 80);
    """)
    image = db.serialize()
if target.exists():
    if target.read_bytes() != image:
        raise SystemExit(f"Refusing to replace a different catalog at {target}. Use a fresh host copy.")
else:
    with target.open("xb") as output:
        output.write(image)
print(f"Catalog fixture ready ({len(image)} bytes) at {target}")
