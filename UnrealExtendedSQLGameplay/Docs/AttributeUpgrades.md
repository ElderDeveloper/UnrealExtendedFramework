# Upgrading saved attributes

Two ways lead saved owners to new definitions.

* **Sets of the catalog.** `attribute_define` with a higher `version` says what changed. Every owner that was added with `set` follows when the world opens. This is the normal way, see [Sets](Attributes.md#sets).
* **`attribute_sync`** moves one owner with exact instructions. Use it for owners that were added without a set, for sets that come from somewhere else, and when the definition is missing.

Both keep the owner, its generation, its bonuses and what it has earned. Neither reports hits, losses or rewards. Try the plan with `bPreview=true` first.

## Move one owner

The owner is at revision 4 and holds attack, max_health, health and obsolete.

```json
{
  "do":"attribute_sync", "owner":"hero", "generation":1, "owner_revision":4,
  "set":"warrior", "schema":1, "fold":2, "from":0, "version":1,
  "rename":{"attack":"power"}, "retire":["obsolete"],
  "attributes":{
    "power":{"amount":120},
    "max_health":{"amount":200},
    "health":{"kind":"pool","minimum":30,"scale":10,"cap_id":"max_health","when_cap_changes":"keep_share"},
    "luck":{"amount":-1,"whole":true}
  }
}
```

* Send everything that the owner shall hold. What is missing must be in `retire` or `rename`, otherwise the plan is refused. New attributes start at their default.
* A value keeps the difference to its old default: 115 with a default of 100 becomes 135 with a default of 120. If an old save does not know the default, send it in `originals`, by old name. Without it the answer is `unknown_default`.
* A pool keeps its amount or its share, as its new definition says. 25 of 0 to 100 becomes 72.5 of 30 to 200 with `keep_share`.
* A value may become a derived one. Back again it starts at its default.
* Bonuses keep their source, key and order. Those of a retired attribute leave. Settle frozen effects first that still use a name you retire.
* A reservation follows its pool to a new name and into the units of a new `scale`. If all its pools retire, it ends with `attribute_released`.
* Versions rise by one, starting with `from:0`. Schema is 1, fold is 2. The same request again answers `changed:false`, a different one for the same version `upgrade_conflict`.
* The first application needs the current `owner_revision`. If somebody was faster, read again. The next request may hold the whole answer of the last one.

Several owners that must move together go into one plan. For a very large world, build and check a copy first and switch the profile then.

## When a definition is missing

A mod is gone, or a file did not load. Leave out `attributes` and send `missing:true` with the rest. The owner is put aside: reading, changing and removing it answers `missing_set`, its effects pause, whoever reads from it has no number, and all other owners go on. Reservations can still be released, and sources taken back. When the set is back, send the same target version with its attributes and the owner revision from that answer. If it never comes back, the host gives the owner up with `attribute_remove` and `discard:true`.

## Values of another system

A field with a provider needs the present contract in the request, for example `"providers":{"meter":{"version":2,"action":"meter_confirm"}}` for `{"writer":"external","provider":"meter","provider_version":2}`. The action must belong to that provider. To give a field another writer or provider, name the old one in `transfer_from`, under the old or the new name of the field. A changed external provider or version starts a new binding: the value and its readers are unavailable until the next confirmation, and answers for the old binding are refused.

A pool cannot become a value, and a unit cannot change. Convert such numbers with your own plan.

## Fame of the players becomes Fame of the shop

```json
{"do":"attribute_fame_migrate","migration":"fame_world","version":1,
 "shop":"shop","players":["alice","bob"]}
```

The shop gets the highest base among its own and those of the players, once per `migration`, and emits `shop_fame_changed` if it rises. Bonuses do not count: a player with 12 who shows 35 brings 12. Send `character_import:true` for a character that joins another world, then nothing happens.

## Tests

[ESGAttributeUpgradeTests](../Source/ExtendedSQLAttributes/Private/ESGAttributeUpgradeTests.cpp) covers refusal in the middle, preview, reopening, missing sets and providers. With `-ESGAttributeDefs=<file>` the [catalog comparison](../Source/ExtendedSQLAttributes/Private/ESGAttributeUpgradeProjectTests.cpp) moves every set of your own project in memory and compares each value. The file holds `mapping` from original to flat names, and `sets` with the numbers of each set under their original names. Without it the test reports a skip.
