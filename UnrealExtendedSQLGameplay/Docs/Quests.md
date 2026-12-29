# Quests · runtime contract 4

A quest is a list of steps that events, conditions and time complete, with rewards for those who did it. Enable `quests` with `rules`. Accepting a quest makes a **run** with a name of its own. The run keeps everything that decides it: its steps, terms, people and rewards. A definition that changes later changes no run by itself. Every operation on this page also has a [typed node](TypedSteps.md) for Blueprint and C++.

* [Deliver three crates](#deliver-three-crates) · [Quests go on by themselves](#quests-go-on-by-themselves) · [Steps](#steps) · [Counting](#counting) · [Conditions and amounts](#conditions-and-amounts) · [Time](#time)
* [Accept a quest](#accept-a-quest) · [People](#people) · [Rewards](#rewards) · [Failure](#failure) · [Definitions and new versions](#definitions-and-new-versions) · [Quests that go along](#quests-that-go-along)
* [What a player sees](#what-a-player-sees) · [What the host can do](#what-the-host-can-do) · [Saves and limits](#saves-and-limits) · [Events](#events) · [Coming from an earlier version](#coming-from-an-earlier-version) · [Tests](#tests)

## Deliver three crates

The host sends these plans one after the other. The world must have an [alarm](HostWork.md#one-call-for-a-running-world).

```json
{"do":"quest_start","run":"order_1","quest_id":"depot_order","owner":"ada",
 "steps":[{"quest_step_id":"crates","event":"delivered","subject":"north","filter":{"intact":true},"counts":"amounts","target":3,"poi":"north_depot"}],
 "rewards":[{"reward_id":"pay","automatic":true,"actions":[{"do":"rule_change","owner":"$recipient","key":"gold","amount":50}]}]}
```

```json
{"do":"rule_emit","event":"delivered","subject":"north","amount":3,"intact":true,"actor":"bo"}
```

That is all. The alarm sees the delivery, ends the quest and pays Ada. Without `automatic` the reward waits until Ada asks for it:

```json
{"do":"quest_claim","run":"order_1","reward_id":"pay"}
```

Use the same request key again after a lost answer, and a new key to try again after a refusal.

## Quests go on by themselves

`quest_settle` does everything that is due: it reads the new events once for all runs, touches only the runs that wait for one of them, settles deadlines, holds and conditions, pays automatic rewards, takes penalties and starts the quests that begin with an event. The alarm calls it. Without an alarm send it yourself after your commits.

```json
{"do":"quest_settle","limit":16}
```

`limit` counts runs and payments, 128 at most. The answer says `more` when something is left. An event that no quest waits for writes nothing.

Every run is settled on its own. If one cannot go on, only this one is put aside. It gets a `held` reason and the event `quest_held`, all others continue, and it never holds back the event log. See [what the host can do](#what-the-host-can-do).

`quest_advance` with `run` does the same for a single run and answers with its state. Use it in tests, or when a dialogue needs the result at once.

| `status` | Meaning |
| --- | --- |
| `active` | It is being played. |
| `ready` | All steps are done and `ends` is `claimed`. It waits for `quest_turn_in`. |
| `done`, `failed`, `retired` | It is over. `reason` says why it failed or was retired, `blocking` names the steps that were missing. |

`revision` rises when something about the run changed, never by looking. Commands take the revision that the player saw and answer `stale_quest` if there is a newer one. `quest_change`, `quest_choose_reward`, `quest_hand_in`, `quest_pause`, `quest_resume`, `quest_recount` and `quest_upgrade` always need it.

## Steps

A step needs an `event`, a `measure`, a `done_when`, or a `duration` with `when_over` `done`.

| Field | Meaning |
| --- | --- |
| `quest_step_id` | The name inside this quest. |
| `event`, `subject`, `filter`, `also` | Which events count, see [counting](#counting). |
| `counts`, `target` | How they count and how much is needed, 1 by default. |
| `needs`, `needs_count` | Steps that come before, and how many of them are enough. |
| `closes` | Steps that end when this one is done. Of two that close each other the player takes one way. |
| `replaces` | This step stands in for another one, see below. |
| `optional` | The quest does not wait for it. Its own rewards count. |
| `priority` | The order in which steps are settled in the same moment, by default their place in the list. |
| `done_when`, `fail_when`, `measure`, `hand_in` | [Conditions and amounts](#conditions-and-amounts). |
| `duration`, `when_over`, `if_missed` | [Time](#time). |
| `rewards` | Rewards for this step alone. |
| `poi`, `fallback_poi`, `show_role` | Where the marker points to. |
| `hidden`, `quiet` | `hidden` is never shown, `quiet` only without a line in the journal. |
| `data` | Anything for your screens, up to 4,096 characters. |

A step opens when the steps before it are done and counts events from then on. `needs_steps` in the quest says how many steps that are not optional are enough. All of them are needed when it is left out.

Two words of the quest change what a lost step means:

| Field | Meaning |
| --- | --- |
| `ends_on_failure` | True ends the quest as failed as soon as any step fails, also an optional one or one of several ways. A step with a replacement that can still be done does not count as failed. |
| `excuses_skipped` | True asks no more for a step that was closed or skipped. What waits for a step that was skipped for its time or its condition opens. What only follows closed steps is not needed either. `needs_steps` stays as it is if you give it. |

A quest that nobody could finish is refused as `impossible_quest` when it is defined or accepted. If the way is lost while it is played, the quest fails with the reason `impossible`.

**Another way.** A step with `replaces` opens when the other step fails or is lost, and everything that needs the other step accepts this one instead. It does not open when the player decided against the other step through `closes`.

```json
{"do":"quest_start","run":"trail","quest_id":"trail","steps":[
 {"quest_step_id":"guide","event":"talked","subject":"ranger","fail_when":{"ask":"rule_read","owner":"ranger","key":"dead","is":1}},
 {"quest_step_id":"map","event":"read_map","replaces":"guide","poi":"library"},
 {"quest_step_id":"mine","event":"entered","subject":"mine","needs":["guide"]}]}
```

## Counting

An event counts for a step when its name, `subject` and every test of `filter` fit. An event of a feature has [a subject and an amount too](Rules.md#what-an-event-is-about): `item_gained` its item and the count. `also` lists other events that count too, each with its own `subject` and `filter`. One event counts once for a step.

```json
{"do":"quest_start","run":"sales","quest_id":"sales","roles":{"seller":"ivo"},"args":{"tier":2},"steps":[
 {"quest_step_id":"rare","event":"item_sold","target":5,"counts":"amounts",
  "filter":{"payload.shop":"west","tier":{"min":"$tier"},"tags":{"has":"rare"},"staff":"$seller","discount":{"absent":true}}}]}
```

| Test | True when |
| --- | --- |
| a value | the field has exactly this value. Upper and lower case differ. |
| `min`, `max` | the number lies in the range |
| `in`, `exclude` | the value is, or is not, in the list |
| `prefix` | the text begins with it |
| `has` | the field is a list with this value |
| `absent` | the field is missing. Next to other tests it also accepts a missing field. |

`payload.shop` reads a field inside an object, up to four parts deep. A missing field fails every other test. `$owner`, `$run`, `$quest`, `$step`, every role and every argument of the run can stand for a value.

| `counts` | What is added |
| --- | --- |
| `events` | 1 for each event (default) |
| `amounts` | the positive amount in `count_key`, by default `amount`. `default_amount` is what an event without one is worth. |
| `sum` | the amount in `count_key`, also a negative one. `floor` is the lowest it can fall to. |
| `different` | 1 for each new value of `count_key`, by default `subject`. An item that gets a new ID meanwhile is still the same one. |
| `in_order` | the next key of `sequence`. `if_wrong` is `restart`, `ignore`, `overlap` or `fail`. |

* Limits: `per_event` for one event, `per_actor` for one person, `per_subject` for one subject or the field in `subject_key`.
* Fractions: `scale` 10 counts tenths. Without a scale a fraction is not counted. `unit` names what is counted for the journal.
* Who: `contributors` is `anyone`, `owner`, `person` or `members_at_event`. `owner` counts what the owner of the run has caused, `person` what has [happened to the owner](Rules.md#what-an-event-is-about), such as a gift from somebody else. Both mean the members of a crew. The last one asks whether the person belonged to this run when the event happened. An event with a `group` counts for the run of this group only, one with a `roster` when a member is on it. For a run without a list of people the flag `member` of the event decides.
* `actor_role` and `subject_role` want the person who plays this role at the time of the event. `run_key` and `attempt_key` name fields that must equal the run and the attempt.
* An event that fits but cannot be used, for example without an amount, is noted on the step: `ignored`, `ignored_reason` and `ignored_seq`.

**One crate for one contract.** Steps with the same `exclusive` name share their evidence. An event counts for one of them only, and an amount is shared out.

```json
{"quest_step_id":"load","event":"crate_loaded","exclusive":"freight","counts":"amounts","target":10}
```

**From when.** `since` lets a step count what happened before it opened.

| `since` | Counts from |
| --- | --- |
| `start` | the opening of the step (default) |
| `run_start` | the opening of the run |
| `admission` | the acceptance, even when the quest began with an older event |
| `cycle` | the event described by `cycle_since` of the quest |
| `{"event":"festival","subject":"autumn","occurrence":"first"}` | an event of the past. `occurrence` is `last` (default), `first` or a number. |
| `always` | the first event of the world |

`marker_missing` means that the event never happened. `history_unavailable` means that the log no longer reaches back so far.

With `always` a step counts from the log while it is complete. Later it goes on from the [totals](Rules.md#count-events-after-the-history-window-moves) of the event if it is a declared one: what the owner has done, the members of the crew, or everybody, as `contributors` says. Totals know the event and its subject. A step with a filter, a limit or a field of its own still needs the log. For what was recorded with `rule_note` name the type instead:

```json
{"quest_step_id":"career","since":"always","target":100,
 "evidence":{"type":"delivery","version":1,"unit":"pieces","measure":"quantity","select":"all"}}
```

`evidence` takes the same fields as [`rule_total`](Rules.md) and counts what the owner earned. In a world where the type was registered later the totals do not reach back to the beginning, and the start is refused as `coverage_unavailable`. Add `"partial":true` to accept that. A total over a filter of your own is an [event trigger](Triggers.md) that adds to a fact, measured by the step.

## Conditions and amounts

`done_when` and `fail_when` hold any [condition](Rules.md) except a chance. They are asked for the owner of the run when a step opens, and again behind every plan that has changed something they ask about: a fact, a bag, the bonus of a ring, an effect, experience, or what somebody brings home from a journey. A count of events with `rule_count` is asked at each of these events. A question whose answer changes without a commit, such as a distance in the level or the clock, is asked once a second. If both come true in the same moment, the failure wins.

`measure` compares a live amount with `target`. It reads a fact by default, or names another question in `ask`, such as `item_count` or `attribute_amount`.

One plan is one moment. What is true at its end counts, also when the next plan changes it again. What was true only between two steps of the same plan does not.

With `hand_in` the step waits until somebody gives the things away. The amount is checked and the actions run in the same plan.

```json
{"do":"quest_start","run":"supply","quest_id":"supply","steps":[
 {"quest_step_id":"ore","measure":{"key":"ore"},"target":5,"partial":true,
  "hand_in":[{"do":"rule_change","key":"ore","amount":"$taken"},{"do":"rule_change","owner":"depot","key":"ore","amount":"$count"}]}]}
```

```json
{"do":"quest_hand_in","run":"supply","quest_step_id":"ore","revision":1,"attempt":1}
```

With `partial` a player can bring a part by sending `count`. `$count` is the number that is handed in now, and `$taken` the same number below zero, for the one who gives it away. A measure and an action without an `owner` mean the person who hands it in, so every member of a crew can bring the own things. `$actor` names this person, and `"owner":"$owner"` means the things of the crew.

A question without an answer, for example about a character who is not loaded, leaves the step open with the reason in `unknown`. That holds for `fail_when` too: as long as nobody knows whether the step has failed, a condition does not complete it. The host finds all of them in `quest_backlog`. `question_loop` means that a condition leads back to itself, for example a quest that can start when it can start.

## Time

`duration` limits an open step in milliseconds. When it is over, the step is done (`when_over` `done`, for holding a position) or missed. A missed step fails, is skipped or starts again, as `if_missed` says. `if_failed` says the same for a step whose `fail_when` has come true. `time_limit` gives the whole quest so many milliseconds from its opening, `deadline` names its last world millisecond.

What happened up to the last millisecond counts, however late the host looks: an event that is written down later, and also a condition that was true at that moment. Before a plan changes something that a condition asks about, everything that was due until then is settled with the world as it was. Only what quests decide about each other is as late as the look: the event of a quest that is done carries the time when the host found out. A limit that has passed already is refused as `deadline_passed`, unless the quest looks at the past with `begins`, `after` or `since`.

**Days.** `clock` and `first_invalid_day` end a quest with a day of a [calendar](Scheduling.md), and `once_per` allows it once in that many days. A skipped night counts. A quest with a calendar that nobody has made is refused as `missing_calendar`, so make the calendar first.

```json
{"do":"quest_start","run":"bread_7","quest_id":"bread","clock":"town","first_invalid_day":8,
 "repeats":"always","once_per":{"clock":"town","days":1},"steps":[{"quest_step_id":"bake","event":"baked","target":10}]}
```

`day_ms` instead of `clock` is a day of fixed length that starts at zero. `"clock":"world"` is the [day of the world](Scheduling.md#days-of-the-world), which needs no calendar. With `"rolling":true` in `once_per` the days are counted from the last run: three days later at the same hour, not at the third midnight. `quest_days` answers how many days ago a `run` began.

**A clock of your own.** A limit can also run on another clock of [Scheduling](Scheduling.md), such as the time inside of a rift. Let a job of that clock report the end, and let an optional step that waits for it close the others:

```json
{"do":"quest_start","run":"dive_3","quest_id":"dive",
 "on_start":[{"do":"rule_later","job":"$run","clock":"rift","duration":500,"actions":[{"do":"rule_emit","event":"air_gone","subject":"$run"}]}],
 "steps":[{"quest_step_id":"pearl","event":"pearl_found"},
  {"quest_step_id":"air","event":"air_gone","subject":"$run","optional":true,"hidden":true,"closes":["pearl"]}]}
```

The same step lets a quest fail as soon as something happens, for example when the alarm is raised.

**Absent players.** The time of a `personal` quest stands still while its owner is away. `quorum` does the same for a crew until enough members are there, also when somebody leaves the crew. Events still count. Tell the module who comes and goes, and after opening a world who is not there. It is remembered until the person is back, so a quest that begins meanwhile stands still from its first moment:

```json
{"do":"quest_presence","player":"ada","present":false}
```

The owner of a personal quest can also use `quest_pause` and `quest_resume`.

## Accept a quest

`quest_start` accepts for `owner`, by default the issuer. `start_when` and the costs in `on_start` are asked of the owner and taken from the owner. Everything is accepted in one plan, or nothing.

| Field | Meaning |
| --- | --- |
| `repeats` | `never` (default), `after_failure` or `always` |
| `rest`, `failure_rest` | Milliseconds until the next run, from the moment when the last one was decided |
| `period`, `once_per` | One run in each period of world time, or in each day of a calendar |
| `most_runs` | The most runs that one owner ever gets |
| `exclusion`, `exclusion_for` | Only one open run with this name for each owner, or in the whole `world` |
| `open_claims` | What unpaid rewards do to the next run: `carry` (default) allows it, `clear` forbids it. With `release` a `ready` run counts as done: it frees its `exclusion`, and the next run closes it. |
| `can_give_up` | Allows `quest_give_up` |
| `ends` | `by_itself` or `claimed`, with `turn_in_poi` or `turn_in_role` for the marker |
| `reuse` | `fresh` counts nothing that an earlier run has read. `lifetime` starts at the beginning of the log. `cycle` allows one run for each `cycle` name. |

`quest_can_start` tells whether it would work, with `reason` and, if waiting is enough, `next_at`:

```json
{"do":"quest_can_start","quest_id":"depot_order","owner":"ada"}
```

The reasons in their order: `missing_definition` for a quest that nobody has defined or played, `missing_calendar`, `slot_occupied`, `unpaid_failure`, `quest_already_taken` while a run is open, `unclaimed_reward`, `quest_cooldown`, `cycle_used`, `quest_already_taken` for good, `run_limit`, `deadline_passed`, `quest_locked`. Somebody who may not accept for this owner gets `quest_private`, as from `quest_start`.

**Begin with an event.** `begins` lists patterns. The first event behind the last run that fits opens the run, and everything after it counts, even when the quest is accepted later. `after` moves the beginning of the search, or without `begins` the moment of acceptance, to an earlier event number. `start_when` is asked as things were at that event. What the same plan emitted before `quest_start` lies before the acceptance, and so does something that happened earlier and is only written down later.

```json
{"do":"quest_start","run":"rush","quest_id":"rush","begins":[{"event":"depot_opened","subject":"north"}],
 "steps":[{"quest_step_id":"sell","event":"item_sold","target":3}]}
```

## People

| Field | Meaning |
| --- | --- |
| `holder` | Who owns the run: `player` (default), `character`, `account`, `group`, `party`, `world` or `scenario` |
| `members` | A fixed list of people. `allow_roster_change` lets `quest_change` replace it. |
| `share` | Members may see the progress. Always so for a group, a party and the world unless it is false. |
| `members_act` | Members may hand in, turn in and give up. Always so for a group, a party and the world unless it is false. |
| `act_role` | Only the owner and the person in this role may do that. |
| `roles` | Names for people of this run, for example `{"captain":"bo"}` |

The owner of a run for a `group` or `party` is a [group](Rules.md). The run follows it: who joins or leaves counts from that event on, also when the group is formed after the quest began. What its members do is what the owner does, so `"contributors":"owner"` counts all of them. When the group is closed, its runs end without a penalty, and a new group with the same name starts without the past of the old one. What somebody earned stays theirs, also after leaving.

```json
{"do":"quest_start","run":"freight","quest_id":"freight","owner":"crew","holder":"group","quorum":2,
 "roles":{"guard":"ivo"},"replaceable":["guard"],"on_loss":{"guard":"replace"},"candidates":{"guard":["una","pia"]},
 "steps":[{"quest_step_id":"escort","event":"arrived","subject_role":"guard","contributors":"members_at_event"}]}
```

`quest_change` gives a role in `replaceable` to somebody else. The host reports a person who is gone with `"lost":["guard"]`. `on_loss` decides: `wait` for a new name, `replace` with the next of `candidates`, `fail` the quest or `skip` the steps of this role. While the quest waits, nobody plays the role: nothing that the old person does counts, conditions about them are not answered, and their steps show the reason `role_lost`.

## Rewards

Earning and paying are separate. At the moment of the decision the run fixes who gets what. Paying happens later, once for each person.

| `allocation` | Who |
| --- | --- |
| `owner` | The owner (default). For a group one member collects for all. A quest of the `world` pays it to the world by itself, because nobody can collect there. |
| `credited` | The person who completed the step or the quest. Give a `fallback` if time or a condition can complete it. `"$taker"` is whoever took the quest, or whose deed began it, as long as this person belongs to the crew. |
| `members` | Every member |
| `shared` | One member collects for `beneficiary`, by default the owner |
| `contributors` | Everybody who worked on it, from `minimum` units on. `split` shares out a number. A step reward looks at its own step, or at the whole quest with `share_of` `quest`. Give a `fallback` if nobody can work on it, for example on a hold. |
| `participants`, `eligible` | The people in the event field `participants_key` or `eligible_key` of a step |

What somebody put in and took out again is no contribution. If nobody can be named, for example after an event without an actor, by a step that the host has set to done, or in a crew that everybody has left, the reward waits for `quest_assign_reward`. The person who is named there gets all of it, also a whole `split`.

These names can stand for any value in the actions:

| Name | Value |
| --- | --- |
| `$recipient`, `$collector` | Who receives it, and who collects it |
| `$share` | The part of `split` |
| `$owner`, `$run`, `$quest`, `$step`, every role and argument | As they were when the reward was earned |
| `$claim`, `$claim_more` | A name that no other payment has. A suffix makes more than one. |

**A chest for each member.** A roll or a recorded event has a key of its own and gives nothing the second time. Name it with `$claim`. A key that was used before is refused as `duplicate_grant`, however deep the action lies in branches, lists and loops, and nothing counts as paid. The same holds for `hand_in`: nobody gives something away for nothing.

```json
{"reward_id":"chest","allocation":"members","actions":[
 {"do":"loot_roll","roll":"$claim","seed":7,"entries":[{"id":"gold","chance":1,"actions":[{"do":"rule_change","key":"gold","amount":3}]}]}]}
```

**Paid by itself.** `automatic` pays without a claim, after `delay` milliseconds. If a payment is refused, for example because the bag is full, it stays open with the reason in `blocked_by`. It is tried again after 2 seconds, then after longer and longer pauses, ten times in all. The person can collect it by hand at any time, the host can order another round with `quest_repair`, and each start of the world tries again. What one member collects for a crew is tried for the next one who is here. A payment with `ready_when` waits without tries and is made as soon as the condition comes true. Nothing else waits for a blocked payment.

**Choices.** `choices` instead of `actions` lets the person choose with `quest_choose_reward`. A shared reward needs a `chooser`. If this person has left, the owner chooses, or else whoever comes first.

**Contents fixed when earned.** `when_earned` holds actions that run at the moment of the decision, for example a roll that is only handed out later. A quest that has to be turned in fixes them when it becomes `ready`.

```json
{"reward_id":"trophy","when_earned":[{"do":"rule_fact","owner":"$recipient","key":"trophy_size","value":5}],
 "actions":[{"do":"rule_change","owner":"$recipient","key":"trophies","amount":1}]}
```

Rewards run with the rights of the host, because the host wrote them. They can start another quest, or report an event that begins one. Quests that only cause each other, alone or over rewards and [triggers](Triggers.md), come to an end: when a chain of eight has gone by without anybody doing something, a quest that this owner has had before is refused as `chain_limit`. A long story that an old save has already fulfilled is not concerned. The answer of `quest_define` names such a round in `circle` while you write it, this quest first. That is only a hint: a daily round is fine as long as somebody has to do something in it.

## Failure

A quest fails with a reason: `deadline`, `impossible`, `abandoned`, `role_lost`, `owner_gone`, or the one that the host gives to `quest_fail`. Rewards of finished steps stay.

`on_fail` is the penalty. It belongs to the owner and is taken by itself. If the owner cannot pay, it stays a debt: `failure_pending` is true, the next run is refused as `unpaid_failure`, and the payment is tried again like a reward. With `"penalty":"by_hand"` it waits until the owner sends `quest_settle_failure`. A chance in `on_fail`, `on_start`, `hand_in` or a reward is drawn once. Whoever tries again after a refusal gets the same numbers.

```json
{"do":"quest_start","run":"bet_1","quest_id":"bet","deadline":60000,"can_give_up":true,"penalty":"by_hand",
 "steps":[{"quest_step_id":"win","event":"race_won"}],"on_fail":[{"do":"rule_change","key":"gold","amount":-10}]}
```

`quest_retire` ends a run without a penalty, and the host can forgive a debt with `quest_repair` and `"forgive":true`.

A step can offer one `recovery`, for example a new key for a lost one: `when` decides whether it is allowed, `actions` give the replacement, and the owner sends `quest_recover` with the step and the attempt. It works once for each step.

## Definitions and new versions

`quest_define` makes a quest known to the world. Afterwards `quest_start` needs only `run` and `quest_id`, and a guest can accept it without sending any steps. Sending the same definition again changes nothing, so the host can do it at every start.

```json
{"do":"quest_define","quest_id":"first_brew","version":1,"begins":[{"event":"tap_opened"}],"begins_for":"actor",
 "steps":[{"quest_step_id":"sell","event":"beer_sold","contributors":"owner","target":5}],
 "rewards":[{"reward_id":"pay","automatic":true,"actions":[{"do":"rule_change","owner":"$recipient","key":"gold","amount":20}]}]}
```

With `begins_for` nobody has to accept it: the event starts it for its `actor`, for the [`person`](Rules.md#what-an-event-is-about) it is about, everybody on its `roster`, its `group`, the `owner` of the definition or the `world`. `event_owner` takes the `owner` that the event names, for a quest that follows another one of the same player. An event that nobody caused begins nothing for an `actor`, and `quest_backlog` says so in `not_started`. Such a run is called `first_brew_41` after the number of the event. It begins at the time of its event, however late the host looks: a rest, a period and a day are measured there, and a run of yesterday whose time was over ends first.

**A new version.** Raise `version`, send the whole definition and describe under `upgrades` how a run of an older one changes. Open runs take it over when the world opens, or at once with `quest_upgrade`.

```json
{"do":"quest_define","quest_id":"first_brew","version":2,"begins":[{"event":"tap_opened"}],"begins_for":"actor",
 "steps":[{"quest_step_id":"sales","event":"beer_sold","contributors":"owner","target":3},{"quest_step_id":"clean","event":"tap_cleaned"}],
 "upgrades":{"1":{"step_map":{"sell":"sales"}}}}
```

| Field | Use |
| --- | --- |
| `step_map` | A new name for a step. A list of names splits it, and each part keeps the count. |
| `merge` | Several steps become one that is done when `all` or `any` of them were done |
| `remove`, `restart` | Steps that go, and steps that count from zero because their evidence changed |
| `reward_map` | A new name for an earned reward |

Counts, finished steps and earned rewards stay, also with their old terms. A target that became easier is reached at once. Without `needs_steps` "one of three" stays one, and "all" means all steps of the new version. A change of the evidence without `restart` is refused as `restart_required`. A version never costs anybody the quest: one that would make it impossible or fail it at once is refused as `impossible_upgrade`, and an end that would have passed already is not taken over. What `quest_start` has added to the definition, such as other rewards or a limit, belongs to the run and stays.

`"retired":true` ends all open runs of a quest without a penalty when the world opens.

`quest_rename` gives a `quest_id` a new name, together with everything that is remembered about it. Conditions, filters and rewards of other quests follow, and through [`rule_rename`](HostWork.md#rename-content-that-people-have-saved) also the plans, triggers and offers of other features. Repeat it while `more` is true.

```json
{"do":"quest_rename","quest_id":"first_brew","to":"opening_night"}
```

## Quests that go along

With `"travels":true` in its definition a quest goes along when its owner [visits another world](Transfer.md#declare-what-travels). Both worlds need the same version of the definition.

```json
{"do":"quest_define","quest_id":"wolf_hunt","version":1,"travels":true,"time_limit":600000,
 "steps":[{"quest_step_id":"wolf","event":"wolf_slain","target":5}],
 "rewards":[{"reward_id":"pelt","actions":[{"do":"rule_change","key":"gold","amount":10}]}]}
```

* Only the progress travels: counts, finished steps and the time that is left. What a step asks for and what a reward gives always come from the world where the character is, so nobody can bring a quest that pays what they like.
* The run at home stands still. No event counts for it and its time does not run. `quest_view` shows it as `travelling`.
* In the visited world it goes on. What is earned there is paid there. Rewards that were still open when the character left wait at home.
* The return adds the result at home. A step that was finished abroad earns what it promises at home, unless it was paid abroad already.
* A quest that the visited world does not know comes home as it was. One that began abroad and is not known at home is lost, and the event `quest_not_carried` names it.
* How often a quest was done and when it can be taken again travels too, so a visit is no way around its limits.

Such a quest is accepted by its name alone (`fixed_terms`), and it has no group, no `members` and no calendar days (`invalid_travel`). An automatic payment to somebody who is in another world waits for the return with the reason `recipient_away`. The journey itself calls `quest_carry`. A project does not need that operation.

## What a player sees

These questions can be opened as [views](GuestViews.md) by a client. Each one answers only for the person who asks.

| View | Content |
| --- | --- |
| `quest_journal` | All quests that the player may see: status, reason, revision, deadline, `data`, open steps with `count`, `target`, `due` and `unit`, own rewards, `tracked`, `turn_in`. Open ones come first. `open_only` leaves out the finished ones, `limit` sets their number (512). |
| `quest_tracker` | The same with the places that the host published, and the `markers`. With `after` it lists quests that were finished since then in `feedback`. |
| `quest_view` | One run, with finished steps |
| `quest_claims` | Everything that the player can still collect, also from a crew that they have left |

Nobody learns whether a run of somebody else exists: the answer is `quest_private` in both cases. Hidden steps, ways that never opened, counts of other people, held runs and conditions stay with the host, also in `blocking`. The `args` and the `data` of a quest are shown to everybody who may see it. So a secret, such as the name of the culprit, does not belong there. A view changes only when something in it changes.

`quest_track` puts a run on the screen, with an optional `focus` and `order`. The owner or an acting member can do it for the whole crew with `shared`. `follow` false opts out, `inherit` goes back to the crew's setting.

A `poi` is a fixed place. `show_role` and `turn_in_role` point to a person, whose place the host publishes for each viewer. `overrides` replaces single markers and `unavailable` names places that cannot be shown now. Then `fallback_poi` is used.

```json
{"do":"quest_publish","travel":4,"revision":0,"locations":{"bo":"west_dock"},
 "overrides":{"route":{"dock":"station"}},"unavailable":["east_dock"]}
```

`travel` counts the journeys to another map. Older publications are refused, so a late one cannot bring back markers of the last map.

Conditions elsewhere can ask `quest_status`, `quest_step_count`, `quest_wait` and `quest_can_start`. With `quest_id` instead of `run`, `quest_status` answers for the quest, whichever run it was. If the person may see it for several owners, name one, or the answer is `ambiguous`.

```json
{"ask":"quest_status","quest_id":"tutorial","is":"done"}
```

`field` can be `runs`, `done` or `failed` for the number of runs, for example `"field":"done","at_least":3`.

## What the host can do

`quest_backlog` shows everything that waits for a person: `held` runs, `blocked` and `unassigned` rewards, `penalties`, `unanswered` conditions, `lost` roles, quests that could not begin by themselves in `not_started`, runs that are `behind`, the oldest event that is left and the next deadline.

`quest_explain` tells why a step does not move. With the number of an event it says why this event does not count:

```json
{"do":"quest_explain","run":"sales","quest_step_id":"rare","seq":41}
```

The answer names the first test that failed, such as `filter.tier`, `not_open` or `not_a_member`.

| Operation | Use |
| --- | --- |
| `quest_repair` | Continue a held run at the event where it stopped, behind it with `skip`, or from now on with `to_now`. With `reward_id` pay a blocked reward again. With `forgive` drop a penalty. |
| `quest_set_step` | Make a step `done`, `skipped` or `failed`, for a scene that cannot take place |
| `quest_assign_reward`, `quest_forfeit_reward` | Name the person for an unassigned reward, or cancel one that is still open |
| `quest_fail`, `quest_retire` | End a run, with or without the penalty. Both always work, also for a held run. |
| `quest_recount` | Count the open steps again from the log |
| `quest_forget` | Let go of everything that is over for an `owner`, for a `quest_id`, or for both together. What is still played or owed stays and is counted in `kept`. Afterwards the quest can be taken again. |

```json
{"do":"quest_set_step","run":"trail","quest_step_id":"guide","status":"skipped","reason":"npc_gone"}
```

```json
{"do":"quest_forget","owner":"a_deleted_character"}
```

An operator can take away the reader `quests` that holds the event log. The quests then go on with the oldest event that is left and keep their counts. The event `quest_reader_restored` tells once which events were missed, from `from` to `to`. The report of an [opening](HostWork.md#open-a-saved-world) names the same as `events_missed`, for example when a version of the game without quests has played the world in between.

## Saves and limits

* `rule_prune`, or `KeepFinishedMs` of the alarm, removes finished runs that owe nothing. One small record for each owner and quest remembers how often it was done, until when it rests and whether it can be taken again, so every limit still holds. It also knows how the last 16 runs ended and who could see them, so `quest_status` still answers.
* That record leaves too when nobody can come back for it: with a closed group, and for a `scenario` as long again after its runs. So use `scenario` for an instance that ends, such as `rift_17`, and another `holder` for a place that lasts. For everything else there is `quest_forget`.
* A run with an unpaid reward or penalty stays.
* A quest has at most 64 steps and 128 rewards, a step 1,024 contributors and 4,096 different keys, and a run about 900,000 characters. Beyond that it is held as `record_too_large`.
* A plan that decides the conditions of more than 32 quests leaves them to the next wake. They are then asked as things are at that time.
* The event log keeps at least the last 512 events. Quests hold back what they have not read, and the alarm keeps that short.
* Worlds of earlier versions open and go on. Their runs move into the present form when they change. Payments that a scheduled job was carrying still arrive through `rule_wake`, and penalties of that time still wait for `quest_settle_failure`.

## Events

| Event | When |
| --- | --- |
| `quest_started`, `quest_ready`, `quest_done`, `quest_failed`, `quest_retired` | The run changed its status |
| `quest_step_done`, `quest_step_skipped` | A step ended |
| `quest_reward_paid`, `quest_reward_assigned`, `quest_reward_forfeited` | A reward was paid, named or cancelled. `quest_rewarded` is the older name of the first one and still comes with it. |
| `quest_penalty_paid` | A penalty was taken |
| `quest_changed`, `quest_recovered` | People changed, or a replacement was given |
| `quest_held`, `quest_repaired`, `quest_reader_restored` | For the host |
| `quest_defined`, `quest_renamed`, `quest_forgotten` | A definition changed, or the host let go of the past |
| `quest_not_carried` | A world does not know a quest that a visitor brought |

`subject` is the quest, the step or the reward. Each one names `run`, `quest_id` and `owner`, most also `revision`, `reason`, the `attempt` and the event that decided in `decisive_seq`. So a quest can follow another one of the same player:

```json
{"do":"quest_define","quest_id":"second_brew","version":1,"begins":[{"event":"quest_done","subject":"first_brew"}],"begins_for":"event_owner",
 "steps":[{"quest_step_id":"sell","event":"beer_sold","contributors":"owner","target":10}]}
```

## Coming from an earlier version

* Automatic rewards are paid by `quest_settle`, no longer by `rule_wake`.
* A misspelled field, an unknown word or an action that does not exist is refused when the quest is accepted.
* A `credited` reward needs a `fallback` when time or a condition can complete the step.
* `on_fail` is taken by itself. Add `"penalty":"by_hand"` for the earlier behaviour.
* `quest_advance` without news keeps the revision. A timer that comes too late succeeds with `stale` true.
* A rest counts from the decision, not from the moment when the host looked.
* The reward of a step is shared among those who worked on this step. Use `"share_of":"quest"` for the whole quest.
* `quest_view` of somebody else's run answers `quest_private` instead of nothing, and a player no longer sees steps whose way never opened.
* An event that cannot be counted, for example one without an actor or with a text for an amount, no longer stops the quest. It is noted on the step. A condition that compares things of different kinds is a question without an answer.
* What was true at the last moment of a deadline counts, however late the host looks.
* A text in a `filter` and a `subject` compares upper and lower case. A filter for `Axe` no longer counts an `axe`.
* `members_at_event` with a list of `members` looks at the list. The flag `member` of an event alone is no longer believed.
* `hand_in` without an `owner` measures and takes the things of the person who hands in, not those of a crew.
* An action or condition that lacks a needed argument is refused when the quest is defined or accepted, and a quest with an unknown calendar or a last day that has passed when it is accepted.
* `quest_can_start` answers `missing_definition` for a quest that nobody has defined or played.
* An event that happened before the acceptance and is written down after it, for example by a job that was late, does not count.

## Tests

Run the `UnrealExtendedSQLGameplay.Quests` group and `UnrealExtendedSQLGameplay.Played.quests`, which plays the scenarios under `Tests/Scenarios/quests`. Each of them shows one behaviour with its plans and answers, so they are also a collection of examples. Add `-ESGVerifyImages` for the check of shared rows.

| Test | What it checks |
| --- | --- |
| `GoesOnByItself` | An alarm drives a sale, a hold, a delayed payment, a condition that a payment makes true, and a quest that begins by itself. A quiet world writes nothing. |
| `TogetherAsAlone` | Random quests and events, once read by every run alone and once by all together in pages of random size. The results must be equal. `-ESGQuestTrials=1000` and `-ESGQuestSeed=5` make it longer or different. |
| `OnlyThoseWhoWait` | One sale in a world with 500 quests writes one record. |
| `WatchesWhatIsAsked` | 200 quests wait for 200 facts. A hit that nobody asks about touches no row of Quests, a fact that is asked about concerns one run, and the ring of a master decides for the pet. The log says what watching costs. |
| `OverviewInsideAPlan` | `quest_backlog` in the middle of a plan does not make the alarm sleep through what the plan does next. |
| `LongCampaign` | 3,000 finished quests leave the save no larger than the first 400, and each one was paid once. |
| `HeldRun`, `LostReader` | A run that cannot go on, and a log with a gap, stop nobody else. |
| `GoesAlong` | A map, a hunt with a deadline, an unknown quest and one that is done visit another world and come home, over two databases with different clocks. A second journey is called off. |
| `OldRecords`, `LegacyDeadline` | Records of earlier versions open, count and pay. |
| `OldWorlds` with `-ESGQuestOldWorlds=<file>` | Worlds that an earlier release has saved in the middle of a game open, go on and end as they should. Without a file it is skipped. |
| `ThousandHistories` | Seed 201188 generates 1,000 histories of 15 records. An independent one-record counter considers actor, membership, evidence type, present or missing inspection, quantity, a per-actor cap and an inclusive deadline. Each trace runs at page sizes 1, 3 and 8. A failed plan leaves the prior snapshot intact. |
| `ThousandHistories` with `-ESGQuestSweep` | Reuses the same records in 1,000 SQL scopes, each with three independently paged runs. The first twelve records commit at the deadline and three later ones commit together afterward. Each case exercises a rolled-back preview before settlement and retries both settlement and collection after closing and reopening. A success line begins `ESGQuestSweep histories=1000 runs=3000`. |
| `InterruptedHistories` | Four shorter SQL histories at all three page sizes with a failed page, reopen and retry after each committed page. |
| `FiveHundredRuns` | A single scope holds 500 active, single-step quests with the regular SQL limits. After reopening, the test inspects the journal, advances the last run eight rows at a time through delivery 501, reopens and replays its result while another run stays active. |
| `LessonQuota` | Two host commands compete for the final craft. A Rules fact guards the limit in the same transaction as the evidence. |
| `AdmissionCutover` | Over 512 events behind a reader, with a reopen during the count of the past and during a recount. |
| `TrackerWorldSwitch` | Two saved scopes with the same run name: a private run, a shared marker, a replaced guide, one cue and the way back. |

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
