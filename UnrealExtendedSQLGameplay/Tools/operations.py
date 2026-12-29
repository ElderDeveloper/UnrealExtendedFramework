"""Read the operations, arguments, answers and events that the native modules declare."""
from pathlib import Path
import json
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / "UnrealExtendedSQL" / "Tools"))
from esql_source import name, require

KINDS = {"id", "ids", "text", "int", "count", "number", "bool", "object", "array", "steps", "condition", "any"}
TEXT = r'(?:TEXT\("[^"]*"\)\s*)+'
REGISTER = re.compile(r'FESGContext::Register\(\s*TEXT\("(\w+)"\),\s*TEXT\("(\w+)"\),\s*([^,()]+?)\s*(?:,\s*(' + TEXT + r'))?\)\s*;')
EVENTS = re.compile(r'FESGContext::DeclareEvents\(\s*TEXT\("(\w+)"\),\s*(' + TEXT + r')\)\s*;')


def literal(code):
    return "".join(re.findall(r'TEXT\("([^"]*)"\)', code))


def field(token):
    """One "name:type", "name:type?" or "name:type=default" of the grammar in ESGContext.h."""
    label, _, kind = token.partition(":")
    require(name(label) == label and kind, f"Invalid declaration {token}")
    kind, _, default = kind.partition("=")
    optional = bool(default)
    if kind.endswith("?"):
        kind, optional = kind[:-1], True
    entry = dict(name=label, optional=optional)
    if default:
        entry["default"] = default
    if "|" in kind:
        choices = kind.split("|")
        require(all(name(c) == c for c in choices) and len(set(choices)) == len(choices), f"Invalid choices in {token}")
        entry.update(type="choice", choices=choices)
    else:
        require(kind in KINDS, f"Unknown type in {token}")
        entry["type"] = kind
    return entry


def declaration(text):
    """The same reading as ESG::Arguments::Parse."""
    out = dict(question=False, live=False, view=False, host=False, open=False, arguments=[], answer=[])
    target = out["arguments"]
    for token in text.split():
        if token in ("ask", "live", "view"):
            out["question"] = True
            if token != "ask":
                out[token] = True
        elif token == "host":
            out["host"] = True
        elif token == "...":
            out["open"] = True
        elif token == ">":
            require(target is not out["answer"], "Two answers in one declaration")
            target = out["answer"]
        else:
            entry = field(token)
            require(entry["name"] not in [e["name"] for e in target], f"Duplicate field {token}")
            target.append(entry)
    return out


def modules():
    for mod in json.loads((ROOT / "UnrealExtendedSQLGameplay.uplugin").read_text(encoding="utf-8"))["Modules"]:
        if mod.get("Type", "Runtime") != "Runtime":
            continue
        module = mod["Name"]
        yield module, re.sub(r"(?<!^)([A-Z])", r"_\1", module.removeprefix("ExtendedSQL")).lower()


def operations():
    """Every registered operation by name, with its feature and declaration. A declaration may be missing."""
    found, events = {}, {}
    for module, feature in modules():
        for path in sorted((ROOT / "Source" / module / "Private").glob("*.cpp")):
            if path.name.endswith("Tests.cpp"):
                continue
            code = path.read_text(encoding="utf-8")
            for owner, action, _, text in REGISTER.findall(code):
                require(owner == feature, f"{path.name} registers {action} for {owner}")
                require(action not in found, f"{action} is registered twice")
                found[action] = dict(feature=feature, module=module, declared=bool(text), **declaration(literal(text)))
            for owner, text in EVENTS.findall(code):
                require(owner == feature, f"{path.name} declares events for {owner}")
                for token in literal(text).split():
                    # quest_done:quest says that the subject of this event is the ID of a quest, item_gained=item*count that its
                    # field "item" is the subject and "count" the amount.
                    head, _, amount = token.partition("*")
                    head, _, about = head.partition("=")
                    event, _, subject = head.partition(":")
                    require(all(name(part) == part for part in (event, subject, about, amount) if part), f"Invalid event {token}")
                    require(event not in events, f"Event {event} is declared twice")
                    events[event] = dict(feature=feature, subject=subject or about, fields={k: v for k, v in (("subject", about), ("amount", amount)) if v})
    return found, events
