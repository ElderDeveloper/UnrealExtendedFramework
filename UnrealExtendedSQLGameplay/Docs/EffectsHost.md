# Effects for the host

What the server does around [Effects](Effects.md): waking them, supplying numbers, recovering what was interrupted and showing it.

## Waking

The [scope alarm](HostWork.md) opens a world with `rule_open` and settles whatever is due. **Watch Gameplay Scope** or a binding in `DefaultGame.ini` starts it. **Watch Effects** and `FESGEffectAlarm` are the former names of the same alarm, so a scope needs only one of them.

Without the alarm, send `{"do":"effect_advance","limit":32}` whenever `effect_alarm` says so:

| Field | Meaning |
| --- | --- |
| `next` | World milliseconds of the next work, or -1. |
| `more` | Something is due now. Send the next request. |
| `parked`, `oldest_wait` | Owners that wait for an input, and since when. |
| `lag_ms` | How late the oldest work is. |

A page takes at most `limit` moments, 176 events and about 26,000 steps of the database. Sixty owners can lose the same blessing at once, and a larger crowd is divided into as many pages as it needs. With a limit below 8 the page gets smaller too, down to one effect, for a project whose profile allows fewer steps. What does not even fit into a page of its own is put aside with the reason `too_large` and never stops the others. The alarm chooses the limit by itself.

A command first settles what is due before it. If that is more than one plan can hold, the command is refused with `alarm_first` and leaves no receipt. `FESGEffectAlarm::SubmitAfterDue` lets the alarm catch up and sends the same request again. A preview never advances the world.

Only commands of Effects wait for overdue work. An `attribute_change` lands before a beat that is still owed, and with the alarm that is at most the work of one frame. Use `effect_hit` where the order matters.

A wake that only ends timers, without beats, reactions or calculations, is prepared on the database worker by the same code and gives the same answer. Many hits at once with `attribute_settle` also stay there, as long as no running effect reads a pool of the owners that they strike.

Due work of one owner never stops the others. A hit that is refused is spent and reported. An effect whose value cannot be folded rests with `trouble` and is asked again when its owner changes. An ending that is refused is tried again after 1, 2, 4 seconds and so on. An effect that something turns on and off without end rests for ten seconds, and after the third time until the host lets it go on with `effect_keep` and the reason `@unstable`. All of it is reported as `effect_unstable` with a reason, and `effect_find` shows it in `problem`.

Attributes that another feature changes reach living effects at the end of the same plan. While the attributes of an owner wait for an [upgrade](AttributeUpgrades.md), the effects on it rest and lose no time.

## Inputs that are missing

A beat whose number may still come waits at its place: `effect_waiting`. Its owner and all who read that owner wait with it. Everybody else goes on. Supply the number for exactly this beat:

```json
{"do":"effect_capture","owner":"alice","handle":"effect_1","generation":1,
 "revision":1,"due":500,"ordinal":0,"inputs":{"damage":-5}}
```

