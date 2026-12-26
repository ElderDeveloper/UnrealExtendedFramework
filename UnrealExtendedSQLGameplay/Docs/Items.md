# Items and containers

Enable `items`. The host resolves container access, owner, current reach and the allowed action. A raw Rules plan is privileged. Send a checked plan through `ESG::Submit` or Run Gameplay Plan. Use preview for the complete list and reuse the observed scope revision when committing.

## Publication and saved inventories

Publish the checked [Items manifest](../Features/items.json) with its Rules dependency. Open a managed world through the full `ESG::Releases()` history. The storage upgrade splits older module documents into versioned records and keeps the original database intact. Verify the loaded operations against the compiled catalog with `ESG::CheckCatalog`. Content changes use a separate host-only command after storage migration and before player admission.

```json
{"do":"item_migrate","revision":0,"updates":[
  {"item":"ore","max_stack":3},
  {"item":"ingot","retired":true}
]}
```

Use the inventory catalog's current revision, initially zero. One release contains at most 256 distinct existing definitions. The command accepts a new stack cap, a retirement flag or both. An empty list validates and advances the release. A successfully committed migration returns the new revision and counts of definitions and oversized stacks. Keep the same request ID and input for recovery. A fresh request with the old revision fails with `stale_catalog`. A malformed patch, unresolved definition, invalid tree, stale hold, broken pin, missing attachment metadata, overlapping lot slices or inconsistent cost rolls back the release.

The [migration checks](../Source/ExtendedSQLItems/Private/ESGItemMigration.inl) also cover escrowed costs, active jobs, conversion chains, use providers and equipment grants. The same transaction rechecks placement, ownership limits and nested weight, reconciles attachments and equipment, and advances affected stack revisions and the inventory view. Keep the world closed to play after a failed release. Recheck due expiries and jobs with the host's world clock before opening access. Stored links refer to payload metadata. The attachment store independently checks bytes and digests on transfer.

* A lower cap leaves the existing quantity, identity, cost lots, holds and pins intact. An oversized stack can shrink or move as a unit into a legal destination. It cannot absorb another unit. The bag's own stack limit still applies. Inspection reports `oversized:true` until the quantity meets the current cap.
* Retirement keeps physical data and references. It blocks new ordinary grants and production of new claims. Existing paid jobs can complete and deliver their agreed outputs. Expiry conversions and refunds keep their existing entitlement. Supply `retired:false` in a later release to resume grants.
* This command does not rewrite arbitrary external references, change an item ID or convert custom trait data. Run the project's trait migrations with the appropriate versioned providers. Keep the stored definitions available while any job, payload, reference or owned copy depends on them.

[CatalogReleaseSQL, CommandBudgetSQL and ArchiveCasesSQL](../Source/ExtendedSQLItems/Private/ESGItemReleaseTests.cpp) cover a populated original-format world, guarded catalog changes, restart, rollback with one statement too few, host clock and revision fences, and the seven historical failure examples with corrected expectations. The budget test measures the expanded command count for a combined payment and transfer, including its receipt. The [lot interval cases](../Source/ExtendedSQLItems/Private/ESGItemAllocationTests.cpp) cover indivisible cost remainders.

[ModelHistories](../Source/ExtendedSQLItems/Private/ESGItemHistoryTests.cpp) runs 160 deterministic sequences of 200 operations against an independent two-container model. It compares quantities, lots' aggregate cost, weight, identities, revisions, locks, holds, acceptance, refusal codes and event names. It reloads JSON state every 25 operations. This workload uses the current command contracts. SQL durability and larger grids are exercised separately.

### Replaying the historical SQL

In the plugin directory, run the [archive converter](../Tools/convert_item_archive.py) with Python 3.13, SQLite 3.49.1 and assertions enabled. Select the planning HTML, then supply a new file in an existing private scratch directory. The converter checks the embedded source fingerprint before importing it. It runs all 160 original seeds at 200 steps each, including the Python model assertions and refusal rollback checks.

```powershell
python -B Tools/convert_item_archive.py $PlanHtml "$Scratch/Edition4.bin"
```

In the prepared test host, pass `-ESGItemArchive=<absolute path to Edition4.bin>` and run `UnrealExtendedSQLGameplay.Items.Edition4Replay`. Without the argument the historical test skips. Require an `ESGItemArchive` result line before counting this qualification. The [native replay](../Tests/ESGItemArchiveTests.cpp) admits only the pinned 97,239,568-byte stream. It executes 782,529 statements, verifies changed row counts and compares 1,095,483 query rows, including stack data, ownership, pins, grants and events. The 32,739 savepoints include setup and maintenance. There are 17,283 refusal rollbacks and 629 connection replacements, each preserving the catalog and world in memory. Delete the fixture with the disposable host.

