# Progression · runtime contract 3

Enable `progression` with `rules`. A `track` is an instance ID in the scope. The issuer that opens it owns it and pays in the chosen Rules currency. State starts at revision zero. Every accepted mutation advances the revision. Reads and quotes preserve it.

## Buy two ranks and convert them

Using one authenticated issuer, submit each line as a separate trusted plan. The quote in this example is read at host time zero.

```json
{"do":"rule_fact","key":"gold","value":400}
```

```json
{"do":"progression_open","track":"atlas","nodes":{"cheap":{"entry":true,"price":80},"other":{"entry":true,"price":220},"target":{"from":["cheap","other"],"cap":2,"price":100,"rank_step":4}}}
```

```json
{"do":"progression_quote","track":"atlas","node":"target","rank":2}
```

The least-cost quote is `cheap`, `target`, `target` at 80, 100 and 104. Supply the authenticated quote's exact ordered path, total, expiry and revision.

```json
{"do":"progression_buy","track":"atlas","revision":0,"path":["cheap","target","target"],"total":284,"expires":30000}
```

```json
{"do":"progression_grant","track":"atlas","revision":1,"source":"book","node":"target","count":2,"at_cap":"convert","reserve":true}
```

```json
{"do":"progression_refund","track":"atlas","revision":2,"source":"book"}
```

The source replaces the two active purchases. Their actual payments reserve 204 for this owner. Collection leaves 320 gold and two owned ranks with no purchased ranks. A second refund cannot use the retired purchases.

## Price and purchase a connected path

- Quote search follows reverse prerequisite and link references to avoid unrelated branches. Nonnegative prices and increases make this pruning safe. Exclusions work in both directions. Include the quote's exact `costs` array in the purchase to validate per-leg prices as well as the total.
- Each node may contain `on_buy`, an array of trusted actions run for each purchased rank in path order. A refused action rolls back all legs, wallet and events. Grants are one-time purchase consequences. They have no automatic inverse on reset. The track rejects reentrant writes from a grant.
- A host can change one node's future `price`, `rank_step` or `increase` using `{"do":"progression_reprice","track":"atlas","revision":1,"node":"target","price":60}`. Supply the track's authenticated owner as issuer. This advances the revision and preserves prior payments.
- Use `entry` for roots, `from` and `neighbors` for incoming links, `requires` for permanent rank thresholds and `excludes` for incompatible acquisitions. `price` is the base. `increase` multiplies the count of active purchases with a positive payment in the category and `rank_step` multiplies the node's permanent rank. Each step is repriced after applying the previous one. A free purchase still incurs a reset fee.
- A track can pin prior paid counts from another tree at open, for example `"paid_before":{"craft":10}`. Put mutable trees in the same track to share live counts. A base price of 100 with an increase of 4 per earlier paid rank gives a price of 140 at that offset.
- `progression_quote` can check an explicit `path` or search for a target rank. Inspect `affordable` and `balance_after` to distinguish legal routes from affordable ones. Set `affordable_only` to return `no_affordable_route` for a proven minimum above the current balance. A trusted resolver binds the quote to its issuer, exact path, per-leg costs, total, expiry and original terms. The host rechecks requirements and debits the current wallet before issuing purchase grants.

The solver orders candidates by total cost, step count and lexical ID sequence. For a first rank reached through alternative single links in one category, a label records the last node and paid count. A free link preserves the paid count. Multi-parent requirements, exclusions, additional ranks and compound gates use the full acquisition vector and category counts. The default budget is 4,096 expansions with a maximum of 16,384. The solver also bounds paths at 64 steps and limits the total queued path and rank entries. A `search_budget` refusal leaves the optimum unresolved. An explicit path can be priced independently.

## Grant sources and refunds

