# UnrealExtendedAnalytics implementation plan

**Status** · Design only · Branch `feature/unreal-extended-analytics` · Baseline [main at c78b9cd](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/c78b9cd3cc2351c743cf0da31c502cd6fbf41a53) · Foundation 1.10.0 · UE 5.8 reference host

**First release goal** — Run an offline playtest, open **Extended Framework → Analytics → Analytics Studio**, find the level with the highest failure rate, inspect the attempts behind that number and compare two builds. Close Unreal, reopen the project and reproduce the same report without a network connection, account or vendor SDK.

Start with a read-only view of existing Foundation sessions. Add an opt-in recorder for packaged games, then build the reports on the same data contract. Projects can adopt the dashboard without changing existing instrumentation. A future studio-owned web service can consume explicitly authorized events through a separate module.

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

A–F define the local release. Design the event identity and permissions in B and C before storing production data. G and H are independent follow-ups. Check a box when the implementation and its stated evidence are available. Record the tested revision, engine build, platform and artifact location in the release notes.

## Data flow

```text
C++ / Blueprint / approved message channels
                  |
         Foundation Analytics
                  |
         LocalAnalytics sink
                  |
     Sanitized session journals ----+
                                    |
Selected Foundation JSONL --------->+--> Import preview --> Editor index --> Analytics Studio
                                                                                |
                                                                        Selected export
```

The recording process needs no database. Analytics Studio can open sessions from a packaged playtest on another machine. Future sync would receive a separately authorized copy at capture time, with no dependency on the editor index.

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

- [ ] **A1.1** Create `UnrealExtendedAnalytics/UnrealExtendedAnalytics.uplugin`, experimental and disabled by default. Declare Foundation as the only required Extended plugin. Target 1.10 and check 1.9 compatibility in F1.3. Guard the oldest verified release with `EF_REQUIRE_FOUNDATION_VERSION`.
- [ ] **A1.2** Put event definitions, validation, Blueprint functions and the local sink in `ExtendedAnalytics` (Runtime). Keep the reader, index, query engine, Slate views and editor commands in `ExtendedAnalyticsEditor` (Editor). Keep automation fixtures out of packaged content.
- [ ] **A1.3** Use `UEFDeveloperSettings` for project policy and per-user editor preferences for recent files, layout and filters. Verify the new settings page is distinct from Foundation's **Extended Analytics** page.
- [ ] **A1.4** Build the minimal host with Foundation and Analytics only. Inspect runtime dependencies for editor, SQL, network uploader and vendor SDK leakage. Confirm the host still builds with Analytics disabled and existing Foundation events still work.

### A2. First playback

- [ ] **A2.1** Add a sanitized two-session fixture and a short guide to generating a real session with Foundation's File sink in PIE. Include a level start, failure, retry and completion. Use a test project with external destinations disabled.
- [ ] **A2.2** Register a hidden dockable tab through `FEFEditorMenu::Register` and `AddTab`. Skip UI registration in commandlets. Unregister the menu, tab spawner and callbacks safely on unload.
- [ ] **A2.3** Provide **Open session** and **Open sample**. Parse selected UTF-8 JSONL incrementally on a worker. Show the source, imported count, rejected count, session ID, sequence, UTC time, name and permitted fields. Keep this first view in memory.
- [ ] **A2.4** Sort by sequence within a session. Mark missing start or end markers, gaps and malformed lines. Ignore an incomplete final line until it is complete. Keep input files unchanged.
- [ ] **A2.5** Open two simultaneous PIE recordings, select one session, inspect its retry and reopen the source after restarting the editor. Confirm records from the other game instance never appear in that timeline.

## B. Event contract

### B1. One event across projects and destinations

