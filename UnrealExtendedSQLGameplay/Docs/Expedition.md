# Expedition · survey a mineral vein

Run `UnrealExtendedSQLGameplay.Expedition.Survey` in an isolated host with every runtime feature available. The [automation test](../Source/ExtendedSQLRules/Private/ESGExpeditionTests.cpp) creates a temporary durable SQLite world, uses `ESG::Submit` throughout and closes it twice. The test owns its world and deletes it on exit. No assets, project content or game saves are needed.

The example uses one authenticated surveyor called `ada` in scope `expedition`. The host supplies all definitions, identities, permissions, clock values and validated world facts. Seed 42 selects a guaranteed medal with five gold. Times below are host world milliseconds.

| Time | Request | What the test expects |
| --- | --- | --- |
| 0 | `camp` | Rules records one energy. The scenario has one ready participant. Attributes gives Ada ten focus. Items puts a ration in her only slot. The objective waits for a completed mining action. |
| 100 | `depart` | Continuing the briefing starts the scenario and temporarily doubles focus. Ada claims a drill at the vein. |
| 199 | `early` | The interaction refuses an incomplete hold. |
| 200 | `drill` | With focus at twenty and the scenario active, the interaction reserves a director permit. Dynamic Actions spends the energy and appends three samples to the simulation tray. The permit returns in this commit. |
| 201 | `advance` | The quest consumes the committed `dynamic_completed` event and freezes Ada’s claim. |
| 202 | `full` | Loot attempts to give five gold and a badge. A full pack rejects the entire claim. No event escapes. Close and reopen the world. |
| 203 | `eat` | The balance must still be zero gold and zero energy. Consuming the ration frees the only slot. |
| 204–206 | `award` | Claim with a new key. Reopen the database before repeating the successful request. The repeated key returns its receipt without new events. Another claim key is refused. |
| 2100 | `finish` | Verify one badge and five gold, expire the focus effect, transfer the three samples to the lab and register the permanent mineral discovery while settling the scenario. Focus returns to ten. |

The same request key preserves the original terminal answer, including a refusal. A player choosing to retry after changing the inventory creates a new request. A network retry of the successful request keeps its old key.

The automation test and the [isolated game probe](../Tests/ESGCheck.cpp) share [the same plans and checks](../Source/ExtendedSQLRules/Private/ESGExpeditionSurvey.h). With all thirteen providers enabled, `-ESGCheck` runs the survey through the staged catalog in a managed world, including the two reopens. A successful report includes `"expedition":true` and `"expedition_reopens":2`. A failure records the stage and the first failed check. Smaller module selections run the purchase and upgrade tests only.

The survey has one participant and no rendering. The [network driver](../Tests/Network.md) checks multiplayer intents and chest access separately. Multiplayer Expedition, independent machines and a prolonged soak still need their own runs.

## Two seats in a packaged game

Prepare the default full host and package a Development build with the Entry map. Run this from the plugin directory. Use the inner game executable in `Windows/ESQLProbe/Binaries/Win64` and a fresh result path.

```powershell
python -B Tests/ESGNetProbe.py $Game $Project "$Results/Coop" --expedition --mode listen --iris 0 --packaged
```

The remote guest signals readiness for the guide seat. The authority binds the two test identities, confirms the roster and runs the shared survey. Both participants must extract. Only the crew count, delivered sample count and discovery flag cross back to the guide. Its acknowledgement ends the run. A separate SQLite reader checks both owners, consent at roster revision 3, roster revision 5 after extraction, the full-pack refusal, the single payout and the permanent discovery. This controller uses loopback test identities. Project authentication and a multi-machine soak need separate evidence.
