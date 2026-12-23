# Template profiles and benchmark

The independent [ESQLProbe host](Host/README.md) benchmarks the runtime and the network module. Each template has a format-1 profile, a standalone catalog and a separate world. All content is invented. No game database, game project or online service is needed.

| Template | Rows per table | World | Catalog image limit | Guest traffic measured |
| --- | ---: | --- | ---: | --- |
| small | 1,000 | Memory, loaded from the supplied snapshot | 5 MiB | Off |
| medium | 100,000 | Durable, opened in place | 64 MiB | One guest |
| large | 1,000,000 | Durable, opened in place | 384 MiB | One guest |

The large profile deliberately reserves room for a full catalog image. The current loader allocates that image. This run measures one world and one stream at a time. Multi-world scheduling, file-backed mapping, concurrent guest capacity and network latency need separate tests. The 10 million instruction and 30 second read ceilings in these fixtures permit an intentional full scan. Restore normal gameplay limits before reusing the profile.

## Win64 results on 22 December 2026

The [latest protocol 2 run](Results/UE5.6.1-Win64-Performance.json) used UE 5.6.1 Development Editor on the Entry map with D3D12 offscreen, an i9-11900K, an RTX 3080 Laptop GPU and 128 GiB of RAM. The three templates ran sequentially with other Unreal tests paused. Other system activity was uncontrolled. Times below are p50 / p95 / p99 in microseconds.

| Size | First read | Repeat read | Game thread per tick | Peak process MiB | 200 changes per guest, bytes down + up |
| --- | ---: | ---: | ---: | ---: | ---: |
| small | 79.9 / 102.8 / 138.8 | 51.2 / 68.2 / 76.3 | 19.5 / 27.5 / 30.2 | 2075.9 | Off |
| medium | 121.9 / 152.1 / 233.9 | 34.3 / 70.0 / 88.9 | 16.0 / 22.4 / 55.6 | 2144.6 | 2,223 + 63 |
| large | 123.1 / 155.2 / 214.8 | 34.1 / 64.8 / 101.5 | 21.8 / 32.1 / 33.9 | 2372.4 | 2,223 + 63 |

**All 20 updates passed the 8,000 B/s limit.** On each replicated template, all ten updates used two fragments totaling 2,223 bytes and three replies totaling 63 bytes. The largest update charged to one second was 2,286 bytes per guest. Medium averaged 2281.19 B/s over 10.021 s. Large averaged 2280.38 B/s over 10.025 s. The separate join baseline used 3,159 bytes plus 63 bytes in replies.

The [first protocol 2 run](Results/UE5.6.1-Win64-Bandwidth.json) used the same 2,286 bytes per update. The [original protocol 1 run](Results/UE5.6.1-Win64-M07-Templates.json) measured a single 200-row update at 10,978 bytes down and 147 bytes up. The new two-way cost is 79.5% lower for the same first update. The original baseline used 14,636 bytes down and 189 bytes up. The older report also records timing variation and diagnostic scan timeouts during concurrent builds.

The [earlier stress run](Results/UE5.6.1-Win64-Stress.json) recorded 23.485 ms cold and 28.647 ms warm at p99. Its medium repeat measured 0.582 and 0.260 ms. The current table shows the first run of each size.

The medium template ran three times before and three times after the change, with 100 fresh sessions per run. Each indexed join used 23 SQLite instructions. The slowest baseline cold read took 14.15 ms, including 13.45 ms waiting for a worker and 0.11 ms executing SQL. Across 300 sessions per version, p99 went from 0.525 ms cold and 0.432 ms warm to 0.192 ms cold and 0.097 ms warm. The warm median rose from 30.9 to 36.8 µs. The three optimized runs had cold p99 values of 0.165–0.234 ms and warm p99 values of 0.089–0.110 ms. The slowest individual reads were 0.276 ms cold and 0.184 ms warm.

A short lookup can start on a normal-priority worker when the queue is idle. It keeps its place in the queue and a 1,500-step ceiling. The standalone benchmark waits for the worker to finish, then delivers the callback on the game thread. Gameplay continues to submit reads asynchronously. Timings include queue wait and delivery. The before and after runs differ in both worker scheduling and host waiting. The comparison measures their combined effect. Use the recorded phase timings to investigate any further spikes.

The large template used 30,010 VM instructions with its sparse index and 3,010,011 with a full scan. Full scan p99 reached 0.031 s. Keep that diagnostic out of interactive queries and measure representative gameplay separately.

## Run on Win64

Run from the SQL plugin folder. Use a fresh directory for each run. The generated databases for a timed run are disposable. To retain a pristine template for another project, run the generator alone.

