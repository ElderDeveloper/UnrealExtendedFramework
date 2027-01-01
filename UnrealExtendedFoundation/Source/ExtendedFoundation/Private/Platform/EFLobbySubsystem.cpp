// Copyright Moon Punch Games. All Rights Reserved.

#include "Platform/EFLobbySubsystem.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ExtendedFoundationModule.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Messages/EFMessageSubsystem.h"
#include "Misc/NetworkVersion.h"
#include "Platform/EFLobbyData.h"
#include "Platform/EFPlatformCallbacks.h"
#include "Platform/EFPlatformMessages.h"
#include "Platform/EFPlatformSettings.h"
#include "Platform/EFPlatformSubsystem.h"
#include "Status/EFServiceStatus.h"
#include "Subsystems/EFSubsystems.h"

namespace EFLobbyPrivate
{
	using EFPlatformPrivate::Deferred;

	const TCHAR* const Source = TEXT("Lobby");

	/** Stores report changes; reading the lobby this often as well catches what a report missed. */
	constexpr double RefreshIntervalSeconds = 1.0;

	/** How long a new member stays out of sight while their name is on its way. */
	constexpr double NameWaitSeconds = 2.0;

	/** How long a kicked member may take to leave, and a promoted one to become the owner. */
	constexpr float MemberWaitSeconds = 10.f;

	/** A search asks for this many more, because the user's own lobby and ones they were kicked from are left out. */
	constexpr int32 ExtraSearchResults = 10;

	/** Lobbies looked at for a join code. More than one only when two lobbies happen to share a code. */
	constexpr int32 MaxCodeResults = 10;

	FEFResult Fail(const TCHAR* Code, const FString& Message, bool bRetryable = false)
	{
		return FEFResult::Failure(Source, Code, Message, bRetryable);
	}

	FEFResult Invalid(const FString& Problem)
	{
		return FEFResult::InvalidArgument(Source, Problem);
	}

	FEFResult Missing(const FString& What)
	{
		return FEFResult::NotAvailable(Source, What);
	}

	FEFResult NotInLobby()
	{
		return Fail(EFPlatformResultCodes::NotInLobby, TEXT("the user is in no lobby"));
	}

	// Answers that must not come before the call returned

	void AnswerLater(UEFLobbySubsystem::FOnResult OnDone, const FEFResult& Result)
	{
		Deferred<const FEFResult&>(MoveTemp(OnDone), MakeShared<bool>(false))(Result);
	}

	void AnswerLater(UEFLobbySubsystem::FOnLobby OnDone, const FEFResult& Result, const FEFLobbyInfo& Lobby = FEFLobbyInfo())
	{
		Deferred<const FEFResult&, const FEFLobbyInfo&>(MoveTemp(OnDone), MakeShared<bool>(false))(Result, Lobby);
	}

	void AnswerLater(UEFLobbySubsystem::FOnLobbies OnDone, const FEFResult& Result)
	{
		Deferred<const FEFResult&, const TArray<FEFLobbyInfo>&>(MoveTemp(OnDone), MakeShared<bool>(false))(Result, TArray<FEFLobbyInfo>());
	}

	template <typename TPayload>
	void SendOnBus(const UEFLobbySubsystem& Lobbies, FGameplayTag Channel, const TPayload& Payload)
	{
		if (UEFPlatformSettings::Get()->bBroadcastMessages)
		{
			if (UEFMessageSubsystem* Messages = Lobbies.GetGameInstance() ? Lobbies.GetGameInstance()->GetSubsystem<UEFMessageSubsystem>() : nullptr)
			{
				Messages->PublishFrom(&Lobbies, Channel, Payload);
			}
		}
	}
}

UEFLobbySubsystem* UEFLobbySubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFLobbySubsystem>(WorldContextObject);
}

FString UEFLobbySubsystem::GetLobbyVersion()
{
	const FString& Configured = UEFPlatformSettings::Get()->LobbyVersion;
	return Configured.IsEmpty() ? FString::Printf(TEXT("%08X"), FNetworkVersion::GetLocalNetworkVersion()) : Configured;
}

void UEFLobbySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFMessageSubsystem>();
	Collection.InitializeDependency<UEFPlatformSubsystem>();
	bReady = true;

	TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
	StatusHandle = FEFServiceStatusRegistry::Register(TEXT("Lobbies"), [WeakThis]
	{
		FEFServiceStatus Status;
		const UEFLobbySubsystem* This = WeakThis.Get();
		if (!This || !This->bReady)
		{
			return Status;
		}

		const FEFLobbyInfo& Lobby = This->Current;
		if (Lobby.IsValid())
		{
			Status.State = EEFServiceState::Ready;
			// No names and no lobby id: reports with this get pasted into bug trackers.
			Status.Summary = FString::Printf(TEXT("in a lobby on %s, %d of %d players%s"), *Lobby.Id.Provider.ToString(), Lobby.MemberCount, Lobby.MaxMembers,
				This->IsLobbyOwner() ? TEXT(", owner") : TEXT(""));
			Status.Details.Add(TEXT("Visibility"), EFLobby::VisibilityToString(Lobby.Visibility));
			Status.Details.Add(TEXT("Joinable"), Lobby.bJoinable ? TEXT("yes") : TEXT("no"));
			Status.Details.Add(TEXT("Server"), Lobby.bHasServer ? TEXT("announced") : TEXT("none"));
		}
		else
		{
			FEFResult Problem;
			const UEFPlatformProviderSubsystem* Provider = This->FindLobbyProvider(Problem);
			Status.State = Provider ? EEFServiceState::Ready : EEFServiceState::Unavailable;
			Status.Summary = Provider ? FString::Printf(TEXT("in no lobby (%s serves them)"), *Provider->GetProviderName().ToString()) : Problem.Message;
		}
		Status.Details.Add(TEXT("Version"), GetLobbyVersion());
		return Status;
	});
}

void UEFLobbySubsystem::Deinitialize()
{
	bReady = false;
	FEFServiceStatusRegistry::Unregister(StatusHandle);
	StatusHandle = 0;
	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}

	// Callers may be tearing down too; answer them, with a clear Cancelled.
	const FEFResult Cancelled = FEFResult::Cancelled(EFLobbyPrivate::Source);
	AnswerEntry(LiveEntry.Id, Cancelled);
	const TArray<FStep> AbortedSteps = MoveTemp(Steps);
	Steps.Reset();
	for (const FStep& Step : AbortedSteps)
	{
		if (Step.Abort)
		{
			Step.Abort(Cancelled);
		}
	}
	const TArray<FSearchRequest> AbortedSearches = MoveTemp(Searches);
	Searches.Reset();
	RunningSearchId = 0;
	for (const FSearchRequest& Request : AbortedSearches)
	{
		Request.OnDone(Cancelled, TArray<FEFLobbyInfo>());
	}

	// Without this the user would stay in the lobby until the store notices that the game is gone.
	UEFPlatformProviderSubsystem* Provider = CurrentProvider.Get();
	const FString LobbyId = Current.Id.Id;
	const TArray<FMemberWait> AbortedWaits = ResetLobby();
	if (Provider && !LobbyId.IsEmpty())
	{
		Provider->LeaveLobby(LobbyId, [](const FEFResult&) {});
	}
	for (const FMemberWait& Wait : AbortedWaits)
	{
		Wait.OnDone(Cancelled);
	}

	Super::Deinitialize();
}

// Providers

UEFPlatformProviderSubsystem* UEFLobbySubsystem::FindLobbyProvider(FEFResult& OutProblem) const
{
	const UEFPlatformSubsystem* Platform = UEFPlatformSubsystem::Get(this);
	UEFPlatformProviderSubsystem* Provider = Platform ? Platform->GetProvider(EEFPlatformFeature::Lobbies) : nullptr;
	if (!Provider)
	{
		OutProblem = Platform ? Platform->NoProvider(EEFPlatformFeature::Lobbies) : EFLobbyPrivate::Missing(TEXT("the platform subsystem"));
	}
	return Provider;
}

UEFPlatformProviderSubsystem* UEFLobbySubsystem::FindProviderOf(const FEFLobbyId& LobbyId, FEFResult& OutProblem) const
{
	if (!LobbyId.IsValid())
	{
		OutProblem = EFLobbyPrivate::Invalid(TEXT("the lobby id is empty"));
		return nullptr;
	}

	const UEFPlatformSubsystem* Platform = UEFPlatformSubsystem::Get(this);
	UEFPlatformProviderSubsystem* Provider = Platform ? Platform->FindProvider(LobbyId.Provider) : nullptr;
	if (!Provider || !Provider->IsFeatureAvailable(EEFPlatformFeature::Lobbies))
	{
		OutProblem = EFLobbyPrivate::Missing(FString::Printf(TEXT("%s, where the lobby lives,"), *LobbyId.Provider.ToString()));
		// A registered store may only be waiting for its sign-in.
		OutProblem.bRetryable = Provider && Provider->SupportsFeature(EEFPlatformFeature::Lobbies);
		return nullptr;
	}
	return Provider;
}

// Entering and leaving

void UEFLobbySubsystem::EnqueueStep(TFunction<void()> Run, TFunction<void(const FEFResult& Result)> Abort)
{
	Steps.Add(FStep{ MoveTemp(Run), MoveTemp(Abort) });
	EnsureTicker();
}

