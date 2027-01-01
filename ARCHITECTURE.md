# Architecture and conventions

Use this guide when adding a module or changing a public API. See the [plugin catalog](README.md#-the-suite) for versions and the [dependency table](README.md#-dependencies) for engine plugins.

## Layers

The 19 plugin descriptors declare 72 modules across runtime, editor and uncooked targets.
The table lists direct dependencies within the suite. Each name omits the `UnrealExtended` prefix.

| Plugins | Require | Responsibility |
|:--|:--|:--|
| Foundation | Engine modules only | `ExtendedFoundation` provides shared contracts and utilities. `UnrealExtendedFrameworkLog` provides category logs. |
| Framework | Foundation | Settings, libraries, AI/EQS, subtitles, loading, pooling and localization |
| Gameplay | Foundation, Framework | Gameplay components and animation helpers that use the core trace and math libraries |
| GAS, Quest, Save | Foundation | Ability extensions, quest graphs and save slots |
| Animation | Foundation | Rig binding, motion playback, shaders and asset editors |
| SQL | Foundation | SQLite sessions, catalogs, transactional world storage and networking |
| SQL Gameplay | Foundation, SQL | Scope-based rules, optional features and a gameplay database editor |
| Discord, EOS, Firebase, Meta, PlayFab, Steam | Foundation | Platform providers and service-specific APIs |
| Analytics | Foundation | Explicit gameplay instrumentation, an opt-in desktop journal and an indexed editor dashboard |
| Atlassian, Debug, Perf Sentinel | Foundation | Collaboration, development tools and performance analysis |

Two distinctions matter when choosing a dependency. Gameplay owns the AnimGraph nodes for foot lock
and turning in place. [Animation](UnrealExtendedAnimation/README.md) owns Motion Programs and pose
rendering. Likewise, [SQL Gameplay](UnrealExtendedSQLGameplay/README.md) uses SQL directly and can
run without Framework, Gameplay, Quest, GAS or Save.

- **The Foundation runtime stays light.** It may depend only on modules every engine install has without a
  plugin (Core, CoreUObject, Engine, DeveloperSettings, GameplayTags, HTTP, Json, JsonUtilities,
  Projects). Anything tied to gameplay, UI, AI, audio or a specific online service belongs in the
  plugin that needs it.
- **Shared contracts live in the foundation.** When several plugins must meet without depending on
  each other, put the contract in Foundation. Examples include a result type, a status report,
  a message channel, an analytics sink and a platform provider. Steam,
  EOS, PlayFab, Firebase, Meta and Discord each implement `UEFPlatformProviderSubsystem`, and none of
  them knows the others.
- **Declare dependencies where they are used.** List other plugins in the consuming plugin's
  `.uplugin` and link their modules in the consuming module's `Build.cs`. Keep dependencies specific
  to a game, an editor tool or an online service out of Foundation and the core.

## What the foundation gives you

| Need | Use | Header |
|:--|:--|:--|
| HTTP call with retries, timeouts, cancellation, safe logging (incl. log-safe URL overrides), streaming chunks and progress; JSON, form or binary bodies (responses keep only the form they need), custom verbs, tags | `FEFHttpOperation::Start`, `UEFHttpSubsystem`, **Http Request** node | `Http/EFHttpClient.h`, `Http/EFHttpSubsystem.h` |
| Offline HTTP in tests or demos | `FEFScopedHttpMock` | `Http/EFHttpMock.h` |
| JSON read/write/path lookup/struct conversion | `UEFJsonLibrary`, `EFJson::` | `Json/EFJsonLibrary.h` |
| A success/failure every plugin understands | `FEFResult`, `EFResultCodes` | `Result/EFResult.h` |
| An async Blueprint node | `UEFAsyncActionBase` | `Async/EFAsyncActionBase.h` |
| Answering each caller with its own result | `TEFPendingCalls`, `EFCallContext` | `Async/EFPendingCalls.h`, `Async/EFCallContext.h` |
| A Project Settings page | `UEFDeveloperSettings` | `Settings/EFDeveloperSettings.h` |
| Storing a developer's token or password | `FEFCredentialStore` | `Credentials/EFCredentialStore.h` |
| Loading soft references | `EFAssets::Preload`, `EFAssets::TryResolve`, `EFAssets::Resolve` | `Assets/EFAssetLoading.h` |
| [Tracked requests and leases](UnrealExtendedFoundation/Docs/AssetManagement.md) | `UEFAssetLoadSubsystem`, `UEFAsyncLoadAssetGroup` | `Assets/EFAssetLoadSubsystem.h`, `Assets/EFAsyncLoadAssetGroup.h` |
| Finding a subsystem from any object | `EF::GetGameInstanceSubsystem<T>(Context)` | `Subsystems/EFSubsystems.h` |
| Reporting state to `Extended.Status` (console and `Extended.Status.Overlay 1`) | `FEFServiceStatusRegistry::Register` | `Status/EFServiceStatus.h` |
| Test game instance, waiting, fixtures | `EFTest::FScopedGameInstance`, `FEFWaitUntilCommand` | `Testing/EFTestHelpers.h` |
| Telling other systems something happened, without knowing who listens | `UEFMessageSubsystem::BroadcastMessage`, **Listen For Message** | `Messages/EFMessageSubsystem.h`, `Messages/EFMessageLibrary.h` |
| Reporting a confirmed action to quests or other consumers | `FEFGameplayAction::Publish`, **Publish Gameplay Action** | `Messages/EFGameplayAction.h`, `Messages/EFMessageLibrary.h` |
| Recording an analytics event; feeding a back end | `UEFAnalyticsSubsystem::RecordEvent`, `IEFAnalyticsSink` | `Analytics/EFAnalyticsSubsystem.h`, `Analytics/EFAnalyticsTypes.h` |
| Achievements, stats, leaderboards, cloud files, presence on any store | `UEFPlatformSubsystem`; a store implements `UEFPlatformProviderSubsystem` | `Platform/EFPlatformSubsystem.h`, `Platform/EFPlatformProvider.h` |
| Lobbies, invites and join codes on any store | `UEFLobbySubsystem`; a store implements the provider's lobby calls | `Platform/EFLobbySubsystem.h`, [Lobbies.md](UnrealExtendedFoundation/Docs/Lobbies.md) |
| Compile-time foundation version check | `EF_REQUIRE_FOUNDATION_VERSION(1, 5, "Plugin")` | `EFFoundationVersion.h` |

## Naming

| Prefix | Plugin |
|:--|:--|
| `EF` | Foundation and core framework |
| `EG` | Gameplay and Quest |
| `ESave` | Save |
| `EAnim` | Animation |
| `ESQL` | SQL |
| `ESG` | SQL Gameplay |
| `EDbg` | Debug |
| `EGAS` | GAS extensions |
| `EPF` | PlayFab |
| `EEOS` | EOS |
| `ESteam` | Steam |
| `EFB` | Firebase |
| `EAStudio` | Analytics Studio |
| `EMeta` | Meta |
| `EDiscord` | Discord |
| `ExtendedAtlassian` | Atlassian |
| `PerfSentinel` | Perf Sentinel |

Plugin folders follow `UnrealExtended<Name>`. Module names come from the descriptor.
For example, a C++ consumer of `UnrealExtendedSQLGameplay` starts with `ExtendedSQLRules`.
Each source file starts with the plugin's copyright line. Third-party and vendored code keeps
its original notice.

## Modules and Build.cs

- Put headers that other modules may include in `Public/` and implementation details in `Private/`.
- Declare a dependency as public when a public header requires it. Keep dependencies used only
  in implementation files private. For example, [ExtendedSQLRules.Build.cs](UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/ExtendedSQLRules.Build.cs)
  exposes `ExtendedSQL` and keeps `ExtendedSQLNet` private.
- Keep editor dependencies in `Editor` or `UncookedOnly` modules. Runtime modules must build
  for packaged games without linking editor tools.
- Declare the oldest supported Foundation version with `EF_REQUIRE_FOUNDATION_VERSION`.
  [Foundation 1.8.0](UnrealExtendedFoundation/Source/ExtendedFoundation/Public/EFFoundationVersion.h)
  introduced the provider-scoped queue, asynchronous trace API and optional performance report link.
  Quest, SQL Gameplay, Firebase and the PerfSentinel editor require 1.8. GAS uses the
  [action contract](UnrealExtendedQuest/Actions.md) introduced in 1.7.
  Foundation 1.9 adds tracked loading for Gameplay, Framework and Meta, and asset events for Debug.
  Foundation 1.14 owns asset metrics, package analysis and reports. SQL and Meta provide audit sources, and PerfSentinel links performance timings to the Foundation inspector.
  Framework now requires Foundation 1.10 for the optional voice routing provider contract.
  Analytics requires Foundation 1.10 or later in the 1.x series.
  Discord requires 1.11, which added companions and writes to several providers to the platform layer.
  EOS requires 1.12 for the lobby calls its provider implements.
  Save and Steam require 1.13, which added cloud files that are written before the call returns.
  Animation and SQL runtime modules still support 1.3. The shared menu API requires 1.6.

### Modular settings

The [modular settings guide](UnrealExtendedFramework/Docs/ModularSettings.md) describes the system for a game. In the framework itself:

- Change a setting through `UEFModularSettingsLibrary` or the component that owns it, never by setting its value, so locks, ranges, saving and replication are the same for every caller.
- Apply a setting from C++ with `RefreshAndApply`. Since UE 5.5, `Apply` alone skips the refresh of a C++ setting.
- A picture setting changes the views through `AdjustViews`, on top of the game's cameras and post-process volumes.
- A setting that changes what the whole process shares puts it back in `OnUnregistered`.
- Keep the saved value of a setting stable. It is what players' files and `DeviceProfiles.ini` contain.

### Input and audio ownership

[Modular settings](UnrealExtendedFramework/Docs/ModularSettings.md) supply local defaults before device rules and saved values are applied. Each local player owns the applied [control preferences, input device detector and binding editor](UnrealExtendedFramework/Docs/InputAndAudio.md). Enhanced Input persists keys. Device presets reference a key profile and store calibration per platform user. Modifier observations are limited to non-Shipping builds.

The game instance owns audio device selection. Each game world owns its profile mix and releases its duck requests on teardown. A shared stereo preset processes mono, balance and dynamic range on the render thread. Voice routing uses a Foundation modular feature so the optional EOS adapter operates on its existing user. Microphone metering and bounded local monitoring need explicit consent from the host.

### Level Editor menus

Foundation 1.6 supplies [FEFEditorMenu](UnrealExtendedFoundation/Source/ExtendedFoundationEditor/Public/EFEditorMenu.h)
in the editor-only `ExtendedFoundationEditor` module. Add it as a private dependency of the editor
module. Call `FEFEditorMenu::Register` once at startup with the owner, stable plugin ID, localized
label and tooltip, and a delegate that populates the plugin submenu. Call `FEFEditorMenu::Unregister`
with the same owner before releasing commands and spawners. The first plugin creates the
**Extended Framework** menu. The last plugin to unload removes it.

Register global tabs with `ETabSpawnerMenuType::Hidden` and use `FEFEditorMenu::AddTab` in the
submenu to reuse their titles, tooltips and icons. Keep asset-specific actions in their own editors.
Run `UnrealExtendedFoundation.Editor.Menu` in a live Level Editor to check the menu hierarchy.

### Shared game events

[Foundation 1.18](UnrealExtendedFoundation/Docs/MessageMigration.md) keeps routing inside
`UEFMessageSubsystem`. The game-thread catalog contains module names, type resolvers and
policies. No listener, game instance or queued work lives in it. Each defining module registers
exact channels on startup and releases its resolvers before unloading. Asset detail, durable SQL
cursors, local callbacks, replicated state and SDK requests remain with their owners.
`ExtendedFoundationNodes` supplies the checked Blueprint call on uncooked targets.
Generated bytecode calls `ExtendedFoundation` directly. Neither the node module nor the
inspector belongs in the runtime dependency list. Review the [event inventory](Tests/PluginPlans/events.txt)
whenever a publisher, subscription, contract or plugin module changes.
The integration host enables every reviewed plugin and checks live tags, owners and payloads
in `PlanTrial.Messages.Catalog`. Shared store events belong to Foundation. Steam and EOS feed
one overlay transition API. Consumer bindings read the current state from the producer when
a message can outlive that state, as in player presentation and Quest trackers.

Use `RegisterListenerFrom` for one producer in a game instance. The bus checks the weak source and
listener owner again before invoking the callback. A widget can follow its own local player's device
detector and a tracker can follow its world's fact store, even during travel. Keep one delivery path per
consumer. A legacy subscription may take over when scoped routing is unavailable. Native and Blueprint
compatibility notifications remain available to existing games. They must never republish the same result.
Use direct calls for request completion, return values, per-frame work and private SDK data. Keep
durable SQL reader positions and acknowledgements independent of the in-memory message history.

### Gameplay Event Inspector

The [inspector](UnrealExtendedFoundation/Docs/GameplayEventInspector.md) lives in the Foundation editor module.
The runtime publishes local game-thread observations through [EFGameplayTrace](UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Messages/EFGameplayTrace.h)
only in non-Shipping builds with a listener. Dispatch scopes restore the outer ID after nested delivery.
Quest carries the ID into its input queue by value and reports each host separately. A client receipt is
a separate observation identified by quest instance and revision. No new field travels over the network
or into a save. Debug scopes its opt-in trace to the playtest's game instance. The editor reads the same
versioned JSON without depending on the producers. SQL Gameplay and Save capture the game instance
weakly and restore the initiating step around their callbacks. Operation IDs distinguish parallel work
inside a chain. The PerfSentinel editor binds the optional report lookup delegate and checks the
analyzed session against the playtest ID. None of these integrations requires another gameplay plugin.

### Loading phases and targets

A descriptor controls when a module starts and which targets can load it. A build dependency alone
does not guarantee that a service has finished initialization. Check both before using another
module during startup.

| Example | Loading and target constraints |
|:--|:--|
| [Foundation](UnrealExtendedFoundation/UnrealExtendedFoundation.uplugin) | `ExtendedFoundation` loads at `PostConfigInit`. `UnrealExtendedFrameworkLog` and `ExtendedFoundationEditor` load at `PreDefault` on their respective targets. |
| [Framework](UnrealExtendedFramework/UnrealExtendedFramework.uplugin) | `ExtendedDeviceProfileSelector` loads at `PostConfigInit` on Win64, Linux and Mac outside commandlets. Core and its uncooked tools load at `Default`. |
| [Animation](UnrealExtendedAnimation/UnrealExtendedAnimation.uplugin) | `ExtendedAnimationShaders` registers at `PostConfigInit` outside server targets. Playback loads at `Default` and the editor declares `PostEngineInit`. |
| [SQL](UnrealExtendedSQL/UnrealExtendedSQL.uplugin) | `ExtendedSQL` links SQLiteCore privately. The descriptor restricts `ExtendedSQLNet`, `ExtendedSQLNodes` and `ExtendedSQLEditor` to Win64. |
| [SQL Gameplay](UnrealExtendedSQLGameplay/UnrealExtendedSQLGameplay.uplugin) | All 14 modules target Win64. Rules and the editor declare `Default`. The 12 optional runtime modules declare `None` and load on demand. |

## SQL storage and gameplay

### From source data to a world

1. Author SQL profiles and catalog sources in [SQL Studio](UnrealExtendedSQL/Studio.md).
   Keep the source directory in version control and local working databases under
   `Saved/ExtendedSQL` out of it.
2. [Generate typed calls](UnrealExtendedSQL/Generation.md) and [stage catalogs](UnrealExtendedSQL/Cooking.md)
   for the game. `ExtendedSQLNodes` supplies uncooked graph nodes and `ExtendedSQLEditor` supplies
   authoring tools. Packaged code uses `ExtendedSQL` for sessions and `ExtendedSQLNet` for
   [server-authoritative networking](UnrealExtendedSQL/Networking.md).
3. Keep read-only catalogs separate from writable world data. Review [save migrations](UnrealExtendedSQL/Persistence.md)
   before deploying a changed schema. Test upgrades against existing saves.

### SQL Gameplay execution

[Rules startup](UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ExtendedSQLRulesModule.cpp)
reads the `Features` array from `[ExtendedSQLGameplay]` in `Config/DefaultGame.ini`.
For example, `+Features=effects` also loads Attributes through
[`ESG::Enable`](UnrealExtendedSQLGameplay/Source/ExtendedSQLRules/Private/ESGContext.cpp).
See the [first-run guide](UnrealExtendedSQLGameplay/README.md#first-run) for feature selection and loading.

- **Definitions** — the [gameplay editor](UnrealExtendedSQLGameplay/Docs/Editor.md) writes design
  tables. The runtime takes definitions through plans. Projects using those tables must convert
  their rows into plans before submitting them. Keep that conversion independent of editor modules.
- **Transactions** — a scope is the transaction boundary. Submit a [plan](UnrealExtendedSQLGameplay/Docs/TypedSteps.md)
  with its expected revision and request ID. The transaction checks the revision and commits
  changes, events and the receipt together. Reuse the ID to retry the same intent and issue a new
  ID for a different action.
- **Execution** — the ordinary evaluator runs on the game thread. Keep Blueprint calls and project
  lookups there. The SQL worker handles loading and checking persisted scopes and can process
  eligible batches on detached data. See [runtime boundaries](UnrealExtendedSQLGameplay/README.md#boundaries).
- **Authority** — the host supplies trusted time and identity. Install definitions before calling
  [Watch Gameplay Scope](UnrealExtendedSQLGameplay/Docs/HostWork.md). Expose only [approved views](UnrealExtendedSQLGameplay/Docs/GuestViews.md)
  to guests. Keep raw plans, records and private events on the host.

## Asynchronous APIs

- **Every asynchronous call answers its own caller exactly once.** Give the call a completion
  callback (`TFunction` or a delegate parameter) and track it in `TEFPendingCalls`. Multicast
  delegates are fine for *listeners*, in addition to the per-call callback, never instead of it.
- Where an existing subsystem only reports through a shared multicast delegate, propagate
  `EFCallContext`: capture `EFCallContext::GetActive()` when the work starts, and wrap the broadcast
  in `EFCallContext::FScope`. Nodes then start their call in `CallWithContext` and ignore other
  nodes' results with `IsResultForThisCall()`.
- **Async Blueprint nodes derive from `UEFAsyncActionBase`** (directly or through the plugin's
  base, e.g. `UEPFAsyncActionBase`): factory stores inputs and calls `InitAsyncAction`, work starts
  in `ExecuteAction`, results go through `FinishAction()` (which returns false if the node already
  finished), and `CancelWork` stops the work. Cancellation, timeouts and failures found before the
  pins are bound come from the base.
- A node that already exposes its own Blueprint `Cancel` with parameters (for example
  `Cancel(BlendOutTime)`) cannot move onto `UEFAsyncActionBase` in place: the engine base declares a
  parameterless `Cancel`, and existing call nodes would lose their pins. Add a new node on the base
  and mark the old one `DeprecatedFunction` instead.
- Assets a node or component needs are preloaded with `EFAssets::Preload` when it starts and read
  with `EFAssets::Resolve` (blocking fallback, reported) or `EFAssets::TryResolve` (never blocks).
- Use tracked groups for owner-scoped work. Cancel the pending request or release its lease when
  the consumer closes. Keep required and optional work separate when their readiness deadlines differ.
  Asset Registry scans and dynamic cook roots belong in the editor. SQL retains its cache and pins.
- Report outcomes as `FEFResult` or convert to it (`ToEFResult()`), so UI and retry logic work the
  same for every service.

## Messages, analytics and the platform layer

- Announce events other systems may care about (a kill, a save, an unlock) on the message bus. Use
  gameplay-tag channels under the plugin's own root, `Extended.<Plugin>.*`, and a USTRUCT payload.
  Don't call the listener directly.
- Analytics events come from game code or from forwarded message channels. Plugins never send
  analytics on their own, except:
  - to record that a debug tool was used (`UnrealExtendedDebug`); and
  - on mobile builds using the native Firebase Analytics C++ SDK (`UnrealExtendedFirebase`), which
    emits Firebase's standard lifecycle events (`first_open`, `session_start`, `app_update`) when
    analytics collection is enabled. Automatic screen reporting stays disabled, and SDK analytics
    collection strictly follows `UEFAnalyticsSubsystem`'s consent state.
- A plugin that wraps a store or back end exposes it through the platform layer (a provider
  subsystem) or as an analytics sink, in addition to its own detailed API. Answer every provider
  call once, return `SupportsFeature` false for what the store can never do, and register through
  the base class.
- A service that runs next to the store, such as Discord, returns `IsCompanion` true. It then gets a
  feature's writes in addition to the store and never takes its place.
- A rule that every store needs, such as join codes, kicked players or matching versions, belongs in
  `UEFLobbySubsystem`. A provider only carries calls to its store and reports what the store tells it.

### Analytics Studio

[UnrealExtendedAnalytics](UnrealExtendedAnalytics/README.md) has two modules. `ExtendedAnalytics`
provides project policy, a game-instance subsystem and C++ and Blueprint gameplay helpers.
Each helper submits once to Foundation. Its other sinks, forwarded messages, debug history
and vendor integrations remain independent. Assign one owner to each gameplay action.

The [LocalAnalytics sink](UnrealExtendedAnalytics/Docs/Recording.md) requires project enablement,
Foundation collection with granted consent and an explicit host grant per account and instance.
It accepts only subsequent eligible deliveries, filters merged fields and enqueues owned rows
for a bounded desktop writer. Foundation 1.15 supplies the sequence at grant time, an exact
account check and a synchronous invalidation signal without exposing the user ID. Studio uses
`FEFResult` for grant diagnostics and checks sink ownership before delivery. With Foundation
1.10–1.14 it reads the last debug sequence and checks the account on delivered rows. Hosts
must end instrumentation before account changes or loss of their own permission.
Stopping seals delivered rows. Revocation closes admission and requests cleanup of pending data.

`ExtendedAnalyticsEditor` adds a dockable **Analytics Studio** tab and settings under **Analytics**.
A worker reads external files into an in-memory [preview](UnrealExtendedAnalytics/Docs/EventFormat.md).
Sealed windows and explicitly accepted copies back the [local library](UnrealExtendedAnalytics/Docs/Index.md).
The editor alone depends on SQLiteCore. Each database operation runs on one worker thread.
The index is disposable. Deletion records survive rebuilds. Refresh the library after runtime erasure.

[Reports](UnrealExtendedAnalytics/Docs/Reporting.md) use the project, session and signed 64-bit
sequence as event identity. Attempts and funnels stay inside a single capture window. Slate
and the standalone HTML tool share the same reporting model. Explicit CSV and JSONL exports
are separate copies. The plugin has no uploader or collection path for a future web service.

### Meta profiles

[UnrealExtendedMeta](UnrealExtendedMeta/README.md) selects native bridges in target rules. The mobile sink forwards only allowed events inside a separate measurement consent window. The dedicated server client is a separate module in the same descriptor.

Foundation binds queued platform writes to a provider and opaque user ID when a signed-in provider supports the feature. Unbound writes follow normal provider selection on retry. The Quest provider discards only writes for its departing user. Use direct Quest calls for entitlement, commerce and writes that must reach the current headset account.

For direct unlocks and scores, an optional [catalog lookup](UnrealExtendedMeta/Resources/Quest/README.md#direct-catalog-writes) uses Foundation 1.9 tracked loading. It shares the request's deadline and cancellation, releases the asset lease before SDK dispatch and retains the Quest write allowlists. The editor contributes the active catalog to explicit Foundation dependency scans. Non-Shipping traces carry timing and fixed outcomes without request or reply fields.

## Settings and secrets

- Settings classes derive from `UEFDeveloperSettings` and appear under
  **Project Settings → Extended Framework**. The module that declares one lists `DeveloperSettings` in
  its own Build.cs: the class links against `UDeveloperSettings` directly, and a dependency of the
  foundation does not link into its dependents.
- `Default*.ini` files ship inside packaged builds. Never store secrets there. Mark properties that
  could hold one with `meta = (EFSecret)`; the editor then warns when one is saved to a shipped file.
- Developer tokens and passwords go in `FEFCredentialStore` (per user, encrypted with DPAPI on
  Windows and the Keychain on macOS). Secrets a shipped game needs at runtime belong on a server.
- Logs never contain tokens, keys or passwords. `FEFHttpOperation` already strips query strings,
  fragments and user info from the URLs it logs.

## Compatibility

- Renaming or moving a `UCLASS`, `USTRUCT`, `UENUM` or `UFUNCTION` needs a redirect in the owning
  plugin's `Config/Default<Plugin>.ini` `[CoreRedirects]` section, so Blueprints and assets keep
  loading.
- Keep Blueprint pin names and types stable. Replace a node's behaviour behind the same pins, or add
  a new node and mark the old one `DeprecatedFunction` with a `DeprecationMessage`.
- Bump `EF_FOUNDATION_VERSION_MINOR` (and the foundation `.uplugin` `VersionName`) when adding
  foundation API, `MAJOR` when removing or changing it.

## Tests and checks

- Put automation tests in the owning module's `Private/Tests` or a dedicated test module.
  Use `FEFScopedHttpMock` to test HTTP clients offline. Keep tests that require external
  services or emulators opt-in.
- Give each test a stable prefix so `Automation RunTests <prefix>` selects the intended suite.
  Examples include `ExtendedFoundation.`, `UnrealExtendedPlayFab.` and `UnrealExtendedFirebase.`.
  Existing suites also use `ExtendedFramework.`, `ExtendedAtlassian.`, `QuestPlugin.` and `PerfSentinel.`.
- Build affected modules for the [documented engine and platform](README.md#-requirements).
  For offline checks in a consuming project, run the groups available in its editor target.

  ```text
  UnrealEditor-Cmd.exe YourProject.uproject -ExecCmds="Automation RunTests ExtendedFoundation+ExtendedFramework+UnrealExtended+ExtendedAtlassian+QuestPlugin+PerfSentinel" -unattended -nop4 -NullRHI -TestExit="Automation Test Queue Empty"
  ```

### Isolated test hosts

Preserve `Tests/.ubtignore` when copying Animation, SQL and SQL Gameplay. It prevents
UnrealBuildTool from discovering test targets inside a consuming project.

| Change | Check |
|:--|:--|
| Animation logic or shaders | Prepare [AnimationTrial](UnrealExtendedAnimation/Tests/PrepareTrial.ps1) and follow the [trial instructions](UnrealExtendedAnimation/README.md). Use NullRHI for logic and D3D12 SM6 for rendering. |
| SQL storage, staging or networking | Run the [SQL checks](UnrealExtendedSQL/README.md#verification) and verify packaging and recovery in the consuming project. |
| SQL Gameplay rules or features | Run the [gameplay checks](UnrealExtendedSQLGameplay/README.md#acceptance). Keep [scenario files](UnrealExtendedSQLGameplay/Docs/Testing.md) in the consuming project. |

Record the engine build, target, platform and rendering mode with test results. A passing
NullRHI run covers only the checks that ran in that configuration.
