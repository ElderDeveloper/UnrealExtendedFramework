"""The text of a contract that an editor writes. Both editors write the same bytes."""
import json

from esql_source import encoded, parse, require

# Members in the order for people. Others follow as they were.
ORDER = ("id", "version", "mode", "node", "row", "cardinality", "budget", "parameters", "columns", "expect_rows", "refused_as")
BUDGET = ("class", "max_rows", "max_steps", "fixtures")
PIN = ("id", "name", "alias", "member", "type", "pin", "default", "max_bytes")


def ordered(value, order):
    require(isinstance(value, dict), "Expected an object in the contract")
    return {k: plain(value[k]) for k in (*(k for k in order if k in value), *(k for k in value if k not in order))}


def plain(value):
    """Numbers as JSON.stringify writes them. JavaScript has no 1.0."""
    if isinstance(value, dict):
        return {k: plain(v) for k, v in value.items()}
    if isinstance(value, list):
        return [plain(v) for v in value]
    return int(value) if type(value) is float and value.is_integer() and abs(value) < 1e21 else value


def contract_text(contract, old=None):
    """A handwritten contract with two spaces per level. One that says the same keeps its bytes."""
    if old is not None and encoded(plain(parse(old))) == encoded(plain(contract)):
        return old
    result = ordered(contract, ORDER)
    if "budget" in result:
        result["budget"] = ordered(result["budget"], BUDGET)
    for part in ("parameters", "columns"):
        if part in result:
            result[part] = [ordered(pin, PIN) for pin in result[part]]
    return json.dumps(result, ensure_ascii=False, indent=2) + "\n"


def do_contract_text(s):
    """A contract that nobody has saved, as the file that an export writes."""
    return dict(text=contract_text(s.req["contract"]))
