# Unreal Extended Debug

Debug tools for **packaged Development builds** and the editor.

- Run approved scenarios from F10 or CI and review per-attempt evidence.
- Record, trim and replay project-defined game actions for one local player.
- Inspect selected actors, save summaries, network decisions and visual comparisons.
- Run local or server cheats and view watches, service status, messages and analytics.

Shipping builds compile all of it out (`EXTENDED_DEBUG_ENABLED` is 0). The module and its
Blueprint nodes still exist there, but they do nothing, so Blueprints that call them keep loading.

Depends only on **Unreal Extended Foundation**.

## Setup

Enable **Unreal Extended Debug**. That's all; the defaults are in **Project Settings → Extended
Framework → Extended Debug**:

| Setting | Default | |
|:--|:--|:--|
| `bEnabled` | on | Turns the tools off without removing the plugin, e.g. for a press build. |
| `MenuKey` | F10 | Opens and closes the menu. |
| `bGamepadChord` | on | Clicking both thumbsticks opens the menu (consoles, Steam Deck). |
| `bAllowRemoteCheats` | on | Clients may run server cheats on a development server. |
| `bShowWatches`, `WatchTimeoutSeconds` | on, 10 s | Draws the watch overlay; stale watches disappear. |

## Cheats

```cpp
// From a module's StartupModule: every game instance gets it.
FEDbgCheatInfo Info;
Info.Name = TEXT("GiveGold");
Info.Help = TEXT("Adds gold to the player");
Info.Category = TEXT("Economy");
Info.ArgumentHint = TEXT("<amount>");
Info.bRunOnServer = true;
UEDbgSubsystem::RegisterGlobalCheat(Info, [](const FEDbgCheatContext& Context)
{
    // Context.Player, Context.World, Context.GetInt(0, 100) ...
});
```

In Blueprint, call **Register Cheat** with a custom event, for example from the game mode's
BeginPlay. The cheat goes away when the object that owns the event is destroyed.

- Run cheats from the console with `Extended.Cheat GiveGold 500`; `Extended.Cheat.List` lists them.
- They also appear in the menu, grouped by category, with an argument box.
- **Run On Server** cheats travel from a client to the server through `UEDbgCheatComponent`. The
  plugin adds that component to every player controller when the player logs in. Register these
  cheats on the server too.
- By default each execution records one `debug_cheat` analytics event. On Foundation 1.16 or later,
  forwarding `Extended.Debug.CheatExecuted` or a parent channel gives Analytics ownership of that
  event and suppresses the compatibility event.

**Built in** (category Extended):

| Cheat | Argument | What it does |
|:--|:--|:--|
| `TimeDilation` | scale | Sets global time dilation; runs on the server. |
| `ShowStatus` | none | Writes `Extended.Status` to the log. |
| `UnlockAchievement` | id | Unlocks an achievement through the platform layer, by the game's id. |
| `AnalyticsConsent` | Granted, Denied or Unknown | Sets analytics consent. |
| `ToggleWatches` | none | Shows or hides the watch overlay. |

### Development notifications

With Foundation 1.16 or later, use **Listen For Message** with the types in
[EDbgMessages.h](Source/ExtendedDebug/Public/EDbgMessages.h). Each notification stays in the
game instance that performed the work. A client requesting a server command does not emit a second copy.

| Channel | Payload | Published when |
|---|---|---|
| `Extended.Debug.CheatExecuted` | `FEDbgCheatExecuted` | The command handler returns. The only field is the server-command flag. A downstream request can still fail. |
| `Extended.Debug.PlaytestFinished` | `FEDbgPlaytestFinished` | The final report write succeeds or fails. The payload contains the outcome, attempt count, failed attempts and write status. |

These payloads exclude command names and arguments, scenario identifiers, report paths, mismatches and
player references. Use local playtest bindings for full reports. Observe command results without calling
back into the command executor during delivery. Shutdown drops pending game notifications.

## Debug menu

Open it with F10, both thumbsticks or `Extended.Debug.Menu`. Use **Player** to cycle local players.

- **Cheats**
- **Status**: every Extended service, refreshed live.
- **Messages**: the latest message bus traffic.
- **Analytics** shows consent and recent event names with attribute counts.
- **Watches**
- **Scenarios** for running a scenario, editing a draft and recording inputs.
- **Inspect** for [read-only diagnostics and visual checks](Docs/Inspection.md).

