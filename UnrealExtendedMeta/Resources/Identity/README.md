# Optional Facebook sign-in and account linking

Copy the selected files into your **game module's Private directory**. These examples have no effect inside the plugin. Enable the matching backend plugin in your project.

- Both examples need `EMetaFacebookInput.h`, `ExtendedMeta`, `ExtendedFoundation`, `Core`, `CoreUObject` and `Engine`.
- Firebase uses `EMetaFirebaseExample.h` and optionally `EMetaFirebaseExampleTests.cpp`. Link `ExtendedFirebase` and `ExtendedFirebaseShared`.
- PlayFab uses `EMetaPlayFabExample.h` and `EMetaPlayFabExample.cpp`. Link `UnrealExtendedPlayFab`, `Json`, `HTTP` and `DeveloperSettings`. Regenerate project files to discover the example subsystem.

Use a phone target with Login enabled. Configure the provider for the same Facebook app in the relevant backend dashboard. Use a separate Facebook app per PlayFab title. Developer secrets stay on trusted services. Select one account backend per action.

## Credential handling

Call `UEMetaSubsystem::Execute(TEXT("Mobile.Login"), Args, Callback)` from a user action. Use `Tracking=Limited` on supported iOS builds or an explicitly permitted classic flow. Retain the request ID for cancellation. Verify the reply belongs to the original pending account action. The system returns credentials only to that callback.

| Reply | Firebase credential | PlayFab field |
|---|---|---|
| Classic | Provider `facebook.com` with OAuth access token | `AccessToken` |
| Limited Login | Provider `facebook.com` with OIDC ID token and original raw nonce | `AuthenticationToken` |

`EMetaFacebook::Valid` checks input shape only. Require provider verification before trusting an identity. For Limited Login validate the signature, issuer, app audience, expiry and nonce binding using a trusted verifier and the correct login attempt. The iOS bridge passes the SHA-256 digest of the raw nonce to the SDK. Firebase receives the original nonce. PlayFab exposes no raw nonce field. When verifying an attempt on your own backend, retain a one-time challenge there and bind it to the authenticated user session. Disable any flow whose verifier cannot establish the required binding. Never treat the OIDC token as a Graph access token. Never send raw credentials to logs, analytics, gameplay messages or persistent storage.

## Example calls

Capture the chosen backend's existing account state **before** opening the dialog. Pass the fresh successful reply to one of these game-thread helpers after checking your pending action. The examples use an explicit Link intent for a guest who has confirmed the upgrade.

```cpp
// Firebase. Save Auth->GetSessionGeneration() before Mobile.Login.
EMetaFacebook::Firebase(Auth, GenerationBeforeDialog, EMetaFacebook::EIntent::Link, Reply,
    [](const FEFResult& Result) { /* Refresh the current user's profile on success. */ });

// PlayFab. Get the subsystem with GameInstance->GetSubsystem<UEMetaPlayFabExample>().
// Capture Bridge->GetSessionGeneration() and Bridge->GetSessionTicket()
// before Mobile.Login. Keep both only in memory.
Bridge->Authenticate(GenerationBeforeDialog, TicketBeforeDialog, EMetaFacebook::EIntent::Link, Reply,
    [](const FEFResult& Result) { /* Keep the same guest on a conflict. */ });
```

For an explicitly signed-out account choose `EIntent::SignIn`. PlayFab sign-in uses `CreateAccount=false`. A first-time player can link the new identity to an authenticated guest. Firebase may create a new Firebase user on sign-in. Obtain permission before starting that flow.

Use one in-flight identity transition. Guard callbacks with weak references and account generation. Cancel pending Meta and PlayFab calls before changing accounts, destroying the host or logging out. A remote link may have succeeded after a local cancellation. Refresh the account before offering another attempt. Clear the old guest only after reading back the intended identity and confirming saved progress. Never force a link, silently sign into another account after a conflict, infer a link by email or identifier, or link Horizon identities.

## Integration limits

