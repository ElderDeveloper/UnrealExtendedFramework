# Stress testing Unreal Extended SQL

This local Win64 test covers the SQL worker, the resident data on the game thread and the protocol 2 stream. The [host](Host/README.md) uses generated data and a disposable user directory. It does not open a consumer's saved game.

## Attack tests

`UnrealExtendedSQL.Stress.*` attacks the plugin with random histories against an independent model, with injected faults and with hostile input. The files `Tools/test_esql_stress_*.py` do the same for the authoring tools. Both run with the ordinary suites, so the [release gate](Release.md) contains them. The sections after this one measure time.

| Test groups | What they attack |
| --- | --- |
| `Queue`, `Cache` | The SQL worker, write groups, the statement pool and cached results |
| `Feed`, `Resident`, `Watch` | The change journal, resident rows, watchers and live queries |
| `Events`, `Frames`, `Jobs`, `Mapping`, `Settings`, `Assets`, `Nodes` | The gameplay helpers during a full queue, a suspend, edits from elsewhere and lost owners |
| `HostStream`, `Guest`, `Commands`, `Transfers` | Replication, remote commands and attachments with loss, delay, map changes and forged calls |
| `Slots`, `Checkpoints`, `Crash`, `Closed`, `Suspend`, `Storage` | Save files after a stop at every file call, a power cut, a full disk or damage, and while another program holds them |
| `Upgrade`, `Players`, `Packs`, `Ledger`, `Switch`, `Hostile` | Release chains, moved players, packs, receipts, slot switches and files from strangers |
| `Bindings`, `Cook`, `PIE`, `Pickers`, `Usage`, `Workbench`, `Tools` | Blueprint nodes and the editor tools |

The seeds are fixed, so a default run repeats exactly. Add `-ESQLSeed=7 -ESQLScale=10` to the editor's command line for another and longer history. The Python files read `ESQL_SEED` and `ESQL_SCALE`. A failure names its seed and step. Add `-stompmalloc` to stop at the first write to freed memory.

```powershell
& $Editor $Project -nullrhi -unattended -nop4 -NoSound -NoSplash -NoSteam -UDPMESSAGING_TRANSPORT_ENABLE=false "-ExecCmds=Automation RunTests UnrealExtendedSQL.Stress.Crash;Quit" "-TestExit=Automation Test Queue Empty" -ESQLSeed=7 -ESQLScale=10 "-abslog=$Work/Crash.log"
python -B ./Tests/StormProbe.py $Editor $Project "$Work/Storm"
```

`StormProbe.py` floods a host with broken calls over the real transport. `NetworkProbe.py` takes `--loss` and `--delay`.

- A fix needs a test that fails without it. Run it on the old code first.
- Count SQLite steps, allocations or requests instead of time. The PC is shared, and a clock fails healthy code.
- Build once with `-DisableAdaptiveUnity`. Outside of source control UnrealBuildTool otherwise compiles each file on its own and hides names that clash.

### Pass of 23 December 2026

190 new native tests and 32 new Python tests ran on the code before and after the fixes. On the earlier code 140 and 25 of them failed. All pass now, together with the 153 older tests. The other 57 guard promises that already held. The [results](Results/UE5.6.1-Win64-Attack.json) name each test with its first failure on the earlier code.

Every native test also passed under `-stompmalloc`. After the last fixes to file moves and guest checkpoints, the 65 tests of saves, checkpoints and the network ran under it again. Each editor then takes 10 to 15 GB, so start only a few at once. Two more seeds at three times the length and the storm and fault drivers passed as well. The network driver and the [release qualification](Release.md) with its three Shipping packages ran again after the network code became a module of this plugin.

`LoadProbe.py` compared both versions on a quiet PC, without extra readers, in 15 trials per version. Medians in µs:

| | 256 rows | 8,192 rows |
| --- | ---: | ---: |
| Sixteen commits with watchers, game thread | 464 → 260 | 1,651 → 1,045 |
| Host prepares a joining guest, worker | 71 → 87 | 2,479 → 3,182 |
| First load of a guest, worker | 448 → 504 | 7,410 → 8,263 |
| One changed row on a guest, worker | 127 → 125 | 2,330 → 2,367 |

The two slower rows happen once per join. They pay for an order of rows that says nothing about hidden ones, and for a journal that stays right when a foreign key action returns to its own table. This probe sends finished projections. A host that pins its tables now visits only what changed. For 64 guests with 8,192 rows each, one edit took 0.6 instead of 30.5 ms.

Measured or known, and not changed:

- Publishing costs the game thread 0.3 to 0.7 µs for each changed row, so 0.3 ms are enough for about 1,000 rows. One commit is one publication. Split a larger write.
- Commands wait while a save is written, 0.18 s for a world of 16.5 MB. Each guest checkpoint copies the whole world too.
- Opening a table of 100,000 rows in the editor takes about 0.5 s. There is no direct path from one saved row to a running game. Swap the catalog.
- About 210 running timed job queues fit into one save at the default step limit.
- `OpenDurableProfile` and `SwitchSQLSave` know no release number, so an older build can open a newer world in place. [Prepare or preview](../Persistence.md) the save first.
- A guest that counts its request numbers from one again gets the old answers. See [the authority](../Authority.md).
- The stream checksum covers the body of a packet. For the header the stream relies on Unreal's transport.
- Not tested: a real power failure, a second PC, consoles, network drives and the eight-hour run.

## Repeat the test

Use a fresh [prepared editor host](Host/README.md). Run these commands from the SQL plugin folder with the engine and project paths from the [release instructions](Release.md).

```powershell
python -B ./Tests/test_release.py
python -B ./Tests/StressProbe.py $Editor $Project "$Work/Stress" --repeat 5
python -B ./Tests/StressProbe.py $Editor $Project "$Work/Poll" --poll --repeat 5
python -B ./Tests/StressProbe.py $Editor $Project "$Work/Timed" --timed-poll --repeat 5
python -B ./Tests/StressProbe.py $Editor $Project "$Work/Frames" --frames --repeat 5
```

The default [runner](StressProbe.py) launches the [native workload](Host/Source/ESQLProbe/Private/ESQLStress.cpp) on Entry with NullRHI. It starts a separate process for each case and repeat. Without `--repeat` the default is two repeats per case. Each invocation has a 180-second timeout. Choose a fresh destination. Inspect each run's `Saved/ESQLStress/Results.json` for raw samples and the destination's `Results.json` for combined percentiles. The runner checks all counts and requires identical counters across repeats. The timing values are observations on the test PC.

## What runs

