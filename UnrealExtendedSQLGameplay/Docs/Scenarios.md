# Scenarios

Enable `scenarios`. A one-seat time trial can use the following host-authored plan. Readiness binds to the roster revision, so a join invalidates earlier approvals.

```json
{"do":[
  {"do":"scenario_create","run":"trial","seats":1,"quorum":1,"version":1,"trial_ms":60000},
  {"do":"scenario_join","run":"trial","participant":"runner","roster":1},
  {"do":"scenario_ready","run":"trial","participant":"runner","roster":2},
  {"do":"scenario_start","run":"trial","roster":2,"sequence":40}
]}
```

After the host verifies the runner crossed the finish, submit a second request at the authoritative world time.

```json
{"do":"scenario_finish_trial","run":"trial","participant":"runner","life":1,"finish":true}
```

This path only needs Rules and Scenarios. A finish at exactly 60000 milliseconds succeeds. A later finish closes the trial with a loss. The response includes `elapsed` and `success`. Omit `trial_ms` for a conventional run.

* Creation pins a definition including optional admission actions. Join checks the authenticated character, participant ID, seat capacity and expected roster. Optional reserve actions commit with admission to the roster. Start requires a ready party and a quorum of non-spectators. The project supplies the trusted definition, catalog digest, actor evidence, provider capabilities, elapsed loading clock and verified arrivals.
* A fork names its branches and their maximum attempts. A success counts once. A failed attempt advances to the next allowed number. Set the inclusive cutoff with `scenario_evidence` carrying seal and cause. Deliver timely evidence with run, fork, branch, attempt, success and its original cause sequence. Set timeout and drained to close unresolved work only once providers have caught up. Use a fresh fork ID for a repeat phase.
* `scenario_checkpoint` records the current fork state. Pass resume and its number to restore it under a fresh epoch. Include that epoch in subsequent commands. Unfinished attempts rewind. Terminal branch decisions and resolved forks survive, including a fork created after the checkpoint if it already contains a terminal decision. Repeated evidence fails with `stale_attempt` or `stale_phase`, so a completed fork cannot emit a second `phase_resolved`. Put any branch payment in the same Rules plan as the successful evidence. Consumers that process the event asynchronously must deduplicate delivery by the original run and fork IDs. Economic outcomes and participant identities stay outside the rewind. Use the SQL world generation to restore all state together.
* `scenario_member` requires participant and life. Supported actions are fall, revive, disconnect with grace, reconnect, forfeit after grace, extract with a verified gate and withdraw. `scenario_lot` records a provider lot ID, asset, participant and count. Extraction marks held lots claimable. `scenario_settle` seals one result after rounds close. A failed run forfeits remaining cargo and preserves prior extractions. Pair provider transfers with the same plan.

## Authority and visibility

Pass a `seed`, optional team capacities such as `"teams":{"sea":2,"land":1}`, and a safe `late_phase` on creation. Players joining a team provide its ID. A spectator joins without a team. At most 64 active seats and 256 historical admissions are supported. Joining after start requires the configured safe phase and a host-provided sequence after the start. The project verifies the current phase and event position. An active or disconnected admission retains its seat until resolution. A returning player after forfeit needs a fresh participant ID.

Use `scenario_member` with action `team`, a new team and the expected roster for a host-authorized team change. Team, connection and final disposition changes advance the roster. Losing the leader elects the next eligible member in admission order. Disconnect revokes the active view immediately. Reconnect checks the player, life and grace deadline. A spectator can view the run but cannot take cargo, stake, fall, revive or extract.

