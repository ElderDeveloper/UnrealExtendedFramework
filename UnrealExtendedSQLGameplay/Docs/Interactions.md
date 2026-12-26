# World Interactions

Enable `interactions`. Run the example under one authenticated issuer. Only a trusted adapter can supply actions, credentials, binding evidence and verification. For an immediate interaction, submit the begin and finish together. The input helper does this on a tap-only press.

```json
{"do":[
  {"do":"rule_change","key":"keys","amount":1},
  {"do":"interaction_resource","resource":"shared_lock","capacity":1},
  {"do":"interaction_register","object":"left","state":"locked","verbs":{"unlock":{"state":"locked","next":"open","costs":{"shared_lock":1},"actions":[{"do":"rule_change","key":"keys","amount":-1}]}}},
  {"do":"interaction_input","activation":"press_1","edge":"press","object":"left","revision":1,"generation":1,"binding":1,"tap":"unlock","verified":true}
]}
```

* Register each object with a flat ID and one verbs map. An object also owns its default one-place resource. Additional shared resources have a capacity and generation. A verb's `costs` map can name multiple resources. Configure a separate `interaction_resource` for shared occupancy across objects.
* `interaction_offers` takes object, role, part and slot. It selects the highest priority eligible tap and hold, then the lowest order, then ID. Set hidden, disabled and block flags on a verb as needed. `interaction_read` returns an allowlisted state projection, excluding definitions, usage, audience, pose and support links. The project localizes prompt IDs and refreshes focus from committed state.
* `interaction_input` pins an activation on press. Send the current tap and hold IDs, generation, binding and revision. For a hold, send the same activation with edge release, timer or cancel. The host clock chooses hold at equality. An early release unwinds the hold before executing the pinned tap. Resupply verified role, slot, part, quote and reach facts for each finish.
* For a delayed operation use `interaction_begin` with attempt, verb and the same object evidence. A successful answer gives a fence, earliest finish and expiry. `interaction_renew` requires the fence, the next sequence, ttl and fresh evidence. Configure hold, ttl, max_ttl and cooldown in world milliseconds. A period and quota bound per-holder uses. A quote is a stable identifier. For skill checks supply the provider's boolean success on `interaction_commit`. Named reserve, actions, failure and refund lists run as nested Rules actions.
* `interaction_cancel` and `interaction_expire` settle an open attempt by ID and fence. Expiry owns equality. Schedule cleanup before reassignment. `interaction_outcome` only discloses to its holder. `interaction_rebind` checks the current object, revision and binding, then advances binding. Pass unbound to close offers. Use `interaction_disconnect` during disconnect. Cancel or expire pending work and close sessions when invalidating a binding.
* With `session_ttl` and `session_actions` keyed by follow-up ID, a successful use keeps its lease under a new fence. `interaction_session` requires the attempt and new fence. Send action, verified and next sequence for a follow-up, close to end it, or expire after the deadline.
* Call `interaction_contribute` in the same plan as the commit with attempt, group, cycle, endpoint, window and required count. Distinct endpoints are counted by default. Set performers for distinct holders. A repeat refreshes the timestamp. The window includes equality and completion runs the configured actions once.
* `interaction_attach` takes object generation and revision, verified, optional pose and optional support with support_generation and support_revision. Omit support for a verified relocation. `interaction_retire` first fences the object and returns dependent IDs. Resolve them through checked moves, close attempts and finish retirement with the new revision and custody_resolved. Put any production flush and custody transfer in the same Rules plan. A new object with this ID needs a higher generation.

## Typed state, providers and named parts

The default kind is `logical`. A `placed` or `spawned` instance needs at least one named part. If `parts` exists, every verb must name a declared part. Without the list, logical providers can still filter by a host-supplied part name.

```json
{"do":"interaction_register","object":"vault","kind":"placed",
 "state":"closed","states":["closed","open"],"parts":["handle","cover"],
 "types":{"amount":"integer","lit":"boolean","code":"id"},
 "values":{"amount":2,"lit":false,"code":"private_code"},"public":["amount","lit"],
 "overrides":{"open":{"prompt":"unlock_vault","icon":"key","args":["amount"]}},
 "verbs":{"open":{"state":"closed","part":"handle","hold":300,"next":"open",
                  "set":{"amount":0,"lit":true},"cue":"flash"}}}
```

