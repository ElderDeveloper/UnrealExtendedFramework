# Analytics Studio verification

**0.9.1 · Experimental desktop source.** See [Foundation and Unreal](#foundation-and-unreal) for the earlier Win64 builds and [remaining verification](#remaining-verification) for deployment limits. The offline workflow requires no web service. Spatial heatmaps, cross-session player retention and the [proposed upload service](Ingestion.md) are separate future work.

## 0.9.1 with Foundation 1.15

The project maintainer reported that all plugins compiled on UE 5.9 before this update. The results below cover the updated source on Linux. A fresh Unreal build and editor run against these changes are still pending.

| Check | Evidence for this revision |
|---|---|
| Portable core | Optimized and ASan/UBSan runs passed. The paced 100,000-event benchmark recorded zero drops. Importing the acceptance sample twice yielded 21 events, 21 duplicates and no conflicts. The SQLite tests also verified that restricted private folders stay restricted and pending erasures can resume after owner access is restored. |
| Recorder and dashboard | 80 seal, erase, repeated deletion and suppressed reopen cycles passed. The offline Chromium check passed all six panels, 24 width checks, failure drill-downs and build selection. |
| Host tooling | All 16 [offline tests](../Tests/test_host.py) passed, including engine metadata mismatch and simulated Win64 runs. Prepared enabled and disabled projects for both 5.8 and 5.9 with each Foundation version from 1.9.0 through 1.15.0. The standalone C++ guard rejected 1.9 and accepted 1.10–1.15. Each dry run planned 15 commands and 17 tests with `--pie --packages`. No engine command was executed. |
| Supplemental C++ checks | A temporary Linux harness ran the Foundation consent and batching test and four Studio runtime test bodies with stand-ins for Unreal services. Repeated sanitizer runs exercised Foundation 1.15 and the 1.10, 1.13 and 1.14 fallbacks. The 1.15 checks covered account changes without events, exact-ID rejection, revocation inside callbacks and sink replacement. A separate path harness checked folder denial before enumeration. These checks do not exercise reflection, the Blueprint VM, Slate or real Unreal lifecycle timing. |

For the next [Win64 run](Host.md), start with UE 5.9 and Foundation 1.15. Check `ExtendedFoundation.Analytics.ConsentAndBatching` in the disabled project. In the enabled project, `Runtime.Permissions` and `Runtime.Recording` cover account changes, the new grant result and pending delivery. `Editor.Blueprint` checks both recording nodes and the Foundation result pin. Recheck folder selection with a restrictive project file policy.

## Reproduce on Linux

Use the [plugin directory](../README.md) and a local working directory with space for temporary SQLite databases and a 100,000-event journal. Run the commands independently. The last command also needs Playwright and Chromium. Choose fresh output names.

```sh
python3 -B Scripts/validate.py --benchmark --jobs 3 --preview Resources/Samples/Acceptance.jsonl Resources/Samples/Acceptance.jsonl
ASAN_OPTIONS=detect_leaks=0 python3 -B Scripts/validate.py --sanitize --jobs 3
python3 -B Scripts/verify_recorder.py --stress
python3 -B Scripts/report.py --output Playtest.html
python3 -B Tests/test_dashboard.py Playtest.html Overview.png Comparison.png
```

The tested environment used Linux x86-64, GCC 14.2, Python 3.12 and the system SQLite 3.46.1 shared library. Both C++20 runs used warnings as errors, shadow warnings, pedantic mode, no exceptions and no RTTI in production code. The validator enables RTTI only for ReaderTests.cpp because libstdc++ uses dynamic_cast to install the custom decimal-comma locale facet. AddressSanitizer and UndefinedBehaviorSanitizer ran with leak detection disabled because the sandbox traces processes. Memory leaks remain unverified.

## 0.9.0 reference results

The following measurements, platform builds and Unreal reports were recorded for the earlier 0.9.0 source on 30 December 2026.

| Check | Evidence |
|---|---|
| [Reader](../Tests/ReaderTests.cpp), [import](../Tests/ImportTests.cpp) and [playback](../Tests/Preview.cpp) | Passed. Invalid UTF-8, duplicate members, unsupported versions, input bounds, omitted fields, legacy aliases, live and closed tails, conflict order and signed 64-bit sequence limits were exercised. The two-session preview accepted 11 rows and omitted eight empty user fields. |
| [Recording](../Tests/RecorderTests.cpp) and [recovery](../Scripts/verify_recorder.py) | Passed. Covered queue and file limits, retention, failed checkpoints, read-only paths, a real short write under a process file-size limit, backward UTC, blocked storage, revoke during a stalled write and retrying erasure. A process exited without cleanup. Recovery returned only checkpointed rows after a torn UTF-8 tail and refused a tombstoned capture. |
| [SQLite library](../Tests/IndexTests.cpp) | Passed against real SQLite. Covered authority in both input orders, duplicate membership, conflicting rows, changed content with identical size and timestamp, corrupt cache, nine version migration cases, write contention, interrupted cleanup, rebuild and concurrent revocation. A regression check rejects version values such as 1.5 that can coerce to integer 1. |
| [Report model](../Tests/ReportTests.cpp) | Passed the [reference data](Reporting.md), reversed and split funnels, timeout recovery, day boundaries, interrupted attempts, undefined denominators, currency separation, integer overflow and spreadsheet safety checks. |
| [Integration](../Tests/StudioTests.cpp) | Passed. Actual journal output round-tripped through SQLite, scoped JSONL and the reader through sequence 9,223,372,036,854,775,807. Seeded account and secret fields stayed out of managed files and exports. Erasure survived rebuild and prevented reimport. Timeline tests covered small slices, build scope, attempt isolation and failure selection. |
| [Standalone HTML](../Tests/test_dashboard.py) | Passed in offline Chromium. Exercised all six views at widths 375, 780, 1040 and 1440 pixels, both failure reasons, timeline scope and build selection. No page requests or script errors were observed. [Screenshots](Reporting.md#standalone-report-screenshots) show synthetic data. |
| [Host tooling](../Tests/test_host.py) | Twelve offline tests passed on Windows against generated projects, sample receipts, linker inputs, automation reports and cooked manifests. The script rejects missing or failed tests, stale reports and executables, editor or SDK leakage and unexplained dependency changes. |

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

Each [host pair](Host.md) includes one project with Analytics enabled and one with it disabled. Versions 1.9 through 1.11 used standalone C++ checks of the version guard. The Win64 builds below used Foundation 1.12.

| Foundation | Reference checkout | Projects prepared | Version guard | UE 5.8 Editor, Development, Shipping |
|---|---|---|---|---|
| 1.9.0 | [070a90d](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/070a90d2b0f6a118c36489dcd0c436fd45389622) | Yes | Rejected as intended | Unsupported by current guard |
| 1.10.0 | [75a71e1](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/75a71e175ab112e0f6360a5706f8a0ff06a5890f) | Yes | Passed | Pending, reference baseline |
| 1.11.0 | [3a68707](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/3a68707135890e143e546d8f9fc29e2cbccd0dd1) | Yes | Passed | Pending |
| 1.12.0 | Foundation from `46099764` | Yes | Passed | UE 5.8.4 Editor, Development and Shipping built on both sides. See the package comparison below. |

The initial merged host ran `ExtendedFoundation.Platform.Lobbies+UnrealExtendedAnalytics` with NullRHI. All 11 lobby checks and six Analytics checks passed. The six Analytics checks also appear in the new run below and are counted only once there.

The editor builds used UE 5.8.4 CL 58902052, MSVC 14.50.35724 and Windows SDK 10.0.22621.0. Only the enabled editor included the additional [PIE fixture](../Tests/Host/EAStudioPIETests.cpp). Five fresh reports contained all 17 expected tests, each passing once with no warnings or skips.

| Report | Verified behavior |
|---|---|
| `DisabledAutomation` · 1 passed | Foundation consent and batching passed in the separately compiled disabled editor. |
| `Automation` · 13 passed | Covered action ownership with gameplay tags and an independent AnalyticsLog provider, permissions, recording across background and foreground notifications, Foundation JSONL, playback, SQLiteCore, settings, menu registration, saved report definitions and keyboard navigation. A [compiled Blueprint](../Source/ExtendedAnalyticsEditor/Private/Tests/EAStudioBlueprintTests.cpp) and a native gameplay call produced matching attempts. |
| `PIECapture` · 1 passed | Two standalone worlds each had one local sink. A handle from the other world failed. Each world recorded a failure and a successful retry. The test reversed the order of the shutdown flush and recorder stop between worlds, then let the engine tear both down. It closed the real Studio tab with a query outstanding, checked cancellation, reopened the tab and verified the 32/44/24 column proportions. A stale opt-out folder was cleared. |
| `PIEReopen` · 1 passed | A different process reopened both saved sessions. Each timeline contained only its own four events and two attempt IDs. Direct inspection of both journals confirmed the harbor and orchard levels stayed separate, both retries scored 85 and neither file contained a user ID. |
| `PIETravel` · 1 passed | Unreal loaded the Entry map into a new world. The game instance and recording subsystem survived, the helper resolved the new context and completed the original attempt, and the spent handle was rejected. |

The [host checks](Host.md) ran with NullRHI. The Slate test exercised shortcuts, long labels, drill-down and return, and layout at 1× and 2×. A rendered display still needs human review.

The portable Windows rerun processed 100,000 events (36,789,294 journal bytes) with a peak observed queue of 4,096 and zero drops. Enqueue p95 for 50 events was 0.231 ms. Rebuild took 5,965 ms, verified reopen took 3,086 ms, warm dashboard p95 was 55.5 ms and worker cancellation took 7.5 ms. Peak working set was 462,308 KiB. Failed sync and revocation during a stalled sync passed, as did 80 repeated erasure cycles.

Unreal Insights exported CPU timings for the short two-world PIE capture. The two enqueue calls took 0.024 and 0.048 ms. Two worker checkpoints took 3.23 and 3.37 ms. Two index queries took 5.97 and 20.83 ms. One report build took 0.16 ms and one view refresh took 3.25 ms. This sample checks the instrumentation. A representative 30-minute playtest is still needed for a game-thread budget.

## Win64 Development game comparison

The [host checker](../Scripts/verify_host.py) compared Win64 receipts, monolithic link inputs and cooked package manifests. Counts show the disabled build followed by the enabled build.

| Evidence | Development | Shipping |
|---|---:|---:|
| Receipt references | 818 → 820 | 814 → 816 |
| Link inputs | 863 → 870 | 815 → 822 |
| Staged UFS paths | 1,722 → 1,723 | 1,721 → 1,722 |
| Staged NonUFS paths | 30 → 30 | 15 → 15 |
| Pak entries | 1,496 → 1,497 | 1,495 → 1,496 |
| IoStore entries | 583 → 583 | 583 → 583 |

Both configurations added seven runtime objects. The two receipt additions identify the plugin and its descriptor. The sole extra staged path and pak entry was `UnrealExtendedAnalytics.uplugin`. The IoStore listings matched by filename and package name. Neither comparison found a new SQLiteCore, editor, sample or vendor dependency. Each staged executable matched its build product.

Both cooked Development games launched the Entry map headlessly and exited successfully. Shipping verification covered package contents only. In the earlier [loose Development comparison](Host.md#compare-loose-development-stages), the DLL dependency lists matched at 58 entries. The editor test names were absent from the game objects and executables.

## Remaining verification

- **Build matrix** — Run enabled and disabled UE 5.9 and 5.8 projects with Foundation 1.15, then verify the 1.10–1.14 compatibility path. Launch Shipping on a representative target.
- **Rendered editor and project** — Confirm high DPI, keyboard access, narrow docks, tab placement and provider coexistence. Complete the [walkthrough](../README.md#explore-analytics-studio) again after restarting an independent project.
- **Storage and privacy** — Verify real disk exhaustion, save isolation, long OS stalls, account transitions, app-private permissions, backup exclusions, suspend, restart and cleanup. Disable independent providers for the local-only trial and monitor traffic with the network connected and disconnected. Refresh the library after runtime erasure. Exports and external originals have separate owners.
- **Platforms** — The portable Linux run covers the non-engine core. Windows coverage includes the portable suite, the editor and the specific host builds above. macOS binaries are untested. Android, Quest, iOS and console recording are disabled. No device compatibility is claimed.