void UEFLobbySubsystem::RunSteps()
{
	while (bReady && !bStepRunning && Steps.Num() > 0)
	{
		const FStep Step = MoveTemp(Steps[0]);
		Steps.RemoveAt(0);
		bStepRunning = true;
		Step.Run();
	}
}

int64 UEFLobbySubsystem::BeginEntry(FOnLobby OnDone)
{
	if (!bReady)
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), FEFResult::Cancelled(EFLobbyPrivate::Source));
		return 0;
	}
	if (LiveEntry.Id != 0)
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Fail(EFPlatformResultCodes::Busy,
			TEXT("another create or join is still running; wait for it, or stop it with CancelPendingEntry"), /*bRetryable*/ true));
		return 0;
	}
	LiveEntry.Id = ++LastEntryId;
	LiveEntry.OnDone = MoveTemp(OnDone);
	return LiveEntry.Id;
}

bool UEFLobbySubsystem::FLiveEntry::CanReturnWith(const UEFPlatformProviderSubsystem* Provider) const
{
	if (!Provider || PreviousProvider.Get() != Provider || PreviousUserId.IsEmpty())
	{
		return false;
	}
	const FEFPlatformUser User = Provider->GetLocalUser();
	return User.bSignedIn && User.UserId.Equals(PreviousUserId, ESearchCase::CaseSensitive);
}

void UEFLobbySubsystem::FLiveEntry::Answer(const FEFResult& Result, const FEFLobbyInfo& Lobby) const
{
	if (!OnDone)
	{
		return;
	}
	if (SwitchFailure.IsSet() && !Result.IsCancelled())
	{
		FEFResult Original = SwitchFailure.GetValue();
		Original.Message += Result.IsSuccess() && Lobby.Id == PreviousId
			? TEXT(" Returned to the previous lobby.") : TEXT(" Could not return to the previous lobby.");
		OnDone(Original, FEFLobbyInfo());
		return;
	}
	OnDone(Result, Lobby);
}

void UEFLobbySubsystem::AnswerEntry(int64 EntryId, const FEFResult& Result)
{
	if (!IsLive(EntryId))
	{
		return;
	}
	const FLiveEntry Entry = MoveTemp(LiveEntry);
	LiveEntry = FLiveEntry();
	if (!Result.IsSuccess() && !Result.IsCancelled())
	{
		UE_LOG(LogExtendedFoundation, Log, TEXT("Lobby: could not enter: %s"), *Result.ToString());
	}
	// A copy, because the callback may leave the lobby again.
	const FEFLobbyInfo Lobby = Result.IsSuccess() ? Current : FEFLobbyInfo();
	Entry.Answer(Result, Lobby);
}

void UEFLobbySubsystem::FinishEntry(int64 EntryId, const FEFResult& Result)
{
	if (bReady && IsLive(EntryId) && !Result.IsSuccess() && !Result.IsCancelled() && !Current.IsValid()
		&& LiveEntry.PreviousId.IsValid() && !LiveEntry.SwitchFailure.IsSet())
	{
		// EOS must release its one named session before joining. A final slot can disappear in
		// between. Stay in this step and use the normal admission checks for one return attempt.
		LiveEntry.SwitchFailure = Result;
		if (LiveEntry.CanReturnWith(LiveEntry.PreviousProvider.Get()))
		{
			const FEFLobbyId Previous = LiveEntry.PreviousId;
			RunJoin(EntryId, Previous);
			return;
		}
	}
	FinishStep();
	AnswerEntry(EntryId, Result);
}

void UEFLobbySubsystem::CancelPendingEntry()
{
	if (LiveEntry.Id != 0)
	{
		// The step that serves it notices, and leaves the lobby again when the store let the user in meanwhile.
		EFLobbyPrivate::AnswerLater(MoveTemp(LiveEntry.OnDone), FEFResult::Cancelled(EFLobbyPrivate::Source));
		LiveEntry = FLiveEntry();
	}
}

void UEFLobbySubsystem::CreateLobby(const FEFLobbySettings& Settings, FOnLobby OnDone)
{
	FEFLobbySettings Checked = Settings;
	Checked.Attributes.Reset();
	FString Problem = EFLobbyData::CollectChanges(Settings.Attributes, TMap<FString, FString>(), Checked.Attributes);
	if (Problem.IsEmpty() && Settings.MaxMembers < 1)
	{
		Problem = TEXT("a lobby needs room for at least one player");
	}
	if (!Problem.IsEmpty())
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Invalid(Problem));
		return;
	}
	if (const int64 EntryId = BeginEntry(MoveTemp(OnDone)))
	{
		EnqueueStep([this, EntryId, Checked] { RunCreate(EntryId, Checked); });
	}
}

void UEFLobbySubsystem::RunCreate(int64 EntryId, const FEFLobbySettings& Settings)
{
	FEFResult Problem = FEFResult::Cancelled(EFLobbyPrivate::Source);
	UEFPlatformProviderSubsystem* Provider = IsLive(EntryId) ? FindLobbyProvider(Problem) : nullptr;
	if (Provider && Settings.MaxMembers > Provider->GetMaxLobbyMembers())
	{
		Problem = EFLobbyPrivate::Invalid(FString::Printf(TEXT("a lobby on %s holds at most %d players, not %d"),
			*Provider->GetProviderName().ToString(), Provider->GetMaxLobbyMembers(), Settings.MaxMembers));
		Provider = nullptr;
	}
	if (!Provider)
	{
		FinishEntry(EntryId, Problem);
		return;
	}

	FEFLobbySettings Raw = Settings;
	Raw.Attributes.Reset();
	for (const TPair<FString, FString>& Pair : Settings.Attributes)
	{
		if (!Pair.Value.IsEmpty())
		{
			Raw.Attributes.Add(Pair.Key, Pair.Value);
		}
	}
	const FEFPlatformUser User = Provider->GetLocalUser();
	Raw.Attributes.Add(EFLobbyData::BuildKey, GetLobbyVersion());
	Raw.Attributes.Add(EFLobbyData::VisibilityKey, EFLobby::VisibilityToString(Settings.Visibility));
	Raw.Attributes.Add(EFLobbyData::OwnerKey, User.UserId);
	if (!User.DisplayName.IsEmpty())
	{
		Raw.Attributes.Add(EFLobbyData::OwnerNameKey, EFLobbyData::MakeNameValue(User));
	}
	if (Settings.bCloseWhenOwnerLeaves)
	{
		Raw.Attributes.Add(EFLobbyData::BoundKey, EFLobbyData::Yes);
	}
	if (Settings.bUseJoinCode)
	{
		Raw.Attributes.Add(EFLobbyData::JoinCodeKey, EFLobby::MakeJoinCode(FMath::Clamp(UEFPlatformSettings::Get()->JoinCodeLength, 4, 12)));
		Raw.Visibility = EEFLobbyVisibility::Public;
	}

	TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
	const FProviderPtr WeakProvider(Provider);
	Provider->CreateLobby(Raw, [WeakThis, WeakProvider, EntryId](const FEFResult& Result, const FEFLobbyInfo& Lobby)
	{
		if (UEFLobbySubsystem* This = WeakThis.Get())
		{
			This->HandleEntryAnswer(EntryId, WeakProvider, Result, Lobby.Id.Id, /*bJoined*/ false);
		}
	});
}

void UEFLobbySubsystem::JoinLobby(const FEFLobbyId& LobbyId, FOnLobby OnDone)
{
	if (!LobbyId.IsValid())
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Invalid(TEXT("the lobby id is empty")));
		return;
	}
	if (const int64 EntryId = BeginEntry(MoveTemp(OnDone)))
	{
		const FEFLobbyId Id = LobbyId;
		EnqueueStep([this, EntryId, Id] { RunJoin(EntryId, Id); });
	}
}

void UEFLobbySubsystem::JoinLobbyByCode(const FString& Code, FOnLobby OnDone)
{
	const FString Normalized = EFLobby::NormalizeJoinCode(Code);
	if (Normalized.IsEmpty())
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Invalid(TEXT("the join code is empty")));
		return;
	}
	if (const int64 EntryId = BeginEntry(MoveTemp(OnDone)))
	{
		EnqueueStep([this, EntryId, Normalized] { RunJoinByCode(EntryId, Normalized); });
	}
}

