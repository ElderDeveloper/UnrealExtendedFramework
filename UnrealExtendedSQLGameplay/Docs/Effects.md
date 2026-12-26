# Effects

Enable `effects` and [Attributes](Attributes.md). The host supplies a monotonic world clock. Use the session alarm or submit `effect_advance` on wake and after reopening. Storage belongs to the same Rules scope as the targets.

## Checking and publishing programs

Pass up to 128 effects to the host question `effect_check`. It returns `value`, row count and a `problems` array containing the effect, field path and reason for each failing row. Convert the verb to `effect_compile` to update the catalog atomically. Declare required children before parents. `effect_define` remains available for one self-contained definition.

```json
{"do":"effect_check",
 "curves":{"boost":[[0,1,0,0],[10,3,0,0]]},
 "sets":{"disabled":["sleep","stun"]},
 "effects":[{"effect":"rage","lifetime":"endless",
  "while_active":[{"attribute":"speed","op":"multiply",
   "amount":{"curve":"boost","shape":"smooth","at":{"number":5}},
   "if":{"not":{"label":"@disabled"}}}]}]}
```

Shared curve points and named sets expand into the published program. Publication checks the whole library, including unused definitions. Each shared curve must have 2 to 64 strictly ordered points of one width. A point cannot refer back to its own curve. A named set must have 1 to 256 distinct IDs. [SharedLibrarySQL and ChapterDefinitionsSQL](../Source/ExtendedSQLEffects/Private/ESGEffectProgramsTests.cpp) check stable diagnostic paths, atomic rejection, all seven example programs and the dash offer after reopening. The same reference syntax works inside tag arrays. `linear` and `step` curves use pairs. A `smooth` curve uses place, value, incoming slope and outgoing slope. `outside` supports `stay`, `extend` or `refuse`. Use `if` on a contribution, execution or guard and `only:"at_once"` or `only:"ticks"` on execution entries. Conditions may combine presence, attribute bounds, label and effect checks with `all`, `any` and `not`.

For `{"random":[-5,-2],"whole":true}` supply a host-chosen signed 32-bit `seed` on application. Both integer endpoints are included. Continuous random inputs require `when:"start"`. Draw version 1 includes the member handle, execution ordinal, program field path, moment and hit index in the stream. `needs.chance` accepts a number in [0,1] and uses a separate seeded admission decision. Keep request IDs stable across retries.

## Capture a calculation before admission

Publish a catalog program for an admission calculation. Each `calculates` entry gives a local name, provider version, output names and either a pure SQL function or a current world value. Application values remain frozen for the member. Tick declarations require a period and can drive execution amounts only. An immediate execution alongside periodic calculations needs `only:"ticks"` on the entries that consume tick outputs.

```json
{"do":"effect_define","effect":"strike",
 "calculates":[{"name":"hit","call":"strike_value","version":1,
   "with":{"power":{"attribute":"power","of":"source"}},"settings":{"factor":2},
   "outputs":{"damage":"number","award":"whole"}}],
 "on_tick":[{"attribute":"health","amount":{"call":"hit","out":"damage"}},
            {"attribute":"score","amount":{"call":"hit","out":"award"}}]}
```

Register `strike_value` through `ESQLFunctions::Register` before opening the database. The worker receives immutable JSON strings for the resolved numbers and versioned settings, such as `{"power":4}` and `{"version":1,"settings":{"factor":2}}`. Return a text value like `{"version":1,"outputs":[{"name":"damage","value":-8},{"name":"award","value":2}]}`. One invocation supplies both amounts. Keep the function deterministic and independent of actors, game state, clocks and random streams. Change the version whenever its contract changes. Close sessions before unregistering.

1. On the authority, submit the private question below with the intended issuer and scope. A preview works for this read. Keep the ticket private.
2. Pass the answer to [FESGEffectCalculation::Resolve](../Source/ExtendedSQLEffects/Public/ESGEffectCalculation.h) or the authority Blueprint node **Calculate Effect**. Its completion yields a full trusted gameplay step. The resolver invokes each named function once per resolution. It rejects missing, duplicate, extra, out-of-range, mistyped and wrong-version outputs.
3. Submit the returned step. Keep its exact bytes and request ID across uncertain acknowledgments. The transaction compares the current program, captures, scope, issuer, role assignments, owner generations and Attributes revisions to the ticket. A changed dependency requires a new capture and request. Never let a guest supply the answer, policy or calculation ticket.

```json
{"do":"effect_calculation","step":{"do":"effect_apply","effect":"strike",
 "owner":"alice","source":"bob","others":{"helper":"cara"}}}
```

A declaration such as `{"name":"wind","world":"gust","revision":"gust_rev","version":1,"of":"source","when":"tick","outputs":{"value":"number"}}` reads a world fact on the host game thread. Bind both facts with `UESGWorldFacts` in C++ or Blueprint. The companion fact is a nonnegative integer revision and must advance for every change affecting the value. The resolver checks both bindings and the revision before and after sampling. The plan checks them again on admission. Replacing a provider invalidates an old answer even if its counter is unchanged.

Use `{"call":"wind","out":"value"}` for the tick amount. The missing sample parks the due tick. Pass a fenced `effect_capture` as the question's `step`, including the handle, owner, generation, revision, due and ordinal. The resolver fills in saved inputs unless you pass a complete replacement map. A tick value is consumed only at that ordinal. When multiple related members wait at the same time, resolve each and submit up to 32 complete replies together in `{"do":"effect_capture","captures":[...]}`. An unconsumed sample refuses the whole transaction with `capture_pending`. Settle earlier deadlines or gather the other simultaneous replies, then retry with a new request. On a provider failure the host can report the failure through the ordinary capture retry path.

