# Win64 device trial on 22 December 2026

**Qualified for this experiment only** — 1,000 exact actors in the shared and adaptive paths on this PC, after warm-up, using the measured Above Normal launch setting. The test establishes headroom for this fixture. Keep automatic production profiles disabled. Forced direct failed repeatability, and the original scheduling conditions missed both timing and coverage checks. Exclude other machines, normal desktop contention, startup, larger populations, other view and shadow configurations, approximate sharing and the combined provider workloads from this qualification.

| Path | Warm p95 pair, ms | Change | Worst frame p95, ms | Game p95, ms | Render p95, ms | GPU p95, ms | Charged MiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Shared | 2.282 / 2.321 | 1.71% | 2.959 | 1.068 | 1.041 | 2.706 | 193.261 |
| Adaptive | 2.279 / 2.303 | 1.05% | 2.863 | 1.610 | 0.980 | 2.700 | 312.101 |
| Forced direct, excluded | 2.463 / 2.317 | 5.93% | 3.144 | 1.784 | 1.070 | 2.825 | 326.797 |

The timing columns show the worst per-run p95 across two warm launches and eleven attack levels for each path. In the 26 qualified runs, worst p99 was 4.858 ms, the longest measured frame was 7.648 ms and the largest upload was 496,000 bytes. There were no warm frame overruns. Startup reached 266.28 ms during the first 30 ticks. Instrumented memory runs are reported separately. Their direct and adaptive game thread p95s exceeded 2 ms.

The verifier checked 42 launches, including the direct controls and three memory runs. Across those launches the traces matched the expected 166,110 steps, 9,750 contacts and 9,750 interruptions, with 10,122 verified GPU stamps. No stale reads, bad stamps, page conflicts or outstanding reservations were recorded. All 33 stress launches met the absolute timing limits. The selector applied sharing for 177 of 1,308 automatic stress ticks. This result does not imply that it always selected the faster path.

### Workload and limits

The machine runs Windows 11 with a Ryzen 7 9800X3D, 64 GB RAM and GeForce RTX 5070 Ti 16 GB, driver 617.14. The tested runtime is stock UE 5.6.1 CL 44394996, Win64 Shipping, D3D12 SM6 at 1920 × 1080. The synthetic cell uses 1,000 seven-joint actors with mixed clocks, exact sampling, 384 split vertices and 192 triangles per body, two sections, one camera and conventional shadows. One-body precision and motion were tested separately. A GPU binding on a crowd actor cannot prove per-pixel accuracy on the entire crowd.

The [limits](../../Target.md) apply to each measured case. The paired launches start a new process for each of two identical 240-tick runs per method. The uncapped renderer processes fixed 1/60 second simulation steps. Each timing summary retains ticks 30–239. Initial frame times and every marker are retained in the raw files. The p95 repeatability limit is 5%. The attack sweep varies simultaneous attacks from 0% to 100% in steps of ten. Tick 120 cuts the camera, withdraws half the attacks immediately before contact and forces a cold page fallback. Every frame is checked against the expected counts and the other methods. The selector comparisons use the same simulation intervals on both forced paths.

The memory runs instrument a separate full attack and page recovery. Raw records include assets, page reservations, CPU and proxy peaks, immutable resources, retained history and transient storage. The conservative charge includes both sides of a rebind, issued GPU and upload buffers for the shot, staging copies and 64 KiB padding per counted allocation. It excludes shared driver and engine heaps, shader code, render targets and test output. These instrumented launches measure payload size. They are excluded from CPU timing qualification because the allocation census adds work.

## Default scheduling and background load

The first warm batch met the absolute frame limits but varied by 11.00% direct and 14.97% shared. Adaptive varied by 1.04%. The first attack sweep missed whole-frame limits in four of 33 launches. Fifteen launches exceeded a CPU reservation. Worst game and render thread p95s reached 9.931 and 10.744 ms. The worst GPU p95 remained 2.707 ms. Peak frame time was 68.542 ms. Memory instrumentation charged up to 326.797 MiB. Warm frames, stress frames and instrumented frames include the outliers.

