# Reuse statements, results and assets

Each feature is opt-in. Use [subscriptions](Subscriptions.md) for a live display, and keep ordinary named reads for one-off requests. These caches belong to a session or game instance and never share data between games.

## Statements

Call **Configure SQL Caches** after opening a profile and before submitting work. The same call clears both caches. It fails if the session is busy or a limit is invalid. Set statement capacity to zero to disable statement reuse, the default on a new session. A positive value up to 1,024 enables a least-recently-used pool for direct, named and frame queries and project command statements on that connection.

Each entry belongs to one exact SQL string and read/write mode. Reuse preserves the parameter indices and ordered column names. The worker resets the VM step counter, validates each parameter and enforces the new request's limits. Only successful statements return to the pool after reset and clearing bindings. Contract loading, editor connection tasks, replica writes, reconfiguration and closing release the pool. **Get SQL Cache Stats** reports cumulative counters and current sizes. Use an idle-session reconfiguration to discard all prepared statements.

## Query results

**Read Cached SQL Query** uses the same named contracts, typed inputs, stable field IDs and error pins as **Read Named Query**. Select a policy on **Make ESQL Query Cache Options**. A new session can retain 64 results with a 4 MiB estimated byte budget. Configure a result capacity from 0 to 4,096 and a nonnegative byte budget. Zero for either disables retention. Oversized results still reach the caller.

| Policy | Lifetime |
| --- | --- |
| None | Ordinary queued read. This is the default. |
| Frame | Reuse within the frame of delivery. A commit also invalidates it. |
| Until Changed | Reuse until a listed resident or tracked table changes. An empty list invalidates on every commit. |
| Timed | Reuse for a finite, positive number of real seconds after delivery, even across writes. |
| Session | Reuse across ordinary writes until explicitly cleared or evicted. |

Enable [Automatic Dependencies](QueriesAndSaves.md#discover-read-dependencies) for **Until Changed** to include sources behind joins and views. In manual mode list every dependency or leave the list empty if the profile does not track all sources. Unknown tracked names fail. Use timed or session caching only where older values are acceptable. The answer retains its original revision. Use **Clear SQL Query Cache** when external state affects a query. A catalog swap or replica publication clears all result policies. Expired results are removed during lookups or ordinary eviction.

The key includes the contract, typed arguments after applying defaults and policy settings. Equal concurrent calls share a worker request. A queued write separates groups and prevents hits from bypassing it. Exceptions, refusals and cancellations are never stored as successful results. Clear also prevents pending reads from repopulating the cache. Zero means the callback ran inline, including a hit. Treat every nonzero ticket as opaque and cancel it with `Session->Cancel(Ticket)`. Cancelling a subscriber leaves the other subscribers active.

```cpp
#include "ESQLRead.h"

if (!Session->ConfigureCaches(32, 64, 4 * 1024 * 1024)) return;
FESQLQueryCacheOptions Options;
Options.Policy = EESQLCachePolicy::UntilChanged;
Options.Tables = {TEXT("inventory")}; // Declared tracked or resident in this profile.
Session->ReadCached(TEXT("read_qty"), UESQLRead::BindInteger(TEXT("id"), 1), Options,
    [](FESQLResult Result)
    {
        if (!Result.IsSuccess()) return;
        const auto Rows = UESQLRead::TakeRecords(Result);
        // Consume owned rows or map them to a project struct.
    });
```

Use [struct mapping](Mapping.md) after delivery. The [asset cache](Assets.md#retention-and-load-priority) has independent lifetimes and budgets.
