// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Auth/EEOSAuthSubsystem.h"
#include "Auth/EEOSConnectSubsystem.h"
#include "Engine/GameInstance.h"
#include "Shared/EEOSSettings.h"


// ═══════════════════════════════════════════════════════════════════════════
// Initial State (without live EOS backend)
// ═══════════════════════════════════════════════════════════════════════════

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSAuthInitialLoginStatusTest,
	"UnrealExtendedEOS.Auth.InitialState.LoginStatus",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSAuthInitialLoginStatusTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	UEEOSAuthSubsystem* AuthSub = NewObject<UEEOSAuthSubsystem>(GI);
	TestNotNull(TEXT("Should be able to create AuthSubsystem"), AuthSub);

	TestEqual(TEXT("Initial login status should be NotLoggedIn"),
		AuthSub->GetLoginStatus(), EEOSLoginStatus::NotLoggedIn);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSAuthInitialIsLoggedInTest,
	"UnrealExtendedEOS.Auth.InitialState.IsLoggedIn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSAuthInitialIsLoggedInTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	UEEOSAuthSubsystem* AuthSub = NewObject<UEEOSAuthSubsystem>(GI);

	TestFalse(TEXT("Should not be logged in initially"), AuthSub->IsLoggedIn());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSAuthInitialConnectStateTest,
	"UnrealExtendedEOS.Auth.InitialState.ConnectState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSAuthInitialConnectStateTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	UEEOSAuthSubsystem* AuthSub = NewObject<UEEOSAuthSubsystem>(GI);

	TestFalse(TEXT("Should not be connected to game services initially"),
		AuthSub->IsConnectedToGameServices());
	TestTrue(TEXT("ProductUserId should be empty initially"),
		AuthSub->GetProductUserId().IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSAuthInitialLoginTypeTest,
	"UnrealExtendedEOS.Auth.InitialState.LoginType",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSAuthInitialLoginTypeTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	UEEOSAuthSubsystem* AuthSub = NewObject<UEEOSAuthSubsystem>(GI);

	TestEqual(TEXT("Default login type should be AccountPortal"),
		AuthSub->GetCurrentLoginType(), EEOSLoginType::AccountPortal);

	return true;
}


