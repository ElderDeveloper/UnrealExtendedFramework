// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBPlatformProvider.h"

#include "Algo/Reverse.h"
#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "EFBAppSubsystem.h"
#include "EFBAuthSubsystem.h"
#include "EFBChecks.h"
#include "EFBDatabaseSubsystem.h"
#include "EFBFirestoreSubsystem.h"
#include "EFBFunctionsSubsystem.h"
#include "EFBInstallationsSubsystem.h"
#include "EFBLog.h"
#include "EFBSettings.h"
#include "EFBStorageSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Platform/EFPlatformSubsystem.h"

#ifndef WITH_EFB_FIRESTORE
#define WITH_EFB_FIRESTORE 1
#endif
#ifndef WITH_EFB_DATABASE
#define WITH_EFB_DATABASE 1
#endif
#ifndef WITH_EFB_STORAGE
#define WITH_EFB_STORAGE 1
#endif
#ifndef WITH_EFB_FUNCTIONS
#define WITH_EFB_FUNCTIONS 1
#endif
#ifndef WITH_EFB_INSTALLATIONS
#define WITH_EFB_INSTALLATIONS 1
#endif

namespace EFBPlatformPrivate
{
	static constexpr int32 MaxPreconditionAttempts = 5;
	static constexpr int32 MaxFriendsCount = 300;
	static constexpr int32 FriendsBatchSize = 30;
	static constexpr int32 MaxDisplayNameLength = 64;

	struct FStatWrite
	{
		EEFStatUpdateMode Mode = EEFStatUpdateMode::Increment;
		int64 Value = 0;
	};

	// Each mapped field gets one operation. A Set supersedes earlier operations, and an
	// increment-only sequence stays a Firestore transform so concurrent writers still add.
	static FEFBError FoldStatUpdates(const TArray<FEFStatUpdate>& Updates, bool bCallable, TMap<FString, FStatWrite>& Writes)
	{
		constexpr int64 MaxSafeJsInteger = 9007199254740991LL;
		const int64 Upper = bCallable ? MaxSafeJsInteger : MAX_int64;
		const int64 Lower = bCallable ? -MaxSafeJsInteger : MIN_int64;
		if (bCallable && Updates.Num() > 50)
		{
			return FEFBError::InvalidArgument(EEFBService::Functions, TEXT("updatePlayerStats accepts at most 50 updates."));
		}
		for (const FEFStatUpdate& Update : Updates)
		{
			const FString Key = Update.ProviderId.IsEmpty() ? Update.Id.ToString() : Update.ProviderId;
			const FEFBError KeyError = EFBChecks::ValidateFieldName(Key);
			if (!KeyError.IsOk()) return KeyError;

			const int64 Value = Update.Value;
			if (Value < Lower || Value > Upper)
			{
				return FEFBError::InvalidArgument(EEFBService::Functions, TEXT("Stat value exceeds the callable safe integer range."));
			}
			FStatWrite& Write = Writes.FindOrAdd(Key);
			if (Update.Mode == EEFStatUpdateMode::Set)
			{
				Write.Mode = EEFStatUpdateMode::Set;
				Write.Value = Value;
			}
			else if (Update.Mode == EEFStatUpdateMode::Increment)
			{
				if ((Value > 0 && Write.Value > Upper - Value) || (Value < 0 && Write.Value < Lower - Value))
				{
					return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Combined stat update exceeds the supported integer range."));
				}
				Write.Value += Value;
			}
			else
			{
				return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Unsupported stat update mode."));
			}
		}
		return FEFBError::Ok(EEFBService::Firestore);
	}

	static FString TrimSlashes(const FString& In)
	{
		FString Out = In;
		Out.TrimStartAndEndInline();
		while (Out.StartsWith(TEXT("/"))) Out.RightChopInline(1);
		while (Out.EndsWith(TEXT("/"))) Out.LeftChopInline(1);
		return Out;
	}

	static bool IsBetterScore(int64 Candidate, int64 Existing, EEFBLeaderboardSortOrder Order)
	{
		return Order == EEFBLeaderboardSortOrder::Descending ? (Candidate > Existing) : (Candidate < Existing);
	}

	// Both backends can use a string cursor for uid. Each entry stores its document ID
	// in that field, including when multiple entries share a server timestamp.
	static FEFBFirestoreQuery OrderedBoard(const FString& Path, EEFBOrderDirection ScoreOrder, EEFBOrderDirection TieOrder)
	{
		return FEFBFirestoreQuery::Collection(Path)
			.OrderBy(TEXT("score"), ScoreOrder)
			.OrderBy(TEXT("updatedAt"), TieOrder)
			.OrderBy(TEXT("uid"), TieOrder);
	}

	static FEFLeaderboardEntry DocToLeaderboardEntry(const FEFBDocument& Doc, const FString& LocalUid, int32 Rank = 0)
	{
		FEFLeaderboardEntry Entry;
		Entry.Rank = Rank;
		Entry.UserId = Doc.GetField(TEXT("uid")).AsString();
		if (Entry.UserId.IsEmpty())
		{
			Entry.UserId = Doc.Id;
		}
		Entry.DisplayName = Doc.GetField(TEXT("displayName")).AsString();
		Entry.Score = Doc.GetField(TEXT("score")).AsInt64(0);
		Entry.bIsLocalUser = !LocalUid.IsEmpty() && Entry.UserId.Equals(LocalUid, ESearchCase::CaseSensitive);
		return Entry;
	}

	static FEFBTimestamp ExtractUpdatedAt(const FEFBDocument& Doc)
	{
		const FEFBValue Field = Doc.GetField(TEXT("updatedAt"));
		if (Field.IsTimestamp())
		{
			return Field.AsTimestamp();
		}
		return Doc.UpdateTime;
	}
}

UEFBPlatformProvider* UEFBPlatformProvider::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine)
	{
		return nullptr;
	}
	if (const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull))
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			return GI->GetSubsystem<UEFBPlatformProvider>();
		}
	}
	return nullptr;
}

bool UEFBPlatformProvider::ShouldCreateSubsystem(UObject* Outer) const
{
	if (IsRunningDedicatedServer())
	{
		return false;
	}
	if (const UGameInstance* GI = Cast<UGameInstance>(Outer))
	{
		if (GI->IsDedicatedServerInstance())
		{
			return false;
		}
	}
	return Super::ShouldCreateSubsystem(Outer);
}

void UEFBPlatformProvider::Initialize(FSubsystemCollectionBase& Collection)
{
	// Foundation contract: Super::Initialize FIRST so provider registers with UEFPlatformSubsystem (§10.1).
	Super::Initialize(Collection);

	ServiceCore = MakeShared<FEFBServiceCore>(EEFBService::App);
	Collection.InitializeDependency<UEFBAppSubsystem>();
	Collection.InitializeDependency<UEFBAuthSubsystem>();

	if (UEFBAuthSubsystem* Auth = GetAuth())
	{
		LastSignedInUid = Auth->GetCurrentUid();
		AuthListenerHandle = Auth->AddAuthStateListener(this, [this](const FEFBUser& User, bool bSignedIn, EEFBAuthStateReason Reason)
		{
			HandleAuthStateChanged(User, bSignedIn, Reason);
		});
	}

	if (UEFBAppSubsystem* App = GetApp())
	{
		BeforeSignOutHandle = App->OnBeforeSignOut.AddUObject(this, &UEFBPlatformProvider::HandleBeforeSignOut);
		SignOutFinalizeHandle = App->OnSignOutFinalize.AddUObject(this, &UEFBPlatformProvider::HandleSignOutFinalize);
		BackgroundHandle = App->OnWillEnterBackground.AddUObject(this, &UEFBPlatformProvider::HandleWillEnterBackground);
		ResumeHandle = App->OnClockGapOrResume.AddUObject(this, &UEFBPlatformProvider::HandleResume);
	}
}

void UEFBPlatformProvider::Deinitialize()
{
	StopPresenceTracking(/*bWriteOffline=*/true);

	AuthListenerHandle.Remove();
	ConnectedListenerHandle.Remove();

	if (UEFBAppSubsystem* App = GetApp())
	{
		if (BeforeSignOutHandle.IsValid())
		{
			App->OnBeforeSignOut.Remove(BeforeSignOutHandle);
			BeforeSignOutHandle.Reset();
		}
		if (SignOutFinalizeHandle.IsValid())
		{
			App->OnSignOutFinalize.Remove(SignOutFinalizeHandle);
			SignOutFinalizeHandle.Reset();
		}
		if (BackgroundHandle.IsValid())
		{
			App->OnWillEnterBackground.Remove(BackgroundHandle);
			BackgroundHandle.Reset();
		}
		if (ResumeHandle.IsValid())
		{
			App->OnClockGapOrResume.Remove(ResumeHandle);
			ResumeHandle.Reset();
		}
	}

	if (TimeoutTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TimeoutTickerHandle);
		TimeoutTickerHandle.Reset();
	}

	CancelAllPendingCalls();
	if (ServiceCore.IsValid())
	{
		ServiceCore->Shutdown();
		ServiceCore.Reset();
	}

	// Foundation contract: Super::Deinitialize LAST (§10.1).
	Super::Deinitialize();
}

bool UEFBPlatformProvider::ValidateGameThread(TFunction<void(const FEFResult&)> OnError) const
{
	if (IsInGameThread())
	{
		return true;
	}
	ensureMsgf(false, TEXT("UEFBPlatformProvider methods must be called on the game thread."));
	if (OnError)
	{
		const FEFResult Err = FEFResult::Failure(TEXT("Firebase"), EFBResultCodes::InvalidArgument, TEXT("UEFBPlatformProvider must be called on the game thread."));
		AsyncTask(ENamedThreads::GameThread, [OnError = MoveTemp(OnError), Err]() mutable
		{
			if (OnError) OnError(Err);
		});
	}
	return false;
}

void UEFBPlatformProvider::DeferCallback(TFunction<void()> Fn) const
{
	if (!Fn) return;
	if (ServiceCore.IsValid())
	{
		ServiceCore->DeferToNextTick(MoveTemp(Fn));
	}
	else
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Fn = MoveTemp(Fn)](float) mutable
		{
			if (Fn) Fn();
			return false;
		}), 0.0f);
	}
}

bool UEFBPlatformProvider::IsSessionStillCurrent(int64 ExpectedSessionGen) const
{
	const UEFBAuthSubsystem* Auth = GetAuth();
	return Auth && Auth->GetSessionGeneration() == ExpectedSessionGen;
}

UEFBAppSubsystem* UEFBPlatformProvider::GetApp() const
{
	return GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFBAppSubsystem>() : nullptr;
}

UEFBAuthSubsystem* UEFBPlatformProvider::GetAuth() const
{
	return GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFBAuthSubsystem>() : nullptr;
}

UEFBFirestoreSubsystem* UEFBPlatformProvider::GetFirestore() const
{
	return GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFBFirestoreSubsystem>() : nullptr;
}

UEFBDatabaseSubsystem* UEFBPlatformProvider::GetDatabase() const
{
	return GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFBDatabaseSubsystem>() : nullptr;
}

UEFBStorageSubsystem* UEFBPlatformProvider::GetStorage() const
{
	return GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFBStorageSubsystem>() : nullptr;
}

UEFBFunctionsSubsystem* UEFBPlatformProvider::GetFunctions() const
{
	return GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFBFunctionsSubsystem>() : nullptr;
}

UEFBInstallationsSubsystem* UEFBPlatformProvider::GetInstallations() const
{
	return GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFBInstallationsSubsystem>() : nullptr;
}

bool UEFBPlatformProvider::IsServiceCompiledIn(EEFPlatformFeature Feature) const
{
	switch (Feature)
	{
	case EEFPlatformFeature::CloudStorage:
		return WITH_EFB_STORAGE != 0;
	case EEFPlatformFeature::Presence:
		return WITH_EFB_DATABASE != 0;
	case EEFPlatformFeature::Stats:
	case EEFPlatformFeature::Leaderboards:
	case EEFPlatformFeature::Achievements:
		return WITH_EFB_FIRESTORE != 0;
	default:
		return false;
	}
}

bool UEFBPlatformProvider::SupportsFeature(EEFPlatformFeature Feature) const
{
	const UEFBSettings* Settings = UEFBSettings::Get();
	if (!Settings || !Settings->bEnablePlatformProvider || !IsServiceCompiledIn(Feature))
	{
		return false;
	}

	switch (Feature)
	{
	case EEFPlatformFeature::CloudStorage: return Settings->bEnableCloudStorageFeature;
	case EEFPlatformFeature::Stats:        return Settings->bEnableStatsFeature;
	case EEFPlatformFeature::Leaderboards: return Settings->bEnableLeaderboardsFeature;
	case EEFPlatformFeature::Achievements: return Settings->bEnableAchievementsFeature;
	case EEFPlatformFeature::Presence:     return Settings->bEnablePresenceFeature;
	default: return false;
	}
}

bool UEFBPlatformProvider::IsFeatureAvailable(EEFPlatformFeature Feature) const
{
	if (!SupportsFeature(Feature))
	{
		return false;
	}

	const UEFBAppSubsystem* App = GetApp();
	const UEFBAuthSubsystem* Auth = GetAuth();
	if (!App || !App->IsReady() || !Auth || !Auth->IsSignedIn())
	{
		return false;
	}

	const FEFBAppOptions Options = App->GetActiveOptions();
	switch (Feature)
	{
	case EEFPlatformFeature::CloudStorage:
		return !Options.StorageBucket.IsEmpty();
	case EEFPlatformFeature::Presence:
		return !Options.DatabaseUrl.IsEmpty();
	case EEFPlatformFeature::Stats:
	case EEFPlatformFeature::Leaderboards:
	case EEFPlatformFeature::Achievements:
		return !Options.ProjectId.IsEmpty();
	default:
		return false;
	}
}

FEFPlatformUser UEFBPlatformProvider::GetLocalUser() const
{
	FEFPlatformUser User;
	User.Provider = GetProviderName();
	if (const UEFBAuthSubsystem* Auth = GetAuth())
	{
		if (Auth->IsSignedIn())
		{
			const FEFBUser FbUser = Auth->GetCurrentUser();
			User.UserId = FbUser.Uid;
			User.DisplayName = FbUser.DisplayName;
			User.bSignedIn = true;
		}
	}
	return User;
}

