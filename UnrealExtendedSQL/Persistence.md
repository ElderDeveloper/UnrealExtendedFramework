# Upgrades, release checks and player profiles

[UESQLPersistenceLibrary](Source/ExtendedSQL/Public/ESQLPersistence.h) exposes these operations to Blueprint and C++. Use the **Extended SQL → World** nodes on the game thread at a loading barrier, in an Editor Utility or in a project automation test. They are synchronous. Supply absolute paths, closed standalone world files and trusted project definitions. An existing file is never overwritten. The project decides when to publish a verified candidate.

## Switch a live save

Call **Switch SQL Save** on the game instance's SQL subsystem, or `Subsystem->SwitchSQLSave(ProfileId, SlotId, Error)`. Use a different existing slot for the same bundled durable profile. [Frame groups drain automatically](QueriesAndSaves.md#synchronize-frame-writes). Finish other pending work and call at a loading barrier outside session callbacks. Use **Prepare SQL World** first when a closed destination needs a schema migration.

The subsystem opens the destination privately with its normal authority and PIE path rules. It checks integrity, world identity, resident data, contracts and foreign keys before collecting from the current session. An unavailable or invalid target or an unsuccessful flush leaves the original session registered. If a flush reports an unknown outcome, investigate recovery before retrying. The target must already exist.

On success the subsystem closes the previous session, sends `Extended.SQL.Closed`, registers the replacement, then sends `Extended.SQL.Ready`. Bind session-specific collectors, subscriptions and caches again on Ready. A cleanup warning from the old connection accompanies a successful switch in `Error`.

## Preview a migration

Build a [world plan](Tests/Host/Worlds.md) with **Make ESQL World Plan** and one **ESQL Release** per schema version. On the destination release add a **Copy Rule** per changed table. For example, release 1 stored `timers(id, minutes, obsolete)`. Release 2 stores `clocks(id, elapsed, seconds)`.

```cpp
#include "ESQLPersistence.h"

FESQLCopyRule& Rule = Plan.Releases[1].CopyRules.AddDefaulted_GetRef();
Rule.SourceTable = TEXT("timers");
Rule.Table = TEXT("clocks");
Rule.Aliases.Add(TEXT("elapsed"), TEXT("minutes"));
Rule.Fills.Add(TEXT("seconds"), TEXT("60 * old_row.minutes"));
Rule.KeepWhere = TEXT("old_row.minutes > 0");

FESQLUpgradeReport Report;
FString Error;
if (UESQLPersistenceLibrary::PreviewSQLUpgrade(Plan, Save, Report, Error))
{
    // Review Report.Copies and Report.RemovedColumns before publishing the release.
}
```

**Preview SQL Upgrade** performs the entire upgrade in memory. **Prepare SQL World** writes the verified result to a new path. Use an empty source path to start at the latest schema. The input version is `SourceVersion`. Each applied rule reports its version, source and target tables, counts copied and excluded, and up to eight excluded primary keys when available. Keys use SQL literal notation with each component truncated to 128 characters. Treat those keys as private player data.

- A blank source table keeps the same table name. Existing columns copy by name. The aliases map new column names to their previous names. The fills map new column names to computed SQL expressions. Other new columns use their schema defaults.
- Use deterministic expressions referring to `old_row`. Filters keep rows where the expression is true. False and NULL are excluded. Rules accept individual expressions without comments or statement separators. Use the release migration script for more involved changes.
- Each source table has one destination. Unmapped tables, conflicting aliases, references to unavailable columns, unexpected row counts and constraint failures block the candidate. Table renames preserve autoincrement history, the position of every registered event reader and the totals in `sql_event_counters`. A manually copied table cannot also have a copy rule.
- Rules run once when stepping into the destination version. Freeze each release with **SQL Release Checksum**. Existing release checksums are unchanged when no rules are supplied.

### Limit a rename to a row type or an embedded ID

On **Make ESQL Reference**, set `WhenColumn` and `WhenValues` together to restrict validation and repair to exact, case-sensitive discriminator values. Leave both empty to include every row. Set `Prefix` for a literal lead-in. Set `SuffixSeparator` to preserve everything from the first such separator after the prefix. An empty separator takes the whole remaining field as the ID.

For example, a reference on `links.token` with `WhenColumn = kind`, `WhenValues = [route, nav]`, `Prefix = to/` and `SuffixSeparator = |` turns `to/old|old|tail` into `to/new|old|tail` for a matching row when `old` becomes `new`. A row of kind `log` stays intact. Choose a separator outside the ID alphabet. Every eligible non-null token must have the declared structure. Clear sets the whole field to NULL and Drop removes the row. Use `MaxOnCollision` only for unfiltered whole-column references. All new options participate in the release checksum when used.

## Check archived saves

Call **Check SQL Save Archive** with the plan and an absolute archive directory. It visits all matching files recursively, sorted by path. The default extension is `db`. Keep catalog and player profile files outside the matching set. Each save goes through the same private upgrade, release history, integrity, foreign key, catalog and project checks as normal loading. Use the last release's `CheckSql` to express additional invariants as a query returning zero rows.

The returned array includes the file, success flag, error and upgrade report for every case. A failed case does not stop later cases. An empty suite fails. For a release gate, call this node from an Editor Utility or use `UESQLPersistenceLibrary::CheckSQLSaveArchive` in a native automation test and fail it when the call returns false. The project provides the historical snapshots.

### Run the compatibility gate in CI

Use the Win64 editor commandlet in a project with the plugin enabled. Supply a trusted JSON file containing the same world plan shipped by the project. Use the reflected property names with exact spelling and absolute paths for the plan, directory and optional catalog.

