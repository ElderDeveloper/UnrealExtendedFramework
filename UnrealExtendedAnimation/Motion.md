# Motion assets and reference playback

This experimental profile targets Unreal Engine 5.6.1. The [trial target](Tests/Target.md) defines acceptance limits. The measurements below cover pose sampling and functional checks. They do not establish a supported population or a release configuration.

## Import a character

1. Create a **Rig Binding**, assign a compiled skeletal mesh to **Source Mesh**, and choose **Reimport**. This copies the mesh's parent-first joint list, rest transforms and active sockets. Assign role IDs to joints. A required role must resolve. Mirror indices must be reciprocal. Reimport preserves role records, private flags and matching mirror pairs. It replaces the socket list with the source sockets.
2. Create a **Motion Bank**, assign the rig, and add one take per animation sequence. Give each take a stable ID and a source. Use sequences already retargeted to the mesh's skeleton. Choose the root policy and optional crop before reimporting. The editor stages the replacement and publishes it after every take validates. Add marker IDs and times in seconds relative to the cropped take. A negative marker end denotes an impulse. A window ends strictly after it starts.
3. Create an **Animation Part** per mesh and LOD. Choose the rig, source mesh, LOD and optional morph name in **Shape**. Reimport. Add the part as a named slot in the bank. Check the material for each imported section after reimport. Surface materials must be opaque or masked and support skeletal mesh usage. Reimport repopulates the sections from the mesh.
4. Save all assets. Create a **Motion Program** using the bank. Point a playback component at the program and its surface component. For direct playback a bank alone supplies states named after its takes. Keep referenced assets loaded for the duration of playback.

Reimport after changing source files, import settings, layout or binding. The editor does not watch external source revisions. A failed reimport keeps the last baked data. Repair or undo the invalid settings before saving. A mask, cue, role name or timing edit that leaves the sampled keys and layout intact does not need a texture rebake.

For split vertices with collapsed tangent frames the importer first uses incident triangles and UV gradients on the staged part. A valid normal with a degenerate UV gradient gets a perpendicular tangent. Check those seams visually with the target normal map. The source mesh is unchanged. A nonfinite vertex or a frame that still cannot be resolved fails validation with the source vertex index.

### Projected tracks in the opt-in consumer study

Regular imports require an explicit mesh joint for every animated track. The guard comparison alone calls `ProjectTrialTake` in a development automation build. It accepts a single transient take on the same Unreal skeleton. A terminal branch can be absent from a merged mesh only if none of the mesh joints descends from it. The study reports every omitted name, checks the retained joints against the original Unreal sequence at all baked keys and compares the grip near the strike. A mismatched retained parent, unknown source bone or failed parity check fails the comparison. The study never changes or saves a source skeleton, mesh or sequence.

## Runtime API

Include `Motion/EAnimMotion.h` from the `ExtendedAnimation` module. The minimal mechanism and the articulated character can be created in memory. The caller supplies valid objects and owns their lifetime.

```cpp
bool SampleTool(UEAnimRigBinding& Rig, UEAnimMotionBank& Bank, UEAnimPart& Part,
                FTransform& Tool, FString& Error)
{
    if (!FEAnimMotion::MakeFixture(Rig, Bank, true, Error) ||
        !FEAnimMotion::MakeFixturePart(Rig, Part, Error)) return false;
    TArray<FTransform> Local, Component;
    const FEAnimTake* Reach = Bank.FindTake(TEXT("reach"));
    return Reach && Reach->Sample(Rig, 0.45, Local)
        && FEAnimMotion::BuildComponentPose(Rig, Local, Component)
        && Rig.SocketTransform(TEXT("tool"), Component, Tool);
}
```

Use `false` for the mechanism and sample `open`. The character has a one-second `move` loop and a one-second `reach` with a contact marker at 450 ms. The tool is a rigid section weighted to its socket's joint. Both fixtures use 60 intervals and 16 rows per page to exercise page joins.

| Contract | Behavior |
| --- | --- |
| Bake | `FEAnimMotion::Bake` takes a flat array of absolute parent-local transforms in key-major order and one presence byte per joint. Rotation, translation and scale use bits 1, 2 and 4. The native sequence importer treats each authored bone track as a full transform. |
| Timing | The crop defaults to the entire sequence. One-shots include their endpoint. A loop with more than one source key must include a matching final pose. Its last interval wraps to row zero. A single key is constant. `Keys` and `Addresses` return both samples and the interpolation weight. |
| Storage | Raw RGBA16F planes hold quaternions, translations relative to rest in cm, and local scale when a scale changes. The default page height is 256. A plane holds at most 33,554,432 texels. The derived key includes exporter and layout versions, rig signature, source transforms, payload and target label. There is no persistent DDC lookup. |
| Travel | `InPlace` is the default and restores the rest root. `Visual` keeps the sampled root. `Extract` restores the rest root and stores full-precision travel from the first pose. It requires a unit-scale root. `SampleRoot` includes completed cycles. The consumer owns movement. |
| Composition | `Compose` applies an override or local additive v1, with per-joint mask and track weight. Absent channels retain the underlying pose. The additive basis defaults to rest. Rotation postmultiplies the partial reference-relative delta. Scale multiplies a positive ratio interpolated from one. |
| Limits | One root, positive scales and normalized rotations are required. The rig compiler accepts up to 16,384 joints. The direct GPU surface supports up to 512. Each vertex keeps up to 12 nonzero skin influences, normalized together across all three groups of four. Import refuses vertices that exceed the limit without discarding weights. Import also rejects native additive sequences, missing animated parents and mismatched skeletons. Convert additive sequences to absolute locals with an explicit basis. Montage and blend-space extraction are outside this importer. |

