# Play with the database of the editor

What you make in the [Gameplay editor](Editor.md) reaches a saved world without a plan of yours. The runtime reads the tables of its file, installs the definitions when a world opens, and brings a running save up to date after every change.

- [Use an Extended SQL Workbench project](#use-an-extended-sql-workbench-project)
- [Attach the file](#attach-the-file)
- [What happens when a world opens](#what-happens-when-a-world-opens)
- [The report](#the-report)
- [Change content that people have saved](#change-content-that-people-have-saved)
- [Who is meant](#who-is-meant)
- [What each module makes of it](#what-each-module-makes-of-it)
- [What the level answers](#what-the-level-answers)
- [What the game does itself](#what-the-game-does-itself)
- [Definitions of the game beside it](#definitions-of-the-game-beside-it)
- [Tables and words of your own](#tables-and-words-of-your-own)
- [Try and test](#try-and-test)
- [Size and speed](#size-and-speed)

The file is the only place where a definition is written. A scope keeps the definitions that it plays with, as before, and for each of them a short mark of the edition that it has. There is no other copy, no table in between and no step to run by hand.

## Use an Extended SQL Workbench project

Keep definitions alongside the rest of the project's catalog. Declare a table or create a view in `views/` for each Gameplay reader you need. Use a common prefix such as `gameplay_`. For example, a project with a `products` table can expose a basic item definition with a view.

```sql
CREATE VIEW gameplay_item_def AS
SELECT id AS item_id, name AS title, price AS value, stack_size AS max_stack
FROM products;
```

Keep the reader's key columns unique and non-null, including the whole key of each child row. Use the exact lowercase table and column names in the reader contract. Expose additional properties such as `tags` and `traits` as JSON text. Workbench publishes the view alongside the table. Edit the underlying row once.

To edit the project in **Extended Framework → SQL Gameplay → Gameplay Database**, set `WorkbenchProfile` under `[ExtendedSQLGameplay]` in DefaultGame.ini to the ID declared in its profile.json. List the project folder once under **Extended SQL Cooking → Source Directories**. Set `WorkbenchPrefix` if the project uses a prefix other than `gameplay_`. Leave the profile unset to use standalone files.

The example above is sufficient for the runtime reader. For editing, expose all the columns in the Gameplay editor's corresponding table and provide a writable table or a view with `INSTEAD OF` triggers. The project can map individual editor tables in profile.json, for example `"projections":{"gameplay_":{"sources":{"editor_desk":"editor_records"}}}`. Unmapped tables without a prefixed source start empty. Changes to them cannot be published. Gameplay checks that the saved values can be read back through the same mapping.

The Gameplay tab edits a private image of the selected project. **Ctrl+S** checks the Workbench revision, validates and publishes the changes through Workbench, then rebuilds the catalog. Both editors subscribe to publications for their project and workspace in the same Unreal Editor process. Each tab refreshes automatically when it is safe to update its controls. If checkout or publication fails after the draft is written, review the pending draft in **Extended Framework → SQL → SQL Workbench**. Publishing or discarding it lets Gameplay resume.

In the host module include `ESGWorkbench.h`. Once the Extended SQL session has the Gameplay world schema and tracked scope, select the prefix before the first load or scope. With a `TSharedRef<FESQLSession>` named `Session`, use the following call and handle a false return as a setup error.

```cpp
const bool bSelected = ESG::Content::UseWorkbench(Session, TEXT("gameplay_"));
```

The reader uses the attached Workbench catalog when present. A host that initializes its private main database from the published image can use the same call without an attachment. Gameplay reads only matching tables and views, so an unprefixed name cannot override a definition. Selection lasts for the session. Open a new session to read a new publication. If no enabled reader matches, `Content::Load` reports `workbench_sources_missing`. A host that requires definitions should verify `Content::Of` before starting play.

## Attach the file

The tables go into the read-only catalog of the profile, unchanged.

| For | Do |
| --- | --- |
| A quick try | **Open Gameplay Sandbox** with the path of the file in `Content`. A path without a drive starts at the project folder. |
| A profile of your own in C++ | `Profile.CatalogPath = TEXT("C:/MyGame/Content.db")` |
| A build of the game | `python -B Tools/gameplay.py stage C:/MyProject/Content items effects loot --id trial --content C:/MyGame/Content.db`, then **Open Gameplay World** as for [every managed save](../README.md#stage-and-open-a-managed-save) |

`stage` takes the tables that the chosen features read and leaves those that only the editor needs, such as the positions on its desks. `--table my_table` adds one of your own. `create` writes the same into a source project, and `review` lists every definition that has changed. New content is no migration.

Then watch the scope as always:

```cpp
Alarms->WatchGameplayScope(TEXT("trial"), TEXT("forge"));
```

It reads the file once for the session, on the SQL worker, and installs what the scope does not have yet. All scopes of the session share what was read. A host without the alarm calls `ESG::Content::Load` and then `rule_open`. Without the first one `rule_open` answers `content_first`.

## What happens when a world opens

1. **Names.** A definition that has another ID now gets it in the save too, with everything that names it.
2. **Definitions.** What is new or has changed is installed, in the order in which things need each other: facts and events, attributes, effects, items, loot, progression, quests, dialogues, actions, objects, encounters, scenarios, sites, rules and schedules.
3. **Removals.** What the file does not have any more leaves.

Nobody plays before all of it is done. Other plans answer `world_not_ready` and can come again. A page takes a part of the work and the next one goes on, also after a crash. A world whose content has not changed only compares marks.

A definition goes in as a whole or not at all. One that is wrong is reported and stops nobody: the scope keeps its last good edition, everything else is installed, and the next opening tries again.

## The report

**On Gameplay Scope Opened** gives it to you, and the log has the same lines.

```json
{"problem_count":2,
 "problems":[{"feature":"content","record":"item_recipe_def/smelt_iron/inputs[0].item","reason":"unknown_item"},
             {"feature":"content","record":"item/winch_part/loot/catalog/deep_lode","reason":"item_in_use"}],
 "content":{"name":"c02543b4c7262b711","installed":3,"changed":12,"renamed":1,"removed":4,"kept":1,"refused":1,
            "left_out":[{"table":"rule_def","field":"settle","reason":"debts_are_records","count":1,"keys":["dispatch"]}]}}
```

| Field | What it counts |
| --- | --- |
| `installed`, `changed` | Definitions that are new here, and new editions of old ones |
| `renamed`, `removed` | IDs that the scope has followed, and definitions that have left |
| `refused` | Definitions that did not go in. `record` is the place in the file: the table, the key of the row, and the column with the way inside of it. |
| `kept` | Definitions that the file does not have any more and the save still needs. `record` names who needs it. |
| `left_out` | Columns that the runtime does not use, by table, column and reason. The definition works without them. See [below](#what-the-game-does-itself). |

A name that nobody knows is the most frequent mistake: `unknown_item`, `unknown_effect`, `unknown_event` and so on, with the place where it stands. Other reasons come from the operation that installs the definition and are explained in the guide of its module. `unreadable` is a cell whose JSON is broken or too deep.

A game that has switched on only some of the modules reads only their tables. A step or a question of a missing module is `unknown_action` or `unknown_question`, and an item that gives an effect needs Effects (`missing_provider`).

## Change content that people have saved

| In the editor | In a save |
| --- | --- |
| A value changes | The next opening installs the new edition. Every module says in its guide what that means for what exists: items keep their copies, effects go on with their time, a quest that somebody plays gets its new steps. |
| A definition gets another ID | The editor remembers the earlier IDs in the column `was`. The save follows, also over several names, when two definitions change places, and when it was not opened for a long time. |
| A definition is deleted | It leaves, unless something still needs it: an item in a bag, a quest that somebody plays, a table that another one opens. Then it stays, is reported in `kept` and leaves with a later opening. One that runs on until its work is done, such as the shift of a person of a site, has the reason `definition_in_use`. |
| Another definition gets the ID of a deleted one | The ID means that one at once. What the save still has of the old one lives on as `rope_old` until nobody needs it. |
| A new definition is made under the ID of a deleted one | Nobody can tell the two apart, so it is the same thing with other values |
| A schedule gets other steps | Its next turn stays, also one that is due already. With another hour or interval it begins anew. |
| Somebody is away in another world meanwhile | Everything that they bring home gets [the name that it has there today](Transfer.md#new-names-during-a-journey) |
| A definition is duplicated | The copy is something new. It has no earlier IDs. |
| A rank leaves its tree, or there are fewer of it | What was paid for it comes back. Ranks behind it stay, also without a way to them. |
| A milestone moves | Whoever has had its reward does not get it again. Whoever has passed the new number and has not gets it now. |

The end of a mark, `8f0c4d2a91b3e7c5.3fa2c1`, stands for the earlier IDs that the definition had when the scope got it. That is how a scope knows which of two definitions its `rope` was. Never edit `was` by hand.

A **group** with another ID is a new group, because its ID also stands for everything that the group owns. The old one stays while it has members. Let them join the new one with `rule_group`, and the old one leaves with the next opening.

To change content while the game runs, close the profile, replace the file, open the profile again and watch the scope. The players keep nothing of a session that ends this way, as after a restart.

## Who is meant

The words of an author stand for people:

| Word | Who that is |
| --- | --- |
| `me` | The player whose plan it is. In a quest of one player, a rank or a reward its owner. In an effect whoever carries it. In a dialogue whoever has chosen. |
| `target` | The one that a use, an action or a rule was aimed at |
| `source` | Whoever has applied an effect |
| `party` | Every member of the group `party`. Steps are done once for each. |
| `leader` | The leader of a scenario, or of a talk |
| `world` | The world |

**Put the players who play together into the group `party`:** `{"do":"rule_group","group":"party","member":"ada","joined":true}`. Quests of the party, schedules, encounters and everything that an author says about the party use it. A schedule has no player, so what it does to `me` happens to each member of the party, and whoever cannot pay is passed over.

A question without a comparison asks whether there is any: `{"ask":"item_count","item":"silver_key"}` means at least one.

## What each module makes of it

| Table | What the runtime has then | What the game sends |
| --- | --- | --- |
| `rule_fact_def`, `rule_event_def`, `rule_setting_def`, `rule_group_def` | [Declared facts](Rules.md), event types, settings with their values for places, and groups | `rule_emit` for each event whose source is the game, see [below](#events) |
| `rule_def` | A custom operation `custom_<rule>` | `{"do":"custom_open_night_gate","target":"warden"}` |
| `rule_schedule_def` | A job with this name, by the hour of the day or by an interval. `catches_up` is how many missed ones are made up for. A single one always is, also with 0. | Nothing. `rule_day_set` moves the days. |
| `attribute_def`, `attribute_set` | [Definitions](Attributes.md) and sets with their levels | `{"do":"attribute_add","owner":"ada","player":"ada","set":"scout","level":3}` |
| `effect_def` | [Effects](Effects.md) | `effect_apply` |
| `effect_use_def` | Uses with their price, rest and conditions | `{"do":"effect_use","owner":"ada","use":"dash"}` |
| `item_container_def` | [Kinds of containers](Items.md) | `{"do":"item_container_add","container":"bag","owner":"ada","kind":"shoulder_bag"}` |
| `item_def` | Items. Traits other than `use` are in `data`. | `item_give`, `item_use`, `item_move` |
| `item_recipe_def` | Recipes. The station is the `route` and the line of work. | `item_job_quote` with `route`, then `item_job_start` with its `quote` |
| `loot_table`, `loot_entry` | [Tables](Loot.md). Luck is the attribute `fortune` of whoever opens it, or the first one with this tag, and the party is the group `party`. | `{"do":"loot_roll","roll":"chest_7","table":"forge_chest","owner":"ada"}` |
| `progression_track` and its nodes | A [tree](Progression.md). A ladder is a tree with the metric `steps`, a collection one with the guide `entries`. A trigger feeds both, and what is reached is paid by itself. One of the party, a group or the world [belongs to each of them](Progression.md#what-several-share): the ranks and rewards reach everybody, and whoever buys pays. | `progression_quote` and `progression_buy`. Nobody has to open a track. |
| `quest_def`, `quest_step` | [Quests](Quests.md) | `{"do":"quest_start","run":"day_3","quest_id":"wolf_watch"}`. A quest with `begins` starts by itself. `{"do":"quest_turn_in","run":"day_3","revision":4}` when a player hands in one that ends that way. Nobody has to collect a reward. |
| `dialogue` with nodes, texts and edges, `editor_translation` | [Dialogues](Dialogue.md) in every language | `{"do":"dialogue_start","session":"talk_1","dialogue":"arrival","culture":"tr"}`. The start at the top of the page is taken. Name another one with `entry`, and the characters behind the speakers with `speakers`. `{player}` shows the [`display_name`](Dialogue.md#speech) of the player who leads. |
| `dynamic_action`, `dynamic_modifier` | [Actions](DynamicActions.md) and modifiers | `{"do":"dynamic_start","action":"mine_ore","activation":"dig_9"}`, and `dynamic_set_source` with the stacks of each modifier. One that is held also needs `held_until`, and `dynamic_release` when the button comes up: before the end of its first waits it is given up, and later the rest happens. One that goes by itself starts once and goes on until `dynamic_cancel`. |
| `interaction_kind`, `interaction_verb` | [Definitions of objects](Interactions.md) with states, parts and verbs. What an object holds is its value `stock`. | `{"do":"interaction_register","object":"chest_3","definition":"dock_chest"}`, and `interaction_bind` for each part. `object_set` of an author means every object of that kind, also those that the level brings later. A verb whose condition does not hold shows the reason `condition`, as long as no other one with the same key is open. |
| `director_trigger` and its tables | [Sources](Director.md) that fill their place by themselves, and the trigger that starts each | Bodies from the provider `bodies`. `director_begin` starts one by hand. The fact `difficulty` of the world says how hard it is, see [below](#encounters-and-voyages). |
| `scenario_def` with phases and edges | [Definitions](Scenarios.md). A seat is a team of one, and the first meeting is the lobby. | `{"do":"scenario_create","run":"trip_4","definition":"first_voyage"}`, then the players join with `team` |
| `simulation_scene` with places, people and routines | [Activities](Simulation.md), profiles and the line of the site. IDs begin with the site: `harbour_works_ellis`. | `{"do":"simulation_register","agent":"ellis","profile":"harbour_works_ellis"}` |

Names that the runtime makes for its own triggers are `track_<track>`, `encounter_<encounter>` and `proof_<scenario>_<phase>_<branch>`, with `_event`, `_quest` or `_encounter` behind it if a goal needs several. A name that would be too long ends with a number instead.

### Events

An event of the file has a source. What a module knows, it reports by itself under a fixed name, and the editor offers these names when you choose the module: `item_gained`, `item_lost`, `item_used`, `item_job_collected` for something that was crafted, `attribute_changed`, `attribute_empty`, `attribute_full`, `effect_applied`, `effect_ended`, `effect_used`, `loot_paid`, `dialogue_started`, `dialogue_ended`, `quest_started`, `quest_step_done`, `quest_ready`, `quest_done`, `quest_failed`, `rank_changed`, `discovery_added`, `fact_changed`, `encounter_settled`, `object_used` and `state_changed`. Each of them counts for the player to whom it happens, whoever has caused it.

Everything else is reported by a step of the content, `rule_note`, or by the game:

```json
{"do":"rule_emit","event":"enemy_down","subject":"brine_wolf","actor":"ada","weapon":"blade"}
```

Without an `amount` it has happened once.

### Encounters and voyages

An encounter reads its difficulty when it starts, in thousandths: 700 is Calm of the editor, 1,000 is Normal, also without the fact, and 1,400 is Rough. So much more of everybody should be there, and so much sooner comes the next one.

```json
{"do":"rule_fact","owner":"world","key":"difficulty","value":1400}
```

In a voyage these things happen by themselves:

* A goal that names an event, a quest and an encounter needs all of them. An event counts for the member to whom it happens. What nobody in particular has caused, such as a bell that a schedule rings, counts for the whole crew, and so does an encounter.
* The first meeting begins the voyage when its time is over and enough are there. With fewer it takes the way for too few, if it has one. A later meeting is won as soon as enough members stand, or, if it has a place, when the game has said of enough of them that they are there.
* When nobody stands any more the present phase has failed, whatever tries it still had, and its way for a failure is taken. Whoever is down while the others bring the voyage to its good end comes home with them.
* What a good ending gives reaches everybody who is home or comes home with it, a bad one everybody who was there.

## What the level answers

Some questions of an author only the level can answer. Register them once for the session with [UESGWorldFacts](Extensions.md), all with version 1:

| Name | Answers |
| --- | --- |
| `near` | 1 if this player stands at this place, `{"ask":"near","place":"old_pier"}` |
| `allies`, `enemies`, `sites` | Everybody or everything around the player that comes into question, with their distance in `Found`. The runtime sorts them and keeps to the range and count of the action. |
| `player_distance` | How far the closest player is from this place of an encounter. Without an answer the provider of the bodies decides. |

The page writes distances in metres, also the `reach` of an object, and the runtime hands them on as they are. So divide by 100 what the engine measures in centimetres.

The [provider](Director.md#bodies) `bodies`, version 1, makes what an encounter brings. `Subject` of an entry is the attribute set, for example `brine_wolf`. While an answer is missing the condition is unknown, and what depends on it waits or does not happen.

## What the game does itself

`left_out` names what the file says and the runtime leaves to the game. The rows are in the catalog, so the game can read them there.

| Reason | What it means |
| --- | --- |
| `the_game_reports_it` | The module that the file names as the source does not know this event, and no step reports it. The game has to. |
| `the_game_starts_it` | The encounter has no event that starts it. Call `director_begin`. |
| `the_game_takes_the_stakes` | Each round is open for stakes. The game moves them and says who has won, with the [operations of a round](Scenarios.md). |
| `the_game_sells_it` | What a site makes piles up in its tray. Sell it from there. |
| `the_game_chooses` | Whoever starts the quest names the people of its roles |
| `the_game_says_who_is_there` | A later meeting has a place. Report each member who has come there, with the branch `here`, as [below](#what-the-game-does-itself). |
| `the_game_shows_it` | The place of a phase is for the map and its markers |
| `debts_are_records` | The debts of a rule are an example for the editor. [Obligations](Rules.md) are the ones of a save. |
| `reserves_instead` | The runtime reserves the price of a recipe. `pay_then_recheck` would let two crafters pay for one place. |
| `in_a_closed_area` | This place of an encounter can never be used |
| `unreachable` | No way of the conversation leads to this node |
| `nothing_when_late` | The answers of this line have a time but no way for being too late, so they stay |
| `only_lines_choose` | Only a line has versions with conditions, not a button or what is said with it |
| `outdated`, `other_words` | A translation of an earlier text, or one with other words in braces. The text of the author is shown. |
| `only_a_single_use` | A verb that needs all parts at once neither takes nor fills the stock |
| `the_game_joins_people` | The members of a group in the file are people of the editor. The game joins those who play, with `rule_group`. |
| `belongs_to_a_job` | The value of a setting that a running job of the editor has agreed on |
| `belongs_to_nobody` | An item lying in the world gives nobody an effect |
| `no_way_there` | No link leads to this rank. It can only be given. |
| `only_its_entries_have_qualities` | Another table that an entry opens has qualities of its own |
| `one_at_a_time`, `only_the_whole_phase_has_time`, `takes_no_time`, `takes_nothing`, `the_same_place_twice`, `empty_rule`, `no_use_together`, `no_currency`, `only_in_the_file` | A setting without an effect here |

Some phases of a scenario have no event of their own, such as a way out, a heat or a meeting at a place. The game says it for a member who has done it:

```json
{"do":"scenario_prove","definition":"harbour_regatta","phase":"heats","branch":"done"}
```

## Definitions of the game beside it

The file does not have to hold everything. What a definition names can also come from a plan of the game, for example an item that only exists in code. Send such definitions before the world opens. A name that neither the file nor the scope knows refuses the definition that uses it, and the next opening looks again.

If both define the same ID, the file wins at the next opening. A definition that the game has made and the file never had is not touched.

## Tables and words of your own

A project adds its tables, steps and questions in the way the modules do, in `StartupModule` of its module:

```cpp
#include "ESGContent.h"

// {"ask":"weather","kind":"storm","at_least":2}
static TSharedPtr<FJsonObject> Weather(ESG::Content::FScribe& S, const FJsonObject& A)
{
	auto Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("ask"), TEXT("rule_fact"));
	Out->SetStringField(TEXT("owner"), TEXT("world"));
	Out->SetStringField(TEXT("fact"), TEXT("weather_") + ESG::Str(A, TEXT("kind")));
	return Out;
}

ESG::Content::FReader Reader;
Reader.Tables = TEXT("omen(omen_id):actions");      // the key, and the columns with JSON
Reader.Names = TEXT("omen:omen:omen");              // the field "omen" names a row of this table
Reader.Read = &ReadOmens;
Reader.Kinds = {Omen};                              // how one is installed, found, renamed and removed
Reader.Questions = {{TEXT("weather"), &Weather}};
ESG::Content::Register(TEXT("my_game"), Reader);
```

`Read` runs on the SQL worker and uses nothing but its `FScribe`. For each row it says where it is with `At`, begins a definition with `Define`, and turns the steps and conditions of an author into those of the runtime with `StepsIn` and `WhenIn`. `Part` tells which path of the definition came from which column, so a refusal names the right place. `Refuse` and `Miss` report. [ESGContentTests.cpp](../Source/ExtendedSQLRules/Private/ESGContentTests.cpp) has a complete reader, and [ESGContent.h](../Source/ExtendedSQLRules/Public/ESGContent.h) explains every function.

Orders below 1000 belong to the plugin. A kind has one owner. A question of your own only needs `Questions`, and it works at once in every condition of every module.

## Try and test

In a [scenario file](Testing.md), set the top-level `content` field to the absolute path of your database. The test works on a temporary copy. A step with `content` can change definitions on that copy and reopen the world.

To see what a world makes of your file, run one test with it. The report has every problem and the time that the opening took.

```powershell
& $Editor $Project -nullrhi -unattended "-ESGContent=C:/MyGame/Content.db" "-ESGContentReport=C:/MyGame/report.json" "-ExecCmds=Automation RunTests UnrealExtendedSQLGameplay.Content.File;Quit"
```

## Capacity

Definitions count against the [scope limits](HostWork.md#clean-up). Measure the row count and payload size after installing your catalog and leave room for saved progress.
