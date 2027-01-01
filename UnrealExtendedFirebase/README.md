# Unreal Extended Firebase

Modular Firebase integration for **Unreal Engine 5.6 and 5.8**, built on `UnrealExtendedFoundation` 1.8.0 or later in the 1.x series. Sign-out discards queued writes only for the outgoing Firebase account.

- **SDK-free REST client by default on desktop** (Win64, macOS, Linux) — compiles and ships without downloading the Firebase C++ SDK, keeps executable size small, and uses Foundation's HTTP pipeline with retries, write ordering, circuit breakers, and Server-Sent Events (SSE) streaming.
- **Native Firebase C++ SDK (`14.2.0`)** on mobile (Android, iOS) and opt-in on desktop for development workflows, offline Firestore persistence, and native Realtime Database `OnDisconnect`.
- **Server-side Firebase Admin** (`ExtendedFirebaseAdmin`, Win64/Mac/Linux) built directly on UE's bundled OpenSSL (`RS256` JWT signing/verification, Google OAuth2, Workload Identity/ADC, keyless IAM signing, Cloud Storage V4 Signed URLs) — compiled out of Shipping Game targets by default unless explicitly opted in.
- **Foundation integration** — `UEFBPlatformProvider` plugs Firebase into `UEFPlatformSubsystem` (Cloud Storage for `UnrealExtendedSave`, Stats, Leaderboards, Achievements, Presence), and `UEFBAnalyticsSinkSubsystem` feeds `UEFAnalyticsSubsystem` into GA4 Measurement Protocol v2 or the native mobile Analytics SDK.
- **Complete Blueprint & Editor suite** — async Blueprint actions, owner-bound listener nodes, `CustomThunk` struct-to-Firestore converters, Config Importer, Doctor diagnostics, Credential Store UI, Cook Security Check, and a ready-to-run local Emulator + Security Rules + TypeScript Cloud Functions template.

---

## Architecture & Modules

| Module | Type | Platforms | Role |
|:--|:--|:--|:--|
| `ExtendedFirebaseShared` | Runtime (`PostConfigInit`) | All | Value/document/query types, codecs, validation, error mapping, settings (`UEFBSettings`, `UEFBAdminSettings`, `UEFBBuildSettings`), tags, messages, JWT decoder |
| `ExtendedFirebaseRest` | Runtime | All | `FEFBRestClient`, authorizers, retry policy, circuit breaker, emulator URL routing, REST endpoint builders |
| `ExtendedFirebase` | Runtime | All | Client subsystems (`App`, `Auth`, `Firestore`, `Database`, `Storage`, `Functions`, `RemoteConfig`, `AppCheck`, `Messaging`, `Installations`, `Analytics`), REST & Native back ends, `UEFBPlatformProvider`, GA4 client & analytics sink |
| `ExtendedFirebaseAdmin` | Runtime | Win64, Mac, Linux | `FEFBAdminClient` + server/editor subsystems for Auth, Firestore, Database, Storage (incl. V4 signed URLs), Messaging, Remote Config, App Check, Analytics |
| `ExtendedFirebaseBlueprints` | Runtime | All | Client async Blueprint nodes (`UEFBAsyncActionBase`), owner-bound listener nodes, `UEFBBlueprintLibrary` (`FEFBValue` builders, `CustomThunk` struct codecs) |
| `ExtendedFirebaseAdminBlueprints` | Runtime | Win64, Mac, Linux | Admin async Blueprint nodes for dedicated servers and editor utilities |
| `ExtendedFirebaseEditor` | Editor | Win64, Mac, Linux | Config Importer, Editor Doctor, Credential Store panel, Cook Security Check, Emulator project template copier |
| `ExtendedFirebaseTesting` | UncookedOnly | Win64, Mac, Linux | Offline, Emulator, Native, Privacy, Blueprint, Editor, and opt-in Live automation tests |
| `ExtendedFirebaseLibrary` | ThirdParty | Win64, Mac, Linux, Android, iOS | Build-time detection of Firebase C++ SDK `14.2.0`, per-service compile toggles, engine Firebase plugin conflict check |

---

## Project Setup Checklist

Follow this checklist when provisioning a Firebase project outside Unreal:

