// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBAnalyticsSinkSubsystem.h"

#include "Analytics/EFAnalyticsSubsystem.h"
#include "Analytics/EFBGa4MeasurementClient.h"
#include "EFBAnalyticsSubsystem.h"
#include "EFBAppSubsystem.h"
#include "EFBSettings.h"
#include "Engine/GameInstance.h"
#include "Subsystems/EFSubsystems.h"

namespace
{
	/** IEFAnalyticsSink adapter forwarding Foundation events to FEFBGa4MeasurementClient (§8.9, §10.3). */
	class FEFBAnalyticsSink final : public IEFAnalyticsSink
	{
	public:
		explicit FEFBAnalyticsSink(TSharedRef<FEFBGa4MeasurementClient> InClient)
			: Client(MoveTemp(InClient))
		{
		}

		virtual FName GetSinkName() const override { return TEXT("Firebase"); }
		virtual bool IsReady() const override { return Client->HasDestination(); }

		virtual void SendEvents(const TArray<FEFAnalyticsEvent>& Events) override
		{
			Client->EnqueueEvents(Events);
		}

		virtual void Flush(bool bShuttingDown) override
		{
			Client->Flush(bShuttingDown);
		}

		virtual void DiscardPending() override
		{
			Client->DiscardPending();
		}

		virtual FString DescribeStatus() const override
		{
			return Client->DescribeStatus();
		}

	private:
		TSharedRef<FEFBGa4MeasurementClient> Client;
	};
}

UEFBAnalyticsSinkSubsystem* UEFBAnalyticsSinkSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBAnalyticsSinkSubsystem>(WorldContextObject);
}

void UEFBAnalyticsSinkSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();
	Collection.InitializeDependency<UEFAnalyticsSubsystem>();
	Collection.InitializeDependency<UEFBAnalyticsSubsystem>();

	const UEFBSettings* Settings = UEFBSettings::Get();
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (App)
	{
		BackgroundDelegateHandle = App->OnWillEnterBackground.AddUObject(this, &UEFBAnalyticsSinkSubsystem::HandleWillEnterBackground);
		if (Settings && Settings->bSendAnalyticsEvents)
		{
			if (App->IsReady())
			{
				TryInstallFromSettings();
			}
			else
			{
				TWeakObjectPtr<UEFBAnalyticsSinkSubsystem> WeakThis(this);
				App->WhenReady([WeakThis](const FEFBError& ReadyErr)
				{
					if (ReadyErr.IsOk())
					{
						if (UEFBAnalyticsSinkSubsystem* Self = WeakThis.Get())
						{
							if (!Self->Sink.IsValid())
							{
								Self->TryInstallFromSettings();
							}
						}
					}
				});
			}
		}
	}

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEFAnalyticsSubsystem* FoundationAnalytics = GI->GetSubsystem<UEFAnalyticsSubsystem>())
		{
			// Apply loaded consent state once, then bind dynamic delegate for future changes (§8.9)
			SyncConsentState();
			FoundationAnalytics->OnConsentChanged.AddDynamic(this, &UEFBAnalyticsSinkSubsystem::HandleConsentChanged);
			bConsentDelegateBound = true;
		}
	}
}

void UEFBAnalyticsSinkSubsystem::Deinitialize()
{
	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		if (BackgroundDelegateHandle.IsValid())
		{
			App->OnWillEnterBackground.Remove(BackgroundDelegateHandle);
			BackgroundDelegateHandle.Reset();
		}
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UEFAnalyticsSubsystem* FoundationAnalytics = GI->GetSubsystem<UEFAnalyticsSubsystem>())
		{
			if (bConsentDelegateBound)
			{
				FoundationAnalytics->OnConsentChanged.RemoveDynamic(this, &UEFBAnalyticsSinkSubsystem::HandleConsentChanged);
				bConsentDelegateBound = false;
			}
			if (Sink.IsValid())
			{
				Sink->Flush(/*bShuttingDown=*/true);
				FoundationAnalytics->RemoveSink(TEXT("Firebase"));
			}
		}
	}
	Sink.Reset();
	Ga4Client.Reset();
	Super::Deinitialize();
}

void UEFBAnalyticsSinkSubsystem::TryInstallFromSettings()
{
	const UEFBSettings* Settings = UEFBSettings::Get();
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!Settings || !Settings->bSendAnalyticsEvents || !App || !App->IsReady())
	{
		return;
	}
	const FString MeasurementId = !Settings->Ga4MeasurementId.IsEmpty()
		? Settings->Ga4MeasurementId
		: App->GetActiveOptions().MeasurementId;
	InstallDesktopGa4Sink(
		MeasurementId,
		Settings->Ga4ProxyUrl,
		Settings->bGa4UseEuEndpoint,
		Settings->bGa4ValidateInDevelopment,
		Settings->AnalyticsMaxHeldEvents,
		FString());
}

