# Integration checks for 30 December 2026

These checks use the Win64 working tree based on `789c6a32`, including the fixes in this pass. The date refers to the integration run. A local provider, a mock or a demo project cannot establish that a production account works.

The review covered 77 non-merge commits dated 30 December in the local time zone, plus Stonehollow's `64abeefd` game changes. The UE 5.9.0 editor target built on Win64. The final combined Stonehollow report contains 226 clean passes, nine passes with warnings, zero failures and zero pending cases. The two rows for Stonehollow below are parts of this one run.

An earlier `Stonehollow.` run discovered all 160 game tests but disabled audio. The combined run used `-AudioMixer` and recorded all nine measurements from `Stonehollow.Voice.Acoustics.Playback`. The four new checks for item pictures, notice ordering and night door seals passed. The log also contains two Wintab version query errors and two unnamed failed-condition messages before the test queue started. None are attributed to a case in the exported report.

The historical results below predate Foundation 1.16. Use the [message verification matrix](../UnrealExtendedFoundation/Docs/MessageVerification.md) for the current filters, including the separate network PIE test.

## Where to find the results

| Area | Evidence and remaining checks |
|---|---|
| Saves, upgrades and profile isolation | [Save compatibility](#save-compatibility) and [cross-engine checks](../UnrealExtendedSave/README.md#cross-engine-checks) |
| Placement previews, geometry and authority | [Placement automation](../UnrealExtendedGameplay/Docs/Placement.md#editor-automation) and [Foundation measurements](../UnrealExtendedFoundation/Docs/AssetManagement.md#yerleşim-pilotu) |
| Controls, settings, audio, loading, Debug and performance | [PlanTrial verification](PluginPlans/Verification.md) |
| Local recording, playback and reporting | [Analytics verification](../UnrealExtendedAnalytics/Docs/Verification.md) and [host setup](../UnrealExtendedAnalytics/Docs/Host.md) |
| Provider authentication, storage, leaderboards and social features | [Provider checks](#provider-checks), [Meta](../UnrealExtendedMeta/README.md), [Firebase](../UnrealExtendedFirebase/README.md) and [Discord](../UnrealExtendedDiscord/README.md) |
| SQL authoring, quests and timing | [Native editor](#native-editor), [durable quest histories](#durable-quests) and [Frame300 measurements](#frame300-timing) |

## Combined editor results

| Win64 editor | Scope | Result |
|---|---|---|
| UE 5.8.4 PlanTrial | 42 Foundation, 38 SQL, 20 EOS, 17 Gameplay, seven Quest, three Steam and one each for Save, SQL Gameplay and the chest | 124 clean passes and six passes with warnings. The separate chest trace check verified one payout. |
| UE 5.8.4 PlanTrial | [Placement PIE](PluginPlans/Placement/PlanTrialPlacement.cpp) on the Entry map | Passed under NullRHI and offscreen D3D11. Both handlers delivered their deferred outcomes, and closing the interaction released the claim. |
| UE 5.9.0 Stonehollow | All 160 `Stonehollow.` cases, including 22 UI tests | 156 clean passes and four with HTTP connectivity probe timeouts. |
| UE 5.9.0 Stonehollow | Framework settings and input, Foundation, Gameplay, Quest action routes, offline providers and Save diagnostics | 70 clean passes and five passes with warnings. All 75 selected cases were present. |

The two combined runs exercise unsupported and busy EOS operations, invalid melee shapes, reentrant callbacks and an expired Steam upload. These paths deliberately emit diagnostics. In PlanTrial the delayed EOS repeat summary fell inside an SQL asset stress case. No live provider sign-in was needed.

The initial runs exposed several fixture errors. Editor modules now reuse test tags declared in runtime modules. The chess test unlinks its controller without calling `SwitchController` with a null argument. Temporary worlds that tick physics or destroy actors register with the engine. The targeting and player-settings fixtures explicitly identify the local controller. A new `LocalBeforeWorld` test verifies that the upscaler can find a sibling setting through its owning subsystem during startup.

## Repeating the combined editor checks

### Stonehollow on UE 5.9

From the framework root inside Stonehollow, set `$editor` to the 5.9 `UnrealEditor-Cmd.exe` path. Build `StonehollowEditor` for Win64 Development first. The voice test needs an available Windows audio output. The count below belongs to this revision.

```powershell
$game = (Resolve-Path ../../Stonehollow.uproject).Path
$run = [guid]::NewGuid().ToString('N')
$out = Join-Path (Split-Path $game) "Saved/Automation/Combined-$run"
$selection = @(
    'Stonehollow.',
    'UnrealExtendedGameplay.Placement',
    'UnrealExtendedGameplay.Animation.Melee.ValidationAndReentrancy',
    'UnrealExtendedGameplay.InteractionSystem.Regression',
    'UnrealExtendedGameplay.SoftCollision',
    'UnrealExtendedGameplay.Chess.InputLifetime',
    'UnrealExtendedGameplay.Targeting.SwitchAndRelease',
    'ExtendedFoundation.GameplayTrace',
    'ExtendedFoundation.Platform.Lobbies',
    'UnrealExtendedSteam.Platform',
    'UnrealExtendedEOS.Platform',
    'QuestPlugin.Editor.ActionRoutes',
    'UnrealExtendedSave.UnsavedMarks',
    'UnrealExtendedEOS.Lobbies',
    'UnrealExtendedFramework.ModularSettings',
    'UnrealExtendedFramework.Input.InspectorReflection'
) -join '+'
& $editor $game -unattended -nop4 -nosplash -AudioMixer -NoSteam -NoAnalytics -NoSaveConfig -NoLiveCoding -NullRHI `
    "-EditorLayoutINI=Stonehollow-$run.ini" "-ExecCmds=Automation RunTests $selection" `
    '-TestExit=Automation Test Queue Empty' "-ReportExportPath=$out"
if ($LASTEXITCODE) { throw 'Stonehollow automation failed' }
$report = Get-Content -LiteralPath "$out/index.json" -Raw | ConvertFrom-Json
$gameCases = @($report.tests | Where-Object { $_.fullTestPath -like 'Stonehollow.*' })
if ($report.tests.Count -ne 235 -or $gameCases.Count -ne 160 -or
    $report.succeeded + $report.succeededWithWarnings -ne 235 -or
    $report.failed -or $report.inProcess -or $report.notRun) { throw 'Incomplete Stonehollow run' }
$gameCases | Where-Object { $_.warnings } | Select-Object fullTestPath, warnings
```

### PlanTrial on UE 5.8

Use a short, fresh directory outside this repository. [The trial builder](PluginPlans/integration.py) enables all 19 reviewed plugins. It selects offline provider fixtures, the Save suite, modular settings, named SQL rules and both item variant regressions. `PlanTrial.Messages.Catalog` checks the live channels against the reviewed inventory copied into `Config/PlanTrialChannels.txt`. Regenerate the trial after changes to the inventory or plugin set. The results above predate this expanded selection. The trial enables all thirteen SQL Gameplay features, sets the online subsystem to Null and uses local cloud storage. The location of the editor layout matters. An existing open Gameplay Database tab blocks tests that need exclusive control of the tab.

```powershell
$engine = 'C:/Program Files/Epic Games/UE_5.8/Engine'
$trial = 'D:/Trials/Integration'
$project = python -B Tests/PluginPlans/integration.py prepare $trial
if ($LASTEXITCODE) { throw 'Trial preparation failed' }
& "$engine/Build/BatchFiles/Build.bat" PlanTrialEditor Win64 Development "-Project=$project" -WaitMutex
if ($LASTEXITCODE) { throw 'Trial build failed' }
$editor = "$engine/Binaries/Win64/UnrealEditor-Cmd.exe"
$common = @($project, '-unattended', '-nop4', '-nosound', '-nullrhi', '-NoSteam', '-NoAnalytics',
    '-NoSaveConfig', '-EditorLayoutINI=IntegrationTrial.ini', '-TestExit=Automation Test Queue Empty')
$filter = python -B Tests/PluginPlans/integration.py filter
& $editor @common "-ExecCmds=Automation RunTests $filter" "-ReportExportPath=$trial/Reports/Integration"
if ($LASTEXITCODE) { throw 'Combined editor tests failed' }
python -B Tests/PluginPlans/integration.py check "$trial/Reports/Integration/index.json" "$trial/Saved/ChestTrial.json"
if ($LASTEXITCODE) { throw 'Integration evidence incomplete' }
& $editor @common '-ExecCmds=Automation RunTests PlanTrial.Placement.PIE' "-ReportExportPath=$trial/Reports/Placement"
if ($LASTEXITCODE) { throw 'Placement trial failed' }
python -B Tests/PluginPlans/integration.py check-pie "$trial/Reports/Placement/index.json"
```

The chest trace comes from the same fresh trial as the report. A duplicate reward or a callback attributed to a different attempt fails verification. The [PIE test](PluginPlans/Placement/PlanTrialPlacement.cpp) starts and ends a standalone local play world. The default command exercises spatial queries and commit handlers without rendering a frame. Live provider accounts and replication need separate checks.

### Rendered placement check

For a rendered run, reuse the prepared trial and editor above. Start with a fresh user directory. The extra switch adds eight evaluations to the same PIE session and captures the game widget with its HUD.

```powershell
$view = "$trial/PlacementView"
& $editor $project -unattended -nop4 -nosound -NoSteam -NoAnalytics -NoSaveConfig -RenderOffscreen -dx11 `
    -PlacementDebugShot "-UserDir=$view" -EditorLayoutINI=PlacementVisualCheck.ini `
    '-ExecCmds=Automation RunTests PlanTrial.Placement.PIE' '-TestExit=Automation Test Queue Empty' `
    "-ReportExportPath=$view/Report"
if ($LASTEXITCODE) { throw 'Rendered placement trial failed' }
python -B Tests/PluginPlans/integration.py check-pie "$view/Report/index.json"
if (!(Test-Path "$view/Saved/PlacementDebug.png")) { throw 'Missing placement screenshot' }
```

Inspect the [reference capture](PluginPlans/Placement/PlacementDebug.png) from UE 5.8.4. From left to right the supports are a floor, a wall, a ceiling and a 30° incline. The green top row accepts all four. The red lower row shows the orientation refusals on the first three supports and reports a slope limit of 10° on the fourth. The test also checks the hit component, contact position, normal, orientation, status and presence of refusal text. The screenshot needs visual review.

## Save compatibility

The [SaveCheck runner](../UnrealExtendedSave/Scripts/check_engines.py) built isolated Win64 Development projects in ascending engine order. Each editor and packaged game read its own sample and all earlier samples. All 63 editor cases passed without warnings. The six processes confirmed 21 readbacks across six files.

| Engine | Editor tests | Editor files read | Packaged files read |
|---|---:|---:|---:|
| 5.6.1 | 21/21 | 1 | 2 |
| 5.8.4 | 21/21 | 3 | 4 |
| 5.9.0 | 21/21 | 5 | 6 |

These runs used Save 0.2.0 with Foundation 1.12 and slot format 3. Save 0.3.0 with Foundation 1.13 and slot format 4 came after them and has not been built in Unreal yet. It gives Steam the last saves while the game closes, lets each save name the ones before it, and finishes a delete that a crash cut off. The later suite adds queued writes, interrupted deletes, malformed files, stale cloud revisions, changes of game and reentrant callbacks. Both the standalone runner and PlanTrial now require every Save test found in the source. Repeat the engine runs to cover the current suite.

`SaveObjects` restored marked variables and a complete save object together without rolling back the newer profile. `Values` restored mutual references, inner objects and renamed classes. `RequestNowBlockedAndClosing` verified that five requests coalesced and that both queued slots and the profile survived game-instance shutdown. It ran without the earlier index read warning after [the writer](../UnrealExtendedSave/Source/ExtendedSave/Private/ESaveFile.cpp) started waiting for pending platform I/O before readback. Closing a real game window during a write remains untested.

`PackagedText` checks the editor-only filter on the archive and the handling of older build descriptors. Separately, the updated 5.9.0 editor read pre-fix 5.6.1 and 5.8.4 editor samples. The updated 5.9.0 game read the corresponding packaged samples. These were generated fixtures. Transferring unmarked editor data to a game and migrating real player saves require the [migration checks](../UnrealExtendedSave/README.md#versions-and-migrations).

## Provider checks

### Firebase

The [offline Firebase groups](../UnrealExtendedFirebase/README.md#local-emulators--automated-testing) ran on three Win64 Development Editor hosts. UE 5.6 ran with the C++ SDK disabled and with 14.2.0 linked. UE 5.8.4 ran without the SDK. Each report contained all 41 offline tests declared by the source, with zero failures or skips. The Admin clock-skew fixture produced one expected warning per run.

The UE 5.6 hosts ran three additional tests against the local `demo-efb-tests` emulators. REST covered authentication, Firestore, Realtime Database, Storage and a required cloud save round trip. The callable test exercised the echo and leaderboard functions. The SDK-linked run exercised native Auth, Firestore and Storage. Realtime Database reported its expected REST fallback for the local HTTP endpoint. The reference project passed four function tests, eight rules checks and one concurrent statistics test.

UE 5.8.4 built an Android ARM64 Development APK using C++ SDK 14.2.0, Crashlytics and a disposable demo configuration. The merged manifest disabled automatic collection for Analytics and Crashlytics and automatic registration for Messaging. It included the notification permission and forwarding service. The APK contained the native Crashlytics libraries and Java bridge. D8 warned about Kotlin metadata in Firebase dependencies. Check the target toolchain and exercise optimized Shipping builds before release.

The live probe used mock HTTP only. See the [release checks](../UnrealExtendedFirebase/README.md#release-checks) for physical devices, signed builds, symbol uploads, live services and dedicated servers.

### Meta and peer providers

The [Win64 Meta trial](../UnrealExtendedMeta/README.md#win64-editor-and-saved-catalog) used UE 5.8.4, Foundation 1.12.0 and the Off profile. All 117 expected entries passed with NullRHI. The run covered six Meta tests, two identity examples, a catalog fixture, 22 Foundation platform tests, nine Discord tests, 33 Firebase tests and 44 PlayFab tests. The Firebase Admin clock-skew fixture generated one warning.

Two scoped game instances exercised cancellation and account changes. Exporting and reopening the gameplay trace preserved both request IDs and outcomes without the synthetic credentials. A second process ran `EFAssetAudit -Providers -RequireComplete` and found the [saved catalog](../UnrealExtendedMeta/Tests/Trial/MetaTrialCatalog.cpp) through the Meta provider with one package visited and zero coverage gaps. A separate [five-test Quest run](../UnrealExtendedMeta/Resources/Quest/README.md) confirmed that the SDK-free host registered no Quest store.

On Windows, the [offline validator](../UnrealExtendedMeta/Scripts/validate.py) passed 422 checks across seven module constructors. The 60 Python tests covered 25 trial and package cases, 26 backend cases and nine identity cases. Device callbacks, native SDK behavior, store approval and production sign-in require separate verification.

## SQL authoring

### Full SQL Gameplay run

The UE 5.8.4 Win64 editor discovered all 653 distinct cases in the [source inventory](../UnrealExtendedSQLGameplay/Tools/verify_automation.py). With all 13 runtime features and `-ESGVerifyImages`, the exported index contained 641 successes without warnings, 12 with warnings and no failed or pending entries. The 26 desktop steps ran with no step errors.

The verification script rejected the summary. It requires zero warnings. Each of the 12 warnings was a three-second timeout from the background HTTP connectivity probe. The original report is unchanged. One successful entry, `Quests.OldWorlds`, explicitly skipped its comparison because it needed a file from an earlier release. The full run checked Workbench tab registration. The configured Workbench run below exercised the rest of that path.

The dedicated SQL host was copied before the Quest and chest test tags moved out of editor modules. Its startup log contains five handled tag assertions. The rebuilt PlanTrial host ran the 130 combined tests without those assertions. The full SQL run and the combined run used separate reports.

Use the [UE 5.8 trial](#plantrial-on-ue-58) above. Run from the framework root. Each attempt gets a fresh layout, user directory and output folder.

```powershell
$run = [guid]::NewGuid().ToString('N')
$out = "$trial/Reports/SQL-$run"
$steps = (Resolve-Path UnrealExtendedSQLGameplay/Tests/Editor/steps/day.json).Path
$features = 'rules+attributes+dialogue+director+dynamic_actions+effects+interactions+items+loot+progression+quests+scenarios+simulation'
& $editor $project -unattended -nop4 -NoSteam -NoAnalytics -NoSaveConfig -NoSound -NullRHI `
    "-UserDir=$out/User" "-EditorLayoutINI=SQL-$run.ini" -ESGVerifyImages "-ESGExpectedFeatures=$features" `
    "-ESGSteps=$steps" "-ESGOut=$out/Steps" -ESGSize=1600x960 `
    '-ExecCmds=Automation RunTests UnrealExtendedSQLGameplay' '-TestExit=Automation Test Queue Empty' `
    "-ReportExportPath=$out/Automation"
if ($LASTEXITCODE) { throw 'SQL Gameplay automation failed' }
python -B UnrealExtendedSQLGameplay/Tools/verify_automation.py "$out/Automation/index.json" --frame-report
```

The test queue alone took over 46 minutes on this machine. Allow more than 30 minutes for a full run. Use `-ESGQuestOldWorlds=<file>` and the verifier's `--require-fixtures` when an earlier release's played-world fixture is available.

### Native editor

The initial UE 5.8.4 session restored an existing Gameplay Database tab. Five tests refused to take over its script context. A fresh editor layout and isolated user directory allowed all six `UnrealExtendedSQLGameplay.Editor` cases to pass without warnings. A separate configured `WorkbenchProject` run used the [synthetic catalog](../UnrealExtendedSQLGameplay/Tests/Editor/Workbench/profile.json) and exercised the publish, merge and reopen path in temporary workspaces.

The [scripted window checks](../UnrealExtendedSQLGameplay/Tests/Editor/README.md) also rendered offscreen with D3D11. The screenshots were 1600 × 960, 880 × 700 and 3840 × 2160 at 2.25 scale for the last run. All 26 desktop steps, five narrow steps and 26 high-DPI steps matched the respective NullRHI results in the comparison tool. Comparing with the separate HTML editor remains open.

The [gate repair scenario](../UnrealExtendedSQLGameplay/Docs/Testing.md#try-the-gate-repair) passed in a separate `-ESGVerifyImages` run. Its nine answers demonstrate that a refused multi-step plan restores the materials it would have spent. The retry after adding rope recorded one repair.

### Durable quests

The isolated UE 5.8.4 run selected all 44 `UnrealExtendedSQLGameplay.Quests` entries and `UnrealExtendedSQLGameplay.Attributes.Frame300` with `-ESGVerifyImages -ESGQuestSweep`. All 45 report entries had successful states. One logged an HTTP connectivity timeout. The `OldWorlds` case explicitly skipped its comparison because no earlier release's played-world fixture was supplied. That leaves 43 quest cases and the attribute test exercised.

The [quest verifier](../UnrealExtendedSQLGameplay/Tools/verify_automation.py) confirmed 1,000 histories, 3,000 persisted runs, 64 session reopens, 1,000 preview rollbacks and 2,000 receipt replays.

### Frame300 timing

The [attribute test](../UnrealExtendedSQLGameplay/Docs/Attributes.md) applies nine batches of 100 hits across 300 owners. The [report reader](../UnrealExtendedSQLGameplay/Tools/verify_automation.py) checks the nine samples in order. The worker must stay below 5,000 µs and callbacks plus submission must stay at or below 300 µs.

| UE 5.8.4 Development editor | Worker range in µs | Over budget | Callbacks and submission in µs | Over budget |
|---|---:|---:|---:|---:|
| Quest sweep and concurrent builds, `-ESGVerifyImages` | 7,684–10,497 | 9/9 | 49,887–63,290 | 9/9 |
| Focused run after builds, `-ESGVerifyImages` | 5,479–13,561 | 9/9 | 30,800–45,913 | 9/9 |
| Full SQL Gameplay suite, `-ESGVerifyImages` | 9,184–60,303 | 9/9 | 46,598–67,949 | 9/9 |
| Focused run while the SQL suite was active, default settings | 3,594–6,770 | 4/9 | 103–679 | 2/9 |
| Focused run after the SQL suite exited, default settings | 3,059–3,926 | 0/9 | 57–246 | 0/9 |
| Independent repeat after the SQL suite exited, default settings | 3,407–4,515 | 0/9 | 67–131 | 0/9 |

Both default runs after the full suite exited passed `frame_report(report, require_budget=True)`. All 18 samples met both limits. While another SQL editor was active, worker frames 0, 2, 6 and 8 and callback frames 0 and 7 missed the limits in the focused default run. The image verification runs include extra work to compare database states. The full suite still misses the limits in that configuration.

To repeat the timing check in the prepared PlanTrial editor, select `UnrealExtendedSQLGameplay.Attributes.Frame300` alone, omit `-ESGVerifyImages` and export to a fresh directory. From `UnrealExtendedSQLGameplay/Tools`, read the focused report with the following command. The full-suite verifier separately checks the entire inventory.

```powershell
python -B -c "import json,sys,verify_automation as v; print(v.frame_report(json.load(open(sys.argv[1], encoding='utf-8-sig')), require_budget=True))" "$out/index.json"
```

### Authoring tools

The Windows editor helper reads commands from a pipe. A Git subprocess inherited that pipe and a profile inside a repository stalled on its first request. Both Git probes now have closed input. A second failure occurred when a profile acquired its own repository while the editor was open. The helper now locates the closest repository before reusing an index result. The three cache checks in `test_esql_live.Proof` and the twelve `test_esql_serve` cases passed with the temporary profiles inside a Git checkout.

Two fresh, content-free profiles with all 13 runtime features produced byte-identical `features/lock.json` files. The profile check passed, review found no changed files and staging produced 25 files with no waiting outputs. The [release workflow](../.github/workflows/extended-sql-release.yml) still requires two independent machines.

The same profile and four focused tests also ran under each engine's own Python distribution. All three generated the same lock file as the two local profiles. The focused tests are `test_esql_live.Proof` and `test_esql_serve.Serve.test_a_number_as_unreal_writes_it`.

| Engine | Python | SQLite | Focused tests |
|---|---|---|---:|
| 5.6.1 | 3.11.8 | 3.43.1 | 4/4 |
| 5.8.4 | 3.11.8 | 3.43.1 | 4/4 |
| 5.9.0 | 3.13.17 | 3.50.4 | 4/4 |

| Suite | Result |
|---|---|
| SQL authoring tools | 309 passed in a single Windows run, including both junction cases and the nested-repository regression. |
| SQL Gameplay tools | 66 passed. Three checks require the separate Gameplay HTML editor. |
| SQL Workbench parity tools | Nine passed. Fourteen browser checks require the separate SQL HTML editor. |

Run these commands from the repository root with an empty temporary directory. The Windows path tests create junctions inside that directory. Set `ESQL_PAGE` and `ESG_PAGE` to the respective HTML files to include the optional page tests.

```powershell
python -B -m unittest discover -s UnrealExtendedSQL/Tools
python -B -m unittest discover -s UnrealExtendedSQL/Tests/EditorParity
python -B -m unittest discover -s UnrealExtendedSQLGameplay/Tools
python -B -m unittest discover -s UnrealExtendedSave/Scripts
```
