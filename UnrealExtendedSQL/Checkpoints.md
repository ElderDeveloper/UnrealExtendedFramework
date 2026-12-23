# SQL checkpoints and repeatable random decisions

Use `UESQLCheckpointSubsystem` on the game instance with an open [managed world](Tests/Host/Slots.md). The scheduler uses the existing game-thread collection callback and SQL worker. The current slot storage implementation supports Win64.

## Set up saves in Blueprints

1. Open a managed writer, for example with **Open SQL Durable Profile**. Get the **ESQL Checkpoint Subsystem** for this game instance.
2. Call **Get SQL Save Root** with the profile ID. Append a private directory name such as `automatic` for the slot. The suggested root separates PIE instances. Keep slot directories separate from the writable database.
3. Bind **On Checkpoint**, then call **Configure SQL Checkpoints**. Use a positive interval in real seconds for autosaves or zero for manual checkpoints. Retain defaults to three verified generations. Two is the minimum for pruning and zero keeps all generations.
4. Call **Request SQL Checkpoint** for a manual save. A true return queues a request. Wait for the **Saved** event before using its path. **Failed** includes a reason. A saved result can include a warning if old files could not be retired.
5. Call **Set SQL Save Blocked** with a unique name per system before an operation that spans frames. Release that same name afterward. All blockers must clear before the next save starts. Repeat requests coalesce into one pending save. An in-flight save finishes normally.
6. **Pause SQL Autosave** stops the timer. Manual checkpoints remain available. Resume starts a fresh interval. **Get SQL Checkpoint State** reports blockers, pending work and active publication. **Stop SQL Checkpoints** removes an idle schedule and any deferred request. Closing the session also removes its schedule.

The timer runs during session updates, including while the game is paused if the session is still updated. Each completed attempt resets the timer. An already busy session retries a deferred submission on its next update. The scheduler uses one slot per profile. Reconfigure an idle schedule to select another slot. Set **Paired Save Game** to [capture a USaveGame alongside SQL](QueriesAndSaves.md#pair-a-savegame-with-sql). Leave it empty for SQL-only saves and transforms. The [native paired save API](Tests/Host/Slots.md) also accepts opaque actor bytes.

## Build a continue menu

At a loading barrier, call **List SQL Save Slots** with the root and the release plan. Each immediate child slot contributes its newest verified generation, sorted by file modification time in UTC. The list includes the path, SQL file size, generation number, profile, world ID, schema version, revision, epoch and actor flag. A damaged or inaccessible slot reports its error. Empty and deleted slots are omitted.

Compatibility runs a [private upgrade preview](Persistence.md) against the supplied plan. This can read entire databases. Cache the results for the menu and refresh them after a save. **Latest Compatible SQL Save** selects a compatible SQL-only generation. For a restore, pass its immutable path to **Prepare SQL World** as the source, choose a new writable destination and enable restore. This advances the request epoch. Configure the same slot again to go on saving the restored world there. A world upgraded with **Prepare SQL World** continues in its slot the same way. A running durable world normally reopens its existing working file for recovery. Keep generation paths read-only and account for pruning between listing and use.

## Change data only in the saved copy

Supply the **Transform** array in checkpoint options with registered write commands and their inputs. For example, a project may clear temporary reservations before a player resumes. All parameters bind during configuration. Statements run in one transaction on the private standalone copy. The attached catalog is unavailable there. Project table permissions, expected row counts, constraints and command budgets apply. A refusal discards the candidate. Verification checks integrity, foreign keys and source identity before publication. The new generation records the source revision. Any normal `OnCollect` writes have already committed to the live world.

```cpp
#include "ESQLCheckpoints.h"
#include "Engine/GameInstance.h"

auto* Saves = GameInstance->GetSubsystem<UESQLCheckpointSubsystem>();
FESQLCheckpointOptions Options;
Options.Directory = Saves->GetSQLSaveRoot(ProfileId) / TEXT("automatic");
Options.IntervalSeconds = 120;
Options.Transform.AddDefaulted_GetRef().Command = TEXT("clear_reservations");
FString Error;
if (Saves->ConfigureSQLCheckpoints(ProfileId, Options, Error))
{
    Saves->RequestSQLCheckpoint(ProfileId);
}
```

C++ can subscribe to `OnCheckpointNative` for the same events. Direct `FESQLSession::SaveSlot` callers may set `FESQLSlot::Transform` using `Session->BindBatch` or a plain `FESQLCommand`. Setting `FESQLSlot::Retain` enables automatic pruning for direct saves. The default for direct calls keeps all generations.

## Replay a random choice

On a durable managed authority use **Get or Create SQL Random Decision**. Give each occurrence a stable name within the operation and supply the same canonical input fingerprint on every retry. Include the algorithm version, ordered candidates and weights or their stable digest. Each string accepts 1–1024 characters. Keys and fingerprints are case-sensitive. Avoid sensitive input because the fingerprint is stored in the save.

```cpp
#include "ESQLDecision.h"

UESQLDecision::Request(Session.ToSharedRef(), TEXT("draw"), TEXT("round_42"), TEXT("v1|red|blue"),
    [](FESQLResult Result, int32 Seed)
    {
        if (!Result.IsSuccess()) return;
        FRandomStream Stream(Seed);
        const int32 Index = Stream.RandRange(0, 1);
        // Index selects the same candidate on retry.
    });
```

The SQL worker commits the seed before reporting it. Reusing the key returns the original seed with **Replayed** set and preserves the world revision. A conflicting fingerprint fails. In Blueprints use **Make Random Stream** with the returned seed and repeat the same sequence of draws. Apply rewards through an idempotent command if they must run once. A seed alone cannot prevent duplicate project effects.

Decisions belong to the saved world. They persist across reopening, upgrades and snapshots containing those rows. Restoring an earlier snapshot also restores its earlier decision history. Choose bounded occurrence identifiers or plan for the growth of this history.
