"""Makes the Unreal window of the gameplay editor from its HTML page, so that there is one editor and not two.

    python -B Tools/slatepage.py <UnrealExtendedSQLGameplayEditor.html> [--check]

The script of the page becomes the C++ files in Source/ExtendedSQLGameplayEditor/Private/Page, and its styles become Resources/Editor/page.css,
and its mark becomes the icon of the tab.
--check writes nothing and fails if one of them is out of date.
"""
import argparse
import hashlib
import re
import sys
from pathlib import Path
from urllib.parse import unquote

sys.path.insert(0, str(Path(__file__).resolve().parent))
import slatecpp  # noqa: E402
from slatejs import Node, PageError, parse  # noqa: E402

# What a browser does in its own way. The window has these in C++, see ESGPageHost.cpp.
NATIVES = {"loadEngine", "recents", "remember", "forget", "download", "pickFile"}
# Only the functions above use these.
UNUSED = {"unpack", "shelf"}
# Members that nobody writes in the page: what SQLite says about its tables, what a browser says about another tab,
# and the debts of a settlement, which only a database brings.
ELSEWHERE = {"dflt_value", "tbl_name", "newValue", "owes"}
LEAST = 60000
RIGHTS = "// Copyright Kemal Erdem YILMAZ. All Rights Reserved.\n// Written by Tools/slatepage.py from the HTML editor. Change the page and run the tool again.\n\n"


def split(html):
    """The script and the styles of the page."""
    script = [m for m in re.finditer(r"<script>(.*?)</script>", html, re.S)]
    style = [m for m in re.finditer(r"<style[^>]*>(.*?)</style>", html, re.S)]
    if len(script) != 1 or not style:
        raise PageError("The page needs one main script and its styles")
    css = "\n".join(m[1] for m in style)
    css = re.sub(r"@font-face\s*\{[^}]*\}\s*", "", css).replace("\r\n", "\n").strip() + "\n"
    return script[0][1].replace("\r\n", "\n"), css


def database_schema(html):
    """Read the same static DDL that the editor executes when it opens a blank database."""
    script, _ = split(html)
    for node in parse(script).body:
        if node.type != "VariableDeclaration":
            continue
        for declaration in node.declarations:
            if declaration.id.type != "Identifier" or declaration.id.name != "GAMEPLAY_SCHEMA":
                continue
            schema = declaration.init
            if not schema or schema.type != "ArrayExpression" or not schema.elements:
                raise PageError("GAMEPLAY_SCHEMA must be a nonempty array")
            if any(sql.type != "TemplateLiteral" or sql.expressions for sql in schema.elements):
                raise PageError("GAMEPLAY_SCHEMA must contain only literal SQL statements")
            return [sql.texts[0] for sql in schema.elements]
    raise PageError("The gameplay editor has no GAMEPLAY_SCHEMA")


def strangers(tree, words):
    """The members that the script reads although neither it nor the C++ of the window has anything of that name: {name: position}."""
    reads, known = {}, set(ELSEWHERE)

    def walk(node):
        if isinstance(node, (list, tuple)):
            for n in node:
                walk(n)
        elif isinstance(node, Node):
            name = node.name if node.type == "FunctionDeclaration" else node.id.name if node.type == "VariableDeclarator" and node.id.type == "Identifier" else None
            if name in NATIVES | UNUSED:
                return
            if node.type == "MemberExpression" and node.index is None and not (node.object.type == "Identifier" and node.object.name in slatecpp.NAMESPACES):
                reads.setdefault(node.prop, node.pos)
            elif node.type == "Property" and isinstance(node.key, str):
                known.add(node.key)
            elif node.type == "AssignmentExpression" and node.left.type == "MemberExpression" and node.left.index is None:
                known.add(node.left.prop)
            elif node.type == "Literal" and isinstance(node.value, str):
                known.update(re.findall(r"\w+", node.value))
            elif node.type == "TemplateLiteral":
                known.update(re.findall(r"\w+", " ".join(t for t in node.texts if t)))
            for value in node.__dict__.values():
                walk(value)

    walk(tree.body)
    return {name: pos for name, pos in reads.items() if name not in known and name not in words}


