# Rules · contract 4

The [plan API](../Source/ExtendedSQLRules/Public/ESGPlan.h) is host-only. The [Expedition example](Expedition.md) runs it against a durable world.

## Project questions and commands

[Project SQL Rules](SQLRules.md) builds a registry from a named scalar query and a checked command. Install the registry on the authority after opening the project’s extended profile and loading its named contracts. Built-in gameplay worlds keep their own release history. The [native test](../Source/ExtendedSQLRules/Private/ESGNamedRulesTests.cpp) uses a separate project relation.

Declare up to sixteen named `sql_reads` in the host’s top-level input. The plan asks `rule_scalar` by local key. Each answer describes the state at entry. An earlier `rule_command` in the same plan does not alter a sampled value. On the worker, each sample must still match before the first write. A changed answer triggers a bounded retry. Project commands then run in dispatch order after the gameplay record changes and before the receipt. Failure of an affected-row check rolls the whole operation back. The host recovers its denial at the same scope revision. Reusing a request with an earlier receipt bypasses the providers, including after a restart.

Use these SQL operations in trusted plans only. The plan binds each query to a permitted calling module, defaulting to `rules`. The session supplies identity and scope from the authenticated request. An isolated watch cannot sample an arbitrary named SQL query. For a standalone live value use the underlying named read with a separate host authorization check. A project that accepts guest input must build its own approved intent and never forward raw SQL or grant access by operation name alone.

## A checked purchase

Create a scope with five coins, then make the purchase with a different request ID.

```json
{"do":"rule_fact","key":"coins","value":5}
```

```json
{
  "when":{"ask":"rule_fact","key":"coins","at_least":5},
  "do":[
    {"do":"rule_change","key":"coins","amount":-5},
    {"when":{"ask":"rule_fact","key":"coins","is":0},
     "then":[{"do":"rule_change","key":"keys","amount":1}]}
  ]
}
```

