// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Platform/EEOSPlatformLobbies.h"

#include "Async/EFCallContext.h"
#include "Engine/EngineBaseTypes.h"
#include "HAL/PlatformTime.h"
#include "Misc/EngineVersionComparison.h"
#include "OnlineSessionSettings.h"
#include "Platform/EEOSPlatformProvider.h"
#include "Sessions/EEOSCapacity.h"
#include "Sessions/EEOSLobbySubsystem.h"
#include "Sessions/EEOSSessionSubsystem.h"
#include "Shared/EEOSBlueprintLibrary.h"
#include "Shared/EEOSLog.h"
#include "Shared/EEOSNativeOperation.h"
#include "Shared/EEOSSettings.h"
#include "UI/EEOSUISubsystem.h"

namespace EEOSPlatformLobbiesPrivate
{
	constexpr float CallTimeoutSeconds = 30.f;

	/** A query only looks at a lobby before joining it; after this long the join itself has to show. */
	constexpr float QueryTimeoutSeconds = 8.f;

	/** How old a search result may be to answer a query, so that finding a lobby and joining it at once takes no second look. */
	constexpr double QueryFreshSeconds = 3.0;

	/** How long a lobby from a search is joined without looking it up again. */
	constexpr double JoinFreshSeconds = 30.0;

	/** The same for a lobby from an invite. */
	constexpr double InviteFreshSeconds = 3600.0;

	/** Lobbies kept for joining: the largest search and some invites. */
	constexpr int32 MaxKnownLobbies = 220;

	constexpr int32 MaxKnownInvites = 50;

	/** EOS_LOBBY_MAX_SEARCH_RESULTS, for searches with filters EOS does not apply. */
	constexpr int32 MaxUnfilteredResults = 200;

	/** How often a join is tried when EOS cannot check the lobby first, e.g. because another search runs. */
	constexpr int32 MaxJoinAttempts = 3;

	FEFResult Ok()
	{
		return FEFResult::Success(UEEOSPlatformProvider::ProviderName);
	}

	FEFResult Fail(const TCHAR* Code, const FString& Message, bool bRetryable = false)
	{
		return FEFResult::Failure(UEEOSPlatformProvider::ProviderName, Code, Message, bRetryable);
	}

	FEFResult NotInLobby()
	{
		return Fail(EFPlatformResultCodes::NotInLobby, TEXT("The user is not in this lobby any more."));
	}

	FEFResult NotFound()
	{
		return Fail(EFPlatformResultCodes::NotFound, TEXT("EOS does not show the user this lobby: it is gone, full, or needs an invite."));
	}

	/** Attributes of the game and the lobby layer, without the ones the online subsystem keeps for itself. */
	TMap<FString, FString> ReadAttributes(const FSessionSettings& Settings)
	{
		TMap<FString, FString> Attributes;
		for (const TPair<FName, FOnlineSessionSetting>& Pair : Settings)
		{
			if (!EEOSCapacity::IsReservedAttribute(Pair.Key))
			{
				Attributes.Add(EFLobby::NormalizeKey(Pair.Key.ToString()), Pair.Value.Data.ToString());
			}
		}
		return Attributes;
	}

	/** An attribute the game cannot use on EOS, or empty. */
	FString FindReservedKey(const TMap<FString, FString>& Attributes)
	{
		for (const TPair<FString, FString>& Pair : Attributes)
		{
			if (EEOSCapacity::IsReservedAttribute(FName(*Pair.Key)))
			{
				return Pair.Key;
			}
		}
		return FString();
	}

	FEFResult MakeReservedProblem(const FString& Key)
	{
		return FEFResult::InvalidArgument(UEEOSPlatformProvider::ProviderName, FString::Printf(TEXT("the attribute key '%s' is taken by the engine's EOS lobbies"), *Key));
	}
}

// ── Lifetime ────────────────────────────────────────────────────────────────

void UEEOSPlatformLobbies::Start(UEEOSPlatformProvider& InProvider, UEEOSLobbySubsystem* InLobbies, UEEOSSessionSubsystem* InSessions, UEEOSUISubsystem* InUI)
{
	Provider = &InProvider;
	Lobbies = InLobbies;
	Sessions = InSessions;
	UI = InUI;
	if (InLobbies)
	{
		InLobbies->OnLobbyCreated.AddUniqueDynamic(this, &UEEOSPlatformLobbies::HandleLobbyCreated);
		InLobbies->OnLobbyJoined.AddUniqueDynamic(this, &UEEOSPlatformLobbies::HandleLobbyJoined);
		InLobbies->OnLobbyDestroyed.AddUniqueDynamic(this, &UEEOSPlatformLobbies::HandleLobbyDestroyed);
		InLobbies->OnLobbiesFound.AddUniqueDynamic(this, &UEEOSPlatformLobbies::HandleLobbiesFound);
		InLobbies->OnLobbyPromotionComplete.AddUniqueDynamic(this, &UEEOSPlatformLobbies::HandlePromotionComplete);
		EventHandle = InLobbies->OnLobbyEvent.AddUObject(this, &UEEOSPlatformLobbies::HandleLobbyEvent);
	}
	if (InSessions)
	{
		InSessions->OnSessionInviteDetailed.AddUniqueDynamic(this, &UEEOSPlatformLobbies::HandleInviteAccepted);
	}
}

void UEEOSPlatformLobbies::Stop()
{
	UEEOSLobbySubsystem* EOSLobbies = Lobbies.Get();
	if (EOSLobbies)
	{
		EOSLobbies->OnLobbyCreated.RemoveDynamic(this, &UEEOSPlatformLobbies::HandleLobbyCreated);
		EOSLobbies->OnLobbyJoined.RemoveDynamic(this, &UEEOSPlatformLobbies::HandleLobbyJoined);
		EOSLobbies->OnLobbyDestroyed.RemoveDynamic(this, &UEEOSPlatformLobbies::HandleLobbyDestroyed);
		EOSLobbies->OnLobbiesFound.RemoveDynamic(this, &UEEOSPlatformLobbies::HandleLobbiesFound);
		EOSLobbies->OnLobbyPromotionComplete.RemoveDynamic(this, &UEEOSPlatformLobbies::HandlePromotionComplete);
		EOSLobbies->OnLobbyEvent.Remove(EventHandle);
		if (LookupCall != 0)
		{
			EOSLobbies->CancelLobbyLookup();
		}
		// What is still running, the lobby subsystem ends in its own shutdown.
		if (!Current.IsEmpty() && EOSLobbies->GetCurrentLobbyId() == Current && !EOSLobbies->IsLobbyChanging())
		{
			if (bClosesWithOwner && EOSLobbies->IsLobbyOwner())
			{
				EOSLobbies->DestroyLobby();
			}
			else
			{
				EOSLobbies->LeaveLobby();
			}
		}
	}
	EventHandle.Reset();
	if (UEEOSSessionSubsystem* EOSSessions = Sessions.Get())
	{
		EOSSessions->OnSessionInviteDetailed.RemoveDynamic(this, &UEEOSPlatformLobbies::HandleInviteAccepted);
	}

	Current.Reset();
	LookupCall = 0;
	KnownLobbies.Reset();
	const TArray<FCall> Pending = MoveTemp(Calls);
	Calls.Reset();
	for (const FCall& Call : Pending)
	{
		CloseUnconfirmed(Call);
		Answer(Call, FEFResult::Cancelled(UEEOSPlatformProvider::ProviderName));
	}
}

