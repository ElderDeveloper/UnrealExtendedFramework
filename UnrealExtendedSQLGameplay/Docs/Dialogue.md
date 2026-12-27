# Dialogue · runtime contract 3

Enable `dialogue` with `rules`. Each host-authored graph is copied into a durable session. The authenticated issuer starts as leader. Use `dialogue_view` to rebuild a member's current prompt, including the exact step and offer required for a response.

## A two-person crossing

Submit each object as a separate Rules request. Start as Ada. The two responses come from Ada and Bo respectively.

```json
{"do":"dialogue_start","session":"crossing","membership":"a","members":[{"player":"bo","membership":"b"}],
 "nodes":{
  "start":{"type":"start","next":"fare"},
  "fare":{"type":"line","text":"fare_prompt","decides":"vote","timeout":10000,"options":["buy","walk"],"late":"shore"},
  "buy":{"type":"option","button":"take_ferry","next":"trade"},
  "walk":{"type":"option","button":"go_around","next":"shore"},
  "trade":{"type":"step","service":"shop","operation":"ticket","next":"ferry"},
  "ferry":{"type":"end","outcome":"crossed","complete":true},
  "shore":{"type":"end","outcome":"walked"}
 }}
```

```json
{"do":"dialogue_choose","session":"crossing","membership":"a","step":2,"offer":1,"edge":"buy"}
```

```json
{"do":"dialogue_choose","session":"crossing","membership":"b","step":2,"offer":1,"edge":"walk"}
```

A tied vote takes the leader's ballot. At step 4 the service owns pricing, confirmation and settlement. The host can submit the verified payment and the following resume in one plan. An external provider must resolve an uncertain payment before resuming.

```json
{"do":"dialogue_resume","session":"crossing","step":4,"offer":1,"service_revision":1,
 "service":"shop","operation":"ticket","receipt":"paid_once"}
```

Only the leader can acknowledge the settled receipt, using `dialogue_continue` with the same session, membership, step, offer and service revision. Acknowledging performs no payment.

### An uncertain external payment

Set `"external":true` on a service step. The host records a unique dispatch alongside its durable outbox request before contacting the provider.

```json
{"do":"dialogue_dispatch","session":"crossing","step":4,"offer":1,"service_revision":1,
 "service":"shop","operation":"ticket","dispatch":"ticket_request"}
```

The session enters `reconciling`. Transfers and controller departures are blocked until the service owner confirms the outcome. If the exchange succeeded, use `dialogue_resume` with the same dispatch and the authoritative receipt. A lost acknowledgement retries the identical request key. A new request cannot repeat settlement.

Only after the provider verifies that the original operation had no effect may the host release the dispatch.

```json
{"do":"dialogue_reconcile","session":"crossing","step":4,"offer":1,"service_revision":1,
 "service":"shop","operation":"ticket","dispatch":"ticket_request","not_applied":true}
```

The service revision and offer each advance once. Read the new view before dispatching again or transferring control. A transfer advances both again. A dispatch ID is single-use within its session. A direct service step before any prompt starts with offer 0. After successful settlement the controller can reopen the receipt in `dialogue_view`, acknowledge it once and read it after the conversation closes. The receipt is bound to the original settling membership. The service owner remains responsible for provider checks, durable dispatch, reconciliation and payment.

## Personal consent

For an internal Rules payment, place `"price":{"payer":"bo","key":"gold","amount":5}` on the winning option. Resolve the payer to a trusted participant when the host creates the graph. The chosen option enters `confirming` with a fresh offer. A deadline may select a proposal. It cannot authorize a debit. Only Bo sees the button, currency and amount. Bo can recover the proposal by joining again with the same membership.

```json
{"do":"dialogue_confirm","session":"crossing","membership":"b","step":2,"offer":2,"accept":true}
```

Confirmation rechecks the option for the payer, debits their Rules balance and runs the option's next steps in one transaction. A failed plan keeps the original prompt and funds. Declining or a departure closes the proposal. A material change requires host refresh. Use a separate service for a dynamically repriced offer or asynchronous settlement. Host-authored step actions have full authority, so keep personal debits in the priced option or an independently authorized service. A payment made by that option must never be repeated by a step or service.

`UnrealExtendedSQLGameplay.Dialogue.PrivateFare` exercises three voters, a listener joining late, a revoked ballot, a rejected old offer, private terms, a forged approval and payment replay after reopening the SQL profile.

