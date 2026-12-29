# Dynamic Actions

An action is a small graph of commands: swing, pay, wait for an answer, pick one of three catches. Upgrades change the graph itself, not only its numbers. One compiler serves a spell, a mining tool, a machine and a dialogue consequence.

Enable `dynamic_actions` and `rules`. Every JSON object below is one trusted plan of the host, sent through `ESG::Submit`, **Run Gameplay Plan** or the typed nodes.

- [Drill once](#drill-once)
- [The definition](#the-definition)
- [Steps of a graph](#steps-of-a-graph)
- [Values](#values)
- [Upgrades](#upgrades)
- [Publish, check, explain](#publish-check-explain)
- [Press, hold, release](#press-hold-release)
- [Targets](#targets)
- [Waits, groups, deadlines](#waits-groups-deadlines)
- [Reactions](#reactions)
- [Counters and scopes](#counters-and-scopes)
- [What happens by itself](#what-happens-by-itself)
- [What a player sees](#what-a-player-sees)
- [Events](#events)
- [Offer a choice of upgrades](#offer-a-choice-of-upgrades)
- [Upgrades that travel](#upgrades-that-travel)
- [Checkpoints](#checkpoints)
- [Records and limits](#records-and-limits)
- [Refusals](#refusals)
- [Coming from an earlier release](#coming-from-an-earlier-release)
- [Tests](#tests)

## Drill once

```json
{"do":"rule_fact","key":"energy","value":3}
```

```json
{"do":"dynamic_set_source","source":"pick","revision":0,"grants":{"training":1,"echo":1}}
```

```json
{"do":"dynamic_define","action":"mine","revision":0,"definition":{
 "costs":[{"do":"rule_change","key":"energy","amount":-1}],
 "root":{"id":"core","type":"action","event":"swing","params":{"do":"rule_change","key":"ore","amount":2}},
 "modifiers":{
  "training":{"ops":[{"op":"stat","target":{"id":"core"},"value":1}]},
  "echo":{"ops":[{"key":"twice","op":"wrap","target":{"id":"core"},
    "node":{"type":"repeat","id":"twice","params":{"times":{"base":1,"per_stack":1}},"children":["$wrapped"]}}]}}}}
```

```json
{"do":"dynamic_start","action":"mine","activation":"first"}
```

```json
{"do":"dynamic_settle_pulse","activation":"first","ordinal":1}
```

Training adds one ore per swing, Echo repeats the swing. The cost stands outside the repeat and is paid once: energy 2, ore 6. The build is fixed at the start. If the player takes the pick off before the last plan, this swing still gives six. Everything a pulse does is one transaction: if the last command refuses, nothing was paid.

`"immediate":true` on the start settles the first pulse in the same plan. A repeated request returns its first answer and pays nothing.

## The definition

`root` is the only field that every action needs. An unknown name is refused, so a spelling mistake cannot make an action free. A name that begins with `_` is a note for you.

| Field | Meaning |
| --- | --- |
| `root`, `modifiers`, `templates` | The graph, the upgrades it knows, and reusable parts. |
| `grants` | Upgrades that the action has from the start, `{"echo":1}`. They count together with those of the player's sources and belong to none of them. |
| `costs`, `target_costs`, `opening_costs` | Paid per pulse, per accepted target, and once at the start. |
| `permission` | Steps that must pass at the start, before every pulse and before every answer. A time limit and a queued reaction do not ask, because what was paid is owed. |
| `reserve`, `on_finish`, `on_cancel` | Handles of other features: taken at the start, settled after the last pulse, given back at any other end. |
| `pulses`, `warmup`, `interval` | How often, how long until the first one, and the time between them, in milliseconds. |
| `timeout_ms`, `listen_ms` | The latest end, and how long a finished action still hears `dynamic_emit`. |
| `auto` | The alarm settles due pulses and queued reactions. Without it the host does. |
| `inputs`, `samples`, `stats`, `units` | See [Values](#values). |
| `cooldown`, `charges`, `burst`, `hold`, `input`, `follow_ups`, `ends` | See [Press, hold, release](#press-hold-release). |
| `targets` and the fields that begin with `target_`, `lock_ms`, `grace_ms`, `otherwise` | See [Targets](#targets). |
| `wait_for`, `callbacks` | Answers that must arrive before the first pulse. |
| `scope`, `memory_key` | Whose counters it uses. |
| `coefficient`, `generation_limit`, `signals` | See [Reactions](#reactions). |
| `cues`, `public`, `visible` | See [What a player sees](#what-a-player-sees). |

The start can decide `pulses`, `target_limit`, `target_min` and every time except `listen_ms`, `input.buffer_ms` and `hold.levels`. Write `{"input":"x"}` or `{"sample":"x"}` for the number. This includes `cooldown.ms`, `charges.recharge_ms`, `hold.linger_ms`, `hold.tap_ms` and the times in `input` and `follow_ups`. A reload that puts in exactly the missing rounds:

```json
{"do":"dynamic_define","action":"reload","revision":0,"definition":{
 "samples":{"missing":{"type":"integer","question":{"ask":"rule_fact","key":"missing_rounds"}}},
 "pulses":{"sample":"missing"},"interval":400,"auto":true,
 "root":{"id":"round","type":"action","params":{"do":"rule_change","key":"rounds","amount":1}}}}
```

## Steps of a graph

Each step has an `id` and a `type`. `children` run in their order. `tags` are found by upgrades. `event` reports the step to [reactions](#reactions).

| Type | What it does |
| --- | --- |
| `action` | Runs the command in `params`, for example `{"do":"item_give",…}`. `provider` insists on the feature that owns it. |
| `sequence`, `repeat` | Runs its children once, or `params.times` times. Zero times is nothing. |
| `repeat` with `every` | A loop with a beat. It rests `params.every` milliseconds before each turn and makes `times` turns, or as many as fit into `ms`, at most 1,024. Without either it goes on until something ends it, and a turn that takes longer than the beat is followed by the next one at once. Each turn is a plan of its own. With `"held":true` it lasts only while the button is down, and what follows goes on without it. |
| `stop` | Ends the closest step around it that repeats, or the one that `params.of` names by its ID or a tag. What it waited for ends too, and what follows goes on. |
| `branch` | `when` decides: the first child on true, the second on false. Unknown refuses the pulse. |
| `periodic` | Counts its visits. Every `params.frequency`th one takes the first child, all others the second. |
| `weighted`, `cycle` | Picks one child by `weight`, or the next one in turn. `fallback` names the entry for the case that none is allowed. Without it the pulse refuses with `empty_choice` and nothing is paid. |
| `each` | Runs its children for every entry of `params.set`: a list of IDs, a map of IDs to generations, or rows with `target`, `generation` and `point`. |
| `wait` | Stops here for `params.ms` milliseconds, for an answer to `params.slot`, or for whichever comes first. |
| `group` | Runs its members side by side and goes on when all are done. |
| `signal` | Only reports its `event`. |

**Conditions.** `when` on a step decides whether it runs. It compares the answer with `is`, `at_least` or `at_most`, unless that is yes or no. False skips the step, unknown refuses. In a pool it decides whether the entry is allowed. It has no meaning on the root and on the two arms of a `branch` or `periodic`, so it is refused there. Use `dynamic_value` to compare a value of the graph itself:

```json
{"id":"bonus","type":"action","when":{"ask":"dynamic_value","value":{"read":"eyes"},"at_least":4},
 "params":{"do":"rule_change","key":"won","amount":1}}
```

**Continuations.** A child with `on` runs only after that outcome of its parent. A `wait` ends with `answered` or `timeout`, a `group` with `done` or `timeout`, a step with `"try":true` with `done` or `refused`. A refused step with `try` takes back only itself. A command that reports its own outcome names the field in `outcome` and the possible values in `continues`:

```json
{"id":"shot","type":"action","params":{"do":"gun_trace"},"outcome":"result","continues":["hit","miss"],"children":[
 {"id":"burn","on":"hit","type":"action","params":{"do":"rule_change","key":"burns","amount":1}},
 {"id":"spark","on":"miss","type":"signal","event":"ricochet"}]}
```

**Areas.** Two hits of one shotgun blast must not burn the same bystander twice, and nobody who was hit directly:

```json
{"id":"area","type":"each","params":{"set":"near","once":"splash","skip_direct":true,"limit":8},"children":[
 {"id":"burn","type":"action","params":{"do":"rule_change","key":"burn","owner":"$target","amount":1}}]}
```

`near` is a value that an earlier step returned. `once` names a list that belongs to the whole pulse, with its waits, its queued reactions and what the world reports for it later.

**Shared amounts.** `"shared":true` divides the whole number `amount` over all targets, `"shared":"count"` another parameter. Ten over three is 4, 3 and 3. A loss of ten is divided the same way. A target whose share is zero is left out.

**What a step may do.** `"kind":"value"` says that it only computes: its answer is kept, everything that it changed is taken back. `delivery` says that it sends something after the commit and accepts only `rule_enqueue`. Without `kind` it is an ordinary command of the plan.

**Signals to the outside.** A `rule_enqueue` step without a `delivery` gets a key of its own at every visit, so a repeated step sends two messages.

**A step for many definitions.** Register it once in C++, and every definition writes `{"id":"shot","use":"trace"}`:

```cpp
ESG::RegisterActionStep(TEXT("trace"), TEXT(R"({"version":1,"type":"action","provider":"physics","reads":["attributes"],"work":3,
 "inputs":{"range":{"type":"number","unit":"metre"}},"params":{"do":"gun_trace","range":20}})"));
```

| Field | Meaning |
| --- | --- |
| `version` | Another version makes every cached build with this step stale. |
| `provider`, `reads` | The feature that owns the command, and features whose rows it reads. Without them the definition is refused with its place. |
| `work` | How many commands one visit runs, 1 to 64. It counts that much in the budget of a pulse. |
| `thread` | `any` (default) or `game`. The host plans on any thread, so a step that has to touch Unreal objects must be of `"kind":"delivery"`. |

## Values

| Written as | Value |
| --- | --- |
| `$issuer`, `$target`, `$target_generation`, `$targets` | The player, the current target, its generation and how many there are. |
| `$activation`, `$action`, `$ordinal`, `$unique` | The press, its action, the pulse, and an ID that no other visit gets. |
| `$beat` | An ID for this pulse. The same one in `burst`, `costs` and the graph. |
| `$level`, `$held_ms` | The reached step of `hold.levels` and the time since the press. |
| `$event_point`, `$trigger` | The place of the contact, and the cause of a reaction. |
| `$read:x` or `{"read":"x"}` | An output of an earlier step. |
| `$input:x`, `$sample:x`, `$answer:x`, or `{"input":"x"}` … | An input of the press, a sampled question, the answer to a slot of `wait_for`. |
| `{"stat":"power"}` | A global value of the action after all upgrades. |

They work in every command, also deep inside a payload, in costs, reservations, questions and conditions. The object form can calculate: `times`, `plus`, `min`, `max`, `round` (`floor`, `ceil`, `nearest`) and `default`.

**Inputs of a press.** Declare them, then send `with`. Defaults fill what is missing, unknown names are refused. A guest cannot set an input with `"host":true`.

```json
{"do":"dynamic_define","action":"open_bag","revision":0,"definition":{
 "inputs":{"bag":{"type":"id"},"count":{"type":"integer","min":1,"max":5,"default":1}},
 "root":{"id":"many","type":"repeat","params":{"times":{"input":"count","max":5}},"children":[
  {"id":"take","type":"action","params":{"do":"rule_change","key":"$input:bag","amount":1}}]}}}
```

```json
{"do":"dynamic_start","action":"open_bag","activation":"bags","with":{"bag":"red_bag","count":3},"immediate":true}
```

A number that decides how much work there is needs a `max`, because the work is reserved before anything is paid.

**Samples** ask a question at a declared moment: `"at":"start"` (the default, kept for the whole action), `pulse`, `target` or `finish`. Read one only where it exists: a `pulse` sample in the graph, `costs` and `target_costs`, a `target` sample in the graph, a `finish` sample in `on_finish`. A queued reaction and one that hears `dynamic_emit` come after the pulse, so they no longer have its samples. Anywhere else the definition is refused.

**Global values.** `stats` holds numbers that several steps use, with `unit`, `min`, `max` and `round`. `units` converts between them.

```json
{"stats":{"speed":{"value":100,"unit":"cm","max":130}},"units":{"cm":{"metre":0.01}},
 "root":{"id":"dash","type":"action","inputs":{"distance":{"type":"number","unit":"metre"}},
  "params":{"do":"hero_dash","distance":{"stat":"speed"}}}}
```

**Ports.** `inputs` and `outputs` of a step give its values a type: `integer`, `number`, `id`, `bool`, `object` or `array`, with `unit`, `min` and `max`. An output names the `field` of the answer. A step may read a value only if every way to it supplies one, otherwise the definition is refused. An output that is written more than once needs `reduce`: `last`, `sum` or `list`. `empty` is its value when the step never ran.

```json
{"id":"rolls","type":"repeat","params":{"times":3},"children":[
 {"id":"roll","type":"action","params":{"do":"dice_roll"},
  "outputs":{"total":{"type":"integer","field":"eyes","reduce":"sum","empty":0}}}]}
```

A command that takes whole numbers declares `fit` on its port: `nearest`, `floor` or `ceil` make a number whole that upgrades have left with a fraction, and keep it between `min` and `max` of the port. `limits` only keeps it between them. With `"zero":"skip"` a step whose number has become 0 is left out.

**Templates.** `use` puts a template in place, `with` replaces its typed inputs. A field replaces the whole field, also a list or an object. `null` clears an optional one. `{"value":3,"unit":"ore"}` states the unit. A template can come from the definition, from the shared library or from C++.

## Upgrades

A modifier is a list of edits. Every edit has a `key`, by default the ID of the step it adds.

| `op` | Edit |
| --- | --- |
| `stat` | Changes a number: `"target"` and `"field":"amount"` on steps, or `"stat":"power"` for a global value. `mode` is `add`, `multiply`, `divide` or `set`, with `min`, `max` and `round`. |
| `child` | Adds a step to each matching one. |
| `wrap` | Puts a step around it. `$wrapped` stands once for the original. |
| `replace` | Puts another step in its place. `inherit` names parameters to take over, `keep` any of `id`, `children`, `event`, `outputs`, `tags`, `carry` and `point_from`. |
| `entry`, `weight` | Adds an entry to a pool, or changes the weight of one. With `"once":true` an entry that another upgrade has brought already is not added again. |
| `rule` | Adds a [reaction](#reactions). |

A plain number in `value` works once per stack. `{"base":1,"per_stack":0.5}` is calculated once for all stacks. The same form works for `times` of a repeat, `frequency`, `limit`, `ms`, and as `{"stack_value":{…}}` anywhere inside the parameters of an added step.

`target` finds steps by `id`, `type`, `tag`, `edge`, `on`, `occurrence`, `all_tags`, `any_tags`, `without_tags` and `path_tags` (tags of the steps above, too). `match` is `all`, `first` or `exact`. If an `exact` edit finds no step, or several, its whole modifier stays out and the action works without it. `applies` decides once whether the modifier concerns this action at all. A list of filters must find something for each of them.

Order: earliest `layer` of its sources, then `priority`, then the name. Edits of the structure come first in this order, then global values, then fields. An edit of a value that is only known later, such as `{"input":"power"}` or `"$input:power"`, works like one of a plain number: a limit binds what came before it and not what follows.

A wrapped or replaced step gives its place to the new one: weight, condition and continuation. This holds for a `branch` too, whose own `when` is another question. The original keeps its address, so *every fifth harvest* goes on counting when a charm is put around it. Two upgrades may add a step or an entry of the same name. If a filter finds a step and the one around it, the inner one is edited first.

**Who has which upgrade.** Three ways, and they add up:

```json
{"do":"dynamic_set_source","source":"ring","kind":"gear","revision":0,"layer":1,"grants":{"echo":2}}
```

The complete list of one source at its expected revision. An empty list clears it. `until` ends it at a world time, `"travels":true` lets the character [take it along](#upgrades-that-travel).

```json
{"do":"dynamic_define_source","source":"mining_rank","kind":"rank","revision":0,"layer":2,"grants":{
 "training":{"question":{"ask":"rule_fact","key":"mining_rank"},"plus":-1,"max":20}}}
```

A live source. Every start asks the feature that owns the rank, for the player who starts. Nothing is copied, so nothing can be out of date. The author asks, so a fact that is hidden from players works as well. A question whose answer is a text is refused.

```cpp
ESG::RegisterActionSource(TEXT("gear"), &ReadGear); // void(Root, Player, Now, Add)
```

The same in C++, for rules that no question expresses. The function only reads the rows it receives.

**Shared upgrades.** A modifier or a template of the library serves every action. A shared modifier needs `applies`.

```json
{"do":"dynamic_library","kind":"modifier","name":"echo","revision":0,"body":{"applies":{"tag":"repeatable"},"ops":[
 {"key":"again","op":"wrap","target":{"id":"core"},"node":{"id":"again","type":"repeat","params":{"times":{"base":1,"per_stack":1}},"children":["$wrapped"]}}]}}
```

One of the same name in the definition comes first. A part that is broken in itself is refused. One that does not fit an action that is published already is accepted, because the parts of a release arrive one after the other. The answer names the action in `problems`, and so does `dynamic_check`.

## Publish, check, explain

`dynamic_define` publishes at the expected revision, starting with zero. It compiles the action without upgrades and with each of its modifiers alone. The first mistake refuses it, and the result names the place in `Where`. An `exact` edit may wait for a step that another modifier adds. `dynamic_withdraw` takes an action, a shared part or a live source out of the catalog. Running work keeps its build. To publish the same name again send `"revision":0`. The revision in the answer goes on counting, so nothing of the old one fits the new one.

| Question | Answer |
| --- | --- |
| `dynamic_check` | Every mistake of one action or of the whole catalog, with modifier, edit and path. Each action is tried with each shared upgrade that applies to it. Run it after new definitions are installed. It looks at 64 actions at a time, go on with `after`. |
| `dynamic_preview` | The finished graph. `folds` shows each changed number with the limit it met, or with `later` the edit of a value that nobody knows yet. `notes` lists each edit that found nothing, each modifier that was left out (`missed`), each rule that nothing can wake and what a replacement dropped, `provenance` who granted what, `bound` the largest possible work with its path. |
| `dynamic_modifiers` | For every upgrade of an action: stacks, sources, whether it applies, what it does now and what one more would do. |
| `dynamic_compare` | Two sets of grants, or one against what the player has. |
| `dynamic_growth` | Whether a changed source would change the action. Use it for loot and rank offers. |
| `dynamic_quote` | The full price of one use: the start and all `pulses` with their repeats and targets, each pulse like the first one. What comes after a `wait` or belongs to a loop with a beat is not in it. `value` and `reason` tell whether it would be accepted now. The price stands there also when it cannot be paid. A paying step inside the graph has the tag `cost`. The quote of an action that has begun rolls dice of its own, so it does not tell what will happen. |
| `dynamic_build_info` | Whether the cached build is current. |

`reason` is one of `changed`, `capped` (a limit is reached), `masked` (a later edit hides it), `no_match`, `ineligible` and `unknown`. A step with `"opaque":true` looks at the upgrades itself, so the answer is `unknown` and a condition on it cannot pass. `changes` lists path, field and both values.

**A new name.** Players have worlds in which the action has its old name. This moves its definition, counters, running actions, waiting presses and windows, and plans, filters and lists of all other features follow:

```json
{"do":"dynamic_rename","action":"slash","to":"cleave"}
```

Send it before you install the definitions of the new release. If the new name is defined already, that definition stays. A second time nothing is left to move and `count` is zero, so it can stay in the start of the host until the old name is used again. A shared upgrade gets another name with `modifier` instead of `action`: everybody keeps the stacks, what its reactions have counted goes on, and the plans that give it follow.

## Press, hold, release

**Slots.** Give a button its slot. `input_generation` belongs to the connection and only grows, `sequence` counts the presses. An older or repeated one is refused with `stale_input`.

```json
{"do":"dynamic_start","action":"slash","activation":"slash_9","input_slot":"main","input_generation":1,"sequence":9,"held_until":4000}
```

`held_until` is a lease of at most ten seconds. `dynamic_held` with a higher `sequence` renews it before it ends. A new generation, for example after a reconnect, ends what the old one still held, and its `sequence` may begin with one again.

What a player presses is checked as the wish of this player. The conditions, live sources and steps of the definition are those of its author, so they work the same for a guest and for the host.

**A second press** in a slot that is busy follows `input` of the new action:

| Field | Meaning |
| --- | --- |
| `conflict` | `reject` (default). `queue`: the first press waits. `replace`: the last one waits. `interrupt`: the running action ends now, if the new one can pay its first price. A press that waited is dropped then. |
| `buffer_ms` | How long a press may wait, 300 by default. `pressed_at` on the start keeps the real time of the press. |
| `hold` | The waiting press is dropped when the button comes up. Without it a tap survives. |
| `priority` | Only an equal or higher one may interrupt. |
| `from_ms`, `until_ms`, `locked` | On the running action: when it lets others in, and that it cannot be interrupted. |
| `follow_only` | Starts only from a follow-up window. |

The answer has `outcome`: `started`, `queued`, `interrupted` or `followed`. `dynamic_release` with `slot` tells that the button of a waiting press came up. A waiting press starts later, in the plan that ends the action before it. Its inputs were checked when it was sent. If it cannot start then, for example because of its own cooldown, it is dropped, and `dynamic_press_dropped` tells the `reason`.

**Follow-up windows** open after `start`, a `pulse` or the `finish` and belong to the player, so they outlive the action:

```json
"follow_ups":{"combo":{"action":"hook","slot":"main","after":"finish","opens_ms":100,"closes_ms":400,
 "costs":[{"do":"rule_change","key":"stamina","amount":-2}],"interrupt":false}}
```

One press at or after the opening and before the closing uses the window up. Its `costs` take the place of the opening costs. They belong to the action that follows, so they cannot read inputs or samples of this one. Name the window with `follow` or let the action and the slot find it. Two actions may open windows of the same name.

**Cooldown and charges.** `"cooldown":{"ms":500,"from":"start"}` (or `pulse`, `finish`) and `"charges":{"max":2,"recharge_ms":1000}`. They use the counters of the action's scope. If Effects already owns the cooldown of an ability, do not declare it here again.

**Charge and release.** `hold.levels` are times. `on_release` is `stop` (default), `complete` (letting go is the shot), `linger` with `linger_ms`, `transition` with `next`, or `keep`: the action goes on, and only its loops with `held` end. Below `min_level` it only stops. `tap` with `tap_ms` starts another action after a short press. With `complete` and several `pulses` the others follow the first shot by `interval`, with `auto` by themselves. If the next action cannot start, the held one still ends, and `dynamic_press_dropped` tells the `reason`.

```json
{"do":"dynamic_define","action":"bow","revision":0,"definition":{
 "hold":{"levels":[500,1200],"min_level":1,"on_release":"complete"},
 "costs":[{"do":"rule_change","key":"arrows","amount":-1}],
 "root":{"id":"loose","type":"action","params":{"do":"rule_change","key":"damage","amount":{"context":"level","times":10}}}}}
```

**Bursts.** `burst.reserve` runs once per planned pulse at the start, `burst.release` for each one that was not fired. `$beat` is the ID of that pulse in both. With `"partial":true` two rounds make a burst of two. All reservations belong to the plan of the start, so a burst whose steps do not fit into it is refused with `action_budget`.

```json
"pulses":3,"interval":70,"burst":{"partial":true,
 "reserve":[{"do":"item_hold","hold":"$beat","purpose":"shot","stacks":[{"stack":"round","count":1}]}],
 "release":[{"do":"item_release","hold":"$beat","generation":1}]},
"costs":[{"do":"item_hold_settle","hold":"$beat","purpose":"shot","generation":1,"consume":true}]
```

**Denied pulses.** `dynamic_reject_pulse` skips one pulse with a `reason` and keeps the rhythm. If the last one is denied, the action ends as cancelled.

**How it ends.** `dynamic_cancel`, `dynamic_release`, and `dynamic_end` for things that happen to the player. `ends` says what they mean: `{"lease":"release","swap":"cancel","owner_lost":"release","disconnect":"release","restore":"release"}`, each `keep`, `release` or `cancel`. These are the defaults, except that `restore` keeps an action without a held button. An action that is kept goes on without its button, except after a `swap`: it gives up slot and lease, its pulses and waits continue, and the next press starts something new. If `on_cancel` can never succeed because its hold is gone, `dynamic_abandon` ends the action without its commands. The event says `abandoned`. For an action that is over but still owes a reaction, it gives up the reaction.

**With the Gameplay Ability System.** Let one side own each price. Start the action when the ability activates and end the ability on `dynamic_completed` or `dynamic_cancelled`. Send `dynamic_end` when the ability ends by itself. If `CommitAbility` pays, leave the cost out of the action.

## Targets

`"targets":true` runs the graph once per accepted target.

```json
{"do":"dynamic_settle_pulse","activation":"sweep","ordinal":1,"candidates":{
 "ann":3,"bob":{"generation":1,"order":2,"at":15000,"eligible":true,"point":{"x":1,"y":2,"z":3}}}}
```

The number is the generation of the actor. A recycled actor has another one and never takes over a lock. `target_question` names a question that returns this map, then no caller has to send it.

| Field | Meaning |
| --- | --- |
| `lock_ms`, `grace_ms` | How long a target must have been there, and how long it may be away without starting again. |
| `target_age_ms` | Samples that are older do not count. |
| `target_sort`, `target_limit` | `id` (default), `order`, `oldest` or `newest`, and how many. The ID decides ties. |
| `target_keep` | The ones of the last pulse stay in front. |
| `target_set` | `refresh` (default) or `snapshot`: the first set can only lose members. |
| `target_min`, `target_empty` | Fewer than this count as nobody: `refuse` (default), `skip` the pulse without price, cue and follow-up, or run the graph in `otherwise` for the player. |
| `target_failure` | `all` (default): one refusal refuses the pulse. `each`: that target pays nothing and gets nothing, the others go on. Behind a wait a target fails alone as well. Its `target_costs` were paid with the pulse. |
| `target_events` | Reports every target when its graph is done, behind a wait as late as that. |

A guest starts without candidates, because only the host knows the world. Send them with `dynamic_update_targets` or on the pulse.

## Waits, groups, deadlines

**Before the first pulse** `wait_for` lists slots. `callbacks` binds one to a `provider` with its `generation`, a `target`, and a `result` with an `output` port. **In the graph** a `wait` step does the same at any place. Values, position, draws and the work that is left are saved, also over a reopen.

```json
{"id":"lab","type":"wait","params":{"slot":"lab","provider":"lab","ms":5000,"result":"grams"},"answer":{"type":"integer","min":1},"children":[
 {"id":"pay","on":"answered","type":"action","params":{"do":"rule_change","key":"gold","amount":"$read:grams"}},
 {"id":"scrap","on":"timeout","type":"action","params":{"do":"rule_change","key":"scrap","amount":1}}]}
```

```json
{"do":"dynamic_resume","activation":"assay_1","slot":"lab","provider":"lab","answer":3}
```

If several branches wait for the same slot, `generation` names the one that `dynamic_pending` lists. Several that end at one moment go on in this order. An answer must come before the deadline. Exactly one of answer, deadline and end wins. `dynamic_migrate_wait` renames an open slot after an update of the game.

**Groups.** `"mode":"independent"` settles each member when its answer arrives. `"mode":"atomic"` keeps all answers and runs the commands together when the last one is there, so a member can wait only as its first step. An answer that does not come in its time ends an atomic group with `timeout`, a plain timer is done when its time is over. `ms` limits the whole group. Then the children with `on` run.

```json
{"id":"both","type":"group","params":{"mode":"atomic","ms":60000},"children":[
 {"id":"weigh","type":"wait","params":{"slot":"weigh","provider":"scale"}},
 {"id":"scan","type":"wait","params":{"slot":"scan","provider":"lens"}},
 {"id":"ship","on":"done","type":"action","params":{"do":"rule_change","key":"shipped","amount":1}}]}
```

**Reservations.** Take a hold in `reserve`, settle it in `on_finish`, give it back in `on_cancel`. `$activation` is a good name for it. Each price has one owner: an item hold belongs to Items, a pool to Attributes, never a second copy here.

## Reactions

A rule listens to `event`s of steps:

```json
{"op":"rule","key":"gem","event":"swing","frequency":2,"chance":0.5,"cooldown":1000,"node":{"id":"gem","type":"action","params":{"do":"rule_change","key":"gems","amount":1}}}
```

- Filters: `source` (step ID), `occurrence` (full address), `slot`, `path_tags`, and `when`. If `when` is unknown, the reaction does not happen and does not count.
- Then the count goes up. Then `frequency`, `cooldown` and `chance` are checked in this order. A refused pulse takes the count back.
- `chance` is multiplied by the incoming coefficient. The definition's `coefficient` is the first one, `factor` of a rule passes it on.
- `generation` is the deepest signal that a rule hears, zero by default. `generation_limit` ends every chain, four at most.
- `carry` on a step sends named values along, such as whether the hit was critical. The reaction reads them like outputs.
- An action reports itself before its children run, every other step when it is complete.
- `"point_from":"contact"` takes the place of the event from the answer of the command. A reaction keeps it.

Every draw has a stream of its own from the seed, the address, the pulse, the target and its generation. Another rule in front of it changes nothing. The seed is secret unless the host passes `seed`. `"trace":true` returns up to 32 decisions with the pulse.

**Later.** `"defer":true` puts the reaction into the queue of the action, to be settled with the same build in a later plan, when the result is certain. With `auto` the alarm does that. Otherwise use `FESGActionDispatcher` or send `dynamic_dispatch` with the `event_id` and `seq` of `dynamic_trigger_queued`.

**The world answers.** A projectile that lands later, a confirmed kill: tell the action that caused it. Its definition declares what may come, with typed values: `"signals":{"kill":{"points":{"type":"integer"}}}`. A rule reads them with `$read:points`.

```json
{"do":"dynamic_emit","activation":"shot_7","event":"kill","source":"arrow","target":"wolf","values":{"points":3}}
```

A finished action hears this for `listen_ms`. `pulse` names the pulse that the world answers, by default the last one. Every report has visits of its own, so it takes none from what the pulse still owes.

**Bounds.** Before a pulse is paid, the host adds up the largest possible work: sequences add, choices take the largest arm, repeats and targets multiply, reactions follow their generations. One pulse has 192 visits with all its reactions and waits, one report as many, one action 64 queued reactions. `dynamic_preview` shows the figure and the path in `bound`.

## Counters and scopes

Cycles, periodic steps, reactions, cooldowns and charges count per `scope`:

| Scope | Whose |
| --- | --- |
| `owner` (default) | The player and the action, or the player and `memory_key`. |
| `activation` | One press. |
| `object` | A thing with one owner. |
| `run`, `world` | A group of members, or everybody. |

```json
{"do":"dynamic_scope_bind","scope":"object","holder":"lathe","scope_generation":0,"owner":"alice","transfer":"carry"}
```

Start the action with `"holder":"lathe","scope_generation":1`. `dynamic_transfer_scope` changes the owner or the members and raises the generation, so an old press cannot use new counters. `transfer` is `carry`, `clear` or `rebind` (everybody keeps the own ones). `dynamic_scope_unbind` ends a scope when the machine is torn down.

A `cycle`, a `periodic` step and a rule can name a `scope` or `memory_key` of their own. For another holder add `"scopes":{"world":{"holder":"town","scope_generation":1}}` to the start.

`dynamic_scope_info` reads the counters. `dynamic_reset` clears them. What started before a reset, a transfer or an unbind can no longer settle anything. It ends as cancelled at once, with `on_cancel` and the `cause` `scope_reset`, `scope_changed` or `not_owner`.

## What happens by itself

Watch the scope once with **Watch Gameplay Scope** or `FESGAlarm`. Then deadlines, waits, leases, lingering actions, and with `auto` also pulses and queued reactions are settled at their time, the earliest first. At the same moment a deadline comes before a pulse or a wait. After a slow frame each pulse still happens in order, with the cooldowns, levels and timers of its own time, and those after the end of a lease do not happen. An idle world costs nothing. Without the alarm send `{"do":"dynamic_advance"}` yourself when `next` is due.

- One plan has room for 256 steps and 256 events. What does not fit is left as it is, `more` says so, and the next call goes on. The same holds for a step that has to wait until [effects](Effects.md) that are due are settled. It is neither a missed pulse nor a failed try, and it holds up no other action.
- A due pulse that is refused, for example for lack of fuel, becomes a denied pulse.
- Any other refusal steps back and is tried again after a second, then each time after twice as long, at most an hour. `dynamic_stuck` reports the first refusal and, with `held`, the thirteenth, more than an hour later. Only this piece waits: the other waits, the rhythm and above all the deadlines of the action go on, and nobody else notices. An action that cannot end because its bag is full makes no more pulses, frees its button and ends as soon as there is room.
- `dynamic_pending` with `"stuck":true` lists such actions. `stuck` has an entry for each piece, such as `end`, `beat`, `reaction` or `wait|3`, with `work`, `cause`, `reason`, `tries` and `retry_at`. `dynamic_abandon`, `dynamic_cancel` and `dynamic_dispatch` with `discard` solve them.

`dynamic_pending` lists everything that is open, by player or action, with its slots and deadlines, and finished actions that still listen. Use it after a restart.

When the world opens, `rule_open` ends what was held in the last session, drops waiting presses and windows, and reports actions whose command has moved to another feature. An action whose saved build is missing or no longer the one that was saved is reported as `missing_build` or `build_damaged`. It stands still until the same definition is compiled again or you end it with `dynamic_abandon`. If you install new definitions during play, open the scope again with the same `host`. Then everybody keeps the buttons that are down.

## What a player sees

`dynamic_view` is a view. The own client may open it, see [Guest views](GuestViews.md). Every time in it is absolute, so it changes only when something happened.

| Part | Content |
| --- | --- |
| `running` | Own actions by activation: `phase`, `ordinal`, `pulses`, `due`, `held_until`, `expires`, `started_at`, `levels`, `waiting`. |
| `ready` | By action, with the upgrades of now: `ready_at`, `charges_max`, `full_at`, `recharge_ms`, `values`, `tags`. The free charges are `charges_max - ceil((full_at - now) / recharge_ms)`. |
| `slots`, `windows`, `drafts` | Generation and last sequence of each button with a waiting press, follow-ups by opener and name such as `jab\|combo` with `window`, `action`, `slot`, `opens` and `closes`, open choices. |

With `actions` it also tries a use and tells what blocks it as `blocked`. `untested` says that it cannot know, because the action needs an input or a machine. Publish what players may know:

```json
"public":{"values":{"damage":{"stat":"power"}},"reasons":{"insufficient":"too_tired"},"tags":["melee"]}
```

Every other reason reads `unavailable`. `"visible":"host"` hides an action completely: in this view, in `dynamic_cues`, `dynamic_status` and `dynamic_quote`, and as the next one of a window or a waiting press. The host receives its cues with the audience `host`.

**Cues** join one effect to a moment of the action: `on` is `start`, `pulse`, `finish`, `cancel`, `release` or `signal` with `event`. The host receives `dynamic_cue` with `audience` (`owner`, `others`, `all`), `location`, `surface`, `magnitude`, `target`, `point` and a `key` that a client uses to drop a cue that arrives twice. Two hits have two keys. `once` limits it per `activation`, `pulse` or `target`. A cue with `persistent` stays until the action ends, and `dynamic_cues` is the view for those who join late.

**Prediction.** `FESGActionPrediction`, in Blueprint **Action Predictor**, shows the owner a cost before the host has answered. It keeps the presses that are on their way. An answer removes those that are decided and counts the others again in order. Name the presses that the host refused in `Refused`, the last few in every answer. `TakeUndone` returns each press whose cue was shown for nothing, once. While client and host use different builds, nothing is shown in advance.

On the host, **Watch Gameplay Rule** with `{"ask":"dynamic_status","activation":"first","field":"phase","is":"completed"}` follows one action. `FESGActionView::Read` and `FESGActionMirror` remain for projects that send single activations to a client themselves.

## Events

Whatever happens is a recorded event for [triggers](Triggers.md), quests and the log. `subject` is the action, and `activation` and `owner` say which one. A filter on `subject` follows a new name of the action.

| Event | When, and what else it tells |
| --- | --- |
| `dynamic_started` | `follows` names the action before it in a combination. |
| `dynamic_completed`, `dynamic_released`, `dynamic_cancelled` | The end, with its `cause`. `abandoned` if the steps of an ending were left out. |
| `dynamic_pulse_settled`, `dynamic_pulse_denied` | One pulse: `ordinal`, how many `targets` it reached and how many `failed`, or the `reason`. |
| `dynamic_target_settled`, `dynamic_target_failed` | One `target` of a pulse, if the definition has `target_events`. |
| `dynamic_press_queued`, `dynamic_press_dropped`, `dynamic_window_opened` | A press that waits `until` a time or is lost for a `reason`, a `window` with `opens` and `closes`. |
| `dynamic_trigger_queued`, `dynamic_trigger_settled`, `dynamic_trigger_discarded` | A reaction with `defer`. These name the `action` in a field of that name. |
| `dynamic_stuck` | Work that was refused, with `work`, `cause` and `reason`. `held` says that it does not go away by itself. |
| `dynamic_draft_offered`, `dynamic_draft_picked` | `draft` and `owner`, no action. The second one tells the `modifier` that was taken. |
| `dynamic_cue` | See [What a player sees](#what-a-player-sees). |

```json
{"do":"rule_trigger","trigger":"praise","event":"dynamic_completed","revision":0,"repeat":"always","filter":{"subject":"cleave"},"actions":[{"do":"rule_change","key":"praise","amount":1}]}
```

## Offer a choice of upgrades

```json
{"do":"dynamic_draft","draft":"level_two","actions":["mine","slash"],"pool":{"echo":5,"training":3,"charm":1},"count":3,"rerolls":1}
```

Only upgrades that would change one of the actions are offered. The choices stay the same until `dynamic_reroll`. `dynamic_pick` adds one stack to a source of the draft. A player may send both, the host decides when there is a draft. After `until` nobody can pick any more, and the name is free again.

## Upgrades that travel

With `ESG::UseDeclaredTravel` a character takes along what is marked with `"travels":true`, see [Portable character visits](Transfer.md): a source, or everything that is picked from a draft.

```json
{"do":"dynamic_draft","draft":"level_three","actions":["mine"],"pool":{"echo":5,"training":3},"travels":true}
```

- The marked sources arrive with their stacks and their layer. One with `until` lasts as long as it would have lasted at home. Everything else stays: counters, cooldowns, definitions and sources without the mark.
- At home they remain while the character is away. What comes back replaces them.
- What the character was doing ends when it leaves, as `owner_lost` in `ends` says. A deposit goes back. If the bag is full, this is tried again at home and does not hold the traveller back. Waiting presses and open windows are dropped.

A project with a journey of its own sends the two steps behind it: `dynamic_leave` with the `owner`, and `dynamic_arrive` with the `owner` and all `sources` that it brings.

## Checkpoints

A magazine changes too often for one transaction per round. `FESGDynamicCheckpoint`, in Blueprint **Open Action Checkpoint**, keeps the number in memory and saves it within a window that you choose. After a crash at most this window is lost.

- `Spend` and `Stage` change the number. When the window is over, they wait for `Flush`.
- A flush confirms only what it carried. What changed meanwhile stays unsaved.
- With a next source the number changes hands in the same write, for example at a weapon swap.
- After a result without an answer call `Retry`. After a refusal read the row again.
- Both send `dynamic_checkpoint_bind`, `dynamic_checkpoint_read` and `dynamic_checkpoint_write` for you. `dynamic_checkpoint_close` ends the row. Do not use one resource per item instance.

A checkpoint never pays for anything durable. Put such a price into the `costs` of the action.

## Records and limits

| Rows | When they leave |
| --- | --- |
| `activations` | At the end, as soon as no queued reaction, wait or `listen_ms` is left. |
| `closed` | The last 256 results of a world, for late replies. `rule_prune` removes older ones. |
| `builds` | With the last action and cache entry that uses them. Players with the same upgrades share one. |
| `cached` | 256 per world and 512 KB of builds that no running action needs. The one that was not used for the longest time goes first. |
| `sources`, `scopes`, `checkpoints`, `drafts` | After they were cleared or closed, or their time was over, with `rule_prune`. |
| `withdrawn` | The last revision of what left the catalog, with `rule_prune`. |
| `memory` | With `dynamic_scope_unbind`, `clear` and `dynamic_forget`. A row that held only a cooldown or charges also with `rule_prune`, once they are back. |

`dynamic_forget` removes everything of a player who left for good. Open actions have to end first.

Limits of one definition: 16 levels, 256 steps, 32 reactions, 192 visits, 32 inputs and samples, 64 global values, 256 KB when compiled. One player can have 256 stacks of a modifier. A whole world has 4 MB in the shipped profile (`max_result_bytes`), so keep long texts out of definitions.

## Refusals

| Reason | Meaning |
| --- | --- |
| `build_changed`, `catalog_changed`, `source_changed`, `draft_changed` | Another revision. Read again. |
| `pulse_unavailable` | Too early, too late or another ordinal. |
| `waiting_callback`, `stale_callback`, `ambiguous_slot` | An answer is missing, came too late or for somebody else, or fits two branches. |
| `input_busy`, `stale_input`, `press_expired`, `window_closed`, `no_window` | See [Press, hold, release](#press-hold-release). |
| `on_cooldown`, `no_charges`, `no_targets`, `empty_choice` | Nothing was paid. |
| `scope_changed`, `scope_reset`, `memory_changed`, `not_owner` | The counters belong to a later time or to somebody else. |
| `handler_changed` | A command that this running action needs has gone or belongs to another feature. A new start compiles again. |
| `missing_build`, `build_damaged` | The saved graph of this action is not there or not the one that was saved. Only `dynamic_abandon` ends such an action. |
| `missing_provider`, `recursive_action` | A step needs a feature that is not loaded, or a command of the project starts an action inside of one. |
| `missing_comparison`, `missing_argument_…`, `unknown_argument_…` | A condition of the definition compares nothing, or a command or question does not fit its operation. |
| `host_only`, `access_denied` | The plan of a guest holds an operation of the host, or its press brings something that only the host decides. |
| `action_budget`, `reaction_limit` | More work than one pulse, one plan or one queue may hold. |
| `invalid_rename` | Both names have to be IDs, and different ones. |
| `reaction_pending`, `stale_reaction` | The plan that queued it is not committed yet, or it is not the next one. |
| `missing_input`, `unknown_input`, `invalid_input`, `missing_answer`, `missing_sample`, `invalid_output` | A value is missing or does not fit its port. |

## Coming from an earlier release

A world of an earlier release opens and goes on. Old rows are read where they are and move into their new places with the next change, at the latest when the world opens. Of the results of ended actions the last 256 stay. Changes that you may notice:

- New definitions keep the address of a wrapped step (`"addressing":2`). Stored ones keep their old addresses until you publish them again.
- A definition with an unknown field or a broken modifier is refused when it is published. Stored ones still run. `dynamic_check` lists what to repair.
- `when` works on every step. Before, it was ignored outside of pools.
- An action reports itself before its children run. Before, it did so after them. A reaction that counts signals of both meets them in another order.
- An expired lease ends the action when the alarm runs, or when the slot is pressed again. What was held when the world was closed ends when it opens.
- Every graph is compiled again at its first use, so `compiles` begins with one again. Running actions keep the graph that they have.
- Only an action that has counters raises `memory_revision`, with its pulses and with its queued reactions. Before, every pulse of every action did, and no queued reaction.
- The answers to a guest leave out what belongs to the host: `compiles`, `scope`, `stuck` and the revisions of definition, inputs and counters.
- `dynamic_growth` answers `capped` when the maximum of an edit holds the number. Before, only a chance could be capped.
- The opening of a world records events. So the `seq` of a reaction that is queued after it comes from `dynamic_trigger_queued`, never from counting on.
- A start without `seed` gets a secret one instead of zero.
- `dynamic_preview` and all other questions leave no row behind.

## Tests

`UnrealExtendedSQLGameplay.DynamicActions` and `UnrealExtendedSQLGameplay.Played.dynamic_actions`. The second runs the files in [Tests/Scenarios/dynamic_actions](../Tests/Scenarios/dynamic_actions), which are also short examples of nearly everything on this page. [Compatibility checks](ActionCompatibility.md) describes the converter for an existing catalog and the network fixture.
