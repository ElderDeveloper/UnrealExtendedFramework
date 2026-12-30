# UnrealExtendedMeta implementation plan

**One plugin for Meta mobile services and Meta Quest.** The implementation gives the project one `UnrealExtendedMeta` descriptor, a settings page under **Project Settings → Extended Framework → Meta** and per-target capability selection. The same game can ship a phone app with App Events and a Quest build with platform services from one source tree.

**Implementation status · 2026-12-30** — Experimental source on `feature/unreal-extended-meta`. See the [setup guide](UnrealExtendedMeta/README.md) and the [original checklist](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/e7de7e757ae4038a6684c37da4d7ca3bde1925be/META_PLAN.md). Both client integrations were implemented in parallel. Signed builds, dashboard approvals and device checks remain release requirements.

A checked item records completed source or offline work. A task that also requires an outstanding build, device, account or integration test stays open. An unchecked task can therefore already have an implementation. No Unreal build or store acceptance is claimed.

### Implementation and evidence

| Area | Delivered | Outstanding |
|---|---|---|
| Profiles and runtime | [Descriptor](UnrealExtendedMeta/UnrealExtendedMeta.uplugin), [build rules](UnrealExtendedMeta/Source/ExtendedMeta/ExtendedMeta.Build.cs), [portable subsystem](UnrealExtendedMeta/Source/ExtendedMeta/Private/EMetaSubsystem.cpp), [Blueprint actions](UnrealExtendedMeta/Source/ExtendedMetaBlueprints/Private/EMetaAsyncAction.cpp) | UBT, UHT, compilation and actual staged configuration |
| Mobile | [Native bridges](UnrealExtendedMeta/Source/ExtendedMetaMobile/Private/), [measurement sink](UnrealExtendedMeta/Source/ExtendedMeta/Private/EMetaSink.cpp), [SDK checks and setup](UnrealExtendedMeta/Resources/Mobile/README.md), [identity examples](UnrealExtendedMeta/Resources/Identity/README.md) | iOS compilation, dialogs, account linking, app review, revocation traces and event receipt |
| Quest | [Adapter and provider](UnrealExtendedMeta/Source/ExtendedMetaQuest/Private/), [setup and device checklist](UnrealExtendedMeta/Resources/Quest/README.md) | Signed entitlement, grants, social and commerce flows, XR session and routing on devices |
| Trusted services | [Unreal server](UnrealExtendedMeta/Source/ExtendedMetaServer/), [reference service](UnrealExtendedMeta/Resources/Server/README.md) | Deploy in a private test environment, wire verified sessions, run live sandbox tests. Manual review remains necessary for uncertain consumes |
| Tools | [Doctor](UnrealExtendedMeta/Source/ExtendedMetaEditor/Private/ExtendedMetaEditor.cpp), [automation](UnrealExtendedMeta/Source/ExtendedMetaTesting/), [auditor](UnrealExtendedMeta/Scripts/audit.py), [CI](.github/workflows/extended-meta.yml) | Execute the editor tests and manual workflow, audit signed packages and regression-test a real game |

**Checks executed in the Linux workspace**

- [Offline runner](UnrealExtendedMeta/Scripts/validate.py) passed 17 artifact and trial tests, 19 backend tests, 9 optional identity verification tests, C++17 permission and event policy assertions, module and XML checks, and mobile source checks. Package fixtures use simulated manifests. The policy tests cover all 32 combinations of host consent, age, region, tracking requirement and tracking permission, plus sequence cutoffs during nested delivery. The Foundation integration still needs the Unreal automation run.
- [Quest checker](UnrealExtendedMeta/Resources/Quest/check_sdk.py) matched the 210.0 archive digest, 95 ARM64 symbols and 122 function-arity or enum assertions against the vendor C headers. These checks do not compile Unreal adapters.
- The four Android Java sources compiled with Eclipse compiler 3.42 in Java 17 mode against Android API signatures, Facebook SDK 19.1.0 and Google Mobile Ads API 25.6.0. [Selected AAR digests](UnrealExtendedMeta/Resources/Mobile/Android.sha256) are recorded. Gradle linking, manifest merging and runtime behavior remain untested.
- The [iOS installer](UnrealExtendedMeta/Resources/Mobile/install_ios.py) verified the five v19.1.0 release archives and extracted the device frameworks and privacy manifests. Objective-C++ compilation requires a Mac with Xcode.
- The optional [Facebook verifier](UnrealExtendedMeta/Resources/Identity/facebook_verifier.py) used synthetic Graph responses and locally signed test tokens. This is a single-process example. Actual credentials, provider redirects and account changes remain unverified.
- The [trial generator](UnrealExtendedMeta/Scripts/trial.py) created fresh Off, Mobile and Quest projects from the branch's Foundation source. All three generated config directories passed the offline credential scan. No Unreal Engine installation, connected phones or headsets, signing material, approved test accounts or live store configuration were available in this workspace.

**Deliberate limits** — Ads use development demo units only. The iOS ad adapter is an opt-in host example. Mixed Ages defaults to restricting account operations to verified adults. Quest subscriptions, automatic cross-account links, simultaneous client/server reporting of the same event and extra sensor APIs are disabled or excluded. The XR switch exposes diagnostics. A trusted host must supply consent, account authorization and durable inventory policy.

