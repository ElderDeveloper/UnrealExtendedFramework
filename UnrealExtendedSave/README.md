# Unreal Extended Save

Save games that work the same in every project: slots for the player's games and a profile for the player,
both safe when the game crashes in the middle of a save. Autosave, old saves, Steam and other clouds are
part of it.

There are two ways to save, and a game can use one or mix them:

- A **save object** is a class of your own with everything in it that belongs together: money, quests,
  unlocks. All of it is saved.
- An **actor in the level** gets the **Saveable** component, and you tick the variables that are saved.

Requires **Unreal Extended Foundation 1.13** or a later 1.x version. [Steam saves](#steam) also need **Unreal Extended
Steam**. Without it everything else works the same, and saves stay on the player's machine.

**Before you update a game that has saves already**, copy them and read [Versions and migrations](#versions-and-migrations).

- [Setup](#setup) · [Save objects](#save-objects) · [The player's profile](#the-players-profile) ·
  [Actors and other objects](#actors-and-other-objects) · [Saving and loading](#saving-and-loading)
- [Crash-safe saves](#crash-safe-saves) · [Versions and migrations](#versions-and-migrations) ·
  [Steam](#steam) · [Other cloud stores](#other-cloud-stores)
- [Look into a save](#look-into-a-save) · [Move an older game here](#move-an-older-game-here) ·
  [Messages and status](#messages-and-status) · [Tests](#tests)

## Setup

1. Enable **Unreal Extended Save** (it enables the foundation).
2. Open **Project Settings → Extended Framework → Extended Save** if you want autosave, a save when the
   window closes, Steam saves or cloud upload. The defaults work as they are.

## Save objects

Make a class based on **ESaveObject**, in C++ or Blueprint, and ask for it wherever you need it:

```cpp
UCLASS()
class UMyProgress : public UESaveObject
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadWrite, Category = "Progress")
	int32 Money = 0;
};

UESaveSubsystem* Save = UESaveSubsystem::Get(this);
Save->GetSaveObject<UMyProgress>()->Money += 50;
Save->RequestSave();
```

In Blueprint the same nodes are **Get Save Object** and **Request Save**.

- **There is always one.** The plugin makes the object, one of each class. A new game gives it its defaults and
  a load gives it the saved values, but it stays the same object, so you can keep it in a variable.
- **Everything in it is saved**, ticked or not, except variables marked `Transient`. A value that equals its
  default is saved too.
- **Objects inside it** are saved with it and made again on load, such as the items of an inventory.
- **On Before Save** and **On After Load** let it copy state in and rebuild what it needs. On After Load runs each
  time it got values, also the defaults of a new game.

Any other `USaveGame` class works in the same way. A class based on Unreal's `ULocalPlayerSaveGame` keeps its
version number and its events.

## The player's profile

The profile is for what belongs to the player and not to one game: unlocks, lifetime stats, seen tutorials.
Loading an old slot or starting a new game takes nothing away from it.

```cpp
Save->GetProfileObject<UMyUnlocks>()->Unlocks.Add(TEXT("SecretEnding"));
Save->RequestProfileSave();
```

In Blueprint: **Get Profile Object** and **Request Profile Save**.

- It is there before the first level opens.
- It is written when you ask for it, after each slot that is saved, and when the game closes. When nothing in it
  changed, nothing is written.
- **Reset Profile** gives everything in it its defaults, for "delete my progress" in an options menu.
- When a profile is replaced, registered objects get their default SaveGame fields before the incoming records
  are applied. **On After Load** also runs for objects missing from that profile. This includes a profile reset
  on another device. Starting a new game leaves the profile alone.

When the player used two machines and both have something new, the profile is merged. Implement **On Merge** on the
object and take over what must not be lost:

```cpp
virtual bool OnMerge_Implementation(UObject* Other) override
{
	Unlocks.Append(CastChecked<UMyUnlocks>(Other)->Unlocks);
	return true;
}
```

An object without On Merge is taken from the machine that saved last. **Profile Conflict Policy** in the settings can
choose one side for the whole profile instead.

## Actors and other objects

| What | How |
|:--|:--|
| An actor | Add the **Saveable** component. Tick **SaveGame** on the variables to keep (Blueprint variable → Advanced), or `UPROPERTY(SaveGame)` in C++. The transform is saved by default. |
| The actor's components | Their SaveGame variables are saved too (`bSaveComponents`). |
| A placed actor that gets destroyed (pickup, enemy) | Stays destroyed after loading (`bRememberDestruction`). |
| An actor spawned at run time | Spawned again on load, then restored. Its class must have a Saveable component. |
| A player's pawn, controller or player state | Add **Saveable** as to any actor. The game creates these itself, so a load restores them and never spawns them. See [Players and co-op](#players-and-co-op). |
| The game mode, the game state, a child actor | The same: restored, never spawned. |
| Any other actor the game spawns itself every time | Give its Saveable component a **Save Id** and turn **Respawn on Load** off. It then finds its state and is not there twice. |
| An object that is not an actor, such as an inventory subsystem | Implement **Saveable** (`IESaveable`), return a fixed id from **Get Save Id** and call **Register Saveable**. Slot and profile objects share a single set of ids. Repeating a registration leaves unsaved changes intact. |

Every kind of variable can be saved, with its exact value: structs, lists, sets, maps, instanced structs, soft and
weak references.

- **A struct** is saved whole. If some of its fields are ticked, only those are.
- **An object inside a variable** is saved with its ticked variables and made again on load.
- **A variable that points to another saved actor**, its component or a saved object comes back, also when that actor
  was spawned at run time. Before **On After Load** runs, every actor of the level has its values.
- **An actor whose level may be unloaded** needs a **Save Reference** instead: keep what **Make Save Reference** gives
  you, and ask **Find Referenced Object** when you need the actor. It returns nothing while the actor is not there.

When a level starts, its actors have their saved state before the first of them begins play. The state of a streaming
level that unloads is kept in memory, so it comes back with the level and is part of the next save
(`bKeepStateOfUnloadedLevels`).

### Players and co-op

- Each player gets their own state back. Local players are told apart by their index, others by
  their online id, or by their name when the game uses no online service.
- A load restores a player once, as soon as they have a pawn. Someone who joins later gets their
  state when they join. **Restore Player** does it again, for a player who left and comes back.
- From level to level the game carries its players' state itself; the plugin does not touch it.
- The server saves replicated actors. On a client they are left alone.

## Saving and loading

| To | Use | |
|:--|:--|:--|
| Save now and hear when it is done | **Save Game To Slot (Extended)**, `SaveSlot` | The save has the state of this moment. The game goes on while it is written |
| Save whenever something changed | **Request Save** | Requests close together become one save, half a second after the first (`RequestSaveDelaySeconds`). It goes into the slot that is played, or into the autosave slot when there is none yet |
| Save before something ends | **Save Game Now**, `SaveNow` | The game waits until the file is written. `SaveProfileNow` does it for the profile alone |
| Allow no save for a while | **Set Saving Blocked** (Reason, true/false) | For a cutscene or the final fight. A requested save waits, and one that was called before goes on; the profile is still saved |
| Load | **Load Game From Slot (Extended)**, `LoadSlot` | In one of three modes, see below |
| Start over | **Start New Save Game In Level** | Objects get their defaults, and the first level opens |
| Show a load menu | **Get Save Slots** | Newest first, with name, time, play time and level, without loading them |
| Show the image of a slot | **Load Save Slot Thumbnail**, `LoadSlotThumbnail` | The one that **Set Next Save Thumbnail** stored with the save. **Has Thumbnail** in the list says whether there is one |
| Delete | **Delete Save Slot** | On this machine and on Steam |

```cpp
Save->SetSlotExtra(TEXT("Difficulty"), TEXT("Hard"));  // anything a load menu should show
Save->SetNextSaveThumbnail(PngBytes);                  // and its image
Save->SaveSlot(TEXT("Slot1"), [](const FEFResult& Result) { ... }, TEXT("Chapter 3 - The Docks"));
Save->LoadSlot(TEXT("Slot1"), EESaveLoadMode::OpenSavedLevel);
```

**Images in a load menu.** Every save writes the whole list of slots, so the list has no images in it. Ask for the image
of each slot that the menu shows, and again after **On Slots Changed**. It comes as the PNG or JPEG bytes that were stored,
and Unreal's **Import Buffer as Texture 2D** makes a texture of them. Before 0.4 **Get Save Slots** gave the images too, so
a menu that showed them needs the new node. The images in older saves are still there.

```cpp
Save->LoadSlotThumbnail(Slot.SlotName, [this](const FEFResult& Result, const TArray<uint8>& ImageBytes) { ... });
```

The three ways to load:

- **Open Saved Level** opens the level the save was made in, also when it is the current one, so that placed actors
  destroyed after the save are back. A host takes the connected players along. When the level no longer exists, the load
  fails with `LevelNotFound` and the running game goes on.
- **Apply To Current World** restores what exists now and spawns saved run-time actors again.
- **Data Only** gives save objects and registered objects their values and leaves the levels to the game. Whatever level
  opens next is restored as usual.

Saves, loads, deletes and syncs run one at a time, in the order they were asked for. **On Slots Changed** (on the
subsystem) says when to refresh a load menu.

**Which state a save has.** **Save Slot** takes the state within the call, so the next line may open another level, start
a new game or block saving. A save that has to wait for its turn takes the state when it is its turn. One that is asked
for inside **On After Load** or another callback of a load waits until all of them are done.

Starting a new game finishes pending saves for the outgoing game when saving is allowed. It cancels an unfinished
load and the slot saves queued behind that load. A successful load discards any delayed **Request Save** from the
previous game. Deleting the target slot also retires its delayed request. A late write can still report its own
result, but cannot change the slot selected by a new game or a later **Save Now**.

A successful **Save Now** also satisfies earlier requests for the same slot in this game. Changes requested from
the capture callbacks get their own save. Requests after a queued load belong to the incoming game.

Use a distinct name for each system that writes to Unreal's save directory. The plugin checks the destination
before replacing a slot or profile and checks both copies before deleting a slot. Native Unreal saves such as
settings files and Extended SQL platform saves block replacement with `Blocked`. Asynchronous saves read an
existing destination through the platform's asynchronous storage API. A blocking save or shutdown can finish an
outstanding check on the game thread. If a slot write fails, the active slot keeps its previous metadata and
a pending thumbnail remains available for the next successful write. A file with nothing in it, as a full disk or
a power cut can leave it, blocks nothing.

The slot list also checks each destination, including the mirror. While an unrelated file has one of its two names,
or another program holds one of its files, the list goes on in the other file alone. On a full disk the last good
list stays as it is. A torn list with a matching Unreal header and index class can be repaired without loading its
damaged body.

Call **Save Now** and **Save Profile Now** outside capture and restore callbacks. A nested synchronous save can
return `Blocked`. Use **Request Save** to schedule a subsequent change.

### Large saves

Slot and profile writes capture game objects and serialize a private byte snapshot on the game
thread, within the call. For bodies of at least 256 KiB, a worker compresses that snapshot and calculates its
checksum. The worker has no references to live objects. Smaller bodies, platforms without a usable
thread pool and new requests during engine exit use the inline path. The file format is unchanged.

Use **Save Slot** or **Request Save** during gameplay. **Save Now**, **Save Profile Now**, **Peek Slot**
and shutdown may wait for a pending worker and platform I/O. A blocking operation takes over the
pending write once. A late callback cannot submit the same snapshot again.

### When the game closes

Whatever was asked for is still written: a save that waits for its turn, a requested save, and the profile. Turn on
**Save When Game Closes** and the game also saves then, into the autosave slot or one of its own (`ClosingSlotName`). It
does not in a main menu, during a load, or while saving is blocked. Like an [autosave](#autosave) it is a copy beside
the slot that is played. This works when the player quits or closes the window, and when
play-in-editor stops. A crash or a killed process saves nothing more.

### Autosave

- **An autosave is a copy beside the slot that is played.** **Request Save**, and **Save Now** without a name, go on to
  save into that slot. Only a game that has no slot yet goes on in its autosave.
- `AutosaveIntervalSeconds` saves to `AutosaveSlotName` on a timer. The timer skips the levels in
  `LevelsWithoutAutosave`. It also skips a level without saveable actors when the save holds actors,
  or when no game was started, loaded or saved yet, so a main menu never overwrites the autosave.
- **Request Autosave** saves now, in any level (checkpoints, level exits), or right after a save or
  load that is still running.
- **Set Autosave Blocked** (Reason, true/false) blocks autosaves only. Each reason is on or off (blocking it twice still
  takes one unblock); autosave resumes when no reason is left.

## Crash-safe saves

With `bKeepBackup` (on by default) each save is written over the *older* of two files, so the
last good save is never touched while a new one is written. Every file ends with a checksum, so a
save that was cut short or damaged is recognized, and loading falls back to the other copy. The load
callback and the **Extended.Save.Loaded** message then report **Restored From Backup**.

A slot can reach disk before its list entry. Before rotating the files, Save checks the local copies and
uses the latest valid revision as the parent of the next save. An existing slot therefore requires extra
reads before it is written. A newer revision that appears after them blocks the write. Before accepting a cloud
replacement or deletion, Save also checks the listed progress against the files on disk.

After a successful rotation in this game instance, the next update normally reads each of the
two files once. Save verifies the listed revision first and checks the destination after
compression. This saves one full read of the backup. The hint is in memory only. It never grants
permission to replace a file. The first update after restarting, a missing or damaged source, or a
mismatch with the list uses the full scan, which can require three reads. These counts exclude the
slot list, profile, retries and shutdown readback.

An unexpected newer destination blocks the write and leaves that file intact. The next request
rescans both copies. If the verified source disappears during compression, Save also
stops the rotation to protect the remaining backup. Loading verifies each file once and reuses the
result only for that unchanged buffer.

The platform **User Index** belongs to the loaded list for the lifetime of the game instance.
Changing it in settings suspends access to that list and prevents pending writes from targeting
a different user. Restore the original value or start a new game instance for the new platform user.

The list of slots is written twice as well. If both files are lost, Save scans candidate files on platforms
that support enumeration. This also recovers slots with just one copy. A file whose embedded name belongs to
a different slot is skipped. A crash in the middle of a delete leaves the whole slot or none of it.

## Versions and migrations

Most changes to your game need nothing. Before a release, load copies of real saves in the new build all the same.

| You | An old save |
|:--|:--|
| Add a variable | It keeps its default |
| Remove a variable | Its value is passed over |
| Change a number to another kind of number, or a name to a string | The value is converted |
| Rename a C++ variable, class or enum value | It follows Unreal's core redirect (`PropertyRedirects`, `ClassRedirects`, `EnumRedirects`), which you add to `DefaultEngine.ini` anyway |
| Move or rename a Blueprint class | Add `PackageRedirects` for a new folder and `ObjectRedirects` for a new name. The redirector asset in the content folder is not in a packaged game |
| Rename a Blueprint variable | In a packaged game this needs **Blueprint Property Guids Cooking Method** in the project's Cooker settings, set before the release. Without it, rename the variable in a migration |
| Rename a placed actor, or move its level | It counts as another actor. Set the **Save Id** of its Saveable component to the old id, such as `/Game/Maps/Town:Chest_3`; a [dump](#look-into-a-save) shows it |

**A save object that needs a repair** gets a higher **Data Version**. **On Upgrade** then runs for each save that was
made with a lower one, before On After Load:

```cpp
virtual void OnUpgrade_Implementation(int32 SavedVersion) override
{
	if (SavedVersion < 2)
	{
		Money *= 100;  // counted in coins before, now in cents
	}
}
```

**Everything else** goes into a migration. Raise **Current Schema Version** and add a **UESaveMigration** (Blueprint or
C++) whose **From Version** is the old one. Every load runs the steps up to today's version, for slots and for the
profile. In a migration **Rename Saved Property**, **Rename Record**, **Get / Set / Remove Saved Variable** and, in C++,
`ReadSavedVariables` and `WriteSavedVariables` change what is in the save.

A version without a migration is allowed. If an upgrade needs to run and a configured class cannot load, or two
steps claim the same applicable **From Version**, the load returns `MigrationFailed` before applying any step.
The current game stays active. A profile that fails migration stays locked to protect its file.
Check the return value from `WriteSavedVariables`. An unsupported live object reference leaves the record unchanged
and returns false. Numeric values can pass through text in scientific notation. Unsigned 64-bit integers retain
their full range when the destination is also a 64-bit unsigned field.

Check the result of `ReadSavedVariables` during migration. An inconsistent element count, a map key collision
or a numeric conversion that collapses distinct set elements leaves that collection unchanged and returns
false. Other readable fields in the same record can still be restored.

### Saves of older versions of this plugin

The plugin writes slot format 4 and also reads 3, which the last builds of 0.2 wrote. It does not read what 0.1 and the
first builds of 0.2 wrote. Loading such a slot fails, with `OldFormat` where the file says what it is, and the next save
into it replaces it. If a game of yours has saves from then, copy the files before you update, and read them with a build
that still has the older plugin.

If the game was released with 0.1, also raise **Current Schema Version** in the update. Those builds do not know the
plugin's own format number, but they leave a save of a newer version of the game alone.

### Saves of a newer version

A game that is one update behind must not damage newer progress. That happens on a player's second computer, or when
they leave a beta branch. A build leaves a save alone when its schema version is higher than its own, or when a later
version of this plugin wrote it. So raise **Current Schema Version** in an update whose saves the older build must not
touch, also when there is nothing to migrate.

- Loading it fails with `NewerVersion`. The older copy is not loaded in its place, because the player
  would go on from there and leave the newer progress behind.
- Nothing is saved over it, autosaves included. Deleting the slot frees it.
- In the cloud it stays as it is, whatever `CloudConflictPolicy` says, and the save on this machine is
  kept too. Both meet once the game is updated.
- A profile of a newer version is left alone as well: the game goes on with an empty one, and **Can Save Profile** says
  no.

**Is Save From Newer Version** tells a load menu which slots need an update of the game.

### Formatted text across build targets

The [writer](Source/ExtendedSave/Private/ESaveValueArchive.h) filters editor-only data so packaged
games can read formatted `FText` without the editor's developer notes. Each [record's build information](Source/ExtendedSave/Private/ESaveGameData.cpp)
stores that choice. A partially updated slot can contain both old and new records.

Older build descriptors lack this flag, so the reader uses the original native behavior. For UE 5.8
or 5.9 editor saves written before the fix, keep a backup and resave the affected records in the
same editor with the updated plugin before transferring them to a packaged game.

## Steam

Turn on **Save to Steam**, and every slot and the profile are kept on Steam Cloud as well as on the player's machine.
The game's own code and Blueprints stay as they are.

1. Enable **Unreal Extended Steam** and set your app id under **Extended Steam**.
2. Turn on **Save to Steam** in the Extended Save settings. Play-in-editor stays local unless you
   turn on **Save to Steam in Editor** too, so test saves never reach your own Steam Cloud.
3. In Steamworks, open the app's Steam Cloud settings, set **Byte quota per user** and **Number of
   files allowed per user**, and publish. Each slot takes one file, and the profile one. A deleted slot leaves a tiny one
   behind for 60 days, which tells the player's other machines to delete it too.
4. Leave Steam Auto-Cloud off for these saves (`Saved/SaveGames`). Two syncs of the same saves would
   get in each other's way.

What the player gets:

- **At the start of the game** every slot is compared with Steam, before anything is loaded. Saves
  from their other machines come down, saves made offline go up.
- **After a save** the save node answers when the slot is on Steam too. That normally takes
  milliseconds, and never more than 3 seconds.
- **When the game closes**, the game gives Steam the latest verified save and profile. If the latest file is
  missing or damaged, an older backup cannot replace the copy on Steam during shutdown. A timed-out Steam
  write leaves the local save for the next sync.
- **Without Steam** (offline, not running, cloud full) the game saves on this machine as usual. The
  slots go to Steam by themselves once it is there again.
- **On a shared machine** each Steam user has their own slots and profile. Those from before Steam saves were
  turned on go to the first Steam user who plays. When Steam is not running, the game goes on with the
  saves of the user who played last. A cloud comparison stops if the account changes or Steam saves are turned off.
  The first transfer records the source revisions in the adopting user's slot list before copying. It verifies
  each destination against its source. After an interruption the same user retries the unfinished slots on the
  next start. A valid destination takes precedence, and a deleted transfer stays deleted. Original files are kept.
  This retry list is created for new transfers. It cannot reconstruct missing history from earlier builds.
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

The player is never asked about the profile: it is [merged](#the-players-profile). When a newer one arrives, its objects
get the new values and **On Profile Loaded** is called.

For an options menu:

- **Set Steam Save Enabled** is the player's own choice. It is remembered on their machine and goes
  before the project setting.
- **Get Steam Save State** says whether saves are off, up to date, syncing, waiting for Steam or in
  conflict.
- **Sync Saves With Steam** waits for a sync, for example before showing a load menu.

## Other cloud stores

With `bUploadToCloud`, every slot and the profile are uploaded in the background after they are saved, to the store that
serves cloud storage in **Extended Platform** (EOS, Firebase, or Local for testing). A save made
before the player signed in, or without a connection, goes up later, and never to another user's
cloud. **Sync Save Slot From Cloud** brings one slot in line: it downloads a save made elsewhere and
uploads one made here, with the same `CloudConflictPolicy`. **Sync Player Profile From Cloud** does it for the profile;
call it when the player has signed in.

With **Save to Steam** on, saves go to Steam only.

A cloud file that is not from this plugin is never overwritten. If the game keeps such files, set
`CloudFilePrefix` to keep the saves apart from them. The prefix is part of the cloud identity. Changing it
requires a fresh comparison. Pending uploads and deletions from a different prefix have no authority over the
new files. The default empty prefix keeps the original identity format. With a custom prefix, existing unscoped
sync history is treated as unknown on the first comparison.

## Look into a save

Type `Extended.Save.Dump Slot1` in the console. It writes everything in that slot as text, to the log and to
`Saved/ExtendedSave/Dump/Slot1.txt`. `Extended.Save.Dump profile` shows the profile, and without a name you see what the
running game would save now. Two such files can be compared with any tool that compares texts. In code, **Peek Slot**
reads a slot without loading it, and **Describe** gives the same text. A dump shows everything that is in the save, so
look through it before you send it to someone.

The log names what is not saved, once for each case: an actor class with ticked variables but no Saveable component
(`bReportUnsavedMarks`), a variable that points to something a load could not find again, two actors with the same id.

To follow one save on its way, open **Extended Framework → Foundation →
[Gameplay Event Inspector](../UnrealExtendedFoundation/Docs/GameplayEventInspector.md)** before playing. Look for
`Save.Request`, an optional `Save.Queued`, `Save.Local` and `Save.Result`. A successful save answers for the local copy.
Inspect `Cloud.Compare` and `Cloud.Result` separately for the actual transfer, including conflicts and failures.
`Cloud.Deferred` means cloud storage is disabled or unavailable. A later periodic retry starts its own chain. A Steam
pass has an overall result and individual slot results, including conflicts waiting for the player.

The trace records fixed action and result categories and elapsed times. Save adds no slot names,
paths, player ids, file contents or provider messages. It has no observer in Shipping.
Run `Automation RunTests UnrealExtendedSave.GameplayTrace` in a Development Editor for an offline
check with the Local provider.

### In the editor and in tests

- **Several players in one editor** have saves of their own; the first one uses the normal files
  (`bSeparateSavesInPIE`).
- **Automation tests** never touch your saves. A game that a test starts has an empty profile and no slots, and what it
  saves is deleted when the test ends.

## Move an older game here

A game that saved with Unreal's own functions can bring its players along. Load the old file once, hand the object over,
and save:

```cpp
if (!Save->HasSavedObject(UMyProgress::StaticClass(), EESaveTarget::Profile) && UGameplayStatics::DoesSaveGameExist(TEXT("OldSave"), 0))
{
	Save->AdoptSaveObject(UGameplayStatics::LoadGameFromSlot(TEXT("OldSave"), 0), EESaveTarget::Profile);
	Save->RequestProfileSave();
}
```

The class can stay as it is. Neither the old object nor its file changes, so an older version of the game still finds it.

### Pending game migrations

For each game, load copies of representative player saves in the updated build, check Blueprint
references and run the game's migration tests. The [cross-engine checks](#cross-engine-checks)
use generated samples and cannot establish that a game's historical data survives.

| Game | What is done | To verify |
|:--|:--|:--|
| Stonehollow (UE 5.9) | On its branch `save-profile`: the player's profile and the host's statues are in the plugin's profile. The game's own loading, queueing and merging of save requests is gone. | Its older test profiles start fresh. No Blueprint may still use the game's own **On Profile Loaded**. Turn Steam Auto-Cloud off for `Saved/SaveGames` before you turn on [Steam saves](#steam). |
| Odysseus (UE 5.8) | On its branch `save-plugin`: its save object is in the profile. Timer, quit save and Steam copy come from the plugin. | The newer of the old local save and the old Steam file is taken over once. Try that with copies of both. |
| Grandfather's Quarry (UE 5.9) | Stays on its own save. That works, and it has parts the plugin has no counterpart for: a quit save that can be loaded once, a load that is done when the call returns, and up to 100 photos in files of their own. Steam Auto-Cloud can keep it on Steam without any code. | If it moves one day: the same save object class for the Journal, Quit and Auto slots, its profile in the plugin's, and the photo files as they are. |

## Messages and status

- Message bus: **Extended.Save.Saving** (before capture), **Extended.Save.Saved**,
  **Extended.Save.Loaded** and **Extended.Save.SlotsChanged**, all with an `FESaveMessage` payload.
- `Extended.Status` shows the active slot, the slot count, live saveables, queued requests, what blocks saving or
  autosaves, and the Steam state.

## Tests

Run `Automation RunTests UnrealExtendedSave.PackForWrite` to check the worker thread, snapshot
isolation and byte compatibility. `UnrealExtendedSave.LargeSlotTakeover` exercises an immediate
blocking read and subsequent writes while callbacks are pending.

Run `Automation RunTests UnrealExtendedSave.LargeSlotRotation` to count reads and time an asynchronous update and
load with two existing copies of a 2 MiB byte array. The test logs elapsed time including frame
waits and verifies the new payload and the previous backup. Use `UnrealExtendedSave.VerifiedFileReads`
to check compressed and uncompressed files, a changed footer and a damaged body.

Run `Automation RunTests UnrealExtendedSave`. The tests run offline, with the Local provider in the
place of Steam, and cover:

- a round trip of an actor, its component, a registered object and a save object, and what lives in it;
- removal of actors spawned after the save, and players' actors that are never spawned;
- fallback to the backup when the newest copy is damaged or cut short, a lost list of slots, and a format that is no
  longer read;
- the profile: beside the slots, written on closing, merged from two computers;
- requested saves, saves at once, blocked saves, and closing the game with saves still waiting;
- the state of the call: what the next line of the game does is not in the save and does not stop it;
- blank files of a slot, the profile or the list of slots, and a list file that another program holds;
- deletes and autosaves asked for while a save runs, and Save Now in between;
- autosaves and the save on closing beside the slot that is played, and requested saves that still go into it;
- thumbnails: read from the slot or its backup, left out of the list, and taken out of a list that an older version wrote;
- native settings files sharing the save directory and pending destination checks at shutdown
- a new game during a write or load, delayed saves at shutdown, and reentrant slot and profile callbacks
- malformed lengths, oversized collections, invalid build data and interrupted slot list updates
- a stale list during local rotation or cloud deletion, changes during capture and remote profile resets
- collection collisions during migration and callbacks during streamed level restoration
- registration during callbacks, references across level changes and migration of a renamed property
- the [reader policy for formatted `FText`](#formatted-text-across-build-targets) in old and new records;
- saves of a newer version, which are neither loaded nor replaced, here or on Steam;
- Steam saves: another computer, deletes and one that a crash cut off, quitting in the middle of a save, saving
  without Steam, a lost list of slots, changes to the remote copy during conflict resolution, interrupted first
  transfers, corrupt local uploads and a change of cloud prefix between sessions.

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

This plugin follows the repository's [ARCHITECTURE.md](../ARCHITECTURE.md). [How it works inside](Docs/HowItWorks.md), and
why, is for whoever changes it.