def sections(src, tree):
    """(name, first statement, last statement) for each part of the page that has a heading."""
    heads = [(m.start(), m[1]) for m in re.finditer(r"^/\* ── (.*?) ─*\s*\*/$", src, re.M)]
    out, used = [], set()
    for i, (pos, title) in enumerate(heads):
        end = heads[i + 1][0] if i + 1 < len(heads) else len(src)
        ids = [k for k, s in enumerate(tree.body) if (pos if i else 0) <= s.pos < end]
        if not ids:
            continue
        words = re.findall(r"[A-Za-z]+", re.split(r"[:.,]", re.sub(r"^[\d· ]+", "", title))[0])
        name = "".join(w[0].upper() + w[1:] for w in words if w.lower() not in ("a", "an", "and", "the", "of", "in", "for", "that", "with", "to", "from", "into"))[:28] or f"Part{i}"
        while name in used:
            name += "2"
        used.add(name)
        out.append((name, ids[0], ids[-1] + 1))
    if not out or out[0][1] != 0 or any(a[2] != b[1] for a, b in zip(out, out[1:])) or out[-1][2] != len(tree.body):
        raise PageError("The headings of the page do not cover the whole script")
    return out


def table(items, write, per=6):
    lines = [", ".join(write(x) for x in items[i:i + per]) for i in range(0, len(items), per)]
    return ",\n".join("\t\t" + line for line in lines)


def units(text):
    return len(text.encode("utf-16-le")) // 2


