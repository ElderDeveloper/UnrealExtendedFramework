# How Extended Save works inside

For whoever changes the plugin. How to use it is in the [README](../README.md).

## One writer, two ways in

Save objects and marked variables get the same support, in the same slot and through one shared writer, the code that
turns values into a file.

- A **save object** is the game's own `USaveGame` class. Everything in it is saved. It fits progress: money, quests,
  unlocks.
- A **marked variable** has the **SaveGame** checkbox, on an actor, a component or another object. Only ticked variables
  are saved. It fits things in the level: doors, chests, enemies.

```mermaid
flowchart TD
    A["<b>Save object</b><br/>a USaveGame class<br/>saves everything in it"] --> W
    B["<b>Marked variables</b><br/>on actors and objects<br/>saves what is ticked"] --> W
    W["<b>One shared writer</b><br/>exact values, references, inner objects"] --> S
    W --> P
    S["<b>Slot</b><br/>one saved game<br/>shown in the load menu"] --> F
    P["<b>Profile</b><br/>unlocks, lifetime stats<br/>stays when a slot loads"] --> F
    F["<b>The same safety for both</b><br/>two copies, checksum, versions, Steam"]
```

The two ways differ only in the filter. A save object is written whole, an actor or object only where a variable is
ticked. Both can go into a slot or into the profile.

## How the writer works

The plugin walks the variables itself and does not use Unreal's own tagged format. What that format keeps depends on how
each engine version treats the save-game flag, zero values, maps and renamed variables. A walk of its own behaves the
same in every version, in the editor and in a packaged game.

- **A variable is a number, a size and a value.** The number stands for the variable's name and type. One table per file
  lists them, so 500 doors name each variable once. A variable the game no longer has is skipped by its size.
- **The filter.** Of an actor, component or object it takes the variables marked SaveGame. A struct without a marked
  field is taken whole. So is every struct of Unreal itself: a game cannot change its marks.
- **Every value is written**, also one that equals its default. Lists, sets and maps come back exactly as they were saved.
- **Changed types.** A number may change its size or kind, a name may become a string, an enum is kept by the name of its
  value.
- **References** are kept by what they point to: an actor or registered object by its save id, a component by its actor
  and name, an asset or class by its path. An object that lives inside the saved one is written with its own values, once,
  and made again on load.
- **Renames.** The reader follows Unreal's redirects for C++ variables, classes and enum values, and the ids that
  Blueprint gives its variables.
- **Versions.** A struct that Unreal writes in its own way may look different in another engine version. Each record names
  the build that wrote it, from a small table per file.

[ESaveValueType.h](../Source/ExtendedSave/Private/ESaveValueType.h) has the exact format.

## How a save works

1. The state is taken within the call: the values of every actor and object as bytes, and what a load menu shows. The
   next line of the game may open another level. Only a save that is asked for inside a callback of a load or of another
   save waits for the next tick, because some objects have yet to rebuild what they keep outside of their saved variables.
2. The slot's two files are read, because the save goes over the older one. That takes a few frames.
3. The save gets its place behind the newest one, and is packed. A worker packs a large one.
4. The list of slots is written, and then the slot.

**Save Now**, a new game and the end of the game cannot wait for the second step. They do the rest of such a save at
once, with the state that it has taken.

## How a load works

1. Every actor and object is made that the save has and the level has not.
2. Each one gets its values. By then every reference has something to point to.
3. **On After Load** runs, when all of them have their values.

When a level starts, all of this happens before the first of its actors begins play.

## The files

With `bKeepBackup`, a slot is two files, and so is the profile. A save goes over the older one, so the newer one is whole at
any time. The list of slots is always written twice.

Every file ends with a seal: a checksum, the number of the plugin's file format, a count that tells which of the two files is
newer, the time, and an id that no other save has. A file that was cut short has no seal and is not read.
[ESaveFile.h](../Source/ExtendedSave/Private/ESaveFile.h) has the format.

The list only makes things quick. It is written before the slot it is about, and says that this slot is still being written.
After a crash the slot's own files are looked at. So the list never promises a save that is not there, and never misses one.
When the list is lost, it is put together again from the slots.

The list goes into the older of its two files first. When that one cannot be written, the other one has to do, or the
list would get old and a new slot would be missing after a restart. Whether it may do is seen in the older file. If that
is still whole, another program holds it and the write never began. If the write broke off, the disk is full, and the
other file is the last good list, which nothing may touch.

A new file that is empty or full of zeros is what a full disk or a power cut leaves of a first save. Nobody has anything in
it, so a save may take its place. Any other file that the plugin does not know stays as it is.