A two-second sample during the sweep showed three Blender processes using approximately 11.7 cores between them, alongside an interactive Unreal Editor. This observation cannot establish the cause of each spike. No other application, priority, power setting or clock was changed. To isolate scheduling effects the next complete suite requested Windows Above Normal priority only for its own child processes, without pinning, capping frame rate or removing slow samples. These were separate launches under changing desktop load. The two series cannot establish the effect of priority alone. The original 50% direct case also lacked views and GPU stamps for the first five revisions under load. Final retirement alone did not reveal this gap. The launcher and verifier now reject incomplete coverage, and all 241 revisions per case were present in the second suite. The original batch fails verification. It can be replayed with `VerifyDevice.ps1 -Evidence ./Tests/Evidence/CurrentHardware -LaunchPriority Default`.

## Capture accuracy

Seven paired raster captures passed the existing 1 px limits. Every one of 47,176 symmetric edge samples was within 1 px. Of 1,109,331 common foreground pixels, the largest displacement difference was 0.008395 px. Every covered pixel had velocity output. Motion was present on the moving frames. After the hard cancel and teleport, peak displacement was 0.00259 and 0.00247 px. The raw masks, velocities and poses cover frames 27, 87, 121, 176, 177, 180 and 181.

The first capture saw roughly 287 px of motion at the hard cancel and 245 px at teleport. The intermediate fix cleared the cancel but left a teleport streak and one diagonal edge error. A hard seek now resets history, and an explicit teleport recreates the render proxy so the old world transform cannot contribute velocity. The test bakes the same cooked 60 Hz UE sequence for both comparisons. The opt-in rotation packing minimizes angular error at the original half precision and preserves the existing asset format. Both paths use identical input poses before their respective encoding steps.

The standard camera run compared 240 frames and 1,680 joints with zero input mismatches. Maximum differences were 0.002615 cm and 0.003221°. The five lit image pairs still have three brightness threshold differences above 1 px on frame 27, up to 2.2361 px. The isolated raster test uses full visible material coverage without temporal jitter or floor geometry and reads the velocity texture directly. It measured zero contour distance on frame 27. Lit RGB threshold equivalence, temporal antialiasing artifacts and production character quality remain outside the result.

## Reproduce the results

The two builds come from the isolated Foundation and Animation trial. UAT cooked the fixture and restaged it with both freshly built executables. The editor queues passed all 48 named headless and 55 named D3D12 checks, including Motion.Bank. Each process logged two generic `LogAutomationTest: Error: Condition failed` messages before engine initialization and the named queue. Both exited with code zero. Their cause remains undiagnosed.

Offline packages are retained locally under `Saved/ExtendedAnimationStudy/Packages`. Extract a package to an empty `Windows` directory below the folder you pass to the scripts. Verify the archive hashes first.

| File | SHA-256 |
| --- | --- |
| Development22.zip | `F8AC45AE6CFCE21181632A08308D9FFAD0A7A6E5621A0F3E5A5BA256BF6320AD` |
| Shipping22.zip | `7E6C9BB61D57C32EE297772F1CE4600AA0DC7D7EB54A3D3F1E890E546363B250` |

Using PowerShell from the plugin directory, verify the saved frames without running UE.

```powershell
& ./Tests/VerifyRaster.ps1
& ./Tests/VerifyDevice.ps1 -SupportedMethods Shared,Selector -ExpectedSHA256 'C5C7F4BA8AE62C7E446337D71D98A0EE98DCC89407CF68F7AD4EBFC38B2BA65A'
```

Omitting `-SupportedMethods` checks all three methods and correctly rejects the direct pair. For fresh measurements, set `$package` to the Shipping package folder. Allow shader and build workers to finish. The stress script compares the command and marker streams, including the first 30 ticks excluded from warm timing. CompareSelector pairs each selection interval with the same frames from both forced runs.

```powershell
& ./Tests/RunTakeChecks.ps1 -Package $package -Shipping -RasterOnly
& ./Tests/RunTakeChecks.ps1 -Package $package -Shipping
foreach ($mode in 'Storage','WarmPairs','Stress') {
    $runs = if ($mode -eq 'WarmPairs') { 2 } else { 1 }
    & ./Tests/RunStressChecks.ps1 -Package $package -Shipping -AboveNormal -Mode $mode -Population 1000 -Runs $runs
    & ./Tests/CompareSelector.ps1 -Results "$package/Windows/AnimationTrial/Saved/Trial/AboveNormal-$mode-1000"
}
```

The [earlier report](../Qualification/README.md) and its strict verification still describe the original data, including failed combinations. They have not been replaced by these measurements.
