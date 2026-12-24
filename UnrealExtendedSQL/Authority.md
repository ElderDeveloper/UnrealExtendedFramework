# Allow commands from authenticated players

Create one [FESQLAuthority](Source/ExtendedSQLNet/Public/ESQLAuthority.h) per open managed durable world. Pass the world session and epoch from [world preparation](Tests/Host/Worlds.md). Keep the authority in the game instance across map changes and disconnections. End it when changing or restoring worlds.

## Bind a connection

The server allocates a fresh nonzero handle per connection. Derive that handle from the sender of the server RPC. Never deserialize a player ID or a connection handle from the request. The verification function must resolve the handle through a completed project login, such as a verified platform ticket. Reject unverified identities. Unreal's login ID alone does not prove ownership.

The project supplies `VerifyLogin(uint64 Handle, FString& OutPlayer, bool& bOutSpectator)`. Return a stable, canonical, unique player ID, including for a spectator. A spectator can receive a projection and cannot issue commands.

```cpp
auto Authority = MakeShared<FESQLAuthority>(Session.ToSharedRef(), Report.Epoch, VerifyLogin);
const bool bRegistered = Authority->Register(TEXT("buy"), 1, {EESQLType::Integer},
    [](const FString& Player, const TArray<FESQLValue>& Args, FESQLCommand& Command)
    {
        if (Args[0].IntegerValue != 1) return false;
        auto& Step = Command.Statements.AddDefaulted_GetRef();
        Step.Sql = TEXT("UPDATE wallet SET credits=credits-:price WHERE id=:account AND credits>=:price");
        Step.Parameters.Add(TEXT("account"), FESQLValue::Text(Player));
        Step.Parameters.Add(TEXT("price"), FESQLValue::Integer(35));
        Step.ExpectedChanges = 1;
        return true;
    }, 10, TEXT("insufficient_credits"));
```

This example accepts one product ID. The server determines the cost. Validate all gameplay inputs in the factory and check authorization, balances and ownership in the transaction. Bind every input that distinguishes a request to its SQL. Use a stable command for each version. Keep the factory free of external effects, including rewards, because a retry can call it again before the ledger decides whether to execute the command. At least one statement must check its affected row count.

Finish registration before the first login and fail startup if registration fails. Compare the authority's `Fingerprint()` with the guest's `FESQLAuthority::Fingerprint({{TEXT("buy"), 1, {EESQLType::Integer}}})` during the join. The fingerprint covers command names, versions and ordered parameter types. Reject empty or mismatched fingerprints. Bump the version when semantics change.

Call `Connect(Handle, Player, Evicted)`. Refuse the join on failure. Retire the previous transport if `Evicted` is nonzero. Never reuse the previous handle. Drop the connection if `IsConnected(Handle)` becomes false. Call `Disconnect(Handle)` when the transport closes.

## Process a request

Call `Submit(Handle, World, Epoch, Number, Name, Version, Args, Reply)` on the game thread. Carry the request's original world and epoch on every retry. The guest never supplies SQL. The authority builds a checked, full-sync command for the authenticated player and uses the [durable ledger](Tests/Host/Ledger.md) for both initial execution and retries. Use consecutive numbers from one per player, world and epoch. Keep the exact request across reconnects. A guest that restarts must continue after its last number. If it starts at one again, it gets the stored answers of its old requests without any new effect. A different input on an existing request cannot spend again.

Keep calling `Session->Update()` on the game thread. The reply can also run synchronously. Capture a weak transport and its original handle. Deliver replies only to that live transport, after applying the last visible change required by the command. Send only the returned status and optional registered public refusal. Never send a SQLite code, SQL error, affected row count, global revision or internal failure description.

- `Completed` includes an exact replay of a successful request.
- `Refused` with the registered public reason is a stored refusal, by the command or by a table's own rule. Its number is used up. Without a reason nothing was stored. The request was malformed, the factory refused it, or the number belongs to a request with other inputs. Register a reason for each command, so a guest can tell the two apart.
- `Busy` calls for backoff. A failed admission did not consume a receipt number. Requests with later numbers cannot run before it and are answered `Busy` too. Send them again in order and within the budgets below. A request over a limit is only answered `Busy`, but eight of them within a second end the connection.
- `OutcomeUnknown` requires reconciliation. A pruned receipt or earlier restore epoch cannot execute again.
- `Failed` gives no internal details. Resolve uncertain state before choosing a new request number.

## Enforce budgets

Each authenticated player has 16 pending calls, 20 starts per rolling second and an optional stricter per-command ceiling. Many guests together can fill three quarters of the session's queue. After that their requests are `Busy`, and the rest stays free for the host's own work. Argument types must match exactly. Up to 32 arguments share 4,096 bytes of value data. The transport must separately bound decoding before allocating. Nonfinite numbers, embedded string terminators and malformed envelopes fail admission.

Call `BeginBaseline(Handle)` before starting a baseline and `EndBaseline(Handle)` on completion or cancellation. Only one baseline may run per player and at most two may start per minute. Reconnecting keeps the original limits. Eight malformed envelopes or limit violations in a rolling second invalidate the connection. The authority retains at most 4,096 active or recent player records and reclaims idle detached records at subsequent logins after one minute.

Run [UnrealExtendedSQL.Network.Authority](Source/ExtendedSQLNet/Private/Tests/ESQLAuthorityTests.cpp) in the independent host. It verifies lost replies across a database reopen, duplicate and changed requests, connection replacement, stale scope, public refusal text, independent limits and proof failure.