`effect_find` returns these fields. A late or repeated answer is refused with `stale_capture`. When several beats of one moment wait, send up to 32 of them together in `captures`. If your provider fails, send `"failure":"provider_busy"` instead of `inputs`. The alarm asks again with `effect_capture_due` after 100 and 200 milliseconds. The third failure puts the effect aside as a [suspended one](#suspended-effects). What is worn belongs to its item and rests for ten seconds instead. `effect_amend` with new `inputs` also ends the wait.

## Calculations

A definition can ask the host for numbers that no formula knows: a pure SQL function or a fact of the world.

```json
{"do":"effect_define","effect":"strike",
 "calculates":[{"name":"hit","call":"strike_value","version":1,
   "with":{"power":{"attribute":"power","of":"source"}},"settings":{"factor":2},
   "outputs":{"damage":"number","award":"whole"}}],
 "on_tick":[{"attribute":"health","amount":{"call":"hit","out":"damage"}},
            {"attribute":"score","amount":{"call":"hit","out":"award"}}]}
```

1. Register `strike_value` through `ESQLFunctions::Register` before the database opens. The worker receives the resolved numbers and the settings as JSON and returns `{"version":1,"outputs":[{"name":"damage","value":-8},{"name":"award","value":2}]}`. It must be deterministic. Give it a new version when its meaning changes.
2. Ask `{"do":"effect_calculation","step":{...}}` with the `effect_apply` or `effect_capture` that you want to send. Keep the answer private.
3. Give it to `FESGEffectCalculation::Resolve` or the node **Calculate Effect**, and submit the step that it returns, with the same bytes on every retry.

The transaction compares the definition, the roles, their lives and their revisions with the ticket. If something changed, it is refused with `stale_calculation`.

A fact of the world has a companion that counts its changes: `{"name":"wind","world":"gust","revision":"gust_rev","version":1,"of":"source","when":"tick","outputs":{"value":"number"}}`. Bind both with `UESGWorldFacts`. With `"when":"tick"` the value is asked for every beat, and the beat waits for it like any other input.

A definition has at most eight calculations with 16 inputs, 16 settings and 16 outputs each. A ticket may hold 32,768 characters and one reply 4,096.

## Native code

```cpp
static bool Strike(const FJsonObject& With, const FJsonObject& Settings, FJsonObject& Out)
{
    Out.SetNumberField(TEXT("damage"), -ESG::Num(With, TEXT("power")) * ESG::Num(Settings, TEXT("factor"), 1));
    return true;
}
ESG::Effects::RegisterFunction(TEXT("strike"), 1, &Strike, TEXT("damage:number"));
```

An amount calls it with `{"call":"strike","version":1,"with":{"power":{"attribute":"power","of":"origin"}},"settings":{"factor":2},"out":"damage"}`. False means that the result is unknown.

`RegisterComponent` adds a part with a memory, such as a counter of combos. A definition lists it in `components` with its `settings`. Its `Step` runs at every moment of the effect, for a blow with `hit` and for a beat with `changes`, before the reactions of that moment are chosen. A guard reads what was before the blow. `Migrate` brings a saved state of an earlier version up to date when the world opens. Register in `StartupModule`, use no engine object, clock or random number, and keep the state below 4,096 characters.

## Reactions by hand

The alarm delivers reactions. A host can still look at one with `effect_child`, hurry it with `effect_dispatch`, or supply what `effect_child_blocked` asked for:

```json
{"do":"effect_retry","child":"child_1","attempts":4,"reason":"provider_restored","inputs":{"bonus":3}}
```

A number that was captured already cannot be replaced. `effect_dispatch` with `"discard":true` and a `reason` drops the job. A settled child leaves its row at once, and its name answers `settled`. Jobs that wait for the host are kept up to 64 at a time.

## Suspended effects

Put an effect aside when nobody knows whether its last hit arrived, or when the actor behind it is gone for now:

```json
{"do":"effect_suspend","owner":"wolf","handle":"effect_4","revision":2,"recovery":"lost_4"}
```

Its values leave the owner and its time stands still, together with its planned controls. `effect_recover` brings it back with the same handle. If others went on in its group meanwhile, it joins their clock. Add a `delivery` for a beat that is due and unconfirmed. Then say with `effect_reconcile` whether it was `applied`, so it neither happens twice nor gets lost. `effect_discard` gives the effect up.

`effect_import` keeps an opaque `payload` of another version until the host sends `effect_recover` with a `migrated` definition, `ordinal`, `remaining` and `next_in_ms`. A row that cannot be read when a world opens is kept the same way and named in the report of `rule_open`.

`effect_unresolved` lists what waits. The payload stays private.

## Travelling

Mark a definition with `"travels":true`, and [declared travel](Transfer.md) takes its running effects along with their remaining time, their beat and the rests of actions. They leave the world that the character leaves, so nothing ends twice, and time runs only where the character is.

The body may come later than the luggage, in both worlds. Effects that give or take numbers wait for the attributes of their owner, and `attribute_add` puts them on. Their time goes on, a beat that finds nobody is over, and what never finds a body goes home as it came, minus the time that has passed. The same holds for an effect whose attribute or calendar the visited world does not have. `effect_arrive` counts them in `waiting` and names the reasons in `refused`. A character takes along at most 512 effects.

Whoever stayed behind counts as absent. A blessing that follows the power of a friend rests abroad and goes on at home, where it knows the friend again.

A project with a transfer of its own uses the two commands behind it. `effect_export` returns the running effects and rests of one owner as a packet, `effect_arrive` makes those of an owner in another world equal to it. Arriving with the same packet again changes nothing. Pass a `query` to both to choose what travels, `ids` to rename the people in it, and `"home":true` for the export and the arrival in the world where the character lives. Replaced effects start no reactions, and holds stay in the world that gave them. Effects of worn items and of [grant lists](Effects.md#auras-and-sets) do not travel, because the inventory and the place supply them.

## Cues

`shows` names what the screen does, once `on` a moment or for as long as the effect works with `"lasts":true`:

```json
{"cue":"impact","on":"ticked","only":"changed","amount":{"change":"health"},"absolute":true,
 "range":[0,10],"socket":"head","fallback":"world"}
```

`{"change":"health"}` is the settled change after guards and shields, for attributes with `"tells":true`. `{"group":1}` counts the stacks. `with` adds up to 32 named numbers. `range` turns the amount into a strength between 0 and 1, and `outside` lets it `go_on` or `skip`. `first` shows it once for a group, and the loop moves on when another member takes over.

Ask `effect_cues` for one viewer and one owner:

```json
{"do":"effect_cues","owner":"alice","generation":1,"after":27,"fields":["power","health"],
 "related_fields":{"bob":{"generation":2,"fields":["power"]}},"input_fields":{"sense":["public_bid"]}}
```

It returns the `loops` that should run now, the `impacts` after your cursor and the `watermark` for the next question. The host grants every attribute and input that a cue may reveal. A missing grant hides the whole cue. Leave out `after` when a player joins, so nothing of the past is played. `reset` means that the log no longer reaches back to your cursor.

[FESGEffectCueCursor](../Source/ExtendedSQLEffects/Public/ESGEffectCueCursor.h) does this bookkeeping for one viewer and one owner: `Begin` makes the question, `Accept` returns what to stop, start and update, and `Reset` ends everything when the permission is gone.

## Timers

`effect_view` carries absolute times, which is enough for icons and bars. For a single exact countdown under a slow connection use [FESGEffectTimer](../Source/ExtendedSQLEffects/Public/ESGEffectTimer.h). The host projects an anchor with `FESGEffectTimerAnchor::Project` after it has checked the viewer. The client binds it, feeds pairs of clock samples to `Observe` and shows `Remaining`. A displayed zero still waits for the server.

## Events

| Event | When |
| --- | --- |
| `effect_applied`, `effect_restored`, `effect_refreshed`, `effect_renewed`, `effect_amended`, `effect_migrated` | It began, came back, or got new time, numbers or rules. |
| `effect_held`, `effect_resumed`, `effect_control_skipped` | A hold began or ended, or a planned control had nothing to do. |
| `effect_expired`, `effect_removed`, `effect_retired`, then always `effect_ended` | Its time was over, somebody took it away, or its owner left for good. |
| `effect_tick`, `effect_tick_skipped`, `effect_hit_refused` | A beat, a silenced beat, one hit that did not arrive and why. |
| `effect_child_queued`, `_blocked`, `_delivered`, `_retrying`, `_failed`, `_exhausted`, `_discarded`, `_limit` | The way of a reaction. |
| `effect_refused` | A reaction, or one effect of an action, did not come about. `reason` says why. |
| `effect_waiting`, `effect_capture_due`, `effect_capture_retry`, `effect_capture_exhausted` | A missing input. |
| `effect_used`, `effect_use_cancelled` | An action. |
| `effect_label_added`, `effect_label_removed`, `effect_presence_changed`, `effects_ended_on_death`, `effect_suspended`, `effect_recovery_changed`, `effect_unstable`, `effect_cue` | As the names say. |

All of them carry the effect, owner, handle and generation, and those of an effect also `origin`, `source`, `stacks`, `level` and the action behind it. [Triggers](Triggers.md) and quests filter on these fields.

## Saved rows

Effects stores its rows in `rule_record` under the module `effects`, and counters in the header.

| Family | One row for each |
| --- | --- |
| `catalog`, `programs`, `actions` | Definition, former definition that somebody still uses, action. |
| `live` | Running effect: roles and their lives, times, holds, pinned numbers, revision of its definition. |
| `groups`, `owners`, `watches` | Indexes: members of a group, members and next deadline of an owner, who reads whom. |
| `controls`, `queue`, `descendants` | Planned control, waiting reaction, chain of reactions. |
| `prepared`, `unresolved`, `cooldowns`, `labels`, `sets`, `away`, `sessions` | Launch, suspended effect, rests of an owner, asserted labels, grant list, absent owner, visitor. |
| `arrivals` | Owner who has come with luggage: the last packet, and what still waits for a body. |
| `instant`, `dirty`, `chores`, `clocks` | What an unfinished moment, a full page, a command about very many effects and the calendars still need. |

The indexes follow from the running effects. A command that notices a missing row builds them again before it goes on. `rule_open` compares every one and names what it repaired in its `problems`: `index_repaired` for an index, `effect_lost` for an effect whose row is gone and whose values it takes back. An effect that nobody can read, for example because its former definition is missing, is put aside as `invalid_member` and waits among the [suspended ones](#suspended-effects). Effects and labels of somebody without attributes belong to the life that begins with `attribute_add`.

Rows of an earlier release are converted when the world opens, page by page, or by `effect_advance` in a project without an opening. Until then questions read a converted copy, `effect_define`, `effect_use_def` and `effect_rename` work, and other commands of a large world wait with `alarm_first`. A small world is converted by the first command that touches it. `rule_prune` removes settled records, expired launches, past rests and everything of owners who are gone.

A plan may run 256 inner calls and write 256 events. An effect has at most 64 entries in each list and 64 words, an application 64 inputs, a stack 128 members, and a formula multiplies at most three numbers that can change.
