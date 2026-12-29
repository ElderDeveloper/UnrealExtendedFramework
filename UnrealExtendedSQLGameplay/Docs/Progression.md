# Progression

Talent trees, crafting recipes, reputation tracks, field guides, seasons and research. Enable `progression`, it needs only `rules`.

A **tree** says what can be learned. A **track** is what one holder made of a tree: bought and granted ranks, experience, discoveries. Every change of a track names the `revision` it was decided on and answers with the next one. An old revision is refused with `quote_stale`, so two screens cannot spend the same gold.

## Buy a rank

```json
{"do":[
  {"do":"rule_fact","key":"gold","value":400},
  {"do":"progression_open","track":"atlas","nodes":{
    "cheap":{"entry":true,"price":80},
    "other":{"entry":true,"price":220},
    "target":{"from":["cheap","other"],"cap":2,"price":100,"rank_step":4}}}
]}
```

```json
{"do":"progression_quote","track":"atlas","node":"target","rank":2,"record":true}
```

The answer is the cheapest legal order of purchases: `path` cheap, target, target, `costs` 80, 100, 104 and `total` 284. `record` keeps the terms on the host for 30 seconds and returns the name of the `quote`. The player sends back this name and nothing else.

```json
{"do":"progression_buy","track":"atlas","quote":"q1"}
```

Without `record`, a trusted plan sends the answer of the quote back: `revision`, `path`, `total` and `expires`, and `costs` to check every price. If anything differs, nothing is bought and the answer is `quote_stale`. The whole answer may come back, what only describes it is ignored. The same goes for the preview of a grant or a reset and for what you read about a rank, a season, a meter or a page. One plan pays, writes every rank and runs its rewards. If one step is refused, all of it is.

## Trees

Give `nodes` to `progression_open` for a tree of one holder. For a tree that many holders share, install it once and open tracks with `"tree":"talents"`.

```json
{"do":"progression_tree","tree":"talents","version":1,"nodes":{"root":{"entry":true}}}
```

