# Extended Animation editor

## First preview

Enable Unreal Extended Foundation and Unreal Extended Animation, then restart the editor. Create a **Motion Program** in the Content Browser under **Animation → Extended Animation**. Open it and choose **Character template** or **Mechanism template** on a blank program. Each creates a rig, bank and part alongside the program. Choose **Save All** to keep the set.

Press **Play / Pause**. The character plays a loop and a masked arm action. Scrub to 0.45 seconds to inspect the tool claim. Press **Hit** to restart the arm action. Use **Clear commands** before replaying just the authored cues. The mechanism has one take, a lever and a tool socket.

For an existing character, create **Rig Binding**, assign **Source Mesh**, then **Reimport**. In **Motion Bank**, assign the rig, add takes, select a source sequence for each and **Reimport**. In **Animation Part**, assign the same rig, a source mesh and LOD and **Reimport**. Assign the part in the bank's **Parts & materials** list. In a new program assign the bank and use **Starter from bank**. This builds one state per take and connects successive states with the trigger `Next`. Choose a transition and press **Trigger now**.

## Authoring

Select a list on the left, then a record. Details edits that record and the owning asset's common settings. The text field below the list renames the ID. Filters match displayed values. **Earlier** and **Later** move a record without changing its ID. **Ctrl+D** duplicates and **Delete** previews removal. Enter another existing ID in **Replacement ID** to move references before removal. Removing a state without a replacement also deletes incident transitions and cues. Clearing Required allows deletion of a protected role.

**Ctrl+Z** and **Ctrl+Y** undo and redo. **Tab** moves between focusable fields. **Ctrl+S** saves the asset. **Save As** makes a copy. **Diff** compares the current draft with its snapshot on open or toolkit save. **Restore** copies that snapshot back as an undoable edit. A changed file timestamp at toolkit save offers a separate copy. Unreal's global Save All and external source-control operations have their own behavior. Save linked assets together after reassignment.

**Compile** validates and snapshots the draft. A failure keeps the previous compiled preview. **Go to issue** checks the upstream asset and selects the reported source ID, including a required rig role whose ID matches a joint. Fix required mappings at their source, then compile the program again. To reuse a program with another rig, use **Save As**, assign a compatible bank, and repair missing take, joint, mask and socket names. Joint indices, embedded geometry, and rig signatures must agree with the new bake.

## Source upgrade and rollback

The editor supports a synthetic pre-release v0 fixture. It has no explicit compatibility tags and may omit the entry state and same-name clip assignments. On that source, **Upgrade source** stages a copy, fills missing links and checks the rig, bank, program and compatibility versions. A valid result commits as a single edit. Review **Diff** before saving. **Undo** returns to the v0 draft. A failed upgrade leaves the source unchanged.

For a release rollback, restore the matching plugin binary, configuration and source assets together from the previous revision, then rebuild and cook that revision. Keep the original content until the new build has passed its tests. The upgrade command refuses cooked packages and unknown schemas. Rebuild motion indices after a bake and repeat hardware measurements after device, rig, shader or pass changes. The synthetic test covers in-editor source rollback. Deployment rollback requires its own archived build and matching content.

## Screen map