* `states` constrains the initial state and every transition. `types` and `values` must have identical keys. Integers must be exact, booleans must be JSON booleans, and IDs follow the project naming rules. A successful verb applies a checked `set` in the same transaction. Parallel and handoff verbs cannot change typed fields.
* Only values in `public` appear in `interaction_read` or qualify for `args`. At registration, per-verb `overrides` may change prompt, icon or arguments. Localize the prompt and substitute the selected values at display time. Each argument comes from the state revision that produced its token.
* Bind with `{"do":"interaction_bind","object":"vault","generation":1,"binding":1,"revision":1,"part":"handle","part_binding":0,"provider":"plate"}`. The first success returns part binding 1. Each provider ID identifies a single active endpoint in this scope. If the object is still loading, `awaiting_object` means wait for registration and use a new request key. Duplicate, stale and occupied endpoints fail.
* Omit `provider` and supply the current part binding to detach. Detaching and attaching each advance the part binding. A whole-object rebind advances the object binding and detaches every live part. Old evidence, cues and delegated grants can no longer settle a use on a replaced part. A surviving object keeps its state. Explicitly retire or cancel affected attempts to release their reservations.
* Endpoint IDs and fences are durable. Keep the corresponding actor and component references transient. On loading a save, detach obsolete endpoints before exposing the object, then bind the current shapes. Clear callbacks and held activations on stream-out or actor reuse.

Use [ESGInteractionProvider.h](../Source/ExtendedSQLInteractions/Public/ESGInteractionProvider.h) in the project's trusted resolver. Maintain one `ESG::Interactions::FEndpoint` per bound part with its object, part, provider, generations and weak hit shape. For every offer, begin, renewal and finish, call `Capture` with a fresh blocking trace from the authority, its trusted origin, reach and route decision. A successful capture writes the checked object, provider, part and their versions with `verified`, `reachable`, `sight` and `route`. Require the same click revision and offer token at begin. Reject the entire request when capture fails. Guest-supplied flags, controller poses, hit results or assignments are never evidence.

For UnrealExtendedGameplay, pin the displayed definition ID, input tag and provider revision on the host. Use `TraceChoice` with a query built from the authenticated actor and its interaction system. It discards the old hit, traces along the host view on the system's trace channel, checks line of sight to the bound shape and calls `GatherInteractions`. Verify **both** presented choices for a shared input. For custom filters or part selection, perform the host trace in the project, then use `FEndpoint::Gather` with that query and a predicate that checks the expected definition and input tag. Recheck the project’s activation policy separately, including any rule specific to a behavior class.

```cpp
FEGInteractionQuery Query;
Query.Interactor = Performer;
Query.System = InteractionSystem;
Query.bServer = true;
TArray<FInstancedStruct> Definitions;
FJsonObject Proof;
if (!Endpoint.TraceChoice<FEGInteractionDefinition>(*Provider, Query, Definitions,
        ChoiceId, InputTag, PresentedRevision, Proof, Reach, bRouteAllowed))
    return false;
```

## Watching a focused object

Use [FFocusQueue](../Source/ExtendedSQLInteractions/Public/ESGInteractionFocus.h) on the host game thread. Create one per session and scope. The session must track `rule_scope`. Each `Watch` binds a trusted issuer and object to a capture function and a change callback. A zero handle means no subscription. Capture fills fresh host evidence, including the current part, slot and any delegated assignment. Return false if the target, permission, grant or viewer is no longer valid. The queue supplies the object and runs the same read-only `interaction_offers` policy as settlement. The callback receives a borrowed projection only when it changes, or null on denial. Replace or withdraw that viewer's choices, then call `NotifyDefinitionsChanged`. Keep private inputs, captures and the authority's provider definitions off the wire.

* Drive `Pump(WorldMilliseconds, Budget)` after the session update. One call schedules at most one page for 1–32 viewers. The queue accepts 256 watches and rotates across them. Watches share one subscription and at most one in-flight read. A page reads the selected instances, up to 16 ancestors each, the module version and one shared capacity map. Its cost includes the entire map. Busy reads retry on a later pump. Oversized pages reduce the page size. A single unreadable entry denies its page and increments the failure counter.
* Every committed scope revision invalidates cached grants immediately, including revisions from other features. Unchanged replies cause no callback. `Offers` returns null during refresh and past the current deadline. Use `Invalidate` for project dependencies outside the scope. Treat unavailability as a disabled control. Recheck permission at input and before disclosing any queued response. A watch is a presentation aid.
* `RefreshAt` reports the earliest token deadline. An idle pump makes no read. `Drop` detaches a viewer and discards outstanding tickets. Dropping the last viewer also unsubscribes. Recreate the queue when switching sessions. `Stats` distinguishes source data and SQL steps from changed projections and their UTF-8 payload sizes.

