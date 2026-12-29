# Lines and calendars

The Rules scheduler stores each plan and its clock inside the same scope as the gameplay state. The [scope alarm](HostWork.md) wakes it when work is due. The examples below call `rule_wake` themselves. The host provides trusted integer time. World ticks are milliseconds. Use a named calendar for turn counts, personal time or trusted elapsed units. Issue advances through the ordinary Rules request path. Every page and each action it runs share a single commit.

## Delayed actions and authority

The host resolves an intent to a trusted plan. A job scheduled by that plan records its issuer and the fact that it came from a resolved intent. The steps of a job run as that issuer and with the rights of whoever planned it. What the host has planned runs with the rights of the host, also when a guest wakes, pauses, cancels or collects it. What the plan of a guest puts up keeps the limits of a guest, whoever wakes it. In particular a host wake cannot turn guest work into a permission grant, and an operation that only the host may use is refused as `host_only` when such a job is stored. The price of a hurry belongs to whoever hurries. The schedule response and the ready event omit the saved plan and this internal flag. The host still chooses which jobs, views and operations each guest may request.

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
* A false, unknown or broken `ready_when` condition retains work, and the job keeps the reason. Set retry_after and retries for up to 32 scheduled retries. The next occurrence counts from the planned time and not from the last retry. After the final check, a ready job frees its lane. Set claim to true to move blocked work outside line capacity. Recheck with `rule_collect` under the original issuer and generation. A refused action undoes only its own job. The job keeps its reason, retries as declared and then waits as `ready` or as a claim. Other jobs of the page go on. Never retry uncertain external work without reconciling its delivery key.
* `rule_cancel` and `rule_hurry` take a job, generation and optional expected completed count. Cancellation runs the stored if_cancelled actions once. Earned work is owed and cannot be cancelled. The host may write it off with `"forfeit":true`. Price the remaining refund in the provider. A hurry takes a positive amount of time off a running job and settles optional price actions atomically. Controls settle due work first. A drain_first refusal requires a wake page before retry. A completion on the cancellation boundary wins.
* Within a clock, order by due time, ascending priority, line ID and enqueue sequence. The scheduler accepts up to 1,024 active jobs per scope and 32 completions or rollovers per page. It scans a bounded set of records. The actions of a job may schedule new jobs. Pausing, cancelling and hurrying from inside a job are refused to prevent recursion. A trigger and the release of an offer may do all three. No plan that a wake runs can wake again.
* A job draws its [chances](Rules.md#ask-more-than-one-thing) by its name, its place in the queue and its unit. So the same unit draws the same, whichever wake delivers it and after every retry, and a job that comes again under its name later draws anew.
* An effect inside a job settles the effects of the scope first that are due before it. If they do not fit into the page, the job is left as it is and the answer of the wake names `alarm_first` as its `reason`. Wake the effects, then the jobs again. The scope alarm does both in turn. `more` is false when a page could do nothing for this reason.
* A line keeps the lanes and the capacity that a job has named, also when it is empty. `rule_line_close` removes an empty line, for example with the furnace that it stood for.

## Days of the world

A world has one clock of days without any setup: a day of 24 hours that begins with the world time 0. The host gives it another length, moves it on or stops it.

```json
{"do":"rule_day_set","length":1440000,"day":3,"hour":18.5}
```

* A day of 24 minutes passes now, and it is half past six in the evening of the third day. `add` moves on by whole days, for example after everybody has slept. `"stands":true` stops the clock, and `false` lets it go on.
* Day time never runs backwards. An earlier day or hour is refused as `day_is_over`.
* `rule_day` and `rule_hour` answer in conditions and with `day`, `hour` and `minute` for a screen: `{"ask":"rule_hour","at_least":22}`. The event is `day_changed`. A quest counts these days with `"clock":"world"`, and the people of [Simulation](Simulation.md) live by them.
* A job with `hour` comes every day at this hour. Its next day is part of the job, so it follows when the days are moved or get another length.

```json
{"do":"rule_schedule","job":"dues","hour":6,"units":1000000,"catch_up":3,"if_refused":"skip",
 "actions":[{"do":"rule_change","key":"coins","amount":-2}]}
```

## Late and missed occurrences

A repeating job that was asleep for a while catches up. `missed` decides how: `replay` (default) settles every occurrence in order, `latest` settles only the last one, `skip` settles none of them and goes on with the next future one. `catch_up` instead of `missed` is the number of missed ones that are made up for. A job with `hour` counts missed days, also when the host has moved them on at once. With `"if_refused":"skip"` an occurrence that is refused, after its `retries` if it has any, passes and is reported as `job_skipped` with its reason, and the next one comes as planned. Otherwise the job keeps it. Catching up concerns occurrences that a wake finds together. A single one that is merely late is always settled. Skipped occurrences are reported as `job_skipped`. The interval counts from the planned time, also after a retry. With `"anchor":"completion"` it counts from the moment when the last occurrence was settled.

A job settles at its own time, not at the time of the wake: effects that it starts and events that it causes carry the due time. All work of a named calendar runs at the present world time. Its events carry `clock` and `tick` beside `at`.

## Advance one calendar

```json
{"do":"rule_calendar","clock":"turns","to":0,"period":10}
```

Schedule work against `turns`, then submit `{"do":"rule_calendar","clock":"turns","revision":1,"to":15,"limit":4}`. Each advance checks the previous revision. Include from for an explicit cursor guard. When more is true, retain the exact target and use the returned revision. Jobs at a day boundary settle before day_started. A named clock's unit is project-defined.

For trusted elapsed time, start with sample and an optional cap instead of to. The first sample establishes the watermark. A backwards sample never lowers it. Excess over cap is recorded as waived and earns nothing. Without a cap everything counts. Each advance keeps the cursor, pending target, day number and watermark in the managed snapshot.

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
