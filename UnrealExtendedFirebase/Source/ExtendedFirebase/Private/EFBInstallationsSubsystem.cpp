// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBInstallationsSubsystem.h"

#include "Credentials/EFCredentialStore.h"
#include "Dom/JsonObject.h"
#include "EFBAppSubsystem.h"
#include "EFBCodecs.h"
#include "EFBRestEndpoints.h"
#include "Native/EFBAppRegistry.h"
#include "Native/EFBFutureBridge.h"
#include "Rest/EFBRestInstallationsBackend.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Subsystems/EFSubsystems.h"

namespace EFBInstallationsPrivate
{
	constexpr double TokenRefreshMarginSeconds = 3600.0; // 1 hour margin on 1-week token (§7.3)

	FString StoreServiceName(const FString& ProjectId)
	{
		return FString::Printf(TEXT("UnrealExtendedFirebase.Installations.%s"), *ProjectId);
	}
}

UEFBInstallationsSubsystem* UEFBInstallationsSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBInstallationsSubsystem>(WorldContextObject);
}

void UEFBInstallationsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();
}

void UEFBInstallationsSubsystem::Deinitialize()
{
	FlushIdWaiters(FEFBError::Cancelled(EEFBService::Installations), FString());
	FlushTokenWaiters(FEFBError::Cancelled(EEFBService::Installations), FString());
	Backend.Reset();
	Super::Deinitialize();
}

void UEFBInstallationsSubsystem::SetBackend(TSharedPtr<IEFBInstallationsBackend> InBackend)
{
	Backend = MoveTemp(InBackend);
}

void UEFBInstallationsSubsystem::ClearCachedRecordForTesting()
{
	++OperationGeneration;
	bRegistrationInFlight = false;
	bTokenRefreshInFlight = false;
	DeletePersistedRecord();
	Record = FEFBInstallationRecord();
	const UEFBAppSubsystem* App = GetAppSubsystem();
	bLoadedPersisted = (App && !App->GetActiveOptions().ProjectId.IsEmpty());
}

TSharedPtr<IEFBInstallationsBackend> UEFBInstallationsSubsystem::GetOrCreateBackend()
{
	if (Backend.IsValid())
	{
		return Backend;
	}
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || !App->IsReady())
	{
		return nullptr;
	}
	const FEFBAppOptions Opts = App->GetActiveOptions();
	Backend = MakeShared<FEFBRestInstallationsBackend>(Opts.ProjectId, Opts.AppId, Opts.ApiKey, App->GetRestClient());
	return Backend;
}

void UEFBInstallationsSubsystem::LoadPersistedRecord()
{
	if (bLoadedPersisted)
	{
		return;
	}

	const UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || App->GetActiveOptions().ProjectId.IsEmpty())
	{
		return;
	}
	bLoadedPersisted = true;

	FString StoredJson;
	if (!FEFCredentialStore::LoadForGame(
		EFBInstallationsPrivate::StoreServiceName(App->GetActiveOptions().ProjectId),
		App->GetAppName(),
		StoredJson) || StoredJson.IsEmpty())
	{
		return;
	}

	TSharedPtr<FJsonObject> Obj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(StoredJson);
	if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
	{
		return;
	}

	Obj->TryGetStringField(TEXT("fid"), Record.Fid);
	Obj->TryGetStringField(TEXT("refreshToken"), Record.RefreshToken);
	Obj->TryGetStringField(TEXT("authToken"), Record.AuthToken);
	double ExpiresUtcUnix = 0.0;
	if (Obj->TryGetNumberField(TEXT("expiresAtUtc"), ExpiresUtcUnix) && ExpiresUtcUnix > 0.0)
	{
		const double NowUtcUnix = static_cast<double>(App->GetClock()->NowUtc().ToUnixTimestamp());
		const double Remaining = ExpiresUtcUnix - NowUtcUnix;
		Record.AuthTokenExpiresAtMonotonic = App->GetClock()->NowMonotonicSeconds() + FMath::Max(0.0, Remaining);
	}
}