void UEFLobbySubsystem::RunJoin(int64 EntryId, const FEFLobbyId& LobbyId)
{
	FEFResult Problem = FEFResult::Cancelled(EFLobbyPrivate::Source);
	UEFPlatformProviderSubsystem* Provider = IsLive(EntryId) ? FindProviderOf(LobbyId, Problem) : nullptr;
	if (!Provider)
	{
		FinishEntry(EntryId, Problem);
		return;
	}
	if (LiveEntry.SwitchFailure.IsSet() && !LiveEntry.CanReturnWith(Provider))
	{
		FinishEntry(EntryId, EFLobbyPrivate::Missing(TEXT("the original account")));
		return;
	}
	if (Current.Id == LobbyId)
	{
		FinishEntry(EntryId, FEFResult::Success(LobbyId.Provider));
		return;
	}

	// Look first, so that a lobby that will not have the user does not cost them the one they are in.
	// Stores do not tell about every lobby; then joining shows.
	TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
	const FProviderPtr WeakProvider(Provider);
	const FString Id = LobbyId.Id;
	Provider->QueryLobby(Id, [WeakThis, WeakProvider, EntryId, Id](const FEFResult& Result, const FEFLobbyInfo& Raw)
	{
		UEFLobbySubsystem* This = WeakThis.Get();
		if (!This || !This->bReady)
		{
			return;
		}
		FEFResult Verdict = FEFResult::Success(EFLobbyPrivate::Source);
		const UEFPlatformProviderSubsystem* Asked = WeakProvider.Get();
		if (Result.IsSuccess() && Asked)
		{
			Verdict = This->CheckAdmission(*Asked, Raw, /*bCheckRoom*/ true);
		}
		else if (Result.HasCode(EFPlatformResultCodes::NotFound))
		{
			Verdict = Result;
		}

		if (Verdict.IsSuccess())
		{
			This->RunNativeJoin(EntryId, WeakProvider, Id);
		}
		else
		{
			This->FinishEntry(EntryId, Verdict);
		}
	});
}

void UEFLobbySubsystem::RunJoinByCode(int64 EntryId, const FString& Code)
{
	FEFResult Problem = FEFResult::Cancelled(EFLobbyPrivate::Source);
	UEFPlatformProviderSubsystem* Provider = IsLive(EntryId) ? FindLobbyProvider(Problem) : nullptr;
	if (!Provider)
	{
		FinishEntry(EntryId, Problem);
		return;
	}

	// Without a filter for the version: a friend with another version should hear that, not "not found".
	FEFLobbySearch Search;
	Search.MaxResults = EFLobbyPrivate::MaxCodeResults;
	Search.MinOpenSlots = 0;
	Search.Filters.Add(FEFLobbyFilter(EFLobbyData::JoinCodeKey, Code));

	const FProviderPtr WeakProvider(Provider);
	EnqueueSearch(WeakProvider, Search, [this, WeakProvider, EntryId, Code](const FEFResult& Result, const TArray<FEFLobbyInfo>& Lobbies)
	{
		const UEFPlatformProviderSubsystem* Asked = WeakProvider.Get();
		if (!Result.IsSuccess() || !Asked)
		{
			FinishEntry(EntryId, Result.IsSuccess() ? EFLobbyPrivate::Missing(TEXT("the store")) : Result);
			return;
		}

		FEFResult Verdict = EFLobbyPrivate::Fail(EFPlatformResultCodes::NotFound, FString::Printf(TEXT("no open lobby has the join code %s"), *Code));
		for (const FEFLobbyInfo& Raw : Lobbies)
		{
			if (EFLobbyData::Find(Raw.Attributes, EFLobbyData::JoinCodeKey) != Code)
			{
				continue;
			}
			const FEFLobbyId Found(Asked->GetProviderName(), Raw.Id.Id);
			if (Current.Id == Found)
			{
				FinishEntry(EntryId, FEFResult::Success(Found.Provider));
				return;
			}
			Verdict = CheckAdmission(*Asked, Raw, /*bCheckRoom*/ true);
			if (Verdict.IsSuccess())
			{
				RunNativeJoin(EntryId, WeakProvider, Found.Id);
				return;
			}
		}
		FinishEntry(EntryId, Verdict);
	});
}

void UEFLobbySubsystem::RunNativeJoin(int64 EntryId, FProviderPtr WeakProvider, const FString& LobbyId)
{
	UEFPlatformProviderSubsystem* Provider = WeakProvider.Get();
	if (!Provider || !IsLive(EntryId))
	{
		FinishEntry(EntryId, EFLobbyPrivate::Missing(TEXT("the store")));
		return;
	}
	if (LiveEntry.SwitchFailure.IsSet())
	{
		if (!LiveEntry.CanReturnWith(Provider))
		{
			FinishEntry(EntryId, EFLobbyPrivate::Missing(TEXT("the original account")));
			return;
		}
	}
	else if (Current.IsValid() && CurrentProvider.Get() == Provider && !EFLobbyData::IsSameText(Current.Id.Id, LobbyId))
	{
		LiveEntry.PreviousId = Current.Id;
		LiveEntry.PreviousProvider = Provider;
		LiveEntry.PreviousUserId = Provider->GetLocalUser().UserId;
	}
	TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
	const FString Id = LobbyId;
	Provider->JoinLobby(Id, [WeakThis, WeakProvider, EntryId, Id](const FEFResult& Result, const FEFLobbyInfo&)
	{
		if (UEFLobbySubsystem* This = WeakThis.Get())
		{
			This->HandleEntryAnswer(EntryId, WeakProvider, Result, Id, /*bJoined*/ true);
		}
	});
}

void UEFLobbySubsystem::HandleEntryAnswer(int64 EntryId, FProviderPtr WeakProvider, const FEFResult& Result, const FString& LobbyId, bool bJoined)
{
	if (!bReady)
	{
		// Everyone was answered already, and the provider leaves the lobby when it shuts down.
		return;
	}

	UEFPlatformProviderSubsystem* Provider = WeakProvider.Get();
	FEFResult Verdict = Result;
	FEFLobbyInfo Raw;
	if (Result.IsSuccess())
	{
		if (!Provider)
		{
			Verdict = EFLobbyPrivate::Missing(TEXT("the store"));
		}
		else if (!IsLive(EntryId))
		{
			Verdict = FEFResult::Cancelled(EFLobbyPrivate::Source);
		}
		else if (!Provider->GetLobby(LobbyId, Raw))
		{
			Verdict = EFLobbyPrivate::Fail(EFResultCodes::Failed, TEXT("the lobby was gone right after entering it"), /*bRetryable*/ true);
		}
		else if (bJoined)
		{
			// The store may not have told before joining, and the owner may have changed something since.
			Verdict = CheckAdmission(*Provider, Raw, /*bCheckRoom*/ false);
		}
	}

	// From here on the entry is done; a listener that hears about it cannot cancel it any more.
	FLiveEntry Entry;
	if (Verdict.IsSuccess())
	{
		Entry = MoveTemp(LiveEntry);
		LiveEntry = FLiveEntry();
	}

	// Stores that hold one lobby at a time have left the previous one by now, even when the new one did not work out.
	UEFPlatformProviderSubsystem* PreviousProvider = CurrentProvider.Get();
	const FEFLobbyId PreviousId = Current.Id;
	FEFLobbyInfo Ignored;
	const bool bStillInPrevious = PreviousId.IsValid() && PreviousProvider && PreviousProvider->GetLobby(PreviousId.Id, Ignored);
	if (Verdict.IsSuccess() || !bStillInPrevious)
	{
		EndLobby(Verdict.IsSuccess() ? EEFLobbyLeaveReason::Left : ReportedEnd.Get(EEFLobbyLeaveReason::Left));
	}

	TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
	if (!Verdict.IsSuccess())
	{
		if (!Result.IsSuccess() || !Provider)
		{
			FinishEntry(EntryId, Verdict);
			return;
		}
		Provider->LeaveLobby(LobbyId, [WeakThis, EntryId, Verdict](const FEFResult&)
		{
			if (UEFLobbySubsystem* This = WeakThis.Get())
			{
				This->FinishEntry(EntryId, Verdict);
			}
		});
		return;
	}

	if (bStillInPrevious)
	{
		PreviousProvider->LeaveLobby(PreviousId.Id, [WeakThis](const FEFResult&)
		{
			if (UEFLobbySubsystem* This = WeakThis.Get())
			{
				This->FinishStep();
			}
		});
	}
	else
	{
		FinishStep();
	}
	if (bReady)
	{
		EnterLobby(*Provider, Raw);
	}
	if (Entry.OnDone)
	{
		const FEFLobbyInfo Lobby = Current;
		Entry.Answer(Lobby.IsValid() ? FEFResult::Success(Lobby.Id.Provider) : FEFResult::Cancelled(EFLobbyPrivate::Source), Lobby);
	}
}

FEFResult UEFLobbySubsystem::CheckAdmission(const UEFPlatformProviderSubsystem& Provider, const FEFLobbyInfo& Raw, bool bCheckRoom) const
{
	// A lobby without the attribute was made by the store's own API; whether it fits is up to the game.
	const FString Build = EFLobbyData::Find(Raw.Attributes, EFLobbyData::BuildKey);
	if (!Build.IsEmpty() && !EFLobbyData::IsSameText(Build, GetLobbyVersion()))
	{
		return EFLobbyPrivate::Fail(EFPlatformResultCodes::VersionMismatch, FString::Printf(TEXT("the lobby is for version %s of the game; this is %s"), *Build, *GetLobbyVersion()));
	}
	if (EFLobbyData::IsKicked(EFLobbyData::Find(Raw.Attributes, EFLobbyData::KickedKey), Provider.GetLocalUser().UserId))
	{
		return EFLobbyPrivate::Fail(EFPlatformResultCodes::LobbyKicked, TEXT("the owner removed the user from this lobby"));
	}
	if (!Raw.bJoinable || !EFLobbyData::Find(Raw.Attributes, EFLobbyData::LockedKey).IsEmpty())
	{
		return EFLobbyPrivate::Fail(EFPlatformResultCodes::LobbyLocked, TEXT("the lobby lets nobody in at the moment"), /*bRetryable*/ true);
	}
	if (bCheckRoom && Raw.MaxMembers > 0 && Raw.MemberCount >= Raw.MaxMembers)
	{
		return EFLobbyPrivate::Fail(EFPlatformResultCodes::LobbyFull, TEXT("the lobby is full"), /*bRetryable*/ true);
	}
	return FEFResult::Success(EFLobbyPrivate::Source);
}

