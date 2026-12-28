"""Static checks for host-authored plan rows. Provider-specific gameplay validation stays in Unreal."""
import json
import math

from esql_source import name, require
from itemgrants import ItemGrants
from rulechecks import Evidence, viewer_coverage


def audit(document, registry, keys, sql_rules=None):
    """Return uses by row and JSON path, including typed custom dependency sites."""
    require(isinstance(document, dict) and isinstance(document.get("rows"), list), "Expected an array of rows")
    owners = {verb: key for key in keys for verb in registry[key]["operations"]}
    grants = ItemGrants(keys)
    questions = {verb for key in keys for verb in registry[key]["questions"]}
    declared = {verb: spec for key in keys for verb, spec in registry[key].get("declarations", {}).items()}
    reported = {event for key in keys for event in registry[key].get("events", [])}
    own_events, awaited = set(), {}
    world = set()
    providers = document.get("world_facts", [])
    require(isinstance(providers, list), "world_facts must be an array")
    for i, entry in enumerate(providers):
        require(isinstance(entry, dict) and isinstance(entry.get("name"), str)
                and type(entry.get("version")) is int and 0 < entry["version"] <= 2147483647,
                f"world_facts[{i}] needs a registered name and version")
        token = (name(entry["name"]), entry["version"])
        require(token not in world, f"Duplicate world fact {token}")
        world.add(token)

    seen, used, by_scope = set(), {}, {}
    reserved = {"ask", "do", "when", "version", "at_least", "at_most", "is", "field"}
    types = {"id", "number", "int", "bool", "text"}
    refs = {"item", "fact", "event", "effect", "quest_id", "attribute", "run", "target",
            "container", "owner", "delivery", "job", "line", "skill", "group", "source", "permit"}

    def valid_id(value):
        try:
            return type(value) is str and name(value) == value
        except ValueError:
            return False

    def bound(value):
        # "@name" is filled in by bind, by a member of a group or by the event of a trigger.
        return isinstance(value, str) and value.startswith("@") and len(value) > 1

    def matches(value, kind, params):
        if bound(value):
            return kind != "bool"
        if isinstance(value, str) and value.startswith("$") and not value.startswith("$$"):
            supplied = params.get(value[1:])
            return kind == supplied or (kind, supplied) in {("number", "int"), ("text", "id")}
        if kind == "id":
            return valid_id(value)
        if kind == "bool":
            return type(value) is bool
        if kind == "text":
            return isinstance(value, str) and len(value.encode("utf-16-le")) <= 2048
        if type(value) not in (int, float) or abs(value) > 1.7976931348623157e308 or not math.isfinite(value):
            return False
        return kind == "number" or (kind == "int" and int(value) == value and abs(value) <= 9007199254740991)

    def use(identifier, path):
        used.setdefault(identifier, []).append(path)

    evidence = Evidence(keys, valid_id, matches, use)
    bodies, viewers = {}, {}
    sql = {}
    if sql_rules is not None:
        require(sql_rules.get("version") == 1 and isinstance(sql_rules.get("rules"), list), "Expected generated SQL rules")
        for rule in sql_rules["rules"]:
            key = rule.get("query", rule.get("command"))
            require(valid_id(key) and key not in sql and key not in owners, f"Invalid or duplicate SQL rule {key}")
            sql[key] = rule

    def named_call(value, path, kind, variables=None):
        require(isinstance(value, dict), f"{path} expected a named call")
        key = value.get(kind)
        require(valid_id(key) and key in sql and kind in sql[key], f"{path}.{kind} unknown SQL {kind} {key}")
        spec = sql[key]
        use(key, f"{path}.{kind}")
        require(type(value.get("version")) is int and value["version"] == spec["version"], f"{path}.version stale {key}")
        require(spec["scope"] in ("*", row["scope"]), f"{path} wrong scope for {key}")
        caller = value.get("caller", "rules") if kind == "query" else "rules"
        require(caller in keys and caller in spec["callers"], f"{path}.caller unauthorized for {key}")
        editable = set(spec["parameters"]) - spec["bind"].keys()
        supplied = value.get("params")
        require(isinstance(supplied, dict), f"{path}.params required")
        for field in sorted(editable):
            member = supplied.get(field)
            position = f"{path}.params.{field}"
            if field in spec["choices"]:
                require(member in spec["choices"][field], f"{position} unknown catalog choice {member}")
                use(member, position)
            else:
                require(matches(member, "int", variables or {}), f"{position} expected an exact integer")
        extra = sorted(set(supplied) - editable)
        require(not extra, f"{path}.params private or unknown {extra}")
        return caller

    # A supplied field list closes that namespace. Unspecified fields may be
    # resolved by the world at runtime (an existing owner, for example).
    catalog = document.get("references", {})
    require(isinstance(catalog, dict), "references must map field names to lists of IDs")
    allowed = {}
    for field, names in catalog.items():
        require(field in refs and isinstance(names, list) and all(map(valid_id, names))
                and len(names) == len(set(names)), f"references.{field} expected unique stable IDs")
        allowed[field] = set(names)

    def extension_budget(body, path):
        # Same per-definition budget as ESG::Extensions::Check. Payload
        # members and array entries count even when they contain no calls.
        pending, remaining = [(body, 0)], 1024
        while pending:
            value, depth = pending.pop()
            remaining -= 1
            require(depth <= 32 and remaining >= 0, f"{path} exceeds the definition budget")
            if isinstance(value, (dict, list)):
                children = value.values() if isinstance(value, dict) else value
                require(len(pending) + len(children) <= remaining, f"{path} exceeds the definition budget")
                pending.extend((child, depth+1) for child in children)

    def names(value, path, known):
        """A misspelled field of a branch or an operator would otherwise be ignored without a word."""
        extra = sorted(k for k in value if k not in known and not k.startswith("_"))
        require(not extra, f"{path} unknown fields {extra}")

    def condition(value, path, params, depth=0, count=None):
        if count is None:
            count = [0]
        count[0] += 1
        require(depth <= 16 and count[0] <= 128, f"{path} exceeds the condition budget")
        if isinstance(value, list):
            parts = value
        else:
            require(isinstance(value, dict) and len({"ask", "all", "any", "not", "chance", "each"}.intersection(value)) == 1
                    and "do" not in value, f"{path} expected one condition operator")
            if "chance" in value:
                odds = value["chance"]
                require(type(odds) in (int, float) and 0 <= odds <= 1, f"{path}.chance expected a number from 0 to 1")
                require(set(value) <= {"chance", "slot"} and ("slot" not in value or valid_id(value["slot"])),
                        f"{path}.slot expected ID")
                return
            for operator in ("all", "any", "not"):
                if operator in value:
                    names(value, path, {operator})
            if "each" in value:
                names(value, path, {"each", "group", "members", "every", "empty", "at_least", "at_most", "is"})
                require(("group" in value) != ("members" in value), f"{path} expected a group or members")
                every = value.get("every") is True
                require(every == ("empty" in value) and every != bool({"at_least", "at_most", "is"}.intersection(value)),
                        f"{path} expected every with empty, or a count")
                return condition(value["each"], path + ".each", params, depth+1, count)
            if "not" in value:
                return condition(value["not"], path + ".not", params, depth+1, count)
            if "ask" in value:
                bounds = {}
                op = value["ask"]
                kind = None
                if isinstance(op, str):
                    if op.startswith("custom_") or op == "rule_group" and value.get("field", "value") == "value":
                        kind = "bool"
                    elif op in ("rule_read", "rule_fact", "rule_count", "rule_total", "rule_now") or (
                            op == "rule_group" and value.get("field") == "count"):
                        kind = "number"
                if kind and "is" in value:
                    choices = value["is"] if isinstance(value["is"], list) else [value["is"]]
                    for choice in choices:
                        require(matches(choice, kind, params or {}), f"{path}.is expected {kind}")
                if kind == "bool":
                    require("at_least" not in value and "at_most" not in value, f"{path} invalid boolean bound")
                if kind == "number":
                    require(bool({"at_least", "at_most", "is"}.intersection(value)), f"{path} missing comparison")
                for key in ("at_least", "at_most"):
                    if key not in value:
                        continue
                    bound = value[key]
                    where = f"{path}.{key}"
                    if isinstance(bound, dict):
                        require("ask" in bound and not {"all", "any", "not", "is", "at_least", "at_most"}.intersection(bound),
                                f"{where} expected a question without comparisons")
                        for scale in {"times", "plus"} & bound.keys():
                            require(matches(bound[scale], "number", params or {}), f"{where}.{scale} expected number")
                    else:
                        require(matches(bound, "number", params or {}), f"{where} expected number or question")
                        if type(bound) in (float, int):
                            bounds[key] = bound
                if len(bounds) == 2:
                    require(bounds["at_least"] <= bounds["at_most"], f"{path}.at_most below lower bound")
                return
            key = "all" if "all" in value else "any"
            path += "." + key
            parts = value[key]
            require(isinstance(parts, list), f"{path} expected list")
        for i, child in enumerate(parts):
            condition(child, f"{path}[{i}]", params, depth+1, count)

    def actions(steps, path):
        require(isinstance(steps, list) and len(steps) < 256, f"{path} expected a bounded action list")
        for i, step in enumerate(steps):
            where = f"{path}[{i}]"
            require(isinstance(step, dict), f"{where} expected an action or a branch")
            if "when" in step and step.get("do") not in ("rule_evaluate", "rule_explain"):
                require("do" not in step and isinstance(step.get("then"), list), f"{where}.then expected branch actions")
                names(step, where, {"when", "then", "else"})
                if "else" in step:
                    require(isinstance(step["else"], list), f"{where}.else expected branch actions")
            else:
                require(isinstance(step.get("do"), str), f"{where}.do expected a literal operation name")

    def arguments(op, value, path, params, question, root):
        """The arguments that the native module declares, as the runtime checks them before a plan starts."""
        spec = declared.get("rule_read" if question and op == "rule_fact" else op)
        if not spec:
            return
        known = {entry["name"]: entry for entry in spec["arguments"]}
        common = {"ask", "is", "at_least", "at_most", "field", "times", "plus"} if question else {"do", "when"}
        if root:
            common |= {"bind", "sql_reads"}
        extra = sorted(k for k in value if k not in common and k not in known and not k.startswith("_"))
        require(spec["open"] or not extra, f"{path} unknown arguments {extra}")
        for label, entry in known.items():
            where = f"{path}.{label}"
            if label not in value:
                require(entry["optional"], f"{where} missing")
                continue
            arg, kind = value[label], entry["type"]
            if isinstance(arg, str) and (bound(arg) or params and arg.startswith("$")):
                continue
            if kind == "choice":
                require(arg in entry["choices"], f"{where} expected one of {', '.join(entry['choices'])}")
            elif kind == "ids":
                require(isinstance(arg, list) and all(bound(x) or valid_id(x) for x in arg) and len(set(arg)) == len(arg),
                        f"{where} expected a list of different IDs")
            elif kind == "steps":
                actions(arg, where)
            elif kind == "condition":
                condition(arg, where, params)
            elif kind == "count":
                require(matches(arg, "int", params or {}) and arg > 0, f"{where} expected a positive integer")
            elif kind in ("object", "array"):
                require(isinstance(arg, dict if kind == "object" else list), f"{where} expected {kind}")
            elif kind == "text":
                require(isinstance(arg, str), f"{where} expected text")
            elif kind != "any":
                require(matches(arg, kind, params or {}), f"{where} expected {kind}")

    def visit(value, path, params, depth=0):
        require(depth <= 64, f"{path} exceeds the JSON depth limit")
        if isinstance(value, list):
            for i, child in enumerate(value):
                visit(child, f"{path}[{i}]", params, depth+1)
            return
        if not isinstance(value, dict):
            if isinstance(value, str) and value.startswith("$") and not value.startswith("$$") and params is not None:
                require(value[1:] in params, f"{path} has an unbound argument {value}")
            return
        slot = "ask" if "ask" in value else "do"
        op = value.get(slot)
        require(not ("ask" in value and "do" in value), f"{path} mixes an action and a question")
        if "when" in value and ("do" in value or "then" in value):
            condition(value["when"], path + ".when", params)
        if "when" in value and "then" in value:
            for arm in ("then", "else"):
                if arm in value:
                    actions(value[arm], path + "." + arm)
        if slot == "do" and isinstance(op, list):
            names(value, path, {"do", "when", "bind"} | ({"sql_reads"} if depth == 0 else set()))
            actions(op, path + ".do")
        elif slot in value:
            where = f"{path}.{slot}"
            require(valid_id(op), f"{where} expected a literal operation name")
            use(op, where)
            if op.startswith("custom_"):
                version = value.get("version")
                require(type(version) is int and (op, version) in custom, f"{where} unknown {op} version {version}")
                kind, signature = custom[op, version]
                require(slot == kind, f"{where} wrong call kind for {op}")
                for key, expected in signature.items():
                    require(matches(value.get(key), expected, params or {}), f"{path}.{key} expected {expected}")
                extra = set(value) - reserved - signature.keys()
                require(not extra, f"{path} unexpected arguments {sorted(extra)}")
            else:
                require(op in owners, f"{where} unavailable operation {op}")
                require(slot != "ask" or op in questions, f"{where} {op} is not a question")
                require(op not in {"rule_plan", "rule_branch"}, f"{where} internal handler")
                grants.visit(row["scope"], op, value, path)
                if op == "effect_settle":
                    steps = value.get("steps")
                    require(isinstance(steps, list) and 1 <= len(steps) <= 64,
                            f"{path}.steps expected 1..64 ordered effect entries")
                    for index, step in enumerate(steps):
                        target = f"{path}.steps[{index}]"
                        require(isinstance(step, dict) and step.get("do") in ("effect_apply", "effect_hit")
                                and not {"when", "ask", "then", "else"}.intersection(step),
                                f"{target} expected a direct effect_apply or effect_hit")
                        require(matches(step.get("owner"), "id", params or {}), f"{target}.owner expected owner ID")
                        if "generation" in step:
                            generation = step["generation"]
                            require(matches(generation, "int", params or {}) and
                                    (isinstance(generation, str) or generation >= 0),
                                    f"{target}.generation expected a nonnegative integer")
                        if step["do"] == "effect_apply":
                            require(matches(step.get("effect"), "id", params or {}), f"{target}.effect expected effect ID")
                        else:
                            require(matches(step.get("attribute"), "id", params or {}),
                                    f"{target}.attribute expected attribute ID")
                            require(matches(step.get("amount"), "number", params or {}),
                                    f"{target}.amount expected a number")
                if op == "rule_register_event":
                    require(depth == 0 and "when" not in value, f"{path} declare each event type in an unconditional row")
                evidence.visit(row["scope"], op, value, path, params)
                if op == "rule_command":
                    named_call(value, path, "command", params)
                if op == "rule_scalar":
                    token = value.get("key")
                    require(valid_id(token) and token in samples, f"{path}.key unknown SQL read {token}")
                    require(samples[token] == "rules", f"{path}.key SQL read reserved for another caller")
                if op in ("rule_evaluate", "rule_explain"):
                    require("when" in value, f"{path}.when missing condition")
                if op == "rule_world":
                    version = value.get("version")
                    fact = value.get("name")
                    require(valid_id(fact) and type(version) is int and (fact, version) in world,
                            f"{path}.name unknown world fact {fact} version {version}")
                    require(matches(value.get("target"), "id", params or {}), f"{path}.target expected id")
                    use(fact, f"{path}.name")
                if op in {"rule_fact", "rule_read", "rule_check", "rule_change"}:
                    key = value.get("key", value.get("fact"))
                    require(matches(key, "id", params or {}), f"{path}.key expected fact ID")
                    if "key" in value:
                        use(key, f"{path}.key")
                    for field in {"min", "max", "add", "value"} & value.keys() | ({"amount"} if op == "rule_change" else set()):
                        require(matches(value.get(field), "int", params or {}), f"{path}.{field} expected int")
                arguments(op, value, path, params, slot == "ask", depth == 0)
                if op == "rule_emit" and valid_id(value.get("event")):
                    require(value["event"] not in reported, f"{path}.event {value['event']} is reported by a feature")
                    own_events.add(value["event"])
                if op == "rule_trigger" and valid_id(value.get("event")):
                    awaited.setdefault(value["event"], f"{path}.event")
            if slot == "ask":
                require(not {"all", "any", "not", "chance", "each"}.intersection(value), f"{path} mixed conditions")

        if op == "rule_define":
            require(depth == 0, f"{path} place each definition in its own row before use")
            label, version, signature = value.get("name"), value.get("version"), value.get("params")
            require(valid_id(label) and label.startswith("custom_") and len(label) > 7, f"{path}.name expected custom_ ID")
            require(type(version) is int and 0 < version <= 2147483647 and (label, version) not in custom,
                    f"{path}.version invalid or duplicate")
            require(isinstance(signature, dict) and len(signature) <= 32, f"{path}.params invalid signature")
            for key, kind in signature.items():
                require(valid_id(key) and key not in reserved and isinstance(kind, str) and kind in types,
                        f"{path}.params.{key} invalid argument")
            require(("condition" in value) != ("actions" in value), f"{path} expected one definition body")
            field = "actions" if "actions" in value else "condition"
            extension_budget(value[field], path + "." + field)
            if "actions" in value:
                body = value["actions"]
                require(isinstance(body, list) and 1 <= len(body) <= 64 and all(
                    isinstance(x, dict) and ("do" in x or "when" in x) for x in body), f"{path}.actions invalid list")
                actions(body, f"{path}.actions")
                visit(body, f"{path}.actions", signature, depth+1)
                custom[label, version] = ("do", signature)
            else:
                body = value["condition"]
                require(isinstance(body, dict) and len({"ask", "all", "any", "not", "chance", "each"}.intersection(body)) == 1,
                        f"{path}.condition invalid question")
                condition(body, f"{path}.condition", signature)
                visit(body, f"{path}.condition", signature, depth+1)
                custom[label, version] = ("ask", signature)
                scoped_bodies[label, version] = body
            return
        for key, child in value.items():
            if (op == "rule_register_event" and key == "fields") or (op == "rule_note" and key == "payload"):
                continue  # Typed scalar data, never an executable nested plan.
            if key in allowed and isinstance(child, str) and not (params and child.startswith("$") and child[1:] in params):
                require(child in allowed[key], f"{path}.{key} unresolved {key} {child}")
            if key in refs and valid_id(child):
                use(child, f"{path}.{key}")
            visit(child, f"{path}.{key}", params, depth+1)

    for i, row in enumerate(document["rows"]):
        require(isinstance(row, dict) and valid_id(row.get("id")), f"rows[{i}].id invalid row")
        label = row["id"]
        require(label not in seen, f"Duplicate plan row {label}")
        seen.add(label)
        require(row.get("runs_on") == "server", f"{label}.runs_on requires server authority")
        require(valid_id(row.get("scope")), f"{label}.scope expected a stable scope ID")
        custom = by_scope.setdefault(row["scope"], {})
        scoped_bodies = bodies.setdefault(row["scope"], {})
        plan = row.get("plan")
        require(isinstance(plan, dict) and "do" in plan, f"{label}.plan expected a plan")
        canonical = json.dumps(plan, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
        require(len(canonical.encode("utf-16-le")) <= 2 * 131072, f"{label}.plan exceeds the input limit")
        samples = {}
        if "sql_reads" in plan:
            reads = plan["sql_reads"]
            require(isinstance(reads, dict) and 1 <= len(reads) <= 16, f"{label}.plan.sql_reads expected 1..16 reads")
            for token, query in reads.items():
                path = f"{label}.plan.sql_reads.{token}"
                require(valid_id(token), f"{path} invalid SQL key")
                samples[token] = named_call(query, path, "query")
        visit(plan, label + ".plan", None)
        if "viewer" in row:
            viewers[label] = viewer_coverage(row, scoped_bodies, valid_id)
    result = {"rows": len(seen), "definitions": sum(map(len, by_scope.values())), "uses": used}
    # Native code of the project may emit it too, so this is a hint and no error.
    unknown = {event: path for event, path in sorted(awaited.items()) if event not in reported and event not in own_events}
    if unknown and reported:
        result["unknown_events"] = unknown
    if viewers:
        result["viewers"] = viewers
    return result