def make(html, code):
    """All generated files by their path below the plugin. code: the folder with the C++ of the window, which has to know what the page asks for."""
    src, css = split(html)
    tree = parse(src)
    window = (code / "Host/ESGPageHost.cpp").read_text(encoding="utf-8")
    words = {w for part in ("Script", "Dom", "Host") for f in (code / part).iterdir() for w in re.findall(r"\w+", f.read_text(encoding="utf-8"))}
    for name, pos in strangers(tree, words).items():
        raise PageError(f"The page reads .{name}, but nothing has such a member, line {src.count(chr(10), 0, pos) + 1} of the script")
    page = slatecpp.Page(tree, src, NATIVES, re.findall(r'\bN == TEXT\("(\w+)"\)', window), re.findall(r'\bIs\(Name, TEXT\("(\w+)"\)\)', window))
    page.unused = UNUSED
    parts = slatecpp.translate(page, sections(src, tree))
    files, group, size = {}, [], 0
    names = []

    def flush():
        nonlocal group, size
        if not group:
            return
        name = group[0][0]
        body = "\n".join(f for _, (functions, _, _) in group for f in functions)
        hoist = "\n".join(line for _, (_, lines, _) in group for line in lines)
        main = "\n".join("\n".join(["\t{"] + ["\t" + line for line in lines] + ["\t}"]) for _, (_, _, lines) in group if lines)
        files[f"ESGPage{name}.gen.cpp"] = (f'{RIGHTS}#include "ESGPage.gen.h"\n\nPRAGMA_DISABLE_UNREACHABLE_CODE_WARNINGS\n\nnamespace ESG::Page\n{{\n{body}\n'
                                           f"void Hoist_{name}()\n{{\n{hoist}\n}}\n\n#pragma optimize(\"\", off)\nvoid Main_{name}()\n{{\n{main}\n}}\n#pragma optimize(\"\", on)\n}}\n\nPRAGMA_RESTORE_UNREACHABLE_CODE_WARNINGS\n")
        names.append(name)
        group, size = [], 0

    for item in parts.items():
        group.append(item)
        size += sum(map(len, item[1][0])) + sum(map(len, item[1][2]))
        if size > LEAST:
            flush()
    flush()

    quoted = slatecpp.quoted
    atoms, texts, free = list(page.atoms), list(page.texts), sorted(page.free)
    variables = [v for v in page.root.vars.values() if v.name not in UNUSED]
    exported = sorted(page.exported)
    natives = sorted(page.cpp_name(v.init, v.name) for v in variables if v.name in NATIVES)
    if len(natives) != len(NATIVES):
        raise PageError("The page lost one of the functions that the window has in C++: " + ", ".join(sorted(NATIVES)))
    header = [RIGHTS + "#pragma once\n\n#include \"../Script/ESGValue.h\"\n\nnamespace ESG::Page\n{",
              "\t/** Names of properties and short texts. */\n\tstruct FAtoms\n\t{\n" + "\n".join(f"\t\tFStr* {slatecpp.clean(a)};" for a in atoms) + "\n\t};\n\textern FAtoms A;\n",
              f"\t/** All other texts. */\n\textern FStr* K[{len(texts)}];\n",
              "\t/** What the window brings. */\n\tstruct FNames\n\t{\n" + "\n".join(f"\t\tFVal {slatecpp.clean(a)};" for a in free) + "\n\t};\n\textern FNames W;\n",
              "\t/** The variables at the top of the script. */\n\tstruct FGlobals\n\t{\n" + "\n".join(f"\t\tFVal {v.cpp};" for v in variables) + "\n\t};\n\textern FGlobals* P;\n",
              "\t/** The texts of an html template and a regular expression. */\n\tconst FVal& Tpl(int32 At);\n\tFVal Rx(int32 At);\n",
              "\t/** In C++, see ESGPageHost.cpp. */\n" + "\n".join(f"\tFVal {n}(const FCall& C);" for n in natives) + "\n",
              "\n".join(f"\tFVal {n}(const FCall& C);" for n in exported if n not in natives) + "\n}\n"]
    files["ESGPage.gen.h"] = "\n".join(header)
    regexes = list(page.regexes)
    parts_of = [t for texts_of in page.templates for t in texts_of]
    starts = [0]
    for texts_of in page.templates:
        starts.append(starts[-1] + len(texts_of))
    files["ESGPageStart.gen.cpp"] = f"""{RIGHTS}#include "ESGPage.gen.h"

#include "../Script/ESGScript.h"

namespace ESG::Page
{{
	FAtoms A;
	FStr* K[{len(texts)}];
	FNames W;
	FGlobals* P = nullptr;

	namespace
	{{
		struct FLetters {{ const TCHAR* Text; int32 Len; }};
		const TCHAR* const AtomNames[] = {{
{table(atoms, quoted, 12)}}};
		const FLetters Texts[] = {{
{table(texts, lambda t: f'{{{quoted(t)}, {units(t)}}}', 4)}}};
		const TCHAR* const HostNames[] = {{{', '.join(map(quoted, free))}}};
		const TCHAR* const Regexes[][2] = {{
{table(regexes, lambda r: f'{{{quoted(r[0])}, {quoted(r[1])}}}', 4)}}};
		FStr* const* const Pieces[] = {{
{table(parts_of, lambda t: '&' + t, 12)}}};
		const int32 Starts[] = {{
{table(starts, str, 30)}}};
		FVal Templates[{len(page.templates)}];
		FVal Patterns[{len(regexes)}];
	}}

	const FVal& Tpl(int32 At)
	{{
		FVal& T = Templates[At];
		if (IsUndef(T))
		{{
			TArray<FVal> Items;
			for (int32 I = Starts[At]; I < Starts[At + 1]; ++I) Items.Add(V(*Pieces[I]));
			T = ArrOf(MoveTemp(Items));
		}}
		return T;
	}}

	FVal Rx(int32 At)
	{{
		if (IsUndef(Patterns[At])) Patterns[At] = MakeRegex(Regexes[At][0], Regexes[At][1]);
		const FRegex& R = *Patterns[At].As<FRegex>();
		if (!R.bGlobal) return Patterns[At];
		FRegex* const New = new FRegex(); // each one counts on its own where it stopped
		New->Pattern = R.Pattern;
		New->bGlobal = true;
		return FVal(New);
	}}

{chr(10).join(f'	void Hoist_{n}();{chr(10)}	void Main_{n}();' for n in names)}

	void LoadNames()
	{{
		InitBuiltins();
		for (int32 At = 0; At < UE_ARRAY_COUNT(AtomNames); ++At) (((FStr**)&A)[At] = FStr::Intern(AtomNames[At]))->AddRef();
		for (int32 At = 0; At < UE_ARRAY_COUNT(Texts); ++At) (K[At] = FStr::Intern(FStringView(Texts[At].Text, Texts[At].Len)))->AddRef();
	}}

	void StartScript(TFunctionRef<FVal(const TCHAR*)> Host)
	{{
		if (!K[0]) LoadNames();
		for (int32 At = 0; At < UE_ARRAY_COUNT(HostNames); ++At) ((FVal*)&W)[At] = Host(HostNames[At]);
		P = new FGlobals();
{chr(10).join(f'		Hoist_{n}();' for n in names)}
{chr(10).join(f'		Main_{n}();' for n in names)}
	}}

	void StopScript()
	{{
		delete P;
		P = nullptr;
		W = FNames();
		for (FVal& T : Templates) T = FVal();
		for (FVal& R : Patterns) R = FVal();
		Collect(true);
	}}

	FVal GlobalOf(FStringView Name)
	{{
		static const TCHAR* const Names[] = {{
{table([v.name for v in variables], quoted, 12)}}};
		for (int32 At = 0; P && At < UE_ARRAY_COUNT(Names); ++At) if (Name == Names[At]) return ((FVal*)P)[At];
		return FVal();
	}}

	const TCHAR* PageStamp()
	{{
		return TEXT("{hashlib.sha256((src + css).encode()).hexdigest()[:16]}");
	}}
}}
"""
    out = {f"Source/ExtendedSQLGameplayEditor/Private/Page/{name}": text for name, text in files.items()}
    out["Resources/Editor/page.css"] = css
    out["Resources/Editor/tab.svg"] = unquote(re.search(r'rel="icon" href="data:image/svg\+xml,([^"]+)"', html)[1]).replace("<svg ", '<svg width="16" height="16" ', 1) + "\n"
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("page", type=Path)
    parser.add_argument("--check", action="store_true", help="write nothing, fail if a file is out of date")
    parser.add_argument("--plugin", type=Path, default=Path(__file__).resolve().parent.parent, help=argparse.SUPPRESS)
    args = parser.parse_args()
    sys.setrecursionlimit(20000)
    code = args.plugin / "Source/ExtendedSQLGameplayEditor/Private"
    folder = code / "Page"
    try:
        files = make(args.page.read_text(encoding="utf-8", newline=""), code)
    except PageError as wrong:
        sys.exit(f"{args.page.name}: {wrong}")
    old = [args.plugin / name for name, text in files.items() if not (args.plugin / name).is_file() or (args.plugin / name).read_text(encoding="utf-8", newline="").replace("\r\n", "\n") != text]
    stale = [f for f in folder.glob("*.gen.*") if f"Source/ExtendedSQLGameplayEditor/Private/Page/{f.name}" not in files]
    if args.check:
        for f in old + stale:
            print("out of date:", f.relative_to(args.plugin).as_posix())
        return 1 if old or stale else 0
    for name, text in files.items():
        path = args.plugin / name
        if path in old:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8", newline="\n")
    for f in stale:
        f.unlink()
    print(f"{len(files)} files, {sum(map(len, files.values())) // 1024} KB, {len(old)} written, {len(stale)} removed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