void UEEOSPlatformLobbies::Tick()
{
	if (bOutOfCurrent)
	{
		// Without a reason from EOS it is Disconnected: the lobby subsystem also leaves when the connection to the game fails.
		HandleEnded(EndReason.Get(EEFLobbyLeaveReason::Disconnected));
	}

	const double Now = FPlatformTime::Seconds();
	TArray<int64> Expired;
	TArray<int64> Waiting;
	for (const FCall& Call : Calls)
	{
		if (Call.DeadlineSeconds <= Now)
		{
			Expired.Add(Call.Id);
		}
		else if (!Call.bStarted)
		{
			Waiting.Add(Call.Id);
		}
	}
	for (const int64 Id : Expired)
	{
		const FCall* Call = FindCall(Id);
		if (!Call)
		{
			continue;
		}
		if (Call->CreatedGeneration != INDEX_NONE)
		{
			// The create already answered. Only the permission write could arrive late.
			FinishCreate(Id, FEFResult::TimedOut(UEEOSPlatformProvider::ProviderName, EEOSPlatformLobbiesPrivate::CallTimeoutSeconds), FEEOSLobbyDetails());
			continue;
		}
		if (Call->bStarted && (Call->Kind == ECall::Create || Call->Kind == ECall::Join) && Id != LookupCall)
		{
			AbandonedCalls.Add(Id);
		}
		if (Id == LookupCall)
		{
			LookupCall = 0;
			if (UEEOSLobbySubsystem* EOSLobbies = Lobbies.Get())
			{
				EOSLobbies->CancelLobbyLookup();
			}
		}
		FinishCall(Id, FEFResult::TimedOut(UEEOSPlatformProvider::ProviderName,
			Call->Kind == ECall::Query ? EEOSPlatformLobbiesPrivate::QueryTimeoutSeconds : EEOSPlatformLobbiesPrivate::CallTimeoutSeconds));
	}
	for (const int64 Id : Waiting)
	{
		StartCall(Id);
	}

	if (ActiveWrite != 0 && WriteDeadlineSeconds <= Now)
	{
		ActiveWrite = 0;
	}
	SendWrites();
}

// ── Calls ───────────────────────────────────────────────────────────────────

UEEOSPlatformLobbies::FCall& UEEOSPlatformLobbies::AddCall(ECall Kind, const FString& LobbyId)
{
	FCall& Call = Calls.AddDefaulted_GetRef();
	Call.Id = EFCallContext::New();
	Call.Kind = Kind;
	Call.LobbyId = LobbyId;
	Call.DeadlineSeconds = FPlatformTime::Seconds() + (Kind == ECall::Query ? EEOSPlatformLobbiesPrivate::QueryTimeoutSeconds : EEOSPlatformLobbiesPrivate::CallTimeoutSeconds);
	return Call;
}

UEEOSPlatformLobbies::FCall* UEEOSPlatformLobbies::FindCall(int64 Id)
{
	return Calls.FindByPredicate([Id](const FCall& Call) { return Call.Id == Id; });
}

bool UEEOSPlatformLobbies::TakeCall(int64 Id, FCall& OutCall)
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

bool UEEOSPlatformLobbies::TakeAnsweredCall(ECall Kind, FCall& OutCall)
{
	// A broadcast without a context answers a request somebody else made.
	const int64 Context = EFCallContext::GetActive();
	const FCall* Call = Context != 0 ? FindCall(Context) : nullptr;
	return Call && Call->Kind == Kind && TakeCall(Context, OutCall);
}

bool UEEOSPlatformLobbies::IsMoving() const
{
	// A join that still looks its lobby up has not touched the current one.
	return Calls.ContainsByPredicate([this](const FCall& Call)
	{
		return Call.bStarted && Call.Id != LookupCall && (Call.Kind == ECall::Leave || Call.Kind == ECall::Create || Call.Kind == ECall::Join);
	});
}

void UEEOSPlatformLobbies::StartCall(int64 Id)
{
	const FCall* Call = FindCall(Id);
	if (!Call || Call->bStarted || !Lobbies.IsValid())
	{
		return;
	}
	// The native session is available again before a permission correction completes.
	if ((Call->Kind == ECall::Create || Call->Kind == ECall::Join || Call->Kind == ECall::Leave)
		&& Calls.ContainsByPredicate([](const FCall& Pending) { return Pending.CreatedGeneration != INDEX_NONE; }))
	{
		return;
	}
	switch (Call->Kind)
	{
	case ECall::Create:  StartCreate(Id); break;
	case ECall::Join:    StartJoin(Id); break;
	case ECall::Leave:   StartLeave(Id); break;
	case ECall::Find:    StartFind(Id); break;
	case ECall::Query:   StartLookup(Id); break;
	case ECall::Kick:    StartKick(Id); break;
	case ECall::Promote: StartPromote(Id); break;
	default:             break;
	}
}

int64 UEEOSPlatformLobbies::GetLastRejection() const
{
	return Lobbies.IsValid() ? Lobbies->GetLastOperationRejection().RequestId : 0;
}

void UEEOSPlatformLobbies::HandleRefused(int64 Id, int64 LastRejection)
{
	// The lobby subsystem answers most refusals like results, so that the call is gone by now. For the
	// rest it notes a rejection; being busy is the one that passes.
	FCall* Call = FindCall(Id);
	if (!Call)
	{
		return;
	}
	const FEEOSOperationOutcome Rejection = Lobbies.IsValid() ? Lobbies->GetLastOperationRejection() : FEEOSOperationOutcome();
	const bool bExplained = Rejection.RequestId != LastRejection;
	if (bExplained && Rejection.Code == EEOSOperationCode::Busy)
	{
		Call->bStarted = false;
		return;
	}
	FinishCall(Id, bExplained ? MakeProblem(Rejection)
		: EEOSPlatformLobbiesPrivate::Fail(EFResultCodes::Failed, TEXT("EOS refused the call; the log says why."), /*bRetryable*/ true));
}

void UEEOSPlatformLobbies::Answer(const FCall& Call, const FEFResult& Result, const FEFLobbyInfo& Lobby)
{
	if (Call.OnLobby)
	{
		Call.OnLobby(Result, Lobby);
	}
	else if (Call.OnLobbies)
	{
		Call.OnLobbies(Result, TArray<FEFLobbyInfo>());
	}
	else if (Call.OnResult)
	{
		Call.OnResult(Result);
	}
}

