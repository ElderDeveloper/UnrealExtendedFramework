# Unreal Extended Analytics

**0.1.0 · Experimental · Source preview**  
Open Foundation JSONL sessions in **Extended Framework → Analytics → Analytics Studio**. Follow a failure and retry in sequence order, inspect approved fields and see which attempts never finished. The editor reads selected files into memory. It creates no database, copies or uploads.

The optional runtime helpers send explicit actions through Foundation. **Every enabled Foundation sink can receive these events.** Enabling Analytics leaves the project's collection settings, HTTP endpoint, providers and `ProviderModuleName` alone. A private recorder, persistent reports, build comparisons and optional studio service are [later milestones](../ANALYTICS_PLAN.md).

## Try the sample

1. Put `UnrealExtendedFoundation` and `UnrealExtendedAnalytics` alongside each other in a C++ project's `Plugins/` folder. Use the Foundation 1.10.0 copy from this branch. The target host is UE 5.8. Editor compilation, packaging and interactive checks are pending.
2. Enable both plugins in the project, regenerate project files and build the Editor target. For C++ gameplay code add `ExtendedAnalytics` and, for direct Foundation calls, `ExtendedFoundation` to the consuming module. Keep editor modules out of game targets.
3. Open **Analytics Studio → Open sample**. The [synthetic fixture](Resources/Samples/TwoSessions.jsonl) interleaves two different sessions. The preview should accept 11 events with zero rejections, zero duplicates and eight omitted fields from empty legacy user IDs.

| Window | Events | Expected result |
|---|---:|---|
| First · playtest-42 | 8 | Harbor attempt a1 fails at #3 with reason `fall`. Retry a2 completes at #5 with score 85. Win rate is 1/2, completion per start is 1/2. Gold source 100 and sink 30 appear separately. |
| Second · playtest-43 | 3 | One unfinished start, one sequence gap and a missing end marker. No explicit failures. Win rate is undefined. |

Select **Failures only** to inspect #3, then turn it off and search for `a2` to see both retry events. Search is case-sensitive and applies to names and approved attribute values. The summary always describes the entire selected window. A page shows at most 250 matches.

Use **Open session…** to combine up to 16 recordings. **Live files** defers a final row without a newline in each file. Use **Reload** to read appended events. Clear that option for a closed recording. A failed read or cancelled load leaves the prior preview intact. **Clear preview** releases the displayed data. Closing the tab cancels pending work. The last directory and failure filter are local editor preferences. Project Settings → Extended Framework → **Analytics Studio** controls the fallback project and additional event names. See the [format and limits](Docs/EventFormat.md).

## Record a local PIE session

Use a disposable project with only Foundation and Analytics from the suite. Exclude analytics providers and any custom sink registrations. Start from a fresh Saved folder and review the full project configuration, including platform overrides. In `Config/DefaultGame.ini` set Foundation's **Extended Analytics** page to the following values.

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
5. Before logout, **before changing Foundation's user ID**, or when host authorization ends, always call **End Instrumentation**. Foundation has no user-change notification. Update consent for the next account and explicitly start a new scope only after permission. Foundation consent loss or subsystem shutdown invalidates open handles. Ending instrumentation alone only closes helper calls. It leaves Foundation and its other event producers running.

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

## Verification

With Python 3.9+ and a GCC or Clang C++20 toolchain, run from this directory. The script builds the actual editor reader in a temporary directory. It checks the descriptor, runs the parser and importer suites and asserts both sample timelines.

```sh
python3 Scripts/validate.py
python3 Scripts/validate.py --sanitize
python3 Scripts/validate.py --preview Resources/Samples/TwoSessions.jsonl
```

The optional count-only preview accepts one to sixteen paths, `--live` and `--legacy-project sample-game`. It uses the built-in event allowlist without loading Unreal project settings. The sanitizer option targets Linux with ASan and UBSan. These checks do not compile or run Unreal.

For an isolated Unreal Editor host with development tests enabled, use a fresh report directory. Run the following command with the host's actual paths.

```sh
UnrealEditor-Cmd Host.uproject -unattended -nop4 -NullRHI -nosound -ExecCmds="Automation RunTests UnrealExtendedAnalytics;Quit" -TestExit="Automation Test Queue Empty" -ReportExportPath="/absolute/path/to/new-report"
```

Confirm four passing tests under `UnrealExtendedAnalytics` in the report — `Runtime.Instrumentation`, `Runtime.Permissions`, `Editor.FoundationFormat` and `Editor.Playback`. In a live editor also run `UnrealExtendedFoundation.Editor.Menu`, close the tab during a load, reopen the sample and repeat the two-instance PIE check after restarting. Test a clean packaged build separately.

## Troubleshooting and cleanup

- **No rows** — check rejection counts. Set **Legacy project** to a short project slug if the source lacks one. Review unknown event names before allowing them in settings. A project file-access policy can deny loading.
- **No file** — check opt-in, enable the File sink before starting PIE, ensure it is allowed, and flush after an accepted event. File paths are relative to the project Saved folder.
- **Reset** — clear the preview, end helper scopes, stop PIE and disable the File sink. Delete only authorized test recordings and their copies. Review other destinations separately. To remove the plugin, remove its game calls, Blueprint references and Build.cs dependencies, disable it in the project and rebuild. Existing Foundation recordings stay usable.
