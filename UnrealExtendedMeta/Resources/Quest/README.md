# Meta Quest standalone

This adapter uses one Extended plugin and Meta's external [UE5 Platform SDK](https://developers.meta.com/vr/downloads/package/unreal-5-platform-sdk-plugin/). The candidate is UE 5.8.0 with Platform 210.0. Stock engine compilation, the signed APK, entitlement timing and store review still need device evidence. This profile targets immersive Android ARM64. Quest Link and PC VR have separate app IDs and are outside this profile.

## Configure a test project

The December 2026 review recorded target API 34 and recommended minimum API 32 for immersive Android builds. Recheck [Meta's release manifest requirements](https://developers.meta.com/vr/resources/publish-mobile-manifest/) for the app and release channel before packaging.

1. Create a Horizon app, complete age self-certification and upload a signed APK to a private release channel to establish the app ID and package mapping. Add the headset accounts to the channel. Configure both a simple achievement and a leaderboard with **client writes** enabled. Test using an authorized regular account as well as a test user.
2. Request the [Data Use Checkup](https://developers.meta.com/vr/resources/publish-data-use/) grants for the chosen features. Check User ID and User Profile for the plugin, Deep Linking for achievements and destinations, Followers for friend boards, Invites for the panel, User Age Group for Mixed Ages, and IAP/DLC for commerce and server ownership checks. Apps primarily for children under 13 cannot use features requiring these grants. Mixed Ages mode restricts all account operations to verified adults in this implementation. A failed, unknown, child or teen result leaves them closed.
3. Download `Unreal5PlatformSDKPlugin.210.0.zip` from Meta, review the Oculus SDK terms, and verify the candidate with the command below. Use GNU readelf or pass `--readelf /path/to/llvm-readelf`. This verifies the archive digest, descriptor, C API declarations and ARM64 exports. It cannot verify UBT, linking or device behavior.
4. Install one copy per [Meta's setup guide](https://developers.meta.com/vr/documentation/unreal/ps-setup/). The standalone archive places `OculusPlatform.uplugin` under `MetaXRPlatform`. Avoid another copy from an engine fork or integration bundle. Keep this SDK and its credentials out of source control. Review bundled engine telemetry separately.
5. In a dedicated Android Game target set `CustomConfig = "MetaQuest";` and `EnablePlugins.Add("OculusPlatform");`. Disable the vendor plugin on other Android targets. Leave any competing OnlineSubsystemOculus message handling disabled. Only `UOvrPlatformSubsystem` may initialize and pump the service. Exclude mobile measurement services.

```sh
python3 UnrealExtendedMeta/Resources/Quest/check_sdk.py /path/to/Unreal5PlatformSDKPlugin.210.0.zip --cxx g++
```

[The checker](check_sdk.py) pins the reviewed archive to SHA-256 `618fb52cbcba2a7b89167ff1247e259d40a7b7783528726ecd800282df6e66b5` and verifies descriptor version `1.210.0` for UE `5.8.0`. The descriptor declares `OVRPlatform`, `OVRPlatformEngineTelemetry` and a dependency on `OnlineSubsystemUtils`. Inspect the staged ARM64 loader `libovrplatformloader.so` in the Quest package and check that it is absent from the phone package.

The December 2026 Linux run matched 99 API names against headers and ARM64 exports and passed 132 C++ assertions using local fixtures. Device startup and native responses still require a signed build.

The optional `--cxx` argument requires a host C++17 compiler. It compiles the API assertions against the local SDK headers and runs the same identity, age, callback and group membership checks used in the adapter with simulated platform responses. It never loads a headset library or sends requests. For just the portable account, callback and lobby guards, run the following from the repository root without the SDK.

```sh
g++ -std=c++17 -Wall -Wextra -Werror UnrealExtendedMeta/Resources/Quest/quest_guard_tests.cpp -o /tmp/quest_guard_tests
/tmp/quest_guard_tests
```

Place this in the host project's `Config/Custom/MetaQuest/DefaultEngine.ini`. Replace the app ID and each API name. Remove any feature lists that have no approvals. Verify the final staged config and retest Android manifest rules for the submission date.

```ini
[/Script/ExtendedMeta.EMetaSettings]
bXR=False
bEvents=False
bSharing=False
bLogin=False
bAds=False

[OnlineSubsystemOculus]
MobileAppId=REPLACE_WITH_APP_ID
DoAsyncInit=True

[ExtendedMeta.Quest]
bMixedAges=True
bImmersive=True
bInvites=False
bFollowers=False
+Achievements=FirstWin
+Achievements=Gems
+Achievements=Zones
+ClientAchievements=FirstWin
+ClientAchievements=Gems
+ClientAchievements=Zones
+Leaderboards=TopScores
+ClientLeaderboards=TopScores
+Destinations=Lobby
+Products=Pack10
```

The read lists and client-write lists must **both** include each writable name. Leave server-only objects off the client-write lists. Keep the dashboard authority setting authoritative. The adapter accepts identifiers of 1–128 ASCII letters, digits, underscores, dots, colons and hyphens. Match casing exactly and avoid names differing only by case. Only set `bMixedAges=False` after certifying that the experience is restricted to adults. It disables the age lookup. Invites require `bInvites=True`, a joinable lobby and a configured, deep-linkable destination.

## Startup and ownership

Platform 210.0 defaults to blocking initialization. With `DoAsyncInit=true`, starting the message pump begins initialization. Verify the callback in the launch mode you ship.

In the project's actual GameInstance Blueprint add a custom event **OvrPlatformSubsystemStarted** with a single Boolean input. Connect the Boolean to **Platform Started** in **Meta → Quest**. Do not call Start Message Pump yourself. The adapter binds notifications before starting the vendor pump on the first core tick. This named callback must run even during splash/loading screens. An absent callback, failed initialization or timeout leaves access closed.

In C++ add `ExtendedMetaQuest` and `ExtendedMeta` to the consuming module on client targets. Include `EMetaQuestLibrary.h` and `EMetaSubsystem.h`. The following members belong in the GameInstance class, or its client-only subclass when the project also has a dedicated server.

```cpp
UFUNCTION()
void OvrPlatformSubsystemStarted(bool bSuccess)
{
    UEMetaQuestLibrary::PlatformStarted(this, bSuccess);
}

void RecordFirstWin()
{
    UEMetaSubsystem* Meta = UEMetaSubsystem::Get(this);
    if (!Meta || !UEMetaQuestLibrary::GetQuestStatus(this).bAccountReady) return;
    Meta->Execute(TEXT("Quest.Unlock"), {{TEXT("Id"), TEXT("FirstWin")}},
        [](FEMetaReply Reply)
        {
            // Refresh the UI from Reply.Result, without logging user data.
        });
}
```

Bind **On State Changed** and also query **Get Quest Status** immediately in case the event already ran. Access to protected game content requires a successful entitlement result. Account operations additionally require an active nonzero user and the age policy check. Close protected content on loss of entitlement, backgrounding or account transition. The game determines whether to show a demo, retry or exit. **Quest.Retry** repeats verification after a failed check. Failed SDK initialization needs a fresh launch. Test the [entitlement](https://developers.meta.com/vr/documentation/unreal/ps-entitlement-check/) request within **10 seconds from process launch**, including Unreal load time. The internal timeout cannot prove that deadline. If the headset initially reports an unknown user and then resolves a valid user, ownership is checked again for that identity before account access opens.

In Blueprint after **Quest.Ready**, select `MetaQuest` in Foundation for achievements and leaderboards. Map the game IDs once in the Platform Catalog, call **Unlock Achievement** and **Submit Score**, then read back through **Query Achievements** and **Query Leaderboard**. Foundation can choose another available provider and replay anonymous queued writes after sign-in. For a strict destination, submit directly through the Meta request node while ready, using the case-sensitive Horizon API name or the catalog option below. Pass `ExpectedUser` for requests spanning a game account boundary. No generic store result grants access to content or purchases.

### Queued writes and account changes

Foundation 1.9 binds a queued write to its original provider and user when a supported, signed-in provider identifies the account. When a live, initialized headset reports a different user or a sign-out, the Quest adapter calls `DiscardQueuedWritesForProvider` for **MetaQuest** and the exact previous user ID. Foundation completes those callbacks with `Cancelled`. Another provider with the same user ID, another Quest account and pre-login writes without a provider or user remain untouched.

A pause, SDK failure, retry or same-account refresh alone never triggers this discard. The adapter retains the previously published account while it verifies the returning user. A zero at resume is inconclusive until a successful empty user response confirms the absence of a signed-in user. Dispatched Quest requests have separate cancellation behavior. They are invalidated on suspension or an account change so late replies cannot affect a new session. On teardown Foundation drains its own queue.

## Direct catalog writes

1. In **Project Settings → Extended Framework → Extended Platform**, assign an `UEFPlatformCatalog` asset. Add the game's achievement or leaderboard ID. Set the `MetaQuest` provider override to the exact Horizon API name if it differs. The name must be in **both** target lists for that feature. For the example below, map `WeeklyWins` to `TopScores` in the sample configuration. Include the asset in the cooked Quest build.
2. After `Quest.Ready`, use **Meta Quest Unlock From Catalog** for simple achievements or **Meta Quest Submit Catalog Score** for leaderboards. In C++ or **Meta Request**, supply `CatalogId` instead of `Id`. Use the generic node with `ExpectedUser` to enforce a specific signed-in user.
3. Inspect the `Meta.Quest.Catalog` group in Foundation's Asset Inspector. In **Dependencies**, enable **Dynamic roots** or run `UnrealEditor-Cmd Game.uproject -run=EFAssetAudit -Providers -unattended -NullRHI -RequireComplete` in a trusted project. This scans the active settings. Pass extra target-only packages with `-Roots=/Game/Data/QuestCatalog`. Check the staged build separately.

```cpp
if (UEMetaSubsystem* Meta = UEMetaSubsystem::Get(this))
{
    Meta->Execute(TEXT("Quest.SubmitScore"),
        {{TEXT("CatalogId"), TEXT("WeeklyWins")}, {TEXT("Score"), TEXT("82")}},
        [](FEMetaReply Reply) { /* Update UI using Reply.Result. */ });
}
```

Direct catalog writes never enter the generic store queue. They read the asset in project settings, independently of per-instance platform test overrides. A registered entry without a provider override uses its own ID. Unknown IDs, ambiguous mappings, conflicting input forms, failed loads and account changes prevent dispatch. Catalog loading and the native callback share one request ID and deadline. Cancellation stops pending work locally. The loader releases its lease before the native write. Native `Id` calls skip this lookup.

## Direct requests

Each operation below is prefixed with `Quest.`. Arguments and fields are strings. Boolean values use `1` and `0`. Status events contain no identity, proof, receipt or lobby payload.

| Operation | Arguments and behavior |
|---|---|
| State, Retry | State returns Initialized, Entitled, Ready and Failure. Retry starts a fresh check and reports the outcome asynchronously through Quest.Ready or Quest.Error. |
| Achievements, Unlock | Query configured definitions and progress, or unlock a simple achievement using Id or CatalogId. Rows include Id, Type, Target, Progress and Unlocked. |
| AddCount, AddFields | Use Id and a positive Count delta, or Id and a binary Bits string matching the configured width. After a timeout read progress and reconcile against game state before a further delta. Never automatically retry an increment. |
| SubmitScore, Leaderboard | Use Id or CatalogId and signed 64-bit Score. For queries use Id, Count between 1 and 100, and Range of Top, AroundUser or Friends. Friends filters mutual followers. For the next page use Id and the returned one-use Cursor. Only eight live cursors are retained. |
| SetPresence, ClearPresence, Invite | Set Destination, Lobby, optional Match and Joinable. For Foundation leave Status empty and use those property keys. Empty properties clear presence. Check Sent after the invite panel closes. It does not prove a recipient joined. |
| TakeJoin | After Quest.Join, drain the queue using this call or the **Take Quest Join** Blueprint function. Destination, Lobby and Match are untrusted. Authorize the session with your game service before travel. Update Group Presence after acceptance. Quest.Leave requests a departure only for the active destination, lobby and match. Stale leave notifications cannot close a newer lobby. Clear presence on normal leave. |
| Products, Checkout | Specify one approved Sku. Display FormattedPrice from the live product query. Use checkout only after a user action. Cancellation returns Cancelled. Subscriptions are excluded pending separate approval and renewals. |
| Purchases | Pages through durables and unconsumed purchases. AllowCached=1 requests durable-only fallback on initial service failure. Cached rows are display-only. |
| UserProof | Returns UserId, AppId and a fresh Nonce for the trusted server. Never persist or log these. |
| XR | Optional diagnostics when bXR=True. Returns the active XR system, live headset tracking and enabled plugin flags. Flags indicate configuration only. |

A resume triggers verification again. An interrupted checkout may have succeeded even if its callback was cancelled. Request **Purchases** on startup and after interruption. Send a fresh **UserProof**, Sku and opaque PurchaseId from a live row marked `ServerRequired` through your authenticated game transport to `FEMetaServer::Reconcile`. Keep **Quarantined** rows separate. The server must independently verify identity and ownership, commit an idempotent grant and consume eligible purchases. Reconcile the live purchase ID before any retry because consumption is keyed by user and SKU. Never send Quest data to advertising or mobile analytics.

## Optional XR

Start with Unreal's OpenXR tracking interfaces. Use OpenXRHandTracking for hand joints when supported. Passthrough, scene/room permissions and persistent or shared spatial anchors require device-specific capability checks, permissions and an appropriate XR integration such as Meta XR and MR Utility Kit. The optional diagnostics module path checks runtime tracking and configured plugins only. It performs no camera capture or spatial data collection. Use the [compatibility matrix](https://developers.meta.com/vr/documentation/unreal/unreal-compatibility-matrix/) and [Discover](https://github.com/oculus-samples/Unreal-Discover) before selecting an engine fork. Verify each feature on hardware before extending the adapter.

## Release checks

### SDK-free editor checks

The [Win64 trial](../../README.md#win64-editor-and-saved-catalog) ran on UE 5.8.4 on 2026-12-30 with the Off profile. Keep the editor automation report and the separate saved-asset audit together.

- [x] Run `UnrealExtendedMeta.Runtime.Catalog` and `UnrealExtendedMeta.Editor.CatalogAudit`. The runtime fixture used a resident catalog and a test bridge. It checked cancellation and completion with zero pending requests, active leases and held paths. The separate `EFAssetAudit -Providers -RequireComplete` run reported `/Game/MetaTrialCatalog` as a referenced Meta root with zero gaps.
- [x] Run `UnrealExtendedMeta.Quest.InputBoundaries` alongside `ExtendedFoundation.Platform.QueuedWriteAccounts`. Foundation exercised anonymous writes, two test stores with matching user IDs, account changes and provider-specific cancellation. The Quest input test covered score parsing, session identifiers and delivery of a queued invitation only to its owner.
- [x] Build an SDK-free Win64 project separate from the game. In `UnrealExtendedMeta.Quest.NoSdkRegistration`, a live game instance initialized Foundation without creating a Quest subsystem or registering a `MetaQuest` store. The generated Quest module definitions set both `WITH_EMETA_QUEST` and `WITH_EMETA_QUEST_XR` to zero.

The five filters above passed together with zero errors or warnings. [InputBoundaries](../../Source/ExtendedMetaQuest/Private/Tests/EMetaQuestTests.cpp) also drove the production queue owner through an unknown user on resume, the same user returning, a different user appearing during revalidation and a confirmed sign-out. The guard identified the departing account once. Foundation's queue ran separately. The native SDK lifecycle callbacks still require a headset.

### Cooked builds and device checks

- [ ] Test a cold catalog load in a cooked build, cancel during loading, change accounts, verify store readback and confirm no lingering leases.
- [ ] Check mixed-provider and anonymous writes on a headset during a same-user suspend/resume and a user switch while suspended. Only writes for the departing Quest account should receive cancellation.
- [ ] Verify signed Android ARM64 launch, channel entitlement success and denial, offline start, stalled initialization and retry. Inspect merged manifest and packaged loader. Confirm phone app IDs, ad permissions and login providers are absent.
- [ ] Confirm zero user, missing grants, restricted ages, account changes and late completions leave protected operations closed. Check a Foundation fallback provider and conflicting catalogs.
- [ ] Exercise each achievement type, rejected server-only writes, interrupted increment, 64-bit scores, partial user fields, ties and bounded pages.
- [ ] Test cold and warm invites, duplicate joins, declined invites, full lobbies, invalid destinations and account changes on two headsets.
- [ ] Test sandbox checkout, cancellation, restoration, interrupted consumption, repurchase of the same SKU, shared entitlements, refunds and revocation.
- [ ] Compare XR off/on packages. Test denied permissions, missing hardware, tracking loss and recovery. Record engine, device OS, SDK versions, timings and redacted outcomes.
- [ ] Before changing SDKs, recheck the plugin descriptor, startup callback, message ownership and symbols. Rebuild from isolated staging directories. Roll back to the verified archive and matching config if any gate fails.

## XR scope

The platform plugin handles store services. Rendering and input stay with Unreal and whichever XR runtime the project enables. [Meta's compatibility guide](https://developers.meta.com/vr/documentation/unreal/unreal-compatibility-matrix/) describes differences across the Epic build and the vendor fork.

| Need | First integration to evaluate | Remaining verification |
|---|---|---|
| Headset tracking | `Quest.XR` with `bXR=True` and Unreal's active XR system | Device loss and resume |
| Hand joints and gestures | OpenXR hand tracking or the chosen Meta XR input implementation | Required extensions, confidence, controller fallback |
| Passthrough | Vendor passthrough layer in the project's existing XR stack | Unsupported device, layer order and visibility |
| Scene data | Vendor scene or room APIs | Permission denial, missing scene and recapture |
| Spatial anchors | Vendor anchor storage and sharing APIs | Persistence, failed localization, ownership and user changes |

Only the first row has a runtime query here. The remaining rows require an approved engine and hardware combination. No scene capture, sensor permissions or anchor storage are added to a platform-only build.
