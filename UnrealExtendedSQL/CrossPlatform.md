# Cross-platform SQL for Unreal games

**Implementation status and roadmap** · Original assessment at [240ab40a](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/240ab40a8d4eb28fabfa00330b18cd393a6c0602) · UnrealExtendedSQL 0.2.0 and UnrealExtendedSQLGameplay 0.7.0

**Recommendation.** Let an online game ship a client that can use inventory, quests and shops without opening SQLite. For offline games, support packaged catalogs and an in-memory world that saves complete generations through the player's save service. Reserve a continuously writable SQLite database for targets where we can prove exclusive ownership, crash recovery and durable writes. The first native port targets Linux dedicated servers.

**Implemented on this branch.** The [runtime module](Source/ExtendedSQL/ExtendedSQL.Build.cs) selects native storage for Win64 and [Linux dedicated servers](LinuxServer.md), including LinuxArm64 servers. Other Linux targets, macOS, Android and iOS use memory-only storage. Licensed projects can [opt in a console Game or Client target](#console-integration). The portable runtime supports unmanaged worlds, local replicas, read-only catalogs and [managed platform saves in C++](PlatformSaves.md). Platform saves publish progress only on an explicit, verified save. Hardware qualification and portable multiplayer modules remain future work.

**Qualification.** Both [SQL](UnrealExtendedSQL.uplugin) and [SQL Gameplay](../UnrealExtendedSQLGameplay/UnrealExtendedSQLGameplay.uplugin) are experimental. The new code still needs Unreal builds and automation on each target. The standalone SQLite experiment below measures database behavior only.

[Target matrix](#proposed-target-matrix) · [Runtime boundaries](#runtime-boundaries) · [First implementation](#first-implementation-slice) · [Online play](#online-clients-and-multiplayer) · [Platform saves](#offline-games-and-platform-saves) · [Linux storage](#durable-storage-on-linux-and-other-native-filesystems) · [SQLite reproduction](#reproduction-of-a-stale-but-valid-save) · [Release tests](#delivery-plan-and-release-tests)

## Choose the storage contract first

| Game requirement | What runs on the player's device | What survives a restart |
| --- | --- | --- |
| Online inventory, shop, quest progress | Send an intent and render an authorized view. The proposed client can ship without SQL. | A durable host can retain state and receipts. Rebuild the local view after reconnecting. |
| Static item definitions, dialogue or balancing tables | Read an immutable cooked catalog. | Content from the installed game or an explicitly mounted patch. |
| Co-op guest that needs local SQL queries | Apply approved projections to an in-memory replica. | Rejoin for a fresh host baseline. A guest checkpoint exports a player profile and cannot resume the replica. |
| Offline campaign or small listen-server world | Run an in-memory authority and save verified generations through the platform. | The last successfully published generation. Commits since then can be lost. |
| Large persistent world or dedicated server | One owner opens a private working database with a write-ahead log (WAL). | Recovered committed state, subject to the selected sync policy. Immutable checkpoints provide recovery points. |

For an in-game purchase that must survive a crash, commit the grant and its receipt together on a durable authority before acknowledging fulfillment. Retain receipts for the full retry window. External store validation and settlement require their own integration. For offline play, agree on the maximum progress a player can lose and expose the last confirmed save.

### Proposed target matrix

Each row is a release decision for a specific game, engine revision, target type and storage location. Record separate results for clients, listen servers and dedicated servers.

| Target | First useful milestone | Additional work before claiming support |
| --- | --- | --- |
| Win64 | Keep the current backend and use its tests as the reference. | Verify existing saves, current WAL changes and packaged builds after each refactor. |
| Linux and LinuxArm64 Server | [Open durable worlds](LinuxServer.md) and publish native checkpoints on a private local volume. | Qualify the packaged server, ownership, power loss and host migration on the production volume. |
| Other Linux targets | Run memory, catalog and platform save tests. | Native file storage remains disabled, including in a Game binary launched with `-server`. |
| macOS | Catalogs, memory worlds and snapshots in application-owned storage. | Test case-sensitive and case-insensitive volumes, sandbox paths and actual flush semantics before enabling WAL. |
| Android, including Android-based standalone headsets | Online client or bounded offline snapshots. Stage read-only data through Unreal. | Validate app-private storage, device memory pressure, low space, backup policy, app upgrades and process death on each distribution target. |
| iOS and iPadOS | Online client or bounded offline snapshots. | Exercise background suspension, protected data becoming inaccessible, foreground recovery, reinstall and device restore. |
| Xbox | Opt in the console target for memory sessions, cooked catalogs and platform saves. | Verify SQLiteCore on the device. Test the chosen GDK provider's local writes, container sync, offline conflicts, user changes and suspend/resume. |
| PlayStation and Nintendo targets | Opt in each console target separately for memory sessions, cooked catalogs and platform saves. | Confirm permitted libraries, memory budgets, user changes and suspend behavior on hardware. Qualify save adapters, mount and commit rules, quotas and certification with the licensed platform team. |

Console save APIs and restrictions vary. Keep restricted SDK details in the appropriate private platform module and test plan. No console SDK access, hardware results or certification approval are assumed here.

## Runtime boundaries

| Boundary | Evidence in the repository | Engineering consequence |
| --- | --- | --- |
| Module availability | [ExtendedSQL](Source/ExtendedSQL/ExtendedSQL.Build.cs) links SQLiteCore. [The descriptor](UnrealExtendedSQL.uplugin) limits SQLNet, nodes and editor to Win64. All 14 [SQL Gameplay modules](../UnrealExtendedSQLGameplay/UnrealExtendedSQLGameplay.uplugin) specify Win64. | Check each runtime module and its dependencies. Keep authoring on a supported host. |
| Character width | The [resident key comparator](Source/ExtendedSQL/Private/ESQLResident.cpp) handles two-byte and four-byte `TCHAR`. | Verify composite text ordering against SQLite. Cross-device identity and migration checks remain separate work. |
| Session startup | [Module startup](Source/ExtendedSQL/Private/ExtendedSQLModule.cpp) registers the backend. [FESQLSession::Open](Source/ExtendedSQL/Private/ESQLSession.cpp#L748-L765) calls [CheckSupport](Source/ExtendedSQL/Private/ESQLProfile.cpp) before creating a session. | Unsupported profiles fail before opening a database. The target must also provide the SQLiteCore symbols used by the module. |
| Connection setup | [Connect](Source/ExtendedSQL/Private/ESQLConnection.cpp#L117-L145) selects `esql-fs` even for `:memory:`. [Registration and SQL functions](Source/ExtendedSQL/Private/ESQLFileLayer.cpp) share the same name across backends. | The memory-only virtual filesystem (VFS) refuses disk opens. Win64 and Linux Server implement native file operations. |
| Role and source | [Profile validation](Source/ExtendedSQL/Private/ESQLProfile.cpp#L45-L123) and [connection opening](Source/ExtendedSQL/Private/ESQLConnection.cpp#L652-L805) distinguish role, storage, open mode and source. | An `Inspector` on `Image` or a `Memory` restore with `SnapshotPath` still needs native file access. An immutable `Catalog` image takes a different path. |
| Additional entry points | [World upgrades](Source/ExtendedSQL/Private/ESQLWorld.cpp), [persistence](Source/ExtendedSQL/Private/ESQLPersistence.cpp), [packs](Source/ExtendedSQL/Private/ESQLPacks.cpp), [reports](Source/ExtendedSQL/Private/ESQLReport.cpp) and [PIE](Source/ExtendedSQL/Private/ESQLPIE.cpp) retain native registration checks. [Network policy](Source/ExtendedSQLNet/Private/ESQLPolicy.cpp#L726-L739) opens SQLite itself. | Keep those native paths gated. A core replica session alone cannot run SQLNet. |
| File publication | [Slots](Source/ExtendedSQL/Private/ESQLSlot.cpp) use Win32 handles or Linux file descriptors for reads, flushes and `esql.lock`. [CopyTo](Source/ExtendedSQL/Private/ESQLConnection.cpp#L844-L909) also depends on native publication. | A SQLite VFS alone cannot port checkpoint publication, lock ownership, retention and deletion. |
| Gameplay coupling | [Rules](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/ExtendedSQLRules.Build.cs) and [Items](../UnrealExtendedSQLGameplay/Source/ExtendedSQLItems/ExtendedSQLItems.Build.cs) link ExtendedSQLNet. [SQLNet](Source/ExtendedSQLNet/ExtendedSQLNet.Build.cs) itself links ExtendedSQL and SQLiteCore. | A Blueprint authority annotation cannot remove these build dependencies. A portable client needs a clean module boundary. |

## First implementation slice

### Check an operation before use

Call `FESQLProfile::CheckSupport()` on the game thread for a resolved profile. It validates the profile, checks whether its role and source need native storage, and retries VFS registration if needed. It does not read assets, verify permissions or reserve memory. Always handle the result of `Open`. [Blueprint](Source/ExtendedSQL/Public/ESQLSubsystem.h) exposes **Supports SQL Memory Sessions** and **Supports SQL Native Files** for backend availability. `Extended.Status` checks the current registration and identifies the memory-only backend.

- For an unmanaged authority, set a valid `Id` and supply `InitialSchema` or open a memory bundle. A `CatalogPath` can attach a staged catalog. A local `Replica` is query-only for ordinary callers.
- For a standalone catalog, set `Role = Catalog`, `Storage = Image`, `OpenMode = ReadOnly` and `Path` to the absolute UFS path.
- For `FESQLSession::Open`, durable storage, `Inspector`, `InitialImagePath`, `SnapshotPath`, managed worlds and nonzero `RequiredWorldVersion` require native support. On a memory-only target, valid requests for those profiles return `Unsupported`. The [durable bundle opener](Source/ExtendedSQL/Private/ESQLSubsystem.cpp) refuses creation before preparing a slot. A denied file operation never converts the request into a memory save.
- A memory-only session refuses native copies, file slot saves and authorized report requests before collecting SQL changes. A report without permission still returns `AccessDenied`. Use [`FESQLPlatformSave::Open`](PlatformSaves.md) for a managed memory world. This separate entry point validates a release plan and prepares its own connection.
- If another VFS owns `esql-fs`, registration fails. The durable bundle opener checks registration before creating a directory. On both native backends, opening a slot also checks ownership before it can finish pending deletions.

Use the following checks for release qualification and future backends.

| Proposed capability | Check before enabling it |
| --- | --- |
| Memory SQL | Open a private memory database, install the project's SQL functions, run representative queries and roll back a write without touching disk. |
| Packaged image | Read a bounded archive through Unreal, install it read-only, verify the schema and reject writes. |
| Native inspection | Open a stable native file without replaying sidecars into a read-only source. Reject a live writer or recovery pending. |
| Managed snapshot | Capture and restore one consistent revision, including paired game data, via the selected user save provider. |
| Durable world | Prove owner exclusion, ordered sync, WAL recovery, disk-full behavior and clean close on the selected volume. |
| Native slot publication | Prove directory locking, atomic publication without replacement, deletion recovery and retention. |
| SQL replica | Confirm the network module is built, memory SQL works and host and guest agree on the projection and catalog. |

Keep the [public roles, storage modes and opening modes](Source/ExtendedSQL/Public/ESQLSession.h#L24-L26) stable. Preserve `InvalidProfile` for invalid combinations. Check changing storage permissions at use time and avoid logging account identifiers or save paths.

### Console integration

This path is experimental. It uses the console platform extension and SQLiteCore supplied with the licensed engine. It contains no console SDK code. Start with a Development build of a game that enables UnrealExtendedSQL, UnrealExtendedFoundation and SQLiteCore. Check that the target permits those modules and exports the SQLite functions listed [below](#verify-the-memory-backend). Opting in cannot supply missing libraries or link symbols.

In the private project `.Target.cs` constructor, select **one exact UnrealBuildTool platform name**. Replace the fictional `ExampleConsole` with the registered name in your engine. Use a separate condition for each target you intend to qualify.

```csharp
if (Platform.ToString() == "ExampleConsole")
{
    ProjectDefinitions.Add("ESQL_CONSOLE_MEMORY_" + Platform.ToString().ToUpperInvariant() + "=1");
}
```

[ExtendedSQL.Build.cs](Source/ExtendedSQL/ExtendedSQL.Build.cs) checks that exact definition on Game and Client builds. The switch cannot override Win64, Linux, LinuxArm64, Mac, Android or iOS. Only the Win64 target selects the Win32 file backend, links bcrypt and compiles the Win32-specific storage tests. The console switch leaves SQLNet, Gameplay, editor modules and native file saves disabled. `ESQL_WITH_PLATFORM_SAVES` enables the user save API on portable targets, including Linux Server. It is zero on Win64 and targets without a backend.

**Random bytes.** The [file layer](Source/ExtendedSQL/Private/ESQLFileLayer.cpp) requests 32-byte blocks from the default SQLiteCore VFS. A missing callback, short result or all-zero block fails registration. The probe checks basic functionality. It cannot establish randomness quality. Confirm the source and its worker-thread behavior with the platform team.

If the default callback is present but cannot supply usable bytes, a project module depending on `ExtendedSQL` can call [`ESQL::FileLayer::TryRegisterConsoleMemory`](Source/ExtendedSQL/Public/ESQLFileLayer.h) from the game thread after SQL startup and before opening sessions. Guard the call with `#if ESQL_WITH_CONSOLE_MEMORY` and include `ESQLFileLayer.h`. Supply a function of type `bool (*)(uint8* Out, int32 Count)` that fills every byte from an approved platform source or returns false. It must be thread-safe, never call SQLite and remain loaded until SQL shutdown. Registration probes the function and refuses to replace a live backend. SQLite still needs its own valid default VFS for internal use. The project hook serves the plugin's VFS and SQL random functions only.

**On the device.** Check `SupportsSQLMemorySessions()` is true and `SupportsSQLNativeFiles()` is false. Run the [portable tests](#test-inventory) and verify the named tests ran. Exercise backgrounding, resume and a user switch. Close the prior user's sessions before opening a new world. Check that ordinary memory worlds restart empty. For managed saves, publish through the selected provider, restart the game and recover the same user, world, revision and paired data.

### Verify the memory backend

1. [SQL function installation](Source/ExtendedSQL/Private/ESQLFileLayer.cpp#L838-L862) is shared. Verify random values, math, ASCII case conversion and LIKE behavior alongside the [connection protections](Source/ExtendedSQL/Private/ESQLConnection.cpp) and [statement authorization and budgets](Source/ExtendedSQL/Private/ESQLExecution.cpp).
2. The portable VFS uses platform randomness, UTC time and sleep callbacks. [Registration](Source/ExtendedSQL/Private/ESQLFileLayer.cpp#L706-L793) requires an existing default VFS and a thread-safe SQLite build on memory-only targets and Linux servers. Confirm the engine default stays unchanged. Project startup SQL on these targets cannot use `ATTACH` or `DETACH`. The runtime installs the optional catalog internally before running that SQL.
3. Test with the [SQLiteCore](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/SQLiteCore) library linked into the game. Exercise both ordinary sessions and exclusive replica handle transfer while the worker queue is idle. Drain all connection owners before module shutdown.
4. Record `sqlite3_libversion()`, source ID, threading support and available compile options per target. Link and exercise the actual calls, including [connection state](Source/ExtendedSQL/Private/ESQLFunctions.cpp) (`sqlite3_get_clientdata` and `sqlite3_set_clientdata`), `sqlite3_serialize` on platform save targets, `sqlite3_deserialize`, backup, authorizer, progress handler, metadata, defensive configuration and WAL hooks where needed. A runtime flag cannot fix a missing link symbol. Compile unavailable features out or reject that target during the build. Avoid introducing a second SQLite library to satisfy one missing API.

[SQLite VFS](https://www.sqlite.org/vfs.html) · [Memory databases](https://www.sqlite.org/inmemorydb.html) · [Compile options](https://www.sqlite.org/compile.html)

### Preserve text ordering and saved identities

- **Resident keys.** The comparator adjusts UTF-16 surrogate ordering and compares UTF-32 code points directly. [ResidentTextOrder](Source/ExtendedSQL/Private/Tests/ESQLResidentTextOrderTests.cpp) compares composite keys with SQLite's UTF-8 `BINARY` order, including U+E000 before U+10000.
- **Release history.** [FESQLWorld::Checksum](Source/ExtendedSQL/Private/ESQLWorld.cpp#L52-L77) normalizes CRLF and counts each field in UTF-16 units before [UTF-8 conversion](Source/ExtendedSQL/Private/ESQLWorld.cpp#L134-L135). The portable branch counts U+10000 as two units even on a UTF-32 host, preserving the Win64 prefix used in [stored migration rows](Source/ExtendedSQL/Private/ESQLWorld.cpp#L981-L985) and [history validation](Source/ExtendedSQL/Private/ESQLWorld.cpp#L575-L583).
- **Gameplay records.** [Visitor history](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGTransfer.cpp#L413-L429) and [portable fact IDs](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGPortable.cpp#L41-L46) hash native `TCHAR` bytes. Width and byte order can change these keys even for ASCII identifiers.

Preserve Win64 length counts and byte representations for existing formats, or implement a versioned migration. Upgrade a played Win64 world with supplementary characters in its seed. Verify release history, quest state, returning visitors and receipt replay on the new target before enabling cross-device saves.

### Ship catalogs through Unreal

Keep the Win64 editor and Python tools on the build machine. [Cook discovery](Cooking.md) collects Unreal asset references. [Bundle staging](Studio.md#build-a-runtime-bundle) is a separate build step. Configure the source and `DirectoriesToAlwaysStageAsUFS` before UAT starts.

[Resolution](Source/ExtendedSQL/Private/ESQLSubsystem.cpp#L53-L87) prefers an authored `Content/SQL/<id>/world.sql`. Otherwise a generated bundle needs `Content/ExtendedSQLGenerated/<id>/Manifest.json`. Its `generation` selects a directory. Omitting that field selects the older flat layout. Exclude stale authored copies and check exact filename case in the packaged build.

For a **generated** bundle, verify the following in the selected directory.

- [ReadBundle](Source/ExtendedSQL/Private/ESQLSubsystem.cpp#L282-L347) requires `profile.json` and `contracts.txt`. Stage `<name>.sql` and `<name>.contract.json` for each listed contract.
- [ReadRelease](Source/ExtendedSQL/Private/ESQLSubsystem.cpp#L103-L110) reads `world.sql` or `World.sql` and optionally `seed.sql`.
- The loader sets the attachment path to `Catalog.db`. Include that file and declare `databases.world.attach` as `["catalog"]` and `databases.catalog.storage` as `"image"` in the [profile](Source/ExtendedSQL/Private/ESQLProfile.cpp#L130-L156). Match world storage to the selected opener.

To reproduce the layout, run `python -B -m unittest discover -s Tools -p test_esql_studio.py` from `UnrealExtendedSQL`. The [authoring tests](Tools/test_esql_studio.py#L16-L71) stage both storage modes and inspect the generated files. Verify the packaged build separately. Test missing chunks and a patch arriving while an older catalog is open. Pin one generation per session and switch at a loading barrier.

[The image reader](Source/ExtendedSQL/Private/ESQLConnection.cpp#L337-L369) already reads through `IFileManager`, requires SQLite header bytes 18 and 19 to both be 1, uses `SQLITE_DESERIALIZE_READONLY` and runs `quick_check(1)`. Preserve buffer lifetime through connection close. A path inside packaged content is an Unreal asset source, never a writable database path. Measure peak memory with the catalog, resident tables, live world, snapshot and compression buffers present together. The [default 64 MiB image limit](Source/ExtendedSQL/Public/ESQLSession.h#L190-L218) covers only one part of that peak.

## Online clients and multiplayer

### Clients that only need gameplay views

Use [intents and views](../UnrealExtendedSQLGameplay/Docs/GuestViews.md) as the public boundary. A console player opening a shop needs the visible offers, a way to request a purchase and a receipt. The client does not need the world's database, prices for hidden items or the host's rule plans.

1. **Separate the client.** Extract the transport, reflected data types and Blueprint view readers from [ESGIntentComponent.h](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Public/ESGIntentComponent.h), [ESGBlueprint.h](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Public/ESGBlueprint.h) and [ESGView.h](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Public/ESGView.h) into a small shared runtime plugin. Give it no dependency on SQL Gameplay, ExtendedSQL, ExtendedSQLNet or SQLiteCore. Inject an authority handler from Rules. Preserve reflected RPC signatures on both peers and use Core Redirects for moved Blueprint types. Validate a cooked asset made before the move.
2. **Authorize on the host.** [Bind the authenticated player](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGIntentComponent.cpp#L216-L235) to a scope and issuer on a managed authority with a positive world epoch. Today [DecideIntent](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGIntentComponent.cpp#L800-L852) captures view permission before submission. The resolver checks the binding and recomputes the visible offer when required. [Plan evaluation](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGPlan.cpp#L782-L800) precedes the [revision-guarded write](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGPlan.cpp#L848-L883). The SQL transaction does not recheck external permissions. If those can change in flight, include permission changes in the guarded state and test revocation between decision and commit.
3. **Recover a lost reply.** For actions that must survive reconnects, [call `PinGameplayIntent`](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGIntentComponent.cpp#L664-L721) while bound. On success, persist the complete pinned value before sending. `SendGameplayIntent` addresses a copy and [rebinding](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGIntentComponent.cpp#L261-L272) can clear the queue. Retry under the same authenticated scope and issuer with the original request ID, world, epoch, timeline, verb, target, selection, version, view and offer. [An older epoch or different valid timeline](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGIntentComponent.cpp#L778-L817) routes an eligible request to receipt lookup only. Reconcile an unknown result before issuing another purchase. Refresh stale offers and ask the player to decide again.
4. **Version view messages.** [Packing](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGIntentComponent.cpp#L132-L174) already uses UTF-8 JSON, optionally compressed, with a native `int32` prefix for uncompressed length or zero. The offer mark hashes native `TCHAR` bytes. Echo it unchanged. Specify byte order and decoding limits. Test non-ASCII text, interrupted deltas and mixed versions before accepting updates.

A project can prototype this today with its own client RPCs and the existing Windows host. The proposed reusable client plugin requires implementation. A listen server additionally needs the authority modules and a persistence provider on the hosting device.

### Guests that query SQL locally

[Replica opening](Source/ExtendedSQLNet/Private/ESQLReplica.cpp#L85-L105) creates a SQLite session from the guest schema. Enable SQLNet only after memory SQL works and the policy compiler can open its own connection. Preserve [join fingerprints and projection permissions](Networking.md). A cold start needs a fresh baseline. An [in-process reconnect](Source/ExtendedSQLNet/Private/ESQLChannel.cpp#L114-L133) can present a retained stream ID and applied position. On a [world or epoch change](Source/ExtendedSQLNet/Private/ESQLChannel.cpp#L198-L216), reconcile unanswered SQLNet requests marked `OutcomeUnknown` before spending again.

A [guest checkpoint](GuestCheckpoints.md) is a separate, authorized [export of player rows](Source/ExtendedSQLNet/Private/ESQLGuestCheckpoint.cpp#L232-L253). The chosen columns can extend beyond the live replication policy. Review export permissions independently and apply the receiving game's import policy. Keep this feature disabled until both ends can provide the required storage, including [host scratch files](Source/ExtendedSQLNet/Private/ESQLGuestCheckpoint.cpp#L452-L481).

Check SQLNet compatibility separately from gameplay views. Its [v2 body reader and writer](Source/ExtendedSQLNet/Private/ESQLWireBuffer.h#L9-L61) copy native scalars. [Stream cells](Source/ExtendedSQLNet/Private/ESQLStream.cpp#L174-L195) use packed integers but native doubles and blob lengths. [Checkpoint cells](Source/ExtendedSQLNet/Private/ESQLGuestCheckpoint.cpp#L111-L152) also copy native 64-bit integers. Restrict peers to compatible encodings or version these formats separately, specifying byte order, IEEE 754 representation and size limits. Test against saved wire samples from Win64.

For host builds, qualify SQLNet with Rules and Items or split out the attachment storage API and isolate the transport. [Rules](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGPlan.cpp#L29-L32) and [release history](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGReleases.cpp#L94-L101) use its schema. The Items module also [writes payloads](../UnrealExtendedSQLGameplay/Source/ExtendedSQLItems/Private/ESGItemPayloads.cpp#L70-L84), [fetches them](../UnrealExtendedSQLGameplay/Source/ExtendedSQLItems/Private/ESGItemAttachments.cpp#L150-L155) and [binds the network component](../UnrealExtendedSQLGameplay/Source/ExtendedSQLItems/Private/ESGItemAttachments.cpp#L10-L24). Preserve the schema for existing worlds. Verify packaged feature registration from `DefaultGame.ini`, including modules with loading phase `None`.

## Offline games and platform saves

### A managed snapshot without a writable database path

**Existing paths**

- [OpenDurableProfile](Source/ExtendedSQL/Private/ESQLSubsystem.cpp#L171-L189) requires a nonempty slot ID and opens a managed authority. `OpenMemoryProfile` selects an ordinary unmanaged memory world. [The bundle loader](Source/ExtendedSQL/Private/ESQLSubsystem.cpp#L243-L306) rejects a declared storage mismatch. Omitting the slot cannot convert a durable profile to memory.
- The lower-level session API already supports [managed memory restore](Source/ExtendedSQL/Private/Tests/ESQLCheckpointTests.cpp#L130-L138) with `bManagedWorld` and a native `SnapshotPath`. [InitialImagePath](Source/ExtendedSQL/Private/ESQLProfile.cpp#L71-L78) seeds an unmanaged world and [rejects managed metadata](Source/ExtendedSQL/Private/ESQLConnection.cpp#L749-L773).
- [Scheduled checkpoints](Source/ExtendedSQL/Private/ESQLCheckpoints.cpp#L198-L246) use managed authorities and file slots. [SaveGameSlot](Source/ExtendedSQL/Private/ESQLSession.cpp#L1619-L1652) pairs serialized `USaveGame` bytes with a native generation. These entry points keep their native file requirements.

**Durability limits.** [Gameplay plans](../UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGPlan.cpp#L848-L883) request full sync for non-preview writes. [SQL execution](Source/ExtendedSQL/Private/ESQLExecution.cpp#L840-L854) applies that flag only to durable groups. A memory receipt can disappear with all changes since the last published save. The [SQL ledger](Source/ExtendedSQL/Private/ESQLLedgerInternal.cpp#L356-L372) explicitly requires durable sessions for random decisions and transfers. [Live slot switching](Source/ExtendedSQL/Private/ESQLSubsystem.cpp#L363-L365) also requires an idle durable authority. Keep these operations disabled for snapshot-only worlds.

**Platform save API.** [FESQLPlatformSave](Source/ExtendedSQL/Public/ESQLPlatformSave.h) opens, saves, inspects and deletes a known slot for one user and profile. Its [Unreal adapter](Source/ExtendedSQL/Private/ESQLPlatformProvider.cpp) calls [ISaveGameSystem](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/ISaveGameSystem) and checks ownership on completion. The [memory loader](Source/ExtendedSQL/Private/ESQLWorld.cpp#L1184-L1286) rebuilds against the project's [release plan](Worlds.md). Read the [integration guide](PlatformSaves.md) for login lifetime, pairing, limits and failure handling. The project supplies the slot list and resolves cloud conflicts.

**Publication and recovery**

1. **Collect.** [CapturePlatform](Source/ExtendedSQL/Private/ESQLSession.cpp#L1655-L1695) queues SQL collection and capture as one snapshot request. SQL-only saves include earlier accepted writes. Paired saves require an idle writer and serialize the game object on the game thread before [collection](Source/ExtendedSQL/Private/ESQLSession.cpp#L268-L295). A committed collection can outlive a failed or cancelled copy.
2. **Capture.** [CaptureMemory](Source/ExtendedSQL/Private/ESQLConnection.cpp) serializes the committed main memory database on the SQL worker. This includes managed metadata, receipts and revision. The catalog fingerprint travels separately. The writer checks the image budget before allocating the serialized copy.
3. **Validate.** Before storage, the [worker](Source/ExtendedSQL/Private/ESQLSession.cpp#L580-L602) tests a private reload against the pinned catalog. It checks integrity, foreign keys, schema, identity, history, project rules and the captured revision. Opening a save also refuses a same-release catalog change or a paired upgrade that would leave game data behind.
4. **Publish.** The [save handler](Source/ExtendedSQL/Private/ESQLPlatformSave.cpp) alternates between two records, checks their parent IDs and protects each [envelope](Source/ExtendedSQL/Private/ESQLSaveEnvelope.cpp) with a checksum. It serializes operations for the same logical key in this process. The provider must isolate the two writes and serialize updates across devices.
5. **Confirm.** Success requires provider completion and a readback matching the submitted size and digest. Cloud synchronization is separate. An unconfirmed submission returns `OutcomeUnknown`. Inspect the generation ID before retrying. Acknowledge only the captured revision if newer writes arrived during upload.
6. **Recover.** Resolve user and cloud state before accessing storage. A damaged envelope can fall back to its intact sibling. Unavailable storage, divergent histories, unknown newer formats and a selected world that fails validation stop the operation. Deletion writes two linked markers. Test each provider's failure semantics and quota on the target.

**Fallback hazard.** The native [Latest](Source/ExtendedSQL/Private/ESQLSlot.cpp#L558-L567) loop skips only `Damaged` generations. On Win64, [ReadBlocks](Source/ExtendedSQL/Private/ESQLSlot.cpp#L126-L176) can classify a generic open or read failure as `Damaged`. A transient failure could select an older save there. The Linux implementation stops on I/O errors and lock conflicts. Distinguish confirmed corruption from access denial, incomplete downloads and temporary I/O failures before permitting fallback. Treat a checksum as a check for accidental damage. Never use a player-controlled save as proof of an online entitlement.

**Capacity example.** A 12 MiB database plus 2 MiB of paired data takes at least 28 MiB for two uncompressed generations. A provider that stages another full copy can need 42 MiB before metadata. Account for device quota, peak working memory and cloud limits independently. If the game cannot afford the worst case, reduce the persisted set, keep progression on a server or qualify native storage. Do not discard the previous good generation to make a risky write fit.

### What to do when the game loses focus

[Writable sessions](Source/ExtendedSQL/Private/ESQLSession.cpp#L835-L843) currently call `Suspend()` on backgrounding and ignore its result. [Suspend](Source/ExtendedSQL/Private/ESQLSession.cpp#L1697-L1733) flushes frame writes before starting its [default five-second wait budget](Source/ExtendedSQL/Public/ESQLSession.h#L320-L325), can cancel pending copies, snapshots and reports, and may return `Busy` or `OutcomeUnknown`. A flush of an in-memory world does not publish a platform save.

[Scheduled saves](Source/ExtendedSQL/Private/ESQLCheckpoints.cpp#L321-L357) depend on session updates, normally [driven by world ticks](Source/ExtendedSQL/Private/ESQLSubsystem.cpp#L138-L153). A final tick is never guaranteed. [Close](Source/ExtendedSQL/Private/ESQLSession.cpp#L1794-L1827) can wait for queued work without a deadline. Keep that blocking path out of time-limited background callbacks.

- **During play**, save after meaningful milestones, coalesce dirty revisions and measure the age of the last confirmed generation. Keep enough time and memory for publication during normal play.
- **On deactivation**, stop admitting expensive new work, capture the pending revision and use the platform's remaining budget. Coordinate all sessions under one deadline. Avoid a separate blocking wait per world. If time runs out, retain the last verified generation and reconcile outstanding work on resume.
- **On resume**, revalidate the platform user, storage availability and cloud state before reopening or writing. A suspended process may never return. Cold launch must independently recover the same state.

| Platform | Provider policy to validate |
| --- | --- |
| Android | Store irreplaceable data in persistent [app-specific internal storage](https://developer.android.com/training/data-storage/app-specific). Configure [backup and device transfer](https://developer.android.com/identity/data/autobackup) for verified generations and exclude scratch files and active journals. Android warns that [pause callbacks](https://developer.android.com/guide/components/activities/activity-lifecycle) may end before a database transaction finishes. |
| Apple devices | Preserve progress before [background suspension](https://developer.apple.com/documentation/uikit/preparing-your-ui-to-run-in-the-background). Treat a locked or inaccessible save as temporarily unavailable. Follow [Apple's backup guidance](https://developer.apple.com/documentation/foundation/optimizing-your-app-s-data-for-icloud-backup) for rebuildable catalogs, caches and player data. |
| Xbox | For [GDK Game Saves](https://learn.microsoft.com/en-us/gaming/gdk/docs/features/common/game-save/game-saves-overview), account for [container-level sync and conflict handling](https://learn.microsoft.com/en-us/gaming/gdk/docs/features/common/game-save/game-saves-syncing). Keep mutually dependent parts in one consistency unit. Verify the chosen API's local commit separately from cloud sync. |
| Other consoles | Use the platform-approved save service. Test failure to acquire storage, user sign-out, interrupted commit, quota exhaustion and recovery with the licensed integration. Do not assume a mounted directory permits arbitrary SQLite sidecars or background writes. |

See Unreal's [lifecycle delegates](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Core/FCoreDelegates) and [asynchronous save guidance](https://dev.epicgames.com/documentation/en-us/unreal-engine/saving-and-loading-your-game-in-unreal-engine).

## Durable storage on Linux and other native filesystems

The [Linux server guide](LinuxServer.md) covers provisioning, C++ startup and recovery. Use one private local volume and one owner per world. A shared network directory is unsuitable for a live WAL database. Route additional servers to the owner through a service, and transfer ownership only after fencing the old process and verifying a recovery point.

### What the backend must guarantee

[The Win64 VFS](Source/ExtendedSQL/Private/ESQLFileLayer.cpp#L284-L379) uses Win32 sharing modes for exclusion. The [Linux VFS](Source/ExtendedSQL/Private/ESQLLinuxVfs.h) holds advisory `flock` locks on the underlying descriptors. Both implementations track SQLite lock levels separately. Version 1 I/O methods omit shared memory, which works because [connection setup](Source/ExtendedSQL/Private/ESQLConnection.cpp#L718-L747) sets exclusive locking before WAL access. SQLite [documents that exception](https://www.sqlite.org/wal.html) for a guaranteed single owner.

The Linux implementation registers `esql-fs` alongside the engine default. [Native filesystem operations](Source/ExtendedSQL/Private/ESQLLinuxFiles.h) support SQLite, snapshots, reports and save slots. Packaged catalogs still use Unreal file access. Keep third-party SQLite tools away from an active world because Unix record locks and `flock` are independent.

| Contract | Linux implementation and acceptance requirement |
| --- | --- |
| File identity and owner exclusion | Use a private local root, validate relative components, reject symlink and hard-link aliases where ownership is ambiguous, and track open file identity by device and inode. Lock creation and publication by canonical parent and leaf before an inode exists. Use exact UTF-8 keys in the owner and image caches. Test case-distinct names. |
| Lock lifetime | Hold a nonblocking, descriptor-lifetime exclusive lock for a writer and compatible shared locks for stable readers. Combine this with process-local tracking. Qualify one locking protocol across every opener. Advisory locks cannot stop arbitrary external tools. Never mix independent lock schemes on one database. |
| SQLite I/O | Use 64-bit positional reads and writes, retry interruptions and handle partial transfers. Zero-fill unread bytes on EOF and return `SQLITE_IOERR_SHORT_READ`. Implement truncate, size, access, deletion, sync and error mapping. Advertise only proven device characteristics. POSIX permits unlinking an open file. |
| Create, reopen and recover | Exclusive creation must fail if the target exists. Opening an existing world must never create a missing one. Check conflicting sidecars at both temporary and final names under ownership. Reopen a crashed working world at the original path so SQLite can process its WAL. Never delete recovery data to make an open succeed. |
| Sync and commit | Match SQLite's requested barriers and verify the journal mode returned by the engine. Keep `NORMAL` as the existing WAL baseline, with `FULL` for requested commit groups. Linux uses the unbatched [CommitFull](Source/ExtendedSQL/Private/ESQLFileLayer.cpp#L593-L616) path. Batching remains Win64-specific. |
| Slot publication | Create a unique, exclusively owned candidate on the destination filesystem. Sync data and paired bytes, then proof and their directory entries. Publish the final `.db` last with atomic no-replace semantics, for example Linux `renameat2(RENAME_NOREPLACE)` where supported. Sync the parent directory and verify by reopening. A plain rename can overwrite another file. |
| Cleanup and deletion | Clean up only objects owned by the failed attempt. Use the slot lock and deletion marker for restartable ordered removal. Linux ignores abandoned candidates and leaves ambiguous files for offline inspection. Keep the previous verified generation until publication is confirmed. If directory sync fails after a successful rename, return `OutcomeUnknown` and reconcile on disk. |

[SQLite I/O methods](https://www.sqlite.org/c3ref/io_methods.html) · [Lock and file hazards](https://www.sqlite.org/howtocorrupt.html) · [Sync behavior](https://www.sqlite.org/pragma.html#pragma_synchronous) · [Native slot protocol](Slots.md)

The writer checks the [1,024-frame WAL threshold](Source/ExtendedSQL/Private/ESQLConnection.cpp#L833-L841) after a group and **before** callback delivery. A [failed automatic checkpoint](Source/ExtendedSQL/Private/ESQLSession.cpp#L512-L543) faults the session while preserving the ordinary write result. An explicit durable flush that fails its checkpoint or finds a fault reports `OutcomeUnknown`.

[Durable close](Source/ExtendedSQL/Private/ESQLConnection.cpp#L912-L948) attempts a final checkpoint. A clean managed world can receive a best-effort proof. [Verification](Source/ExtendedSQL/Private/ESQLConnection.cpp#L262-L335) checks the file checksum and uses world state and modification time to interpret a mismatch. A coarse timestamp alone cannot prove freshness. On Win64, [slot cleanup](Source/ExtendedSQL/Private/ESQLSlot.cpp#L515-L537) can remove stray sidecars beside checksum-matched immutable generations. The Linux reader preserves unexpected sidecars and refuses the generation. Never apply that cleanup to the working world's recovery log.

Test both process death and power loss. `NORMAL` can lose recent commits after a power failure. Use `FULL` for operations requiring that stronger guarantee and qualify it on the real device.

### Reproduction of a stale but valid save

This standalone experiment exercises SQLite on temporary files. It deliberately omits the WAL in one copy to show why an integrity check alone cannot establish freshness. It neither runs the Unreal plugin nor simulates power loss. The results matched across two Linux builds (Python 3.12.14 with SQLite 3.53.1, and Python 3.13.5 with SQLite 3.46.1).

| Observation after committing 10, checkpointing, then committing 5 | Result |
| --- | --- |
| Live connection | Total 15 |
| Isolated main-file copy with no WAL | Total 10 and `quick_check` returned `ok` |
| Direct serialization of the WAL database, or serialization after backup into memory | Header bytes 18 and 19 were both 2. Querying a fresh deserialized connection returned `SQLITE_CANTOPEN`. |
| SQLite backup to a separate file, switched to DELETE mode and closed | Both header bytes were 1. Deserializing returned 15 and `quick_check` passed. |
| Database created solely in memory | Serialized image reopened with total 15. |

Use Python 3.11 or later with SQLite serialization enabled. Keep this experiment isolated with one writer and no concurrent activity during the copy. A helper process makes the deliberately incomplete copy because opening and closing a second descriptor in the owner process can release [traditional POSIX file locks](https://www.sqlite.org/howtocorrupt.html).

```python
from contextlib import closing
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile

def inspect_image(data):
    with closing(sqlite3.connect(":memory:")) as reader:
        try:
            reader.deserialize(data)
            total = reader.execute("SELECT sum(n) FROM tally").fetchone()[0]
            return total, reader.execute("PRAGMA quick_check").fetchone()[0]
        except sqlite3.DatabaseError as error:
            return error.sqlite_errorname

def require_mode(connection, pragma, expected):
    actual = connection.execute(pragma).fetchone()[0]
    if actual != expected:
        raise RuntimeError((pragma, actual))

with tempfile.TemporaryDirectory() as folder:
    root = Path(folder).resolve()
    world, isolated, export = (root / name for name in ("world.db", "isolated.db", "export.db"))
    with closing(sqlite3.connect(world, isolation_level=None)) as live:
        require_mode(live, "PRAGMA locking_mode=EXCLUSIVE", "exclusive")
        require_mode(live, "PRAGMA journal_mode=WAL", "wal")
        live.executescript("""
            PRAGMA synchronous=FULL;
            PRAGMA wal_autocheckpoint=0;
            CREATE TABLE tally(n);
            INSERT INTO tally VALUES (10);
        """)
        require_mode(live, "PRAGMA wal_checkpoint(TRUNCATE)", 0)
        live.execute("INSERT INTO tally VALUES (5)")
        print("Live", live.execute("SELECT sum(n) FROM tally").fetchone()[0])
        # Disposable test only. Omit the WAL to demonstrate stale data.
        subprocess.run([
            sys.executable, "-I", "-c",
            "import shutil, sys; shutil.copyfile(sys.argv[1], sys.argv[2])",
            str(world), str(isolated),
        ], check=True)
        with closing(sqlite3.connect(isolated.as_uri() + "?immutable=1", uri=True)) as stale:
            print("Main only", stale.execute("SELECT sum(n) FROM tally").fetchone()[0],
                  stale.execute("PRAGMA quick_check").fetchone()[0])
        with closing(sqlite3.connect(":memory:")) as stage:
            live.backup(stage)
            for image in (live.serialize(), stage.serialize()):
                print("WAL source", list(image[18:20]), inspect_image(image))
        with closing(sqlite3.connect(export, isolation_level=None)) as target:
            live.backup(target)
            require_mode(target, "PRAGMA locking_mode=EXCLUSIVE", "exclusive")
            require_mode(target, "PRAGMA journal_mode=DELETE", "delete")
        data = export.read_bytes()
        print("Standalone", list(data[18:20]), inspect_image(data))
        assert inspect_image(data) == (15, "ok")
    with closing(sqlite3.connect(":memory:", isolation_level=None)) as plain:
        plain.executescript("CREATE TABLE tally(n); INSERT INTO tally VALUES (15);")
        print("Memory", inspect_image(plain.serialize()))
```

**Implication for the port.** Verify the revision and expected game state as well as the SQLite structure. Keep the [existing backup and DELETE conversion](Source/ExtendedSQL/Private/ESQLConnection.cpp#L887-L909) for a disk source. A byte-only provider should start from a pure memory world and verify every exported image can be reopened. Never upload a live database file as a save or infer portability from a successful `serialize` call. [SQLite backup API](https://www.sqlite.org/backup.html) · [Deserialize restrictions](https://www.sqlite.org/c3ref/deserialize.html)

## Delivery plan and release tests

The memory backend and platform save adapter need device qualification. The online client can proceed independently. Linux has host probes for native storage and needs qualification on the shipping server and filesystem. Port the editor only if the project's authoring hosts require it.

| Change | First deliverable | Evidence required to enable it |
| --- | --- | --- |
| 1. Identify capabilities | Preserve Win64 behavior. Record why each unsupported request failed. | Existing Windows suites and old-world fixtures pass. Unsupported operations leave no files or half-open sessions. |
| 2. Split portable gameplay transport | A packaged client can buy one item from a Windows host. | Verify no SQL dependency from the new client plugin in the build receipt. Drop the reply, reconnect and recover one grant. Revoke permission mid-request, switch users and restore an older timeline. |
| 3. Port memory and catalogs | Read a cooked item and create a disposable world on Linux, Android and iOS. | Build, cook and launch each target. Compare text ordering and release checksums with Win64. Reject damaged images, excess budgets and stale catalog revisions. Exercise replicas separately. |
| 4. Add managed snapshot providers | Save, quit and resume an offline campaign on a device. | Kill during collection, publication and callback delivery. Recover the expected revision and paired actor state. Test two damaged generations, transient read failure, missing ticks, cancellation after collection, replies after sign-out, shared suspend deadlines, quotas, protected storage, cloud conflicts and upgrades. |
| 5. Qualify a Linux authority | Recover an existing world and accept a reconnecting client. | Run two competing processes, disk-full and short-write injection, failed sync, checkpoint interruption, restart and old-release migration on the deployment volume. Verify every acknowledged full-sync receipt exactly once. |
| 6. Qualify each console and optional native backend | One supported configuration per approved SDK and storage API. | Pass platform-specific save, user, lifecycle and certification tests. Enable only the proven modules and roles for that target. |

### Test inventory

On Linux Server run the [native host probes and Unreal server tests](LinuxServer.md#verify-the-deployment), including `UnrealExtendedSQL.Session.LinuxServer` and `UnrealExtendedSQL.Persistence.LinuxSlots`. Require a packaged process restart with a committed receipt and a separate power-loss exercise.

Run [`UnrealExtendedSQL.Portable`](Source/ExtendedSQL/Private/Tests/ESQLPortableTests.cpp) and `UnrealExtendedSQL.Session.ResidentTextOrder` on Win64 and each proposed memory target with development automation enabled. The portable suite covers commit and rollback, query-only replicas, invalid images and Win64 and Linux Server native readback. It checks that SQLite itself rejects an update to the attached catalog. Memory-only targets also exercise unnamed temporary file refusal and one callback per rejected native request.

On memory-only targets also run `UnrealExtendedSQL.Portable.SaveEnvelope`, `UnrealExtendedSQL.Portable.PlatformSave`, `UnrealExtendedSQL.Portable.PlatformSaveRecovery` and `UnrealExtendedSQL.Portable.PlatformSaveRefusals`. The [codec tests](Source/ExtendedSQL/Private/Tests/ESQLSaveEnvelopeTests.cpp) cover malformed and mismatched records. The [session tests](Source/ExtendedSQL/Private/Tests/ESQLPlatformSaveTests.cpp) use a memory provider for collection order, upgrades, hidden row IDs, project checks, interrupted first saves, suspension, cancellation, stale sessions, budgets and deletion. Follow with [real provider tests](PlatformSaves.md#device-tests).

On an opted-in console Development build, the build rules stage [goods.db](Tests/Fixtures/goods.db) as UFS. Run `UnrealExtendedSQL.Portable.Catalog` without a path override. Require a pass and the log entry `Using the console UFS fixture staged with UnrealExtendedSQL.` A missing file fails the test. Console automation does not create a scratch directory or run the two invalid-image cases that write files. Check the build receipt to confirm this test dependency is absent in Test and Shipping. The [fixture test](Tests/test_console_catalog.py) checks its bytes and contents on the host.

For other packaged builds, stage the same database with `price = 37` for `id = 1` and pass `-ESQLPortableCatalog=<absolute UFS path>`. This override also works on consoles. Confirm that the catalog test passes and logs `Using the catalog supplied by -ESQLPortableCatalog.` Without the switch, non-console builds use an isolated fixture under `Saved`. That run cannot establish whether the cooked build can read the staged asset.

The existing [session tests](Source/ExtendedSQL/Private/Tests/ESQLSessionTests.cpp) also enable profile, queue and read-budget coverage on the memory backend. [Execution contracts](Source/ExtendedSQL/Private/Tests/ESQLExecutionTests.cpp) run in the editor. The separate `UnrealExtendedSQL.Session.Snapshots` test and [network tests](Source/ExtendedSQLNet/Private/Tests/ESQLReplicaTests.cpp) remain Windows-only. Require named tests in exported reports. An empty selection must fail qualification.

- **Core and storage** — `UnrealExtendedSQL.Session.ProfileAndLifecycle`, `UnrealExtendedSQL.Session.ProjectedWrite`, `UnrealExtendedSQL.Storage.Ownership`, `UnrealExtendedSQL.Storage.Recovery` and `UnrealExtendedSQL.Storage.WalBatch`. Keep the batching-specific assertions on backends that implement batching.
- **Recovery and upgrade** — `UnrealExtendedSQL.Persistence.Generations`, `UnrealExtendedSQL.World.ReleaseUpgrade` and the `UnrealExtendedSQL.Stress.Crash` and `UnrealExtendedSQL.Stress.Closed` test groups. Retain a played world from each supported prior release and a newer unsupported fixture.
- **Multiplayer** — `UnrealExtendedSQL.Network.Replica`, `UnrealExtendedSQL.Network.GuestCheckpoints`, `UnrealExtendedSQLGameplay.Rules.ControllerIntent` and `UnrealExtendedSQLGameplay.Rules.GuestViews`. Run separate host and client processes, including hosts and clients on different architectures.
- **Packaging and performance** — inspect Development and Shipping contents, launch without editor tools, time cold open and recovery, and measure p95/p99 game-thread stalls, worker latency, save time, memory high-water mark, bytes written and free space. Set thresholds against the game's actual frame and save budgets. Include the lowest supported device.

Archive the engine and SQLite versions, plugin revision, build configuration, device, filesystem or provider, enabled capabilities, test names, skipped cases and observed recovery revisions. Publish support per role and backend. A successful editor build or a passing Python authoring suite alone cannot qualify a game target.