- [ ] **B1.1** Write `Docs/EventFormat.md` and fixtures for version 1. Preserve Foundation's `name`, `timestamp`, `sessionId`, `sequence` and string `attributes`. Add a stable, project-scoped `projectId`, `schemaVersion` and non-secret build, platform and environment labels. Omit raw `userId`.
- [ ] **B1.2** Use `(projectId, sessionId, sequence)` as the immutable event key from capture through indexing, export and any future delivery. Preserve positive 64-bit sequences losslessly, including in JSON readers that use floating point. Reject ambiguous legacy numbers. Keep event identity independent of wall time, filename and upload order.
- [ ] **B1.3** Separate the local capture window from event identity. Record a new random `captureId` on each authorized interval. Split timelines on account or permission changes even when Foundation retains the same game-instance session ID. Never join two windows into one attempt or funnel.
- [ ] **B1.4** Specify allowed names, attribute types, units, maximum sizes and cardinality. Reject unbounded names, nested payloads, non-finite values, invalid signs and malformed timestamps. Count failures by reason without echoing rejected data.
- [ ] **B1.5** Define migrations for unversioned Foundation JSONL. Ask for the source project when identity is missing. Treat a legacy session as one unverified window, label its unknown account boundaries and exclude it from identity-based reports. Flag unknown versions and conflicting duplicates. Permit a newer reader to ignore optional fields without silently changing metric definitions.

Example of a proposed local row. The sequence uses decimal text on disk to preserve full precision.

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

- [ ] **B2.1** Provide typed C++ and Blueprint helpers for **Start Attempt**, **Complete Attempt**, **Fail Attempt**, **Record Resource Source**, **Record Resource Sink** and **Record Design Event**. Return an attempt handle at start. Validate terminal operations against that handle.
- [ ] **B2.2** Forward each call once through `UEFAnalyticsSubsystem::RecordEvent`. Let projects map existing names and fields to report roles in a versioned editor profile. Keep generic Foundation calls available and avoid direct file or network writes from gameplay.
- [ ] **B2.3** Document one recording owner per action. Test a game that already forwards a gameplay-tag message or uses another analytics provider. Prevent duplicate reporting when helpers and automatic mappings overlap.
- [ ] **B2.4** Test Blueprint and C++ equivalence, localized number parsing, repeated attempts, missing terminals, invalid or stale handles, overlapping levels and world travel. Include a short example of adopting the plugin in an existing project.

| Report role | Suggested event names | Required values |
|---|---|---|
| Session | `session_start`, `session_end` | Use Foundation markers when present. Accept `durationSeconds` only when the recorded interval covers the whole session. |
| Progression | `level_started`, `level_completed`, `level_failed` | Stable level key and attempt ID. Terminal events add elapsed milliseconds and an optional controlled reason. |
| Economy | `resource_source`, `resource_sink` | Currency, positive integer amount in documented base units and controlled reason. Event name determines direction. |
| Design | Project-defined approved names | Declared dimensions and units. Supply a mapping for each funnel step. |

## C. Local capture

### C1. Permission and lifetime

- [ ] **C1.1** Default recording to off. Require explicit project enablement, the host's local recording permission for the active account, Foundation collection enabled and consent granted. A remembered or default Foundation grant alone cannot authorize a new account.
- [ ] **C1.2** Register one named `LocalAnalytics` sink per game instance after initializing its Foundation dependency. Honor `DisabledSinks`, detect name collisions and remove only the instance this plugin owns. Exercise two PIE worlds and teardown in both orders.
- [ ] **C1.3** Open a recording window only after permission. Snapshot the current session and highest sequence already observed, using only metadata for the cutoff. Reject older events still in a Foundation batch. Never copy payloads from debug history or `OnEventRecorded`. Test a grant that flushes buffered events before the consent delegate runs.
- [ ] **C1.4** On denial, loss of permission, logout or user switch, close the window, invalidate queued work and detach the sink. Recheck the window before committing data. Drain or discard in-flight work before acknowledging deletion. Test revocation while a worker is writing and immediate regrant to another account.
- [ ] **C1.5** Apply an allowlist to the final merged attributes, including globals and forwarded message fields. Exclude free text, account identifiers, tokens, receipts, proofs, image bytes and raw tracking data. Test seeded values against journals, imports, indexes, diagnostics and exports. Use the same policy for custom events. Default legacy imports to approved fields only, including in the A2 preview.
- [ ] **C1.6** Provide a local-only setup diagnostic listing active Foundation destinations and known SDK collection settings. Explain that Foundation fans out events to other enabled sinks and File creates a separate copy. Never change another plugin's settings silently. Verify a clean reference host emits zero analytics requests.
- [ ] **C1.7** Distinguish **Stop recording**, **Revoke permission** and **Erase local history**. Define revocation to remove the affected active recording and pending data. Provide explicit erasure of previous stored sessions, caches, indexes and managed exports. Disclose separately owned source files and exported copies beyond the plugin's control.