Projects that already own their subscriptions can use the smaller `FFocus` helper. Use `Watch` for cleanup, `Invalidate` after a dependency changes and `Request` for a single callback ticket. Zero schedules no query. Call `Complete` with a fresh projection or null for denial. A valid reply calls `NotifyDefinitionsChanged` and sets the next deadline. Call `Drop` on focus loss.

For delegated work, a trusted host can set `{"do":"interaction_delegate","object":"vault","generation":1,"revision":1,"principal":"alice","performer":"helper","assignment":"task","version":0}`. Each change returns a new version. Omit both performer and assignment to revoke. A delegated use must present both values from the assignment. The principal remains the authenticated holder and the default subject for costs and quotas. The assigned helper performs the action and appears in the host event. Any different payer or recipient must be selected by the trusted provider. Reissuing the same assignment leaves prior tokens and attempts invalid.

## Audience and prompt tokens

Register an optional `audience` map of player IDs to roles. A map restricts access even when empty. Without a map, role and reach remain trusted host evidence. A mapped object initially has access revision 1.

```json
{"do":"interaction_register","object":"counter","state":"ready",
 "audience":{"alice":"clerk","bob":"observer"},"offer_ttl":15000,
 "verbs":{
   "edit":{"role":"clerk","state":"ready","part":"sign","slot":"main",
     "cue":"panel_opened","session_ttl":30000,
     "session_actions":{"save":[{"do":"rule_change","key":"saves","amount":1}]}},
   "watch":{"role":"observer","state":"ready","disabled":true,"block":true,"reason":"read_only"}
 }}
```

* Request `interaction_offers` with `object`, `part` and `slot`. The issuer determines the authorized role. Each visible gesture returns a prompt, optional icon, duration, `offer` token and exclusive `expires` time. Tokens expire at the next world-clock boundary of `offer_ttl` milliseconds. Disabled choices can carry a public reason. Hidden verbs, private quotes, resource costs and definitions stay on the host.
* Return the token as `offer` on `interaction_begin`. For a combined input return `tap_offer` and `hold_offer` on press. Tokens are required for audience-restricted objects. They detect stale presentations and are never credentials. A token binds the viewer, role, grant, scope, object, binding, generation, revision, part, slot, verb, ancestor versions, resource configuration and time window. The host still verifies reach, part and current quote at every use.
* To revoke Alice's grant on the initial revision, submit `{"do":"interaction_access","object":"counter","generation":1,"revision":1,"access_revision":1,"viewer":"alice"}` as a trusted host command. Include `role` to assign a new role. The returned access revision fences the next grant change. Regranting a role cannot revive the old token or attempt. Revoked users cannot query the object, outcomes or offers, renew claims, submit a follow-up or finish the old interaction. Cancellation, expiry and session close can still release capacity.
* A verb's `cue` is a public presentation ID. The next `interaction_read` can return that ID and its sequence for authorized observers, including late arrivals. Rebinding suppresses stale cues. Use Rules events for the ordered host history. Never replicate the raw event list or private request receipts. Use the Rules disclosure filter for authorization on replay.

## Shared and exclusive claims

Define a resource with `{"do":"interaction_resource","resource":"bench","capacity":2,"holder_cap":1}`. A configured holder cap counts occupied units across that player's leases. Changes to a busy resource fail. On a verb, `"costs":{"bench":1}` reserves one place. `exclusive:true` reserves the entire capacity of every required resource. A holder cap still applies. All resources must fit in one transaction. `parallel:true` leaves the object revision unchanged for concurrent uses that preserve state and stock cycle. Registration refuses incompatible state transitions.

Use `interaction_disconnect` with the attempt and fence under the original holder. This closes sessions, cancels held input and refunds cancelled reservations through the verb's authored `refund` list. Expiry runs compensation as the holder even when a scheduler requests cleanup. An interrupted physical input never resumes or turns into a tap.

For a logical operation with positive `grace`, disconnect pauses unfinished work until the earlier of lease expiry and the grace deadline. Before that deadline, submit `interaction_resume` with the original fence and fresh evidence. The remaining duration starts again and the holder receives a new fence. Resumption never extends the original lease. Expiry wins equality. The host runs `interaction_expire` for overdue claims, including paused and pending handoffs. An expired lease blocks new capacity until its compensation commits.

## Settlement and admission

A verb can specify `chance` in [0,1] and a signed 32-bit `seed` together. After any required skill check passes, the resolver draws once using the scope, holder, attempt, generation and seed. Choose an unpredictable attempt ID on the host when outcomes are sensitive. The private attempt stores the draw. The public outcome reports `won` and status. A failed roll commits its authored `failure` actions and quota use. A provider refusal rolls back state, lease release, usage, costs, grants and events. Use the original request for transport retries and a new request after a refusal has been resolved.