* `scenario_read` returns shared state, the issuer's latest connected admission and the IDs and life states of current teammates. A final participant loses the live view. Personal claims remain tied to the original owner.
* `scenario_active` and `scenario_can_extract` return a boolean `value`. For extraction supply the participant, life, host-verified gate and the `roster`, `inventory` and `objectives` counters returned by the view. Repeat the same counters on `scenario_member` with action `extract`. These counters are required for resolved guest intents and runs with an exit policy. Also bind the outer request's expected scope revision when checking provider state.
* Recheck disclosure on every replay, disconnect or team change. Compare a captured personal `scenario_read` response with a fresh read through `ESG::ScenarioViewCurrent` before sending a delayed projection. Use a fresh request ID for that check. Pass an empty current view if access was denied. A session-bound run includes a separate public projection ID that changes on each restore even when both copies have the same epoch. Drop obsolete buffered data, replace the recipient's view and revoke old routes in the host transport. Never expose the raw scenario settlement, provider payloads, session authority or host events to guests.

### Revocable personal views

Use [FScenarioViewTransfer](../Source/ExtendedSQLScenarios/Public/ESGScenarioAuthority.h) on the host game thread with the SQL session, scope, run, issuer and a policy that rechecks the authenticated connection. The session must track `rule_scope`. `Refresh` performs one indexed read of the scenario record and applies `scenario_read` to that snapshot. A failed or superseded projection returns an invalid grant. A valid grant is a transient ID for this transfer. It discloses no writer authority. Keep at most one pending read per transfer.

* Call `Next` with the grant, authenticated issuer, sequential byte offset and a limit of 1–16,384 bytes. Send the UTF-8 pieces in order through the project's reliable route. The overall projection is limited to 64 KiB. A refusal clears the outgoing buffer. Discard incomplete data on the receiver when replacing or revoking a transfer.
* A scope commit, a new refresh, a closed session or a failed connection policy invalidates pending delivery. Call `Revoke` immediately on route or identity changes. Even unrelated scope writes invalidate the grant, so batch dependent changes before requesting a projection. Use a new transfer on each restored session. Confirm application with `Confirm` once, after the recipient acknowledges the full projection. Hold dependent replies until then.
* For resolved participant intents, pin `roster` and `connection` from the approved view on `scenario_member` and `scenario_finish_trial` in addition to the life number and any exit revisions. Reconnection uses the reserved seat's previous connection number and current host roster. A resolved `scenario_stake` also requires current life, connection, roster and round revision. Checkpoint, opening, locking, settling and voiding rounds require host operations.

On the owning client use `ESG::FScenarioViewReceiver` for a single authenticated channel. Start it with `Begin` on each ordered grant, supplying an increasing offer serial, the run and verified player ID. A replacement clears the previous data. Forward each ordered chunk to `Append`. The receiver accepts at most 16 KiB per chunk and 64 KiB in total. It validates the complete UTF-8 payload, member identity and projection shape, then waits for the host. Send the final acknowledgement and call `Apply` only after the server accepts `Confirm`. A rejection, change of audience or disconnect calls `Revoke`. Read `Current` only while that grant remains active. The [network probe](../Tests/Network.md) exercises two mid-transfer changes with a real guest.

[ViewTransferSQL](../Source/ExtendedSQLScenarios/Private/ESGScenarioRoundsTests.cpp) changes teams during a 13-byte transfer, rejects a stale application acknowledgement, reconnects under a replacement connection and restores a single managed slot twice. The test runs the guest resolver and transfer in process. It leaves network framing, login verification and travel callbacks with the project's transport.

## Hold seats and travel

Creation can pin a destination, a quote revision and a hard loading limit. For example, use `"destination":"shore","quote":1,"load_ms":30000,"first_ms":4000`. Include the current quote in join, consent and preparation. The host may change the admission actions with `scenario_requote` using the current roster and quote. This advances the quote and requires fresh consent. A seat with travel reservations supplies matching `reserve` and `release` action arrays. Give the payment owner explicitly, since a different host issuer may later release that seat.

```json
{"do":"scenario_prepare","run":"survey","roster":3,"quote":1,"sequence":40,
 "destination":"shore","elapsed":5000,"providers":{"travel":2}}
```

Only stream after preparation commits. The host passes monotonically increasing elapsed milliseconds independently of simulation time. The hard deadline begins at preparation even with no replies. The first eligible arrival can shorten the wait. The preparation response supplies the generation and deadline. In a session-bound run, also supply the current authority and epoch.

