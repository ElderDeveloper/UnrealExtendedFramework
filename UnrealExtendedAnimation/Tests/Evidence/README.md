# Win64 animation trial · 21 December 2026

See the [whole-frame study](FrameTiming/README.md) for the latest device checks and the [loaded desktop retest](Playback/README.md) for the optimized build and the [adoption checks](Adoption/README.md) for startup, direct playback, lit comparisons and scheduling conditions, the [first PC trial](CurrentHardware/README.md) for the original device measurements and the [December 21 qualification](Qualification/README.md) for the stock editor retest, measured GPU passes, corrected pipeline startup, synchronized attacks, the decision limits and the repeatable package kit.

The [follow-up verification](Followup/README.md) covers the expanded editor, staged page payloads, native skeletal reference, GPU histories, real provider workloads and the additional limitations found on the same device. This page retains the earlier baseline.

**Decision**  Keep 0.1.0 experimental. Both packaged configurations ran on the [trial target](../Target.md). The fixture is a seven-joint synthetic character with a procedural tool, two sections, 384 split vertices and 192 triangles. Production mesh density, per-pass image accuracy and the complete interacting providers remain outside the evidence. No population or automatic switching threshold is approved.

## Reproduction and checks

This repository includes the fixture, scripts and measurement summaries. Raw archives, generated reports, logs and screenshots stay local. For an offline replay, supply the matching capture set through `-Evidence` or restore it under `Tests/Evidence` using the directory names in the corresponding report. A fresh checkout needs a capture before running the offline verifiers.

Run the commands in the [integration guide](../../README.md) with the project in a new temporary directory. The editor and packaged hosts were created in separate folders with only Foundation and Animation from this family. The installed engine was 5.6.1 CL 44394996 on Windows 11. Development used D3D12, SM6 and 1920 × 1080 offscreen, no VSync, frame generation or dynamic resolution. See executable and IoStore hashes.

| Check | Observed result |
| --- | --- |
| Native automation | 26/26 NullRHI and 30/30 rendered, exit 0 in both processes. The rendered run adds Slate workspace construction, component cloth and two GPU tests. |
| Native per-joint transforms | 33,184 joint samples across idle and walk. The headless and D3D12 CSVs have the same SHA-256 digest, `F3387095C829F4FD99C668D862CB9EC13AD009B50B3A6B802FA2CB0C0BAEC11D`. |
| Pose and event comparisons | Peak GPU differences of 0.000158 cm and 0.000332°. The three cancellation offsets gave zero, zero and one transfers. The recorded -1 sentinel means uninterrupted play with one transfer. |
| Packaged elbow | Two constrained boxes landed about 5 cm above the floor at their centers. Recovery through the floor was blocked, a clear retry succeeded and the body count fell to zero. |
| Shipping smoke | 1,000 mixed instances over 240 frames. The process returned 0. Whole-frame p95 was 2.790 ms in this single smoke run. |

Both editor modes logged two generic “Condition failed” errors during startup before automation. A separate blank project with no family plugins emitted the same pair before engine initialization. No named test reported a failure. No engine source or installed plugin was modified.

## Rendered frames

The Development fixture uses the default grid material and separate rigid blocks. Its exact camera, tool motion and transition commands live in [the sample](../AnimationTrial/Source/AnimationTrial/AnimationTrialMode.cpp). Capture mode incurs screenshot stalls. Timing runs omit screenshots.

| Frame | Visible check |
| --- | --- |
| 027 | Frontal view during the reach. The tool is raised and the shadow extends toward the camera. |
| 121 | Opposite view just after the cut at 120. The rear of the head, arm and tool are visible. |
| 181 | After the 50 cm lateral teleport at 180. The actor and ground shadow have shifted. |

These are final color frames. A pixel-accurate skeletal baseline, masked edges, split views, shadow-only casters, velocity and GPU pass epoch captures remain outstanding.

## Performance

The two sweeps used the same workload. The table below summarizes the frame samples.

Each case starts a fresh process. A frame advances the source clock by 1/60 second while the engine renders uncapped. The summary discards the first 30 of 240 frames. Early frame counters can be uninitialized, particularly the render thread reading on frame zero. Retain the raw samples for diagnosis. The five attack cases start on frame 93, cut the camera and cancel half the attackers at 120. An attack value of -1 uses the regular layered workload.

In the mixed 5,000 case, 3,500 use 16 repeated base phases, 1,000 are independent, 400 have an overlay, 80 also use a shape and 20 add unique hand targets. Those final 20 are a proxy for costly roles. The unique workload uses independent phases throughout. Direct and shared use the same resolution, meshes, phases, actions and camera commands.

Every command fingerprint matched across the two 23-case sweeps and across corresponding direct and shared frames. **17 of 23** cases met both the whole-frame limits and the 5% repeatability limit. Three exceeded frame limits and another three exceeded repeatability alone. The fingerprint covers workload inputs and does not test event delivery.

| Workload | Direct p95, runs 1 / 2 (ms) | Shared p95, runs 1 / 2 (ms) |
| --- | ---: | ---: |
| 1,000 mixed | 2.729 / 2.853 | 3.116 / 2.906 |
| 5,000 mixed | 3.671 / 3.686 | 3.642 / 3.623 |
| 10,000 mixed | 4.754 / 4.857 | 4.733 / 4.836 |
| 10,000 unique | 4.779 / 4.910 | 4.735 / 4.789 |
| 5,000 with 25% attacking | 3.658 / 25.265 | 3.702 / 19.984 |
| 5,000 with 100% attacking | 3.704 / 3.634 | 3.628 / 12.534 |

Run 2 exceeded the 33.34 ms maximum on both 25% cases and on 100% shared. The largest reported frame was 400 ms, at frame 55 of the 25% shared case, before the attack. That frame reported 1.079 ms of submission and 2.953 ms GPU. The 400 ms value comes from engine delta time. It does not establish a wall-clock stall duration or cause. Four consecutive overruns and 419.984 ms recovery also exceeded the target.

Two additional repeats per mode for both percentages produced p95 values of 3.523–3.617 ms and maxima below 4 ms. Run `RunTrial.ps1 -Package <archive> -AttackCheck 25 -Runs 2` or use 100. The repeat frames preserve those eight streams separately. Keep the original failure open for a simultaneous CPU, GPU and I/O trace.

Game, render and GPU p95 refer to the whole frame. Submission time measures the CPU call. Memory is process peak physical use. Payload bytes, triangle counts and palette counts are analytical estimates before culling. None isolates GPU animation cost or measures all retained buffers. The warm comparisons do not qualify cold I/O, forced misses, PSO creation, surface reuse, an adaptive policy, or a baseline against an existing game renderer.
