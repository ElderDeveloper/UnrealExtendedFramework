# Dynamic Actions · runtime contract 3

Enable `dynamic_actions` and `rules`. The host builds an activation from a definition and that issuer's current sources. The saved build remains fixed through wind-up, equipment changes and callbacks. Validate live permissions and targets on every pulse.

## Drill once

Start with three energy in Rules. Register one source with two modifiers. Each object below is a separate trusted host request.

```json
{"do":"rule_fact","key":"energy","value":3}
```

```json
{"do":"dynamic_set_source","source":"pick","revision":0,"grants":{"training":1,"echo":1}}
```

```json
{"do":"dynamic_start","action":"mine","activation":"first","definition":{
 "costs":[{"do":"rule_change","key":"energy","amount":-1}],
 "root":{"id":"core","type":"action","event":"swing","params":{"do":"rule_change","key":"ore","amount":2}},
 "modifiers":{
  "training":{"ops":[{"op":"stat","target":{"id":"core"},"value":1}]},
  "echo":{"ops":[{"op":"wrap","target":{"id":"core"},"match":"exact",
    "node":{"type":"repeat","id":"twice","params":{"times":{"base":1,"per_stack":1}},"children":["$wrapped"]}}]}
 }}}
```

```json
{"do":"dynamic_settle_pulse","activation":"first","revision":1,"ordinal":1}
```

The outer cost runs once. The wrapper runs the trained swing twice, for six ore. An action inside the repeated subtree would also run twice. The entire pulse uses one Rules transaction. Retry a lost receipt with the same request key.

## Compile

- `dynamic_set_source` replaces the source's entire `grants` map at its expected revision. Send an empty map to clear it. Positive stacks combine by modifier, sorted by earliest layer, priority, modifier ID and author order.
- Use the host command `dynamic_preview` with the same action and definition to inspect the compiled graph. Types are `sequence`, `repeat`, `cycle`, `weighted`, `branch`, `periodic` and `action`. An action's `params` contains a registered native Rules call. Each node needs a stable `id`. Its optional `edge` overrides the ID as the continuation key, unique among siblings. Branches evaluate a Rules `when` condition at execution. The first child runs on true, the second on false. An unknown result refuses the pulse.
- A `periodic` node counts successful visits in the selected scope. Set `params.frequency` to a positive integer and provide two children. Every Nth visit runs the first, all others run the second. Each visit counts separately inside a repeat. A refused pulse leaves the count unchanged.
- Weighted and cyclic choices filter direct children by `when` before selecting. A nested branch uses its condition to route its own children. To gate an entire branch, put it in a conditional sequence. Weighted selection uses positive integer weights in declared order. A cycle remembers the last settled edge and the previous order. It can skip a vanished edge and wrap to a surviving successor. An empty selection refuses with `empty_choice` and rolls back costs.
- `applies` and `target` can filter by node ID, type and tag. `match` chooses all, first or exact. `child` appends to a non-choice node. `entry` adds a choice. `weight` sets an entry's integer weight on a weighted choice. `wrap` inserts one original subtree at `$wrapped`. `replace` substitutes a node. `stat` changes one numeric parameter on the final graph using add, set, multiply or divide.
- `edge`, `occurrence`, `all_tags`, `any_tags`, `without_tags` and `path_tags` refine a selector. Path tags include the current node. An occurrence starts with `root` or the modifier and rule keys, followed by the edge path separated by pipes. A modifier can select earlier reaction subtrees. Destructive edits that simultaneously select an ancestor and descendant fail. Numeric edits run last. A dotted `field` addresses nested parameters. Constants apply per stack and `{"base":1,"per_stack":2}` applies once at the combined count. Optional `min` and `max` clamp the result. Inspect `provenance` for contributing sources, layers, revisions, eligibility and matches.
- Set `addressing` to `2` on new definitions to require a stable operation `key` on each insertion. Wrapping `root|harvest` with key `repeat` from modifier `echo` assigns the wrapper `root|harvest|$echo|repeat`. The original stays at `root|harvest` even inside another wrap. A replacement gets its own occurrence and takes over the original edge. Both retain the original weight unless overridden. Version 1 remains the default for existing paths. Migrating a stored counter from a version 1 wrapper requires an explicit host decision.
- A replacement may `inherit` selected parameter names, except `do`. Explicit replacement parameters take priority. Inserted commands accept `{"stack_value":{"base":1,"per_stack":2}}` inside arrays or objects to compute a single numeric field during compilation. A literal object containing `base` keeps its ordinary meaning outside this envelope.
- A `rule` operation attaches a reaction with `key`, `event` and `node`. Optional `source` filters the emitting node ID and `occurrence` selects its path. Eligible signals count before `frequency`, `cooldown` and `chance` checks. The root `coefficient` scales chance and `factor` scales the coefficient inherited by child signals. Frequency formulas stop at one. Events drain in first-in, first-out order. Set the definition’s `generation_limit` from 1 to 4, default 4. A rule’s `generation` is the greatest incoming signal generation it accepts, default 0. A limit of 3 allows descendants at generations 1, 2 and 3. Reaction draw streams include the seed, activation, pulse, rule, occurrence, target identity and generation, and signal generation. Set `trace` true at admission to include up to 32 reaction decisions in the last pulse result. Each records its eligible count and outcome. The optional integer draw is in millionths. The compiler limits graph depth to 16, nodes to 256 and reactions to 32. Runtime execution allows 192 node visits per pulse, including reactions.

