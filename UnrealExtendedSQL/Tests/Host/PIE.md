# Inspect Play In Editor

Open **Extended Framework → SQL → SQL Workbench → PIE Inspector** and start Play In Editor in the same editor process. Every session that a game opens through `UESQLSubsystem` appears under **Live** by itself, with its role: the server, each client or a standalone game. The replica that a guest receives through `AESQLChannel` appears too. Native code can show a session of its own with `UESQLSubsystem::ShowPlaySession`.

- **Rows** shows the first 200 rows of a table and follows each commit. A search reads the whole table within the session's read budget.
- **Changes** records up to 1,024 row changes with their old and new values. The [change history](../../Subscriptions.md#change-history) follows the configured resident and tracked tables.
- **Costs** ranks the reads of the last minute by total time, from up to 1,024 recent samples. The inspector's own reads are not counted.

The panel at the side shows role, profile, revision, queue depth and catalog.

## Compare copies

1. Choose **Capture A**. The writer copies the committed world between groups. The copy keeps its own catalog, source, world revision and catalog generation. A session accepts one pending capture at a time.
2. Change the world and choose **Capture B**. Under **Compare copies** each side can also be the current draft, a standalone `.db` file or a support report. This works outside play. Files without managed metadata show no revision. Use a copy within the image limit, which defaults to 64 MiB.
3. **Tables** lists every table with its added, removed and changed rows. Choose a table and a row to see both values of every column. Rows are matched by their primary key, or as a whole when the two sides have no common key. The plugin's own `esql_` tables are left out.
4. **SQL** runs one bounded SELECT on both copies and shows up to 50 differing positions in result order. Use a unique sort order such as `SELECT id, credits FROM wallet ORDER BY id`.

Comparisons use the complete typed values. The HTML editor compares two files in the same way. `FESQLInspection::Compare` gives native code the same result.

## Test a catalog edit

Select the server under **Live** and choose **Apply catalog…**. **Current draft** takes the catalog with all unpublished changes. **Catalog file…** takes a separately built catalog in DELETE journal mode with no sidecars. The writer checks the candidate before detaching the old catalog. The next update publishes resident changes and the new catalog generation together. Earlier captures and other worlds keep their original data.

This path accepts value changes on STRICT tables with primary keys. Schema, key sets, application ID and database version must match. Reopen to apply incompatible changes or to upgrade a managed save. Packaged games keep their catalog until close.

The [host automation](README.md) includes `UnrealExtendedSQL.PIE.Isolation` for two running instances, `UnrealExtendedSQL.Window.Inspector.LiveGame` for the window beside a running host and guest, and `UnrealExtendedSQL.Window.Inspector.Copies` for the comparison.