Each program supports eight declarations. Each SQL declaration accepts up to 16 named captures, 16 numeric settings and 16 numeric outputs. Use `number` or exact `whole`. Tickets are limited to 32,768 characters and individual worker replies to 4,096 characters. The resolver supports trusted catalog applications and parked captures. Prepare any other external child, equipment or action inputs on the host with the existing `given` mechanism. [CalculationSQL and WorldCalculationSQL](../Source/ExtendedSQLEffects/Private/ESGEffectCalculationTests.cpp) cover output validation, stale roles, republishing, provider replacement, simultaneous release, durable replay and fresh reads at later ordinals.

## A timed wound

```json
{"do":[
  {"do":"attribute_add","owner":"wolf","attributes":{"health":{"kind":"pool","amount":100}}},
  {"do":"effect_define","effect":"wound","seconds":3,"period":1,"final_tick":"tick_first",
    "on_tick":[{"attribute":"health","amount":-10,"not_below":1}]},
  {"do":"effect_apply","effect":"wound","owner":"wolf"}
]}
```

At 3,000 world milliseconds after admission submit the following plan. The result is 70 health. The default `expiry_first` retires the member before the third tick and would leave 80.

```json
{"do":[{"do":"effect_advance"},{"do":"attribute_amount","owner":"wolf","attribute":"health"}]}
```

The [durable ordering case](../Source/ExtendedSQLEffects/Private/ESGEffectsDurableTests.cpp) combines both policies, refreshes armor before expiry, spends two nested shields, then closes and reopens the SQL world around the last tick and a paid action. The replay checks both balances and the absence of duplicate events.

## Ordered applications and hits

Use `effect_settle` for a host command with 1 to 64 direct applications or hits. Each entry sees earlier changes in the transaction. A ward in the second slot can guard the third hit on the same owner.

```json
{"do":"effect_settle","steps":[
  {"do":"effect_hit","owner":"ada","attribute":"health","amount":-8},
  {"do":"effect_apply","owner":"ada","generation":1,"effect":"ward","origin":"bob"},
  {"do":"effect_hit","owner":"ada","attribute":"health","amount":-8}
]}
```

Submit this as the top-level host operation to retain every outcome in the normal Rules receipt. The request key identifies this decision in its issuer and scope. The canonical input binds owners, order, captured values and seeds. The result's `entries` list contains zero-based ordinals, operations, subjects, application versions, supplied seeds and individual results. Identical targets retain separate positions. Instant applications and refreshes retain their results after the target disappears. A terminal refusal also replays. Reusing the key with changed inputs conflicts. Retain the key through retries and follow the ordinary [Rules](Rules.md) outcome policy.

Only direct `effect_apply` and `effect_hit` entries are accepted. Put branches outside the batch. Host plan checks verify the shape and types with the generated registry. Runtime admission checks the program, permissions and actual command limits. Nested children, guards and event volume all count. A failure rolls back all entries. A nonterminal capacity refusal leaves the receipt key unused. Do not split an indivisible decision into separate requests.

## Alarm and scheduled controls

Track `rule_scope` in the SQL profile. Enable Effects before game instance creation, then opt each authoritative profile and scope into [UESGEffectSubsystem](../Source/ExtendedSQLEffects/Public/ESGEffectSubsystem.h) in DefaultGame.ini.

```ini
[/Script/ExtendedSQLEffects.ESGEffectSubsystem]
+Bindings=(Profile="campaign",Scope="camp",Issuer="effect_alarm")
```

The subsystem installs one alarm at `Extended.SQL.Ready`, releases it at `Extended.SQL.Closed` and reinstalls it after a reopen or slot switch. It skips clients and requires a writable session. The host still advances the world clock. Managed worlds restore their own clock. Unmanaged profiles first read the last committed scope timestamp as a lower bound. To register a scope dynamically call `WatchEffects(Profile, Scope, Issuer)` before or after opening the profile. `EffectWake` reports the current deadline, including −1 for idle. `UnwatchEffects` removes the registration.

For a standalone session keep one [FESGEffectAlarm](../Source/ExtendedSQLEffects/Public/ESGEffectAlarm.h) alive per scope. Start a fresh alarm on each reopen. A null return indicates that the session or binding could not be used.

```cpp
Alarm = FESGEffectAlarm::Start(Session, TEXT("camp"), TEXT("host"),
    [](const FESGResult& Result)
    {
        // Handle a committed wake or a refusal that stopped this alarm.
    });
```

On first attachment the alarm previews the pinned members and pending jobs. Missing group membership, stale watch revisions, a missing retry index or a stale wake deadline schedule a checked repair. Later scope changes can use one indexed header read for static members. Live dependencies, blocked inputs and older headers require the ordinary preview. Session updates submit up to eight logical instants per wake and keep draining a backlog. Capacity failures reduce the batch down to one instant. An indivisible failure stops the alarm. Busy, reader backpressure, read timeouts and uncertain writes retry the same request with exponential backoff capped at 3.2 seconds. Stopping the alarm leaves an in-flight write free to finish.

### Durable records

Effects uses host-only `rule_record` families under the current scope and a `rule_state` header. The generated world schema owns these rows. No historic trigger scripts are required.

| Family | Durable identity and recovery |
| --- | --- |
| `catalog`, `actions` | Published program and use IDs. Each live member pins its program. |
| `live`, `groups` | Sequence-based member handles retain role generations, eligibility, captures and timers. Each shared stacking key also retains its ordered handles. An independent member is its own group. |
| `watches`, `controls` | A watched owner maps to its generation, revision and dependent handles. Scheduled controls retain their own due time and order. |
| `queue`, `retry_queue` | Jobs retain the parent handle, trigger, ordinal, slot, frozen child program, captures, delivery state and attempts. The secondary index schedules runnable retries. |
| `unresolved` | The suspension or import key retains private recovery information independently of the target. |

