# Placement support

Placement solves poses, checks rules, draws a preview and runs a local placement session. A player, a script or an AI can ask where an object fits and whether the rules allow it. The project owns inventory, item data, saving, networking and the effects of a successful placement.

Code: `Source/UnrealExtendedGameplay/Systems/Placement/`, editor tools in `Source/UnrealExtendedGameplayEditor/Placement/`.

## Pieces

| Layer | Types | Use it for |
| --- | --- | --- |
| Math | `EGPlacementMath`, `UEGPlacementMathLibrary` | Surface frames, spin, grid snapping, exact oriented-box tests, plane polygons, plane fitting |
| Evaluation | `EGPlacement::Evaluate / SolvePose / ValidatePose`, `UEGPlacementLibrary`, `UEGPlacementProfile`, solvers, rules | Asking where and whether, from anything: a session, a script, an AI, an editor tool |
| Spatial | `UEGPlacementRegionComponent`, `UEGPlacementAnchorComponent`, `UEGPlacementSpatialSubsystem`, `UEGPlacementAvailabilityProvider` | Placement zones, no-build zones, sockets and hooks |
| Presentation | `UEGPlacementAim_ViewTrace`, `UEGPlacementAim_AnchorPick`, `UEGPlacementPreview_Mesh`, `UEGPlacementPreview_ActorClass`, `EGPlacementDebug` | Turning a view into an intent, drawing the ghost |
| Session | `UEGPlacementSessionComponent`, `FEGPlacementMode`, `UEGPlacementCommitHandler`, `UEGPlacementCommit_SpawnActor`, `UEGPlacementCommit_MoveActor` | The place, cancel and place-again loop |
| Adapters | `UEGPlacementInputBinder`, `UEGInteraction_PlacementMove`, `UEGPlaceableDefinition`, `FEGPlacementSpecRow` | Enhanced Input, moving actors through the interaction system, data for projects without their own |
| Editor | Region and anchor visualizers, `UEGPlacementEditorLibrary`, `UEGPlaceableDefinition` **Fit Shape** buttons | Seeing zones and sockets, fitting boxes from meshes |

Nothing turns on implicitly: a profile without a solver or without rules, or a session without modes or a commit handler, answers `NotConfigured`.

## Data

