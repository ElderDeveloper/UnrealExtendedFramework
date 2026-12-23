# SQL workbench tools

The editor APIs live in the Win64 `ExtendedSQLEditor` module. Use an Editor Utility Blueprint or add the module to an editor target. Open **Tools → Extended SQL**, choose a source directory with a `profile.json`, then open or refresh the project. See [authoring](Tools/README.md) for the input format.

## Set up a project

1. Open **Tools → Extended SQL → New SQL project** and enter a unique lowercase profile ID such as `sample_data`. Keep **Save changes between launches** for a durable world or disable it for a memory world.
2. Leave **Build and configure packaging** checked to register the source folder, refresh all configured catalogs and set up UFS staging. Choose **Review project**, check the paths and confirm creation. With packaging disabled, follow the manual steps below before play.
3. In a game Blueprint call **Open SQL Durable Profile** with slot `main` or **Open SQL Memory Profile**, using the profile ID from setup. Run `read_counter` with text input `id` set to `example`. The first read returns the label `Example` and value 0. Execute `increment_counter` with the same input, then read again after success. The world seed preserves an existing counter when reopening a durable slot.

The starter has nine editable files in `Database/<id>`, including the catalog and world schemas, one catalog row, a world seed and the two [named operations](Flow.md). Check in the source and the packaging settings. Setup rejects conflicting profile IDs and preserves existing work. If configuration fails after creation, fix the reported issue and repeat setup with identical options to reuse unchanged starter files.

For an Editor Utility Blueprint use **Set Up SQL Project**. Leave **Preview** enabled to inspect the file list and instructions, then call again with it disabled to apply. In an editor module include `ESQLSetup.h` and use the same two calls.

```cpp
FESQLSetupResult Result;
FString Error;
const FString Id = TEXT("sample_data");
if (!UESQLSetupLibrary::SetupSQLProject(Id, Result, Error)) return;
// After reviewing Result.Files, create a durable world and configure staging.
const bool bCreated = UESQLSetupLibrary::SetupSQLProject(Id, Result, Error, true, true, false);
```

## Build a runtime bundle

1. Add each trusted source folder under **Project Settings → Extended Framework → Extended SQL Cooking → Source Directories**. Use a unique profile ID per folder.
2. Run **Configure SQL Catalog Staging** once from an Editor Utility. It validates and builds the published sources, enables automatic startup and cook generation, and adds one UFS entry per profile. Save the two config files in source control. Rerun after adding profiles. Remove obsolete staging entries when retiring profiles.
3. Reopen the editor or cook from a clean checkout. Use **Build SQL Catalogs** to refresh immediately after publishing. **Validate SQL Cook Profiles** remains a read-only asset preview.

For example, the following project settings enable automatic builds for the Expedition fixture. UAT reads staging rules before launching a cooker, so these settings must already be present on the build machine.

`Config/DefaultEditor.ini`

```ini
[/Script/ExtendedSQLEditor.ESQLCookSettings]
+SourceDirectories=Database/Expedition
bBuildCatalogs=True
bScanText=True
```

`Config/DefaultGame.ini`

```ini
[/Script/UnrealEd.ProjectPackagingSettings]
+DirectoriesToAlwaysStageAsUFS=(Path="ExtendedSQLGenerated/expedition")
```

The corresponding editor calls are

```cpp
#include "ESQLCook.h"

TArray<FString> Notes;
FString Error;
const bool bConfigured = UESQLCookLibrary::ConfigureSQLCatalogStaging(Notes, Error);
TArray<FName> Packages;
const bool bReady = bConfigured && UESQLCookLibrary::BuildSQLCatalogs(Packages, Notes, Error, true);
```

Keep `Content/ExtendedSQLGenerated/<id>` exclusively for generated files. The builder opens an isolated workspace, checks declared asset references, rechecks the published revision and compares output bytes. An unchanged generation retains its timestamps. A conflicting profile ID, missing staging rule at cook, unexpected file or source change during generation produces an error. Draft edits, benchmark fixtures and live world saves stay out of the bundle.

### Deployment and recovery

Each profile has a root `Manifest.json` pointing at a complete `g_<16 hex digits>` subdirectory. The builder verifies a fresh generation before atomically replacing the manifest. The previous generation stays active until that switch. A damaged generated file triggers a fresh generation. Legacy flat bundles remain readable and move to this layout on the next build.

If interrupted, rerun **Build SQL Catalogs** before packaging. A lock and recovery journal live in a sibling `.publish-<id>` directory outside that profile's staging rule. Recovery checks which manifest is active and removes only recorded inactive files with matching hashes. A program that still reads the previous generation does not stop a build. The new generation is active at once, `stage_catalog` names the old one in `waiting`, and a later build removes it. Do not package while such a program runs, because the old files would be staged too. If the marker or those files changed unexpectedly, inspect and preserve the changes before retrying. Keep staging entries scoped to individual profiles and avoid concurrent packaging during a rebuild.

