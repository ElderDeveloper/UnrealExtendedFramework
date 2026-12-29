# Rendering and playback

The trial targets UE 5.6.1 on Win64 with D3D12 and SM6. Enable UnrealExtendedAnimation and UnrealExtendedFoundation 1.6 or later, restart the editor after changing shader registration, and add `ExtendedAnimation` to the consuming module. The early `ExtendedAnimationShaders` module registers the factory and compute shader under `/Plugin/UnrealExtendedAnimation`. A server skips that module. CPU gameplay queries use `FEAnimPlayback`.

## First draw

Add a movable `UEAnimSurfaceComponent` to an actor. For the procedural example, call `ConfigureExample` once and supply absolute seconds to `PlayExample` each frame. The component has no tick of its own. In Blueprint these actions are under **Extended Animation → Surface**.

For authored animation, assign the surface to `UEAnimPlaybackComponent::Surface`, then assign a program or bank and call Play. The driver loads the bank's part slots and advances the program. For explicit control from C++, include `Rendering/EAnimSurfaceComponent.h` and supply already loaded parts in draw order.

```cpp
FString Error;
if (!Surface->Configure(Bank, Parts, Error)) return false;

FEAnimSurfaceFrame Sample;
Sample.Base = TEXT("move");
Sample.BaseSeconds = Seconds;
Sample.Overlay = TEXT("reach");
Sample.OverlaySeconds = ActionSeconds;
Sample.Weight = 0.8f;
Sample.Mask = {0, 0, 0, 0, 1, 1, 0}; // seven-joint character fixture
Sample.MorphId = TEXT("jaw_open");
Sample.Morph = 0.4f;
return Surface->SubmitFrame(Sample, Error);
```

* A missing mask permits every keyed joint. Weights and shape controls are in [0, 1]. An additive overlay uses its authored local reference or the rig rest pose. `ContactJoint` and `ContactTarget` blend a single visual goal in rig space. Use the CPU contact solver for constrained reach, accepted root travel and authoritative sockets.
* For a visual turn, set `RotationJoint` to a valid rig index and `RotationDelta` to a unit quaternion. The solver applies `RotationDelta * animated orientation` in rig space after composing both tracks and the parent. The joint pivot stays fixed and its descendants follow. Supply a smoothed, limited delta each frame and reset the index to `INDEX_NONE` to disable the turn. The same goal row serves position and rotation, so set `ContactWeight` to zero. A private pose or texture playback cannot use a turn. Gameplay sockets remain independent.
* A populated `ComponentPose` supplies every component-space transform in binding order. It takes precedence over both tracks and the visual goal. This path supports private physics, corrected poses and advanced programs through the same factory. Placement, shape, cloth and view history remain independent.
* Use `SubmitBatch` for a cell of actors sharing the bank, parts, section materials and LOD. Give each a unique stable `InstanceId` and a positive-scale `Placement` relative to the cell. Set `bShareExactPoses` to compare the complete packed inputs after hashing. Set it false for direct measurements. Private component poses remain independent. Divide large worlds into cells to bound culling cost. The engine culls the cell as a unit.
* Set `bResetHistory` on discontinuities. Component teleport or a change to batch membership or order resets the cell history. A same-bank rebind keeps history for sections whose packed vertices, triangle indices, winding, bind rows and rest rows still match. A changed section samples its new pose for both frames until each view has seen that geometry. Camera cuts reset that view. An intermittent view retains up to eight engine frames of history. Stateless captures use their current pose for both samples.
* A failed submission leaves the last valid packet available. Check the returned error or `UEAnimPlaybackComponent::SurfaceError`. One compatible part replacement keeps its source clocks. Configure the full new part list together.

## Streaming

Use `ConfigurePaged(PageSet, Parts, PageBudgetBytes, Error)` on a component in a world to opt into staged GPU pages. Include the page set as a cooked asset, with the generated page packages and their soft references. All users of the same set in one world share its byte budget. Keep submitting the current clocks to advance uploads, process completions and retire old leases. `ResidentPageCount` reports the pool's resident pages.

After the last submission, call `DrainPageReads(Error)` once per game tick on each participating cell until it returns true. A false result with an empty error means work remains in flight. It converts the retained replay packet to the equivalent source-clock pose and releases its page reference. Issued rendering commands retain their own reference through the last copy fence. Other active users can keep the shared pool busy.

