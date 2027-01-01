# Running an Extended Debug playtest

Use an isolated, offline Development profile. The game registers the exact test actions, probes and temporary state that it is prepared to expose. The runner never calls console commands or cheat handlers. Its entry points are local and add no network RPC.

## Try a failure and a clean run

The [PlanTrial test project](../../Tests/PluginPlans/README.md) can generate the required maps, build the targets and run automation without a game of your own. Pass `--editor-project <path-to-uproject>` to the Python runner with the matching UnrealEditor executable to run a separate game process. The runner adds `-game`. Use `--inventory-example` for the four inventory fixtures in PlanTrial. [InventoryHoldLifecycle](../Tests/Fixtures/InventoryHoldLifecycle.json) checks immediate closure on an early release and a fresh, real-time hold deadline while the game is paused. It installs missing fixture files in the selected Saved directory and enables `-PlanInventory`. Either example mode rejects a saved fixture whose contents differ from the selected sample. Add `--capture` to an inventory example to require PerfSentinel evidence for the same run ID. With `--inject-door-fault`, exit 1 requires the exact expected fault and successful cleanup of all three attempts. Unexpected outcomes return 2.

1. Enable Debug and Foundation, enable `bEnabled`, and include a standalone `L_DepotTest` map in the host project's Development cook. The plugin contains no map assets. Leave this map out of the Shipping cook.
2. Run the game with `L_DepotTest -EDbgDepotExample -EDbgDoorFault`. Open F10, select **Scenarios**, check the map and temporary profile, then choose **Run**. The example implements its door and inventory in memory. A real level requires project bindings.
3. Open **Scenarios** again. The first mismatch identifies attempt 2, block 2, `Door.Open`, expected true and observed false. In the report's second attempt the same block also shows `KeyCount` at zero. Action acknowledgement preceded observation, so the report distinguishes a state mismatch from a missing response.
4. Restart without `-EDbgDoorFault`. Expect three clean attempts. The previous report remains under its own run ID.

The example installs only on the selected test map in standalone net mode. It declines to replace a configured project bridge. It is also callable through [EDbgDepotExample::Install](../Source/ExtendedDebug/Public/EDbgDepotExample.h).

## Bind a game

Use the [binding and session declarations](../Source/ExtendedDebug/Public/EDbgPlaytest.h) and [complete example implementation](../Source/ExtendedDebug/Private/EDbgDepotExample.cpp). Include `EDbgSubsystem.h` and `EDbgPlaytest.h`, and guard calls with `#if EXTENDED_DEBUG_ENABLED`. All methods and callbacks run on the game thread.

- Get the session through `GameInstance->GetSubsystem<UEDbgSubsystem>()->GetPlaytest()`, checking both pointers. Use `Session->Configure(Owner, MoveTemp(Project))` once the map and test systems are ready. Owner must remain alive. Use the game instance for actions spanning a map change.
- Set `Project.Map` to the short level name, `Profile` to an offline temporary profile and `Prepare` and `Cleanup` to callbacks returning success. Prepare receives a one-based attempt, zero-based local player, run ID and seed. Use the seed to initialize a private random stream on every attempt. Cleanup also runs after failed preparation. It must tolerate partial setup and a destroyed action owner. Return false to stop all further attempts.
- Bind action IDs and typed probes. The runner validates the entire document against this registry before preparation. Owners and map identities are checked while running. A missing probe value is reported as JSON null. Unknown IDs, type changes, paths, additional commands, malformed data and unapproved destinations fail.
- Before invoking a game action, bind its response listener. Capture the supplied acknowledgement closure **by value**. Match the issuing player, target, world, attempt and action-specific request ID at the source. Call the closure with true for a completed action or false for a rejected one. Return a function to detach the listener. Synchronous responses and late duplicate replies are handled. Never block the game thread waiting for an asynchronous event.
- The runner waits for acknowledgement, then reads the registered probes after the action returns. With `"wait": true` it checks until the values converge, at most five times per second. The original monotonic timeout covers dispatch, response and convergence, even when the world is paused. A probe returning at or after the deadline cannot turn a timeout into a pass. Expired map arrivals never invoke the project callback. Cleanup failures, invalid owners, unexpected maps and cancellation terminate the run. Mismatches, timeouts and rejections can proceed to the next clean attempt.
- For travel, register the short destination in `Project.ArrivalMaps`, put it in `arrival_map` in the action block and use `Project.OnArrival` to rebind world-specific observers. The game initiates travel to an approved cooked map. The runner requires the matching game instance's post-load callback and action acknowledgement. Use one attempt if cleanup cannot restore the starting map.
- `Project.OnFinished` gets the final result once if the owner survives. `Session->GetResult()` holds the latest status, including publication failures. Do not capture a strong reference to the session in its callbacks.

