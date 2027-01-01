"""Verify the reviewed channel and call-site inventory, optionally export native delegate/SDK sites."""
import argparse
import csv
from collections import Counter
import difflib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
MANIFEST = Path(__file__).with_name("events.txt")
NATIVE = re.compile(r'UE_DEFINE_GAMEPLAY_TAG(?:_STATIC|_COMMENT)?\s*\(\s*(\w+)\s*,\s*(?:TEXT\(\s*)?"([^"]+)"')
REGISTER = re.compile(r'EFMessages::Register<(\w+)>\s*\(\s*TEXT\("([^"]+)"\)\s*,\s*(?:TEXT\("(\w+)"\)|Module\b)([^;]*)\);')
CALL = re.compile(r'(?:->|\.|UEFMessageLibrary::)(?:PublishFrom|(?:Try)?BroadcastMessage)|'
                  r'\bAction\.Publish\b|EFLobbyPrivate::SendOnBus|(?<!void )\bBroadcastFirebaseMessage|'
                  r'(?<!::)\bBroadcastInternal|(?:->|\.)RegisterListener(?:<\w+>)?|'
                  r'\bOnAnyMessage\.Add\w+|EFMessages::RegisterSignal|EFGameplayTrace::RecordLocal|EFGameplayTrace::OnRecord\(\)\.Add\w+')
LOCAL = re.compile(r'\b(?:DECLARE_\w*DELEGATE\w*|[A-Za-z_]\w*\.(?:Broadcast|ExecuteIfBound|AddUObject|AddDynamic|'
                   r'AddRaw|AddWeakLambda|BindUObject|AddLambda|BindLambda|AddSP|AddUniqueDynamic)|'
                   r'On\w*(?:Callback|Received|Complete|Completed)|\w*RegisterCallback|'
                   r'\w*AddNotify\w+|\w*RequestCallback|Handle[A-Z]\w*)\s*\(')
BUS = re.compile(r'\b(?:class|struct)\s+(?:\w+_API\s+)?\w*(?:MessageBus|EventBus|MessageSubsystem|'
                 r'EventDispatcher|MessageDispatcher|EventRouter)\w*\s*(?:final\s*)?[:{]')
COMMENT = re.compile(r'//[^\n]*|/\*.*?\*/', re.S)
SCOPE = {"Editor", "EditorNoCommandlet", "UncookedOnly"}


def compact(value):
    return re.sub(r'\s+', '', value)


