# Local verification for Analytics 0.9.0

**30 December 2026 · Experimental source.** The portable tests exercise the journal, reader, database and report code included here. The Win64 editor build passed with Foundation 1.12.0. Game builds, interactive editor checks and deployment evidence remain on the [release checklist](../../ANALYTICS_PLAN.md#implementation-progress).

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
| [Host tooling](../Tests/test_host.py) | Eight tests passed against generated projects, example receipts and automation reports. The script rejects missing or failed tests and unexpected dependencies. Actual receipts remain outstanding. |

The optimized and sanitizer runs both passed. Importing the acceptance file twice produced 21 accepted events, 21 duplicates and zero conflicts. The four sessions gave five starts, two wins, two failures and one unfinished attempt. Mean and median of three complete sessions were both 90 seconds. Gold moved by +120. The ordered funnel converted two of four windows. Build B improved completion per start by 16.7 percentage points, with incomplete follow-up.

## Portable performance sample

One optimized run on an AMD EPYC 9V74 host with a four-CPU quota and 16 GiB memory limit recorded the following values. These are observations for the portable components. They exclude Foundation dispatch, engine allocations, gameplay, rendering and Slate.

| Measurement | Observed |
|---|---:|
| Synthetic design events in one window | 100,000 |
| Journal and metadata, before indexing | 36,789,294 bytes |
| Peak observed queue / configured capacity | 4,096 / 4,096 events |
| Recorded drops with producer pacing | 0 |
| Journal enqueue p95 per 50 events | 0.75 ms |
| Rebuild and validate SQLite | 5.96 s |
| Reopen and revalidate sources | 2.30 s |
| Warm in-memory dashboard computation p95 | 60.8 ms |
| One worker cancellation through join | 7.8 ms |
| Process peak resident memory | 344,584 KiB |

The [benchmark](../Tests/StudioTests.cpp) uses a background consumer and a queue of 4,096 rows and 8 MiB. Before each batch the producer waits for 50 free slots. This wait is outside the measured enqueue time. The run demonstrates correct paced delivery. It cannot establish zero loss under sustained overload. Separate queue saturation tests require drops. Dashboard timing samples 20 computations after warm-up, alternating all events and a single level. Cancellation interrupted a rebuild after 40 ms. Timing varies with load. Use Insights on a representative 30-minute playtest to assess the actual game-thread budget and editor response.

## Foundation and Unreal

Each [host pair](Host.md) was prepared with Analytics enabled and disabled from the same source. All pairs discovered six unattended test names. Versions 1.9 through 1.11 used standalone C++ checks of the version guard. The 1.12 check used the enabled Win64 Development Editor build.

| Foundation | Reference checkout | Projects prepared | Version guard | UE 5.8 Editor, Development, Shipping |
|---|---|---|---|---|
| 1.9.0 | [070a90d](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/070a90d2b0f6a118c36489dcd0c436fd45389622) | Yes | Rejected as intended | Unsupported by current guard |
| 1.10.0 | [75a71e1](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/75a71e175ab112e0f6360a5706f8a0ff06a5890f) | Yes | Passed | Pending, reference baseline |
| 1.11.0 | [3a68707](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/3a68707135890e143e546d8f9fc29e2cbccd0dd1) | Yes | Passed | Pending |
| 1.12.0 | Foundation `93acde72` with Analytics `5f8e30d8` | Yes | Passed | UE 5.8.4 enabled Editor passed. Disabled Editor and game builds pending. |

The merged host ran `ExtendedFoundation.Platform.Lobbies+UnrealExtendedAnalytics` with NullRHI. The automation report recorded all 11 local lobby tests and all six Analytics tests as successful, with zero warnings, failures or skipped tests.

Temporary stand-ins for engine types allowed additional C# checks of the build rules and generated targets, and C++ exercises of the runtime test bodies with Foundation delivery logic. These checks did not exercise UHT, UnrealBuildTool, live subsystems or the SQLiteCore bindings. The shipped host runner provides the repeatable path to that evidence.

- **Unattended tests** — Run `Runtime.Instrumentation`, `Runtime.Permissions`, `Runtime.Recording`, `Editor.FoundationFormat`, `Editor.Playback` and `Editor.Library` under `UnrealExtendedAnalytics`. Save the fresh report, receipts and enabled versus disabled package contents. Check that SQLiteCore, samples, vendor SDKs and editor code do not enter the game through Analytics.
- **Live editor and project** — Confirm separate settings, menu, high DPI, keyboard access, dock restoration, window isolation in two PIE instances, cancellation, world travel, Blueprint parity and provider coexistence. Complete the [walkthrough](../README.md#explore-analytics-studio) again after restarting an independent project.
- **Storage and privacy** — Verify real disk exhaustion, save isolation, long OS stalls, account transitions, app-private permissions, backup exclusions, suspend, restart and cleanup. Disable independent providers for the local-only trial and monitor traffic with the network connected and disconnected. Refresh the library after runtime erasure. Exports and external originals have separate owners.
- **Platforms** — The portable Linux run covers the non-engine core only. Windows coverage is limited to the editor tests above. macOS binaries are untested. Android, Quest, iOS and console recording are disabled. No device compatibility is claimed.