bool UEFBPlatformProvider::ValidateCallReady(EEFPlatformFeature Feature, FString& OutUid, FEFResult& OutError) const
{
	if (!SupportsFeature(Feature))
	{
		OutError = NotSupported(EFPlatform::FeatureToString(Feature));
		return false;
	}

	const UEFBAppSubsystem* App = GetApp();
	if (!App || !App->IsReady())
	{
		OutError = FEFResult::NotAvailable(GetProviderName(), TEXT("Firebase app is not ready."));
		return false;
	}

	const UEFBAuthSubsystem* Auth = GetAuth();
	if (!Auth || !Auth->IsSignedIn() || Auth->GetCurrentUid().IsEmpty())
	{
		OutError = FEFResult::Failure(GetProviderName(), EFPlatformResultCodes::NotSignedIn, TEXT("No signed-in Firebase user."));
		return false;
	}

	const FEFBAppOptions Options = App->GetActiveOptions();
	if (Feature == EEFPlatformFeature::CloudStorage && Options.StorageBucket.IsEmpty())
	{
		OutError = FEFResult::NotAvailable(GetProviderName(), TEXT("Firebase StorageBucket is not configured."));
		return false;
	}
	if (Feature == EEFPlatformFeature::Presence && Options.DatabaseUrl.IsEmpty())
	{
		OutError = FEFResult::NotAvailable(GetProviderName(), TEXT("Firebase DatabaseUrl is not configured."));
		return false;
	}

	OutUid = Auth->GetCurrentUid();
	return true;
}

FEFResult UEFBPlatformProvider::AdaptError(const FEFBError& Error)
{
	if (Error.IsOk())
	{
		return FEFResult::Success(TEXT("Firebase"));
	}

	FString Code = Error.Result.Code;
	if (Error.HasCode(EFBResultCodes::NotFound))
	{
		Code = EFPlatformResultCodes::NotFound;
	}
	else if (Error.HasCode(EFBResultCodes::NotSignedIn) || Error.HasCode(EFBResultCodes::Unauthenticated))
	{
		Code = EFPlatformResultCodes::NotSignedIn;
	}
	else if (Error.HasCode(EFBResultCodes::NotAvailable))
	{
		Code = EFResultCodes::NotAvailable;
	}

	return FEFResult::Failure(TEXT("Firebase"), Code, Error.Result.Message, Error.IsRetryable());
}

FString UEFBPlatformProvider::JoinPath(const FString& Root, const FString& Tail)
{
	const FString CleanRoot = EFBPlatformPrivate::TrimSlashes(Root);
	const FString CleanTail = EFBPlatformPrivate::TrimSlashes(Tail);
	if (CleanRoot.IsEmpty())
	{
		return CleanTail;
	}
	if (CleanTail.IsEmpty())
	{
		return CleanRoot;
	}
	return CleanRoot + TEXT("/") + CleanTail;
}

FString UEFBPlatformProvider::NormalizeCloudFileName(const FString& FileName)
{
	FString Clean = FileName;
	Clean.ReplaceInline(TEXT("\\"), TEXT("/"));
	Clean = EFBPlatformPrivate::TrimSlashes(Clean);
	if (Clean.IsEmpty() || Clean.Contains(TEXT("..")) || Clean.Contains(TEXT("//")))
	{
		return FString();
	}
	return Clean;
}

FEFBLeaderboardBoardConfig UEFBPlatformProvider::ResolveBoardConfig(const FString& LeaderboardId)
{
	const UEFBSettings* Settings = UEFBSettings::Get();
	if (Settings)
	{
		if (const FEFBLeaderboardBoardConfig* Found = Settings->LeaderboardBoards.Find(LeaderboardId))
		{
			return *Found;
		}
		FEFBLeaderboardBoardConfig DefaultCfg;
		DefaultCfg.WritePath = Settings->LeaderboardWritePath;
		return DefaultCfg;
	}
	return FEFBLeaderboardBoardConfig();
}

int64 UEFBPlatformProvider::RegisterPendingCall(TFunction<void(const FEFResult&)> CancelOrTimeout)
{
	const int64 Id = ++NextCallId;
	const float TimeoutSec = UEFBSettings::Get() ? FMath::Max(1.f, UEFBSettings::Get()->PlatformCallTimeoutSeconds) : 30.f;
	const double NowMono = GetApp() ? GetApp()->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();

	FPendingCall Entry;
	Entry.Id = Id;
	Entry.DeadlineMonotonic = NowMono + static_cast<double>(TimeoutSec);
	Entry.CancelOrTimeout = MoveTemp(CancelOrTimeout);
	PendingCalls.Add(Id, MoveTemp(Entry));

	EnsureTimeoutTicker();
	return Id;
}

bool UEFBPlatformProvider::ConsumePendingCall(int64 CallId)
{
	return PendingCalls.Remove(CallId) > 0;
}

void UEFBPlatformProvider::CancelAllPendingCalls()
{
	TMap<int64, FPendingCall> ToCancel = MoveTemp(PendingCalls);
	PendingCalls.Empty();

	const FEFResult CancelledResult = FEFResult::Cancelled(TEXT("Firebase"));
	for (TPair<int64, FPendingCall>& Pair : ToCancel)
	{
		if (Pair.Value.CancelOrTimeout)
		{
			Pair.Value.CancelOrTimeout(CancelledResult);
		}
	}
}

void UEFBPlatformProvider::EnsureTimeoutTicker()
{
	if (TimeoutTickerHandle.IsValid())
	{
		return;
	}
	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
	TimeoutTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSelf](float DeltaTime)
	{
		if (UEFBPlatformProvider* Self = WeakSelf.Get())
		{
			return Self->TickTimeouts(DeltaTime);
		}
		return false;
	}), 0.25f);
}

bool UEFBPlatformProvider::TickTimeouts(float)
{
	if (PendingCalls.Num() == 0)
	{
		TimeoutTickerHandle.Reset();
		return false;
	}

	const double NowMono = GetApp() ? GetApp()->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();
	TArray<FPendingCall> TimedOut;

	for (auto It = PendingCalls.CreateIterator(); It; ++It)
	{
		if (NowMono >= It.Value().DeadlineMonotonic)
		{
			TimedOut.Add(MoveTemp(It.Value()));
			It.RemoveCurrent();
		}
	}

	const float TimeoutSec = UEFBSettings::Get() ? UEFBSettings::Get()->PlatformCallTimeoutSeconds : 30.f;
	const FEFResult TimeoutResult = FEFResult::TimedOut(TEXT("Firebase"), TimeoutSec);
	for (FPendingCall& Entry : TimedOut)
	{
		if (Entry.CancelOrTimeout)
		{
			Entry.CancelOrTimeout(TimeoutResult);
		}
	}

	if (PendingCalls.Num() == 0)
	{
		TimeoutTickerHandle.Reset();
		return false;
	}
	return true;
}

// ─── Cloud Storage (§10.1) ─────────────────────────────────────────────────────

void UEFBPlatformProvider::WriteCloudFile(const FString& FileName, const TArray<uint8>& Data, FOnResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFResult& E) { if (OnDone) OnDone(E); })) return;
	FString Uid;
	FEFResult ReadyErr;
	if (!ValidateCallReady(EEFPlatformFeature::CloudStorage, Uid, ReadyErr))
	{
		DeferCallback([OnDone = MoveTemp(OnDone), ReadyErr]() { if (OnDone) OnDone(ReadyErr); });
		return;
	}

	const FString CleanFile = NormalizeCloudFileName(FileName);
	if (CleanFile.IsEmpty())
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]()
		{
			if (OnDone) OnDone(FEFResult::Failure(TEXT("Firebase"), EFBResultCodes::InvalidArgument, TEXT("Invalid cloud file name.")));
		});
		return;
	}

	UEFBStorageSubsystem* Storage = GetStorage();
	if (!Storage)
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]() { if (OnDone) OnDone(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Storage subsystem unavailable."))); });
		return;
	}

	const FString Root = UEFBSettings::Get() ? UEFBSettings::Get()->CloudFilesRoot : TEXT("cloudFiles");
	const FString ObjectPath = JoinPath(JoinPath(Root, Uid), CleanFile);

	TSharedRef<FOnResult> CallbackBox = MakeShared<FOnResult>(MoveTemp(OnDone));
	TSharedRef<FEFBTransferHandle> TransferBox = MakeShared<FEFBTransferHandle>();
	const int64 CallId = RegisterPendingCall([CallbackBox, TransferBox](const FEFResult& CancelRes)
	{
		TransferBox->Cancel();
		if (*CallbackBox)
		{
			FOnResult Cb = MoveTemp(*CallbackBox);
			Cb(CancelRes);
		}
	});

	FEFBTransferOptions Opts;
	Opts.ContentType = TEXT("application/octet-stream");
	Opts.TimeoutSeconds = UEFBSettings::Get() ? UEFBSettings::Get()->PlatformCallTimeoutSeconds : 30.f;

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
	*TransferBox = Storage->PutBytes(ObjectPath, Data, [WeakSelf, CallId, CallbackBox](const FEFBError& Err, const FEFBStorageMetadata&)
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ConsumePendingCall(CallId))
		{
			return;
		}
		if (*CallbackBox)
		{
			FOnResult Cb = MoveTemp(*CallbackBox);
			Cb(AdaptError(Err));
		}
	}, Opts);
}

void UEFBPlatformProvider::ReadCloudFile(const FString& FileName, FOnCloudFile OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFResult& E) { if (OnDone) OnDone(E, TArray<uint8>()); })) return;
	FString Uid;
	FEFResult ReadyErr;
	if (!ValidateCallReady(EEFPlatformFeature::CloudStorage, Uid, ReadyErr))
	{
		DeferCallback([OnDone = MoveTemp(OnDone), ReadyErr]() { if (OnDone) OnDone(ReadyErr, TArray<uint8>()); });
		return;
	}

	const FString CleanFile = NormalizeCloudFileName(FileName);
	if (CleanFile.IsEmpty())
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]()
		{
			if (OnDone) OnDone(FEFResult::Failure(TEXT("Firebase"), EFBResultCodes::InvalidArgument, TEXT("Invalid cloud file name.")), TArray<uint8>());
		});
		return;
	}

	UEFBStorageSubsystem* Storage = GetStorage();
	if (!Storage)
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]() { if (OnDone) OnDone(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Storage subsystem unavailable.")), TArray<uint8>()); });
		return;
	}

	const FString Root = UEFBSettings::Get() ? UEFBSettings::Get()->CloudFilesRoot : TEXT("cloudFiles");
	const FString ObjectPath = JoinPath(JoinPath(Root, Uid), CleanFile);

	TSharedRef<FOnCloudFile> CallbackBox = MakeShared<FOnCloudFile>(MoveTemp(OnDone));
	TSharedRef<FEFBTransferHandle> TransferBox = MakeShared<FEFBTransferHandle>();
	const int64 CallId = RegisterPendingCall([CallbackBox, TransferBox](const FEFResult& CancelRes)
	{
		TransferBox->Cancel();
		if (*CallbackBox)
		{
			FOnCloudFile Cb = MoveTemp(*CallbackBox);
			Cb(CancelRes, TArray<uint8>());
		}
	});

	FEFBTransferOptions Opts;
	Opts.TimeoutSeconds = UEFBSettings::Get() ? UEFBSettings::Get()->PlatformCallTimeoutSeconds : 30.f;

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
	*TransferBox = Storage->GetBytes(ObjectPath, [WeakSelf, CallId, CallbackBox](const FEFBError& Err, const TArray<uint8>& Bytes)
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ConsumePendingCall(CallId))
		{
			return;
		}
		if (*CallbackBox)
		{
			FOnCloudFile Cb = MoveTemp(*CallbackBox);
			Cb(AdaptError(Err), Err.IsOk() ? Bytes : TArray<uint8>());
		}
	}, Opts);
}

void UEFBPlatformProvider::DeleteCloudFile(const FString& FileName, FOnResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFResult& E) { if (OnDone) OnDone(E); })) return;
	FString Uid;
	FEFResult ReadyErr;
	if (!ValidateCallReady(EEFPlatformFeature::CloudStorage, Uid, ReadyErr))
	{
		DeferCallback([OnDone = MoveTemp(OnDone), ReadyErr]() { if (OnDone) OnDone(ReadyErr); });
		return;
	}

	const FString CleanFile = NormalizeCloudFileName(FileName);
	if (CleanFile.IsEmpty())
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]()
		{
			if (OnDone) OnDone(FEFResult::Failure(TEXT("Firebase"), EFBResultCodes::InvalidArgument, TEXT("Invalid cloud file name.")));
		});
		return;
	}

	UEFBStorageSubsystem* Storage = GetStorage();
	if (!Storage)
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]() { if (OnDone) OnDone(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Storage subsystem unavailable."))); });
		return;
	}

	const FString Root = UEFBSettings::Get() ? UEFBSettings::Get()->CloudFilesRoot : TEXT("cloudFiles");
	const FString ObjectPath = JoinPath(JoinPath(Root, Uid), CleanFile);

	TSharedRef<FOnResult> CallbackBox = MakeShared<FOnResult>(MoveTemp(OnDone));
	const int64 CallId = RegisterPendingCall([CallbackBox](const FEFResult& CancelRes)
	{
		if (*CallbackBox)
		{
			FOnResult Cb = MoveTemp(*CallbackBox);
			Cb(CancelRes);
		}
	});

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
	Storage->DeleteObject(ObjectPath, [WeakSelf, CallId, CallbackBox](const FEFBError& Err)
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ConsumePendingCall(CallId))
		{
			return;
		}
		// Foundation contract: DeleteCloudFile succeeds when the file does not exist (§10.1).
		const FEFResult OutRes = (Err.IsOk() || Err.HasCode(EFBResultCodes::NotFound))
			? FEFResult::Success(TEXT("Firebase"))
			: AdaptError(Err);
		if (*CallbackBox)
		{
			FOnResult Cb = MoveTemp(*CallbackBox);
			Cb(OutRes);
		}
	});
}