```json
{"do":"scenario_arrive","run":"survey","participant":"pilot","generation":1,
 "destination":"shore","connection":1,"elapsed":6000}
```

Only the current authenticated connection can arrive. A reconnect advances its connection number. A departure through `scenario_depart` releases its hold and updates the roster. Use the current roster on `scenario_start` with the same destination, generation and elapsed clock. Start succeeds when everyone required has arrived, or at the deadline with a ready quorum. No quorum at the deadline or an explicit `abort` cancels the run and releases the holds and any configured compensation together. Replaying the answer cannot repeat compensation.

Late arrivals after release require a verified `safe` point and an entry sequence after the start. Until then the member cannot play, fall, extract, acquire cargo or stake. A direct start without travel remains available when creation omitted a destination.

## Reserve sites and join branches

Pin a visit bound at creation, for example `"loops":{"survey":2}`. Use a fresh fork ID for each visit. A phase defaults to one visit, and one run supports at most 128 forks. Branch counts are attempt limits from 1 to 32. A fork has up to 32 branches and 128 eligible site records.

```json
{"do":"scenario_fork","run":"survey","fork":"visit_a","phase":"survey","sequence":40,
 "duration":10000,"branches":{"east":1,"north":1,"west":2},"required":2,
 "needs":{"east":{"tags":["land"]},"north":{"tags":["water"]},"west":{"tags":["ore"],"alternate":["ruin"]}},
 "sites":{"dock":{"tags":["land","water"],"cells":["coast"],"score":9},
          "meadow":{"tags":["land"]},"arch":{"tags":["ruin"]}},
 "on_success":[{"do":"rule_change","key":"gates","amount":1}]}
```

Site requirements are optional per branch. Mark excluded sites `blocked`. Each required branch needs every tag or an explicit alternate tag set. The bounded search prefers primary sites, descending score and then stable IDs. Use `shuffle:true` in a requirement for a seeded tie draw on its own fork and branch. Set `checks` between 1 and 2048, default 512. Site capacity defaults to one. Footprint cells are exclusive across open forks in the run. A failed assignment rolls back the fork. Committed choices, alternate flags and draws persist on the branches until the join. The project coordinates any claims shared by different runs.

An optional duration starts at fork creation in world milliseconds. Seal no earlier than that deadline using the last eligible host input sequence. Late reports can cite an eligible cause through this inclusive boundary. A timeout must show `drained` through the seal. The host merges provider results in source order and supplies this high-water mark. A revision on evidence fences competing transitions. Completion or impossible quorum cancels remaining siblings, releases the fork's claims and executes the matching `on_success` or `on_failure` actions once. A failed action leaves the fork open.

## Trace cargo through a rescue

Use at most 256 provider lot references in one run. Each lot pins its asset, origin, quantity, original player, current participant, beneficiary and restriction. A borrowed lot needs an explicit `original` lender. A container has a count of one.

```json
{"do":[
  {"do":"scenario_lot","run":"survey","participant":"pilot","lot":"samples","asset":"ore","count":6},
  {"do":"scenario_move_lot","run":"survey","participant":"pilot","lot":"samples","inventory":2,
   "action":"split","new_lot":"take","count":2},
  {"do":"scenario_lot","run":"survey","participant":"pilot","lot":"bag","asset":"satchel",
   "kind":"personal","container":true,"count":1},
  {"do":"scenario_move_lot","run":"survey","participant":"pilot","lot":"samples","inventory":4,
   "action":"pack","parent":"bag"}
]}
```

Pass the current inventory revision to every move. The supported actions are split, pack, unpack, consume, transfer and recover. Transfers and recoveries use `to` and move all nested children while retaining each beneficiary. Chains cannot exceed 16 links or contain cycles. Recovery requires a fallen custodian and a standing recipient. Consume only a whole ordinary cargo lot. Split first for partial use. Keep different origins separate through provider merges or crafting. The scenario ledger refuses unrecognized moves. Put the inventory provider's actual changes in the same Rules plan.

