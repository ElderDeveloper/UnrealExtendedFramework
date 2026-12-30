// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Platform/ESteamPlatformLobbies.h"

#include "Async/EFCallContext.h"
#include "HAL/PlatformTime.h"
#include "Misc/Parse.h"
#include "Platform/ESteamPlatformProvider.h"
#include "Shared/ESteamLog.h"
#include "Social/ESteamFriendsSubsystem.h"
#include "Utils/ESteamUtilsSubsystem.h"

namespace ESteamPlatformLobbiesPrivate
{
	/** A member attribute with the keys of the member's other attributes, separated by spaces. */
	const TCHAR* const KeysKey = TEXT("EF_KEYS");

	constexpr float CallTimeoutSeconds = 30.f;

	/** A query only looks at a lobby before joining it; after this long the join itself has to show. */
	constexpr float QueryTimeoutSeconds = 5.f;

	/** Lobbies fetched when Steam cannot apply every filter of a search. */
	constexpr int32 MaxUnfilteredResults = 200;

	FEFResult Ok()
	{
		return FEFResult::Success(UESteamPlatformProvider::ProviderName);
	}

	FEFResult Fail(const TCHAR* Code, const FString& Message, bool bRetryable = false)
	{
		return FEFResult::Failure(UESteamPlatformProvider::ProviderName, Code, Message, bRetryable);
	}

	FEFResult BadId(const FString& Id, const TCHAR* What)
	{
		return FEFResult::InvalidArgument(UESteamPlatformProvider::ProviderName, FString::Printf(TEXT("'%s' is no Steam %s."), *Id, What));
	}

	FEFResult Refused(const TCHAR* Call)
	{
		return Fail(EFResultCodes::Failed, FString::Printf(TEXT("Steam refused %s."), Call), /*bRetryable*/ true);
	}

	EESteamLobbyType ToLobbyType(EEFLobbyVisibility Visibility)
	{
		switch (Visibility)
		{
		case EEFLobbyVisibility::Public:      return EESteamLobbyType::Public;
		case EEFLobbyVisibility::FriendsOnly: return EESteamLobbyType::FriendsOnly;
		default:                              return EESteamLobbyType::Private;
		}
	}

	EEFLobbyLeaveReason ToLeaveReason(EESteamChatMemberStateChange StateChange)
	{
		switch (StateChange)
		{
		case EESteamChatMemberStateChange::Disconnected: return EEFLobbyLeaveReason::Disconnected;
		case EESteamChatMemberStateChange::Kicked:
		case EESteamChatMemberStateChange::Banned:       return EEFLobbyLeaveReason::Kicked;
		default:                                         return EEFLobbyLeaveReason::Left;
		}
	}

	/** Adds Filter to Steam's next search. Returns false when Steam cannot apply it the way the platform layer means it. */
	bool AddFilter(UESteamMatchmakingSubsystem& Matchmaking, const FEFLobbyFilter& Filter)
	{
		if (Filter.Op == EEFLobbyFilterOp::Equal)
		{
			Matchmaking.AddRequestLobbyListStringFilter(Filter.Key, Filter.Value, EESteamLobbyComparison::Equal);
			return true;
		}

		// Steam compares numbers as int32. NotEqual stays here, because lobbies without the attribute must match.
		const int32 Number = FCString::Atoi(*Filter.Value);
		if (Filter.Op == EEFLobbyFilterOp::NotEqual || LexToString(Number) != Filter.Value)
		{
			return false;
		}
		EESteamLobbyComparison Comparison = EESteamLobbyComparison::LessThan;
		switch (Filter.Op)
		{
		case EEFLobbyFilterOp::LessOrEqual:    Comparison = EESteamLobbyComparison::EqualToOrLessThan; break;
		case EEFLobbyFilterOp::Greater:        Comparison = EESteamLobbyComparison::GreaterThan; break;
		case EEFLobbyFilterOp::GreaterOrEqual: Comparison = EESteamLobbyComparison::EqualToOrGreaterThan; break;
		default:                               break;
		}
		Matchmaking.AddRequestLobbyListNumericalFilter(Filter.Key, Number, Comparison);
		return true;
	}
}