```powershell
python -B Tests/test_template_probe.py -v
python -B Tests/TemplateProbe.py "$env:TEMP/ESQL-Templates"
python -B Tests/TemplateProbe.py "$engine/Binaries/Win64/UnrealEditor-Cmd.exe" "$env:TEMP/ESQL-Editor" --project "$project/ESQLProbe.uproject" --render
python -B Tests/TemplateProbe.py "$shippingExe" "$env:TEMP/ESQL-Shipping" --render
```

Here `$engine` points to the Unreal Engine folder, `$project` to the prepared host directory, and `$shippingExe` to its staged game binary. Omit `--render` for NullRHI. Generated profiles and databases go under `<destination>/<size>/Saved/ESQLBenchmark`. Each size runs in a new process using the Entry map. The runner keeps raw measurements in `Samples.json` and writes `Results.json` at the destination root only after every size passes. The generation-only command emits `Fixtures.json` there instead. Inspect the logs in the size folder if Unreal fails to start. Clean up the dedicated scratch directories after retaining the evidence you need.

The runner saves each passing size's summary in its own folder. Add `--size large`, `--size medium` or `--size small` to isolate a failure in a fresh directory. For example, a large-only run writes `Results-large.json`. A complete benchmark needs all three sizes.

## Workload and interpretation

* Both tables grow to the full stated size. Catalog entries include JSON strings over 3 KiB. World stock uses a two-column key and a partial index covering one percent of rows. SQLite statistics ship with both files. The generator checks integrity, cardinality, payload lengths and catalog size.
* Each of 100 iterations opens a fresh `FESQLSession`. The first keyed join is **cold** at the session level. The identical query immediately repeated is **warm**. OS caches remain active and opening the session runs integrity checks. Opening time is separate. The filter comparison forces the sparse index and a full scan on the same predicate. Writes compare one statement with a single command containing 16 statements. Each keyed lookup now sets the existing 1,500-step acceptance ceiling on the request itself. The standalone host waits for the serial worker pipe with a deadline, then calls `Update()` on the game thread. Wall time includes submission, waiting, SQL and delivery through the callback. The report also records maximum SQLite VM instructions per operation. The runner reopens each world to verify the sum of committed writes, including an untouched source snapshot for the in-memory template.
* In Editor builds, `read_phases_us` reports queue wait, SQL execution and delivery for cold and warm reads. Delivery includes result handling and time waiting for the game-thread callback. Each phase has its own percentiles. Use `slowest` to inspect the components of the same wall-clock sample. Its `other` field covers work outside the three intervals. To check run-to-run variation, repeat the command with `--size medium --render` in fresh directories and retain every report.
* For frame measurements, the host stops waiting and submits one asynchronous keyed read per engine tick. After ten warm-up ticks it measures 100 ticks. `game_thread` covers submitting work, pumping completions and checking results. `frame_interval` measures elapsed time between engine ticks, including other engine work. It is not an estimate of GPU time or the isolated cost of SQL. Offscreen mode requests 1280 × 720. The reported GPU is the platform's primary adapter. Check the engine log for the selected rendering adapter. Memory fields are the process working set before measurements and process peak working set, including Unreal startup.
* The medium and large profiles run the [stream sender and receiver](../Streams.md) in one process. After the 200-row baseline, the host commits ten separate increments of all 200 amounts in zone 0, slots 0–199. It waits at least one second after the preceding confirmation before issuing the next write. Each update must use a delta and match the SQL result by table, key, visibility and values. The verifier reopens the host database and checks all 200 final amounts. The in-process guest checks the decoded projection in memory.
* The strict limit is **less than 8,000 bytes per guest per second** at one update per second. Each individual delta must fit, even if a slow frame lengthens the interval. `peak_bytes_per_second` is the largest complete update charged to a single second. `average_bytes_per_second` divides all ten updates by the actual elapsed time from baseline confirmation to final confirmation. The baseline has its own counter. The first update also appears under `changes_200_*` for comparison with the original single-update run.
* Each update counts downstream `guest_bytes` including fragment headers and upstream `ack_bytes` including a receipt for each fragment and one applied confirmation. Unreal RPC framing, transport headers, retransmissions, commands and other gameplay traffic are outside this measurement. Budget other row shapes and update frequencies separately.
* All percentiles use nearest rank over 100 observations. The verifier rejects incomplete data, incorrect results, missing traffic and counters inconsistent with the workload. It enforces 1,500 VM instructions per keyed read and 30,000 per command. Latencies are trends on the recorded machine. A passing run makes no frame-rate or traffic guarantee.
