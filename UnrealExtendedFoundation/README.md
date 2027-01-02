# Unreal Extended Foundation

The shared base every Extended plugin builds on. It depends on no other plugin, only on engine modules
every install has, so even the standalone plugins (Steam, Quest, PerfSentinel, Atlassian) can use it.

It also holds the contracts several plugins meet at: a message bus every plugin can publish to, an
analytics layer every back end can feed, and a store-neutral platform layer that Steam, EOS and
PlayFab implement. Game code calls the contract once; the plugin for each store does the rest.

## Modules

| Module | What it holds |
|:--|:--|
| `ExtendedFoundation` | HTTP, JSON, results, async nodes, tracked asset loading, settings base, credentials, status, message bus, analytics, platform layer, test helpers |
| `ExtendedFoundationNodes` | Checked Blueprint publication node on uncooked targets |
| `ExtendedFoundationEditor` | Shared [Extended Framework menu](../ARCHITECTURE.md#level-editor-menus) for editor modules, [Gameplay Event Inspector](Docs/GameplayEventInspector.md) and [Asset Inspector](Docs/AssetManagement.md) |
| `UnrealExtendedFrameworkLog` | `EF_LOG` category log files, the Extended Log settings and viewer feed |

Add `ExtendedFoundation` (and `UnrealExtendedFrameworkLog` if you log with `EF_LOG`) to your module's
dependencies and `UnrealExtendedFoundation` to your plugin's `.uplugin`.

## At a glance

```cpp
// HTTP with retries, against a base URL set once per game instance.
UEFHttpSubsystem* Http = EF::GetGameInstanceSubsystem<UEFHttpSubsystem>(this);
FEFHttpRequest Request = UEFHttpLibrary::MakeHttpRequest(TEXT("leaderboards/top"));
Request.MaxRetries = 2;
Http->Send(Request, [](const FEFHttpResponse& Response)
{
	const FEFResult Result = FEFResult::FromHttp(Response, TEXT("MyService"));
	FEFJsonObject Body;
	if (Result.IsSuccess() && UEFHttpLibrary::GetResponseJson(Response, Body)) { /* ... */ }
});

// The same code, offline, in an automation test.
FEFScopedHttpMock Mock;
Mock->AddResponse(EEFHttpVerb::Get, TEXT("leaderboards/top"), 200, TEXT("{\"entries\":[]}"));

// A developer's token, never written to the project.
FEFCredentialStore::Save(TEXT("MyPlugin"), Account, Token);

// One message, any number of listeners that never reference the sender.
UEFMessageSubsystem::Get(this)->BroadcastMessage(TAG_Game_EnemyKilled, FEnemyKilled{ Enemy, Weapon });
Handle = UEFMessageSubsystem::Get(this)->RegisterListener<FEnemyKilled>(TAG_Game_EnemyKilled, this, &UMyTracker::OnKill);

// Analytics to every configured sink (log, JSON-lines file, HTTP endpoint, PlayFab), with consent.
UEFAnalyticsSubsystem::Get(this)->RecordEvent(TEXT("level_completed"), { { TEXT("level"), LevelName } });

// Achievements, stats, leaderboards, cloud files and presence on whichever store the build runs on.
UEFPlatformSubsystem::Get(this)->UnlockAchievement(TEXT("FirstBlood"));
UEFPlatformSubsystem::Get(this)->SubmitScore(TEXT("HighScore"), Score, [](const FEFResult& Result) { /* ... */ });
```

## Message bus

[Foundation 1.18 migration guide](Docs/MessageMigration.md) · [Implementation and acceptance checks](Docs/UnifiedEventSystem.md)

Each channel can declare a payload, authority rule and analytics fields. Use `EFMessages::Register<T>`
at module startup and `Bus->PublishFrom(this, Tag, Value)` on the game thread. A result of
`Sent` includes successful publication without listeners. Use **Get Message Channels** to inspect
the catalog, **Publish Checked Message** to see the result and **Listen For Any Message** to
observe the whole game instance. Read **Get Current Message** during the callback.

`UEFMessageSubsystem` (one per game instance) sends any USTRUCT on a gameplay-tag channel.

- Listeners pick **Exact** or **Partial** match: `Game.Combat` hears `Game.Combat.EnemyKilled`.
- A listener can filter by payload type and, with `RegisterListenerFrom`, by a specific publishing object.
  The [migration example](Docs/MessageMigration.md#follow-one-publisher) shows how to bind and release it.
- EOS and PlayFab announce matches on `Extended.Platform.MatchFound`. The provider retains connection details.
- A listener bound to an object is removed when that object dies.
- Listeners may send messages and add or remove listeners while they run.

Blueprint: **Broadcast Message** (payload from **Make Instanced Struct**) and the **Listen For
Message** async node (read the payload with **Get Instanced Struct Value**).

A message with the wrong payload, or a server-only message from a client, is not delivered. Development
builds log a warning that names the channel, the reason and the fix, once per channel and reason in
each game instance:

```text
Message Game.Combat.EnemyKilled from BP_Goblin_C was not sent (WrongPayload): it carries MyHitInfo, but this channel takes MyEnemyKilled. Repeats are not logged.
```

`Extended.Messages.Log 1` logs every message, and the debug plugin shows the latest ones.
Messages stay inside the game instance. For confirmed gameplay actions, open
**Extended Framework → Foundation → [Gameplay Event Inspector](Docs/GameplayEventInspector.md)**
before PIE to inspect producers, listeners and Quest decisions. With SQL Gameplay and Save enabled, follow the same action through reward and inventory events, local writes and cloud sync.

## Analytics

`UEFAnalyticsSubsystem` records events once and delivers them in batches to every sink. Settings are
under **Project Settings → Extended Framework → Extended Analytics**.

**What every event carries:** a session id, a sequence number, a UTC timestamp, the user id, and
global attributes. Build, config, platform and engine are added automatically.

With `bRequireConsent`, Foundation queues events in memory until **Set Analytics Consent**
grants permission. Denial clears pending queues and calls `DiscardPending` on the registered
sinks. Previously delivered data and debug history have independent retention policies.
`bRememberConsent` controls storage of the decision. A flush while collection is disabled
discards Foundation's queued rows. Denying and granting again inside a callback cannot
resume the interrupted batch or forward the interrupted event to another sink.

### Account-bound recording in Foundation 1.15

Use the game-instance subsystem on the game thread. [Analytics Studio](../UnrealExtendedAnalytics/Docs/Recording.md)
uses these native APIs to keep its opt-in recorder separate from Foundation's other destinations.

- `MatchesUserId(Expected)` compares the exact current ID. Empty matches anonymous users only.
- `GetLastSequence()` includes the current `OnEventRecorded` row, so a new grant can exclude earlier events without copying debug history.
- `HasSink(Name, ExpectedSink)` checks that the same instance still owns a registration. Omit the second argument to check the name alone.
- `OnCaptureInvalidated` fires synchronously on an ID change, loss of granted consent or a flush that observes disabled collection. It carries no identifiers. Close local scopes idempotently and reject grants while `IsInvalidatingCapture()` is true. A changed user ID leaves the Foundation session, consent and other sinks' queues intact.

### Destinations

- **Log**
- **File:** JSON lines per session under `Saved/Analytics`, for playtests.
- **Http:** POSTs `{"events": [...]}` to your endpoint. It retries, and saves batches it could
  not send for the next run. Deduplicate on `sessionId` + `sequence`.
- Any `IEFAnalyticsSink` another plugin adds. PlayFab does this.
- A sink that isn't ready yet (not signed in) keeps its events until it is.

**Message bus forwarding:** channels listed in `ForwardedMessageChannels` become events
automatically. Overlapping roots share one subscription. Registered messages export only the
contract's allowed fields. The local `Extended.Analytics.ConsentChanged` signal is excluded
even when a parent channel is selected. Use `GetConsent()` to read the current policy. Unregistered project channels retain legacy conversion when selected.

## Platform layer

See the [Google Play, Apple and Xbox implementation plan](Docs/PlatformProviderPlan.md) for the proposed providers, shared contracts and test requirements.

`UEFPlatformSubsystem` routes each feature to one provider: achievements, stats, leaderboards,
per-user cloud files, presence and lobbies. Settings are under **Project Settings → Extended
Framework → Extended Platform**.

**Providers:**
- Steam, EOS, PlayFab and Firebase come from their plugins.
- **Discord** comes from its plugin too, but as a companion: it shows the presence in addition to the
  store and never takes the store's place.
- **Local** is built in. It keeps everything in `Saved/ExtendedPlatform`, for the editor, for
  builds sold without a store, and for offline tests.

**Choosing a provider:**
- `ProviderOrder` picks the first provider that can serve the feature now.
- `FeatureProviders` overrides a single feature, for example leaderboards on PlayFab and
  everything else on Steam.
- Local only takes a feature that no enabled store supports. In the editor it also takes
  features whose store isn't running (`bLocalFallbackInEditor`).
- `AlsoSendTo` sends a feature's writes to more providers, for example achievements to EOS while Steam
  serves them, so that both unlock. The call's result and every read still come from the provider that
  serves the feature. Cloud files always stay with one provider.

**Ids:** a **Platform Catalog** data asset maps the game's ids (`FirstBlood`) to each store's ids.

**Shared platform events.** Enable `bBroadcastMessages` to observe provider registration,
Steam and EOS overlays, successful writes and [lobby changes](Docs/Lobbies.md) under
`Extended.Platform`. Each accepted batch produces one `StatsSubmitted` with project stat IDs.
`AchievementProgressSubmitted` reports progress below 1. Reaching 1 produces
`AchievementUnlocked`. Each write is announced by the serving store once. Copies under
`AlsoSendTo`, repeated SDK callbacks, cancelled writes and invalidated accounts cannot
announce a second result. See [platform payloads](Source/ExtendedFoundation/Public/Platform/EFPlatformMessages.h).

**Queued writes.** Achievement, stat and score writes wait when no store is ready. Before sign-in
they go to the first available provider under the usual routing rules. Foundation 1.8 binds a
queued write to a signed-in account only on a store that supports the feature. The feature
override has priority, followed by provider order. A bound write waits for that store and cancels
if the account changes. On sign-out call `DiscardQueuedWritesForProvider(ProviderName, UserId)`.
The older `DiscardQueuedWritesForUser(UserId)` matches that id across all providers.
A provider under `AlsoSendTo` has its own copy of the write, which waits for that provider and its
account in the same way. No provider gets a write twice.

Since Foundation 1.19, writes that still wait when the game closes are sent in a later session
(`bKeepQueuedWrites`, on by default). `Saved/ExtendedPlatform/QueuedWrites.json` holds them. It is brought up
to date while the game runs, when the app goes to the background and when the game closes.

- A write from before sign-in goes to the first account that signs in, in a later session too. Call
  `DiscardAllQueuedWrites()` when another player takes over. A write that belongs to an account waits until
  that account is signed in again.
- A kept stat or score is sent once. If the game ends before the store has answered, it is not sent again,
  because it could count twice. A kept achievement is sent in each session until the store has answered.
- A stat with the mode `Set` is sent with the value from back then. It can replace a newer one from another
  device until the game sets the stat again.
- As the game closes, the callback of a kept write gets `KeptForNextSession` instead of `Cancelled`. Do not
  repeat such a write.
- Writes of Blueprint nodes with a timeout are not kept. Dedicated servers keep none.
- When several copies of the game run on one machine, only the first one uses the file.
- The file is plain JSON, which a player can edit, like the Local provider's `Profile.json`. A platform that
  does not keep the `Saved` folder does not keep the writes either.

Cancelling a Blueprint write or reaching its positive timeout removes all pending copies
of that node's write from the Foundation queue. Other nodes and independent C++ writes
keep their place. After the primary store succeeds, offline stores in `AlsoSendTo`
can still receive their copies. A store may commit a request it already received before
cancellation. Check the current value before repeating an increment. The `bRetryable`
flag indicates that a later call may succeed. It does not guarantee that repeating a
write is safe.

`Extended.Status` shows each provider's achievement, stat and score writes under
`Platform`. Pending includes queued and dispatched copies. The oldest age runs from
the original request. Unassigned writes have no store yet. The counters cover the
current game instance and distinguish cancellations before dispatch, uncertain
outcomes after dispatch (including transport failures and timeouts), and replies
received after cancellation or expiry. A late reply can also count as an uncertain
outcome. These counters contain no player or request data.

**Presence:** a property such as `connect` goes to every store. Put a provider's name in front to reach
that one alone: `Steam:connect` arrives at Steam as `connect`. Discord gets only properties that name
it, such as `Discord:state`.

**Async nodes:** Unlock Achievement, Set Achievement Progress, Update Stat, Submit Score, Query
Achievements / Stats / Leaderboard, and Read / Write / Delete / List Cloud File. Every call answers
once, never before it returns, with an `FEFResult`.

**Lobbies:** `UEFLobbySubsystem` creates, finds and joins lobbies on Steam and EOS with the same calls,
and in Play In Editor without a store. It covers join codes, invites, member attributes, kicking,
changing the owner and sending everyone to the game server. See the [lobby guide](Docs/Lobbies.md).

```cpp
FEFLobbySettings Settings;
Settings.bUseJoinCode = true;
UEFLobbySubsystem::Get(this)->CreateLobby(Settings, [](const FEFResult& Result, const FEFLobbyInfo& Lobby) { /* ... */ });
```

**Messages:** unlocks, submitted scores and what happens in the lobby are announced under
`Extended.Platform.*`; `Platform/EFPlatformMessages.h` lists the channels.

**Adding a store:** subclass `UEFPlatformProviderSubsystem`. It registers itself; see the header
for the rules. A store that keeps cloud files on this machine and uploads them later, as Steam does,
also overrides `WriteCloudFileNow`: the last save of a game that ends goes there.

| Header | Use it for |
|:--|:--|
| `Http/EFHttpClient.h` | `FEFHttpOperation`: one request with retries, timeouts, cancellation; transport override |
| `Http/EFHttpSubsystem.h` | Base URL, default headers, cancellable handles per game instance |
| `Http/EFAsyncHttpRequest.h` | The **Http Request** Blueprint node |
| `Http/EFHttpMock.h` | `FEFScopedHttpMock`: canned answers and request recording |
| `Json/EFJsonLibrary.h` | JSON read/write, path lookup, struct conversion, files. Refuses text nested deeper than 128 levels |
| `Result/EFResult.h` | `FEFResult`, `EFResultCodes` |
| `Async/EFAsyncActionBase.h` | Base class for async Blueprint nodes |
| `Async/EFPendingCalls.h` | Per-call completion callbacks in a subsystem |
| `Async/EFCallContext.h` | Telling results apart on delegates every caller shares |
| `Settings/EFDeveloperSettings.h` | Base for Project Settings pages; `EFSecret` warnings |
| `Credentials/EFCredentialStore.h` | Per-user secrets (DPAPI / Keychain) |
| `Subsystems/EFSubsystems.h` | Subsystem lookup from any world context |
| `Assets/EFAssetLoading.h` | Preload soft references, resolve loaded assets and report synchronous fallback. |
| `Assets/EFAssetLoadSubsystem.h` | Track groups per game instance, check types, cancel pending work and release leases. [Usage and packaging audit (Turkish)](Docs/AssetManagement.md) · [Preview measurements](Docs/AssetManagement.md#yerleşim-pilotu) · [Unified asset plan](Docs/UnifiedAssetSystem.md) · [Consumers](Docs/AssetCallers.md) |
| `Status/EFServiceStatus.h` | Reporting to the `Extended.Status` console command |
| `Messages/EFMessageSubsystem.h`, `Messages/EFMessageLibrary.h` | Message bus, Broadcast Message, Listen For Message and Listen For Any Message |
| `Messages/EFMessageCatalog.h`, `Messages/EFPlayerNoticeComponent.h` | Channel declarations and optional owner-only cosmetic notices |
| `Analytics/EFAnalyticsSubsystem.h`, `Analytics/EFAnalyticsTypes.h` | Analytics events, consent, `IEFAnalyticsSink` |
| `Platform/EFPlatformSubsystem.h`, `Platform/EFPlatformProvider.h` | Store-neutral platform calls; base class for providers |
| `Platform/EFPlatformAsyncActions.h`, `Platform/EFPlatformCatalog.h` | Platform Blueprint nodes; id mapping |
| `Platform/EFLobbySubsystem.h`, `Platform/EFLobbyTypes.h` | [Lobbies](Docs/Lobbies.md) on any store; their data and limits |
| `Platform/EFLobbyAsyncActions.h` | Lobby Blueprint nodes |
| `Messages/EFGameplayTrace.h` | Local non-Shipping action observations and trace interchange |
| `Testing/EFTestHelpers.h` | Test game instance, wait-until latent command, fixtures |
| `EFFoundationVersion.h` | `EF_REQUIRE_FOUNDATION_VERSION` compile-time check |

The rules for using these across the suite are in [ARCHITECTURE.md](../ARCHITECTURE.md).

## Tests

`Automation RunTests ExtendedFoundation+ExtendedFramework.Log` (all offline; the Log module's tests keep their older `ExtendedFramework.Log` prefix). They cover:

- message routing and re-entrancy;
- analytics consent, batching, forwarding, the HTTP sink against the mock, and persistence of
  unsent batches;
- the Local provider end to end, id mapping, the write queue, also from one session to the next, and
  writes to several providers;
- lobbies between three players on the Local provider, also when it behaves like a store that knows
  less (`ExtendedFoundation.Platform.Lobbies`).
