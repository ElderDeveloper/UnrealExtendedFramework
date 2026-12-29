# Extended Animation editor

## Standalone editor

Choose **Extended Framework → Animation → Animation Studio** in the Level Editor. The tab can dock or float. All 20 screens use native Slate widgets and Unreal assets. Edits in Slate go directly to the open Unreal asset. The [offline prototype](ExtendedAnimationEditor.html) uses sample data and saves drafts in your browser.

### Open or create an asset

1. Enable Unreal Extended Foundation and Unreal Extended Animation, rebuild the editor target and restart the editor. The editor module loads at `PostEngineInit`.
2. Select a Motion Program, Motion Bank, Rig Binding, Animation Part or Quality Profile in the Content Browser, then open the tab. It opens a compatible selection or tries your last saved asset path. Choose **Open or create an asset** beside the title, or press **Ctrl+O**, for the picker. **Validation** and **Project settings** also work without an asset.
3. To try a linked set, choose **Character template** in the picker and give the new program a package name. The editor creates a real program, rig, bank and part. Choose **Save All** to keep the set. For an empty asset, select one of the five asset types. The Content Browser’s Motion Program editor also offers a **Mechanism template**.
4. Press **Space** and drag the timeline ruler. In the character template, scrub to 0.45 seconds to inspect the masked arm action. Choose **Ctrl+K** to switch screens. A Motion Program exposes its linked bank, rig and profile. Open an Animation Part to edit its sections.

The footer’s **Checklist** opens the current screen’s review steps, linked source, compile status and unsaved changes. Use **Validation** to inspect diagnostics. When the plugin includes the HTML file, **Open prototype** in the checklist or Slate guide opens the matching screen in your browser.

### Atlas starter

In **Extended Framework → Animation → Animation Studio**, press **Ctrl+O**, choose **Atlas template** and name the new Motion Program. Use **Ctrl+S** and keep all seven packages selected to save the program, rig, bank, armor, quality profile, material and palette together. The picker creates uniquely named siblings beside the new program. Opening the tab alone creates no content.

On **Rig binding** or **Parts & materials**, select **Bind pose** to switch between the rest pose and the current frame. Starting playback returns to the animated pose. In **Parts & materials**, hide individual sections or unequip a slot while inspecting the result. **Show all** restores preview visibility. These controls leave the mesh data untouched. Material changes on a linked section edit the part asset, so include it when saving.

On **Rig binding**, the first visit selects a role with an attachment when possible. Choose its socket to edit the local X offset and yaw, or open **Edit socket** for all three position axes. On **Motion bank**, the take list scrolls independently of the packed texture planes. Select a sample on either plane to seek to that key. The readout shows the actual page and row. Select a marker to edit its source time. **Edit markers** contains the ID, kind, add and remove controls. A marker that a scene role hands over on cannot be removed.

On compatible parts, **Accent** takes a six-digit sRGB value and **Roughness** controls the surface response. The material must expose the vector parameter `EAnim Accent` and scalar parameter `EAnim Roughness`. Editing those fields previews the selected section. The **Shared accent** swatches preview Copper, Marine or Amber on loaded sections that use the same material. **Reset finish** discards the preview. **Save variant** creates a material instance and assigns it to the section. Save the new instance and the part together.

Open **State graph**, play or seek to **640 ms** and select **Strike**. Atlas has 19 joints and nine baked takes. The five combat states run over a looping stance. Aim and forward motion use the **Aim input** and **Speed** inputs. The seven layers show every composition mode. Raise **Grip target** to put the right arm back on its guard after the aim offset, and **Final hand** to lock it there. With all four at 0 the combat pose stays as authored. The combat states have minimum holds, and **Evade** can break the strike only in its first 260 ms. On **Joint masks**, use **Weights** to see how the selected mask affects the skinned mesh. Each vertex combines the contributions from its bound joints. Toggle **Weights** again to see the original materials.

