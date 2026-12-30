# Recording a local playtest

Analytics Studio has two independent controls. Gameplay helpers forward events through Foundation, which can send them to every enabled sink. The optional `LocalAnalytics` sink records a filtered copy on the developer's desktop. It never sends a network request. It cannot disable collection by Foundation, a platform SDK or another provider.

## Choose an owner for each event

Before a playtest, inspect **Project Settings → Extended Framework → Extended Analytics**, `GetDestinationSummary()` and the host's SDK settings. Review the active sink list, the File and Http configuration, gameplay-tag forwarding, console logging and any unknown provider. The summary counts unrecognized sinks and configured message channels. It intentionally omits endpoint values, headers and unknown names. SDK collection outside Foundation is unknown.

Use either a helper, a forwarded gameplay message, or an existing call to `RecordEvent` for a given action. Remove the duplicate binding in the game if two paths overlap. The plugin adds no message listener and never intercepts an Unreal analytics provider. Two independent calls receive two different sequence numbers. The recorder cannot infer that they describe one action.

## Configure the project

Install Foundation 1.10 and enable Unreal Extended Analytics. Add `ExtendedAnalytics` and `ExtendedFoundation` to your game's module dependencies. Set **Analytics Studio → Local Recording** before launching. The defaults keep recording off. A minimal example for `Config/DefaultGame.ini` follows.

```ini
[/Script/ExtendedAnalytics.EAStudioSettings]
bEnableLocalRecording=True
ProjectId=harbor-game
BuildLabel=playtest-43
EnvironmentLabel=internal
```

Use a stable lowercase project slug of 1–64 letters, digits, underscores or hyphens starting with a letter or digit. Windows device names are reserved. Choose non-secret build and environment labels from the [event format](EventFormat.md). Build may include `+`. Platform comes from Unreal. For a custom event approve its exact name in both `ExtraRecordedEventNames` for capture and `ExtraEventNames` for viewing. Legacy import mappings do not expand the recording policy.

The sink attaches at subsystem initialization only on Windows, Linux and macOS. Keep local enabled in the project and leave `LocalAnalytics` out of Foundation's `DisabledSinks`. A project toggle changed at runtime takes effect on the next recording ticker visit, normally within 100 ms. An existing sink with this name takes priority. An attached sink remains ready and discards deliveries until explicitly authorized. This prevents Foundation from building a separate backlog for a closed account.

## Authorize the current account

On the game thread, provide an explicit host decision per game instance and account. Check Foundation consent separately, even when the host does not require it globally. A remembered grant cannot start this recorder. In Blueprint, get the **EA Studio Subsystem** from the game instance for recording controls. Use the **Analytics Studio** function library for instrumentation. The following C++ example assumes the game has already checked both permissions.

```cpp
#include "EAStudioSubsystem.h"
#include "Analytics/EFAnalyticsSubsystem.h"
#include "Engine/GameInstance.h"

void Playtest(UGameInstance* Game, const FString& AlreadyAuthorizedFoundationUser)
{
    auto* Events = Game->GetSubsystem<UEFAnalyticsSubsystem>();
    auto* Studio = Game->GetSubsystem<UEAStudioSubsystem>();
    if (!Events || !Studio || !Events->IsCollecting() ||
        Events->GetConsent() != EEFAnalyticsConsent::Granted) return;

    const FGuid Capture = Studio->StartLocalRecording(AlreadyAuthorizedFoundationUser);
    if (!Capture.IsValid()) return;
    if (!Studio->BeginInstrumentation())
    {
        Studio->RevokeLocalRecording();
        return;
    }

    const auto Attempt = Studio->StartAttempt(TEXT("harbor.1"));
    if (Studio->IsAttemptActive(Attempt))
        Studio->CompleteAttempt(Attempt, 420);

    // Only if the host authorizes immediate delivery to ALL configured sinks.
    Events->Flush();
    Studio->StopLocalRecording();
}
```

Use an empty expected user only for Foundation's anonymous events. Foundation 1.10 has no current-user getter or change notification. Pass exactly the value the game set via `SetUserId`. The recorder compares each eligible delivery case-sensitively and never puts this value into queued rows, files or diagnostics. A mismatched account, changed session, replaced sink, disabled recording, denied or unknown consent, or `DiscardPending` invalidates the grant. Revalidation occurs on the game thread, including each delivery and foreground resume. **Call `EndInstrumentation()` before logout, changing user ID, or losing host permission**, even when the game uses only generic Foundation calls. The host must do this even if no event arrives between account changes. This invalidates outstanding attempts and revokes active and still-closing recordings. Grant again explicitly for the next authorized account.

Only `SendEvents` deliveries with a sequence greater than the latest Foundation sequence at grant time can enter the journal. A grant never replays history. Nested recording may deliver N+1 before N. Duplicate sequence numbers already admitted to this window are dropped. The same game-instance attempt can survive world travel. Pairing in reports remains inside one capture. Never supply account IDs, credentials or personal text as approved gameplay codes or globals. The allowlist checks syntax and cannot detect sensitive values that look like legitimate codes.

## Stop, revoke and erase

