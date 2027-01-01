# Foundation 1.18 message migration

[Verification and test names](MessageVerification.md) · [Implementation checklist](UnifiedEventSystem.md) · [Inspector](GameplayEventInspector.md)

## Upgrading an existing project

The [inventory](../../Tests/PluginPlans/events.txt) lists each exact channel, owner, payload and
publication site. Foundation 1.18 adds 27 channels. The complete host now has 91 typed messages
and three empty signals. The four existing Save contracts are unchanged.

| Prefix | New children | When to listen |
|---|---|---|
| `Extended.Audio` | `ActiveDeviceChanged`, `VoiceRouteChanged` | Refresh the selected input or output and the current provider's voice route. Endpoint names, IDs and gain settings stay on the audio subsystem. |
| `Extended.Input` | `DeviceChanged`, `ProfileResult` | Follow the local player's detector. Read the current profile from that player. The result reports automatic application. |
| `Extended.Settings` | `PlayerCommitted`, `WorldCommitted` | Read the changed tag on the authority component. Drafts, identical retries, replication and authority-local file restoration are silent. A validated remote change commits on the server even when the client read its value from disk. |
| `Extended.Platform` | `MatchFound` | EOS and PlayFab identify the provider on a match offer or matched ticket. PlayFab suppresses repeats for the last 64 tickets per session. Use the provider's own API for joining. |
| `Extended.Steam` | `RichPresenceJoinRequested`, `MicroTxnAuthorization` | Observe a join request or the authorization decision. Steam suppresses repeats for the last 128 orders per session. Keep connection strings and order IDs in the provider. |
| `Extended.EOS`, `Extended.PlayFab` | `PendingInvitesChanged`, `NewMessagesAvailable` respectively | Refresh the badge. Retrieve the underlying records only from the owning provider. |
| `Extended.Quest` | `Directive`, `GameplayNotify` | Follow authority directives and gameplay notifications. Existing directive subscriptions retain their tag queries. |
| `Extended.Gameplay` | `Animation.Notify`, `Melee.Hit` | Observe discrete animation notifications and authority melee contacts. Continuous animation updates remain local. |
| `Extended.GAS` | `AbilityEnded` | Observe completion or cancellation on authority. |
| `Extended.SQL` | `CatalogMismatch` | Inspect counts on a guest with incompatible catalogs. The SQL channel owns reconciliation. |
| `Extended.SQLGameplay` | `RulesChanged`, `AttributesChanged`, `EffectsChanged`, `ProgressionChanged`, `LootChanged`, `InteractionsChanged`, `DynamicActionsChanged`, `ScenariosChanged`, `DirectorChanged`, `SimulationChanged` | Refresh committed views using the scope revision. Durable readers still acknowledge their own records. |

### Follow one publisher

A game instance can own several players or overlap two worlds during travel. Bind to the exact
producer when another instance of the same class should be ignored. For example, to receive
only this platform subsystem's match notices, store a `FEFMessageListenerHandle` on the observer.

```cpp
Handle.Unregister();
if (auto* Bus = UEFMessageSubsystem::Get(this))
{
    Handle = Bus->RegisterListenerFrom<FEFPlatformMatchFoundMessage>(
        Platform, EFPlatformMessages::MatchFound,
        [this](FGameplayTag, const FEFPlatformMatchFoundMessage& Match)
        {
            RefreshMatchUI(Match.Provider);
        }, this);
}
// Call Handle.Unregister() during teardown and before replacing Platform.
```

The source must be live and belong to this game instance. Anonymous broadcasts cannot satisfy
the filter. Both source and owner are weak. Filtering selects deliveries only. Keep permission,
authority and active-request checks at the producer. A listener that reads mutable state must
still check its revision after nested callbacks.

Quest directives, fact trackers, input profiles and icons, audio settings and inspector, loading presentation, PlayFab login
analytics and Firebase mobile push and Remote Config callbacks use scoped subscriptions.
Remove redundant project bindings before switching. Private Firebase listeners still work when
shared broadcasting is disabled. Legacy interaction presses and holds report successful completion
on the existing interaction channel. SDK results, token callbacks, UI previews and per-frame work
stay with their owners.

### Foundation 1.17

Foundation 1.17 brings the total from 45 to 67 channels across the 19-plugin
integration host. A project loads only its enabled modules. Four existing Save contracts resolve
lazily. The table lists the 22 additions. Each child belongs under the prefix in its row.