void UEFLobbySubsystem::EnterLobby(UEFPlatformProviderSubsystem& Provider, const FEFLobbyInfo& Raw)
{
	Current = EFLobbyData::Cook(Provider, Raw, CurrentReserved);
	CurrentProvider = &Provider;
	LastRefreshTime = FPlatformTime::Seconds();
	const int32 Serial = ++LobbySerial;
	if (AcceptedInvite.LobbyId == Current.Id)
	{
		ClearAcceptedInvite();
	}
	EnsureTicker();
	UE_LOG(LogExtendedFoundation, Log, TEXT("Lobby: entered %s."), *Current.Id.ToString());

	// The other members' stores may not know the user's name.
	const FString Name = EFLobbyData::MakeNameValue(Provider.GetLocalUser());
	if (!Name.IsEmpty())
	{
		TMap<FString, FString> Attributes;
		Attributes.Add(EFLobbyData::MemberNameKey, Name);
		Provider.SetLobbyMemberAttributes(Current.Id.Id, Attributes, [](const FEFResult& Result)
		{
			if (!Result.IsSuccess() && !Result.IsCancelled())
			{
				UE_LOG(LogExtendedFoundation, Log, TEXT("Lobby: could not publish the user's name: %s"), *Result.ToString());
			}
		});
	}

	const FEFLobbyInfo Lobby = Current;
	OnLobbyEntered.Broadcast(Lobby);
	if (!bReady || LobbySerial != Serial) return;
	EFLobbyPrivate::SendOnBus(*this, EFPlatformMessages::LobbyEntered, FEFLobbyEnteredMessage{ Lobby });
	if (LobbySerial == Serial)
	{
		AnnounceIfServer();
	}
}

TArray<UEFLobbySubsystem::FMemberWait> UEFLobbySubsystem::ResetLobby()
{
	Current = FEFLobbyInfo();
	CurrentReserved.Reset();
	CurrentProvider.Reset();
	++LobbySerial;
	bRefreshWanted = false;
	ReportedEnd.Reset();
	LeaveReasons.Reset();
	NamelessSince.Reset();
	ReservedWrites.Reset();
	TArray<FMemberWait> Waits = MoveTemp(MemberWaits);
	MemberWaits.Reset();
	return Waits;
}

void UEFLobbySubsystem::EndLobby(EEFLobbyLeaveReason Reason)
{
	const FEFLobbyId LobbyId = Current.Id;
	if (!LobbyId.IsValid())
	{
		return;
	}
	if (Reason != EEFLobbyLeaveReason::Left && LobbyId == LiveEntry.PreviousId)
	{
		// A kick, disconnect or closure is not a voluntary release during the switch.
		LiveEntry.PreviousProvider.Reset();
	}
	const TArray<FMemberWait> Waits = ResetLobby();
	UE_LOG(LogExtendedFoundation, Log, TEXT("Lobby: out of %s (%s)."), *LobbyId.ToString(), EFLobby::ReasonToString(Reason));

	OnLobbyLeft.Broadcast(LobbyId, Reason);
	if (bReady) EFLobbyPrivate::SendOnBus(*this, EFPlatformMessages::LobbyLeft, FEFLobbyLeftMessage{ LobbyId, Reason });
	for (const FMemberWait& Wait : Waits)
	{
		Wait.OnDone(EFLobbyPrivate::NotInLobby());
	}
}

void UEFLobbySubsystem::WithdrawFromLobby(EEFLobbyLeaveReason Reason)
{
	// Before the event, so that the leave comes first when a listener joins another lobby at once.
	const FProviderPtr WeakProvider = CurrentProvider;
	const FString LobbyId = Current.Id.Id;
	EnqueueStep([this, WeakProvider, LobbyId]
	{
		UEFPlatformProviderSubsystem* Provider = WeakProvider.Get();
		if (!Provider)
		{
			FinishStep();
			return;
		}
		TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
		Provider->LeaveLobby(LobbyId, [WeakThis](const FEFResult&)
		{
			if (UEFLobbySubsystem* This = WeakThis.Get())
			{
				This->FinishStep();
			}
		});
	});
	EndLobby(Reason);
}

void UEFLobbySubsystem::LeaveLobby(FOnResult OnDone)
{
	if (!bReady)
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), FEFResult::Cancelled(EFLobbyPrivate::Source));
		return;
	}
	CancelPendingEntry();
	EnqueueStep([this, OnDone] { RunLeave(OnDone); }, OnDone);
}

void UEFLobbySubsystem::RunLeave(FOnResult OnDone)
{
	UEFPlatformProviderSubsystem* Provider = CurrentProvider.Get();
	if (!Current.IsValid() || !Provider)
	{
		FinishStep();
		EndLobby(EEFLobbyLeaveReason::Left);
		if (OnDone)
		{
			OnDone(FEFResult::Success(EFLobbyPrivate::Source));
		}
		return;
	}

	TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
	const FEFLobbyId LobbyId = Current.Id;
	Provider->LeaveLobby(LobbyId.Id, [WeakThis, LobbyId, OnDone](const FEFResult& Result)
	{
		FEFResult Answer = Result;
		if (UEFLobbySubsystem* This = WeakThis.Get())
		{
			This->FinishStep();
			if (This->Current.Id == LobbyId)
			{
				// When the store failed, the user may still be in; then the game should know.
				FEFLobbyInfo Ignored;
				const UEFPlatformProviderSubsystem* Asked = This->CurrentProvider.Get();
				if (Result.IsSuccess() || !Asked || !Asked->GetLobby(LobbyId.Id, Ignored))
				{
					This->EndLobby(EEFLobbyLeaveReason::Left);
				}
			}
			if (This->bReady && This->Current.Id != LobbyId)
			{
				Answer = FEFResult::Success(LobbyId.Provider);
			}
		}
		if (OnDone)
		{
			OnDone(Answer);
		}
	});
}

// Searching

void UEFLobbySubsystem::FindLobbies(const FEFLobbySearch& Search, FOnLobbies OnDone)
{
	FEFLobbySearch Raw;
	Raw.MinOpenSlots = FMath::Max(Search.MinOpenSlots, 0);
	for (const FEFLobbyFilter& Filter : Search.Filters)
	{
		FString FilterProblem = EFLobby::FindAttributeProblem(Filter.Key, Filter.Value);
		const bool bComparesNumbers = Filter.Op != EEFLobbyFilterOp::Equal && Filter.Op != EEFLobbyFilterOp::NotEqual;
		if (FilterProblem.IsEmpty() && bComparesNumbers && !Filter.Value.IsNumeric())
		{
			FilterProblem = FString::Printf(TEXT("the filter on '%s' compares numbers, but '%s' is none"), *Filter.Key, *Filter.Value);
		}
		if (!FilterProblem.IsEmpty())
		{
			EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Invalid(FilterProblem));
			return;
		}
		Raw.Filters.Add(FEFLobbyFilter(EFLobby::NormalizeKey(Filter.Key), Filter.Value, Filter.Op));
	}

	FEFResult Problem = FEFResult::Cancelled(EFLobbyPrivate::Source);
	UEFPlatformProviderSubsystem* Provider = bReady ? FindLobbyProvider(Problem) : nullptr;
	if (!Provider)
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), Problem);
		return;
	}

	const int32 MaxResults = FMath::Clamp(Search.MaxResults, 1, EFLobby::MaxSearchResults);
	Raw.MaxResults = FMath::Min(MaxResults + EFLobbyPrivate::ExtraSearchResults, EFLobby::MaxSearchResults);
	Raw.Filters.Add(FEFLobbyFilter(EFLobbyData::BuildKey, GetLobbyVersion()));
	Raw.Filters.Add(FEFLobbyFilter(EFLobbyData::VisibilityKey, EFLobby::VisibilityToString(EEFLobbyVisibility::Public)));

	const FProviderPtr WeakProvider(Provider);
	EnqueueSearch(WeakProvider, Raw, [this, WeakProvider, Raw, MaxResults, OnDone](const FEFResult& Result, const TArray<FEFLobbyInfo>& Found)
	{
		TArray<FEFLobbyInfo> Lobbies;
		const UEFPlatformProviderSubsystem* Asked = Result.IsSuccess() ? WeakProvider.Get() : nullptr;
		if (Asked)
		{
			for (const FEFLobbyInfo& RawLobby : Found)
			{
				if (Lobbies.Num() < MaxResults && IsSearched(*Asked, RawLobby, Raw))
				{
					Lobbies.Add(EFLobbyData::Cook(*Asked, RawLobby));
				}
			}
		}
		if (OnDone)
		{
			OnDone(Result, Lobbies);
		}
	});
}