void UEFBPlatformProvider::ListCloudFiles(FOnCloudFiles OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFResult& E) { if (OnDone) OnDone(E, TArray<FEFCloudFileInfo>()); })) return;
	FString Uid;
	FEFResult ReadyErr;
	if (!ValidateCallReady(EEFPlatformFeature::CloudStorage, Uid, ReadyErr))
	{
		DeferCallback([OnDone = MoveTemp(OnDone), ReadyErr]() { if (OnDone) OnDone(ReadyErr, TArray<FEFCloudFileInfo>()); });
		return;
	}

	UEFBStorageSubsystem* Storage = GetStorage();
	if (!Storage)
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]() { if (OnDone) OnDone(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Storage subsystem unavailable.")), TArray<FEFCloudFileInfo>()); });
		return;
	}

	const FString Root = UEFBSettings::Get() ? UEFBSettings::Get()->CloudFilesRoot : TEXT("cloudFiles");
	const FString Prefix = JoinPath(Root, Uid) + TEXT("/");

	TSharedRef<FOnCloudFiles> CallbackBox = MakeShared<FOnCloudFiles>(MoveTemp(OnDone));
	const int64 CallId = RegisterPendingCall([CallbackBox](const FEFResult& CancelRes)
	{
		if (*CallbackBox)
		{
			FOnCloudFiles Cb = MoveTemp(*CallbackBox);
			Cb(CancelRes, TArray<FEFCloudFileInfo>());
		}
	});

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
	Storage->ListAll(Prefix, [WeakSelf, CallId, Prefix, CallbackBox](const FEFBError& Err, const FEFBStorageListResult& ListRes)
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ConsumePendingCall(CallId))
		{
			return;
		}

		TArray<FEFCloudFileInfo> Files;
		if (Err.IsOk())
		{
			for (const FEFBStorageItem& Item : ListRes.Items)
			{
				FEFCloudFileInfo Info;
				FString RelativeName = !Item.FullPath.IsEmpty() ? Item.FullPath : Item.Name;
				if (RelativeName.StartsWith(Prefix))
				{
					RelativeName.RightChopInline(Prefix.Len());
				}
				if (RelativeName.IsEmpty())
				{
					continue;
				}
				Info.Name = RelativeName;
				Info.SizeBytes = Item.SizeBytes;
				Info.ModifiedUtc = Item.UpdatedAt.IsValid() ? Item.UpdatedAt.ToDateTime() : FDateTime();
				Files.Add(MoveTemp(Info));
			}
		}

		if (*CallbackBox)
		{
			FOnCloudFiles Cb = MoveTemp(*CallbackBox);
			Cb(AdaptError(Err), Files);
		}
	}, /*bIncludeMetadata=*/true, /*bRecursive=*/true);
}

// ─── Stats (§10.1) ─────────────────────────────────────────────────────────────

void UEFBPlatformProvider::UpdateStats(const TArray<FEFStatUpdate>& Updates, FOnResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFResult& E) { if (OnDone) OnDone(E); })) return;
	FString Uid;
	FEFResult ReadyErr;
	if (!ValidateCallReady(EEFPlatformFeature::Stats, Uid, ReadyErr))
	{
		DeferCallback([OnDone = MoveTemp(OnDone), ReadyErr]() { if (OnDone) OnDone(ReadyErr); });
		return;
	}

	if (Updates.IsEmpty())
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]() { if (OnDone) OnDone(FEFResult::Success(TEXT("Firebase"))); });
		return;
	}

	const UEFBSettings* Settings = UEFBSettings::Get();
	const EEFBLeaderboardWritePath WritePath = Settings ? Settings->StatsWritePath : EEFBLeaderboardWritePath::Direct;
	TMap<FString, EFBPlatformPrivate::FStatWrite> Writes;
	const FEFBError FoldError = EFBPlatformPrivate::FoldStatUpdates(Updates, WritePath == EEFBLeaderboardWritePath::Callable, Writes);
	if (!FoldError.IsOk())
	{
		DeferCallback([OnDone = MoveTemp(OnDone), FoldError]() { if (OnDone) OnDone(AdaptError(FoldError)); });
		return;
	}

	bool bAllIdempotent = true;
	for (const auto& Pair : Writes)
	{
		if (Pair.Value.Mode == EEFStatUpdateMode::Increment)
		{
			bAllIdempotent = false;
			break;
		}
	}
	if (!bAllIdempotent && OnDone)
	{
		// A fresh UpdateStats call would get a new operation ID. This also covers
		// platform timeouts that can arrive before the native or REST backend answers.
		OnDone = [Done = MoveTemp(OnDone)](FEFResult Result)
		{
			Result.bRetryable = false;
			Done(Result);
		};
	}
	TSharedRef<FOnResult> CallbackBox = MakeShared<FOnResult>(MoveTemp(OnDone));
	const int64 CallId = RegisterPendingCall([CallbackBox](const FEFResult& CancelRes)
	{
		if (*CallbackBox)
		{
			FOnResult Cb = MoveTemp(*CallbackBox);
			Cb(CancelRes);
		}
	});

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);

	if (WritePath == EEFBLeaderboardWritePath::Callable)
	{
		UEFBFunctionsSubsystem* Functions = GetFunctions();
		if (!Functions)
		{
			ConsumePendingCall(CallId);
			DeferCallback([CallbackBox]() { if (*CallbackBox) (*CallbackBox)(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Functions subsystem unavailable."))); });
			return;
		}

		TArray<FEFBValue> UpdateArr;
		for (const auto& Pair : Writes)
		{
			const EFBPlatformPrivate::FStatWrite& Upd = Pair.Value;
			TMap<FString, FEFBValue> Entry;
			Entry.Add(TEXT("statId"), FEFBValue::MakeString(Pair.Key));
			Entry.Add(TEXT("value"), FEFBValue::MakeInt64(Upd.Value));
			Entry.Add(TEXT("mode"), FEFBValue::MakeString(Upd.Mode == EEFStatUpdateMode::Increment ? TEXT("increment") : TEXT("set")));
			UpdateArr.Add(FEFBValue::MakeMap(MoveTemp(Entry)));
		}

		TMap<FString, FEFBValue> Payload;
		Payload.Add(TEXT("updates"), FEFBValue::MakeArray(MoveTemp(UpdateArr)));
		// Mint once per logical batch. Any transport replay carries the same payload.
		Payload.Add(TEXT("operationId"), FEFBValue::MakeString(FGuid::NewGuid().ToString(EGuidFormats::Digits)));

		FEFBCallOptions Opts;
		Opts.TimeoutSeconds = Settings ? Settings->PlatformCallTimeoutSeconds : 30.f;
		Opts.bIdempotent = bAllIdempotent;
		Opts.bLimitedUseAppCheckToken = Settings && Settings->bEnableAppCheck;

		Functions->CallFunction(TEXT("updatePlayerStats"), FEFBValue::MakeMap(MoveTemp(Payload)), Opts,
			[WeakSelf, CallId, CallbackBox](const FEFBError& Err, const FEFBCallResult&)
			{
				UEFBPlatformProvider* Self = WeakSelf.Get();
				if (!Self || !Self->ConsumePendingCall(CallId))
				{
					return;
				}
				if (*CallbackBox)
				{
					FOnResult Cb = MoveTemp(*CallbackBox);
					Cb(AdaptError(Err));
				}
			});
		return;
	}

	UEFBFirestoreSubsystem* Firestore = GetFirestore();
	if (!Firestore)
	{
		ConsumePendingCall(CallId);
		DeferCallback([CallbackBox]() { if (*CallbackBox) (*CallbackBox)(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Firestore subsystem unavailable."))); });
		return;
	}

	const FString Collection = Settings ? Settings->StatsCollection : TEXT("stats");
	const FString DocPath = JoinPath(Collection, Uid);

	TMap<FString, FEFBValue> SetFields;
	TArray<FEFBFieldTransform> Transforms;
	FEFBWriteOptions WriteOpts;
	WriteOpts.bMerge = true;
	WriteOpts.TimeoutSeconds = Settings ? Settings->PlatformCallTimeoutSeconds : 30.f;

	// Merge all supplied fields, including native increment sentinels. A merge mask
	// containing only the Set fields would silently omit increments on the native SDK.
	const UEFBAppSubsystem* App = GetApp();
	const bool bNative = App && App->GetActiveBackend() == EEFBActiveBackend::Native;
	for (const auto& Pair : Writes)
	{
		if (Pair.Value.Mode == EEFStatUpdateMode::Increment)
		{
			// Native Set takes literal map keys. REST field paths must quote IDs containing dots.
			const FString Path = bNative ? Pair.Key : EFBChecks::EscapeFieldSegment(Pair.Key);
			Transforms.Add(FEFBFieldTransform::Increment(Path, Pair.Value.Value));
		}
		else
		{
			SetFields.Add(Pair.Key, FEFBValue::MakeInt64(Pair.Value.Value));
		}
	}

	FEFBWriteBatch Batch;
	Batch.Set(DocPath, SetFields, WriteOpts, Transforms);

	Firestore->CommitBatch(Batch, [WeakSelf, CallId, CallbackBox](const FEFBError& Err)
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ConsumePendingCall(CallId))
		{
			return;
		}
		if (*CallbackBox)
		{
			FOnResult Cb = MoveTemp(*CallbackBox);
			Cb(AdaptError(Err));
		}
	});
}

void UEFBPlatformProvider::QueryStats(const TArray<FString>& StatIds, FOnStats OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFResult& E) { if (OnDone) OnDone(E, TArray<FEFStatValue>()); })) return;
	FString Uid;
	FEFResult ReadyErr;
	if (!ValidateCallReady(EEFPlatformFeature::Stats, Uid, ReadyErr))
	{
		DeferCallback([OnDone = MoveTemp(OnDone), ReadyErr]() { if (OnDone) OnDone(ReadyErr, TArray<FEFStatValue>()); });
		return;
	}

	for (const FString& StatId : StatIds)
	{
		const FEFBError KeyErr = EFBChecks::ValidateFieldName(StatId);
		if (!KeyErr.IsOk())
		{
			DeferCallback([OnDone = MoveTemp(OnDone), KeyErr]() { if (OnDone) OnDone(AdaptError(KeyErr), TArray<FEFStatValue>()); });
			return;
		}
	}

	UEFBFirestoreSubsystem* Firestore = GetFirestore();
	if (!Firestore)
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]() { if (OnDone) OnDone(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Firestore subsystem unavailable.")), TArray<FEFStatValue>()); });
		return;
	}

	const FString Collection = UEFBSettings::Get() ? UEFBSettings::Get()->StatsCollection : TEXT("stats");
	const FString DocPath = JoinPath(Collection, Uid);

	TSharedRef<FOnStats> CallbackBox = MakeShared<FOnStats>(MoveTemp(OnDone));
	const int64 CallId = RegisterPendingCall([CallbackBox](const FEFResult& CancelRes)
	{
		if (*CallbackBox)
		{
			FOnStats Cb = MoveTemp(*CallbackBox);
			Cb(CancelRes, TArray<FEFStatValue>());
		}
	});

	FEFBGetOptions GetOpts;
	GetOpts.TimeoutSeconds = UEFBSettings::Get() ? UEFBSettings::Get()->PlatformCallTimeoutSeconds : 30.f;

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
	Firestore->GetDocument(DocPath, [WeakSelf, CallId, StatIds, CallbackBox](const FEFBError& Err, const FEFBDocument& Doc)
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ConsumePendingCall(CallId))
		{
			return;
		}

		// Stats never written read as 0 (§10.1).
		const bool bMissing = Err.HasCode(EFBResultCodes::NotFound) || (Err.IsOk() && !Doc.bExists);
		if (!Err.IsOk() && !bMissing)
		{
			if (*CallbackBox)
			{
				FOnStats Cb = MoveTemp(*CallbackBox);
				Cb(AdaptError(Err), TArray<FEFStatValue>());
			}
			return;
		}

		TArray<FEFStatValue> OutStats;
		OutStats.Reserve(StatIds.Num());
		for (const FString& StatId : StatIds)
		{
			FEFStatValue Val;
			Val.ProviderId = StatId;
			if (!bMissing && Doc.HasField(StatId))
			{
				Val.Value = Doc.GetField(StatId).AsInt64(0);
			}
			else
			{
				Val.Value = 0;
			}
			OutStats.Add(MoveTemp(Val));
		}

		if (*CallbackBox)
		{
			FOnStats Cb = MoveTemp(*CallbackBox);
			Cb(FEFResult::Success(TEXT("Firebase")), OutStats);
		}
	}, GetOpts);
}

// ─── Leaderboards (§10.1) ──────────────────────────────────────────────────────