On a fall, the host may name eligible ordinary lots in `losses` and supply an `award` reference. The draw, eligible counts, lost lots and life number commit with the participant's state and action list. A revive advances the life number. A run stores up to 64 falls per admission. The original player uses `scenario_reveal` with run, participant and life to read a result and mark it seen without paying again.

| Lot kind | On extraction | On withdrawal or abandonment |
| --- | --- | --- |
| cargo | claimable for the beneficiary | forfeited |
| personal or permanent | retained | retained |
| temporary | revoked | revoked |
| borrowed | return due to the lender | return due to the lender |

Use `scenario_lot_status` for an authorized disposition and count. The custodian can inspect held cargo. Personal receipts remain available to the beneficiary. The receipt key is scoped by run and lot. Transfers to the external inventory or a lender remain the provider's responsibility.

## Publish a private abandonment

After the flush barrier submit a trusted `scenario_prepare_save` with run and optional return destination. Resolve open rounds first. It produces a host-only receipt containing the original run and the resolved abandoned copy. It dispatches no providers, grants no income and advances no day.

```cpp
FESQLSlot Candidate = Slot;
if (ESG::ScenarioSaveCopy(Candidate, Prepared))
{
    Session->SaveSlot(Candidate, {}, OnSaved);
}
```

Use [ESGScenarioAuthority.h](../Source/ExtendedSQLScenarios/Public/ESGScenarioAuthority.h). Keep this transform on an SQL-only slot. It checks the scope revision and the original record before replacing the run on the private generation. A stale preparation fails publication. Prepare a fresh copy after any new commit. Only the save callback confirms publication. For additional provider tables include their prebound cleanup writes in the same slot transform. This helper only replaces the scenario record. The live run keeps its original ownership.

## Close and recover

An exit policy such as `"exit":{"forks":["find","record"],"credit":true,"required":3}` awards one preview point for an accessible gate. `scenario_can_extract` returns `completed` and `required`. Revalidate the gate and revisions on acceptance. Earlier extractions survive the crew's final disposition.

Define `cleanup`, `income` and `rollover` action arrays and an optional `home` destination on creation. Settlement resolves the remaining members and runs cleanup first. Use this phase for accepted Director transfers and released reservations. Success runs income before the settlement request's actions and then rollover. A failed transfer or provider write rolls back the entire transition. For return travel use `scenario_summary` as the original participant and consume the pending travel using `scenario_return` with the participant and destination. If recovery actions fail the return remains pending. Retrying travel never invokes settlement again.

[Route tests](../Source/ExtendedSQLScenarios/Private/ESGScenarioRouteTests.cpp) cover a Rules-only trial, a silent loading barrier, stale arrival, safe late admission, bounded assignments, retry and delayed evidence. [Cargo tests](../Source/ExtendedSQLScenarios/Private/ESGScenarioCargoTests.cpp) use a managed SQL-only slot, two falls, nested custody, prior-generation retention, partial extraction and the separate live return. They also test a failed survivor handoff, successful retry, income before calendar rollover and one absent guest recovery.

## Independent rounds

Open up to 64 draws per run. `scenario_open_round` takes run, round, asset and an exclusive cutoff in world milliseconds. It freezes eligible entrants. Set `limit` up to 128 and `per_member` at or below that limit. A void draw can be repeated with the next `attempt` under the same round name. Attempt defaults to 1. Include it on later operations. Use `scenario_round_status` for the current revision and public accounting. Pass `revision` when racing a reservation, lock or final settlement.