* The control has 256 row subscriptions and a 256-row replica. The full case has 1,024 row subscriptions and an 8,192-row replica. Both have 128 list subscriptions and one table subscription. Sixteen commits move every watched row to the next group and increment its value. The test checks row masks, revision, both sides of each list move, stable resident memory accounting and completion order.
* The guest uses the stream sender, receiver and actual SQLite replica in one process. After the baseline, 32 edits each change one amount. Every edit is preceded by an unchanged publish, which must send nothing. One additional packet is held while 128 edits target the same key. The guest accepts the held value and one merged successor. All 35 transactions must be confirmed. The test checks the held value separately and compares every SQL row and visibility mask against the expected projection at the other 34 cuts. A separate 36th transaction forces a replacement baseline on the same populated guest. Every amount changes. The full fixture checks 278,528 rows in the original workload and 8,192 more on replacement.
* `watch_game_thread` covers submission and calls to `Update()`, including observers. The standalone host waits for the worker pipe between calls. This wait and the worker’s SQL time fall outside the timed calls. Publication timings cover `Publish()`. For each of `initial`, `sparse` and `replacement`, `game_thread` adds final-fragment submission to all polls. `peak_pump` includes terminal publication. `worker` covers checksum, decode, validation, diff, SQLite and preparation of resident rows and observer indexes. `wall` includes the wait until confirmation. By default only the standalone headless probe waits on an event signalled by the worker. The test then runs the ordinary publication pump. Use `--poll` to reproduce 1 ms sleeps or `--timed-poll` for a Win64 high-resolution timer with the same requested interval. The timer mode fails explicitly if unsupported. The event wait is unavailable to gameplay and the rendered probe continues to tick without waiting. Intervals can overlap. `sparse_apply` mirrors `sparse_game_thread` for the 32 one-row edits and merged successor.
* The runner uses nearest-rank percentiles across all samples of a given size. It caps a 256-row update at 30,000 SQLite instructions and a 1,024-row update at 120,000. The diagnostic connection allows up to two million so failures can report actual work. The native `IndexedJournal` test also runs the 256-row statement with the unmodified default command limit.

## Event-driven host and rendered replacement on UE 5.6.1 · 23 December 2026

The [event and frame measurements](Results/UE5.6.1-Win64-Event.json) include source fingerprints, trial order, scans per reader and replacement tick traces. Keep the native stress driver identical across builds. Use two freshly prepared hosts and new output folders. Repeat the event and rendered commands above for the five fresh processes per case without extra readers.

```powershell
python -B ./Tests/LoadProbe.py $Editor $BeforeProject $AfterProject "$Work/Loaded" --cycles 10 --pairs 4 --workers 4
python -B ./Tests/LoadProbe.py $Editor $BeforeProject $AfterProject "$Work/Heavy" --full-only --cycles 10 --pairs 4 --workers 8
```

Each process runs ten trials. Launch order alternates AB and BA. Four readers give 40 trials per build per mode. Eight readers give 40 per build for the headless replacement. All percentiles use nearest rank including cold starts. Each reader repeatedly sums its own 4,096-row SQLite table. The PC was shared. Another Unreal compile overlapped some of the first-pass trials. A spot check showed 98% CPU utilization during the final 256-row run.

The first pass copied only active storage values, moved readiness ahead of pin release, reused unchanged integer bindings and decoded directly into new slots. At 256 rows with four readers, the host median fell from 162.0 to 147.8 µs. Rendered replacement p95 rose from 26.98 to 36.87 ms. The archive retains all 440 trials of that pass separately. The tables below compare the original baseline and the final build in a second set of 320 trials.

### Host readiness with 256 rows

| 256 rows · four readers | Median | 95th percentile | Slowest |
| --- | ---: | ---: | ---: |
| Pin to ready | 339.4 µs → 276.1 µs | 456.1 µs → 385.6 µs | 599.6 µs → 442.4 µs |
| Host worker | 280.8 µs → 230.7 µs | 348.6 µs → 342.1 µs | 449.2 µs → 387.8 µs |
| Game thread | 28.9 µs → 24.6 µs | 49.5 µs → 34.3 µs | 55.5 µs → 44.6 µs |

The probe measures from pinning the committed rows to readiness to send. Host projection copies the active storage class of each cell, checks the complete wire budget during encoding where no lookup is needed and signals the result before retiring its pin. The updated host had a lower median in 4 of four process pairs. Only the standalone headless harness waits for a worker event. The 1 ms timer and sleep are separate experiments below.

A separate 256-row check repeated four pairs with the same two builds and four readers after the integration and recovery runs finished. Another Unreal compile overlapped this check. Median readiness was nearly unchanged at 342.3 versus 342.5 µs. The 95th percentile fell from 572.3 to 455.4 µs and the maximum fell from 1.965 to 1.532 ms. This check adds 40 samples per build and is reported separately.

### Rendered replacement with 8,192 rows

| 8,192 rows · four readers | Median | 95th percentile | Slowest |
| --- | ---: | ---: | ---: |
| First to last delivery tick | 5.823 ms → 5.937 ms | 7.021 ms → 6.535 ms | 8.312 ms → 8.723 ms |
| Last delivery tick to publication | 10.395 ms → 9.305 ms | 13.630 ms → 10.715 ms | 21.538 ms → 11.420 ms |
| Guest worker | 9.061 ms → 7.476 ms | 11.109 ms → 9.666 ms | 16.193 ms → 9.950 ms |
| Longest gap before publication | 3.547 ms → 3.364 ms | 5.859 ms → 4.418 ms | 6.344 ms → 5.182 ms |
| Busiest game-thread tick | 0.031 ms → 0.029 ms | 0.054 ms → 0.050 ms | 0.194 ms → 0.054 ms |
| First fragment to confirmation | 16.458 ms → 14.713 ms | 21.567 ms → 17.166 ms | 27.253 ms → 18.196 ms |

With four SQLite readers, rendered 8,192-row replacement p95 fell from 21.57 to 17.17 ms. The slowest replacement fell from 27.25 to 18.20 ms. All four process pairs improved at the median. Four of 40 baseline trials exceeded 20 ms and none did after the change. Eight updated trials still exceeded 16.67 ms, down from 19. The busiest individual game-thread tick fell from 194.2 to 53.9 µs. A replacement can take several ticks to finish.

Each replacement delivers 72 fragments on three ticks. The last delivery tick submits the work. Publication occurs on a later tick. The worker checks the digest, decodes full rows into their final slots, compares trailing values first and applies the transaction. An identical integer or mask can retain its SQLite binding in the next equal-width chunk. A change of storage class always binds again. For an unobserved replacement of a single generated table, the guest can compare the incoming rows with the last published stream in order. This requires at least 2,048 rows, an exact session and revision match, identical typed keys at every position and a change to every row. Any retained row or key mismatch falls back to the indexed comparison. Late subscribers still receive their changes from the pinned resident views. Tests cover stale revisions, a late observer, changed visibility, malformed rows, rollback and retry.

For each guest phase, `delivery` sums the first `ticks - polls - 1` start-to-start gaps. `through_publication` is the remaining elapsed time from the start of the final delivery tick. `max_gap_to_publication` excludes the final gap to the verification tick. The older `max_frame_gap` includes that gap. The worker overlaps these intervals. Never add its time to the frame gaps. The rendered clock starts at the first fragment. The headless guest clock starts at the last fragment. Both stop when confirmation is ready.

| 8,192-row replacement | Median | 95th percentile | Slowest | Over 20 ms |
| --- | ---: | ---: | ---: | ---: |
| 4 readers · before | 10.072 ms | 15.832 ms | 17.583 ms | 0 / 40 |
| 4 readers · after | 6.379 ms | 10.599 ms | 11.527 ms | 0 / 40 |
| 8 readers · before | 10.168 ms | 12.226 ms | 14.034 ms | 0 / 40 |
| 8 readers · after | 9.414 ms | 11.541 ms | 13.748 ms | 0 / 40 |

With eight readers, p95 went from 12.23 to 11.54 ms and the maximum went from 14.03 to 13.75 ms.