| View | Where to work | What to inspect |
| --- | --- | --- |
| Rig binding | Rig Binding → Joints, Rig roles, Sockets | Parent order, rest transforms, required mappings, mirror pairs and attachment frames |
| Motion bank | Motion Bank → Takes | Crop, loop, root policy, presence, timing, source and key addresses |
| Parts and materials | Motion Bank → Parts & materials, Animation Part → Sections | Part references, LOD, section materials and mirrored geometry |
| State graph | Motion Program → State graph | Drag a state output to another input to add a rule. Select a state and choose Make entry. Node positions stay in per-user editor settings. |
| Transition rules | Motion Program → Transition rules, Inputs, Groups | Endpoints, triggers, guard input, threshold, priority, interruption policy and request expiry. Submit a preview value in Inputs and inspect the winning rule or guard failure. |
| Layers | Motion Program → Layer stack | Priority, mute, additive mode, weight and mask |
| Joint masks | Motion Program → Joint masks | Select a chain and paint, feather, exclude or mirror it through reciprocal rig mappings. The inspector shows translation, rotation and scale presence, layer weights, additive basis, descendants, compiled readers and writers and the first private operation. |
| Timeline | Action timeline and bottom lanes | Drag a cue or window endpoint in source seconds. The ruler scrubs world seconds. Select a rule and choose Cue at playhead to add a trigger. Bank markers are edited on the bank. |
| IK and warping | Motion Program → IK & warping | Choose a constraint, then Probe warp or Probe blocked. Orange shows requested travel, teal shows accepted travel and yellow joins the two. Inspect axis weights, exhausted correction budget and residuals. First residual selects the constraint and seeks to the first sample exceeding the contact tolerance. The isolated take uses a synthetic free or stationary mover. |
| Context scenes | Motion Program → Scene roles → Preview roles | Preview the shared handoff, inspect current ownership and each root adjustment, then jump to Transfer beat. Toggle admission excludes or restores an optional role. Rebind required roles in Details. |
| Network replay | Motion Program → Network replay | Synthetic loss, late delivery and duplicate snapshots, with cancellation 1 ms before, at and 1 ms after the first role's beat |
| Physics | Motion Program → Ragdoll bodies | Root ownership, parent bindings, limits, mass and body bounds. World simulation and recovery need a live host actor. |
| Face | Motion Program → Face & morphs → Send sample | Per-head channels, semantic names, fallback curves and sampled shape weights |
| Cloth | Motion Program → Cloth | Edit pins, colliders, seams, triangle mapping, weights and teleport policy in Details. Choose Rebind vertex and select a driver to recompute an individual pin offset in rest space, including garment driver scale. One Undo restores the previous binding. |
| Quality | Quality Profile → Details | Output tolerances, game and render thread budgets, GPU, uploads and residency |
| Crowd | Quality Profile → Crowd profiler | CPU timings from a synthetic 256-copy loop over 100 frames. The candidate comparison considers CPU cost only. |
| Replay | Motion Program → Replay & compare | Direct and cold/warm shared CPU evaluation, elapsed cost and first divergence |
| Renderer and pages | Motion Bank → Build visual pages | Creates a page set and payload assets. Save All. Bank preview reports two logical addresses and interpolation. Physical GPU residency and pass ordering require a renderer capture. |
| Validation | Validation → Validate project animation assets | Check saved assets with the same native validators and open a source asset from its result. |
| Settings | Settings or Project Settings → Extended Framework | Project defaults for instance limits, request queue and trace length |

## Preview a handoff

The first two admitted roles are giver and receiver. Reorder roles with **Earlier** and **Later**. Set each role's state, source beat, anchor, claim and socket in Details. A named common marker must occur at each assigned beat. The first role's beat defines transfer time. **Transfer beat** scrubs directly there. The preview computes placement once at each source beat, retaining arm movement and extracted travel during approach and withdrawal.

Use the offered variant field to try a different participant. Clear the field to restore the authored variant. A conflicting claim, missing required mapping or wrong supplied variant blocks admission. With two handoff sockets assigned, the preview rejects a gap above the quality profile's distance or angle tolerance. This check assumes a common contact frame. Without both sockets the report explicitly leaves contact unchecked.

The viewport uses the program's single rig and bank for all participants. Teal identifies the owner, orange the other participants, and yellow the attachment axes. To show a carried prop once, give its part section the same ID as the socket on both handoff roles. The template uses `tool`. The viewport filters matching sections from transient copies for the other participants. The source mesh stays unchanged. Distinct sockets or unmatched section IDs retain the ordinary full mesh on each role. This preview does not resolve separate banks per actor, arbitrary rigid prop assets or independent grip offsets.

**RolePreview** tests admission, mismatch diagnostics, ownership on either side of the beat, a moving approach, aligned sockets, the transient section filter and both real surface packet paths. Verify the shaded viewport with a renderer.

## Capture and diagnostics