- [Firebase](https://firebase.google.com/docs/auth/ios/facebook-login) uses `UEFBAuthSubsystem::SignInWithCredential` or `LinkWithCredential`. The existing native and REST implementations handle generic identity credentials differently. Validate both token forms against the chosen backend. Fail closed on unsupported credentials. Host code owns teardown and timeout handling for Firebase callbacks.
- [PlayFab sign-in](https://learn.microsoft.com/en-us/rest/api/playfab/client/authentication/login-with-facebook?view=playfab-rest) and [linking](https://learn.microsoft.com/en-us/rest/api/playfab/client/account-management/link-facebook-account?view=playfab-rest) use Foundation HTTP against the title's fixed PlayFab origin. The example installs a verified login result via the existing protected `UEPFSubsystem::SetSharedAuthContext`. It does not populate private `UEPFAuthSubsystem` profile caches, broadcast that subsystem's login events, or start its refresh timer. Consumers must observe the example completion, use shared session accessors on the bridge, and request fresh credentials for reauthentication. Disable concurrent automatic login and reauthentication. Each game instance supports one active PlayFab player. The example checks the session generation so signing out also cancels a late response when the session ticket was empty.
- Run `Automation RunTests UnrealExtendedMeta.Example` after copying the chosen examples, or use the [desktop trial](../../README.md#win64-editor-and-saved-catalog) with `--with-providers`. The tests cover request shape, collision handling and PlayFab logout during a dialog or before a mocked reply. If updating the PlayFab sample, add the generation argument to each call. An empty ticket alone cannot detect logout while a sign-in dialog is open. Test guest recovery, cancellation, revocation, stale callbacks and account conflicts on a configured test title before enabling any flow. No deployed identity provider has been verified here.

## Optional trusted-host verifier

Use [facebook_verifier.py](facebook_verifier.py) on a trusted Python 3.10+ service if the game owns its own account system. It supplies verification functions only. Keep it outside game packages. From this directory in a dedicated virtual environment run

```sh
python -m pip install -r requirements.txt
python -B -m unittest -v test_facebook_verifier
```

Create one long-lived instance per app. Supply the app access token from a server secret manager for classic login. A Limited Login-only deployment can omit that credential.

```python
from facebook_verifier import FacebookVerifier, Rejected

verifier = FacebookVerifier(app_id, app_access_token)

# Start on the trusted host before presenting the mobile dialog.
challenge = verifier.begin(server_binding, "AuthenticationToken")

# Complete on the same server with the current session and returned token.
try:
    facebook_subject = verifier.verify(current_server_binding, returned_attempt, returned_token)
except Rejected:
    # Return a generic denial. A retry requires a new challenge.
    raise
```

1. Derive a stable, opaque binding from the server-managed pre-login or guest session, account generation and requested action. Never trust a client-supplied account or binding. Protect both routes with TLS, request limits, session authentication and CSRF defenses where applicable. Recheck the same session, destination account and explicit link intent after verification and before writing account state.
2. For Limited Login, send the challenge's `attempt` and `raw_nonce` only to the initiating session. Call `Mobile.Login` with `Tracking=Limited` and `RawNonce` set to the supplied 64 lowercase hex characters. The iOS bridge passes the SHA-256 digest to Facebook. Return only the attempt ID and the fresh `Token` from the matching callback. The verifier uses the expected digest stored before login. It follows [Meta's validation guidance](https://developers.facebook.com/documentation/facebook-login/ios/limited-login/token/validating), the [documented key endpoint](https://developers.facebook.com/documentation/facebook-login/ios/limited-login/token) and [discovery metadata](https://limited.facebook.com/.well-known/openid-configuration/). PyJWT verifies RS256, issuer `https://www.facebook.com`, exact app audience and time claims. It never chooses a URL from the token.
3. For classic login begin with `AccessToken`, send only `attempt`, and call `Mobile.Login` with `Tracking=Classic`. The server uses [Graph v27.0 debug_token](https://developers.facebook.com/docs/graph-api/reference/debug_token/) with its app bearer credential. It requires a valid app-matched user, future token and data access expiry, and rejects impersonated profiles. This strict example rejects incomplete responses. A classic token is a reusable bearer credential. The one-time attempt binds the request to the session but does not make a stolen bearer token safe.
4. Cancel abandoned challenges with `verifier.cancel(server_binding)`. Attempts expire after 180 seconds. Starting a new one supersedes the last pending challenge for the same binding. A matching submission consumes its challenge even on failure. Use a shared atomic store with expiry across workers or replicas. The in-memory sample supports one process and at most 1,024 pending sessions.
5. Use only the returned subject scoped to the configured Facebook app. Do not infer ownership of another identity, issue a session without checking conflicts, or grant gameplay rewards from that value. Disable logging of credentials, request URLs, headers, query strings, exception locals and request bodies. Graph carries the inspected token in its query string. Revalidate Graph version, permissions and key rotation with a configured test app before deployment.

The offline suite uses injected transports and ephemeral keys. It makes no calls with real credentials. Live revocation, callback delivery, service routing, account recovery and production rate limits require separate validation.