void UEFBPlatformProvider::SubmitScore(const FString& LeaderboardId, int64 Score, FOnResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFResult& E) { if (OnDone) OnDone(E); })) return;
	FString Uid;
	FEFResult ReadyErr;
	if (!ValidateCallReady(EEFPlatformFeature::Leaderboards, Uid, ReadyErr))
	{
		DeferCallback([OnDone = MoveTemp(OnDone), ReadyErr]() { if (OnDone) OnDone(ReadyErr); });
		return;
	}

	const FEFBError BoardErr = EFBChecks::ValidateDocumentId(LeaderboardId);
	if (!BoardErr.IsOk())
	{
		DeferCallback([OnDone = MoveTemp(OnDone), BoardErr]()
		{
			if (OnDone) OnDone(AdaptError(BoardErr));
		});
		return;
	}

	const UEFBSettings* Settings = UEFBSettings::Get();
	const FEFBLeaderboardBoardConfig Board = ResolveBoardConfig(LeaderboardId);
	const UEFBAuthSubsystem* Auth = GetAuth();
	const int64 ExpectedSessionGen = Auth ? Auth->GetSessionGeneration() : 0;
	const FString DisplayName = Auth ? Auth->GetCurrentUser().DisplayName.Left(EFBPlatformPrivate::MaxDisplayNameLength) : FString();
	const float CallTimeout = Settings ? Settings->PlatformCallTimeoutSeconds : 30.f;

	TSharedRef<FOnResult> CallbackBox = MakeShared<FOnResult>(MoveTemp(OnDone));
	const int64 CallId = RegisterPendingCall([CallbackBox](const FEFResult& CancelRes)
	{
		if (*CallbackBox)
		{
			FOnResult Cb = MoveTemp(*CallbackBox);
			Cb(CancelRes);
		}
	});

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);

	if (Board.WritePath == EEFBLeaderboardWritePath::Callable)
	{
		UEFBFunctionsSubsystem* Functions = GetFunctions();
		if (!Functions)
		{
			ConsumePendingCall(CallId);
			DeferCallback([CallbackBox]() { if (*CallbackBox) (*CallbackBox)(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Functions subsystem unavailable."))); });
			return;
		}

		TMap<FString, FEFBValue> Payload;
		Payload.Add(TEXT("boardId"), FEFBValue::MakeString(LeaderboardId));
		Payload.Add(TEXT("score"), FEFBValue::MakeInt64(Score));
		Payload.Add(TEXT("displayName"), FEFBValue::MakeString(DisplayName));

		FEFBCallOptions Opts;
		Opts.TimeoutSeconds = CallTimeout;
		Opts.bLimitedUseAppCheckToken = Settings && Settings->bEnableAppCheck;
		Opts.bIdempotent = true;

		Functions->CallFunction(TEXT("submitLeaderboardScore"), FEFBValue::MakeMap(MoveTemp(Payload)), Opts,
			[WeakSelf, CallId, CallbackBox](const FEFBError& Err, const FEFBCallResult&)
			{
				UEFBPlatformProvider* Self = WeakSelf.Get();
				if (!Self || !Self->ConsumePendingCall(CallId))
				{
					return;
				}
				if (*CallbackBox)
				{
					FOnResult Cb = MoveTemp(*CallbackBox);
					Cb(AdaptError(Err));
				}
			});
		return;
	}

	UEFBFirestoreSubsystem* Firestore = GetFirestore();
	if (!Firestore)
	{
		ConsumePendingCall(CallId);
		DeferCallback([CallbackBox]() { if (*CallbackBox) (*CallbackBox)(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Firestore subsystem unavailable."))); });
		return;
	}

	const FString Collection = Settings ? Settings->LeaderboardsCollection : TEXT("leaderboards");
	const FString DocPath = JoinPath(JoinPath(JoinPath(Collection, LeaderboardId), TEXT("entries")), Uid);

	if (Board.UpdateRule == EEFBLeaderboardUpdateRule::Latest)
	{
		TMap<FString, FEFBValue> Fields;
		Fields.Add(TEXT("score"), FEFBValue::MakeInt64(Score));
		Fields.Add(TEXT("displayName"), FEFBValue::MakeString(DisplayName));
		Fields.Add(TEXT("uid"), FEFBValue::MakeString(Uid));

		TArray<FEFBFieldTransform> Transforms;
		Transforms.Add(FEFBFieldTransform::ServerTimestamp(TEXT("updatedAt")));

		FEFBWriteOptions WriteOpts;
		WriteOpts.TimeoutSeconds = CallTimeout;
		FEFBWriteBatch Batch;
		Batch.Set(DocPath, Fields, WriteOpts, Transforms);
		Firestore->CommitBatch(Batch, [WeakSelf, CallId, CallbackBox](const FEFBError& Err)
		{
			UEFBPlatformProvider* Self = WeakSelf.Get();
			if (!Self || !Self->ConsumePendingCall(CallId))
			{
				return;
			}
			if (*CallbackBox)
			{
				FOnResult Cb = MoveTemp(*CallbackBox);
				Cb(AdaptError(Err));
			}
		});
		return;
	}

	// KeepBest: Native back end uses a Firestore transaction; REST uses read + updateTime/exists=false precondition loop (§10.1).
	if (GetApp() && GetApp()->GetActiveBackend() == EEFBActiveBackend::Native)
	{
		const EEFBLeaderboardSortOrder Order = Board.SortOrder;
		FEFBWriteOptions TxOpts;
		TxOpts.TimeoutSeconds = CallTimeout;
		Firestore->RunTransaction({ DocPath },
			[DocPath, Uid, DisplayName, Score, Order](const TMap<FString, FEFBDocument>& Reads, FEFBWriteBatch& OutWrites) -> FEFBError
			{
				if (const FEFBDocument* Existing = Reads.Find(DocPath))
				{
					if (Existing->bExists && Existing->HasField(TEXT("score")))
					{
						const int64 PrevScore = Existing->GetField(TEXT("score")).AsInt64(0);
						if (!EFBPlatformPrivate::IsBetterScore(Score, PrevScore, Order))
						{
							return FEFBError::Ok(EEFBService::Firestore); // No write needed!
						}
					}
				}
				TMap<FString, FEFBValue> Fields;
				Fields.Add(TEXT("score"), FEFBValue::MakeInt64(Score));
				Fields.Add(TEXT("displayName"), FEFBValue::MakeString(DisplayName));
				Fields.Add(TEXT("uid"), FEFBValue::MakeString(Uid));
				OutWrites.Set(DocPath, Fields, FEFBWriteOptions(), { FEFBFieldTransform::ServerTimestamp(TEXT("updatedAt")) });
				return FEFBError::Ok(EEFBService::Firestore);
			},
			[WeakSelf, CallId, CallbackBox](const FEFBError& Err)
			{
				UEFBPlatformProvider* Self = WeakSelf.Get();
				if (!Self || !Self->ConsumePendingCall(CallId))
				{
					return;
				}
				if (*CallbackBox)
				{
					FOnResult Cb = MoveTemp(*CallbackBox);
					Cb(AdaptError(Err));
				}
			}, FString(), TxOpts);
		return;
	}

	RunKeepBestSubmitAttempt(CallId, ExpectedSessionGen, DocPath, Uid, DisplayName, Score, Board, 1, [CallbackBox](const FEFResult& Res)
	{
		if (*CallbackBox)
		{
			FOnResult Cb = MoveTemp(*CallbackBox);
			Cb(Res);
		}
	});
}

void UEFBPlatformProvider::RunKeepBestSubmitAttempt(
	int64 CallId,
	int64 ExpectedSessionGen,
	const FString& DocPath,
	const FString& Uid,
	const FString& DisplayName,
	int64 Score,
	const FEFBLeaderboardBoardConfig& Board,
	int32 Attempt,
	FOnResult OnDone)
{
	UEFBFirestoreSubsystem* Firestore = GetFirestore();
	if (!Firestore || !PendingCalls.Contains(CallId))
	{
		return;
	}

	const float CallTimeout = UEFBSettings::Get() ? UEFBSettings::Get()->PlatformCallTimeoutSeconds : 30.f;
	FEFBGetOptions GetOpts;
	GetOpts.TimeoutSeconds = CallTimeout;

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
	TSharedRef<FOnResult> DoneBox = MakeShared<FOnResult>(MoveTemp(OnDone));

	Firestore->GetDocument(DocPath, [WeakSelf, CallId, ExpectedSessionGen, CallTimeout, DocPath, Uid, DisplayName, Score, Board, Attempt, DoneBox](const FEFBError& GetErr, const FEFBDocument& Doc)
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->PendingCalls.Contains(CallId))
		{
			return;
		}
		if (!Self->IsSessionStillCurrent(ExpectedSessionGen))
		{
			if (Self->ConsumePendingCall(CallId) && *DoneBox)
			{
				(*DoneBox)(FEFResult::Cancelled(TEXT("Firebase")));
			}
			return;
		}

		const bool bMissing = GetErr.HasCode(EFBResultCodes::NotFound) || (GetErr.IsOk() && !Doc.bExists);
		if (!GetErr.IsOk() && !bMissing)
		{
			if (Self->ConsumePendingCall(CallId) && *DoneBox)
			{
				(*DoneBox)(AdaptError(GetErr));
			}
			return;
		}

		if (!bMissing && Doc.HasField(TEXT("score")))
		{
			const int64 PrevScore = Doc.GetField(TEXT("score")).AsInt64(0);
			if (!EFBPlatformPrivate::IsBetterScore(Score, PrevScore, Board.SortOrder))
			{
				// Score is not better: costs 1 read and 0 writes (§10.1).
				if (Self->ConsumePendingCall(CallId) && *DoneBox)
				{
					(*DoneBox)(FEFResult::Success(TEXT("Firebase")));
				}
				return;
			}
		}

		FEFBWriteOptions Opts;
		Opts.TimeoutSeconds = CallTimeout;
		if (bMissing)
		{
			Opts.bHasPreconditionExists = true;
			Opts.bPreconditionExists = false;
		}
		else if (Doc.UpdateTime.IsValid())
		{
			Opts.bHasPreconditionUpdateTime = true;
			Opts.PreconditionUpdateTime = Doc.UpdateTime;
		}

		TMap<FString, FEFBValue> Fields;
		Fields.Add(TEXT("score"), FEFBValue::MakeInt64(Score));
		Fields.Add(TEXT("displayName"), FEFBValue::MakeString(DisplayName));
		Fields.Add(TEXT("uid"), FEFBValue::MakeString(Uid));

		FEFBWriteBatch Batch;
		Batch.Set(DocPath, Fields, Opts, { FEFBFieldTransform::ServerTimestamp(TEXT("updatedAt")) });

		UEFBFirestoreSubsystem* Fs = Self->GetFirestore();
		if (!Fs)
		{
			if (Self->ConsumePendingCall(CallId) && *DoneBox)
			{
				(*DoneBox)(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Firestore subsystem unavailable.")));
			}
			return;
		}

		Fs->CommitBatch(Batch, [WeakSelf, CallId, ExpectedSessionGen, DocPath, Uid, DisplayName, Score, Board, Attempt, DoneBox](const FEFBError& WriteErr)
		{
			UEFBPlatformProvider* InnerSelf = WeakSelf.Get();
			if (!InnerSelf || !InnerSelf->PendingCalls.Contains(CallId))
			{
				return;
			}
			if (!InnerSelf->IsSessionStillCurrent(ExpectedSessionGen))
			{
				if (InnerSelf->ConsumePendingCall(CallId) && *DoneBox)
				{
					(*DoneBox)(FEFResult::Cancelled(TEXT("Firebase")));
				}
				return;
			}

			const bool bPreconditionConflict = WriteErr.HasCode(EFBResultCodes::FailedPrecondition) || WriteErr.HasCode(EFBResultCodes::AlreadyExists);
			if (!WriteErr.IsOk() && bPreconditionConflict && Attempt < EFBPlatformPrivate::MaxPreconditionAttempts)
			{
				InnerSelf->RunKeepBestSubmitAttempt(CallId, ExpectedSessionGen, DocPath, Uid, DisplayName, Score, Board, Attempt + 1, MoveTemp(*DoneBox));
				return;
			}

			if (InnerSelf->ConsumePendingCall(CallId) && *DoneBox)
			{
				(*DoneBox)(AdaptError(WriteErr));
			}
		});
	}, GetOpts);
}

TArray<FEFLeaderboardEntry> UEFBPlatformProvider::BuildAroundUserWindow(
	const TArray<FEFLeaderboardEntry>& EntriesAboveBestFirst,
	const FEFLeaderboardEntry& UserEntry,
	int32 UserRank,
	const TArray<FEFLeaderboardEntry>& EntriesBelowBestFirst,
	int32 Count)
{
	const int32 ClampedCount = FMath::Max(1, Count);
	const int32 SafeUserRank = FMath::Max(1, UserRank);
	const int32 DesiredAbove = (ClampedCount - 1) / 2;
	const int32 DesiredBelow = ClampedCount - 1 - DesiredAbove;

	// Never take more entries above the user than (SafeUserRank - 1) so computed ranks never collide.
	const int32 MaxAllowedAbove = FMath::Min(EntriesAboveBestFirst.Num(), SafeUserRank - 1);
	const int32 AvailBelow = EntriesBelowBestFirst.Num();

	int32 TakeAbove = FMath::Min(MaxAllowedAbove, DesiredAbove);
	int32 TakeBelow = FMath::Min(AvailBelow, DesiredBelow);

	if (TakeAbove < DesiredAbove)
	{
		TakeBelow = FMath::Min(AvailBelow, TakeBelow + (DesiredAbove - TakeAbove));
	}
	if (TakeBelow < DesiredBelow)
	{
		TakeAbove = FMath::Min(MaxAllowedAbove, TakeAbove + (DesiredBelow - TakeBelow));
	}

	TArray<FEFLeaderboardEntry> Out;
	Out.Reserve(TakeAbove + 1 + TakeBelow);

	const int32 AboveStartIdx = EntriesAboveBestFirst.Num() - TakeAbove;
	int32 RankCursor = SafeUserRank - TakeAbove;
	for (int32 i = AboveStartIdx; i < EntriesAboveBestFirst.Num(); ++i)
	{
		FEFLeaderboardEntry E = EntriesAboveBestFirst[i];
		E.Rank = RankCursor++;
		Out.Add(MoveTemp(E));
	}

	FEFLeaderboardEntry Center = UserEntry;
	Center.Rank = SafeUserRank;
	Out.Add(MoveTemp(Center));
	RankCursor = SafeUserRank + 1;

	for (int32 i = 0; i < TakeBelow; ++i)
	{
		FEFLeaderboardEntry E = EntriesBelowBestFirst[i];
		E.Rank = RankCursor++;
		Out.Add(MoveTemp(E));
	}

	return Out;
}

void UEFBPlatformProvider::QueryLeaderboard(const FString& LeaderboardId, EEFLeaderboardRange Range, int32 Count, FOnLeaderboard OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFResult& E) { if (OnDone) OnDone(E, TArray<FEFLeaderboardEntry>()); })) return;
	FString Uid;
	FEFResult ReadyErr;
	if (!ValidateCallReady(EEFPlatformFeature::Leaderboards, Uid, ReadyErr))
	{
		DeferCallback([OnDone = MoveTemp(OnDone), ReadyErr]() { if (OnDone) OnDone(ReadyErr, TArray<FEFLeaderboardEntry>()); });
		return;
	}

	const FEFBError BoardErr = EFBChecks::ValidateDocumentId(LeaderboardId);
	if (!BoardErr.IsOk())
	{
		DeferCallback([OnDone = MoveTemp(OnDone), BoardErr]()
		{
			if (OnDone) OnDone(AdaptError(BoardErr), TArray<FEFLeaderboardEntry>());
		});
		return;
	}

	UEFBFirestoreSubsystem* Firestore = GetFirestore();
	if (!Firestore)
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]() { if (OnDone) OnDone(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Firestore subsystem unavailable.")), TArray<FEFLeaderboardEntry>()); });
		return;
	}

	const int32 ClampedCount = FMath::Max(1, Count);
	const UEFBSettings* Settings = UEFBSettings::Get();
	const float CallTimeout = Settings ? Settings->PlatformCallTimeoutSeconds : 30.f;
	const int64 ExpectedSessionGen = GetAuth() ? GetAuth()->GetSessionGeneration() : 0;
	const FEFBLeaderboardBoardConfig Board = ResolveBoardConfig(LeaderboardId);
	const FString Collection = Settings ? Settings->LeaderboardsCollection : TEXT("leaderboards");
	const FString EntriesPath = JoinPath(JoinPath(Collection, LeaderboardId), TEXT("entries"));
	const EEFBOrderDirection PrimaryDir = (Board.SortOrder == EEFBLeaderboardSortOrder::Descending)
		? EEFBOrderDirection::Descending
		: EEFBOrderDirection::Ascending;
	const EEFBOrderDirection ReverseDir = (Board.SortOrder == EEFBLeaderboardSortOrder::Descending)
		? EEFBOrderDirection::Ascending
		: EEFBOrderDirection::Descending;

	FEFBQueryOptions QueryOpts;
	QueryOpts.TimeoutSeconds = CallTimeout;
	FEFBGetOptions GetOpts;
	GetOpts.TimeoutSeconds = CallTimeout;

	TSharedRef<FOnLeaderboard> CallbackBox = MakeShared<FOnLeaderboard>(MoveTemp(OnDone));
	const int64 CallId = RegisterPendingCall([CallbackBox](const FEFResult& CancelRes)
	{
		if (*CallbackBox)
		{
			FOnLeaderboard Cb = MoveTemp(*CallbackBox);
			Cb(CancelRes, TArray<FEFLeaderboardEntry>());
		}
	});

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);

	// ── Top ──
	if (Range == EEFLeaderboardRange::Top)
	{
		const FEFBFirestoreQuery Query = EFBPlatformPrivate::OrderedBoard(
			EntriesPath, PrimaryDir, EEFBOrderDirection::Ascending).Limit(ClampedCount);

		Firestore->RunQuery(Query, [WeakSelf, CallId, Uid, CallbackBox](const FEFBError& Err, const FEFBQueryResult& Res)
		{
			UEFBPlatformProvider* Self = WeakSelf.Get();
			if (!Self || !Self->ConsumePendingCall(CallId))
			{
				return;
			}
			TArray<FEFLeaderboardEntry> Entries;
			if (Err.IsOk())
			{
				Entries.Reserve(Res.Documents.Num());
				for (int32 i = 0; i < Res.Documents.Num(); ++i)
				{
					Entries.Add(EFBPlatformPrivate::DocToLeaderboardEntry(Res.Documents[i], Uid, i + 1));
				}
			}
			if (*CallbackBox)
			{
				FOnLeaderboard Cb = MoveTemp(*CallbackBox);
				Cb(AdaptError(Err), Entries);
			}
		}, QueryOpts);
		return;
	}

	// ── Friends ──
	if (Range == EEFLeaderboardRange::Friends)
	{
		if (!FriendsProvider)
		{
			ConsumePendingCall(CallId);
			DeferCallback([CallbackBox]()
			{
				if (*CallbackBox)
				{
					FOnLeaderboard Cb = MoveTemp(*CallbackBox);
					Cb(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("No friends provider registered on UEFBPlatformProvider.")), TArray<FEFLeaderboardEntry>());
				}
			});
			return;
		}

		TArray<FString> RawFriends = FriendsProvider();
		TArray<FString> UniqueUids;
		UniqueUids.Add(Uid);
		for (const FString& FriendUid : RawFriends)
		{
			if (!FriendUid.IsEmpty() && !UniqueUids.ContainsByPredicate([&FriendUid](const FString& Existing)
			{
				return Existing.Equals(FriendUid, ESearchCase::CaseSensitive);
			}))
			{
				UniqueUids.Add(FriendUid);
				if (UniqueUids.Num() >= EFBPlatformPrivate::MaxFriendsCount + 1)
				{
					break;
				}
			}
		}

		struct FFriendsState
		{
			int32 RemainingBatches = 0;
			bool bFailed = false;
			TArray<FEFBDocument> Docs;
		};

		const int32 NumBatches = (UniqueUids.Num() + EFBPlatformPrivate::FriendsBatchSize - 1) / EFBPlatformPrivate::FriendsBatchSize;
		TSharedRef<FFriendsState> State = MakeShared<FFriendsState>();
		State->RemainingBatches = NumBatches;

		for (int32 BatchIdx = 0; BatchIdx < NumBatches; ++BatchIdx)
		{
			TArray<FEFBValue> Chunk;
			const int32 Start = BatchIdx * EFBPlatformPrivate::FriendsBatchSize;
			const int32 End = FMath::Min(Start + EFBPlatformPrivate::FriendsBatchSize, UniqueUids.Num());
			for (int32 i = Start; i < End; ++i)
			{
				Chunk.Add(FEFBValue::MakeString(UniqueUids[i]));
			}

			const FEFBFirestoreQuery Query = FEFBFirestoreQuery::Collection(EntriesPath)
				.WhereField(TEXT("uid"), EEFBFilterOp::In, FEFBValue::MakeArray(MoveTemp(Chunk)));

			Firestore->RunQuery(Query, [WeakSelf, CallId, ExpectedSessionGen, Uid, ClampedCount, SortOrder = Board.SortOrder, State, CallbackBox](const FEFBError& Err, const FEFBQueryResult& Res)
			{
				UEFBPlatformProvider* Self = WeakSelf.Get();
				if (!Self || State->bFailed || !Self->PendingCalls.Contains(CallId))
				{
					return;
				}
				if (!Self->IsSessionStillCurrent(ExpectedSessionGen))
				{
					State->bFailed = true;
					if (Self->ConsumePendingCall(CallId) && *CallbackBox)
					{
						FOnLeaderboard Cb = MoveTemp(*CallbackBox);
						Cb(FEFResult::Cancelled(TEXT("Firebase")), TArray<FEFLeaderboardEntry>());
					}
					return;
				}

				if (!Err.IsOk())
				{
					// Partial multi-query read fails as a whole (§11.11).
					State->bFailed = true;
					if (Self->ConsumePendingCall(CallId) && *CallbackBox)
					{
						FOnLeaderboard Cb = MoveTemp(*CallbackBox);
						Cb(AdaptError(Err), TArray<FEFLeaderboardEntry>());
					}
					return;
				}

				State->Docs.Append(Res.Documents);
				State->RemainingBatches--;
				if (State->RemainingBatches == 0)
				{
					if (!Self->ConsumePendingCall(CallId))
					{
						return;
					}

					// Deduplicate by uid & sort by (score [SortOrder], updatedAt ASC, uid ASC).
					TArray<FEFBDocument> Sorted;
					for (const FEFBDocument& Doc : State->Docs)
					{
						if (!Sorted.ContainsByPredicate([&Doc](const FEFBDocument& Other)
						{
							return Doc.Id.Equals(Other.Id, ESearchCase::CaseSensitive);
						}))
						{
							Sorted.Add(Doc);
						}
					}
					Sorted.Sort([SortOrder](const FEFBDocument& A, const FEFBDocument& B)
					{
						const int64 ScoreA = A.GetField(TEXT("score")).AsInt64(0);
						const int64 ScoreB = B.GetField(TEXT("score")).AsInt64(0);
						if (ScoreA != ScoreB)
						{
							return EFBPlatformPrivate::IsBetterScore(ScoreA, ScoreB, SortOrder);
						}
						const FEFBTimestamp TimeA = EFBPlatformPrivate::ExtractUpdatedAt(A);
						const FEFBTimestamp TimeB = EFBPlatformPrivate::ExtractUpdatedAt(B);
						if (TimeA != TimeB)
						{
							return TimeA < TimeB;
						}
						// Firestore orders strings by UTF-8 bytes. UIDs are case sensitive.
						const FTCHARToUTF8 Left(*A.Id), Right(*B.Id);
						const int32 Prefix = FMemory::Memcmp(Left.Get(), Right.Get(), FMath::Min(Left.Length(), Right.Length()));
						return Prefix == 0 ? Left.Length() < Right.Length() : Prefix < 0;
					});

					TArray<FEFLeaderboardEntry> Entries;
					const int32 FinalNum = FMath::Min(Sorted.Num(), ClampedCount);
					Entries.Reserve(FinalNum);
					for (int32 i = 0; i < FinalNum; ++i)
					{
						Entries.Add(EFBPlatformPrivate::DocToLeaderboardEntry(Sorted[i], Uid, i + 1));
					}

					if (*CallbackBox)
					{
						FOnLeaderboard Cb = MoveTemp(*CallbackBox);
						Cb(FEFResult::Success(TEXT("Firebase")), Entries);
					}
				}
			}, QueryOpts);
		}
		return;
	}

	// ── AroundUser (§10.1) ──
	const FString UserDocPath = JoinPath(EntriesPath, Uid);
	Firestore->GetDocument(UserDocPath, [WeakSelf, CallId, ExpectedSessionGen, QueryOpts, Uid, EntriesPath, ClampedCount, PrimaryDir, ReverseDir, CallbackBox](const FEFBError& DocErr, const FEFBDocument& UserDoc)
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->PendingCalls.Contains(CallId))
		{
			return;
		}
		if (!Self->IsSessionStillCurrent(ExpectedSessionGen))
		{
			if (Self->ConsumePendingCall(CallId) && *CallbackBox)
			{
				FOnLeaderboard Cb = MoveTemp(*CallbackBox);
				Cb(FEFResult::Cancelled(TEXT("Firebase")), TArray<FEFLeaderboardEntry>());
			}
			return;
		}

		// No entry for user -> empty result (§10.1).
		if (DocErr.HasCode(EFBResultCodes::NotFound) || (DocErr.IsOk() && !UserDoc.bExists))
		{
			if (Self->ConsumePendingCall(CallId) && *CallbackBox)
			{
				FOnLeaderboard Cb = MoveTemp(*CallbackBox);
				Cb(FEFResult::Success(TEXT("Firebase")), TArray<FEFLeaderboardEntry>());
			}
			return;
		}
		if (!DocErr.IsOk())
		{
			if (Self->ConsumePendingCall(CallId) && *CallbackBox)
			{
				FOnLeaderboard Cb = MoveTemp(*CallbackBox);
				Cb(AdaptError(DocErr), TArray<FEFLeaderboardEntry>());
			}
			return;
		}

		UEFBFirestoreSubsystem* Fs = Self->GetFirestore();
		if (!Fs)
		{
			if (Self->ConsumePendingCall(CallId) && *CallbackBox)
			{
				FOnLeaderboard Cb = MoveTemp(*CallbackBox);
				Cb(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Firestore subsystem unavailable.")), TArray<FEFLeaderboardEntry>());
			}
			return;
		}

		const TArray<FEFBValue> Cursor = { UserDoc.GetField(TEXT("score")), UserDoc.GetField(TEXT("updatedAt")), UserDoc.GetField(TEXT("uid")) };
		if (!Cursor[0].IsInteger() || !Cursor[1].IsTimestamp() || !Cursor[2].IsString()
			|| !Cursor[2].AsString().Equals(Uid, ESearchCase::CaseSensitive))
		{
			if (Self->ConsumePendingCall(CallId) && *CallbackBox)
			{
				FOnLeaderboard Cb = MoveTemp(*CallbackBox);
				Cb(AdaptError(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::DataLoss,
					TEXT("Leaderboard entry requires an integer score, timestamp updatedAt and matching uid."))), TArray<FEFLeaderboardEntry>());
			}
			return;
		}
		const FEFLeaderboardEntry UserEntry = EFBPlatformPrivate::DocToLeaderboardEntry(UserDoc, Uid, 0);

		const FEFBFirestoreQuery Forward = EFBPlatformPrivate::OrderedBoard(EntriesPath, PrimaryDir, EEFBOrderDirection::Ascending);
		const FEFBFirestoreQuery CountQuery = Forward.EndBefore(Cursor);

		struct FAroundState
		{
			int32 Pending = 0;
			bool bFailed = false;
			int32 UserRank = 1;
			TArray<FEFLeaderboardEntry> AboveBestFirst;
			TArray<FEFLeaderboardEntry> BelowBestFirst;
		};

		TSharedRef<FAroundState> State = MakeShared<FAroundState>();
		const bool bNeedNeighbors = ClampedCount > 1;
		State->Pending = bNeedNeighbors ? 3 : 1;

		auto TryFinish = [WeakSelf, CallId, ExpectedSessionGen, ClampedCount, UserEntry, State, CallbackBox]()
		{
			UEFBPlatformProvider* InnerSelf = WeakSelf.Get();
			if (!InnerSelf || State->bFailed)
			{
				return;
			}
			if (!InnerSelf->IsSessionStillCurrent(ExpectedSessionGen))
			{
				State->bFailed = true;
				if (InnerSelf->ConsumePendingCall(CallId) && *CallbackBox)
				{
					FOnLeaderboard Cb = MoveTemp(*CallbackBox);
					Cb(FEFResult::Cancelled(TEXT("Firebase")), TArray<FEFLeaderboardEntry>());
				}
				return;
			}
			State->Pending--;
			if (State->Pending == 0 && InnerSelf->ConsumePendingCall(CallId))
			{
				TArray<FEFLeaderboardEntry> Window = BuildAroundUserWindow(
					State->AboveBestFirst, UserEntry, State->UserRank, State->BelowBestFirst, ClampedCount);
				if (*CallbackBox)
				{
					FOnLeaderboard Cb = MoveTemp(*CallbackBox);
					Cb(FEFResult::Success(TEXT("Firebase")), Window);
				}
			}
		};

		auto FailAll = [WeakSelf, CallId, State, CallbackBox](const FEFBError& Err)
		{
			UEFBPlatformProvider* InnerSelf = WeakSelf.Get();
			if (!InnerSelf || State->bFailed)
			{
				return;
			}
			State->bFailed = true;
			if (InnerSelf->ConsumePendingCall(CallId) && *CallbackBox)
			{
				FOnLeaderboard Cb = MoveTemp(*CallbackBox);
				Cb(AdaptError(Err), TArray<FEFLeaderboardEntry>());
			}
		};

		// 1. Count aggregation for exact rank
		Fs->RunAggregationQuery(CountQuery, { FEFBAggregationSpec::Count(TEXT("ahead")) },
			[State, TryFinish, FailAll](const FEFBError& AggErr, const FEFBAggregationResult& AggRes)
			{
				if (!AggErr.IsOk())
				{
					FailAll(AggErr);
					return;
				}
				const FEFBValue* CountVal = AggRes.Values.Find(TEXT("ahead"));
				if (!CountVal || !CountVal->IsInteger() || CountVal->AsInt64() < 0 || CountVal->AsInt64() >= MAX_int32)
				{
					FailAll(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::DataLoss, TEXT("Invalid leaderboard count.")));
					return;
				}
				State->UserRank = static_cast<int32>(CountVal->AsInt64()) + 1;
				TryFinish();
			});

		if (bNeedNeighbors)
		{
			const int32 WindowSpan = ClampedCount - 1;
			// Exclusive cursors let Firestore apply the limit after resolving the entire tie.
			const FEFBFirestoreQuery Reverse = EFBPlatformPrivate::OrderedBoard(EntriesPath, ReverseDir, EEFBOrderDirection::Descending);
			auto FetchNeighbors = [Fs, Uid, WindowSpan, State, TryFinish, FailAll, QueryOpts, Cursor](const FEFBFirestoreQuery& Order, bool bAbove)
			{
				Fs->RunQuery(Order.StartAfter(Cursor).Limit(WindowSpan),
					[Uid, State, TryFinish, FailAll, bAbove](const FEFBError& Err, const FEFBQueryResult& Res)
					{
						if (!Err.IsOk())
						{
							FailAll(Err);
							return;
						}
						TArray<FEFLeaderboardEntry>& Entries = bAbove ? State->AboveBestFirst : State->BelowBestFirst;
						Entries.Reserve(Res.Documents.Num());
						for (const FEFBDocument& Doc : Res.Documents)
						{
							FEFLeaderboardEntry Entry = EFBPlatformPrivate::DocToLeaderboardEntry(Doc, Uid);
							// The local score could change between the initial read and this query.
							if (!Entry.bIsLocalUser) Entries.Add(MoveTemp(Entry));
						}
						if (bAbove) Algo::Reverse(Entries);
						TryFinish();
					}, QueryOpts);
			};
			FetchNeighbors(Reverse, true);
			FetchNeighbors(Forward, false);
		}
	}, GetOpts);
}

