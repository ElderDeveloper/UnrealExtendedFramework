# Gameplay Event Inspector

Open **Extended Framework → Foundation → Gameplay Event Inspector** before PIE. If a quest
advanced but the reward is missing, follow the interaction through the SQL decision, inventory
events, local save and cloud result.

Foundation 1.8 provides the tab and runtime API. Gameplay, GAS, Quest, SQL Gameplay, Save and Debug
can each contribute observations independently. PerfSentinel can open an analyzed performance report.
Rebuild the editor after updating modules. Your game chooses when to submit a reward and save.
Opening the inspector never triggers a payout, retry or upload.

## Follow a chest interaction

1. Follow the [Quest action setup](../../UnrealExtendedQuest/Actions.md). Use an interaction
   with ID `Interaction.OpenChest` and a private Event Count objective for `Quest.Event.ChestOpened`.
   Register both project tags. Route `Extended.Action.InteractionCompleted` with that source tag
   to the objective on the acting player's PlayerState.
2. Open the routes asset. Under **Gameplay Event Inspector · Route Preview**, select the action and
   source. A wildcard above the specific row would win. Correct the asset order if necessary.
   The preview runs the same first-match predicate as the server. It cannot predict actor identity,
   authority, loaded quests or tracker state.
3. Open the inspector before PIE. Start the quest, complete the interaction on the server and
   search for `OpenChest`. Select a chain to stop following the newest event.
4. Inspect the timeline in delivery order. **Open asset** opens a saved routes asset or quest graph.
   **Blueprint** opens the producing class asset when available. **C++ class** asks the configured
   source editor for the nearest loaded native class. These links are class-level, not call stacks.
   Transient assets, missing modules or a different project can make links unavailable.

5. Submit a SQL Gameplay plan in the action listener or a Quest post-commit callback. Start
   `SaveSlot` in the SQL reply on a successful new award. An explicit upload from the save
   callback or an automatic upload started by Save follows the action. Each operation has a
   distinct `op:` number and a local elapsed time in milliseconds, including time spent queued.
6. Use the stage filter to find `SQL.Reward` or `Cloud.`. Search `op:42` to isolate the
   chain containing that operation. Keep the full chain visible to compare outcomes.

| Observation | Meaning |
|---|---|
| Interaction, GAS or placement rejection / skip | The observed attempt did not emit a confirmed action. Check cancellation, prediction, failure tags or authority. |
| Action | Check the action tag, amount, player scope and publisher class. Invalid publications stop here. |
| Quest.Route | Each listening host selects the first exact match. Check the winning row, shadowed matches, audience and player identity. |
| Quest.Queue | Re-entrant inputs wait for the current transaction. Their later decisions retain the original dispatch ID. |
| Quest.Run | Check run GUID and revision. Duplicate requires a real publisher cursor comparison. A cursor advance alone need not change the objective. |
| Quest.Objective | Compare old and new counts, sequence position, distinct keys or outcome before a stage transition removes the row. |
| Quest.Result | The notification's result on one host. Other hosts can reach different conclusions. |
| Bus | Number of listeners called. A queued operation can settle after delivery. A listener can decline the action. |
| Quest.Replication | Client journal add, change or removal. Click **Find quest run** to compare revisions across captured peers. Replication may combine updates. |
| SQL.Request / SQL.Result | Inspect preview, commit, rejection, revision and failed step. A stored decision is marked Duplicate. A replay can repeat a prior rejection. Disclosure denial hides the receipt details. |
| SQL.Reward / SQL.Inventory | Counts of named event types in a fresh commit. A grant can emit several events. Never sum event counts as item quantities. Check the authoritative inventory for the balance. |
| Save.Request / Save.Queued / Save.Local / Save.Result | Distinguish queueing, actual slot and index writes, and the result returned to the caller. A local success can precede a failed upload. |
| Cloud.Request / Cloud.Compare / Cloud.Result | Follow upload, download, deletion, conflict or no change. A later periodic retry can start a new chain. Steam passes have their own request and result. |

**Awaiting result** means a captured request has no matching result in the buffer. Check whether
the recording ended early or dropped events. **Downstream rejection** flags an SQL, Save or Cloud
failure even when Quest advanced. Check the timeline for a later retry. A delayed callback brings
its chain back to the end of the live feed.