| Rows and operation | Median | 95th percentile | Slowest |
| --- | ---: | ---: | ---: |
| 256 · Host | 0.339 ms → 0.276 ms | 0.456 ms → 0.386 ms | 0.600 ms → 0.442 ms |
| 256 · Replacement | 0.798 ms → 0.776 ms | 0.943 ms → 0.946 ms | 0.975 ms → 1.245 ms |
| 8,192 · Host | 4.311 ms → 3.887 ms | 7.091 ms → 5.920 ms | 8.026 ms → 6.864 ms |
| 8,192 · Replacement | 10.072 ms → 6.379 ms | 15.832 ms → 10.599 ms | 17.583 ms → 11.527 ms |
| 8,192 · Rendered host | 5.933 ms → 5.996 ms | 7.389 ms → 8.408 ms | 7.501 ms → 9.454 ms |
| 8,192 · Rendered replacement | 16.458 ms → 14.713 ms | 21.567 ms → 17.166 ms | 27.253 ms → 18.196 ms |

| Rows and operation | Worker median | Worker p95 | Game thread median | Game thread p95 |
| --- | ---: | ---: | ---: | ---: |
| 256 · Host | 0.281 ms → 0.231 ms | 0.349 ms → 0.342 ms | 0.029 ms → 0.025 ms | 0.050 ms → 0.034 ms |
| 256 · Replacement | 0.755 ms → 0.728 ms | 0.821 ms → 0.900 ms | 0.028 ms → 0.024 ms | 0.033 ms → 0.035 ms |
| 8,192 · Host | 4.237 ms → 3.829 ms | 6.993 ms → 5.819 ms | 0.041 ms → 0.032 ms | 0.055 ms → 0.054 ms |
| 8,192 · Replacement | 9.988 ms → 6.306 ms | 15.736 ms → 10.483 ms | 0.044 ms → 0.039 ms | 0.064 ms → 0.055 ms |
| 8,192 · Rendered host | 4.532 ms → 3.576 ms | 5.644 ms → 5.953 ms | 0.032 ms → 0.032 ms | 0.048 ms → 0.049 ms |
| 8,192 · Rendered replacement | 9.061 ms → 7.476 ms | 11.109 ms → 9.666 ms | 0.105 ms → 0.098 ms | 0.130 ms → 0.136 ms |

Some timings rose. Rendered host preparation p95 went from 7.39 to 8.41 ms. The slowest 256-row guest replacement went from 0.975 to 1.245 ms. Total game-thread work per rendered replacement rose from 0.130 to 0.136 ms at p95, even as the busiest single tick got shorter. These measurements describe one shared PC.

### Five fresh processes per case without extra readers

| 8,192 rows | Ticks | Busiest tick | Game thread total | Worker | Elapsed |
| --- | ---: | ---: | ---: | ---: | ---: |
| Host projection | 3 | 60.5 µs | 0.058 ms | 5.325 ms | 8.101 ms |
| Guest join | 4–7 | 114.2 µs | 0.154 ms | 13.992 ms | 27.856 ms |
| One-row delta | 2–3 | 35.4 µs | 0.043 ms | 3.674 ms | 6.465 ms |
| Full replacement | 5–6 | 53.3 µs | 0.113 ms | 8.170 ms | 18.969 ms |

Fresh rendered replacements took 18.97 ms at the median and up to 23.28 ms, versus 14.93 and 19.95 ms in the previous session. These five runs per session used no additional readers. They were taken at different times, without an alternating baseline.

| Headless median | 256 rows | 8,192 rows |
| --- | ---: | ---: |
| Host active on game thread | 0.018 ms | 0.037 ms |
| Host worker | 0.105 ms | 3.203 ms |
| Host ready to send | 0.157 ms | 3.276 ms |
| Replacement active on game thread | 0.021 ms | 0.049 ms |
| Replacement worker | 0.398 ms | 5.518 ms |
| Replacement to confirmation | 0.450 ms | 5.588 ms |
| Delta active on game thread | 0.009 ms | 0.041 ms |
| Delta worker | 0.130 ms | 2.756 ms |
| Delta to confirmation | 0.153 ms | 2.848 ms |
| Join active on game thread | 0.030 ms | 0.039 ms |
| Join worker | 0.543 ms | 9.138 ms |
| Join to confirmation | 0.622 ms | 9.199 ms |
| Game thread with watchers | 0.462 ms | 1.860 ms |
| Publish unchanged rows | 0.010 ms | 0.459 ms |
| Publish one edit | 0.031 ms | 1.147 ms |
| Publish to a blocked guest | 0.020 ms | 0.733 ms |

## Replacement spikes and 1 ms polling on UE 5.6.1 · 23 December 2026

Use the same [native driver](Host/Source/ESQLProbe/Private/ESQLStress.cpp) in both prepared hosts. The plugin baseline here is the integration snapshot in the [previous report](Results/UE5.6.1-Win64-Loaded.json). The [new report](Results/UE5.6.1-Win64-Spikes.json) includes source fingerprints, ordered timings, scan counts, packet and row checks, and the separate integration run.

```powershell
python -B ./Tests/LoadProbe.py $Editor $BeforeProject $AfterProject "$Work/Loaded" --cycles 10 --pairs 4 --workers 4
python -B ./Tests/LoadProbe.py $Editor $BeforeProject $AfterProject "$Work/Polling" --polling --cycles 10 --pairs 4 --workers 4
python -B ./Tests/LoadProbe.py $Editor $BeforeProject $AfterProject "$Work/Heavy" --full-only --cycles 10 --pairs 4 --workers 8
```

The [runner](LoadProbe.py) alternates builds AB, BA, AB, BA. Each process runs ten trials, including first use. Every SQLite reader must repeatedly sum its own 4,096-row table and complete scans during the test. Four readers and eight readers are separate experiments on a shared 16-logical-processor PC. The tables use nearest-rank percentiles across all 40 trials per build per mode. Each output folder has the unrounded reports for every trial.

### Replacement

| 8,192-row replacement | Median | 95th percentile | Slowest | Over 20 ms |
| --- | ---: | ---: | ---: | ---: |
| 4 readers · before | 8.660 ms | 15.703 ms | 19.099 ms | 0 / 40 |
| 4 readers · after | 7.415 ms | 12.079 ms | 12.111 ms | 0 / 40 |
| 8 readers · before | 15.073 ms | 17.064 ms | 19.008 ms | 0 / 40 |
| 8 readers · after | 10.787 ms | 13.440 ms | 13.904 ms | 0 / 40 |

The four-reader headless p95 fell from 15.70 to 12.08 ms. The earlier session’s 51.74 ms outlier did not recur in either four-reader headless sample. With eight readers, p95 went from 17.06 to 13.44 ms and the maximum went from 19.01 to 13.90 ms. The observed maxima are specific to the workload and machine. With four readers, rendered replacement p95 fell from 42.36 to 24.62 ms and the maximum from 73.21 to 36.28 ms. The worst single tick spent 62.6 µs on the game thread after the update, down from 153.0 µs.

| Rows and operation | Median | 95th percentile | Slowest |
| --- | ---: | ---: | ---: |
| 256 · Host | 0.145 ms → 0.156 ms | 0.181 ms → 0.212 ms | 0.193 ms → 0.276 ms |
| 256 · Replacement | 0.445 ms → 0.438 ms | 0.481 ms → 0.726 ms | 0.515 ms → 0.806 ms |
| 8,192 · Host | 4.737 ms → 3.778 ms | 7.883 ms → 6.076 ms | 7.985 ms → 9.082 ms |
| 8,192 · Replacement | 8.660 ms → 7.415 ms | 15.703 ms → 12.079 ms | 19.099 ms → 12.111 ms |
| 8,192 · Rendered host | 7.094 ms → 6.614 ms | 10.232 ms → 13.373 ms | 11.044 ms → 24.858 ms |
| 8,192 · Rendered replacement | 26.562 ms → 19.979 ms | 42.359 ms → 24.616 ms | 73.207 ms → 36.280 ms |

