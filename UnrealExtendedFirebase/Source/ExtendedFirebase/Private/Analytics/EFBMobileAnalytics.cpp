// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Analytics/EFBMobileAnalytics.h"
#include "Analytics/EFBGa4MeasurementClient.h"
#include "EFBServiceCore.h"
#include "EFBSettings.h"

// Share the desktop client's field classification without constructing a web stream client.
namespace EFBGa4Private
{
	bool IsFoundationGlobalAttr(const FString& Key);
	bool TryParseNumeric(const FString& Text, bool& bOutIsInt, int64& OutInt, double& OutDouble);
}

#if (PLATFORM_ANDROID || PLATFORM_IOS) && WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_ANALYTICS
#include "Native/EFBThirdPartyIncludes.h"
#include "Native/EFBFutureBridge.h"
#include <vector>

namespace
{
	// The C++ Analytics API is process-global and accepts only the default App.
	bool bAnalyticsInUse = false;

	class FEFBAnalyticsSdk final : public IEFBMobileAnalytics
	{
	public:
		explicit FEFBAnalyticsSdk(firebase::App& App)
		{
			bAnalyticsInUse = true;
			firebase::analytics::Initialize(App);
			firebase::analytics::SetAnalyticsCollectionEnabled(false);
		}

		~FEFBAnalyticsSdk() override
		{
			firebase::analytics::SetAnalyticsCollectionEnabled(false);
			firebase::analytics::SetUserId(nullptr);
			firebase::analytics::Terminate();
			bAnalyticsInUse = false;
		}

		void Apply(const FEFBMobileConsent& Consent) override
		{
			namespace Analytics = firebase::analytics;
			const auto Status = [](bool bGranted)
			{
				return bGranted ? Analytics::kConsentStatusGranted : Analytics::kConsentStatusDenied;
			};
			if (!Consent.bAnalytics)
			{
				Analytics::SetAnalyticsCollectionEnabled(false);
				Analytics::SetUserId(nullptr);
			}
			// Omitted categories retain previous SDK settings across launches. Always set all four.
			Analytics::SetConsent({
				{Analytics::kConsentTypeAnalyticsStorage, Status(Consent.bAnalytics)},
				{Analytics::kConsentTypeAdStorage, Status(Consent.bAdStorage)},
				{Analytics::kConsentTypeAdUserData, Status(Consent.bAdUserData)},
				{Analytics::kConsentTypeAdPersonalization, Status(Consent.bAdPersonalization)}
			});
			if (Consent.bAnalytics) Analytics::SetAnalyticsCollectionEnabled(true);
		}

		void SetUserId(const FString& Id) override
		{
			firebase::analytics::SetUserId(Id.IsEmpty() ? nullptr : TCHAR_TO_UTF8(*Id));
		}

		void SetProperty(const FString& Key, const FString& Value) override
		{
			firebase::analytics::SetUserProperty(TCHAR_TO_UTF8(*Key), Value.IsEmpty() ? nullptr : TCHAR_TO_UTF8(*Value));
		}

		void Log(const FString& Name, const TMap<FString, FString>& Params) override
		{
			// Parameter borrows its name and may borrow the string value. Keep both stable through LogEvent.
			std::vector<std::string> Strings;
			std::vector<firebase::analytics::Parameter> Native;
			Strings.reserve(2 * Params.Num());
			Native.reserve(Params.Num());
			for (const auto& Pair : Params)
			{
				const char* Key = Strings.emplace_back(EFBFutureBridge::ToStdString(Pair.Key)).c_str();
				bool bInteger = false;
				int64 Integer = 0;
				double Decimal = 0;
				if (!EFBGa4Private::TryParseNumeric(Pair.Value, bInteger, Integer, Decimal))
				{
					const char* Text = Strings.emplace_back(EFBFutureBridge::ToStdString(Pair.Value)).c_str();
					Native.emplace_back(Key, Text);
				}
				else if (bInteger) Native.emplace_back(Key, static_cast<int64_t>(Integer));
				else Native.emplace_back(Key, Decimal);
			}
			firebase::analytics::LogEvent(TCHAR_TO_UTF8(*Name), Native);
		}

		void Reset() override { firebase::analytics::ResetAnalyticsData(); }

		void GetId(const TSharedRef<FEFBServiceCore>& Core, FOnId Callback) override
		{
			EFBFutureBridge::Bind<std::string, FString>(firebase::analytics::GetAnalyticsInstanceId(),
				Core, EEFBService::Analytics, false, EFBFutureBridge::FromStdString,
				MoveTemp(Callback), UEFBSettings::Get()->DefaultTimeoutSeconds);
		}
	};
}
#endif

TSharedPtr<FEFBMobileAnalyticsSink> FEFBMobileAnalyticsSink::Create(FReadConsent InReadConsent)
{
#if (PLATFORM_ANDROID || PLATFORM_IOS) && WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_ANALYTICS
	if (!bAnalyticsInUse)
	{
		if (firebase::App* App = firebase::App::GetInstance())
		{
			return MakeShared<FEFBMobileAnalyticsSink>(MakeUnique<FEFBAnalyticsSdk>(*App), MoveTemp(InReadConsent));
		}
	}
#endif
	return nullptr;
}

FEFBMobileAnalyticsSink::FEFBMobileAnalyticsSink(TUniquePtr<IEFBMobileAnalytics> InApi, FReadConsent InReadConsent)
	: Api(MoveTemp(InApi)), ReadConsent(MoveTemp(InReadConsent))
{
}