1. **Create separate environments:** create one Firebase project per environment (`Dev` and `Prod`). Upgrade to the **Blaze** plan if you use Cloud Storage (required since 3 February 2026), Cloud Functions, or Identity Platform.
2. **Register apps:**
   - **Android:** register your package name and add SHA-256 signing fingerprints (including Google Play App Signing) for Play Integrity and Google Sign-In.
   - **iOS:** register your bundle ID and Team ID, and upload an APNs authentication key for Cloud Messaging.
   - **Web app (for desktop builds):** register a Web app; its App ID drives REST Remote Config fetch, Installations, and App Check on desktop, and its linked GA4 Web data stream receives desktop analytics.
3. **Provision products (mind permanent region choices):** create Cloud Firestore (database location is permanent), Realtime Database, Cloud Storage bucket, Auth sign-in providers, App Check providers per app, and link Google Analytics (GA4).
4. **Enable required Google Cloud APIs:** Identity Toolkit, Token Service, Cloud Firestore, Cloud Storage for Firebase, Firebase Installations, Firebase Remote Config, Firebase Remote Config Realtime, Firebase App Check, Firebase Cloud Messaging; plus Cloud Functions, Cloud Run Admin, Cloud Build, and Artifact Registry for Gen-2 Functions; and IAM Service Account Credentials for keyless Admin signing.
5. **Restrict your desktop API key:** desktop builds send no HTTP referrer or mobile signature, so restrict the Web/desktop API key strictly by **API restrictions** to Identity Toolkit, Token Service, Cloud Firestore, Firebase Installations, Firebase Remote Config, and Firebase App Check. Keep app restrictions on Android and iOS keys.
6. **Deploy Security Rules and Indexes:** copy [`Resources/FirebaseProject/`](Resources/FirebaseProject/) into your game repository (also available via the Editor Doctor panel), adapt the rules to your game schema, verify them on local emulators, and run:
   ```bash
   firebase deploy --only firestore,database,storage
   ```
7. **Deploy reference Cloud Functions (optional but recommended for competitive/trusted writes):** store third-party secrets (e.g., Steam publisher Web API key, GA4 API secret) in Secret Manager with `firebase functions:secrets:set`, never in source control, then run:
   ```bash
   firebase deploy --only functions
   ```
8. **Import config into Unreal:** open **Extended Framework → Firebase → Firebase Doctor** (or **Project Settings → Extended Framework → Extended Firebase**) and import `google-services.json`, `GoogleService-Info.plist`, or your Web/desktop config JSON for each environment (`Dev`, `Prod`).
9. **Provision dedicated-server Admin accounts:** create one least-privilege service account per environment (see the IAM table below). Never commit service-account JSON files to `Content/`, `Config/`, or staged directories.
10. **Configure budget alerts:** set Google Cloud billing alerts at **50%, 90%, and 100%** on each project routed to an operator. Do **not** attach an automatic "disable billing" webhook, which can tear down active project resources.

---

## Environments & Configuration

- **`UEFBSettings::Environments`** stores named `FEFBAppOptions` entries (default: `Dev` and `Prod`).
- **Mobile app identity** — With `bUseNativeConfigOnMobile` enabled, the default native app reads its app ID and API key from the packaged mobile configuration. Match its project ID to the selected environment. Reimporting that project's mobile file keeps the desktop Web ID and key together. An explicit options override or emulator setup uses the supplied options.
- **`UEFBBuildSettings`** maps Unreal build configurations to environments (`Shipping` / `Test` → `Prod`; `Debug` / `DebugGame` / `Development` → `Dev`), and selects which imported mobile config file (`Build/Android/google-services*.json`, `Build/IOS/GoogleService-Info*.plist`) is packaged.
- **Runtime override (development builds only):** pass `-FirebaseEnvironment=<Name>` on the command line. Shipping builds without `EFB_ALLOW_DEV_FEATURES` always use `ShippingEnvironment`.
- **Isolated state:** persisted REST sessions, installations, caches, and GA4 client IDs are keyed by `ProjectId` (and app name), so switching environments never mixes user sessions or data.
- **Emulator safety:** run local emulators with a `demo-` project ID (such as `demo-efb-tests`). The Firebase CLI guarantees `demo-` projects never contact live Google Cloud resources.

---

## Firebase C++ SDK Download & Windows Toolchain Notes

Desktop builds work out of the box with **zero SDK download** via the REST back end (`Win64Backend = Rest`, `MacBackend = Rest`, `LinuxBackend = Rest` in `UEFBBuildSettings`).