void UEFBInstallationsSubsystem::PersistRecord() const
{
	const UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || App->GetActiveOptions().ProjectId.IsEmpty() || Record.Fid.IsEmpty())
	{
		return;
	}

	const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("fid"), Record.Fid);
	Obj->SetStringField(TEXT("refreshToken"), Record.RefreshToken);
	Obj->SetStringField(TEXT("authToken"), Record.AuthToken);

	const double Remaining = FMath::Max(0.0, Record.AuthTokenExpiresAtMonotonic - App->GetClock()->NowMonotonicSeconds());
	const double ExpiresUtcUnix = static_cast<double>(App->GetClock()->NowUtc().ToUnixTimestamp()) + Remaining;
	Obj->SetNumberField(TEXT("expiresAtUtc"), ExpiresUtcUnix);

	FEFCredentialStore::SaveForGame(
		EFBInstallationsPrivate::StoreServiceName(App->GetActiveOptions().ProjectId),
		App->GetAppName(),
		EFBCodecs::SerializeJsonObject(Obj));
}

void UEFBInstallationsSubsystem::DeletePersistedRecord() const
{
	const UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || App->GetActiveOptions().ProjectId.IsEmpty())
	{
		return;
	}
	FEFCredentialStore::DeleteForGame(
		EFBInstallationsPrivate::StoreServiceName(App->GetActiveOptions().ProjectId),
		App->GetAppName());
}

void UEFBInstallationsSubsystem::FlushIdWaiters(const FEFBError& Err, const FString& Fid)
{
	TArray<FOnIdResult> Waiters = MoveTemp(PendingIdWaiters);
	PendingIdWaiters.Reset();
	for (FOnIdResult& Cb : Waiters)
	{
		if (Cb) Cb(Err, Fid);
	}
}

void UEFBInstallationsSubsystem::FlushTokenWaiters(const FEFBError& Err, const FString& Token)
{
	TArray<FOnTokenResult> Waiters = MoveTemp(PendingTokenWaiters);
	PendingTokenWaiters.Reset();
	for (FOnTokenResult& Cb : Waiters)
	{
		if (Cb) Cb(Err, Token);
	}
}

bool UEFBInstallationsSubsystem::UsesNativeInstallation() const
{
#if PLATFORM_ANDROID || PLATFORM_IOS
	const UEFBAppSubsystem* App = GetAppSubsystem();
	return !Backend && App && App->GetActiveBackend() == EEFBActiveBackend::Native;
#else
	return false;
#endif
}

void UEFBInstallationsSubsystem::ReadNativeInstallation(bool bReadToken, bool bForceRefresh, FOnIdResult OnDone)
{
	// Do not create a parallel REST installation if this app omitted the native service.
	const auto Fail = [OnDone](const FEFBError& Err) { if (OnDone) OnDone(Err, FString()); };
	if (bNativeDeleteInFlight)
	{
		DeferError(FEFBError::Cancelled(EEFBService::Installations), Fail);
		return;
	}
#if WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_INSTALLATIONS && (PLATFORM_ANDROID || PLATFORM_IOS)
	try
	{
		if (auto* Native = FEFBAppRegistry::Get().GetInstallations(GetAppSubsystem()->GetAppName()))
		{
			const auto Future = bReadToken ? Native->GetToken(bForceRefresh) : Native->GetId();
			const TWeakObjectPtr<UEFBInstallationsSubsystem> WeakThis(this);
			EFBFutureBridge::Bind<std::string, FString>(Future, GetServiceCore(), EEFBService::Installations, false,
				[](const std::string& Value) { return EFBFutureBridge::FromStdString(Value); },
				[WeakThis, Generation = OperationGeneration, OnDone](const FEFBError& Error, const FString& Value)
				{
					if (!OnDone) return;
					if (!WeakThis.IsValid() || WeakThis->OperationGeneration != Generation)
						OnDone(FEFBError::Cancelled(EEFBService::Installations), FString());
					else if (Error.IsOk() && Value.IsEmpty())
						OnDone(FEFBError::Make(EEFBService::Installations, EFBResultCodes::Internal, TEXT("Empty installation response.")), FString());
					else
						OnDone(Error, Error.IsOk() ? Value : FString());
				}, 30.f);
			return;
		}
	}
	catch (const std::exception&) {} // Never include SDK exception text containing installation data.
#endif
	DeferError(FEFBError::NotAvailable(EEFBService::Installations, TEXT("Native Installations unavailable.")), Fail);
}

