# Foundation 1.16 message migration

[Verification and test names](MessageVerification.md) · [Implementation checklist](UnifiedEventSystem.md) · [Inspector](GameplayEventInspector.md)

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

Install Foundation 1.16 first and rebuild dependent binaries. Existing plugin version floors remain
in place. Optional integrations use `EF_FOUNDATION_VERSION_AT_LEAST(1, 16)`. The new node module,
trial and projects using the new APIs directly need 1.16. Keep older Blueprint calls while testing.
Remove duplicate application-side bridges from delegates or provider callbacks before enabling
their replacement. To roll back, disable optional notices, remove new subscriptions and restore the
previous single producer. Preserve receipts, saved data and reader positions.
