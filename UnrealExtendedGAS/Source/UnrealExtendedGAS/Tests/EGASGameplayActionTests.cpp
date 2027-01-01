// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EGASAbilitySystemComponent.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EGASMessages.h"
#endif
#include "EGASTaggedActionTestAbility.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Messages/EFGameplayAction.h"
#include "Messages/EFMessageSubsystem.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGASGameplayActionTest, "UnrealExtendedGAS.Actions.AbilityCommitted",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGASGameplayActionTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UWorld* World = Game.GetWorld();
	UEFMessageSubsystem* Messages = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("Test world"), World) || !TestNotNull(TEXT("Message bus"), Messages))
	{
		return false;
	}
	World->SetGameInstance(Game.Get());
	AActor* Owner = World->SpawnActor<AActor>();
	AActor* Avatar = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("ASC owner"), Owner) || !TestNotNull(TEXT("Avatar"), Avatar))
	{
		return false;
	}

	UEGASAbilitySystemComponent* ASC = NewObject<UEGASAbilitySystemComponent>(Owner);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(Owner, Avatar);
	if (!ASC->HasBegunPlay())
	{
		ASC->BeginPlay();
	}
	ASC->InitAbilityActorInfo(Owner, Avatar);

	TArray<FEFGameplayAction> Actions;
	FEFMessageListenerHandle Listener = Messages->RegisterListener<FEFGameplayAction>(
		EFGameplayActions::Channel, [&Actions](FGameplayTag, const FEFGameplayAction& Action)
		{
			Actions.Add(Action);
		});

	// A raw gameplay event named like an action is still just input, even through the multicast path.
	const FGameplayTag Tag = EFGameplayActions::AbilityCommitted;
	const FGameplayTagContainer EventTags(Tag);
	int32 Events = 0;
	const FDelegateHandle EventHandle = ASC->AddGameplayEventTagContainerDelegate(EventTags,
		FGameplayEventTagMulticastDelegate::FDelegate::CreateLambda([&Events](FGameplayTag, const FGameplayEventData*) { ++Events; }));
	ASC->ServerSendGameplayEvent(Tag, true, FGameplayEventData());
	TestEqual(TEXT("Server handles its multicast exactly once"), Events, 1);
	ASC->ServerSendGameplayEvent(Tag, false, FGameplayEventData());
	TestEqual(TEXT("The server-only path also handles one event"), Events, 2);
	ASC->RemoveGameplayEventTagContainerDelegate(EventTags, EventHandle);
	TestEqual(TEXT("Raw gameplay events produce no action"), Actions.Num(), 0);

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	TArray<FEGASAbilityGrantedMessage> Grants;
	auto GrantListener = Messages->RegisterListener<FEGASAbilityGrantedMessage>(EGASMessages::AbilityGranted,
		[&](FGameplayTag, const FEGASAbilityGrantedMessage& Grant) { Grants.Add(Grant); });
	TestFalse(TEXT("An empty grant is rejected"), ASC->GrantAbility(nullptr).IsValid());
	const auto Granted = ASC->GrantAbility(UEGASTaggedActionTestAbility::StaticClass(), 3);
	TestTrue(TEXT("Granted a live spec"), Granted.IsValid() && ASC->FindAbilitySpecFromHandle(Granted));
	ASC->RevokeAbility(Granted);
	GrantListener.Unregister();
	TestTrue(TEXT("One authoritative grant with spec metadata"), Grants.Num() == 1 && Grants[0].Owner == Owner &&
		Grants[0].Level == 3 && Grants[0].AssetTags.Num() == 2 && Grants[0].Handle == Granted);
	TestEqual(TEXT("Granting or revoking does not commit"), Actions.Num(), 0);
	TArray<FEGASAbilityEndedMessage> Endings;
	auto EndListener = Messages->RegisterListener<FEGASAbilityEndedMessage>(EGASMessages::AbilityEnded,
		[&](FGameplayTag, const FEGASAbilityEndedMessage& Message) { Endings.Add(Message); });
#endif

	// A predicted commit on a proxy is not authoritative even with valid asset tags.
	UGameplayAbility* Ability = GetMutableDefault<UEGASTaggedActionTestAbility>();
	TestEqual(TEXT("Two independent source tags"), Ability->GetAssetTags().Num(), 2);
	Owner->SetRole(ROLE_AutonomousProxy);
	Avatar->SetRole(ROLE_AutonomousProxy);
	ASC->AbilityCommittedCallbacks.Broadcast(Ability);
	TestEqual(TEXT("Client prediction does not publish"), Actions.Num(), 0);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	ASC->AbilityEndedCallbacks.Broadcast(Ability);
	TestEqual(TEXT("Predicted ability end stays local"), Endings.Num(), 0);
#endif
	Owner->SetRole(ROLE_Authority);
	Avatar->SetRole(ROLE_Authority);
	ASC->AbilityCommittedCallbacks.Broadcast(Ability);
	if (TestEqual(TEXT("Reinitializing actor info cannot duplicate a commit"), Actions.Num(), 1))
	{
		TestTrue(TEXT("Action identifies a committed ability"), Actions[0].ActionTag == Tag);
		TestTrue(TEXT("Avatar gets credit"), Actions[0].Instigator == Avatar);
		TestEqual(TEXT("Class identifies the ability"), Actions[0].ContextName, Ability->GetClass()->GetFName());
		TestTrue(TEXT("Asset tags are preserved"), Actions[0].SourceTags == Ability->GetAssetTags());
	}

	ASC->AbilityEndedCallbacks.Broadcast(Ability);
	TestEqual(TEXT("Per-tag end delegates cannot duplicate the action"), Actions.Num(), 1);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	TestTrue(TEXT("Two tags yield one authoritative end"), Endings.Num() == 1 && Endings[0].Owner == Owner &&
		Endings[0].AbilityClass == Ability->GetClass()->GetFName() && Endings[0].AssetTags == Ability->GetAssetTags());
#endif

	ASC->InitAbilityActorInfo(Owner, nullptr);
	ASC->AbilityCommittedCallbacks.Broadcast(Ability);
	if (TestEqual(TEXT("A second commit is a separate action"), Actions.Num(), 2))
	{
		TestTrue(TEXT("Owner gets credit without an avatar"), Actions[1].Instigator == Owner);
	}
	ASC->EndPlay(EEndPlayReason::RemovedFromWorld);
	ASC->AbilityCommittedCallbacks.Broadcast(Ability);
	TestEqual(TEXT("EndPlay stops publishing"), Actions.Num(), 2);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	ASC->AbilityEndedCallbacks.Broadcast(Ability);
	EndListener.Unregister();
	TestEqual(TEXT("EndPlay unbound the end callback"), Endings.Num(), 1);
#endif
	Listener.Unregister();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
