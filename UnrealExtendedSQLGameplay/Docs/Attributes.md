# Attributes

Numbers that belong to somebody: health, attack, ammunition, trust. Enable `attributes`, it needs only `rules`. An **owner** is an ID of your choice, a player, a wolf or a shop, with exactly the attributes that it was given, or with none at first. Names are exact, `HP` is not `hp`. Changes of one plan happen in the order in which they are written, together or not at all.

## A shield and a changing cap

```json
{"do":[
  {"do":"attribute_add","owner":"hero","attributes":{
    "max_health":{"amount":100},
    "health":{"kind":"pool","cap_id":"max_health","when_cap_changes":"keep_share","absorbed_by":"ward"},
    "ward":{"kind":"pool","amount":10},
    "ammo":{"kind":"pool","amount":6,"whole":true}}},
  {"do":"attribute_change","owner":"hero","attribute":"health","amount":-20},
  {"do":"attribute_change","owner":"hero","attribute":"max_health","op":"multiply","amount":2},
  {"do":"attribute_amount","owner":"hero","attribute":"health"}
]}
```

The ward takes 10 of the 20. Then the cap doubles and health keeps its share of 90%, so the last answer is 180. In the other order the hit would leave 190.

A guard makes a change safe against everything that happened since you looked: `generation` refuses another owner under the same ID, `owner_revision` any change at all.

## Fields of an attribute

| Field | Meaning |
| --- | --- |
| `kind` | `value` by default, or `pool` for something that is filled and used up. |
| `amount` | Base of a value, first content of a pool. A pool with a cap starts full. |
| `minimum`, `maximum` | Bounds. |
| `cap_id`, `when_cap_changes` | Another attribute is the upper bound. The pool keeps its amount, or `keep_share`. |
| `whole`, `scale` | Whole numbers, or steps of one tenth with `scale:10`. |
| `absorbed_by` | The pool that takes a loss first. Up to eight in a row. |
| `formula` | The base follows another attribute, see below. |
| `writer`, `provider` | Who may change it, see below. With `fresh_ms` a value of a provider is only good for so long. |
| `modifiers:false` | No bonuses. |
| `selector`, `selector_version` | Which bonuses of a kind count: `all`, `strongest`, `strongest_malus` or your own [selector](../Source/ExtendedSQLAttributes/Public/ESGAttributeSelectors.h). |
| `commands` | What may happen to a pool: some of `gain`, `lose`, `set`, `spend`. |
| `tells` | Emit `attribute_changed` for every visible change, also through a cap or a formula. If one change moves such values of a whole crowd, one `attributes_changed` lists all `owners`. |
| `travels` | A trained number goes along to another world: `replace`, `max` or `min` say what counts at home afterwards. For open values and pools. |
| `visible` | Who sees it: `holder` by default, `all`, or `host` for no player at all. |
| `unit`, `title`, `_anything` | For people and tools. Other unknown fields are refused. |

`attribute_check` tries attributes without adding them. It names the attribute and the word of it that is wrong, the loop that a formula or shield forms, and the amounts that would result. A refused `attribute_add` or `attribute_define` names the same place.

## Change, pay, reserve

* `attribute_change` applies `add`, `multiply`, `divide` or `set` to the base of a value or the content of a pool. `source` names the cause. `not_below` stops a loss early. `rescue:0.25` puts a pool that would run dry back to a quarter, once per change. The answer reports what was `absorbed` and the `excess` beyond a bound. `instigator`, `application`, `phase` and `tags` go into the events as you send them, for statistics and reactions.
* `attribute_spend` pays whole units, past every shield: `attribute` with `amount`, or `costs` with several lines. With `scale:10` one unit is a tenth, and a pool without `whole` or `scale` pays whole points. It pays everything or nothing, `too_expensive`.
* `attribute_hold` reserves units for an offer or a cast. Nobody else can spend them, but a hit still can take them, unless the hold is `protected`. `attribute_spend` with `hold` pays them, `attribute_release` or `until` gives them back.
* `attribute_settle` runs a list of such `steps` as one hit with one answer. `report:true` returns an outcome per step.