```powershell
& $EditorCmd $Project -run=ESQLCheckArchive "-Plan=$PlanFile" "-Directory=$Archive" -Extension=db -unattended -nopause -NullRHI
if ($LASTEXITCODE -ne 0) { throw "SQL archive check failed with code $LASTEXITCODE" }
```

The commandlet prints each file's result, migration counts and errors. Exit 0 means every save passed. Exit 1 includes an empty archive or a failed save. Exit 2 indicates invalid arguments or an unreadable plan. A minimal plan matching the migration example is shown below.

```json
{
  "ProfileId": "timing",
  "Releases": [
    {
      "Version": 1,
      "Schema": "CREATE TABLE timers(id INTEGER PRIMARY KEY,minutes INTEGER,obsolete TEXT) STRICT;"
    },
    {
      "Version": 2,
      "Schema": "CREATE TABLE clocks(id INTEGER PRIMARY KEY,elapsed INTEGER,seconds INTEGER NOT NULL) STRICT;",
      "CopyRules": [{
        "Table": "clocks",
        "SourceTable": "timers",
        "Aliases": { "elapsed": "minutes" },
        "Fills": { "seconds": "60 * old_row.minutes" },
        "KeepWhere": "old_row.minutes > 0"
      }]
    }
  ]
}
```

Run `UnrealExtendedSQL.World.ArchiveCommandlet` to exercise the gate with private empty, valid and incompatible archives.

## Move player-owned rows

Call **Export SQL Player Profile** with a closed source world, a new profile filename, an authenticated player ID and an array of **ESQL Player Table** entries. Include all primary key components. Specify a text `OwnerColumn` for a direct owner. To include related rows, declare their parent first and set `ParentTable` and `ParentColumn` on the child. Its `OwnerColumn` then holds the local link to that parent. The projected parent key must be a single TEXT or INTEGER primary key of the same type as the link.

```cpp
TArray<FESQLPlayerTable> Tables;
Tables.Add({ TEXT("pilot"), TEXT("id"), { TEXT("level") } });
Tables.Add({ TEXT("bags"), TEXT("player"), { TEXT("id") } });
Tables.Add({ TEXT("items"), TEXT("bag"), { TEXT("id") }, TEXT("bags"), TEXT("id") });
Tables.Add({ TEXT("tags"), TEXT("item"), { TEXT("label") }, TEXT("items"), TEXT("id") });
int64 Rows = 0;
FString Error;
FESQLUpgradeReport Report;
if (UESQLPersistenceLibrary::ExportSQLPlayerProfile(Plan, Origin, ProfileFile, Player, Tables, Rows, Error))
{
    const bool bImported = UESQLPersistenceLibrary::ImportSQLPlayerProfile(
        Plan, Destination, ProfileFile, Candidate, Player, Tables, Rows, Report, Error);
    // Publish Candidate through the project's save owner only if bImported.
}
```

Export first brings a private copy of the world to the plan's current release. The standalone SQLite checkpoint carries only the specified columns for the exact player, plus a header identifying the player, project and release history. It preserves SQLite storage values including NULL and BLOB. Empty exports fail. **Get SQL Player Layout** resolves the current ordered projection and release signature.

**Import SQL Player Profile** accepts the same layout, column order, release history and player ID. Supply a closed destination world, or an empty source to create a new world. The default rejects an existing player. Opt into **Replace Existing** to replace this player's rows in the selected tables. Omitted columns take their schema defaults on every insert. Replacing rows excludes other owners and avoids firing gameplay triggers or cascading deletes. The runner registers the player before normal seeds, then runs catalog repair, project checks and foreign key validation. An invalid row blocks the entire candidate.

Import checks the full chain of owner links. Replacement deletes children first, then inserts parents first. A foreign or orphaned row, a circular definition or a collision with another player's key fails the import. Keys travel unchanged. Supply keys that are unique across worlds. An import does not know the limits of the session that will open the world. Give the text and blob columns of player tables a length check. A session cannot load a resident row with a value above its `MaxValueBytes`, so one oversized name would keep the new world from opening.

### Bring an older player profile forward

**Upgrade SQL Player Profile** reads a trusted portable file and writes a new portable file without the original world. Keep each historical release in the plan. Set inclusive `FirstVersion` and `LastVersion` on each table projection. The defaults cover every release. For a field renamed at release 2, declare the original projection with `LastVersion = 1` and the new projection with `FirstVersion = 2`. Define the alias or conversion in release 2's copy rules or migration SQL.

The importer matches the stored history against a supported prefix of the plan, loads the original projection in an isolated world of that version, runs subsequent migrations and projects only the current permitted fields. Historical projections must supply required values or have schema defaults. The isolated data must pass foreign keys and project checks without the original world's unrelated rows. An unsupported, changed or unknown history fails.

Set **Upgrade Player Profiles** on the world plan to opt into this process automatically during import. The default requires the current history. **Preview SQL Player Import** runs the full import in memory without publishing. `Report.PlayerSourceVersion` identifies the original portable release and `Report.SourceVersion` identifies the destination world's prior release.

Use trusted checkpoints. Identity checks prevent accidental mismatches. They do not authenticate a file or establish that progression was earned. The project controls network authorization, provenance, transport and replay policy.

Run `UnrealExtendedSQL.Session.Bundles`, `UnrealExtendedSQL.World.ScopedReferences`, `UnrealExtendedSQL.World.LinkedPlayerUpgrade`, `UnrealExtendedSQL.World.DeclarativeCopy`, `UnrealExtendedSQL.World.CheckArchive` and `UnrealExtendedSQL.World.PlayerProfile` in the [independent test host](Tests/Host). These tests create synthetic files in temporary folders.
