# Simulation

Enable `simulation`. This host-authored plan demonstrates a prefix withdrawal while later production stays pending. Use distinct request IDs for subsequent writes and keep the same operation ID for a retry.

```json
{"do":[
  {"do":"simulation_production","resource":"tray","generation":1,"action":"open","unit":"parts","balance":10},
  {"do":"simulation_production","resource":"tray","generation":1,"action":"append","operation":"first","amount":3},
  {"do":"simulation_production","resource":"tray","generation":1,"action":"append","operation":"tail","amount":2},
  {"do":"simulation_production","resource":"tray","generation":1,"action":"withdraw","operation":"take","applied":0,"through":1,"recipient":"worker","amount":4,"space":true}
]}
```

The worker has 4 units. The tray stores 9 through sequence 1, with 2 more pending. Inspect the resource using action inspect. A flush folds through a named cutoff. Close with the expected applied sequence to freeze admission and drain all accepted changes. Pickup requires the new applied sequence, recipient and confirmed space. A full destination leaves 11 units under the same closed generation. Successful pickup permits a new generation. Credits live in the simulation's per-recipient unit ledger. Integrating external inventory requires a corresponding checked adapter.

An optional `owner` on open binds debits, holds, closing and generation replacement to that issuer. A trusted producer can append. The inspection response reports `balance` through the applied cursor, `pending` units after it, `display` for their sum, unexpired `held` units and immediately `available` committed units. Include the last `revision` on a write to reject stale proposals.

```json
{"do":"simulation_production","resource":"tray","generation":1,"action":"hold",
 "operation":"morning_order","amount":4,"recipient":"worker","ttl":2500}
```

Use the hold operation ID as `hold` on an exact withdrawal for the named recipient, or release it with a new `operation` and action `release`. One stream admits up to 128 concurrent holds. Holds draw only on committed balance. Expiry wins at equality. Unrelated withdrawals must leave enough for every live hold, and closing waits for them to settle. An operation retry must match both issuer and canonical intent. The domain receipt survives pruning of the transport receipt in the current generation. A stale generation cannot spend a replacement's stock.

## People and tasks

* `simulation_register` stores agent, generation and seed. `simulation_assign_duty` takes agent, generation, wake token, duration and a duty or routine. A routine is an array of steps. Each step maps stable duty IDs to weight, eligible, from, until and chance per million. Selection uses sorted IDs and a separate chance draw. A pass with no eligible winner yields until a later tick. A named post is exclusive. Send a verified interrupt for early reassignment.
* `simulation_resource` defines generation and capacity. `simulation_ticket` takes a unique ticket ID, holder, costs and generations keyed by resource, wait limit, lease ttl and priority. `simulation_advance` expires old holds before granting queued requests. Use an optional eligible map for current host checks. Priority ages by one per second up to 100, then enqueue sequence wins. A ticket skipped three times blocks later conflicting admissions. Zero capacity or a new generation invalidates the complete paired lease.
* `simulation_lease` supports arrive, renew and release with ticket, holder and fence. Supply verified route and destination evidence for arrival and renewal. Expiry wins at equality. `simulation_read` inspects one ticket, agent, resource, scene or interval.
* `simulation_scene` takes a scene ID, deadline, optional quorum and roles. Each role maps candidate IDs to eligibility booleans. A bounded search resolves the whole cast before optional reserve actions. `simulation_signal` takes scene, generation, role and member. A replacement with eligible advances the wait generation and preserves other roles' accepted signals. Timeout or cancel closes the wait once. Add checked actions to settle the outcome.
* The original single-span form of `simulation_interval` takes an interval ID and contiguous from/to boundaries in world milliseconds, starting at zero. Integer rate and denominator carry remainders across chunks. Supply the rate and money fields with each span. This form reports each span separately. Use the timeline form below when an interval spans multiple consequences or needs a single final settlement.

## Reconcile and upgrade workers

```json
{"do":[
  {"do":"simulation_register","agent":"pilot","generation":1,"role":"porter","hired":true,
   "profile":"freight","version":1,"home":"station","skill":7},
  {"do":"simulation_census","role":"porter","target":2,
   "pool":{"pilot":{},"visitor":{"generation":1,"skill":4,"eligible":true}}}
]}
```