bool FEFBMobileAnalyticsSink::Sync()
{
	if (!Api) return false;
	FEFBMobileConsent Current = ReadConsent();
	if (!Current.bAnalytics) Current = {};
	if (!Applied.IsSet() || !(Applied.GetValue() == Current))
	{
		if (Applied.IsSet() && Applied->bAnalytics && !Current.bAnalytics) ClearUser();
		else ++Generation;
		Api->Apply(Current);
		Applied = Current;
	}
	return Current.bAnalytics;
}

void FEFBMobileAnalyticsSink::SendEvents(const TArray<FEFAnalyticsEvent>& Events)
{
	// Foundation delivers held events before its OnConsentChanged notification.
	if (!Sync() || Events.IsEmpty()) return;
	// Foundation captures the user when recording. Its batch may predate a sign-out or account change.
	for (const FEFAnalyticsEvent& Event : Events)
	{
		Api->SetUserId(Event.UserId.Len() <= 256 ? Event.UserId : FString());
		LogEvent(Event.Name, Event.Attributes, true);
	}
	Api->SetUserId(ExplicitUserId);
}

void FEFBMobileAnalyticsSink::ClearUser()
{
	++Generation;
	ExplicitUserId.Reset();
	if (Api)
	{
		Api->SetUserId(FString());
		for (const FString& Key : PropertyNames) Api->SetProperty(Key, FString());
	}
	PropertyNames.Reset();
}

void FEFBMobileAnalyticsSink::SetUserId(const FString& Id)
{
	if (!Api || !Applied.IsSet() || !Applied->bAnalytics) return;
	const FString Current = Id.Len() <= 256 ? Id : FString();
	if (Current != ExplicitUserId)
	{
		if (!ExplicitUserId.IsEmpty()) ClearUser();
		else ++Generation;
		ExplicitUserId = Current;
	}
	Api->SetUserId(ExplicitUserId);
}

bool FEFBMobileAnalyticsSink::SetProperty(const FString& Key, const FString& Value)
{
	if (!Api || !Applied.IsSet() || !Applied->bAnalytics || Key.TrimStartAndEnd().IsEmpty()) return false;
	const FString Clean = FEFBGa4MeasurementClient::SanitizeUserPropertyName(Key);
	if (Value.IsEmpty()) PropertyNames.Remove(Clean);
	else if (PropertyNames.Num() >= 25 && !PropertyNames.Contains(Clean)) return false;
	else PropertyNames.Add(Clean);
	Api->SetProperty(Clean, Value.Left(36));
	return true;
}

void FEFBMobileAnalyticsSink::LogEvent(const FString& Name, const TMap<FString, FString>& Params, bool bFromFoundation)
{
	if (!Api || !Applied.IsSet() || !Applied->bAnalytics) return;
	bool bReserved = false;
	const FString CleanName = FEFBGa4MeasurementClient::SanitizeEventName(Name, bReserved);
	TMap<FString, FString> CleanParams;
	if (bReserved) CleanParams.Add(TEXT("original_name"), Name.Left(100));
	for (const auto& Pair : Params)
	{
		if (bFromFoundation && (EFBGa4Private::IsFoundationGlobalAttr(Pair.Key) || Pair.Key == TEXT("config")))
		{
			SetProperty(Pair.Key == TEXT("config") ? FString(TEXT("configuration")) : Pair.Key, Pair.Value);
		}
		else if (CleanParams.Num() < 25)
		{
			const FString Key = FEFBGa4MeasurementClient::SanitizeParamName(Pair.Key);
			if (!CleanParams.Contains(Key)) CleanParams.Add(Key, Pair.Value.Left(100));
		}
	}
	Api->Log(CleanName, CleanParams);
}

void FEFBMobileAnalyticsSink::GetId(const TSharedRef<FEFBServiceCore>& Core, IEFBMobileAnalytics::FOnId Callback)
{
	if (!Sync())
	{
		if (Callback)
		{
			Core->DeferToNextTick(
				[Callback]() { Callback(FEFBError::NotAvailable(EEFBService::Analytics, TEXT("Analytics instance ID unavailable.")), FString()); },
				[Callback]() { Callback(FEFBError::Cancelled(EEFBService::Analytics), FString()); });
		}
		return;
	}
	const uint64 Requested = Generation;
	const TWeakPtr<FEFBMobileAnalyticsSink> Weak = AsShared();
	Api->GetId(Core, [Weak, Requested, Callback = MoveTemp(Callback)](const FEFBError& Error, const FString& Id)
	{
		if (!Callback) return;
		const auto Self = Weak.Pin();
		if (!Error.IsOk()) Callback(Error, FString());
		else if (!Self || !Self->Sync() || Self->Generation != Requested || Id.IsEmpty())
			Callback(FEFBError::NotAvailable(EEFBService::Analytics, TEXT("Analytics instance ID unavailable.")), FString());
		else Callback(Error, Id);
	});
}

void FEFBMobileAnalyticsSink::Reset()
{
	ClearUser();
	if (Api) Api->Reset();
}

void FEFBMobileAnalyticsSink::DiscardPending()
{
	if (!Api) return;
	Applied = FEFBMobileConsent{};
	Api->Apply(Applied.GetValue());
	Reset();
}

void FEFBMobileAnalyticsSink::Shutdown()
{
	ClearUser();
	Api.Reset();
}

FString FEFBMobileAnalyticsSink::DescribeStatus() const
{
	return Api && Applied.IsSet() && Applied->bAnalytics ? TEXT("native collection enabled") : TEXT("native collection disabled");
}
