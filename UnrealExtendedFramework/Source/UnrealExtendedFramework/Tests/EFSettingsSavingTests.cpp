// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EFSettingsTestAccess.h"
#include "ModularSettings/Settings/Examples/EFInputSettings.h"
#include "NativeGameplayTags.h"

namespace EFSettingsSavingTest
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Choice, "Extended.Test.Settings.Choice");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Amount, "Extended.Test.Settings.Amount");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Key, "Extended.Test.Settings.Key");

	static UEFModularSettingsMultiSelect* MakeChoice(const FEFSettingsFixture& Fixture, const TArray<FString>& Options)
	{
		UEFModularSettingsMultiSelect* Setting = Fixture.Make<UEFModularSettingsMultiSelect>(Choice);
		Setting->Values = Options;
		Setting->DefaultValue = TEXT("A");
		return Setting;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsWithoutDefaultTest, "UnrealExtendedFramework.ModularSettings.WithoutDefault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsWithoutDefaultTest::RunTest(const FString&)
{
	using namespace EFSettingsSavingTest;

	// Both used to look for a default that is not there until the stack ran out, at the start of the game.
	FEFSettingsFixture Fixture;
	UEFModularSettingsMultiSelect* Empty = MakeChoice(Fixture, {});
	UEFModularSettingsInput* Unbound = Fixture.Make<UEFModularSettingsInput>(Key);
	Fixture.Subsystem->RegisterSetting(Empty);
	Fixture.Subsystem->RegisterSetting(Unbound);
	FEFSettingsTestAccess::LoadAndApply(*Fixture.Subsystem);

	TestEqual(TEXT("a list without options has no value"), Empty->GetValueAsString(), FString());
	TestFalse(TEXT("a key setting without a key is unbound"), Unbound->CurrentKey.IsValid());

	Unbound->SetValueFromString(TEXT("SpaceBar"));
	TestTrue(TEXT("it takes one"), Unbound->CurrentKey == EKeys::SpaceBar);
	Unbound->ResetToDefault();
	TestFalse(TEXT("and is unbound again after a reset"), Unbound->CurrentKey.IsValid());

	Fixture.Subsystem->SaveToDisk();
	TestEqual(TEXT("nothing is written for the empty list"), Fixture.ReadLocal(Choice), FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsHeldValueTest, "UnrealExtendedFramework.ModularSettings.HeldValue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsHeldValueTest::RunTest(const FString&)
{
	using namespace EFSettingsSavingTest;

	{
		FEFSettingsFixture Fixture;
		Fixture.WriteFile(FEFSettingsTestAccess::LocalSlot, Choice, TEXT("B"));
		UEFModularSettingsMultiSelect* Setting = MakeChoice(Fixture, { TEXT("A"), TEXT("B") });
		Setting->SetOptionLocked(TEXT("B"), true);
		Fixture.Subsystem->RegisterSetting(Setting);
		FEFSettingsTestAccess::LoadAndApply(*Fixture.Subsystem);

		TestEqual(TEXT("a locked choice gives way to the default"), Setting->GetValueAsString(), FString(TEXT("A")));
		Fixture.Subsystem->SaveToDisk();
		TestEqual(TEXT("but stays in the file"), Fixture.ReadLocal(Choice), FString(TEXT("B")));
		Setting->SetOptionLocked(TEXT("B"), false);
		TestEqual(TEXT("and comes back once it is unlocked"), Setting->GetValueAsString(), FString(TEXT("B")));
		TestFalse(TEXT("as the saved value"), Setting->IsDirty());
	}

	{
		FEFSettingsFixture Fixture;
		Fixture.WriteFile(FEFSettingsTestAccess::LocalSlot, Choice, TEXT("C"));
		UEFModularSettingsMultiSelect* Setting = MakeChoice(Fixture, {});
		Fixture.Subsystem->RegisterSetting(Setting);
		FEFSettingsTestAccess::LoadAndApply(*Fixture.Subsystem);
		Fixture.Subsystem->SaveToDisk();
		TestEqual(TEXT("a choice survives a save before its options are known"), Fixture.ReadLocal(Choice), FString(TEXT("C")));

		Setting->Values = { TEXT("A"), TEXT("B"), TEXT("C") };
		Setting->RefreshNow();
		TestEqual(TEXT("and is taken once they are"), Setting->GetValueAsString(), FString(TEXT("C")));
	}

	{
		FEFSettingsFixture Fixture;
		Fixture.WriteFile(FEFSettingsTestAccess::LocalSlot, Choice, TEXT("C"));
		UEFModularSettingsMultiSelect* Setting = MakeChoice(Fixture, { TEXT("A"), TEXT("B"), TEXT("C") });
		Setting->SetOptionLocked(TEXT("C"), true);
		Fixture.Subsystem->RegisterSetting(Setting);
		FEFSettingsTestAccess::LoadAndApply(*Fixture.Subsystem);

		TestTrue(TEXT("the player picks something else meanwhile"), Setting->RequestChange(TEXT("B")));
		Setting->SetOptionLocked(TEXT("C"), false);
		TestEqual(TEXT("which an unlock does not undo"), Setting->GetValueAsString(), FString(TEXT("B")));
		Fixture.Subsystem->ApplyAllChanges();
		TestEqual(TEXT("and which the file then holds"), Fixture.ReadLocal(Choice), FString(TEXT("B")));
	}

	{
		// 150 was chosen on another device; the range of this one ends at 100.
		FEFSettingsFixture Fixture;
		Fixture.WriteFile(FEFSettingsTestAccess::LocalSlot, Amount, TEXT("150.0"));
		UEFModularSettingsFloat* Setting = Fixture.Make<UEFModularSettingsFloat>(Amount);
		Setting->Min = 0.f;
		Setting->Max = 100.f;
		Setting->DefaultValue = Setting->Value = 50.f;
		Fixture.Subsystem->RegisterSetting(Setting);
		FEFSettingsTestAccess::LoadAndApply(*Fixture.Subsystem);
		TestEqual(TEXT("the nearest value is used here"), Setting->Value, 100.f);
		Fixture.Subsystem->SaveToDisk();
		TestTrue(TEXT("the original stays in the file"), Setting->AreValuesEqual(Fixture.ReadLocal(Amount), TEXT("150")));

		Fixture.Subsystem->ResetToDefaults(FGameplayTag());
		TestEqual(TEXT("a reset lets go of it"), Fixture.ReadLocal(Amount), FString());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsUnreadableFileTest, "UnrealExtendedFramework.ModularSettings.UnreadableFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsUnreadableFileTest::RunTest(const FString&)
{
	const FString Slot = FEFSettingsTestAccess::LocalSlot;
	FEFSettingsTestAccess::DeleteFiles();
	TestFalse(TEXT("without a file there is nothing to keep"), EFSettingsSlots::KeepUnreadable(Slot, 0));

	const TArray<uint8> Damaged = { 1, 2, 3, 4, 5 };
	UGameplayStatics::SaveDataToSlot(Damaged, Slot, 0);
	AddExpectedMessage(TEXT("cannot be read, so the settings start from their defaults"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestTrue(TEXT("a file that did not load is kept"), EFSettingsSlots::KeepUnreadable(Slot, 0));

	TArray<uint8> Kept;
	TestTrue(TEXT("under another name"), UGameplayStatics::LoadDataFromSlot(Kept, EFSettingsSlots::GetUnreadableSlotName(Slot), 0));
	TestTrue(TEXT("as it was"), Kept == Damaged);
	FEFSettingsTestAccess::DeleteFiles();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