void UEFBInstallationsSubsystem::DeleteNativeInstallation(FOnSimpleResult OnDone)
{
	if (bNativeDeleteInFlight)
	{
		DeferError(FEFBError::Cancelled(EEFBService::Installations), MoveTemp(OnDone));
		return;
	}
#if WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_INSTALLATIONS && (PLATFORM_ANDROID || PLATFORM_IOS)
	try
	{
		if (auto* Native = FEFBAppRegistry::Get().GetInstallations(GetAppSubsystem()->GetAppName()))
		{
			const TWeakObjectPtr<UEFBInstallationsSubsystem> WeakThis(this);
			bNativeDeleteInFlight = true;
			++OperationGeneration;
			EFBFutureBridge::BindVoid(Native->Delete(), GetServiceCore(), EEFBService::Installations, true,
				[WeakThis, OnDone](const FEFBError& Error)
				{
					if (WeakThis.IsValid()) WeakThis->bNativeDeleteInFlight = false;
					if (OnDone) OnDone(Error);
				}, 30.f);
			return;
		}
	}
	catch (const std::exception&) { bNativeDeleteInFlight = false; }
#endif
	DeferError(FEFBError::NotAvailable(EEFBService::Installations, TEXT("Native Installations unavailable.")), MoveTemp(OnDone));
}

void UEFBInstallationsSubsystem::GetInstallationId(FOnIdResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Installations), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }
	TWeakObjectPtr<UEFBInstallationsSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Installations,
		[WeakThis, OnDone]()
		{
			if (UEFBInstallationsSubsystem* Self = WeakThis.Get()) Self->GetInstallationId(OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Installations), FString());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }))
	{
		return;
	}

	if (UsesNativeInstallation())
	{
		ReadNativeInstallation(false, false, MoveTemp(OnDone));
		return;
	}
	LoadPersistedRecord();
	if (!Record.Fid.IsEmpty() && !Record.RefreshToken.IsEmpty())
	{
		const FString CachedFid = Record.Fid;
		DeferError(FEFBError::Ok(EEFBService::Installations), [WeakThis, Generation = OperationGeneration, CachedFid, OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable
		{
			if (!OnDone) return;
			if (!WeakThis.IsValid() || WeakThis->OperationGeneration != Generation)
				OnDone(FEFBError::Cancelled(EEFBService::Installations), FString());
			else
				OnDone(E, E.IsOk() ? CachedFid : FString());
		});
		return;
	}

	PendingIdWaiters.Add(MoveTemp(OnDone));
	if (!bRegistrationInFlight)
	{
		StartRegister(false);
	}
}

