# SQL settings, batches, event readers and text

## Try a persistent purchase

Copy the [campaign directory](Samples/BlankSQL/Content/SQL/campaign) to `Content/SQL/campaign` and [stage the bundle](Bundles.md). The example is a durable, single-wallet world. Run it in standalone play or on the server. The first open seeds 20 credits and a ticket price of 5.

1. Get the game instance's SQL subsystem. Call **Open SQL Durable Profile** with profile `campaign` and slot `demo`. Branch on success.
2. Call **Consume SQL Events** with table `events`, reader `statistics` and types containing `purchase`. Leave manual confirmation and start-now off for this example. From **On Events**, iterate **Records** and use **Read SQL Field by ID** with `amount`. Handle **On Failure**.
3. On a purchase input, read **Get SQL Config Integer** for `prices.ticket`. Use **Bind SQL Integer** with name `amount` for the input map on two **Make ESQL Named Command** nodes. Name them `charge` and `record_purchase`. Feed a **Make Array** of both commands in that order into **Execute Atomic SQL Batch**.
4. On success the first purchase leaves 15 credits and one event. Four purchases exhaust the wallet. The fifth fails without recording an event. Close after **On Confirmed** and reopen the same slot with the same reader to resume. **Start Now** only affects first registration.

A C++ caller can use the same bundle and contracts. Depend on `ExtendedSQL` and include `ESQLSettings.h`, `ESQLSubsystem.h` and `ESQLEvents.h`. Keep the returned subscription on the object that owns the listener. The capture-free example uses a local handle for illustration.

```cpp
auto* SQL = GameInstance->GetSubsystem<UESQLSubsystem>();
FString Error;
if (!SQL || !SQL->OpenDurableProfile(TEXT("campaign"), TEXT("demo"), Error)) return;
const auto Session = SQL->FindSession(TEXT("campaign"));
if (!Session) return;
FESQLEventOptions Options;
Options.Table = TEXT("events");
Options.Reader = TEXT("statistics");
Options.Types = { TEXT("purchase") };
auto Listener = FESQLEventConsumer::Subscribe(Session.ToSharedRef(), Options,
    [](int64 Through, const TArray<FESQLRecord>& Page)
    {
        for (const auto& Record : Page)
        {
            FESQLValue Amount;
            if (UESQLRead::ReadField(Record, TEXT("amount"), Amount))
                UE_LOG(LogTemp, Display, TEXT("Purchase %lld"), Amount.IntegerValue);
        }
    },
    [](FESQLResult Result){ UE_LOG(LogTemp, Warning, TEXT("%s"), *Result.Message); });
// Assign Listener to a TSharedPtr<FESQLEventConsumer> member before leaving scope.
FESQLValue Price;
if (!UESQLSettings::Lookup(*Session, TEXT("prices.ticket"), Price)) return;
TArray<FESQLNamedCommand> Commands;
for (const TCHAR* Name : { TEXT("charge"), TEXT("record_purchase") })
{
    auto& Call = Commands.AddDefaulted_GetRef();
    Call.Command = Name;
    Call.Inputs.Add(TEXT("amount"), Price);
}
Session->WriteBatch(MoveTemp(Commands), [](FESQLResult Result)
{
    if (!Result.IsSuccess()) UE_LOG(LogTemp, Warning, TEXT("%s"), *Result.Message);
});
```

## Settings

For a new project add the table returned by **SQL Config Schema** (`UESQLSettings::Schema`) and mark `world.sql_config` resident. The [sample schema](Samples/BlankSQL/Content/SQL/campaign/world.sql) uses STRICT ANY to preserve the storage type. A key is unique within a world. A project can include scopes in keys such as `audio.volume` or `player_1.hints`.

