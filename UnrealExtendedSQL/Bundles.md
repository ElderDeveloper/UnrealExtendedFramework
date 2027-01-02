# Bundled SQL profiles

A Blueprint-only project can open a game-instance authority session with named queries and commands. Place trusted files under `Content/SQL/<profile_id>` and stage the directory as UFS in Packaging settings. Profile IDs, slot IDs and contract basenames must be lower snake case, start with a letter and fit in 64 characters.

Native modules can call `UESQLSubsystem::OpenCheckedBundle` with a synchronous function to inspect the candidate's resident data and configure its cache after loading contracts. Returning a failure closes the candidate before it is announced. The check cannot undo initialization of a new slot on disk. It must never submit work, close the session or call back into the subsystem. A plain durable open retains the existing behavior.

For a versioned native bundle, pass its immutable release history to `OpenCheckedBundle` as the final argument. The staged schema and world seed must match its last release. The opener uses that release when initializing a new world and requires its exact version on reopen. Upgrade an older save into a fresh slot with `FESQLWorld::Prepare` before opening it. A caller without a history retains the single-release behavior described below.

## Build a bundle

Standalone tools without a game instance can call `UESQLSubsystem::ReadMemoryBundle` with the profile ID, an output `FESQLProfile` and an array of `FContractSource`. This resolves the active published generation once and reads its memory profile, initialization SQL and named contracts. Call `FESQLSession::Open` after applying any host limits, then load each returned SQL and JSON pair with `LoadContract` before accepting requests. Close the candidate if a contract fails. For an in-memory world that needs a writable copy of the published catalog, use its path as `InitialImagePath` and set `CatalogPath` to a distinct read-only image or clear it. Check any qualified schema references when changing attachments.

- `world.sql` contains the schema. Use DDL only for durable profiles. Use `seed.sql` for optional initial inserts. Memory bundles also support inserts in `world.sql`.
- Keep managed seeds idempotent. The world preparation path reruns seeds after upgrades and profile imports. Begin each statement with `INSERT INTO` and end it with an `ON CONFLICT` clause, which never changes an existing row.
- Optional `profile.json` declares a format-1 profile. The ID must equal the directory name. Choose `memory` or `durable` for the `world` database and declare any resident or tracked tables and budgets. If omitted, the open node selects the storage mode.
- `contracts.txt` lists all contract basenames, one per line. Blank lines and lines beginning with `#` are ignored. Each entry loads `<name>.sql` and `<name>.contract.json`. Use up to 1,024 unique names across queries and commands. A comment-only file allows profiles with no named queries or commands. Without the list, the original `query` pair and optional `command` pair load as before.
- The contract JSON's `id` is the name callers use. Every contract must pass validation before the session becomes available. Missing pairs, duplicate IDs or a failed SQL preparation prevent startup.

For example, this profile keeps config values resident and lets subscribers watch balance changes.

```json
{
  "format": 1,
  "id": "campaign",
  "databases": {"world": {"storage": "durable"}},
  "resident": [{"table": "world.sql_config"}],
  "tracked": ["world.wallet"]
}
```

An example `contracts.txt` for the same project follows.

```text
lookup_balance
charge_wallet
grant_item
record_purchase
```

Each listed command can participate in a named command batch.

## Open and close

Use **Open SQL Memory Profile** to create a fresh in-memory world. For persistent storage, get the **ESQL Subsystem** game instance subsystem, then call **Open SQL Durable Profile** with the profile and slot IDs. Read the boolean result and error before starting work. Use **Switch SQL Save** for an existing slot. It validates the candidate and [drains frame writes](QueriesAndSaves.md#synchronize-frame-writes) on the old session. Use **Close SQL Profile** when finished or before creating a different slot. Map travel can keep the same game instance and session.

```cpp
FString Error;
auto* SQL = GameInstance->GetSubsystem<UESQLSubsystem>();
if (SQL && SQL->OpenDurableProfile(TEXT("campaign"), TEXT("main"), Error))
{
    auto Active = SQL->FindSession(TEXT("campaign"));
    // Submit named reads, batches and event readers. Close when leaving the slot.
}
```

A missing slot initializes a managed version-1 world with ledger tables. Disable **Create If Missing** to require an existing slot. The path is `Saved/ExtendedSQL/Bundles/profile_<profile_id>/slot_<slot_id>.db`. Each PIE instance adds its own `.pie_<number>` suffix. The authority chooses the slot. Network guests cannot open a world writer. Slots named `shared_` with a long ID belong to [shared worlds](SharedWorlds.md). Leave them alone.

Close the profile at a loading barrier. When one of its own callbacks closes it, the other callbacks still run first. Until the last one has returned, listeners of the session's `OnClosed` included, opening the next world of that profile answers Busy. `Extended.SQL.Closed` follows the last callback. A listener of that message can open the next world at once. A close from inside `OnCollect` is refused and leaves the profile open.

With the default unversioned opener, existing slots reopen in place, preserving player changes and ledger cursors. The opener never replaces an existing database or reruns its seed. A world that changed after its last normal close is refused as [damaged](README.md#durable-worlds). Any other file opens as it is, so two cases need **Prepare SQL World** or **Preview SQL Upgrade** first. A save from a newer build is refused there and not by the opener, which knows no release number. A save from another computer keeps its own triggers and views when it is opened in place. A prepared world is built from your release and takes only the rows. Project schema upgrades use the [managed world release flow](Worlds.md) separately. Keep the original release's schema and seed when preparing migrations.

## Move a player between bundled worlds

Run [profile transfers](Persistence.md) on the authority at a loading barrier. Use an authenticated player ID and trusted profile data.

1. Call **Load SQL Bundle Release** for the profile. Place the returned version-1 release in an **ESQL World Plan** with the same profile ID. Append any later immutable releases in order. Use the same plan and table declarations for export and import.
2. Close the source profile. Call **Get SQL Durable Profile Path** with its profile and slot IDs. This returns the opener's absolute path, including the PIE suffix when applicable. It does not create a file.
3. Pass that source path to **Export SQL Player Profile**. Give the portable file a separate, unused absolute path under a writable project directory. List the owner column and selected fields for each player table.
4. Close the destination world. Resolve its path with the same helper. Choose a fresh destination slot ID and resolve that path too. Call **Import SQL Player Profile** with the closed destination world as the source, the portable file as the profile and the fresh slot as the candidate. Review the returned row count and upgrade report. Replacement of existing player data is opt-in.
5. Open the fresh slot with **Create If Missing** disabled. Retain the previous slot until the new world has been verified.
