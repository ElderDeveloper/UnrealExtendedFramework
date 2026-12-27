# Quests · runtime contract 3

Enable `quests` with `rules`. Accept an authored contract with `quest_start`. A distinct `run` identifies each attempt at a quest. The owner defaults to the authenticated issuer. Existing active or ready runs prevent a second admission for the same quest and owner. The previous run's `repeats` setting allows `always`, `after_failure` or no repeat.

## Deliver three crates

Send the following objects as distinct host requests with different request IDs. The delivery must commit before the advance can see it.

```json
{"do":"quest_start","run":"order","quest_id":"depot",
 "steps":[{"quest_step_id":"crates","event":"delivered","subject":"north","filter":{"intact":true},
 "also":[{"event":"rail","subject":"north","filter":{"intact":true}}],
 "contributors":"members_at_event","counts":"amounts","target":3,"poi":"north_depot",
 "rewards":[{"reward_id":"badge","allocation":"credited","actions":[
 {"do":"rule_change","key":"badges","owner":"$recipient","amount":1}]}]}]}
```

```json
{"do":"rule_emit","event":"rail","subject":"north","amount":3,"member":true,"intact":true}
```

```json
{"do":"quest_advance","run":"order","limit":32}
```

```json
{"do":"quest_claim","run":"order","reward_id":"badge"}
```

The producing host supplies the inspection flag, membership at event time and actor. The decisive contributor can claim even after leaving. A failed payment rolls back the claim marker and all grants. Use the same request key after a lost reply. Use a new key to retry a confirmed refusal.

## Admission and changes

The host pins the run's scope, owner, issuer, source, opening sequence, definition version, role bindings, admission time and triggering event. `start_when` accepts a Rules condition. Put checked admission fees in `on_start`. The admission and every action commit together. A second board acceptance rechecks the admission slot before any further payment.

- A shared `exclusion` ID blocks other active or ready contracts for that owner in the same slot. A positive `most_runs` caps total admissions. Use `rest` for milliseconds after completion and `period` for a fixed admission window in world milliseconds measured from zero. Failed attempts also apply `rest` unless the accepted offer pinned a separate nonnegative `failure_rest`. Set it to zero to permit immediate retries when the repeat, period, slot and outstanding payment rules allow one.
- Manual acceptance skips events through the latest committed sequence unless `after` selects an earlier boundary. With `begins`, the host searches from the prior run's inspected boundary by default. Event sequence takes precedence over pattern order. The same triggering event cannot open a second run of that contract. `quest_view` reports the owner's `opening` and zero-based `trigger_index`.
- To mix historical and new goals, set `"since_admission":true` on individual event steps. These ignore all evidence committed at or before the original admission watermark, including records after a retroactive trigger. A prerequisite or retry can move the start later. Recount uses the later boundary, so trimming an irrelevant historical prefix cannot prevent repair. The setting is part of the evidence definition. Changing it on upgrade requires an explicit attempt restart.
- Start at revision 1. Read `quest_view` to obtain the revision for a later command. `quest_change` and `quest_recount` require it. Other run mutations enforce it when supplied. A successful mutation increments the revision. Receipt replay returns the original result.
- Bind up to 64 stable IDs in `roles`. A step can filter events using `actor_role` or `subject_role`. A step's `run_key` and `attempt_key` name event fields that must equal this run ID and current attempt respectively. A missing field fails the test.
- For a single event, use `participants_key` to name the event's nonempty array of up to 64 distinct IDs. An optional `eligible_key` names a separate array containing a subset of those IDs. It may be empty. Missing, duplicate, invalid or foreign entries invalidate that observation. An event step with these fields uses a target of one and cannot also complete through a timer, measurement, hand-in or state condition. An upgrade changing either field must restart the attempt.
- Use step rewards with allocation `participants` for everyone present, including spectators, or `eligible` for the eligible subset. The trusted event producer must validate both lists when the event occurs. Only the pinned lists can earn those rewards, even after a later roster change or revival. Each claim pays once. The host decides whether to represent temporary offers using a transient action or a durable grant. Audience selection alone does not enforce expiry.
- The owner can use `quest_change` to replace only those roles declared in `replaceable`. Catch up through all committed events first. A replacement affects later records and leaves earlier evidence attached to its previous identity. Up to 128 role changes can be retained per run. Set `allow_roster_change` to allow changes to `members` for future awards and visibility.

