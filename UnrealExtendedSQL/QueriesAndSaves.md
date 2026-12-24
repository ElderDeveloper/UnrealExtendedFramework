# Query delivery and consistent saves

Use these APIs with an open profile in the current game instance. Native sessions outside the subsystem must keep calling `FESQLSession::Update()` on the game thread.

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

Call **Set SQL Delivery Budget** or `Session->SetDeliveryBudget(4, 1.5)` for up to four ready groups and a soft 1.5 ms per update. The session checks elapsed time between whole groups so a large transaction and its watchers can exceed that target. With a time limit each group is published on its own, so a watcher can run once per delivered group. A group limit alone publishes its groups together and calls a watcher once. Requests queued during a callback wait until a later update. Set either limit to zero to disable it. Both default to zero. The limits apply to normal updates. Suspend and close still drain outstanding work.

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

The last command provides the typed `RETURNING` rows. A serialized result over 44 KiB rolls back the command and leaves the request number available. Return only essential fields. The result revision reflects the current session. Read `bReceiptReplay` on a native reply. Keep a [receipt retention policy](Tests/Host/Ledger.md) appropriate for the longest retry window.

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

For one-off native capture use `FESQLSession::SaveGameSlot`. Keep the serialized object within 64 MiB. SQL-only transforms are incompatible with a paired save. See [save generations](Tests/Host/Slots.md) and [scheduled checkpoints](Checkpoints.md).

The [query tests](Source/ExtendedSQL/Private/Tests/ESQLQueryStreamTests.cpp) and [save tests](Tests/Host/Source/ESQLProbeEditor/Private/Tests/ESQLSaveTests.cpp) use isolated data.
