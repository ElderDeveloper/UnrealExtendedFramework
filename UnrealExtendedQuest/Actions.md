# Routing gameplay actions to quests

A designer can count three uses of a dash ability by mapping its commit to a quest event.
The server sends one action per commit, even if the ability has several asset tags.

## Set up the first objective

1. Use Foundation 1.7 or later in the 1.x series for the Quest editor. Enable Quest and the producer you use, Gameplay
   or GAS. Neither producer requires Quest.
2. Register the project tags `Ability.Dash` and `Quest.Event.DashUsed`. Add `Ability.Dash` to
   the ability's asset tags. Use `UEGASAbilitySystemComponent` and commit the ability on the server.
3. In the Content Browser, create a **Data Asset** of class **Quest Gameplay Action Routes**
   (`UEGQuestActionRoutes`). Add the first row from the table below.
4. Assign the asset to **Gameplay Action Routes** under **Quest → Events** on the PlayerState's
   Quest component. For shared objectives, assign the same asset to the GameState's component.
   **Set Gameplay Action Routes** replaces the mapping at runtime. Passing **None** disconnects it.
5. Give the objective an **Event Count** tracker. Set its exact event tag to `Quest.Event.DashUsed`
   and its required count to 3. Start a private quest on the PlayerState.

| Action Tag | Source Tag | Quest Event Tag | Audience |
| --- | --- | --- | --- |
| `Extended.Action.AbilityCommitted` | `Ability.Dash` | `Quest.Event.DashUsed` | Instigator |
| `Extended.Action.InteractionCompleted` | `Interaction.OpenChest` | `Quest.Event.ChestOpened` | Instigator |
| `Extended.Action.PlacementApplied` | `Placement.Mode.Build` | `Quest.Event.StructureBuilt` | Shared |
| `Extended.Action.EnemyKilled` | `Enemy.Wolf` | `Quest.Event.WolfDefeated` | Shared |
| `Extended.Action.ItemCollected` | `Item.IronOre` | `Quest.Event.OreCollected` | Instigator |

Only the action tags in the first column ship with Foundation. The other tags are project examples.
Action and source tags match exactly. Leave **Source Tag** empty to accept any source for that
action. **The first matching row selects both the event and the audience.** Put specific rows
above broader ones. Use the same asset on both hosts for consistent routing.

The component binds its configured asset at BeginPlay. For startup abilities that can commit
during `InitAbilityActorInfo`, call **Set Gameplay Action Routes** and start or restore the quest
before initializing those abilities. The bus delivers only to listeners that are already bound.

- **Instigator** credits private runs on the acting PlayerState. A pawn or controller resolves to
  its PlayerState. The target receives no credit. For custom avatars, supply a player identity
  that the host can resolve.
- **Shared** credits shared runs on the world host. A game instance can span multiple worlds,
  so the component checks the source world on every message.
- When `bGameplayEventsWriteFacts` is enabled, private routes increment player facts and shared
  routes increment world facts. Existing direct `NotifyGameplayEvent` calls keep their world scope.

## Diagnose a missing count

Open one routes asset and expand **Gameplay Event Inspector · Route Preview** in Details. Choose
an action and any combination of source tags. The preview shows the zero-based winning row,
its event and audience, other matching rows and unreachable rules. It uses a temporary payload.
It never dispatches an action or reorders the asset.

During PIE open **Extended Framework → Foundation → [Gameplay Event Inspector](../UnrealExtendedFoundation/Docs/GameplayEventInspector.md)**.
Search for the tag, select a chain and compare the route, owner, run and objective changes.
An unrelated player's rejection can coexist with progress on the correct host. Use the route
step's **Open asset** button to inspect the winning rule. Client receipts have their own trace ID.

## Choose a confirmed outcome

| Source | When the action is published | Source tags and context |
| --- | --- | --- |
| `UEGInteractionSystemComponent` | An active server interaction ends successfully. Cancellations, pending predictions and local-only interactions are ignored. | Interaction ID, also used as the context name |
| `UEGPlacementCommitHandler` | The server completes a commit with `Applied`. Preview, dispatch, refusal and cancellation grant no credit. | Placement mode and the placed or moved actor |
| `UEGASAbilitySystemComponent` | GAS invokes its authority commit callback. An activation attempt or a raw gameplay-event RPC by itself grants no credit. | All asset tags and the ability class name |

A placement interaction can produce a placement outcome and an interaction completion. Choose one
source per objective. Remove any manual `NotifyGameplayEvent` call that reports the same outcome.
A game that applies placements through a separate server command should publish from that command
after it succeeds. The simpler legacy `UEGInteractionComponent` requires explicit reporting too.

## Report kills and pickups from game code

The game owns death and inventory decisions. In the server's confirmed death or pickup callback,
use **Make EF Gameplay Action** and **Publish Gameplay Action**. Supply the responsible actor,
the outcome tag and the source tags. Set a positive **Magnitude** to the amount actually received.
For distinct targets set **Context Name** to a stable per-target key. Publish before destroying
a referenced target, or omit the target and use the key.

A C++ inventory callback can publish a receipt using only the `ExtendedFoundation` module.

```cpp
#include "GameFramework/Actor.h"
#include "Messages/EFGameplayAction.h"

bool ReportPickup(AActor* Collector, FGameplayTag ItemType, int32 Quantity,
    FName ItemInstanceId, FName InventoryStream, int64 ReceiptNumber)
{
    if (!ItemType.IsValid() || Quantity <= 0 || InventoryStream.IsNone() || ReceiptNumber <= 0)
        return false;

    FEFGameplayAction Action;
    Action.ActionTag = EFGameplayActions::ItemCollected;
    Action.Instigator = Collector;
    Action.SourceTags.AddTag(ItemType);
    Action.ContextName = ItemInstanceId;
    Action.Magnitude = static_cast<float>(Quantity);
    Action.PublisherId = InventoryStream;
    Action.Sequence = ReceiptNumber;
    return Action.Publish();
}
```

The message travels synchronously on `Extended.Message.GameplayAction` in the local game instance.
A successful publish indicates dispatch. Each opted-in component decides whether a quest progresses.
It preserves the amount, actors, context name, source tags, action tag and publisher sequence when
building the quest event. Quests use their normal input queue and replicate the resulting journal.

For a receipt that may be retried, give each ordered publisher a stable stream ID and a positive
sequence number. Use the same pair on retries and persist the producer's counter. Each active run
ignores numbers at or below its saved cursor, including after [restore](README.md). Independent
publishers, including different players contributing to one shared quest, need distinct stream IDs.
For single-delivery callbacks leave both fields at their defaults. Each such publication counts as
a new action. Validate client requests on the server before publishing.

## Automation

Run the following suites with the producer plugins and Quest enabled. They use transient worlds,
quests and actors.

```sh
UnrealEditor-Cmd YourProject.uproject -ExecCmds="Automation RunTests UnrealExtendedGameplay.Actions+UnrealExtendedGAS.Actions+QuestPlugin.Actions+QuestPlugin.Save" -unattended -nop4 -NullRHI -TestExit="Automation Test Queue Empty"
```