A fact defaults to zero unless it is [declared](#declare-facts-and-words) otherwise. `rule_read` returns its integer value. `rule_change` refuses a negative result by default. The owner defaults to the issuer. Provide a different owner only after checking its identity and the caller's rights. Conditions support `all`, `any`, `not`, membership, equality and inclusive numeric bounds. A missing answer stays unknown through negation. Only true passes a gate. Use `rule_evaluate` with `when` to inspect the result. Use a registered read operation and a `field` to select a specific output.

## Declare facts and words

`rule_fact_define` gives every holder of one fact the same default, range, writer and audience. Pass `revision` 0 to create it and the current revision to change it.

```json
{"do":[
  {"do":"rule_fact_define","key":"trust","revision":0,"default":2,"min":-10,"max":10,"visible":"holder"},
  {"do":"rule_change","owner":"ada","key":"trust","amount":-5},
  {"do":"rule_fact_define","key":"title","revision":0,"type":"text","default":"stranger","visible":"all"},
  {"do":"rule_word","owner":"ada","key":"title","value":"harbor master"}
]}
```

* `min` and `max` refuse a write with `insufficient` or `limit`. A declared `min` below zero allows a debt that `rule_change` refuses by default.
* `writer` names the only feature that may change the fact. Steps that a designer writes always count as `rules`, whatever feature runs them.
* `visible` is `host`, `holder` or `all`. Only declared facts with `holder` or `all` appear in the [views](GuestViews.md) of a player. A number without a declaration answers every question that the host lets a guest ask. Declare what must stay secret.
* What a guest may not see, a plan that the host wrote for the guest may still change, for example to pay the shop.
* `travels` lets a [character take the fact along](Transfer.md#declare-what-travels).
* `versioned` counts every effective change. `rule_read` then returns `version`, and a write with `version` is refused as `stale_fact` if somebody was faster.
* `holder` says whose the fact is: every `player` has one (default), every `group`, or the `world` alone. Whoever is named stands for the group with this member, the first one by name. So a step about a player changes the stores of the crew, and somebody without a group is refused with `no_group`.
* `"clamp":true` in a change stops at `min` or `max` where it would be refused otherwise.
* `rule_fact_define` with `"remove":true` ends the declaration. What somebody holds under this name stays, as a fact without one.
* `"clear":true` returns to the default. `rule_word` reads and writes texts of up to 1,024 characters. Without a declaration only the holder reads a word.

## Groups

`rule_group` with `joined` adds or removes a member, `rule_members` answers 1 or 0 for one member. `rule_group_define` declares `capacity`, `roles` and `visible` (`members`, `all` or `host`). Groups of one `kind` with `"exclusive":true` admit each member once. The answer carries the `roster` version. Pass it back to act on exactly that roster. `rule_group_close` ends a group, and its name can serve again. The players who play together belong into a group called `party`, because [content of the editor](Content.md#who-is-meant) means them by this name.

## Ask more than one thing

* **Chance.** `{"chance":0.25}` is true once in four times. The same request draws the same result again, also after a restart. Two chances with the same `slot` in one plan share one result. A preview draws from a stream of its own, and nobody who chooses request IDs can search for a lucky one. A question or a watch never draws: the answer is unknown unless the chance is 0 or 1.
* **A whole group.** This is true when at least three members have level five. Two sure members and one unknown leave it unknown.

```json
{"each":{"ask":"rule_read","owner":"@member","key":"level","at_least":5},"group":"crew","at_least":3}
```

Use `members` instead of `group` for a fixed list, and `"every":true` with `"empty"` for all members, where `empty` is the answer for nobody. A condition has up to 128 parts and 16 levels, and the one inside `each` has as many for every member.

* **A new name.** `"@new"` as a value of a step becomes a name that nothing in this scope has had before, such as `new_7`: for a roll, a run of a quest or an occurrence in steps that run many times.
* **Names filled in later.** `bind` replaces every `"@name"` in a plan before anything runs. A name without a value refuses the plan, also in a branch that would not be taken. `"@issuer"` always stands for whoever runs the step, also without `bind`: the player who uses an [authored action](Extensions.md), the holder of a trigger, whoever has planned a job or written an offer. A name with a dot, such as `"@event.shop"`, belongs to the feature that runs the steps later and passes. So does an unknown name inside content that another feature keeps, such as `"@leader"` in the nodes of a dialogue.

```json
{"bind":{"buyer":"ada"},"when":{"ask":"rule_read","owner":"@buyer","key":"coins","at_least":5},
 "do":[{"do":"rule_change","owner":"@buyer","key":"coins","amount":-5}]}
```

* **Why not?** `rule_explain` with `when` returns the answer and one entry for every single question, with its place, its own answer and the value it found. A viewer sees that something is hidden, not what.
* **Your own reason.** `{"do":"rule_refuse","reason":"shop_closed"}` refuses a plan on purpose, for example in the `else` arm.

## Do the same for every member

`rule_each` runs its steps once for every member of a group, or of a list in `members`. `@member` is the present one.

```json
{"do":"rule_each","group":"crew","only":{"ask":"rule_read","owner":"@member","key":"level","at_least":5},
 "steps":[{"do":"rule_change","owner":"@member","key":"coins","amount":5}]}
```

All members together are one change of the world: if one step is refused, nobody gets anything. With `"skip_refused":true` a refusal skips only the member that it concerns, and `refused` in the answer names the reason. Pass the `roster` version of an offer to pay exactly the people who were promised something. A plan has room for 256 calls. Give a larger group its shares in pages with `rule_page`.

[Event triggers](Triggers.md) run a plan when recorded events complete a pattern. The [typed nodes](TypedSteps.md) build all of this without JSON.

## Transactions, retry and privacy

Call `ESG::Submit` on the game thread with a session, `FESGRequest` and one completion callback. The request key is unique within the database, scope and issuer. Keep the original input, version and expected revision on retry. Object key order is ignored. The stored result is looked up before invoking `Resolve`. Supply a pure host resolver to rebuild a plan from stable inputs. It may be called again if a competing commit wins. Supply `Disclose` to recheck authorization on both fresh and replayed results.

Before a plan starts, the names of all operations, arguments and parts of a branch or condition are checked, also in branches that would not be taken and in steps that a job, a trigger, an offer or an authored action keeps for later. So is their shape: a step is one operation, or `when` with `then` and perhaps `else`, and only a whole plan puts a condition beside `do`. The lists of a job, an offer or a trigger hold up to 64 steps. A name that begins with an underline is a note of the author and is ignored everywhere. `FESGResult::Where` names the place of a mistake. The rows of a scope stay in memory after the first plan. They are immutable, and a plan copies only the rows that it changes. So the cost of a plan follows its own work, not the size of the world. Handlers run in order. A refusal discards the changes and reports the failing step. SQL compares the scope revision, writes changed records, and saves the result under one savepoint. Plans of one frame build on each other in the order in which they were submitted. If another writer was faster, the plan is evaluated again on the new rows, up to eight times. Acceptance increments the scope revision, a terminal refusal only records the answer. A replay does not re-emit events. A nonterminal error such as `busy` or `world_not_ready` should be retried with the same key. Resolve an unknown outcome before issuing a replacement. Session shutdown is a barrier. Drain pending work before closing, transferring or switching profiles.

Version 4 separates facts, events, entity values, module headers, attribute owners, individual values and modifier sources. See [storage, upgrades and resumable pages](Storage.md) for the eleven tables, named reads and upgrades from versions 1 through 3. Use release migrations for schema changes and map any embedded IDs explicitly. Protect receipt retention for the lifetime of the business right. The runtime keeps the most recent 512 events in a scope and up to 4,096 for readers that still need them, such as quests, triggers and the director, assigns increasing sequence numbers and rejects uncovered count intervals. Consume events promptly. The context bounds a plan to 256 dispatches including the wrapper, 16 levels of calls and 256 events. Every scope must fit in a single SQL read with the configured row and byte limits. [Clean up](HostWork.md#clean-up) finished records in time.

World time uses integer milliseconds in gameplay. The host advances `FESQLSession::SetWorldTimeUs` from its simulation clock. Accepted plans can advance the same high-water mark. `esql_now_us()` exposes the exact value in SQL. The [scope alarm](HostWork.md) processes due work of all features. The [scheduler](Scheduling.md) describes jobs and calendars.

## Count events after the history window moves

Use `rule_count` for a filter over retained events. It returns `history_unavailable` for a gap. For totals that must survive trimming, register typed evidence before the first event in the scope. This example runs as Alice in a host plan.

```json
{"do":[
  {"do":"rule_register_event","type":"delivery","version":1,"producer":"rules",
   "unit":"pieces","subject_kind":"item","credit":"roster",
   "fields":{"shop":"id","paid":"boolean"}},
  {"do":"rule_note","type":"delivery","version":1,"occurrence":"invoice","ordinal":0,
   "quantity":4,"delta":4,"subject":"ore","roster":["alice","bob"],
   "payload":{"shop":"west","paid":true}},
  {"do":"rule_total","type":"delivery","version":1,"unit":"pieces","holder":"bob",
   "select":"one","subject":"ore","measure":"quantity","through":1}
]}
```

This returns 4. The producer is the calling feature. Use `rules` for a host plan. A later `version` of a registration replaces it and its totals go on, the same or an earlier one is refused, and `"remove":true` with the `type` takes the registration and its totals away. A host or owning provider supplies the trusted occurrence ID and zero-based ordinal. Supply `cause` to identify the originating event. Its default is the occurrence ID. A guest cannot register a type or issue evidence. The payload must contain exactly the declared fields, with up to 32 fields and 4,096 UTF-8 bytes. Allowed field types are `id`, `integer`, `boolean` and `text`.

* The actor receives credit once. With `credit:"roster"`, supply up to 32 additional IDs, including any overlapping party members. Reordering the same membership preserves the occurrence identity. With `credit:"actor"`, omit the roster.
* Each accepted occurrence appends one `rule_noted` event with the type, subject, earning roster, amount and typed payload. An ordinary `rule_emit` of a registered type counts for whoever reports it, also by subject, and for the world, which `rule_times` answers with the sum of its amounts in `value` and with `times`. An amount that is missing is one. Up to 256 subjects of a type are told apart for each person, and one row keeps all of them. `rule_emit` cannot use the name of an event that a feature reports itself. Such an event counts in the same way once `{"do":"rule_register_event","type":"item_gained","counted":true}` asks for it, for [whoever it is about](#what-an-event-is-about). The producer, occurrence and ordinal survive log trimming. A duplicate under a fresh request emits nothing. A changed payload, roster or actor under the same occurrence fails the plan.
* Choose `measure` explicitly. `events` counts occurrences, `quantity` sums positive units and `signed` sums positive or negative deltas. Use `select:"all"`, `select:"none"` for occurrences with no subject or `select:"one"` with a subject ID. All three selectors remain distinct. The default holder is the authenticated issuer. Resolved intents and viewer predicates cannot inspect a different holder.
* Use `through` to require the exact upper sequence or omit it for the current end, including earlier steps of this plan. A late registration starts at its registration sequence. For that case, pass the matching `from_seq` explicitly. Requests for lifetime coverage starting at zero fail when earlier evidence is unavailable. Reconstruct a chronological decision with a pinned event reader.
* The receipt, occurrence, event and totals commit or roll back together. The database keeps one indexed receipt per business occurrence under the reserved issuer `~evidence`. A provisional pass gathers keys. A fresh consistent read joins just these receipts into the plan. Old occurrences stay out of ordinary scope snapshots, including after log trimming. Budget persistent storage for the retained receipts. The in-memory evaluator keeps its own occurrence map within the supplied state.

The [SQL tests](../Source/ExtendedSQLRules/Private/ESGEvidenceTests.cpp) exercise overlapping rosters, ordered questions, invalid fields, failed payments, reopening, duplicate delivery and more than 512 subsequent events.

### What an event is about

The features report with fields of their own: `item_gained` has an `item` and a `count`, `effect_ended` an `effect`, and `loot_paid` a `table`. Patterns read them as `subject` and `amount` all the same, so a quest step says `{"event":"item_gained","subject":"rope","counts":"amounts","target":3}` and a trigger `"@event.amount"`. An event that has a `subject` keeps it: that of `dialogue_ended` is the outcome, and the conversation stands in `dialogue`. [Features](../Features/) lists the fields under `event_fields`.

Two people can matter in one event. The `actor` has caused it, and a feature names the `owner` to whom it has happened: whoever has gained the item, on whom the effect has ended, whose quest is done. With `person` a [quest step](Quests.md#counting), the beginning of a quest and a [trigger](Triggers.md) mean the owner, also when somebody else or nobody has caused it. When the owner is a group it is an event of every member. An event of your own belongs to its actor.

## Guests

[Guest views](GuestViews.md) show a player everything that the features declare as visible, and carry decisions back. Use `WatchForViewer` to evaluate a single approved condition for a guest. Every observed question needs an exact grant, including each bound and every leaf of an expanded custom condition. The provider also checks the current audience. For instance, granting a `director_read` comparison cannot reveal private intensity, and revoking a Simulation viewer invalidates an approved duty check. A hidden field returns `unknown` even under negation. A guarded payment needs a confirmed true answer. Host-resolved intents apply the same provider projections inside conditions as direct reads. Private host plans retain access to their full records. Recheck disclosure before publishing a queued or replayed receipt.

Keep all legs of a transfer under one original Rules request key. A provider that recognizes a repeated operation protects its own changes. A new surrounding request can still execute sibling actions. For Director rewards, use the source's outcome-specific `rewards` list. For an Interactions handoff, put admission charges and grants inside the destination's action list. Give every independent external grant its own durable business key.

Add a Blueprint subclass of [UESGIntentComponent](../Source/ExtendedSQLRules/Public/ESGIntentComponent.h) to the replicated player controller. On the host, call **Bind Gameplay Player** after authentication against an open managed profile. Supply the host's flat player ID and active scope. Rebind when either changes or the session reopens. An empty player revokes access. Override **Build Gameplay Plan** on the host. Accept only supported verbs and versions. Validate target access, offered revision, selection and current world facts. Return an empty string to refuse. Construct prices, rewards, seeds and all actions from trusted data. Override **Gameplay Public Reason** only for approved denial codes. **Gameplay Public Values** adds the numbers and IDs that belong into the message, such as `{"gold":40}`. They arrive in `Output` of the receipt, and the client writes the sentence in its own language.

Call **Send Gameplay Intent** on the owning controller and listen to **On Gameplay Receipt**. Use a new GUID for each decision and keep it for transport retries in the same world epoch. The owning client allows up to 16 outstanding calls. The host shares an independent limit of 16 pending calls and 20 starts per rolling second across controllers bound to the same player and session. The final quarter of the SQL queue remains available for host work. An admission refusal returns a nonterminal `busy` receipt, and a technical fault in which nothing was written returns `unavailable`. So does a decision that meets a new binding of its player or a scope that is full. The queue tries both again. A decision that no repetition can store, because its plan is too large for one transaction or finds no room eight times, is refused as terminal, and the queue goes on. Retry in order after backoff using the original GUID and offered revision. The host counts each admitted attempt, including a replay. Changing controllers or scopes does not clear the window. After rebinding, reacquire the approved offer. Use a separate project business key for claims that survive a world restore. Send continuous input over the project's own sequenced input path. The component carries discrete decisions.

Listen to **On Gameplay Binding** or `OnNativeBinding` for local changes of authorization. The component updates its binding and clears the old pending set before notifying listeners. A separate controller RPC may arrive before that component update under Iris. On revocation, clear offers and disable sends immediately.

For a lost reply, call **Pin Gameplay Intent** on a newly bound player's decision before persisting it. Keep the resulting world ID and epoch with its exact inputs, original offered revision and GUID across process restarts. The ticket also carries a mark of this restore, so a ticket from another restore of the same save is only looked up and never carried out. The mark comes with **On Gameplay Binding**. Before that **Pin Gameplay Intent** returns false. Pinning never rewrites an existing ticket. An unpinned immediate send binds to the current world at send time. Never reconstruct a saved request from those defaults. Both peers need the same version of the binding and intent RPCs.

**Queue Gameplay Intent** accepts up to 16 dependent decisions per binding. It submits the head, backs off for 125, 250, 500 and then 1,000 ms on repeated busy answers and advances only on a terminal receipt. Listeners receive intermediate busy answers too. A terminal refusal also advances the queue. Queue dependent follow-up work from the accepted callback if it requires success. **Send Gameplay Intent** is independent of this ordering. The queue is transient and cleared on rebind. Persist unresolved decisions separately and restore them only for the same authenticated profile, scope and issuer.

The host can replay a prior epoch ticket in the same world only when its exact canonical input still has a durable receipt. The lookup bypasses plan resolution, projected execution and writes. A missing receipt gives a nonterminal `outcome_unknown`. This stops the lane until rebind. A different world or future epoch fails local pinning. Reconcile the business key and any external provider first. A new binding alone cannot establish whether an old debit committed.

Authenticate and bind the new controller to the same scope and issuer. Retry that exact intent to recover the receipt without running the plan again. A changed request under the same GUID conflicts. The [loopback test](../Tests/Network.md) interrupts an actual connection between the commit and delivery.

**Gameplay Public Action** and the native `NativePublicAction` delegate let the host approve a zero-based action index on a terminal denial. Map the private reason and one-based internal step against the viewer’s currently authorized offer and its version. A combined command maps to its first visible source action. Return `-1` to withhold the index, which is the default. A guest reads `FailedStep` only when `HasFailedStep` is true. Index zero is valid. The component rejects indices outside 0–255 and reevaluates disclosure on every replay. Granting an index leaves the reason and output private unless a public reason is separately approved.

## Withdraw stale offers

Use **Watch Gameplay Offer** on the host when a passing answer enables an action. A new publication in that scope immediately sends `Known=false` with the obsolete scope revision. Disable the control until a fresh known answer passes. Submit with its exact revision to prevent a stale price or permission from being used. A stale revision is rejected before the resolver runs. Host-side invalidation happens in the SQL publication update. Frame delivery to a remote player also depends on transport and rendering.

This pin is private to the host. **Watch Gameplay Rule For Viewer** still hides unrelated edits, including their timing. Never forward raw scope invalidations to a guest. A terminal gameplay receipt carries the host clock sample in `WorldTimeUs`. Use it as an anchor, separate from the original decision time on replay.

## Settlement and delivery

* Use `rule_obligation` with debt ID, owner, asset, beneficiary, due time, balance and optional priority and cap. Lower priority numbers are paid first. `rule_quote_settlement` previews `rule_settle` with gross income and a unique income ID. Reusing that ID preserves the original allocation across later changes. If the purse of a lender is full, only what fits is paid, and the rest stays owed.
* A refused release keeps the quote open and marks it as stuck with the reason. The host repairs the cause and calls `rule_expire_quote` itself. The release of one offer may prolong or cancel another one that is due in the same moment.
* The steps of an offer run as its writer and with the rights of its writer, whoever agrees last, revises it or drives the clock. Their chances belong to the offer and its revision, so nobody can try again for better ones.
* Use `rule_quote` for a participant list with optional hold and release actions, a deadline and settlement actions. A revised quote requires new consent. The final `rule_consent` settles in that same plan. The scope alarm releases the holds of an expired quote. Write what changes hands into `terms`, because the parties see only that part.
* A quote ends early with `rule_cancel_quote`, by its writer or by one of the parties. Its holds go back at once. A party that only wants to think again sends `rule_consent` with `"accept":false`.
* `rule_repay` pays an open debt from the purse of its owner, whole or in part, or lets it go with `"forgive":true`. `rule_obligation` with the present `revision` changes the balance, the due time, the priority or the cap. `rule_debt` reads one debt, and `rule_debts_view` shows a player the own ones. `owed` in the answer of a settlement is what remains due.
* `rule_setting` records a default, optional explicit override, writer, limits and revision. Its `type` is `int`, `number`, `bool` or `text`, and `int` without one. Pass revision zero to create it. `rule_setting_read` exposes the effective value. A reset restores inheritance. With `activate_at` a change waits beside the current value and counts from that world time on, for every reader at once.
* `rule_enqueue` stores a delivery key and payload in the transaction. Dispatch using a fresh `rule_dispatch` request and contact the service only after a new successful commit. Record the confirmed result using `rule_reconcile` with the attempt number and delivered flag. After an ambiguous send, inspect `rule_delivery` and reconcile using the provider before retrying. Only explicitly idempotent providers may retry an unconfirmed send.

See the [native settlement tests](../Source/ExtendedSQLRules/Private/ESGEconomyTests.cpp) and [recovery tests](../Source/ExtendedSQLRules/Private/ESGPlanTests.cpp) for executable examples.

## Versioned permissions

The host authenticates the issuer and owns the allowlist. When it needs a durable lease, issue a trusted plan with `rule_permission`. The example grants Alice the right to buy ore until world millisecond 100. Revision zero means create. Each grant, amendment or revocation requires the previous revision and returns a new revision.

```json
{"do":"rule_permission","permit":"smith","member":"alice","verb":"buy","target":"ore","version":2,"revision":0,"until":100,"allow":true}
```

The host builds the guarded purchase from the authorized offer. Validate price, reach and available goods in the same decision. Here the host uses the granted contract version 2 and lease revision 1.

```json
{"do":[
  {"do":"rule_require","permit":"smith","verb":"buy","target":"ore","version":2,"revision":1},
  {"do":"rule_change","key":"coins","amount":-5},
  {"do":"rule_change","key":"ore","amount":1}
]}
```

The scope, member, verb, target, version, revision and exclusive deadline must match. Revoke with `allow` false. The row survives to prevent accidental reuse of an older grant. A plan built by `Resolve` cannot change permissions. Projects choose which commands require a lease. Restrict grant, dispatch and reconciliation commands to trusted host code.

Use **Classify Gameplay Receipt** for native or Blueprint denial handling. The node derives its result from the public reason available to the caller. A withheld reason stays a generic rejection. Consult `Terminal` before retrying. A successful replay is an acknowledgement of a prior commit, never a new permission.

## Reconcile an interrupted delivery

Pin a service with `provider` and positive `version` on `rule_enqueue` and repeat both on every dispatch and confirmation. Keep the same delivery ID at the provider. Call the service only on a fresh committed dispatch. A crash before recording confirmation leaves `sending`. If the provider outcome is unclear, submit `rule_ambiguous` with the attempt number. The durable state becomes `unresolved`. Query the provider separately and use `rule_reconcile` with `attempt`, `delivered` and a stable `evidence` ID from that check. Only a confirmed negative returns the work to pending. A stale confirmation cannot settle a later attempt.

The [authority tests](../Source/ExtendedSQLRules/Private/ESGAuthorityTests.cpp) cover expiry, reissue, revoked access, changed viewers and provider reconciliation across restarts.

## Receipt retention and costs

On a managed authority, `ESG::PruneGuestReceipt` accepts the authenticated scope, issuer and request GUID. Use it after retiring an offer or withdrawing access to historical response details. It removes the host output, reason and action index from that guest receipt. It retains the canonical intent, acceptance, scope revision and request key for conflict detection and replay. This is a retention operation on a single guest receipt. It never removes underlying business claims, event history, service records or the original intent. Use a separate project retention policy for those records.

Revoke the controller binding first to fence answers already in flight. Wait for the retention callback before closing the profile. Authenticate the next controller as usual. An unchanged request still returns the prior outcome without rebuilding the purchase. A pruned denial is generic even if a new disclosure policy would otherwise return its action index.

Set `FESGRequest::bTrace` to collect a local `FESGCost` for the current call. It records reads, reduced pages, submitted statements, write parameter bytes, database steps and elapsed milliseconds including callback delivery. Text uses UTF-8 byte length, numeric values count as eight bytes and blobs use their actual length. This excludes SQL source, binding names, network traffic and engine overhead. The trace is absent from the durable receipt and the guest response. A replay reports only the work of looking up the stored answer. The [mixed purchase test](../Source/ExtendedSQLRules/Private/ESGMixedTests.cpp) finds the accepted limit and checks the next size.

## See what a plan would do

Set `FESGRequest::bExplain`, or use the Blueprint node **Explain Gameplay Plan**, which changes nothing. The result then holds every operation in its order with arguments, answer and refusal, the arm that each branch took and the value that each question found, the changed records before and after, and the events. Steps marked `undone` ran inside a part that was refused later. This is for tools and tests on the host, never for a guest.

```json
{"steps":[{"do":"rule_plan","depth":0,"with":{}},{"do":"rule_change","depth":1,"with":{"key":"coins","amount":-5},"answer":{"value":2,"before":7}}],
 "changes":[{"record":"rules/facts/ada","before":{"coins":7},"after":{"coins":2}}],"events":[],"cost":{"statements":5}}
```

## Who still reads the history

A scope keeps an event until every reader has passed it: triggers, quests and the director. If one stands still, for example because its feature was removed from the project, the scope refuses new events with `reader_behind` as soon as more than 4,096 are waiting. `rule_readers` lists every reader with its distance. `rule_reader_drop` removes one, and that feature then starts at the present and has missed what lies between.

## Settings and quotes

Only a setting's writer can change it or read a private value. An unknown key and a private setting belonging to someone else give the same read refusal. Set `public` to true to expose the value to other authenticated readers in that scope. A `shared` setting has no writer of its own, so every plan of the host may change it. `places` gives single places a value of their own, `{"north_depot":7}`, which `rule_setting_read` answers with `place`. What was set for everybody by hand comes first. `"remove":true` ends a setting. Limits are fixed at creation. Changing visibility or the effective price does not rewrite an accepted job or a prior quote. To require another price, revise the quote and collect consent again.

The quote writer owns the reservation. Settlement and release use that writer as their default actor even when another party casts the final vote or a scheduler expires the hold. Always name the owner explicitly when moving a different account's balance.
