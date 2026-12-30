# UnrealExtendedMeta implementation plan

**One plugin for Meta mobile services and Meta Quest.** A project enables `UnrealExtendedMeta` once, configures it under **Project Settings → Extended Framework → Meta**, and chooses capabilities for each build. The same game can ship a phone app with App Events and a Quest build with platform services from one source tree.

**Status** — Planning only. All implementation and validation tasks are open. The baseline is [UEF main at 92fd13b](https://github.com/ElderDeveloper/UnrealExtendedFramework/tree/92fd13bc11c957eddd1d530867d30be84e7d29d4), targeting UE 5.8 and Foundation 1.6. Vendor versions, permissions and device support still need verification.

## Delivery order

Use `feature/unreal-extended-meta` as the integration branch. Keep each milestone reviewable on its own. Check a box when the change and its evidence are available. Record blocked features with a reason and a link to the relevant SDK or policy decision.

| Milestone | Depends on | What a developer can demonstrate |
|---|---|---|
| [A. Build profiles](#a-build-profiles) | Baseline | Package a phone and a headset build with separate SDKs |
| [B. Shared runtime](#b-shared-runtime) | A profile contract | Exercise both APIs in Editor with no vendor SDKs |
| [M1. Mobile events](#m1-mobile-events) | A mobile checks and B | Record one tutorial completion through Foundation and see one permitted event in Meta test tools |
| [Q1. Quest platform](#q1-quest-platform) | A Quest checks and B | Check ownership on a headset and unlock an achievement through Foundation |
| [R. Release checks](#r-release-checks) | B and each enabled milestone | Reproduce a build, check its contents and document supported combinations |
| [M2. Mobile identity and sharing](#m2-mobile-identity-and-sharing) | A mobile checks and B | Sign in and share from a user action with analytics disabled |
| [Q2. Quest social and commerce](#q2-quest-social-and-commerce) | Q1 | Join from an invitation and reconcile a sandbox purchase |
| [S. Server integration](#s-server-integration) | B and the relevant event or commerce contract | Verify purchases or send approved conversions on trusted infrastructure |
| [X. Optional integrations](#x-optional-integrations) | Relevant native profile | Evaluate ad placements and XR helpers separately |

**First beta** covers A, B, M1, Q1 and R. Start mobile and Quest work in parallel once the shared interfaces and profiles are stable. Agree on the purchase schema in Q2.4 before S2, then complete Q2.5. Run R again for each later capability. A blocked optional feature can stay disabled without delaying the other work.

## A. Build profiles

Use one `UnrealExtendedMeta/UnrealExtendedMeta.uplugin`. Require only `UnrealExtendedFoundation` from the suite. The existing [UnrealExtendedQuest](UnrealExtendedQuest/) authors gameplay quests and remains independent.

| Profile | Target | Included by design | Excluded by design |
|---|---|---|---|
| `Off` (default) | Editor, desktop game, unsupported targets | Portable types, settings, unavailable responses, development fakes in tests | All Meta native SDKs and startup hooks |
| `Mobile` | Android phone or iOS | Selected mobile capabilities and their dependencies | Quest Platform and XR libraries |
| `Quest` | Standalone Android headset | Quest Platform and explicitly selected Quest features | Facebook Login, mobile App Events and ad SDKs |
| `Server` | Dedicated server | Explicitly enabled server operations | Phone, headset and editor libraries |

Android alone cannot select the profile. The first release supports one native client profile per packaged target. Use separate switches for App Events, Login, Sharing, Ads, Quest Platform, XR helpers, purchase verification and Conversions API. Default optional switches to off. A runtime toggle may disable a packaged feature. It cannot add an SDK that the build excluded.

- [ ] **A1** Create the disabled-by-default descriptor in category `Extended`. Define a build profile and independent feature switches in Engine config. Resolve target overrides in UnrealBuildTool before dependency selection. Document two reproducible Android build commands using separate staging directories.
- [ ] **A2** Verify the [Meta developer documentation](https://developers.facebook.com/docs/) and [Horizon developer documentation](https://developers.meta.com/horizon/). Record SDK versions, links, review date, OS and toolchain minimums, data access requirements, distribution terms and supported UE builds. Pin tested artifacts with checksums and installation instructions.
- [ ] **A3** Build minimal Android and iOS mobile samples. Verify Android Gradle dependencies, manifest merging, activity callbacks, release shrinking, iOS framework embedding, signing, privacy manifests and URL handling. Check for duplicate dependencies with existing Firebase and engine integrations.
- [ ] **A4** Build a minimal Quest Platform sample on stock UE 5.8. Check vendor plugin requirements, ARM64 packaging, initialization and callback ownership. Document any fork or version requirement separately. Keep Link and PC VR outside standalone certification.
- [ ] **A5** Apply the same resolved profile to module dependencies, compile definitions, Android UPL, iOS packaging and runtime capabilities. Use separate Facebook and Horizon app IDs. Reject missing enabled dependencies, mismatched profiles and duplicate SDK owners with actionable build errors.
- [ ] **A6** Package Mobile → Quest → Mobile from one checkout. Inspect each artifact for native libraries, permissions, manifest providers, URL schemes, app IDs and startup hooks. Repeat with Off and no SDKs installed. Attach the resulting inclusion and exclusion report.

## B. Shared runtime

Keep Blueprint types and public C++ headers available in the Editor for every profile. Native adapters implement private SDK bindings behind portable interfaces. Register each adapter before the relevant game instance starts. Keep a single dependency direction from adapter to shared contract.

| Proposed module | Responsibility |
|---|---|
| `ExtendedMeta` | Portable types, settings, capabilities, subsystem lifecycle, analytics sink and Quest provider |
| `ExtendedMetaBlueprints` | Async actions and listener nodes using only portable types |
| `ExtendedMetaMobile` | Android JNI and iOS Objective-C++ bridges for selected mobile services |
| `ExtendedMetaQuest` | Horizon Platform requests, notifications and optional XR bridge |
| `ExtendedMetaServer` | Trusted backend operations, compiled only for the server target |
| `ExtendedMetaEditor` | Settings validation, Meta Doctor and cook checks |
| `ExtendedMetaTesting` | Uncooked automation, deterministic fakes and fixture data |

- [ ] **B1** Follow [suite conventions](ARCHITECTURE.md). Use the `EMeta` prefix, `EF_REQUIRE_FOUNDATION_VERSION(1, 6, "UnrealExtendedMeta")`, `UEFDeveloperSettings` and a direct `DeveloperSettings` dependency. Keep vendor headers out of public includes.
- [ ] **B2** Expose a capability query with separate states for excluded, misconfigured, initializing, ready and unavailable. Report runtime authorization and ownership independently. A disabled call returns a structured `FEFResult` without loading a native library.
- [ ] **B3** Assign one owner per process for each native SDK and its callback pump. Route requests by game instance, request ID and account generation. Handle pause, resume, account changes and shutdown without duplicate listeners or callbacks into destroyed objects.
- [ ] **B4** Use `TEFPendingCalls` on the game thread and `UEFAsyncActionBase` for Blueprint operations. Resolve each caller exactly once on success, failure, cancellation, timeout or teardown. Cancel outstanding calls before unregistering adapters. Ignore late native completions.
- [ ] **B5** Separate Facebook and Horizon identities, tokens, permissions and logout state. Use opaque typed IDs. Require explicit proof of both accounts before linking them. Never infer an account match from names or numeric IDs.
- [ ] **B6** Register sanitized state through `FEFServiceStatusRegistry` for `Extended.Status`. Publish typed `Extended.Meta.*` messages for state changes. Keep credentials, personal data, purchase proofs and private join details out of messages and logs.
- [ ] **B7** Supply fake mobile and Quest adapters. Run two simultaneous PIE instances with overlapping requests. Verify reversed completions, duplicate callbacks, unavailable services, cancellation, account switching and teardown.

## M1. Mobile events

Use the [Foundation analytics sink](UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Analytics/EFAnalyticsTypes.h) and [Firebase adapter](UnrealExtendedFirebase/Source/ExtendedFirebase/Private/EFBAnalyticsSinkSubsystem.cpp) as integration references. Gameplay continues to call `UEFAnalyticsSubsystem::RecordEvent` once. Meta reporting must work independently of Facebook Login.

- [ ] **M1.1** Configure native defaults before app startup. Disable automatic event logging, purchase capture and advertiser ID collection by default. Verify cold launch behavior before Unreal initializes, including Android manifest providers.
- [ ] **M1.2** Require Foundation collection permission and an explicit project decision for Meta measurement. Handle iOS App Tracking Transparency (ATT), age restrictions and regional requirements separately. Never infer advertising permission from a successful login or Foundation's default consent state.
- [ ] **M1.3** Register `IEFAnalyticsSink` as `MetaAppEvents` only when permitted. Honor `DisabledSinks`, `Flush` and `DiscardPending`. On revocation stop delivery, clear pending work under plugin control and apply vendor opt-out controls. Document any SDK queue limitations.
- [ ] **M1.4** Exclude events recorded before permission, including events still in a Foundation batch. Test the [consent and delivery order](UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSubsystem.cpp). Granting consent can flush held events before observers run. An unready sink can accumulate events. Use a per-session consent boundary and reject ambiguous records. Never forward the pre-consent debug delegate `OnEventRecorded`.
- [ ] **M1.5** Add an allowlist for event names and typed parameters. Map registration, tutorial completion, level completion, purchase and subscription only to verified vendor equivalents. Reject unknown fields, raw user IDs, free text, tokens and invalid amounts or currencies.
- [ ] **M1.6** Define one reporting owner per purchase. Map a confirmed transaction to a stable opaque event ID, value and ISO currency. Test retries, duplicate notifications and refunds. Keep entitlement grants separate from reporting.
- [ ] **M1.7** On Android and iOS, capture a consent-denied launch, grant, revoke, restart and re-grant. Verify zero prohibited events and one permitted tutorial event in test tools. Confirm Firebase still receives its own eligible events. Document campaign setup and attribution limits.

## Q1. Quest platform

Use [Foundation's platform provider](UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Platform/EFPlatformProvider.h) for shared store features. Keep ownership and protected operations in the Quest API so provider fallback can never authorize access.

- [ ] **Q1.1** Configure a Horizon test app, package signature, release channel, test accounts, achievement IDs, leaderboard IDs and minimum permitted data access. Document how to reproduce the setup without committing credentials.
- [ ] **Q1.2** Initialize the platform once, check entitlement and resolve the active user. Distinguish explicit denial, no user, timeout and transient service failure. Expose retry and reason to the game. Keep protected features closed until ownership succeeds. Recheck when the user changes.
- [ ] **Q1.3** Register a `UEFPlatformProviderSubsystem` named `MetaQuest` only for the enabled Quest profile. Call the base initializer first and base deinitializer last. Override `SupportsFeature` explicitly and use `IsFeatureAvailable` for current readiness. Return `FEFResult.Source = MetaQuest` for provider calls.
- [ ] **Q1.4** Implement achievement queries and unlocks using IDs already mapped by `UEFPlatformCatalog`. Validate progress against each supported achievement type. Reject unsupported conversions. Test a repeated unlock and a partial progress update where supported.
- [ ] **Q1.5** Implement score submission and paginated leaderboard queries. Verify 64-bit scores, ranking order, ties, range filters and restricted user fields. Leave generic Stats and CloudStorage unsupported until equivalent semantics are proven.
- [ ] **Q1.6** Test coexistence with Local and another online provider. Verify feature preferences, pending writes and account changes. Prevent a delayed write from reaching another user. Use explicit Quest calls when the destination must be guaranteed.
- [ ] **Q1.7** On a signed headset build verify allowed and denied accounts, offline startup, suspend and resume. Use existing Foundation Blueprint nodes to unlock an achievement and read back a submitted score. Repeat on a phone and confirm no Quest provider registers.

## M2. Mobile identity and sharing

- [ ] **M2.1** Validate supported Facebook Login flows per OS, including iOS Limited Login where applicable. Document credential types, nonce handling, review requirements and the minimum scopes for each operation.
- [ ] **M2.2** Implement user-initiated login, restore, logout, cancellation, expiry and permission revocation. Route callbacks to the originating request. Test cold and warm returns, missing native apps and interrupted flows with measurement disabled.
- [ ] **M2.3** Verify credentials on a trusted backend before binding accounts. Test the exact credential type against Firebase and PlayFab separately. Provide opt-in examples in the consuming game for supported flows. Preserve the guest account on conflict or cancellation.
- [ ] **M2.4** Add supported native share dialogs with validated links and media. Distinguish a dialog opening from a confirmed outcome. Restrict Graph API access to reviewed profile fields and document deletion and deauthorization handling.

## Q2. Quest social and commerce

- [ ] **Q2.1** Map supported presence fields to configured destinations and session IDs. Advertise Foundation Presence only when the mapping works. Clear presence on leave, user change and shutdown.
- [ ] **Q2.2** Support the invite panel, launch details and join notifications. Validate destinations and deduplicate cold-start and resume intents. Hand a typed join request to gameplay. Let the game's session service authorize and connect the player.
- [ ] **Q2.3** Test two accounts joining, declining, rejoining and opening stale or full sessions. Verify privacy restrictions and missing data access. Use [Shared Spaces](https://github.com/oculus-samples/Unreal-SharedSpaces) as a reference for separating platform invitations from transport.
- [ ] **Q2.4** Query product details and localized prices. Implement checkout, cancellation, owned-item queries and restoration for verified product types. Define durable, consumable and subscription behavior separately where supported.
- [ ] **Q2.5** With S2, reconcile a purchase after restart and record a single durable grant before acknowledging or consuming a consumable. Test duplicate requests, interrupted fulfillment, refunds and revoked ownership in a test environment. Keep Quest purchase data out of mobile measurement.

## S. Server integration

The game can implement these contracts on its own backend or use `ExtendedMetaServer` in a dedicated Unreal server. Keep platform operations and advertising operations separately authorized.

- [ ] **S1** Define authenticated requests, scoped credentials, rate limits and replay handling. Inject secrets from the host's secret manager. Exclude server code and credentials from all game and editor targets. Use Foundation HTTP with log-safe URLs and redacted errors.
- [ ] **S2** Validate the applicable user proof and purchase with the platform before granting goods. Bind the result to the expected app, user, SKU and transaction. Use a durable transaction ledger and atomic grant to survive retries and concurrent requests.
- [ ] **S3** Verify current Conversions API support for the app's data source and event types. Accept only eligible, consented events from trusted sources. Define event time, source, currency and allowed matching fields. Recheck consent before retries.
- [ ] **S4** Confirm deduplication behavior in test tools before enabling dual client and server delivery. Use a shared event name and ID only where supported. Otherwise select one delivery path. Test timeouts, throttling, invalid tokens, bounded retries, retention and deletion.
- [ ] **S5** Use `FEFScopedHttpMock` with sanitized fixtures for offline tests. Run opt-in sandbox tests for valid and invalid receipts and replayed events. Record separate results for commerce and conversions.

## X. Optional integrations

- [ ] **X1** Check Audience Network availability, account eligibility, supported bidding or mediation partners and child-directed restrictions. Decide whether the plugin needs a direct adapter or a documented integration with a mediation provider.
- [ ] **X2** If supported, isolate ad dependencies behind a mobile build switch. Start with rewarded and interstitial test placements. Validate load failure, no fill, close, backgrounding and exactly one verified reward. Evaluate banner and native formats separately.
- [ ] **X3** Evaluate Meta XR and OpenXR support for hand tracking, passthrough, scene access and spatial anchors. Identify gaps in existing Unreal APIs before adding wrappers. Keep any helpers inside the same descriptor and independently selectable from Quest Platform.
- [ ] **X4** Test permissions denied, unsupported hardware, tracking loss and session recovery on real devices. Confirm the platform-only profile still works without the optional XR helpers. Compare engine and fork requirements with [Discover](https://github.com/oculus-samples/Unreal-Discover).

## R. Release checks

Run these checks for every release candidate. Capture the commit, engine build, SDK versions, target, configuration, device and OS, commands, redacted evidence and any skipped checks. A passing Editor run covers only the behavior exercised there.

- [ ] **R1** Register Meta Doctor from `ExtendedMetaEditor` via `FEFEditorMenu`. Link `ExtendedFoundationEditor` privately. Validate selected profile, native dependencies, app IDs, package identifiers, callback schemes and incompatible plugins. Provide a fix for each error. Unregister menus on shutdown.
- [ ] **R2** Add cook and CI checks for server secrets, test IDs, debug flags, unexpected permissions and disabled SDK artifacts. Scan the final package as well as config files. Use dummy sentinel credentials to prove the checks catch leaks.
- [ ] **R3** Run offline automation in a consuming project under `UnrealExtendedMeta.` with fake adapters. Include negative cases for each enabled milestone. Treat absent tests, failures and unexpected skips as incomplete evidence.

```text
UnrealEditor-Cmd.exe YourProject.uproject -ExecCmds="Automation RunTests UnrealExtendedMeta" -unattended -nop4 -NullRHI -TestExit="Automation Test Queue Empty"
```

- [ ] **R4** Build Editor, Development and Shipping configurations where applicable. Use a separate development-only device test flow for native callbacks and confirm all test hooks are absent from Shipping. Record results in the matrix below.
- [ ] **R5** Ship setup guides for each supported profile, one minimal Blueprint example per client, C++ equivalents, SDK update and rollback steps, platform dashboard setup, privacy disclosures and a troubleshooting guide. Update suite counts and dependencies in [README](README.md) and [architecture](ARCHITECTURE.md) after the modules exist.
- [ ] **R6** Review failures against the advertised support matrix. Disable unverified optional switches, document unsupported combinations and link the evidence for each supported build. Verify that disabling the plugin leaves other Foundation providers operational.

| Required evidence | Pass condition | Result / evidence |
|---|---|---|
| Off, desktop Editor and packaged game | No vendor SDK required, Blueprint assets load, unavailable calls finish once | Pending |
| Android phone | Signed build, correct manifest, consent transitions and one test event | Pending |
| iOS device | Signed build, privacy configuration, tracking choices and one test event | Pending |
| Standalone Quest | Signed channel build, ownership checks, platform readback, no mobile SDKs | Pending |
| Mixed-provider project | Firebase reporting, store routing and account isolation verified | Pending |
| Server, when enabled | Mock and sandbox checks pass, no server secrets in client artifacts | Pending |
| Optional features, when enabled | Named device or sandbox scenario passes for each advertised capability | Pending |