To enable the Native C++ SDK (required for mobile and optional for desktop PIE/development):

1. Download **Firebase C++ SDK `14.2.0`** (pinned minimum version: `EFB_SDK_MIN_VERSION = 140200`):
   - `https://dl.google.com/firebase/sdk/cpp/firebase_cpp_sdk_14.2.0.zip`
2. Supply the extracted SDK via either:
   - Setting the `FIREBASE_CPP_SDK_DIR` environment variable to the directory containing `include/firebase/app.h`, **or**
   - Extracting directly into [`Source/ThirdParty/ExtendedFirebaseLibrary/SDK/`](Source/ThirdParty/ExtendedFirebaseLibrary/SDK/) (gitignored — never commit SDK binaries).
3. Under **Project Settings → Extended Framework → Extended Firebase Build**, set the target's backend and comma-separated service list. The [build settings](Source/ExtendedFirebaseShared/Public/EFBBuildSettings.h) include `EditorServices`, `Win64Services`, `AndroidServices` and `IOSServices`. Crashlytics has separate switches and defaults to off. Rebuild after changing these settings.

### Windows MSVC Toolchain & Binary Size Notes

- **MSVC Toolset:** Google's prebuilt `14.2.0` Win64 static libraries (`libs/windows/VS2019/MD/x64/Release/*.lib`) were compiled with MSVC `14.44` (`_MSC_VER` 19.44). On **UE 5.6**, pass `-CompilerVersion=14.44.35207` (or a newer `14.44+` toolset) to UnrealBuildTool when linking the Native SDK; **UE 5.8** selects `14.44+` automatically.
- **Windows SDK compatibility:** `firebase_firestore.lib` references `_Avx2WmemEnabled` from Windows SDK `10.0.26100.0`. `EFBAppRegistry.cpp` defines Microsoft's matching weak `/alternatename:_Avx2WmemEnabled=EFB_Avx2WmemEnabledWeakFallback` alias so builds link cleanly on both Windows SDK `10.0.22621.0` and `10.0.26100.0`.
- **Win64 Shipping Executable Impact (measured on UE 5.8, monolithic `Win64 Shipping`):**
  - Default REST back end (no SDK): **`168,151,552` bytes (160.36 MiB)**
  - Opt-in Native back end (`Win64Backend=Native`, Firebase C++ SDK `14.2.0`): **`184,663,552` bytes (176.11 MiB)** — **`+16.51 MB (+15.75 MiB)`**
  - Enabling Native Firestore links gRPC, BoringSSL, and Abseil; keep `Win64Backend = Rest` for lean Shipping desktop builds and toggle unused services off in `UEFBBuildSettings`.

---

## Foundation Platform Layer (`UEFBPlatformProvider`)

When `UEFBSettings::bEnablePlatformProvider` is enabled, `UEFBPlatformProvider` registers with `UEFPlatformSubsystem` under provider name `Firebase`. Place `Firebase` **before** `Local` in **Project Settings → Extended Framework → Extended Platform → Provider Order** so `Local` remains a fallback for features you leave disabled.

| Feature | Storage / Backend Path | Notes |
|:--|:--|:--|
| **Cloud Storage** (`UnrealExtendedSave` sync) | Storage: `saves/{uid}/{filename}` | Per-user cloud save files with size cap (`storage.rules`) and seamless `UnrealExtendedSave` integration |
| **Stats** | Firestore: `stats/{uid}` | `Direct` (Firestore field transforms) or `Callable` (`updatePlayerStats` Cloud Function) |
| **Leaderboards** | Firestore: `leaderboards/{boardId}/entries/{uid}` | `Direct` (`KeepBest` via precondition/transaction or `Latest`) or `Callable` (`submitLeaderboardScore` with limited-use App Check); supports `Top`, `AroundUser` (rank via `COUNT` aggregation + window math), and `Friends` (chunked `IN` queries); composite indexes defined in `firestore.indexes.json` |
| **Achievements** | Firestore: `achievements/{uid}/items/{id}` | Monotonic progress and permanent unlock (atomic Native transaction or REST `updateTime` precondition retry loop) |
| **Presence** | Realtime Database: `presence/{uid}` | Native backend uses `.info/connected` + `OnDisconnect`; REST backend uses periodic heartbeat + server-clock staleness (`IsPresenceEntryOnline`) |

### Leaderboard ordering and rollout