```json
{"do":"quest_start","run":"route","quest_id":"freight","share":true,"members":["ada","bo"],
 "roles":{"captain":"ada"},"replaceable":["captain"],"steps":[
 {"quest_step_id":"dock","event":"cargo","target":3,"actor_role":"captain",
  "show_role":"captain","fallback_poi":"harbor"}]}
```

Advancing once with no further activity consumes the committed start record. Then the owner can submit this change.

```json
{"do":"quest_change","run":"route","revision":2,"roles":{"captain":"bo"}}
```

## Evidence and transitions

- Set `reuse` to `fresh` (default) to reject an explicit cursor before a prior run's inspected boundary. Select `lifetime` to replay from the beginning or an explicit `after` if retained. Select `cycle` with a distinct host-provided `cycle` ID per period to enforce once per cycle and fresh evidence. The opening boundary and high sequence are pinned. `backfilling` marks active readers that have yet to process that initial page range. A trimmed boundary is refused at admission.
- Each page advances the cursor with progress and awards. A missing event returns `history_unavailable`. Rules keeps at least the latest 512 events. Active readers pin earlier unread records. If the backlog would exceed 4,096 events, the producer receives a nonterminal `reader_behind` result. Advance lagging runs before retrying. Size the SQL scope for the actual event payloads.
- The owner can submit `{"do":"quest_recount","run":"route","revision":3,"limit":32}` to reconstruct open event attempts through the previously published cursor. Read at most 128 rows per request. While `recount_cursor` is present, continue with the new revision or send `cancel` set to true. Reopening preserves the draft, locked high sequence and retained evidence. The last page replaces open counts, prefixes, distinct keys and contributions together. A previously unseen terminal decision fails with `evidence_conflict`. Already earned claims stay intact. Run `quest_advance` afterward for events that arrived during the recount.
- The main filter and each `also` alternative match once per step and event. Filters support typed equality, `min`, `max`, `prefix`, `in` and `exclude`. A missing field always fails. Use `counts` of `events`, `amounts`, `sum`, `different` or `in_order`. The last three use `count_key`. In-order steps take a `sequence` of up to 64 IDs and `if_wrong` of `ignore`, `fail`, `restart` or `overlap`.
- A graph has at most 64 steps. `needs` specifies prerequisites, `needs_count` their threshold. Resolve `closes` in ascending `priority` order with step ID breaking ties. The default priority is the one-based array position. Children start after their parent event. `optional` steps can pay independently and `needs_steps` controls required completions. Impossible required thresholds fail the run. `per_actor` caps `events` or `amounts` credit for an attempt. Restarting clears count, distinct keys, contributions and the opening boundary.
- `done_when` and `fail_when` accept Rules questions, evaluated on the live boundary after catching up. Failure takes priority for these checks. Use recorded events for transient crossings. Set `duration` in milliseconds for an open step. Use `when_over: "done"` for a hold, or `if_missed` of `skip`, `restart` or failure. Whole-run `deadline` is an absolute host millisecond. At that instant evidence still qualifies. The next advance beyond it resolves holds before failing the run.
- For `ends: "claimed"` the owner submits `quest_turn_in` before collecting quest-level claims. Step claims remain independent. Enable `can_give_up` for `quest_give_up` while active. `quest_view` returns visible step progress for the owner and claim markers for the issuer. Hidden steps and reward commands stay private.

## Live progress, hand-in and time

Use `quest_status` for a run's status or `none`, `quest_step_count` for settled event credit and `quest_wait` for the current amount. Include `run`, the optional expected `scope` and a visible `quest_step_id` for a step question. A live amount can fall before settlement. A missing provider yields `known:false` without a value. To catch a short-lived crossing, filter its recorded event.

```json
{"do":"quest_start","run":"exchange","quest_id":"supply","steps":[
 {"quest_step_id":"ore","measure":{"key":"ore"},"target":3,
 "hand_in":[{"do":"rule_change","key":"ore","amount":-3},{"do":"rule_change","key":"tickets","amount":1}]}]}
```

```json
{"do":"quest_hand_in","run":"exchange","quest_step_id":"ore","revision":1,"attempt":1}
```

The meter reads as the owner. Use a Rules fact as above or name `ask` as `item_count` or `attribute_amount` with the provider's arguments. The default fields are `value`, `count` and `amount` respectively. The hand-in rechecks the amount and conditions, runs the explicit debit and grants, and completes the step atomically. Omitting `hand_in` enables automatic completion on a successful advance. When a command reports `advance_required`, drain the backlog with `quest_advance` and refresh the revision. Each page is bounded by 256 rows and 8,192 pattern checks.