For a project using Framework, the [inventory bridge](../Tests/Integration/ExtendedInventoryTest.h) demonstrates timeouts, explicit menu isolation and travel to a second map. See [integration details](Inspection.md).

## Edit a draft

Use **Scenarios** in F10. The ID field selects a scenario or clip by name. Choose **Load** to open a saved scenario. For a new draft, enter a fresh ID and choose **New**. The draft retains the configured map and profile.

1. Enter a project action ID and choose **Append action**. Type an observation ID and its Boolean or int32 value, then **Set check**. Repeat for additional checks. **Remove check** uses the observation ID.
2. Use **Previous** and **Next** to select a block, **Move up** or **Move down** to reorder it and **Remove** to delete it. Set a deadline in milliseconds. **Wait on/off** changes a one-time check into a wait for the same conditions. **Repeats +** cycles from one to ten. For a travel block, enter an exact approved destination ID and select **Set arrival**. **Clear arrival** removes the travel expectation.
3. Choose **Validate** before **Run**. Edits are kept in memory across menu closes. To preserve a revision, put a different unused ID in the field and choose **Save copy**. Original files are never overwritten. A project can also populate `EditDraft()` in C++. Running snapshots the data and validates it again.
4. **Cancel** or `Extended.Debug.Cancel` stops a pending session. Escape cancels while the menu is closed. Closing the menu with Escape leaves an existing scenario running.

A version 1 document requires `version`, `id`, `map`, `profile`, `repeats` and `steps`. The optional `seed` is int32. A block requires `action`, `timeout_ms` and `expect`. Only `wait` and `arrival_map` are optional block fields. Each identifier contains 1–64 ASCII characters, begins with a letter, and otherwise permits letters, digits and underscores. Observation IDs may contain dot-separated segments. Spelling is case-sensitive. Limits are 16,384 code units in memory, 16 KiB on disk, 1–10 attempts, 1–32 blocks, 1–30,000 ms per block and 1–8 Boolean or int32 probes per block. See [DepotDoor.json](../Tests/Fixtures/DepotDoor.json).

## Record game actions

Set `Project.MappingId` to a revision ID, then add callbacks to `Project.Inputs`. When a gameplay input arrives, route its semantic action through the approved bridge. Do not pass text, physical keys, passwords or chat. A true return means the input was handled or intentionally suppressed during playback. Deliver the game's normal input only if this call returns false.

```cpp
#if EXTENDED_DEBUG_ENABLED
if (UEDbgSubsystem* Debug = UEDbgSubsystem::Get(this))
{
    const auto Session = Debug->GetPlaytest();
    if (Session && Session->RouteInput(TEXT("Interact"), LocalPlayerIndex, EEDbgInputPhase::Pressed))
    {
        return;
    }
}
#endif
```

Also send `Released` and any `Axis` updates in the range −1 to 1. The registered callback invokes the gameplay handler directly. It must not route the same action back into the bridge. Bump `MappingId` when action meanings change.

Choose **Player** for the target, then **Record**. Recording pauses in the debug menu, in editable text and outside game focus. Held inputs are released on pause and stop. Use **Stop** or Escape, then **Trim first** or **Trim last** to remove a sample. The remaining timestamps are rebased. Save a clip under a new ID or **Replay** on the original local player. Playback suppresses duplicate routed live input for that player and stops on loss of focus. It preserves event order, including events due in the same frame. If an input opens a text field or moves focus out of the game, remaining inputs due in that frame are discarded. A run or clip stops if a different local player takes the selected index. Physics outcomes must still be checked independently at different frame rates.

Recordings are limited to 2,048 events, five minutes of active time and 512 KiB on disk. The loader rejects duplicate keys and validates the map, profile, mapping revision, player, monotonic times, action names, phases and values before replacing an existing clip. A clip is a sequence of inputs. An assertion requires explicit observations in a scenario.

## Run without a menu

Place `DepotDoor.json` or a project scenario in the game's `Saved/ExtendedDebug/Scenarios/` folder. Enter `Extended.Debug.Run DepotDoor` or supply a fresh run ID as a second argument. For CI launch the packaged Development game directly. A shared editor process never auto-starts this command line.

