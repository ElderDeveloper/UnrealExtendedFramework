# Whole-frame timing on the current PC

UE 5.6.1 CL 44394996 ran on the Ryzen 7 9800X3D, 64 GB RAM and GeForce RTX 5070 Ti 16 GB, driver 617.14 on 22 December 2026. The isolated benchmark uses Win64 D3D12 SM6 at 1920 × 1080 with native resolution, conventional shadows, a single camera and 1,000 exact seven-joint actors. The [acceptance limits](../../Target.md) are unchanged. No case waited for an idle GPU. The runner records CPU and GPU load once before each launch and requests Above Normal CPU priority only on the new test process. Pre-launch utilization cannot establish the load throughout a shot.

## What caused the earlier misses

The same [build 24](../Playback/README.md) ran before and after the other game closed. Under 92% pre-launch GPU load, direct playback took 20.559 ms p95. After the game closed, the same binary and arguments produced 2.376 and 2.311 ms. Two additional probes while the game was running used `-norhithread -NoAsyncCompute`. They still missed the frame deadline and exceeded 3 ms render p95, so the shipping checks retain the normal RHI configuration. The probe results and frame streams show the scale of contention. These observations do not guarantee 60 Hz with another renderer saturating the device.

The fresh build 24 warm pairs, attack sweep and storage trials all met the absolute timing and resource limits after the game closed. The strict verifier rejected the unprimed direct pair at 2.670 and 2.883 ms p95, a 7.9775% spread. The prior batch is retained, including the failure.

## Changes under test

Warm pairs now explicitly render 240 initial views before tick zero. Each case records the elapsed time and observed epochs. No command advances during preparation. All 240 command ticks and all 210 measured samples are retained. The sweep and storage cases run without extra priming. The verifier checks the initial view stream and rejects the previous batch if priming is requested.

The finished vertex cache checks equality of packed pose rows, rotation, scale and morph before allowing multiple actors to use the same output. It restores placement translation independently for each actor and frame. Per-actor pose solves are preserved on the direct path. This opt-in cache is exercised by the view and market trials. The standalone Shipping timing comparison retains the same direct geometry path as the previous trial.

## Shipping results

**The exact 1,000-actor fixture passed.** All six warm launches and all 33 attack trials met the whole-frame, game, render and GPU limits. Each method has two independent warm launches and eleven attack levels from 0 to 100%. The warm cases had no injected miss. The attack and storage trials exercised a real page miss, camera cut and interruption. All 42 launches started immediately. Pre-launch GPU utilization ranged from 0 to 1% and CPU utilization from 3 to 97%. The first run with the other game active remains separate.

| Method | Warm frame p95, ms | Raw spread | Worst frame p95, ms | p99 | Maximum | Game p95 | Render p95 | GPU p95 | Charged MiB |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Direct | 2.335 / 2.219 | 4.9849% | 2.553 | 2.795 | 3.736 | 1.178 | 0.851 | 2.336 | 326.800 |
| Shared | 2.247 / 2.276 | 1.2907% | 2.561 | 3.310 | 6.444 | 0.749 | 0.859 | 2.358 | 193.263 |
| Adaptive | 2.241 / 2.303 | 2.8029% | 2.457 | 2.677 | 3.086 | 1.108 | 0.811 | 2.257 | 312.103 |

The timing columns are in milliseconds. The worst columns take the maximum across the 13 timed launches per method. The comparison CSV uses rounded p95s. The verifier additionally calculates spread from the raw warm frames. The direct pair measured 2.334997 and 2.218600 ms. Its raw spread is very close to the 5% limit. The changes in load between the two batches make it impossible to attribute all of the gain to view preparation.

The attack frames, storage frames and residency charges retain 10,122 verified GPU stamps across all launches. All events, commands, reads and retirement checks passed. Peak upload was 496,000 bytes. The separate storage launches assess memory only. Startup is outside the warm window. The maximum during the first 30 ticks of the timed launches was 215.6293 ms, so these results do not establish a hitch-free cold start.

## Correctness

Both headless and D3D12 editor sessions passed 383 engine smoke tests. The animation queues passed 48 and 55 tests respectively. The Shipping cook produced 458 packages with no errors or warnings. Seven raster pairs stayed within the pixel bounds with maximum velocity error 0.008395 px. The five lit pairs had no edge samples above 1 px. All 1,680 joint samples agreed on commands and metadata with maximum position and angle differences under 0.002615 cm and 0.003221°. Both the raw and lit archives support offline verification.

## GPU diagnostics

The Development captures record whole-frame GPU time independently from per-queue scopes. The instrumented Development runs exceeded the 2 ms render-thread reservation at 5.729 ms for texture, 2.918 ms for direct, 2.818 ms for shared and 2.883 ms for adaptive. Only the standalone Shipping fixture qualified. The graphics queue intervals below include work outside the timed window. Scope times can overlap. `QueueWorkSpan` measures the interval from the first top-of-pipe to the last bottom-of-pipe marker, including gaps and startup work. Summing intervals would misstate total GPU time. See the frames and trace hashes for the four local traces in `Saved/ExtendedAnimationStudy/Traces25`.