bool UEFLobbySubsystem::IsSearched(const UEFPlatformProviderSubsystem& Provider, const FEFLobbyInfo& Raw, const FEFLobbySearch& Search) const
{
	const FEFLobbyId Id(Provider.GetProviderName(), Raw.Id.Id);
	if (!Id.IsValid() || Id == Current.Id)
	{
		return false;
	}
	if (Raw.MaxMembers > 0 && Raw.MaxMembers - Raw.MemberCount < Search.MinOpenSlots)
	{
		return false;
	}
	for (const FEFLobbyFilter& Filter : Search.Filters)
	{
		if (!EFLobby::Matches(Filter, Raw.Attributes))
		{
			return false;
		}
	}
	return CheckAdmission(Provider, Raw, /*bCheckRoom*/ false).IsSuccess();
}

void UEFLobbySubsystem::QueryLobby(const FEFLobbyId& LobbyId, FOnLobby OnDone)
{
	if (Current.IsValid() && Current.Id == LobbyId)
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), FEFResult::Success(LobbyId.Provider), Current);
		return;
	}
	FEFResult Problem;
	UEFPlatformProviderSubsystem* Provider = FindProviderOf(LobbyId, Problem);
	if (!Provider)
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), Problem);
		return;
	}

	const FProviderPtr WeakProvider(Provider);
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	Provider->QueryLobby(LobbyId.Id, EFLobbyPrivate::Deferred<const FEFResult&, const FEFLobbyInfo&>([WeakProvider, OnDone](const FEFResult& Result, const FEFLobbyInfo& Raw)
	{
		if (OnDone)
		{
			const UEFPlatformProviderSubsystem* Asked = WeakProvider.Get();
			OnDone(Result, Result.IsSuccess() && Asked ? EFLobbyData::Cook(*Asked, Raw) : FEFLobbyInfo());
		}
	}, bReturned));
	*bReturned = true;
}

void UEFLobbySubsystem::EnqueueSearch(FProviderPtr Provider, const FEFLobbySearch& Search, FOnLobbies OnDone)
{
	FSearchRequest& Request = Searches.AddDefaulted_GetRef();
	Request.Id = ++LastSearchId;
	Request.Provider = Provider;
	Request.Search = Search;
	Request.OnDone = MoveTemp(OnDone);
	EnsureTicker();
}

void UEFLobbySubsystem::RunNextSearch()
{
	if (!bReady || RunningSearchId != 0 || Searches.Num() == 0)
	{
		return;
	}
	const int64 SearchId = Searches[0].Id;
	RunningSearchId = SearchId;
	UEFPlatformProviderSubsystem* Provider = Searches[0].Provider.Get();
	if (!Provider)
	{
		HandleSearchAnswer(SearchId, EFLobbyPrivate::Missing(TEXT("the store")), TArray<FEFLobbyInfo>());
		return;
	}

	// A copy, because the answer removes the request.
	const FEFLobbySearch Search = Searches[0].Search;
	TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
	Provider->FindLobbies(Search, [WeakThis, SearchId](const FEFResult& Result, const TArray<FEFLobbyInfo>& Lobbies)
	{
		if (UEFLobbySubsystem* This = WeakThis.Get())
		{
			This->HandleSearchAnswer(SearchId, Result, Lobbies);
		}
	});
}

void UEFLobbySubsystem::HandleSearchAnswer(int64 SearchId, const FEFResult& Result, const TArray<FEFLobbyInfo>& Lobbies)
{
	if (RunningSearchId != SearchId || Searches.Num() == 0)
	{
		return;
	}
	const FSearchRequest Request = MoveTemp(Searches[0]);
	Searches.RemoveAt(0);
	RunningSearchId = 0;
	Request.OnDone(Result, Lobbies);
}

// Keeping up with the lobby

bool UEFLobbySubsystem::IsLobbyOwner() const
{
	const UEFPlatformProviderSubsystem* Provider = CurrentProvider.Get();
	return Provider && !Current.OwnerId.IsEmpty() && Current.OwnerId == Provider->GetLocalUser().UserId;
}

void UEFLobbySubsystem::RefreshLobby()
{
	if (!Current.IsValid() || bRefreshing)
	{
		return;
	}
	bRefreshWanted = false;
	LastRefreshTime = FPlatformTime::Seconds();

	UEFPlatformProviderSubsystem* Provider = CurrentProvider.Get();
	FEFLobbyInfo Raw;
	if (ReportedEnd.IsSet() || !Provider || !Provider->GetLobby(Current.Id.Id, Raw))
	{
		// While a step runs, the user is on the way out or into another lobby.
		EndLobby(ReportedEnd.Get(bStepRunning ? EEFLobbyLeaveReason::Left : EEFLobbyLeaveReason::Disconnected));
		return;
	}

	TGuardValue<bool> RefreshGuard(bRefreshing, true);
	const FEFLobbyInfo Previous = MoveTemp(Current);
	const FString PreviousServer = EFLobbyData::Find(CurrentReserved, EFLobbyData::ServerKey);
	Current = EFLobbyData::Cook(*Provider, Raw, CurrentReserved);

	HoldBackNameless(Previous);

	// Members keep their place in the list, so a lobby screen does not shuffle.
	TMap<FString, int32> Places;
	for (const FEFLobbyMember& Member : Previous.Members)
	{
		Places.Add(Member.UserId, Places.Num());
	}
	Current.Members.StableSort([&Places](const FEFLobbyMember& A, const FEFLobbyMember& B)
	{
		const int32* PlaceA = Places.Find(A.UserId);
		const int32* PlaceB = Places.Find(B.UserId);
		return (PlaceA ? *PlaceA : MAX_int32) < (PlaceB ? *PlaceB : MAX_int32);
	});

	if (Current.bClosesWithOwner && Current.OwnerId != EFLobbyData::Find(CurrentReserved, EFLobbyData::OwnerKey))
	{
		// The store made somebody else the owner, because the one the lobby was meant to end with is gone.
		WithdrawFromLobby(EEFLobbyLeaveReason::Closed);
		return;
	}
	const FString Kicked = EFLobbyData::Find(CurrentReserved, EFLobbyData::KickedKey);
	if (!IsLobbyOwner() && EFLobbyData::IsKicked(Kicked, Provider->GetLocalUser().UserId))
	{
		WithdrawFromLobby(EEFLobbyLeaveReason::Kicked);
		return;
	}
	if (IsLobbyOwner() && GetReserved(EFLobbyData::OwnerKey) != Current.OwnerId)
	{
		TakeOverLobby(*Provider);
	}
	BroadcastChanges(Previous, PreviousServer != EFLobbyData::Find(CurrentReserved, EFLobbyData::ServerKey));
}

void UEFLobbySubsystem::RefreshAfterWrite(const FEFResult& Result)
{
	// Cancelled means that the store shuts down with the game. Then there is nothing left to read, and no lobby that ended.
	if (!Result.IsCancelled())
	{
		RefreshLobby();
	}
}

void UEFLobbySubsystem::HoldBackNameless(const FEFLobbyInfo& Previous)
{
	const double Now = FPlatformTime::Seconds();
	TMap<FString, double> StillNameless;
	Current.Members.RemoveAll([&](const FEFLobbyMember& Member)
	{
		if (!Member.DisplayName.IsEmpty() || Member.bIsLocalUser || Member.bIsOwner || Previous.FindMember(Member.UserId))
		{
			return false;
		}
		const double* Since = NamelessSince.Find(Member.UserId);
		StillNameless.Add(Member.UserId, Since ? *Since : Now);
		return Now - (Since ? *Since : Now) < EFLobbyPrivate::NameWaitSeconds;
	});
	NamelessSince = MoveTemp(StillNameless);
	Current.MemberCount = Current.Members.Num();
}

