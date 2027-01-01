# Unreal Extended SQL Gameplay

Experimental Win64 runtime for Unreal Engine 5.6. This plugin is opt-in. It requires the sibling UnrealExtendedFoundation (1.8 or later in the 1.x series) and UnrealExtendedSQL plugins. The runtime modules have no Slate dependencies. An [editor window](Docs/Editor.md) for gameplay databases is a separate module of the Unreal Editor. The game supplies its own content, actor queries, identity, clock, disclosure and presentation.

The [release and storage guide](Docs/Storage.md) covers all three earlier save versions. [Project SQL rules](Docs/SQLRules.md) describes how to generate a named question and a checked action for a project-owned profile. The [attribute guide](Docs/Attributes.md) includes committed Blueprint reads and host visibility changes.

## Inspect a plan

[Gameplay Event Inspector](../UnrealExtendedFoundation/Docs/GameplayEventInspector.md) shows requests and final results in non-Shipping builds. Submit from an action listener or set `Request.TraceContext` to the local owner for a standalone native request. Blueprint and host intent submissions supply their owner automatically. A save submitted in the reply inherits the originating action. Only the first disclosed commit emits a summary. Receipts, previews and private replies stay silent.

### Listen for committed changes

Use a Foundation message listener with a channel under `Extended.SQLGameplay` and payload `FESGCommitMessage` from `ESGMessages.h`. A host receives the profile ID, scope and revision once per affected category. Re-read the authorized view for that scope. A single plan can change several categories. These notifications carry no player, request, event body or receipt. Continue using SQL events and cursors for durable delivery, and the intent component for a player's private response.

A managed session publishes in its own game instance. For a standalone native session set `Request.MessageContext` to a local game owner. This works with the inspector disabled. A missing or expired owner, a failed or idle plan, a replay or a failed disclosure check sends nothing.

| Available with Foundation | Channel suffixes |
| --- | --- |
| 1.16 | `RewardCommitted`, `InventoryChanged`, `QuestChanged`, `DialogueChanged` |
| 1.17 | `RulesChanged`, `AttributesChanged`, `EffectsChanged`, `ProgressionChanged`, `LootChanged`, `DynamicActionsChanged`, `InteractionsChanged`, `DirectorChanged`, `ScenariosChanged`, `SimulationChanged` |

For example, two edits to an attribute and an applied effect send one `AttributesChanged` and one `EffectsChanged`. An offer can send `LootChanged` before any payout. A paid roll sends `RewardCommitted`. The [event list](Source/ExtendedSQLRules/Private/ESGCommitEvents.h) selects registered transitions, excluding custom events, periodic effect ticks, cues and retry attempts.

## First run

Enable `UnrealExtendedSQLGameplay` in a project's plugin list. Add `ExtendedSQLRules` to the consuming C++ module if using the native API. Rules starts automatically. Select additional features in `Config/DefaultGame.ini`. Effects also loads Attributes.

```ini
[ExtendedSQLGameplay]
+Features=items
+Features=loot
```

