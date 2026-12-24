// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Analytics/EFBGa4MeasurementClient.h"

#include "Credentials/EFCredentialStore.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EFBAuthorizers.h"
#include "EFBCodecs.h"
#include "EFBLog.h"
#include "EFBRestEndpoints.h"
#include "GenericPlatform/GenericPlatformMisc.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace EFBGa4Private
{
	constexpr int32 MaxEventsPerRequest = 25;
	constexpr int32 MaxParamsPerEvent = 25;
	constexpr int32 MaxUserProperties = 25;
	constexpr int32 MaxEventOrParamNameChars = 40;
	constexpr int32 MaxParamValueChars = 100;
	constexpr int32 MaxUserPropNameChars = 24;
	constexpr int32 MaxUserPropValueChars = 36;
	constexpr int32 MaxRequestBodyBytes = 125 * 1024; // under 130 KB GA4 limit (§8.9)
	constexpr double MaxEventAgeSeconds = 72.0 * 3600.0;

	FString SanitizeFileToken(const FString& Raw)
	{
		FString Out;
		Out.Reserve(Raw.Len());
		for (const TCHAR Ch : Raw)
		{
			Out.AppendChar(FChar::IsAlnum(Ch) || Ch == TEXT('_') || Ch == TEXT('-') ? Ch : TEXT('_'));
		}
		return Out.IsEmpty() ? TEXT("default") : Out;
	}

	bool IsFoundationGlobalAttr(const FString& Key)
	{
		return Key.Equals(TEXT("project"), ESearchCase::IgnoreCase)
			|| Key.Equals(TEXT("build"), ESearchCase::IgnoreCase)
			|| Key.Equals(TEXT("configuration"), ESearchCase::IgnoreCase)
			|| Key.Equals(TEXT("platform"), ESearchCase::IgnoreCase)
			|| Key.Equals(TEXT("engine"), ESearchCase::IgnoreCase);
	}

	bool TryParseNumeric(const FString& Text, bool& bOutIsInt, int64& OutInt, double& OutDouble)
	{
		const FString Trimmed = Text.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			return false;
		}

		// Integer check
		TCHAR* IntEnd = nullptr;
		const int64 IntVal = FCString::Strtoi64(*Trimmed, &IntEnd, 10);
		if (IntEnd != *Trimmed && IntEnd && *IntEnd == TEXT('\0'))
		{
			bOutIsInt = true;
			OutInt = IntVal;
			return true;
		}

		// Floating-point check (reject NaN/Inf and non-numeric strings)
		bool bHasDigit = false;
		bool bHasDotOrExp = false;
		for (int32 i = 0; i < Trimmed.Len(); ++i)
		{
			const TCHAR Ch = Trimmed[i];
			if (FChar::IsDigit(Ch))
			{
				bHasDigit = true;
			}
			else if (Ch == TEXT('.') || Ch == TEXT('e') || Ch == TEXT('E'))
			{
				bHasDotOrExp = true;
			}
			else if ((Ch == TEXT('+') || Ch == TEXT('-')) && (i == 0 || Trimmed[i - 1] == TEXT('e') || Trimmed[i - 1] == TEXT('E')))
			{
				continue;
			}
			else
			{
				return false;
			}
		}
		if (bHasDigit && bHasDotOrExp)
		{
			const double DblVal = FCString::Atod(*Trimmed);
			if (FMath::IsFinite(DblVal))
			{
				bOutIsInt = false;
				OutDouble = DblVal;
				return true;
			}
		}
		return false;
	}
}

FEFBGa4MeasurementClient::FEFBGa4MeasurementClient(
	const FEFBGa4Config& InConfig,
	TSharedRef<FEFBRestClient> InRestClient,
	TSharedRef<FEFBServerClock> InServerClock)
	: Config(InConfig)
	, RestClient(MoveTemp(InRestClient))
	, ServerClock(MoveTemp(InServerClock))
{
	FocusStartMonotonic = ServerClock->NowMonotonicSeconds();
	WillDeactivateHandle = FCoreDelegates::ApplicationWillDeactivateDelegate.AddLambda([this]()
	{
		if (bWindowFocused && FocusStartMonotonic >= 0.0)
		{
			const double NowMono = ServerClock->NowMonotonicSeconds();
			AccumulatedFocusedSeconds += FMath::Max(0.0, NowMono - FocusStartMonotonic);
			bWindowFocused = false;
		}
	});
	HasReactivatedHandle = FCoreDelegates::ApplicationHasReactivatedDelegate.AddLambda([this]()
	{
		bWindowFocused = true;
		FocusStartMonotonic = ServerClock->NowMonotonicSeconds();
	});
	LoadOrCreateClientId();
	LoadPersistedOutbox();
}

