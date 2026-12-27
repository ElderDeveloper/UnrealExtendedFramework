# Attributes

Enable `attributes`. Each owner is a stable ID with a generation and an explicit set of held numbers. The host authorizes the issuer and resolves the allowed owner. Submit ordered mutations together through Rules.

## A shield and a changing cap

This plan hits a 100-point pool for 20. The ward absorbs 10. Doubling the cap keeps the remaining 90% share, leaving 180.

```json
{"do":[
  {"do":"attribute_add","owner":"player","attributes":{
    "max_health":{"amount":100},
    "health":{"kind":"pool","cap_id":"max_health","when_cap_changes":"keep_share","absorbed_by":"ward"},
    "ward":{"kind":"pool","amount":10},
    "ammo":{"kind":"pool","amount":6,"whole":true}
  }},
  {"do":"attribute_change","owner":"player","attribute":"health","amount":-20},
  {"do":"attribute_change","owner":"player","attribute":"max_health","op":"multiply","amount":2},
  {"do":"attribute_amount","owner":"player","attribute":"health"}
]}
```

`attribute_add` returns `generation`. Pass it on subsequent calls to reject stale owners. A read also returns `owner_revision`. Supply it as a guard to reject an intervening change, including a masked modifier. `attribute_remove` refuses an owner with live effects. Use `effect_retire` with its generation to close both in one plan. `attribute_amount` reports absent fields as `unheld`. A bound value also reports `share` relative to its minimum. A zero span gives zero.

## Reading committed amounts

On the host, create [Watch Gameplay Attributes](../Source/ExtendedSQLAttributes/Public/ESGAttributeWatch.h) with a profile, scope, owner, positive generation and the allowed field names for one viewer. Supply a single field for a health display. Supply all authorized keys to read an owner. Use **Read Amount** or **Read Owner** for a synchronous lookup in the last committed snapshot. Only a true result from **Read Amount** distinguishes a held zero from an absent key. Unavailable provider values are omitted.

Each viewer receives replacement maps. Several hits in one commit cause at most one visible change. A viewer's sequence advances only on a changed map after the first publication. An empty field list grants nothing. A deleted or replaced owner clears the map. After area, identity or audience changes, call **Set Attribute Visibility** with the newly authorized generation and complete grant. Removed keys disappear synchronously. A malformed grant revokes access. The host owns policy decisions and delivery to the correct connection. Cancel the task on disconnect. Closing the profile drops the cache.

Track `rule_scope` in the profile. Watches sharing an open session and scope share a row subscription. Each scope change refreshes owners that have at least one visible field. A page reads up to 512 distinct owner records through their primary keys, capped by the profile's row limit. When the page needs up to four distinct fields, SQL extracts those numeric values directly. Wider pages use one worker decode per owner. Delivery checks each viewer's current grant and generation separately. An overtaking commit, a changed grant or a cancelled viewer cannot restore obsolete amounts. Empty grants need no owner query on the shared path. A profile limited to one result row uses the direct single-owner query.

One page can be in flight per group. A full queue waits for a session update. Byte, time or row limits on a multi-owner page reduce the page size. An individual record that still exceeds the limit fails its readers. Native `GetSharedReadSteps()` counts SQL steps across the whole group, including retries. Compare before and after on one active watch. Summing this counter over all viewers would count the same work repeatedly. The group retains no decoded owner data between deliveries. Each scope change still costs a read of all visible owners, including owners whose values stayed unchanged.

