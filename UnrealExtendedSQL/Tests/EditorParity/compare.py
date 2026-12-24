"""Compare one step file that ran in the HTML editor and in the Unreal window.

  compare.py <html out> <unreal out> [--files <html files> <unreal files>] [--report <report.html>] [--differences <list.json>]

Both folders hold a result.json and pictures (html.mjs, ESQLWindowDriver). Controls must agree by area, order, kind, ID,
label, disabled, value and choices, grids by their text, messages and plain text by their words, published files by
their bytes, and saved databases by their content.
Exit 0: equal, or every difference is listed in differences.json with a reason. Exit 1: other differences. Exit 2: bad input."""
import argparse
import base64
from collections import Counter
from contextlib import closing
from difflib import SequenceMatcher
from fnmatch import fnmatchcase
import html
import json
from pathlib import Path
import re
import sqlite3
import sys

HERE = Path(__file__).resolve().parent
FIELDS = ("kind", "label", "disabled", "value", "options")
SIDES = ("html", "unreal")


class Difference:
    """what: missing (only one side has it), order, a field of a control, grid, text, message, error or file."""

    def __init__(self, step, what, where, html_value, unreal_value, area=""):
        self.step, self.what, self.where, self.area = step, what, where, area
        self.values = (html_value, unreal_value)
        self.reason = ""

    def __str__(self):
        left, right = (json.dumps(v, ensure_ascii=False) if not isinstance(v, str) else v for v in self.values)
        place = f"{self.area} {self.where}".strip()
        return f"step {self.step + 1}: {self.what} {place} | html: {left[:160]} | unreal: {right[:160]}"


def words(text):
    return " ".join(str(text or "").split())


def said(message):
    """Each side keeps its draft in another place, and says where."""
    return re.sub(r"^(Draft saved in) .+", r"\1 its place.", words(message))


def by_area(controls):
    areas = {}
    for control in controls:
        areas.setdefault(control["area"], []).append(control)
    return areas


def compare_area(step, area, left, right):
    """Align both sides by ID, so one missing control is one difference and not one for everything behind it."""
    ids = [[c["id"] or f"({c['kind']} {words(c['label'])})" for c in side] for side in (left, right)]
    found, pairs, only = [], [], ([], [])
    for tag, a, b, c, d in SequenceMatcher(None, *ids, autojunk=False).get_opcodes():
        if tag == "equal":
            pairs.extend(zip(range(a, b), range(c, d)))
        else:
            only[0].extend(range(a, b))
            only[1].extend(range(c, d))
    for i in list(only[0]):  # On both sides, but at another place.
        j = next((j for j in only[1] if ids[1][j] == ids[0][i]), None)
        if j is not None:
            found.append(Difference(step, "order", ids[0][i], f"place {i + 1}", f"place {j + 1}", area))
            pairs.append((i, j))
            only[0].remove(i)
            only[1].remove(j)
    found += [Difference(step, "missing", ids[0][i], words(left[i]["label"]) or "there", "", area) for i in only[0]]
    found += [Difference(step, "missing", ids[1][j], "", words(right[j]["label"]) or "there", area) for j in only[1]]
    for i, j in pairs:
        for field in FIELDS:
            a, b = (side.get(field, False if field == "disabled" else None) for side in (left[i], right[j]))
            if field == "label":
                a, b = words(a), words(b)
            if a != b:
                found.append(Difference(step, field, ids[0][i], a, b, area))
    return found


def compare_grids(step, left, right):
    if len(left) != len(right):
        return [Difference(step, "grid", "number of tables", len(left), len(right))]
    found = []
    for n, (a, b) in enumerate(zip(left, right)):
        if a["columns"] != b["columns"]:
            found.append(Difference(step, "grid", f"columns of table {n + 1}", a["columns"], b["columns"]))
        elif len(a["rows"]) != len(b["rows"]):
            found.append(Difference(step, "grid", f"rows of table {n + 1}", len(a["rows"]), len(b["rows"])))
        else:
            found += [Difference(step, "grid", f"table {n + 1} row {r + 1} {column}", x, y)
                      for r, rows in enumerate(zip(a["rows"], b["rows"]))
                      for column, x, y in zip(a["columns"], *rows) if words(x) != words(y)]
    return found


def compare_texts(step, left, right, known=()):
    """The words that only one side shows. Their order can differ, because the two layouts nest in another way."""
    found = []
    for area in sorted(left.keys() | right.keys()):
        sides = [words(side.get(area, "")) for side in (left, right)]
        for pattern in known:
            sides = [re.sub(pattern, " ", text) for text in sides]
        a, b = (re.findall(r"\w+|[^\w\s]", text) for text in sides)  # Coloured code comes in pieces, with other blanks between them.
        def surplus(one, two):  # Of a word that both sides show, only the ones too many.
            rest, more = Counter(w.casefold() for w in two), []
            for word in one:
                rest[word.casefold()] -= 1
                if rest[word.casefold()] < 0:
                    more.append(word)
            return " ".join(more)
        extra = surplus(a, b), surplus(b, a)
        if any(extra):
            found.append(Difference(step, "text", "words", *extra, area))
    return found


