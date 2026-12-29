# Effects

An effect changes somebody for a moment, for a while or until it is taken away: a hit, a burn, a blessing, armor, a rest after a dash. Its definition is data. The host applies it, and the world clock does the rest.

Enable `effects` together with [Attributes](Attributes.md). Watch the scope with the [scope alarm](HostWork.md), then everything that is due happens by itself. The work of a host around it, such as captures, recovery, cues and saved rows, is in [Effects for the host](EffectsHost.md).

## A wound

```json
{"do":[
  {"do":"attribute_add","owner":"wolf","attributes":{"health":{"kind":"pool","amount":100}}},
  {"do":"effect_define","effect":"wound","seconds":3,"period":1,"final_tick":"tick_first",
   "on_tick":[{"attribute":"health","amount":-10,"not_below":1}]},
  {"do":"effect_apply","effect":"wound","owner":"wolf","origin":"hunter"}
]}
```

The wolf loses 10 health after one, two and three seconds and has 70 left. With the default `expiry_first` the effect ends before the third hit and leaves 80. A late frame gives the same result as many short ones, because every hit happens at its own time.

`effect_apply` answers with the `handle` of the new effect, its `revision`, `stacks` and `remaining` milliseconds. Every later change names the handle and the revision that it knows. An outdated revision is refused with `changed_already`.

Every command here has a [typed node](TypedSteps.md) for Blueprint and C++, for example **Effect Apply** and **Read Effect Apply**.

## Definitions

`effect_define` stores one definition, `effect_compile` a whole list or nothing of it. `effect_check` is a question that only reports problems, each with the effect, the path of the field and a reason. A misspelled field is a problem, not a silent default. A name that starts with `_` is a note for yourself.