Each active identity counts once. The census fills eligible vacancies in stable ID order. It accepts up to 512 candidates and adds up to 64 workers per call. A candidate can have a Rules `when` condition. Existing agents take precedence over candidates. A lower target retires uncommitted agents in reverse ID order. Hires, assigned or paused workers, active scenes, queued wakes and approaching or occupied holders remain pinned. Read `count`, `pinned`, `added`, `removed`, `shortfall` and `more` from the response. Re-registering a retired ID requires a larger generation. Its old visibility grant cannot expose the replacement.

```json
{"do":"simulation_upgrade","agent":"pilot","generation":1,"token":3,
 "version":1,"to_version":2,"rename":{"move_old":"carry","rest_old":"rest"},
 "available":["carry","rest"]}
```

Supply the complete allowed duty set. An upgrade rewrites current work, scheduled duty, shifts and routine alternatives together. Missing steps or merged alternatives reject the entire transition. Handles for active routes and jobs must be settled before this profile change. The new wake token advances while the original due tick, ordinal and stable step IDs survive. Validate a release on a private generation before allowing it on a live host.

## Offer and interrupt a job

```json
{"do":[
  {"do":"simulation_offer","job":"crate","duty":"load","role":"porter","skill":4,
   "priority":2,"duration":100,"deadline":150,"interruptible":true,
   "actions":[{"do":"rule_change","key":"wages","amount":5}]},
  {"do":"simulation_assign_job","agent":"pilot","generation":1,"token":1,
   "offers":{"crate":{"revision":1,"reachable":true,"cost":12}}}
]}
```

Each offer represents one exclusive assignment. Supply optional `requires` IDs of earlier jobs and a Rules `when` condition. The host supplies at most 128 candidate offers with expected revisions, reachability and path cost. A candidate must fit its role, minimum skill, deadline, dependencies and Rules guard. Score is priority times one million minus path cost from 0 to 999999. Equal scores use the lowest ID. A successful decision records the strongest rejected alternative and reason. The trusted host can inspect the decision with `simulation_read` by agent or inspect the assignment by job.

```json
{"do":"simulation_work","agent":"pilot","generation":1,"token":2,
 "job":"crate","revision":2,"action":"complete","verified":true}
```

Use the returned token and job revision. Completion rechecks the guard and due time and commits payment under the original issuer. A higher priority assignment can preempt one interruptible job at a verified safe point with `safe:true`. Explicit `pause` has the same check. The previous job keeps its remaining work. After the urgent job, `resume` needs fresh `verified` evidence and rechecks requirements. A `cancel` transition runs any `compensate` actions once. Cancel affected downstream offers explicitly if their dependency fails. The host submits the offers and safe-point evidence.

## Scheduling after a stall

Register the agent, then use the returned token to schedule its work. The host can inspect `simulation_next_duty` for the next due tick and arrange a Rules wake. No actor is required.

```json
{"do":[
  {"do":"simulation_register","agent":"driver","generation":1,"seed":17},
  {"do":"simulation_schedule","agent":"driver","generation":1,"token":1,"line":"station",
   "due":0,"duration":10,"until":20,"priority":10,
   "shifts":[{"from":0,"until":5,"priority":2,"duty":"inspect","post":"desk",
              "when":{"ask":"rule_read","key":"alert","is":0}}],
   "step_ids":["chores","breaks"],"routine":[
     {"sweep":{"weight":2},"restock":{"weight":3}},
     {"lunch":{"chance":500000}}]}
]}
```

After the host clock reaches 20, submit a bounded page.

```json
{"do":"simulation_dispatch","limit":2}
```

