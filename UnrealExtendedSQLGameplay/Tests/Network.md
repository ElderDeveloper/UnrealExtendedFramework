# Controller intent loopback

Prepare a fresh ESQLProbe host using `Tests/PrepareHost.ps1` and build its `ESQLProbeEditor Win64 Development` target. The host receives a test game mode and a player controller with a replicated `UESGIntentComponent`. Only the probe URL selects this mode. The regular probe and `-ESGCheck` are unchanged.

Run from this folder with a new output path per case.

```powershell
python .\ESGNetProbe.py $EditorCmd $Project "$Results\listen" --mode listen --iris 0
python .\ESGNetProbe.py $EditorCmd $Project "$Results\dedicated" --mode dedicated --iris 0
python .\ESGNetProbe.py $EditorCmd $Project "$Results\reconnect" --mode dedicated --iris 0 --reconnect
```

Use `--iris 1` and another output directory to request Iris replication. The driver starts a server on loopback, waits for its managed world, then connects another editor game process. Server and guest have separate user directories, logs and reports. The driver stops only its own test processes after both results arrive or the case fails.

1. Both processes check their actual replication driver and apply 5% simulated packet loss and 60 ms of lag. The server binds the remote controller to the test identity `ada` in `camp`. The client requests a badge. A second local send is blocked until the reply.
2. The guest repeats the accepted request using the original key and old revision. It must receive the existing receipt. The host must grant exactly one badge.
3. The client requests a plan that adds one badge and then spends three at the new revision. The second action fails and rolls the first back. The guest sees the public reason `refused`. The private balance, step number and output remain on the host.
4. The host verifies two policy calls, an accepted receipt, a private `insufficient` refusal and one remaining badge. The guest must see three matching replies.

## Packaged clients with an editor server

Run these commands from the plugin root. Use the executable inside the prepared Development archive’s `Windows/ESQLProbe/Binaries/Win64` directory. These commands run separate processes in fresh output folders. Each host and guest checks the actual replication mode and applies the same packet settings.

```powershell
python -B Tests/ESGNetProbe.py $Game $Project "$Scratch/Coop" --mode listen --iris 0 --expedition --packaged
python -B Tests/ESGNetProbe.py $Editor $Project "$Scratch/Dedicated" --mode dedicated --iris 1 --expedition --packaged-client $Game
python -B Tests/ESGNetProbe.py $Editor $Project "$Scratch/Views" --mode dedicated --iris 1 --attributes --packaged-client $Game
```

`--packaged-client` changes every guest launch including a replacement connection. The host continues to use the editor’s `-server` mode. The result distinguishes `packaged_clients` from `packaged`, which requires a packaged host as well. The test validates the two-seat survey, and the separate attribute run verifies filtered health views against the server ledger across disconnect, revocation and replacement. A packaged dedicated server target needs its own release check.

## Interrupted connection

Add `--reconnect` to either mode with either replication driver. The driver creates one request ID and launches a first guest in `lost/`. The guest first completes a reliable round trip under the normal loss settings. It then disables outgoing loss before submitting the claim and switches to 100% incoming loss immediately after sending it. It cannot receive the answer or retransmission requests. The host keeps its 5% packet loss and 60 ms lag.

1. The driver waits for `lost/Saved/ESGNet/Waiting.txt` and the host's read of the committed receipt in `host/Saved/ESGNet/Committed.txt`. It terminates only the first guest process. Any receipt delivered to that guest fails the case.
2. After the server observes logout, the driver launches a fresh process in `guest/` with the original request ID. The server binds a new controller to the same test identity. The new guest uses 5% packet loss and 60 ms lag. Its first reply must replay the accepted claim at the old offered revision.
3. The host explicitly permits public action index 1 on the failed spend. It then withdraws that permission and the guest retries the same denied request. The replay must omit the index. Both answers hide the private reason and output.
4. The server revokes the binding. The guest waits for the intent component's local binding event before checking that a fresh request cannot be sent. Under Iris, a separate controller RPC can arrive before the component processes its update. The server checks two connections, two plan resolutions, one grant, one refusal and exactly one badge.

Read `Results.json` for outcomes and process IDs. Inspect `host/Engine.log`, `lost/Engine.log` and `guest/Engine.log` for transport diagnostics. This fixture uses a fixed test identity. A deployed host must derive it from its own authentication service.

## A guest view under constant writes

```powershell
python -B .\ESGNetProbe.py $EditorCmd $Project "$Results\Viewslisten0" --views --mode listen --iris 0
python -B .\ESGNetProbe.py $EditorCmd $Project "$Results\Viewsdedicated1" --views --mode dedicated --iris 1
```