| Prefix | New children | Consumer behavior |
|---|---|---|
| `Extended.Platform` | `ProvidersChanged`, `OverlayChanged` | Read provider name and state. Steam and EOS report overlay edges independently even when no write provider is active. |
| `Extended.Platform` | `StatsSubmitted`, `AchievementProgressSubmitted` | One result per successful primary batch or partial progress update. Full progress still emits the existing unlock. |
| `Extended.Platform.Lobby` | `InviteReceived`, `MemberUpdated`, `OwnerChanged`, `Updated` | Keep invitation receipt, acceptance and entry separate. Refresh lobby state by ID. |
| `Extended.Analytics` | `ConsentChanged` | Empty signal for local UI. Read the subsystem's current decision. Forwarding always excludes this channel. |
| `Extended.Steam`, `Extended.EOS` | `ConnectionChanged` on Steam, `SessionChanged` on EOS | Observe settled state without player identifiers or credentials. |
| `Extended.Discord` | `ConnectionChanged`, `JoinRequestReceived` | A request from another user carries no payload. The existing `JoinRequested` covers joining via an invitation. |
| `Extended.GAS`, `Extended.Chess`, `Extended.Quest` | `AbilityGranted`, `GameEnded`, `FactChanged` respectively | Only the authority publishes. A granted ability can be committed later. On a fact change, read the matching store and player scope. |
| `Extended.SQLGameplay` | `QuestChanged`, `DialogueChanged` | Use the committed scope revision. Preview, replay and receipt-only calls stay silent. |
| `Extended.Animation`, `Extended.Subtitle` | `Started` and `SequenceFinished` respectively | Match the playback or sequence. Per-frame values and subtitle text remain local. |
| `Extended.Debug` | `CheatExecuted`, `PlaytestFinished` | Development diagnostics exclude command arguments, report paths and captured text. |

### Replace consumer bindings

- Player presentation now subscribes to the loading phase and completion channels. It checks
  the producer's transition ID and phase before releasing input. Quest fact trackers bind once
  on authority and keep client replication local. Both use a legacy binding if needed.
- PlayFab observes the session channel for automatic login analytics. When Foundation already
  forwards it to the same sink, remove any project login bridge. Analytics Studio shows both
  the configured count and the number of active subscriptions.
- Route store writes through Foundation. On sign-out call
  `DiscardQueuedWritesForProvider(ProviderName, UserId)` before retiring the account. A late
  SDK response still settles the original caller. It cannot publish into the next session.
- Keep permission invalidation and request completion callbacks synchronous with their owners.
  PerfSentinel process results and Atlassian editor operations use scoped Foundation traces.
  They never select a game instance by inspecting the first open world.

## Publish one result

Use one channel for each committed outcome. For an enemy kill that advances a Quest route, publish
`FEFGameplayAction` with `EFGameplayActions::EnemyKilled`, an authoritative instigator and any
required source tags. Let the HUD and achievements listen to that action. Keep the same
`PublisherId` and `Sequence` on a retry. A delivery count cannot establish that a reward was granted.

For a project with its own combat contract, the following example sends a signal. It needs no payload.
Add `ExtendedFoundation` and `GameplayTags` to the project module's dependencies. Put the declaration
in a project .cpp and use the module's actual name for both registration and shutdown.

```cpp
#include "Messages/EFMessageCatalog.h"
#include "Messages/EFMessageSubsystem.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Kill, "Game.Combat.EnemyKilled");

// In StartupModule
EFMessages::RegisterSignal(TEXT("Game.Combat.EnemyKilled"), TEXT("MyGame"));

// In the listening object's initialization, retain all three handles as members.
auto* Bus = UEFMessageSubsystem::Get(this);
if (!Bus) return;
const FGameplayTag Kill = TAG_Kill.GetTag();
Exact = Bus->RegisterListener(Kill, [](FGameplayTag, const FInstancedStruct&) {});
Branch = Bus->RegisterListener(Kill.RequestDirectParent(),
    [](FGameplayTag Actual, const FInstancedStruct&) {}, EEFMessageMatch::PartialMatch);
All = Bus->OnAnyMessage.AddLambda([](FGameplayTag Actual, const FInstancedStruct&) {});

// At the authoritative completion point
const auto Result = Bus->PublishFrom(this, Kill, FInstancedStruct());

// In the listener's teardown, if the bus is still alive
Exact.Unregister();
Branch.Unregister();
Bus->OnAnyMessage.Remove(All);

// In ShutdownModule
EFMessages::UnregisterOwner(TEXT("MyGame"));
```

Use `FEFMessageListenerHandle` for `Exact` and `Branch`, and `FDelegateHandle` for `All`.
For project data, replace the signal registration with
`EFMessages::Register<FMyKill>(TEXT("Game.Combat.EnemyKilled"), TEXT("MyGame"), true)`
and pass an instance of the reflected struct. The third parameter requires a server or standalone
world. Keep UI side effects separate from trusted progression. Registered types are exact by
default. Declare derived types, optional data, version and Analytics fields explicitly.

