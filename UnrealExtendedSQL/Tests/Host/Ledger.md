# Event readers, request receipts and transfers

Use [FESQLLedger](../../Source/ExtendedSQL/Public/ESQLLedger.h) on the game thread. Prepare a managed world with `FESQLWorld::Prepare`, then open the new file as a durable authority with `bManagedWorld = true`. The world builder creates the ledger tables automatically. Keep one ledger per session. Continue delivering session updates until pending replies arrive. Standalone owners call `Update()` on each open session and `Close()` before releasing it.

## Retry a purchase

For a Blueprint or C++ transaction using registered commands, see [typed receipts](../../QueriesAndSaves.md#retry-a-transaction). The direct ledger API below uses the same request numbering.

Authenticate the player first. Take the world ID from the session and the request epoch from the managed world's upgrade report. Number requests consecutively from 1 per world, epoch and player. Use a stable command name and version. The caller supplies the checked SQL and binds the authenticated account on the server.

```cpp
FESQLLedger Ledger(Session.ToSharedRef());
FESQLRequestId Id{Session->GetWorldId(), Report.Epoch, TEXT("ada"), 1};
FESQLCommand Purchase;
auto& Debit = Purchase.Statements.AddDefaulted_GetRef();
Debit.Sql = TEXT("UPDATE wallet SET credits=credits-:price WHERE id=:account AND credits>=:price");
Debit.ExpectedChanges = 1;
Debit.RefusalReason = TEXT("insufficient_credits");
Debit.Parameters.Add(TEXT("account"), FESQLValue::Text(Id.Player));
Debit.Parameters.Add(TEXT("price"), FESQLValue::Integer(35));
Ledger.Submit(Id, TEXT("buy"), 1, Purchase, OnReply);
```

A matching retry during execution joins the pending ticket. After a commit the same request returns its recorded terminal reply. The input digest covers the command identity, version, ordered statements, checks and typed bindings sorted by parameter name. Reusing a number with another payload fails. A refusal or constraint error rolls back the effect before storing the refusal. An interrupted transaction that leaves no receipt must be reconciled with the same request ID.

The ledger keeps up to 128 terminal replies per player in each epoch. To retain only the most recent eight, call `Ledger.Prune(Id, 8, OnReply)`. Pruning persists the lower bound and removes old replies in one transaction. A request below the bound or from an earlier epoch returns `OutcomeUnknown` without executing. Refresh authoritative state and resolve the pending request before offering another purchase. A restore starts a new epoch and removes the receipts of earlier ones. The current session revision on a replay identifies the observation point.

## Consume and trim events

Create a project-owned event table such as `CREATE TABLE history(id INTEGER PRIMARY KEY AUTOINCREMENT, reward INTEGER NOT NULL) STRICT`. Append events in the same command as the change they describe. Leave IDs to SQLite. Register all readers before the first trim.

```cpp
Ledger.RegisterReader(TEXT("history"), TEXT("quest"), false, OnRegistered);
Ledger.RegisterReader(TEXT("history"), TEXT("analytics"), true, OnRegistered);
```

The first reader starts with the oldest retained event. The second starts at the current high-water mark. Reopening a registered reader preserves its position. After successful registration, call `ReadNext(Table, Reader, OnRead)`. An empty result means there is no next event. Pass the returned ID and a checked project command to `Consume(Table, Reader, EventId, Effect, OnReply)`. The cursor and effect commit together. A skipped or stale ID is refused. For a consumer that sends data outside SQLite, use an outbox and idempotent delivery for the external action.

`Trim(Table, OnReply)` removes only the prefix handled by every registered reader. A long log takes several commits, so other work continues in between. `Changes` on the reply counts every removed event. Preserve lasting facts in separate tables. The [native test](../../Source/ExtendedSQL/Private/Tests/ESQLLedgerTests.cpp) restores a world after trimming the log to zero and checks that new IDs still advance.

## Move a balance between two files

Use two durable authorities and keep both sessions updating. On opening the pair, call `Ledger.RecoverTransfers(Destination, Destination->GetWorldId(), Adjust, OnReply)` on the source ledger. Wait for success before offering another transfer. A credit that the destination refuses stays open while the others are paid. The reply then carries the first refusal. The [packaged probe](Source/ESQLProbe/LedgerProbe.cpp) provides a complete balance adjustment function.

```cpp
FESQLTransfer Move{Session->GetWorldId(), Destination->GetWorldId(),
    TEXT("move_001"), TEXT("ada"), 35};
Ledger.Transfer(Destination, Move, Adjust, OnReply);
```

Use a fresh unique ID for each logical transfer and retain that ID for retries. Supply a trusted, stable adjustment function that receives the account and signed amount and returns a single statement requiring exactly one affected row. It must enforce the available balance on debit and reject overflow. The source and destination should use compatible account schemas.

1. Debit the source and record an open transfer in one fully synced transaction.
2. Credit the destination and store a permanent receipt keyed by origin and transfer ID with a full sync.
3. Mark the source transfer settled with a full sync.

If the destination is unavailable after debit, keep the open record and resume it with the same counterpart. A crash after credit can lead to a repeated delivery. The permanent receipt prevents a second credit. Transfer records stay separate from ordinary request pruning. Retain both files together when restoring paired accounts. This protocol does not reconcile independent historical restores or protect against deliberate changes to either file.

## Check the process-loss boundaries

Use the staged Win64 acceptance host from [the host instructions](README.md). The probe deliberately stops its own disposable process. Each case requires a fresh directory. Keep the same directory for the verification launch.

```powershell
foreach ($Phase in 0..3) {
    $User = Join-Path $Work "Transfer$Phase"
    if (Test-Path -LiteralPath $User) { throw "Use a fresh directory for $Phase" }
    $Flags = "-unattended -nullrhi -nosound -nop4 -UserDir=`"$User`""
    $Stop = Start-Process -FilePath $Game -ArgumentList "-ESQLTransfer=$Phase $Flags" -WindowStyle Hidden -Wait -PassThru
    if ($Stop.ExitCode -ne 85) { throw "Expected an interrupted transfer at $Phase" }
    $Check = Start-Process -FilePath $Game -ArgumentList "-ESQLTransferVerify $Flags" -WindowStyle Hidden -Wait -PassThru
    $Result = Get-Content -LiteralPath "$User/Saved/ESQLProbe/Transfer.json" -Raw -ErrorAction Stop | ConvertFrom-Json
    if ($Check.ExitCode -ne 0 -or !$Result.passed -or $Result.before_debit -ne ($Phase -eq 0) -or
        $Result.source -ne 65 -or $Result.destination -ne 135 -or $Result.retries -ne 2) { throw "Failed transfer case $Phase" }
}
```

Cases 0 to 3 stop before debit, after debit, after credit and after settlement. Before debit the original balances survive and the first retry initiates the transfer. Later cases must recover the completed transfer before retrying. The probe checks that both retries leave exactly one debit and one credit.