* Due time sorts first, then higher priority, stable line ID and enqueue sequence. A late dispatch advances from the original due time. Each decision carries `logical_at` and its next `due`. An active shift with the highest priority wins, with a stable duty ID tie break. A shift boundary can shorten the ordinary duration. Without a winning shift the scheduler tries the assigned duty and then the weighted routine.
* Routine choices filter time windows, eligibility, post availability and optional Rules `when` questions. Zero-weight and missed-chance steps fall through. If all steps fail, the agent waits for a strictly later wake. Stable `step_ids` preserve draw identity across reorderings. Live Rules conditions observe the current authoritative facts. Represent historical changes with explicit shift boundaries or a pinned interval.
* Each agent has one pending wake. Scheduling again with the current token supersedes it. A direct successful duty assignment clears it. Replacing a held post before it is due needs a trusted interrupt. An `until` boundary releases the post and places the worker in `idle`. The scheduling issuer is retained for decisions.
* `simulation_next_duty` accepts an optional agent. Its `value` is the next due tick or -1. `count` counts scheduled agents and `more` indicates due work. A dispatch returns the same summary plus ordered `decisions`. Use a fresh request for each subsequent page and repeat the original request key after a lost reply. A page admits up to 64 decisions across at most 512 active schedules. The host owns wake delivery and the frame budget. The current implementation scans pending schedules in a scoped plan.

## Competing for a platform

Set optional `revision` on `simulation_resource` to guard configuration updates. A new resource begins at revision zero. A successful update returns the next revision. Reducing positive capacity releases expired claims first and revokes the newest reservations before displacing occupants. Revocation frees every resource in the lease. Waiters that no longer fit are cancelled. Replacing a destination requires a new generation.

Include an optional `route_revision` on a ticket to require the same revision at arrival and renewal. `ready_at` sets the earliest arrival tick. The host supplies `verified` after checking the complete path. An optional `generations` map on the lease command must match the complete ticket. Release still requires the holder and current fence.

```json
{"do":"simulation_capacity","resource":"platform"}
```

The returned `value` is physically free capacity. `waiting`, `reserved`, `occupied` and `expired` count units. Expired units remain held until the writer releases them. `simulation_advance` processes expiry before admission. Only real admissions conflicting with a waiting request count against its three allowed bypasses. Repeated polling cannot consume them. After three bypasses, lower-ranked competitors sharing a required resource wait for capacity to accumulate. Unrelated destinations continue admitting.

## Travel without an actor

Reserve a ticket for the agent through `simulation_ticket` and `simulation_advance`. The lease must last beyond arrival. Use the current agent token and the ticket's fence.

```json
{"do":"simulation_travel","agent":"train","generation":1,"token":1,
 "ticket":"inbound","fence":1,"route_revision":1,"duration":60,
 "origin":{"x":0,"y":0,"z":0},"goal":{"x":600,"y":0,"z":0},
 "complete":true,"verified":true}
```

The host captures the complete path and supplies each straight segment using integer coordinates from minus ten million to ten million in project units. Duration is 1 to 100000000 world milliseconds. Sampling applies the elapsed fraction to each displacement with integer truncation toward zero. Unloading a body leaves the journey intact. A route change supplies the current segment and token. On the same ticket, advance the route revision. A different reserved ticket releases the old lease in the same commit. Both changes use the sampled current point as the new origin. Closure, replacement or expiry freezes the traveler at the interruption point in a waiting state.

```json
{"do":"simulation_arrive","agent":"train","generation":1,"token":2,"segment":1,
 "ticket":"inbound","fence":1,"route_revision":1,"generations":{"platform":1},
 "verified":true,"complete":true}
```

Recheck the route and every destination generation on arrival. A tracked journey can only occupy through this operation. Optional `actions` can signal a scene or perform other checked work with the same arrival. Keep geometry tests, route revision capture and ordering of same-tick invalidations ahead of arrivals on the authority.

## Publish a viewer timeline

```json
{"do":"simulation_publish","agent":"train","generation":1,"revision":0,
 "viewers":{"alice":"member","bob":"spectator"}}
```

Publication replaces the full audience at the expected revision. Send an empty object to revoke everyone. There are up to 128 viewers per agent. Ask `simulation_work_state` by agent as the authenticated viewer. Both roles receive the agent, lifetime, access revision, continuation token, activity in `value`, start, end and any sampled position. Only a member gets the active goal. Job alternatives, wages, seeds, ticket keys and future work remain private. Include the captured generation, revision and token to reject superseded reads. Recheck permission before delivering a queued answer, revoke obsolete streams and discard segments from previous lifetimes in the host transport. Keep raw `simulation_read`, dispatch traces and the event ledger on the host.

