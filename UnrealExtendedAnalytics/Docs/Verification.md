# Local verification for Analytics 0.9.0

**30 December 2026 · Experimental source.** The Win64 editor build passed with Foundation 1.12.0. Twelve checks passed in four Unreal Editor processes, including two local PIE recordings and replay after restart. The [release checklist](../../ANALYTICS_PLAN.md#implementation-progress) tracks the remaining build matrix, rendered UI and deployment checks.

## Reproduce on Linux

Use the [plugin directory](../README.md) and a local working directory with space for temporary SQLite databases and a 100,000-event journal. Run the commands independently. The last command also needs Playwright and Chromium. Choose fresh output names.

```sh
python3 -B Scripts/validate.py --benchmark --jobs 3 --preview Resources/Samples/Acceptance.jsonl Resources/Samples/Acceptance.jsonl
ASAN_OPTIONS=detect_leaks=0 python3 -B Scripts/validate.py --sanitize --jobs 3
python3 -B Scripts/report.py --output Playtest.html
python3 -B Tests/test_dashboard.py Playtest.html Overview.png Comparison.png
```

The tested environment used Linux x86-64, GCC 14.2, Python 3.12 and the system SQLite 3.46.1 shared library. Both C++20 runs used warnings as errors, shadow warnings, pedantic mode, no exceptions and no RTTI. AddressSanitizer and UndefinedBehaviorSanitizer ran with leak detection disabled because the sandbox traces processes. Memory leaks remain unverified.

## Observed results

| Check | Evidence |
|---|---|
| [Reader](../Tests/ReaderTests.cpp), [import](../Tests/ImportTests.cpp) and [playback](../Tests/Preview.cpp) | Passed. Invalid UTF-8, duplicate members, unsupported versions, input bounds, omitted fields, legacy aliases, live and closed tails, conflict order and signed 64-bit sequence limits were exercised. The two-session preview accepted 11 rows and omitted eight empty user fields. |
| [Recording](../Tests/RecorderTests.cpp) and [recovery](../Scripts/verify_recorder.py) | Passed. Covered queue and file limits, retention, failed checkpoints, read-only paths, a real short write under a process file-size limit, backward UTC, blocked storage, revoke during a stalled write and retrying erasure. A process exited without cleanup. Recovery returned only checkpointed rows after a torn UTF-8 tail and refused a tombstoned capture. |
| [SQLite library](../Tests/IndexTests.cpp) | Passed against real SQLite. Covered authority in both input orders, duplicate membership, conflicting rows, changed content with identical size and timestamp, corrupt cache, nine version migration cases, write contention, interrupted cleanup, rebuild and concurrent revocation. A regression check rejects version values such as 1.5 that can coerce to integer 1. |
| [Report model](../Tests/ReportTests.cpp) | Passed the [reference data](Reporting.md), reversed and split funnels, timeout recovery, day boundaries, interrupted attempts, undefined denominators, currency separation, integer overflow and spreadsheet safety checks. |
| [Integration](../Tests/StudioTests.cpp) | Passed. Actual journal output round-tripped through SQLite, scoped JSONL and the reader through sequence 9,223,372,036,854,775,807. Seeded account and secret fields stayed out of managed files and exports. Erasure survived rebuild and prevented reimport. Timeline tests covered small slices, build scope, attempt isolation and failure selection. |
| [Standalone HTML](../Tests/test_dashboard.py) | Passed in offline Chromium. Exercised all six views at widths 375, 780, 1040 and 1440 pixels, both failure reasons, timeline scope and build selection. No page requests or script errors were observed. [Screenshots](Reporting.md#standalone-report-screenshots) show synthetic data. |
| [Host tooling](../Tests/test_host.py) | Eleven offline tests passed on Windows against generated projects, sample receipts, linker input lists and automation reports. The script rejects missing or failed tests, stale reports, editor or SDK leakage and unexplained dependency changes. |

The optimized and sanitizer runs both passed. Importing the acceptance file twice produced 21 accepted events, 21 duplicates and zero conflicts. The four sessions gave five starts, two wins, two failures and one unfinished attempt. Mean and median of three complete sessions were both 90 seconds. Gold moved by +120. The ordered funnel converted two of four windows. Build B improved completion per start by 16.7 percentage points, with incomplete follow-up.

## Portable performance sample

The Linux host used an AMD EPYC 9V74 with a four-CPU quota and 16 GiB memory limit. The Windows host used an Intel Core i9-11900K and 128 GB RAM, with other editor builds running. Each column records one optimized run. These measurements exclude Foundation dispatch, engine allocations, gameplay, rendering and Slate.

| Measurement | Linux | Win64 |
|---|---:|---:|
| Synthetic design events in one window | 100,000 | 100,000 |
| Journal and metadata, before indexing | 36,789,294 bytes | 36,789,294 bytes |
| Peak observed queue / configured capacity | 4,096 / 4,096 events | 4,096 / 4,096 events |
| Recorded drops with producer pacing | 0 | 0 |
| Journal enqueue p95 per 50 events | 0.75 ms | 0.406 ms |
| Rebuild and validate SQLite | 5.96 s | 6.45 s |
| Reopen and revalidate sources | 2.30 s | 3.43 s |
| Warm in-memory dashboard computation p95 | 60.8 ms | 49.2 ms |
| One worker cancellation through join | 7.8 ms | 5.08 ms |
| Process peak resident memory | 344,584 KiB RSS | 462,516 KiB working set |

To reproduce on Windows in an x64 Visual Studio developer shell, run the following from the plugin folder. The MSVC C++20 build used Python 3.13 and Windows SQLite 3.53.4. All eight executables passed, including the 100,000-row revocation test, a decimal-comma locale and a hard link in place of the index. Windows denied the symbolic-link privilege, so the file and directory symlink cases remain Linux-only evidence. The HTML generator produced 21 approved events. The browser interaction checks above were run on Linux.

```powershell
python -B Scripts/validate.py --benchmark --jobs 1 --preview Resources/Samples/Acceptance.jsonl Resources/Samples/Acceptance.jsonl
python -B Scripts/report.py --output Playtest.html
```

The [benchmark](../Tests/StudioTests.cpp) uses a background consumer and a queue of 4,096 rows and 8 MiB. Before each batch the producer waits for 50 free slots. This wait is outside the measured enqueue time. The run demonstrates correct paced delivery. It cannot establish zero loss under sustained overload. Separate queue saturation tests require drops. Dashboard timing samples 20 computations after warm-up, alternating all events and a single level. Cancellation interrupted a rebuild after 40 ms. Timing varies with load. Use Insights on a representative 30-minute playtest to assess the actual game-thread budget and editor response.

## Win64 recorder and permissions

In an x64 Visual Studio developer shell, run `python -B Scripts/verify_recorder.py --stress` from the plugin folder. The script builds the production journal and reader with MSVC in a temporary directory. It also supports GCC or Clang on Linux. Keep the selected temporary path short enough for the nested journal paths.

The Win64 run passed the [recorder checks](../Tests/RecorderTests.cpp) and [recovery exercise](../Scripts/verify_recorder.py). With the cutoff fixed at 42, the journal accepted 44 then 43, rejected both replays, and preserved the authorized rows.

| Fault | Observed behavior |
|---|---|
| Two-second worker stall | The producer could enqueue, observe a full queue, stop and revoke before the worker resumed. The worker then erased the capture and left its suppression marker. |
| Simulated disk full | A test writer performed a seven-byte partial write and reported `ENOSPC`. Both pending rows were dropped. The unsealed capture was purged, a new capture sealed normally and a neighboring synthetic save was unchanged. The host volume was never filled. |
| Windows directory removal | A repeated run reproduced Windows error 145 on the 26th erase. The writer now retries only the empty directory and checks tombstones before recreating a capture. The updated `--stress` run passed all 80 cycles of sealing, erasing, repeating the erase and rejecting a suppressed capture. |
| Forced process exit | A separate process exited without shutdown handlers. Recovery ignored a torn UTF-8 tail, kept only the checkpointed rows and rejected both a duplicate segment and a revoked capture. |

These tests cover producer and file isolation during injected failures. They do not establish that an operating system can write a game save to an exhausted volume. A real constrained volume and permissions on each deployment target still need testing.

In the UE 5.8.4 editor, [Runtime.Recording](../Source/ExtendedAnalytics/Private/Tests/EAStudioTests.cpp) rejected a mixed-account batch, closed the grant through an unknown consent interval, preserved a replacement sink and sealed three eligible events across a reentrant grant and nested delivery. The portable stalled-write test supplies deterministic worker timing that the editor test alone cannot guarantee.

## Foundation and Unreal

Each [host pair](Host.md) was prepared with Analytics enabled and disabled from the same source. All pairs discovered six unattended test names. Versions 1.9 through 1.11 used standalone C++ checks of the version guard. The 1.12 check used the enabled Win64 Development Editor build.

| Foundation | Reference checkout | Projects prepared | Version guard | UE 5.8 Editor, Development, Shipping |
|---|---|---|---|---|
| 1.9.0 | [070a90d](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/070a90d2b0f6a118c36489dcd0c436fd45389622) | Yes | Rejected as intended | Unsupported by current guard |
| 1.10.0 | [75a71e1](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/75a71e175ab112e0f6360a5706f8a0ff06a5890f) | Yes | Passed | Pending, reference baseline |
| 1.11.0 | [3a68707](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/3a68707135890e143e546d8f9fc29e2cbccd0dd1) | Yes | Passed | Pending |
| 1.12.0 | Merged suite `789c6a32` with the local Analytics changes documented below | Yes | Passed | UE 5.8.4 enabled Editor, plugin-disabled smoke test, both Development games and loose staging passed. Separate disabled Editor build, Shipping and cooked packages remain pending. |

The initial merged host ran `ExtendedFoundation.Platform.Lobbies+UnrealExtendedAnalytics` with NullRHI. All 11 lobby checks and six Analytics checks passed. The six Analytics checks also appear in the new run below and are counted only once there.

The updated enabled Editor target built with UnrealBuildTool, UE 5.8.4 CL 58902052, MSVC 14.50.35724 and Windows SDK 10.0.22621.0. Both isolated projects matched all 151 Foundation and 42 Analytics input files. Only the enabled editor included the additional [PIE fixture](../Tests/Host/EAStudioPIETests.cpp). The first launch waited on the platform enumeration script during another build. The successful editor processes used `UE_SKIP_UBT_SDK_SETUP=1` after compilation, `-NullRHI`, `-NoAnalytics` and separate fresh reports. Every process exited with code 0. All 12 expected names appeared once, with zero test warnings, failures or skips.

| Report | Verified behavior |
|---|---|
| `Automation` · 9 passed | Six runtime and editor checks covered instrumentation, permissions, recording, Foundation JSONL, playback and the SQLiteCore library. The settings registry exposed separate Foundation and Studio objects. A [compiled transient Blueprint](../Source/ExtendedAnalyticsEditor/Private/Tests/EAStudioBlueprintTests.cpp) and native gameplay call each produced one matched start/completion pair with score −12345. The Foundation editor menu passed. |
| `PIECapture` · 1 passed | Two standalone worlds each had one local sink. A handle from the other world failed. Each world recorded a failure and a successful retry. The test reversed the order of the shutdown flush and recorder stop between worlds, then let the engine tear both down. It closed the real Studio tab with a query outstanding, checked cancellation, reopened the tab and verified the 32/44/24 column proportions. A stale opt-out folder was cleared. |
| `PIEReopen` · 1 passed | A different process reopened both saved sessions. Each timeline contained only its own four events and two attempt IDs. Direct inspection of both journals confirmed the harbor and orchard levels stayed separate, both retries scored 85 and neither file contained a user ID. |
| `PIETravel` · 1 passed | Unreal loaded the Entry map into a new world. The game instance and recording subsystem survived, the helper resolved the new context and completed the original attempt, and the spent handle was rejected. |

These were direct build and editor runs using the [host tooling](Host.md). They do not constitute a complete six-build `--run --pie` matrix. NullRHI exercises editor widgets and their state. It cannot establish visual readability, tab placement or keyboard usability.

## Win64 Development game comparison

Both `AnalyticsTrial Win64 Development` targets built against engine CL 58902052. The pair used identical Foundation inputs and the same Analytics runtime source. The frozen Foundation snapshot predates later edits to two Foundation test files. The [host checker](../Scripts/verify_host.py) compared both game receipts and the monolithic linker responses.

| Evidence | Disabled | Enabled | Difference |
|---|---:|---:|---|
| Build products | 6 | 6 | None |
| Runtime dependencies in `.target` | 809 | 810 | Analytics plugin descriptor |
| Total receipt references checked | 818 | 820 | Descriptor and `UnrealExtendedAnalytics` in `BuildPlugins` |
| Linker response entries after normalizing project and output paths | 863 | 870 | Seven `ExtendedAnalytics` runtime objects, no removals or new library |
| DLL entries from MSVC `dumpbin /dependents` | 58 | 58 | Identical lists |
| Staged UFS manifest entries | 1,485 | 1,486 | Analytics plugin descriptor only |
| Staged NonUFS manifest entries | 30 | 30 | Identical paths |

The linker included an object for the editor-guarded `EAStudioTests.cpp` translation unit. Its game object contained none of the runtime test names or test class markers found in its editor object. Neither game executable contained the Analytics test prefixes, PIE fixture names or sample filenames. Both contained the string `SQLiteCore`. Neither receipt listed it and the linker and DLL comparisons showed no new SQLite dependency.

[AutomationTool staging](Host.md#compare-loose-development-stages) succeeded on both prebuilt targets. Each pair of UFS and NonUFS manifests exactly covered the files on disk apart from the manifests themselves. The disabled stage contained 1,517 files and the enabled stage 1,518. The added plugin descriptor restricts SQLiteCore to Editor targets. A byte comparison of all common files found changes only in the two manifests, the project plugin switch, local recording settings and the game executable. Each staged executable exactly matched its build product. No new editor binary, sample, sync module or vendor dependency appeared. These loose stages omit cooked content. A packaged launch and Shipping container inspection still require separate tests.

In a fifth editor process, `-DisablePlugins=UnrealExtendedAnalytics` switched off the plugin for the same host. Its startup log mounted Foundation and omitted Analytics, which the enabled control had mounted. The fresh `ExtendedFoundation.Analytics.ConsentAndBatching` report showed one success with no test warnings or failures. This confirms the existing Foundation calls with Analytics disabled. It does not count as a separate disabled Editor compilation.

## Remaining verification

- **Build matrix** — Run the disabled Foundation smoke test. Compare Shipping receipts and link inputs, inspect staged package contents and repeat the version matrix. Check that SQLiteCore, samples, vendor SDKs and editor code do not enter the game through Analytics.
- **Rendered editor and project** — Confirm high DPI, keyboard access, narrow docks, tab placement and provider coexistence. Complete the [walkthrough](../README.md#explore-analytics-studio) again after restarting an independent project.
- **Storage and privacy** — Verify real disk exhaustion, save isolation, long OS stalls, account transitions, app-private permissions, backup exclusions, suspend, restart and cleanup. Disable independent providers for the local-only trial and monitor traffic with the network connected and disconnected. Refresh the library after runtime erasure. Exports and external originals have separate owners.
- **Platforms** — The portable Linux run covers the non-engine core. Windows coverage includes the portable suite, the editor and the specific host builds above. macOS binaries are untested. Android, Quest, iOS and console recording are disabled. No device compatibility is claimed.