// ─── Achievements (§10.1) ──────────────────────────────────────────────────────

void UEFBPlatformProvider::UnlockAchievement(const FString& AchievementId, FOnResult OnDone)
{
	SetAchievementProgress(AchievementId, 1.0f, MoveTemp(OnDone));
}

void UEFBPlatformProvider::SetAchievementProgress(const FString& AchievementId, float Progress, FOnResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFResult& E) { if (OnDone) OnDone(E); })) return;
	FString Uid;
	FEFResult ReadyErr;
	if (!ValidateCallReady(EEFPlatformFeature::Achievements, Uid, ReadyErr))
	{
		DeferCallback([OnDone = MoveTemp(OnDone), ReadyErr]() { if (OnDone) OnDone(ReadyErr); });
		return;
	}

	const FEFBError AchErr = EFBChecks::ValidateDocumentId(AchievementId);
	if (!AchErr.IsOk())
	{
		DeferCallback([OnDone = MoveTemp(OnDone), AchErr]()
		{
			if (OnDone) OnDone(AdaptError(AchErr));
		});
		return;
	}

	UEFBFirestoreSubsystem* Firestore = GetFirestore();
	if (!Firestore)
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]() { if (OnDone) OnDone(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Firestore subsystem unavailable."))); });
		return;
	}

	const float ClampedProgress = FMath::Clamp(Progress, 0.0f, 1.0f);
	const UEFBSettings* Settings = UEFBSettings::Get();
	const float CallTimeout = Settings ? Settings->PlatformCallTimeoutSeconds : 30.f;
	const int64 ExpectedSessionGen = GetAuth() ? GetAuth()->GetSessionGeneration() : 0;
	const FString Collection = Settings ? Settings->AchievementsCollection : TEXT("achievements");
	const FString DocPath = JoinPath(JoinPath(JoinPath(Collection, Uid), TEXT("items")), AchievementId);

	TSharedRef<FOnResult> CallbackBox = MakeShared<FOnResult>(MoveTemp(OnDone));
	const int64 CallId = RegisterPendingCall([CallbackBox](const FEFResult& CancelRes)
	{
		if (*CallbackBox)
		{
			FOnResult Cb = MoveTemp(*CallbackBox);
			Cb(CancelRes);
		}
	});

	// Native uses a Firestore transaction; REST uses read + updateTime/exists=false precondition loop (§10.1).
	if (GetApp() && GetApp()->GetActiveBackend() == EEFBActiveBackend::Native)
	{
		TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
		FEFBWriteOptions TxOpts;
		TxOpts.TimeoutSeconds = CallTimeout;
		Firestore->RunTransaction({ DocPath },
			[DocPath, ClampedProgress](const TMap<FString, FEFBDocument>& Reads, FEFBWriteBatch& OutWrites) -> FEFBError
			{
				const FEFBDocument* Existing = Reads.Find(DocPath);
				const bool bExists = Existing && Existing->bExists;
				const double PrevProgress = bExists ? Existing->GetField(TEXT("progress")).AsDouble(0.0) : 0.0;
				const bool bPrevUnlocked = bExists && Existing->GetField(TEXT("unlocked")).AsBool(false);

				const double MergedProgress = FMath::Max(PrevProgress, static_cast<double>(ClampedProgress));
				const bool bMergedUnlocked = bPrevUnlocked || MergedProgress >= 1.0;

				if (bExists && MergedProgress <= PrevProgress && bMergedUnlocked == bPrevUnlocked)
				{
					return FEFBError::Ok(EEFBService::Firestore); // Monotonic: no write needed.
				}

				TMap<FString, FEFBValue> Fields;
				Fields.Add(TEXT("progress"), FEFBValue::MakeDouble(bMergedUnlocked ? 1.0 : MergedProgress));
				Fields.Add(TEXT("unlocked"), FEFBValue::MakeBool(bMergedUnlocked));

				TArray<FEFBFieldTransform> Transforms;
				if (!bPrevUnlocked && bMergedUnlocked)
				{
					Transforms.Add(FEFBFieldTransform::ServerTimestamp(TEXT("unlockedAt")));
				}

				FEFBWriteOptions Opts;
				Opts.bMerge = true;
				OutWrites.Set(DocPath, Fields, Opts, Transforms);
				return FEFBError::Ok(EEFBService::Firestore);
			},
			[WeakSelf, CallId, CallbackBox](const FEFBError& Err)
			{
				UEFBPlatformProvider* Self = WeakSelf.Get();
				if (!Self || !Self->ConsumePendingCall(CallId))
				{
					return;
				}
				if (*CallbackBox)
				{
					FOnResult Cb = MoveTemp(*CallbackBox);
					Cb(AdaptError(Err));
				}
			}, FString(), TxOpts);
		return;
	}

	RunAchievementProgressAttempt(CallId, ExpectedSessionGen, DocPath, ClampedProgress, 1, [CallbackBox](const FEFResult& Res)
	{
		if (*CallbackBox)
		{
			FOnResult Cb = MoveTemp(*CallbackBox);
			Cb(Res);
		}
	});
}

