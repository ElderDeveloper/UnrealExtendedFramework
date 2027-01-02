<p align="center">
  <img src="UnrealExtendedFramework/Resources/Icon128.png" width="128" height="128" alt="Unreal Extended Framework logo">
</p>

<h1 align="center">Unreal Extended Framework</h1>

<p align="center">
  <strong>Modular gameplay, animation, persistence, online services and tools for Unreal Engine.</strong>
</p>

<p align="center">
  Choose the plugins your project needs and use them from C++ or Blueprint.
</p>

<p align="center">
  <img alt="Unreal Engine 5.8" src="https://img.shields.io/badge/Unreal%20Engine-5.8-0E1128?style=for-the-badge&logo=unrealengine&logoColor=white">
  <img alt="C++ and Blueprint" src="https://img.shields.io/badge/API-C%2B%2B%20%2B%20Blueprint-00599C?style=for-the-badge&logo=cplusplus&logoColor=white">
  <img alt="Nineteen plugins" src="https://img.shields.io/badge/Suite-19%20Plugins-00A6A6?style=for-the-badge">
  <img alt="Mixed licensing" src="https://img.shields.io/badge/License-MIT%20%2B%20Additional%20Terms-F2C94C?style=for-the-badge">
</p>

<p align="center">
  <a href="#-the-suite">The Suite</a> ·
  <a href="#editor-menu">Editor menu</a> ·
  <a href="#-feature-highlights">Features</a> ·
  <a href="#-installation">Installation</a> ·
  <a href="#-quick-start">Quick Start</a> ·
  <a href="#-dependencies">Dependencies</a> ·
  <a href="#-testing-and-validation">Testing</a> ·
  <a href="#-license">License</a>
</p>

---

The **19 plugins** in this repository declare **72 modules**. Start with the feature you need. [Foundation](UnrealExtendedFoundation/README.md) provides shared services to the other 18 plugins. Only Gameplay requires the core Framework.

| I want to… | Start here |
|:--|:--|
| Add settings, loading screens, subtitles or actor pooling | [Framework](UnrealExtendedFramework/) |
| Add gameplay abilities, interactions or graph-based quests | [GAS](UnrealExtendedGAS/), [Gameplay](UnrealExtendedGameplay/), [Quest](UnrealExtendedQuest/) |
| Save progress and levels in slots, keep a player profile, sync both to Steam or another cloud | [Save](UnrealExtendedSave/README.md) |
| Build SQLite catalogs and persistent worlds, then run gameplay rules | [SQL](UnrealExtendedSQL/README.md) and [SQL Gameplay](UnrealExtendedSQLGameplay/README.md) |
| Bake motion, layer poses and preview a Motion Program | [Animation](UnrealExtendedAnimation/README.md) |
| Show the game on players' Discord profiles and let friends join | [Discord](UnrealExtendedDiscord/README.md) |

