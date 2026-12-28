# Live authority and transition barriers

Use `ESG::Submit` for immediate transactions. It is the default for purchases, grants, ownership transfers and anything with a zero-loss requirement. The optional native `FESGLive` writer in [ESGLive.h](../Source/ExtendedSQLRules/Public/ESGLive.h) handles nonnegative 32-bit integers that tolerate a declared interval between changes and persistence. Each writer owns one family across multiple owners in a single scope. The values are Rules facts, or values of another feature when you supply `Read` and `Write`. The host is responsible for ticks. In Blueprint use **Open Live Values**, which ticks by itself.

| Policy | During play | After a restart |
| --- | --- | --- |
| Frame | Stage absolute values in host order. Call `Tick` after actor updates. Every non-skipped change enters the same checked plan and emits the usual fact change events on commit. | Recover the last committed values. |
| Checkpoint | Supply `MaxDelayMs` and `MaxChanges`. Each snapshot carries the latest value per owner. The next snapshot may change while an earlier revision is in flight. | Recover the last committed values and family revision. Unsubmitted or failed changes can be lost in a crash. |
| Transient | Store a local generation and value only. Detach expires that incarnation. Commit any lasting consequence separately by stable outcome ID. | Attach again and reconstruct from authoritative inputs. |

## One checkpoint writer

The owner keeps `Writer` and `Handle` as members. The project pumps the session normally. Use host world milliseconds in nondecreasing order.

```cpp
#include "ESGLive.h"

FESGLiveConfig Config{TEXT("crew"), TEXT("host"), TEXT("ammo"),
    EESGLivePolicy::Checkpoint, 100, 8};
Writer = FESGLive::Open(Session.ToSharedRef(), Config);
```

A null writer indicates an invalid configuration, a closed session or a second writer for this scope and family. A persistent writer first makes sure that the rows of the scope are in memory. After `IsReady()` is true, attach the player once. It starts with the value that is saved at that moment. Check `LastError()` for a failed load.

```cpp
Handle = Writer->Attach(TEXT("ada"));
if (Handle.Generation.IsValid())
{
    Writer->Set(Handle, 12, WorldMs);
}
```

Read staged state when calculating the next host update. A committed read returns only the last acknowledged value. An absent fact begins at zero. Check each return value before advancing the corresponding gameplay action.

```cpp
int32 Ammo = 0;
if (Writer->Read(Handle, Ammo) && Ammo > 0 && Writer->Set(Handle, Ammo - 1, WorldMs))
{
    // The host accepted the change. Permanent rewards require a separate durable transaction.
}
Writer->Tick(WorldMs);
```

- `Tick` must run even when no shot was fired. A checkpoint auto-submits on its count threshold. Tick observes the elapsed-time threshold. Each threshold schedules a flush and cannot guarantee the database acknowledgement arrives within the same interval. Monitor `DirtyAgeMs` and stop admitting changes when the project's loss budget would be exceeded.
- `Read(Handle, Value, true)` returns the acknowledged snapshot. It fails for transient values. `CurrentRevision`, `InFlightRevision` and `CommittedRevision` are family sequence numbers, independent of the SQL scope revision. An acknowledgement of revision 8 leaves a staged revision 9 dirty.
- `Set(Handle, AbsoluteValue, WorldMs, true)` accepts a skippable frame edit. Only such edits can be dropped by a departure before submission. A dependent or in-flight edit prevents detachment. An old handle cannot update a replacement actor.
- A batch has at most 64 edits. One immutable submission and one new batch may be outstanding. A full batch refuses further updates. After `Reload` more can be waiting, and they leave in portions of 100, or smaller ones when the values of another feature take many calls. Somebody without a saved value starts with the `default` of a [declared fact](Rules.md#declare-facts-and-words). Up to 4,096 owners of a family can be attached at once. The process allows 1,024 live writers. Each submission checks the family revision and committed value of every affected owner before applying changes.
- The reserved Rules owner `rule_live_revision` stores one revision per family. The range, the default and the audience that a fact declares do not apply to it, and a guest never reads it. Business logic should ignore this owner's metadata events. Do not write these facts through another path while a live writer owns them. Do not reuse a live balance to authorize a zero-loss debit.

## Values of another feature

A pool of attributes, the charge of an item or any other whole number can be live too. Tell the writer how to ask for the saved value and which step stores a new one. Nothing else may write these values while the writer is open.

```cpp
Config.Read = [](const FString& Owner)
{
    return FString::Printf(TEXT(R"({"ask":"rule_read","owner":"%s","key":"energy"})"), *Owner);
};
Config.Write = [](const FString& Owner, int32 Before, int32 After)
{
    return FString::Printf(TEXT(R"({"do":"rule_change","owner":"%s","key":"energy","amount":%d})"), *Owner, After - Before);
};
```

## Save and close

A save, a suspend and a close take the staged values of every open writer along, in the same transaction. They count as saved when the file has confirmed them. If the save fails, for example because a plan before it in the queue was refused, they are still staged and go out with the next write. Several saves in a row are fine.

A value that no plan accepts, such as one outside the declared range or of an owner that was removed, is left out alone. The log names it, `OnSettled` reports `live_refused` with the owner in `Where`, and the owner goes on with its saved value. Everything else is saved.

One save writes the values of all scopes together. With the [limits of Open Gameplay World](Storage.md#what-one-commit-may-cost) that is room for some fifty scopes or 10,000 values. If a writer finds no room, or its scope takes no plan at all, the save goes without it and `OnSettled` reports `live_left_behind` with the reason in `Where`. The values are still staged. Flush, wait until nothing is dirty, and save again. In Blueprint **On Left Out** tells both cases. The log also names a value that somebody else has changed in the meantime and that a staged one replaces. For an ordered hand-over, or to know the outcome before you go on, use the barrier.

## Swap, export, transfer or shutdown with a barrier

1. Call `BeginBarrier(WorldMs)` on each affected writer before the transition. It freezes admission, keeps pending edits in order and drains the frozen boundary. Continue pumping the SQL session. Inspect the returned status and then `Barrier()`.
2. While `Draining`, wait for acknowledgements. `Blocked` means the transition cannot proceed. Keep the same writer and inspect `LastError()`. A failed attempt retains the oldest batch. Call `Retry(WorldMs)` after addressing the cause. An uncertain outcome reuses its exact request key. A confirmed refusal receives a fresh request. When `Retry` repeats the same refusal, another writer has changed the saved values. `Reload()` reads them again and puts the staged ones on top. `Discard(Handle)` gives up the staged changes of one owner instead, for example of an enemy that was removed. Values that could not be read at the start are read again by `Tick` until it works.
3. Only `Ready` permits the transition. Release the old writer before opening its successor. For a save that keeps the same authority, call `Resume()` after the save. An invalid clock or unavailable session can refuse the initial barrier before admission freezes. Correct that condition and request the barrier again.
4. `OnSettled` receives each submission outcome after state bookkeeping. A listener may unsubscribe, stage another update or request a barrier. Retry a failed attempt after leaving the notification. Keep the original SQL session open through the barrier. Process loss or dropping a writer with unflushed work can discard accepted changes. The log warns about a dropped one. `FESGLive::Leave(Writer, WorldMs)` gives a writer up without a barrier: it lives on until its last changes are written, and until then nobody else can open the family. **Open Live Values** does that by itself when Blueprint drops the object.

Run `UnrealExtendedSQLGameplay.Rules.Live` for stale acknowledgement, blocked swap, retry, reopen, independent departure, reentrant cancellation, time threshold and generation tests.