Deploy the [Firestore indexes](Resources/FirebaseProject/firestore.indexes.json) and wait for all four three-field indexes to become ready before upgrading clients. The two-field indexes support older builds. For imported entries, populate `uid` with the exact document ID, `score` with an integer and `updatedAt` with a Firestore timestamp. Firestore omits entries missing any ordered field. The reference rules and both score writers already use this schema.

`Top` and `AroundUser` order by score in the configured direction, earliest update first, then case-sensitive UID. The rank counts entries strictly before this three-field cursor. Each neighbor query starts just past it in the corresponding direction, even when hundreds of players share a timestamp. The count and neighbor queries read independently, so concurrent score changes can still affect a window.

### REST write failures

The REST client does not automatically resend a non-idempotent write after a connection loss or timeout. A lost response can follow a committed write. Check `FEFBError::WriteOutcome` for `Unknown` and reconcile with the service before resubmitting. Explicit authentication rejections still support one credential refresh and replay.

### Batched stats

`UpdateStats` combines updates for each mapped Firebase ID in input order, then sends one atomic merge. Two increments of 10 and 20 add 30 to the stored value. Setting 50 then adding 5 writes 55, while adding 5 then setting 50 writes 50. Other stats stay unchanged. The Direct path checks each combined value against the signed 64-bit range. Callable accepts at most 50 entries and checks JavaScript safe integers (±9,007,199,254,740,991). An invalid value rejects the entire batch before the write.

Deploy the updated `updatePlayerStats` function and Firestore configuration before rolling out new clients. The plugin generates one 32-hex-digit `operationId` for each callable batch. The function applies the merge and creates a private receipt under `stats/{uid}/statOperations/{operationId}` in one transaction. Replaying the same batch with the same ID returns success without applying it twice. Different updates under an existing ID fail. Budget for an extra read and receipt write per new batch. Enable Firestore TTL on `statOperations.expiresAt` for cleanup after 24 hours. Duplicates are suppressed while the receipt exists. The account deletion function also removes these receipts.

Calling `UpdateStats` again starts a new operation. After an ambiguous result, reconcile with the service before starting another increment. Replays still require valid authentication and a fresh limited-use App Check token when replay protection is enabled. Older callers without an ID and Direct writes do not use receipts. The offline tests below intercept Firestore writes locally.

### Account & Data Erasure

Only the server can remove private stat receipts immediately. Use the updated `deleteUserAndData` Cloud Function for this. The client erasure path deletes the parent stats document and relies on the Firestore TTL policy to remove its receipts asynchronously.

Call `UEFBPlatformProvider::DeleteUserAndData` (or the **Delete Firebase User And Data** Blueprint node) to erase a signed-in user's platform data in safe order (Cloud Storage saves → Stats → Achievements → Leaderboard entries → Presence → Firebase Installations ID → Firebase Auth account) while the user's credentials are still valid. It returns a per-item `FEFBBatchResult` reporting any item that failed (e.g., `RequiresRecentLogin` on Auth deletion). For out-of-band erasure requests received by email, use `FEFBAdminClient` or the reference `deleteUserAndData` Cloud Function.

---

## Native mobile services

Use the Native backend with the registered default app. Enable only the services that your app uses. Review permissions and saved consent before enabling collection or registration. Keep the SDK and project-specific credentials outside the repository.

### Remote Config updates

Use `GetCapabilities().bSupportsRealtimeConfig` to check availability. On native Android and iOS, call **Listen to Remote Config Updates** with an owner, or use [ListenForUpdates](Source/ExtendedFirebase/Public/EFBRemoteConfigSubsystem.h). The SDK fetches a new template automatically. Inspect the changed keys on the game thread, then call `Activate` at a safe point, such as between levels. The previous values stay active until then.

Remove the handle or cancel the Blueprint node when updates are no longer wanted. Listeners share one native registration per subsystem. On a terminal error, subscribe again when ready. On desktop and REST, use `Fetch` and `Activate` or `FetchAndActivate`.

### App Check and installations

Set `bEnableAppCheck` before the first native app starts. Register Play Integrity for Android. On iOS, configure the App Attest entitlement and provisioning profile, or set `bUseDeviceCheckOnIOS=True` for an app registered with DeviceCheck. The provider is process-wide. Restart the app after changes. Development builds can select the debug provider using `bUseDebugProviderInDevelopment`. Keep debug tokens out of packaged builds.