1. `scenario_stake` binds one globally unique stake ID and debit ID in this world scope to the participant, amount and choice. Amounts are positive whole units up to one million. A local `payment` action list runs atomically. Without payment the stake stays pending. Use `scenario_cancel_debit` with stake and debit to invalidate a pending reservation while preserving its eventual refund.
2. A host managing its own payment channel calls `scenario_confirm_debit` with stake, debit, participant, amount and `paid`. For a managed outbox use the flow below. A failed debit pays nothing. A confirmation at the cutoff, after cancellation or after settlement creates a personal refund on the original draw.
3. `scenario_lock_round` closes intake at the cutoff. `scenario_settle_round` may also close and settle in one step. Supply `winner` or a distinct `winners` array. Only paid winning stakes share the pool. The host can supply `fee_bps` from 0 to 10000 and a sponsor contribution up to one million with checked `funding` actions at opening. The fee rounds down on the held pool only. Split the remaining pool plus sponsor by winning amount, round down per stake and retain the remainder. Unpaid tied entrants receive nothing. A losing paid stake records a zero claim.
4. `scenario_void_round` or `"void":true` on settlement refunds held amounts. A funded draw also requires `refund_funding` actions. Each draw balances `total + sponsor = claims + retained + fee + sponsor_refund`. Late money adds the same `late_refunds` amount to both sides. The host owns any posting of fees and retained funds.
5. `scenario_claim_status` returns only the original player's disposition, amount and delivery status. `scenario_claim` checks issuer, stake, asset and amount against a due claim. The host constructs the exact local payment actions. A failed payment rolls back, leaving the claim due. Closing the run preserves unresolved payments and earned claims.

## External payments and recovery

Use [ESGScenarioAuthority.h](../Source/ExtendedSQLScenarios/Public/ESGScenarioAuthority.h) for a session-bound run. Obtain `ESG::ScenarioAuthority(Session)` once per open SQL session and inject this private ID as `authority` into every scenario operation, starting with create. This is mandatory for the managed outbox. After reopening or restoring a copy, issue host-only `scenario_rebind` with the fresh authority, run and saved epoch. Use its new epoch thereafter. Two restores can have equal epochs but their live authority IDs differ. Keep one active writer in the project. A session token only fences commands in its own database.

The following examples omit the injected authority and epoch.

```json
{"do":"scenario_stake","run":"league","round":"race","participant":"pilot","stake":"ticket","debit":"charge_ticket","amount":10,"choice":"red","provider":"bank","version":3}
```

```json
{"do":"scenario_dispatch","stake":"ticket","delivery":"charge_ticket","direction":"charge","provider":"bank","version":3}
```

Submit each stage through Rules. Call `ESG::ScenarioDispatches(Session, Result, Send)` once on the host for a dispatch result. The callback receives only fresh committed dispatch events. Previews, replays and old sessions cannot authorize a send. The external service must deduplicate by delivery key or support authoritative status lookup. Preserve that key through recovery. Avoid calling the underlying Rules outbox operations directly for these entries.

```json
{"do":"scenario_reconcile","stake":"ticket","delivery":"charge_ticket","direction":"charge","provider":"bank","version":3,"dispatch":1,"result":"paid","evidence":"bank_debit"}
```

Use the dispatch attempt returned by dispatch or the host's `rule_delivery` lookup. The draw number remains in `attempt`. Report `unknown` to suspend ambiguous work. A definitive answer requires a provider evidence ID. A `paid` result completes the operation. A debit can be `rejected`. Only a confirmed `missing` answer permits a new send with the same key. A restored pending operation requires lookup first, even if its saved attempt is zero. A cancelled debit confirmed missing closes without a new send.

To pay an earned claim externally, call `scenario_queue_claim` as the original player with stake, asset, amount, a unique delivery ID, provider and version. Use the same dispatch and reconciliation flow with direction `credit`. The queued claim blocks a simultaneous local payout.

## Resume after an upgrade

At creation, pin required provider versions with `"providers":{"quest":4}` and permit regeneration only for the intended categories, for example `"regenerate":{"scenery":true}`. The only supported categories are scenery and population. On resume the host supplies the currently available provider versions. A missing or incompatible version returns `provider_unavailable` and leaves the checkpoint untouched. Reconcile the provider and use a fresh request ID.