Use `day_ms` and `first_invalid_day` for a fixed calendar measured from zero. The previous millisecond is the inclusive deadline. For a `personal` run the owner can send `quest_pause` and `quest_resume` with the current revision and run. These freeze clocks while retaining event credit. A timer callback can include `quest_step_id`, `attempt` and `due` on `quest_advance` to reject replaced or paused timers.

## Changing an active graph

On the host submit `quest_upgrade` as owner with the current `revision`, an increasing `version` and the full replacement `steps`. Use `step_map` and `reward_map` for old-to-new names, `remove` for retired steps and `restart` for attempts whose matching rules change. Adding a prerequisite suspends an open child with its credited prefix and remaining time intact. A relaxed target can settle immediately using the last contributor. A claim collision or renaming a scheduled entitlement refuses the change. Existing earnings keep their original payment terms.

## Reward recipients

The reward ID must be unique across all rewards on the run. The earning occurrence freezes the selected recipients and actions. Claiming requires the authenticated player to be one of those recipients or authorized collectors.

| Allocation | Who can collect |
| --- | --- |
| `owner` (default) | The saved owner |
| `credited` | The decisive actor. A timer, condition or event marked `actorless` requires an explicit `fallback` identity. |
| `members` | Each member at earning time can collect once. |
| `shared` | One member collects for the named `beneficiary`, defaulting to the owner. A failed delivery leaves the group claim open. |
| `contributors` | Each actor reaching `minimum` positive credited units across the current attempts, default 1. |

Actions can reference `$recipient` and `$collector` as direct field values. An integer `split` on a contributor award distributes units proportionally using largest remainders with actor ID breaking ties. Each action can use `$share` as its amount. Both total weight and split must fit positive signed 32-bit integers. Separate objectives with incompatible units into different runs. Overlapping objectives each add their own credit.

```json
{"reward_id":"wages","allocation":"contributors","split":10,
 "actions":[{"do":"rule_change","owner":"$recipient","key":"gold","amount":"$share"}]}
```

Use `quest_rewards` with `run` to inspect personal pending count, choices, payment markers and receipts. Replace a reward's `actions` with `choices` for a binding choice. Submit `quest_choose_reward` with `run`, `reward_id` and `choice` before claiming. Shared choices require one named `chooser` among eligible collectors.

```json
{"reward_id":"bonus","automatic":true,"delay":10,"choices":{
 "gold":{"actions":[{"do":"rule_change","key":"gold","amount":1}]},
 "badge":{"actions":[{"do":"rule_change","key":"badges","amount":1}]}}}
```

Automatic delivery uses Rules jobs. Drive `rule_wake` on the host. The `delay` in milliseconds delays that attempt only. A manual claim and the scheduled `quest_auto_claim` share the same payment marker. At most 16 deliveries are scheduled per pass. Run `quest_advance` again for larger groups or rewards earned inside scheduler callbacks. Use `ready_when` to detect a blocked delivery. A false or unknown answer leaves the recipient a manual claim after the attempted automatic delivery. Failed actions roll back the batch.

An explicit host `quest_fail` or an ordinary failure can create a pending `on_fail` action list. Resolve it as owner with `quest_settle_failure` and the run ID. It blocks readmission until settlement and leaves earned step claims independent.

## Recovery and guidance

Give a step a `recovery` object with mandatory `when`, an `actions` array and optional `alternate` guidance key. Include current possession, learned state and outstanding deliveries in the condition. Once the reader catches up, the owner submits `quest_recover` with `run`, `quest_step_id` and `attempt`. The host checks eligibility again and commits fees, delivery and one replacement receipt for the lifetime of the step. An alternate route remains visible in the journal after a replacement.

Set `share` to let current members read progress. Use `quest_track` with the run and optional `focus`, `order` and `follow`. The owner can set `shared` for a group default. A member can opt out with `follow` false and later restore the group setting with `inherit` true.

```json
{"do":"quest_journal","travel":4,"locations":{"bo":"west_dock"},"unavailable":["east_dock"]}
```

The project provides the trusted location snapshot and travel generation. Replace the prior marker set with the returned one and drop older generations. A `show_role` resolves a named binding through this snapshot. Use `poi` for a fixed destination and `fallback_poi` while streaming. The journal includes visible untracked entries and omits quiet and hidden objectives. Each marker reports one representative step and a count. Closing a step restores the next representative.

For a persistent per-viewer snapshot publish from the host as that viewer, starting at revision zero. Each successful publish replaces all locations and overrides and primes the feedback cursor. A previous travel generation or stale revision is refused.