Resolved guest requests can ask `simulation_next_duty` only for an agent published to that viewer as a member. The answer carries the next deadline in `value` and whether work is due in `more`. The host keeps the global queue, ordering and dispatch controls. Guest tickets and leases require the issuer as holder. A guest can signal their own assigned role and receives only the scene ID, generation and state. Scheduling, assignment, capacity changes, admission, journey completion, casting, cancellation, replacement and payroll run under host authority.

### Reuse an actor or sample without a body

Use one [FESGSimulationCursor](../Source/ExtendedSQLSimulation/Public/ESGSimulationCursor.h) per viewer and visible agent on the game thread. Call `Begin` with the scope, authenticated viewer, viewer lifetime, agent ID, generation and access revision. It replaces the supplied query object with a `simulation_work_state` request. A new read supersedes an older reply. Changing the access revision or subject clears prior presentation immediately.

Run the query as a host preview at the authoritative time and recheck access before delivery. Pass the approved output to `Accept`. The echoed ticket orders replies. It grants no permission. `Sample` takes a projected host time in milliseconds. A member can interpolate from the last sample to the current goal. A spectator sees only the sampled point until the next authorized update.

Use `Attach` with a movable, local presentation actor and keep its returned handle for `Place`. `Detach` or destroying the actor leaves the SQL appointment untouched. Attach a replacement to the same cursor to continue. Every attachment supersedes old handles. On denial, revocation, disconnect or epoch change, call `Reset` immediately and hide or recycle the body through the project's presentation system. The cursor holds a weak actor reference and never publishes an arrival.

## A pinned interval across rollover

Submit the following with the host clock at 8 or later. Timing is in integer world milliseconds. The first request pins the timeline, version and issuer. `from` and `to` describe the requested range. The writer resumes from the committed cursor, accepts overlap, refuses gaps and never advances past the host clock.

```json
{"do":"simulation_interval","interval":"workshop","version":4,"from":0,"to":8,
 "overdue":30,"mode":"exact","limit":2,
 "timeline":[
   {"to":5,"rate":1,"denominator":3,"day":1,"gross":100,"due":50},
   {"to":8,"rate":2,"denominator":3,"day":2,"gross":5,"due":12}
 ]}
```

The first request covers (0, 2] and carries two thirds of a unit. Resume under a new request ID using the stored data.

```json
{"do":"simulation_interval","interval":"workshop","version":4,"from":2,"to":8,"mode":"aggregate","limit":2}
```

The first day covers (0, 5]. Its 100 gross pays 30 overdue and 50 due, leaving 20 income. The second day pays 5 of 12, leaving 7 debt. The new work rate starts after tick 5. The final balance is three units with two thirds carried. Read the saved summary through `simulation_read` with the interval ID.

For a reconnecting owner, route `{"do":"simulation_read","interval":"workshop"}` through a trusted resolver. A completed timeline returns the final totals, per-day balances, units, version and cursor. The issuer must match the original timeline owner. Partial, foreign and legacy single-span intervals have no guest projection. A production stream needs an explicit `owner` for guest access. The host owns new deltas and any shared workflow. The authenticated owner may inspect or withdraw via an approved plan.

* `exact` consumes one tick per iteration. `aggregate` advances to the next declared boundary or requested end. Both enforce a maximum of 128 iterations per page and 128 boundaries per timeline. The response reports `advanced`, `remaining` and `more` for the requested range. A repeated end advances zero ticks. A nonzero remainder can change denominators only with `convert:true` on the next boundary and an exact integer conversion.
* Place rate, denominator, day, due, gross and checked `actions` on boundaries. Split at every change that can affect observable outcomes. A boundary can include a contingent sale such as `"sale":{"when":{"ask":"rule_read","key":"stock","at_least":1},"gross":100,"fee":10,"actions":[{"do":"rule_change","key":"stock","amount":-1}]}`. The condition rechecks stock immediately before payment. A false condition produces no sale or fee. An unknown answer or failed action rolls back the entire page. The fee reduces proceeds before debt payment. Explicit sale actions own any external fee credit or stock transfer.
* A `simulation_boundary` event carries its original `logical_at`, ordinal and actual allocation. The final boundary emits `interval_settled` once. Per-day balances remain in `days`. Rates, denomination, prices and provider inputs come from the trusted host. This path assumes stable inputs between declared boundaries and does not reconstruct missing history, issue real-world clock credit or infer elapsed time from clients.

