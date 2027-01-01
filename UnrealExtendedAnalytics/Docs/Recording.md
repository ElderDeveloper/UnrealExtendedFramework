# Recording a local playtest

Analytics Studio has two independent controls. Gameplay helpers forward events through Foundation, which can send them to every enabled sink. The optional `LocalAnalytics` sink records a filtered copy on the developer's desktop. It never sends a network request. It cannot disable collection by Foundation, a platform SDK or another provider.

## Choose an owner for each event

Before a playtest, inspect **Project Settings → Extended Framework → Extended Analytics**, `GetDestinationSummary()` and the host's SDK settings. Review the active sink list, the File and Http configuration, gameplay-tag forwarding, console logging and any unknown provider. The summary counts unrecognized sinks and configured message channels. With Foundation 1.17 or newer it also counts active forwarding roots. A selected parent and its child share one active root. It intentionally omits endpoint values, headers and unknown names. SDK collection outside Foundation is unknown.

In **Project Settings → Extended Framework → Analytics Studio → Instrumentation → Action Owners**, enter one [action key](EventFormat.md#action-keys-for-recording) per action that has another recording path. Unlisted actions keep using helpers. Restart the game instance after changing either the rules or Foundation's forwarded channels.

| Owner | How to configure it |
|---|---|
| `Helper` | Call the Studio helper. If the game also broadcasts a message, supply its actual tag in **Message Channel** so Studio can detect accidental forwarding. |
| `ForwardedMessage` | Supply the actual tag. Configure a matching channel in Foundation's **Forwarded Message Channels**. A parent channel includes every descendant. The game broadcasts the message once. |
| `External` | Keep the existing direct `RecordEvent` call or independent Unreal provider. The game owns that call. Studio never starts a provider or forwards events to it. |

For example, if Foundation already forwards `Game.UI` and the game broadcasts `Game.UI.Zoom`, put the following in `Config/DefaultGame.ini`. The second entry leaves purchases with the game's existing provider.

```ini
[/Script/ExtendedAnalytics.EAStudioSettings]
+ActionOwners=(ActionKey="design_event/ui/zoom",Owner=ForwardedMessage,MessageChannel=(TagName="Game.UI.Zoom"))
+ActionOwners=(ActionKey="resource_sink/gold/shop",Owner=External)
```

With this configuration `RecordDesignEvent("ui", "zoom", 1, "steps")` returns false before Foundation assigns a sequence. The forwarded message keeps its tag name. [Approve it separately](EventFormat.md#action-keys-for-recording) to record it locally. An externally owned attempt returns an invalid start handle. Keep all of its terminal events with that same producer.

Check **Get Action Owner** on the game instance's Studio subsystem. A duplicate key, missing required forwarding or two owners for the same action return `Conflict` and block that helper. **Get Destination Summary** and desktop `Extended.Status` report counts and warnings without printing project identifiers. An invalid key or more than 128 entries blocks all helpers until the configuration is corrected and the game instance restarts.

Foundation 1.16 merges parent, child and repeated subscriptions at game instance startup. Studio reads the same active policy. Earlier Foundation versions install one listener per selection, so remove overlapping roots to avoid a conflict. Direct calls and external providers remain independent. Two uncoordinated submissions get distinct identities, so import cannot merge them by action or timing.

Run `Automation RunTests UnrealExtendedAnalytics.Runtime.ActionOwners+UnrealExtendedAnalytics.Runtime.ProviderCoexistence` in a Development Editor. The [tests](../Source/ExtendedAnalytics/Private/Tests/EAStudioTests.cpp) exercise Foundation's message bus and a separate local Unreal `AnalyticsLog` session. They never instantiate your project's configured provider.

## Configure the project

Install the bundled Foundation 1.16 (minimum 1.10) and enable Unreal Extended Analytics. Add `ExtendedAnalytics` and `ExtendedFoundation` to your game's module dependencies. Set **Analytics Studio → Local Recording** before launching. The defaults keep recording off. A minimal example for `Config/DefaultGame.ini` follows.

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

    FGuid Capture;
    const FEFResult Start = Studio->TryStartLocalRecording(AlreadyAuthorizedFoundationUser, Capture);
    if (!Start.IsSuccess()) return;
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

Pass the exact value the game set via `SetUserId`. An empty expected ID matches only anonymous events. The local recorder compares account IDs case-sensitively and omits them from its output and diagnostics. A different session, lost sink registration, disabled recording, denied or unknown consent, or `DiscardPending` also closes the grant.

**Call `EndInstrumentation()` before logout, switching accounts or losing host permission.** This invalidates outstanding attempts and revokes active and still-closing recordings. Recheck consent and explicitly grant the next scope. Even when the anonymous ID stays empty, the game knows when its own permission ends.

- **Foundation 1.15** checks the account before opening a writer. A changed ID invalidates helper scopes and local grants synchronously, even when the ID changes back before the next event. Reassigning the same ID preserves the grant. The recorder uses `GetLastSequence()` to exclude all events through the grant, including a row currently in a debug callback.
- **Foundation 1.10–1.14** can check the expected ID only on delivered rows. The host must close the previous account's scope before switching, even when no events are emitted. The recorder uses the latest debug row for the sequence cutoff.

### Diagnose a rejected start

**Try Start Local Recording** returns a Foundation `FEFResult` from `LocalAnalytics` plus a capture GUID. A failed request clears the output GUID. **Start Local Recording** keeps its original GUID-only signature. An accepted request schedules asynchronous work. Check recording status for later write errors.

| Result code | Action |
|---|---|
| `ConsentRequired`, `CollectionDisabled`, `RecordingDisabled`, `SinkDisabled` | Review host authorization, Foundation consent and the two project settings pages. |
| `AccountMismatch`, `AccountTransition` (1.15+) | Wait for the change to finish and authorize the exact current account. |
| `InvalidArgument` | Review the project slug, labels, expected ID, limits and approved event names. |
| `SinkConflict`, `SinkPending` | Check the registered owner of `LocalAnalytics` or wait for the next registration tick. |
| `AlreadyRecording`, `Suspended` | Finish the active recording or wait for the app to return to the foreground. |
| `WriterUnavailable`, `NotAvailable` | Check capacity, threading support, desktop platform and subsystem lifetime. |

Desktop `Extended.Status` uses the same setup checks and reports blocking conditions without opening a journal. The host still decides who may record.

When Unreal sends its application background notification, Studio closes admission, wakes the worker to checkpoint and seal delivered events, and refuses new grants until foreground. Foundation's pending batch stays untouched. On return, recheck the account and both permissions, then call `StartLocalRecording` again. Start a fresh instrumentation scope to keep attempts within the new window. A process killed before the worker finishes may leave only the previous checkpoint. Desktop focus changes do not guarantee these lifecycle notifications.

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

## Timing a playtest in Unreal Insights

Launch a Development Editor with `-trace=cpu,frame -tracefile="D:/Trials/Studio.utrace"` using an existing private directory and a fresh filename. Record a representative playtest, open the library, apply a filter twice and cancel a refresh. Open the trace in Timing Insights and filter CPU timers by `EAStudio_`.

- Compare game-thread `EnqueueBatch` with worker `JournalPump` and its nested `CheckpointIO`. Use full 50-event batches for the sink p95. The gap between threads includes scheduling and batching. A timer alone cannot measure an individual event's queue delay.
- Compare `ReadFiles` or `IndexQuery` and `BuildReport` on the worker with `RefreshView` and `RefreshReport` on the Slate thread. Measure visible cancellation separately. Record the engine, hardware, dataset size, peak queue, drops and disk growth with the trace.

## Offline checks and interrupted capture recovery

From the plugin directory run `python3 Scripts/verify_recorder.py` on Linux or `python -B Scripts/verify_recorder.py` in an x64 Visual Studio developer shell on Windows. Add `--stress` to repeat seal, erase, repeat deletion and suppressed reopen 80 times. The optional `--sanitize` flag requires Linux. A C++20 compiler and Python 3 are required. Engine automation is under `UnrealExtendedAnalytics.Runtime`.

The portable recorder exercise injects a short write and a failed sync, then revokes during separate write and sync stalls. Check that the revoked sync never advances the recorded count and that the neighboring synthetic profile survives. `Automation RunTests UnrealExtendedAnalytics.Runtime.Recording` invokes the background and foreground handlers on one instance. Test actual suspension, forced termination, backup exclusions and storage permissions separately on each target.

For an interrupted, unsealed journal, first shut down every writer and confirm permission still applies. Supply the exact capture directory and a fresh private output outside the store.

```sh
python3 Scripts/verify_recorder.py --recover /path/to/Saved/UnrealExtendedAnalytics/harbor-game/Sessions/<capture-guid> --output /private/recovered.jsonl
```

Replace the example paths before running. Use `--event Name` for each approved custom event. The command checks deletion markers, the checkpoint and segment continuity, revalidates complete committed lines with the production reader and refuses duplicate sequences. It limits the preview to 32 MiB and 50,000 rows. It never changes the source or creates a seal. Bytes following the checkpoint are ignored, including torn or partial UTF-8 tails. Treat the output as a separate sensitive file and delete it when review is complete.