This reconstructs the histories from the archived generator. There was no original binary recording to compare. The compatibility test executes the historical SQL on UE's SQLiteCore with the original clock inputs. It neither loads those SQL definitions into the live plugin nor requires newer inventory semantics to reproduce old bugs. Check the current runtime separately with `ModelHistories`, `CatalogReleaseSQL`, `CommandBudgetSQL` and `ArchiveCasesSQL`.

## Blueprint and C++ entry points

Use [`UESGItemPlans`](../Source/ExtendedSQLItems/Public/ESGItemPlans.h) to build trusted steps on the host. Pass a single step or an **Item Batch** to **Run Gameplay Plan** (`ESG::Submit` in C++). Empty text indicates a local input error. The writer checks ownership, placement, quantities, generations and policy against current state. Inventory settlement runs automatically.

| Host task | Nodes |
|---|---|
| Grant, consume, inspect or edit | Give Items, Use Stack, Inspect Stack, Change Stack, Lock Stack |
| Transfer or sort | Check Item Moves, Move Stacks, Preview Transfer, Preview Tidy, Planned Transfer, Tidy Container |
| Price and reserve | Quote Items, Apply Item Quote, Take Items, Reserve Stacks, Release Stacks |
| Manage storage and references | Add Container, Resize Container, Remove Container, Pin Stack, Expire Stack |
| Ask questions | Count Items, Item Room, Item Tagged, Item Weight, Item Gives |
| Compose and read | Item Operation, Item Batch, With Item Access, Read Item Reply |

**Item Operation** accepts a registered Items verb and a host-authored argument object for advanced fields. **With Item Access** attaches the host's fresh reach decision and current shared-root lease generations. It rejects a mismatch with an earlier preview. Never use a guest's plan, access map or reach decision.

* Use **Check Item Moves** for a zero-based invalid or duplicate input line. A whole-batch error has line `-1`. This only checks structure. **Move Stacks** takes an array of `FESGItemMove`. Supply the observed stack revision. Zero count means all units. Leave Slot at `-1` for automatic placement or when using Slot Name.
* For a gesture, run **Preview Transfer** or **Preview Tidy** with Preview enabled. **Read Item Reply** returns the receiving stacks, counts, occupied cells and weight changes. Feed the accepted host receipt into **Planned Transfer**, recheck access, then submit with a fresh ID. Keep the receipt's scope revision separate from an inspected stack's revision and the inventory view revision.
* For payment, build a price from `FESGItemNeed` rows. Pass the successful **Quote Items** receipt and **Take Items** or **Reserve Stacks** step to **Apply Item Quote** to require exactly those copies. A different selection returns `stale_selection`. Read the successful hold's generation for **Release Stacks**.
* **Read Item Reply** extracts common fields from an accepted host receipt. Missing fields keep default values. A guest receipt has no private output. Inspect the public receipt's reason and optional failed step for a denial. The host controls disclosure of an action index. A denial does not identify a private inventory line.

### Controller buttons

Attach [`UESGItemRequests`](../Source/ExtendedSQLItems/Public/ESGItemRequests.h) alongside `UESGIntentComponent` on the owning player controller. Bind the player on the server after authentication. Implement the host's **Build Gameplay Plan** or `NativePolicy` to match the offered verb, target, selection, version and rights before returning a trusted step. The local component adds no RPC and sends only the existing `FESGIntent` envelope.

1. Bind **On Item Request Changed** (`OnNativeChanged` in C++) before sending. A local reply can arrive during dispatch. Use a stable flat button ID across mouse, keyboard and controller input.
2. Enable the normal action while the channel is bound and **Can Send Item Request** is true. Send the offered intent with a fresh GUID through **Send Item Request**. A false return means no new send. Query **Item Request State** to restore a rebuilt widget.
3. **Pending** blocks another send on this button, including a click with a different GUID. Another button cannot use this outstanding GUID. **Ready** with a terminal receipt releases the button. **Retry** keeps the normal button disabled. Use **Retry Item Request** to resend the original intent unchanged.
4. A binding change or loss of the channel clears outstanding entries with `outcome_unknown`. Refresh authorized state before issuing another operation. A lost answer can represent a committed transaction. For recovery under the same authenticated scope and identity, retain the original GUID and full offered intent outside the widget.