| Rows and operation | Worker median | Worker p95 | Game thread median | Game thread p95 |
| --- | ---: | ---: | ---: | ---: |
| 256 · Host | 0.102 ms → 0.107 ms | 0.136 ms → 0.153 ms | 0.014 ms → 0.014 ms | 0.020 ms → 0.026 ms |
| 256 · Replacement | 0.397 ms → 0.388 ms | 0.437 ms → 0.678 ms | 0.015 ms → 0.016 ms | 0.019 ms → 0.024 ms |
| 8,192 · Host | 4.677 ms → 3.699 ms | 7.755 ms → 5.987 ms | 0.040 ms → 0.033 ms | 0.053 ms → 0.050 ms |
| 8,192 · Replacement | 8.587 ms → 7.330 ms | 15.562 ms → 11.871 ms | 0.042 ms → 0.037 ms | 0.059 ms → 0.048 ms |
| 8,192 · Rendered host | 5.152 ms → 4.851 ms | 7.917 ms → 9.330 ms | 0.037 ms → 0.036 ms | 0.059 ms → 0.056 ms |
| 8,192 · Rendered replacement | 15.976 ms → 10.720 ms | 28.711 ms → 12.783 ms | 0.124 ms → 0.115 ms | 0.231 ms → 0.131 ms |

A ready host can send the first fragment. A finished guest has generated the application confirmation. Headless guest timings begin at the last fragment and the rendered probe starts at the first fragment. The latter processes at most one window per tick on Entry, offscreen at 1280 × 720. Network transit and gameplay are excluded. Worker time includes the SQL worker’s join with the optional resident preparation task. Both can overlap active game-thread work.

The decoder checks budgets while reading rows. It falls back to a complete uniqueness check on any identity mismatch. In-memory replicas transfer the private SQLite handle exclusively. The handle can omit per-connection mutexes. Never use it concurrently. At most one extra worker may prepare resident buckets for an unwatched, single-table matched rewrite of at least 2,048 rows with history disabled. It gets the immutable bindings and pinned rows. The SQL worker joins it even on failure. SQLite still enforces statements and changes, and publication still requires COMMIT.

### 256 rows with a 1 ms interval

| 256 rows | Wait median | Host worker | Host median | Host p95 | Host max | Replacement median | Replacement p95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Sleep · before | 1.621 ms | 0.212 ms | 1.657 ms | 2.035 ms | 2.085 ms | 1.731 ms | 2.345 ms |
| Sleep · after | 1.677 ms | 0.141 ms | 1.698 ms | 1.850 ms | 1.914 ms | 1.841 ms | 2.092 ms |
| Timer · before | 1.526 ms | 0.129 ms | 1.541 ms | 1.691 ms | 1.769 ms | 1.545 ms | 1.610 ms |
| Timer · after | 1.084 ms | 0.169 ms | 1.109 ms | 1.592 ms | 2.490 ms | 1.543 ms | 1.663 ms |

Each host waited once. The Win64 timer reduced the updated build’s median measured wait from 1.677 to 1.084 ms. The slowest timer sample spent 2.443 of 2.490 ms waiting. A high-resolution timer still depends on OS scheduling. The same-method legacy host median went from 1.657 to 1.698 ms. The event-driven host median went from 145.2 to 156.2 µs. Use these comparisons to separate worker changes from wake-up effects.

The timer comparison alternates which method runs first across builds and pairs. The probe records every wait in `poll_waits`. Validation checks phase totals against elapsed time and requires identical row and wire counters. Neither timer changes scheduling in the game. Both block only in the standalone harness and leave global timer resolution unchanged.

### Five fresh runs per case without injected readers

| Headless elapsed median | 256 · Event | 256 · Sleep | 256 · Timer | 8,192 · Event | 8,192 · Sleep | 8,192 · Timer |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Host ready to send | 0.163 ms | 1.771 ms | 1.353 ms | 4.840 ms | 5.184 ms | 4.279 ms |
| Replacement to confirmation | 0.398 ms | 1.870 ms | 1.588 ms | 6.600 ms | 12.063 ms | 7.777 ms |
| Delta to confirmation | 0.150 ms | 1.906 ms | 1.569 ms | 3.498 ms | 3.948 ms | 4.429 ms |
| Join to confirmation | 0.588 ms | 1.543 ms | 1.575 ms | 9.729 ms | 13.482 ms | 13.589 ms |

For 256 rows, the host median was 1.353 ms with the high-resolution timer, down from 1.771 ms with the legacy sleep. The previous session recorded 1.848 ms with the legacy sleep. The worst 256-row guest replacement rose from 1.951 to 2.694 ms in the timer runs.

| 8,192 rows | Ticks | Busiest tick | Game thread total | Worker | Elapsed |
| --- | ---: | ---: | ---: | ---: | ---: |
| Host projection | 2–3 | 47.9 µs | 0.042 ms | 3.048 ms | 5.606 ms |
| Guest join | 4–5 | 94.6 µs | 0.134 ms | 11.113 ms | 21.179 ms |
| One-row delta | 2 | 28.0 µs | 0.036 ms | 3.204 ms | 6.088 ms |
| Full replacement | 5–6 | 35.7 µs | 0.077 ms | 6.322 ms | 14.928 ms |

The paired measurements used fixed builds. A separate build including concurrent workspace changes passed 60 native tests and 61 Python checks per Python installation. In ten more trials per mode with four readers, the 256-row host median was 1.071 ms with the timer. The 8,192-row replacement medians were 7.55 ms headless and 18.50 ms rendered. The slowest replacements took 17.23 and 28.94 ms respectively.

## Worker latency under load on UE 5.6.1 · 23 December 2026

Use the [load runner](LoadProbe.py) with two separately prepared and built editor hosts. Both need the current [stress driver](Host/Source/ESQLProbe/Private/ESQLStress.cpp). For this comparison the baseline plugin source files matched the [previous report](Results/UE5.6.1-Win64-Completion.json). Each host has its own project directory. Use a new output directory.

```powershell
python -B ./Tests/LoadProbe.py $Editor $BeforeProject $AfterProject "$Work/Loaded" --cycles 10 --pairs 4 --workers 4
```

The runner alternates AB and BA within each mode. Each of the 24 processes starts ten fresh trials. Four independent SQLite connections each sum a private 4,096-row table repeatedly during that process. Each reader must complete scans. Every trial must pass the ordinary stress checks, including positive worker timings. The runner compares row, visibility and wire counters across builds. The results include every trial, including first-use costs. The [archive](Results/UE5.6.1-Win64-Loaded.json) retains the sequence of reader scan counts and individual host and replacement samples. The runner also writes all raw per-cycle records to its output directory.

The tables show before → after with 40 observations per build and mode. The standalone guest timing starts at the last fragment. The rendered timing starts at the first fragment, uses normal ticks and ends at confirmation. The host timer includes pinning, scheduling and collecting the ready stream. The rendering fixture runs offscreen at 1280 × 720 on Entry. No game-world traffic is included.

