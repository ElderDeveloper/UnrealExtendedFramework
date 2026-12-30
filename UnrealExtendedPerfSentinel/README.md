# Extended Perf Sentinel

Capture an Unreal Insights trace together with runtime sidecars, then analyze it into reports and an indexed evidence database. Agents and people start with `llm_brief.md` in the report folder: a short, ordered summary of the capture (observations, frame time and which thread bound it, timeline, hitch causes, per-thread costs, rendering, memory, loading, networking). For detail, agents inspect `agent_overview.json` and coverage, and resolve metric/evidence records through the native `UnrealExtendedPerfSentinelEditor.PerfSentinelAgentToolset`. Open **Extended Framework → PerfSentinel** in the Level Editor for capture, analysis and reporting. Packaged Development builds also expose console commands.

The native investigation skill is discoverable through Unreal's `AgentSkillToolset`. It teaches the overview → coverage → metrics → evidence → comparison workflow, including missing-data and clock rules. See [Agent performance workflow](Docs/AgentPerformanceWorkflow.md) for the contract, tool API, instrumentation, limits, and implementation checklist.

## Engine versions

The editor requires UnrealExtendedFoundation 1.8.0 or later in the 1.x series. In [Gameplay Event Inspector](../UnrealExtendedFoundation/Docs/GameplayEventInspector.md), select a recorded playtest to open its analyzed performance report. The report viewer searches the configured report directory for an exact, case-sensitive run ID across all catalog pages. A missing report, multiple matching captures or a truncated catalog leaves the dashboard empty. Analyze the corresponding trace and refresh, or select a session manually. The viewer rechecks the run ID and analysis generation before displaying a match.

