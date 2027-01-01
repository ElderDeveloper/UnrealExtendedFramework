# Unreal Extended Discord

Shows what the player is doing in your game on their Discord profile (Rich Presence), and lets friends
join them from Discord.

The plugin talks to the Discord app on the player's own computer. It needs no SDK and no login: you set
one Application ID. Players without Discord notice nothing.

## Setup

1. Create an application at [discord.com/developers/applications](https://discord.com/developers/applications).
   Its name is the one players see behind "Playing".
2. Copy its **Application ID** to **Project Settings → Extended Framework → Extended Discord**. The id is
   not a secret.
3. Optional: upload pictures under **Rich Presence → Art Assets** (1024 × 1024) and enter the name of one
   as **Default Image**. New pictures can take some minutes to show.
4. Start Discord, then the game with **Play → Standalone Game**. Your profile shows the game's name and how
   long you have been playing.

In play-in-editor the plugin stays off, so your profile does not show a game you have not announced yet.
**Connect In Editor** turns it on there. `Extended.Status` in the console says whether Discord is connected,
and if not, why. The connected status shows whether an activity is set. It omits the player's name,
activity text and Discord's error payloads.

## Show what the player is doing

### Through the platform layer

If the game already calls **Set Platform Presence** (`UEFPlatformSubsystem::SetPresence`), there is nothing
left to do. The text shows on Discord next to Steam or EOS. Properties that start with `Discord:` add to it
and reach no other store:

| Property | Shows |
|:--|:--|
| `Discord:state` | The line below the text |
| `Discord:large_image`, `Discord:large_text` | The large picture (name of an art asset or an https address) and its tooltip |
| `Discord:small_image`, `Discord:small_text` | The small picture in its corner |

```cpp
UEFPlatformSubsystem::Get(this)->SetPresence(TEXT("Exploring the docks"),
{
    { TEXT("Discord:state"), TEXT("Chapter 3") },
    { TEXT("Discord:large_image"), TEXT("docks") }
});
```

Turn this off with **Show Platform Presence**.

### Directly

`UEDiscordSubsystem` has the rest of what Discord can show, from C++ and Blueprint:

```cpp
#include "EDiscordSubsystem.h"

UEDiscordSubsystem* Discord = UEDiscordSubsystem::Get(this);
Discord->SetActivityText(TEXT("Ranked, 2 : 1"), TEXT("In a group"));
Discord->RestartActivityTime();   // the time on the profile starts at zero
```

```text
Playing My Game            the application's name
Ranked, 2 : 1              Details
In a group (2 of 4)        State and Party
00:12:07 elapsed           Start Time, or End Time for a countdown
[ Website ]                Buttons, which only others see
```

**Set Activity** replaces everything at once. **Set Activity Text**, **Images** and **Party** change one part.
**Clear Activity** empties the profile. Each may be called at any time: the plugin keeps the latest activity
and shows it when Discord starts, and again when it restarts.

Give players a way to turn it off: **Disconnect** and **Connect** do that while the game runs. **Can Connect**
is false on consoles and phones, so a menu can hide the option there.

## Let friends join

1. **Say that there is room.** Discord offers to join while the group has an id, room for more, and a join
   secret, which is whatever another player's game needs to find this one:

   ```cpp
   FEDiscordParty Party;
   Party.Id = SessionId;          // the same for everyone in the group
   Party.Size = 2;
   Party.MaxSize = 4;
   Party.JoinSecret = LobbyId;    // not the same as Id, which everyone can see
   Discord->SetActivityParty(Party);
   ```

2. **Join.** When the player accepts an invite, **On Join** brings the other game's secret. Check it like
   anything that comes from another computer, then join that session.
3. **Answer.** Unless the group is **Public**, friends ask first. **On Join Request** says who. Show it and
   call **Answer Join Request**.
4. **Start the game from an invite.** Turn on **Register Launch Command**, so that Discord can start a game
   that is not running. Enter the **Steam App Id** if Steam should start it. The invite arrives before your
   menu is ready, so ask for it there with **Take Pending Join**.

| Register Launch Command | Without Steam | Through Steam |
|:--|:--|:--|
| Windows, Linux | Yes | Yes |
| macOS | No | Yes |

It writes to the player's own settings only: the registry under `HKEY_CURRENT_USER` on Windows, a desktop
entry on Linux, Discord's folder on macOS.

Everyone who is let in gets the join secret. Use something that ends with the session, never a password or
a token. The plugin keeps it out of the log and out of `Extended.Status`.

## Foundation messages

Foundation 1.16 or newer delivers three game instance notifications without user data or join secrets.

- `Extended.Discord.ConnectionChanged` carries the latest `FEDiscordConnectionChangedMessage.State`.
- `Extended.Discord.JoinRequestReceived` is an empty signal when someone asks to join. Use **On Join Request** to identify the requester and respond.
- `Extended.Discord.JoinRequested` reports an accepted invitation. Check `FEDiscordJoinRequestedMessage.bPending` before calling **Take Pending Join**.

## Good to know

- **Limits:** Discord takes five activities in 20 seconds. The plugin sends the latest one as soon as Discord
  takes it. Texts hold 128 characters and longer ones are cut.
- **Buttons and invites exclude each other.** An activity with a join secret shows no buttons.
- **What Discord would refuse is left out** and named once in the log, for example a button without an https
  address.
- **Platforms:** Windows, macOS and Linux, including Discord as a Flatpak or Snap. On other platforms, on
  dedicated servers and without an Application ID every call is safe and does nothing.
- **Steam Deck and Proton:** a Windows build cannot reach the Discord app of the Linux it runs on. A native
  Linux build can.
- **Not included:** friends lists, chat, voice, and invites sent from inside the game. Those are in Discord's
  own [Social SDK](https://docs.discord.com/developers/discord-social-sdk/overview). Sign-in, a friends list and
  invites through it are [planned](Docs/DevelopmentPlan.md) as an optional part, and [the guide](Docs/SocialSDK.md)
  says what you can prepare already.

## Tests

`Automation RunTests UnrealExtendedDiscord`. The tests play the Discord app themselves, so they need neither
Discord nor an Application ID. They cover the messages, the limits, reconnecting, invites and the way through
the platform layer.
