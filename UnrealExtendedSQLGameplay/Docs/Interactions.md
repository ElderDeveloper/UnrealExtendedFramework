# World Interactions

Enable `interactions`. The module knows which objects can be used, by whom, how often and at what price. It decides who wins when two players press at once, and it gives back what an interrupted use reserved. It does not trace, animate or read input: the host shows it fresh evidence, and your project shows the result.

```json
{"do":[
  {"do":"rule_change","key":"keys","amount":1},
  {"do":"interaction_register","object":"gate","state":"locked","states":["locked","open"],
   "timers":{"open":{"after":60000,"next":"locked"}},
   "verbs":{
     "unlock":{"state":"locked","next":"open","prompt":"unlock_gate","actions":[{"do":"rule_change","key":"keys","amount":-1}]},
     "force":{"state":"locked","next":"open","hold":3000,"slot":"heavy","cooldown":10000}}},
  {"do":"interaction_input","activation":"press_1","edge":"press","object":"gate","generation":1,"binding":1,"revision":1,"tap":"unlock","verified":true}
]}
```

The gate opens, one key is gone and `object_used` tells the rest of the game. A minute later the gate locks itself.

## Objects and shared definitions

`interaction_register` creates one object with its state, values and verbs. For many objects of one kind write the shape once with `interaction_define`, and register each object with `"definition":"gate"` and only what is its own: `overrides`, `audience`, `owner`, `values`. A new version of the definition (`revision` is the one you replace) reaches every object that uses it. `renames` maps old states, parts and values to new ones. An object whose state no longer exists refuses the new version, or stays closed with `"quarantine":true` until the host repairs it with `interaction_update` or `interaction_set`. A definition that gets another ID names the old one with `was`. The plans and filters of other features follow a new definition ID, and a new verb name as soon as no other object uses the old one. A definition that an object or the content of another feature still names cannot be closed.

| Field of an object | Meaning |
| --- | --- |
| `state`, `states` | Where it is now, and every state it may have. |
| `types`, `values`, `public` | Typed values, for example `{"price":"integer"}`. Only `public` ones reach players. |
| `parts`, `kind` | Named parts such as a handle. A `placed` or `spawned` object needs at least one. |
| `audience`, `owner` | Who may see and use it, with a role for each player. The owner has the role `owner`. |
| `capacity`, `holder_cap` | Places on the object, and how many of them one player may hold. |
| `timers` | What happens after a time in a state: `after`, `next`, `restock`, `actions`. |
| `offer_ttl` | How long a shown choice stays valid, 15 seconds by default. |
| `reach` | How near a player has to be, in the unit of your level. The host measures it, and views carry it, so a screen can hide a prompt that is too far away. |
| `on_remove` | What becomes of the things on it: `store` (default) or `drop` is written into the answer of `interaction_retire` for the host, and `refuse` keeps an object while other objects stand on it. |

`interaction_set` changes state and values by the host, `interaction_owner` the owner, `interaction_timer` moves or stops a running timer. With `definition` in place of `object` the first of them changes every object of one kind. Those that are registered later begin in the same way, unless `interaction_register` names a state or values of their own. A resource that several objects share, such as the two leaves of one door, is made with `interaction_resource` and named in `costs` of a verb.

## Verbs

| Field | Meaning |
| --- | --- |
| `state` or `states`, `next`, `set` | Where the verb is possible, the state after it, and values that it writes. |
| `slot`, `part`, `role` or `roles` | Which input, part and role see it. An object with `parts` needs a `part` on every verb. |
| `ready_when` | A condition of Rules. An open answer keeps the verb closed. During a use the stake counts as if the player still had it, so a lock may ask for the key that `reserve` takes. |
| `hold`, `ttl`, `max_ttl` | Milliseconds to hold, how long a claim lives, and how far it can be renewed. |
| `reserve`, `actions`, `failure`, `refund` | Steps when it begins, succeeds, fails, or ends without success. |
| `stock` | Every success takes something out of a value: `{"value":"stock","take":1,"empty":"sold_out"}`. While there is not enough the verb is closed. Whoever takes the last one leaves the object in the state `empty` instead of `next`. A verb with `set` and `restock` fills it again. |
| `skill`, `chance` | The host reports success, or the module draws once per attempt. |
| `cooldown`, `quota`, `period` | Wait after a use, and uses per period for one player. |
| `limits` | The same for other subjects, up to eight: `[{"name":"daily","per":"party","count":3,"calendar":"days"}]`. `per` is `player`, `performer`, `party` or `world`. `of` counts this `object`, every object of the `definition`, or a `pool` with a name. Give each limit a `name` if you may change it later. |
| `costs`, `exclusive`, `parallel` | Places it takes, all places at once, or a use that changes neither state nor stock and leaves the `revision` alone. |
| `wait` | A line for a busy place: `{"timeout":30000,"limit":8}`, by `arrival` or by `rank`. Only a request with `"wait":true` joins it. |
| `inputs` | Choices of the player inside your bounds: `{"count":{"type":"integer","min":1,"max":10}}`. |
| `session_ttl`, `session_actions`, `session_inputs` | A use that stays open, such as a shop counter, with its follow-ups. |
| `handoff` | The use ends in another place, which has to accept it with `interaction_admit`. |
| `payer`, `recipient` | `holder`, `performer`, `owner` or `party`. The steps use them as `@use.payer` and `@use.recipient`. They are looked up again after a sale or a handover. A command can name others. Only take `party`, `payer` and `recipient` from the host, never from a client. |
| `disabled`, `hidden`, `block`, `fallback`, `reason` | How a closed verb looks, and whether the next one may take its place. |
| `prompt`, `icon`, `args`, `cue`, `priority`, `order` | What the player sees, and which verb comes first. |

