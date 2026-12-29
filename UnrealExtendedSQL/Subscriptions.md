# Watch SQL changes and named queries

Open a profile through `UESQLSubsystem` for Blueprint access. To try the example, copy the [market folder](Samples/BlankSQL/Content/SQL/market) to `Content/SQL/market`, stage it as UFS and use **Open SQL Memory Profile** with `market`. A profile can combine tables held in memory with tables that only send changes.

```json
{
  "format": 1,
  "id": "market",
  "databases": {"world": {"storage": "memory", "tables": ["stock", "price"]}},
  "resident": [{"table": "world.stock", "lists": ["lane"]}],
  "tracked": ["world.price"]
}
```

Create both tables as STRICT tables with primary keys in `world.sql`. Use unqualified names such as `price` when subscribing. The profile ID and registered read name must match their original spelling.

For this example, the three required files can be as small as the following.

`world.sql`

```sql
CREATE TABLE stock(id INTEGER PRIMARY KEY, lane TEXT) STRICT;
CREATE TABLE price(id INTEGER PRIMARY KEY, cost INTEGER) STRICT;
INSERT INTO price VALUES (1, 10);
```

`query.sql`

```sql
SELECT cost FROM price WHERE id=:id
```

`query.contract.json`

```json
{"version":1,"mode":"read","id":"lookup","cardinality":"one",
 "parameters":[{"id":"p","name":"id","type":"int64"}],
 "columns":[{"id":"amount","alias":"cost","type":"int64"}]}
```

In C++, use `Profile.Tracked.Add(TEXT("price"))` before opening an authority session. Each tracked table keeps its schema and a temporary change journal. Opening it skips the initial row scan. Row and table subscriptions work as usual. Use a resident declaration for cached lookups, list indexes or replication. Declare each table once. The transient before and after values for tracked tables in a single command share a limit equal to the profile's resident memory budget. A command over that limit rolls back with `TooLarge`.

## Trigger a change from Blueprint

The original memory bundle can include one checked command alongside `world.sql`, `query.sql` and `query.contract.json`. Stage both optional files as UFS. Supplying only one prevents the session from opening. For multiple commands, list the [bundled contracts](Bundles.md) in `contracts.txt`. All contracts load before the Ready message.

Save this statement in `command.sql` for a table with integer `id` and `cost` columns.

```sql
UPDATE price SET cost=cost+1 WHERE id=:id
```

In `command.contract.json`, require exactly one updated row.

```json
{"version":1,"mode":"write","id":"raise_cost","expect_rows":[1],
 "parameters":[{"id":"p","name":"id","type":"int64"}]}
```

On the authority, run **Execute Named SQL Command** with profile `market`, command `raise_cost` and **Bind SQL Integer** for `id`. A missing row refuses the command. On success, the node reports the revision and affected row count. **Cancel** can stop a queued command. Once execution starts, the node stays active and reports the final outcome. C++ projects can register additional commands with `LoadContract` and execute them via `WriteNamed`.

## Receive row changes

- **Watch All SQL Changes** listens to every resident and tracked table in the session.
- **Watch SQL Table** and **Watch SQL Row** select one table or primary key. Build an `FESQLKey` with each typed key part in primary key order.
- **Watch SQL List** selects one value of a configured list column such as `stock.lane`.

**On Changed** receives one revision and a batch of changes. **Get SQL Change Columns** lists column names in the order used by **Before**, **After** and the bit mask. An empty **Before** means a row entered the selection. An empty **After** means it left. SQL NULL is a value within a row. Repeated writes to a key during one publication merge into a single change. Rollbacks and net zero changes produce no event.

Enable **Trigger Once** for the first matching batch. For persistent listeners, keep the **Async Action** pin and **Cancel** it when the view closes. Setup errors, session close and explicit cancellation end the action through **On Failure**. A destroyed context ends delivery silently.

C++ uses `FESQLSession::WatchAll`, `WatchTable`, `WatchRow` or `WatchList`. A zero handle means registration failed. A session accepts up to 4,096 watchers and calls the matching ones in the order they were registered. Pass a valid handle to `Unwatch` before releasing the listener. The native delta view is borrowed for the duration of the call.

## Change history

In **Extended Framework → SQL → SQL Workbench → PIE Inspector** choose a session, **Changes** and **Record changes**. Play the game and filter by a part of a table or command name. The list shows the newest 1,024 changes with revision, operation, table, key, changed values, command and ticket. Choose a change to see every column before and after it. **Clear** keeps recording. **Stop recording** ends it and forgets the changes.

For a custom inspector, call **Set SQL History Capacity** before issuing commands, then **Get SQL Change History**. Break each entry and use **Get SQL Change Columns** to label its values. The mask uses one bit per column, with bit 63 shared by index 63 and higher. Compare the values for an exact list on wide tables.

```cpp
Session->SetHistoryCapacity(256);
// Later, after publication, get the latest ten price changes.
const auto Recent = Session->GetHistory(10, TEXT("price"));
Session->ClearHistory();
Session->SetHistoryCapacity(0);
```

Capture is off by default. Setting a capacity starts fresh. This session-local buffer holds up to 4,096 entries and an estimated 4 MiB, newest first on read. An oversized entry is skipped. Closing the session clears private row values. Avoid sending the contents to logs or support services. History records the net effect per key **per committed command**. Two commands that offset each other can therefore appear separately while the watcher sees no change. Rejected commands, retries that rolled back, and unchanged rows leave no entries.

Named commands use their registered ID. Set `FESQLCommand::DebugName` for a direct write or use its ticket to correlate the default label. The history never stores SQL text or parameter lists. Replica changes show the guest's published values with the local label `replica`. For permanent gameplay facts, write explicit [ledger events](Tests/Host/Ledger.md).

## Refresh a named query

**Watch Named SQL Query** runs a registered read immediately and again after a change to any dependency. Enable [Automatic Dependencies](QueriesAndSaves.md#discover-read-dependencies) to discover the source tables and refresh on revision changes for untracked sources. In manual mode supply all tracked dependencies, including those behind views. An empty **Dependencies** array watches every configured table in manual mode. Read **On Results** with **Read SQL Field by ID**, or feed the rows to **Preload SQL Asset Column**. Save and cancel the action as above.

In C++, include `ESQLReactive.h` and retain a `TSharedPtr<FESQLReactiveQuery>` as a member. This view subscribes to a registered `lookup` read accepting the integer parameter `id`.

```cpp
Subscription = FESQLReactiveQuery::Subscribe(Session.ToSharedRef(), TEXT("lookup"),
    {{TEXT("id"), FESQLValue::Integer(1)}}, {TEXT("price")},
    [Weak = TWeakObjectPtr<UMyView>(this)](FESQLResult Answer)
    {
        if (auto* View = Weak.Get()) View->ShowPriceResult(MoveTemp(Answer));
    });
```

One read can be in flight per subscription. Changes arriving before it completes are combined. A superseded result is discarded and refreshed, but never twice in a row. When a dependency changes every frame, every second result arrives with the older revision it was read at, so the view keeps moving. Compare `Revision` with the session's revision if that matters. A full queue or temporary barrier defers submission until a session update. Results can repeat when an unrelated row in a dependency changes. Standalone sessions must keep calling `Update()` on the game thread.

Registration errors can reply inline and return a null handle. A failed read or session close sends a terminal error. Cancel or release the C++ handle on the game thread to stop silently. The [automation test](Source/ExtendedSQL/Private/Tests/ESQLWatchTests.cpp) covers setup, queue pressure, row and list filters, cancellation, suspend and close.