> [!IMPORTANT]
> The main suite targets **Unreal Engine 5.8**. Check the [requirements](#-requirements) before choosing a build. The experimental Animation, SQL and SQL Gameplay plugins have separate Win64 test results on **UE 5.6.1**.

## ✨ Why Extended Framework?

- **Shared foundation** — logging, HTTP, JSON, async actions, messaging and analytics work without the core Framework.
- **Write once, ship on every store** — achievements, stats, leaderboards, cloud saves and presence go through one platform API. Steam, EOS, PlayFab and Firebase (or the built-in Local provider) answer behind it, and Discord shows the same presence next to them. Lobbies work the same way on Steam and EOS.
- **Blueprint-friendly** — subsystems, async actions, actor components, settings, and data types are exposed where appropriate.
- **C++ ready** — explicit module boundaries and reusable public APIs for native projects.
- **Runtime + editor workflows** — gameplay systems are paired with validation, authoring, reporting, and debugging tools.
- **Online-service breadth** — Discord, EOS, Firebase, PlayFab, and Steam integrations live behind dedicated modules.
- **Team workflow in the editor** — Jira and Confluence work, sprint boards, and annotated bug capture without leaving Unreal.
- **Production-minded systems** — persistence, replication, diagnostics, commandlets, automation tests, and performance evidence are first-class concerns.
- **Selective adoption** — Animation and the SQL plugins are experimental and disabled by default.

## 🧩 The Suite

| Plugin | Role | Highlights | Version |
|:--|:--|:--|:--:|
| [**UnrealExtendedFoundation**](UnrealExtendedFoundation/) | Shared base for every plugin | Logging, HTTP client (with streaming & log-safe URLs) and mock, JSON, shared results, async node base, settings base, per-game credential store, `Extended.Status`, [asset loading, packaging and Asset Inspector](UnrealExtendedFoundation/Docs/AssetManagement.md), message bus, analytics, store-neutral platform layer with [lobbies](UnrealExtendedFoundation/Docs/Lobbies.md), test helpers, shared editor menu and Gameplay Event Inspector, voice routing contract | `1.18.1` |
| [**UnrealExtendedFramework**](UnrealExtendedFramework/) | Core runtime and editor systems | Modular settings, Blueprint libraries, async nodes, AI/EQS helpers, subtitles, object pool, localization tooling, log viewer | `1.0` |
| [**UnrealExtendedSave**](UnrealExtendedSave/) | Save games | Slots and a player profile, save objects and saveable actors, crash-safe backups, versioned migrations, autosave, optional Steam saves, cloud sync | `0.4.1` beta |
| [**UnrealExtendedDebug**](UnrealExtendedDebug/) | Debug tools for packaged development builds | Server-routed cheats, in-game debug menu, on-screen watches, live status/messages/analytics; compiled out of Shipping | `0.1.0` beta |
| [**UnrealExtendedAnalytics**](UnrealExtendedAnalytics/README.md) | Offline playtest analysis | Opt-in local recorder and Analytics Studio. Inspect retries, funnels and economy, save report definitions, compare builds and export filtered reports. [Verification](UnrealExtendedAnalytics/Docs/Verification.md) | `0.9.1` experimental |
| [**UnrealExtendedGameplay**](UnrealExtendedGameplay/) | Reusable gameplay systems | AI state machine, interaction system, melee combat, targeting, cover, line of sight, footsteps, outlines, time dilation, chess and skill-check minigames, animation systems | `1.0` |
| [**UnrealExtendedAnimation**](UnrealExtendedAnimation/README.md) | Motion authoring and playback | Rig binding, baked motion, layered playback, pose rendering, Motion Program editor | `0.1.0` experimental |
| [**UnrealExtendedGAS**](UnrealExtendedGAS/) | Gameplay Ability System extensions | Ability sets, ASC/attribute bases, effect components, async listeners, ability tasks, debug UI | `1.0` |
| [**UnrealExtendedQuest**](UnrealExtendedQuest/) | Runtime and editor quest framework | Custom graph editor, stages/objectives, active quest saves, facts, replication, JSON I/O, simulator, search, debugger, commandlets | `1.0` |
| [**UnrealExtendedSQL**](UnrealExtendedSQL/README.md) | SQLite storage and tooling | Profiles, catalog generation, typed queries, migrations, checkpoints, co-op and worlds that friends host in turns | `0.3.0` experimental |
| [**UnrealExtendedSQLGameplay**](UnrealExtendedSQLGameplay/README.md) | Gameplay rules over SQL worlds | Typed plans, scoped transactions, 12 optional feature modules and a gameplay database editor | `0.6.0` experimental |
| [**UnrealExtendedPlayFab**](UnrealExtendedPlayFab/) | PlayFab client integration | Authentication, player data, inventory, currency, matchmaking, CloudScript, groups, analytics, async Blueprint actions | `1.0` |
| [**UnrealExtendedEOS**](UnrealExtendedEOS/) | Epic Online Services integration | Auth/connect, sessions, lobbies, matchmaking, social, stats, achievements, storage, voice, anti-cheat, e-commerce | `1.0` |
| [**UnrealExtendedSteam**](UnrealExtendedSteam/) | Steamworks, OSS, sockets, and Web API | Client/server APIs, custom online subsystem, networking, async Blueprint nodes, Web API, publishing tools | `0.1.0` |
| [**UnrealExtendedFirebase**](UnrealExtendedFirebase/README.md) | Firebase client, server Admin and GA4 analytics | Auth, Firestore, Realtime Database, Storage, Cloud Functions, real-time Remote Config, App Check, Messaging, Installations, mobile Analytics and Crashlytics, GA4 Measurement Protocol v2, Admin, platform provider, Blueprints, editor Doctor and cook checks | `0.1.0` beta |
| [**UnrealExtendedMeta**](UnrealExtendedMeta/) | Mobile and standalone Meta Quest | Opt-in Facebook App Events, login, link and photo sharing, Quest Platform provider, catalog-based unlocks and scores, entitlement, group invites, purchase reconciliation, dedicated server relay and target checks. [Validation results](Tests/IntegratedVerification.md#provider-checks) | `0.2.0` experimental |
| [**UnrealExtendedDiscord**](UnrealExtendedDiscord/README.md) | Discord Rich Presence and game invites | Shows the platform layer's presence on the player's Discord profile, pictures, group size, play time and buttons, joining friends from Discord; talks to the Discord app directly, without an SDK or a login | `0.1.0` beta |
| [**UnrealExtendedPerfSentinel**](UnrealExtendedPerfSentinel/) | Performance capture and regression analysis | Trace capture, stat harvesting, deterministic analysis, budget gates, spike evidence, editor reports | `2.0.0` beta |
| [**UnrealExtendedAtlassian**](UnrealExtendedAtlassian/) | Jira and Confluence inside the editor | Backlot workspace: docs, issues, sprint board, asset pins, inbox, annotated editor/PIE capture to Jira | `0.1.0` beta |

### Editor menu

Open **Extended Framework** on the Level Editor menu bar. Only enabled plugins with available editor tools appear here. The [message guide](UnrealExtendedFoundation/Docs/MessageMigration.md) lists the events that the plugins share.

Update the plugins together with Foundation. Each one requires Foundation 1.18 or later in the 1.x series, except Save, which requires 1.13 or later.

| Submenu | Tools |
|:--|:--|
| Analytics | Analytics Studio, Analytics Studio Settings |
| Animation | Animation Studio, Animation Validation |
| Atlassian | Backlot, Jira and Confluence commands, standalone tabs, bug reports and settings |
| EOS | Open Dev Auth Tool, Sync PIE Logins from Dev Auth Tool, Show PIE Sign-In Plan |
| Firebase | Firebase Doctor |
| Foundation | [Gameplay Event Inspector](UnrealExtendedFoundation/Docs/GameplayEventInspector.md), [Asset Inspector](UnrealExtendedFoundation/Docs/AssetManagement.md) |
| Framework | Localization Workbench, Extended Log, [Input Inspector and Audio Inspector](UnrealExtendedFramework/Docs/InputAndAudio.md) |
| Meta | Meta Doctor for phone and Quest targets, project settings |
| PerfSentinel | Capture profiles, trace recording, analysis, reports and settings |
| Quest | Quest Browser, Quest Data Display, Find in Quests 1–4, Save All Quests, Delete All Quests Text Files |
| SQL | SQL Workbench |
| SQL Gameplay | Gameplay Database |

### How the pieces fit together

Arrows point from a prerequisite to the plugins that use it. Plugins grouped in a box share the same Extended dependencies.

```mermaid
flowchart TB
    F["UnrealExtendedFoundation"]
    C["Framework"]
    G["Gameplay"]
    S["SQL"]
    SG["SQL Gameplay"]
    Game["Animation · GAS · Quest · Save"]
    Services["Discord · EOS · Firebase · Meta · PlayFab · Steam"]
    Tools["Analytics · Atlassian · Debug · Perf Sentinel"]

    F --> C
    F --> G
    C --> G
    F --> S
    F --> SG
    S --> SG
    F --> Game
    F --> Services
    F --> Tools

    classDef foundation fill:#0B3D5C,stroke:#39A9DB,color:#fff,stroke-width:2px
    classDef gameplay fill:#123524,stroke:#5AC878,color:#fff
    classDef online fill:#3D234A,stroke:#C084FC,color:#fff
    classDef tooling fill:#4A3215,stroke:#F5B942,color:#fff
    class F,C foundation
    class G,Game,S,SG gameplay
    class Services online
    class Tools tooling
```

See [Dependencies](#-dependencies) for engine plugins and [Architecture](ARCHITECTURE.md#layers) for module boundaries and loading phases.

### Plugin guides and verification

Use the [UE 5.6 and 5.8 validation script](Tests/PluginPlans/README.md) with the included PlanTrial project or your own game to build the Editor, Development and Shipping targets and check the automation results. The optional [InventorySync example](UnrealExtendedDebug/Docs/Inspection.md#inventorysync-entegrasyonu) connects the three plugins in a consuming project.

| Plugin | Guides |
|:--|:--|
| [Foundation](UnrealExtendedFoundation/README.md) | [Asset loading, packaging and trace analysis](UnrealExtendedFoundation/Docs/AssetManagement.md), [asset system plan](UnrealExtendedFoundation/Docs/UnifiedAssetSystem.md), [event migration and verification](UnrealExtendedFoundation/Docs/UnifiedEventSystem.md) and [Google Play, Apple and Xbox implementation plan](UnrealExtendedFoundation/Docs/PlatformProviderPlan.md) |
| Framework | [Modular settings](UnrealExtendedFramework/Docs/ModularSettings.md), [input, audio, profiles and PIE inspectors](UnrealExtendedFramework/Docs/InputAndAudio.md), [transition profiles and Blueprint waits](UnrealExtendedFramework/Docs/LoadingTransitions.md), [local player modals, notices, audio and validation](UnrealExtendedFramework/Docs/PlayerPresentation.md) |
| [Debug](UnrealExtendedDebug/README.md) | [Scenario execution, input replay and local reports](UnrealExtendedDebug/Docs/Playtests.md) and [inspection tools](UnrealExtendedDebug/Docs/Inspection.md) |
| [PerfSentinel](UnrealExtendedPerfSentinel/README.md) | [Session, frame and loading analysis](UnrealExtendedPerfSentinel/README.md#inspect-a-report), [performance workflow](UnrealExtendedPerfSentinel/Docs/AgentPerformanceWorkflow.md) and [migration to Foundation asset reports](UnrealExtendedPerfSentinel/Docs/AssetMigration.md) |
| Gameplay | [Placement](UnrealExtendedGameplay/Docs/Placement.md), [soft collision](UnrealExtendedGameplay/Docs/SoftCollision.md) and [network tests](UnrealExtendedGameplay/Docs/SoftCollisionTesting.md) |
| [Save](UnrealExtendedSave/README.md) | [Migrations](UnrealExtendedSave/README.md#versions-and-migrations), [cross-engine checks](UnrealExtendedSave/README.md#cross-engine-checks) for UE 5.6, 5.8 and 5.9, and [how it works inside](UnrealExtendedSave/Docs/HowItWorks.md) |
| [EOS](UnrealExtendedEOS/README.md) | [Setup and sign-in](UnrealExtendedEOS/README.md#setup), [when a call is refused, waits or fails](UnrealExtendedEOS/Docs/EOSOperations.md) |

See the [Analytics verification record](UnrealExtendedAnalytics/Docs/Verification.md) and [Firebase test guide](UnrealExtendedFirebase/README.md#local-emulators--automated-testing) for coverage and outstanding platform checks. The optional [Discord Social SDK](UnrealExtendedDiscord/Docs/DevelopmentPlan.md) is still in development.

## 🚀 Feature Highlights

### 🧩 Extended Foundation

The small shared base every plugin builds on. It uses only engine modules that every install has.

[Gameplay Event Inspector](UnrealExtendedFoundation/Docs/GameplayEventInspector.md) follows actions from Gameplay and GAS through Quest progress, SQL rewards, inventory changes, local saves and cloud sync. Open a Debug trace to find the originating step, compare retries and jump to a matching PerfSentinel report.

- **HTTP**: `FEFHttpOperation` (all common verbs plus custom ones, headers, query parameters, JSON, form or binary request bodies, text or binary response bodies (each response keeps only the form it needs), tags, timeouts, retries with capped backoff that honors `Retry-After`, no automatic retry of POST/PATCH, cancellation, URLs logged without query strings or credentials), `UEFHttpSubsystem` with a base URL, default headers and cancelling by tag, and the **Http Request** async node.
- **HTTP mock**: `FEFScopedHttpMock` answers requests from canned rules and records them, so any client built on `FEFHttpOperation` can be tested offline.
- **JSON**: read, build, path lookup (`data.items[2].name`), deep copy, file I/O, and converting any native or Blueprint struct to and from JSON.
- **Results**: `FEFResult`, one success/failure shape (source, code, message, HTTP status, retryable) that PlayFab, EOS, Steam and HTTP results convert to.
- **Async nodes**: `UEFAsyncActionBase` for Blueprint async nodes: finishes exactly once, optional timeout, cancellation through the Async Task pin. `TEFPendingCalls` and `EFCallContext` make sure two identical calls in flight each get their own result.
- **Settings**: `UEFDeveloperSettings` puts every plugin under **Project Settings → Extended Framework** and warns when a property marked `EFSecret` would ship in a `Default*.ini`.
- **Credentials**: `FEFCredentialStore` keeps developer tokens and passwords per user, encrypted with DPAPI on Windows and in the Keychain on macOS.
- **Status**: the `Extended.Status` console command reports every registered service: EOS login, PlayFab session, Steam client and game server, and HTTP requests in flight (`Extended.Status brief` for one line each). `Extended.Status.Overlay 1` draws the same on screen in development builds.
- **Message bus**. Each game instance uses `UEFMessageSubsystem` for exact, parent and all-channel listeners. [Foundation 1.18](UnrealExtendedFoundation/Docs/MessageMigration.md) supports subscriptions scoped to a single publisher and validates payload types and authority across [94 registered channels](Tests/PluginPlans/events.txt). **Publish Checked Message** reports rejection and **Listen For Any Message** observes each publication once. In development builds the log names a message that was not sent, with the reason and the fix.
- **Analytics**: `UEFAnalyticsSubsystem` batches events to every sink: log, JSON-lines file, an HTTP endpoint with offline persistence, PlayFab. It handles opt-in consent, session ids, sequence numbers and build attributes, and can forward message bus channels as events automatically.
- **Platform layer**: `UEFPlatformSubsystem` serves achievements, stats, leaderboards, per-user cloud files and presence from whichever store can serve them now. Providers come from Steam, EOS, PlayFab and Firebase, plus a built-in Local provider for the editor, store-less builds and tests. A catalog maps game ids to store ids, writes queue until a store is signed in, one write can reach several stores (**Also Send To**), and every call has a matching async Blueprint node. Discord shows the presence next to the store's own.
- **Lobbies**: `UEFLobbySubsystem` creates, finds and joins lobbies on Steam and EOS with one API, and in Play In Editor without a store: search filters, join codes, invites, member attributes, kicking, changing the owner, and sending everyone to the game server. [Guide](UnrealExtendedFoundation/Docs/Lobbies.md).
- **Logging**: the `UnrealExtendedFrameworkLog` module (`EF_LOG` category log files and the Extended Log settings).
- **Testing**: a test game instance with initialized subsystems, a wait-until latent command, and plugin fixture loading.

### 🧱 Core Framework

The core plugin supplies runtime and editor systems for game projects and `UnrealExtendedGameplay`.

**Runtime systems**

- Data-driven [modular settings](UnrealExtendedFramework/Docs/ModularSettings.md) with local, world, and player scopes, device rules, and ready-made menu rows.
- Apply, revert, reset, snapshot, synchronous save/load, and asynchronous persistence workflows.
- Graphics, audio, display, input, accessibility, language, and upscaler-oriented setting types.
- Optional compile-time integration for NVIDIA DLSS, AMD FSR variants, and Intel XeSS.
- Async Blueprint actions for delays, loops, timelines, input, gameplay tags, and character movement.
- Actor, AI, array, condition, conversion, data-table, file, input, math, monitor, perception, trace, variable, and widget libraries.
- **Extended File Access**: in shipped builds (by default), Blueprint file nodes may read only under the project, Saved and user folders and write only under Saved, plus any folders you allow. The foundation's JSON file nodes follow the same rules.
- Subtitle data, style profiles, project settings, playback, and presentation support.
- Object pooling (`UEFObjectPoolSubsystem`): acquire and release actors instead of spawning and destroying them. It covers prewarming, per-class limits, automatic release after a lifetime, `IEFPoolable` callbacks and `Extended.Pool.Stats`.
- Behavior Tree composites, decorators, services, and tasks.
- EQS contexts, generators, and tests for tactical AI queries.
- Loading screens and a desktop device profile selector for Win64, Linux and macOS.

**Editor systems**

- [Localization Workbench](UnrealExtendedFramework/Docs/Localization/README.md) supports native Slate editing, a live HUD preview, terminology and layout checks, review history, PO comparison and an [unattended release check](UnrealExtendedFramework/Docs/Localization/README.md#verification). The [offline editor prototype](UnrealExtendedFramework/Docs/Localization/Localization-Workbench.html) uses sample data.
- Log viewer for browsing and filtering Unreal log files inside the editor.
- Editor utilities and cheat-manager helpers.

### 🎮 Extended Gameplay

Composable components and actors for common action-game needs:

- **Interaction system** — server-validated interactions: `UEGInteractionSystemComponent` on the interactor, provider components/interfaces on targets, instanced `UEGInteraction` definitions (hold, provider event), latent interaction tasks (montage, hold, input release, range), tag-named input slots, and prompt widgets. A simpler `UEGInteractionComponent` + interactable actor/interface path is also included.
- [Gameplay actions](UnrealExtendedQuest/Actions.md) report completed interactions and applied placements on the authority.
- **AI state machine** — replicated stack-based state machine (`UEGStateMachineComponent`, `UEGState`) with per-actor instanced states, an explicit default state, declarative transition policy, opt-in client mirroring, and a world debug overlay.
- Cover, line-of-sight, and targeting (static and dynamic lock-on) systems.
- Footstep handling.
- Basic and advanced outline components, symbols, and helper library.
- Time dilation stack (`UEGTimeDilationSubsystem`) for slow motion and hit pause from several sources at once.
- **Soft collision** — pawns stop blocking each other and push themselves apart instead: predicted for players without a movement-component subclass (optional move-data transport for projects that have one), server-driven for AI, physics and pawn-movement pawns, up to about a thousand pawns per world, with modifiers, a montage notify, anim state tags and `Extended.Status` reporting. See [`UnrealExtendedGameplay/Docs/SoftCollision.md`](UnrealExtendedGameplay/Docs/SoftCollision.md).
- **Animation systems** — tagged anim events, swept melee hit detection with pluggable damage policies and hit pause, stacked time dilation and movement modifiers, predicted root-motion moves, Motion Warping targets from lock-on, animation sets by gameplay tag, async montage nodes, a thread-safe anim instance base, component-based actor turn in place with a single anim node, and foot-lock IK. See [`UnrealExtendedGameplay/Docs/Animation.md`](UnrealExtendedGameplay/Docs/Animation.md).
- Animation notifies for camera shake, particles, perception noise, footsteps, montage control, play rate, slow motion, movement control, and soft lock.
- **Chess minigame** — replicated chess table actor with seats and sit interaction, full rules/move generation and notation, a rule-based AI with data-driven profiles, time controls, board feedback, piece visuals, sound/animation sets, UI base widget, and debug console commands.
- **Skill-check minigame** — rotating-indicator skill checks (wrap or ping-pong sweep, hit zones) with a base widget.
- **Editor tools** — placement visualizers, turn-in-place curve editing and AnimGraph nodes for foot lock and turning in place.

### 🎞️ Extended Animation

[Animation](UnrealExtendedAnimation/README.md) has its own playback runtime and shaders. It runs independently of the montage helpers and AnimGraph nodes in [Gameplay](UnrealExtendedGameplay/Docs/Animation.md).

- Bind a rig, bake motion and layer actions in a [Motion Program](UnrealExtendedAnimation/Motion.md).
- Open **Extended Framework → Animation → Animation Studio**, select a Motion Program with **Ctrl+O** and press **Space** to preview it. The [editor guide](UnrealExtendedAnimation/Editor.md) covers the authoring tools.
- Add **EAnim Surface** and **EAnim Playback** to a Blueprint for playback. Check the [rendering guide](UnrealExtendedAnimation/Rendering.md) before selecting a rendering path.

### 🗃️ Extended SQL

Use [SQL](UnrealExtendedSQL/README.md) for authored catalogs and persistent worlds. Use [Save](UnrealExtendedSave/README.md) for slot-based snapshots of actors and objects. Each plugin works independently.

- Create a profile in [SQL Studio](UnrealExtendedSQL/Studio.md), [generate typed calls](UnrealExtendedSQL/Generation.md) and [stage the catalogs](UnrealExtendedSQL/Cooking.md) for a packaged build.
- Plan [save migrations](UnrealExtendedSQL/Persistence.md) when a schema changes. See [networking](UnrealExtendedSQL/Networking.md) for server-authoritative co-op.
- Let friends take turns hosting a [shared world](UnrealExtendedSQL/SharedWorlds.md). Your project connects it to an online service.

### 🎲 Extended SQL Gameplay

[SQL Gameplay](UnrealExtendedSQLGameplay/README.md) runs plans against a scope in a persistent world. A plan can grant an item, apply an effect and advance a quest in one transaction. The game supplies identity, time and rules for what each player can see.

- Build plans with [typed Blueprint nodes or C++ structs](UnrealExtendedSQLGameplay/Docs/TypedSteps.md). On the host, use **Watch Gameplay Scope** for [scheduled work](UnrealExtendedSQLGameplay/Docs/HostWork.md).
- Create a blank [gameplay database](UnrealExtendedSQLGameplay/Docs/Editor.md) or open your own in **Extended Framework → SQL Gameplay → Gameplay Database**.
- **Editor integration** — the [editor](UnrealExtendedSQLGameplay/Docs/Editor.md) writes design tables. Your project must convert those rows into plans for the runtime.

### 💾 Extended Save

Save games for any genre, standalone on the foundation. Steam is optional:

- **What gets saved:**
  - save objects: the game's own `USaveGame` classes with everything in them, such as money, quests and an inventory;
  - actors with a **Saveable** component: their SaveGame variables and their components', the transform, and whether a placed actor was destroyed;
  - actors spawned at run time, which are spawned again on load, and what points to them;
  - each player's pawn, controller and state, also in co-op;
  - objects that implement `IESaveable`.
- **Exact values:** every kind of variable, also in structs, lists and maps, and objects that live in them. Renamed and changed variables of old saves still find their place.
- **A profile beside the slots** for unlocks and lifetime stats. Loading an old slot takes nothing away from it, and the profiles of two machines are merged.
- **Slots for menus:** each slot carries its display name, time, play time, level, a thumbnail and extra fields, and can be listed without loading it. A thumbnail is read when a menu asks for it.
- **Crash-safe:** each save writes over the older of two copies and ends with a checksum. Loading falls back to the backup when the newest copy is damaged or cut short.
- **Versioned:** `UESaveMigration` steps upgrade old saves, and saves from newer builds are refused.
- **Streaming levels:** their state is kept while they are unloaded.
- **Saving when it suits the game:** at a call, soon with **Request Save**, at once, on a timer, or when the player closes the window. All of it can be blocked for a reason (cutscene, final fight).
- **Steam saves:** turn on **Save to Steam**, and every slot and the profile are kept on Steam Cloud too, per Steam user, across machines and offline. Needs **Unreal Extended Steam**; see [Steam](UnrealExtendedSave/README.md#steam).
- **Other cloud stores** (EOS, Firebase) through the platform layer, with a conflict policy and uploads that are tried again.
- **Look into any save:** the console command `Extended.Save.Dump` writes it as text, and the log names what is not saved.

### 📊 Extended Analytics

Open **Extended Framework → Analytics → Analytics Studio → Report sample**. Select **Failure rate** to inspect the two failed attempts, then compare builds A and B. You can also [generate the interactive report offline](UnrealExtendedAnalytics/README.md#run-without-unreal) without starting Unreal.

[Local recording](UnrealExtendedAnalytics/Docs/Recording.md) is off by default. Each game instance needs host authorization for the active account and granted Foundation consent. Foundation closes Studio permissions immediately when the account changes. Use **Try Start Local Recording** to see why a grant failed. The optional Blueprint and C++ helpers send events through Foundation to all configured destinations. Disable independent sinks and providers for a local-only trial.

### 🛠️ Extended Debug

Debug tools for packaged development builds, compiled out of Shipping:

- Cheats from C++ or Blueprint, run with `Extended.Cheat <Name> args` or from the menu. **Run On Server** cheats are sent to the server for the player who asked.
- In-game debug menu (F10 or both thumbsticks) with cheats by category, live `Extended.Status`, message bus traffic, analytics events and watches.
- On-screen watches (`EDBG_WATCH`, **Set Debug Watch**).
- Built-in cheats for time dilation, status, achievements and analytics consent. Every cheat used is recorded as an analytics event.

### ⚡ Extended GAS

A focused extension layer over Unreal's Gameplay Ability System:

- Base ability-system component, attribute set, and gameplay ability classes.
- One [gameplay action](UnrealExtendedQuest/Actions.md) per server ability commit, carrying the ability’s asset tags.
- Data-driven ability sets for granting abilities, effects, and attributes.
- Blueprint function library for common GAS operations.
- Effect components for attribute requirements, attribute mutations, and ability activation.
- Async listeners for attributes, cooldowns, effect stacks, and gameplay-tag changes.
- Ability tasks for timers, per-frame work, curves, montage events, rotation, look-at behavior, and component movement.
- Regeneration magnitude calculation and an ability debug widget.

### 🗺️ Extended Quest

A server-authoritative, graph-authored quest system with a dedicated editor:

- Quest graphs composed from stages, objectives, start/end nodes, custom nodes, predicates, events, and directives.
- Replicated immutable view snapshots for client UI.
- [Route Gameplay and GAS actions to quests](UnrealExtendedQuest/Actions.md) with an optional Data Asset that selects the event tag and the player or world audience.
- [Save and resume active quests](UnrealExtendedQuest/README.md) with per-track history, tracker progress and remaining time. The server restores a whole batch without replaying stage entry or rewards.
- Facts, roles, target registry, clocks, memory, trackers, and gameplay-event processing.
- Runtime simulation and diagnostics.
- JSON parsing and writing for quest data pipelines.
- Quest Browser, graph search, details customization, custom thumbnails, and graph tooling.
- Gameplay Debugger integration.
- Validation and statistics commandlets for automation and CI.
- Included Python utilities for human-text conversion, spell checking, and legacy orientation workflows.

### ☁️ Extended PlayFab

A subsystem-oriented PlayFab integration with matching asynchronous Blueprint actions:

- Authentication and account linking.
- Player profile, player data, shared data, characters, entity files, and ID lookup.
- Inventory, virtual currency, trading, content delivery, and title data/news.
- Friends, groups, messages, push notifications, and segmentation.
- Statistics, leaderboards, analytics, reporting, and advertising.
- Matchmaking and CloudScript execution.
- Connection monitoring and shared typed responses.

### 🌐 Extended EOS

Epic Online Services features organized into focused runtime subsystems:

- EOS Auth and Connect login flows.
- Sessions, lobbies, search coordination, and matchmaking.
- Friends, presence, and user information. Chat channels stay on the player's own machine, because EOS has no text chat.
- Achievements, stats, and leaderboards.
- Player Data Storage and Title Storage.
- P2P networking, voice, UI overlay, and custom invites.
- Sanctions, reports, metrics, progression snapshots, and anti-cheat client/server support.
- E-commerce catalog, entitlement, ownership, and checkout support.
- Shared result types plus asynchronous Blueprint actions.

### 🔥 Extended Steam

A desktop-focused Steam integration split into small runtime and editor modules:

- Steamworks lifecycle ownership and shared typed APIs.
- Custom `OnlineSubsystemExtendedSteam` implementation.
- Identity, sessions, friends, presence, achievements, leaderboards, cloud storage, external UI, voice, auth, and encrypted app-ticket interfaces.
- Client, game-server, inventory, input, matchmaking, server browser, networking, remote play, screenshots, stats, storage, UGC, timeline, video, voice, and utility subsystems.
- Steam Networking Sockets subsystem, socket implementation, and net driver.
- Async Blueprint actions for major Steam interfaces.
- HTTP/JSON Steam Web API clients covering apps, economy, inventory, leaderboards, lobbies, microtransactions, news, published files, remote storage, users, and user stats.
- Editor publishing workflow for Steam content builds; the Steam login password is kept in the OS credential store, never in project config.

> [!WARNING]
> Steam modules are restricted to **Win64, Linux, and macOS** by the plugin descriptor. Access to and redistribution of the Steamworks SDK are governed by Valve's terms.

### 🔥 Extended Firebase

Firebase provides client, server Admin and Blueprint APIs. Its editor tools use the shared menu.

- **SDK-free REST default on desktop** (Win64, macOS, Linux) with retries, per-path write ordering, circuit breakers, Server-Sent Events (SSE) listeners for Realtime Database, and resumable Cloud Storage uploads.
- **Native Firebase C++ SDK (`14.2.0`)** on Android/iOS and opt-in on desktop for offline Firestore persistence and native `OnDisconnect`.
- **Server-side Admin (`ExtendedFirebaseAdmin`)** built directly on UE's OpenSSL: `RS256` JWT signing and ID token verification, custom token minting, OAuth2/ADC/metadata-server credentials, keyless IAM signing, Cloud Storage V4 Signed URLs, and full Admin service clients (compiled out of Game Shipping by default).
- **Platform provider & GA4 analytics sink:** exposes Cloud Storage (for `UnrealExtendedSave`), Stats, Leaderboards (`Direct` or `Callable`), Achievements, Presence, and GA4 Measurement Protocol v2 through Foundation's shared contracts.
- **Blueprints & editor tooling:** async Blueprint actions, owner-bound listener nodes, `CustomThunk` struct-to-Firestore codecs, Config Importer, Editor Doctor, Credential Store panel, Cook Security Check, and a ready-to-run local Emulator + Security Rules + reference TypeScript Cloud Functions template in `Resources/FirebaseProject/`.

> [!NOTE]
> See the [Firebase plugin README](UnrealExtendedFirebase/README.md) for Firebase project setup, optional C++ SDK `14.2.0` download instructions, Windows MSVC toolchain notes, emulator testing, and security guidance.

### 💬 Extended Discord

Discord Rich Presence and game invites, through the Discord app on the player's own computer. There is no SDK to add and no login, only an Application ID to set:

- The presence a game sets through the platform layer shows on the player's Discord profile as well, without any Discord code.
- `UEDiscordSubsystem` adds pictures, the group size, play time or a countdown, and buttons, from C++ and Blueprint.
- Friends can join from Discord or ask to. Discord can also start the game for an invite.
- It connects whenever the player starts Discord, keeps to Discord's limits, and does nothing where there is no Discord app: on consoles, phones and dedicated servers.

See the [Discord plugin README](UnrealExtendedDiscord/README.md) for the setup.

### 📋 Extended Atlassian

A native Slate **Backlot** workspace for Jira and Confluence Cloud inside the editor — no embedded browser:

- **Docs** — Confluence page tree and search, structured editing, page operations, comments, and linked Jira work.
- **Issues / Issue Detail** — Jira filters and views, inline transitions, create/edit/delete with Undo, activity, and comments.
- **Board** — active-sprint columns, card CRUD, estimates, WIP limits, transitions, and ranking.
- **Pins** — shared Unreal asset, level, Blueprint, and page pins with collaborative threads, stored as versioned Confluence content properties.
- **Inbox** — synthesized per-user notifications with read, dismiss, and archive.
- **Capture** — `Ctrl+Shift+B` / `Cmd+Shift+B` screenshots of the PIE or editor viewport with PIN/BOX/BLUR annotations, engine/level/camera/source-control context, and log tails, filed directly as Jira issues.
- Per-user credentials stored outside project config (DPAPI-protected on Windows), permission-aware actions, draft preservation on failure, and rate-limit handling.

> [!NOTE]
> Atlassian Cloud only (`https://<site>.atlassian.net`); Jira/Confluence Server and Data Center are not supported. See the [Atlassian plugin README](UnrealExtendedAtlassian/README.md) for setup, configuration, and troubleshooting.

### 📈 Perf Sentinel

Performance tooling for repeatable capture, analysis, and reporting:

- Unreal Insights trace capture orchestration.
- Runtime monitoring and stat harvesting.
- Scenario names, capture profiles, budget profiles, and analysis requests.
- Deterministic external analysis through the included Python runner.
- Regression gates, worst-frame evidence, spike snapshots, and report generation.
- Editor menu, report viewer, and analyze commandlet.
- Console-driven workflows suitable for local profiling or automation.

```text
PerfSentinel.StartCapture MyScenario
PerfSentinel.StopCapture
PerfSentinel.AnalyzeLastTrace
PerfSentinel.AnalysisStatus
```

## 📋 Requirements

| Requirement | Notes |
|:--|:--|
| Unreal Engine | Main target **5.8**. The maintainer also reported a suite-wide **5.9** compile before the Foundation 1.15 update. See [Analytics verification](UnrealExtendedAnalytics/Docs/Verification.md) for the current coverage. [Atlassian](UnrealExtendedAtlassian/README.md) documents UE 5.6. See the experimental plugin targets below. |
| Project type | C++ project, or a Blueprint project converted to C++ by adding a native class |
| Toolchain | A compiler supported by the engine version and target platform you are building |
| Engine plugins | See the [descriptor dependencies](#-dependencies) for each plugin. |
| Service accounts | Required only for the online provider you enable |
| Steamworks SDK | Obtain through an authorized Steamworks account and follow [the Steam plugin license](UnrealExtendedSteam/LICENSE) |
| Firebase C++ SDK *(optional on desktop)* | Desktop runs SDK-free over REST; download Firebase C++ SDK `14.2.0` for mobile or opt-in native desktop (Apache 2.0) |

### Experimental plugins

| Plugin | Documented test environment | Setup |
|:--|:--|:--|
| [Analytics](UnrealExtendedAnalytics/README.md) | [Linux C++20 and SQLite checks](UnrealExtendedAnalytics/Docs/Verification.md). [UE 5.8 and 5.9 hosts](UnrealExtendedAnalytics/Docs/Host.md). | [Test with the sample](UnrealExtendedAnalytics/README.md#try-the-sample). |
| [Animation](UnrealExtendedAnimation/README.md) | UE 5.6.1, Win64, D3D12 SM6 for rendering | Use the [trial project](UnrealExtendedAnimation/Tests/PrepareTrial.ps1) to check target hardware. |
| [SQL](UnrealExtendedSQL/README.md) | UE 5.6.1, Win64 | Enable SQLiteCore. The [authoring tools](UnrealExtendedSQL/Tools/README.md) use Python 3.11+ with SQLite 3.37+. |
| [SQL Gameplay](UnrealExtendedSQLGameplay/README.md) | UE 5.6.1, Win64 | Enable SQL and SQLiteCore. Use Python 3.11+ to [generate a persistent profile](UnrealExtendedSQLGameplay/README.md#persist-a-world). |

Validate other engine versions, platforms and rendering backends in your own project.

## 📦 Installation

### Option A — clone into a project

From the root of your Unreal project:

```bash
git clone https://github.com/ElderDeveloper/UnrealExtendedFramework.git Plugins/ExtendedFramework
```

The resulting layout should be:

```text
YourProject/
├── YourProject.uproject
└── Plugins/
    └── ExtendedFramework/
        ├── UnrealExtendedFoundation/
        ├── UnrealExtendedFramework/
        ├── UnrealExtendedGameplay/
        ├── UnrealExtendedAnimation/
        ├── UnrealExtendedGAS/
        ├── UnrealExtendedQuest/
        ├── UnrealExtendedSave/
        ├── UnrealExtendedAnalytics/
        ├── UnrealExtendedDebug/
        ├── UnrealExtendedSQL/
        ├── UnrealExtendedSQLGameplay/
        ├── UnrealExtendedPlayFab/
        ├── UnrealExtendedEOS/
        ├── UnrealExtendedSteam/
        ├── UnrealExtendedFirebase/
        ├── UnrealExtendedDiscord/
        ├── UnrealExtendedMeta/
        ├── UnrealExtendedPerfSentinel/
        └── UnrealExtendedAtlassian/
```

### Option B — download a source archive

1. Download and extract the repository.
2. Place the extracted folder at `YourProject/Plugins/ExtendedFramework`.
3. Confirm that each selected plugin's `.uplugin` file is below that directory.
4. Preserve `Tests/.ubtignore` in Animation, SQL and SQL Gameplay so UnrealBuildTool skips their test directories.

### Enable and build

1. Open **Edit → Plugins** in Unreal Editor.
2. Search by plugin name, for example **Unreal Extended SQL Gameplay**.
3. Enable only the plugins you intend to use.
4. Restart the editor when prompted.
5. Regenerate project files if necessary, then build the editor target.

You can also enable plugins directly in your `.uproject`:

```json
{
  "Plugins": [
    { "Name": "UnrealExtendedFoundation", "Enabled": true },
    { "Name": "UnrealExtendedFramework", "Enabled": true },
    { "Name": "UnrealExtendedGameplay", "Enabled": true },
    { "Name": "UnrealExtendedGAS", "Enabled": true },
    { "Name": "UnrealExtendedQuest", "Enabled": true }
  ]
}
```

> [!TIP]
> If you copy individual folders, include `UnrealExtendedFoundation` with any other plugin. For Gameplay, also copy `UnrealExtendedFramework`. For SQL Gameplay, also copy `UnrealExtendedSQL`. The descriptors enable these prerequisites when the folders are present.

## 🔗 Dependencies

These are the plugin dependencies in the `.uplugin` files. The middle column omits the `UnrealExtended` prefix. See the C++ Module Reference below for `Build.cs` names.

| Plugin | Extended dependencies | Other plugin dependencies |
|:--|:--|:--|
| UnrealExtendedFoundation | — | — *(engine modules only)* |
| UnrealExtendedFramework | Foundation | EnhancedInput. Optional plugins include Cascade, DLSS, StreamlineDLSSG and FSR (Win64). |
| UnrealExtendedGameplay | Foundation, Framework | Niagara, MotionWarping, ProceduralMeshComponent, Cascade *(optional)* |
| UnrealExtendedAnimation | Foundation | — |
| UnrealExtendedGAS | Foundation | GameplayAbilities, EnhancedInput |
| UnrealExtendedQuest | Foundation | GameplayTagsEditor *(editor only)* |
| UnrealExtendedSave | Foundation. Steam is needed only for Steam saves. | — |
| UnrealExtendedSQL | Foundation | SQLiteCore |
| UnrealExtendedSQLGameplay | Foundation, SQL | SQLiteCore |
| UnrealExtendedAnalytics | Foundation | SQLiteCore (Editor targets only) |
| UnrealExtendedDebug | Foundation | — |
| UnrealExtendedPlayFab | Foundation | — |
| UnrealExtendedEOS | Foundation | OnlineSubsystem, OnlineSubsystemUtils, OnlineSubsystemEOS, EOSShared, EOSVoiceChat, AudioCapture, EnhancedInput |
| UnrealExtendedSteam | Foundation | OnlineSubsystem, OnlineSubsystemUtils |
| UnrealExtendedFirebase | Foundation | AndroidPermission *(optional, Android only)* |
| UnrealExtendedMeta | Foundation | OculusPlatform (Quest Android target only, external SDK). See [build profiles](UnrealExtendedMeta/README.md#choose-the-package). |
| UnrealExtendedDiscord | Foundation | — |
| UnrealExtendedPerfSentinel | Foundation | ToolsetRegistry *(optional, editor only)* |
| UnrealExtendedAtlassian | Foundation | — |

The [core build rules](UnrealExtendedFramework/Source/UnrealExtendedFramework/UnrealExtendedFramework.Build.cs) detect vendor upscalers at compile time, including the older `FSR3` and `FSR4` names and `XeSS`.

## 🛠️ Quick Start

### Use the core module from C++

Add the module to your game's `Build.cs`:

```csharp
PublicDependencyModuleNames.AddRange(new[]
{
    "Core",
    "CoreUObject",
    "Engine",
    "UnrealExtendedFramework"
});
```

Then change a modular setting, which is applied and saved at once:

```cpp
#include "GameplayTagContainer.h"
#include "ModularSettings/EFModularSettingsLibrary.h"

void AMyPlayerController::SetMasterVolume(float Volume)
{
    const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Audio.MasterVolume"));
    UEFModularSettingsLibrary::SetModularFloat(this, Tag, Volume);
}
```

The saved settings need no call: they load and apply when the game instance starts.

### Call a web API

From Blueprint, use **Http Request** (an async node with On Success / On Failure), or build the request with **Make Json Http Request** (or **Make Form Http Request** for an HTML form, **Make Custom Verb Http Request** for a verb such as PURGE) and read the result with **Get Response Json**, or its raw bytes from **Body Bytes** for an image or file. A response keeps only one form of its body: text for JSON and other text types, Body Bytes for everything else. Set the request's **Response Body Mode** to choose, and **Get Response Text** reads the text from either. From C++, add `ExtendedFoundation` to your module's dependencies and:

```cpp
#include "Http/EFHttpLibrary.h"
#include "Http/EFHttpSubsystem.h"
#include "Json/EFJsonLibrary.h"

void UMyLeaderboardClient::FetchTop(UObject* WorldContext)
{
    UEFHttpSubsystem* Http = UEFHttpSubsystem::Get(WorldContext);
    if (!Http)
    {
        return;
    }
    Http->SetBaseUrl(TEXT("https://api.example.com/v1"));

    FEFHttpRequest Request;
    Request.Url = TEXT("leaderboards/top");
    Request.QueryParameters.Add(TEXT("limit"), TEXT("10"));
    Request.MaxRetries = 2;

    Http->Send(Request, [](const FEFHttpResponse& Response)
    {
        FEFJsonObject Body;
        if (Response.IsSuccess() && UEFHttpLibrary::GetResponseJson(Response, Body))
        {
            FEFJsonValue FirstName;
            UEFJsonLibrary::TryGetFieldByPath(Body, TEXT("entries[0].name"), FirstName);
        }
    });
}
```

`FEFHttpOperation::Start` sends a request without a game instance, for editor tools and other modules. POST and PATCH are not retried unless the request allows it, because a retried non-idempotent request can be applied twice.

### Configure modular settings

1. Create one or more **Modular Settings Container** data assets.
2. Add instanced setting objects to each container.
3. Open **Project Settings → Extended Framework → Extended Settings**.
4. Assign containers to the local, world, or player scope.
5. Build the settings page from the row widgets, or from the Blueprint nodes of the settings library.

Saved settings load and apply by themselves. The [guide](UnrealExtendedFramework/Docs/ModularSettings.md) covers the confirm flow, device rules, every built-in setting and settings of your own.

For independent scene and output sizes, enable **Render Settings** in Extended Settings. See [Render modes and supersampling](UnrealExtendedFramework/Docs/RenderSettings.md) for a 4K scene on a 1080p display, UMG preview and rollback, dynamic resolution and the PIE Render Inspector.

### Start authoring quests

1. Enable `UnrealExtendedQuest` and restart the editor.
2. Create a Quest Graph asset from the Content Browser.
3. Author stages, objectives, transitions, predicates, events, and directives in the graph editor.
4. Add an `EGQuestComponent` to the authoritative gameplay owner.
5. Drive UI from replicated quest snapshots and treat snapshot-change events as a signal to reread current state.
6. Use the Quest Browser, simulator, search, Gameplay Debugger category, and validation commandlet during development.

### Try a SQL Gameplay plan

1. On Win64, enable `UnrealExtendedSQLGameplay` with its prerequisites. Add the following to `Config/DefaultGame.ini` and restart the editor.

   ```ini
   [ExtendedSQLGameplay]
   +Features=items
   +Features=loot
   ```

2. In Blueprint, call **Open Gameplay Sandbox** with profile `trial` for a disposable world.
3. Run the [first inventory plan](UnrealExtendedSQLGameplay/README.md#first-run) with **Run Gameplay Plan**. The final step should report five units of ore in the bag.

For C++, start with `ExtendedSQLRules` and add the modules that own the [typed steps](UnrealExtendedSQLGameplay/Docs/TypedSteps.md) you use.

### Configure an online provider

Find the following settings under **Project Settings → Extended Framework**.

| Provider | Project Settings section | Primary settings class |
|:--|:--|:--|
| EOS | Extended Framework → Extended EOS. The credentials belong in the engine's Plugins → Online Subsystem EOS, see the [EOS setup](UnrealExtendedEOS/README.md#setup) | `UEEOSSettings` |
| PlayFab | Extended Framework → Extended PlayFab | `UEPFSettings` |
| Steam client | Extended Framework → Extended Steam | `UESteamSettings` |
| Steam Web API | Extended Framework → Extended Steam Web | `UESteamWebSettings` |
| Steam publishing | Extended Framework → Extended Steam Publish | `UESteamPublishSettings` |
| Meta | Extended Framework → Meta | `UEMetaSettings` |
| Firebase client | Extended Framework → Extended Firebase | `UEFBSettings` |
| Firebase Admin | Extended Framework → Extended Firebase Admin | `UEFBAdminSettings` |
| Firebase build / SDK | Extended Framework → Extended Firebase Build | `UEFBBuildSettings` |
| Discord | Extended Framework → Extended Discord | `UEDiscordSettings` |
| Perf Sentinel | Extended Framework → Extended Perf Sentinel | `UPerfSentinelSettings` |
| Quest editor | Extended Framework → Extended Quest | `UEGQuestPluginSettings` |
| Subtitles | Extended Framework → Extended Subtitle Settings | `UEFSubtitleProjectSettings` |
| Atlassian | Extended Framework → Extended Atlassian | `UExtendedAtlassianSettings` |
| Extended Log | Extended Framework → Extended Log | `UEFLogSettings` |
| File access | Extended Framework → Extended File Access | `UEFFileAccessSettings` |
| Platform layer (provider order, several stores at once, catalog, Local provider, lobbies) | Extended Framework → Extended Platform | `UEFPlatformSettings` |
| Analytics (consent, sinks, forwarded channels) | Extended Framework → Extended Analytics | `UEFAnalyticsSettings` |
| Local recording, imports and mappings | Extended Framework → Analytics Studio | `UEAStudioSettings` |
| Save games | Extended Framework → Extended Save | `UESaveSettings` |
| Debug tools | Extended Framework → Extended Debug | `UEDbgSettings` |
| Object pool | Extended Framework → Extended Object Pool | `UEFObjectPoolSettings` |

Configure only one provider at a time, verify its authentication flow in a development environment, and add the rest after the base path is stable.

## 🧑‍💻 C++ Module Reference

The 19 descriptors list 72 modules across all targets. Add the module that owns the API you include to your `Build.cs`. Platform, target and loading restrictions are in each plugin's `.uplugin`.

| Capability | Module name |
|:--|:--|
| Foundation: HTTP, JSON, results, async, settings, credentials, status, messages, analytics, platform layer, test helpers | `ExtendedFoundation` |
| Foundation: `EF_LOG` logging | `UnrealExtendedFrameworkLog` |
| Shared Level Editor menu | `ExtendedFoundationEditor` |
| Checked message Blueprint node (uncooked targets) | `ExtendedFoundationNodes` |
| Gameplay analytics helpers and opt-in desktop recording | `ExtendedAnalytics` |
| Analytics Studio, session playback, SQLite library and reports | `ExtendedAnalyticsEditor` |
| Core runtime | `UnrealExtendedFramework` |
| Core editor tools (UncookedOnly) | `UnrealExtendedFrameworkEditor` |
| Desktop profile selection (RuntimeNoCommandlet) | `ExtendedDeviceProfileSelector` |
| Gameplay systems | `UnrealExtendedGameplay` |
| Gameplay editor and AnimGraph nodes (UncookedOnly for the nodes) | `UnrealExtendedGameplayEditor`, `UnrealExtendedGameplayAnimGraph` |
| Animation playback and shader registration | `ExtendedAnimation`, `ExtendedAnimationShaders` |
| Animation asset editors | `ExtendedAnimationEditor` |
| GAS extensions | `UnrealExtendedGAS` |
| Quest runtime | `UnrealExtendedQuest` |
| Quest editor (UncookedOnly) | `UnrealExtendedQuestEditor` |
| SQL sessions, catalogs and world storage | `ExtendedSQL` |
| SQL networking (Win64) | `ExtendedSQLNet` |
| SQL Blueprint nodes (UncookedOnly) and editor (Win64) | `ExtendedSQLNodes`, `ExtendedSQLEditor` |
| SQL Gameplay rules and plans | `ExtendedSQLRules` |
| SQL Gameplay items, loot and character state | `ExtendedSQLItems`, `ExtendedSQLLoot`, `ExtendedSQLAttributes`, `ExtendedSQLEffects`, `ExtendedSQLProgression` |
| SQL Gameplay conversations, quests and actions | `ExtendedSQLDialogue`, `ExtendedSQLQuests`, `ExtendedSQLDynamicActions`, `ExtendedSQLInteractions` |
| SQL Gameplay world simulation | `ExtendedSQLDirector`, `ExtendedSQLScenarios`, `ExtendedSQLSimulation` |
| SQL Gameplay database editor | `ExtendedSQLGameplayEditor` |
| Save games | `ExtendedSave` |
| Debug tools | `ExtendedDebug` |
| PlayFab | `UnrealExtendedPlayFab` |
| EOS shared types/settings | `ExtendedEOSShared` |
| EOS runtime services | `UnrealExtendedEOS` |
| EOS Blueprint async actions | `ExtendedEOSBlueprints` |
| EOS editor and automation tests (UncookedOnly for tests) | `ExtendedEOSEditor`, `ExtendedEOSTesting` |
| Steam shared types/settings | `ExtendedSteamShared` |
| Steam client APIs | `UnrealExtendedSteam` |
| Steam online subsystem | `OnlineSubsystemExtendedSteam` |
| Steam sockets | `ExtendedSteamSockets` |
| Steam Web API | `ExtendedSteamWeb` |
| Steam Blueprint async actions | `ExtendedSteamBlueprints` |
| Steam editor and automation tests (UncookedOnly for tests) | `ExtendedSteamEditor`, `ExtendedSteamTesting` |
| Firebase shared types/settings/codecs | `ExtendedFirebaseShared` |
| Firebase REST transport & endpoints | `ExtendedFirebaseRest` |
| Firebase client runtime & platform provider | `ExtendedFirebase` |
| Firebase server Admin (Win64/Mac/Linux) | `ExtendedFirebaseAdmin` |
| Firebase client Blueprint actions & library | `ExtendedFirebaseBlueprints` |
| Firebase Admin Blueprint actions (Win64/Mac/Linux) | `ExtendedFirebaseAdminBlueprints` |
| Firebase editor tooling (importer, Doctor, cook check) | `ExtendedFirebaseEditor` |
| Firebase automation tests (UncookedOnly) | `ExtendedFirebaseTesting` |
| Meta portable API, consent and Blueprint actions | `ExtendedMeta`, `ExtendedMetaBlueprints` |
| Meta mobile and Quest adapters | `ExtendedMetaMobile`, `ExtendedMetaQuest` |
| Meta dedicated server only | `ExtendedMetaServer` |
| Meta editor and automation | `ExtendedMetaEditor`, `ExtendedMetaTesting` |
| Discord | `ExtendedDiscord` |
| Perf Sentinel runtime | `UnrealExtendedPerfSentinel` |
| Perf Sentinel editor | `UnrealExtendedPerfSentinelEditor` |
| Atlassian API, models, credentials | `UnrealExtendedAtlassian` |
| Atlassian Backlot editor UI | `UnrealExtendedAtlassianEditor` |

Keep `Editor` and `UncookedOnly` modules out of shipping targets. All SQL Gameplay modules are Win64-only. `ExtendedSQLRules` loads at startup and enables features selected in `DefaultGame.ini`. See [module loading](ARCHITECTURE.md#modules-and-buildcs).

## 🧪 Testing and Validation

The [30 December integration checks](Tests/IntegratedVerification.md) cover the merged branches, the engine versions exercised and the remaining release checks. [PlanTrial results](Tests/PluginPlans/Verification.md) cover input, audio, loading, Debug and PerfSentinel.

[Analytics verification](UnrealExtendedAnalytics/Docs/Verification.md) covers the journal, import, SQLite index, reports and exports on Linux and Windows. The [Win64 trial](UnrealExtendedAnalytics/Docs/Host.md) prepares enabled and disabled projects and can also exercise PIE, travel and reopening the library.

[Meta verification](UnrealExtendedMeta/README.md#automation) separates offline checks, host automation and signed device tests. Keep the plugin disabled unless the consuming target is configured. The mobile and Quest SDKs have separate distribution terms.

Run the automation groups for the plugins enabled in your project. HTTP clients can use `FEFScopedHttpMock` for offline tests. Some experimental plugins also provide dedicated test projects.

### From the editor

1. Open **Tools → Test Automation**.
2. Disable smoke-only filtering if you want the full set.
3. Filter for `ExtendedFoundation`, `ExtendedFramework`, `UnrealExtended`, `ExtendedAtlassian`, `QuestPlugin` or `PerfSentinel`.
4. Run the relevant group before integrating a plugin update.

### From the command line

```powershell
UnrealEditor-Cmd.exe YourProject.uproject `
  -ExecCmds="Automation RunTests ExtendedFoundation+ExtendedFramework+UnrealExtended+ExtendedAtlassian+QuestPlugin+PerfSentinel" `
  -unattended -nop4 -NullRHI -TestExit="Automation Test Queue Empty"
```

Quest content can additionally be checked with the included validation and statistics commandlets. Perf Sentinel can be driven by console commands or its analyze commandlet for repeatable performance gates. Atlassian ships network-free parity and visual golden-capture suites (`ExtendedAtlassian.Parity`, `ExtendedAtlassian.Visual.GoldenCapture`). Firebase includes opt-in local Emulator (`-FirebaseRunEmulatorTests`) and Security Rules test suites under `UnrealExtendedFirebase/Resources/FirebaseProject/`.

### Dedicated test projects

- **Animation** — follow the [trial instructions](UnrealExtendedAnimation/README.md). Run logic checks with NullRHI and check rendering separately with D3D12 SM6. The [frame timing report](UnrealExtendedAnimation/Tests/Evidence/FrameTiming/README.md) describes the tested hardware.
- **SQL** — run the [tooling and native checks](UnrealExtendedSQL/README.md#verification) and verify staging and recovery with your own profiles.
- **SQL Gameplay** — run the [plugin checks](UnrealExtendedSQLGameplay/README.md#acceptance) with the features enabled. Use [scenario tests](UnrealExtendedSQLGameplay/Docs/Testing.md) for project-specific rules.

## 🔐 Credentials and Security

Online integrations can expose privileged operations if configured carelessly.

- Never ship PlayFab secret keys, Atlassian API tokens, Steam publisher Web API keys, service-account credentials, or private signing material in a client build.
- Treat client-visible identifiers and authentication tokens according to the provider's current security guidance.
- Prefer server-authoritative calls for inventory grants, currency mutation, moderation, progression, and other trusted operations.
- Keep development, staging, and production service configurations separate.
- Store publishing credentials in your operating-system credential store or CI secret manager. `FEFCredentialStore` does this for editor tools (DPAPI on Windows, Keychain on macOS). Encryption with a key embedded in a client or editor module is obfuscation, not a security boundary.
- File-system Blueprint nodes are limited to safe folders in shipped builds (**Extended File Access**, default `ShippingOnly`). A shipped game that writes outside `Saved` must add the folder there or set the mode to `Off`.
- Mark settings properties that could hold a secret with `meta = (EFSecret)`; the editor warns when one would be saved to a `Default*.ini`, which ships with the game.
- Review packaged configuration and staged files before every release.

## 🗂️ Repository Layout

```text
ExtendedFramework/
├── UnrealExtendedFoundation/      # Shared base: log, HTTP, JSON, results, async, settings, credentials, messages, analytics, platform
├── UnrealExtendedFramework/       # Core runtime + editor systems
├── UnrealExtendedGameplay/        # Reusable gameplay systems
├── UnrealExtendedAnimation/       # Motion Programs, playback, shaders and native editors
├── UnrealExtendedGAS/             # Gameplay Ability System extensions
├── UnrealExtendedQuest/           # Quest runtime + custom editor
├── UnrealExtendedSave/            # Save games: slots, profile, save objects, saveable actors, migrations, Steam and cloud
├── UnrealExtendedSQL/             # SQLite catalogs, transactional worlds, networking and tools
├── UnrealExtendedSQLGameplay/     # Rules, optional gameplay features and database editor
├── UnrealExtendedAnalytics/       # Local recording and the Analytics Studio dashboard
├── UnrealExtendedDebug/           # Cheats, debug menu, watches for development builds
├── UnrealExtendedPlayFab/         # PlayFab services + async Blueprint nodes
├── UnrealExtendedEOS/             # EOS services + Blueprint layer
├── UnrealExtendedSteam/           # Steamworks, OSS, sockets, Web API, editor
├── UnrealExtendedMeta/            # Mobile, Quest Platform, server relay and verification
├── UnrealExtendedFirebase/        # Firebase client (REST + Native SDK), Admin, GA4, Blueprints, editor, emulators
├── UnrealExtendedDiscord/         # Discord Rich Presence and game invites
├── UnrealExtendedPerfSentinel/    # Capture, analysis, reports, regression gates
├── UnrealExtendedAtlassian/       # Jira/Confluence Backlot workspace + capture (editor)
├── .github/workflows/             # SQL release workflow
├── ARCHITECTURE.md                # Layering, conventions, async and settings rules
├── LICENSE
└── README.md
```

Generated `Binaries`, `Intermediate`, `Saved`, and Derived Data Cache content should not be committed. Unreal recreates those directories during normal development.

## 🧭 Naming Guide

The public API prefixes help identify ownership at a glance:

| Prefix | Area |
|:--|:--|
| `EF` / `UEF` | Foundation and core Framework |
| `EG` / `UEG` | Extended Gameplay and Quest runtime |
| `EAnim` / `UEAnim` | Animation |
| `ESQL` / `UESQL` | SQL |
| `ESG` / `UESG` | SQL Gameplay |
| `ESave` / `UESave` | Extended Save |
| `EDbg` / `UEDbg` | Extended Debug |
| `EGAS` / `UEGAS` | Gameplay Ability System extensions |
| `EPF` / `UEPF` | PlayFab integration |
| `EEOS` / `UEEOS` | Epic Online Services integration |
| `ESteam` / `UESteam` | Steam integration |
| `EFB` / `UEFB` | Firebase integration |
| `EAStudio` / `UEAStudio` | Analytics Studio settings, subsystem and gameplay helpers |
| `EMeta` / `UEMeta` | Meta mobile and Quest integration |
| `EDiscord` / `UEDiscord` | Discord integration |
| `PerfSentinel` | Performance tooling |
| `ExtendedAtlassian` / `SExtendedAtlassian` | Atlassian integration |

## 🩺 Troubleshooting

<details>
<summary><strong>Unreal says a required plugin is missing</strong></summary>

Check that each required `.uplugin` exists beneath your project's `Plugins` directory. For a partial install, verify every entry in the [dependency table](#-dependencies), including engine plugins.

</details>

<details>
<summary><strong>The project does not compile after enabling a plugin</strong></summary>

Check the first compiler error and the [requirements](#-requirements) for that plugin. If project files are stale, regenerate them and rebuild with the toolchain for your engine version.

</details>

<details>
<summary><strong>Blueprint nodes are missing</strong></summary>

Verify that the owning runtime module is enabled, restart the editor, and compile the project. Some async nodes live in dedicated Blueprint modules such as `ExtendedEOSBlueprints` and `ExtendedSteamBlueprints`.

</details>

<details>
<summary><strong>An online subsystem initializes but requests fail</strong></summary>

Check provider credentials, artifact/title/app identifiers, sandbox or deployment selection, platform permissions, and the provider's service dashboard. Enable verbose logging only in development and avoid posting tokens in issue reports.

</details>

<details>
<summary><strong>An optional upscaler is not detected</strong></summary>

Install the vendor plugin in either the project or engine plugin directory, enable it for the project, regenerate project files, and rebuild. Detection occurs at compile time; dropping in a plugin while the editor is running is not sufficient.

</details>

## 🤝 Contributing

Focused issues and pull requests are welcome for the MIT-licensed portions of the repository.

When reporting a problem, include:

- Unreal Engine version and platform.
- The specific Extended plugin and module.
- Reproduction steps.
- The first relevant compiler error or a short sanitized log excerpt.
- Whether the problem occurs in Editor, PIE, Standalone, packaged Development, or Shipping.

For code changes:

1. Follow [ARCHITECTURE.md](ARCHITECTURE.md) for layering, module boundaries, naming, and settings conventions.
2. Build affected modules on the supported engine versions and run the relevant automation suites before pushing.
3. Keep changes within the smallest reasonable module boundary.
4. Preserve Blueprint compatibility and serialized names unless a migration path is included (CoreRedirects).
5. Add or update automation coverage when behavior changes.
6. Do not commit generated build products, credentials, provider SDKs without redistribution rights, or unrelated formatting churn.
7. Document new settings, console commands, modules, and external dependencies.

## 📄 License

Licensing is intentionally called out because the repository contains multiple components:

- The repository-level code is provided under the [MIT License](LICENSE), except where a more specific license applies.
- `UnrealExtendedSteam` is governed by its [separate proprietary license](UnrealExtendedSteam/LICENSE).
- Third-party SDKs, sample code, fonts, icons, and libraries retain their respective owners' licenses and notices.
- Epic Online Services, PlayFab, Steamworks, Discord, Atlassian Cloud, and optional upscaler technologies are subject to their providers' terms.

Review every applicable license before redistributing source, binaries, SDK content, or packaged products.

## 👤 Author

Created by **Kemal Erdem YILMAZ**.

<p>
  <a href="https://moonpunchgames.com">Moonpunch Games</a> ·
  <a href="https://github.com/ElderDeveloper/UnrealExtendedFramework/issues">Issues</a> ·
  <a href="https://github.com/ElderDeveloper/UnrealExtendedFramework">Repository</a>
</p>

---

<p align="center">
  <strong>Build systems once. Reuse them everywhere.</strong>
</p>