void UEFBInstallationsSubsystem::GetInstallationToken(bool bForceRefresh, FOnTokenResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Installations), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }
	TWeakObjectPtr<UEFBInstallationsSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Installations,
		[WeakThis, bForceRefresh, OnDone]()
		{
			if (UEFBInstallationsSubsystem* Self = WeakThis.Get()) Self->GetInstallationToken(bForceRefresh, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Installations), FString());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }))
	{
		return;
	}

	if (UsesNativeInstallation())
	{
		ReadNativeInstallation(true, bForceRefresh, MoveTemp(OnDone));
		return;
	}
	LoadPersistedRecord();
	const double NowMono = App->GetClock()->NowMonotonicSeconds();
	if (!bForceRefresh && !Record.Fid.IsEmpty() && !Record.AuthToken.IsEmpty()
		&& NowMono < (Record.AuthTokenExpiresAtMonotonic - EFBInstallationsPrivate::TokenRefreshMarginSeconds))
	{
		const FString CachedToken = Record.AuthToken;
		DeferError(FEFBError::Ok(EEFBService::Installations), [WeakThis, Generation = OperationGeneration, CachedToken, OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable
		{
			if (!OnDone) return;
			if (!WeakThis.IsValid() || WeakThis->OperationGeneration != Generation)
				OnDone(FEFBError::Cancelled(EEFBService::Installations), FString());
			else
				OnDone(E, E.IsOk() ? CachedToken : FString());
		});
		return;
	}

	PendingTokenWaiters.Add(MoveTemp(OnDone));
	if (Record.Fid.IsEmpty() || Record.RefreshToken.IsEmpty())
	{
		if (!bRegistrationInFlight)
		{
			StartRegister(true);
		}
		return;
	}

	if (!bTokenRefreshInFlight)
	{
		StartGenerateToken(/*bAllowReRegisterOnAuthFailure=*/true);
	}
}

void UEFBInstallationsSubsystem::GetInstallationIdAndToken(
	bool bForceRefresh,
	TFunction<void(const FEFBError&, const FString& Fid, const FString& Token)> OnDone)
{
	TWeakObjectPtr<UEFBInstallationsSubsystem> WeakObj(this);
	GetInstallationToken(bForceRefresh, [WeakObj, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FString& Token) mutable
	{
		UEFBInstallationsSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore || !Self->ServiceCore->IsAlive())
		{
			if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Installations), FString(), FString());
			return;
		}
		if (!Err.IsOk())
		{
			if (OnDone) OnDone(Err, FString(), FString());
			return;
		}
		if (Self->UsesNativeInstallation())
		{
			Self->GetInstallationId([OnDone = MoveTemp(OnDone), Token](const FEFBError& IdError, const FString& Fid)
			{
				if (OnDone) OnDone(IdError, Fid, IdError.IsOk() ? Token : FString());
			});
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Installations), Self->Record.Fid, Token);
	});
}

void UEFBInstallationsSubsystem::StartRegister(bool bAlsoNeedToken)
{
	(void)bAlsoNeedToken;
	TSharedPtr<IEFBInstallationsBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		FlushIdWaiters(FEFBError::NotConfigured(EEFBService::Installations), FString());
		FlushTokenWaiters(FEFBError::NotConfigured(EEFBService::Installations), FString());
		return;
	}

	bRegistrationInFlight = true;
	const int64 ExpectedGen = OperationGeneration;
	const FString ProposedFid = EFBRestEndpoints::GenerateInstallationFid();
	TWeakObjectPtr<UEFBInstallationsSubsystem> WeakObj(this);
	BE->RegisterInstallation(ProposedFid, [WeakObj, ExpectedGen](const FEFBError& Err, const FEFBInstallationRecord& NewRec)
	{
		UEFBInstallationsSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->OperationGeneration != ExpectedGen)
		{
			return; // Installation was deleted/reset while registration was in flight
		}
		Self->bRegistrationInFlight = false;
		if (!Err.IsOk())
		{
			Self->FlushIdWaiters(Err, FString());
			Self->FlushTokenWaiters(Err, FString());
			return;
		}
		Self->Record = NewRec;
		Self->PersistRecord();
		Self->FlushIdWaiters(FEFBError::Ok(EEFBService::Installations), Self->Record.Fid);
		if (!Self->Record.AuthToken.IsEmpty())
		{
			Self->FlushTokenWaiters(FEFBError::Ok(EEFBService::Installations), Self->Record.AuthToken);
		}
		else if (Self->PendingTokenWaiters.Num() > 0)
		{
			Self->StartGenerateToken(/*bAllowReRegisterOnAuthFailure=*/false);
		}
	});
}