### Higher precision for rotations

The final optional argument to `FEAnimMotion::Bake` is `EEAnimRotationPacking`. The default `Nearest` retains the existing quantization and derived keys. Use `MinimizeAngularError` when the angular error of half-float keys moves a distant joint enough to affect a close-up. During the bake the encoder tries nearby scales of each unit quaternion and stores the half-float candidate that best preserves its direction. Both the CPU and the vertex factory normalize input rotations before blending. The extra work happens at bake time. The layout, bytes per key and sampling shader are unchanged. Regenerate any associated pages when the derived key changes.

```cpp
FEAnimMotion::Bake(Rig, Samples, Presence, Duration, Take, Error,
                  TEXT("RGBA16F"), EEAnimRotationPacking::MinimizeAngularError);
```

`UnrealExtendedAnimation.Motion.Bank` compares the source-key angular error for each take, checks payload sizes and verifies that a second bake reproduces both the rotation plane and derived key.

## Client pages and cook

For resident rendering use `UEAnimSurfaceComponent::Configure`. For the paged route, choose **Build visual pages** on a saved bank and **Save All**. The exporter creates a uniquely named page set and page packages in a sibling folder ending in `_Visual`. Reference the new set from content included in the client cook and call `ConfigurePaged` with the loaded set, parts and byte budget. Switch the reference after a rebuild. The exporter leaves existing packages intact.

The editor validation tab and the cook's pre-save hook share diagnostics for rigs, banks, programs, quality profiles, parts, page sets and page payloads. Source mesh and sequence fields are editor-only. The simulation bank keeps CPU samples for queries and exact fallback. Its slots reference parts softly. Page sets reference the bank and point to their visual payloads through tracked soft references. Parts and visual page assets opt out of server loading. Check staged payloads for the intended platform, especially when assigning chunks manually. Dedicated-server packaging remains unqualified.

`Motion/EAnimPages.h` exposes a game-thread pool. Use `MakeShared<FEAnimPagePool>` with a nonzero world generation. Reserve every blend and required equivalent together. The pool counts both keys, deduplicates shared pages and charges four copies of each payload for source, staging, GPU residency and draw atlas. This estimate excludes the simulation bank, allocator overhead, other render resources and any additional atlases in flight. The renderer can use an exact CPU pose while pages load. Resolve a lease only after successful upload, and release it after its last GPU read. Teardown invalidates pending publication. Simulated fault tests cannot establish physical cold-I/O latency.

After introducing 12-influence support, rebuild the plugin and recook parts and shaders together. A previously saved part keeps its original quartet and initializes both new quartets to zero. Reimport meshes that failed the earlier four-weight limit. The `UnrealExtendedAnimation.Motion.SkinWeights` test exercises 4, 5, 8, 9 and 12 active influences, zero-weight gaps and rejection of a thirteenth influence.

## Facial controls

Each program channel has a unique ID and a head. Set **Semantic** to reuse one input across different heads. An empty semantic uses the row ID. Expression, gaze, blink, speech and jaw rows can map to joint rotations, scalar parameters or one named shape per head. A bank with no face channels allocates no face history. The first configured head is the initial selection.

Use `UEAnimSubsystem::SubmitFace` with the active play token, head, positive line serial, absolute presentation time in seconds, semantic values and confidence. Supply an updated audio time after the simulation step when audio owns the clock. Increment the serial for a replacement line. Switching heads at the same serial preserves semantic inputs. A seek drops live samples and evaluates the fallback curve at the requested time. Inputs hold for 200 ms by default, then fade over 100 ms to the curve or scalar fallback. A paused token rejects new samples.

The current surface supports one shared shape name across the active parts. Material parameters are component-wide. Speech timing and semantic values come from the project. Automatic lip sync, a live capture device adapter, simultaneous independent morph shapes and close-up landmark qualification are outside the tested profile.

## Reproduce the checks

Run the named suite in a clean editor process with Foundation and Animation enabled. Use `-NullRHI` for headless testing or `-RenderOffScreen -d3d12` for the renderer. An optional absolute `-ExtendedAnimationMotionReport=<file.csv>` path records the native per-joint samples and errors.

```text
UnrealEditor-Cmd.exe YourProject.uproject -ExecCmds="Automation RunTests UnrealExtendedAnimation.Motion;Quit" -TestExit="Automation Test Queue Empty" -unattended -nopause -nop4 -NullRHI
```

On UE 5.6.1 CL 44394996, the rendered editor run passed **Bank**, **Transforms**, **MeshImport**, **SkeletalReference**, **PageLifetimes**, **FacePlayback** and **MorphLayouts**. The reference test compares standard engine playback at every key and midpoint against a fresh bake of the editor's tutorial clips. Headless and D3D12 reports matched byte for byte.

| Native sequence | Joints | Samples | Peak position error | Peak angle error |
| --- | ---: | ---: | ---: | ---: |
| Tutorial_Idle | 68 | 377 | 0.095972 cm | 0.087868° |
| Tutorial_Walk_Fwd | 68 | 111 | 0.074110 cm | 0.088483° |

**MeshImport** exercises the engine's skeletal cube. **PageLifetimes** injects a cancellation, repack, exhausted budget, corrupt payload and world teardown. **FacePlayback** checks head replacement, interruption, confidence, seek and stale lines. **MorphLayouts** compares dense and sparse CPU accumulation with 24 affected vertices out of 384. The four- and eight-shape cases repeat the same synthetic input. Their timings measure the benchmark loop alone. Run `UnrealExtendedAnimation.Render.PagedParity` and `UnrealExtendedAnimation.Render.PaletteParity` with a real renderer to check GPU output separately.
