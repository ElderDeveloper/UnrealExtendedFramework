# Simulation

Enable `simulation`. It runs people, vehicles, machines and whole towns as records: who does what until when, who may use a place, who takes part in a scene, what a machine has made and what happened while nobody watched. It needs Rules and nothing else. No actor has to exist, and a player who arrives later sees the same world.

All examples are plans of the host. IDs are lower case, times are world milliseconds. Every operation is also a typed Blueprint node and a C++ struct, see [Typed steps](TypedSteps.md).

## Let it run by itself

Watch the scope with the [scope alarm](HostWork.md). It sleeps until something is due, settles it and goes to sleep again:

```json
{"do":"simulation_tick","limit":32}
```

One call takes the earliest pieces of work, at most `limit`, in the order of their own times: places that were closed, leases and offers that ran out, scene deadlines, tickets that can be served, needs, jobs, arrivals, happenings, scene steps, decisions of people. Each piece is settled at the time when it was due, not when the call came. So 15 and 120 updates a second give the same world, the same events and the same draws. The answer has `count`, `more`, the next due time in `value` and the age of the oldest work in `overdue`.

A piece of work that is refused concerns only itself. It is undone, its record keeps the reason in `stalled`, and it is tried again after 1, 2, 4 seconds and so on. After eight times it is `held` for you. The event `simulation_stalled` reports each step.

Sometimes a step cannot run yet because another feature has due work of its own, for example hundreds of effects that end at the same moment. That is no refusal. The page ends in front of this piece, and the answer says `more`. The alarm settles the other feature first and comes back. A host that calls by hand runs `effect_advance` in between. If the way stays blocked, everybody else goes on, and this piece asks again after pauses that grow up to a minute. `stalled` then says `alarm_first`, and no try is counted.

```json
{"do":"simulation_pending","kind":"ticket","limit":32}
{"do":"simulation_resolve","kind":"scene","id":"departure_12","action":"drop"}
```

* `simulation_pending` counts all open records and lists everything that is stalled. With `kind` it also lists the records of that kind, page by page with `after`. A host that was restarted finds its open work this way.
* `simulation_resolve` tries a stalled record again at once (`retry`) or ends it without its steps (`drop`). Kinds are `agent`, `ticket`, `place`, `job`, `scene`, `production`, `happening`, `interval` and `steps`. A place or a tray in good order is not dropped but removed with its own operation.
* Chance belongs to the thing: a job, a ticket, a day, a choice. Being refused and tried again draws nothing new, and things that are settled in one call have different luck.
* Steps that follow from something that already happened, such as the fallback of an expired ticket, cannot undo it. If they are refused, they stay owed under the kind `steps`.
* `{"do":"simulation_settings","overload":5000}` protects a world that cannot keep up. While work is more than 5 seconds late, no new schedule, census worker or happening starts. The ones that are here go on.

An update costs what is due, not how many people stand around. On the development machine 32 residents with ten decisions a second took about 0.3 ms per update. With 300 residents, a thousand people in front of a closed gate and 300 open offers it was about 1 ms, and up to 10 ms while the gate let hundreds in at the same tick. A smaller `limit` spreads such a crowd over more updates.

Records that have ended leave the live rows at once. `simulation_read` still knows the newest 512 of them, and their IDs are not free yet. Removed places count for themselves, 512 of them stay as well. A repeated operation of a tray and a repeated interval get their first answer. Everything else that is over refuses, for example with `stale_lease` or `stale_offer`. Only a place that was given back may be given back again. `rule_prune` removes ended records earlier by date. An ended job that an open offer still needs stays.

## People

```json
{"do":[
  {"do":"simulation_register","agent":"ann","role":"porter","skill":4,"home":"station","seed":17},
  {"do":"simulation_schedule","agent":"ann","duration":60000,
   "shifts":[{"duty":"serve","post":"desk","from":28800000,"until":61200000,"every":86400000,"priority":2}],
   "step_ids":["chores","break"],
   "routine":[{"sweep":{"weight":2},"restock":{"weight":3}},{"lunch":{"chance":500000}}]}
]}
```

An agent has a `generation`, which a new person of the same name must raise, and a `token`, which changes with every decision. Name them in a command to refuse it when the agent has moved on. Without a `seed` the draws of an agent cannot be foreseen. `simulation_agent` changes `role`, `skill`, `home`, `hired`, `order` or `position`. With `"retire":true` the person leaves and gives everything back: post, places, job and role in a scene.

### How a decision is made

Whenever an agent is due, it looks at its sources in order. The first one with a possible choice decides.

| Source | Choice |
| --- | --- |
| `shift` | The running shift with the highest `priority`, the lowest duty ID at a tie. |
| `duty` | The assigned `duty` of the schedule. |
| `jobs` | The best open offer on the job board. Only if `order` names it. |
| `routine` | The next step whose weighted draw and `chance` (in millionths) succeed. |