Mistakes are refused when a definition or an object is stored: an unknown field, operation, state or `@use.` name, or a step without a required argument. `Where` in the answer names the place, such as `verbs.buy.limits[0].perod`. A field that starts with an underline is a note.

Steps can name the use: `@use.object`, `@use.holder`, `@use.cycle`, `@use.value.price`, `@use.args.count`, and `@-use.value.price` for a price that is taken. A name made of values is `@use.lot_{cycle}`. A step with `"as":"roll"` keeps its answer for the next ones, `@use.roll.count`, and `@use.last` is the step before. A step that names no owner means the player of the use. In a timer it means the owner of the object, or the object itself.

A player gets one verb for a tap and one for a hold. The highest `priority` wins, then the lowest `order`, then the ID. A verb that is on cooldown, used up or occupied stays visible as `disabled` with `reason` and `ready_at`. Give it `fallback` if the next verb should show instead. A verb whose `ready_when` does not hold is not shown. With `block` it stays in its place and shows its `reason`, and with `fallback` beside it only as long as no other verb is open there.

## Use an object

`interaction_input` is enough for keys. Send `press` with the shown `tap` and `hold`, then `release`, `timer` when the hold time is over, or `cancel`. One press is one use: an early release takes the tap, and a release always ends the key, even when the tap is refused. For anything else begin with `interaction_begin` and finish with `interaction_commit` or `interaction_cancel`, both with the `fence` of the answer. `interaction_renew` keeps a long hold alive, `interaction_session` sends the follow-ups of an open session, and `interaction_transfer` hands a session to another player if the verb is `transferable`.

Every later command of a use (`release`, `timer`, commit, renew, resume, a follow-up) is checked like the first one. Send the evidence again, and `slot`, `part`, `role`, `performer` and `quote` if the use began with them.

A use ends at once with its refund, and `claim_released` tells it, when something it depends on changes: the state or the filling of the object, a public value that its steps name, such as a price, the rule of its verb, the rights of the player, the endpoint or the support. Anything else, such as another player who sits down on the same bench, leaves it alone. A place in line is lost when the price changes. In a session send the `revision` that the player sees with every follow-up that costs something. It is refused when the object has changed since.

