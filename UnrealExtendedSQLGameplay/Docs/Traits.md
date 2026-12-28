# Shared typed traits

Rules stores a versioned schema per trait key. The same descriptor applies to any listed owner type. The host binds a trusted owner ID and chooses the permitted template.

## Register and resolve

```json
{"do":[
  {"do":"rule_trait_register","trait":"equipment","version":1,"owners":["item","building"],"fields":{
    "durability":{"type":"int","default":50,"min":0,"max":100},
    "stats":{"type":"struct","fields":{"bonus":{"type":"real","default":1},"active":{"type":"bool","default":false}}}
  }},
  {"do":"rule_trait_template","trait":"equipment","template":"base","values":{"stats":{"bonus":1.5}}},
  {"do":"rule_trait_template","trait":"equipment","template":"rare","parent":"base","values":{"stats":{"active":true}}},
  {"do":"rule_trait_set","trait":"equipment","owner_type":"item","owner":"sword","template":"rare","values":{"durability":90}}
]}
```

A read returns `values`, `sources`, `fields`, `trait` and `version`. The example resolves a 90-point sword with a 1.5 bonus from `base` and the active flag from `rare`. Use `rule_trait_resolve` in place of the set action for an unsaved trial. `rule_trait_read` takes the trait, owner type and owner ID. Setting an instance replaces all its overrides, and `rule_trait_remove` deletes it. Every instance is a record of its own. Template edits check all dependent records before committing. An instance of an older version is upgraded when somebody reads or changes it. Register a trait with `"visible":"host"` to refuse the questions of players about it.

Fields accept `int`, `real`, `bool`, `text`, `id` or nested `struct`. Use `choices` for a fixed list of string or ID references. Omit `required` for required fields. Set it to false for optional leaves. Numeric bounds are inclusive. IDs and field names use flat snake case. Schemas allow eight nested levels and 128 members per object. Inheritance allows sixteen parents. Unknown fields, wrong types, inheritance cycles and unresolved required values block publication.

## Upgrade

Register the complete next schema and its top-level rename map together. This moves stored overrides and preserves template provenance.

```json
{"do":"rule_trait_register","trait":"equipment","version":2,"owners":["item","building"],"renames":{"durability":"wear"},"fields":{
  "wear":{"type":"int","default":50,"min":0,"max":100},
  "stats":{"type":"struct","fields":{"bonus":{"type":"real","default":1},"active":{"type":"bool","default":false}}}
}}
```

An old incoming instance may carry its original `version`. The resolver replays up to 64 upgrade maps. Renames with occupied destinations, failed validation and downgrades refuse the plan. Preserve the original external draft if a schema has unknown fields. Non-rename transformations and cross-catalog reference resolution belong to the project import step.

## Reflected data

Pass the receipt output to **Resolved Trait Record** with the expected key and schema version, then **Map SQL Row to Struct**. The native equivalent is `UESGTraits::Read(Output, TEXT("equipment"), 2, Value, Error, Options)`. This reuses [Extended SQL mapping](../../UnrealExtendedSQL/Mapping.md), including persisted field overrides for cooked builds. Nested objects map through JSON text. See the [migration and mapping test](../Source/ExtendedSQLRules/Private/ESGTraitsTests.cpp).