```json
{"do":"attribute_settle","steps":[
  {"do":"attribute_change","owner":"wolf","attribute":"health","amount":-30,"source":"fireball","independent":true},
  {"do":"attribute_change","owner":"bear","attribute":"health","amount":-30,"source":"fireball","independent":true}
]}
```

An `independent` step skips an owner that has already left and lists it under `skipped`. Without it a missing owner refuses the whole settlement. A condition belongs around the settlement, not inside a step.

A pool that reaches its minimum emits `attribute_empty` once, with its causes and the `generation` of its owner. That is the place for death and for a broken shield. A shield takes its part of a loss whatever its own `commands` say, they are for changes that name it.

## Bonuses

```json
{"do":"attribute_modify","owner":"hero","source":"boots","parts":[
  {"key":"flat","attribute":"max_health","op":"add","amount":10},
  {"key":"bonus","attribute":"max_health","op":"percent","amount":0.2,"layer":1}
]}
```

This is the complete contribution of one source. Send it again to replace it, with `parts:[]` to take it back. The same contribution again, or taking back what is not there, is no change and raises no revision. `until` ends it by itself. All authored steps, wherever they run, share the names of their sources, so any of them can remove what another one gave. A native feature has its own names.

Within a layer the sums of `add`, `percent` and `percent_less` come first, then `multiply` and `divide` in order, `add_last` and the last `set`. The next layer starts from that result.

One wrong part refuses the source. With `partial:true` the others count and the wrong ones are listed under `refused`. A bonus or a change that pushes a cap below the floor of its pool leaves the pool at its floor.

`attribute_explain` lists every term, what it added and why one did not count. `attribute_reach` tells which change of the base would reach an amount, `attribute_reach_why` why none would. All three can leave out sources, for "what would I have without this ring". `attribute_add` accepts `sources` for bonuses that apply before a pool is filled for the first time.

## Formulas

```json
{"formula":{"attribute":"health","read":"share","curve":[{"at":0,"value":10},{"at":1,"value":30}]}}
```

`read` is `final`, `base`, `earned`, `bonus` or `share`. After the curve come `times` and `plus`. `"timing":"snapshot"` reads the input only once.

A formula may read another owner. `"of":"master"` names a role, and `links` on the owner says who fills it:

```json
{"do":"attribute_add","owner":"pet","links":{"master":"hero"},"attributes":{
  "max_health":{"formula":{"of":"master","attribute":"max_health","times":0.5}},
  "health":{"kind":"pool","cap_id":"max_health"}}}
```

Change links with `attribute_owner_set`. When the master leaves, the number is not `available` until somebody fills the role again, and the pet keeps the health it has. Loops, also over several owners, are refused, and so are chains of more than 32 readers and more than 512 readers of one attribute.

## Numbers that another system owns

A value with `"writer":"domain_owned"` or `"external"` and a `provider` changes only in a native call of that feature. Everybody else gets `protected`, whatever a request claims. The features of this plugin cannot be providers, so register a feature of your own for it.

`external` is for answers that arrive later, such as a purchase service. The provider sends `binding` and a rising `revision` with every value. `attribute_rebind` starts a new binding, and late answers for the old one are refused. Until the first confirmation, and after `fresh_ms`, the value and all that depends on it are unavailable. A read answers `provider_unavailable`, a condition `unknown`. `stale_at` in an answer says how long a value is good, `attribute_stale` reports the end. A pool whose cap is not confirmed yet gets its first `amount` with the confirmation.

### Together with the Gameplay Ability System

Another attribute system can stay. Decide for each number who decides about it. This plugin does not depend on the other one, so these few lines belong to your project.

* **The number lives here.** Copy it. The amount already contains every bonus, so do not apply them again on the other side. After a respawn open a new watch with the new generation, the old one goes silent.