[BlueprintPlansSQL and ControllerButtonsSQL](../Source/ExtendedSQLItems/Private/ESGItemPlansTests.cpp) exercise reflected nodes, durable receipts, stale plans and quotes, managed controller dispatch, duplicate input, replay, denial, rebinding and retry.

## A transfer

This request leaves three units in the bag and moves two to the chest.

```json
{"do":[
  {"do":"item_define","item":"ore","max_stack":10,"weight":1},
  {"do":"item_container_add","owner":"alice","container":"bag","slots":8,"columns":4},
  {"do":"item_container_add","owner":"alice","container":"chest","slots":1},
  {"do":"item_give","item":"ore","to":"bag","count":5,"stack":"lot","cost":17},
  {"do":"item_move","moves":[{"stack":"lot","from":"bag","revision":1,"to":"chest","count":2}]},
  {"do":"item_count","from":"bag","item":"ore"}
]}
```

* `item_define` installs a definition once. A definition can include `tags`, `width`, `height`, `rotate`, `max_stack`, `most_owned`, `weight` and `bind`. Define a conversion product first. `lasts` uses world milliseconds. `item_expire` consumes one due `stack` and replaces its full quantity with `turns_into` where configured, advancing from its original deadline. Run the action again after a hold or space problem clears.
* `item_container_add` creates a root with `owner` or an interior with `parent` set to a single stack ID. `item_container_set` resizes or reconfigures it. `item_container_remove` requires an empty container. Options include `binds`, `role`, `joins`, `max_weight`, `stack_limit`, `accepts` and `slot_names`. Named slots are ordered objects with `name` and optional `accepts` tag lists. The item's `also_fills` list claims secondary slots. A zero-based slot can specify `turn:true`. Each layout checks eight nested containers, all ancestor weights, ownership and bindings. Omitted slot capacity allows 4,096 anchors. Ordinary unit footprints fill free anchors in one pass. Named slots and larger footprints try up to 8,192 anchors and turns across 128 moving stacks per container. `search_limit` leaves the original layout intact.
* `item_give` requires `to` and `item`. Optional `stack` names a new survivor. `count` defaults to one. `cost` is a nonnegative integer for the entire lot, up to a billion units. Omitted cost stays unknown. Merging compares variant, quality, canonical `state`, binding, deadline, provenance and cost shape. The receiver survives. Each lot keeps its original denominator and subrange, so successive integer splits conserve the entire cost.
* `item_move` handles one move or a `moves` array, up to 128 lines. All origins vacate before destination placement. Omitting count moves the whole stack. Omit slot for automatic placement or specify both destinations for a swap. `item_tidy` compacts one `container` around fixed copies. `item_change` takes `stack` and `revision` plus `quality` or `locked`. `item_pin` takes `owner`, `pin` and optionally `stack`. Omit the stack to clear a pin.
* `item_take` consumes `item` or `stack` from `from`. A single requirement scans up to 4,096 available stacks. Use `price` for multiple lines such as `[{"item":"red"},{"any":["red","blue"]}]`. An integral flow solver can reassign an earlier flexible requirement. The multi-line search allows 64 lines and 512 combined source, demand and terminal nodes. `item_use` consumes the selected stack quantity and executes the definition's `use` action list. Supply one explicit stack and the host-approved count.
* `item_count` returns `count`, `available`, `reserved` and `weight` under `from` or `roots`. Weight covers every physical copy in the queried containers, regardless of the selector. `item_weight` and `item_tagged` provide scalar questions. `item_room` takes `to` and `item` and returns a physical upper bound for ordinary unit footprints. `needs_plan` means use a transfer preview. `item_gives` counts active grants by owner, stack or grant.

## Named equipment and persistent grants

Use `slot_name` on a give, a move line or an equipment gesture. The host resolves the name against the current destination. Supply one of `slot` and `slot_name`, or omit both for automatic placement. Rotation applies to grids. Each named slot must accept the item by tag. An item such as a bow with `"also_fills":["off_hand"]` must anchor elsewhere and claim the free off hand in the same layout. A swap can vacate that slot in the same batch.

This host plan equips two rings. The right ring can move to a bag without affecting the left ring's grant.

```json
{"do":[
  {"do":"attribute_add","owner":"alice","attributes":{"speed":{"amount":100}}},
  {"do":"effect_define","effect":"light","lifetime":"endless",
   "stacking":{"numbers":"each","max":2},
   "while_active":[{"attribute":"speed","amount":10}]},
  {"do":"item_define","item":"ring","tags":["band"],
   "gives":[{"effect":"light","as":"bonus","in":["equipment"]}]},
  {"do":"item_container_add","owner":"alice","container":"gear","role":"equipment",
   "slot_names":[{"name":"left","accepts":["band"]},{"name":"right","accepts":["band"]}]},
  {"do":"item_give","item":"ring","to":"gear","stack":"silver","slot_name":"right"},
  {"do":"item_give","item":"ring","to":"gear","stack":"copper","slot_name":"left"},
  {"do":"item_gives","owner":"alice"}
]}
```

