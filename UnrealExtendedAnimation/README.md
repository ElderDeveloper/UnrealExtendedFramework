# Unreal Extended Animation 0.1.0

Experimental animation runtime and native asset editors for Unreal Engine 5.6.1. The first trial targets Win64 and D3D12 SM6. See the [current PC results](Tests/Evidence/FrameTiming/README.md) for the device limits and the [earlier qualification report](Tests/Evidence/Qualification/README.md) for the full comparison. Keep existing gameplay and character presentation available during evaluation. No production quality profile or maximum population is certified.

## Start a trial

1. Put `UnrealExtendedFoundation` and `UnrealExtendedAnimation` from the same checkout in the project's Plugins folder. Enable both plugins. Add `ExtendedAnimation` and `ExtendedFoundation` to the consuming module's dependencies for C++ use. Restart after building. Shader and vertex factory registration happens at `PostConfigInit`, before the runtime at `Default` and editor at `PostEngineInit`.
2. Open **Extended Framework → Animation → Animation Studio** for the [dockable 20-screen Slate editor](Editor.md#standalone-editor). Select a Motion Program in the Content Browser before opening the tab, or use **Ctrl+O** in the tab. For a new asset, choose **Animation → Extended Animation → Motion Program** in the Content Browser, open the blank program and choose **Character template** or **Mechanism template**. Save the linked assets together. Open the program in the tab and press **Space** to preview. With the character template, scrub to 0.45 seconds to inspect the masked arm action.
3. In a Blueprint add **EAnim Surface** and **EAnim Playback** components. Set the playback component's Surface and Program and leave Auto Play on. For a procedural surface alone, call **Configure Example** once, then **Play Example** with absolute time in seconds.
4. Use [the screen map and shortcuts](Editor.md) for graph editing, Undo, masks, timelines, PIE capture and exported fixtures. See [motion assets](Motion.md) for importing a rig, clip and optional facial channels. See [rendering](Rendering.md) for single, paged, modular and batch submission, masks, garment mapping and diagnostics.

All screens use native Slate and Unreal assets. Open [ExtendedAnimationEditor.html](ExtendedAnimationEditor.html) from disk for the offline prototype and use the [visual checks](Tests/Studio/README.md) to compare it with Slate. Local tools include Chaos impact and recovery, CPU command recording, role transfer checks and pose comparisons. Live game data requires a Play In Editor (PIE) session with the relevant handles, surfaces or scene traffic. See [Capture and diagnostics](Editor.md#capture-and-diagnostics) for how to record measurements and interpret missing data.

## Native skeletal mesh playback

For a mesh that Unreal draws, include `Motion/EAnimSequenceProgram.h`. Build an `FEAnimSequenceProgram` on the animation worker with the current `FPoseContext`, a group byte per compact bone, the caller's absolute clock and a translation scale for root travel. The caller keeps its compressed sequences resident, and each source must share the required bones' skeleton. The program only borrows these inputs for this evaluation.

Call `Base` before `Layer`. Each `FEAnimSequencePlay` describes a cropped sequence, start, playback rate, looping and optional locked root travel. An optional normalized phase drives a stride independently of elapsed time. `Protect` preserves the selected groups across subsequent layers. A layer may modify its scratch pose before the mask is applied, for example to mirror a sign. Use the secondary mask and weight for a partial contribution to unclaimed bones. A missing base resets to reference pose and a rejected layer leaves the accumulated transforms alone. This path uses the engine's existing animation compression, retargeting and mesh renderer.

## Playback and ownership

Include `EAnimSubsystem.h`. Bind one driver per handle. A component advances itself. For program control, acquire a handle from the world's `UEAnimSubsystem`, call `Play` or `PlayWithReply`, then use `Submit` for a step with input or `Advance` for elapsed seconds. Pause, seek and stop take a play token. Release the handle when done. Reacquiring a slot changes its generation. The component exposes binding failures and `SurfaceError`. Query an authoritative socket after the accepted step. Movement, collision decisions, hit registration and durable ownership stay with the caller.

For many actors, acquire with `EEAnimDriver::Batch` and call `AdvanceBatch` with one step per distinct handle. `EvaluateBatch` shares identical immutable samples for one CPU evaluation. Build a cell of `FEAnimSurfaceFrame` records and use `SubmitBatch` once per cell. Each member needs a stable instance ID. The [sample game mode](Tests/AnimationTrial/Source/AnimationTrial/AnimationTrialMode.cpp) shows a mixed population, an independently phased population and a synchronized attack.

`FEAnimScheduler` compares full-cell direct and shared costs. A host supplies a measurement revision tied to hardware, rig, shaders, workload, pass set and quality. Without matching measurements the trial runs directly. Pass observation mode to compare predictions without changing the submitted path. A measured deficit rejects submission. `FEAnimBudget::Select` prices groups under five limits and reports rejected alternatives. Search exhaustion leaves feasibility undecided if no solution has been found. The editor CPU replay measures only two synchronized copies. Never install its timings as a target profile.

A rule applies while its source take is in `[Open, Close)`, its guard passes and the source state has played for `HoldSeconds`. The hold counts world seconds since the state began, so a restart or transition starts it again. `ForceStop` ignores the hold, and `Overlay` does too because it leaves nothing. `Check` returns why a rule cannot apply. `Queue` waits for the hold, the window and active claims, up to `QueueSeconds`, and starts on the exact time they allow. `Overlay` plays its target once on top. The source keeps its place and time, so `CurrentState` does not change. The target must play once, and needs an additive layer or joints that the source does not write. A force stop, a seek and a restart remove overlays.

Each rule owns its blend. `BlendSeconds` runs in world time and 0 cuts. `Curve` is `Inertial`, which carries the old pose's velocity, `Linear` or `SmoothStep`. An overlay uses its rule's blend at both ends.

Layers compose by mode, then by priority. `Base` comes first, then `Override`, `Additive`, `Correction` and `Protect`. A correction replaces its joints after the additive passes. A protect layer writes last, and faces and contacts cannot rotate its joints. Those joints still follow their parents. Two enabled protect layers cannot share a joint. Peers share one mode, `Base` or `Override`, and one priority.

For distance, presentation and externally timed actions, call `AdvanceClocks` with independent deltas and the absolute external position. `Select` accepts a motion search result only for a matching rig signature and derived take key. It rebuilds windows and claims without repeating earlier impulses. `Query` resolves the protected socket on the CPU. Rebind on any source edit. The compiled dependency sets, key addresses and detached residuals belong to the current program revision.

Use `FEAnimCadence::Schedule` to reserve work before rendering. Set the previous source sample timestamp in world seconds, including any phase lag. Unobserved streams can skip visual updates. Mandatory requests, contacts, paired roles and expiring visual deadlines outrank optional staggered updates. Keep `bApprovedLoop` false unless the specific rig, speed, camera and error limits were measured. The caller must flag steering, changes of speed and discontinuities before asking for a schedule and continue to advance authoritative time while the pose sleeps.

For local handoffs use `FEAnimScene::Begin` and `AdvanceTo`. Only a successful crossing returns true. Cancellation wins a tie at the transfer beat. Send a baseline before incremental revisions, and a new baseline on gaps or lifetime changes. `FEAnimReplica` accepts absolute travel and acknowledged input serials. Record a speculative result with `Predict` after the project mover accepts it. Run corrections through that same mover. Replicas cannot commit a transfer. Projects supply serialization, transport, authority checks and persistent entity identities.

### Reuse of finished vertices

Set `SurfaceCacheBudgetBytes` on the component before configuring a cell to opt in. The renderer checks available storage for the geometry, prior surfaces and the new output on each publication. Actors can share finished vertices across placements when their packed pose inputs, rotation, scale and morph are identical. The hash narrows the search and a byte comparison confirms the match. Each draw restores its own current and previous translation. This optimization is independent of pose sharing. A direct batch still evaluates each palette. Garments and private overrides retain per-actor outputs. When the budget cannot cover the outputs the cell uses vertex skinning.

For a fixed non-shadowing cell, `bGPUScene` enables conservative instance culling on a supported RHI. Changing per-slot bounds rebuilds the proxy. A host should keep stable identities and avoid reordering the cell as the camera moves. Pass bindings count the submitted population before GPU culling.

## Scope and budgets

| Area | Trial capability | Outside the tested profile |
| --- | --- | --- |
| Installation | Win64 UE 5.6.1, Foundation 1.3, native Slate, NullRHI logic, D3D12 SM6 | Dedicated server, other engine branches, platforms and RHIs |
| Assets | Parent-first trees, positive scale, explicit per-LOD parts, up to twelve skin influences, local additive v1 | Native additive sequence import, montages, implicit remapping and negative scale |
| Surface | Direct solve, exact pose sharing, CPU override, conventional raster, one active shape, one mapped lightweight garment on a component | Indirect draws, partial GPU branch reuse, multi-shape blending, Chaos cloth, ray tracing, Nanite |
| Providers | Two-link contact, bounded mover correction, role snapshots, box, capsule and sphere bodies, capsule recovery check, semantic face controls | General whole-body solving, automatic get-up selection, lip-sync generation, a project network driver |
| Qualification | [Target and thresholds](Tests/Target.md), [measurements](Tests/Evidence/README.md) | Production crowd costs, matched skeletal image error, all-pass history and worst-case cold I/O |

The candidate budget at 1080p is 2 ms on each CPU thread, 4 ms on the GPU, 8 MiB uploaded per frame and 512 MiB peak animation residency. Whole-process timings and memory cannot establish those incremental limits. Keep measured device profiles empty until the required views, history and accuracy tests pass.

## Reproduce on Windows

To verify the retained data without Unreal, run `./Tests/VerifyQualification.ps1`. The optional `-RequirePerformance` check reproduces the original timing and contour failures. The [latest replay commands](Tests/Evidence/FrameTiming/README.md#reproduce-the-checks) verify the observed load, startup logs, lit pairs and raw raster frames. The [concurrent GPU trial](Tests/Evidence/Playback/README.md) retains the earlier failures. The [previous replay commands](Tests/Evidence/Adoption/README.md#reproduce-the-results) cover the two earlier lit runs. The [first device captures](Tests/Evidence/CurrentHardware/README.md) remain available for comparison.

Use a PowerShell terminal in this directory. Choose a new trial folder for each fresh install. The preparation script copies just the two plugin sources and the small host project into the system temporary directory. It never installs a plugin into the engine.

```powershell
$ue = 'C:/Program Files/Epic Games/UE_5.6/Engine'
$project = & ./Tests/PrepareTrial.ps1 -Trial EA-24017
$work = Split-Path $project
& "$ue/Build/BatchFiles/Build.bat" AnimationTrialEditor Win64 Development "-Project=$project" -WaitMutex -NoUBTMakefiles -NoHotReloadFromIDE
if ($LASTEXITCODE) { throw 'Editor build failed' }
& "$ue/Binaries/Win64/UnrealEditor-Cmd.exe" $project -run=TrialAuthor -CreateTrialContent -NullRHI -unattended -nosound -nop4 -nopause -nosplash
if ($LASTEXITCODE) { throw 'Trial fixture generation failed. Use a fresh trial project.' }
foreach ($mode in 'NullRHI','RenderOffscreen') {
    $render = @()
    if ($mode -eq 'RenderOffscreen') { $render = @('-AllowCommandletRendering','-d3d12') }
    & "$ue/Binaries/Win64/UnrealEditor-Cmd.exe" $project -run=TrialCombat "-$mode" @render -unattended -nosound -nop4 -nopause -nosplash
    if ($LASTEXITCODE) { throw "Combat check failed for $mode" }
    Copy-Item "$work/Saved/TrialCombat.csv" "$work/$mode-Combat.csv" -Force
    & "$ue/Binaries/Win64/UnrealEditor-Cmd.exe" $project -run=TrialContact "-$mode" @render -unattended -nosound -nop4 -nopause -nosplash
    if ($LASTEXITCODE) { throw "Contact check failed for $mode" }
}
foreach ($stem in 'Contact','ContactTravel','ContactReference') {
    if ((Get-FileHash "$work/Saved/Trial/$stem-CPU.csv").Hash -ne (Get-FileHash "$work/Saved/Trial/$stem-Rendered.csv").Hash) { throw "Contact trace changed for $stem" }
}
# Check the engine smoke tests before accepting the animation queue.
foreach ($mode in 'NullRHI','RenderOffscreen') {
    & "$ue/Binaries/Win64/UnrealEditor-Cmd.exe" $project /Engine/Maps/Entry "-$mode" -unattended -nosound -nop4 -nopause -nosplash "-abslog=$work/$mode.log" "-ExtendedAnimationMotionReport=$work/$mode.csv" '-LogCmds=LogAutomationTest Log' '-ExecCmds=Automation RunTests UnrealExtendedAnimation;Quit' '-TestExit=Automation Test Queue Empty'
    if ($LASTEXITCODE) { throw "Editor failed for $mode" }
    & ./Tests/VerifyStartup.ps1 -Log "$work/$mode.log" -Mode $mode
}
if ((Get-FileHash "$work/NullRHI-Combat.csv").Hash -ne (Get-FileHash "$work/RenderOffscreen-Combat.csv").Hash) { throw 'Combat trace changed' }
& "$ue/Binaries/Win64/UnrealEditor-Cmd.exe" $project -run=TrialCloth -NullRHI -unattended -nosound -nop4 -nopause -nosplash
if ($LASTEXITCODE) { throw 'Inspect the cloth feasibility trial' }
foreach ($config in 'Development','Shipping') {
    & "$ue/Build/BatchFiles/RunUAT.bat" BuildCookRun "-project=$project" -noP4 -platform=Win64 "-clientconfig=$config" -unattended -utf8output -map=/Engine/Maps/Entry -build -cook -stage -pak -iostore -package -archive "-archivedirectory=$work/Package$config"
    if ($LASTEXITCODE) { throw "Packaging failed for $config" }
}
$package = "$work/PackageDevelopment"
$results = "$package/Windows/AnimationTrial/Saved/Trial"
& ./Tests/RunTakeChecks.ps1 -Package $package -Providers
& ./Tests/RunTakeChecks.ps1 -Package $package -CrowdOnly -Runs 2
& ./Tests/CompareProviderRuns.ps1 -Results $results
& ./Tests/RunViewMatrix.ps1 -Package $package -Trace
& ./Tests/RunStressChecks.ps1 -Package $package -Mode Probe -Population 1000
& ./Tests/RunStressChecks.ps1 -Package $package -Mode Timings -Population 5000
& "$ue/Binaries/Win64/UnrealEditor-Cmd.exe" $project /Engine/Maps/Entry -NullRHI -unattended -nosound -nop4 -nopause -nosplash "-ExtendedAnimationTrace=$results/StandaloneTrace.csv" '-ExecCmds=Automation RunTests UnrealExtendedAnimation.Editor.RuntimeTrace;Quit' '-TestExit=Automation Test Queue Empty'
& ./Tests/RunTrial.ps1 -Package "$work/PackageDevelopment" -Elbow
& ./Tests/RunTrial.ps1 -Package "$work/PackageDevelopment" -Capture
& ./Tests/RunTrial.ps1 -Package "$work/PackageDevelopment" -Sweep -Runs 2
& ./Tests/CompareTrials.ps1 -Results "$work/PackageDevelopment/Windows/AnimationTrial/Saved/Trial"
$shipResults = "$work/PackageShipping/Windows/AnimationTrial/Saved/Trial"
foreach ($actors in 1000,5000) {
    & ./Tests/RunStressChecks.ps1 -Package "$work/PackageShipping" -Shipping -Mode Baseline -Population $actors -Runs 2
    & ./Tests/CompareSelector.ps1 -Results "$shipResults/Baseline-$actors"
    & ./Tests/RunStressChecks.ps1 -Package "$work/PackageShipping" -Shipping -Mode Stress -Population $actors
    & ./Tests/CompareSelector.ps1 -Results "$shipResults/Stress-$actors"
}
& ./Tests/RunTakeChecks.ps1 -Package "$work/PackageShipping" -Shipping -Providers -Runs 2
& ./Tests/CompareProviderRuns.ps1 -Results $shipResults
foreach ($mode in 'NullRHI','RenderOffscreen') {
    $render = @()
    if ($mode -eq 'RenderOffscreen') { $render = @('-AllowCommandletRendering','-d3d12') }
    & "$ue/Binaries/Win64/UnrealEditor-Cmd.exe" $project -run=EAnimStudy -ExtendedAnimationChecks "-ExtendedAnimationTrace=$shipResults/StandaloneTrace.csv" "-$mode" @render -unattended -nosound -nop4 -nopause -nosplash
    if ($LASTEXITCODE) { throw "Commandlet tests failed for $mode" }
}
```

Inspect `Saved/Trial` in the packaged project. Capture mode saves three screenshots separately from the timing runs. The benchmark uses 240 updates and discards the first 30 for the summary. Frame CSVs retain all samples. The command hash compares workload inputs. Event parity and GPU history require separate checks. A single camera covers the cell. The cut occurs at frame 120 and the solo teleport at 180.

## Reading a crowd capture

`RunStressChecks.ps1 -Mode WarmPairs -Runs 2 -PrimeViews` renders at least 240 initial views before advancing either trial clock. This mode records preparation separately and keeps the original command ticks and measured window. Use `-RecordLoad` to log one pre-launch sample without waiting for an idle GPU and `VerifyDevice.ps1 -RequireLoadSample -RequirePrimedPairs` to check the retained results. Priming cannot be used in the attack sweep or storage trial. In Development, the optional `QueueWorkSpan` interval covers the first to last paired work timestamp in an RHI frame on one queue, including gaps. Unpaired intervals are omitted.

Run measurement pairs serially, after builds and asset compilation finish. The baseline compares an instanced vertex texture with exact direct, exact shared and automatically selected palettes on the same loop. The texture contains final vertex samples of one clip. It cannot reproduce layered attacks. Use the shared palette path as the fixed reference for the synchronized attacks. At frame 93 the selected actors start a reach. At 120 half cancel just before contact, the camera reverses and an empty page pool takes over. The resident bank stays available for the miss. Compare the per-frame command, step and contact traces separately from frame cost. Retirement frames after 239 only collect GPU stamps and drain reads.

`-TrialSelector` opts into a calibration experiment. A topology or availability change invalidates the observations. Each stable workload starts with forced direct and shared probes. Three subsequent observation frames still render directly. Only then may the selector apply a measured plan. A missing profile falls back to direct. The trial uses whole-frame observations, which cannot certify the animation budgets in [Target.md](Tests/Target.md). On UE 5.6 Development builds with RHI breadcrumbs, `-TrialGPUTimings` records inclusive scopes. UE 5.8 and 5.9 no longer expose the raw event stream. Omit that flag on those versions. An explicit capture request reports that timing samples are unavailable. RHI frame numbers are separate from simulation ticks. Avoid summing nested scopes or treating a binding as proof of rasterized pixels.

For a reproducible empty-cache test, prepare a new trial name and generate the fixtures there. Append `-ddc=AnimationTrialCold` to the cook invocation. The sample's isolated filesystem graph writes to `Saved/TrialColdDDC` inside that copy. This isolates Unreal's derived data. The operating system and graphics driver keep their own caches. Use `-WaitForUATMutex` to queue a second package while the cook is running.

## Versioning and rollback

This is the first experimental schema. A synthetic v0 source can be upgraded transactionally. `Editor.SourceUpgradeRollback` checks that migration and undo. `Editor.BlueprintUpgrade` compiles and executes Play and Pause nodes. Neither test verifies an older shipped binary. Keep a copy of the project descriptor, source assets, cooked content, plugin revisions and previous working executable together. Use Save As before changing authoring data. Reimport into new assets after a layout change, rebuild visual pages, validate all references and recook together. Discard measurements when device, shader, pass, rig or workload changes. Treat rejected manifests as a reason to rebuild from source.

To roll back, switch consumers to their original presentation, close Unreal, restore the matching project descriptor and content, remove trial-only module references and rebuild. Restore a deployed package as a complete unit. Do not mix a previous executable with new cooked assets. No trial step requires changing an existing skeleton, installing a global engine plugin or replacing gameplay systems.