If a host drives time manually, use a preview of `{"do":"effect_alarm","probe":true,"restore":true}` on reopening. When `repair` is true submit `{"do":"effect_advance","restore":true}` with a fresh scheduler request. This reconstructs secondary indexes from authoritative records and advances eligible work. It cannot recreate lost primary records. Inspect invalid members or jobs before resuming.

For host actions that must follow overdue work, call `FESGEffectAlarm::SubmitAfterDue(Session, Request, Reply)`. It starts with the original request so that replay uses the existing receipt. Ordinary small backlogs settle in that transaction. A large backlog or parked dependency returns nonterminal `alarm_first` from SQL admission, discarding the whole attempt, including earlier costs. The helper advances with independent scheduler receipts and retries the **unchanged** request. It never advances the world for a preview. The original resolver must be repeatable. An explicit expected revision can go stale during catch-up. The helper yields after 64 pages or when an unresolved dependency still blocks admission. On a wait, keep the request ID and retry after more progress. In-memory evaluation retains the `pending_ticks` result on exceeding 64 instants.

The read-only `effect_alarm` result contains `next` in absolute world milliseconds, `more` for due work, a count of `parked` owners, the earliest `oldest_wait` and `lag_ms`. A missing deadline is −1. Blocked captures do not consume the runnable time budget. The scheduler propagates the wait through current role bindings before publishing any hits at that instant. Frozen launch values and independent owners can still run. With `probe:true`, a changed owner generation or Attributes revision can request an immediate wake even for an endless modifier. For a missing host calculation, retain the handle, generation, revision, due time and ordinal from `effect_find`. Submit a complete trusted input map when available.

A new application waits for every bound participant, including helpers named in `others`. The same rule applies to a batch entry, a stored action's effects and a queued child's bindings. An explicit dispatch can return `alarm_first` without spending a delivery attempt. Automatic retries report `pending_capture` and use their retry schedule. [NamedRolesSQL](../Source/ExtendedSQLEffects/Private/ESGEffectAdmissionTests.cpp) parks a mentor's earlier hit, checks that independent work continues, then retries the same four requests after a capture and reopen. Each request must see the mentor's updated health exactly once.

```json
{"do":"effect_capture","owner":"alice","handle":"effect_1","generation":1,
 "revision":1,"due":500,"ordinal":0,"inputs":{"damage":-5}}
```

If a provider reports failure, replace `inputs` with `"failure":"provider_busy"` and retain the other fences. The first two failures increment the member revision. The alarm emits `effect_capture_due` once after 100 and 200 world milliseconds respectively. Use the new revision on the next callback. A third failure moves the pinned member into `effect_suspend` and returns its recovery ID. This withdraws contributions and frees dependent deadlines without inventing an outcome. The same authority can use `effect_recover`, then `effect_find` to retrieve the restored revision and time-adjusted due instant before supplying the original ordinal. Item-owned grants need the inventory owner for removal. If the provider never responds, the host must report its timeout explicitly.

An outdated or duplicate capture fails with `stale_capture`. Bind the outer expected scope revision when checking additional provider inputs. The capture advances one ready instant. Continue while `more` is true.

Use `effect_schedule` to commit a future control. A refresh at the exact expiry extends a timed member by its pinned duration from that boundary. A shared group refresh moves its shared deadline. The tick cadence stays intact unless stacking requests a restart. New unscheduled actions first drain due work and cannot retroactively change it.

```json
{"do":[
  {"do":"effect_schedule","owner":"alice","handle":"effect_1","revision":1,"action":"suppress","due":2000,"reason":"cutscene"},
  {"do":"effect_schedule","owner":"alice","handle":"effect_1","revision":1,"action":"resume","due":2500,"reason":"cutscene","resume":"keep"},
  {"do":"effect_schedule","owner":"alice","handle":"effect_1","revision":1,"action":"refresh","due":3000}
]}
```

Each control checks the member revision when scheduled and retains its handle, owner generation, issuer and sequence. Up to 128 controls can be pending in a scope. Controls at one time execute in admission order before expiry and tick processing. A redundant scheduled pause or release records a skip. Removing the member retires its controls. Suppression consumes tick ordinals. A freeze preserves the timer offsets. For both `effect_keep` and scheduled resume, `keep` preserves phase, `restart` waits a full period and `tick` executes once before restarting. A due tick coinciding with a scheduled immediate resume runs once.

## Temporary absence and lasting cues

Use `effect_presence` as a host operation with the owner, attribute generation and a boolean `present`. Send false when the owner's last binding leaves, then true when that generation returns. Absent members lose active contributions and stop their timers. An overlapping manual freeze cannot release this hold. Only the final release shifts the deadline and next tick. A new application or use while away fails with `owner_away`. Retirement clears the absence marker.

```json
{"do":"effect_apply","owner":"alice","effect":"aura","lifetime":"endless","level":4,
 "stacking":{"by":"target","max":2,"numbers":"each"},
 "shows":[{"cue":"shine","lasts":1,"first":true,"amount":{"level":1},"range":[0,10],
           "for":"target","at":"target","socket":"hand","fallback":"world"}]}
```

After a committed change or reconnect, query `effect_cues` with owner and generation for the authenticated viewer. The host can pass `visible:false` on revocation. Audience IDs match the target, source or origin. The host also checks project visibility and disclosure on every replay. The response contains the desired `loops`, count and event watermark. Reconcile by key, stopping loops missing from the new view. A group cue with `first:true` retains its key when another member takes over. Update the strength on the existing loop. Reset the presentation on generation or viewer changes. The project resolves attachment roles, assets, sockets and the declared skip or world fallback. The snapshot contains no historical impacts.

[FESGEffectCueCursor](../Source/ExtendedSQLEffects/Public/ESGEffectCueCursor.h) handles this reconciliation on the game thread. Keep one cursor per viewer and subject. Call `Begin` on a trusted query with the scope, viewer and viewer generation. Dispatch any immediate stops. If it returns true, execute the resulting query against a committed image with the same authenticated viewer and a fresh request key. Forward the filtered answer only after the final permission check. A fresh `cue_ticket` identifies the response. It carries no authority.