Open **Extended Framework → SQL Gameplay → Gameplay Database** to edit and rehearse gameplay records. You can [connect the Gameplay editor to Workbench tables and views](Docs/Content.md#use-an-extended-sql-workbench-project) or use a standalone SQLite file outside the plugin directory. The [editor guide](Docs/Editor.md) covers authoring and the [content guide](Docs/Content.md) explains how definitions are applied when a world opens.

For a disposable session, call **Open Gameplay Sandbox** on the host with a profile ID. Leave **Content** empty to begin without definitions or pass the path of your database. Use **Watch Gameplay Scope** to open a scope and settle due work. For a persistent session, stage and open a managed save as described below.

Build a plan with [typed nodes](Docs/TypedSteps.md) or JSON. Call **Run Gameplay Plan** with the host's scope, authenticated issuer, request ID and world time. Check **Accepted** and **Output**. Retry the same intent with the same key to recover the original answer. Give each new action a fresh key. Use **Preview** for a dry run. **Ask Gameplay Rule** and **Watch Gameplay Rule** report unknown separately and consume no receipt. [Watch Gameplay Rule For Viewer](Docs/Extensions.md#show-a-decision-to-one-viewer) limits observations to approved comparisons.

## Persist a world

From this plugin's directory, generate a **new** Extended SQL source project with Python 3.11 or later. The output contains the SQL tables, a selected feature list, source checksums and an INI fragment under `features`. Keep authored data outside the generated profile. The source check compares the generated files to the installed runtime contracts and runs the Extended SQL compiler. To update, generate alongside the old directory, review the diff and use the base plugin's [release and migration workflow](../UnrealExtendedSQL/Persistence.md) for existing saves. Never replace a live slot with a new seed.

```powershell
python -B Tools/gameplay.py create C:/MyProject/Database/trial items effects loot --id trial
python -B Tools/gameplay.py check C:/MyProject/Database/trial
```

To review a change, prepare a candidate directory with the same profile ID. The review checks the installed source against its lock and compiles the candidate against the current runtime. It reports added and removed operations, changed files and whether to review a save migration. The world plan compares exact schema text with the native releases. Versions 1 through 3 get the upgrade steps for a fresh slot. Altered schemas require a project migration. A feature removal requires a separate review of its outstanding work and saved data even if the world tables are unchanged. Locks detect local changes. Only accept content from trusted sources. A review never modifies a profile or migrates player saves.

```powershell
python -B Tools/gameplay.py create C:/MyProject/Database/candidate items effects loot quests --id trial
python -B Tools/gameplay.py review C:/MyProject/Database/trial C:/MyProject/Database/candidate
```

### Stage and open a managed save

Publish the selected providers from the installed plugin. Use the same profile ID and feature list you reviewed. The command uses Extended SQL's generated catalog publisher and stages the selected features, SQL and a resident `rule_feature` table. Repeating the command with identical inputs leaves the active generation unchanged.

```powershell
python -B Tools/gameplay.py stage C:/MyProject/Content items effects loot --id trial
```

With `--content C:/MyGame/Content.db` the definitions of the Gameplay editor go into the same catalog.

1. Enable the generated INI selection in the host. Package the `Content/ExtendedSQLGenerated/trial` directory as UFS. Avoid an older `Content/SQL/trial/world.sql`, which takes precedence. See [bundle installation](../UnrealExtendedSQL/Bundles.md).
2. Call **Open Gameplay World** on the host with profile `trial`, slot `campaign_a` and **Create If Missing**. For an existing world, disable creation to catch a mistyped slot. On failure, handle **Error** before sending gameplay plans.
3. The opener compares the resident feature versions and operation names with the loaded native modules and enables a 128-statement cache before publishing the session. A failed check closes the candidate. A newly initialized slot may remain on disk. Fix the feature selection and stage the matching build before retrying.
4. Drain outstanding work, use **Close SQL Profile**, then reopen through **Open Gameplay World** to validate a replacement slot. The game instance pumps the session.

For a world on version 1, 2 or 3, close the profile and call **Upgrade Gameplay World** with a fresh candidate slot. Follow the [operator guide](Docs/Storage.md) for migration, rollback, indexed reads and resumable pages.

For a custom native host use `ESG::Schema()` for the initial world, track `rule_scope`, configure the session's statement cache at open and pump the session normally. When opening generated bundles from C++, pass `&ESG::CheckCatalog` and `ESG::Releases()` to `UESQLSubsystem::OpenCheckedBundle`. Only install providers from trusted code. The runtime comparison checks version and registration names. Projects must bump the catalog version for incompatible semantic changes.

| Module | What the host can do |
| --- | --- |
| [Rules](Docs/Rules.md) | Declare facts and groups, evaluate conditions, transact, observe a scope, handle receipts, settle quotes and dispatch work |
| [Items](Docs/Items.md) | Allocate stacks and slots, reserve, equip and produce |
| [Attributes](Docs/Attributes.md) | Order modifiers, handle pools, spend and explain |
| [Effects](Docs/Effects.md) | Apply, stack, suppress, tick and retire contributions |
| [Dialogue](Docs/Dialogue.md) | Advance a conversation, vote and hand off a service |
| [Quests](Docs/Quests.md) | Follow evidence, branch, recover and claim |
| [Loot](Docs/Loot.md) | Roll, forecast, preserve and redeem offers |
| [Progression](Docs/Progression.md) | Quote and buy ranks, grant, reset and discover |
| [Dynamic Actions](Docs/DynamicActions.md) | Capture a build and run its activation |
| [Director](Docs/Director.md) | Select, place, admit and release encounters |
| [Interactions](Docs/Interactions.md) | Inspect offers, claim, complete and revoke |
| [Scenarios](Docs/Scenarios.md) | Admit participants, checkpoint, extract and settle |
| [Simulation](Docs/Simulation.md) | Allocate resources, advance scenes and settle buffered work |

Four guides belong to every project: [content](Docs/Content.md) brings what you make in the [Gameplay editor](Docs/Editor.md) into a world and into every save, [host work](Docs/HostWork.md) opens a world, settles what becomes due and cleans up, [guest views](Docs/GuestViews.md) show each player what they may see and carry decisions back, and [scenario files](Docs/Testing.md) test rules and content without C++.

Additional guides cover [event triggers](Docs/Triggers.md), [typed traits](Docs/Traits.md), [project extensions](Docs/Extensions.md), [scheduling](Docs/Scheduling.md), [live state](Docs/Live.md) and [character transfers](Docs/Transfer.md).

## Acceptance

Run `python -B -m unittest discover -s Tools` in the plugin directory. When native provider declarations change, regenerate the feature indexes with `python -B Tools/gameplay.py manifests Features` and the typed steps with `python -B Tools/typednodes.py write`.

For a full native run, enable all runtime features in an editor project. Use `Automation RunTests UnrealExtendedSQLGameplay` with `-ESGVerifyImages` and a fresh `-ReportExportPath=<folder>`. Check the exported index with `python -B Tools/verify_automation.py <folder>/index.json`. Add `-ESGQuestSweep` and `--require-quest-sweep` for the persistent quest checks. Use `--frame-report` for attribute timings.

The [30 December run](../Tests/IntegratedVerification.md#full-sql-gameplay-run) records the source inventory, editor layout, warning checks and optional world fixture. See [Frame300 timing](../Tests/IntegratedVerification.md#frame300-timing) for the separate performance limits.

Keep project [scenarios](Docs/Testing.md) in a separate folder. Pass the same folder to Unreal with `-ESGScenarios=<folder>` and to the verifier with `--scenarios <folder>`. To check an authored database on its own, run [Content.File](Docs/Content.md#try-and-test).

## Boundaries

The normal evaluator runs on the game thread over the rows of a scope, which stay in memory after the first plan. A plan copies only the rows that it changes. Checking and attaching a scope that is read from the file happens on the SQL worker. Eligible batches of independent whole-pool hits and selected effect advances can run on the SQL worker with detached data. Host lookups, project providers and Blueprint calls stay on the game thread. See the [attribute frame limits](Docs/Attributes.md#verification-and-limits) and [effect checks](Docs/Effects.md). A checked SQL transaction compares its revision and atomically stores changed facts, events, entity records, module headers, clock and receipt. Every writer for those records must use this API. Scopes are transaction boundaries. Avoid putting an unbounded world in one scope. Raw records, plans, events, rejection details and provider metadata are private. Only expose project-approved projections. Definitions come from the tables that the [editor window](Docs/Editor.md) edits, from plans of the game, or from both ([guide](Docs/Content.md)). The world tables of the same file belong to the test world of the editor, and the runtime does not read them.

The production plan's normalized table layouts, independent machine and network qualification, catalog-specific migrations, scale and performance targets, and editor workflows require additional work. Do not treat the native tests as a release qualification.
