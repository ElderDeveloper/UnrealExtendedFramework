# Five release journeys

The [native evidence](../Tests/JourneyEvidence.json) records five end-to-end comparisons. Each uses a public example and an adapter built from private catalog rows. Both versions run uninterrupted and with recovery. Every paired history has matching ordered events, receipts and final state. Late observers and missing providers are exercised in the host. The [network tests](../Tests/Network.md) separately exercise process boundaries.

| Case | Receipts in each history | Events in public / private | Invariant |
| --- | ---: | ---: | --- |
| [Research and Lodestar](Journeys12.md) | 27 | 14 / 18 | One route payment and one round, three valid targets, no hit on a reused generation |
| [Workshop and Rune Bench](Journeys12.md) | 24 | 41 / 41 | Original materials, gold and one bound protection after a full return tray. Moving the target forfeits the attempt before the roll |
| [Extraction and stampede](Journeys35.md) | 37 | 22 / 22 | Six units live, two in the abandoned copy, one survivor handoff |
| [Shop and dispatch](Journeys4.md) | 35 | 35 / 35 | One qualifying sale, debt of seven after payroll, three vouchers, the next claim still open |
| [Machine relocation](Journeys35.md) | 31 | 9 / 9 | A single four-unit shipment and eleven retained on the same machine after support replacement |

## Reproduce the native comparisons

Use a full-feature [prepared host](../README.md) and fresh private paths outside the checkout. From this plugin directory, point `$SqlDatabase` at a trusted source catalog, `$PlanHtml` at the planning document and `$Scratch` at an empty absolute directory. The converters evaluate the source scripts in isolated databases. They require no game save. Use Python 3.13.

```powershell
python -B Tools/verify_journeys.py $Scratch --catalog $SqlDatabase --prepare $PlanHtml
```

Set `$Editor` to UnrealEditor-Cmd.exe and `$Project` to the prepared ESQLProbe.uproject. Use a different prefix for every run. The trace writer refuses to replace an existing file.

```powershell
$cases = 'UnrealExtendedSQLGameplay.Journeys+UnrealExtendedSQLGameplay.Rules.JourneySettlement+UnrealExtendedSQLGameplay.Scenarios.JourneyExtraction+UnrealExtendedSQLGameplay.Simulation.JourneyMachine'
$arguments = @(
    $Project, '-unattended', '-nop4', '-nosound', '-nullrhi', '-NoSteam',
    "-ExecCmds=Automation RunTests $cases;Quit", '-TestExit=Automation Test Queue Empty',
    "-ReportExportPath=$Scratch/Report", "-ESGJourneyTrace=$Scratch/Journey",
    "-ESGProgressionFixture=$Scratch/Atlas.json", "-ESGActionFixture=$Scratch/Actions.json",
    "-ESGWorkshopFixture=$Scratch/Workshop.json", "-ESGNarrativeFixture=$Scratch/Narrative.json",
    "-ESGLootFixture=$Scratch/Loot.json", "-ESGWorldFixture=$Scratch/World.json",
    "-ESGInventoryFixture=$Scratch/Inventory.json"
)
& $Editor @arguments
if ($LASTEXITCODE) { throw "Journey automation failed" }
python -B Tools/verify_journeys.py $Scratch --report Report/index.json --paired Journey --reference Tests/JourneyEvidence.json
```

The [verifier](../Tools/verify_journeys.py) checks each named Unreal test and the CRC of its trace. It rejects duplicate JSON keys, skipped variants, differing histories, missing input or observation evidence, mismatched receipt-to-event counts and violated business invariants. When comparing a deliberate catalog change, omit `--reference` to inspect the new results before accepting a new baseline. The reference binds the complete control and recovered records by separate SHA-256 digests. The ordered timeline contains one row per receipt, with logical milliseconds, zero-based ledger and issuer ordinals, revision, acceptance and ordered event names. Ordinals are local to one history. A save branch or a different authority can have its own revision sequence. Raw request bodies, identities, outputs and private catalog rows stay outside the repository.

