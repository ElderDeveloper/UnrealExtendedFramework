# UnrealExtendedAnalytics implementation plan

**Status** · 0.9.0 experimental source · [Original plan base df78994](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/df78994db34be8bd34528cc07c2ad27011babbf4) · Foundation 1.10.0 reference baseline · Merged suite verification on Foundation 1.12.0 and UE 5.8.4

**First release goal** — Run an offline playtest, open **Extended Framework → Analytics → Analytics Studio**, find the level with the highest failure rate, inspect the attempts behind that number and compare two builds. Close Unreal, reopen the project and reproduce the same report without a network connection, account or vendor SDK.

The editor previews existing Foundation sessions and indexes sealed local recordings and accepted copies. The desktop recorder is opt-in. Packaged builds await host verification. Projects already recording Foundation events can open them without changing gameplay code. Projects using only GameAnalytics must also emit selected actions to Foundation to record them locally. A future studio-owned web service can consume explicitly authorized events through a separate module.

## Implementation progress

**61 of 72 local release tasks checked.** The 11 open local tasks still need host or platform evidence. Two of the 12 follow-ups in G and H have design records. The UE 5.8.4 Win64 editor passed 12 checks with Analytics enabled and one Foundation smoke test with it disabled. Both Development game builds and loose staging comparisons passed. [The verification record](UnrealExtendedAnalytics/Docs/Verification.md#foundation-and-unreal) distinguishes NullRHI widget checks and staged dependencies from rendered UI, cooked packages and device checks.

Start with the [walkthrough](UnrealExtendedAnalytics/README.md), [sample screenshots](UnrealExtendedAnalytics/Docs/Reporting.md#standalone-report-screenshots) or [verification record](UnrealExtendedAnalytics/Docs/Verification.md). The standalone HTML report uses the same C++ metrics as the editor. Its screenshots show the browser view.

| Area | Available in 0.9.0 | Remaining evidence for 1.0 |
|---|---|---|
| A · Playback | Separate settings, two-world PIE replay, paired Development staging and disabled Foundation smoke test | Extend the build matrix to Shipping and cooked packages under F1.3 |
| B · Contract | [Version 1 format](UnrealExtendedAnalytics/Docs/EventFormat.md), legacy mappings, compiled Blueprint and native attempts, map travel | Verify action ownership with forwarded messages and another provider |
| C · Recording | [Explicit desktop grants](UnrealExtendedAnalytics/Docs/Recording.md), bounded queue, segmented journal, checkpoints, interruption recovery, retention and erasure | Verify storage permissions, real disk exhaustion and suspension on target systems |
| D · Library | [Transactional SQLite index](UnrealExtendedAnalytics/Docs/Index.md), engine SQLiteCore adapter, conflict rules, erasure across rebuilds, scoped CSV and JSONL exports | Review file dialogs and package contents in the host matrix |
| E · Dashboard | [Six report views](UnrealExtendedAnalytics/Docs/Reporting.md), saved filters, drill-downs, build comparison, cancellation and restored session column widths | Verify rendered tab placement, keyboard navigation, narrow docks and high DPI |
| F · Verification | Linux and Win64 portable checks, 100,000-event benchmarks, editor automation and a [Win64 host runner](UnrealExtendedAnalytics/Docs/Host.md) | Finish the host matrix, traffic audit, Insights trace and independent project walkthrough |

**Acceptance result** — Four synthetic sessions produced 21 events, five starts, two wins, two explicit failures and one unfinished attempt. Win rate was 2/4 and completion per start was 2/5. Build B improved completion by 16.7 percentage points with incomplete follow-up. Reopening, rebuilding and importing duplicate rows preserved the totals.

**Release boundary** — Keep recording disabled until the host authorizes it. End instrumentation before changing accounts. Explicitly disable other destinations in the isolated trial. Local recording permission cannot authorize an upload. Preserve the version guard for Foundation 1.10 while gathering host evidence.

## Documentation review

**Reviewed 2026-12-30.** The offline goal is feasible with the existing Foundation event stream, a portable journal and an editor index. The checks below cover published APIs, SDK source and metric definitions. The checkboxes track implementation and tests. No Unreal build or device run is implied.

**Implementation decision** — Playback, recording and reports share the same event identity and field policy. A–F require neither the GameAnalytics SDK nor a web service. Keep existing projects' analytics providers intact. Use the definitions below when comparing results across systems.

| Question | Verified behavior | Decision for Analytics Studio |
|---|---|---|
| What is a win? | [GameAnalytics metrics][gmetrics] measure wins among completed and failed attempts. | Show win rate over resolved attempts and completion over starts side by side. Leave an interrupted attempt unresolved. |
| Who converted? | [AnalyticsIQ funnels][gfunnel] use users and allow steps in any order. Its progression ratios use user populations. | Default to an **ordered capture-window funnel**. Keep its denominator visible. Do not label it a user funnel or use its drop-off to infer churn. |
| What is one session? | [GameAnalytics][gconfig] manages its own sessions and can persist an identity. [Unreal's game instance subsystem][uegame2] lives for one game instance. | Distinguish observed Foundation sessions, recording windows and complete measured durations. Split PIE instances and account changes. Defer user metrics. |
| Can the plugin coexist with GameAnalytics? | GameAnalytics can own [Unreal's provider interface][ueanalytics2]. Foundation has a separate sink system. | Add a Foundation sink only. Leave `ProviderModuleName` unchanged. Provide explicit mappings for existing instrumentation. |
| Can packaged builds stay portable? | Epic's [SQLiteCore][uesql] is a runtime plugin. [Plugin references][uedesc] support target filters. | Restrict the index dependency to Editor targets. Store portable journals in packaged games. Verify the actual build receipts. |

**Foundation compatibility.** The implementation branch used Foundation 1.10.0. The later [main revision 3a68707](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/3a68707135890e143e546d8f9fc29e2cbccd0dd1) introduced Foundation 1.11.0. The merged suite contains 1.12.0. See the [host matrix](UnrealExtendedAnalytics/Docs/Verification.md#foundation-and-unreal) for coverage by version.

### SDK evidence and limits

- Reviewed [GameAnalytics Unreal 6.3.2][gadesc] for UE 5.8.0 and the [C++ 5.4.4 dependency][galog]. The [Unreal integration guide][gunreal] describes the 6.x interface. In this version the [generic provider][gaprov] can turn attributes into separate Design events or dimension changes and ignores `FlushEvents`. The [native implementation is disabled in Editor][gaeditor]. Existing vendor calls do not automatically enter Foundation.
- Use the [Unreal event guide][gtrack] and [typed SDK declarations][gatypes] to review mappings. The [general Resource page][gres] lists up to 50 currencies. The [Unreal configuration][gconfig] and [desktop validator][gaval] indicate 20 currencies and 20 item types. A future adapter should use the stricter limits until each target SDK is verified. Local reporting needs its own configurable limits.
- [Collection API guidance][gapi] treats exit or a replacement start as possible failures. The local recorder requires an explicit failure signal. A crash, permission change or missing final line cannot establish gameplay failure. Keep the local attempt key separate from any SDK retry counter.
- [GameAnalytics configuration][gconfig] explains that disabling event submission can still allow remote configuration. Test the offline guarantee with vendor plugins excluded and analytics destinations disabled. Test coexistence in a separate host.

## Delivery order

| Milestone | Deliverable | Completion evidence |
|---|---|---|
| [A · First useful slice](#a-first-useful-slice) | Open a Foundation JSONL session in a dockable editor tab | Fixture and a real PIE recording show the same ordered timeline after reopening the tab |
| [B · Event contract](#b-event-contract) | Versioned records, schemas and Blueprint helpers | C++ and Blueprint inputs produce matching events and stable IDs |
| [C · Local capture](#c-local-capture) | Bounded offline recording, privacy controls and recovery | Consent, shutdown, account switch, disk failure and isolation tests pass |
| [D · Editor data model](#d-editor-data-model) | Rebuildable local index and safe import | Delete the index, rebuild it and reproduce the original totals |
| [E · Analytics Studio](#e-analytics-studio) | Overview, sessions, progression, economy, funnels and build comparison | A known dataset produces exact results across filters and drill-downs |
| [F · Local release](#f-local-release) | Reusable plugin, tests, samples, setup and performance evidence | An independent project completes the offline walkthrough |
| [G · Further local work](#g-further-local-work) | Optional heatmaps, retention and integrations | Each feature has its own data and privacy requirements |
| [H · Future web service](#h-future-web-service) | Optional delivery to a studio-owned endpoint | A separate milestone after the offline release |

A–F define the local release. Finalize the event identity, field policy and permissions in B and C before storing production data. G and H are independent follow-ups. Check a box when the implementation and its stated evidence are available. Record the tested revision, engine build, platform and artifact location in the release notes.

## Data flow

```text
C++ / Blueprint / approved message channels
                 |
         Foundation Analytics ----> Other enabled sinks (independent copies)
                 |
         LocalAnalytics sink
                 |
       Sealed local journals ------------------------------------+
                                                                 |
Selected JSONL --> In-memory preview --> Explicit acceptance ----+--> Editor library
                       |                                                |
                       +----------------> Analytics Studio <------------+
                                                 |
                                          Selected export
```

The recorder needs no database. Only sealed, authorized journals or explicitly accepted sanitized imports feed the persistent index. Live tails stay in memory. For a playtest on another machine, preview explicitly approved closed files outside the managed store. Verify the target’s file retrieval and permissions first. Future sync would receive a separately authorized copy at capture time, with no dependency on the editor index.

## Existing framework contracts

| Existing source | Design consequence |
|---|---|
| [Analytics library](UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Analytics/EFAnalyticsLibrary.h) and [event and sink types](UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Analytics/EFAnalyticsTypes.h) | Reuse the existing Blueprint calls, `FEFAnalyticsEvent`, per-session sequence and `IEFAnalyticsSink`. Game code records each event once. |
| [Collection, consent and batching](UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSubsystem.cpp) | Debug history and `OnEventRecorded` receive events before the collection checks. A grant can flush held events before the change notification. Persist only eligible sink deliveries. |
| [Settings](UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Analytics/EFAnalyticsSettings.h) and [built-in sinks](UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSinks.cpp) | File already produces session JSONL under `Saved/Analytics` by default. HTTP has retries and a separate pending folder. Use neither folder as the new recorder's private storage. |
| [Editor menu](UnrealExtendedFoundation/Source/ExtendedFoundationEditor/Public/EFEditorMenu.h) and [suite conventions](ARCHITECTURE.md) | Register with the shared menu and follow the suite's settings, version and module boundaries. |
| [ExtendedSQL](UnrealExtendedSQL/README.md) and [ExtendedDebug](UnrealExtendedDebug/README.md) | ExtendedSQL currently targets Win64. Keep recording portable. Debug already displays recent events. Studio owns historical analysis and comparison. |

## A. First useful slice

### A1. Plugin boundaries

- [x] **A1.1** Create `UnrealExtendedAnalytics/UnrealExtendedAnalytics.uplugin`, experimental and disabled by default. Declare Foundation as the only required Extended plugin. Use the branch’s 1.10 baseline and check 1.9 and 1.11 in F1.3. Guard the oldest verified release with `EF_REQUIRE_FOUNDATION_VERSION`.
- [x] **A1.2** Put event definitions, validation, Blueprint functions and the local sink in `ExtendedAnalytics` (Runtime). Put the reader, index, query engine and Slate views in `ExtendedAnalyticsEditor` (Editor). Follow [Epic's module rules][uemodules] and [plugin dependency rules][ueplugins]. Keep tests and fixtures out of packaged content.
- [x] **A1.3** Use `UEFDeveloperSettings` for project policy and per-user editor preferences for recent files, layout and filters. [The editor registry test](UnrealExtendedAnalytics/Source/ExtendedAnalyticsEditor/Private/Tests/EAStudioPlaybackTests.cpp) verified that **Analytics Studio** and Foundation's **Extended Analytics** pages have different sections, titles and backing objects.
- [x] **A1.4** Build a minimal host with only Foundation and Analytics from the suite. Diff the dependency graph and staged receipts against the same host with Analytics disabled. The [Win64 Development comparison](UnrealExtendedAnalytics/Docs/Verification.md#win64-development-game-comparison) found no new editor, SQLite, sync or vendor library in the receipts, link inputs, DLL imports or staged files. Foundation consent, batching and message forwarding passed with Analytics disabled.

### A2. First playback

- [x] **A2.1** Add a sanitized two-session fixture and a short guide to generating a real session with Foundation's File sink in PIE. Include a level start, failure, retry and completion. Use a test project with external destinations disabled.
- [x] **A2.2** Use [`FGlobalTabmanager`][ueui2] to register a hidden Nomad tab spawner. Expose it through `FEFEditorMenu::Register` and `AddTab`. Skip UI registration in commandlets. On [tab close][uedock], cancel work and invalidate callbacks. Handle refused closure safely. Unregister the menu before releasing commands and spawners.
- [x] **A2.3** Provide **Open session** and **Open sample**. Parse selected UTF-8 JSONL incrementally on a worker. Show the source, imported count, rejected count, session ID, sequence, UTC time, name and permitted fields. Keep this first view in memory.
- [x] **A2.4** Within a session, order by numeric sequence. Show missing markers, gaps and rejected records without inferring loss from a gap alone. Defer an incomplete live tail. For a sealed import, parse a valid final row without a newline or count a malformed tail once. Never modify the source.
- [x] **A2.5** Open two simultaneous PIE recordings, select one session, inspect its retry and reopen the source after restarting the editor. [Capture and Reopen](UnrealExtendedAnalytics/Tests/Host/EAStudioPIETests.cpp) checked both timelines in two processes. Each contained only the four events and two attempt IDs from its own game instance.

## B. Event contract

### B1. One event across projects and destinations

- [x] **B1.1** Write `Docs/EventFormat.md` and version 1 fixtures. Preserve the meanings of Foundation's name, UTC timestamp, session ID, sequence and approved string attributes. Add `projectId`, `schemaVersion`, `captureId` and build, platform and environment labels. Source these labels from project settings and capture metadata. Treat imported values as unverified labels. Flag unknown labels for legacy data and omit raw `userId`.
- [x] **B1.2** Use `(projectId, sessionId, sequence)` as the immutable event key across recording, indexing, export and future delivery. Write sequence as canonical decimal text in 1…9,223,372,036,854,775,807. Parse and sort as a signed 64-bit integer. Reject signs, leading zeroes, overflow and non-integers. Never identify an event by timestamp or filename.
- [x] **B1.3** Separate the local capture window from event identity. Record a new random `captureId` on each authorized interval. Keep a small, versioned local manifest with window bounds, monotonic elapsed time, dropped counts and seal state. Treat missing closure metadata as interrupted. Exclude the manifest from event totals and uploads. Split timelines on account or permission changes even when Foundation retains the same game-instance session ID. Never join two windows into one attempt or funnel.
- [x] **B1.4** Specify approved names, types, units, size and cardinality budgets. Cap input sizes before parsing or indexing. Reject helper names beyond [Foundation's 128-character limit](UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSubsystem.cpp#L307-L329) to avoid truncation collisions. Map vendor hierarchies separately. Reject non-finite values, duplicate JSON member names, malformed timestamps, nested payloads and oversize rows. Count rejections by reason. Apply [cardinality guidance][glimits] by separating bounded dimensions from measurements and unique IDs.
- [x] **B1.5** Use a strict import reader for unversioned [Foundation File JSONL](UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSinks.cpp). Require a valid session ID, UTC timestamp and a positive numeric sequence at most 9,007,199,254,740,991 per the [JSON interoperability range][rfc]. Verify the original token before floating-point conversion. Prompt for missing project identity. Reject unsupported versions and report unknown optional fields.
- [x] **B1.6** Give each legacy session a deterministic, unverified window. Never infer player continuity from it. Allow event counts and timelines. Require reliable attempt keys for attempt metrics and known window boundaries for conversion reports. Show exclusion reasons and keep field mappings versioned.

Example of an accepted version 1 row. The sequence uses decimal text on disk to preserve full precision.

```json
{
  "schemaVersion": 1,
  "projectId": "sample-game",
  "sessionId": "2265e998-022e-4c24-83c6-967629a8760a",
  "sequence": "14",
  "captureId": "955b74aa-2935-46fb-a2c5-889838748a32",
  "timestamp": "2026-12-30T10:20:34.000Z",
  "build": "playtest-42",
  "platform": "Win64",
  "environment": "playtest",
  "name": "level_failed",
  "attributes": {
    "level": "harbor",
    "attempt_id": "a2",
    "reason": "fall",
    "duration_ms": "24500"
  }
}
```

### B2. Instrumentation

- [x] **B2.1** Provide C++ helpers and [Blueprint function library][ueblue] nodes for **Start Attempt**, **Complete Attempt**, **Fail Attempt**, **Record Resource Source**, **Record Resource Sink** and **Record Design Event**. Return an opaque handle scoped to the originating game instance and account. Reject repeated or foreign terminals. The local sink pairs starts and terminals only inside one authorized window.
- [x] **B2.2** Forward each call once through `UEFAnalyticsSubsystem::RecordEvent`. Let projects map existing names and fields to report roles in a versioned editor profile. Keep generic Foundation calls available and avoid direct file or network writes from gameplay.
- [ ] **B2.3** Document one recording owner per action. Test a project with gameplay-tag forwarding and another with an existing Unreal provider. Show the owner and warn on overlapping mappings. Prevent helper and message paths from recording the same action twice. Expose no automatic provider interception or forwarding.
- [x] **B2.4** Test Blueprint and C++ equivalence, localized number parsing, repeated attempts, missing terminals, invalid or stale handles, overlapping levels and world travel. See [compiled Blueprint parity](UnrealExtendedAnalytics/Source/ExtendedAnalyticsEditor/Private/Tests/EAStudioBlueprintTests.cpp), the [verification record](UnrealExtendedAnalytics/Docs/Verification.md#foundation-and-unreal) and the [adoption example](UnrealExtendedAnalytics/Docs/Recording.md#configure-the-project).

| Report role | Suggested event names | Required values |
|---|---|---|
| Session | `session_start`, `session_end` | Use Foundation markers when present. Accept `durationSeconds` only when the recorded interval covers the whole session. |
| [Progression][gprog] | `level_started`, `level_completed`, `level_failed` | Stable level key and local attempt ID. Map to one to three contiguous hierarchy parts. Keep terminal integer score, elapsed milliseconds and a controlled failure reason separate. |
| [Economy][gres] | `resource_source`, `resource_sink` | Currency, positive integer base units, documented scale and controlled reason. Map item type and item key explicitly. Direction comes from the event name. Real-money purchases need a separate model. |
| [Design][gdesign] | Project-defined approved names | Bounded dimensions and optional finite numeric value with a unit. Keep dynamic scores, coordinates, timestamps and unique identifiers out of names. |

For an existing GA-instrumented project, maintain a mapping table alongside the game's instrumentation. A future vendor adapter would compose one to five Design segments of at most 64 characters each, validate a contiguous Progression path, and require configured resource currency and item types. Convert base units only once. Pass a positive amount for both SDK flows because the [desktop SDK negates sinks internally][gaevt]. Test representability and reject lossy conversions. A negative amount from a raw export must never be negated twice. These are mapping rules for a possible integration, outside the local release.

## C. Local capture

### C1. Permission and lifetime

- [x] **C1.1** Default recording to off. Require project enablement, an explicit local recording grant from the host for the active account, `IsCollecting()` and `GetConsent() == Granted`. A project-wide remembered or default grant cannot authorize an account on its own. Treat unknown consent as closed even if Foundation consent is optional.
- [x] **C1.2** Use one `UGameInstanceSubsystem` and [initialize its Foundation dependency][ueinit] in the same subsystem collection. Register one `LocalAnalytics` sink per instance. Honor `DisabledSinks` and name collisions at registration and before writes. Detach only the owned instance. The [two-world PIE test](UnrealExtendedAnalytics/Tests/Host/EAStudioPIETests.cpp) exercised Foundation shutdown flush before Studio stop in one world and after Studio stop in the other, then let Unreal tear down both worlds.
- [x] **C1.3** Open a window only after authorization. Freeze a session-specific sequence cutoff at that point using only the latest sequence metadata. Accept only later eligible `SendEvents` deliveries. Reject held events flushed before the [grant notification](UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSubsystem.cpp#L458-L488) and older rows still in a shared batch. Never persist payloads from `OnEventRecorded` or recent history.
- [x] **C1.4** Provide explicit host hooks before logout or any account change and after a fresh grant. [`SetUserId`](UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSubsystem.cpp#L528-L531) supplies no switch notification. Invalidate the window immediately on account mismatch, lost permission, denial, unknown consent or `DiscardPending`. Make late chunks inert, defer structural detachment until delivery iteration ends and fence the worker before confirming erasure.
- [x] **C1.5** Apply an allowlist to the final merged attributes, including globals and forwarded message fields. Exclude free text, account identifiers, tokens, receipts, proofs, image bytes and raw tracking data. Test seeded values against journals, imports, indexes, diagnostics and exports. Use the same policy for custom events. Default legacy imports to approved fields only, including in the A2 preview.
- [x] **C1.6** Provide a setup diagnostic listing known active Foundation sinks, configured forwarding and visible SDK settings. Foundation fans out to other sinks. File and HTTP may own independent copies. Flag unknown provider state and conflicting destinations. A local toggle cannot enforce privacy for the entire host. Never modify another plugin's configuration silently.
- [x] **C1.7** Distinguish **Stop recording** (seal), **Revoke permission** (discard pending work and remove the affected active capture) and **Erase local history** (delete selected managed history and derived data). Show pending and failed deletions. Explain that independently owned source files, previous exports outside the store and other providers have separate deletion policies.
- [x] **C1.8** Exercise A → B in one batch, a grant followed by reentrant recording, grant → unknown → regrant, external sink replacement and revocation during a delayed write. [Nested recording](UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSubsystem.cpp#L348-L375) can deliver N+1 before N. Keep the grant cutoff fixed, deduplicate by key and preserve both authorized records. [Win64 evidence](UnrealExtendedAnalytics/Docs/Verification.md#win64-recorder-and-permissions).

### C2. Durable local journal

- [ ] **C2.1** Write allowlisted UTF-8 JSONL under [`FPaths::ProjectSavedDir()`][uepaths] in `UnrealExtendedAnalytics/<projectId>/Sessions/`. Generate safe components and separate projects, processes, PIE instances and capture windows. Verify app-private storage, backup exclusions and writable paths on each target. Exclude recording data from save sync and source control.
- [x] **C2.2** Bound queued records by count and bytes on the game thread. Use one game-thread producer and one consumer per journal. Budget for the reserved slot in [`TCircularQueue`][uecircle] or add explicit admission limits to unbounded [`TQueue`][uequeue]. Reserve capacity for stop and revoke signals. Move owned, sanitized values to workers. Keep workers independent of UObjects and borrowed batch references. Schedule writes from `SendEvents` because timed delivery can occur without `Flush(false)`. Count overflow without blocking gameplay.
- [x] **C2.3** Rotate, flush and seal segments by time and size. Check [write and flush results][uefileio]. Checkpoint committed file offsets independently of sequence order. Recover complete lines and record a clean seal or interruption. Quantify the total loss window across Foundation batching, queued work and file flushing.
- [x] **C2.4** Handle normal stop while attached. A host-authorized [Foundation flush](UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSubsystem.cpp#L377-L448) affects every sink. Without one, seal only records already delivered to this sink. Never force a flush during revocation. Support shutdown with no `Flush(true)`, missing markers and unready sinks. Keep observed spans separate from measured durations.
- [x] **C2.5** Enforce configurable age, bytes, event size and queue limits. Delete the oldest sealed segments first. Protect active writes, bound retries and expose dropped counts, disk errors and last successful flush through `Extended.Status`. Never use `IsReady() == false` as a privacy gate because Foundation buffers for unready sinks.
- [ ] **C2.6** Exercise full disk, read-only directories, long stalls, half a UTF-8 character, a torn final record, duplicate segments, clock rollback, forced termination and a clean restart. Prove recording failures cannot block gameplay indefinitely or affect game saves.
- [ ] **C2.7** On [application backgrounding][ueapp2], promptly checkpoint delivered data. The OS may terminate the process without another callback. Revalidate permissions and account ownership before resuming. Test foreground, travel, suspension, immediate termination and partial recovery on hardware. Do not rely on a final session event.

## D. Editor data model

- [x] **D1** Use sealed journals and explicitly accepted sanitized copies as the source of truth. For the indexed Editor build, declare a `SQLiteCore` plugin reference restricted to `TargetAllowList = ["Editor"]` and a private `ExtendedAnalyticsEditor.Build.cs` dependency. Require SQLiteCore in that build. A2 playback must survive a database open or indexing failure. An engine without SQLiteCore would need a separate build configuration.
- [x] **D2** Index projects, sources, windows, events, approved dimensions and attempt summaries. Enforce the composite event key. Bind sequences as signed 64-bit values using [prepared statements][uesqlstmt]. Index time, name, build and level. Set the index format version with [`FSQLiteDatabase`][uesqldb]. Keep mapping and metric versions separate.
- [x] **D3** Import selected files or folders with a preview of project, build, session range, fields, estimated size and policy exclusions. Treat external input as untrusted. Bound line length, nesting, file count and total bytes. Reject path escapes, follow no external references and use parameterized queries.
- [x] **D4** Commit each complete-record checkpoint and its accepted rows in one transaction. Detect replacement, rotation and truncation. Record source membership separately from event identity. Prefer a managed original over an overlapping legacy row. Never enrich a redacted row from another source. Quarantine unequal rows of equal authority and surface the conflict.
- [x] **D5** Give the database connection a dedicated [worker][ueworker] for open, bind, step, reset and close. [UE task pipes][uejobs] can change threads. Bound and page queries, publish immutable snapshots to Slate, cancel between chunks and ignore stale results. Let shutdown finish safely before module unload. Never wait for open-ended work in the UI.
- [x] **D6** Keep an authoritative source list and erasure records outside the disposable index. Block stale imports, remove all affected segments, caches and derived rows, and honor deletion after restart. Close statements and connections before replacing an index. If using [SQLite WAL][sqlitewal], account for its sidecar files. A crash during erasure must resume cleanup before making data visible.
- [x] **D7** Export only a user-selected scope with a field preview and redaction summary. Support CSV aggregates and versioned JSONL records. Neutralize spreadsheet formulas and check Unicode and time zones. Reimport a sanitized export twice and verify unchanged totals.
- [x] **D8** Test a real write transaction because [read-write opens can fall back to read-only][uesqlopen]. Distinguish [Busy, Error, Row and Done][uesqlstep]. Bound lock retries, roll back failures, close statements and check database integrity before publishing a rebuilt cache. Retain the last valid view or use A2 playback on failure.
- [x] **D9** Verify imports in both orders for File and local journals, partial exports, file replacement and deliberate key conflicts. Repeat after deleting a source, erasing during indexing, crashing mid-cleanup and rebuilding. Require identical totals and no reappearance of erased records.

## E. Analytics Studio

The main view should answer a question in three actions. Select a build and level, choose the largest source of failure, then inspect a matching attempt. Keep the active filters visible throughout.

| Area | What the developer sees |
|---|---|
| Top bar | Project, source, date, environment, build A or A/B comparison, refresh and export |
| Left navigation | Overview, Sessions, Progression, Funnels, Economy and Compare builds |
| Main panel | Headline values, one selected chart and a sortable table of contributing groups |
| Details panel | Selected session timeline, attempt boundaries, approved attributes and links back to the report |
| Status bar | Capture state, indexed files, pending changes, exclusions, dropped events and last refresh |

### E1. Dashboard workflow

- [x] **E1.1** Build a shared filter bar for project, date range, environment, build, platform, map or level and capture completeness. Default to one project. Separate PIE, QA and packaged data. Persist named filters per editor user and provide a one-click reset.
- [x] **E1.2** Show source folders, last index time, active recording state, missing fields, dropped events, malformed rows and duplicate conflicts. Provide actionable empty, interrupted, permission-blocked, indexing and unavailable states.
- [x] **E1.3** Implement **Overview** with observed sessions, explicit start and end counts, partial recordings, event volume, mean and median complete-session duration, failure trends and sample sizes. Distinguish game-instance sessions from capture windows. Keep unique users, DAU and retention hidden without reliable longitudinal identity.
- [x] **E1.4** Implement **Sessions** with a searchable list, ordered timeline, attempt grouping, relative time, sequence gaps and a sanitized field inspector. Link each chart selection to its underlying sessions and preserve filters when navigating back.
- [x] **E1.5** Implement **Progression** with starts, completions, explicit failures, unfinished attempts, retries, win rate, completion per start, failure reasons and time to completion. Rank levels by failures per resolved attempt. Display denominators, flag small samples, place undefined rates last and break ties by level key. Make each count drill down to matching attempts.
- [x] **E1.6** Implement **Funnels** with ordered steps, attribute conditions and an optional elapsed-time limit. Label the unit **Capture windows**. Show step totals, conversion from previous and first steps, drop-off and matching timelines. Display the ordering rule and time limit on screen and in exports.
- [x] **E1.7** Implement **Economy** with source, sink, net flow and top reasons by currency and scale. Sum integer units with overflow detection. Apply direction once. Report missing, invalid and incompatible amounts. Derive no wallet balance without an opening value.
- [x] **E1.8** Implement **Compare builds** with two explicitly selected populations, shared filters, absolute changes, percentage-point differences for rates and sample sizes. Flag incompatible mapping versions, empty groups and unequal observation windows.
- [ ] **E1.9** Include a data table for each chart, keyboard navigation, readable labels, non-color indicators and deterministic sorting. Verify narrow docks, high DPI, dark theme, long labels, tab restoration and cancellation during refresh.

### E2. Metric definitions and acceptance dataset

- [x] **E2.1** Count distinct `(projectId, sessionId)` for observed sessions. For attempts, group by project, session, window, level and attempt key. Each retry gets a new key. Match the first valid terminal after a start. Flag orphan and conflicting terminals separately. Use one consistent set of accepted attempts for headline rates, comparisons and drill-downs.
- [x] **E2.2** For an ordered funnel, count each eligible window at most once per step. Require strictly increasing event sequences and distinct matches. Allow unrelated events between steps. If a time limit expires, let a later matching first step start a fresh candidate. Keep the longest valid prefix per window. Flag clock reversals and exclude invalid elapsed-time candidates. Never stitch windows together.
- [x] **E2.3** Use UTC half-open filters `[from, to)`. Filter raw event totals by event time and attempt cohorts by start time. Evaluate terminals in the same authorized window, including those after the filter end up to the displayed observation cutoff. Mark still-open attempts as unfinished. Apply the same cohort and cutoff rules to the first step of a funnel. Mark incomplete follow-up on both build cohorts. Use “No data” for a zero denominator.

| Display label | Numerator | Denominator |
|---|---|---|
| Win rate | Completed attempts | Completed + failed attempts |
| Failure rate | Failed attempts | Completed + failed attempts |
| Completion per start | Completed attempts | All starts, including unfinished attempts |
| Ordered funnel conversion | Windows reaching all steps in order | Eligible windows matching the first step |
| Mean playtime per complete session | Sum of valid full-session durations | Sessions with a valid full-session duration |

Registration can miss `session_start` and teardown can miss `session_end`. Show the manifest's capture duration even when complete-session playtime is unavailable. Never substitute an observed event span for a missing duration. Report only full-session durations with evidence of complete coverage. Mark capture-only measurements separately. Preserve the distinction between started sessions, ended sessions and sessions observed through any event.

- [x] **E2.4** Ship the following deterministic fixture with one window per session, one project, one level and identical event mappings. Record the expected output in automated tests and the Studio walkthrough.

| Session | Build | Attempts in order | Gold movements | Recorded duration |
|---|---|---|---|---|
| S1 | A | Start → fail, retry → complete | +100, −30 | 60 s |
| S2 | A | Start → fail | +20 | 120 s |
| S3 | B | Start → complete | +40, −10 | 90 s |
| S4 | B | Start → interrupted | None | Unknown |

- [x] **E2.5** Assert four observed sessions, three complete intervals, mean and median duration 90 s, five starts, two completions, two failures and one unfinished attempt. Win rate and failure rate are each 50% (2/4). Completion per start is 40% (2/5). The ordered start → complete funnel converts 50% (2/4 windows).
- [x] **E2.6** Assert gold sources 160, sinks 40 and net +120. Build A completes 1 of 3 starts, build B completes 1 of 2. The difference is +16.7 percentage points after rounding. Selecting failed attempts shows S1 and S2 only.
- [x] **E2.7** Repeat after shuffling input files, duplicating a segment, rebuilding the index and exporting a filtered view. Add an orphan terminal and a second currency to verify diagnostics and separation. Automate the expected changes.
- [x] **E2.8** Add a second fixture with one ordered X → Y window, one Y → X window and one session split into two windows containing X and Y respectively. The local funnel must convert 1 of 3 entrants. The reversed order and the split session must fail. Test a repeated step, a successful retry after expiry and a missing first step.
- [x] **E2.9** Verify a level with two wins, one failure and one interruption yields 66.7% wins, 33.3% failures and 50% completion per start. Compare a second level with one failure in one resolved attempt and a third with only unfinished attempts. Rank the second level first and the third last. Confirm a start before midnight and a terminal after midnight contribute to the start day once.

## F. Local release

### F1. Verification matrix

- [x] **F1.1** Add deterministic tests for the parser, normalization, migration, retention, recovery and the E2 fixtures. Include duplicate JSON keys, invalid UTF-8, truncated lines, 2⁵³−1, 2⁵³, 2⁵³+1, signed 64-bit maximum and overflow. Confirm the versioned text path round-trips large valid sequences through SQLite, JSONL and numeric sorting. Reject ambiguous legacy numeric rows.
- [x] **F1.2** Add `UnrealExtendedAnalytics.*` Unreal automation using [Foundation test helpers](UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Testing/EFTestHelpers.h). Exercise `MaxBatchSize=1`, normal batching, disabled collection, unknown → granted, denied → granted, optional session markers, account changes, reentrant cancellation and a late writer completion.
- [ ] **F1.3** Build a clean UE 5.8 Win64 Editor, Development and Shipping host with Foundation 1.10.0. Test the Studio index in Editor and confirm Analytics adds no SQLite module, editor code, vendor SDK or fixtures to packaged games. Compare the disabled build. Repeat the matrix with Foundation 1.11.0, 1.12.0 and 1.9.0. List each tested combination and its results before declaring compatibility.
- [ ] **F1.4** Measure a representative 30-minute playtest and a synthetic 100,000-event import. Record hardware, engine build, event sizes, write queue depth, loss, disk growth, p95 game-thread cost, import time, peak memory, query latency and cancellation time.
- [ ] **F1.5** Start with provisional desktop targets of under 1 ms p95 sink work per 50-event batch, under 250 ms p95 for warm overview filters on the reference dataset and under 1 second for cancellation feedback. Use [Unreal Insights][ueperf] to separate enqueue cost, queue waits, worker I/O and Slate refresh. Report regressions and adjust targets only with recorded measurements.
- [ ] **F1.6** Before claiming Android, Quest or iOS support, package and test each target for writable storage, sandbox and backup behavior, suspend, offline restart, interrupted writes, authorized file retrieval and erasure. Record untested targets explicitly.
- [ ] **F1.7** Use an isolated reference project with all analytics providers except the local sink disabled. Inspect plugin dependencies, receipts and mobile merged manifests. Monitor connections with networking available, then disconnect. Require zero analytics traffic, no uploader or credentials, and working playback, analysis, export and erasure. In a separate project confirm existing providers remain configured and report their independent traffic.
- [x] **F1.8** Split non-UI [Automation Framework][uetest] tests from interactive PIE and Slate checks. Run the `UnrealExtendedAnalytics` group using [Epic's command-line runner][uetest2] with a fresh `-ReportExportPath`. Verify expected test names, reject missing or failed tests and isolate temporary folders. The [Win64 trial](UnrealExtendedAnalytics/Docs/Verification.md#foundation-and-unreal) passed the Foundation menu test, two simultaneous PIE instances, closing a tab mid-query, reopening and session column layout restoration. E1.9 retains the rendered UI checks.

### F2. Handoff

- [x] **F2.1** Publish installation, Blueprint and C++ examples, event dictionary, local-only configuration, storage paths, privacy and erasure guide, troubleshooting and rollback procedure. Include screenshots and the expected fixture report.
- [x] **F2.2** Update the suite README, architecture table, module list and editor menu once the plugin exists. Document coexistence with Foundation File, HTTP and third-party analytics, including how to avoid parallel copies.
- [ ] **F2.3** Have a second project follow the guide from a clean checkout. Import an existing Foundation session, record a new one, compare builds, restart the editor and erase the sample. Archive sanitized results and list remaining platform gaps before tagging a local release.

## G. Further local work

- [ ] **G1** Add opt-in death and interaction heatmaps using explicitly supplied gameplay positions, map revision, origin and units. Aggregate into cells and validate alignment across world-origin changes. Exclude headset tracking, room geometry and other sensitive spatial data.
- [ ] **G2** Add D1, D7 and D30 only with an approved resettable pseudonymous key and adequate history. Define [strict UTC Day N][gmetrics] as activity on the exact Nth calendar day after the cohort trigger. Include only mature cohorts. Distinguish installation, first observed session and [custom-trigger return rate][gretention]. Never infer a player from a session. Test a D2-only return, midnight boundaries, identifier reset and incomplete follow-up.
- [ ] **G3** Add saved report definitions and optional mappings for Gameplay, Quest, GAS, Save and PerfSentinel. Use existing game-approved events and summaries. Require no producer plugin and avoid automatic forwarding of arbitrary message payloads.
- [ ] **G4** Explore locally aggregated frame-time, errors and build regressions. Define sampling, dropped-sample counts and provenance. Measure recorder overhead separately from gameplay performance.

## H. Future web service

**Decide now** — Keep the versioned record, immutable event key, project scope and data classification independent of storage and delivery. Local recordings and imports carry no upload authorization. Turning on a service in a later version must leave historical data private.

**Implement later** — The following work is outside A–F. No server, credentials, transport module or persistent upload queue is needed for local release.

- [x] **H1** Compare Foundation's HTTP sink with a separate opt-in `ExtendedAnalyticsSync` module. [Transport decision](UnrealExtendedAnalytics/Docs/Ingestion.md#transport-decision) calls for a separate module because the current sink sends raw fields and lacks grant, account and endpoint partitioning. Never replay the existing pending folder. Use one uploader per destination.
- [x] **H2** Draft a [versioned HTTPS ingestion contract](UnrealExtendedAnalytics/Docs/Ingestion.md#draft-v1-request) for `POST /v1/events/batches`. Specify project and schema versions, batch ID, maximum sizes, accepted and duplicate event keys, per-record rejection reasons and retryable errors. Preserve the B1 event key across every retry.
- [ ] **H3** Require explicit upload permission at collection and again at transmission. Only newly eligible events enter a separate bounded outbox. Keep imports, diagnostics and local history excluded. Purge pending rows on revocation and isolate endpoint or account changes.
- [ ] **H4** Persist acknowledgements transactionally. Retry transient failures with bounded exponential backoff, jitter and server rate limits. Quarantine permanent schema failures without blocking the queue. Test offline restart, partial acknowledgement, duplicate requests and a lost response after server commit.
- [ ] **H5** Enforce server-side deduplication by project, session ID and sequence. Validate project authorization, schema, timestamps, allowed fields and quotas. Treat all client events as untrusted and keep them out of entitlement, purchase and economy authority.
- [ ] **H6** Use scoped, revocable ingestion credentials. Keep administrative secrets on the server. Document tenant isolation, retention, deletion requests, audit access, data residency and incident response before a hosted pilot.
- [ ] **H7** Replay the E2 fixture through an isolated test service. Compare local and remote totals and failure diagnostics. Verify account A offline → revoke → switch to B → reconnect sends no A data. Disable sync and rerun the complete local walkthrough unchanged.
- [ ] **H8** Select backend and dashboard technologies only after estimating event volume, retention, hosting cost and access requirements. Keep the Unreal event API stable regardless of the selected server stack.

[gmetrics]: https://docs.gameanalytics.com/events-metrics-and-filtering/metrics/
[gfunnel]: https://docs.gameanalytics.com/products-and-features/analytics-iq/funnels/
[gconfig]: https://docs.gameanalytics.com/event-tracking-and-integrations/sdks-and-collection-api/game-engine-sdks/unreal/configuration/
[uegame2]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/UGameInstanceSubsystem?application_version=5.8
[ueanalytics2]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Analytics/IAnalyticsProvider?application_version=5.8
[uesql]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/PluginIndex/SQLiteCore?application_version=5.8
[uedesc]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Projects/FPluginReferenceDescriptor?application_version=5.8
[gadesc]: https://github.com/GameAnalytics/GA-SDK-UNREAL/blob/a512b0fbc0bbfb1b55c18ce1e57eec696d378480/GameAnalytics/GameAnalytics.uplugin
[galog]: https://github.com/GameAnalytics/GA-SDK-UNREAL/blob/a512b0fbc0bbfb1b55c18ce1e57eec696d378480/CHANGELOG.md#L4-L7
[gunreal]: https://docs.gameanalytics.com/event-tracking-and-integrations/sdks-and-collection-api/game-engine-sdks/unreal/
[gaprov]: https://github.com/GameAnalytics/GA-SDK-UNREAL/blob/a512b0fbc0bbfb1b55c18ce1e57eec696d378480/GameAnalytics/Source/GameAnalytics/Private/GameAnalyticsProvider.cpp#L246-L329
[gaeditor]: https://github.com/GameAnalytics/GA-SDK-UNREAL/blob/a512b0fbc0bbfb1b55c18ce1e57eec696d378480/GameAnalytics/Source/GameAnalytics/Private/GameAnalytics.cpp#L162-L172
[gtrack]: https://docs.gameanalytics.com/event-tracking-and-integrations/sdks-and-collection-api/game-engine-sdks/unreal/event-tracking/
[gatypes]: https://github.com/GameAnalytics/GA-SDK-UNREAL/blob/a512b0fbc0bbfb1b55c18ce1e57eec696d378480/GameAnalytics/Source/GameAnalytics/Public/GameAnalytics.h#L172-L184
[gres]: https://docs.gameanalytics.com/events-metrics-and-filtering/event-types/resource-events/
[gaval]: https://github.com/GameAnalytics/gameanalytics-sdk-cpp/blob/7c2fd34d73f080e4815baeb5e5e2df60135c4880/source/gameanalytics/GAValidator.cpp#L591-L633
[gapi]: https://docs.gameanalytics.com/event-tracking-and-integrations/sdks-and-collection-api/api/event-types/
[uemodules]: https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-modules?application_version=5.8
[ueplugins]: https://dev.epicgames.com/documentation/en-us/unreal-engine/plugins-in-unreal-engine?application_version=5.8
[ueui2]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Slate/FGlobalTabmanager?application_version=5.8
[uedock]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Slate/SDockTab?application_version=5.8
[glimits]: https://docs.gameanalytics.com/event-tracking-and-integrations/data-retention-and-limits/event-tracking-and-cardinality-limits/
[rfc]: https://www.rfc-editor.org/rfc/rfc8259.html
[ueblue]: https://dev.epicgames.com/documentation/en-us/unreal-engine/blueprint-function-libraries-in-unreal-engine?application_version=5.8
[gprog]: https://docs.gameanalytics.com/events-metrics-and-filtering/event-types/progression-events/
[gdesign]: https://docs.gameanalytics.com/events-metrics-and-filtering/event-types/design-events/
[gaevt]: https://github.com/GameAnalytics/gameanalytics-sdk-cpp/blob/7c2fd34d73f080e4815baeb5e5e2df60135c4880/source/gameanalytics/GAEvents.cpp#L235-L249
[ueinit]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/FSubsystemCollectionBase/InitializeDependency?application_version=5.8
[uepaths]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Core/FPaths?application_version=5.8
[uecircle]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Core/TCircularQueue?application_version=5.8
[uequeue]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Core/TQueue?application_version=5.8
[uefileio]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Core/IFileHandle?application_version=5.8
[ueapp2]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Core/FCoreDelegates?application_version=5.8
[uesqlstmt]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/SQLiteCore/FSQLitePreparedStatement?application_version=5.8
[uesqldb]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/SQLiteCore/FSQLiteDatabase?application_version=5.8
[ueworker]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Core/FRunnable?application_version=5.8
[uejobs]: https://dev.epicgames.com/documentation/en-us/unreal-engine/tasks-systems-in-unreal-engine?application_version=5.8
[sqlitewal]: https://www.sqlite.org/wal.html
[uesqlopen]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/SQLiteCore/ESQLiteDatabaseOpenMode?application_version=5.8
[uesqlstep]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/SQLiteCore/ESQLitePreparedStatementStepResu-?application_version=5.8
[ueperf]: https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-insights-in-unreal-engine?application_version=5.8
[uetest]: https://dev.epicgames.com/documentation/en-us/unreal-engine/automation-test-framework-in-unreal-engine?application_version=5.8
[uetest2]: https://dev.epicgames.com/documentation/en-us/unreal-engine/run-automation-tests-in-unreal-engine?application_version=5.8
[gretention]: https://docs.gameanalytics.com/products-and-features/analytics-iq/engagement-tools/retention/
