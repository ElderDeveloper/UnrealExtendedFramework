# Scenarios

Enable `scenarios`. The module runs missions, matches, dungeons, races and tournaments: who takes part, in which phase the run is, what the members carry, who won, and what is paid at the end. It needs only Rules. Your project spawns the world, moves the pawns and reports what happened.

```json
{"do":[
  {"do":"scenario_define","definition":"raid","revision":0,"seats":4,"first":"scout","income":[{"do":"rule_change","key":"gold","amount":10}],
   "phases":{
     "scout":{"branches":{"east":1,"west":2},"required":1,"duration":600000,
              "edges":[{"id":"found","to":"boss"},{"id":"too_late","on":"expired","end":"failure"}]},
     "boss":{"branches":{"defeated":3},"edges":[{"id":"won","end":"success"},{"id":"lost","on":"failure","end":"failure"}]}}},
  {"do":"scenario_create","run":"run_1","definition":"raid"},
  {"do":"scenario_join","run":"run_1","participant":"pilot","roster":1},
  {"do":"scenario_ready","run":"run_1","participant":"pilot","roster":2},
  {"do":"scenario_start","run":"run_1","roster":2},
  {"do":"scenario_evidence","run":"run_1","fork":"scout","branch":"east","attempt":1,"cause":1,"success":true}
]}
```

The run is now in the phase `boss`. When the boss falls, or after three failed attempts, the run ends and the next wake of the alarm settles it.

## Definitions

A run keeps the definition that it was created with, even when `scenario_define` replaces it later. `scenario_create` can also carry every field itself, without a shared definition.

