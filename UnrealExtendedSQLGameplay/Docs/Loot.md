# Loot

Enable `loot`. The host chooses each unique occurrence ID, recipient, table, eligibility, counter scope and signed 32-bit seed. Store frozen offers in the same Rules scope as their destinations. Treat internal results and traces as private. Use `loot_view` for player-facing data and the Rules authority to resolve guest intents.

## Open and collect

The following plan offers one of two actions. The first option can pay an egg only once per shared counter.

```json
{"do":"loot_roll","roll":"chest","seed":42,"choose":1,"ends_at":60000,"entries":[
  {"id":"egg","chance":1,"most_times":1,"scope":"world","actions":[{"do":"rule_change","key":"eggs","amount":1}]},
  {"id":"silver","chance":1,"actions":[{"do":"rule_change","key":"coins","amount":20}]}
]}
```

Submit the returned option ID as the same issuer before expiry. Passing the option index or an unrelated ID fails. A refused action rolls the whole settlement back and preserves the offer.

For immediate payment, `owner` must match the authenticated issuer. A host opening a private choice or deferred drop without a source can name a different `owner`. That player then claims it under their own identity. When opening a source, leave `owner` unset or use the issuer and let the source roster control collection.

```json
{"do":"loot_choose","roll":"chest","revision":1,"picked":["option_1"]}
```

`loot_open` with `roll` reads an existing result. The full `loot_roll` input can also open or create it. `loot_take` pays a `defer:true` roll with no choice. `loot_expire` releases expired holds with the matching revision and issuer. `loot_times` takes `group` and optional `scope` and reports `misses`, `reserved` and `issued`. Counter scope defaults to the request's `holder` or issuer and group defaults to the entry ID. Give one name to one lifetime and policy.

## Paid rerolls

For a choice, include `"reroll":{"currency":"coins","fee":5,"limit":2}` in the host's opening request. The positive integer fee is an issuer-owned Rules fact debit. The limit defaults to one, with a maximum of sixteen. This freezes reachable tables and draw inputs. Live conditions and capacity are reevaluated. Submit `{"do":"loot_reroll","roll":"chest","revision":1}` to replace an open choice. The resolver derives a new stream from `loot_reroll_v1|roll|seed|next_revision` or the corresponding `_v2` prefix, checks current counters, archives the previous offer, replaces its holds and charges the quoted amount in one transaction. The deadline remains unchanged. Use both the new revision and the chosen option ID to settle. Rejected revisions, overdue requests, failed payment and short offers preserve the previous offer and balance. The [durable reroll test](../Source/ExtendedSQLLoot/Private/ESGLootDurableTests.cpp) exercises catalog edits, claim ordering, expiry, replay and counter holds.

## Forecast control

The native `UnrealExtendedSQLGameplay.Loot.Seeded100k` test feeds 25 pages of 4,000 trials with seed 47 into the shipped forecast. A 50% gate precedes two draws without replacement at weights 2, 1 and 1. Each page must match an independent decision calculation exactly. The first entry's aggregate hit rate must fall within 0.005 of `0.5 × (1 − 0.5 × 1/3) = 5/12`. The test also checks that no trial changes live counters.

Forecast stream version 1 derives a separate starting state per trial through [World::Draw](../Source/ExtendedSQLRules/Public/ESGWorld.h) with the string `loot_forecast|seed|index` and a limit of `MAX_uint32`. This avoids sharing a sequence of draws between adjacent trials. A zero-based `offset` advances the starting index when paging independent trials. Each response includes `stream_version` and `hits`. Carried counters start afresh from the scope snapshot on every forecast request. These forecast seeds leave the live `loot_roll` seed contract unchanged.

## Draw order