using namespace ESteamPlatformLobbiesPrivate;

// Lifecycle

void UESteamPlatformLobbies::Start(UESteamPlatformProvider& InProvider, UESteamMatchmakingSubsystem* InMatchmaking, UESteamFriendsSubsystem* InFriends, UESteamUtilsSubsystem* InUtils)
{
	Provider = &InProvider;
	Matchmaking = InMatchmaking;
	Friends = InFriends;
	Utils = InUtils;
	if (InMatchmaking)
	{
		InMatchmaking->OnLobbyCreated.AddUniqueDynamic(this, &UESteamPlatformLobbies::HandleLobbyCreated);
		InMatchmaking->OnLobbyEntered.AddUniqueDynamic(this, &UESteamPlatformLobbies::HandleLobbyEntered);
		InMatchmaking->OnLobbyListReceived.AddUniqueDynamic(this, &UESteamPlatformLobbies::HandleLobbyListReceived);
		InMatchmaking->OnLobbyDataUpdated.AddUniqueDynamic(this, &UESteamPlatformLobbies::HandleLobbyDataUpdated);
		InMatchmaking->OnLobbyMemberStateChanged.AddUniqueDynamic(this, &UESteamPlatformLobbies::HandleLobbyMemberStateChanged);
		InMatchmaking->OnLobbyKicked.AddUniqueDynamic(this, &UESteamPlatformLobbies::HandleLobbyKicked);
		InMatchmaking->OnLobbyInviteReceived.AddUniqueDynamic(this, &UESteamPlatformLobbies::HandleLobbyInviteReceived);
	}
	if (InFriends)
	{
		InFriends->OnLobbyJoinRequested.AddUniqueDynamic(this, &UESteamPlatformLobbies::HandleLobbyJoinRequested);
		InFriends->OnPersonaStateChanged.AddUniqueDynamic(this, &UESteamPlatformLobbies::HandlePersonaStateChanged);
	}
}

void UESteamPlatformLobbies::Stop()
{
	if (UESteamMatchmakingSubsystem* Steam = Matchmaking.Get())
	{
		Steam->OnLobbyCreated.RemoveDynamic(this, &UESteamPlatformLobbies::HandleLobbyCreated);
		Steam->OnLobbyEntered.RemoveDynamic(this, &UESteamPlatformLobbies::HandleLobbyEntered);
		Steam->OnLobbyListReceived.RemoveDynamic(this, &UESteamPlatformLobbies::HandleLobbyListReceived);
		Steam->OnLobbyDataUpdated.RemoveDynamic(this, &UESteamPlatformLobbies::HandleLobbyDataUpdated);
		Steam->OnLobbyMemberStateChanged.RemoveDynamic(this, &UESteamPlatformLobbies::HandleLobbyMemberStateChanged);
		Steam->OnLobbyKicked.RemoveDynamic(this, &UESteamPlatformLobbies::HandleLobbyKicked);
		Steam->OnLobbyInviteReceived.RemoveDynamic(this, &UESteamPlatformLobbies::HandleLobbyInviteReceived);
	}
	if (UESteamFriendsSubsystem* FriendsSubsystem = Friends.Get())
	{
		FriendsSubsystem->OnLobbyJoinRequested.RemoveDynamic(this, &UESteamPlatformLobbies::HandleLobbyJoinRequested);
		FriendsSubsystem->OnPersonaStateChanged.RemoveDynamic(this, &UESteamPlatformLobbies::HandlePersonaStateChanged);
	}
	FailAllCalls(FEFResult::Cancelled(UESteamPlatformProvider::ProviderName));
	LeaveCurrent();
}

void UESteamPlatformLobbies::HandleSteamShutdown()
{
	AbandonedCalls.Reset();
	FailAllCalls(Fail(EFResultCodes::NotAvailable, TEXT("The Steam client shut down before answering."), /*bRetryable*/ true));
	HandleEnded(EEFLobbyLeaveReason::Disconnected);
}

