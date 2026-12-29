# Extend Rules from data

A trusted host can declare a typed question or action in a Rules plan. It persists in that scope and can call enabled providers and previously declared versions. Use a stable `custom_` prefix with a positive version. Versions are immutable. Install a successor under a new number and keep existing callers on their original version until they migrate.

## Install a question and an action

```json
{"do":[
  {"do":"rule_define","name":"custom_rich","version":1,
   "params":{"who":"id","price":"int"},
   "condition":{"ask":"rule_fact","owner":"$who","key":"gold","at_least":"$price"}},
  {"do":"rule_define","name":"custom_bounty","version":1,
   "params":{"who":"id","coins":"int"},
   "actions":[
     {"do":"rule_change","owner":"$who","key":"gold","amount":"$coins"},
     {"when":{"ask":"custom_rich","version":1,"who":"$who","price":3},
      "then":[{"do":"rule_fact","owner":"$who","key":"unlocked","value":1}]}
   ]}
]}
```

Call the action with a new request. The question sees the credit in the same plan.

```json
{"do":"custom_bounty","version":1,"who":"bo","coins":3}
```

Use the following condition with **Ask Gameplay Rule** for a single answer or **Watch Gameplay Rule** to subscribe on the host. The profile must track `rule_scope` for a watch. The first answer reflects the current snapshot, then a publication affecting this scope requests a fresh read. The answer contains `Known`, `Pass` and the committed scope revision. Unknown cannot authorize a payment. Cancel using the Async Task pin when leaving the screen. Closing the SQL session or losing its world context also detaches the subscription.

```json
{"ask":"custom_rich","version":1,"who":"bo","price":3}
```

## Contract

- Every parameter is required. Choose `id`, `int`, `number`, `bool` or `text`. IDs use flat SQL names. Text accepts up to 1,024 characters. Use whole-value placeholders such as `"$coins"`. The type survives substitution. Start a literal dollar value with `$$`.
- Each definition has a `condition`, `actions` or both. With both the condition is asked before the actions, which are refused with `not_now` if it does not hold, and it can be asked alone. Calls use the corresponding `ask` or `do`. A plan that names no `version` gets the newest one. A definition that calls another one always names it.
- `"replace":true` keeps the newest version alone, for a name that nobody calls by its version. `"remove":true` takes the name away. Providers and custom dependencies must exist before the dependent definition. Parameter slots cannot select a provider or version.
- Definitions are limited to 32 parameters, 64 top-level actions and 1,024 JSON values in the body. Expanded actions and questions share the caller's recursion and action limits. A failed step rolls back the surrounding plan. Unknown versions and missing handlers fail closed.
- Keep definitions, permissions and argument binding on the host. A client should request an authorized intent. The host chooses the action and verifies all targets and limits.
- `"@issuer"` in a definition stands for whoever calls the action or asks the question, never for the host who installed it.

See `UnrealExtendedSQLGameplay.Rules.Extensions` for typed binding, version checks, dependency rejection and rollback. `UnrealExtendedSQLGameplay.Rules.Watch` covers read-only answers and cancellation during delivery.

## Ask the host about the world

Implement the **ESG World Source** interface on a host actor. Its **Read Gameplay Fact** event receives a name, version, scope, authenticated issuer and target. Return **Known** and a finite numeric value. Resolve the target through an allowlist. Return an unknown sample when the target is missing or the viewer lacks access.

Call **Bind Gameplay Fact** with the open profile, `distance`, version 2 and the actor. Keep its GUID and call **Unbind Gameplay Fact** at the end of that actor's lifetime. The session rejects duplicate registrations and releases all bindings on close. C++ providers use [UESGWorldFacts::Register](../Source/ExtendedSQLRules/Public/ESGWorldFacts.h) and `Remove`. A callback runs synchronously on the game thread. Keep it side-effect free. A retry or preview may call it again. An already recorded result bypasses the callback.

```json
{"all":[
  {"ask":"rule_now","at_least":200},
  {"ask":"rule_world","name":"distance","version":2,"target":"forge","at_most":300}
]}
```

The answer is about whoever sends the plan. The host asks for somebody else with `player`, for example in the steps that a trigger runs for a whole crew: `{"ask":"rule_world","name":"near","version":1,"target":"old_pier","player":"bo","is":1}`.

`rule_found` asks who or what is there. The answer of the level holds everybody who comes into question in `Found`, each with `Id`, `Distance` and a `Generation`, which is another one for every actor that takes this ID. The question sorts them by distance and keeps to `range` and `count`:

```json
{"ask":"rule_found","name":"allies","version":1,"target":"ada","range":8,"count":3,"at_least":1}
```

`found` lists them, and `value` is how many there are. The [actions](DynamicActions.md) of the Gameplay editor find their targets with it.

`rule_now` reads integer world milliseconds. A watch with a live question refreshes after each 100 ms of simulation time. Call **Refresh Gameplay Rule** on its async task for an earlier update or a change while paused. Multiple calls share one pending read. A changed answer can arrive at the same SQL revision. Unchanged answers at that revision are suppressed. The watch never authorizes a later action by itself. Recheck the condition on the host when accepting the intent.

## Check authored calls and find references

From the plugin directory, call `python -B Tools/gameplay.py audit C:/MyProject/Database/trial C:/MyProject/orders.json`. The profile must be a checked source installation. This example uses two rows in the same scope and one declared world input.