The host receives `count` and a sorted `grants` array. Each row gives the owner, source stack ID, grant name, effect, level, copies and any resolved inputs. Filter by `owner`, `effect`, `stack` or `grant`. Resolved guest or viewer questions return only the issuer's count. The grant name defaults to the effect ID. Give each entry a distinct `as` to apply the same effect twice from one item.

Publish [Effects](Effects.md) before their referring items in the same scope. An item grant needs an endless program that retains one member per source. Omit `stacking`, choose `by:"none"` or `by:"source"`, or set `numbers:"each"` for a group. An empty stacking object groups by target and cannot retain each grant independently. A full group containing equipment refuses an additional application with `stack_full`. During a swap, departing grants leave first. The transaction rolls back if the replacement cannot enter.

Run `python Tools/gameplay.py audit PROFILE PLANS.json` on the checked profile and host plan document. Put the example under `plan` in a row with `id`, `scope` and `runs_on:"server"`. The [grant audit](../Tools/itemgrants.py) checks the enabled provider, preceding `effect_define` or `effect_compile` entry, grant names, later incompatible replacements and named slot references. A preview with `effect_check` leaves the catalog unchanged. For destinations supplied only by the current save, the writer resolves the layout. It rechecks the active catalog and pinned programs during inventory settlement, including reconciliation after a load.

[NamedEquipmentSQL and GrantPolicySQL](../Source/ExtendedSQLItems/Private/ESGItemGrantRecoveryTests.cpp) cover secondary slots, tag rejection, publication failures, repeated reopen, distinct ring grants, full-group swaps, legacy mismatches and guest privacy. [The Python tests](../Tools/test_itemgrants.py) also exercise the profile audit directly.

## Plan a gesture

Send `item_plan_move` to the host. Set `FESGRequest::bPreview` for a transient preview. The evaluator uses an isolated inventory, event list and attachment statements. It checks placement, grants and ancestor weights through the same code as a transfer. A refusal reports the first blocking reason. Success reserves nothing.

```json
{"do":"item_plan_move","gesture":"split","from":"bag","stack":"lot","revision":1,"count":2}
```

The result contains a complete `plan` with `do:"item_move"`. Its lines pin the source container, ID, quantity, birth, custody, revision and any ground generation. The plan binds the issuer and every involved root's view revision. `transfers` describes each contribution with the surviving ID, quantity moved, final stack total, cell list, anchor and orientation where applicable. `weights` gives signed changes for each affected container and ancestor. Up to 128 move lines and 256 preview fragments are supported. A larger trace fails with `preview_limit`.

For a single stack, provide `from`, `stack` and its latest `revision`. The default destination is the source container. Optional `birth` and `custody` reject reused identities before planning. Supply `observed` when planning from a page that may have gone stale.

| Gesture | Arguments and result |
| --- | --- |
| `drag` or `equip` | Give `to` and a zero-based `slot` or an authored `slot_name`. Use `turn:true` for a rotated placement. Equipping here moves into a physical slot. Use `item_pin` for a reference. |
| `swap` | Identify `other` and `other_revision` in the destination. Both whole copies vacate before placement. Each keeps its current orientation unless `turn` or `other_turn` overrides it. |
| `split` | Give a positive `count` smaller than the stack. A new fragment takes a specified or free place. The original ID stays on the remainder. |
| `quick` | Give a different `to`. Fill compatible unlocked receivers before placing any remainder. A locked source refuses a quick transfer. |
| `free` | Find the first available footprint. Like a split, this sets `separate:true` to avoid automatically merging the piece. |
| `sort` | Give only `container` and optional `sort` of `stack`, `title`, `value` or `quality`. Keep fixed pieces in place. The same ordering code serves `item_tidy`. |
| `drop` or `pickup` | Move a whole stack between world storage and an inventory. A pickup requires the observed `spawn`. The host checks reach for both gestures. |

Store the plan on the host. A guest may select a gesture and identify stacks. Never execute a guest-authored plan or accept its reach assertion. When committing, recheck permission and reach, then set `verified:true` on the stored plan if required. A preview omits that flag intentionally. Submit the plan with a fresh request ID. `moved_on` requires a fresh preview. A missing response requires replay of the original request. `item_move` returns `view_revision` after settlement.

