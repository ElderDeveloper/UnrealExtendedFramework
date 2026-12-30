// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/EFBCrashlyticsBridge.h"
#include "EFBCrashlyticsSubsystem.h"
#include "EFBTestHarness.h"
#include "Http/EFHttpMock.h"

namespace
{
	class FTestCrashlyticsBridge final : public IEFBCrashlyticsBridge
	{
	public:
		bool bEnabled = false;
		int32 Sends = 0;
		int32 Deletes = 0;
		int32 Exceptions = 0;
		FString LastLog;
		FString User;
		FString LastException;
		TMap<FString, FString> Keys;

		bool IsAvailable() const override { return true; }
		bool IsCollectionEnabled() const override { return bEnabled; }
		void SetCollectionEnabled(bool bValue) override { bEnabled = bValue; }
		void Log(const FString& Message) override { LastLog = Message; }
		void SetCustomKey(const FString& Key, const FString& Value) override { Keys.Add(Key, Value); }
		void SetUserId(const FString& UserId) override { User = UserId; }
		void RecordException(const FString& Name, const FString& Reason, const TArray<FString>& Frames) override
		{
			++Exceptions;
			LastException = Name + Reason + FString::Join(Frames, TEXT(","));
		}
		bool DidCrashOnPreviousExecution() const override { return true; }
		void SendUnsentReports() override { ++Sends; }
		void DeleteUnsentReports() override { ++Deletes; }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBCrashlyticsBridgeTest,
	"UnrealExtendedFirebase.Client.CrashlyticsBridge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBCrashlyticsBridgeTest::RunTest(const FString&)
{
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Env;
	auto* Crash = Env.Get<UEFBCrashlyticsSubsystem>();
	if (!TestNotNull(TEXT("Crashlytics subsystem"), Crash)) return false;
	auto Bridge = MakeShared<FTestCrashlyticsBridge>();
	Crash->SetBridgeForTesting(Bridge);
	TestTrue(TEXT("Bridge available"), Crash->IsCrashReportingAvailable());
	TestTrue(TEXT("Previous crash reported"), Crash->DidCrashOnPreviousExecution());
	TestFalse(TEXT("Respects saved opt-out"), Crash->IsCrashlyticsCollectionEnabled());
	Crash->Log(TEXT("no consent"));
	Crash->SetCustomKey(TEXT("key"), TEXT("no consent"));
	Crash->SetUserId(TEXT("no consent"));
	Crash->RecordException(TEXT("ignored"), FString(), {});
	TestTrue(TEXT("No events before consent"), Bridge->LastLog.IsEmpty() && Bridge->Keys.IsEmpty()
		&& Bridge->User.IsEmpty() && Bridge->Exceptions == 0);
	TestEqual(TEXT("No automatic send"), Bridge->Sends, 0);
	Crash->DeleteUnsentReports();
	Crash->SendUnsentReports();
	TestEqual(TEXT("Explicit report deletion"), Bridge->Deletes, 1);
	TestEqual(TEXT("Explicit single upload"), Bridge->Sends, 1);
	TestFalse(TEXT("Single upload leaves automatic collection disabled"), Bridge->bEnabled);

	Crash->SetCrashlyticsCollectionEnabled(true);
	TestTrue(TEXT("Consent reaches SDK"), Bridge->bEnabled);
	Crash->Log(TEXT("https://example.invalid/event?auth=secret-token"));
	TestFalse(TEXT("Redacted log"), Bridge->LastLog.IsEmpty() || Bridge->LastLog.Contains(TEXT("secret-token")));
	Crash->Log(FString::ChrN(70000, TEXT('x')));
	TestEqual(TEXT("Log limited to 64 KiB"), FTCHARToUTF8(*Bridge->LastLog).Length(), 65536);
	Crash->SetCustomKey(TEXT("key"), FString::ChrN(1023, TEXT('a')) + TEXT("\u20ac"));
	TestEqual(TEXT("UTF-8 character stays intact at byte limit"), Bridge->Keys.FindRef(TEXT("key")).Len(), 1023);
	for (int32 Id = 0; Id < 70; ++Id) Crash->SetCustomKeyInt(FString::FromInt(Id), Id);
	TestEqual(TEXT("Custom key limit"), Bridge->Keys.Num(), 64);
	Crash->SetCustomKeyBool(TEXT("key"), true);
	TestEqual(TEXT("Can update an existing key"), Bridge->Keys.FindRef(TEXT("key")), FString(TEXT("true")));
	Crash->SetUserId(TEXT("player_hash"));
	TestEqual(TEXT("User ID has its own slot"), Bridge->User, FString(TEXT("player_hash")));
	TestTrue(TEXT("No desktop mirror for mobile events"), Crash->GetRecordedGameDataForTesting().IsEmpty());
	for (int32 Id = 0; Id < 9; ++Id)
	{
		Crash->RecordException(TEXT("NonFatal"), FString::FromInt(Id), {TEXT("Tick"), TEXT("Bearer secret-token")});
	}
	TestTrue(TEXT("Latest exception reaches rolling SDK buffer"), Bridge->LastException.Contains(TEXT("NonFatal8Tick")));
	TestFalse(TEXT("Frames redacted"), Bridge->LastException.Contains(TEXT("secret-token")));
	Env.Get<UEFBAppSubsystem>()->NotifyBeforeSignOut(false);
	TestTrue(TEXT("Sign-out clears user and keys"), Bridge->User.IsEmpty() && Bridge->Keys.FindRef(TEXT("key")).IsEmpty());
	Crash->SetUserId(TEXT("second_player"));
	Crash->SetCrashlyticsCollectionEnabled(false);
	Crash->SetUserId(TEXT("ignored"));
	Crash->RecordException(TEXT("ignored"), FString(), {});
	TestTrue(TEXT("Revocation clears identity and disables collection"), Bridge->User.IsEmpty() && !Bridge->bEnabled);
	TestEqual(TEXT("Revocation stops events"), Bridge->Exceptions, 9);
	Env.Shutdown();
	TestEqual(TEXT("Teardown never sends reports"), Bridge->Sends, 1);
	return true;
}
#endif