Runtime acceptance here covers the named sequences in native hosts. The project inputs are selected definitions with controlled host policies. The cases do not launch live game maps, establish remote platform identity, perform editor geometry checks or qualify independent devices. The `release_ready` field remains false until the separate release requirements are met.

## Earlier component evidence

The steps below reproduce the earlier component-only comparison. They can still diagnose failures in individual providers or a guest process. The original network evidence, by itself, leaves the continuity gaps described below. The native pairs above exercise the connected histories.

Use a private scratch root outside the checkout. Preserve the original reports, traces, host databases and guest directories together. Run commands from the plugin directory with Python 3.13. Use a trusted SQL catalog. The verifier evaluates authored SQL in memory and opens the existing gameplay databases read-only.

1. Prepare an isolated full-feature host. Run the gameplay automation suite with the private [progression](Progression.md), [action](ActionCompatibility.md), [loot](Loot.md), [dialogue](Dialogue.md), [quest](Quests.md) and [world](Scenarios.md) fixtures. Include `-ESGQuestSweep` and `-ESGWorldTrace=<absolute scratch path>/WorldTrace.json`. The town replay adds `.town.json` to that filename. Preserve the UE export as `LabAll6/index.json` under the scratch root or override the report path below.
2. Run these independent loopback cases. Each driver requires a new directory. The packaged command takes the prepared Win64 Development game executable. The other commands use the engine executable and the same test project. Each transport uses 5% simulated loss and 60 ms lag.

```powershell
python -B Tests/ESGNetProbe.py $Game $Project "$Scratch/CoopPackaged" --expedition --packaged --mode listen --iris 0
python -B Tests/ESGNetProbe.py $Editor $Project "$Scratch/Netlisten0Travel" --actions --mode listen --iris 0
python -B Tests/ESGNarrativeProbe.py $Editor $Project "$Scratch/Narrativelisten1B" --mode listen --iris 1
python -B Tests/ESGInventoryProbe.py $Editor $Project "$Scratch/Inventorylisten0B" --mode listen --iris 0
python -B Tests/ESGInventoryProbe.py $Editor $Project "$Scratch/Inventorydedicated1B" --mode dedicated --iris 1 --private $SqlDatabase
python -B Tests/ESGWorldProbe.py $Editor $Project "$Scratch/Worldlisten0Latest" --mode listen --iris 0 --travel --fps 60
```

3. Write a new local summary. Omit `--out` to print JSON to standard output. Relative input names resolve under the scratch root. Use `--report`, `--trace`, `--survey`, `--actions`, `--narrative`, `--public-inventory`, `--private-inventory` or `--world` for other names.

```powershell
python -B Tools/verify_journeys.py $Scratch --catalog $SqlDatabase --report LabAll6/index.json --out "$Scratch/Journeys.json"
```

The checker rejects missing or duplicate test paths, skipped required cases, failed runs, absent or conflicting fixture markers, wrong transport settings, missing files and mismatched receipts, event sequences or balances. The 44 required automation paths are listed per case in the result. A test path contributes the assertions in that test. A passing automation entry alone cannot establish a network sequence. For full source inventory checks also run [verify_automation.py](../Tools/verify_automation.py) against the corresponding source revision.

Only known event labels, operation names, public test paths, logical clocks, aggregate outcomes and explicit limits enter the summary. Keep the original inputs private. In particular, traces, controller IDs, database payloads and imported catalogs do not belong in a distributed sample.

## Limits of the earlier component evidence

### 1. Talent build and multi-site research

[ImportedRoutes](Progression.md) compares 2,660 routes at four prior-spend offsets. [PrivateMatrix](ActionCompatibility.md) compares 726 builds, including 408 graph or rule changes, six eligible builds without a target and ten unchanged stat edits. [HeldSweep](../Source/ExtendedSQLDynamicActions/Private/ESGDynamicActionsDurableTests.cpp) checks staggered targets, a recycled generation, one denied pulse, retained cadence, release and two settled pulses. [CheckpointSQL](../Source/ExtendedSQLDynamicActions/Private/ESGDynamicSettlementTests.cpp) covers another write during a flush, a refused swap and the successful handoff after recovery.

