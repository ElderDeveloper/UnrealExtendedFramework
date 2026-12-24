# Architecture and conventions

How the Extended plugins fit together, and the rules every plugin follows. Every new plugin follows the
layering, module, async, settings, and testing rules below.

## Layers

```text
UnrealExtendedFoundation        engine modules only, no plugin dependencies
  ├─ UnrealExtendedFrameworkLog   EF_LOG category log files
  └─ ExtendedFoundation           HTTP, JSON, results, async nodes, settings, credentials, status, tests,
                                  and the shared contracts: message bus, analytics, platform layer
        ▲
        │  every Extended plugin may depend on the foundation
        │
UnrealExtendedFramework (core)  settings system, libraries, AI/EQS, subtitles, loading screen, object pool, UI Lab
        ▲
        │  only plugins that need the core's features depend on it
        │
Gameplay                        uses the core's trace and math libraries
GAS · Quest · Save · Animation · Debug · PerfSentinel · Atlassian   depend on the foundation only (or nothing)
PlayFab · EOS · Steam · Firebase   service plugins: the foundation only
```

- **The foundation stays light.** It may depend only on modules every engine install has without a
  plugin (Core, CoreUObject, Engine, DeveloperSettings, GameplayTags, HTTP, Json, JsonUtilities,
  Projects). Anything tied to gameplay, UI, AI, audio or a specific online service belongs in the
  plugin that needs it.
- **Shared contracts live in the foundation.** When several plugins must meet without depending on
  each other, the meeting point goes in the foundation and the plugins depend on it. Examples: a
  result type, a status report, a message channel, an analytics sink, a platform provider. Steam,
  EOS, PlayFab and Firebase each implement `UEFPlatformProviderSubsystem`, and none of them knows the
  others.
- **The core is not a dependency dump.** Do not add a module to the core's Build.cs because a
  dependent plugin needs it; the dependent declares its own.
- A plugin that uses a module from another plugin lists that plugin in its `.uplugin`.
- `ExtendedFoundation` loads at `PostConfigInit`, the earliest phase any Extended module uses, so
  every module can derive from its classes. A module must never load earlier than a module it
  depends on.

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
| Loading soft references without hitches | `EFAssets::Preload`, `EFAssets::Resolve` | `Assets/EFAssetLoading.h` |
| Finding a subsystem from any object | `EF::GetGameInstanceSubsystem<T>(Context)` | `Subsystems/EFSubsystems.h` |
| Reporting state to `Extended.Status` (console and `Extended.Status.Overlay 1`) | `FEFServiceStatusRegistry::Register` | `Status/EFServiceStatus.h` |
| Test game instance, waiting, fixtures | `EFTest::FScopedGameInstance`, `FEFWaitUntilCommand` | `Testing/EFTestHelpers.h` |
| Telling other systems something happened, without knowing who listens | `UEFMessageSubsystem::BroadcastMessage`, **Listen For Message** | `Messages/EFMessageSubsystem.h`, `Messages/EFMessageLibrary.h` |
| Recording an analytics event; feeding a back end | `UEFAnalyticsSubsystem::RecordEvent`, `IEFAnalyticsSink` | `Analytics/EFAnalyticsSubsystem.h`, `Analytics/EFAnalyticsTypes.h` |
| Achievements, stats, leaderboards, cloud files, presence on any store | `UEFPlatformSubsystem`; a store implements `UEFPlatformProviderSubsystem` | `Platform/EFPlatformSubsystem.h`, `Platform/EFPlatformProvider.h` |
| Compile-time foundation version check | `EF_REQUIRE_FOUNDATION_VERSION(1, 4, "Plugin")` | `EFFoundationVersion.h` |

## Naming

| Prefix | Plugin |
|:--|:--|
| `EF` | Foundation and core framework |
| `EG` | Gameplay and Quest |
| `ESave` | Save |
| `EAnim` | Animation |
| `EDbg` | Debug |
| `EGAS` | GAS extensions |
| `EPF` | PlayFab |
| `EEOS` | EOS |
| `ESteam` | Steam |
| `EFB` | Firebase |
| `ExtendedAtlassian` | Atlassian |
| `PerfSentinel` | Perf Sentinel |

Plugins are named `UnrealExtended<Name>`; their main runtime module is `Extended<Name>` (older
plugins keep the plugin name as the module name). Each source file starts with the plugin's
copyright line; third-party and vendored code keeps its original notice.

## Modules and Build.cs

- `Public/` holds headers other modules may include; everything else goes in `Private/`.
- Public dependencies are exactly the modules whose types appear in public headers. Everything used
  only in `.cpp` files is private.
- Editor-only code lives in an `Editor` or `UncookedOnly` module, never behind `WITH_EDITOR` in a
  runtime module's dependency list.
- Each plugin's module `.cpp` declares the foundation version it needs with
  `EF_REQUIRE_FOUNDATION_VERSION`.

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

- Automation tests live in each module's `Private/Tests` (or the plugin's test module), run offline,
  and use `FEFScopedHttpMock` instead of real services. New test names start with the plugin name
  (`UnrealExtendedPlayFab.`, `UnrealExtendedFirebase.`, `ExtendedFoundation.`), so
  `Automation RunTests <prefix>` runs one plugin. Older suites use `ExtendedFramework.` (Log, Log
  Viewer, UI Lab), `ExtendedAtlassian.`, `QuestPlugin.` and `PerfSentinel.`.
- Building and running the automation tests requires Unreal Engine, so validate changes by compiling
  the affected plugin modules on the supported engine versions (UE 5.6 and UE 5.8) and running the
  automation suite:

  ```text
  UnrealEditor-Cmd.exe YourProject.uproject -ExecCmds="Automation RunTests ExtendedFoundation+ExtendedFramework+UnrealExtended+ExtendedAtlassian+QuestPlugin+PerfSentinel;Quit" -unattended -nop4 -NullRHI -TestExit="Automation Test Queue Empty"
  ```
