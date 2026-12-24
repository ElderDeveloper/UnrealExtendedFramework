// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Analytics/EFAnalyticsSubsystem.h"
#include "Dom/JsonObject.h"
#include "EFBAnalyticsSinkSubsystem.h"
#include "EFBAnalyticsSubsystem.h"
#include "EFBTestHarness.h"
#include "Http/EFHttpMock.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBAnalyticsGa4SanitizationAndBatchingTest,
	"UnrealExtendedFirebase.Analytics.Ga4SanitizationAndBatching",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBAnalyticsGa4SanitizationAndBatchingTest::RunTest(const FString& Parameters)
{
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Harness;

	UEFAnalyticsSubsystem* FoundationAnalytics = Harness.Get<UEFAnalyticsSubsystem>();
	UEFBAnalyticsSinkSubsystem* SinkSub = Harness.Get<UEFBAnalyticsSinkSubsystem>();
	UEFBAnalyticsSubsystem* FbAnalytics = Harness.Get<UEFBAnalyticsSubsystem>();
	TestNotNull(TEXT("Foundation analytics"), FoundationAnalytics);
	TestNotNull(TEXT("Firebase analytics sink subsystem"), SinkSub);
	TestNotNull(TEXT("Firebase analytics subsystem"), FbAnalytics);
	if (!FoundationAnalytics || !SinkSub || !FbAnalytics) return false;

	// Ensure consent granted and clean outbox
	FoundationAnalytics->SetConsent(EEFAnalyticsConsent::Granted);
	SinkSub->ConfigureDesktopSinkForTesting(TEXT("G-TEST99999"), TEXT("https://proxy.example.com/ga4"), FString(), false);
	TestTrue(TEXT("Firebase sink installed"), SinkSub->IsSinkInstalled());

	Mock->AddResponse(EEFHttpVerb::Post, TEXT("proxy.example.com/ga4"), 204, TEXT(""));

	// 1. Test reserved event name, reserved param names, dotted channel name, numeric metric, global attributes
	FoundationAnalytics->SetUserId(TEXT("player_uid_42"));
	FoundationAnalytics->RecordEvent(TEXT("session_start"), {
		{ TEXT("ga_reserved"), TEXT("abc") },
		{ TEXT("firebase_conversion"), TEXT("1") },
		{ TEXT("score"), TEXT("1250") },
		{ TEXT("ratio"), TEXT("0.75") },
		{ TEXT("project"), TEXT("MyCoolGame") },
		{ TEXT("platform"), TEXT("Win64") }
	});
	FoundationAnalytics->RecordEvent(TEXT("Game.Combat.VeryLongDistinctChannelNameAlpha_0001"), { { TEXT("dmg"), TEXT("99") } });
	FoundationAnalytics->RecordEvent(TEXT("Game.Combat.VeryLongDistinctChannelNameAlpha_0002"), { { TEXT("dmg"), TEXT("88") } });
	FoundationAnalytics->Flush();
	Harness.PumpTicks(10);

	TestTrue(TEXT("GA4 proxy received request"), Mock->CountRequests(TEXT("proxy.example.com/ga4")) >= 1);
	if (Mock->GetRequests().Num() > 0)
	{
		const FString& SentBody = Mock->GetRequests().Last().Body;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(SentBody);
		TestTrue(TEXT("GA4 body is valid JSON"), FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid());
		if (Root.IsValid())
		{
			FString ClientId, UserId;
			TestTrue(TEXT("Has client_id"), Root->TryGetStringField(TEXT("client_id"), ClientId) && !ClientId.IsEmpty());
			TestTrue(TEXT("Has user_id after consent"), Root->TryGetStringField(TEXT("user_id"), UserId) && UserId == TEXT("player_uid_42"));

			// Default ad consent fields must be DENIED (§8.9)
			const TSharedPtr<FJsonObject>* ConsentObj = nullptr;
			TestTrue(TEXT("Has consent object"), Root->TryGetObjectField(TEXT("consent"), ConsentObj) && ConsentObj && ConsentObj->IsValid());
			if (ConsentObj && ConsentObj->IsValid())
			{
				FString AdUser, AdPers;
				(*ConsentObj)->TryGetStringField(TEXT("ad_user_data"), AdUser);
				(*ConsentObj)->TryGetStringField(TEXT("ad_personalization"), AdPers);
				TestEqual(TEXT("ad_user_data default DENIED"), AdUser, TEXT("DENIED"));
				TestEqual(TEXT("ad_personalization default DENIED"), AdPers, TEXT("DENIED"));
			}

			// Global attrs lifted into user_properties (§8.9)
			const TSharedPtr<FJsonObject>* UserPropsObj = nullptr;
			TestTrue(TEXT("Has user_properties"), Root->TryGetObjectField(TEXT("user_properties"), UserPropsObj) && UserPropsObj && UserPropsObj->IsValid());
			if (UserPropsObj && UserPropsObj->IsValid())
			{
				TestTrue(TEXT("project lifted to user_properties"), (*UserPropsObj)->HasField(TEXT("project")));
				TestTrue(TEXT("platform lifted to user_properties"), (*UserPropsObj)->HasField(TEXT("platform")));
			}

			const TArray<TSharedPtr<FJsonValue>>* EventsArr = nullptr;
			TestTrue(TEXT("Has events array"), Root->TryGetArrayField(TEXT("events"), EventsArr) && EventsArr && EventsArr->Num() >= 3);
			if (EventsArr && EventsArr->Num() >= 3)
			{
				bool bFoundSessionStartRenamed = false;
				TSet<FString> DistinctLongNames;
				for (const TSharedPtr<FJsonValue>& EvVal : *EventsArr)
				{
					const TSharedPtr<FJsonObject> EvObj = EvVal->AsObject();
					if (!EvObj.IsValid()) continue;
					FString EvName;
					EvObj->TryGetStringField(TEXT("name"), EvName);
					TestTrue(TEXT("Event name <= 40 chars"), EvName.Len() <= 40);
					const TSharedPtr<FJsonObject>* ParamsObj = nullptr;
					if (EvObj->TryGetObjectField(TEXT("params"), ParamsObj) && ParamsObj && ParamsObj->IsValid())
					{
						if (EvName == TEXT("ef_session_start"))
						{
							FString OrigName;
							if ((*ParamsObj)->TryGetStringField(TEXT("original_name"), OrigName) && OrigName == TEXT("session_start"))
							{
								bFoundSessionStartRenamed = true;
							}
							TestTrue(TEXT("Reserved param prefixed ef_"), (*ParamsObj)->HasField(TEXT("ef_ga_reserved")));
							TestTrue(TEXT("Reserved firebase_conversion prefixed ef_"), (*ParamsObj)->HasField(TEXT("ef_firebase_conversion")));
							TestFalse(TEXT("Global attr not duplicated in event params"), (*ParamsObj)->HasField(TEXT("project")));
							double ScoreNum = 0.0;
							TestTrue(TEXT("Numeric attribute sent as JSON number"), (*ParamsObj)->TryGetNumberField(TEXT("score"), ScoreNum) && ScoreNum == 1250.0);
							double EngMs = 0.0;
							TestTrue(TEXT("engagement_time_msec >= 1"), (*ParamsObj)->TryGetNumberField(TEXT("engagement_time_msec"), EngMs) && EngMs >= 1.0);
							double SessId = 0.0;
							TestTrue(TEXT("session_id > 0"), (*ParamsObj)->TryGetNumberField(TEXT("session_id"), SessId) && SessId > 0.0);
						}
						else if (EvName.StartsWith(TEXT("Game_Combat_")))
						{
							DistinctLongNames.Add(EvName);
						}
					}
				}
				TestTrue(TEXT("Reserved session_start renamed with original_name"), bFoundSessionStartRenamed);
				TestEqual(TEXT("Distinct >40-char channel names kept distinct via hash"), DistinctLongNames.Num(), 2);
			}
		}
	}

	// 2. Batch splitting: 30 events must split into 25 + 5 across 2 requests (§8.9)
	Mock->Reset();
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("proxy.example.com/ga4"), 204, TEXT(""));
	for (int32 i = 0; i < 30; ++i)
	{
		FoundationAnalytics->RecordEvent(FString::Printf(TEXT("batch_ev_%d"), i), { { TEXT("idx"), LexToString(i) } });
	}
	FoundationAnalytics->Flush();
	Harness.PumpTicks(20);
	TestEqual(TEXT("30 events split across 2 GA4 requests (25 + 5)"), Mock->CountRequests(TEXT("proxy.example.com/ga4")), 2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBAnalyticsConsentAndOutboxTest,
	"UnrealExtendedFirebase.Analytics.ConsentOutboxAndPrivacy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBAnalyticsConsentAndOutboxTest::RunTest(const FString& Parameters)
{
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Harness;

	UEFAnalyticsSubsystem* FoundationAnalytics = Harness.Get<UEFAnalyticsSubsystem>();
	UEFBAnalyticsSinkSubsystem* SinkSub = Harness.Get<UEFBAnalyticsSinkSubsystem>();
	UEFBAnalyticsSubsystem* FbAnalytics = Harness.Get<UEFBAnalyticsSubsystem>();
	if (!FoundationAnalytics || !SinkSub || !FbAnalytics) return false;

	const FString FakeDevSecret = TEXT("SECRET_GA4_API_KEY_999");
	FoundationAnalytics->SetConsent(EEFAnalyticsConsent::Granted);
	SinkSub->ConfigureDesktopSinkForTesting(TEXT("G-TEST12345"), FString(), FakeDevSecret, /*bValidateInDev=*/true);

	// 1. Direct UEFBAnalyticsSubsystem blocked when consent is Denied (§8.9)
	FoundationAnalytics->SetConsent(EEFAnalyticsConsent::Denied);
	FEFBError DeniedErr;
	FbAnalytics->LogEvent(TEXT("direct_event"), {}, [&](const FEFBError& E) { DeniedErr = E; });
	Harness.PumpTicks(4);
	TestEqual(TEXT("Direct LogEvent answers NotAvailable while not collecting"), DeniedErr.Result.Code, FString(EFBResultCodes::NotAvailable));

	// 2. Re-grant consent -> retryable 503 holds event in outbox; Denied wipes it cleanly (§8.9)
	FoundationAnalytics->SetConsent(EEFAnalyticsConsent::Granted);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("/debug/mp/collect"), 503, TEXT("{\"error\":\"overloaded\"}"));

	FEFBError GrantedErr;
	FbAnalytics->LogEvent(TEXT("retry_event"), { { TEXT("k"), TEXT("v") } }, [&](const FEFBError& E) { GrantedErr = E; });
	FoundationAnalytics->Flush();
	Harness.PumpTicks(10);
	TestTrue(TEXT("Direct LogEvent succeeded while collecting"), GrantedErr.IsOk());
	TestTrue(TEXT("Debug endpoint /debug/mp/collect was hit"), Mock->CountRequests(TEXT("/debug/mp/collect")) >= 1);

	const FString StatusBeforeDeny = SinkSub->DescribeSinkStatus();
	TestTrue(TEXT("Outbox holds failed event"), StatusBeforeDeny.Contains(TEXT("held=1")));
	TestFalse(TEXT("DescribeStatus never contains secret"), StatusBeforeDeny.Contains(FakeDevSecret));
	TestFalse(TEXT("DescribeStatus never contains client_id"), StatusBeforeDeny.Contains(SinkSub->GetDesktopClientId()));

	// Denying consent must discard held events immediately (§8.9)
	FoundationAnalytics->SetConsent(EEFAnalyticsConsent::Denied);
	TestTrue(TEXT("Denied consent wiped held outbox to 0"), SinkSub->DescribeSinkStatus().Contains(TEXT("held=0")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