Call `Accept` with the parsed answer and an optional read-only local lookup for role and socket. Missing attachments either skip the cue or use the world fallback. Apply `Stopped`, `Started`, `Updated` and the ordered `Impacts` to the renderer. Accept each answer once. Poll again after a full 64-impact page. A newer request, a different field policy, a viewer change or `Reset` invalidates older replies. On disconnect, lost permission or a failed viewer check, call `Reset` and dispatch its stops immediately. Report renderer errors locally and keep gameplay committed. [CueCursorSQL](../Source/ExtendedSQLEffects/Private/ESGEffectCueCursorTests.cpp) covers group handover, local attachment fallback, two pages of impacts, delayed and duplicate delivery, revocation and reconnect.

## Retirement and equipment

Move equipment out of its granting role before calling `effect_retire`. The host can include both actions in one plan. An active inventory grant refuses retirement or a direct `effect_remove` with `active_item_grants`. This preserves the gear, modifier and source relationship until Items withdraws the grant. Retirement ends remaining effects, clears cooldowns and removes the owner's attribute set. Cooldowns use the attribute generation. Supply the expected generation on `effect_use` to reject an obsolete activation after owner ID reuse. The `Effects.Retirement` test repeats this sequence across a serialized reload.

## Runtime contract

* `effect_define` supplies a catalog entry. `effect_apply` can instead carry a complete inline definition for an unregistered name. Use `seconds` and `period` in seconds or `duration_ms` and `period_ms` in integer milliseconds. A timed member starts ticking after one period. `at_once:true` also executes on admission. An instant effect runs `on_tick` once. `lifetime:"endless"` supports persistent `while_active` attribute modifiers and `labels`.
* The active member pins its definition, owner generation, source, revision, sequence, next tick, ordinal and end. `effect_advance` groups by scheduled timestamp. Expiry-first members leave, all eligible tick inputs are captured, outputs run in order and tick-first expiries leave. A late frame advances from each scheduled time. `limit` bounds groups per request from 1 to 64. Supply a new request to continue when `more` is true.
* Amounts can be literals or objects using `attribute`, `given` inputs, `level`, `copies`, `stacks` or piecewise linear `curve` points with `at`. The formula applies `times × (input + before) + plus` and clamps it between optional `least` and `most`. A missing tick input parks a member at its original ordinal. The next advance probes again. Use `effect_amend` to replace supplied inputs and change level, strength or copies without replacing the member.
* `effect_hit` submits an attribute mutation through active guards. A guard in `alters` names `attribute`, `on` (loss by default, or gain), `times`, `plus` and optionally `least`, `most` and `from.tags.any`. Each sees the remaining magnitude through `{"hit":1}`. An unresolved input skips the entire guard. A trusted direct hit reports the count in `skipped_guards` and the first unresolved operand or invalid range in `guard_problem`. See [GuardParitySQL](../Source/ExtendedSQLEffects/Private/ESGGuardParityTests.cpp) for the four ways to deliver the same change. A resolved `refuse:true` fails a voluntary action. During a scheduled tick it suppresses that hit and consumes its ordinal. The sequential result reaches shield routing once. The response includes signed requested, guarded and applied amounts. For an unguarded change use `attribute_change` directly.
* Without `stacking` each admission is independent. With a policy, `by` supports `target`, `origin`, `source` or `none`. `numbers` supports `each`, `newest`, `strongest` using a supplied strength, and `equal` using a representative. `max` defaults to one. `full` accepts `refresh`, `replace`, `clear` or `refuse`. Shared time can restart, keep or extend up to `extend_to`. Independent clocks require `numbers:"each"`. Use `time:"each"` and `rhythm:"own"` for separate expirations and ticks. For a shared timed expiry, `at_end:"one"` removes the oldest and restarts the survivors, `renew` restarts every member, and `all` ends the group. Renewal uses the scheduled deadline.
* `effect_find` with `owner` and optional `handle` or `effect` returns the count and last matching handle, revision, stacks and remaining milliseconds. `effect_stacks`, `effect_left` and `effect_labels` expose questions. `effect_stop` adds a named `reason`, `effect_keep` releases it and `effect_remove` ends a member. Each takes owner, handle and revision. Overlapping freezes shift deadlines only once. `ticks_only:true` suppresses executions while the clock advances. `effect_retire` removes the whole owner generation.
* `effect_use` takes `owner`, `use` and optionally `must_be_given`, `block_label`, `rest_label`, `cooldown_ms`, `costs` and `effects`. The grant is a matching label. Payment uses `attribute_spend` in the same plan. `effect_ready` runs an isolated check. Host code must pin the price and effects for the action.

## Guarded actions and prediction

Guard direction may be `loss`, `gain` or `any`. Each guard's `from` filters the incoming change. Its `if` reads the guard's own context. The response's `absorbed` is the amount removed from shields before the signed `applied` delta. A matching guard reacts only after every input resolves.

```json
{"do":"effect_use_def","use":"dash","version":1,"cooldown_ms":100,"cancellable":true,
 "must_be_given":true,"only_when":{"attribute":"magic","at_least":2},
 "costs":[{"attribute":"magic","amount":2}],"effects":[{"effect":"running"}]}
```

Define `running` first. Submit `{"do":"effect_use","use":"dash","owner":"hero","generation":1,"version":1}` in one checked plan. Increment the action version with each edit. An eligible label or `reacts.allows:["dash"]` grants permission. `reacts.blocks` wins even when the actor has a grant. A timed `rest_effect` prevents reuse while present. A `rest_label` shares the numeric cooldown with other actions and also checks active labels on the actor. A blocked action never charges the pool.