void UEFBPlatformProvider::RunAchievementProgressAttempt(
	int64 CallId,
	int64 ExpectedSessionGen,
	const FString& DocPath,
	float ClampedProgress,
	int32 Attempt,
	FOnResult OnDone)
{
	UEFBFirestoreSubsystem* Firestore = GetFirestore();
	if (!Firestore || !PendingCalls.Contains(CallId))
	{
		return;
	}

	const float CallTimeout = UEFBSettings::Get() ? UEFBSettings::Get()->PlatformCallTimeoutSeconds : 30.f;
	FEFBGetOptions GetOpts;
	GetOpts.TimeoutSeconds = CallTimeout;

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
	TSharedRef<FOnResult> DoneBox = MakeShared<FOnResult>(MoveTemp(OnDone));

	Firestore->GetDocument(DocPath, [WeakSelf, CallId, ExpectedSessionGen, CallTimeout, DocPath, ClampedProgress, Attempt, DoneBox](const FEFBError& GetErr, const FEFBDocument& Doc)
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->PendingCalls.Contains(CallId))
		{
			return;
		}
		if (!Self->IsSessionStillCurrent(ExpectedSessionGen))
		{
			if (Self->ConsumePendingCall(CallId) && *DoneBox)
			{
				(*DoneBox)(FEFResult::Cancelled(TEXT("Firebase")));
			}
			return;
		}

		const bool bMissing = GetErr.HasCode(EFBResultCodes::NotFound) || (GetErr.IsOk() && !Doc.bExists);
		if (!GetErr.IsOk() && !bMissing)
		{
			if (Self->ConsumePendingCall(CallId) && *DoneBox)
			{
				(*DoneBox)(AdaptError(GetErr));
			}
			return;
		}

		const double PrevProgress = bMissing ? 0.0 : Doc.GetField(TEXT("progress")).AsDouble(0.0);
		const bool bPrevUnlocked = !bMissing && Doc.GetField(TEXT("unlocked")).AsBool(false);

		const double MergedProgress = FMath::Max(PrevProgress, static_cast<double>(ClampedProgress));
		const bool bMergedUnlocked = bPrevUnlocked || MergedProgress >= 1.0;

		if (!bMissing && MergedProgress <= PrevProgress && bMergedUnlocked == bPrevUnlocked)
		{
			if (Self->ConsumePendingCall(CallId) && *DoneBox)
			{
				(*DoneBox)(FEFResult::Success(TEXT("Firebase")));
			}
			return;
		}

		FEFBWriteOptions Opts;
		Opts.bMerge = true;
		Opts.TimeoutSeconds = CallTimeout;
		if (bMissing)
		{
			Opts.bHasPreconditionExists = true;
			Opts.bPreconditionExists = false;
		}
		else if (Doc.UpdateTime.IsValid())
		{
			Opts.bHasPreconditionUpdateTime = true;
			Opts.PreconditionUpdateTime = Doc.UpdateTime;
		}

		TMap<FString, FEFBValue> Fields;
		Fields.Add(TEXT("progress"), FEFBValue::MakeDouble(bMergedUnlocked ? 1.0 : MergedProgress));
		Fields.Add(TEXT("unlocked"), FEFBValue::MakeBool(bMergedUnlocked));

		TArray<FEFBFieldTransform> Transforms;
		if (!bPrevUnlocked && bMergedUnlocked)
		{
			Transforms.Add(FEFBFieldTransform::ServerTimestamp(TEXT("unlockedAt")));
		}

		FEFBWriteBatch Batch;
		Batch.Set(DocPath, Fields, Opts, Transforms);

		UEFBFirestoreSubsystem* Fs = Self->GetFirestore();
		if (!Fs)
		{
			if (Self->ConsumePendingCall(CallId) && *DoneBox)
			{
				(*DoneBox)(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Firestore subsystem unavailable.")));
			}
			return;
		}

		Fs->CommitBatch(Batch, [WeakSelf, CallId, ExpectedSessionGen, DocPath, ClampedProgress, Attempt, DoneBox](const FEFBError& WriteErr)
		{
			UEFBPlatformProvider* InnerSelf = WeakSelf.Get();
			if (!InnerSelf || !InnerSelf->PendingCalls.Contains(CallId))
			{
				return;
			}
			if (!InnerSelf->IsSessionStillCurrent(ExpectedSessionGen))
			{
				if (InnerSelf->ConsumePendingCall(CallId) && *DoneBox)
				{
					(*DoneBox)(FEFResult::Cancelled(TEXT("Firebase")));
				}
				return;
			}

			const bool bConflict = WriteErr.HasCode(EFBResultCodes::FailedPrecondition) || WriteErr.HasCode(EFBResultCodes::AlreadyExists);
			if (!WriteErr.IsOk() && bConflict && Attempt < EFBPlatformPrivate::MaxPreconditionAttempts)
			{
				InnerSelf->RunAchievementProgressAttempt(CallId, ExpectedSessionGen, DocPath, ClampedProgress, Attempt + 1, MoveTemp(*DoneBox));
				return;
			}

			if (InnerSelf->ConsumePendingCall(CallId) && *DoneBox)
			{
				(*DoneBox)(AdaptError(WriteErr));
			}
		});
	}, GetOpts);
}

void UEFBPlatformProvider::QueryAchievements(FOnAchievements OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFResult& E) { if (OnDone) OnDone(E, TArray<FEFAchievementState>()); })) return;
	FString Uid;
	FEFResult ReadyErr;
	if (!ValidateCallReady(EEFPlatformFeature::Achievements, Uid, ReadyErr))
	{
		DeferCallback([OnDone = MoveTemp(OnDone), ReadyErr]() { if (OnDone) OnDone(ReadyErr, TArray<FEFAchievementState>()); });
		return;
	}

	UEFBFirestoreSubsystem* Firestore = GetFirestore();
	if (!Firestore)
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]() { if (OnDone) OnDone(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Firestore subsystem unavailable.")), TArray<FEFAchievementState>()); });
		return;
	}

	const UEFBSettings* Settings = UEFBSettings::Get();
	const FString Collection = Settings ? Settings->AchievementsCollection : TEXT("achievements");
	const FString ItemsPath = JoinPath(JoinPath(Collection, Uid), TEXT("items"));

	FEFBQueryOptions QueryOpts;
	QueryOpts.TimeoutSeconds = Settings ? Settings->PlatformCallTimeoutSeconds : 30.f;

	TSharedRef<FOnAchievements> CallbackBox = MakeShared<FOnAchievements>(MoveTemp(OnDone));
	const int64 CallId = RegisterPendingCall([CallbackBox](const FEFResult& CancelRes)
	{
		if (*CallbackBox)
		{
			FOnAchievements Cb = MoveTemp(*CallbackBox);
			Cb(CancelRes, TArray<FEFAchievementState>());
		}
	});

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
	Firestore->RunQuery(FEFBFirestoreQuery::Collection(ItemsPath), [WeakSelf, CallId, CallbackBox](const FEFBError& Err, const FEFBQueryResult& Res)
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ConsumePendingCall(CallId))
		{
			return;
		}

		TArray<FEFAchievementState> States;
		if (Err.IsOk())
		{
			States.Reserve(Res.Documents.Num());
			for (const FEFBDocument& Doc : Res.Documents)
			{
				FEFAchievementState Item;
				Item.ProviderId = Doc.Id;
				Item.bUnlocked = Doc.GetField(TEXT("unlocked")).AsBool(false);
				Item.Progress = static_cast<float>(FMath::Clamp(Doc.GetField(TEXT("progress")).AsDouble(Item.bUnlocked ? 1.0 : 0.0), 0.0, 1.0));
				if (Item.bUnlocked)
				{
					Item.Progress = 1.0f;
				}
				const FEFBValue UnlockField = Doc.GetField(TEXT("unlockedAt"));
				if (UnlockField.IsTimestamp())
				{
					Item.UnlockTimeUtc = UnlockField.AsTimestamp().ToDateTime();
				}
				States.Add(MoveTemp(Item));
			}
		}

		if (*CallbackBox)
		{
			FOnAchievements Cb = MoveTemp(*CallbackBox);
			Cb(AdaptError(Err), States);
		}
	}, QueryOpts);
}

