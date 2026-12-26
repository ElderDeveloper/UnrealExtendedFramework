# Encounter Director

Enable `director`. Submit these host-authored actions as one Rules plan to open a gate and reserve its last place. Times use the request's world milliseconds. Repeating the original Rules request recovers the same answer.

```json
{"do":[
  {"do":"director_set_capacity","bucket":"venue","capacity":1},
  {"do":"director_start","source":"gate_a","seed":21,"threshold":3},
  {"do":"director_trigger","source":"gate_a","occurrence":"opening","amount":3},
  {"do":"director_reserve","source":"gate_a","revision":1,"fire":"fire_1","entry":"visitor","subject":"resident","costs":{"venue":1},"sites":{"square":{"score":10,"safe":true},"hall":{"score":5,"safe":true}}}
]}
```

On commit, send the selected destination and delivery key to the host provider. The project captures terrain, geometry, visibility, roster, world session and binding evidence. A provider must resolve an uncertain previous delivery by its key before creating another subject.

```json
{"do":"director_confirm","source":"gate_a","entry":"visitor","generation":1,"delivery":1,"destination":"square","safe":true,"binding":"resident_life_4"}
```

* A source opens at revision 1. `director_set_intensity` takes its revision and a nonnegative intensity in thousandths. A change advances that revision. `director_start` supports an optional weighted `pool` of up to 128 child IDs and a `draws` count without replacement. Armed sources only accumulate amounts from selected children.
* `director_trigger` consumes one unique occurrence. The threshold remainder, attempt ordinal, chance per million, warning delay, cooldown, maximum fires and per-pass limit survive reload. Each hit schedules one named fire. Consume a due fire with `director_reserve`. Omit the fire for direct admission. Supply a fresh occurrence with amount zero to drain deferred crossings.
* `director_plan` takes source, participant, occurrence, bucket, target and a `mix` keyed by member ID. A member has subject, positive integer cost, weight and optional min, max, scale, cap, eligible, minimum intensity, chance and subject_chance. Weight is divided by the square of one plus current subject copies, then quantized to thousandths. The target gates new picks. Capacity must cover the complete per-pick cost. Use the returned group count to expand checked reservations in the same host plan. Draw version 1 uses independent purpose strings in [ESGWorld.h](../Source/ExtendedSQLRules/Public/ESGWorld.h).
* Each reservation lists all positive bucket charges. The highest safe site score wins, with ID as tie break. `director_redirect` takes the current source, entry, generation, delivery and a new site set, then advances delivery. Confirmation retains the charge. `director_read` accepts an entry or source. `director_load` and `director_capacity` accept a bucket and return its current use and limit respectively in `value`.
* `director_stop` closes admission at the expected source revision. The owner drains each survivor through `director_transfer` or `director_retire`. Both require the entry's current source, generation and delivery. Transfer requires an accepting receiver, `accepted:true` and replacement costs. Retirement records one outcome ID and releases the site. Put eligible rewards in the same Rules plan.
* Set `permit:true` on capacity and load to use independent action limits. The largest positive value in `bonuses` applies. `director_acquire_permit` takes permit, holder, ttl and costs. Transfer to a receiver or release with the current holder and fence through `director_transfer_permit` and `director_release_permit`. Call `director_expire_permits` before arbitration. Shrinking a limit lets holders drain.

## Rotate the last permit

The host submits the current contenders together. Each holder supplies a permit ID, a positive TTL and the complete cost map, including the contested lane.

```json
{"do":"director_acquire_permit","lane":"stage","candidates":{
  "ada":{"permit":"ada_show","priority":2,"from":20,"until":60,"ttl":10,"costs":{"stage":1,"hall":1}},
  "zoe":{"permit":"zoe_show","priority":2,"from":20,"until":60,"ttl":10,"costs":{"stage":1,"hall":1}}
}}
```

Configure both permit capacities first. A pass checks up to 128 contenders, skips ineligible, future, expired or blocked requests and chooses the highest priority that fits. Equal priorities rotate in stable holder order after the last winner for that lane. The cursor advances with the grant. The result includes holder, permit, fence, expiry and wait in milliseconds since `from`. The host supplies the live candidate set each pass and removes cancellations. A transferred permit retains its costs and deadline under a new fence. Expiry owns the deadline tick. Run `director_expire_permits` to recover expired capacity.