### C2. Durable local journal

- [ ] **C2.1** Write sanitized, versioned UTF-8 JSONL under `Saved/UnrealExtendedAnalytics/<projectId>/Sessions/` with generated safe filenames. Separate projects, processes, PIE instances and capture windows. Use an app-private writable path on devices. Exclude this data from save sync, backup and source control where supported.
- [ ] **C2.2** Copy validated, size-bounded records into a bounded queue in `SendEvents`. Use a single writer per journal, keep Unreal objects on the game thread and serialize off-thread. Handle timed delivery even when Foundation never calls `Flush(false)`.
- [ ] **C2.3** Rotate active segments by size, seal with a recoverable finalization step and recover complete lines after interruption. Define a flush interval and report the possible loss window. Track committed sequence separately from enqueued sequence.
- [ ] **C2.4** Handle backgrounding, resume, travel, manual flush, `Flush(true)`, sink removal and shutdown with finite waits. A missing Foundation start or end is valid. Store observed bounds separately and label partial sessions. Never fabricate a completion or exact playtime.
- [ ] **C2.5** Enforce configurable age, bytes, event size and queue limits. Delete the oldest sealed segments first. Protect active writes, bound retries and expose dropped counts, disk errors and last successful flush through `Extended.Status`. Never use `IsReady() == false` as a privacy gate because Foundation buffers for unready sinks.
- [ ] **C2.6** Exercise full disk, read-only directories, long stalls, half a UTF-8 character, a torn final record, duplicate segments, clock rollback, forced termination and a clean restart. Prove recording failures cannot block gameplay indefinitely or affect game saves.

## D. Editor data model

- [ ] **D1** Treat journals and explicitly imported sanitized copies as the source of truth. Build a disposable SQLite index using the editor's `SQLiteCore` where supported. Verify editor platform support early. Keep the A2 reader usable if indexing is unavailable.
- [ ] **D2** Index projects, source segments, capture windows, events, approved dimensions and attempt summaries. Enforce the immutable event key with a unique constraint. Index session sequence, time, name, build and level. Keep schema, metric and mapping versions separate.
- [ ] **D3** Import selected files or folders with a preview of project, build, session range, fields, estimated size and policy exclusions. Treat external input as untrusted. Bound line length, nesting, file count and total bytes. Reject path escapes, follow no external references and use parameterized queries.
- [ ] **D4** Store a per-source checkpoint at the last complete record in the same transaction as its rows. Detect rotation, truncation and replacement. Resume after cancellation or failure. Drop exact duplicates and report conflicting values for the same key without overwriting accepted records.
- [ ] **D5** Run imports, queries and rebuilds off the UI thread. Publish consistent snapshots, page large results and ignore stale results after a filter change or tab close. Bound caches and show import progress and cancellation.
- [ ] **D6** Make index rebuilds atomic. Honor retention, erasure and source removal on rebuild. Never auto-import a deleted external source. Test failed migrations, simultaneous reads during capture and a rebuild from an empty cache.
- [ ] **D7** Export only a user-selected scope with a field preview and redaction summary. Support CSV aggregates and versioned JSONL records. Neutralize spreadsheet formulas and check Unicode and time zones. Reimport a sanitized export twice and verify unchanged totals.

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

- [ ] **E1.1** Build a shared filter bar for project, date range, environment, build, platform, map or level and capture completeness. Default to one project. Separate PIE, QA and packaged data. Persist named filters per editor user and provide a one-click reset.
- [ ] **E1.2** Show source folders, last index time, active recording state, missing fields, dropped events, malformed rows and duplicate conflicts. Provide actionable empty, interrupted, permission-blocked, indexing and unavailable states.
- [ ] **E1.3** Implement **Overview** with session counts, event volume, complete versus partial recordings, median duration, level failures and trends. Show units, sample counts and exclusions on each chart. A session count cannot establish unique player count.
- [ ] **E1.4** Implement **Sessions** with a searchable list, ordered timeline, attempt grouping, relative time, sequence gaps and a sanitized field inspector. Link each chart selection to its underlying sessions and preserve filters when navigating back.
- [ ] **E1.5** Implement **Progression** with started, completed, failed and unfinished attempts per level, retry counts, failure reasons and time to completion. Selecting a failure reason opens the matching attempts.
- [ ] **E1.6** Implement **Funnels** with ordered event steps, optional attribute conditions and a time window. Display step totals, conversion from the previous step, overall conversion and drop-off. Allow inspection of sessions that stopped at a selected step.
- [ ] **E1.7** Implement **Economy** with sources, sinks, net flow and top reasons by currency. Keep units separate. Show missing or invalid amounts. Avoid inferring a balance when the opening value is unknown.
- [ ] **E1.8** Implement **Compare builds** with two explicitly selected populations, shared filters, absolute changes, percentage-point differences for rates and sample sizes. Flag incompatible mapping versions, empty groups and unequal observation windows.
- [ ] **E1.9** Include a data table for each chart, keyboard navigation, readable labels, non-color indicators and deterministic sorting. Verify narrow docks, high DPI, dark theme, long labels, tab restoration and cancellation during refresh.