Use positive integer costs in the pool's payment units. Lines for one payer go through a single `attribute_spend`. A trusted host plan can add another payer with `{"payer":"team","generation":2,"attribute":"mana","amount":3}`. A resolved player intent can spend only that actor's own balance. A refusal from any payer or required effect rolls back the entire activation, including its cooldown and earlier effects.

`effect_hinders` returns true on failure and `effect_ready` returns the opposite boolean. Both use a disposable trial. The authority can inspect `status`, a cooldown's `remaining` milliseconds (−1 for a frozen or indefinite hold), or the first known `payer`, `attribute` and `shortfall` in payment units. A filtered question requires the issuer's own declared action and generation. Failure details stay private.

### Invoke an action from Blueprint

1. Bind the owning controller's [gameplay intent component](Rules.md) to a managed authority. In its **Build Gameplay Plan** policy, check the bound actor, scope and current offer. Call **Resolve Effect Action** with the authenticated player, received intent, host-approved action ID and current owner generation. For a cancellation, also supply the exact occurrence the actor may cancel. An empty plan denies the request.
2. On a local host or guest, call **Use Effect Action** with that channel, the offered action ID, action version, positive Rules scope revision and a new request GUID. The [async node](../Source/ExtendedSQLEffects/Public/ESGEffectAction.h) sends one controller request. Its **Completed** and **Refused** pins return the public receipt. No price, owner, seed or effect program comes from the guest.
3. A local `not_submitted` means the channel did not accept this submission. A rebind, lost channel or 30-second wait can return `outcome_unknown`. Resolve uncertainty with the same request GUID, offer and revisions after reauthentication. A new GUID is a new attempt. A stored disposition still wins after a catalog edit.

The host receives `occurrence` in the activation result and `effect_used` event. A private `effect_find` can recover `use_occurrence`, `use_owner`, `use_generation` and `use_version` from a surviving member. Publish only authorized offers to the owning player. For a running action declared with `cancellable:true`, call **Cancel Effect Action** with the offered occurrence, original action version, current scope revision and a fresh request GUID. Use this host plan to cancel the first dash.

```json
{"do":"effect_cancel_use","owner":"hero","generation":1,"use":"dash","version":1,"occurrence":1}
```

Cancellation follows the actor's generation and original occurrence across targets. A control with `reacts.cancels:["dash"]` can interrupt running members even when voluntary cancellation is disabled. Protected effects and equipment grants persist. Cancellation leaves the debit, cooldown, independent child effects and already-applied hits intact. A stack refresh keeps its existing member identity. Dynamic Actions owns cancellation of its own graph continuations.

[ActionPaymentsSQL, ActionAuthoritySQL and ActionControllerSQL](../Source/ExtendedSQLEffects/Private/ESGEffectActionTests.cpp) exercise two-payer rollback, label expiry, cross-target cancellation, protected members, catalog edits, forged requests, private status, controller revocation and recovery of both receipts after reopening a managed world.

### Display a timed effect on a guest

Use one [FESGEffectTimer](../Source/ExtendedSQLEffects/Public/ESGEffectTimer.h) for each permitted timed member. The authority checks viewer relevance, current audience and field access, then assigns an opaque GUID. Issue a fresh GUID when the viewer, world, member, subject generation or permission changes.

1. Query `effect_left` on the host with the exact owner and handle. Use a preview to avoid changing the scope. Call `FESGEffectTimerAnchor::Project` with the authorization decision, current grant, expected owner, generation, handle and the query's world time in milliseconds. Publish only a successful projection. Never forward the full host result. The anchor carries the subject generation, member revision, clock sample, remaining duration, pause flag and next tick. An indefinite effect has no countdown.
2. Call `Bind` on an authenticated grant notification. Pair several host clock replies with their local monotonic send and receive times using `Observe`. The shortest observed round trip supplies the midpoint estimate. The clock must advance at real-time speed between observations. Rebind and synchronize after a world clock discontinuity or rate change.
3. Call `Accept` for each updated anchor and `Remaining` for display. Ignore failed calls. The timer rejects mismatched grants, changed generations, stale revisions and backwards time. A frozen anchor holds its remainder. The next authoritative revision may extend or shorten the timer. A displayed zero still awaits authoritative removal.
4. Call `Revoke` immediately on audience withdrawal, removal or disconnect. A delayed timer update cannot grant access. A revocation for an earlier binding cannot cancel a replacement.

