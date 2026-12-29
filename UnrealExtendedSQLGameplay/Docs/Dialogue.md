# Dialogue · runtime contract 3

Enable `dialogue` with `rules`. A talk is a row of the world. It holds who takes part, where the story stands and what each member may answer now. The host opens it, players answer, and every move is saved together with its consequences. A talk can be a chat with one person, a vote of a whole party, a haggle with a payment or a scene that calls other scenes.

- [Publish a dialogue](#publish-a-dialogue), then [play it](#play-it)
- [Names](#names), [nodes](#nodes), [conditions and values](#conditions-and-values)
- [Offers](#offers), [who decides](#who-decides), [steps and rights](#steps-and-their-rights), [payments](#ask-for-a-payment), [services](#hand-over-to-a-service)
- [Scenes, pages and other dialogues](#scenes-pages-and-other-dialogues), [speech](#speech), [loose lines](#loose-lines), [memory](#memory), [speakers](#speakers)
- [Coming and going](#coming-and-going), [time and changes](#time-and-changes), [what a player sees](#what-a-player-sees)
- [Saves and new versions](#saves-and-new-versions), [when something is wrong](#when-something-is-wrong), [reference](#reference)

## Publish a dialogue

Install the content once per world. Talks name a published dialogue instead of carrying a copy.

```json
{"do":"dialogue_define","dialogue":"ferry","roles":["payer"],
 "speakers":{"pilot":{"on_loss":"suspend"}},"leaving":{"disconnected":"wait","distance":"end"},
 "texts":{"fare":{"en":"The boat costs {coins} {coins}|plural(one=coin,other=coins).","fr":"Le bateau vaut {coins}."},
  "sail":{"en":"Here is the money."},"walk":{"en":"I will walk."},"aboard":{"en":"All aboard!"}},
 "nodes":{
  "start":{"type":"start","needs":["payer"],"next":"fare"},
  "fare":{"type":"line","speaker":"pilot","text":"fare","words":{"coins":{"key":"fare","owner":"dock"}},
   "decides":"vote","timeout":30000,"late":"shore","options":["sail","walk"]},
  "sail":{"type":"option","button":"sail","next":"ticket",
   "price":{"payer":"@payer","key":"gold","amount":{"key":"fare","owner":"dock"}}},
  "walk":{"type":"option","button":"walk","next":"shore"},
  "ticket":{"type":"step","actions":[{"do":"rule_change","key":"tickets","owner":"@leader","amount":1}],"next":"aboard"},
  "aboard":{"type":"line","speaker":"pilot","text":"aboard","shows":{"voice":"pilot_aboard"},"next":"crossed"},
  "crossed":{"type":"end","outcome":"crossed","complete":true,"credit":"everyone"},
  "shore":{"type":"end","outcome":"walked"}}}
```

- The host can send the same content on every start. Equal content changes nothing. Changed content becomes the next `version`, or the one that you name. A lower version is `stale_version`, other content under a used version is `version_conflict`.
- An open talk stays on the version that it began with. That version leaves the catalog by itself when the last talk that needs it is over. Words that somebody has heard and that a later version says in another way are kept as long as the line can be read again.
- Dialogues that call each other can be published in any order. `warnings` in the answer names a call that does not fit the installed dialogue yet, and a talk does not start before it fits.
- `dialogue_texts` adds or corrects languages of a published dialogue without a new version: `{"do":"dialogue_texts","dialogue":"ferry","texts":{"walk":{"de":"Ich gehe."}}}`.
- `dialogue_rename` gives a dialogue another ID: `{"do":"dialogue_rename","dialogue":"ferry","to":"river_ferry"}`. Open and finished talks, memory, heard lines and the dialogues that call it follow, and through [rule_rename](HostWork.md) also the plans and filters of all other features. Rename first, then install the content under its new name. Doing it again changes nothing.
- A node may get another ID in a later version. Name both once, as in `"node_map":{"gift":"present"}` beside the new `nodes`. What everybody remembers of the node goes on under the new ID, also in open talks of the earlier version. The map may stay in the content for good, and it may name every earlier ID of a node. A quest that filters events by the old ID needs the new one.
- `dialogue_forget` removes a dialogue that no open talk needs. What players have heard of it stays readable. If it comes back, its version numbers go on.
- `after_load`, `arrivals`, `leaving`, `speakers`, `join_by` and `start_by` are settings of the dialogue. A start may set all but the last one itself.
- A small scene can also travel inside the start request, with `nodes` and `texts` in place of `dialogue`.

The whole graph is checked when it is published. A refusal names the place in `Where`, such as `nodes.ticket.actions[0].amout`. See [when something is wrong](#when-something-is-wrong).

## Play it

The issuer of the start becomes the leader. Each member has a membership ID of its own, which is never used twice in a talk.

```json
{"do":"dialogue_start","session":"crossing","dialogue":"ferry","membership":"a",
 "speakers":{"pilot":{"id":"npc_7","generation":1}},
 "members":[{"player":"bo","membership":"b","role":"payer"}]}
```

Ada and Bo answer the offer that each of them sees. The numbers come from their own view.

```json
{"do":"dialogue_choose","session":"crossing","membership":"a","step":2,"offer":1,"edge":"sail"}
```

```json
{"do":"dialogue_choose","session":"crossing","membership":"b","step":2,"offer":1,"edge":"walk"}
```

One vote each is a tie, and the leader's ballot decides it. The boat costs Bo's money, so Bo is asked. The others only see that somebody is being asked.

```json
{"do":"dialogue_confirm","session":"crossing","membership":"b","step":2,"offer":2,"accept":true}
```

The payment, the ticket and the next line are one change. If any part is refused, nothing happened. Then the leader goes on:

```json
{"do":"dialogue_continue","session":"crossing","membership":"a","step":5,"offer":3}
```

Players do not send these plans. Their client answers what is on the screen, see [what a player sees](#what-a-player-sees).

## Names

Plain text is always the ID of a player or thing. A name after `@` is looked up when it is needed:

| Name | Who |
| --- | --- |
| `@leader` | The member who controls the talk now |
| `@chooser` | The member who made the decision that led here |
| `@payer` or another role | The member with this `role`, or with it among `roles`. Of several the one who came first. An observer only if nobody else has the role |
| `@pilot` or another speaker | The `id` that is bound to this speaker |

Names work in `only`, `actor`, `payer`, `credit`, in the `owner` of a fact, and everywhere inside actions, conditions, words and `shows`. `@issuer` is the person whom a question or value is about, and in an action whoever runs it: the chooser, or the `actor` of the step. `@member` in a loop of Rules and names with a dot, such as `@event.shop`, keep their meaning there. So do the names in the `nodes` of a dialogue that a step publishes or starts: they belong to that talk.

List the roles of a dialogue in `roles`. A misspelled name is then refused when you publish (`unknown_role_payeer`). A name that nobody carries now closes an option, leaves out a word or a cue and passes over a variant. In a step, a check or a roll, also as their `actor`, it stops the talk with `unbound_role_payer`, so name the roles and speakers that an entry requires in its `needs`.

## Nodes

| `type` | What it does | Fields |
| --- | --- | --- |
| `start` | An entry. Several are tried by `priority`, the first whose `role` is present and whose `when` and `guard` hold is taken. `needs` lists names that must be bound. A start that a call or a page of the same graph names begins that scene and is not tried | `next`, `inputs`, `role`, `priority`, `when`, `guard`, `needs` |
| `line` | Says something and waits for an answer or for Continue. Without a text the menu opens at once | `text` or `variants` with `picks`, `after`, `fallback`, `words`, `speaker`, `by_role`, `shows`, `options` or `next`, `decides`, `terms`, `timeout`, `late`, `late_when`, `late_guard`, `interrupts`, `empty`, `waits_for`, `shows_votes`, `cap`, `cooldown`, `per`, `optional` |
| `option` | One button of a menu | `button`, `next`, `only`, `when`, `guard`, `cap`, `per`, `locked`, `says`, `words`, `shows`, `price`, `declined`, `all_when`, `split` |
| `check` | Chooses a way: `when` or `guard` with `yes` and `no`, or `tests` in order of `priority` with `no` as the rest | `when`, `guard`, `yes`, `no`, `tests`, `ask`, `answers` |
| `roll` | Throws a die, d20 by default. Die plus `bonus` against `threshold` | `die`, `bonus`, `threshold`, `yes`, `no`, `save_as`, `reveal` |
| `step` | Runs actions, or hands over to a service | `actions`, `next`, `when`, `guard`, `try`, `refused`, `rights`, and the fields of a [service](#hand-over-to-a-service) |
| `call` | Plays another scene and comes back | `entry`, `dialogue`, `args`, `returns`, `speakers`, `limit`, `refused`, `next` |
| `end` | Closes the talk, returns from a call or turns to another page | `outcome`, `complete`, `credit`, `cap`, `per`, `values`, `next`, `dialogue`, `entry`, `args`, `leaves` |

`actor` changes whom a line, check, roll or step is about. `memory` gives a node a name that is remembered beyond the talk, and `travels` lets a character [take this memory along](#memory). A field whose name begins with an underline is a note of the author, for example `_note` or the position on a canvas. Routes in `tests` and `interrupts` may carry an `id` for your tools.

A menu is made of options only. Any other way leads to any node but an option. Only `late` and an interrupt may name an option without a price: it is then taken for the leader, like one that was pressed. A way that needs nobody to act must not lead in a circle and may pass 64 nodes at most, called scenes included.

## Conditions and values

`guard` compares a whole number of Rules: `{"key":"rank","owner":"ada","min":2,"max":5}`. The owner is the player in question by default, `min` is 1. `when` is a [Rules condition](Rules.md) with any question, and it may compare values of the talk itself: `{"local":"tier","at_least":2}`, also with another value as the bound and also inside of steps. Both together must hold. A fact can be called `key` or `fact` here, as in Rules, and a [renamed](HostWork.md) one is followed.

A number (`amount`, `bonus`, `threshold`) and a word can be a literal, `{"local":"tier"}`, a fact `{"key":"charm"}` or a question `{"ask":"item_count","item":"coin","field":"count"}`, with `times` and `plus` if needed. A word can also be a fact that is declared as a text, such as a title.

Ask one question and list its answers. If the answers are complete, no fallback is needed:

```json
{"type":"check","ask":{"ask":"rule_read","key":"mood"},"answers":[0,1],
 "tests":[{"priority":1,"is":0,"to":"angry"},{"priority":2,"is":1,"to":"calm"}]}
```

The author asks these questions, not the player. A question without an answer never opens a way: a check or step refuses the move with `unknown`, an option stays closed, an interrupt does not fire.

A `chance` in a condition, `{"chance":0.3}`, falls once when the talk comes to its node and stays for everybody until the talk goes on. So an answer that luck has opened does not flicker. Use a `roll` for a die that counts against something or that players see.

`reveal` names what the members may see of a roll: `die`, `bonus`, `threshold`, `total`, `passed`. Without it they see nothing. The event `dialogue_rolled` tells the host everything. With `seed` in the start request a talk rolls the same dice every time. Without it every die is drawn on its own from a secret of the world. Nobody can work out the next one, however many are revealed. An answer that is refused behind a die does not throw it again, neither on another try nor by another member, and a start that is refused draws the same under any other name.

## Offers

What one member may answer is that member's offer: the open buttons, the locked ones, the words of the question and the prices. It has a number of its own. An answer names the number and counts only for exactly this offer.

- An offer changes only for the members whom a change concerns. A vote of somebody else, an arrival, a departure or an unrelated change in the world leaves the other offers and ballots alone.
- A ballot stays as long as its own button, its price and the words of the question are the same.
- `locked` names a text for a button that is closed now: the player sees it with this reason and cannot press it. The `words` of the option belong to both texts. Without `locked` a closed option is not shown, and neither is one whose `cap` is used up if it has a condition of which the text speaks. An option with `only` never tells anybody else that it exists.
- All `words` of a line with a menu belong to the offer. If only some of them matter, list them: `"terms":["fare"]`. The others may go out of date without a new offer. With `terms` a line without a menu has an offer too, so nobody continues to other terms than those on the screen.
- `cap` limits how often a button can be taken: in this talk, with `memory` by this player, or by the holder in `per`. Behind a price it is the payer who takes it.
- `all_when` is a condition that every member must fulfil, because the way is one for the whole group. With `"split":true` one is enough, and those who cannot follow leave the talk with the outcome `split`. A payer has to be able to follow.
- If nobody has an open button, the talk takes `empty`, or closes with `no_choices`. It stays if somebody would have one whose seat is only kept free. With `waits_for` and a `timeout` it waits for a change and shows the players this name.

```json
{"type":"option","button":"swim","next":"wet","all_when":{"ask":"rule_read","key":"swim","at_least":1},"locked":"not_all_can_swim"}
```

## Who decides

`decides` of a line is `leader` (default), `anyone` or `vote`. It counts for menus and for Continue.

- With `anyone` the first answer wins. The others are too late and get `stale_offer`, or `session_closed` when the talk is over.
- A vote waits for every member who has an open button, or for the deadline. Most ballots win. A tie goes to the leader's ballot, then to the ballot of the member who came first. A ballot can be changed until then. If a departure completes the vote and the chosen way is refused now, for example by a full bag, the group chooses again.
- A new arrival listens first and may answer from the next line on. With `"arrivals":"now"` at once.
- Observers hear and never answer. A player can speak in one talk at a time and listen to many.

`dialogue_option_selected` names the chooser. With `anyone` and `leader` that is who pressed the button, after a payment the payer. A vote, a deadline, an interrupt and a departure belong to the leader. `dialogue_completed` is written for an end with `complete`, once for each player in `credit`: `@chooser` (default), `everyone` who is present and no observer, a role or an ID. `cap` with `per` limits this credit, for example to once per player or once per `relationship`.

## Steps and their rights

The host published the graph, so its actions run with the rights of the host, whoever pressed the button. Write into a graph only what every player who can reach the step may cause. `"rights":"player"` keeps the actions inside the limits of a player's own request. What is reserved for the host is then refused when you publish (`host_only`), and anything else that such a request may not do refuses the answer.

The actions belong to the chooser: `rule_change` without an owner gives to the one who decided. Name another with `"actor":"@leader"` or an owner. Conditions of checks, rolls, variants and interrupts are about the leader.

A step with `when` or `guard` takes `refused` if they do not hold. An action that is refused, such as a grant into a full bag, refuses the whole answer, and the talk stays where it was. With `"try":true` the talk takes the way `refused` instead, and nothing of the actions was done. A mistake in them is no answer and refuses as before. Or test it first:

```json
{"type":"step","when":{"ask":"rule_read","key":"tickets","at_most":0},"refused":"has_one",
 "actions":[{"do":"rule_change","key":"tickets","amount":1}],"next":"thanks"}
```

## Ask for a payment

`price` on an option asks one member before the option is taken. `payer` is an ID or a name, `amount` a number or a value from the world. Without `key` and `amount` it asks only for consent.

- The option is closed while the payer is not here, only listens or has just arrived. A payer who comes back to a seat that was kept free finds the own offer and ballot again, if the price is still the same.
- A vote, a deadline or a leader can only propose. Nobody but the payer can agree. The deadline of the line holds for the question too, and at that moment the talk goes the late way.
- `timeout` in the price gives the payer a time of the own. When a deadline itself chose the option, the payer gets the time of the line once more. If only this time runs out, that is a no.
- Only the payer sees button, key, amount and `affordable`. The amount is the one that was offered. If the price changes meanwhile, or the option closes for everybody who decides, because the shop shut or the last one was sold, the menu opens again with new offers.
- A no takes `declined`, or returns to the menu. The menu still has its own deadline. If that is over by now, the talk goes the late way. If the payer leaves, the menu opens again without this option. If somebody else leaves, the question stays.
- The amount is taken from the payer's facts together with the steps behind the option. Do not charge it there again.

For items, a price that a server confirms or money outside the world use a service.

## Hand over to a service

A step with `service` and `operation` gives the talk to a shop, a workbench or another screen. The talk waits until that service reports back.

```json
{"do":"dialogue_start","session":"counter","membership":"a","nodes":{
 "start":{"type":"start","next":"sale"},
 "sale":{"type":"step","service":"shop","operation":"ticket","external":true,"returns":{"seat":"integer"},"refused":"closed","next":"thanks"},
 "thanks":{"type":"line","text":"your_seat","words":{"seat":{"local":"seat"}},"next":"done"},
 "closed":{"type":"end","outcome":"no_sale"},"done":{"type":"end"}}}
```

`external` marks a service outside this database, such as a payment provider. Save the dispatch together with the [outbox](HostWork.md) entry before you contact it:

```json
{"do":"dialogue_dispatch","session":"counter","step":2,"service_revision":1,
 "service":"shop","operation":"ticket","dispatch":"d1"}
```

From here on only the service knows the result. The talk is `reconciling`, no clock decides it, and its controller cannot leave. The deal belongs to this controller for good: the receipt is theirs, and they are the `@chooser` of the way behind it, even if somebody else leads by then. When the result is known, report it together with its effects:

```json
{"do":"dialogue_resume","session":"counter","step":2,"service_revision":1,
 "service":"shop","operation":"ticket","dispatch":"d1","receipt":"r1","values":{"seat":12}}
```

- Without `external` leave out the dispatch and report the result directly.
- `"refused":true` with an optional `reason` is a no of the service, such as sold out. The talk then goes to `refused`, or ends with this outcome.
- If the provider confirms that nothing happened, `dialogue_reconcile` with `"not_applied":true` makes the step free for another dispatch, and the deadline of the step counts again. A dispatch ID counts once.
- The controller reads the result and continues with `dialogue_continue`. With `"acknowledge":false` the talk goes on by itself.
- `returns` declares values that become values of the talk. `owner` names the desk that may report. `timeout` with `late` limits the wait until the dispatch. A dispatch or a result at that moment or later is `too_late`.
- `service_revision` rises with each service, each transfer and each release. Reports for an older one are `stale_offer`.
- Leaving is refused while a service is open. `leaving` on the step allows more: `{"leaving":{"left":"transfer","distance":"suspend"}}`.
- Whoever leaves at the receipt has read it. The way behind it is taken first, so that everything that was paid for is handed over. If that is refused now, for example by a full bag, the next controller can try again. Without one the talk rests until the player is back.
- Each sale keeps its receipt for the player who made it, by step. It stays readable after a transfer, after leaving and after the talk is closed.

## Scenes, pages and other dialogues

A `call` plays the scene at `entry` and comes back to `next`. The scene has values of its own. It gets `args` for its declared `inputs` and returns `values` for the declared `returns`. The types are `integer`, `id` and `bool`.

```json
{"do":"dialogue_start","session":"quote","membership":"a","nodes":{
 "start":{"type":"start","next":"ask"},
 "ask":{"type":"call","entry":"review","args":{"coins":5},"returns":{"tier":"integer"},"next":"check"},
 "review":{"type":"line","inputs":{"coins":"integer"},"text":"offer","words":{"price":{"local":"coins"}},"next":"return"},
 "return":{"type":"end","values":{"tier":{"local":"coins"}}},
 "check":{"type":"check","tests":[{"priority":10,"when":{"local":"tier","is":5},"to":"fair"}],"no":"other"},
 "fair":{"type":"end"},"other":{"type":"end"}
},"texts":{"offer":{"en":"Fare {price}","fr":"Tarif {price}"}}}
```

- With `dialogue` the call plays a published dialogue. `entry` is optional then, and `speakers` says who stands behind the names of that dialogue: `{"seller":"pilot"}`. Speakers that its own definition binds come along and leave with the scene.
- A called dialogue has been finished when it comes back from an `end` with `complete`. With `"leaves":true` an end does not come back: it closes the whole talk, also from within a scene.
- An `end` with `next` or `dialogue` is a page. The next scene replaces this one, and a caller above gets its return from the last page.
- A scene may call itself only with a `limit` and a way for `refused`. Eight calls can be open.

## Speech

`text` is a key. A published dialogue or a start with `texts` also brings the words, English at least, and every language uses the same names in braces. A regional culture such as `fr_ca` falls back to `fr`, then to `en`. The view returns the key, the frozen words and the finished text as `localized`. Without `texts` your game looks the key up in its own tables.

A text understands `{coins}|plural(one=coin,other=coins)`, `{place}|ordinal(one=st,two=nd,few=rd,other=th)` and `{who}|gender(him,her,it)` like the texts of the engine, with a backtick before a character that is meant literally. The word for a gender is `masculine`, `feminine` or `neuter`.

- `words` are read once, when the line appears, for each listener. Every number and every text up to 1,024 characters can be one, also a name with spaces. A word without such an answer is left out. It never stops a talk. A person, such as `"player":"@leader"`, is written with the ID, or with the name that the game has given once: `{"do":"rule_word","owner":"ada","key":"display_name","value":"Ada"}`.
- `by_role` gives a member with that role other words: `{"payer":{"text":"your_turn","words":{"gold":{"key":"gold"}}}}`. Nobody else sees them.
- `shows` is a small object for presentation, such as portrait, voice, camera or lip movement. It is frozen with the line and comes back unchanged. Names in it are filled in, also at an option.
- `says` on an option is what the player says when it is chosen. All members get it as `said` together with the next line, with those `words` of the option that its own text names. If your game keeps the texts itself, all of them come along, so leave private ones out there.

`variants` lists several texts for one line, as keys or as objects with `text`, `when`, `guard`, `weight`, and own `words`, `speaker` or `shows`. `picks` decides:

| `picks` | Which one |
| --- | --- |
| `shuffle` (default) | Each once in random order, then a new round that never begins with the last text |
| `sequence` | Each once in the written order |
| `first` | The first that fits |
| `random` | Any that fits, by `weight` |
| `best` | Of the groups with equal conditions the one that asks most, or has the highest `rank`. Inside the group like `shuffle` |

`"after":"stop"` ends a round for good. Then, and when nothing fits, the line uses `fallback`, or repeats its last text without one. If every variant has a condition, a `fallback` is required, or `"optional":true`: then the talk goes past the line when nobody has to say anything, and a menu opens without a text. With `per` the round goes on in the next talk of the same player or speaker. A graph that is not published needs a `memory` name for that.

## Loose lines

A bark, a cheer or a voice from the tower needs no talk. The host plans it with an `occurrence` of its own and counts it when it was really heard.

```json
{"do":"dialogue_say_line","occurrence":"dock_12","listeners":["ada","bo"],"key":"dock_bark",
 "variants":["mind_the_step","what_a_day"],"speaker":"guard","channel":"dock","cooldown":60000,"cap":5}
```

```json
{"do":"dialogue_deliver","occurrence":"dock_12","listener":"ada"}
```

- Take a line from a published dialogue with `dialogue` and `line`. The speakers that it binds hold here too, unless `speakers` names others. A dialogue may consist of such lines alone.
- Listeners who share a holder, with `per` as `speaker`, `group` or `world`, hear the same text, and it counts once for all of them. So does a line of a talk for its members.
- `audience` is a Rules group. One listener who has heard enough does not silence the line for the others. `skipped` in the answer names them. `optional` accepts that nobody gets it.
- `priority`, `queue` and `interrupts` work on one `channel`: at most `queue` lines wait there, a louder one takes the place of a quieter one, and with `interrupts` it silences all quieter ones. `ttl` forgets a line that was not heard in time. A line that waits while others use up its `cap` leaves the queue as well. `dialogue_line_dropped` reports each of these as `replaced`, `interrupted`, `expired` or `spent`.
- Lines that wait when a world is closed are gone when another process opens it.

The lines of a talk are delivered with `session`, `membership`, `step` and `listener` instead. If the speaker is bound to an actor, name its `generation`: a line that an earlier body began is refused as `stale_speaker`. `counted:false` in the answer means that the line was shown but its cap was reached.

`dialogue_replay` shows a delivered line again, `dialogue_history` all of them, also in another language, always with the words of that time, whatever has been published or forgotten since. The newest 64 lines of a talk, the last 32 talks and the newest 64 loose lines of each player are kept.

## Memory

Four things are counted: a node with `memory` that was visited, a line that was delivered, an answer that was taken and an outcome that was completed. In a published dialogue every line, option and end has a memory without a name, `ferry/fare` for example. It follows the ID of the node, so a node that gets another one needs a [`node_map`](#publish-a-dialogue). Several nodes may share one key.

`per` decides whose memory it is: `listener` (default), `speaker`, `relationship` (this player with this speaker), `group` (the `group` of the talk), `world`, or `session` for this talk alone. An option with nothing but a `cap` counts in this talk. The speaker is the one of the line, else the only one of the talk or the one with `"main":true`. If the talk has no such speaker or no `group`, nothing is counted elsewhere: the option stays closed as `unknown_holder`, and the end gives no credit. A graph that is not published needs a `memory` name for everything beyond the talk.

```json
{"type":"option","button":"gift","next":"thanks","memory":"gift","cap":1,"per":"relationship"}
```

Ask it anywhere with `dialogue_times`: `{"ask":"dialogue_times","key":"gift","event":"answered","per":"relationship","speaker":"npc_7","at_least":1}`, or `dialogue` and `node` in place of a key. `event` is `delivered` by default. With `dialogue` alone and the event `completed` it counts how often the player has finished that talk, whoever led it. `player` names somebody else, for the host and for conditions of an author. `dialogue_visited` asks whether a talk came past a node. In a graph both can leave out what is their own: `{"ask":"dialogue_visited","node":"secret"}` means this talk and this dialogue, and so does `dialogue_times` with a `node` alone or with `per` as `session`.

Memory stays in its world. With `"travels":true` on a node of a published dialogue a character takes it along, if it belongs to the `listener` or the `relationship`. [Declared travel](Transfer.md#declare-what-travels) packs it at the departure, gives it to the visited world as far as that world has the same dialogue, and merges it at home. A gift for one time is then given once in both worlds together.

A project with a transfer of its own names the keys itself and gives the answer back in the other world. The larger number counts, so doing it twice changes nothing. `clear` with a list of keys takes them away again.

```json
{"do":"dialogue_memory","player":"ada","keys":["gift","ferry/fare"]}
```

```json
{"do":"dialogue_remember","player":"ada","memory":{"gift":{"answered":1},"ferry/fare":{"delivered":2}}}
```

## Speakers

`speakers` binds each name to the `id` of a character and to the `generation` of its present body. Raise the generation whenever a new actor takes the place. When the actor dies or is unloaded, tell the talk:

```json
{"do":"dialogue_speaker","session":"crossing","speaker":"pilot","lost":true,"generation":1}
```

`on_loss` of the speaker decides: `end` (default) closes the talk with `speaker_lost`, `suspend` holds it, `wait` keeps the line on the screen and accepts no answer, `continue` goes on without the body. Send the operation with a new `generation`, or with another `id`, when somebody takes over. Another `id` is another person, whose bodies count from the beginning. A report about an earlier body is `stale_speaker`. Of several lost speakers each has to be replaced.

The loss counts as soon as the talk waits for somebody. A payment on its way is settled first, its result stays readable, and the steps behind it are still done. A talk that rests hears of it when it wakes.

## Coming and going

`dialogue_join` gives a new membership, with `role` and `observer` if wanted. The same player with the same membership only returns to the seat. `dialogue_leave` needs nothing but the membership, so it works however far the talk has gone, and also while the way that the others have chosen is refused. `cause` says why, `left` by default. `leaving` decides what the departure of the leader means, by cause:

| Policy | Effect |
| --- | --- |
| `transfer` | The member who came first of the others leads on. Without one the talk closes. Default for lines |
| `end` | The talk closes with the cause as outcome |
| `suspend` | The talk rests until the player joins again with the same membership, or leaves once more for good |
| `refuse` | The leader stays. Default while a service is open |
| `wait` | For every member: the seat stays free with its offer and its ballot and is not waited for, for example until a lost connection is back |

```json
{"do":"dialogue_leave","session":"crossing","membership":"b","cause":"disconnected"}
```

- A talk that rests binds nobody. Its members can talk elsewhere meanwhile. Those who still do when it goes on only listen from then on.
- `"replace":true` on a start or join leaves the talk in which the player speaks now, if that one allows it: by its policy for `replaced`, or else for `left`. Otherwise the answer is `already_speaking`.
- `dialogue_transfer` hands the control over to another member. All offers are new afterwards.
- `dialogue_end` closes a talk from outside with an `outcome`. `leaving` may name a policy for `cancel`, and `force` overrules it. `dialogue_suspend` holds a talk with a `reason` until `dialogue_restore`.
- `dialogue_revoke` takes the access from a player for good, also to the lines that were heard there. The talk goes on for the others. A payment of this player that is on its way is finished first (`reconcile` in the answer), and what was paid for is still handed over.

`dialogue_started` and `dialogue_ended` are written once for each membership, with the outcome or cause.

## Time and changes

Bind the [scope alarm](HostWork.md) and talks need no timers and no polling. It runs `dialogue_advance` whenever a deadline is reached, an interrupt fires, or a change in the world makes an offer untrue. Before each answer the talk looks for itself too.

- `ends_at` is a world time in milliseconds and never moves, whatever happens to the offers. While a payer is asked it can be the time of the payer, and the one of the menu comes back with the menu. Answers count strictly before it. At that moment the ballots that were given decide, and the view shows no buttons any more. Without any the talk goes to `late`, if `late_when` and `late_guard` hold, or closes with `timeout`. A deadline never agrees to a price.
- `interrupts` of a line are tested by `priority` before the deadline and before an answer. An answer that arrives together with an interrupt takes the way of the interrupt.
- If the way of an interrupt is refused, for example by a full bag, the line stays usable and the interrupt is tried again later.

```json
{"type":"line","text":"nice_weather","next":"bye","timeout":20000,"late":"bye",
 "interrupts":[{"priority":1,"when":{"ask":"rule_read","key":"alarm","owner":"town","is":1},"to":"run"}]}
```

The alarm looks after every commit. Facts from outside the world, such as a distance in `rule_world`, change without one. Call `dialogue_sync` when such a change matters. It compares the offers and tests the interrupts at once. `dialogue_refresh` replaces all offers, and `dialogue_timeout` settles one deadline by hand and is `too_early` before it. None of them moves a deadline.

Do not put a running clock into the words of a menu, such as the seconds until closing time. Every new value is a new offer. The view has `ends_at` for a countdown. If it happens, the alarm renews such offers at most eight times in a second.

## What a player sees

| View | Content |
| --- | --- |
| `dialogue_view` (`session`, `culture`) | The own seat in one talk: `phase`, line, `options` with `locked` reasons, `ends_at`, `can_continue`, own `vote`, the own payment or service, `said`, revealed `roll`, `speakers`, `receipts` |
| `dialogue_votes` (`session`) | How many may vote and have voted. The `tally` only if the line has `shows_votes` |
| `dialogue_talks` | The talks in which the player has a seat, with membership and phase |
| `dialogue_lines` (`culture`) | Loose lines that wait to be played |
| `dialogue_history` (`session`, `culture`), `dialogue_replay` | Lines that this player has heard |

The votes stand apart, so that an answer of somebody else does not change the view on which you decide. `shows_votes` is refused for a menu in which somebody could see other options than the rest.

`UESGDialogueScreen` puts a talk on the screen, in Blueprint and in C++. It keeps the view open, reports each line and sends answers that follow from what is shown.

```cpp
// Client
Screen = UESGDialogueScreen::OpenDialogueScreen(Channel, TEXT("crossing"), TEXT("fr"));
Screen->OnNativeStarted.AddUObject(this, &UTalkWidget::ShowLine);
Screen->OnNativeStopped.AddUObject(this, &UTalkWidget::StopLine);
Screen->AnswerDialogue(EESGDialogueAnswer::Choose, 0);

// Host
Channel->NativePolicy.BindLambda([](const FString& Player, const FString& Scope, const FESGIntent& Intent)
{
    return UESGDialogueScreen::MakeDialoguePlan(Intent);
});
```

- `GetDialogue` returns the whole view with a name for every field: phase, lines, options with their captions and lock reasons, deadline, ballot, payment, service and receipt. `GetDialogueSecondsLeft` counts down to the deadline. Cultures can be written as the engine does, `fr-CA`. A widget may open its screen before the one that it replaces is closed.
- **On Line Started** gives the caption, the speaker and `Shows`. Load portrait, voice and camera from it. When an asset arrives, ask **Is Dialogue Line Current** with the `Occurrence` first. **On Line Stopped** ends everything of that line, also when a new body takes over the speaker. **On Line Changed** brings other words for the same line. The caption is always there, so a missing voice costs nothing.
- The plan on the host is `dialogue_answer`, which presses the button with this number on whatever the player sees. The [channel](GuestViews.md) compares the view inside the same transaction, so two guests can answer at the same moment and both count. Leave **Gameplay Needs Offer** true for these verbs.
- After a lost connection the player has a new controller. Ask `dialogue_talks` there for the seats that are still free, and open the screen again. The offers and the own ballot are the same as before.
- With an empty session the screen follows `dialogue_lines`. Playing, skipping and text speed belong to the client and change nothing. Report a heard line from the host with `dialogue_deliver`.

A player's own request may choose, continue, confirm, leave and return to a seat. It may start a dialogue with `"start_by":"players"`, and join with `join_by` `players`, or `listeners` as an observer. Then it can name one of the starts whose conditions hold, `args`, the `generation` of a speaker, its `id` where the dialogue leaves that open, and a `group` to which the player belongs, but no other members, version, policies or `seed`. Check in your policy that a character whose `id` you leave open really stands in front of the player. It may take only the roles in `open_roles` of the dialogue, and leave only as `left`. Everything else belongs to the host.

Projects that keep the exact position themselves can go on using [FESGDialogueHandle](../Source/ExtendedSQLDialogue/Public/ESGDialogueHandle.h): publish a view per player and resolve the selection against it.

## Saves and new versions

`rule_open` looks at every talk of a saved world before anybody plays. The [alarm](HostWork.md) runs it by itself.

- A talk with `"after_load":"end"` closes with the outcome `after_load` when another process opens the world. A payment on its way is settled first.
- A talk whose generator or dialogue is missing is held and reported. It goes on when the missing part is back at a later opening, also one that was held before its first line. Members who began another talk meanwhile come back as listeners.
- New definitions that are installed during play open the world again too. They end no talk and take nothing out of a queue.
- Talks of the earlier releases go on and are converted while they are used. Closed ones become small records.

An open talk of release 0.5 keeps its line, offers, ballots, deadline and payment. From then on it follows the present rules, and five of them are others than before:

- The offers of the others keep their number when somebody votes, joins or leaves. In 0.5 every offer got a new one.
- A button is closed while its payer is not here, and its owner gets a new offer. In 0.5 such a button ended the talk with `payer_unavailable`.
- After a no without `declined` the menu comes back, and the question to the payer stays when somebody else leaves. In 0.5 the talk ended with `declined` or `left`.
- Somebody who has left cannot read the talk any more, apart from the own receipts.
- The view of a line whose time is over shows no buttons.

`dialogue_restore` does the same for one talk by hand and wakes a talk that the host or a fault has held. Name the position and, for a generator of your own, `provider` and `provider_version`. `"compatible":false` holds a talk whose content is being repaired.

A graph that travelled inside the start can be renamed while the talk is open. Raise `graph_version` and map old names to new ones:

```json
{"do":"dialogue_restore","session":"trip","step":3,"service_revision":0,"graph_version":2,
 "node_map":{"review":"notice","back":"middle"},"text_map":{"fare":"price"},
 "speaker_map":{"agent":"pilot"},"memory_map":{"message":"intro"}}
```

For a published dialogue `graph_version` is the version to move to, with the same maps if names changed. If the present line says something else there, the new question appears and earlier ballots do not count for it. New names must be unused. Return addresses, visits, ballots, decks and heard lines follow, and counted memories keep their numbers under the new name, for everybody and not only in this talk. A map that does not fit is `invalid_migration` and changes nothing.

`rule_prune` with `"feature":"dialogue"` removes closed talks with their receipts and heard lines that are older than the given time. Memory stays.

## When something is wrong

Most mistakes are found when a dialogue is published: a missing target, a circle, a way that is too long, an unknown action, argument or question, an argument that is left out, a condition without a question, a number that is compared with nothing, a value that nobody sets, a wrong type, a text without English, a translation with other names, a misspelled field, a field that means nothing without another one. `dialogue_check` returns all of them at once, for an installed dialogue or for `nodes` that you send. It also names calls that do not fit the installed dialogue, and warns about missing captions of buttons, dialogues that are not installed yet, unknown names and limits whose holder nobody knows.

```json
{"do":"dialogue_check","nodes":{"start":{"type":"start","next":"hello"},
 "hello":{"type":"line","text":"hello","nxet":"bye","next":"bye"},"bye":{"type":"end"}}}
```

If a graph still cannot go on while it runs, the talk is held at the line where it stood, with nothing half done. A talk that meets this on its way to the first line is held before it, at step 0. The answer of `dialogue_start` then has the phase `suspended`. The members of a held talk are free. `dialogue_list` shows the host every open talk with position, members, deadline and, after such a fault, the `reason` and the `path` through the nodes. Repair the cause and call `dialogue_restore`, which goes on or begins again, or `dialogue_end` with `force`.

`{"do":"dialogue_why","session":"crossing","player":"bo"}` tells the host why a member may not answer and why each option is closed: `condition`, `unknown`, `cap`, `unknown_holder`, `payer`, `price`, `group` or `only`.

A page of `dialogue_advance` that fails is tried again after 2, 4, 8 seconds and so on. After eight times the talk is held with the reason.

## Reference

Every operation has a [typed node](TypedSteps.md) for Blueprint and C++.

| Operation | For | Purpose |
| --- | --- | --- |
| `dialogue_define`, `dialogue_texts`, `dialogue_rename`, `dialogue_forget`, `dialogue_check` | Host | Content |
| `dialogue_start`, `dialogue_join` | Host, players where the dialogue allows | Seats |
| `dialogue_answer`, `dialogue_choose`, `dialogue_continue`, `dialogue_confirm`, `dialogue_leave` | Members | Answers |
| `dialogue_dispatch`, `dialogue_resume`, `dialogue_reconcile` | Host | Services |
| `dialogue_advance`, `dialogue_timeout`, `dialogue_sync`, `dialogue_refresh` | Host | Time and changes |
| `dialogue_end`, `dialogue_suspend`, `dialogue_restore`, `dialogue_revoke`, `dialogue_transfer`, `dialogue_speaker` | Host | Control |
| `dialogue_say_line`, `dialogue_deliver`, `dialogue_remember` | Host | Loose lines, hearing, memory |
| `dialogue_times`, `dialogue_visited` | Conditions | Memory |
| `dialogue_list`, `dialogue_why`, `dialogue_memory` | Host | Questions |

Events of a talk carry `session`, `step` and `actor`, and if known the `dialogue` and the ID of its `speaker`. Mark the main one of several speakers with `"main":true`.

| Event | Written | Own fields |
| --- | --- | --- |
| `dialogue_started`, `dialogue_ended` | Once for each membership | `membership`, `subject` is the membership or the outcome |
| `dialogue_option_selected` | Once for each answer that was taken | `subject` is the option, `button` |
| `dialogue_completed` | For each credited player | `subject` is the outcome |
| `dialogue_rolled` | For each roll | `subject` is the node, `die`, `bonus`, `threshold`, `passed` |
| `dialogue_heard` | For each counted hearing | `subject` is the memory key, `occurrence`, `text`, `speaker_id` |
| `dialogue_revised`, `dialogue_suspended` | When offers changed by themselves, when a talk is held | `subject` is the node or the reason |
| `dialogue_line_dropped` | For each loose line that was not heard | `subject` is the key, `occurrence`, `reason` |

A quest that counts a meeting filters `dialogue_completed` by the outcome: `{"event":"dialogue_completed","filter":{"subject":"crossed","dialogue":"ferry"}}`. A rename is followed in the field `dialogue`, not inside a memory key such as `ferry/fare`. So filter heard lines by `dialogue` and `text`.

Limits: 512 nodes, 32 options, 256 variants and 64 actions per node, 32 words, 32 languages per text, 64 nodes per move, 8 open calls, 64 members, 128 waiting lines per player, 131,072 characters per request.

## Register a native graph generator

Add `ExtendedSQLDialogue` to the host module dependencies. Include `ESGDialogueProvider.h` and `Dom/JsonObject.h`. Register the factory on the game thread before opening sessions and retain the returned handle for shutdown.

```cpp
const FGuid Handle = FESGDialogueProvider::Register(
    TEXT("ferry"), 2, TEXT("boarding_rules"),
    [](const FJsonObject& Inputs) -> FString
    {
        FString Port;
        if (!Inputs.TryGetStringField(TEXT("port"), Port) || Port != TEXT("north")) return {};
        return TEXT(R"({"graph_version":3,"texts":{"welcome":{"en":"Board now"}},
          "nodes":{"start":{"type":"start","next":"show"},
                   "show":{"type":"line","text":"welcome","next":"done"},
                   "done":{"type":"end","outcome":"aboard"}}})");
    });
```

Check `Handle.IsValid()`. A second provider cannot claim a live ID. On shutdown call `FESGDialogueProvider::Unregister(TEXT("ferry"), Handle)` before unloading the host module. A stale handle cannot remove a replacement. Use a new provider version or contract ID when its semantics change.

Submit a trusted start request.

```json
{"do":"dialogue_start","session":"crossing","membership":"ticket",
 "generated":true,"provider":"ferry","provider_version":2,"generator_inputs":{"port":"north"}}
```

The factory receives a copy of `generator_inputs`. Keep the function deterministic, bounded and free of side effects. A candidate plan can be evaluated more than once. The returned JSON may contain `nodes`, `entry`, `graph_version` and `texts` only, within 131,072 TCHARs and 512 nodes. The caller owns membership, service policy and arguments. Supplying inline graph fields alongside `generated:true`, replacing the provider mid-call, recursive generation and guest creation are refused.

The save pins the compiled definition, generator ID, version, contract and owner of every action in the steps, also inside the branches of a list. Use registered native actions here. Custom plan aliases without a native owner cannot be pinned. Restore checks those bindings without invoking the factory or rerunning a paid step. A missing binding or owner change hides the prompt and prevents advancement and new delivery. A host attestation cannot bypass these checks. Reinstall the compatible bindings and submit a new `dialogue_restore` with the saved position. If a service was already dispatched, the host can still confirm the original dispatch or verify non-application while suspended. A confirmed receipt remains private to its settling membership. Only the restored session may advance.

## Tests

[Scenario files](Testing.md) under `Tests/Scenarios/dialogue` play every rule of this guide, also in a file that is closed and opened after each step. `UnrealExtendedSQLGameplay.Played.dialogue` runs them. Those that begin with `guide_` play the examples above as they are printed.

Native tests under `UnrealExtendedSQLGameplay.Dialogue` cover what needs C++: `OldSaves` and `OldClocks` start from rows of the earlier release, `Luck` throws dice that nobody can repeat, `FinishedTalks` looks at what three hundred finished talks leave behind, `LargestVote` lets 64 members choose among 32 buttons, `MemoryTravels` takes a character to another world and back, `Screen` lets two guests answer one offer through their channels, `ScreenLines` follows captions, bodies and replies, `GeneratedRecovery`, `GeneratedContract` and `LostSettlement` unload and replace a generator, `GuestReceipt` and `ControllerRebind` recover an answer on a new connection, `CatalogReplay` plays a private catalog.

## Private catalog replay

From the plugin directory run the following command with a trusted source folder and an external scratch path. The tool uses Python 3.9 or newer with SQLite. It executes the authored scripts in memory. It never opens a save.

```text
python -B Tools/narrative_fixture.py <catalog> <scratch>/Narrative.json
```

Keep both generated files private. `Narrative.audit.json` includes original text, source rows, identifiers, edge and node dispositions, grouped texts, configured answers, diagnostic rows and the source digest. `Narrative.json` contains the disposable replay cases. Neither file belongs in a build, a plugin or a commit. Treat the output as a review draft. Resolve broken references and review unbound lines before publishing any material.

Pass `-ESGNarrativeFixture=<scratch>/Narrative.json` to the isolated automation host and run `UnrealExtendedSQLGameplay.Dialogue.CatalogReplay` and [Quests.CatalogReplay](Quests.md#private-catalog-replay). Without this flag the tests report a skip. A supplied unreadable or malformed fixture fails the run.

The compiler orders conditioned links before fallbacks, then uses the authored target coordinates and numeric edge order. It converts question chips into comparisons against sampled host facts. Every tagged group of texts goes into the graph with its conditions, and the runtime chooses the most specific one that matches. The expected group is computed separately from the source. Each bound entry has a source-derived route, with extra routes for interruptible service moves. The native test follows the compiled graph through SQL, checks node visits, menus, captions and exits, reconnects a listener and recovers committed service replies. It records peak serialized host view size, SQL steps and reopen time. Unmapped quest checks are also exercised in isolation to prove they cannot silently route to a fallback.

Line libraries retain separate occurrence identities. Each bound line is scheduled, delivered and replayed. Every line group, including those under review, has a separate seeded shuffle test through its first refill. A successful shuffle grants no gameplay binding to an unused line.

The projection uses sampled state, English source strings with sample placeholder values, and synthetic service acknowledgements. The audit preserves alternate source wording, speaker data, lock reasons and spoken responses. Coverage measures selected paths and the text groups. It excludes external payment, full project vocabulary execution and live client transport.

## Live service recovery

Build the disposable [probe host](../Tests/PrepareHost.ps1) with Dialogue and Quests enabled. In the plugin directory, set the three PowerShell path variables to the engine folder, prepared project folder and a scratch folder.

```powershell
python -B Tests/ESGNarrativeProbe.py "$Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "$HostPath/ESQLProbe.uproject" "$Results/FerryListen" --mode listen --iris 1
python -B Tests/ESGNarrativeProbe.py "$Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "$HostPath/ESQLProbe.uproject" "$Results/FerryDedicated" --mode dedicated --iris 0
```

Each command needs a fresh result directory. The [driver](../Tests/ESGNarrativeProbe.py) uses loopback with 5% packet loss and 60 ms lag. A disposable host assigns the guest a test identity. The guest pins the world and epoch, sends an offered button selection and receives a public receipt. The host resolves the actual edge from its own dialogue handle and records a dispatch. A separate SQLite ticket office commits its receipt. The driver kills both Unreal processes before the office can acknowledge the ticket.

On reopening, the guest retries its original selection. The host recovers the reply without resolving the old edge, looks up the original dispatch, applies one debit and deliberately repeats settlement. Only the original passenger sees the ticket. A live continuation completes the conversation. A separate quest advance reads the completion event, updates the tracker and permits one completion cue. The guest returns to its local tracker.

Check `Results.json`. The pending world should have four commits, 19 gold and one reconciling dispatch. The recovered world should have eleven commits, 14 gold, a closed conversation and a completed quest. The driver verifies both databases with independent reads. This exercise uses one guest, synthetic identities, a host-side observer check and a disposable external adapter. A production integration must supply authentication and a durable dispatch sender with provider status lookup.

## Compare a dialogue trace

Pass a trusted starting snapshot and up to 256 ordered steps to [FESGDialogueTrace](../Source/ExtendedSQLDialogue/Public/ESGDialogueTrace.h). Supply the issuer and world milliseconds on each step. Include the speaker, roles, membership, arguments and seed in the ordinary start plan. A join or view step produces that participant’s projection. A refused action leaves the draft unchanged and records the failing step. Only the private draft changes. Neither a session nor a service dispatcher runs.

Set `bGuest` for a decision of a player's client, which then runs inside the limits of a player. Flag steps that depend on connected engine queries with `bNeedsEngine`. Offline playback stops before them with `engine_unavailable`. Named SQL reads require a live preview and stop in-memory replay with `sql_unavailable`. Use pure provider callbacks. Compare two runs with `FirstDifference` for the first changed acceptance, refusal, output or event. Keep the trace on the authority because one trace can include multiple private views.