In Blueprint, wire **Listen For Message** to the exact tag, a second **Listen For Message** to
`Game.Combat` with **Partial Match**, and **Listen For Any Message** to the same world context.
Use **Publish Checked Message** with the child tag and an empty payload once. All three observers
see the child tag. **Get Current Message** returns the source class, owner and parent during the
callback. Cancel the async tasks at teardown. Typed channels take **Make Instanced Struct**.
The node validates a literal tag and a statically known input. Dynamic values use the same runtime
check as C++. The [transient Blueprint test](../Source/ExtendedFoundationNodes/Private/EFMessageNodeTests.cpp)
compiles both old and new calls, executes them in the VM and compares them with native delivery.

## Delivery and lifetime

- Register in the owning module. A duplicate identical contract is safe. A conflict keeps the
  first definition. Registration stores a deferred type resolver so early modules need no object
  or tag lookup. Remove subscriptions and unregister before module unload.
- Calls run synchronously on the game thread. After a worker callback, copy the result and
  check the weak owner, current session, initiating account and cancellation state again on that
  thread. Never select a game via the first PIE world. `GetCurrentMessage()` is a borrowed view.
- Exact listeners run in registration order, then matching parents, then `OnAnyMessage`.
  A newly registered channel listener joins the next dispatch. Nesting ends at 16 levels.
  The last 64 summaries retain metadata only. Query the original subsystem for current state.
- `Sent` includes zero listeners. A failed call returns `InvalidChannel`, `Unregistered`,
  `WrongPayload`, `WrongWorld`, `Unauthorized`, `InvalidAction`, `DepthLimit` or `Unavailable`.
  Rejections never reach the channel, history or all-channel observers. The non-Shipping
  inspector can explain them.
- Existing `BroadcastMessage` and Blueprint pins remain available. Registering a protected
  channel closes the source-less path unless the contract itself validates an authoritative
  instigator. Use `PublishFrom` when the producer matters.
- Keep compatibility mode while migrating. Enable verbose `LogExtendedFoundation` to locate
  unknown tags. Once all project channels are registered, add this to `DefaultGame.ini`.

```ini
[/Script/ExtendedFoundation.EFMessageSubsystem]
bRequireRegisteredChannels=True
```

## Network boundary

Ordinary publications stay inside the game instance. Retain the authoritative request API, RPCs,
replicated state and recovery logic. Split-screen players share a bus, so filter by recipient.

For a cosmetic owner notification, add `UEFPlayerNoticeComponent` as a default subobject on
the player controller. Enable component replication and `bEnablePlayerNotices` on both peers,
and add `Extended.Message.PlayerNotice` to `AllowedChannels`. Both options start off.
The server calls `SendPlayerNotice(Tag, Sequence, Value)` once with a positive increasing sequence.
A local listen host takes the local branch. A remote client receives a fixed schema containing
a 32-bit route key, 8-bit version, 64-bit sequence and 32-bit value. The recipient is resolved
locally. No tag string, struct blob or object travels in the RPC.

Both peers must use the same allowlist and contract version. Only exact version-1
`FEFPlayerNotice` routes are valid. A colliding key, an invalid entry or more than 32 entries
disables the route table. Each component admits up to 16 submissions per one-second window.
Use the same sequence with `ReceiveReplicatedNotice` if an existing OnRep reports the same result.
The first arrival wins. Recreating the controller starts a fresh sequence. Late joiners read
replicated state. Never grant inventory, achievements or Quest progress from this cosmetic channel.

## Analytics and rollout

Forward only channels selected in `ForwardedMessageChannels`. Selecting a parent and its child
installs one listener. Each registered payload has an explicit field list. An empty list forwards
only the event name and normal Analytics envelope. Existing project channels without a contract
retain the prior whole-struct conversion when explicitly forwarded. Register them before enabling
a broad parent. Avoid tokens, user IDs and free-form strings in labels, tags and allowed fields.

Install Foundation 1.18 first and rebuild dependent binaries. Existing plugin version floors remain
in place. Use `EF_FOUNDATION_VERSION_AT_LEAST(1, 16)` for the catalog and `(1, 17)` for the overlay
bridge and active forwarding root count. Use `(1, 18)` for source filters and `NotifyMatchFound`.
The complete integration trial uses 1.18. Keep older Blueprint calls while testing.
Remove duplicate application-side bridges from delegates or provider callbacks before enabling
their replacement. To roll back, disable optional notices, remove new subscriptions and restore the
previous single producer. Preserve receipts, saved data and reader positions.