[TimerSQL](../Source/ExtendedSQLEffects/Private/ESGEffectTimerTests.cpp) exercises projection checks, clock correction, freeze across reopen, shifted cadence, stale updates and replacement. The [Effects network run](../Tests/Network.md#effects-countdown-and-paid-actions) measures the guest's error independently under packet loss and lag.

The host can ask `effect_preview` with a single effect command in `plan` and desired `attributes` on its owner. Random decisions are unavailable in this view. `effect_try` additionally accepts `horizon_ms` up to 60,000, advances at most 32 instants and returns simulated events. Both use isolated state. Use the normal Rules preview for full multi-owner plans. Never send private simulation details or event payloads to guests.

At projectile launch, submit `effect_prepare` with a unique `preparation` ID, `ttl` in world milliseconds, effect ID, owner, generation, source and source_generation. The saved program and start snapshots persist through catalog edits. At impact submit `effect_impact` with the same ID and issuer. The host must check permission on both requests and set `authorized:true` for resolved intents. Impact rechecks bound generations, current conditions and armor. Successful application consumes the handle atomically. Replay the original request for its receipt.

## Live modifiers and conditions

```json
{"do":"effect_apply","owner":"wolf","effect":"rage","lifetime":"endless",
 "while_active":[{"attribute":"speed","op":"multiply",
   "amount":{"curve":[[0,2],[0.5,1.5],[1,1]],"at":{"attribute":"health","read":"share","when":"always"}}}],
 "needs":{"to_work":{"not":{"label":"stunned"}}},
 "reacts":{"immune_to":[{"tags":{"any":["fear"]}}]}}
```

At half health this multiplies speed by 1.5. A stun withdraws the contribution and immunity. Removing the stun restores them. An immunity affects later admissions. For a cleanse, use `reacts.removes` filters with `effects` or tags, optional `own` and a group `count` or member `stacks` limit. `leaves_first` orders the oldest or newest member first. Protected members and equipment grants survive a cleanse.

Use `needs.to_start` for admission, `to_work` for inhibition and `to_last` for continued membership. Conditions support `all`, `any`, `not`, labels, presence and attribute bounds. Unknown conditions stay unknown under negation. Named pauses distinguish the issuer and reason. A separate `ticks_only` stop lets the timer continue.

When a known condition fails, `needs.pauses` can suspend any combination of `values`, `labels`, `ticks`, `guards` and `time`. Stopping time also stops ticks. Without a mask, inhibition withdraws all four gameplay contributions while the clock runs. Unknown conditions, unavailable live amounts and separate manual freezes suspend all contributions. Stack selection accounts for which members still supply values, ticks and guards.

At death submit `{"do":"effect_death","owner":"alice","generation":1}` on the authority. It ends only live members marked `ends_on_death:true`, retaining the Attributes owner. Use optional `owner_revision` to fence a prior read. Item-owned grants require the Items provider to settle first. Permanent `effect_retire` removes the owner and reconciles surviving readers.

An attribute read can use `final`, `base`, `earned`, `bonus` or `share`. Supply an `only_from` array to filter source IDs. Use `when:"start"` to freeze an expression, `tick` for a periodic input and `always` for a continuous reader. Active groups resolve in dependency order, including links through attribute formulas and caps. Cycles refuse the plan. A missing live value withdraws the dependent contribution. Provider callbacks and changes made directly through Attributes should be followed by `effect_advance` in the same plan to settle Effects before a subsequent reader.

A numeric read such as `{"attribute":"speed","read":"bonus","when":"always","only_from":["boots"]}` can add the boots' bonus to speed again. The dependency check uses the same source filter as the calculation. It excludes the reader's own handle unless that handle is selected. A separate effect's source ID is its member handle. An empty array keeps the base and excludes all modifiers. A changed base still updates a live reader. Filters apply within curves and across derived attributes. Conditions continue to use the full value.

[FilteredSourcesSQL](../Source/ExtendedSQLEffects/Private/ESGEffectFilteredTests.cpp) changes the boots and cloak in opposite directions so their combined bonus stays constant. It checks the boots-only result, propagation to another member and withdrawal after unequipping. It also verifies refusal of a genuine self-reference through an attribute formula and two mutually dependent members after reopening.

Live `origin_now` masks participate in the same ordering as direct label and effect references. The `SQLEffects` extended log records a rejected dependency path. An installed alarm also reconciles committed changes on its next wake. Its revision checks are per owner, so unrelated changes on a watched owner may cause an extra wake.

For a live source requirement, `"needs":{"to_work":{"there":"source"},"pauses":["time"],"back":"keep"}` freezes the member while the source is absent. The independent condition hold preserves any other active freeze reason. Resume with the retained clock, a restarted cadence or an immediate tick using `keep`, `restart` or `tick`.

Pass a `query` to `effect_find` to filter by effects, handle IDs, sources, origins, source kinds, changed keys, level bounds and tags or labels. A word filter combines `all`, `any` and `none`. `origin_labels` captures the origin's labels at admission and `origin_now` queries its current labels. `effect_levels` sums eligible application levels for one owner and effect, useful for a weapon provider. [Item grants](Items.md#grant-inputs-and-repair) update level, quantity and mapped inputs on the existing handle.

## Committed presentation

Set `amount:{"group":1}` for the settled stack count. Use `with` for up to 32 additional named numbers, for example `"with":{"stacks":{"group":1},"delta":{"change":"health"}}` on a tick. Every number participates in the permission check, including source fields and frozen inputs. Missing access hides the whole cue. Impacts retain the original numbers. Lasting cues recompute their live numbers from the current surviving member.

Use `shows` with `lasts:true` for loops or `on` for a single occurrence. Ticked cues can read the signed applied change after guards, shields and limits. Set `tells:true` on that attribute. For example, `{"cue":"impact","on":"ticked","amount":{"change":"health"},"absolute":true,"range":[0,10],"only":"changed","socket":"head","fallback":"world"}` records a strength of 0.4 for a four-point loss. A later hit cannot change that decision. Use `outside:"skip"` or `outside:"go_on"` instead of the normal clamping policy.

Ask `effect_cues` with owner and generation to get current loops plus a watermark. On join, omit `after` to avoid earlier impacts. Poll with `after` set to the previous watermark. Advance the cursor only after delivery. Up to 64 impacts appear per page and each has a scope event `seq` for deduplication. A cursor older than retained history returns `reset:true`. Rebuild loops from that response. `visible:false` empties both projections. If the attachment is missing, pass `socket_ready:false` to skip or use the world fallback. A host must provide a current approved `fields` array for cues derived from attribute changes and must recheck authorization before disclosure. History stores recipient and generation privately. The projected objects omit those details. The host transport and renderer implement actual delivery, socket resolution and local deduplication.

Build the field permissions on the authority for the current viewer. The following example grants two fields on Alice, one on Bob's current lifetime and one named input on `sense`.

```json
{"do":"effect_cues","owner":"alice","generation":1,"after":27,
 "fields":["power","health"],
 "related_fields":{"bob":{"generation":2,"fields":["power"]}},
 "input_fields":{"sense":["public_bid"]}}
```

* `fields` applies to the target generation only. Reading an attribute of a different source or origin requires `related_fields` under its exact ID and generation, including when the same attribute name exists on the target. Granting a field permits the cue's authored expression for that field. Review its filters and derived values before approval.
* A cue using `given` requires permission for that input on the named effect. This also applies to captured and inherited inputs. Check the producer of each input before granting it. Only forward a grant if it is safe for every visible instance of that effect on the target.
* Missing permissions suppress the whole cue, including its presence. The checks cover curves, start snapshots and attribute tests inside `if`. A tick gated by `only:"worked"` or `only:"changed"` needs access to every target field that can determine the gate. A plain level-based loop needs no attribute grant.
* Revoking a field removes the dependent loop from the next snapshot. Replacing a recipient under the same ID invalidates both loops and impacts bound to its previous attribute generation. For identities without an Attributes record, use stable IDs and revoke project visibility before reusing an identifier. A subject with no record has generation zero.
* Events created before cue dependencies were recorded are skipped during impact polling. Existing loops are evaluated from their pinned programs. Keep event history and receipt payloads private, and use fresh queries after visibility changes.

See [the presentation and validation cases](../Source/ExtendedSQLEffects/Private/ESGEffectPresentationTests.cpp) for outcome capture, source and target audiences, socket fallback, repeated polling and reconnect. [CuePrivacySQL](../Source/ExtendedSQLEffects/Private/ESGEffectCuePrivacyTests.cpp) covers field revocation, indirect reads, matching names on different subjects, recycled recipient IDs and replay across durable restarts.

## Children

Each direct `effect_hit` starts a separate reaction chain. Two blows in the same request have separate allowances. All responding guards on one blow share its allowance. The first queued response supplies the chain's durable sequence, so an idle guard consumes no sequence. A reflected hit carries the original chain and depth through dispatch, reopen and replay. The `Effects.DirectHitRoots` test checks 72 independent attacks against an enduring guard, then puts guards on both sides and checks that the ninth reflection cannot start.

Define child effects first. An entry in `starts` names `on`, `effect`, optional `whom`, `when`, `level` and numeric `inputs`. The target defaults to the owner. Other roles are origin, source and striker. Use `required:true` on `applied`, `first`, `stacked` or `full` to share the admission transaction. A refusal rolls back a paid activation. Other starts enqueue a child, including `ticked`, `altered`, `held`, `resumed`, `lost`, `over`, `removed` and `ended`. The queue pins target generation, inputs and child program at the trigger. A chain has at most eight child levels and 64 descendants.

For repeated schedules, each due ordinal starts a new allowance shared by its `ticked` children and every reacting guard. An immediate child retains its parent's depth. The `SQLEffects` log records the root when a deferred branch hits its limit.

Use `first:true` on `applied` or `ended` for one group entry or final departure. Each trigger runs matching slots in authored order. A child can take `level` from an expression, use `from` to choose the origin and bind additional roles with `"others":{"mentor":"origin"}`. A child amount can then read `{"attribute":"power","of":"mentor"}`. The host can provide such a map of role names to owner IDs on direct applications. Effect validation rejects unreachable trigger moments.

The host consumes an `effect_child_queued` event through `{"do":"effect_dispatch","child":"child_1"}`. A failed delivery leaves the job pending. For `effect_child_blocked`, supply every missing host-verified number in `inputs` and the missing `level` if needed. Values captured before or after a missing slot stay frozen. You can also pass the expected `attempts` count to reject a stale reply. Delivery checks the target, origin and additional role generations. Its notice excludes private inputs. The host can inspect the completion timestamp through `effect_child`. To close an undeliverable job supply `discard:true` and a reason ID. Preserve event cursors and request IDs across reconnects.

[ProductionRecordsSQL and QueueRecoverySQL](../Source/ExtendedSQLEffects/Private/ESGEffectRecordsTests.cpp) exercise repeated targets, staged guards, instant and refresh receipts, terminal refusals, damaged secondary indexes, reattached alarms and private provider replies. A constrained 1,300-step writer must roll back 49 entries and their queued children. The same request can then succeed under the default command limits.

### Tracked delivery and recovery

Set `retry:true` on a deferred `starts` entry to let the alarm deliver it, or accept a manually queued job with `{"do":"effect_retry","child":"child_1","attempts":0}`. Required children must settle with their parent. They cannot opt into a retry. The authority can inspect `effect_child` with a child ID. This question reports status, age, attempts, current failure and the next retry time. It withholds the queued program and inputs.

Each wake accepts one retry in deadline and queue order after earlier effect work. A private evaluation checks the entire frozen program, including required children. On success the checked application and job completion commit together. On failure only the retry decision commits. A receipt replay repeats that decision without incrementing attempts. Transient missing inputs, absent owners, missing child programs and parked dependencies back off for 100, 200 and 400 world milliseconds. A stale generation or other terminal failure enters `failed`. After four unsuccessful transient attempts the status is `exhausted`. The authority gets one final attempt with a recorded reason and any missing numbers.

```json
{"do":"effect_retry","child":"child_1","attempts":4,"reason":"provider_restored",
 "inputs":{"bonus":3}}
```

Existing captured amounts cannot be overwritten through this operation. An accepted tracking request records the attempt. Check its returned status for `delivered`, `retrying`, `exhausted` or `failed`. A later discard requires a reason. [ChildRetrySQL and CaptureRetrySQL](../Source/ExtendedSQLEffects/Private/ESGEffectRetryTests.cpp) reopen around retry deadlines, prove failed child rollback, enforce stale callback fences and recover exhausted work.

## Suspended and unknown applications

Before advancing an unavailable application, submit `effect_suspend` with owner, handle, revision and a unique `recovery` ID. It removes the contribution from the active set and freezes the member, including the original program and timer offsets. For an unconfirmed due hit include a stable `delivery` ID. Reconcile with the actor before sending `effect_reconcile` with owner, recovery, revision, delivery and a boolean `applied`. A confirmed hit consumes its ordinal. Until then recovery refuses with `outcome_unknown`.

Use `effect_import` to quarantine an opaque string `payload` with owner, generation, recovery and positive version. The record survives retirement without ticking. The same issuer can inspect `effect_unresolved` using owner and recovery. It withholds the payload. `effect_recover` requires the current recovery revision. For a suspended member it restores the frozen program. For an opaque import supply the original version and a host-validated `migrated` lasting definition with effect, ordinal, remaining milliseconds for timed effects and `next_in_ms` for periodic effects. Recovery skips immediate admission hits. `effect_discard` closes an unusable record with an audit reason after any pending delivery has been reconciled.

The [policy cases](../Source/ExtendedSQLEffects/Private/ESGEffectPolicyTests.cpp) exercise live dependencies, immunity, renewal, guard refusal, provider loss, opaque migration and uncertain delivery across SQL restarts. The [child case](../Source/ExtendedSQLEffects/Private/ESGEffectChildrenTests.cpp) checks payment rollback, program pinning, reflection, replay and stale generations. [Native cases](../Source/ExtendedSQLEffects/Private/ESGEffectsTests.cpp) cover overlapping pauses, refresh, late frames, tick boundaries and action payment.

SeededRecoverySQL compares twelve seeds across uninterrupted and restored runs. It varies periods, final-tick policy, entry amounts, update times and the point at which an acknowledgement goes missing. Each restored run checks event bytes, timer outcomes, final health and cue state. The [clock tests](../Source/ExtendedSQLEffects/Private/ESGEffectClockTests.cpp) compare uninterrupted and interrupted histories across both final-tick policies and four control cases. They reopen SQL at 2,999 ms and before and after settlement at 3,000 ms. Other cases cover overlapping owner holds, a group loop handover, independent grants, restored immunity, stale capture rejection, the session alarm and coincident resume.

The [program tests](../Source/ExtendedSQLEffects/Private/ESGEffectProgramsTests.cpp) exercise publication diagnostics, conditional grants, guarded operations, permission and cancellation, prepared impacts, isolated timelines, frozen source dependencies and changing item quantities through durable SQL. [The optional private catalog comparison](../Source/ExtendedSQLEffects/Private/ESGEffectProjectTests.cpp) uses `-ESGEffectDefs=<absolute JSON path>` for 65 converted programs, including 39 numeric entries, 22 weapon links and nine cooldowns. It exercises the in-memory runtime against private expected values and synthetic resolved item inputs. It does not load a project module or perform actor delivery.

The [admission tests](../Source/ExtendedSQLEffects/Private/ESGEffectAdmissionTests.cpp) cover rolled-back payment, wait and retry, 72 periodic reflections, transitive parking and automatic attach, reopen and catch-up. The [occurrence tests](../Source/ExtendedSQLEffects/Private/ESGEffectMomentsTests.cpp) cover all twelve child moments, stale role replacement, group handover, named cue values, label cycles, selective pauses and death. Generate private comparison fixtures locally with [convert_attributes.py](../Tools/convert_attributes.py) using a trusted SQL export directory and a private scratch destination. Keep generated JSON out of the plugin.

### Population check

[Population500](../Source/ExtendedSQLEffects/Private/ESGEffectPopulationTests.cpp) creates 500 owners with reversible slows and a separate private value. Sixty effects end together at 3,000 ms. The wake arrives 300 ms late. The test checks all 60 terminal pairs, reopens the database, verifies every resolved and private value, replays the wake and repeats with 300 additional idle owners. It verifies 60 idle updates without a database submission. The fixture allows 8,192 rows and 600,000 read steps. It keeps the normal 30,000 write steps. A combined regression run reached the default 50 ms read timeout while seeding owner 300. This stress case now uses the multiplayer host’s 500 ms read timeout. It reports measured callback and worker costs independently. The runtime defaults are unchanged.

The `Effects500` automation line reports logical lag, full-snapshot row count, retained payload bytes, VM steps, bound bytes, SQL callback count, worker time, game-thread submission and callbacks, publication time and elapsed latency. The `projection_us` measurement covers decoding, evaluation and preparation of the write on the worker. It is part of `worker_us`. Payload size excludes keys, database overhead and the separate receipt table. Record timings on the target hardware before setting a release budget. The test asserts behavior and the SQL profile limits. It makes no portable frame-time guarantee.

The test compares an ordinary preview's output and revision to the subsequent worker-prepared settlement before recording the durable results. The worker handles a standalone `effect_advance` over self-contained timers ending fixed contributions. The eligibility check excludes live dependencies, periodic ticks, world captures, controls, cues, grants, stacks, child work and retries. These use the ordinary evaluator. Both paths share the checked SQL commit and replay logic.

The worker still reads the full SQL snapshot and counts every row and byte against the profile. It checks each owner header and live program, then decodes attribute fields and modifier sources only for owners with timers due by the requested time. Those owners retain all their own sources and fields for the normal Attributes recomputation. A timer's origin or helper may be on another owner. With a fixed contribution the withdrawal uses the recipient's stored source, so that reference alone requires no attribute read. The worker orders the due timers by deadline, expiry phase, application sequence and handle. The limit counts whole instants. Any unprocessed instant remains the next wake.

[ExpiryParitySQL](../Source/ExtendedSQLEffects/Private/ESGEffectPopulationTests.cpp) replays the same history in two scopes. One allows this optimization and the other forces ordinary evaluation. After each commit and reopen it compares events, owner generations, values, modifier sources, module records and the stored clock. It covers two expiries on one owner, simultaneous expiries in opposite phases, an idle source, a future timer and a wake with nothing due. A periodic hit then reads the previously idle owner's modified attribute through the full evaluator.

The project owns external confirmation, input acquisition, migrations and renderer integration. The full Rules mutation path still materializes a scope snapshot. Packaged frame and network timing and fair scheduling within one oversized simultaneous group remain separate qualification work.
