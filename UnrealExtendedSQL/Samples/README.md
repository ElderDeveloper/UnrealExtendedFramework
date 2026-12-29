# Independent consumers for Unreal Engine 5.6.1

Use Windows x64 with the UE 5.6 C++ build tools, PowerShell 7 and Python 3.11+ with SQLite 3.37+ for authoring. Both applications use the runtime plugin **UnrealExtendedSQL**, its sibling **UnrealExtendedFoundation** and the engine's **SQLiteCore**. Neither application uses the network module. The packaged applications need no sample host, editor, Python or game plugin.

## Reproduce the samples

From the UnrealExtendedSQL directory, run the following in PowerShell. Choose a new directory for every attempt. The runner first builds a disposable project to generate two Blueprint assets and the test catalog. The two independent projects receive only those inputs and the relevant plugin sources. The first consumer produces the reusable editor DLLs for the content-only project. Its Shipping target cannot compile with probe-only hooks.

```powershell
$Engine = 'C:/Program Files/Epic Games/UE_5.6/Engine'
$Work = Join-Path $env:TEMP ("ESQL-" + [guid]::NewGuid().ToString('N'))
python -B ./Tests/Release.py build $Engine $Work --samples
if ($LASTEXITCODE) { throw 'Review the failed step in the work directory' }
```

[Samples.py](../Tests/Samples.py) packages both projects and verifies two launches per project with separate user directories. Find their cooked packages under `$Work/<name>/Saved/StagedBuilds/Windows`. Keep the generated projects if you are developing from them. Release archives need only approved staged content and the reports described in [release qualification](../Tests/Release.md). Keep symbols privately with the corresponding build.

## BlankSQL

Open `$Work/BlankSQL/BlankSQL.uproject`. This project has no Source directory. The generated **BP_Starter** inherits from Unreal's GameModeBase. Its BeginPlay opens the `starter` memory profile, binds the integer 42 to `minimum`, then calls **Read Named Query** with `answer`. The scalar contract requires exactly one row. Success writes a **BP_Receipt** save named `SQLVerified` and exits. An absent receipt or timeout fails verification.

To use the same workflow in a blank project, copy the two prepared plugin directories including matching Win64 editor binaries and their module manifests. Keep the source and C++ toolchain for packaging. Enable UnrealExtendedSQL, copy [Content/SQL](BlankSQL/Content/SQL) and stage the SQL folder as UFS using [the packaging settings](BlankSQL/Config/DefaultGame.ini). The editor workbench additionally needs the plugin's Tools folder for authoring. Use **Open SQL Memory Profile** with a lower-case profile ID, check the boolean and error outputs, then read by contract ID. Connect failure pins to your own error UI. Supply trusted `world.sql`, `query.sql` and `query.contract.json` files. The optional `profile.json` configures tracking and budgets. A pair of `command.sql` and `command.contract.json` files adds a checked write. All contracts load before readiness. Data lives in memory until the session closes. Never construct those files from a guest request.

The [market example](BlankSQL/Content/SQL/market) demonstrates [subscriptions and history](../Subscriptions.md). In your Blueprint, open `market`, enable history, and watch `lookup` with integer input `id` set to 1. Bind **Execute Named SQL Command** with `raise_cost` and the same input to a button. Read **On Results** using field ID `amount`. The first response is 10 and each successful click increases it by one.

## SQLConsumer

Open [the C++ startup module](SQLConsumer/Source/SQLConsumer/SQLConsumer.cpp). The staged catalog seeds a durable world with a score of 120. A checked command adds seven, then `Suspend` drains the writer. Version two adds a bonus column in a new candidate. The old world keeps 127 and the new one returns 129. A fresh user directory is required because this example deliberately keeps both files.

For an upgrade, retain the complete old release declarations, verified generation, catalog and matching executable. Append the target schema, migration, checks and immutable release checksum. At a loading barrier call [FESQLWorld::Prepare](../Tests/Host/Worlds.md) with a fresh destination and validate the returned version, renames and data. Test the newest and oldest supported releases. Publish verified files through the [slot API](../Tests/Host/Slots.md). Never overwrite an active database or open a new generation with an old binary.

## Extend the plugin

- Runtime modules depend on `ExtendedSQL`. Open through `UESQLSubsystem::OpenSession` for automatic game-instance updates, or own an [FESQLSession](../Source/ExtendedSQL/Public/ESQLSession.h) and call `Update` on the game thread. Register trusted named contracts during load. Submit typed parameters and handle refusals and close callbacks. Use `OnCollect` for game state that must join a snapshot.
- Add [typed packs](../Packs.md) at the loading barrier. Bind a local [report policy](../Tests/Host/Reports.md) only after defining consent, access and retention.
- A co-op project can add the [`ExtendedSQLNet` module](../Networking.md) and register a versioned command factory on the authority before the first login. Resolve identities on the server.
- Put custom field handling in an editor module. Implement [IESQLEditorExtension](../Source/ExtendedSQLEditor/Public/ESQLExtensions.h), register a stable ID and version, retain the token and unregister on shutdown. The [credits example](../Tests/Host/Source/ESQLExampleExtensions) shows the lifecycle. Keep editor dependencies out of runtime Build.cs files.

## Expedition

[Expedition](Expedition) is a project folder for the editors, not an application. It has six tables in two databases, two views, five queries, replication policies, a migration and display hints, all in the format of the [authoring tools](../Tools/README.md). Open it under **Extended Framework → SQL → SQL Workbench**, or in the page `Documents/UnrealExtendedSQLEditor.html`, which carries a copy of these files. After a change run `python -B Tests/EditorParity/embed.py`, or the [parity tests](../Tests/EditorParity/README.md) fail.