void UEEOSPlatformLobbies::FinishCall(int64 Id, const FEFResult& Result)
{
	FCall Call;
	if (TakeCall(Id, Call))
	{
		Answer(Call, Result);
	}
}

void UEEOSPlatformLobbies::LeaveAbandoned(bool bEntered, const FString& LobbyId, bool bCreated)
{
	if (AbandonedCalls.Remove(EFCallContext::GetActive()) > 0 && Lobbies.IsValid())
	{
		const FString EnteredId = LobbyId;
		CheckCurrent();
		if (bEntered && Lobbies.IsValid() && !EnteredId.IsEmpty() && Lobbies->GetCurrentLobbyId().Equals(EnteredId, ESearchCase::CaseSensitive))
		{
			if (bCreated && Lobbies->IsLobbyOwner())
			{
				Lobbies->DestroyLobby();
			}
			else
			{
				Lobbies->LeaveLobby();
			}
		}
	}
}

FEFResult UEEOSPlatformLobbies::MakeProblem(const FEEOSOperationOutcome& Outcome)
{
	using namespace EEOSPlatformLobbiesPrivate;
	const FString Message = Outcome.Message.IsEmpty() ? FString(TEXT("EOS gave no reason.")) : Outcome.Message;
	switch (Outcome.Code)
	{
	case EEOSOperationCode::Succeeded:
		return Ok();
	case EEOSOperationCode::Canceled:
	case EEOSOperationCode::Superseded:
		return Fail(EFResultCodes::Cancelled, Message);
	case EEOSOperationCode::Busy:
		return Fail(EFPlatformResultCodes::Busy, Message, /*bRetryable*/ true);
	case EEOSOperationCode::LobbyFull:
		return Fail(EFPlatformResultCodes::LobbyFull, TEXT("The lobby is full."), /*bRetryable*/ true);
	case EEOSOperationCode::IdentityUnavailable:
		return Fail(EFPlatformResultCodes::NotSignedIn, Message);
	case EEOSOperationCode::UnsupportedCapability:
		return Fail(EFResultCodes::NotAvailable, Message);
	case EEOSOperationCode::InvalidInput:
		return Fail(EFResultCodes::InvalidArgument, Message);
	default:
		break;
	}

	// The native join names an EOnJoinSessionCompleteResult, requests to the SDK an EOS_EResult.
	const FString& Reason = Outcome.SDKResult.IsEmpty() ? Outcome.NativeResult : Outcome.SDKResult;
	if (Outcome.NativeResult == TEXT("SessionIsFull") || Reason == TEXT("EOS_Lobby_TooManyPlayers"))
	{
		return Fail(EFPlatformResultCodes::LobbyFull, TEXT("The lobby is full."), /*bRetryable*/ true);
	}
	if (Outcome.NativeResult == TEXT("SessionDoesNotExist") || Reason == TEXT("EOS_NotFound"))
	{
		return NotFound();
	}
	if (Reason == TEXT("EOS_Lobby_NotOwner"))
	{
		return Fail(EFPlatformResultCodes::NotLobbyOwner, TEXT("The user does not own the lobby."));
	}
	if (Reason == TEXT("EOS_Lobby_NoPermission") || Reason == TEXT("EOS_Lobby_NotAllowed"))
	{
		return Fail(EFPlatformResultCodes::LobbyLocked, TEXT("The lobby is closed, or the user needs an invite."));
	}
	if (Outcome.Code == EEOSOperationCode::InvalidTarget && Outcome.Operation != FName(TEXT("JoinLobby")))
	{
		return NotInLobby();
	}
	return Fail(EFResultCodes::Failed, Message, /*bRetryable*/ true);
}

// ── Entering and leaving ────────────────────────────────────────────────────

void UEEOSPlatformLobbies::Enter(const FString& LobbyId, bool bInClosesWithOwner)
{
	Current = LobbyId;
	bClosesWithOwner = bInClosesWithOwner;
	bOutOfCurrent = false;
	EndReason.Reset();
	if (!LobbyId.IsEmpty() && Lobbies.IsValid())
	{
		// Another member goes on with the lobby, as on other stores, unless it was made to end with its owner.
		Lobbies->SetHandOverOnExit(!bClosesWithOwner);
	}

	// What waits was meant for the previous lobby. A write EOS already has answers by itself.
	ActiveWrite = 0;
	TArray<int64> CallIds = MoveTemp(LobbyWrites.CallIds);
	CallIds.Append(MemberWrites.CallIds);
	LobbyWrites = FWrite();
	MemberWrites = FWrite();
	for (const int64 Id : CallIds)
	{
		FinishCall(Id, EEOSPlatformLobbiesPrivate::NotInLobby());
	}
}

void UEEOSPlatformLobbies::CheckCurrent()
{
	if (Current.IsEmpty() || !Lobbies.IsValid() || Lobbies->GetCurrentLobbyId() == Current)
	{
		return;
	}
	if (EndReason.IsSet())
	{
		HandleEnded(EndReason.GetValue());
	}
	else
	{
		Enter(FString());
	}
}

void UEEOSPlatformLobbies::HandleEnded(EEFLobbyLeaveReason Reason)
{
	const FString LobbyId = Current;
	Enter(FString());
	if (!LobbyId.IsEmpty() && Provider.IsValid())
	{
		Provider->NotifyLobbyEnded(LobbyId, Reason);
	}
}

EEOSLobbyPermission UEEOSPlatformLobbies::ToPermission(EEFLobbyVisibility Visibility) const
{
	switch (Visibility)
	{
	case EEFLobbyVisibility::Public:
		return EEOSLobbyPermission::Public;
	case EEFLobbyVisibility::FriendsOnly:
		return Lobbies.IsValid() && Lobbies->GetEOSReadiness().bHasEpicAccount ? EEOSLobbyPermission::Presence : EEOSLobbyPermission::InviteOnly;
	default:
		return EEOSLobbyPermission::InviteOnly;
	}
}

void UEEOSPlatformLobbies::Create(const FEFLobbySettings& Settings, FOnLobby OnDone)
{
	const FString ReservedKey = EEOSPlatformLobbiesPrivate::FindReservedKey(Settings.Attributes);
	if (!ReservedKey.IsEmpty())
	{
		OnDone(EEOSPlatformLobbiesPrivate::MakeReservedProblem(ReservedKey), FEFLobbyInfo());
		return;
	}
	FCall& Call = AddCall(ECall::Create, FString());
	Call.Settings = Settings;
	Call.OnLobby = MoveTemp(OnDone);
	StartCall(Call.Id);
}

