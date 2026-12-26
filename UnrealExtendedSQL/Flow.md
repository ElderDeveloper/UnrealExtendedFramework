# Checked writes, routed events and timed jobs

Use these features in the `ExtendedSQL` module on the local authority. A profile supplies its own SQL, contracts and data. [The test host](Source/ExtendedSQL/Private/Tests/ESQLFlowTests.cpp) builds small independent examples. [The Blueprint graph test](Tests/Host/Source/ESQLProbeEditor/Private/Tests/ESQLBlueprintFeatureTests.cpp) connects the same APIs.

## Return a row from a command

Declare outputs on the last statement of a named command. For example, add this pair to a [bundle](Bundles.md) with a `wallet` table.

```sql
UPDATE wallet SET credits = credits - :price
WHERE id = :owner AND credits >= :price AND :price > 0
RETURNING credits AS balance;
```

```json
{
  "id": "debit", "version": 1, "mode": "write",
  "parameters": [
    {"id":"in_price", "name":"price", "type":"int64"},
    {"id":"in_owner", "name":"owner", "type":"text"}
  ],
  "expect_rows": [1], "refused_as": ["unavailable"],
  "cardinality": "one",
  "columns": [{"id":"out_balance", "alias":"balance", "type":"int64"}]
}
```

Use **Execute SQL Transaction** with an array of named commands. Read `out_balance` from the first success row with **Read SQL Field by ID**. C++ uses `FESQLSession::WriteNamed` for a single command or `WriteBatch` for a transaction. Only the final command supplies output rows. Every command still checks its row count, result types and budgets on the worker before commit. Empty output requires optional or many cardinality. Rehearse in the Workbench to check the output and affected rows against a disposable copy.

## Preconditions and frame batching

Add **Preconditions** to any **Make ESQL Named Command**. Each entry names a read contract and supplies its inputs, a test and an optional refusal message. Use an optional read for presence checks. `ScalarEquals` compares one cell including the SQLite storage type. A failed test rolls back the whole batch. The condition sees earlier writes in that batch.

```cpp
#include "ESQLWrites.h"

FESQLNamedCommand Call;
Call.Command = TEXT("debit");
Call.Inputs.Add(TEXT("owner"), FESQLValue::Text(TEXT("pilot")));
Call.Inputs.Add(TEXT("price"), FESQLValue::Integer(5));
auto& Rule = Call.Preconditions.AddDefaulted_GetRef();
Rule.Query = TEXT("read_version");  // Register a one-column read with this name.
Rule.Requirement = EESQLRequirement::ScalarEquals;
Rule.Expected = FESQLValue::Integer(7);
Rule.Refusal = TEXT("stale");
Session->WriteBatch({Call}, [](FESQLResult Result)
{
    if (Result.IsSuccess())
        UE_LOG(LogTemp, Display, TEXT("New balance %lld"), Result.Rows[0][0].IntegerValue);
});
```

Use **Join SQL Frame Transaction** or `UESQLFrameWriter::Enqueue` when several systems need one outcome. The game instance collects submissions for one session and group name in call order until the world finishes ticking actors. Each member receives the combined revision and change count. Private returned rows are discarded. A participant cannot withdraw after joining. One group is one command, so all its calls share the session's statement budget. The default is 32 and [profiles can set a limit up to 256](QueriesAndSaves.md#check-and-preview-writes). A larger group, an unknown command or an invalid input fails the whole group and no other. Saves, slot switches, suspend and shutdown automatically submit outstanding groups. A paused world submits its groups at the end of each tick. Use **Flush SQL Frame Group** for early submission or in a world without ticks. See [frame synchronization](QueriesAndSaves.md#synchronize-frame-writes).