def compare_results(left, right, known=()):
    found = []
    if [r["step"] for r in left] != [r["step"] for r in right]:
        raise ValueError("The two results come from different steps")
    heard = (set(), set())
    for step, (a, b) in enumerate(zip(left, right)):
        if "eval" in a["step"] or "only" in a["step"]:  # Only one side runs it.
            continue
        for what in ("error", "message"):
            x, y = said(a.get(what)), said(b.get(what))
            if what == "message":
                heard[0].add(x)
                heard[1].add(y)
                # A note fades after four seconds. How many steps fit into them depends on the speed of the driver.
                if not (x and y) and (x or y) in heard[0] & heard[1]:
                    continue
            if x != y and (what == "message" or bool(x) != bool(y)):
                found.append(Difference(step, what, a["step"].get("click", "") if what == "message" else "", x, y))
        for exception in a.get("exceptions", []):
            found.append(Difference(step, "error", "exception", exception, ""))
        if ("controls" in a) != ("controls" in b):
            found.append(Difference(step, "error", "inventory", "controls" in a, "controls" in b))
        if "controls" in a and "controls" in b:
            one, two = by_area(a["controls"]), by_area(b["controls"])
            for area in [*one, *(x for x in two if x not in one)]:
                found += compare_area(step, area, one.get(area, []), two.get(area, []))
        if "grids" in a and "grids" in b:
            found += compare_grids(step, a["grids"], b["grids"])
        if "texts" in a and "texts" in b:
            found += compare_texts(step, a["texts"], b["texts"], known)
    return found


def compare_files(left, right, steps):
    def read(folder):
        return {p.relative_to(folder).as_posix(): p.read_bytes() for p in sorted(folder.rglob("*")) if p.is_file() and p.suffix in (".sql", ".json")}
    a, b = read(Path(left)), read(Path(right))
    if not a or not b:
        raise ValueError("A folder of published files is empty")
    found = []
    for path in sorted(a.keys() | b.keys()):
        if a.get(path) == b.get(path):
            continue
        if path not in a or path not in b:
            found.append(Difference(steps, "file", path, "there" if path in a else "", "there" if path in b else ""))
            continue
        one, two = a[path].splitlines(keepends=True), b[path].splitlines(keepends=True)
        line = next((i for i, pair in enumerate(zip(one, two)) if pair[0] != pair[1]), min(len(one), len(two)))
        shown = [lines[line].decode("utf-8", "replace") if line < len(lines) else "(end)" for lines in (one, two)]
        found.append(Difference(steps, "file", f"{path} line {line + 1}", *shown))
    return found


def load_list(path):
    entries = json.loads(Path(path).read_text(encoding="utf-8"))
    for entry in entries:
        if "text" in entry:  # A pattern of words that may differ in plain text.
            re.compile(entry["text"])
            if set(entry) != {"text", "reason"} or not entry["reason"]:
                raise ValueError(f"A listed text needs a pattern and a reason: {entry}")
            continue
        if not entry.get("reason") or not set(entry) <= {"id", "area", "what", "only", "html", "reason"} or "id" not in entry:
            raise ValueError(f"A listed difference needs an id and a reason: {entry}")
        if entry.get("only") not in (None, *SIDES):
            raise ValueError(f"only names a side, html or unreal: {entry}")
    return entries


def explain(found, entries):
    """Give each listed difference its reason. Return the rest and the entries that explained nothing."""
    used = set()
    for d in found:
        for i, entry in enumerate(entries):
            if "text" in entry:
                continue
            side = SIDES[0] if d.values[0] and not d.values[1] else SIDES[1]
            if (fnmatchcase(d.where, entry["id"]) and entry.get("area", d.area) == d.area and d.what in entry.get("what", ["missing"])
                    and entry.get("html", d.values[0]) == d.values[0] and ("only" not in entry or d.what == "missing" and entry["only"] == side)):
                d.reason = entry["reason"]
                used.add(i)
                break
    return [d for d in found if not d.reason], [e for i, e in enumerate(entries) if i not in used and "text" not in e]