Use **Transition**, Shift-drag between states or **Add transition** in Details to edit a transition’s source, destination and trigger before committing. **New rule** opens the same dialog from the table. Press **Enter** in **Trigger** to create the rule. **Ctrl+D** on a rule starts a copy and checks for a duplicate trigger. Details lists only the states of the rule’s group, and refuses an empty trigger or a second identical transition. New states inherit the selected group and use a playable take. A renamed state keeps its place on the graph. **Undo** also reverts a dragged state and **Arrange**.

Under **Timing · source ms**, **Open** and **Close** limit a rule to a part of its source take. The close time is excluded, and 0 in **Close** keeps the rule open to the end. The **Window · ms** column and the **Trace** column show the result at the playhead: **Min hold**, **Too early**, **Expired**, **Guard failed** or **Eligible**. **Min hold · ms** on a state keeps it playing for at least that long in world time, whatever its play rate. With the **Queue** policy an early request waits for the hold and the window. A **ForceStop** rule ignores the hold. The **Overlay** policy plays the target once on top while the source keeps its time. Give that target an additive layer, or a mask that shares no joint with the source. The editor refuses the policy until then and names the shared joint.

**Blend · ms** and **Curve** belong to one transition. **Inertial** keeps the speed of the old pose and eases it out. **Linear** and **SmoothStep** fade the difference between the poses. 0 cuts. A new transition starts with the blend of another rule into the same state.

**Add** and **Ctrl+D** fill in the bindings a record needs to compile: a cue at the playhead, a contact target or body on a free joint, an optional role without a claim. The new row starts with its name selected. A new take asks for a source and a new cloth binding asks for a grid first. Joints and sections come from the source mesh, so only **Reimport** changes them. On **Layer stack** the rows follow playback order: base, override, additive, correction, then protect layers, each by priority. **Move up** and **Move down** change the priority within one mode. Use **Composition** to change the mode.

Use the arrow keys to step through source samples. Right-click the timeline for cue and trigger actions. On **Action timeline**, select a local cue and clear **Enabled** to suppress its boundaries, triggers and claims. The cue stays editable and must still reference a valid state and time range. **Cue routing** contains its state, trigger, claim and mandatory flag. Set **World · ms** to seek the local preview and inspect the selected source clock. Dragging a cue snaps to 10 ms increments in world time. Hold **Shift** for finer adjustments.

**Context scenes** and **Network replay** sample separate offer and receive takes. The paired ruler uses the longest participating take. In a new Atlas program both clips run for 800 ms. The two sockets meet at the **Grab** marker at 450 ms. Scrub across that marker to inspect the owner change. Under **Shared markers**, set **Branch** to **Cancel** and choose a time, or press one of the three times around the beat. The scene stops there, and a cancellation on the beat wins over the transfer. **Continue** clears it. Ranged events on the giver’s take define shared phases and those on the second take define its intervals. Edit these markers in **Motion bank**. **Face & morphs** applies the jaw, smile, blink and gaze channels to a resting body by default. Toggle **Solo face** to see the same channels during the full motion. Compare the selected curve with another channel or display all of them. Silent gaps separate speech intervals. Drag an interval or its boundary to retime local keys. Curves linked to another asset remain read-only here.

**Cloth** shows the cape’s simulated control mesh. New Atlas programs have an eight-column, six-row cape with four pins. Drag across points to paint pins. **Solo cloth** holds the body at rest while the solver runs. Adjust wind to preview acceleration along the negative X axis, or turn off **Solo cloth** to see the moving attachment points. For an empty garment, set its dimensions and use **Create grid** to generate a control mesh with a pinned top edge. Turn on the skeleton overlay to see seams and pins. A rendered garment in a game also needs a surface mapping.

**Quality profile** and **Crowd profiler** share a local CPU workload. A compatible unpinned program starts an initial measurement when you open a profiler. Choose the frame rate and population, then press **Run CPU test** to measure again. It evaluates five frames from the local playhead using Direct, Shared and Hybrid CPU evaluation, checks the resulting poses and displays median timings. The recommendation considers private-pose demand and the frame budget. Select a strategy row to inspect its measurements without overriding the recommendation. **Crowd profiler** compares Direct against Hybrid or Shared and can switch to editor frame history. Use **Cancel test** to stop a run. The test measures pose evaluation only. It spawns no actors and does not measure GPU work.

