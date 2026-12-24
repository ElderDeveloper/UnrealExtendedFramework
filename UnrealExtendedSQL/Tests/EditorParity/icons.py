"""Writes the Unreal window's pictures from the HTML editor, so both draw the same shapes.

python -B icons.py            write Resources/Icons
python -B icons.py --check    fail if a file differs from the HTML's icons
"""
import math
import pathlib
import re
import struct
import sys
import zlib

PLUGIN = pathlib.Path(__file__).resolve().parents[2]
OUT = PLUGIN / "Resources/Icons"
HEAD = '<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">{body}</svg>\n'


def page():
    """The HTML editor lies beside the plugin's framework in a project. A plugin on its own has none."""
    for folder in PLUGIN.parents:
        file = folder / "Documents/UnrealExtendedSQLEditor.html"
        if file.is_file():
            return file.read_text(encoding="utf-8")
    return None


def stroke(path, width=1.7, size=24):
    # White, because Slate multiplies the picture with the text colour.
    return HEAD.format(w=size, h=size, body=f'<path fill="none" stroke="#ffffff" stroke-width="{width}" stroke-linecap="round" stroke-linejoin="round" d="{path}"/>')


def png(width, height, pixel):
    rows = b"".join(b"\0" + b"".join(bytes(pixel(x, y)) for x in range(width)) for y in range(height))
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")


def shadow(size=64, blur=11.0, inset=24):
    """A blurred black square for the shadows of dialogs, notes and nodes. Drawn as a nine-part box."""
    edge = lambda v: .5 * (math.erf((v - inset) / (blur * math.sqrt(2))) - math.erf((v - size + inset) / (blur * math.sqrt(2))))
    line = [edge(i + .5) for i in range(size)]
    return png(size, size, lambda x, y: (0, 0, 0, round(255 * line[x] * line[y])))


def scroll_track(across):
    """The browser's small arrows at both ends of a scroll bar. A nine-part box leaves them there at any length."""
    arrow = {4: [0, 0, .17, .17, 0, 0], 5: [0, .1, .9, .9, .1, 0], 6: [0, .74, 1, 1, .74, 0], 7: [.43, 1, 1, 1, 1, .43], 8: [.1, .49, .49, .49, .49, .1]}

    def pixel(side, along):
        row = arrow.get(along if along < 13 else 25 - along, [0] * 6)
        return 0x50, 0x56, 0x60, round(255 * (row[side - 2] if 2 <= side < 8 else 0))

    return png(26, 10, lambda x, y: pixel(y, x)) if across else png(10, 26, pixel)


def files(text):
    block = re.search(r"const icons=\{(.*?)\n\};", text, re.S)[1]
    icons = dict(re.findall(r"(\w+):'([^']+)'", block))
    brand = re.search(r'<path fill="#4eaaff" d="([^"]+)"/>', text)[1]
    result = {f"{name}.svg": stroke(path) for name, path in icons.items()}
    result["ticked.svg"] = stroke(icons["check"], 2.6)
    result["brand.svg"] = HEAD.format(w=32, h=32, body=f'<path fill="#4eaaff" d="{brand}"/>')
    # The browser draws these itself.
    result["box-tick.svg"] = HEAD.format(w=15, h=15, body='<path fill="none" stroke="#ffffff" stroke-width="2.1" d="M3.1 7.2l3.2 3.2 5.4-7"/>')
    result["pick.svg"] = HEAD.format(w=10, h=6, body='<path fill="none" stroke="#ffffff" stroke-width="1.6" d="M.6.7l4.4 4.2L9.4.7"/>')
    result["fold-open.svg"] = HEAD.format(w=8, h=8, body='<path fill="#ffffff" d="M0 .6h8L4 7.4z"/>')
    result["fold-shut.svg"] = HEAD.format(w=8, h=8, body='<path fill="#ffffff" d="M1 0l6.8 4L1 8z"/>')
    result = {name: body.encode("utf-8") for name, body in result.items()}
    result["shadow.png"] = shadow()
    result["scroll-down.png"] = scroll_track(False)
    result["scroll-across.png"] = scroll_track(True)
    result["dots.png"] = png(18, 18, lambda x, y: (0x42, 0x46, 0x50, 255 if x in (8, 9) and y in (8, 9) else 0))
    return result


def differences(text):
    wanted = files(text)
    # Git may have given the text files the line ends of this system.
    read = lambda p: p.read_bytes().replace(b"\r\n", b"\n") if p.suffix == ".svg" else p.read_bytes()
    present = {p.name: read(p) for p in OUT.glob("*")} if OUT.is_dir() else {}
    return sorted(name for name in wanted.keys() | present.keys() if wanted.get(name) != present.get(name))


if __name__ == "__main__":
    text = page()
    if text is None:
        sys.exit("Documents/UnrealExtendedSQLEditor.html was not found above the plugin.")
    if "--check" in sys.argv:
        changed = differences(text)
        sys.exit("Run Tests/EditorParity/icons.py. Outdated: " + ", ".join(changed) if changed else 0)
    OUT.mkdir(parents=True, exist_ok=True)
    wanted = files(text)
    for old in OUT.glob("*"):
        if old.name not in wanted:
            old.unlink()
    for name, body in wanted.items():
        (OUT / name).write_bytes(body)
    print(len(wanted), "files in", OUT)
