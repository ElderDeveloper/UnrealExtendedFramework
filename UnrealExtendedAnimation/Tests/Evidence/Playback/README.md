# Playback under concurrent GPU load

**Keep automatic production adoption disabled.** The runtime and town changes preserve the measured animation outputs. CPU, memory and correctness checks passed. The [device budget](../../Target.md) still fails on this desktop under load. The [previous run](../Adoption/README.md) describes the iteration before these changes.

## What changed

A vertex with exactly one full weight and an identity inverse-bind linear transform can carry the bind translation in the three unused joint channels. The [skinning shader](../../../Shaders/Private/EAnimSkinning.ush) avoids three matrix loads and the corresponding dot products in this case. Other vertices retain the full weighted calculation. Previous-frame poses, actor transforms, morphs and garment processing still apply. The packer reuses storage for stable instance IDs and previously allocated frame inputs. A streaming publication resolves each exact pair of bracketing keys once while preserving the interpolation factor of each clock.

The editor ran 383 smoke tests per process, 48 headless animation tests and 55 rendered tests. The full stdout stream contains all 55 completions, including WorkloadPlans. The GPU file log stopped one entry early. The archived extracts use verified stdout with local log paths removed. The clean Win64 Shipping cook compiled 503 shaders and cooked 458 packages.

The five lit pairs and seven raw raster pairs met the unchanged 1 px threshold. Maximum raster velocity error was 0.008395 px. The 1,680 joint comparisons had no command or metadata disagreements, at most 0.002615 cm position error and 0.003221° angle error. The lit and raw archives support offline replay.

## Immediate Shipping measurements

The same Ryzen 7 9800X3D, 64 GB RAM and RTX 5070 Ti with 16 GB VRAM ran UE 5.6.1 D3D12 SM6 at 1920 × 1080, driver 617.14. The fixture has 1,000 exact seven-joint actors, a single camera and conventional shadows. Before each launch, `-RecordLoad` read one system CPU and NVIDIA GPU 0 utilization sample. **All 42 launches recorded zero idle wait.** GPU utilization ranged from 69% to 99%, with a mean of 94.79%. The sample records the start of each process. It does not attribute GPU work during frames to individual applications. The benchmark process alone used Above Normal CPU priority.

| Method | Two warm p95s, ms | Spread | Worst p95 frame, ms | Game, ms | Render, ms | GPU, ms | Charged MiB |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Direct | 20.119 / 21.589 | 7.31% | 21.589 | 1.929 | 1.933 | 20.139 | 326.800 |
| Shared | 20.648 / 2.379 | 88.48% | 20.648 | 1.541 | 1.648 | 20.097 | 193.263 |
| Adaptive | 12.050 / 18.242 | 51.39% | 21.240 | 1.513 | 1.334 | 20.098 | 312.103 |

Spread is the absolute difference relative to the first run. The p95 columns give the maximum per method across two warm launches and eleven attack levels. Each launch uses all 240 command ticks and the same 210 warm timing samples. The three separate storage trials verify the charge against 512 MiB. Peak upload was 496,000 bytes. All 10,122 GPU stamps and the command, event, page and retirement checks passed. All 39 timed cases failed at least one requirement. The frame-only `withinLimits` column excludes the independent 4 ms GPU reservation and the warm pair spread. The slowest frame in the measured intervals took 59.930 ms. The first 30 ticks recorded a maximum 367.669 ms separately.

The prior executable ran six warm cases in this session. Its direct p95 pair measured 20.412 and 20.371 ms. The new direct pair also exceeded 16.67 ms. Separate short scheduling probes on the prior binary registered 19.706 and 20.463 ms p95. Neither process-local GPU scheduling request was carried into the test suite. The desktop workload varied, so these measurements cannot establish a causal speedup. The warm, attack and storage archives preserve the frame data used for this decision.

## Development GPU timings

An additional four launches recorded GPU 0 at 90–96% before launch, each with zero idle wait. Texture uses the baked baseline with no pose dispatch. The same 3,955 steps generated command hash `3A133AFC` and event hash `DC91FCD3` for every method. All three pose methods verified 241 GPU stamps each.