| Rows and operation | Median | 95th percentile | Slowest |
| --- | ---: | ---: | ---: |
| 256 · Host | 0.184 ms → 0.156 ms | 0.252 ms → 0.223 ms | 0.402 ms → 0.342 ms |
| 256 · Replacement | 0.545 ms → 0.454 ms | 0.876 ms → 0.769 ms | 0.924 ms → 0.882 ms |
| 8,192 · Host | 10.520 ms → 4.737 ms | 16.468 ms → 8.613 ms | 20.969 ms → 14.266 ms |
| 8,192 · Replacement | 21.076 ms → 8.462 ms | 39.196 ms → 16.865 ms | 62.819 ms → 51.735 ms |
| 8,192 · Rendered host | 7.378 ms → 6.607 ms | 12.667 ms → 9.316 ms | 18.229 ms → 10.403 ms |
| 8,192 · Rendered replacement | 25.653 ms → 23.065 ms | 36.028 ms → 32.544 ms | 43.987 ms → 43.087 ms |

| Rows and operation | Worker median | Worker p95 | Game thread median | Game thread p95 |
| --- | ---: | ---: | ---: | ---: |
| 256 · Host | 0.149 ms → 0.107 ms | 0.196 ms → 0.173 ms | 0.013 ms → 0.014 ms | 0.025 ms → 0.026 ms |
| 256 · Replacement | 0.497 ms → 0.404 ms | 0.847 ms → 0.731 ms | 0.015 ms → 0.015 ms | 0.021 ms → 0.022 ms |
| 8,192 · Host | 10.433 ms → 4.667 ms | 16.383 ms → 8.523 ms | 0.045 ms → 0.033 ms | 0.055 ms → 0.052 ms |
| 8,192 · Replacement | 21.001 ms → 8.363 ms | 39.102 ms → 16.784 ms | 0.053 ms → 0.038 ms | 0.068 ms → 0.064 ms |
| 8,192 · Rendered host | 6.438 ms → 4.791 ms | 10.162 ms → 8.476 ms | 0.033 ms → 0.030 ms | 0.042 ms → 0.046 ms |
| 8,192 · Rendered replacement | 18.306 ms → 15.272 ms | 24.903 ms → 21.486 ms | 0.110 ms → 0.104 ms | 0.124 ms → 0.131 ms |

The 256-row host and both 8,192-row replacement cases had lower medians in all four process pairs. Headless replacement p95 minus median fell from 18.12 to 8.40 ms. One of the 40 updated replacements exceeded 20 ms, compared with 21 previously. That outlier spent 50.44 of 51.74 ms on the worker. Rendered replacement p95 fell by 3.48 ms. The slowest rendered sample remained above 43 ms and the busiest single game-thread tick increased from 49.0 to 59.1 µs. These samples describe one shared PC. They cannot establish a frame budget for gameplay.

The host resolves ordinary policy columns when it compiles a rule. Different column order triggers a new lookup. The worker reads and writes the existing protocol 2 representation through bounded spans. A single-table, same-key rewrite can build resident buckets directly when no subscriber needs before and after values. Observers arriving during that rewrite trigger a worker comparison before publication. The paired measurements used fixed builds. A separate integration build with optional history passed all 50 native tests, including a 457-row rewrite with one retained row and history enabled during a later replacement. With history off, ten additional loaded trials per mode measured medians of 157.5 µs for the 256-row host, 7.59 ms for the headless 8,192-row replacement and 15.88 ms for the rendered replacement.

### Five fresh runs without injected load

| 8,192 rows | Ticks | Busiest tick | Game thread total | Worker | Elapsed |
| --- | ---: | ---: | ---: | ---: | ---: |
| Host projection | 3 | 50.6 µs | 0.043 ms | 4.179 ms | 5.684 ms |
| Guest join | 3–8 | 73.9 µs | 0.123 ms | 11.557 ms | 26.753 ms |
| One-row delta | 3 | 29.3 µs | 0.046 ms | 4.456 ms | 6.505 ms |
| Full replacement | 7–8 | 72.6 µs | 0.095 ms | 11.668 ms | 17.044 ms |

| Headless elapsed median | 256 · Event | 256 · 1 ms poll | 8,192 · Event | 8,192 · 1 ms poll |
| --- | ---: | ---: | ---: | ---: |
| Host ready to send | 0.159 ms | 1.848 ms | 3.987 ms | 5.436 ms |
| Replacement to confirmation | 0.423 ms | 1.872 ms | 7.145 ms | 8.883 ms |
| Delta to confirmation | 0.146 ms | 1.896 ms | 2.612 ms | 3.431 ms |
| Join to confirmation | 0.641 ms | 1.416 ms | 11.447 ms | 11.492 ms |

The 1 ms poll is a separate diagnostic. At 256 rows, the host took 1.848 ms with polling versus 1.531 ms in the previous session. The normal channel and rendered probe keep ticking. The [archive](Results/UE5.6.1-Win64-Loaded.json) includes active timings for ordinary deltas, watcher updates, initial joins, host work and all five frame traces, plus the 64-guest test, four loopback cases and short recovery run.

## Completion timing on UE 5.6.1 · 23 December 2026

The [measurement archive](Results/UE5.6.1-Win64-Completion.json) records all five fresh processes per size, version and timing mode. Direct stream tests require worker time for every preparation and guest apply. The rendered fixture and gameplay tick normally. The headless probe alone waits on worker notifications. The optional fixed polling mode includes each 1 ms sleep.

### Rendered Entry map

| 8,192 rows | Ticks | Busiest tick | Game thread total | Worker | Elapsed before | Elapsed now |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Host projection | 3–5 | 60.6 µs | 0.044 ms | 6.50 ms | 9.36 ms | 7.95 ms |
| Guest join | 4–7 | 115.6 µs | 0.177 ms | 17.87 ms | 28.20 ms | 26.51 ms |
| One-row delta | 2–3 | 34.0 µs | 0.043 ms | 4.34 ms | 5.76 ms | 4.46 ms |
| Full replacement | 7–9 | 66.5 µs | 0.116 ms | 18.80 ms | 36.28 ms | 25.70 ms |

The 8,192-row replacement median fell from 36.28 to 25.70 ms. The busiest tick is the maximum active game-thread time across the updated runs. All other durations are medians. The host timed pinning through the first available packet. The guest timed the first fragment through confirmation generation. Offscreen D3D12 ran at 1280 × 720 with ten warm-up ticks before each phase. The host and guest ran separately. These intervals exclude gameplay, network delays, host confirmation processing and row verification.

### Paired diagnostic

| Back-to-back trials | General path | Optimized | Time saved | Faster pairs |
| --- | ---: | ---: | ---: | ---: |
| 256 headless · host | 0.248 ms | 0.250 ms | -0.8% | 10 / 24 |
| 256 headless · replacement | 0.714 ms | 0.543 ms | 23.9% | 23 / 24 |
| 8,192 headless · host | 6.981 ms | 6.600 ms | 5.5% | 14 / 24 |
| 8,192 headless · replacement | 16.167 ms | 12.698 ms | 21.4% | 22 / 24 |
| 8,192 rendered · host | 6.58 ms | 6.34 ms | 3.6% | 16 / 24 |
| 8,192 rendered · replacement | 29.49 ms | 26.73 ms | 9.3% | 16 / 24 |