void UESteamPlatformLobbies::TickTimeouts()
{
	const double Now = FPlatformTime::Seconds();
	TArray<int64> Expired;
	for (const FCall& Call : Calls)
	{
		if (Call.DeadlineSeconds <= Now)
		{
			Expired.Add(Call.Id);
		}
	}
	for (const int64 Id : Expired)
	{
		const FCall* Call = Calls.FindByPredicate([Id](const FCall& Candidate) { return Candidate.Id == Id; });
		if (Call && (Call->Kind == ECall::Create || Call->Kind == ECall::Join))
		{
			AbandonedCalls.Add(Id);
		}
		FailCall(Id, FEFResult::TimedOut(UESteamPlatformProvider::ProviderName, Call && Call->Kind == ECall::Query ? QueryTimeoutSeconds : CallTimeoutSeconds));
	}
}

// Calls

UESteamPlatformLobbies::FCall& UESteamPlatformLobbies::AddCall(ECall Kind, float TimeoutSeconds)
{
	FCall& Call = Calls.AddDefaulted_GetRef();
	Call.Id = EFCallContext::New();
	Call.Kind = Kind;
	Call.DeadlineSeconds = FPlatformTime::Seconds() + TimeoutSeconds;
	return Call;
}

bool UESteamPlatformLobbies::TakeCall(int64 Id, FCall& OutCall)
{
	const int32 Index = Calls.IndexOfByPredicate([Id](const FCall& Call) { return Call.Id == Id; });
	if (Index == INDEX_NONE)
	{
		return false;
	}
	OutCall = MoveTemp(Calls[Index]);
	Calls.RemoveAt(Index);
	return true;
}

bool UESteamPlatformLobbies::TakeAnsweredCall(ECall Kind, FCall& OutCall)
{
	// A broadcast without a context answers a request somebody else made.
	const int64 Context = EFCallContext::GetActive();
	const bool bOurs = Context != 0 && Calls.ContainsByPredicate([Context, Kind](const FCall& Call) { return Call.Id == Context && Call.Kind == Kind; });
	return bOurs && TakeCall(Context, OutCall);
}

void UESteamPlatformLobbies::Answer(const FCall& Call, const FEFResult& Result, const FEFLobbyInfo& Lobby)
{
	if (Call.OnLobby)
	{
		Call.OnLobby(Result, Lobby);
	}
	else if (Call.OnLobbies)
	{
		Call.OnLobbies(Result, TArray<FEFLobbyInfo>());
	}
}

void UESteamPlatformLobbies::FailCall(int64 Id, const FEFResult& Result)
{
	FCall Call;
	if (TakeCall(Id, Call))
	{
		Answer(Call, Result);
	}
}

void UESteamPlatformLobbies::FailAllCalls(const FEFResult& Result)
{
	const TArray<FCall> Pending = MoveTemp(Calls);
	Calls.Reset();
	for (const FCall& Call : Pending)
	{
		Answer(Call, Result);
	}
}

// Entering and leaving

void UESteamPlatformLobbies::Enter(FESteamId Lobby)
{
	Current = Lobby;
	MemberKeys.Reset();
	RequestedNames.Reset();
}

void UESteamPlatformLobbies::LeaveCurrent()
{
	UESteamMatchmakingSubsystem* Steam = Matchmaking.Get();
	if (Steam && Current.IsValid())
	{
		Steam->LeaveLobby(Current);
	}
	Enter(FESteamId());
}

void UESteamPlatformLobbies::HandleEnded(EEFLobbyLeaveReason Reason)
{
	const FESteamId Lobby = Current;
	Enter(FESteamId());
	if (Lobby.IsValid() && Provider.IsValid())
	{
		Provider->NotifyLobbyEnded(Lobby.ToString(), Reason);
	}
}

