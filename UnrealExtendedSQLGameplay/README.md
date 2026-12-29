# Unreal Extended SQL Gameplay

Experimental Win64 runtime for Unreal Engine 5.6. This plugin is opt-in. It requires the sibling UnrealExtendedFoundation and UnrealExtendedSQL plugins. The runtime modules have no Slate dependencies. An [editor window](Docs/Editor.md) for gameplay databases is a separate module of the Unreal Editor. The game supplies its own content, actor queries, identity, clock, disclosure and presentation.

The [release and storage guide](Docs/Storage.md) covers all three earlier save versions. [Project SQL rules](Docs/SQLRules.md) describes how to generate a named question and a checked action for a project-owned profile. The [attribute guide](Docs/Attributes.md) includes committed Blueprint reads and host visibility changes.

## First run

Enable `UnrealExtendedSQLGameplay` in a project's plugin list. Add `ExtendedSQLRules` to the consuming C++ module if using the native API. Rules starts automatically. Select additional features in `Config/DefaultGame.ini`. Effects also loads Attributes.

```ini
[ExtendedSQLGameplay]
+Features=items
+Features=loot
```

On the host, use **Open Gameplay Sandbox** with profile `trial` for a disposable world. Use **Run Gameplay Plan** with profile `trial`, scope `forge`, issuer `ada`, request ID `first`, world milliseconds 0, expected revision −1 and the following plan. Check **Accepted** and **Output**.

```json
{"do":[
  {"do":"item_define","item":"ore","max_stack":20},
  {"do":"item_container_add","container":"bag","owner":"ada","slots":1},
  {"do":"item_give","item":"ore","count":5,"to":"bag"},
  {"do":"item_count","from":"bag","item":"ore"}
]}
```

To begin with a whole town instead, give **Open Gameplay Sandbox** the path of [Saltmere.db](Samples/Saltmere/README.md) in `Content` and watch the scope: its items, quests, dialogues and all other definitions are there. Such a database is made in the [Gameplay editor](Docs/Editor.md), and no plan has to install it ([guide](Docs/Content.md)).

