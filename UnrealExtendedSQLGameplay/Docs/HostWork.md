# Work of the host

Four kinds of work happen without a player: opening a saved world, settling what becomes due, following up changes, and cleaning.

## One call for a running world

```cpp
Alarms = GameInstance->GetSubsystem<UESGAlarmSubsystem>();
Alarms->WatchGameplayScope(TEXT("trial"), TEXT("forge"), TEXT("alarm"), TEXT("catalog_12"));
```

Install definitions of your own first, then call **Watch Gameplay Scope** once on the host. Those of the [Gameplay editor](Content.md) need no plan: they lie in the catalog of the profile, and the scope takes them from there when it opens. It also works from `Config/DefaultGame.ini`:

```ini
[/Script/ExtendedSQLRules.ESGAlarmSubsystem]
+Bindings=(Profile="trial",Scope="forge",Issuer="alarm",Catalog="catalog_12")
```

It opens the scope, sleeps until the first deadline of any enabled feature and settles it in small transactions. It follows the profile when it closes and opens again. The host only has to advance the world clock of the session. No feature needs a timer of its own.

A feature that cannot settle its work is reported through **On Gameplay Wake Stalled** and tried again, less and less often. It never stops the others. An idle scope writes nothing. **Next Gameplay Wake** tells the next deadline.

Without the subsystem use `FESGAlarm::Start` for one open session. Tests and tools can call `rule_open`, `rule_wake` and the operations of each feature themselves.

## Open a saved world

