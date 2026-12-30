# Gameplay Event Inspector

Use **Extended Framework → Foundation → Gameplay Event Inspector** to answer two questions.
Did the authority publish an action? Which listeners changed game state?

Foundation 1.7 provides the tab and runtime API. Gameplay, GAS, Quest and Debug add their own
observations when enabled. The inspector works without those plugins. Update Foundation alongside
any of their current versions. Rebuild the editor after changing modules.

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

| Observation | Meaning |
|---|---|
| Interaction, GAS or placement rejection / skip | The observed attempt did not emit a confirmed action. Check cancellation, prediction, failure tags or authority. |
| Action | Check instigator, target, source tags, amount and publisher. Invalid publications stop here. |
| Quest.Route | Each listening host selects the first exact match. Check the winning row, shadowed matches, audience and player identity. |
| Quest.Queue | Re-entrant inputs wait for the current transaction. Their later decisions retain the original dispatch ID. |
| Quest.Run | Check run GUID and revision. Duplicate requires a real publisher cursor comparison. A cursor advance alone need not change the objective. |
| Quest.Objective | Compare old and new counts, sequence position, distinct keys or outcome before a stage transition removes the row. |
| Quest.Result | The notification's result on one host. Other hosts can reach different conclusions. |
| Bus | Number of listeners called. A queued operation can settle after delivery. A listener can decline the action. |
| Quest.Replication | Client journal add, change or removal. Click **Find quest run** to compare revisions across captured peers. Replication may combine updates. |

Only one observation is highlighted on a chain. Changed progress takes priority over a rejection on
another host. Outcome filters include chains with **any** matching step. Search terms are combined
across all steps in a chain. Filter by network mode and use the PIE world name to distinguish clients.
A direct Quest event has its own ID. An action ID is local to the emitting process and is never an RPC
or an acknowledgement. Independent unsequenced actions cannot be identified as retries. Use
[stable publisher IDs and sequences](../../UnrealExtendedQuest/Actions.md#report-kills-and-pickups-from-game-code)
when a producer has those semantics.

## Inspect a recorded session

With Debug enabled, opt in before running via **F10 → Scenarios → Save Gameplay Event Inspector trace locally**
or add `--gameplay-trace` to the [playtest runner](../../UnrealExtendedDebug/Docs/Playtests.md).
Use **Open trace** on `Saved/ExtendedDebug/Runs/<RunId>/gameplay-trace.json`.
Run ID, attempt and step appear on captured events. Look up expected and observed values in the
neighboring `result.json`. In-process PIE peers appear live. A separate game process needs its own
capture. There is no remote control or automatic upload.

**Pause** unsubscribes from live events. **Open trace** preserves the live buffer and suspends capture.
**Return to live** resumes it. **Clear** resets live history. **Copy chain** copies the selected timeline.
**Export** saves the entire retained buffer regardless of filters. Review visible objective text, actor names, project tags,
object paths and playtest identifiers before sharing. Use a non-sensitive test profile.

The tab retains the latest 4,096 steps. A Debug playtest retains 1,024 and may drop older steps to
fit the 16 MiB limit. Check the dropped count before drawing conclusions from a missing step.
A version 1 JSON recording contains `version`, `dropped` and chronological `events`. IDs are decimal
strings to preserve 64-bit precision. Failed imports preserve the current view. The UI only resolves
project assets or loaded native classes when a link is clicked.

## Custom producers and checks

Call `Action.PublishFrom(this)` on the game thread to attach the producing class. Existing
`Publish()` and Blueprint **Publish Gameplay Action** calls use the instigator as a fallback.
Generic broadcasts of the typed gameplay channel are traced too. Register observers with
`EFGameplayTrace::OnRecord()` under `#if !UE_BUILD_SHIPPING`. Check the game instance,
retain value snapshots only and unsubscribe on teardown. Do not issue gameplay commands from
observers. Capturing does not change authority checks, save formats or replication.

Run the following groups in a Development Editor with the corresponding plugins enabled.

```text
Automation RunTests ExtendedFoundation.GameplayTrace+UnrealExtendedDebug.GameplayTrace+QuestPlugin.Actions.Trace+QuestPlugin.Editor.ActionRoutes
```

Run `UnrealExtendedFoundation.Editor.Menu` in a live Level Editor. For a manual multiplayer check,
use two PIE clients and one server. Complete one player's private objective, verify the other player's
count stays unchanged, then compare the client receipt with the server's run GUID. Cancel a second
interaction and verify no completion is published. Retry a sequenced action and check that only
the original changes the count. In a Shipping build the trace observers and Debug recorder are absent.