```json
{"do":"quest_publish","travel":4,"revision":0,"locations":{"bo":"west_dock"},
 "overrides":{"route":{"dock":"station"}},"unavailable":["east_dock"]}
```

Read or watch `quest_tracker` with expected travel generation and scope. To request new feedback pass the prior `through` sequence as `after`. Multiple completion events collapse to one entry per visible run. A first read or trimmed interval refreshes the view silently.

Keep the scope, viewer, travel generation, revision and feedback cursor together. On switching worlds, publish a fresh baseline in the destination scope and replace the entire previous view. A resolved guest intent can start a run only for its issuer. It can advance only a run visible to that issuer. A member's advance omits the owner's private evidence boundaries. Keep raw history and the trusted host advance reply on the authority.

## Verification and boundaries

Run the `UnrealExtendedSQLGameplay.Quests` automation group. Add `-ESGQuestSweep` to extend `ThousandHistories` with the durable sweep. It needs no project data.

| Test | What it checks |
| --- | --- |
| `ThousandHistories` | Seed 201188 generates 1,000 histories of 15 records. An independent one-record counter considers actor, membership, evidence type, present or missing inspection, quantity, a per-actor cap and an inclusive deadline. Each trace runs at page sizes 1, 3 and 8. A failed plan leaves the prior snapshot intact. The test discards successful, unpublished pages and compares the rerun from serialized state with the original candidate. |
| `ThousandHistories` with `-ESGQuestSweep` | Reuses the same records in 1,000 SQL scopes, each with three independently paged runs. The first twelve records commit at the deadline and three later ones commit together afterward. Each case exercises a rolled-back preview before settlement and retries both settlement and collection after closing and reopening. The test checks step and run events, decisive sequence, recipient or refusal, count, per-run receipts, SQL receipt count and actual balance. A success line begins `ESGQuestSweep histories=1000 runs=3000`. |
| `InterruptedHistories` | Four shorter SQL histories at all three page sizes with a failed page, reopen and retry after each committed page. |
| `FirstOpening` and `MissingSequenceKey` | The first opening at sequence 40 wins over 42, with one sale at 41. A bell at 17 completes the ordered step despite sixteen earlier records missing the sequence key. |
| `LegacyDeadline` | A synthetic version 1 plugin world upgrades through the managed release chain with a partial cursor, an outstanding single-recipient claim and a run named `runs`. A delayed reader counts ore at millisecond 45 and excludes the next delivery at 46. The original collector can still claim once and replay the receipt. |
| `FiveHundredRuns` | A single scope holds 500 active, single-step quests with the regular SQL fixture limits of 8,192 rows and 600,000 read steps. After reopening, the test inspects the journal, advances the last run eight rows at a time from sequence 400 through delivery 501, reopens and replays its result while another run stays active. |
| `LessonQuota` | Two host commands compete for the final craft. A Rules fact guards the limit in the same transaction as the copy evidence. Packing and selling the same copy count once, another member's sale qualifies and an already empty counter releases the final step. |

The normal tests use discarded candidates, rolled-back SQL previews, clean session closes and retries after a simulated lost reply. The independent model covers ore accounting and the decisive actor. Graph upgrades, branching, collection races, role changes, recovery and tracking have separate cases. [Expedition](Expedition.md) also exercises a full bag and a lost claim receipt.

New scopes store one `rule_record` per run under the `quests` module's `runs` family. A complete run must fit the profile's per-value limit, including progress and pending claims. Existing scopes that store one family per run retain that layout to avoid rewriting a save during a command. Their row requirements can be higher. Use the quest operations for access to either layout. A legacy entitlement that only names one recipient stays available for manual collection even when it lacks the roster required by automatic delivery.

Schedule `quest_advance` on the host for new evidence, elapsed time and relevant live changes. Projects supply the clock, retries for external services, recovery beyond retention and marker presentation. Filter outputs by audience and resolve all guest intents on the host.

`AdmissionCutover` pins over 512 rows behind a reader, reopens during historical credit and recount, checks that a fresh-only objective survives trimming, then verifies different retry delays after failure and success. `TrackerWorldSwitch` uses two durable scopes with the same run ID. It exercises a private run, a shared marker, a replaced guide, a late old-role event, a withheld step, one completion cue and returning to the personal scope. Both tests use real database sessions with simulated authenticated users.

## Private catalog replay

