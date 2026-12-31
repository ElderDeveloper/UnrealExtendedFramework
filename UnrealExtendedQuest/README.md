# Saving and resuming active quests

Requires UnrealExtendedFoundation 1.8 or later in the 1.x series. For interaction, placement, ability, kill and pickup objectives, see [Routing gameplay actions](Actions.md).

A checkpoint belongs to one authority-side `UEGQuestComponent`. Use a shared save for a GameState
and a separate save keyed by player identity for each PlayerState. The game chooses the slot,
identifies the player and supplies the allowed graph assets. Keep this payload on the server.
It can contain hidden objectives and event history.

For example, a player has collected two of three items. After loading, the journal shows **2/3**.
Replaying the second event with the same publisher and sequence leaves progress unchanged.
The next event advances the objective and can grant the reward.

## Blueprint flow

1. Add an **EG Quest Save Data** variable to your save object. Enable **SaveGame** on the variable.
2. On authority, call **Extract Quest Save Data** between quest operations. Store the output only
   when the call succeeds. If a quest delegate triggers a save request, capture it on the next tick.
3. Write your save object using the game's save system. Capture facts separately with
   **Extract Facts Save Data** on the quest facts subsystem.
4. On load, restore facts, register role targets and obtain an empty quest component for the
   same owner. Use **Get Saved Quest Definition Ids** to look up and preload the graphs in your catalog.
5. Bind **On Quest Restored**, then call **Restore Quest Save Data** with the saved value and the
   loaded graph array. Break the operation result and inspect **Status** and **Diagnostic**.

| Status | Meaning |
| --- | --- |
| `Applied` | The journal has been rebuilt. `AffectedElementGuids` contains the restored run IDs. |
| `AcceptedNoChange` | The checkpoint contained no active quests. |
| `Rejected` | The component kept its previous state. Use the diagnostic to correct the input and retry. |

A missing graph returns `MissingDefinition`. An incompatible graph version returns
`IncompatibleDefinition`. A changed stage or invalid tracker state returns `IncompatibleStage`.
`HostNotEmpty` also applies when the component retains completed runs. Load into a fresh host.
A restore requested inside another quest operation returns `TransactionInProgress`.

## C++ integration

Include `UnrealExtendedQuest/EGQuestComponent.h`. Declare this field on your save object.

```cpp
UPROPERTY(SaveGame)
FEGQuestSaveData ActiveQuests;
```

Capture and restore happen at different points in the game's lifecycle.

```cpp
bool CaptureQuests(const UEGQuestComponent& Host, FEGQuestSaveData& OutSave)
{
    return Host.ExtractQuestSaveData(OutSave);
}

FEGQuestOperationResult ResumeQuests(UEGQuestComponent& FreshHost,
    const FEGQuestSaveData& Saved, const TArray<UEGQuestGraph*>& LoadedGraphs)
{
    return FreshHost.RestoreQuestSaveData(Saved, LoadedGraphs);
}
```

With [UnrealExtendedSave](../UnrealExtendedSave/), store the field in a save object, or on a saveable
owner with a stable ID. Either one keeps the whole value. Capture it in the before-save callback. After load, wait for the graphs and
role targets to be ready before restoring. Quest itself performs no disk I/O. The default Unreal
SaveGame archive serializes the whole value. Custom archives that filter nested properties by
`ArIsSaveGame` must also serialize the complete run records and track data.

## What survives loading

- The active run ID, revision, tracked selection, role handles, per-run count overrides and
  publisher cursors survive. Continue each publisher's monotonic sequence after load.
- Main and sentinel tracks retain their stages, visited nodes, objective history, resolved rows,
  counts, milestones, sequence position, distinct keys and partially satisfied composite trackers.
- Timers retain their remaining duration. Three seconds left at capture means three seconds left
  after loading, even if the new world uses a different clock. Time offline is paused.
- Authority rebuilds the journal using the current visibility settings and recreates evaluators
  and run actors. It skips start callbacks, entry events and activation directives. Rebind
  game-owned state in `OnQuestRestored`. Custom trackers receive `EEGQuestActivationReason::Restored`.
  Objectives without trackers can implement `OnRestored`. Clients see the usual replicated run arrival.
- The game saves completed quest history, custom actor fields, external effects and any custom
  tracker state outside the run record separately.

Restore matches graph GUID and definition ID, then checks the active stages and objective layout
before installing any run. Increase **Checkpoint Version** on a graph when changing the meaning
of progress, such as reordering children inside a composite or replacing an event tag. The game
must migrate old saves or provide a recovery path for rejected versions.

## Automation

Run the following in an editor build of a project with Extended Quest enabled. The tests build
their own transient quest graphs.

```sh
UnrealEditor-Cmd YourProject.uproject -ExecCmds="Automation RunTests QuestPlugin.Save" -unattended -nop4 -NullRHI -TestExit="Automation Test Queue Empty"
```

## Importing quest JSON safely

When JSON text sync is enabled, `ImportFromFile()` reads the sidecar into a temporary graph.
It returns `false` if the file is missing, malformed or contains invalid nodes, duplicate node
identifiers or out-of-range links. The existing quest and its index survive a failed read.
Correct the file and call `InitialSyncWithTextFile()` again. Only a successful initial sync
is cached. Run `QuestPlugin.IO.AtomicGraphImport` and `QuestPlugin.IO.RejectMalformedEdge`
in a Development Editor to check rejection and retry.
