"""Check authored evidence and the coverage of explicit, host-supplied watch policies."""
import json

from esql_source import require


def _identity(value):
    # JSON booleans must not collide with numbers. Unreal reads JSON numbers as doubles.
    if isinstance(value, dict):
        return ("object", tuple((k, _identity(v)) for k, v in sorted(value.items())))
    if isinstance(value, list):
        return ("array", tuple(map(_identity, value)))
    if type(value) in (int, float):
        return ("number", float(value))
    return (type(value), value)


def _bind(value, args):
    if isinstance(value, str) and value.startswith("$"):
        return value[1:] if value.startswith("$$") else args[value[1:]]
    if isinstance(value, list):
        return [_bind(v, args) for v in value]
    if isinstance(value, dict):
        return {k: _bind(v, args) for k, v in value.items()}
    return value


def _member(value, name):
    """One member of a group in a condition. An inner loop keeps a member of its own."""
    if value == "@member":
        return name
    if isinstance(value, list):
        return [_member(v, name) for v in value]
    if isinstance(value, dict):
        return {k: v if k == "each" else _member(v, name) for k, v in value.items()}
    return value


def viewer_coverage(row, bodies, valid_id):
    label, policy = row["id"], row["viewer"]
    where = label + ".viewer"
    require(isinstance(policy, dict) and valid_id(policy.get("issuer")), f"{where}.issuer expected viewer ID")
    require(set(policy) <= {"issuer", "grants", "require_complete"}
            and type(policy.get("require_complete", False)) is bool, f"{where} invalid policy")
    grants = policy.get("grants")
    require(isinstance(grants, list) and len(grants) <= 128, f"{where}.grants expected up to 128 questions")
    approved, used, gaps = {}, set(), []
    remaining = 131072
    for i, grant in enumerate(grants):
        path = f"{where}.grants[{i}]"
        require(isinstance(grant, dict) and valid_id(grant.get("ask")) and "do" not in grant,
                f"{path} expected an exact question")
        text = json.dumps(grant, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
        remaining -= len(text.encode("utf-16-le")) // 2
        require(remaining >= 0, f"{path} exceeds the viewer grant budget")
        key = _identity(grant)
        require(key not in approved, f"{path} duplicate grant")
        approved[key] = path

    # Include both sides of every comparison and all alternatives. The actual
    # three-valued result can be known even when one of the alternatives is hidden.
    nodes = 0

    def walk(value, path, depth):
        nonlocal nodes
        nodes += 1
        require(nodes <= 128 and depth <= 16, f"{path} exceeds the expanded viewer condition budget")
        if isinstance(value, list):
            for i, member in enumerate(value):
                walk(member, f"{path}[{i}]", depth+1)
            return
        if "ask" not in value:
            op = next(k for k in ("not", "all", "any", "each", "chance") if k in value)
            if op == "chance":
                return  # A viewer learns the odds, never the draw.
            if op == "each":
                if "group" in value:
                    # The roster is a question of its own. Its members decide which further questions follow.
                    walk(dict(ask="rule_members", group=value["group"], field="count"), path + ".group", depth+1)
                    return
                for member in value["members"]:
                    walk(_member(value["each"], member), f"{path}.each[{member}]", depth+1)
            elif op == "not":
                walk(value[op], path + ".not", depth+1)
            else:
                for i, child in enumerate(value[op]):
                    walk(child, f"{path}.{op}[{i}]", depth+1)
            return
        key, op = _identity(value), value["ask"]
        if key in approved:
            used.add(key)
        reason = None
        if op in ("effect_check", "effect_child", "effect_calculation", "rule_scalar"):
            reason = "unavailable_on_watch"
        elif op == "rule_total" and value.get("holder", policy["issuer"]) != policy["issuer"]:
            reason = "private_holder"
        elif key not in approved:
            reason = "missing_grant"
        if reason:
            gaps.append(dict(path=path, reason=reason))
        if op.startswith("custom_"):
            body = bodies[op, value["version"]]
            walk(_bind(body, value), path + "." + op + ".condition", depth+1)
        for field in ("at_least", "at_most"):
            if isinstance(value.get(field), dict):
                walk(value[field], path + "." + field, depth+1)

    condition = row["plan"].get("when")
    require(isinstance(condition, dict), f"{label}.plan.when expected an object for a viewer watch")
    walk(condition, label + ".plan.when", 0)
    for key, path in approved.items():
        require(key in used, f"{path} grant does not match a question")
    if policy.get("require_complete") and gaps:
        raise ValueError(f"{gaps[0]['path']} {gaps[0]['reason']} for {where}")
    return dict(complete=not gaps, gaps=gaps)


class Evidence:
    """Each scope declares event types before the first reference in its plans."""

    def __init__(self, keys, valid_id, matches, use):
        self.keys, self.valid_id, self.matches, self.use = keys, valid_id, matches, use
        self.types = {}

    def visit(self, scope, op, value, path, params):
        if op == "rule_emit":
            require(value.get("event") != "rule_noted", f"{path}.event reserved by rule_note")
        if op not in ("rule_register_event", "rule_note", "rule_total"):
            return
        name = value.get("type")
        require(self.valid_id(name), f"{path}.type expected a literal event type")
        self.use(name, path + ".type")
        key = scope, name
        version = value.get("version")
        require(type(version) is int and 0 < version <= 2147483647, f"{path}.version invalid event version")
        kinds = dict(integer="int", boolean="bool", id="id", text="text")
        if op == "rule_register_event":
            require(key not in self.types, f"{path}.type duplicate event type {name}")
            for field in ("unit", "subject_kind", "producer"):
                require(self.valid_id(value.get(field)), f"{path}.{field} expected ID")
            require(value["producer"] in self.keys, f"{path}.producer unavailable feature")
            require(value.get("credit") in ("actor", "roster"), f"{path}.credit expected actor or roster")
            fields = value.get("fields")
            require(isinstance(fields, dict) and len(fields) <= 32, f"{path}.fields expected up to 32 fields")
            for field, kind in fields.items():
                require(self.valid_id(field) and isinstance(kind, str) and kind in kinds,
                        f"{path}.fields.{field} invalid event field")
            self.types[key] = value
            return
        spec = self.types.get(key)
        require(spec is not None, f"{path}.type unknown event type {name}")
        require(version == spec["version"], f"{path}.version stale event version")

        def check(field, kind, lower=None, upper=9007199254740991):
            arg = value.get(field)
            require(self.matches(arg, kind, params or {}), f"{path}.{field} expected {kind}")
            if lower is not None and type(arg) in (int, float):
                require(lower <= arg <= upper, f"{path}.{field} outside allowed range")

        if "subject" in value:
            check("subject", "id")
        if op == "rule_total":
            require(value.get("unit") == spec["unit"], f"{path}.unit mismatched event unit")
            require(value.get("measure") in ("quantity", "signed", "events"), f"{path}.measure invalid measure")
            require(value.get("select") in ("all", "none", "one"), f"{path}.select invalid selection")
            require(("subject" in value) == (value["select"] == "one"), f"{path}.subject incompatible selection")
            if "holder" in value:
                check("holder", "id")
            for field in ("from_seq", "through"):
                if field in value:
                    check(field, "int", 0)
            return
        require(spec["producer"] == "rules", f"{path}.type owned by {spec['producer']}")
        check("occurrence", "id")
        check("ordinal", "int", 0, 2147483647)
        check("quantity", "int", 1)
        check("delta", "int")
        if "cause" in value:
            check("cause", "id")
        if spec["credit"] == "roster":
            members = value.get("roster")
            require(isinstance(members, list) and 1 <= len(members) <= 32, f"{path}.roster expected 1..32 IDs")
            for i, member in enumerate(members):
                require(self.matches(member, "id", params or {}), f"{path}.roster[{i}] expected ID")
        else:
            require("roster" not in value, f"{path}.roster requires roster credit")
        payload = value.get("payload")
        require(isinstance(payload, dict), f"{path}.payload expected object")
        for field, kind in spec["fields"].items():
            arg = payload.get(field)
            valid = (kind == "text" and isinstance(arg, str) and (params is None or not arg.startswith("$")))
            require(valid or self.matches(arg, kinds[kind], params or {}), f"{path}.payload.{field} expected {kind}")
        extra = sorted(payload.keys() - spec["fields"].keys())
        require(not extra, f"{path}.payload unexpected fields {extra}")
        size = len(json.dumps(payload, ensure_ascii=False, separators=(",", ":"), allow_nan=False).encode("utf-8"))
        require(size <= 4096, f"{path}.payload exceeds 4096 bytes")