The guest opens the view of its own purse over the player's component. The host writes twenty times a second, four of them for the guest and the others for another player. The guest buys twelve lamps, each time from the version that it sees, and then the host binds the same connection to somebody else.

1. Every version of the view arrives, in order and without a gap. Writes for other players cause no update. A fact that is visible to the host only never appears.
2. An unrelated write between look and purchase refuses nothing. If the purse itself changed on the way, the answer is `stale_offer` and the guest decides again on the new version.
3. After the new binding the view becomes unknown before the purse of the other player appears.
4. The driver reopens the world read-only and compares the lamps, the balance and every stored answer with what the guest reported.

## Dynamic Actions across a disconnect

Prepare with `dynamic_actions` enabled. This case needs Rules and Dynamic Actions only. The driver uses one host and one connected guest at a time. It closes the interrupted guest before launching the replacement process.

```powershell
python -B .\ESGNetProbe.py $EditorCmd $Project "$Results\Actionslisten0" --actions --mode listen --iris 0
python -B .\ESGNetProbe.py $EditorCmd $Project "$Results\Actionsdedicated1" --actions --mode dedicated --iris 1
```

`--actions` includes the same incoming packet cut as `--reconnect`. Use only one of these flags. Check `Results.json` for the two guest process IDs, the host and owner traces, revocation and the reopened database totals. Each normal connection uses 5% loss and 60 ms lag. The first guest switches to 100% incoming loss with outgoing loss disabled at the press.

1. The test host binds `miner` to scope `quarry`. The guest sends a `dynamic_start` request for the `pick` slot, sequence 7 and the offered revision. Only the authority resolves this into a named mining program with generation 3, a private activation and the equipped rank, tool and charm.
2. After reading the committed active row, the host signals the launcher. The first guest is terminated with no receipt. A fresh guest authenticates as the same test player with a new view grant and replays the original request ID and stale offer. The policy must have run only once. The returned receipt has no private output.
3. The owner accepts revision 2. The host removes the charm, settles the pinned build and retries settlement under the same key. A correction for revision 4 goes out before its row. The guest must suppress its old active view and refuse the late row. After acknowledgement it receives the completed row and rejects an older correction.
4. The host withdraws access while a read is pending. The guest revokes its mirror and refuses the old grant. The same connection is rebound to the test identity `spectator`. The host checks that an ownership query returns an empty view for this identity, even if its disclosure callback approves. The spectator receives only a parameterless pick cue. The two owner trace rows are local test evidence from before the role change.
5. A separate read-only SQLite connection checks the original intent, four accepted request receipts, revision 4, one completed activation and two counted swings. The saved equipment no longer grants the bonus. The original program still spends one of three energy, grants six ore and awards one gem on the second swing.

The test identities and cue transport belong to the disposable host. Production authentication, grants and the choice of public cues remain project responsibilities.

## Revoke a survey view in transit

Enable `scenarios` in the test host. From `Tests`, give each run a fresh output directory.

```powershell
python -B .\ESGNetProbe.py $EditorCmd $Project "$Results\Planslisten0" --scenarios --mode listen --iris 0
python -B .\ESGNetProbe.py $EditorCmd $Project "$Results\Plansdedicated1" --scenarios --mode dedicated --iris 1
```

One guest plays the pilot. The server simulates a teammate. The pilot first receives the authorized roster in chunks of at most 113 bytes. During the next transfer the host moves that teammate to another team. The server refuses to continue the old grant and tells the receiver to discard its partial buffer. A new projection shows the empty team. For the last transfer the host revokes access between the final chunk and its application acknowledgement.

The receiver checks each grant, byte offset, order and player. It applies exactly two views and discards two. After shutdown the driver reopens the world independently and checks both team memberships, roster 4 and scope revision 3. This covers transfer and display on one live controller. Login and service callbacks use test identities.

## Four guests sharing one chest

Prepare with `items` enabled and rebuild the isolated host. Allow memory for five simultaneous NullRHI game processes. Each invocation needs its own output directory. From `Tests`, run a short functional check and then the ten-minute soak.

```powershell
python -B .\ESGNetProbe.py $EditorCmd $Project "$Results\chest-smoke" --mode dedicated --iris 1 --chest-seconds 2
python -B .\ESGNetProbe.py $EditorCmd $Project "$Results\chest-soak" --mode listen --iris 0 --chest-seconds 600
```

`--chest-seconds` includes the process restart automatically. The timed interval begins after reconnect and runs through an even number of moves, at least eight. The separate `--timeout` budget covers startup, login, process replacement and outstanding replies. Every connection applies 5% loss and 60 ms lag. Each process runs at up to 30 frames per second.

