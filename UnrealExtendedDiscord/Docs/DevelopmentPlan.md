# Discord Social SDK: development plan

**30 December 2026 · Status privacy implemented. Real Discord checks pending.** The plugin on main shows the game on Discord
without any SDK. This plan adds Discord's Social SDK as an optional part: sign-in, a friends list in the game, and
invites sent from it. Chat, lobbies and voice are not part of it, see [Later](#later).

The [guide](SocialSDK.md) shows the result from the game's side. This plan says how to get there.

## Start here

1. Pull main, build the project and run the tests:

   ```powershell
   UnrealEditor-Cmd.exe YourProject.uproject `
     -ExecCmds="Automation RunTests UnrealExtendedDiscord+ExtendedFoundation.Platform" `
     -unattended -nop4 -NullRHI -TestExit="Automation Test Queue Empty"
   ```

2. Do [step 0](#step-0-the-plugin-of-today-with-the-real-discord). It needs no SDK.
3. [Get the SDK](SocialSDK.md#get-ready-now): the portal, the form, the download, the folder. Send the form early,
   because step 1 cannot be compiled without the download.
4. Once the SDK files are available, follow [step 1](#step-1-find-and-load-the-sdk) and verify builds with and without the SDK.

## Decisions

| Question | The plan goes with |
|:--|:--|
| One plugin or two | One. The SDK part is a second module of this plugin. Without the SDK files it builds as an empty shell, and the rest works as today |
| Which SDK | Discord's C++ SDK. Discord's own Unreal plugin leaves out macOS and is going to be renamed |
| Who finishes the sign-in | The game itself while you develop. A small server of yours before release, step 6 |
| Which activity shows while the player is signed in | The SDK's, and only that one |
| What is saved | The sign-in token, in the player's own credential store. Nothing of the friends list |
| Ids | Saved data never uses a Discord id as its key |
| Chat, lobbies, voice | Not in these steps. The suite has voice through EOS |
| Where the work goes | Straight to main, step by step |

Two are still open, and only you can answer them:

- **Which game comes first?** It should be one that friends play together. Discord's form asks about the game, and
  steps 3 to 5 are tried out in it.
- **Which server?** Needed at step 6. The plan prepares a Firebase function, because the suite already has a
  [template for them](../../UnrealExtendedFirebase/Resources/FirebaseProject/functions/src/index.ts). Any other server
  works as well.

## How it fits together

```mermaid
flowchart LR
    Game["The game"] --> A["UEDiscordSubsystem<br/>activity and joining, as today"]
    Game --> S["UEDiscordSocialSubsystem<br/>sign-in, friends, invites"]
    A -- "signed out" --> P["Our own connection<br/>to the Discord app"]
    A -- "signed in" --> K["Discord's SDK"]
    S --> K
```

**One way to the profile at a time.** Signed out, the plugin keeps talking to the Discord app as it does now. Signed
in, the SDK shows the activity, because its invites need an active one with the group in it. Discord's guides do not
say what happens when both ways show one, so the plugin never lets them.

**The game notices nothing of it.** `SetActivity`, `SetActivityParty`, **On Join**, **On Join Request** and **Take
Pending Join** stay as they are. They only take the other way.

### Files

| Where, under `Source/` | What |
|:--|:--|
| `ThirdParty/ExtendedDiscordLibrary/` | Finds the SDK at build time. Same pattern as [ExtendedSteamLibrary](../../UnrealExtendedSteam/Source/ThirdParty/ExtendedSteamLibrary/ExtendedSteamLibrary.Build.cs) |
| `ThirdParty/ExtendedDiscordLibrary/SDK/` | The SDK itself, never committed. Is there already, empty |
| `ExtendedDiscord/Public/EDiscordLink.h` | A way to the player's profile. Our own connection is one, the SDK is another |
| `ExtendedDiscordSocial/Public/EDiscordSocialSubsystem.h`, `EDiscordSocialTypes.h` | What games use |
| `ExtendedDiscordSocial/Private/EDiscordSdk.h` | Everything the plugin needs from the SDK, in the plugin's own types |
| `ExtendedDiscordSocial/Private/EDiscordSdkClient.cpp` | The only file that includes `discordpp.h` |
| `ExtendedDiscordSocial/Private/Tests/` | A made-up SDK behind `EDiscordSdk.h`, so the tests need neither the SDK nor Discord |

### What games use

| Call or event | What it does | From the SDK |
|:--|:--|:--|
| `CanSignIn` | Says whether this build and computer can do it at all | |
| `SignIn`, `CancelSignIn` | Asks the player to connect the game, or takes the question back | `Authorize`, `AbortAuthorize`, `GetToken`, `UpdateToken`, `Connect` |
| `SignOut` | Ends it on this computer and forgets the token | `Disconnect` |
| `UnlinkAccount` | Ends the link on Discord's side too | `RevokeToken` |
| `IsSignedIn`, `GetUser`, **On Signed In**, **On Signed Out** | Where it stands, and who the player is | `SetStatusChangedCallback`, `GetCurrentUserV2` |
| `GetFriends`, **On Friends Changed** | The sorted list | `GetRelationshipsByGroup`, `SetRelationshipGroupsUpdatedCallback` |
| `SendFriendRequest`, `AnswerFriendRequest`, `RemoveFriend`, `BlockUser`, `UnblockUser` | Only when the player presses something | `SendGameFriendRequest`, `SendDiscordFriendRequest`, `Accept…`, `Reject…`, `Remove…`, `BlockUser`, `UnblockUser` |
| `SendInvite`, **On Invite**, `AcceptInvite` | Invites in the game | `SendActivityInvite`, `SetActivityInviteCreatedCallback`, `AcceptActivityInvite` |
| `AskToJoin` | Asks a friend who plays | `SendActivityJoinRequest` |

Calls that wait for Discord take a callback with an `FEFResult`, and have an async Blueprint node on
`UEFAsyncActionBase`.

### Rules for all of it

- **Every call answers once**, on the game thread, never before it returns.
- **Every check also runs without the SDK.** That is how most people will build the plugin.
- **No tokens, ids or names** in the log or in `Extended.Status`.
  [EFServiceStatus.h](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Public/Status/EFServiceStatus.h) asks for
  the same.
- **Types of the SDK stay in one file.** Neither a public header nor a test includes `discordpp.h`.
- **No names that Unreal has**, not even inside a namespace. The first build in Unreal stopped at our `FFrame`.

## Steps

| Step | What it adds | Needs | Done when |
|:--|:--|:--|:--|
| 0. The plugin of today | A proven base | Two Discord accounts | Presence and joining work with the real Discord app |
| 1. Find and load the SDK | The new module | The SDK | The project builds with and without the SDK, in the editor and packaged |
| 2. Sign-in | The account | One account | The second start signs in without a question |
| 3. The activity through the SDK | One way at a time | Two accounts | Nobody ever sees the game twice, and joining still works |
| 4. Friends list | The list and its requests | Two accounts | It matches what Discord shows |
| 5. Invites in the game | Send, show, accept | Two accounts, two computers | An invite also starts a game that is not running |
| 6. The token service | A release without **Public Client** | A server | A packaged Shipping game signs in, and holds no secret |
| 7. Players without Discord | Everyone in one list | The server, or Steam or Epic accounts | Their friends are still there after they link Discord |
| 8. More platforms | macOS and Linux, then phones | The devices | Steps 2 to 5 pass there |

Steps 1 to 5 are enough to try it with friends. A game can be released after step 6. Steps 7 and 8 can wait until a
game asks for them.

### Step 0: the plugin of today, with the real Discord

The plugin was written against stand-ins for the Discord app. Later steps build on it, so tick these off with the real
one first:

- [ ] Create the application, enter its id, start Discord, then the game with **Play → Standalone Game**. The profile
      shows the name, the play time, and the text of **Set Platform Presence**.
- [ ] With a second account, look at the buttons, join a public group, and ask to join a private one.
- [ ] Close the game and accept an invite. With **Register Launch Command** the game starts, and **Take Pending Join**
      has the secret.
- [ ] Quit Discord and start it again while the game runs. The activity comes back.
- [x] Remove player names, activity text and remote error bodies from the shared status. On 30 December 2026,
      [Subsystem.Activity](../Source/ExtendedDiscord/Private/Tests/EDiscordTests.cpp) verified that Discord
      still received the chosen activity while `Extended.Status` showed only `connected` and whether an activity
      was set. All 9 Discord and 22 Foundation platform tests passed in the [UE 5.8.4 Development Editor trial](../../UnrealExtendedMeta/README.md#win64-editor-and-saved-catalog).
      The tests simulate the desktop application. The four checks above still require Discord accounts.

### Step 1: find and load the SDK

- `ExtendedDiscordLibrary.Build.cs` looks for `include/discordpp.h` in `SDK/`, then in `SDK/discord_social_sdk/`, then
  in the folder that `DISCORD_SOCIAL_SDK_DIR` names. It gives the module `WITH_EXTENDEDDISCORD_SDK=1` or `0`.
- **Windows:** link `lib/release/discord_partner_sdk.lib`, load `bin/release/discord_partner_sdk.dll` late, and add it to
  the files that ship. The module loads it by path when it starts, as
  [the Steam plugin](../../UnrealExtendedSteam/Source/ExtendedSteamShared/ExtendedSteamSharedModule.cpp) does with its own.
  If that fails, `CanSignIn` is false and the game runs on.
- One source file defines `DISCORDPP_IMPLEMENTATION` before it includes `discordpp.h`, between
  `THIRD_PARTY_INCLUDES_START` and `THIRD_PARTY_INCLUDES_END`.
- Dedicated servers and commandlets never load it.
- The build warns when the project also has Discord's own Unreal plugin, `DiscordPartnerSDK` or `DiscordSocialSDK`.
- `Extended.Status` gets the line **Discord SDK**: loaded, or not in this build.
- Add the `.tps` file, and the new module to the descriptor and to the counts in the main README and ARCHITECTURE.

**Done when** Editor, Development and Shipping build with the SDK folder and without it, and a packaged game starts on a
computer that has no Discord.

### Step 2: sign-in

What happens after **Sign In**:

1. `CreateAuthorizationCodeVerifier`, then `Authorize` with the Application ID, the verifier's challenge and
   `GetDefaultPresenceScopes`. Discord asks the player.
2. `GetToken` turns the code into an access token and a refresh token.
3. `UpdateToken`, then `Connect`. The player is signed in when the status is `Ready`, not earlier.
4. `FEFCredentialStore::SaveForGame` keeps the refresh token. Always store the newest one Discord has sent.

At the next start, **Sign In On Start** takes the saved token through `RefreshToken` and goes on at 3. The player sees no
question.

| When | Then |
|:--|:--|
| The player closes the question | `Cancelled`. Nothing changes |
| No internet | Keep the token and try again later, with longer pauses. Never delete it for this |
| Discord answers `invalid_grant` | Delete the token, fire **On Signed Out** once, and wait for the player to press the button |
| The access token is about to expire | `SetTokenExpirationCallback` reports it. Refresh, then `UpdateToken`. No new `Connect` |

`discordpp::RunCallbacks` runs once per frame on the game thread, from one ticker for the whole process. Everything the
SDK reports arrives inside it.

In play-in-editor nobody is signed in by themselves unless **Connect In Editor** is on. With several players there, only
the first one gets the SDK. The others hear `NotAvailable`.

**Tests with the made-up SDK:** success, cancel, `invalid_grant`, no internet, a token that expires during play, the game
ending in the middle of each of them.

**Done when** the sign-in works through Discord's overlay, the Discord app and the browser, the second start asks
nothing, and unlinking the game in Discord's own settings leads to one clean sign-out.

### Step 3: the activity through the SDK

- `EDiscordLink.h` gets an interface with the three calls `FEDiscordWorker` already has: `SetActivity`,
  `AnswerJoinRequest`, `GetNews`. `FEDiscordNews` moves there. The SDK sends the same kinds of news.
- `UEDiscordSubsystem` holds a link instead of the worker. The SDK module hands its own over when the player is signed in,
  and takes it back when they sign out. A short loss of the internet changes nothing.
- The checks in `EDiscordProtocol::ActivityToJson` (128 characters, https addresses, no buttons next to a join secret)
  move into a function that returns the cleaned activity. `ActivityToJson` goes on using it, and the SDK's link fills a
  `discordpp::Activity` from the same result.
- `CanConnect` becomes true where only the SDK works, and `UEDiscordPlatformProvider` follows it.
- `SetActivityJoinCallback` is registered before `Connect`. Discord drops a join that comes earlier, and keeps one for 180
  seconds after the player has clicked it.

**Done when** a friend's Discord shows the game exactly once before, during and after signing in, joining works both
ways, and every test of today passes without a change to it.

### Step 4: friends list

- Read the three groups `OnlinePlayingGame`, `OnlineElsewhere` and `Offline`. The SDK sorts them.
- The SDK's callback only marks the list as old. It is read again on the next tick, once, however many friends have
  changed.
- `FEDiscordFriend`: the user, the group, whether they are a Discord friend, a game friend or both, and whether they have
  no Discord account of their own.
- Open requests come from `GetRelationships`, with the types `PendingIncoming` and `PendingOutgoing`.
- When a request fails because someone is blocked, the game only hears that it could not be sent.

**Done when** the list matches Discord's own while friends come and go, and 1,000 friends cost no noticeable time. One
account can have that many Discord friends.

### Step 5: invites in the game

- `SendInvite` checks for an id, room and a join secret first and says what is missing. Without them Discord's own call
  fails.
- There is no text with the invite. Discord leaves it empty unless the game asks for the wider permission of chat.
- `AcceptInvite` gets the join secret and hands it to **On Join**, or to **Take Pending Join** when nobody listens.
- Letting someone in who asked goes through `SendActivityJoinRequestReply`. Discord's guides name no way to turn someone
  down, so a refused request is only closed in the game.

**Done when** these work between two computers: invite and accept in the game, invite in the game and accept in Discord,
the same with the invited game closed, and asking to join.

### Step 6: the token service

With **Public Client** off, three of Discord's calls need the application's secret, which must not be in a game. So the
game asks your server, and the server asks Discord. It only forwards, and stores nothing.

| The game sends | The server calls at Discord |
|:--|:--|
| `{"grant":"code","code":…,"code_verifier":…,"redirect_uri":…}` | `POST /oauth2/token` with `authorization_code` |
| `{"grant":"refresh","refresh_token":…}` | `POST /oauth2/token` with `refresh_token` |
| `{"grant":"revoke","token":…}` | `POST /oauth2/token/revoke` |

Discord's answer goes back unchanged, also its errors. The server accepts only the redirect addresses it knows and limits
how often one address may ask.

- The plugin sends these with `FEFHttpOperation` when **Token Service Url** is set.
- `Resources/TokenService/` gets a working example as a Firebase function, with tests.
- Packaging a Shipping game without the address gives a warning.

**Done when** **Public Client** is off and a packaged Shipping game can sign in, refresh and unlink.

### Step 7: players without Discord

Discord calls these provisional accounts and has three ways to get one. The plan covers two, and the game picks. The
third is for games with a sign-in server of their own (OpenID Connect).

- **With a server:** it checks who the player is, for example by their Steam ticket or Firebase login, and asks Discord's
  bot token endpoint. Discord recommends this one. The token service gets a fourth request for it.
- **Without a server:** the game hands the SDK a token from the store, which has to be set up in the portal first. The
  suite can get both: `UESteamUserSubsystem::RequestWebApiAuthTicket`, with Discord as the identity, and
  `UEEOSAuthSubsystem::GetAuthToken`. Discord knows two kinds of Epic tokens, so check which one that is. This way needs
  **Public Client**, and the access lasts one hour instead of a week.

When such a player signs in to Discord later, `GetTokenFromProvisionalMerge` or the server moves their friends over.

**Done when** a player without Discord shows up in a friend's list, links Discord, and still has the friend.

### Step 8: more platforms

1. **macOS:** the library has to be signed together with the game.
2. **Linux:** Discord calls its support experimental.
3. **Android and iOS:** another redirect address, and links that open the game. Check there what `FEFCredentialStore`
   does.
4. **Consoles:** only for a game that has a license for the console. PlayStation has rules of its own, for example no
   sign-in button.

## To find out with the SDK in hand

Discord's documents do not answer these. Whoever does the step writes the answer here.

| Question | Step |
|:--|:--|
| Does `discordpp.h` compile with Unreal's settings: no exceptions, no RTTI, warnings as errors? | 1 |
| Can the client be closed and made again in the same process? Play-in-editor needs that | 2 |
| How long does a refresh token last? | 2 |
| Which fields of today's activity does the SDK not have, such as the public group? | 3 |
| Does the activity go away at once when either way closes? | 3 |
| Does an invite still arrive when the player's Discord app is closed? | 5 |

## What Discord says

Read on 30 December 2026. The pages are about version 1.11.

| Topic | In short | Source |
|:--|:--|:--|
| Versions | Three a year. The five latest get fixes, so plan an update every year | [Release cadence](https://docs.discord.com/developers/discord-social-sdk/core-concepts/release-cadence-and-support) |
| Platforms | Windows 10, macOS 12, Android 7, iOS 15.1, Xbox Series and PS5, or later. Linux, Xbox One and PS4 are experimental | [Platforms](https://docs.discord.com/developers/discord-social-sdk/core-concepts/platform-compatibility) |
| Files | A header over a shared library. The library ships with the game. C++20 | [C++ guide](https://docs.discord.com/developers/discord-social-sdk/getting-started/using-c++) |
| Permission | `openid` and `sdk.social_layer_presence` cover sign-in, friends, presence and invites. Chat, lobbies and voice need `sdk.social_layer` | [Sign-in](https://docs.discord.com/developers/discord-social-sdk/development-guides/account-linking-with-discord) |
| Tokens | An access token lasts seven days. Revoking one token ends all of them for that player | [Sign-in](https://docs.discord.com/developers/discord-social-sdk/development-guides/account-linking-with-discord) |
| Unlinking | Also ends the game friendships. Discord friendships stay | [Unlinking](https://docs.discord.com/developers/discord-social-sdk/development-guides/unlinking-accounts) |
| Without Discord | One such account per player and game. It is gone after linking, and unlinking makes a new one with a new id | [Overview](https://docs.discord.com/developers/discord-social-sdk/development-guides/provisional-accounts/overview), [merging](https://docs.discord.com/developers/discord-social-sdk/development-guides/provisional-accounts/merging-accounts) |
| Friends | Requests and answers only when the player asks for them. Blocking counts in all of Discord | [Relationships](https://docs.discord.com/developers/discord-social-sdk/development-guides/managing-relationships), [friends list](https://docs.discord.com/developers/discord-social-sdk/development-guides/creating-a-unified-friends-list) |
| Invites | Need an activity with id, room, join secret and platforms. Nobody can invite themselves | [Invites](https://docs.discord.com/developers/discord-social-sdk/development-guides/managing-game-invites) |
| Presence without sign-in | Works on the desktop, as the plugin does today, and on Android since 1.10 | [Rich Presence](https://docs.discord.com/developers/discord-social-sdk/development-guides/setting-rich-presence) |
| Terms | The SDK ships only as part of a game. No players under 13. A suspected breach has to be reported within 24 hours | [SDK terms](https://support-dev.discord.com/hc/en-us/articles/30225844245271-Discord-Social-SDK-Terms) |
| Exact functions | `discordpp::Client` | [Reference](https://discord.com/developers/docs/social-sdk/classdiscordpp_1_1Client.html) |

`IsDiscordAppInstalled` is no help on the desktop: it always says no there.

## Later

**Chat, lobbies and voice**, when a game wants them. They ask every player for the wider permission, and until Discord
approves the game, all its players together may send 100 direct messages and 100 lobby messages in two hours. Approval
needs sign-in, joining, invites and the full friends list to be finished, and a short video that shows them. See
[communication features](https://docs.discord.com/developers/discord-social-sdk/core-concepts/communication-features).
Chat also makes the game responsible for what players write.