### Runtime access

The active generation contains `Catalog.db`, `World.sql`, `seed.sql`, `profile.json` and a `contracts.txt` allowlist with up to 256 query and command pairs. A generated profile has an attached read-only catalog and defaults to a memory world when the source declares only a catalog. The contract JSON ID remains the caller-facing name. A [hand-authored bundle](Bundles.md) with `Content/SQL/<id>/world.sql` takes precedence. Avoid reusing an ID for both.

Use **Open SQL Memory Profile** with the profile ID in the game Blueprint, then execute the named queries. For persistent storage use **Open SQL Durable Profile** on the game instance's SQL subsystem and provide a separate slot ID. Follow the [managed seed rules](Bundles.md#build-a-bundle) for durable worlds. Existing slots keep their saves and use the project's normal migration process.

```cpp
#include "ESQLSubsystem.h"

UESQLSubsystem* SQL = GameInstance->GetSubsystem<UESQLSubsystem>();
const FESQLResult Opened = SQL->OpenMemoryProfile(TEXT("expedition"));
if (Opened.IsSuccess())
{
    TSharedPtr<FESQLSession> Session = SQL->FindSession(TEXT("expedition"));
    // The list_missions query is registered on this session.
}
```

## Profile and balance a table

Choose **Profile / suggest types** and optionally enter a low-cardinality group column such as `tier`. Select **Profile full draft and compare with base**. The report covers all pages of the current draft, including edits, with the last synchronized values in `baseline`. Counts include non-null, null, distinct and repeated values. A numeric column gets minimum, maximum, mean, median, equal-width histogram counts and outliers beyond 1.5 interquartile ranges from the two quartiles. The report includes at most 50 example outlier keys per column and up to 200 categories per group column.

**Profile SQL Table** returns typed summaries plus the complete JSON report. The same call in C++ uses the directories from a successfully initialized `FESQLWorkbench`.

```cpp
#include "ESQLStudio.h"
#include "ESQLWorkbench.h"

TArray<FESQLColumnStats> Columns;
FString Report, Error;
const bool bOK = UESQLStudioLibrary::ProfileSQLTable(Bench.GetSourceDirectory(),
    Bench.GetWorkDirectory(), TEXT("mission"), TEXT(""), 10, Columns, Report, Error);
```

## Review column suggestions

In **Extended SQL Workbench** project settings, add ordered rules using case-sensitive glob patterns. The first match wins. The optional built-in rules recognize `*_class_ref`, `*_class_path`, `*_asset_path`, `*_ref`, `*_json`, `*_tag` and `display_name`. Existing descriptors, primary keys, foreign keys and non-text fields are skipped. For example, use the following rules.

| Pattern | Kind | Bound |
| --- | --- | --- |
| `legacy_*` | `ignore` | |
| `*_icon` | `asset` | `/Script/Engine.Texture2D` |
| `*_actor` | `class` | `/Script/Engine.Actor` |
| `title` | `localized` | `Catalog` |
| `*_mode` | `enum` | Loaded Unreal enum path |
| `*_tag` | `tag` | Optional gameplay tag root |
| `*_data` | `json` | |

In **Profile / suggest types**, inspect the descriptor JSON and check the desired fields. **Add selected types to draft** creates an undoable metadata edit. Review and publish through the normal workbench. A changed draft, source or proposal invalidates a review. Blueprint nodes **Suggest SQL Columns** and **Apply SQL Suggestions** correspond to `UESQLStudioLibrary::SuggestSQLColumns` and `ApplySQLSuggestions`. Pass the review token and selected column names from the first call to the second.

## Custom row and table panels

Create an Editor Utility Widget Blueprint derived from `UESQLTablePanel`, or subclass it in C++. Register a profile/table pair under **Extended SQL Workbench → Panels**. Use **Register SQL Panels** and **Unregister SQL Panels** (`UESQLStudioLibrary`) for a session-only override.

The table toolbar shows **Table panel** and keyed rows show **Row panel** when registered. In Construct or `NativeConstruct`, read `Snapshot`, `SQLTable`, `SQLColumns` and `SelectedRow`. The index is relative to the entire snapshot, with -1 for a table panel. Use `Snapshot->GetCell` to fetch exact values. **Save SQL Cell** takes a row index, column, cell type and text representation. Use `integer`, `real`, `text`, `blob` (hex) or `null` (empty). A row panel can edit its selected row. A table panel can edit any keyed row. Key changes and stale revisions are rejected. One successful edit closes the panel and refreshes the grid, with undo, validation and publication handled by the ordinary workbench.

Run `python -B -m unittest discover -s Tools -p test_esql_studio.py` and the Unreal automation test `UnrealExtendedSQL.Editor.Studio` for regression coverage.