**Crowd profiler** can show editor frame counters until you attach a PIE surface. These counters include other work in the editor. Crowd and Quality share the local population settings. The CPU trial evaluates that workload independently of the live counters. Before recording, **Replay & compare** evaluates a fresh pose against the shared pose cache at the current playhead. Record a game instance to inspect its replay or rendering statistics. The optional replay fault test modifies a copy of the capture. The **Character template** remains available separately.

The Atlas changes apply to newly created templates. Existing programs retain their authored rigs, clips and materials.

### Studio lighting and review

For compatible armor, the studio can relight the rendered surface in camera space. The key, rim and highlights follow the view and use the actual surface normals, material color and roughness. Open **Preview rig** and choose **Use standard material lighting** to inspect the regular lit result. The preview uses standard lighting while inspecting a material override, showing bones, pinning live playback or using a renderer without the required deferred buffers.

On **Joint masks**, expand the current hierarchy or use search to reveal a folded branch. The layer links lead to the program records that consume this mask. On **Cloth**, the collision list edits the selected garment’s spheres. On **Ragdoll & recovery**, the phase controls seek to recorded frames from the impact and sweep. The Atlas armor has 11 bodies: a box pelvis, a sphere head, and capsules for the torso and limbs. For the starting pose the sequence samples the first **Impact stance** marker in the motion bank. The new Atlas template places it 300 ms into **Impact_Brace**. Open **Impact pose** to choose the bind pose or jump to the source take and move the marker. Programs without this marker keep the bind pose.

When a recording is available, **Replay & compare** uses sample indices on its ruler. Repeated timestamps and playback seeks stay distinct. On **Renderer & pages**, choose the recording to review only observations with a surface packet. Drag to select a sample or use Home, End and the arrow keys. Reviewing a sample leaves the live actor untouched.

### Project settings

Choose **Default quality profile** to open the asset picker. New Studio programs without a profile inherit it. An Atlas template still has its own linked profile. **Default target** sets the target for validation evidence. This leaves the running graphics API unchanged. **Integration preview** checks optional plugin and module availability without installing or enabling anything. **Separate server payload** reports the loading policy declared on the part and page classes.

**Open diagnostics on failure** sends an unsuccessful **Compile** or **Ctrl+Enter** to the current document checks. Background edits stay on the current screen. Expand **Playback limits** for instance, queue and history controls. Choose **Save defaults** to persist the settings in `Config/DefaultGame.ini` or **Revert defaults** to restore the values from before the pending edits.

### Edit and save

Select a record, edit its Details, then compile with **Ctrl+Enter**. Record changes use Unreal transactions. **Ctrl+D** duplicates a record and **Delete** checks references, offers available replacements and asks for confirmation. Layers, masks, inputs and takes in use need a replacement first. **Remove dependent links** appears where a link may stay empty, such as a role’s socket. Both keys act only on screens that list the records. Renaming a take, socket or rig role also updates the other programs and banks that name it, and **Ctrl+S** saves them with this document. **Ctrl+Z** undoes and **Ctrl+Y** or **Ctrl+Shift+Z** redoes. **B** toggles the skeleton and **F** enlarges the preview. While the graph has the keyboard, **F** fits the graph. Use **Escape** to leave an overlay. **Home** and **End** seek to the preview bounds. **Left** and **Right** step by 1/30 second. The timeline step controls use the selected take's sample interval when available.

**Ctrl+S** saves dirty packages tracked by the tab and checks their file revisions. If another tool changed an asset on disk, reload it or use **Ctrl+Shift+S** to save a copy of the active asset. **Diff** compares the active asset with its snapshot on open or save. Save linked assets together before switching programs. Project defaults use their own **Save defaults** command. PIE captures stay in memory until cleared or the document changes. Export any capture you need to keep.