On mobile, [Installations](Source/ExtendedFirebase/Public/EFBInstallationsSubsystem.h) uses the SDK's own ID, token refresh and deletion. Deleting an installation invalidates outstanding reads and the next request may create another installation. Account erasure, Analytics reset and push opt-out are separate operations.

### Cloud Messaging

Enable `Messaging` and `Installations`. Configure the Android notification permission and the iOS push capability, APNs credentials, signing profile and Unreal remote notification support. Call `RequestPermission` in response to a user action, then `Register` and handle its asynchronous result. The [messaging subsystem](Source/ExtendedFirebase/Public/EFBMessagingSubsystem.h) returns an installation ID. Associate it with the intended account on a trusted server. Keep it and notification data out of analytics and logs.

When **Broadcast Messages** is enabled, `Extended.Firebase.Messaging.Registered` reports only
the registration state (`FEFBMessagingRegisteredMessage.bRegistered`). Repeated installation
callbacks with the same state produce no additional messages.

With Foundation 1.18, `AddMessageListener` and `ListenForUpdates` deliver mobile push and real-time
Remote Config updates through the owning subsystem's Foundation publication. Blueprint listeners
use the same path. Publishing a tag manually cannot trigger these provider callbacks. Turning
**Broadcast Messages** off keeps private listeners active and suppresses shared delivery.
Cancellation and SDK errors stay on the original callbacks.

Use `SetRegistrationOnInitEnabled` to control future registration, and `SubscribeToTopic` or `UnsubscribeFromTopic` for topic changes. On opt-out, disable automatic registration, unregister and remove the server association. Test direct delivery, notification taps, data-only messages and denied permission on devices.

### Crash reports

For `AndroidCrashlytics=True` or `IOSCrashlytics=True`, collection starts disabled unless the SDK has a saved override. Call `SetCrashlyticsCollectionEnabled(true)` only after permission. Revocation blocks new game events and clears tracked user and key values. The native upload setting can take until the next launch to change. With automatic uploads off, use `SendUnsentReports` only with separate permission, or `DeleteUnsentReports`. Exclude personal data from keys, logs and exception frames.

Archive symbols for each released build. The plugin does not upload them automatically.

- On Android, use the generated Gradle project for that release. Check the build ID of the unstripped `app/src/main/jniLibs/<abi>/libUnreal.so` with `llvm-readelf -n`. Run `gradlew.bat :app:uploadCrashlyticsSymbolFileRelease` on Windows or `./gradlew :app:uploadCrashlyticsSymbolFileRelease` on Unix.
- On iOS, include the Apple Firebase Crashlytics framework. Run the SDK's `upload-symbols` tool on macOS with `-gsp /path/to/GoogleService-Info.plist -p ios /path/to/App.xcarchive/dSYMs` using the matching archive and app configuration.

See Firebase's [Android NDK](https://firebase.google.com/docs/crashlytics/ndk-reports) and [Apple symbol](https://firebase.google.com/docs/crashlytics/get-deobfuscated-reports?platform=ios) guides. Confirm a test report resolves to the expected functions on each target.

## Analytics & GA4 Measurement Protocol v2

`UEFBAnalyticsSinkSubsystem` connects Foundation's `UEFAnalyticsSubsystem` directly to Firebase / Google Analytics 4:

| Target | Transport | Notes |
|:--|:--|:--|
| **Desktop / REST** | GA4 Measurement Protocol v2 (`FEFBGa4MeasurementClient`) | Sends sanitized events (<= 40-char names, <= 25 params, reserved names blocked, up to 5 global attributes) with `session_id` and `engagement_time_msec`, offline queue persistence across restarts, and exponential backoff. |
| **Production Desktop** | Recommended: HTTPS proxy (`ga4Proxy` Cloud Function) | Keeps the GA4 Measurement Protocol `api_secret` strictly server-side in Secret Manager. |
| **Development Desktop** | Optional: direct to `/mp/collect` or `/debug/mp/collect` | Dev-only `api_secret` is stored in `FEFCredentialStore` (never in `.ini` files). |
| **Mobile (Android / iOS)** | Native Firebase Analytics C++ SDK | Automatic screen reporting is disabled; SDK collection follows `UEFAnalyticsSubsystem` consent (see the mobile analytics exception in `ARCHITECTURE.md`). |