void UEFLobbySubsystem::BroadcastChanges(const FEFLobbyInfo& Previous, bool bNewServer)
{
	// A legacy delegate or a bus listener can synchronously leave. Check the serial
	// at each handoff so a stale delta cannot arrive after the corresponding Left.
	const FEFLobbyInfo Lobby = Current;
	const FString Kicked = EFLobbyData::Find(CurrentReserved, EFLobbyData::KickedKey);
	const TMap<FString, EEFLobbyLeaveReason> Reasons = MoveTemp(LeaveReasons);
	LeaveReasons.Reset();
	const int32 Serial = LobbySerial;

	for (const FEFLobbyMember& Member : Previous.Members)
	{
		if (!Lobby.FindMember(Member.UserId))
		{
			const EEFLobbyLeaveReason* Reported = Reasons.Find(Member.UserId);
			const EEFLobbyLeaveReason Reason = EFLobbyData::IsKicked(Kicked, Member.UserId) ? EEFLobbyLeaveReason::Kicked : (Reported ? *Reported : EEFLobbyLeaveReason::Left);
			OnMemberLeft.Broadcast(Member, Reason);
			if (!bReady || LobbySerial != Serial) return;
			EFLobbyPrivate::SendOnBus(*this, EFPlatformMessages::LobbyMemberLeft, FEFLobbyMemberMessage{ Lobby.Id, Member, Reason });
			if (LobbySerial != Serial)
			{
				return;
			}
		}
	}
	for (const FEFLobbyMember& Member : Lobby.Members)
	{
		if (!Previous.FindMember(Member.UserId))
		{
			OnMemberJoined.Broadcast(Member);
			if (!bReady || LobbySerial != Serial) return;
			EFLobbyPrivate::SendOnBus(*this, EFPlatformMessages::LobbyMemberJoined, FEFLobbyMemberMessage{ Lobby.Id, Member });
			if (LobbySerial != Serial)
			{
				return;
			}
		}
	}
	if (const FEFLobbyMember* Owner = Lobby.OwnerId != Previous.OwnerId ? Lobby.FindMember(Lobby.OwnerId) : nullptr)
	{
		OnOwnerChanged.Broadcast(*Owner);
		if (!bReady || LobbySerial != Serial) return;
		EFLobbyPrivate::SendOnBus(*this, EFPlatformMessages::LobbyOwnerChanged, FEFLobbyMemberMessage{ Lobby.Id, *Owner });
		if (LobbySerial != Serial)
		{
			return;
		}
	}
	for (const FEFLobbyMember& Member : Lobby.Members)
	{
		const FEFLobbyMember* Before = Previous.FindMember(Member.UserId);
		if (Before && (!EFLobbyData::IsSameText(Before->DisplayName, Member.DisplayName) || !EFLobbyData::AreSameAttributes(Before->Attributes, Member.Attributes)))
		{
			OnMemberUpdated.Broadcast(Member);
			if (!bReady || LobbySerial != Serial) return;
			EFLobbyPrivate::SendOnBus(*this, EFPlatformMessages::LobbyMemberUpdated, FEFLobbyMemberMessage{ Lobby.Id, Member });
			if (LobbySerial != Serial)
			{
				return;
			}
		}
	}
	if (!EFLobbyData::IsSameLobbyState(Previous, Lobby))
	{
		OnLobbyUpdated.Broadcast(Lobby);
		if (!bReady || LobbySerial != Serial) return;
		EFLobbyPrivate::SendOnBus(*this, EFPlatformMessages::LobbyUpdated, FEFLobbyUpdatedMessage{ Lobby.Id });
		if (LobbySerial != Serial)
		{
			return;
		}
	}
	if (bNewServer)
	{
		AnnounceIfServer();
	}
}

void UEFLobbySubsystem::TakeOverLobby(UEFPlatformProviderSubsystem& Provider)
{
	const FEFPlatformUser User = Provider.GetLocalUser();
	FEFLobbyUpdate Update;
	Update.Attributes.Add(EFLobbyData::OwnerKey, User.UserId);
	Update.Attributes.Add(EFLobbyData::OwnerNameKey, EFLobbyData::MakeNameValue(User));
	EFLobbyData::FServer Server = EFLobbyData::ParseServer(GetReserved(EFLobbyData::ServerKey));
	if (!Server.HostId.IsEmpty() && Server.HostId != User.UserId)
	{
		// The match ran in the previous owner's game.
		Server.Address.Reset();
		Server.HostId.Reset();
		Update.Attributes.Add(EFLobbyData::ServerKey, Server.ToString());
	}
	WriteLobby(Provider, Update, [](const FEFResult& Result)
	{
		if (!Result.IsSuccess() && !Result.IsCancelled())
		{
			UE_LOG(LogExtendedFoundation, Log, TEXT("Lobby: could not put the new owner's name on the lobby yet: %s"), *Result.ToString());
		}
	});
}

void UEFLobbySubsystem::AnnounceIfServer()
{
	if (!Current.bHasServer)
	{
		return;
	}
	const FString Address = GetServerAddress();
	const FEFLobbyId LobbyId = Current.Id;
	const int32 Serial = LobbySerial;
	OnServerAnnounced.Broadcast(Address);
	if (!bReady || LobbySerial != Serial) return;
	EFLobbyPrivate::SendOnBus(*this, EFPlatformMessages::LobbyServerAnnounced, FEFLobbyServerMessage{ LobbyId, Address });
}

void UEFLobbySubsystem::CheckMemberWaits()
{
	const double Now = FPlatformTime::Seconds();
	TArray<TPair<FOnResult, FEFResult>> Answers;
	for (int32 Index = 0; Index < MemberWaits.Num();)
	{
		const FMemberWait& Wait = MemberWaits[Index];
		const bool bHappened = Wait.bPromotion ? Current.OwnerId == Wait.UserId : !Current.FindMember(Wait.UserId);
		if (bHappened || Now >= Wait.Deadline)
		{
			Answers.Emplace(Wait.OnDone, bHappened ? FEFResult::Success(Current.Id.Provider) : Wait.Otherwise);
			MemberWaits.RemoveAt(Index);
		}
		else
		{
			++Index;
		}
	}
	for (const TPair<FOnResult, FEFResult>& Answer : Answers)
	{
		Answer.Key(Answer.Value);
	}
}

bool UEFLobbySubsystem::Tick(float DeltaTime)
{
	RunSteps();
	RunNextSearch();
	if (Current.IsValid() && (bRefreshWanted || FPlatformTime::Seconds() - LastRefreshTime >= EFLobbyPrivate::RefreshIntervalSeconds))
	{
		RefreshLobby();
	}
	CheckMemberWaits();
	if (bAutoJoinInvite && !IsEntering())
	{
		// The store may still be signing the user in when the game was started from the invite.
		FEFResult Problem;
		if (FindProviderOf(AcceptedInvite.LobbyId, Problem))
		{
			JoinAcceptedInvite();
		}
	}

	const bool bIdle = !Current.IsValid() && !bStepRunning && Steps.Num() == 0 && Searches.Num() == 0 && !bAutoJoinInvite;
	if (bIdle || !bReady)
	{
		TickerHandle.Reset();
		return false;
	}
	return true;
}

void UEFLobbySubsystem::EnsureTicker()
{
	if (bReady && !TickerHandle.IsValid())
	{
		TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UEFLobbySubsystem::Tick), 0.f);
	}
}

// Reports from the provider

void UEFLobbySubsystem::HandleLobbyChanged(const FEFLobbyId& LobbyId)
{
	if (Current.IsValid() && Current.Id == LobbyId)
	{
		bRefreshWanted = true;
	}
}

void UEFLobbySubsystem::HandleLobbyMemberLeft(const FEFLobbyId& LobbyId, const FString& UserId, EEFLobbyLeaveReason Reason)
{
	if (Current.IsValid() && Current.Id == LobbyId)
	{
		LeaveReasons.Add(UserId, Reason);
		bRefreshWanted = true;
	}
}

void UEFLobbySubsystem::HandleLobbyEnded(const FEFLobbyId& LobbyId, EEFLobbyLeaveReason Reason)
{
	if (Current.IsValid() && Current.Id == LobbyId)
	{
		// On the next tick, because the provider may be in the middle of something.
		ReportedEnd = Reason;
		bRefreshWanted = true;
	}
}

void UEFLobbySubsystem::HandleInviteReceived(const FEFLobbyInvite& Invite)
{
	if (bReady && Invite.IsValid() && Invite.LobbyId != Current.Id)
	{
		OnInviteReceived.Broadcast(Invite);
		if (bReady) EFLobbyPrivate::SendOnBus(*this, EFPlatformMessages::LobbyInviteReceived, FEFLobbyInviteMessage{ Invite });
	}
}

void UEFLobbySubsystem::HandleInviteAccepted(const FEFLobbyInvite& Invite)
{
	if (!bReady || !Invite.IsValid() || Invite.LobbyId == Current.Id)
	{
		return;
	}
	AcceptedInvite = Invite;
	bAutoJoinInvite = UEFPlatformSettings::Get()->bJoinAcceptedInvites;
	EnsureTicker();
	OnInviteAccepted.Broadcast(Invite);
	if (bReady) EFLobbyPrivate::SendOnBus(*this, EFPlatformMessages::LobbyInviteAccepted, FEFLobbyInviteMessage{ Invite });
}

void UEFLobbySubsystem::HandleProviderShutdown(UEFPlatformProviderSubsystem& Provider)
{
	// Providers only go away with the game instance, so only the callers that wait hear about it.
	for (FSearchRequest& Request : Searches)
	{
		if (Request.Provider.Get() == &Provider)
		{
			Request.Provider.Reset();
		}
	}
	if (LiveEntry.PreviousProvider.Get() == &Provider)
	{
		LiveEntry.PreviousProvider.Reset();
	}
	if (CurrentProvider.Get() == &Provider)
	{
		for (const FMemberWait& Wait : ResetLobby())
		{
			Wait.OnDone(FEFResult::Cancelled(EFLobbyPrivate::Source));
		}
	}
}

// Changing the lobby

UEFPlatformProviderSubsystem* UEFLobbySubsystem::RequireLobby(const TCHAR* Operation, bool bOwnerOnly, const FOnResult& OnDone)
{
	UEFPlatformProviderSubsystem* Provider = CurrentProvider.Get();
	if (!Current.IsValid() || !Provider)
	{
		EFLobbyPrivate::AnswerLater(OnDone, EFLobbyPrivate::NotInLobby());
		return nullptr;
	}
	if (bOwnerOnly && !IsLobbyOwner())
	{
		EFLobbyPrivate::AnswerLater(OnDone, EFLobbyPrivate::Fail(EFPlatformResultCodes::NotLobbyOwner, FString::Printf(TEXT("%s is for the lobby's owner"), Operation)));
		return nullptr;
	}
	return Provider;
}

