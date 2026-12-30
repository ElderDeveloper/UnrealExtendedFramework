# Server integration

`ExtendedMetaServer` is a dedicated Unreal server client for the private HTTPS service in this directory. Python 3.11+ on Linux, SQLite, and a secure WSGI host are required for this reference deployment. The Unreal client uses Foundation HTTP. Neither component belongs in a game package.

## Build and provision

Add `ExtendedMetaServer` to the consuming module's private dependencies only for `Target.Type == TargetType.Server`. Enable only the operations required by that server in its Engine config before rebuilding. Both flags default to false.

```ini
[/Script/ExtendedMeta.EMetaSettings]
bVerifyPurchases=True
bConversions=True
```

Deploy `meta_service:create_app()` behind a private TLS endpoint with an authenticated service network. Terminate HTTPS in a trusted host that sets `wsgi.url_scheme=https`. Reject direct client access, untrusted forwarded headers, redirects, and oversized bodies. Disable payload, header, query, and exception-local logging at every layer. Use separate workers to process revocations even during an event retry. Require synchronized clocks. Limit inbound body size to 8 KiB and impose request deadlines and per-player limits at the authenticated game gateway.

Set `EMETA_DATABASE` to an absolute path on durable local Linux storage. Use a private directory with restrictive permissions, encrypted backups, and one environment per database. Workers must share the same database and local advisory locks. For horizontal scaling replace the SQLite transactions and file locks with a transactional shared store and distributed coordination. This sample deliberately bounds throughput to 60 requests per route per minute. A lock conflict returns 409.

Use a secret manager to inject distinct random service keys of 32–256 printable ASCII characters without spaces. Never store credentials in project files. The Unreal server needs `EMETA_BACKEND_ORIGIN` in the form `https://host.example` plus only its authorized route keys. Use the same service key at the corresponding WSGI route. Vendor credentials stay exclusively with the WSGI process. Separate deployments for commerce and conversions are supported.

| Route | Service credential | Unreal API | Enabled on the WSGI service |
|---|---|---|---|
| `POST /v1/quest/reconcile` | `EMETA_COMMERCE_KEY` | `FEMetaServer::Reconcile` | `EMETA_VERIFY_PURCHASES=1` |
| `POST /v1/mobile/decision` | `EMETA_DECISION_KEY` | `FEMetaServer::SetDecision` | `EMETA_CONVERSIONS=1` |
| `POST /v1/mobile/event` | `EMETA_EVENTS_KEY` | `FEMetaServer::Submit` | `EMETA_CONVERSIONS=1` |

The service requires a bearer credential, a fresh lowercase hyphenated UUID in `X-Request-Id`, Unix seconds in `X-Timestamp` within 60 seconds, and an exact JSON body. The Unreal client generates the headers. It never automatically retries. A timeout or local cancellation does not undo remote work. The response contains only a static `state` string. Keep a call handle if cancellation is needed. Call on the game thread and guard player callbacks against account changes.

## Horizon fulfillment

Provision the WSGI process with `EMETA_QUEST_APP`, `EMETA_QUEST_SECRET`, and `EMETA_PRODUCTS`. The last is a trusted JSON catalog, for example `{"Hat":{"kind":"durable","units":1},"Gems":{"kind":"consumable","units":50}}`. Limit the catalog to approved products. Subscription handling is excluded.

```cpp
#include "EMetaServer.h"

FEMetaServerCall Call = FEMetaServer::Reconcile(UserId, FreshNonce, Sku, PurchaseId,
    [](const FEFResult& Result, EMetaServerState State)
    {
        // Refresh authoritative inventory on success. Never grant locally.
        // Review and Revoked are explicit non-success states.
    });
```