Mobile Analytics requires the native default app, `bSendAnalyticsEvents`, and the Firebase sink enabled in Foundation. Collection follows Foundation consent and the local collection switch. Advertising permissions are separate. Review SDK consent persisted across restarts. Call `ResetAnalyticsData` to reset device-side Analytics data. A local Analytics Studio recording grant never enables Firebase.

---

## Firebase Admin on Dedicated Servers & Editor

`ExtendedFirebaseAdmin` runs on Win64, macOS, and Linux using UE's OpenSSL and `FEFBRestClient`.

- **Shipping safety:** in `Game` Shipping targets, Admin subsystems are compiled out unless your target explicitly defines `ProjectDefinitions.Add("EFB_ALLOW_ADMIN_IN_SHIPPING=1")`. Dedicated `Server` targets and Editor builds enable Admin automatically.
- **Credential resolution order (`EFBAdminCredentials`):**
  1. Emulator mode (dev builds only, sends `Bearer owner` / `access_token=owner` and accepts unsigned emulator ID tokens).
  2. `UEFBAdminSettings` env var holding raw service-account JSON (`FIREBASE_SERVICE_ACCOUNT_JSON`).
  3. `GOOGLE_APPLICATION_CREDENTIALS` file path (or configured env var).
  4. Google Cloud Metadata Server (GCE / GKE / Cloud Run — keyless OAuth2 + `iamcredentials.googleapis.com` `signJwt` / `signBlob`).
  5. `FEFCredentialStore` (`UnrealExtendedFirebaseAdmin` / `<ProjectId>`) in Editor and Development builds only.

### Least-Privilege IAM Roles

Grant each server service account only the roles it requires:

| Admin Capability | Minimum IAM Role |
|:--|:--|
| Auth user lookup, custom claims, disable/delete | `roles/firebaseauth.admin` (or `roles/firebaseauth.viewer` for read-only) |
| Custom tokens & Storage V4 Signed URLs (keyless on GCP) | `roles/iam.serviceAccountTokenCreator` (on the service account itself) |
| Firestore read/write | `roles/datastore.user` |
| Realtime Database read/write | `roles/firebasedatabase.admin` |
| Cloud Storage read/write/sign | `roles/storage.objectAdmin` (scoped to the game bucket) |
| Cloud Messaging (FCM send & topics) | `roles/firebasecloudmessaging.admin` |
| Remote Config template read/publish | `roles/firebaseremoteconfig.admin` |
| App Check custom token minting | `roles/firebaseappcheck.admin` |

---

## Security & Logging Hygiene

- **Never commit secrets:** service-account JSONs, private PEM keys, GA4 API secrets, and App Check debug tokens must never appear in `Default*.ini`, `Content/`, or staged packaging folders. The **Cook Security Check** (`UE::Cook::FDelegates::CookStarted`) scans every target platform's config hierarchy and staged folders and **fails the cook** for Shipping/Test builds or when `-FirebaseCookCheck=Fail` is passed.
- **Realtime Database REST & `LogHttp`:** Firebase Realtime Database REST requires `?auth=<idToken>` for client Firebase Auth ID tokens (Google OAuth2 `Bearer` headers are accepted only for Admin/service tokens). While Foundation's `FEFHttpOperation` redacts query parameters and `UnrealExtendedFirebase` supplies redacted `LogUrlOverride` paths, Unreal Engine's own `LogHttp` prints full URLs on timeouts/retries/Verbose. **In Shipping builds that use RTDB over REST, configure `[Core.Log] LogHttp=Error` in `DefaultEngine.ini`.** `Extended.Firebase.Doctor` warns if a lower verbosity is detected.
- **Diagnostic console commands (dev builds):**
  - `Extended.Status` / `Extended.Status brief` — live status of Firebase App, Auth, Admin, and GA4 without any PII, UIDs, emails, or tokens.
  - `Extended.Firebase.Doctor` — checks configuration, SDK presence, MSVC toolset, `ProviderOrder`, `LogHttp`, TLS `bVerifyPeer`, Admin scopes, and cook security rules.
  - `Extended.Firebase.Trace 1` — logs one redacted line per request (`service`, `method`, templated `path`, `status`, `duration`, `retries`).

---

## Local Emulators & Automated Testing

A complete Firebase project template ships in [`Resources/FirebaseProject/`](Resources/FirebaseProject/) (`firebase.json`, `firestore.rules`, `firestore.indexes.json`, `database.rules.json`, `storage.rules`, `tests/`, and `functions/`).