* `loot_define` registers a named `table`. Define child tables before parents. The resolver accepts either `table` or inline `entries`. Each entry has a unique `id` and one positive `chance` or `weight`. An empty `actions` array awards nothing. An entry can instead invoke a child `table`.
* `gate` runs before any entry. Independent chances run by `sort` then binary ID. Adjust the chance by `misses × help_step`, multiply by `1 + party_step × (party − 1)`, clamp and apply `1 − (1 − p)^(1 + fortune / 100)`. The original fractional test consumes a draw even at boosted certainty. Only automatic eligible losses count toward pity. `help_after` can force an independent success.
* `picks` and `max_picks` bound weighted draws. Each winner leaves the pool unless `again:true`. A choice excludes repeated groups. Offers reserve capacity until claimed or expired. Only the selected outcomes turn into issues. `most_times` counts awards. `most_value` caps each table's total fixed-unit value. Entry `value` is per unit. `divisible:true` allows trimming.
* Quantity uses `count` or an inclusive `min` to `max`, optionally averaged over `count_rolls` samples. `multiplier` compounds down a nested chain. Only a fractional remainder consumes another draw. `item_give` accepts rolled quantities. Other actions can request `use_count:true`. Bound depth to eight, entries per table to 256, and options to 128.
* `loot_forecast` accepts the same table or entries plus `entry`, `trials` up to 4,096 and a seed. Each independent trial starts with copied counters. The returned hit chance includes the gate and all picks. `low` and `high` give a 95% Wilson interval. `carry:true` holds prior awards against limits between attempts. This measures offered outcomes, before simulating any recipient choice or inventory delivery.

## Versioned rolls and complete awards

`resolver_version` currently accepts 1. `stream_version` defaults to 1 and uses the supplied seed directly for a live roll. Version 2 hashes `loot_v2|roll|audience|seed` with World::Draw and MAX_uint32. Audience is the owner or the literal `shared`. The host result contains the seed, `start_stream`, final `stream`, `draws`, up to 96 draw or exclusion records and the supplied positive integer `catalog_version` and `policy_version` labels. Version 2 forecasts use `loot_forecast_v2|roll|holder|seed|index` instead. Forecasts also report `mean_value`, `empty_rate` and grade counts. Carried trials omit the independent-trial interval.

Table and entry `by_level` maps use nonnegative integer keys. At `level` 4, `{"3":{"count":3},"4":{"value":6}}` yields three units worth six each. `exact_tier:true` at levels 0 through 4 selects just the exact override. A zero chance or weight override disables the entry. The base mechanism cannot change.

The following plan assumes a defined sword and a writable bag. Both affixes and the rolled wear are stored with the item. The bag must have room for the entire grant.

```json
{"do":[
  {"do":"loot_define","table":"runes","entries":[
    {"id":"flame","weight":2,"value":1,"actions":[]},
    {"id":"frost","weight":2,"value":1,"actions":[]},
    {"id":"storm","weight":1,"value":1,"actions":[]}
  ]},
  {"do":"loot_roll","roll":"vault_prize","seed":42,"stream_version":2,"defer":true,
   "qualities":{"1":3,"2":1},"quality_bias":2,"most_value":22,
   "entries":[{"id":"blade","chance":1,"quality_min":1,"quality_max":2,
     "quality_values":{"1":10,"2":20},"affixes":{"table":"runes","count":2},
     "actions":[{"do":"item_give","to":"bag","item":"sword","state":{"wear":{"roll":[5,9]}}}]}]}
]}
```

A fixed `quality` uses no draw. A range draws in ascending order with each base weight multiplied by `quality_bias^(grade-minimum)`. Affixes draw without replacement from weighted entries with empty actions. Embedded `{"table":"runes","count":2}` produces an array of IDs. Arrays resolve in order and object fields resolve by binary key, depth first. The graph validator follows child tables, affixes, embedded table references and fallback tables.

A child entry's sampled count repeats its table up to 64 times. At a leaf, caller `amount_multiplier` and table multipliers apply once. Every enclosing `most_value` pays the final unit price times quantity plus affix costs once. A zero budget allows free rewards. A `mandatory:true` nonempty chance-one leaf resolves before discretionary grants. Failure to fit it aborts the plan. Limits include 2,048 entry and table visits, 4,096 draws, 8,192 expanded values and 128 provider actions across the resolved tree. Provider and database limits can impose lower bounds.

## Sources, counters and choices

