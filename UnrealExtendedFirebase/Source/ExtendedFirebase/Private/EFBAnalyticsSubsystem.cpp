// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBAnalyticsSubsystem.h"

#include "Analytics/EFAnalyticsSubsystem.h"
#include "Analytics/EFAnalyticsSettings.h"
#include "Analytics/EFBMobileAnalytics.h"
#include "EFBAnalyticsSinkSubsystem.h"
#include "EFBAppSubsystem.h"
#include "Engine/GameInstance.h"
#include "Subsystems/EFSubsystems.h"

UEFBAnalyticsSubsystem* UEFBAnalyticsSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBAnalyticsSubsystem>(WorldContextObject);
}

void UEFBAnalyticsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();
	Collection.InitializeDependency<UEFAnalyticsSubsystem>();
}

void UEFBAnalyticsSubsystem::Deinitialize()
{
	Super::Deinitialize();
}

TSharedPtr<FEFBMobileAnalyticsSink> UEFBAnalyticsSubsystem::GetMobileSink() const
{
	const UGameInstance* GI = GetGameInstance();
	const UEFBAnalyticsSinkSubsystem* Destination = GI ? GI->GetSubsystem<UEFBAnalyticsSinkSubsystem>() : nullptr;
	return Destination ? Destination->MobileSink : nullptr;
}

bool UEFBAnalyticsSubsystem::IsCollectionAllowed() const
{
	if (!bCollectionEnabled)
	{
		return false;
	}
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const UEFAnalyticsSubsystem* FoundationAnalytics = GI->GetSubsystem<UEFAnalyticsSubsystem>())
		{
#if PLATFORM_ANDROID || PLATFORM_IOS
			const auto Mobile = GetMobileSink();
			const auto* App = GetAppSubsystem();
			if (!Mobile || !App || !App->IsReady() || App->GetActiveBackend() != EEFBActiveBackend::Native ||
				App->IsEmulatorActive() || !UEFBSettings::Get()->bSendAnalyticsEvents || !bAnalyticsStorageGranted ||
				UEFAnalyticsSettings::Get()->DisabledSinks.Contains(TEXT("Firebase"))) return false;
			for (const auto& Registered : FoundationAnalytics->GetSinks())
			{
				if (&Registered.Get() == Mobile.Get()) return FoundationAnalytics->IsCollecting();
			}
			return false;
#else
			return FoundationAnalytics->IsCollecting();
#endif
		}
	}
	return false;
}

void UEFBAnalyticsSubsystem::LogEvent(const FString& EventName, const TMap<FString, FString>& Parameters, FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	if (!IsCollectionAllowed())
	{
		DeferError(FEFBError::NotAvailable(EEFBService::Analytics, TEXT("Analytics collection is disabled or awaiting consent.")), MoveTemp(OnDone));
		return;
	}
	if (EventName.TrimStartAndEnd().IsEmpty())
	{
		DeferError(FEFBError::InvalidArgument(EEFBService::Analytics, TEXT("EventName cannot be empty.")), MoveTemp(OnDone));
		return;
	}

#if PLATFORM_ANDROID || PLATFORM_IOS
	const auto Mobile = GetMobileSink();
	if (Mobile && Mobile->Sync())
	{
		Mobile->LogEvent(EventName, Parameters);
		DeferError(FEFBError::Ok(EEFBService::Analytics), MoveTemp(OnDone));
		return;
	}
#else
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEFAnalyticsSubsystem* FoundationAnalytics = GI->GetSubsystem<UEFAnalyticsSubsystem>())
		{
			FoundationAnalytics->RecordEvent(EventName, Parameters);
			DeferError(FEFBError::Ok(EEFBService::Analytics), MoveTemp(OnDone));
			return;
		}
	}
#endif
	DeferError(FEFBError::NotAvailable(EEFBService::Analytics, TEXT("Foundation analytics subsystem unavailable.")), MoveTemp(OnDone));
}

void UEFBAnalyticsSubsystem::SetUserProperty(const FString& Name, const FString& Value, FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	if (!IsCollectionAllowed())
	{
		DeferError(FEFBError::NotAvailable(EEFBService::Analytics, TEXT("Analytics collection is disabled or awaiting consent.")), MoveTemp(OnDone));
		return;
	}
#if PLATFORM_ANDROID || PLATFORM_IOS
	const auto Mobile = GetMobileSink();
	if (!Mobile || !Mobile->Sync() || !Mobile->SetProperty(Name, Value))
	{
		DeferError(FEFBError::InvalidArgument(EEFBService::Analytics, TEXT("Invalid property name or property limit reached.")), MoveTemp(OnDone));
		return;
	}
#else
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEFBAnalyticsSinkSubsystem* SinkSub = GI->GetSubsystem<UEFBAnalyticsSinkSubsystem>())
		{
			SinkSub->SetCustomUserProperty(Name, Value);
		}
	}
