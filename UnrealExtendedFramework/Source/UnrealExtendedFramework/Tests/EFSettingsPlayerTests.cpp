// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EFSettingsTestAccess.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFFrameworkMessages.h"
#include "Messages/EFMessageSubsystem.h"
#endif
#include "ModularSettings/Components/EFPlayerSettingsStorage.h"
#include "ModularSettings/Components/EFWorldSettingsComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "ModularSettings/Settings/Examples/EFInputSettings.h"
#include "NativeGameplayTags.h"
#include "Systems/Input/EFInputDeviceProfiles.h"

namespace EFSettingsPlayerTest
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Amount, "Extended.Test.PlayerSettings.Amount");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Toggle, "Extended.Test.PlayerSettings.Toggle");

	/**
	 * One player's settings on three machines: the server, the player's own client and somebody else's client. A
	 * component on the local controller represents the owner. The copies on the other machines sit on a
	 * player state no controller here owns.
	 */
	struct FMachines
	{
		UEFPlayerSettingsComponent* Server = nullptr;
		UEFPlayerSettingsComponent* Owner = nullptr;
		UEFPlayerSettingsComponent* Other = nullptr;

		explicit FMachines(const FEFSettingsFixture& Fixture)
		{
			UWorld* World = Fixture.Game.GetWorld();
			Server = FEFSettingsTestAccess::AddPlayerComponent(*World->SpawnActor<APlayerState>(), /*bBeginPlay*/ false);

			APlayerController* Controller = World->SpawnActor<APlayerController>();
			// Match GameModeBase's local login. Without a net driver UE 5.8 no longer infers this from standalone mode.
			Controller->SetAsLocalPlayerController();
			Controller->SetRole(ROLE_AutonomousProxy);
			Owner = FEFSettingsTestAccess::AddPlayerComponent(*Controller, /*bBeginPlay*/ true);

			APlayerState* Copy = World->SpawnActor<APlayerState>();
			Copy->SetRole(ROLE_SimulatedProxy);
			Other = FEFSettingsTestAccess::AddPlayerComponent(*Copy, /*bBeginPlay*/ true);
		}

		void Replicate() const
		{
			FEFSettingsTestAccess::Replicate(*Server, *Owner);
			FEFSettingsTestAccess::Replicate(*Server, *Other);
		}

		static FString ValueOf(const UEFPlayerSettingsComponent* Component, const FGameplayTag& Tag)
		{
			const UEFModularSettingsBase* Setting = Component->GetSettingByTag(Tag);
			return Setting ? Setting->GetValueAsString() : FString(TEXT("no setting"));
		}
	};
}

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsScopedCommitTest, "UnrealExtendedFramework.ModularSettings.ScopedCommits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsScopedCommitTest::RunTest(const FString&)
{
	using namespace EFSettingsPlayerTest;
	FEFSettingsFixture Fixture;
	Fixture.Game.GetWorld()->SetGameInstance(Fixture.Game.Get());
	const FMachines Machines(Fixture);
	auto* Bus = Fixture.Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus) return false;
	const auto Changed = MakeShared<int32>(0);
	auto Subscription = Bus->RegisterListenerFrom<FEFSettingCommittedMessage>(Machines.Server,
		EFFrameworkMessages::PlayerSettingCommitted, [Changed](FGameplayTag, const FEFSettingCommittedMessage& Message)
		{
			if (Message.SettingTag == Toggle.GetTag()) ++*Changed;
		});
	const auto Echoes = MakeShared<int32>(0);
	auto ClientSubscription = Bus->RegisterListenerFrom<FEFSettingCommittedMessage>(Machines.Owner,
		EFFrameworkMessages::PlayerSettingCommitted, [Echoes](FGameplayTag, const FEFSettingCommittedMessage&) { ++*Echoes; });
	TestTrue(TEXT("Player scopes registered"), Subscription.IsValid() && ClientSubscription.IsValid());
	Machines.Server->AddBoolSetting(Toggle, FText(), TEXT("Test"), false, false);
	Machines.Replicate();
	TestTrue(TEXT("Draft accepted"), Machines.Server->RequestPendingChange(Toggle, TEXT("true")));
	TestEqual(TEXT("Registration, replication and drafts are silent"), *Changed, 0);
	Machines.Server->ApplyPendingChanges();
	Machines.Replicate();
	Machines.Server->RequestUpdateSetting(Toggle, TEXT("true"));
	TestEqual(TEXT("One authority commit even with identical retry"), *Changed, 1);
	Machines.Server->RequestUpdateSetting(Toggle, TEXT("false"), true);
	TestEqual(TEXT("Authority-local restoration is silent"), *Changed, 1);
	Machines.Server->RequestUpdateSetting(Toggle, TEXT("true"));
	TestEqual(TEXT("New authority change"), *Changed, 2);
	Machines.Replicate();
	TestTrue(TEXT("Owner applies its local file"), Machines.Owner->RequestUpdateSetting(Toggle, TEXT("false"), true));
	TestEqual(TEXT("No server commit before validation"), *Changed, 2);
	const int32 Request = FEFSettingsTestAccess::GetLastRequest(*Machines.Owner);
	FEFSettingsTestAccess::ReceiveChange(*Machines.Server, *Machines.Owner, Toggle, TEXT("false"), Request);
	Machines.Replicate();
	TestEqual(TEXT("Accepting the remote value changes authority state once"), *Changed, 3);
	TestEqual(TEXT("File reads and replication never publish on the client"), *Echoes, 0);
	ClientSubscription.Unregister();
	Subscription.Unregister();
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsPlayerOwnershipTest, "UnrealExtendedFramework.ModularSettings.PlayerOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsPlayerOwnershipTest::RunTest(const FString&)
{
	using namespace EFSettingsPlayerTest;
	FEFSettingsFixture Fixture;
	const FMachines Machines(Fixture);

	TestTrue(TEXT("the owner's copy is the local player's"), Machines.Owner->IsLocalPlayerComponent());
	TestTrue(TEXT("and knows the controller"), Machines.Owner->GetLocalController() == Machines.Owner->GetOwner());
	TestFalse(TEXT("the server's copy is nobody's there"), Machines.Server->IsLocalPlayerComponent());
	TestFalse(TEXT("nor is the other client's"), Machines.Other->IsLocalPlayerComponent());

	Machines.Server->AddBoolSetting(Toggle, FText(), TEXT("Test"), false, false);
	Machines.Replicate();
	TestTrue(TEXT("Server and local owner can edit"), Machines.Server->CanEditSettings() && Machines.Owner->CanEditSettings());
	TestFalse(TEXT("Another client's copy is read-only"), Machines.Other->CanEditSettings());
	TestFalse(TEXT("No foreign drafts"), Machines.Other->RequestPendingChange(Toggle, TEXT("true")));
	TestFalse(TEXT("No foreign immediate edits"), Machines.Other->RequestUpdateSetting(Toggle, TEXT("true")));
	TestFalse(TEXT("No pending change remains"), Machines.Other->HasPendingChanges());
	TestEqual(TEXT("No RPC for somebody else's copy"), FEFSettingsTestAccess::GetLastRequest(*Machines.Other), 0);
	TestEqual(TEXT("Other client keeps the replicated value"), FMachines::ValueOf(Machines.Other, Toggle), FString(TEXT("false")));

	// A setting that works on the controller must not touch the machine of another player.
	const UEFModularSettingsBase* AtOwner = NewObject<UEFMouseSensitivitySetting>(Machines.Owner);
	const UEFModularSettingsBase* AtServer = NewObject<UEFMouseSensitivitySetting>(Machines.Server);
	TestEqual(TEXT("one controller to change at the owner's"), AtOwner->GetAffectedPlayerControllers().Num(), 1);
	TestEqual(TEXT("none at the server"), AtServer->GetAffectedPlayerControllers().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsPlayerSavingTest, "UnrealExtendedFramework.ModularSettings.PlayerSaving",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsPlayerSavingTest::RunTest(const FString&)
{
	using namespace EFSettingsPlayerTest;
	FEFSettingsFixture Fixture;
	Fixture.WriteFile(FEFSettingsTestAccess::PlayerSlot, Toggle, TEXT("true"));
	const FMachines Machines(Fixture);

	Machines.Server->AddFloatSetting(Amount, FText(), TEXT("Test"), 0.f, 0.f, 0.f, 1.f);
	Machines.Server->AddBoolSetting(Toggle, FText(), TEXT("Test"), false, false);
	Machines.Replicate();
	TestEqual(TEXT("a setting added while playing takes the saved value"), FMachines::ValueOf(Machines.Owner, Toggle), FString(TEXT("true")));
	TestEqual(TEXT("only at the player's own machine until the server has it"), FMachines::ValueOf(Machines.Other, Toggle), FString(TEXT("false")));

	TestTrue(TEXT("a change is accepted"), Machines.Owner->RequestUpdateSetting(Amount, TEXT("0.75")));
	TestTrue(TEXT("The write waits for the slider to settle"), Machines.Owner->GetPlayerSaveStatus() == EEFSettingsSaveStatus::Queued);
	FEFSettingsTestAccess::EndPlay(*Machines.Owner);
	TestTrue(TEXT("End play reports a completed write"), Machines.Owner->GetPlayerSaveStatus() == EEFSettingsSaveStatus::Saved);
	TestTrue(TEXT("and written although the player leaves at once"), FMath::IsNearlyEqual(FCString::Atof(*Fixture.ReadPlayer(Amount)), 0.75f));
	TestEqual(TEXT("with everything that was in the file"), Fixture.ReadPlayer(Toggle), FString(TEXT("true")));

	// An unreadable file belongs to this player's slot. Even a forced write must wait for its backup.
	APlayerController* Controller = Fixture.Game.GetWorld()->SpawnActor<APlayerController>();
	Controller->SetAsLocalPlayerController();
	Controller->SetRole(ROLE_AutonomousProxy);
	constexpr int32 User = 7;
	const FString Slot = EFPlayerSettingsStorage::Slot(User, FEFSettingsTestAccess::PlayerSlot);
	const FString Backup = EFSettingsSlots::GetUnreadableSlotName(Slot);
	UGameplayStatics::DeleteGameInSlot(Backup, User);
	TestTrue(TEXT("seed a foreign secondary file"), UGameplayStatics::SaveGameToSlot(NewObject<UEFDeviceControlsSave>(), Slot, User));
	TArray<uint8> Before, After;
	TestTrue(TEXT("read the player file"), UGameplayStatics::LoadDataFromSlot(Before, Slot, User));
	UEFPlayerSettingsComponent* Player = FEFSettingsTestAccess::AddPlayerComponent(*Controller, /*bBeginPlay*/ true, /*bFailBackup*/ true, User);
	FEFSettingsTestAccess::WritePlayer(*Player);
	TestTrue(TEXT("Blocked save has a visible failure status"), Player->GetPlayerSaveStatus() == EEFSettingsSaveStatus::Failed);
	TestFalse(TEXT("Retry still respects the unreadable slot"), Player->RetryPlayerSettingsSave());
	TestFalse(TEXT("backup failed initially"), UGameplayStatics::DoesSaveGameExist(Backup, User));
	TestTrue(TEXT("player write is blocked"), UGameplayStatics::LoadDataFromSlot(After, Slot, User) && After == Before);
	FEFSettingsTestAccess::FailBackup(*Player, false);
	FEFSettingsTestAccess::EndPlay(*Player);
	TestTrue(TEXT("player retry kept the original"), UGameplayStatics::LoadDataFromSlot(After, Backup, User) && After == Before);
	TestTrue(TEXT("a verified backup still requires explicit recovery"), UGameplayStatics::LoadDataFromSlot(After, Slot, User) && After == Before);
	TestEqual(TEXT("the first user's slot was untouched"), Fixture.ReadPlayer(Toggle), FString(TEXT("true")));
	UGameplayStatics::DeleteGameInSlot(Backup, User);
	UGameplayStatics::DeleteGameInSlot(Slot, User);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsPlayerProfileTest, "UnrealExtendedFramework.ModularSettings.PlayerProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsPlayerProfileTest::RunTest(const FString&)
{
	using namespace EFSettingsPlayerTest;
	using Access = FEFSettingsTestAccess;
	{
		FEFSettingsFixture Fixture;
		Fixture.WriteFile(Access::PlayerSlot, Toggle, TEXT("true"));
		const FMachines Machines(Fixture);
		auto& Owner = *Machines.Owner;
		Access::SetPlatformUser(Owner, 1);
		Machines.Server->AddBoolSetting(Toggle, FText(), TEXT("Test"), false, false);
		Machines.Replicate();
		TestEqual(TEXT("Deferred values stay with their original user"), FMachines::ValueOf(&Owner, Toggle), FString(TEXT("false")));
		Access::SetPlatformUser(Owner, 0);
		Owner.TryApplyPendingValues();
		TestEqual(TEXT("The owner can still take the value"), FMachines::ValueOf(&Owner, Toggle), FString(TEXT("true")));
		TestTrue(TEXT("An edit queues a save"), Owner.RequestUpdateSetting(Toggle, TEXT("false")));
		Access::SetPlatformUser(Owner, 1);
		Access::Flush(Owner);
		Access::EndPlay(Owner);
		TestEqual(TEXT("A delayed write after a user switch cannot replace the first user's file"), Fixture.ReadPlayer(Toggle), FString(TEXT("true")));
	}
	{
		FEFSettingsFixture Fixture;
		// A valid but incompatible save exercises the failure path without feeding invalid bytes to the engine.
		const FString Slot = Access::PlayerSlot;
		if (!TestTrue(TEXT("Set up a file of a different type"), UGameplayStatics::SaveGameToSlot(NewObject<UEFDeviceControlsSave>(), Slot, 0))) return false;
		AddExpectedMessage(TEXT("cannot be read, so the settings start from their defaults"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
		const FMachines Machines(Fixture);
		Machines.Server->AddBoolSetting(Toggle, FText(), TEXT("Test"), false, false);
		Machines.Replicate();
		Machines.Owner->RequestUpdateSetting(Toggle, TEXT("true"));
		Machines.Owner->SavePlayerSettings();
		TestNotNull(TEXT("A failed read leaves the original intact"), Cast<UEFDeviceControlsSave>(UGameplayStatics::LoadGameFromSlot(Slot, 0)));
		TestTrue(TEXT("The independent backup is kept too"), UGameplayStatics::DoesSaveGameExist(EFSettingsSlots::GetUnreadableSlotName(Slot), 0));
		Fixture.WriteFile(Access::PlayerSlot, Toggle, TEXT("false"));
		Machines.Owner->LoadPlayerSettings();
		TestEqual(TEXT("An explicit reload can recover the file"), FMachines::ValueOf(Machines.Owner, Toggle), FString(TEXT("false")));
		Machines.Owner->RequestUpdateSetting(Toggle, TEXT("true"));
		Access::EndPlay(*Machines.Owner);
		TestEqual(TEXT("Writes resume after recovery"), Fixture.ReadPlayer(Toggle), FString(TEXT("true")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsPlayerReplicationTest, "UnrealExtendedFramework.ModularSettings.PlayerReplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsPlayerReplicationTest::RunTest(const FString&)
{
	using namespace EFSettingsPlayerTest;
	FEFSettingsFixture Fixture;
	const FMachines Machines(Fixture);
	Machines.Server->AddFloatSetting(Amount, FText(), TEXT("Test"), 0.f, 0.f, 0.f, 1.f);
	Machines.Replicate();
	const FString Start = FMachines::ValueOf(Machines.Server, Amount);

	// Two quick changes, as a slider makes them. The server has dealt with the first when its answer arrives.
	Machines.Owner->RequestUpdateSetting(Amount, TEXT("0.25"));
	const int32 First = FEFSettingsTestAccess::GetLastRequest(*Machines.Owner);
	Machines.Owner->RequestUpdateSetting(Amount, TEXT("0.5"));
	const int32 Second = FEFSettingsTestAccess::GetLastRequest(*Machines.Owner);
	const FString Newest = FMachines::ValueOf(Machines.Owner, Amount);

	FEFSettingsTestAccess::ReceiveChange(*Machines.Server, *Machines.Owner, Amount, TEXT("0.25"), First);
	Machines.Replicate();
	TestEqual(TEXT("the player's own value does not jump back"), FMachines::ValueOf(Machines.Owner, Amount), Newest);
	TestNotEqual(TEXT("the others see the first change"), FMachines::ValueOf(Machines.Other, Amount), Start);

	FEFSettingsTestAccess::ReceiveChange(*Machines.Server, *Machines.Owner, Amount, TEXT("0.5"), Second);
	Machines.Replicate();
	TestEqual(TEXT("then the second"), FMachines::ValueOf(Machines.Other, Amount), Newest);

	// Refused: out of range on the server.
	Machines.Owner->RequestUpdateSetting(Amount, TEXT("1.0"));
	FEFSettingsTestAccess::ReceiveChange(*Machines.Server, *Machines.Owner, Amount, TEXT("7.0"), FEFSettingsTestAccess::GetLastRequest(*Machines.Owner));
	Machines.Replicate();
	TestNotEqual(TEXT("the player keeps a choice the server refuses"), FMachines::ValueOf(Machines.Owner, Amount), Newest);
	TestEqual(TEXT("which nobody else sees"), FMachines::ValueOf(Machines.Other, Amount), Newest);

	TestTrue(TEXT("a change the server makes itself"), Machines.Server->RequestUpdateSetting(Amount, TEXT("0.125")));
	Machines.Replicate();
	TestEqual(TEXT("reaches the player"), FMachines::ValueOf(Machines.Owner, Amount), FMachines::ValueOf(Machines.Server, Amount));

	// One more setting makes the replicated list longer again; what the clients built stays.
	Machines.Server->AddBoolSetting(Toggle, FText(), TEXT("Test"), true, true);
	Machines.Replicate();
	TestEqual(TEXT("the new setting arrives"), FMachines::ValueOf(Machines.Other, Toggle), FString(TEXT("true")));
	TestEqual(TEXT("beside the old one"), FMachines::ValueOf(Machines.Other, Amount), FMachines::ValueOf(Machines.Server, Amount));

	AddExpectedMessage(TEXT("already belongs to a setting of another kind"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestNull(TEXT("a tag is not used twice"), Machines.Server->AddBoolSetting(Amount, FText(), TEXT("Test"), true, true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsPlayerConfirmTest, "UnrealExtendedFramework.ModularSettings.PlayerConfirm",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsPlayerConfirmTest::RunTest(const FString&)
{
	using namespace EFSettingsPlayerTest;
	FEFSettingsFixture Fixture;
	const FMachines Machines(Fixture);
	UEFPlayerSettingsComponent& Owner = *Machines.Owner;
	Machines.Server->AddFloatSetting(Amount, FText(), TEXT("Test"), 0.f, 0.f, 0.f, 1.f);
	Machines.Server->AddBoolSetting(Toggle, FText(), TEXT("Test"), false, false);
	Machines.Replicate();
	const FString Start = FMachines::ValueOf(&Owner, Amount);

	// A change that waits is only shown: the value replicates and gameplay reads it.
	TestTrue(TEXT("a change can wait"), Owner.RequestPendingChange(Amount, TEXT("0.5")));
	TestTrue(TEXT("and is known to"), Owner.HasPendingChanges());
	TestEqual(TEXT("the value in effect stays"), FMachines::ValueOf(&Owner, Amount), Start);
	TestTrue(TEXT("a row shows the new one"), FMath::IsNearlyEqual(FCString::Atof(*Owner.GetSettingByTag(Amount)->GetShownValue()), 0.5f));
	TestEqual(TEXT("nothing has been sent"), FEFSettingsTestAccess::GetLastRequest(Owner), 0);
	TestFalse(TEXT("a value out of range is refused at once"), Owner.RequestPendingChange(Amount, TEXT("7.0")));

	TestFalse(TEXT("an invalid immediate edit is refused"), Owner.RequestUpdateSetting(Amount, TEXT("7.0")));
	TestTrue(TEXT("the original draft remains valid"), Owner.HasPendingChanges() && Owner.ValidatePendingChanges());
	TestEqual(TEXT("the pending value survives"), Owner.GetSettingByTag(Amount)->GetShownValue(), FString(TEXT("0.5")));
	TestEqual(TEXT("no refused change was sent"), FEFSettingsTestAccess::GetLastRequest(Owner), 0);

	Owner.RevertPendingChanges();
	TestFalse(TEXT("a cancelled change is gone"), Owner.HasPendingChanges());
	TestEqual(TEXT("from the row too"), Owner.GetSettingByTag(Amount)->GetShownValue(), Start);

	Owner.RequestPendingChange(Amount, TEXT("0.5"));
	Owner.RequestPendingChange(Toggle, TEXT("true"));
	Owner.RequestPendingChange(Toggle, TEXT("false"));
	Owner.ApplyPendingChanges();
	TestTrue(TEXT("a confirmed one takes effect"), FMath::IsNearlyEqual(FCString::Atof(*FMachines::ValueOf(&Owner, Amount)), 0.5f));
	TestFalse(TEXT("and no longer waits"), Owner.HasPendingChanges());
	TestEqual(TEXT("one change was sent, not the one that was set back"), FEFSettingsTestAccess::GetLastRequest(Owner), 1);

	Owner.RevertToPreviousSettings();
	TestEqual(TEXT("the last confirmation can be undone"), FMachines::ValueOf(&Owner, Amount), Start);

	Owner.RequestPendingChange(Amount, TEXT("0.5"));
	Owner.RequestUpdateSetting(Amount, TEXT("0.25"));
	TestFalse(TEXT("a change made at once replaces one that waits"), Owner.HasPendingChanges());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsWorldConfirmTest, "UnrealExtendedFramework.ModularSettings.WorldConfirm",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsWorldConfirmTest::RunTest(const FString&)
{
	using namespace EFSettingsPlayerTest;
	FEFSettingsFixture Fixture;
	auto* Actor = Fixture.Game.GetWorld()->SpawnActor<APlayerState>();
	auto* Component = NewObject<UEFWorldSettingsComponent>(Actor);
	Component->RegisterComponent();
	auto* Row = NewObject<UEFModularSettingsMultiSelect>(Component);
	Row->SettingTag = Toggle;
	Row->Values = { TEXT("A"), TEXT("B"), TEXT("C") };
	Row->DefaultValue = TEXT("A");
	Row->SelectedIndex = 0;
	Component->Settings.Add(Row);
	Row->SetOptionLocked(TEXT("C"), true);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	Fixture.Game.GetWorld()->SetGameInstance(Fixture.Game.Get());
	auto* Bus = Fixture.Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus) return false;
	const auto Confirmed = MakeShared<int32>(0);
	auto Listener = Bus->RegisterListenerFrom<FEFSettingCommittedMessage>(Component, EFFrameworkMessages::WorldSettingCommitted,
		[Confirmed](FGameplayTag, const FEFSettingCommittedMessage& Change)
		{
			if (Change.SettingTag == Toggle.GetTag()) ++*Confirmed;
		});
#endif
	TestTrue(TEXT("Authority can stage a world change"), Component->RequestPendingChange(Toggle, TEXT("B")));
	TestFalse(TEXT("Locked replacement is refused"), Component->UpdateSettingValue(Toggle, TEXT("C")));
	TestTrue(TEXT("The first change is still valid"), Component->HasPendingChanges() && Component->ValidatePendingChanges());
	TestEqual(TEXT("The draft is still shown"), Row->GetShownValue(), FString(TEXT("B")));
	Row->SetOptionLocked(TEXT("B"), true);
	TestFalse(TEXT("Validation detects locks acquired since staging"), Component->ValidatePendingChanges());
	Component->ApplyPendingChanges();
	TestTrue(TEXT("A lock during apply leaves the draft available for retry"), Component->HasPendingChanges());
	Row->SetOptionLocked(TEXT("B"), false);
	Component->ApplyPendingChanges();
	TestEqual(TEXT("Apply takes the original draft"), Row->GetValueAsString(), FString(TEXT("B")));
	TestFalse(TEXT("No world changes pending"), Component->HasPendingChanges());
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	Component->UpdateSettingValue(Toggle, TEXT("B"));
	TestEqual(TEXT("One world commit, no draft, refused change or retry"), *Confirmed, 1);
	Listener.Unregister();
#endif
	Actor->SetRole(ROLE_SimulatedProxy);
	TestFalse(TEXT("Clients cannot edit the world"), Component->CanEditSettings());
	TestFalse(TEXT("Client draft rejected"), Component->RequestPendingChange(Toggle, TEXT("A")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
