# Collect, publish and recover a managed world

Give each slot its own private absolute directory under writable user storage. [FESQLSlot](Source/ExtendedSQL/Public/ESQLSlot.h) serializes access to that directory with a Win64 file handle or a [Linux Server](LinuxServer.md) advisory lock. The game supplies a [release plan](Worlds.md) and its policy for collecting live values.

## Open the world

At a loading barrier, call `Slot.Prepare(Plan, Generation)` to create or upgrade a slot. An empty slot creates the latest release. An existing slot uses the newest intact copy. The upgrade runner checks version and history before publication. A newer unsupported world must be opened with a compatible build. Keep the reported unresolved keys for repair. Failed preparation leaves the existing generations in place.

- A small memory world can open `Generation.Path` through `FESQLProfile::SnapshotPath`.
- For a durable writer, call `FESQLWorld::Prepare(Plan, Generation.Path, NewWorkingPath, Report)` to create a separate writable file once. Open `NewWorkingPath` with `Durable`, `OpenExisting` and `bManagedWorld = true`. On restart, reopen that same working file so WAL recovery can finish. After a normal close it is compared with [its own checksum](README.md#durable-worlds). A slot is a recovery point. Opening it in place for writing would invalidate its checksum.
- Set the profile ID and catalog path to match the plan. Enable `bManagedWorld` on either kind of writer to resume the persisted revision. The session commits one revision per successful write group. Replayed receipts do not count as new effects.

## Collect and save

Use `OnCollect()` to append the live values each system owns. All listeners run on the game thread and contribute statements to one command. A refusal rolls back that collection and cancels the copy. Collected values commit even when their copy is cancelled, by `Cancel` or by a suspend. After a refusal nothing of the collection is stored, whichever listener caused it. A system that only offers changed values should therefore compare them with the stored row, not with a flag it clears while collecting. Keep the combined statement and step counts within the profile limits. Unbind before destroying a listener.

```cpp
const FDelegateHandle Handle = Session->OnCollect().AddLambda([ReadPosition](FESQLCommand& Command)
{
    auto& Step = Command.Statements.AddDefaulted_GetRef();
    Step.Sql = TEXT("UPDATE pilot SET x=:position WHERE id=1");
    Step.Parameters.Add(TEXT("position"), FESQLValue::Integer(ReadPosition()));
    Step.ExpectedChanges = 1;
});
Session->SaveSlot(Slot, {}, [](FESQLResult Result, FESQLGeneration Saved)
{
    if (Result.IsSuccess())
    {
        // Saved.Path is immutable. Saved.Meta.Revision came from the reopened copy.
    }
});
// Keep delivering Update() on the game thread. At listener shutdown use the handle.
Session->OnCollect().Remove(Handle);
```

The example assumes `pilot(id,x)`. Only collect data that normal gameplay commands leave to the actor, such as position. A purchase, item transfer or consumable belongs entirely in a command. A collection must never revive a deleted row.

Pass an optional `FESQLActorSnapshot` with a world ID, revision and opaque bytes. Capture it at a known boundary. If any intervening mutation changes that revision, including a collection, publication refuses the pair. Defer it and collect a new pair. Actor data is capped at 64 MiB. The host tests use a small in-memory world with a known next collection revision. There is no mandatory dependency on a particular actor serialization plugin. On Linux Server, saving over a paired generation requires a matching pair.

## Recover or remove a slot

Publication checks SQL integrity, foreign keys and identity of the reopened copy and records whole-file XXH128 checksums for SQL and optional actor bytes. `Latest` compares those checksums and the identity. The same bytes need no second integrity check. This detects accidental corruption. It provides no authentication. The actor file and proof are flushed before a unique final database rename. Win64 removes abandoned candidates on the next access. Linux ignores abandoned candidates. Inspect them offline before cleanup. If a rename succeeds but its directory sync fails, Linux reports `OutcomeUnknown`. Reopen the slot to reconcile. A verified predecessor survives a bad checksum. Keep the damaged generation for diagnosis.

Win64 file calls repeat for about a second while a virus scanner or a backup tool holds a file. After that the slot reports `InUse`, or `AccessDenied` if Windows named a missing right. Linux uses nonblocking file locks and returns a conflict immediately. I/O failures stop Linux selection. Unexpected journal files beside a Linux slot generation are preserved and block access. When every generation is damaged, `Latest` and `Prepare` report it. A running world can still publish its next save beside them.

Use `Slot.Prepare(Plan, Restored, true)` to restore an SQL-only world into a new generation and advance its request epoch. Reconcile outstanding requests before accepting new ones. A world that `FESQLWorld::Prepare` restored or upgraded from one of these saves can continue in the same slot. The slot accepts a later epoch or version of its world and refuses a writer from before it. A paired upgrade or restore that would change the SQL revision requires explicit actor reconciliation. Load the matching pair with `Latest` first. The API refuses to relabel stale actor bytes automatically.

Call `Prune(Keep)` only after a successful publication. At least two healthy generations must remain. Stop the writer before `Delete()`. Deletion records a marker under the slot lock. Interrupted cleanup resumes before a slot can become visible, and reusing it creates a new identity. These operations only manage the slot directory. The game owns its working files.

`Suspend` drains the writer, collects and checkpoints. A frame transaction that the session refuses gets its answer and does not stop the rest. If it found no room in the queue, Suspend returns `Refused` after the sync. The session also listens for Unreal's background delegate. A timeout or uncertain commit requires recovery and inspection of the original receipt. Close drains callbacks and performs a final collection. In this implementation a copy runs between groups as one backup. Suspend drops an unpublished copy after at most 256 more pages or 1,000 more steps of its check. The wait is bounded, but a blocking operating system call can outlast the deadline. Qualify suspend timing and larger copies separately for each target.