FEFBGa4MeasurementClient::~FEFBGa4MeasurementClient()
{
	if (WillDeactivateHandle.IsValid())
	{
		FCoreDelegates::ApplicationWillDeactivateDelegate.Remove(WillDeactivateHandle);
		WillDeactivateHandle.Reset();
	}
	if (HasReactivatedHandle.IsValid())
	{
		FCoreDelegates::ApplicationHasReactivatedDelegate.Remove(HasReactivatedHandle);
		HasReactivatedHandle.Reset();
	}
	CancelBackoffTimer();
	if (ActiveRequest.IsValid())
	{
		RestClient->Cancel(ActiveRequest);
		ActiveRequest.Reset();
	}
	InFlightCount = 0;
}

bool FEFBGa4MeasurementClient::ResolveDevApiSecret(const FString& ProjectId, FString& OutSecret, FString& OutSource)
{
	OutSecret.Empty();
	OutSource.Empty();

	// Direct sending with the GA4 API secret is strictly a development mode (§8.9).
	if (!EFBLog::IsDevFeaturesAllowed())
	{
		return false;
	}

	FString CliVal;
	if (FParse::Value(FCommandLine::Get(), TEXT("-FirebaseGa4ApiSecret="), CliVal) && !CliVal.IsEmpty())
	{
		OutSecret = MoveTemp(CliVal);
		OutSource = TEXT("CommandLine");
		return true;
	}

	FString EnvVal = FPlatformMisc::GetEnvironmentVariable(TEXT("FIREBASE_GA4_API_SECRET"));
	if (!EnvVal.IsEmpty())
	{
		OutSecret = MoveTemp(EnvVal);
		OutSource = TEXT("FIREBASE_GA4_API_SECRET");
		return true;
	}

	if (!ProjectId.IsEmpty())
	{
		FString Stored;
		if (FEFCredentialStore::Load(TEXT("UnrealExtendedFirebaseAdmin"), FString::Printf(TEXT("Ga4Secret.%s"), *ProjectId), Stored) && !Stored.IsEmpty())
		{
			OutSecret = MoveTemp(Stored);
			OutSource = TEXT("CredentialStore");
			return true;
		}
		if (FEFCredentialStore::LoadForGame(FString::Printf(TEXT("UnrealExtendedFirebase.Ga4.%s"), *ProjectId), TEXT("secret"), Stored) && !Stored.IsEmpty())
		{
			OutSecret = MoveTemp(Stored);
			OutSource = TEXT("GameCredentialStore");
			return true;
		}
	}

	return false;
}

bool FEFBGa4MeasurementClient::IsReservedEventName(const FString& Name)
{
	static const TSet<FString> Reserved = {
		TEXT("ad_activeview"), TEXT("ad_click"), TEXT("ad_exposure"), TEXT("ad_impression"),
		TEXT("ad_query"), TEXT("ad_reward"), TEXT("adunit_exposure"), TEXT("app_clear_data"),
		TEXT("app_exception"), TEXT("app_remove"), TEXT("app_store_refund"),
		TEXT("app_store_subscription_cancel"), TEXT("app_store_subscription_convert"),
		TEXT("app_store_subscription_renew"), TEXT("app_update"), TEXT("dynamic_link_app_open"),
		TEXT("dynamic_link_app_update"), TEXT("dynamic_link_first_open"), TEXT("error"),
		TEXT("firebase_campaign"), TEXT("firebase_in_app_message_action"),
		TEXT("firebase_in_app_message_dismiss"), TEXT("firebase_in_app_message_impression"),
		TEXT("first_open"), TEXT("first_visit"), TEXT("in_app_purchase"),
		TEXT("notification_dismiss"), TEXT("notification_foreground"), TEXT("notification_open"),
		TEXT("notification_receive"), TEXT("os_update"), TEXT("screen_view"),
		TEXT("session_start"), TEXT("session_end"), TEXT("user_engagement")
	};
	const FString Lower = Name.ToLower();
	if (Lower.StartsWith(TEXT("_")) || Lower.StartsWith(TEXT("firebase_"))
		|| Lower.StartsWith(TEXT("google_")) || Lower.StartsWith(TEXT("ga_")))
	{
		return true;
	}
	return Reserved.Contains(Lower);
}

bool FEFBGa4MeasurementClient::IsReservedParamName(const FString& Name)
{
	const FString Lower = Name.ToLower();
	return Lower == TEXT("firebase_conversion")
		|| Lower.StartsWith(TEXT("_"))
		|| Lower.StartsWith(TEXT("firebase_"))
		|| Lower.StartsWith(TEXT("ga_"))
		|| Lower.StartsWith(TEXT("google_"))
		|| Lower.StartsWith(TEXT("gtag."));
}

bool FEFBGa4MeasurementClient::IsReservedUserPropertyName(const FString& Name)
{
	const FString Lower = Name.ToLower();
	return Lower == TEXT("first_open_time")
		|| Lower == TEXT("first_visit_time")
		|| Lower == TEXT("last_deep_link_referrer")
		|| Lower == TEXT("user_id")
		|| Lower == TEXT("first_open_after_install")
		|| Lower.StartsWith(TEXT("_"))
		|| Lower.StartsWith(TEXT("firebase_"))
		|| Lower.StartsWith(TEXT("ga_"))
		|| Lower.StartsWith(TEXT("google_"));
}

