# Unreal Extended Analytics

**0.9.1 · Experimental desktop source**

Record a consenting desktop playtest, inspect attempts, compare builds and reopen the report from a local library. Analytics Studio works with Foundation JSONL and its own version 1 journals. Recording is off by default. The editor adds SQLiteCore on Editor targets. There is no upload module, vendor SDK or automatic provider interception.

**Every enabled Foundation sink can receive gameplay events.** Review destinations before sending events. The local recorder cannot control other providers. Use the [recording guide](Docs/Recording.md) to configure consent and account changes.

| Task | Guide |
|---|---|
| Try four sessions and compare two builds | [Reports and reference totals](Docs/Reporting.md) |
| Capture a new playtest | [Recording and recovery](Docs/Recording.md) |
| Read an existing project's files | [Event format and mapping](Docs/EventFormat.md) |
| Manage accepted sources and deletion | [Library and SQLite index](Docs/Index.md) |
| Prepare an isolated project | [UE 5.8 and 5.9 host verification](Docs/Host.md) |
| Avoid duplicate actions | [Choose an owner for each event](Docs/Recording.md#choose-an-owner-for-each-event) |
| Review release evidence | [Verification record](Docs/Verification.md) and [remaining checks](Docs/Verification.md#remaining-verification) |

## Try the sample

1. Put `UnrealExtendedFoundation` and `UnrealExtendedAnalytics` alongside each other in a C++ project's `Plugins/` folder. Use the bundled Foundation 1.15 for immediate account checks. The minimum remains 1.10.0. The UE 5.8 and 5.9 editor hosts use SQLiteCore. See the [verification record](Docs/Verification.md) for build and test coverage.
2. Enable both plugins in the project, regenerate project files and build the Editor target. For C++ gameplay code add `ExtendedAnalytics` and, for direct Foundation calls, `ExtendedFoundation` to the consuming module. Keep editor modules out of game targets.
3. Open **Extended Framework → Analytics → Analytics Studio → Open sample**. The [synthetic fixture](Resources/Samples/TwoSessions.jsonl) interleaves two different sessions. The preview should accept 11 events with zero rejections, zero duplicates and eight omitted fields from empty legacy user IDs.

| Window | Events | Expected result |
|---|---:|---|
| First · playtest-42 | 8 | Harbor attempt a1 fails at #3 with reason `fall`. Retry a2 completes at #5 with score 85. Win rate is 1/2, completion per start is 1/2. Gold source 100 and sink 30 appear separately. |
| Second · playtest-43 | 3 | One unfinished start, one sequence gap and a missing end marker. No explicit failures. Win rate is undefined. |

Select **Failures only** to inspect #3, then turn it off and search for `a2` to see both retry events. Timeline search is case-sensitive and applies to names and approved attribute values. **Isolate attempt** groups events by the exact level and attempt ID in that window. The whole-window summary includes events outside the active report filters. A page shows at most 250 matches. A large timeline search processes at most 4,096 candidate events per tick. Changing the query replaces any unfinished search.

Use **Open session…** to combine up to 16 recordings. **Live files** defers a final row without a newline in each file. Use **Reload** to read appended events. Clear that option for a closed recording. A failed read or cancelled load leaves the prior preview intact. **Clear preview** releases the displayed data. Closing the tab cancels pending work.

The editor saves session column widths, the failure filter and named filter presets per user and project. **Remember files** opts into saving both the last folder and the file selection for **Reopen last**. Disable it to forget both. Unreal manages the dock layout. Under **Project Settings → Extended Framework**, use **Analytics Studio** for recording and import policy and **Extended Analytics** for Foundation routing and consent. See the [format and limits](Docs/EventFormat.md).

## Explore Analytics Studio

1. Choose **Report sample**. In **Overview**, confirm 4 sessions, 21 events, 5 starts, 2 wins, 2 failures and 1 unfinished attempt. The mean and median of the 3 measured durations are 90 seconds. Select **Failure rate**. Only the two contributing windows appear. Toggle **Full window** to see the retry, or choose **Back to report** to restore the table.
2. Open **Progression** to rank levels by failure rate and inspect the failure reasons. **Funnels** measures ordered capture windows, and **Economy** separates currency and scale. The default funnel reaches 2/4 windows. Gold inflows total 160 and outflows 40.
3. In **Filters**, enter `A` for Build and `B` for Compare with. Apply and choose **Compare builds**. Completion per start rises from 1/3 to 1/2, or 16.7 percentage points. Other report pages and exports use the first build. Clear both entries or reset for the combined population.
4. Dates use UTC. The beginning is inclusive and the end exclusive. **Observe through** controls the final follow-up time. Choose `complete`, `partial` or `any`. Try `level_started > level_failed[reason=fall]` with a limit of `30000` milliseconds. Use a preset name to save applied filters in local editor preferences.
5. **Source details** lists the labels, scope, eligible fields, source size and diagnostics. **Add to library** confirms all approved rows in the selected closed files, independently of the display filters. **Library** reloads accepted sources and sealed captures. **Rebuild index** repeats the import from managed originals. Review the [erasure policy](Docs/Index.md) before deleting a session.
6. **Export CSV** includes aggregate metrics and filters. **Export JSONL** includes only selected version 1 events. Review fields before confirming a new file. Selecting a drill-down, using text search or toggling failures only affects the timeline. Use the report filters to narrow an export.

## Record a local PIE session

For the private recorder, keep Foundation File, HTTP, log and external providers disabled. Use the [configuration and C++ example](Docs/Recording.md). In Blueprint, explicitly grant Foundation consent after host authorization, obtain the **EA Studio Subsystem**, and call **Try Start Local Recording** with the expected current Foundation user ID. Its Foundation result explains failures without echoing the ID. Use an empty string only for an anonymous Foundation session. Check the returned GUID, then begin instrumentation. After gameplay, deliver the batch only if a global flush is permitted. **Stop Local Recording** seals previously delivered events. Wait for **Sealed** before ending instrumentation to keep this window. Open **Library** after sealing. Consent loss, revocation or ending instrumentation while a write is pending can discard the capture.

### Alternative workflow using Foundation File

For testing unversioned compatibility, keep the private recorder disabled. Use a disposable project with only Foundation and Analytics from the suite. Exclude analytics providers and any custom sink registrations. Start from a fresh Saved folder and review the full project configuration, including platform overrides. In `Config/DefaultGame.ini` set Foundation's **Extended Analytics** page to the following values.

```ini
[/Script/ExtendedFoundation.EFAnalyticsSettings]
bEnabled=True
bRequireConsent=True
bRememberConsent=False
MaxEventsAwaitingConsent=0
bRecordSessionEvents=True
bIncludeBuildAttributes=True
bFileSink=True
FileSinkFolder=Analytics
bLogSink=False
HttpEndpoint=
bPersistUnsentHttpBatches=False
!ForwardedMessageChannels=ClearArray
```

Confirm that File is allowed in Disabled Sinks. Keep HTTP empty and external destinations off. Foundation writes the original event, including any user ID, global attributes and custom fields, to `Saved/Analytics/<time>_<session-prefix>.jsonl`. Only use synthetic data and controlled labels. **Preview filtering cannot remove sensitive values from source files.** Foundation also maintains recent debug history independently of sink eligibility.

### Blueprint walkthrough

1. Start PIE. After the tester opts in, use Foundation's **Set Analytics Consent** with **Granted**, then **Begin Instrumentation** under Extended Framework → Analytics Studio. Continue only on success. This setup discards pre-consent events, so a missing `session_start` is expected.
2. **Start Attempt** with level `harbor`. Save its return value. Check **Is Attempt Active** and use **Fail Attempt** with that handle, reason `fall` and score 0.
3. Start another `harbor` attempt. Pass the **new** handle to **Complete Attempt** with score 85. Optionally use **Record Resource Source** with `gold`, 100, `win` and **Record Resource Sink** with `gold`, 30, `upgrade`. Use **Record Design Event** for a measurement such as `tutorial`, `hint_opened`, 1, `count`.
4. Use **End Instrumentation**, then Foundation's **Flush Analytics**. Stop PIE and open the new file in Studio. For two simultaneous instances, run the sequence in each instance, select both files and check that the two session IDs and attempt IDs stay separate.
5. Before logout, **before changing Foundation's user ID**, or when host authorization ends, always call **End Instrumentation**. Foundation 1.15 also closes the Studio scope automatically on ID changes, including a switch away and back without events. Older versions rely on the host for this step. Update consent for the next account and explicitly start a new scope only after permission. Foundation consent loss or subsystem shutdown invalidates open handles. Ending instrumentation also revokes pending private captures. It leaves Foundation and its other event producers running.

### C++ adoption

Call on the game thread from a world context such as an actor. Begin once for the authorized account. In actual gameplay keep the handle between the start and outcome callbacks.

```cpp
#include "EAStudioLibrary.h"
#include "Analytics/EFAnalyticsLibrary.h"

// After host approval and Foundation consent
if (UEAStudioLibrary::BeginInstrumentation(this))
{
    const auto First = UEAStudioLibrary::StartAttempt(this, TEXT("harbor"));
    if (UEAStudioLibrary::FailAttempt(this, First, TEXT("fall"), 0))
    {
        const auto Retry = UEAStudioLibrary::StartAttempt(this, TEXT("harbor"));
        UEAStudioLibrary::CompleteAttempt(this, Retry, 85);
    }
    UEAStudioLibrary::EndInstrumentation(this);
    UEFAnalyticsLibrary::FlushAnalytics(this);
}
```

The [Blueprint library](Source/ExtendedAnalytics/Public/EAStudioLibrary.h) delegates to the [game instance subsystem](Source/ExtendedAnalytics/Public/EAStudioSubsystem.h). One scope allows 128 simultaneous attempts. Repeated terminals, stale or foreign handles, invalid values and recursive emissions are rejected. **Abandon Attempt** releases a handle without fabricating a failure. Success means submission to Foundation. Disk delivery depends on Foundation's consent, batching and destinations.

Choose one Foundation recording path per action. If a gameplay tag already forwards the same action, keep that path or remove its mapping before adding a helper. Existing GameAnalytics calls remain independent. An explicit project mapping is needed to emit their local equivalents. Avoid parallel destinations when only a local file is wanted.

## Run without Unreal

Python 3.10+ and a C++20 compiler can generate a standalone interactive HTML report directly from the same dashboard model. Open the generated HTML in a browser. The report runs offline and has no resource dependencies. See the [overview and comparison screenshots](Docs/Reporting.md#standalone-report-screenshots).

```sh
python3 -B Scripts/report.py --output Playtest.html
python3 -B Scripts/report.py --input closed.jsonl --legacy-project sample-game
python3 -B Scripts/report.py --input closed.jsonl --legacy-project sample-game --compare A B --output Comparison.html
```

Without an input the tool uses the synthetic four-session sample. Without an output it previews counts. Use only explicitly authorized external recordings, one project, up to 5,000 approved events, 256 windows and 12 builds. The standalone report uses the built-in name and field allowlist. All approved game fields and timestamps are embedded. UUID headers and paths are omitted. Treat the report as another sensitive copy. Keep outputs outside the managed store.

## Verification

Use Python 3.10+ from the plugin folder. On Linux, install a GCC or Clang C++20 toolchain and the system SQLite 3 shared library. Run the following commands in a fresh checkout.

```sh
python3 -B Scripts/validate.py --benchmark
python3 -B Scripts/validate.py --sanitize
python3 -B Scripts/validate.py --preview Resources/Samples/TwoSessions.jsonl
```

On Windows, use an x64 Visual Studio developer shell with MSVC and the Windows SDK. Run `python -B Scripts/validate.py --benchmark` and `python -B Scripts/report.py --output Playtest.html`. The portable tests link the SDK's `winsqlite3.lib`. The editor uses Unreal's SQLiteCore module. Sanitizer runs require Linux.

The runner uses temporary directories for all build and test data. It covers the model, journal, interrupted-file recovery, real SQLite transactions, exports, dashboard and isolated host scripts. The count-only preview also accepts `--live` and `--legacy-project`. The optional [browser test](Tests/test_dashboard.py) uses Playwright and Chromium on the synthetic HTML report. Use `python3 -B Tests/test_dashboard.py Playtest.html Overview.png Comparison.png` with fresh screenshot destinations.

Follow the [Win64 host guide](Docs/Host.md) for engine builds, automation, optional PIE travel and replay, receipt comparison and remaining platform checks. See the [local verification record](Docs/Verification.md) before integrating.

## Troubleshooting and cleanup

- **No rows** — check rejection counts. Set **Legacy project** to a short project slug if the source lacks one. Review unknown event names before allowing them in settings. A project file-access policy can deny loading.
- **No file** — check opt-in, enable the File sink before starting PIE, ensure it is allowed, and flush after an accepted event. File paths are relative to the project Saved folder.
- **Reset** — revoke active recordings, finish pending erasures, refresh the library, clear the preview, end helper scopes, stop PIE and disable local recording and the File sink. Delete only authorized test recordings and their copies. Review other destinations separately. To remove the plugin, remove its game calls, Blueprint references and Build.cs dependencies, disable it in the project and rebuild. Existing Foundation recordings stay usable.