Admission reserves both bracketing keys of both tracks and active readers. The pool accounts for four payload copies including staging and the transient atlas. Leave headroom for overlapping leases. Parts, the simulation bank, actor buffers, pose palettes, retained histories and allocator alignment consume additional memory. A working set that exceeds the budget fails before publication. Cold pages use the simulation bank at the requested time until all uploads pass GPU fences. Invalid or repacked data requires a new binding. A persistent load failure can keep the CPU fallback active. Check residency during cold trials.

## Geometry and garments

The factory accepts opaque or masked surface materials with **Used with Skeletal Mesh** enabled, or the engine default material. Cook them with their parts. A vertex carries up to twelve skin influences, tangent sign, one UV channel and one bind-space shape with position, tangent and normal deltas. Only one named shape can be active across the part set. Use separate section winding and `bMirrored` for mirrored parts. Negative joint scale is unsupported. The component supplies the factory declarations for PSO precaching.

The vertex stream holds the first four joint indices and weights inline. Each additional group of four costs 32 bytes in the part's immutable inverse bind buffer. The spare components of the two shape direction attributes address those groups. Four-influence vertices need no additional buffer reads. Current and previous poses use the full set for position and tangent basis. The `UnrealExtendedAnimation.Render.TwelveInfluences` test checks the packed rows for mixed vertex sizes.

For a lightweight garment, build rest vertices in the driver's local space and provide nondegenerate triangles, seams and pins. Bake each render LOD separately with `FEAnimGarmentSurface::Bake(Garment, Part, FirstVertex, Error)` from `Rendering/EAnimGarmentSurface.h`. The first vertex equals the sum of the preceding parts' vertex counts. Save the resulting render map with the program. Rebuild after any topology, part order or rest-pose change. Each split vertex stores barycentrics, local residual, normal orientation and blend. A component automatically simulates one mapped garment using optional rig-space `GarmentColliders`. For batches, maintain a private `FEAnimFabric` for each actor, call `Simulate`, then `FEAnimGarmentSurface::Apply` before submission. A collapsed triangle or incompatible LOD fails explicitly. The vertex shader blends the simulated target after skinning and keeps the previous surface for velocity.

For a solver with UE 5.6 Chaos Cloth particle coordinates, keep two snapshots per actor. Each `FEAnimGarmentStep` borrows world-aligned particle positions and carries its own solver origin, positive uniform scale and rig-to-world transform. Copy particles before the solver changes its arrays. Call `ImportSolverSteps(Garment, Current, Previous, Result, Error)`, then `Apply` and submit the current frame once. Pass a null previous pointer on a reseed. A failed import leaves the last valid result untouched.

The importer subtracts the rig translation from the solver origin in double precision before adding scaled particles. It converts the result through the inverse rig rotation and scale separately for each step. It rebuilds area-weighted normals and encloses both steps in the solver bounds. The component also encloses the prior and current mapped vertices with their own placements. Each view retains its own last rendered packet for velocity, including an intermittent capture. A new simulation topology, changed mapping or reseed invalidates that history. Separate actors can share an identical pose while keeping independent garment rows. Any required history reset currently applies to the whole cell.

`UnrealExtendedAnimation.Render.GarmentSolverSteps` exercises independently scaled actor and solver transforms, rebasing, invalid history and swept bounds. `GarmentSurfaceParity` checks GPU positions and tangent frames for two actors sharing a skeleton with different cloth, nonuniform placement and 0%, 50% and 100% simulation weights. The isolated `TrialCloth` commandlet compares the lightweight solver with component-free Chaos Cloth. Its replay stores the computed particles in alternating coordinate frames and checks previous and current positions. This tests the conversion separately from solver integration. The runtime plugin has no Chaos Cloth dependency and provides no automatic Chaos solver driver.

## Surface reuse and view culling

Set `SurfaceCacheBudgetBytes` before registration or configuration to trial a finished surface. The default is zero. The budget is per cell and capped at 512 MiB. Admission charges the extra immutable vertex input, each distinct retained finished surface and one candidate. Each finished vertex costs 48 bytes for position, tangent, normal, sign and stamps. The caller still needs to allow for the regular draw streams, palette, uploads, transient allocations and GPU work in flight. A candidate that cannot fit uses direct skinning.