[Gesture tests](../Source/ExtendedSQLItems/Private/ESGItemGestureTests.cpp) cover malformed gestures, stale identity, partial split and recombination, a competing swap and quick transfer, rotated grid placement, secondary slots, ground generations and replay across reopen.

## Belonging, pins and alarms

* Set `stays` on a definition to `free` (default), `owner` to bind it on arrival outside world storage, or `container` to keep it in the original root. Moving a bag checks the binding and root of its contents. A `slotless:true` copy still counts toward weight and ownership limits. It occupies no cells.
* Limit eligible pin names with `"pins":["main_hand","off_hand"]` on an item definition. An `item_pin` request carries the pin name, an optional expected stack revision and a `mode` of `hotbar` or `equipment`. A reference leaves the stack in its bag. Same-owner merges follow the surviving copy. Losing the stack or transferring its ownership clears the old owner's reference. `item_pin_read` returns that issuer's reference or `value:false`.
* Grants can reference roles and pin modes. A gem with `"gives":[{"as":"glow","effect":"power","in":["equipment"],"inherit":true}]` activates while its containing sword is equipped. Losing the pin withdraws that source. The socket and its contents survive a successful in-place upgrade.
* `item_count` also returns the earliest matching `next_expiry` and the earliest actionable `next_unheld_expiry`, when present. Schedule the latter in world time. Pass its stack, birth, custody, expires and any spawn generation to `item_expire`. A moved, replaced or retimed copy fails the check. Refresh alarms on inventory changes, release and reopen, including when the previous alarm was blocked. A host owns wakeups.

### Grant inputs and repair

After loading a save that may have lost part of its equipment index, run `{"do":"item_reconcile_grants"}` on the host before accepting player moves. Effects withdraws modifiers with missing application handles, then Items rebuilds its index from the surviving grants. The repair restores a missing contribution without restarting a surviving effect. A mismatched definition under the same grant key fails with `grant_conflict` and requires an explicit content migration. Use [the recovery tests](../Source/ExtendedSQLItems/Private/ESGItemGrantRecoveryTests.cpp) to compare a repaired save with an uninterrupted one.

A grant can map the copy's current quality to its level, the stack count to copies and numeric state members to named inputs.

```json
{"as":"drive","in":["equipment"],"effect":"rune_boost",
 "level_from":"quality","copies_from":"count","inputs_from":{"bonus":"bonus"}}
```

Use `per_copy:true` on a contribution that scales with the quantity. Missing mapped inputs reject the inventory plan. An inventory change amends the original handle with the new inputs and retains its clock and start snapshots. Use live inputs for amounts that should change with the item. Only Items can amend an active equipment grant. Run the host command `item_reconcile_grants` at a loading barrier to rebuild the grant index from live handles, restore missing applications and reversible contributions, and withdraw orphaned handles. A duplicate grant or a mismatched effect identity requires reconciliation by the host. The repair runs as one inventory settlement and respects the Rules action budget.

## Shared storage

Set `shared:true` on a root container. After checking physical reach and authorization the host submits `{"do":"item_open","container":"chest","verified":true,"ttl":5000}`. Use the returned generation on each newly authorized action, for example `{"do":"item_take","from":"chest","access":{"chest":1},"verified":true,"item":"ore"}`. Put the proof on the action holding a list of moves. The host must derive it again at commit. Never pass through client-supplied proof. A lease belongs to one issuer, covers attached interiors, expires at the exclusive deadline and is replaced on reopen. Use `item_close` with container and generation to revoke it immediately. Keep administration and aging on host-only routes.

Open with `read_only:true` for viewing. `item_watch` takes the container and the current proof. It returns at most 64 rows, sorted by stack ID. Rows expose placement, count, grade and availability and exclude custom state, lots, costs and hold identities. Follow `next` as the next zero-based `offset` with the same `revision`. Restart on `stale_page`. Write requests can include an `observed` map from each involved root to that revision. The revision covers all item views in the scope, so an unrelated inventory change can also invalidate a page. Use the host-only `item_revoke` with container, viewer and generation for immediate targeted removal. Recheck disclosure before sending any cached result, including a receipt replay.

### Deliver pages safely

Create one [`ESG::Items::FChestView`](../Source/ExtendedSQLItems/Public/ESGItemChestView.h) per authorized viewer and container. Call `Bind` with the Rules scope, issuer, shared root, container, lease generation, exclusive end time and a current reach and permission callback. Use weak actor captures. The callback runs at binding, request, host resolution, disclosure and row lookup.