The single-player menu shows a cursor and routes input to the game and UI. In split screen
the selected Slate user gets focus and the other players keep their viewport input mode.
Close with Escape, the gamepad's B button, or Close. Both thumbstick presses must come from
the same Slate user. PIE routes shortcuts to the focused game viewport or menu.

## Watches

```cpp
EDBG_WATCH(this, TEXT("Speed"), TEXT("%.0f cm/s"), GetVelocity().Size());   // nothing in Shipping
```

In Blueprint, use **Set Debug Watch** (key, value) and **Clear Debug Watch**. Watches are drawn
at the top right. Call them every frame for live values; a watch nobody updates disappears after
`WatchTimeoutSeconds`. `Extended.Debug.Watches 0/1` hides or shows the overlay.

## Run the depot example

Use an isolated Development game with a cooked standalone map named `L_DepotTest`.
The host project supplies the map. Launch with `L_DepotTest -EDbgDepotExample`, then
open **F10 → Scenarios → Run**. The [example](Source/ExtendedDebug/Private/EDbgDepotExample.cpp)
uses in-memory test state. It leaves player saves and game actors untouched.
Add `-EDbgDoorFault` to reproduce a consumed key and closed door on attempt two.
Reopen Scenarios to see the outcome and timeline. Each run publishes
`Saved/ExtendedDebug/Runs/<RunId>/result.json`.

For an optional local trace, select **Save Gameplay Event Inspector trace locally**
in **F10 → Scenarios** before running. Reopen the panel to check row counts and
load `gameplay-trace.json` from the same run folder in the editor's Gameplay Event
Inspector. [Trace controls and limits](Docs/Playtests.md#inspect-gameplay-events)
also apply to the `--gameplay-trace` runner flag.

Select **Save asset trace locally** or add `--asset-trace` to capture tracked Foundation
loads during a run. The [asset trace](Docs/Playtests.md#inspect-tracked-asset-loads)
works independently of gameplay tracing and records requests, steps and transitions
in `asset-trace.json`.

The [playtest guide](Docs/Playtests.md) covers game bindings, the editor, action recording,
command-line execution, the CI verifier and [checks in your game](Docs/Playtests.md#checks-in-your-game).

## Validate a scenario

Call `EDbgScenario::Validate` on the game thread with the contents of a scenario and the
identifiers your project accepts. This example matches [DepotDoor.json](Tests/Fixtures/DepotDoor.json).

```cpp
#include "EDbgScenario.h"

#if EXTENDED_DEBUG_ENABLED
bool CheckDepotScenario(const FString& JsonText, FString& Error)
{
    FEDbgScenarioPolicy Policy;
    Policy.Map = TEXT("L_DepotTest");
    Policy.Profile = TEXT("DepotTemporary");
    Policy.Actions = { TEXT("ResetDepot"), TEXT("Interact") };
    Policy.Observations.Add(TEXT("Door.Open"), EEDbgObservationType::Boolean);
    Policy.Observations.Add(TEXT("KeyCount"), EEDbgObservationType::Int32);
    return EDbgScenario::Validate(JsonText, Policy, Error);
}
#endif
```

Version 1 accepts up to 16,384 TCHARs, 1–10 repeats and 1–32 steps. Each step has a project
action, a timeout of 1–30,000 ms and 1–8 typed expectations. The optional seed is an int32.
Use short identifiers starting with a letter and containing ASCII letters, digits or underscores
(64 characters maximum). Dotted segments are allowed for observations. Built-in cheats are reserved.
Set `wait` to `true` to poll checks after acknowledgement. Use `arrival_map` only
for a destination in `Policy.ArrivalMaps`.
Validation returns the first error and performs no file access, gameplay actions or replay.
It returns false when Debug is disabled. Shipping excludes this API.

## Tests

Run `Automation RunTests UnrealExtendedDebug` in an editor with `bEnabled=true`. The offline
tests cover cheats, watch expiry, shortcut focus, scenario validation, runner outcomes,
action recording, inspection and the disabled profile.
The enabled tests fail if their subsystem is missing. In a deliberately disabled profile run
only `Automation RunTests UnrealExtendedDebug.Disabled`. This test temporarily disables the
tools for its own game instance and restores the previous setting.
From the repository root, run `python3 -B -m unittest discover -s UnrealExtendedDebug/Scripts -v`
for the standalone CI verifier tests.

## Conventions

This plugin follows the repository's [ARCHITECTURE.md](../ARCHITECTURE.md).