`"order":["shift","jobs","routine"]` on the schedule or the agent changes it. A choice is out when its `post` is taken, its hours are over, its `when` does not hold or nobody can answer it. If nothing is left, the agent is `waiting` until the next decision. The end or beginning of a shift always ends a decision. A shift with `every` returns in the same rhythm, here at the same hours of each day.

```json
{"do":"simulation_explain","agent":"ann"}
```

tells the source, the choice, its score or draw, and the strongest alternative with the reason why it lost: `post_taken`, `closed`, `blocked`, `unknown`, `not_drawn`, `lower_priority` and so on.

* A decision lasts as long as the choice says with `duration`, then its activity, then the schedule.
* `simulation_assign_duty` gives one direct order: `{"do":"simulation_assign_duty","agent":"ann","duty":"greet","duration":5000}`. It looks only at the choices that it brings, not at the `order` of the agent. It ends the schedule, unless you add `"keep_schedule":true`. Without a schedule the agent is `idle` when the order is over. `"interrupt":true` ends a duty before its time.
* A post belongs to one agent until the duty ends, not until the next one begins.
* `"missed":"latest"` on a schedule skips the hours that nobody watched and makes only the last decision, after everybody else has lived through them. `replay`, the default, makes all of them.
* An agent decides once at a tick. Whoever goes on waiting is not reported again.
* `"until"` ends the schedule. The agent is `idle` after it.
* Weights are drawn over the sorted IDs. The draw depends on scope, agent, generation, seed, number of the decision and step ID, on nothing else. Name your steps with `step_ids`, then a step keeps its draws when you move it.

### Live by the hours of the day

```json
{"do":[
  {"do":"simulation_define","kind":"activity","id":"forge","spec":{"hours":[6,21],"room":1,"at":{"x":10,"y":4}}},
  {"do":"simulation_define","kind":"activity","id":"inn","spec":{"hours":[11,23.5],"room":3,"at":{"x":2,"y":12}}},
  {"do":"simulation_schedule","agent":"ellis","minutes":30,"pace":0.55,
   "shifts":[{"duty":"forge","hours":[7,12]},{"duty":"forge","hours":[13,17.5]}],
   "step_ids":["free"],"routine":[{"inn":{"weight":3,"minutes":60,"again":false},"walk":{"minutes":45}}]}
]}
```