Nobody has to open the track of an installed tree. The first purchase, gift, progress or page opens an empty one with the name of the tree. A question or a view about it answers as for an empty one and writes nothing. Open it yourself only if it needs another name, a payer or terms of its own. `holder` on the tree says whose it is then: the `character` (default), the first `group` of the player by name, the `party` or the `world`. See [below](#what-several-share) for a tree that belongs to each of them.

`"remove":true` takes a tree away that no track uses, otherwise the answer is `tree_in_use`. The [Gameplay editor](Content.md) writes trees too, and also its ladders and collections become trees.

A game may send its trees on every start. The same version again answers `changed:false`, another content under the same version is refused with `definition_conflict`. A request may hold 131,072 characters. Send a larger tree with `part` and `parts`, in order. Nodes, `metrics` and `collections` of all parts add up. The last part checks the whole tree and publishes it.

`progression_check` takes the same nodes without installing them. It names the reason and the node that is wrong, lists nodes that no purchase reaches, and with `node` returns the way to one node. Mark a node `granted` if it is only given away. `progression_open` with nodes of its own accepts such nodes and lists them under `unreachable`, also one whose requirements exclude each other. `progression_tree` refuses them.

| Node field | Meaning |
| --- | --- |
| `entry`, `from`, `neighbors` | Starts a tree, or needs this many owned neighbours, one by default. |
| `cap` | Ranks, 1 to 256. |
| `requires`, `effective_requires` | `{"other":2}`: owned ranks, or ranks including temporary ones. The second counts only while buying. |
| `gates` | `[{"any":{"a":1,"b":2,"c":1},"count":2}]`: enough of several. `basis` is `owned`, `effective` or `purchased`. `keep:false` asks only while buying. |
| `excludes` | Choices that rule each other out, always in both directions. |
| `when` | A condition outside the tree, asked for the holder when a rank is bought: `{"ask":"rule_read","key":"level","at_least":{"per_rank":10}}`. `@track.actor` is whoever buys, on the track of one person always this person. What is bought stays bought, and gifts do not ask. No `chance`, because a quote and the purchase after it need the same answer. |
| `price`, `prices`, `increase`, `rank_step` | See below. `also` adds other currencies: `{"gem":1}`. |
| `category` | Which purchases raise the price of each other. |
| `gives`, `on_gain`, `on_lose`, `on_buy` | What a rank does, see below. |
| `protected`, `sustain:false`, `anchor:false` | Cannot be reset, stays without support, does not support others when granted. |
| `secret` | Hidden from views until it can be bought. |
| `was` | Former names, see [A new edition](#a-new-edition-of-a-tree). |
| `title`, `text`, `_anything` | For people and tools. Other unknown fields are refused. |

### Prices

A rank costs `price + increase × earlier paid ranks of its category + rank_step × ranks held`. `prices:[100,150,300]` sets the first part per rank. `"prices":"holder"` on a tree counts the paid ranks in all trees of the holder. `paid_before` on a track adds ranks that were paid elsewhere. For another curve register a pure C++ function with [RegisterPricePolicy](../Source/ExtendedSQLProgression/Public/ESGProgressionPolicies.h) and name it with `price_policy` and `price_policy_version`.

The currency is `currency`, `gold` by default, a Rules balance of the payer. With `"paid_with":"item"` on the tree it is an item instead, for example `"currency":"coin"`, taken from the bags of the payer. For prices that grow by a share `"price_policy":"thousandths"` with `"price_policy_version":1` reads `price`, `increase` and `rank_step` as thousandths and rounds their sum once. Every payment remembers both, so it always goes back in the money that was paid and to the one who paid, also when an edition sells for something else or the track has another payer now. With several currencies the quote returns `totals` and, in `alternatives`, every route that no other one beats in all of them. `weights:{"gem":20}` makes one gem worth 20 gold and leaves a single answer.

### Quotes

* `path` prices an order of your own, up to 256 steps. A step that does not work is named: `rank_blocked` with the step and `full`, `excluded`, `gate`, `link` or `condition`.
* `affordable` and `balance_after` compare with the balance. `affordable_only` returns `no_affordable_route` if the cheapest way is too expensive.
* `simulate` tries the purchase and returns its events as `benefits`, or `blocked` and `blocked_step`. A guest hears of its ranks and of numbers that it may read, not of hidden ones.
* `budget` limits the search to 4,096 candidates by default and 16,384 at most, a few milliseconds and up to about 30. `search_budget` means that no answer was proven, not that there is none. Routes along single links need very few: a tree of 666 nodes never took more than 100. Many `requires` in one open field are what costs.

### Payment by another service

Open the track with `"payment":"external"`. A purchase then places an order and sends it through the Rules outbox, with `track`, `of`, `payer`, `order`, `currency` and `total`. The service answers with `progression_order`: `reserved` looks at the build again and returns `capture` or `release`, `captured` hands out the ranks or returns `compensate`, `refused` ends the order. Send the `delivery` along, then a late answer from before a restored save cannot mean another order.

What a reset, a converted rank or a new edition pays back goes the same way, as a message with `refund` instead of `order`. Nobody here knows the balance, so a quote leaves out `affordable` and `balance_after`. Everything else that costs something (research, a rush, a fee above the refund) is refused with `external_payment`.

## What a rank does

```json
{"power":{"entry":true,"price":10,"cap":3,
  "gives":[{"attribute":"attack","amount":5}],
  "on_gain":[{"do":"rule_change","key":"power","amount":{"per_rank":10}}],
  "on_lose":[{"do":"rule_change","key":"power","amount":{"per_rank":-10}}]}}
```

* `gives` holds modifiers of the attributes of the track's owner, for as long as the rank counts. Temporary ranks give them too. They need the Attributes module and no counterpart. `op` and `layer` are those of `attribute_modify`. A character that comes back after a respawn gets them again. An attribute that it does not hold is reported with `rank_gives_nothing`. While the character waits for a missing attribute set, everything else goes on and the modifiers follow with the set.
* `on_gain` and `on_lose` run for every owned rank that comes or goes, for whatever reason: purchase, gift, reset, prestige, a new edition.
* `on_buy` runs for a purchase alone and has no counterpart. It runs again when somebody returns a rank and buys it once more. A reward that shall come only once belongs to a level of a metric.
* These steps act for the holder, whoever pays, gives or lets time pass. So a step without `owner` means the holder.
* A guest decides, the author acts. Steps, prices and conditions of a definition may use facts that no player can see, also when a guest buys the rank. The guest only learns what was decided.
* One plan runs at most 256 steps. A reset of a large build with steps for every rank can exceed that, `gives` never does.
* In the three lists, `@track.rank`, `@track.node`, `@track.owner` and `@track.name` stand for the case, `@track.recipient` is whoever gets it, and `{"per_rank":10,"plus":5}` counts with the rank.
* Chance in these steps is drawn once for each rank, and in each generation again. Whoever gives a rank back and buys it once more draws the same. So does a reward whose claim was refused, for example because a bag was full.
* While such steps run, nobody can change the same track. A step that tries is refused with `track_busy`.

## What several share

A tree of a group, the party or the world belongs to its holder: one wallet, one set of attributes and one bag, if the game has given them any. With these words it belongs to each member instead:

```json
{"do":"progression_tree","tree":"atlas","version":1,"holder":"party","to":"each","paid_by":"buyer",
 "nodes":{"knots":{"entry":true,"price":80,"gives":[{"attribute":"strength","amount":1}]}}}
```

* `"to":"each"`: `gives` counts for everybody in the group, `on_buy` runs once for each, and levels and sets that do not say anything else are paid to each. Whoever joins later has the ranks at once, and whoever leaves has not. `on_gain` and `on_lose` still act for the holder.
* `"paid_by":"buyer"`: whoever buys pays from the own wallet, and a reset pays each rank back to the one who has bought it. The fee is paid by whoever resets.
* As long as nobody is in the group, what is reached waits for whoever joins first. Only a purchase without a group belongs to the buyer alone.
* `group` names the group when the holder is the `world`, for example `"group":"party"`. The party is always the group with this name.
* A purchase gives everybody something or nobody. If one bag is full, it is refused.

## Gifts

```json
{"do":"progression_grant","track":"atlas","revision":1,"source":"book","node":"target","count":2,"at_cap":"convert"}
```

A source gives once. `until` makes it temporary: it counts for play, leaves the space for a purchase free and goes by itself. The name of a temporary source is free again afterwards. A permanent gift holds up what is bought behind it, like an entry.

| `at_cap` | When the node is full |
| --- | --- |
| `refuse` | Default. `rank_cap`. |
| `convert`, `convert_all` | The newest purchases are paid back at their price, as many as needed or all. |
| `wait` | The gift waits for a free rank. One that is larger than the cap is refused. |
| `substitute` | The steps in `instead` run. |

| `refund_policy` | When a conversion pays back |
| --- | --- |
| `pay` | Default. Pay now, or refuse if `wallet_cap` has no room. |
| `reserve` | Convert now, collect later with `progression_refund`. |
| `defer` | Keep the purchases and wait for room. `progression_retry_grant` tries again. A reset meanwhile ends it. |
| `record_zero` | Take note of the source and give nothing. |

`wallet_cap` is the most that a balance in the currency of the track may hold after a repayment. It counts for whoever gets the money back, also for somebody who paid before the track had its present payer.

A gift that contradicts an exclusive choice is refused with `rank_conflict`. `progression_preview_grant` tells ranks, refund and price before and after, also `after_expiry`. `progression_revoke` takes a source back. `progression_rank` reads one node, with `source` also where a gift went.

## Reset

`progression_preview_reset` takes `remove`, a list of nodes or of `{"node":"target","count":1}` for the last ranks. It returns `net` after `reset_fee` per rank, whether the wallet can pay and hold it, and in `blocked` why a step of `on_lose` would refuse it. `progression_reset` repeats the list and the `net`. If several currencies or payers are involved, `nets` has all sums, such as `{"gold":80,"gem@guild":2}`, and is repeated as well.

Only ranks that lose their support by this reset matter. By default they refuse it, and the refusal names them. `"stranded":"cascade"` removes them too, `keep` leaves them. A tree with `"when_stranded":"suspend"` lets such ranks rest: they stay owned and give nothing until they are connected again.

## Experience

```json
{"do":"progression_open","track":"hero","nodes":{},"metrics":{
  "xp":{"levels":[{"at":100,"actions":[{"do":"rule_change","key":"points","amount":1}]},{"at":250}],
        "repeat":{"every":200,"actions":[{"do":"rule_change","key":"points","amount":1}]}}}}
```

```json
{"do":"progression_add","track":"hero","revision":0,"metric":"xp","amount":120,"occurrence":"fight_7"}
```

The answer has `current`, `peak`, `total`, `level`, and `next_at` with `into` and `needed` for a bar. Every threshold that is crossed waits as a claim with its reward as it was then. `progression_claim` with `metric` and `at` runs it once.

* `basis` compares thresholds with the `peak`, `current` or `total`. `start`, `cap` and `overflow` (`refuse` or `clamp`) bound it. A `spendable` metric can be paid out with `progression_spend`. In a season only the present window can pay, name its `season` to be sure.
* Name each event with an `occurrence`. The last 1,024 of a metric are remembered, more or less, spread by their name. A producer that numbers its events sends `cursor` and `through` instead, and one number is remembered. A metric knows 64 producers. A new one takes the place of the one that has been silent longest.
* A level has an optional `id`. An edition can move it to another threshold then, and whoever has had it does not get it again.
* A level with `"to":"each"` gives every member of the group an own claim. The list is taken at the moment of crossing, and whoever is on it keeps the reward, also after leaving. In rewards `@track.recipient` stands for who collects and `@track.at` for the threshold. Such steps act for the recipient, the ones of a common reward for the holder.
* With `"auto":true` on a metric nobody has to collect. The [alarm](HostWork.md) pays what is due at once, the lowest threshold first and each on its own. One that is refused, for example by a full bag, is tried again after 2, 4, 8 seconds and so on. `claim_waits` tells the first refusal with its `reason`. It can be claimed at any time in between, and after twelve tries it waits for that.
* `repeat` makes one claim per lap. More than 64 laps at once, for example when an old save gets an endless ladder, are one claim with a `count`. It pays as many laps as fit into a plan. Claim it again while the answer has `left`.

### Seasons

`"season":{"id":"spring","ends_at":100,"late":"next"}` at opening gives the track one window at a time. Each event then carries `season`, `sequence` from 1 without a gap, and `occurred_at`. After the end, `progression_rollover` with the last sequence as `through` closes the window and starts the `next` one with fresh meters. Rewards of the old one can still be collected. Late events are refused, or count in the present window with `late:"next"`: those of the window that has just closed, and none that it has counted already. `progression_season` reads any window.

### Prestige

`progression_prestige` begins a new `generation`. `carry` lists nodes and `carry_metrics` metrics that stay. All other ranks go without a refund, so confirm their price with `retire_paid`. Experience that is not carried starts again, open claims keep waiting. A carried rank that loses its support refuses the change, unless the tree lets such ranks rest. Running research, open orders and waiting gifts must be settled first.

## Research

`progression_research` takes `source`, `node`, `cost` and `duration`. The node must be open for a purchase, or say `free`. When it is due, `progression_complete` gives the rank under the name of the source, with `at_cap` if the node was filled meanwhile. With `auto` it happens by itself, otherwise `research_ready` tells the host. `progression_pause`, `progression_resume` and `progression_rush` move the date. `progression_cancel` pays back, or nothing with `"cancel":"forfeit"`. Finished research can be cancelled only if its rank cannot be delivered any more.

## Collections

```json
{"do":"progression_open","track":"guide","nodes":{},"collections":{
  "birds":{"entries":["crow","heron","owl"],"seed":["crow"],
    "thresholds":[{"at":3,"actions":[{"do":"rule_change","key":"badges","amount":1}]}],
    "sets":{"night":{"entries":["owl","crow"],"actions":[{"do":"rule_change","key":"lamps","amount":1}]}}}}}
```

`progression_discover` adds an `entry` with an optional `variant`. `unit` counts `entries`, `sightings` or `variants`. `seed` is known from the start and rewards nothing. With `entries` the list is closed. A tree that declares collections knows only these, so a misspelled name is found. Without any, every name is a guide of its own. Claim with `collection` and `at` or `set`. `progression_knowledge` answers whether something is `known`. `auto` pays sets and thresholds by themselves, as on a metric. `when` holds a condition for single entries, `{"red_moon":{"ask":"rule_hour","at_least":22}}`. As long as it does not hold, a sighting leaves the entry unknown and answers `"known":false`, and the same event can find it later.

## A new edition of a tree

Publish a higher version of a shared tree with `progression_tree`. Open tracks move when the world opens again, or at once with `progression_migrate`. A world may skip versions. So keep all former names in the list: `was` on a node, or `renames`, and `removed` for what is gone.

```json
{"do":"progression_tree","tree":"talents","version":2,"removed":{"mud":"refund"},
 "nodes":{"root":{"entry":true},"might":{"from":["root"],"price":12,"was":["power","strength"]}}}
```

For the tree of a single track send the new `nodes` with `progression_migrate`. Such a track joins a shared tree with `"tree":"talents"` instead, which is the way for saves of earlier releases, where every track had its own copy.

```json
{"do":"progression_migrate","track":"craft","revision":2,"catalog_version":2,
 "renames":{"clay":"ore"},"removed":{"kiln":"refund"},
 "nodes":{"ore":{"entry":true,"price":2},"pot":{"from":["ore"],"price":40}}}
```

* Ranks of a removed node are lost like any others: `on_lose` of the old edition runs, `rank_changed` reports them.
* Renamed nodes keep ranks, gifts, research and prices paid. Two nodes cannot become one. Pages of a guide get new names with `entries:{"fish":{"old":"new"}}`, and two of them can.
* A former name still works in every call and condition for this track, unless a new node has it now. So plans that other features have saved go on. Triggers that wait for an event about a talent or a page follow the new name, unless another tree or guide uses the old one too.
* Terms that you do not send with `progression_migrate` stay as they were.
* A node that somebody uses can only leave with `removed`: `refund` or `forfeit`. Unused nodes just leave. `"removed":{"*":"refund"}` says it for every node that is not there any more.
* `"over_cap":"refund"` pays back ranks above a smaller cap, `"stranded":"refund"` or `keep` decides about lost support. Without them the change is refused and names the node. Both can stand in the tree itself. Then its editions fit without a word in the request.
* What a full wallet cannot take waits as a refund with the name `edition_2`. The event is `refund_deferred`, the view lists it and `progression_refund` pays it.
* New thresholds below what the holder has reached become claims.
* A shared tree that does not fit a holder leaves that holder on the old edition. `rule_open` reports it.

`progression_reprice` changes the price of one node. Past payments keep their price, and the game can go on sending the tree with the price that its author wrote. `progression_rename` gives the tracks of one name another one, for all holders, and saved plans of every feature follow. With `"tree":true` it is the tree that gets the name, and the tracks that were opened by its name go along. A currency that gets a new name with [`rule_rename`](HostWork.md) is followed in trees, payments and refunds.

## Who holds, pays and sees

`of` names the holder, otherwise it is the issuer. The holder may be a character, a guild or a shop. One holder has one track of a name. The `player` behind it and the members of `group` act for it. A guild that exists when its track is opened needs no `group`. A group that somebody founds later under the name of a holder has no rights. `spenders` limits spending to roles of the group. `payer` is whose balance is used. `progression_assign` changes these. A guest can never open, change or give anything beyond what the plan of the host allows.

`revision` is the track as the decision saw it. A guest always sends it. Steps of an author and plans of the host may leave it out and act on the track as it is. `"host":true` in a question about a rank, a meter or a page lets a rule of the host look at the track of somebody else.

`progression_close` ends a track and frees its rows. Open claims must be collected or given up with `forfeit`. If the service captures an order after that, the answer is `compensate`.

## Views

| Question | Content |
| --- | --- |
| `progression_view` (`track`, `of`, `nodes`) | For the holder and its members: every node with `rank`, `cap`, `price`, `state` `open`, `locked` or `full` and `why`, meters with their claims, research, refunds. For others with `"visible":"all"` on the track: the ranks alone. |
| `progression_guide_view` (`track`, `of`, `collection`) | The own field guide with sightings, variants and claims. |

`why` is `excluded`, `gate`, `link` or `condition`. Secret nodes and rewards are left out without a word. An open view is looked at again after commits, so ask for the `nodes` on the screen when a tree has hundreds of them. Name the view in the intent to buy, see [Guest views](GuestViews.md).

## Travel to another world

A tree with `"travels":true` belongs to the character. When the project uses [declared travel](Transfer.md#declare-what-travels), its tracks go along: ranks, gifts, research, claims, experience, discoveries and refunds. Declare the currency with `travels` as well, it is a fact like any other.

* At home the track waits. Every change is refused with `track_away`, and its deadlines stand still: if the journey is called off, they are later by that time. Abroad they go on.
* Abroad the ranks give their attributes. Steps of `on_gain` do not run again. What they changed comes along only if it travels itself.
* A world that does not know the tree, or an older edition of it, leaves the track in the luggage. Home refuses a return in an edition that it does not have yet, `newer_edition`, so install the update first.
* A temporary rank from the visited world stays there. One that came along goes on with the time that is left.
* Experience that belongs to a season counts at home for the window in which the character left.
* Payments keep their currency and payer. What the visited world cannot pay back waits for the way home.
* The export removes the visitor's copy. An open payment must be settled before, `pending_order`.
* A track with a `currency` of its own, or with payment by another service, stays at home. Abroad the fee and the wallet limit of the tree apply.
* No steps travel. An open claim pays what the visited world says about this threshold, and one that is unknown there waits for the way home. Refunds count only in the currencies of the tree. So a changed save can make a character stronger, but it cannot run anything in the world of somebody else.

Without declared travel, `progression_export` returns what a holder owns and `progression_import` installs it once per `transfer`: into an empty track, or with `replace` instead of what is there. Rewards never run again, `quiet` leaves out `on_gain` and `on_lose` too. A save that knows only sums sends `{"ranks":{"a":{"bought":[{"n":2,"paid":204}]}},"meters":{"xp":{"current":40}}}`. Such a group of ranks can only be reset as a whole, and thresholds below the experience count as paid.

## Saves and time

* Temporary gifts and research are settled by the alarm that every feature shares, see [Scheduling](Scheduling.md).
* Nothing grows with the age of a world. Settled purchases, gifts and jobs leave, the last 8 resets and conversions stay readable. `rule_prune` removes the names of ended gifts and closed seasons without claims. After that such a name counts as new.
* Worlds of the first layout are converted when they open. A track of that time can still fill guides that its tree does not declare. A small track needs about five rows of the 8,192 of a scope.

## Decisions for your project

* Does a reset return everything? `reset_fee`, `protected` and `sustain` decide.
* May a gift be converted, and where does its refund go when the wallet is full?
* Do ranks without support stay, rest or go?
* What does a prestige carry? What is not listed starts again.
* How long do you keep the names of ended gifts? Prune later than any source could send its gift again.
* Which trees belong to the character and travel, and which to the world?

## Tests

Run `UnrealExtendedSQLGameplay.Progression` and `UnrealExtendedSQLGameplay.Played.progression`. The first compares the route search with every possible order of purchases, takes a character to another world and back, plays a world of the first layout and an old world with thousands of events. The second plays the scenario files in `Tests/Scenarios/progression`, each of them an example of one rule above. With `-ESGProgressionFixture=<file>` the test `ImportedRoutes` compares all routes of your own tree with an independent list: `nodes`, a granted node in `grant` and `cases`, each with a paid `offset`, a `total` and `answers` with `cost` and `path`.