## Catalog, templates and values

Publish with `dynamic_define` and the expected revision, starting at zero. These host requests publish a reusable template, override a typed input and then pass the provider's output to a second step.

```json
{"do":"dynamic_define","action":"gather","revision":0,"definition":{
 "templates":{"credit":{"type":"action","params":{"do":"rule_change","key":"ore","amount":1},
  "inputs":{"amount":{"type":"integer","unit":"ore","min":1}},
  "outputs":{"balance":{"field":"value","type":"integer","unit":"ore"}}}},
 "root":{"type":"sequence","id":"collect","children":[
  {"use":"credit","id":"earn","with":{"amount":{"value":3,"unit":"ore"}}},
  {"id":"save","type":"action","inputs":{"value":{"type":"integer","unit":"ore"}},
   "params":{"do":"rule_fact","key":"last_balance","value":{"read":"balance"}}}
 ]}}}
```

```json
{"do":"dynamic_start","action":"gather","definition_revision":1,"activation":"gather_one","immediate":true,"ordinal":1}
```

Omitted overrides inherit template parameters. A null clears an optional parameter. Ports accept `integer`, `number`, `id`, `bool`, `array` and `object`. Containers replace as a whole. Units must agree and numeric ranges are checked. A consumer needs a matching output on every incoming branch or a typed `default` beside `read`. An output inside a repeat requires `reduce` set to `last`. Local values are isolated per target and per reaction. A missing or invalid provider result refuses settlement.

Catalog builds compile on demand per issuer and action. Changes to relevant grants or their layers are combined at the next admission. Ammo-only updates and unrelated grants reuse the prior build. `dynamic_build_info` returns `value` for cache validity, `compiles`, `input_revision` and `definition_revision`. Supply both revisions on start to reject a stale preview. Inline definitions and previews bypass the cache. Admitted activations keep their own compiled snapshots.

`dynamic_growth` accepts an action and the same full source replacement as `dynamic_set_source`. It evaluates the complete graph twice in isolation, reports canonical `before` and `after`, and classifies the proposal as `changed`, `masked`, `capped`, `ineligible` or `no_match`. The Boolean `value` reports a difference. Root-only reactions compare chance after coefficient scaling and clamping. Reactions accepting later generations retain raw chance because descendants may have different coefficients. Recheck the returned revisions before accepting a purchase.

## Resume, release and target

- For ordered device input, supply a stable `input_slot`, a positive host-controlled `input_generation` and positive `sequence` on start. Include the generation on each subsequent pulse, target, callback, release and heartbeat. A new generation fences earlier activations for that slot. An active press blocks another in the same generation. After reconnect, cancel old unwound activations and rotate the host generation before accepting a new press. The sender cannot assign a generation.
- A failed `dynamic_settle_pulse` rolls back every cost and effect. For a confirmed business denial, the host can submit `dynamic_reject_pulse` with the same activation, revision, ordinal and input generation under a new request ID. This consumes only that scheduled beat. A lost or technically uncertain result requires retrying the original receipt first. Denying the final beat cancels the activation. `accepted` identifies the last beat's outcome and `settled` counts committed successes.
- Submit `dynamic_release` with a fresh sequence and the current activation revision to end held input while preserving paid pulses. A late pulse cannot run after release. `target_costs` charges an action array per validated identity with direct `$target` substitution in the same transaction as the shared `costs` and effects.
- `UnrealExtendedSQLGameplay.DynamicActions.HeldSweep` covers generation reuse, conserved 4/3/3 healing, a denied pulse during continued input, recovery on the original cadence, interruption after partial payment and a delayed pulse after reopening.

