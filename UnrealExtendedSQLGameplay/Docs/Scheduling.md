# Lines and calendars

The Rules scheduler stores each plan and its clock inside the same scope as the gameplay state. The host provides trusted integer time. World ticks are milliseconds. Use a named calendar for turn counts, personal time or trusted elapsed units. Issue advances through the ordinary Rules request path. Every page and each action it runs share a single commit.

## Delayed actions and authority

The host resolves an intent to a trusted plan. A job scheduled by that plan records its issuer and the fact that it came from a resolved intent. A later wake, hurry, collection or cancellation uses the stricter of the saved and current restrictions. In particular a host wake cannot turn guest work into a permission grant. The schedule response and the ready event omit the saved plan and this internal flag. The host still chooses which jobs, views and operations each guest may request.

The [authority regression](../Source/ExtendedSQLRules/Private/ESGSchedulerAuthorityTests.cpp) covers both scheduling names and reopens. Jobs written by an earlier version have no origin flag and keep their existing host behavior. If a project previously let a guest schedule work, review or migrate those outstanding jobs before enabling automatic wakes.

## Queue two jobs and hold a third

```json
{"do":[
  {"do":"rule_schedule","job":"first","line":"forge","lanes":2,"capacity":3,"duration":10,"actions":[{"do":"rule_change","key":"output","amount":1}]},
  {"do":"rule_schedule","job":"second","line":"forge","duration":10,"actions":[{"do":"rule_change","key":"output","amount":1}]},
  {"do":"rule_schedule","job":"third","line":"forge","duration":5,"actions":[{"do":"rule_change","key":"output","amount":1}]}
]}
```

Start at world time 0, send `{"do":"rule_pause","line":"forge"}` at 4 and `{"do":"rule_resume","line":"forge"}` at 7. At 18 send `{"do":"rule_wake","limit":1}`. Repeat with a new request number while `more` is true. The first two jobs finish at 13 in admission order. The last starts at 13 and finishes at 18. A retry with the original request ID reads its receipt. `rule_line` takes a line, job or calendar clock for inspection.

* `rule_later` also schedules work. Supply duration or absolute due. An explicit line defaults to one lane. The implicit line admits parallel deadlines. Use a consistent line clock, line_generation, lane count and capacity. Count running, paused, waiting and ready jobs against capacity. Reuse a job ID only with a higher generation.
* Optional reserve actions commit at admission. Completion actions run as the pinned issuer at the logical due time. A job with multiple units needs a positive interval between occurrences. The job keeps its lane until the final unit. The event `job_finished` carries the job ID, generation, unit ordinal and due boundary.
* A false or unknown `ready_when` condition retains work. Set retry_after and retries for up to 32 scheduled retries. After the final check, a ready job frees its lane. Set claim to true to move blocked work outside line capacity. Recheck with `rule_collect` under the original issuer and generation. A failed action rolls back the page. Never retry uncertain external work without reconciling its delivery key.
* `rule_cancel` and `rule_hurry` take a job, generation and optional expected completed count. Cancellation runs the stored if_cancelled actions once. Price the remaining refund in the provider. A hurry takes a positive amount of time off a running job and settles optional price actions atomically. Controls settle due work first. A drain_first refusal requires a wake page before retry. A completion on the cancellation boundary wins.
* Within a clock, order by due time, ascending priority, line ID and enqueue sequence. The scheduler accepts up to 1,024 active jobs per scope and 32 completions or rollovers per page. It scans a bounded set of records. Controls from inside reservation or completion actions are refused to prevent recursion.

## Advance one calendar

```json
{"do":"rule_calendar","clock":"turns","to":0,"period":10}
```

Schedule work against `turns`, then submit `{"do":"rule_calendar","clock":"turns","revision":1,"to":15,"limit":4}`. Each advance checks the previous revision. Include from for an explicit cursor guard. When more is true, retain the exact target and use the returned revision. Jobs at a day boundary settle before day_started. A named clock's unit is project-defined.

For trusted elapsed time, start with sample and an optional cap instead of to. The first sample establishes the watermark. A backwards sample never lowers it. Excess over cap is recorded as waived and earns nothing. Each advance keeps the cursor, pending target, day number and watermark in the managed snapshot.

The [scheduler tests](../Source/ExtendedSQLRules/Private/ESGSchedulerTests.cpp) exercise equal deadlines, serialized restart, one-job pages, protected claims, failed speed-ups, retries and a capped offline clock.

## A two-lane furnace

The [durable furnace fixture](../Source/ExtendedSQLRules/Private/ESGFurnaceTests.cpp) enables Items and Rules. It admits two jobs and queues a third. Each reserves one unit of fuel. Cancelling the queued job returns its fuel. Pausing at 4 ms and resuming at 30 ms moves both completion times to 36 ms. A full bag turns the first completion into a claim and the second finishes normally. After reopening, the owner frees a slot, collects the ingot and replays the successful receipt after another restart.

Use this shape for a claim that can leave the production lane. Define `ingot` and the owner's `bag` first.

```json
{"do":"rule_schedule","job":"smelt","line":"furnace","lanes":2,"capacity":3,
 "duration":10,"claim":true,
 "ready_when":{"ask":"item_room","item":"ingot","to":"bag","at_least":1},
 "actions":[{"do":"item_give","item":"ingot","to":"bag"}]}
```

`item_room` provides an upper bound. The final grant still checks the current bag. Run `rule_wake` with a bounded limit and then submit `{"do":"rule_collect","job":"smelt"}` for a held claim once there is room.