### E2. Metric definitions and acceptance dataset

- [ ] **E2.1** Count distinct Foundation sessions per project. Evaluate each attempt within one capture window using level and attempt ID. Match the first valid terminal after its start. Treat a retry as a new start with a new attempt ID. Flag orphans and conflicting terminals. Report both completion per start and failure per resolved attempt with visible denominators.
- [ ] **E2.2** Count each recording window once per ordered funnel step. Order by sequence, require distinct events for successive steps and ignore repeated matches for a completed step. Never combine users or sessions. Label time-window results affected by invalid timestamps.
- [ ] **E2.3** Use valid measured durations for complete intervals. Display observed spans separately for interrupted captures. Use UTC for date filters with an inclusive start and exclusive end. Show unavailable rates as “No data” when the denominator is zero.
- [ ] **E2.4** Ship the following deterministic fixture with one window per session, one project, one level and identical event mappings. Record the expected output in automated tests and the Studio walkthrough.

| Session | Build | Attempts in order | Gold movements | Recorded duration |
|---|---|---|---|---|
| S1 | A | Start → fail, retry → complete | +100, −30 | 60 s |
| S2 | A | Start → fail | +20 | 120 s |
| S3 | B | Start → complete | +40, −10 | 90 s |
| S4 | B | Start → interrupted | None | Unknown |

- [ ] **E2.5** Assert four sessions, three complete intervals, median duration 90 s, five starts, two completions, two failures and one unfinished attempt. Completion per start is 40%. Failure per resolved attempt is 50%. The start → complete funnel converts 2 of 4 windows.
- [ ] **E2.6** Assert gold sources 160, sinks 40 and net +120. Build A completes 1 of 3 starts, build B completes 1 of 2. The difference is +16.7 percentage points after rounding. Selecting failed attempts shows S1 and S2 only.
- [ ] **E2.7** Repeat after shuffling input files, duplicating a segment, rebuilding the index and exporting a filtered view. Add an orphan terminal and a second currency to verify diagnostics and separation. Automate the expected changes.

## F. Local release

### F1. Verification matrix

- [ ] **F1.1** Add deterministic parser, normalization, migration, retention, recovery and metric tests. Run them against the shared fixtures on every change. Keep generated recordings and machine-specific databases out of the repository.
- [ ] **F1.2** Add `UnrealExtendedAnalytics.*` Unreal automation using [Foundation test helpers](UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Testing/EFTestHelpers.h). Exercise `MaxBatchSize=1`, normal batching, disabled collection, unknown → granted, denied → granted, optional session markers, account changes, reentrant cancellation and a late writer completion.
- [ ] **F1.3** In UE 5.8, run Editor automation and the shared editor menu check. Build a clean Win64 Development and Shipping host. Confirm no editor modules, test fixtures or SQLite index ship with the game. Repeat with just Foundation and Analytics, testing Foundation 1.10.0 and 1.9.0 separately. Claim 1.9 compatibility only if the same tests pass. Check the plugin-disabled build separately.
- [ ] **F1.4** Measure a representative 30-minute playtest and a synthetic 100,000-event import. Record hardware, engine build, event sizes, write queue depth, loss, disk growth, p95 game-thread cost, import time, peak memory, query latency and cancellation time.
- [ ] **F1.5** Start with provisional desktop targets of under 1 ms p95 sink work per 50-event batch, under 250 ms p95 for warm overview filters on the reference dataset and under 1 second for cancellation feedback. Report regressions and adjust targets only with recorded measurements.
- [ ] **F1.6** Before claiming Android, Quest or iOS support, package and test each target for writable storage, sandbox and backup behavior, suspend, offline restart, interrupted writes, authorized file retrieval and erasure. Record untested targets explicitly.
- [ ] **F1.7** Repeat the offline walkthrough in an isolated host with network access monitored, then disconnected. Verify capture, analysis, deletion and export work in both cases. Confirm no analytics connections, upload jobs or credential prompts.

