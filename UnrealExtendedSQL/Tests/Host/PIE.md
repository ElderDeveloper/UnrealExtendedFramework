# Inspect Play In Editor

Open **Tools → Extended SQL → PIE inspector**. Start Play In Editor in the same editor process. Choose **Refresh sessions and costs** and select an instance and profile. A game must have opened the profile through `UESQLSubsystem` for it to appear.

## Compare world state

For a running timeline, choose **Start history** after selecting the session. The [live change history](../../Subscriptions.md#change-history) follows the configured resident and tracked tables. Snapshots below also support queries on tables outside that set.

1. Choose **Capture A**. The writer copies the committed world between groups. The snapshot keeps its own catalog, source, world revision and catalog generation. A session accepts one pending capture at a time.
2. Change the world and choose **Capture B**. To inspect a saved copy instead, browse to a standalone `.db` file and choose **Load save A** or **Load save B**. This also works outside play. Files without managed metadata appear as unversioned. Use a copy within the image limit, which defaults to 64 MiB.
3. Enter one bounded SELECT and choose **Read and compare**. Use a unique sort order such as `SELECT id, credits FROM wallet ORDER BY id` in Expedition. A single snapshot shows rows. Two snapshots show up to 50 differing positions in result order. Text previews stop at 128 characters and blobs show their byte count. Comparisons use the complete typed values.

Refresh the selected session to inspect current queue depth and limits. The slow read list ranks the ten highest totals over the last minute, using up to 1,024 recent samples. It includes call counts, failures, peak time and peak instruction count.

## Test a catalog edit

Select the PIE authority and browse to a separately built catalog in DELETE journal mode with no sidecars. Choose **Apply catalog to selected PIE**. The writer checks the candidate before detaching the old catalog. The next update publishes resident changes and the new catalog generation together. Earlier captures and other worlds keep their original data.

This path accepts value changes on STRICT tables with primary keys. Schema, key sets, application ID and database version must match. Reopen to apply incompatible changes or to upgrade a managed save. Packaged games keep their catalog until close.

The [host automation](README.md) includes `UnrealExtendedSQL.PIE.Isolation` for two running instances and `UnrealExtendedSQL.Editor.PlayInspector` for the Slate save comparison.