| Field | Meaning |
| --- | --- |
| `seats`, `quorum`, `teams` | Places, members needed to begin, and teams such as `{"red":{"max":4,"min":2}}`. |
| `admission`, `cleanup`, `income`, `rollover`, `compensation`, `resumed` | Steps at the start, at the end, only on success, last on success, when a lobby is cancelled, and after a checkpoint was loaded. |
| `phases`, `first` | The phases and the one that opens at the start. |
| `exit` | What the way out needs: `{"forks":["find","record"],"required":3,"credit":true}`. With `{"closed":true}` nobody leaves before the end, which brings them home. |
| `providers` | Systems that must be there in this version, by name or by what they offer, for example `{"quest":4}`. See [Providers](#providers). |
| `trial_ms` | A race against the clock for one seat. End it with `scenario_finish_trial`. |
| `destination`, `load_ms`, `first_ms`, `home` | Travel before the start, its time limits, and where members go afterwards. |
| `late_phase` | Members may join during the run, in this phase. |
| `quote` | A revision of the price that every member has to agree to. |
| `gather_ms` | The time to meet in the lobby. When it is over the run begins with those who are ready, or is called off if they are fewer than the `quorum`. When everybody is ready before, start it yourself. |
| `too_few` | A way for the few who are ready when they are fewer than the `quorum`: `{"to":"harbour"}` or `{"end":"failure","actions":[...]}`. Nobody at all still calls the run off. |
| `lives` | How many lives a member has. Whoever falls in the last one is out and cannot be revived. |
| `loses` | What a member who does not come home loses of the cargo: `all` (default), `half` or `none` |
| `hand_over` | Steps that give goods to their owner after the run, for example `item_give` with `@run.player`, `@run.asset` and `@run.count`. A full bag leaves them to be [claimed](#cargo) later. |
| `grace_ms`, `reopen_ms`, `hold_ms`, `return_ms` | How long a seat waits after a lost connection (30 seconds), after the world was opened (5 minutes) and in the lobby, and how long a way home stays open (7 days). |
| `last_member`, `empty_ms` | What happens when nobody is left: `wait` (the default), end when all have left (`empty`), or also when all are down (`down`). `fails` is like `down`, but the open phase is lost first, whatever attempts it still has, and the run goes along its `failure` edge if it has one. A crew that got out through the exit has won. |
| `fallen` | Whoever is down but not out when the run succeeds is `lost` (the default) or comes `home` with the others, with everything they carry |
| `team_short` | A team below its minimum: `wait`, `forfeit` that team, or `fail` the run. |
| `offline` | After the world was opened the clocks `run`, or `pause` until the first member is back. |
| `roster_visible`, `progress_visible` | Whom and which phases a member sees: `all`, the own `team` with shared phases (the default), or only what is for `self`. |

A definition that gets another ID names the old one with `was`. Running runs and the plans of other features follow. `scenario_inspect` without a run lists the definitions with the `revision` that `scenario_define` asks for. A definition that content of another feature still names cannot be closed.

Mistakes are found when the definition is stored, with their place: unknown steps, arguments, names and fields, a step without a required argument, an edge to nowhere, a loop without an end, places that do not suffice, an exit that names no phase, or teams that need more members than there are seats. `unreachable` in the answer lists phases that nothing leads to. A project action (`custom_…`) has to be installed when a run is created.

Steps can name `@run.id`, `@run.epoch`, `@run.leader`, `@run.leader_player`, and where they exist `@run.fork`, `@run.phase`, `@run.visit`, `@run.sequence`, `@run.participant`, `@run.player`, `@run.lot`, `@run.asset`, `@run.count`, `@run.amount`, `@run.choice`, `@run.winner`. A step of a definition that names no owner means the member who acts, or the leader when the host or the alarm runs it. When nobody is connected any more it is the one who led last. A reward, a tournament or a phase inside a step has names of its own for its steps, such as `@run.player` for each recipient.

## Lobby, travel and start

`scenario_join` takes a seat, `scenario_ready` agrees to the present roster and quote, and `scenario_start` begins. Every change of the roster needs new consent. What a seat reserves (`reserve`) comes back with its `release` steps when the player leaves, when the hold runs out or when the run is cancelled. `scenario_cancel` closes a lobby in pages, so 64 seats are no problem. A full bag keeps its own refund open and stops nobody else. A lobby that everybody has left is cancelled, unless its definition says `"last_member":"wait"`.

With a `destination` call `scenario_prepare`, stream the level, and report each player with `scenario_arrive`. The loading clock is yours: pass `elapsed` milliseconds that also run while the game is paused. `scenario_start` begins when all have arrived, or at the limit with a quorum. Without one the run is cancelled and everything is given back. A seat is kept while the crew is loading, also when the travel drops the connection. Whoever is still loading when the others begin may arrive later or turn back. A member who joins a running mission with `"loading":true` stands only after `scenario_arrive`.

A spectator (`"role":"spectator"`) needs no seat and no consent, can come at any time, and can only look.

## Members

`scenario_member` changes one member: `fall`, `revive`, `disconnect`, `reconnect`, `forfeit`, `extract`, `withdraw`, `team`, `lead`. The host reports falls and connections. A guest may only reconnect, extract, withdraw and hand over the own lead. A connection that does not return in time forfeits by itself. In the lobby only `team`, `lead`, `disconnect` and `reconnect` are possible. After a final result the same player needs a new participant ID.

## Phases

A phase is a set of `branches` with a number of attempts each. It succeeds when `required` branches succeeded, and fails as soon as that is impossible. Each entry is a new fork, `scout`, then `scout_2`, up to `visits`. Report results with `scenario_evidence`: branch, attempt, success and `cause`, your sequence number of the moment when it happened. A late report counts if its cause and `at` lie before the deadline.

* Edges leave a phase on `success`, `failure`, `expired` or `any`, or as soon as one `branch` is done. The one with the earliest cause wins, then the lowest `priority`, then the ID. `when` is a condition, `actions` are its steps, and it leads `to` a phase or to an `end`. A `chance` in the condition is drawn once for each visit.
* A result stands as soon as the evidence is certain. The steps that follow and the next phase happen together. If one of them is refused, for example because a bag is full, `phase_waiting` tells why, and the alarm tries again.
* If no edge passes, the phase does `otherwise`: `fail`, `wait` for `scenario_advance`, or a phase.
* If several systems report results, name them in `waits_for` and let each one tell with `scenario_cursor` how far it has reported: `through` a sequence and `at` a time. The run decides nothing that an earlier report could still change.
* `phase_waiting` also tells that a provider is missing or has not reported, that a condition has no answer yet, or that no edge passes. `scenario_advance` looks at it again.
* When the time is over the alarm closes the phase. `drain` leaves some milliseconds for late reports. The host can do the same with `seal`, `timeout` and `drained`.
* `needs` and `sites` choose a place for every branch, with tags, scores, alternatives and room. The choice follows the `seed` and is stored.
* With `"scope":"member"` or `"team"` everybody has to do it. Each member or team has a copy of the branches, and the evidence names it with `participant` or `team`. The phase succeeds when all have succeeded, or as many as `subjects` says. `on_success` and `on_failure` then run for each one, with `@run.participant`, `@run.player` or `@run.team`. The steps of an edge run once. Whoever leaves no longer counts, and whoever joins gets a copy too.
* The second visit of `wave` is the fork `wave_2`. Another phase cannot have that name.

**A phase that needs no code.** These fields of a phase that everybody shares spare the host its reports:

| Field | Meaning |
| --- | --- |
| `proofs` | Which branches `scenario_prove` may report, `{"west":{"count":2}}`. `count` is how much it takes, and with `"anyone":true` nobody in particular has to do it. `{"west":{"parts":{"seen":{"count":2},"bell":{"count":1}}}}` takes several things, all of them. A proof then names its `part`. |
| `crew` | Which teams go to a branch, `{"north":["helm"]}`. Only their members can prove it. |
| `finds` | What lies there, `{"north":{"asset":"blue_pearl","count":3}}`. Whoever has proved the branch carries it as [cargo](#cargo) and has it when the run has succeeded. |
| `rounds`, `on_round` | The same branches so many times, each with all attempts and the whole `duration`. The last one decides. `on_round` runs at the beginning of each, `@run.round` is its number and `@run.draw` a name that no other round of the run has. The event is `phase_round`. |
| `enough` | For a phase of `member` or `team`: so many of them are enough when the time is over |
| `present` | A meeting. It is won as soon as so many members stand, and nobody has to report it. |
| `goes_home` | The way out for all. When the phase is won everybody who stands is out, with everything they carry. |

```json
{"do":"scenario_prove","definition":"first_voyage","phase":"survey","branch":"west","amount":1}
```

It counts in every run of this definition in which the player who sends the plan stands and whose phase is open, and `count` says in how many. So a [trigger](Triggers.md) can send it for every sighting without knowing about runs. `"success":false` costs an attempt. In a phase for every member a proof counts for the member who sends it. What `world` sends, for example a bell that a [schedule](Scheduling.md) rings, counts in every run.

Without `phases` open each fork yourself with `scenario_fork`. It has the same fields and runs `on_success` or `on_failure`. With `"auto":true` the alarm closes it when its time is over, otherwise the host does.

`scenario_pause` stops every clock of a run: phases, rounds, offers, a trial, and the time to come back after a lost connection. `scenario_seal` ends the input at a sequence, and `scenario_settle` then waits until every provider has reported up to it.

## Providers

A provider is a system that a run depends on, such as quests, spawns or a bank. The host installs it once per world with `scenario_provider`:

```json
{"do":"scenario_provider","provider":"raid_spawns","version":3,"capabilities":{"spawns":2},
 "on_checkpoint":[{"do":"rule_change","key":"saved","amount":1}],
 "on_restore":[{"do":"rule_change","key":"loaded","amount":1}],
 "on_end":[{"do":"rule_change","key":"finished","amount":1}]}
```

A definition asks for the provider or for something that it offers: `"providers":{"spawns":2}`. So another project can bring its own system without a change of the definition. A run cannot start while one is missing, and nothing is paid. If one gets lost later (`"missing":true`), the run waits with its decisions until it or a replacement is back.

* `on_checkpoint` and `on_restore` belong to the checkpoint. If one is refused, so is the checkpoint. After a resume the providers go back first, then `resumed` runs.
* `on_end` runs once when the run is over, also after a cancellation, and always last. Stop or take back what is still open. `@run.state` is `closed` or `cancelled`. A provider that is missing at that moment is not told.
* A step without an owner means the `owner` of the provider, by default the provider itself.
* `cost` tells how many steps its longest list takes, if that is more than the list shows. A run whose end needs more than 160 steps with all its providers does not start.

## Checkpoints and new versions

`scenario_checkpoint` stores the open phases. With `resume` and the `number` it returns to them: open attempts begin again and get back the time they had left. The answer has a new `epoch`. Name it in every later command. Commands of the time before are refused.

* What was won stays won. A phase that was lost since the checkpoint opens again if the run has not gone on from it. So a crew gets another try at the last boss, and an end that this loss or the last member has caused is taken back.
* A phase that the run entered after the checkpoint begins again with all of its time.
* Every list of steps runs once for a phase, also in a second try. Nothing is paid twice.

To move a run to a new version pass `to_version`, with `rename` for branches, `phases` for phase names, `adopt` to take the present shared definition, and `extend_ms` for more time. With `adopt` the run keeps its seed and the fields that `scenario_create` gave it beside the definition.

## Cargo

`scenario_lot` records what a member carries, with its origin, its owner and the one who benefits. `scenario_move_lot` splits, merges, packs, equips, consumes, transfers and recovers, with the `inventory` revision of the run. A rescuer carries the goods, and they still belong to the one who lost them. A trade, or loot that your rules allow, gives them away with `"gains":"receiver"`. `scenario_craft` turns parts of lots into a new one that remembers its origins.

When a member leaves through the exit, cargo becomes `claimable`, borrowed things `return_due` and temporary ones end. Personal gear in the hands of a comrade becomes `claimable` for its owner, whatever happens to the comrade. Hand them over with `scenario_claim_lot` and `scenario_return_lot`, each once, in the plan that fills the bag. After a fall `scenario_reveal` shows what was lost.

A character who visits another world takes such goods and open prizes home if the project uses [declared travel](Transfer.md#declare-what-travels). They wait there in a finished run, `visit_…`, and are claimed in the same way. Rewards of `scenario_entitle` stay in the world where they were earned, because their steps belong to it. Collect them before the way home.

## Rewards

`scenario_entitle` decides who gets a reward at the moment it is earned. By default it goes to everybody who stands, and at the end of a run, for example in `income`, to everybody who made it out. `among` can be `standing`, `present`, `extracted`, `home` or `all`. `home` is everybody who has made it out already and everybody who would, if the run succeeded now. Use `recipients`, `team`, or `cause` to leave out those who came later. A late member can have a `credit` list for earlier rewards. `share` can be `each`, `split` or `draw`, and `once` names a reward that a character gets only one time in this world.

The steps run at once for each recipient. If one bag is full that reward stays due, and its player takes it later with `scenario_collect`. In a large crew the last ones get theirs with the next wake of the alarm. With `offers` the player chooses one, until `ttl` runs out and `fallback` is taken.

## Tournaments

`scenario_bracket` makes a `single` elimination with byes, a `round_robin`, a `graph` of your own matches, or an `open` one that you fill with `scenario_pair`. A slot is a seed or a place of an earlier match, `"seed:1"` or `"semi_1:2"`, so double elimination and heats with several runners work the same way. Report with `scenario_match`: `scores`, `winner` or `places`, and the `attempt` that was played. A void game is played again under the next attempt. `best_of`, `points`, `draw_points`, `tie_order`, `low_wins` and `third_place` set the rules. With more than two entrants a `winner` needs `scores` for the other places. A tie is refused where one of the two places leads somewhere, so name `places` then. More than 64 matches that become ready at once are announced by one `matches_ready`. `scenario_withdraw_entrant` gives open matches to the others.

## Rounds with stakes

`scenario_open_round` names a currency, limits and when it closes: `cutoff` as a time of the world, or `closes` as milliseconds from now. `scenario_stake` places a stake of up to 1,000,000 and pays it in the same plan (`payment`), or asks an external bank through the outbox of Rules (`provider`, `version`). A payment that arrives late goes back. `scenario_settle_round` divides the pool among the winners, `scenario_void_round` returns everything, and `scenario_claim` pays each share once, also after the run is closed. The round locks at its cutoff by itself. If the crew rules end a run, its open rounds are void.

For an external bank bind the run to the open session: pass `authority` from `ESG::ScenarioAuthority` on every command, send what `ESG::ScenarioDispatches` hands you, and answer with `scenario_reconcile`. After a reopen or a restored save look the payment up first. Nothing is sent twice.

## The end

A run ends by an edge, by its crew rules or by `scenario_settle`, which has to name `success`. The result never changes afterwards.

* With `scenario_settle` members, cleanup, income, your own `actions` and the calendar happen in one transaction. If one step is refused nothing has happened. With `"skip":true`, also for `scenario_cancel`, only the refused steps are left out, and the answer names the first reason in each list.
* A run that has found its end by itself is closed by the alarm. A list that is refused, for example because the bag of the leader is full, stays `owed`, is tried again and holds up nobody. Give items with `scenario_entitle` in `income`. Then every member has an own reward that can wait.
* `scenario_summary` tells each member the result, and `scenario_return` confirms the way home.

To write a save without the running mission, prepare a copy with `scenario_prepare_save` and add it with `ESG::ScenarioSaveCopy`. In the copy the run is over. If its phases have already decided the end, it ends like that. Otherwise it is lost: cargo is gone, and earlier extractions stay. Open rounds are void. Seats, cleanup, income and the steps of the providers stay due and run when the copy is played. The running world is not touched. For two runs in one save ask with `bTransient`, because an ordinary request raises the revision that the first answer depends on.

## Views

| Question | Content |
| --- | --- |
| `scenario_run_view` (`run`) | The own run: roster, progress, own cargo, open rewards, the way out. |
| `scenario_runs_view` | Every run with a seat of this player, and all goods, rewards, stakes and ways home that are still open. |
| `scenario_rounds_view` (`run`) | Rounds with the own stakes. |
| `scenario_bracket_view` (`run`, `bracket`) | Matches and the table. |
| `scenario_inspect` | Everything about a run, or a list of all runs, for the host and its tools. |

The first four are for clients. A player who left or lost the connection sees only the own seat and claims. Conditions can ask `scenario_active`, `scenario_can_extract` and `scenario_lot_status`. They need no epoch.

`FScenarioViewTransfer` and `FScenarioViewReceiver` in [ESGScenarioAuthority.h](../Source/ExtendedSQLScenarios/Public/ESGScenarioAuthority.h) send `scenario_read` over a route of your own, in parts and with a confirmation. New projects use the views.

## What happens by itself

The alarm ends expired phases, holds and lost connections, goes on from finished phases, locks rounds, hands over rewards, takes the fallback of an offer, continues a cancellation and settles finished runs. Work that fails ten times stops, is reported as `scenario_stalled` and by `rule_open`, and starts again with `scenario_retry`. Steps that apply effects have to wait while [effects of an earlier moment](EffectsHost.md) are still due. That is no failed try. A command of the host answers `alarm_first` then and can be sent again as it is. With `"forfeit":true` it gives up what nobody can pay or take: refunds of seats, steps that are owed and ways home.

When another host opens a world, members count as disconnected until they return, and loading begins again under a new generation. New definitions during play change nothing of this. A run bound to a session gets the new writer and a new epoch. A run whose [provider](#providers) is missing waits with its decisions.

A closed run leaves with `rule_prune` after nobody has a claim on it any more. A way home that nobody takes ends after `return_ms`. In a run that lasts as long as the world, finished rounds, rewards, goods and members leave in the same way, and only the last phases stay.

Events: `scenario_started`, `scenario_prepared`, `scenario_ending`, `scenario_sealed`, `scenario_paused`, `scenario_settled`, `scenario_cancelled`, `scenario_returned`, `scenario_stalled`, `scenario_fallen`, `scenario_revived`, `participant_resolved`, `phase_entered`, `phase_waiting`, `phase_resolved`, `phase_subject_resolved`, `phase_left`, `checkpoint_resumed`, `cargo_moved`, `cargo_crafted`, `cargo_claimed`, `scenario_awarded`, `scenario_collected`, `scenario_award_lapsed`, `scenario_goods_arrived`, `round_settled`, `scenario_dispatch_ready`, `match_ready`, `matches_ready`, `match_resolved`, `bracket_resolved`.

## Coming from version 0.5

Saves open and go on, with their members, phases, cargo, stakes and checkpoints. What a project will notice:

* When another host opens the world every member counts as disconnected, and `roster` rises by one. Send `reconnect` for each player who is back, or `scenario_arrive` while the crew is loading. Until then the commands of this player are refused. Version 0.5 did not notice a restart.
* Finished runs stay as they are until `rule_prune`. Their goods count as handed over, because version 0.5 did it in the plan of the extraction. A project that did it later opens such claims with `scenario_retry` and `"claims":true`.
* `scenario_settle` needs `success` and answers with the result and the numbers of the run, not with its whole record. `scenario_create` answers with the numbers too. Ask `scenario_inspect` for the rest.
* The commands of a round answer without `entrants` and `stakes`. `scenario_inspect` lists them for the host, `scenario_rounds_view` the own ones for a player.
* `scenario_prepare_save` lists the changed rows, each with `before` and `after`. Give the answer to `ESG::ScenarioSaveCopy` as it is.
* An end that a full bag or a missing item holds up is decided all the same. Look at `owed` instead of waiting for the run to close.

## Decisions for your project

* `cause` must rise with the game. Use the input sequence or the server tick, not the time a report arrives.
* The host reports results in the order in which it learns them. Use `waits_for` only if two systems can report the same phase.
* `last_member` is `wait` by default, so an empty run stays open until you settle it.
* A phase that nobody can enter, for example because its `on_enter` is refused, does not lose the evidence that led to it. The run waits until it works, or until you settle it.
* Everything a member carries out is only a claim. Decide whether your exit plan claims it at once or a screen does it later.
* A run holds 1,024 admissions, 256 phases that are open or still asked for, 256 lots that somebody carries, 256 rounds and 2,048 rewards at one time.

Follow a complete mission in [Expedition](Expedition.md). The cases in `Tests/Scenarios/scenarios` show every operation without a map.
