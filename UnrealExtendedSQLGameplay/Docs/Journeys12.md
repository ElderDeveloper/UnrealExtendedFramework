# Research and workshop replay

[The two native tests](../Source/ExtendedSQLDynamicActions/Private/ESGPairedJourneyTests.cpp) exercise production plan submission, durable SQLite sessions and registered providers. Enable Rules, Dynamic Actions, Items and Progression in the automation host. Tests and fixture loading are compiled only with development automation.

## Reproduce

Use an empty private directory outside the catalog and plugin. In PowerShell from the plugin directory, supply absolute paths in `$SqlDatabase` and `$Scratch`. The catalog scripts must be trusted. The converters evaluate them in memory and never open a game save.

```powershell
python -B Tools/convert_progression.py $SqlDatabase "$Scratch/Atlas.json"
python -B Tools/convert_actions.py $SqlDatabase "$Scratch/ActionsV2.json"
python -B Tools/convert_workshop.py $SqlDatabase "$Scratch/Workshop.json"
python -B -m unittest discover -s Tools -p test_workshop.py
```

Run `UnrealExtendedSQLGameplay.Journeys.ResearchSQL` and `UnrealExtendedSQLGameplay.Journeys.WorkshopSQL` with these additional host arguments.

```powershell
"-ESGProgressionFixture=$Scratch/Atlas.json" "-ESGActionFixture=$Scratch/ActionsV2.json" "-ESGWorkshopFixture=$Scratch/Workshop.json" "-ESGJourneyTrace=$Scratch/Journey"
```

Each test runs the public variant even without the private files. Missing switches produce an explicit skip message for the private variant. A provided but unreadable fixture fails the test. Use a fresh output prefix on every run. The host writes `Journey.1.json` and `Journey.2.json` and logs the matching CRCs. Keep both files private. They contain input definitions, plan bodies, transfer payloads and receipt outputs. See [Journeys](Journeys.md) for the combined release check.

## What has to agree

Every variant starts two fresh histories. The interrupted history reopens the same database files, resubmits selected original requests and checks the original terminal result, failed step, revision, reason and output. A replay must emit no events. The active scenario also tests a missing provider and a delayed observer with revoked and valid access. These extra negative probes, duplicate replies, database reopenings and observation calls are excluded from the canonical business history. They must leave its events, first receipts and final facts identical to uninterrupted execution. The two independent content variants have different prices and parameters and are checked against their own references.

Each receipt identifies its scope, issuer, request, logical time, input, revision, outcome and number of consecutive events. Sequence numbers belong to a single scope. The transfer inputs record the explicit ticket fields and payload. The checkpoint inputs reflect the writes built by the live checkpoint writer. The additional `checks`, `retry_count` and `reopen_count` fields document the interrupted run.

### Purchased modifier and survey

- The private case chooses a multi-leg destination with two inbound links, retains the independently priced paths to both predecessors and seeds the imported root. The quote must match every leg and the total from the full-catalog route oracle. The public graph offers two paths through different entry prices.
- The purchase grants a modifier in its `on_buy` plan. The other two sources are equipment. Removing one after activation must leave the pinned build unchanged. The private fixture supplies damage, clip size, firing interval, mark duration and mark multiplier from the scoped program. The test applies these parameters to a shared grant across three sites. The rank-to-modifier binding and equipment edits are test policies.
- Targets arrive at 0, 100 and 200 ms. A fourth target reappears with a new generation at firing and receives nothing. The accepted pulse consumes energy and records three ordered fact changes. Seed 41 is pinned and this deterministic split consumes no random choices.
- One round is spent on the checkpoint writer after the durable pulse. A simultaneous swap is refused until the pending write drains. The handoff blocks further spending from the old source. The interrupted history recovers the swap receipt and checks the next source and balance. The next pulse fails its energy payment. Denial advances cadence, renewal succeeds and only explicit release ends the hold.
- An unregistered handler on the same activation fails without starting the action. A delayed authorized action view must report the released phase and final ordinal. Revoked access returns an empty view.

### Paid attempt and portable return

- [The adapter](../Tools/convert_workshop.py) selects the lesson target and linked upgrade family, the configured protection item, eligible starting level, corresponding odds, gold and material costs. It rejects unsupported second-material recipes and quantities outside a partial five-piece lot. Gold rounds down and exactly half a material rounds down. The inventory race fixture is also accepted for a separate compatibility run. It uses the public price schedule and cannot establish the private recipe comparison.
- The wallet debit, partial material charge and bound protection charge share one transaction. Disconnection precedes the seeded draw. The home adapter moves the component to a holding container and exports its original identity along with both escrow slices and the claim. A separate database admits the component, uses it during the visit, removes its local copy on export and returns the unchanged projection.
- The first return tries to restore the target and gold before refunding the original item slices. The tray cannot hold both pieces. The refusal must roll back the move and payment. The same request still returns the refusal after room is freed. A fresh request settles the claim exactly once. Its replay has no events. The test checks the target level, restored gold, lot counts, split costs, maker, variant, quality and protection binding. A separate branch moves the target before disconnection and verifies forfeiture without drawing.
- An unavailable claim provider blocks admission. A delayed replay with revoked disclosure hides the export. Authorized replay must recover the exact original payload.

These are one-machine native host comparisons. Transfer trust and disclosure use explicit test policies. No external identity service, remote peer, project map, minigame scoring or editor interaction is exercised here. The pulse payment and lossy checkpoint are separate operations. The test exercises an in-flight swap and recovery after settlement, without claiming atomic recovery of unsaved ammunition after a process crash.
