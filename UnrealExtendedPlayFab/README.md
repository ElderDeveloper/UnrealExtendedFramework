# Unreal Extended PlayFab

PlayFab client integration: one game instance subsystem per PlayFab area (auth, player data, stats,
leaderboards, inventory, analytics, ...) with matching async Blueprint nodes. Settings live under
**Project Settings → Extended Framework → Extended PlayFab** (`UEPFSettings`).

## Session lifetime

Each game instance owns a PlayFab session. Logging out in one PIE instance leaves the other
instances signed in. Logout clears reusable login credentials and stops automatic refresh.
A pending provider reply, registration or login cannot restore that session. The registered
credential provider remains available for an explicit sign-in.

Authenticated requests keep their original account through the rate limiter, HTTP callbacks
and retries. A different player or entity, or logout followed by a new login, cancels stale
requests with `Cancelled` when they next run. A fresh token for the same player and entity
can resume a rejected request. Account changes clear player caches, stop message and
matchmaking polling, and discard the PlayFab analytics sink's old retry batches. Cancelled
requests return empty arrays even when another player has already populated the cache. Already submitted HTTP requests can still take
effect on the original account.

## Platform layer

`UEPFPlatformProvider` registers PlayFab as the `PlayFab` provider of the foundation's platform layer
(`UEFPlatformSubsystem`), so game code that calls `UpdateStat`, `SubmitScore` or `QueryLeaderboard`
reaches PlayFab when the Extended Platform settings route those features to it.

| Platform call | PlayFab |
|:--|:--|
| `UpdateStats` | `UEPFStatsSubsystem::UpdateStats` → `/Statistic/UpdateStatistics` |
| `QueryStats` | `UEPFStatsSubsystem::GetStats` (`GetAllStats` for no ids) → `/Statistic/GetStatistics` |
| `SubmitScore` | updates the statistic named by the leaderboard's provider id |
| `QueryLeaderboard` Top / AroundUser / Friends | `UEPFLeaderboardSubsystem::GetLeaderboard` / `GetLeaderboardAroundPlayer` / `GetFriendsLeaderboard` |
| `GetLocalUser` | PlayFabId and display name from the last login |
| Achievements, cloud storage, presence | not served: `SupportsFeature` is false, so the Local provider can take them |

- Available while the player is logged in with an entity token (Progression APIs are entity APIs).
- Statistics are 32-bit: values are clamped. `Set` and `Increment` both report the value and PlayFab
  applies the statistic's aggregation, so a stat updated with `Increment` must use **Sum** in Game
  Manager. In one batch, repeated increments of a stat are added together first.
- Leaderboard entries' `UserId` is the `title_player_account` entity id, which is what PlayFab
  leaderboards report; `GetLocalUser` reports the PlayFabId.
- PlayFab's `*NotFound` errors arrive as `NotFound`, a missing session as `NotSignedIn`. A call PlayFab
  has not answered within **Platform Call Timeout** (30 s) answers `TimedOut`.
- Cloud storage stays off because `UEPFEntityFilesSubsystem` stores entity *objects* (small JSON
  values), not entity files.
- Turn the provider off with **Enable Platform Provider**.

### Writes and retries

Each statistics update gets a transaction ID, including a score submitted through the platform
layer. To supply your own stable ID, pass it to the PlayFab Stats subsystem's
`UpdateStat` or `UpdateStats` method. Reserve each ID for one logical update. A replay after explicit authentication rejection
uses the same ID and payload.

The HTTP layer automatically retries known reads after connection failures, rate limits or server
errors. For writes it returns the failure to the caller. A timeout may mean the server already
applied an increment. Check the authoritative statistic before submitting another change.
A new platform call generates a new transaction ID. Expired platform calls cannot send a queued
write or replay it later.

## Inbox and matchmaking

From Foundation 1.16, `Extended.PlayFab.NewMessagesAvailable` carries the unread count when a poll
finds more unread messages. The inbox keeps content, senders and message IDs local.

From Foundation 1.18, `Extended.Platform.MatchFound` identifies `PlayFab` when a ticket matches.
The provider remembers the latest 64 matched tickets per signed-in session to suppress repeated
polls. Use the matchmaking subsystem for ticket and connection details.

## Auto Analytics

The PlayFab plugin keeps startup events in memory until the first login of that game instance.
Once it knows the player, it stores pending offline events in a separate file per title and
PlayFab ID under `Saved/EPF/Analytics/`. Existing `Saved/EPF/AnalyticsQueue.json` files have
no account binding and are left untouched. A logout event is sent on a best-effort basis with
the departing token. Events collected between logout and the next sign-in are discarded.

With Foundation 1.16 or newer, automatic login tracking listens for
`Extended.PlayFab.SessionChanged`. When Foundation forwards this channel to the PlayFab sink,
the forwarded event owns the login. Otherwise Auto Analytics sends one `player_login` per
account session. Refreshing the same player's token adds no login. Login telemetry omits
the PlayFab ID. Travel, network failure and player connection hooks follow the owning game
instance and omit travel options, error strings and controller names.

## Analytics sink

With **Send Analytics Events** on (the default) and a Title ID set, `UEPFAnalyticsSinkSubsystem` adds
a `PlayFab` sink to each game instance's `UEFAnalyticsSubsystem`. Events recorded there (Record Event,
forwarded message channels, session events) go to PlayFab as telemetry through
`UEPFAnalyticsSubsystem::WriteEvents`, up to 200 per request.

- The sink is ready once the player is logged in; until then the analytics subsystem holds the events.
- Names are cut down to what PlayFab accepts: letters, digits and underscores, at most 64 characters
  (`Game.Combat.EnemyKilled` → `Game_Combat_EnemyKilled`); the original name is sent as `original_name`
  when it changed.
- Attributes become the payload's `properties`, next to `session_id`, `sequence` and `user_id`.
  `event_source` is `extended`, which tells these events apart from Auto Analytics (`auto`) and
  `LogEvent` (`manual`).
- A batch that fails with a retryable error is sent again after a growing delay (5 s to 5 min), with
  at most 1000 events held; other failures drop the batch. Nothing is written to disk.
- Each Foundation event keeps its session and sequence as the PlayFab `OriginalId` across retries.
  Send a given action through Foundation once. A separate `WriteEvents` call creates another event.
- With Foundation 1.16, switching PlayFab accounts excludes earlier buffered events from this sink.
  The first login still receives anonymous startup events. Changing the Foundation user or revoking
  consent also cancels pending retries, including failures received after the change. Other sinks
  retain their own delivery policies. `Extended.PlayFab.SessionChanged` reports login, account
  replacement and logout without player identifiers or tokens.
- To turn it off for one project without changing PlayFab settings, list `PlayFab` in the analytics
  settings' `DisabledSinks`.

## Offline checks in Unreal Editor

Enable Foundation and PlayFab, then run the following with the HTTP mock in a Development Editor.

```text
Automation RunTests UnrealExtendedPlayFab
```

The session group covers two game instances, queued and late responses, provider replies after
logout, automatic refresh cancellation and a statistics replay with a rotated entity token.

All 44 PlayFab tests passed in the [Win64 UE 5.8.4 provider trial](../UnrealExtendedMeta/README.md#win64-editor-and-saved-catalog)
with Foundation 1.12.0 on 30 December 2026. The four session tests and the separate
[Meta identity example](../UnrealExtendedMeta/Resources/Identity/README.md) use the HTTP mock.
The example also checks logout while the sign-in dialog is open and before a late sign-in reply.
Live title configuration, provider redirects and account recovery still need a test title.