* The host creates a 300-place chest and a 60-place locker for each guest. The chest holds a single satchel with a one-place interior containing seven ore. The real Items provider grants one access generation per player.
* Each turn the host reads the committed stack and container records. The active guests receive a public copy of this party’s bag identity, nested custody, holder, quantity and revision. Each verifies it before replying through its owning controller. Once all replies arrive, the host submits simultaneous takes at one offered revision in rotating seat order. Exactly one wins. Only the holder submits the next return. Losing requests must record `stale_revision`.
* The host withholds the first committed transfer reply. The driver terminates seat 1, waits for logout and lease removal, then launches a fresh guest. The host reopens the lease, replays the original receipt and verifies the same custody before resuming.
* Seat 4 closes the chest. A move with the current stack and scope revisions but the revoked generation must fail with `access_expired`. The guest rejects any copy while closed and must skip exactly two rounds before reopening. One controller carries access and copy RPCs in order.
* `Results.json` records elapsed time, process IDs, copy counts and arbitration results. The driver stops the host and independently checks `host/Saved/ESGNet/host.db` read-only. Every transfer and rejection must have its expected receipt. The final state must contain exactly one satchel at the chest and seven ore inside it.

This case uses fixed test seats and an intentionally small public party view. It exercises replicated controller traffic and SQL custody. Run `UnrealExtendedSQLGameplay.Items.DurableCapacity` separately for single grants, transfers, consumption and recovery at 60, 300 and 2,000 occupied places. That test seeds existing stock in batches of at most 256, allows enough result rows for the inventory and keeps the normal SQL step and statement limits. `UnrealExtendedSQLGameplay.Items.Grid200` checks that sorting the full 10×20 grid leaves every cell occupied exactly once.

The four-guest test uses a read timeout of 500 ms for the five local game processes and a 1,024-row limit for their shared scope. It keeps the default worker step limits. A first extended trial with the default 50 ms timeout stopped with a read failure during a concurrent build. The network result measures conservation and authorization under loss. It does not establish frame or read latency budgets.

## Health for two viewers

Prepare with `attributes` enabled, build the isolated editor target and allow memory for three NullRHI processes. Use a new result folder each time. The owner process restarts automatically. Keep the observer connected throughout.

```powershell
python -B .\ESGNetProbe.py $EditorCmd $Project "$Results\attributes-dedicated" --mode dedicated --iris 0 --attributes
python -B .\ESGNetProbe.py $EditorCmd $Project "$Results\attributes-listen-iris" --mode listen --iris 1 --attributes
```

The [arena fixture](ESGAttributeProbe.inl) assigns test identities by connection order. A project must authenticate them on the host. Each viewer has one [production watch](../Source/ExtendedSQLAttributes/Public/ESGAttributeWatch.h) for each of 300 wolves, initially at 100 health. The host supplies the complete field grant after each access change. The controller sends sparse replacements as five integers per changed row. These carry the wolf index, generation, health, optional owner-only focus and a public health event code. A removal carries generation zero, absent amounts and no event. The guest independently checks each packet against the expected authorized rows and rejects extra fields, old generations, missing removals, duplicates and out-of-order updates.

1. Ada sees 300 health values and her own wolf's focus. Cam starts as a spectator outside the area and sees only one global wolf. A host-only pool changes from 777 to 790 with a named private cause. Neither viewer may get a changed watch sequence or an update for that commit.
2. The host submits nine separate batches of 100 hits. Each batch visits a different third of the owners. Each complete rotation lowers every health value by one. After the first rotation, the host rebinds Ada's connection to Bob. Bob loses Ada's focus, gains his own, leaves the area and returns. Cam enters as a guest. Two health rows then require owner access in addition to area access.
3. After the second rotation, the driver ends Bob's process and waits for logout and cancellation of all 300 watches. The host raises his focus from 41 to 42. Cam's display must stay unchanged. A fresh guest bound to Bob must receive the new focus and the restricted health rows. The host restores the public audience before the third rotation.
4. A single transaction removes Bob's wolf and creates generation 301 at the same ID. Both displays must clear before a fresh grant reveals the new health of 67. Three ordered hits leave zero after clipping. Each viewer gets one replacement and one empty-pool signal.
5. Both viewers exercise the real intent component. The host accepts two owner explanations, refuses six unauthorized requests and rejects two unaffordable debits. The controller receives no explanation body, failed step or private refusal reason. Scope revisions accompany offers and receipts. Per-owner watch sequences, raw events, source identities, private fields and explanations stay on the server.

The [driver](ESGNetProbe.py) checks the interrupted guest's `Partial.json`, both final guest reports and the host's counters. Expect 3,009 replacement rows including 304 removals, 1,500 visible health events and a final health sum of 29,003 on each guest. The driver then stops the isolated host and independently reopens its SQLite file read-only. It checks every generation and amount, private balances, the 26 receipt outcomes and the last 512 ordered events. The test validates the application payloads sent and received through the controller. It does not capture raw UDP traffic.