```json
{
  "world_facts":[{"name":"distance","version":2}],
  "rows":[
    {"id":"install","scope":"town","runs_on":"server","plan":{
      "do":"rule_define","name":"custom_price","version":1,"params":{"cost":"int"},
      "actions":[{"do":"rule_change","key":"coins","amount":"$cost"}]
    }},
    {"id":"purchase","scope":"town","runs_on":"server","plan":{
      "when":{"ask":"rule_world","name":"distance","version":2,"target":"forge","at_most":300},
      "do":[{"do":"custom_price","version":1,"cost":-5},{"do":"item_give","item":"ore","to":"bag"}]
    }}
  ]
}
```

Add a top-level field such as `"references":{"item":["ore","ring"]}` to check literal item IDs in every branch. Each supplied list defines the allowed IDs for that field. Leave runtime-only references out of the lists. The checker validates condition depth, list sizes, both branch arms and computed thresholds without evaluating the condition.

The report maps names to use sites, including `purchase.plan.do[0].do` for `custom_price`. The checker requires each custom definition in its own earlier row in the same scope. It checks the installed operation names, the declared arguments of every operation with their types, allowed question set, host authority, extension argument types and declared live provider versions. `unknown_events` lists events that a trigger waits for although no feature reports them and no row emits them. It never executes a project or writes a world. The reference index covers named calls and common reference fields. Actual ownership, project content, expanded cost and availability must still be validated in Unreal. A [scenario file](Testing.md) does that without C++.

## Show a decision to one viewer

On the authority, call **Watch Gameplay Rule For Viewer** with a condition and an array of approved JSON question strings. Authenticate the viewer first. The host must construct both the condition and grants. Each entry approves one exact question, including owner, field, type, bound and comparison. JSON key order does not matter. For example, a gate may accept a key or the absence of exhaustion.

```json
{"any":[
  {"ask":"rule_read","key":"key","is":1},
  {"not":{"ask":"rule_read","key":"exhaustion","at_least":1}}
]}
```

Grant only `{"ask":"rule_read","key":"key","is":1}`. A key proves the answer true. Without a key, exhaustion stays unknown and negating it still gives unknown. A computed threshold needs permission for its right-hand question too. A custom question needs permission for its call and the expanded observations. Hidden providers are skipped.

Use **Set Gameplay Visibility** to replace all approvals. An empty or malformed list withdraws every approval. Changes during a callback invalidate its result. The public revision counts changes to the visible answer and starts at one. Mutating a secret cannot advance that counter on its own. The [visibility test](../Source/ExtendedSQLRules/Private/ESGVisibilityTests.cpp) exercises a hidden negative condition, a computed threshold and revocation during sampling.

Keep the watch on the server. Send only the known/pass flags and the viewer's answer counter to the client, for example with **Show Gameplay View** on the [player's channel](GuestViews.md). Clear previously shown decisions immediately on revocation and cancel the watch on logout or a change of identity. Read errors remain host diagnostics. A projected answer conveys no right to act.

## Check viewer coverage before publication

Run `python -B Tools/gameplay.py stage C:/MyProject/Content rules --id trial --plans C:/MyProject/orders.json` to check the plans against the selected features before writing a generated catalog. The document stays with the host. Use the standalone `audit` command above to inspect it without staging.

Add a `viewer` to a row whose plan has a `when` condition. For example, this host can tell Ada whether she has a badge. It cannot tell her whether she has a debt.

```json
{"rows":[
  {"id":"access","scope":"town","runs_on":"server",
   "plan":{"do":"rule_evaluate","when":{"any":[
     {"ask":"rule_read","key":"badge","at_least":1},
     {"not":{"ask":"rule_read","key":"debt","at_least":1}}
   ]}},
   "viewer":{"issuer":"ada","grants":[{"ask":"rule_read","key":"badge","at_least":1}]}}
]}
```

The report lists `access.plan.when.any[1].not` under `viewers.access.gaps`. A badge may still prove the condition true. Set `require_complete` to true inside `viewer` if publication must fail whenever any observation is unavailable. Use separate rows for different visibility policies. Check each guest-facing condition this way. A row without a viewer is checked as a server plan.

The checker expands custom calls with their typed arguments and checks both sides of computed comparisons. It reports gaps by path and reason, rejects duplicate or unrelated approvals and limits a policy to 128 grants and 131,072 UTF-16 units. Expansion stops after 128 nodes or 16 levels. Another holder's private totals, effect calculations and pending children cannot be approved this way. An SQL scalar sampled for a transaction is also unavailable to a standalone watch.

A complete report means the declared observations have matching approvals and passed the static checks. The host still authenticates the viewer, constructs the grants and evaluates the current provider policies. Missing data, changing permissions or live provider failure can still produce an unknown answer. Never generate grants from an audit report.

Declare each [event type](Rules.md#count-events-after-the-history-window-moves) in its own unconditional row, in publication order in the same scope. A definition in an uncalled action or a branch does not establish a contract. Parameterized definitions have the same 1,024-value and 32-level limits as the runtime. The checker validates event units, versions, subject selection, credit policy and the fields and size of a note. It treats the note payload as typed data. The saved sequence and the current issuer determine coverage and authority at runtime.