`rule_open` runs what each feature has to do before anyone plays. First it installs and renames the [definitions of the editor](Content.md#what-happens-when-a-world-opens) that are new or have changed, if the profile has any. Then the features adopt changed definitions, end what does not outlive a session and release leases of a host that is gone. It works page by page and continues after a crash. Until it is done, other plans of the scope answer `world_not_ready` without storing anything, so the same request can come again.

**On Gameplay Scope Opened** delivers a report. `problems` lists records that a feature could not repair, with feature, record and reason. They stay untouched, and the world opens without them. `content` counts what was done with the definitions of the editor. `feature_missing` names a feature whose rows are in the save but which this build does not load. Its rows are kept, and its event readers no longer hold back the scope.

No world stays closed because of its size. The alarm takes smaller pages when one does not fit into a commit or into the scope. If a single piece does not fit either, it sends a page with `limit` 0. That one begins the session and is all that a feature without work needs. The features that have opened can be cleaned then, as far as `KeepFinishedMs` allows, and the page is tried again. If that has not helped, the next page has `give_up` with the reason: the feature that stands there keeps its rows as they are and is listed in `problems`, for example with `scope_too_large`, and the others go on. As soon as cleaning has made room, the alarm opens the world once more, and that feature gets a second chance. The players notice nothing, as with new definitions. A feature that still finds work after 65,536 pieces is closed with `no_end`. `rule_prune` and `rule_usage` run while a world opens, so a host without the alarm can do the same.

To install new definitions while the game runs, install them and call **Watch Gameplay Scope** again with another catalog name. Every feature looks at its rows once more and adopts what has changed. The players keep their seats, talks and holds, because the same process still holds the world open. A restart ends them. `new_host` in the report tells both cases apart, and a native feature asks `ESG::Opening::IsNewHost`.

### Worlds of version 0.6

A world of version 0.6 opens like any other, and its plans mean what they meant. Keep a copy if you still need it with the earlier build, which [refuses](Storage.md) the world after the first change. Some things that were refused are possible now:

* The host opens loot for another player with `owner`. A guest still opens only the own.
* A question about a progression track that nobody has opened answers for an empty one instead of `track_unavailable`.
* One upgrade can wrap or replace two steps of an action that lie in each other. The inner one comes first.
* A rule or question of the project can be called without its `version`. Then the newest one answers. Inside of another definition the version is still needed.
* The host can use an [action](Effects.md#actions) without its `version`. The intent of a player still names it.

New counters begin with the update: how often somebody has [opened a table](Loot.md), and how often a registered event [ever happened](Rules.md) for the whole world.

In Simulation a shift that somebody has not taken no longer cuts the present activity short when it ends, so the next decision of that person can come later than it would have.

### Worlds of version 0.5

A world of version 0.5 opens like any other. Keep a copy if you still need it with the earlier build, which [refuses](Storage.md) the world after the first change.

* Every operation knows its fields now. A new plan with a misspelled one is refused as `unknown_argument_x`, where version 0.5 ignored it. Steps that the save has kept for later, such as those of a job, an offer or a reward, run as before.
* Open menus, held inputs and other connections end with the old host, as after every restart. Each player comes back with the call that the feature has for it.
* Jobs, offers and rewards draw other numbers than they would have drawn in version 0.5, because a name that is used again must not repeat its luck. What was drawn already stays.
* An operation that belongs to the host is refused as `host_only` in the plan of a guest, whatever reason the feature gave before.

The features say the rest: [Items](Items.md#coming-from-an-earlier-release), [Dialogue](Dialogue.md#saves-and-new-versions), [Quests](Quests.md#coming-from-an-earlier-version), [Dynamic Actions](DynamicActions.md#coming-from-an-earlier-release), [Interactions](Interactions.md#coming-from-version-05), [Scenarios](Scenarios.md#coming-from-version-05) and [Simulation](Simulation.md#when-a-saved-world-opens).

## Rename content that people have saved

A new ID for an item, an effect or a fact has to reach every place that wrote the old one down. Rename it with the operation of the feature that owns it, for example `item_migrate`. That feature moves its own rows and then calls `rule_rename`, which follows the old ID through all others: plans for later, filters, orders and the progress of triggers, quests, offers, unpaid prizes, totals, [traits](Traits.md) and the kept events that a trigger may not have read yet. Everything happens in one transaction, however many rows it is, if the profile gives a plan of the host [enough steps](Storage.md).

```json
{"do":"rule_rename","kind":"fact","from":"trust","to":"friendship"}
```

Rules owns facts, words, event types and settings, so this is the whole rename for one of them. A word is a fact with a text and has the kind `fact` too. A trigger gets another name with [`rule_trigger_rename`](Triggers.md). For content of a project call it yourself after your own rows. `kind` stands for the fields that name such content: `item`, `items` and `item_id` for an item, also at the end of a path such as `payload.item`, and a word that is called like that. Change the definitions that you install in the same step.

Before you take a definition away, ask who still needs it. `rule_uses` answers with the number of records in `value` and names up to 32 of them in `places`, such as `loot/tables/chest`. They are the same ones that a new name would reach, without the definition itself and what has happened. A native feature that removes content of its own asks the same and refuses.

```json
{"do":"rule_uses","kind":"item","id":"crown"}
```

An event with a `subject` needs one word more. For a type of `rule_register_event` its `subject_kind` says what the subject is. A native feature writes the kind behind the name in `DeclareEvents`, for example `quest_done:quest`. Then a filter such as `{"event":"quest_done","filter":{"subject":"first_brew"}}` follows a renamed quest too. If a native feature keeps an ID in a field with another name, or in a list by name, `DeclareNames` says so, for example `asset:item`. With `currency:fact|item` the field can name either of them, and it means the item as long as no fact of this name is declared. The stored answers of earlier requests keep the old name. Evidence that comes a second time is still recognized, with the old name as well as with the new one. Whoever is away meanwhile [comes home to the new names](Transfer.md#new-names-during-a-journey).

## Clean up

A scope is read as a whole and has a row limit, 8,192 in the shipped profile. Definitions, records of open work, unpaid claims and live grants never leave by themselves. Finished ones stay until you say so:

```json
{"do":"rule_prune","before":86400000,"limit":256}
```

This removes what ended before that world time, over all features, at most `limit` records at once. Repeat it while `more` is true. Or set `KeepFinishedMs` in **Watch Gameplay Scope**, and the alarm does it about once a minute while nothing is due, and at once when due work finds the scope full. `rule_usage` counts the rows by feature and family (`value`, `limit`) and the size of the whole scope (`bytes`, `byte_limit`), so a host can clean or warn in time. A scope is full when it reaches either limit, 8,192 rows or 4 MB in the shipped profile. The last 16 rows and 64 KB are kept for opening and cleaning. A plan that needs more room is refused with `scope_too_large`, and one that does not make a full scope larger still runs.

A save of version 0.5 has no time for what was finished there. Such records count as finished at the moment when the first cleaning finds them.

Stored answers lie outside the scope. `ESG::ForgetReceipts` deletes old answers of one issuer up to a scope revision. The same request would then run as new work, so keep answers as long as their sender may still repeat them. With `ESG::Occurrences` as the issuer it deletes the marks that keep an occurrence of `rule_note` from counting twice. Requests of the alarm store no answer at all (`FESGRequest::bTransient`).

## For the author of a feature

Register everything in `StartupModule` and remove it in `ShutdownModule`.

| Interface | Use |
| --- | --- |
| `ESG::RegisterAlarm` | `Next` returns the earliest deadline from the rows, or -1. For work that is already due return the time since when, never the present, so the alarm can see that a wake does not get on. `Plan` returns the operation that settles up to `limit` pieces. If something else that is due has to come first, refuse with `alarm_first`. Then the other features go first, and it does not count as a failure. |
| `ESG::Opening::Register` | One page of opening work. Find the place in the rows, take from the budget, set `bMore` while something is left. |
| `ESG::RegisterFollowUp` | Runs at the end of a plan that changed a watched feature, or any feature for `*`, inside its transaction. `Context.Found` holds the rows before the plan. If it watches `attributes` or everything, let `Concerns` say for which owners a new amount matters. All others keep the quick settlement of many hits. After `effect_advance` both may run on the SQL worker. They use the context and nothing else: no object of the game, and `Context.Authority` is not set there. |
| `ESG::Retention::Register` | Drops finished records older than the given time. |
| `FESGContext::DeclareEvents` | The events that your operations emit. Authored events cannot use these names. `bread_baked=item*loaves` says that the field `item` is the subject of this event and `loaves` its amount, and `bread_baked:bread=item` that the subject is the ID of a bread. |
| `ESG::RegisterPortable` | What a character [takes along](Transfer.md#declare-what-travels) to another world. |

Settle independent things each in `Context.Attempt`. A refusal undoes only that part and returns the reason. Put the record that failed aside with the reason and try again later, so one bad record never holds the clock of the others. `ESG::IsNotNow` tells a refusal of the work from one that only means "later": the page is full, or effects that are due come first. Then leave the record alone and end the page. Use `Context.Random` for a roll that belongs to a request: it repeats for a retry and cannot be predicted by a guest. Use `Context.RandomOf` for one that belongs to a thing, such as the content of a chest: whoever asks and however often, a try that was refused gives the same again. Its key holds the generation of the thing.

Steps that an author has written run with the rights of the host, also when the decision of a guest causes them. Take the restriction off for them alone with `TGuardValue<bool> Author(Context.bResolvedIntent, false)`, after everything that the guest has sent was checked. Run them with the person whom they are for as `Context.Issuer`, or a step without `owner` pays the alarm.