`EAnim.FinishSurface` runs the direct skinning shader once per vertex of each distinct surface. Within a batch, the renderer checks packed pose bytes, rotation, scale and morph values after hashing. Matching actors can share the result even when separated in the instance list. The draw adds each actor's translation using the appropriate history sample. Pose solves remain independent unless `bShareExactPoses` is enabled. Private overrides and garment rows retain per-actor surfaces. The actor row selects the source separately for current and previous samples so a capacity change cannot reinterpret an old pose. The GPU stamp follows the finished result. `SurfaceCacheParity` measures GPU positions, tangent directions, normals, signs and stamps against CPU matrix skinning, including nonuniform scale and twelve influences.

Enable `bCullPerView` before submitting batches to a non-shadow cell. The renderer transforms each instance's conservative bound into world space. It compacts current and previous actor rows with the same visible slot list for each camera. Palette and finished surface addresses remain stable through compaction. This reduces raster work. It still solves the whole cell and retains CPU actor rows for history. Cells with shadows or garment rows keep the full list. Use smaller cells if the goal is to reduce pose demand.

Set `bIndirect` before registration to test indexed indirect submission. The renderer builds a GPU argument buffer per view from the same CPU-visible instance list. Each section receives its own index count and offset. `FEAnimPassTrace::bIndirect` records which mesh bindings use that buffer. Submitted vertices count unique indexed vertices per section multiplied by submitted instances. Reused vertices across sections are charged to each section.

For the engine culling comparison, set `bGPUScene` before registration on a non-shadow cell without garment rows or explicit indirect arguments. The proxy supplies one conservative local bound per actor through UE's instance data buffers. The factory addresses the shared actor rows using GPU Scene's original relative instance ID. If a slot's coverage changes the component rebuilds the proxy. This profile favors stable cells. GPU Scene binding counts measure submissions before engine culling. Compare image checksums for the visible actors, plus the engine's instance culling scopes. The command trace alone cannot measure the number of GPU survivors.

### Instanced texture playback

Set `TexturePlaybackTake` before configuring a resident cell to bake a single take into a vertex animation texture. A key row stores three RGBA32F texels per split vertex for position, tangent and normal. The vertex factory interpolates two rows at each instance's own source time and applies its placement. This mode bypasses pose compute and palette upload, including on the previous-frame path. The baseline includes a one-time CPU bake and GPU upload. `ReadSurfaceStats().TextureBytes` reports the texel payload. The retained CPU array and allocator overhead are additional costs.

Use only the selected base take and placement. A request for layering, shape deformation, contact, a joint turn, a private pose or cloth fails explicitly. The effective limits are 16,384 texels on either axis and 16,777,216 texels overall. The isolated trial uses `-TexturePlayback -TrialSmoke -Population=1000 -TrialGPUTimings`. Keep the camera, material, section LODs, shadow settings and resolution the same across direct, shared and texture runs. Vertex interpolation can differ from joint interpolation between keys.

## Verification and limits

### Raster accuracy

From the plugin directory, run `./Tests/RunTakeChecks.ps1 -Package $package -RasterOnly` on a staged Win64 Development trial. Add `-Shipping` for the Shipping binary. Each run starts separate native and direct processes and checks that both produced new files. The ordinary screenshot comparison remains a separate test. The raster run removes the floor, holds the camera while pipelines are preparing, disables temporal projection jitter and reads the unfiltered shading model and velocity buffers. The opaque and masked sections both use lit materials. Their nonzero shading model IDs identify the complete visible silhouette against an empty scene.