The plugin targets UE 5.6 and 5.8. Some pieces need 5.8: the agent toolset and skill (Unreal's ToolsetRegistry), the `raw_ping_ms` network field, and the analyzer's object snapshots and stack samples (TraceServices' object provider and stack frames). On older engines those are left out: the agent toolset is not built, and the report marks `objects` and `stack_samples` coverage `not_applicable` rather than empty.

## Foundation asset metrics

With Foundation 1.9 or newer, enable **Project Settings → Extended Perf Sentinel → Telemetry → Enable Foundation Asset Metrics** and restart the editor or game. This observer defaults to off and is excluded from Shipping. It uses the standard telemetry history and capture settings.

In the `FoundationAssets` domain, process-wide `SyncFallbackCount` counts every synchronous attempt. `SyncFallbackMs`, `SyncFallbackSuccessMs` and `SyncFallbackFailureMs` record total and outcome-specific samples. `LegacyPreloadCount` measures submissions only. Tracked requests have an opaque game-instance identifier. They report request and outcome counts, `RequestMs`, and `QueueMs` only when measured. `PendingRequests`, `QueuedRequests`, `ActiveLeases`, `HeldPaths`, `EstimatedHeldBytes`, `UnknownSizePaths`, `OldestLeaseMs` and `OldestWaitMs` sample the live subsystem at event time. Counters are increments, gauges are current values. Metric names come from a fixed list. Asset paths, owner names and group labels stay out of the metrics.

Run `PerfSentinel.Telemetry.FoundationAssets` to check counting, queue omission, timing units and gauge scope.

## Capture a useful play session

1. Use separate server/client processes for multiplayer investigations. Each process records its own capture; one client's capture cannot describe every server connection.
2. Standard is the profile for frame-time work: CPU, GPU, frames, counters, stats, logs, loading, files, asset metadata, Slate, network, context switches and stack sampling. It leaves out the two heaviest providers, Animation Insights (`animation`, a full pose per skeletal mesh per frame) and TaskTrace (`task`); in a 25 MB/s Rift capture they were 45% and 35% of the trace and inflated CPU cost while capturing. Hitch Diagnosis (tasks), UI / Animation (animation) and Comprehensive Gameplay (both) keep them. Context switches and stack sampling come from the OS (ETW on Windows) and only arrive when the process is elevated; a capture started without elevation leaves them out, logs a warning when it starts, and records `process_elevated` and `unavailable_channel_reasons` in the metadata, which the report shows as known gaps. Memory allocations must start with the process, so they stay in the MemoryLeak profile. LightweightBaseline and the focused profiles record less, which costs less. Increase Network Trace Verbosity only when finer content detail is needed.
3. Start capture, play the scenario, and mark important moments. A capture runs until it is stopped; Auto Stop Capture limits it to a fixed duration. Stop before analyzing.

Capture only collects. The screenshot limit (`MaxInFlightScreenshots`) includes pending readbacks and unfinished PNG writes. Stopping capture waits for those writes. Spike detection, spike screenshots and stats harvesting are off by default (Record Spike Events turns them back on); the analysis finds slow frames afterwards. Frames recorded while another application has focus are marked in the trace (`PerfSentinel.Unfocused.Begin`/`.End` bookmarks and a `PerfSentinel Unfocused` region) and in the frame samples (`app_foreground`, plus `idle_ms` for time the engine slept to hold a frame-rate limit), and the analysis leaves them out of frame statistics. While capturing, Keep Full Speed When Unfocused switches off the editor's "Use Less CPU when in Background" and `t.IdleWhenNotForeground`, then restores them when the capture stops. The trace file also opens with the trace system's history from before the capture; frames before the `PerfSentinel.CaptureStart` bookmark are left out too.

The monitor's own game-thread work sits under the `PerfSentinel_EndFrame` scope (UE 5.6 does not scope `FCoreDelegates::OnEndFrame`). It formats one frame row on the stack per frame, counts actors, components and (every Leak Snapshot Interval) UObject classes in 0.2 ms slices across frames (`world_census_*` fields in the counter rows), and runs the counter, network and collector rows a quarter interval apart. Every sidecar row is serialized and written by the `PerfSentinelWriter` thread (`PerfSentinel_WriteSidecars` scope), so the game thread never waits on the disk; Stop Capture waits for that thread to finish, after the trace has stopped.

```text
PerfSentinel.SetCaptureProfile ComprehensiveGameplay
PerfSentinel.StartCapture HighLatencyRevive
PerfSentinel.Bookmark ReviveStarted
PerfSentinel.Bookmark ReviveDidNotComplete
PerfSentinel.StopCapture
PerfSentinel.AnalyzeLastTrace
PerfSentinel.AnalysisStatus
```

SetCaptureProfile changes the current process settings without saving project configuration. Project Settings → Extended Framework → PerfSentinel controls persistent settings. MemoryLeak and HitchDiagnosis advertise launch requirements; use their dedicated launch workflow when allocation callstacks or platform scheduling are needed.

### Transition bookmarks

Use a fresh run ID for each capture. Keep the same prefix for one transition only. In this [Harbor example](../UnrealExtendedFramework/Docs/LoadingTransitions.md), `I1` identifies the game instance in this process, `A1` the attempt and `T7` the transition within that instance. Emit each bookmark when the corresponding event occurs. Custom profiles must enable the `bookmark` channel.

```text
PerfSentinel.SetRunContext HarborRun041 standalone build041
PerfSentinel.SetCaptureProfile Standard
PerfSentinel.StartCapture HarborEntry
PerfSentinel.Bookmark I1_A1_T7_HarborTravelStart
PerfSentinel.Bookmark I1_A1_T7_InventorySyncStart
PerfSentinel.Bookmark I1_A1_T7_HarborMapLoaded
PerfSentinel.Bookmark I1_A1_T7_InventorySyncEnd
PerfSentinel.Bookmark I1_A1_T7_HarborScreenHidden
PerfSentinel.StopCapture
```

For a same-map hold, omit the travel and map-loaded markers. Emit `I1_A1_T7_FrameworkTimeout` only when Framework reports a timeout. Give that scenario a separate baseline key. For matching beyond the first 200 bookmarks in `findings.json`, query `bookmarks` in `evidence.sqlite`. The [inventory check](../Tests/PluginPlans/README.md) verifies that the map-load and post-load phases share a boundary and overlap the same hold.

## What the evidence measures

| Area | Evidence |
| --- | --- |
| Frame performance | Frame distributions, frame budgets, hitches with likely causes, per-frame game/render/RHI/GPU/idle times, draw calls and primitives, the thread that bound each frame, scopes around affected frames |
| Steady CPU/GPU work per thread | Exclusive scope time per analysed frame for the game, render and RHI threads, task workers and each GPU queue, limited to the capture window (`thread_scope_totals`) |
| Engine events | `*_events.ndjson`: GC with duration, levels added/removed, actor spawn/destroy churn per class, viewport resizes, map loads, focus changes, network and travel failures, player logins/logouts; mapped onto trace time through the capture-start bookmark |
| Capture context | Hardware (cores, RAM, GPU, VRAM, driver, OS), frame pacing, and the render, scalability, GC and network console variables that change what frame times mean |
| Steady CPU/GPU work | Whole-session named-scope aggregates; nested inclusive totals must not be added together as elapsed frame time |
| Memory and lifetime | Runtime physical/virtual memory, GC observations, object/class counts; allocation/tag/callstack detail requires its providers |
| Loading and scheduling | Available load/file/task/platform providers, with requested-but-missing coverage reported |
| Connection health | Sampled native gameplay NetDriver/connection counters: bytes and packets per interval, RTT and jitter, loss indicators, reliable outstanding bunches, channel counts, bandwidth readiness, seconds since the last packet was received or sent (stalls), dormant actors per connection, replicated object counts per driver, client rate limits, effective driver settings |
| Network payload | Packet counts/sizes/statuses, throughput bins, named actor/property/RPC trace scopes, inclusive/exclusive content bits, and activity near hitches |
| Subsystem gauges | Process CPU, render/RHI texture and buffer memory, VRAM, texture/mesh streaming pool size and over-budget bytes, process memory, async-loading and streaming counts, PSO precache requests, editor shader and asset compile queues; bounded physics, animation, AI, and audio workload counts |
| Instrumented gameplay/transports | Shared occurrence stages, application payload bytes, operation duration/retries/result, explicit clock observations, and custom metrics with optional real object/class attribution |
| Capture quality | Actual channel/verbosity coverage, collector catalog/overhead, sample/extraction limits, missing evidence, launch requirements, and baseline compatibility |

Connection sampling defaults to once per second and is independent of generic runtime counters. First samples establish baselines; reset/wrapped counters invalidate that interval. Sampling limits bound worlds, drivers, connections, and channels. Higher trace verbosity and heavy inventories can affect the observed workload.

`process_cpu_percent` measures the process across all logical cores. `process_cpu_one_core_percent` uses one core as the reference and can exceed 100%. The analyzer corrects reversed pairs from older captures in memory when their ratio identifies the core count. It leaves the recorded files intact.

## Network interpretation

- Directions are relative to the recorded process. Keep world, driver, connection, and game-instance identities separate.
- Runtime bandwidth is derived from connection lifetime-counter deltas. Trace throughput is a separate measurement; do not sum the two.
- UE 5.8 trace `Delivered` means a packet event was recorded; outgoing status is not proof of remote acknowledgement. Incoming sequence gaps can appear as zero-byte dropped placeholders at the next received packet's time.
- Trace packet timestamps do not measure RTT. Runtime RTT comes from native connection statistics when valid. No observation is unavailable, rather than a fabricated zero.
- QueuedBits is bandwidth-budget debt, not a count of queued payload bits. Reliable outstanding bunches are a separate measure of pressure.
- Outgoing sampled loss uses ACK/NAK-notified packets in the interval, excluding packets still in flight. It describes notifications resolved locally during that interval, rather than a cohort of packets sent during it.
- Content costs are named nested scopes. Exclusive bits avoid counting children twice; inclusive bits help drill down. A name alone does not prove that a scope is an RPC or a property.
- Native network evidence measures gameplay NetDriver traffic. EOS RTC/voice, lobby and authentication operations, HTTP/PlayFab requests, platform SDK traffic, relay encapsulation, and OS/NIC traffic need their own instrumentation or packet/transport diagnostics. `ReportTransportOperation` records measured integration payloads, duration, retries, and outcomes; wire bytes remain unknown unless explicitly measured.
- Native trace evidence covers recording time. A bounded recent history of explicit telemetry API events can also accompany the capture; it does not recover earlier native trace events. To attribute connection setup and initial replication, start before joining/spawning. Lost or unrecorded history cannot be reconstructed.
- Sampling can miss connections that open and close between ticks. Legacy reliable-bunch counts do not describe every Iris reliability queue. Detailed packet exports are bounded examples; consult truncation warnings before extrapolating them.

## Inspect a report

Open **Extended Framework → PerfSentinel → Open Last Report**. Select a session by its folder name. Refresh keeps that session selected. The report tab runs bounded queries on a worker using the configured Python executable. The editor build stages the six Python scripts together. Keep them together when copying the plugin. Older reports can still display a bounded findings summary. Use **Analyze trace…** to rebuild the index.

Select a budget measurement to see its source and time window. Follow **Evidence** to the source records. Use **Slowest frames first** or select **Inspect hitch and thread costs** on a slow `game_frames` row. **hitch_details** shows retained per-thread self time and marks missing or truncated windows. Expand a slow frame or open its scopes. **Dashboard** returns to the summary. **Previous** and **Next** retain the selected generation. Refresh after a new analysis replaces it.

| Investigation | Input and report view |
| --- | --- |
| Transition | Use the [bookmark sequence](#transition-bookmarks) with a distinct instance, attempt and transition prefix. Inspect `transition_phases` and clock-aligned `phase_memory`. |
| Streaming | Inspect `load_request_costs` and its packages. Work on different threads can overlap. Serialized bytes measure a different cost from storage reads. |
| Class counts | Record three level visits, each followed by a complete GC and a fresh class census. Set the snapshot interval shorter than the post-GC window. See `class_trends`. |
| Multiplayer | Select an occurrence in `telemetry_events` and open **Same occurrence across processes**. Only observations on the same session and process clock contribute to local durations. |
| Blueprint | Sort `timer_costs` by calls or self time. Use `ReportMetric` with a live owner on the game thread for `blueprint_owners`. Explicit project asset paths can be opened on demand. |
| Shader and PSO | Declare **Pipeline Cache State** before capture. Inspect `pipeline_activity` for shader queue samples, pipeline scopes and optional `ReportPipelineStateCreated` events. The setting labels the experiment and leaves the cache intact. |
| Packaging | Supply [cook manifests](Docs/CookManifest.md) through **Cook Manifest** and **Baseline Cook Manifest** in project settings or `--cook-manifest` and `--baseline-cook-manifest`. Inspect `cook_packages` and `cook_chunks`. |
| World Partition | Call `ReportWorldPartitionCell` with a fresh visit GUID, route, stable cell ID and successive Requested, Loaded, Activated and Removed phases. Compare routes in `world_cells`. Ordinary level events remain in `runtime_engine_events`. |

Use `share_summary.json` for an allowlisted numeric and boolean summary. Review it before sharing. Keep raw traces, screenshots, logs and full local reports private.

## Budgets and comparison

Use the same scenario name for comparable captures. The editor reads it from the completed session or the adjacent `.metadata.json` file when reopening a trace. Keep each scenario name short and unique after filename normalization. The editor skips comparison and baseline updates for missing or unusable scenario names, including names with no ASCII letters or digits, keys starting with a dash, keys over 200 characters and metadata over 1 MiB. A missing required baseline fails CI. For direct Python runs, pass the same explicit `--baseline-key` and `--baseline-dir` to both runs. Only an explicit key can supply a missing scenario.

CI (`--ci`) preserves the reference even when every gate passes and `--update-baseline` is also set. To promote a reference, run a separate approved analysis outside CI. An incompatible capture cannot replace an existing baseline. For example, `Harbor Entry` and `Harbor_Entry` share a filename but describe different scenarios. Check `regression.baseline_updated` when requesting an update. Choose a fresh key or directory for a new capture context.

The report tab distinguishes advisory checks from CI. A zero reference P99 has no relative change. The absolute change remains available and CI fails the percentage check. `agent_overview.json` includes `regression`, `budgets` and `ci`. Use `ci.advisory_all_passed` when `ci.enabled` is false.

Run `python -m unittest discover -s tests` from `Scripts` for offline analyzer checks. Run `Automation RunTests PerfSentinel.Analysis` in the editor for scenario selection and budget formatting.

Compare dashboard values, units, limits and sources with the CLI report. A failed CI check returns 10. Keep the report for diagnosis. On UE 5.8, verify object snapshots and stack samples with both populated and unavailable providers. Check the dashboard on a build without ToolsetRegistry.

[PlanTrial results](../Tests/PluginPlans/Verification.md#perfsentinel) include a packaged UE 5.8.4 D3D12 capture that wrote a passing scenario result but exited with 777003. Keep this case open until the process exits cleanly and analysis passes. The same package passed twice on D3D11. The [explicit `--dx11` option](../Tests/PluginPlans/README.md#win64-development-paketinde-liman-kaydı) applies to one capture.

Networking budgets default to zero (disabled). Establish representative measurements, then set outgoing/incoming KiB/s, RTT, loss, reliable-backlog, and regression limits in settings. Enabled limits with missing measurements are reported as unevaluable and must not pass CI as healthy zeros. Compare the same map, role, capture profile, hardware, player count, and scenario.

The reports retain native evidence and structured tables for follow-up in Unreal Insights or SQLite. Schema v4 metric records declare unit, aggregation, time window, scope, source, and measurement status. Unknown values are `null`; measured zero requires an observation. Findings cite stable evidence IDs and declared diagnostic rules, with measured/attributed/correlated/hypothesis evidence levels. Network CSVs contain bounded exported detail; consult coverage and truncation fields before extrapolating rankings or samples. Empty captures and absent providers are visible.

## Practical workflow improvements

- Keep a small named scenario set: idle baseline, level transition, AI wave, interaction/revive, and worst multiplayer case.
- Capture server and client with the same scenario name and shared gameplay markers; record player counts and latency/loss conditions externally.
- Compare a normal capture with collector-heavy settings disabled to measure observer cost.
- Use MemoryLeak for a long lifetime investigation and short detailed network captures for costly RPC/property drill-downs.
- Analyze packaged traces on a development machine with Python and the matching editor/TraceServices installation. Packaged recording does not require the analyzer to run on the player's machine.
- When native extraction succeeds, the analyzer skips the Unreal Insights CSV export (it re-analysed the whole trace for timer totals the native evidence already has, windowed and per thread) unless spike windows need their per-spike timing CSVs. This halves analysis time and keeps long captures under the runner's timeout.
- Metric records are stored only in `evidence.sqlite` (`metric_records`); `findings.json` keeps a count. Every capped export in the native evidence lists rows seen, rows kept and whether it was truncated (`export_limits`, `hitch_windows`).
- Keep a baseline from a known good build and review coverage before trusting a regression result.