## Graph and authority

- `start` and `option` have a `next`. Lines present an ordered `options` list of option IDs or wait for Continue to `next`. Use a distinct option ID per button. Text and button IDs are localization keys. A `variants` array contains distinct keys and draws without replacement. Seed, remaining keys and the previous draw survive reconnect. With at least two choices the first key after a refill differs from the previous one. This also applies to ambient lines. For saves from before previous-draw tracking the guarantee begins on the next draw.
- `check` reads a numeric Rules `guard` with `key`, optional `owner`, `min` and `max`. `roll` compares a d20 plus `bonus` against `threshold`. Both select `yes` or `no`. Each roll records the die, step, modifier, threshold and result in private history. `save_as` optionally stores the die in a local. Only a terminal end with `complete` emits `dialogue_completed`.
- A `step` can submit `actions` or hand control to a `service`. Use a numeric guard or a Rules `when` and `refused` for a checked business alternative. For ordinary unit items, `{"ask":"item_room","item":"ticket","to":"bag","at_least":1}` checks physical capacity. A false result can offer storage. Unknown capacity or a failed grant aborts the whole move. The graph accepts up to 512 nodes, 32 options per line, 64 automatic hops per move and eight saved return frames.
- `dialogue_join` admits a new membership, initially listening. `observer` never votes. `dialogue_leave` revokes membership. `dialogue_transfer` takes `to`, advances the offer and fences a pending service. `leader`, `anyone` and `vote` decisions reevaluate option `only` and `guard` fields. A new foreground admission is rejected while the player holds another one.
- Supply the exact step and offer to `dialogue_refresh` after a material host change. It invalidates ballots and preserves the original deadline. `dialogue_timeout` resolves at or after expiry. `interrupt` with a guard precedes normal input. `empty` and `late` route unavailable menus and unanswered deadlines.
- `dialogue_say_line` stages `occurrence`, `listener`, `text`, optional memory `key`, `cooldown` and `cap`. Only an authoritative `dialogue_deliver` with the same occurrence and listener records a hearing. `dialogue_times` reads that listener's count. `dialogue_visited` checks a node for a session member.

### Calls, local values and priority

A call saves its caller's locals and continuation. The callee accepts exactly its declared input names and types. Each return restores the saved frame, merges only the declared results and resumes at `next`. Supported types are `integer`, `id` and `bool`. A local reference can supply a direct call argument, return value, word or command field. A mismatched return aborts the move. Old saves using a string continuation still resume.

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

A check with `tests` takes its first passing route in ascending numeric priority, then falls back to `no`. A waiting line can declare ordered `interrupts` in the same format. Each route has a distinct integer `priority`, a `to` destination and a `when` condition. Use a typed local comparison or a Rules condition evaluated for the controller. Unknown results abort the move. Compilation rejects tied priorities, missing destinations, unreachable nodes, mixed menus, automatic cycles and cycles through empty-menu fallbacks. A line waiting for a response can return to an earlier page.

### Speech, delivery and replay

Bind a trusted `role` per member. A line may override its text and words for a role with `"by_role":{"payer":{"text":"terms","words":{"gold":{"key":"gold"}}}}`. Words accept integer and ID literals, local values or a Rules fact with an optional owner. The default fact owner is the listener. The selected text, speaker and arguments freeze per member. With a `texts` catalog each selected key needs an English fallback. Every translation must use the same named arguments. Supply a flat culture ID such as `fr` on view, join or replay. The response includes `localized` plus the original text key and approved words. Clients can use those values for language-specific number and plural formatting.

For a foreground delivery, supply `session`, `step`, `membership` and `listener` to `dialogue_deliver`. The session must still be waiting on that line. An optional line `memory` key groups variants for the listener's cap and cooldown. A hearing counts once per membership and step. For ambient variants supply `key`, `variants`, optional `seed` and a unique `occurrence`. The shuffle deck persists per listener and key. An undelivered cue consumes no hearing quota.

```json
{"do":"dialogue_replay","session":"quote","step":3,"membership":"a","culture":"fr"}
```

Replay requires the authenticated listener's existing delivery. Ambient replay uses the occurrence ID instead of session coordinates. Changing culture uses the archived translation and original words without reading current balances or drawing another variant.

### Watching decisions