- `progression_rank` exposes purchased, owned, temporary and effective counts. Its `basis` selects the returned `rank` for a Rules condition. A temporary source has an absolute `until` in world milliseconds. Contributions respect the play cap and leave purchase space intact. Use `effective_requires` for a purchase-time condition that accepts temporary support. The earliest temporary expiry limits the lifetime of a quote. Confirmation checks the gate again even if a stale sender submits a later expiry. A permanent rank bought while masked by a temporary source survives its expiry.
- Use `progression_preview_grant` with the same terms as a grant. It reports before and after ranks, the selected purchase IDs, expected refund and outcome. `at_cap` defaults to refusal. `convert` replaces the necessary number of purchases starting with the newest. `convert_all` replaces every still-paid rank on a full node. Supplying a source a second time fails. A source can be inspected by passing its ID to `progression_rank`. The returned `source_status` and `pending_refund` distinguish an active contribution, expiry, queued conversion and outstanding payment.

Set `wallet_cap` at track creation to bound positive returns to the Rules wallet. The host supplies a `refund_policy` for each grant.

| Policy | Settlement |
| --- | --- |
| `pay` | The default credits historical spend immediately. A full wallet refuses the conversion. |
| `reserve` | Convert now and move refund rights to a single claim. `reserve:true` also selects this policy. |
| `defer` | Pay immediately when possible. Otherwise preserve the purchases and queue their exact IDs. Retry with `progression_retry_grant`, `source` and the latest revision. A competing reset or conversion supersedes that queue. A rebuy creates new payment IDs. |
| `record_zero` | A blocked return or a full permanent cap records a terminal zero source. No money moves and no retry is scheduled. |

`progression_revoke` removes one source without reopening its payments. A reserved refund survives revocation and reset. Claim it only once with `progression_refund`.

## Reset and research

- `progression_preview_reset` accepts `remove` as a list of node IDs. The preview computes reachability from the surviving roots. Set `cascade` to remove stranded purchases too. A `protected` node blocks removal. Set `sustain` false for purchase-time-only requirements. `progression_reset` takes the same selection plus its revision and signed `net` refund after `reset_fee` per rank. Negative net amounts debit the wallet.
- `progression_research` takes `node`, `source`, `cost` and `duration`. `progression_cancel` refunds a pending project before its due time. `progression_complete` grants it at or after the boundary. Supply the source and track revision to both operations.
- Define `metrics` at open as a map to arrays of ascending `{"at":10,"actions":[...]}` levels. `progression_add` takes a `metric`, `occurrence` and signed `amount`, preserving peak and recording each crossed award. `progression_claim` accepts the metric and threshold `at`.

## Rename nodes and retire a build

Use these operations only from a trusted host, after reviewing a preview against the exact track revision. A plan built from guest input cannot run either operation. Tracks begin at catalog version 1 and generation 0. Reads include both counters. The revision changes when the migration or retirement commits.

```json
{"do":"progression_migrate","track":"craft","revision":2,"catalog_version":2,
 "renames":{"clay":"ore","pot":"mold","kiln":"forge"},
 "nodes":{"ore":{"entry":true,"price":2},"mold":{"from":["ore"],"cap":2,"price":40},"forge":{"entry":true}}}
```

Supply the entire new node catalog and a one-to-one map of changed IDs. The host compiles the new definitions with the same checks as opening a track. Unchanged node names map to themselves. Purchases, grant references and research jobs move together. Historical prices, receipt IDs and pending claims stay fixed. The old build remains intact on an invalid link, removed or merged ID, downgrade, insufficient rank cap, exclusion conflict or stranded purchase. For other content, including IDs inside custom award actions, supply a project migration.

```json
{"do":"progression_prestige","track":"route","revision":2,"generation":0,
 "carry":["start"],"retire_paid":10}
```

Prestige advances the generation once. List the node IDs whose purchases and grant sources should survive. The example permanently retires purchases originally costing 10. Confirm that exact sum with `retire_paid`. It never goes into the wallet. Use a normal reset first for purchases that should be reimbursed. Protected purchases, unfinished research, deferred conversions or a lost prerequisite can block a retirement. Existing reserved refunds and lifetime knowledge survive. Inactive payment records and grant keys remain in the track, so a later retry cannot create another payment. The [upgrade and prestige tests](../Source/ExtendedSQLProgression/Private/ESGProgressionMigrationTests.cpp) reopen both outcomes.

## Knowledge and collections

Use an empty node catalog for a standalone field guide. Existing `seed` entries become known silently. They count as entries without manufacturing sightings or awarding already crossed thresholds. Choose `entries`, `sightings` or `variants` as the unit. A variant is distinct within its entry.