- `dynamic_status` returns the owner's phase, revision and ordinal. Use `warmup`, `interval` and `pulses` for timed sequences. Times are host milliseconds. A host scheduler drives each due pulse in sequence. Set `immediate` and initial `ordinal` 1 on start for an immediate pulse.
- A `wait_for` list blocks payment until a `dynamic_resume` for each named `slot`. Updates require the latest activation revision. For sustained input, supply `held_until` on start and use `dynamic_held` with an increasing `sequence` and a new `until` strictly before the previous lease expires. Each expiry must be in the future and at most 10,000 ms beyond host time. Expired input requires a new activation. `dynamic_cancel` ends the activation. `dynamic_reset` with the action and expected memory `generation` clears cycle and reaction state and fences earlier builds.
- Set `targets` true, `lock_ms` and supply a `candidates` map from target ID to positive generation on start, `dynamic_update_targets` and each pulse. Missing candidates cannot settle. Optional `grace_ms` preserves acquisition time across a short absence for the same generation. A changed generation always starts acquisition over. Set `target_min` and `target_limit` within 1–64. Each surviving target executes the graph once in stable ID order. `$issuer` and `$target` bind direct action fields. An action with `shared` divides a nonnegative integer `amount` across the final set, awarding remainder units to the first targets.
- For a guarded wait, add `"wait_for":["left"],"callbacks":{"left":{"provider":"station","generation":5,"target":"a"}}` to the definition. A resume supplies `slot`, `provider`, `generation`, activation and revision. When a target is bound, supply fresh candidates at resume. The target must retain its admission generation and pass acquisition both at resume and settlement. Cancellation, release and settlement compete at the activation revision. An already consumed slot cannot be claimed again.

## Durable waits and settlement

Use the definition's `reserve`, `on_finish` and `on_cancel` arrays to run ordinary registered commands in the admission or terminal plan. Direct string arguments can name `$activation` and `$issuer`. The provider owns the reservation and validates its generation. For example, this inspection uses a unique hold ID derived from a new activation. The host must reserve a fresh ID for which the first Items generation is 1.

```json
{"do":"dynamic_start","action":"inspect","activation":"inspect_lot","definition":{
 "reserve":[{"do":"item_hold","hold":"$activation","purpose":"assay","stacks":["coin"]}],
 "wait_for":["scale","lamp"],
 "callbacks":{"scale":{"provider":"station","generation":5,"result":"weight"},"lamp":{"provider":"station","generation":5}},
 "costs":[{"do":"rule_change","key":"credits","amount":-1}],
 "root":{"id":"certify","type":"action","params":{"do":"rule_fact","key":"certified","value":"$answer:weight"}},
 "on_finish":[{"do":"item_hold_settle","hold":"$activation","purpose":"assay","generation":1,"to":"tray"}],
 "on_cancel":[{"do":"item_release","hold":"$activation","generation":1}]
}}
```

The host resolves the provider and its current generation. Each named `result` requires one `answer`. The default is an integer. For a typed value declare an `output` port on the callback, for example `{"type":"integer","unit":"kg","min":1,"max":9}`. The compiler verifies that direct `$answer:mass` references exist and that typed consumers agree on type and unit. The callback checks the declared output range, then the consuming step checks its own range. ID, Boolean, object, array and number outputs also survive a reopen. Results have unique names independent of slot names. Migrate a pending slot with its callback and target binding. The final `settle` checks the remaining waits and runs the pulse in the same plan as the answer. A refused delivery leaves the answer pending, the reservation intact and the charge unpaid.

```json
{"do":"dynamic_resume","activation":"inspect_lot","revision":1,"slot":"scale","provider":"station","generation":5,"answer":15}
```

```json
{"do":"dynamic_migrate_wait","activation":"inspect_lot","revision":2,"from":"lamp","to":"light"}
```

```json
{"do":"dynamic_resume","activation":"inspect_lot","revision":3,"slot":"light","provider":"station","generation":5,"settle":true,"ordinal":1}
```

