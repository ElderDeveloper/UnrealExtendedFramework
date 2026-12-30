# Unreal Extended Meta

**Experimental 0.2.0 · UE 5.8 · Foundation 1.9 or newer in the 1.x series**

One Extended plugin provides mobile App Events, Facebook sign-in and sharing, Quest Platform services, and an optional dedicated-server client. Select the native SDK at build time. The desktop Off profile passed the [UE 5.8.4 Editor tests](../Tests/IntegratedVerification.md#provider-checks). See [release checks](#release-checks) for the remaining packaged, device and service tests.

| Goal | Configuration | Guide |
|---|---|---|
| Open assets, develop offline or build a desktop game | Off by default | [Automation](#automation) |
| Report game events, sign in or share links and photos | Mobile, Android or iOS | [Mobile SDK setup](Resources/Mobile/README.md) |
| Add identity to an existing Firebase or PlayFab project | Optional host examples | [Identity](Resources/Identity/README.md) |
| Use Quest ownership, achievements, scores, group invitations and products | Standalone Android, Platform SDK 210 | [Quest setup and API](Resources/Quest/README.md) |
| Reconcile purchases or send approved mobile conversions | Dedicated server and a separate trusted service | [Server setup](Resources/Server/README.md) |

## Choose the package

1. Copy `UnrealExtendedFoundation` and `UnrealExtendedMeta` into the project's Plugins directory. Enable both in the project and regenerate project files. Keep vendor downloads outside the repository.
2. Add `ExtendedMeta` to your game module dependencies, and `ExtendedFoundation` when using shared analytics or platform calls. Add `ExtendedMetaQuest` to game targets using the Quest library. Keep its references out of dedicated servers. Blueprint nodes come from `ExtendedMetaBlueprints`.
3. Create separate Game targets for phone and headset. See the [target rules](Resources/Targets/TargetRules.cs.txt). The variant names are exact. Keep the ordinary Android target's `DisablePlugins.Add("OculusPlatform")` even for Off. The Quest target must explicitly enable that dependency. Installing the vendor plugin globally can otherwise introduce its Android loader on phones.
4. Put the [phone](Resources/Targets/Phone.ini.example) or [Quest](Resources/Targets/Quest.ini.example) overlay in the corresponding project `Config/Custom/MetaPhone/DefaultEngine.ini` or `Config/Custom/MetaQuest/DefaultEngine.ini`. Set the registered package name, platform IDs, public client token where required, signing and build settings for each target. Configure only approved features. Keep the global defaults off. The editor's Meta settings page edits shared defaults, so use the overlays for per-target values.
5. Open **Extended Framework → Meta → Meta Doctor** for the intended overlay. It inspects the file and project config. Check packaged values separately. Regenerate the build after changing profile settings or SDK installations. Inspect `Extended.Status` for the compiled profile and service state.

The same game code can use both profiles across releases. The plugin rejects conflicting configurations. Android, iOS and Quest rely on external vendor SDKs, with independent account, data use and distribution requirements. Keep Quest identifiers out of mobile events. The adapter exposes no automatic cross-account linking or Quest-to-ads route. The Quest build has no mobile advertising or Facebook integration.

## Mobile events

After the host has established consent for this account, age category, region and OS, call **Set Measurement Allowed** on the Meta game instance subsystem. Pass the separate consent, age eligibility and regional eligibility decisions. Leave **Requires Tracking** enabled for tracking uses. Only select false for an approved non-tracking use. Tracking calls on iOS require OS authorization at dispatch. Foundation analytics must also have permission. To opt out, call the same function with false. The gate closes on sign-in, restore, logout and revocation. Reapply the host's decision for the new account. Treat this as an explicit, session-scoped decision. The plugin never requests ATT itself or enables ID collection.

In Blueprint, use **Get Game Instance Subsystem → Meta Subsystem → Set Measurement Allowed** after the decision. When the tutorial actually completes, call **Record Event** on Foundation Analytics with name `tutorial_completed` and a string map containing `tutorial_id = intro`. Do not submit a second Meta-specific event.

```cpp
#include "EMetaSubsystem.h"
#include "Analytics/EFAnalyticsSubsystem.h"

void OnMeasurementDecision(UObject* WorldContext, bool bApproved, bool bAgePermits, bool bRegionPermits, bool bRequiresTracking)
{
    if (UEMetaSubsystem* Meta = UEMetaSubsystem::Get(WorldContext))
        Meta->SetMeasurementAllowed(bApproved, bAgePermits, bRegionPermits, bRequiresTracking);
}

void OnTutorialCompleted(UObject* WorldContext)
{
    if (UEFAnalyticsSubsystem* Events = UEFAnalyticsSubsystem::Get(WorldContext))
        Events->RecordEvent(TEXT("tutorial_completed"), {{TEXT("tutorial_id"), TEXT("intro")}});
}
```

| Foundation event | Accepted attributes |
|---|---|
| `tutorial_completed` | `tutorial_id` |
| `registration_completed` | `method` equal to email, social or guest |
| `level_achieved` | `level` |
| `level_end` | `level`, `difficulty`, and `success` as 0 or 1 |
| `purchase_confirmed` | positive decimal `amount`, uppercase `currency`, opaque `event_id` |
| `subscription_confirmed` | opaque `event_id` |

Use opaque ASCII identifiers up to 64 characters with letters, digits, hyphens and underscores. Never supply emails, account IDs, receipts, device identifiers or user text in these fields. All other fields and event names are dropped by this sink. Treat forwarded message channels and global attributes as inputs to the allowlist. Disable `MetaAppEvents` in Foundation to suppress the sink. The native SDK owns data once submitted. Test offline revocation and restart before enabling measurement in a released title.

Only emit confirmed transactions from an authoritative source. Duplicate transaction IDs are suppressed in memory for the permission window, capped at 4096. Maintain durable idempotency on the server. Use a single delivery path per event. If the server owns a conversion, use a distinct Foundation name outside this allowlist or disable the mobile sink. Never route Quest data through the conversion service.

## Requests

Use **Meta Request** with an operation and string arguments, or use **Meta Login**, **Meta Share Link** and **Meta Share Photo**. The photo node accepts user-selected JPEG or PNG bytes up to 1 MiB. The node has a cancellable request proxy. For C++, use `UEMetaSubsystem::Execute` on the game thread and retain its GUID for `CancelRequest`. Handle immediate rejection. Read the result on the calling node or per-request callback only. UI cancellation stops the local request. An already launched native dialog or completed purchase can outlive it.

```cpp
if (UEMetaSubsystem* Meta = UEMetaSubsystem::Get(this))
{
    Meta->Execute(TEXT("Quest.State"), {}, [](FEMetaReply Reply)
    {
        const bool bCanUseAccount = Reply.Result.IsSuccess()
            && Reply.Data.FindRef(TEXT("Ready")) == TEXT("1");
        // Update the title's own availability indicator here.
        (void)bCanUseAccount;
    });
}
```

For Quest, wire **OvrPlatformSubsystemStarted** on GameInstance to **Platform Started** before testing. Bind **On State Changed** and wait for `Quest.Ready` before using account APIs. The direct Quest operations bind to the signed-in user. Foundation binds queued writes to a provider and account when a suitable signed-in provider is known. Unbound writes can reach a different account or provider on retry. Use direct calls for operations that must reach this store. The title handles blocked access, retries and invitations. Gate protected content on verified ownership. See [Quest](Resources/Quest/README.md) for the full flow.

### Foundation 1.9 tools

- To use game IDs directly on the headset, choose **Meta Quest Unlock From Catalog** or **Meta Quest Submit Catalog Score**. Both use the configured [Extended Platform catalog](Resources/Quest/README.md#direct-catalog-writes). Existing calls with native `Id` keep their behavior.
- In **Extended Framework → Foundation → Asset Inspector**, look for `Meta.Quest.Catalog` under **Requests** or **Live leases**. On **Dependencies**, select **Dynamic roots** to include the configured catalog. Check additional target overlays separately.
- With gameplay tracing enabled in a non-Shipping game, pair `Meta.Request` and `Meta.Result` by operation number. These stages cover the public request API, including immediate rejections. Their labels omit operation names, arguments, user IDs, SDK messages and replies. A successful call describes its SDK result. Verify the actual grant, purchase or server decision separately.

## Automation

From this folder on Linux, use Python 3.11+ and a C++20 compiler with the Foundation plugin in the same parent directory. The basic pass compiles the portable policies and uses [small Unreal substitutes](Tests/Runtime/) to run the real sink, request lifecycle, catalog resolution and trace wrapper. The lifecycle fixture also compiles with `UE_BUILD_SHIPPING=1`. The optional checks use .NET 8 for the actual module rule constructors, Java 17 for the mobile variants and GNU readelf for the Quest binary.

```sh
python3 -B Scripts/validate.py
```

For the expanded Linux run, set `ANDROID_CHECK_CACHE` and `EXTENDED_META_IOS_SDK` to the [local mobile inputs](Resources/Mobile/README.md#reproducible-offline-checks) and `QUEST_PLATFORM_ARCHIVE` to the [Platform SDK zip](Resources/Quest/README.md#configure-a-test-project). Install the identity dependencies in a Python virtual environment. Omit the SDK arguments for any archives you do not have.

```sh
python3 -m pip install -r Resources/Identity/requirements.txt
python3 -B Scripts/validate.py --identity --rules --sanitize \
  --android-cache "$ANDROID_CHECK_CACHE" --ios-sdk "$EXTENDED_META_IOS_SDK" \
  --quest-archive "$QUEST_PLATFORM_ARCHIVE"
```

The [rule fixtures](Tests/Rules/Fixture.cs) supply simulated build targets. Use a real engine build to verify plugin discovery, merged config, reflection and game-thread behavior.

### Generate isolated trials

The manual [offline workflow](../.github/workflows/extended-meta.yml) runs the portable tests and generates all four trial profiles without credentials. Run the following from this plugin directory to preview engine commands and audit each profile. The engine path is a placeholder. Each directory contains snapshots of Meta and Foundation, so generate fresh trials after either plugin changes.

```sh
work=$(mktemp -d)
for profile in Off Mobile Quest Server; do
  python3 -B Scripts/trial.py "$work/$profile" --profile "$profile" --engine "$work/UE" --print-only
  python3 -B Scripts/audit.py --config "$work/$profile/Config"
done
```

With an engine installed, run `python3 -B Scripts/trial.py "$work/Off" --existing --engine /path/to/UE_5.8`. This builds the host Editor plus Development and Shipping game targets, then runs the Editor suite with NullRHI. The report must include all [required tests](Scripts/trial.py), including catalog handling, trace privacy, SDK-free Quest provider isolation and audit roots. Use `"$work/Server"` for the `MetaTrialServer` target. Both remote operations default to disabled. Configure client overlays before running UAT. Replace the trial's Entry map with a configured XR map for headset certification.

### Win64 editor and saved catalog

From the Meta plugin directory, choose a fresh, short path outside the framework checkout. The offline validator needs Python 3.11+, Clang with the Windows toolchain, and .NET 8 for `--rules`. The editor trial uses the installed UE 5.8 toolchain.

```powershell
python -B Scripts/validate.py --rules --cxx clang++
python -B Scripts/trial.py D:\Trials\Meta58 --engine "C:\Program Files\Epic Games\UE_5.8" --editor-only --catalog-audit --with-providers
```

`--editor-only` omits game and server builds. `--with-providers` adds Discord, Firebase and PlayFab from adjacent plugin folders to the Off profile and copies both [identity examples](Resources/Identity/README.md) into the trial game module. The runner checks the offline test names in that snapshot, including Foundation platform tests. It excludes the Firebase emulator and live groups. Omit this option to test Meta and Foundation alone.

`--catalog-audit` saves a synthetic [catalog](Tests/Trial/MetaTrialCatalog.cpp) under `/Game/MetaTrialCatalog` and checks queued writes across accounts. A second editor process runs `EFAssetAudit -Providers -RequireComplete` with a process-only catalog setting. The report must identify the saved asset as a root from the Meta provider with no coverage gaps. Inspect `Saved/MetaReport/index.json` and `Saved/MetaReport/catalog.json` in the trial. Existing fixtures and reports are preserved. This checks saved editor metadata. Cooked packages and Quest hardware need separate tests.

### Device packaging

Run the following from distinct generated trial directories. Configure packaging format, signing and distribution settings in the project first. Use `RunUAT.bat` on Windows. Run Mobile → Quest → Mobile and retain each receipt, manifest, package hash, audit output and device log separately.

```sh
"$UE/Engine/Build/BatchFiles/RunUAT.sh" BuildCookRun -project="$PWD/MetaTrial.uproject" -target=MetaTrial -platform=Android -customconfig=MetaPhone -clientconfig=Development -build -cook -stage -pak -package -archive -archivedirectory="$PWD/Artifacts/Phone"
"$UE/Engine/Build/BatchFiles/RunUAT.sh" BuildCookRun -project="$PWD/MetaTrial.uproject" -target=MetaTrial -platform=Android -customconfig=MetaQuest -clientconfig=Development -build -cook -stage -pak -package -archive -archivedirectory="$PWD/Artifacts/Quest"
```

On macOS use the phone target, `-platform=IOS` and a configured provisioning profile. Repeat with Shipping and development-only options disabled. For deployed Development smoke checks, `Extended.Meta.Smoke quest` prints only readiness bits. In an authorized test app, `Extended.Meta.Smoke tutorial` records one test tutorial after explicit permission. It sends through Foundation to all active sinks. Keep production destinations disabled. Confirm actual receipt separately.

### Artifact checks

```sh
python3 Scripts/audit.py --config /path/to/Game/Config
python3 Scripts/audit.py --profile Mobile --artifact phone.aab --bundletool /path/to/bundletool.jar --package com.example.game
python3 Scripts/audit.py --profile Quest --artifact headset.apk --package com.example.quest
python3 Scripts/audit.py --profile Mobile --artifact game.ipa --package com.example.game --app-id 123 --callbacks
```

The Android checks use Android SDK `apkanalyzer` for APKs and Java with bundletool for AABs. Scan original config as well as the final artifact. Archive checks cover visible strings, manifests and expected native components. Encrypted or compressed inner containers need inspection before packing. Verify code signing, permissions, callback delivery, privacy manifests and dashboard configuration manually. No script grants publishing access or signs a release.

For CI, run the config audit locally in the build job before packaging. Keep configs and signing keys private. The reusable workflow accepts a same-run artifact containing one trusted release package in its root. Pass `artifact_name`, `profile` and `package`, plus `app_id` for Facebook iOS and `callbacks: true` for iOS Login or Sharing. In a consuming repository, copy the workflow and adjust the checkout paths to match the project. The AAB step verifies Google's [bundletool 1.18.3](https://github.com/google/bundletool/releases/tag/1.18.3) digest. Manual dispatch runs the offline tests only.

## Release checks

Use separate test apps and redact the results. The [desktop tests](../Tests/IntegratedVerification.md#provider-checks) and [saved catalog audit](#win64-editor-and-saved-catalog) cover the SDK-free editor. The following checks remain open.

| Target | Verify before release |
|---|---|
| Editor, game and dedicated server | Run two simultaneous PIE instances and a consuming Blueprint graph. Check plugin disablement. Build Development and Shipping game and server targets, then run the [Development Server HTTP mock](Resources/Server/README.md#checks). |
| [Android and iOS](Resources/Mobile/README.md) | Inspect signed packages for merged permissions, shrinker rules, embedded frameworks and target IDs. Test native callbacks including an interrupted login. Measure pre-consent traffic and check for queued events after offline revocation, restart and reconnect. |
| [Quest](Resources/Quest/README.md#cooked-builds-and-device-checks) | Time entitlement from process launch, including splash time. Verify access, account switches, cold catalog loading and cancellation, store readback, invitations and purchase recovery on hardware. |
| [Identity](Resources/Identity/README.md) and [trusted services](Resources/Server/README.md#checks) | Check provider redirects and guest recovery. Test sandbox receipts and confirm conversions in Events Manager. Verify trusted sessions, retention and operator recovery. The sample identity cache is single-process and the SQLite ledger uses single-host locks. |
| Distribution | Review vendor redistribution terms and check store approvals for each app. Ads are test-only and XR support is diagnostic. Subscription management, automatic account linking and sending the same conversion through both SDK and server are outside this integration. Keep Quest identities and purchases out of mobile marketing. |

## Operations and rollback

- For a missing SDK, check the exact target, custom config, native dependency installation and receipts. For an inactive sink, inspect Foundation consent, disabled sinks and the current account's measurement decision.
- For failed ownership, check channel mapping, signing, the initialization callback, age policy and Data Use Checkup. A zero user ID blocks access. Never substitute the Local provider for ownership.
- When upgrading, check upstream licenses and release notes, record new artifact digests, re-run the source and SDK tests, build clean targets and repeat the device matrix. Keep the previous signed build available for an approved rollback. Do not reprocess previous purchases.
- To remove an integration, disable its switch and rebuild. To return to Off, clear the variant and disable the platform dependency. Remove referencing Blueprint nodes and module dependencies before disabling the entire plugin. Confirm the game's original Foundation routes still work.

No vendor SDK binaries are redistributed.