### What the review established

| Decision | Evidence and effect on scope |
|---|---|
| Keep one Extended plugin | UE supports separate targets and configuration variants. The Quest build still needs Meta's own Platform SDK plugin. Treat it as a target-specific external dependency. |
| Test Android packaging first | Epic recommends SDK 35 for UE 5.8. Google Play phone submissions require 36+, while the current immersive Quest manifest guide specifies 34 with a transition exception. One shared Android manifest cannot cover the intended new submissions. |
| Start mobile with explicit game events | Android and iOS support manual App Events. Disabling automatic logging changes install and launch measurement. Test event receipt separately from ad attribution, campaign performance and consent compliance. |
| Start Quest with ownership and one simple achievement | The vendor package declares UE 5.8.0 support. The game must integrate the SDK's startup callback and message pump, arrange the correct data grants and handle ownership failures. |
| Keep data paths separate | Never forward Quest data to mobile App Events, Conversions API, ad audiences or automatic cross-account linking. Dashboard approval and analytics consent are different decisions. |

See [the evidence register](#evidence-register) for versions, source files, documented restrictions and open questions.

## Delivery order

Use `feature/unreal-extended-meta` as the integration branch. Keep each milestone reviewable on its own. Check a box when the change and its evidence are available. Record blocked features with a reason and a link to the relevant SDK or policy decision.

| Milestone | Depends on | What a developer can demonstrate |
|---|---|---|
| [A. Build profiles](#a-build-profiles) | Baseline | Package a phone and a headset build with separate SDKs |
| [B. Shared runtime](#b-shared-runtime) | A1 profile contract | Exercise both APIs in Editor with no vendor SDKs |
| [M1. Mobile events](#m1-mobile-events) | A7.M and B | Record one tutorial completion through Foundation and see one permitted event in Meta test tools |
| [Q1. Quest platform](#q1-quest-platform) | A7.Q and B | Check ownership on a headset and unlock an achievement through Foundation |
| [R. Release checks](#r-release-checks) | B and each enabled milestone | Reproduce a build, check its contents and document supported combinations |
| [M2. Mobile identity and sharing](#m2-mobile-identity-and-sharing) | A3 and B | Sign in and share from a user action with analytics disabled |
| [Q2. Quest social and commerce](#q2-quest-social-and-commerce) | Q1 | Join from an invitation and reconcile a sandbox purchase |
| [S. Server integration](#s-server-integration) | B and the relevant event or commerce contract | Verify purchases or send approved conversions on trusted infrastructure |
| [X. Optional integrations](#x-optional-integrations) | Relevant native profile | Evaluate ad placements and XR helpers separately |

**First beta** requires both A7 device checks and the release matrix. Use the current branch for development and keep unverified optional features disabled.

## A. Build profiles

Use one `UnrealExtendedMeta/UnrealExtendedMeta.uplugin`. Require only `UnrealExtendedFoundation` from the suite. The existing [UnrealExtendedQuest](https://github.com/ElderDeveloper/UnrealExtendedFramework/tree/92fd13bc11c957eddd1d530867d30be84e7d29d4/UnrealExtendedQuest/) authors gameplay quests and remains independent.

| Profile | Target | Included by design | Excluded by design |
|---|---|---|---|
| `Off` (default) | Editor, desktop game, unsupported targets | Portable types, settings, unavailable responses, development fakes in tests | All Meta native SDKs and startup hooks |
| `Mobile` | Android phone or iOS | Selected mobile capabilities and their dependencies | Quest Platform and XR libraries |
| `Quest` | Standalone Android headset | Quest Platform and explicitly selected Quest features | Facebook Login, mobile App Events and ad SDKs |
| `Server` | Dedicated server | Explicitly enabled server operations | Phone, headset and editor libraries |

Android alone cannot select the profile. The first release supports one native client profile per packaged target. Use separate switches for App Events, Login, Sharing, Ads, Quest Platform, XR helpers, purchase verification and Conversions API. Default optional switches to off. Runtime switches can stop plugin operations. Only build-time exclusion prevents native startup hooks and dependencies from entering an artifact.

- [x] **A1** Create a disabled-by-default descriptor in category `Extended`. In the consuming project, prototype separate Game targets with `TargetRules.CustomConfig` values `MetaPhone` and `MetaQuest`. Resolve the profile once in shared build rules. Validate the staged Engine config against that selection. Fail unknown or contradictory overrides. Keep Editor SDK-free by default.
- [ ] **A2** Use the [evidence register](#evidence-register) as candidate inputs. Pin tested versions, checksums, minimum toolchains and notices. Retain the [Android](https://github.com/meta/facebook-android-sdk/blob/sdk-version-19.1.0/LICENSE.txt) and [iOS](https://github.com/meta/facebook-ios-sdk/blob/v19.1.0/LICENSE) license notices. Review the Oculus SDK terms referenced in the Quest archive. Install the vendor SDKs outside the repository. Review redistribution terms before bundling any artifact. Do not install both the bundled and standalone Quest Platform plugin.
- [ ] **A3** Build a signed Android phone AAB targeting API 36+ and an iOS archive with the UE 5.8 Apple toolchain. Verify Gradle resolution, activity callbacks, release shrinking, XCFramework embedding, privacy manifests and URL handling. Check for duplicate Firebase or engine dependencies. Confirm Play accepts the internal test upload. If stock 5.8 cannot meet the target, record the required engine change before promising support.
- [ ] **A4** Build a signed immersive Quest ARM64 APK using stock UE 5.8 and the standalone `OculusPlatform` plugin. Start at target API 34 with minimum API 32. Inspect the merged manifest and validate a channel upload for this app. Exercise the platform without optional Meta XR rendering helpers. Track any fork dependency separately from Link or PC VR.
- [ ] **A5** Select the vendor plugin in target rules and validate the descriptor dependency. Prove the installed-engine variant works with the vendor plugin absent on phone builds. Gate adapter sources, private dependencies, receipt properties, UPL, frameworks and staged binaries on the same profile. Compile portable stubs for excluded adapters. Fail if SDK ownership is duplicated or a required artifact is missing.
- [ ] **A6** Build Mobile → Quest → Mobile from one checkout. Keep intermediate, receipt, Gradle output, staging and archive paths isolated. Check names, signatures, target API, permissions, native libraries, startup providers, URL schemes and IDs. Repeat Off without SDKs installed. Record exact UBT/UAT commands and compare artifacts.

### A7. Feasibility decision

Run after A1–A6. Each track can proceed independently once its own check passes.

- [ ] **A7.M** On a real phone, prove the selected startup policy, offline revocation and one manually logged tutorial completion. Inspect the signed package for the absence of `libovrplatformloader.so`. Require the iOS equivalent before claiming both platforms. If the native SDK cannot respect the chosen privacy policy, keep the affected configuration off and evaluate S3 separately.
- [ ] **A7.Q** On a headset, observe initialization, start the entitlement check within ten seconds of launch, exercise both outcomes and read back one simple unlock. Confirm that mobile SDK providers, advertising permissions and phone IDs are absent. If platform setup fails, keep the Quest profile experimental and record the failing version, grant or launch step.

Use the included trial host or the consuming game for these checks. Record the actual engine build, SDK, device, signing channel and outcome. A successful upload alone does not establish runtime correctness.

## B. Shared runtime

Keep Blueprint types and public C++ headers available in the Editor for every profile. Native adapters implement private SDK bindings behind portable interfaces. Register each adapter before the relevant game instance starts. Keep a single dependency direction from adapter to shared contract.

| Module | Responsibility |
|---|---|
| `ExtendedMeta` | Portable types, settings, capabilities, subsystem lifecycle and analytics sink |
| `ExtendedMetaBlueprints` | Async actions and listener nodes using only portable types |
| `ExtendedMetaMobile` | Android JNI and iOS Objective-C++ bridges for selected mobile services |
| `ExtendedMetaQuest` | Quest provider, Horizon Platform requests, notifications and optional XR diagnostics |
| `ExtendedMetaServer` | Trusted backend operations, compiled only for the server target |
| `ExtendedMetaEditor` | Settings validation, Meta Doctor and cook checks |
| `ExtendedMetaTesting` | Uncooked automation, deterministic fakes and fixture data |

- [x] **B1** Follow [suite conventions](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/92fd13bc11c957eddd1d530867d30be84e7d29d4/ARCHITECTURE.md). Use the `EMeta` prefix, `EF_REQUIRE_FOUNDATION_VERSION(1, 6, "UnrealExtendedMeta")`, `UEFDeveloperSettings` and a direct `DeveloperSettings` dependency. Keep vendor headers out of public includes.
- [x] **B2** Expose a capability query with separate states for excluded, misconfigured, initializing, ready and unavailable. Report runtime authorization and ownership independently. A disabled call returns a structured `FEFResult` without loading a native library.
- [x] **B3** Let the native SDK own its initialization and callbacks where required. Give the Quest vendor subsystem sole control of its message pump. Route completions by game instance, request ID and account generation. Handle pause, resume and shutdown. Support multiple simulated instances in Editor and one live SDK owner per process.
- [x] **B4** Use `TEFPendingCalls` on the game thread and `UEFAsyncActionBase` for Blueprint operations. Resolve each caller exactly once on success, failure, cancellation, timeout or teardown. Cancel outstanding calls before unregistering adapters. Ignore late native completions.
- [x] **B5** Use distinct identity types, tokens, permissions and logout state for Facebook and Horizon. Never infer an account link. Exclude automatic cross-product linking. Before any future linking work, document an allowed use, required grants and proof of account control for each service.
- [ ] **B6** Report sanitized state via `FEFServiceStatusRegistry` and `Extended.Status`. Limit `Extended.Meta.*` messages to safe state transitions. Exclude tokens, app-scoped IDs, age signals, receipts, profile fields and join payloads from logs and analytics. Test broad parent-tag forwarding in Foundation so restricted data cannot reach other sinks.
- [ ] **B7** Supply fake mobile and Quest adapters. Run two simultaneous PIE instances with overlapping requests. Verify reversed completions, duplicate callbacks, unavailable services, cancellation, account switching and teardown.

## M1. Mobile events

Use the [Foundation analytics sink](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/92fd13bc11c957eddd1d530867d30be84e7d29d4/UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Analytics/EFAnalyticsTypes.h) and [Firebase adapter](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/92fd13bc11c957eddd1d530867d30be84e7d29d4/UnrealExtendedFirebase/Source/ExtendedFirebase/Private/EFBAnalyticsSinkSubsystem.cpp) as integration references. Gameplay continues to call `UEFAnalyticsSubsystem::RecordEvent` once. Meta reporting must work independently of Facebook Login.

- [ ] **M1.1** Apply the [mobile defaults](#mobile-defaults) in the final manifest and plist before native startup. Check cold launch, upgrade with saved SDK settings, and login-only builds. Record which calls occur before Unreal starts, which require consent and how they are suppressed.
- [x] **M1.2** Require Foundation collection and explicit permission for Meta measurement. Default to dropping events when either decision is unknown. Apply age and regional restrictions. Require ATT authorization for tracking and IDFA access on iOS. Keep advertiser identifiers off by default. Login alone grants no measurement permission.
- [x] **M1.3** Register `IEFAnalyticsSink` as `MetaAppEvents` only when permitted. Honor `DisabledSinks`, `Flush` and `DiscardPending`. On revocation stop delivery, clear pending work under plugin control and apply vendor opt-out controls. Document any SDK queue limitations.
- [ ] **M1.4** On each grant, snapshot Foundation session ID and latest recorded sequence on the game thread before registering the sink. Accept only later events from that session while permitted. Reset on logout or revocation. Remove the sink on revocation. Test delayed batches, unknown → granted, deny → re-grant and reentrant flush. Never forward the pre-consent debug delegate `OnEventRecorded`.
- [x] **M1.5** Allowlist event names and parameters from the [verified mappings](#mobile-defaults). Convert Foundation string attributes to expected types. Reject raw user IDs, tokens, free text, unknown fields and invalid currencies or amounts. Do not forward global attributes wholesale.
- [x] **M1.6** Report verified purchases through one owner. Use an opaque transaction key for local duplicate suppression and `logPurchase` with validated value and currency. Avoid double counting restores, subscription notifications or SDK auto-capture. A successful SDK call means submission, without a delivery guarantee.
- [ ] **M1.7** On Android and iOS test denied cold launch → grant → one tutorial → offline enqueue → revoke → force-stop → restart → reconnect → re-grant. Capture sanitized native traffic and Events Manager test results. Fail on prohibited delivery or stale replay. Verify Firebase independently. Treat install and launch attribution as a separate opt-in experiment.

## Q1. Quest platform

Use [Foundation's platform provider](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/92fd13bc11c957eddd1d530867d30be84e7d29d4/UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Platform/EFPlatformProvider.h) for shared store features. Keep ownership and protected operations in the Quest API so provider fallback can never authorize access.

- [ ] **Q1.1** Create a Horizon test app, register signing and package details, upload the first APK to a channel, and configure client-writable test definitions. Complete age self-certification and the [required grants](#quest-access-and-ownership). For Mixed Ages, implement Get Age Category before enabling restricted features. Exercise child, teen, adult and unknown responses. Test with test users and an authorized regular account.
- [ ] **Q1.2** Set `[OnlineSubsystemOculus] MobileAppId` for the Quest target. Prove a small GameInstance bridge for `OvrPlatformSubsystemStarted(bool)` with the exact vendor event name. Bind notifications before `StartMessagePump()`, start it once, and wait for successful initialization before service calls. Test a failed launch and slow start. Avoid a competing platform message consumer.
- [ ] **Q1.2A** Start the client entitlement check within 10 seconds of app launch, including any splash/loading time. Do not wait for network login, consent UI or server validation first. Test offline ownership. On denial, timeout or failure keep protected features closed, report the reason and offer a controlled retry, limited demo or exit. Resolve a valid nonzero user before account operations and recheck on user change.
- [x] **Q1.3** Register a `UEFPlatformProviderSubsystem` named `MetaQuest` only for the enabled Quest profile. Call the base initializer first and base deinitializer last. Override `SupportsFeature` explicitly and use `IsFeatureAvailable` for current readiness. Return `FEFResult.Source = MetaQuest` for provider calls.
- [ ] **Q1.4** Map Foundation catalog IDs once. Support simple unlocks, queries and normalized progress reads. Expose Quest-specific count deltas and bitfields. Reject unsupported absolute progress writes. Read back uncertain count increments and reconcile before deciding on a retry. Test simple, count, bitfield and server-authoritative definitions.
- [ ] **Q1.5** Implement 64-bit score writes for client-writable boards and bounded Foundation queries. Verify Top, AroundUser and Friends semantics, missing follower grants, ties, and partial profile data. Use Quest-specific pagination for cursors. Reject server-only writes on the client. Keep generic Stats and CloudStorage unsupported.
- [ ] **Q1.6** Use explicit Quest requests bound to the app, user and account generation for destination-sensitive writes. Reject them during transitions and cancel stale completions. Demonstrate generic Foundation nodes only when Quest is selected and ready. Test an available alternative provider, pre-login writes, colliding IDs and account A → B. Document the [routing limitation](#foundation-contracts).
- [ ] **Q1.7** On a signed headset build verify allowed and denied accounts, offline startup, suspend and resume. Use existing Foundation Blueprint nodes to unlock an achievement and read back a submitted score. Repeat on a phone and confirm no Quest provider registers.

## M2. Mobile identity and sharing

- [x] **M2.1** Represent classic access tokens separately from Limited Login OIDC ID tokens. Generate a fresh nonce per attempt and validate the received credential with the correct verifier. Never pass a Limited Login ID token to Graph API. Document minimum scopes and review requirements.
- [ ] **M2.2** Implement user-initiated login, restore, logout, cancellation, expiry and permission revocation. Route callbacks to the originating request. Test cold and warm returns, missing native apps and interrupted flows with measurement disabled.
- [ ] **M2.3** Test the Firebase native and REST paths separately. For Firebase Limited Login, supply a hashed nonce to Facebook and the original nonce with the ID token to Firebase. Scope missing PlayFab login and linking wrappers separately. Preserve the guest account on failure and require explicit linking. Keep both examples optional.
- [x] **M2.4** Add supported native share dialogs with validated links and media. Distinguish a dialog opening from a confirmed outcome. Restrict Graph API access to reviewed profile fields and document deletion and deauthorization handling.

## Q2. Quest social and commerce

- [x] **Q2.1** Use Group Presence for supported immersive apps. Configure a deep-linkable destination and session mapping. Reject unsupported free-text presence. Advertise Foundation Presence only after validating that mapping. Clear on leave, account switch and shutdown.
- [x] **Q2.2** Set a joinable lobby and valid destination before opening the invite panel. Check grants and age restrictions. Validate cold-start and resume intents, deduplicate them and let the game authorize and connect the session. Keep the transport independent of Quest.
- [ ] **Q2.3** Test two accounts joining, declining, rejoining and opening stale or full sessions. Verify privacy restrictions and missing data access. Use [Shared Spaces](https://github.com/oculus-samples/Unreal-SharedSpaces) as a reference for separating platform invitations from transport.
- [x] **Q2.4** Fetch localized prices by case-sensitive SKU. Handle cancellation and restore durables and unconsumed items with `GetViewerPurchases`. Use cached durables only as fallback. Require separate approval and renewal handling before enabling subscriptions.
- [x] **Q2.5** After S2, atomically grant once per verified purchase ID, then consume consumables. Serialize fulfillment per user and SKU. Re-fetch ownership after an ambiguous consume result before any retry. Simulate a second purchase of the same SKU, interrupted grants, refunds, shared entitlements and revocation. Never forward Quest purchase data to marketing.

## S. Server integration

The game can implement these contracts on its own backend or use `ExtendedMetaServer` in a dedicated Unreal server. Keep platform operations and advertising operations separately authorized.

- [x] **S1** Define authenticated requests, scoped credentials, rate limits and replay handling. Inject secrets from the host's secret manager. Exclude server code and credentials from all game and editor targets. Use Foundation HTTP with log-safe URLs and redacted errors.
- [x] **S2** Validate `ovr_User_GetUserProof` with `user_nonce_validate` on the trusted server. Check entitlement separately. Page through `viewer_purchases` and bind app, verified user, SKU, expiry and opaque purchase ID to a durable ledger. Quarantine zero, missing or ambiguous IDs for separate handling. Verify consumption and restart behavior with Q2.5.
- [x] **S3** Use one linked mobile app per dataset. Accept authorized mobile events only. Implement versioned, authenticated delivery to the dataset events endpoint. Validate event time, name, `action_source=app`, permitted matching fields, tracking state and ordered device context. Reject missing required context or ineligible data. Recheck consent before retries.
- [ ] **S4** Use one delivery path by default. Before enabling overlapping SDK and server delivery, confirm matching `event_name` and `event_id` in test tools on both platforms. Test non-install events separately from install attribution. Exercise timeouts, throttling, invalid credentials, bounded retries and expiration.
- [ ] **S5** Use `FEFScopedHttpMock` with sanitized fixtures for offline tests. Run opt-in sandbox tests for valid and invalid receipts and replayed events. Record separate results for commerce and conversions.

## X. Optional integrations

- [ ] **X1** Treat Audience Network as a mobile bidding integration. Validate account eligibility, platform terms, age restrictions and the chosen mediation adapter. Keep bidding dependencies independent from Login and App Events. Exclude waterfall and Quest placements.
- [ ] **X2** If supported, isolate ad dependencies behind a mobile build switch. Start with rewarded and interstitial test placements. Validate load failure, no fill, close, backgrounding and exactly one verified reward. Evaluate banner and native formats separately.
- [x] **X3** Evaluate Meta XR and OpenXR support for hand tracking, passthrough, scene access and spatial anchors. Identify gaps in existing Unreal APIs before adding wrappers. Keep any helpers inside the same descriptor and independently selectable from Quest Platform.
- [ ] **X4** Test permissions denied, unsupported hardware, tracking loss and session recovery on real devices. Confirm the platform-only profile still works without the optional XR helpers. Compare engine and fork requirements with [Discover](https://github.com/oculus-samples/Unreal-Discover).

## R. Release checks

Run these checks for every release candidate. Capture the commit, engine build, SDK versions, target, configuration, device and OS, commands, redacted evidence and any skipped checks. A passing Editor run covers only the behavior exercised there.

- [x] **R1** Register Meta Doctor from `ExtendedMetaEditor` via `FEFEditorMenu`. Link `ExtendedFoundationEditor` privately. Validate selected profile, native dependencies, app IDs, package identifiers, callback schemes and incompatible plugins. Provide a fix for each error. Unregister menus on shutdown.
- [ ] **R2** Add cook and CI checks for server secrets, test IDs, debug flags, unexpected permissions and disabled SDK artifacts. Scan the final package as well as config files. Use dummy sentinel credentials to prove the checks catch leaks.
- [ ] **R3** Run offline automation in a consuming project under `UnrealExtendedMeta.` with fake adapters. Include negative cases for each enabled milestone. Treat absent tests, failures and unexpected skips as incomplete evidence.

```text
UnrealEditor-Cmd.exe YourProject.uproject -ExecCmds="Automation RunTests UnrealExtendedMeta" -unattended -nop4 -NullRHI -TestExit="Automation Test Queue Empty"
```

- [ ] **R4** Build Editor, Development and Shipping configurations where applicable. Use a separate development-only device test flow for native callbacks and confirm all test hooks are absent from Shipping. Record results in the matrix below.
- [x] **R5** Ship setup guides for each supported profile, one minimal Blueprint example per client, C++ equivalents, SDK update and rollback steps, platform dashboard setup, privacy disclosures and a troubleshooting guide. Update suite counts and dependencies in [README](README.md) and [architecture](ARCHITECTURE.md) after the modules exist.
- [ ] **R6** Review failures against the advertised support matrix. Disable unverified optional switches, document unsupported combinations and link the evidence for each supported build. Verify that disabling the plugin leaves other Foundation providers operational.

| Required evidence | Pass condition | Result / evidence |
|---|---|---|
| Off, desktop Editor and packaged game | No vendor SDK required, Blueprint assets load, unavailable calls finish once | Trial generated. UE build and automation pending |
| Android phone | Signed build, correct manifest, consent transitions and one test event | Java compiled. Device and store pending |
| iOS device | Signed build, privacy configuration, tracking choices and one test event | SDK archives verified. Xcode and device pending |
| Standalone Quest | Signed channel build, ownership checks, platform readback, no mobile SDKs | C API and ARM64 symbols verified. Headset pending |
| Mixed-provider project | Firebase reporting, store routing and account isolation verified | Pending |
| Server, when enabled | Mock and sandbox checks pass, no server secrets in client artifacts | Offline backend passed. Server target and sandbox pending |
| Optional features, when enabled | Named device or sandbox scenario passes for each advertised capability | Pending |

## Evidence register

Checked 2026-12-30. These are candidate versions and documented constraints. Recheck the platform policies when submitting a build.

### Engine and packaging

- **UE 5.8** — [Target rules](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-build-tool-target-reference?application_version=5.8) describe `CustomConfig` for same-platform variants, plugin enable/disable lists and `AdditionalData` for passing values to build rules. [Module rules](https://dev.epicgames.com/documentation/en-us/unreal-engine/module-properties-in-unreal-engine?application_version=5.8) support conditional receipt entries and staged dependencies. Neither an Android allowlist nor a late module load separates two Android packages. A5 must prove the exact target setup including the optional vendor dependency.
- **Android** — [Epic's UE 5.8 baseline](https://dev.epicgames.com/documentation/en-us/unreal-engine/android-development-requirements-for-unreal-engine?application_version=5.8) recommends target SDK 35 and NDK r27c. [Google Play](https://developer.android.com/google/play/requirements/target-sdk) requires API 36+ for ordinary phone submissions from August 31, 2026. [Meta's release manifest](https://developers.meta.com/vr/resources/publish-mobile-manifest/) specifies target 34 for immersive apps, recommends minimum 32 and allows apps created before January 15, 2027 to keep an already submitted target. The 2D exception is outside this plan.
- **Apple** — [Epic's Apple requirements](https://dev.epicgames.com/documentation/en-us/unreal-engine/ios-ipados-and-tvos-development-requirements-for-unreal-engine?application_version=5.8) list iOS 17+, Xcode 26.1.1 recommended and base SDK 26. Check the host project's signing and embedded dependencies.
- **Quest** — [Meta's UE integration](https://developers.meta.com/vr/downloads/package/unreal-engine-5-integration/) lists UE 5.8.0. [Setup](https://developers.meta.com/vr/documentation/unreal/ps-setup/) describes the Launcher plugin and the fork. [XR compatibility](https://developers.meta.com/vr/documentation/unreal/unreal-compatibility-matrix/) varies by feature. The Quest profile uses only the Platform integration for store APIs.

**Archive inspected** — [Unreal Engine 5 Platform SDK 210.0](https://developers.meta.com/vr/downloads/package/unreal-5-platform-sdk-plugin/), `Unreal5PlatformSDKPlugin.210.0.zip`, SHA-256 `618fb52cbcba2a7b89167ff1247e259d40a7b7783528726ecd800282df6e66b5`. This digest identifies the inspected copy. The repository contains no bundled Meta SDK binaries.

| File in the SDK | Finding |
|---|---|
| `MetaXRPlatform/OculusPlatform.uplugin` | Version 1.210.0, engine 5.8.0, Android and Win64. Declares `OVRPlatform`, `OVRPlatformEngineTelemetry` and dependency `OnlineSubsystemUtils`. Inspect telemetry separately. |
| `OVRPlatform.Build.cs`, `LibOVRPlatform_APL.xml` | The runtime depends on `OVRPlatformSDK`. Android staging includes the ARM64 loader. Check vendor plugin activation even when the Extended adapter is disabled. |
| `OVRPlatformSubsystem.cpp` | Blocking initialization is the default. With `DoAsyncInit=true`, starting the pump initiates startup. The subsystem calls a named GameInstance event. Verify that the host forwards it without losing early results. |
| `OVR_Requests_Achievements.h`, `OVRPlatformModels.cpp` | Distinct count and field operations. Purchase IDs use the string accessor. Test shared entitlements separately before granting anything. |

### Mobile defaults

Candidate Facebook SDKs are [Android 19.1.0](https://github.com/meta/facebook-android-sdk/tree/sdk-version-19.1.0) and [iOS 19.1.0](https://github.com/meta/facebook-ios-sdk/tree/v19.1.0). Configure the Facebook app ID and client token. App secrets, Quest server tokens and Conversions API credentials remain on trusted hosts.

| Set false before launch | [Android manifest](https://developers.facebook.com/documentation/app-events/getting-started-app-events-android) under `com.facebook.sdk.` | [iOS Info.plist](https://developers.facebook.com/documentation/app-events/getting-started-app-events-ios) |
|---|---|---|
| Automatic events | `AutoLogAppEventsEnabled` | `FacebookAutoLogAppEventsEnabled` |
| Advertising ID | `AdvertiserIDCollectionEnabled` | `FacebookAdvertiserIDCollectionEnabled` |
| Screen and link metadata | `AutoLogMetaDataEnabled` | `FBSDKAutoLogMetaDataEnabled` |
| Product improvement data | `AutoLogProductImprovementEnabled` | `FBSDKAutoLogProductImprovementEnabled` |

- Inspect [Android's merged permissions and provider](https://github.com/meta/facebook-android-sdk/blob/sdk-version-19.1.0/facebook-core/src/main/AndroidManifest.xml), including `AD_ID` and `ACCESS_ADSERVICES_*`. Remove unused permissions and verify login-only behavior. Set `AutoInitEnabled=false` for delayed startup. [FacebookInitProvider](https://github.com/meta/facebook-android-sdk/blob/sdk-version-19.1.0/facebook-core/src/main/java/com/facebook/internal/FacebookInitProvider.kt) can still call [sdkInitialize](https://github.com/meta/facebook-android-sdk/blob/sdk-version-19.1.0/facebook-core/src/main/java/com/facebook/FacebookSdk.kt#L475-L568), which loads settings and can flush saved events. The flag alone cannot establish network silence.
- [iOS App Events](https://github.com/meta/facebook-ios-sdk/blob/v19.1.0/FBSDKCoreKit/FBSDKCoreKit/AppEvents/FBSDKAppEvents.m#L1436-L1468) can restore saved events. A Foundation purge cannot guarantee deletion of vendor-owned data. [Apple's ATT guidance](https://developer.apple.com/support/user-privacy-and-data-use/) and [SDK Settings](https://github.com/meta/facebook-ios-sdk/blob/v19.1.0/FBSDKCoreKit/FBSDKCoreKit/Settings.swift#L420-L441) take precedence over older setter examples. On iOS 17+ use OS authorization status.
- The [event reference](https://developers.facebook.com/documentation/app-events/reference), [Android constants](https://github.com/meta/facebook-android-sdk/blob/sdk-version-19.1.0/facebook-core/src/main/java/com/facebook/appevents/AppEventsConstants.kt) and [iOS constants](https://github.com/meta/facebook-ios-sdk/blob/v19.1.0/FBSDKCoreKit/FBSDKCoreKit/AppEvents/FBSDKAppEventName.m) agree on `fb_mobile_complete_registration`, `fb_mobile_tutorial_completion` and `Subscribe`. Distinguish an attempt ending (`fb_mobile_level_end`) from reaching a level (`fb_mobile_level_achieved`). Use the SDK purchase API once. Only send a completed tutorial when gameplay confirms completion.

### Quest access and ownership

- [Platform requirements](https://developers.meta.com/vr/documentation/unreal/ps-requirements/) require ownership checks when using platform features. [Client entitlement](https://developers.meta.com/vr/documentation/unreal/ps-entitlement-check/) works offline and should run within ten seconds. The initial channel upload establishes package mapping. Client entitlement alone and server verification have different access requirements.
- [Data Use Checkup](https://developers.meta.com/vr/resources/publish-data-use/) lists User ID and User Profile for the plugin and global leaderboards. Add Deep Linking for achievements, Followers for follower boards, Invites and Deep Linking for invitations, and the IAP/DLC grant for server entitlement checks and add-ons. Verify the actual dashboard grants. Test users can obscure missing approvals. Success with a zero ID is insufficient.
- [Age categories](https://developers.meta.com/vr/documentation/unreal/ps-get-age-category-api/) require Mixed Ages apps to integrate the API with User Age Group access. Gate restricted features on the result and default to restricted behavior on failure. Primarily under-13 apps cannot use features that require Data Use Checkup. The [Data Use Policy](https://developers.meta.com/vr/policy/data-use/) restricts data combination and marketing. This plan excludes all Quest data from mobile marketing.
- [Achievements](https://developers.meta.com/vr/documentation/unreal/ps-achievements/) use simple, count and bitfield semantics. [Leaderboards](https://developers.meta.com/vr/documentation/unreal/ps-leaderboards/) distinguish client and server authority. Use [Group Presence](https://developers.meta.com/vr/documentation/unreal/ps-group-presence-overview/) and [Invites](https://developers.meta.com/vr/documentation/unreal/ps-invite-overview/) for immersive experiences. v210 deprecates Rich Presence and the linked accounts API.
- [User verification](https://developers.meta.com/vr/documentation/unreal/ps-ownership/) verifies an identity separately from app entitlement. [Add-ons](https://developers.meta.com/vr/documentation/unreal/ps-iap/) and [server APIs](https://developers.meta.com/vr/documentation/unreal/ps-iap-s2s/) distinguish purchase IDs from the user and SKU used for consumption. A timeout after a successful consume can make a blind retry act on a later purchase. Compare the current purchase IDs to the ledger first.

### Foundation contracts

- [Analytics implementation](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/92fd13bc11c957eddd1d530867d30be84e7d29d4/UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSubsystem.cpp) can start with consent granted when optional. It delivers held events before announcing a grant and buffers events for unready sinks. The [public interface](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/92fd13bc11c957eddd1d530867d30be84e7d29d4/UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Analytics/EFAnalyticsSubsystem.h) exposes session ID and recent sequence metadata for the cutoff in M1.4.
- [Provider selection and queue](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/92fd13bc11c957eddd1d530867d30be84e7d29d4/UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Platform/EFPlatformSubsystem.cpp#L244-L467) treat the selected provider as a preference. A queued write can lack a user ID and can select a different provider on retry. The adapter cannot restore missing caller identity. Keep strict operations outside this queue. Generic leaderboard queries clamp counts to 1–100 and expose no cursor.

### Later integrations

- [Limited Login](https://developers.facebook.com/documentation/facebook-login/ios/limited-login) supplies an OIDC credential. [Firebase](https://firebase.google.com/docs/auth/ios/facebook-login) documents the nonce flow. [PlayFab](https://learn.microsoft.com/en-us/rest/api/playfab/client/authentication/login-with-facebook?view=playfab-rest) distinguishes `AccessToken` from `AuthenticationToken` and returns an empty friend list for the latter. The suite's [PlayFab auth](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/92fd13bc11c957eddd1d530867d30be84e7d29d4/UnrealExtendedPlayFab/Source/UnrealExtendedPlayFab/Auth/EPFAuthSubsystem.h) and [linking](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/92fd13bc11c957eddd1d530867d30be84e7d29d4/UnrealExtendedPlayFab/Source/UnrealExtendedPlayFab/AccountLinking/EPFAccountLinkingSubsystem.h) headers lack Facebook methods. Generic [Firebase native](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/92fd13bc11c957eddd1d530867d30be84e7d29d4/UnrealExtendedFirebase/Source/ExtendedFirebase/Private/Native/EFBNativeAuthBackend.cpp) and [REST](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/92fd13bc11c957eddd1d530867d30be84e7d29d4/UnrealExtendedFirebase/Source/ExtendedFirebase/Private/Rest/EFBRestAuthBackend.cpp) credential support needs end-to-end testing.
- [App Conversions API](https://developers.facebook.com/documentation/ads-commerce/conversions-api/app-events) requires an app-linked dataset, `app_data.advertiser_tracking_enabled` and ordered `extinfo` with platform marker `a2` or `i2`. Preserve empty optional positions. Do not invent missing values. A generic Foundation event lacks this context. Dual delivery uses matching name and event ID for non-install events.
- [Audience Network](https://developers.facebook.com/documentation/audience-network/setting-up/platform-setup/android/add-sdk) has separate dependencies. The AdMob [Android](https://developers.google.com/admob/android/mediation/meta) and [iOS](https://developers.google.com/admob/ios/mediation/meta) guides document bidding-only integration. No account eligibility or ad inventory has been assumed.
