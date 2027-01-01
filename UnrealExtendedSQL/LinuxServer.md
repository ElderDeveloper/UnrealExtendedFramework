# Durable SQL on a Linux dedicated server

The experimental [ExtendedSQL runtime](Source/ExtendedSQL/ExtendedSQL.Build.cs) enables native files for `TargetType.Server` on `Linux` and `LinuxArm64`. A Linux Game binary launched with `-server` still has the memory backend. Win64 keeps its existing implementation. SQLNet, SQL Gameplay, editor tools and Blueprint nodes from the separate nodes module retain their Win64 build restrictions.

## Provision storage

- Mount a **persistent, private, case-sensitive local filesystem** before starting the server. Use a dedicated service account and a directory it owns, for example `/srv/mygame/worlds` with mode `0700`. The account must be able to read and traverse ancestor directories. Run one server process per working world. Acquire ownership after any previous process has stopped and before accepting players.
- The [file operations](Source/ExtendedSQL/Private/ESQLLinuxFiles.h) allow ext2/3/4, XFS, Btrfs, F2FS and OverlayFS filesystem types. A filesystem type alone cannot establish persistence. A disposable container layer loses its data on replacement. Qualify the actual backing volume, including `flock`, file and directory `fsync`, and `renameat2(RENAME_NOREPLACE)`. Use distinct volumes or directories for distinct worlds. Network shares, tmpfs, FUSE and unknown types are refused.
- Supply normalized absolute paths. Avoid symbolic links, hard links, empty components, `.`, `..` and mount aliases. Reserve the working database name and its `-wal`, `-journal`, `-shm` and `.proof` siblings. Keep catalog assets in a separate immutable UFS location. A native seed or snapshot needs a real standalone file.
- The [SQLite VFS](Source/ExtendedSQL/Private/ESQLLinuxVfs.h) holds an advisory lock for the descriptor lifetime. A writer excludes all other plugin opens of that database. Clean read-only opens may overlap. Short parent-directory locks protect creation, publication and removal. All participants must follow this protocol. SQLite's ordinary Unix record locks operate independently. Stop the server before running external tools, replacing files or moving a volume.

## Open a managed world

Enable the plugin and its dependencies and add `ExtendedSQL` to the project's module dependencies. Use the game thread. Supply a [release plan](Worlds.md) and an empty session handle. The function below requires an explicit first deployment decision. Keep that decision independent of a failed open or a missing mount.

```cpp
#include "ESQLSession.h"
#include "ESQLWorld.h"

FESQLResult OpenServerWorld(const FESQLWorldPlan& Plan, const FString& WorkingPath,
    bool bProvisionNew, TSharedPtr<FESQLSession>& Out)
{
    FESQLProfile Profile;
    Profile.Id = Plan.ProfileId;
    Profile.Role = EESQLRole::Authority;
    Profile.Storage = EESQLStorage::Durable;
    Profile.OpenMode = EESQLOpenMode::OpenExisting;
    Profile.Path = WorkingPath;
    Profile.CatalogPath = Plan.CatalogPath;
    Profile.MaxImageMB = Plan.MaxImageMB;
    Profile.bManagedWorld = true;
    Profile.RequiredWorldVersion = Plan.Releases.Num();

    auto Result = Profile.CheckSupport();
    if (!Result.IsSuccess()) return Result;
    if (bProvisionNew)
    {
        FESQLUpgradeReport Report;
        Result = FESQLWorld::Prepare(Plan, {}, WorkingPath, Report);
        if (!Result.IsSuccess()) return Result;
    }
    return FESQLSession::Open(Profile, Out);
}
```

Prepare the parent directory first. Use a nonempty plan with consecutive releases starting at 1. For an ordinary restart pass `false` and the **same path**. Version checking alone does not validate release history. Perform upgrades on a new candidate with the release API. For bundled profiles, `UESQLSubsystem::OpenDurableProfile` stores working files under the project Saved directory. Mount that location persistently and pass `bCreateIfMissing = false` on routine restarts.