## Screen map

| Screen | Source | Controls and readings |
| --- | --- | --- |
| Rig binding | Rig Binding | Inspect roles, sockets, joint hierarchy, rest transforms and missing bindings. |
| Motion bank | Motion Bank | Choose takes, inspect source and key data, reimport a take or bake the bank. **Rebuild** marks a take whose source or settings changed after its bake. |
| Parts & materials | Motion Bank or Animation Part | Check part references and rig compatibility. Use **Edit sections** to open a linked part. |
| State graph | Motion Program | Drag states to arrange them, Shift-drag to connect them or choose **Transition** and pick endpoints. Pan on the background, zoom with the wheel and press **F** over the graph to fit. Layout is per user. |
| Transition rules | Motion Program | Inspect guards and time windows, trigger a selected rule and add a cue at the playhead. |
| Layer stack | Motion Program | Inspect composition mode, priority, clip sources and weights. Mute a layer or open its mask. |
| Joint masks | Motion Program and rig | Drag a weight bar to paint a joint. Fill, feather, mirror or exclude a chain in Details. |
| Action timeline | Motion Program | Scrub, select a block, drag editable cues or window edges and issue preview triggers. |
| IK & warping | Motion Program and rig | Compare the source and constrained paths, move the target on the plot or reset it to the saved position. **Test obstruction** blocks the mover and reports the residual. |
| Context scenes | Motion Program | Inspect role bindings and claims, admit or omit optional roles, seek to a beat and test a cancellation. |
| Network replay | Motion Program with scene roles, or PIE traffic | Test a local transfer, inspect packet ownership or replay captured updates through the wire codec. |
| Ragdoll & recovery | Motion Program, optional PIE actor | Inspect collision shapes and limits. Test a local Chaos impact or apply an impulse to a pinned actor. |
| Face & morphs | Motion Program | Inspect authored curves, head and semantic mappings, current weights and input age. Send preview input when unpinned. |
| Cloth | Motion Program and rig | Toggle pins on rest vertices, pin the top row or clear pins. |
| Quality profile | Quality Profile or Motion Program | Bind a profile, edit thread, GPU, upload and residency limits and output tolerances. Compare captured CPU p95 and available contact and age measurements. |
| Crowd profiler | Motion Program or PIE surface | Trace packet packing on one surface and compare direct and shared CPU evaluation of actual handles in the world. |
| Replay & compare | Local program or pinned PIE handle | Arm a capture, compare direct, shared and adaptive evaluations, inspect the first mismatch and export JSON. |
| Renderer & pages | Motion Bank or PIE surface | Select a take and inspect baked key addresses. **Page miss** holds the last pose while the clock advances. A traced surface provides pass epochs, revisions, uploads, resident pages and fence counters. |
| Validation | Asset Registry or current asset | Choose **Run checks** or **Current**, filter errors and select a result to open its source. Packaged and server checks require separate runs. |
| Project settings | Extended Animation project defaults | Set queue, instance and trace limits. **Save defaults** writes `Config/DefaultGame.ini`. Module load phases and plugin dependencies come from the installed descriptor. |

## Preview a handoff

The first two admitted roles are giver and receiver. Reorder roles with **Earlier** and **Later**. Set each role's state, source beat, anchor, claim and socket in Details. A named common marker must occur at each assigned beat. The first role's beat defines transfer time. Select that role and choose **Go to beat** to scrub directly there. The preview computes placement once at each source beat, retaining arm movement and extracted travel during approach and withdrawal.

In the dedicated Motion Program toolkit, use the offered variant field to try a different participant. Clear the field to restore the authored variant. A conflicting claim, missing required mapping or wrong supplied variant blocks admission. With two handoff sockets assigned, the preview rejects a gap above the quality profile's distance or angle tolerance. This check assumes a common contact frame. Without both sockets the report explicitly leaves contact unchecked.