```cpp
Watch = UESGAttributeWatch::WatchAttributes(this, TEXT("world"), TEXT("town"), TEXT("hero"), Generation, {TEXT("health")});
Watch->OnNativeSnapshot.AddWeakLambda(this, [this](const FESGAttributeSnapshot& Now)
{
    if (const double* Health = Now.Amounts.Find(TEXT("health"))) Abilities->SetNumericAttributeBase(UHeroSet::GetHealthAttribute(), *Health);
});
Watch->Activate();
```

* **The number lives there.** Declare it as `external` with a feature of your project as `provider`. Send only values that the server has confirmed, with a rising `revision`. Predicted ones are refused.

## Sets

Install definitions once and add owners by name.

```json
{"do":"attribute_define","version":1,
  "definitions":{
    "max_health":{"minimum":1},
    "health":{"kind":"pool","cap_id":"max_health","when_cap_changes":"keep_share"}},
  "sets":{"wolf":{"amounts":{"max_health":80}},"boss":{"amounts":{"max_health":900}}}}
```

```json
{"do":"attribute_add","owner":"wolf_1","set":"wolf","amounts":{"max_health":85}}
```

A set can grow. `by_level` holds a curve for each amount that does, `{"max_health":[[1,80],[20,400]]}`: between two points it grows evenly, and beyond the last one it stays. `attribute_add` takes the `level`, and `attribute_owner_set` changes it later. What somebody has earned beside the set stays. Between two points the curve can give a whole attribute a fraction. It counts with every bonus, and only the result is rounded. A pool begins with a whole amount inside its bounds.

A question about an attribute that somebody does not have is refused with `unheld`. With `"unheld":0` in `attribute_amount` it answers this number instead, for example when an author asks whether somebody still has a ward.

A pool joins its cap, a derived value its input. `holds` adds others, `without` leaves some out. Send a higher `version` with what changed. Then `was` names former IDs, and saved plans, filters and lists of all features follow the new name. `retired:true` ends an attribute, `"remove":true` takes a set away that no owner lives by, `retire` takes it from one set, and `transfer_from` hands it to another writer. Saved owners follow when the world opens, with the amounts of their own. A changed default moves the base by the same difference, so what was earned stays earned, within the bounds of now. An owner that cannot follow keeps its old numbers and is reported by `rule_open`.

With `"only":true` a set lists everything that its owners have from it. What it no longer gives leaves them when the world opens. Without the word such an owner keeps all its numbers and is reported.

`attribute_rename` gives one attribute another ID at once, or with `set` a set. Definitions, sets, owners, the luggage of travellers, plans, filters and lists follow in one step, so nothing has to wait for the next opening:

```json
{"do":"attribute_rename","attribute":"attack","to":"power"}
```

For owners without a set, or to move them at a moment of your choice, see [Upgrading saved attributes](AttributeUpgrades.md).

## Trust and other bonds

```json
{"do":[
  {"do":"attribute_relation_define","relation":"trust","initial":48,
   "tiers":[{"id":"warm","enter":50,"exit":45}],
   "decay":{"every_ms":60000,"amount":2,"toward":0}},
  {"do":"attribute_relation_change","relation":"trust","first":"merchant","second":"alice","amount":5,"cause":"gift"},
  {"when":{"ask":"attribute_relation","relation":"trust","first":"merchant","second":"alice","field":"tier","is":"warm"},
   "then":[{"do":"rule_change","key":"greeting","amount":1}]}
]}
```

A bond is a whole number from 0 to 100 between two IDs, in this order, or with `symmetric` in both. Tiers have a lower exit than entry, so they do not flicker. `attribute_tier_changed` reports a crossing once, also when it comes from decay. Every read counts the decay up to now, so it does not matter who looks and when.

`audience` is `participants`, `everyone` or `first`. `"when_gone":"forget"` drops the bonds of an owner that leaves, by default they stay. `attribute_relation_remove` drops them on request. A definition can be replaced by one with a higher `version`.

