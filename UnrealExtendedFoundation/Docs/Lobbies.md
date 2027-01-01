# Lobbies

`UEFLobbySubsystem` is one lobby API for every store. The same calls create, find and join lobbies on
Steam and EOS, and in Play In Editor without any store. Your game code names no store.

A lobby gathers players before a match: who is in, who is ready, which map. It does not connect them.
When the owner starts a game server, the lobby tells every member where it is.

- [Quick start](#quick-start)
- [From the lobby into the match](#from-the-lobby-into-the-match)
- [Invites](#invites)
- [Attributes and filters](#attributes-and-filters)
- [When a call fails](#when-a-call-fails)
- [What differs between stores](#what-differs-between-stores)
- [Trying it out](#trying-it-out)
- [Settings](#settings)
- [What the server has to check](#what-the-server-has-to-check)

## Quick start

```cpp
#include "Platform/EFLobbySubsystem.h"

UEFLobbySubsystem* Lobbies = UEFLobbySubsystem::Get(this);

// Host
FEFLobbySettings Settings;
Settings.MaxMembers = 4;
Settings.bUseJoinCode = true;
Settings.Attributes.Add(TEXT("MAP"), TEXT("Harbor"));
Lobbies->CreateLobby(Settings, [](const FEFResult& Result, const FEFLobbyInfo& Lobby)
{
	// Lobby.JoinCode is what friends type to come in.
});

// Guest: with the code, or from a list
Lobbies->JoinLobbyByCode(TEXT("K7M-2QX"));

FEFLobbySearch Search;
Search.Filters.Add(FEFLobbyFilter(TEXT("MAP"), TEXT("Harbor")));
Lobbies->FindLobbies(Search, [Lobbies](const FEFResult& Result, const TArray<FEFLobbyInfo>& Found)
{
	if (Found.Num() > 0)
	{
		Lobbies->JoinLobby(Found[0].Id);
	}
});

// Everybody
Lobbies->SetMemberAttributes({ { TEXT("READY"), TEXT("yes") } });
```

A lobby screen needs `GetCurrentLobby()` and these events: `OnLobbyEntered`, `OnLobbyLeft`,
`OnMemberJoined`, `OnMemberLeft`, `OnMemberUpdated`, `OnOwnerChanged` and `OnLobbyUpdated`. They fire
for every change, including the ones the local player made, and `GetCurrentLobby()` already shows the
new state.

**In Blueprint** every call is an async node under *Extended Framework → Lobby*: Create Lobby, Find
Lobbies, Join Lobby, Join Lobby By Code, Leave Lobby, Set Lobby Attributes, Set Lobby Member
Attributes, Kick Lobby Member, Promote Lobby Member, Announce Lobby Server and the rest. The events and
`GetCurrentLobby` are on the subsystem.

**Good to know**

- Every call answers once, on the game thread, never before it returns.
- A player is in one lobby at a time. Joining checks the target before leaving whenever possible.
  EOS has to release its one named session before it can join the next lobby. If the last spot goes
  in between, the layer tries to rejoin the previous lobby once with the same provider and account.
  The caller still receives the original target error. Watch `OnLobbyLeft` and `OnLobbyEntered` and
  read `GetCurrentLobby` after the callback. A full, closed or private lobby may no longer take the
  player back. Cancelling the switch stops recovery too.
- One create or join runs at a time; the next one answers `Busy`. `CancelPendingEntry` stops it.
- When the owner leaves, another member becomes the owner. With `bCloseWhenOwnerLeaves` the lobby ends
  instead, which suits games where only the owner can host.
- A kicked player cannot come back until the owner invites them.
- Players only meet games of the same version (see `LobbyVersion` under [Settings](#settings)).

## From the lobby into the match

The owner opens the map as a listen server and announces it. Every member hears it and travels.

```cpp
// Owner, once the map runs with ?listen
Lobbies->AnnounceServer();

// Every member
Lobbies->OnServerAnnounced.AddDynamic(this, &UMyMenu::HandleServer);

void UMyMenu::HandleServer(const FString& Address)   // a UFUNCTION
{
	UEFLobbySubsystem::Get(this)->TravelToServer();
}
```

- `AnnounceServer()` without an address means this game itself, reached through the store, so nobody has
  to open a port. For that the store's net driver must be the `GameNetDriver`: the EOS net driver on EOS,
  a Steam Sockets or Steam net driver on Steam. Otherwise the call answers `NotAvailable`.
- `AnnounceServer(TEXT("203.0.113.5:7777"))` sends everyone to a dedicated server.
- Announcing again sends everyone again, also to the same address. Use it for a rematch.
- `ClearServer()` takes it back after the match, so that late players do not travel to an empty server.
- `SetJoinable(false)` keeps new players out during a match.
- A new owner starts without a server when the match ran in the old owner's game.

On EOS, turn off **Leave Lobby On Connection Failure** (Project Settings → Extended Framework → Extended
EOS) when the lobby should outlive a lost match connection.

## Invites

| | |
|:--|:--|
| Invite somebody | `InviteUser(UserId)`, or `ShowInviteUI()` for the store's own window |
| Somebody invited the player | `OnInviteReceived`. Show it, then `JoinLobby(Invite.LobbyId)` |
| The player accepted in the store's window, or chose Join Game on a friend | `OnInviteAccepted`. Call `JoinAcceptedInvite()` when the game is ready |
| The game was started from an invite | Check `GetAcceptedInvite()` when the main menu opens. A store may only report the invite after the sign-in, with `OnInviteAccepted` |

With `bJoinAcceptedInvites` on, accepted invites are joined at once.

**From Discord.** With the [Discord plugin](../../UnrealExtendedDiscord/README.md#let-friends-join), friends can
join from there as well. Create the lobby with a join code, use the code as the party's `JoinSecret`, and give
what **On Join** brings to `JoinLobbyByCode`. A Discord invite is none of the store's, so without a code it only
leads into a public lobby.

## Attributes and filters

Attributes are text, on the lobby (written by the owner) and on each member (written by that player).
The limits are the tightest of the stores, so what works on one works on the others:

- up to 48 attributes on a lobby and on a member;
- keys of up to 60 letters, digits and underscores, stored in upper case; case does not matter when reading;
- values of up to 255 bytes in UTF-8. An empty value removes the attribute;
- keys that start with `EF_` belong to the lobby layer. EOS also keeps a few names of the engine for
  itself (such as `BuildUniqueId`); the call says so.

Filters compare text (`Equal`, `NotEqual`) or numbers (`Less`, `Greater` and so on), and mean the same on
every store. EOS applies only `Equal` itself, Steam everything but `NotEqual` and fractions. Other filters
run in the game on up to 200 lobbies the store returned, so combine them with an `Equal` filter (map, mode,
region) in a game with many lobbies.

## When a call fails

`FEFResult::Code` is one of these (`EFPlatformResultCodes`, `EFResultCodes`), the same on every store:

| Code | Meaning |
|:--|:--|
| `NotFound` | There is no such lobby, or the store does not show it to this player: it can be full, closed or invite only |
| `LobbyFull` | No room at the moment |
| `LobbyLocked` | The owner lets nobody in, or an invite is needed |
| `LobbyKicked` | The owner removed the player |
| `VersionMismatch` | The lobby belongs to another version of the game |
| `NotLobbyOwner` | Only the owner may do that |
| `NotInLobby` | The player is in no lobby |
| `Busy` | Another create or join is still running |
| `NotAvailable`, `NotSignedIn` | No store can serve lobbies now |
| `InvalidArgument` | The message names what is wrong with the input |
| `TimedOut`, `Failed` | The store did not answer, or gave no better reason |

`bRetryable` tells whether trying again makes sense.

## What differs between stores

| | Steam | EOS | Local (editor) |
|:--|:--|:--|:--|
| Most players | 250 | 64 | 250 |
| Needs | Steam running, logged on | A Connect login (Product User ID) | Players in one process |
| Friends only | Steam friends | Epic friends. Without an Epic account the lobby is invite only | Not listed; there are no friends |
| Kicking | Steam cannot remove anyone. The player's own game leaves as soon as it sees the list of kicked players | EOS removes the player | Removes the player |
| Joining a full or closed lobby by id | `LobbyFull` or `LobbyLocked` | `NotFound`: EOS does not show it | `LobbyFull` or `LobbyLocked` |
| Joining a full lobby by code | `NotFound`: Steam does not list it | `NotFound` | `LobbyFull` |
| Voice (`bVoiceChat`) | No | A voice room with the lobby | No |
| `ShowInviteUI` | Steam overlay | Epic overlay, needs an Epic account | Invites every other player of the session |
| Member names | From Steam | From the players' games; EOS tells none | From the Local provider |

Two things follow for every store:

- **New members appear with their name**, which takes up to two seconds on EOS. A name can still be empty
  when the player's account has none, so have a fallback text.
- **A join code is no secret.** The store has to list the lobby so that the code can find it. The lobby
  layer hides it from `FindLobbies`, but a modified game could see it. For a truly private lobby use
  invites alone.

The READMEs of [Steam](../../UnrealExtendedSteam/README.md#platform-layer) and
[EOS](../../UnrealExtendedEOS/README.md#platform-layer) list which store call stands behind each of these.

## Trying it out

- **Play In Editor.** With no store running, the Local provider serves lobbies to all players of a
  session that runs under one process, so several PIE windows can find, join and kick each other. When
  Steam runs, all PIE players share one Steam account and cannot meet; set *Feature Providers → Lobbies* to
  `Local` then. That is harmless in packaged builds, where Local serves no lobbies.
- **Console**, except in Shipping builds. `Extended.Lobby create 4 code`, `Extended.Lobby find`, `Extended.Lobby join 1`,
  `Extended.Lobby info` and so on try the API without any UI. `Extended.Lobby help` lists them.
- **`Extended.Status`** shows the store, the number of players, the state and the version, but no names and
  no lobby id, so it can go into a bug report.
- **On the real stores** use two machines or accounts: one Steam account is one player, and EOS needs one
  login per game, for example from the Dev Auth Tool.
- `Automation RunTests ExtendedFoundation.Platform.Lobbies` runs three players against the Local provider.

## Settings

**Project Settings → Extended Framework → Extended Platform → Lobbies**

| Setting | What it does |
|:--|:--|
| `LobbyVersion` | Players only meet games with the same text here. Empty uses the engine's network version, which changes with the project version and the engine. Set your own when several builds can play together |
| `JoinCodeLength` | 4 to 12 characters. Codes have no vowels and no characters that look alike |
| `bJoinAcceptedInvites` | Joins as soon as the player accepts an invite in the store's window |
| `bLocalProviderLobbies` | Lets the Local provider serve lobbies in the editor |

Listen on `Extended.Platform.Lobby` with **Partial Match** to observe all lobby events in the
current game instance. Use **Exact Match** for a single child. The
[payload definitions](../Source/ExtendedFoundation/Public/Platform/EFPlatformMessages.h)
are available to Blueprint and C++.

| Child | When to use it |
|---|---|
| `InviteReceived`, `InviteAccepted` | Distinguish a new invitation from the player's decision. Joining can still fail. |
| `Entered`, `Left` | React to confirmed membership or loss of the lobby. |
| `MemberJoined`, `MemberLeft`, `MemberUpdated`, `OwnerChanged` | Refresh the member list or owner controls. The member struct describes the change. |
| `Updated` | Match the lobby ID, then read current settings from the subsystem. |
| `ServerAnnounced` | Display the announced server after the lobby state has changed. |

Each shared message follows its corresponding local delegate. Pick one route per consumer.
Disabling `bBroadcastMessages` leaves local delegates and completion callbacks in place.

## What the server has to check

No store checks what a lobby says. Each player's own game writes their attributes and obeys a kick, so a
modified game can claim any character, stay ready forever or, on Steam, stay in the lobby. Treat the lobby
as a waiting room, and check on the game server what matters there: who may join, which items they own.
Remove a kicked player from the game server as well.

For a store of your own, implement the lobby calls of
[`UEFPlatformProviderSubsystem`](../Source/ExtendedFoundation/Public/Platform/EFPlatformProvider.h); its
comments give the rules.