- **Spec** (`FEGPlacementSpec`), per item: footprint and clearance boxes in pivot space, the contact offset (pivot to contact point along the object's up), allowed orientations, slope limit, rotation policy, grid override, tags, project data and the project's source handle. Shapes come from data; fit them ahead of time with the editor tools, never from a preview's current bounds.
- **Profile** (`UEGPlacementProfile`), per way of placing things: the solver, the ordered rules, the trace query, surface bands, grid, default slope, contact tolerance and the physical-material tag table. A data asset, or `NewObject` at runtime.
- **Intent** (`FEGPlacementIntent`), per call: a *pivot pose* (the pivot `ContactOffset` above the aimed point, up along the surface normal), an optional target, the free-position and free-rotation flags, a spin and the caller's claims.
- **Context** (`FEGPlacementContext`), per call: world, requester, ignored actors and components, scope (`Preview` or `Authority`), view location and project context data.

The result (`FEGPlacementEvaluation`) is `Valid`, `Invalid` or `Pending`, always with a pose, plus the orientation, support, anchor, reasons (gameplay tags under `Extended.Gameplay.Placement.Reason`), claim mismatches, revisions and the full working state.

## Solvers

| Solver | |
| --- | --- |
| Surface | Probes along the intent's normal; snaps across the surface and grounds again along the third grid axis; applies spin and contact offset. Floors, walls, ceilings |
| Ground conform | Probes straight down under the footprint's corners, edge midpoints and centre, fits the plane by least squares and rests the object on the highest contact. Rock floors, rubble |
| Anchor | The intent's anchor, or the nearest compatible, available anchor whose snap radius reaches the intent's pivot |
| Exact pose | The intent's pose unchanged; optionally measures the support below |

Solving is idempotent: a solved pose fed back in solves to itself. Spin is stored as a twist about the object's up in the stable grid frame (world or support), so an authority re-solving a client's pose lands on the same cell and angle.

## Rules

`SurfaceOrientation`, `Slope`, `SurfaceTags`, `Clearance` (physics overlap of oriented boxes; the support may touch only the band within `ContactTolerance` of the contact face), `SupportCoverage`, `SupportFilter`, `RegionContainment` (exact for one box and for coplanar unions, sampled and marked approximate otherwise), `RegionExclusion` (exact box intersection), `Reach`, `LineOfSight`, and the authority-only `ClaimMatch` and `Revision`.

Any `Fail` makes the answer `Invalid`; otherwise any `Pending` makes it `Pending`. Region rules answer `Pending` where the availability provider says regions may not be loaded. Project rules subclass `UEGPlacementRule` and read the spec's `ProjectData` and the context's `ContextData`.

## A session

```cpp
// Setup, once: modes are tried in order; a FallThrough mode lets the next try when it is invalid.
FEGPlacementMode& Shelf = Session->DefaultModes.AddDefaulted_GetRef();
Shelf.ModeTag = TAG_Game_Placement_Shelf;
Shelf.Aim = NewObject<UEGPlacementAim_AnchorPick>(Session);
Shelf.Profile = ShelfProfile;
Shelf.OnInvalid = EEGPlacementModeOnInvalid::FallThrough;

FEGPlacementMode& World = Session->DefaultModes.AddDefaulted_GetRef();
World.ModeTag = TAG_Game_Placement_World;
World.Aim = NewObject<UEGPlacementAim_ViewTrace>(Session);
World.Profile = WorldProfile;

Session->PreviewRenderer = NewObject<UEGPlacementPreview_ActorClass>(Session);
Session->CommitHandler = NewObject<UMyCommitHandler>(Session);

// When the player picks something to place:
FEGPlacementSelection Selection = Definition->MakeSelection(); // or build one from your own data
Session->BeginSession(Selection);

// Input (or UEGPlacementInputBinder):
Session->Confirm();   // Handled even when invalid, so the press never reaches the equipped item
Session->Rotate(1.f);
Session->SetFreePosition(bHeld);
```

The session loads the visual first (`Preparing`), previews every frame after the camera moves, reuses a solve while the quantized intent, the profile and every revision it depended on are unchanged (rule results still expire after `RuleResultMaxAge`), and on `Confirm` evaluates once more and hands the fresh result to the commit handler. `AfterCommit` picks between previewing again and ending. The project decides whether there is another item.

## Commit handlers and networking

`UEGPlacementCommitHandler::Commit` answers at once with `Dispatched` or `Refused`; the outcome (`Applied`, `Rejected`, `Failed`, `Cancelled`) arrives exactly once, later, through `CompleteCommit(CallId, Outcome)`. A handler that cannot report returns false from `ReportsOutcomes`; dispatch is then final and no success is invented.

For a networked game, put `Request.Proposal` (`FEGPlacementProposal`, `NetSerialize`, pose quantized to 0.01 cm) in your own RPC with the item's source handle. On the host: resolve the spec from your own data, `Proposal.ToIntent()`, evaluate in `Authority` scope with `ClaimMatch` and `Revision` in the profile, and apply **that** result's pose. Supports spawned at runtime should implement `IEGPlacementSupportInterface::GetPlacementSupportHandle`, and anchors whose occupancy changes should call `SetExternalRevision` with a value both machines agree on.

`UEGPlacementCommit_SpawnActor` and `UEGPlacementCommit_MoveActor` need authority and refuse with `NoAuthority` otherwise.

## Regions and anchors

Add `UEGPlacementRegionComponent` (include or exclude, tags, box extent) and `UEGPlacementAnchorComponent` (pose, accepted spec tags, snap radius, spin) to any actor. They register with the world's spatial subsystem and move with their actor. Occupancy of anchors is project state: override `IsAvailableFor` or add a project rule.

## Preview

`UEGPlacementPreview_Mesh` draws an `FEGPlacementVisual` as transient mesh components on the session's owner: no collision, navigation, replication, shadows or tick. The ghost material defaults to `/UnrealExtendedGameplay/Placement/M_PlacementGhost` (Project Settings > Extended Placement), which reads the `Color` vector parameter; add `/UnrealExtendedGameplay/Placement` to **Directories To Always Cook**. `UEGPlacementPreview_ActorClass` builds the visual from an actor class without spawning it, Blueprint construction scripts and inherited overrides included.

### Tracked preview loading

Set `Session->bTrackPreviewAssets = true` before `BeginSession` to use Foundation's world-scoped `Placement.Preview` request. The default remains off and resident selections still start immediately on the legacy path. With tracking enabled, even a resident selection stays in `Preparing` until a later game-thread turn. `PreviewTimeoutSeconds` defaults to 15. Zero disables it.

- `Selection.Preload` paths are required. The actor-class renderer also requires an actor class when no visual is supplied. Both built-in renderers need at least one resident static or skeletal mesh. Missing materials fall back to the mesh's own slots without a synchronous load.
- Bind `OnPreviewLoadFailed` for Foundation errors or `MissingPreviewGeometry`. A failed session ends as cancelled. Starting another selection cancels outstanding work. Closing or replacing a preview destroys the components before releasing its lease.
- A tracked session ends silently if its original world closes, including on a controller retained by seamless travel. Built-in previews discard their mesh components without invoking Blueprint hooks. Custom renderers should tie their resources to the original world or explicitly close the session before travel.
- Custom renderers may override `GatherTrackedAssets` and `CanBeginTracked`. Their existing `GatherPreload` paths remain optional. Use `EFAssets::TryResolve` in custom preview code to keep it free of synchronous loads.

## Editor automation

Run `Automation RunTests UnrealExtendedGameplay.Placement` in the editor. The tests use a temporary world.

| Test | What it checks |
| --- | --- |
| [Geometry](../Source/UnrealExtendedGameplay/Systems/Placement/Tests/EGPlacementEvaluationTests.cpp) | Spin round trips on floors, walls and ceilings, grid coordinates, rotated boxes, touching faces, margins and small gaps inside a union of regions |
| [Decision](../Source/UnrealExtendedGameplay/Systems/Placement/Tests/EGPlacementEvaluationTests.cpp) | Solving an exact pose twice, preview and authority scopes, the pose and orientation mismatch flags, and a failed claim taking precedence over a pending region |
| [InputLifetime](../Source/UnrealExtendedGameplay/Systems/Placement/Tests/EGPlacementAssetTests.cpp) | Lifetime of the input bindings used by the session |
| [TrackedPreview](../Source/UnrealExtendedGameplay/Systems/Placement/Tests/EGPlacementAssetTests.cpp) | 100 rapid A → B → close cycles, missing optional material, lease counts and cleanup of the original world |
| [PreviewComparison](../Source/UnrealExtendedGameplay/Systems/Placement/Tests/EGPlacementAssetTests.cpp) | Same resident mesh and material with tracking off, then on. Each series includes one first selection and 100 repeats. The test records the time from selecting B until the first poll with B's geometry, synchronous attempts and ownership after close. |
| [EditorFit](../Source/UnrealExtendedGameplayEditor/Placement/Tests/EGPlacementEditorTests.cpp) | Fit the engine cube by bounds and simple collision, with rotation, mirrored scale and padding. Check the contact offset, cleared clearance boxes and the missing-mesh case. |

The [resident comparison](../../UnrealExtendedFoundation/Docs/AssetManagement.md#yerleşim-pilotu) includes deferred delivery by the engine ticker. Frame scheduling affects the numbers. It does not measure cold disk access or the time until the GPU presents a frame. Verify the default ghost material separately in a cooked build.

## Debugging

The [PIE reference view](../../Tests/PluginPlans/Placement/PlacementDebug.png) shows accepted and refused placements on the same four supports. [Reproduce the capture](../../Tests/IntegratedVerification.md#rendered-placement-check) in the isolated trial to review contact points, axes, slope and rule messages together.

- `Extended.Placement.Debug 1` draws the evaluated boxes, pose, normal, support and reasons; `2` adds nearby regions and anchors.
- `Extended.Status` reports active sessions, evaluations, average evaluation time, cache hit rate and commits.
- Sessions announce `Extended.Gameplay.Placement.Event.SessionStarted`, `CommitDispatched`, `Outcome`, `Cancelled` and `SessionEnded` on the message bus with `FEGPlacementSessionMessage`.

Data assets have no preview viewport for spec boxes. Fit them with the **Fit Shape** buttons and inspect them in a level with `Extended.Placement.Debug 1`.

## Project verification

All six placement tests passed in the [UE 5.8.4 and 5.9.0 editors](../../Tests/IntegratedVerification.md#combined-editor-results). The [UE 5.8.4 PIE test](../../Tests/PluginPlans/Placement/PlanTrialPlacement.cpp) exercised a rotated seam between adjacent regions, anchor availability and confirm → cancel → confirm with both built-in handlers. Moving an actor through the interaction system released its claim after the deferred outcome.

The following checks still need a consuming project.

- Exercise free placement, sockets, mode fallback, inventory-backed co-op, moving actors and scripted placement with the project's actual assets.
- On a listen server, send a client proposal through the project's command and check the authoritative pose and the single deferred outcome.
- Capture evaluation time and query counts per active session in Unreal Insights. Check idle cost and confirm that preview transforms stay local.