The PC load varied between processes, so a supplemental build compared both paths back to back in the same UE process. Each pair reversed the order used by the previous pair. The general path repeated table lookups, indexed baseline keys on both sides, retained the original insert batch lengths and read back the entire populated table. The optimized path reused verified identity checks and matched the previous keys to the new SQLite bindings where the schema allowed it. Both paths used the same data, publication steps and safety checks. The headless fixture ran 36 guest transactions and one host phase per sample, and the rendered fixture ran the usual three guest phases and a separate host projection. Each cell shows a median for 24 samples. The last column counts pairs where the optimized path finished faster. The 256-row replacement finished faster in 23 of 24 pairs. The 256-row host median was effectively flat, up 0.002 ms. The 8,192-row replacement finished faster in 22 headless and 16 rendered pairs. These are separate from the five-process comparisons.

### Independent runs with worker notifications

| Median time | 256 before | 256 after | 8,192 before | 8,192 after |
| --- | ---: | ---: | ---: | ---: |
| Host projection on game thread | 0.023 ms | 0.032 ms | 0.046 ms | 0.055 ms |
| Host projection on worker | 0.170 ms | 0.271 ms | 8.338 ms | 7.380 ms |
| Host ready to send | 0.234 ms | 0.345 ms | 8.428 ms | 7.471 ms |
| Replacement on game thread | 0.016 ms | 0.029 ms | 0.040 ms | 0.046 ms |
| Replacement on worker | 0.693 ms | 0.694 ms | 16.883 ms | 18.184 ms |
| Replacement to confirmation | 0.722 ms | 0.752 ms | 16.961 ms | 18.264 ms |
| Delta on game thread | 0.012 ms | 0.017 ms | 0.048 ms | 0.047 ms |
| Delta on worker | 0.161 ms | 0.187 ms | 3.985 ms | 3.383 ms |
| Delta to confirmation | 0.190 ms | 0.237 ms | 4.106 ms | 3.470 ms |
| Join on game thread | 0.026 ms | 0.038 ms | 0.050 ms | 0.050 ms |
| Join on worker | 0.743 ms | 0.724 ms | 18.488 ms | 12.587 ms |
| Join to confirmation | 0.816 ms | 0.777 ms | 18.571 ms | 12.652 ms |
| Game thread with watchers | 0.557 ms | 0.797 ms | 2.393 ms | 2.435 ms |
| Publish unchanged rows | 0.011 ms | 0.015 ms | 0.583 ms | 0.629 ms |
| Publish one edit | 0.034 ms | 0.039 ms | 1.435 ms | 1.341 ms |
| Publish to a blocked guest | 0.022 ms | 0.028 ms | 0.813 ms | 1.238 ms |

The 256-row headless host and replacement times increased in these five independent runs. At 8,192 rows the headless replacement ranged up to 50.10 ms. Every sample is included. Keep worker time and active game-thread time separate. The last three rows measure a direct synchronous sender independently of host projection.

### Independent runs with the original 1 ms polling interval

| Fixed 1 ms polling | 256 before | 256 after | 8,192 before | 8,192 after |
| --- | ---: | ---: | ---: | ---: |
| Host ready to send | 1.685 ms | 1.531 ms | 7.482 ms | 10.638 ms |
| Join to confirmation | 1.410 ms | 1.403 ms | 13.369 ms | 19.232 ms |
| Delta to confirmation | 1.823 ms | 1.822 ms | 3.773 ms | 5.642 ms |
| Replacement to confirmation | 1.726 ms | 1.797 ms | 15.645 ms | 19.551 ms |

At 256 rows both updated elapsed times beat the earlier 1.825 ms host and 1.869 ms replacement results. Against the fresh baseline the host was 0.154 ms faster and replacement was 0.071 ms slower. Sub-millisecond jobs can be dominated by OS timer variation. Use matched timing modes for comparisons. The live channel can poll once more before the current frame's network flush. Only the loopback tests exercise that retry. The archive includes counts of successful early sends and publications.

## Host and guest worker latency on UE 5.6.1 · 23 December 2026

The [measurement archive](Results/UE5.6.1-Win64-WorkerLatency.json) includes fresh before and after measurements from the same Windows PC. Each version ran five times per case with the same fixture. Both versions use asynchronous host and guest paths. Each process must report positive worker time, which the runtime records only when the job runs off the game thread.

### Rendered Entry map

| 8,192 rows | Ticks | Busiest tick | Game thread total | Worker | Elapsed before | Elapsed now |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Host projection | 3–4 | 79.5 µs | 0.048 ms | 5.96 ms | 18.62 ms | 6.93 ms |
| Guest join | 4–8 | 77.1 µs | 0.139 ms | 17.21 ms | 32.37 ms | 28.22 ms |
| One-row delta | 2–3 | 23.8 µs | 0.034 ms | 4.04 ms | 11.14 ms | 5.78 ms |
| Full replacement | 8–12 | 71.9 µs | 0.118 ms | 20.54 ms | 46.53 ms | 32.44 ms |

The median time from pinning 8,192 rows until the baseline was ready dropped 62.8%. Median time from the first replacement fragment to confirmation dropped 30.3%. The busiest tick is the maximum active time across samples. Host and replacement peaks increased from 53.8 and 64.6 µs respectively. Game thread totals, worker times and elapsed times are medians. The longest guest frame interval including other engine work was 11.40 ms. Entry ran offscreen at 1280 × 720 with D3D12. The host phase ran separately after the guest phases. Each phase warmed up for ten ticks. Measurements exclude gameplay, network transit, processing the last confirmation and row verification.

### Headless Entry map

| Median time | 256 before | 256 after | 8,192 before | 8,192 after |
| --- | ---: | ---: | ---: | ---: |
| Host projection on game thread | 0.020 ms | 0.020 ms | 0.049 ms | 0.037 ms |
| Host projection on worker | 0.377 ms | 0.142 ms | 14.528 ms | 6.108 ms |
| Host ready to send | 1.636 ms | 1.825 ms | 16.041 ms | 7.602 ms |
| Replacement on game thread | 0.032 ms | 0.023 ms | 0.079 ms | 0.060 ms |
| Replacement on worker | 0.882 ms | 0.659 ms | 20.904 ms | 14.920 ms |
| Replacement to confirmation | 1.813 ms | 1.869 ms | 21.849 ms | 16.039 ms |
| Delta on game thread | 0.019 ms | 0.020 ms | 0.045 ms | 0.048 ms |
| Delta on worker | 0.200 ms | 0.176 ms | 4.151 ms | 3.097 ms |
| Delta to confirmation | 1.906 ms | 1.909 ms | 5.523 ms | 3.962 ms |
| Join on game thread | 0.031 ms | 0.028 ms | 0.059 ms | 0.057 ms |
| Join on worker | 0.810 ms | 0.705 ms | 17.426 ms | 13.393 ms |
| Join to confirmation | 1.738 ms | 1.756 ms | 17.855 ms | 13.970 ms |
| Game thread with watchers | 0.504 ms | 0.460 ms | 1.697 ms | 1.883 ms |
| Publish unchanged rows | 0.012 ms | 0.012 ms | 0.421 ms | 0.461 ms |
| Publish one edit | 0.035 ms | 0.034 ms | 1.107 ms | 1.214 ms |
| Publish to a blocked guest | 0.019 ms | 0.020 ms | 0.664 ms | 0.684 ms |

The headless host measures pinning, scheduling and polling until the first packet is ready. The guest measures from the last fragment to confirmation. Both include 1 ms polling sleeps. The 256-row control showed lower worker time but slightly longer elapsed time for both operations. The watcher test and direct sender timings in the last four rows also rose at full size. Machine load varied. All repetitions are included.