1. Call `Next(Now, Limit, Request)` and retain the returned ticket. An invalid ticket means there is no page to request. Submit the prepared preview with `ESG::Submit`.
2. Pass the ticket, current host time and answer to `Receive`. A late ticket is ignored. Read a row with `Find(Now, Stack)` and finish paging when `IsComplete()` is true.
3. Call `Invalidate(NewRevision)` on a newer committed inventory change. This clears older pages and outstanding requests. Call `Close()` immediately on revoke, leave, identity change or disconnect. Rebind after obtaining a fresh grant.

The host forwards invalidations and revocations to the affected view even when no stack changed. The [late page case](../Source/ExtendedSQLItems/Private/ESGItemPageTests.cpp) delays an actual SQL response across a transfer, replays the transfer after reopening, revokes without a stack change, rejects old tickets and checks a reach failure and exclusive expiry. The test controls delivery order locally. The project supplies the physical reach check, connection binding and remote delivery.

## Price allocation and consent

Choose one source with `from` or up to 32 ordered `roots` under a common owner. The resolver visits a stack once even if its container and its parent appear several times. Use `item_quote` to ask which copies would pay a price.

```json
{"do":"item_quote","roots":["bag","pouch","bag"],"price":[
  {"any":["red","blue"],"variant":"sweet","traits":{"seal":1}},
  {"stack":"red_a","item":"red","owner":"alice","bound":"alice","quality":4}
]}
```

* A line requires `stack`, `item`, `tag` or `any`. Filters combine. Specify `owner`, direct `container`, `bound`, `unbound`, `quality`, `variant`, `provenance`, `cost_shape`, `birth`, `revision` or `custody` as needed. `state` matches the whole canonical object. `traits` compares only the named top-level state members, with exact typed values. The same selectors apply to counts, quotes, prices, exact reservations and paid attempt targets.
* Held, locked, expired and container-bearing copies cannot pay. Among eligible copies the flow prefers exact stack demands, earliest expiry, root order, slot and stack ID. Other demands can be reassigned if a later choice needs the same copy.
* The result's `selection` records each selected stack, quantity, birth, item, container, revision, custody and any world spawn. Preview `item_take` returns the same selection. Submit the original price and the returned `selection` to `item_take` or `item_hold` to require the identical allocation. A changed selection refuses with `stale_selection`. An impossible price returns `missing`. The host supplies the price and enforces which actions are allowed.
* A hold or production job accepts `price` instead of `stacks`, using the same allocator. A partial hold needs an additional slot. Release advances revisions, so obtain fresh consent before paying.

The private `item_inspect` question returns the stack's identity, revision, owner, lot accounting, availability, placement and occupied `cells`. Filter these fields before sending a player view.

## World placement

Mark a root container with `world:true` at creation. Keep its ordinary owner, role, access and layout rules. The host must verify reach and eligibility before setting `verified:true` on access. Use a whole-stack move in both directions.

```json
{"do":"item_move","stack":"rig","from":"bag","to":"field","verified":true}
```

The placed stack receives a fresh `spawn`. Supply that generation on pickup. In a batch put the generation on each move line and the access proof on the outer command.

```json
{"do":"item_move","stack":"rig","from":"field","spawn":1,"to":"bag","slot":2,"turn":true,"verified":true}
```

World transitions preserve the ID and all nested contents. They cannot split or merge into a receiver. A blocked pickup rolls back. An old generation cannot collect a later placement of the same stack. Use `item_inspect` after a batch to read each spawn. Project actors, distance checks and visibility remain host responsibilities.

## Stack, price and restock identity

A definition can opt into versioned commercial comparisons. The field lists name mandatory members of each instance's `state`.

```json
{"do":"item_define","item":"package","max_stack":10,
 "identity":{"version":1,"price":["product"],"restock":["product","rarity","maker"]}}
```

`{"do":"item_compare","left":"first","right":"second","policy":"restock","version":1}` returns `eligible`, boolean `value` and the first `difference` when applicable. A missing or null required state field makes a commercial lookup ineligible. Here two packages can share a price while differing in wrapping rarity or maker. The `stack` comparison always enforces the physical fields. It reports compatibility before destination capacity checks.

Use `cost_shape` on a grant for per-copy input quantities such as `{"paper":2,"ink":1}`. Incompatible shapes cannot merge. Total cost lives on individual lot intervals and does not change the comparison. Each split retains the original lot's birth, operation, cost and denominator. Cutting units from offset i through j, exclusive, transfers `floor(cost × j / units) − floor(cost × i / units)`. Merging appends the slices in contribution order. A stack containing an unknown-cost slice has no aggregate cost until every remaining slice has known cost.