void UESteamPlatformLobbies::Create(const FEFLobbySettings& Settings, FOnLobby OnDone)
{
	LeaveCurrent();
	FCall& Call = AddCall(ECall::Create, CallTimeoutSeconds);
	Call.Settings = Settings;
	Call.OnLobby = MoveTemp(OnDone);
	const int64 Id = Call.Id;
	EFCallContext::FScope Scope(Id);
	if (!Matchmaking.IsValid() || !Matchmaking->CreateLobby(ToLobbyType(Settings.Visibility), Settings.MaxMembers))
	{
		FailCall(Id, Refused(TEXT("CreateLobby")));
	}
}

void UESteamPlatformLobbies::HandleLobbyCreated(bool bSuccess, FESteamId LobbyId)
{
	UESteamMatchmakingSubsystem* Steam = Matchmaking.Get();
	FCall Call;
	if (!Steam || !TakeAnsweredCall(ECall::Create, Call))
	{
		if (Steam && bSuccess && AbandonedCalls.Remove(EFCallContext::GetActive()) > 0)
		{
			Steam->LeaveLobby(LobbyId);
		}
		return;
	}
	if (!bSuccess || !LobbyId.IsValid())
	{
		Answer(Call, Fail(EFResultCodes::Failed, TEXT("Steam could not create the lobby."), /*bRetryable*/ true));
		return;
	}

	Enter(LobbyId);
	for (const TPair<FString, FString>& Pair : Call.Settings.Attributes)
	{
		if (!Steam->SetLobbyData(LobbyId, Pair.Key, Pair.Value))
		{
			LeaveCurrent();
			Answer(Call, Refused(TEXT("SetLobbyData")));
			return;
		}
	}
	Answer(Call, Ok(), MakeInfo(LobbyId, /*bWithMembers*/ true));
}

void UESteamPlatformLobbies::Join(const FString& LobbyId, FOnLobby OnDone)
{
	const FESteamId Lobby = FESteamId::FromString(LobbyId);
	if (!Lobby.IsValid())
	{
		OnDone(BadId(LobbyId, TEXT("lobby id")), FEFLobbyInfo());
		return;
	}
	LeaveCurrent();
	FCall& Call = AddCall(ECall::Join, CallTimeoutSeconds);
	Call.LobbyId = Lobby;
	Call.OnLobby = MoveTemp(OnDone);
	const int64 Id = Call.Id;
	EFCallContext::FScope Scope(Id);
	if (!Matchmaking.IsValid() || !Matchmaking->JoinLobby(Lobby))
	{
		FailCall(Id, Refused(TEXT("JoinLobby")));
	}
}

void UESteamPlatformLobbies::HandleLobbyEntered(bool bSuccess, FESteamId LobbyId)
{
	UESteamMatchmakingSubsystem* Steam = Matchmaking.Get();
	FCall Call;
	if (!Steam || !TakeAnsweredCall(ECall::Join, Call))
	{
		if (Steam && bSuccess && AbandonedCalls.Remove(EFCallContext::GetActive()) > 0)
		{
			Steam->LeaveLobby(LobbyId);
		}
		return;
	}
	if (!bSuccess)
	{
		Answer(Call, MakeEnterProblem(Steam->GetLastLobbyEnterResponse()));
		return;
	}
	Enter(LobbyId);
	Answer(Call, Ok(), MakeInfo(LobbyId, /*bWithMembers*/ true));
}