- **Stop Local Recording** closes admission and asynchronously seals already delivered events. Empty windows create no seal. There is no automatic global flush. Wait for `GetRecordingStatus().Phase` to become `Sealed` or `Empty` before ending the account scope if you intend to retain the capture. Missing session markers are valid. No full-session duration can be inferred from a partial window.
- **Revoke Local Recording** drops pending events immediately and requests removal of active or still-closing journals. It never calls Foundation flush. Check `PendingErasures` and `FailedErasures` until the writer confirms completion. Retry a failed deletion with **Erase Local Capture** when storage is available.
- **Erase Local Capture** accepts a capture GUID in the configured project. The return value acknowledges scheduling. This operation also works with recording disabled. Stop all other writers first. A project-scoped tombstone suppresses the journal and known legacy session copies on the next Studio refresh. Refresh the library to reconcile managed imports and rebuild derived SQLite data. Use the editor's session erase control for a whole session. Independent source files, exported reports, offline recovery copies, screenshots, backups and other providers need their own deletion policies.

Use `Extended.Status` or **Get Recording Status** for state, the latest capture, queued, recorded and dropped counts, last successful checkpoint in Unix seconds, and outstanding or failed deletions. Disk failure closes the window, attempts cleanup and reports an error. The writer never restarts a failed journal. On Windows, pending file deletions can briefly leave an empty folder busy. If Windows reports that folder as nonempty after the scan, the worker retries removing the folder up to five times at 5 ms intervals. It never removes unexpected contents. An invalid start GUID means no grant was opened. Check project settings, consent, sink ownership, labels, platform support and pending requests.

## Files, boundaries and failure modes

The store is `Saved/UnrealExtendedAnalytics/<projectId>/`. A random capture GUID gets a new exclusive `Sessions/<captureId>/` directory. Segments use `000001.jsonl`, `000002.jsonl` and so on. The open segment has a `.part` suffix. `checkpoint.json` tracks the segment and flushed byte offset. A final `manifest.json` records the IDs, UTC endpoints, monotonic elapsed milliseconds, recorded and dropped counts, segment count and clean seal. Only sealed captures enter the managed library automatically. `Erased/<captureId>.erased` markers survive cleanup. Keep these and Studio's deletion ledger when restoring a backup.

- One background writer serializes journal work in the process, with at most 32 active or pending jobs. The game thread admits at most 1,024 events and 2 MiB per journal by default. Each encoded row is at most 4,096 bytes. Full queues drop the incoming event. Deduplication is limited to 4,096 disjoint ranges. Stop and revoke bypass queue limits.
- The writer wakes on delivery and background notifications, checks at 250 ms intervals while active, and checkpoints after at most 512 rows per visit. It rotates at 2 MiB or 60 seconds by default. Files are flushed and synced before publication. Neither a directory-entry power-loss guarantee nor a maximum IO latency is assumed. Slow storage can delay checkpoints and deletion. Module unload joins the writer, so an unresponsive filesystem can delay final shutdown.
- A crash can lose Foundation's current batch (default 15 seconds or 50 events), queued rows, and the uncheckpointed write group. Suspension may occur before the worker runs. The recording layer never forces global delivery. UTC clock changes do not control elapsed time.
- On opening a new segment the writer budgets for that segment against project history and expires the oldest whole sealed captures first. Defaults are 14 days and 128 MiB. Active and interrupted captures count against available space and are never evicted automatically. Metadata, tombstones, editor caches and independent copies need additional disk space. Concurrent processes have distinct GUIDs and no shared quota reservation. Avoid concurrent maintenance. Use local app-private storage and exclude this store from source control, backup and save synchronization.
- Generated paths reject links below the trusted Saved directory. Managed directories use owner-only POSIX permissions. Windows inherits local ACLs. This is plaintext developer data on a trusted filesystem. Check the target's permissions, backup rules, portable package paths and suspend behavior before deployment. Mobile and consoles have no recording backend in this version.

## Offline checks and interrupted capture recovery

From the plugin directory run `python3 Scripts/verify_recorder.py` on Linux or `python -B Scripts/verify_recorder.py` in an x64 Visual Studio developer shell on Windows. Add `--stress` to repeat seal, erase, repeat deletion and suppressed reopen 80 times. The optional `--sanitize` flag requires Linux. A C++20 compiler and Python 3 are required. Engine automation is under `UnrealExtendedAnalytics.Runtime`.

For an interrupted, unsealed journal, first shut down every writer and confirm permission still applies. Supply the exact capture directory and a fresh private output outside the store.

```sh
python3 Scripts/verify_recorder.py --recover /path/to/Saved/UnrealExtendedAnalytics/harbor-game/Sessions/<capture-guid> --output /private/recovered.jsonl
```

Replace the example paths before running. Use `--event Name` for each approved custom event. The command checks deletion markers, the checkpoint and segment continuity, revalidates complete committed lines with the production reader and refuses duplicate sequences. It limits the preview to 32 MiB and 50,000 rows. It never changes the source or creates a seal. Bytes following the checkpoint are ignored, including torn or partial UTF-8 tails. Treat the output as a separate sensitive file and delete it when review is complete.
