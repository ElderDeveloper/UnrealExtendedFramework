# Items and containers

Enable `items`. It keeps stacks of items in containers: bags, chests, equipment and the ground. Every operation here is a step of a host plan ([Rules](Rules.md)). A player sends a decision, and the host builds the plan ([guest views](GuestViews.md)). The host checks reach and permission in the world. The writer checks everything else: room, weight, ownership, reservations and prices.

[A first bag](#a-first-bag) · [Define an item](#define-an-item) · [Containers](#containers) · [Give and move](#give-and-move) · [What joins a stack](#what-joins-a-stack) · [Spoiling](#spoiling) · [Belonging](#belonging) · [Places, pins and presets](#places-pins-and-presets) · [What worn items give](#what-worn-items-give) · [Change and use](#change-and-use) · [Pay](#pay) · [Reserve](#reserve) · [Recipes and jobs](#recipes-and-jobs) · [Paid attempts](#paid-attempts) · [Shared chests and the ground](#shared-chests-and-the-ground) · [Views](#views) · [Events](#events) · [Time, opening and cleaning](#time-opening-and-cleaning) · [Releases](#releases) · [Attachments](#attachments) · [Journeys](#journeys) · [Blueprint and C++](#blueprint-and-c) · [Coming from an earlier release](#coming-from-an-earlier-release) · [Limits](#limits) · [Tests](#tests)

## A first bag

```json
{"do":[
  {"do":"item_define","item":"ore","title":"Iron ore","max_stack":10,"weight":1},
  {"do":"item_container_add","container":"bag","owner":"alice","slots":20,"columns":5,"max_weight":80},
  {"do":"item_container_add","container":"chest","owner":"alice","slots":20},
  {"do":"item_give","item":"ore","to":"bag","count":5,"stack":"lot","cost":17},
  {"do":"item_move","stack":"lot","from":"bag","to":"chest","count":2},
  {"do":"item_count","from":"bag","item":"ore"}
]}
```

Three units stay in the bag, two are in the chest. A plan happens completely or not at all. A misspelled argument is refused before anything starts, and `FESGResult::Where` names its place. It also names the price line, the move line or the container that a refusal is about.

## Define an item

| Field | Meaning |
| --- | --- |
| `title`, `description`, `icon`, `value`, `data` | For screens and shops. `data` is an object of your own. |
| `max_stack` | Units in one stack, 1 by default. |
| `weight` | Up to four decimals, added up exactly. Ten times 0.1 is 1. |
| `width`, `height`, `rotate` | Cells in a container with `columns`. With `rotate` it may lie across. |
| `slotless` | Takes no place, but weighs and counts. |
| `tags` | Words that containers, places and prices ask for. |
| `also_fills` | Further named places that stay empty beside it, such as the off hand for a bow. They need not accept it, and a container without them does not mind. |
| `stays`, `bind`, `binds_on`, `allows`, `most_owned`, `owned_by` | [Belonging](#belonging). |
| `lasts`, `lasts_step`, `clock`, `freshness`, `turns_into` | [Spoiling](#spoiling). |
| `fields`, `traits`, `identity` | State of one copy, shared values, and [what counts as the same](#what-joins-a-stack). |
| `gives` | [What it gives while it is worn](#what-worn-items-give). |
| `use`, `charges` | [What happens when somebody uses it](#change-and-use). |
| `pins`, `portable` | Names of pins that may hold it, and `false` for an item that never leaves this world. |
| `inner` | A [kind of container](#containers) that every copy brings along, such as the sockets of a sword or the inside of a chest. Its `max_stack` is 1. The container is called `inner_7` with a number of its own, and the views list it with the copy. An empty one leaves together with the item. |

Installing the same definition again is no change, and the same goes for container kinds and recipes, so a game can install its catalog at every start. Another definition for a known item is refused. Use [a release](#releases) for that. A definition can have 32 KB.

**Fields** give each copy typed state. A wrong name, type or value is refused instead of stored.

```json
{"do":"item_define","item":"pistol","fields":{
  "ammo":{"type":"int","min":0,"max":6,"default":6},
  "wear":{"type":"real","min":0,"max":1,"step":0.01,"default":0},
  "engraving":{"type":"text","visible":"all"},
  "cursed":{"type":"bool","visible":"host"}}}
```

* `type` is `int`, `real`, `text`, `id` or `bool`. `choices` limits a text or ID, `ignore_case` stores it in lower case, `step` rounds a number, so equal copies stay equal.
* `visible` says who sees it in a [view](#views): the `holder` (default), `all` who may look into the container, or only the `host`. A question of a player that filters by a `host` field is refused with `private`.
* `merge` says [what happens when two stacks join](#what-joins-a-stack).
* `quality` is built in. Declare it as a field to give it bounds, a default or a merge rule. Without a default it begins at zero, or at the bound next to it.

Without `fields` the `state` of a copy is free, up to 16 KB, and only a new grant can set it.

**Shared traits** belong to all copies. The definition hands them to the typed traits of [Rules](Traits.md), where other features can read them with `owner_type` `item`.

```json
{"do":[
  {"do":"rule_trait_register","trait":"potion","version":1,"owners":["item"],"fields":{"power":{"type":"int"}}},
  {"do":"item_define","item":"tonic","max_stack":5,"traits":{"potion":{"power":25}},
   "use":[{"do":"rule_change","key":"health","amount":{"trait":"potion","field":"power"}}]}
]}
```

Give a template ID instead of the object to use a template.

## Containers

`item_container_add` makes a root with an `owner`, or the inside of a single item with `parent`. Bags can lie in bags, eight levels deep. Every bag around a stack carries its weight.

| Field | Meaning |
| --- | --- |
| `slots`, `columns` | Places, and cells in a row for a grid. Without `slots` there is no fixed number of places. |
| `slot_names` | Named places in order: `[{"name":"main_hand","accepts":["weapon"]}]`. |
| `max_weight`, `stack_limit`, `accepts` | The most weight, the most units of one stack, and the tags that may enter. |
| `role` | `storage` by default. A worn item asks for a role such as `equipment`. |
| `joins` | `false` keeps new units out of old stacks. On the ground that is the default. |
| `binds` | Whatever enters belongs to the owner for good. |
| `deposits` | Who may put something in: `all`, only the `owner`, or `none`, as for a reward chest. |
| `travels` | `true` takes it along when its owner [visits another world](#journeys). |
| `shared`, `world` | [An open chest or the ground](#shared-chests-and-the-ground). They belong to nobody. |

**Kinds** hold the limits for many containers. A field of the container itself comes first.

```json
{"do":[
  {"do":"item_container_define","kind":"pouch","revision":0,"slots":6,"max_weight":12},
  {"do":"item_container_add","container":"belt","owner":"alice","kind":"pouch","slots":8}
]}
```

A later `item_container_define` with the current revision changes every pouch at once, or none if one of them could not hold its contents any more. When places are added, renamed or removed, or a grid gets other `columns`, everything stays at the place with the same name, or in the same column and row. What has lost its place gets a free one. With `"explain":true` it changes nothing and names those containers under `problems`. `{"do":"item_container_define","kind":"satchel","was":"pouch"}` only gives the kind another name: every pouch, the items with such an interior and the plans that make one follow.

`was` gives a kind another name, and nothing in the containers moves. `"remove":true` ends a kind that no container and no item uses.

`item_container_set` changes one container. `clear` removes limits. `owner` hands the container and everything in it to somebody else, `shared` opens or closes it for others. Both end every open view, only the host may do them, and a new owner is refused while something inside is reserved.

```json
{"do":"item_container_set","container":"belt","max_weight":20,"clear":["slots"]}
```

`item_container_remove` refuses a container that is not empty. Say `"contents":"move"` with `to`, or `"contents":"destroy"`. What is reserved stays promised, so it always refuses.

## Give and move

`item_give` puts a new grant into one container. Without `to` it goes to an `owner`, by default the issuer, into the first of their containers that takes all of it: those with these `roles` in this order, or else every one that is no equipment and no socket. It joins equal stacks first and then uses free places. `or_to` lists where it may go instead, and the answer names the `container`. A grant is never spread over two of them.

```json
{"do":"item_give","item":"ore","count":4,"to":"bag","or_to":["chest"]}
```

`cost` is the price of the whole grant, `cost_parts` the same by input, for example `{"wood":3,"fee":2}`. A missing cost stays unknown. `quality`, `state`, `variant`, `provenance` and `bound` describe the copies. `item_room` tells how many more units a container could take, at most. With `owner` it is the best of the containers in which `item_give` would look, and the answer names it.

`item_move` moves one stack, or up to 128 with `moves`. All of them leave before the first arrives, so a full bag can still swap.

```json
{"do":"item_move","moves":[
  {"stack":"lot","from":"bag","to":"chest","count":2},
  {"stack":"lot","from":"bag","to":"belt"}
]}
```

* Without `count` a line takes everything that is left. Without `slot` or `slot_name` it joins equal stacks and then takes free places. `"separate":true` never joins.
* One stack may go to several places. What stays behind keeps the ID. If nothing stays, the first part that needs a place of its own keeps it.
* When several lines fill one stack, the last line fills it first and the others get the places in their order. `"ordered":true` works strictly from the first to the last.
* A locked stack takes nothing in, unless `"join_locked":true` asks for it.
* `revision`, `birth` and `custody` refuse a stack that is not the one the player saw (`moved_on`).
* The answer lists under `transfers` where the units went.

`item_plan_move` turns a gesture of a player into such a move without changing anything: `drag`, `equip`, `split`, `quick`, `free`, `swap`, `sort`, `pickup` or `drop`.

```json
{"do":"item_plan_move","gesture":"split","from":"chest","stack":"stack_1","revision":3,"count":1,"explain":true}
```

The answer holds the complete `plan`, the change of weight, and for every contribution the final stack with its cells and total and what the moved units cost (`moved_cost`). Keep the plan on the host, check reach again and submit it. It is refused with `moved_on` only if one of its containers changed, whatever else happened in the world. With `explain` a refused gesture answers `value:false` with the `reason` and the `line`.

`item_tidy` combines equal stacks and sorts by `stack`, `title`, `quality` or `value`. Locked, reserved and spoiled stacks and bags stay in place. A second time it changes nothing. A container with named places refuses, because there every place has its own meaning.

```json
{"do":"item_tidy","container":"chest","sort":"title"}
```

`item_take` consumes. [Prices](#pay) explain what it takes.

## What joins a stack

Two stacks join when they have the same item, variant, provenance, owner binding, cost shape, quality and state. A field can say otherwise with `merge`:

| `merge` | When two stacks join |
| --- | --- |
| `equal` | They must have the same value. This is the default. |
| `keep` | The receiving stack keeps its value. |
| `sum` | The values add up and split again by units, like the drops in a flask. |
| `mean`, `min`, `max` | By units, the smaller or the larger one. |
| `origin` | Every unit remembers its own value. The stack shows it while all agree, and only then a price that asks for the field finds it. |
| `reject` | Such stacks never join. |
| `custom_…` | Your own rule, registered with `ESG::Items::RegisterMixing` ([ESGItemPolicies.h](../Source/ExtendedSQLItems/Public/ESGItemPolicies.h)). |

```json
{"do":"item_define","item":"ink","max_stack":9,"fields":{
  "drops":{"type":"int","merge":"sum"},"hue":{"type":"real","merge":"mean"},"maker":{"type":"id","merge":"origin"}}}
```

**Costs stay exact.** A stack remembers what each grant cost. If five units cost 17, two of them carry 6 and three carry 11, however often they were split and joined, and the total never changes. Many small purchases are folded, so a stack of 300 single coins stays a small row with the exact total. Only the order in which equal units are spent is forgotten, and above 24 different prices neighbouring ones are averaged.

`item_compare` tells whether two stacks are the same under a policy, and the first field in which they differ. `stack` is the rule above. `price`, `restock`, `recipe` and `pin` compare the fields that the definition lists under `identity`.

```json
{"do":[
  {"do":"item_define","item":"package","max_stack":10,"identity":{"version":1,"price":["product"],"restock":["product","rarity"]}},
  {"do":"item_give","item":"package","to":"bag","stack":"red_box","state":{"product":"tea","rarity":2}},
  {"do":"item_give","item":"package","to":"bag","stack":"blue_box","state":{"product":"tea","rarity":3}},
  {"do":"item_compare","left":"red_box","right":"blue_box","policy":"price"}
]}
```

## Spoiling

`lasts` is a time in world milliseconds. Berries that were picked at different times still share one stack. Each part keeps its own deadline, and the first to spoil is the first to be used.

```json
{"do":[
  {"do":"item_define","item":"jam","max_stack":10},
  {"do":"item_define","item":"berry","max_stack":10,"lasts":60000,"turns_into":"jam"},
  {"do":"item_give","item":"berry","to":"bag","count":3}
]}
```

* `freshness` chooses another rule: `separate` stacks for each deadline, the `earliest` for all, or the `average`. `lasts_step` rounds deadlines up, so things picked within the same minute share one.
* `"clock":"town"` counts `lasts` in the ticks of a [calendar](Scheduling.md) instead of milliseconds. Bread with `"lasts":3` is stale when this calendar has gone on by three, however long that takes. Its `expires` is a tick then, and answers name the `clock` beside it.
* From its deadline on a unit cannot be used, sold or worn. `item_expire` settles it, usually through the [alarm](#time-opening-and-cleaning). The product of `turns_into` keeps the cost, the owner and the provenance.
* A product that finds no place waits with its reason. It is tried again later, and at once when something in its container changes.
* A reserved copy, and everything in a reserved bag, is settled when the reservation ends. A job took its inputs when it started, so their deadline no longer matters.

## Belonging

* `"bind":true` binds a copy to the first player who gets it. `binds_on` waits until somebody `equip`s it or makes the first `use`. `"stays":"owner"` is the same rule, `"stays":"container"` keeps a copy in the bag where it first arrived.
* The ground and `shared` chests belong to nobody. Nothing binds there, nothing there counts for a player, and nobody gets an effect from it. What comes in a bag from there is bound like everything else that arrives.
* `allows` lists what a bound or confined copy may still do: `move`, `drop`, `trade`, `pay`, `hold`, `use`, `pin`, `upgrade`, or a `purpose` of your own. Without the list it may do everything that its binding permits.
* `most_owned` limits how many one player has in all bags together. What was paid into an open attempt and what an open job will deliver counts too, so a refund or a product always finds its owner. With `"owned_by":"world"` it counts everything that exists. Whoever has too many already, for example after a release, keeps them and can use, move and lose them, but gets no more.

```json
{"do":"item_define","item":"family_axe","stays":"container","slotless":true,"allows":["pin","use","upgrade"]}
```

This axe never pays for anything and never leaves its bag, but it can be pinned, used and improved.

## Places, pins and presets

`slot_name` puts an item into a named place. `also_fills` claims further places, and a swap can empty them in the same move.

```json
{"do":[
  {"do":"item_define","item":"sword","tags":["weapon"]},
  {"do":"item_container_add","container":"gear","owner":"alice","role":"equipment","slot_names":[
    {"name":"main_hand","accepts":["weapon"]},{"name":"off_hand","accepts":["weapon","shield"]}]},
  {"do":"item_give","item":"sword","to":"gear","stack":"blade","slot_name":"main_hand"},
  {"do":"item_pin","pin":"quick_1","stack":"lot"}
]}
```

A **pin** points to a stack that stays in its bag. `mode` is `hotbar` or `equipment`, and an equipment pin counts as worn. Without `stack` the pin is cleared, an equipment pin only while its item is not reserved. When the stack is used up or changes hands the pin goes with it, unless the definition lists under `identity.pin` what makes another stack good enough. `"pin":[]` accepts any stack of the same item.

A **preset** remembers a set of worn items and puts it on again. It moves things that the player still has, so it never makes a copy.

```json
{"do":[
  {"do":"item_preset_save","preset":"fight","container":"gear"},
  {"do":"item_preset_wear","preset":"fight","from":"bag"}
]}
```

A stack, such as arrows, is worn as a whole. If the remembered stack is gone, another copy of the item stands in. Write `slots` yourself to say what may stand in, for example `[{"slot":"main_hand","tag":"weapon"}]`. What was worn goes back into the first root, and if it does not fit nothing changes. `"partial":true` accepts missing pieces and lists them.

## What worn items give

`gives` lists endless effects of [Effects](Effects.md) that last as long as the item lies in one of the roles or pins under `in`.

```json
{"do":[
  {"do":"attribute_add","owner":"alice","attributes":{"speed":{"amount":100}}},
  {"do":"effect_define","effect":"light","lifetime":"endless","stacking":{"numbers":"each","max":2},"while_active":[{"attribute":"speed","amount":10}]},
  {"do":"item_define","item":"ring","tags":["weapon"],"gives":[{"effect":"light","as":"bonus","in":["equipment"]}]},
  {"do":"item_give","item":"ring","to":"gear","stack":"silver","slot_name":"off_hand"},
  {"do":"item_gives","owner":"alice"}
]}
```

* Every worn copy has its own grant. Taking one ring off leaves the other alone. Use `as` to give the same effect twice from one item.
* The effect needs `"lifetime":"endless"` and must keep one member for each source: no `stacking`, `by` `source` or `none`, or `"numbers":"each"`. A full group refuses the next item with `stack_full`. In an exchange the old grant leaves first.
* `"inherit":true` lets a gem inside a sword give its effect while the sword is worn.
* Without `in` it gives wherever a player has it. The ground and chests receive nothing. Somebody who gets attributes only later receives the effects at that moment. A spoiled item gives nothing.

### Grant inputs and repair

`level`, `copies` and `inputs` take a number, or the place in the item where it stands. `times` and `plus` calculate with it.

```json
{"do":"item_define","item":"rune_blade","tags":["weapon"],"fields":{"charge":{"type":"int","min":1,"max":9,"default":2}},
 "gives":[{"effect":"light","in":["equipment"],"level":{"state":"charge","times":2,"plus":1}}]}
```

The sources are `{"state":"charge"}`, `{"trait":"potion","field":"power"}` and `{"of":"quality"}` or `{"of":"count"}`. A change of the item amends the running effect and keeps its clock. The older forms `level_from`, `copies_from` and `inputs_from` work as before.

One item can give about a hundred effects. Each takes two of the 256 calls of a plan when somebody puts the item on, and beyond that the plan is refused with `action_budget`.

`item_reconcile_grants` compares all worn items with the running effects and repairs what is missing or left over, up to `limit` stacks at once. Repeat it while `more` is true. The opening of a world and a release do it by themselves. Call it when you changed a shared trait that a grant reads, or the definition of an effect that worn items give. It also brings an effect that still runs under an unsuitable older definition to the present one. A stack that cannot be repaired is listed under `problems` and does not stop the others.

[The audit](../Tools/itemgrants.py) checks grants before you ship: `python Tools/gameplay.py audit PROFILE PLANS.json`.

## Change and use

`item_change` changes the quality, the lock and the declared fields of one stack. `set` writes values, `add` adds to numbers, `clear` removes optional ones.

```json
{"do":[
  {"do":"item_give","item":"pistol","to":"bag","stack":"gun"},
  {"do":"item_change","stack":"gun","revision":1,"add":{"ammo":-1,"wear":0.01},"set":{"engraving":"Betsy"}}
]}
```

`item_use` consumes copies and runs the `use` steps of the definition once for each of them. Everything happens or nothing.

```json
{"do":[
  {"do":"item_give","item":"tonic","to":"bag","stack":"tonics","count":3},
  {"do":"item_use","stack":"tonics","count":2}
]}
```

The steps can name `@use.owner`, `@use.container`, `@use.stack`, `@use.item`, `@use.issuer` for whoever pressed, and the `target` of the call as `@use.target`. A plain `@issuer` is the player for whom the steps run. A number can come from the item as in the grants above. What names nobody is for the owner of the item, also when the host uses it for a player. In an open chest it is for the player who uses it. The steps carry the rights of the author, not those of the player: a condition may read a fact that only the host knows. The same goes for worn effects and for the facts and the currency of a recipe. An answer to the player leaves out a level that the player may not read.

`charges` keeps the item and spends one of its fields instead. With `"empty":"consume"` the last charge uses it up, otherwise an empty one answers `no_charges`. In a stack every copy has its own charges: the used one leaves the stack. With `"merge":"sum"` the charges of the whole stack are one number.

```json
{"do":"item_define","item":"wand","fields":{"charges":{"type":"int","min":0,"max":3,"default":3}},
 "charges":{"field":"charges"},"use":[{"do":"rule_change","owner":"@use.owner","key":"sparks","amount":1}]}
```

## Pay

`item_take` pays one line, or several with `price`. The sources are one container with `from`, up to 32 with `roots`, or all containers of a player with certain `roles`.

```json
{"do":"item_take","roles":["storage"],"price":[
  {"item":"ore","count":2},
  {"any":["berry","tonic"]}
]}
```

* A line asks for a `stack`, an `item`, `any` of several, a `tag`, or something `like` another stack under a `policy`. Further words narrow it: `quality`, `traits` (fields of the state), `variant`, `provenance`, `bound`, `unbound`, `owner`, `container`, `within`, `outside`. `quality` and the fields accept a range such as `{"at_least":2,"at_most":4}`.
* The preferred copies pay, whatever the order of the lines: unlocked before locked, the first to spoil, then the order of the roots, the slot and the ID. A copy that fits several lines is used where it is needed.
* A lock is a wish of the player. Locked copies pay when nothing else can. `"locked":"never"` leaves them out. Reserved and spoiled copies and bags with an interior never pay.

`item_quote` asks the same question without paying. Its `selection` names the copies. Pass it to `item_take` or `item_hold` to pay with exactly these, otherwise the answer is `stale_selection`. With `"explain":true` a price that cannot be paid lists what is missing for each line.

```json
{"do":"item_quote","from":"bag","explain":true,"price":[{"item":"ore","count":99}]}
```

`item_count` returns `count`, `available`, `reserved` and `locked` units, the `weight` of the containers and the next deadline. `item_tagged` and `item_weight` answer one value for conditions. All three understand the words of a price line, and `"purpose":"trade"` counts only what may be [traded](#belonging).

## Reserve

`item_hold` promises copies to somebody, by stack or by `price`. A part of a stack becomes a stack of its own.

```json
{"do":[
  {"do":"item_give","item":"ore","to":"bag","count":6,"stack":"heap","separate":true},
  {"do":"item_hold","hold":"sale","purpose":"trade","until":60000,"stacks":[{"stack":"heap","count":2}]}
]}
```

A reserved copy cannot move, pay or change, and neither can the bags around it. A job reserves its inputs under its own ID, so a reservation and a job cannot have the same name at the same time. `item_hold_settle` with the generation and the `purpose` hands it over with `to` or spends it with `"consume":true`. A bag with an interior can be handed over, but not spent. `item_release` gives it back. After `until` the alarm releases it. A `generation` never comes twice, so an old message cannot end a new reservation.

## Recipes and jobs

A recipe says what is taken and what comes out. It names only items that are defined, so install these first. Changing it needs the current `revision`, which [`item_catalog`](#releases) tells, and `"remove":true` ends it. `{"do":"item_recipe","recipe":"smelt_ore","was":"smelt","revision":3}` gives it another ID and changes nothing else: its jobs and the plans and filters of all features follow. Running jobs keep the recipe with which they started. `only_when` is a condition for whoever crafts, asked with the quote and at the start: `{"ask":"progression_rank","track":"navigation","node":"knots","at_least":1}`. Otherwise the answer is `not_now`.

```json
{"do":[
  {"do":"item_define","item":"bar","max_stack":10},
  {"do":"item_define","item":"coal","max_stack":20},
  {"do":"item_define","item":"hammer","fields":{"edge":{"type":"int","min":0,"max":50,"default":50}}},
  {"do":"item_recipe","recipe":"smelt","revision":0,"route":"forge","lane":"fire","duration":5000,
   "price":[{"item":"ore","count":2},{"item":"coal","fuel":true}],
   "tools":[{"item":"hammer","wear":{"edge":1}}],"output":{"item":"bar"},
   "quality":{"from":"mean","lines":[0],"plus":1,"most":5},"costs":"inputs"}
]}
```

| Field | Meaning |
| --- | --- |
| `price` | What each run consumes. A line with `"fuel":true` comes only from the container `fuel_from`. |
| `tools` | Reserved for the job and given back. `wear` lowers fields, `"breaks":true` removes a worn-out tool. |
| `catalysts` | Must be there at the start and are neither used nor reserved. |
| `output`, `byproducts` | The products, with quality, state and variant. |
| `upgrade` | Instead of a product: a change of one item, for example `{"tag":"weapon","add":{"quality":1},"most":5}`. The player names it as `target`. It never pays for itself, another copy of the same item can. |
| `quality` | `from` the `mean`, `lowest` or `highest` input, or `fixed`. Then `plus`, `per_level`, `least`, `most` and `step`. |
| `costs` | `authored` as written in `output`, exactly the `inputs`, or `inputs_and_fee`. Costs by input add up under `cost_parts`, at most 64. Beyond that the cheapest are one sum, `other`. |
| `failure` | `chance`, better or worse `per_level`, the share of inputs that `returns`, and what it `gives` instead. |
| `fee`, `currency`, `learned_fact`, `level_fact`, `min_level` | A fee in a fact, and what the player must know. |

`item_job_quote` calculates everything for the player: products, quality, time, fee and the exact copies. With `explain` it names what is missing. Send the same arguments and the returned `quote` with `item_job_start`. If anything changed in between, the answer is `stale_quote`.

```json
{"do":[
  {"do":"item_container_add","container":"furnace","owner":"alice","slots":2},
  {"do":"item_give","item":"coal","to":"furnace","count":5},
  {"do":"item_give","item":"hammer","to":"bag"},
  {"do":"item_job_quote","recipe":"smelt","route":"forge","roles":["storage"],"to":"chest","fuel_from":"furnace","explain":true}
]}
```

A job needs no recipe. This one takes the inputs directly:

```json
{"do":"item_job_start","job":"first","from":"bag","price":[{"item":"ore","count":2}],"units":2,"duration":1000,"output":{"item":"bar","to":"bag"},"auto":true}
```

* The inputs are reserved at the start. `item_job_complete` finishes one unit when its time has come, and the alarm does that for you. The product waits as a claim until `item_job_collect` finds a place for it, or at once with `"auto":true`. A finished unit comes whole, a product with its by-products, and the bag takes as many units as fit. `left` says how many copies still wait. `"partial":true` also takes single copies of a unit that the bag cannot hold. Two tries at the same time never pay twice.
* `batch` makes more in one go, `units` one after the other. `item_job_cancel` gives back the inputs, the fee and the tools of the units that are not finished.
* With a `lane` one job of that name runs at a time, or as many as `lanes` says. The next one is refused with `busy`. Without a lane there is no limit. `item_job_hurry` and `item_job_pause` change the time.
* `line` hands the time to the [scheduler](Scheduling.md): with its `lanes`, `capacity`, `priority`, `clock` and `retry_after`. Then use `rule_hurry`, `rule_pause` and `rule_line`.
* If the named container belongs to somebody else by now, collecting answers `not_yours`. Name another one with `to`. `"needs_room":true` refuses to start when the product would not fit today.

## Paid attempts

An attempt takes a fee now and decides later, for example after a minigame.

```json
{"do":[
  {"do":"item_give","item":"ore","to":"bag","count":4},
  {"do":"item_attempt_start","attempt":"polish","stack":"gun","deadline":90000,"chance":0.75,"requires":3,
   "failure":"damage","fee":{"from":"bag","item":"ore","count":2},
   "returns":{"timeout":["fee"]},"on_success":{"add":{"quality":2}}}
]}
```

* `item_attempt_end` with the `score` settles it. Below `requires` it fails without a draw. The draw repeats for the same request and cannot be predicted. A `seed` fixes it at the start, or the host passes a `draw`.
* Success adds one to the quality, or does what `on_success` says. A failure changes nothing, or it does `damage` (or `on_damage`) or `destroy`. A `protection` that was paid prevents both.
* `returns` lists for each outcome which charges come back: `success`, `failed`, `protected`, `damaged`, `destroyed`, `forfeited`, `timeout`, `target_changed`. If they find no place they stay owed. Ask for them later with `to`.
* The target may move inside its bag and may be locked. Leaving the bag or any other change ends the attempt.
* After a lost connection the host sends `"disconnect":true`, and the player gets everything back with `"refund":true` or `to`.

## Shared chests and the ground

A container with `"shared":true` needs an open view. The host checks reach and calls `item_open`. Each action then carries the generation from the answer.

```json
{"do":[
  {"do":"item_container_add","container":"party_chest","owner":"party","shared":true,"slots":10},
  {"do":"item_open","container":"party_chest","verified":true,"ttl":60000},
  {"do":"item_give","item":"ore","to":"party_chest","count":3,"stack":"loot","verified":true,"access":{"party_chest":1}},
  {"do":"item_move","stack":"loot","from":"party_chest","to":"bag","verified":true,"access":{"party_chest":1}}
]}
```

`"read_only":true` opens it only for looking. `item_close` and `item_revoke` end a view, and so does the next opening of the world.

A container with `"world":true` is the ground. The host adds `"verified":true` after checking the distance. A whole stack goes down and comes up with its contents. It gets a `spawn` number, and only a pickup with this number succeeds, so two players never get the same thing. More units than one stack holds become several stacks, each with its own number under `transfers`. A pickup joins stacks in the bag.

```json
{"do":[
  {"do":"item_container_add","container":"field","owner":"world","world":true},
  {"do":"item_give","item":"bar","to":"field","count":2,"stack":"drop","verified":true},
  {"do":"item_move","stack":"drop","from":"field","to":"bag","spawn":1,"verified":true}
]}
```

## Views

A client can open these views itself ([guest views](GuestViews.md)). Each answers for the asking player alone.

| Question | Content |
| --- | --- |
| `item_bags` | The own containers and open chests with role, places, weight and limits, the pins and the presets. |
| `item_contents` (`container`, `after`, `limit`) | The stacks of one own container or open chest, by ID. |
| `item_worn` | What lies in containers with the role `equipment`, by place, and equipment pins. |
| `item_work` | Own jobs with deadline and progress, reservations, attempts with what they offer, and [parcels](#journeys). |

In an own container a player also sees cost, binding and `holder` fields, in a chest only `all` fields. Times are world times. A perishable shows when it `expires`, so a screen can count down by itself. A chest that is closed or runs out becomes unknown. The chance of an attempt shows only with `"show_chance":true`.

`item_inspect` returns one own stack with everything the host knows except `host` fields. `item_watch` pages through a chest for the [chest view](#blueprint-and-c).

## Events

Events carry IDs and numbers, never whole stacks. For quests, statistics and [triggers](Triggers.md) use these two. Equal ones of one plan are added up, so two hundred single coins are one event, and the contents of a bag that changed hands are included. What stays with the same owner is no event.

| Event | Fields |
| --- | --- |
| `item_gained` | `owner`, `item`, `count`, `cause`, `operation`, `container`, `stack` if it is a single one |
| `item_lost` | `owner`, `item`, `count`, `cause`, `operation`, `container` |

```json
{"do":"rule_trigger","trigger":"first_ore","revision":0,"event":"item_gained","filter":{"owner":"alice","item":"ore","cause":"pickup"},"actions":[
  {"do":"rule_change","owner":"alice","key":"ore_found","amount":1}]}
```

A plan reports at most 256 events. When more than that changes hands, such as a backpack with two hundred kinds of things, the rest follows with the next alarm. Nothing is left out.

The causes are `grant`, `trade`, `pickup`, `drop`, `deposit`, `withdraw`, `move`, `spent`, `used`, `fee`, `refund`, `craft`, `expiry`, `destroyed` and `attempt`. Most operations accept a `cause` of your own, such as `quest_reward`.

Every operation also reports itself: `item_given`, `item_moved`, `item_taken`, `item_used`, `item_changed`, `item_tidied`, `item_expired`, `item_deferred`, `item_reserved`, `item_released`, `item_container_changed` and so on. [Features/items.json](../Features/items.json) lists all of them.

## Time, opening and cleaning

[Watch Gameplay Scope](HostWork.md) does all of this by itself. It settles spoiled items, ended reservations, finished jobs, timed out attempts and unused attachments when they are due, each on its own. What refuses gets a reason and is tried again after 2, 4, 8 seconds and so on. The others go on.

* `item_wake` does the due work for a host without the alarm, up to `limit` pieces at once. Repeat it while `more` is true. A `count` of 0 with `more` means that the work has to wait. Call `effect_advance` if effects are due, and send `item_wake` in a plan of its own.
* `item_due` lists open deadlines and what waits for another try. After twelve tries a job, a reservation or an attempt counts as `stuck` and waits for you. `item_retry` with `kind` and `id` tries one again now, or gives it up with `"drop":true`.
* The opening of a saved world closes all chests, repairs the numbers of attachments and the worn effects, and reports what it could not repair.
* Finished jobs, attempts and reservations leave with `rule_prune`. At most 256 of each kind stay in any case.

```json
{"do":"item_due","kind":"job"}
```

## Releases

`item_migrate` changes the definitions of a world that is in use. It needs the current revision, 0 at first. All updates happen or none, and only the host may do it.

```json
{"do":"item_migrate","revision":0,"updates":[
  {"item":"ore","max_stack":5,"title":"Raw iron"},
  {"item":"coal","weight":0.5,"clear":["max_stack"]},
  {"item":"bar","renamed":"ingot"},
  {"item":"jam","retired":true}
]}
```

`item_catalog` tells the host where a world stands, so a game that opens an old one knows which of its releases are missing. It answers the `revision` of the catalog. With `item`, `kind` or `recipe` it shows the definition that this world has, for a kind and a recipe with a `revision` of its own. `list` pages through their names.

```json
{"do":"item_catalog","recipe":"smelt"}
```

* An update names the fields that change, `clear` removes fields, `define` replaces the whole definition.
* `renamed` gives the item another ID in every stack, recipe, job, attempt and preset, and then in the plans, filters, offers and prizes that other features have saved ([renaming](HostWork.md#rename-content-that-people-have-saved)). The definitions that you install must use the new ID too.
* `retired` stops new grants. What exists stays, and paid jobs still deliver. An upgrade or an attempt that began before a release ends at the nearest value that the new bounds allow. `"remove":true` ends a definition that nothing uses any more, otherwise the answer is `item_in_use` and `Where` names up to 32 places that still do, for example `loot/catalog/chest`.
* A smaller `max_stack` leaves larger stacks alone. They can be split and moved, but take nothing in. The answer counts them as `oversized`.
* A new field fills existing copies with its `default`. A field that is gone leaves them, and a number outside its new bounds goes to the nearest one. A shared trait follows its definition.
* Without `lasts` nothing of it spoils any more. With a new `lasts`, or on another `clock`, the time of existing copies begins at the release.
* If a container could not hold its contents any more, the release refuses. With `"explain":true` it changes nothing and lists these containers, and anything else that would stop it, under `problems`.
* A smaller `most_owned` takes nothing away from anybody. Running jobs go on when a tool has lost the field that it wears, it just no longer wears out.
* Before anything changes, every stored row is checked: trees, lots, reservations, pins, attachments and costs.

## Attachments

A picture, a recording or another large file belongs to one stack. Use the C++ interface [ESGItemAttachments.h](../Source/ExtendedSQLItems/Public/ESGItemAttachments.h) with a managed gameplay world that contains the attachment schema. `ESG::Items::SubmitAttachment` takes the bytes and this request.

```json
{"do":"item_attachment_put","stack":"portrait","slot":"painting","kind":"canvas",
 "birth":1,"custody":1,"revision":1,"base":0,"split":"share","portable":true,"viewers":true,"retention":5000}
```

* Take birth, custody and revision from a fresh inspection. `base` 0 creates it, later changes name the current base. Link, file and receipt are written together. A stack can have 16.
* `split` decides what a part of the stack gets: `refuse` (default), its own `copy`, or a `share` of the same file until one of them changes it with `"fork":true`. Stacks with attachments never join.
* When the last reference is gone the file stays for `retention` milliseconds, then the alarm removes it.
* `ESG::Items::ReadAttachment` with `item_attachment_info` returns the bytes. In an open chest or on the ground others may look at it if it was stored with `"viewers":true`.

For downloads give the request a repeatable `Disclose` check, then call `Result.BindDownload(Component, Controller)` on the host and `DownloadAttachment(Key, Result.Revision)` on the client. Every part checks the session, the controller, the revision and the permission again. Revoke the check and clear the cache of the client when somebody may no longer see it.

## Journeys

A character can [visit another world](Transfer.md) and take its things along. Say which containers travel, on the container or on its kind. `ESG::UseDeclaredTravel` does the rest.

```json
{"do":"item_container_set","container":"bag","travels":true}
```

* Everything in it goes along with its state, costs, binding, places, pins and the bags inside it. At home the empty container waits, abroad the character gets a container of its own. Names that somebody else uses there are replaced, and at home everything has its old name and place again. Presets stay at home and work again after the return.
* A perishable keeps the time that is left. The journey itself takes none.
* About 450 simple stacks fit into one journey, fewer if other features take much along. If stacks of very many single purchases make the ticket too large, their prices are averaged further. Totals stay exact. Beyond the [limit of a transfer](Transfer.md) the departure is refused with `too_much_cargo` and nothing changes.
* What the visited world does not know, or has no place for, stays packed and comes home unchanged.
* On the way back nothing is lost. What finds no place in the bags waits in a container with the role `luggage`, and a limit such as `most_owned` does not keep it out.
* What the home world cannot unpack, such as an item of a newer version, waits as a parcel. As soon as the item is defined it is unpacked by itself. `item_work` shows parcels to the player and `item_due` to you. `item_retry` with the kind `parcel` tries again, or gives it up with `"drop":true`.
* An item that got another name through a [release](#releases) meanwhile arrives under the new one.
* Everybody can give things to everybody abroad, also parts of a stack. Each unit remembers whose departure it left, with a companion from the same home and with somebody who lives there. If that departure is cancelled, its owner gets back only what nobody else has brought home. What others bring later stays out, because its owner has it again. The answer counts these units as `void`. After an ordinary return they are welcome, whoever has them.
* Home knows the last 32 cancelled departures of a character. A unit forgets its departure when somebody takes it to a third world first.
* The departure is refused while something in these containers is reserved (`reserved_cargo`), is the target of an open attempt (`outstanding_claim`), has an attachment (`linked_cargo`) or is `"portable":false` (`excluded_cargo`). The way home is refused while the character still has work or claims in the visited world.
* `item_carry_out` and `item_carry_in` are the two steps of this. A plan of your own never needs them.

**With your own transfer.** `item_export_check` lists what a character could take along: stacks, attachments, pins and worn effects. With `"claims":true` finished products and owed refunds are listed as `claims`. Give them out in the new world and end them here with `item_retry` and `"drop":true`.

```json
{"do":"item_export_check","from":"furnace","claims":true}
```

`ESG::Items::ExportAttachments(Session, Request, ByteLimit, Reply)` adds the files and checks sizes and digests. Use the returned `ScopeRevision` for the snapshot of the character.

## Blueprint and C++

Every operation of this guide has a generated [typed node](TypedSteps.md) with its own pins, for example **Item Job Start** and **Read Item Job Start**, and a struct of the same name in `ESGItemsSteps.h`.

[`UESGItemPlans`](../Source/ExtendedSQLItems/Public/ESGItemPlans.h) builds common steps from pins and arrays, checks them locally and reads answers. An empty text means that an input is wrong.

| Task | Nodes |
| --- | --- |
| Grant, consume, inspect, change | Give Items, Use Stack, Inspect Stack, Change Stack, Lock Stack |
| Move and sort | Check Item Moves, Move Stacks, Preview Transfer, Preview Tidy, Planned Transfer, Tidy Container |
| Pay and reserve | Quote Items, Apply Item Quote, Take Items, Reserve Stacks, Release Stacks |
| Containers and pins | Add Container, Resize Container, Remove Container, Pin Stack, Expire Stack |
| Ask | Count Items, Item Room, Item Tagged, Item Weight, Item Gives |
| Combine and read | Item Operation, Item Batch, With Item Access, Read Item Reply |

* **Preview Transfer** with preview on, then **Planned Transfer** on its receipt gives the exact move. Check reach again and submit it with a new ID.
* **Quote Items**, then **Apply Item Quote** on **Take Items** pays exactly the copies that were shown.
* **With Item Access** adds the reach that the host just checked and the numbers of open chests. Never pass on what a client sent.

[`UESGItemRequests`](../Source/ExtendedSQLItems/Public/ESGItemRequests.h) beside `UESGIntentComponent` on the player controller keeps the state of a button. **Send Item Request** sends an offered decision once, however often the button is pressed. **Can Send Item Request** drives the enabled state. After a lost answer **Retry Item Request** repeats the same decision under the same ID. Bind **On Item Request Changed** before sending, because a local answer can arrive at once.

[`ESG::Items::FChestView`](../Source/ExtendedSQLItems/Public/ESGItemChestView.h) loads a large shared chest page by page. Call `Next`, submit the request, pass the answer to `Receive`, and read rows with `Find`. `Invalidate` drops pages that are older than a change, and `Close` ends everything at once. Late pages are ignored.

## Coming from an earlier release

A world of an earlier release opens and goes on. Its rows are read as they are and move into the present form with the next change, at the latest when the world opens. These rules are different now:

* A field that a definition or a step does not know is refused, not ignored.
* Each container at the top counts its own changes. The revisions of a page of `item_watch` or in `observed` from before the update are out of date. The first opening closes all chests.
* Locked copies pay when nothing else can. `"locked":"never"` leaves them out as before.
* When several lines of a move fill one stack, the last line fills it first. `"ordered":true` keeps the order of the lines.
* Things with different deadlines share a stack. `"freshness":"separate"` keeps them apart.
* In shared chests and on the ground nothing binds, counts for `most_owned` or gives an effect.
* `item_container_add` for the inside of a bag that lies in a shared chest needs `verified` and the `access` of the opening, like every other change there.
* `item_tidy` leaves containers with named places alone and answers `fixed_places`.
* What a job has reserved may spoil meanwhile. The job still ends as promised.
* A quote for a recipe from before the update is `stale_quote`. Ask for a new one.
* When the host uses an item for a player, `@issuer` in its steps is that player. `@use.issuer` is the host.
* `item_tidy`, `item_job_start` and `item_job_cancel` answer only their own fields, no longer `stack`, `before` or `value` of a step inside them.

## Limits

| Limit | Value |
| --- | --- |
| Units in one stack | 1,000,000 |
| Lines of a move, a price | 128, 64 |
| Roots of a price | 32 |
| Nested containers | 8 |
| Named places, `slots`, `columns` | 4,096 |
| Cells of one item | 64 by 64 |
| Weight of one unit | 100,000 with four decimals |
| Units of a job, runs of a batch | 1,000, 64 |
| Stacks in one reservation or job | 1,024 |
| Presets of one player | 32 |

A scope is read as a whole and has a row limit ([Rules](HostWork.md#clean-up)). An operation looks only at the containers that it touches. In the development editor a move takes about 0.1 ms in a small world and about 1 ms among 6,000 stacks in 400 containers. Large items in a grid try up to 8,192 positions and then answer `search_limit`.

## Tests

The scenarios under [Tests/Scenarios/items](../Tests/Scenarios/items) play the examples and the rules of this guide in six ways, also over a save and a reopen ([format](Testing.md)). Native tests cover [random histories against a model](../Source/ExtendedSQLItems/Private/ESGItemHistoryTests.cpp), [prices against every possible payment and rows of earlier releases](../Source/ExtendedSQLItems/Private/ESGItemUpgradeTests.cpp), [recipes from the quote to the product](../Source/ExtendedSQLItems/Private/ESGItemRecipeTests.cpp), [the alarm and own merge rules](../Source/ExtendedSQLItems/Private/ESGItemHostWorkTests.cpp), [a journey to another world and back](../Source/ExtendedSQLItems/Private/ESGItemTravelTests.cpp), [large worlds](../Source/ExtendedSQLItems/Private/ESGItemScaleTests.cpp), [costs](../Source/ExtendedSQLItems/Private/ESGItemAllocationTests.cpp), [gestures](../Source/ExtendedSQLItems/Private/ESGItemGestureTests.cpp), [worn effects](../Source/ExtendedSQLItems/Private/ESGItemGrantRecoveryTests.cpp), [reservations](../Source/ExtendedSQLItems/Private/ESGItemReservationTests.cpp), [attempts](../Source/ExtendedSQLItems/Private/ESGItemAttemptTests.cpp), [attachments](../Source/ExtendedSQLItems/Private/ESGItemAttachmentTests.cpp), [pages of a chest](../Source/ExtendedSQLItems/Private/ESGItemPageTests.cpp), [releases](../Source/ExtendedSQLItems/Private/ESGItemReleaseTests.cpp) and [the Blueprint nodes](../Source/ExtendedSQLItems/Private/ESGItemPlansTests.cpp).

The [archive converter](../Tools/convert_item_archive.py) replays the recorded histories of the first SQL design. Run it with Python 3.13 and SQLite 3.49.1 on the planning page, `python -B Tools/convert_item_archive.py $PlanHtml "$Scratch/Edition4.bin"`, and start `UnrealExtendedSQLGameplay.Items.Edition4Replay` with `-ESGItemArchive=<absolute path to Edition4.bin>`. Without the argument this test skips. It checks the database and the old statements, not the present rules.