def scan(root, sites=None):
    modules, contracts, calls, tags = {}, {}, Counter(), set()
    published = []
    for descriptor in sorted(root.rglob("*.uplugin")):
        if set(descriptor.parts) & {"Intermediate", "Binaries", "Saved", ".git"}:
            continue
        plugin = descriptor.stem
        if plugin in modules:
            raise ValueError(f"Duplicate plugin {plugin}")
        modules[plugin] = []
        for entry in json.loads(descriptor.read_text(encoding="utf-8-sig"))["Modules"]:
            module, kind = entry["Name"], entry["Type"]
            modules[plugin].append(f"{module}:{kind}")
            source = descriptor.parent / "Source" / module
            if not (source / (module + ".Build.cs")).is_file():
                raise ValueError(f"Missing module {source}")
            for path in sorted(source.rglob("*")):
                if path.suffix not in {".cpp", ".h", ".inl"} or set(path.parts) & {"ThirdParty", "Tests", "Test"}:
                    continue
                if re.search(r'Tests?$', path.stem) or module.endswith("Testing"):
                    continue
                relative = path.relative_to(root).as_posix()
                content = path.read_text(encoding="utf-8-sig")
                code = COMMENT.sub(lambda m: "\n" * m[0].count("\n"), content)
                if path.name != "EFMessageSubsystem.h" and (BUS.search(code) or (
                        "FInstancedStruct" in code and "FGameplayTag" in code and
                        re.search(r'\b(?:void|bool)\s+(?:Dispatch|BroadcastMessage|DispatchEvent|PublishMessage)\s*\(', code)
                        and path.name != "EFMessageLibrary.h")):
                    raise ValueError(f"Review second dispatcher in {relative}")
                native_tags = dict(NATIVE.findall(code))
                tags.update(native_tags.values())
                # Track symbol-to-tag changes as well as registration changes.
                for symbol, tag in native_tags.items():
                    published.append((relative, symbol, tag))
                for payload, tag, owner, options in REGISTER.findall(code):
                    if not owner and 'const FName Module(TEXT("ExtendedFoundation"));' in code:
                        owner = "ExtendedFoundation"
                    if not owner or owner != module or tag in contracts:
                        raise ValueError(f"Conflicting or missing owner of {tag} in {relative}")
                    if f'EFMessages::UnregisterOwner(TEXT("{owner}"))' not in code:
                        raise ValueError(f"No unload path for {owner}")
                    contracts[tag] = (owner, payload + compact(options))
                if "EFMessages::RegisterContract(" in code:
                    if (module != "ExtendedFoundation" or path.name != "ExtendedFoundationModule.cpp" or
                            code.count("EFMessages::RegisterContract(") != 1 or
                            "EFMessages::RegisterContract(Tag, Save)" not in code or
                            'Save.Owner = TEXT("ExtendedSave");' not in code or
                            'TEXT("/Script/ExtendedSave.ESaveMessage")' not in code):
                        raise ValueError(f"Unreviewed dynamic contract in {relative}")
                    for tag in re.findall(r'TEXT\("(Extended\.Save\.\w+)"\)', code):
                        if tag in contracts:
                            raise ValueError(f"Duplicate contract {tag}")
                        contracts[tag] = ("ExtendedSave", "FESaveMessage")
                for match in CALL.finditer(code):
                    tail = code[match.start():match.start() + 280]
                    if not re.match(re.escape(match[0]) + r'\s*\(', tail):
                        continue
                    signature = compact(re.split(r'[;\n]', tail, maxsplit=1)[0])
                    # Include the local payload declaration when the call passes a named value.
                    local = re.search(r',(\w+)\)\s*;?', signature)
                    if local:
                        types = re.findall(r'\b(F\w+)\s*&?\s+' + local[1] + r'\b', code[:match.start()])
                        if types:
                            signature += "@" + types[-1]
                    calls[relative, signature] += 1
                    if sites is not None:
                        scope = "Editor/Process" if "RecordLocal" in signature else (
                            "Trace observer" if "OnRecord" in signature else "GameInstance")
                        sites.writerow((plugin, module, kind, scope, "GameThread", relative,
                                        code.count("\n", 0, match.start()) + 1, "shared", signature))
                if sites is not None:
                    for number, line in enumerate(code.splitlines(), 1):
                        if LOCAL.search(line):
                            scope = "Editor" if kind in SCOPE else "Owner"
                            thread = "SDK or owner callback" if "Callback" in line or "Notify" in line else "Caller"
                            sites.writerow((plugin, module, kind, scope, thread, relative, number,
                                            "local delegate or provider hook", line.strip()[:240]))
    for relative, symbol, tag in published:
        if tag in contracts:
            calls[relative, f"{symbol}={tag}"] += 1
    missing = sorted(set(contracts) - tags)
    if missing:
        raise ValueError(f"No native tag for {missing}")
    return ([f"plugin {plugin} {' '.join(sorted(names))}" for plugin, names in sorted(modules.items())]
            + [f"channel {tag} {owner} {kind}" for tag, (owner, kind) in sorted(contracts.items())]
            + [f"site {count} {path} {call}" for (path, call), count in sorted(calls.items())])


def verify(actual, expected):
    if actual != expected:
        delta = difflib.unified_diff(expected, actual, fromfile="reviewed", tofile="source", lineterm="")
        raise ValueError("Event inventory changed. Review ownership and payloads before updating events.txt.\n"
                         + "\n".join(delta))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--csv", type=Path, help="include local callbacks with module, source and line")
    parser.add_argument("--candidate", type=Path, help="write a separate inventory for code review")
    args = parser.parse_args()
    if args.csv:
        with args.csv.open("w", newline="", encoding="utf-8") as stream:
            writer = csv.writer(stream)
            writer.writerow(("plugin", "module", "target", "scope", "thread", "file", "line", "path", "declaration"))
            actual = scan(ROOT, writer)
    else:
        actual = scan(ROOT)
    if args.candidate:
        if args.candidate.resolve() == MANIFEST.resolve():
            parser.error("Write a separate candidate for review")
        args.candidate.write_text("\n".join(actual) + "\n", encoding="utf-8")
    verify(actual, MANIFEST.read_text(encoding="utf-8").splitlines() if MANIFEST.exists() else [])
    print(dict(Counter(line.split()[0] for line in actual)))


if __name__ == "__main__":
    main()
