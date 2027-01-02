# Platform saves for offline SQL worlds

The experimental [C++ API](Source/ExtendedSQL/Public/ESQLPlatformSave.h) stores a managed SQLite world in the signed-in player's save service. Play runs in memory. The game chooses when to save. A successful SQL command, `Close()` or background flush alone gives no restart guarantee.

The [build rules](Source/ExtendedSQL/ExtendedSQL.Build.cs) enable `ESQL_WITH_PLATFORM_SAVES` for Android, iOS, Mac, Linux, LinuxArm64 and [opted-in console Game and Client targets](CrossPlatform.md#console-integration). Win64 continues to use its existing [native slots](Source/ExtendedSQL/Public/ESQLSlot.h). The two storage formats are separate. Device builds and platform storage qualification are still required. A world that several players share belongs in a [shared world](SharedWorlds.md) instead.

## Open a campaign

Enable UnrealExtendedSQL and its dependencies. Add `ExtendedSQL` to your game module's dependencies. Prepare an [immutable world plan](Worlds.md) with one complete schema per release. Include a staged catalog if the world needs one. Keep the profile and slot IDs stable, lowercase and snake_case.

This example uses one slot per user. The caller supplies the local platform user index, a stable opaque player key and a predicate that checks the exact login session. The predicate must become false on sign-out, user replacement or a new login, even by the same account. Capture a weak account owner and its login generation. Wait for storage and cloud conflict resolution before allowing creation.

```cpp
#include "ESQLPlatformSave.h"

#if ESQL_WITH_PLATFORM_SAVES
static TSharedPtr<FESQLPlatformSave> MakeCampaign(
    int32 UserIndex, FString PlayerKey, TFunction<bool()> IsSameLogin)
{
    auto Provider = IESQLSaveProvider::ForUser(UserIndex, MoveTemp(IsSameLogin));
    if (!Provider) return nullptr;

    FESQLPlatformSlot Slot;
    Slot.UserKey = MoveTemp(PlayerKey);
    Slot.SlotId = TEXT("campaign");
    Slot.Plan.ProfileId = TEXT("adventure");
    auto& Release = Slot.Plan.Releases.AddDefaulted_GetRef();
    Release.Version = 1;
    Release.Schema = TEXT("CREATE TABLE inventory(id INTEGER PRIMARY KEY, amount INTEGER NOT NULL) STRICT;");
    Release.WorldSeed = TEXT("INSERT INTO inventory VALUES(1,10);");
    return MakeShared<FESQLPlatformSave>(Provider.ToSharedRef(), MoveTemp(Slot));
}
#endif
```

Use the handle on the game thread. Keep both the handle and the session returned by `Open`. The handle holds only a weak session reference. Callbacks run on the game thread and can run inline. Keep callback targets alive or capture them weakly.

```cpp
#if ESQL_WITH_PLATFORM_SAVES
// Owned by the game for one login. Construct with MakeShared.
struct FCampaign : TSharedFromThis<FCampaign>
{
    TSharedPtr<FESQLPlatformSave> Store;
    TSharedPtr<FESQLSession> Session;
    FESQLResult LastResult;
    FGuid Confirmed, Attempted;
    int64 SavedRevision = -1;

    // Assign a valid Store from MakeCampaign first. Only create on explicit player intent.
    void Open(bool bCreateIfMissing)
    {
        Store->Open(bCreateIfMissing, [Weak = AsWeak()](FESQLPlatformResult R)
        {
            auto Self = Weak.Pin();
            if (!Self) return;
            Self->LastResult = R.Result;
            if (!R.Result.IsSuccess()) return;
            Self->Session = MoveTemp(R.Session);
            Self->Confirmed = R.Generation;
            Self->Attempted.Invalidate();
            // A fresh or upgraded world still needs a save.
            Self->SavedRevision = -1;
        });
    }

    void Tick()
    {
        if (Session) Session->Update();
    }

    void Save()
    {
        Store->Save([Weak = AsWeak()](FESQLPlatformResult R)
        {
            auto Self = Weak.Pin();
            if (!Self) return;
            Self->LastResult = R.Result;
            if (R.Result.Status == EESQLStatus::OutcomeUnknown) Self->Attempted = R.Generation;
            if (!R.Result.IsSuccess()) return;
            Self->Attempted.Invalidate();
            Self->Confirmed = R.Generation;
            Self->SavedRevision = R.Result.Revision;
        });
    }
};
#endif
```

- Tick the returned session even while waiting for a save. This handle does not register it with `UESQLSubsystem`. The session's normal reads, writes, resident tables and collectors are available. File-based checkpoint scheduling and slot switching still require native storage.
- Call `Open(false, Done)` to load an existing world. `Open(true, Done)` can also start a new world when the slot is missing or deleted. Creation and upgrades stay private until `Save` succeeds. A recreated world gets a new world ID and retains the deletion marker as its on-disk parent until saved. Verify the first save before relying on a new configuration. A world can open in memory and already exceed the storage budget.
- Save after milestones while the game can still tick. SQL collection and capture occupy one writer queue entry. The saved revision includes successful earlier writes and collection. Later writes may already have advanced the session by completion. Keep those changes dirty. A failed or cancelled save can still have committed its collection to memory.
- Show errors to the player and handle `OutcomeUnknown` as described below. Wait for confirmation before reporting a successful save or exiting. On sign-out invalidate the login predicate, cancel any operation, close the session and release both objects. Use fresh objects for the next login. Suspend cancels captures still in the SQL queue, including those awaiting delivery. An operation already using the save service can continue. Drain provider callbacks before unloading the game or plugin modules.

## Paired game data and upgrades

Set `Slot.bPaired = true` before creating the handle. Drain frame writes and pending work. Paired saves return `Busy` during SQL delivery because later callbacks may still need to update game objects. Retry from `OnUpdated` or on a later tick. Pass a valid `USaveGame*` as the second argument to `Save(Done, Game)`. The plugin serializes it on the game thread before SQL collection. Freeze changes to corresponding game state during collection. A paired slot requires paired data on every save.

On a successful load, check `bHasPairedData` and validate the returned `PairedData` against the project's trust policy before deserializing it with `UGameplayStatics::LoadGameFromMemory`. Verify the expected class and game version before applying it. A new, unsaved world has no paired bytes. The plugin never applies objects to the level.

The [loader](Source/ExtendedSQL/Private/ESQLWorld.cpp) checks the stored schema and release history, rebuilds from project SQL, verifies integrity and foreign keys, and checks the world identity against the envelope. The writer tests the captured bytes through this loader before publication, using the live session’s pinned catalog. A failed project check or a reload that changes the revision leaves storage alone. A same-release rebuild keeps accessible hidden SQLite row IDs and skips the world seed so deleted rows stay deleted. New players in `Plan.Players` can still be seeded. Changes to the catalog require a new release. SQL-only worlds can upgrade in memory. Paired loads refuse a release or revision change because actor data needs a matching migration. Retain the original save until the game can reconcile both.

## Recovery and limits

The [Unreal adapter](Source/ExtendedSQL/Private/ESQLPlatformProvider.cpp) maps the index to a platform user, checks the save system and login on completion, and uses [ISaveGameSystem](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/ISaveGameSystem). A null provider means the requested mapping or service is unavailable. Systems that report single-user support accept index zero only. A stable player key also distinguishes users on shared local storage.

The [save handler](Source/ExtendedSQL/Private/ESQLPlatformSave.cpp) derives two keys from profile, slot and player identity. Each [record](Source/ExtendedSQL/Private/ESQLSaveEnvelope.cpp) includes a sequence, generation and parent IDs, metadata, payload lengths and a BLAKE3 checksum. A save reads both records, writes the inactive copy and verifies its size and digest by reading it back. This confirms the provider's readable copy. Cloud synchronization, power-loss durability, authentication and encryption depend on the provider.

| Situation | Game response |
| --- | --- |
| Known slot | Call `Inspect(Done)` for metadata. Keep a project list of logical slot IDs. Inspection verifies the envelope only. A deleted slot reports `NotFound` with `bDeleted` and the marker's generation ID. |
| One damaged copy | Check `bDamagedCopy`. The remaining intact record can load. Two damaged records or damage with no intact sibling stop creation. An invalid SQL world in a valid envelope stops loading. |
| Interrupted first save | Only the original live writer can retry into an absent second copy, and only if the damaged record still has the matching header through its generation ID. The first copy remains untouched during that retry. |
| Access or read failure, newer data, conflicting histories | Stop and resolve the cause. A missing key must be distinguishable from unavailable storage. A stale session cannot replace another generation. |
| Cancel or timeout | `Cancel()` ends the operation for the caller. A 30-second core ticker also bounds the wait while ticking. An outstanding provider write keeps the slot busy until its completion. Synchronous work cannot be preempted by the ticker. |
| `OutcomeUnknown` | Keep the attempted `Generation` and call `Inspect` once the slot is available. Compare its ID with `Attempted` in the example. Unconfirmed replies omit the prior user's world metadata. A matching generation identifies the submission. A different head needs investigation before retrying. Never repeat gameplay grants based on a missing acknowledgement. |
| Delete | Pass the last observed ID to `Delete(Generation, Done)`. Success requires two verified deletion markers. After an interrupted delete, inspect the current ID and repeat deletion to finish both copies. Close the old session. Markers consume storage and do not guarantee secure erasure. |

Use a private `IESQLSaveProvider` implementation if the platform requires a different login, name mapping, mount, commit or conflict workflow. Deliver each completion exactly once on the game thread. Return `NotFound` only for confirmed absence and `Damaged` only for confirmed corruption. Preserve the other key through failed writes and enforce one publisher across devices. The plugin lock covers one process. A store that maps inaccessible data to absence needs a readiness gate or a more precise adapter.

`MaxBytes` defaults to 16 MiB per generation including the header and accepts 4 KiB through 256 MiB. `Plan.MaxImageMB` independently bounds SQL images. Paired data is capped at 64 MiB. Budget for two complete generations, provider staging and temporary in-memory copies. Unreal can allocate a loaded record before the plugin receives its size. SQL capture and a private test reload run on the writer queue and can delay subsequent SQL. The live catalog bytes are shared. The new and prior SQL worlds can coexist during verification. Encoding, validation and world reconstruction can cost game-thread time. Measure on the lowest-memory target.

## Device tests

1. Build with the target's SQLiteCore and run [portable automation](CrossPlatform.md#test-inventory). Check that the engine exports both SQLite serialization APIs and provides a working save system.
2. With disposable users and slots, save, exit, relaunch and compare world ID, revision, inventory, receipts and paired objects. Exercise upgrade, deletion, recreation and a second user.
3. Interrupt each write and its acknowledgement. Test full storage, one damaged record, two damaged records, protected storage, lost service, switching accounts, offline cloud divergence and delayed completion.
4. Measure peak memory, game-thread time, suspend deadlines and recovery on each target. Verify the licensed console provider's user mapping, independent records, commit semantics and certification requirements.