// ═══════════════════════════════════════════════════════════════════════════
// SetConnectLoginResult State Transitions
// ═══════════════════════════════════════════════════════════════════════════

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSAuthSetConnectLoginSuccessTest,
	"UnrealExtendedEOS.Auth.SetConnectLoginResult.Success",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSAuthSetConnectLoginSuccessTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	UEEOSAuthSubsystem* AuthSub = NewObject<UEEOSAuthSubsystem>(GI);

	// Simulate a successful Connect login
	AuthSub->SetConnectLoginResult(true, TEXT("abc123def456"), TEXT(""));

	TestTrue(TEXT("Should be connected after success"), AuthSub->IsConnectedToGameServices());
	TestEqual(TEXT("ProductUserId should be set"), AuthSub->GetProductUserId(), FString(TEXT("abc123def456")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSAuthSetConnectLoginFailureTest,
	"UnrealExtendedEOS.Auth.SetConnectLoginResult.Failure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSAuthSetConnectLoginFailureTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	UEEOSAuthSubsystem* AuthSub = NewObject<UEEOSAuthSubsystem>(GI);

	// Simulate a failed Connect login
	AuthSub->SetConnectLoginResult(false, TEXT(""), TEXT("Connection refused"));

	TestFalse(TEXT("Should not be connected after failure"), AuthSub->IsConnectedToGameServices());
	TestTrue(TEXT("ProductUserId should remain empty after failure"), AuthSub->GetProductUserId().IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSAuthSetConnectLoginOverwriteTest,
	"UnrealExtendedEOS.Auth.SetConnectLoginResult.Overwrite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSAuthSetConnectLoginOverwriteTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	UEEOSAuthSubsystem* AuthSub = NewObject<UEEOSAuthSubsystem>(GI);

	// First: successful login
	AuthSub->SetConnectLoginResult(true, TEXT("user_001"), TEXT(""));
	TestTrue(TEXT("Should be connected"), AuthSub->IsConnectedToGameServices());
	TestEqual(TEXT("First PUID"), AuthSub->GetProductUserId(), FString(TEXT("user_001")));

	// Second: another successful login (overwrites)
	AuthSub->SetConnectLoginResult(true, TEXT("user_002"), TEXT(""));
	TestTrue(TEXT("Should still be connected"), AuthSub->IsConnectedToGameServices());
	TestEqual(TEXT("PUID should be overwritten"), AuthSub->GetProductUserId(), FString(TEXT("user_002")));

	return true;
}

// ═══════════════════════════════════════════════════════════════════════════
// Logins outside the engine (without a live EOS backend)
// ═══════════════════════════════════════════════════════════════════════════

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSAuthOwnLoginEndsTest,
	"UnrealExtendedEOS.Auth.OwnLogin.EndsWithItsPlayer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSAuthOwnLoginEndsTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	UEEOSAuthSubsystem* AuthSub = NewObject<UEEOSAuthSubsystem>(GI);
	AuthSub->SetConnectLoginResult(true, TEXT("user_001"), TEXT(""));

	// What the Connect subsystem reports after unlinking an account.
	AuthSub->ReplaceOwnConnectLogin(TEXT("user_002"), FString());
	TestTrue(TEXT("The end of another player changes nothing"), AuthSub->IsConnectedToGameServices());
	AuthSub->ReplaceOwnConnectLogin(TEXT("user_001"), FString());
	TestFalse(TEXT("The login is over with its player"), AuthSub->IsConnectedToGameServices());
	TestTrue(TEXT("Nobody is left"), AuthSub->GetProductUserId().IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSAuthConnectDefaultsTest,
	"UnrealExtendedEOS.Auth.ConnectLoginWithDefaults.NamesWhatIsMissing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSAuthConnectDefaultsTest::RunTest(const FString& Parameters)
{
	UGameInstance* GI = NewObject<UGameInstance>();
	UEEOSAuthSubsystem* AuthSub = NewObject<UEEOSAuthSubsystem>(GI);

	// Nothing can fetch a Discord token but the game, so this fails on every machine, before it reaches EOS.
	TGuardValue<EEOSConnectLoginType> Type(GetMutableDefault<UEEOSSettings>()->DefaultConnectLoginType, EEOSConnectLoginType::Discord);
	AddExpectedMessage(TEXT("Default Connect Login Type is Discord"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestFalse(TEXT("A login without a token is not started"), AuthSub->ConnectLoginWithDefaults());
	TestFalse(TEXT("Nobody is signed in"), AuthSub->IsConnectedToGameServices());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSConnectDeviceLoginTest,
	"UnrealExtendedEOS.Connect.DeviceLogin.RunsThroughTheAuthSubsystem",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSConnectDeviceLoginTest::RunTest(const FString& Parameters)
{
	// A game instance without subsystems: the two Device ID logins must not ask the engine, which has no such login
	// and would sign in the platform's player instead.
	UEEOSConnectSubsystem* Connect = NewObject<UEEOSConnectSubsystem>(NewObject<UGameInstance>());
	for (const FName Operation : { FName(TEXT("CreateDeviceId")), FName(TEXT("LoginWithDeviceId")) })
	{
		const bool bStarted = Operation == TEXT("CreateDeviceId") ? Connect->CreateDeviceId() : Connect->LoginWithDeviceId(TEXT("Guest"));
		TestFalse(TEXT("Cannot start without the auth subsystem"), bStarted);
		const FEEOSOperationOutcome Outcome = Connect->GetLastOperationOutcome(Operation);
		TestTrue(TEXT("The failure says what is missing"), Outcome.RequestId != 0 && !Outcome.bSuccess && Outcome.Message.Contains(TEXT("auth subsystem")));
	}

	return true;
}