FEFResult UESteamPlatformLobbies::MakeEnterProblem(EESteamLobbyEnterResponse Response)
{
	switch (Response)
	{
	case EESteamLobbyEnterResponse::DoesntExist:
		return Fail(EFPlatformResultCodes::NotFound, TEXT("The lobby does not exist any more."));
	case EESteamLobbyEnterResponse::NotAllowed:
		return Fail(EFPlatformResultCodes::LobbyLocked, TEXT("The lobby is closed, or the user needs an invite."));
	case EESteamLobbyEnterResponse::Full:
		return Fail(EFPlatformResultCodes::LobbyFull, TEXT("The lobby is full."), /*bRetryable*/ true);
	case EESteamLobbyEnterResponse::Banned:
		return Fail(EFPlatformResultCodes::LobbyKicked, TEXT("The user is banned from the lobby."));
	case EESteamLobbyEnterResponse::MemberBlockedYou:
	case EESteamLobbyEnterResponse::YouBlockedMember:
		return Fail(EFPlatformResultCodes::LobbyLocked, TEXT("The user and a member of the lobby have blocked each other."));
	case EESteamLobbyEnterResponse::Limited:
	case EESteamLobbyEnterResponse::ClanDisabled:
	case EESteamLobbyEnterResponse::CommunityBan:
		return Fail(EFResultCodes::Failed, TEXT("Steam does not let this account join lobbies (a limited account, or a community ban)."));
	case EESteamLobbyEnterResponse::RateLimitExceeded:
		return Fail(EFResultCodes::Failed, TEXT("Too many lobbies were joined in a short time."), /*bRetryable*/ true);
	default:
		return Fail(EFResultCodes::Failed, TEXT("Steam could not join the lobby."), /*bRetryable*/ true);
	}
}

void UESteamPlatformLobbies::Leave(const FString& LobbyId, FOnResult OnDone)
{
	if (Current.IsValid() && Current.ToString() == LobbyId)
	{
		LeaveCurrent();
	}
	OnDone(Ok());
}

// Finding and reading

void UESteamPlatformLobbies::Find(const FEFLobbySearch& Search, FOnLobbies OnDone)
{
	UESteamMatchmakingSubsystem* Steam = Matchmaking.Get();
	if (!Steam)
	{
		OnDone(Refused(TEXT("RequestLobbyList")), TArray<FEFLobbyInfo>());
		return;
	}

	// Steam sorts by distance either way; without this, friends far away and their join codes are not found.
	Steam->AddRequestLobbyListDistanceFilter(EESteamLobbyDistanceFilter::Worldwide);
	if (Search.MinOpenSlots > 0)
	{
		Steam->AddRequestLobbyListFilterSlotsAvailable(Search.MinOpenSlots);
	}
	bool bSteamFilters = true;
	for (const FEFLobbyFilter& Filter : Search.Filters)
	{
		bSteamFilters &= AddFilter(*Steam, Filter);
	}
	Steam->AddRequestLobbyListResultCountFilter(bSteamFilters ? Search.MaxResults : MaxUnfilteredResults);

	FCall& Call = AddCall(ECall::Find, CallTimeoutSeconds);
	Call.OnLobbies = MoveTemp(OnDone);
	const int64 Id = Call.Id;
	EFCallContext::FScope Scope(Id);
	if (!Steam->RequestLobbyList())
	{
		FailCall(Id, Refused(TEXT("RequestLobbyList")));
	}
}

void UESteamPlatformLobbies::HandleLobbyListReceived(bool bSuccess, const TArray<FESteamId>& Lobbies)
{
	FCall Call;
	if (!TakeAnsweredCall(ECall::Find, Call))
	{
		return;
	}
	TArray<FEFLobbyInfo> Found;
	for (const FESteamId& Lobby : Lobbies)
	{
		Found.Add(MakeInfo(Lobby, /*bWithMembers*/ false));
	}
	Call.OnLobbies(bSuccess ? Ok() : Fail(EFResultCodes::Failed, TEXT("Steam could not search for lobbies."), /*bRetryable*/ true), Found);
}

