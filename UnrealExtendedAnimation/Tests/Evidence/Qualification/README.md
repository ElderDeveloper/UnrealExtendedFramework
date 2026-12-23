# Animation trial qualification

The [current PC trial](../CurrentHardware/README.md) reports the later raster, residency and device checks. This page preserves the original measurements and failures.

**Decision to keep the plugin experimental.** These checks cover one Win64 UE 5.6.1 installation, the synthetic seven-joint fixture and the [specified device and limits](../../Target.md). The [game study](../../../../../../Documents/ExtendedAnimationStudy/README.md) has its own decision.

## Stock editor and bounds

Both stock editor runs completed with exit code zero. NullRHI passed 48 named checks and D3D12 passed 55. The headless and rendered logs each contain two generic engine condition errors before the named queue. The earlier startup assertion did not reproduce in this installation. No engine edits or startup exclusions were used. This establishes the observed result, without identifying the cause of the earlier failure.

The native reference samples matched byte for byte. The headless and rendered switch traces carry separate timings. A grouped distant loop shared 121 of 240 samples across two independently clocked actors. The worst projected displacement bound at 0.125 pixels/cm was 0.362154 px. Foot error reached 0.897048 cm with 21.666667 ms of age. This is an orthographic bound on the measured noncontact loop. Exact sampling remains the default. Never use the distant tolerance at a contact.

## First frame and render passes

In the first matrix, the offscreen scene submitted draws while material pipeline requests were still pending. Deferring proxy creation fixed late animation pipeline requests but let the test clock advance before scene preparation. This intermediate run lost two image comparisons and the first capture epoch. Its readiness log and pipeline report retain the failure.

The current fixture requests solve and finish pipelines at binding, opts into the engine's deferred proxy strategy and waits for the participating components before starting either replay clock. Its measured preparation ranged from 267.0 to 375.5 ms across seven fresh processes. The default run used 299.1 ms and the immediately following warm run used 375.5 ms. Driver and file-system caches were left intact. These process launches overlapped shader compilation in other projects. Use them to assess ordering and correctness. Their tick percentiles do not qualify throughput.

- All seven cases passed. Each of the five paired runs matched all four image checksums at ticks 27, 73, 121 and 181.
- Each process resolved eight staged assets, uploaded 29 pages and retired all read groups with zero residual bytes, premature reads or ticket collisions. The contact advanced from zero to one at tick 27 and never repeated. Each case verified 231 body and 231 shadow-caster GPU stamps. The synchronous package counter applies to the monitored trial interval, after initial fixture creation.
- No supported animation pipeline was late or missed, no tested compute request was pending and no shader was missing. Two late global deferred-lighting requests remain visible in the logs. The frame containing a new driver pipeline may still hitch.
- Bindings and geometry count submitted work. The explicit per-view paths submit two of four instances. GPU Scene receives four before its own culling. Equal images verify these camera samples. The counters cannot recover post-cull hardware vertex counts. All shadows here use conventional maps. Shadow depth timing includes other geometry.
- Inclusive GPU timings show p95 solve intervals of 11.3 µs for direct and 9.4 µs with a surface cache. The latter added a 4.6 µs finish dispatch. The body used 18,432 bytes of output and at most 141,312 bytes of cache working storage. Shadow depth p95 was 135.7 and 126.1 µs respectively. These small-scene timings do not establish a general cache advantage.

The [prior report](../Followup/README.md) retains earlier toolchain, image and repeatability failures.

## Repeat, install and packaging

A second render-pass matrix reproduced the 20 paired checksums and all 7 contact counts. Preparation took 327.4 to 639.5 ms. All 203 uploads completed and 1,034 read groups retired. The six late pipeline log lines were outside the animation pipelines. The trace manifest identifies the seven view traces and four Development crowd traces kept locally under `Saved/ExtendedAnimationStudy/Traces`.

The second standalone project contains Foundation 1.3 and Animation. Its 48 stock headless tests include native and Blueprint calls and editor reloads. The fixture inventory records source hashes and cooked sizes. The isolated cache build started with empty storage. Its Development cook was interrupted after compiling shaders. The successful Shipping cook reused that isolated graph, with 458 packages cooked. This exercises regeneration and recovery, without proving a single uninterrupted cold cook from an empty cache.

