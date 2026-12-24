# Release checks and reference tools

Use the `ExtendedSQLEditor` module in editor targets. All operations below are callable from C++ and Editor Utility Blueprints. They are synchronous. Use trusted project SQL and closed test files. The catalog tools use the same Win64 engine Python installation as the Workbench.

## Review a save schema

Use **Propose SQL Release** (`UESQLReleaseLibrary::ProposeSQLRelease`) to compare a complete, proposed world schema against the last release in an `FESQLWorldPlan`. This returns both fingerprints and a copy of the plan. The fingerprint ignores comments and spacing between SQL tokens and preserves case and quoted values. It is a conservative change detector. The runtime still checks the exact frozen release checksum.

If the fingerprint changes, the proposal appends one numbered release and copies the seeds, catalog references and project checks. Matching columns use the runtime's automatic copy. The new release starts with empty migration SQL, copy rules and renames. The node tests a fresh world and returns errors such as a seed using a missing column. Review any dropped columns, add explicit rules for renamed or transformed fields, then update the proposed release's expected checksum with **SQL Release Checksum**. Keep the earlier releases intact. No file changes until your project adopts the proposal.

## Check archived worlds and player exports

Under **Project Settings → Extended SQL Release Checks**, add a suite. The same `FESQLReleaseSuite` is the input to **Check SQL Release Suite** (`UESQLReleaseLibrary::CheckSQLReleaseSuite`).

| Setting | Value |
| --- | --- |
| Plan File | Trusted [archive commandlet plan](Persistence.md#check-archived-saves). Use the exact C++ property names. |
| Schema File | Optional complete current schema. Leave empty to check the frozen plan as written. |
| Archive Directory | A private folder of closed world fixtures. Keep working saves elsewhere. |
| Extension | World filename extension without a dot, default `db`. |
| Player Id and Player Tables | Set both to test portable `.player` exports for this owner. Use separate suites and folders for different owners. |
| Require Pairs | Require a matching export for every world and vice versa, such as `slot.db` and `slot.db.player`. |

Suite paths and the plan's catalog path can be absolute or relative to the project directory. Restart the editor after adding suites or changing the polling interval. On startup and when a monitored file is added, removed or changes size or modification time, the editor checks the proposed plan and logs the results under `LogESQLReleases`. Polling defaults to 15 seconds. Zero runs only on startup. An empty suite list disables automatic checks. Run the node explicitly after tools which preserve file times and sizes. Large archives can pause the editor, so keep the automatic set small.

The review lists world and player results separately. Players are imported on a private copy of their paired world with replacement enabled. With optional pairing, standalone exports use a fresh world. The world suite still requires at least one archived world. Set `bUpgradePlayerProfiles` on the plan and provide the corresponding version ranges in `PlayerTables` to check older layouts. Missing or unreadable required pairs fail the suite. Tests do not replace archived files.

**Uncovered** lists migration SQL steps and copy rules that no successful archived world exercised, plus renames and removals that no successful save or player import matched. Rename coverage includes intermediate IDs in a chain. Use the hints to select additional fixtures. Keep rules required by shipped saves.

## Pick a row with the Workbench closed

Register the folder containing `profile.json` in **Project Settings → Extended SQL Cooking → Source Directories**. The Details picker, Blueprint pins and **Get SQL Row Choices** (`UESQLReferenceLibrary::GetSQLRowChoices`) use the selected draft for an open profile. Otherwise the editor reads registered source files directly without creating a working database. It caches the result until another lookup sees a file added, removed or changed in size or modification time. Specify the profile ID to disambiguate projects with multiple catalogs.

```cpp
#include "ESQLReferenceLibrary.h"

TArray<FESQLRowRef> Rows;
TArray<FString> Titles, Locations;
FString Error;
if (UESQLReferenceLibrary::GetSQLRowChoices(TEXT("example"), TEXT("part"), {}, Rows, Titles, Error)
    && !Rows.IsEmpty())
{
    UESQLReferenceLibrary::FindSQLDeepReferences(Rows[0], Locations, Error);
}
```

## Find references and repair moved assets

**Find SQL Deep References** and the Workbench's **Find references** combine foreign keys, saved asset registry entries and [declared links](DesignTools.md). For example, declaring `{"column":"traits","target":"part","path":"items[*].id"}` in the source table's `relationships` array yields locations such as `recipe['kit'].traits.items[1].id`. Dynamic strings are outside the index. A saved asset lists the rows chosen on itself, its components and other objects stored inside it. A map also lists those of its level Blueprint. Assets saved before this was indexed need one more save.

1. Pass full object paths such as `/Game/Old.Old` and `/Game/New.New` to **Preview SQL Asset Repair** (`UESQLReferenceLibrary::PreviewSQLAssetRepair`). This scans open and registered profiles, initializing any missing local workspaces. Each returned review identifies one profile and the exact draft cells and JSON locations affected.
2. Review the hits and call **Apply SQL Asset Repair** (`UESQLReferenceLibrary::ApplySQLAssetRepair`) once per approved profile. A change to the draft, working database or tracked input invalidates its review. Each profile uses the validated paste path as one undoable draft action. Profiles are independent.
3. To revert before any further edits, pass the review and returned `UndoRevision` to **Undo SQL Asset Repair** (`UESQLReferenceLibrary::UndoSQLAssetRepair`). You can also open that profile in the Workbench, refresh the page and use **Undo** or preview the diff and sync as usual. Automatic asset moves continue to repair tracked local drafts. Moves that arrive together, such as a moved folder, become one draft action and one undo step. Use explicit preview for other registered profiles.

Repair recognizes exact object, package and generated class paths in declared asset, class and JSON columns, including nested arrays. It preserves unrelated JSON spelling, numbers and whitespace. Substrings, JSON property names and unrelated text columns stay intact. A changed primary key requires an explicit key migration.
