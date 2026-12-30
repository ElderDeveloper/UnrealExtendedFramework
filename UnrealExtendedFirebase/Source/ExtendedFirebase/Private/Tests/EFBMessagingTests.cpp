// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Native/EFBMessagingBridge.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBMessagingRequestsTest, "UnrealExtendedFirebase.Client.Messaging.RequestLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBMessagingRequestsTest::RunTest(const FString& Parameters)
{
	using EFBMessaging::FRequest;
	constexpr EEFBService Service = EEFBService::Messaging;
	const auto Core = MakeShared<FEFBServiceCore>(Service);
	int32 Calls = 0;
	int32 Cleanups = 0;
	FEFBError Result;
	FString Id;
	auto Capture = [&](const FEFBError& Error, const FString& Received)
	{
		++Calls;
		Result = Error;
		Id = Received;
	};

	const auto First = FRequest::Begin(Core, true, Capture, 30.f);
	First->OnResult(FEFBError::Ok(Service));
	First->OnRegistration(FString());
	TestEqual(TEXT("Void SDK success waits for a nonempty FID"), Calls, 0);
	First->OnRegistration(TEXT("install-one"));
	First->OnRegistration(TEXT("duplicate"));
	First->OnResult(FEFBError::Cancelled(Service));
	TestEqual(TEXT("One terminal callback"), Calls, 1);
	TestTrue(TEXT("Successful registration"), Result.IsOk() && Id == TEXT("install-one"));

	const auto Second = FRequest::Begin(Core, true, Capture, 30.f);
	Second->OnRegistration(TEXT("install-two"));
	TestEqual(TEXT("Listener cannot preempt the future"), Calls, 1);
	Second->OnResult(FEFBError::Ok(Service));
	TestEqual(TEXT("Listener first also succeeds"), Id, FString(TEXT("install-two")));

	const auto Third = FRequest::Begin(Core, true, Capture, 30.f);
	Third->OnRegistration(TEXT("not-for-failed-call"));
	Third->OnResult(EFBErrorMapper::FromNativeCode(Service, 1, FString()));
	TestTrue(TEXT("Registration failure discards the FID"), Result.HasCode(EFBResultCodes::PermissionDenied) && Id.IsEmpty());
	TestEqual(TEXT("Finished requests detached"), Core->GetPendingCount(), 0);

	const auto Expiring = FRequest::Begin(Core, true, Capture, 0.f);
	Expiring->Cleanup = [&]() { ++Cleanups; };
	Expiring->OnResult(FEFBError::Ok(Service));
	FTSTicker::GetCoreTicker().Tick(0.01f);
	Expiring->OnRegistration(TEXT("too-late"));
	TestTrue(TEXT("Missing FID times out without returning an identifier"), Result.HasCode(EFBResultCodes::DeadlineExceeded) && Id.IsEmpty());

	const auto Permission = FRequest::Begin(Core, false, Capture, 30.f);
	Permission->Cleanup = [&]() { ++Cleanups; };
	Core->Shutdown();
	Permission->OnResult(FEFBError::Ok(Service));
	TestEqual(TEXT("Permission and timed-out listener each detached once"), Cleanups, 2);
	TestEqual(TEXT("Exactly one terminal callback for each operation"), Calls, 5);
	TestTrue(TEXT("Late SDK callback cannot override shutdown"), Result.HasCode(EFBResultCodes::Cancelled));
	TestEqual(TEXT("No pending operations"), Core->GetPendingCount(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBMessagingMobilePayloadTest, "UnrealExtendedFirebase.Client.Messaging.PlatformCallbacks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBMessagingMobilePayloadTest::RunTest(const FString& Parameters)
{
	using EFBMessaging::NotificationPermission;
	using EFBMessaging::NotificationPermissionResult;
	using EFBMessaging::ParseAppleNotification;
	const FString Other = TEXT("android.permission.CAMERA");
	TestFalse(TEXT("Ignore unrelated Android permission broadcasts"), NotificationPermissionResult({Other}, {true}).IsSet());
	TestTrue(TEXT("Read the matching result in a mixed request"),
		NotificationPermissionResult({Other, NotificationPermission}, {false, true}).Get(false));
	TestFalse(TEXT("Deny on missing grant result"), NotificationPermissionResult({NotificationPermission}, {}).Get(true));
	TestFalse(TEXT("Deny on explicit rejection"), NotificationPermissionResult({NotificationPermission}, {false}).Get(true));

	FEFBRemoteMessage Message;
	TestFalse(TEXT("Skip unrelated APNs deliveries"), ParseAppleNotification(TEXT("{\"aps\":{\"alert\":\"other\"}}"), 3, Message));
	const FString Foreground = TEXT("{\"gcm.message_id\":\"m1\",\"google.c.sender.id\":\"sender\",\"google.sent_time\":1720000000123,")
		TEXT("\"collapse_key\":\"new\",\"aps\":{\"alert\":{\"title\":\"Welcome\",\"body\":\"Play\"}},\"level\":\"17\"}");
	TestTrue(TEXT("Decode a foreground FCM alert"), ParseAppleNotification(Foreground, 3, Message));
	TestTrue(TEXT("ID, sender and collapse key preserved"), Message.MessageId == TEXT("m1") &&
		Message.From == TEXT("sender") && Message.CollapseKey == TEXT("new"));
	TestTrue(TEXT("Foreground alert is a presentation"), !Message.bNotificationOpened &&
		Message.Title == TEXT("Welcome") && Message.Body == TEXT("Play"));
	TestTrue(TEXT("Only custom fields enter message data"), Message.Data.Num() == 1 && Message.Data.FindRef(TEXT("level")) == TEXT("17"));
	TestTrue(TEXT("FCM milliseconds retain precision"), Message.SentTime.Seconds == 1720000000 && Message.SentTime.Nanoseconds == 123000000);
	TestTrue(TEXT("Decode inactive-state tap with string alert"),
		ParseAppleNotification(TEXT("{\"google.message_id\":\"m2\",\"aps\":{\"alert\":\"Open\"}}"), 1, Message));
	TestTrue(TEXT("Tap is distinct and carries no previous fields"), Message.bNotificationOpened &&
		Message.Body == TEXT("Open") && Message.Title.IsEmpty() && Message.Data.IsEmpty());
	return true;
}
#endif