void UEFBAnalyticsSinkSubsystem::HandleWillEnterBackground()
{
	if (Ga4Client.IsValid())
	{
		Ga4Client->Flush(/*bShuttingDown=*/false);
	}
}

void UEFBAnalyticsSinkSubsystem::InstallDesktopGa4Sink(
	const FString& MeasurementId,
	const FString& ProxyUrl,
	bool bUseEu,
	bool bValidateInDev,
	int32 MaxHeld,
	const FString& DevSecretOverride)
{
	UEFBAppSubsystem* App = GetAppSubsystem();
	UGameInstance* GI = GetGameInstance();
	UEFAnalyticsSubsystem* FoundationAnalytics = GI ? GI->GetSubsystem<UEFAnalyticsSubsystem>() : nullptr;
	if (!App || !FoundationAnalytics)
	{
		return;
	}

	FEFBGa4Config Cfg;
	Cfg.ProjectId = App->GetActiveOptions().ProjectId;
	Cfg.AppName = App->GetAppName();
	Cfg.MeasurementId = MeasurementId;
	Cfg.ProxyUrl = ProxyUrl;
	Cfg.bUseEuEndpoint = bUseEu;
	Cfg.bValidateInDev = bValidateInDev;
	Cfg.MaxHeldEvents = FMath::Max(1, MaxHeld);
	Cfg.LanguageCode = App->GetEffectiveLanguageCode();

	TSharedRef<FEFBGa4MeasurementClient> Client = MakeShared<FEFBGa4MeasurementClient>(Cfg, App->GetRestClient(), App->GetServerClock());
	if (!DevSecretOverride.IsEmpty())
	{
		Client->SetDevSecretOverrideForTesting(DevSecretOverride);
	}
	Client->SetSessionStartUtc(FoundationAnalytics->GetSessionStartUtc());

	// Only register sink when there is a valid destination (§8.9)
	if (!Client->HasDestination())
	{
		return;
	}

	Ga4Client = Client;
	Sink = MakeShared<FEFBAnalyticsSink>(Client);
	FoundationAnalytics->AddSink(Sink.ToSharedRef());
	SyncConsentState();
}

void UEFBAnalyticsSinkSubsystem::ConfigureDesktopSinkForTesting(
	const FString& MeasurementId,
	const FString& ProxyUrl,
	const FString& DevSecretOverride,
	bool bValidateInDev)
{
	if (Sink.IsValid())
	{
		Sink->DiscardPending();
	}
	InstallDesktopGa4Sink(MeasurementId, ProxyUrl, false, bValidateInDev, 1000, DevSecretOverride);
}

void UEFBAnalyticsSinkSubsystem::HandleConsentChanged(EEFAnalyticsConsent NewConsent)
{
	if (NewConsent == EEFAnalyticsConsent::Denied && Ga4Client.IsValid())
	{
		Ga4Client->DiscardPending();
	}
	SyncConsentState();
}

void UEFBAnalyticsSinkSubsystem::SyncConsentState()
{
	UGameInstance* GI = GetGameInstance();
	const UEFAnalyticsSubsystem* FoundationAnalytics = GI ? GI->GetSubsystem<UEFAnalyticsSubsystem>() : nullptr;
	const UEFBAnalyticsSubsystem* FirebaseAnalytics = GI ? GI->GetSubsystem<UEFBAnalyticsSubsystem>() : nullptr;

	const bool bCollecting = FoundationAnalytics && FoundationAnalytics->IsCollecting()
		&& (!FirebaseAnalytics || FirebaseAnalytics->IsCollectionAllowed());
	const bool bAdUserData = bCollecting && FirebaseAnalytics && FirebaseAnalytics->IsAdUserDataGranted();
	const bool bAdPers = bCollecting && FirebaseAnalytics && FirebaseAnalytics->IsAdPersonalizationGranted();

	if (Ga4Client.IsValid())
	{
		Ga4Client->SetConsentFlags(bCollecting, bAdUserData, bAdPers);
		if (FoundationAnalytics && FoundationAnalytics->GetConsent() == EEFAnalyticsConsent::Denied)
		{
			Ga4Client->DiscardPending();
		}
	}
}

void UEFBAnalyticsSinkSubsystem::SetCustomUserProperty(const FString& Key, const FString& Value)
{
	if (Ga4Client.IsValid())
	{
		Ga4Client->SetUserProperty(Key, Value);
	}
}

void UEFBAnalyticsSinkSubsystem::ResetDesktopClientIdentity()
{
	if (Ga4Client.IsValid())
	{
		Ga4Client->ResetClientIdentity();
	}
}

FString UEFBAnalyticsSinkSubsystem::GetDesktopClientId() const
{
	return Ga4Client.IsValid() ? Ga4Client->GetClientId() : FString();
}

FString UEFBAnalyticsSinkSubsystem::DescribeSinkStatus() const
{
	return Sink.IsValid() ? Sink->DescribeStatus() : TEXT("inactive");
}
