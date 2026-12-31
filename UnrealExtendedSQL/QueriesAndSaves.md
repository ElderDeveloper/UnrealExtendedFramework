# Query delivery and consistent saves

Use these APIs with an open profile in the current game instance. Native sessions outside the subsystem must keep calling `FESQLSession::Update()` on the game thread.

## Check and preview writes

For each SQL statement use one entry in the contract's `expect_rows` list. For example, `[1, {"min": 2}]` requires exactly one direct change followed by at least two. Counts are nonnegative signed 32-bit integers. A mismatch rolls back the batch and uses the corresponding `refused_as` entry if supplied. Use `{"min": 0}` only when zero changes are a valid outcome. Profiles default to 32 statements. Set `budgets.max_statements` up to 256 to raise the limit. A packaged profile supports 1,024 combined query and command contracts.

For a native rehearsal call `Session->BindBatch`, check success, set `bPreview` on the resulting `FESQLCommand` and submit it with `Session->Write`. The SQL worker returns the checked result and rolls back before publication. Preview cannot contain a ledger request or replica input. Do not deliver external effects from a preview. A real submission checks the current data again.

## Use world time and pure calculations

Set `Session->SetWorldTimeUs(Microseconds)` on the game thread before submitting work. The writable session rejects a backwards sample. The clock starts at zero or the last saved value from `Session->GetWorldTimeUs()`. The host advances it explicitly. A managed commit saves the latest successful command's time. A preview, replay or rollback leaves the saved value alone. A clock update alone performs no disk write.

`esql_now_us()` returns the captured integer tick and `esql_now()` returns seconds as a real. Each request keeps its time while queued. Named queries that use either function bypass result caching. A clock tick by itself emits no table changes. A guest needs an authorized clock projection from its host. These functions and `esql_call` are for direct SQL statements. Triggers and views cannot invoke them.

Declare the IDs of native calculations in the source profile's `calculations` array. Register matched implementations before loading contracts. Names must be unique, and a literal name absent from the native registry fails contract loading. A dynamic first argument additionally needs a `calculations` list on its contract. A list on a contract restricts every call in that contract. Each of the remaining two inputs is text up to 1 MiB. A calculation may return SQL null, integer, finite real or text.

```cpp
#include "ESQLFunctions.h"

const bool Registered = ESQLFunctions::Register(TEXT("price_band"),
    [](const FString& Known, const FString& Given)
    {
        return FESQLValue::Integer(Known == TEXT("member") && Given == TEXT("sale") ? 8 : 10);
    });
```

```sql
UPDATE offer SET cost = esql_call('price_band', membership, :season), changed_us = esql_now_us()
WHERE id = :offer;
```

Use immutable, bounded calculations with no engine access, external side effects or waits. A prepared statement may call them repeatedly. Close sessions before unregistering providers. For executable Python fixtures, call `esql_source.register_calculation("price_band", callback)` before compiling and `unregister_calculation` on teardown. Compilation can check names without executing a fixture. Rehearsal requires the matching Python implementation. Set `clock_us` for a rehearsal to reproduce the host tick.

## Discover read dependencies

Enable **Automatic Dependencies** on **Make ESQL Query Cache Options** with **Until Changed**, or on **Watch Named SQL Query**. **Get SQL Query Dependencies** returns separate lists of world and catalog sources, the tracked subset and **Any Commit**. The plugin records tables SQLite reads while preparing each registered query, including the tables behind views and joins.

Explicit tables supplement discovery. If any source cannot emit a matching change, or no table can be tracked, the cache invalidates on every commit and reactive reads check the session revision. Manual dependency lists remain the default. Keep external changes such as a clock or an unrelated service out of cached filters or explicitly clear the cache.

```cpp
#include "ESQLReactive.h"
#include "ESQLCaching.h"

FESQLDependencies Sources;
if (!Session->GetQueryDependencies(TEXT("scores_by_team"), Sources)) return;
FESQLQueryCacheOptions Cache;
Cache.Policy = EESQLCachePolicy::UntilChanged;
Cache.bAutomaticDependencies = true;
Session->ReadCached(TEXT("scores_by_team"), {}, Cache, OnRows);
Subscription = FESQLReactiveQuery::Subscribe(Session.ToSharedRef(), TEXT("scores_by_team"), {}, {}, OnRows, true);
```

