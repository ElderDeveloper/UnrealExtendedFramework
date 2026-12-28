# What a player sees and may decide

`UESGIntentComponent` on the player controller is the one channel between a player and the gameplay world. The client sends decisions and opens views. The host answers with receipts and with what this one player may see. It works the same for a guest, a listening host and a single player.

## Open a view

Bind the player on the host with **Bind Gameplay Player**, as the [Rules guide](Rules.md#guests) describes. Then call on the client:

```cpp
Channel->OnNativeView.AddLambda([](const FString& Question, const FESGView& View)
{
    if (View.Known) Gold = UESGDataLibrary::GetGameplayInteger(View.Data, TEXT("facts.gold"));
});
Channel->OpenGameplayView(TEXT(R"({"ask":"rule_facts_view"})"));
```

In Blueprint use **Open Gameplay View**, **On Gameplay View** and the **Get Gameplay Integer**, **Text**, **List**, **Part** and **Keys** nodes with a path such as `quests.mill.progress`. **Read Gameplay View** returns the latest content at any time.

* A client may open every question that a feature declares as a `view`, with declared arguments of the right type. Override **Allow Gameplay View** to restrict that further, for example to players near the shop. Call **Recheck Gameplay Views** when its answer may have changed, and views that are not allowed any more become unknown. Everything else stays unknown too, without a reason.
* A view stays open until **Close Gameplay View**, also when the player is bound again or changes the scope. Then nothing of the earlier player remains on the screen: the view becomes unknown first. After a lost connection the player gets a new controller. Open the views of the screen again there.
* `Known` is false before the first answer and whenever the player may not see the content any more. Clear the widget then.
* `Version` counts the changes of this content since the view was opened. Changes elsewhere in the world neither send anything nor change the version. `Offer` marks exactly this content, for [decisions](#decide-on-what-you-see).
* The host can show any question of its own choice with **Show Gameplay View**, for example the stock of a shop, until **Hide Gameplay View** or the next binding. The provider still limits the answer to this player.

The host looks at the open views after a commit, at most every `ViewInterval` seconds and a millisecond per frame. A view whose answer depends on the clock or the world, itself or through a condition behind it, is looked at once a second as well. Only changed fields travel, compressed and in parts of 8 KB. At most 16 parts are on their way at any time, so a slow connection gets fewer and larger steps instead of a growing queue. A client can have 32 views open and the host can show 32 more. One view may hold 256 KB.

## Views of Rules

| Question | Content |
| --- | --- |
| `rule_facts_view` (`owner`) | Declared facts and words: the own ones with `visible` `holder` or `all`, those of somebody else with `all`. |
| `rule_settings_view` | Public settings with their present values. |
| `rule_jobs_view` | The own jobs with status, deadline and progress. |
| `rule_group_view` (`group`) | The own membership, and the roster if the group shows it. |
| `rule_offers_view` | Open offers to this player with deadline, consent and the `terms` that the host wrote. |
| `rule_debts_view` | Open debts of this player and the ones that others owe to this player. |
| `rule_totals_view` (`type`) | The own totals of an event type registered with `"visible":"holder"`. |
| `rule_triggers_view` | Progress of visible triggers. |

Every feature guide lists its own views.

## Decide on what you see

Name the view and its `Offer` in the intent. With `OfferedRevision` 0 the component takes what the open view shows at that moment. The host looks again through the eyes of the same player, inside the transaction. The decision stands if the content is still the one that was shown, whatever else happened in the world.

```cpp
FESGIntent Buy;
Buy.Verb = TEXT("buy");
Buy.Target = TEXT("lamp");
Buy.View = TEXT(R"({"ask":"rule_facts_view"})");
Buy.OfferedRevision = View.Offer;
Buy.RequestId = FGuid::NewGuid();
Channel->SendGameplayIntent(Buy);
```

The window need not stay open, and the same decision may be sent again after a lost answer. The player must still be allowed to see the view. If the content changed, the answer is `stale_offer`. It is final for this request ID, so read the view and let the player decide again. Without a view `OfferedRevision` is the revision of the whole scope, and every commit in it refuses the decision. Return false from **Gameplay Needs Offer** for verbs whose plan checks everything itself, such as moving an item or a held button.

A view for decisions should contain what the player decides on, and absolute times instead of countdowns. Otherwise its content changes every second.

## Write a view

A view is a registered question whose declaration starts with `view`. It answers for `Context.Issuer` alone, returns one JSON object, and mentions nothing that it leaves out. Return maps keyed by ID for longer lists, so one changed entry travels alone. The provider decides what is visible, never the client.

```cpp
FESGContext::Register(TEXT("harbor"), TEXT("harbor_ships_view"), &ShipsView, TEXT("view > ships:object"));
```
