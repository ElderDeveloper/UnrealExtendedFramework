# MetaPhone integration

Use a consuming game's `MetaPhone` target and [custom config](../Targets/Phone.ini.example). Add only the features needed for this build. Leave `bAds=False` during the initial consent and package tests. This adapter owns Facebook SDK initialization. Disable other Facebook owners in the consuming project. Set the numeric Facebook app ID and **mobile client token** for Events, Login or Sharing. These values are visible in the package. Never supply the app secret or a Conversions API token.

## Android

The December 2026 review used [Epic's UE 5.8 baseline](https://dev.epicgames.com/documentation/en-us/unreal-engine/android-development-requirements-for-unreal-engine?application_version=5.8) of SDK 35 and NDK r27c and flagged API 36 for phone submissions. Check [Google Play's target API requirements](https://developer.android.com/google/play/requirements/target-sdk) for the intended release date. [Quest packaging](../Quest/README.md#configure-a-test-project) has its own target.

1. Register the Android application ID, activity, development key hash and distribution key hash in the Facebook dashboard. Enable the necessary use cases. For distributed AABs check the Play app signing certificate.
2. Use AndroidX, Google Maven and Maven Central. The UPL files pin Facebook Core, Login and Share to 19.1.0. Inspect the resolved graph for version substitutions. The Android test ad path is separate.
3. Build an ARM64 phone package. Decode the final manifest with `apkanalyzer manifest print Game.apk > manifest.xml` or the equivalent bundletool dump. Run `python3 check_mobile.py --android manifest.xml` from this directory on a Facebook-enabled build. Confirm the OS opens the callback activity on a signed install.

The merge removes FacebookInitProvider and advertising permissions from the whole app, including other consumers of these permissions. Review competing manifest rules. Startup uses the manual bootstrap in the [pinned SDK](https://github.com/meta/facebook-android-sdk/blob/sdk-version-19.1.0/facebook-core/src/main/java/com/facebook/FacebookSdk.kt#L455-L568). A change of SDK requires another cold-start and offline replay test.

## iOS

The reviewed [UE 5.8 Apple toolchain](https://dev.epicgames.com/documentation/en-us/unreal-engine/ios-ipados-and-tvos-development-requirements-for-unreal-engine?application_version=5.8) targeted iOS 17+ with Xcode 26.1.1 and base SDK 26. Use the Mac build host, a fresh destination outside the plugin, and the features enabled in your configuration. Omit unused installation flags.

```sh
python3 install_ios.py "$HOME/SDK/MetaPhone-19.1.0" --login --sharing
export EXTENDED_META_IOS_SDK="$HOME/SDK/MetaPhone-19.1.0"
```

The helper verifies [Meta release](https://github.com/meta/facebook-ios-sdk/releases/tag/v19.1.0) SHA-256 digests before extracting dynamic XCFrameworks. For offline builds pass `--cache /path/to/archives` with original release filenames. Retain each SDK's license and privacy manifest in the distribution. Configure the bundle identifier and allowed Facebook redirects. Check the generated plist against the signed app with `python3 check_mobile.py --ios /path/to/Game.app --dialogs`. Omit `--dialogs` for events-only builds. Check signing, Swift runtime availability, URL routing and release launch on a real device.

## Events and consent

Check these values in the signed app before launch. [The mobile checker](check_mobile.py) expects each value to be false. On Android it also checks that the merged manifest excludes the initialization provider and advertising permissions.

| Setting | Android manifest under `com.facebook.sdk.` | iOS Info.plist |
|---|---|---|
| Automatic startup | `AutoInitEnabled` | — |
| Automatic events | `AutoLogAppEventsEnabled` | `FacebookAutoLogAppEventsEnabled` |
| Advertising ID | `AdvertiserIDCollectionEnabled` | `FacebookAdvertiserIDCollectionEnabled` |
| Screen and link metadata | `AutoLogMetaDataEnabled` | `FBSDKAutoLogMetaDataEnabled` |
| Product improvement data | `AutoLogProductImprovementEnabled` | `FBSDKAutoLogProductImprovementEnabled` |
| Automatic AEM setup | — | `FBSDKAemAutoSetupEnabled` |

Apply the game's age, regional, ATT and privacy decisions before granting measurement. The three approval inputs default to deny. Keep the tracking requirement enabled unless your use has been reviewed as non-tracking. The bridge checks iOS authorization before tracked measurement and again on the main queue. No mobile operation requests ATT automatically. The host supplies its usage description and handles system prompts. The Foundation sink controls event eligibility. It passes a fixed parameter allowlist to the native adapter. Permission starts deferred native initialization. Login and sharing also initialize the SDK when explicitly requested, independently of measurement.

- Deny at cold launch, grant, record one tutorial, then go offline, queue a permitted test event, revoke, force-stop, restart and reconnect. Repeat on an upgrade with saved settings, in a login-only build and after logout. Verify the Foundation sink, native traffic and Meta test events separately.
- Canceled requests are removed before queued work is dispatched when possible. Native operations already accepted by the SDK can still finish. SDK-owned disk queues may flush during initialization, including login and sharing. If stale delivery violates the required policy, **keep the affected build disabled**. The plugin has no reliable purge API for these queues.
- Use the native purchase API only for a confirmed transaction. Verify delivery and attribution separately. No automatic install or launch measurement is requested.

## User actions

Use the subsystem's request API and inspect the per-call result. Never forward an entire reply to messaging, telemetry, diagnostics or saved Blueprints.

| Operation | Inputs and result |
|---|---|
| `Mobile.Login` | Requests `public_profile`. Android uses Classic. iOS defaults to Limited with a new nonce. `Tracking=Classic` on iOS requires prior OS authorization. |
| `Mobile.Restore` | Returns an unexpired classic credential. Limited Login requires another login for a fresh nonce. Treat restored credentials as unverified until the backend accepts them. |
| `Mobile.Logout` | Clears the SDK session. Wait for a pending native dialog to close before retrying a busy logout. Revoke backend sessions separately. |
| `Mobile.Share` | Pass an HTTPS `Url` without user information. A successful `Outcome=DialogCompleted` does not prove publication. |
| `Mobile.SharePhoto` | Supply only `ImageBase64` after a person chooses their own JPEG or PNG and explicitly requests sharing. A native dialog must be available. |

Successful login returns `Token`, `TokenType` and, for fresh Limited Login, `RawNonce`. Keep all three in memory only. See [identity integration](../Identity/README.md). Validate tokens with the appropriate trusted verifier. Handle revoked permissions as sign-out, invalidate the game session and arrange a deletion and deauthorization endpoint in the Facebook dashboard. No Graph profile collection is requested. Cancellation drops the game callback. A platform-owned dialog may remain visible until the user exits.

### Photo limits and consent

Use standard padded Base64 with no whitespace or data URL prefix. Pass one static image, at most 1 MiB after Base64 decoding, up to 2048 pixels per side and 2,097,152 total pixels. The bridge inspects image bounds before decoding pixels. No file paths, remote URLs, captions, automatic publication, gallery permissions or background uploads are provided. The host owns the picker, preview, content rights and user confirmation. A dialog result cannot establish that the recipient published the photo. Check the installed Facebook app, unsupported-device behavior and cancellation on each platform.

With sharing enabled, the Android manifest includes the SDK's [FacebookContentProvider](https://github.com/meta/facebook-android-sdk/blob/sdk-version-19.1.0/facebook-core/src/main/java/com/facebook/FacebookContentProvider.kt) with an authority ending in the selected Facebook app ID. This is a different provider from the disabled startup provider. Run `python3 check_mobile.py --android manifest.xml --photos` and verify the exported authority matches the selected app ID. The SDK can create temporary attachments and re-encode the bitmap as JPEG, so transparency and embedded metadata may change. On iOS the bridge passes an in-memory image to SharePhoto and requests the native dialog. Test malformed input, oversize dimensions, repeated requests and a missing Facebook app. Never include image bytes in analytics, bug reports or logs.

### Deauthorization and user data deletion

Configure the Facebook app's HTTPS deauthorization callback and data deletion request URL on a trusted backend. Validate signed requests against the expected app there, reject invalid messages, invalidate linked sessions, and stop associated data processing. Apply the project's deletion policy to the app-scoped account, including queued work. Return the required deletion confirmation code and status URL and provide a user-facing deletion flow. Exercise repeated requests and deletion after an app uninstall. Client logout only clears local login state. No backend endpoint or app secret is included here.

## Optional development ads

Enable `bAds=True` only in a dedicated non-Shipping test build after checking consent and audience eligibility. The ad SDKs can add startup providers. Verify those independently. The build rejects this switch in Shipping. These are fixed Google sample units. They exercise the presentation lifecycle and **cannot verify a Meta bid or account eligibility**.

- Android includes the [Google mediation dependencies](https://developers.google.com/admob/android/mediation/meta) automatically, Google Mobile Ads 25.6.0 and Meta adapter 6.22.1.0. Use Android API 24 or later and the [test inventory](https://developers.google.com/admob/android/test-ads) from a foreground activity. Remove any existing AdMob app ID conflict from this dedicated test project.
- On iOS, copy [GoogleTestAds.mm.sample](GoogleTestAds.mm.sample) into a dedicated iOS-only ARC-enabled host module as a `.mm` file. Link `ExtendedMetaMobile` privately. Install the [iOS mediation adapter](https://developers.google.com/admob/ios/mediation/meta) through the host's native build, with `GoogleMobileAdsMediationFacebook` 6.22.1.1 and Google Mobile Ads 13.13.0. Set the demo `GADApplicationIdentifier` to `ca-app-pub-3940256099942544~1458002511`. Call `RegisterMetaTestAds()` at host startup and `UnregisterMetaTestAds()` after outstanding calls end. The iOS sample is independent of the Facebook SDK installer.
- Request `Mobile.AdLoad`, then `Mobile.AdShow`, with identical `Format=Rewarded` or `Format=Interstitial`, `Placement=demo`, and `TestOnly=1`. Placement is a local slot name. Test no fill, interruption, cancellation, background, repeated show, early dismissal and reward. `TestRewardSignal=1` is a test observation only. Never use this signal to grant goods. A production reward requires independent verification and durable idempotency.

Before any future bidding release verify Meta eligibility, configure the approved mediation partnership and use the network's single-source bidding test in Ad Inspector. Waterfall, live ad credentials, banner and native formats are outside this sample.

### Dependency verification

[Android.sha256](Android.sha256) records the AARs used in the source compatibility check. Compare the resolved artifacts with these digests and lock transitive versions in the consuming project before publishing. Retain the [Android](Facebook-android-LICENSE.txt) and [iOS](Facebook-ios-LICENSE.txt) license notices with redistributed SDK code. Update SDK versions, checksums and platform settings together. Rebuild and rerun the denied-startup and revocation tests after an upgrade. The mobile SDKs and test advertisements remain independent of the Quest target.

## Reproducible offline checks

The December 2026 Linux run verified 11 Android archive digests, compiled five Java feature combinations, tested the startup queue on the JVM and inspected five iOS device frameworks. Signed builds still need the startup, callback and consent tests above.

Use a local cache outside the plugin. The scripts below make no network requests. Both SDK arguments to `verify_sdk.py` are optional when the other is supplied.

```sh
python3 -B check_mobile.py
python3 -B verify_sdk.py --android-cache /path/to/cache --ios-sdk "$EXTENDED_META_IOS_SDK"
```

The Android check uses Java 21 and the files below. Keep the archives unchanged and use the listed local names. The script checks digests, extracts each AAR's classes in a temporary directory and compiles five combinations independently. Those combinations cover events, login, sharing, test ads and all four together. It runs the same startup queue used by the Java adapter on a plain JVM to exercise timeouts, late callbacks, failed startup, cancellation, admission limits and event ordering.

| Local cache names | Artifacts |
|---|---|
| `ecj.jar`, `kotlin.jar` | Eclipse ECJ 3.42.0 and Kotlin stdlib 2.1.21 |
| `android-platform.jar` | Android SDK platform jar. If absent, `android-modern.jar` from Robolectric android-all 5.0.2_r3-robolectric-r0 provides stripped Android and JSON signatures for the offline check |
| `facebook-core.aar`, `facebook-common.aar`, `facebook-login.aar`, `facebook-share.aar` | Corresponding Facebook Android SDK 19.1.0 modules |
| `activity.aar`, `fragment.aar` | AndroidX Activity 1.8.2 and Fragment 1.6.2 |
| `ads-api.aar`, `play-services-ads.aar`, `play-services-basement.aar` | Google Play Services Ads API and Ads 25.6.0, Basement 18.8.0 |
| `mediation.aar`, `fan.aar` | Google Meta mediation adapter 6.22.1.0 and Meta Audience Network 6.22.1 |

The iOS check uses the full SDK installation with both optional kits. It compares Objective-C imports and selected selectors in the adapter against the SDK headers and parses each device framework's privacy manifest. This does not cover Apple compilation, Android Gradle resolution, final UPL merging, native callback dispatch, signing or device behavior.

### Startup and cancellation behavior

- Android retains up to 128 requests during startup and fails pending work if setup does not answer within 30 seconds. The queue ignores late setup callbacks. A canceled request loses its queued closure. When another component already owns the SDK or a previous setup partially initialized it, the adapter refuses to take ownership. Correct configuration and restart the process before trying again.
- On iOS the bridge validates the packaged privacy booleans and checks for persisted opt-ins before it initializes CoreKit. A stale affirmative setting blocks initialization. Resolve it with a reviewed upgrade migration. Automatic AEM setup is disabled. Runtime setters run after the application delegate configures its dependencies, consistent with SDK 19.1.0's debug precondition.
- Android SDK dialogs reuse request codes. After cancellation the adapter retains the callback manager until the original result is returned. A second request can receive `Busy` while the native dialog owns the callback. If the OS discards that result, restart the process before retrying. Recheck the platform account and backend session after any interrupted login. Never assume cancellation undoes a remote action.
