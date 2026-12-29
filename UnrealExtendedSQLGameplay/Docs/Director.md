# Encounter Director

The director decides when something appears, how many may exist, where it stands and what happens when it is over. It keeps the books: who has which place, which limit is used, what was paid. The bodies themselves belong to your project. The state survives a crash at any point, and nothing is created or paid twice.

## A gate with one free place

```json
{"do":[
  {"do":"director_set_capacity","bucket":"venue","capacity":1},
  {"do":"director_start","source":"gate_a","threshold":3},
  {"do":"director_trigger","source":"gate_a","occurrence":"opening","amount":3},
  {"do":"director_reserve","source":"gate_a","revision":1,"fire":"fire_1","entry":"visitor","subject":"resident",
   "costs":{"venue":1},"sites":{"square":{"score":10,"safe":true},"hall":{"score":5,"safe":true}}}
]}
```

A **source** counts and fires. An **entry** is one assignment: a subject at a place, with its price. After the commit your project creates the body and confirms it:

```json
{"do":"director_confirm","source":"gate_a","entry":"visitor","generation":1,"delivery":1,
 "destination":"square","safe":true,"binding":"resident_4"}
```

| State of an entry | Meaning |
| --- | --- |
| `pending` | The place and the price are taken. Nothing stands there yet. |
| `dispatching`, `unresolved` | A body may exist. Only a lookup in the world can tell. |
| `live` | The body is bound to the entry. |
| `away` | Parked without a body, a place or a price. |
| `retired` | Over, with an outcome. |