## Consumable effects

An item can carry a `use` list such as `[{"do":"effect_apply","effect":"heal","inputs":{"power":25}}]`. Define `heal` with an instant `on_tick` entry reading `{"given":"power"}`. Supply the current stack revision to `item_use` to reject a stale selection. An effect action without an explicit owner targets the owner captured before consumption. Missing inputs, insufficient quantities and failed effects roll back the entire use. The source-bound, endless lifetime requirement applies to `gives` grants.

## Production

`item_hold` reserves the `stacks` array under a `hold` ID. Each entry is a stack ID or a selection such as `{"stack":"lot","revision":1,"count":2}`. Partial selections split into their own slots, keeping source cost intervals intact. Insufficient space rolls the split back. Use the returned generation and same issuer in `item_release`. Covered ancestors and descendants cannot move. For an ordinary hold with a world-millisecond `until`, the host calls `item_hold_expire` with the hold ID and generation when due. Job holds release through their job. `item_job_start` reserves selected inputs and pins the output. The host drives the following actions at their respective times.

```json
{"do":"item_job_start","job":"forge","lane":"furnace","stacks":["lot"],"duration":500,"output":{"item":"ore","count":1,"to":"bag"}}
```

After 500 ms, `item_job_complete` with `job:"forge"` consumes the held inputs and frees the lane. `item_job_collect` delivers the claim, optionally overriding `to`. Delivery failures preserve it. `item_job_cancel` releases inputs while active.

Specify a positive integer `fee` and a Rules fact `currency` to debit the issuer at start and refund a cancellation. For an in-place upgrade replace `output` with `"upgrade":{"stack":"blade","revision":1,"quality":2}`. The target must be a single copy with lower quality. Leave it out of the material list. The hold covers any interior. Completion consumes the materials and raises the target's quality in place. No collection step is needed.

An ordinary reservation can carry a `purpose`. Use `item_hold_settle` with the same issuer, purpose, hold ID and generation before expiry. Supply either `to` for an exact transfer or `consume:true` to spend the reserved quantity. The entire reservation remains intact on a failed transfer. Supply the observed container and revision on each reservation line to race a transfer safely.

### Authored batches

Install a recipe using its current revision, starting at zero. The following example requires ore, bar and dust definitions.

```json
{"do":"item_recipe","recipe":"smelt","revision":0,"route":"forge","variant":"iron","lane":"fire",
 "learned_fact":"learned","level_fact":"skill","min_level":2,"currency":"coins","fee":3,"duration":50,
 "price":[{"item":"ore","count":2}],"output":{"item":"bar","count":2},"byproducts":[{"item":"dust"}]}
```

Ask for a quote with `{"do":"item_job_quote","recipe":"smelt","route":"forge","variant":"iron","batch":2,"from":"bag","to":"tray"}`. The response includes the frozen selection, recipe revision and exact products, duration, level and fee. Change the request verb to `item_job_start`, supply a new `job` ID and copy the response's `quote` string. The host recomputes and compares the quote on start. Active jobs keep the purchased terms through recipe edits. `item_job_status` returns the issuer's job state. Each batch can contain 1 to 64 runs and up to 15 byproduct lines. Collecting the example delivers four bars and two dust atomically. Fees and durations use issuer facts and world milliseconds respectively. The host checks station access, drives completion and chooses the next job for each lane.

## Linked payloads

Use the host C++ API in [ESGItemAttachments.h](../Source/ExtendedSQLItems/Public/ESGItemAttachments.h) with a managed gameplay world containing the attachment schema. Call `ESG::Items::SubmitAttachment` with the authenticated issuer, bytes and a stable request like this one.

```json
{"do":"item_attachment_put","stack":"portrait","slot":"painting","kind":"canvas",
 "birth":1,"custody":1,"revision":1,"base":0,"split":"share","portable":true,"retention":5000}
```

