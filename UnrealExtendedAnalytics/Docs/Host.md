# Win64 verification host

[verify_host.py](../Scripts/verify_host.py) creates two independent UE 5.8 C++ projects from the same source snapshot. Both include Foundation. Analytics Studio is enabled in one and explicitly disabled in the other. Each invocation requires a new destination and leaves previous builds, reports and source trees untouched. A dry run only stages projects and prints argument lists.

## Prepare the trial

From the Analytics plugin folder, run the following in PowerShell with Python 3.10 or newer. The adjacent Foundation plugin is the default. Specify a Foundation plugin directory to select a different checkout.

```powershell
python -B Tests/test_host.py
python -B Scripts/verify_host.py 'D:\Trials\Inspect-110' --foundation 'D:\Suite110\UnrealExtendedFoundation'
```

Open the generated `Enabled/AnalyticsTrial.uproject` or `Disabled/AnalyticsTrial.uproject` for manual inspection. The snapshots include plugin source, settings and resources. The trial maps use the engine Entry map. The game module references only engine modules, so the plugin switch controls adoption.

The [project descriptor](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Projects/FProjectDescriptor?application_version=5.8) suppresses default engine plugins. The project enables Foundation, disables Foundation File, HTTP and log sinks, clears forwarded channels and requires a fresh consent decision. The enabled project permits local recording requests. No grant or credentials are generated. Apply the host's explicit consent and per-account recording decisions before expecting recorded data.

## Run the actual build and editor automation

On Windows with UE 5.8, the Win64 C++ toolchain and a trusted source checkout, pass a fresh directory and `--run`. The engine argument is the installation root containing `Engine`. Each run can build code and execute tests from the selected plugins.

```powershell
python -B Scripts/verify_host.py 'D:\Trials\UE58-110' --foundation 'D:\Suite110\UnrealExtendedFoundation' --engine 'D:\UE_5.8' --run
```

Repeat in separate directories for Foundation 1.11.0, 1.12.0 and 1.9.0. Omit `--foundation` to test the adjacent Foundation checkout. The script compares `VersionName` with the version header and preserves the plugin's compile-time guard. A checkout below the declared minimum is a compatibility probe. Record the failed guard as unsupported for that revision. Never report a staged project as a successful build.

The script invokes UnrealBuildTool directly for Development Editor, Development game and Shipping game on each side. It then runs commandlet-compatible tests on the enabled editor with [headless flags](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-command-line-arguments-reference?application_version=5.8). It discovers explicitly tagged static test names from source and uses [Epic's automation syntax](https://dev.epicgames.com/documentation/en-us/unreal-engine/run-automation-tests-in-unreal-engine?application_version=5.8), joining names with `+` in `Automation RunTest ...;Quit`. The report directory is fresh. Missing, duplicate, skipped, unexpected and failing results in `Automation/index.json` fail verification.

Inspect `evidence.json` for the Foundation version, engine identifiers, command count, expected names, reported passes and receipt comparison. A status of `prepared` only indicates a dry run. `built-and-checked` records the six builds, automation and receipt checks. Preserve source revisions and sanitized artifacts alongside that file.

## Release checks still requiring inspection

- Compare the game `.target` receipts for both configurations. The script checks executable entries and scans [runtime dependencies and receipt properties](https://dev.epicgames.com/documentation/en-us/unreal-engine/module-properties-in-unreal-engine?application_version=5.8) and available plugin and module listings. It rejects visible Analytics editor code, sample resources, new SQLite or known vendor references. A missing runtime plugin marker fails closed. Epic's public module reference describes receipt inputs. Confirm the emitted JSON shape against the installed engine. Monolithic builds may omit module names.
- Package both games. Inspect the actual game link maps, plugin manifests and staged files, including packed containers. Verify the on/off difference introduces only the intended runtime code. Review SQLiteCore and possible vendor dependencies individually if the baseline already includes them. The receipt scan alone cannot prove that static libraries, credentials or fixtures are absent.
- In an isolated test network, monitor editor and game connections with networking available. Exercise recording, playback, reporting, selected exports and erasure. Require zero analytics traffic, then repeat disconnected. Verify engine telemetry separately. Repeat in a second project with its existing providers and confirm their independent settings and traffic. Review mobile package manifests separately.
- In a live editor run `UnrealExtendedFoundation.Editor.Menu`. Start two PIE instances and inspect their independent timelines. Close the tab mid-query, restore the layout, reopen the tab and repeat after an editor restart. Verify the [report walkthrough](Reporting.md) and local erasure. A headless pass cannot validate this workflow.

The [offline tests](../Tests/test_host.py) use synthetic metadata, receipts and reports. They verify the harness independently of a UE installation.