// ─── Presence (§10.1) ──────────────────────────────────────────────────────────

void UEFBPlatformProvider::SetPresence(const FString& Status, const TMap<FString, FString>& Properties, FOnResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFResult& E) { if (OnDone) OnDone(E); })) return;
	FString Uid;
	FEFResult ReadyErr;
	if (!ValidateCallReady(EEFPlatformFeature::Presence, Uid, ReadyErr))
	{
		DeferCallback([OnDone = MoveTemp(OnDone), ReadyErr]() { if (OnDone) OnDone(ReadyErr); });
		return;
	}

	UEFBDatabaseSubsystem* Database = GetDatabase();
	if (!Database)
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]() { if (OnDone) OnDone(FEFResult::NotAvailable(TEXT("Firebase"), TEXT("Database subsystem unavailable."))); });
		return;
	}

	bPresenceActive = true;
	LastPresenceStatus = Status;
	LastPresenceProperties = Properties;
	LastPresenceHeartbeatMonotonic = GetApp() ? GetApp()->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();

	TSharedRef<FOnResult> CallbackBox = MakeShared<FOnResult>(MoveTemp(OnDone));
	const int64 CallId = RegisterPendingCall([CallbackBox](const FEFResult& CancelRes)
	{
		if (*CallbackBox)
		{
			FOnResult Cb = MoveTemp(*CallbackBox);
			Cb(CancelRes);
		}
	});

	if (Database->GetCapabilities().bSupportsOnDisconnect)
	{
		ArmNativeOnDisconnect(Uid);
		if (!ConnectedListenerHandle.IsValid())
		{
			TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
			ConnectedListenerHandle = Database->ListenToPath(this, TEXT(".info/connected"),
				[WeakSelf](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap)
				{
					UEFBPlatformProvider* Self = WeakSelf.Get();
					if (!Self || !Err.IsOk() || !Self->bPresenceActive || !Snap.Value.AsBool(false))
					{
						return;
					}
					if (const UEFBAuthSubsystem* Auth = Self->GetAuth())
					{
						if (Auth->IsSignedIn())
						{
							const FString CurUid = Auth->GetCurrentUid();
							Self->ArmNativeOnDisconnect(CurUid);
							Self->SendPresencePayload(CurUid, true, Self->LastPresenceStatus, Self->LastPresenceProperties, nullptr);
						}
					}
				});
		}
	}
	else
	{
		EnsurePresenceHeartbeat();
	}

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
	SendPresencePayload(Uid, true, Status, Properties, [WeakSelf, CallId, CallbackBox](const FEFBError& Err)
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ConsumePendingCall(CallId))
		{
			return;
		}
		if (*CallbackBox)
		{
			FOnResult Cb = MoveTemp(*CallbackBox);
			Cb(AdaptError(Err));
		}
	});
}

void UEFBPlatformProvider::SendPresencePayload(
	const FString& Uid,
	bool bOnline,
	const FString& Status,
	const TMap<FString, FString>& Properties,
	TFunction<void(const FEFBError&)> OnDone)
{
	UEFBDatabaseSubsystem* Database = GetDatabase();
	if (!Database || Uid.IsEmpty())
	{
		if (OnDone)
		{
			OnDone(FEFBError::NotAvailable(EEFBService::Database, TEXT("Database unavailable.")));
		}
		return;
	}

	const FString Root = UEFBSettings::Get() ? UEFBSettings::Get()->PresenceRoot : TEXT("presence");
	const FString Path = JoinPath(Root, Uid);

	TMap<FString, FEFBValue> PropsMap;
	for (const TPair<FString, FString>& Pair : Properties)
	{
		PropsMap.Add(Pair.Key, FEFBValue::MakeString(Pair.Value));
	}

	TMap<FString, FEFBValue> Payload;
	Payload.Add(TEXT("status"), FEFBValue::MakeString(Status));
	Payload.Add(TEXT("properties"), FEFBValue::MakeMap(MoveTemp(PropsMap)));
	Payload.Add(TEXT("online"), FEFBValue::MakeBool(bOnline));
	Payload.Add(TEXT("updatedAt"), UEFBDatabaseSubsystem::MakeServerTimestampSentinel());

	Database->SetValue(Path, FEFBValue::MakeMap(MoveTemp(Payload)), MoveTemp(OnDone));
}

void UEFBPlatformProvider::ArmNativeOnDisconnect(const FString& Uid)
{
	UEFBDatabaseSubsystem* Database = GetDatabase();
	if (!Database || !Database->GetCapabilities().bSupportsOnDisconnect || Uid.IsEmpty())
	{
		return;
	}
	const FString Root = UEFBSettings::Get() ? UEFBSettings::Get()->PresenceRoot : TEXT("presence");
	const FString Path = JoinPath(Root, Uid);

	TMap<FString, FEFBValue> OfflineUpdates;
	OfflineUpdates.Add(TEXT("online"), FEFBValue::MakeBool(false));
	OfflineUpdates.Add(TEXT("updatedAt"), UEFBDatabaseSubsystem::MakeServerTimestampSentinel());
	Database->OnDisconnectUpdateChildren(Path, OfflineUpdates, nullptr);
}

void UEFBPlatformProvider::EnsurePresenceHeartbeat()
{
	if (PresenceTickerHandle.IsValid())
	{
		return;
	}
	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);
	PresenceTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSelf](float DeltaTime)
	{
		if (UEFBPlatformProvider* Self = WeakSelf.Get())
		{
			return Self->TickPresenceHeartbeat(DeltaTime);
		}
		return false;
	}), 1.0f);
}

bool UEFBPlatformProvider::TickPresenceHeartbeat(float)
{
	if (!bPresenceActive)
	{
		PresenceTickerHandle.Reset();
		return false;
	}

	const UEFBAppSubsystem* App = GetApp();
	const UEFBAuthSubsystem* Auth = GetAuth();
	if (!App || !App->IsReady() || !Auth || !Auth->IsSignedIn())
	{
		return true;
	}

	const float Interval = UEFBSettings::Get() ? FMath::Max(5.f, UEFBSettings::Get()->PresenceHeartbeatSeconds) : 60.f;
	const double NowMono = App->GetClock()->NowMonotonicSeconds();
	if (NowMono - LastPresenceHeartbeatMonotonic >= static_cast<double>(Interval))
	{
		LastPresenceHeartbeatMonotonic = NowMono;
		SendPresencePayload(Auth->GetCurrentUid(), true, LastPresenceStatus, LastPresenceProperties, nullptr);
	}
	return true;
}

void UEFBPlatformProvider::StopPresenceTracking(bool bWriteOffline)
{
	if (PresenceTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PresenceTickerHandle);
		PresenceTickerHandle.Reset();
	}

	ConnectedListenerHandle.Remove();

	if (bPresenceActive && bWriteOffline)
	{
		const UEFBAuthSubsystem* Auth = GetAuth();
		const FString Uid = (Auth && Auth->IsSignedIn()) ? Auth->GetCurrentUid() : LastSignedInUid;
		if (!Uid.IsEmpty() && IsFeatureAvailable(EEFPlatformFeature::Presence))
		{
			SendPresencePayload(Uid, false, LastPresenceStatus, LastPresenceProperties, nullptr);
		}
	}

	bPresenceActive = false;
	LastPresenceStatus.Reset();
	LastPresenceProperties.Empty();
}

bool UEFBPlatformProvider::IsPresenceEntryOnline(const FEFBDatabaseSnapshot& Snapshot, const FEFBServerClock& ServerClock, float HeartbeatSeconds)
{
	if (!Snapshot.bExists || !Snapshot.Value.IsMap())
	{
		return false;
	}
	const TMap<FString, FEFBValue>& Map = Snapshot.Value.AsMap();
	const FEFBValue* OnlineVal = Map.Find(TEXT("online"));
	if (!OnlineVal || !OnlineVal->AsBool(false))
	{
		return false;
	}
	const FEFBValue* UpdatedVal = Map.Find(TEXT("updatedAt"));
	if (!UpdatedVal)
	{
		return false;
	}

	int64 UpdatedMs = 0;
	if (UpdatedVal->IsInteger())
	{
		UpdatedMs = UpdatedVal->AsInt64(0);
	}
	else if (UpdatedVal->IsDouble())
	{
		UpdatedMs = static_cast<int64>(UpdatedVal->AsDouble(0.0));
	}
	else if (UpdatedVal->IsTimestamp())
	{
		const FEFBTimestamp Ts = UpdatedVal->AsTimestamp();
		UpdatedMs = Ts.Seconds * 1000 + Ts.Nanoseconds / 1000000;
	}
	else
	{
		return false;
	}

	const int64 ServerNowMs = ServerClock.NowServerUnixSeconds() * 1000;
	const int64 MaxAgeMs = static_cast<int64>(FMath::Max(1.0f, HeartbeatSeconds) * 2.0 * 1000.0);
	return (ServerNowMs - UpdatedMs) <= MaxAgeMs;
}

// ─── Friends Provider & Erasure (§10.1, §14 item 11) ───────────────────────────

void UEFBPlatformProvider::SetFriendsProvider(FFriendsProvider Provider)
{
	FriendsProvider = MoveTemp(Provider);
}

void UEFBPlatformProvider::ClearFriendsProvider()
{
	FriendsProvider = nullptr;
}