| Method | Frame p95, ms | GPU p95, ms | Solve p95, µs | Base pass p95, µs | Shadow depth p95, µs |
| --- | ---: | ---: | ---: | ---: | ---: |
| Texture | 22.017 | 15.262 | — | 184.2 | 349.3 |
| Direct | 20.584 | 12.688 | 10.3 | 174.3 | 295.9 |
| Shared | 23.804 | 18.231 | 10.7 | 177.1 | 302.1 |
| Adaptive | 20.427 | 10.779 | 8.6 | 171.8 | 298.3 |

The pass statistics use the nearest rank over all returned queue intervals per method and scope in GPUScopes.csv inside each case. Asynchronous timing returned 237–238 pose dispatches and 238–240 scene pass intervals per path. Whole-frame p95 uses the 210 warm ticks. The scopes cover selected GPU work. They omit other passes and do not measure the whole cost of presentation or the impact of competing processes. Development tracing adds overhead. These observations cannot replace the Shipping check.

For direct playback the p95 pose dispatch took 0.0103 ms. Even the maximum recorded dispatch took only 0.0203 ms. This is too small to account for the multi-millisecond frame shortfall. The texture fixture also missed the deadline. There is no basis for qualifying this GPU workload by subtracting estimated background time. The raw traces are local under `Saved/ExtendedAnimationStudy/Traces24` with checksums.

## Reproduce the checks

Local archives live under `Saved/ExtendedAnimationStudy/Packages`. Each contains the contents of the isolated Win64 `Windows` folder. The build inventory includes the executables and cooked containers.

| Archive | SHA-256 |
| --- | --- |
| Development24.zip | `85076131C52FA7378B6E1098528BCC022C32AD874618196872669B41D64F82DB` |
| Shipping24.zip | `7AF287DCC99DCEB0BF6A587E543469BB2EB6473CBA8907CD92A345C878C782D0` |

Replay from the plugin directory. The performance verifier rejects this captured run after checking frame coverage and resources.

```powershell
$e = './Tests/Evidence/Playback'
& ./Tests/VerifyStartup.ps1 -Log "$e/CPU.txt" -Mode NullRHI
& ./Tests/VerifyStartup.ps1 -Log "$e/GPU.txt" -Mode RenderOffscreen
& ./Tests/VerifyRaster.ps1 -Evidence "$e/Raster"
& ./Tests/VerifyRaster.ps1 -Evidence "$e/Takes" -Lit
& ./Tests/VerifyDevice.ps1 -Evidence $e -LaunchPriority AboveNormal -RequirePreparation -RequireLoadSample -ExpectedSHA256 'E480F6E481B26DCB1F71A4AD28129B1E46AA5CD559BBAE05DDDAC6AFABEA900C'
```

Extract the archives into separate empty `Windows` directories under `$package` and `$dev`. Use the Shipping directory for the device checks. `-RecordLoad` reads one sample immediately before a case. It cannot be combined with `-WaitForIdle`. Each case retains that observation and a zero value for `idleWaitMs`. `-RequireLoadSample` checks both fields and cannot substitute for idle verification. Use a new package directory for each batch to keep every result.

```powershell
& ./Tests/RunTakeChecks.ps1 -Package $package -Shipping -RasterOnly
& ./Tests/RunTakeChecks.ps1 -Package $package -Shipping
foreach ($mode in 'Storage','WarmPairs','Stress') {
    $runs = if ($mode -eq 'WarmPairs') { 2 } else { 1 }
    & ./Tests/RunStressChecks.ps1 -Package $package -Shipping -RecordLoad -AboveNormal -Mode $mode -Population 1000 -Runs $runs
    & ./Tests/CompareSelector.ps1 -Results "$package/Windows/AnimationTrial/Saved/Trial/Observed-AboveNormal-$mode-1000"
}
& ./Tests/RunStressChecks.ps1 -Package $dev -Mode Timings -Population 1000 -Runs 1 -RecordLoad -AboveNormal
& ./Tests/CompareSelector.ps1 -Results "$dev/Windows/AnimationTrial/Saved/Trial/Observed-AboveNormal-Timings-1000"
```