* `hours` are hours of the [day of the world](Scheduling.md#days-of-the-world), every day. `[22,6]` goes over midnight. A shift has them instead of `from`, `until` and `every`, and an activity or an alternative of a routine is only possible in its hours. `minutes` instead of `duration` are minutes of that day. When the host moves the days, everybody who lives by them decides again.
* `room` counts who does an activity, and `post_taken` is the answer when it is full.
* `pace` is how many minutes of the day one step between two places takes, measured from `at` to `at`. Whoever has to walk sets out so early that the shift begins on time, and the time of an activity counts from the arrival. The row of the agent says `at_duty` and `arrives`. Nobody walks to a place where less than a quarter of the time would be left (`no_time`).
* `"again":false` passes over what somebody has just done (`just_done`), unless it is all there is.
* `wage` is a number for your game. Nothing here pays it.

### Whom a condition is about

A description serves many people. So conditions and steps can name whoever they are about:

```json
{"do":"simulation_define","kind":"shift","id":"nap","spec":{"duty":"sleep","priority":5,
 "when":{"ask":"simulation_need_value","agent":"@agent","need":"tired","at_least":60}}}
```

| In | Names |
| --- | --- |
| `when` of a shift, a routine or a `pool` | `@agent` |
| `ready_when`, `actions` and `compensate` of an offer | `@agent`, `@job` |
| `grant_when` and `fallback` of a ticket, `claim` and `unclaim` of a place | `@ticket`, `@holder`, `@resource` |
| `arrive_when`, `actions` and `fallback` of a journey with `auto` | `@agent`, `@ticket` |
| `when` of a described role | `@person`, `@role`, `@scene` |
| Conditions and steps of a scene | Every role, for example `@driver`, and `@scene` |
| `start_when` of a happening and `when` of its scenes | `@happening`, `@key` |
| `actions` of a tray or an account | `@recipient`, `@unit`, `@amount`, for a tray also `@resource` |

If `bind` of the same plan has a name of its own with that word, write `@sim.agent`. It means the same.

Steps and conditions belong to whoever brought them. A step without `owner` acts on the issuer of the offer, ticket, journey, scene or happening, also when the alarm runs it much later or the answer of a guest sets it off. Write `"owner":"@agent"` to pay the worker. The steps of a tray or an account act on the recipient.

### Wake somebody when something changes

```json
{"do":"simulation_schedule","agent":"guard","duration":60000,"duty":"watch",
 "shifts":[{"duty":"alarm","priority":9,"when":{"ask":"rule_read","key":"fire","is":1}}],
 "wake_on":[{"event":"fact_changed","filter":{"key":"fire"},"interrupt":true}]}
```

Any event can wake an agent: a fact, a finished job (`simulation_job_resolved`), a changed place (`simulation_place_changed`), a new offer (`simulation_job_offered`), the activity of somebody else. A waiting agent decides at once, a busy one at its own time unless the entry says `interrupt`. Several events before a decision are one wake, and `simulation_explain` lists them as `causes`. The [event triggers](Triggers.md) of Rules do the listening, up to 32 for one schedule. `simulation_wake` does the same by hand.

### Needs

```json
{"do":"simulation_need","agent":"ann","need":"tired","value":0,"max":100,"rate":1,"per":60000,"high":90,"low":10,"interrupt":true}
```

The need grows by 1 a minute. Nothing is written until it reaches `high` or `low`: then `simulation_need_reached` is reported and the agent decides again. An activity can give its own rate, see [definitions](#describe-once-use-often). The value is exact at every time, however often somebody asks `simulation_need_value`. `add` changes it, `visible` shows it to members of the audience.

### One person, one thing

An agent is in one scene, one job, on one journey or at one post at a time. The schedule sleeps meanwhile and goes on when the agent is free. A command that would break this is refused with `agent_committed`, and casting passes over busy people. A scene in another `lane`, such as `"lane":"voice"` for a talk over the radio, or with `"overlap":true` can run beside the work. It leaves duty, post, job and body of its people alone.

An agent that is only `waiting` counts as free for a job, a journey or a scene.

### Fill a role

```json
{"do":"simulation_census","role":"porter","target":3,
 "pool":{"pilot":{},"visitor":{"skill":4,"preference":2,"when":{"ask":"rule_read","key":"gate","is":1}}}}
```

People who are here count first, hired ones once. Missing places are filled by `preference`, then by ID, at most 64 in one call. Whoever was looked at and not taken appears in `rejected` with a reason. If `more` is true, call again with `"after"` and the ID in `next`.

When the target falls, people without any commitment leave in reverse ID order. Somebody who follows a schedule finishes the present activity first. `leaving` counts them, and they no longer belong to `count`. If the target rises again before that, they stay. Hired people, and everybody with a job, a place, a scene or a direct order, are `pinned`.

`{"do":"simulation_leave","member":"ada"}` is for a player who leaves the world: places, groups and roles are free again. The own trays and accounts stay. After a restart of the host the places of all players are still theirs. Call it for whoever does not come back.

## Jobs

```json
{"do":[
  {"do":"simulation_offer","job":"crates","duty":"load","role":"porter","skill":3,"duration":90000,"priority":2,"units":3,"within":3600000,
   "ready_when":{"ask":"rule_read","key":"ship_in_port","is":1},
   "actions":[{"do":"rule_change","owner":"@agent","key":"wages","amount":5}],
   "compensate":[{"do":"rule_change","key":"reputation","amount":-1,"min":-100}]},
  {"do":"simulation_assign_job","agent":"ann","offers":{"crates":{"revision":1,"reachable":true,"cost":12}}}
]}
```

The best offer wins: `priority` times a million minus the `cost` of the way. Role, skill, deadline, needed jobs, post and `ready_when` have to fit. The answer names the job, the score and the strongest rejected offer. An offer that has gone meanwhile concerns only itself. If no offer is left, the call is refused with the reason of the best one, such as `stale_offer` or `dependency`. Somebody with a schedule can take a job too, as soon as the present activity is over.

* With `units` several people can take the offer. Each gets a job of its own, `crates_1` and so on, or the next number if another job has that name. The offer is `completed` when all of them are. If the deadline comes before that, it is `expired`, and `compensate` runs once for the openings that nobody took. A part that fails runs its own.
* `ready_when` decides who may begin. A job that has begun is finished, whatever changes meanwhile.
* `simulation_work` ends a job: `complete` with `"verified":true` once the time is over, `cancel`, or `abandon` to put the rest back on the board. `pause` and `resume` need `interruptible`. A more urgent job may interrupt a running one with `"safe":true`.
* With `"auto":true` a job completes by itself when its time is over.
* The work counts from its due time, not from the call that reports it. A job that you assign in the same update as the end of the one before begins at that end. So a slow frame costs nobody working time.
* An offer that nobody took ends at its deadline as `expired`. A cancelled or expired job runs `compensate` once. What needed it through `requires` ends too, unless it says `"on_blocked":"wait"` or `"ignore"`.
* In `ready_when`, `actions` and `compensate` the texts `@agent` and `@job` stand for the worker and the job. If nobody ever took the job, steps with `@agent` are left out.

## Places and queues

```json
{"do":[
  {"do":"simulation_resource","resource":"platform_a","capacity":1},
  {"do":"simulation_ticket","ticket":"train_12","holder":"train","costs":{"platform_a":1},"wait":600000,"ttl":300000,"priority":5,
   "fallback":[{"do":"rule_emit","event":"train_waits_outside"}]}
]}
```

Players and agents stand in the same line. The queue serves itself when room becomes free. With `"admission":"host"` it waits for you to call `simulation_advance`, where `"eligible":{"train_12":false}` passes over a ticket this time.

* Priority grows by one for each second of waiting, up to 100. Then the older ticket wins. A large request can be overtaken three times. After that smaller ones wait for it, as long as it would fit into the place at all. It keeps the room in all of its places, and the ones behind it are served from the tick at which it has its own, however late somebody looks.
* A granted ticket has a `fence` and holds its place until `until`. `simulation_lease` then takes `arrive`, `renew` or `release` with ticket, holder and fence. At the last tick the end of the lease wins.
* All places of a ticket are granted together or not at all, with everybody in `members`. While one of them is busy, the ticket keeps its rank and lets others pass. The holder walks there for the group.
* `grant_when` is asked at the front of the line. A ticket that does not pass keeps its rank and is tried again.
* `fallback` runs once when a ticket ends and nobody has entered the place with it. If a guest brought the ticket, its steps keep the rights of a guest. A step that only the host may run is refused with `host_only` right away.
* `generations` of the places makes sure that a ticket is meant for this platform and not for one that replaced it.

### Close, shrink or replace a place

```json
{"do":"simulation_resource","resource":"platform_a","capacity":0,"redirect":"platform_b"}
```

The new numbers count at once, so no old handle works any more. Telling everybody may take several pages. Until then the answer says `more`, and the place serves nobody.

* Whoever waits keeps waiting and is served when the place opens again. With `redirect` they move to another place and keep their rank there. A new lease begins when it is granted, with its full time.
* Holders lose their place, the newest reservations first. `"holders":"drain"` lets them finish, but not renew. `"requeue"` puts them back into the line at their old rank.
* A new `generation` replaces the place. Tickets for the old one end.
* `"remove":true` takes the place away for good. Everybody loses it or moves with `redirect`, then its record leaves. A later place of this name counts its generations on.
* `"geometry":"unknown"` says that nobody has seen the place, for example because its level is not loaded. Nobody is let in until you say `"known"`. Whoever is inside stays until the lease ends.

### Share a place with another system

One system owns the capacity. If Simulation does, `claim` steps run in the same commit as a grant and `unclaim` steps when it ends, for example to take the seat of World Interactions. If they are refused, the ticket is not granted. If somebody else does, name a [provider](#native-providers) in `capacity_by`. It says how many units are left. With `"confirm":true` a holder may only arrive after the other side has confirmed the hold: `{"do":"simulation_lease","ticket":"seat","holder":"dan","fence":7,"action":"confirm","claim":"house_7"}`.

## Journeys

```json
{"do":"simulation_travel","agent":"train","ticket":"train_12","route_revision":1,"duration":60000,
 "origin":{"x":0,"y":0,"z":0},"goal":{"x":600,"y":0,"z":0},"complete":true,"verified":true,"auto":true,
 "arrive_when":{"ask":"rule_read","key":"signal_green","is":1},
 "actions":[{"do":"rule_change","key":"arrivals","amount":1}]}
```

The traveller holds a granted ticket for the goal. The position follows from the time, with or without a body. Report a changed path with a higher `route_revision`, or change the ticket: the journey goes on from the present point.

* With `auto` the arrival settles itself. It enters the place only if the gate is open, the place is the same and the lease still holds. Otherwise the traveller waits at the goal and `fallback` runs.
* Without `auto` call `simulation_arrive` with fresh evidence and the `generations` of the places.
* `"partial":true` accepts a path that does not reach the goal. Its end is no arrival.
* A closed place or an ended lease stops the traveller where it is.
* Whoever sets out for another place leaves the last one. Its lease ends.

Coordinates are whole numbers up to ten million in both directions. The host checks the path.

## Scenes

```json
{"do":"simulation_scene","scene":"departure_12","within":60000,
 "roles":{"driver":{"ada":true,"zoe":true},"dispatcher":{"eve":true}},
 "on_done":[{"do":"rule_change","key":"departures","amount":1}]}
```

Everybody gets one role, or nobody is taken. A cast is found whenever there is one, up to 16 roles with 64 candidates each. Refusals say `no_cast`, `too_many_candidates` or `invalid_candidate`. `cast` describes people instead of naming them: `"cast":{"driver":{"role":"freight","skill":3}}`. A described role may have a `when` about `@person`. It is asked only about whoever would get the role, at most 32 times for one cast.

Without a program a scene is one question. Each role answers with `simulation_signal`, and `quorum` answers are enough. `"interrupt":true` takes a role out, `replacement` with `"eligible":true` puts somebody else in. `"resume":true` with `"eligible":true` brings it back. The other answers stay valid. The scene ends once: `answered`, `timeout` at its deadline or `cancelled`. `on_done`, `on_timeout` and `on_cancel` run once with it. In them `@driver` stands for the person in that role.

Places that you reserve in `reserve` belong to the scene. If one is lost, the scene is cancelled. `on_lost` can also be `ignore` or `interrupt`.

### Programs

```json
{"do":"simulation_scene","scene":"five_past","within":300000,"roles":{"driver":{"ada":true},"dispatcher":{"eve":true}},"program":[
  {"step":"cue","cue":"bell","for":2000},
  {"step":"parallel","branches":[
    [{"step":"travel","role":"driver","origin":{"x":0,"y":0,"z":0},"goal":{"x":100,"y":0,"z":0},"duration":20000,"costs":{"cab":1},"wait":60000,"ttl":90000}],
    [{"step":"line","role":"dispatcher","line":"all_aboard","for":3000},
     {"step":"signal","wait":"ready","roles":["dispatcher"],"within":30000,"late":[{"step":"cue","cue":"hurry"}]}]]},
  {"step":"choose","when":{"ask":"rule_read","key":"freight","is":1},
   "then":[{"step":"work","role":"driver","duty":"load","for":15000}],"else":[{"step":"wait","for":2000}]}]}
```

| Step | What it does |
| --- | --- |
| `cue`, `line` | Reports `simulation_scene_cue` and waits for `for`. With a `when` that does not hold it is left out. |
| `wait` | Waits. |
| `act` | Runs `actions`. |
| `work` | Gives a member a duty for a time, at a `post` if named. |
| `travel` | Takes a ticket for `costs` and walks to `goal`. The member is an agent. It begins at `origin` or, without one, at its stored position. |
| `signal` | Waits for the answers of `roles`, or for `quorum` of them. Questions of two branches need different names. |
| `parallel` | Runs all `branches`. Goes on when all are done, or `need` of them. |
| `choose` | Goes on with `then` or `else`. |

A `signal` or `travel` that comes too late runs `late`. Without it the scene ends. A step of an interrupted role stops and keeps the time that is left. Whoever comes back or takes over goes on with it, at the same post. A journey begins again where the traveller stands. The stops of all journeys are free when the scene ends. A program has up to 64 steps in four levels. A step that is refused stops only this scene and is tried again. A role that has a step and nobody in the cast is refused as `unknown_role`.

### Happenings

A happening starts scenes by itself, at an event or in a rhythm:

```json
{"do":[
  {"do":"simulation_define","kind":"scene","id":"chase","spec":{"program":[{"step":"line","role":"guard","line":"stop_thief","for":4000}]}},
  {"do":"simulation_define","kind":"happening","id":"theft","spec":{"event":"shop_robbed","per":"shop","cooldown":600000,"concurrency":2,
    "cast":{"guard":{"role":"guard"},"thief":{"person":"@event.actor"}},"scenes":{"chase":{"weight":1}}}},
  {"do":"simulation_happening","happening":"theft"}
]}
```

`per` names the field of the event that keeps occasions apart, here each shop has its own rest. `scenes` draws one by weight, `chain` plays several after each other with the same people. A rhythm has `every`, `from` and `until`. Market days that nobody lived through are left out, except the latest. `"missed":"replay"` plays all of them. Starting it again or giving it a new version forgets none, as long as the rhythm is the same. `within` limits its scenes. Without it their own `within` counts, or else ten minutes. `chance` and `start_when` decide about each occasion. One that does not take place is reported as `simulation_happening_skipped` with its reason.

## Time that nobody watched

`simulation_interval` settles a stretch of time once: work, sales, wages and debt.

```json
{"do":"simulation_interval","interval":"shift_7","from":1000,"to":9000,"overdue":30,"timeline":[
  {"to":5000,"denominator":3000,"day":1,"gross":100,"due":50},
  {"to":9000,"rate":2,"denominator":3000,"day":2,"gross":5,"due":12,
   "sale":{"when":{"ask":"rule_read","key":"stock","at_least":1},"gross":80,"fee":8,"actions":[{"do":"rule_change","key":"stock","amount":-1}]}}]}
```

It begins at `from`. The timeline is fixed with the first call, later ones only name the interval and `to`. The milliseconds times `rate`, divided by `denominator`, are the units. What is left over goes on into the next part, so any cut gives the same sum. At each boundary the sale is checked again, the steps run, and money pays debt first. Income stays with its `day`. `simulation_boundary` reports each boundary at its own time, `interval_settled` the end.

If a part has another `denominator`, either nothing may be left over there, or it says `"convert":true` and the rest comes out even: two thirds are four sixths, but no whole number of fifths. Otherwise the first call is refused as `carry_conversion_required`.

* A page ends after `limit` boundaries, or earlier when the plan is full. `more` says so.
* `"continues":"shift_6"` takes the rest, the unit and the debt of the closed interval before.
* `"mode":"pause"` passes time without work. It is counted as `waived`.
* A question of a sale that nobody can answer stops the interval with `unknown`. Plan ahead with `"on_unknown":"no_sale"`, or decide then with `"resolve":{"ordinal":2,"sold":false}`.
* `clock` settles only up to the cursor of a [calendar](Scheduling.md#advance-one-calendar), for example one with a cap on time away.
* `aggregate` names a [provider](#native-providers) that estimates a long span at once, such as customers in a crowd. It has to match the sum of the first 16 steps of `step` milliseconds within `tolerance`. If it does not, only those exact steps count, and the next call goes on from there. `worst_error` keeps the largest difference, `providers` the version that was asked.
* `"mode":"exact"` goes tick by tick. It gives the same result and is meant for tests.

Without a timeline each call brings one span with its own `rate`, `gross`, `due` and `actions`, and each of them reports `interval_settled`. `"close":true` ends such an interval.

## Machines and trays

```json
{"do":[
  {"do":"simulation_production","resource":"tray","action":"open","unit":"part","owner":"ada","room":500},
  {"do":"simulation_production","resource":"tray","action":"append","producer":"press","number":1,"amount":3},
  {"do":"simulation_production","resource":"tray","action":"append","operation":"gift","amount":2}
]}
```

A tray has a `balance` up to the `applied` sequence and accepted changes after it, `pending`. Its owner takes from the balance:

```json
{"do":"simulation_production","resource":"tray","action":"withdraw","operation":"order_7","applied":0,"through":2,"amount":4,"recipient":"ada",
 "actions":[{"do":"rule_change","key":"parts","amount":"@amount"}]}
```

* The operation is done once. Sent again, also under another request, it gives the first answer and its `actions` do not run again. If they are refused, for example because a bag is full, the tray keeps its units. Trying again under another `operation` draws no other chance.
* Without `actions` say with `"space":true` that the units may leave. They wait on the account of the recipient, who takes them with `{"do":"simulation_credit","unit":"part","expect":4,"actions":[...]}`. `expect` makes a repeated call harmless.
* A producer that numbers its parts from 1 needs no `operation`. A repeated number adds nothing, a gap is refused. Use it for machines that run all day.
* A tray remembers its last 256 operations, or `keep`. Send `revision` with everything that a client may repeat much later: from beyond the memory it is refused with `expired_operation`.
* `hold` keeps units for an order for `ttl` milliseconds, `release` lets them go. `flush` takes pending changes into the balance. With `"fold":true` the tray does that itself when 256 are waiting.
* To remove the machine, `close` it and then `pickup` everything. `@amount` is the number of units. Until the pickup succeeds they stay where they are. The next machine of that name needs a higher `generation` and may belong to somebody else.
* Nobody else may take from a tray that has an owner. When the owner has left for good, the host sends `close` and `pickup` in their name, with another `recipient`.

### A machine that works by itself

```json
{"do":[
  {"do":"simulation_define","kind":"line","id":"press","spec":{"unit":"bar","every":10800000,"room":40}},
  {"do":"simulation_production","resource":"press","action":"open","use":"press"}
]}
```

A tray with `use` fills itself, one unit every `every` milliseconds of a day of 24 hours. So here it is one every three hours of the [day of the world](Scheduling.md#days-of-the-world), however long that day is, and moving the day on counts too. Nothing runs meanwhile: whoever looks at the tray or takes from it counts what was made since the last time. A full tray stops the machine, and the next unit begins when there is room. The answer has `next`, when the next unit is ready, and `every`. A newer version of the line is adopted when the world opens.

## Describe once, use often

```json
{"do":[
  {"do":"simulation_define","kind":"activity","id":"mine","spec":{"duration":120000,"needs":{"tired":3}}},
  {"do":"simulation_define","kind":"activity","id":"sleep","spec":{"duration":120000,"needs":{"tired":-6}}},
  {"do":"simulation_define","kind":"routine","id":"miner_day","spec":{"step_ids":["work"],"steps":[{"mine":{}}]}},
  {"do":"simulation_define","kind":"profile","id":"miner","version":1,"spec":{"role":"miner",
    "needs":{"tired":{"max":100,"per":60000,"high":90}},"schedule":{"duration":60000,"routine":"miner_day"}}},
  {"do":"simulation_register","agent":"max","profile":"miner"}
]}
```

| Kind | Fields | Used by |
| --- | --- | --- |
| `activity` | `duration` or `minutes`, `post`, `needs` with a rate each, `room` for how many can be there at once, `hours` in which it is open, and `at` for where it lies | The duty of the same name. |
| `routine`, `shift` | Steps with `step_ids`, or one shift | A schedule, by ID. |
| `profile` | `role`, `skill`, `home`, `hired`, `wage`, `order`, `needs`, `schedule` | `simulation_register` with `profile`. |
| `line` | `unit`, `every`, `room`, `post`, `keep`, `fold` | [A machine that works by itself](#a-machine-that-works-by-itself) |
| `job`, `slot`, `scene` | The fields of the operation | `simulation_offer`, `simulation_resource`, `simulation_scene` with `use`. Fields of the call win. |
| `happening` | See above | `simulation_happening`. |

A definition is checked when it is stored: every field, operation, argument, question, reference and provider in it has to exist, no needed argument may be missing, and `where` in the result names the place of a mistake. As soon as one activity is described, a duty that nobody described is refused as `unknown_activity`. Install all definitions at every start. The same content is no change. Other content needs a higher `version`. With `"retired":true` nobody can begin with a definition any more, and what is bound to it goes on. `"remove":true` takes one away that nobody does and nothing names, and retires it otherwise.

A record keeps the version that it began with. `{"do":"simulation_upgrade","agent":"max"}` moves an agent to the newest one, and opening a saved world does that for everybody: `role`, `skill`, `home`, `hired`, `order`, `needs` and the `schedule`. What you have changed for one person alone stays, and so does a schedule that you gave to somebody yourself. The present activity ends when it would have ended. `rename` on the new profile version maps old duty names to new ones, also for somebody who missed several versions. A routine step keeps its place by its `step_id`. A place takes over a new version of its `slot` when you send `simulation_resource` with `use` again. Without definitions, give `simulation_upgrade` the mapping in `rename`, all `available` duties and the versions, then one agent changes. `{"do":"simulation_upgrade","jobs":true,"rename":{"haul":"carry"}}` does the same for open offers.

### Rename something that people have saved

```json
{"do":"simulation_rename","kind":"duty","from":"haul","to":"carry"}
```

The new ID reaches every row of this feature: schedules, open jobs, places, tickets, scenes, accounts and stored definitions. Then `rule_rename` follows it through the plans, filters and lists of all other features, for example a trigger that offers such a job. Everything happens in one transaction. Kinds are `agent`, `resource` (a place or a machine), `duty`, `post`, `job`, `profile`, `routine`, `shift`, `slot`, `scene` and `happening`, the last ones for definitions. The answer counts the changed records.

* `name_taken` refuses an ID that something else has, also an agent that left lately. If nothing has the old ID, nothing changes, so a host may send the same rename at every start. Install the definitions with their new IDs after it.
* Ended records keep the name that a thing had then. The next draws of a renamed agent are others, because its ID belongs to them.
* Steps of other features name jobs, places, scenes and happenings by `use`. If descriptions of two of these kinds have the same ID, such a step keeps the old one.
* The role of an agent and the part in a scene are both written as `role`. Change the role of an agent with `simulation_agent`.
* Facts, attributes and items that belong to a person under `owner` keep the old name. They are no part of the town.
* To give single agents other duties, use the mapping of `simulation_upgrade` above.

### Native providers

Some answers need code: how much an agent likes a choice (`utility` on a routine alternative or offer), its skill for a job (`skill_by`), the cost of the way (`path`), room in a place that somebody else owns (`capacity_by`) or the yield of a long span (`aggregate`).

```cpp
FESGSimulationProvider Way;
Way.Version = 1;
Way.Answer = [](const FESGContext& Context, const FJsonObject& Question) -> TOptional<int64>
{
    return FindPathCost(ESG::Str(Question, TEXT("agent")), ESG::Str(Question, TEXT("job")));
};
ESG::Simulation::RegisterProvider(TEXT("town_paths"), Way);
```

A provider runs on the game thread inside the plan, only reads and repeats its answer for the same rows. No answer means unknown: the alternative is passed over. `Budget` limits the questions of one decision. A definition that names a missing provider is refused.

## What a player sees

| View | Content |
| --- | --- |
| `simulation_ticket_view` | The own tickets: state, end, fence and places, and how the last eight ended. |
| `simulation_scene_view` | Scenes that the player is cast in: own role, deadline and the questions that wait for an answer. Also the last eight that ended. |
| `simulation_agent_view` (`agent`, `role`, `after`) | Agents that are published to this player: activity, times and position. A `member` gets `origin` and `goal` of a journey instead and knows every point between `start` and `end`. Everybody else gets one point for each second. With `schedule` also the next hours of their shifts. |
| `simulation_credit_view` | The own account, own trays and the last closed intervals. |

Open them on the client as in [What a player sees and may decide](GuestViews.md). They name nobody else, no later step, no condition and no place in the line. A page of agents has 256 entries. If `more` is true, open the next one with `after` and the last ID.

```json
{"do":"simulation_publish","agent":"shopkeeper","revision":0,"everyone":"spectator","schedule":true,"viewers":{"ada":"member"}}
```

replaces the audience of one agent. A place answers `simulation_capacity` for everybody unless it says `"visible":"host"`.

In a plan that the host builds for a guest, tickets and leases need the guest as holder. A guest can answer for the own role in a scene, take from the own tray and account, and read the own ticket and closed intervals. Everything else belongs to the host.

### Move a body

Use one [FESGSimulationCursor](../Source/ExtendedSQLSimulation/Public/ESGSimulationCursor.h) for each viewer and visible agent on the game thread. `Begin` takes scope, viewer, viewer lifetime, agent, generation and access revision and fills in a `simulation_work_state` question. Give the answer to `Accept`. A newer question replaces an older one, and a changed audience clears what was known. `Sample` gives the position at a projected host time. A member interpolates to the goal, a spectator sees the last reported point.

`Attach` a movable local actor and keep the handle for `Place`. The cursor holds it weakly. Destroying the actor changes nothing in the world, and the next one goes on where it was. Call `Reset` when access is lost.

## When a saved world opens

`rule_open` looks at all rows page by page before anybody plays. It counts leases again, frees people from work that no longer exists, ends what has nobody left, brings agents and happenings to the newest definitions and moves rows of earlier releases to their new places. A record that it cannot read stays untouched and appears in the report, such as `simulation/agents/ann damaged_row`. Every operation on it is refused with that reason, nothing else is affected, and `simulation_resolve` with `drop` removes it. Saves of earlier releases open without a step of yours. If you never call `rule_open`, a large one gets up to date bit by bit while it is played, and its places go on lying in two rows as they did before.

Saves and plans of release 0.5 go on. These answers are different now:

* Places admit by themselves, those of old saves too. If your host decides with `simulation_advance` who comes in, give its places `"admission":"host"`.
* Somebody with a schedule can take a job as soon as the present activity is over. Release 0.5 refused that with `agent_committed`.
* An offer that has gone meanwhile concerns only itself, and so does a person in the pool of a census who cannot come. Before, one of them was enough to refuse the whole call.
* Only the newest 512 ended records can be read. Release 0.5 kept all of them until the save was full.
* Values that do not fit are refused where release 0.5 passed over them, for example `"due":null` or a number as a `duty`. The reason names the argument, such as `invalid_argument_due`. Other reasons are more exact too, such as `unknown_agent` in place of `invalid_assignment`.

## Events

| Event | Fields |
| --- | --- |
| `activity_changed` | `agent`, `generation`, `duty`, `post`, `job`, `scene`, `role`, `source`, `logical_at`, `due`, `token` |
| `simulation_job_offered`, `simulation_job_resolved` | `job`, `duty`, `role`, `priority`; the second also `state`, `agent`, `parent` |
| `simulation_ticket_changed` | `ticket`, `holder`, `state`, `resource`, `fence`, `until`, `scene`, `reason` |
| `simulation_place_changed` | `resource`, `generation`, `capacity`, `revision`, `geometry`, `removed` |
| `scene_resolved` | `scene`, `state`, `reason`, `use`, `happening`, `key`, `logical_at`, the number of answers in `accepted`, and everybody in `roster` |
| `simulation_scene_cue` | `scene`, `cue` or `line`, `role`, `member`, `until` |
| `simulation_need_reached` | `agent`, `need`, `edge`, `value` |
| `simulation_happening_skipped` | `happening`, `key`, `reason` |
| `simulation_boundary`, `interval_settled` | `interval`, amounts, `logical_at`; the first also `ordinal`, `day`, `sold` |
| `production_changed` | `resource`, `action`, `operation`, `unit`, `recipient`, `delivered` and the numbers of the tray |
| `simulation_credit_taken` | `recipient`, `unit`, `amount`, `left` |
| `simulation_stalled` | `kind`, `id`, `reason`, `tries`, `retry_at`, `held` |

Each event has an `occurrence`, a name that no other event of this kind ever gets, and the version of its fields in `payload`. Use `roster` with the holder of a trigger to count a scene for everybody who took part.