void UEEOSPlatformLobbies::StartCreate(int64 Id)
{
	if (Lobbies->IsLobbyChanging())
	{
		return;
	}
	FCall* Call = FindCall(Id);
	FEEOSLobbyOptions Options;
	Options.MaxMembers = Call->Settings.MaxMembers;
	Options.Permission = ToPermission(Call->Settings.Visibility);
	Call->RequestedPermission = Options.Permission;
	Options.bVoiceChat = Call->Settings.bVoiceChat;
	Options.bHostMigration = !Call->Settings.bCloseWhenOwnerLeaves;
	Options.Attributes = Call->Settings.Attributes;
	Call->bStarted = true;

	const int64 LastRejection = GetLastRejection();
	EFCallContext::FScope Scope(Id);
	if (!Lobbies->CreateLobbyWithOptions(Options))
	{
		HandleRefused(Id, LastRejection);
	}
}

void UEEOSPlatformLobbies::HandleLobbyCreated(bool bSuccess, const FString& LobbyId)
{
	const int64 Id = EFCallContext::GetActive();
	FCall* Call = FindCall(Id);
	if (!Lobbies.IsValid() || !Call || Call->Kind != ECall::Create)
	{
		LeaveAbandoned(bSuccess, LobbyId, /*bCreated*/ true);
		return;
	}
	if (Call->CreatedGeneration != INDEX_NONE)
	{
		return;
	}
	if (!bSuccess)
	{
		FinishCreate(Id, MakeProblem(Lobbies->GetLastOperationOutcome(TEXT("CreateLobby"))), FEEOSLobbyDetails());
		return;
	}

	Call->LobbyId = LobbyId;
	Call->CreatedGeneration = Lobbies->GetLobbyGeneration();
	FEEOSLobbyDetails Details;
	if (IsCreatedLobby(*Call) && Lobbies->ReadLobby(Details) && Details.LobbyId.Equals(Call->LobbyId, ESearchCase::CaseSensitive)
		&& Details.Permission != Call->RequestedPermission)
	{
		// Engines derive the initial permission differently. Keep the call and its original deadline
		// until the SDK both accepts the correction and shows it on this exact membership.
		FEEOSLobbyChanges Changes;
		Changes.Permission = Call->RequestedPermission;
		TWeakObjectPtr<UEEOSPlatformLobbies> WeakThis(this);
		Lobbies->ApplyLobbyChanges(Changes, [WeakThis, Id](const FEEOSOperationOutcome& Outcome)
		{
			UEEOSPlatformLobbies* This = WeakThis.Get();
			const FCall* Pending = This ? This->FindCall(Id) : nullptr;
			if (!Pending)
			{
				return;
			}
			FEEOSLobbyDetails Updated;
			if (Outcome.bSuccess && This->IsCreatedLobby(*Pending))
			{
				This->Lobbies->ReadLobby(Updated);
			}
			This->FinishCreate(Id, MakeProblem(Outcome), Updated);
		});
		return;
	}
	FinishCreate(Id, EEOSPlatformLobbiesPrivate::Ok(), Details);
}

bool UEEOSPlatformLobbies::IsCreatedLobby(const FCall& Call) const
{
	return Call.CreatedGeneration != INDEX_NONE && Lobbies.IsValid() && !Call.LobbyId.IsEmpty()
		&& Lobbies->IsCurrentLobbyMembership(Call.LobbyId, Call.CreatedGeneration);
}

bool UEEOSPlatformLobbies::ConfirmsPermission(const FCall& Call, const FEEOSLobbyDetails& Details)
{
	return Details.LobbyId.Equals(Call.LobbyId, ESearchCase::CaseSensitive) && !Details.Members.IsEmpty()
		&& Call.RequestedPermission != EEOSLobbyPermission::Unknown && Details.Permission == Call.RequestedPermission;
}

void UEEOSPlatformLobbies::CloseUnconfirmed(const FCall& Call)
{
	if (IsCreatedLobby(Call))
	{
		// Do not hand an unconfirmed lobby to another member when the owner leaves.
		Lobbies->SetHandOverOnExit(false);
		if (!(Lobbies->IsLobbyOwner() ? Lobbies->DestroyLobby() : Lobbies->LeaveLobby()))
		{
			UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSPlatformLobbies: could not start closing a lobby with unconfirmed visibility."));
		}
	}
}

void UEEOSPlatformLobbies::FinishCreate(int64 Id, const FEFResult& Result, const FEEOSLobbyDetails& Details)
{
	FCall Call;
	if (!TakeCall(Id, Call))
	{
		return;
	}
	if (Result.IsSuccess() && IsCreatedLobby(Call) && ConfirmsPermission(Call, Details))
	{
		Enter(Call.LobbyId, Call.Settings.bCloseWhenOwnerLeaves);
		Answer(Call, Result, MakeInfo(Details));
		return;
	}
	CloseUnconfirmed(Call);
	CheckCurrent();
	Answer(Call, Result.IsSuccess() ? EEOSPlatformLobbiesPrivate::Fail(EFResultCodes::Failed,
		TEXT("EOS could not confirm the requested lobby visibility."), /*bRetryable*/ true) : Result);
}

void UEEOSPlatformLobbies::Join(const FString& LobbyId, FOnLobby OnDone)
{
	FCall& Call = AddCall(ECall::Join, LobbyId);
	Call.OnLobby = MoveTemp(OnDone);
	StartCall(Call.Id);
}

void UEEOSPlatformLobbies::StartJoin(int64 Id)
{
	// The lobby subsystem looks at the lobby once more before it leaves the current one, which needs the one search EOS runs at a time.
	if (Lobbies->IsLobbyChanging() || Lobbies->IsSearchBusy())
	{
		return;
	}
	FCall* Call = FindCall(Id);
	const FKnownLobby* Known = FindJoinable(Call->LobbyId);
	if (!Known)
	{
		StartLookup(Id);
		return;
	}
	Call->bStarted = true;

	// A lobby that was public must still be, or the user would lose their current one for nothing.
	const TSharedPtr<const FOnlineSessionSearchResult> Native = Known->Native;
	const bool bAuthorized = Known->bInvited || !Native->Session.SessionSettings.bShouldAdvertise;
	const int64 LastRejection = GetLastRejection();
	EFCallContext::FScope Scope(Id);
	if (!Lobbies->JoinLobbyResult(*Native, bAuthorized))
	{
		HandleRefused(Id, LastRejection);
	}
}

