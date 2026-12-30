// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Analytics/EFBMobileAnalytics.h"
#include "EFBServiceCore.h"

namespace EFBMobileAnalyticsTests
{
	// This records the SDK boundary on any platform. It never creates a Firebase app or sends traffic.
	struct FRecorder final : IEFBMobileAnalytics
	{
		TArray<FEFBMobileConsent> Permissions;
		TMap<FString, FString> Properties;
		TMap<FString, FString> Params;
		FString LastEvent;
		FString User;
		FString LastEventUser;
		int32 Events = 0;
		int32 Resets = 0;
		FOnId Pending;

		void Apply(const FEFBMobileConsent& Consent) override { Permissions.Add(Consent); }
		void SetUserId(const FString& Id) override { User = Id; }
		void SetProperty(const FString& Key, const FString& Value) override
		{
			if (Value.IsEmpty()) Properties.Remove(Key);
			else Properties.Add(Key, Value);
		}
		void Log(const FString& Name, const TMap<FString, FString>& InParams) override
		{
			++Events;
			LastEvent = Name;
			LastEventUser = User;
			Params = InParams;
		}
		void Reset() override { ++Resets; }
		void GetId(const TSharedRef<FEFBServiceCore>&, FOnId Callback) override { Pending = MoveTemp(Callback); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBMobileAnalyticsTest, "UnrealExtendedFirebase.Analytics.MobileConsentAndDelivery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FEFBMobileAnalyticsTest::RunTest(const FString& Parameters)
{
	auto Recorder = MakeUnique<EFBMobileAnalyticsTests::FRecorder>();
	auto* Api = Recorder.Get();
	FEFBMobileConsent Policy{false, true, true, true};
	const auto Sink = MakeShared<FEFBMobileAnalyticsSink>(MoveTemp(Recorder), [&Policy]() { return Policy; });
	TestFalse(TEXT("Loaded consent blocks collection"), Sink->Sync());
	TestTrue(TEXT("An inactive native sink drops rather than queues"), Sink->IsReady());
	TestTrue(TEXT("No ad grant survives a closed collection gate"),
		Api->Permissions.Num() == 1 && Api->Permissions.Last() == FEFBMobileConsent{});
	FEFAnalyticsEvent Event;
	Event.Name = TEXT("session_start");
	Event.UserId = TEXT("test_player");
	Event.Attributes.Add(TEXT("original_name"), TEXT("spoofed"));
	Event.Attributes.Add(TEXT("config"), FString::ChrN(48, TEXT('c')));
	Event.Attributes.Add(TEXT("ga_private"), FString::ChrN(128, TEXT('v')));
	for (int32 i = 0; i < 32; ++i) Event.Attributes.Add(FString::Printf(TEXT("p%d"), i), TEXT("123"));
	Sink->SendEvents({Event});
	TestEqual(TEXT("No delivery while disabled"), Api->Events, 0);
	TestTrue(TEXT("No user data while disabled"), Api->User.IsEmpty() && Api->Properties.IsEmpty());

	// Foundation can flush its held events before broadcasting the grant.
	Policy = {true, false, true, false};
	Sink->SendEvents({Event});
	TestTrue(TEXT("A batch picks up the exact grant before the delegate"),
		Api->Permissions.Num() == 2 && Api->Permissions.Last() == Policy);
	TestEqual(TEXT("One delivery, no replay of disabled events"), Api->Events, 1);
	TestEqual(TEXT("Reserved event renamed"), Api->LastEvent, FString(TEXT("ef_session_start")));
	TestEqual(TEXT("Reserved name cannot be spoofed"), Api->Params.FindRef(TEXT("original_name")), Event.Name);
	TestEqual(TEXT("Parameter budget"), Api->Params.Num(), 25);
	TestEqual(TEXT("Reserved parameter prefix and value limit"), Api->Params.FindRef(TEXT("ef_ga_private")).Len(), 100);
	TestEqual(TEXT("Global attribute lifted and trimmed"), Api->Properties.FindRef(TEXT("configuration")).Len(), 36);
	TestEqual(TEXT("Batch user applied to the delivered event"), Api->LastEventUser, Event.UserId);
	TestTrue(TEXT("Batch user is not adopted by automatic events"), Api->User.IsEmpty());
	TestFalse(TEXT("Status contains no user ID"), Sink->DescribeStatus().Contains(Event.UserId));
	Event.UserId.Reset();
	Sink->SendEvents({Event});
	TestTrue(TEXT("Anonymous event clears previous user"), Api->LastEventUser.IsEmpty() && Api->User.IsEmpty());
	TestEqual(TEXT("No duplicate consent writes"), Api->Permissions.Num(), 2);
	TestFalse(TEXT("No blank property names"), Sink->SetProperty(TEXT(" "), TEXT("value")));
	for (int32 i = 0; i < 24; ++i)
	{
		TestTrue(TEXT("Property within budget"), Sink->SetProperty(FString::Printf(TEXT("slot%d"), i), TEXT("active")));
	}
	TestFalse(TEXT("Property budget includes globals"), Sink->SetProperty(TEXT("overflow"), TEXT("active")));
	TestTrue(TEXT("Clear property at capacity"), Sink->SetProperty(TEXT("slot1"), FString()));
	TestTrue(TEXT("New property fits after clear"), Sink->SetProperty(TEXT("replacement"), TEXT("active")));

	const auto Core = MakeShared<FEFBServiceCore>(EEFBService::Analytics);
	bool bSuccess = false;
	FString Result;
	auto SaveResult = [&bSuccess, &Result](const FEFBError& Error, const FString& Id)
	{
		bSuccess = Error.IsOk();
		Result = Id;
	};
	Sink->SetUserId(TEXT("current_player"));
	Event.UserId = TEXT("historical_player");
	Sink->SendEvents({Event});
	TestEqual(TEXT("Queued event retains its captured identity"), Api->LastEventUser, Event.UserId);
	TestEqual(TEXT("Queued event restores explicit ID"), Api->User, FString(TEXT("current_player")));
	Sink->GetId(Core, SaveResult);
	if (TestTrue(TEXT("ID requested before sign-out"), !!Api->Pending))
	{
		auto Late = MoveTemp(Api->Pending);
		Sink->ClearUser();
		TestTrue(TEXT("Sign-out clears SDK user and every tracked property"), Api->User.IsEmpty() && Api->Properties.IsEmpty());
		TestEqual(TEXT("Sign-out preserves installation data"), Api->Resets, 0);
		Sink->SendEvents({Event});
		TestTrue(TEXT("Delayed event after sign-out leaves no SDK user"), Api->User.IsEmpty());
		Sink->LogEvent(TEXT("direct"), {});
		TestTrue(TEXT("Direct event after sign-out is anonymous"), Api->LastEventUser.IsEmpty());
		TestFalse(TEXT("Previous user property is not restored"), Api->Properties.Contains(TEXT("replacement")));
		Sink->SetUserId(TEXT("new_player"));
		bSuccess = true;
		Result = TEXT("unresolved");
		Late(FEFBError::Ok(EEFBService::Analytics), TEXT("old_account_id"));
		TestTrue(TEXT("Sign-out invalidates an outstanding ID request"), !bSuccess && Result.IsEmpty());
	}
	Sink->GetId(Core, SaveResult);
	if (TestTrue(TEXT("Native ID request started"), !!Api->Pending))
	{
		auto Late = MoveTemp(Api->Pending);
		Policy = {};
		Sink->DiscardPending();
		TestEqual(TEXT("Denial clears native state"), Api->Resets, 1);
		TestTrue(TEXT("Denial withdraws every permission"), Api->Permissions.Last() == Policy);
		Policy.bAnalytics = true;
		Sink->Sync();
		bSuccess = true;
		Result = TEXT("unresolved");
		Late(FEFBError::Ok(EEFBService::Analytics), TEXT("stale"));
		TestTrue(TEXT("Even a regrant cannot expose a stale ID"), !bSuccess && Result.IsEmpty());
	}
	Sink->GetId(Core, SaveResult);
	if (TestTrue(TEXT("Fresh ID request started"), !!Api->Pending))
	{
		Api->Pending(FEFBError::Ok(EEFBService::Analytics), TEXT("fresh"));
		TestTrue(TEXT("ID available under current grant"), bSuccess && Result == TEXT("fresh"));
	}
	Sink->Shutdown();
	TestFalse(TEXT("Shutdown cannot reactivate SDK"), Sink->Sync());
	Core->Shutdown();
	return true;
}

#endif