| Field | Meaning |
| --- | --- |
| `lifetime` | `instant` (default without a duration), `timed` or `endless`. |
| `seconds` or `duration_ms`, `period` or `period_ms` | Length and rhythm. Each can be an [amount](#amounts), computed once when the effect starts. |
| `on_tick` | Hits, once for an instant effect and at every beat of a lasting one. `at_once` adds one at the start. An entry with `only` takes part in `at_once` or in `ticks` alone. |
| `while_active` | Changes that last as long as the effect works: `add`, `percent`, `percent_less`, `multiply`, `divide`, `add_last` or `set`. |
| `labels` | Words that others can ask for while it works, such as `stunned`. |
| `tags` | Words about the effect itself, such as `poison`. |
| `alters` | [Guards](#hits-and-guards) that change hits on the owner. |
| `stacking` | What a [second application](#stacks) does. Without it every application stands alone. |
| `needs`, `reacts` | [Conditions](#conditions), immunities, removals and what it does to [actions](#actions). |
| `starts` | [Reactions](#reactions): other effects that begin at a moment of this one. |
| `shows` | [Cues](EffectsHost.md#cues) for the screen. |
| `calculates`, `components` | [Values from the host](EffectsHost.md#calculations) and [native parts](EffectsHost.md#native-code). |
| `final_tick` | Order of an end and a beat at the same millisecond: `expiry_first` (default) or `tick_first`. |
| `clock` | The name of a [calendar](Scheduling.md) that measures its time instead of the world clock. In a world without that calendar the effect is refused with `unknown_calendar`. |
| `protected`, `ends_on_death` | Not removable by a cleanse, and ended by `effect_death`. A plan of the host takes it away with `"protected":true` in `effect_remove`. |
| `travels` | The effect goes along when its owner [visits another world](EffectsHost.md#travelling). |
| `seen_by` | `everyone` (default), `owner` or `server`: who may learn of it in views, cues and answers to players. |
| `title`, `description`, `icon`, `display` | For the screen. `effect_info` hands them to a player, never the rules. |

A definition that is used for a single application can stand in `effect_apply` itself, under a name that the catalog does not know. Beside the name of a known effect only its definition counts: another duration or other values are refused with `known_effect`. `tags` and `labels` are added to that one application. Pass `curves` and `sets` beside `effects` to share points and word lists, and refer to them as `"curve":"boost"` and `"@disabled"`.

## Amounts

An amount is a number or an object with one source:

| Source | Value |
| --- | --- |
| `{"attribute":"power","of":"origin"}` | An attribute of a role. `read` chooses `final` (default), `base`, `bonus`, `earned` or `share`. |
| `{"given":"damage"}` | A number that the host passed in `inputs`. `default` is what counts without it. |
| `{"level":2}`, `{"copies":1}`, `{"stacks":1}` | The level, copies or stacks times this factor. |
| `{"random":[2,6],"whole":true}` | A roll, both ends included. |
| `{"curve":[[0,1],[10,3]],"at":{"level":1}}` | A point on a curve: `linear`, `step` or `smooth`, and `outside` it `stay`, `extend` or `refuse`. |
| `{"hit":1}` | Inside a guard, what is left of the hit. |
| `{"call":"strike","version":1,"out":"damage"}` | A [native function](EffectsHost.md#native-code) or a calculation of the host. |
| `{"component":"combo","out":"hits"}` | A number of a native component. |

`times`, `before`, `plus`, `least` and `most` finish the number: `times * (before + source) + plus`, then the bounds. The first three can be amounts of their own.

`when` says how often it is read. `start` pins the value for the whole life, `tick` reads it at every beat, and `always` follows it. A blessing of 20 percent of the caster's power with `always` grows with the caster, also when another feature changed the power in the same plan.

`only_from` counts the contributions of the named sources alone. `changed_by` answers "as if": `{"attribute":"armor","of":"target","changed_by":[{"op":"multiply","amount":0.6}]}` reads the armor of a target as a piercing arrow meets it.

An application needs all its numbers. If one reads an attribute that does not exist, it is refused with `missing_number`, and a wound on somebody who has none of the attributes that it hits with `unheld`. When an attribute disappears later, the beat leaves out only the entry that reads it and reports `effect_hit_refused`, and a value rests until its number is back. An input that can still come lets the effect [wait](EffectsHost.md#inputs-that-are-missing).

A roll is decided by the server and stays with the effect, so a retry, a reopened world and a late frame give the same number. Pass `seed` if the host has a decision of its own: the same seed gives the same numbers for this effect on this owner, whatever else has happened. A preview never draws.

## Stacks

```json
{"do":"effect_define","effect":"poison","seconds":8,"period":2,
 "stacking":{"by":"origin","max":5,"numbers":"each","full":"refresh"},
 "on_tick":[{"attribute":"health","amount":-1}]}
```

| Field | Choices, the default first |
| --- | --- |
| `by` | `target`: one group for each owner. `origin`: one for each attacker. `source`: one for each item or spell, and `source_kind` keeps equal IDs of different kinds apart. `none`: no group. |
| `max`, `full` | The size (1), and what the next one does: `refresh`, `replace` the one that would end first, `clear` the group and fire its `full` reactions, or `refuse`. |
| `numbers` | Whose values count: `newest`, `strongest` (by `strength`), `equal` or `each`. |
| `time` | `together`, or `each` for clocks of their own. The latter needs `"numbers":"each"`. |
| `again` | The shared time does `restart`, `keep` or `extend` up to `extend_to` seconds. |
| `rhythm` | The beat does `keep`, `restart` or is each member's `own`. |
| `at_end` | `all` leave, `one` leaves and the rest begin again, or the group does `renew`. |
| `leaves_first` | `oldest` or `newest`, for a removal by count, for `one` and for `replace`. |
| `only_equal` | Refuse an application whose level, copies, inputs, origin or source differs, with `different`. |

A newcomer takes over the time that the group has left. Values multiply with `per_stack` and `per_copy`. A held member leaves its place to the next one, separately for values, beats and guards.

## Holds

Two games can hold the same effect, a cutscene and a lost connection. It goes on when both have let go.

```json
{"do":[
  {"do":"effect_stop","owner":"wolf","handle":"effect_1","revision":1,"reason":"cutscene"},
  {"do":"effect_keep","owner":"wolf","handle":"effect_1","revision":2,"reason":"cutscene","resume":"keep"}
]}
```

A hold freezes the time. `ticks_only` silences the beats and lets the time run. A reason belongs to whoever gave it. `resume` decides about the beat: `keep` its place, `restart` a whole period, or `tick` at once. `effect_find` lists the reasons in `frozen_by` and `silenced_by`, and the host can release any of them by that full name.

`effect_schedule` plans `refresh`, `freeze`, `suppress` or `resume` for a later time. `effect_presence` holds everything on an owner who leaves the world. With `"session":true` a visitor is away again when the next game process opens the world. New definitions during play change nothing about it. Nothing can be applied to somebody who is away: `owner_away`. Only things that give an effect reach them, by mail for example, and what they give begins with the return.

## One moment

Everything that falls on the same millisecond happens in this order: planned controls, conditions, ends, beats, reactions to them, ends that come after their last beat, conditions. All beats of a moment read the world before the first of them hits, in the order in which the effects were applied. Children that a moment starts belong to it as well.

A moment that is too large for one plan continues in the next one with the values that it has read, so a crowd of 600 burning wolves gives the same result as one.

## Conditions

```json
{"do":"effect_define","effect":"rage","lifetime":"endless",
 "while_active":[{"attribute":"speed","op":"multiply","amount":{"curve":[[0,1.5],[0.5,1.2],[1,1]],
   "at":{"attribute":"health","read":"share","when":"always"}}}],
 "needs":{"to_work":{"not":{"label":"stunned"}},"pauses":["values"]},
 "reacts":{"immune_to":[{"tags":{"any":["fear"]},"why":"too_angry"}]}}
```

* `to_start` must hold when it is applied, or the application is refused with `not_now`.
* `to_work` holds the effect back while it is false. `pauses` names what rests: `values`, `labels`, `ticks`, `guards` or `time`. `back` is the `resume` of the beat.
* `to_last` ends the effect when it becomes false.
* `chance` is a number from 0 to 1 or an amount. A miss is refused with `chance`. In an [action](#actions) it is no refusal of the action.

A condition joins `all`, `any` and `not`. It asks for a `label` or an `effect` on a role, with `at_least` and `at_most` also for their count, for an amount within bounds, for `{"there":"source"}`, for an attribute `set`, or for the result of a [native function or a calculation of the host](EffectsHost.md#native-code) with `call`. It cannot `ask` another feature directly, with one exception: `needs.asks` holds any condition of Rules, which is asked once, when the effect begins, and refuses it with `not_now`. What nobody knows is neither true nor false: it does not start or remove anything, and `not` leaves it unknown. An immunity without an answer refuses the application with `unknown_immunity`.

`reacts.immune_to` refuses later applications that match a filter, with its `why`. `reacts.removes` takes matching effects away, at most `count` groups or `stacks` members, only `own` ones, or the `whole` group. Filters ask for `tags`, `labels`, `origin_labels` at the start and `origin_now` with `all`, `any` or `none`, for `effects`, `sources`, `origins`, `kinds`, handles in `ids`, changed attributes in `changes` and a range of levels.

## Hits and guards

`effect_hit` changes a pool or a base value through the guards of its owner. Use `attribute_change` for a change that nothing may alter.

```json
{"do":[
  {"do":"effect_apply","owner":"wolf","effect":"thick_fur","lifetime":"endless",
   "alters":[{"attribute":"health","times":0.5},
             {"attribute":"health","plus":-2,"least":1,"from":{"tags":{"any":["blade"]}}}]},
  {"do":"effect_hit","owner":"wolf","striker":"hunter","attribute":"health","amount":-20,"tags":["blade"]}
]}
```

Every guard receives what the one before it left: 20, 10, then 8. `on` is `loss` (default), `gain` or `any`. `from` filters the blow and whoever strikes, `if` asks about the owner, and `refuse` with a `why` turns the blow away. Shields of the attribute follow after the guards. The answer names `requested`, `guarded`, `absorbed` and `applied`.

A beat can pass a refusing guard as little as a blow can. It is spent and reported, and the effect goes on.

`effect_settle` runs up to 64 hits and applications as one decision. With `"together":false` each target of an area settles for itself, and the answer names who refused and why.

## Reactions

```json
{"do":[
  {"do":"effect_define","effect":"prick","tags":["thorn"],"on_tick":[{"attribute":"health","amount":{"given":"back"}}]},
  {"do":"effect_define","effect":"thorns","lifetime":"endless",
   "alters":[{"attribute":"health","from":{"not":{"tags":{"any":["thorn"]}}}}],
   "starts":[{"on":"altered","effect":"prick","whom":"striker","inputs":{"back":{"hit":-0.2}}}]}
]}
```

The moments are `applied`, `first`, `stacked`, `full`, `ticked`, `altered`, `held`, `resumed`, `lost`, `over` (its time is up), `removed` and `ended` (always). `whom` receives the child: `owner`, `origin`, `source`, `striker` or a role of `others`. `first` fires once for a group, `if` asks a condition, and `level`, `copies` and `inputs` pass numbers on.

A `required` child settles together with its parent, and its refusal refuses both. Any other child is a small job with frozen numbers, the definition of its moment and the lives that were meant. It follows at once: with the next command, or by the alarm. If an input or an owner is only missing for now, it is tried again after 100, 200 and 400 milliseconds unless the entry says `"retry":false`.

A chain of reactions stops after 16 levels or 64 children and reports `effect_child_limit`. `effect_limits` changes that for a world.

## Actions

```json
{"do":"effect_use_def","use":"dash","version":1,"title":"Dash","tags":["move"],
 "must_be_given":true,"only_when":{"attribute":"stamina","at_least":2},
 "costs":[{"attribute":"stamina","amount":2}],"cooldown_ms":8000,"cancellable":true,
 "effects":[{"effect":"dashing"}]}
```

`effect_use` checks and pays in one transaction: permission, blocks, rest, conditions, price, then its effects. Whatever is refused costs nothing. An effect with the label `dash` or with `"reacts":{"allows":["dash"]}` gives it, one with `blocks` forbids it, and `cancels` interrupts it. All three name an action or one of its tags. `rest_label` shares a rest between actions, and `rest_effect` applies an effect for it.

Without a `version` the host uses the present one, whatever has changed in it since. A player names the version that was shown, so nobody pays a price that has changed meanwhile: `stale_action`.

`target` in `effect_use` is whom the action is aimed at. An entry of `effects` with `"of":"target"` goes there and all others to the owner, and `"of":"target"` in `only_when` asks about the same one. Without anybody the answer is `missing_target`. `asks` holds a condition of Rules for what only another feature knows. `was` gives an action another ID, and rests, running effects and everything that names it follow.

An effect that misses its `chance` does not refuse the action. The price is paid, the other effects begin, and `refused` in the answer names it, as does the event `effect_refused`. With `"required":false` the action goes on whatever refuses this effect, and with `"required":true` also a miss refuses the action.

`effect_ready` answers without using it, for one `target` if you name it: `ready` or the reason, the `remaining` rest and the `shortfall` of the price. As a condition it is true while the action can be used, and `effect_hinders` is true while it cannot. `effect_cancel_use` ends what one use has started.

For a player, resolve the intent on the host with **Resolve Effect Action**, and call **Use Effect Action** or **Cancel Effect Action** on the client. The client sends the action, its version and nothing about the price.

## Changing what runs

| Command | Effect |
| --- | --- |
| `effect_amend` | New `level`, `copies`, `strength` or `inputs`. `remaining`, `add_ms` and `next_in_ms` move its time, for a group with one clock together. |
| `effect_remove`, `effect_stop`, `effect_keep` | One effect by handle, or all on an owner that match a `query`, up to `count` groups or `stacks` members. |
| `effect_label_add`, `effect_label_remove` | A label that the game itself asserts, such as a safe zone. Each `source` holds it for itself, without one whoever issues the step. It ends when another game process opens the world, unless it has `"keep":true`. |
| `effect_grants` | [Everything that one source supplies](#auras-and-sets), and to whom. |
| `effect_migrate` | [Bring running effects to a new definition](#new-definitions). |
| `effect_death` | Ends what `ends_on_death`. Worn gear keeps its effects. |
| `effect_retire` | Ends everything on an owner who leaves for good, then removes the attributes. Worn things have to go first, or it is refused with `active_item_grants`. |

A command about very many effects does what fits into its plan and answers with `more`. The alarm goes on with the rest, as of the same moment, before anything else happens. An effect whose value cannot be taken back at that moment is over all the same, and the value follows as soon as that works.

In a plan that the host resolved for a player these commands reach only effects on that player, and `effect_remove` also what the player has cast on others.

`effect_find` lists effects by owner, name, handle, source or `query`, up to `limit` at a time, with their numbers, times and reasons.

## Auras and sets

Send the complete list of an aura, a banner or a set of gear as often as you like. Only the difference happens.

```json
{"do":"effect_grants","source":"banner_7","revision":3,
 "recipients":[{"owner":"ada","generation":1},{"owner":"bob","generation":2}],
 "grants":[{"grant":"might","effect":"might","level":2}]}
```

Who enters receives the grants. Who stays keeps the timers and gets the new `level`, `copies`, `strength`, `inputs`, `tags` and `labels`. Another effect, `origin` or role begins anew. Who leaves loses them. An older revision is refused with `stale_set`. A recipient who refuses is named in `refused` and stops nobody. Whoever was away gets the grants with the return, and the same list sent again asks everybody again who has refused. A list that is too long for one plan answers with `more`, and the alarm goes on with it.

A list takes back only what it has given. If its effect joins a full group, it renews what is there: a potion keeps running after a step through an aura of the same effect. When two banners give the same one, it stays until the last of them is gone. Use `"by":"source"` if each banner should count for itself.

`"present":false` holds all grants while the source is streamed out, and `"revoke":true` ends them. A banner that is built again begins with the next revision. Worn items do this by themselves, see [item grants](Items.md#grant-inputs-and-repair).

## New definitions

A running effect keeps the definition with which it started, also after a patch. New applications use the new one. The host decides about the rest:

```json
{"do":"effect_migrate","effect":"haste","to":"swiftness","limit":16}
```

Handles, stacks and beats stay, and a longer remaining time is cut to the new length. A value that was pinned at the start stays if the same formula still stands in the same place. `"retire":true` ends them instead. Repeat it with the returned `after` while `more` is true.

`{"do":"effect_define","effect":"haste","remove":true}` takes a definition away that nothing runs, waits for or names any more. Otherwise the answer is `effect_in_use` with the place. `effect_use_def` ends an action in the same way.

If an effect only gets another ID, use `{"do":"effect_rename","effect":"haste","to":"swiftness"}`. It moves the definition, everything that runs or waits, and what other features have written down about it, such as the grants of an item. A `grant` that has a name of its own keeps it. One plan moves all of it, so under a profile with 30,000 steps about 200 people can have the effect at that moment.

`effect_apply` with a `revision` is refused with `stale_definition` when the definition has changed since a player saw it.

## Previews and launches

`effect_preview` tells what one command would do: values, limits, duration, the stack decision and `entries` with every number. Rolls and missing inputs are named in `unknown` and left out. `effect_try` also runs the clock up to `horizon_ms`, at most one minute, and lists the events. Neither changes the world or foretells a roll.

An arrow is decided when it leaves the bow:

```json
{"do":"effect_prepare","preparation":"shot_41","ttl":5000,"effect":"arrow",
 "source":"ada","source_generation":1,"origin":"ada","owner":"wolf","generation":3}
```

`effect_impact` with the same `preparation` applies it once, with the definition, the values and the luck of the archer at the launch, against the wolf as it is at the impact. An arrow that misses its `chance` misses however often the impact is sent. Neither a patch nor a rename changes one that is flying.

## What players see

A client can open these [views](GuestViews.md):

| View | Content |
| --- | --- |
| `effect_view` (`owner`) | Effects of the own person, or of somebody else those that everyone may see: name, `stacks`, absolute `ends_at`, and for the own ones also `level` and `next_at`. A held effect shows `left_ms`. |
| `effect_actions` (`uses`) | The own actions: `ready`, `resting` with `ready_at`, `too_expensive` with the shortfall, or `refused` without a reason. What still runs is in `running`, without what the player may not know. |
| `effect_info` (`effects`, `uses`) | Title, description, icon and `display` of definitions. |

`partial` tells that something is hidden, without naming it. If players may not know of every owner, refuse the question in **Allow Gameplay View**.

## Tests

Run `UnrealExtendedSQLGameplay.Effects` in the editor. Use [scenario files](Testing.md) to test your own definitions and expected outcomes.
