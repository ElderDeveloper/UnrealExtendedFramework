# Unreal Extended SQL

Unreal Extended SQL is an experimental UE 5.6.1 plugin for Win64. It is disabled by default. The [independent host](Tests/Host/README.md) uses synthetic fixtures. Win64 test results cover [storage and process loss](Tests/Results/UE5.6.1-Win64.json), [the Blueprint sample and source workflows](Tests/Results/UE5.6.1-Win64-M02.json), [schema and property editing](Tests/Results/UE5.6.1-Win64-M03.json), [query tools and live reads](Tests/Results/UE5.6.1-Win64-M04.json), [durable worlds](Tests/Results/UE5.6.1-Win64-M05.json) and [server-authoritative co-op](Tests/Results/UE5.6.1-Win64-M06.json).

## Reuse in another project

To start from an empty project, [set up a profile](Studio.md#set-up-a-project), [generate typed calls](Generation.md) and [validate usage before packaging](Generation.md#before-packaging). The editor tools are available to C++ editor modules and Editor Utility Blueprints. Generated calls and gameplay APIs run in packaged projects.

Follow the [content-only Blueprint and C++ examples](Samples/README.md) for setup, staged files, upgrades and extension APIs. The [release runner](Tests/Release.md) builds disposable projects, compares clean candidate reports and describes recovery and rollback. Use [catalog packs](Packs.md) at the load barrier and keep [support reports](Tests/Host/Reports.md) disabled until a project explicitly authorizes them.

| Task | Blueprint | C++ |
|---|---|---|
| [Create a starter profile and staging settings](Studio.md#set-up-a-project) | Set Up SQL Project | `UESQLSetupLibrary::SetupSQLProject` |
| [Expose typed query and command pins](Generation.md#blueprint-graphs) | Generated menu, Refresh SQL Nodes | `UESQLCodegen::RefreshSQLNodes` |
| [Generate reflected arguments, rows and calls](Generation.md#c-and-editor-utilities) | Preview SQL Header, Generate SQL Header | `UESQLCodegen::GenerateSQLHeader` |
| [Check profiles, Blueprint assets and struct bindings](Generation.md#before-packaging) | Validate SQL Usage, Check SQL Struct | `UESQLCodegen::ValidateSQLUsage` |
| [Map collections and nested fields](Mapping.md#collections-and-nested-fields) | Map SQL Row to Struct, Bind SQL Struct | `UESQLMapping` |
| [Discover source tables](QueriesAndSaves.md#discover-read-dependencies) | Get SQL Query Dependencies, Automatic Dependencies | `FESQLSession::GetQueryDependencies` |
| [Stream paged reads](QueriesAndSaves.md#read-pages) | Read SQL Pages, Request Next SQL Page | `UESQLReadPages::ReadPages` |
| [Budget game-thread delivery](QueriesAndSaves.md#limit-callback-work) | Set SQL Delivery Budget | `FESQLSession::SetDeliveryBudget` |
| [Process guest checkpoints on a worker](GuestCheckpoints.md) | Request Guest Checkpoint, Find Latest Guest Checkpoint Async | `UESQLAttachmentComponent` in `ExtendedSQLNet` |
| [Retry guarded transactions with typed results](QueriesAndSaves.md#retry-a-transaction) | Get SQL Receipt Scope, Execute Replayable SQL Transaction | `UESQLReceipt::Submit` |
| [Drain frame writes at save boundaries](QueriesAndSaves.md#synchronize-frame-writes) | Request SQL Checkpoint, Switch SQL Save, Close SQL Profile | `FESQLSession::SaveSlot`, `Suspend`, `Close` |
| [Pair SQL and SaveGame data](QueriesAndSaves.md#pair-a-savegame-with-sql) | Paired Save Game, Load Paired SQL Save | `FESQLSession::SaveGameSlot`, `UESQLCheckpointSubsystem::LoadPairedSQLSave` |
| [Recover failed timed jobs](JobRecovery.md) | Get Failed SQL Jobs, Retry Failed SQL Job, Discard Failed SQL Job | `UESQLJobQueue` |
| [Publish a complete catalog generation](Studio.md#deployment-and-recovery) | Build SQL Catalogs | `UESQLCookLibrary` |
| [Subscribe to commits](Subscriptions.md) | Watch All SQL Changes, Watch SQL Table, Row or List | `FESQLSession::WatchAll`, `WatchTable`, `WatchRow`, `WatchList` |
| [Track a large table without caching it](Subscriptions.md) | Open SQL Memory Profile with `tracked` configured | `FESQLProfile::Tracked` |
| [Refresh a query on changes](Subscriptions.md#refresh-a-named-query) | Watch Named SQL Query | `FESQLReactiveQuery::Subscribe` |
| [Run a checked write](Subscriptions.md#trigger-a-change-from-blueprint) | Execute Named SQL Command | `FESQLSession::WriteNamed` |
| [Inspect previous and current values](Subscriptions.md#change-history) | Set SQL History Capacity, Get SQL Change History | `FESQLSession::SetHistoryCapacity`, `GetHistory` |
| [Stream an object, class or column](Assets.md) | Load SQL Asset, Preload SQL Asset Column | `UESQLAssetSubsystem::Request`, `PreloadColumn` |
| [Include SQL references in the cook](Cooking.md) | Validate SQL Cook Profiles in an Editor Utility | `UESQLCookLibrary::ValidateCookProfiles` |
| [Open a persistent bundle](Bundles.md) | Open SQL Durable Profile, Close SQL Profile | `UESQLSubsystem::OpenDurableProfile` |
| [Apply and override defaults](Gameplay.md#settings) | Apply SQL Config Defaults, Get SQL Config, Set SQL Config Value, Watch SQL Config Changes | `UESQLSettings` |
| [Commit several commands together](Gameplay.md#atomic-batches) | Execute Atomic SQL Batch | `FESQLSession::WriteBatch` |
| [Resume an event reader](Gameplay.md#event-readers) | Consume SQL Events, Confirm SQL Page | `FESQLEventConsumer::Subscribe` |
| [Preserve localized text](Gameplay.md#localized-text) | Make Localized SQL Text, Serialize SQL Text, Read SQL Text | `UESQLText` |
| [Upgrade save schemas](Persistence.md#preview-a-migration) | Preview SQL Upgrade, Prepare SQL World | `FESQLRelease::CopyRules`, `FESQLWorld::Prepare` |
| [Check old saves](Persistence.md#check-archived-saves) | Check SQL Save Archive | `UESQLPersistenceLibrary::CheckSQLSaveArchive` |
| [Move player data between worlds](Persistence.md) | Export / Import SQL Player Profile | `UESQLPersistenceLibrary` |
| [Filter a row picker](DesignTools.md) | Details and Blueprint pins, Get Filtered Rows | `ESQLFilterColumn`, `ESQLFilterJsonPath`, `ESQLFilterValue` |
| [Compare seeded simulations](DesignTools.md) | Run SQL Simulation in an Editor Utility | `UESQLSimulation`, `UESQLDesignLibrary` |
| [Validate relationships](DesignTools.md) | Validate SQL Relationships in an Editor Utility | `FESQLRelationshipRule`, `UESQLDesignLibrary` |
| [Transfer on-demand attachments](Attachments.md) | Upload Attachment, Download Attachment | `UESQLAttachmentComponent` in `ExtendedSQLNet` |
| [Map SQL rows and bind project structs](Mapping.md) | Map SQL Row to Struct, Map SQL Rows to Struct Array, Bind SQL Struct | `UESQLMapping` |
| [Pool prepared statements](Caching.md) | Configure SQL Caches, Get SQL Cache Stats | `FESQLSession::ConfigureCaches` |
| [Share named query results](Caching.md#query-results) | Read Cached SQL Query, Clear SQL Query Cache | `FESQLSession::ReadCached` |
| [Manage scoped asset retention](Assets.md#retention-and-load-priority) | Configure SQL Asset Scope, Set SQL Asset Pinned, Evict SQL Asset | `UESQLAssetSubsystem` |
| [Browse saves and schedule checkpoints](Checkpoints.md) | List SQL Save Slots, Configure SQL Checkpoints, Request SQL Checkpoint | `UESQLCheckpointSubsystem` |
| [Transform the private save copy](Checkpoints.md#change-data-only-in-the-saved-copy) | Transform commands on Make ESQL Checkpoint Options | `FESQLSlot::Transform` |
| [Replay persistent random choices](Checkpoints.md) | Get or Create SQL Random Decision | `UESQLDecision::Request` |
| [Build and stage catalogs](Studio.md#build-a-runtime-bundle) | Configure SQL Catalog Staging, Build SQL Catalogs | `UESQLCookLibrary` |
| [Profile and balance tables](Studio.md) | Profile SQL Table | `UESQLStudioLibrary::ProfileSQLTable` |
| [Open and edit any SQLite file](Studio.md#open-any-sqlite-file) | **Extended Framework → SQL → SQL Workbench → Open .db** | |
| [Customize row and table panels](Studio.md) | Register SQL Panels, Save SQL Cell | `UESQLTablePanel` |
| [Suggest column types](Studio.md) | Suggest SQL Columns, Apply SQL Suggestions | `UESQLStudioLibrary`, `FESQLColumnRule` |
| [Diagnose multiplayer catalog mismatches](Compatibility.md) | Fingerprint SQL Tables, Compare SQL Tables, On Catalog Mismatch | `UESQLCompatibility` in `ExtendedSQLNet` |
| [Check prerequisites and return typed rows](Flow.md) | Execute SQL Transaction, Make ESQL Precondition | `FESQLSession::WriteBatch`, `WriteNamed` |
| [Patch stored objects](Flow.md#merge-a-json-object) | Patch SQL JSON | `FESQLSession::PatchJSON` |
| [Combine writes after actor ticks](Flow.md#preconditions-and-frame-batching) | Join SQL Frame Transaction | `UESQLFrameWriter::Enqueue` |
| [Trace queueing and callbacks](Flow.md#profile-sql-activity) | Set SQL Profiling, Get SQL Trace Sample | `FESQLSession::SetProfiling` |
| [Route and count events](Flow.md#route-events-and-count-milestones) | Consume SQL Events, Count SQL Events | `FESQLEventConsumer`, `UESQLCountEvents` |
| [Schedule persistent work](Flow.md#schedule-persistent-jobs) | Run SQL Job Queue, Enqueue SQL Job | `UESQLJobQueue` |
| [Switch a live world](Persistence.md) | Switch SQL Save | `UESQLSubsystem::SwitchSQLSave` |
| [Upgrade player data and include linked rows](Persistence.md) | Upgrade SQL Player Profile, Preview SQL Player Import | `UESQLPersistenceLibrary`, `FESQLPlayerTable` |
| [Migrate conditional and embedded IDs](Persistence.md) | Prepare SQL World with scoped references | `FESQLWorld::Prepare` |
| [Compare schemas, indexes, triggers and data](Compatibility.md) | Fingerprint SQL Catalog, Compare SQL Tables | `UESQLCompatibility` |
| [Propose format changes and test paired archives](EditorAutomation.md) | Propose SQL Release, Check SQL Release Suite | `UESQLReleaseLibrary` |
| [Pick rows and repair references](EditorAutomation.md) | Get SQL Row Choices, Find SQL Deep References, Preview / Apply / Undo SQL Asset Repair | `UESQLReferenceLibrary` |

The [Win64 toolkit report](Tests/Results/UE5.6.1-Win64-Toolkit.json) covers generated C++ and Blueprint calls, usage checks, starter deployment, streaming, paired saves, typed receipts, failed job recovery, guest checkpoints and the packaged catalog.

The [checked write and event guide](Flow.md) includes the SQL schemas, C++ examples and Blueprint node names. Use [the persistence guide](Persistence.md) for portable profiles and [the editor guide](EditorAutomation.md) for release tests and repairs. The [Win64 acceptance report](Tests/Results/UE5.6.1-Win64-Flow.json) covers the Blueprint transaction, reloaded jobs and milestones, guest checkpoints and schema diagnostics.

The [UE 5.6.1 Win64 verification report](Tests/Results/UE5.6.1-Win64-Reuse.json) covers Blueprint conversion, the generated Shipping bundle, cache reuse, checkpoint recovery and table mismatches over loopback. Workbench tools use Editor Utility Blueprints. Runtime caches, scheduling and automatic catalog builds are opt-in.

For an end-to-end example, [run a purchase and resume its event reader](Gameplay.md) using the [campaign bundle](Samples/BlankSQL/Content/SQL/campaign). The [Win64 verification report](Tests/Results/UE5.6.1-Win64-Gameplay.json) covers the editor, packaged player transfer and four multiplayer attachment scenarios.

Try the [market profile](Samples/BlankSQL/Content/SQL/market) with **Open SQL Memory Profile**. The [UE 5.6.1 Win64 results](Tests/Results/UE5.6.1-Win64-Subscriptions.json) cover the Blueprint graph, runtime subscriptions, change history, automatic cooking and loading a class from a packaged SQL result.

## Try Expedition

Follow the [host instructions](Tests/Host/README.md) to generate the Blueprint and package the example from text. Run the game with `-ESQLPlay`. It lists missions through a named query. Press **B** to unlock Pathfinder and save. A second launch with the same user directory restores the snapshot.

The [profile](Tests/Host/Database/Expedition/profile.json) declares the owner of each table. The [mission query](Tests/Host/Database/Expedition/queries/list_missions.sql) and its [contract](Tests/Host/Database/Expedition/queries/list_missions.contract.json) declare typed inputs and output aliases. The host registers both texts with `LoadContract`, calls `ReadNamed` in C++ and binds the same parameter to **Read Named Query** in the generated Blueprint. The [checked command](Tests/Host/Database/Expedition/commands/buy_perk.sql) debits the wallet and inserts the perk in one savepoint. It requires exactly one changed row at each step. The sample sends two purchases before either reply and requires one refusal. It writes a single new snapshot with `CopyTo` and restores into memory through `SnapshotPath`.

## Edit a catalog

Open **Extended Framework → SQL → SQL Workbench** in the Editor. Use **File → Open SQL project…** to select a directory containing `profile.json`. The window starts with the last project, or with `Database/Expedition`. Each editor action asks the authoring tool, one process of the engine's bundled Win64 Python that starts with the first action and ends with the editor. It locks files only while it works on an action. If it stops, the next action starts it again. After a second the editor shows a progress window with **Cancel**, which stops the tool. Publication, recovery and project setup cannot be cancelled. The game needs only staged data and the runtime module.

1. Choose a table, select a cell and apply a typed value to the draft. Paging uses the ordered primary key. Keyless tables and keys with nullable or unsupported collations stay read-only. Applying a cell checks the original value so a stale edit cannot silently overwrite a later change. Multi-line text keeps the line endings that the cell already uses.
2. **Tools → Hand off working database** opens only the local working database. Close the external editor before proceeding. The draft is retained. **Preview SQL** recovers a private copy with its sidecars and compares the working file, tracked text and last synchronized base. Choose a side for each conflicting field and review the file list. Ambiguous renames and schema changes require a migration.
3. **Publish** asks checkout-based providers for access, rebuilds the candidate, validates its typed state and updates managed row files, local database and base. Resolve any Git index conflicts first. No Git staging or commits happen in the workbench. **Recover** resumes a recorded publication after interruption. If a stage is missing or a destination has unexpected bytes, preserve the workspace and restore the missing evidence before retrying.
4. Use CSV, JSON or an Unreal Data Table to exchange typed rows. CSV uses `\N` for SQL NULL and an empty text field for an empty string. Escape a leading backslash in text by doubling it. Blobs use `\blob:` followed by hex. JSON uses an array of row objects with `type` and exact string `value` per cell. The generated Data Table uses `FESQLExchangeRow`. Import upserts the supplied keys and preserves omitted rows. Importing a file or Data Table that this workspace exported keeps every cell that somebody changed in the draft after the export. If the table changed the same cell too, the import stops and names it. An edit that was discarded or undone since the export comes back.

Keep the source directory in Git. Keep `Saved/ExtendedSQL` local. Its working database, base, drafts and recovery stages can contain unpublished work. Separate player saves live under another writable directory. The CLI, profile format and recovery protocol are described in [Tools](Tools/README.md).

## Design and edit a table

The [third milestone](Tests/Results/UE5.6.1-Win64-M03.json) uses the same draft for schema changes, the grid and project-specific editors. Try this in a disposable Expedition profile.

1. Choose **New table** and enter `delivery`. Add `id` and `mission_id` as TEXT, `quantity` as INTEGER with a default of 1, and `route` and `cargo` as JSON. Tick **Key** for `id`. Select `mission_id` and choose `mission.id` under **References**.
2. Choose **Test changes**, read the report, then **Create table**. Add two rows with different IDs and the same mission, `beacon`. Open **Edit table** and make `mission_id` the only key. The duplicate prevents application. Tick `id` as well and set **Key part** to give both rows distinct composite keys.
3. Open either JSON cell and enter a document such as `{"stop":[1,2]}`. Reopen it and select a member to edit one value. The raw text box belongs to the selected node. Use **Parent** to return to the root. For bulk edits, click a starting cell and choose **More → Paste a block…**, or press Ctrl+V in the grid. **Review** lists every cell that changes before you apply the block. `\N` stands for NULL.
4. **Undo** and **Redo** include schema changes and entire paste operations. Each application saves locally. Reopen the profile to resume the draft or use **Preview SQL** and **Publish** to update the tracked files. Publication resets draft history.

Only the designer's own generated tables support automatic schema changes, in the catalog and in the world. Handwritten SQL remains visible and read-only in the designer. References, queries, views and commands follow a renamed table or column. A dropped column, a new type and a new key have to be confirmed. A column that a query or a reference uses cannot be dropped. All this changes the project's files. Existing saves need a [migration](Tests/Host/Worlds.md) as well. Resolve external changes before editing a pending schema.

### Unreal integration

Register a [source directory](EditorAutomation.md#pick-a-row-with-the-workbench-closed) to choose rows in Details or a Blueprint pin with the workbench closed. An open profile uses its draft. Use [FESQLRowRef](Source/ExtendedSQL/Public/ESQLRowRef.h) for the property. The workbench reads field declarations from `columns/<table>.json`. The [property test](Source/ExtendedSQLEditor/Private/Tests/ESQLPropertyTests.cpp) demonstrates asset class filters, class constraints, tags, enum names and localized text. Property validation checks the merged candidate before publication. Reflected type declarations need loaded types. Enable [automatic asset cooking](Cooking.md) for selected source profiles. Stage the SQL files through the consuming project's packaging rules.

**Find references** lists matching foreign keys and indexed literal references. Dynamic strings cannot be indexed. Asset moves can repair paths in tracked local drafts. Review the changes before publication.

The [example editor module](Tests/Host/Source/ESQLExampleExtensions) registers the `credits` field for profile `expedition`, version 1. Implement [IESQLEditorExtension](Source/ExtendedSQLEditor/Public/ESQLExtensions.h), keep the registration token and unregister it at shutdown. A missing version blocks edits and publication and identifies the affected field. The host's automation tests the module with a private profile copy.

## Design and run a query

1. Open **Queries** in the Extended SQL window and choose a table in **FROM**, or **Build a query** in the menu of a table. Add LEFT or INNER joins. The editor proposes the declared relationship, and a join by hand must cover a full primary or unique key. For a LEFT join, tick **In join** on a filter for an optional match to keep unmatched rows. A filter in WHERE can remove those rows.
2. Tick the columns. **Order and names** changes their order and SQL names and chooses counts, sums and other totals, which group by the plain columns. A filter compares with a **Parameter**, which becomes an input pin, or with a **Fixed value**. The generated SQL, the results and the cost check follow every change.
3. **Save query** writes the SQL and its contract into the draft, **Save as named query** starts another one. Publish them together with the rest of the draft.
4. **SQL** opens the generated statement as scratch text. Saved SQL shows its contract on the right: types, defaults, budget and version. A command shows **Rehearse**, which runs it on a fresh seeded world, lists the changed rows and discards the copy.

**Cost check** shows what SQLite plans to do, the rows and steps of the last run against the budget, and an index that SQLite has planned the query with. **Add this index** puts it into the design of a managed table. A run stops at 200 rows, 256,000 characters or four seconds, and can be cancelled.

The contract stores the graph and permanent IDs for typed inputs and outputs. Renaming an alias, renaming a member, moving a field or hiding and showing it preserves its ID. Deleted IDs stay reserved. A change to the cardinality or to a published pin's type or nullability needs a higher version or a new query name. A pin cannot change its direction. Blueprint can use **Read Named Query** and **Read SQL Field by ID** on `FESQLRecord`, [typed contract nodes or generated reflected structs](Generation.md).

### Live reads

Use `ReadNamed` for asynchronous reads. Interaction and background contracts share the session queue. A frame contract is also eligible for `ReadFrame` on an idle memory or image session. Handle `Busy` by deferring the read. Frame queries require measured [fixtures](Tools/README.md#query-actions-and-fixtures) when building the source, allow at most 100 rows and 1,500 SQLite VM instructions, and exclude JSON functions. Smaller profile or contract limits still apply.

On an idle pipe, queued lookups start at normal Unreal worker priority when an interaction or frame contract allows at most 1,500 VM steps. For a direct `Read`, set `FESQLStatement::MaxReadSteps` to a positive limit at or below 1,500 to opt in. Zero keeps the profile limit and background scheduling. Negative values are rejected. A per-read limit can only tighten the session budget. A read also stops with `TimedOut` after `read_timeout_ms`, 50 by default. SQLite checks this between VM steps, so a single call of `LIKE`, `instr`, `replace` or `trim` with two long texts can run past it. Limit such inputs with `max_bytes`. Explicit background contracts, larger reads and writes keep background priority. `Suspend()` and `Close()` hold the game thread, so a foreground worker takes over a run that is still waiting for a background one. A background worker drains its queue in order. A normal worker hands the rest to a background worker at the next background request, so a command sent right after a lookup does not wait for the next `Update()`. Earlier work, disk access and the time to the next `Update()` can still delay delivery.

Keep calling `Update()` while work is pending. The worker charges finished reads and committed changes awaiting delivery against a separate queue threshold equal to `MaxResidentBytes`. It pauses before the next group when that estimate reaches the threshold. One result or group can cross it. Queued inputs and results retained by the caller need their own memory budget. See the [stress tests](Tests/Stress.md) for the queue, watcher and replica cases.

The [Expedition profile](Tests/Host/Database/Expedition/profile.json) keeps `catalog.mission` and `world.progress` resident and indexes progress by `lane`. Declare STRICT tables with primary keys. Pass the unqualified table name in the session API. `budgets.resident_mb` defaults to 32. The session charges rows, keys and list entries against that budget and refuses an oversized initial load or write. This accounting is an estimate of retained data, separate from peak process memory.

- Call `FindRow` with the typed primary key, or `ListKeys` with a configured column and value. Borrowed rows are valid until the next `Update` or `Close`. Blueprint's **Find Resident SQL Row** returns a copy and its revision.
- Keep the handle from `WatchTable`, `WatchRow` or `WatchList` and pass it to `Unwatch` before the listener is destroyed. A committed group advances the session revision. At each update the session merges changes per key, updates rows and lists, then delivers matching watchers before completion callbacks. No-op writes and rolled-back changes produce no notifications. Work accepted during delivery is delivered in a later batch.
- When several groups are ready, the store shows the latest published revision. Compare `FESQLResult::Revision` with `GetRevision()` before combining a queued answer with a live lookup. The [sample](Tests/Host/Source/ESQLProbe/Private/ESQLLive.cpp) sequences its reads and writes for this comparison.

## Open a session

Enable `UnrealExtendedSQL` in a test project and add `ExtendedSQL` to the consuming module. The descriptor enables UnrealExtendedFoundation and SQLiteCore. The runtime requires Foundation 1.3 or later. For the editor, use Foundation 1.6 or later. Include `ESQLSession.h` for a standalone session or `ESQLSubsystem.h` for a game instance.

```cpp
FESQLProfile Profile;
Profile.Id = TEXT("example");
Profile.InitialSchema = TEXT("CREATE TABLE mission(id TEXT PRIMARY KEY, reward INTEGER) STRICT;"
                             "INSERT INTO mission VALUES('beacon',120)");
TSharedPtr<FESQLSession> Session;
FESQLResult Opened = FESQLSession::Open(Profile, Session);
if (Opened.IsSuccess())
{
    FESQLStatement Query;
    Query.Sql = TEXT("SELECT reward FROM mission WHERE id=:id");
    Query.Parameters.Add(TEXT("id"), FESQLValue::Text(TEXT("beacon")));
    Session->Read(MoveTemp(Query), [](FESQLResult Result)
    {
        if (Result.IsSuccess() && Result.Rows.Num() == 1)
        {
            const int64 Reward = Result.Rows[0][0].IntegerValue;
            // Consume the reward on the game thread.
            check(Reward == 120);
        }
    });
    Session->Close(); // Synchronous drain for this short example.
}
```

During play use `UESQLSubsystem::OpenSession` and `CloseSession`. The subsystem owns the session, adds a PIE instance suffix to durable paths and delivers callbacks after network dispatch. Standalone owners call `Update()` on the game thread. Open and close are loading and shutdown barriers. Keep the session on the game thread until closed.

- Supply the role, open intent and absolute paths in C++. `FESQLProfile::FromJson` resolves one named database from a format-1 profile. It validates storage, replica and attachment declarations and the supported execution and image budgets. It does not implement a full project manifest.
- Use `Memory` for a new isolated database. Use `Durable` with an explicit writable path under user storage and an existing parent directory. Choose `Create` for new files and `OpenExisting` for existing ones. Only creation accepts trusted `InitialSchema`. For managed worlds, prepare a new file from your release plan first, then choose `OpenExisting` with `bManagedWorld = true`.
- Set `CatalogPath` to an immutable, standalone catalog in DELETE journal mode. The plugin loads it through Unreal file access and exposes it as `catalog`. `HasCatalog` of the session says whether there is one. For private inspection of a clean local file, choose `Inspector`, `Image` and `ReadOnly`. An active writer or a recovery journal blocks inspection. Keep untrusted databases outside this prototype.
- Bind each `:name` with a matching key, including explicit NULL. Output names must be unique. A command's statements share a savepoint. Set `ExpectedChanges` to reject an unexpected write count. A zero ticket means the callback has already received the refusal. Reads can be cancelled before delivery. Started writes run to completion.
- A connection serializes its work on a worker pipe. Commands that wait together share one commit. A group takes no further command after about 2 ms, and the rest starts the next one. A small-world `CopyTo` runs between groups and requires a new destination. The caller must check its result before using the copy. The named Win64 file layer uses native handles for exclusive world ownership, leaving the engine's default VFS unchanged. The writer checkpoints between groups at 1,024 WAL frames and at close.

## Durable worlds

- [Prepare a world](Tests/Host/Worlds.md) from named releases, validate checksums and review any unresolved catalog references. The release API works on clean private copies. A failed migration leaves the source intact.
- [Collect and recover snapshots](Tests/Host/Slots.md) using a managed session. Open a working database with `bManagedWorld = true`. Keep that writable file separate from a slot's immutable SQL and actor generations. The game chooses the schedule and retention count.
- A managed world gets a checksum file at every normal close, named after it with `.proof` at the end. The next open compares the two, so even one changed value returns `Damaged`. Load the newest healthy save then. The checksum goes before the first commit. After a crash there is none, and SQLite checks the structure as before. An older backup, a save or a new world under the same name opens as usual. After an intended edit with a database tool, delete the checksum file. The error text names it. Move and sync both files together. The checksum detects accidental damage. It provides no authentication.
- [Retain events and receipts](Tests/Host/Ledger.md) with an authenticated player and the world's request epoch. A matched retry returns the original result. Below the persisted retry floor a request returns `OutcomeUnknown`. Reconcile before issuing a new number.
- [Inspect a play session](Tests/Host/PIE.md) from the workbench. Select a PIE instance and profile, capture two committed snapshots or load two standalone saves. Explicit catalog replacement is limited to compatible PIE authorities. Managed worlds require a reopen.

## Server-authoritative co-op

Use the plugin's [`ExtendedSQLNet` module](Networking.md) in projects that replicate SQL data. It adds policy compilation, guest tables, checked remote commands and a dedicated owner-only actor. The core SQL module does not depend on it. The [two-client host](Tests/Host/README.md#test-server-authoritative-co-op) exercises both Unreal replication systems.

## Scope of the evidence

The [failure tests](Tests/Host/README.md#interrupt-save-publication) exercise WAL recovery, verified generations and two-file transfers. Process termination cannot establish power-loss durability. After an ambiguous commit, inspect the saved state or retry with the same receipt inside its window. A process killed during creation of a working file leaves only a file with the suffix `.esql-tmp`, which the next copy to the same path replaces. Slot recovery ignores unpublished copies.

The image limit defaults to 64 MiB. Editor preview and sync limit each source database file or sidecar to 256 MiB. The editor currently loads the logical catalog into memory for comparison. Larger catalogs, incremental backups and other platforms remain future work. The headless instruction counts cannot predict frame time in a rendered level.