void UESteamPlatformLobbies::Query(const FString& LobbyId, FOnLobby OnDone)
{
	UESteamMatchmakingSubsystem* Steam = Matchmaking.Get();
	const FESteamId Lobby = FESteamId::FromString(LobbyId);
	if (!Steam || !Lobby.IsValid())
	{
		OnDone(BadId(LobbyId, TEXT("lobby id")), FEFLobbyInfo());
		return;
	}
	if (Lobby == Current)
	{
		// Steam keeps this one up to date by itself, and does not take requests for it.
		OnDone(Ok(), MakeInfo(Lobby, /*bWithMembers*/ true));
		return;
	}

	FCall& Call = AddCall(ECall::Query, QueryTimeoutSeconds);
	Call.LobbyId = Lobby;
	Call.OnLobby = MoveTemp(OnDone);
	const int64 Id = Call.Id;
	if (!Steam->RequestLobbyData(Lobby))
	{
		// Nothing was sent, so nothing will come. Steam may still know the lobby, e.g. from a search.
		const FEFLobbyInfo Known = MakeInfo(Lobby, /*bWithMembers*/ false);
		FCall Unsent;
		if (TakeCall(Id, Unsent))
		{
			Answer(Unsent, Known.Attributes.Num() > 0 ? Ok() : Refused(TEXT("RequestLobbyData")), Known);
		}
	}
}

void UESteamPlatformLobbies::AnswerQueries(FESteamId Lobby, bool bFound)
{
	TArray<int64> Ids;
	for (const FCall& Call : Calls)
	{
		if (Call.Kind == ECall::Query && Call.LobbyId == Lobby)
		{
			Ids.Add(Call.Id);
		}
	}
	for (const int64 Id : Ids)
	{
		FCall Call;
		if (TakeCall(Id, Call))
		{
			Answer(Call, bFound ? Ok() : MakeEnterProblem(EESteamLobbyEnterResponse::DoesntExist), bFound ? MakeInfo(Lobby, /*bWithMembers*/ false) : FEFLobbyInfo());
		}
	}
}

FEFLobbyInfo UESteamPlatformLobbies::MakeInfo(FESteamId Lobby, bool bWithMembers) const
{
	FEFLobbyInfo Info;
	Info.Id = FEFLobbyId(UESteamPlatformProvider::ProviderName, Lobby.ToString());
	const UESteamMatchmakingSubsystem* Steam = Matchmaking.Get();
	if (!Steam)
	{
		return Info;
	}

	TMap<FString, FString> Data;
	Steam->GetAllLobbyData(Lobby, Data);
	for (const TPair<FString, FString>& Pair : Data)
	{
		Info.Attributes.Add(EFLobby::NormalizeKey(Pair.Key), Pair.Value);
	}
	Info.MemberCount = Steam->GetNumLobbyMembers(Lobby);
	Info.MaxMembers = Steam->GetLobbyMemberLimit(Lobby);
	if (!bWithMembers)
	{
		return Info;
	}

	const FESteamId Owner = Steam->GetLobbyOwner(Lobby);
	Info.OwnerId = Owner.IsValid() ? Owner.ToString() : FString();
	for (int32 Index = 0; Index < Info.MemberCount; ++Index)
	{
		const FESteamId User = Steam->GetLobbyMemberByIndex(Lobby, Index);
		if (!User.IsValid())
		{
			continue;
		}
		FEFLobbyMember& Member = Info.Members.AddDefaulted_GetRef();
		Member.UserId = User.ToString();

		UESteamFriendsSubsystem* FriendsSubsystem = Friends.Get();
		Member.DisplayName = FriendsSubsystem ? FriendsSubsystem->GetFriendPersonaName(User) : FString();
		if (Member.DisplayName.IsEmpty() || Member.DisplayName == TEXT("[unknown]"))
		{
			// Steam has not loaded the name yet. Meanwhile there is the one the member's own game publishes.
			Member.DisplayName.Reset();
			if (FriendsSubsystem && !RequestedNames.Contains(User))
			{
				RequestedNames.Add(User);
				FriendsSubsystem->RequestUserInformation(User, /*bRequireNameOnly*/ true);
			}
		}

		TArray<FString> Keys;
		Steam->GetLobbyMemberData(Lobby, User, KeysKey).ParseIntoArray(Keys, TEXT(" "));
		for (const FString& Key : Keys)
		{
			Member.Attributes.Add(EFLobby::NormalizeKey(Key), Steam->GetLobbyMemberData(Lobby, User, Key));
		}
	}
	return Info;
}