Release, explicit cancellation and denial of the last scheduled beat call `on_cancel`. Success on the last beat calls `on_finish`. Already paid beats remain committed. The host cancels abandoned reservations on disconnect or timeout. Restrict cancellation commands to the owner's handles. Include an exact provider generation when a resource can be reused.

## Scope and transfer

Set `scope` on the definition. By default the memory belongs to one owner and one action. A shared `memory_key` can replace the action ID for that scope. Cycle cursors, previous edge order, trigger counts and cooldowns refer to this memory. A frozen build reads the latest committed memory when it executes. Send `memory_revision` to guard a preview against intervening writes.

| Scope | Identity and access |
| --- | --- |
| `activation` | One fresh local state per activation |
| `owner` | Authenticated issuer |
| `object` | Bound holder with one current owner |
| `run` | Bound holder with a host-managed list of members |
| `world` | Bound holder shared within the Rules scope |

Bind the last three scopes with a trusted request such as the following.

```json
{"do":"dynamic_scope_bind","scope":"object","holder":"lathe","scope_generation":0,"owner":"alice","transfer":"carry"}
```

Start the corresponding action with `holder:"lathe"` and `scope_generation:1`. Transfer through `dynamic_transfer_scope` with the current generation and new owner. For runs provide the replacement `members` array instead. Transfers always advance the holder generation, so an old activation cannot spend new memory. The initial transfer policy stays fixed. `carry` retains memory, `clear` resets it on every transfer and `rebind` keeps an object's separate history per owner. The host must integrate holder changes with its authoritative object and membership operations.

Use `dynamic_scope_info` with the scope address and action to read memory on the host. Include `memory_key` for a shared key, `activation` for local state, or `holder` and `scope_generation` for a shared holder. Send `dynamic_reset` with this address and the expected reset `generation`, initially zero. A reset advances both reset generation and memory revision. Pulses and queued reactions cannot use a reset memory generation.

## Deferred reactions

A rule's optional `slot` matches the emitting edge. All `path_tags` must occur along its path. New activations pin draw version 2. Weighted choices incorporate the locked target's generation and reaction depth. Traces include the slot, draw version and incoming and outgoing coefficients. Guest status replies omit reaction traces.

Set `defer:true` on a rule to queue its branch on success. Eligibility, chance and cooldown settle with the emitting pulse. A queued event becomes actionable only after commit. Retain the Rules event cursor or durably store each `dynamic_trigger_queued` notice before confirming receipt. Send its activation, `event_id` as `event`, and exact Rules `seq` in a later plan.

```json
{"do":"dynamic_dispatch","activation":"inspect_lot","event":1,"seq":42}
```

For a bound target also supply a fresh `candidates` generation map. Dispatch checks the activation owner, FIFO head, scope, permission and target generation. It runs the frozen branch with its original target, occurrence, derived draw stream, coefficient and remaining pulse budget. Child reactions can append more work. The plan advances the activation's `through` cursor with the child effects. A failed plan leaves the job at the head. If recovery is impossible, the host can discard that head explicitly with `discard:true` and a stable `reason` ID. This records a discard event. The per-activation cursor is separate from a project-wide Rules reader.

Before charging a pulse, the host checks all selected targets and matching reactions against two limits. The originating pulse has **192 visits** for the root and its immediate and deferred descendants. Enqueueing a reaction uses one visit in addition to executing its branch. The activation shares **64 pending jobs** across its pulses. A new pulse must leave space for the outstanding jobs and their possible descendants.

The check adds sequential costs, takes the maximum for exclusive choices and multiplies repeats and targets. It follows matching rules through their generation limits. A zero chance or a source, occurrence, slot or path mismatch excludes a reaction. A possible miss, a cooldown or a frequency check cannot reduce the bound. A complex operation can therefore be refused even when a particular random outcome would fit. Overruns return `action_budget` for visits or `reaction_limit` for queue space. No debit, generated event or counter change survives a refusal.

Dispatch recomputes this bound from the pinned graph and outstanding jobs after a reopen, protecting later siblings on the same pulse. A pre-existing over-budget queue may require an explicit discard with a reason. The host owns frame scheduling and event delivery. A provider must emit meaningful signals only after validating the gameplay outcome. External outcomes use the guarded wait mechanism.

### Preserve the original contact

The host can supply `"event_point":{"x":12.25,"y":-43,"z":0}` on `dynamic_start`. A settling pulse or settling callback can override it for that pulse. Each coordinate is a finite world-space number in centimeters in the range ±10¹². Exactly three coordinates are required. A resolved guest start cannot supply the point.