The count is 5. The same plan can be built from [typed nodes](Docs/TypedSteps.md) in Blueprint or C++ instead of text. Submit the same intent and key to recover its original answer. Use a fresh key for a different action. Set **Preview** on a fresh request to execute validation and write checks without keeping the result. **Ask Gameplay Rule** and **Watch Gameplay Rule** accept a condition such as `{"ask":"item_count","from":"bag","at_least":5}`. They report unknown separately and consume no receipt. For one viewer, [Watch Gameplay Rule For Viewer](Docs/Extensions.md#show-a-decision-to-one-viewer) limits observation to approved comparisons.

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

Additional guides cover [event triggers](Docs/Triggers.md), [typed traits](Docs/Traits.md), [project extensions](Docs/Extensions.md), [scheduling](Docs/Scheduling.md), [live state](Docs/Live.md), [character transfers](Docs/Transfer.md) and the [Expedition integration test](Docs/Expedition.md).

## Acceptance

Use a new disposable directory for the [UE 5.6 probe](../UnrealExtendedSQL/Tests/Host/README.md). Substitute this plugin's `Tests/PrepareHost.ps1` for the host preparation command. Run `Automation RunTests UnrealExtendedSQLGameplay+UnrealExtendedSQL.Stress.Gameplay` with `-NullRHI`. The broader `UnrealExtendedSQL` filter covers the base regression suite including the parent audience policy. Run `python -B Tools/test_gameplay.py` to check feature metadata, dependency closure, source tampering and generated SQL. Regenerate the shipped operation indexes with `python -B Tools/gameplay.py manifests Features` when providers change. The indexes list explicit registrations with their declared arguments and answers, views and declared events. Projects can emit additional events. Run `python -B Tools/typednodes.py write` after a declaration changed.

When running the complete suite, pass an unused report directory to Unreal with `-ReportExportPath=<path>`. If another editor runs on the machine, add `-UDPMESSAGING_TRANSPORT_ENABLE=0`, or the messages between them can leave a warning that the verifier rejects. Run `python -B Tools/verify_automation.py <path>/index.json` after exit. The verifier compares discovered tests with the shipped source, flags missing or hidden cases and checks every status. The private project fixtures and the regenerated historical witness are optional for local runs. To exercise the real interaction provider, pass `-InteractionProvider` to the preparation script and `--interaction-provider` to the verifier. See the [provider guide](Docs/Interactions.md) for the host dependencies. For a comparison run, pass `--require-fixtures` to the verifier to reject any missing input. Keep project data out of this plugin.

Use `-ESGQuestSweep` on the Unreal command line and `--require-quest-sweep` on the verifier to require the additional SQL run for the 1,000 generated quest histories. This runs 3,000 quest instances with 64 session reopens, 1,000 rolled-back previews and 2,000 receipt replays. For a separate process interruption test, use [the two-process quest driver](Docs/Quests.md#process-interruption) on a newly prepared test host.

Add `--frame-report` to print all nine 100-hit samples with the read, preparation, write, publication and callback timings. Add `--require-frame-budget` for a separate performance gate. It fails if any sample exceeds 5 ms on the worker or 0.3 ms for submission and game-thread callbacks. This gate uses the timings captured by the test in the supplied report. It does not rerun the benchmark.

The probe enables all runtime features by default. Pass `-Features rules`, `-Features items,loot` or `-Features effects` to the preparation script and rebuild the editor target for smaller selections. Use a fresh user directory per run. For authored rules, [check plan rows and guest approvals](Docs/Extensions.md#check-viewer-coverage-before-publication) before staging. The [controller test](Tests/Network.md) uses two editor processes and checks the live replication driver on both.

For the transaction smoke test use the host guide's variables and build steps. Launch with `-ESGCheck` in editor game mode or after packaging. It verifies the selected providers, a failed second debit, a successful purchase, reopening the database and returning the receipt on a retry. With Items disabled, the compass is a Rules counter. With all features it also opens a world on the staged [example of the editor](Samples/Saltmere/README.md), gives a player an item of it, and opens the save again.

```powershell
& $Editor $Project -game -ESGCheck -unattended -nop4 -nosound -nullrhi "-UserDir=$Work/GameplayRun"
if ($LASTEXITCODE) { throw "Gameplay smoke test failed" }
$Run = Start-Process -FilePath $Game -ArgumentList "-ESGCheck -nullrhi -unattended -nosound -UserDir=`"$Work/GameplayShipping`"" -WindowStyle Hidden -PassThru -Wait
$Report = Get-Content -LiteralPath "$Work/GameplayShipping/Saved/ESGCheck.json" -Raw | ConvertFrom-Json
if ($Run.ExitCode -ne 0 -or !$Report.shipping -or !$Report.passed) { throw "Shipping gameplay smoke test failed" }
```

To test a version mismatch in a **disposable all-feature host**, keep the compiled modules and INI unchanged. Stage a Rules-only catalog with `python -B Tools/gameplay.py stage "$Work/Host/Content" rules --id survey`. Run the editor game smoke test in a new user directory. It must fail at `open` with a feature mismatch, before any plan executes. Run the preparation script again with the original selection and rebuild to restore the matching project.

Run `python -B -m unittest discover -s Tools` for the gameplay source and SQL authoring tests. The optional project comparisons take `-ESGProgressionFixture=<file>`, `-ESGAttributeDefs=<file>`, `-ESGEffectDefs=<file>`, `-ESGNarrativeFixture=<file>`, `-ESGActionFixture=<file>`, `-ESGLootFixture=<file>`, `-ESGQuestRouteFixture=<file>`, `-ESGWorldFixture=<file>`, `-ESGInventoryFixture=<file>` and `-ESGWorkshopFixture=<file>` on the Unreal test command. Add `-ESGWorldTrace=<output>` to compare the recorded balances with [verify_world.py](Tools/verify_world.py). Keep all private inputs and outputs outside the project. The [historical witness](Docs/Items.md) uses `-ESGItemArchive=<file>` in the prepared editor host. It is independent of the ten private inputs. The [automation verifier](Tools/verify_automation.py) reports missing external inputs separately. A local run without these fixtures still runs the independent synthetic models. The [editor tests](Tests/Editor/README.md) check the window and compare it with its HTML page.

Start with the [Blueprint example](Docs/BlueprintWorkflow.md) to install a question and a command without adding native providers. See the [intent and receipt guide](Docs/Rules.md) before updating a controller. The binding and request payloads include world identity and epoch, so rebuild both endpoints together. The gameplay save schema stays at release 4.

Use the [network cases](Tests/Network.md) for a live guest, including the [two-seat survey](Docs/Expedition.md) in a packaged Development game. For a packaged frame report append `-ESGBudget` to `-ESGCheck` in a full-feature build. Require both `budget.correct` and `budget.met_budget` for a timing pass. A successful smoke test by itself verifies functionality only.

Pass the full automation index and each packaged report to the same verifier. For example, run `python -B Tools/verify_automation.py index.json --require-fixtures --require-quest-sweep --shipping run1/Saved/ESGCheck.json --shipping run2/Saved/ESGCheck.json --require-shipping-budget`. Omit the final flag to inspect timing misses while still checking completeness, correctness, expiry counts and the reported totals.

The [recorded local results](Tests/Results.json) list the latest runs with their coverage and limits. Those of the release before are [kept beside them](Tests/Results-0.6.0.json), with the comparisons against private project inputs, the older worlds and the module selections. The [five paired journeys](Docs/Journeys.md) cover ten public and private variants. Use `-ESGJourneyTrace=<absolute prefix>` for a fresh run, then compare the control and interrupted records with [JourneyEvidence.json](Tests/JourneyEvidence.json).

## Boundaries

The normal evaluator runs on the game thread over the rows of a scope, which stay in memory after the first plan. A plan copies only the rows that it changes. Checking and attaching a scope that is read from the file happens on the SQL worker. Eligible batches of independent whole-pool hits and selected effect advances can run on the SQL worker with detached data. Host lookups, project providers and Blueprint calls stay on the game thread. See the [attribute frame limits](Docs/Attributes.md#verification-and-limits) and [effect checks](Docs/Effects.md). A checked SQL transaction compares its revision and atomically stores changed facts, events, entity records, module headers, clock and receipt. Every writer for those records must use this API. Scopes are transaction boundaries. Avoid putting an unbounded world in one scope. Raw records, plans, events, rejection details and provider metadata are private. Only expose project-approved projections. The plugin has no dependency on Tales of Trade. Definitions come from the tables that the [editor window](Docs/Editor.md) edits, from plans of the game, or from both ([guide](Docs/Content.md)). The world tables of the same file belong to the test world of the editor, and the runtime does not read them.

The production plan's normalized table layouts, independent machine and network qualification, catalog-specific migrations, scale and performance targets, and editor workflows require additional work. Do not treat the native tests as a release qualification.

## Test two independent installations

Use [QualifyConsumers.ps1](Tests/QualifyConsumers.ps1) after building a standard Win64 Development Editor host. Supply its marked root and a fresh output directory. Both projects start with Rules. The content-only project uses the three plugins’ built binaries and enables Items and Loot. The C++ project uses source copies and enables Effects, which loads Attributes. Each run checks the Blueprint feature query against actual registrations. The expanded selections also run two provider tests each. These installations verify module selection without authoring any screen or Blueprint graph.

```powershell
& ./Tests/QualifyConsumers.ps1 -Engine $Engine -PreparedHost $HostPath -Results "$Results/Consumers"
```

## Repeat the module selection tests

Use `Tests/QualifyProfiles.ps1` to build and launch eight selections using a disposable Unreal host. Provide the UE `Engine` folder, a fresh destination or an earlier marked probe, and a new results directory. The final preparation restores the full selection.

```powershell
& ./Tests/QualifyProfiles.ps1 -Engine $Engine -Destination "$Work/Probe" -Results "$Work/Profiles"
```

The full selection also runs the [Expedition survey](Docs/Expedition.md) with all thirteen modules. Each run checks the loaded modules against the expected dependency closure before and after play, a blocked purchase, replay after reopening, rejection of an older slot and a Blueprint upgrade to a new slot. The profiles cover Rules, trade, Effects, narrative, production, action, roguelike and full. These launches share the disposable native probe project. They measure module loading and persistence. Testing a specific game's gameplay or Blueprint integration requires that game's own inputs.

For typed checks of authored calls, run `Tools/gameplay.py audit` as shown in the [extension guide](Docs/Extensions.md). The operation index in each feature manifest identifies the supported question subset as well as all registered actions.