### 1. Offline Automation Tests (No Network / No Emulators)

Use the offline groups explicitly. The emulator and live gates can report success with a skip message when their flags are absent. Inspect `index.json` in the report directory for failures and missing groups. This run uses `FEFScopedHttpMock` and fake backends.

```powershell
$groups = 'Admin','Analytics','Blueprints','Client','Editor','Native','Platform','Privacy','Rest','Runtime','Shared'
$filter = ($groups | ForEach-Object { "UnrealExtendedFirebase.$_" }) -join '+'
UnrealEditor-Cmd.exe YourProject.uproject `
  -ExecCmds="Automation RunTests $filter+ExtendedFoundation.Platform" `
  -ReportExportPath="$PWD\Saved\FirebaseOffline" `
  -unattended -nop4 -NullRHI -nosplash -TestExit="Automation Test Queue Empty"
```

For a fresh UE 5.8 host with the other providers present, use the [desktop trial](../UnrealExtendedMeta/README.md#win64-editor-and-saved-catalog) with `--with-providers`. It checks the exported names against the snapshot. Without the native SDK, the Native group exercises fallback and validation.

### 2. Security Rules Unit Tests (Firebase Emulator)

Run each emulator or functions command block from the [Firebase project directory](Resources/FirebaseProject/). The rules tests clear the three local test stores before each case. Reserve the loopback ports in `firebase.json` for this demo project. Use a shell without `HTTP_PROXY` or `http_proxy` if the local Realtime Database WebSocket stalls.

```powershell
npm --prefix tests ci --ignore-scripts
firebase emulators:exec --only firestore,database,storage --project demo-efb-tests "npm --prefix tests test"
```

### 3. Reference Cloud Functions Build (TypeScript)

Use Node.js 24.12 or later in the 24.x series for the locked dependencies. Run the callable concurrency test with the demo emulators after installing both dependency sets.

```powershell
npm --prefix functions ci --ignore-scripts
npm --prefix functions test
```

With the functions built and test dependencies installed, run the [callable statistics test](Resources/FirebaseProject/tests/stats.emulator.test.mjs) alongside the rules tests. Running files in sequence keeps the rules suite's resets separate from concurrent updates. The callable test signs in two local users, submits simultaneous duplicate operations, checks conflicts and reads the stored totals.

```powershell
firebase emulators:exec --only auth,firestore,database,storage,functions --project demo-efb-tests `
  "node --test --test-concurrency=1 tests/rules.test.mjs tests/stats.emulator.test.mjs"
```

### 4. End-to-End C++ Emulator Suite (REST, Functions & Native SDK)

Use a dedicated Development Editor host with Foundation, Firebase and Save enabled. Replace the project path and put `UnrealEditor-Cmd.exe` on `PATH`. The following command requires the Save slot to upload, sync back and load. Omit `-FirebaseRequireSaveTests` if the host intentionally lacks Save. The REST and callable tests use the local emulators. Add `+UnrealExtendedFirebase.Emulator.NativeSdkRoundTrip` to the filter only with the native SDK linked.

```powershell
firebase emulators:exec --only auth,firestore,database,storage,functions --project demo-efb-tests `
  'UnrealEditor-Cmd.exe "D:\Trials\YourProject.uproject" -FirebaseRunEmulatorTests -FirebaseRunFunctionsEmulatorTests -FirebaseRequireSaveTests -ExecCmds="Automation RunTests UnrealExtendedFirebase.Emulator.RestFullRoundTrip+UnrealExtendedFirebase.Emulator.FunctionsCallable" -unattended -nop4 -NullRHI -nosplash -TestExit="Automation Test Queue Empty" -ReportExportPath="D:\Trials\Saved\FirebaseEmulator"'
