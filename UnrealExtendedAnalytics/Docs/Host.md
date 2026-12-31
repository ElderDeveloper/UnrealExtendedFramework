# Win64 verification host

[verify_host.py](../Scripts/verify_host.py) creates a pair of independent C++ projects for UE 5.8 or 5.9 from the same source snapshot. Both include Foundation. Analytics Studio is enabled in one and explicitly disabled in the other. Each invocation requires a new destination and leaves previous builds, reports and source trees untouched. A dry run only stages projects and prints argument lists.

## Prepare the trial

From the Analytics plugin folder, run the following in PowerShell with Python 3.10 or newer. The adjacent Foundation plugin is the default. Specify a Foundation plugin directory to select a different checkout.

```powershell
python -B Tests/test_host.py
python -B Scripts/verify_host.py 'D:\Trials\Inspect-110' --foundation 'D:\Suite110\UnrealExtendedFoundation'
python -B Scripts/verify_host.py 'D:\Trials\Inspect-UE59' --engine-version 5.9 --pie --packages
```

Without an engine installation, a dry run defaults to UE 5.8. Use `--engine-version 5.9` to stage for 5.9. Both project files use the selected `EngineAssociation`. The enabled recording configuration uses the corresponding `host-58` or `host-59` build label.

Open the generated `Enabled/AnalyticsTrial.uproject` or `Disabled/AnalyticsTrial.uproject` for manual inspection. The snapshots include plugin source, settings and resources. The trial maps use the engine Entry map. The game module references only engine modules, so the plugin switch controls adoption.

The [project descriptor](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Projects/FProjectDescriptor?application_version=5.8) suppresses default engine plugins. The project enables Foundation, disables Foundation File, HTTP and log sinks, clears forwarded channels and requires a fresh consent decision. The enabled project permits local recording requests. No grant or credentials are generated. Apply the host's explicit consent and per-account recording decisions before expecting recorded data.

## Run the actual build and editor automation

On Windows with UE 5.8 or 5.9, the Win64 C++ toolchain and a trusted source checkout, pass a fresh directory and `--run`. The engine argument is the installation root containing `Engine`. Each run can build code and execute tests from the selected plugins.

```powershell
python -B Scripts/verify_host.py 'D:\Trials\UE58-110' --foundation 'D:\Suite110\UnrealExtendedFoundation' --engine 'D:\UE_5.8' --run
python -B Scripts/verify_host.py 'D:\Trials\UE58-Current' --engine 'D:\UE_5.8' --run --pie
python -B Scripts/verify_host.py 'D:\Trials\UE59-Current' --engine 'D:\UE_5.9' --run --pie --packages
```

The verifier detects the engine version from `Engine/Build/Build.version` whenever available. Every `--run` requires this file. To pin a CI job to a specific release, also pass `--engine-version 5.8` or `--engine-version 5.9`. A mismatch, unsupported version or malformed major or minor value stops the run before staging. The verifier checks both project associations against the installed engine again before launching UnrealBuildTool.

Run the Foundation matrix in separate directories for each engine. Exercise 1.10.0 (the minimum), 1.11.0, 1.12.0, 1.13.0, 1.14.0 and 1.15.0. Keep 1.9.0 as a negative compatibility probe and record the expected compile-time guard failure. Omit `--foundation` to test the adjacent checkout. The script compares `VersionName` with the version header and preserves the plugin's compile-time guard. See the [verification record](Verification.md) for the combinations that have actually run.

