// Copyright Moon Punch Games. All Rights Reserved.

#include "Platform/EFLobbyAsyncActions.h"

// Create, join, query

UEFAsyncLobby* UEFAsyncLobby::Make(UObject* WorldContextObject, float TimeoutSeconds, bool bInEntersLobby, FCall InCall)
{
	UEFAsyncLobby* Action = NewObject<UEFAsyncLobby>();
	Action->Call = MoveTemp(InCall);
	Action->bEntersLobby = bInEntersLobby;
	Action->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Action;
}

UEFAsyncLobby* UEFAsyncLobby::CreateLobby(UObject* WorldContextObject, const FEFLobbySettings& Settings, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, /*bInEntersLobby*/ true, [Settings](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnLobby OnDone)
	{
		Lobbies.CreateLobby(Settings, MoveTemp(OnDone));
	});
}

UEFAsyncLobby* UEFAsyncLobby::JoinLobby(UObject* WorldContextObject, const FEFLobbyId& LobbyId, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, /*bInEntersLobby*/ true, [LobbyId](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnLobby OnDone)
	{
		Lobbies.JoinLobby(LobbyId, MoveTemp(OnDone));
	});
}

UEFAsyncLobby* UEFAsyncLobby::JoinLobbyByCode(UObject* WorldContextObject, const FString& Code, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, /*bInEntersLobby*/ true, [Code](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnLobby OnDone)
	{
		Lobbies.JoinLobbyByCode(Code, MoveTemp(OnDone));
	});
}

UEFAsyncLobby* UEFAsyncLobby::JoinAcceptedLobbyInvite(UObject* WorldContextObject, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, /*bInEntersLobby*/ true, [](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnLobby OnDone)
	{
		Lobbies.JoinAcceptedInvite(MoveTemp(OnDone));
	});
}

UEFAsyncLobby* UEFAsyncLobby::QueryLobby(UObject* WorldContextObject, const FEFLobbyId& LobbyId, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, /*bInEntersLobby*/ false, [LobbyId](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnLobby OnDone)
	{
		Lobbies.QueryLobby(LobbyId, MoveTemp(OnDone));
	});
}

void UEFAsyncLobby::ExecuteAction()
{
	if (UEFLobbySubsystem* Lobbies = RequireGameInstanceSubsystem<UEFLobbySubsystem>())
	{
		Call(*Lobbies, MakeWeakCallback<const FEFResult&, const FEFLobbyInfo&>([this](const FEFResult& Result, const FEFLobbyInfo& Lobby)
		{
			if (FinishAction())
			{
				Result.IsSuccess() ? OnSuccess.Broadcast(Lobby) : OnFailure.Broadcast(Result);
			}
		}));
	}
}

void UEFAsyncLobby::CancelWork()
{
	UEFLobbySubsystem* Lobbies = bEntersLobby ? GetGameInstanceSubsystem<UEFLobbySubsystem>() : nullptr;
	if (Lobbies)
	{
		Lobbies->CancelPendingEntry();
	}
}

// Find

UEFAsyncFindLobbies* UEFAsyncFindLobbies::FindLobbies(UObject* WorldContextObject, const FEFLobbySearch& Search, float TimeoutSeconds)
{
	UEFAsyncFindLobbies* Action = NewObject<UEFAsyncFindLobbies>();
	Action->RequestedSearch = Search;
	Action->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Action;
}

void UEFAsyncFindLobbies::ExecuteAction()
{
	if (UEFLobbySubsystem* Lobbies = RequireGameInstanceSubsystem<UEFLobbySubsystem>())
	{
		Lobbies->FindLobbies(RequestedSearch, MakeWeakCallback<const FEFResult&, const TArray<FEFLobbyInfo>&>([this](const FEFResult& Result, const TArray<FEFLobbyInfo>& Found)
		{
			if (FinishAction())
			{
				Result.IsSuccess() ? OnSuccess.Broadcast(Found) : OnFailure.Broadcast(Result);
			}
		}));
	}
}

// Changes

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::Make(UObject* WorldContextObject, float TimeoutSeconds, FCall InCall)
{
	UEFAsyncLobbyWrite* Action = NewObject<UEFAsyncLobbyWrite>();
	Action->Call = MoveTemp(InCall);
	Action->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Action;
}

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::LeaveLobby(UObject* WorldContextObject, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, [](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)
	{
		Lobbies.LeaveLobby(MoveTemp(OnDone));
	});
}

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::SetLobbyAttributes(UObject* WorldContextObject, const TMap<FString, FString>& Attributes, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, [Attributes](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)
	{
		Lobbies.SetLobbyAttributes(Attributes, MoveTemp(OnDone));
	});
}

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::SetLobbyMemberAttributes(UObject* WorldContextObject, const TMap<FString, FString>& Attributes, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, [Attributes](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)
	{
		Lobbies.SetMemberAttributes(Attributes, MoveTemp(OnDone));
	});
}

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::SetLobbyVisibility(UObject* WorldContextObject, EEFLobbyVisibility Visibility, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, [Visibility](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)
	{
		Lobbies.SetVisibility(Visibility, MoveTemp(OnDone));
	});
}

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::SetLobbyJoinable(UObject* WorldContextObject, bool bJoinable, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, [bJoinable](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)
	{
		Lobbies.SetJoinable(bJoinable, MoveTemp(OnDone));
	});
}

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::SetLobbyMaxMembers(UObject* WorldContextObject, int32 MaxMembers, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, [MaxMembers](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)
	{
		Lobbies.SetMaxMembers(MaxMembers, MoveTemp(OnDone));
	});
}

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::KickLobbyMember(UObject* WorldContextObject, const FString& UserId, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, [UserId](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)
	{
		Lobbies.KickMember(UserId, MoveTemp(OnDone));
	});
}

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::PromoteLobbyMember(UObject* WorldContextObject, const FString& UserId, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, [UserId](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)
	{
		Lobbies.PromoteMember(UserId, MoveTemp(OnDone));
	});
}

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::AnnounceLobbyServer(UObject* WorldContextObject, const FString& Address, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, [Address](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)
	{
		Lobbies.AnnounceServer(Address, MoveTemp(OnDone));
	});
}

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::ClearLobbyServer(UObject* WorldContextObject, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, [](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)
	{
		Lobbies.ClearServer(MoveTemp(OnDone));
	});
}

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::InviteToLobby(UObject* WorldContextObject, const FString& UserId, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, [UserId](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)
	{
		Lobbies.InviteUser(UserId, MoveTemp(OnDone));
	});
}

UEFAsyncLobbyWrite* UEFAsyncLobbyWrite::ShowLobbyInviteUI(UObject* WorldContextObject, float TimeoutSeconds)
{
	return Make(WorldContextObject, TimeoutSeconds, [](UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)
	{
		Lobbies.ShowInviteUI(MoveTemp(OnDone));
	});
}

void UEFAsyncLobbyWrite::ExecuteAction()
{
	if (UEFLobbySubsystem* Lobbies = RequireGameInstanceSubsystem<UEFLobbySubsystem>())
	{
		Call(*Lobbies, MakeResultCallback());
	}
}

// Library

bool UEFLobbyLibrary::FindLobbyMember(const FEFLobbyInfo& Lobby, const FString& UserId, FEFLobbyMember& Member)
{
	const FEFLobbyMember* Found = Lobby.FindMember(UserId);
	Member = Found ? *Found : FEFLobbyMember();
	return Found != nullptr;
}
