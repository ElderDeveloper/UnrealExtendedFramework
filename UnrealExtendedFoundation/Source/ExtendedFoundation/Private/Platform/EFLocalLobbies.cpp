// Copyright Moon Punch Games. All Rights Reserved.

#include "Engine/GameInstance.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "Misc/Guid.h"
#include "Platform/EFLocalPlatformProvider.h"

/**
 * The lobbies of the Local provider. They belong to the process, not to a game instance: that is
 * what lets the players of a Play In Editor session meet.
 */
namespace EFLocalLobbies
{
	struct FMember
	{
		TWeakObjectPtr<UEFLocalPlatformProvider> Game;
		FString UserId;
		FString DisplayName;
		TMap<FString, FString> Attributes;
	};

	struct FLobby
	{
		FString Id;
		FString OwnerId;
		int32 MaxMembers = 0;
		EEFLobbyVisibility Visibility = EEFLobbyVisibility::Private;
		bool bJoinable = true;
		bool bClosesWithOwner = false;
		TMap<FString, FString> Attributes;
		TArray<FMember> Members;
		/** Users who may join a private lobby. */
		TSet<FString> Invited;

		FMember* FindMember(const FString& UserId)
		{
			return Members.FindByPredicate([&UserId](const FMember& Member) { return Member.UserId == UserId; });
		}
	};

	TArray<FLobby> Lobbies;

	/** The running game instances, by seat. */
	TArray<TWeakObjectPtr<UEFLocalPlatformProvider>> Seats;

	bool bBareStore = false;

	FLobby* Find(const FString& LobbyId)
	{
		return Lobbies.FindByPredicate([&LobbyId](const FLobby& Lobby) { return Lobby.Id == LobbyId; });
	}

	/** The lobby when the user is in it. */
	FLobby* FindJoined(const FString& LobbyId, const FString& UserId)
	{
		FLobby* Lobby = Find(LobbyId);
		return Lobby && Lobby->FindMember(UserId) ? Lobby : nullptr;
	}

	/** The lobby as the store tells it to Member, or to somebody outside of it when that is empty. */
	FEFLobbyInfo MakeInfo(const FLobby& Lobby, const FString& ForMember)
	{
		FEFLobbyInfo Info;
		Info.Id = FEFLobbyId(UEFLocalPlatformProvider::ProviderName, Lobby.Id);
		Info.MemberCount = Lobby.Members.Num();
		Info.MaxMembers = Lobby.MaxMembers;
		Info.Visibility = Lobby.Visibility;
		Info.bJoinable = Lobby.bJoinable;
		Info.Attributes = Lobby.Attributes;
		if (!ForMember.IsEmpty())
		{
			Info.OwnerId = Lobby.OwnerId;
			for (const FMember& Member : Lobby.Members)
			{
				FEFLobbyMember& Out = Info.Members.AddDefaulted_GetRef();
				Out.UserId = Member.UserId;
				Out.DisplayName = bBareStore && Member.UserId != ForMember ? FString() : Member.DisplayName;
				Out.Attributes = Member.Attributes;
			}
		}
		return Info;
	}

	/** Calls Tell for the game of every member. Members may leave from it. */
	void ForEachGame(const TArray<FMember>& Members, TFunctionRef<void(UEFLocalPlatformProvider&)> Tell)
	{
		const TArray<FMember> Copy = Members;
		for (const FMember& Member : Copy)
		{
			if (UEFLocalPlatformProvider* Game = Member.Game.Get())
			{
				Tell(*Game);
			}
		}
	}

	void ReportChange(const FLobby& Lobby)
	{
		const FString LobbyId = Lobby.Id;
		ForEachGame(Lobby.Members, [&LobbyId](UEFLocalPlatformProvider& Game) { Game.NotifyLobbyChanged(LobbyId); });
	}

