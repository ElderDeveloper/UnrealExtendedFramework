# EOS operations

What happens between a call to `UEEOSLobbySubsystem`, `UEEOSSessionSubsystem` or `UEEOSMatchmakingSubsystem` and its
event: when a call is refused, when it waits, and how much EOS says about a failure.

Games on [`UEFLobbySubsystem`](../../UnrealExtendedFoundation/Docs/Lobbies.md) do not need this page. That API queues
its calls, limits how long they take and reports every failure the same way.

- [One step at a time](#one-step-at-a-time)
- [Accepted, refused, failed](#accepted-refused-failed)
- [Why it failed](#why-it-failed)
- [Lobby changes wait their turn](#lobby-changes-wait-their-turn)
- [Leaving while a change is on its way](#leaving-while-a-change-is-on-its-way)
- [What EOS does not tell](#what-eos-does-not-tell)
- [In the log](#in-the-log)

## One step at a time

The engine reports most results with a session name and yes or no, so two answers for the same session could not be
told apart. The plugin therefore runs one step at a time in each of these groups:

| Group | Steps |
|---|---|
| The lobby | create, join, leave, destroy, promote |
| A named session | create, join, destroy, start, end. Each session name is a group of its own, and accepting a match counts as joining `GameSession`. |
| Searching | `FindLobbies`, `FindSessions` and matchmaking share one search |
| Signing in | login, logout, Connect login, Device ID, linking accounts |

A call in a busy group is refused. It is not queued, except for [lobby changes](#lobby-changes-wait-their-turn) and
[leaving](#leaving-while-a-change-is-on-its-way). Creating and joining a lobby are also refused while a change to the
current one is on its way.

The groups belong to the EOS instance, so each Play In Editor client has its own. Only calls through the plugin count.
Code that calls `IOnlineSession` for the same session itself can take an answer meant for the plugin, or the other way
round.

## Accepted, refused, failed

The return value says whether the step started, the event says how it ended:

| Returned | Event | Meaning |
|---|---|---|
| `true` | The usual event, once | Started. Take the result from the event. |
| `false` | Only `OnOperationRejected` | Refused, because its group is busy. Nothing changed, and the step that is running still gets its own event. |
| `false` | The usual event with a failure, during the call | It could not start: nobody signed in, no such lobby, a value EOS does not allow. |

A screen that shows a spinner needs the second row: after a refusal no usual event comes. Check the return value, or bind
`OnOperationRejected`. The async Blueprint nodes do this already and use their failure pin.

Calls inside a lobby have no usual event for a call that could not start: `SetLobbyAttribute`, `SetMemberAttribute`,
`SetLobbyJoinable`, `KickMember`, `PromoteMember` and `InviteToLobby`. For them `false` is the whole answer.

Two things can end a step early:

- **Another login.** When the player signs out or another one signs in, a step that is still running ends with the code
  `Canceled`. It still gets its event.
- **Shutdown.** Once the game instance shuts down, no event reaches the game any more.

## Why it failed

The usual events carry yes or no. Inside the event, ask for the record of the step:

```cpp
void UMyLobbyScreen::HandleLobbyJoined(bool bSuccess, const FString& LobbyId)
{
	if (!bSuccess)
	{
		const FEEOSOperationOutcome Outcome = Lobbies->GetLastOperationOutcome(TEXT("JoinLobby"));
		ShowError(Outcome.Code == EEOSOperationCode::LobbyFull ? LobbyFullText : JoinFailedText);
	}
}
```

The name is the name of the function: `CreateLobby`, `JoinLobby`, `LeaveLobby`, `DestroyLobby`, `FindLobbies`,
`CreateSession`, `JoinSession`, `DestroySession` and so on. Every way to join a lobby is `JoinLobby`, and every change to
one is `UpdateLobby`. `OnOperationCompleted` and `OnOperationRejected` hand out the same records as they happen, and
`GetActiveOperationOutcome` shows a step that is still running with its phase and the time it has taken.

| Code | Meaning |
|---|---|
| `Busy` | Refused, or the native session is still being made or removed. `BlockingOperation` and `BlockingPhase` name what is in the way. |
| `IdentityUnavailable` | The engine has no signed-in player. `Message` says which login is missing. |
| `InvalidInput` | A value EOS does not allow: too many members, a reserved or overlong attribute name, too many attributes. |
| `InvalidTarget` | There is no such lobby, session or member, or it is not yours to change. |
| `AlreadyLoggedIn` | A login while the player is signed in. They stay signed in. |
| `AlreadyInLobby` | The player is in the lobby they tried to join. |
| `LobbyFull` | The lobby had no free place before the join was sent. The player keeps the lobby they are in. |
| `StaleResult` | The search result is out of date: the lobby is gone or closed. The player keeps the lobby they are in. |
| `ExistingLobbyCloseFailed` | The old lobby or session could not be closed, so the new one was not started. |
| `NativeStartRejected` | The engine or the SDK refused to start the step. |
| `NativeFailure` | EOS answered, and the answer was no. |
| `Canceled` | The player signed out, or the lobby ended, before EOS answered. |
| `Superseded` | A newer value for the same attribute replaced this one before it was sent. |
| `UnsupportedCapability` | The engine does not offer what the step needs, or a setting turns it off. |

`Message` is written for developers, in English. Do not show it to players.

## Lobby changes wait their turn

EOS takes one lobby change at a time. `SetLobbyAttribute`, `SetMemberAttribute` and `SetLobbyJoinable` start at once when
nothing is running, and wait in a queue otherwise. Either way they return `true`.

To follow one change to its end, use `QueueLobbyAttribute`, `QueueMemberAttribute`, `QueueLobbyVisibility` or
`QueueLobbyCapacity`. They return a request number, or 0 when refused. `OnLobbyUpdateCompleted` reports each number once,
and `GetLobbyUpdateOutcome` remembers the last 128.

- A newer value for the same attribute takes the place of a waiting one, which ends as `Superseded`. Only the last value
  reaches EOS.
- A value that is already on its way is not sent twice. Both requests end with its answer.
- The queue holds 32 changes. The next one is refused with `Busy`.
- Leaving, destroying or losing the lobby ends everything in the queue as `Canceled`.
- A change that EOS refuses is taken back from the local copy of the lobby.

Kicks and invites do not go through the queue.

## Leaving while a change is on its way

`LeaveLobby` and `DestroyLobby` are accepted while a change is still on its way to EOS. The exit starts when EOS has
answered the change, or after 15 seconds without an answer. Changes in the queue are canceled at once.

The phase of the step is `WaitingForUpdate` until then, and `IsLobbyExitInProgress` is true from the accepted call to its
event. Creating or joining another lobby is refused during that time. The leave ends with `OnLobbyDestroyed`, as usual.
It also does when the lobby closes by itself in the meantime.

Creating or joining a lobby while in another one closes the old lobby first, as part of the same step: its owner deletes
it for everybody, a guest leaves it.

## What EOS does not tell

`NativeResult` holds what the engine reported and `SDKResult` the result code of EOS itself. The code is often missing:

- **Create, join, leave, start, end, change and search** go through the engine, which passes on yes or no. A join adds a
  word, which is `UnknownError` for most reasons. When another player takes the last place first, the join ends as
  `NativeFailure`, not as `LobbyFull`. The code from EOS is in the log, under `LogOnlineSession` or `LogEOSSDK`.
- **Destroying a lobby, Connect and Device ID logins and linking accounts** go to the SDK directly. Their record has the
  code.
- **Kicking and promoting** have no record. `OnLobbyMemberLeft` and `OnLobbyPromotionComplete` report a success,
  `OnLobbyPromotionComplete` a failure as well. A kick that EOS refuses is only in the log.
- **Inviting** gets no answer at all from the engine. C++ code can use `SendLobbyInvite`, whose callback has the code.
- **Searching** gives an empty list both when there is no lobby and when the search failed. The record tells them apart:
  `bSuccess` is true when there is none.

The plugin sets no time limit of its own, apart from the 15 seconds above. When EOS never answers, the step stays open and
its group stays busy. Give a screen that waits a limit of its own. The step keeps running behind it, so ask
`IsLobbyOperationInFlight` before the next try.

## In the log

All lines are in `LogExtendedEOS`. Settings are under **Project Settings → Extended Framework → Extended EOS →
Diagnostics**.

| Line | Says |
|---|---|
| `EOSOperation … Phase=Started` and `Phase=Complete` | Every step with its number, its code and the time it took |
| `EOSLobbyUpdate` | Every lobby change, from accepted to recorded |
| `EOSLobbyStall` | A lobby step has been running for 15 seconds. Written once for each step. |
| `EOSDiagnostic … RepeatedCount` | The same failure over and over, counted instead of repeated |

`Request` is the same number as `RequestId` in the record, so a report from a player can be matched to the log.