[Native tests](../Source/ExtendedSQLDirector/Private/ESGDirectorTests.cpp) include `Director.PermitRotation`, which reopens a durable session between child transfer and expiry. It checks the next winner, stale holder release after ID reuse and simultaneous lane and region charges. Other tests exercise gate contention, rerouting, survivor transfer and threshold carry.

## Consume committed events

Supply an `event` and optional exact field `filter` on `director_start` for a source driven by the Rules ledger. The reader starts immediately after events already visible at creation. Poll committed batches of up to 128 records with `director_poll`. Its `through` advances past filtered entries. Its `matched` counts matching records in the batch. `attempts`, `fires` and `progress` are running totals. The reader pins unread history until stop, so schedule regular polls even during quiet periods. Lower the poll limit when many events cross thresholds together.

```json
{"do":"director_start","source":"fair","session":"spring","event":"festival","filter":{"region":"port"},"threshold":3,"warning":10,"provider":"residents","version":2}
```

```json
{"do":"director_poll","source":"fair","session":"spring"}
```

Matching records use their integer `amount` or one. Filter decisions, original event evidence, warning due times and the cursor commit together. Direct triggers cannot feed a ledger source. Check `director_ready` with source and fire before consuming the warning. A reservation carries `warning.context.payload` through provider handoff, even if the player who caused the event has left.

## Check a placement and admit a group

```json
{"do":"director_query","source":"fair","kind":"ground","checks":8,
 "sites":{"square":{"score":9,"safe":true,"loaded":true,"terrain":true,"reachable":true,"clear":true,"cells":["approach"]}},
 "fallback":[{"hall":{"safe":true,"loaded":true,"terrain":true,"reachable":true,"clear":true}}]}
```

The query takes the same spatial evidence as a reservation. It reports a boolean `value`, selected `destination` when available, and how many sites were checked. Use up to eight ordered stages with at most 128 unique sites total. Duplicate IDs fail validation. A stage ranks by descending integer score and then stable ID. The check limit covers all stages.

The host resolves the subject kind and captures facts. Set `safe` explicitly. Any occupied, forbidden, protected or out-of-range candidate fails. A `logical` site needs no physical checks. An `air` site requires loaded, reachable and clear. A `ground` site also needs terrain. An explicitly unloaded ground site can hold its place for `hold_ms` from 1 to 60000. Confirmation rechecks safety and requires loaded terrain. Call `director_expire` at or after the deadline with the source, entry, generation and delivery to release a pending hold. Expiry releases an entire pending group.

Site IDs and up to 32 `cells` per site share the same exclusive claim space across sources in the scope. For a party, submit `director_reserve_group` with group ID, source, revision, optional session and fire, and an array of up to 32 `members`. Each member supplies its own entry ID, subject, costs and candidates. Submit `director_confirm_group` with source, group, optional session and a `members` object keyed by entry ID. Each value supplies the normal confirmation evidence. A failed member rolls back the whole operation. Use this path when the provider can present all bindings together.

## Recover an interrupted delivery

Give each host session a fresh flat ID. Once assigned, include it in source mutations. For each external creation, first commit `director_dispatch` with source, session, entry, generation, delivery, destination and fresh safety evidence. Then let the provider realize the subject under that stable delivery key. Confirm with the same fields and a binding ID. Reusing a pooled ID requires an increasing `binding_generation`. A live binding is exclusive.

```json
{"do":"director_restore","source":"fair","previous":"spring","session":"summer","revision":1,"provider":"residents","version":2}
```

```json
{"do":"director_reconcile","source":"fair","session":"summer","entry":"visitor","generation":1,"delivery":1,
 "evidence":"lookup_8","result":"found","destination":"square","safe":true,"binding":"resident","binding_generation":4}
```

On host replacement, restore before accepting callbacks or refill work. A mismatched or missing pinned provider suspends the source and advances its revision. Restore again with the expected provider and a fresh session after repairing it. The host performs the world lookup and supplies its evidence ID. A found result binds the existing subject. An unknown result holds the allocation and blocks retirement. A verified missing result allows another delivery with an advanced ordinal while open, or finishes cleanup when stopped.