void UEEOSPlatformLobbies::HandleLobbyJoined(bool bSuccess, const FString& LobbyId)
{
	FCall Call;
	if (!Lobbies.IsValid() || !TakeAnsweredCall(ECall::Join, Call))
	{
		LeaveAbandoned(bSuccess, LobbyId, /*bCreated*/ false);
		return;
	}
	const FEEOSOperationOutcome Outcome = Lobbies->GetLastOperationOutcome(TEXT("JoinLobby"));
	if (bSuccess || Outcome.Code == EEOSOperationCode::AlreadyInLobby)
	{
		Enter(Call.LobbyId);
		FEEOSLobbyDetails Details;
		Lobbies->ReadLobby(Details);
		Details.LobbyId = Call.LobbyId;
		Answer(Call, EEOSPlatformLobbiesPrivate::Ok(), MakeInfo(Details));
		return;
	}
	if (Outcome.Code == EEOSOperationCode::StaleResult && ++Call.StaleJoins < EEOSPlatformLobbiesPrivate::MaxJoinAttempts)
	{
		// The lobby is not what it was, or EOS could not check it now. Look it up again, and then try once more.
		Forget(Call.LobbyId);
		Call.bStarted = false;
		Calls.Insert(MoveTemp(Call), 0);
		return;
	}
	CheckCurrent();
	Answer(Call, MakeProblem(Outcome));
}

void UEEOSPlatformLobbies::Leave(const FString& LobbyId, FOnResult OnDone)
{
	if (Current != LobbyId)
	{
		OnDone(EEOSPlatformLobbiesPrivate::Ok());
		return;
	}
	FCall& Call = AddCall(ECall::Leave, LobbyId);
	Call.OnResult = MoveTemp(OnDone);
	StartCall(Call.Id);
}

void UEEOSPlatformLobbies::StartLeave(int64 Id)
{
	FCall* Call = FindCall(Id);
	if (Lobbies->GetCurrentLobbyId() != Call->LobbyId)
	{
		if (Current == Call->LobbyId)
		{
			Enter(FString());
		}
		FinishCall(Id, EEOSPlatformLobbiesPrivate::Ok());
		return;
	}
	if (Lobbies->IsLobbyChanging())
	{
		return;
	}
	Call->bStarted = true;
	const int64 LastRejection = GetLastRejection();
	if (!(bClosesWithOwner && Lobbies->IsLobbyOwner() ? Lobbies->DestroyLobby() : Lobbies->LeaveLobby()))
	{
		HandleRefused(Id, LastRejection);
	}
}

void UEEOSPlatformLobbies::HandleLobbyDestroyed(bool bSuccess, const FString& LobbyId)
{
	if (!Lobbies.IsValid())
	{
		return;
	}
	const bool bOut = Lobbies->GetCurrentLobbyId() != LobbyId || LobbyId.IsEmpty();
	const FCall* Leaving = Calls.FindByPredicate([&LobbyId](const FCall& Call) { return Call.Kind == ECall::Leave && Call.bStarted && Call.LobbyId == LobbyId; });
	if (Leaving)
	{
		const int64 Id = Leaving->Id;
		if (bOut)
		{
			Enter(FString());
		}
		FinishCall(Id, bOut ? EEOSPlatformLobbiesPrivate::Ok()
			: EEOSPlatformLobbiesPrivate::Fail(EFResultCodes::Failed, TEXT("EOS could not leave the lobby."), /*bRetryable*/ true));
	}
	else if (bOut && !Current.IsEmpty() && LobbyId == Current && !IsMoving())
	{
		// The SDK's own event follows and says why; the next tick does without it.
		bOutOfCurrent = true;
	}
}

// ── Finding and reading ─────────────────────────────────────────────────────

UEEOSPlatformLobbies::FKnownLobby& UEEOSPlatformLobbies::Remember(const FOnlineSessionSearchResult& Native, bool bInvited)
{
	const FString LobbyId = Native.GetSessionIdStr();
	const FKnownLobby* Before = FindKnown(LobbyId, EEOSPlatformLobbiesPrivate::InviteFreshSeconds);
	bInvited = bInvited || (Before && Before->bInvited);
	KnownLobbies.RemoveAll([&LobbyId](const FKnownLobby& Known) { return Known.LobbyId == LobbyId; });
	while (KnownLobbies.Num() >= EEOSPlatformLobbiesPrivate::MaxKnownLobbies)
	{
		KnownLobbies.RemoveAt(0);
	}
	FKnownLobby& Known = KnownLobbies.AddDefaulted_GetRef();
	Known.LobbyId = LobbyId;
	Known.Native = MakeShared<const FOnlineSessionSearchResult>(Native);
	Known.SeenSeconds = FPlatformTime::Seconds();
	Known.bInvited = bInvited;
	return Known;
}

void UEEOSPlatformLobbies::Forget(const FString& LobbyId)
{
	KnownLobbies.RemoveAll([&LobbyId](const FKnownLobby& Known) { return Known.LobbyId == LobbyId && !Known.bInvited; });
}

UEEOSPlatformLobbies::FKnownLobby* UEEOSPlatformLobbies::FindKnown(const FString& LobbyId, double MaxAgeSeconds)
{
	const double Oldest = FPlatformTime::Seconds() - MaxAgeSeconds;
	return KnownLobbies.FindByPredicate([&LobbyId, Oldest](const FKnownLobby& Known) { return Known.LobbyId == LobbyId && Known.SeenSeconds >= Oldest; });
}

const UEEOSPlatformLobbies::FKnownLobby* UEEOSPlatformLobbies::FindJoinable(const FString& LobbyId)
{
	const FKnownLobby* Known = FindKnown(LobbyId, EEOSPlatformLobbiesPrivate::InviteFreshSeconds);
	return Known && (Known->bInvited || FindKnown(LobbyId, EEOSPlatformLobbiesPrivate::JoinFreshSeconds)) ? Known : nullptr;
}

void UEEOSPlatformLobbies::Find(const FEFLobbySearch& Search, FOnLobbies OnDone)
{
	FCall& Call = AddCall(ECall::Find, FString());
	Call.Search = Search;
	Call.OnLobbies = MoveTemp(OnDone);
	StartCall(Call.Id);
}

void UEEOSPlatformLobbies::StartFind(int64 Id)
{
	if (Lobbies->IsSearchBusy())
	{
		return;
	}
	FCall* Call = FindCall(Id);
	TMap<FString, FString> Filters;
	bool bAllFilters = Call->Search.MinOpenSlots <= 1;
	for (const FEFLobbyFilter& Filter : Call->Search.Filters)
	{
		// An empty value matches lobbies without the attribute, which EOS cannot search for.
		if (Filter.Op == EEFLobbyFilterOp::Equal && !Filter.Value.IsEmpty() && !Filters.Contains(Filter.Key))
		{
			Filters.Add(Filter.Key, Filter.Value);
		}
		else
		{
			bAllFilters = false;
		}
	}
	const int32 MaxResults = bAllFilters ? FMath::Clamp(Call->Search.MaxResults, 1, EEOSPlatformLobbiesPrivate::MaxUnfilteredResults) : EEOSPlatformLobbiesPrivate::MaxUnfilteredResults;
	Call->bStarted = true;

	const int64 LastRejection = GetLastRejection();
	EFCallContext::FScope Scope(Id);
	if (!Lobbies->FindLobbiesFiltered(MaxResults, Filters))
	{
		HandleRefused(Id, LastRejection);
	}
}