The host resolves column positions and simple audience masks once per table, checks private column types and transfers the result directly into the sender. The guest uses the decoder’s uniqueness check and matches rows against the pinned key index. Manual replica submissions check duplicates independently. The 8,192-row projection withheld 4,096 balances in every run. All 64 simulated guests also completed both a join and an update using workers on both sides.

## Host projection and full replacements on UE 5.6.1 · 22 December 2026

The [Win64 results and per-tick samples](Results/UE5.6.1-Win64-HostProjection.json) include five rendered processes per version. The full guest replacement fell from a median 143.97 ms to 50.53 ms. The observed range was 128.22–244.33 ms before and 43.00–55.09 ms afterward. Other machine activity was uncontrolled. The [prior session](Results/UE5.6.1-Win64-AsyncUpdates.json) measured 91.68 ms before the change.

| 8,192 rows | Ticks | Busiest tick | Game thread total | Worker | Elapsed before | Elapsed now |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Host projection | 10–11 | 50.4 µs | 0.056 ms | 26.25 ms | — | 27.70 ms |
| Guest join | 5–6 | 219.8 µs | 0.189 ms | 22.24 ms | 42.46 ms | 36.28 ms |
| One-row delta | 2–5 | 34.5 µs | 0.046 ms | 9.58 ms | 13.55 ms | 10.40 ms |
| Full replacement | 11–17 | 38.1 µs | 0.125 ms | 38.40 ms | 143.97 ms | 50.53 ms |

The busiest tick is a maximum. The totals and elapsed times are medians. The host phase runs separately after the three guest phases in the new fixture. Each phase warms up for ten ticks. The host clock starts before pinning the published rows and ends when a poll returns an encoded baseline. The guest clock starts at the first fragment and ends at confirmation generation. Across the five new 1280 × 720 D3D12 Entry runs the longest guest tick interval was 11.45 ms including other engine work. Real network latency, gameplay, row checks and host processing of the final confirmation are outside this timing.

### Headless medians

| Median time | 256 before | 256 after | 8,192 before | 8,192 after |
| --- | ---: | ---: | ---: | ---: |
| Host projection on game thread | 0.420 ms | 0.019 ms | 16.164 ms | 0.092 ms |
| Host projection on worker | — | 0.397 ms | — | 15.735 ms |
| Host ready to send | 0.420 ms | 1.572 ms | 16.164 ms | 17.506 ms |
| Replacement on game thread | 0.043 ms | 0.018 ms | 0.196 ms | 0.073 ms |
| Replacement on worker | 2.332 ms | 0.841 ms | 109.031 ms | 23.599 ms |
| Replacement to confirmation | 3.797 ms | 1.719 ms | 110.998 ms | 25.329 ms |
| Delta on game thread | 0.029 ms | 0.019 ms | 0.078 ms | 0.054 ms |
| Delta on worker | 0.283 ms | 0.219 ms | 9.000 ms | 4.989 ms |
| Delta to confirmation | 1.847 ms | 1.899 ms | 10.003 ms | 5.851 ms |
| Join on game thread | 0.051 ms | 0.028 ms | 0.145 ms | 0.068 ms |
| Join on worker | 0.854 ms | 0.815 ms | 37.723 ms | 19.721 ms |
| Join to confirmation | 1.321 ms | 1.308 ms | 39.800 ms | 21.085 ms |
| Game thread with watchers | 0.777 ms | 0.510 ms | 3.956 ms | 1.985 ms |
| Publish unchanged rows | 0.021 ms | 0.013 ms | 0.845 ms | 0.519 ms |
| Publish one edit | 0.048 ms | 0.037 ms | 2.333 ms | 1.325 ms |
| Publish to a blocked guest | 0.037 ms | 0.020 ms | 1.321 ms | 0.751 ms |

The host workload seeds an authority session with 256 or 8,192 wallets. In each of five processes per size, a synchronous reference copies the rows, projects a viewer and encodes the baseline first. The asynchronous case then pins that revision, submits it and polls for the encoded result. The receiver checks every key, site, amount and mask including the 4,096 hidden balances in the full case. The earlier rendered host has no equivalent measurement.

Guest and low-level sender comparisons use three pre-change runs and five updated runs per size. The last three rows measure the direct synchronous sender. Polls in the headless test sleep for 1 ms between checks. Wall time includes those sleeps. A dense table replacement with at least 256 prior rows compares stored values with pinned preimages inside the savepoint. The 64-guest test requires worker execution for each host projection and guest apply, on joins and subsequent updates.

## Earlier asynchronous updates on UE 5.6.1 · 22 December 2026

The [Win64 results](Results/UE5.6.1-Win64-AsyncUpdates.json) include five rendered runs on Entry. Each run checks all 8,192 rows on the same guest after the join, a one-row change and a full replacement. The receiver keeps the previous view until publication. The slowest guest tick for either populated update used 0.032 ms. A full replacement took a median 91.68 ms from the first fragment until the receiver produced its applied confirmation.

| 8,192-row replica | Fragments | Ticks | Busiest tick | Game thread total | Worker | To confirmation |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Initial join | 63 | 5–10 | 0.094 ms | 0.127 ms | 21.39 ms | 36.24 ms |
| One-row delta | 1 | 2–5 | 0.023 ms | 0.033 ms | 6.80 ms | 8.61 ms |
| Full replacement | 72 | 21–34 | 0.032 ms | 0.146 ms | 84.10 ms | 91.68 ms |

The busiest tick is the maximum across runs. Other timings are medians. In `--frames` mode the D3D12 host requests 1280 × 720 offscreen. Each phase has ten warm-up ticks, one sender window of up to 32 fragments per tick, then one poll per tick without sleeping. Guest time includes fragment receipts. Sender setup, processing the final confirmation and row verification fall outside guest timing. Frame intervals include other engine work and extend to the tick after publication. The longest was 11.00 ms. The in-process fixture excludes real network delay and project-specific gameplay.

### Headless comparison

| Median time | 256 before | 256 after | 8,192 before | 8,192 after |
| --- | ---: | ---: | ---: | ---: |
| Delta on game thread | 0.119 ms | 0.020 ms | 2.051 ms | 0.046 ms |
| Delta on worker | — | 0.212 ms | — | 4.290 ms |
| Delta to confirmation | — | 1.888 ms | — | 5.444 ms |
| Replacement on game thread | — | 0.018 ms | — | 0.093 ms |
| Replacement on worker | — | 1.770 ms | — | 54.050 ms |
| Replacement to confirmation | — | 3.170 ms | — | 55.913 ms |
| Join on game thread | 0.023 ms | 0.028 ms | 0.080 ms | 0.065 ms |
| Join on worker | 0.691 ms | 0.792 ms | 14.401 ms | 16.552 ms |
| Join to confirmation | 1.433 ms | 1.488 ms | 15.701 ms | 16.661 ms |
| Game thread with watchers | 0.444 ms | 0.494 ms | 1.776 ms | 1.809 ms |
| Publish unchanged rows | 0.010 ms | 0.013 ms | 0.392 ms | 0.432 ms |
| Publish one edit | 0.031 ms | 0.036 ms | 1.034 ms | 1.130 ms |
| Publish to a blocked guest | 0.020 ms | 0.021 ms | 0.635 ms | 0.692 ms |

