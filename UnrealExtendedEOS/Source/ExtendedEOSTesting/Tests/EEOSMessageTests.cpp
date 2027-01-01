// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "EFFoundationVersion.h"

#if WITH_DEV_AUTOMATION_TESTS && EF_FOUNDATION_VERSION_AT_LEAST(1, 16)

#include "Auth/EEOSAuthSubsystem.h"
#include "CustomInvites/EEOSCustomInvitesSubsystem.h"
#include "Matchmaking/EEOSMatchmakingSubsystem.h"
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

	auto* Invites = NewObject<UEEOSCustomInvitesSubsystem>(Game.Get());
	const auto Pending = FGameplayTag::RequestGameplayTag(TEXT("Extended.EOS.PendingInvitesChanged"));
	const auto* InviteContract = EFMessages::Find(Pending.GetTagName());
	TestTrue(TEXT("Pending counts remain local"), InviteContract && InviteContract->AnalyticsFields.IsEmpty());
	TArray<FEEOSPendingInvitesMessage> Badges;
	auto Inbox = Bus->RegisterListener<FEEOSPendingInvitesMessage>(Pending,
		[&Badges](FGameplayTag, const FEEOSPendingInvitesMessage& Message) { Badges.Add(Message); });
	Invites->HandleCustomInviteReceived(TEXT("synthetic-sender"), TEXT("id"), TEXT("private"));
	Invites->HandleCustomInviteReceived(TEXT("synthetic-sender"), TEXT("id"), TEXT("private"));
	Invites->HandleRequestToJoinReceived(TEXT("synthetic-requester"));
	Invites->HandleRequestToJoinReceived(TEXT("synthetic-requester"));
	Invites->HandleCustomInviteAcceptedOverlay(TEXT("synthetic-sender"), TEXT("older-id"), TEXT("private"));
	TestEqual(TEXT("A stale overlay acceptance keeps the replacement pending"), Invites->GetPendingInviteCount(), 1);
	Invites->HandleCustomInviteRejectedOverlay(TEXT("synthetic-sender"));
	Invites->HandleCustomInviteRejectedOverlay(TEXT("synthetic-sender"));
	Inbox.Unregister();
	TestTrue(TEXT("Badge counts track new, repeated and dismissed notifications"),
		Badges.Num() == 3 && Badges[0].InviteCount == 1 && Badges[0].JoinRequestCount == 0 &&
		Badges[1].InviteCount == 1 && Badges[1].JoinRequestCount == 1 &&
		Badges[2].InviteCount == 0 && Badges[2].JoinRequestCount == 1);

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	auto* Matchmaking = NewObject<UEEOSMatchmakingSubsystem>(Game.Get());
	int32 Offers = 0;
	auto Matches = Bus->RegisterListener<FEFPlatformMatchFoundMessage>(EFPlatformMessages::MatchFound,
		[&Offers](FGameplayTag, const FEFPlatformMatchFoundMessage& Message)
		{
			if (Message.Provider == TEXT("EOS")) ++Offers;
		});
	Matchmaking->CycleContext = Matchmaking->CaptureEOSContext();
	Matchmaking->bIsMatchmaking = true;
	Matchmaking->CycleRequestId = 10;
	Matchmaking->OfferRequestId = 11;
	Matchmaking->SelectedResultIndex = 0;
	Matchmaking->NotifyMatchIfCurrent(9, 11);
	Matchmaking->NotifyMatchIfCurrent(10, 9);
	TestEqual(TEXT("Retired cycle and offer skipped"), Offers, 0);
	Matchmaking->NotifyMatchIfCurrent(10, 11);
	Matchmaking->NotifyMatchIfCurrent(10, 11);
	Matchmaking->OfferRequestId = 12;
	Matchmaking->NotifyMatchIfCurrent(10, 12);
	Matches.Unregister();
	TestEqual(TEXT("Only one shared result per active offer"), Offers, 2);
#endif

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