Keep calling `Update()` on the game thread for a directly owned session. Stop accepting work before shutdown, drain callbacks and check `Close()`. `Suspend()` provides a bounded collection and checkpoint barrier. A timeout requires reconciliation.

## Commits and recovery

The [connection](Source/ExtendedSQL/Private/ESQLConnection.cpp) selects exclusive locking before WAL use. SQLite maintains its WAL index in process. The engine's default VFS stays unchanged. The writer starts at `synchronous=NORMAL` and attempts a checkpoint between groups at 1,024 WAL frames and again on close. A power failure can lose recent NORMAL commits.

Set `FESQLCommand::bFullSync = true` for a critical write. The [execution layer](Source/ExtendedSQL/Private/ESQLExecution.cpp) requests FULL for its commit group. Linux uses SQLite's ordinary commit path and honors its sync requests. Include a [receipt](Ledger.md) in the same transaction and check the callback before acknowledging the effect. A successful queue submission alone establishes no commit.

| Situation | Action |
| --- | --- |
| Process killed or host restarted | Preserve the main file and every original sidecar together. Reopen the same working path with the writer so SQLite can recover. A main-only copy can pass integrity checks while missing committed rows. |
| `InUse`, conflicting journals or unexpected sidecars | Stop competitors and investigate file provenance. The backend rejects simultaneous nonempty WAL and rollback journals and a nonempty WAL with an incompatible main header. A foreign WAL beside another WAL-mode main can look valid. Never mix backup sets. |
| Failed creation or `OutcomeUnknown` | Check mount identity, ownership, world ID, revision and receipt before retrying. Creation and copies publish a checked sibling without replacement. A failed reopen after publication leaves the completed file in place. |
| Clean-close checksum mismatch | Preserve evidence. Check the world against a known healthy generation. The optional working `.proof` detects accidental changes. Without a usable proof, ordinary opens run SQLite structural checks. |
| Backup or migration | Use `CopyTo` for a standalone new destination or [native slots](Slots.md) for verified generations. Keep each writable world separate from immutable generations. Test restores on a separate path. |

Slots serialize operations with `esql.lock`. SQL, paired actor bytes and proof are flushed before publishing the final database. A failed sync after rename can leave a visible generation. Reopen with `Latest` to reconcile. Busy files and I/O errors stop selection. Confirmed checksum damage can fall back to an older generation. Provide matching actor data when saving over a paired generation. An interrupted deletion resumes under the lock. Monitor free space and inspect abandoned staging files offline with all writers stopped. The Linux backend avoids sweeping arbitrary filenames after a crash.

## Verify the deployment

Run the [host probes](Tests/LinuxServer/Probe.cpp) from the repository root on a disposable directory on the intended filesystem. They need Linux, a C++20 compiler, GNU linker wrapping and SQLite development headers and library. Alternatively set `SQLITE_AMALGAMATION` to a directory containing `sqlite3.c` and `sqlite3.h`.

```bash
TMPDIR=/srv/mygame/probes bash UnrealExtendedSQL/Tests/LinuxServer/run.sh
```

These probes exercise the production Linux VFS and file operations, including process termination, rollback and WAL recovery, standalone backup, short I/O, sync errors and competing owners. They run outside Unreal.

Build and launch the project's actual Development Server for each architecture. Check SQLiteCore symbols, threading and WAL support. Run `UnrealExtendedSQL.Portable`, [`UnrealExtendedSQL.Session.LinuxServer`](Source/ExtendedSQL/Private/Tests/ESQLLinuxServerTests.cpp) and [`UnrealExtendedSQL.Persistence.LinuxSlots`](Source/ExtendedSQL/Private/Tests/ESQLLinuxSlotTests.cpp). Confirm the named tests ran and exercise cooked catalog loading. Test a second server process, interrupted writes, quota exhaustion, clean upgrade and restore, and real power loss on the production storage stack before relying on durability.