* Read birth, custody and stack revision from a fresh authorized inspection. Base zero creates a link. Updates supply the current payload base. The link, payload and receipt commit together. Bytes stay out of events and receipts. The request includes the digest so a key reused with different bytes conflicts. A stack supports up to 16 slots.
* `split` defaults to `refuse`. `copy` creates a separate payload at base one. `share` retains a common immutable payload until one copy supplies `fork:true` on edit. Linked copies cannot merge. The host can call `item_attachment_collect` with `key` and `base` once the last reference disappears and the retention interval in milliseconds elapses.
* Pass `{"do":"item_attachment_info","stack":"portrait","slot":"painting"}` to `ESG::Items::ReadAttachment`. The host authorizes both before fetching and before handing off bytes. A custody change, changed payload or revoked viewing lease invalidates the read. A shared-root viewer requires `viewers:true` on the payload and current proof. For remote delivery, the transport must recheck permission through the final transmitted part and invalidate cached content on revocation.
* `item_export_check` accepts `from` or `roots` and reports the issuer's selected stack IDs, pin references, grant IDs and distinct portable payloads. Holds, outstanding jobs and paid attempts, root-confined items, nonportable definitions and attachments without `portable:true` block export. Call `ESG::Items::ExportAttachments(Session, Request, ByteLimit, Reply)` with the same host-authenticated plan to obtain its manifest and a map of bytes by key. The exporter reads each payload once at its declared base, checks size and digest and repeats the preview against the original scope revision. The limit counts shared bytes once. A closed world, stale scope, missing payload, denied view or oversize bundle returns no manifest or bytes. Use the returned `ScopeRevision` to fence the character snapshot. The project controls character admission and import.

For downloads, supply a repeatable `Request.Disclose` policy tied to the authenticated controller and login generation. After a successful `ReadAttachment`, call `Result.BindDownload(Component, Controller)` on the host. On success, request `DownloadAttachment(Key, Result.Revision)` on that controller. Revision zero is denied. A host read without a disclosure policy produces no network grant. A failed binding installs a denial.

The component checks the serving SQL session, owning controller, key, exact revision, direction and byte count at admission and before every part, including cache confirmations. Existing Blueprint or native authorization can still veto the transfer. The grant permits only downloads from the original open session, even if another database has an identical key, revision and length. A world change, expired shared lease or intervening commit requires fresh authorization. Revoke the disclosure policy and clear the client attachment cache when visibility changes. `UnrealExtendedSQLGameplay.Items.AttachmentTransferSQL` exercises two simultaneous sessions with matching metadata and different bytes through the local controller transport.

## Paid attempts

Start against an issuer-owned, movable single copy. The host sets an exclusive world-millisecond deadline, optional score threshold, chance and failure policy.

```json
{"do":"item_attempt_start","attempt":"repair","stack":"blade","container":"bag","revision":3,
 "deadline":60000,"seed":42,"requires":3,"chance":0.75,"failure":"damage",
 "fee":{"from":"bag","item":"ore","variant":"fine","count":2},
 "protection":{"from":"bag","item":"seal"}}
```

* Fee and optional protection use real item selectors. Both are consumed on start. The pending attempt retains the actual lot slices, including cost, state, variant and binding. Only issuer-owned, permanent, non-world payment pieces qualify, up to 128 slices across both charges.
* `{"do":"item_attempt_end","attempt":"repair","score":4}` runs the score check before any draw. With a signed 32-bit seed the host derives the draw using `item_attempt_v1|issuer|attempt|seed`. Without a seed the host must supply a validated `draw` in [0,1) for a qualified attempt. An unsuccessful score consumes no draw. The result and target change commit together.
* Success adds one quality point. Failure defaults to no change, or `damage` removes one quality point down to zero, or `destroy` consumes the target. Protection absorbs a failed score or roll. Timeout and invalid targets forfeit payments without drawing. Reordering within one bag preserves the attempt. Leaving and returning, moving an enclosing bag, changing grade and changing it back, or reusing a deleted ID invalidates it.
* A host-confirmed `disconnect:true` on the pending end command creates `refund_due`. A competing draw cannot also claim that refund. After reconnect, query `item_attempt_status` with the attempt ID. Use a fresh end request with `refund:true` for the original containers or `to` for an alternate issuer-owned destination. If either payment cannot fit, neither is returned and the claim survives. Replaying a committed request returns its original receipt.

The host still owns world pickup checks and remote authorization. Specialized trait merge strategies and equipment presets remain outside these commands. See [linked payloads](../Source/ExtendedSQLItems/Private/ESGItemAttachmentTests.cpp), [custody, pins and batches](../Source/ExtendedSQLItems/Private/ESGItemCustodyTests.cpp), [reservation races and alarms](../Source/ExtendedSQLItems/Private/ESGItemReservationTests.cpp), [allocation and identity tests](../Source/ExtendedSQLItems/Private/ESGItemAllocationTests.cpp), [paid attempts](../Source/ExtendedSQLItems/Private/ESGItemAttemptTests.cpp), [production and chest cases](../Source/ExtendedSQLItems/Private/ESGItemsDurableTests.cpp) and [equipment and claims](../Source/ExtendedSQLRules/Private/ESGInventoryTests.cpp).
