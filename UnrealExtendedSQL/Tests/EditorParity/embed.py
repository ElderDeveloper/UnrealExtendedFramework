"""Write Samples/Expedition into the HTML editor, so the page works offline from one file.
  embed.py [page.html]            replace the embedded copy
  embed.py --check [page.html]    exit 1 if the page holds other files than the folder
ESQL_PAGE names another page for this script and for the tests."""
import json
import os
from pathlib import Path
import sys

PLUGIN = Path(__file__).resolve().parents[2]
PAGE = Path(os.environ.get("ESQL_PAGE", PLUGIN.parents[2] / "Documents/UnrealExtendedSQLEditor.html"))
START, END = '<script id="sample" type="application/json">', "</script>"


def project(folder):
    paths = sorted(p for p in folder.rglob("*") if p.suffix in (".sql", ".json"))
    return {p.relative_to(folder).as_posix(): p.read_bytes().decode("utf-8").replace("\r\n", "\n") for p in paths}


def embedded(text):
    start = text.index(START) + len(START)
    return start, text.index(END, start)


def block(folder):
    data = json.dumps(dict(title=folder.name, files=project(folder)), ensure_ascii=False, separators=(",", ":"))
    return data.replace("<", "\\u003c")  # No text of the project can end the script element.


def main(args):
    check = "--check" in args
    page = Path(next((a for a in args if a != "--check"), PAGE))
    text = page.read_bytes().decode("utf-8")
    start, end = embedded(text)
    wanted = block(PLUGIN / "Samples/Expedition")
    if text[start:end] == wanted:
        print("The page holds the current sample.")
        return 0
    if check:
        print("The page holds an older sample. Run Tests/EditorParity/embed.py")
        return 1
    page.write_bytes((text[:start] + wanted + text[end:]).encode("utf-8"))
    print("Embedded", len(project(PLUGIN / "Samples/Expedition")), "files")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