```json
{"do":"scenario_checkpoint","run":"voyage","epoch":1,"number":1,"resume":true,
 "providers":{"quest":4},"to_version":2,"rename":{"survey":{"bay":"cove"}},
 "regenerate":{"scenery":true}}
```

An optional migration advances the definition version and renames branch labels on both the stored checkpoint and the restored fork. Targets must be fresh. Fork and consequence identities stay fixed. The result gives refreshed forks, epoch and requested generation counters. Rebuild approved scenery or populations in the host provider using these counters after commit. Identity, entry charges and rewards stay intact. A repeat restore uses the upgraded labels and requires the current epoch.

A surviving terminal branch also retains its evidence sequence. The restored fork rejects a seal below that sequence with `stale_boundary`, including when other branches are still open. This keeps the input boundary consistent with irreversible payments outside the checkpoint.

[Checkpoint tests](../Source/ExtendedSQLScenarios/Private/ESGScenariosTests.cpp) include two durable resumes, missing providers, a renamed parallel objective and a single entry cost. [Round and authority tests](../Source/ExtendedSQLScenarios/Private/ESGScenarioRoundsTests.cpp) run under `UnrealExtendedSQLGameplay.Scenarios`. `RoundEscrow` races two independent debits and two terminal decisions, checks ties, fees and zero payouts, and recovers blocked credit after a void. `RestoredDelivery` deletes request history in disposable fixtures, reopens the live database and restores two SQL copies captured before external payment. A simulated bank callback checks that exactly one debit and one credit dispatch. `RosterAuthority` races the last seat and exercises team changes, leader replacement, reconnection, life and exit revisions. These tests cover SQL authority and recovery within one process. Qualify real provider authentication and live guest revocation separately.

## Private release comparison

Run the [catalog adapter](../Tools/world_fixture.py) from the plugin directory against the trusted project SQL scripts. It reads them into an isolated in-memory database. Choose a new private output path outside the project and plugin. Keep the generated fixture, traces and test databases out of releases.

```powershell
python -B Tools/world_fixture.py ../../../SQL/Database "$env:TEMP/World.json"
```

Run [`UnrealExtendedSQLGameplay.Scenarios.ProjectWorld`](../Source/ExtendedSQLScenarios/Private/ESGScenarioProjectTests.cpp) and [`UnrealExtendedSQLGameplay.Simulation.ProjectTown`](Simulation.md#private-town-and-live-freight) in the isolated Unreal host. Add `-ESGWorldFixture=<absolute path to World.json>` and `-ESGWorldTrace=<absolute path to WorldTrace.json>` to the host command line. Without a fixture the two tests report a skip in their messages. The town test appends `.town.json` to the trace path. After both tests pass, check the two private archives together.

```powershell
python -B Tools/verify_world.py ../../../SQL/Database "$env:TEMP/WorldTrace.json"
```

The survey binds all 13 card rows to 12 quests. It selects one allowed site tag per card and adds the deployment constraint for a location-specific card. It removes one required site, proves failure without an alternate, then supplies a fallback. A spectator shares earned credit under this fixture's policy. A late member earns credit from admission onward. The second run reverses candidate insertion order and reopens at marked decisions. Both runs must preserve the same site assignments, recorded draws, recipients and terminal events across a branch rename and an attempted duplicate award.

The city cases use the 16 release definitions, including six pools, four house games and six games without a stake. The adapter reads entry cost, seat limit, timing, configured ante and payout parameters. For each paid game it selects one winning outcome, funds the liability, leaves a tied nonpayer unpaid and records the earlier prize. Another heat closes with a debit outstanding. The participant disconnects, the heat is voided, and the test blocks then recovers both refunds. Every request runs once in the reference and again in the interrupted pass. A lost response must recover the original receipt with no fresh events. The [archive check](../Tools/verify_world.py) also rebuilds each player's balances from event order and compares stake, sponsor, fee, entry and wallet totals.

This adapter tests the selected rules and consequences using host-owned plans. It does not run the project's encounter actors, minigame UI, random draw engine or native save loader. Project adapters still decide who receives credit and which game outcome is valid.