Watch `dialogue_view` through the Rules watch interface and subscribe the host to relevant external updates. A changed menu returns `needs_refresh` and withholds obsolete choices. Send `dialogue_sync` with the current step, offer and service revision to publish changed menus. It invalidates affected ballots, preserves unaffected votes and leaves the offer unchanged when the available answers are identical. The issuer sees only their own ballot. An answer racing a changed menu fails with `stale_offer`. Use `dialogue_refresh` for a material change in words or meaning. It freezes the new words and invalidates every ballot. Neither operation extends the deadline. An ordered interrupt precedes expiry, and input at or after expiry cannot select a normal answer.

## Resume a save

Set `after_load` on `dialogue_start` to `continue` (default) or `end`. The graph, arguments, frames, current speech, decisions, deadlines and random state are persisted. For an inline definition generated outside the plugin, the host may declare a stable `provider` ID and positive `provider_version`. It must attest to both on every restore. Registered native generators are checked automatically.

Before accepting requests again, submit `dialogue_restore` for each affected session with the saved step, offer and service revision. The host must supply 0 for the service revision before the first service. Keep the same request key on retry.

```json
{"do":"dialogue_restore","session":"trip","step":6,"offer":1,"service_revision":0,
 "provider":"generator","provider_version":2,"graph_version":2,
 "node_map":{"review":"notice","back":"middle","sold":"charge"},
 "text_map":{"fare":"price"},"speaker_map":{"agent":"pilot"},"memory_map":{"message":"intro"}}
```

- Omit the maps to continue on the saved definition. A missing or mismatched provider suspends the session. The host can explicitly suspend a graph awaiting repair with `compatible:false`. A suspended view exposes no prompt or choices. Submit a new restore request with the correct provider and compatible content to resume.
- The host rechecks the saved graph and the call stack. An invalid graph, unsupported phase, bad return address, malformed local or changed return signature suspends the conversation with `invalid_frame`. New frames record the call node so a continuation redirected to a different valid node is detectable. Older frames without this field are checked against what was recorded. Correct damaged saves through the host's import or recovery path before retrying.
- For a rename, increase `graph_version` from its saved value (default 1). Each mapping must use fresh, distinct destination IDs. The transform updates the pinned graph, nested calls and continuations, visits, rolls, decks, votes, frozen speech, hearing keys and delivered captions. Hearing aliases preserve earlier caps and cooldowns across sessions in the same scope. Action payloads and opaque local values are unchanged. A rejected transform rolls back. Keep incompatible sessions suspended during repair. A successful migration increments the offer and preserves the absolute deadline.
- Under `end` the host closes the session without walking the success branch. For an external operation awaiting reconciliation, the reply has `reconcile:true`. Resolve that dispatch first. The result closes the session and retains a confirmed payment receipt. Restore never reissues a payment.
- Use host-only `dialogue_revoke` with the same position fields plus `player` and `membership` to remove access. This ends the conversation for the group after any pending reconciliation. The revoked member loses access to the view and delivered dialogue captions. Revoking access to an already closed conversation emits no second close event.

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

The save pins the compiled definition, generator ID, version, contract and owner of every direct `step.actions` verb. Use registered native actions here. Custom plan aliases without a native owner cannot be pinned. Restore checks those bindings without invoking the factory or rerunning a paid step. A missing binding or owner change hides the prompt and prevents advancement and new delivery. A host attestation cannot bypass these checks. Reinstall the compatible bindings and submit a new `dialogue_restore` with the saved position. If a service was already dispatched, the host can still confirm the original dispatch or verify non-application while suspended. A confirmed receipt remains private to its settling membership. Only the restored session may advance.

## Guest selections

Use one server-side `FESGDialogueHandle` from `ESGDialogueHandle.h` per authorized offer and viewer. Call `Publish(Scope, Player, Revision, View)` with the authoritative scope revision and the same player's current `dialogue_view` output. Bind the controller through `UESGIntentComponent`. Inside the component's native policy return `Handle.Resolve(Scope, Player, Intent)` using the authenticated values. Keep the binding alive only while authorized and reset it on revocation or travel.

The intent targets the session ID with version 1 and the published scope revision. Use `dialogue_choose` with the zero-based visible option index, `dialogue_confirm` with 0 for decline or 1 for consent, or `dialogue_continue` and `dialogue_leave` with 0. The handle resolves the membership, step, offer, service revision and actual edge from the published view. The transaction checks the position and eligibility again. It rejects host-only moves through a resolved intent.

