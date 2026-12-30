# UnrealExtendedMeta readiness before device testing

**2026-12-30 · Meta 0.2.0 · Foundation 1.9 minimum, 1.12.0 integrated · UE 5.8**

The plugin remains experimental and disabled by default. One descriptor serves mobile Facebook services and standalone Meta Quest. The [Windows integration run](#win64-integration-with-foundation-1120) covers the desktop Off profile. The device and trusted-server gates remain separate.

Merged [main at 070a90d](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/070a90d2b0f6a118c36489dcd0c436fd45389622) into [the Meta branch at 8d57122](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/8d57122025c19acc416aaa1869fbb3273e58b075) in [0c52fcd](https://github.com/ElderDeveloper/UnrealExtendedFramework/commit/0c52fcd6113b042a18193fbddce104b99626faf4). The upgrade requires **Foundation 1.9 or newer in the 1.x series**. Update both plugin folders together and generate fresh trial snapshots. Existing native `Id` requests need no catalog.

[Setup and examples](UnrealExtendedMeta/README.md) · [Mobile](UnrealExtendedMeta/Resources/Mobile/README.md) · [Quest](UnrealExtendedMeta/Resources/Quest/README.md) · [Identity](UnrealExtendedMeta/Resources/Identity/README.md) · [Server](UnrealExtendedMeta/Resources/Server/README.md)

The checkboxes separate the Linux source checks from the Windows integration run. The labels map to the [previous 54-item implementation and release plan](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/aa9d8f1479b2330bfe0eb92deb588335f01aa1e5/META_PLAN.md). A check applies only to the work stated here. The [external validation table](#external-validation-deferred) lists remaining release gates.

## Earlier Linux validation

| Evidence | Result | What it establishes |
|---|---|---|
| [Module rules](UnrealExtendedMeta/Tests/Rules/Profile.cs) | 7 C# constructors compiled with .NET 8.0.428, 422 assertions passed | Conditional dependencies, feature combinations, rejection cases and receipt generation with simulated UnrealBuildTool inputs. Actual iOS frameworks were supplied. |
| [Runtime](UnrealExtendedMeta/Tests/Runtime/) | C++17 policy and C++20 runtime fixtures passed under the expanded validation command. ASan and UBSan reported no runtime fixture failures. | The lifecycle and catalog fixtures ran with `UE_BUILD_SHIPPING` set to both 0 and 1, using Foundation headers, provider ID lookup and Unreal substitutes. UObject reflection and world lifetime still need Unreal. |
| [Mobile](UnrealExtendedMeta/Resources/Mobile/verify_sdk.py) | 11 AAR digests checked, 5 Java combinations compiled, JVM startup queue assertions passed. 5 Apple device frameworks inspected. | Java signatures, selected Objective-C declarations, imports and privacy manifests match the pinned SDK inputs. |
| [Quest](UnrealExtendedMeta/Resources/Quest/check_sdk.py) | Platform 210.0 archive digest matched, 99 API names declared and exported for ARM64, 132 C++ assertions passed | C header checks and local responses exercise the actual identity, age, callback and group guards. No platform library was executed. |
| [Python](UnrealExtendedMeta/Scripts/validate.py) | 57 tests passed across 23 package and trial tests, 25 backend tests and 9 identity tests | The package fixtures use simulated manifests. Backend requests use local HTTP doubles, SQLite and temporary credentials. |
| [Trial projects](UnrealExtendedMeta/Scripts/trial.py) | Off, Mobile, Quest and Server projects generated in separate directories. All four config scans passed. | Target files, overlays, command generation and basic secret scanning work without a game or vendor accounts. The engine commands were printed only. |

## Local checklist

### Win64 integration with Foundation 1.12.0

- [x] Run the [offline validator](UnrealExtendedMeta/Scripts/validate.py) with Python 3.13, Clang and .NET 8.0.300. All seven module constructors passed 422 fixture checks. The policy, Quest guards, sink and both lifecycle configurations passed. The standalone lifecycle fixture uses the engine's class declaration for `UGameInstance` on the Microsoft ABI.
- [x] Run 60 Python tests with the pinned [identity dependencies](UnrealExtendedMeta/Resources/Identity/requirements.txt). All 25 trial and package tests, 26 backend tests and 9 identity tests passed. These include rejection of missing, duplicate, skipped or unexpected test rows and ledger lock release after interruption. Windows uses a nonblocking byte-range lock in the [reference ledger](UnrealExtendedMeta/Resources/Server/meta_service.py). Production deployment still targets Linux. The Windows rerun used no vendor archives.
- [x] Compile and link a [Win64 Development Editor host](UnrealExtendedMeta/README.md#win64-editor-and-saved-catalog) with UBT and UHT on UE 5.8.4. The Off profile built with Foundation 1.12.0, Discord, Firebase and PlayFab enabled. The trial also compiled both optional identity examples as game code. Renaming the Quest guard argument to `CurrentUser` resolved the MSVC C4459 name conflict.
- [x] Run all 117 expected Editor tests with NullRHI. All six Meta tests, two identity examples, one catalog fixture, 22 Foundation platform tests, 9 Discord tests, 33 Firebase tests and 44 PlayFab tests passed. The one reported warning came from the Firebase Admin clock-skew fixture. The report contained no missing or skipped cases.
- [x] Verify the [request lifecycle and exported gameplay trace](UnrealExtendedMeta/Source/ExtendedMetaTesting/Private/ExtendedMetaTesting.cpp) in Unreal. Two scoped game instances exercised account changes and cancellation. Blueprint proxy activation, reentrant cancellation and invalid photo rejection passed. JSON export and reimport preserved both requests' correlation IDs and outcomes without the synthetic names, arguments or credentials.
- [x] Run the [consumer examples](UnrealExtendedMeta/Resources/Identity/README.md) with test credentials. The PlayFab example requires the generation captured before opening the dialog, rejects an old dialog after logout and discards a delayed successful HTTP response after a second logout. The Firebase example checks credential shape and case-sensitive user identity.
- [x] Run `ExtendedFoundation.Platform.QueuedWriteAccounts`, save a [real catalog asset with synthetic data](UnrealExtendedMeta/Tests/Trial/MetaTrialCatalog.cpp), then run `EFAssetAudit -Providers -RequireComplete` in a separate process without explicit roots. The report marked `/Game/MetaTrialCatalog` as referenced by `Meta / Extended Platform catalog`, with one package visited and zero coverage gaps.

### Foundation 1.9 upgrade

- [x] Compare all 140 Foundation files used for verification with the Git blobs from the merged main revision. Check version guards in the runtime, server and editor. Reject old, mixed and unsupported major versions in [validation and trial setup](UnrealExtendedMeta/Scripts/check_foundation.py).
- [x] Exercise [direct catalog writes](UnrealExtendedMeta/Source/ExtendedMeta/Private/EMetaCatalog.cpp) for simple achievements and signed 64-bit scores. Verify separate kinds, exact store spelling, implicit IDs, collisions, unknown IDs, mixed input forms and unchanged native calls. The [fixture](UnrealExtendedMeta/Tests/Runtime/CatalogChecks.inl) uses Foundation's provider lookup and a simulated loader.
- [x] Exercise cancellation, account changes, changed settings, failed or late loads, reverse delivery and release of every simulated lease. Check that no rejected lookup reaches the bridge. The load and store callback share a deadline and request ID.
- [x] Inspect [Asset Inspector integration](UnrealExtendedMeta/Source/ExtendedMetaEditor/Private/ExtendedMetaEditor.cpp). Run the catalog source collector with stand-ins for unset, duplicate, script and subobject paths. Register only for explicit provider scans outside cook. See [Quest setup](UnrealExtendedMeta/Resources/Quest/README.md#direct-catalog-writes) for additional target roots.
- [x] Exercise non-Shipping request tracing with simulated observers. Check separate operation numbers, restored callback scope, nested requests, timeouts, cancellation and fixed labels. Keep sensitive reply maps and rows transient. The Shipping fixture runs without any trace API.
- [x] Exercise [Quest account transitions](UnrealExtendedMeta/Resources/Quest/quest_guard_tests.cpp) and review the exact provider and user filter against Foundation. Confirm same-user resume, anonymous writes and unrelated providers survive. Check case-sensitive UID matching in the [Firebase example](UnrealExtendedMeta/Resources/Identity/EMetaFirebaseExample.h).
- [x] Run six required Editor tests, including [catalog writes](UnrealExtendedMeta/Source/ExtendedMetaTesting/Private/EMetaCatalogTests.cpp), trace privacy and audit roots. Validate synthetic reports with each required test omitted in turn.

### A · Build profiles

- [x] **A1, A5** Inspect the [descriptor](UnrealExtendedMeta/UnrealExtendedMeta.uplugin), module entry points, generated header order, server and editor exclusions, and public header isolation. Keep Foundation as the only required Extended dependency. The existing gameplay quest plugin is unrelated.
- [x] **A2** Record candidate versions, Android and iOS license notices, [Android hashes](UnrealExtendedMeta/Resources/Mobile/Android.sha256), [Apple archive hashes](UnrealExtendedMeta/Resources/Mobile/install_ios.py) and Quest digest. Keep vendor binaries outside source control.
- [x] **A3, A4** Execute the [actual build rules](UnrealExtendedMeta/Source/ExtendedMeta/ExtendedMeta.Build.cs) with fixture target settings. Cover all 16 combinations of Events, Login, Sharing and Ads on each phone platform, including rejection of an empty profile. Check Quest with and without XR and all four combinations of server switches.
- [x] **A5, A6** Exercise Mobile → Quest → Mobile in one scratch tree. Reject conflicting SDK ownership, phone credentials in Quest, Horizon IDs in Mobile, invalid IDs, incorrect platform selection and development ads in Shipping. Check the generated Android photo authority and iOS callback switches.
- [x] **A7.M, A7.Q** Prepare independent [target overlay examples](UnrealExtendedMeta/Resources/Targets/) and development smoke commands for the first device runs. Leave credentials blank. Keep protected access closed when the platform is unavailable.

| Profile | Intended artifact | Selection and limits |
|---|---|---|
| Off | Desktop and editor | Portable APIs. Android Off explicitly disables OculusPlatform. |
| Mobile | Android phone or iOS | `MetaPhone` selects only enabled phone services. Public ID and client token belong in this overlay. |
| Quest | Standalone Android ARM64 | `MetaQuest` requires one external OculusPlatform plugin, its own MobileAppId and asynchronous initialization. |
| Server | Dedicated Unreal server | `MetaServer` trial selects the server target with both remote operations off. Secrets belong on the trusted host. |

### B · Foundation and Blueprint integration

- [x] **B1, B2** Review Foundation 1.9 dependencies, developer settings, portable result and capability types, [subsystem](UnrealExtendedMeta/Source/ExtendedMeta/Private/EMetaSubsystem.cpp) ownership and disabled responses.
- [x] **B3, B4** Exercise inline, repeated, cancelled, late and account-invalidated completions using [real request method bodies](UnrealExtendedMeta/Scripts/check_runtime.py) and Foundation pending calls. Reject success at the deadline even if the timeout ticker has not fired.
- [x] **B4, B5** Review [Blueprint actions](UnrealExtendedMeta/Source/ExtendedMetaBlueprints/Private/EMetaAsyncAction.cpp) and prevent direct measurement commands from bypassing the sink. Block competing identity transitions. Logout can supersede a pending login.
- [x] **B6, B7** Inspect the status and notification fields and run [Unreal automation](UnrealExtendedMeta/Source/ExtendedMetaTesting/Private/ExtendedMetaTesting.cpp) for two game instances, parent-channel forwarding, account changes and consent transitions. Keep tokens, proofs and social payloads on the owning callback.

### M1 · Mobile measurement

- [x] **M1.1** Inspect provider removal, permission rules and pre-initialization flags in the mobile templates. Add the iOS AEM startup opt-out. Check persisted settings before configuring CoreKit and set runtime options after its delegate has configured dependencies.
- [x] **M1.2** Exercise all 32 combinations of consent, age eligibility, regional eligibility, tracking requirement and authorization in the [policy test](UnrealExtendedMeta/Tests/policy.cpp). The game supplies the policy decisions. iOS also checks ATT for tracking.
- [x] **M1.3, M1.4** Run the [actual sink](UnrealExtendedMeta/Source/ExtendedMeta/Private/EMetaSink.cpp) with simulated collection state. Reject older sequences, foreign sessions, disabled sinks, revoked tracking and the rest of a batch after reentrant revocation. Protect another sink that already owns the same name.
- [x] **M1.5, M1.6** Exercise all six allowed mappings, opaque IDs, amount and currency validation, field filtering and duplicate purchase suppression. The backend still owns durable transaction identity.
- [x] **M1.7** Exercise the Android startup queue on the JVM for timeout, cancellation, bounded admission, ordering and stale callbacks. Document the limits of cancelling data already handed to Facebook.

### M2 · Mobile identity and sharing

- [x] **M2.1** Run the [trusted verifier](UnrealExtendedMeta/Resources/Identity/facebook_verifier.py) against synthetic Graph responses and locally signed test credentials. Check audience, issuer, expiry, nonce, one-use attempts, replay, concurrency and redacted failures. Keep Limited Login credentials out of the classic Graph path.
- [x] **M2.2, M2.4** Compile Events, Login, Sharing, Ads and All as isolated Java variants. Inspect selected Apple login, URL, purchase and sharing selectors. Review HTTPS link handling, image bounds, dialog cancellation and the difference between dialog completion and a confirmed share.
- [x] **M2.3** Review [optional Firebase and PlayFab host examples](UnrealExtendedMeta/Resources/Identity/) for explicit account linking, session checks, credential type and raw nonce handling. Preserve the guest on conflict. No provider session was created.

### Q1 and Q2 · Quest Platform

- [x] **Q1.1, Q1.2, Q1.2A** Inspect the GameInstance callback, single vendor message pump, ownership request and timeout paths. Exercise missing identities, all 27 expected/current/returned user combinations and four age responses against the SDK headers. Mixed Ages permits restricted operations only for a verified adult.
- [x] **Q1.3, Q1.6** Review [Foundation provider routing](UnrealExtendedMeta/Source/ExtendedMetaQuest/Private/EMetaQuestProvider.cpp). Bind direct requests to the current account. Exercise stale submissions, account changes and reused native request IDs with [production guards](UnrealExtendedMeta/Resources/Quest/quest_guard_tests.cpp).
- [x] **Q1.4, Q1.5, Q1.7** Inspect [achievement and leaderboard calls](UnrealExtendedMeta/Source/ExtendedMetaQuest/Private/EMetaQuestScores.cpp) against the C API. Separate client-write lists from read lists, support 64-bit scores and keep uncertain count increments out of blind retries. Prepare the readback procedure.
- [x] **Q2.1–Q2.3** Exercise superseded presence requests and stale leave notifications. Inspect destination filtering, invite permissions, launch types and queued joins. The game must authorize and connect the actual session.
- [x] **Q2.4, Q2.5** Review [product, checkout and restore paths](UnrealExtendedMeta/Source/ExtendedMetaQuest/Private/EMetaQuestCommerce.cpp). Verify the server ledger with repeated IDs, missing or shared IDs, ambiguous consumption, a second purchase of the same SKU, worker interruption, expiry and revocation.

### S · Trusted services

- [x] **S1, S5** Exercise the [WSGI factory and routes](UnrealExtendedMeta/Resources/Server/test_routes.py) through request parsing, bearer scope, timestamp, replay, serialization, SQLite and simulated HTTPS responses. Inspect the Unreal server relay and its scoped HTTP mock.
- [x] **S2** Validate the order of proof, app entitlement, paginated purchase reads and consumption. Ignore remote pagination origins. Record the credit and consume intent atomically. Withhold spendable consumables until confirmation, including after a crash or manual reopening.
- [x] **S3, S4** Exercise mobile-only conversions with 16 ordered device fields, consent revisions, changed duplicate inputs, expiry, bounded retries, revocation and restart. Identical decision retries preserve the original cutoff. A conflicting retry fails.
- [x] **S5** Review the [sandbox harness](UnrealExtendedMeta/Resources/Server/sandbox_check.py) for explicit opt-in and test-only inputs. Keep live requests and production delivery disabled.

### X and R · Optional integrations and delivery

- [x] **X1, X2** Check separate Android bidding dependencies, demo inventory and Shipping rejection. Review the iOS mediation sample and leave rewards untrusted. The sample does not establish eligibility or delivery.
- [x] **X3, X4** Inspect optional XR dependency selection and diagnostic calls. Keep hand tracking, passthrough, scene data and spatial anchors with their existing Unreal or vendor APIs.
- [x] **R1, R2** Review [Meta Doctor](UnrealExtendedMeta/Source/ExtendedMetaEditor/Private/ExtendedMetaEditor.cpp), align server credential checks and exercise the [auditor](UnrealExtendedMeta/Scripts/audit.py) with synthetic secrets, duplicate metadata, debug provisioning, wrong libraries, absent privacy manifests and callback collisions.
- [x] **R3, R4** Generate four project snapshots, inspect Development and Shipping command lines, and reject empty, duplicate, skipped or unsuccessful automation reports. Parse the [workflow](.github/workflows/extended-meta.yml) and its shell steps locally.
- [x] **R5, R6** Update setup instructions, limits, rollback notes, dependency guidance and the evidence below. Keep unverified options off by default.

## Reproduce the local pass

Run from the repository root with both plugins present at the same revision. The basic pass uses Linux, Python 3.11+ and a C++20 compiler. The expanded pass uses a .NET 8 SDK, Java 17, GNU readelf, local vendor files and the optional [identity dependencies](UnrealExtendedMeta/Resources/Identity/requirements.txt). See the [mobile cache guide](UnrealExtendedMeta/Resources/Mobile/README.md) for filenames. The checks never need dashboard credentials.

```sh
python3 -B UnrealExtendedMeta/Scripts/validate.py

python3 -B UnrealExtendedMeta/Scripts/validate.py --identity --rules --sanitize \
  --android-cache "$ANDROID_CHECK_CACHE" --ios-sdk "$EXTENDED_META_IOS_SDK" \
  --quest-archive "$QUEST_PLATFORM_ARCHIVE"

work=$(mktemp -d)
for profile in Off Mobile Quest Server; do
  python3 -B UnrealExtendedMeta/Scripts/trial.py "$work/$profile" --profile "$profile" --engine "$work/UE" --print-only
  python3 -B UnrealExtendedMeta/Scripts/audit.py --config "$work/$profile/Config"
done
```

The placeholder engine path exercises command generation only. The [C# fixtures](UnrealExtendedMeta/Tests/Rules/Fixture.cs) supply target settings and collect dependencies and receipt files. They do not discover Unreal plugins or merge INI files. [Runtime fixtures](UnrealExtendedMeta/Tests/Runtime/) substitute containers, settings and a clock for selected engine types. They compile production logic but cannot validate UHT, reflection, the game thread, UObject destruction or real OS callbacks.

For the [Win64 integration run](UnrealExtendedMeta/README.md#win64-editor-and-saved-catalog), use a fresh trial with `--editor-only --catalog-audit --with-providers`. Check both `Saved/MetaReport/index.json` and `Saved/MetaReport/catalog.json`. The recorded run used UE 5.8.4 with SDK discovery disabled for the editor process after the build. No vendor SDK or account was required.

## External validation deferred

These checks are outside this local pass. The [previous plan](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/aa9d8f1479b2330bfe0eb92deb588335f01aa1e5/META_PLAN.md) retains the full acceptance criteria. Use separate test apps and redact all evidence.

| First real run | Conditions that still matter |
|---|---|
| UE 5.8 Editor, Off and Server | Verify two simultaneous PIE instances, a consuming Blueprint graph and plugin disablement. Build the Development and Shipping game and server targets and exercise the dedicated server HTTP mock. Scoped game instances cover the subsystem tests, while multi-PIE and packaged behavior still require separate runs. |
| Android and iOS | Build signed phone artifacts. Inspect merged permissions, shrinker rules, embedded frameworks, callbacks and staged IDs. Measure pre-consent traffic and vendor queue replay after offline revocation and restart. A native dialog whose result is lost can leave new dialogs busy. |
| Quest | Confirm ownership begins within ten seconds of process launch, including splash time. Exercise channel, grant, offline, denial, age, account change, pause and resume paths. Check native and catalog-based scores and unlocks, cooked catalog availability, lease release on cancellation, account transitions with two providers, invitations and stale sessions. |
| Store, identity and backend | Review redistribution terms, validate store submissions, provider redirects and guest recovery, test sandbox receipts and verify conversions in Events Manager. Deploy the reference ledger only with a trusted session, retention rules and operator recovery. SQLite locks are single-host. The sample identity attempt cache is single-process. |
| Optional functionality | Ads remain test-only. XR exposes diagnostics. Subscriptions, automatic account linking and overlapping SDK/server attribution remain outside the implemented scope. No Quest identifiers or store events may enter mobile marketing. |

## Evidence register

Checked 2026-12-30. These are candidate versions and documented constraints. Recheck the platform policies when submitting a build.

### Engine and packaging

- **UE 5.8** — [Target rules](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-build-tool-target-reference?application_version=5.8) describe `CustomConfig` for same-platform variants, plugin enable/disable lists and `AdditionalData` for passing values to build rules. [Module rules](https://dev.epicgames.com/documentation/en-us/unreal-engine/module-properties-in-unreal-engine?application_version=5.8) support conditional receipt entries and staged dependencies. Neither an Android allowlist nor a late module load separates two Android packages. The optional vendor dependency still needs validation in a real target build.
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
| Automatic AEM setup | — | `FBSDKAemAutoSetupEnabled` |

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

- [Analytics implementation](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/070a90d2b0f6a118c36489dcd0c436fd45389622/UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSubsystem.cpp) can start with consent granted when optional. It delivers held events before announcing a grant and buffers events for unready sinks. The [public interface](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/070a90d2b0f6a118c36489dcd0c436fd45389622/UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Analytics/EFAnalyticsSubsystem.h) exposes session ID and recent sequence metadata for the cutoff in M1.4.
- [Provider selection and queue](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/070a90d2b0f6a118c36489dcd0c436fd45389622/UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Platform/EFPlatformSubsystem.cpp#L244-L501) use preferences for initial selection. A queued write binds to a supporting, signed-in store with a known user. Bound writes cannot migrate to another provider. A different user cancels the write. Pre-login or otherwise unbound writes still follow normal routing on retry. Use direct Quest requests for a required store and `ExpectedUser` for an explicit account. Generic leaderboard queries clamp counts to 1–100 and expose no cursor.
- [Tracked loading](UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Assets/EFAssetLoadSubsystem.h) defers accepted requests, including resident data. The [asset guide](UnrealExtendedFoundation/Docs/AssetManagement.md) covers leases, explicit dependency scans and their limits. An audit root alone cannot guarantee that the cooked package contains the catalog.
- [Gameplay traces](UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Messages/EFGameplayTrace.h) correlate asynchronous work within a game instance. Meta emits only fixed stages and outcomes while an observer is active. Trace IDs are local diagnostics.

### Later integrations

- [Limited Login](https://developers.facebook.com/documentation/facebook-login/ios/limited-login) supplies an OIDC credential. [Firebase](https://firebase.google.com/docs/auth/ios/facebook-login) documents the nonce flow. [PlayFab](https://learn.microsoft.com/en-us/rest/api/playfab/client/authentication/login-with-facebook?view=playfab-rest) distinguishes `AccessToken` from `AuthenticationToken` and returns an empty friend list for the latter. The suite's [PlayFab auth](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/070a90d2b0f6a118c36489dcd0c436fd45389622/UnrealExtendedPlayFab/Source/UnrealExtendedPlayFab/Auth/EPFAuthSubsystem.h) and [linking](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/070a90d2b0f6a118c36489dcd0c436fd45389622/UnrealExtendedPlayFab/Source/UnrealExtendedPlayFab/AccountLinking/EPFAccountLinkingSubsystem.h) headers lack Facebook methods. Generic [Firebase native](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/070a90d2b0f6a118c36489dcd0c436fd45389622/UnrealExtendedFirebase/Source/ExtendedFirebase/Private/Native/EFBNativeAuthBackend.cpp) and [REST](https://github.com/ElderDeveloper/UnrealExtendedFramework/blob/070a90d2b0f6a118c36489dcd0c436fd45389622/UnrealExtendedFirebase/Source/ExtendedFirebase/Private/Rest/EFBRestAuthBackend.cpp) credential support needs end-to-end testing.
- [App Conversions API](https://developers.facebook.com/documentation/ads-commerce/conversions-api/app-events) requires an app-linked dataset, `app_data.advertiser_tracking_enabled` and ordered `extinfo` with platform marker `a2` or `i2`. Preserve empty optional positions. Do not invent missing values. A generic Foundation event lacks this context. Dual delivery uses matching name and event ID for non-install events.
- [Audience Network](https://developers.facebook.com/documentation/audience-network/setting-up/platform-setup/android/add-sdk) has separate dependencies. The AdMob [Android](https://developers.google.com/admob/android/mediation/meta) and [iOS](https://developers.google.com/admob/ios/mediation/meta) guides document bidding-only integration. No account eligibility or ad inventory has been assumed.