### F2. Handoff

- [ ] **F2.1** Publish installation, Blueprint and C++ examples, event dictionary, local-only configuration, storage paths, privacy and erasure guide, troubleshooting and rollback procedure. Include screenshots and the expected fixture report.
- [ ] **F2.2** Update the suite README, architecture table, module list and editor menu once the plugin exists. Document coexistence with Foundation File, HTTP and third-party analytics, including how to avoid parallel copies.
- [ ] **F2.3** Have a second project follow the guide from a clean checkout. Import an existing Foundation session, record a new one, compare builds, restart the editor and erase the sample. Archive sanitized results and list remaining platform gaps before tagging a local release.

## G. Further local work

- [ ] **G1** Add opt-in death and interaction heatmaps using explicitly supplied gameplay positions, map revision, origin and units. Aggregate into cells and validate alignment across world-origin changes. Exclude headset tracking, room geometry and other sensitive spatial data.
- [ ] **G2** Add D1, D7 and D30 retention only after a project supplies an approved stable pseudonymous key, a reset policy and complete observation windows. Distinguish local installations from players and exclude immature cohorts from denominators.
- [ ] **G3** Add saved report definitions and optional mappings for Gameplay, Quest, GAS, Save and PerfSentinel. Use existing game-approved events and summaries. Require no producer plugin and avoid automatic forwarding of arbitrary message payloads.
- [ ] **G4** Explore locally aggregated frame-time, errors and build regressions. Define sampling, dropped-sample counts and provenance. Measure recorder overhead separately from gameplay performance.

## H. Future web service

**Decide now** — Keep the versioned record, immutable event key, project scope and data classification independent of storage and delivery. Local recordings and imports carry no upload authorization. Turning on a service in a later version must leave historical data private.

**Implement later** — The following work is outside A–F. No server, credentials, transport module or persistent upload queue is needed for local release.

- [ ] **H1** Compare Foundation's existing HTTP sink with a separate opt-in `ExtendedAnalyticsSync` module. Use one uploader per destination. Require the chosen path to isolate projects, accounts, consent windows and destinations. Never repurpose Foundation's unscoped pending files as the local journal.
- [ ] **H2** Draft a versioned HTTPS ingestion contract for `POST /v1/events/batches`. Specify project and schema versions, batch ID, maximum sizes, accepted and duplicate event keys, per-record rejection reasons and retryable errors. Preserve the B1 event key across every retry.
- [ ] **H3** Require explicit upload permission at collection and again at transmission. Only newly eligible events enter a separate bounded outbox. Keep imports, diagnostics and local history excluded. Purge pending rows on revocation and isolate endpoint or account changes.
- [ ] **H4** Persist acknowledgements transactionally. Retry transient failures with bounded exponential backoff, jitter and server rate limits. Quarantine permanent schema failures without blocking the queue. Test offline restart, partial acknowledgement, duplicate requests and a lost response after server commit.
- [ ] **H5** Enforce server-side deduplication by project, session ID and sequence. Validate project authorization, schema, timestamps, allowed fields and quotas. Treat all client events as untrusted and keep them out of entitlement, purchase and economy authority.
- [ ] **H6** Use scoped, revocable ingestion credentials. Keep administrative secrets on the server. Document tenant isolation, retention, deletion requests, audit access, data residency and incident response before a hosted pilot.
- [ ] **H7** Replay the E2 fixture through an isolated test service. Compare local and remote totals and failure diagnostics. Verify account A offline → revoke → switch to B → reconnect sends no A data. Disable sync and rerun the complete local walkthrough unchanged.
- [ ] **H8** Select backend and dashboard technologies only after estimating event volume, retention, hosting cost and access requirements. Keep the Unreal event API stable regardless of the selected server stack.