[`SharedWatchSQL`](../Source/ExtendedSQLAttributes/Private/ESGAttributeWatchTests.cpp) exercises 600 watches on 300 owners, an independent profile at the same scope, revocation during delivery, a busy one-entry queue and bounded pages after reopening. The [network fixture](../Tests/Network.md#health-for-two-viewers) checks application payloads on separate processes under loss.

## Writing values

* A `value` uses `writer:"open"` by default. `attribute_change` applies `add`, `multiply`, `divide` or `set` to the current base. Specify `minimum`, `maximum` and `whole` where needed. Rounding breaks half ties away from zero. Set `modifiers:false` to prevent reversible contributions to an open value.
* A `pool` uses `writer:"resource"`. With a cap, an omitted amount fills the pool on admission. Without a cap supply an initial amount. Keep the amount by default or choose `keep_share`. Ordered losses pass through up to eight compatible shields from the outside in. An optional `not_below` stops a loss at a representable value without healing.
* `attribute_spend` bypasses shields and protection. Supply a positive integer `amount` in payment units and `attribute`, or a `costs` array of those pairs. At `scale:10` four units buy 0.4 points. Scaled and whole pools retain integer `units`. Payments require an exact conversion in both directions, including for a nonzero minimum. Lines are validated and summed per pool before debit in first-appearance order. Use the same plan for the reward and cooldown. `attribute_settle` takes a `steps` array of change, spend or modify actions.
* `domain_owned` and `external` values name a `provider`. Only a nested call from that registered module may update them. Register a dedicated module name for a narrow host command. The name comes from the calling module. An input field cannot authorize the command. Generic modifiers, payment and cap links cannot write these values. The host owns owner creation, removal and the initial snapshot.

### Read an ordered settlement

```json
{"do":"attribute_settle","report":true,"steps":[
  {"do":"attribute_change","owner":"hero","attribute":"health","amount":-1,"source":"arrow"},
  {"do":"attribute_spend","owner":"hero","attribute":"health","amount":2}
]}
```

Starting at 10 health with no shield, the first step leaves 9 and the payment leaves 7. The reply describes the last step. A change returns its ordinary field read. A payment or source replacement reports the owner generation and revision plus the affected balance. Several targets produce a `balances` array, in payment order or previous then new modifier order, with each field listed once. Removing a source reports its former targets. Removing an absent source returns only the owner details.

Set `report:true` for an additional `outcomes` array with one entry per step, in execution order. Each entry includes its one-based step number, the staged owner revision and the number of events it contributed. Detailed reports use the full evaluator. Omit `report` for eligibility for the worker projection. Refusals identify the first failing step and roll back all steps together. Repeating a committed request returns its original reply, including the original report shape, without emitting events again. For examples see [the settlement and replay cases](../Source/ExtendedSQLAttributes/Private/ESGAttributeArchiveTests.cpp).

## Live and snapshot formulas

Give a value a `formula` to supply its base from another value or pool. This one converts current health share to a speed between 10 and 30.

```json
{"formula":{"attribute":"health","read":"share","curve":[{"at":0,"value":10},{"at":1,"value":30}]}}
```

`read` accepts `final` by default, `base`, `earned`, `bonus` or `share`. Pools support final and share. A share requires an upper bound. The older `share:true` form remains valid. Curves interpolate linearly between increasing points and clamp outside the endpoints. Apply optional `times` and `plus` after the curve. Live formulas follow their inputs within each ordered step. `timing:"snapshot"` captures the initial input. The owner indexes live readers including linked caps. A pool change visits its shield chain and live dependents. Cycles and paths deeper than 32 are refused. The graph stays within the owner.

An external projection begins at binding 1. Supply `generation`, `binding`, `op:"set"` and a strictly newer positive `revision` on an authenticated provider callback. The provider calls `attribute_rebind` with the owner, attribute, generation and current binding on replacement. It returns a new binding and restarts the revision counter. The value and its live formula dependents report `provider_unavailable` until the next confirmation. Late callbacks and `predicted:true` are rejected. Project code must authenticate confirmations and reconcile unknown outcomes.

## Reversible sources

```json
{"do":"attribute_modify","owner":"player","source":"boots","parts":[
  {"key":"flat","attribute":"max_health","op":"add","amount":10},
  {"key":"bonus","attribute":"max_health","op":"percent","amount":0.2,"layer":1}
]}
```

This replaces a complete source in its caller namespace. Use `parts:[]` to clear it. In each layer apply sums of `add`, `percent` and `percent_less`, ordered `multiply` and `divide`, then `add_last` and the last `set`. The definition's `selector` chooses `all`, `strongest` or `strongest_malus`. For custom selection use [RegisterSelector](../Source/ExtendedSQLAttributes/Public/ESGAttributeSelectors.h) before loading the world and supply the exact `selector` name and `selector_version` in each definition. The pure function receives one ordered layer and operation at a time and selects unique indices. Overrides use the final set independently. Unregister the function before its module unloads.

`attribute_explain` includes accepted and excluded terms, source identities, subtotals, raw result, factor, rounding, earned change and bounds. Reads support `include_sources`, `exclude_sources` and `source_kind` on an isolated view. `attribute_reach` returns the required base delta and verifies it with a forward fold under the same filters. `attribute_reach_why` returns a boolean `value` and a `why` code, including `rounding`, `protected`, `zero_factor` and `bounds`. Keep the full explanations private.

## Trust and shared bonds

```json
{"do":[
  {"do":"attribute_relation_define","relation":"trust","initial":48,
   "tiers":[{"id":"warm","enter":50,"exit":49}],
   "decay":{"every_ms":60000,"amount":2,"toward":0}},
  {"do":"attribute_relation_change","relation":"trust","first":"merchant","second":"alice","amount":5},
  {"when":{"ask":"attribute_relation","relation":"trust","first":"merchant","second":"alice","field":"tier","is":"warm"},
   "then":[{"do":"rule_change","key":"greeting","amount":1}]}
]}
```

Run this example as Alice. Each scope defines its own relation once. By default the ordered endpoints matter and scores are integers bounded from 0 to 100. Use `symmetric:true` for one shared score in either direction. `attribute_relation` returns only amount, tier and revision. The audience defaults to participants. Other choices are `everyone` and, on directed links, `first`. Keep writes and raw events private to the host. Submit the same identifiers to `attribute_relation_advance` on a scheduled wake. Elapsed intervals apply once, carrying any remainder across save and reopen. A change also advances decay before applying the new amount. Pass the observed `revision` to reject stale writes.

## Verification and limits

### Streaming frame projection

The [frame projection](../Source/ExtendedSQLAttributes/Private/ESGAttributeFrames.cpp) reads each proposed step from Unreal’s JSON token stream. It checks field names and types, the effect of the change, unique owner identities, generations, revisions and the corresponding row position. A missing step or a different order uses the full evaluator. Detailed reporting, duplicate keys, extra fields, caps and dependent fields also use the normal path. A final token check prevents committing a valid prefix of a longer request.

The owner update accepts scalar generations when all the observed owner revisions agree. Each generation still has to match its row. The second revision check is independent of the field revision. The worker only encodes individual deltas when the value update needs them. Rules emits each host event and its stored representation together and retains the full synchronous commit. In the [parity tests](../Source/ExtendedSQLAttributes/Private/ESGAttributeFrameTests.cpp) the two independent scopes must agree on the output, order, versions and original receipt after replay.

Rebuild Rules and Attributes together. Native integrations providing their own `FFrameProjection::Prepare` callback must now accept the input string and the `FPoolEvent` emitter. Gameplay request JSON, Blueprint nodes and the storage layout are unchanged.

In the final Win64 probe all 45 Shipping batches passed, including the first batch of all five launches. The worker took 2.451–4.133 ms with a median of 2.872 ms and nearest-rank p95 of 3.631 ms. Submission and callbacks took at most 0.107 ms. Publication took 0.4–6.6 microseconds. Both nine-batch editor runs also passed. The 5 ms worker limit is exclusive. The 0.3 ms game-thread limit is inclusive.

The earlier build still decoded the request into a full JSON object tree. It missed 45 times under competing shader compilation and once in 45 attempts with the compilers idle. The final series started with 5% CPU use and no shader compilers. The timing record in `runtimePairs.budget` includes the intermediate runs. This test establishes performance for the measured workload. Signed sustained-load and target hardware qualification remain open.

### Earlier Shipping measurements

For a batch with identical field, old and new amounts, limits and field revision, the writer binds those values once. It still matches the prior units and field revision, checks each owner generation and revision, and requires the exact row count in both updates. Mixed changes use the individual deltas. [The SQL comparison](../Tools/test_frames.py) checks both forms with stale balances, revisions and generations.

The five Win64 Shipping launches in `runtimeRecovery.shipping_budget.uniform` in the [test record](../Tests/Results.json) include all 45 batches. The maximum write count fell from 18,475 to 15,674 steps. Median worker time was 3.513 ms, p95 was 4.819 ms and the maximum was 5.455 ms. The first batch exceeded the 5 ms limit. Submission and callbacks stayed at or below 0.263 ms. Each build had one worker miss in 45 samples. That revision still missed the target. The full synchronous commit includes disk time.

### Earlier follow-up measurements

With 512 retained events, the read for 100 hits now uses 27,896 SQLite steps, down from 36,569. The write used up to 18,475 steps. The median worker time across 45 batches was 3.794 ms. 5 batches exceeded 5 ms. All met the 0.3 ms game-thread limit. The slowest batch took 17.013 ms on the worker, including 15.687 ms in the write phase. Three standalone runs contributed 27 of the 45 samples. See `followUp.attributeRuns` in the [test record](../Tests/Results.json). Every batch still commits its edits, events and receipt together with full synchronization. A later field can reuse the first field’s eligibility check only when their stored metadata is byte-identical in that read. Each step must pass its own owner, revision and balance checks.

### Version 0.5 checkpoint

[Frame300](../Source/ExtendedSQLAttributes/Private/ESGAttributeFrameTests.cpp) records each batch in the [0.5 test record](../Tests/Results.json). The final Win64 Development Editor run rotated nine batches of 100 hits across 300 owners. After reopening, all 300 health values were 97 and every private value was 777. Batches used 28,373–36,569 read steps and 17,944–18,475 write steps. The SQL worker took 7.032–18.483 ms. Game-thread callbacks and submission took 0.1200–0.2307 ms. Scope publication took 3.4–8.7 µs. Completion latency was 7.134–18.820 ms. In this run, 9 of nine samples exceeded 5 ms of worker time and 0 exceeded 0.3 ms of game-thread time.

Across 99 batches from suites with zero failures, 16 exceeded the worker target and 0 exceeded the game-thread target. In three standalone runs the worker took 3.443–5.261 ms. Of those 27 batches, 2 exceeded the worker target and 0 exceeded the game-thread target. These local timings include intermediate builds. Keep both targets under review on packaged hardware. The [0.4 record](../Tests/Results-0.4.0.json) measures the older owner layout.

The four loopback runs used 30 fps hosts with simulated loss and lag. Across 36 batches of 100 hits the shared read took 1.006–1.573 ms on the worker and 0.175–0.347 ms in the callback. The median time from submission through both guest acknowledgements was 266.7 ms. This includes frame scheduling and network travel. See [the network protocol](../Tests/Network.md) for authorization and reconnection checks.

The [committed view](../Source/ExtendedSQLAttributes/Private/ESGAttributeWatchTests.cpp) covers replacement, cancellation, visibility changes and stale reads. [Ordered pools](../Source/ExtendedSQLAttributes/Private/ESGAttributePoolTests.cpp) covers competing payments after 100 fractional hits, receipt replay and the order of shields, damage and cap changes. The [durable cases](../Source/ExtendedSQLAttributes/Private/ESGAttributeDurableTests.cpp) cover the seven operations, filtered views and selector versions, dependency updates, provider binding, protected purchases, directed and symmetric links in two scopes and receipt replay. [Model100k](../Source/ExtendedSQLAttributes/Private/ESGAttributeModelTests.cpp) uses seed 412998 for 100,000 native evaluator calls against a separate integer model of healing, loss, division, assignment, shields, price refusal, nonlethal floors and stale owner generations. It compares balances, outcomes and ordered event rows after each call. This is an in-memory comparison. It does not measure SQL throughput.

Cross-owner formulas, area and relationship subscriptions, endpoint retirement policies and shared payment reservations require project integration. [Native cases](../Source/ExtendedSQLAttributes/Private/ESGAttributesTests.cpp) exercise step order, shields, strongest selection, exact debits, protected writes and reloaded state.