For a different sample on each target, put `"point_from":"contact"` on an emitting action. Its provider returns the `contact` object. Dynamic Actions copies it before another provider runs. A reaction retains that sample through its descendants. Resampling a different point in that chain or supplying one to `dynamic_dispatch` fails with `event_point_changed`.

Use `$event_point` in a direct parameter and `$trigger` for a reaction's cause. Declare their ports as `object` when using typed inputs. Missing evidence refuses the plan with `missing_trigger_context`. For example, a project provider could accept this child.

```json
{"type":"action","id":"spread","provider":"fire","inputs":{"point":{"type":"object"},"cause":{"type":"object"}},
 "params":{"do":"fire_spread","point":"$event_point","cause":"$trigger"}}
```

The trigger records activation, issuer, signal, source occurrence and slot, target and target generation, pulse, rule, child generation, eligible count, draw version, draw, incoming and outgoing coefficients and any sampled point. A deferred trigger also carries its `event_id` and `origin_seq`. The settlement notice gets a new Rules sequence and retains `origin_seq` for correlation. A traced dispatch returns the triggering evidence and new decisions in its receipt. Keep these details on the authority.

### Recover a pending reaction

After a server restart, call [FESGActionHead::Read](../Source/ExtendedSQLDynamicActions/Public/ESGActionOutbox.h) for the authenticated issuer and scope. It returns at most 64 activation heads in event order. A missing notification or a trimmed event does not remove a job. Begin at sequence zero, continue after the last returned sequence, and wrap to retry work that was blocked. Do this on recovery or after a queue notification. An idle action needs no per-frame query.

Each head reports the remaining visits from its original pulse. Reserve that much work before starting a branch in a frame. Hold an independent branch over to another frame if it would exceed the project budget. For locked targets, sample the current generation in the world and call `Head.Plan(CurrentGeneration)`. For other targets use `Head.Plan()`. An empty result cannot be dispatched. Submit the returned plan through `ESG::Submit` under the same scope and issuer. Persist a unique request ID before sending and reuse it on an uncertain outcome. Only a successful settlement advances the activation cursor. A stale head can be rediscovered. Never transmit this list to a guest.

[OutboxRecoverySQL and ProviderCycleSQL](../Source/ExtendedSQLDynamicActions/Private/ESGActionOutboxTests.cpp) exercise a missed notification after 540 unrelated changes, two activations, two generations of feedback, stale target IDs, retry and a callback that reaches Dynamic Actions through another native provider. Reentry into execution fails with `recursive_action`. Independent sibling actions remain legal.

### Dispatch across frames

Create one [FESGActionDispatcher](../Source/ExtendedSQLDynamicActions/Public/ESGActionDispatcher.h) per host session, scope and authenticated issuer. Share a single `FESGActionFrameBudget` across dispatchers competing for the same frame. Its default limits are 192 reserved visits and eight operations per Unreal frame. An operation is one head lookup or one submission. Visits remain reserved while a submission is in flight and through the frame in which its callback runs. Measure the time spent inside project providers separately.

```cpp
auto Budget = MakeShared<FESGActionFrameBudget>(192, 8);
auto Queue = MakeShared<FESGActionDispatcher>(Session, Scope, Issuer, Budget);
```

Retain both objects and drive the host session's normal update pump. The dispatcher uses `GFrameCounter` on the game thread and owns no ticker.

1. Call `Pump(Now)` after opening. A `Reading` result has queued one SQL lookup, including recovery of missed notifications. When `Peek(Head)` succeeds, check the live target generation and choose a stable request ID for that head.
2. Call `Pump(Now, RequestId, TargetGeneration, OnDelivery)` with generation zero for an unlocked target. `Submitted` promises one `FESGActionDelivery` callback with the original head, request ID, submitted frame, completed frame and Rules result. `NeedsProof` means the inputs or target do not match. `FrameFull` preserves the head for the next frame. Neither case sends a command.
3. On a nonterminal result, retry the same ID and target generation without calling `Wake`. Persist the request ID before submitting for recovery after a restart. On terminal refusal, resolve the blocker, call `Wake`, read the head again and use a fresh ID. A failed read also waits for `Wake`. A committed result prompts another lookup in original event order.
4. Stop pumping on `Idle`. Call `Wake` on a new committed queue notification. A closed session requires a new dispatcher.

