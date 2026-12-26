# Live authority and transition barriers

Use `ESG::Submit` for immediate transactions. It is the default for purchases, grants, ownership transfers and anything with a zero-loss requirement. The optional native `FESGLive` writer in [ESGLive.h](../Source/ExtendedSQLRules/Public/ESGLive.h) handles nonnegative 32-bit integer Rules facts that tolerate a declared interval between changes and persistence. Each writer owns one family across multiple owners in a single scope. The host is responsible for ticks and barrier initiation.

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

A null writer indicates an invalid configuration, a closed session or a second writer for this scope and family. A persistent writer first loads its family and revision from the indexed `rule_fact` rows. After `IsReady()` is true, attach the player once. Check `LastError()` for a failed load.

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
- A batch has at most 64 edits. One immutable submission and one new batch may be outstanding. A full batch refuses further updates. The writer supports 4,096 owners per family. The process allows 1,024 live writers. Each submission checks the family revision and committed value of every affected owner before applying changes.
- The reserved Rules owner `rule_live_revision` stores one revision per family. Business logic should ignore this owner's metadata events. Do not write these facts through another path while a live writer owns them. Do not reuse a live balance to authorize a zero-loss debit.

## Swap, save, export, transfer or shutdown

1. Call `BeginBarrier(WorldMs)` on each affected writer before the transition. It freezes admission, keeps pending edits in order and drains the frozen boundary. Continue pumping the SQL session. Inspect the returned status and then `Barrier()`.
2. While `Draining`, wait for acknowledgements. `Blocked` means the transition cannot proceed. Keep the same writer and inspect `LastError()`. A failed attempt retains the oldest batch. Call `Retry(WorldMs)` after addressing the cause. An uncertain outcome reuses its exact request key. A confirmed refusal receives a fresh request. A conflicting owner requires reconciliation.
3. Only `Ready` permits the transition. Release the old writer before opening its successor. For a save that keeps the same authority, call `Resume()` after the save. An invalid clock or unavailable session can refuse the initial barrier before admission freezes. Correct that condition and request the barrier again.
4. `OnSettled` receives each submission outcome after state bookkeeping. A listener may unsubscribe, stage another update or request a barrier. Retry a failed attempt after leaving the notification. Keep the original SQL session open through the barrier. Session closure, process loss or dropping a writer with unflushed work can discard accepted changes.

Run `UnrealExtendedSQLGameplay.Rules.Live` for stale acknowledgement, blocked swap, retry, reopen, independent departure, reentrant cancellation, time threshold and generation tests.