The Win64 executables and containers use the stock MSVC toolchain. Development used the staged cook with a rebuilt executable for instrumentation. Shipping used its own completed cook with a final UAT build and stage. The local ZIPs under `Saved/ExtendedAnimationStudy/Packages` were read through, checked for editor binaries, project files, trial output and symbols, and hashed. This is an archive inventory check. Cooked asset contents have their own inventory.

| Local archive | SHA-256 |
| --- | --- |
| Development21.zip | `4E62402F138E5DB75ED766155B5EC63AF795125DD56A686CD81835862D1808E1` |
| Shipping21.zip | `7EB8F03B309ACF4320EAE24BE8B268819A1E5057ECB3AA4CD9DAD79D1CF0D902` |

## Matched playback

Shipping reference takes cover five 1080p image pairs and 240 ticks. Across 1,680 joints the largest differences were 0.0285843 cm and 0.0350269 degrees with zero scale or command differences. The thresholded edges exceeded 1 px on 10 samples and reached 2.2361 px. In the independent repeats, the native control repeated exactly. The direct control changed at 27 and 87, exceeding 1 px on five samples at 27. All three later direct frames matched their own repeats, including 181, where the comparison against native still exceeded 1 px. Keep the original 1 px limit. The controls do not explain all differences. A velocity pass binding does not verify motion vectors.

## Baseline and selector

Seed 24017, Win64 Shipping, 1080p D3D12. Each case starts a process, records 240 ticks and drops the first 30 from the steady-state percentiles. `cold30Max` is the maximum during those first ticks. The initial 5,000 comparison reached 268.627 ms in that interval. The initial texture repeat varied by 7.3496%, missing the 5% tolerance. Initial frames and warmed frames are retained separately. Warming does not remove the process startup cost.

In the warmed 5,000 comparison every path reproduced command hash `858F45FF`, event hash `AA41BD22` and 19,761 step markers. The largest pass binding submitted 5,000 instances and 1,680,000 vertices. Each case recorded 1,912 bindings across base, shadow and velocity. The texture contained 1,105,920 bytes of the same loop. It cannot play layered attacks.

| Playback | p95 run 1, ms | p95 run 2, ms | Difference |
| --- | ---: | ---: | ---: |
| Instanced texture | 3.861 | 3.988 | 3.2893% |
| Direct | 3.758 | 3.682 | 2.0224% |
| Shared | 3.684 | 3.559 | 3.3931% |
| Automatic | 3.619 | 3.632 | 0.3592% |

The 1,000 comparison missed repeatability on direct (5.4276%) and shared (5.8052%). The texture and automatic pairs passed. The individual samples are also available. A three-run repeat after the shader workers exited confirmed the instability. Relative to the first run, both shared repeats passed, while six of eight total comparisons exceeded 5%. One texture run reached 59.021 ms. Direct, shared and selector playback all met the frame limits on those runs. The repeat frames and decisions retain all three runs. Treat all of these as results for a single machine and fixture.

Development timestamps include packet submission, pass counts and inclusive GPU scopes. The selector solve took 8.8 µs at the median and 10.3 µs at p95. Recording scopes and traces changes the cost. Development decisions and the 5,000 and 1,000 Shipping decisions compare each measured interval against both forced alternatives. The controller observed without applying shared playback and stayed direct on both warmed 5,000 runs despite predicting shared. The observed savings did not clear the switching margin.

## Simultaneous attacks

The sweep tested increments of 10 percentage points from zero through 100%. Each level used exact shared playback as the fixed reference, direct and the experimental selector. At tick 120 the camera reversed, half the attackers cancelled at contact and the page pool was replaced. The resident motion bank covered the miss. All 66 processes met the whole-frame limits. The table gives the worst result in each column across 33 processes per population. CPU and GPU figures are whole-thread or whole-device p95s. Peak MiB is process memory.

| Actors | Frame p95 / p99 / max, ms | Game / render / GPU, ms | Peak MiB | Peak upload, bytes | Contacts | GPU stamps | Retired groups |
| ---: | --- | --- | ---: | ---: | ---: | ---: | ---: |
| 1,000 | 3.033 / 7.236 / 9.429 | 1.771 / 1.326 / 2.641 | 1,254 | 496,000 | 8,250 | 7,953 | 3,495 |
| 5,000 | 6.187 / 11.533 / 12.658 | 6.295 / 2.069 / 3.714 | 1,260 | 2,480,000 | 41,250 | 7,953 | 3,613 |