* Create a source with `{"do":"loot_source","source":"vault","players":["alice","bob"],"shared":true}`. It starts at generation and revision 1. Pass `source` and `generation` at opening, then `generation` with every view, claim and reroll. Optional `access_revision` fences stale requests. Private sources store one result per player. Shared sources store one result for the authorized roster and pay the first successful claimant. Use explicit shared counter scopes on shared awards.
* `loot_access` submits the source, current generation and revision and a full replacement player list. Access to an existing result requires both original and current membership. `loot_restock` takes the same inputs and increments the generation after all outstanding results close. Only trusted host plans can administer sources. `loot_view` omits private draw information and hides expired open options.
* Entry `scope` owns award limits and `pity_scope` optionally shares misses across recipients and tables. Set `limit_by` to `units` to count quantities. `loot_times` reports generation, revision and pending guarantee count as well as misses, issued units or awards and holds. Fence reads using entry `generation`, `expected_revision`, `pity_generation` and `pity_revision`. Trusted `loot_reset` requires scope, group, generation and revision and refuses open reservations. It advances both generation and revision.
* Weighted help multiplies weight by `1 + misses × help_step`. After `help_after` eligible losses, the earliest due group takes the next eligible pick, consuming the normal selection draw. Losing an automatic pick counts at most once per assisted group. Offering a due option holds the guarantee. Choosing something else or expiring releases it unspent.
* Entry `only_when` accepts a Rules condition, including `dynamic_growth`. False excludes the entry. Unknown blocks resolution. The saved guard runs again at collection. `preflight:true` simulates complete provider actions on isolated state. Use `exclude_on` for explicit refusal codes such as `["limit","no_room"]`. Other simulation errors block the offer. Simple deterministic actions can be filtered before a weighted pick. Rolled or structured actions are checked after expansion. Multiple picks require all selectable combinations to pass, up to 128 combinations.
* `offer_size` sets the desired number of alternatives. A table `fallback` names another table to try on shortage. `allow_fewer:true` accepts fewer alternatives only if the required `choose` count is still available. Submission order never changes payment order.

## Reconnect and upgrade

Use `loot_pending` to rebuild the authenticated player's delivery list after reconnect or travel. Optional `source` limits the view to a single source. Pass `next` as `after` for the following page of up to 64 results. Each result identifies the roll and revision without exposing actions or rolls belonging to another player. Refresh the list after access changes. Expired offers disappear from the list. The host must still call `loot_expire` to release their holds.

Each local payment or verified external settlement saves the claimant, settled revision, selected IDs in award order and frozen outcomes in the same transaction. `loot_receipt` accepts a roll and its source generation when applicable. An authorized member can read the paid flag, and only the recipient can read the picks and outcomes. Receipt lookup rechecks membership. A pruned Rules reply does not remove this evidence.

Use the host operation `loot_upgrade` to move a frozen offer to a later catalog version. Supply the original owner, current revision, source generation if applicable, previous catalog version and new catalog version. Optional `option_ids` assigns one unique ID to each frozen position in its original order. The same mapping updates paid evidence.

```json
{"do":"loot_upgrade","roll":"old","owner":"alice","revision":1,"generation":1,
 "from_catalog":4,"catalog_version":5,"option_ids":["golden","red"]}
```

The upgrade respects the original action inputs, amounts, affixes, holds and random stream. Redefining a table changes future openings. New IDs apply to the saved offer only. A paid roll from a previous release without a receipt requires its retained payment event sequence in `event_seq`. Missing evidence blocks the upgrade.

For an ambiguous active offer use `quarantine:true`. A missing action provider also puts the offer in quarantine. Quarantine retains the reservations and original catalog version, increments the revision and hides the options. After restoring the providers submit an upgrade at the new revision. Active holds are checked together against the saved counter generations. A delivery awaiting reconciliation must finish first.

Use `loot_compact` with roll, revision and generation after settlement. This retires the old options, reroll snapshots, inputs, trace and history while retaining ownership, access, source identity and the receipt. Reopening that source generation still returns the old result. Only a successful restock permits a fresh generation.