	/** Takes a member out and tells the others. The lobby ends with its last member. */
	void Remove(const FString& LobbyId, const FString& UserId, EEFLobbyLeaveReason Reason)
	{
		FLobby* Lobby = FindJoined(LobbyId, UserId);
		if (!Lobby)
		{
			return;
		}
		Lobby->Members.RemoveAll([&UserId](const FMember& Member) { return Member.UserId == UserId; });

		const TArray<FMember> Rest = Lobby->Members;
		const bool bCloses = Lobby->OwnerId == UserId && Lobby->bClosesWithOwner && !bBareStore;
		if (Rest.Num() == 0 || bCloses)
		{
			Lobbies.RemoveAll([&LobbyId](const FLobby& Candidate) { return Candidate.Id == LobbyId; });
			ForEachGame(Rest, [&LobbyId](UEFLocalPlatformProvider& Game) { Game.NotifyLobbyEnded(LobbyId, EEFLobbyLeaveReason::Closed); });
			return;
		}
		if (Lobby->OwnerId == UserId)
		{
			Lobby->OwnerId = Rest[0].UserId;
		}
		ForEachGame(Rest, [&](UEFLocalPlatformProvider& Game) { Game.NotifyLobbyMemberLeft(LobbyId, UserId, Reason); });
	}

	/** Leaves every lobby the user is in, except Keep: like on a store, a user is in one at a time. */
	void LeaveOthers(const FString& UserId, const FString& Keep)
	{
		TArray<FString> Ids;
		for (FLobby& Lobby : Lobbies)
		{
			if (Lobby.Id != Keep && Lobby.FindMember(UserId))
			{
				Ids.Add(Lobby.Id);
			}
		}
		for (const FString& LobbyId : Ids)
		{
			Remove(LobbyId, UserId, EEFLobbyLeaveReason::Left);
		}
	}

	void WriteAttributes(const TMap<FString, FString>& Changes, TMap<FString, FString>& Attributes)
	{
		for (const TPair<FString, FString>& Pair : Changes)
		{
			if (Pair.Value.IsEmpty())
			{
				Attributes.Remove(Pair.Key);
			}
			else
			{
				Attributes.Add(Pair.Key, Pair.Value);
			}
		}
	}

	void AddMember(FLobby& Lobby, UEFLocalPlatformProvider& Game)
	{
		const FEFPlatformUser User = Game.GetLocalUser();
		FMember& Member = Lobby.Members.AddDefaulted_GetRef();
		Member.Game = &Game;
		Member.UserId = User.UserId;
		Member.DisplayName = User.DisplayName;
	}

	/** Invites the user of Game. */
	void Invite(FLobby& Lobby, const FEFPlatformUser& From, UEFLocalPlatformProvider& Game)
	{
		Lobby.Invited.Add(Game.GetLocalUser().UserId);
		Game.NotifyLobbyInviteReceived(Lobby.Id, From.UserId, From.DisplayName);
	}

	// What a call answers when the game ends first. Doing it then would leave a player in a lobby without a game.

	TFunction<void()> Cancel(const UEFLocalPlatformProvider::FOnResult& OnDone)
	{
		return [OnDone] { OnDone(FEFResult::Cancelled(UEFLocalPlatformProvider::ProviderName)); };
	}

	TFunction<void()> Cancel(const UEFLocalPlatformProvider::FOnLobby& OnDone)
	{
		return [OnDone] { OnDone(FEFResult::Cancelled(UEFLocalPlatformProvider::ProviderName), FEFLobbyInfo()); };
	}

	TFunction<void()> Cancel(const UEFLocalPlatformProvider::FOnLobbies& OnDone)
	{
		return [OnDone] { OnDone(FEFResult::Cancelled(UEFLocalPlatformProvider::ProviderName), TArray<FEFLobbyInfo>()); };
	}

	FEFResult Fail(const TCHAR* Code, const TCHAR* Message)
	{
		return FEFResult::Failure(UEFLocalPlatformProvider::ProviderName, Code, Message);
	}

	FEFResult NoSuchLobby()
	{
		return Fail(EFPlatformResultCodes::NotFound, TEXT("the lobby does not exist any more"));
	}

	FEFResult NotOwner()
	{
		return Fail(EFPlatformResultCodes::NotLobbyOwner, TEXT("the user does not own the lobby"));
	}
}

void UEFLocalPlatformProvider::SetBareLobbyStoreForTests(bool bBare)
{
	EFLocalLobbies::bBareStore = bBare;
}