* Durable sources retain warnings, reservations, allocations and outcomes. The host schedules refill and expiry using authoritative world time.
* A rebuildable source can `director_park` a live entry, giving up its claim and advancing its generation. `director_wake` takes fresh sites and reacquires its costs with the next delivery. Harvesting a live entry permanently excludes that destination for this source.
* A transient source requires a session. Restore expires known work and keeps uncertain dispatches for lookup. If the provider finds an old staging object after expiry, `director_reconcile` returns `cleanup_required:true`. Its binding, placement and charge stay reserved. The entry remains unresolved and emits no realization. After the provider has removed that exact object, send `result:"missing"` with the same binding and generation and fresh evidence. The resulting expiry frees those reservations and cannot pay a reward. An unknown result keeps them held.

For an ordinary source stop, transfer surviving entries when another source should inherit cleanup. Include `receiver_session` for a session-bound receiver. Optional `receiver_revision` fences an acceptance. Unchanged charges survive a capacity reduction.

Define optional `rewards` on the source as an object mapping outcome IDs to Rules action arrays. Only the current owner's live retirement runs that outcome's actions. Cancellation and expiry never pay. Failed actions roll back the retirement. A replay returns the receipt without a second grant.

Keep planner queries, placement facts, lookup evidence and control operations on the host. Use `director_view` for a guest. The [durable tests](../Source/ExtendedSQLDirector/Private/ESGDirectorRecoveryTests.cpp) use host-supplied evidence and SQL restarts. They cover placement, ledger rollback, owner races, binding reuse, harvest, provider loss and transient cleanup. Live terrain capture, lookup adapters and multiplayer transport checks belong in the integrating project.

## Time a source independently of pressure

```json
{"do":"director_start","source":"festival","session":"spring","catalog":1,
 "provider":"market","version":1,"seed":100,"intensity":0,
 "first":10,"interval":30,"warning":5,"marker":"bell","duration":100}
```

Add `interval` for recurring work. The first tick is relative to start and defaults to one interval. An optional `timer_amount` defaults to one. A pooled source can name its armed child using `timer_child`. The independent timer works even when pressure is zero. Avoid the reserved `timer_`, `region_` and `ledger_` occurrence prefixes on direct triggers.

```json
{"do":"director_advance","source":"festival","session":"spring","revision":1,"limit":2}
```

Run this host action on a Rules wake. Expiry and source closure precede new work. Reaching `duration` closes admission and discards overdue timer work. Otherwise the pass evaluates up to 64 boundaries at their original logical times and returns `count`, cumulative attempts and fires, `next`, `more` and the oldest processed delay in `overdue`. Use a fresh request for the next page. An unresolved restore blocks further admissions until lookup finishes.

For pressure refills, pin an optional curve in thousandths at creation, such as `"curve":[{"at":0,"value":600},{"at":40000,"value":1000},{"at":55000,"value":1400}]`. Times are strictly increasing world milliseconds from start. Up to 64 points are supported. Pressure clamps at the endpoints and interpolates with half-up integer rounding, then multiplies by current intensity in thousandths. `director_plan` returns effective `intensity`, scaled `target`, `used` and remaining `vacancies` in budget units. The host resolves the project's base attendance or difficulty formula.

## Admit competing participants

```json
{"do":"director_admit","source":"gate_a","revision":1,"contenders":{
  "ada":{"entry":"visitor_a","due":30,"priority":1,"subject":"resident",
         "sites":{"square":{"safe":true}},"costs":{"venue":1}},
  "zoe":{"entry":"visitor_b","due":30,"priority":1,"subject":"resident",
         "sites":{"hall":{"safe":true}},"costs":{"venue":1}}
}}
```

Submit the current host snapshot of up to 64 contenders and 512 candidate sites in total. A contender uses the same individual site limits as a reservation. Earlier due time and then higher priority win. Ties rotate by stable participant ID within the priority class. Unavailable capacity or an unsafe site skips this contender. Only an actual reservation advances rotation. The response includes `wait` in world milliseconds from the original due time. Remove accepted work before submitting the remaining set.

## Compose a party-scaled formation

```json
{"do":"director_plan","source":"siege","revision":1,"bucket":"field","group":"squad",
 "participants":["zoe","ada"],"difficulty":1500,"party":1500,
 "composition":{
   "leader":{"subject":"boss","cost":1},
   "guard":{"subject":"soldier","mode":"scaled","cost":1,"min":4,"max":4},
   "stacks":{"subject":"cache","mode":"each","cost":1,"quantity":3}
 }}
```