Use [Execute Replayable SQL Transaction](QueriesAndSaves.md#retry-a-transaction) for guarded commands with durable typed results. Event-page confirmations can include guarded effects.

## Merge a JSON object

**Patch SQL JSON** and `FESQLSession::PatchJSON` take a tracked or resident world table, all primary key parts in order, a non-key column and an object patch. For example, applying `{"ui":{"scale":2},"obsolete":null}` retains unrelated keys, replaces the scale and deletes the obsolete key. Arrays are replaced as a unit. A SQL NULL target starts as an empty object. Missing rows, invalid JSON and non-object roots fail. The worker applies each patch to the latest stored value in one statement.

## Profile SQL activity

Use **Set SQL Profiling** and **Get SQL Trace Sample** or `FESQLSession::SetProfiling` and `GetTraceSample` with `ESQLWrites.h`. Toggling resets session statistics. Durations are microseconds. Enable CPU and counters tracing in Unreal Insights. Look for `ExtendedSQL_WorkerGroup`, `ExtendedSQL_Commit`, `ExtendedSQL_Publish`, table names and `ExtendedSQL_Completion`. Counters under **Extended SQL** show the most recent session samples. Multiple sessions can interleave. The instrumentation omits SQL text, bound values and row contents.

## Route events and count milestones

Use the [event ledger](Gameplay.md#event-readers) and a stream with an increasing `id INTEGER PRIMARY KEY AUTOINCREMENT`. Managed worlds include the ledger. Add **SQL Ledger Schema** once to an unmanaged world. Add only the optional tables needed in the project's schema.

| Schema helper | Profile setup |
| --- | --- |
| **SQL Routes Schema** or `UESQLConsumeEvents::SQLRoutesSchema()` | Mark `sql_event_routes` resident in the catalog or world. |
| **SQL Counter Schema** or `UESQLCountEvents::SQLCounterSchema()` | Mark `world.sql_event_counters` resident. |
| **SQL Job Schema** or `UESQLJobQueue::SQLJobSchema()` | Declare `{"table":"world.sql_jobs","lists":["queue_id"]}` in `resident`. |
| **SQL Failed Job Schema** or `UESQLJobQueue::SQLFailedJobSchema()` | For [bounded retries and recovery](JobRecovery.md), also declare `{"table":"world.sql_failed_jobs","lists":["queue_id"]}`. |

For example, seed `sql_event_routes(type,channel,category)` with `('purchase','stats','economy')` and `('purchase','audio','ui')`. In **Consume SQL Events** or `FESQLEventConsumer::Subscribe`, set Routes Table to `sql_event_routes`, Channel to `stats`, and optionally Category to `economy`. A custom resident table with the same key and fields also works. An explicit Types list further filters events. The reader advances over skipped rows using the routing rules current at delivery.

For **Count SQL Events**, set the same event options and give each counter a unique, stable reader per stream, filter and subject. Optionally specify a subject column and typed match value. Leave Amount Column empty to count events or supply a nonnegative integer column to sum. Use milestones such as 10, 50 and 100. **On Progress** reports the saved starting value, then committed changes. **On Milestone** fires once per newly crossed threshold in ascending order. For C++, create `UESQLCountEvents::CountEvents`, bind `OnTotal` and call `Activate()`. A zero threshold means progress. Cancel the action to unsubscribe.

New readers process retained history unless Start Now is selected. The counter and cursor commit together. Reopening with the same reader resumes the total. A counter that replaces a cancelled one also follows the page its predecessor still had on the way. Earlier trimmed events cannot be recovered. A milestone callback is a notification after commit. Use a manual ledger confirmation with checked effects for durable rewards.

## Schedule persistent jobs

Start **Run SQL Job Queue** after opening the profile and bind **On Event**. The game supplies a stable queue name and a trusted completion command. Optionally supply a cancellation command. Both take two text inputs named `job_id` and `payload`. SQL identifiers and actions never come from payload data.

```cpp
#include "ESQLJobs.h"

FESQLQueueOptions Options;
Options.Queue = TEXT("production");
Options.CompleteCommand = TEXT("deliver");
auto* Queue = UESQLJobQueue::RunQueue(GameInstance, ProfileId, Options);
Queue->OnJob.AddLambda([](EESQLJobEvent Event, const FESQLJob& Job, const FEFResult& Result)
{
    if (Event == EESQLJobEvent::Completed)
        UE_LOG(LogTemp, Display, TEXT("Delivered %s"), *Job.JobId);
});
Queue->Activate();
Queue->EnqueueSQLJob(TEXT("order_42"), TEXT("crate"), 30.0);
```

Keep the proxy to list jobs, pause or cancel a job. Submission is asynchronous. Wait for **Queued** to confirm persistence. Jobs run in insertion order, one active head per queue. Delivery and removal share a savepoint. By default, a refused or constrained delivery leaves the job in place for another attempt after Retry Seconds. Persistent failures block later jobs until resolved or cancelled. A full request queue or a suspend only moves a delivery to a later update and does not count as an attempt. Handle **On Failure** for terminal queue errors.

For [bounded retries and recovery](JobRecovery.md), add the companion failure table and set **Max Retries**. Set **Retry Multiplier** to 2 for exponential backoff and **Max Retry Seconds** to cap the delay. After the last failed attempt the queue archives the item, sends **Failed** through **On Event**, and moves on. **Get Failed SQL Jobs**, **Retry Failed SQL Job** and **Discard Failed SQL Job** work on that queue's persisted entries.

The default clock measures active real seconds between session updates. Use **Pause SQL Jobs** for game pause, or enable Manual Clock and call **Advance SQL Jobs** with simulation seconds. Each advance affects the current head only. Manual advances return false during a pending queue operation. Progress is written at Checkpoint Seconds and included in snapshot, suspension and close collection. All queues with a running job add theirs to one statement of that collection. Each costs about 140 of the 30,000 steps that `command_steps` allows by default. Recreate the queue with the same name and commands after opening a save. Offline time is excluded. Cancelling the action detaches the runner. Use **Cancel SQL Job** to remove a specific job. A project command may also change `duration` or `payload` in `sql_jobs` or delete a row. The running job follows its row at the next update. If its row is gone, a delivery on the way rolls back and the next job starts.