The viewport uses the program's single rig and bank for all participants. Teal identifies the owner, orange the other participants, and yellow the attachment axes. To show a carried prop once, give its part section the same ID as the socket on both handoff roles. The template uses `tool`. The viewport filters matching sections from transient copies for the other participants. The source mesh stays unchanged. Distinct sockets or unmatched section IDs retain the ordinary full mesh on each role. This preview does not resolve separate banks per actor, arbitrary rigid prop assets or independent grip offsets.

**RolePreview** tests admission, mismatch diagnostics, ownership on either side of the beat, a moving approach, aligned sockets, the transient section filter and both real surface packet paths. Verify the shaded viewport with a renderer.

## Capture and diagnostics

### Test a local preview

- In **Ragdoll & recovery**, a program without bodies shows proposed boxes fitted to the longest outgoing rest segment at each joint. Use the bone overlay to check the bodies and pivots. **Shape** changes a body to a capsule or a sphere of about the same volume. **Collision** holds its size. **Fit bodies** adds the proposals in one undoable change. Review the estimated masses, collision profiles, pivots and extents before saving.
- For programs with fitted bodies, **Impact sequence** samples a separate Chaos simulation at 60 Hz. Scrub across the impact at 400 ms and the recovery sweep at 1100 ms. The recorded poses preserve blocked recovery. Changing impact settings rebuilds the recording.
- Turn off **Impact sequence** to work from the current animation pose. Select a body and choose **Partial** or **Full body**. **Impact** applies a +X impulse in a separate Chaos preview world. A partial hit on the root goes to its first constrained child. The mover retains the root. After 700 ms the preview tests capsule clearance and blends back to the selected pose over 500 ms. Enable **Blocked sweep** to place an obstacle in the sweep, then clear it to retry. Scrub or change screens to end the preview. When a PIE actor is pinned, Impact affects that actor and the host controls recovery.
- In **Replay & compare**, choose **Capture preview** to record and compare the compiled motion program on a temporary editor-world handle. This captures CPU poses, triggers and scalar inputs up to 60 seconds and 120 commands. Use PIE for longer runs, facial commands and live surface data.
- **Network replay** can exercise local role transfer and replica decoding. **Branch** continues or cancels the scene at a chosen time. **Fault** delays, drops, repeats or reorders updates. **Late join** gives an observer one baseline of the running scene. **Slot reuse** starts a new life in the slot of an ended scene and sends a late update of the old one. **Role loss** removes the giver on the host. This checks the program and the codec. Measure transport latency and loss in a real network session.
- In **Crowd profiler**, set **Preview poses** and choose **Compare preview** to compare local CPU evaluation strategies at the playhead. Live surface traces require PIE.

### Connect a game instance

The dockable tools read live data from Play In Editor (PIE). A preview running inside the editor tab does not create a PIE playback handle. Start a game in the same editor process. Bind an **EAnim Playback** component to a compatible program and assign its **EAnim Surface** for rendering diagnostics. The tools can also inspect program-driven handles and batch surfaces.

### Record a play

1. In **Replay & compare**, choose **Pin next** to cycle through compatible PIE handles. Match the world, slot and generation. A pin follows the runtime clock and disables local playback controls.
2. For pass observations, select the matching surface in **Renderer & pages**, enable **Trace passes** and let the visible surface render. Return to **Replay & compare**.
3. Choose **Capture**. Start a new play on that same handle in the game. If Auto Play was already running, the recorder waits for the next play. Arming freezes copies of the program, profile, rig and bank. Recording includes steps, inputs, triggers, seeks, parallel tracks, root motion, windows, claims and dispatched events. It stops at a new token, 1,800 samples or 64 MiB of retained poses. Slot reuse starts a new generation.
4. Choose **Stop and compare**. The editor times two synchronized copies with direct evaluation and exact sharing. A separate adaptive playback follows the CPU scheduler's choice. Each path is compared with captured signals and poses. Select the first divergence or scrub the recorded samples to inspect details. A budget deficit can occur even when the poses match.
5. Choose **Export fixture** to run comparison and write a JSON stream under `Saved/ExtendedAnimation`. Retain the source assets with the exported rig signature, take keys and schema version. Inspect `firstDivergence` and `firstDifference` first. The file contains commands, expected outputs, scheduler decisions, contact distances and available surface observations. External face packets, physics, equipment and hardware timings cannot be reconstructed from those commands alone. **Unpin** clears the capture.