- Supply **Apply SQL Config Defaults** with a map from keys to SQL values on open. New defaults replace a value only if it still equals its previous default. Resets follow the latest default. Setting a value equal to that default opts back into future updates. Keys omitted from an update are retained.
- Use **Make ESQL Value** with Integer (including 0 and 1 for booleans), Real or Text. A type change needs a schema migration. An unknown key, NULL, blob or type mismatch fails a set. To introduce a key, apply defaults first.
- **Get SQL Config** reports presence and can return the default. The Bool, Integer, Float and String nodes return the supplied fallback on a missing key or type mismatch. **Get SQL Config by Prefix** returns current values, and all of them for an empty prefix. Getters use the published resident cache. Wait for the asynchronous writer's success before reading its result.
- Bind **Watch SQL Config Changes** for one key or leave the key empty for all. The columns are `key`, `value` and `default_value`. Defaults can change on an overridden row. Compare the value field if only effective settings matter.
- Native callers can use `UESQLSettings::Defaults` and `Change` to build a regular command for `Session->Write`. Pass a null value pointer to reset. A settings update uses up to 32 keys per statement, subject to session budgets. For larger sets, split updates or configure appropriate budgets.

## Atomic batches

Each caller adds one or more registered write contracts and their own parameter maps to an array. Submit it when all participants are ready. Binding validates every call before it reaches the queue. A single savepoint covers the resulting statements and one completion reports the final outcome for all participants. Contract row checks and individual execution budgets remain active alongside the connection's overall statement and step limits. Only commits publish changes. The normal queue can still process other independent operations.

Use the async node's success and failure pins for follow-up actions. The native callback can run inline on immediate refusal. A queued cancellation can prevent execution. A started write delivers its actual outcome. Keep authority-only inputs on the server.

## Event readers

Use an append-only table with `id INTEGER PRIMARY KEY AUTOINCREMENT` and any additional project columns. Managed worlds already have the cursor tables. For an unmanaged schema include **SQL Ledger Schema** (`FESQLLedger::Schema`) once. Write events with checked commands in the same batch as the changes they describe. A row watcher remains the simpler choice for refreshing current UI state.

- Give each independent consumer a unique, stable reader name. Only one active subscription may own each table and reader pair within a session. Keep the C++ handle alive or use the Blueprint **Consumer** output to cancel. The game-instance subsystem pumps subscriptions. Standalone C++ sessions must call `Update()`.
- Set page size to 1–128. Each update can request at most one page per reader. A page that exceeds the session's time, step, row or byte limit is read again in smaller parts. The subscription fails if even a single event stays over the limit. An empty read waits for a revision change. With many readers, list the event table under `tracked` in the profile. An idle reader then waits for a change to that table instead of asking after every commit.
- A full request queue or a suspend moves a registration, read or confirmation to a later update. It does not end the subscription. Optional types match a text column exactly. Filtered rows advance the cursor. A fully filtered page is confirmed automatically.
- **Through ID** is the last scanned event, including filtered events. In automatic mode the consumer requests confirmation when the handler returns. For asynchronous work enable **Manual Confirmation** and call **Confirm SQL Page** with the same ID once ready. The return value means the confirmation was accepted. **On Confirmed** reports commit.
- Pass named commands to confirmation for SQL effects that must commit with the cursor. Failure rolls back the effects and cursor and ends the subscription. Resubscribe to retry. A stop before confirmation leaves events available for replay. A submitted confirmation can still commit after cancellation. Use event IDs for idempotency when calling external services.
- Register every reader before using `FESQLLedger::Trim`. Records expose SQL column names as field IDs. See the [ledger contract](Tests/Host/Ledger.md) for retention and durability.

## Localized text

For a localized plain column, pass its SQL value, namespace, row reference and column name to **Make Localized SQL Text**. The resulting `FText` uses the catalog editor's stable identity. **SQL Text Key** exposes the same key for a localization pipeline. Keep the original profile, table, row key and column stable or migrate the localization entries when renaming them.

For a serialized text column, bind **Serialize SQL Text** to a text parameter and recover it with **Read SQL Text**. The reader accepts plain strings and every macro that Unreal writes, including `NSLOCTEXT`, `LOCTEXT`, `INVTEXT`, `LOCTABLE` for string tables and `LOCGEN_` for formatted text. Unreal loads the asset of a string table in the background when it is not in memory yet. SQL NULL and a malformed macro return false. **Make Localized SQL Text** and **Serialize SQL Text** can be combined to store an explicit namespace, key and source. The project still owns translation gathering, translations and staging cultures.