```

### 5. Opt-In Live Project Smoke Suite

Use a dedicated test project with a budget alert. Set `FIREBASE_LIVE_TEST_PROJECT_ID`, `FIREBASE_LIVE_TEST_APP_ID` and `FIREBASE_LIVE_TEST_API_KEY` in the editor process environment. Run only `UnrealExtendedFirebase.Live.SmokeGate` with `-FirebaseRunLiveTests`. Without that flag the test skips all live calls.

The [probe](Source/ExtendedFirebase/Private/Tests/EFBLiveTests.cpp) creates an isolated installation, refreshes its token, fetches Remote Config and requests deletion even if refresh or fetch fails. It never activates a template or loads the game's stored installation. The test fails on an unsuccessful cleanup. The offline `Client.InstallationProbe` exercises the same sequence using mocked HTTP.

### Release checks

See the [verification record](../Tests/IntegratedVerification.md#provider-checks) for the hosts and services tested so far. Repeat these checks for the build you intend to distribute.

- In a cooked Win64 game, sign in, write, read, listen, upload a save, call a function, fetch Remote Config and send a consented test event. Use emulators in Development and an isolated test project in Shipping. Check that the package excludes Admin credentials, editor tools, debug tokens and emulator settings.
- Exercise Development and Shipping on Android with and without Google Play services, and on a signed iOS device. Check the selected app and project IDs, attestation, notification permission changes, registration, topic delivery and notification taps after a cold start.
- Publish a test template and verify that an update reports the changed keys before activation. Check user changes, consent withdrawal and relaunch in Analytics. Verify symbolicated test crashes and the unsent-report controls on both platforms.
- For dedicated servers, build a Server target with a source engine and test Admin against a separate project with restricted credentials.

---

## Operations, Costs & Store Privacy Declarations

- **Pricing & Cost Drivers:** Pricing changes over time; consult Google's live pricing pages before launch:
  - [Firebase Pricing](https://firebase.google.com/pricing)
  - [Cloud Firestore Pricing](https://firebase.google.com/docs/firestore/pricing)
  - [Realtime Database Pricing](https://firebase.google.com/docs/database/usage/billing)
  - [Cloud Storage Pricing](https://cloud.google.com/storage/pricing)
  - [Cloud Functions Pricing](https://firebase.google.com/docs/functions/pricing)
  - Main cost drivers in this plugin: Firestore document reads (including `COUNT` leaderboard ranks at 1 read per 1,000 index entries and listener reconnects after 30 minutes), Realtime Database downloaded bytes (presence heartbeats/listeners), Cloud Storage save uploads/downloads, Cloud Functions invocations (`Callable` leaderboards/stats, `ga4Proxy`, auth token exchange), and Remote Config fetches above the daily free tier (keep the default 12-hour minimum fetch interval).
- **Kill Switches:** use Remote Config boolean flags (e.g., `firebase_leaderboards_enabled`, `firebase_presence_enabled`) to disable individual features without shipping a client patch, and use Admin `DisableUser` to block compromised accounts.
- **Store Privacy Declarations:** declare only the services your game enables using Firebase's official disclosures:
  - [Google Play Data Safety — Firebase](https://firebase.google.com/docs/android/play-data-safety)
  - [Apple App Privacy — Firebase](https://firebase.google.com/docs/ios/app-store-data-collection)
  - Review the final mobile build, including other SDKs, for advertising identifiers, tracking behavior and permission prompts. Document enabled Firebase services, retention, crash keys and account deletion in the game's privacy policy.
- **Mobile Packaging (Android / iOS):** Android integration uses [`ExtendedFirebase_UPL.xml`](Source/ThirdParty/ExtendedFirebaseLibrary/ExtendedFirebase_UPL.xml) with the optional `AndroidPermission` plugin, and iOS links Firebase `.xcframework` bundles from the SDK. The build system stops with an explicit error if Unreal Engine's built-in `Firebase` plugin is enabled simultaneously on mobile to prevent duplicate native SDK symbols. Physical device verification (Google Play services present/absent, APNs push, Crashlytics dSYM/symbol upload, Play Integrity / App Attest) requires Android NDK / Xcode hardware toolchains.

---

## Third-Party Notices

When linking the optional Firebase C++ SDK (`14.2.0`), you must include Google's Apache License 2.0 notice and third-party attributions bundled with the SDK (curl, BoringSSL, zlib, FlatBuffers, LevelDB, Snappy, nanopb, and for Firestore: gRPC, Abseil, c-ares, RE2). See [`Source/ThirdParty/ExtendedFirebaseLibrary/ExtendedFirebaseLibrary.tps`](Source/ThirdParty/ExtendedFirebaseLibrary/ExtendedFirebaseLibrary.tps) and [`Source/ThirdParty/ExtendedFirebaseLibrary/SDK/README.md`](Source/ThirdParty/ExtendedFirebaseLibrary/SDK/README.md).
