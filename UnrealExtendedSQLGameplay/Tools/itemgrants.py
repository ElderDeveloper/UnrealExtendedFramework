"""Check the item/effect links and named slots in a gameplay plan document."""
from esql_source import name, require


def _id(value, path):
    try:
        return name(value)
    except ValueError as error:
        raise ValueError(f"{path} expected a literal ID") from error


def _ids(row, key, path):
    values = row.get(key, [])
    require(isinstance(values, list), f"{path}.{key} expected a list")
    result = set()
    for index, value in enumerate(values):
        field = f"{path}.{key}[{index}]"
        token = _id(value, field)
        require(token not in result, f"{field} duplicate {token}")
        result.add(token)
    return result


def _grant_error(effect):
    # Keep in step with ESGEffects::SupportsItemGrant. A missing stacking
    # policy creates a new member. An empty policy groups by target.
    if effect.get("lifetime") != "endless":
        return "lifetime must be endless"
    if "stacking" not in effect:
        return ""
    policy = effect["stacking"]
    if not isinstance(policy, dict):
        return "stacking must be an object"
    by = policy.get("by", "target")
    numbers = policy.get("numbers", "newest")
    if by not in ("target", "origin", "source", "none") or numbers not in ("newest", "strongest", "equal", "each"):
        return "stacking has an invalid by or numbers policy"
    if by not in ("source", "none") and numbers != "each":
        return "stacking must retain each source (by source, by none or numbers each)"
    return ""


class ItemGrants:
    """Observe declarations in publication order. IDs never resolve across scopes."""

    def __init__(self, features):
        self.features = set(features)
        self.effects = {}
        self.users = {}
        self.slots = {}
        self.kinds = {}
        self.items = {}

    def _publish(self, scope, program, path, batch):
        require(isinstance(program, dict), f"{path} expected an effect definition")
        key = "effect_id" if batch and "effect" not in program else "effect"
        effect = _id(program.get(key), f"{path}.{key}")
        error = _grant_error(program)
        prior = self.users.get((scope, effect))
        require(not prior or not error, f"{path} effect {effect} used by {prior} incompatible grant, {error}")
        self.effects[scope, effect] = path, error
        return effect

    @staticmethod
    def _number(item, value, path):
        """A number, or the place in the item where it stands."""
        if not isinstance(value, dict):
            return
        sources = [key for key in ("state", "trait", "of") if key in value]
        require(len(sources) == 1, f"{path} expected one of state, trait and of")
        fields = item.get("fields")
        if sources[0] == "state" and isinstance(fields, dict):
            declared = fields.get(value["state"])
            require(isinstance(declared, dict) and declared.get("type") in ("int", "real"), f"{path} needs a declared number {value['state']}")
        if sources[0] == "of":
            require(value["of"] in ("quality", "count"), f"{path}.of expected quality or count")

    def _item(self, scope, item, path):
        grants = item.get("gives", [])
        require(isinstance(grants, list), f"{path}.gives expected a list")
        seen = set()
        for i, grant in enumerate(grants):
            field = f"{path}.gives[{i}]"
            require(isinstance(grant, dict), f"{field} expected a grant")
            effect = _id(grant.get("effect"), field + ".effect")
            alias = _id(grant.get("as", effect), field + ".as")
            require(alias not in seen, f"{field}.as duplicate grant {alias}")
            seen.add(alias)
            _ids(grant, "in", field)
            require("effects" in self.features, f"{field}.effect requires Effects")
            for number in ("level", "copies"):
                self._number(item, grant.get(number), f"{field}.{number}")
            for key, value in (grant.get("inputs") or {}).items():
                self._number(item, value, f"{field}.inputs.{key}")
            key = (scope, effect)
            require(key in self.effects, f"{field}.effect missing preceding definition of {effect} in {scope}")
            source, error = self.effects[key]
            require(not error, f"{field}.effect incompatible grant {effect} at {source}, {error}")
            self.users.setdefault(key, field)
        secondary = _ids(item, "also_fills", path)
        require(not secondary or not item.get("slotless"), f"{path}.also_fills conflicts with slotless")
        if isinstance(item.get("item"), str):
            self.items[scope, item["item"]] = _ids(item, "tags", path), secondary

    def _layout(self, scope, bag, path, kind=False):
        entries = bag["slot_names"]
        require(isinstance(entries, list) and len(entries) <= 4096, f"{path}.slot_names expected up to 4096 slots")
        slots = {}
        for i, entry in enumerate(entries):
            field = f"{path}.slot_names[{i}]"
            require(isinstance(entry, dict), f"{field} expected a named slot")
            key = _id(entry.get("name"), field + ".name")
            require(key not in slots, f"{field}.name duplicate slot {key}")
            slots[key] = _ids(entry, "accepts", field)
        if kind and isinstance(bag.get("kind"), str):
            self.kinds[scope, bag["kind"]] = slots
        elif isinstance(bag.get("container"), str):
            self.slots[scope, bag["container"]] = slots

    def _anchor(self, scope, line, path):
        if "slot_name" not in line:
            return
        field = path + ".slot_name"
        require("slot" not in line, f"{field} conflicts with slot")
        key = _id(line["slot_name"], field)
        slots = self.slots.get((scope, line["to"])) if isinstance(line.get("to"), str) else None
        if slots is None:
            return  # An existing save can supply the layout.
        require(key in slots, f"{field} unknown slot {key}")
        if not isinstance(line.get("item"), str) or (scope, line["item"]) not in self.items:
            return
        tags, secondary = self.items[scope, line["item"]]
        require(key not in secondary, f"{field} primary slot {key} cannot also be a secondary slot")
        for slot in [key, *sorted(secondary)]:
            require(slot in slots, f"{field} missing secondary slot {slot}")
            require(not slots[slot] or slots[slot] & tags, f"{field} item tags incompatible with {slot}")

    def visit(self, scope, op, value, path):
        if op == "effect_define":
            self._publish(scope, value, path, False)
        elif op == "effect_compile":
            effects = value.get("effects")
            require(isinstance(effects, list) and 1 <= len(effects) <= 128, f"{path}.effects expected 1..128 entries")
            seen = set()
            for index, program in enumerate(effects):
                entry = f"{path}.effects[{index}]"
                key = self._publish(scope, program, entry, True)
                require(key not in seen, f"{entry}.effect duplicate effect {key}")
                seen.add(key)
        elif op == "item_define":
            self._item(scope, value, path)
        elif op == "item_container_define" and "slot_names" in value:
            self._layout(scope, value, path, True)
        elif op in ("item_container_add", "item_container_set") and "slot_names" in value:
            self._layout(scope, value, path)
        elif op == "item_container_add" and isinstance(value.get("kind"), str) and (scope, value["kind"]) in self.kinds:
            # The places come from the kind of the container.
            if isinstance(value.get("container"), str):
                self.slots[scope, value["container"]] = self.kinds[scope, value["kind"]]
        elif op == "item_move" and isinstance(value.get("moves"), list):
            for index, line in enumerate(value["moves"]):
                if isinstance(line, dict):
                    self._anchor(scope, line, f"{path}.moves[{index}]")
        elif op in ("item_move", "item_give", "item_plan_move"):
            self._anchor(scope, value, path)