FString UEFLobbySubsystem::GetReserved(const TCHAR* Key) const
{
	const FReservedWrite* Write = ReservedWrites.Find(Key);
	return Write ? Write->Value : EFLobbyData::Find(CurrentReserved, Key);
}

void UEFLobbySubsystem::WriteLobby(UEFPlatformProviderSubsystem& Provider, const FEFLobbyUpdate& Update, FOnResult OnDone)
{
	const int64 WriteId = ++LastWriteId;
	for (const TPair<FString, FString>& Pair : Update.Attributes)
	{
		if (EFLobby::IsReservedKey(Pair.Key))
		{
			ReservedWrites.Add(Pair.Key, FReservedWrite{ Pair.Value, WriteId });
		}
	}

	TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
	const int32 Serial = LobbySerial;
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	Provider.UpdateLobby(Current.Id.Id, Update, EFLobbyPrivate::Deferred<const FEFResult&>([WeakThis, Serial, WriteId, OnDone](const FEFResult& Result)
	{
		UEFLobbySubsystem* This = WeakThis.Get();
		if (This && This->LobbySerial == Serial)
		{
			for (auto It = This->ReservedWrites.CreateIterator(); It; ++It)
			{
				if (It.Value().WriteId == WriteId)
				{
					It.RemoveCurrent();
				}
			}
			This->RefreshAfterWrite(Result);
		}
		if (OnDone)
		{
			OnDone(Result);
		}
	}, bReturned));
	*bReturned = true;
}

void UEFLobbySubsystem::SetLobbyAttributes(const TMap<FString, FString>& Attributes, FOnResult OnDone)
{
	UEFPlatformProviderSubsystem* Provider = RequireLobby(TEXT("SetLobbyAttributes"), /*bOwnerOnly*/ true, OnDone);
	if (!Provider)
	{
		return;
	}
	FEFLobbyUpdate Update;
	const FString Problem = EFLobbyData::CollectChanges(Attributes, Current.Attributes, Update.Attributes);
	if (!Problem.IsEmpty())
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Invalid(Problem));
	}
	else if (Update.IsEmpty())
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), FEFResult::Success(EFLobbyPrivate::Source));
	}
	else
	{
		WriteLobby(*Provider, Update, MoveTemp(OnDone));
	}
}

void UEFLobbySubsystem::WriteAccess(UEFPlatformProviderSubsystem& Provider, EEFLobbyVisibility Visibility, bool bJoinable, FOnResult OnDone)
{
	FEFLobbyUpdate Update;
	Update.Visibility = Current.JoinCode.IsEmpty() ? Visibility : EEFLobbyVisibility::Public;
	Update.bJoinable = bJoinable;
	Update.Attributes.Add(EFLobbyData::VisibilityKey, EFLobby::VisibilityToString(Visibility));
	Update.Attributes.Add(EFLobbyData::LockedKey, bJoinable ? FString() : FString(EFLobbyData::Yes));
	WriteLobby(Provider, Update, MoveTemp(OnDone));
}

void UEFLobbySubsystem::SetVisibility(EEFLobbyVisibility Visibility, FOnResult OnDone)
{
	if (UEFPlatformProviderSubsystem* Provider = RequireLobby(TEXT("SetVisibility"), /*bOwnerOnly*/ true, OnDone))
	{
		WriteAccess(*Provider, Visibility, GetReserved(EFLobbyData::LockedKey).IsEmpty(), MoveTemp(OnDone));
	}
}

void UEFLobbySubsystem::SetJoinable(bool bJoinable, FOnResult OnDone)
{
	if (UEFPlatformProviderSubsystem* Provider = RequireLobby(TEXT("SetJoinable"), /*bOwnerOnly*/ true, OnDone))
	{
		WriteAccess(*Provider, EFLobbyData::ParseVisibility(GetReserved(EFLobbyData::VisibilityKey), Current.Visibility), bJoinable, MoveTemp(OnDone));
	}
}

void UEFLobbySubsystem::SetMaxMembers(int32 MaxMembers, FOnResult OnDone)
{
	UEFPlatformProviderSubsystem* Provider = RequireLobby(TEXT("SetMaxMembers"), /*bOwnerOnly*/ true, OnDone);
	if (!Provider)
	{
		return;
	}
	const int32 Lowest = FMath::Max(Current.MemberCount, 1);
	if (MaxMembers < Lowest || MaxMembers > Provider->GetMaxLobbyMembers())
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Invalid(FString::Printf(TEXT("the lobby can hold %d to %d players now, not %d"),
			Lowest, Provider->GetMaxLobbyMembers(), MaxMembers)));
		return;
	}
	FEFLobbyUpdate Update;
	Update.MaxMembers = MaxMembers;
	WriteLobby(*Provider, Update, MoveTemp(OnDone));
}

void UEFLobbySubsystem::WaitForMember(const FString& UserId, bool bPromotion, const FEFResult& Otherwise, FOnResult OnDone)
{
	FMemberWait& Wait = MemberWaits.AddDefaulted_GetRef();
	Wait.UserId = UserId;
	Wait.bPromotion = bPromotion;
	Wait.Deadline = FPlatformTime::Seconds() + EFLobbyPrivate::MemberWaitSeconds;
	Wait.Otherwise = Otherwise;
	Wait.OnDone = OnDone ? MoveTemp(OnDone) : FOnResult([](const FEFResult&) {});
	bRefreshWanted = true;
}

void UEFLobbySubsystem::KickMember(const FString& UserId, FOnResult OnDone)
{
	UEFPlatformProviderSubsystem* Provider = RequireLobby(TEXT("KickMember"), /*bOwnerOnly*/ true, OnDone);
	if (!Provider)
	{
		return;
	}
	if (UserId == Current.OwnerId)
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Invalid(TEXT("the owner cannot kick themself")));
		return;
	}
	if (!Current.FindMember(UserId))
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Fail(EFPlatformResultCodes::NotFound, FString::Printf(TEXT("%s is not in the lobby"), *UserId)));
		return;
	}

	// The list first: it keeps the player out, and on a store that cannot remove anyone it makes their game leave.
	FEFLobbyUpdate Update;
	Update.Attributes.Add(EFLobbyData::KickedKey, EFLobbyData::AddKicked(GetReserved(EFLobbyData::KickedKey), UserId));

	TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
	const int32 Serial = LobbySerial;
	WriteLobby(*Provider, Update, [WeakThis, Serial, UserId, OnDone](const FEFResult& Written)
	{
		UEFLobbySubsystem* This = WeakThis.Get();
		UEFPlatformProviderSubsystem* Asked = This && This->LobbySerial == Serial ? This->CurrentProvider.Get() : nullptr;
		if (!Written.IsSuccess() || !Asked)
		{
			if (OnDone)
			{
				OnDone(Written.IsSuccess() ? EFLobbyPrivate::NotInLobby() : Written);
			}
			return;
		}
		Asked->KickLobbyMember(This->Current.Id.Id, UserId, [WeakThis, Serial, UserId, OnDone](const FEFResult& Kicked)
		{
			UEFLobbySubsystem* Lobbies = WeakThis.Get();
			if (Lobbies && Lobbies->LobbySerial == Serial)
			{
				// Also after a failure: the member's game may still leave because of the list.
				Lobbies->WaitForMember(UserId, /*bPromotion*/ false,
					Kicked.IsSuccess() ? FEFResult::TimedOut(EFLobbyPrivate::Source, EFLobbyPrivate::MemberWaitSeconds) : Kicked, OnDone);
			}
			else if (OnDone)
			{
				OnDone(EFLobbyPrivate::NotInLobby());
			}
		});
	});
}

void UEFLobbySubsystem::PromoteMember(const FString& UserId, FOnResult OnDone)
{
	UEFPlatformProviderSubsystem* Provider = RequireLobby(TEXT("PromoteMember"), /*bOwnerOnly*/ true, OnDone);
	if (!Provider)
	{
		return;
	}
	if (Current.bClosesWithOwner)
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Invalid(TEXT("the lobby was created to end with its owner, so it cannot get another one")));
		return;
	}
	if (UserId == Current.OwnerId)
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), FEFResult::Success(EFLobbyPrivate::Source));
		return;
	}
	if (!Current.FindMember(UserId))
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Fail(EFPlatformResultCodes::NotFound, FString::Printf(TEXT("%s is not in the lobby"), *UserId)));
		return;
	}

	TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
	const int32 Serial = LobbySerial;
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	Provider->PromoteLobbyMember(Current.Id.Id, UserId, EFLobbyPrivate::Deferred<const FEFResult&>([WeakThis, Serial, UserId, OnDone](const FEFResult& Result)
	{
		UEFLobbySubsystem* This = WeakThis.Get();
		if (Result.IsSuccess() && This && This->LobbySerial == Serial)
		{
			This->WaitForMember(UserId, /*bPromotion*/ true, FEFResult::TimedOut(EFLobbyPrivate::Source, EFLobbyPrivate::MemberWaitSeconds), OnDone);
		}
		else if (OnDone)
		{
			OnDone(Result.IsSuccess() ? EFLobbyPrivate::NotInLobby() : Result);
		}
	}, bReturned));
	*bReturned = true;
}