Each hit batch starts in one host frame. The next batch waits for both clients to acknowledge the last publication. In `Results.json`, `host.batches` records settlement read and write steps, time to commit, scope publication time, elapsed time to the completed host views and elapsed time through both acknowledgements. The 600 watches must share one owner read per hit batch. Its SQL steps, worker time and game-thread callback time are recorded separately. This run uses the default queue depth, a 2,048-row result limit, 600,000 read steps, 150,000 command steps and a 500 ms read timeout. Processes run at up to 30 fps with 5% packet loss and 60 ms lag. Use a separate settlement benchmark for the worker and game-thread frame budgets.

## Effects countdown and paid actions

Prepare a host with `effects` selected. The default feature list includes it. This mode needs a Windows host and a separate guest process on the same machine. Rules-only builds keep the same controller RPC signatures and omit Effects code.

```powershell
python .\ESGNetProbe.py $EditorCmd $Project "$Results\Effectslisten0" --mode listen --iris 0 --effects
python .\ESGNetProbe.py $EditorCmd $Project "$Results\Effectsdedicated1" --mode dedicated --iris 1 --effects
```

Use new folders for the other replication combinations. The [fixture](ESGEffectProbe.inl) runs at up to 60 fps with 5% packet loss and 60 ms lag. Both drivers confirm their impairment settings. A 500 ms SQL read timeout accommodates local process contention.

* The guest pairs seven clock replies with its local send and receive times. The [runtime timer](../Source/ExtendedSQLEffects/Public/ESGEffectTimer.h) uses the shortest round trip to estimate world time. The guest never receives the host process's performance-counter origin.
* **Use Effect Action** activates a 20-second dash and spends 12 of 20 stamina. A retry must return the original receipt. A second attempt with a new key receives a redacted cooldown denial. No plan, payer, private field, exact failure, or SQL output reaches the guest.
* The host publishes one **effect_left** projection, freezes the member, then resumes it. The guest rejects old anchors and samples 12 frames per phase. **Cancel Effect Action** stops the original occurrence and replays its receipt. The host withdraws the controller binding and publishes a removal. The guest waits for both notifications, rejects the last anchor and verifies that another action is refused locally.
* The [driver](ESGNetProbe.py) compares the 36 guest readings with independent host timestamps using Windows' shared monotonic performance counter. Every moving reading must be within 100 ms of the authority. Frozen readings must match exactly. This comparison happens after the guest records its readings. `Results.json` includes the traces, maximum error, best clock round trip and action, denial, cancellation and replay latencies in milliseconds.
* After stopping the host, the driver opens its private database read-only and verifies five revisions, six receipts, one charge, one cancellation, eight stamina, the unchanged private attribute and the retained 30-second cooldown. The stored activation, pause and resume timestamps must reproduce all three timer anchors. This measures the application payloads and loopback clock profile. It does not measure raw UDP traffic or clock asymmetry between machines.

## Ordered mining, service interruption and return

Use the default full probe, a fresh output directory per invocation and the prepared editor command and project paths. Both replication drivers and listen or dedicated hosting are selectable.

```powershell
python -B Tests/ESGNetProbe.py $EditorCmd $Project "$Results/Ordered" --mode dedicated --iris 1 --lane
python -B Tests/ESGNetProbe.py $EditorCmd $Project "$Results/Sources" --mode listen --iris 0 --actions
python -B Tests/ESGNarrativeProbe.py $EditorCmd $Project "$Results/Ticket" --mode listen --iris 1
python -B Tests/ESGInventoryProbe.py $EditorCmd $Project "$Results/Locks" --mode dedicated --iris 0
python -B Tests/ESGWorldProbe.py $EditorCmd $Project "$Results/Return" --mode listen --iris 0 --fps 60 --travel
python -B Tests/ESGQuestCut.py $EditorCmd $Project "$Results/Furnace" --furnace
```

The ordered run submits 120 competing requests with 16 ordered decisions. A request that encounters busy must keep its identity. Eight starts cost one energy each. Cancelling before a pulse leaves the ore untouched. The host restores a closed world to a second file and rebinds the player. Both files must agree on all 32 receipts and 123,456,789 microseconds. An accepted prior request replays, a missing one blocks the next charge. The independent reader checks storage after both processes stop.

The [action matrix](../Docs/ActionCompatibility.md) covers the extra domains. The [dialogue](../Docs/Dialogue.md), [interaction](../Docs/Interactions.md) and [transfer](../Docs/Transfer.md) cases use separate application adapters. Use [Expedition](../Docs/Expedition.md) for packaged co-op. The furnace interruption is a separate two-process recovery check with no network dependency.
