# Google Play, Apple and Xbox implementation plan

Add three independently installable providers to the [Foundation platform layer](../README.md#platform-layer). A game should be able to unlock `FirstVictory`, submit a score and sync a save through the same Blueprint graph on Android, iOS and Xbox PC. Each store keeps its own account, permissions, user interface and purchase history.

**Planning baseline** · [main at 95ab77d6](https://github.com/ElderDeveloper/UnrealExtendedFramework/tree/95ab77d6da9d42e25dd4dfee5165aeed515ee7fc) · Foundation 1.15.0 · UE 5.9 first · UE 5.8 compatibility pass

[Shared work](#shared-work) · [Google Play](#google-play) · [Apple](#apple) · [Xbox](#xbox) · [Commerce](#commerce) · [Verification](#verification) · [Release](#release)

All boxes start open. Check a task when its acceptance condition passes and attach a commit, test result or redacted evidence link. A device or account requirement stays open until exercised. The suite's earlier UE 5.9 compilation covers the existing plugins only.

## Delivery sequence

| Milestone | Deliverable | Depends on |
|---|---|---|
| M0 | Evidence of which UE interfaces work on each target, with a small test project per store | Existing engine plugins |
| M1 | Registration, settings, account state and a repeatable offline provider test | Shared work S01–S18 |
| M2 | One achievement and one leaderboard end to end on each store | M1 and that store's test title |
| M3 | Account-safe cloud saves through [UnrealExtendedSave](../../UnrealExtendedSave/README.md) | M2, S19–S21 and storage access |
| M4 | Purchases, recovery and entitlement checks for a store that opts into commerce | M1, shared commerce work and a test backend |
| 1.0 | Documented, tested subset for each individual provider | M2, verification and release checks for every advertised feature |

Start Google Play and Apple together after the shared test fixture is green. Bring up Xbox on Win64 using the same tests. The console track can proceed independently once access is available. A store can ship its core integration while an unverified module stays disabled and marked experimental.

### Proposed plugin boundaries

| Plugin and provider key | Runtime and editor modules | First target | Existing implementation to test first |
|---|---|---|---|
| `UnrealExtendedGooglePlay` · `GooglePlay` | `ExtendedGooglePlay`, `ExtendedGooglePlayEditor` | Android | `OnlineSubsystemGooglePlay`, Google Play Billing |
| `UnrealExtendedApple` · `Apple` | `ExtendedApple`, `ExtendedAppleEditor` | iOS and iPadOS | `OnlineSubsystemIOS`, `OnlineSubsystemApple`, StoreKit |
| `UnrealExtendedXbox` · `Xbox` | `ExtendedXbox`, `ExtendedXboxEditor` | Win64, Xbox PC app | `OnlineSubsystemGDK`, `MSGamingRuntime`, `MSGameStore` |

Each plugin owns its [Unreal Online Subsystem](https://dev.epicgames.com/documentation/en-us/unreal-engine/online-subsystem-in-unreal-engine) (OSS) adapter and any native bridge. Shared public contracts belong in Foundation. Follow [repository dependency rules](../../ARCHITECTURE.md#modules-and-buildcs) to keep Foundation usable without OSS, store plugins or platform SDKs. Save, Analytics, Steam, EOS, PlayFab and Firebase remain optional consumers or peers.

## Shared work

### Prove the engine paths

- [ ] **S01** Create isolated C++ hosts for each target with Foundation alone, then with just the relevant engine plugins. Record UE build, SDK version, target rules, required settings and test account setup. Preserve an equivalent control project for later package comparisons.
- [ ] **S02** For every feature below, inspect the installed 5.9 implementation and run one minimal call. Record the interface, account type, available Blueprint nodes, callback behavior, supported data types and errors. Distinguish a missing interface, an unsupported method and a temporarily unavailable service.
- [ ] **S03** Classify each operation as reusable through OSS, available through another engine module, requiring a native bridge, or deferred. Document the missing behavior before introducing a native SDK dependency. Compare UE 5.8 separately and guard differences in the consuming module.
- [ ] **S04** Build a reusable offline test fixture with a fake store clock, two synthetic accounts, configurable permissions and scripted callbacks. Run it without vendor accounts, network access or a packaged SDK. Confirm it cannot register in Shipping.

### Register and route providers

- [ ] **S05** Create three opt-in descriptors, runtime and editor module rules, settings, logging categories, test prefixes and READMEs. Limit native code, plugin references and packaging steps by target. Allow editor projects to open on a host without the target SDK.
- [ ] **S06** Derive one game-instance provider per store from [`UEFPlatformProviderSubsystem`](../Source/ExtendedFoundation/Public/Platform/EFPlatformProvider.h). Call `Super::Initialize` first and `Super::Deinitialize` last. Resolve the named OSS instance for the correct world and verify the active store. Skip provider creation on unsupported targets. Leave the project's default OSS unchanged.
- [ ] **S07** Override `SupportsFeature` explicitly for all six [platform features](../Source/ExtendedFoundation/Public/Platform/EFPlatformTypes.h). Use `IsFeatureAvailable` for current readiness. Test missing SDK, unsupported target, no user, missing privilege, service outage and signed-in operation. Unsupported calls must complete with `NotAvailable`.
- [ ] **S08** Configure a target-specific provider order. The current default lists Steam, EOS, PlayFab, Firebase and Local. Test [`ProviderOrder`, `FeatureProviders`, `AlsoSendTo` and Local fallback](../Source/ExtendedFoundation/Public/Platform/EFPlatformSettings.h). Verify the selected primary supplies the result and reads. Each configured mirror receives at most one eligible write. Verify the intended store wins in packaged builds and check the editor's Local fallback separately. Cloud storage always has one owner.
- [ ] **S09** Map game IDs through [`UEFPlatformCatalog`](../Source/ExtendedFoundation/Public/Platform/EFPlatformCatalog.h). Document whether the provider receives an engine alias or a final vendor ID for each target. Validate missing entries, collisions, case sensitivity and reverse lookup. Test `FirstVictory` and `BestTimeMs` without translating either ID twice.
- [ ] **S10** Bind every operation to the originating game instance, provider, local user and sign-in generation. Complete `OnDone` once on the game thread with the provider in `FEFResult.Source`. Exercise immediate success, immediate false, overlapping calls, timeout, cancellation, teardown, duplicate and late callbacks. Remove delegate handles before releasing native objects.

### Account, permissions and events

- [ ] **S11** Define a small provider-neutral account and privilege API for local-user selection, sign-in state, explicit UI requests, account change and privilege checks. Distinguish denied, unavailable and unknown. Read the selected provider's `GetLocalUser()` for ownership checks. The aggregate platform getter can return a different signed-in store. Keep native objects and proof material private. Add shared types only where two integrations require the same semantics.
- [ ] **S12** On sign-out invalidate the old session, cancel its outstanding work, clear its caches and call `DiscardQueuedWritesForProvider` with its provider and previous opaque ID. Verify A → B → A never revives an old request. Preserve unrelated providers even when their user ID strings match.
- [ ] **S13** Preserve Foundation's existing queue for achievement, stat and score writes. Test signed-in offline retry, unbound pre-login writes, queue overflow and opt-out. Provide an explicit signed-in requirement for account-sensitive activity. Never enqueue a purchase, linking request or cloud write in that queue. Reset or rebind deferred presence separately. [`PresenceDue`](../Source/ExtendedFoundation/Private/Platform/EFPlatformSubsystem.cpp) can outlive a queue discard.
- [ ] **S14** Support explicit game-account linking through a host-owned verification callback. Require proof for both sides, protect against replay, recover from a linked-account collision and require explicit approval for unlinking. Never merge accounts by display name or email.
- [ ] **S15** Reuse Foundation's existing platform Blueprint nodes. Build new asynchronous nodes on `UEFAsyncActionBase` only for missing operations. Use `EFCallContext` when a multicast result must be correlated to its initiating call. Test cancellation from Blueprint and C++.
- [ ] **S16** Use today's message bus and track the [planned event migration](UnifiedEventSystem.md). Leave achievement, score and lobby notifications with Foundation. Route store-only changes through typed `UEFMessageSubsystem` channels under `Extended.GooglePlay`, `Extended.Apple` and `Extended.Xbox`. Verify one common message for a successful primary write, zero for a failed primary with a successful mirror, and zero with `bBroadcastMessages` disabled. Test late success after cancellation before promising that cancellation suppresses an event.
- [ ] **S17** Keep analytics opt-in and host-controlled. Document how the host ends its Analytics Studio scope and updates `SetUserId` on account changes. Test overlapping forwarded tags and verify one approved event per action. Exclude tokens, account identifiers, receipts, saved bytes and purchase proofs from messages, analytics, logs, crash context and test artifacts.
- [ ] **S18** For new public Foundation APIs, update the descriptor and [version header](../Source/ExtendedFoundation/Public/EFFoundationVersion.h) together using the next free minor version. Declare each provider's actual minimum with `EF_REQUIRE_FOUNDATION_VERSION`. Verify existing provider subclasses still compile without changes.

### Cloud save contract

- [ ] **S19** Map list, read, write and delete to the existing per-user cloud file API. Document filename limits, quota, maximum size, conflict metadata and the meaning of successful completion. Leave `WriteCloudFileNow` unavailable unless the store guarantees ordered local acceptance before return.
- [ ] **S20** Select one synchronization path per slot. Check that the effective storage account stays the same throughout the operation. Let Extended Save own slot migration, backup, profile merging and user conflict decisions. Preserve both versions until resolution succeeds.
- [ ] **S21** Run a two-device scenario for each storage backend. Diverge offline from one save, reconnect, choose each side in separate runs, restart and confirm the same winning data. Repeat with quota exhaustion, interrupted writes, deletion, a corrupt download and sign-out during upload.

## Google Play

**First playable build** · Android internal test track with an authorized Play Games tester, a standard achievement, an incremental achievement and a leaderboard.

- [ ] **G01** Verify `OnlineSubsystemGooglePlay` in a signed Android build. Check package name, application ID, tester access, signing certificate fingerprints for local and Play App Signing builds, achievement and leaderboard maps and billing setup. Report mismatches without reading private signing keys.
- [ ] **G02** Check the packaged Play Games Services SDK version and v2 authentication behavior. Handle automatic authentication, user-initiated retry, no profile, cancellation, activity recreation and a changed player. Keep Play Games platform identity separate from the game's account and optional Google identity sign-in.
- [ ] **G03** Implement achievement query, unlock, progress and native UI. Convert Foundation's 0–1 progress to the supported steps or percentage. Replaying a stored absolute value must never increment progress twice. Read it back after relaunch.
- [ ] **G04** Submit scores, read the local player's score and expose the native board. Probe friends, global and around-player ranges separately. Test scores beyond 32 bits and time-based lower-is-better boards. Reject unsupported ranges or precision explicitly.
- [ ] **G05** Evaluate Epic's experimental snapshots setting on a device. Identify which snapshot operations and conflict handles reach C++. Implement missing open, commit, resolve and delete operations only after checking the packaged SDK. Complete S19–S21 before offering the opt-in cloud storage feature.
- [ ] **G06** Exercise Epic's billing path for products and subscriptions. Preserve product, base plan, offer and localized price information. Test a pending transaction, cancellation, consumption, acknowledgement, restore and a purchase completed while the game was closed. Apply C01–C08.
- [ ] **G07** Integrate Google's optional Play plugin for Integrity, in-app updates and reviews behind independent flags. Validate integrity responses on the backend. Handle unavailable updates, interruption and review requests with no visible prompt. Never treat a review request as a confirmed rating.
- [ ] **G08** Check merged manifests, Gradle dependencies, activity lifecycle hooks, release shrinking rules and final AAB contents. Compare a minimal build against one with Firebase, Meta and Google Play enabled. Confirm one billing owner and no duplicate Java classes or callbacks.
- [ ] **G09** Provide an editor catalog comparison against project-supplied Play Console data and a read-only setup report. Test one wrong certificate, a missing ID and a duplicate board before an internal-track build.
- [ ] **G10** On two physical Android devices, verify sign-in, an unlock, leaderboard readback, an interrupted sync and a test purchase recovery. Repeat offline, then reconnect with a different user and confirm no old-account writes reach that user.

**References** · [Epic Android settings](https://dev.epicgames.com/documentation/en-us/unreal-engine/android-settings-in-the-unreal-engine-project-settings) · [Achievements](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-google-play-achievements-in-unreal-engine-projects) · [Leaderboards](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-google-play-services-leaderboards-in-unreal-engine-projects) · [Billing](https://dev.epicgames.com/documentation/en-us/unreal-engine/how-to-use-inapp-purchases-in-unreal-engine-projects-on-android) · [Google platform authentication](https://developer.android.com/games/pgs/platform-authentication) · [Cloud save](https://developer.android.com/games/pgs/savedgames) · [Google Play Unreal plugin](https://github.com/google/play-unreal-engine-plugin)

## Apple

**First playable build** · Signed iPhone and iPad builds with sandbox Game Center data. Test Game Center, Sign in with Apple, iCloud and App Store ownership independently.

- [ ] **A01** Separate `OnlineSubsystemIOS` for Game Center from `OnlineSubsystemApple` for Sign in with Apple. Provide independent switches for Game Center, Apple identity, storage and purchases. Opening a game with login disabled must show no unsolicited account prompt from the plugin.
- [ ] **A02** Validate bundle and team IDs, provisioning profile, enabled capabilities, iCloud containers and generated entitlements against the signed app. Include a readable diagnosis for missing Game Center and Sign in with Apple capabilities.
- [ ] **A03** Implement Game Center authentication, authentication UI, restricted users, player changes and credential invalidation. Verify online player identity on a trusted backend before linking when the game requests that flow.
- [ ] **A04** Inspect which nonce, token, authorization code and credential-state operations Unreal exposes. Fill demonstrated gaps with AuthenticationServices. Test cancellation, credential revocation, returning users with no name or email and the backend's rejection of a stale or mismatched sign-in response.
- [ ] **A05** Read and report Game Center achievements and show native UI. Test fractional progress conversion, repeat unlocks and hidden achievement presentation. Submit scores and verify independent support for local, friends, global and time-scoped queries.
- [ ] **A06** Compare Unreal's iCloud save synchronization, GameKit saved games and direct CloudKit records against S19–S21. Choose one implementation per namespace. Verify the required iCloud container, document versus database capabilities and conflict callbacks. Detect a competing automatic sync path before writing.
- [ ] **A07** Test iCloud disabled, signed-out iCloud with active Game Center, changed iCloud account with unchanged Game Center user, full storage and a conflict received while the app is suspended. Block writes when storage ownership cannot be established.
- [ ] **A08** Reuse Epic's StoreKit integration for products, checkout, restore and finalization. Check transaction updates, signed transactions, current entitlements and subscription state before adding StoreKit 2 code. Run exactly one observer and one finalization path per transaction. Apply C01–C08.
- [ ] **A09** Keep Objective-C++ and Swift dependencies inside Apple builds. Gate newer APIs by OS availability. Add optional review requests and App Attest or DeviceCheck only with documented availability, server verification where applicable and a supported fallback. Audit privacy manifests in the final archive.
- [ ] **A10** Exercise local StoreKit test cases, App Store sandbox and a signed TestFlight build. Test a deferred approval, interrupted checkout, restore after reinstall and refund. Record iPhone and iPad results separately. Evaluate macOS and tvOS in later target-specific passes.

**References** · [Epic iOS settings](https://dev.epicgames.com/documentation/en-us/unreal-engine/ios-settings-in-the-unreal-engine-project-settings) · [Sign in with Apple plugin](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/PluginIndex/OnlineSubsystemApple) · [Apple identity verification](https://developer.apple.com/documentation/signinwithapple/verifying-a-user) · [GameKit saved games](https://developer.apple.com/documentation/gamekit/saving-the-player-s-game-data-to-an-icloud-account) · [Epic iOS purchases](https://dev.epicgames.com/documentation/en-us/unreal-engine/how-to-use-inapp-purchases-in-unreal-engine-projects-on-ios) · [StoreKit transactions](https://developer.apple.com/documentation/storekit/transaction)

## Xbox

### Win64 and the Xbox PC app

Use the public GDK plugins available with UE 5.8 and later. Test the standard Win64 target first. Keep Xbox PC packaging and runtime services independently selectable.

- [ ] **X01** Pin a compatible engine, Windows SDK and Microsoft Game Development Kit (GDK) combination for each host. Verify `MSGamingRuntime` availability at runtime. Confirm a regular Win64 project opens and packages without the GDK when the integration is disabled.
- [ ] **X02** Validate `MicrosoftGame.config`, title ID, service configuration ID, package identity, publisher, Partner Center mappings, sandbox and test-user access. Distinguish a missing service configuration from a signed-out player.
- [ ] **X03** Bind Xbox user selection and controller association to a specific local player. Exercise guest restrictions, user removal, controller reassignment, suspend and resume. If Foundation exposes only one active platform user, define that user explicitly and refuse ambiguous writes.
- [ ] **X04** Check the necessary privileges before multiplayer, communication or user-generated content. Present the platform's resolution UI only on request. Test denied, restricted child account, unavailable service and revoked privilege during an operation.
- [ ] **X05** Connect `OnlineSubsystemGDK` achievements to the Foundation catalog. Check title-managed versus configured achievement mode, provider IDs and `Achievements.json`. Verify achievement readback and test stat aggregation and leaderboard range support independently.
- [ ] **X06** Map supported presence, friends UI and invite operations. Verify whether native sessions satisfy the [Foundation lobby contract](Lobbies.md) for membership, owner changes, searches, invites and leave. Expose partial session or matchmaking support separately if the full contract cannot be honored.
- [ ] **X07** Evaluate `GDKSaveGameSystem` and direct GDK storage for per-user isolation, updates, synchronization and quota. Choose one writer. Validate S19–S21, suspend during a write and sign-out while storage is opening.
- [ ] **X08** Query native offers, purchased add-ons and applicable licenses. Connect checkout and license change notifications to C01–C08. Test a license revoked during gameplay, another signed-in user and content owned but not installed.
- [ ] **X09** Produce an MSIXVC with `MSGameStore`, install from a test sandbox and verify launch with the Xbox PC app. Compare a standalone Win64 build and a Steam build. Test the optional OSS selector separately. Preserve the host's selected storefront and avoid double registration.
- [ ] **X10** Record the public PC results for authentication, unlock, save recovery, invitation and store flows. Archive a redacted configuration report and package dependency diff. Mark each untested service unavailable or experimental.

### Restricted console work

- [ ] **X11** Obtain approved Xbox console developer access, GDKX, compatible Epic platform extensions, source engine and development hardware. Keep restricted code, platform files, credentials and evidence in the authorized environment.
- [ ] **X12** Build and run approved console targets. Verify platform-specific sign-in, launch invitations, suspend and resume, save synchronization, multiplayer privileges, offline behavior, accessibility and certification requirements. Publish only permitted support statements backed by console tests.

**References** · [Epic GDK plugins](https://dev.epicgames.com/documentation/en-us/unreal-engine/microsoft-gdk-plugins-for-unreal-engine) · [GDK Online Subsystem](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/PluginIndex/OnlineSubsystemGDK) · [Microsoft Unreal guide](https://docs.xbox.com/build/gdk-and-engines/unreal/unreal) · [GDK optional services](https://docs.xbox.com/build/gdk-and-engines/optional-services) · [Console prerequisites](https://docs.xbox.com/home/build-first-title/first-console-title-walkthrough)

## Commerce

Purchases require an explicit store and account. They must never follow achievement mirroring, retry through a different store or use Local fallback. Keep platform receipts and native purchase handles private to the integration.

- [ ] **C01** Define shared offer, localized price, checkout result, entitlement and subscription types in Foundation. Keep store product IDs and plan IDs in a separate commerce catalog. Track purchased, pending, cancelled, failed, restored, expired and revoked states without collapsing an unknown state into a denial.
- [ ] **C02** Add C++ and Blueprint operations for querying offers, requesting checkout, refreshing entitlements and restoring eligible purchases. Bind each request to one provider, environment and account. Verify a double click launches one checkout and that cancelling a UI operation cannot discard a completed payment.
- [ ] **C03** Define a host-supplied server verification interface and an offline mock. Send the provider-specific proof only to the configured trusted service over authenticated HTTPS. Validate title, environment, game account, product, transaction and purchase state. Keep private signing keys, store API credentials and service accounts on the server.
- [ ] **C04** Persist a server-side transaction ledger with a unique purchase or fulfillment key scoped to the store and environment. Make recording a grant and applying its benefit atomic or recoverable. Test simultaneous delivery of a client receipt and a server notification. The resulting inventory change must happen once.
- [ ] **C05** Choose one owner for acknowledgement, consumption or finishing on each store. Grant verified purchases durably before finalization. Respect store deadlines. Retry failed finalization without granting twice. Document cases where the engine automatically finalizes and change that behavior before enabling an incompatible flow.
- [ ] **C06** Recover unfinished transactions on startup, reconnect and foreground. Test crashes after payment, after grant and before finalization. If another user is active, quarantine the transaction for reconciliation with its original account. Provide support diagnostics without exposing the proof.
- [ ] **C07** Implement backend reconciliation for supported subscriptions and licenses. Validate provider notifications, query authoritative status and handle renewal, grace periods, cancellation at term, refund, revocation, out-of-order delivery and expiration. Define the offline entitlement policy per product.
- [ ] **C08** Publish sample client and mock verifier flows for a consumable, a permanent unlock and a renewable subscription where supported. Prove the client cannot grant from an unverified result. Run sandbox purchases before advertising real commerce support. List any production backend implementation the game still needs to supply.

See [Epic's mobile purchase lifecycle](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-inapp-purchases-in-unreal-engine-projects-for-mobile-devices), [Google Play Billing security](https://developer.android.com/google/play/billing/security) and [App Store Server Notifications](https://developer.apple.com/documentation/appstoreservernotifications).

## Verification

### Developer tools and test hosts

- [ ] **V01** Add one `UEFDeveloperSettings` page and one `FEFEditorMenu` entry per enabled plugin. Provide a read-only setup report for effective modules, supported features, SDK versions, mappings and conflicting automatic services. Offer fixes as reviewable changes.
- [ ] **V02** Register each provider with `FEFServiceStatusRegistry`. Show readiness by feature, selected provider, missing configuration, user count and pending operation counts. Teardown must remove every registration. Test redaction with seeded sensitive values in all failure paths.
- [ ] **V03** Build a sample map with Blueprint and C++ examples for sign-in, `FirstVictory`, `BestTimeMs`, native UI, save synchronization and optional purchases. Display provider and error code on failure. Demonstrate disabling one provider without changing the game's achievement graph.
- [ ] **V04** Keep [the existing integration host](../../Tests/PluginPlans/integration.py) on `DefaultPlatformService=Null`. Add isolated target profiles for Google Play, Apple and Xbox, plus a combined editor project with dummy credentials. Keep test assets, development mocks and secrets out of Shipping packages.
- [ ] **V05** Add automation suites named `UnrealExtendedGooglePlay`, `UnrealExtendedApple` and `UnrealExtendedXbox`. Run common cases against each fake provider using `EFTest::FScopedGameInstance` and `FEFScopedHttpMock`. Re-run Foundation Platform, Messages and Analytics tests and the affected Save tests.
- [ ] **V06** Check two simultaneous PIE worlds, player changes, world travel, backgrounding, module unload and process restart. Inject network loss before dispatch and after a remote commit. Confirm one final result, no stale UI, no cross-account data and no duplicate grant.
- [ ] **V07** Test coexistence with Steam and EOS on desktop and Firebase and Meta on mobile. Inspect the effective OSS, login UI, SDK initialization order, delegates and packaging rules. Verify the Android phone build excludes Quest-only dependencies and an unrelated desktop target excludes GDK libraries.
- [ ] **V08** Build Development Editor, Development game and Shipping game where supported. Cook and stage with each plugin off and on. Compare receipts, linked libraries, permissions, entitlements, plugin descriptors, startup behavior and package size. Store the accepted differences with the test evidence.
- [ ] **V09** Automate report checks. Fail on missing, stale, skipped or duplicated required tests. Keep real device and vendor sandbox runs opt-in. Record missing access as pending. A mock result covers the contract only.

### Evidence required per target

| Environment | Required proof | Mark complete independently |
|---|---|---|
| Offline CI | Three mock providers, existing provider regressions, routing, teardown and transaction replay | V05–V07 |
| Android | Signed AAB from an internal track, two devices, Play Games and billing testers | G01–G10 |
| iPhone and iPad | Signed archive, sandbox and TestFlight, iCloud account change and restore | A01–A10 |
| Xbox PC | Win64 with and without GDK, sandbox install, user switch and package comparison | X01–X10 |
| Xbox console | Approved engine, development kit and platform test report | X11–X12 in private |
| UE 5.8 | Repeat enabled and disabled builds plus contract tests for each claimed target | Separate evidence from UE 5.9 |

Record the commit, UE build, toolchain, SDK, target, configuration, environment, expected result, observed result and redacted evidence for each run. Use `Pending`, `Pass`, `Fail` or `Unsupported` per feature. A public PC result cannot certify an Xbox console build.

## Release

- [ ] **R01** Publish a support matrix for each plugin. Separate core features, optional modules, targets that passed and unavailable operations. List the oldest tested Foundation and UE versions, actual SDK versions, licensing requirements and supported store environments.
- [ ] **R02** Document installation, project settings, account setup, catalog import, save ownership, backend responsibilities, troubleshooting, privacy disclosures and removal. Include a migration example for projects already calling the native OSS directly.
- [ ] **R03** Test rollback in a copy of a real project. Disable the provider, restore the previous OSS selection and reopen existing saves. Preserve outstanding purchase records for recovery. Verify other providers, Local and Analytics still work.
- [ ] **R04** Update the suite catalog, [architecture guide](../../ARCHITECTURE.md), dependencies, module names, test instructions and third-party notices as plugins land. Keep optional native integrations out of unsupported builds. Publish only redistributable source and assets.
- [ ] **R05** Release Google Play independently when its documented 1.0 features pass on the Android test track.
- [ ] **R06** Release Apple independently when its documented 1.0 features pass on the supported Apple devices.
- [ ] **R07** Release Xbox PC independently when its documented 1.0 features pass in a Windows sandbox. Track console readiness separately under X11–X12.