The script invokes UnrealBuildTool directly for Development Editor, Development game and Shipping game on each side. Each target has a dedicated log. The [headless editor](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-command-line-arguments-reference?application_version=5.8) then runs [automation](https://dev.epicgames.com/documentation/en-us/unreal-engine/run-automation-tests-in-unreal-engine?application_version=5.8) with `Automation RunTests` and exits when the test queue empties. Each report directory must be fresh. Missing, duplicate, skipped, unexpected and failing results in any `index.json` fail verification.

| Report | What it checks |
|---|---|
| `DisabledAutomation` | Foundation consent, batching, a synthetic sink and message forwarding with Analytics Studio disabled. |
| `Automation` | All commandlet-compatible tests discovered from source, including [gameplay tag ownership and provider coexistence](Recording.md#choose-an-owner-for-each-event). Editor tests also check the settings pages, Blueprint and C++ event parity, report definitions, keyboard navigation, layout and the Foundation menu. |
| `PIECapture` with `--pie` | Two standalone PIE worlds in one editor. Each records its own failure and retry with local synthetic grants. The trial closes a Studio tab during a query, reopens it, checks session column widths and selects both timelines. |
| `PIEReopen` with `--pie` | A second editor process reopens the library, verifies the saved session identities and inspects each retry again. |
| `PIETravel` with `--pie` | A single-player PIE game starts an attempt, travels to a new world, verifies game instance ownership and finishes the attempt exactly once through the new world context. |

The optional [PIE fixture](../Tests/Host/EAStudioPIETests.cpp) is copied only into the generated enabled editor module. It requires an empty trial, the explicit `-StudioTrial` launch flag, the configured local policy and a single local sink per world. The two runs share synthetic journals and a test marker under the enabled trial's Saved folder. A fresh trial is required for a new pair. No account login, upload grant or connection to a game server is required.

Inspect `evidence.json` for the Foundation version, `engineVersion`, command count, expected names, reported passes and receipt comparison. A status of `prepared` only indicates a dry run. A real run also records `enginePatch` and `engineChangelist` from the installation. `built-and-checked` records the six builds, requested automation, receipt checks and link comparison. Preserve source revisions and sanitized artifacts alongside that file.

The runner checks executable entries, [runtime dependencies](https://dev.epicgames.com/documentation/en-us/unreal-engine/module-properties-in-unreal-engine?application_version=5.8), additional properties, `BuildPlugins` and available module listings in both game receipts. It also compares Win64 linker response files after normalizing the two project roots and excluding output names. The only permitted new inputs are object files from the runtime `ExtendedAnalytics` module. A missing runtime marker, added library, removed input or unexpected SDK fails verification.

## Compare cooked packages

Append `--packages` to the host command to include Win64 Development and Shipping packages. As with all builds, omit `--run` for a dry run. The runner cooks the Entry map once per project, stages each configuration with IoStore and checks the game binary against the build product. The two sides must have identical NonUFS paths. Only the Analytics descriptor may be added to the UFS manifest. The check also requires nonempty pak, utoc and ucas files. Inspect the contents separately if you change the cook rules.

## Compare loose Development stages

After both Win64 Development game targets have built, set `$Engine` to the UE installation root and `$Trial` to the generated project pair. Use fresh stage folders. This dependency check skips building and cooking. It produces loose staging manifests and files for comparison, without a playable cooked package.

```powershell
$tool = Join-Path $Engine 'Engine\Binaries\DotNET\AutomationTool\AutomationTool.exe'
foreach ($state in 'Disabled', 'Enabled') {
    $project = Join-Path $Trial $state
    $stage = Join-Path $project 'StageGame'
    if (Test-Path -LiteralPath $stage) { throw 'Choose a fresh stage directory' }
    & $tool -NoCompile -NoCompileUAT -utf8output -NoP4 BuildCookRun -installed `
        "-project=$project\AnalyticsTrial.uproject" -platform=Win64 -clientconfig=Development `
        -target=AnalyticsTrial -skipbuild -skipbuildeditor -nocompileeditor -skipcook `
        -stage -nodebuginfo -nobootstrapexe -skipiostore "-stagingdirectory=$stage" -unattended
    if ($LASTEXITCODE) { throw "Staging failed for $state" }
}
```

Under each `StageGame/Windows`, read the first tab-separated column of `Manifest_UFSFiles_Win64.txt` and `Manifest_NonUFSFiles_Win64.txt`. Check that each path occurs once and that the combined list covers the tree except for the two manifests. Compare the two path sets and common file contents. Only the Analytics descriptor should be added. Inspect any changed files, including the configuration and executable. Verify each staged executable matches its own build product. [The verification record](Verification.md#win64-development-game-comparison) gives the observed differences.

To test Foundation with the same editor binary, launch the enabled host with `-DisablePlugins=UnrealExtendedAnalytics` and `-ExecCmds="Automation RunTests ExtendedFoundation.Analytics.ConsentAndBatching"`. Use a fresh report path, the same unattended options as above and `-TestExit="Automation Test Queue Empty"`. Check the startup log for Foundation mounting without Analytics. Run the dedicated disabled target separately for the full build matrix.

## Release checks still requiring inspection

- Package both games. Inspect the actual game link maps, plugin manifests and staged files, including packed containers. Verify the on/off difference introduces only the intended runtime code. Review SQLiteCore and possible vendor dependencies individually if the baseline already includes them. The receipt scan alone cannot prove that static libraries, credentials or fixtures are absent.
- In an isolated test network, monitor editor and game connections with networking available. Exercise recording, playback, reporting, selected exports and erasure. Require zero analytics traffic, then repeat disconnected. Verify engine telemetry separately. Repeat in a second project with its existing providers and confirm their independent settings and traffic. Review mobile package manifests separately.
- Inspect layout restoration in a rendered editor, including tab placement, high DPI, narrow docks and keyboard navigation. Verify the [report walkthrough](Reporting.md) and local erasure. The headless PIE run can check the widget state but cannot assess visual readability.

The [offline tests](../Tests/test_host.py) use synthetic metadata, receipts and reports. They verify the harness independently of a UE installation.
