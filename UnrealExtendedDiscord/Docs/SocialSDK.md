# Discord's Social SDK: guide

**Status, 30 December 2026: planned.** The plugin does not use the SDK yet. [Getting ready](#get-ready-now)
can be done today. [The rest](#how-it-will-work) shows how it is going to work for a game once the
[development plan](DevelopmentPlan.md) is done. Names there can still change.

The plugin shows the game on Discord without any SDK. Discord's own
[Social SDK](https://docs.discord.com/developers/discord-social-sdk/overview) adds what needs the player's
account: sign-in, a friends list in the game, and invites sent from it. It becomes an optional part of this
plugin. A game that does not need it leaves the files out and loses nothing.

## Do you need it?

| | The plugin today | With the SDK |
|:--|:--|:--|
| What the player is doing, pictures, play time, buttons | Yes | Yes |
| Friends join from Discord | Yes | Yes |
| A friends list in the game | No | Yes |
| Invites sent and accepted in the game | No | Yes |
| Phones and consoles | No | Yes, consoles with extra rules |
| Chat, lobbies and voice | No | Later, with small limits until Discord approves the game |
| The player signs in | Not needed | With a button |
| A form for each game | Not needed | Yes |

Stay without it when the game is for one player, or when the friends list of the store is enough.

## Get ready now

### 1. Set up the application

Open the [Developer Portal](https://discord.com/developers/applications) and the application the plugin
already uses, or [create one](../README.md#setup).

1. **OAuth2:** add the redirect `http://127.0.0.1/callback`.
2. **OAuth2:** turn on **Public Client** while you develop. It lets the game finish the sign-in by itself.
   [Before release](#before-release) a small server takes that over.
3. **Discord Social SDK → Getting Started:** fill in the form about the game and send it. The downloads
   appear after that.

Discord's own steps put the application into a developer team. Do that when more people need access to it.

### 2. Download the SDK

**Discord Social SDK → Downloads**, the latest version, **C++**. The plan is written for version 1.11.

Do not take the Unreal Engine download. That is Discord's own plugin. It
[leaves out macOS](https://docs.discord.com/developers/discord-social-sdk/core-concepts/platform-compatibility),
and a game with both would have the same library twice.

### 3. Put it in place

Copy what is inside the archive's `discord_social_sdk` folder, so that this file exists:

```text
UnrealExtendedDiscord/Source/ThirdParty/ExtendedDiscordLibrary/SDK/include/discordpp.h
```

Or keep one copy for all your projects somewhere else and set the environment variable
`DISCORD_SOCIAL_SDK_DIR` to the folder that holds `include`.

Git ignores everything in that `SDK` folder. Leave it that way: Discord's
[terms](https://support-dev.discord.com/hc/en-us/articles/30225844245271-Discord-Social-SDK-Terms) allow the
SDK only as part of a game, so it must never get into this public repository.

Until [step 1 of the plan](DevelopmentPlan.md#step-1-find-and-load-the-sdk) is done, the plugin does not look at
the folder.

## How it will work

Everything from here on is planned.

### Settings

**Project Settings → Extended Framework → Extended Discord → Social SDK**

| Setting | What it does |
|:--|:--|
| **Sign In On Start** | A player who has signed in once is signed in again when the game starts, without a question |
| **Token Service Url** | Your server that finishes the sign-in. Empty: the game does it itself, which needs **Public Client** |

The Application ID is the one the plugin already has.

### Sign in

The player starts it, with a button. Nothing opens by itself.

```cpp
#include "EDiscordSocialSubsystem.h"

UEDiscordSocialSubsystem* Social = UEDiscordSocialSubsystem::Get(this);
Social->SignIn([](const FEFResult& Result)
{
	if (!Result.IsSuccess() && !Result.IsCancelled())
	{
		// "We could not connect your Discord account." Offer to try again.
	}
});
```

Blueprint has the same as the node **Discord Sign In**. **Can Sign In** is false in a build without the SDK, so
a menu can hide the button there.

**What the player sees.** Discord asks whether they want to connect the game. On Windows the question appears
inside the game when Discord's overlay is on for it, otherwise in the Discord app. Without the app it opens in
the browser.

**What Discord recommends for the menu** ([signing in](https://docs.discord.com/developers/discord-social-sdk/design-guidelines/signing-in),
[branding](https://docs.discord.com/developers/discord-social-sdk/design-guidelines/branding-guidelines)):

- a button in Discord's style, and a way to go on without it;
- once, before the first sign-in, a few words on what it brings;
- a message after it worked, and one with a second try after it did not.

**Sign Out** ends it on this computer. **Unlink Account** also ends the link on Discord's side, and with it the
player's game friendships. Say so before you call it. Their Discord friends stay.

### Friends list

```cpp
Social->OnFriendsChanged.AddDynamic(this, &UFriendsMenu::Refresh);

void UFriendsMenu::Refresh()
{
	for (const FEDiscordFriend& Friend : Social->GetFriends())
	{
		AddRow(Friend.User.DisplayName, Friend.Group);
	}
}
```

The list comes sorted: friends in this game, friends online elsewhere, then friends who are offline. **On Friends
Changed** fires at most once per frame, however much has changed.

There are two kinds of friends. **Discord friends** are friends everywhere. **Game friends** know each other only
in your game. Let the player choose which request to send, and explain the difference. Send, accept, remove and
block only when the player presses something. Discord does not allow a game to do that by itself.

### Invites in the game

The group has to be open first, exactly as for [joining from Discord](../README.md#let-friends-join): an id, room
for more, and a join secret.

```cpp
UEDiscordSubsystem::Get(this)->SetActivityParty(Party);
Social->SendInvite(Friend.User, [](const FEFResult& Result) {});
```

- **On Invite** says who invites. Show it, and call **Accept Invite** when the player agrees.
- The join secret then arrives through **On Join** of `UEDiscordSubsystem`, as it does today. A game that already
  lets friends join needs no second way.
- **Ask To Join** asks a friend who plays. They get **On Join Request**, also as today.
- When the game is not running, Discord starts it and keeps the invite for three minutes. **Sign In On Start** makes
  sure it arrives in time.

### Players without Discord

They can be in the friends list too. Discord calls this a
[provisional account](https://docs.discord.com/developers/discord-social-sdk/development-guides/provisional-accounts/overview):
an account that exists only inside your game and stands on one they already have, such as Steam, Epic or your own.
When the player signs in to Discord later, their friends move over.

The account they get can change: linking removes it, and unlinking makes a new one. So never store progress under
a Discord id. Use the id of your own account system or of the store.

## Before release

- [ ] A **Token Service Url** is set and **Public Client** is off in the portal. Discord says most games should not
      ship with it on.
- [ ] The server's client secret and bot token are nowhere in the game.
- [ ] The options menu has **Unlink Account**. If your server stores anything about the link, it listens to
      Discord's `APPLICATION_DEAUTHORIZED` webhook, because players can also unlink in Discord.
- [ ] The game also works without Discord: no progress, no feature you need, depends on it.
- [ ] Players under 13 do not get these features. The
      [terms](https://support-dev.discord.com/hc/en-us/articles/30225844245271-Discord-Social-SDK-Terms) ask for it.
- [ ] Your privacy policy names Discord.
- [ ] The packaged game starts on a computer without Discord.
- [ ] Only with chat, lobbies or voice: Discord has approved the game under **Discord Social SDK → Comms Access**.

## When something does not work

`Extended.Status` in the console says where the sign-in stands and what went wrong last.

| What you see | Why |
|:--|:--|
| **Can Sign In** is false | The SDK is not in this build, the Application ID is missing, or it is a dedicated server |
| Discord complains about the redirect | `http://127.0.0.1/callback` is missing under **OAuth2** in the portal |
| The player agrees, but the sign-in fails | **Public Client** is off and no **Token Service Url** is set |
| `invalid_grant` | The saved sign-in is no longer valid, for example because the player has unlinked the game in Discord. Let them sign in again |
| 530010 | This player has linked a Discord account. They need **Sign In**, not the way without Discord |
| 80004 | Nobody has that user name |
| 80009 | The other player has not signed in to this game yet. A game friend request needs both |
| 80001 | One of the two has blocked the other. Say only that the request could not be sent |
| An invite does not arrive | You cannot invite yourself, so testing needs two accounts. The group needs an id, room and a join secret |
| macOS refuses to open the library | Allow it once under **System Settings → Privacy & Security** |