void UEEOSPlatformLobbies::HandleLobbiesFound(const TArray<FEEOSSessionSearchResult>& Results)
{
	FCall Call;
	if (!Lobbies.IsValid() || !TakeAnsweredCall(ECall::Find, Call))
	{
		return;
	}
	const FEEOSOperationOutcome Outcome = Lobbies->GetLastOperationOutcome(TEXT("FindLobbies"));
	if (!Outcome.bSuccess)
	{
		Answer(Call, MakeProblem(Outcome));
		return;
	}
	TArray<FEFLobbyInfo> Found;
	for (const FOnlineSessionSearchResult& Native : Lobbies->GetNativeSearchResults())
	{
		Remember(Native).bNews = true;
		Found.Add(MakeInfo(Native));
	}
	Call.OnLobbies(EEOSPlatformLobbiesPrivate::Ok(), Found);
}

void UEEOSPlatformLobbies::Query(const FString& LobbyId, FOnLobby OnDone)
{
	FEFLobbyInfo Lobby;
	if (Get(LobbyId, Lobby))
	{
		OnDone(EEOSPlatformLobbiesPrivate::Ok(), Lobby);
		return;
	}
	FKnownLobby* Known = FindKnown(LobbyId, EEOSPlatformLobbiesPrivate::QueryFreshSeconds);
	if (Known && Known->bNews)
	{
		Known->bNews = false;
		OnDone(EEOSPlatformLobbiesPrivate::Ok(), MakeInfo(*Known->Native));
		return;
	}
	FCall& Call = AddCall(ECall::Query, LobbyId);
	Call.OnLobby = MoveTemp(OnDone);
	StartCall(Call.Id);
}

void UEEOSPlatformLobbies::StartLookup(int64 Id)
{
	if (Lobbies->IsSearchBusy())
	{
		return;
	}
	FCall* Call = FindCall(Id);
	Call->bStarted = true;
	LookupCall = Id;
	const FString LobbyId = Call->LobbyId;
	TWeakObjectPtr<UEEOSPlatformLobbies> WeakThis(this);
	const bool bAccepted = Lobbies->FindLobbyById(LobbyId, [WeakThis, Id](const FOnlineSessionSearchResult* Result)
	{
		if (UEEOSPlatformLobbies* This = WeakThis.Get())
		{
			This->HandleLookup(Id, Result);
		}
	});
	if (!bAccepted)
	{
		// Another subsystem is searching.
		LookupCall = 0;
		Call = FindCall(Id);
		if (Call)
		{
			Call->bStarted = false;
		}
	}
}

void UEEOSPlatformLobbies::HandleLookup(int64 Id, const FOnlineSessionSearchResult* Result)
{
	if (LookupCall == Id)
	{
		LookupCall = 0;
	}
	if (Result)
	{
		Remember(*Result);
	}
	FCall* Call = FindCall(Id);
	if (!Call)
	{
		return;
	}
	if (!Result)
	{
		// With an accepted invite the user can still try to join.
		Forget(Call->LobbyId);
		FinishCall(Id, FindJoinable(Call->LobbyId)
			? EEOSPlatformLobbiesPrivate::Fail(EFResultCodes::Failed, TEXT("EOS shows this lobby only with its invite."))
			: EEOSPlatformLobbiesPrivate::NotFound());
	}
	else if (Call->Kind == ECall::Join)
	{
		Call->bStarted = false;
		StartCall(Id);
	}
	else
	{
		FCall Query;
		TakeCall(Id, Query);
		Answer(Query, EEOSPlatformLobbiesPrivate::Ok(), MakeInfo(*Result));
	}
}

FEFLobbyInfo UEEOSPlatformLobbies::MakeInfo(const FOnlineSessionSearchResult& Native) const
{
	FEFLobbyInfo Info;
	Info.Id = FEFLobbyId(UEEOSPlatformProvider::ProviderName, Native.GetSessionIdStr());
	Info.Attributes = EEOSPlatformLobbiesPrivate::ReadAttributes(Native.Session.SessionSettings.Settings);
	if (Native.Session.OwningUserId.IsValid() && Native.Session.OwningUserId->IsValid())
	{
		Info.OwnerId = UEEOSBlueprintLibrary::ExtractProductUserId(Native.Session.OwningUserId->ToString());
	}
	const FEEOSCapacitySnapshot Capacity = EEOSCapacity::Read(Native.Session, EEOSSessionBackend::Lobby);
	Info.MaxMembers = FMath::Max(Capacity.Maximum, 0);
	Info.MemberCount = Capacity.bKnown ? Capacity.Members : 0;
	Info.Visibility = Native.Session.SessionSettings.bShouldAdvertise ? EEFLobbyVisibility::Public
		: Native.Session.SessionSettings.bAllowJoinViaPresence ? EEFLobbyVisibility::FriendsOnly : EEFLobbyVisibility::Private;
	return Info;
}

FEFLobbyInfo UEEOSPlatformLobbies::MakeInfo(const FEEOSLobbyDetails& Details) const
{
	FEFLobbyInfo Info;
	Info.Id = FEFLobbyId(UEEOSPlatformProvider::ProviderName, Details.LobbyId);
	Info.OwnerId = Details.OwnerId;
	Info.Attributes = Details.Attributes;
	Info.MaxMembers = Details.MaxMembers;
	Info.MemberCount = Details.Members.Num();
	Info.Visibility = Details.Permission == EEOSLobbyPermission::Public ? EEFLobbyVisibility::Public
		: Details.Permission == EEOSLobbyPermission::Presence ? EEFLobbyVisibility::FriendsOnly : EEFLobbyVisibility::Private;

	const FEFPlatformUser User = Provider.IsValid() ? Provider->GetLocalUser() : FEFPlatformUser();
	for (const FEEOSLobbyMember& Known : Details.Members)
	{
		FEFLobbyMember& Member = Info.Members.AddDefaulted_GetRef();
		Member.UserId = Known.ProductUserId;
		Member.Attributes = Known.Attributes;
		// EOS tells no names; those of the others come from their own games.
		Member.DisplayName = Known.ProductUserId == User.UserId ? User.DisplayName : FString();
	}
	return Info;
}

bool UEEOSPlatformLobbies::Get(const FString& LobbyId, FEFLobbyInfo& OutLobby) const
{
	FEEOSLobbyDetails Details;
	if (LobbyId.IsEmpty() || LobbyId != Current || bOutOfCurrent || !Lobbies.IsValid() || !Lobbies->ReadLobby(Details) || Details.LobbyId != LobbyId)
	{
		return false;
	}
	OutLobby = MakeInfo(Details);
	return true;
}

// ── Changing the lobby ──────────────────────────────────────────────────────