Durable cases [ElapsedParity, StockRace and CarryConversion](../Source/ExtendedSQLSimulation/Private/ESGSimulationElapsedTests.cpp) check the timeline against exact replay, rollback and reopening. [PairedShrink and BypassLimit](../Source/ExtendedSQLSimulation/Private/ESGSimulationLeasesTests.cpp) exercise queue and expiry races. [StalledShifts and BlockedRoutine](../Source/ExtendedSQLSimulation/Private/ESGSimulationDispatchTests.cpp) cover stale tokens, shift ordering, post contention and bounded catch-up.

## Interrupt a parallel role

Send `simulation_signal` with `interrupt:true`, the current generation, role and member. The role keeps its place but loses its acknowledgement. The response advances the wait generation and that role’s generation. Other acknowledgements survive. Optional `interrupt_actions` release provider work in the same plan. An interrupted role needs either a verified replacement or `resume:true` and `eligible:true` to signal again. Supplying `role_generation` also checks the specific role lifetime. A deadline still wins ties and closes the entire wait once.

[Native tests](../Source/ExtendedSQLSimulation/Private/ESGSimulationTests.cpp) include two durable recovery cases. `SceneRecovery` interrupts a driver while the guard remains ready, reopens the session, replaces the driver and races timeout against late replies. `ProductionRecovery` submits a withdrawal and tail concurrently, reopens after the debit, rolls back a close and retries pickup after full storage. It checks the issuer’s cumulative `credited` amount for the unit through `inspect`. Four units leave first and eleven at pickup. Reusing the resource ID under generation 2 leaves the new stock untouched. The project schedules individual decisions and supplies path, clock and eligibility evidence.

[ShiftReplaySQL](../Source/ExtendedSQLSimulation/Private/ESGSimulationReplayTests.cpp) compares an uninterrupted freight shift against 15, 30, 60 and 120 Hz host updates. Each frame runs at most one due assignment. A simulated stall crosses the first deadline. A mid-shift restart replays a lost answer and removes local request history before repeating the original four-unit withdrawal. The fixture upgrades both routine steps, reconnects a member, revokes access and compares event sequence IDs, activity fields, occupied places, final stock and wages. Only the delivery timestamp is excluded. Each run must end with a free lane and bay, one sale, 85 paid, 7 due and 11 packages retained. The log reports SQL work, bound bytes, view sizes, maximum lateness, median and maximum request latency and throughput across the four measured updates. The reference is logged as zero Hz. This independent actorless fixture uses the real SQL resolver. Private game fixtures, live transport and engine actor streaming need separate qualification.

## Reproduce the freight and replay checks

Run the `UnrealExtendedSQLGameplay.Simulation` automation group.

* [StreamedBodiesSQL](../Source/ExtendedSQLSimulation/Private/ESGSimulationBodyTests.cpp) spawns and destroys real local actors in a disposable Unreal world. At 15, 30, 60 and 120 Hz it checks a spectator, promotion, an unloaded approach, both reservations after reopening, a new viewer lifetime, a reroute, pooled reuse and revocation with a reply pending. It compares the committed route events and sampled positions, reporting per-tier sample counts, cumulative presentation time, maximum distance error, view bytes and read steps. The fixture models the transport boundary with host previews. World Partition and a remote client remain project checks.
* [CastBudgetSQL and RestoredDepotSQL](../Source/ExtendedSQLSimulation/Private/ESGSimulationRecoveryTests.cpp) check the largest supported cast under default command limits and reject an oversized or impossible cast before paired reservations. The depot test copies a managed checkpoint after external dispatch and restores it into a new writer epoch. It preserves the original 4-unit debit, blocks another dispatch, appends the 2-unit tail and keeps pickup behind a Rules condition until provider evidence confirms delivery. After a full destination and retry, the recovered result must equal the uninterrupted 15-unit ledger. The fixture supplies the evidence locally. Production hosts must reconcile with the actual provider and bind their own dependent actions to that confirmation.
* [FreightJourney and CensusUpgrade](../Source/ExtendedSQLSimulation/Private/ESGSimulationFreightTests.cpp) exercise closure mid-approach, replanning, crew substitution, a late observer, role changes, revocation, safe generation reuse, a refused remap and recovery of the same scheduled continuation.
* [JobBoard and ProductionHolds](../Source/ExtendedSQLSimulation/Private/ESGSimulationWorkTests.cpp) race the last opening, resume interrupted work after restart, check one payment and one compensation, then delete a withdrawal receipt from a disposable fixture before recovering it from the production ledger.
* [ActorlessRates](../Source/ExtendedSQLSimulation/Private/ESGSimulationRateTests.cpp) compares the ordered event stream at 15, 30, 60 and 120 simulated frames per second, with 0 and 32 idle records, shuffled registration, one decision per update, a stall, reopening, a late viewer and a lost reply. Only the actual delivery tick is omitted from equality. The report logs dispatch percentiles, throughput, maximum overdue age, queue depth, SQL steps, bound bytes, one projected view's UTF-8 size and trace array allocation. These are fixture measurements. Packaged frame cost, resident actor memory and real network traffic need measurement on the target host.