bool UESteamPlatformLobbies::Get(const FString& LobbyId, FEFLobbyInfo& OutLobby) const
{
	if (!Current.IsValid() || Current.ToString() != LobbyId)
	{
		return false;
	}
	OutLobby = MakeInfo(Current, /*bWithMembers*/ true);
	// Steam forgets the members of a lobby it dropped the user from.
	return OutLobby.Members.Num() > 0;
}

// Changing the lobby

bool UESteamPlatformLobbies::RequireCurrent(const FString& LobbyId, const FOnResult& OnDone) const
{
	if (Matchmaking.IsValid() && Current.IsValid() && Current.ToString() == LobbyId)
	{
		return true;
	}
	OnDone(Fail(EFPlatformResultCodes::NotInLobby, TEXT("The user is not in this lobby any more.")));
	return false;
}

void UESteamPlatformLobbies::Update(const FString& LobbyId, const FEFLobbyUpdate& Changes, FOnResult OnDone)
{
	if (!RequireCurrent(LobbyId, OnDone))
	{
		return;
	}
	UESteamMatchmakingSubsystem* Steam = Matchmaking.Get();
	bool bAccepted = true;
	if (Changes.Visibility.IsSet())
	{
		bAccepted &= Steam->SetLobbyType(Current, ToLobbyType(Changes.Visibility.GetValue()));
	}
	if (Changes.bJoinable.IsSet())
	{
		bAccepted &= Steam->SetLobbyJoinable(Current, Changes.bJoinable.GetValue());
	}
	if (Changes.MaxMembers.IsSet())
	{
		bAccepted &= Steam->SetLobbyMemberLimit(Current, Changes.MaxMembers.GetValue());
	}
	for (const TPair<FString, FString>& Pair : Changes.Attributes)
	{
		if (!Pair.Value.IsEmpty())
		{
			bAccepted &= Steam->SetLobbyData(Current, Pair.Key, Pair.Value);
		}
		else if (!Steam->GetLobbyData(Current, Pair.Key).IsEmpty())
		{
			bAccepted &= Steam->DeleteLobbyData(Current, Pair.Key);
		}
	}
	OnDone(bAccepted ? Ok() : Fail(EFResultCodes::Failed, TEXT("Steam refused a change to the lobby; only its owner can make them.")));
}

void UESteamPlatformLobbies::SetMemberAttributes(const FString& LobbyId, const TMap<FString, FString>& Attributes, FOnResult OnDone)
{
	if (!RequireCurrent(LobbyId, OnDone))
	{
		return;
	}
	UESteamMatchmakingSubsystem* Steam = Matchmaking.Get();
	for (const TPair<FString, FString>& Pair : Attributes)
	{
		Steam->SetLobbyMemberData(Current, Pair.Key, Pair.Value);
		if (Pair.Value.IsEmpty())
		{
			MemberKeys.Remove(Pair.Key);
		}
		else
		{
			MemberKeys.AddUnique(Pair.Key);
		}
	}
	// Steam sends all of these to the other members in one go.
	Steam->SetLobbyMemberData(Current, KeysKey, FString::Join(MemberKeys, TEXT(" ")));
	OnDone(Ok());
}

void UESteamPlatformLobbies::Promote(const FString& LobbyId, const FString& UserId, FOnResult OnDone)
{
	if (!RequireCurrent(LobbyId, OnDone))
	{
		return;
	}
	const FESteamId User = FESteamId::FromString(UserId);
	if (!User.IsValid())
	{
		OnDone(BadId(UserId, TEXT("user id")));
		return;
	}
	OnDone(Matchmaking->SetLobbyOwner(Current, User) ? Ok() : Refused(TEXT("SetLobbyOwner")));
}

void UESteamPlatformLobbies::Invite(const FString& LobbyId, const FString& UserId, FOnResult OnDone)
{
	if (!RequireCurrent(LobbyId, OnDone))
	{
		return;
	}
	const FESteamId User = FESteamId::FromString(UserId);
	if (!User.IsValid())
	{
		OnDone(BadId(UserId, TEXT("user id")));
		return;
	}
	OnDone(Matchmaking->InviteUserToLobby(Current, User) ? Ok() : Refused(TEXT("InviteUserToLobby")));
}