def report(path, left, right, results, found):
    def picture(folder, name):
        file = Path(folder) / f"{name}.png"
        return f'<img src="data:image/png;base64,{base64.b64encode(file.read_bytes()).decode()}">' if file.exists() else "<p>No picture</p>"
    def table(rows):
        return "<table><tr><th>What<th>Where<th>HTML<th>Unreal<th>Reason</tr>" + "".join(
            f'<tr class="{"known" if d.reason else "new"}"><td>{html.escape(d.what)}<td>{html.escape((d.area + " " + str(d.where)).strip())}'
            + "".join(f"<td>{html.escape(v if isinstance(v, str) else json.dumps(v, ensure_ascii=False))}" for v in d.values)
            + f"<td>{html.escape(d.reason)}</tr>" for d in rows) + "</table>" if rows else ""
    parts = []
    for step, result in enumerate(results):
        rows, shot = [d for d in found if d.step == step], result["step"].get("shot")
        if rows or shot:
            pictures = f'<div class="pair"><figure>{picture(left, shot)}<figcaption>HTML</figcaption></figure><figure>{picture(right, shot)}<figcaption>Unreal</figcaption></figure></div>' if shot else ""
            parts.append(f"<h2>Step {step + 1} · <code>{html.escape(json.dumps(result['step'], ensure_ascii=False))}</code></h2>{pictures}{table(rows)}")
    files = [d for d in found if d.what == "file"]
    parts.append(f"<h2>Published files</h2>{table(files) or '<p>Equal or not compared.</p>'}")
    style = ("body{background:#16181c;color:#e3e6ea;font:14px 'Segoe UI',sans-serif;margin:24px}.pair{display:grid;grid-template-columns:1fr 1fr;gap:12px}figure{margin:0}img{width:100%;border:1px solid #373b42}"
             "table{border-collapse:collapse;width:100%;margin:10px 0}td,th{border:1px solid #373b42;padding:5px 8px;text-align:left;overflow-wrap:anywhere}.new td{background:#4b272b}.known{color:#a0a8b4}code{color:#8cf}h2{font-size:16px;margin-top:32px}")
    new = sum(not d.reason for d in found)
    Path(path).write_text(f"<!doctype html><meta charset=utf-8><title>Editor parity</title><style>{style}</style><h1>Editor parity</h1><p>{new} differences, {len(found) - new} listed ones.</p>{''.join(parts)}", encoding="utf-8")


def content(path):
    """What a database says: its objects and, for each table, every row with the type of each value, in no order."""
    with closing(sqlite3.connect(f"{Path(path).resolve().as_uri()}?mode=ro", uri=True)) as db:
        db.text_factory = bytes
        objects = {name.decode(): (kind + b" " + (sql or b"")).decode() for kind, name, sql in db.execute("SELECT type,name,sql FROM sqlite_schema")}
        rows = {}
        for name, text in objects.items():
            if text.startswith("table "):
                quoted = name.replace('"', '""')
                rows[name] = sorted(repr(row) for row in db.execute(f'SELECT * FROM "{quoted}"'))
        return objects, rows


def compare_databases(left, right, steps):
    """Databases that both sides have saved under the same name."""
    found, a, b = [], *({p.name: p for p in Path(folder, "exports").glob("*.db")} for folder in (left, right))
    for name in sorted(a.keys() | b.keys()):
        if name not in a or name not in b:
            found.append(Difference(steps, "database", name, "there" if name in a else "", "there" if name in b else ""))
            continue
        (objects, rows), (others, lines) = content(a[name]), content(b[name])
        for item in sorted(objects.keys() | others.keys()):
            if objects.get(item) != others.get(item):
                found.append(Difference(steps, "database", f"{name} {item}", objects.get(item, ""), others.get(item, "")))
            elif rows.get(item) != lines.get(item):
                one, two = rows[item], lines[item]
                found.append(Difference(steps, "database", f"{name} rows of {item}", next((r for r in one if r not in two), f"{len(one)} rows"),
                                        next((r for r in two if r not in one), f"{len(two)} rows")))
    return found


def main(args=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("html")
    parser.add_argument("unreal")
    parser.add_argument("--files", nargs=2)
    parser.add_argument("--report")
    parser.add_argument("--differences", default=HERE / "differences.json")
    parser.add_argument("--unused", action="store_true", help="also fail on listed differences that did not occur")
    o = parser.parse_args(args)
    try:
        left, right = (json.loads((Path(folder) / "result.json").read_text(encoding="utf-8")) for folder in (o.html, o.unreal))
        entries = load_list(o.differences)
        found = compare_results(left, right, [e["text"] for e in entries if "text" in e]) + compare_databases(o.html, o.unreal, len(left))
        found += compare_files(*o.files, len(left)) if o.files else []
        new, unused = explain(found, entries)
    except (OSError, ValueError, KeyError, sqlite3.Error) as error:
        print(f"Cannot compare: {error}")
        return 2
    if o.report:
        report(o.report, o.html, o.unreal, left, found)
    for d in new:
        print(d)
    if o.unused:
        for entry in unused:
            print("Listed, but not seen:", entry["id"])
    print(f"{len(left)} steps, {len(new)} differences, {len(found) - len(new)} listed ones")
    return 1 if new or o.unused and unused else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
