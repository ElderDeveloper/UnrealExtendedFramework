# Animation playback checks on 22 December 2026

**Keep production use disabled.** The engine startup checks and both image comparisons passed. Forced direct replay met the 5% repeatability limit under low initial load, with 2.317 and 2.321 ms p95. The separate unrestricted desktop retest failed under GPU contention. These measurements apply only to the reported fixture.

## Immediate Shipping run

All six warm runs and all 33 attack cases exceeded timing limits. The three storage runs are diagnostic for timing. Each stayed below 512 MiB of charged animation storage. The 42 launches passed command replay, metadata, page lifetime, GPU coverage and retirement checks. The verifier counted 10,122 GPU stamps across the batch. GPU utilization sampled between runs was near saturation. This measures end-to-end behavior with other workloads sharing the device. It cannot isolate the cost of an animation dispatch.

| Playback | Warm p95 pair, ms | Difference | Worst p95 frame, ms | Game, ms | Render, ms | GPU, ms | Animation MiB |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Direct | 28.667 / 30.152 | 5.18% | 36.671 | 3.235 | 4.602 | 30.233 | 326.796 |
| Shared | 28.736 / 30.768 | 7.07% | 36.337 | 3.221 | 3.738 | 30.283 | 193.260 |
| Adaptive | 30.485 / 30.805 | 1.05% | 31.837 | 4.608 | 2.792 | 30.167 | 276.707 |

The timing columns use the maximum p95 of the 13 timed cases per method. The charged memory column uses its separate storage run. The peak upload was 496,000 bytes. The first 30 ticks reached 394.794 ms, recorded separately from the warm results. Inspect warm frames, stress frames, storage frames and selector decisions.

## Method and earlier runs

The test machine has a Ryzen 7 9800X3D, 64 GB RAM and GeForce RTX 5070 Ti with 16 GB VRAM, driver 617.14. The trial uses UE 5.6.1, Win64 Shipping, D3D12 SM6 and 1920 × 1080. Each workload covers 1,000 exact seven-joint actors, mixed animation phases, one camera and conventional shadows. All launches retain 240 command ticks, including 30 initial ticks before warm timing. The [existing limits](../../Target.md) apply to the remaining 210. The camera cut and cold page miss coincide with cancellation of half the attacks on tick 120.

The CPU packer reuses a validated actor order, preallocates output rows and reuses the default joint mask until a masked input invalidates it. A lease requests each page once even when many actors sample its keys. Publication caches each resolved page address only inside that call. Each pose still owns its exact sampling time. Trace readers can ask for records after a serial number, with gaps visible on overflow. The stress harness waits for the renderer to see revision one and records that wait separately. Full revision coverage is mandatory throughout the run.

The uncontrolled warm pairs and attack sweep were recorded while other desktop workloads were active. Seven launches failed one or more timing limits, including the direct pair's 20.212 and 2.720 ms p95. The first direct GPU p95 reached 19.908 ms. The archival verifier checks all three storage runs and all 10,122 GPU stamps in this batch before rejecting its timings. The evidence remains available for warm, attack and storage replay. The second batch checks workstation load before launch. It uses normal Windows scheduling, changes no clocks or application settings and keeps every launched sample. These results do not isolate the cause of any individual spike.

A second batch passed all three residency checks. The direct repeats started at 0% sampled GPU utilization. The first registered a GPU p95 of 2.491 ms. The second registered GPU p95 of 9.557 ms as a separate offscreen job resumed. Frame p95 was 2.811 and 9.802 ms, a failed pair. The run stopped waiting before launching shared playback. All five launches remain available in the storage archive and direct archive. The preflight check cannot reserve the GPU.

Once the original offscreen process exited, the next run used Above Normal priority only for the test children. The three warm pairs passed, including 2.317 and 2.321 ms for forced direct, a difference of 0.1726%. All three residency checks passed. Of the first six attack cases, adaptive at 10% recorded a GPU p95 of 4.637 ms. Other GPU work was active again when the runner timed out before 20%. The warm, storage and attack archives keep all 15 launches. These partial batches are diagnostic.

## Startup and image accuracy

The [startup investigation](Startup/README.md) identified UE 5.6.1's `FStructuredLogFormatTest`. It produced both original errors before the named queue, even on an exit code of zero. The trial editor uses an explicit `en-US` formatting locale while keeping the user's editor preferences, project and operating system unchanged. The two DDC sandboxes had both requested port 8559. Setting the trial's Zen base port to 8678 gave its sandbox port 8679. The host sandbox stayed on 8559. The final named tests passed in NullRHI and D3D12, alongside 383 engine smoke checks per launch.

