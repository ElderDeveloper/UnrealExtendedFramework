# Guest checkpoints

Let each connected player take home a portable SQLite profile. The host chooses the permitted rows and columns from a live managed authority. The guest receives typed values and validates them against the local release plan before publishing a new file.

## Set up both ends

1. Add a replicated **ESQL Attachment Component** to the owning PlayerController. On the server set its **Profile Id** to an open managed world, or use `SetAttachmentSession` and pump the native session. Checkpoints need no attachment tables or upload permissions.
2. Call **Configure Guest Checkpoints** on both ends after login. Pass the same trusted **Plan** and ordered **Tables** as for **Export SQL Player Profile**. Include all key fields and destination-required columns. Declare parent tables before children. Only include data the player is allowed to keep. Projected rows can include fields outside the live replication policy.
3. On the server override **Identify Checkpoint Guest**. Look up the requesting controller in the project's authenticated connection registry. Check current permissions and return an existing seeded player ID. Return an empty string to deny. Native callers can bind `NativeGuestPolicy`. The default denies every request and the server checks again before sending each part.
4. On the owning client set **Local Player Id** to the expected ID and **Directory** to an absolute private save location. Use a separate directory for each intended world or slot. **Interval Seconds** is zero for manual saves. A value of one or greater schedules an automatic request in real seconds when idle. **Retain** defaults to two verified generations and must be at least two. Damaged files do not count.
5. Bind **On Guest Checkpoint Finished** before calling **Request Guest Checkpoint**. Zero means the client could not start. A positive ID has one terminal result, which may arrive inline. A completed result includes the path and row count. **On Attachment Progress** reports transfer progress. **Stop Guest Checkpoints** disables requests and cancels a pending checkpoint on that component.

```cpp
#include "ESQLAttachmentComponent.h"

FESQLGuestCheckpointOptions Options;
Options.Plan = WorldPlan;
Options.Tables.Add({TEXT("pilot"), TEXT("id"), {TEXT("level")}});
if (Controller->HasAuthority())
{
    Component->SetAttachmentSession(AuthoritySession.ToSharedRef());
    Component->NativeGuestPolicy = ResolveAuthorizedPlayer; // FString(APlayerController*)
}
if (Controller->IsLocalController())
{
    Options.LocalPlayerId = SignedInPlayer;
    Options.Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Guests"));
    Options.IntervalSeconds = 120;
    Component->OnGuestCheckpointFinishedNative.AddUObject(this, &ThisClass::CheckpointFinished);
}
FString Error;
if (Component->ConfigureGuestCheckpoints(Options, Error) && Controller->IsLocalController())
{
    const int64 Request = Component->RequestGuestCheckpoint();
}
```

## Recovery and limits

Use **Find Latest Guest Checkpoint Async** or `Component->FindLatestGuestCheckpointAsync()` to scan local generations in the background, including after reconfiguration on a new connection. A zero return means the component could not start. For a positive ID, **On Guest Checkpoint Finished** reports **Lookup** true. **Completed** returns the newest verified path and row count. **Unavailable** means no valid generation was found. Lookup uses the same operation slot as downloads and makes no network request. The original **Latest Guest Checkpoint** is synchronous and intended for loading boundaries.

Use **Preview SQL Player Import** and **Import SQL Player Profile** with the intended closed destination at a loading boundary. The receiver checks a fresh local world during publication. A particular destination can still have conflicting rows. Local files are editable. Require your own trust and reconciliation policy before accepting a portable profile on an authority.

The server queues a session copy with the normal collection callback, exports the permitted player rows and deletes its temporary copies. The receiver uses its own schema, binds values, checks layout, release history, player identity and integrity, then previews the import. No remote SQL, database pages, schema, identity selector or paths are accepted. A digest detects accidental corruption and mismatches. Transport authentication remains the project's responsibility.

The session worker copies the live world. Background tasks use private SQLite connections for projection, compression, unpacking, local file creation, import validation and the asynchronous recovery scan. The game thread checks permissions, handles RPCs, polls for completion and renames a verified candidate in its own directory. It never waits for a worker during gameplay. Stop, travel or timeout invalidates the pending candidate before publication. Temporary files are cleaned up when work is released. Pruning older generations runs in the background after publication and is best effort. A process that is killed can leave a partial file or, on the host, a copy of the world. A later checkpoint removes those after an hour. While a virus scanner still reads the finished file, its final rename is tried again on the next ticks for up to a second.

Each component allows one operation at a time and the server admits at most one checkpoint start per second per component. It is **Busy** until the copy and the export of the previous one have ended, also after a cancellation. The process accepts up to 16 outstanding background profile operations. A full queue can return **Busy**. The decoded body is bounded to 4 MiB and 65,536 rows. The zlib-compressed payload including its header must fit **Max Attachment Bytes** on both ends. Downloads use the [attachment pacing and timeout](Attachments.md#limits) and bypass the attachment cache.

The [automation test](Source/ExtendedSQLNet/Private/Tests/ESQLGuestCheckpointTests.cpp) covers corruption, identity mismatch, permission revocation, scheduling, cancellation before publication and asynchronous fallback. The [network probe](Tests/NetworkProbe.py) also requests and verifies a checkpoint on each remote client after map travel.