Only one observation is highlighted on a chain. Changed progress takes priority over a rejection on
another host. Outcome filters include chains with **any** matching step. Search terms are combined
across all steps in a chain. Filter by network mode and use the PIE world name to distinguish clients.
A direct Quest event has its own ID. An action ID is local to the emitting process and is never an RPC
or an acknowledgement. Independent unsequenced actions cannot be identified as retries. Use
[stable publisher IDs and sequences](../../UnrealExtendedQuest/Actions.md#report-kills-and-pickups-from-game-code)
when a producer has those semantics.

## Trace any channel in Foundation 1.16

Use `channel:Extended.Platform.Lobby` for a channel subtree. Narrow a result with
`owner:ExtendedFoundation`, `publisher:EFPlatformSubsystem`, `type:EFScoreSubmittedMessage`,
`world:`, `instance:`, `player:Local.0` or `player:Remote`. Use `scope:Game`, `scope:Editor`
or `scope:Process` to separate game deliveries from local tool diagnostics. An editor
or process observation has no PIE owner. It cannot trigger a game listener.

A `Bus` rejection has no delivery. The log explains the first one of each channel and reason in a
game, and the inspector lists them all. A skipped delivery with `NoListeners` is a successful
publication. Look for a separate `Changed` observation to establish a gameplay effect.
`chain:` groups related work. `publication:` selects a message within the owning instance.
Publication numbers are allocated before callbacks so a nested result may appear first.
Trace v1 supports optional `originVersion=1` metadata, including the parent publication and
delivery count. Older v1 rows still open. Import only replaces the view after validation.

## Inspect a recorded session

With Debug enabled, opt in before running via **F10 → Scenarios → Save Gameplay Event Inspector trace locally**
or add `--gameplay-trace` to the [playtest runner](../../UnrealExtendedDebug/Docs/Playtests.md).
Use **Open trace** on `Saved/ExtendedDebug/Runs/<RunId>/gameplay-trace.json`.
Click **Find step** on a Playtest row to show every captured action with the same run ID, attempt
and step. Search `step:1.3` for attempt 1, step 3, or add `playtest:Run_01` for a case-sensitive
run match. Deferred work keeps the step where it started. Look up expected and observed values in the
neighboring `result.json`. In-process PIE peers appear live. A separate game process needs its own
capture. There is no remote control or automatic upload.

When PerfSentinel is enabled, click **PerfSentinel** on a row with a run ID. The report viewer
searches its local catalog for one exact match, then verifies the analysis generation and run ID.
If the catalog is incomplete or several reports match, select the session manually. Analyze the
performance trace first. Gameplay event times alone cannot identify the cause of a frame hitch.

**Pause** unsubscribes from live events. **Open trace** preserves the live buffer and suspends capture.
**Return to live** resumes it. **Clear** resets live history. **Copy chain** copies the selected timeline.
**Export** saves the entire retained buffer regardless of filters. Review visible objective text, actor names, project tags,
object paths and playtest identifiers before sharing. Use a non-sensitive test profile.

The tab retains the latest 4,096 steps. A Debug playtest retains 1,024 and may drop older steps to
fit the 16 MiB limit. Check the dropped count before drawing conclusions from a missing step.
A version 1 JSON recording contains `version`, `dropped` and chronological `events`. IDs are decimal
strings to preserve 64-bit precision. Timed entries add `operation` (a decimal string) and
`elapsedMs` (a nonnegative number) together. Older version 1 recordings remain readable.
SQL and Save summaries omit account IDs, request keys, slot names and payloads. Failed imports preserve the current view. The UI only resolves
project assets or loaded native classes when a link is clicked.

## Custom producers and checks

Call `Action.PublishFrom(this)` on the game thread to attach the producing class. Existing
`Publish()` and Blueprint **Publish Gameplay Action** calls use the instigator as a fallback.
Generic broadcasts of the typed gameplay channel are traced too. Register observers with
`EFGameplayTrace::OnRecord()` under `#if !UE_BUILD_SHIPPING`. Check the game instance,
retain value snapshots only and unsubscribe on teardown. Do not issue gameplay commands from
observers. Capturing does not change authority checks, save formats or replication.

For custom asynchronous work, capture the local owner before scheduling and copy the continuation
into the completion callback. Restore it on the game thread around work such as a save.

```cpp
#if !UE_BUILD_SHIPPING
const auto Origin = EFGameplayTrace::Capture(this);
auto OnFinished = [Origin]()
{
    EFGameplayTrace::FScope Scope(Origin);
    Origin.Emit(TEXT("Project.Finished"), EEFTraceOutcome::Info, TEXT("Finished"));
};
#endif
```

Use `Messages/EFGameplayTrace.h`. For a native `ESG::Submit` outside an action, set
`Request.TraceContext` under the same build guard. A continuation stores a weak game reference.
Never use a trace ID as a durable request key. Keep the same gameplay request key across retries
and verify stored receipts when recovering after a restart.

Run the [isolated Win64 chest trial](../../Tests/PluginPlans/README.md#sandık-denemesi) to
exercise two competing claims and inspect `Saved/ChestTrial.json`. The trial reopens the database
before and after the award in one process. Use PIE for replication and separate processes for
shutdown and startup testing.

Run the following groups in a Development Editor with the corresponding plugins enabled.

```text
Automation RunTests ExtendedFoundation.Messages+ExtendedFoundation.GameplayTrace+UnrealExtendedDebug.GameplayTrace+QuestPlugin.Actions.Trace+QuestPlugin.Editor.ActionRoutes+UnrealExtendedSQLGameplay.Rules.Inspector+UnrealExtendedSave.GameplayTrace
```

Run `UnrealExtendedFoundation.Editor.Menu` in a live Level Editor. For a manual multiplayer check,
use two PIE clients and one server. Complete one player's private objective, verify the other player's
count stays unchanged, then compare the client receipt with the server's run GUID. Cancel a second
interaction and verify no completion is published. Retry a sequenced action and check that only
the original changes the count. In a Shipping build the trace observers and Debug recorder are absent.