void UEFLocalPlatformProvider::TakeSeat()
{
	Seat = 0;
	while (EFLocalLobbies::Seats.IsValidIndex(Seat) && EFLocalLobbies::Seats[Seat].IsValid())
	{
		++Seat;
	}
	if (EFLocalLobbies::Seats.IsValidIndex(Seat))
	{
		EFLocalLobbies::Seats[Seat] = this;
	}
	else
	{
		EFLocalLobbies::Seats.Add(this);
	}
}

void UEFLocalPlatformProvider::LeaveSeat()
{
	EFLocalLobbies::LeaveOthers(GetLocalUser().UserId, FString());
	if (EFLocalLobbies::Seats.IsValidIndex(Seat) && EFLocalLobbies::Seats[Seat].Get() == this)
	{
		EFLocalLobbies::Seats[Seat].Reset();
	}
}

void UEFLocalPlatformProvider::CreateLobby(const FEFLobbySettings& Settings, FOnLobby OnDone)
{
	Later([Settings, OnDone](UEFLocalPlatformProvider& This)
	{
		const FString Me = This.GetLocalUser().UserId;
		EFLocalLobbies::LeaveOthers(Me, FString());

		EFLocalLobbies::FLobby& Lobby = EFLocalLobbies::Lobbies.AddDefaulted_GetRef();
		Lobby.Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Lobby.OwnerId = Me;
		Lobby.MaxMembers = Settings.MaxMembers;
		Lobby.Visibility = Settings.Visibility;
		Lobby.bClosesWithOwner = Settings.bCloseWhenOwnerLeaves;
		Lobby.Attributes = Settings.Attributes;
		EFLocalLobbies::AddMember(Lobby, This);
		const FEFLobbyInfo Info = EFLocalLobbies::MakeInfo(Lobby, Me);
		OnDone(This.Ok(), Info);
	}, EFLocalLobbies::Cancel(OnDone));
}

void UEFLocalPlatformProvider::FindLobbies(const FEFLobbySearch& Search, FOnLobbies OnDone)
{
	Later([Search, OnDone](UEFLocalPlatformProvider& This)
	{
		TArray<FEFLobbyInfo> Found;
		for (const EFLocalLobbies::FLobby& Lobby : EFLocalLobbies::Lobbies)
		{
			const bool bListed = Lobby.Visibility == EEFLobbyVisibility::Public && Lobby.bJoinable;
			const bool bRoom = Lobby.MaxMembers - Lobby.Members.Num() >= Search.MinOpenSlots;
			const bool bMatches = !Search.Filters.ContainsByPredicate([&Lobby](const FEFLobbyFilter& Filter) { return !EFLobby::Matches(Filter, Lobby.Attributes); });
			if (bListed && bRoom && bMatches && Found.Num() < Search.MaxResults)
			{
				Found.Add(EFLocalLobbies::MakeInfo(Lobby, FString()));
			}
		}
		OnDone(This.Ok(), Found);
	}, EFLocalLobbies::Cancel(OnDone));
}

void UEFLocalPlatformProvider::QueryLobby(const FString& LobbyId, FOnLobby OnDone)
{
	Later([LobbyId, OnDone](UEFLocalPlatformProvider& This)
	{
		const EFLocalLobbies::FLobby* Lobby = EFLocalLobbies::Find(LobbyId);
		OnDone(Lobby ? This.Ok() : EFLocalLobbies::NoSuchLobby(), Lobby ? EFLocalLobbies::MakeInfo(*Lobby, FString()) : FEFLobbyInfo());
	}, EFLocalLobbies::Cancel(OnDone));
}