- **Hit** and **Swap** issue the triggers `Hit` and `EquipmentSwap`. The program supplies their rules. **Page miss** simulates a frozen visual while logical time continues. It does not evict a real page.
- **Replay & compare** evaluates local authored cues and preview commands at 60 Hz for up to 30 seconds. It times two synchronized copies with direct evaluation and exact sharing, including both cache population and reuse. The runtime scheduler applies the program's quality limits and switching rules to these CPU samples. Inspect predicted and selected shared frames, switches, deficits and the first rejection. This isolated preview leaves live calibration unchanged. Render thread, GPU, upload and residency costs remain unmeasured.
- **Export fixture** saves JSON under `Saved/ExtendedAnimation` with per-frame direct and shared timings, predicted and selected modes, rejection counts, inputs and expected events. Keep the corresponding assets and derived keys for reproducibility.
- In a running PIE world, **Pin next PIE** cycles through compatible handles and returns to local preview. Check the world, slot and generation. If the playback component owns a surface, enable **Trace PIE surface** before arming to collect asynchronous shader-binding observations. Toggling again, changing pins or closing the editor releases tracing enabled by this session.
- Choose **Arm PIE capture**, then start a new play on that same handle. The arm operation freezes copies of the program, profile, rig and bank. Recording follows the next token through accepted steps, input values, triggers, seeks, parallel track clocks, root motion, windows, claims and events, including entry cues emitted before a triggered step. Recording stops at a new token, 1,800 samples or 64 MiB of retained pose storage. Recycling a slot cannot continue a recording.
- Choose **Replay PIE** or **Export PIE** to finish. The scheduler times a pair of synchronized copies with direct and exact shared CPU evaluation. An independent playback follows the scheduler's selection every sample. All three paths are checked against the captured commands and poses. A divergence identifies the earliest sample and the failing state, track, event, joint or other output. A profile deficit remains visible even if the fallback pose matches.
- **Export PIE** writes a recorded command stream to `Saved/ExtendedAnimation`. Keep the source assets at the exported rig signature, take keys and schema version. Check `firstDivergence` and `firstDifference` first. Each command includes expected outputs, selected and predicted plans, rejection counts, CPU timings and the distance from each solved contact joint to its target in centimeters. **Export fixture** labels locally authored preview commands as synthetic. External face packets, physics, equipment and hardware timings cannot be reconstructed from gameplay commands alone.
- On a connected surface the next callback observes the preceding presentation. The export associates revisions with their recorded CPU step, includes CPU packing time, upload and palette bytes, page counts and fallback flags. `observedPoseAgeMs` measures wall time from the originating step to observation, including pauses while the same packet is held. Shader records include the view, shader, previous and current epochs and revisions. `poseAgeFrames` uses the pass epoch and the step frame of the matching packet. Unknown ages are omitted. Trace records arrive asynchronously, up to 128 per observation, so the last frame can be incomplete. GPU execution time requires a separate profiler.
- Confirm target visuals, hardware cost, source-control workflow and full game input routing interactively before release.

## Native checks

Run `Automation RunTests UnrealExtendedAnimation.Editor` in the editor. For command-line runs, use `UnrealEditor-Cmd.exe YourProject.uproject -unattended -nop4 -RenderOffScreen -ExecCmds="Automation RunTests UnrealExtendedAnimation.Editor;Quit" -TestExit="Automation Test Queue Empty"`. Use `-NullRHI` for CPU checks. The workspace construction test requires a renderer.

The suite includes record edits and undo, linked take replacement, required-role diagnostics, pin rebinding, snapshot recovery, a changed file timestamp, independent package save and reload, transfer to a rebaked rig with a longer arm, command replay across handle reuse and provider previews. **PinnedReplay** exercises a real subsystem and surface packet packer without a scene proxy. It checks the JSON stream, two parallel tracks, triggered entry events, contact measurements, claims, windows, packet observations and injected state and joint faults. For live pass verification, trace a visible PIE component for several steps and check the exported surface passes against the live view keys and revisions. The workspace test constructs the five editors, runs a Slate prepass and checks graph connections. NativeInput routes a timeline drag through the Slate widget and exercises keyboard input, Tab and the shared pre-command commit in a virtual window. Run NativeInput and Workspace with a renderer. The standalone comparison uses `-run=EAnimStudy -ExtendedAnimationChecks -ExtendedAnimationTrace=<path-to-StandaloneTrace.csv>`. The [follow-up study](Tests/Evidence/Followup/README.md) records the matched Shipping trace. Operating-system mouse capture, file dialogs and a real source-control checkout still need interactive checks.

**SourceUpgradeRollback** serializes the synthetic v0 fixture, checks rejected drafts, migrates valid source, undoes and redoes the change, and probes stale clip and rig indices. **BlueprintUpgrade** builds a transient actor Blueprint with Play and Pause nodes, reconstructs the token and state pins after migration, compiles the graph and exercises the generated function in a temporary world.
