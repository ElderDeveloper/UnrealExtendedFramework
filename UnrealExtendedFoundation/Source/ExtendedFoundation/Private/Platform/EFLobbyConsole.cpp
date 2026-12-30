// Copyright Moon Punch Games. All Rights Reserved.

#include "Platform/EFLobbySubsystem.h"

#if !UE_BUILD_SHIPPING

#include "Engine/World.h"
#include "ExtendedFoundationModule.h"
#include "HAL/IConsoleManager.h"

/** The Extended.Lobby command: tries the lobby API without any UI. */
namespace EFLobbyConsole
{
	/** Results of the last "find", for "join <number>". */
	TArray<FEFLobbyId> LastFound;

	FString JoinAttributes(const TMap<FString, FString>& Attributes)
	{
		TArray<FString> Lines;
		for (const TPair<FString, FString>& Pair : Attributes)
		{
			Lines.Add(FString::Printf(TEXT("%s=%s"), *Pair.Key, *Pair.Value));
		}
		return FString::Join(Lines, TEXT(" "));
	}

	void PrintLobby(const FEFLobbyInfo& Lobby)
	{
		FString Line = FString::Printf(TEXT("  %s  %d of %d players, %s, owner %s"), *Lobby.Id.ToString(), Lobby.MemberCount, Lobby.MaxMembers,
			EFLobby::VisibilityToString(Lobby.Visibility), *Lobby.OwnerName);
		if (!Lobby.bJoinable)
		{
			Line += TEXT(", not joinable");
		}
		if (!Lobby.JoinCode.IsEmpty())
		{
			Line += TEXT(", code ") + Lobby.JoinCode;
		}
		if (Lobby.bHasServer)
		{
			Line += TEXT(", server announced");
		}
		UE_LOG(LogExtendedFoundation, Display, TEXT("%s"), *Line);
		if (Lobby.Attributes.Num() > 0)
		{
			UE_LOG(LogExtendedFoundation, Display, TEXT("    %s"), *JoinAttributes(Lobby.Attributes));
		}
		for (const FEFLobbyMember& Member : Lobby.Members)
		{
			UE_LOG(LogExtendedFoundation, Display, TEXT("    %s (%s)%s%s  %s"), *Member.DisplayName, *Member.UserId,
				Member.bIsOwner ? TEXT(", owner") : TEXT(""), Member.bIsLocalUser ? TEXT(", you") : TEXT(""), *JoinAttributes(Member.Attributes));
		}
	}

	void PrintResult(const FString& Command, const FEFResult& Result)
	{
		UE_LOG(LogExtendedFoundation, Display, TEXT("Extended.Lobby %s: %s"), *Command, *Result.ToString());
	}

	void Create(UEFLobbySubsystem& Lobbies, const TArray<FString>& Args, UEFLobbySubsystem::FOnLobby OnDone)
	{
		FEFLobbySettings Settings;
		for (int32 Index = 1; Index < Args.Num(); ++Index)
		{
			const FString& Arg = Args[Index];
			if (Arg.IsNumeric())
			{
				Settings.MaxMembers = FCString::Atoi(*Arg);
			}
			else if (Arg == TEXT("friends"))
			{
				Settings.Visibility = EEFLobbyVisibility::FriendsOnly;
			}
			else if (Arg == TEXT("private"))
			{
				Settings.Visibility = EEFLobbyVisibility::Private;
			}
			else if (Arg == TEXT("code"))
			{
				Settings.bUseJoinCode = true;
			}
		}
		Lobbies.CreateLobby(Settings, MoveTemp(OnDone));
	}

	void Run(const TArray<FString>& Args, UWorld* World)
	{
		UEFLobbySubsystem* Lobbies = UEFLobbySubsystem::Get(World);
		if (!Lobbies)
		{
			UE_LOG(LogExtendedFoundation, Display, TEXT("Extended.Lobby: no game is running."));
			return;
		}

		const FString Command = Args.Num() > 0 ? Args[0].ToLower() : FString(TEXT("info"));
		const FString Argument = Args.Num() > 1 ? Args[1] : FString();
		const auto OnResult = [Command](const FEFResult& Result) { PrintResult(Command, Result); };
		const auto OnLobby = [Command](const FEFResult& Result, const FEFLobbyInfo& Lobby)
		{
			PrintResult(Command, Result);
			if (Result.IsSuccess())
			{
				PrintLobby(Lobby);
			}
		};

		if (Command == TEXT("info"))
		{
			UE_LOG(LogExtendedFoundation, Display, TEXT("Extended.Lobby: %s"), Lobbies->IsInLobby() ? TEXT("in this lobby:") : TEXT("in no lobby."));
			if (Lobbies->IsInLobby())
			{
				PrintLobby(Lobbies->GetCurrentLobby());
			}
		}
		else if (Command == TEXT("create"))
		{
			Create(*Lobbies, Args, OnLobby);
		}
		else if (Command == TEXT("find"))
		{
			Lobbies->FindLobbies(FEFLobbySearch(), [Command](const FEFResult& Result, const TArray<FEFLobbyInfo>& Found)
			{
				PrintResult(Command, Result);
				LastFound.Reset();
				for (const FEFLobbyInfo& Lobby : Found)
				{
					LastFound.Add(Lobby.Id);
					UE_LOG(LogExtendedFoundation, Display, TEXT("%d:"), LastFound.Num());
					PrintLobby(Lobby);
				}
			});
		}
		else if (Command == TEXT("join"))
		{
			const int32 Number = Argument.IsNumeric() ? FCString::Atoi(*Argument) : 0;
			Lobbies->JoinLobby(LastFound.IsValidIndex(Number - 1) ? LastFound[Number - 1] : FEFLobbyId::FromString(Argument), OnLobby);
		}
		else if (Command == TEXT("code"))
		{
			Lobbies->JoinLobbyByCode(Argument, OnLobby);
		}
		else if (Command == TEXT("leave"))
		{
			Lobbies->LeaveLobby(OnResult);
		}
		else if (Command == TEXT("invite") && Argument.IsEmpty())
		{
			Lobbies->ShowInviteUI(OnResult);
		}
		else if (Command == TEXT("invite"))
		{
			Lobbies->InviteUser(Argument, OnResult);
		}
		else if (Command == TEXT("set") && !Argument.IsEmpty())
		{
			TMap<FString, FString> Attributes;
			Attributes.Add(Argument, Args.Num() > 2 ? Args[2] : FString());
			Lobbies->SetLobbyAttributes(Attributes, OnResult);
		}
		else
		{
			UE_LOG(LogExtendedFoundation, Display,
				TEXT("Extended.Lobby info | create [players] [friends|private] [code] | find | join <number or id> | code <join code> | leave | invite [user id] | set <key> [value]"));
		}
	}

	FAutoConsoleCommandWithWorldAndArgs LobbyCommand(
		TEXT("Extended.Lobby"),
		TEXT("Tries the lobby API: info, create, find, join, code, leave, invite, set. Extended.Lobby help lists the arguments."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}

#endif