Retain the subscription while the view is visible. See [watch lifetime](Subscriptions.md#refresh-a-named-query) and [cache policies](Caching.md#query-results).

## Read pages

Register a many-row query with a unique, non-null order. Use a final primary key to break ties. This example reserves a nullable `int64?` parameter for the previous key and an `int64` parameter for the requested limit.

```sql
SELECT id FROM scores
WHERE :after IS NULL OR id > :after
ORDER BY id
LIMIT :page_size
```

```json
{
  "id": "browse", "version": 1, "mode": "read", "cardinality": "many",
  "parameters": [
    {"name": "after", "id": "position", "type": "int64?"},
    {"name": "page_size", "id": "limit_n", "type": "int64"}
  ],
  "columns": [{"id": "key", "alias": "id", "type": "int64"}]
}
```

1. Connect **Make ESQL Page Options** to **Read SQL Pages**. Set **Query** to `browse`. Add one **Keys** entry with **Field Id** `key` and **Parameter** `after`. Leave the limit and continuation parameters out of the first call's input map.
2. Process **On Page** as each page arrives. **Delivered** counts rows already returned. **Has More** uses one lookahead row. Allow at least **Page Size** plus one row in the query budget. **On Completed** reports final progress with an empty array.
3. Disable **Auto Advance** to call **Request Next SQL Page** on the returned reader when ready. **Cancel** stops a pending or paused reader. To resume later, copy **Continuation → Parts** into the corresponding named inputs and pass **Revision** as **Expected Revision**. Restart if that revision has changed.

```cpp
#include "ESQLPages.h"

FESQLPageOptions Options;
Options.Query = TEXT("browse");
Options.PageSize = 32;
auto& Key = Options.Keys.AddDefaulted_GetRef();
Key.FieldId = TEXT("key");
Key.Parameter = TEXT("after");
auto* Pages = UESQLReadPages::ReadPages(GameInstance, ProfileId, Options);
Pages->OnPageNative.AddUObject(this, &ThisClass::HandlePage);
Pages->Activate();
```

The native handler receives records, progress and an `FEFResult`, including any terminal failure. For compound keys, use the same order and direction in the continuation predicate, **Keys** and `ORDER BY`. Use binary ordering for text. Each page is a separate bounded read. A page that finds the queue full, a suspend or a replica update in progress is asked for again after the next update. The reader rejects nulls, duplicates, out-of-order keys and revision changes. It holds no long-lived read transaction.

## Limit callback work

For a native transformation of a large read, use `Session->ReadProjected(Statement, Project, Callback)`. The projector runs on the session worker for a successful read and receives a const view of the detached rows. Copy or reduce them into request-owned storage. Never keep a row reference, call back into the session or access a UObject there. The game-thread callback receives status and costs with the rows removed. Use the prepared data only if this final result succeeds. A cancellation or close can still intervene. The session charges the original response size until delivery. Long projections also delay later work on that session. The [projection tests](Source/ExtendedSQL/Private/Tests/ESQLProjectionTests.cpp) cover the queue and cancellation boundaries.

Call **Set SQL Delivery Budget** or `Session->SetDeliveryBudget(4, 1.5)` for up to four ready groups and a soft 1.5 ms per update. The session checks elapsed time between whole groups so a large transaction and its watchers can exceed that target. With a time limit each group is published on its own, so a watcher can run once per delivered group. A group limit alone publishes its groups together and calls a watcher once. Requests queued during a callback wait until a later update. Set either limit to zero to disable it. Both default to zero. The limits apply to normal updates. Suspend and close still drain outstanding work.

### Prepare and commit in one worker request

An authority can call `Session->WriteProjected(Query, Prepare, Callback)`. The session runs the bounded read, calls `Prepare(const FESQLResult&, FESQLCommand&)` on its detached rows and executes the resulting command before taking another job. The same worker restrictions as for `ReadProjected` apply. Keep the revision guards on the command and set `bFullSync` for a durable acknowledgement. The read and command share one queue position. The command runs in the usual write transaction.

Return `false` to discard the proposed command and receive the read status and costs with no rows. A failed read skips preparation. Return `true` to receive the write result instead. Store which branch ran in request-owned data if the caller needs to distinguish those results. The session can cancel this request only before it starts. Changes and the single callback are delivered on the game thread. With profiling enabled, `LastProjectionReadUs` is the read and preparation portion of `LastWorkerUs`. See the [ordering and rollback tests](Source/ExtendedSQL/Private/Tests/ESQLProjectedWriteTests.cpp).

### Durable commits

On a durable connection, a command with `bFullSync` selects SQLite `synchronous=FULL` for the whole commit. The worker waits for the commit before it publishes the changes. A single ordinary command uses the outermost savepoint as its transaction. A refusal or preview rolls back the entire transaction. Groups, ledger entries and replica replacements retain their inner savepoints.

On Windows, the [file layer](Source/ExtendedSQL/Private/ESQLFileLayer.cpp) combines adjacent WAL writes within one full commit, up to 256 KiB at a time. It drains the buffer before a read, a change of offset or a sync. A new WAL header is flushed independently before batching the first frames. The worker still waits for every requested flush. A storage failure during commit can leave the outcome unknown. Reopen the session and resolve the receipt before retrying.

The [WAL recovery tests](Source/ExtendedSQL/Private/Tests/ESQLWalBatchTests.cpp) cover automatic rollback, rejected writes, previews, incomplete frames and recovery after dirty pages spilled during a transaction.

## Retry a transaction

Use a managed authority and bind [named commands](Flow.md) there. Get the player identity from your authenticated session. Use **Get SQL Receipt Scope** once when creating a new request. Save its world ID and epoch together with a consecutive number starting at 1 per player in that scope, operation ID, version and exact inputs.

Connect **Make ESQL Receipt Request** and the commands to **Execute Replayable SQL Transaction**. Keep this same request across retries. Inspect **Replayed**, **Changes**, **Rows** and the result on completion. A matching retry returns the saved outcome even if the guard would now fail. Changing a guard, bound value or return type under an existing request number causes a conflict. A pruned number or old epoch needs reconciliation.

```cpp
#include "ESQLReceipt.h"

FESQLReceiptRequest Request;
Request.WorldId = Session->GetWorldId();
Request.Epoch = Session->GetWorldEpoch();
Request.PlayerId = AuthenticatedId;
Request.Number = Sequence;
Request.Operation = TEXT("claim_reward");
Request.Version = 1;
UESQLReceipt::Submit(Session.ToSharedRef(), Request, {Claim}, OnReply);
```

The last command provides the typed `RETURNING` rows. A serialized result over 44 KiB rolls back the command and leaves the request number available. Return only essential fields. The result revision reflects the current session. Read `bReceiptReplay` on a native reply. Keep a [receipt retention policy](Ledger.md) appropriate for the longest retry window.

## Synchronize frame writes

The game instance collects commands by profile and frame group. Snapshots, copies, reports containing world data, slot switches, suspend and close automatically submit pending groups in order. Switching drains in-flight frame groups and still requires unrelated requests to finish first. Normal group callbacks report success or refusal. A save includes committed changes only. A refused business action can leave the database unchanged even when the save succeeds. An invalid group reports its error to its members and does not hold up the save. Only a request queue without room for a pending group does.

## Pair a SaveGame with SQL

Set **Paired Save Game** on **Make ESQL Checkpoint Options**. Use **Configure SQL Checkpoints** followed by **Request SQL Checkpoint** or a timer. The scheduler retains that object and serializes its current fields on the game thread when the session is idle. It retries a busy submission on the next update. Leave an idle update for capture in continuously busy sessions.

```cpp
#include "ESQLCheckpoints.h"

FESQLCheckpointOptions Checkpoint;
Checkpoint.Directory = Saves->GetSQLSaveRoot(ProfileId) / TEXT("manual");
Checkpoint.PairedSaveGame = SaveObject;
FString Error;
if (Saves->ConfigureSQLCheckpoints(ProfileId, Checkpoint, Error))
    Saves->RequestSQLCheckpoint(ProfileId);
```

Use **Load Paired SQL Save** with the trusted slot directory and expected class at a loading barrier. It returns the object and **Save → Path** for the same verified SQL generation. Prepare a writable copy from that immutable source and apply the object to your game after opening the matching world. Loading the object alone leaves the current session untouched. Never deserialize untrusted files. Collect dependent state at the same boundary and reconcile actor state explicitly during migrations.

For one-off native capture use `FESQLSession::SaveGameSlot`. Keep the serialized object within 64 MiB. SQL-only transforms are incompatible with a paired save. See [save generations](Slots.md) and [scheduled checkpoints](Checkpoints.md).

The [query tests](Source/ExtendedSQL/Private/Tests/ESQLQueryStreamTests.cpp) use isolated data.