## Views

| Question | Content |
| --- | --- |
| `attribute_view` (`owners`, `attributes`, `after`, `limit`) | The own owners, and of others what is `visible` to `all`. Per attribute `amount`, `available`, and of pools `limit` and `share` if the cap may be seen too. |
| `attribute_relation_view` (`relation`, `after`, `limit`) | Bonds that the audience allows, with amount and tier. |

`player` on an owner says who holds it. An owner with an `area` is shown only to the members of the Rules group of that name. An owner that is not shown is not mentioned. Give a boss a derived `bar` with `"visible":"all"` that reads the share of its health, and nobody learns the number.

On the host, [Watch Gameplay Attributes](../Source/ExtendedSQLAttributes/Public/ESGAttributeWatch.h) reads committed amounts for one viewer in Blueprint and C++. Give it the fields that this viewer may see, and new ones with **Set Attribute Visibility** when that changes. Watches of one scope share their query.

## Travel to another world

With [declared travel](Transfer.md#declare-what-travels) every attribute that `travels` goes with the character: the base of a value, the content of a pool. Bonuses stay with what gives them. A pool arrives with what it held, never with a share. What does not fit under its cap yet is kept for ten seconds, so 120 arrows are there again when the talent for the large quiver has arrived too. The owner may be made after the arrival, `attribute_add` puts the numbers on it. `attribute_carry` does the same for your own transfer. It reports nothing except a reservation that is not covered any more.

## Time and saves

* Bonuses with `until`, reservations and tiers that decay are settled by the shared alarm, see [Scheduling](Scheduling.md). A read never counts a bonus that is over, even if the alarm is late.
* `attribute_remove` refuses an owner with live effects, use `effect_retire` for both. What an owner held leaves with it. Only its generation stays, so an old message cannot reach a new owner.
* What a traveller brought for an owner that nobody ever made goes with [`rule_prune`](HostWork.md).
* Worlds of earlier releases are converted when they open, among them sources that a purchase had stored under the name of its feature. Numbers that had a feature of this plugin as provider are open from then on.

## Decisions for your project

* Does a pool keep its amount or its share when the cap changes?
* What does a hit in progress do when one of ten targets is gone? `independent` or refuse.
* May a price touch reserved units? May a hit?
* Which numbers does another player see?
* Do bonds outlive those who had them?

## Verification and limits

512 attributes per owner, 512 readers of one attribute, 32 in a row, 64 points per curve, 256 changes per plan. An aura writes a row for each follower and one for each of its numbers that moves. The plan of a guest takes about 240 such rows, for example 40 followers with five numbers each, and is refused with `plan_too_large` beyond. The host has [more room](Storage.md#what-one-commit-may-cost). A settlement of plain hits runs on the database thread, without the evaluator: every step changes a different owner by an open pool inside its bounds, without reserved units, shields or dependents. The answers are the same in both ways, [OneThousandHitsEqualTheEvaluatorSQL](../Source/ExtendedSQLAttributes/Private/ESGAttributeBehaviourTests.cpp) compares 1,020 of them.

[Frame300](../Source/ExtendedSQLAttributes/Private/ESGAttributeFrameTests.cpp) hits 100 of 300 owners in each of nine batches. The budget is 5 ms on the database thread and 0.3 ms on the game thread. In 45 batches of a Win64 Shipping build the database thread took 3.2 ms in the median and 4.9 ms at most, the game thread 0.08 ms at most. [Results.json](../Tests/Results.json) has every run. Measure on your own target hardware.

Run `UnrealExtendedSQLGameplay.Attributes` and `UnrealExtendedSQLGameplay.Played.attributes`. [Model100k](../Source/ExtendedSQLAttributes/Private/ESGAttributeModelTests.cpp) compares 100,000 changes with a separate model. The scenario files in `Tests/Scenarios/attributes` are short examples of the rules above.
