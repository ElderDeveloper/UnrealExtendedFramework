// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EFSettingsTestAccess.h"
#include "ModularSettings/EFModularSettingsLibrary.h"
#include "Engine/World.h"
#include "ModularSettings/Settings/InputBinding/EFInputTriggerBindingChord.h"
#include "ModularSettings/Settings/Examples/EFInputSettings.h"
#include "NativeGameplayTags.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "EFFrameworkMessages.h"
#endif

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

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingMessageTest, "UnrealExtendedFramework.ModularSettings.CommitMessages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingMessageTest::RunTest(const FString&)
{
	FEFSettingsFixture Fixture;
	auto* Bus = Fixture.Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus) return false;
	auto* Row = EFSettingsSavingTest::MakeChoice(Fixture, {TEXT("A"), TEXT("B")});
	Fixture.Subsystem->RegisterSetting(Row);
	FEFSettingsTestAccess::LoadAndApply(*Fixture.Subsystem);
	TArray<FString> Seen;
	auto Listener = Bus->RegisterListener<FEFSettingCommittedMessage>(EFFrameworkMessages::SettingCommitted,
		[&](FGameplayTag, const FEFSettingCommittedMessage& Message)
		{
			if (Message.SettingTag == Row->SettingTag) Seen.Add(Row->GetSavedValueAsString());
		});
	TestTrue(TEXT("Draft"), Row->RequestChange(TEXT("B")));
	Fixture.Subsystem->RevertPendingChanges();
	TestTrue(TEXT("No draft or cancellation message"), Seen.IsEmpty());
	TestTrue(TEXT("New draft"), Row->RequestChange(TEXT("B")));
	Fixture.Subsystem->ApplyAllChanges();
	Fixture.Subsystem->RevertToPreviousSettings();
	Fixture.Subsystem->ApplyAllChanges();
	TestTrue(TEXT("One confirmed change and one undo, no message on no-op"), Seen == TArray<FString>{TEXT("B"), TEXT("A")});
	const int64 BeforeInstant = Fixture.Subsystem->GetLastChangeSerial(Row->SettingTag);
	auto SetInstant = [&Fixture, Row]()
	{
		return UEFModularSettingsLibrary::SetModularSelectedIndex(Fixture.Game.GetWorld(), Row->SettingTag, 1, EEFSettingsSource::Local);
	};
	TestTrue(TEXT("Instant edit"), SetInstant());
	SetInstant();
	Listener.Unregister();
	TestTrue(TEXT("Instant emits just once"), Seen == TArray<FString>{TEXT("B"), TEXT("A"), TEXT("B")});
	TestTrue(TEXT("Inspector tracks the confirmed edit"), Fixture.Subsystem->GetLastChangeSerial(Row->SettingTag) == BeforeInstant + 1);
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsWritesTest, "UnrealExtendedFramework.ModularSettings.WriteQueue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsWritesTest::RunTest(const FString&)
{
	using namespace EFSettingsSavingTest;
	using Status = EEFSettingsSaveStatus;
	FEFSettingsFixture Fixture;
	auto& Owner = *Fixture.Subsystem;
	auto* Row = MakeChoice(Fixture, { TEXT("A"), TEXT("B"), TEXT("C") });
	Owner.RegisterSetting(Row);
	Owner.LoadFromDisk();
	const auto Queue = FEFSettingsWrites::ForSlot(FEFSettingsTestAccess::LocalSlot, 0);
	TArray<FString> Written;
	TArray<TFunction<void(bool)>> Replies;
	Queue->TestWriter = [&](UEFSettingsSaveGame* Image, TFunction<void(bool)> Reply)
	{
		Written.Add(Image->StoredSettings.FindRef(Choice));
		Replies.Add(MoveTemp(Reply));
	};
	auto Finish = [&](int32 Index, bool bSuccess)
	{
		if (TestTrue(TEXT("Expected a platform request"), Replies.IsValidIndex(Index)))
		{
			auto Reply = Replies[Index];
			Reply(bSuccess);
		}
	};
	auto Change = [&](const TCHAR* Value)
	{
		Row->RequestChange(Value);
		Row->SaveCurrentValue();
		Owner.SaveConfirmedToDiskAsync();
	};
	Change(TEXT("B"));
	TestTrue(TEXT("A slider write waits for the coalescing window"), Written.IsEmpty() && Owner.GetSaveStatus() == Status::Queued);
	Queue->Flush();
	TestTrue(TEXT("In flight"), Owner.GetSaveStatus() == Status::Saving);
	for (int32 I = 0; I < 10; ++I) Change(I % 2 == 0 ? TEXT("B") : TEXT("C"));
	TestTrue(TEXT("No concurrent write"), Written.Num() == 1 && Owner.GetSaveStatus() == Status::Queued);
	Finish(0, true);
	FString Durable;
	TestTrue(TEXT("First write persisted but newer one still saving"), Owner.GetSaveStatus() == Status::Saving &&
		Owner.GetPersistedValue(Choice, Durable) && Durable == TEXT("B"));
	TestTrue(TEXT("Only newest automatic image follows"), Written == TArray<FString>{TEXT("B"), TEXT("C")});
	Finish(0, false);
	TestTrue(TEXT("Late duplicate reply ignored"), Owner.GetSaveStatus() == Status::Saving);
	AddExpectedMessage(TEXT("Failed to save modular settings asynchronously"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
	Finish(1, false);
	TestTrue(TEXT("A failed image is not durable"), Owner.GetSaveStatus() == Status::Failed &&
		Owner.GetPersistedValue(Choice, Durable) && Durable == TEXT("B"));
	Row->RequestChange(TEXT("A"));
	TestTrue(TEXT("Retry without applying the new draft"), Owner.RetrySave() && Row->HasUnappliedChange());
	Finish(2, true);
	TestTrue(TEXT("Only the failed image retried"), Written.Num() == 3 && Written.Last() == TEXT("C") &&
		Owner.GetSaveStatus() == Status::Saved && Owner.GetPersistedValue(Choice, Durable) && Durable == TEXT("C"));
	TestFalse(TEXT("No failed write left to retry"), Owner.RetrySave());
	Owner.SaveToDiskAsync();
	Owner.LoadFromDisk();
	TestTrue(TEXT("A reload waits for the platform"), Row->HasUnappliedChange());
	Finish(3, true);
	TestTrue(TEXT("The test disk was empty when read"), !Row->HasUnappliedChange() && Owner.GetSaveStatus() == Status::Idle);
	// A different game instance must not start writing while a platform read owns the slot.
	TFunction<void()> FinishRead;
	Queue->AfterWrites([&](TFunction<void()> Done) { FinishRead = MoveTemp(Done); });
	Owner.SaveToDisk();
	TestTrue(TEXT("Platform read excludes writes"), Written.Num() == 4 && Owner.GetSaveStatus() == Status::Queued);
	if (TestTrue(TEXT("Read started"), !!FinishRead)) FinishRead();
	Finish(4, true);
	TestTrue(TEXT("The queued synchronous write completes"), Owner.GetSaveStatus() == Status::Saved);
	Queue->TestWriter = nullptr;
	return true;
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsLocalEditsTest, "UnrealExtendedFramework.ModularSettings.LocalEdits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsLocalEditsTest::RunTest(const FString&)
{
	using namespace EFSettingsSavingTest;
	using Access = FEFSettingsTestAccess;
	FEFSettingsFixture Fixture;
	auto& Owner = *Fixture.Subsystem;
	auto* List = MakeChoice(Fixture, { TEXT("A"), TEXT("B"), TEXT("C") });
	auto* Volume = Fixture.Make<UEFModularSettingsFloat>(Amount);
	Volume->DefaultValue = 1.f;
	Owner.RegisterSetting(List);
	Owner.RegisterSetting(Volume);
	Fixture.WriteFile(Access::LocalSlot, Choice, TEXT("B"));
	List->SetOptionLocked(TEXT("B"), true);
	Owner.LoadFromDisk();
	TestFalse(TEXT("A reload is already confirmed"), Owner.HasPendingChanges());
	Owner.ResetToDefaults(Choice);
	TestTrue(TEXT("Reset clears a held choice even if its stand-in was already the default"), Fixture.ReadLocal(Choice).IsEmpty());
	List->SetOptionLocked(TEXT("B"), false);
	TestEqual(TEXT("Unlock cannot restore a reset choice"), List->GetValueAsString(), FString(TEXT("A")));

	List->RequestChange(TEXT("C"));
	Owner.ApplyAllChanges();
	Volume->SetValue(.25f);
	Owner.ResetToDefaults(Choice);
	TestTrue(TEXT("Only the selected row was reset"), Fixture.ReadLocal(Choice).IsEmpty());
	TestTrue(TEXT("An unrelated draft still waits"), Volume->HasUnappliedChange() && Volume->Value == .25f);
	TestTrue(TEXT("The draft stayed out of the reset save"), Fixture.ReadLocal(Amount).IsEmpty());
	Owner.RevertPendingChanges();
	TestEqual(TEXT("The unrelated edit remains cancellable"), Volume->Value, 1.f);

	List->RequestChange(TEXT("B"));
	Owner.ApplyAllChanges();
	Volume->SetValue(.5f);
	Volume->SaveCurrentValue();
	Owner.RevertToPreviousSettings();
	TestEqual(TEXT("Undo restores the changed row"), List->GetValueAsString(), FString(TEXT("A")));
	TestEqual(TEXT("Undo leaves later instant changes alone"), Volume->Value, .5f);
	TestEqual(TEXT("The instant value survives undo on disk"), Fixture.ReadLocal(Amount), FString(TEXT("0.5")));

	Fixture.WriteFile(Access::LocalSlot, Choice, TEXT("B"));
	Owner.LoadFromDisk();
	TestEqual(TEXT("A synchronous reload establishes a new baseline"), List->GetSavedValueAsString(), FString(TEXT("B")));
	auto* Incoming = NewObject<UEFSettingsSaveGame>();
	Incoming->SaveVersion = UEFSettingsSaveGame::SparseSaveVersion;
	Incoming->StoredSettings.Add(Choice, TEXT("C"));
	Access::CompleteAsyncLoad(Owner, Access::BeginAsyncLoad(Owner), Incoming);
	TestFalse(TEXT("An async reload also finishes applying"), Owner.HasPendingChanges());
	List->RequestChange(TEXT("A"));
	Owner.RevertPendingChanges();
	TestEqual(TEXT("Cancel returns to the most recently loaded option"), List->GetValueAsString(), FString(TEXT("C")));

	List->RequestChange(TEXT("B"));
	List->SetOptionLocked(TEXT("C"), true);
	Owner.RevertPendingChanges();
	TestEqual(TEXT("A locked saved option does not turn Cancel into Apply"), List->GetValueAsString(), FString(TEXT("A")));
	Owner.SaveToDisk();
	TestEqual(TEXT("The original preference stays on disk"), Fixture.ReadLocal(Choice), FString(TEXT("C")));
	List->SetOptionLocked(TEXT("C"), false);
	TestEqual(TEXT("The original preference can return"), List->GetValueAsString(), FString(TEXT("C")));

	List->RequestChange(TEXT("B"));
	Owner.ApplyAllChanges();
	List->RequestChange(TEXT("A"));
	List->SetOptionLocked(TEXT("C"), true);
	Owner.RevertToPreviousSettings();
	TestTrue(TEXT("A refused undo leaves the newer draft pending"), List->HasUnappliedChange() && List->GetValueAsString() == TEXT("A"));
	TestEqual(TEXT("Undo cannot save the draft in place of the locked choice"), Fixture.ReadLocal(Choice), FString(TEXT("B")));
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

	// A save of another class reads safely through the engine, but is not a settings file.
	FEFSettingsFixture Fixture;
	UEFModularSettingsSubsystem& Settings = *Fixture.Subsystem;
	TestTrue(TEXT("seed a foreign file"), UGameplayStatics::SaveGameToSlot(NewObject<UEFInputChordSave>(), Slot, 0));
	TArray<uint8> Original;
	TestTrue(TEXT("read the original"), UGameplayStatics::LoadDataFromSlot(Original, Slot, 0));
	AddExpectedMessage(TEXT("Failed to save modular settings asynchronously"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 3, false);
	const uint64 First = FEFSettingsTestAccess::BeginAsyncLoad(Settings);
	const uint64 Second = FEFSettingsTestAccess::BeginAsyncLoad(Settings);
	UEFSettingsSaveGame* Stale = NewObject<UEFSettingsSaveGame>();
	Stale->SaveVersion = UEFSettingsSaveGame::SparseSaveVersion;
	FEFSettingsTestAccess::CompleteAsyncLoad(Settings, First, Stale);
	Settings.SaveToDisk();
	Settings.SaveToDiskAsync();
	TestTrue(TEXT("a stale result cannot release a pending read"), UGameplayStatics::LoadDataFromSlot(Kept, Slot, 0) && Kept == Original);

	FEFSettingsTestAccess::FailBackup(Settings, true);
	Settings.LoadFromDisk();
	FEFSettingsTestAccess::CompleteAsyncLoad(Settings, Second, Stale);
	Settings.SaveToDisk();
	TestTrue(TEXT("a late read cannot undo a synchronous load's failed backup"), UGameplayStatics::LoadDataFromSlot(Kept, Slot, 0) && Kept == Original);

	const uint64 Latest = FEFSettingsTestAccess::BeginAsyncLoad(Settings);
	FEFSettingsTestAccess::CompleteAsyncLoad(Settings, Latest, nullptr);
	Settings.SaveToDiskAsync();
	Settings.SaveConfirmedToDiskAsync();
	TestTrue(TEXT("both async saves are blocked"), UGameplayStatics::LoadDataFromSlot(Kept, Slot, 0) && Kept == Original);
	FEFSettingsTestAccess::FailBackup(Settings, false);
	Settings.SaveToDisk();
	TestTrue(TEXT("retry copies before replacing"), UGameplayStatics::LoadDataFromSlot(Kept, EFSettingsSlots::GetUnreadableSlotName(Slot), 0) && Kept == Original);
	TestNotNull(TEXT("a save can now replace the file"), EFSettingsSlots::Load(Slot, 0));

	TestTrue(TEXT("seed version 1"), UGameplayStatics::SaveGameToSlot(NewObject<UEFSettingsSaveGame>(), Slot, 0));
	TestTrue(TEXT("read version 1"), UGameplayStatics::LoadDataFromSlot(Original, Slot, 0));
	FEFSettingsTestAccess::FailBackup(Settings, true);
	Settings.LoadFromDisk();
	Settings.SaveToDisk();
	TestTrue(TEXT("migration waits for a backup"), UGameplayStatics::LoadDataFromSlot(Kept, Slot, 0) && Kept == Original);
	FEFSettingsTestAccess::FailBackup(Settings, false);
	Settings.SaveToDisk();
	TestTrue(TEXT("migration keeps version 1"), UGameplayStatics::LoadDataFromSlot(Kept, Slot + TEXT("_v1"), 0) && Kept == Original);
	const UEFSettingsSaveGame* Migrated = EFSettingsSlots::Load(Slot, 0);
	TestTrue(TEXT("migration can finish"), Migrated && Migrated->SaveVersion == UEFSettingsSaveGame::SparseSaveVersion);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