### Profile a live surface

In **Crowd profiler**, choose **Next surface** to cycle through registered PIE surfaces. The graph samples packing CPU time for up to 240 observed packet revisions on one surface. **Freeze** pauses the trace. **Compare PIE handles** evaluates the bound handles in the selected world once per CPU strategy without advancing them. This measurement covers a different population from the selected surface. The quality screen's p95 values come from the paired replay measurements. Neither measurement qualifies a device or changes scheduler calibration.

In **Renderer & pages**, choose **Trace passes** and then **Read now** for a snapshot of the latest 16 retained pass records. Page counters belong to the shared world pool. Tracing adds diagnostic render copies. **Detach trace** releases tracing enabled by this session.

On a connected surface the next callback observes the preceding presentation. The export associates revisions with their recorded CPU step, includes CPU packing time, upload and palette bytes, page counts and fallback flags. `observedPoseAgeMs` measures wall time from the originating step to observation, including pauses while the same packet is held. Shader records include the view, shader, previous and current epochs and revisions. `poseAgeFrames` uses the pass epoch and the step frame of the matching packet. Unknown ages are omitted. Trace records arrive asynchronously, up to 128 per observation, so the last frame can be incomplete. GPU execution time requires a separate profiler.

Confirm target visuals, hardware cost, source-control workflow and full game input routing interactively before release.

### Record network updates

Open **Network replay** and choose **Record PIE** before the game admits a scene. Keep this screen open while the game calls `FEAnimScene` or `FEAnimReplica` on the game thread. The tab observes up to 1,024 in-process updates. A playback component alone produces no network snapshots. The project supplies transport, persistent identities and authority checks.

Choose **Stop** and select a packet. **Replay through packet** encodes and decodes the captured stream for that entity and endpoint and applies it to an isolated replica. **Replay without last** omits the selected final update. Start with a baseline for reliable reconstruction. The program preview uses the open asset. The packet list records delivery decisions and animation ownership, without measuring network latency or reproducing speculative mover state.

## Content Browser asset editors

Opening an individual asset from the Content Browser launches its dedicated toolkit. The commands below apply to those editors. Both the dockable tab and the toolkit edit the same Unreal assets.

### First preview

Enable Unreal Extended Foundation and Unreal Extended Animation, then restart the editor. Create a **Motion Program** in the Content Browser under **Animation → Extended Animation**. Open it and choose **Character template** or **Mechanism template** on a blank program. Each creates a rig, bank and part alongside the program. Choose **Save All** to keep the set.

Press **Play / Pause**. The character plays a loop and a masked arm action. Scrub to 0.45 seconds to inspect the tool claim. Press **Hit** to restart the arm action. Use **Clear commands** before replaying just the authored cues. The mechanism has one take, a lever and a tool socket.

For an existing character, create **Rig Binding**, assign **Source Mesh**, then **Reimport**. In **Motion Bank**, assign the rig, add takes, select a source sequence for each and **Reimport**. In **Animation Part**, assign the same rig, a source mesh and LOD and **Reimport**. Assign the part in the bank's **Parts & materials** list. In a new program assign the bank and use **Starter from bank**. This builds one state per take and connects successive states with the trigger `Next`. Choose a transition and press **Trigger now**.

### Authoring

Select a list on the left, then a record. Details edits that record and the owning asset's common settings. The text field below the list renames the ID. Filters match displayed values. **Earlier** and **Later** move a record without changing its ID. **Ctrl+D** duplicates and **Delete** previews removal. Enter another existing ID in **Replacement ID** to move references before removal. Removing a state without a replacement also deletes incident transitions and cues. Clearing Required allows deletion of a protected role.