bool UEEOSPlatformLobbies::RequireCurrent(const FString& LobbyId, const FOnResult& OnDone) const
{
	if (Lobbies.IsValid() && !Current.IsEmpty() && Current == LobbyId && !bOutOfCurrent)
	{
		return true;
	}
	OnDone(EEOSPlatformLobbiesPrivate::NotInLobby());
	return false;
}

void UEEOSPlatformLobbies::Update(const FString& LobbyId, const FEFLobbyUpdate& Changes, FOnResult OnDone)
{
	FEEOSLobbyChanges Native;
	if (Changes.Visibility.IsSet() || Changes.bJoinable.IsSet())
	{
		// EOS has no switch for a closed lobby. As invite only it is neither found nor joined.
		Native.Permission = Changes.bJoinable.Get(true) ? ToPermission(Changes.Visibility.Get(EEFLobbyVisibility::Private)) : EEOSLobbyPermission::InviteOnly;
	}
	Native.MaxMembers = Changes.MaxMembers;
	Native.Attributes = Changes.Attributes;
	Write(LobbyId, Native, LobbyWrites, MoveTemp(OnDone));
}

void UEEOSPlatformLobbies::SetMemberAttributes(const FString& LobbyId, const TMap<FString, FString>& Attributes, FOnResult OnDone)
{
	FEEOSLobbyChanges Native;
	Native.MemberAttributes = Attributes;
	Write(LobbyId, Native, MemberWrites, MoveTemp(OnDone));
}

void UEEOSPlatformLobbies::Write(const FString& LobbyId, const FEEOSLobbyChanges& Changes, FWrite& Queue, FOnResult OnDone)
{
	if (!RequireCurrent(LobbyId, OnDone))
	{
		return;
	}
	FString ReservedKey = EEOSPlatformLobbiesPrivate::FindReservedKey(Changes.Attributes);
	if (ReservedKey.IsEmpty())
	{
		ReservedKey = EEOSPlatformLobbiesPrivate::FindReservedKey(Changes.MemberAttributes);
	}
	if (!ReservedKey.IsEmpty())
	{
		OnDone(EEOSPlatformLobbiesPrivate::MakeReservedProblem(ReservedKey));
		return;
	}
	FCall& Call = AddCall(ECall::Write, LobbyId);
	Call.OnResult = MoveTemp(OnDone);
	Call.bStarted = true;
	Queue.Changes.Append(Changes);
	Queue.CallIds.Add(Call.Id);
	SendWrites();
}

void UEEOSPlatformLobbies::SendWrites()
{
	if (ActiveWrite != 0 || Current.IsEmpty() || !Lobbies.IsValid())
	{
		return;
	}
	FWrite& Queue = LobbyWrites.CallIds.Num() > 0 ? LobbyWrites : MemberWrites;
	if (Queue.CallIds.Num() == 0)
	{
		return;
	}
	const FWrite Next = MoveTemp(Queue);
	Queue = FWrite();
	const uint64 Token = ++LastWrite;
	ActiveWrite = Token;
	WriteDeadlineSeconds = FPlatformTime::Seconds() + EEOSPlatformLobbiesPrivate::CallTimeoutSeconds;
	TWeakObjectPtr<UEEOSPlatformLobbies> WeakThis(this);
	Lobbies->ApplyLobbyChanges(Next.Changes, [WeakThis, Token, CallIds = Next.CallIds](const FEEOSOperationOutcome& Outcome)
	{
		if (UEEOSPlatformLobbies* This = WeakThis.Get())
		{
			This->HandleWritten(Token, CallIds, Outcome);
		}
	});
}

void UEEOSPlatformLobbies::HandleWritten(uint64 Token, const TArray<int64>& CallIds, const FEEOSOperationOutcome& Outcome)
{
	if (ActiveWrite == Token)
	{
		ActiveWrite = 0;
	}
	const FEFResult Result = MakeProblem(Outcome);
	for (const int64 Id : CallIds)
	{
		FinishCall(Id, Result);
	}
	SendWrites();
}

void UEEOSPlatformLobbies::Kick(const FString& LobbyId, const FString& UserId, FOnResult OnDone)
{
	if (RequireCurrent(LobbyId, OnDone))
	{
		FCall& Call = AddCall(ECall::Kick, LobbyId);
		Call.UserId = UserId;
		Call.OnResult = MoveTemp(OnDone);
		StartCall(Call.Id);
	}
}

void UEEOSPlatformLobbies::StartKick(int64 Id)
{
	FCall* Call = FindCall(Id);
	if (Call->LobbyId != Current)
	{
		FinishCall(Id, EEOSPlatformLobbiesPrivate::NotInLobby());
		return;
	}
	Call->bStarted = true;
	const FString UserId = Call->UserId;
	const int64 LastRejection = GetLastRejection();
	if (!Lobbies->KickMember(UserId))
	{
		HandleRefused(Id, LastRejection);
		return;
	}
	// The lobby subsystem only logs when EOS refuses after all. The lobby layer watches whether the member goes.
	FinishCall(Id, EEOSPlatformLobbiesPrivate::Ok());
}

void UEEOSPlatformLobbies::Promote(const FString& LobbyId, const FString& UserId, FOnResult OnDone)
{
	if (!RequireCurrent(LobbyId, OnDone))
	{
		return;
	}
	const UEEOSSettings* Settings = UEEOSSettings::Get();
	if (Settings && !Settings->bAllowLobbyOwnerTransfer)
	{
		OnDone(EEOSPlatformLobbiesPrivate::Fail(EFResultCodes::NotAvailable, TEXT("Allow Lobby Owner Transfer is off in Project Settings > Extended EOS.")));
		return;
	}
	FCall& Call = AddCall(ECall::Promote, LobbyId);
	Call.UserId = UserId;
	Call.OnResult = MoveTemp(OnDone);
	StartCall(Call.Id);
}

void UEEOSPlatformLobbies::StartPromote(int64 Id)
{
	FCall* Call = FindCall(Id);
	if (Call->LobbyId != Current)
	{
		FinishCall(Id, EEOSPlatformLobbiesPrivate::NotInLobby());
		return;
	}
	if (Lobbies->IsLobbyChanging())
	{
		return;
	}
	Call->bStarted = true;
	const FString UserId = Call->UserId;
	const int64 LastRejection = GetLastRejection();
	if (!Lobbies->PromoteMember(UserId))
	{
		HandleRefused(Id, LastRejection);
	}
}

void UEEOSPlatformLobbies::HandlePromotionComplete(bool bSuccess, const FString& MemberId)
{
	const FString UserId = UEEOSBlueprintLibrary::ExtractProductUserId(MemberId);
	const FCall* Call = Calls.FindByPredicate([&UserId](const FCall& Candidate) { return Candidate.Kind == ECall::Promote && Candidate.bStarted && Candidate.UserId == UserId; });
	if (Call)
	{
		FinishCall(Call->Id, bSuccess ? EEOSPlatformLobbiesPrivate::Ok()
			: EEOSPlatformLobbiesPrivate::Fail(EFResultCodes::Failed, TEXT("EOS did not hand the lobby over; the log says why."), /*bRetryable*/ true));
	}
}

