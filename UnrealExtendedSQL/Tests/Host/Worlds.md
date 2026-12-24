# Prepare a world from a release

The [world API](../../Source/ExtendedSQL/Public/ESQLWorld.h) builds a new standalone SQLite file at a loading barrier. Pass an empty source path to start a game. For an upgrade, pass the absolute path of a closed, verified database. A running writer or a pending recovery journal prevents inspection. Recover a crashed writer through the normal file owner first. Use a unique temporary destination in the slot's directory.

```cpp
#include "ESQLWorld.h"

FESQLWorldPlan Plan;
Plan.ProfileId = TEXT("expedition");
Plan.Players.Add(TEXT("ada"));
auto& First = Plan.Releases.AddDefaulted_GetRef();
First.Version = 1;
First.Schema = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,score INTEGER NOT NULL) STRICT;");
First.PlayerSeed = TEXT("INSERT INTO pilot(id,score) VALUES(:player,0);");

auto& Next = Plan.Releases.AddDefaulted_GetRef();
Next.Version = 2;
Next.Schema = TEXT("CREATE TABLE pilot(score INTEGER NOT NULL,id TEXT PRIMARY KEY,")
              TEXT("bonus INTEGER NOT NULL DEFAULT 1) STRICT;");
Next.PlayerSeed = TEXT("INSERT INTO pilot(id,score) VALUES(:player,0);");
Next.MigrationName = TEXT("0002_bonus.sql");
Next.Migration = TEXT("UPDATE pilot SET bonus=2 WHERE score>=100;");

FESQLUpgradeReport Report;
FESQLResult Result = FESQLWorld::Prepare(Plan, SourcePath, CandidatePath, Report);
```

Keep every release in ascending order starting at version 1. Each descriptor contains a complete schema. Name tables and columns in lower snake case. Any other name is refused when the world is made, because later opens could not read it. Set `OldestSupportedVersion` to the first file version the game accepts. A new world starts at the latest schema. Every upgrade runs the intervening releases in order. On success, have the generation owner verify the candidate and publish it. On failure, retain the source and inspect `Result.Message` and `Report.Unresolved`. A source that changed after its last normal close returns `Damaged`. Pass `true` as the final argument only for a restore. This advances the request epoch.

## Release discipline

- Freeze each release's inputs and record `FESQLWorld::Checksum(Release)` in `ExpectedChecksum` alongside the release. An optional pin detects edits even in a fresh game. Every existing world also verifies its stored step names and checksums. A mismatch blocks the upgrade. Use a new version for changed SQL, references or rules.
- Column names control the copy. New columns use their defaults, generated fields recompute and `Report.RemovedColumns` names dropped fields. By default, every source table and row count must survive. [Declarative copy rules](../../Persistence.md) support renames, computed values and explicit row filters with a preview. For a manual conversion before destination constraints, start a migration with `-- copies: progress` on its own line and copy that table from `old.progress`. Migrations can use temporary tables. The runner owns the transaction and blocks access to the catalog during migration.
- `WorldSeed` runs after repair at every open. `PlayerSeed` binds `:player` once per new authenticated player listed in `Players`. Begin seed statements with `INSERT INTO` and use a targeted `ON CONFLICT(id) DO NOTHING` where rows might exist. Supply `CheckSql` as a validation query returning zero rows on success.
- This Win64 path uses trusted project SQL and private in-memory images. Supply the release strings and resolved paths from the project. Default inspection and catalog limits are 64 MiB per input. Allow additional memory for the intermediate and destination images. A source file must hold exactly the project tables of its own release. Its indexes, triggers and views are never copied, because the new world is built from the release alone. A source file is checked on a private copy. The memory and work that its own CHECK constraints and generated columns may ask for are bounded by the size of the file.

## Catalog repair

Use `Plan.CatalogPath` for the immutable catalog. Each release supplies its current `References` and the new `Renames` introduced in that release. The runner resolves rename chains. Old IDs cannot appear as current definitions. A missing target on a saved row blocks publication and reports its table, field and ID. Explicitly removed definitions can use `Clear` for a nullable field, `Drop` to discard the row or `Keep` for history. The default is `Fail`.

```cpp
FESQLReference Ref;
Ref.Table = TEXT("progress");
Ref.Column = TEXT("mission");
Ref.CatalogTable = TEXT("mission");
Ref.WhenRemoved = EESQLRemoved::Drop;
Ref.MaxOnCollision.Add(TEXT("stars"));
Release.References.Add(Ref);
Release.Renames.Add({TEXT("mission"), TEXT("south"), TEXT("north")});
Release.Renames.Add({TEXT("mission"), TEXT("retired"), {}});
```

This API rewrites direct text IDs. Use it with a stable catalog key such as `mission.id`. A reference can be one component of a composite world primary key. Two rows that agree in every other field merge on their own. Any other collision fails unless the reference explicitly names the columns to merge by maximum. Other payload fields must agree. List every world column that holds a catalog ID, including both sides of a foreign key between two world tables. A key with `ON UPDATE CASCADE` follows its owner without being listed. The order does not matter, because keys are checked on the finished image. A merge is refused while other rows still belong to a row it would remove. Use explicit migration SQL for nested JSON, conditional references, embedded keys and other merge rules.

Run `UnrealExtendedSQL.World.ReleaseUpgrade` and `UnrealExtendedSQL.World.RepairReferences` in the independent host. The [tests](../../Source/ExtendedSQL/Private/Tests/ESQLWorldTests.cpp) generate three synthetic release files, exercise a skipped version and inspect the saved data in a separate connection.