**Ctrl+Z** and **Ctrl+Y** undo and redo. **Tab** moves between focusable fields. **Ctrl+S** saves the asset. **Save As** makes a copy. **Diff** compares the current draft with its snapshot on open or toolkit save. **Restore** copies that snapshot back as an undoable edit. A changed file timestamp at toolkit save offers a separate copy. Unreal's global Save All and external source-control operations have their own behavior. Save linked assets together after reassignment.

**Compile** validates and snapshots the draft. A failure keeps the previous compiled preview. **Go to issue** checks the upstream asset and selects the reported source ID, including a required rig role whose ID matches a joint. Fix required mappings at their source, then compile the program again. To reuse a program with another rig, use **Save As**, assign a compatible bank, and repair missing take, joint, mask and socket names. Joint indices, embedded geometry, and rig signatures must agree with the new bake.

### Source upgrade and rollback

The editor supports a synthetic pre-release v0 fixture. It has no explicit compatibility tags and may omit the entry state and same-name clip assignments. On that source, **Upgrade source** stages a copy, fills missing links and checks the rig, bank, program and compatibility versions. A valid result commits as a single edit. Review **Diff** before saving. **Undo** returns to the v0 draft. A failed upgrade leaves the source unchanged.

For a release rollback, restore the matching plugin binary, configuration and source assets together from the previous revision, then rebuild and cook that revision. Keep the original content until the new build has passed its tests. The upgrade command refuses cooked packages and unknown schemas. Rebuild motion indices after a bake and repeat hardware measurements after device, rig, shader or pass changes. The synthetic test covers in-editor source rollback. Deployment rollback requires its own archived build and matching content.

## Native checks

Run `Automation RunTests UnrealExtendedAnimation.Editor` in the editor. For command-line runs, use `UnrealEditor-Cmd.exe YourProject.uproject -unattended -nop4 -RenderOffScreen -ExecCmds="Automation RunTests UnrealExtendedAnimation.Editor;Quit" -TestExit="Automation Test Queue Empty"`. Use `-NullRHI` for CPU checks. The workspace construction test requires a renderer.

The [visual comparison instructions](Tests/Studio/README.md) cover the opt-in **StudioCapture** test and offline comparison against the prototype. **StudioTransport** checks the authority and replica observations, including a stale duplicate after a wire round trip. A real networked game still requires a project transport.

The suite includes record edits and undo, linked take replacement, required-role diagnostics, pin rebinding, snapshot recovery, a changed file timestamp, independent package save and reload, transfer to a rebaked rig with a longer arm, command replay across handle reuse and provider previews. **PinnedReplay** exercises a real subsystem and surface packet packer without a scene proxy. It checks the JSON stream, two parallel tracks, triggered entry events, contact measurements, claims, windows, packet observations and injected state and joint faults. For live pass verification, trace a visible PIE component for several steps and check the exported surface passes against the live view keys and revisions. The workspace test constructs the five editors, runs a Slate prepass and checks graph connections. NativeInput routes a timeline drag through the Slate widget and exercises keyboard input, Tab and the shared pre-command commit in a virtual window. Run NativeInput and Workspace with a renderer. The standalone comparison uses `-run=EAnimStudy -ExtendedAnimationChecks -ExtendedAnimationTrace=<path-to-StandaloneTrace.csv>`. The [follow-up study](Tests/Evidence/Followup/README.md) records the matched Shipping trace. Operating-system mouse capture, file dialogs and a real source-control checkout still need interactive checks.

**SourceUpgradeRollback** serializes the synthetic v0 fixture, checks rejected drafts, migrates valid source, undoes and redoes the change, and probes stale clip and rig indices. **BlueprintUpgrade** builds a transient actor Blueprint with Play and Pause nodes, reconstructs the token and state pins after migration, compiles the graph and exercises the generated function in a temporary world.