## Checkpointed resources

Use `FESGDynamicCheckpoint` from `ESGDynamicCheckpoint.h` for an explicitly lossy host resource. Bind once in the durable world, then use `dynamic_checkpoint_read` with the same issuer and resource to recover after restart. These commands are private to direct host plans.

```json
{"do":"dynamic_checkpoint_bind","resource":"ammo","source":"pistol","window_ms":100,"revision":7,"units":13}
```

Restore one game-thread writer from a fresh successful result. `Spend` and `Stage` advance a live revision. Call `Flush` before the loss window closes, on save or before changing sources. When `Due` is true, further writes wait for a successful flush. Supply host milliseconds and a unique request ID. A normal flush acknowledges only the captured revision. Pass a new source to freeze writes during a handoff. Success advances the source generation atomically with the saved balance. A terminal refusal preserves the previous writer and dirty revision. Reconcile stale generations or balances against a fresh read before replacing the writer. A nonterminal result requires `Retry` on the captured request.

A local spend never emits an award. Use durable `costs` or `target_costs` inside the actual action plan for zero-loss payments. The host owns periodic flushing and source lifetime.

## Qualification

[Settlement tests](../Source/ExtendedSQLDynamicActions/Private/ESGDynamicSettlementTests.cpp) cover dirty revisions during a flush, refused and retried handoff, object transfer and reset, a two-generation deferred reaction across reopens, guarded callbacks and the two-station race against cancellation with a real item hold. All use disposable SQL worlds.

### Authority and compatibility

Resolved guest intents may start a published action. The host binds the player and chooses the allowed action ID, input slot, sequence and holder. Guests cannot publish or replace sources, submit inline definitions, choose seeds, inspect the full compiled graph, enable tracing, provide candidates, issue immediate pulses, settle, deny or resume work. Admit only the intended verbs in the resolver. Enforce packet limits and ownership there as well. `IntentBoundaries` uses the actual SQL resolver path.

An action node can require `provider` to match the command owner. Publication checks native commands in the root and modifier nodes, even with no active grants. The final rewritten graph is checked again at compilation. Builds pin owners for native calls including costs, reservations and lifecycle commands. Cached starts, pulses and deferred dispatch refuse missing or substituted providers with `handler_changed`. Cancellation still works when an unrelated provider is absent, provided the cancellation handlers themselves remain available. Replacing a command implementation under its existing owner requires a compatible contract or a catalog migration. Legacy snapshots without an owner map rely on the original registration contract.

Project providers own authenticated input, authoritative visibility samples, mapping gear and effects to sources, world dispatch and presentation. Waits preserve named results at pulse boundaries. Arbitrary mid-node suspension, general local migration and automatic external event correlation remain project work. Growth compares graph behavior and cannot establish equivalence of arbitrary project handlers. The host supplies the prediction model, transport and audience policy. Physical collision callbacks and the Gameplay Ability System adapter require project integration and qualification.

### Reconcile an owning controller

Use [FESGActionView::Read](../Source/ExtendedSQLDynamicActions/Public/ESGActionView.h) on the host for a committed activation. The SQL read checks the authenticated issuer in the same snapshot as the activation and the scope revision. Its disclosure callback rechecks the controller and grant after the query. A failed or unauthorized read returns an invalid grant. Withhold the payload and revoke any obsolete binding.

Assign a fresh grant to a controller for one world and activation. Bind the owner's `FESGActionMirror` through the trusted binding channel. Deliver the grant, phase, acknowledged sequence, pulse ordinal, activation revision and scope revision only. The scope revision ties a correction to the resource changes that committed with it. An approved observer cue has a separate audience. The action view contains no build, stream, target, callback values, counters for reactions or private error details.

Pass authoritative corrections to `Correct` and the committed view to `Accept`. Use `Current` for presentation. If the correction arrives first, the previous row disappears until a suitable row arrives. Duplicates are harmless and a conflicting payload at the same revision is refused. Call `Revoke` immediately on lost access, disconnect or restore. A delayed row cannot recreate a binding. [ActionViewSQL](../Source/ExtendedSQLDynamicActions/Private/ESGActionViewTests.cpp) covers both arrival orders and revocation during the read.

### Durable acceptance cases