Use the [private fixture command](Dialogue.md#private-catalog-replay) and pass `-ESGNarrativeFixture=<scratch>/Narrative.json` to the isolated automation host. Run `UnrealExtendedSQLGameplay.Quests.CatalogReplay` with Dialogue enabled to include the cross-feature probes. The log reports how many SQL probes ran. Without the fixture flag the whole catalog test reports a skip.

The private audit maps each pair of quest and local objective IDs separately. It normalizes native JSON and JSON strings, preserves the original definition rows and lists unhandled fields per objective. For a condition requiring project evidence, the projected event must carry a trusted `host_verified` flag. The exercise supplies synthetic evidence. The host remains responsible for obtaining proof, validating the event producer and mapping game-owned rewards, hooks, live inventory and recovery.

The test separates three comparisons.

- The full dependency graphs retain their required targets and optional branches. Forward events run through the native evaluator with pages of 1, 3 and 8 and a serialization boundary. Each comparison checks required completion, progress and the decisive cursor.
- Every filter is exercised in isolation with a two-hit target to keep the attempt open for an admission check. The test emits evidence before and after acceptance and omits required host proof on a negative example. Every objective requesting history reconciliation also gets a durable SQL recount with an actual reopen between pages.
- Durable source-derived probes cover admission slots, counted sales and a late calendar reader, different success and failure delays, prerequisite event order, missing tier, product provenance, distinct copies across different event types, and logical conversation credit after a competing response and lost reply. The sale probe attributes the final staff sale to the host and checks a synthetic award, worker refusal and receipt replay. Dialogue probes use a small adapter graph with the source completion identifiers. Leaving without completing earns no credit.

No game cursor or save is migrated by this tool. Live replica travel, full reward conversion, scene execution and producer-side checks such as enforcing a recipe quota remain project integrations.

## Seeded routes and travel

The built-in `UnrealExtendedSQLGameplay.Quests.RiftRecovery` case uses the following trusted event shape.

```json
{"do":"rule_emit","event":"rift_quest_completed","subject":"trial","expedition":"expedition",
 "attempt":2,"participant_ids":["alice","bob"],"standing_ids":["alice"]}
```

Bind `run_key` to `expedition`, `attempt_key` to `attempt`, `participants_key` to `participant_ids` and `eligible_key` to `standing_ids`. Supply the standing subset in the adapter at event production. The test restarts a timed attempt, rejects stale and malformed observations, reopens before advancing and checks the two recipient sets independently. With Scenarios enabled the second participant falls before the event and revives before consumption. Successful scenario settlement collects a reference to an earned claim in the same transaction. Reopening and replaying the settlement cannot grant it again.

For an additional private comparison run the following in the plugin directory.

```text
python -B Tools/narrative_rift.py <catalog> <scratch>/Routes.json
```

Pass `-ESGQuestRouteFixture=<scratch>/Routes.json` to the isolated host. Keep this disposable JSON outside both the plugin and the game. The generator loads trusted SQL scripts in memory and computes a reference from the normal rank-zero challenge candidates. It checks the current one-slot, one-card, unit-weight assumptions. Each location has a synthetic well-spaced layout and a crowded layout forcing all eight attempts. The native test independently rebuilds 64 seeds per layout before and after a database reopen. Site assignments and stop progress are transient. The durable input to the quest is the completion event.

The private tracker comparison projects two open objectives sharing a board destination and all authored quiet-until-done steps. It opens separate local and host databases, switches the same viewer and run name between them, and checks marker merging, privacy, old-generation refusal, a silent baseline and return to the personal tracker. [Live service recovery](Dialogue.md#live-service-recovery) tests the corresponding loopback switch with a synthetic tracker and an in-memory local slot. The comparisons exclude tutorial planning, actual level geometry, map loading, and the game's own save or replica implementation.

## Process interruption

After building the isolated [test host](../Tests/PrepareHost.ps1) with Quests enabled, run the following from the plugin directory. Use a new output directory for each attempt.

```powershell
python -B Tests/ESGQuestCut.py "$Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "$HostPath/ESQLProbe.uproject" "$Results/QuestCut"
```

The [driver](../Tests/ESGQuestCut.py) starts an unattended process with its own saved directory. It waits for all 1,000 histories to commit decisions and collection attempts with the database open. It then stops only that child process. A second Unreal process opens the saved database in existing-only mode and runs the same seed against a new reference database. It compares 2,000 original receipt responses, checks that no event fires again and verifies 3,000 persisted runs, their recipients, refusal reasons and balances. Both processes also run the integer model. Inspect `Results.json` and `read/index.json` in the output directory.

This exercises loss of a running host after commit and before a retry. The test makes a single process cut across all cases. Mid-write and power-loss checks belong to the underlying SQL file layer.