void UESteamPlatformLobbies::ShowInviteUI(const FString& LobbyId, FOnResult OnDone)
{
	if (!RequireCurrent(LobbyId, OnDone))
	{
		return;
	}
	UESteamFriendsSubsystem* FriendsSubsystem = Friends.Get();
	const UESteamUtilsSubsystem* UtilsSubsystem = Utils.Get();
	if (!FriendsSubsystem || !UtilsSubsystem || !UtilsSubsystem->IsOverlayEnabled())
	{
		OnDone(Fail(EFResultCodes::NotAvailable, TEXT("The Steam overlay is turned off, or not ready yet."), /*bRetryable*/ true));
		return;
	}
	FriendsSubsystem->ActivateGameOverlayInviteToLobby(Current);
	OnDone(Ok());
}

// What Steam reports

void UESteamPlatformLobbies::HandleLobbyDataUpdated(FESteamId LobbyId, FESteamId MemberId, bool bSuccess)
{
	if (LobbyId == Current && Provider.IsValid())
	{
		Provider->NotifyLobbyChanged(LobbyId.ToString());
	}
	if (MemberId == LobbyId)
	{
		AnswerQueries(LobbyId, bSuccess);
	}
}

void UESteamPlatformLobbies::HandleLobbyMemberStateChanged(FESteamId LobbyId, FESteamId UserId, bool bEntered, EESteamChatMemberStateChange StateChange)
{
	if (!Current.IsValid() || LobbyId != Current || !Provider.IsValid())
	{
		return;
	}
	if (bEntered)
	{
		Provider->NotifyLobbyChanged(LobbyId.ToString());
	}
	else if (UserId.ToString() == Provider->GetLocalUser().UserId)
	{
		HandleEnded(ToLeaveReason(StateChange));
	}
	else
	{
		Provider->NotifyLobbyMemberLeft(LobbyId.ToString(), UserId.ToString(), ToLeaveReason(StateChange));
	}
}

void UESteamPlatformLobbies::HandleLobbyKicked(FESteamId LobbyId, FESteamId AdminId, bool bKickedDueToDisconnect)
{
	if (Current.IsValid() && LobbyId == Current)
	{
		HandleEnded(bKickedDueToDisconnect ? EEFLobbyLeaveReason::Disconnected : EEFLobbyLeaveReason::Kicked);
	}
}

void UESteamPlatformLobbies::HandleLobbyInviteReceived(FESteamId FriendId, FESteamId LobbyId)
{
	if (Provider.IsValid())
	{
		Provider->NotifyLobbyInviteReceived(LobbyId.ToString(), FriendId.ToString(), Friends.IsValid() ? Friends->GetFriendPersonaName(FriendId) : FString());
	}
}

void UESteamPlatformLobbies::HandleLobbyJoinRequested(FESteamId LobbyId, FESteamId FriendId)
{
	if (Provider.IsValid())
	{
		// Steam names no friend when the user joined from somewhere else, e.g. a link.
		Provider->NotifyLobbyInviteAccepted(LobbyId.ToString(), FriendId.IsValid() ? FriendId.ToString() : FString(),
			FriendId.IsValid() && Friends.IsValid() ? Friends->GetFriendPersonaName(FriendId) : FString());
	}
}

void UESteamPlatformLobbies::HandlePersonaStateChanged(FESteamId SteamId, int32 ChangeFlags)
{
	if (Current.IsValid() && RequestedNames.Contains(SteamId) && Provider.IsValid())
	{
		Provider->NotifyLobbyChanged(Current.ToString());
	}
}

FESteamId UESteamPlatformLobbies::FindLobbyOnCommandLine(const TCHAR* CommandLine)
{
	FString Lobby;
	return FParse::Value(CommandLine, TEXT("+connect_lobby "), Lobby) ? FESteamId::FromString(Lobby) : FESteamId();
}
