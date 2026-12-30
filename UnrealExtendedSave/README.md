# Unreal Extended Save

Save games that work the same in every project: named slots with metadata for menus, saves that
survive a crash mid-write, versioned migrations for old saves, saveable actors and objects,
autosave, Steam Cloud saves as an option, and cloud sync through the foundation's platform layer.

Requires **Unreal Extended Foundation 1.8** or a later 1.x version. [Steam saves](#steam) also need **Unreal Extended
Steam**. Without it everything else works the same, and slots stay on the player's machine.

A slot can hold both your own `USaveGame` classes and marked variables. The player's profile
persists independently of the active slot.

**Before updating an existing game**, back up its files and read [Versions and migrations](#versions-and-migrations).
The current binary reader accepts slot format 3. A new save can replace an unreadable old slot.

## Setup

1. Enable **Unreal Extended Save** (it enables the foundation).
2. Open **Project Settings → Extended Framework → Extended Save** if you want autosave, Steam
   saves, cloud upload or a different backup policy. The defaults work as they are.

## Inspect a save

In a running development build, `Extended.Save.Dump Slot1` reads a slot without loading it into
the game. Use `Extended.Save.Dump profile` for the profile or omit the name for the running state.
The dump goes to the log and `Saved/ExtendedSave/Dump/` and includes the actual values.
Keep it private. In C++, inspect the result of `PeekSlot` with `Describe()` after checking it for null.

With **Report Unsaved Marks** enabled, a non-Shipping capture warns once per actor class when
the actor or one of its components has marked variables but no Saveable component or registered ID.

Open **Extended Framework → Foundation → [Gameplay Event Inspector](../UnrealExtendedFoundation/Docs/GameplayEventInspector.md)**
before playing. Look for `Save.Request`, an optional `Save.Queued`, `Save.Local` and `Save.Result`.
A successful save answers for the local copy. Inspect `Cloud.Compare` and `Cloud.Result` separately
for the actual transfer, including conflicts and failures. `Cloud.Deferred` means cloud storage is
disabled or unavailable. A later periodic retry starts its own chain. A Steam pass has an overall
result and individual slot results, including conflicts waiting for the player.

The trace records fixed action and result categories and elapsed times. Save adds no slot names,
paths, player ids, file contents or provider messages. It has no observer in Shipping.
Run `Automation RunTests UnrealExtendedSave.GameplayTrace` in a Development Editor for an offline
check with the Local provider.

## Making things saveable

| What | How |
|:--|:--|
| An actor | Add the **Saveable** component. Tick **SaveGame** on the variables to keep (Blueprint variable → Advanced), or `UPROPERTY(SaveGame)` in C++. The transform is saved by default. |
| The actor's components | Their SaveGame variables are saved too (`bSaveComponents`). |
| A placed actor that gets destroyed (pickup, enemy) | Stays destroyed after loading (`bRememberDestruction`). |
| An actor spawned at run time | Spawned again on load, then restored. Its class must have a Saveable component. |
| A player's pawn, controller or player state | Add **Saveable** as to any actor. The game creates these itself, so a load restores them and never spawns them. See [Players and co-op](#players-and-co-op). |
| The game mode, the game state, a child actor | The same: restored, never spawned. |
| Any other actor the game spawns itself every time | Give its Saveable component a **Save Id** and turn **Respawn on Load** off. It then finds its state and is not there twice. |
| A manager, quest log, inventory subsystem | Implement **Saveable** (`IESaveable`), return a fixed id from **Get Save Id**, call **Register Saveable**. |
| Progress for one playthrough | Put the fields in a `USaveGame` subclass and call **Get Save Object** with target **Slot**. |
| Unlocks and counters across playthroughs | Use **Get Save Object** with target **Profile**, or register a Saveable with `EESaveTarget::Profile`. |

### Save objects and the profile

```cpp
UESaveSubsystem* Save = UESaveSubsystem::Get(this);
Save->GetSaveObject<UMyProgress>()->Money += 50;
Save->GetProfileObject<UMyProfile>()->Unlocks.AddUnique(TEXT("SecretEnding"));
Save->RequestSave();
Save->RequestProfileSave();
```

Use concrete `USaveGame` subclasses for `UMyProgress` and `UMyProfile`. Their reflected fields
are saved without a SaveGame mark, except for transient fields. The subsystem keeps one instance
per class and target. A new game resets slot objects in place. Loading a slot leaves the profile alone.
For class-specific upgrades, derive from [UESaveObject](Source/ExtendedSave/Public/ESaveObject.h),
raise `DataVersion` and implement `OnUpgrade`. To import an existing Unreal save, load it with
the game's previous loader and pass the resulting object to `AdoptSaveObject` with the intended target.
Verify the new file under a separate name before retiring the original.

**On Before Save** and **On After Load** (on the interface and the component) let objects copy
runtime state into SaveGame variables and rebuild from them.

Every kind of variable can be saved, with its exact value: structs, lists, sets, maps, instanced structs,
soft and weak references.

- **A struct** is saved whole. If some of its fields are ticked, only those are.
- **A reference** to another saveable actor, its component or a registered object comes back, also when that
  actor was spawned at run time. Before **On After Load** runs, every actor of the level has its values.
- **An object inside a variable**, such as an item in an inventory, is saved with its ticked variables and
  created again on load.
- **Changing your variables.** The reader skips removed fields and leaves new ones at their defaults.
  It follows C++ core redirects for renames. Check type conversions against existing saves and add
  a [migration](#versions-and-migrations) for changes the reader cannot handle.

### Players and co-op

- Each player gets their own state back. Local players are told apart by their index, others by
  their online id, or by their name when the game uses no online service.
- A load restores a player once, as soon as they have a pawn. Someone who joins later gets their
  state when they join. **Restore Player** does it again, for a player who left and comes back.
- From level to level the game carries its players' state itself; the plugin does not touch it.
- The server saves replicated actors. On a client they are left alone.

## Saving and loading

```cpp
UESaveSubsystem* Save = UESaveSubsystem::Get(this);
Save->SetSlotExtra(TEXT("Difficulty"), TEXT("Hard"));
Save->SaveSlot(TEXT("Slot1"), [](const FEFResult& Result) { ... }, TEXT("Chapter 3 - The Docks"));
Save->LoadSlot(TEXT("Slot1"), EESaveLoadMode::OpenSavedLevel);
```

Blueprint: **Save Game To Slot (Extended)**, **Load Game From Slot (Extended)**, **Get Save
Slots** (for a load menu, newest first, without loading them), **Delete Save Slot**, **Start
New Save Game**.

- **Apply To Current World** restores what exists now and respawns saved run-time actors.
- **Data Only** restores saved objects and leaves level selection to your game.
- **Open Saved Level** opens the level the save was made in, also when it is the current one, so
  placed actors destroyed after the save are back. The first placed Saveable to begin play restores
  the group for its level. A host takes the connected players along.
  When the level no longer exists, the load fails with `LevelNotFound` and the running game goes on.
- Saves, loads, deletes and syncs run one at a time, in the order they were asked for. While a load
  opens its level, the others wait until it is there.
- **Delete Save Slot** takes the slot off the list at once; its files go when it is their turn.
- **On Slots Changed** (on the subsystem) says when to refresh a load menu.
- The state of a streaming level that unloads is kept in memory, so it comes back when the level
  streams in again and is part of the next save (`bKeepStateOfUnloadedLevels`).
- `RequestSave()` combines requests within `RequestSaveDelaySeconds` (0.5 seconds by default).
  It targets the active slot or the autosave slot. `SaveNow()` waits for the local write.
- `SetSavingBlocked(Reason, true)` blocks slot writes. Direct writes return `Blocked`,
  requests wait and autosaves skip. Clear each reason to resume. Profiles and loads remain available.
- Game instance shutdown drains queued writes and pending requests. Enable `bSaveWhenGameCloses` for an
  additional save of an eligible running game to `ClosingSlotName` or the autosave slot.
- Use `StartNewGameInLevel` to leave the current level without carrying its state into a new game.

## Crash-safe saves

With `bKeepBackup` (on by default) each save is written over the *older* of two files, so the
last good save is never touched while a new one is written. Every file ends with a checksum, so a
save that was cut short or damaged is recognized, and loading falls back to the other copy. The load
callback and the **Extended.Save.Loaded** message then report **Restored From Backup**.

The list of slots is written twice as well. If both files are lost, it is put together again from the
slots themselves, where the platform can list its files.

## Versions and migrations

The [file format](Source/ExtendedSave/Private/ESaveFile.h) and the game's schema are separate.
Slot formats 1 and 2 and unsealed 0.1 files are no longer supported. A sealed older slot can
return `OldFormat` and be replaced by a later write. Preserve originals and use a compatible
older reader to export their data before upgrading. A schema migration only runs after decoding.
If your game shipped with plugin 0.1, also raise `CurrentSchemaVersion` in the update. Those
builds predate the file format number.

Every save records `CurrentSchemaVersion`. When the saved data changes in a way old saves can't
load as they are, bump the version and add a **UESaveMigration** subclass (Blueprint or C++)
whose **From Version** is the old version. Loading runs every step up to the current version.
`RenameSavedProperty` handles renamed variables. Use `GetSavedVariable`, `SetSavedVariable`
and `RemoveSavedVariable` to change individual values in a migration.

### Formatted text across build targets

The [writer](Source/ExtendedSave/Private/ESaveValueArchive.h) filters editor-only data so packaged
games can read formatted `FText` without the editor's developer notes. Each [record's build information](Source/ExtendedSave/Private/ESaveGameData.cpp)
stores that choice. A partially updated slot can contain both old and new records.

Older build descriptors lack this flag, so the reader uses the original native behavior. For UE 5.8
or 5.9 editor saves written before the fix, keep a backup and resave the affected records in the
same editor with the updated plugin before transferring them to a packaged game.

### Pending game migrations

For each game, load copies of representative player saves in the updated build, check Blueprint
references and run the game's migration tests. The [cross-engine checks](#cross-engine-checks)
use generated samples and cannot establish that a game's historical data survives.

| Game | Migration to verify |
|:--|:--|
| Stonehollow (UE 5.9) | Move the profile out of the statue registry slot. Verify that `RequestSave` can replace the game's own request batching. Disable Steam Auto-Cloud for these files before enabling [Steam saves](#steam). |
| Odysseus (UE 5.8) | Adopt the existing save object as the profile. Verify the timer, quit save and Steam copy before retiring the game's own handlers. |
| Grandfather's Quarry (UE 5.9) | Use the same save object class for Journal, Quit and Auto slots. Keep the profile separate and preserve the existing photo files. |

### Saves of a newer version

Every file also carries the plugin's own **file format** number, so that a later version of the plugin
can change how it saves. A game that is one update behind leaves a save alone when its schema version or
its file format is newer. That happens on a player's second computer, or when they leave a beta branch.

- Loading it fails with `NewerVersion`. The older copy is not loaded in its place, because the player
  would go on from there and leave the newer progress behind.
- Nothing is saved over it, autosaves included: the save fails with `NewerVersion`. Deleting the slot
  frees it.
- In the cloud it stays as it is, whatever `CloudConflictPolicy` says, and the save on this machine is
  kept too. Both meet once the game is updated.

**Is Save From Newer Version** tells a load menu which slots need an update of the game.

## Autosave

- `AutosaveIntervalSeconds` saves to `AutosaveSlotName` on a timer. The timer skips the levels in
  `LevelsWithoutAutosave`. It also skips a level without saveable actors when the save holds actors,
  or when no game was started, loaded or saved yet, so a main menu never overwrites the autosave.
- **Request Autosave** saves now, in any level (checkpoints, level exits), or right after a save or
  load that is still running.
- **Set Autosave Blocked** (Reason, true/false) blocks autosaves during cutscenes, combat or
  menus. Each reason is on or off (blocking it twice still takes one unblock); autosave resumes
  when no reason is left.

## Steam

Turn on **Save to Steam**, and every slot is kept on Steam Cloud as well as on the player's machine.
The game's own code and Blueprints stay as they are.

1. Enable **Unreal Extended Steam** and set your app id under **Extended Steam**.
2. Turn on **Save to Steam** in the Extended Save settings. Play-in-editor stays local unless you
   turn on **Save to Steam in Editor** too, so test saves never reach your own Steam Cloud.
3. In Steamworks, open the app's Steam Cloud settings, set **Byte quota per user** and **Number of
   files allowed per user**, and publish. Each slot takes one file. A deleted slot leaves a tiny one
   behind for 60 days, which tells the player's other machines to delete it too.
4. Leave Steam Auto-Cloud off for these saves (`Saved/SaveGames`). Two syncs of the same saves would
   get in each other's way.

What the player gets:

- **At the start of the game** every slot is compared with Steam, before anything is loaded. Saves
  from their other machines come down, saves made offline go up.
- **After a save** the save node answers when the slot is on Steam too. That normally takes
  milliseconds, and never more than 3 seconds.
- **Without Steam** (offline, not running, cloud full) the game saves on this machine as usual. The
  slots go to Steam by themselves once it is there again.
- **On a shared machine** each Steam user has their own slots. Slots from before Steam saves were
  turned on go to the first Steam user who plays. When Steam is not running, the game goes on with the
  slots of the user who played last.
- **A deleted slot** is deleted on their other machines as well, unless they have played it there
  since: progress is worth more than the delete.
- **A slot that is being played** is never swapped under the running game.
- **A damaged slot** is fetched from Steam when no copy on this machine can be read.

When only one side has changed, that side is copied, whatever the clocks of the machines say. When a
slot changed on both sides, `CloudConflictPolicy` decides: the newest save, this machine's or the
cloud's. Choose **Ask Player** when it matters: a new game started on a machine without Steam is
newer than the long one in the cloud. Then show the player both saves (**Get Cloud Conflicts**, **Get
Cloud Conflict**) and answer with **Resolve Cloud Conflict**. **On Cloud Conflict** tells when one
comes up, which is often while the game starts, before the first menu.

For an options menu:

- **Set Steam Save Enabled** is the player's own choice. It is remembered on their machine and goes
  before the project setting.
- **Get Steam Save State** says whether saves are off, up to date, syncing, waiting for Steam or in
  conflict.
- **Sync Saves With Steam** waits for a sync, for example before showing a load menu.

## Other cloud stores

With `bUploadToCloud`, every slot is uploaded in the background after it is saved, to the store that
serves cloud storage in **Extended Platform** (EOS, Firebase, or Local for testing). A save made
before the player signed in, or without a connection, goes up later, and never to another user's
cloud. **Sync Save Slot From Cloud** brings one slot in line: it downloads a save made elsewhere and
uploads one made here, with the same `CloudConflictPolicy`.

With **Save to Steam** on, slots go to Steam only.

A cloud file that is not from this plugin is never overwritten. If the game keeps such files, set
`CloudFilePrefix` to keep the slots apart from them.

## Messages and status

- Message bus: **Extended.Save.Saving** (before capture), **Extended.Save.Saved**,
  **Extended.Save.Loaded** and **Extended.Save.SlotsChanged**, all with an `FESaveMessage` payload.
- `Extended.Status` shows the active slot, the slot count, live saveables, queued requests,
  autosave blockers and the Steam state.

## Tests

Run `Automation RunTests UnrealExtendedSave`. The tests run offline, with the Local provider in the
place of Steam, and cover:

- round trip of actor, component, object and value state;
- removal of actors spawned after the save, and players' actors that are never spawned;
- fallback to the backup when the newest copy is damaged or cut short;
- rebuilding a lost list of slots and rejecting obsolete slot formats;
- save objects, marked variables, independent profile progress and profile merging;
- requests coalesced during a block, synchronous saves, and draining queued writes on shutdown;
- deletes and autosaves asked for while a save runs;
- migration of a renamed property;
- the [reader policy for formatted `FText`](#formatted-text-across-build-targets) in old and new records;
- saves of a newer version, which are neither loaded nor replaced, here or on Steam;
- slot-name rules;
- Steam saves: another computer, deletes, saving without Steam, a conflict the player resolves.

### Cross-engine checks

On Windows, run the [check script](Scripts/check_engines.py) from the framework root with Python 3.9+
and Unreal's C++ build tools. Supply your engine paths and a short work path outside the repository.

```powershell
python UnrealExtendedSave/Scripts/check_engines.py --work D:/SaveCheck --engine D:/UE_5.6 --engine D:/UE_5.8 --engine D:/UE_5.9
```

The script creates isolated projects and runs the full editor suite and a packaged Development game
on each engine, oldest first. Each process reads its own sample and all earlier samples from this run.
Moving saves to an older engine is unsupported. Use `--skip-packaging` for editor checks alone.

In `<work>/Results/<time>`, look for `PASSED everywhere` in `summary.txt`. Each `Report_*.txt`
lists the sample readbacks, size and timing for 500 actors, and the final result. See
[Save compatibility](../Tests/IntegratedVerification.md#save-compatibility) for results and coverage limits.

To run the value check alone, use `UnrealExtendedSave.Values` in editor automation or
`-ExecCmds="Extended.Save.Check"` in a packaged Development game. The default sample directory
is `Saved/ExtendedSave/Check`. Use `-SaveCheckDir=` to share a fresh directory across runs.

## Conventions

This plugin follows the repository's [ARCHITECTURE.md](../ARCHITECTURE.md).