```sh
python3 UnrealExtendedDebug/Scripts/run_playtest.py \
  --executable /build/Game/Binaries/Linux/Game \
  --saved /test-profile/Game/Saved \
  --map L_DepotTest --scenario DepotDoor --depot-example --timeout 120
```

The wrapper expects the **actual Saved folder** of the isolated game. With `--depot-example` it creates the sample if missing. Add `--inject-door-fault` for the failure case. Omit these two flags for a project scenario. The game receives `-EDbgScenario=DepotDoor -EDbgRunId=Run_<unique_id> -EDbgQuit`. Without `-EDbgQuit` it stays open after the run. Start the real game executable so the timeout applies to that process.

Exit 0 requires a clean process exit and a matching complete report with all attempts, cleanups, blocks and typed checks passed. Exit 1 denotes a reported mismatch, timeout or rejection. Exit 2 covers missing or stale results, startup failure, cancellation, failed cleanup or an external timeout. Keep CI job limits longer than the intended gameplay budget.

On Windows, UE 5.6 and 5.8 can return process status 0 after a graceful `RequestExitWithStatus(false, 1)`. For `--inject-door-fault` only, the runner accepts that status if the Windows report proves the exact second-attempt mismatch and every other check passes. It still returns 1 to CI. UE 5.8 standalone editor games identify their platform as `WindowsEditor`. [Recorded results](../../Tests/PluginPlans/Verification.md) include the trace counts for both door runs.

For packaged Windows inventory captures, `--dx11` selects Direct3D 11 for one process. The default keeps the project's graphics API. With UE 5.8.4 the packaged Direct3D 12 game wrote a passing result and exited with 777003 after closing its log. The runner rejected that capture. The same package passed with `--dx11`. Record the API with any comparison.

## Inspect gameplay events

An open Gameplay Event Inspector receives the local playtest run ID, attempt and block on each trace row. The context follows the game instance through travel. Attempt and block start at zero before preparation. Each attempt starts at block zero and gameplay blocks are one-based. A row records the current block at observation time. For asynchronous server work, match your own request ID before acknowledging the action.

Trace export is off by default. Use one of these controls before a run.

- In **F10 → Scenarios**, select **Save Gameplay Event Inspector trace locally**. The checkbox applies to subsequent runs of this configured profile. Reconfigure the profile or clear the box to stop saving traces.
- In C++, set `Project.bCaptureGameplayEvents = true` before calling `Configure`, or call `Session->SetGameplayTraceEnabled(true)` between runs.
- Add `--gameplay-trace` to the Python invocation above. For a direct game launch, pass `-EDbgGameplayTrace` alongside `-EDbgScenario` and `-EDbgRunId`. Scenario JSON cannot enable export.

Open `Saved/ExtendedDebug/Runs/<RunId>/gameplay-trace.json` in Gameplay Event Inspector. For the depot fault, compare `Playtest.Action` and `Playtest.ActionResult` in attempt 2, block 2. The in-memory demo contributes playtest markers. A project binding that publishes a gameplay action adds real dispatch and listener evidence between those markers. `Playtest.Finish` ends the recording with the scenario outcome. Inspect `result.json` for mismatches, expected values and observations. After the write attempt, live listeners on Foundation 1.16 or later receive one `Extended.Debug.PlaytestFinished` message for the entire run. A write failure produces `WriteError` even if the scenario passed.

The independent trace buffer keeps the latest 1,024 rows from this game instance. Export drops older rows if escaped JSON would exceed 16 MiB. The `gameplay_trace` object in the report lists the file, retained rows and dropped count. The report publishes last. Failure to write a requested trace is a write error. The Python runner checks the run association, counts and final outcome before accepting a traced run. Gameplay markers cannot evict test assertions. A separate game process has its own local capture.

Use non-sensitive actors, assets, publisher IDs and context names in traced profiles. These identifiers, visible objective text and gameplay details may be visible in the trace. Review the local files before sharing. The runner sends no trace or capture request over the network.

## Inspect tracked asset loads

Enable **Save asset trace locally** in **F10 → Scenarios** before a run. C++ profiles can set `FEDbgTestBindings::bCaptureAssetEvents` or call `SetAssetTraceEnabled(true)` after configuration. Use `--asset-trace` in the Python runner or `-EDbgAssetTrace` with the game’s scenario arguments. The option defaults to off, works independently of gameplay tracing and cannot be enabled from scenario JSON. Shipping builds exclude this feature.