| Presenter | Frame p95, ms | GPU p95, ms | Scene p95, µs | Animation solve p95, µs | Post-processing p95, µs |
| --- | ---: | ---: | ---: | ---: | ---: |
| Texture | 5.878 | 2.257 | 2916.7 | — | 1135.1 |
| Direct | 2.926 | 2.191 | 2626.6 | 9.8 | 1135.4 |
| Shared | 2.863 | 2.188 | 2507.6 | 9.8 | 1130.3 |
| Adaptive | 2.887 | 2.218 | 2504.3 | 9.5 | 1141.3 |

## Staged view comparisons

The first comparison failed two checks at frame 27. The reference still used fallback vertices while two other captures had already received their pages. The original data retain the discrepancies. The Development view fixture now requests the initial pages at time zero and verifies residency before the comparison clock starts. It still exercises subsequent page loss, contact, recovery and the camera cut. This change is confined to the view test. The Shipping and Development timing captures above used their original executables.

All nine rebuilt cases passed, including all 24 paired images and the pipeline checks. Each case captured four frames and exercised both fallback and paged playback. The repeated-pose case places a source outside the view, forces four distinct poses over budget and then returns to sharing. The cached run preserved all four pose solves during the bypass and recovered cached rendering afterward. The archive includes 36 PNGs and the per-draw records. See the view build inventory for the exact executable and containers.

## Reproduce the checks

Local archives live under `Saved/ExtendedAnimationStudy/Packages`. Each contains the contents of the isolated Win64 `Windows` folder. The build inventory includes the executables and cooked containers.

| Archive | SHA-256 |
| --- | --- |
| Development25.zip | `0B913B4DE59CB82CB8194782FA5530D79838FF5C781C69CBA292CFE7185C73B3` |
| Shipping25.zip | `0B55E5599C0B18E3792A6CD572B205A0EFC760774E50A11A91B096FC3865E45B` |
| Development25Views.zip | `23F75F65B30AFD87CE88491E6F3F08FE0FB394D170D6A5488EC4B55C45108BF9` |

Replay from the plugin directory. The device verifier checks absolute frame limits, reservations and repeatability independently. To reproduce the archived unprimed failure, point it to `$e/Before` with the [build 24](../Playback/README.md) executable hash and omit `-RequirePrimedPairs`.

```powershell
$e = './Tests/Evidence/FrameTiming'
& ./Tests/VerifyStartup.ps1 -Log "$e/CPU.txt" -Mode NullRHI
& ./Tests/VerifyStartup.ps1 -Log "$e/GPU.txt" -Mode RenderOffscreen
& ./Tests/VerifyRaster.ps1 -Evidence "$e/Raster"
& ./Tests/VerifyRaster.ps1 -Evidence "$e/Takes" -Lit
& ./Tests/VerifyDevice.ps1 -Evidence $e -LaunchPriority AboveNormal -RequirePreparation -RequireLoadSample -RequirePrimedPairs -ExpectedSHA256 'F4B7F5FA5ACB0CC5BD518E639A167E64B0F0D7AB9DBA3BBA5FF877BFC538D6F3'
```

Extract the archives into separate empty `Windows` directories under `$package`, `$dev` and `$views`. Use the Shipping directory for the device checks. `-RecordLoad` reads one sample immediately before a case. It cannot be combined with `-WaitForIdle`. Each case retains that observation and a zero value for `idleWaitMs`. `-RequireLoadSample` checks both fields and cannot substitute for idle verification. Use a new package directory for each batch to keep every result.

```powershell
& ./Tests/RunTakeChecks.ps1 -Package $package -Shipping -RasterOnly
& ./Tests/RunTakeChecks.ps1 -Package $package -Shipping
foreach ($mode in 'Storage','WarmPairs','Stress') {
    $runs = if ($mode -eq 'WarmPairs') { 2 } else { 1 }
    $prime = $mode -eq 'WarmPairs'
    $prefix = if ($prime) { 'Primed-' } else { '' }
    & ./Tests/RunStressChecks.ps1 -Package $package -Shipping -RecordLoad -AboveNormal -PrimeViews:$prime -Mode $mode -Population 1000 -Runs $runs
    & ./Tests/CompareSelector.ps1 -Results "$package/Windows/AnimationTrial/Saved/Trial/Observed-$($prefix)AboveNormal-$mode-1000"
}
& ./Tests/RunStressChecks.ps1 -Package $dev -Mode Timings -Population 1000 -Runs 1 -RecordLoad -AboveNormal
& ./Tests/CompareSelector.ps1 -Results "$dev/Windows/AnimationTrial/Saved/Trial/Observed-AboveNormal-Timings-1000"
& ./Tests/RunViewMatrix.ps1 -Package $views -RepeatedViews
```