The public mining trace starts with three energy, loses the first guest response, removes a source after activation and settles the pinned swing. It ends with two energy, six ore and one gem. The packaged survey records drilling, a full-bag refusal, one award, extraction and discovery. The missing comparison connects the purchased route to the same weapon or survey tool, hit identities, remaining ammunition and pending handoff.

### 2. Paid upgrade and workshop certification

[Attempt tests](../Source/ExtendedSQLItems/Private/ESGItemAttemptTests.cpp) cover moved targets, a disconnect competing with the roll, a failed refund into a full bag and recovery of both original fee and protection. The [live visit](Transfer.md) commits a five-unit stake, fences the remote writer and restores the home wallet to 20 after freeing space. The two [inventory races](Interactions.md) compare public goods against private catalog IDs and stack policies across six submission orders and 48 guest snapshots per run.

The transfer fixture uses an independently verified stake and Rules facts. Neither inventory race carries the paid upgrade through both authorities. A real bench and a public workshop still need that continuous journey with the same payment, target and protection identities.

### 3. Encounter extraction and returning crew

[Private loot](Loot.md) compares 5,600 resolver cases. The world trace starts the survey at seed 772 and version 1, resumes at epoch 2, preserves thirteen site assignments and draws, refuses the old attempt and credits late admission only for subsequent evidence. [Abandonment and settlement](../Source/ExtendedSQLScenarios/Private/ESGScenarioCargoTests.cpp) check tagged lots on the save copy, unaffected live state, survivor handoff before rollover and reconnect recovery.

The packaged survey starts with two participants and one energy unit. It issues one reward at logical time 204 ms and closes at 2,100 ms. Its guaranteed award preserves the version 1 stream at seed 42 with zero random draws. It cannot establish cross-table miss sharing. The remaining comparison must follow a single extraction through both loot tables, the stopped spawner, actor ownership and the live and restored inventories.

### 4. Shop sale and freight dispatcher

The private catalog replays check dialogue routing, quest evidence and payroll. The payroll trace checks boundaries at 100, 200 and 300 ms, 15 paid and seven owed. [Depot evidence](../Source/ExtendedSQLQuests/Private/ESGQuestsDurableTests.cpp) separately tests interrupted reader progress and a replayed award. The [ticket service](../Tests/ESGNarrativeProbe.py) preserves the issued ticket across a host and guest restart. Its fourth receipt still shows 19 gold and pending reconciliation. The eleventh closes the conversation at 14 gold with exactly one quest completion.

Controller transfer, crafted provenance, payroll sequencing, historic recount and older claims are exercised separately. The missing comparison follows the same waiting buyer or freight contract through the whole sequence.

### 5. Town production and machine relocation

[Support recovery](Interactions.md) tests support loss and checked relocation. [Production recovery](Simulation.md) exercises failed withdrawal and replay against a restored depot. The live freight case compares three timestamped projections across replacement of the guest, verifies movement while offline and confirms one withdrawal of four units with eleven retained. The private town trial checks the same payroll totals at five update settings.

No common machine identity links the support, production ledger, failed flush and final relocation across these runs. Geometry revalidation in the editors is outside this runtime comparison.

## Interpreting differences

A replay may return the original revision after newer commits. A refusal must preserve the authoritative state. Guest views may omit an unauthorized destination, and late participants earn credit only after joining. Different inventory submission orders produce either a key payment or break damage, with the same order producing the same outcome in both catalogs. Clocks on separate authorities have independent origins. The verifier checks ordering within a ledger and the source and destination checkpoints without merging clocks.

The native pairs add matched uninterrupted and interrupted histories to these component runs. Shipping project qualification still requires live project play and independent platform tests. Record the exact initial state, adapter versions, random streams, ordered intents, event identities and receipts for those runs. Loopback processes and imported records establish neither live project playback nor independent-machine behavior.
