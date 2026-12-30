# Unreal Extended Save development plan

**Status, 30 December 2026.** The framework implements steps 0–6 and the format cleanup from step 8.
The [engine check](#step-1-the-check-in-unreal) exercises those changes independently of the games.
Step 7 needs separate migration evidence for each game. See [Clean-up](#clean-up) before updating
any game with existing saves.

Save objects and marked variables both get full support, in the same slot and through one shared writer,
the code that turns values into a file.

- A **save object** is the game's own `USaveGame` class. Everything in it is saved. It fits progress:
  money, quests, unlocks.
- A **marked variable** has the **SaveGame** checkbox, on an actor, a component or another object. Only
  ticked variables are saved. It fits things in the level: doors, chests, enemies.

Both paths now write binary slot format 3. The file format is independent of the game's schema version.
See the [current setup and migration guide](../README.md#versions-and-migrations).

A game can use one way or mix them. Crash-safe files, versions, autosave, the load menu and Steam work the
same for both.

## Starting point before the binary writer

The original implementation saved marked variables as text. These gaps motivated the steps below.

| What a game needs | Original text implementation |
|:--|:--|
| Its own `USaveGame` object in a slot | Not possible |
| Data of the player, not of one slot: unlocks, lifetime stats | No place for it. Stonehollow uses its only slot as the profile, and its code calls that a workaround |
| Exact numbers | Rounded to about six decimals (text values) |
| A variable that points to another actor | Comes back only for actors placed in the level |
| Objects inside a variable, such as inventory items | Not saved |
| Loading only the data | Not possible: a load [restores the world or opens the saved level](../Source/ExtendedSave/Public/ESaveTypes.h) |
| Saving when the player closes the window | A running save finishes; one still waiting its turn [is dropped](../Source/ExtendedSave/Private/ESaveSubsystem.cpp) |
| No saves during a cutscene or a fight | Blocks autosaves only |

These parts are good and stay: two files per slot with a checksum, the slot list, migrations, autosave,
streamed levels, co-op, and Steam with the option to ask the player.

Grandfather's Quarry, Odysseus and Stonehollow each wrote a save subsystem of their own, about 2,300 lines
together. Much of that code fills the gaps in this table.

## One writer, two ways in

```mermaid
flowchart TD
    A["<b>Save object</b><br/>a USaveGame class<br/>saves everything in it"] --> W
    B["<b>Marked variables</b><br/>on actors and objects<br/>saves what is ticked"] --> W
    W["<b>One shared writer</b><br/>exact values, references, inner objects<br/>slot format 3"] --> S
    W --> P
    S["<b>Slot</b><br/>one saved game<br/>shown in the load menu"] --> F
    P["<b>Profile</b><br/>unlocks, lifetime stats<br/>stays when a slot loads"] --> F
    F["<b>The same safety for both</b><br/>two copies, checksum, versions, Steam"]
```

The two ways differ only in the filter. A save object is written whole, an actor or object only where a
variable is ticked. Both can go into a slot or into the profile.

### How the writer works

The plugin walks the variables itself and does not use Unreal's own tagged format. The first idea was to put a
filter on Unreal's format, but that depends on how each engine version treats the save-game flag, zero values,
maps and renamed variables. A walk of its own behaves the same in every version, in the editor and in a
packaged game.

- **A variable is a number, a size and a value.** The number stands for the variable's name and type. One table
  per file lists them, so 500 doors name each variable once. A variable the game no longer has is skipped by
  its size.
- **The filter.** Of an actor, component or object it takes the variables marked SaveGame. A struct without a
  marked field is taken whole. So is every struct of Unreal itself: a game cannot change its marks.
- **Every value is written**, also one that equals its default. Lists, sets and maps come back exactly as they
  were saved.
- **Changed types.** A number may change its size or kind, a name may become a string, an enum is kept by the
  name of its value.
- **References** are kept by what they point to: an actor or registered object by its save id, a component by
  its actor and name, an asset or class by its path. An object that lives inside the saved one is written with
  its own values, once, and created again on load.
- **Renames.** The reader follows Unreal's redirects for C++ variables and classes, and the ids that Blueprint
  gives its variables.
- **Versions.** A struct that Unreal writes in its own way may look different in another engine version. Each
  record names the build that wrote it, from a small table per file.

[ESaveValueType.h](../Source/ExtendedSave/Private/ESaveValueType.h) has the exact format.

## Save objects

Any `USaveGame` class can live in a slot, and the game works on the object directly.

```cpp
// In the current slot
auto* Progress = Save->GetSaveObject<UMyProgress>();
Progress->Money += 50;
Save->RequestSave();

// The player's own, beside the slots
auto* Profile = Save->GetProfileObject<UMyProfile>();
Profile->Unlocks.Add("SecretEnding");
Save->RequestProfileSave();
```

Blueprint gets the same calls as nodes.

- **Never empty.** A new game gets a fresh object. Loading another slot changes its values, not the object,
  so a stored pointer stays valid.
- **Every value is written.** Unreal's own save functions
  [leave out a value that equals its default](https://forums.unrealengine.com/t/savegame-ignores-properties-set-to-class-defaults/364946).
  Quarry and the [Framework settings](../../UnrealExtendedFramework/Source/UnrealExtendedFramework/ModularSettings/SaveGame/EFSettingsSaveGame.h)
  both have code comments that work around this.
- **Objects inside it are saved too.** Unreal's own functions write only their path, so they are gone after
  a restart.
- **Versions.** After a load the object learns which version it was saved with, and can repair itself.
  Classes based on Unreal's
  [ULocalPlayerSaveGame](https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/ULocalPlayerSaveGame)
  keep the version number and load events they already have.
- **The profile.** One extra save per player, ready before the first level opens. Loading an old slot never
  takes an unlock away. If the profile changed on two machines, the game can merge both.

Inside a save object the **SaveGame** checkbox changes nothing: everything is saved except variables marked
`Transient`.

## Marked variables

The checkbox stays. What changes is how a value is stored, and which values can be stored.

| | Original text implementation | Binary writer |
|:--|:--|:--|
| Stored as | Text | Binary, compressed |
| Numbers | About six decimals | Exact |
| A struct | Saved whole | Saved whole; if some of its fields are marked, only those |
| A reference to an actor | Placed actors only | Placed and spawned actors, and their components |
| Objects inside a variable | Not saved | Saved, and created again on load |
| Restored | In the actor's own BeginPlay | Before any BeginPlay in the level, where Unreal allows it, [as in Epic's sample](https://dev.epicgames.com/community/learning/tutorials/1mj4/unreal-engine-saving-world-state-with-actors-instanced-actors-and-mass) |

A load works in two passes. First every actor and object is created, then each one gets its values. By then
every reference has something to point to. **On After Load** runs last, so it can use all of them.

An actor in a level that may not be loaded yet needs its own variable type, a **Save Reference**. It keeps
the actor's id and finds the actor when that level comes in.

### Other ways compared

| Way | Why it is not the base |
|:--|:--|
| Keep the text | No references to spawned actors, no inner objects, rounded numbers |
| Unreal's save-game flag alone, as in [Epic's tutorial](https://dev.epicgames.com/community/learning/tutorials/1mj4/unreal-engine-saving-world-state-with-actors-instanced-actors-and-mass) | [Every field inside a struct needs its own mark](https://forums.unrealengine.com/t/blueprint-structure-cant-be-correctly-saved-serialized/364099), and a game can't mark Unreal's own structs |
| Property bags (`FInstancedPropertyBag`) | [No maps in Unreal 5.6](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/PropertyBagContainerType?application_version=5.6) |
| Epic's Level Streaming Persistence plugin | [Experimental, and meant only as a reference](https://dev.epicgames.com/community/learning/tutorials/1mj4/unreal-engine-saving-world-state-with-actors-instanced-actors-and-mass) |
| SPUD, an open-source save plugin | [No maps, sets or arrays of objects](https://github.com/sinbad/SPUD/blob/master/doc/props.md) |

## Saving and loading

Both ways get four new calls. The games already wrote each of them by hand.

| Call | What it does | Hand-written in |
|:--|:--|:--|
| **Request Save** | Requests close together become one write | Odysseus, Stonehollow |
| **Save Now** | Waits until the files are written. The plugin can run it when the player closes the window | Odysseus, Quarry |
| **Block Saving** | Stops every save for a reason you name, such as a cutscene or the final fight | Quarry |
| **Load Data Only** | Fills the objects and leaves opening the level to the game | Quarry |

New project settings cover how long **Request Save** waits, whether to save when the window closes, and what
to do when the profile changed on two machines. The defaults work without any setup.

## Old saves and the three games

The transitional reader was removed in `776c2266`. Schema migrations still operate on readable binary
records. They cannot import unsealed 0.1 files or slot formats 1 and 2. Preserve an untouched copy
and use the matching older reader to export the data first. A write to an obsolete slot can replace it.

Since step 0, every file carries a format number. A build that is too old for a file refuses it, instead of
loading it half empty and saving over it. Steam makes this case real: the player's second PC can be one
update behind. Builds with plugin 0.1 do not know the number, so a game that shipped with 0.1 also raises
its own `CurrentSchemaVersion` in the update.

Files written with Unreal's own save functions can move over too. The game loads the old file once and hands
the object to the plugin with **Adopt Save Object**. The old file is left alone.

| Game | Engine | Today | With this plan |
|:--|:--|:--|:--|
| Stonehollow | 5.9 | Uses the plugin. The profile and the statue registry share one slot | The profile moves out of the slot, and the game's own merging of save requests can go |
| Odysseus | 5.8 | One save object, with its own timer, quit save and Steam copy | The object becomes the profile. Timer, quit save and Steam copy come from the plugin |
| Grandfather's Quarry | 5.9 | One large save object in Journal, Quit and Auto files, a profile, up to 100 photos | Three slots with the same object, and the plugin's profile. Photos stay as they are |

Stonehollow's settings expect Steam Auto-Cloud to sync its files. Auto-Cloud has to be off before the
plugin's Steam saves are turned on there.

## Steps

The framework checks cover 5.6, 5.8 and 5.9. Step 2 reflects the current format policy.
Its refusal test protects an unsupported file. Only step 7 proves migration for a game.

| Step | What it adds | Done when |
|:--|:--|:--|
| [x] 0. Format number | Part of version 0.2, before the format changes | 0.2 builds and passes its tests on all three engines. A file marked as newer is refused and stays untouched |
| [x] 1. Check | A script that tries every kind of value in Unreal | In the editor and in a packaged game, structs, maps, renamed variables and references come back right. Each newer engine reads the earlier samples. |
| [x] 2. Shared writer | Marked variables in the new format | Preserve supported binary records through a schema migration. The original 0.1 import goal was retired when `776c2266` removed the unsealed reader. Test refusal and preservation of unsupported files. |
| [x] 3. Save objects and profile | The `USaveGame` way, complete | One slot holds both kinds, and loading an old slot leaves the profile alone |
| [x] 4. References and inner objects | Targets and inventory items | They come back after a restart, also between spawned actors |
| [ ] 5. Saving and loading | The four new calls, and restoring before BeginPlay | Closing the window in the middle of a save loses nothing. Game-instance shutdown passed. A window close during a real game write remains to verify. |
| [x] 6. Reading a save | A readable dump of any slot, and warnings in the editor. The save inspector in the [Debug plan](../../UnrealExtendedDebug/Docs/DevelopmentPlan.md) can use it | A marked variable that nothing saves is reported |
| [ ] 7. The games | Stonehollow, then Odysseus, then Quarry | An old player save of each game loads in its new build |
| [ ] 8. Clean-up | The text experiment and deprecated code go | Nothing in the list below is left, and all tests pass |

Later, when a game needs them: separate files for large data such as Quarry's photos, and a ready-made
screen for choosing between two saves.

### Editor evidence on 30 December 2026

The Win64 Development checks use an isolated SaveCheck project for each engine. Readback counts include the current process's sample. Each row also reads the samples written by all earlier rows. This checks upgrades in engine order. The game does not support moving a save to an older engine.

| Engine | Run | Automation | Sample files read |
|---|---|---|---:|
| 5.6.1 | Editor | 21 passed, no warnings | 1 |
| 5.6.1 | Packaged | Value and reference checks passed | 2 |
| 5.8.4 | Editor | 21 passed, no warnings | 3 |
| 5.8.4 | Packaged | Value and reference checks passed | 4 |
| 5.9.0 | Editor | 21 passed, no warnings | 5 |
| 5.9.0 | Packaged | Value and reference checks passed | 6 |

These six reports contain 21 readbacks of six generated files. In an earlier run on 5.6.1 and 5.8.4, `RequestNowBlockedAndClosing` tried to read the slot index while Unreal's asynchronous writer still held it open. The data was intact on retry. [WaitForWrites](../Source/ExtendedSave/Private/ESaveFile.cpp) now waits for previously queued platform I/O before comparing bytes. The I/O and readback share the same three-second deadline. The tests verified both queued slots and the profile after restarting the game instance.

| Steps | Evidence | Limit |
|---|---|---|
| 0, 2 | `NewerFormatIsLeftAlone`, `OldFormatIsRefused` and `Migration` check file protection and a schema change within a supported format. | An unsupported file cannot be upgraded by this path. |
| 3 | `SaveObjects` saves a marked object and a whole save object in the same slot, starts another game instance and loads both. A newer profile survives loading that slot. | The files are generated by the test. |
| 4 | `Values` restores mutual actor references, inner objects and retired class names. `RoundTripAndBackup` exercises spawned actors and the second copy. | A level and its gameplay code still need a game-specific test. |
| 5 | `RequestNowBlockedAndClosing` checks blocking, five requests coalescing into one save and two queued slots plus a profile surviving game-instance shutdown. | Orderly shutdown does not simulate a process kill. |
| 6 | `RequestNowBlockedAndClosing` reads back the named value from a slot dump. `UnsavedMarks` expects a single warning across two captures for a marked actor without a saveable component. | The warning is an editor diagnostic. |

The class-rename sample uses retired paths. Unreal can resolve a live fixture class before applying redirects. The stack fixture multiplies by a fixed double so compilers with different floating-point modes generate the same input. The equality checks still compare the exact stored values.

### Formatted text across build targets

The first packaged 5.8.4 run could read both 5.6.1 samples but failed the formatted value from its own editor. UE 5.9.0 reproduced the failure. Starting in 5.8, the editor writes a developer-note string in the middle of a text history unless the archive filters editor-only data. Even an empty string put four bytes ahead of the arguments. A packaged reader then interpreted the string length as the argument count.

New [value archives](../Source/ExtendedSave/Private/ESaveValueArchive.h) filter editor-only fields in both targets. Each [record's build information](../Source/ExtendedSave/Private/ESaveGameData.cpp) remembers that choice, so an updated slot can keep older records alongside new ones. The `PackagedText` test checks the flag on the actual proxy archive and verifies that formatted text consumes its exact field. It also checks how the reader treats a build descriptor that predates the flag.

Earlier descriptors do not identify whether an editor or packaged game wrote their text. They retain the previous native read behavior. For pre-fix 5.8 or 5.9 editor data, keep a backup and resave the affected records in that editor with the updated writer before transferring them to a game.

In a separate check, the updated 5.9.0 editor loaded pre-fix 5.6.1 and 5.8.4 editor samples. The updated 5.9.0 packaged game loaded both pre-fix packaged samples. Each process also verified its own new sample. Those four upgrade checks used generated binary fixtures. They do not establish cross-target compatibility for unmarked data or cover any game's historical player saves.

### Step 1: the check in Unreal

One command builds the plugin on every engine, runs all of its tests, packages a small game and lets it save
and load every kind of value. Engines run oldest first. Each packaged game reads its editor's file.
Each newer engine reads the earlier editor and packaged files in the same run. The small project
has its own saves and never opens a game's files.

```sh
python UnrealExtendedSave/Scripts/check_engines.py --work D:/SaveCheck --engine D:/UE_5.6 --engine D:/UE_5.8 --engine D:/UE_5.9
```

Give the folders where the engines are, and a short work folder outside the repository. Python 3.9 or newer
is enough. The result is in `<work>/Results/<time>`:

- `summary.txt` says which tests passed and how each run ended.
- `Report_<version>_<editor or packaged>.txt` lists every check, what failed and why, and size and time with
  500 actors.

**The step is done** when all three editors run the complete test inventory, all three games build
and run, every report ends with `RESULT: PASSED` and every expected sample appears in the readback
rows. A new run starts with a fresh results directory. `--skip-packaging` checks only the editors.

The same check also runs inside a game: as the test `UnrealExtendedSave.Values` in the editor, and with
`-ExecCmds="Extended.Save.Check"` in a packaged Development game. It then writes to
`Saved/ExtendedSave/Check`, or to a folder given with `-SaveCheckDir=`.

## Clean-up

The source cleanup preceded the game migrations. Track the removals and the remaining consumer checks separately.

- [x] Remove the text reader and text property maps. [Slot records](../Source/ExtendedSave/Public/ESaveTypes.h) hold binary values.
- [x] Remove the unsealed 0.1 reader. [ESaveFile](../Source/ExtendedSave/Private/ESaveFile.h) declares the slot and list formats separately.
- [x] Remove the text key/value store. Use typed [save objects](../README.md#save-objects-and-the-profile) for independent values.
- [x] Remove the two empty EOS anti-cheat subsystems (`f032bd89`).
- [ ] Load representative player data in Stonehollow, Odysseus and Quarry. Check the game's migration tests and Blueprint references before shipping.
- [ ] Migrate remaining users of `UEEOSVoiceChatComponent`'s old room API, including the Devil of the Plague voice test, before removing those members.

## Decisions

| Decision | The plan goes with |
|:--|:--|
| A profile beside the slots | Yes. Stonehollow, Odysseus and Quarry all keep data that belongs to the player |
| Structs without marked fields | Saved whole, as today |
| Where the work goes | Straight to main, step by step |
| First game to move | Stonehollow. It already uses the plugin |
| Quarry's photos | Later. They work today and need files of their own |
| The text experiment and deprecated code | The obsolete formats are gone. Game migration and the voice API remain separate checks. |
