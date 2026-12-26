# Journey 4 · Sale and dispatcher handoff

[JourneySettlement](../Source/ExtendedSQLDialogue/Private/ESGJourneySettlementTests.cpp) uses the Dialogue, Items, Simulation, Quests and Rules modules in one managed SQL scope. Run `UnrealExtendedSQLGameplay.Rules.JourneySettlement` in a prepared automation host with those modules enabled.

## Reproduce the comparison

The public variant uses a freight depot, a fabricated pallet and a carrier. To add the private variant, generate both the [narrative fixture](Dialogue.md#private-catalog-replay) and the [world fixture](Scenarios.md) in a private scratch directory outside the plugin. Pass the resulting paths to the same automation run.

```text
-ESGNarrativeFixture=<absolute path to narrative JSON>
-ESGWorldFixture=<absolute path to world JSON>
-ESGJourneyTrace=<fresh absolute path prefix>
```

The optional trace switch writes `<prefix>.4.json`. Keep that file and its inputs private. The report line starts with `ESGJourney4 public=1 private=1` when both comparisons pass. A run without both fixtures exercises only public freight and reports the skipped private path.

The adapter selects a catalog sale objective with a crafted origin, item definition, outcome and specific buyer. It uses the catalog expansion prerequisite from another quest, then applies the town role, post, duty and commission. It rejects an ambiguous objective or gate. The fixture combines the two conditions into one repeatable contract. Earlier sales are seeded ledger evidence. The order, prices, controller accounts, prompts and reward amounts belong to the test. Live project dialogue, network transport and the game’s shop implementation require separate play checks.

## Checks inside each variant

Each variant starts two independent worlds. Identities, initial stock, input order, host times, provider contract and random seeds match within the pair. Both run the same business requests. The interrupted run inserts extra session boundaries, an unavailable provider and receipt retries.

| Host time in ms | Expected outcome |
| --- | --- |
| 0–6 | The buyer starts with 100. A prior contract earns an unclaimed three-unit voucher. Later historical evidence includes an otherwise valid sale before expansion and a resale after expansion. |
| 10–40 | The buyer waits on a seeded line. Two materials turn into one crafted batch. An ordinary copy stays on the shelf. The interrupted run unloads the registered generator, reopens, checks a suspended view and a refused continuation in SQL previews, then registers the same contract again. The original graph survives. |
| 45–46 | The second dispatcher takes control. A response with the former offer and service revision is refused. |
| 90–100 | Seven overdue units and three new obligations remain unpaid until the sale. A forced failure after settlement rolls back the debit, delivery, service response and payroll together. The next request verifies the batch, its crafter and provenance, transfers the same stack, debits 100, resumes the service and emits qualifying evidence. The day-one account pays ten plus commission. |
| 100–113 | After payment the interrupted branch restores a closed managed world under a fresh epoch and retries the original request. A late observer and the first controller see no private receipt. The second controller reconnects with the same membership and acknowledges the sale. A delayed observer poll for the old revision fails. A fresh poll sees the closed outcome. |
| 200 | The second day adds five available units against twelve due. The result records one sale, seven owed, fifteen plus commission paid and ninety less commission retained. |
| 210–214 | Reusing already credited evidence is refused. A fresh run reads from the old completion boundary, applies the expansion prerequisite, rejects the wrong origin and recounts the open step across two pages. The interrupted run reopens between pages. Only the actual delivery closes the run. Its decisive sequence is the recorded sale. |
| 215–221 | A different claimant is refused. The original owner collects the older three-unit entitlement once. Replaying the request recovers the same result. A fresh duplicate is refused and the new eleven-unit entitlement stays pending. |

The test compares both canonical streams, including ordered intents, revisions, terminal refusals, outputs and complete event payloads. It checks every receipt again in lookup-only mode and compares every persisted event with the emitted sequence. Final checks cover payment, origin, delivery, remaining stock and both claims.

The comparison excludes the new world epoch, physical reopen times, rejected previews and extra receipt lookups from the business stream. The interrupted branch explicitly verifies those recovery operations. Provider loss uses the runtime registration interface. Reconnect and delayed observation use authenticated test issuers within this process. The save boundary uses a closed database and the managed restore API. It does not terminate a writer process.
