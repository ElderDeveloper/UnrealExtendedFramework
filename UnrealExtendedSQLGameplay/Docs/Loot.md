# Loot

Tables, chests, guarantees and choices. A roll freezes what it has drawn. The reward is paid in the same transaction, or later at the player's word, and never twice.

## Open a chest

```json
{"do":[
  {"do":"loot_define","table":"chest","entries":[
    {"id":"coins","chance":1,"min":5,"max":9,"actions":[{"do":"item_give","item":"coin","to":"bag"}]},
    {"id":"crown","chance":0.02,"help_after":60,"actions":[{"do":"item_give","item":"crown","to":"bag"}]}]},
  {"do":"loot_roll","roll":"chest_7","table":"chest"}
]}
```

`roll` names this one opening. The same name returns the same result again with `duplicate:true` and gives nothing more, also through `loot_open`, until its receipt is [cleaned away](#what-stays-in-the-world). A chest that stands in the world therefore needs a `source`. The host runs the plan as the player who opens it. A roll that waits for its player can be made for somebody else with `owner`. `loot_paid` reports what was won.

| With | The roll |
| --- | --- |
| nothing more | pays at once and is `paid`. |
| `defer:true` | waits as `open` until `loot_take`, for example for a drop on the ground. |
| `choose:1` | offers its options until `loot_choose` names one of them. |
| `ends_at` | is over at this world time. The holds are given back, nothing is paid. |
| `source` | belongs to a chest, see below. |
| `provider` | is delivered by a service outside, see below. |
| `grant_variant` | assigns one variant ID to each local `item_give` reward. Only the host may supply it. |

An unpaid roll can be ended with `loot_cancel` and a `reason`. If a payment is refused, for example by a full bag, nothing has changed. The next try finds the same content, however often it is made, so a full bag cannot choose the prize. `to` on `loot_take` and `loot_choose` puts the items into another container. A guest can only name one that is open to them.

To keep rewards apart from ordinary stacks, add `"grant_variant":"bonus"` to `loot_roll` or `loot_open`. Preflight, chosen rewards and rerolls use the same variant, including child tables. Use it on `loot_forecast` to rehearse the same inventory constraints. An authored variant on a grant or a different variant on a duplicate roll causes `grant_variant_conflict`. This setting cannot be used with an external `provider`. The host can later [clear the variant on a stack](Items.md#change-and-use).

## Tables

| Field of a table | Meaning |
| --- | --- |
| `gate` | The chance that the table gives anything at all. A closed gate is no miss. |
| `entries` | Each with a unique `id` and either a `chance` from 0 to 1 or a `weight`. |
| `picks`, `max_picks` | How many weighted entries are drawn. In an offer the default is the size of the offer. |
| `most_value` | Budget for the `value` of everything in it. |
| `multiplier`, `qualities`, `quality_bias` | Quantities and grades of all entries. |
| `by_level` | Other values from a level on, for example `{"3":{"gate":1}}`. |
| `exact_tier` | The values of `by_level` count at exactly their level only. A roll can ask for this too. |
| `fallback` | Another table that gives what is missing in an offer that is too short. |
| `fortune_by`, `party_by` | An attribute of whoever opens it, and a group: their amount and the number of its members count like `fortune` and `party` of a roll that does not name them. |

| Field of an entry | Meaning |
| --- | --- |
| `actions` or `table` | The reward, or a child table. An empty list gives nothing and counts as nothing won. |
| `count`, `min`, `max`, `count_rolls` | The quantity, drawn once or as the mean of several draws. |
| `value`, `divisible` | Price per unit in the budget. A divisible entry is cut to what still fits. |
| `quality`, or `quality_min` and `quality_max` | The grade. `quality_values` gives each grade its own price. |
| `affixes` | `{"table":"runes","count":2}` draws names without repetition and stores them in the item. |
| `mandatory` | Must come, at least one of it, however small a multiplier is. Its share of the budget is kept free before anything else, also inside a child table, and its affixes are drawn from those that still fit. |
| `again` | A weighted winner stays in the pool. |
| `sort`, `party_step` | Order of the chances, and more chance for each further party member. |
| `only_when` | A condition without a `chance` in it. False leaves the entry out. Without an answer the roll is refused. |
| `by_level`, `eligible` | Other values from a level on, and a switch of the host. |

Publish related tables together. Either all of them change or none:

```json
{"do":"loot_publish","tables":{"rat":{"entries":[{"id":"tail","weight":1,"actions":[{"do":"rule_change","key":"tails","amount":1}]}]},
                               "wolf":{"entries":[{"id":"small","chance":1,"table":"rat"}]}}}
```

A table is checked when it is defined: unknown fields and actions, wrong or missing arguments, conditions that compare nothing, circles, grades that cannot be drawn, more guarantees than picks, limits that disagree, quantities above a million, and required rewards that never fit, also at the levels of its child tables. `Where` in the answer names the place. `loot_check` takes the same input and lists all `problems` without storing anything, or checks a stored `table`. With `"exact_tier":true` it looks at every tier by itself, for rolls that ask for one. Rolls that are open keep their old content. `loot_retire_table` removes a table that nobody needs any more, neither another table nor a quest, an encounter or a plan for later.

## Quantities

A single `item_give` takes the quantity of its entry. Write it on the entry or in the `count` of the action. When both have one, and with several actions, the quantity of the entry multiplies each of them: two kits of one sword and twenty arrows are two swords and forty arrows. This works for `item_give`, `rule_change`, `attribute_change` and `rule_fact` with `add`. `"use_count":"field"` names the field of another action, and `"use_count":false` leaves a step alone.

`{"roll":[5,9]}` draws any number inside an action. `amount_multiplier` of the roll and `multiplier` of the tables multiply the final quantity once, and only a remaining fraction costs another draw.

An action can depend on a condition: `{"when":{"ask":"rule_read","key":"knows","is":1},"then":[...],"else":[...]}`. `rule_each` gives the quantity to every member of a group.

Conditions, rewards and prices were written by the host and have its rights, also when a guest opens the chest. A guest who asks for the odds sees an entry as possible if its condition reads something hidden.

## Guarantees and limits

`help_step` raises the chance or weight with every miss. After `help_after` misses the entry comes for certain at the next opportunity. Both work for entries that open a child table too. An empty winner is a miss for the others. If what is due cannot be paid now, because it is too dear or nothing of it is left, it keeps its turn and the pick goes to another entry. If a waiting drop ends unpaid, its misses come back.

`most_times` limits how often an entry can be won, or how many units with `"limit_by":"units"`. An offer holds its place in the limit until it is decided or over.

| Field | Meaning |
| --- | --- |
| `scope` | Who shares the count: `holder` (default), `owner`, or any other name such as `world`. |
| `pity_scope` | Another circle for the misses, for example `"scope":"world","pity_scope":"holder"`: one stock for all, and patience of one's own. |
| `group` | Entries with the same group count together, across tables. |

`scopes` of the roll fills a name in: `"scope":"guild"` in the table and `"scopes":{"guild":"wolves"}` in the roll count for the wolves. A name that the roll does not fill in is used as it stands, so no player should be called like one of them. `holder` of the roll replaces the player, for example with one run of a dungeon.

Without a `group`, an entry with a limit counts under its own name in all tables, and these must agree on the limit. An entry with help alone counts per table. A member of a group that names no limit shares the one that a published table gives the group.

What was won and missed still counts when an update adds, changes or removes a limit or a group. An entry that joins a common limit brings its count along, and one that leaves a group takes a copy. Only a new `scope` begins a new count.

`loot_times` answers `misses`, `issued` and `reserved` for a `group`, and with `table` for one of its entries. If only one table has an entry of that name, `table` can be left out, otherwise the question is refused as `table_required`. Misses are only counted for entries with help, a `pity_scope` or a `group`. The count of an entry without limit, help or group is only a statistic and leaves with the [cleaning](#what-stays-in-the-world). Give the entry a `group` if a condition asks for it. A condition that a player sees can ask it too. With `"visible":"holder"` on the entry it answers only about the player's own scope, and with `"host"` not at all. `loot_reset` starts a count again, `loot_forget` removes all counts of a scope, for example when a run is over.

## Choices

```json
{"do":"loot_roll","roll":"level_4","table":"talents","choose":1,"offer_size":3,"ends_at":60000,
 "reroll":{"currency":"coins","fee":5,"grow":5,"limit":3}}
```

An offer never has more than `offer_size` options. If more chances come true, the first ones by `sort` stay. With fewer the `fallback` gives what is missing. If that is not enough either, the roll is refused as `short_offer`, unless `allow_fewer` is set. The budget covers the most expensive selection that a player can make, not everything on the table. `preflight:true` rehearses every reward, so nobody is offered what they cannot take. `exclude_on` names refusals that make room for another entry instead, for example `["no_room"]`.

`loot_reroll` replaces the options and takes the price from a fact of the player: `fee`, then more by `grow`, or the steps in `price`. A player sees the `currency`, the `fee` and how many are `left`, not the steps. The deadline stays. Guarantees and limits that a dropped option held are free again.

A table can say itself how many a player takes, with `choose`. A roll with its own `choose` comes first. An offer of such a table that has fewer options lets the player take all of them (`takes_fewer`), and one without any is `paid` and gives nothing.

A decision names the `revision` that the player has seen, and `picked` with the names of the options.

## Chests

```json
{"do":"loot_source","source":"vault","players":["ada","bo"],"shared":true,"restock_every":86400000}
```

Pass `source` and `generation` with a roll. Each player gets one result per generation, or all together one with `shared`, and the first who takes it has it. `loot_access` changes the players. `loot_restock` starts a new generation when all offers are over, or ends them with `"cancel":true`. With `restock_every` it happens by itself. The content belongs to the generation, so another name for the roll changes nothing. After `loot_cancel` with `"reopen":true` the chest is ready again. `loot_close_source` removes the chest from the world. Its name can come back later with a new generation, and with the first one again once the closed chest has been cleaned away. When more than 128 offers have to end first, the answer says `more`: call again.

## What a player sees

| View | Content |
| --- | --- |
| `loot_offers` | Every open offer and waiting reward of this player, by roll. |
| `loot_view` (`roll` or `source`) | One roll without its draws, or whether a chest is `ready` for this player, `open`, `paid` or `closed`. |
| `loot_pending` | The open rolls page by page, after a reconnect. |
| `loot_receipt` (`roll`) | What was paid. Only the recipient reads the content. |

A decision about a chest names its `generation`. To look at a roll its name is enough, and the recipient can read a settled one until it is cleaned away.

`loot_rerolled`, `loot_paid`, `loot_expired` and `loot_cancelled` are flat events that triggers and quests can count.

## What stays in the world

`{"do":"loot_openings","table":"supply_cache","owner":"ada"}` tells how often somebody has opened a table and got its results. The number outlasts the receipts. A roll with `"keep":"none"` is not counted.

A settled roll keeps its receipt and drops its draws. `keep` changes that:

* `"receipt"` is the default.
* `"all"` keeps the complete trace, for a test or a dispute.
* `"none"` leaves nothing of the roll, not even a row in the counts for ordinary entries. One small row for all these names together keeps their luck from repeating. Use it for the drops of hordes.

[Due work](HostWork.md) ends overdue offers and fills chests by itself. Without the alarm call `loot_wake` until `more` is false. `loot_expire` ends a single one, and `loot_compact` slims a receipt of an earlier release. [Cleaning up](HostWork.md#clean-up) removes finished rolls, deliveries and closed chests. Limits, misses and open offers stay. A chest remembers that a player has opened it even when the receipt is gone.

After an update a saved offer keeps its content. `loot_upgrade` moves it to a new `catalog_version`, with `option_ids` for renamed options. If an action of it does not exist any more, the offer is set aside as `quarantined` when the world opens. Upgrade it after the action is back, or cancel it.

A new name for a table, an entry or a group would lose what players have collected towards it. `loot_rename` moves the misses, limits, open offers and other tables. The plans and conditions of all other features follow a table, a group, and an entry that is renamed everywhere. Do it in the same step as the new tables:

```json
{"do":"loot_rename","kind":"entry","table":"chest","from":"crown","to":"tiara"}
```

Without `table` the entry is renamed in every table that has it. An entry with a limit shares its count with the entries of the same name elsewhere, so a rename in one table alone is refused as `limit_shared`. A name that is in use already is refused as `name_taken`. Groups, entries and offers that only have the same word stay as they are.

## Odds

```json
{"do":"loot_forecast","table":"wolf","trials":4000,"seed":47}
```

It runs the real resolver and changes nothing. `odds` holds for every entry its `chance` with a 95% interval, the mean quantity and the mean value. Fewer than ten hits are marked `rare`. `entry` asks for one of them and adds its `grades`. `gate_rate` is the share of open gates and `chance_open` the chance behind an open one. `refused` counts openings without a result, with `reasons`. Pages with `offset` continue one series.

Ask how a whole run feels with `runs` and a `sequence`:

```json
{"do":"loot_forecast","entry":"crown","runs":500,"fresh":true,"seed":3,
 "sequence":[{"table":"wolf","times":20},{"table":"chest","times":5}]}
```

`first` is the mean opening of the first crown, `first_half` and `first_most` the openings by which half and nine tenths of the runs have it, and `without` the runs that never see it. `pay` lets the rewards change the world of the run, so conditions see them. `prefer` and `pick` say which options this player takes, and `rerolls` how often they pay for new ones. `replay` shows the draws of one trial.

Without a `seed` a live roll draws from a private stream: nobody can compute it, and a preview does not show it. Pass a `seed` when a roll must be repeatable. The exact order of draws is part of the contract and described in [Draw order and streams](LootDraws.md).

## Deliveries outside the world

A roll with `provider` holds only grants for a service, such as `{"do":"loot_external","grant":"voucher","use_count":true}`.

1. `loot_dispatch` with the `provider` and the `revision` of the roll freezes the content under a `dispatch` ID of your choice.
2. `loot_outbox` lists what a `provider` has not confirmed, and with `dispatch` returns its content. Send it with the dispatch ID as the key against doubles.
3. `loot_reconcile` with `provider`, `dispatch`, the new `revision` and the `confirmation` of the service settles the roll. Only when the service knows that nothing was granted, pass `"not_applied":true` instead, and the player can claim again.

A timeout proves nothing, so the delivery stays pending. Until it is settled the roll cannot end, and its chest cannot restock. A roll whose content could never be sent in one delivery of 32,768 characters is refused as `delivery_too_large`.

## Tests

Run `UnrealExtendedSQLGameplay.Loot` in the editor. Use [scenario files](Testing.md) to test your own definitions and expected outcomes.