The example yields one fixed boss, nine guards and one stack of three items per participant. Each stack consumes one entry. Members follow stable ID order. Per-participant entries use sorted IDs. A scaled member rolls an integer from `min` through `max`, multiplies by both thousandth factors and rounds the full product half up, respecting the minimum. The preview reports counts, assignments, total cost and whether the whole addition fits the named bucket. Each group is limited to 32 entries.

To commit, submit the same input as `director_wave` with `slots` containing one placement query per ordered entry. The host recomputes the composition. It reserves every destination and stores the participant roster in one plan. Confirm the resulting group through `director_confirm_group`. A failed placement or aggregate hard limit leaves no partial group. Use explicit `director_reserve_group` member charges for a formation that spans multiple dimensions.

## Upgrade a habitat and its bindings

Pin an integer `catalog` at start and supply it during restore alongside the expected provider version. Restore checks both directions of the active charge and placement records, verifies live bindings, clears the old audience and suspends incompatible sources. Matching restore releases expired ground holds and marks uncertain dispatches for lookup. Source timers, harvest markers and prior outcomes survive.

```json
{"do":"director_migrate","source":"grove","session":"spring","revision":2,
 "catalog":1,"to_catalog":2,"provider":"trees","version":3,"to_version":4,
 "available":["oak","shrub"],"rename":{"sapling":"oak"}}
```

Map active subject references against the complete new allowlist. A missing reference rolls back the change. Renaming an unresolved delivery is refused until the provider settles it. A renamed pending entry advances delivery so an old callback cannot activate the replacement. Once migrated, continue under the returned revision. Historical outcomes retain their earned subject and the spent location remains spent.

```json
{"do":"director_rebind","source":"grove","session":"spring","entry":"tree",
 "generation":1,"delivery":1,"previous":"pooled","previous_generation":2,
 "evidence":"staged","binding":"pooled","binding_generation":3,
 "destination":"pond","safe":true}
```

For a confirmed live entry, supply the old binding identity and lifetime, new binding, provider evidence and current safety. This emits `entry_rebound` without another realization or capacity debit. Include binding and binding generation on callbacks to reject recycled actors. On retirement, an optional unique `outcome_id` stores a business receipt under the world scope. An exact same-session retry by the original issuer can then recover its answer after transport receipt pruning. Conflicting inputs cannot reuse that outcome.

## Authorize a warning

```json
{"do":"director_publish","source":"festival","session":"spring","visibility":0,
 "viewers":{"alice":"participant","bob":"spectator"}}
```

Replace the complete audience with the expected visibility revision. An empty map revokes everyone. Up to 128 recipients may be named. Ask `director_view` with the source and optionally the captured visibility revision. A spectator gets public state, revisions and live count. A participant may also see the earliest outstanding warning time and explicitly configured public marker. Seeds, pool draws, payloads, sites and bindings stay private. A resolved guest `director_read` follows this same projection. Recheck access before delivering a cached answer. The host owns revocation of streams already in transit.

## Release checks

Run `UnrealExtendedSQLGameplay.Director` for the [lifetime cases](../Source/ExtendedSQLDirector/Private/ESGDirectorLifetimeTests.cpp) and [fixture matrix](../Source/ExtendedSQLDirector/Private/ESGDirectorMatrixTests.cpp). They interrupt migration, prune request history, replace an actor, catch up a timer, revoke a viewer, close a shop during arrival and block the last member of a scaled formation.

[ReleaseMatrixSQL](../Source/ExtendedSQLDirector/Private/ESGDirectorQualificationTests.cpp) compares paired runs for a market resident, a rebuildable oak and a transient archer. The first run advances every 10 ms. The second catches up three intervals together and reopens the database between delivery stages. Both runs change provider sessions, lose access to the provider, replay the accepted and saturated requests and retry a lookup after redirection. The test compares ordered timer events, matching request outputs and revisions, wait times and exact guest fields. It verifies a 20 ms initial wait, a 50 ms wait on refill, a spent habitat site and a cleanup fence on the expired archer. The resolver selects the public view, and the host's `FESGRequest::Disclose` callback suppresses the cached response after revocation.

`AdmissionRates` runs 12 admissions per party size from one through four with 64 candidate sites per player, an inaccessible participant, restart and saturation. It logs catalog version, capacity, peak live bindings, SQL steps, bound bytes, wait age and p50, p95 and p99 host plan times. These SQL fixtures use recorded host facts. Measure actual actor populations, terrain, transport and frame costs separately in a packaged host.
