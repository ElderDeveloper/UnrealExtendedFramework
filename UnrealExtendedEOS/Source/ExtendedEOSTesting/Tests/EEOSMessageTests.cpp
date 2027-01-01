// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "EFFoundationVersion.h"

#if WITH_DEV_AUTOMATION_TESTS && EF_FOUNDATION_VERSION_AT_LEAST(1, 16)

#include "Auth/EEOSAuthSubsystem.h"
#include "Engine/GameInstance.h"
#include "Messages/EFMessageCatalog.h"
#include "Messages/EFMessageSubsystem.h"
#include "Testing/EFTestHelpers.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
#include "Platform/EFPlatformMessages.h"
#include "Platform/EFPlatformSettings.h"
#include "UI/EEOSUISubsystem.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEEOSMessageTest, "UnrealExtendedEOS.Messages.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEEOSMessageTest::RunTest(const FString&)
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
	TGuardValue<bool> Enabled(GetMutableDefault<UEFPlatformSettings>()->bBroadcastMessages, true);
#endif
	EFTest::FScopedGameInstance Game;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("EOS message bus"), Bus)) return false;
	auto* Auth = NewObject<UEEOSAuthSubsystem>(Game.Get());
	const auto Channel = FGameplayTag::RequestGameplayTag(TEXT("Extended.EOS.SessionChanged"));
	const auto* Contract = EFMessages::Find(Channel.GetTagName());
	TestTrue(TEXT("No SDK fields exported"), Contract && Contract->AnalyticsFields.IsEmpty());
	TArray<FEEOSSessionChangedMessage> Sessions;
	auto SessionListener = Bus->RegisterListener<FEEOSSessionChangedMessage>(Channel,
		[&Sessions](FGameplayTag, const FEEOSSessionChangedMessage& Message) { Sessions.Add(Message); });
	Auth->SetConnectLoginResult(true, TEXT("synthetic-user"), TEXT(""), 777);
	TestEqual(TEXT("Stale completion ignored"), Sessions.Num(), 0);
	Auth->SetConnectLoginResult(true, TEXT("synthetic-user"), TEXT(""));
	Auth->SetConnectLoginResult(true, TEXT("synthetic-user"), TEXT(""));
	Auth->SetConnectLoginResult(false, TEXT(""), TEXT("synthetic error"));
	Auth->SetConnectLoginResult(false, TEXT(""), TEXT("synthetic error"));
	SessionListener.Unregister();
	TestTrue(TEXT("Connect can change independently from native login, once per transition"),
		Sessions.Num() == 2 && !Sessions[0].bIdentityLoggedIn && Sessions[0].bGameServicesConnected &&
		!Sessions[1].bIdentityLoggedIn && !Sessions[1].bGameServicesConnected);

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
	auto* UI = NewObject<UEEOSUISubsystem>(Game.Get());
	TArray<bool> States;
	auto OverlayListener = Bus->RegisterListener<FEFPlatformOverlayMessage>(EFPlatformMessages::OverlayChanged,
		[&States](FGameplayTag, const FEFPlatformOverlayMessage& Message)
		{
			if (Message.Provider == TEXT("EOS")) States.Add(Message.bActive);
		});
	UI->HandleOverlayChange(false);
	UI->HandleOverlayChange(true);
	UI->HandleOverlayChange(true);
	UI->HandleOverlayChange(false);
	OverlayListener.Unregister();
	TestTrue(TEXT("One shared overlay edge per transition"), States == TArray<bool>({true, false}));
#endif
	return true;
}

#endif