- Both small and large sweeps had 222 completed uploads each, zero early reads, zero ticket collisions and no consecutive overruns or recovery interval. At full participation the contact and interrupt counts were each 500 or 2,500 per path.
- The small decisions used shared playback on 626 of 1,308 automatic frames. The large decisions used it on 688 of 1,329. Both had 96 observation frames with zero applied switches. Unavailable plans fell back to direct. The large sweep used measured margins of 8.33% to 40.14% and two to eight confirmations. The forced winner sometimes differed from the prediction. The trial leaves device defaults unchanged.
- Limit further attack tests on this device to **1,000 exact actors** at these settings. Only that sweep stayed inside the thread and GPU reservations. The 5,000 case exceeded the CPU reservation. No production population is certified given the image, repeatability, velocity and allocation limits.

## Providers and garment recovery

The first Shipping comparison tested 1,000, 5,000 and 10,000 actors with mixed and independent clocks, both direct and shared. All 24 processes passed the whole-frame limits. None of the 12 p95 pairs agreed within 5%. The raw samples preserve all 240 ticks per case. Handoffs matched frame by frame, with the interrupted prop staying with the giver. Stair recovery accepted three impacts, rejected three duplicates and ended with zero live bodies or links.

After changing the runner to group repeat pairs by population and clock, the second comparison overlapped independent Unreal work. A spot check found 13 shader workers and 99% CPU usage. Eight of 24 runs missed frame limits and 10 of 12 pairs missed repeatability. The worst run reached 162.732 ms and took 1,870.885 ms to recover. Keep these individual frames as a loaded-system observation. The interference prevents drawing conclusions about the change in run order.

The final comparison began and ended with zero shader workers. Those two observations cannot establish continuous isolation. All 24 processes met the frame limits, with the worst p95 at 5.233 ms and maximum at 16.184 ms. Nine of 12 pairs met repeatability. Shared playback failed the 5% check with independent clocks at 5,000 and with both clock patterns at 10,000. The panel data reached 0.357794 cm stretch, no point penetration or seam gap and 3,118.11 cm/s mapped speed. The archive retains the complete runs.

**1,000-actor device result.** At 1080p, Win64 Shipping and exact playback on the trial device, all eight final 1,000-actor provider runs met frame limits. The four pairs varied by 1.351% to 2.703%. Worst p95 game, render and GPU times were 0.698, 0.706 and 2.044 ms. Peak uploads were 210,496 bytes. All 33 attack cases for this population met the timing reservations and verified the expected markers and retirement. This establishes headroom for further trials under the measured conditions. It does not resolve the previously observed instability, per-pixel limits or missing peak-residency attribution.

The initial and second panel measurements check a four-point solver with fixed pins, mapped seams, point colliders and swept bounds. Every batch checked its bounds. Seam gap and point penetration were zero. Peak stretch reached 0.41361 cm in the first matrix and 0.525682 cm in the second. Mapped speeds reached 3,111.98 and 3,115.08 cm/s. Twenty mixed-clock panels on the first pair of 5,000-actor shared runs took 0.6687 and 0.6125 ms at p95. Recovery and handoff have separate functional checks. No Chaos, garment LOD transitions, general mesh collision or pixel velocity profile is approved.

## Rechecking this report

From the plugin directory, run `./Tests/VerifyQualification.ps1` to recheck the archives, command and event streams, GPU retirement, named tests and matrix summaries. Use `-RequirePerformance` to enforce the recorded frame, noise, CPU, GPU, upload and contour limits. That option is expected to fail on this evidence. The test does not infer peak animation memory from process memory or qualify a configuration that was never measured.

**Release decision.** Keep the trial opt-in. Do not advertise multiplayer game integration, dedicated server, additional RHIs, a production quality profile or a maximum supported population. Recheck the loaded cases on a quiet target. Resolve contour outliers, verify raster velocity and measure animation residency before release. The consumer study separately requires the specified lower-end computer and a live game session.
