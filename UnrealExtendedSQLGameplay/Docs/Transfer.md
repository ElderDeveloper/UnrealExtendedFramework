# Portable character visits

Use [ESGTransfer.h](../Source/ExtendedSQLRules/Public/ESGTransfer.h) on the host. The two authorities have separate SQL scopes. A completed stage produces a receipt, and its checked local actions and transfer record commit together. Transport remains a project choice. The [guest checkpoint channel](../../UnrealExtendedSQL/GuestCheckpoints.md) can carry the approved projection.

## Bind the project policy

Supply the following three callbacks on `FESGTransferPolicy`.

* **Trust** authenticates the character and player on this connection, validates expected catalog and profile versions, and checks the source's transfer attestation. Require evidence of a committed source fence before installing a remote projection. Never trust a client-supplied writer number or raw local file.
* **Prepare** receives an isolated copy of scope state, a mutable portable record map and an initially empty Rules plan. Fill the portable map on departure and export. Check kind-specific versions, owner references, allowed fields, collision rules and migration on admission and return. Use the plan for local settlement or installation. Preserve home-only position and local story, merge discoveries by set union and deduplicate claims by payment and reward key. Refuse conflicts or incomplete provider work. Retries may invoke this callback more than once, so keep it pure.
* **Disclose** rechecks permission on every result, including a receipt recovered after restart. Only an authorized endpoint may receive an exported payload. The host event stream stays private.

Hosts can also enable three checks. Existing policies that perform these checks in their own adapters can leave the corresponding fields unset.

* **Versions** maps portable kind to supported positive schema version. A nonempty map rejects unlisted kinds and newer versions before import. Migrate older records in Prepare. Every record leaving Prepare must match the configured version exactly.
* **CommittedSource** supplies the authenticated source result held by the destination. Configure it on both Admit and Return. Recover the original durable receipt on the source first, then transfer its approved result through a trusted channel. This callback only supplies the already verified result. It must never wait for SQL or network work. Admission requires a successful terminal departure, and return requires a successful terminal export. The receiving authority checks the exact payload, player, character, worlds, transfer, catalog, checkpoint, sequence and profile revision. It saves the remote writer and committed revision as `source_writer` and `source_revision`. The export carries the original home writer back for verification. The callback still owns authentication and checking that the source authority is current.
* **SettleClaim** builds a local Rules plan per outstanding claim on Return. Prepare must preserve the payment and claim key pairs and leave payouts to this callback. Validate each claim against its payment receipt and the project's compensation rules. The host runs these plans in record key order, after the installation plan. A failed payout rolls back the entire return. The successful transaction records the settled claim under the character and claim ID. An identical record on a subsequent trip skips payment. Reusing the claim ID with changed content fails with `claim_conflict`. Keep claim IDs unique per character across worlds and trips.

A projected record has one stable flat key. For example, a personal refund can depend on a travelling item.

```json
{
  "tool":{"owner":"pilot","kind":"item","version":1,"data":{"quantity":1}},
  "refund":{"owner":"pilot","kind":"claim","version":1,"payment":"debit_1","claim":"refund_1","refs":["tool"],"data":{"amount":5}}
}
```

Every record must belong to the travelling character. Incoming JSON objects must use distinct, nonempty member names. References must be distinct flat IDs and resolve inside the map. Attachments require a positive revision and claims require both keys and a unique claim ID. Each projection is limited to 256 records and 32,768 characters. The built-in index guards against IDs already held by another portable character. The policy also checks local inventory IDs and project records outside that index.

## Transfer stages

Fill Player, Character, Origin, Destination, TransferId, Catalog, ProfileRevision, Checkpoint, Request and trusted Now. Use a new request for each stage. Keep all intent fields stable on retry. Set ExpectedRevision when the policy requires a particular scope revision.

1. **Depart** runs at home. Begin with Writer and Sequence zero. Project the allowed records and settle source obligations. Retain the home writer returned in the result. The character is now marked departed.
2. **Admit** runs at the destination with the attested payload, same checkpoint, Writer and Sequence zero. Preview with bPreview set. Only forward an accepted terminal result from a committed stage. The admitted character has a new destination writer.
3. **Visit** runs at the destination. Check the destination writer and admitted checkpoint. Advance Sequence by exactly one per accepted change. Build the gameplay mutation with Prepare. Route every portable write through this path, and refuse ordinary home writes while departed.
4. **Export** checks the destination writer and final applied sequence. Raise the checkpoint, settle or transfer pending work and return the final projection. It fences the destination writer in the same commit. Use **Inspect** at the destination to read current metadata without private records.
5. **Return** runs at home with the retained home writer and the attested final checkpoint. Install the merged candidate through checked provider actions. Failed installation preserves the departed state. Resume at home only after a successful terminal result.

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

Run both [transfer tests](../Source/ExtendedSQLRules/Private/ESGTransferTests.cpp) under `UnrealExtendedSQLGameplay.Rules`.

* `PortableVisit` covers two scopes on one connection, preview parity, portable ownership conflicts, restart, replay and revoked disclosure.
* `TwoFileTransfer` opens separate home and host databases. It discards confirmations, closes and reopens each authority and recovers durable results at each stage. The sample policy uses Rules facts for its wallet, inventory and local progress. It rejects an unattested balance, a duplicate record, an incompatible provider, a local inventory collision and a duplicate login. The test interrupts a paid attempt, blocks export and refund in turn, verifies rollback, rejects a fenced writer and an older checkpoint, and carries the settled claim on a second trip. It checks the final balance, retained home position, merged discoveries, returned loot, local quest and shop state, and expired host power.

These are in-process SQL recovery tests. Separate machines, external authentication, transport and the project's actual inventory and progression adapters need their own integration coverage.