All operations are for the host. Only `director_trigger` and the [permits](#how-many-and-who-is-next) also run in the plan that your host makes of a guest's decision, for example at a door. Times are world milliseconds. [Work that is due](HostWork.md) settles itself while the scope is watched, so no source needs a timer or a poll of its own. Without the alarm call `director_tick` until `more` is false. If its rewards or fires apply effects, settle the [due effects](EffectsHost.md) first, because the tick waits for them. A host with a schedule of its own can do one kind of it at a time: `director_poll` reads events, `director_advance` runs the clock of a source up to its stop, `director_expire` and `director_expire_permits` end holds and permits.

## Sources

`director_start` takes these fields. `director_define` stores the same ones under a name, and a source uses them with `base`.

| Field | Meaning |
| --- | --- |
| `threshold`, `chance` | How much progress makes one attempt, and its chance per million. The rest of the progress is kept. |
| `cooldown`, `during_cooldown` | Pause after a fire. Progress in it is lost, or saved with `count`. Each saved fire keeps the event that made it possible, with its player and its `child`. |
| `max_fires`, `backlog`, `attempts_per_pass` | Limits: fires in total, fires that wait for the host (256), attempts of one call (32). What is left follows with the next call. |
| `warning`, `marker` | Delay between the announcement and the fire, and the public name shown for it. |
| `event`, `filter` | Count committed events instead of direct triggers. A list accepts any of its values. |
| `interval`, `first`, `duration` | A clock of its own, its first tick and the end of the source. |
| `missed` | What a long pause does: `all` ticks one after another (default), `skip` to the last one, or `coalesce` their amounts into it. |
| `region` | `{"enter":10,"leave":15}` counts arrivals reported with `director_observe`. With `"forget":60000` somebody who was not observed for a minute has left. At most 128 are inside, and those not seen for a minute make room. |
| `pool`, `draws`, `pool_mode`, `replacement` | Weighted children. `start` draws them once, and only those count. `live` draws for every fire, and without `replacement` each child comes once before the pool is filled again. |
| `fill` | The source [fills its place by itself](#a-source-that-fills-its-place) at every tick. |
| `actions` | Plans that run when the warning is over, by child or `any`. A child of the pool without actions waits for the host. |
| `rewards` | Plans that run when a live entry ends, by outcome. |
| `intensity`, `curve` | Pressure in thousandths, now and over time. `director_set_intensity` changes it while the source runs. |
| `lifetime` | `durable`, `transient` for one host session, or `rebuildable` for habitats that park and wake. |
| `provider`, `version`, `catalog` | What the source needs to come back after a restart. |
| `roster_of`, `roster` | The group that this encounter is made for, and the revision of its members, by default the one of now. |
| `space` | The map or area of its places. Two spaces can use the same names. |
| `place`, `respawn` | `release` frees the place when the body stands. A harvested place stays empty until `respawn` is over. |
| `keep`, `visible` | `none` forgets finished entries at once. `host` refuses every question of a player. |
| `seed` | Repeatable draws. Without it nobody can compute them. |

Several regions, scenarios or difficulties can change a definition at the same time:

```json
{"do":"director_start","source":"gate_b","base":"patrol","replace":{"night":{"intensity":1500},"storm":{"warning":3000}}}
```

Two replacements with different values for one field are refused as `competing_replacement`. A running source keeps its copy when the definition changes.

A closed source can run again under its name, also in the same host session and after its record was cleaned away: pass the `revision` it has closed with. The new run starts from nothing, with its own luck, and continues with the next revision.

After somebody has joined or left the group in `roster_of`, nothing new is reserved or sent: `stale_roster`. Look at your plans again, then accept the people of now with `director_set_roster`.

`director_begin` starts the source of a definition under the name of that definition, for a trigger that need not know whether it runs already: `value` is false then, and nothing happens. `director_rename` gives a definition another name. Triggers and plans of all features follow, and so does the source that `director_begin` has started under its name. A source with a name of its own keeps that name.

Give every trigger its own `occurrence`. A repeated one returns the first answer, also after a restart and until the record is cleaned up. The names `timer_`, `ledger_` and `region_` are reserved.

## What a fire does

Every fire emits `encounter_scheduled` with its `due` time. Then there are three ways.

* With `actions` it runs by itself: `"actions":{"any":[{"do":"rule_change","owner":"@event.participant","key":"visits","amount":1}]}`. `@event.` names a field of the event or trigger that caused it, and `source`, `fire`, `child` and `due`. `@event.life` names this one fire and never comes back, for example for a roll. The plan runs as the issuer who started the source, with the rights of the host, also when a guest has caused it.
* With a `warning` and no actions the host hears `encounter_due` and reserves with `"fire":"fire_1"`.
* Otherwise the host reserves at once. `director_warnings` lists what still waits.

A refused plan stays with its reason, is tried again after 2, 4, 8 seconds and so on, and is reported once as `encounter_stuck`. After twelve tries only `director_resolve` runs it, or writes it off with `"forfeit":true`. Nothing else of the source waits for it.

The steps of `actions` and `rewards` are checked when the source starts, so a wrong or missing argument is refused there. One transaction holds 256 steps and 256 events. A plan that can never fit is refused as `action_budget`. With `rule_each` over a group the size is only known when it runs, so start another source for the rest of a large group.

Sources can start each other. After eight rounds from one cause the next event is set aside as `chain_limit`. An event with an unusable amount is set aside as well. `director_read` shows both under `skipped`, and the others go on. When events are gone before a source could read them, for example because an operator removed its reader, it starts again behind the gap and reports `encounter_gap` with `from` and `to`.

A stop comes after everything that happened before it, however long the frame was: events that nobody has read yet, ticks and due fires. That holds for the end of a `duration`, for `director_advance`, for a `director_stop` by hand and for a source whose host never came back. A tick at exactly the stop time belongs to the stop. A refused fire outlives its source, is tried again and stays in `director_warnings`. Fires that were announced and are not due yet are given up, and `dropped` says how many.

## A source that fills its place

With `fill` nobody has to plan who comes. Every tick of `interval` brings at most one, as long as there is less than there should be:

```json
{"do":"director_define","definition":"harbour","revision":0,"provider":"bodies","version":1,"interval":3000,"duration":90000,"missed":"skip",
 "curve":[{"at":0,"value":600},{"at":40000,"value":1600}],
 "fill":{"target":6,"each":350,"group":"party","load":9,"heads":6,"rest":4000,"ahead":1000,"safe":2,
  "mix":{"wolf":{"subject":"brine_wolf","weight":3.7,"cost":2,"stays":17000},"warden":{"subject":"tide_warden","cost":5,"cap":1,"minimum":1300}},
  "sites":{"pier":{"score":95},"steps":{"score":82}}}}
```

| Field | Meaning |
| --- | --- |
| `target`, `each`, `group` | How much should be there for one player, and how many thousandths more for every further member of the group. The intensity of the moment scales it. |
| `difficulty` | A fact of the world in thousandths, for example 700 for a calm game and 1400 for a rough one. So much more should be there, and so much sooner comes the next one. It is read when the source starts. Without a value it is 1000. |
| `load`, `heads` | Never more than this in all, by cost and by number |
| `mix` | Who comes into question: `subject`, `weight`, `cost`, `cap` for how many of them at once, `minimum` for the intensity from which on they come, and `stays` for the time that one stays, a quarter less or more. Whoever is there already comes less often. |
| `sites`, `kind` | Where they arrive, with a `score` and `cells`. A place `rest`s after each arrival. With `"place":"release"` in the definition it is free again as soon as the body stands, otherwise only when the body has left. |
| `safe` | No place that is closer to a player than this. The level answers with [the fact](Extensions.md#ask-the-host-about-the-world) `player_distance`, version 1, for the place. |
| `ahead` | An arrival is announced so many milliseconds before the body may appear |

`director_fill` does one such step by hand and says in `reason` why nobody came: `enough`, `full`, `no_place` or `closed`. The entries carry their `member` of the mix, their `load`, and `ready` and `leaves` when they are announced or go by themselves. One whose time is over ends with the outcome `left`. A plan of your own can use the same three: `director_reserve` takes `load`, `ahead` and `stays`.

## Places

Every site carries what the host sees there now. `safe` is needed. `occupied`, `forbidden`, `protected` or `in_range:false` exclude it. `kind` decides the rest: `logical` needs nothing more, `air` needs `loaded`, `reachable` and `clear`, `ground` also needs `terrain`. The highest `score` wins, then the name. `cells` claims more places for a large body. `fallback` adds up to seven further stages, `checks` limits the work, and `director_query` asks without taking anything.

A ground place that is not loaded yet can be held with `hold_ms`. The deadline owns its tick: from then on the hold is over, its whole group with it.

`director_redirect` moves a pending entry to another place and gives it a new `delivery`, so an old answer cannot confirm it.

## Bodies

Register a provider for the bodies of your game, and let the host driver do the rest:

```cpp
FESGEncounterProvider Provider;
Provider.Version = 1;
Provider.Kinds = {TEXT("ground")};
Provider.Capture = [](const FESGEncounterEntry& E, FESGPlaceFacts& Facts) { return LookAt(E.Destination, Facts); };
Provider.Realize = [](const FESGEncounterEntry& E, TFunction<void(FESGEncounterBody)> Reply) { Pool.Spawn(E.Subject, E.Destination, E.DeliveryKey(), MoveTemp(Reply)); };
Provider.Lookup = [](const FESGEncounterEntry& E, TFunction<void(EESGLookup, FESGEncounterBody)> Reply) { Pool.Find(E.DeliveryKey(), MoveTemp(Reply)); };
Provider.Release = [](const FESGEncounterEntry&, const FESGEncounterBody& Body) { Pool.Return(Body.Binding, Body.Generation); };
Handle = FESGEncounterProvider::Register(TEXT("residents"), MoveTemp(Provider));

Host = FESGEncounterHost::Start(Session, TEXT("town"), HostSessionId);
Host->Retire(TEXT("visitor"), TEXT("defeated"), TEXT("ada"));
```

The [driver](../Source/ExtendedSQLDirector/Public/ESGDirectorProvider.h) serves the sources that name a provider. It delivers pending entries, tries another place when one has become unsafe, starts the members of a group together, asks `Lookup` about deliveries that a crash has interrupted, gives live entries of a saved world a body again and releases the bodies of entries that are over. It works only when encounters change, and only on the changed ones, which it reads through `director_look`. The orders of a large wave share transactions, at most 64 new bodies start at once, and a provider may answer over several frames. `OnProblem` tells once per reason what needs the project.

`Lookup` is what prevents doubles. Store `DeliveryKey()` on the body when you create it. `Unknown` is an honest answer: the entry waits, and nothing is created.

Without the driver use the operations: `director_dispatch` before you create a body, then `director_confirm`, or `director_reconcile` with `found`, `missing` or `unknown`. `director_rebind` gives a live entry a new body. A reused `binding` needs a higher `binding_generation`.

## How an entry ends

`director_retire` takes an `outcome`. The price and the place are free again, and the `rewards` of that outcome run. `@event.entry`, `@event.life`, `@event.by`, `@event.participant`, `@event.subject`, `@event.destination` and the fields of the causing event are available, so every enemy can roll its own loot:

```json
"rewards":{"slain":[{"do":"loot_roll","roll":"@event.life","table":"wolf"}]}
```

The name of an entry can be used again, its `life` never comes back. A reward that repeats the roll of a name used before is refused as `duplicate_grant` and stays owed.

`by` names the player who earned it, and the reward runs as that player with the rights of the host: `"outcome":"slain","by":"ada"` rolls the wolf's table for ada, with ada's own patience and bags. Without `by` it runs as the issuer of the plan that ends the entry.

A reward that is refused, for example by a full bag, does not keep the dead alive. It is owed, tried again later, listed by `director_pending` with `"state":"owed"`, and paid or written off with `director_pay`. The outcomes `cancelled` and `expired` never pay. An `outcome_id` stores the answer for a retry.

`director_transfer` hands a live entry to another source at another price. Only what it costs more needs room. A place that is `harvested` stays empty for the source that it came from until its `respawn` is over. Without `respawn` it stays empty for good in a `rebuildable` source, and is free at once in the others. `director_park` and `director_wake` belong to `rebuildable` sources.

`director_stop` closes a source. What is not in the world yet is cancelled, survivors stay until somebody ends or takes them, also when their provider is missing. At most 100 entries end in one call. With `more` the rest follows by itself, and nothing new is admitted meanwhile.

## Groups

```json
{"do":"director_reserve_group","source":"siege","revision":1,"group":"squad","minimum":2,"members":[
  {"entry":"captain","subject":"captain","sites":{"hill":{"safe":true}},"costs":{"field":2}},
  {"entry":"archer","subject":"archer","sites":{"tower":{"safe":true}},"costs":{"field":1},"optional":true}]}
```

Required members come together or not at all. Optional ones join in the authored order while there is room, and `left_out` says why the others did not. `director_dispatch_group` and `director_confirm_group` take the same step for all, `director_cancel_group` gives back what has not been sent. A member that another source has taken over does not belong to the group any more.

`director_wave` composes the group itself from `composition`: `fixed` counts, `scaled` by `difficulty` and `party` in thousandths, or `each` for one per participant. `slots` holds one place query per member, and `director_plan` with the same input shows the result first.

## How many, and who is next

`director_set_capacity` sets a limit. Every reservation lists its `costs`, and all of them must fit. Without costs there is no limit. A smaller capacity lets the present ones drain. `director_remove_capacity` takes an unused limit away, for example the one of a player who has left for good.

`director_plan` fills a population up to `target`, multiplied by the pressure of the source:

```json
{"do":"director_plan","source":"danger","bucket":"field","participant":"ada","occurrence":"refill_7","target":4.2,
 "mix":{"archer":{"subject":"archer","weight":3.7,"cost":2,"cap":3},"wolf":{"subject":"wolf","weight":1,"cost":1}}}
```

A weight counts less for each copy that this participant already has: it is divided by (1 + copies)². `cap`, `minimum` pressure, `eligible`, `chance`, `subject_chance`, `min`, `max` and `scale` narrow the choice. Weights go up to 30,000. Reserve the answer in the same plan.

`director_admit` gives one place to one of many contenders: the earliest `due`, then the highest `priority`, then in turn. A contender whose plan does not work any more is skipped and named.

A permit is a short hold on an action, not on a body: set the capacity with `"permit":true`, then use `director_acquire_permit` with a `ttl`. With `lane` and `candidates` the holders of each priority take turns, however often a higher priority comes in between. `director_transfer_permit` and `director_release_permit` need the `fence` of the present holder. `"lifetime":"transient"` ends all permits of that limit with the host session. `director_permits` lists the holders, and `director_fits` asks whether a price fits.

## After a restart

When the world [opens](HostWork.md#open-a-saved-world), charges and places are compared with the entries and repaired. Transient sources end. Deliveries under way become `unresolved`. A source with a `session` rests: it counts events but starts nothing until its host is back.

```json
{"do":"director_restore","source":"fair","previous":"spring","session":"summer","revision":1,"provider":"residents","version":2}
```

The driver does this for you. Every start of the host needs a new session ID. A provider or catalog that does not match suspends the source. Then only `director_stop` and `director_migrate` work, or the same `director_restore` again when the provider has come. The driver notices that by itself. [New definitions during play](HostWork.md#open-a-saved-world) end nothing: the host is the same, and its sources go on. `director_migrate` renames subjects and children, also in waiting fires and where quests and triggers name them, and pins the new catalog. If a transient source has left a body behind, `director_reconcile` answers `cleanup_required`. Remove exactly that body, then report `missing`.

`director_sources`, `director_pending`, `director_warnings` and `director_permits` rebuild a host's memory page by page: pass `next` as `after`.

[Cleaning up](HostWork.md#clean-up) removes finished entries, groups, bindings, answers and closed sources. Owed rewards, refused fires and everything a running entry needs stay. For hordes set `"keep":"none"`, so finished enemies leave at once. Only the last generation of each `binding` stays until the next cleaning, so use the names of a pool again.

## What players see

```json
{"do":"director_publish","source":"fair","visibility":0,"viewers":{"ada":"participant","bo":"spectator"}}
```

This replaces the whole audience. `director_encounters` is the view for a player's screen: every announced encounter of that player with its state and the number of live entries, and for a participant the `marker` and the `due` time of the next fire. `director_view` answers for one source. Places, draws, payloads and bindings never leave the host.

Conditions of authored content can ask `director_load`, `director_capacity`, `director_fits` and `director_ready`. Mark a limit or a source with `"visible":"host"` to refuse players.

## Tests

`UnrealExtendedSQLGameplay.Director` holds the native tests, `UnrealExtendedSQLGameplay.Played.director` plays the cases under `Tests/Scenarios/director`. They use facts supplied by the test. Measure real terrain, pools and frame times in your own project.