To transfer admission to another Rules provider, register a verb like the following.

```json
{"do":"interaction_register","object":"bell","state":"ready","verbs":{
 "ring":{"state":"ready","handoff":{"destination":"arena","ttl":10000,
 "actions":[{"do":"rule_change","key":"coins","amount":-1},{"do":"rule_change","key":"admissions","amount":1}]}}
}}
```

The initial commit returns `handoff` and a new fence. Submit `interaction_admit` with `attempt`, current `fence`, `destination` and fresh verified evidence. Only the destination actions can charge the admission fee. A refusal retains the pending reservation. Success records `admitted`, uses the attempt as a durable admission ID and releases the lease. If the acknowledgement is lost, query `interaction_outcome` or repeat admission with the same key. This supports destination actions that participate in the same Rules transaction. Independent external services need their own durable reconciliation.

[Authority cases](../Source/ExtendedSQLInteractions/Private/ESGInteractionAuthorityTests.cpp) exercise concurrent capacity, exclusive use, renewal order, expired compensation, role revocation, late observer cues, quota and cooldown, provider refusal and lost admission acknowledgement. [Managed-world recovery](../Source/ExtendedSQLInteractions/Private/ESGInteractionRecoveryTests.cpp) prunes a guest receipt and checks that the outcome, charge and failure penalty survive reopening.

## Bounded recovery and measurements

Submit `{"do":"interaction_recover","limit":8}` from the host at startup and on scheduled updates. The limit defaults to 8 and ranges from 1 to 32. A durable queue visits live leases in rotation. Renewed entries return to the tail, while overdue attempts settle under the original payer, close any held input and leave the queue. Paused attempts observe their grace deadline. Sessions close at expiry. New attempts join at the tail. Ordinary completion unlinks the lease immediately. Existing saves initialize the queue from live leases on first use.

Replies report `visited`, `expired` and `pending`. A positive pending count can include live sessions with future deadlines. Avoid busy polling. After reopening, budget enough pages to visit the initial pending count before reassigning occupied slots. A compensation failure rolls back the entire page. Repair the blocked refund before retrying. The page limit bounds the number of leases handled. The shared Rules snapshot and first migration still depend on the amount of saved data.

* [PartsSQL](../Source/ExtendedSQLInteractions/Private/ESGInteractionProviderTests.cpp) runs a real server-side Unreal collision trace, the direct adapter and an isolated implementation of the optional gather contract. It checks delayed registration, malformed definitions, delegated revocation, actor reuse, typed results, stale callbacks and ten thousand idle focus checks. The isolated build does not load UnrealExtendedGameplay.
* [SettlementSQL, SweepSQL and ChestRaceSQL](../Source/ExtendedSQLInteractions/Private/ESGInteractionSettlementTests.cpp) inject failures at reservation, payment, stock, output capacity and after release. They replay the successful roll after reopening, check quotas and charges, recover 32 held inputs in bounded pages across a restart and report peak SQL steps and bound bytes. A three-issuer race checks payment, stock conservation, denied disclosure, stale activations and an empty recovery queue after restock.
* [FocusLoadSQL](../Source/ExtendedSQLInteractions/Private/ESGInteractionLoadTests.cpp) fills all 256 watches with eight viewers per object, checks the direct token against the watched token and counts actual idle SQL submissions. It invalidates and replaces listeners during a page, exercises permission loss and streams the shared support out and back. The log separates changed projections, withdrawals, source rows, bytes and peak SQL steps.
* [ItemCustodySQL](../Source/ExtendedSQLInteractions/Private/ESGInteractionCustodyTests.cpp) requires `items` and `interactions`. It submits six orderings of an unlock, break and premature restock. A delegated holder disconnects before the race, the binding changes and an old release arrives late. The winning opener gets one scoped Items grant. A full bag refuses the transfer. The successful transfer closes access. Restock moves warehouse stock and relocks. Reopening and replaying the original request checks payment, damage, actual item custody, each viewer's choices and an empty claim queue. The fixture uses deterministic grant generations in a fresh database and fixed stock. Projects must supply current access grants and their own policy for generated loot.

Measured in the independent UE 5.6 host on 26 December 2026. These are fixture costs before any network framing.