#endif
	DeferError(FEFBError::Ok(EEFBService::Analytics), MoveTemp(OnDone));
}

void UEFBAnalyticsSubsystem::SetUserId(const FString& UserId, FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	if (!IsCollectionAllowed())
	{
		DeferError(FEFBError::NotAvailable(EEFBService::Analytics, TEXT("Analytics collection is disabled or awaiting consent.")), MoveTemp(OnDone));
		return;
	}
#if PLATFORM_ANDROID || PLATFORM_IOS
	if (UserId.Len() > 256)
	{
		DeferError(FEFBError::InvalidArgument(EEFBService::Analytics, TEXT("Analytics user ID exceeds 256 characters.")), MoveTemp(OnDone));
		return;
	}
	const auto Mobile = GetMobileSink();
	if (!Mobile || !Mobile->Sync())
	{
		DeferError(FEFBError::NotAvailable(EEFBService::Analytics, TEXT("Analytics destination unavailable.")), MoveTemp(OnDone));
		return;
	}
	Mobile->SetUserId(UserId);
#else
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEFAnalyticsSubsystem* FoundationAnalytics = GI->GetSubsystem<UEFAnalyticsSubsystem>())
		{
			FoundationAnalytics->SetUserId(UserId);
		}
	}
#endif
	DeferError(FEFBError::Ok(EEFBService::Analytics), MoveTemp(OnDone));
}

void UEFBAnalyticsSubsystem::SetConsent(bool bAdStorage, bool bAnalyticsStorage, bool bAdUserData, bool bAdPersonalization)
{
	if (!IsInGameThread()) return;
	bAdStorageGranted = bAdStorage;
	bAnalyticsStorageGranted = bAnalyticsStorage;
	bAdUserDataGranted = bAdUserData;
	bAdPersonalizationGranted = bAdPersonalization;

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEFBAnalyticsSinkSubsystem* SinkSub = GI->GetSubsystem<UEFBAnalyticsSinkSubsystem>())
		{
			SinkSub->SyncConsentState();
		}
	}
}

void UEFBAnalyticsSubsystem::SetAnalyticsCollectionEnabled(bool bEnabled)
{
	if (!IsInGameThread()) return;
	bCollectionEnabled = bEnabled;
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEFBAnalyticsSinkSubsystem* SinkSub = GI->GetSubsystem<UEFBAnalyticsSinkSubsystem>())
		{
			SinkSub->SyncConsentState();
		}
	}
}

void UEFBAnalyticsSubsystem::ResetAnalyticsData(FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
#if PLATFORM_ANDROID || PLATFORM_IOS
	// Erasure remains available after consent has been withdrawn.
	const auto Mobile = GetMobileSink();
	if (!Mobile)
	{
		DeferError(FEFBError::NotAvailable(EEFBService::Analytics, TEXT("Native Analytics unavailable.")), MoveTemp(OnDone));
		return;
	}
	Mobile->Reset();
#else
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEFBAnalyticsSinkSubsystem* SinkSub = GI->GetSubsystem<UEFBAnalyticsSinkSubsystem>())
		{
			SinkSub->ResetDesktopClientIdentity();
		}
	}
#endif
	DeferError(FEFBError::Ok(EEFBService::Analytics), MoveTemp(OnDone));
}

void UEFBAnalyticsSubsystem::GetAppInstanceId(FOnIdResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;
#if PLATFORM_ANDROID || PLATFORM_IOS
	const auto Mobile = GetMobileSink();
	if (Mobile)
	{
		Mobile->GetId(GetServiceCore(), MoveTemp(OnDone));
		return;
	}
	DeferError(FEFBError::NotAvailable(EEFBService::Analytics, TEXT("Native Analytics unavailable or consent withheld.")),
		[OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, FString()); });
#else
	const FString ClientId = GetDesktopClientId();
	if (ClientId.IsEmpty())
	{
		DeferError(FEFBError::NotAvailable(EEFBService::Analytics, TEXT("No Firebase Analytics client or app instance id active.")),
			[OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, FString()); });
		return;
	}
	DeferError(FEFBError::Ok(EEFBService::Analytics),
		[ClientId, OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, ClientId); });
#endif
}

FString UEFBAnalyticsSubsystem::GetDesktopClientId() const
{
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const UEFBAnalyticsSinkSubsystem* SinkSub = GI->GetSubsystem<UEFBAnalyticsSinkSubsystem>())
		{
			return SinkSub->GetDesktopClientId();
		}
	}
	return FString();
}
