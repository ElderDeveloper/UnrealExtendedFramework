# Portable character visits

Use [ESGTransfer.h](../Source/ExtendedSQLRules/Public/ESGTransfer.h) on the host. The two authorities have separate SQL scopes. A completed stage produces a receipt, and its checked local actions and transfer record commit together. Transport remains a project choice. The [guest checkpoint channel](../../UnrealExtendedSQL/GuestCheckpoints.md) can carry the approved projection.

## Declare what travels

Most of it needs no code. Say in the definitions what belongs to the character, and let the features pack and unpack it.

```json
{"do":[
  {"do":"rule_fact_define","key":"gold","revision":0,"min":0,"travels":"replace"},
  {"do":"rule_fact_define","key":"best_catch","revision":0,"travels":"max"},
  {"do":"rule_fact_define","key":"title","revision":0,"type":"text","travels":"replace"}
]}
```

```cpp
FESGTransferPolicy Policy;
Policy.Trust = ...;
Policy.Disclose = ...;
Policy.CommittedSource = ...;
ESG::UseDeclaredTravel(Policy);
```

In Blueprint turn on **Carry Declared** in the class of your transfer rules.

* `replace` takes the value that comes back. `max` and `min` keep the better one of both worlds, for records and discoveries. Without a row the declared `default` counts.
* The home world keeps its rows while the character is away. The visited world gets a copy, and the export clears it there. Everything without `travels` stays where it is.
* The world at home goes on. What a number with `replace` gains or loses there during the journey is added to the one that comes back: 500 gold at the departure, 30 spent abroad and a wage of 50 at home make 520. Two purses never add up. A word that changes at home gives way to the one that comes back.
* A visited world with a smaller range takes what fits. The rest stays in the luggage and is added again on the way home. At home a number beyond the range is cut, because the character must not stay outside for it. The event `facts_carried` names under `cut` what was lost.
* The visited world may not know every fact. What it does not know comes home unchanged.
* A `Prepare` that you set before the call runs after the features and adds records and steps of the project.
* A native feature joins with `ESG::RegisterPortable`. Its functions only read the scope and return records and steps. When a kind of record gets a new version, supply `Update` with it. Somebody may be away while the game gets its release, and comes home with a record of the old version.
* List the kinds that can change hands in `Things`, as Items does with its stacks. Every world [keeps account](#a-thing-is-in-one-place) of them. All other kinds describe the character, such as its facts or its effects. They are made anew on every journey and pass as they are. Without the entry a gift comes home twice: once with whoever got it, and once with the giver whose journey was called off. Records that only your `Prepare` knows count as things.

## Bind the project policy

Supply the following three callbacks on `FESGTransferPolicy`.

* **Trust** authenticates the character and player on this connection, validates expected catalog and profile versions, and checks the source's transfer attestation. Require evidence of a committed source fence before installing a remote projection. Never trust a client-supplied writer number or raw local file.
* **Prepare** receives an isolated copy of scope state, a mutable portable record map and an initially empty Rules plan. Fill the portable map on departure and export. Check kind-specific versions, owner references, allowed fields, collision rules and migration on admission and return. Use the plan for local settlement or installation. Preserve home-only position and local story, merge discoveries by set union and deduplicate claims by payment and reward key. Refuse conflicts or incomplete provider work, with the reason in the field `refused` of the plan. The steps run with the rights of the host. Retries may invoke this callback more than once, so keep it pure.
* **Disclose** rechecks permission on every result, including a receipt recovered after restart. Only an authorized endpoint may receive an exported payload. The host event stream stays private.

Hosts can also enable three checks. Existing policies that perform these checks in their own adapters can leave the corresponding fields unset.

* **Versions** maps portable kind to supported positive schema version. A nonempty map rejects unlisted kinds and newer versions before import. Migrate older records in Prepare. Every record leaving Prepare must match the configured version exactly.
* **CommittedSource** supplies the authenticated source result held by the destination. Configure it on both Admit and Return. Recover the original durable receipt on the source first, then transfer its approved result through a trusted channel. This callback only supplies the already verified result. It must never wait for SQL or network work. Admission requires a successful departure, and return requires a successful terminal export. The source of an admission may be the stored answer of Depart or, better, the answer of Inspect with `AtOrigin` at that moment. It carries a `digest` of the records instead of the records, and a cancelled departure no longer passes. The receiving authority checks the exact payload, player, character, worlds, transfer, catalog, checkpoint, sequence and profile revision. It saves the remote writer and committed revision as `source_writer` and `source_revision`. The export carries the original home writer back for verification. The callback still owns authentication and checking that the source authority is current. For Admit ask the home world with Inspect and `AtOrigin`, not a stored reply, so a departure that was called off cannot be admitted.
* **SettleClaim** builds a local Rules plan per outstanding claim on Return. Prepare must preserve the payment and claim key pairs and leave payouts to this callback. Validate each claim against its payment receipt and the project's compensation rules. The host runs these plans in record key order, after the installation plan. A failed payout rolls back the entire return. The successful transaction records the settled claim under the character and claim ID. The same claim and payment on a subsequent trip skips payment, also when a newer catalog changed the record around it. Reusing the claim ID for another payment fails with `claim_conflict`. Keep claim IDs unique per character across worlds and trips.

A projected record has one stable flat key. For example, a personal refund can depend on a travelling item.

```json
{
  "tool":{"owner":"pilot","kind":"item","version":1,"data":{"quantity":1}},
  "refund":{"owner":"pilot","kind":"claim","version":1,"payment":"debit_1","claim":"refund_1","refs":["tool"],"data":{"amount":5}}
}
```

Every record must belong to the travelling character. Incoming JSON objects must use distinct, nonempty member names. References must be distinct flat IDs and resolve inside the map. Attachments require a positive revision and claims require both keys and a unique claim ID. Each projection is limited to 1,024 records and 100,000 characters. The policy also checks local inventory IDs and project records of its own.

The key of a record is the thing itself, in every world and on all of its journeys. Give it a key that nothing else has anywhere, as Items does. Two characters who both carry a `tool` carry the same tool, and only one of them can take it along.

## Transfer stages

Fill Player, Character, Origin, Destination, TransferId, Catalog, ProfileRevision, Checkpoint, Request and trusted Now. Use a new request for each stage. Keep all intent fields stable on retry. Set ExpectedRevision when the policy requires a particular scope revision.

1. **Depart** runs at home. Begin with Writer and Sequence zero. Project the allowed records and settle source obligations. Retain the home writer returned in the result. The character is now marked departed. Give every journey an ID that never comes again, such as a GUID. A number that the world counts would come again after a restore.
2. **Admit** runs at the destination with the attested payload, same checkpoint, Writer and Sequence zero. Preview with bPreview set. Only forward an accepted terminal result from a committed stage. The admitted character has a new destination writer.
3. **Visit** runs at the destination. Check the destination writer and admitted checkpoint. Advance Sequence by exactly one per accepted change. Build the gameplay mutation with Prepare. Route every portable write through this path, and refuse ordinary home writes while departed. Put a text for the change into Payload. A repeated step is known by it, and another change with the same Sequence is refused as `stale_sequence`.
4. **Export** checks the destination writer and final applied sequence. Raise the checkpoint, settle or transfer pending work and return the final projection. It fences the destination writer in the same commit. Use **Inspect** at the destination to read current metadata without private records.
5. **Return** runs at home with the retained home writer and the attested final checkpoint. Install the merged candidate through checked provider actions. Failed installation preserves the departed state. Resume at home only after a successful terminal result.

6. **Cancel** runs at home when the visited world is lost. `AllowCancel` decides and names the evidence, such as `never_admitted` or `player_decision`, which is stored with the visit. Prepare receives the records of the departure and installs them again. Use a newer checkpoint and the home writer of the departure. A later return from the lost world is refused as `stale_writer`.

The same step again returns the same answer, also under a new request ID. **Inspect** reads the state of a visit at the destination, or at home with `AtOrigin`. If the records at home have changed after the departure, for example because an item got a new name, an old answer no longer matches the state and **Admit** is refused as `unconfirmed_source`. Run **Depart** again under a new request then. It returns the records as they are now.

## New names during a journey

An update can give items, effects, facts and other content [new IDs](HostWork.md#rename-content-that-people-have-saved) while somebody is away: at home, in the visited world or in both. The luggage speaks of everything as home has called it at the departure. The visited world takes its own new names back before it lets the character go, and home adds its new ones on the return. So everybody has what is theirs, also when two things have exchanged their names, or when something new has got an old one. Nobody has to do anything for it.

* It covers what the features pack, and in the records of a project the fields that `rule_rename` knows.
* When home answers a departure once more after it has given new names, the records have them already. The payload says so in `@names`, which belongs to the framework, like the story in `from`.
* A journey that is called off gives the records back as they are called today.
* Each world remembers the last 1,024 new names for a journey.

## A thing is in one place

Characters may give things to each other wherever they are. Nobody has to run a step for it, and nobody waits for anybody else. Whoever holds a thing at the next `Visit`, `Export` or `Depart` takes it along. Whoever comes home first with a gift brings it home. Its giver then comes home without it, also when the giver's own journey is called off.

Each world keeps one account of the things that have come and gone. A thing comes in only when it is not there, and leaves only when it is. What does not fit is left out, and the rest of the character passes. The answer lists it under `left_out`, and the event `transfer_left_out` names the things and the reason:

| Reason | What happened | What becomes of it |
|---|---|---|
| `back` | On **Return**. The thing is at home already: its journey was called off, or somebody else has brought it. | The copy is gone. |
| `sealed` | On **Admit**. The thing is in this world already, with another visitor, or its journey from here was called off. | It stays in the luggage. Nobody can use it here, and it goes home as it came. |
| `gone` | On **Depart**, **Visit** or **Export**. By the account it has left this world with somebody else. | It does not go along. The step of the policy that clears the bag takes it away. |

A record carries its story in the field `from`: for a world that it has left, the character and the checkpoint of that departure. The framework writes and reads it. That is how a world knows a thing from a journey that it has called off, whoever brings it. Leave the field alone in `Prepare`.

Three things no account can do for you.

* **Parts of a stack and money have no key.** If Bo gives away 5 of his 20 arrows and his journey is called off, he has 20 again and somebody else has 5. Items marks the units of its stacks, so the home of Bo does not take in these 5, [whoever brings them](Items.md#journeys). The mark lasts for one journey. When somebody takes the arrows to a third world first, they count as new ones afterwards. A project with goods of its own decides in `AllowCancel`, or lets such goods change hands only as records.
* **A journey that is called off does not reach the visited world.** What the character had given away there stays with the others as well. At home the copy is known by its story and stays out. But when both of them are passed around in one world, nobody can tell them apart any more. What the character has found there, or got from others, stays behind in that world. Items still has it in the bags when the character [comes again](#a-visit-that-nobody-has-ended). So call a journey off only when the visited world does not answer any more, or has never admitted the character. If it has exported the character, return with that export.
* **Two journeys that are both called off can lose a gift.** Carl brings Ada's gift to her home while she is away. His visit is called off, he gives it back to her abroad, and then her journey is called off as well. Her home still counts the gift as brought by Carl, and nobody has it any more. This follows from the account and is not covered by a test.
* **A world that goes back to an earlier save has forgotten.** What visitors have found there and taken home since is there once more. Nobody is kept out, and no thing comes in while the account shows it.

## A visit that nobody has ended

The visited world may be gone when a journey is called off, or go back to a save in which the visitor is still there. The character is not kept out. The next **Admit** with a higher checkpoint ends the old visit first. It runs `Prepare` for an **Export** of the old visit and its steps, and nobody gets those records. So everything of the old visit is cleared away, and what the character brings now is what counts. The event `transfer_changed` then has the field `ended_by`. If that export is refused, for example because of an open trade, the admission is refused for the same reason.

With `CommittedSource` answer an Admit from **Inspect** with `AtOrigin`. It is the word of the home world about this moment. Then a lower checkpoint and an older profile revision pass as well, which a home world has after a restore. The visit of another character of the same player ends too, because only one of them leaves a home at a time.

The answer of **Depart** and **Inspect** also lists the departures that were `called_off`. That tells the visited world why nobody has ended the old visit. If the journey was called off, nobody has ever brought anything of it home, and what the character found there exists nowhere else. The ticket of that Export then has `CalledOff`. Items takes away only the stacks that the character had brought, and leaves the rest in the bags. If instead the visited world went back to an earlier save, the character has everything at home, and all of the old visit goes.

To end a visit by hand, for example so that its player can leave this world with another character, ask **Inspect** for its writer, checkpoint and sequence. Run **Export** with this writer, this sequence and the next checkpoint, and throw the payload away.

[Cleaning](HostWork.md#clean-up) removes the records of a visit that has ended in the visited world. The numbers of visitors who do not come any more move together into a few rows. At home the records stay, because they are what the character owns. A settled claim leaves when it is older than the given time and its character does not carry it any more. Keep finished records longer than the way home may take. After that an export that was lost on the way cannot be asked for again, and only **Cancel** is left.

In Blueprint derive a class from **ESG Transfer Rules**, implement its events and call **Run Gameplay Transfer** for each step.

```cpp
ESG::SubmitTransfer(Session, MoveTemp(Ticket), MoveTemp(Policy),
    [](FESGResult Result)
    {
        if (Result.bAccepted && Result.bTerminal && !Result.Output.IsEmpty())
        {
            const auto Receipt = ESG::Parse(Result.Output);
            const int64 Writer = ESG::Int(*Receipt, TEXT("writer"));
            // Keep the writer with this exact transfer, character and world.
        }
    });
```

Pump the session through its normal Update loop. Recover an interrupted stage by retrying its original request. This also recovers a terminal refusal. For example, if a full bag blocks a refund, make space and submit a new return request for the same confirmed export. Keep the failed request as a receipt. A conflicting authority or uncertain external operation requires project reconciliation before issuing another writer. The framework cannot enforce exclusivity for writes a project performs outside this API.

## Native tests

Run the [transfer tests](../Source/ExtendedSQLRules/Private/ESGTransferTests.cpp) under `UnrealExtendedSQLGameplay.Rules`. `TransferRecovery` covers a cancelled departure, repeated steps, an item that changes hands between two journeys and the cleanup of finished visits. The [journey tests](../Source/ExtendedSQLRules/Private/ESGJourneyTests.cpp) cover gifts, called off journeys, visits that nobody has ended and numbers with two ranges. `Journeys.AnyOrder` lets five people from two worlds travel and trade in random order, calls journeys off, takes both worlds back to earlier saves and compares the bags with the account after every step. Add `-ESGJourneyTrials=50` for more orders.

* `PortableVisit` covers two scopes on one connection, preview parity, portable ownership conflicts, restart, replay and revoked disclosure.
* `TwoFileTransfer` opens separate home and host databases. It discards confirmations, closes and reopens each authority and recovers durable results at each stage. The sample policy uses Rules facts for its wallet, inventory and local progress. It rejects an unattested balance, a duplicate record, an incompatible provider, a local inventory collision and a duplicate login. The test interrupts a paid attempt, blocks export and refund in turn, verifies rollback, rejects a fenced writer and an older checkpoint, and carries the settled claim on a second trip. It checks the final balance, retained home position, merged discoveries, returned loot, local quest and shop state, and expired host power.

These are in-process SQL recovery tests. Separate machines, external authentication, transport and the project's actual inventory and progression adapters need their own integration coverage.

## Live disconnection

Prepare the [loopback host](../Tests/Network.md) with Rules, Scenarios and Simulation. Pass a new private run directory to the [driver](../Tests/ESGWorldProbe.py).

```powershell
python -B Tests/ESGWorldProbe.py $Editor $Project $Run --travel --mode listen --iris 0 --fps 60
```

The [test policy](../Tests/ESGWorldTransfer.inl) opens a second managed SQL session on the host. The original profile stays in `home.db` while a visit runs in `host.db`. The home writer is fenced before admission. An occupied pack blocks the first attempt. The host clears the conflict, compares preview to admission and rejects a second login. A guest activation commits a five-unit stake via `scenario_stake` together with one discovery and a new item. The driver terminates that guest before the reply. The replacement connection replays payment and the host voids the interrupted heat.

Export transfers a single refund obligation out of the scenario, retires temporary power and fences the visiting writer. The export records payment custody through `scenario_claim`. The only wallet credit happens at home through `SettleClaim`. A full destination rolls back the return. Opening space still leaves the earlier refusal replayable. A fresh request succeeds, and repeating it has no further effect. The guest receives only home status, checkpoint number and balance.

The driver reopens both files for read-only verification after stopping the host. It compares the export to both stored projections, links the stake and claim keys, checks both denial and payment receipts, and verifies retained position, progress, host-local facts and the final wallet. See `Results.json` under the run directory. The two guest processes connect over loopback with simulated loss and latency. The host runs both authorities, authenticates a single test seat and supplies committed source results in memory. For an off-host origin, the project must transmit and authenticate the approved source result separately.