* A use belongs to its player. Two players may use the same attempt ID, and nobody else can finish or see it.
* A use that is over its time blocks nobody. The next claim or the alarm settles it.
* A refund that cannot be paid now, because the bag is full, is `owed`. It is tried again ten times and then waits for `interaction_refund`.
* Steps that apply effects have to wait while [effects of an earlier moment](EffectsHost.md) are still due. A press, a release or a commit then answers `alarm_first`, and nothing has happened: send the same request again. Refunds, timers and the next in a line wait by themselves. That is no failed try.
* `interaction_disconnect` pauses a use whose verb has `grace`, otherwise it ends it. `interaction_resume` goes on. `interaction_leave` does this for up to 16 uses of one player. Repeat it while `left` is not zero.
* `interaction_expire` settles one overdue use before the alarm does.
* Name `performer` and `assignment` when somebody works for the player, after `interaction_delegate`.
* A character with [declared travel](Transfer.md#declare-what-travels) cannot leave with an open stake or an owed refund, because the purse is packed as it is. The journey is refused as `open_use_` or `owed_refund_` with the name of the attempt. Call `interaction_leave` first. Seats and pressed keys without a stake end with the departure.

## Players, evidence and views

The host decides what is true. `verified`, `reachable`, `sight`, `route` and the part evidence come from a fresh trace of the host, never from the request of a guest. Keep a connected actor in [ESGInteractionProvider.h](../Source/ExtendedSQLInteractions/Public/ESGInteractionProvider.h): one `FEndpoint` for each part, bound with `interaction_bind`. Its `Capture` writes the evidence, and `TraceChoice` does the same for providers of UnrealExtendedGameplay. Bind the parts after the world was opened, because opening detaches the endpoints of the last session.

When an object streams out call `interaction_rebind` with `"unbound":true`, and again without it when it is back. Its uses end, also those of everything that stands on it, and its parts wait for new endpoints. `interaction_access` gives one viewer a role in an `audience` or takes it back.

| Question | Content |
| --- | --- |
| `interaction_view` (`object`, `part`, `slot`) | State, public values, cue and the choices of this player. For a client. |
| `interaction_uses_view` | The own open uses, the last results and what is still owed. For a client. |
| `interaction_offers` | The choices with their tokens, for the host. `ask_at` is the time to ask again. |
| `interaction_occupancy`, `interaction_usage` | Free places, and uses left with the time until the next. |
| `interaction_explain` | Why a verb is closed. The host sees every single check. |
| `interaction_read`, `interaction_outcome` | State of one object, and the result of one own attempt. Conditions can ask them too. |
| `interaction_inspect` | Everything about an object or a player, for tools. |

An object with an audience, parts or a delegate needs the `offer` token of the shown choice (`tap_offer`, `hold_offer` for keys). The token stops an outdated choice. It gives no rights.

For focus prompts of many players use [FFocusQueue](../Source/ExtendedSQLInteractions/Public/ESGInteractionFocus.h) on the host: `Watch` an object for a player with a function that captures the evidence, and call `Pump` each frame. It asks for up to 32 players in one read (`interaction_focus`) and calls back only when a choice changed. Clients never see the ID of a definition. Publish a value if they need to know the kind of an object.

## Groups

Call `interaction_contribute` in the plan that finishes a use. Either `required` different objects within `window` milliseconds, or different `performers`, or with `part` different parts of the same object, such as two winches of one machine, an `order` of objects, or `roles` that different players hold at the same time in sessions. The steps in `actions` run once, with the contribution that completes the group. `interaction_group` shows the progress, `interaction_group_reset` starts over. Leave out `cycle` if the present one is meant.

## Objects on objects

`interaction_attach` puts an object on a `support` with point and pose. A vehicle saves where it is with the same call and without a new support, and nobody loses a seat. When the support changes its shape call `interaction_shift`: everything on it closes until `interaction_revalidate` gives a verdict for each object. To remove an object call `interaction_retire`. Its claims end with their refunds at once. If something stands on it, `interaction_evacuate` moves a few objects at a time with your steps, and one full store never holds up the others. A second `interaction_retire` with `custody_resolved` removes the empty support. A new object with the same ID needs a higher `generation`.

## What happens by itself

The alarm (`interaction_recover`) settles overdue claims, timers, waiting lines and owed refunds. When another process opens the world, keys and sessions of the last run end with their refunds, uses with `grace` wait for their player and old endpoints are detached. New definitions during play end nothing that they do not change. Finished uses keep only a short result per player, and `rule_prune` removes old results, limits and marks of removed objects. A `quota` without a `period` counts for as long as its object exists. All players share one record for it. A record that failed ten times is reported by `rule_open` and as `interaction_stalled`.

Events: `object_used`, `state_changed`, `claim_released`, `interaction_waiting`, `interaction_turn`, `interaction_turn_lost`, `interaction_transferred`, `interaction_admitted`, `interaction_group_completed`, `interaction_access_changed`, `interaction_refund_owed`, `interaction_refund_paid`, `interaction_stalled`, `definition_changed`, `object_updated`, `object_owner_changed`, `support_changed`, `support_lost`, `support_recovered`.

## Decisions for your project

* Put `slot` on verbs that must not hide each other. Without it a verb answers in every slot.
* A cooldown and a quota count for the player. Use `limits` when a party or the whole world should share them.
* `chance` is drawn by the host when the use begins and shown to nobody. `seed` only separates streams.
* Use `restock` on the verb or timer that begins a new stock. It raises `cycle`, so `@use.lot_{cycle}` gives every filling its own ID.
* Capacity of one means that a second player is refused with `resource_busy`. Give the object more places or the verb a `wait` when a crowd uses it.
* A verb that several players finish one after the other from the same offer should be `parallel`. Otherwise each use raises `revision`, and the others need a fresh offer to begin.

## Coming from version 0.5

Saves open and go on. What a project will notice:

* Keys, holds and open sessions end when another host opens the world, and their stakes come back. A late command then answers `closed_input`, `stale_claim` or `stale_session`. Version 0.5 let them run on without their player.
* A use ends in the moment when what it depends on changes. Version 0.5 kept it and refused its next command. A session that was refused once does not come back when the state does.
* `interaction_outcome` and `interaction_admit` answer for a finished use without `start`, `ready`, `expiry`, `binding` and `sequence`. `finished` is the time when the use was over, also for a session.
* A choice token from before the update is not accepted. Ask for the choices again.
* The tap of a key that was let go early has the attempt ID of its key. Version 0.5 added `_tap` to it.
* A mistake in a verb is refused when the object is registered, not when a player uses it. Objects of old saves stay as they are.

## Checks

The cases in `Tests/Scenarios/interactions` play without a map. The native tests `UnrealExtendedSQLGameplay.Interactions` trace against real collision. To check the adapter for UnrealExtendedGameplay prepare a host with that module, build it and run the same group:

```powershell
./Tests/PrepareHost.ps1 -Destination "$env:TEMP/ESG-Provider" -Features interactions,items -InteractionProvider
python -B Tests/ESGInventoryProbe.py $Editor $Project "$Scratch/Public" --mode listen --iris 0
```

The second command races two guest processes and a worker for one chest and audits the saved world afterwards.
