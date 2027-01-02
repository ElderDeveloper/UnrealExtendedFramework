# Unreal Extended EOS

Epic Online Services for Unreal: Auth and Connect login, sessions, lobbies, matchmaking, friends and presence, stats, achievements, leaderboards, player and title storage, voice, anti-cheat and e-commerce. Each service is a game instance subsystem deriving from `UEEOSSubsystem`; settings live under Project Settings → Extended Framework → Extended EOS.

## Setup

EOS itself runs in the engine's Online Subsystem EOS. This plugin adds the services on top and has no credentials of its own.

### 1. Product and credentials

Create a product in the [EOS Developer Portal](https://dev.epicgames.com/portal). Under **Product Settings**, add a client with a client policy: `Peer2Peer` when players host the matches, `GameClient` when dedicated servers do. Then add an entry to **Artifacts** under **Project Settings → Plugins → Online Subsystem EOS** with the IDs from the portal. The page writes `DefaultEngine.ini`, which also needs the first two sections:

```ini
[OnlineSubsystem]
DefaultPlatformService=EOS

[OnlineSubsystemEOS]
bEnabled=True

[/Script/OnlineSubsystemEOS.EOSSettings]
DefaultArtifactName=MyGame
+Artifacts=(ArtifactName="MyGame",ClientId="",ClientSecret="",ProductId="",SandboxId="",DeploymentId="",ClientEncryptionKey="")
```

- `ClientEncryptionKey` is 64 hexadecimal digits of your choice. Player and title storage encrypt files with it, so a new key makes the old files unreadable.
- The file ships with the game. Keep the client of a trusted server out of it.

### 2. How players sign in

Choose by the account your players have. The keys belong to `[/Script/OnlineSubsystemEOS.EOSSettings]`.

| Players have | Keys | Also needed |
|:--|:--|:--|
| An Epic account | `bUseEAS=True`<br>`bUseEOSConnect=True` | Epic Account Services, set up for the product in the portal |
| A Steam account | `bUseEAS=False`<br>`bUseEOSConnect=True`<br>`SteamTokenType=WebApi:epiconlineservices` | `NativePlatformService=Steam` under `[OnlineSubsystem]` and a Steam subsystem that runs. In the portal, Steam as an identity provider, with your App ID and the networking identity `epiconlineservices`, chosen for every sandbox you use |

Call **Login With Defaults** on the EOS auth subsystem, or turn on **Auto Login on Start** under **Extended Framework → Extended EOS**. `OnLoginComplete` tells whether it worked. With `bUseEAS=False` the engine signs in with the platform's ticket, whatever the default login type is. Friends, presence and the overlay need an Epic account. Lobbies, sessions, voice, stats and storage do not.

**Guests.** `ConnectLoginWithDeviceId` signs a player in without an account. The engine's online subsystem does not know this player, so only part of the plugin works for them: writing stats and scores, ban checks, reports and appeals, P2P packets, custom invites, anti-cheat, metrics, progression snapshots and account mappings. Lobbies, sessions, matchmaking, voice, storage, achievements and reading stats or leaderboards need the engine's login, and their calls fail with that message. `ConnectLogin` has the same limits. It takes a token from your game, for accounts the engine cannot sign in with. A guest who signs in through the engine later can keep their progress with `TransferDeviceIdAccount` on the Connect subsystem.

A Connect login lasts about an hour. The plugin renews the player's login by itself, with one exception: a token from your game. `OnConnectLoginExpiring` asks for a new one about ten minutes ahead. `OnConnectLoginLost` tells that EOS no longer has the player signed in.

In the editor, every client of a play session can sign in to its own Epic account through Epic's Developer Authentication Tool. It comes with the EOS C SDK, which the Developer Portal offers for download, not with this plugin. Unpack `EOS_DevAuthTool-win32-x64` from the SDK's `SDK/Tools` folder and choose its exe as **Tool Location** under **Extended Framework → Extended EOS - PIE Logins**. The setting is saved per developer. Then run **Extended Framework → EOS → Open Dev Auth Tool**, add one account per client, and run **Sync PIE Logins from Dev Auth Tool**.

### 3. Hosting a match

Players reach a host without an open port through the EOS net driver:

```ini
[/Script/Engine.Engine]
!NetDriverDefinitions=ClearArray
+NetDriverDefinitions=(DefName="GameNetDriver",DriverClassName="/Script/SocketSubsystemEOS.NetDriverEOS",DriverClassNameFallback="/Script/OnlineSubsystemUtils.IpNetDriver")
+NetDriverDefinitions=(DefName="DemoNetDriver",DriverClassName="/Script/Engine.DemoNetDriver",DriverClassNameFallback="/Script/Engine.DemoNetDriver")
```

Under `[/Script/Engine.GameEngine]` the same lines hold for the game only, and Play In Editor keeps its IP connections. The [lobby guide](../UnrealExtendedFoundation/Docs/Lobbies.md) covers the rest: creating a lobby, opening the map with `?listen`, announcing it and bringing the members along. Test with two machines and two accounts, because EOS takes one account for one player.

**Dedicated servers** use sessions, because an EOS lobby belongs to a player. `CreateSession` and `CreateSessionAdvanced` work there without a login, and players find the server with `FindSessions`. Leave **Use Lobbies by Default** off. The server needs its own client with the `TrustedServer` policy. Put its artifact and `DefaultArtifactName` into `Config/DedicatedServerEngine.ini`, which only server builds get.

### 4. Voice

Turn on **Enable Voice Chat** under **Extended Framework → Extended EOS**, create the lobby with `bVoiceChat`, and add an **EOS Voice Chat** component to the pawn. It follows the lobby's voice room.

A player who switches to another window is silent until they come back. Turn on **Transmit In Background** on the component, or call `SetTransmitInBackground` from your settings menu, to keep an open microphone open. Push-to-talk closes with the window either way.

## Foundation messages

Listen for `Extended.EOS.SessionChanged` on the game instance.
`FEEOSSessionChangedMessage` tracks `bIdentityLoggedIn` and `bGameServicesConnected` separately.
A guest has `bGameServicesConnected` without the other (see [how players sign in](#2-how-players-sign-in)).
Use the EOS auth delegates when an individual login attempt needs a response.

`Extended.EOS.PendingInvitesChanged` reports badge counts for pending custom invitations and
requests to join. The sender, payload and SDK details stay on the dedicated callbacks. A change
in these counts says nothing about lobby admission.

`Extended.Platform.MatchFound` identifies `EOS` when a current offer is
available. Use the matchmaking subsystem to review, accept or reject the offer.

`Extended.Platform.OverlayChanged` reports the overlay. Filter `FEFPlatformOverlayMessage` by
`Provider == "EOS"` and read `bActive`. Replacing the external UI closes an active overlay.
The platform's **Broadcast Messages** setting controls this shared channel.

## Platform layer

`UEEOSPlatformProvider` (provider name `EOS`) serves the foundation's store-neutral platform layer, `UEFPlatformSubsystem`, through this plugin's subsystems. Ids reach it already mapped through the platform catalog, so a catalog entry's `EOS` id is the EOS achievement id, stat name or leaderboard id.

| Platform call | EOS |
|:--|:--|
| `UnlockAchievement` | `UEEOSAchievementSubsystem::UnlockAchievement` |
| `SetAchievementProgress` | 1 unlocks as above; below 1 answers `NotAvailable` |
| `QueryAchievements` | `UEEOSAchievementSubsystem::QueryAchievements` |
| `UpdateStats` | `UEEOSStatsSubsystem::IngestStatsBatch`, one ingest for the batch |
| `QueryStats` | `UEEOSStatsSubsystem::QueryLocalStats` |
| `SubmitScore` | `UEEOSLeaderboardSubsystem::UploadScore`: ingests the stat named by the leaderboard id |
| `QueryLeaderboard` Top | `UEEOSLeaderboardSubsystem::QueryLeaderboard` (ranks 1 to Count) |
| `QueryLeaderboard` AroundUser | `QueryLeaderboardByRange(1, 1000)`, then the Count entries around the user |
| `QueryLeaderboard` Friends | `QueryFriendsLeaderboard`, then `QueryLeaderboardAroundPlayer` for the user's own row |
| `WriteCloudFile` / `ReadCloudFile` / `DeleteCloudFile` | `UEEOSPlayerStorageSubsystem` `WritePlayerData` / `ReadPlayerData` / `DeletePlayerData` |
| `ListCloudFiles` | `UEEOSPlayerStorageSubsystem::QueryPlayerFiles` |
| `SetPresence` | `UEEOSPresenceSubsystem::SetPresence(Status, Status)`, then `SetPresenceKey` per property |
| `CreateLobby` | `UEEOSLobbySubsystem::CreateLobbyWithOptions` |
| `FindLobbies` / `QueryLobby` | `FindLobbiesFiltered` / what the last search returned, else `FindLobbyById` |
| `JoinLobby` | `JoinLobbyResult`, after `FindLobbyById` for an id no search or invite brought |
| `LeaveLobby` | `LeaveLobby`; `DestroyLobby` for the owner of a lobby that closes with them |
| `UpdateLobby`, `SetLobbyMemberAttributes` | `ApplyLobbyChanges`, one request for all changes that wait |
| `KickLobbyMember` / `PromoteLobbyMember` | `KickMember` / `PromoteMember` |
| `InviteToLobby` / `ShowLobbyInviteUI` | `SendLobbyInvite` / `UEEOSUISubsystem::ShowInviteUI` |
| `GetListenServerAddress` | `EOS:<Product User ID>:<port>`, when `GameNetDriver` is the EOS net driver. Each member turns it into the form their engine version expects |
| `GetLocalUser` | Product User ID from `UEEOSConnectSubsystem`; display name from `UEEOSAuthSubsystem`, `UEEOSUserInfoSubsystem` or the Device ID name |

A feature is available while the EOS platform is running, the player is signed in through the engine with a Connect login (a Product User ID, which achievements, stats, leaderboards and storage need) or, for presence, an Epic account, and its toggle under Features is on. Turning off `bEnableAchievements` or `bEnableLeaderboards` also makes the feature unsupported, so the Local provider may serve it; otherwise writes made before login wait in the platform layer's queue.

Every call answers once. Results are matched to their call through `EFCallContext` where the subsystem passes it on, and otherwise by file name or presence request id. A call with no EOS result after 30 seconds answers `TimedOut`; calls still running at shutdown answer `Cancelled`. When a subsystem is busy with the same kind of request (one leaderboard read at a time, one transfer per file, a full presence queue), the call waits for it.

Things EOS does differently:

- **Achievement progress.** EOS has no client API for partial progress: it derives progress from the stat thresholds set in the Developer Portal, and the online subsystem turns any achievement write into a permanent unlock. Progress below 1 is therefore never sent; update the stat instead.
- **Stats aggregate on the server.** An ingest is aggregated as the stat is configured (sum, max, min or latest), so `Set` and `Increment` both ingest the value. Updates to one stat in a batch combine first (set replaces, increment adds). Values are clamped to int32, names are upper-cased, and a stat never ingested reads as 0.
- **Leaderboards are defined over a stat.** `SubmitScore` ingests the stat named by the leaderboard's id (upper-cased), and the friends read looks scores up by the same name, so give the board the same id as its stat, in upper case. EOS ranks only the top 1000: `AroundUser` answers `NotAvailable` when the user is not among them or has no score.
- **Friends boards** rank the friends' scores and the user's among themselves (highest first), not by global rank. They use the friends list the EOS online subsystem has already read; EOS fails the friends read when there are none, and the board then holds only the user.
- **Slow leaderboard reads.** Once a native read has run for 30 seconds, new and waiting platform reads return retryable `Busy`. The original caller still gets its own timeout. EOS shares a completion delegate across reads, so only the native completion or subsystem teardown releases that slot. If no callback arrives, recreate the game instance before retrying.
- **Cloud files.** EOS reports a missing file as a plain failure, so a failed read or delete lists the files to tell the two apart: a read of a file not in the list answers `NotFound`, a delete of one succeeds. When the files cannot be listed either, both answer a retryable failure, because nobody knows then whether the file is there. Extended Save counts on that: it uploads only when the cloud has no copy for certain. `ListCloudFiles` returns names only (no size or date). Code that uses the subsystems directly learns from `OnPlayerFilesListed`, `OnTitleFilesListed` and `OnFriendsListRead` whether a listing worked. After a failure they carry the last good list.
- **Lobbies.** Games use `UEFLobbySubsystem`, described in the [lobby guide](../UnrealExtendedFoundation/Docs/Lobbies.md). It works on the lobby of `UEEOSLobbySubsystem`, so voice chat and this plugin's own lobby nodes keep working next to it. The platform provider confirms the requested permission with the SDK before reporting a successful create. If a correction fails, times out or cannot be verified, it reports failure and requests closure of the unconfirmed lobby. Test with two accounts that an invite-only lobby stays out of searches and that a failed switch either restores the previous lobby or leaves the UI outside both.
  - **Who sees a lobby.** Friends-only needs an Epic account; without one the lobby is invite only. EOS shows nobody a lobby that is full, closed or needs an invite they do not have, so joining one by id or code answers `NotFound`.
  - **Membership.** `IsInLobby()` requires a signed-in local player and a live named session. The local player must own the lobby or appear on its member list. A successful native join also counts while EOS resolves that specific lobby's members. A session for an unlisted player, a placeholder or a session being destroyed cannot establish membership.
  - **One at a time.** Wait for an active create, join, exit or promotion to complete before calling `UEEOSLobbySubsystem` directly again. [EOS operations](Docs/EOSOperations.md) explains refused calls, the queue and the error codes. Lobby writes are different: a second one waits its turn, and `LeaveLobby` or `DestroyLobby` is accepted while one is on its way. The exit then starts once EOS answered the write, after 15 seconds at the latest, and `OnLobbyDestroyed` reports its end. A switch keeps its original target while leaving the old lobby. A stale destroy callback cannot take over that switch. If leaving fails and the player still belongs to the old lobby, it remains available for retry.
  - **The end of a lobby.** An owner who leaves or quits hands the lobby over, unless it was created with `bCloseWhenOwnerLeaves`. Turn off **Allow Lobby Owner Transfer** when the game cannot move its server; `PromoteMember` then fails. With **Leave Lobby On Connection Failure** on, a guest leaves the lobby when the match connection is lost, when the host refuses it, and when the host never answers. Turn it off when the lobby should outlive that.
  - **Attributes.** EOS stores keys in upper case, and a few names belong to the engine (`BuildUniqueId`, `NumPublicConnections` and the like); writing one answers `InvalidArgument`. `OnLobbyMemberAttributesChanged` tells the other members about a changed member attribute.
- **Presence.** Status is the rich text friends see (at most 255 characters); each property is a presence data key, set one write at a time, with up to 31 keys besides the rich text.

Run `Automation RunTests UnrealExtendedEOS.Platform+UnrealExtendedEOS.Lobbies` in a Development Editor. To focus on [membership and callback ordering](Source/ExtendedEOSTesting/Tests/EEOSLobbySwitchTests.cpp), use `UnrealExtendedEOS.Lobbies.Switch+UnrealExtendedEOS.Lobbies.Lifecycle`. The offline fixture supplies local identity and session data. Verify real member-list delivery, account changes and ownership transfer separately with two EOS clients.

## Ban checks

`UEEOSSanctionsSubsystem::QueryActiveSanctions` checks one player by Product User ID. Several checks can run at the same time, and each call is answered once through `OnSanctionCheckCompleted`:

| Status | Meaning |
|:--|:--|
| `Clean` | The check worked and found no active sanction. |
| `Sanctioned` | At least one sanction is active. A later check that fails does not take this back. |
| `Unknown` | The check failed. The game decides: refuse the player, or let them in and check again later. |

A host asks about other players, and the predefined client policies do not allow that. Give the client a custom policy with `findActiveSanctionsForAnyUser` under Sanctions, or every check ends as `Unknown`.

A check that fails for a reason that may pass, such as a timeout, is repeated first: **Sanction Check Retries** in the project settings, after 2, 4 and 8 seconds. `GetSanctionCheck` and the other queries that take a player answer from the checks made so far. `GetCachedSanctions`, `HasActiveSanctions`, `GetSanctionById` and `GetSanctionCount` are deprecated: they answer about whoever was last checked.

## Custom packets between players

`UEEOSP2PSubsystem` sends small packets straight to another player, next to the game's own connection. Turn on **Enable P2P** to use it. The EOS net driver does not need that option.

Both use the same EOS interface for the same player, so the service keeps to itself: it has its own socket, and it sends and reads only channels 0 to 7 (**P2P Channels** sets how many). `SendPacket` refuses any other channel. The net driver receives on a channel that follows from its name or, in older engines such as UE 5.6, from the port of the match. Port 7777 gives channel 97. If one of the service's channels is the net driver's, the log names it and the service does without it.

**Default Relay Mode** holds for every EOS connection, the net driver's too, and works without Enable P2P. `ForceRelays` hides the players' IP addresses from each other.

## Voice room migration

Replace deprecated `SetRoom` and `SetRoomSource` calls on [`UEEOSVoiceChatComponent`](Source/UnrealExtendedEOS/Voice/EEOSVoiceChatComponent.h) with `JoinRoom` and `LeaveRoom`, `AddRoomBinding` and `RemoveRoomBinding`, or `SetFollowLobbyRoom` as appropriate. Check Blueprint references and migrate the Devil of the Plague voice test before removing the old API.
