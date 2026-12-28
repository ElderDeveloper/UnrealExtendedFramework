# Extracting cargo and relocating a machine

[Journey tests 3 and 5](../Source/ExtendedSQLScenarios/Private/ESGJourneyWorldTests.cpp) run in a full-feature host with Rules, Items, Loot, Director, Scenarios, Simulation and Interactions. The test code lives in the Scenarios test translation unit so the save-copy transform stays in its owning module. The individual providers still communicate through registered operations. No additional provider dependencies are required by a runtime module.

## Run the comparisons

Select `UnrealExtendedSQLGameplay.Scenarios.JourneyExtraction+UnrealExtendedSQLGameplay.Simulation.JourneyMachine` for automation. Public content needs no private inputs. For the release comparison supply the private files already used by the [loot](Loot.md), [world](#prepare-the-world-fixture) and [inventory](../Tests/Network.md) tests. The paths below illustrate the host arguments.

```powershell
"-ESGWorldFixture=$Scratch/World.json"
"-ESGLootFixture=$Scratch/Loot.json"
"-ESGInventoryFixture=$Scratch/Inventory.json"
"-ESGJourneyTrace=$Scratch/RunA"
```

Choose an absolute scratch path and a new prefix. The common [trace writer](../Source/ExtendedSQLRules/Public/ESGJourneyTrace.h) refuses to overwrite an existing file. Keep the traces, including inputs and private receipts, outside any game or plugin release. The two files end in `.3.json` and `.5.json`. Each has one public comparison and a private comparison when its catalog inputs were provided. A public-only pass reports the absent inputs.

Each sequence starts in a new managed world at the current schema version. Request times advance in ten-millisecond steps. The uninterrupted run supplies the reference. The interrupted run discards the first confirmation, closes the session, opens the same database and retries the exact issuer, request ID and input for every action, including a refusal. A replay must return the same revision, failed step, reason and output with no additional event. The interrupted run also moves to a restored database with the same world ID and a new writer epoch. A late observer reads through a resolved preview with a separate identity. Only the first committed events and receipts enter the comparison. The final event order, per-branch receipts, observer view, random outcomes and balances must agree exactly. The interruptions and the physical writer epochs differ by design.

Each receipt includes its event count. The copy and the live authority begin at the same saved event position, then advance independently. Compare `seq` within each branch and use `journey_branch` and `journey_request` to associate events with their producer. The same sequence number may appear once on each branch.

## Prepare the world fixture

Run the [catalog adapter](../Tools/world_fixture.py) from the plugin directory against the trusted SQL scripts of your project. It reads them into an isolated in-memory database. Choose a new private output path outside the project and the plugin, and make the file again after an update of the plugin.

```powershell
python -B Tools/world_fixture.py ../../../SQL/Database "$env:TEMP/World.json"
```

`UnrealExtendedSQLGameplay.Scenarios.ProjectWorld` and `UnrealExtendedSQLGameplay.Simulation.ProjectTown` read the same file. Start the isolated host with `-ESGWorldFixture=<absolute path to World.json>` and `-ESGWorldTrace=<absolute path to WorldTrace.json>`. Without a fixture both tests say that they were skipped. The town test appends `.town.json` to the trace path. After both have passed, check the two private archives together.

```powershell
python -B Tools/verify_world.py ../../../SQL/Database "$env:TEMP/WorldTrace.json"
```

## Journey 3

The public expedition recovers specimen packages. The private comparison takes a location-specific card and its quest from the world fixture. It imports the two release loot plans selected for the party counter regression, along with the loss and weighted award inputs. Both records use one shared party counter. A separate town roll cannot change that counter. A teammate's weighted award clears it. The private streams must also match the independently computed catalog results.

The reward adapter attaches one six-unit cargo lot to the winning action. A split keeps the original lot identity. A teammate recovers four units from the fallen pilot. The pilot revives and extracts with two and the teammate disconnects. A managed save uses `scenario_prepare_save` and `ScenarioSaveCopy`. The reopened abandoned copy permits two units, forfeits four, retains the original encounter record and advances no day. The live settlement first proves that a missing receiver blocks the whole transaction. It then stops the spawner, transfers the survivor to cleanup and advances one day. Both authorities account for a single charged entry. A late spectator sees the cleanup projection without the physical binding.

The original beneficiary receives the eligible cargo in an Items container on the return operation. An absent custom porter first forces rollback after the grant. A successful receipt followed by a different request number still yields only one arrival. The test compares the actual item counts of two and six on the respective branches. A separate recovery returns the disconnected teammate. The test uses a host-owned actor binding and a controlled six-unit package policy. Actual world actor spawning and project destination delivery remain adapter concerns.

## Journey 5

A public station moves a sintering machine between two platforms. The private adapter uses the inventory fixture's object ID, stock definition and item ID together with the world fixture's reciprocal support pair and hire role. These supply project identities and stack rules to a controlled production sequence.

The child's placement and the production resource share one ID and generation. Unloading the support disables use while production continues. The opening ten units and a three-unit append survive a failed flush. An absent carrier forces a second rollback after withdrawal and attempted item delivery. The host retries with the carrier available, deposits four units in an Items container and appends another two. A request with a fresh transport key reads the original four-unit business receipt after recovery. The remaining state is nine applied and two pending.

A retirement fence identifies the child. Invalid geometry evidence and a failed custody plan both leave it fenced on the old support. A successful transaction attaches it to the replacement, retires the old support and flushes the remaining two units. Unloading and rebinding the new support verifies the actual link. The observer sees the updated revision without private pose or stock. One shipment of four plus eleven retained on the machine accounts for all fifteen units.

The geometry check exercises the runtime acceptance flag with stale and refreshed evidence. It has no editor or Slate dependency. The provider failure cases exercise missing registered actions, and the observer and reconnect checks run inside native automation. The [network probes](../Tests/Network.md) cover separate guest processes.
