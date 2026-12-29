# Saltmere · the example database

`Saltmere.db` is one SQLite file with a small harbour town in it. It holds 172 records for all thirteen gameplay modules, a test world with six owners and their bags, and three short stories that play through several modules. Nothing in the plugin, the editor or a game depends on it. Swap in another file and the example is gone.

## Open it

| Where | How |
| --- | --- |
| Gameplay editor in Unreal | **Extended Framework → SQL Gameplay → Gameplay Database** starts with a copy of this file ([guide](../../Docs/Editor.md)). **Ctrl+O** opens the file itself, and **Ctrl+S** then writes to it. |
| Gameplay HTML editor | [UnrealExtendedSQLGameplayEditor.html](../../../../../Documents/UnrealExtendedSQLGameplayEditor.html) starts with a copy of this file. **Open a database…** (Ctrl+O) opens the file itself, and **Save** (Ctrl+S) then writes to it. |
| Extended SQL's window | **Extended Framework → SQL → SQL Workbench → Open .db** shows and edits every table. **New SQL project… → Start from an existing .db…** makes a source project of it. |
| Anything that reads SQLite | The file is complete and has no side files. |

The same menu of both editors swaps to any other database. Each one keeps its own unsaved changes, in the browser or in the project. A database can have only some of the tables: a studio whose tables are missing offers to add them, and tables or columns that the editor does not know stay as they are.

## What is inside

| Module | Records | World and work tables |
| --- | --- | --- |
| 01 Items | `item_def` 37, `item_container_def` 7, `item_recipe_def` 5 | `item_container`, `item_stack`, `item_pin`, `item_work` |
| 02 Attributes | `attribute_set` 9, `attribute_def` 17 | `attribute_owner`, `attribute_value`, `attribute_modifier`, `attribute_work` |
| 03 Effects | `effect_def` 20, `effect_use_def` 3 | `effect_live`, `effect_ask`, `effect_moment`, `effect_queue`, `effect_watch` |
| 04 Dialogue | `dialogue` 6 with `dialogue_node`, `dialogue_text`, `dialogue_edge` | `dialogue_session`, `dialogue_member`, `dialogue_seen` |
| 05 Quests | `quest_def` 6 with `quest_step` | `quest_state`, `quest_progress`, `quest_listen`, `quest_track` |
| 06 Loot | `loot_table` 7 with `loot_entry` | `loot_roll`, `loot_tally` |
| 07 Rules | `rule_def` 5, `rule_fact_def` 5, `rule_event_def` 12, `rule_setting_def` 3 with `rule_setting`, `rule_schedule_def` 2, `rule_group_def` 2 with `rule_group` | `rule_fact`, `rule_event`, `rule_total`, `rule_later` |
| 09 Progression | `progression_track` 3 with `progression_node`, `progression_edge` | `progression_owned`, `progression_discovery` |
| 10 Dynamic Actions | `dynamic_action` 5, `dynamic_modifier` 9 | |
| 11 Director | `director_trigger` 2 with `director_pressure`, `director_query`, `director_pool_entry` | |
| 12 Interactions | `interaction_kind` 4 with `interaction_verb` | `interaction_instance` |
| 13 Scenarios | `scenario_def` 2 with `scenario_phase`, `scenario_edge` | |
| 14 Simulation | `simulation_scene` 1 with `simulation_activity`, `simulation_profile`, `simulation_routine` | |
| Editors only | `editor_desk` (pictures, shelves, names of places, stories), `editor_translation` | |

Each `CREATE TABLE` explains its columns in comments. Except for `item_recipe_def`, the tables of modules 01 to 06 and the world tables of 07 are the ones of the SQL reference in [UnrealExtendedSQLGameplay.html](../../../../../Documents/UnrealExtendedSQLGameplay.html), with a few more columns for what the editor writes. The other tables carry the names of that page's storage contracts. Their columns are a proposal.

The runtime reads the definitions out of this file. It installs them in a world and brings a saved one up to date when they change ([guide](../../Docs/Content.md)). The world and work tables on the right belong to the test world of the editor. A game keeps its state in the rows of its own save.

## Play it

**Open Gameplay Sandbox** with this file in `Content` makes a world of the town. Watch a scope, put the players into the group `party`, and send what they do:

```json
{"do":[
  {"do":"attribute_add","owner":"ada","player":"ada","set":"scout"},
  {"do":"item_container_add","container":"ada_bag","owner":"ada","kind":"shoulder_bag"},
  {"do":"rule_group","group":"party","member":"ada","joined":true},
  {"do":"dialogue_start","session":"talk","dialogue":"arrival"}
]}
```

The [scenario files](../../Tests/Scenarios/content) play every module of the example this way, with the answers that have to come out.

## After a change

The window in Unreal reads the file itself. The HTML editor cannot read a file next to it, so it carries a copy. Bring that copy up to date after you saved the example:

```powershell
python -B embed.py
python -B embed.py --check
```

The script checks the database first and changes nothing else in the page. To see what two versions of the file differ in, open one in the HTML editor and choose **Compare with another database…**.