FString FEFBGa4MeasurementClient::SanitizeGa4Identifier(const FString& RawName, int32 MaxLen)
{
	FString Trimmed = RawName.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return TEXT("ef_unnamed");
	}

	FString Clean;
	Clean.Reserve(Trimmed.Len() + 4);
	for (const TCHAR Ch : Trimmed)
	{
		if ((Ch >= TEXT('A') && Ch <= TEXT('Z')) || (Ch >= TEXT('a') && Ch <= TEXT('z')) || (Ch >= TEXT('0') && Ch <= TEXT('9')) || Ch == TEXT('_'))
		{
			Clean.AppendChar(Ch);
		}
		else
		{
			Clean.AppendChar(TEXT('_'));
		}
	}

	// Must start with an ASCII letter (§8.9)
	if (Clean.IsEmpty() || !((Clean[0] >= TEXT('A') && Clean[0] <= TEXT('Z')) || (Clean[0] >= TEXT('a') && Clean[0] <= TEXT('z'))))
	{
		Clean = TEXT("ef_") + Clean;
	}

	// Keep distinct names distinct when trimming by appending an 8-hex CRC32 suffix (§8.9)
	if (Clean.Len() > MaxLen)
	{
		const uint32 Hash = FCrc::StrCrc32(*Trimmed);
		const FString Suffix = FString::Printf(TEXT("_%08x"), Hash);
		const int32 PrefixLen = FMath::Max(1, MaxLen - Suffix.Len());
		Clean = Clean.Left(PrefixLen) + Suffix;
	}
	return Clean;
}

FString FEFBGa4MeasurementClient::SanitizeEventName(const FString& RawName, bool& bOutWasReserved)
{
	bOutWasReserved = false;
	const FString Trimmed = RawName.TrimStartAndEnd();
	if (IsReservedEventName(Trimmed))
	{
		bOutWasReserved = true;
		return SanitizeGa4Identifier(TEXT("ef_") + Trimmed, EFBGa4Private::MaxEventOrParamNameChars);
	}
	FString Clean = SanitizeGa4Identifier(Trimmed, EFBGa4Private::MaxEventOrParamNameChars);
	if (IsReservedEventName(Clean))
	{
		bOutWasReserved = true;
		Clean = SanitizeGa4Identifier(TEXT("ef_") + Clean, EFBGa4Private::MaxEventOrParamNameChars);
	}
	return Clean;
}

FString FEFBGa4MeasurementClient::SanitizeParamName(const FString& RawName)
{
	const FString Trimmed = RawName.TrimStartAndEnd();
	if (IsReservedParamName(Trimmed))
	{
		return SanitizeGa4Identifier(TEXT("ef_") + Trimmed, EFBGa4Private::MaxEventOrParamNameChars);
	}
	FString Clean = SanitizeGa4Identifier(Trimmed, EFBGa4Private::MaxEventOrParamNameChars);
	if (IsReservedParamName(Clean))
	{
		Clean = SanitizeGa4Identifier(TEXT("ef_") + Clean, EFBGa4Private::MaxEventOrParamNameChars);
	}
	return Clean;
}

FString FEFBGa4MeasurementClient::SanitizeUserPropertyName(const FString& RawName)
{
	const FString Trimmed = RawName.TrimStartAndEnd();
	if (IsReservedUserPropertyName(Trimmed))
	{
		return SanitizeGa4Identifier(TEXT("ef_") + Trimmed, EFBGa4Private::MaxUserPropNameChars);
	}
	FString Clean = SanitizeGa4Identifier(Trimmed, EFBGa4Private::MaxUserPropNameChars);
	if (IsReservedUserPropertyName(Clean))
	{
		Clean = SanitizeGa4Identifier(TEXT("ef_") + Clean, EFBGa4Private::MaxUserPropNameChars);
	}
	return Clean;
}

FString FEFBGa4MeasurementClient::GetClientIdFilePath() const
{
	return FPaths::Combine(
		FPaths::ProjectSavedDir(),
		TEXT("ExtendedFirebase"),
		FString::Printf(TEXT("Ga4ClientId_%s_%s.txt"),
			*EFBGa4Private::SanitizeFileToken(Config.ProjectId),
			*EFBGa4Private::SanitizeFileToken(Config.AppName)));
}

FString FEFBGa4MeasurementClient::GetOutboxFilePath() const
{
	return FPaths::Combine(
		FPaths::ProjectSavedDir(),
		TEXT("ExtendedFirebase"),
		FString::Printf(TEXT("Ga4Outbox_%s_%s.json"),
			*EFBGa4Private::SanitizeFileToken(Config.ProjectId),
			*EFBGa4Private::SanitizeFileToken(Config.AppName)));
}