Before the change, three fresh processes per size already used a worker for joins. They timed sparse SQL apply after decoding. Five fresh processes per size now include the last fragment submission and publication polls in the active game-thread metric. The previous workload had no populated replacement measurement. Dashes mark missing data. The 165 full-size delta samples had a median active time of 46.4 µs and a p95 of 76.7 µs. The earlier 99 synchronous samples had a median of 2.051 ms. These measurements describe game-thread occupancy. Elapsed time includes waiting for the worker. Other PC activity was uncontrolled.

The server scale probe submits all 64 guests' joins before collecting completions, then repeats the process for updates. Both phases require off-thread work for every guest. All 8,192 aggregate row checks passed.

## Earlier asynchronous join measurements on 22 December 2026

The [Win64 results](Results/UE5.6.1-Win64-AsyncJoin.json) compare three synchronous runs with five asynchronous runs per fixture, without rendering. The earlier first-load timing covered SQL apply after decoding. The new game-thread timing includes final-fragment submission and all polls. The earlier probe did not collect separate worker or wall times. Other machine activity was uncontrolled.

| Median operation | 256 before | 256 after | 8,192 before | 8,192 after |
| --- | ---: | ---: | ---: | ---: |
| Initial load on game thread | 0.725 ms | 0.025 ms | 17.279 ms | 0.060 ms |
| Initial load on worker | — | 0.729 ms | — | 14.461 ms |
| Elapsed to confirmation | — | 1.462 ms | — | 16.160 ms |
| Game thread with watchers | 0.702 ms | 0.499 ms | 3.431 ms | 1.686 ms |
| Publish unchanged rows | 0.012 ms | 0.010 ms | 0.756 ms | 0.426 ms |
| Publish one edit | 0.035 ms | 0.032 ms | 2.208 ms | 1.079 ms |
| Apply a sparse SQL update | 0.146 ms | 0.120 ms | 3.970 ms | 2.140 ms |
| Publish to a blocked guest | 0.024 ms | 0.020 ms | 0.835 ms | 0.672 ms |

In `--frames` mode, the offscreen D3D12 host requests 1280 × 720. After ten warm-up ticks it delivers one real sender window per tick and then polls once per tick, without a sleep. The 63 fragments fit in two windows. The clock covers receiving each window, processing replies and polling through publication. Preparing the sender, verifying the rows and real network transport are outside guest timing. The interval series extends to the tick after publication.

All five rendered joins verified all 8,192 rows and took 9–10 ticks. The busiest guest tick across runs took 0.074 ms. Median game-thread work summed across the join was 0.160 ms. Median elapsed time from first fragment to confirmation was 25.04 ms. The largest measured frame gap, including other engine work, was 4.08 ms on Entry. This cannot establish a frame-rate guarantee on a gameplay map.

The server scale probe submits all 64 guests’ initial loads before collecting any completions. Every guest must report off-thread work. The scale case checks 8,192 rows in aggregate across initial and updated views. The rendered join checks 8,192 rows on one guest.

## Earlier synchronous measurements on 22 December 2026

The [recorded results](Results/UE5.6.1-Win64-Stress.json) include source fingerprints, the original failure and measurements from both versions. The control sent 5,810 bytes of fragments and received 1,491 bytes of replies in each run before and after the changes. All watcher and replica counts matched. Each run of the full case checked 278,528 replica rows and delivered 16,384 row notifications and 32,768 list entries and exits.

| Median time in milliseconds | Original control | Updated control | Updated full case |
| --- | ---: | ---: | ---: |
| Watcher work on the game thread | 9.460 | 0.928 | 2.987 |
| Publish unchanged projection | 3.425 | 0.011 | 0.683 |
| Publish one changed amount | 3.564 | 0.035 | 2.045 |
| Apply a sparse SQL change | 4.584 | 0.138 | 3.913 |
| Publish while blocked | 3.430 | 0.021 | 1.440 |

The original 1,024-row update stopped at 2,000,102 instructions before notifying any watcher. A diagnostic with only the journal fix was stopped after two minutes without a completed report. There is no original full-case timing. With all changes, the 256-row statement fell from 284,173 to 22,797 instructions. The 1,024-row statement used 91,149.

## Initial replica load and read latency

The [follow-up measurements](Results/UE5.6.1-Win64-Performance.json) compare three fresh baseline runs with five optimized runs. The median initial apply for 8,192 rows fell from 149.63 ms to 7.96 ms (94.7%). The earlier pair took 176 and 292 ms. The same 35 transactions and 278,528 row checks passed in every full run.

| Median operation | 256 before | 256 after | 8,192 before | 8,192 after |
| --- | ---: | ---: | ---: | ---: |
| Initial replica apply | 4.332 ms | 0.622 ms | 149.631 ms | 7.962 ms |
| Game thread with watchers | 0.821 ms | 0.504 ms | 2.305 ms | 1.757 ms |
| Publish unchanged rows | 0.011 ms | 0.011 ms | 0.450 ms | 0.398 ms |
| Publish one edit | 0.033 ms | 0.033 ms | 1.174 ms | 1.020 ms |
| Apply a sparse SQL update | 0.128 ms | 0.126 ms | 2.310 ms | 1.960 ms |
| Publish to a blocked guest | 0.023 ms | 0.021 ms | 0.745 ms | 0.669 ms |

The five synchronous first loads took 8.111, 9.019, 7.347, 7.869, 7.962 ms. The guest reuses positional inserts and builds the first resident image from SQLite’s stored values before committing. Later transactions use the incremental journal. The live guest now applies all three transaction types asynchronously. Time network delivery, decoding and projection separately on target devices. See the [rendered benchmark](Templates.md) for guest traffic and [multiplayer tests](Host/README.md#test-server-authoritative-co-op) for channel behavior.

## Regression coverage

Run `Automation RunTests UnrealExtendedSQL` in the host. The release verifier requires these cases to pass.

| Native test | Checks |
| --- | --- |
| `Execution.IndexedJournal` | Committed preimages and instruction growth when the row count quadruples |
| `Session.WatcherDispatch` | Numeric key equality, key distribution, coalescing, list membership, callback order and removal |
| `Session.QueuePressure` | 2,048 accepted requests, 1,536 cancellations, 256 overflow refusals and ordered drain through suspend and close |
| `Session.ReadBudget` | FIFO and close with mixed worker priorities, a stricter lookup budget, rejection of a negative limit and enforcement of the session ceiling |
| `Execution.ReplicaFeed` | Roll back after installing journals, retry with a different key, preserve trigger-created rows and capture the next edit’s preimage | and test dense rollback, numeric key changes, nested writes and trigger restoration
| `Network.Backpressure` | Slow guest with a full delta window, 256 intervening publications, merging and revocation |
| `Network.ReplicaPressure` | 8,192 rows, duplicate and wrong-type rejection, mask-only changes, late constraint failures, initial and incremental rollback, full observer results on retry, replay and removal |
| `Network.AsyncReplica` | Delayed confirmation, duplicate fragments, busy reads, disconnect, late rollback and retry, mid-load subscription, reentrant publication, sparse update and empty baseline |
| `Network.AsyncUpdates` | Dense delta, populated failure and recovery, unchanged resume, sparse and mask changes, revocation, trigger effects, resident charges, shrink to one row and travel during apply |
| `Network.AsyncHost` | Worker-only audience, immutable pinned snapshots, coalescing, hidden edits, channel takeover, delayed receipts, revoked private text and missing sources |
| `Network.CompactRows` and `Network.MalformedRows` | Protocol 2 byte limits, type boundaries and recovery from invalid data |