void UEFLocalPlatformProvider::JoinLobby(const FString& LobbyId, FOnLobby OnDone)
{
	Later([LobbyId, OnDone](UEFLocalPlatformProvider& This)
	{
		const FString Me = This.GetLocalUser().UserId;
		EFLocalLobbies::FLobby* Lobby = EFLocalLobbies::Find(LobbyId);
		if (!Lobby)
		{
			OnDone(EFLocalLobbies::NoSuchLobby(), FEFLobbyInfo());
			return;
		}
		if (!Lobby->FindMember(Me))
		{
			if (!Lobby->bJoinable || (Lobby->Visibility == EEFLobbyVisibility::Private && !Lobby->Invited.Contains(Me)))
			{
				OnDone(EFLocalLobbies::Fail(EFPlatformResultCodes::LobbyLocked, TEXT("the lobby is closed, or the user needs an invite")), FEFLobbyInfo());
				return;
			}
			if (Lobby->Members.Num() >= Lobby->MaxMembers)
			{
				OnDone(EFLocalLobbies::Fail(EFPlatformResultCodes::LobbyFull, TEXT("the lobby is full")), FEFLobbyInfo());
				return;
			}
			EFLocalLobbies::AddMember(*Lobby, This);
			EFLocalLobbies::ReportChange(*Lobby);
			EFLocalLobbies::LeaveOthers(Me, LobbyId);
			// Leaving another lobby may have ended it, which moves the rest of the list.
			Lobby = EFLocalLobbies::Find(LobbyId);
		}
		const FEFLobbyInfo Info = Lobby ? EFLocalLobbies::MakeInfo(*Lobby, Me) : FEFLobbyInfo();
		OnDone(This.Ok(), Info);
	}, EFLocalLobbies::Cancel(OnDone));
}

void UEFLocalPlatformProvider::LeaveLobby(const FString& LobbyId, FOnResult OnDone)
{
	Later([LobbyId, OnDone](UEFLocalPlatformProvider& This)
	{
		EFLocalLobbies::Remove(LobbyId, This.GetLocalUser().UserId, EEFLobbyLeaveReason::Left);
		OnDone(This.Ok());
	}, EFLocalLobbies::Cancel(OnDone));
}

void UEFLocalPlatformProvider::UpdateLobby(const FString& LobbyId, const FEFLobbyUpdate& Update, FOnResult OnDone)
{
	Later([LobbyId, Update, OnDone](UEFLocalPlatformProvider& This)
	{
		EFLocalLobbies::FLobby* Lobby = EFLocalLobbies::Find(LobbyId);
		if (!Lobby || Lobby->OwnerId != This.GetLocalUser().UserId)
		{
			OnDone(Lobby ? EFLocalLobbies::NotOwner() : EFLocalLobbies::NoSuchLobby());
			return;
		}
		Lobby->Visibility = Update.Visibility.Get(Lobby->Visibility);
		Lobby->bJoinable = Update.bJoinable.Get(Lobby->bJoinable);
		Lobby->MaxMembers = Update.MaxMembers.Get(Lobby->MaxMembers);
		EFLocalLobbies::WriteAttributes(Update.Attributes, Lobby->Attributes);
		EFLocalLobbies::ReportChange(*Lobby);
		OnDone(This.Ok());
	}, EFLocalLobbies::Cancel(OnDone));
}

void UEFLocalPlatformProvider::SetLobbyMemberAttributes(const FString& LobbyId, const TMap<FString, FString>& Attributes, FOnResult OnDone)
{
	Later([LobbyId, Attributes, OnDone](UEFLocalPlatformProvider& This)
	{
		const FString Me = This.GetLocalUser().UserId;
		EFLocalLobbies::FLobby* Lobby = EFLocalLobbies::FindJoined(LobbyId, Me);
		if (!Lobby)
		{
			OnDone(EFLocalLobbies::NoSuchLobby());
			return;
		}
		EFLocalLobbies::WriteAttributes(Attributes, Lobby->FindMember(Me)->Attributes);
		EFLocalLobbies::ReportChange(*Lobby);
		OnDone(This.Ok());
	}, EFLocalLobbies::Cancel(OnDone));
}

void UEFLocalPlatformProvider::KickLobbyMember(const FString& LobbyId, const FString& MemberId, FOnResult OnDone)
{
	Later([LobbyId, MemberId, OnDone](UEFLocalPlatformProvider& This)
	{
		EFLocalLobbies::FLobby* Lobby = EFLocalLobbies::Find(LobbyId);
		if (!Lobby || Lobby->OwnerId != This.GetLocalUser().UserId)
		{
			OnDone(Lobby ? EFLocalLobbies::NotOwner() : EFLocalLobbies::NoSuchLobby());
			return;
		}
		const EFLocalLobbies::FMember* Member = Lobby->FindMember(MemberId);
		if (Member && !EFLocalLobbies::bBareStore)
		{
			const TWeakObjectPtr<UEFLocalPlatformProvider> Game = Member->Game;
			Lobby->Invited.Remove(MemberId);
			EFLocalLobbies::Remove(LobbyId, MemberId, EEFLobbyLeaveReason::Kicked);
			if (Game.IsValid())
			{
				Game->NotifyLobbyEnded(LobbyId, EEFLobbyLeaveReason::Kicked);
			}
		}
		OnDone(This.Ok());
	}, EFLocalLobbies::Cancel(OnDone));
}