## Private town and live freight

Use the [private release comparison](Scenarios.md#private-release-comparison) to run [ProjectTown](../Source/ExtendedSQLSimulation/Private/ESGSimulationBodyTests.cpp). The fixture imports a hire role, commission, seven weighted routine alternatives in four steps and an eligible reciprocal seat pair from the release catalog. It uses a seeded 300 ms test shift, a sale worth 100, one available item and a second day's income of 5 against 12 due. The controls reduce the hire target to zero, close all choices, open a post, upgrade the scheduled duties and unload the approaching visitor's local actor. Each interrupted run reopens the database and recovers the original answer before continuing.

Compare the uninterrupted reference with 15, 30, 60 and 120 simulated updates per second, including a deliberate stall. The test checks the duty at each logical boundary, permits one hire decision per update, and compares ordered events with only actual delivery time removed. The visitor reserves both seats, occupies both, then releases both. One completed sale leaves zero stock. With the current commission, 15 is paid, 7 remains due and 90 stays with the business. The report includes maximum delay, SQL steps, bound bytes, elapsed database time and projected viewer bytes. This compressed shift uses selected catalog fields and a controlled timeline. World Partition, the project's own payroll implementation and a full ambient population need separate qualification.

For a real disconnection, prepare the disposable host from [Network.md](../Tests/Network.md) with Rules and Simulation. Supply the editor command executable, the disposable project and a new output directory on each run.

```powershell
python -B Tests/ESGWorldProbe.py $Editor $Project $Run --mode dedicated --iris 0 --fps 30
python -B Tests/ESGWorldProbe.py $Editor $Project $NextRun --mode listen --iris 1 --fps 60
```

The [probe](../Tests/ESGWorldProbe.inl) terminates the guest process after the SQL withdrawal and before the acknowledgement. A new controller resumes the same test identity after logout. It retries the original withdrawal, receives the authorized route, loses the goal on spectator demotion and receives an empty view on revocation. The [driver](../Tests/ESGWorldProbe.py) compares both guests' views to the host projections under 5% simulated packet loss and 60 ms lag. It checks the closed database for one withdrawal receipt, 4 delivered units and 11 retained units. `Results.json` holds the comparisons. The frame option caps process updates and does not guarantee frame timing.

The host supplies monotonic elapsed time to the managed world before each freight command. The driver measures the interval between terminating the guest and starting the replacement process on its own clock. It requires the gap between the route samples to cover this interval within one millisecond of rounding. It also recomputes each position from the 1,200-unit route and its 120-second duration. A reconnected guest at the original location fails even if both processes received exactly what the server sent.

With Scenarios enabled, append `--travel` for the [two-profile visit](../Tests/ESGWorldTransfer.inl). The same disconnect interrupts a paid stake. The host validates admission against a committed departure, rejects an occupied inventory ID and a duplicate login, and retires the destination writer at export. The scenario claim pays into the export. The returning authority blocks the personal refund once, then applies it once after space opens. The driver checks both files for the denial, delivery and matching transfer records. This fixture uses a server-owned test identity, in-process source attestation and Rules facts for inventory and progress. Real profile authentication, transport of private checkpoints and project-specific merge policy belong to the host. See [Transfer.md](Transfer.md).