## Retain a world drop

For a drop that must survive actor loss, create a deferred roll as part of the source transaction. Publish the world marker after commit. Resolve `loot_take` when the host verifies pickup. If an item needs more room, the transfer and all earlier actions in that payout roll back. Keep the original marker or rebuild it from `loot_pending`, then retry at the same offer revision with a new request after resolving the refusal.

## External delivery

Use an external provider for a separate durable delivery obligation. A roll with `provider` requires a choice or deferral. Its awards contain only `loot_external` grant descriptions. This marker is data for the provider. It cannot run as a Rules action or mix with local grants. Preflight simulation is unavailable for external work.

```json
{"do":"loot_roll","roll":"parcel","seed":42,"provider":"mailer","defer":true,
 "entries":[{"id":"token","chance":1,"count":4,"scope":"world","most_times":4,
 "limit_by":"units","actions":[{"do":"loot_external","grant":"voucher","use_count":true}]}]}
```

1. Submit `loot_dispatch` on the authority as the authenticated claimant. Include a new stable dispatch ID, provider, roll and revision, plus the generation for sourced rolls and `picked` IDs for choices. The host checks eligibility and holds, freezes the payload and commits the dispatch before any network call.
2. Read `loot_outbox` with the provider and dispatch ID. Send the pending payload using that ID as the provider's idempotency key. Recover pending work after restart by reading the same dispatch. The payload is limited to 32,768 characters.
3. Verify the remote outcome. Pending delivery blocks restock, expiration, reroll, compaction and a second collection. If the recipient has since lost access, the host can still settle the original dispatch to its saved recipient. A confirmed payment may settle after the deadline.

```json
{"do":"loot_dispatch","roll":"parcel","revision":1,"provider":"mailer","dispatch":"post_one"}
```

```json
{"do":"loot_outbox","provider":"mailer","dispatch":"post_one"}
```

```json
{"do":"loot_reconcile","roll":"parcel","revision":2,"provider":"mailer","dispatch":"post_one","confirmation":"receipt_one"}
```

Only when the provider confirms no grant occurred, replace `confirmation` with `"not_applied":true`. This retires the dispatch and returns the claim to open at a new revision. The original deadline still applies. A timeout alone leaves the outcome unknown. The host owns remote verification and recovery of pending dispatch IDs. Both dispatch and provider confirmation IDs are single-use in the scope.

## Optional private catalog replay

Use [convert_loot.py](../Tools/convert_loot.py) from the plugin directory with trusted, local authored SQL and the versioned design document. Both outputs contain private information. Keep them outside the project and exclude them from distribution, staging and source control.

```text
python -B Tools/convert_loot.py <catalog-dir> <design-document.html> <private-dir>/Loot.json
```

The tool loads the five loot table scripts, item definitions, rarity weights and configuration into a temporary in-memory SQLite database. The full catalog and a second snapshot filtered by demo exclusions, potions and their recipe scrolls are independent inputs. A filtered table with no remaining rows becomes one statically excluded placeholder. The tool rejects tools, protected items and unsupported selection changes. The audit identifies the snapshot digest, table order, exclusions and historical contrasts. The host never opens the project database.

Pass `-ESGLootFixture=<private-dir>/Loot.json` to the Unreal automation host and run `UnrealExtendedSQLGameplay.Loot.PrivateReplay`. Omission skips that private check. [The native test](../Source/ExtendedSQLLoot/Private/ESGLootPrivateTests.cpp) executes `loot_roll` and `loot_receipt` against an independent source-row calculation. It checks the complete draw order, final stream, ordered entry and item grants, counts, quality, value, paid receipt, issued and reserved counts and final assisted misses. Per-grade prices use hundredths. The reference snapshot covers 56 tables at five exact tiers, ten inputs per tier, both full and demo. Of 192 entries, 155 are independent and 37 are weighted. The demo admits 181 entries and leaves three tables empty. The run includes 51 table tiers and 28 entry overrides.