| Test | Observed work | Peak SQL work |
| --- | --- | --- |
| FocusLoadSQL | 256 active watches, 10,000 idle checks and zero idle queries. 162 pages at up to 8 viewers each. 840 source rows and 466,482 body bytes. 766 changed grants and 139,922 payload bytes. 256 withdrawals and 2 discarded replies. | 1,245 steps per page |
| SweepSQL | 32 holds, 1 renewal and 31 overdue leases in 8 pages. The remaining lease expired at its renewed deadline. | 3,519 steps and 6,280 bound bytes per measured recovery |
| ItemCustodySQL | Three unlock wins and three break wins across six orders. | 1,512 steps and 4,898 bound bytes across the measured race, transfer and restock requests |

### Optional UnrealExtendedGameplay qualification

From this plugin's folder, prepare a fresh disposable host with the following command. Use the default feature list by omitting `-Features` for broader coverage.

```powershell
./Tests/PrepareHost.ps1 -Destination "$env:TEMP/ESG-Provider" -Features interactions,items -InteractionProvider
```

Build the prepared host and run `UnrealExtendedSQLGameplay.Interactions`. The extra [GameplayProviderSQL](../Tests/ESGGameplayProviderTests.cpp) test uses the real provider and interaction system in a physics world, checks the direct caller against the same hit, introduces a blocker and changes the provider revision and input slot. It checks delegated use, cancellation, a 249 ms release, an equal-time 250 ms timer and release, lost focus and a changed prompt on the same component.

The switch copies the sibling UnrealExtendedGameplay module's unmodified `InteractionSystem` folder, its native tests, `Animation/EGAnimationTags` and `Animation/Montage` into a temporary host module. Ordinary preparation clears that module. The shipping SQL plugin has no dependency on UnrealExtendedGameplay. Private project catalog validation, custom project traces, controller mappings and live network input remain separate integration checks.

### Two guests and a delegated worker

Run the [controller probe](../Tests/ESGInventoryProbe.py) against a disposable host with `items` and `interactions` enabled. Use a new directory for each run. The second command reads a private authored SQL directory. Keep its output outside the plugin.

```powershell
python -B Tests/ESGInventoryProbe.py $Editor $Project "$Scratch/Public" --mode listen --iris 0
python -B Tests/ESGInventoryProbe.py $Editor $Project "$Scratch/Private" --mode dedicated --iris 1 --private $SqlDatabase
```

The [host adapter](../Tests/ESGInventoryProbe.inl) binds each guest to one outstanding choice. The fixture terminates a client holding one leaf of a paired door, replaces the actor and checks that a delayed release cannot disturb the next holder. A new guest process rejoins. During each of six inventory races, the host submits the two authorized inputs and a worker's premature restock in a different order. The winner gets one current grant. The winning response is deliberately withheld until transfer, relock and restock finish, then the host retrieves the original receipt with the resolver disabled. A second use of the old transfer offer must fail.

After terminating the host, the driver reopens the actual database read-only, checks integrity and compares receipts, participant events, payment, stock, claims and all 48 client snapshots against the persisted winners. In the 26 December 2026 loopback runs with 5% simulated packet loss and 60 ms lag, both configurations recovered all six withheld replies, charged three keys, damaged three lots and left zero live leases.

The private comparison imports a chest definition, its consumed material, a single-use key, weights, stack caps and a door press verb from authored SQL. Both runs use the same controlled role, cost, damage and restock rules. The harness supplies reach, seat identity and delegation. Game-specific traces, authentication and input bindings remain integration responsibilities.

## Groups and supports

For `interaction_contribute`, choose one completion rule per group. The first contribution fixes the pattern and window. Pass `"order":["red","blue"]` for an ordered sequence of endpoints. Only the most recent pattern-length contributions within the inclusive window count. For simultaneous roles, use verbs that open sessions and pass `"roles":{"one":"left","two":"right"}` plus the current `role`. Each role needs a distinct holder. Every contribution rechecks all session fences, expiry times, bindings and supports. An expired role loses its place even on the last tick of the group window. The group pattern supports up to 64 slots.

Streaming an ancestor out with `interaction_rebind` and `unbound:true` closes descendant offers and blocks use without severing attachments. Rebind the original support to restore them. During actual removal, put checked relocation and final retirement in a single plan. The final `interaction_retire` can include `recovery` actions for output and storage. If any leg refuses, both the relocation and the retirement roll back. The prior retirement fence remains in force for the next attempt.

[Native tests](../Source/ExtendedSQLInteractions/Private/ESGInteractionsTests.cpp) include `Coordination` and `SupportRecovery`. Two helpers race at the inclusive window boundary after the ordered sequence and lease tests. A full destination rolls back the pending output transfer, then two competing pickup requests race after reopening the session. Only one wins and its original receipt survives another restart. Other cases cover a two-leaf lock, stale claims, rollback after release, owner-only outcome and support cycles. Project collision tests and live client input require the host adapter.