void UEFBPlatformProvider::DeleteUserAndData(FOnErasureDone OnDone, const TArray<FString>& ExtraLeaderboardIds)
{
	if (!ValidateGameThread([OnDone](const FEFResult&)
	{
		if (OnDone)
		{
			FEFBBatchResult Res;
			FEFBBatchItemResult Item;
			Item.Index = 0;
			Item.ItemId = TEXT("thread");
			Item.Error = FEFBError::InvalidArgument(EEFBService::App, TEXT("DeleteUserAndData must be called on the game thread."));
			Res.Items.Add(MoveTemp(Item));
			OnDone(Res);
		}
	}))
	{
		return;
	}

	const UEFBAuthSubsystem* Auth = GetAuth();
	if (!Auth || !Auth->IsSignedIn() || Auth->GetCurrentUid().IsEmpty())
	{
		DeferCallback([OnDone = MoveTemp(OnDone)]()
		{
			FEFBBatchResult Res;
			FEFBBatchItemResult Item;
			Item.Index = 0;
			Item.ItemId = TEXT("auth");
			Item.Error = FEFBError::NotSignedIn(EEFBService::Auth);
			Res.Items.Add(MoveTemp(Item));
			if (OnDone) OnDone(Res);
		});
		return;
	}

	const FString Uid = Auth->GetCurrentUid();
	const int64 ExpectedSessionGen = Auth->GetSessionGeneration();
	const UEFBSettings* Settings = UEFBSettings::Get();
	const FEFBAppOptions Opts = GetApp() ? GetApp()->GetActiveOptions() : FEFBAppOptions();

	struct FErasureState
	{
		FString Uid;
		int64 ExpectedSessionGen = 0;
		TArray<FString> BoardIds;
		FEFBBatchResult Result;
		FOnErasureDone OnDone;
		bool bCompleted = false;

		void Record(const FString& StepId, const FEFBError& Err)
		{
			FEFBBatchItemResult Item;
			Item.Index = Result.Items.Num();
			Item.ItemId = StepId;
			Item.Error = Err;
			Result.Items.Add(MoveTemp(Item));
		}

		void Finish()
		{
			if (!bCompleted)
			{
				bCompleted = true;
				if (OnDone)
				{
					FOnErasureDone Cb = MoveTemp(OnDone);
					OnDone = nullptr;
					Cb(Result);
				}
			}
		}
	};

	TSharedRef<FErasureState> State = MakeShared<FErasureState>();
	State->Uid = Uid;
	State->ExpectedSessionGen = ExpectedSessionGen;
	State->OnDone = MoveTemp(OnDone);

	if (Settings)
	{
		for (const TPair<FString, FEFBLeaderboardBoardConfig>& Pair : Settings->LeaderboardBoards)
		{
			if (EFBChecks::ValidateDocumentId(Pair.Key).IsOk())
			{
				State->BoardIds.AddUnique(Pair.Key);
			}
		}
	}
	for (const FString& Extra : ExtraLeaderboardIds)
	{
		const FEFBError IdErr = EFBChecks::ValidateDocumentId(Extra);
		if (IdErr.IsOk())
		{
			State->BoardIds.AddUnique(Extra);
		}
		else if (!Extra.IsEmpty())
		{
			State->Record(TEXT("leaderboard:") + Extra, IdErr);
		}
	}

	TWeakObjectPtr<UEFBPlatformProvider> WeakSelf(this);

	// Sequential chain: 1. Cloud files -> 2. Stats -> 3. Achievements -> 4. Leaderboards -> 5. Presence -> 6. Installations -> 7. Auth
	auto Step7_DeleteAuth = [WeakSelf, State]()
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ServiceCore.IsValid() || !Self->ServiceCore->IsAlive())
		{
			State->Record(TEXT("auth"), FEFBError::Cancelled(EEFBService::Auth));
			State->Finish();
			return;
		}
		if (!Self->IsSessionStillCurrent(State->ExpectedSessionGen))
		{
			State->Record(TEXT("auth"), FEFBError::Make(EEFBService::Auth, EFBResultCodes::Cancelled, TEXT("Auth session changed during erasure.")));
			State->Finish();
			return;
		}
		UEFBAuthSubsystem* AuthSub = Self->GetAuth();
		if (!AuthSub)
		{
			State->Record(TEXT("auth"), FEFBError::NotAvailable(EEFBService::Auth, TEXT("Auth subsystem unavailable.")));
			Self->DeferCallback([State]() { State->Finish(); });
			return;
		}
		AuthSub->DeleteAccount([State](const FEFBError& Err)
		{
			State->Record(TEXT("auth"), Err);
			State->Finish();
		});
	};

	auto Step6_DeleteInstallation = [WeakSelf, State, Step7_DeleteAuth]()
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ServiceCore.IsValid() || !Self->ServiceCore->IsAlive() || !Self->IsSessionStillCurrent(State->ExpectedSessionGen))
		{
			State->Record(TEXT("installations"), FEFBError::Cancelled(EEFBService::Installations));
			State->Finish();
			return;
		}
		UEFBInstallationsSubsystem* Inst = Self->GetInstallations();
		if (!Inst || !WITH_EFB_INSTALLATIONS)
		{
			Step7_DeleteAuth();
			return;
		}
		Inst->DeleteInstallation([State, Step7_DeleteAuth](const FEFBError& Err)
		{
			// Treat NotFound / NotConfigured as clean for installations
			const FEFBError Effective = (Err.HasCode(EFBResultCodes::NotFound) || Err.HasCode(EFBResultCodes::NotConfigured))
				? FEFBError::Ok(EEFBService::Installations)
				: Err;
			State->Record(TEXT("installations"), Effective);
			Step7_DeleteAuth();
		});
	};

	auto Step5_DeletePresence = [WeakSelf, State, Opts, Step6_DeleteInstallation]()
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ServiceCore.IsValid() || !Self->ServiceCore->IsAlive() || !Self->IsSessionStillCurrent(State->ExpectedSessionGen))
		{
			State->Record(TEXT("presence"), FEFBError::Cancelled(EEFBService::Database));
			State->Finish();
			return;
		}
		UEFBDatabaseSubsystem* Db = Self->GetDatabase();
		if (!Db || Opts.DatabaseUrl.IsEmpty() || !WITH_EFB_DATABASE)
		{
			Step6_DeleteInstallation();
			return;
		}
		Self->StopPresenceTracking(/*bWriteOffline=*/false);
		const FString Root = UEFBSettings::Get() ? UEFBSettings::Get()->PresenceRoot : TEXT("presence");
		const FString PresencePath = JoinPath(Root, State->Uid);
		auto DoRemove = [WeakSelf, PresencePath, State, Step6_DeleteInstallation]()
		{
			UEFBPlatformProvider* InnerSelf = WeakSelf.Get();
			UEFBDatabaseSubsystem* InnerDb = InnerSelf ? InnerSelf->GetDatabase() : nullptr;
			if (!InnerDb)
			{
				Step6_DeleteInstallation();
				return;
			}
			InnerDb->RemoveValue(PresencePath, [State, Step6_DeleteInstallation](const FEFBError& Err)
			{
				State->Record(TEXT("presence"), Err);
				Step6_DeleteInstallation();
			});
		};
		if (Db->GetCapabilities().bSupportsOnDisconnect)
		{
			Db->OnDisconnectCancel(PresencePath, [DoRemove](const FEFBError&) { DoRemove(); });
		}
		else
		{
			DoRemove();
		}
	};

	auto Step4_DeleteLeaderboards = [WeakSelf, State, Step5_DeletePresence]()
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ServiceCore.IsValid() || !Self->ServiceCore->IsAlive() || !Self->IsSessionStillCurrent(State->ExpectedSessionGen))
		{
			State->Record(TEXT("leaderboards"), FEFBError::Cancelled(EEFBService::Firestore));
			State->Finish();
			return;
		}
		UEFBFirestoreSubsystem* Fs = Self->GetFirestore();
		if (!Fs || State->BoardIds.IsEmpty() || !WITH_EFB_FIRESTORE)
		{
			Step5_DeletePresence();
			return;
		}

		const FString Col = UEFBSettings::Get() ? UEFBSettings::Get()->LeaderboardsCollection : TEXT("leaderboards");
		TSharedRef<int32> Remaining = MakeShared<int32>(State->BoardIds.Num());
		for (const FString& BoardId : State->BoardIds)
		{
			const FString EntryPath = JoinPath(JoinPath(JoinPath(Col, BoardId), TEXT("entries")), State->Uid);
			Fs->DeleteDocument(EntryPath, [State, BoardId, Remaining, Step5_DeletePresence](const FEFBError& Err)
			{
				const FEFBError Effective = Err.HasCode(EFBResultCodes::NotFound) ? FEFBError::Ok(EEFBService::Firestore) : Err;
				State->Record(TEXT("leaderboard:") + BoardId, Effective);
				(*Remaining)--;
				if (*Remaining == 0)
				{
					Step5_DeletePresence();
				}
			});
		}
	};

	auto Step3_DeleteAchievements = [WeakSelf, State, Step4_DeleteLeaderboards]()
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ServiceCore.IsValid() || !Self->ServiceCore->IsAlive() || !Self->IsSessionStillCurrent(State->ExpectedSessionGen))
		{
			State->Record(TEXT("achievements"), FEFBError::Cancelled(EEFBService::Firestore));
			State->Finish();
			return;
		}
		UEFBFirestoreSubsystem* Fs = Self->GetFirestore();
		if (!Fs || !WITH_EFB_FIRESTORE)
		{
			Step4_DeleteLeaderboards();
			return;
		}
		const FString Col = UEFBSettings::Get() ? UEFBSettings::Get()->AchievementsCollection : TEXT("achievements");
		const FString ItemsPath = JoinPath(JoinPath(Col, State->Uid), TEXT("items"));

		Fs->RunQuery(FEFBFirestoreQuery::Collection(ItemsPath), [WeakSelf, State, ItemsPath, Step4_DeleteLeaderboards](const FEFBError& QueryErr, const FEFBQueryResult& QueryRes)
		{
			UEFBPlatformProvider* InnerSelf = WeakSelf.Get();
			UEFBFirestoreSubsystem* InnerFs = InnerSelf ? InnerSelf->GetFirestore() : nullptr;
			if (!QueryErr.IsOk())
			{
				if (!QueryErr.HasCode(EFBResultCodes::NotFound))
				{
					State->Record(TEXT("achievements:list"), QueryErr);
				}
				Step4_DeleteLeaderboards();
				return;
			}
			if (!InnerFs || QueryRes.Documents.IsEmpty())
			{
				State->Record(TEXT("achievements"), FEFBError::Ok(EEFBService::Firestore));
				Step4_DeleteLeaderboards();
				return;
			}
			TSharedRef<int32> Remaining = MakeShared<int32>(QueryRes.Documents.Num());
			for (const FEFBDocument& Doc : QueryRes.Documents)
			{
				const FString DocPath = !Doc.Path.IsEmpty() ? Doc.Path : JoinPath(ItemsPath, Doc.Id);
				InnerFs->DeleteDocument(DocPath, [State, DocId = Doc.Id, Remaining, Step4_DeleteLeaderboards](const FEFBError& DelErr)
				{
					State->Record(TEXT("achievement:") + DocId, DelErr.HasCode(EFBResultCodes::NotFound) ? FEFBError::Ok(EEFBService::Firestore) : DelErr);
					(*Remaining)--;
					if (*Remaining == 0)
					{
						Step4_DeleteLeaderboards();
					}
				});
			}
		});
	};

	auto Step2_DeleteStats = [WeakSelf, State, Step3_DeleteAchievements]()
	{
		UEFBPlatformProvider* Self = WeakSelf.Get();
		if (!Self || !Self->ServiceCore.IsValid() || !Self->ServiceCore->IsAlive() || !Self->IsSessionStillCurrent(State->ExpectedSessionGen))
		{
			State->Record(TEXT("stats"), FEFBError::Cancelled(EEFBService::Firestore));
			State->Finish();
			return;
		}
		UEFBFirestoreSubsystem* Fs = Self->GetFirestore();
		if (!Fs || !WITH_EFB_FIRESTORE)
		{
			Step3_DeleteAchievements();
			return;
		}
		const FString Col = UEFBSettings::Get() ? UEFBSettings::Get()->StatsCollection : TEXT("stats");
		Fs->DeleteDocument(JoinPath(Col, State->Uid), [State, Step3_DeleteAchievements](const FEFBError& Err)
		{
			State->Record(TEXT("stats"), Err.HasCode(EFBResultCodes::NotFound) ? FEFBError::Ok(EEFBService::Firestore) : Err);
			Step3_DeleteAchievements();
		});
	};

	// Step 1: Cloud files (recursive so nested user files are also erased)
	UEFBStorageSubsystem* Storage = GetStorage();
	if (Storage && !Opts.StorageBucket.IsEmpty() && WITH_EFB_STORAGE)
	{
		const FString Root = Settings ? Settings->CloudFilesRoot : TEXT("cloudFiles");
		const FString Prefix = JoinPath(Root, Uid) + TEXT("/");
		Storage->ListAll(Prefix, [WeakSelf, State, Step2_DeleteStats](const FEFBError& ListErr, const FEFBStorageListResult& ListRes)
		{
			UEFBPlatformProvider* InnerSelf = WeakSelf.Get();
			UEFBStorageSubsystem* InnerStorage = InnerSelf ? InnerSelf->GetStorage() : nullptr;
			if (!ListErr.IsOk())
			{
				if (!ListErr.HasCode(EFBResultCodes::NotFound))
				{
					State->Record(TEXT("cloudFiles:list"), ListErr);
				}
				Step2_DeleteStats();
				return;
			}
			if (!InnerStorage || ListRes.Items.IsEmpty())
			{
				State->Record(TEXT("cloudFiles"), FEFBError::Ok(EEFBService::Storage));
				Step2_DeleteStats();
				return;
			}

			TSharedRef<int32> Remaining = MakeShared<int32>(ListRes.Items.Num());
			for (const FEFBStorageItem& Item : ListRes.Items)
			{
				const FString ObjPath = !Item.FullPath.IsEmpty() ? Item.FullPath : Item.Name;
				InnerStorage->DeleteObject(ObjPath, [State, ObjPath, Remaining, Step2_DeleteStats](const FEFBError& DelErr)
				{
					State->Record(TEXT("cloudFile:") + ObjPath, DelErr.HasCode(EFBResultCodes::NotFound) ? FEFBError::Ok(EEFBService::Storage) : DelErr);
					(*Remaining)--;
					if (*Remaining == 0)
					{
						Step2_DeleteStats();
					}
				});
			}
		}, /*bIncludeMetadata=*/false, /*bRecursive=*/true);
	}
	else
	{
		Step2_DeleteStats();
	}
}

// ─── Auth & Lifecycle Hooks ────────────────────────────────────────────────────

void UEFBPlatformProvider::HandleBeforeSignOut(bool)
{
	// Capture presence details BEFORE stopping tracking; the offline write runs in HandleSignOutFinalize
	// AFTER RestClient->Reset() so it is not immediately cancelled by sign-out cleanup (§11.5).
	if (bPresenceActive && IsFeatureAvailable(EEFPlatformFeature::Presence))
	{
		const UEFBAuthSubsystem* Auth = GetAuth();
		PendingSignOutOfflineUid = (Auth && Auth->IsSignedIn()) ? Auth->GetCurrentUid() : LastSignedInUid;
		PendingSignOutOfflineStatus = LastPresenceStatus;
		PendingSignOutOfflineProperties = LastPresenceProperties;
		bWriteOfflineOnSignOutFinalize = !PendingSignOutOfflineUid.IsEmpty();
	}
	else
	{
		bWriteOfflineOnSignOutFinalize = false;
	}

	StopPresenceTracking(/*bWriteOffline=*/false);
	CancelAllPendingCalls();
}

void UEFBPlatformProvider::HandleSignOutFinalize()
{
	if (!bWriteOfflineOnSignOutFinalize)
	{
		return;
	}
	bWriteOfflineOnSignOutFinalize = false;
	const FString Uid = MoveTemp(PendingSignOutOfflineUid);
	const FString Status = MoveTemp(PendingSignOutOfflineStatus);
	const TMap<FString, FString> Props = MoveTemp(PendingSignOutOfflineProperties);
	PendingSignOutOfflineUid.Reset();
	PendingSignOutOfflineStatus.Reset();
	PendingSignOutOfflineProperties.Empty();

	if (!Uid.IsEmpty())
	{
		SendPresencePayload(Uid, false, Status, Props, nullptr);
	}
}

void UEFBPlatformProvider::HandleWillEnterBackground()
{
	if (!bPresenceActive)
	{
		return;
	}
	const UEFBAuthSubsystem* Auth = GetAuth();
	if (Auth && Auth->IsSignedIn() && IsFeatureAvailable(EEFPlatformFeature::Presence))
	{
		SendPresencePayload(Auth->GetCurrentUid(), false, LastPresenceStatus, LastPresenceProperties, nullptr);
	}
}

void UEFBPlatformProvider::HandleAuthStateChanged(const FEFBUser& User, bool bSignedIn, EEFBAuthStateReason)
{
	UEFPlatformSubsystem* Platform = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFPlatformSubsystem>() : nullptr;

	if (!bSignedIn)
	{
		// Cancel only this provider's work for the previous user.
		if (Platform && !LastSignedInUid.IsEmpty())
		{
			Platform->DiscardQueuedWritesForProvider(GetProviderName(), LastSignedInUid);
		}
		LastSignedInUid.Reset();
		StopPresenceTracking(/*bWriteOffline=*/false);
		return;
	}

	if (!LastSignedInUid.IsEmpty() && !LastSignedInUid.Equals(User.Uid, ESearchCase::CaseSensitive) && Platform)
	{
		Platform->DiscardQueuedWritesForProvider(GetProviderName(), LastSignedInUid);
	}
	LastSignedInUid = User.Uid;

	if (Platform)
	{
		Platform->FlushQueuedWrites();
	}
}

void UEFBPlatformProvider::HandleResume()
{
	if (!bPresenceActive)
	{
		return;
	}
	if (const UEFBAuthSubsystem* Auth = GetAuth())
	{
		if (Auth->IsSignedIn() && IsFeatureAvailable(EEFPlatformFeature::Presence))
		{
			LastPresenceHeartbeatMonotonic = GetApp() ? GetApp()->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();
			SendPresencePayload(Auth->GetCurrentUid(), true, LastPresenceStatus, LastPresenceProperties, nullptr);
		}
	}
}
