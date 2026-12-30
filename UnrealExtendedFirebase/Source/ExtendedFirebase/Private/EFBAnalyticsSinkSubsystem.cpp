// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBAnalyticsSinkSubsystem.h"

#include "Analytics/EFAnalyticsSubsystem.h"
#include "Analytics/EFAnalyticsSettings.h"
#include "Analytics/EFBGa4MeasurementClient.h"
#include "Analytics/EFBMobileAnalytics.h"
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
			App->OnAppReady.AddWeakLambda(this, [this]()
			{
				if (!Sink.IsValid()) TryInstallFromSettings();
			});
			if (App->IsReady())
			{
				TryInstallFromSettings();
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
	if (MobileConsentTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(MobileConsentTicker);
		MobileConsentTicker.Reset();
	}
	if (MobileSink) MobileSink->Shutdown();
	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		App->OnAppReady.RemoveAll(this);
		if (SignOutDelegateHandle.IsValid())
		{
			App->OnBeforeSignOut.Remove(SignOutDelegateHandle);
			SignOutDelegateHandle.Reset();
		}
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
				for (const auto& Registered : FoundationAnalytics->GetSinks())
				{
					if (&Registered.Get() == Sink.Get())
					{
						FoundationAnalytics->RemoveSink(TEXT("Firebase"));
						break;
					}
				}
			}
		}
	}
	Sink.Reset();
	MobileSink.Reset();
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
#if PLATFORM_ANDROID || PLATFORM_IOS
	// The mobile app stream requires the SDK. Never fall through to a desktop web stream.
	UGameInstance* GI = GetGameInstance();
	UEFAnalyticsSubsystem* Foundation = GI ? GI->GetSubsystem<UEFAnalyticsSubsystem>() : nullptr;
	if (!Foundation || App->GetActiveBackend() != EEFBActiveBackend::Native || App->IsEmulatorActive() ||
		App->GetAppName() != TEXT("[DEFAULT]") || UEFAnalyticsSettings::Get()->DisabledSinks.Contains(TEXT("Firebase")))
	{
		return;
	}
	TWeakObjectPtr<UEFBAnalyticsSubsystem> Analytics = GI->GetSubsystem<UEFBAnalyticsSubsystem>();
	MobileSink = FEFBMobileAnalyticsSink::Create([Analytics]()
	{
		if (const auto* Service = Analytics.Get(); Service && Service->IsCollectionAllowed())
		{
			return FEFBMobileConsent{true, Service->bAdStorageGranted, Service->IsAdUserDataGranted(),
				Service->IsAdPersonalizationGranted()};
		}
		return FEFBMobileConsent{};
	});
	if (!MobileSink) return;
	SignOutDelegateHandle = App->OnBeforeSignOut.AddWeakLambda(this, [this](bool)
	{
		if (MobileSink) MobileSink->ClearUser();
	});
	Sink = MobileSink;
	Foundation->AddSink(Sink.ToSharedRef());
	SyncConsentState();
	// Changing project settings or replacing a sink does not broadcast OnConsentChanged.
	// Recheck even during idle periods, when the SDK can still log automatic events.
	MobileConsentTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		SyncConsentState();
		return MobileSink.IsValid();
	}), 1.f);
#else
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
#endif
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
	if (MobileSink)
	{
		MobileSink->Sync();
		return;
	}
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
	if (MobileSink && MobileSink->Sync()) MobileSink->SetProperty(Key, Value);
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
