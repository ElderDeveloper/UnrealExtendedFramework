// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBAnalyticsSubsystem.h"

#include "Analytics/EFAnalyticsSubsystem.h"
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
			return FoundationAnalytics->IsCollecting();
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

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEFAnalyticsSubsystem* FoundationAnalytics = GI->GetSubsystem<UEFAnalyticsSubsystem>())
		{
			FoundationAnalytics->RecordEvent(EventName, Parameters);
			DeferError(FEFBError::Ok(EEFBService::Analytics), MoveTemp(OnDone));
			return;
		}
	}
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
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEFBAnalyticsSinkSubsystem* SinkSub = GI->GetSubsystem<UEFBAnalyticsSinkSubsystem>())
		{
			SinkSub->SetCustomUserProperty(Name, Value);
		}
	}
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
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEFAnalyticsSubsystem* FoundationAnalytics = GI->GetSubsystem<UEFAnalyticsSubsystem>())
		{
			FoundationAnalytics->SetUserId(UserId);
		}
	}
	DeferError(FEFBError::Ok(EEFBService::Analytics), MoveTemp(OnDone));
}

void UEFBAnalyticsSubsystem::SetConsent(bool bAdStorage, bool bAnalyticsStorage, bool bAdUserData, bool bAdPersonalization)
{
	(void)bAdStorage;
	(void)bAnalyticsStorage;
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
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEFBAnalyticsSinkSubsystem* SinkSub = GI->GetSubsystem<UEFBAnalyticsSinkSubsystem>())
		{
			SinkSub->ResetDesktopClientIdentity();
		}
	}
	DeferError(FEFBError::Ok(EEFBService::Analytics), MoveTemp(OnDone));
}

void UEFBAnalyticsSubsystem::GetAppInstanceId(FOnIdResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;
	const FString ClientId = GetDesktopClientId();
	if (ClientId.IsEmpty())
	{
		DeferError(FEFBError::NotAvailable(EEFBService::Analytics, TEXT("No Firebase Analytics client or app instance id active.")),
			[OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, FString()); });
		return;
	}
	DeferError(FEFBError::Ok(EEFBService::Analytics),
		[ClientId, OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, ClientId); });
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