void FEFBGa4MeasurementClient::LoadOrCreateClientId()
{
	const FString Path = GetClientIdFilePath();
	FString Existing;
	if (IFileManager::Get().FileExists(*Path) && FFileHelper::LoadFileToString(Existing, *Path))
	{
		Existing.TrimStartAndEndInline();
		if (!Existing.IsEmpty())
		{
			ClientId = MoveTemp(Existing);
			return;
		}
	}

	const FGuid G = FGuid::NewGuid();
	ClientId = FString::Printf(TEXT("%u.%u"), G.A, G.B);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	FFileHelper::SaveStringToFile(ClientId, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void FEFBGa4MeasurementClient::ResetClientIdentity()
{
	CancelBackoffTimer();
	if (ActiveRequest.IsValid())
	{
		RestClient->Cancel(ActiveRequest);
		ActiveRequest.Reset();
	}
	InFlightCount = 0;
	HeldEvents.Reset();
	CustomUserProperties.Reset();
	SessionStartCache.Reset();
	AccumulatedFocusedSeconds = 0.0;
	FocusStartMonotonic = ServerClock->NowMonotonicSeconds();
	DeletePersistedOutbox();
	bOutboxOnDisk = false;

	const FString Path = GetClientIdFilePath();
	IFileManager::Get().Delete(*Path);
	ClientId.Empty();
	LoadOrCreateClientId();
}

void FEFBGa4MeasurementClient::LoadPersistedOutbox()
{
	const FString Path = GetOutboxFilePath();
	FString JsonStr;
	if (!IFileManager::Get().FileExists(*Path) || !FFileHelper::LoadFileToString(JsonStr, *Path) || JsonStr.IsEmpty())
	{
		return;
	}

	const FDateTime ServerNowUtc = ServerClock->NowServerUtc();
	const int32 MaxCap = FMath::Max(1, Config.MaxHeldEvents);
	auto IngestArray = [&](const TArray<TSharedPtr<FJsonValue>>& Arr)
	{
		for (const TSharedPtr<FJsonValue>& Item : Arr)
		{
			if (!Item.IsValid() || Item->Type != EJson::Object) continue;
			FEFAnalyticsEvent Ev;
			if (!FEFAnalyticsEvent::FromJson(Item->AsObject(), Ev)) continue;
			if (Ev.TimestampUtc.GetTicks() > 0)
			{
				const double AgeSec = (ServerNowUtc - Ev.TimestampUtc).GetTotalSeconds();
				if (AgeSec > EFBGa4Private::MaxEventAgeSeconds)
				{
					++DroppedStaleCount;
					continue;
				}
			}
			if (HeldEvents.Num() >= MaxCap)
			{
				HeldEvents.RemoveAt(0);
			}
			HeldEvents.Add(MoveTemp(Ev));
		}
	};

	TSharedPtr<FJsonValue> ParsedVal;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
	if (FJsonSerializer::Deserialize(Reader, ParsedVal) && ParsedVal.IsValid())
	{
		if (ParsedVal->Type == EJson::Array)
		{
			IngestArray(ParsedVal->AsArray());
		}
		else if (ParsedVal->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject> RootObj = ParsedVal->AsObject();
			const TSharedPtr<FJsonObject>* SessionsObj = nullptr;
			if (RootObj->TryGetObjectField(TEXT("sessions"), SessionsObj) && SessionsObj && SessionsObj->IsValid())
			{
				for (const auto& Pair : (*SessionsObj)->Values)
				{
					double Ts = 0.0;
					if (Pair.Value.IsValid() && Pair.Value->TryGetNumber(Ts) && Ts > 0.0)
					{
						SessionStartCache.Add(FString(Pair.Key), static_cast<int64>(Ts));
					}
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* EventsArr = nullptr;
			if (RootObj->TryGetArrayField(TEXT("events"), EventsArr) && EventsArr)
			{
				IngestArray(*EventsArr);
			}
		}
	}

	// Keep the persisted file on disk until delivery succeeds (or delete if nothing valid remained).
	if (HeldEvents.Num() == 0)
	{
		IFileManager::Get().Delete(*Path);
		bOutboxOnDisk = false;
	}
	else
	{
		bOutboxOnDisk = true;
	}
}

void FEFBGa4MeasurementClient::PersistOutbox() const
{
	const FString Path = GetOutboxFilePath();
	if (HeldEvents.Num() == 0)
	{
		IFileManager::Get().Delete(*Path);
		return;
	}

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Arr;
	Arr.Reserve(HeldEvents.Num());
	for (const FEFAnalyticsEvent& Ev : HeldEvents)
	{
		Arr.Add(MakeShared<FJsonValueObject>(Ev.ToJson()));
	}
	Root->SetArrayField(TEXT("events"), Arr);

	if (SessionStartCache.Num() > 0)
	{
		const TSharedRef<FJsonObject> SessionsObj = MakeShared<FJsonObject>();
		for (const TPair<FString, int64>& Pair : SessionStartCache)
		{
			SessionsObj->SetNumberField(Pair.Key, static_cast<double>(Pair.Value));
		}
		Root->SetObjectField(TEXT("sessions"), SessionsObj);
	}

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	FFileHelper::SaveStringToFile(EFBCodecs::SerializeJsonObject(Root), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void FEFBGa4MeasurementClient::DeletePersistedOutbox() const
{
	IFileManager::Get().Delete(*GetOutboxFilePath());
}

void FEFBGa4MeasurementClient::SetConsentFlags(bool bInUserIdAllowed, bool bInAdUserDataGranted, bool bInAdPersonalizationGranted)
{
	bUserIdAllowed = bInUserIdAllowed;
	bAdUserDataGranted = bInAdUserDataGranted;
	bAdPersonalizationGranted = bInAdPersonalizationGranted;
}

void FEFBGa4MeasurementClient::SetSessionStartUtc(const FDateTime& InSessionStartUtc)
{
	SessionStartUtc = InSessionStartUtc;
}

void FEFBGa4MeasurementClient::SetUserProperty(const FString& Key, const FString& Value)
{
	const FString CleanKey = SanitizeUserPropertyName(Key);
	if (Value.IsEmpty())
	{
		CustomUserProperties.Remove(CleanKey);
	}
	else if (CustomUserProperties.Contains(CleanKey) || CustomUserProperties.Num() < EFBGa4Private::MaxUserProperties)
	{
		CustomUserProperties.Add(CleanKey, Value.Left(EFBGa4Private::MaxUserPropValueChars));
	}
}

bool FEFBGa4MeasurementClient::HasDestination() const
{
	if (!Config.ProxyUrl.IsEmpty())
	{
		if (Config.ProxyUrl.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase))
		{
			return true;
		}
		if (Config.ProxyUrl.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase) && EFBLog::IsDevFeaturesAllowed())
		{
			return true;
		}
		return false;
	}
	if (!Config.MeasurementId.IsEmpty() && EFBLog::IsDevFeaturesAllowed())
	{
		if (!DevApiSecretOverride.IsEmpty())
		{
			return true;
		}
		FString Secret, Source;
		return ResolveDevApiSecret(Config.ProjectId, Secret, Source);
	}
	return false;
}

FString FEFBGa4MeasurementClient::ResolveTargetUrl(bool& bOutIsDebugEndpoint) const
{
	bOutIsDebugEndpoint = false;
	if (!Config.ProxyUrl.IsEmpty())
	{
		if (Config.ProxyUrl.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase)
			|| (Config.ProxyUrl.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase) && EFBLog::IsDevFeaturesAllowed()))
		{
			return Config.ProxyUrl;
		}
		return FString();
	}

	if (!EFBLog::IsDevFeaturesAllowed() || Config.MeasurementId.IsEmpty())
	{
		return FString();
	}

	FString Secret = DevApiSecretOverride;
	FString Source;
	if (Secret.IsEmpty() && !ResolveDevApiSecret(Config.ProjectId, Secret, Source))
	{
		return FString();
	}

	bOutIsDebugEndpoint = Config.bValidateInDev;
	const FString Base = EFBRestEndpoints::Ga4CollectUrl(Config.bUseEuEndpoint, bOutIsDebugEndpoint);
	return FString::Printf(TEXT("%s?measurement_id=%s&api_secret=%s"),
		*Base, *EFHttp::UrlEncode(Config.MeasurementId), *EFHttp::UrlEncode(Secret));
}

void FEFBGa4MeasurementClient::EnqueueEvents(const TArray<FEFAnalyticsEvent>& Events)
{
	const FDateTime ServerNowUtc = ServerClock->NowServerUtc();
	const int32 MaxCap = FMath::Max(1, Config.MaxHeldEvents);

	for (const FEFAnalyticsEvent& Ev : Events)
	{
		// Drop events older than 72 hours and count them (§8.9)
		if (Ev.TimestampUtc.GetTicks() > 0)
		{
			const double AgeSec = (ServerNowUtc - Ev.TimestampUtc).GetTotalSeconds();
			if (AgeSec > EFBGa4Private::MaxEventAgeSeconds)
			{
				++DroppedStaleCount;
				continue;
			}
		}

		if (HeldEvents.Num() >= MaxCap)
		{
			// Never evict events currently in-flight at indices [0, InFlightCount).
			if (InFlightCount < HeldEvents.Num())
			{
				HeldEvents.RemoveAt(InFlightCount);
			}
			else
			{
				continue;
			}
		}
		HeldEvents.Add(Ev);
	}

	PumpOutbox();
}

void FEFBGa4MeasurementClient::Flush(bool bShuttingDown)
{
	if (bShuttingDown)
	{
		CancelBackoffTimer();
		if (ActiveRequest.IsValid())
		{
			RestClient->Cancel(ActiveRequest);
			ActiveRequest.Reset();
		}
		InFlightCount = 0;
		PersistOutbox();
		bOutboxOnDisk = (HeldEvents.Num() > 0);
		return;
	}
	CancelBackoffTimer();
	PumpOutbox();
}

void FEFBGa4MeasurementClient::DiscardPending()
{
	CancelBackoffTimer();
	if (ActiveRequest.IsValid())
	{
		RestClient->Cancel(ActiveRequest);
		ActiveRequest.Reset();
	}
	InFlightCount = 0;
	HeldEvents.Reset();
	ConsecutiveFailures = 0;
	LastErrorCode.Empty();
	DeletePersistedOutbox();
	bOutboxOnDisk = false;
}

FString FEFBGa4MeasurementClient::BuildPayloadJson(const TArray<FEFAnalyticsEvent>& Batch, int32& OutIncludedCount)
{
	OutIncludedCount = 0;
	const int32 Limit = FMath::Min(Batch.Num(), EFBGa4Private::MaxEventsPerRequest);

	// Track per-batch user properties (lifting Foundation's 5 global attrs out of event params, §8.9)
	TMap<FString, FString> MergedUserProps = CustomUserProperties;
	FString UserIdForBatch;
	int64 EarliestTimestampMicros = 0;

	const double NowMono = ServerClock->NowMonotonicSeconds();
	const double FocusedSec = AccumulatedFocusedSeconds
		+ ((bWindowFocused && FocusStartMonotonic >= 0.0) ? FMath::Max(0.0, NowMono - FocusStartMonotonic) : 0.0);
	const int64 BatchEngagementMsec = FMath::Max<int64>(1, static_cast<int64>(FocusedSec * 1000.0));

	TArray<TSharedPtr<FJsonValue>> EventJsonValues;
	EventJsonValues.Reserve(Limit);

	for (int32 i = 0; i < Limit; ++i)
	{
		const FEFAnalyticsEvent& Ev = Batch[i];
		if (bUserIdAllowed && UserIdForBatch.IsEmpty() && !Ev.UserId.IsEmpty())
		{
			UserIdForBatch = Ev.UserId;
		}

		// Preserve per-event session start across restarts/reloaded outboxes before falling back to current SessionStartUtc.
		int64 SessionIdInt = 0;
		if (!Ev.SessionId.IsEmpty())
		{
			if (const int64* CachedSess = SessionStartCache.Find(Ev.SessionId))
			{
				SessionIdInt = *CachedSess;
			}
		}
		if (SessionIdInt <= 0)
		{
			if (SessionStartUtc.GetTicks() > 0)
			{
				SessionIdInt = FMath::Max<int64>(1, SessionStartUtc.ToUnixTimestamp());
			}
			else
			{
				const int64 Ts = Ev.TimestampUtc.GetTicks() > 0 ? Ev.TimestampUtc.ToUnixTimestamp() : ServerClock->NowServerUnixSeconds();
				SessionIdInt = FMath::Max<int64>(1, Ts);
			}
			if (!Ev.SessionId.IsEmpty())
			{
				SessionStartCache.Add(Ev.SessionId, SessionIdInt);
			}
		}

		// Server-clock corrected timestamp_micros with millisecond precision (§8.9, §11.12)
		const FDateTime BaseUtc = Ev.TimestampUtc.GetTicks() > 0 ? Ev.TimestampUtc : ServerClock->NowLocalUtc();
		const int64 BaseMs = BaseUtc.ToUnixTimestamp() * 1000LL + BaseUtc.GetMillisecond();
		const int64 OffsetMicros = static_cast<int64>(ServerClock->GetOffsetSeconds() * 1000000.0);
		const int64 EventMicros = FMath::Max<int64>(1, BaseMs * 1000LL + OffsetMicros);
		if (EarliestTimestampMicros == 0)
		{
			EarliestTimestampMicros = EventMicros;
		}

		bool bWasReserved = false;
		const FString CleanEventName = SanitizeEventName(Ev.Name, bWasReserved);

		const TSharedRef<FJsonObject> ParamsObj = MakeShared<FJsonObject>();
		ParamsObj->SetNumberField(TEXT("session_id"), static_cast<double>(SessionIdInt));
		// Stamp accumulated focus time once on the first event of the batch so batched events don't multiply engagement.
		ParamsObj->SetNumberField(TEXT("engagement_time_msec"), static_cast<double>(i == 0 ? BatchEngagementMsec : 1));
		int32 ParamCount = 2;

		if (bWasReserved)
		{
			ParamsObj->SetStringField(TEXT("original_name"), Ev.Name.Left(EFBGa4Private::MaxParamValueChars));
			++ParamCount;
		}

		for (const auto& Attr : Ev.Attributes)
		{
			if (EFBGa4Private::IsFoundationGlobalAttr(Attr.Key))
			{
				const FString PropKey = SanitizeUserPropertyName(Attr.Key);
				if (MergedUserProps.Num() < EFBGa4Private::MaxUserProperties || MergedUserProps.Contains(PropKey))
				{
					MergedUserProps.Add(PropKey, Attr.Value.Left(EFBGa4Private::MaxUserPropValueChars));
				}
				continue;
			}

			if (ParamCount >= EFBGa4Private::MaxParamsPerEvent)
			{
				break;
			}
			const FString CleanParamKey = SanitizeParamName(Attr.Key);
			bool bIsInt = false;
			int64 IntVal = 0;
			double DblVal = 0.0;
			if (EFBGa4Private::TryParseNumeric(Attr.Value, bIsInt, IntVal, DblVal))
			{
				ParamsObj->SetNumberField(CleanParamKey, bIsInt ? static_cast<double>(IntVal) : DblVal);
			}
			else
			{
				ParamsObj->SetStringField(CleanParamKey, Attr.Value.Left(EFBGa4Private::MaxParamValueChars));
			}
			++ParamCount;
		}

		const TSharedRef<FJsonObject> EvObj = MakeShared<FJsonObject>();
		EvObj->SetStringField(TEXT("name"), CleanEventName);
		EvObj->SetObjectField(TEXT("params"), ParamsObj);
		EventJsonValues.Add(MakeShared<FJsonValueObject>(EvObj));
		++OutIncludedCount;
	}

	auto SerializeWithCount = [&](int32 Count) -> FString
	{
		const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetStringField(TEXT("client_id"), ClientId);
		if (!UserIdForBatch.IsEmpty())
		{
			Root->SetStringField(TEXT("user_id"), UserIdForBatch);
		}
		if (EarliestTimestampMicros > 0)
		{
			Root->SetStringField(TEXT("timestamp_micros"), LexToString(EarliestTimestampMicros));
		}

		// Consent object (§8.9)
		const TSharedRef<FJsonObject> ConsentObj = MakeShared<FJsonObject>();
		ConsentObj->SetStringField(TEXT("ad_user_data"), bAdUserDataGranted ? TEXT("GRANTED") : TEXT("DENIED"));
		ConsentObj->SetStringField(TEXT("ad_personalization"), bAdPersonalizationGranted ? TEXT("GRANTED") : TEXT("DENIED"));
		Root->SetObjectField(TEXT("consent"), ConsentObj);

		// Desktop device info (§8.9 — never looks up client IP/location)
		const TSharedRef<FJsonObject> DeviceObj = MakeShared<FJsonObject>();
		DeviceObj->SetStringField(TEXT("category"), TEXT("desktop"));
		if (!Config.LanguageCode.IsEmpty())
		{
			DeviceObj->SetStringField(TEXT("language"), Config.LanguageCode);
		}
		DeviceObj->SetStringField(TEXT("operating_system"), FPlatformProperties::IniPlatformName());
		const FString OsVersion = FPlatformMisc::GetOSVersion();
		if (!OsVersion.IsEmpty())
		{
			DeviceObj->SetStringField(TEXT("operating_system_version"), OsVersion.Left(64));
		}
		Root->SetObjectField(TEXT("device"), DeviceObj);

		if (MergedUserProps.Num() > 0)
		{
			const TSharedRef<FJsonObject> PropsObj = MakeShared<FJsonObject>();
			int32 Added = 0;
			for (const auto& Pair : MergedUserProps)
			{
				if (Added >= EFBGa4Private::MaxUserProperties) break;
				const TSharedRef<FJsonObject> ValWrap = MakeShared<FJsonObject>();
				ValWrap->SetStringField(TEXT("value"), Pair.Value.Left(EFBGa4Private::MaxUserPropValueChars));
				PropsObj->SetObjectField(Pair.Key, ValWrap);
				++Added;
			}
			Root->SetObjectField(TEXT("user_properties"), PropsObj);
		}

		TArray<TSharedPtr<FJsonValue>> Slice;
		Slice.Append(EventJsonValues.GetData(), Count);
		Root->SetArrayField(TEXT("events"), Slice);
		return EFBCodecs::SerializeJsonObject(Root);
	};

	FString Body = SerializeWithCount(OutIncludedCount);
	while (OutIncludedCount > 1 && FTCHARToUTF8(*Body).Length() > EFBGa4Private::MaxRequestBodyBytes)
	{
		OutIncludedCount = FMath::Max(1, OutIncludedCount / 2);
		Body = SerializeWithCount(OutIncludedCount);
	}
	return Body;
}

void FEFBGa4MeasurementClient::PumpOutbox()
{
	if (ActiveRequest.IsValid() || RetryTickerHandle.IsValid() || HeldEvents.Num() == 0)
	{
		return;
	}

	bool bIsDebug = false;
	const FString Url = ResolveTargetUrl(bIsDebug);
	if (Url.IsEmpty())
	{
		return;
	}

	int32 SentCount = 0;
	const FString Body = BuildPayloadJson(HeldEvents, SentCount);
	if (SentCount <= 0)
	{
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Analytics;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = Url;
	Req.Http.LogUrlOverride = Config.ProxyUrl.IsEmpty()
		? TEXT("https://www.google-analytics.com/mp/collect")
		: TEXT("ga4-proxy");
	Req.Http.ContentType = TEXT("application/json");
	Req.Http.Body = Body;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.bExpectJson = bIsDebug; // Production /mp/collect returns 204 empty body!
	Req.bSkipAppCheck = Config.ProxyUrl.IsEmpty();
	Req.bForceAppCheck = !Config.ProxyUrl.IsEmpty();
	if (Config.ProxyUrl.IsEmpty())
	{
		Req.AuthorizerOverride = MakeShared<FEFBNullAuthorizer>();
	}
	Req.TracePathTemplate = bIsDebug ? TEXT("analytics/ga4/debug") : TEXT("analytics/ga4/collect");

	InFlightCount = SentCount;
	TWeakPtr<FEFBGa4MeasurementClient> WeakSelf = AsWeak();
	ActiveRequest = RestClient->Send(Req, [WeakSelf, SentCount, bIsDebug](const FEFBRestResponse& Resp)
	{
		TSharedPtr<FEFBGa4MeasurementClient> Self = WeakSelf.Pin();
		if (!Self.IsValid())
		{
			return;
		}
		Self->ActiveRequest.Reset();
		Self->InFlightCount = 0;

		if (Resp.IsOk())
		{
			if (bIsDebug && !Resp.Body.IsEmpty())
			{
				TSharedPtr<FJsonObject> DebugJson;
				const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
				if (FJsonSerializer::Deserialize(Reader, DebugJson) && DebugJson.IsValid())
				{
					const TArray<TSharedPtr<FJsonValue>>* ValMsgs = nullptr;
					if (DebugJson->TryGetArrayField(TEXT("validationMessages"), ValMsgs) && ValMsgs && ValMsgs->Num() > 0)
					{
						UE_LOG(LogExtendedFirebase, Warning, TEXT("GA4 debug validation reported %d issue(s):"), ValMsgs->Num());
						for (const TSharedPtr<FJsonValue>& MsgVal : *ValMsgs)
						{
							if (MsgVal.IsValid() && MsgVal->Type == EJson::Object && MsgVal->AsObject().IsValid())
							{
								FString FieldPath, Description, Code;
								MsgVal->AsObject()->TryGetStringField(TEXT("fieldPath"), FieldPath);
								MsgVal->AsObject()->TryGetStringField(TEXT("description"), Description);
								MsgVal->AsObject()->TryGetStringField(TEXT("validationCode"), Code);
								UE_LOG(LogExtendedFirebase, Warning, TEXT("  GA4 [%s] %s: %s"), *Code, *FieldPath, *Description);
							}
						}
					}
				}
			}

			// Reset accumulated focus time only after confirmed delivery.
			Self->AccumulatedFocusedSeconds = 0.0;
			Self->FocusStartMonotonic = Self->ServerClock->NowMonotonicSeconds();
			Self->ConsecutiveFailures = 0;
			Self->LastErrorCode.Empty();
			const int32 ToRemove = FMath::Min(SentCount, Self->HeldEvents.Num());
			Self->HeldEvents.RemoveAt(0, ToRemove);
			if (Self->bOutboxOnDisk)
			{
				Self->PersistOutbox();
				Self->bOutboxOnDisk = (Self->HeldEvents.Num() > 0);
			}
			Self->PumpOutbox();
			return;
		}

		Self->LastErrorCode = Resp.Error.Result.Code;
		if (Resp.Error.IsRetryable())
		{
			Self->ScheduleBackoffRetry();
		}
		else
		{
			// Drop non-retryable rejected batch to prevent wedging the outbox forever
			const int32 ToRemove = FMath::Min(SentCount, Self->HeldEvents.Num());
			Self->HeldEvents.RemoveAt(0, ToRemove);
			if (Self->bOutboxOnDisk)
			{
				Self->PersistOutbox();
				Self->bOutboxOnDisk = (Self->HeldEvents.Num() > 0);
			}
			Self->PumpOutbox();
		}
	});
}

void FEFBGa4MeasurementClient::ScheduleBackoffRetry()
{
	CancelBackoffTimer();
	++ConsecutiveFailures;
	// Backoff 5s .. 300s (5 minutes), matching PlayFab sink (§8.9)
	const float Delay = FMath::Min(300.f, 5.f * static_cast<float>(1 << FMath::Min(ConsecutiveFailures - 1, 6)));
	TWeakPtr<FEFBGa4MeasurementClient> WeakSelf = AsWeak();
	RetryTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSelf](float)
	{
		if (TSharedPtr<FEFBGa4MeasurementClient> Self = WeakSelf.Pin())
		{
			Self->RetryTickerHandle.Reset();
			Self->PumpOutbox();
		}
		return false;
	}), Delay);
}

void FEFBGa4MeasurementClient::CancelBackoffTimer()
{
	if (RetryTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(RetryTickerHandle);
		RetryTickerHandle.Reset();
	}
}

FString FEFBGa4MeasurementClient::DescribeStatus() const
{
	// Never expose client_id, user_id, measurement_id, or secret (§8.9, §10.3)
	FString Status = FString::Printf(TEXT("held=%d droppedStale=%d"), HeldEvents.Num(), DroppedStaleCount);
	if (!LastErrorCode.IsEmpty())
	{
		Status += FString::Printf(TEXT(" lastError=%s"), *LastErrorCode);
	}
	return Status;
}
