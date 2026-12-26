# Upgrading saved attributes

Use `attribute_sync` from a trusted host plan at a loading barrier. Authorize the destination set, establish the provider registry and pause normal writes first. A successful sync retains the owner generation and advances its revision once. It suppresses normal hit, loss and reward events. The host can preview the complete plan with `ESG::Submit` and `bPreview=true`.

## Changing a set

This example starts from a generation-one owner at revision four with attack, max_health, health and obsolete. Its previously unversioned set becomes version one.

```json
{
  "do":"attribute_sync", "owner":"hero", "generation":1, "owner_revision":4,
  "set":"warrior", "schema":1, "fold":2, "from":0, "version":1,
  "rename":{"attack":"power"}, "retire":["obsolete"],
  "attributes":{
    "power":{"amount":120},
    "max_health":{"amount":200},
    "health":{"kind":"pool","minimum":30,"scale":10,"cap_id":"max_health","when_cap_changes":"keep_share"},
    "sentinel":{"amount":-1,"whole":true},
    "zero":{"amount":0}
  }
}
```

* Supply the complete held set, even when it is empty. Omitted fields require an explicit old-name `retire` entry or a unique `rename` destination. New keys receive their declared initial values. Projection, dependency, shield, selector and cap validation uses the same admission path as `attribute_add`.
* Open values preserve the saved base minus the original default. A base of 115 against an original 100 becomes 135 against a new default of 120. Reversible sources apply afterward. If an old save lacks the original default, supply a trusted `originals` object keyed by the old name. Missing evidence fails with `unknown_default`.
* Reversible sources keep their namespaces, member IDs and order. The upgrade renames surviving targets and removes the terms of retired keys. A surviving source targeting a protected field fails. Settle any affected frozen effect programs before retiring or renaming keys they use. Existing compatible grants and their handles remain in place.
* Pools keep their amount or share according to the destination policy. The solver uses the old resolved bounds, including the old minimum. 25 in [0,100] becomes 72.5 in [30,200] with `keep_share`. Scaled pools rebuild integer units. The final fold recomputes dependent formulas in order.
* Supply successive versions beginning with `from:0`. Use schema 1 and fold 2. A different intent at the same destination version fails with `upgrade_conflict`. Reopening with the identical intent returns `changed:false` without a second fold. A fresh request rechecks provider registration. An exact receipt replay only returns the original decision.
* For a first application the current `owner_revision` is mandatory. A concurrent change invalidates the upgrade. Reread the held values and submit the reviewed plan with a new request key. Across owners that must migrate together, use one ordered Rules action list. SQLite rolls back the list on any failure. For larger migrations, build and validate a private world before switching the active profile. The action does not manage profile switching or pause normal gameplay itself.

## Missing definitions and providers

If the set is missing, omit `attributes` and send `missing:true` with its identity, generation, source and target versions, fold, schema and observed owner revision. This moves the saved fields into quarantine and clears the visible set. Reads, writes and removal return `missing_set`. The same missing-set report is idempotent. Once the set returns, send the original target version with its definitions and the owner revision returned by the quarantine decision. Restoring an empty set requires explicit retirements.

Protected fields require the host's provider contract. For example, `{"writer":"external","provider":"meter","provider_version":2}` requires `"providers":{"meter":{"version":2,"action":"meter_confirm"}}` on the sync request. The registered operation must belong to that provider. The host supplies its authoritative version. Moving a field to a different writer or provider requires `transfer_from`, keyed by old field name, containing the old provider or writer. Unit, pool-kind or formula-kind changes need an explicit conversion outside this command. Domain-owned amounts transfer as absolute values and must fit the new bounds. A changed external provider or version increments the binding, resets revision and keeps live readers unavailable until a confirmed update. Callbacks using an earlier binding fail.

## Moving world Fame

Before retiring player Fame fields, issue a single host action like this one.

```json
{"do":"attribute_fame_migrate","migration":"fame_world","version":1,
 "shop":"shop","players":["alice","bob"]}
```

The action compares player bases to the shop base. It raises the shop only to a higher positive base and emits one `shop_fame_changed` on increase. A shop at 15 receives 20 for player bases of 12 and 20 even when a modifier displays 35. A durable migration ID records the decision, including an unchanged balance. Reusing that ID with different inputs fails. Set `character_import:true` to skip the world operation entirely.

## Verification

[SQL automation](../Source/ExtendedSQLAttributes/Private/ESGAttributeUpgradeTests.cpp) exercises rollback after a later failing action, preview and reopen, defaults and share conversion, source removal, quarantined and empty sets, provider replacement, stale callbacks, one-time Fame and health scaling. These tests use disposable databases.

[The optional catalog comparison](../Source/ExtendedSQLAttributes/Private/ESGAttributeUpgradeProjectTests.cpp) accepts `-ESGAttributeDefs=<absolute JSON path>`. The private JSON contains `mapping` from original spelling to flat names and `sets` from each set ID to present numeric values under their original names. Extract non-null numeric columns and expand non-null numeric groups. Reject duplicate original names during extraction. Preserve empty objects, zeroes and negative sentinels. The test checks the mapped values, held membership and second sync of each owner in memory. The reference fixture has 841 sets, 9 numeric columns, 71 keys from 9 JSON groups and 7,575 present values. Without that command-line argument the catalog comparison logs a skip. No project database, game module or private fixture ships with the plugin.