void UEFBInstallationsSubsystem::StartGenerateToken(bool bAllowReRegisterOnAuthFailure)
{
	TSharedPtr<IEFBInstallationsBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		FlushTokenWaiters(FEFBError::NotConfigured(EEFBService::Installations), FString());
		return;
	}

	bTokenRefreshInFlight = true;
	const int64 ExpectedGen = OperationGeneration;
	TWeakObjectPtr<UEFBInstallationsSubsystem> WeakObj(this);
	BE->GenerateAuthToken(Record.Fid, Record.RefreshToken, [WeakObj, ExpectedGen, bAllowReRegisterOnAuthFailure](const FEFBError& Err, const FString& Token, int64 ExpiresInSec)
	{
		UEFBInstallationsSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->OperationGeneration != ExpectedGen)
		{
			return; // Installation was deleted/reset while token generation was in flight
		}
		Self->bTokenRefreshInFlight = false;
		if (!Err.IsOk())
		{
			// On 401/404, re-register a fresh installation automatically (§7.3)
			if (bAllowReRegisterOnAuthFailure && (Err.HttpStatus == 401 || Err.HttpStatus == 404
				|| Err.HasCode(EFBResultCodes::Unauthenticated) || Err.HasCode(EFBResultCodes::NotFound)))
			{
				Self->Record = FEFBInstallationRecord();
				Self->DeletePersistedRecord();
				Self->StartRegister(true);
				return;
			}
			Self->FlushTokenWaiters(Err, FString());
			return;
		}

		const UEFBAppSubsystem* App = Self->GetAppSubsystem();
		const double NowMono = App ? App->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();
		Self->Record.AuthToken = Token;
		Self->Record.AuthTokenExpiresAtMonotonic = NowMono + static_cast<double>(FMath::Max<int64>(60, ExpiresInSec));
		Self->PersistRecord();
		Self->FlushTokenWaiters(FEFBError::Ok(EEFBService::Installations), Token);
	});
}

void UEFBInstallationsSubsystem::DeleteInstallation(FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Installations), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBInstallationsSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Installations,
		[WeakThis, OnDone]()
		{
			if (UEFBInstallationsSubsystem* Self = WeakThis.Get()) Self->DeleteInstallation(OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Installations));
		}, OnDone))
	{
		return;
	}

	if (UsesNativeInstallation())
	{
		DeleteNativeInstallation(MoveTemp(OnDone));
		return;
	}
	LoadPersistedRecord();

	// Bump generation and cancel in-flight register/token ops so stale replies cannot resurrect a deleted FID.
	++OperationGeneration;
	bRegistrationInFlight = false;
	bTokenRefreshInFlight = false;
	FlushIdWaiters(FEFBError::Cancelled(EEFBService::Installations), FString());
	FlushTokenWaiters(FEFBError::Cancelled(EEFBService::Installations), FString());

	if (Record.Fid.IsEmpty() || Record.RefreshToken.IsEmpty())
	{
		DeletePersistedRecord();
		Record = FEFBInstallationRecord();
		DeferError(FEFBError::Ok(EEFBService::Installations), MoveTemp(OnDone));
		return;
	}

	TSharedPtr<IEFBInstallationsBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Installations), MoveTemp(OnDone));
		return;
	}

	const FString Fid = Record.Fid;
	const FString Refresh = Record.RefreshToken;
	const int64 DeleteGen = OperationGeneration;
	BE->DeleteInstallation(Fid, Refresh, [WeakThis, DeleteGen, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable
	{
		UEFBInstallationsSubsystem* Self = WeakThis.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Err.IsOk() || Err.HasCode(EFBResultCodes::NotFound) || Err.HttpStatus == 404)
		{
			if (Self->OperationGeneration == DeleteGen)
			{
				Self->Record = FEFBInstallationRecord();
				Self->DeletePersistedRecord();
			}
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::Installations));
			return;
		}
		if (OnDone) OnDone(Err);
	});
}