void UEFLocalPlatformProvider::PromoteLobbyMember(const FString& LobbyId, const FString& MemberId, FOnResult OnDone)
{
	Later([LobbyId, MemberId, OnDone](UEFLocalPlatformProvider& This)
	{
		EFLocalLobbies::FLobby* Lobby = EFLocalLobbies::FindJoined(LobbyId, MemberId);
		if (!Lobby || Lobby->OwnerId != This.GetLocalUser().UserId)
		{
			OnDone(Lobby ? EFLocalLobbies::NotOwner() : EFLocalLobbies::NoSuchLobby());
			return;
		}
		Lobby->OwnerId = MemberId;
		EFLocalLobbies::ReportChange(*Lobby);
		OnDone(This.Ok());
	}, EFLocalLobbies::Cancel(OnDone));
}

void UEFLocalPlatformProvider::InviteToLobby(const FString& LobbyId, const FString& MemberId, FOnResult OnDone)
{
	Later([LobbyId, MemberId, OnDone](UEFLocalPlatformProvider& This)
	{
		const FEFPlatformUser From = This.GetLocalUser();
		EFLocalLobbies::FLobby* Lobby = EFLocalLobbies::FindJoined(LobbyId, From.UserId);
		if (!Lobby)
		{
			OnDone(EFLocalLobbies::NoSuchLobby());
			return;
		}
		for (const TWeakObjectPtr<UEFLocalPlatformProvider>& Candidate : EFLocalLobbies::Seats)
		{
			UEFLocalPlatformProvider* Game = Candidate.Get();
			if (Game && Game->GetLocalUser().UserId == MemberId)
			{
				EFLocalLobbies::Invite(*Lobby, From, *Game);
				OnDone(This.Ok());
				return;
			}
		}
		OnDone(EFLocalLobbies::Fail(EFPlatformResultCodes::NotFound, TEXT("no player with this id is running")));
	}, EFLocalLobbies::Cancel(OnDone));
}

void UEFLocalPlatformProvider::ShowLobbyInviteUI(const FString& LobbyId, FOnResult OnDone)
{
	Later([LobbyId, OnDone](UEFLocalPlatformProvider& This)
	{
		const FEFPlatformUser From = This.GetLocalUser();
		EFLocalLobbies::FLobby* Lobby = EFLocalLobbies::FindJoined(LobbyId, From.UserId);
		if (!Lobby)
		{
			OnDone(EFLocalLobbies::NoSuchLobby());
			return;
		}
		const TArray<TWeakObjectPtr<UEFLocalPlatformProvider>> Players = EFLocalLobbies::Seats;
		for (const TWeakObjectPtr<UEFLocalPlatformProvider>& Player : Players)
		{
			if (Player.IsValid() && !Lobby->FindMember(Player->GetLocalUser().UserId))
			{
				EFLocalLobbies::Invite(*Lobby, From, *Player);
			}
		}
		OnDone(This.Ok());
	}, EFLocalLobbies::Cancel(OnDone));
}

bool UEFLocalPlatformProvider::GetLobby(const FString& LobbyId, FEFLobbyInfo& OutLobby) const
{
	const FString Me = GetLocalUser().UserId;
	const EFLocalLobbies::FLobby* Lobby = EFLocalLobbies::FindJoined(LobbyId, Me);
	if (Lobby)
	{
		OutLobby = EFLocalLobbies::MakeInfo(*Lobby, Me);
	}
	return Lobby != nullptr;
}

FString UEFLocalPlatformProvider::GetListenServerAddress() const
{
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	UNetDriver* Driver = World ? World->GetNetDriver() : nullptr;

	// The driver listens on every address of the machine ("0.0.0.0:7777"); the port is what matters.
	const FString Address = Driver ? Driver->LowLevelGetNetworkNumber() : FString();
	int32 Colon = INDEX_NONE;
	return Address.FindLastChar(TEXT(':'), Colon) ? TEXT("127.0.0.1") + Address.RightChop(Colon) : FString();
}