The local file `Saved/ExtendedDebug/Runs/<RunId>/asset-trace.json` records tracked Foundation requests for the selected game instance. Match `session` and `requestId` to follow an operation. The run ID, attempt and step identify where the request started, even when a later step releases its lease. Use `transitionId` to connect loading groups. Process-wide synchronous loads lack an instance and are excluded. An empty `events` array is valid when a run issues no tracked requests.

The PlanTrial inventory adapter requests the engine’s default texture when you combine `--inventory-example` and `--asset-trace`. Each hold creates a `PlanInventory` request. The runner checks one `Requested`, one `Completed` with code `Ready`, then one `Released` with code `Explicit` and the same lease. It verifies the run, attempt, step, session, request and transition IDs. `InventoryHoldLifecycle` needs two distinct transitions and six rows. The other inventory examples need three rows each. The texture can already be resident, so the duration includes no guaranteed disk read.

The inventory example uses `LightweightBaseline` and `-tracetailmb=0` for `--capture`. A trace started in an already running UE 5.6 game otherwise included startup memory events whose metadata stacks the extractor could not restore. Combining `--capture` and `--asset-trace` enables Foundation’s `bEnableAssetMetrics` in that process only. Keep the matching `UnrealExtendedFoundation/Scripts` folder alongside the Debug plugin so the runner can read the local trace. The inventory check rejects dropped events, omitted items and unresolved paths.

[Analyze the capture](../../Tests/PluginPlans/analyze_inventory.py) with `--require-assets` to require both artifacts. The analyzer reads request and lease events from Foundation and checks performance metrics and transition markers in PerfSentinel. It matches the run, process, build and `captureSessionId` against the recorder. A blank recorder build ID allows a consistent Foundation launch ID. Capture bookmarks align process time with trace time before the analyzer checks that each request began during its `InventorySync` hold. In Harbor the request precedes travel.

The independent buffer keeps the newest 256 events. The 4 MiB file limit may discard additional old events. Check `asset_trace.dropped` in `result.json` and `omittedItems` within each event before inferring a missing request or asset. The runner verifies the schema, run, session and counts. Both optional trace files publish before the result. Review asset paths and owner names before sharing.

## Checks in your game

[PlanTrial](../../Tests/PluginPlans/Verification.md) verified the enabled and disabled editor profiles, the injected depot failure and the clean runs on UE 5.6.1 and 5.8.4. Repeat the following checks with your game's content and permissions.

- Compare the same depot run from the menu and CI, including cleanup. Test two local users, different frame rates and a read-only results directory.
- Disable `bAllowRemoteCheats` on public test servers. With two clients, verify that each sees only its own decisions. Test rejection, disconnection and a timeout on a server without rendering.
- In a busy scene, compare frame time and memory with Debug enabled and disabled. Fill the timeline buffer and confirm the first mismatch survives rollover.
- Exclude the sample maps, JSON fixtures and test bindings from Shipping. Check that existing Debug Blueprint nodes load and that launch flags cannot start a scenario, input listener, recording, file write or network request. The UE 5.8.4 [Shipping check](../../Tests/PluginPlans/README.md#win64-shipping-açılışı) covers the viewport and output files only.

## Evidence and privacy

The fixed subdirectories under `Saved/ExtendedDebug/` are `Scenarios`, `Recordings` and `Runs/<RunId>`. Never share a writable test root with untrusted users. Only IDs are accepted as game inputs. Foundation checks file access before reads and writes, including the temporary and final output paths. Files publish by moving a complete temporary file in the destination directory.

Each `result.json` contains the validated scenario, actual seed, player index, engine, build, platform, outcome, per-attempt checks, cleanup status and a chronological timeline. Each event includes a local sequence, game frame, milliseconds from start, network role, attempt and block. Only approved fields and typed values are copied. The ring retains the latest 2,048 events, bounds its payload below 2 MiB and counts dropped events. Each attempt records its own `first_mismatch` for an observed divergence. The top-level `first_mismatch` keeps the earliest of these even when later attempts pass. The mismatch fields and per-block checks survive ring rollover. Report size is capped at 4 MiB. No analytics history, cheat arguments, account IDs or raw input are exported. Use non-sensitive test identifiers. Review every artifact before sharing.