The exact fields are `user_id`, `nonce`, `sku`, and `purchase_id`, all strings. Authenticate the player and bind the Horizon identity to the current session before invoking commerce. Require fresh [user proof](https://developers.meta.com/vr/documentation/unreal/ps-ownership/) for each attempt. The backend validates the proof, checks base app [entitlement](https://developers.meta.com/vr/documentation/unreal/ps-entitlement-check/), and pages [viewer purchases](https://developers.meta.com/vr/documentation/unreal/ps-iap-s2s/) on the fixed Horizon origin. Configure the required dashboard grants. Never treat a server check as a substitute for the startup client check.

A transaction records the credit once per app and opaque purchase ID. For consumables it also records the consume intent atomically. Units become spendable only after confirmation. A pending, interrupted or operator-reopened consumable contributes zero units. The service rejects missing, zero, ambiguous, mismatched, or expired purchases. It serializes requests per user and SKU. Use `Quest.inventory(verified_user, sku)` inside the trusted inventory service after current entitlement succeeds. This returns credited units. A game's spending ledger, economy rules and account adapters remain application-specific. Do not post a second grant transaction on successful callbacks.

A timeout during consume leaves the existing credit in review. A crashed worker can also leave a `consuming` row. Both block automatic retries because the vendor consumes by user and SKU. Reconcile purchase lists with a fresh proof and independent vendor records. An authorized operator may call the local-only `Quest.resolve(user, sku, purchase_id, state)` to mark confirmed consumption as `consumed`, a verified refund as `revoked`, or a confirmed unconsumed pending purchase as `granted` before a fresh reconciliation. Recheck the same ID before retrying. Review missing purchases manually when the reason is uncertain. Durable grants expire by timestamp, and reconciling a previously owned durable absent from a complete current list revokes access. Schedule reconciliation on reconnect. Operators must provide refund evidence and a recovery policy for spent items. No automatic refund webhook is assumed.

## App conversions

Set `EMETA_MOBILE_APP`, `EMETA_DATASET`, `EMETA_GRAPH_VERSION` (the supported `vN.0` for your account), `EMETA_GRAPH_TOKEN`, and `EMETA_MOBILE_PACKAGES` such as `{"i2":"com.example.phone","a2":"com.example.phone"}`. Require the [dataset to be linked to this one mobile app](https://developers.facebook.com/documentation/ads-commerce/conversions-api/app-events). Use `EMETA_TEST_EVENT_CODE` for testing. Live delivery requires removing that code and explicitly setting `EMETA_ALLOW_PRODUCTION=1`.

1. The trusted consent service sets `app_id`, `anon_id` (the first-party install UUID), a strictly increasing integer `revision`, and boolean `authorized`. Authorize only after all applicable checks including age, region, consent, and tracking permission. Revoke immediately on any change. Stop event submission until synchronized. If a reply is lost, retry the identical decision and revision with a fresh request ID. The original cutoff is preserved. A conflicting decision at the same revision is rejected.
2. Submit only a confirmed server-owned `CompleteRegistration` or `Purchase` from this mobile app. Exclude matching client SDK events, installs, Quest inputs, raw profiles and ad identifiers. Use the current app, installation, revision, stable opaque event UUID, server event timestamp in whole Unix seconds, `a2` or `i2`, numeric OS version and verified tracking permission. Purchases require integer cents and USD, EUR, GBP, CAD or AUD. The service constructs `action_source=app` and all 16 ordered device slots. Unused optional positions remain empty.
3. The server rejects events at or before the grant second, older than 24 hours, or missing affirmative tracking authorization. Only temporary errors receive retries, up to three total attempts, with a fresh permission check. Revocation cannot recall in-flight deliveries. An acknowledged event remains deduplicated for 48 hours. Duplicate IDs with altered inputs fail. A successful vendor response confirms receipt. Attribution and cross-channel deduplication require separate dashboard evidence.

Use the dedicated server API in [EMetaServer.h](../../Source/ExtendedMetaServer/Public/EMetaServer.h). The server stores request IDs for three minutes, nonce digests for one day and event fingerprints for two days, pruned on subsequent use. Grant records and consent revisions need an application retention and deletion policy before deployment. No mobile payloads or credentials are stored in the database.

## Checks

Run `python3 -B -m unittest -v` in this directory for the offline suite. On Windows the local tests use a nonblocking byte-range lock. The Linux deployment keeps its existing `flock` behavior. Run `Automation RunTests UnrealExtendedMeta.Server` in a Development Server built with development automation tests to exercise Foundation's scoped HTTP mock. Keep that process isolated.

The following opt-in checks send real network requests. Use only a dedicated test app and test user, inject `EMETA_SANDBOX_ONLY=DEDICATED_TEST_APP`, and leave production delivery disabled. Both use a temporary ledger.

- For `python3 -B sandbox_check.py commerce`, provide the Quest app and secret plus `EMETA_SANDBOX_DURABLE_SKU`, `EMETA_SANDBOX_USER`, `EMETA_SANDBOX_RECEIPT`, and two fresh proofs in `EMETA_SANDBOX_PROOF` and `EMETA_SANDBOX_SECOND_PROOF`. This checks a valid durable, replay rejection and a mismatched purchase ID. It never consumes anything.
- For `python3 -B sandbox_check.py conversion`, provide mobile app, dataset, version, Graph credential, test event code and a test device's `EMETA_SANDBOX_INSTALL`, `EMETA_SANDBOX_PLATFORM`, `EMETA_SANDBOX_PACKAGE`, and `EMETA_SANDBOX_OS_VERSION`. Require `EMETA_SANDBOX_PERMISSION=AUTHORIZED` for this test install. Confirm the test registration once in Events Manager.

Do not ship this directory with the client. Inspect plugin distribution archives, packaged manifests and staged resources independently.