| Test | What it checks |
| --- | --- |
| [MiningReceipt](../Source/ExtendedSQLDynamicActions/Private/ESGDynamicReceiptsTests.cpp) | Three energy at admission. Unequip only the charm. Verify energy, ore and gems at (2, 6, 1), unchanged after replay, then (1, 12, 1). A 15 ore cap refuses the second swing of the next press. Both swings, the charge and the counter are rolled back. |
| DomainSignals | Apply the same repeat to fishing, manufacturing, a fifth-harvest crop bonus and two spell impacts. Dispatch six child signals across database reopens, rejecting a false sequence and replaying each dispatch. |
| [TransactionBounds](../Source/ExtendedSQLDynamicActions/Private/ESGDynamicTransactionTests.cpp) | Measure the real storage overhead. Fill the default 32-statement profile exactly, refuse 33 and separately overrun 30,000 VM steps. Reopen after failures and check the delivery table and fuel. Replay with the provider removed and the last fuel spent. |
| [ReactionBudgetSQL](../Source/ExtendedSQLDynamicActions/Private/ESGActionOutboxTests.cpp) | Refuse a 191-visit root that needs two further visits. Check siblings and a second generation. Accept 188 visits and two one-visit jobs with two queue entries, reopen for each dispatch and retry both receipts. Refuse a second pulse when the projected queue would require 68 slots. |
| [TriggerPointSQL](../Source/ExtendedSQLDynamicActions/Private/ESGActionDispatcherTests.cpp) | Compare four fixed draw vectors and eligible counts, two contacts, local and deferred provider callbacks, removal of the source, rollback, reopen and receipt replay. Reject missing axes and a substituted point. |
| [ReactionFramesSQL](../Source/ExtendedSQLDynamicActions/Private/ESGActionDispatcherTests.cpp) | Schedule two activations across four actual engine frames. Check the visit cap, wrong generation, transient retry under the original ID, terminal denial, clean session reopen, two receipts and no idle queries. |
| OrderedDraws | Eight visits with seeded equality, hits, cooldown and no-draw skips. Reorder an unrelated rule, fail a staged plan and retry with the same visit count. |
| [FiveScopes, TypedResume and KeyedWrap](../Source/ExtendedSQLDynamicActions/Private/ESGDynamicMemoryTests.cpp) | Test all five scopes, stale memory, rebind and clear. Rename a slot after an ID answer, reject out-of-range inputs and a substituted command owner. Add two wrappers and remove them across reopens while keeping one counter. |

### Optional private compatibility check

Run [convert_actions.py](../Tools/convert_actions.py) on a trusted local authored catalog. It reads five table scripts into a disposable in-memory database. Choose a private output directory outside the plugin, catalog and project. Both JSON files may contain project data. Exclude them from staging, commits and distribution.

```text
python -B Tools/convert_actions.py <catalog-dir> <private-dir>/Actions.json
```

Pass `-ESGActionFixture=<private-dir>/Actions.json` to the native automation host and run `UnrealExtendedSQLGameplay.DynamicActions.PrivateMatrix`. Without the flag the private check is skipped. [PrivateMatrix](../Source/ExtendedSQLDynamicActions/Private/ESGDynamicMatrixTests.cpp) compares 11 programs and 33 modifiers at stacks 1 and 20 against a separate Python walk. The reference catalog produces 726 builds, 424 eligible and 418 matched, with 31 distinct directly matched modifiers. It reaches 60 base templates and five additional templates through modifiers, leaving three unlinked. The companion `Actions.audit.json` records the source digest, skipped templates, unresolved direct matches, operation counts and talent and effect links.

The native test also checks reverse source registration order across 11 mixed builds, an earlier reaction enabling a later modifier, and 33 delayed SQL callback probes with source removal, reopen and retry. When a modifier has no direct target, its isolated probe supplies the required tags and slots. This tests compiler and runtime behavior with sampled contacts and success outcomes. Only the target-health condition uses changing live facts. Project physics, network traffic, presentation and running game saves are outside the fixture.

Run `UnrealExtendedSQLGameplay.DynamicActions` for the mining example and durable tests. `TypedTemplates`, `LiveCatalog`, `SevenOperations`, `CyclicEdges`, `WeightedFilter` and `GrowthCaps` exercise compilation and choices. `BoundCallbacks` and `TriggerRecovery` reopen the SQL world between steps and check failed or replayed work. [Expedition](Expedition.md) combines a drill with a director permit and production tray.
