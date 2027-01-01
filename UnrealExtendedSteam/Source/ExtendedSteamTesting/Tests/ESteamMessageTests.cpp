// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "EFFoundationVersion.h"

#if WITH_DEV_AUTOMATION_TESTS && EF_FOUNDATION_VERSION_AT_LEAST(1, 16)

#include "Engine/GameInstance.h"
#include "Messages/EFMessageCatalog.h"
#include "Messages/EFMessageSubsystem.h"
#include "Social/ESteamFriendsSubsystem.h"
#include "Testing/EFTestHelpers.h"
#include "User/ESteamUserSubsystem.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
#include "Platform/EFPlatformMessages.h"
#include "Platform/EFPlatformSettings.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESteamMessageTest, "UnrealExtendedSteam.Messages.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESteamMessageTest::RunTest(const FString&)
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
	TGuardValue<bool> Enabled(GetMutableDefault<UEFPlatformSettings>()->bBroadcastMessages, true);
#endif
	EFTest::FScopedGameInstance Game;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("Steam message bus"), Bus)) return false;

	// Drive the actual callback handlers on isolated objects without a Steam client.
	auto* User = NewObject<UESteamUserSubsystem>(Game.Get());
	const auto Channel = FGameplayTag::RequestGameplayTag(TEXT("Extended.Steam.ConnectionChanged"));
	const auto* Contract = EFMessages::Find(Channel.GetTagName());
	TestTrue(TEXT("No SDK fields exported"), Contract && Contract->AnalyticsFields.IsEmpty());
	TArray<bool> Connections;
	auto SessionListener = Bus->RegisterListener<FESteamConnectionChangedMessage>(Channel,
		[&Connections](FGameplayTag, const FESteamConnectionChangedMessage& Message) { Connections.Add(Message.bConnected); });
	using EEvent = UESteamUserSubsystem::EConnectionEvent;
	User->HandleServerConnection(EEvent::Failure, 500, true);
	User->HandleServerConnection(EEvent::Connected);
	User->HandleServerConnection(EEvent::Connected);
	User->HandleServerConnection(EEvent::Disconnected, 503);
	User->HandleServerConnection(EEvent::Failure, 500);
	User->HandleServerConnection(EEvent::Connected);
	User->HandleSteamClientShutdown();
	User->HandleSteamClientShutdown();
	SessionListener.Unregister();
	TestTrue(TEXT("Retry, duplicate callback and repeated shutdown add no edges"),
		Connections == TArray<bool>({true, false, true, false}));

	const auto Authorization = FGameplayTag::RequestGameplayTag(TEXT("Extended.Steam.MicroTxnAuthorization"));
	const auto* AuthorizationContract = EFMessages::Find(Authorization.GetTagName());
	TestTrue(TEXT("Authorization reveals no transaction fields to analytics"),
		AuthorizationContract && AuthorizationContract->AnalyticsFields.IsEmpty());
	TArray<bool> Approvals;
	auto TransactionListener = Bus->RegisterListener<FESteamMicroTxnAuthorizationMessage>(Authorization,
		[&Approvals](FGameplayTag, const FESteamMicroTxnAuthorizationMessage& Message) { Approvals.Add(Message.bAuthorized); });
	User->HandleAuthorization(99, 42, 101, true);
	User->HandleAuthorization(42, 42, 0, true);
	User->HandleAuthorization(42, 42, 101, true);
	User->HandleAuthorization(42, 42, 101, true);
	User->HandleAuthorization(42, 42, 102, false);
	User->HandleAuthorization(42, 42, 101, true);
	TransactionListener.Unregister();
	TestTrue(TEXT("One decision for each valid order in the current app"), Approvals == TArray<bool>({true, false}));

	auto* Friends = NewObject<UESteamFriendsSubsystem>(Game.Get());
	int32 Requests = 0;
	auto Joins = Bus->RegisterListener(FGameplayTag::RequestGameplayTag(TEXT("Extended.Steam.RichPresenceJoinRequested")),
		[&Requests](FGameplayTag, const FInstancedStruct& Payload) { if (!Payload.IsValid()) ++Requests; });
	Friends->HandleRichPresenceJoin(FESteamId(), TEXT("invalid"));
	Friends->HandleRichPresenceJoin(FESteamId(42), TEXT(" "));
	Friends->HandleRichPresenceJoin(FESteamId(42), TEXT("synthetic secret"));
	Friends->HandleRichPresenceJoin(FESteamId(42), TEXT("synthetic secret"));
	Joins.Unregister();
	TestEqual(TEXT("Two distinct actions carry no friend ID or connection string"), Requests, 2);

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
	TArray<bool> States;
	auto OverlayListener = Bus->RegisterListener<FEFPlatformOverlayMessage>(EFPlatformMessages::OverlayChanged,
		[&States](FGameplayTag, const FEFPlatformOverlayMessage& Message)
		{
			if (Message.Provider == TEXT("Steam")) States.Add(Message.bActive);
		});
	Friends->HandleOverlayChange(false);
	Friends->HandleOverlayChange(true);
	Friends->HandleOverlayChange(true);
	Friends->HandleSteamClientShutdown();
	Friends->HandleOverlayChange(false);
	OverlayListener.Unregister();
	TestTrue(TEXT("One shared overlay edge on open and client loss"), States == TArray<bool>({true, false}));
#endif
	return true;
}

#endif
