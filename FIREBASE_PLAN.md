# UnrealExtendedFirebase — implementation plan

**30 December 2026 · Beta 0.1.0.** The [plugin descriptor](UnrealExtendedFirebase/UnrealExtendedFirebase.uplugin) now declares eight modules. The [runtime](UnrealExtendedFirebase/Source/ExtendedFirebase/Private/ExtendedFirebaseModule.cpp) requires Foundation 1.8 or newer in the 1.x series. See the [setup and test guide](UnrealExtendedFirebase/README.md) for the implemented configuration and the [roadmap](#17-roadmap) for release gates.

The original design review on 10 December compared UEF `main` at `f32c8b9` (Foundation 1.3.0) with the UE 5.6 and 5.8 launcher installs, Firebase sources and provider documentation. Section 1 records those design decisions and their historical version assumptions.

`UnrealExtendedFirebase` brings Firebase to the Extended suite in three layers:

- **Client services for games:** Authentication, Cloud Firestore, Realtime Database, Cloud Storage, Cloud Functions, Remote Config, App Check, Analytics, Cloud Messaging, Installations and crash reporting. Each service has one API and two back ends: the official **Firebase C++ SDK** (downloaded and dropped in by the developer, never committed), used on Android and iOS, and a **REST back end** that needs no SDK, used on desktop, where Google supports the C++ SDK for development only.
- **A server and tools layer,** `ExtendedFirebaseAdmin`, for machines the developer runs: dedicated servers, build machines and the editor. Google publishes no C++ Admin SDK, so this layer calls Google's REST APIs with a service account, on `FEFHttpOperation` and the engine's OpenSSL.
- **Foundation contracts:** a platform provider (cloud files, stats, leaderboards, achievements, presence), an analytics sink, message channels, `Extended.Status`, `FEFResult`, async Blueprint nodes and settings pages. Game code written against the foundation reaches Firebase without Firebase-specific calls.

---

## 1. What the checks changed

Claims that a check confirmed are not listed. Sources: the UEF code at `f32c8b9`, the engine installs under `C:\Program Files\Epic Games\UE_5.6` and `UE_5.8` (the 5.6 install has headers only, so engine behaviour is read from the 5.8 source and checked against the 5.6 headers), the Firebase SDK repositories and Google's documentation as of 2026-12-10.

### 1.1 First check

Rows that the second check corrected show the plan as it now stands.

| Area | First draft | Found | Plan now |
|:--|:--|:--|:--|
| Engine's own Firebase plugin | Not mentioned | UE 5.6 and 5.8 ship `Engine/Plugins/Runtime/Firebase` (push notifications only, Android and iOS, off by default). With `[Firebase] FirebaseEnabled=True` it adds `firebase-messaging 23.0.8` and the google-services Gradle plugin on Android. On iOS it links ten Firebase Apple SDK 10.29.0 frameworks whenever the plugin is enabled. | The two plugins exclude each other on mobile; the build stops with a message when both are on (§5.9). The plugin keeps the engine's `Build/Android/google-services.json` convention. |
| Linux client | Native SDK on Linux | UE compiles Linux code with `-nostdinc++` and links its own `libc++.a` and `libc++abi.a` (`LinuxToolChain.cs`). The SDK's prebuilt Linux libraries come in `cxx11` and `legacy` folders, the two string ABIs of GNU libstdc++, and are not built position-independent (firebase-cpp-sdk#748). Its API passes `std::string`, `std::vector` and `std::function` across the library boundary. | Linux clients use the REST back end (§5.5). |
| Desktop support level | Native SDK on Win64, Linux and macOS, with a "Beta" note in Project Settings and the log | Google's C++ setup guide calls desktop support a beta feature for development workflows, "not for publicly shipping code"; the SDK's readme and Google's games page say the same. | Shipped desktop builds use the REST back end by default; the native desktop back end is for development, or for projects that accept Google's terms (§4.3, D2). |
| SDK version facts | "v14.x" libraries with libcurl 8.23.0, the Realtime Database on libcurl's WebSocket and TLS through the OS trust stores, marked Confirmed, with a list of Win64 system libraries | True for 14.2.0 (17 November 2026) only: 14.0.0 and 14.1.0 still bundle curl 7.73 with uWebSockets. Firestore's gRPC appears to keep its own trust store (the 14.1.0 security fix removed roots from it), so the OS policy covers curl, not Firestore. The Win64 list misses `dbghelp` (Firestore) and `icu` (Remote Config). | Pin 14.2.0 (D1); facts with sources in §5.1. |
| Desktop analytics | macOS uses the native SDK | The C++ SDK's Analytics is a stub on every desktop platform, as are Installations, Messaging and UMP. The GA4 Measurement Protocol cannot feed a Firebase app stream without the Firebase SDK on the device: app streams need an `app_instance_id` from that SDK. | Every desktop platform uses the Measurement Protocol with a GA4 **web** stream and its own `client_id` (§8.9). |
| Installations | Native SDK on every platform | A stub on desktop (the SDK's readme). | Native on Android and iOS, the Installations REST API elsewhere (§8.12). |
| iOS dependencies | CocoaPods or xcframeworks | Firebase 12 was the last major version Google published to CocoaPods; the Apple SDK now comes through Swift Package Manager or a prebuilt XCFramework zip. UBT uses neither package manager. | The prebuilt XCFramework zip, at the Apple SDK version the C++ release names (§5.8). |
| OpenSSL drift | A possible OpenSSL 1.1.1 vs 3.x difference between 5.6 and 5.8, to verify in Phase 0 | Both 5.6 and 5.8 ship OpenSSL 1.1.1t. 5.6 links libcurl 8.12.1 and 5.8 libcurl 8.15.0; both zlib 1.3. | EVP-only crypto kept (it works on 1.1.1 and 3.x); no version guards needed today. |
| Bundled libraries | The SDK's static libraries carry zlib, OpenSSL or BoringSSL, curl, abseil, protobuf and gRPC symbols that may clash with the engine's; `ExtendedFirebase` must not depend on the engine's OpenSSL and curl modules | The SDK's packaging hides those libraries' C symbols and renames their C++ namespaces (`f_b_` prefix). Unreal users have still reported duplicate symbols: `absl` against the engine's WebRTC library (Pixel Streaming) and gRPC against another plugin. Separate modules do not help in a monolithic build, which links everything into one executable. | Phase 0's monolithic link test also runs with Pixel Streaming on (§5.4); desktop defaults to REST, so only projects that choose Native on desktop are exposed. |
| Android ABIs | arm64-v8a, armeabi-v7a, x86_64 | UE 5.6 and 5.8 build Android for arm64 and x64 only. UE 5.6 defaults: min SDK 26, target SDK 34. | armeabi-v7a dropped. |
| iOS config file | Staged with `RuntimeDependencies` | Runtime dependencies are staged under the cooked data folder, not the bundle root where Firebase looks. UBT 5.6 has `ModuleRules.AdditionalBundleResources`. | `GoogleService-Info.plist` is a bundle resource (§5.8). |
| iOS push callbacks | `FIOSCoreDelegates` | `FIOSCoreDelegates` has `OnOpenURL` and push-notification filters. The APNs token and remote-notification callbacks are on `FCoreDelegates`. | Both used, as listed in §5.8. |
| Secrets in packaged builds | `EFSecret` values "are blocked from loading out of `Default*.ini` in packaged non-server builds" | `UEFDeveloperSettings` only warns in the editor; `FindShippedSecrets()` returns nothing outside the editor. Clearing a field at load does not remove the value from the staged `Default*.ini`, which ships. | No settings field holds a secret: development secrets come from the credential store, the environment or the command line (§10.5). The cook check calls `FindShippedSecrets()` on each Firebase settings object and also reads the target platform's config (§13). |
| Platform layer | Phase 5's exit: the platform layer "queues writes before sign-in, and falls back to Local when unconfigured" | `UEFPlatformSubsystem` queues only achievement, stat and leaderboard writes; reads and cloud storage fail at once with `NotAvailable`. Outside the editor, a registered provider that *supports* a feature keeps the Local provider from taking it; in the editor the first available provider in `ProviderOrder` wins, and Local comes before unlisted providers. `UESaveSubsystem` checks `IsFeatureAvailable(CloudStorage)` and returns `NotAvailable` without retrying. | `SupportsFeature` follows the settings and the back end's abilities; setup lists Firebase before Local; cloud saves need a signed-in user first (§10.1). |
| Message bus | "`UEFMessageSubsystem` retains recent messages" | It keeps channel, payload type and listener count, not payloads. Payload fields do leave the process when a channel is in `ForwardedMessageChannels`: they become analytics attributes. | Rule kept (no tokens in payloads), reason corrected. |
| Remote Config channels | §5.7 used `RemoteConfig.Updated`, §7.2 listed only `RemoteConfig.Activated` | The draft contradicted itself. | Both channels exist (§10.2). |
| Analytics consent | Mapped inside the sink | `IEFAnalyticsSink` has no consent call: `UEFAnalyticsSubsystem` gates delivery and calls `DiscardPending()` on Denied. The native mobile SDK records automatic events by itself. | The sink subsystem applies the current consent at start-up and then binds a `UFUNCTION` to `UEFAnalyticsSubsystem::OnConsentChanged`, a dynamic delegate that is not broadcast for the consent loaded from disk; mobile builds start with collection off when consent is required (§8.9). |
| Reserved event names | Reserved prefixes (`firebase_`, `google_`, `ga_`) dropped; reserved event names not covered | The foundation records `session_start`, a reserved GA4 event name. GA4 also reserves the `_` and `gtag.` prefixes. | The sink renames reserved names and prefixes (§8.9). |
| Keyless servers | Metadata server means "zero static key files" | True for access tokens. Minting custom tokens or signing URLs without a private key needs the IAM Credentials `signJwt`/`signBlob` API and the Service Account Token Creator role. | Added (§9.2). |
| Topic subscriptions from servers | Not covered (Admin sends to topics only) | Instance ID topic APIs (`iid/v1:batchAdd` and others) are deprecated, closed to new users from 1 January 2027 and shut down on 29 September 2027. The replacement is `fcm.googleapis.com/v1/projects/{p}/registrations/{registration}/topicSubscriptions`, where the registration is an installation id or a token. | Admin uses only the new API (§9.5). |
| Cloud Storage billing | Cloud storage on by default | Since 3 February 2026, Cloud Storage for Firebase needs the Blaze plan; Spark projects lost access. Default buckets provisioned on or after 30 October 2024 (Google's FAQ says "after September 2024") are `<project>.firebasestorage.app`. | Every platform feature is opt-in (§10.1); setup docs say so. |
| Lint script | Phase 0 checks the `Scripts/lint_repository.py` rules, if present | `Scripts/` was deleted in UEF commit `16cb13a` ("cleanup"), together with `Templates/ExtendedPlugin/` (13 template files) and `.github/workflows/lint.yml`. `ARCHITECTURE.md` and `README.md` still cite them. The lint checked copyright lines, `[CoreRedirects]` syntax, `.uplugin` plugin dependencies and cross-module includes, which a build does not. | Phase 0 applies those conventions by hand (§17); Decision D8. |
| Dedicated server checks | Phase 6 exit gate on a Server target | The 5.6 and 5.8 launcher installs build Game and Editor targets only (`InstalledPlatformConfigurations`). Server targets need a source-built engine. | Admin is tested in editor automation and Game targets; server builds wait on Decision D4. |
| Build machine | Asks whether mobile toolchains are ready | No Android, iOS or Linux platform component is installed in either engine, no Android SDK/NDK or Linux toolchain variables are set, and there is no Mac. | Mobile work is its own phase (Phase 9), blocked on Decision D3. |
| Opt-in | Not mentioned | UEF plugins set no `EnabledByDefault`, so every project that does not disable a new UEF plugin compiles it (PawnStarz disables Quest, Save and Debug by name). Six projects follow UEF `main`. | `"EnabledByDefault": false` (§2.3, rule 9). |
| Values in Blueprint | `FEFBValue` holding `Array` and `Map` values in C++ and Blueprint | UHT does not allow a USTRUCT to contain arrays of itself. | `FEFBValue` is a handle to shared data like the foundation's `FEFJsonValue`, but immutable: copies of an `FEFJsonValue` share contents that either copy can change (§6.1). |
| Admin on listen servers | "Listen Server" listed as an Admin host | A listen server is a player's machine. | Admin runs only on machines the developer controls; co-op games use Cloud Functions (§9.1). |
| Security Rules | Not mentioned | Client writes go straight to Firestore, Realtime Database and Storage. | Rules templates ship with the plugin and the emulator suite runs against them (§14). |
| Cook hook | `FEditorDelegates::PreBeginPIE` and "cook/package validation" | PIE start is not a cook. `UE::Cook::FDelegates::CookByTheBookStarted` (`UObject/ICookInfo.h`) is deprecated in 5.5 and removed in 5.8; both engines have `CookStarted`. | The security check runs on `CookStarted` for cook-by-the-book (§13). |

### 1.2 Second check

| Area | Plan before | Found | Plan now |
|:--|:--|:--|:--|
| Build switches | `ConfigCache.ReadHierarchy` in the Build.cs; Phase 0 checks the rebuild | UBT records config values only for `[ConfigFile]` fields of the target rules, so a section edited after a build leaves the makefile valid and the switches stale. | The ini files are listed in `ExternalDependencies`, and the runtime compares the compiled switches with the settings (§5.3). |
| Native back end in the editor | `-FirebaseBackend=Native` lets one editor build run both back ends | Under `Auto` the editor never linked the SDK, so the override had nothing to run. | `bLinkSdkInEditor`, on by default; Native without an SDK logs an error and runs REST (§4.3, §5.2). |
| Win64 toolchain | Phase 0 records the oldest MSVC that links | UE 5.6 prefers MSVC 14.38; UE 5.8 refuses 14.44 builds before 35211. The machine has 14.38.33130 and 14.44.35207. Windows' own `icu.lib` has the same name as the engine's ICU 64.1. | A toolset both engines accept, chosen per engine (D21); the system ICU named by full path (§5.4). |
| Firestore misuse | Not covered | Firestore's C++ SDK throws `std::invalid_argument` and `std::logic_error`; UE game targets compile without exceptions, so the process terminates. | Shared checks arguments first (§6.5); the native module compiles with exceptions and catches what is left (§11.2). |
| iOS build | `aps-environment` from the project setting; `.xcframework.zip` files; Crashlytics' Xcode script; email links on `OnOpenURL` | A Mac host writes no `aps-environment`, and no setting adds App Attest; UBT needs one `<Name>.xcframework/` per zip; there is no hook for a script phase; universal links need 5.8's off-by-default `WITH_IOS_UNIVERSAL_LINKS`; UE takes over the notification-center delegate after Firebase. | A ready-made entitlements file, extracted xcframeworks and the `Swift` module, dSYM upload outside Xcode, email links out of scope, notifications read from UE's delegates (§5.8). |
| Android build | Firebase's `RequestPermission`; symbols from `libUnreal.so` | `RequestPermission` prompts only on iOS; the unstripped library is `Binaries/Android/<Target>-arm64.so`, copied as `libUnreal.so` under `Intermediate/Android`; some devices have no Google Play services; Play needs target API 36. | `AndroidPermission`; the symbol path fixed; REST when Play services are missing; the target raised (§5.7). |
| Cook check | `CookByTheBookStarted`; fails Shipping cooks | Removed in 5.8. A cook cannot tell the target configuration. `FindShippedSecrets()` is a member function that reads only the config the editor loaded, and only string fields. | `CookStarted` with `GetCookType()`; the packaging setting decides between failing and warning; each settings object and each target platform's config checked (§13). |
| Logs | `EF_LOG` categories; query stripping covers `auth=` | `EF_LOG` writes only to its own files, is compiled out of Shipping and lives in a module that loads after PostConfigInit. `LogHttp` prints full URLs on failures and headers at VeryVerbose. `FEFHttpOperation` keeps URL paths, which hold FCM tokens, installation ids and uids. | `UE_LOG` categories; tokens kept out of paths where an API allows; log-safe URLs in Foundation 1.4; the remaining leak named (§6.4, §14). |
| Platform provider | A feature table | Missing: `GetLocalUser`, achievement progress, leaderboard windows, sort direction and ranks, cloud file names, per-call timeouts, queued writes that reach the next user. | The full contract (§10.1); D18, D22. |
| HTTP | In-memory bodies, no streaming | Also: POST and PATCH are never retried by default; 412 and 308 end as failures; repeated query keys cannot be expressed; JSON replies keep text only; no progress. | A retry policy per call (§11.3) and protocol handling in the REST client (§7); Foundation 1.4 adds streaming, progress and accepted statuses (§10.6). |
| Analytics | `session_id` from the foundation session's start; `engagement_time_msec` required; `Ga4ApiSecret` cleared in Shipping | The foundation's session id is a GUID and its start time is private; engagement time is recommended, not required; no config field can hold the secret safely; `Flush(true)` must persist. | A derived session number, engagement from window focus, no secret field, a persisted flush (§8.9). |
| Authentication over REST | Email linked through `accounts:update`; a 401 means refresh; Game Center through `signInWithIdp`; Microsoft tokens | Email enumeration protection, on by default since September 2023, blocks linking through `accounts:update`. Identity Toolkit answers 400 with reason codes. Game Center has `accounts:signInWithGameCenter`. Firebase does not accept Microsoft access tokens. | Corrected table and error mapping (§8.2, §6.2). |
| App Check | Debug token from `FIREBASE_APP_CHECK_DEBUG_TOKEN`; header on data calls | The C++ SDK reads `FIREBASE_APPCHECK_DEBUG_TOKEN` and three other sources. The web SDK also sends App Check on Auth calls; the Realtime Database takes it as `ac=`; Installations and the Remote Config fetch take none. | §7, §8.8. |
| Remote Config | Fetch API "not public"; no realtime over REST; no cost | The fetch is in Google's discovery document. The web SDK streams update notices from an undocumented endpoint. Fetches above 100,000 a day are billed since 1 September 2026. Conditions based on Analytics never match REST clients. | §8.7, §15.3, D26. |
| Messaging | Token calls | C++ 13.12.0 and FCM's v1 API moved to registration by installation id; the token calls are deprecated. | Registration by installation id (§8.10, §9.5, D24). |
| Storage over REST | Lists carry size and time | List replies hold names only; one write a second per object name; resumable uploads answer 308; Blaze only. | §8.5, §10.1. |
| Realtime Database | A 401 means refresh; increments over REST | A 401 also means a rules denial; the REST guide documents only the `timestamp` server value; a 412 carries the current value and ETag. | §7, §8.4, §11.7. |
| Callables | Errors mapped by code | Errors carry `status` and no `code`, and the body wins over the HTTP status; limited-use tokens are flagged, not rejected; streaming callables exist. | §8.6. |
| Codecs | The USTRUCT codec "mirrors" the foundation's; nanosecond timestamps | The foundation's converter writes Blueprint display names, dates as text and tags as objects. Firestore stores microseconds, writes NaN and infinities as strings and rejects arrays of arrays. | Explicit lists of what is kept and what changes (§6.1). |
| Blueprint listeners | Stop at `Cancel()` or the end of the game instance | The foundation's listener node also stops when its context object dies; Firebase listeners fail mid-stream. | Context-object lifetime and an `OnFailure` pin (§12). |
| Admin modules | The Blueprints module depends on Admin; `bAllowAdminInShippingGame` | Every client project would compile Admin; a config flag can be set from a player's own config files. | `ExtendedFirebaseAdminBlueprints`; Admin on Win64, Mac and Linux only; Shipping only through a target definition (§4.1, §9.1). |
| Credential store | Player sessions in `FEFCredentialStore` | The store is documented for editor tools, not secrets a shipped game needs, and one folder serves every UEF game of an OS user. | Foundation 1.4 widens it, or the plugin keeps its own store (§8.2, D15). |
| Tests | Remote Config "against the emulators"; Shipping runs the emulator suite | There is no Remote Config, App Check or Installations emulator; emulators are off in Shipping, and the test module is uncooked. | A live suite against a test project (§16.3, D17); a smoke map in packaged builds (§17). |
| Costs | Blaze for Storage, count queries | Remote Config fetches, Identity Platform users, Firestore reconnects and Realtime Database protocol overhead are billed too. Budgets only alert, and spend caps cover none of the data products. | §15.3. |

---

## 2. Targets and ground rules

### 2.1 Targets

| Property | Target |
|:--|:--|
| Plugin | `UnrealExtendedFirebase`, version `0.1.0`, `"EnabledByDefault": false`, `"IsBetaVersion": true`, category `Extended`, `"CanContainContent": false`, `UnrealExtendedFoundation` listed under `Plugins` |
| Prefix | `EFB` (`UEFB*`, `FEFB*`, `EEFB*`, `IEFB*`), added to the naming table in `ARCHITECTURE.md`. The core framework already has `UEFBT*` behaviour-tree classes and `UEFBrightnessSetting`, which read as `EF` plus B but continue with `T` or `rightness`, so Decision D7 keeps `EFB` rather than `EFirebase`. |
| Engines | UE 5.6 and 5.8 compile the same code. PawnStarz builds UEF on 5.6; the other UEF projects use 5.8. |
| Foundation | Phases 0–2: `EF_REQUIRE_FOUNDATION_VERSION(1, 3, "UnrealExtendedFirebase")`. From Phase 3: 1.4, which adds what the client back end needs (§10.6, D5). |
| Native SDK | Official `firebase-cpp-sdk` release zip, pinned at 14.2.0 (Decision D1), Apache 2.0, dropped into `Source/ThirdParty/ExtendedFirebaseLibrary/SDK` |
| REST back end and Admin | `FEFHttpOperation`; Admin adds the engine's `OpenSSL` module as a private dependency |
| Platforms | **Tier 1:** Win64 client (REST by default) and editor. **Tier 2:** Android, iOS, macOS (need toolchains, D3). **REST only:** Linux client. **Admin:** Win64, Mac and Linux. **Dedicated servers** (Win64, Linux): need a source-built engine (D4). Consoles are out of scope (§2.4). |
| Tests | An offline suite (`Automation RunTests UnrealExtendedFirebase`, with and without the SDK), an opt-in emulator suite and an opt-in live suite against a test project (§16) |
| Files | Copyright line "Kemal Erdem YILMAZ" (Decision D20); the repository's MIT license unless Decision D9 says otherwise; the SDK keeps Apache 2.0 and its notices (§5.11) |

### 2.2 What the development machine can build today

Checked on 2026-12-10:

- UE 5.6 and 5.8 are launcher installs. Their `InstalledPlatformConfigurations` allow Win64 Editor and Game targets, and Android, iOS, tvOS, Linux and LinuxArm64 Game targets once those platform components are installed. Server and Client target types are not allowed; they need a source-built engine.
- No Android, iOS or Linux platform component is installed (`Engine/Binaries/Android`, `IOS` and `Linux` are missing in both engines), no Android SDK/NDK or Linux toolchain variables are set, and there is no Mac.
- Visual Studio 2022 Community with MSVC 14.38.33130 and 14.44.35207. Neither suits both engines and the SDK; Decision D21 picks MSVC 14.44.35211 or later, which is not installed yet (§5.4).
- For the emulators and the rules tests: Node 24.12.0, npm 11.6.2, Java 25.0.1 and the Firebase CLI 15.15.0. The Google Cloud CLI is not installed and not needed: the Firebase CLI deploys rules, indexes and functions.
- So Phases 0–8 and 10 can be built and tested here on Win64. Phase 9 (mobile) and dedicated-server builds wait on Decisions D3 and D4.

### 2.3 Ground rules

1. **Layering.** Follow `ARCHITECTURE.md`. Depend on `UnrealExtendedFoundation` and engine modules only; never on the core framework, Save, Steam, EOS or PlayFab. Game code bridges to those (custom tokens, the credential provider in §8.2).
2. **SDK types stay private.** No public header includes `firebase/...` or exposes `std::string`, `firebase::Variant`, `firebase::Future`, `WITH_EXTENDEDFIREBASE_SDK`, `WITH_EFB_*` or `EFB_SDK_VERSION`. `ExtendedFirebaseLibrary.Apply` adds those switches as private definitions, so a module whose code tests them calls `Apply` itself, as Steam's modules do. SDK headers are included only through `Private/Native/EFBThirdPartyIncludes.h`.
3. **Compiles without the SDK.** With no SDK, `WITH_EXTENDEDFIREBASE_SDK=0`, and a target set to the native back end gets one build warning per UBT run, as `ExtendedSteamLibrary` does. Clients then use the REST back end; what REST cannot do answers `NotAvailable`.
4. **SDK threads never touch UObjects.** Native callbacks copy SDK objects into plain UE values on the SDK thread, then post to the game thread behind a lifetime guard (§4.4).
5. **No secrets in player builds.** Service-account keys, the GA4 API secret and App Check debug tokens never sit in a config file, because no settings field holds one. Development builds read them from the credential store, the environment or the command line (§10.5), and the cook check stops a Shipping package that would carry one (§13). The foundation's `EFSecret` only warns in the editor, and clearing a field at load would still leave its value in the staged `Default*.ini`.
6. **Every async call answers its caller once,** on the game thread and never inside the call that started it, through a per-call callback tracked in `TEFPendingCalls` (§4.7). Multicast delegates are for listeners, in addition to the callback. Results carry an `FEFResult` with Source `Firebase` or `FirebaseAdmin`.
7. **Admin credentials stay on machines the developer runs.** Never in a game client, a listen server or a P2P host: those are players' machines. Co-op and listen-server games do privileged work in Cloud Functions (§9.1).
8. **Client writes are untrusted.** Security Rules templates ship with the plugin (§14), and the emulator suite runs against them.
9. **Opt-in.** `"EnabledByDefault": false`, so the projects that follow UEF `main` do not compile the plugin until they enable it in their `.uproject`.
10. **Nothing private in logs, status or analytics.** Tokens, keys, passwords, installation ids, FCM registrations, uids and email addresses stay out of log lines, `Extended.Status` and message payloads (§14).

### 2.4 Not in scope (version 1)

- **Platforms:** game consoles (no Firebase SDK supports them, and platform holders set their own rules for third-party services), tvOS, visionOS, 32-bit Windows, Windows on Arm (untested), the native SDK on Linux (§5.5), and several local players signed in at once (split screen).
- **Firebase products without a C++ SDK, or being retired:** Firebase AI Logic, Data Connect (renamed Firebase SQL Connect), Performance Monitoring, In-App Messaging, App Distribution, Firebase ML, AdMob; Dynamic Links (shut down on 25 August 2025) and Extensions (shutting down on 31 March 2027). Games reach server-side products through Cloud Functions.
- **Sign-in methods:** phone numbers (the C++ SDK supports them only on mobile, and REST needs reCAPTCHA or Play Integrity), multi-factor and email links (no C++ API; email links on iOS also need universal links, §5.8) (D19).
- **Data features:** Firestore listeners and the offline cache over REST (Firestore offers them only over gRPC and WebChannel), the Firestore Enterprise edition, streaming callable functions, Remote Config realtime updates over REST (D26), and A/B Testing and Personalization on desktop (they need the Analytics SDK).
- **Admin:** tenant and identity-provider configuration, project management, billing, GA4 user deletion, and exporting a player's data for an access request.

---

## 3. Services by platform

**Native** = Firebase C++ SDK. **REST** = the SDK-free back end. **—** = answers `NotAvailable`.

| Service | Android | iOS | Win64 and macOS | Linux client | Servers and tools (Admin) |
|:--|:--|:--|:--|:--|:--|
| App and config | Native, `google-services.json` | Native, `GoogleService-Info.plist` | REST, or Native for development; options from settings | REST | Service account and project id |
| Authentication | Native | Native | REST (Identity Toolkit) or Native | REST | Manage users, mint custom tokens, verify ID tokens |
| Cloud Firestore | Native: listeners, offline cache | Native | REST: no listeners or cache. Native: both | REST, no listeners | REST |
| Realtime Database | Native: listeners, `OnDisconnect` | Native | REST: listeners over Server-Sent Events (Foundation 1.4), no `OnDisconnect`. Native: both | REST, as on Win64 | REST |
| Cloud Storage | Native | Native | REST or Native | REST | Cloud Storage JSON API, V4 signed URLs |
| Cloud Functions | Native | Native | REST (callable protocol) or Native | REST | HTTPS with a Google-signed ID token |
| Remote Config | Native, realtime updates | Native, realtime updates | REST fetch, or Native (no realtime updates on desktop) | REST fetch | Templates: get, validate, publish, roll back; server templates |
| App Check | Play Integrity, Debug, Custom | App Attest or DeviceCheck, Debug, Custom | Debug, Custom (no desktop attestation exists) | Debug, Custom (REST exchange) | Verify and consume tokens; mint tokens for a custom provider |
| Analytics | Native, plus the sink | Native, plus the sink | GA4 Measurement Protocol, web stream | GA4 Measurement Protocol | GA4 Measurement Protocol |
| Cloud Messaging | Native receive, registered by installation id | Native receive (APNs), registered by installation id | — | — | FCM HTTP v1 send, topic subscriptions |
| Installations | Native | Native | REST | REST | — |
| Crash reports | Crashlytics (Gradle, JNI bridge) | Crashlytics (Apple SDK, ObjC++ bridge) | Keys added to the UE crash report | Keys added to the UE crash report | Logs |

Native on desktop is Google's beta desktop workflow, meant for development (§1). Shipped desktop builds default to REST; a project can choose Native per target (§4.3).

Android devices without Google Play services (Fire tablets, recent Huawei phones) run the REST back end, without Messaging or Play Integrity (§5.7).

---

## 4. Architecture

### 4.1 Modules

| Module | Type | Loading phase | Platforms | Needs SDK | Holds |
|:--|:--|:--|:--|:--:|:--|
| `ExtendedFirebaseShared` | Runtime | PostConfigInit | All | No | Types, `FEFBValue` and documents, codecs (Firestore REST JSON, Realtime Database JSON, USTRUCT), errors and their mapping, input checks, the three settings classes, native gameplay tags, message payloads, `UE_LOG` categories, unverified JWT decoding, the service core (§4.4) |
| `ExtendedFirebaseRest` | Runtime | Default | All | No | REST clients for every Google API the plugin calls, request authorizers, the retry policy, emulator routing |
| `ExtendedFirebase` | Runtime | Default | All | Optional | Client game-instance subsystems, the Native and REST back ends, the platform provider, the analytics sink, Android and iOS bridges |
| `ExtendedFirebaseAdmin` | Runtime | Default | Win64, Mac, Linux | No | Service-account credentials, OAuth2 token cache, JWT signing and verification on OpenSSL, admin services |
| `ExtendedFirebaseBlueprints` | Runtime | Default | All | No | Client async nodes, listener nodes, value and query builders, struct conversion nodes |
| `ExtendedFirebaseAdminBlueprints` | Runtime | Default | Win64, Mac, Linux | No | Admin async nodes for dedicated servers and editor utilities |
| `ExtendedFirebaseEditor` | Editor | Default | Win64, Mac, Linux | No | Config importer, doctor, cook check, credential store UI, emulator project template |
| `ExtendedFirebaseTesting` | UncookedOnly | Default | Win64, Mac, Linux | No | Offline suites, fake back ends, RSA test keys made at run time, the emulator and live suites |

Plus `Source/ThirdParty/ExtendedFirebaseLibrary/ExtendedFirebaseLibrary.Build.cs` (`ModuleType.External`), which other modules reach through `ExtendedFirebaseLibrary.Apply(this, Target)`, the way the Steam plugin uses `ExtendedSteamLibrary`.

- `ExtendedFirebaseRest` is its own module because both the client's REST back end and Admin use it, and a client must never depend on Admin.
- Admin's Blueprint nodes have their own module, so a client project's `ExtendedFirebaseBlueprints` never pulls in Admin. Each module's `.uplugin` entry lists its platforms (`PlatformAllowList`).
- Shared logs through `UE_LOG`, which works at PostConfigInit and in Shipping. The foundation's `EF_LOG` lives in `UnrealExtendedFrameworkLog`, which loads later (PreDefault) and is compiled out of Shipping, so Shared does not use it (§6.4). A PostConfigInit module may depend on `ExtendedFoundation`, as `ExtendedSteamShared` does.

Dependencies (public only where a public header needs the type):

| Module | Depends on |
|:--|:--|
| Shared | Core, CoreUObject, Engine, DeveloperSettings, GameplayTags, Json, JsonUtilities, ExtendedFoundation |
| Rest | Shared, ExtendedFoundation, HTTP, Json |
| ExtendedFirebase | Shared, Rest, ExtendedFoundation; ApplicationCore and Launch on Android and iOS; the engine's `AndroidPermission` on Android (an optional plugin dependency, Android only); `ExtendedFirebaseLibrary.Apply` |
| Admin | Shared, Rest, ExtendedFoundation; `AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL")` |
| Blueprints | Shared, ExtendedFirebase, ExtendedFoundation |
| AdminBlueprints | Shared, Admin, ExtendedFoundation |
| Editor | All runtime modules, UnrealEd, Settings, PropertyEditor, ToolMenus |
| Testing | All runtime modules, ExtendedFoundation |

### 4.2 Dependency graph

```mermaid
flowchart TB
    UE["Unreal Engine 5.6 / 5.8<br/>Core · Engine · HTTP · Json · OpenSSL"]
    Foundation["UnrealExtendedFoundation 1.3, then 1.4<br/>HTTP · JSON · FEFResult · async nodes · settings<br/>credentials · status · messages · analytics · platform layer"]
    SDK["ThirdParty/ExtendedFirebaseLibrary<br/>firebase-cpp-sdk drop-in, optional"]
    Shared["ExtendedFirebaseShared<br/>types · values · codecs · errors · checks · settings · tags"]
    Rest["ExtendedFirebaseRest<br/>REST clients · authorizers · retry policy · emulator routing"]
    Client["ExtendedFirebase<br/>client subsystems · Native and REST back ends<br/>platform provider · analytics sink"]
    Admin["ExtendedFirebaseAdmin · Win64, Mac, Linux<br/>service account · OAuth2 · JWT on OpenSSL<br/>admin services"]
    BP["ExtendedFirebaseBlueprints"]
    AdminBP["ExtendedFirebaseAdminBlueprints"]
    Editor["ExtendedFirebaseEditor"]
    Tests["ExtendedFirebaseTesting"]
    Others["Save · Debug · Steam · EOS<br/>no direct dependency"]

    UE --> Foundation --> Shared --> Rest
    Rest --> Client
    Rest --> Admin
    SDK -. optional native link .-> Client
    UE -. OpenSSL, private .-> Admin
    Client --> BP
    Admin --> AdminBP
    Client --> Editor
    Admin --> Editor
    Client --> Tests
    Admin --> Tests
    BP --> Tests
    AdminBP --> Tests
    Others -. meet through the foundation's contracts .-> Foundation
```

### 4.3 Two client back ends

Each client service talks to a back-end interface (`IEFBAuthBackend`, `IEFBFirestoreBackend`, `IEFBDatabaseBackend`, `IEFBStorageBackend`, `IEFBFunctionsBackend`, `IEFBRemoteConfigBackend`, `IEFBAppCheckBackend`, `IEFBMessagingBackend`). Each has three implementations:

| Back end | Lives in | Built when |
|:--|:--|:--|
| Native | `ExtendedFirebase/Private/Native/` | `WITH_EXTENDEDFIREBASE_SDK=1` and the service is compiled in (§5.3) |
| REST | `ExtendedFirebase/Private/Rest/`, on `ExtendedFirebaseRest` | Always |
| Fake | `ExtendedFirebaseTesting` | Tests |

- **One data back end per Firebase app.** Every data service of an app (Auth, Firestore, the Realtime Database, Storage, Functions, Remote Config, App Check) uses Native or every one uses REST, so one signed-in user and one token source serve them all. The others choose their own path: Analytics and crash reporting by platform (§8.9, §8.11), Installations natively where the SDK implements it and over REST elsewhere (§8.12), and Messaging only natively, on mobile (§8.10).
- **Choice at build time:** `UEFBBuildSettings` (§5.3) holds a back end per target: `Auto` (Native on Android and iOS; REST in the editor and on Win64, macOS and Linux), `Native` or `Rest`. The build passes it to the code as `EFB_DEFAULT_BACKEND_NATIVE`. Native on desktop is Google's beta desktop workflow, meant for development: a mobile game sets the editor to Native so PIE runs the mobile code path.
- **Choice at run time:** in builds with development features (§10.5), `-FirebaseBackend=Rest` or `-FirebaseBackend=Native` comes first, then the target's setting, then `Auto`. The editor links the SDK whenever it is present and `bLinkSdkInEditor` is on (the default), so one editor build runs both back ends' tests. Asking for Native where the SDK is not linked logs an error and runs REST; so do Android devices without Google Play services (§5.7).
- **Abilities, not platform checks.** A back end reports what it can do (`SupportsListeners`, `SupportsOfflineCache`, `SupportsOnDisconnect`, `SupportsTransferPause`, `SupportsRealtimeConfig`). Subsystems answer `NotAvailable` from these, and the platform provider's `SupportsFeature` reads them.

Why a REST back end:

1. Google supports the C++ SDK's desktop libraries for development only, not for shipped games (§1).
2. Linux clients cannot link the prebuilt SDK (§5.5).
3. Admin needs the same REST clients anyway; the client back end adds an authorizer and the client-only endpoints.
4. It runs fully offline under `FEFScopedHttpMock`, so every behaviour above the transport is testable on any machine.
5. Desktop builds carry no SDK binaries, so the link risks in §5.4 reach only projects that choose Native on desktop.

What REST cannot do: Firestore listeners and the offline cache (Firestore's Listen and Write calls exist only over gRPC and WebChannel), Realtime Database `OnDisconnect` (it needs the database's own connection protocol), and realtime Remote Config updates (the native desktop SDK lacks them too, and the web SDK's update stream is undocumented, D26). Realtime Database listeners over REST need streaming HTTP for Server-Sent Events, which Foundation 1.4 adds (§10.6). So a shipped desktop game gets realtime data through Realtime Database listeners, or chooses the native back end and accepts its beta status. Presence over REST uses a heartbeat instead of `OnDisconnect` (§10.1).

### 4.4 Threads and lifetimes

- **Service core:** `FEFBServiceCore` (Shared) holds what every client service needs: a `TSharedRef<FEFBLifetime, ESPMode::ThreadSafe>` (an atomic alive flag), the auth session generation (§11.5), the pending-call trackers and the live listeners. `UEFBSubsystemBase : UGameInstanceSubsystem` owns one, and so does `UEFBPlatformProvider`, which has to derive from the foundation's provider base instead (§10.1).
- **Game thread:** every public call is made on the game thread, and every callback arrives there, never inside the call that started it (§4.7).
- **Native completions** (`firebase::Future::OnCompletion`) and listeners run on SDK threads. They copy the result into UE value types there, then post it with `AsyncTask(ENamedThreads::GameThread, ...)`, the pattern the EOS plugin uses, and drop it on arrival if the lifetime is gone.
- **REST results** arrive on the game thread. Replies larger than 64 KiB (query results, listings, large documents) are parsed on a worker thread, so a big query does not stall a frame. Streamed bodies (Foundation 1.4) arrive on HTTP threads, are parsed there and posted the same way.
- **Concurrency:** each app runs at most 32 REST requests at a time; later calls wait in order. Each Server-Sent Events stream holds one of the HTTP module's 16 connections per host (§11.6).
- **Deinitialize:** clear the alive flag; refuse new calls (they answer `Cancelled`); remove native listener registrations and close streams; cancel REST operations in flight; answer pending calls with `Cancelled` (`TEFPendingCalls::CompleteAll`); release the back ends. A callback that arrives later finds the flag down and frees its data.
- **Transactions:** the functions run on SDK threads and may run several times. They are C++ only, touch only their arguments and never wait for the game thread (§11.7).
- **No blocking:** the game thread never blocks on a `firebase::Future`. Module shutdown may wait a bounded time for Firestore writes (§4.5).

### 4.5 The native app, PIE and multiple game instances

- **Registry:** `FEFBAppRegistry` (module scope, game thread) creates each `firebase::App` once, by name, and caches its product instances (Auth, Firestore, Database, Storage, Functions, Remote Config). PIE start and stop reuse them; nothing native is deleted when PIE ends.
- **Teardown:** in `ShutdownModule`, not a static destructor, the registry removes listeners, waits a bounded time for pending Firestore writes, terminates Firestore, then deletes the product instances and then the apps. Google's reference says an App should not be destroyed while the application runs, and product instances must go before their App (App Check included). Deleting Firestore with a write in flight can corrupt the heap (#1973), so when writes are still pending after the wait, the registry leaves Firestore and its App for the process exit to free. The same fallback applies everywhere if Phase 0's teardown test fails (§17).
- **Which app:** each client game instance takes its app from its world context: the default app for a standalone game and the first PIE client, and `PIE_<n>` (from the world context's `PIEInstance`) for later PIE clients when `bSeparateUserPerPIEClient` is on, so two PIE clients can be two users. Named apps are internal to PIE in version 1 (D27).
- **Shared native objects:** PIE clients on the same app share its Auth; the registry counts the subsystems using each native listener registration and removes it with the last one.
- **Dedicated servers:** client subsystems are not created for a dedicated-server game instance (`UGameInstance::IsDedicatedServerInstance()`), including a PIE session's server; Admin subsystems may exist there (§9.1).
- **Saved state** (the REST session, the Remote Config cache, the analytics client id, the Installations id) is keyed by `<ProjectId>/<AppName>`, so environments and PIE clients never share it.
- The native desktop Auth keeps the signed-in user between runs, in Windows Credential Manager, the macOS keychain or libsecret (seen in the SDK's code, not documented), so a PIE session can start signed in as an earlier user. `Extended.Firebase.SignOutAll` signs every app out.
- On desktop the app's options come from settings and the environment (§15.2). The plugin never relies on a `google-services-desktop.json` in the working directory, which in a packaged build is the `Binaries` folder.
- The REST back end keeps all its state per game instance; nothing is process-wide.

### 4.6 Layout

```text
UnrealExtendedFirebase/
├── UnrealExtendedFirebase.uplugin          # EnabledByDefault false, beta, a platform list per module
├── README.md                                # a section per phase (§17)
├── Config/
│   ├── DefaultUnrealExtendedFirebase.ini    # [CoreRedirects] for later renames
│   └── FilterPlugin.ini                     # what a packaged plugin keeps (SDK/README.md, Resources)
├── Resources/
│   ├── Icon128.png
│   ├── FirebaseProject/                     # firebase.json, rules, indexes, rules tests, reference functions (D10)
│   └── IOS/                                 # entitlements template: aps-environment, App Attest (§5.8)
└── Source/
    ├── ThirdParty/ExtendedFirebaseLibrary/
    │   ├── ExtendedFirebaseLibrary.Build.cs # locator, Apply(), build settings, warnings
    │   ├── ExtendedFirebaseLibrary.tps      # third-party notice
    │   ├── ExtendedFirebase_UPL.xml         # Android Gradle, manifest, ProGuard; iOS plist entries
    │   └── SDK/                             # README.md and .gitignore committed; the SDK itself never
    ├── ExtendedFirebaseShared/              # Public: EFBTypes, EFBValue, EFBDocument, EFBQuery, EFBErrors,
    │                                        #   EFBChecks, EFBSettings, EFBBuildSettings, EFBAdminSettings,
    │                                        #   EFBTags, EFBMessages, EFBCodecs, EFBJwtDecode, EFBLog, EFBServiceCore
    ├── ExtendedFirebaseRest/                # Public: EFBRestClient, EFBAuthorizers, EFBRetryPolicy, EFBEmulator;
    │                                        #   Private: one client per Google API (§7)
    ├── ExtendedFirebase/
    │   ├── Public/
    │   │   ├── Core/       EFBSubsystemBase, EFBAppSubsystem, EFBListenerHandle, EFBBackendTypes
    │   │   ├── Auth/ Firestore/ Database/ Storage/ Functions/ RemoteConfig/ AppCheck/ Installations/
    │   │   ├── Analytics/  EFBAnalyticsSubsystem, EFBAnalyticsSinkSubsystem
    │   │   ├── Messaging/ Crashlytics/
    │   │   └── Platform/   EFBPlatformProvider
    │   └── Private/
    │       ├── Native/     EFBThirdPartyIncludes.h, EFBAppRegistry, EFBFutureBridge, one back end per service
    │       ├── Rest/       one back end per service
    │       ├── Android/    JNI glue (Crashlytics, notification permission, Play services check)
    │       └── IOS/        ObjC++ glue (Crashlytics, APNs token, notifications, URL callbacks)
    ├── ExtendedFirebaseAdmin/
    │   ├── Public/  Core/ (settings, credentials, token manager, FEFBAdminClient), Crypto/, Auth/, Firestore/,
    │   │            Database/, Storage/, Messaging/, RemoteConfig/, AppCheck/, Analytics/
    │   └── Private/
    ├── ExtendedFirebaseBlueprints/          # EFBAsyncActionBase, Actions/, Listeners/, EFBBlueprintLibrary
    ├── ExtendedFirebaseAdminBlueprints/     # Admin async nodes
    ├── ExtendedFirebaseEditor/
    └── ExtendedFirebaseTesting/             # Private/Tests/: Shared, Rest, Client, Admin, Platform, Blueprints,
                                             #   Emulator, Live
```

### 4.7 Public API conventions

- **Game thread only.** Every public function is called on the game thread; development builds `ensure` it.
- **Callbacks** run exactly once, on the game thread, on a later tick than the call: a failure found at once is delivered on the next tick, as `UEFAsyncActionBase` holds a failure until `Activate`. C++ callbacks take `const FEFBError&` first and the result second, for example `TFunction<void(const FEFBError& Error, const FEFBDocument& Document)>`; `Error.IsOk()` tests success (§6.2).
- **Options structs:** every call that may gain options takes one (`FEFBGetOptions`, `FEFBWriteOptions`, `FEFBQueryOptions`, `FEFBListenOptions`, `FEFBTransferOptions`, `FEFBCallOptions`, `FEFBSignInOptions`), so a new option never changes a signature. Each has a `TimeoutSeconds` (0 means the service's default).
- **Result types:** `FEFBUser`, `FEFBDocument`, `FEFBSnapshot` (documents, changes, `bFromCache`, `bHasPendingWrites`), `FEFBQueryResult`, `FEFBDatabaseSnapshot`, `FEFBTransferProgress`, `FEFBStorageItem`, `FEFBCallResult`, and `FEFBBatchResult` (one `FEFBError` per item, for Admin batch calls).
- **Handles:** `FEFBListenerHandle` and `FEFBTransferHandle` are copyable values, like `FDelegateHandle`, with `IsValid()` and `Remove()` or `Cancel()`. A listener bound to a `UObject` ends when that object is destroyed (§11.6).
- **Field names:** documents the plugin writes itself (the platform layer's) use fixed camelCase names that the rules and reference functions read (§10.1). USTRUCT conversion writes names as authored by default; `EEFBFieldNaming::CamelCase` lowers the first letter, for data shared with Cloud Functions or web code (§6.1).
- **Identifiers:** uids minted from platform logins follow `<platform>:<id>` (`steam:<SteamID64>`, `eos:<ProductUserId>`), as the reference function mints them (§8.2).
- **Values:** `FEFBValue` and documents are immutable and cheap to copy; builders move their contents instead of copying them.
- **Blueprint:** async nodes for calls, listener nodes for streams, `BlueprintPure` getters for Remote Config values and cached state (§12).
- **Friends:** `SetFriendsProvider` takes a function that returns the uids of the local player's friends, for the `Friends` leaderboard window (§10.1).
- **Errors are values;** no C++ exception crosses the API (§11.2).
- **Renames** go through `[CoreRedirects]` in `Config/DefaultUnrealExtendedFirebase.ini` from the first release.

---

## 5. Native SDK integration and build rules

### 5.1 SDK facts (checked 2026-12-10)

| Fact | Value | Source |
|:--|:--|:--|
| Release | 14.2.0, 17 November 2026, marked Latest. Before it: 14.0.0 (13 October) and 14.1.0 (23 October); 13.13.1 (23 October) patches the 13 line. | Release notes, GitHub releases |
| Desktop support | Beta, for development workflows, not for shipped games; a feature request for Windows production support (#1986, November 2026) is open | C++ setup guide, SDK readme, games page, GitHub issues |
| Products | `analytics`, `app_check`, `auth`, `database`, `firestore`, `functions`, `installations`, `messaging`, `remote_config`, `storage`, `ump`. On desktop, Analytics, Installations, Messaging and UMP are stubs. No Crashlytics or Firebase AI Logic for C++. | C++ reference, SDK readme, games page |
| Bundled code | curl 8.23.0 (Schannel on Windows; BoringSSL with Apple's SecTrust on macOS), BoringSSL, zlib 1.2.11, flatbuffers 25.2.10, leveldb 1.23, snappy, nanopb; Firestore adds gRPC 1.69.0, c-ares, abseil, re2 and the Firestore core of firebase-ios-sdk 13.2.0. C symbols hidden, C++ namespaces renamed with an `f_b_` prefix. | `build_scripts/desktop/package.sh`, `scripts/merge_libraries.py`, `cmake/external` |
| TLS | Since 14.2.0: verification always on, TLS 1.2 minimum; Schannel on Windows, the keychain on macOS, the distribution's CA bundle on Linux. Firestore's gRPC appears to keep its own trust store. | Release notes 14.2.0 and 14.1.0 |
| Realtime Database on desktop | libcurl's WebSocket since 14.2.0; 14.0.0 and 14.1.0 still used curl 7.73 with uWebSockets and libuv | Release notes |
| Windows | `libs/windows/VS2019/{MD,MT}/{x64,x86}/{Release,Debug}`; system libraries in §5.4 | `release_build_files/CMakeLists.txt`, SDK readme |
| macOS | `libs/darwin/universal` (and single-architecture folders), `frameworks/darwin`; built with Xcode 26.4 | SDK readme, release notes |
| Linux | `libs/linux/{x86_64,i386}/{cxx11,legacy}`, libstdc++'s two string ABIs; needs `pthread`, and `libsecret` for Auth and Remote Config | `build_scripts/desktop/get_variant.sh`, SDK readme |
| Android | `libs/android/<ABI>/`, `Android/firebase_dependencies.gradle` (BoM 35.2.0), ProGuard files, `firebase_messaging_cpp.aar`; min SDK 24 since 14.0.0 | Release zip, release notes |
| iOS | `xcframeworks/`, `libs/ios/universal`; needs the Firebase Apple SDK (13.2.0 for 14.2.0); iOS 15 minimum | GitHub release, setup guide |
| API changes | 14.2.0 adds `User::GetIdTokenResult`; 14.0.0 renamed `AuthError` values (breaking, for example `kAuthErrorFederatedProviderAreadyInUse` became `…AlreadyInUse`); 13.0.0 removed Dynamic Links, Google Mobile Ads and `User::UpdateEmail` | Release notes |
| Bugs reported against 14.2.0 | Desktop App Check attaches tokens for the first App only (#1970); `Auth::SignOut` can deadlock with a Firestore token request (#1972); Firestore aborts when sign-out races a token request (#1974); deleting Firestore with a write in flight corrupts the heap (#1973, open). The unreleased notes fix #1970 and a crash at exit when static objects own the App or product instances. | GitHub issues, the readme's unreleased notes |
| Invalid arguments | Firestore reports API misuse by throwing `std::invalid_argument` (bad paths, bad cursors) or `std::logic_error` (illegal state); on Android it converts the Java SDK's exceptions to the same types. A caller built without exceptions cannot catch them, so the process terminates. The public headers do not document this. Counts such as an `in` filter's values are checked by the server, not the client. | `firestore/src/common/exception_common.h`, `firestore/src/android/exception_android.cc`, firebase-ios-sdk `Firestore/core/src/util/exception.cc` |
| Write completion | A Firestore write's Future completes when the server acknowledges the write, so it stays pending while offline; local reads see the write at once. A Future from an earlier, killed session never completes; `WaitForPendingWrites` also waits for writes left by an earlier session. Persistence is on by default. | C++ reference (`DocumentReference::Update`), `document_reference_main.cc` |

Sources: release notes <https://firebase.google.com/support/release-notes/cpp-relnotes>; repository <https://github.com/firebase/firebase-cpp-sdk> (its `release_build_files/readme.md` holds the unreleased notes); setup guide <https://firebase.google.com/docs/cpp/setup>; reference <https://firebase.google.com/docs/reference/cpp>; games page <https://firebase.google.com/docs/games/setup>. The setup guide lags the readme (older Windows libraries, Android API 23, Apple SDK 13.1.1, and a stale line saying the desktop Realtime Database uses REST); where they differ, the plan follows the readme and the release notes.

### 5.2 Finding and linking the SDK

`ExtendedFirebaseLibrary.Build.cs` follows `ExtendedSteamLibrary.Build.cs`:

1. **Drop-in:** `Source/ThirdParty/ExtendedFirebaseLibrary/SDK/` holds the contents of the release zip's `firebase_cpp_sdk` folder (so `SDK/include/firebase/app.h` exists).
2. **Environment:** `FIREBASE_CPP_SDK_DIR` points at an extracted SDK (build machines, one copy shared by several projects).
3. **Neither:** `WITH_EXTENDEDFIREBASE_SDK=0`, with one warning per UBT run when the target's back end is Native.

When the SDK is present it is linked for a target whose back end is Native, and for the editor while `bLinkSdkInEditor` is on (the default), so one editor build can run both back ends (§4.3). It is never linked on Linux (§5.5) or for `TargetType.Server` (no server use for the client SDK). `Apply` also defines `EFB_SDK_VERSION` (major·10000 + minor·100 + patch, read from `include/firebase/version.h`) and the switches in §5.3, as private definitions. Only `SDK/README.md` (download link, pinned version, tested versions, expected layout) and `SDK/.gitignore` are committed.

### 5.3 Choosing back ends and services at build time

- `UEFBBuildSettings` (`config=Engine`, `defaultconfig`, its own Project Settings page) holds flat keys that C# can read without parsing UE struct syntax: `EditorBackend`, `Win64Backend`, `MacBackend`, `AndroidBackend` and `IOSBackend` (`Auto`, `Native` or `Rest`; Linux has no key, it is REST only), `<Target>Services` (a comma list: `Auth,Firestore,Database,Storage,Functions,RemoteConfig,AppCheck,Analytics,Messaging,Installations`), `<Target>Crashlytics` (off by default: it brings a Gradle plugin, symbol upload and a dSYM step) and `bLinkSdkInEditor`.
- `ExtendedFirebaseLibrary.Build.cs` reads them with `ConfigCache.ReadHierarchy(ConfigHierarchyType.Engine, ProjectDirectory, Target.Platform, Target.CustomConfig)`, as the engine's `BuildSettings` and `OnlineSubsystemApple` modules read their settings, and handles a target without a project file. It defines `WITH_EFB_AUTH`, `WITH_EFB_FIRESTORE`, `WITH_EFB_DATABASE`, `WITH_EFB_STORAGE`, `WITH_EFB_FUNCTIONS`, `WITH_EFB_REMOTE_CONFIG`, `WITH_EFB_APP_CHECK`, `WITH_EFB_ANALYTICS`, `WITH_EFB_MESSAGING`, `WITH_EFB_INSTALLATIONS`, `WITH_EFB_CRASHLYTICS` and `EFB_DEFAULT_BACKEND_NATIVE`, and `EFB_ALLOW_DEV_FEATURES` from the target configuration (§10.5), so the runtime never re-derives the back end from an ini file edited after the build.
- **Rebuilds:** UBT records config values only for `[ConfigFile]` fields of the target rules (`ConfigValueTracker`), not for values a module rules file reads, so editing the section alone leaves the makefile valid and the switches stale. The Build.cs therefore adds the project's `Config/DefaultEngine.ini` and each `Config/<Platform>/<Platform>Engine.ini` that exists to `ExternalDependencies`, which invalidates the makefile when a listed file changes. Only existing files are listed: a missing one invalidates every run. At start-up the runtime also compares the compiled switches with the current settings and logs "rebuild required" when they differ; the doctor reports the same.
- This replaces the draft's `Config/ExtendedFirebaseModules.json`: one source of truth, editable in Project Settings.
- Only native linking depends on these switches; the REST back end is always compiled.

### 5.4 Win64

- **Libraries:** the zip has `libs/windows/VS2019/{MD,MT}/{x64,x86}/{Release,Debug}`; there is no VS2022 folder, although Google's builds run on GitHub's windows-2022 image. UE uses the dynamic release CRT in every configuration by default, so the plugin links `VS2019/MD/x64/Release`; when a developer turns on `bDebugBuildsActuallyUseDebugCRT`, Debug builds use `/MDd` and the plugin links the `Debug` folder instead. Never `MT`.
- **Toolset:** a static library needs a linker at least as new as the toolset that built it. firebase-cpp-sdk#1665 is an unresolved `__std_min_8i` from `firebase_firestore.lib` under an older MSVC; on this machine only MSVC 14.44.35207 declares it. UE 5.6 accepts 14.38 and later except 14.39 and 14.40, and prefers 14.38; UE 5.8 accepts 14.38 and later but rejects 14.39–14.43, 14.44 before build 35211 and 14.50 before build 35723 (`Engine/Config/Windows/Windows_SDK.json`). The machine has 14.38.33130 and 14.44.35207, so by default 5.6 would pick a toolset too old for such a library and 5.8 refuses the newer one. Decision D21 picks a toolset both engines accept and the SDK needs, MSVC 14.44.35211 or later (or 14.50.35723 or later), selected per engine with `CompilerVersion`; Phase 0 records the toolset version found in the pinned libraries.
- **System libraries:** UBT already links `advapi32`, `ws2_32`, `rpcrt4`, `ole32`, `shell32`, `dbghelp` and `iphlpapi` into every Windows target, and `crypt32` comes with the engine's OpenSSL. The plugin adds `bcrypt` and `secur32` (only WebRTC links them today). Remote Config needs Windows' own ICU, but Core already links the engine's ICU 64.1 under the same file name, `icu.lib`, so the plugin names the Windows SDK's library by its full path. The SDK's readme has the current list; Google's setup page shows an older one.
- **Duplicate third-party code:** UE 5.6 links libcurl 8.12.1 (5.8: 8.15.0), OpenSSL 1.1.1t and zlib 1.3 into its HTTP stack. The SDK merges its own curl 8.23.0, BoringSSL and zlib 1.2.11 (for Firestore also gRPC 1.69.0, abseil, c-ares and re2) into its libraries, hides their C symbols and renames their C++ namespaces with an `f_b_` prefix. Google documents no conflicts, but Unreal users have reported duplicate symbols (LNK2005): `absl` operators in both the engine's WebRTC library (Pixel Streaming) and `firebase_firestore.lib`, and gRPC symbols against another plugin. Phase 0 links a monolithic Shipping game with every desktop service on, once more with Pixel Streaming on, and keeps the linker's duplicate-symbol output.
- **Exceptions:** UE compiles game targets without C++ exceptions (`_HAS_EXCEPTIONS=0`, `PLATFORM_EXCEPTIONS_DISABLED=1`) and editor targets with them. The `ExtendedFirebase` module sets `bEnableExceptions = true` so the native back end can catch what Firestore throws (§11.2); UBT then builds a separate `.Exceptions` precompiled header for the module, which Phase 0 times.
- **Size:** Phase 0 records the executable size added by each service, so projects can turn off what they do not use.
- **Unity builds:** `bUseUnity = false` in `ExtendedFirebase`, as in `UnrealExtendedSteam`, so SDK macros cannot leak between files.

### 5.5 Linux

- UE compiles Linux code with `-nostdinc++` and links its own `libc++.a` and `libc++abi.a` (`LinuxToolChain.cs`). The SDK's prebuilt Linux libraries come in `cxx11` and `legacy` folders, the two string ABIs of GNU libstdc++, and are not built position-independent (firebase-cpp-sdk#748); Unreal users who got them working rebuilt the SDK with UE's clang, sysroot and `-stdlib=libc++`. The SDK's API passes standard-library types, so the plugin cannot link the prebuilt libraries under UE's libc++.
- Therefore `Apply` turns the SDK off on Linux: Linux clients use the REST back end, Linux servers use Admin. Building `firebase-cpp-sdk` from source with UE's clang and libc++ would lift this; it is out of scope.

### 5.6 macOS

- **Libraries:** `libs/darwin/universal` (single-architecture folders too) and `frameworks/darwin`; system frameworks CoreFoundation, Foundation, GSS, Security and SystemConfiguration, plus `gssapi_krb5` and `pthread`. The SDK is built with Xcode 26.4; Phase 4 checks that the Xcode versions UE 5.6 and 5.8 accept link it. UE always compiles Mac code with exceptions.
- Desktop support is beta on macOS as on Win64, so macOS defaults to REST (§4.3).
- Needs a Mac to build and test (Decision D3).

### 5.7 Android

- **Engine:** UE 5.6 and 5.8 build Android for arm64 and x64 only. UE 5.6 defaults to min SDK 26 and target SDK 34 (5.8: target SDK 36), and uses Android Gradle Plugin 8.5.2 (5.8: 8.13.0). The Gradle wrapper version is in the Android platform component, which is not installed here (Phase 9). Since 31 August 2026 Google Play takes new apps and updates only when they target API 36, so projects raise UE 5.6's default target in Project Settings, and Phase 9 checks that 5.6 builds and runs at 36 (§15.4).
- **Libraries:** `libs/android/<ABI>/`, one static library per product. Since 14.0.0 the SDK needs min SDK 24, below UE's default of 26.
- **Gradle:** `ExtendedFirebase_UPL.xml`, registered with `AdditionalPropertiesForReceipt.Add("AndroidPlugin", ...)`, uses the UPL hooks the engine provides: `buildscriptGradleAdditions` for the google-services and Crashlytics Gradle plugins, `buildGradleAdditions` to apply them and the zip's `Android/firebase_dependencies.gradle` with the compiled services in `firebaseCpp.dependencies`, `androidManifestUpdates`, `proguardAdditions`, `prebuildCopies` and `gradleCopies`, `AARImports` if `firebase_messaging_cpp.aar` needs it (Phase 9), and `registerBuildSettings`, so the Gradle project is regenerated when the plugin's settings change. The Android libraries then always match the pinned C++ release (14.2.0's file uses Firebase BoM 35.2.0 and pins play-services-base 18.11.1, androidx.core 1.19.1 and UMP 4.0.0).
- **Config file:** the engine copies the project's `Build/Android` folder into the Gradle project. The UPL copies `google-services.json`, then `google-services-<Configuration>.json`, so the per-configuration file wins, and applies the `com.google.gms.google-services` Gradle plugin once. These are the engine's own Firebase plugin's conventions. The file reaches the APK as Gradle input, not as cooked content.
- **Start-up:** `firebase::App::Create(Options, FAndroidApplication::GetJavaEnv(), FAndroidApplication::GetGameActivityThis())`; both functions are in `ApplicationCore`. Before it, the plugin checks Google Play services with `google_play_services::CheckAvailability`: Messaging, Auth, Firestore, Functions, the Realtime Database, Remote Config and Storage need them; Analytics, App Check, Installations and UMP do not. When they are out of date, `MakeAvailable` shows Google's update prompt once. When they are missing (Fire tablets, recent Huawei phones), those products fail with `kInitResultFailedMissingDependency`, so the plugin runs the REST back end for that session (§4.3), with Messaging and Play Integrity unavailable, and says why in its status.
- **Shrinking:** the SDK's ProGuard files (`libs/android/*.pro`) keep its JNI classes and the messaging service.
- **Manifest:** `firebase_analytics_collection_enabled=false` when the project requires analytics consent (§8.9). Unless the project opts in to the advertising ID, `google_analytics_adid_collection_enabled=false`, and the `AD_ID` permission that the Analytics library merges in is removed with `tools:node="remove"`; Play's Families policy and Data safety form depend on it (§15.4). With Messaging compiled in: the messaging service, `firebase_messaging_installation_id_enabled` (§8.10), and the `com.google.firebase.messaging.default_notification_icon`, `default_notification_color` and `default_notification_channel_id` entries from settings (without them FCM uses the launcher icon and a basic channel).
- **Notifications:** on Android 13 and later the FCM library declares `POST_NOTIFICATIONS`, but a new install has notifications off until the app asks at run time. Firebase's C++ `RequestPermission` prompts only on iOS and tvOS, so on Android the plugin asks through the engine's `AndroidPermission` plugin, an optional plugin dependency enabled for Android only. A tap on a notification that started the app arrives in the activity's `onNewIntent`, which Google's C++ guide forwards to `MessageForwardingService`; Phase 9 adds that through the UPL (the template that holds `GameActivity` comes with the Android platform component, which is not installed here).
- **Crashlytics** (only with `AndroidCrashlytics` on): the `firebase-crashlytics-ndk` library and the `com.google.firebase.crashlytics` Gradle plugin (needs Gradle 8.0+ and Android Gradle Plugin 8.1+, which both engines meet), with `nativeSymbolUploadEnabled`. UBT links with `--build-id=sha1` and keeps debug information in every configuration; the unstripped library is `Binaries/Android/<Target>-arm64.so`, which the engine copies as `libUnreal.so` into `Intermediate/Android/<arch>/jni/<abi>/`, so `unstrippedNativeLibsDir` points at that folder. `uploadCrashlyticsSymbolFile<Variant>` runs after each native build. Crashlytics captures native crashes in a separate process; Firebase gives no guidance on running next to another native crash handler, so Phase 9 tests that UE's handler and Crashlytics do not both claim the same crash.

### 5.8 iOS

- Needs a Mac, either as a remote build host for Windows or as the build machine (Decision D3). Several rules differ between the two (below).
- **Libraries:** the zip has `xcframeworks/` (`firebase.xcframework` plus one per product) and `libs/ios/universal`. The C++ libraries also need Firebase's Apple SDK, which Google ships through Swift Package Manager or as a prebuilt XCFramework zip (CocoaPods stopped at Firebase 12). UBT uses neither package manager, so the plugin takes the zip, at the version the C++ release names (Apple SDK 13.2.0 for 14.2.0). UBT accepts a `.xcframework.zip` only when its top folder is `<Name>.xcframework/`, and unzips it into the engine's own `Intermediate` folder, so the plugin adds the extracted `.xcframework` folders with `PublicAdditionalFrameworks` instead. The module also depends on the engine's `Swift` module, as the engine's Firebase plugin does, for the Swift libraries the Apple SDK needs. Minimum iOS 15; the SDK is built with Xcode 26.4.
- **Config file:** `Build/IOS/GoogleService-Info.plist` (or `GoogleService-Info-<Configuration>.plist`, §15.2) is added with `AdditionalBundleResources` and an absolute path (the legacy build resolves relative paths against UBT's working folder). In 5.6 it lands at the bundle root in both the legacy and the modern Xcode build. In 5.8 only the generated Xcode project copies bundle resources, so a Windows-host 5.8 build may leave it out (Phase 9 checks).
- **Entitlements:** `bEnableRemoteNotificationsSupport` adds the `remote-notification` background mode and `NOTIFICATIONS_ENABLED`, but `aps-environment` only in the Windows-host build. A Mac host uses modern Xcode (the 5.6 default, always in 5.8), which takes entitlements only from a ready-made file named by `PremadeIOSEntitlements` or `ShippingSpecificIOSEntitlements` in `[/Script/MacTargetPlatform.XcodeProjectSettings]`. Neither engine has a setting for the App Attest entitlement (`com.apple.developer.devicecheck.appattest-environment`): Mac-host builds put it in the ready-made file; Windows-host builds cannot add it and fall back to DeviceCheck, which is linked into every iOS target. Firebase App Check rejects App Attest's sandbox tokens, so a build that tests App Attest sets the entitlement to `production`. App Attest also needs iOS 14 and `DCAppAttestService.isSupported`, and the C++ SDK's App Attest and DeviceCheck provider factories do not fall back to each other, so the plugin chooses one at start-up (§8.8). The plugin ships a template entitlements file with both keys, and the doctor checks that the setting points at a file that has them when Messaging or App Attest is on.
- **Push:** the APNs token arrives on `FCoreDelegates::ApplicationRegisteredForRemoteNotificationsDelegate` (on the game thread), failures on `ApplicationFailedToRegisterForRemoteNotificationsDelegate`. The engine broadcasts `ApplicationReceivedRemoteNotificationDelegate` only for notifications shown in the foreground and for taps, never for silent or data-only pushes; those reach the app only through Firebase Messaging's own app-delegate handling. Firebase's Apple SDK swizzles the app delegate to pass the APNs token to FCM (unless `FirebaseAppDelegateProxyEnabled` is `NO`), and the C++ layer swizzles `-[UIApplication setDelegate:]` and hooks the app delegate's launch, registration and notification callbacks. UE 5.8's `IOSAppDelegate` then makes itself the `UNUserNotificationCenter` delegate inside `didFinishLaunchingWithOptions`, after Firebase's hook, so foreground notifications and taps reach UE rather than Firebase's C++ listener (5.6 ships no engine source to check). The plugin therefore keeps the proxy on, also hands FCM the APNs token from `ApplicationRegisteredForRemoteNotificationsDelegate` through its ObjC++ glue, and builds `FEFBRemoteMessage` (with `bNotificationOpened` for taps) from UE's notification delegates. Phase 9 tests foreground, background, tapped and data-only messages. FCM also needs the Remote notifications background mode and an APNs authentication key uploaded to the Firebase project (§15.1).
- **URLs:** `FIOSCoreDelegates::OnOpenURL` delivers custom-scheme redirects, such as OAuth callbacks. Universal links, which email-link sign-in needs, arrive through `continueUserActivity`: 5.8 compiles that handler only with `WITH_IOS_UNIVERSAL_LINKS` (off by default) and broadcasts `FCoreDelegates::OnActivatedByProtocol`; 5.6 has no handler. Email-link sign-in is out of scope (§2.4).
- **Info.plist:** the UPL's `iosPListUpdates` hook sets `FIREBASE_ANALYTICS_COLLECTION_ENABLED` to `NO` when consent is required, `FirebaseMessagingInstallationIdEnabled` to `YES` with Messaging (§8.10), and `GOOGLE_ANALYTICS_IDFV_COLLECTION_ENABLED` from settings. The plugin never links AdSupport, so Firebase reads no IDFA and needs no App Tracking Transparency prompt.
- **Privacy manifests:** Apple requires a privacy manifest, and a signature when the SDK ships as a binary, for most of the Firebase Apple SDKs the plugin links (FirebaseCore, Installations, Messaging, Crashlytics, Firestore, Auth and RemoteConfig, and dependencies such as GoogleUtilities, nanopb, leveldb, abseil, BoringSSL and gRPC). Google's zip carries them; Phase 9 checks that UBT keeps the signatures and copies every `PrivacyInfo.xcprivacy` into the app. The App Store privacy labels stay the developer's job (§15.4).
- **Crashlytics** (only with `IOSCrashlytics` on): the C++ SDK has none, so the plugin uses Firebase's Apple SDK through an ObjC++ bridge. UBT has no hook for a custom Xcode run-script phase, so the plugin does not rely on Crashlytics' `run` script: dSYMs are uploaded with Crashlytics' `upload-symbols` tool as a post-build step or in CI (Phase 9).

### 5.9 The engine's Firebase plugin

UE 5.6 and 5.8 include `Engine/Plugins/Runtime/Firebase`, a push-notification plugin for Android and iOS that is off by default:

- On Android its UPL acts only with `[Firebase] FirebaseEnabled=True`: it adds `com.google.firebase:firebase-core:21.1.1` and `firebase-messaging:23.0.8`, the `google-services 4.4.2` Gradle plugin and its own messaging service, and copies `Build/Android/google-services.json`.
- On iOS its Build.cs links ten Firebase Apple SDK 10.29.0 frameworks (built with Xcode 15.2) whenever the plugin is enabled, with no `FirebaseEnabled` check; its iOS runtime code is compiled out by default (`WITH_IOS_FIREBASE_INTEGRATION` is 0).

Both plugins would bring two versions of the same Firebase libraries and two messaging services. So `ExtendedFirebaseLibrary.Apply`, reading the project descriptor and the target's `EnablePlugins` list, stops the build with a message on iOS when the engine plugin is enabled, and on Android when it is enabled with `FirebaseEnabled=True`; the doctor (§13) reports the same. Desktop builds are unaffected; the engine plugin has no desktop module.

### 5.10 Header isolation

All SDK includes go through `Private/Native/EFBThirdPartyIncludes.h`, which:

- wraps them in `THIRD_PARTY_INCLUDES_START` and `THIRD_PARTY_INCLUDES_END`;
- pushes, undefines and pops macros that clash with SDK headers: `check`, `verify`, `UI`, `UpdateResource`, `SendMessage`, `GetMessage`, `CreateDirectory`, `DeleteFile`, `MoveFile`, `CopyFile`, `GetObject`, `Yield`, `MemoryBarrier`, `min`, `max`;
- on Windows, includes `Windows/AllowWindowsPlatformTypes.h` and `HideWindowsPlatformTypes.h` around SDK headers that pull in `windows.h`.

Phase 0 compiles every SDK header the plugin uses through this wrapper, with warnings as errors, on 5.6 and 5.8.

### 5.11 Third-party notices

`ExtendedFirebaseLibrary.tps` records the SDK and its Apache 2.0 license. The plugin README tells developers that a game linking the SDK ships the SDK's license and notice files with its own third-party notices. The SDK's libraries also contain third-party code (curl, BoringSSL, zlib, flatbuffers, leveldb, snappy and nanopb, and for Firestore gRPC, abseil, c-ares and re2), each under its own license; the `.tps` lists them. The Android and Apple libraries the SDK pulls in (Firebase's Android and Apple SDKs, Google Play services) come under their own licenses and Google's terms, which the README names.

### 5.12 Upgrading the SDK

1. Read every release note from the pinned version to the new one: breaking API changes (14.0.0 renamed `AuthError` values), new minimums (Android API level, iOS version, Xcode, MSVC), changes to bundled libraries and fixed or new known bugs.
2. Change the pin (Decision D1) in `SDK/README.md` and its table of tested versions. `Apply` fails the build below the oldest version the plugin supports (`EFB_SDK_MIN_VERSION`) and warns above the newest tested one; the doctor shows both.
3. Android follows the zip's `firebase_dependencies.gradle`; iOS needs the Apple SDK zip at the version the release names.
4. Run Phase 0's checks 2–5 again (monolithic link, header compile, PIE cycles, rebuild), compare executable sizes and linker output, and run the native parts of the offline and emulator suites on 5.6 and 5.8, and the Phase 9 device checks for mobile.
5. Update §5.1, the known bugs in R4 and the versions in the `.tps`.

---

## 6. Shared module

### 6.1 Values and documents

- **`FEFBValue`** is a BlueprintType handle to data held in a `TSharedPtr`, because UHT does not let a USTRUCT contain arrays of itself. It has the shape of the foundation's `FEFJsonValue` but not its sharing: copies of an `FEFJsonValue` share contents that either copy can change, while an `FEFBValue` never changes once built, so Blueprint builders return new values. Kinds: Null, Bool, Integer (int64), Double (NaN and infinities allowed), Timestamp (seconds and nanoseconds; Firestore stores microseconds and rounds down, and `FDateTime` keeps 100 ns), String, Bytes, Reference (document path), GeoPoint, Array, Map. It is runtime data: not saved with assets and not replicated.
- **`FEFBFieldTransform`**: ServerTimestamp, Delete, Increment (int64 or double), ArrayUnion, ArrayRemove, Maximum, Minimum. The REST API supports all of them. The C++ SDK exposes ServerTimestamp, Delete, Increment, ArrayUnion and ArrayRemove; no client SDK exposes Maximum or Minimum, so the native back end answers `NotAvailable` for those two (Phase 4 confirms against the pinned headers).
- **`FEFBDocument`**: path, id, fields, exists, create and update times, and the native-only `bFromCache` and `bHasPendingWrites`.
- **Queries:** `FEFBFirestoreQuery` (collection or collection group, filters including composite AND/OR, order, limit, limit-to-last, cursors) and `FEFBDatabaseQuery` (order by child, key, value or priority; start, end, equal; limit first or last).

Codecs:

| Codec | Lives in | Notes |
|:--|:--|:--|
| Firestore REST JSON ↔ `FEFBValue` | Shared | `integerValue` is a JSON string (numbers accepted on input); `doubleValue` is a number, or the strings `"NaN"`, `"Infinity"` and `"-Infinity"`; `timestampValue` is RFC 3339 in UTC with 0, 3, 6 or 9 fractional digits (other offsets accepted on input); `bytesValue` is standard base64 with padding (URL-safe and unpadded forms accepted on input); `referenceValue` is the full resource name; arrays are `arrayValue.values` and cannot hold an array directly; maps are `mapValue.fields`. A server timestamp has millisecond precision. |
| Realtime Database JSON ↔ `FEFBValue` | Shared | Plain JSON. Integers beyond 2^53 lose precision in JavaScript clients and functions, so the codec warns when it writes one. |
| Callable JSON ↔ `FEFBValue` | Shared | Plain JSON. `{"@type": "type.googleapis.com/google.protobuf.Int64Value", "value": "…"}` and the `UInt64Value` form decode to integers, and int64 values beyond 2^53 are sent in that form. |
| Native `firestore::FieldValue` and `database::Variant` ↔ `FEFBValue` | ExtendedFirebase, private | Runs on SDK threads (§4.4) |
| USTRUCT ↔ map of `FEFBValue` | Shared | Below |

The USTRUCT codec follows the foundation's `UEFJsonLibrary::StructToJsonObject` and `JsonObjectToStruct`, which call `FJsonObjectConverter` with no check or skip flags and without changing case, wherever that keeps documents readable, and departs from it where Firestore has a better type:

- **Kept:** names as authored (`GetAuthoredName()`, so Blueprint struct members use their display names); case-insensitive matching on read; enums written by authored name and read with `CheckAuthoredName`; `Transient` and deprecated properties skipped; fields missing from a document leave the struct's values as they were.
- **Changed:** `FDateTime` as a Timestamp (the converter writes `yyyy.mm.dd-hh.mm.ss` text); `FGameplayTag` as its name (the converter writes `{"TagName": …}`); int64 and uint64 as integers (the converter writes doubles); object pointers rejected (the converter writes paths); `TMap` keys limited to strings, names, integers and enums.
- **Unknown enum names** on read fail that field with `InvalidArgument` and keep the rest of the struct (the converter fails the whole struct after filling part of it).
- **Renames break stored data:** renaming a Blueprint struct member or an enum's display name changes the names the codec writes, so documents already stored stop matching. The README says so.

### 6.2 Errors

- **`FEFBError`** (BlueprintType) carries an `FEFResult` (code, message, Source `Firebase` or `FirebaseAdmin`, retryable flag) plus `Service`, `Status` (Google's canonical status name), `HttpStatus`, `NativeCode` (the product's error enum value), `Reason` (a service reason such as `EMAIL_EXISTS`), `Details` (text without tokens) and, for writes, `WriteOutcome` (`NotApplied`, `Unknown` or `Applied`, §11.8). It has `IsOk()` and `ToEFResult()`. Blueprint failure pins carry the `FEFResult`, as on every UEF node; Firebase nodes also output the `FEFBError`.
- **Codes:** `EFBResultCodes` (Shared) names the codes both back ends produce, so game code never sees a back end's own names:
  - canonical statuses: `NotFound`, `AlreadyExists`, `PermissionDenied`, `Unauthenticated`, `ResourceExhausted`, `FailedPrecondition`, `Aborted`, `Unavailable`, `DeadlineExceeded`, `InvalidArgument`, `OutOfRange`, `Unimplemented`, `Internal`, `DataLoss`;
  - the foundation's: `Cancelled`, `TimedOut`, `NotAvailable`;
  - the plugin's: `NotConfigured`, `NotSignedIn`, `AppCheckFailed`, `QuotaExceeded`;
  - Authentication's normalised reasons: `EmailAlreadyInUse`, `InvalidCredentials`, `UserDisabled`, `UserNotFound`, `WeakPassword`, `InvalidEmail`, `TooManyAttempts`, `OperationNotAllowed`, `RequiresRecentLogin`, `CredentialAlreadyInUse`, `SessionExpired`, `InvalidCustomToken`.
- **How each service reports errors:**

| Service | Error body | Mapped from |
|:--|:--|:--|
| Firestore, Installations, Remote Config, App Check, FCM, Identity Toolkit (admin), IAM, OAuth | Google's envelope, `{"error": {"code", "message", "status", "details"}}` (OAuth: `{"error", "error_description"}`) | `status` |
| Identity Toolkit and Secure Token (client) | The same envelope, almost always HTTP 400, with the reason in `message` as `CODE` or `CODE : detail` | The reason (§8.2) |
| Firebase Storage v0 | By HTTP status (401, 402, 403, 404, 412, 429); an App Check failure is a 401 whose body names App Check | HTTP status |
| Realtime Database | `{"error": "<text>"}`; a 401 for an expired token and for a rules denial alike | HTTP status and text (§7) |
| Callable functions | `{"error": {"status", "message", "details"}}` with no `code`; the body's status wins over the HTTP status; an unknown status is `INTERNAL` | `status` |
| GA4 Measurement Protocol | None from the production endpoint; validation messages from the debug endpoint | — |
| Native SDK | Each product's error enum (Auth's names as renamed in 14.0.0) | A table per product |

- **One mapping table** in Shared lists each native enum value and each REST reason with the code they share. The offline suite walks it, and the emulator suite checks that both back ends give the same code for the same failure (§16).
- The platform provider turns `NotFound` into `EFPlatformResultCodes::NotFound`, and `Unauthenticated` and `NotSignedIn` into `NotSignedIn`.
- **Retryable:** `Unavailable`, `DeadlineExceeded`, `ResourceExhausted`, `Aborted` (transactions), and what `FEFResult::FromHttp` already treats as retryable (408, 429, 5xx, connection errors). Whether a call is then repeated depends on the call (§11.3).

### 6.3 Settings classes

| Class | Config | Page | Holds |
|:--|:--|:--|:--|
| `UEFBSettings` | Game | Extended Firebase | Client runtime settings and environments (§10.5, §15.2) |
| `UEFBBuildSettings` | Engine | Extended Firebase Build | Back end, services and Crashlytics per target, and `bLinkSdkInEditor`, as flat keys the Build.cs reads (§5.3); the environment each configuration packages, for the importer (§15.2) |
| `UEFBAdminSettings` | Game | Extended Firebase Admin | Credential sources and project overrides (§9.2) |

All derive from `UEFDeveloperSettings` and appear under **Project Settings → Extended Framework**. None holds a secret (§10.5).

### 6.4 Tags, messages and logs

- Native gameplay tags under `Extended.Firebase.*`, declared with `UE_DECLARE_GAMEPLAY_TAG_EXTERN` and defined with `UE_DEFINE_GAMEPLAY_TAG_COMMENT`, as the Save plugin and the platform layer do. No ini entries are needed.
- Payload USTRUCTs for every channel in §10.2.
- **Log categories:** `LogExtendedFirebase` and `LogExtendedFirebaseAdmin`, declared in Shared with `DECLARE_LOG_CATEGORY_EXTERN` and used through `UE_LOG`, as the Steam and EOS plugins declare theirs. They work at PostConfigInit and in Shipping, so a Shipping dedicated server running Admin still logs. Verbosity follows the usual `[Core.Log]` settings; there is no separate verbose switch. A Default-phase module that depends on `UnrealExtendedFrameworkLog` may also write `EF_LOG(ExtendedFirebase, …)` files.
- **What never reaches a log:** tokens (ID, refresh, App Check, Installations, OAuth, FCM), keys, passwords, email addresses, uids, installation ids, download-URL tokens and request bodies. Two engine paths can still leak, and §14 (item 7) says how the plugin limits them: `FEFHttpOperation` strips the query from the URLs it logs but keeps the path, and `LogHttp` prints full URLs on failures, timeouts and retries and at Verbose, and request headers at VeryVerbose.
- **Trace:** `Extended.Firebase.Trace 1` (development builds) logs one line per request: service, method, path template (ids replaced by `{id}`), status, duration and retries (§13).

### 6.5 Input checks and limits

Shared checks arguments before any back end sees them, so both back ends fail the same way and the native SDK never receives an argument it would throw for (§11.2). A failed check answers `InvalidArgument` on the next tick and logs the reason, not the value.

| Service | Checked before sending |
|:--|:--|
| Firestore | **Document ids:** valid UTF-8, at most 1,500 bytes, no `/`, not `.` or `..`, not matching `__.*__`. **Paths:** collection and document segments alternate; a document name is at most 6 KiB. **Field names:** at most 1,500 bytes, not matching `__.*__`; a segment that is not `[A-Za-z_][A-Za-z0-9_]*` is written in backticks, with a backslash before a backtick or a backslash, and segments are joined with `.` (in queries, `updateMask.fieldPaths` and transforms). **Documents:** at most 1 MiB by Firestore's size rules, field values at most 1 MiB minus 89 bytes, at most 20 levels of maps and arrays, no array directly inside an array. **Writes:** at most 500 field transforms per document in one commit, commit requests at most 10 MiB. **Queries:** cursors no longer than the order-by list; `in` and `array-contains-any` up to 30 values and `not-in` up to 10 (the server checks these too). |
| Realtime Database | **Keys:** at most 768 bytes of UTF-8, none of `.` `$` `#` `[` `]` `/`, no ASCII 0–31 or 127. Fewer than 32 levels. Strings at most 10 MB. One write at most 16 MB, the SDKs' limit (REST allows 256 MB; the plugin keeps one limit). |
| Storage | **Object names:** 1 to 1,024 bytes of UTF-8, no carriage return or line feed, not `.` or `..`, not starting with `.well-known/acme-challenge/`; `#`, `[`, `]`, `*`, `?`, control characters and Windows' reserved characters (`:`, `"`, `<`, `>`, `\|`) refused, as Google advises. The whole name is percent-encoded as one URL segment (`/` becomes `%2F`). Custom metadata at most 8 KiB. |
| Authentication | uids of 1 to 128 characters; custom claims at most 1,000 bytes of JSON, without the reserved names (§9.4); email syntax only (the server judges passwords). |
| Remote Config | At most 100 custom signals; keys up to 250 characters, values up to 500. |
| Messaging | Topic names matching `[a-zA-Z0-9-_.~%]{1,900}`; at most 2,000 topics per app instance. |
| Analytics | The GA4 limits in §8.9, applied by renaming and trimming rather than failing. |
| Platform layer | Board, stat and achievement ids as Firestore document ids; cloud file names as in §10.1. |

Every URL path segment built from game data is percent-encoded except `A–Z`, `a–z`, `0–9`, `_` and `-`.

---

## 7. REST layer (`ExtendedFirebaseRest`)

- **`FEFBRestClient`** builds each `FEFHttpRequest`; adds authorization and App Check through an `IEFBRequestAuthorizer`; sets the request's retry fields from the call's policy (§11.3); maps errors by service (§6.2); refreshes a credential and replays once when the answer means it expired (below); and turns off the operation's failure warnings when the caller reports failures itself.
- **Emulators:** host and port per service from `UEFBSettings`, or, only while `bUseEmulators` is on, from the variables the Admin SDKs read: `FIRESTORE_EMULATOR_HOST`, `FIREBASE_AUTH_EMULATOR_HOST`, `FIREBASE_DATABASE_EMULATOR_HOST`, `FIREBASE_STORAGE_EMULATOR_HOST` (`host:port`, no scheme). Default ports: Auth 9099, Firestore 8080, Database 9000, Storage 9199, Functions 5001, emulator UI 4000. Only in builds with development features (§10.5).

### 7.1 Authorizers and headers

| Authorizer | Adds | Used for |
|:--|:--|:--|
| `User` | `Authorization: Bearer <ID token>`, refreshed through Secure Token (Storage v0 also accepts `Firebase <token>`, which the web SDK sends) | Firestore, Storage, callables, Identity Toolkit calls on the user's behalf |
| `UserQuery` | `auth=<ID token>` in the query | The Realtime Database. Phase 3 tests whether it accepts the ID token as `Authorization: Bearer`, which would keep the token out of URLs (§14, item 7). |
| `ApiKey` | `key=` or `X-Goog-Api-Key` | Identity Toolkit, Secure Token, Installations, the Remote Config fetch, App Check exchanges; Firestore also takes it. Storage, the Realtime Database and callables get no key. |
| `Installation` | `Authorization: FIS_v2 <refresh token>` | Installations token calls |
| `ServiceAccount` | Admin's OAuth2 token (§9.3) | Admin |
| `Emulator` | `Authorization: Bearer owner` | Emulators |

- **App Check:** `X-Firebase-AppCheck` on Firestore, Storage, callables, and Identity Toolkit and Secure Token calls (as Google's web SDK sends it). The Realtime Database takes the token as the `ac=` query parameter. Installations and the Remote Config fetch take none. A limited-use token goes only on calls that ask for one (§8.6).
- **Expired credentials:**
  - Firestore, Storage and callables: a 401 or `UNAUTHENTICATED` refreshes the ID token once and replays.
  - Identity Toolkit and Secure Token: errors are HTTP 400 with a reason (`TOKEN_EXPIRED`, `INVALID_ID_TOKEN`, `CREDENTIAL_TOO_OLD_LOGIN_AGAIN`, …), so no 401 rule applies; the session rules in §11.5 do.
  - Realtime Database: a 401 means an expired token or a rules denial. The client replays once after a refresh only when the body names the token; otherwise the answer is `PermissionDenied`. Phase 3 records the exact bodies from the emulator and the live project.
  - App Check rejection (a 401 or 403 that names App Check): refresh the App Check token once and replay; then `AppCheckFailed`.

### 7.2 Endpoints

| API | Endpoint | Used by |
|:--|:--|:--|
| Identity Toolkit (user) | `https://identitytoolkit.googleapis.com/v1/accounts:<method>` | Client REST |
| Secure Token | `https://securetoken.googleapis.com/v1/token` | Client REST |
| Identity Toolkit (admin) | `https://identitytoolkit.googleapis.com/v1/projects/{p}/accounts…` | Admin |
| Firestore | `https://firestore.googleapis.com/v1/projects/{p}/databases/{db}/documents…` (`(default)` or a named database) | Both |
| Realtime Database | `{DatabaseUrl}/{path}.json`; streams with `Accept: text/event-stream` | Both |
| Firebase Storage | `https://firebasestorage.googleapis.com/v0/b/{bucket}/o/{name}`: the API Google's web SDK uses, not in Google's public reference | Client REST |
| Cloud Storage JSON | `https://storage.googleapis.com/storage/v1/b/{bucket}/o…`, uploads under `/upload/storage/v1/` | Admin |
| Callable functions | `https://{region}-{project}.cloudfunctions.net/{name}` or a full URL | Client REST |
| Installations | `https://firebaseinstallations.googleapis.com/v1/projects/{p}/installations`, `…/installations/{fid}/authTokens:generate`, `DELETE …/installations/{fid}`: the web SDK's API, unpublished | Client REST |
| Remote Config fetch | `https://firebaseremoteconfig.googleapis.com/v1/projects/{p}/namespaces/firebase:fetch`: in Google's API discovery document, though not on Firebase's reference pages | Client REST |
| Remote Config updates | `https://firebaseremoteconfigrealtime.googleapis.com/v1/projects/{p}/namespaces/firebase:streamFetchInvalidations`: the web SDK's stream, undocumented | Not in version 1 (D26) |
| Remote Config templates | `https://firebaseremoteconfig.googleapis.com/v1/projects/{p}/remoteConfig…`; server templates through `getServerRemoteConfig` | Admin |
| App Check | `https://firebaseappcheck.googleapis.com/v1/projects/{p}/apps/{app}:exchangeDebugToken` and `:exchangeCustomToken`; keys at `/v1/jwks`; `v1beta/projects/{p}:verifyAppCheckToken` | Client REST, Admin |
| FCM | `https://fcm.googleapis.com/v1/projects/{p}/messages:send`; `…/registrations/{registration}/topicSubscriptions` (an installation id or a token) | Admin |
| GA4 Measurement Protocol | `https://www.google-analytics.com/mp/collect` (EU: `region1.google-analytics.com`); `/debug/mp/collect` | Analytics sink, Admin |
| OAuth2 and IAM | `https://oauth2.googleapis.com/token`; the metadata server; `https://iamcredentials.googleapis.com/v1/projects/-/serviceAccounts/{email}:signJwt`, `:signBlob` and `:generateIdToken` | Admin |

### 7.3 Protocol facts the clients depend on

Read from Google's documentation, its discovery documents and the web, Android, C++ and Admin SDK sources (2026-12-10).

- **Identity Toolkit:**
  - The reason sits in `error.message` as `CODE` or `CODE : detail`.
  - Email enumeration protection is on by default for projects created since 15 September 2023. With it, sign-in failures read `INVALID_LOGIN_CREDENTIALS`, `createAuthUri` lists no sign-in methods, and `sendOobCode` does not report unknown addresses; `signUp` still answers `EMAIL_EXISTS`.
  - Linking an email and password to the current user goes through `accounts:signUp` with the user's `idToken`; `accounts:update` cannot link while enumeration protection is on.
  - `signInWithIdp` takes `requestUri` (`http://localhost` for tokens the game supplies), `postBody` (`id_token=…&providerId=…` or `access_token=…`, with the raw nonce for Apple), `returnSecureToken`, `returnIdpCredential` and, to link, `idToken`. Game Center uses `accounts:signInWithGameCenter` with the player ids, public-key URL, signature, salt and timestamp.
  - A Secure Token refresh answers `id_token`, `refresh_token`, `expires_in`, `token_type`, `user_id` and `project_id`.
  - A refresh token has no fixed lifetime. It ends when the user is deleted or disabled, after a password or email change, or when an administrator revokes the user's tokens (`validSince`). After a password change the client keeps the new tokens that `accounts:update` returns.
- **Firebase Storage v0:**
  - Object names are one percent-encoded segment (`/` becomes `%2F`), or the `name` query parameter on uploads.
  - Small uploads are multipart (`X-Goog-Upload-Protocol: multipart`, a JSON metadata part, then the data); the web SDK uses multipart up to 256 KiB.
  - Resumable uploads: `X-Goog-Upload-Command: start` with `X-Goog-Upload-Header-Content-Length` and `-Content-Type` returns the session in `X-Goog-Upload-URL`; then `upload` or `upload, finalize` with `X-Goog-Upload-Offset`, and `query` to learn `X-Goog-Upload-Size-Received` after a failure. Chunks start at 256 KiB and double after each success while under 32 MiB. A session lasts at most a week. Intermediate answers are 308.
  - Lists take `prefix`, `delimiter=/`, `pageToken` and `maxResults` (1–1,000) and return `prefixes`, `items` (name and bucket only) and `nextPageToken`; listing needs `rules_version = '2'` in the Storage rules.
  - A metadata `PATCH` can set `cacheControl`, `contentDisposition`, `contentEncoding`, `contentLanguage`, `contentType` and the custom `metadata` map.
  - A download URL is the object URL with `?alt=media&token=<first entry of downloadTokens>`; objects uploaded through the Cloud Storage JSON API have no token.
  - `X-Firebase-GMPID` carries the app id. Errors are classified by HTTP status.
- **Callable functions:**
  - `POST` with `Content-Type: application/json` and `{"data": …}`; other fields in the body are rejected.
  - A reply is 200 with `{"result": …}`. An error is `{"error": {"status", "message", "details"}}`; the body's status wins over the HTTP status, and an unknown status reads as `INTERNAL`. Status to HTTP: `INVALID_ARGUMENT`, `FAILED_PRECONDITION` and `OUT_OF_RANGE` 400; `UNAUTHENTICATED` 401; `PERMISSION_DENIED` 403; `NOT_FOUND` 404; `ALREADY_EXISTS` and `ABORTED` 409; `RESOURCE_EXHAUSTED` 429; `CANCELLED` 499; `UNKNOWN` and `INTERNAL` 500; `UNIMPLEMENTED` 501; `UNAVAILABLE` 503; `DEADLINE_EXCEEDED` 504.
  - The web SDK's default timeout is 70 s. `Firebase-Instance-ID-Token` (an FCM registration) is optional and omitted.
- **Installations:**
  - The client makes the installation id: 22 base64url characters whose first is `c`, `d`, `e` or `f`. It registers with `{fid, authVersion: "FIS_v2", appId, sdkVersion}` and keeps the `fid` the server returns.
  - Tokens last a week and cannot be revoked; the client refreshes one with less than an hour left. A 401 or 404 on token generation means the installation is gone: register a new id.
- **Remote Config fetch:**
  - The body holds `appId`, `appInstanceId` (the installation id) and `appInstanceIdToken` (all three required), `sdkVersion`, `languageCode`, `customSignals`, and optionally `appVersion`, `appBuild`, `countryCode`, `timeZone`, `platformVersion` and `packageName`.
  - `If-None-Match` carries the last ETag. `state` is `UPDATE`, `NO_CHANGE`, `NO_TEMPLATE` or `EMPTY_CONFIG`; the reply holds `entries`, `templateVersion`, `experimentDescriptions` and `rolloutMetadata`.
  - 429, 500, 503 and 504 back off 1 s × 2^n with ±50% jitter, up to 4 hours, remembered across launches, as the web SDK does.
- **App Check:** `exchangeDebugToken` takes `{debugToken, limitedUse}`; `exchangeCustomToken` takes `{customToken, limitedUse, jti}`; both answer `{token, ttl: "<seconds>s"}`. Google gives `exchangeDebugToken` a small quota, so it is for development only.
- **Realtime Database:**
  - `X-Firebase-ETag: true` on any method but `PATCH`; `if-match` on `PUT` and `DELETE` (`null_etag` for an empty location); a 412 returns the current value and ETag.
  - `print=silent` (an empty 204) for writes whose reply is unused, never for `POST`, which returns the new key.
  - `shallow` cannot be combined with other parameters; `timeout` is at most 15 minutes; `writeSizeLimit` rejects writes estimated too big (`WRITE_TOO_BIG`); a query on an unindexed child fails with 400.
  - Streams follow 307 redirects and deliver the events `put` and `patch` (`{path, data}`), `keep-alive`, `cancel` (the rules no longer allow the read; the stream ends) and `auth_revoked` (the token expired; reconnect with a new one).

### 7.4 What `FEFHttpOperation` gives, and what it lacks (Foundation 1.3)

- **Retries:** `MaxRetries` is 0 by default, and `POST`, `PATCH` and custom verbs are never retried unless `bAllowRetryForNonIdempotentVerbs` is set. Retries cover connection errors, timeouts, 408, 429 and 5xx; `Retry-After` is honoured up to 60 s, and an HTTP-date value counts as 0. The REST client sets these per call from §11.3 and handles 412 and the Realtime Database's ETag loop itself.
- **Success is 200–299.** A resumable upload's 308 ends as `HttpError` and is logged as a failure, so the Storage client reads `X-Goog-Upload-Status` and treats 308 as progress, quietly, until Foundation 1.4 lets a request list the statuses it accepts.
- **Query parameters** are a `TMap`, so a key cannot repeat. Repeated keys (`updateMask.fieldPaths`, `mask.fieldPaths`) are written into the URL with `EFHttp::UrlEncode`; `BuildUrl` keeps a query that is already there.
- **Body mode:** `Auto` keeps only the text of JSON and text replies, so downloads use `Bytes` and the Remote Config template call `TextAndBytes`.
- **No progress and no response size limit:** REST transfers report only start and end, and `GetBytes` checks its cap after the whole body is in memory, until Foundation 1.4.
- **Timeouts:** `TimeoutSeconds` is per attempt (30 s by default). Transfers set it from their size, and Blueprint node timeouts allow for it.
- **No streaming:** Server-Sent Events need Foundation 1.4. The engine's streaming delegate (`FHttpRequestStreamDelegateV2`) runs off the game thread, and a stream raises the request's `HttpActivityTimeout` (30 s by default) above the keep-alive interval.
- **gzip:** the engine's HTTP module decodes gzip by itself (libcurl and NSURLSession), so the Remote Config template ETag, which Google sends only to clients that accept gzip, needs no zlib code.
- **Limits:** the engine's HTTP module runs at most 256 requests at once and 16 connections per host; each Server-Sent Events stream keeps one.
- **Odd replies:** a 200 whose body is not the JSON the API returns (a proxy or captive-portal page) is a retryable `Unavailable`.
- **Logging:** the operation logs each attempt at Verbose and failures at Warning, with the query stripped but the path kept (§14, item 7).

---

## 8. Client services (`ExtendedFirebase`)

Every service is a game-instance subsystem on `UEFBSubsystemBase`, with a per-call callback on every async method (§4.7), `NotAvailable` for what its back end cannot do, the failure rules of §11, and its messages on the bus (§10.2).

### 8.1 App — `UEFBAppSubsystem`

- **Start-up:** read `UEFBSettings` and pick the environment (§15.2) and the back end (§4.3); install the App Check provider before the native app is created (§8.8); route to the emulators when asked, in builds with development features; report to `Extended.Status` as `Firebase`: state, project id, environment, back end, emulator flag, whether a user is signed in and with which provider, listener count. Never keys, tokens or the uid.
- **Readiness:** `GetState()` (`EEFServiceState`), `WhenReady(Callback)` and the **Wait For Firebase** node; `InitializeApp()` for games that start Firebase later (`bAutoInitialize` off). Calls made while the app starts wait for it; calls on an app that is not configured answer `NotConfigured` (§11.4).
- **Emulators:** the REST back end rewrites its URLs (§7). The native back end calls Auth `UseEmulator` (desktop token refreshes ignored it before 14.1.0, firebase-cpp-sdk#1934), points Firestore at the emulator with `Settings::set_host` and `set_ssl_enabled(false)`, and calls Storage `UseEmulator` (13.3.0 and later) and Functions `UseFunctionsEmulator`. The Realtime Database's C++ API has no emulator call (§8.4); Remote Config, App Check and Installations have no emulator at all (§16).
- **Apps:** one app per game instance; named apps are internal, for PIE clients (§4.5, D27).
- **`Extended.Firebase.Doctor`** (runtime half): prints the SDK version, the compiled services and whether they match the current settings, the chosen back end and why, the environment and emulator routing (§13).

### 8.2 Authentication — `UEFBAuthSubsystem`

| Operation | Native | REST | Notes |
|:--|:--|:--|:--|
| Sign in anonymously | Yes | `accounts:signUp` | REST restores the saved session (below) instead of making a new user at every launch |
| Email and password: sign in, create account | Yes | `accounts:signInWithPassword`, `accounts:signUp` | With email enumeration protection, failed sign-ins read `INVALID_LOGIN_CREDENTIALS` (§7.3) |
| Custom token | Yes | `accounts:signInWithCustomToken` | The path for Steam, EOS and other platform logins |
| Credential from a token the game got elsewhere (Google, Apple, Play Games, GitHub, OpenID Connect) | Yes, on every platform; the `…WithProvider` sign-in flows only on Android and iOS (`kAuthErrorUnimplemented` elsewhere) | `accounts:signInWithIdp` | Apple: an OAuth credential with the raw nonce. Play Games: a server auth code obtained on Android. Microsoft access tokens are not accepted, because Firebase cannot check their audience. |
| Game Center | Apple platforms only (a stub on desktop, macOS included) | `accounts:signInWithGameCenter` | |
| Link and unlink providers | Yes | Email and password: `accounts:signUp` with the current `idToken`. Providers: `accounts:signInWithIdp` with `idToken`. Unlink: `accounts:update` with `deleteProvider`. | Upgrades an anonymous player to a permanent account; conflicts below |
| Profile, password, email verification, password reset, reauthenticate, reload, delete | Yes | `accounts:update`, `accounts:sendOobCode`, `accounts:lookup`, `accounts:delete` | Email changes use `SendEmailVerificationBeforeUpdatingEmail` (`UpdateEmail` was removed in 13.0.0); REST uses `sendOobCode` with `VERIFY_AND_CHANGE_EMAIL`. Deleting or changing credentials can answer `RequiresRecentLogin`. |
| ID token and claims | `GetToken(force)`; `GetIdTokenResult` (14.2.0) | Secure Token refresh; claims decoded from the token | Refreshed `IdTokenRefreshMarginSeconds` before expiry (§11.5) |
| Listeners: auth state, ID token | SDK listeners | Raised by the subsystem | |
| Phone numbers, multi-factor, email links | — | — | Not in version 1 (§2.4, D19) |

- **Credential provider:** `SetCredentialProvider` in C++, and the `OnCredentialRequested` Blueprint event answered with `SubmitCredential`. The provider returns an `FEFBCredential`: a custom token, an identity-provider token (with its nonce), a Play Games server auth code, Game Center fields, or an email and password, together with an account fingerprint, such as a hash of the SteamID, that tells the plugin which platform account the credential belongs to (§11.5). As in the PlayFab plugin, one request runs at a time, an answer must come within `CredentialProviderTimeoutSeconds` (30 s), late answers are dropped, and auto-login waits one tick after start-up. Unlike the PlayFab plugin, the provider is asked only when there is no session or the saved refresh token is rejected, never for a routine token refresh.
- **Saved session (REST):** with `bPersistRestSession` (on by default, D15) the refresh token, uid, provider and account fingerprint are kept in `FEFCredentialStore`, service `UnrealExtendedFirebase.<ProjectId>`, account `<AppName>`, so an anonymous player keeps their account. The store is documented today for editor tools, not secrets a shipped game needs, and keeps every UEF game of an OS user in one folder; Foundation 1.4 widens its scope and separates games (§10.6), or the plugin keeps its own store in the project's `Saved` folder, protected the same way. On macOS an unsigned build can trigger a keychain prompt; on Linux the file is plain (mode 0600) and the store logs a warning the first time. The native desktop Auth keeps its own session (§4.5).
- **Steam or EOS without a dedicated server:** the client gets a session ticket or EOS ID token; a callable Cloud Function verifies it (for Steam, `ISteamUserAuth/AuthenticateUserTicket` with the publisher key, which stays on the server) and mints a custom token for the uid `steam:<SteamID64>` or `eos:<ProductUserId>` with the Node Admin SDK; the client calls `SignInWithCustomToken`. Decision D10 decides whether this reference function ships with the plugin.
- **Errors:** REST reasons and native `AuthError` values map to the normalised codes in §6.2, among them `EMAIL_EXISTS`, `INVALID_LOGIN_CREDENTIALS` (and the older `EMAIL_NOT_FOUND` and `INVALID_PASSWORD`), `USER_DISABLED`, `USER_NOT_FOUND`, `TOKEN_EXPIRED`, `INVALID_REFRESH_TOKEN`, `WEAK_PASSWORD`, `PASSWORD_DOES_NOT_MEET_REQUIREMENTS`, `INVALID_EMAIL`, `TOO_MANY_ATTEMPTS_TRY_LATER`, `OPERATION_NOT_ALLOWED`, `CREDENTIAL_TOO_OLD_LOGIN_AGAIN`, `INVALID_CUSTOM_TOKEN`, `CREDENTIAL_MISMATCH`, `INVALID_IDP_RESPONSE`, `FEDERATED_USER_ID_ALREADY_LINKED` and `MISSING_OR_INVALID_NONCE`. A refresh that answers `USER_DISABLED`, `USER_NOT_FOUND`, `TOKEN_EXPIRED` or `INVALID_REFRESH_TOKEN` ends the session (§11.5).
- **Link conflicts:** REST answers `FEDERATED_USER_ID_ALREADY_LINKED` or `EMAIL_EXISTS` (with `returnIdpCredential`, the reply carries the credential to sign in with); the native SDK answers `kAuthErrorCredentialAlreadyInUse`, `kAuthErrorEmailAlreadyInUse`, `kAuthErrorAccountExistsWithDifferentCredentials` or `kAuthErrorProviderAlreadyLinked` (it returns the updated credential only on iOS, for Apple). Both become `CredentialAlreadyInUse`, with the provider of the account that holds the credential. The game chooses: switch to that account (the anonymous account's data stays behind unless a function moves it) or stay.
- **Language:** `LanguageCode` (default: the game's current culture) goes to `X-Firebase-Locale` on REST email calls and to `set_language_code` natively, so verification and reset emails use the player's language.
- **Anonymous accounts** never expire on plain Firebase Authentication (up to 100 million per project). Deleting unlinked anonymous accounts after 30 days needs the Identity Platform upgrade, which bills monthly active users above 50,000 on Blaze and limits Spark projects to 3,000 daily active users (D23, §15.3).
- **Limits:** 45,000 custom-token sign-ins a minute per project; 100 new accounts an hour per IP address, which shared addresses (LAN events, cafés) can reach with anonymous sign-ups.

### 8.3 Cloud Firestore — `UEFBFirestoreSubsystem`

| Operation | Native | REST |
|:--|:--|:--|
| Get document (`Default`, `Server`, `Cache`) | Yes | Server only |
| Set (replace, merge, merge fields), update, add with generated id, delete | Yes | `PATCH` with `updateMask`, `commit` |
| Query: filters, AND/OR, order, limit, limit-to-last, cursors, collection groups | Yes (`Filter::Or` and `And`, `LimitToLast`, `WhereNotIn`, `WhereArrayContainsAny`) | `runQuery` |
| Aggregations | Count only (`Query::Count()`, since 11.0.0) | `runAggregationQuery`: count (with an optional cap), sum, avg; one to five per query |
| Atomic batch | `WriteBatch` | `commit` |
| Transaction (C++ only, one shape for both back ends, §11.7) | SDK transaction | `beginTransaction`, reads, `commit` |
| Document and query listeners | Yes | — |
| Offline cache, network on and off, wait for pending writes, clear cache | Yes | — |
| Named databases | `Firestore::GetInstance(app, database)`, since 11.1.0 | Yes |

- **Listeners** return an `FEFBListenerHandle` and deliver snapshots with document changes (added, modified, removed, old and new index) and the `bFromCache` and `bHasPendingWrites` flags; changes to those flags alone are skipped unless the listener asks for them. The listener contract is in §11.6.
- **Writes and the network:** a native write completes when the server acknowledges it; offline it stays pending while local reads already show it (§11.8). `ServerTimestampBehavior` (Estimate by default) decides what reads show for a server timestamp the server has not yet set.
- **Invalid arguments:** the C++ SDK throws `std::invalid_argument` or `std::logic_error` on misuse. Shared checks paths, ids, field paths, cursors and query shapes first (§6.5), and the native module catches anything left (§11.2).
- **REST queries:** `runQuery` answers a JSON array. `transaction` appears only in the first element, and only when one was asked for; elements without `document` report progress; elements carry `readTime`, `skippedResults` and `done`, and `explainMetrics` comes last; a query that matches nothing returns one element with only `readTime`. A body that is not a complete array fails the whole call (§11.11).
- **Aggregations:** count, sum and avg are billed one read per 1,000 index entries read, at least one; they cannot be listened to or served from the cache, and they stop after 60 s.
- **Limits:** a document at most 1 MiB, nesting at most 20 levels, a commit request at most 10 MiB, at most 500 field transforms per document per commit; transactions run at most 270 s, 60 s idle, with a 20 s lock deadline. Since March 2023 a commit has no limit on the number of writes. The checks are in §6.5.
- **Blueprint** gets no transactions. It gets field transforms (increment, server timestamp, array union and remove, and on REST maximum and minimum) and Cloud Functions for logic that must be atomic.
- **Indexes:** Firestore limits writes to a collection whose documents have a sequentially increasing indexed field, such as a timestamp, to 500 a second, and it indexes every field by default. The platform layer's documents carry server timestamps, so the shipped `firestore.indexes.json` exempts those fields from indexing (§14). No fixed write rate per document is documented, but a document every player writes to still contends; the platform layer writes one document per player.
- **Billing:** every get and query costs at least one read; a listener that was disconnected for more than 30 minutes is billed as a new query when it reconnects (Google states this for its mobile and web SDKs; Phase 4 assumes the same for C++) (§15.3).

### 8.4 Realtime Database — `UEFBDatabaseSubsystem`

- **Operations:** get, set, update children, push (the REST back end makes the key on the client and writes with `PUT`, §11.3), remove, set priority; queries (order by child, key, value or priority; start, end, equal; limit first or last). REST results arrive unordered, so the subsystem sorts them; `shallow=true` cannot be combined with other parameters; a query on an unindexed child answers `FailedPrecondition` naming the path to index.
- **Compare and set:** native `RunTransaction` (C++ only). Over REST, an ETag loop: read with `X-Firebase-ETag: true`, write with `if-match`; a 412 carries the current value and ETag, so the next attempt needs no read; at most five attempts (§11.7).
- **Server values:** `{".sv": "timestamp"}` everywhere. Google's REST guide documents no other server value, so Phase 3 tests `{".sv": {"increment": n}}` against the live project (the emulator may accept more than production does) and Phase 4 checks the C++ API; where increments are missing, the ETag loop does the job.
- **Listeners:** native value and child events, each with an `FEFBListenerHandle`. REST listeners use Server-Sent Events once Foundation 1.4 streams: one connection each, at most `MaxRestListenersPerHost` (8) per database, reconnecting as §11.6 describes.
- **Presence (native):** `OnDisconnectSetValue`, `OnDisconnectUpdateChildren`, `OnDisconnectRemoveValue`, `OnDisconnectCancel`. The presence helper re-registers its disconnect write every time `.info/connected` turns true, the pattern Firebase documents for presence. On the native desktop back end, the SDK's desktop code passes `OnDisconnect` operations to the connection (Phase 4 confirms they fire). Over REST, presence is a heartbeat (§10.1), timed with the server clock (§11.12).
- **Native settings:** `set_persistence_enabled` stores data in LevelDB on desktop, though Google's known-issues list still says desktop has no persistence, and a fix for the setting being lost when a Database instance is re-created (PR #1989) is not released yet. The C++ API has no emulator call; Phase 4 tries the emulator's URL (`http://127.0.0.1:9000/?ns=<project id>`) as the database URL.
- **Limits:** 200,000 simultaneous connections per database (100 on the Spark plan); about 1,000 writes a second per database, a soft limit above which writes may be slowed; 64 MB written per minute; a single read at most 256 MB. Keys and sizes are checked as in §6.5. Downloads are billed with their protocol and TLS overhead (§15.3).

### 8.5 Cloud Storage — `UEFBStorageSubsystem`

- **Transfers:** `PutBytes`, `PutFile`, `GetBytes` (with a size cap), `GetFile`, each with progress and cancel through an `FEFBTransferHandle`. Pause and resume on the native back end (the SDK's desktop code implements them too; Phase 4 confirms). REST transfers cannot pause; a resumable REST upload picks up after a failure within its session, and reports progress per chunk only once Foundation 1.4 adds progress (§7.4).
- **Files:** `GetFile` writes to a temporary file and renames it when the download completes. File paths pass the foundation's file-access policy (`EFJson::IsFileAccessAllowed`, game thread only), which allows every path unless the core framework installs a policy; Decision D5 proposes a general one.
- **Management:** download URL, get and update metadata (content type, cache control, content disposition, encoding and language, custom metadata up to 8 KiB), list with page tokens (1 to 1,000 a page), list all, delete. The C++ SDK has `List(max results, page token)` since 13.6.0 and no `ListAll`, so list all pages through `List`.
- **REST:** the Firebase Storage API (§7.3) with the user's ID token, so Storage Security Rules apply. Listing needs `rules_version = '2'`, and list replies hold names only, so `FEFBStorageItem` size and time cost one metadata request per item (`bIncludeMetadata`). Small uploads are multipart, larger ones resumable; whole objects stay in memory up to `MaxRestTransferBytes`.
- **Writes to one object:** Cloud Storage allows about one write a second to the same object name, so the subsystem runs writes to a name one at a time and replaces a queued write with a newer one to the same name (cloud saves, §10.1).
- **Download URLs** carry a token that grants read access to anyone holding the URL; they are never logged.
- **Timeouts** scale with the size of the transfer (§7.4).
- **Billing:** since 3 February 2026 Cloud Storage for Firebase needs the Blaze plan, and Spark projects lost access to their buckets. Default buckets provisioned on or after 30 October 2024 are `<project>.firebasestorage.app`; older ones keep `<project>.appspot.com`. The free usage depends on the bucket's name and region (§15.3).

### 8.6 Cloud Functions — `UEFBFunctionsSubsystem`

- `CallFunction(Name, Region, Payload, Options, OnDone)` and `CallFunctionByUrl(Url, Payload, Options, OnDone)`. Options: timeout (70 s by default, as in Google's SDKs), a limited-use App Check token, and `bIdempotent`, the caller's promise that the function is safe to repeat; only then does the plugin retry a call after sending it (§11.3). Native: `GetHttpsCallable` and `GetHttpsCallableFromURL` (since 9.1.0), the limited-use token through `HttpsCallableOptions` (13.6.0).
- Typed helpers take and return USTRUCTs through the codec in §6.1; int64 values in the wrapped form decode to integers.
- The REST back end implements the callable protocol (§7.3) and maps the status in the body, which wins over the HTTP status.
- **Replay protection:** Firebase does not reject a limited-use token that was already used. With `consumeAppCheckToken` (beta, Node functions only) it marks the request `app.alreadyConsumed`, and the function must refuse it; the reference functions do (D10).
- **Streaming callables** (2nd-generation functions streaming their reply as Server-Sent Events) are not in version 1 (§2.4).
- Emulator routing to port 5001 in builds with development features.

### 8.7 Remote Config — `UEFBRemoteConfigSubsystem`

- **Defaults** from a map or an optional `UEFBRemoteConfigDefaults` data asset.
- **Fetch settings:** minimum fetch interval 12 hours by default, as in Firebase's SDKs; shorter intervals only in builds with development features, since Google meant low intervals for teams of about ten developers. Fetch timeout 60 s.
- **Calls:** `Fetch`, `Activate`, `FetchAndActivate`, `EnsureInitialized`, `SetCustomSignals` (at most 100; keys up to 250 characters, values up to 500).
- **Reads** (`BlueprintPure`): `GetBool`, `GetInt64`, `GetDouble`, `GetString`, `GetBytes`, `GetJsonObject`, `TryGetStruct<T>`, `GetValueWithSource` (static, default, remote), `GetKeysByPrefix`.
- **Billing:** since 1 September 2026 each project gets 100,000 fetches a day free; above that Blaze projects pay per fetch and Spark projects are throttled after a 30-day grace period. Projects that used Remote Config before then move over on 1 December 2026 (Spark) or 1 February 2027 (Blaze, and Spark projects that upgraded before 15 November 2026). Reading cached values is free; every fetch counts, including the one after each realtime notice. So the 12-hour default stays, and the doctor warns about shorter intervals in Shipping (§15.3).
- **Realtime updates:** native on Android and iOS through `AddOnConfigUpdateListener` (since 11.0.0); the desktop SDK's listener does nothing. The web SDK streams update notices from an undocumented endpoint (§7.2); using it over REST is Decision D26 (not in version 1). Updates never activate themselves: an update broadcasts `Extended.Firebase.RemoteConfig.Updated` with the changed keys, and the game calls `Activate` at a safe moment, which broadcasts `Extended.Firebase.RemoteConfig.Activated`.
- **REST fetch:** needs an installation id and token (§8.12) and the app id of the Web app registered for desktop (§15.1). Activated values are kept in `Saved/` for the next launch. A throttled fetch keeps the active values and backs off as the web SDK does, remembered across launches (§7.3). `languageCode` comes from `LanguageCode` (§8.2).
- **Conditions:** desktop REST clients never match conditions that need Google Analytics (audiences, user properties, first-open time), `app.build` (Apple and Android only) or Personalization, and A/B Testing needs the Analytics SDK, so desktop players are never in an experiment. Percent, country and custom-signal conditions work.

### 8.8 App Check — `UEFBAppCheckSubsystem`

- **Providers:** Android uses Play Integrity. iOS uses App Attest where `DCAppAttestService.isSupported`, and DeviceCheck otherwise; the C++ SDK's two factories do not fall back to each other, so the plugin chooses at start-up. Desktop has no attestation, so it uses the Debug provider in development and the Custom provider in production. The provider factory is installed before the native App is created, as Google's App Check guide requires.
- **Custom provider:** `FEFBAppCheckCustomProvider` is a delegate that returns a token the game got from its own back end. For a Steam or EOS game that back end is a Cloud Function or a dedicated server that verified the platform ticket and minted an App Check token (Admin, §9.4).
- **Calls:** `GetAppCheckToken(bForceRefresh)`, `GetLimitedUseAppCheckToken()` (13.5.0; for replay-protected calls), `SetTokenAutoRefreshEnabled`, and a token listener that broadcasts `Extended.Firebase.AppCheck.TokenRefreshed` with the expiry time only. Which requests carry the token is listed in §7.1.
- **Debug tokens:** since 13.12.0 the native Debug provider makes a token itself and logs it for registration in the Firebase console. The plugin can supply one instead, from the sources the C++ SDK reads (`FIREBASE_APPCHECK_DEBUG_TOKEN`, `AppCheckDebugToken`, `APP_CHECK_DEBUG_TOKEN`, or `~/.config/configstore/firebase-appcheck.json`), from `-FirebaseAppCheckDebugToken=`, or from the editor's credential store; never from an ini file, and only in builds with development features. Google gives `exchangeDebugToken` a small quota.
- **Token lifetime:** one hour by default, settable per app from 30 minutes to 7 days in the console; the SDKs refresh at about half of it. A shorter lifetime means more attestations, more latency and faster use of the providers' quotas.
- **Quotas:** Play Integrity allows 10,000 token requests a day per Cloud project by default; once the game is on Google Play, the Play Console's form raises it (it can take a week). Apple asks apps to keep App Attest key attestations under 100 a second across all installs and to bring at most 10 million users a day onto App Attest. App Check rejects App Attest's sandbox tokens (§5.8).
- **When no provider can attest** (no Google Play services, App Attest unsupported and DeviceCheck failing, a desktop build without its custom back end), requests go out without a token; where enforcement is on they fail with `AppCheckFailed`, and the status says why.
- **Known bug:** with 14.2.0 on desktop, only the first App's requests carry a token (firebase-cpp-sdk#1970, fixed in the unreleased notes); named apps are internal to PIE (D27), so only multi-PIE sessions on the native desktop back end are affected.
- **Enforcement:** turn it on for a product only when every platform that ships has a provider that passes; a Steam build passes only through the Custom provider. A change takes up to 15 minutes to apply. Google enforces replay protection by itself only for Firebase AI Logic; elsewhere the function or server checks it (§8.6).

### 8.9 Analytics — `UEFBAnalyticsSubsystem` and `UEFBAnalyticsSinkSubsystem`

**Mobile (native):** `LogEvent`, `SetUserProperty`, `SetUserId`, `SetConsent`, `SetAnalyticsCollectionEnabled`, `ResetAnalyticsData`, `GetAppInstanceId`.

- Direct calls bypass the foundation's consent, its global attributes and its other sinks, so they answer `NotAvailable` while `UEFAnalyticsSubsystem::IsCollecting()` is false, and the README points games to `RecordEvent`.
- The native SDK records its automatic events (`first_open`, `session_start` and others) whenever collection is on. That is an exception to `ARCHITECTURE.md`'s rule that plugins never send analytics on their own (D28). Automatic screen reporting is turned off (`google_analytics_automatic_screen_reporting_enabled` on Android, `FirebaseAutomaticScreenReportingEnabled` on iOS), since a UE game has one native screen.

**Desktop and Linux (`FEFBGa4MeasurementClient`):** the GA4 Measurement Protocol cannot feed a Firebase app stream without the Firebase SDK on the device, so desktop builds send to a GA4 **web** data stream (D25):

- **Identifiers:** `client_id` is made once per installation and kept in `Saved/`; `user_id` is sent only after consent.
- **`session_id`:** a positive integer. The foundation's session id is a GUID, and its start time is private and measured on a process clock, so the sink uses the Unix seconds of the earliest `TimestampUtc` it has seen for each `FEFAnalyticsEvent::SessionId` (Foundation 1.4 may expose the session start in UTC). Google documents taking `session_id` from its own tagging libraries; a value made this way has the right form but no documented guarantee.
- **`engagement_time_msec`:** the time the game window had focus since the previous event of the session, at least 1 ms. Google recommends it, with `session_id`, for Realtime and user counts; it is not required.
- **`timestamp_micros`:** corrected with the server clock (§11.12). Events older than 72 hours are dropped and counted; Google's default mode would otherwise move them to 72 hours ago.
- **Limits:** 25 events a request (the foundation hands over batches of its `MaxBatchSize`, so the sink splits them), 25 parameters an event, 25 user properties; event and parameter names up to 40 characters, parameter values up to 100, user-property names up to 24 and values up to 36; request bodies under 130 kB. The foundation's five global attributes (project, build, configuration, platform, engine) are sent once per request as user properties, cut to 36 characters, so events keep their 25 parameters.
- **Names:** forwarded message channels arrive as event names with dots, trimmed to 128 characters, and payload fields arrive camelCased. The sanitiser replaces characters GA4 does not allow with `_`, makes the name start with a letter, and shortens it to 40 characters with a short hash so distinct names stay distinct.
- **Reserved names:** events such as `session_start`, `session_end`, `first_visit`, `user_engagement`, `error` and `app_exception` are renamed with an `ef_` prefix and keep their name in `original_name`. Parameter names starting with `_`, `firebase_`, `ga_`, `google_` or `gtag.`, and `firebase_conversion`, are renamed the same way; so are user properties starting with `_`, `firebase_`, `ga_` or `google_`, and `first_open_time`, `first_visit_time`, `last_deep_link_referrer`, `user_id` and `first_open_after_install`.
- **Device and place:** `device` (category `desktop`, language, screen resolution, operating system and version, model, brand) comes from the platform layer. The client never looks up its own location; the proxy may fill `ip_override` from the caller's address.
- **`consent`:** `ad_user_data` and `ad_personalization`, `DENIED` unless the game grants them.
- **The API secret:** Google's guidance is that the secret is private and must not ship in client code. Production desktop builds therefore send to `Ga4ProxyUrl`, a project-owned endpoint (for example a Cloud Function) that checks the caller (§14) and adds the secret. Sending straight to Google with the secret is a development mode: the secret comes from `FIREBASE_GA4_API_SECRET`, `-FirebaseGa4ApiSecret=` or the credential store, never from a config field.
- **Validation:** development builds can send to `/debug/mp/collect` and log the returned `validationMessages`; the debug endpoint checks neither the secret nor the measurement id, and the production endpoint never reports malformed events.
- **What it gives:** Google describes the Measurement Protocol as an addition to its tagging, and sending from a desktop game to a web stream is not a documented setup. Reports work with the session and engagement parameters, but nothing is collected automatically, and geography and device data appear only when sent (R14).

**The sink** (`FEFBAnalyticsSink : IEFAnalyticsSink`, name `Firebase`) is created by `UEFBAnalyticsSinkSubsystem` only when `bSendAnalyticsEvents` is on and there is somewhere to send to (the native SDK on mobile, a measurement id or proxy URL on desktop), as the PlayFab sink exists only with a title id:

- It is added with `AddSink` (a sink of the same name replaces the old one, and `DisabledSinks` applies); every call is on the game thread.
- It maps each `FEFAnalyticsEvent` to a native event or a Measurement Protocol event, sanitising as above; attributes that parse as numbers are sent as numbers so they can serve as metrics.
- It holds up to 1,000 events after retryable failures and backs off from 5 seconds to 5 minutes, the PlayFab sink's numbers. `Flush(true)` at shutdown writes what it cannot send to `Saved/` and sends it at the next launch, as the foundation's Http sink does (until D5's shared outbox). `DiscardPending()` deletes held events and cancels requests in flight. While the sink is not ready, the foundation itself holds up to 2,000 events for it and drops them at shutdown.
- `IsReady()` once configured; `DescribeStatus()` gives queue sizes and the last error, never ids or secrets.

**Consent:** `UEFAnalyticsSubsystem` holds events until consent and calls `DiscardPending()` on Denied. Its `OnConsentChanged` is a dynamic delegate, broadcast only when the value changes and not for the consent loaded at start-up. So `UEFBAnalyticsSinkSubsystem` initialises after it (`InitializeDependency`), applies the current state once, then binds a `UFUNCTION` with `AddDynamic`. The native collection flag follows `IsCollecting()` (enabled, not denied, and consent given where required), not the consent value alone. When the project requires consent, mobile builds start with collection off (§5.7, §5.8). Measurement Protocol requests carry the `consent` field.

**Servers:** Admin's `FEFBAdminAnalytics` sends server events, such as purchases a server has verified, with the player's `client_id`, which the client reports to the server. The server's secret comes from the environment or the credential store (§9.2).

### 8.10 Cloud Messaging — `UEFBMessagingSubsystem` (Android and iOS)

- **Registration by installation id:** C++ 13.12.0 added `Register`, `Unregister`, `SetRegistrationOnInitEnabled` and `OnRegistrationReceived`, and deprecated the token calls (`GetToken`, `DeleteToken`, `SetTokenRegistrationOnInitEnabled`, `OnTokenReceived`), as firebase-messaging 25.1.0 on Android and the Apple SDK 12.18.0 did; FCM's HTTP v1 API deprecates `Message.token` in favour of an installation-id target. The plugin registers by installation id (D24), turned on with `firebase_messaging_installation_id_enabled` on Android and `FirebaseMessagingInstallationIdEnabled` on iOS (§5.7, §5.8).
- **Calls:** `RequestPermission` (iOS prompt; Android 13 and later through `AndroidPermission`, §5.7), `Register`, `Unregister`, `SetRegistrationOnInitEnabled`, `SubscribeToTopic`, `UnsubscribeFromTopic`.
- **`FEFBRemoteMessage`:** message id, sender, notification title, body and icon, data map, `bNotificationOpened`, collapse key, sent time.
- **Delivery:** on Android, data-only messages reach the app in the background; a message with a notification and data shows in the tray while the app is in the background, and its data comes with the tap. On iOS, foreground messages and taps arrive through UE's delegates (§5.8), and silent pushes only through Firebase's own handling.
- **Messages:** `Extended.Firebase.Messaging.Registered` (no installation id or token in the payload) and `Extended.Firebase.Messaging.MessageReceived`. The doctor warns when a Messaging channel is forwarded to analytics, because message data would become analytics attributes (§10.2).
- **Topics:** names as in §6.5; at most 2,000 per app instance; Google advises resubscribing at most once a month.
- Desktop and Linux answer `NotAvailable`. Servers send through Admin (§9.5).

### 8.11 Crash reports — `UEFBCrashlyticsSubsystem`

- **Android and iOS:** native bridges (JNI and ObjC++) for `Log`, `SetCustomKey`, `SetUserId`, `RecordException(Name, Reason, Frames)`, `SetCrashlyticsCollectionEnabled`, `DidCrashOnPreviousExecution`, `SendUnsentReports`, `DeleteUnsentReports`. Crashlytics keeps at most 64 custom keys of up to 1 kB, 64 kB of logs per session (older lines are dropped) and the last 8 non-fatal exceptions per session; the bridges trim to those limits.
- **Desktop and Linux:** `SetCustomKey` and `SetUserId` write into `FGenericCrashContext::SetGameData` (game thread), so the engine's own crash reports carry the same keys; the other calls succeed and do nothing. This is the one service that does not answer `NotAvailable` on desktop, so game code needs no platform checks; `IsCrashReportingAvailable()` tells whether reports reach Crashlytics.
- A user id set with `SetUserId` is personal data and belongs in the store declarations (§15.4).

### 8.12 Installations — `UEFBInstallationsSubsystem`

- `GetInstallationId`, `GetInstallationToken(bForceRefresh)` and `DeleteInstallation`.
- Native on Android and iOS. The C++ SDK's Installations is a stub on desktop, so desktop builds use the Installations REST API (§7.3), which the REST Remote Config fetch needs anyway (§8.7).
- `DeleteInstallation` removes the data Firebase keeps for the installation within 180 days, but not Analytics data, and a new id is made the next time one is needed; it is one part of an erasure request, not all of it (§14). Firebase deletes ids unused for 270 days by itself.
- Installation ids never go to analytics or to logs (§14).

---

## 9. Server and tools layer (`ExtendedFirebaseAdmin`)

### 9.1 Who may use it

- **Machines the developer runs:** dedicated servers, build machines, the editor and commandlets. Admin and its Blueprint module build only for Win64, Mac and Linux (D16), so no mobile build carries them.
- **Never game clients, listen servers or P2P hosts** (§2.3, rule 7). Admin's subsystems are created only for a dedicated-server game instance (`IsDedicatedServerInstance()`, or a `UE_SERVER` target), in the editor and in commandlets.
- **Shipping and Test:** Admin is compiled out of Shipping and Test builds of Game and Client targets. A tool packaged as a game opts in with `ProjectDefinitions.Add("EFB_ALLOW_ADMIN_IN_SHIPPING=1")` in its `.Target.cs`. A project definition, not a global one, because `GlobalDefinitions` needs a unique build environment, which launcher engines refuse.
- **PIE:** Admin subsystems exist on a PIE session's dedicated-server instance. On PIE clients and standalone PIE they exist only when `bAllowAdminInPIEClients` is on, for testing server code in one process; that setting is ignored outside the editor.
- **Never reads credentials** from inside the project's `Content` or `Config` folders, and the cook check stops a package that carries a key (§13).

### 9.2 Credentials and roles

The first source that works wins:

1. Command line `-FirebaseServiceAccountPath=<file>`.
2. Environment `FIREBASE_SERVICE_ACCOUNT_JSON` (inline JSON, for container secrets).
3. Environment `GOOGLE_APPLICATION_CREDENTIALS` (path to a key file).
4. The metadata server on Compute Engine, GKE or Cloud Run: `http://metadata.google.internal/computeMetadata/v1/instance/service-accounts/default/token` with `Metadata-Flavor: Google`. Probed only on servers, with a two-second timeout, once per process.
5. Editor and tools: `FEFCredentialStore`, service `UnrealExtendedFirebaseAdmin`, account `<ProjectId>`.
6. Emulators: no credentials; `Bearer owner`.

- **Key files** must be of type `service_account`. `authorized_user` files (from `gcloud auth application-default login`) and `external_account` files (workload identity federation) answer `NotAvailable` in version 1.
- **Keyless signing:** with the metadata server there is no private key, so custom tokens, App Check custom tokens and signed URLs are signed through IAM Credentials `signJwt` or `signBlob`, which needs the Service Account Token Creator role on the account and the IAM Service Account Credentials API.
- **Scopes on Compute Engine:** a metadata token carries only the access scopes the VM was given; the default scopes lack `cloud-platform`, and the Realtime Database needs `userinfo.email` and `firebase.database` as well. Cloud Run and GKE accept a `scopes` parameter on the token request. The doctor reports the scopes a server's token carries (§13), and Phase 2b records what each host type allows.
- **The GA4 secret for server events** comes from `FIREBASE_GA4_API_SECRET` or the credential store, never a setting (§8.9).

**Least privilege.** The key Firebase makes for the Admin SDK (`firebase-adminsdk-…@`) can do almost anything in the project. A dedicated server gets its own service account with only the roles it uses:

| Work | Role |
|:--|:--|
| Manage users, verify ID tokens with revocation checks | Firebase Authentication Admin (`roles/firebaseauth.admin`) |
| Firestore data | Cloud Datastore User (`roles/datastore.user`) |
| Realtime Database data | Firebase Realtime Database Admin (`roles/firebasedatabase.admin`) |
| Storage objects | Storage Object Admin (`roles/storage.objectAdmin`) on the bucket |
| Send messages, manage topic subscriptions | Firebase Cloud Messaging Admin (`roles/firebasecloudmessaging.admin`) |
| Remote Config templates | Firebase Remote Config Admin (`roles/firebaseremoteconfig.admin`), or Viewer for server templates only |
| App Check replay protection | Firebase App Check Token Verifier (`roles/firebaseappcheck.tokenVerifier`) |
| Keyless signing (custom tokens, signed URLs) | Service Account Token Creator (`roles/iam.serviceAccountTokenCreator`) on the signing account |
| Google ID tokens without a key | Service Account OpenID Connect Identity Token Creator (`roles/iam.serviceAccountOpenIdTokenCreator`) |
| Calling IAM-protected functions | Cloud Run Invoker (`roles/run.invoker`; first-generation functions: `roles/cloudfunctions.invoker`) |

Verifying ID tokens and App Check tokens without the extra checks needs no role: the public keys are open. Phase 2b confirms each row against the live project (D17), and §15.1 lists the APIs to enable.

**`UEFBAdminSettings`:** `bEnableAdmin`, `bAllowAdminInPIEClients` (false), `CredentialSource` (`Auto` follows the order above), `ServiceAccountEmail` (for keyless signing), `ProjectIdOverride`, `DatabaseUrlOverride`, `StorageBucketOverride`, `OAuthScopes`, `TokenRefreshMarginSeconds` (300), `KeyCacheFallbackSeconds` (3600), `RequestTimeoutSeconds` (30), `ClockSkewSeconds` (0). No field holds a secret.

### 9.3 Access tokens

- **JWT bearer exchange:** a JWT with `iss` (service-account email), `scope`, `aud` = `https://oauth2.googleapis.com/token`, `iat` and `exp` (at most one hour), signed RS256, posted to `https://oauth2.googleapis.com/token` with `grant_type=urn:ietf:params:oauth:grant-type:jwt-bearer`.
- **Scopes:** the union of what the Node and Python Admin SDKs request: `cloud-platform`, `datastore`, `devstorage.read_write`, `firebase`, `firebase.database`, `firebase.messaging`, `identitytoolkit`, `userinfo.email` (all under `https://www.googleapis.com/auth/`). The Realtime Database needs `firebase.database` and `userinfo.email`; `cloud-platform` covers the other APIs.
- **Caching:** the token is cached and refreshed `TokenRefreshMarginSeconds` before expiry, timed on the monotonic clock (§11.12); concurrent refreshes share one exchange; failed exchanges back off (§11.10).
- **Clock errors:** an `invalid_grant` reply about `iat` or `exp` re-signs once with the offset from the reply's `Date` header (§11.12), then fails with the reason, so a server with a wrong clock says so instead of failing every call.
- **Self-signed JWTs** (Google's AIP-4111) would skip the exchange, but not every Firebase endpoint documents them and the Admin SDKs do not use them, so one OAuth2 exchange serves every API.
- **Status:** reports `FirebaseAdmin` to `Extended.Status`: credential source, project, token expiry time; never the token or the account's key id.

### 9.4 Crypto (OpenSSL EVP)

All signing and verification uses `EVP_PKEY`, `EVP_DigestSign*` and `EVP_DigestVerify*`, which work on the engine's OpenSSL 1.1.1t and on 3.x.

- **`FEFBJwt`:** base64url, compact JWS, RS256 sign and verify; PEM PKCS#8 private keys; X.509 certificates. Algorithms are checked exactly: `none` and HS256 are refused (except emulator ID tokens, below).
- **`FEFBCustomTokenMinter`:** `aud` = `https://identitytoolkit.googleapis.com/google.identity.identitytoolkit.v1.IdentityToolkit`, `iss` and `sub` = the service-account email, `uid` of 1 to 128 characters, optional `claims` (at most 1,000 bytes of JSON) without the reserved names (`acr`, `amr`, `at_hash`, `aud`, `auth_time`, `azp`, `cnf`, `c_hash`, `exp`, `iat`, `iss`, `jti`, `nbf`, `nonce`, `sub`, `firebase`, `user_id`), `exp` at most one hour. Signed locally, or through `signJwt` when keyless. No `tenant_id`: tenants are not in version 1 (§2.4).
- **`FEFBIdTokenVerifier`:** keys from `https://www.googleapis.com/robot/v1/metadata/x509/securetoken@system.gserviceaccount.com`, cached for the reply's `Cache-Control: max-age` (`KeyCacheFallbackSeconds` when it has none). Checks RS256, a known `kid`, `exp` in the future, `iat` and `auth_time` in the past, `aud` = project id, `iss` = `https://securetoken.google.com/<project id>`, and `sub` of 1 to 128 characters, with `ClockSkewSeconds` of slack (0 by default, as in the Node SDK; Go allows 300). An unknown `kid` refetches the keys once, at most once a minute. With `bCheckRevoked` it looks the user up (`accounts:lookup`): a disabled user fails with `UserDisabled`, and the token is revoked when its `auth_time` is before the user's `validSince` (both in seconds). Result: `FEFBVerifiedIdToken` (uid, email, email verified, sign-in provider, custom claims, `auth_time`).
- **Emulator ID tokens:** the Auth emulator issues unsigned tokens (`alg: none`). The verifier accepts them only while the Auth emulator is configured, and never in builds without development features, as the Admin SDKs do.
- **`FEFBAppCheckVerifier`:** keys from `https://firebaseappcheck.googleapis.com/v1/jwks`, cached for at most six hours. Checks RS256, `typ` JWT, a known `kid`, `exp` in the future, `iss` = `https://firebaseappcheck.googleapis.com/<project number>`, an `aud` array containing `projects/<project number>` or `projects/<project id>`, and a non-empty `sub` (the app id, returned). `bConsume` adds replay protection through `v1beta/projects/{p}:verifyAppCheckToken` (beta; answers `alreadyConsumed`; needs the Token Verifier role).
- **`FEFBAppCheckTokenMinter`:** as `appCheck().createToken()` in the Node Admin SDK: a custom token with `iss` and `sub` = the service-account email, `aud` = `https://firebaseappcheck.googleapis.com/google.firebase.appcheck.v1.TokenExchangeService`, `app_id`, `exp` five minutes after `iat`, and an optional `ttl` from 30 minutes to 7 days; then `apps/{app}:exchangeCustomToken`, which returns the App Check token and its ttl. The game's own back end hands that token to the client's Custom provider (§8.8). Phase 2b checks the claims against the Node SDK's source.
- **`FEFBSignedUrl`:** Cloud Storage V4 signed URLs: a canonical request with `UNSIGNED-PAYLOAD`, a `GOOG4-RSA-SHA256` string to sign, an RSA-SHA256 signature in hex, at most seven days, signed through `signBlob` when keyless.
- **`FEFBGoogleIdTokenSource`** for calling IAM-protected HTTPS functions, by the first route that applies: with a private key, a JWT with a `target_audience` claim exchanged at the OAuth2 token endpoint, which answers an `id_token`; keyless, IAM Credentials `generateIdToken`; on Google Cloud, the metadata server's `identity?audience=…&format=full`. Tokens last an hour and are cached per audience.

### 9.5 Services

All share `FEFBRestClient` with the service-account authorizer.

| Class | API | Operations |
|:--|:--|:--|
| `FEFBAdminAuth` | Identity Toolkit v1 | `accounts:lookup` (by uid, email or phone), create (`POST …/accounts`), `accounts:update` (profile, `disableUser`, custom claims as a JSON string up to 1,000 bytes, `validSince` to revoke refresh tokens), `accounts:delete`, `accounts:batchDelete` (up to 1,000 uids, per-user errors), `accounts:batchGet` (list, up to 1,000 a page), `accounts:sendOobCode` with `returnOobLink` (password reset and verification links); verify ID tokens; mint custom tokens |
| `FEFBAdminFirestore` | Firestore v1 | Get, `PATCH` with `updateMask` and preconditions, `commit` with field transforms (server time, increment, maximum, minimum, array union and remove), `batchGet`, `batchWrite` (not atomic: one status per write, §11.11), `runQuery`, `runAggregationQuery` (count, sum, avg), transactions (§11.7) with `rollback` on failure, list documents; named databases. No listeners: Firestore offers none over REST. |
| `FEFBAdminDatabase` | Realtime Database REST | Get, `PUT`, `PATCH`, `POST`, `DELETE`; shallow reads; queries; ETag conditional writes; server values; `auth_variable_override`, so a server can act with one user's rules instead of full access. Streaming listeners once Foundation 1.4 streams (§10.6). |
| `FEFBAdminStorage` | Cloud Storage JSON API | Upload (media, multipart, resumable with chunks in multiples of 256 KiB), download, get and update metadata, list, delete, V4 signed URLs. `GetDownloadUrl` reads the `firebaseStorageDownloadTokens` metadata; objects uploaded through this API have none until one is set. |
| `FEFBAdminMessaging` | FCM HTTP v1 | `messages:send` to an installation id or token, a topic or a condition, with Android, APNs and web overrides and `validate_only`. FCM has no multicast call: many targets mean one request each, with bounded concurrency. Sends are never repeated by the plugin (§11.3). Topic subscriptions under `registrations/{registration}/topicSubscriptions`, where the registration is an installation id or a token: subscribe with `POST …?topicName=<topic>` and body `{}` (`ALREADY_EXISTS` counts as done), unsubscribe with `DELETE …/topicSubscriptions/<topic>`, list with up to 2,000 a page. Limits: 600,000 messages a minute per project; about 3,000 subscription changes a second. |
| `FEFBAdminRemoteConfig` | Remote Config v1 | Get the template (gzip accepted, for the ETag), validate (`validate_only=true`), publish (`If-Match`), `listVersions`, `rollback`. Server templates (`namespaces/firebase-server/serverRemoteConfig`, in Preview and not in the public reference) with a local evaluator for the documented conditions: and, or, true, false, custom signals, and percent, where the hash is SHA-256 of `"<seed>.<randomization id>"`, or of the randomization id alone when the seed is empty, taken modulo 100,000,000 and compared in micro-percent. |
| `FEFBAdminAppCheck` | App Check | Verify, consume, mint (§9.4) |
| `FEFBAdminAnalytics` | GA4 Measurement Protocol | Server-side events, for example purchases a server has verified, with the player's `client_id` |

### 9.6 Shape

- The services are C++ classes owned by `FEFBAdminClient` (one per credential), usable from editor tools and commandlets, which have no game instance outside PIE. This is the relationship `FEFHttpOperation` has with `UEFHttpSubsystem`.
- Game-instance subsystems (`UEFBAdminAuthSubsystem`, `UEFBAdminFirestoreSubsystem`, …) wrap them for dedicated servers, as `UESteamWebSubsystem` does for the Steam Web API. Their Blueprint nodes live in `ExtendedFirebaseAdminBlueprints` (§4.1).
- Admin follows the same call contract as the client (§4.7, §11): game-thread calls, one callback each, `FEFBError` results with Source `FirebaseAdmin`.

---

## 10. Foundation contracts

### 10.1 Platform provider — `UEFBPlatformProvider` (provider name `Firebase`)

`UEFBPlatformProvider` derives from the foundation's `UEFPlatformProviderSubsystem`, a game-instance subsystem, so it registers in `Initialize` (calling `Super` first) and unregisters in `Deinitialize` (calling `Super` last).

| Feature | Storage | Notes |
|:--|:--|:--|
| `CloudStorage` | Cloud Storage `{CloudFilesRoot}/{uid}/{FileName}` | Write, read (`NotFound` when missing), delete (succeeds when missing), list (`Name`, `SizeBytes`, `ModifiedUtc`; one metadata request per file on both back ends). Writes to one file run one at a time (§8.5). Needs the Blaze plan. |
| `Stats` | Firestore `{StatsCollection}/{uid}`, one int64 field per stat | `Increment` uses the increment transform, which is never repeated after a send (§11.3). `Set` writes the value. Stats never written read as 0. |
| `Leaderboards` | Firestore `{LeaderboardsCollection}/{board}/entries/{uid}`: `score`, `displayName`, `updatedAt`, `uid` | Below |
| `Achievements` | Firestore `{AchievementsCollection}/{uid}/items/{id}`: `progress`, `unlocked`, `unlockedAt` | Progress only rises and an unlock is permanent: the provider reads the item and writes only a change, with a precondition on its update time (natively, a transaction). `QueryAchievements` returns the stored items. |
| `Presence` | Realtime Database `{PresenceRoot}/{uid}`: `status`, `properties`, `online`, `updatedAt` | Native: a disconnect write, re-armed on reconnect (§8.4). REST: a heartbeat every `PresenceHeartbeatSeconds` (60 s), and readers treat an entry older than twice that, by the server clock, as offline (§11.12). Sign-out and shutdown write `online = false`, best effort. Reading other players' presence is the Database subsystem's job; the foundation only sets it. |

**Leaderboards:**

- **Board settings** (`LeaderboardBoards` in `UEFBSettings`, D22): `SortOrder` (`Descending` by default) and `UpdateRule` (`KeepBest` by default, or `Latest`).
- **`SubmitScore`** writes `score`, `displayName` (the signed-in user's, cut to 64 characters), `updatedAt` (server time) and `uid`. `KeepBest` reads the entry and writes only a better score, with a precondition on the entry's update time (`exists = false` for a new one); a failed precondition reads again, at most five times. So `updatedAt` changes only when the score does, and a score that is not better costs one read and no write.
- **Ranks** are positions, 1 for the best, with ties broken by the earlier `updatedAt` (D22). Composite indexes on the `entries` collection (`score` in each sort order, then `updatedAt`, in both directions) serve every board and ship in `firestore.indexes.json` (§14); the Firestore emulator does not require indexes, so the live suite confirms the list (§16.3).
- **`Top`:** order by score, then `updatedAt`, limit `Count`.
- **`AroundUser`:** read the user's entry (no entry: an empty result); count the entries ahead of it with one count aggregation (a better score, or the same score and an earlier `updatedAt`, as an OR filter), so the rank is that count plus 1; then fetch the window: `Count` entries including the user, (`Count` − 1) / 2 above, more below when the user is near the top and more above near the bottom. The count is billed by the index entries it reads, one read per 1,000 (§15.3).
- **`Friends`:** needs `SetFriendsProvider` (§4.7), which returns friends' uids. Their entries are fetched by id, 30 to a query, at most 300 friends; ranks are positions among the friends and the user. Without a friends provider, `NotAvailable`.

**Contract with the platform subsystem:**

- **`GetLocalUser`:** Provider `Firebase`, `UserId` the uid, `DisplayName` the user's display name, `bSignedIn`. The base implementation reports the operating-system user, so the provider overrides it.
- **`SupportsFeature(Feature)`:** the feature is on in `UEFBSettings` and the back end can serve it. While it is true, the Local provider does not take the feature over, so writes wait for Firebase.
- **`IsFeatureAvailable(Feature)`:** additionally the app is Ready, the configuration (bucket, URLs) is present and a user is signed in. It must be cheap: it reads cached state only.
- **Every feature is opt-in** in `UEFBSettings`; Cloud Storage needs a paid plan.
- **Provider order:** the foundation's default `ProviderOrder` is Steam, EOS, PlayFab, Local, and registered providers that are not listed come after it, so Firebase comes after Local. A project lists Firebase in `ProviderOrder` before Local, or names it per feature in `FeatureProviders` (for example Firebase for Leaderboards while Steam serves Achievements). In the editor, `bLocalFallbackInEditor` (on by default) lets Local serve while Firebase is not signed in. Foundation 1.4 puts Firebase in the default order before Local (§10.6).
- **What waits for sign-in:** the platform subsystem holds achievement, stat and leaderboard writes while no provider can take them (`bQueueWritesWhileUnavailable`, at most `MaxQueuedWrites` (256), retried every 5 s). Cloud storage, presence and reads fail at once with `NotAvailable`, and `UESaveSubsystem`'s cloud upload does not retry, so the game signs in before cloud saves, or Save learns to retry (D12, outside this plugin).
- **Queued writes and users:** the queue does not record which user made a write, so a write made before a sign-out can be sent for the next user (D18). Foundation 1.4 tags queued writes with their user and adds a call to discard them (§10.6); until then the README tells games to sign out only after the queue has drained.
- **Trust:** scores, stats and achievements written by clients are only as safe as the Security Rules (§14). Decision D11 picks the write path: `Direct` (rules-limited) or `Callable` (a Cloud Function validates and writes).
- **Field names** are the fixed camelCase names above, which the rules and reference functions read (§4.7).
- **Timeouts:** every call has `PlatformCallTimeoutSeconds` (30 s by default); calls still pending in `Deinitialize` answer `Cancelled`.
- **Results:** `NotFound` and `NotSignedIn` use `EFPlatformResultCodes` (§6.2); `NotSupported` answers for what the back end cannot do.

### 10.2 Message channels

Declared natively in `ExtendedFirebaseShared` and broadcast when `bBroadcastMessages` is on. No payload carries a token, key, secret, uid, email address or installation id, because forwarded channels become analytics events (§2.3, rule 10).

| Channel | Payload | When |
|:--|:--|:--|
| `Extended.Firebase.App.Initialized` | `FEFBAppInitializedMessage` | An app finished starting (app name, environment, back end, project id) |
| `Extended.Firebase.App.InitializationFailed` | `FEFBAppFailedMessage` | An app could not start (reason code) |
| `Extended.Firebase.Service.StateChanged` | `FEFBServiceStateMessage` | A service changed state, for example Degraded while its circuit breaker is open (§11.10) |
| `Extended.Firebase.Auth.SignedIn` | `FEFBAuthStateMessage` | A user signed in (provider, anonymous flag, `Reason`: new sign-in, restored session, linked) |
| `Extended.Firebase.Auth.SignedOut` | `FEFBAuthStateMessage` | The user signed out (`Reason`: requested, session expired, user disabled or deleted, account changed, tokens revoked) |
| `Extended.Firebase.Auth.TokenRefreshed` | `FEFBTokenRefreshedMessage` | The ID token was refreshed (expiry time only) |
| `Extended.Firebase.RemoteConfig.Updated` | `FEFBRemoteConfigUpdatedMessage` | New values arrived (changed keys) |
| `Extended.Firebase.RemoteConfig.Activated` | `FEFBRemoteConfigActivatedMessage` | Fetched values were activated |
| `Extended.Firebase.AppCheck.TokenRefreshed` | `FEFBAppCheckTokenMessage` | A new App Check token (expiry time only) |
| `Extended.Firebase.Messaging.Registered` | `FEFBMessagingRegisteredMessage` | The app instance was registered for messages (no id or token) |
| `Extended.Firebase.Messaging.MessageReceived` | `FEFBMessagingReceivedMessage` | A push or data message arrived |

- The draft's optional `Extended.Firebase.Firestore.Snapshot` channel is dropped: snapshots can be large, and a listener already has its own callback.
- `MessageReceived` carries the message's data map, which the game's server wrote; the doctor warns when a Messaging channel is forwarded to analytics (§8.10).

### 10.3 Analytics sink

§8.9. The sink follows `IEFAnalyticsSink`: game-thread calls, `SendEvents` owns delivery, `Flush(bShuttingDown)` sends what it can and persists the rest at shutdown, `DiscardPending()` deletes everything held and cancels requests in flight, `IsReady()`, and `DescribeStatus()` without ids or secrets.

### 10.4 Status

- `Firebase` (client) and `FirebaseAdmin`. Each game instance registers its own reporter, as the foundation's analytics subsystem does, so a multi-PIE session lists one `Firebase` entry per client; each entry's summary names its app (`[DEFAULT]` or `PIE_N`).
- Registration returns an `int32` handle and happens on the game thread. The status table pads names to 10 characters, so `FirebaseAdmin` (13) overruns the column until Foundation 1.4 widens it (optional, §10.6).
- States follow `EEFServiceState`: `Unavailable` (compiled out or no back end), `NotConfigured`, `Starting`, `Ready`, `Degraded` (retrying, rate limited, a circuit breaker open, App Check failing), `Error`.
- Details: project id, environment, back end, emulator flag, whether a user is signed in and with which provider, listener and pending-call counts, the last error code. Never ids, tokens or keys.

### 10.5 Settings and secrets

**`UEFBSettings`** (config=Game), with defaults:

- **App:** `bAutoInitialize` (true); `Environments`, `ShippingEnvironment` (`Prod`) and `DevelopmentEnvironment` (`Dev`) (§15.2), each environment with its `FEFBAppOptions` (project id, app id, API key, database URL, storage bucket, messaging sender id, measurement id); `bUseNativeConfigOnMobile` (true: read `google-services.json` and the plist); `MaxCallsWhileStarting` (64); `LanguageCode` (empty: the current culture). The back end is a build setting (§5.3). The Firebase API key identifies the project and is not a secret; restrict it as §15.1 says.
- **Requests:** `MaxConcurrentRequests` (32), `DefaultTimeoutSeconds` (30), `MaxRetries` (3), `CircuitBreakerFailures` (5), `CircuitBreakerSeconds` (30).
- **Auth:** `bAutoLoginOnStart` (false), `bAutoRefreshIdToken` (true), `IdTokenRefreshMarginSeconds` (300), `bPersistRestSession` (true, D15), `bSeparateUserPerPIEClient` (true), `CredentialProviderTimeoutSeconds` (30), `SignOutWriteWaitSeconds` (5), `bClearFirestoreCacheOnSignOut` (false).
- **Firestore:** `bEnableOfflinePersistence` (true, native only), `CacheSizeBytes` (100 MB, the SDK's default), `DatabaseId` (`(default)`).
- **Realtime Database:** `bEnableDatabasePersistence` (false), `MaxRestListenersPerHost` (8), `StreamKeepAliveTimeoutSeconds` (90).
- **Storage:** retry limits for upload, download and other operations (the SDK's 600, 600 and 120 s); `DefaultDownloadMaxBytes` (16 MiB); `MaxRestTransferBytes` (64 MiB).
- **Functions:** `DefaultRegion` (`us-central1`), `FunctionsTimeoutSeconds` (70).
- **Remote Config:** `MinimumFetchIntervalSeconds` (43,200), `FetchTimeoutSeconds` (60), `DefaultValuesAsset`.
- **App Check:** `bEnableAppCheck` (false), `bAutoRefreshAppCheckToken` (true), `bUseDebugProviderInDevelopment` (true). No debug token field (§8.8).
- **Analytics:** `bSendAnalyticsEvents` (false), `Ga4MeasurementId`, `Ga4ProxyUrl`, `bGa4UseEuEndpoint` (false), `bGa4ValidateInDevelopment` (false), `AnalyticsMaxHeldEvents` (1,000). No API secret field (§8.9).
- **Platform layer:** `bEnablePlatformProvider` and one switch per feature, all off by default; `CloudFilesRoot`, `PresenceRoot`, `StatsCollection`, `LeaderboardsCollection`, `AchievementsCollection`, `LeaderboardBoards`, `LeaderboardWritePath` (D11), `PresenceHeartbeatSeconds` (60), `PlatformCallTimeoutSeconds` (30).
- **Emulators** (only in builds with development features): `bUseEmulators`, `EmulatorHost` (`127.0.0.1`), one port per service (§7).
- **Messages:** `bBroadcastMessages` (true). Logging uses the log categories' verbosity (§6.4).

**Development features.** `EFB_ALLOW_DEV_FEATURES` is 1 in Debug, DebugGame and Development builds and 0 in Test and Shipping (D14). Only with it: the emulators, the App Check debug provider and debug tokens, `-FirebaseBackend=`, `-FirebaseEnvironment=`, sending GA4 events straight to Google with the secret, the GA4 debug endpoint, Remote Config fetch intervals under 12 hours, and `Extended.Firebase.Trace`. Without it those settings and arguments are ignored, and the code paths are compiled out.

**Secrets:**

- No settings field holds a secret: the service-account key, the GA4 API secret and App Check debug tokens come from the environment, the command line or the credential store, in builds with development features, and on servers (§9.2).
- `EFSecret` only makes the editor warn when a marked value is saved to a `Default*.ini`, and a value cleared at load would still sit in the staged ini, which is why there are no secret fields.
- The cook check (§13) stops a Shipping package that carries a key or secret anyway.

### 10.6 Foundation 1.4 (Decision D5)

The client back end needs the required items from Phase 3 on (§17); the optional ones improve the plugin but it works without them.

| Addition | Why | Needed |
|:--|:--|:--|
| Streaming responses for `FEFHttpOperation` (Server-Sent Events) | Realtime Database listeners over REST, the shipped desktop path (§4.3). The engine's HTTP module streams bodies through `FHttpRequestStreamDelegateV2`, off the game thread. | Required |
| Progress callbacks for uploads and downloads | Storage progress and transfer handles over REST (§8.5) | Required |
| A response size limit enforced while receiving | `GetBytes` caps and protection from oversized replies (§7.4) | Required |
| A per-request list of accepted statuses | The resumable upload protocol's 308 replies, without failure logs (§7.4) | Required |
| Log-safe URLs: a request marks path segments and query parameters as private | Keeps tokens and ids out of the operation's own logs (§14, item 7) | Required |
| Firebase in the default `ProviderOrder`, before Local | Projects work without editing the platform settings (§10.1) | Required |
| Queued platform writes tagged with their user, and a discard call | Writes cannot reach the wrong account after a user switch (§10.1, D18) | Required |
| `FEFCredentialStore` scoped for game runtime secrets, one folder per game | The saved REST session (§8.2, D15) | Required |
| The analytics session's start time in UTC | `session_id` for GA4 (§8.9) | Optional |
| A public analytics outbox (batching, retry with backoff, cap, persistence) shared by the Http, PlayFab and Firebase sinks | Today the Http sink's logic is private and the PlayFab sink has its own copy; a third copy would follow | Optional |
| A general file-access policy, generalising `EFJson::SetFileAccessPolicy` | Storage file transfers follow the same policy as the JSON file nodes | Optional |
| `Retry-After` as an HTTP date | Some Google APIs send dates; today they count as 0 | Optional |
| A wider name column in the status table | `FirebaseAdmin` fits (§10.4) | Optional |

---

## 11. Runtime contracts and failure handling

What every service promises its callers, and what happens when the network, the server, the clock or the caller misbehaves. The offline suite tests each rule with the fake back ends and `FEFScopedHttpMock` (§16).

### 11.1 Threads and callbacks

- **Calls:** every public call is made on the game thread. A call from another thread fails with `InvalidArgument` without touching the subsystem; development builds also `ensure`.
- **Callbacks** run exactly once, on the game thread, and never inside the call that started them. A failure found at once (a failed input check, `NotConfigured`, an open circuit breaker) is delivered on the next tick.
- **Re-entrancy:** a callback may start new calls, remove listeners or sign out. Subsystems hold no lock and iterate no container while they call back.
- **Order:** writes from one game instance to the same document or Realtime Database path are sent in the order they were made: the REST back end sends a write only after the previous write to that path has answered, so a later write never lands first. The native SDKs keep order themselves. Reads and writes to different paths run in parallel, up to `MaxConcurrentRequests` (32).
- **Lifetimes:** C++ callers capture `TWeakObjectPtr`s, not raw `UObject` pointers. Blueprint nodes keep themselves alive until they finish (§12). A listener bound to a `UObject` ends quietly when that object is destroyed.
- **Deinitialize** answers every pending call with `Cancelled`, on the game thread, before the subsystem is freed. Calls started from those callbacks answer `Cancelled` too.

### 11.2 Results, codes and exceptions

- Every failure is an `FEFBError` (§6.2) with a code from `EFBResultCodes`, a message without private data and, for writes, a `WriteOutcome` (§11.8).
- **Native errors:** each product's `Future` error and message map through the table in §6.2. An unknown native code becomes `Internal`, with the number in `NativeCode`.
- **Malformed replies:** a reply the client cannot parse fails with `Internal`, or with a retryable `Unavailable` when it looks like a proxy or captive-portal page (§7.4). Nothing read from the network reaches a `check()`.
- **C++ exceptions:** the C++ SDK throws `std::invalid_argument` and `std::logic_error` when it is misused (Firestore paths, field paths, cursors, query shapes), and UE modules build without exceptions by default. So Shared's checks (§6.5) run first and turn every documented misuse into `InvalidArgument`; the native back end's module enables exceptions (`bEnableExceptions`) and wraps the calls that can throw, as a last resort; and the misuse tests in Phase 4 prove the checks catch each case before the SDK sees it. No exception crosses the plugin's API.

### 11.3 Retries

A call is repeated after it was sent only when repeating it cannot change the result. Each request sets the foundation's `MaxRetries` (from `UEFBSettings`, 3 by default) and `bAllowRetryForNonIdempotentVerbs` from this table. Failures before a request was sent (DNS, refused connection) are retried for every call, since nothing reached the server; where the foundation operation would not retry the verb, the REST client does it itself. Phase 2a checks which connection failures the engine reports as `ConnectionError` before anything was sent.

| Call | Repeated after a send | How it stays safe |
|:--|:--|:--|
| Reads, queries, lists, lookups, Remote Config fetches, token refreshes, App Check and Installations exchanges | Yes | No side effects |
| Firestore set, update, delete; commits whose transforms give the same result twice (array union and remove, maximum, minimum, server time) | Yes | Writing the same values again leaves the same document |
| Firestore add | Yes | The client makes the id, as the SDKs' `AutoId` does, and writes with `exists = false`; `ALREADY_EXISTS` on a repeat counts as `Applied` |
| Firestore increment, Realtime Database `.sv` increment | No | A repeat would count twice; a lost answer reports `Unknown` |
| Realtime Database `PUT`, `PATCH`, `DELETE`; push | Yes | Push makes its key on the client and writes with `PUT` |
| Storage uploads to a fixed name, metadata updates, deletes | Yes | Same object; `NotFound` on a repeated delete counts as `Applied` |
| Sign-in with a password, custom token or identity-provider token | Yes | Only issues new tokens |
| `accounts:signUp` (anonymous or email), password or email changes, `sendOobCode` | No | A repeat makes a second account, fails on the changed credentials or sends a second email |
| Profile updates, `accounts:delete` | Yes | Same values; `USER_NOT_FOUND` on a repeated delete counts as `Applied` |
| Callable functions | Only with `bIdempotent` | The caller promises the function is safe to repeat |
| FCM sends (Admin) | No | A repeat shows the player a second notification |
| FCM topic subscribe and unsubscribe (Admin) | Yes | `ALREADY_EXISTS` and `NOT_FOUND` count as done |
| GA4 Measurement Protocol batches | Yes | At-least-once: an event may arrive twice |
| Native back end | Never by the plugin | The SDKs repeat what they can themselves |

- **Backoff** is the foundation operation's, honouring `Retry-After` up to 60 s. Quota errors (`RESOURCE_EXHAUSTED` or 429 naming a quota) are repeated at most once, then answer `QuotaExceeded`.
- **Conflicts:** `ABORTED` repeats a whole transaction (§11.7); a Realtime Database 412 restarts the ETag loop with the value it returned; a Firestore failed precondition is the caller's to handle, except inside the platform provider's own loops (§10.1).
- **After `Unknown`:** the README tells games to read the data back before repeating a write that is not safe to repeat.

### 11.4 Readiness

- **States:** `GetState()` returns `EEFServiceState`: `NotConfigured`, `Starting`, `Ready`, `Degraded`, `Error`, or `Unavailable` when compiled out.
- **Waiting:** `WhenReady(Callback)` runs the callback once the app is Ready, at once (next tick) if it already is, or with the error if start-up fails; Blueprint's **Wait For Firebase** node wraps it. With `bAutoInitialize` off, the game calls `InitializeApp()`, optionally with options, which can also be called again after a configuration error.
- **Calls while Starting** wait for start-up, at most `MaxCallsWhileStarting` (64); the next fails with `ResourceExhausted`. When start-up fails, the waiting calls answer with its error.
- **Calls on an app that is not configured** answer `NotConfigured`; calls to a service that is compiled out or that the back end cannot serve answer `NotAvailable`.
- **Sign-in in progress:** calls that would carry the user's token wait for a sign-in or token refresh in progress, within their own timeout, so a call made right after `SignIn` is not sent without credentials.
- **No user:** only calls that need a uid (the platform provider, `GetIdToken`, user paths the plugin builds) answer `NotSignedIn`. Other calls go out without a user and the Security Rules decide.
- Start-up failures broadcast `Extended.Firebase.App.InitializationFailed` and set the status to `Error` with the reason (§10.2, §10.4).

### 11.5 Auth session

- **Generations:** each sign-in, sign-out and user change starts a new session generation. Calls and refreshes record the generation they started under; a reply from an older generation answers its call with `Cancelled` and never changes the current session.
- **Tokens:** one refresh runs at a time and requests wait for it. Tokens are refreshed `IdTokenRefreshMarginSeconds` (300) before they expire, by the monotonic clock from the `expires_in` received (§11.12), not by comparing the token's `exp` with the local clock.
- **Refresh failures:** a network failure keeps the session; calls answer `Unavailable` and the refresh is tried again with backoff. `TOKEN_EXPIRED`, `INVALID_REFRESH_TOKEN`, `USER_DISABLED` or `USER_NOT_FOUND` ends the session (`SignedOut` with its reason); when a credential provider is set, it is asked for a new credential.
- **Restoring a saved session (REST):** the credential provider's account fingerprint must match the saved one; a different platform account means the saved session is signed out, not restored, so a second Steam account on the same PC never inherits the first one's data. Starting offline with a saved session counts as signed in without a token: calls that need the server answer `Unavailable` until a refresh succeeds.
- **Sign-out order:** remove listeners (they end with `Cancelled`); cancel REST calls in flight; on the native back end, wait up to `SignOutWriteWaitSeconds` (5) for pending Firestore writes; then sign out and start a new generation. The order follows firebase-cpp-sdk#1972 and #1974, which report problems when signing out while Firestore listeners or writes are active. Writes still pending after the wait stay in the SDK's queue for that user and are sent the next time that user signs in.
- **Cache across users:** the native Firestore cache belongs to the app, not the user, so cache reads after a user switch can show the previous user's documents until the server answers. `bClearFirestoreCacheOnSignOut` (off by default) terminates Firestore, clears its persistence and creates a new instance on sign-out, at the cost of a cold cache.
- **Credential provider:** asked only when there is no session or the saved refresh token is rejected, one request at a time, within `CredentialProviderTimeoutSeconds` (30); late answers are dropped; auto-login waits one tick after start-up (§8.2).
- **`RequiresRecentLogin`:** the game reauthenticates with a fresh credential and repeats the call; the plugin never repeats it by itself.
- **Deleting the account** ends the session; deleting the player's data is the game's job, through a Cloud Function (§14).

### 11.6 Listeners

- **Shape:** `void(const FEFBError& Error, const FEFBSnapshot& Snapshot)`. An error is always the last call: the listener has ended and its handle is invalid.
- **Ending:** `FEFBListenerHandle::Remove()` (no callback after it returns, even from inside the callback), the owning `UObject`'s destruction (no callback), sign-out (`Cancelled`), `Deinitialize` (`Cancelled`), or a server error (`PermissionDenied` when the rules no longer allow the read).
- **Metadata:** native Firestore snapshots whose only change is `bFromCache` or `bHasPendingWrites` are skipped unless the listener asks for them.
- **First snapshot:** natively, a cached snapshot can come first (`bFromCache`), then the server's.
- **Realtime Database over REST (Server-Sent Events, Foundation 1.4):**
  - one connection per listener, at most `MaxRestListenersPerHost` (8) per database; the next answers `ResourceExhausted`;
  - reconnects with backoff from 1 to 60 s; the stream starts with a `put` of the whole value, which the listener receives as one snapshot;
  - `auth_revoked` refreshes the token and reconnects; `cancel` ends the listener with `PermissionDenied`;
  - no event, keep-alives included, for `StreamKeepAliveTimeoutSeconds` (90) means a dead connection: reconnect.
- **Cost:** a Firestore listener that was disconnected for more than 30 minutes is billed as a new query when it reconnects (§8.3).

### 11.7 Transactions

- **One shape for both back ends (C++ only):** `RunTransaction(ReadPaths, Fn, Options, OnDone)`, where `Fn(const TMap<FString, FEFBDocument>& Reads, FEFBWriteBatch& Writes) -> FEFBError` sees the documents at `ReadPaths` and fills the batch. Returning an error aborts without another attempt and hands that error to `OnDone`.
- `Fn` may run up to five times and on any thread: it touches only its arguments, never `UObject`s, and never waits for the game thread.
- **Native:** the SDK's transaction, reading `ReadPaths` with `Transaction::Get` before calling `Fn`. Transactions fail offline (`Unavailable`) and are never queued.
- **REST:** `beginTransaction`, `batchGet` in the transaction, `Fn`, `commit`. `ABORTED` starts again with `retryTransaction` and backoff, five attempts in all; other errors `rollback`, best effort. A commit whose answer was lost reports `Unknown`. Firestore holds locks while a REST transaction runs (20 s lock deadline, 60 s idle, 270 s in all), so `Fn` must be quick.
- **Realtime Database:** `RunTransaction(Path, Fn(const FEFBValue& Current, FEFBValue& OutNew) -> bool)`. Natively the SDK's transaction; over REST the ETag loop (§8.4), five attempts.

### 11.8 Writes and offline

- **`WriteOutcome`** on every failed write:
  - `NotApplied`: the request was never sent, or the server refused it with an error reply;
  - `Unknown`: the connection failed or timed out after sending, or the reply was 499 or 504;
  - `Applied`: a repeat found the write already done (§11.3).
- **Native writes** complete when the server acknowledges them. Offline they stay pending in the SDK, visible to local reads, and are sent when the network returns, after the next launch too when Firestore persistence is on. If the call's timeout passes first, the callback gets `DeadlineExceeded` with `Unknown`, and the write is still pending: it may yet be applied. `WaitForPendingWrites` reports when everything has been acknowledged.
- **REST writes** have no offline queue: offline they fail with `Unavailable` once their retries are spent. Data the game cannot lose goes into its own save first, through the Save plugin, and is written to Firebase when it can be.
- **Two devices, one document:** last writer wins. Read-modify-write goes through transactions, preconditions or field transforms.

### 11.9 App lifecycle and shutdown

- **Backgrounding and resume** (`FCoreDelegates::ApplicationWillEnterBackgroundDelegate` and `ApplicationHasEnteredForegroundDelegate`), and long gaps between ticks (a sleeping laptop, a debugger stop): tokens are treated as stale, streams are checked and reconnected, and Remote Config fetches if its interval has passed.
- **Shutdown of a game instance:** §4.4 (listeners, REST calls, pending calls). The analytics sink persists what it holds (§8.9).
- **Module shutdown:** §4.5. Firestore is never deleted while a write is in flight (firebase-cpp-sdk#1973): after a bounded wait, the registry leaves Firestore and its app for the process to free.
- **PIE end:** native objects are kept and reused by the next PIE session (§4.5); REST state belongs to the game instance and ends with it.

### 11.10 Quotas and cost guards

- **Circuit breaker, per service and app:** `CircuitBreakerFailures` (5) failures in a row, counting network errors, 5xx and 429, open it for `CircuitBreakerSeconds` (30). While open, calls answer `Unavailable` without a request, the service reports `Degraded` and `Extended.Firebase.Service.StateChanged` is broadcast. Then one call goes through as a probe, and its success closes the breaker.
- **Concurrency:** 32 REST requests per app at a time, eight streams per database (§4.4, §11.6).
- **No polling of its own** beyond the REST presence heartbeat (60 s) and the Remote Config fetch (12 hours); both settings are checked by the doctor in Shipping (§13).
- **Costly calls** are documented where they occur: count aggregations (`AroundUser`), Firestore listeners that reconnect after 30 minutes, every Remote Config fetch, Realtime Database downloads with their overhead (§15.3).
- **Abuse limits** the game should know: 100 new accounts an hour per IP address (§8.2), the App Check providers' quotas (§8.8), Cloud Storage's one write a second per object (§8.5).

### 11.11 Partial results

- **Firestore `runQuery`** answers a JSON array that can break off: anything but a complete array fails the whole call; no partial result is delivered (§8.3).
- **Pages:** `ListAll` for Storage, and the platform provider's own multi-query reads (leaderboard windows, friends), fail as a whole when any request fails. Callers that want pages one at a time use `List` with page tokens.
- **Batches that are not atomic:** Admin's Firestore `batchWrite`, `accounts:batchDelete` and multi-target FCM sends return an `FEFBBatchResult` with one `FEFBError` per item; the call succeeds when the request itself did.
- **Atomic batches:** Firestore `commit`, `WriteBatch` and the platform provider's `UpdateStats` (one commit to the stats document) apply all or nothing.

### 11.12 Clocks

- **Durations** (token lifetimes from `expires_in`, App Check `ttl`, Admin `expires_in`, backoff, timeouts, the stream watchdog) use the monotonic clock, `FPlatformTime::Seconds()`, so changing the PC's clock does not expire or extend anything.
- **Gaps:** when either the monotonic or the UTC clock shows more than 60 s since the previous tick, tokens are treated as stale and refreshed before their next use.
- **Server time:** `FEFBServerClock` estimates the offset between the local UTC clock and the server's from HTTP `Date` headers (one-second resolution) and, natively, from the Realtime Database's `.info/serverTimeOffset`. It times presence staleness and GA4's `timestamp_micros`, and gives Admin's re-signed JWT its `iat` (§9.3). It never decides anything about security on a client.
- **Admin verification** uses the server's UTC clock with `ClockSkewSeconds` of slack; the doctor warns when the offset from Google's clock is above 60 s.

### 11.13 Dedicated servers, listen servers and PIE

- **Dedicated servers:** client subsystems are not created (§4.5); Admin's are (§9.1).
- **Listen servers and P2P hosts** run on players' machines: they get client subsystems only, never Admin. Firebase results are local to each game instance; the game replicates what other players need.
- **PIE:** several clients get their own apps and users with `bSeparateUserPerPIEClient` (§4.5); Admin follows §9.1.
- **Level travel** does not touch the subsystems, which belong to the game instance; listeners bound to actors end when travel destroys those actors.

---

## 12. Blueprint layer (`ExtendedFirebaseBlueprints`)

- **`UEFBAsyncActionBase : UEFAsyncActionBase`** returns `Firebase` from `GetResultSource()`. Nodes follow the foundation's pattern: the factory calls `InitAsyncAction`, work starts in `ExecuteAction`, results go through `FinishAction()`, cancellation through `CancelWork`. `BroadcastFailure` is pure virtual in the foundation's base, so `UEFBAsyncActionBase` implements it once for every Firebase node: its failure pin carries the `FEFResult`, as on every UEF node, and the `FEFBError` (§6.2). A failure found before `Activate` is held and delivered after it, as the foundation does.
- **Wait For Firebase** completes when the app is Ready, or fails with the start-up error (§11.4).
- **One-shot nodes** for Auth, Firestore (get, set, update, add, delete, query, aggregate, batch, field transforms), Realtime Database (get, set, update, push, remove, query), Storage (put and get bytes and files with an `OnProgress` pin, metadata, list, delete, download URL), Functions, Remote Config (fetch, activate; values through `BlueprintPure` getters), App Check, Messaging, Installations.
- **Listener nodes** (`Listen to Firestore Document`, `Listen to Firestore Query`, `Listen to Realtime Database Path`, `Listen to Auth State`, `Listen to Messages`) derive from `UCancellableAsyncAction`, like the foundation's `UEFAsyncListenForMessage`, because a listener has no single result:
  - `OnUpdated` fires for each snapshot; `OnFailure` fires once, last, when the listener ends with an error (§11.6); nothing fires after `Cancel()`.
  - Each node takes an `Owner` (default: the calling object) and ends quietly when the owner is destroyed, so a listener started by an actor does not outlive it.
  - A node that is never cancelled ends with its game instance.
- **`UEFBBlueprintLibrary`:** make and break functions for `FEFBValue`; builders for documents and queries (`QueryCollection`, `WhereEqual`, `OrderBy`, `Limit`) that return new values, because values are immutable (§6.1); `StructToFirestoreDocument` and `FirestoreDocumentToStruct` as `CustomThunk` functions, mirroring `UEFJsonLibrary::StructToJsonObject` and `JsonObjectToStruct` with the differences in §6.1.
- **Not in Blueprint:** transaction functions (§11.7). Blueprint gets field transforms and Cloud Functions for atomic work.
- **Admin nodes** live in `ExtendedFirebaseAdminBlueprints` (§4.1), for dedicated servers and editor utilities. The module exists only on Win64, Mac and Linux, so a Blueprint that uses Admin nodes cannot load on other platforms, and the doctor warns when such a Blueprint is cooked for one (§13). Where the Admin subsystem does not exist (§9.1), the nodes fail with `NotAvailable`.

---

## 13. Editor tooling (`ExtendedFirebaseEditor`)

- **Config importer** (buttons on the settings page): reads `google-services.json`, `GoogleService-Info.plist` or a desktop config JSON; checks it (project id, app id, API key, matching package or bundle id); fills the chosen environment's app options (§15.2); writes the mobile files where the build reads them (§5.7, §5.8): the `Dev` environment's as `Build/Android/google-services.json` and `Build/IOS/GoogleService-Info.plist`, and the environment of each other configuration (§15.2) as `google-services-<Configuration>.json` and `GoogleService-Info-<Configuration>.plist`. These project-owned folders are build input; the cook never packages them as content.
- **Doctor** (`Extended.Firebase.Doctor` and a panel). The runtime half is in §8.1. The editor half checks:
  - the SDK path and version, the compiled services and the back end per target, and whether the engine's Firebase plugin is on (§5.9);
  - the MSVC toolset against Decision D21 (§5.4), and a Shipping desktop target set to the native back end (§4.3);
  - project settings: a missing bucket or API key, App Check on without a provider for a shipping platform, Firebase listed after Local in `ProviderOrder` (§10.1), a Remote Config interval under 12 hours or a presence heartbeat under 30 s for Shipping, a Messaging channel forwarded to analytics (§8.10), `bAllowAdminInPIEClients` on;
  - Blueprints that use Admin nodes and are cooked for a platform without Admin (§12);
  - emulator reachability, and HTTPS certificate checks turned off (`bVerifyPeer` in the engine's network settings, cvar `n.VerifyPeer`), which would expose every REST call;
  - with Admin credentials: the scopes the token carries, the clock offset from Google's servers, and whether the APIs in §15.1 answer.
- **Cook check** on `UE::Cook::FDelegates::CookStarted` (`UObject/ICookInfo.h`; `CookByTheBookStarted` is gone in 5.8), for cooks whose `GetCookType()` is by-the-book. It checks each target platform in the cook against that platform's own config hierarchy, since platform ini files can override `Default*.ini`, and each settings object, not only the config the editor loaded, which is all `UEFDeveloperSettings::FindShippedSecrets()` reads. It looks for:
  - a service-account key (a JSON file with `"type": "service_account"` and a `private_key`, or a PEM private key) under `Content/`, `Config/`, or a directory in `DirectoriesToAlwaysStageAsNonUFS` or `DirectoriesToAlwaysStageAsUFS`;
  - a value in a staged ini file that looks like a key or secret (a private-key block, a GA4 secret pattern, a debug-token GUID);
  - a filled `EFSecret` field in any settings class (through `FindShippedSecrets()`, which sees string fields only).

  A cook does not know which configuration it is for. So the check fails the cook when the project's packaging settings name Shipping or Test, or when the cooker's command line has `-FirebaseCookCheck=Fail` (UAT passes it with `-AdditionalCookerOptions`), and only warns otherwise. Phase 8 checks that a failed check makes UAT fail. The same checks run on demand from the doctor.
- **Credential store UI:** saves and clears a developer's service-account JSON, GA4 API secret and App Check debug token in `FEFCredentialStore`, for the editor and development builds, without touching project files.
- **Emulator project:** `Resources/FirebaseProject/` holds `firebase.json` (emulator ports), the rules and index templates (§14), their tests and, by Decision D10, reference Cloud Functions. The doctor copies it into a project folder.
- **Remote Config defaults** (optional, Admin): downloads the template's default values into a `UEFBRemoteConfigDefaults` asset, so a game ships with the values live players see.

---

## 14. Security model

1. **Configuration is not secret.** API key, app id and project id identify the project. Data safety comes from Security Rules and App Check. Restrict the API key to the APIs the game uses (§15.1); a desktop build calls with no referrer or app signature, so only API restrictions apply to its key.
2. **Rules ship with the plugin.** `firestore.rules`, `database.rules.json` and `storage.rules` (`rules_version = '2'`, which listing needs) cover the platform-layer paths:
   - each user reads and writes only under their own uid;
   - cloud files have a size cap and a content-type check;
   - leaderboard entries accept only the owner's uid, a score that improves in the board's order, a `displayName` up to 64 characters and `updatedAt` equal to the request time; or no client writes at all when the write path is `Callable` (D11);
   - presence entries only for the owner, with `updatedAt` set by the server.

   `firestore.indexes.json` holds the leaderboard indexes (§10.1) and exempts the platform layer's other timestamp fields from single-field indexing (§8.3). The emulator suite runs the rules tests and the plugin's own flows against them (§16).
3. **Client data is untrusted.** Scores, stats, achievements and currency written by a client can be forged within what the rules allow. Anything competitive or valuable goes through a Cloud Function (D11). Custom claims, set only by Admin, carry roles such as moderators, and the rules read them from the token.
4. **App Check** proves the app, not the player. Desktop has no attestation provider; a Steam or EOS build passes only through the Custom provider backed by a server that verified the platform ticket. Sensitive callables use limited-use tokens and refuse consumed ones (§8.6). Enforcement waits until every shipping platform passes (§8.8).
5. **Admin credentials** live only on machines the developer runs (§9.1), on accounts with only the roles they need (§9.2). The cook check (§13) stops a package that would carry a key.
6. **Development secrets** (debug tokens, the GA4 secret for direct sending) come from the credential store, the environment or the command line, in builds with development features only (§10.5). No settings field holds a secret.
7. **Logs and status** never contain tokens, keys, passwords, uids, email addresses or installation ids, as far as the plugin controls them. Two engine paths can still leak:
   - `FEFHttpOperation` strips the query from URLs it logs but keeps the path, which holds uids, document paths and object names, and in Admin's topic calls installation ids and FCM tokens; Foundation 1.4's log-safe URLs let the plugin mark those segments private (§10.6);
   - the engine's `LogHttp` prints full URLs on failures, timeouts and retries and at Verbose, and request headers at VeryVerbose.

   So no token goes in a URL where a header works: Phase 3 tests whether the Realtime Database takes the ID token as `Authorization: Bearer`, and only if it does not is `auth=` used (§7.1). In that case the README tells shipped games to set `LogHttp` to Error, and the doctor reports a lower setting.
8. **Transport:** every call uses HTTPS with certificate checks. The emulators use plain HTTP on the loopback address, in builds with development features only, and the doctor warns when a project turns certificate checks off (§13).
9. **Data from the network is untrusted input** to the game: downloads have size caps (`DefaultDownloadMaxBytes`), Remote Config getters fall back to the default when a value does not parse, and nothing downloaded is executed or loaded as a package.
10. **Push messages** are visible in the notification tray and to anyone holding the registration: they carry no secrets or personal data, and their data is not forwarded to analytics (§8.10).
11. **Personal data and erasure:**
    - the analytics user id is sent only with consent (§8.9), and `ResetAnalyticsData` clears the app instance's analytics data on mobile;
    - `DeleteUserAndData` deletes the platform-layer data (cloud files, stats, achievements, leaderboard entries, presence) while the user can still write it, then the Installations id, then the Auth user (which can answer `RequiresRecentLogin`, §11.5); it reports every part it could not delete (`FEFBBatchResult`);
    - Admin, or a reference Cloud Function (D10), does the same for a uid, for requests that arrive by email;
    - GA4 user deletion is not in version 1 (§2.4): the game's privacy policy states the GA4 retention period instead.
12. **Store and privacy declarations** follow what the game turns on (§15.4).

---

## 15. Project setup and operations

What a game team does outside Unreal to use the plugin, and what running it costs. The plugin README carries this section as a checklist (§17, Phase 10).

### 15.1 Setting up a Firebase project

1. **Projects:** one Firebase project per environment (§15.2, D13). The Blaze plan is needed for Cloud Storage (since 3 February 2026), for deploying Cloud Functions and for the Identity Platform upgrade.
2. **Apps:**
   - Android: package name, and the SHA-256 signing fingerprints (Play App Signing's included) for Play Integrity and Google sign-in;
   - iOS: bundle id, team id, and an APNs authentication key uploaded for Messaging;
   - a **Web app** for desktop builds: its app id serves the REST Remote Config fetch, Installations and App Check, and its GA4 web stream receives desktop analytics (D25).
3. **Products, with permanent choices noted:** the Firestore database and its location (cannot be changed later, and sets the price and latency); the Realtime Database instance and its location; the Storage bucket and its location; the Auth sign-in providers the game uses; App Check providers per app; the GA4 property link, and a Measurement Protocol API secret for the web stream.
4. **APIs** (Firebase enables most of them): Identity Toolkit, Token Service, Cloud Firestore, Cloud Storage for Firebase, Firebase Installations, Firebase Remote Config, Firebase Remote Config Realtime, Firebase App Check, Firebase Cloud Messaging; for deploying second-generation functions, Cloud Functions, Cloud Run Admin, Cloud Build and Artifact Registry; for keyless Admin signing, IAM Service Account Credentials.
5. **API key:** restrict the key the desktop build uses to the APIs it calls: Identity Toolkit, Token Service, Cloud Firestore, Firebase Installations, Firebase Remote Config and Firebase App Check (§14, item 1). The Android and iOS keys keep their app restrictions. A wrong restriction breaks sign-in, so the live suite (§16) runs after any change.
6. **Rules and indexes:** copy `Resources/FirebaseProject/` into the game's repository (the doctor does it, §13), adapt the rules, test them on the emulators, then `firebase deploy --only firestore,database,storage`.
7. **Functions** (D10): `firebase deploy --only functions`; platform keys such as Steam's publisher key go into Secret Manager (`firebase functions:secrets:set`), never into the repository.
8. **Unreal:** import each environment's config files with the importer (§13); turn on the services and platform features in Project Settings.
9. **Servers:** one service account per environment with only the roles it needs (§9.2); its key in the host's secret store, or none on Google Cloud.
10. **Budgets:** budget alerts on each project (§15.3).

### 15.2 Environments

- **Two Firebase projects,** `Dev` and `Prod` (D13), with the same rules, indexes and functions deployed to both. Each has its own app options in `UEFBSettings::Environments`, its own mobile config files (named by configuration, §13), its own service accounts and its own Remote Config template.
- **Which build uses which:** `UEFBBuildSettings` maps each target configuration to the environment whose mobile files are packaged (Shipping and Test: `Prod`; the rest: `Dev`). At run time, builds without development features use `ShippingEnvironment` (`Prod`); development builds use `DevelopmentEnvironment` (`Dev`), or `-FirebaseEnvironment=<Name>`.
- **No mixing:** saved state is keyed by project id and app name (§4.5), so switching environments never mixes sessions, caches or analytics ids.
- **Emulators** run under a `demo-` project id (for example `demo-efb-tests`), which the Firebase emulators never connect to real resources, so tests cannot touch a real project by mistake.

### 15.3 Costs

Prices from Google's pricing pages, checked 2026-12-10, for a regional US location; they change, and the README links the pages instead of repeating figures.

| Service | No-cost usage | Blaze | What drives it in this plugin |
|:--|:--|:--|:--|
| Cloud Firestore | 50,000 reads, 20,000 writes and 20,000 deletes a day; 1 GiB stored | $0.03 per 100,000 reads, $0.09 per 100,000 writes, $0.01 per 100,000 deletes (us-central1) | Platform reads; leaderboard counts (one read per 1,000 index entries); listeners that reconnect after 30 minutes |
| Realtime Database | Spark: 1 GB stored, 10 GB downloaded a month, 100 connections | $5 per GB-month stored, $1 per GB downloaded, protocol and TLS overhead included | Presence, listeners |
| Cloud Storage | Blaze only since 3 February 2026; the no-cost amount depends on the bucket's region and name | Per GB stored, downloaded and per operation | Cloud saves |
| Cloud Functions | Needs Blaze; a monthly no-cost amount (Google's pages disagree on the figures) | Invocations, compute time, network | Callable write paths (D11), custom-token minting, the GA4 proxy |
| Authentication | Free for the sign-in methods in version 1 | Identity Platform (D23): 50,000 monthly active users free, then from $0.0055 per user, falling with volume; Spark projects limited to 3,000 daily active users | Anonymous accounts, account clean-up |
| Remote Config | 100,000 fetches a day per project (from 1 September 2026) | $0.06 per 10,000 fetches above that; Spark throttled after a grace period | The fetch interval (12 hours), fetches after realtime notices |
| App Check | Free | Free; provider quotas apply (Play Integrity 10,000 a day by default) | Token lifetime |
| Messaging, Analytics, Crashlytics, Installations | Free | Free | — |

- **Scale, for example:** 50,000 daily players each fetching Remote Config twice a day use the whole free 100,000 fetches; 100,000 players cost about $0.60 a day more. 50,000 sessions a day that each read 25 documents (stats, achievements, a top-10 board and an around-me window) make 1.25 million reads, about $0.36 a day above the free reads.
- **Budgets only alert.** Firebase's spend caps (Preview) cover only Functions, App Hosting, AI Logic and Extensions. Turning billing off automatically from a budget alert, as Google's samples show, can delete resources, so the README recommends alerts at 50, 90 and 100% on each project and a person who answers them.
- **Development costs** stay near zero with the emulators; the live suite's budget is Decision D17.

### 15.4 Store and privacy declarations

- **Google Play's Data safety form and Apple's App Privacy answers** follow the services the game turns on: Analytics (app activity, device or other ids), Crashlytics (crash logs, diagnostics, ids), Authentication (user ids; email addresses when email sign-in is used), Messaging (device ids), Installations (ids). Firebase publishes what each SDK collects for both forms; Phase 10's README section links it.
- **Apple privacy manifests:** the Firebase frameworks bring their own; the game's manifest covers its own use (§5.8). No tracking: the builds carry no AdSupport framework or advertising id (§5.7, §5.8), so no App Tracking Transparency prompt is needed.
- **Desktop and Steam** have no form, but the game's privacy policy names Firebase, GA4 (and its retention period), Crashlytics keys in crash reports, and how to request deletion (§14, item 11).
- **Consent:** where consent is required, analytics starts off and the GA4 consent fields say `DENIED` until the player agrees (§8.9). The Firebase Data Processing and Security Terms are accepted in the console.
- **Children:** games directed at children need settings this plan does not cover (advertising personalisation off, Families policy); out of scope for version 1.

### 15.5 Running it

- **Changes to rules:** tested on the emulators, deployed to `Dev`, then `Prod`; the rules live in the game's repository.
- **Keys:** service-account keys are rotated, or avoided with keyless signing on Google Cloud; a leaked key is disabled in the console at once. The Firebase API key cannot be rotated quietly, because clients carry it, so it is restricted instead.
- **Switches:** a Remote Config flag per Firebase-backed feature lets a team turn one off without a patch (the README shows the pattern); `disableUser` stops one account.
- **Watching:** the Firebase console's usage pages, budget alerts, and Crashlytics' velocity alerts on mobile.
- **Bug reports** include the doctor's output and the status line, which carry no secrets or ids (§13, §10.4).
- **SDK updates** follow §5.12.

---

## 16. Testing and verification

Four tiers, from always-on to manual:

| Tier | Runs | Needs | Covers |
|:--|:--|:--|:--|
| Offline | Every change | Nothing | Everything above the transport, with fakes and `FEFScopedHttpMock` |
| Emulator | Opt-in, `-FirebaseRunEmulatorTests` | Firebase CLI, Java | Real protocol round trips and the shipped rules |
| Live | Opt-in, `-FirebaseRunLiveTests` | A test project on Blaze and its credentials (D17) | What the emulators lack |
| Platform | Manual, Phase 9 | Devices, a Mac (D3) | Mobile start-up, push, crashes, attestation |

### 16.1 Offline suite (`Automation RunTests UnrealExtendedFirebase`)

Use `-NullRHI -unattended -nop4` with the offline groups below. The table describes intended coverage. The no-SDK build exercises the REST fallback and input checks. Verifying native operations requires the native SDK. A broad `UnrealExtendedFirebase` filter also selects gated emulator and live cases, which can return success after printing a skip notice. Exclude them from offline totals.

| Suite | Covers |
|:--|:--|
| `UnrealExtendedFirebase.Shared.*` | `FEFBValue` equality, copies and immutability; every codec in §6.1 (each type, missing fields, nulls, int64 as strings and in the wrapped form, NaN and infinities, timestamps at each precision, base64 variants, enums by authored name, tags, `FDateTime`, nested structs and arrays, unknown enum names); every input check in §6.5 at and beyond its limits, field-path quoting and URL encoding; the error mapping table walked in full, with retry flags |
| `UnrealExtendedFirebase.Rest.*` | Authorizers and headers per API (§7.1), the 401 refresh-and-replay rules per service, emulator URLs, error bodies per service (§6.2), request shapes per API, repeated query keys, the gzip path, `runQuery` arrays (complete, empty, broken off), 308 resumable flows, captive-portal replies |
| `UnrealExtendedFirebase.Runtime.*` | Each rule in §11 with scripted failures: callbacks once and on a later tick; re-entrant callbacks; write order per path; the retries table row by row (refused connection, timeout after send, 429 with `Retry-After`, quota errors once, 5xx); `WriteOutcome` for each failure kind; readiness queueing and its limit; sign-in races; session generations and late replies; the sign-out order; the fingerprint check; offline start; the circuit breaker opening, probing and closing; clock jumps and long gaps; listener endings (remove inside a callback, owner destroyed, sign-out, stream `cancel`, `auth_revoked`, keep-alive timeout, reconnect) |
| `UnrealExtendedFirebase.Client.*` | Every subsystem over the fake back end and over the REST back end: sign-in flows and link conflicts, the credential provider (late answer, timeout, one at a time), token refresh, transactions and the ETag loop, `NotAvailable` from abilities, status text without secrets |
| `UnrealExtendedFirebase.Privacy.*` | Runs the client and Admin flows with known fake tokens, uids, emails and installation ids under a log capture, and fails when any of them appears in a log line, a status line or a message payload |
| `UnrealExtendedFirebase.Analytics.*` | Name and parameter sanitising, reserved names, every GA4 limit, number detection, the five global attributes, `session_id` and engagement time, consent grant and deny, backoff, the held-event cap, persistence across a restart, proxy and debug endpoints |
| `UnrealExtendedFirebase.Platform.*` | Each feature, `SupportsFeature` and `IsFeatureAvailable` gating, the leaderboard window math at the top, middle and bottom of a board and for missing users, keep-best preconditions, ties, friends batching, Local takeover when a feature is off, provider order, timeouts, `Deinitialize` |
| `UnrealExtendedFirebase.Admin.*` | RSA-2048 keys generated in the test (no key files committed): JWT signing and verifying, the token exchange, its cache and shared refresh, the `invalid_grant` re-sign, the metadata-server path, keyless signing through a mocked `signJwt`; custom tokens and reserved claims; ID token checks (valid, expired, future `iat`, wrong `aud` or `iss`, `alg` none or HS256, unknown `kid` refetches once, tampered signature, `Cache-Control`, revocation, emulator tokens refused outside emulator mode); App Check checks and minting; V4 signed URLs against Google's published test vectors; the percent condition against vectors produced once with the Node Admin SDK; batch results; request and response handling for every service |
| `UnrealExtendedFirebase.Blueprints.*` | Async node cancel, timeout, failure before activation, double finish; listener nodes and their owners; struct conversion thunks |
| `UnrealExtendedFirebase.Native.*` | [Backend fallback and validation](UnrealExtendedFirebase/Source/ExtendedFirebaseTesting/Private/Tests/EFBNativeTests.cpp). Native app reuse across simulated PIE cycles requires the SDK. |
| `UnrealExtendedFirebase.Editor.*` | [Configuration import, doctor and cook checks](UnrealExtendedFirebase/Source/ExtendedFirebaseTesting/Private/Tests/EFBEditorTests.cpp) with temporary project fixtures. An actual cook has its own Phase 8 exit checks. |

### 16.2 Emulator suite (`UnrealExtendedFirebase.Emulator.*`)

**30 December 2026.** Both [Editor emulator cases](UnrealExtendedFirebase/Source/ExtendedFirebaseTesting/Private/Tests/EFBEmulatorTests.cpp) selected by the [REST and Functions command](UnrealExtendedFirebase/README.md#4-end-to-end-c-emulator-suite-rest-functions--native-sdk) passed in Win64 UE 5.6.1 with zero reported errors, warnings or skips. The run used `demo-efb-tests` on loopback with `-FirebaseRunFunctionsEmulatorTests` and `-FirebaseRequireSaveTests` as well. The native SDK case was excluded. Native listeners, real token verification, live quotas and device services remain open.

Opt in with `-FirebaseRunEmulatorTests` against `firebase emulators:start` run from `Resources/FirebaseProject/` under a `demo-` project ID (§15.2). Run once per back end.

- Admin mints a custom token → the client signs in → the client's ID token passes `FEFBIdTokenVerifier` in emulator mode.
- Firestore: client write, Admin read; Admin write reaches a client listener (native); a write the rules forbid fails with `PermissionDenied`; a transaction under contention retries and succeeds.
- Realtime Database: write, read, ETag compare-and-set, heartbeat presence and a Server-Sent Events listener (REST, once Foundation 1.4 streams); listener and `OnDisconnect` (native, if the emulator URL works as the database URL, §8.4).
- Storage: small and resumable uploads, download, list, metadata, through the platform layer; `UnrealExtendedSave` cloud sync of one slot.
- Functions: a callable round trip, including an error status.
- **Rules tests:** `Resources/FirebaseProject/tests/` checks the shipped rules with `@firebase/rules-unit-testing`, run by `firebase emulators:exec` (Node and npm).
- **What the emulators do not cover:** Remote Config, App Check, Installations, Messaging, Analytics and Crashlytics have no emulator; the Auth emulator issues unsigned tokens; and the emulators may accept requests production refuses (server values, limits, quotas). The live suite covers those.

### 16.3 Live suite (`UnrealExtendedFirebase.Live.*`)

Opt-in with `-FirebaseRunLiveTests`, against a test project on the Blaze plan with a budget alert (D17), never run by default. Credentials come from the environment, as for a server (§9.2). Each run writes under its own run id and deletes what it wrote.

- The REST protocols that are not in Google's public reference: Storage `v0` (multipart, resumable with 308s, lists, download tokens), the Remote Config fetch, Installations, App Check debug and custom exchanges.
- Behaviour that only production shows: Realtime Database 401 bodies and whether it takes `Authorization: Bearer` (§7.1), `.sv` increments over REST (§8.4), Identity Toolkit errors with email enumeration protection, the leaderboard queries against the deployed indexes (§10.1), a GA4 event through `/debug/mp/collect` and then the real endpoint.
- Admin against real IAM: the least-privilege roles in §9.2, keyless signing where a server runs on Google Cloud, Google ID tokens for a protected function, FCM `validate_only` sends and topic subscriptions.

### 16.4 Platform checks (manual, Phase 9)

Android and iOS: start-up with and without Google Play services, sign-in, a push sent from Admin (foreground, background, tapped, data-only), a test crash with symbols in Crashlytics next to UE's crash handler, an App Check token from Play Integrity or App Attest that Admin verifies, analytics collection off until consent, and the store-declaration items in §15.4.

### 16.5 Builds

The repository's lint script, its `Templates/` folder and the lint workflow no longer exist (§1). Each change is checked by building the plugin's modules and running the offline suite on both engines, in the projects chosen by Decision D6:

```text
"C:\Program Files\Epic Games\UE_5.6\Engine\Build\BatchFiles\Build.bat" <Project>Editor Win64 Development -Project="<5.6 project>.uproject" -WaitMutex
"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" <Project>Editor Win64 Development -Project="<5.8 project>.uproject" -WaitMutex
UnrealEditor-Cmd.exe <project>.uproject -ExecCmds="Automation RunTests UnrealExtendedFirebase;Quit" -unattended -nop4 -NullRHI -TestExit="Automation Test Queue Empty"
```

Matrix, per phase where it applies:

| Build | 5.6 | 5.8 |
|:--|:--:|:--:|
| Editor Development, no SDK | Every change | Every change |
| Editor Development, SDK | Every change from Phase 4 | Every change from Phase 4 |
| Game Development and Shipping, Win64, monolithic, SDK and no SDK | Each phase's exit | Each phase's exit |
| Editor Development without unity or precompiled headers (`-DisableUnity -NoPCH -NoSharedPCH`), to catch missing includes | Each phase's exit | Each phase's exit |
| Android, iOS, macOS, Linux, dedicated server | Phase 9 and 10, after D3 and D4 | Same |

Every build in the matrix uses the MSVC toolset Decision D21 names, and the plugin's modules build without warnings.

---

## 17. Roadmap

Each phase ends with its exit check, and its exit includes the plugin README's section for what the phase built, written then rather than at the end. "Here" means the development machine as it is today (§2.2).

| Phase | Content | Runs here |
|:--|:--|:--|
| Before 0 | The MSVC toolset (D21) and the test projects (D6) | Yes |
| 0 | Skeleton and Win64 SDK spike | Yes |
| 1 | Shared module | Yes |
| 2a | REST layer | Yes |
| 2b | Admin | Yes; live checks need D17 |
| Gate | Foundation 1.4 in UEF `main` (§10.6, D5) | Yes |
| 3 | Client core and REST back end | Yes |
| 4 | Native back end on desktop | Win64 yes; macOS needs a Mac |
| 5 | Analytics, crash keys, status | Yes |
| 6 | Platform provider and reference functions | Yes |
| 7 | Blueprint layer | Yes |
| 8 | Editor tooling, rules and emulator project | Yes |
| 9 | Android and iOS | No: Decision D3 |
| 10 | Documentation and release checks | Yes; server builds need Decision D4 |

### Before Phase 0

- Decisions D1, D2, D6, D7, D20 and D21: taken on 2026-12-10 (§19.1).
- The MSVC toolset from D21 installed and selected per engine with `CompilerVersion`.
- The test projects from D6, on UE 5.6 and 5.8, with UEF linked in.
- The emulators start here under a `demo-` project id (Firebase CLI 15.15.0 and Java are installed); no cloud project is needed until the live suite (D17).

### Phase 0 — Skeleton and Win64 SDK spike

- [x] **Development Editor without the SDK.** On 30 December 2026 the isolated Win64 hosts compiled with UHT and UBT on UE 5.6.1 and 5.8.4, Foundation 1.12.0, MSVC 14.50.35724 and Windows SDK 10.0.22621.0. UE 5.6 reported a nonpreferred compiler. The 5.6 host enabled Save for the emulator test. The 5.8 host added Meta, Discord and PlayFab for the [combined provider run](UnrealExtendedMeta/README.md#win64-editor-and-saved-catalog). The native SDK, Shipping link and PIE exits below remain separate.

- **Build:**
  - `UnrealExtendedFirebase.uplugin` (opt-in, beta, a platform list per module, `AndroidPermission` as an optional Android-only plugin dependency); `Config/DefaultUnrealExtendedFirebase.ini` and `FilterPlugin.ini`;
  - every module with its `Build.cs`, copyright line and `EF_REQUIRE_FOUNDATION_VERSION(1, 3, "UnrealExtendedFirebase")`, `bUseUnity = false` and `bEnableExceptions` where §5.4 says;
  - `ExtendedFirebaseLibrary.Build.cs` with `Apply`, the build-settings read, the `EFB_ALLOW_DEV_FEATURES` switch and the warnings; `SDK/README.md` and `SDK/.gitignore`; `EFBThirdPartyIncludes.h`;
  - a throwaway spike that creates the native app, signs in anonymously against the Auth emulator and listens to one Firestore document.
- **Exit:**
  1. Editor Development builds on 5.6 and 5.8 with no SDK (one warning) and with the SDK.
  2. A monolithic Win64 Shipping game with the SDK and every desktop service links without duplicate-symbol errors or warnings, also with Pixel Streaming on; the executable size per service and the toolset that links are recorded.
  3. SDK headers compile through the wrapper with warnings as errors on both engines, with exceptions on in the native module.
  4. Ten PIE start and stop cycles and a two-client multi-PIE session run the spike without crashes, leaks or stray listeners, including sign-out (firebase-cpp-sdk#1972, #1974) and shutdown (#1973) with a Firestore write in flight.
  5. Changing `UEFBBuildSettings` makes UBT rebuild.
  6. A Game target with `ProjectDefinitions.Add("EFB_ALLOW_ADMIN_IN_SHIPPING=1")` builds on a launcher engine, and one without it compiles Admin out of Shipping.
- **If 2 or 4 fails,** record why. For 4, the registry keeps Firestore and its app for the process (§4.5); if that is not enough, Native stays off on Win64 until a release fixes it. Since desktop defaults to REST, only projects that want the mobile code path in the editor lose anything.

### Phase 1 — Shared module

- [x] **Shared suite on both engines.** Values, checks, codecs and errors/JWT/clock passed on Win64 UE 5.6.1 and UE 5.8.4. Both editors ran all 33 offline Firebase tests and all 22 Foundation platform tests. No case failed or skipped. Each report included one expected warning from the mocked Admin token exchange. The [offline command](UnrealExtendedFirebase/README.md#1-offline-automation-tests-no-network--no-emulators) excludes gates requiring emulators or live credentials.

- **Build:** types, `FEFBValue`, documents and queries, `FEFBError` and `EFBResultCodes` with the mapping table, input checks (§6.5), the service core, the three settings classes, tags, message payloads, log categories, all codecs, unverified JWT decoding; the testing module's skeleton with the injected clock.
- **Exit:** `UnrealExtendedFirebase.Shared.*` passes on 5.6 and 5.8.

### Phase 2a — REST layer

- [x] **Offline REST exit.** All four REST tests and `Runtime.LifecycleAndClock` passed on both engines, including ordering, circuit breaking, emulator routing, authorization and 401 replay.

- **Build:** `FEFBRestClient`, authorizers, the retry policy (§11.3), write order per path, the circuit breaker, error mapping per service, emulator routing, and the API clients Admin uses.
- **Exit:** `UnrealExtendedFirebase.Rest.*` and the REST parts of `.Runtime.*` pass offline.

### Phase 2b — Admin

- [x] **Offline Admin suite.** All four tests passed on both engines. The mocked `invalid_grant` case logged the expected clock-skew warning and re-signed once. Live roles and production service access still require D17.
- [x] **Admin emulator checks.** The UE 5.6.1 REST test created a custom token, verified both anonymous and custom users' emulator tokens, read a client-written Firestore document and preserved both increments in a pair of competing transactions. The final value was 155.

- **Build:** Admin settings, every credential source, the token manager, all of §9.4 and §9.5, the C++ classes and their subsystems, the status reporter.
- **Confirm against the Admin SDK sources:** the App Check custom-token claims and `exchangeCustomToken` request, the Google ID token routes, gzip handling; produce the percent-condition test vectors with the Node Admin SDK.
- **Exit:** `UnrealExtendedFirebase.Admin.*` passes offline; the Admin parts of the emulator suite pass; with D17's project, the Admin parts of the live suite, including the roles table in §9.2.

### Gate — Foundation 1.4

- The required items in §10.6 land in UEF `main` as Foundation 1.4.0, built on both engines in the projects that follow UEF, with the foundation's own tests.
- The plugin raises its requirement to `EF_REQUIRE_FOUNDATION_VERSION(1, 4, "UnrealExtendedFirebase")`.

### Phase 3 — Client core and REST back end

- [x] **Offline client, lifecycle and privacy.** All three Client cases, the shared Runtime case and `Privacy.ZeroSecretLeakage` passed on both engines.
- [x] **REST emulator round trip.** The SDK-free editor signed in anonymously and with a custom token. Firestore allowed the owner write and denied the unauthorized write. The Realtime Database SSE listener observed 10 and then 15 after an ETag transaction. Cloud Storage completed a 300 KiB resumable upload and byte-for-byte download. Callable success and failure mapping passed against the shipped local project.

- **Build:**
  - `UEFBSubsystemBase`, the service core, pending calls, the listener table, back-end interfaces and selection, readiness (§11.4), sessions (§11.5);
  - the REST back ends for App, Auth (with the credential provider and the saved session), Firestore, Realtime Database (with Server-Sent Events listeners), Storage, Functions, Remote Config (with Installations) and App Check (debug and custom exchange).
- **Exit:** with no SDK, a Win64 editor build signs in (anonymous and custom token), reads and writes Firestore and the Realtime Database, listens to a Realtime Database path, moves a file through Storage and calls a function, all against the emulators; `.Client.*`, `.Runtime.*` and `.Privacy.*` pass offline; with D17's project, the live suite's REST protocol checks pass (Storage `v0`, Remote Config fetch, Installations, App Check exchanges, the Realtime Database's auth header).

### Phase 4 — Native back end on desktop

- [x] **SDK-free behavior.** Both Native tests passed on both engines through their fallback and input validation paths. The native SDK branches, listener lifetime and PIE reuse remain unverified.

- **Build:** `FEFBAppRegistry`, the future bridge, listener registrations and the native back end for every service the SDK implements on desktop: offline cache, C++ transactions, Firestore and Realtime Database listeners, `OnDisconnect`, App Check debug and custom providers. Mobile reuses this code in Phase 9; desktop is where it can be built and debugged on this machine.
- **Exit:** the Phase 3 emulator checks pass through the native back end, with the same error codes as REST; `.Native.*` passes, including every misuse case; listeners deliver on the game thread and stop cleanly at PIE end; presence survives a dropped connection; the Phase 0 PIE checks pass with every service on.

### Phase 5 — Analytics, crash keys, status

- [x] **Offline analytics.** The consent, outbox, privacy, GA4 sanitization and batching tests passed on both engines. The debug endpoint and live stream still need a configured project.

- **Build:** `FEFBGa4MeasurementClient`, the sink, consent handling, desktop crash keys, final status reporters, the runtime doctor.
- **Exit:** `UnrealExtendedFirebase.Analytics.*` passes; a development run against `/debug/mp/collect` returns no validation messages for the events the foundation and the plugin send; with D17's project, events appear in the web stream's realtime report.

### Phase 6 — Platform provider and reference functions

- [x] **Offline provider suite.** Eight Platform tests passed on both engines. The suite exercises the stable leaderboard cursor for tied scores, repeated stat IDs, lost replies, feature selection, cloud storage, presence and erasure.
- [x] **Provider emulator exit.** The UE 5.6.1 test saved a unique marker in `ESaveGameData.Info.Extra`, checked the cloud upload, deleted the local slot, cleared the marker, synced the slot back, then verified that loading it restored the marker. Disabling Firebase stats selected Local while cloud storage stayed on Firebase. Direct and callable leaderboard submissions were read back as 4200 and 9001 respectively.
- [x] **Offline statistics delivery, 30 December 2026.** The [reference function tests](UnrealExtendedFirebase/Resources/FirebaseProject/functions/test/stats.test.cjs) compiled and passed 4/4 with the locked packages. They check ordered updates, rejection before writing, per-user receipts after a lost reply and a Firestore transaction retry. The tests replace Firestore calls locally. Node 22.16.0 issued engine warnings because the project declares Node 20 and some locked dependencies require 24.12 or later. Confirm runtime compatibility before deployment.
- [x] **Callable statistics with emulators.** The [loopback transaction test](UnrealExtendedFirebase/Resources/FirebaseProject/tests/stats.emulator.test.mjs) passed with Auth, Functions and Firestore. Two overlapping submissions with the same operation ID applied one increment batch. Conflicting reuse returned `ALREADY_EXISTS`, a new operation applied independently, and another player could reuse that ID. A request without authentication was rejected.

- **Build:** `UEFBPlatformProvider` with all five features and both write paths for scores and stats; and, by Decision D10, the reference Cloud Functions in TypeScript: Steam ticket and EOS token to custom token, App Check token minting for the custom provider, the GA4 proxy, the callable leaderboard and stats writes, and account erasure.
- **Exit:** `UnrealExtendedFirebase.Platform.*` passes; on the emulators, `UnrealExtendedSave` writes and reads a cloud slot through Firebase after sign-in, a leaderboard runs through the `Callable` path, and the Local provider serves a feature that is switched off.

### Phase 7 — Blueprint layer

- [x] **Offline Blueprint suite.** Both async lifecycle and listener/library tests passed without world-context warnings on both engines. The [test harness](UnrealExtendedFirebase/Source/ExtendedFirebaseTesting/Public/EFBTestHarness.h) now creates a standalone world through Foundation. The per-operation Blueprint inventory remains a separate check.

- **Build:** the base node, Wait For Firebase, one-shot nodes, listener nodes with owners, the library, and `ExtendedFirebaseAdminBlueprints`.
- **Exit:** `UnrealExtendedFirebase.Blueprints.*` passes; every client and Admin operation that §12 lists is reachable from Blueprint.

### Phase 8 — Editor tooling, rules and emulator project

- [x] **Offline editor tooling.** `ConfigImporter` and `DoctorAndCookSecurityCheck` passed on both engines using temporary project fixtures. UAT packaging and each target's clean and intentionally failing cooks remain open.
- [x] **Shipped rules, 30 December 2026.** All eight [rules tests](UnrealExtendedFirebase/Resources/FirebaseProject/tests/rules.test.mjs) passed on `demo-efb-tests`. Six Firestore cases cover ownership, private stat receipts, achievement progression, both leaderboard orders, tied scores and default denial. Realtime Database and Storage verify presence and cloud-file permissions. The [combined command](UnrealExtendedFirebase/README.md#3-reference-cloud-functions-build-typescript) reported nine passes including Phase 6, zero skips and zero failures with Firebase CLI 15.10.0, Java 21.0.8 and Node 22.16.0.

- **Build:** importer, the editor doctor, the cook check, the credential store UI, `Resources/FirebaseProject/` with rules, indexes and rules tests.
- **Exit:** for each target platform, the cook check fails a cook, through the packaging setting and through `-FirebaseCookCheck=Fail`, with a planted key file, a secret in a staged platform ini file and a filled `EFSecret` field; UAT reports the failure; a Development cook only warns; a clean cook passes; the importer fills settings and writes the mobile files from sample files; the rules tests and the emulator suite pass against the shipped rules, including the denied-write cases.

### Phase 9 — Android and iOS (blocked on Decision D3)

- **Build:** the Android UPL and the iOS frameworks, plist entries and entitlements; the native back end on mobile, with Remote Config realtime updates; Messaging by installation id; the Crashlytics bridges and symbol upload; Play Integrity, App Attest and DeviceCheck providers; native analytics with the consent flags; the check against the engine's Firebase plugin.
- **Exit:** the checks in §16.4 pass on one Android device with Google Play services, one without, and one iOS device, in Development and Shipping, with UE 5.6 targeting API 36.

### Phase 10 — Documentation and release checks

- **Build:**
  - the plugin README, assembled from the phases' sections: setup (§15 as a checklist), SDK download, platform notes, the platform-layer and analytics tables, Admin on servers, emulators, mobile packaging, costs, store declarations, third-party notices;
  - the root `README.md` (suite table, diagram, settings, module reference, naming; its Foundation version still reads 1.2.0);
  - `ARCHITECTURE.md`: the `EFB` prefix, Firebase among the service plugins, the exception for the mobile SDK's automatic analytics events (D28), and the stale `Scripts/`, `Templates/` and lint-workflow references (D8).
- **Exit:**
  - no warnings in the plugin's modules on 5.6 and 5.8; the offline suites pass on both; the build matrix in §16.5 is green;
  - a smoke map in packaged Win64 builds of a test project signs in, reads, writes, listens, uploads, calls a function, fetches Remote Config and sends an analytics event: the Development package against the emulators, the Shipping package (where emulators are compiled out) against D17's project; the cook check passes on both packages;
  - a dedicated-server build, if Decision D4 provides a source-built engine.

---

## 18. Risks

| # | Risk | Mitigation |
|--:|:--|:--|
| R1 | Duplicate symbols when the native SDK links into a monolithic game (reported with Pixel Streaming's WebRTC and with other gRPC users) | Phase 0 test 2, with Pixel Streaming on; desktop defaults to REST, so only projects that choose Native on desktop are exposed |
| R2 | Google calls the SDK's desktop support beta and meant for development, and does not officially support Unreal Engine (a firebase-ios-sdk maintainer, #15321) | REST is the desktop default; Native on desktop is opt-in (D2); mobile follows Google's documented C++ path and is tested on devices (Phase 9) |
| R3 | The engine's Firebase plugin and this plugin both run on mobile | Build stops with a message (§5.9); doctor check |
| R4 | Native teardown and sign-out crash or hang, including bugs reported against 14.2.0: sign-out with Firestore active (firebase-cpp-sdk#1972, #1974), Firestore deleted with a write in flight (#1973) | The sign-out order and bounded wait (§11.5); the registry keeps apps for the process and leaves Firestore when writes are pending (§4.5); Phase 0 test 4; move to the release that carries the fixes (D1) |
| R5 | A listener callback reaches a destroyed subsystem | Lifetime guard, data copied on the SDK thread, late-callback tests |
| R6 | The REST back end relies on APIs outside Google's public REST reference: Firebase Storage `v0` and Installations (the web SDK's), and the Remote Config fetch (in the discovery document only) | Each in its own client class; the live suite checks them at every phase exit and SDK upgrade (§16.3); the native back end where they break |
| R7 | Native Firestore makes the executable much larger | Size measured in Phase 0; per-service switches (§5.3) |
| R8 | No mobile toolchains or Mac on the development machine | Phase 9 isolated and blocked on D3 |
| R9 | Server targets need a source-built engine | Admin tested in editor and Game targets; D4 |
| R10 | Crashlytics and UE's crash handling both claim mobile crashes | Phase 9 forced-crash tests; one reporter per platform if they conflict |
| R11 | Players forge scores and stats | Rules templates; `Callable` write path (D11) |
| R12 | Costs: Cloud Storage needs Blaze (since 3 February 2026), Remote Config fetches are billed above 100,000 a day (from 1 September 2026), leaderboard counts, listeners that reconnect after 30 minutes, Realtime Database overhead | Everything opt-in; the 12-hour fetch default; costs in §15.3 and the README; doctor warnings for costly settings |
| R13 | A UEF push reaches six projects on two engine versions | Opt-in plugin; every change built on 5.6 and 5.8 before pushing; Foundation 1.4 is additive |
| R14 | Measurement Protocol alone gives thinner analytics than SDK collection, and sending desktop events to a web stream is not a setup Google documents | Session and engagement parameters, device fields; documented limits; D25 decides whether desktop analytics ships |
| R15 | Google retires an API the plugin uses (as with Instance ID topics) | Endpoints in one table (§7); the doctor reports deprecation errors |
| R16 | The client back end needs Foundation 1.4, a change to a module every UEF project uses | Additive API only; the gate before Phase 3 (§17); Phases 0–2 need only 1.3 |
| R17 | No installed MSVC toolset suits both engines and the SDK's libraries | D21; Phase 0 records the toolset that links |
| R18 | The C++ SDK throws on misuse, and UE game targets build without exceptions | Shared's checks first, exceptions on in the native module, misuse tests (§11.2) |
| R19 | A saved refresh token on disk lets whoever copies it act as the player | OS-protected store scoped per game (Foundation 1.4); the account fingerprint check; `validSince` revocation through Admin (§8.2, §11.5) |
| R20 | The engine's `LogHttp` prints URLs and, at VeryVerbose, headers, so tokens and ids can reach logs | Tokens in headers, not URLs (§7.1); `LogHttp` settings for shipped games; the privacy suite (§14, §16.1) |
| R21 | App Check enforcement locks out desktop builds, devices without Google Play services, or players when a provider's quota runs out | Enforce only after every shipping platform passes; the Custom provider on desktop; quota increases requested before launch (§8.8) |
| R22 | FCM retires token-based registration | Registration by installation id from the start (§8.10, D24); Admin sends to either |
| R23 | On iOS, UE 5.8's app delegate takes the notification-center delegate from Firebase's swizzling | The plugin builds messages from UE's delegates and hands FCM the APNs token itself (§5.8); Phase 9 tests each message kind |
| R24 | Email enumeration protection hides whether an account exists, so sign-in errors are vaguer | Normalised codes (§6.2); the README shows the sign-in screens it needs |
| R25 | A queued platform write is sent for the next user after a switch | Foundation 1.4's tags and discard call; until then the README's rule (§10.1, D18) |
| R26 | A compromised dedicated server leaks its service-account key | Least-privilege roles (§9.2); keyless signing on Google Cloud; rotation (§15.5) |
| R27 | After a user switch, the native Firestore cache shows the previous user's documents until the server answers | `bClearFirestoreCacheOnSignOut` for games that need it; documented (§11.5) |
| R28 | Cleaning up abandoned anonymous accounts needs the Identity Platform upgrade, which bills monthly active users above 50,000 and caps Spark projects at 3,000 daily active users | D23; anonymous sessions are restored rather than recreated, so a player does not leave a trail of accounts (§8.2) |

---

## 19. Decisions for Kemal

Kemal took the six decisions Phase 0 needed on 2026-12-10 (§19.1). Each open decision has a recommended default (§19.2); D5 and D17 are needed before Phase 3, D3 and D4 only for Phases 9 and 10.

### 19.1 Decided

| # | Decision | Answer (2026-12-10) |
|--:|:--|:--|
| D1 | Which `firebase-cpp-sdk` release to pin | 14.2.0 (17 November 2026), the first with curl 8.23.0 and one TLS policy; move to the next release once it carries the fixes now in the unreleased notes (§5.1, §5.12) |
| D2 | The default back end on Win64 and macOS | REST, because Google supports the native desktop libraries for development only; Native on Android and iOS; a mobile game sets the editor to Native for the mobile code path in PIE (§4.3) |
| D6 | Where to build and test | Small blank test projects for UE 5.6 and 5.8, not PawnStarz or DOP: no game builds, no editor already running on the game, and the Shipping link test stays cheap (§16) |
| D7 | Names | `UnrealExtendedFirebase`, modules as in §4.1, prefix `EFB` in the style of PlayFab's `EPF`, added to `ARCHITECTURE.md`'s naming table. The core framework's `UEFBT*` behaviour-tree classes and `UEFBrightnessSetting` continue with `T` or `rightness`, so nothing collides; `EFirebase` is not used |
| D20 | The copyright line | "Kemal Erdem YILMAZ", as the other service plugins have it (the foundation's "Moon Punch Games" is not used) |
| D21 | The MSVC toolset | MSVC 14.44.35211 or later (or 14.50.35723 or later), which both engines accept and the SDK's libraries need, selected per engine with `CompilerVersion`; not yet installed on the development machine (§2.2, §5.4) |

### 19.2 Open

| # | Decision | Recommended |
|--:|:--|:--|
| D3 | Mobile: install the Android platform component, Android Studio, SDK and NDK for UE 5.6 and 5.8, and get a Mac for iOS; or leave Phase 9 for later | Leave Phase 9 for later; finish Phases 0–8 and 10 on Win64 first |
| D4 | Dedicated servers: build a source engine (and the Linux cross-compile toolchain) to check `TargetType.Server`, or test Admin only in editor and Game targets | Editor and Game targets until a project needs dedicated servers |
| D5 | Foundation 1.4: the required items in §10.6 (streaming, transfer progress, a response size limit, accepted statuses, log-safe URLs, Firebase in the default provider order, queued writes tagged with their user, the credential store's scope) and which optional ones | The required items as one Foundation 1.4.0 change before Phase 3; the session start in UTC with them; the outbox, file policy, `Retry-After` dates and status column when convenient |
| D8 | `Scripts/lint_repository.py` and `new_extended_plugin.py`, the `Templates/` folder and the lint workflow are gone: restore them, or remove their mentions from `ARCHITECTURE.md` and `README.md` | Remove the mentions in Phase 10 unless they come back |
| D9 | License: the repository's MIT, or a separate license like Steam's | MIT |
| D10 | Ship reference Cloud Functions (platform ticket to custom token, App Check tokens for the custom provider, the GA4 proxy, callable leaderboard and stats writes, account erasure) in `Resources/FirebaseProject/` | Yes, TypeScript, small and documented, built in Phase 6 |
| D11 | Default write path for leaderboards and stats | `Callable` for leaderboards, `Direct` for stats and achievements |
| D12 | Teach `UnrealExtendedSave` to retry cloud uploads when a provider becomes available | Yes, as a separate Save change |
| D13 | Environments | Two Firebase projects, `Dev` and `Prod`, plus `demo-` project ids for the emulators (§15.2) |
| D14 | Whether Test builds count as Shipping | Yes: no development features in Test, so what is tested is what ships (§10.5) |
| D15 | Keep the REST back end's session between launches by default | Yes, with the account fingerprint check, so anonymous players keep their accounts (§8.2) |
| D16 | Admin only on Win64, Mac and Linux, with its own Blueprint module | Yes (§4.1, §9.1) |
| D17 | A live test project for the live suite: who creates it, owns its credentials and pays | A separate Blaze project used only for tests, with a small monthly budget alert, created and paid for by the studio; its credentials stay outside the repository (§16.3) |
| D18 | Queued platform writes across a user switch | Foundation 1.4 tags them with their user and the provider discards the old user's on a switch (§10.1) |
| D19 | Sign-in methods in version 1 | Anonymous, email and password, custom tokens, and tokens from Google, Apple, Play Games, Game Center, GitHub and OpenID Connect; no phone numbers, multi-factor or email links (§2.4) |
| D22 | Leaderboard ranks and board settings | Positions with ties to the earlier entry; per-board sort order and update rule, keep-best and descending by default (§10.1) |
| D23 | The Identity Platform upgrade, to delete abandoned anonymous accounts | Not at launch; revisit when anonymous accounts grow, with its per-user cost in §15.3 |
| D24 | FCM registration by installation id | Yes, from the start (§8.10) |
| D25 | Desktop analytics through a GA4 web stream and a proxy function | Yes, through the proxy in D10; or no desktop analytics until Google documents a desktop path |
| D26 | Remote Config realtime updates over REST, through the web SDK's undocumented stream | Not in version 1 (§8.7) |
| D27 | Named Firebase apps for game code | Internal only, for PIE clients, in version 1 (§4.5) |
| D28 | An exception in `ARCHITECTURE.md` for the mobile SDK's automatic analytics events | Yes, with automatic screen reporting off and collection following consent (§8.9) |
