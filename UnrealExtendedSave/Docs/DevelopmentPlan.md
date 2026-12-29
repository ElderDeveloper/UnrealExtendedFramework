# Unreal Extended Save development plan

**Status, 29 December 2026.** Steps 0 and 1 are written and pass their tests against a stand-in for the
engine. Neither has been built in Unreal yet. [Running the proof](#step-1-the-proof) on the three engines
comes next: step 2 depends on its answers.

Save objects and marked variables both get full support, in the same slot and through one shared writer,
the code that turns values into a file.

- A **save object** is the game's own `USaveGame` class. Everything in it is saved. It fits progress:
  money, quests, unlocks.
- A **marked variable** has the **SaveGame** checkbox, on an actor, a component or another object. Only
  ticked variables are saved. It fits things in the level: doors, chests, enemies.

Today the plugin supports only marked variables, and stores them as text. The better way is Unreal's own
binary format, the one `USaveGame` files already use. It keeps exact values, allows more kinds of
variables, and lets one writer serve both ways. When the games have moved over, the text goes completely.

A game can use one way or mix them. Crash-safe files, versions, autosave, the load menu and Steam work the
same for both.

## What the plugin does today

The plugin saves marked variables with some gaps, and cannot save a game's own `USaveGame` object at all.

| What a game needs | Version 0.2 |
|:--|:--|
| Its own `USaveGame` object in a slot | Not possible |
| Data of the player, not of one slot: unlocks, lifetime stats | No place for it. Stonehollow uses its only slot as the profile, and its code calls that a workaround |
| Exact numbers | Rounded to about six decimals ([text values](../Source/ExtendedSave/Private/ESaveSerialization.cpp)) |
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
    W["<b>One shared writer</b><br/>exact values, references, inner objects<br/>reads every old save"] --> S
    W --> P
    S["<b>Slot</b><br/>one saved game<br/>shown in the load menu"] --> F
    P["<b>Profile</b><br/>unlocks, lifetime stats<br/>stays when a slot loads"] --> F
    F["<b>The same safety for both</b><br/>two copies, checksum, versions, Steam"]
```

The two ways differ only in the filter. A save object is written whole, an actor or object only where a
variable is ticked. Both can go into a slot or into the profile.

### How the writer works

- **One object at a time.** An archive on top of `FObjectAndNameAsStringProxyArchive` calls
  `SerializeTaggedProperties` for the object's class. The object's own `Serialize` is not called: engine
  components write more there than the marked variables.
- **The filter** answers `ShouldSkipProperty`. Of an actor, component or object it takes the variables marked
  SaveGame. A struct without a marked field is taken whole. So is every struct of Unreal itself: a game
  cannot change its marks, and they may cover only some of its fields.
- **Every value is written.** No defaults are passed in, so a value equal to its default is in the file too.
  `ArNoDelta` has to be set as well, or Unreal leaves out what is zero.
- **Maps and sets are emptied first.** Unreal adds saved entries to the ones that are there, and an item the
  player used up after the save would stay. One place is out of reach: a map in a struct that is itself in a
  list. Entries which that struct has by default come back there, so the writer warns when it saves one.
- **It keeps its place.** A field is judged by the struct it is in. Inside a list, Unreal only names that
  struct to an archive that remembers the variable it was told before.
- **References** are written by what they point to: an actor by its save id, a component by its actor and
  name, an asset or class by its path, and an object that lives inside the saved one with its own values.
  Lazy pointers, Unreal's older kind, are not in the proof; step 2 handles them on their own.
- **Versions.** Unreal needs to know which engine version wrote the bytes. The state of an unloaded level can
  be older than the rest of the file, so each record names its writer in a small table per file.
- **The container stays.** A file is still an engine save of `UESaveGameData` with a
  [seal](../Source/ExtendedSave/Private/ESaveFile.h) behind it. The new format raises `ESaveFormat::Slot`, and
  older builds then leave such a file alone.

What this says about Unreal's own behaviour is what the [proof](#step-1-the-proof) checks in every version.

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

| | Version 0.2 | Plan |
|:--|:--|:--|
| Stored as | Text | Unreal's binary format, compressed |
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

Old saves keep loading until the clean-up in step 8, and each one turns into the new format the next time it
is saved. Migration steps work on both formats, and renaming a saved variable stays one call.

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

Every step ends with a check in Unreal itself, on 5.6, 5.8 and 5.9. The games change only in step 7.

| Step | What it adds | Done when |
|:--|:--|:--|
| 0. Format number | Goes into the 0.2 branch before the merge | 0.2 builds and passes its tests on all three engines. A file marked as newer is refused and stays untouched |
| 1. Proof | No feature, only answers | In the editor and in a packaged game, structs, maps, renamed variables and references come back right, and a save made in an older engine loads in a newer one. Size and save time are measured against text with 500 actors |
| 2. Shared writer | Marked variables in the new format | Saves from 0.1 and 0.2 load with the same values, also through a migration |
| 3. Save objects and profile | The `USaveGame` way, complete | One slot holds both kinds, and loading an old slot leaves the profile alone |
| 4. References and inner objects | Targets and inventory items | They come back after a restart, also between spawned actors |
| 5. Saving and loading | The four new calls, and restoring before BeginPlay | Closing the window in the middle of a save loses nothing |
| 6. Reading a save | A readable dump of any slot, and warnings in the editor. The save inspector in the [Debug plan](../../UnrealExtendedDebug/Docs/DevelopmentPlan.md) can use it | A marked variable that nothing saves is reported |
| 7. The games | Stonehollow, then Odysseus, then Quarry | An old player save of each game loads in its new build |
| 8. Clean-up | The text experiment and deprecated code go | Nothing in the list below is left, and all tests pass |

Later, when a game needs them: separate files for large data such as Quarry's photos, and a ready-made
screen for choosing between two saves.

### Step 1: the proof

One question makes this step necessary. In a packaged game, Unreal seems to follow renamed variables only
when its save-game flag is on, and that flag also skips unmarked struct fields. The proof has a first version
of the [writer](../Source/ExtendedSave/Private/Proof/ESaveProofArchive.h) and tries four ways to get both:

| Way | What it does |
|:--|:--|
| own | Leaves the flag off and decides alone. The simplest, if packaged games follow renames without it |
| unreal | Leaves everything to the flag. Known to lose struct fields, and there to compare with |
| switched | Turns the flag off only while Unreal asks about a variable the plugin takes |
| marked | Marks the fields of such structs for as long as it writes |

One command runs it on every engine, in the editor and as a packaged Development game. It uses a small
project of its own, so no game is touched. It also runs the plugin's other tests, which is what step 0 still
needs.

```sh
python UnrealExtendedSave/Scripts/run_proof.py --work D:/SaveProof --engine D:/UE_5.6 --engine D:/UE_5.8 --engine D:/UE_5.9
```

Give the folders where the engines are, and a short work folder outside the repository. Python 3.9 or newer
is enough. The result is in `<work>/Results/<time>`:

- `summary.txt` says which tests passed and how each run ended.
- `Report_<version>_<editor or packaged>.txt` has a table of every check, what failed and why, what Unreal
  does without the plugin's help, and size and time against text with 500 actors.
- `*.proof` are saves. Each run also loads the ones of older engines and of the other kind of build.

**The step is done** when every report ends with `RESULT: PASSED` and one way passes in all of them. Step 2
uses the simplest such way.

The same proof also runs inside a game: as the test `UnrealExtendedSave.Proof` in the editor, and with
`-ExecCmds="Extended.Save.Proof"` in a packaged Development game. It then writes to
`Saved/ExtendedSave/Proof`, or to a folder given with `-ProofDir=`.

## Clean-up

Nothing of the text experiment stays once the three games have moved.

| Goes | Where it is |
|:--|:--|
| The text writer and reader | [ESaveSerialization](../Source/ExtendedSave/Private/ESaveSerialization.cpp) |
| Text values in the records | `Properties` of `FESaveRecord` and `FESaveComponentRecord` in [ESaveTypes.h](../Source/ExtendedSave/Public/ESaveTypes.h) |
| Reading files of plugin 0.1, which have no checksum and one slot list | `Unsealed` and `MakeRevision` in [ESaveFile](../Source/ExtendedSave/Private/ESaveFile.h), `bSealed`, and the merge of two lists in `ReadIndex` |
| The text key/value store: Set Save Int, Float, Bool, String | `Values` in [ESaveGameData.h](../Source/ExtendedSave/Public/ESaveGameData.h). A save object does the same with real types. No game's C++ uses it; Blueprints have to be checked first |
| Tests that write saves as text | `Stonehollow.Save.Migration.*` in the game |

The text reader can go only when no player has a text save any more. Today Stonehollow is the only game that
uses the plugin, and it has not been released. If a game is released with text saves before step 8, the
reader stays for it and the rest still goes.

Deprecated code found in the other plugins on 29 December 2026:

| Goes | Who still uses it |
|:--|:--|
| `UEEOSAntiCheatClientSubsystem` and `UEEOSAntiCheatServerSubsystem`, which only log that they do nothing | Nothing in the plugins or in the games' C++ |
| `RoomSource`, `RoomName`, `SetRoom` and `SetRoomSource` of `UEEOSVoiceChatComponent`, replaced by room bindings | A voice test in Devil of the Plague |

Blueprints cannot be searched from the source, so each removal is first tried in every game that has the
plugin.

## Decisions

| Decision | The plan goes with |
|:--|:--|
| A profile beside the slots | Yes. Stonehollow, Odysseus and Quarry all keep data that belongs to the player |
| Structs without marked fields | Saved whole, as today |
| When to merge the 0.2 branch | Before the new work, with the format number. It already fixes lost and overwritten saves |
| First game to move | Stonehollow. It already uses the plugin |
| Quarry's photos | Later. They work today and need files of their own |
| The text experiment and deprecated code | Removed when the plan is done, in step 8 |