void UEEOSPlatformLobbies::Invite(const FString& LobbyId, const FString& UserId, FOnResult OnDone)
{
	if (!RequireCurrent(LobbyId, OnDone))
	{
		return;
	}
	FCall& Call = AddCall(ECall::Invite, LobbyId);
	Call.UserId = UserId;
	Call.OnResult = MoveTemp(OnDone);
	Call.bStarted = true;
	const int64 Id = Call.Id;
	TWeakObjectPtr<UEEOSPlatformLobbies> WeakThis(this);
	Lobbies->SendLobbyInvite(UserId, [WeakThis, Id](const FEEOSOperationOutcome& Outcome)
	{
		if (UEEOSPlatformLobbies* This = WeakThis.Get())
		{
			This->FinishCall(Id, MakeProblem(Outcome));
		}
	});
}

void UEEOSPlatformLobbies::ShowInviteUI(const FString& LobbyId, FOnResult OnDone)
{
	if (!RequireCurrent(LobbyId, OnDone))
	{
		return;
	}
	if (!Lobbies->GetEOSReadiness().bHasEpicAccount)
	{
		OnDone(EEOSPlatformLobbiesPrivate::Fail(EFResultCodes::NotAvailable, TEXT("The Epic overlay needs a user who is logged in with an Epic account.")));
		return;
	}
	const bool bShown = UI.IsValid() && UI->ShowInviteUI(UEEOSLobbySubsystem::GetLobbySessionName().ToString());
	OnDone(bShown ? EEOSPlatformLobbiesPrivate::Ok() : EEOSPlatformLobbiesPrivate::Fail(EFResultCodes::NotAvailable, TEXT("The Epic overlay did not open."), /*bRetryable*/ true));
}

// ── What EOS reports ────────────────────────────────────────────────────────

void UEEOSPlatformLobbies::HandleLobbyEvent(const FEEOSLobbyEvent& Event)
{
	if (!Provider.IsValid())
	{
		return;
	}
	if (Event.Type == EEOSLobbyEventType::InviteReceived)
	{
		if (InviteSenders.Num() >= EEOSPlatformLobbiesPrivate::MaxKnownInvites)
		{
			InviteSenders.Reset();
		}
		InviteSenders.Add(Event.LobbyId, Event.ProductUserId);
		if (FKnownLobby* Known = FindKnown(Event.LobbyId, EEOSPlatformLobbiesPrivate::InviteFreshSeconds))
		{
			// The invite may have opened the lobby for the user.
			Known->bNews = false;
		}
		Provider->NotifyLobbyInviteReceived(Event.LobbyId, Event.ProductUserId, EFLobby::FindOwnerName(Event.InvitedTo.Attributes, Event.ProductUserId));
		return;
	}
	if (Current.IsEmpty() || Event.LobbyId != Current)
	{
		return;
	}

	EEFLobbyLeaveReason Reason = EEFLobbyLeaveReason::Left;
	switch (Event.Type)
	{
	case EEOSLobbyEventType::MemberLeft:
		break;
	case EEOSLobbyEventType::MemberDisconnected:
		Reason = EEFLobbyLeaveReason::Disconnected;
		break;
	case EEOSLobbyEventType::MemberKicked:
		Reason = EEFLobbyLeaveReason::Kicked;
		break;
	case EEOSLobbyEventType::Closed:
		Reason = EEFLobbyLeaveReason::Closed;
		break;
	default:
		Provider->NotifyLobbyChanged(Current);
		return;
	}

	const bool bLocalUser = Event.Type == EEOSLobbyEventType::Closed || Event.ProductUserId == Provider->GetLocalUser().UserId;
	if (!bLocalUser)
	{
		Provider->NotifyLobbyMemberLeft(Current, Event.ProductUserId, Reason);
	}
	else if (Event.Type != EEOSLobbyEventType::MemberLeft)
	{
		if (IsMoving())
		{
			EndReason = Reason;
		}
		else
		{
			HandleEnded(Reason);
		}
	}
}

void UEEOSPlatformLobbies::HandleInviteAccepted(const FEEOSSessionInvite& Invite)
{
	if (!Invite.bValid || Invite.Target.Capacity.Backend != EEOSSessionBackend::Lobby || !Provider.IsValid() || !Sessions.IsValid())
	{
		return;
	}
	const FOnlineSessionSearchResult Native = Sessions->GetAcceptedInviteResult();
	Remember(Native, /*bInvited*/ true).bNews = true;
	const FString Sender = InviteSenders.FindRef(Invite.Target.SessionId);
	Provider->NotifyLobbyInviteAccepted(Invite.Target.SessionId, Sender,
		EFLobby::FindOwnerName(EEOSPlatformLobbiesPrivate::ReadAttributes(Native.Session.SessionSettings.Settings), Sender));
}

// ── Travelling ──────────────────────────────────────────────────────────────

FString UEEOSPlatformLobbies::MakeTravelAddress(const FString& EngineAddress, const FString& HostUserId, int32 Port)
{
	static const FString Prefix(TEXT("EOS:"));
	const int32 DefaultPort = FURL::UrlConfig.DefaultPort;
	const FString DefaultChannel = FString::Printf(TEXT(":%d"), DefaultPort % 256);

	FString Address = EngineAddress;
	const int32 IdStart = Address.Find(Prefix, ESearchCase::IgnoreCase);
	if (IdStart == INDEX_NONE)
	{
#if UE_VERSION_OLDER_THAN(5, 7, 0)
		Address = Prefix + HostUserId + TEXT(":GameNetDriver") + DefaultChannel;
#else
		Address = TEXT("[") + Prefix + HostUserId + TEXT("]");
#endif
	}
	else
	{
		// The session may still name the lobby's previous owner.
		int32 IdEnd = IdStart + Prefix.Len();
		while (IdEnd < Address.Len() && FChar::IsAlnum(Address[IdEnd]))
		{
			++IdEnd;
		}
		Address = Address.Left(IdStart) + Prefix + HostUserId + Address.RightChop(IdEnd);
	}

	// FURL takes "EOS:<id>" for a protocol. Brackets make it a host.
	if (Address == Prefix + HostUserId)
	{
		Address = TEXT("[") + Address + TEXT("]");
	}

	if (Port > 0 && Port != DefaultPort)
	{
		if (Address.EndsWith(TEXT("]")))
		{
			Address += FString::Printf(TEXT(":%d"), Port);
		}
		else if (Address.EndsWith(DefaultChannel))
		{
			// The engine's P2P channel is the port, cut to a byte.
			Address = Address.LeftChop(DefaultChannel.Len()) + FString::Printf(TEXT(":%d"), Port % 256);
		}
	}
	return Address;
}