The worked 3% and 12% pair at party size 4, Fortune 100 and 10 prior misses pays both entries at seed 42 and only the second at seed 1. The final seeds are 905216364 and 1372837771. Even 370 misses consumes the original fractional draw. Additional SQL cases include the 70–100 tier-three range versus 4–7 at tier four, a teammate's weighted grant clearing shared misses, a separate town lifetime, and an explicit generation reset on reload. Pity is durable by default. A host choosing transient run pity must reset or rotate its scope at restore.

A neutral grade-five marker is sampled with the SQL preview, then the same seed and award commit together. The test checks five distinct eligible results and all five copies of one kind. Space for four fails without consuming the marker. A separate token can refuse the whole death transaction without shifting the ordinary stream on retry. `SpillCommit` makes a container credit and a placement obligation atomic, detaches access, recovers the frozen work after restart and confirms it once.

This is a source projection with supplied party averages, multipliers and eligibility. It does not run a live game subsystem, collect network player attributes, remove a physical actor or spawn a world pickup. Synthetic destinations use checked Rules balances, events and an outbox. The catalog remains private.

## Historical contrasts and forecast controls

The converter verifies the archived loot snippets against a pinned digest before executing the historical Python roller and four SQL commands in isolation. A changed archive fails closed. The replay records eight historical behaviors, including the extra fixed draws, fractional luck, empty reward win, overflow without a cap, a child overspending its parent, a stale miss-only check, a late payment and key reuse after cleanup.

[ArchiveContrast](../Source/ExtendedSQLLoot/Private/ESGLootArchiveTests.cpp) exercises the current behavior in a fresh SQL world. It verifies percentage Fortune, draw-free fixed gates, no empty win, finite uncapped value, inherited budgets, stale revision refusal at the same miss count, exclusive expiry and retained paid and expired keys after compaction. `ExhaustivePair` uses the same 100,000 seeded trials for each entry at weights 9 and 1, two picks without replacement. Each entry appears exactly once in every trial, with zero empty outcomes and zero tolerance.

## Verification and boundaries

`RecipientFence` checks instant payment refusal and deferred delivery to another player after reopening. `AffixGuards` checks that disabled entries skip live questions, that selected affixes retain their eligibility checks through collection and that a resolved intent cannot redefine the catalog. The test covers both explicit affixes and tables embedded in action arguments.

[Resolver tests](../Source/ExtendedSQLLoot/Private/ESGLootResolverTests.cpp) cover frozen item rolls, versions, limits, stale guards, pity, access revocation and restored claims. [Settlement tests](../Source/ExtendedSQLLoot/Private/ESGLootSettlementTests.cpp) exercise ten concurrent contenders, the 128-action boundary, private views and pending guarantees. [Growth filtering](../Source/ExtendedSQLLoot/Private/ESGLootBuildTests.cpp) uses Dynamic Actions to compare capped, masked and useful outcomes.

[Claim and reroll tests](../Source/ExtendedSQLLoot/Private/ESGLootRaceTests.cpp) submit competing decisions on a single offer, check the exclusive deadline and recover the winning receipt after restart.

[Custody tests](../Source/ExtendedSQLLoot/Private/ESGLootCustodyTests.cpp) cover an in-flight table replacement, quarantining, upgrading open and paid choices, cleanup and restock, lost delivery replies, revoked access and a full inventory. [Milestone tests](../Source/ExtendedSQLLoot/Private/ESGLootMilestoneTests.cpp) prune a guest receipt, verify sampled SQL caller isolation, compare assistance at 10 and 370 misses, and run 100,000 independent 9-to-1 forecast trials across SQL reopens. The test checks exact hit counts against a separate integer model per page and requires an overall rate within 0.004 of 0.9. `Seeded100k` separately checks the gated two-of-three control within 0.005 of 5/12.

The host supplies catalog and policy version labels, source identities and service confirmations. Mandatory grants use stable priority and fail closed if the realized bundle is unaffordable. This does not search alternative random outcomes. The resolver charges the whole generated offer against value budgets, which can exclude options even when a subset would fit. Project-specific conversion of legacy counter keys, world presentation and remote service adapters belong to the host.