Both runs sample the same cooked Unreal animation sequences. The direct take bakes those local transforms once at the authored 60 Hz rate using [higher-precision rotation packing](Motion.md#higher-precision-for-rotations). The renderer still samples the ordinary motion bank. No native skeletal component drives the direct take.

The captures cover the loop, reach, first frame after the camera cut, last frame before cancellation, hard seek, teleport and the following frame. The comparator checks camera commands and all 1,680 reference joints. It measures the maximum two-way nearest-edge distance in pixels and compares the decoded velocity vectors at each pixel covered in both views. It uses UE 5.6 SM6 gamma decoding and converts normalized displacement to pixels at 1920 × 1080. Both limits are 1 px. The hard seek and teleport must clear motion. The other captures must include measurable motion. A missing, empty or clipped capture fails.

Use `./Tests/CompareTakes.ps1 -Takes "$package/Windows/AnimationTrial/Raster/Saved/Trial/Takes" -Raster` to repeat the comparison offline. `RasterTrace.csv` contains per-tick pose errors and `RasterComparison.csv` contains coverage, clear pixels, peak speed and error counts. Each `.raster` stores four little-endian 32-bit words (magic 0x31415245, width, height, tick), followed by pairs of linear pixel index and packed RG16 velocity for every covered pixel. A packed zero indicates the clear value.

### Runtime counters

Use `ReadSurfaceStats()` after an accepted submission to inspect pack time, packet revision, instance and palette counts, override count, vertex and triangle counts, section bins, page use and cold fallback. Upload bytes count the dynamic pose, override and instance rows. Palette bytes count one solved palette. Neither includes immutable assets, allocator alignment, histories or the page atlas. An identical non-streaming packet with unchanged actor order and no discontinuity reuses its surface. In that case `bReused` is true and the upload is zero. An explicit teleport can still invalidate the previous surface.

Set `bTracePasses` before registering the component, or recreate its proxy once after enabling it. Read `ReadPasses(Out)` on the game thread. Process each serial once. The bounded ring discards the oldest quarter when full. This diagnostic path adds locking, staging copies and GPU fences. Disable it for cost runs.

| Sample | What it records |
| --- | --- |
| `EAnimView` | View registration order, capture flag, engine epoch and current surface revision |
| `EAnimBasePass`, `EAnimDepth`, `EAnimVelocity` | The palette SRV bound by that shader permutation. `bReadsPrevious` identifies velocity consumers even when the base or depth pass writes velocity |
| `EAnimShadow`, `EAnimPointShadow`, `EAnimVirtualShadow` | Shadow permutations compiled for the current profile. The trial uses conventional directional shadows |
| `EAnimCurrent` | Other vertex shader permutations using the palette |
| `EAnimGPU` | Asynchronous readback of the first joint's translation and scale padding. The compute shader stamps the low 24 bits of the solve epoch and packet revision. Only these records use `bVerified` |

The GPU check polls at most twelve pending copies per cell and does not block gameplay. Copies stay with the cell when a proxy is replaced. The final probes may still be outstanding at shutdown. A binding record identifies a mesh command being prepared. It cannot prove how many fragments passed the depth test. GPU records validate the producing dispatch. Inspect the captured images separately.

### Packaged view trial

Run the full matrix from the plugin directory after generating and packaging the trial content.

```powershell
./Tests/RunViewMatrix.ps1 -Package 'C:/path/to/PackageDevelopment' -Trace
```

`-Package` points to the directory containing `Windows/AnimationTrial`. Omit `-Trace` to skip Unreal Insights recordings. The script starts seven fresh D3D12 processes at 1920×1080. It keeps testing after a failed case and returns a failure after saving the summary. The first process provides the initial observation. The script leaves operating system and driver caches untouched, so record any external cache preparation separately.

| Folder under `Windows/AnimationTrial/Saved/Trial` | Workload | Image reference |
| --- | --- | --- |
| `ViewsStaged` | Direct, first launch | Baseline |
| `ViewsStagedWarm` | Direct, repeat launch | ViewsStaged |
| `ViewsCacheStaged` | Finished surface cache | ViewsStaged |
| `ViewsCullStaged` | Direct, per-view culling | Baseline with two additional actors |
| `ViewsCacheCullStaged` | Finished surface cache and per-view culling | ViewsCullStaged |
| `ViewsCullIndirectStaged` | Indexed indirect submission after per-view culling | ViewsCullStaged |
| `ViewsCullGPUSceneStaged` | Engine GPU Scene culling with all four original slots | ViewsCullStaged |

During ticks 230–238 the fixture stops submitting new actor rows and polls for every outstanding GPU stamp, page fence and read group. `Audit.csv` records missing revisions, conflicting tickets, premature reads, synchronous trial package loads after view setup, global PSO work and the body and caster precache flags. The commandlet fixture's independent reach clock must report its contact once on tick 27 while the view trial streams pages. A missing stamp or unretired lease fails the assertion.

The Development profiler consumes UE 5.6 RHI breadcrumbs. `GPUScopes.csv` reports individual timed scopes in cycles and microseconds. Use `-trace=default,gpu,file,loadtime -statnamedevents` to request GPU timestamps. Detailed scope availability depends on the RHI and build. `ViewGPU.csv` summarizes each scope and queue across the run. Nested scopes overlap and must not be summed. Engine pass timings include the whole scene. `ViewGeometry.csv` reports bindings, submitted vertices and triangles by pass, capture and subject. `ViewPipelines.csv` compares log warnings, sampled precache requests, process peak memory and page retirement. No warnings alone cannot establish complete pipeline coverage.

`ViewMatrix.csv` records process status, exit code, fixture checks, body stamps, page and fallback frames, executable fingerprint and the number of matching capture checksums. Each run folder contains the raw evidence, `Trial.log`, the self-contained `Report.html` and optionally `Trial.utrace`. Four checksum matches are required for each comparison. A mismatch flags the images for inspection even when the harness passes. For input provenance use the logged GPU and driver, the executable SHA-256 and `Assets.csv`. The entire capture workload includes readbacks and file writes. Use the separate sweep harness for performance qualification.

Run the staged Development executable with `-d3d12 -RenderOffscreen -TrialSmoke -TrialViews -Population=1`. The game mode still drives the original masked arm, camera reversal and component teleport. The additional actor creates a second local player, an animated hidden caster and a persistent scene capture every five ticks before the main view. A deliberately invalid replacement at tick 71 must leave the revision intact. Tick 72 replaces head geometry in the body section while the tool section remains unchanged. The main component reads generated pages and the caster uses a resident bank.

The harness writes `Saved/Trial/Views/Passes.csv`, `Packets.csv`, `Views.csv` and four asynchronous color captures. Use `surface` and `revision` to associate an accepted packet with its views. Group the binding rows by surface and engine epoch to check that all consumers reference the same revision. Inspect the two views separately for motion discontinuities. Compare `Capture-027.png` with `Capture-073.png`, then inspect `Capture-121.png` after the camera cut and `Capture-181.png` after the teleport. The secondary capture camera stays fixed.

Run `Tests/ReportViews.ps1 -Folder <view directory> -LogPath <run log> -Executable <game binary>` to produce an offline `Report.html` with embedded captures, build fingerprint, pass records and revision checks. Supply `-CompareFolder` with the matching direct or cached run for pixel checksum comparison. The report includes the preceding transition epoch for each discontinuity. The harness checks for missing GPU stamps on unique revisions with at least twelve subsequent epochs of observation.

The summary counts observations, sequence and revision errors, GPU stamp matches and each fixture transition. A separate depth-only shader may be absent under an integrated depth and velocity profile. Verify the configured passes and depth output in a GPU capture.

The following switches append suffixes to the output folder in table order. They can be combined.

| Switch | Suffix | Check |
| --- | --- | --- |
| `-SurfaceCache` | Cache | 64 MiB per cell. Compare `Images.csv` checksums and the actual captures with direct playback. Compare `surfaceBytes` and `workingBytes` in binding rows |
| `-TrialCull` | Cull | Adds a non-shadow cell with two visible and two distant instances. Inspect `cell` rows and the visible actors' poses |
| `-TrialIndirect` | CullIndirect | Enables the same cell with explicitly indexed indirect arguments |
| `-TrialGPUScene` | CullGPUScene | Enables the cell with engine instance culling. Inspect the four submitted slots and two visible actors |
| `-TrialGPUScene -TrialRepeatedViews` | CullGPUSceneRepeated | Repeat poses across translations, force cache bypass and check recovery. Use `RunViewMatrix.ps1 -RepeatedViews` to compare all [nine cases](Tests/Evidence/FrameTiming/README.md) after initial page residency |
| `-StagePages` | Staged | Asynchronously load the authored part and page manifest. Demand the eight independent page packages through the shared pool |
| `-WarmTrial` | Warm | Preserve a second run in an independent folder. This flag only labels the run. It does not prime or clear a cache |

Without `-StagePages` the payload assets are generated in memory. For storage evidence, rerun the trial author commandlet on a fresh isolated project, cook the full `/Game/Trial` directory including `Pages` and all eight `Page_*` packages, then run the staged option. `Assets.csv` records when each payload first resolved and whether its checksum matched. `PageLifetime.csv` records asynchronous load states, charged bytes, upload and read fence completions, active reads, peak process memory and global pipeline precompile work. These are sampled once per tick. The material used by the head and tool fixture may already be loaded at the beginning of the capture. Collect file, load-time and GPU traces to distinguish storage latency from shader work and identify synchronous loads or late pipeline creation. This trial cannot establish the absence of PSO misses on its own.

Run `Automation RunTests UnrealExtendedAnimation.Render` in a fresh editor process with `-RenderOffScreen -d3d12`. SurfaceBatch and GarmentMapping also run under `-NullRHI`. PaletteParity and PagedParity enqueue asynchronous GPU readbacks only in automation. The tests compare solved component transforms to CPU samples. ComponentGarment covers private simulation, pause and seek. Inspect `EAnim.Solve`, `EAnim.Palette`, `EAnim.ActiveKeys` and `EAnim.PageReads` in a GPU capture.

The scene extension publishes once per scene proxy and engine frame before view initialization. The factory always receives the full stream for depth, base, velocity and shadow rendering. It samples the same current palette in each pass. No hidden skeletal renderer or gameplay readback is required.

* The direct profile allows at most 512 joints, 16,384 instances per cell, and integer-valued float offsets below 2²⁴ rows. The combined palette must fit that address range. These are validation ceilings. See the trial reports for measured workloads.
* Non-shadow cells outside every view frustum can defer the pending solve. Casters stay eligible even when the cell is outside the camera. The current implementation uses conventional raster draws, exact whole-pose sharing and explicit part LODs. The culling comparison is restricted to the reported trial cells. Ray tracing, Nanite, automatic Chaos garments and other RHIs remain unqualified.
* Pose parity does not establish pixel accuracy. Compare skeletal playback and packaged captures at identical resolution, cameras and lighting. Inspect depth, masked edges, previous transforms, intermittent captures, split views and shadow-only casters before enabling a profile in production.

### Recorded trial, 21 December 2026

The five Development cases passed on UE 5.6.1-44394996 with D3D12, NVIDIA GeForce RTX 5070 Ti and driver 617.14. The staged executable had SHA-256 `118BAB39168460119CAED2BD4841A869D2D21F4B91A3D4637260FB85159FE985`. Each process wrote an Unreal Insights trace. The following timings begin at view setup and include capture work. The first launch had no explicit driver or file cache purge.

| Run | Manifest ms | First page read ms | Fallback frames | Paged frames | Peak page bytes | CRC matches |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Direct | 45.184 | 313.887 | 89 | 141 | 28,672 | Reference |
| Direct repeat | 43.656 | 287.337 | 90 | 140 | 28,672 | 4/4 |
| Cached | 48.567 | 391.615 | 69 | 161 | 27,328 | 4/4 |
| Direct with culling | 76.865 | 914.066 | 74 | 156 | 28,672 | Reference |
| Cached with culling | 53.343 | 291.093 | 88 | 142 | 28,672 | 4/4 |

Each run recorded 50 epochs with a capture before the two players, 1,016 body base bindings, 4 dedicated depth bindings, 1,012 velocity bindings and 2,052 hidden-caster shadow bindings. The hidden caster had zero base bindings. Both culling runs submitted exactly two of the four extra actors in every observed cell base binding. Cached body storage peaked at 18,432 bytes per finished surface and 141,312 bytes including retained surfaces and auxiliary geometry.

The direct run's frame 73 capture reset the replaced body to revision 78 while preserving tool history at revision 74. At tick 120 the capture and player one recorded cuts. Player two retained velocity history. The teleport at tick 180 reset all six velocity bindings. The color CRCs for frames 27, 73, 121 and 181 were `D95DAA17`, `EDA81958`, `0A43F44D` and `5B5DD3F4`. Direct and cached Shipping runs reproduced all four with executable SHA-256 `97A440F2DADCEF4703F5259F7EFDCBFE2010B5D29B0B3690FB68B5B3029E716D`.

Each Development and Shipping trial returned 228 matching GPU stamps for the body and 228 for the caster. **Epochs 228 and 229 were still pending at the sampling cutoff** for every observed cell. The direct culling cell also reused epoch 0's verified revision 2 in epoch 1. All four captured events had matching body and caster stamps. Each trial validated all eight payloads. The final sample recorded 28 of 29 upload fences complete and one active page read group. The trial does not measure final teardown, the contents of each raster attachment or the absence of first-use pipeline stalls.