Every save writes the whole list, on the game thread. So a thumbnail stays in its slot's file, and the list says only
whether there is one. A list from before 0.4 may still hold images. They are left out as it is read.

A delete takes the older file away first. After a crash in between, the slot still has its last save. With Steam the list
says first what is to go, because Steam would bring the slot back otherwise. The next start then finishes the delete.

## How two machines are kept in line

The id stays with a save wherever it goes, to the cloud and to the player's other machines. The list remembers for each
slot which save this machine and the cloud last had in common. Each save also names the 32 that were in its slot before it.
When the list does not know better, because the game crashed or the list was lost, the later one of two saves names the
earlier one. That tells who has something new, without looking at a clock:

| Has something else than the common save | What happens |
|:--|:--|
| Only this machine | Its save goes up |
| Only the cloud | Its save comes down, but not while that slot is played |
| Both | A slot goes by `CloudConflictPolicy`, the profile is merged |

A deleted slot leaves a mark in the cloud with the id of the save that was deleted. A machine that still has that save
deletes it. One that has gone on with it sends its own up again.

## How closing the game works

What was asked for is written as soon as the game begins to end, while the level and Steam are still there. Later is too
late for both: when Unreal shuts its subsystems down, the actors are gone, and Steam may be too. So
the plugin listens to the level, whose actors are told first that the game quits
([ESaveWorldSubsystem.cpp](../Source/ExtendedSave/Private/ESaveWorldSubsystem.cpp)).

The last saves also go to Steam in another way than the ones before them. Normally Steam is given one file at a time and
says a moment later that it has it. A game that has ended sends no second file and hears no answer. So on closing, and with
**Save Now**, a file goes to Steam with a call that returns when Steam has it. That call also sees to it that an older write
of the same file, which Steam is still busy with, does not come after it.

Answers and files that the cloud was asked for before such a call are out of date when they arrive. Each thing that is given
to the cloud has a number, so they are recognized: an old answer is ignored, and an old file is read again.

## Why it is built this way

| Decision | Why |
|:--|:--|
| Not Unreal's own save functions | They [leave out a value that equals its default](https://forums.unrealengine.com/t/savegame-ignores-properties-set-to-class-defaults/364946), so a changed default changes old saves. Of an object inside a save object they write only the path, so it is gone after a restart |
| A struct without marked fields is saved whole | Otherwise [every field inside a struct needs its own mark](https://forums.unrealengine.com/t/blueprint-structure-cant-be-correctly-saved-serialized/364099) |
| A profile beside the slots | Loading an old slot must not take an unlock away. Stonehollow, Odysseus and Quarry all keep data that belongs to the player |
| The profile is read while the game starts, and the game waits for it | Whoever asks for something in it has it at once. No game needs an event for "the profile is there now" |
| Two profiles are merged, two slots are not | The unlocks of two machines can be put together, two different games cannot |
| Every file has a format number | A build that is too old for a file refuses it, instead of loading half of it and saving over the rest. Steam makes this real: the player's second PC can be one update behind |
| Formats 1 and 2 are not read | They were written only while the plugin was made. No game was released with them |
| A save names the ones before it | Without that, a crash at the wrong moment or a lost list looks like two different games. The player would be asked which one to keep, or the one with the later clock would win |

### Other ways compared

| Way | Why it is not the base |
|:--|:--|
| Values as text, as in version 0.1 | No references to spawned actors, no inner objects, rounded numbers |
| Unreal's save-game flag alone, as in [Epic's tutorial](https://dev.epicgames.com/community/learning/tutorials/1mj4/unreal-engine-saving-world-state-with-actors-instanced-actors-and-mass) | Every field inside a struct needs its own mark, and a game can't mark Unreal's own structs |
| Property bags (`FInstancedPropertyBag`) | [No maps in Unreal 5.6](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/PropertyBagContainerType?application_version=5.6) |
| Epic's Level Streaming Persistence plugin | [Experimental, and meant only as a reference](https://dev.epicgames.com/community/learning/tutorials/1mj4/unreal-engine-saving-world-state-with-actors-instanced-actors-and-mass) |
| SPUD, an open-source save plugin | [No maps, sets or arrays of objects](https://github.com/sinbad/SPUD/blob/master/doc/props.md) |

## What it leaves out

- Files of their own for large data, such as the photos of a photo mode. Everything of a slot is in one file.
- A ready-made screen for choosing between two saves. The game shows them with its own widgets.
- Moving a save to an older Unreal. The other way round works, and the
  [cross-engine checks](../README.md#cross-engine-checks) test it.