void UEFLobbySubsystem::AnnounceServer(const FString& Address, FOnResult OnDone)
{
	UEFPlatformProviderSubsystem* Provider = RequireLobby(TEXT("AnnounceServer"), /*bOwnerOnly*/ true, OnDone);
	if (!Provider)
	{
		return;
	}

	EFLobbyData::FServer Server;
	Server.Number = EFLobbyData::ParseServer(GetReserved(EFLobbyData::ServerKey)).Number + 1;
	Server.Address = Address.TrimStartAndEnd();
	if (Server.Address.IsEmpty())
	{
		const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
		if (!World || World->GetNetMode() != NM_ListenServer)
		{
			EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Missing(TEXT("this game as a server (open the map with ?listen first, or pass a server's address)")));
			return;
		}
		Server.Address = Provider->GetListenServerAddress();
		Server.HostId = Current.OwnerId;
		if (Server.Address.IsEmpty())
		{
			EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Missing(FString::Printf(
				TEXT("a way for members to reach this game through %s (set GameNetDriver to its net driver, or pass an address)"), *Current.Id.Provider.ToString())));
			return;
		}
	}

	const FString Value = Server.ToString();
	if (!EFLobbyData::IsServerAddress(Server.Address) || FTCHARToUTF8(*Value).Length() > EFLobby::MaxAttributeValueBytes)
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Invalid(FString::Printf(TEXT("'%s' is no server address"), *Server.Address)));
		return;
	}
	FEFLobbyUpdate Update;
	Update.Attributes.Add(EFLobbyData::ServerKey, Value);
	WriteLobby(*Provider, Update, MoveTemp(OnDone));
}

void UEFLobbySubsystem::ClearServer(FOnResult OnDone)
{
	UEFPlatformProviderSubsystem* Provider = RequireLobby(TEXT("ClearServer"), /*bOwnerOnly*/ true, OnDone);
	if (!Provider)
	{
		return;
	}
	EFLobbyData::FServer Server = EFLobbyData::ParseServer(GetReserved(EFLobbyData::ServerKey));
	if (Server.Address.IsEmpty())
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), FEFResult::Success(EFLobbyPrivate::Source));
		return;
	}
	Server.Address.Reset();
	Server.HostId.Reset();
	FEFLobbyUpdate Update;
	Update.Attributes.Add(EFLobbyData::ServerKey, Server.ToString());
	WriteLobby(*Provider, Update, MoveTemp(OnDone));
}

FString UEFLobbySubsystem::GetServerAddress() const
{
	if (!Current.bHasServer)
	{
		return FString();
	}
	const EFLobbyData::FServer Server = EFLobbyData::ParseServer(EFLobbyData::Find(CurrentReserved, EFLobbyData::ServerKey));
	const UEFPlatformProviderSubsystem* Provider = CurrentProvider.Get();
	return Server.HostId.IsEmpty() || !Provider ? Server.Address : Provider->ResolveListenServerAddress(Server.HostId, Server.Address);
}

FEFResult UEFLobbySubsystem::TravelToServer(const FString& Options)
{
	if (!Current.IsValid())
	{
		return EFLobbyPrivate::NotInLobby();
	}
	if (!Current.bHasServer)
	{
		return EFLobbyPrivate::Fail(EFPlatformResultCodes::NotFound, TEXT("the lobby's owner has announced no server"), /*bRetryable*/ true);
	}
	const EFLobbyData::FServer Server = EFLobbyData::ParseServer(EFLobbyData::Find(CurrentReserved, EFLobbyData::ServerKey));
	if (IsLobbyOwner() && !Server.HostId.IsEmpty())
	{
		return FEFResult::Success(EFLobbyPrivate::Source);
	}

	APlayerController* Player = GetGameInstance() ? GetGameInstance()->GetFirstLocalPlayerController() : nullptr;
	if (!Player)
	{
		return EFLobbyPrivate::Missing(TEXT("a local player to travel"));
	}
	const FString Address = GetServerAddress();
	UE_LOG(LogExtendedFoundation, Log, TEXT("Lobby: travelling to the server at %s."), *Address);
	Player->ClientTravel(Address + Options, TRAVEL_Absolute);
	return FEFResult::Success(EFLobbyPrivate::Source);
}

// Any member

void UEFLobbySubsystem::SetMemberAttributes(const TMap<FString, FString>& Attributes, FOnResult OnDone)
{
	UEFPlatformProviderSubsystem* Provider = RequireLobby(TEXT("SetMemberAttributes"), /*bOwnerOnly*/ false, OnDone);
	if (!Provider)
	{
		return;
	}
	const FEFLobbyMember* Local = Current.FindLocalMember();
	TMap<FString, FString> Changes;
	const FString Problem = EFLobbyData::CollectChanges(Attributes, Local ? Local->Attributes : TMap<FString, FString>(), Changes);
	if (!Problem.IsEmpty() || Changes.Num() == 0)
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), Problem.IsEmpty() ? FEFResult::Success(EFLobbyPrivate::Source) : EFLobbyPrivate::Invalid(Problem));
		return;
	}

	TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
	const int32 Serial = LobbySerial;
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	Provider->SetLobbyMemberAttributes(Current.Id.Id, Changes, EFLobbyPrivate::Deferred<const FEFResult&>([WeakThis, Serial, OnDone](const FEFResult& Result)
	{
		UEFLobbySubsystem* This = WeakThis.Get();
		if (This && This->LobbySerial == Serial)
		{
			This->RefreshAfterWrite(Result);
		}
		if (OnDone)
		{
			OnDone(Result);
		}
	}, bReturned));
	*bReturned = true;
}

void UEFLobbySubsystem::InviteUser(const FString& UserId, FOnResult OnDone)
{
	UEFPlatformProviderSubsystem* Provider = RequireLobby(TEXT("InviteUser"), /*bOwnerOnly*/ false, OnDone);
	if (!Provider)
	{
		return;
	}
	if (UserId.IsEmpty() || Current.FindMember(UserId))
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), EFLobbyPrivate::Invalid(UserId.IsEmpty() ? TEXT("the user id is empty") : TEXT("the user is in the lobby already")));
		return;
	}

	const FString Kicked = GetReserved(EFLobbyData::KickedKey);
	if (!IsLobbyOwner() || !EFLobbyData::IsKicked(Kicked, UserId))
	{
		const TSharedRef<bool> bReturned = MakeShared<bool>(false);
		Provider->InviteToLobby(Current.Id.Id, UserId, EFLobbyPrivate::Deferred<const FEFResult&>(MoveTemp(OnDone), bReturned));
		*bReturned = true;
		return;
	}

	// The owner wants the kicked player back, so their game must be able to enter first.
	FEFLobbyUpdate Update;
	Update.Attributes.Add(EFLobbyData::KickedKey, EFLobbyData::RemoveKicked(Kicked, UserId));
	TWeakObjectPtr<UEFLobbySubsystem> WeakThis(this);
	const int32 Serial = LobbySerial;
	WriteLobby(*Provider, Update, [WeakThis, Serial, UserId, OnDone](const FEFResult& Written)
	{
		UEFLobbySubsystem* This = WeakThis.Get();
		UEFPlatformProviderSubsystem* Asked = This && This->LobbySerial == Serial ? This->CurrentProvider.Get() : nullptr;
		if (Written.IsSuccess() && Asked)
		{
			Asked->InviteToLobby(This->Current.Id.Id, UserId, OnDone ? OnDone : FOnResult([](const FEFResult&) {}));
		}
		else if (OnDone)
		{
			OnDone(Written.IsSuccess() ? EFLobbyPrivate::NotInLobby() : Written);
		}
	});
}

void UEFLobbySubsystem::ShowInviteUI(FOnResult OnDone)
{
	if (UEFPlatformProviderSubsystem* Provider = RequireLobby(TEXT("ShowInviteUI"), /*bOwnerOnly*/ false, OnDone))
	{
		const TSharedRef<bool> bReturned = MakeShared<bool>(false);
		Provider->ShowLobbyInviteUI(Current.Id.Id, EFLobbyPrivate::Deferred<const FEFResult&>(MoveTemp(OnDone), bReturned));
		*bReturned = true;
	}
}

// The accepted invite

void UEFLobbySubsystem::JoinAcceptedInvite(FOnLobby OnDone)
{
	FEFResult Problem = EFLobbyPrivate::Fail(EFPlatformResultCodes::NotFound, TEXT("the user has accepted no invite"));
	if (!AcceptedInvite.IsValid() || !FindProviderOf(AcceptedInvite.LobbyId, Problem))
	{
		EFLobbyPrivate::AnswerLater(MoveTemp(OnDone), Problem);
		return;
	}
	const FEFLobbyId LobbyId = AcceptedInvite.LobbyId;
	if (!IsEntering())
	{
		ClearAcceptedInvite();
	}
	JoinLobby(LobbyId, MoveTemp(OnDone));
}

void UEFLobbySubsystem::ClearAcceptedInvite()
{
	AcceptedInvite = FEFLobbyInvite();
	bAutoJoinInvite = false;
}