```json
{"do":"progression_open","track":"guide","nodes":{},"collections":{
 "fish":{"unit":"entries","seed":["carp"],"thresholds":[{"at":2,
 "actions":[{"do":"rule_change","key":"badges","amount":1}]}]}}}
```

```json
{"do":"progression_discover","track":"guide","revision":0,"collection":"fish",
 "entry":"trout","variant":"rare","occurrence":"catch_one"}
```

```json
{"do":"progression_knowledge","track":"guide","collection":"fish","entry":"trout","variant":"rare"}
```

```json
{"do":"progression_claim","track":"guide","revision":1,"collection":"fish","at":2}
```

An occurrence ID is mandatory for configured collections. A second sighting with a different occurrence updates sightings without duplicating the entry. Inventory loss and grant expiry leave knowledge intact. `known` reports the entry or variant. `awards` maps crossed thresholds to paid flags. The claim binds to the stored actions and owner. Failed delivery preserves the pending award. A repeated request uses its original receipt.

## Close a season without losing a prize

A track can have one active earning window. The host sets the inclusive end in world milliseconds and chooses the `reject` policy for work arriving after closure. Lifetime collections, purchased ranks and knowledge are independent of the meters. Here the track opens at time 0.

```json
{"do":"progression_open","track":"cup","nodes":{},"season":{"id":"spring","ends_at":100,"late":"reject"},
 "metrics":{"score":[{"at":2,"actions":[{"do":"rule_change","key":"prizes","amount":1}]}]}}
```

The host assigns contiguous sequence numbers to the qualifying events of this track, starting at 1 for each new season. Route by the event time. An event at time 100 belongs to spring. It can still be delivered at time 101 before the close. Use a stable occurrence ID per metric. A future time, gap, duplicate occurrence or event outside the window fails without advancing the cursor.

```json
{"do":"progression_add","track":"cup","revision":0,"metric":"score","amount":2,
 "season":"spring","sequence":1,"occurred_at":100,"occurrence":"match"}
```

After the deadline, seal the source stream first. Supply the last qualifying sequence as `through`, including 0 for an empty window. The plugin compares this host-supplied boundary with its durable cursor. Only the source can establish that no events are missing from the tail. A mismatch keeps the old window open. Retry with a new request ID after draining the gap.

```json
{"do":"progression_rollover","track":"cup","revision":1,"season":"spring","through":1,
 "next":{"id":"summer","ends_at":200,"late":"reject"}}
```

Summer starts at 101 with fresh meters. Spring stays readable by its owner. The frozen threshold actions can still be collected. Use the current track revision even for an earlier award.

```json
{"do":"progression_season","track":"cup","season":"spring","metric":"score"}
```

```json
{"do":"progression_claim","track":"cup","season":"spring","revision":2,"metric":"score","at":2}
```

[SeasonRollover](../Source/ExtendedSQLProgression/Private/ESGProgressionSeasonTests.cpp) exercises a missing event, an inclusive cutoff, delivery failure after a first grant, replay across two reopens and a second prize. The host controls stream ingestion and rollover. A resolver may authorize a read or claim for the owner. Each archived season retains its meters and occurrence keys, so size the track for the intended retention interval.

## Verification

Run `UnrealExtendedSQLGameplay.Progression`. Durable cases exercise a competing purchase, changed prices, tiered refunds, a reciprocal ring after respec, expiration between quote and purchase, immediate and deferred conversions, a reset before retry, seeded knowledge and blocked collection claims.

`ImportedRoutes` compares a private catalog supplied to the native test host with `-ESGProgressionFixture=<absolute JSON path>`. Without a fixture it reports a skip. The fixture contains normalized `nodes`, a granted node ID in `grant` and an array of `cases`. Each case supplies an earlier paid `offset`, an aggregate `total` and an `answers` map for every other destination with expected `cost` and ordered `path`. Keep shipped assets and private source catalogs outside this test. Use stable normalized node IDs to define tie order.

The built-in payment provider is a single Rules balance. External wallets, multi-currency settlements, multi-issuer consent, external event stream sealing and arbitrary catalog transformations require project integration.