A reconnect can use the existing membership to rebuild the offer on the host. A retry keeps the original intent and request ID. Receipt lookup precedes resolution, so a lost reply survives invalidating the previous controller. Changing the payload conflicts. After `PruneGuestReceipt`, the host retains the outcome without the private response. Disclose only authorized result fields even on replay.

## Integration boundaries

The host controls graph publication, participant identities, role binding, interruption notifications and scheduling. Filter outputs for audience and keep host history, definitions, membership lists and service inputs private. Project integration owns speaker generation tracking, physical playback, locale-aware grammar, external service adapters, provider attestation and changes to graph semantics. The identifier transform preserves the saved graph. Only a trusted host plan may stage or deliver a line. When provided, the speech request's `scope` must match the authenticated world.

Run `UnrealExtendedSQLGameplay.Dialogue` for the vote, service transfer, stale reply, receipt, ambient delivery, automatic cycle and deadline cases. [Expedition](Expedition.md) links a briefing to an effect and a scenario.

Durable tests include `CalledScenes`, `InvalidScenes`, `FrozenSpeech`, `AmbientShuffle`, `SelectiveRefresh`, `DeadlineRace`, `NonLeaderTie`, `UncertainHandoff`, `GuardedRefusal` and `FullInventory`. The last test exercises actual container capacity when Items is loaded.

`StackMigration` tests an inline graph suspended inside two calls and restored with renamed continuations and memory. `ReconcileOnLoad` covers ending after a pending payment. `ReconnectVote` restores a ballot and revokes access. `GuestReceipt` uses the native handle, a managed world, the host intent resolver and a pruned receipt across database reopens.

`GeneratedRecovery` unloads and re-registers a native generator across SQL reopens, changes its version and contract, migrates a nested call and checks the original caption and single charge. `GeneratedContract` replaces an action owner, unloads a factory inside its callback and refuses invalid generated content. `LostSettlement` resolves an in-flight payment while the factory is missing and checks the private receipt after restart. `FrameIntegrity` imports a bad return address, suspends on restore, repairs it and completes the original branch.

`ControllerRebind` opens a second server-side handle after a database reopen. It checks the guest's private text, rejects a borrowed seat, stale in-flight input and hidden selections, then finishes once and retrieves the receipt after both handles are gone. `DeckRecovery` renames the graph and both variant keys at a refill, reopens the database and checks eight more responses. Live network devices and real service integration need a separate project playthrough.

## Private catalog replay

From the plugin directory run the following command with a trusted source folder and an external scratch path. The tool uses Python 3.9 or newer with SQLite. It executes the authored scripts in memory. It never opens a save.

```text
python -B Tools/narrative_fixture.py <catalog> <scratch>/Narrative.json
```

Keep both generated files private. `Narrative.audit.json` includes original text, source rows, identifiers, edge and node dispositions, grouped texts, configured answers, diagnostic rows and the source digest. `Narrative.json` contains the disposable replay cases. Neither file belongs in a build, a plugin or a commit. Treat the output as a review draft. Resolve broken references and review unbound lines before publishing any material.

Pass `-ESGNarrativeFixture=<scratch>/Narrative.json` to the isolated automation host and run `UnrealExtendedSQLGameplay.Dialogue.CatalogReplay` and [Quests.CatalogReplay](Quests.md#private-catalog-replay). Without this flag the tests report a skip. A supplied unreadable or malformed fixture fails the run.

The compiler orders conditioned links before fallbacks, then uses the authored target coordinates and numeric edge order. It converts question chips into comparisons against sampled host facts. Spoken candidates come from the most specific matching group in stable source order. Each bound entry has a source-derived route, with extra routes for interruptible service moves. The native test follows the compiled graph through SQL, checks node visits, menus, captions and exits, reconnects a listener and recovers committed service replies. It records peak serialized host view size, SQL steps and reopen time. Unmapped quest checks are also exercised in isolation to prove they cannot silently route to a fallback.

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

Flag steps that depend on connected engine queries with `bNeedsEngine`. Offline playback stops before them with `engine_unavailable`. Named SQL reads require a live preview and stop in-memory replay with `sql_unavailable`. Use pure provider callbacks. Compare two runs with `FirstDifference` for the first changed acceptance, refusal, output or event. Keep the trace on the authority because one trace can include multiple private views.
