// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "EFSettingsTestAccess.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"
#include "ModularSettings/Async/EFWaitModularSettingsChange.h"
#include "ModularSettings/Async/EFWaitModularSettingsPendingChanges.h"
#include "ModularSettings/EFModularSettingsLibrary.h"
#include "ModularSettings/UI/SettingsStepper/EFSettingsWidgetStepper.h"
#include "NativeGameplayTags.h"

namespace EFSettingsRowTest
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Choice, "Extended.Test.SettingsRow.Choice");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Toggle, "Extended.Test.SettingsRow.Toggle");

	static UEFModularSettingsMultiSelect* AddChoice(const FEFSettingsFixture& Fixture)
	{
		UEFModularSettingsMultiSelect* Setting = Fixture.Make<UEFModularSettingsMultiSelect>(Choice);
		Setting->Values = { TEXT("A"), TEXT("B"), TEXT("C") };
		Setting->DefaultValue = TEXT("A");
		Fixture.Subsystem->RegisterSetting(Setting);
		return Setting;
	}

	/** A stepper row that waits for the page's Apply. It is driven without a window: the page's part is played here. */
	static UEFSettingsWidgetStepper* MakeRow(const FEFSettingsFixture& Fixture, const FGameplayTag& Tag)
	{
		UEFSettingsWidgetStepper* Row = NewObject<UEFSettingsWidgetStepper>(Fixture.Game.GetWorld());
		Row->PreviousButton = NewObject<UButton>(Row);
		Row->NextButton = NewObject<UButton>(Row);
		Row->ValueText = NewObject<UTextBlock>(Row);
		FEFSettingsTestAccess::SetUpRow(*Row, Tag, EEFSettingConfirmationType::OnConfirm);
		return Row;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLocalSettingsBeforeWorldTest, "UnrealExtendedFramework.ModularSettings.LocalBeforeWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFLocalSettingsBeforeWorldTest::RunTest(const FString&)
{
	using namespace EFSettingsRowTest;
	auto* Local = NewObject<UEFModularSettingsSubsystem>(NewObject<UGameInstance>());
	auto* Source = NewObject<UEFModularSettingsMultiSelect>(Local);
	Source->SettingTag = Choice;
	Local->RegisterSetting(Source);
	auto* Sibling = NewObject<UEFModularSettingsBool>(Local);
	Sibling->SettingTag = Toggle;
	TestNull(TEXT("Game instance has no world yet"), Source->GetWorld());
	TestNull(TEXT("Missing setting stays local"), UEFModularSettingsLibrary::GetModularSetting(Source, Toggle, EEFSettingsSource::Local));
	Local->RegisterSetting(Sibling);
	TestTrue(TEXT("Resolve a sibling through the registering subsystem"),
		UEFModularSettingsLibrary::GetModularSetting(Source, Toggle, EEFSettingsSource::Local) == Sibling);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsListenersTest, "UnrealExtendedFramework.ModularSettings.Listeners",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsListenersTest::RunTest(const FString&)
{
	FEFSettingsFixture Fixture;
	auto* World = Fixture.Game.GetWorld();
	auto* Change = UEFWaitModularSettingsChange::WaitForModularSettingsChange(World, EFSettingsRowTest::Choice);
	auto* Pending = UEFWaitModularSettingsPendingChanges::WaitForModularSettingsPendingChanges(World);
	auto& Delegate = Fixture.Subsystem->OnSettingsChanged;
	auto Bound = [&Delegate](UEFSettingsListener* Node)
	{
		return Delegate.IsAlreadyBound(Node, &UEFSettingsListener::OnSettingChanged);
	};
	Change->Activate();
	Pending->Activate();
	TestTrue(TEXT("Both nodes register with the game and listen"), Change->IsActive() && Pending->IsActive() && Bound(Change) && Bound(Pending));
	Change->Cancel();
	TestFalse(TEXT("Cancel removes both the delegate and retry ticker"), Change->IsActive() || Bound(Change) || Change->RefreshHandle.IsValid());
	TestTrue(TEXT("The other node keeps listening"), Pending->IsActive() && Bound(Pending));
	Pending->OnWorldCleanup(World, true, true);
	TestFalse(TEXT("A listener never survives its world"), Pending->IsActive() || Bound(Pending) || Pending->RefreshHandle.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsRowTest, "UnrealExtendedFramework.ModularSettings.Row",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsRowTest::RunTest(const FString&)
{
	using namespace EFSettingsRowTest;
	FEFSettingsFixture Fixture;
	UEFModularSettingsMultiSelect* Setting = AddChoice(Fixture);
	FEFSettingsTestAccess::LoadAndApply(*Fixture.Subsystem);
	UEFSettingsWidgetStepper* Row = MakeRow(Fixture, Choice);

	// A page that is kept and shown again constructs its rows again.
	Row->NativeConstruct();
	Row->NativeDestruct();
	Row->NativeConstruct();
	TestEqual(TEXT("the row shows the option"), Row->ValueText->GetText().ToString(), FString(TEXT("A")));
	Row->NextButton->OnClicked.Broadcast();
	TestEqual(TEXT("one click is one step"), Setting->GetValueAsString(), FString(TEXT("B")));
	TestEqual(TEXT("shown at once"), Row->ValueText->GetText().ToString(), FString(TEXT("B")));
	TestTrue(TEXT("waiting for the page's Apply"), Fixture.Subsystem->HasPendingChanges());
	Fixture.Subsystem->RevertPendingChanges();
	TestEqual(TEXT("a cancelled change leaves the row"), Row->ValueText->GetText().ToString(), FString(TEXT("A")));

	Setting->SetOptionLocked(TEXT("B"), true);
	auto Step = [&](int32 Amount, bool bWrap)
	{
		UEFModularSettingsLibrary::AdjustModularIndex(Fixture.Game.GetWorld(), Choice, Amount, bWrap, EEFSettingsSource::Local, nullptr, false);
		return Setting->GetValueAsString();
	};
	TestEqual(TEXT("A large forward step wraps around selectable options"), Step(MAX_int32, true), FString(TEXT("C")));
	TestEqual(TEXT("The most negative step also wraps safely"), Step(MIN_int32, true), FString(TEXT("C")));
	TestEqual(TEXT("Without wrap a large step stops at the first available option"), Step(MIN_int32, false), FString(TEXT("A")));
	Setting->SetOptionLocked(TEXT("B"), false);
	Fixture.Subsystem->RevertPendingChanges();

	// What the device rules say.
	FEFModularSettingDeviceRule Rule;
	TArray<FString> Warnings;
	Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	Rule.Availability = EEFSettingAvailability::Hidden;
	Setting->ApplyDeviceRule(&Rule, Warnings);
	Row->RefreshFromSetting();
	TestTrue(TEXT("a setting hidden on this device has no row"), Row->GetVisibility() == ESlateVisibility::Collapsed);

	Rule.Availability = EEFSettingAvailability::Locked;
	Setting->ApplyDeviceRule(&Rule, Warnings);
	Row->RefreshFromSetting();
	TestTrue(TEXT("a locked one has, as the page had it"), Row->GetVisibility() == ESlateVisibility::SelfHitTestInvisible);
	TestFalse(TEXT("which cannot be changed"), Row->GetIsEnabled());

	Setting->ApplyDeviceRule(nullptr, Warnings);
	Row->RefreshFromSetting();
	TestTrue(TEXT("a free one can"), Row->GetIsEnabled());

	Row->NativeDestruct();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsUnconfirmedChangeTest, "UnrealExtendedFramework.ModularSettings.UnconfirmedChange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsUnconfirmedChangeTest::RunTest(const FString&)
{
	using namespace EFSettingsRowTest;
	FEFSettingsFixture Fixture;
	Fixture.WriteFile(FEFSettingsTestAccess::LocalSlot, Choice, TEXT("B"));
	UEFModularSettingsMultiSelect* Setting = AddChoice(Fixture);
	UEFModularSettingsBool* Other = Fixture.Make<UEFModularSettingsBool>(Toggle);
	Fixture.Subsystem->RegisterSetting(Other);
	FEFSettingsTestAccess::LoadAndApply(*Fixture.Subsystem);

	// One row waits for Apply while another one is applied at once, which saves.
	const UObject* World = Fixture.Game.GetWorld();
	TestTrue(TEXT("the change is taken"), UEFModularSettingsLibrary::SetModularSelectedIndex(World, Choice, 2, EEFSettingsSource::Local, nullptr, /*bApplyImmediately*/ false));
	Other->SetValue(true);
	Other->SaveCurrentValue();
	const UEFSettingsSaveGame* Save = FEFSettingsTestAccess::BuildConfirmedSave(*Fixture.Subsystem);
	TestEqual(TEXT("the applied setting is written"), Save->StoredSettings.FindRef(Toggle), FString(TEXT("true")));
	TestEqual(TEXT("the waiting one is not"), Save->StoredSettings.FindRef(Choice), FString(TEXT("B")));

	Fixture.Subsystem->ApplyAllChanges();
	TestEqual(TEXT("until it is confirmed"), Fixture.ReadLocal(Choice), FString(TEXT("C")));
	TestEqual(TEXT("in effect"), Setting->GetValueAsString(), FString(TEXT("C")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsRowSourcesTest, "UnrealExtendedFramework.ModularSettings.RowSources",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsRowSourcesTest::RunTest(const FString&)
{
	using namespace EFSettingsRowTest;
	FEFSettingsFixture Fixture;
	auto* Local = AddChoice(Fixture);
	FEFSettingsTestAccess::LoadAndApply(*Fixture.Subsystem);
	auto* World = Fixture.Game.GetWorld();
	auto* Controller = World->SpawnActor<APlayerController>();
	Controller->SetAsLocalPlayerController();
	auto* Player = NewObject<ULocalPlayer>(GEngine);
	Player->SwitchController(Controller);
	auto* Row = MakeRow(Fixture, Choice);
	Row->SetOwningPlayer(Controller);
	Row->NativeConstruct();
	TestTrue(TEXT("Auto starts with the Local fallback"), Row->ShownSetting.Get() == Local);

	// The controller and widget survive replacement of their player's replicated settings.
	auto AttachPlayerState = [&](int32 Index)
	{
		auto* State = World->SpawnActor<APlayerState>();
		auto* Component = FEFSettingsTestAccess::AddPlayerComponent(*State, false);
		Component->AddMultiSelectSetting(Choice, FText(), TEXT("Test"), Local->Values, {}, 0, Index);
		Controller->PlayerState = State;
		return Component;
	};
	auto* First = AttachPlayerState(1);
	// Drive exactly the real-time callback, without advancing the world's timers.
	Row->CheckSettingSource();
	TestEqual(TEXT("A late Player row supersedes Local"), Row->ValueText->GetText().ToString(), FString(TEXT("B")));
	auto* Second = AttachPlayerState(2);
	First->OnSettingChanged.Broadcast(First->GetSettingByTag(Choice));
	Row->NextButton->OnClicked.Broadcast();
	TestFalse(TEXT("Input from a stale row cannot edit the new player"), Second->HasPendingChanges());
	TestEqual(TEXT("The replacement is shown"), Row->ValueText->GetText().ToString(), FString(TEXT("C")));
	Second->RequestPendingChange(Choice, TEXT("B"));
	TestEqual(TEXT("The new component is bound"), Row->ValueText->GetText().ToString(), FString(TEXT("B")));
	Controller->PlayerState = nullptr;
	Row->CheckSettingSource();
	TestEqual(TEXT("Auto returns to Local"), Row->ValueText->GetText().ToString(), FString(TEXT("A")));
	Row->NativeDestruct();
	TestFalse(TEXT("No further polling"), Row->SourceWatch.IsValid());
	Controller->Player = nullptr;
	Player->PlayerController = nullptr;
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