One repeat exposed an intermittent skeletal comparison failure. The importer now finishes pending UE compression before sampling the same clip at all keys and midpoints. The test checks the reimport keys for both source sequences. Repeat headless and offscreen runs agreed. The largest measured errors were 0.095972 cm and 0.088483° across the two 68-joint clips.

The three previous lit contour outliers occurred at frame 27. The lit takes now start with a clean camera history and a common temporal frame index. The independent processes use the same fixed 60 Hz clock. The floor, lighting, temporal antialiasing, 64-level brightness threshold, region and 1 px edge limit remain in place. Neither the first five image pairs nor the second five had an edge over 1 px. The pose comparison recorded zero command discrepancies, 0.002615 cm peak position error and 0.003221° peak angle error. Small RGB differences remain on the direct path between launches, particularly on frames 27 and 87. These measurements establish tolerance on this shot. Lighting can still vary across runs.

All seven raw raster pairs passed with a maximum edge distance of 1 px and maximum velocity error of 0.008395 px. These use full foreground coverage without floor or jitter and read the velocity texture, including the cancel, teleport and resumed motion. Raw frames, first lit run and repeated lit run support the offline checks.

## Reproduce the results

The build inventory records the standalone Win64 executables and cooked containers. The only framework dependencies in the trial are Foundation and Animation. Extract each local archive from `Saved/ExtendedAnimationStudy/Packages` under its own empty `Windows` directory inside the package folder.

| Archive | SHA-256 |
| --- | --- |
| Development23.zip | `3244650A7CA2A9270FFEBE1483A004A4633F2B57589CFB8E9C280F0012CEDBCE` |
| Shipping23.zip | `45065959851DEF6EC1EE3D93A853A4905C8BEF43A519F1F1BC1190C0EE2E24BF` |

From the plugin directory, replay the archived evidence with PowerShell. The scripts check engine startup separately, regenerate image metrics from both archives and recompute timing and memory limits from the frame streams. The device check expects the exact captured build. Its timing rejection on these captures is reproducible.

```powershell
$e = './Tests/Evidence/Adoption'
& ./Tests/VerifyStartup.ps1 -Log "$e/Startup/FinalCPU.txt" -Mode NullRHI
& ./Tests/VerifyStartup.ps1 -Log "$e/Startup/IdleCPU.txt" -Mode NullRHI
& ./Tests/VerifyStartup.ps1 -Log "$e/Startup/FinalGPU.txt" -Mode RenderOffscreen
& ./Tests/VerifyRaster.ps1 -Evidence "$e/Raster"
& ./Tests/VerifyRaster.ps1 -Evidence "$e/Takes" -Lit
& ./Tests/VerifyRaster.ps1 -Evidence "$e/LitRepeat" -Lit
& ./Tests/VerifyDevice.ps1 -Evidence "$e/Immediate" -LaunchPriority AboveNormal -RequirePreparation -ExpectedSHA256 '84631AB31E6C910E225815164774EF51C99C4822E906F56732A0229F8CC381C3'
```

The partial run includes all warm and storage cases and ratios 0 and 10. To replay it, replace `"$e/Immediate"` with `"$e/Controlled"` and add `-RequireIdle -DiagnosticSweepThrough 10` to the device check. This explicitly rejects incomplete qualification even when the recorded intervals pass. A full replay without this diagnostic option requires every ratio. To check the first batch use `-Evidence $e -LaunchPriority Default` with the same hash and preparation check.

For a fresh capture, set `$package` to the directory containing the extracted Shipping `Windows` folder. Keep each lit run in a separate output folder. The final batch starts without an idle check, using Above Normal scheduling only for the short-lived test processes. The earlier paired comparison used `-WaitForIdle`. That option checks system CPU utilization ≤ 40% and NVIDIA GPU 0 utilization ≤ 20% in two consecutive samples at least 750 ms apart. Additional samples can be requested with `-IdleSamples`. The launcher records the final sample. It does not reserve the GPU. After a timeout, add `-Resume` with the same package and arguments to recheck the completed cases and continue at the first missing one. Preserve each batch in its own package folder.

```powershell
& ./Tests/RunTakeChecks.ps1 -Package $package -Shipping -RasterOnly
& ./Tests/RunTakeChecks.ps1 -Package $package -Shipping
foreach ($mode in 'Storage','WarmPairs','Stress') {
    $runs = if ($mode -eq 'WarmPairs') { 2 } else { 1 }
    & ./Tests/RunStressChecks.ps1 -Package $package -Shipping -AboveNormal -Mode $mode -Population 1000 -Runs $runs
    & ./Tests/CompareSelector.ps1 -Results "$package/Windows/AnimationTrial/Saved/Trial/AboveNormal-$mode-1000"
}
```

The [earlier qualification](../Qualification/README.md) and [first current PC trial](../CurrentHardware/README.md) retain their original captures and limitations.
