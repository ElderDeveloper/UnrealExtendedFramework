// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESaveFile.h"
#include "ESaveTestFixture.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveNativeFilesTest, "UnrealExtendedSave.NativeFileOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveNativeFilesTest::RunTest(const FString& Parameters)
{
	ESaveTest::FScopedSettings Settings;
	EFTest::FScopedGameInstance Game;
	UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the subsystem exists"), Save))
	{
		return false;
	}

	// Other plugins use Unreal's native save format in the same directory. Use only the test prefix.
	const int32 User = UESaveSettings::Get()->UserIndex;
	TArray<uint8> Native;
	if (!TestTrue(TEXT("a native save can be serialized"), UGameplayStatics::SaveGameToMemory(NewObject<UESaveTestProgress>(), Native)))
	{
		return false;
	}
	for (const FString& Name : { FString(TEXT("ModularSettingsSave")), FString(TEXT("EFInputChords_0")) })
	{
		const FString File = ESaveTest::GetFileName(Name, 0);
		TestTrue(TEXT("write native data"), UGameplayStatics::SaveDataToSlot(Native, File, User));
		TestFalse(TEXT("the file is not a gameplay slot"), Save->DoesSlotExist(Name));
		TestTrue(TEXT("the native file cannot be replaced"), Save->SaveNow(Name).HasCode(ESaveResultCodes::Blocked));
		TestFalse(TEXT("the native file cannot be deleted"), Save->DeleteSlot(Name));
		TArray<uint8> After;
		TestTrue(TEXT("native data is intact"), UGameplayStatics::LoadDataFromSlot(After, File, User) && After == Native);
	}

	const FString Rotated = ESaveTest::MakeSlotName();
	TestTrue(TEXT("both copies have belonged to the plugin"), Save->SaveNow(Rotated).IsSuccess() && Save->SaveNow(Rotated).IsSuccess());
	const FString Replaced = ESaveTest::GetFileName(Rotated, 0);
	TestTrue(TEXT("another system reused the first file"), UGameplayStatics::SaveDataToSlot(Native, Replaced, User));
	TestTrue(TEXT("past writes grant no permanent ownership"), Save->SaveNow(Rotated).HasCode(ESaveResultCodes::Blocked));
	TArray<uint8> Unchanged;
	TestTrue(TEXT("the replacement survived"), UGameplayStatics::LoadDataFromSlot(Unchanged, Replaced, User) && Unchanged == Native);
	const FString ExistingName = Save->GetActiveData()->Info.DisplayName;
	const FGuid ExistingRevision = Save->GetActiveData()->Info.Revision;
	const TArray<uint8> Image = { 4, 2, 1 };
	Save->SetNextSaveThumbnail(Image);
	TestTrue(TEXT("another blocked name does not become active"), Save->SaveNow(TEXT("ModularSettingsSave")).HasCode(ESaveResultCodes::Blocked));
	TestTrue(TEXT("a blocked save leaves the active metadata alone"), Save->GetActiveData()->Info.DisplayName == ExistingName
		&& Save->GetActiveData()->Info.Revision == ExistingRevision && Save->GetActiveData()->Info.Thumbnail.IsEmpty());
	const TArray<uint8> SqlPrefix = { 'E', 'S', 'Q', 'P', 1, 0, 0, 0 };
	TestTrue(TEXT("a platform provider uses the same storage"), UGameplayStatics::SaveDataToSlot(SqlPrefix, Replaced, User));
	TestTrue(TEXT("an Extended SQL envelope is protected"), Save->SaveNow(Rotated).HasCode(ESaveResultCodes::Blocked));
	TestFalse(TEXT("an Extended SQL envelope cannot be deleted"), Save->DeleteSlot(Rotated));
	TestTrue(TEXT("the SQL header survived"), UGameplayStatics::LoadDataFromSlot(Unchanged, Replaced, User) && Unchanged == SqlPrefix);

	const FString Slot = ESaveTest::MakeSlotName();
	TestTrue(TEXT("the primary copy exists"), Save->SaveNow(Slot).IsSuccess());
	TestTrue(TEXT("the next successful save uses the pending thumbnail"), Save->GetActiveData()->Info.Thumbnail == Image);
	const FString Backup = ESaveTest::GetFileName(Slot, 1);
	TestTrue(TEXT("another system owns the backup filename"), UGameplayStatics::SaveDataToSlot(Native, Backup, User));
	TestTrue(TEXT("rotation cannot replace the foreign file"), Save->SaveNow(Slot).HasCode(ESaveResultCodes::Blocked));
	TestFalse(TEXT("deletion checks both files first"), Save->DeleteSlot(Slot));
	TArray<uint8> Kept;
	TestTrue(TEXT("the legitimate slot remains"), Save->DoesSlotExist(Slot));
	TestTrue(TEXT("the other file remains too"), UGameplayStatics::LoadDataFromSlot(Kept, Backup, User) && Kept == Native);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveIndexFileOwnershipTest, "UnrealExtendedSave.IndexFileOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveIndexFileOwnershipTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		ESaveTest::FScopedSettings Settings;
		EFTest::FScopedGameInstance Game;
		FString Slot = ESaveTest::MakeSlotName();
		FString First = ESaveTest::GetFileName(Settings.IndexSlot, 0);
		FString Other = ESaveTest::GetFileName(Settings.IndexSlot, 1);
		TArray<uint8> Native;
		TOptional<FEFResult> Saved;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->Game.GetSubsystem<UESaveSubsystem>();
	const int32 User = UESaveSettings::Get()->UserIndex;
	if (!TestNotNull(TEXT("the subsystem exists"), Save)
		|| !TestTrue(TEXT("the initial slot is saved"), Save->SaveNow(State->Slot).IsSuccess())) return false;

	TArray<uint8> Index;
	FESaveSeal Before;
	if (!TestTrue(TEXT("there is an index to interrupt"), UGameplayStatics::LoadDataFromSlot(Index, State->First, User)
		&& ESaveFile::Check(Index, Before))) return false;
	Index.Pop();
	TestTrue(TEXT("the last index byte is missing"), UGameplayStatics::SaveDataToSlot(Index, State->First, User));
	TestTrue(TEXT("the slot can be updated"), Save->SaveNow(State->Slot).IsSuccess());
	FESaveSeal After;
	TestTrue(TEXT("a torn index with an identifiable class header is repaired"),
		UGameplayStatics::LoadDataFromSlot(Index, State->First, User) && ESaveFile::Check(Index, After) && After.Sequence > Before.Sequence);

	if (!TestTrue(TEXT("a different system reused the index name"), UGameplayStatics::SaveGameToMemory(NewObject<UESaveTestProgress>(), State->Native)
		&& UGameplayStatics::SaveDataToSlot(State->Native, State->First, User))) return false;
	TestTrue(TEXT("the blocking write can still use the other index"), Save->SaveNow(State->Slot).IsSuccess());
	TArray<uint8> Check;
	TestTrue(TEXT("the mirror skipped the native file"), UGameplayStatics::LoadDataFromSlot(Check, State->First, User) && Check == State->Native);
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("an asynchronous write with one index destination"), [State]()
	{
		return State->Saved.IsSet() && !State->Game.GetSubsystem<UESaveSubsystem>()->IsBusy();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, User]()
	{
		TestTrue(TEXT("the save completed"), State->Saved.IsSet() && State->Saved->IsSuccess());
		TArray<uint8> Bytes;
		TestTrue(TEXT("the asynchronous write skipped the native file"), UGameplayStatics::LoadDataFromSlot(Bytes, State->First, User) && Bytes == State->Native);
		FESaveSeal Seal;
		const UESaveIndex* List = UGameplayStatics::LoadDataFromSlot(Bytes, State->Other, User) && ESaveFile::Check(Bytes, Seal)
			? Cast<UESaveIndex>(UGameplayStatics::LoadGameFromMemory(Bytes)) : nullptr;
		const FESaveSlotInfo* SavedSlot = List ? List->FindSlot(State->Slot) : nullptr;
		TestTrue(TEXT("the remaining index contains the latest revision"), SavedSlot
			&& SavedSlot->Revision == State->Game.GetSubsystem<UESaveSubsystem>()->GetActiveData()->Info.Revision);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESavePendingFileCheckTest, "UnrealExtendedSave.PendingFileCheck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESavePendingFileCheckTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		ESaveTest::FScopedSettings Settings;
		EFTest::FScopedGameInstance Game;
		FString Slot = ESaveTest::MakeSlotName();
		TArray<uint8> Native;
		FGuid Revision;
		TOptional<FEFResult> Result;
		int32 Answers = 0;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->Game.GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the subsystem exists"), Save)) return false;
	const FString Primary = ESaveTest::GetFileName(State->Slot, 0);
	if (!TestTrue(TEXT("fill both copies"), Save->SaveNow(State->Slot).IsSuccess() && Save->SaveNow(State->Slot).IsSuccess()))
	{
		return false;
	}
	State->Revision = Save->GetActiveData()->Info.Revision;
	TestTrue(TEXT("another subsystem reused the older file"),
		UGameplayStatics::SaveGameToMemory(NewObject<UESaveTestProgress>(), State->Native)
		&& UGameplayStatics::SaveDataToSlot(State->Native, Primary, UESaveSettings::Get()->UserIndex));
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result)
	{
		State->Result = Result;
		++State->Answers;
	});
	// Wait past the initial scan. Peek must take over a pending write check on the game thread.
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the provisional revision or a fast rejection"), [State]()
	{
		return State->Result.IsSet() || State->Game.GetSubsystem<UESaveSubsystem>()->GetActiveData()->Info.Revision != State->Revision;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		const UESaveGameData* Previous = State->Game.GetSubsystem<UESaveSubsystem>()->PeekSlot(State->Slot);
		TestTrue(TEXT("the previous backup remains readable"), Previous && Previous->Info.Revision == State->Revision);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the rejected overwrite"), [State]()
	{
		return State->Result.IsSet() && !State->Game.GetSubsystem<UESaveSubsystem>()->IsBusy();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, Primary]()
	{
		TestEqual(TEXT("the request completed once"), State->Answers, 1);
		TestTrue(TEXT("the failed async snapshot did not replace active metadata"),
			State->Game.GetSubsystem<UESaveSubsystem>()->GetActiveData()->Info.Revision == State->Revision);
		TestTrue(TEXT("the file check blocked the write"), State->Result.IsSet() && State->Result->HasCode(ESaveResultCodes::Blocked));
		TArray<uint8> After;
		TestTrue(TEXT("the native file survived the async callback"), UGameplayStatics::LoadDataFromSlot(After, Primary, UESaveSettings::Get()->UserIndex)
			&& State->Native == After);
		TestTrue(TEXT("the slot list rolled back the failed write"), State->Game.GetSubsystem<UESaveSubsystem>()->GetSlots().ContainsByPredicate(
			[State](const FESaveSlotInfo& Info) { return Info.SlotName == State->Slot && Info.Revision == State->Revision; }));
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveStaleSlotTest, "UnrealExtendedSave.StaleSlotRotation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveStaleSlotTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		ESaveTest::FScopedSettings Settings;
		EFTest::FScopedGameInstance Game;
		FString Slot = ESaveTest::MakeSlotName();
		FString Primary = ESaveTest::GetFileName(Slot, 0);
		FString Backup = ESaveTest::GetFileName(Slot, 1);
		TArray<uint8> Newest;
		FESaveSeal Seal;
		TOptional<FEFResult> Result;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->Game.GetSubsystem<UESaveSubsystem>();
	const int32 User = UESaveSettings::Get()->UserIndex;
	if (!TestNotNull(TEXT("the subsystem exists"), Save)
		|| !TestTrue(TEXT("the list knows the first save"), Save->SaveNow(State->Slot).IsSuccess())
		|| !TestTrue(TEXT("the original copy is readable"), UGameplayStatics::LoadDataFromSlot(State->Newest, State->Primary, User)
			&& ESaveFile::Check(State->Newest, State->Seal))) return false;

	// Another write reached the disk, but the list was not updated. Do not overwrite it on the next save.
	State->Seal.Sequence += 20;
	State->Seal.Revision = FGuid::NewGuid();
	ESaveFile::Seal(State->Newest, State->Seal);
	TestTrue(TEXT("the other copy is more recent than the list"), UGameplayStatics::SaveDataToSlot(State->Newest, State->Backup, User));
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Result = Result; });
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("a save with an outdated list"), [State]() { return State->Result.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, User]()
	{
		UESaveSubsystem* Current = State->Game.GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("the asynchronous write succeeded"), State->Result.IsSet() && State->Result->IsSuccess());
		TArray<uint8> Bytes;
		TestTrue(TEXT("the newer progress became the backup"), UGameplayStatics::LoadDataFromSlot(Bytes, State->Backup, User) && Bytes == State->Newest);
		const FESaveSlotInfo& Info = Current->GetActiveData()->Info;
		TestTrue(TEXT("the new revision follows the one on disk"), Info.SaveSequence > State->Seal.Sequence
			&& !Info.EarlierRevisions.IsEmpty() && Info.EarlierRevisions[0] == State->Seal.Revision);

		// No load was requested before the next synchronous write. The listed copy is now torn.
		if (!TestTrue(TEXT("the listed file exists"), UGameplayStatics::LoadDataFromSlot(Bytes, State->Primary, User) && Bytes.Num() > 4)) return;
		Bytes.Pop();
		TestTrue(TEXT("the newest copy lost its last byte"), UGameplayStatics::SaveDataToSlot(Bytes, State->Primary, User));
		TestTrue(TEXT("the damaged copy can be replaced"), Current->SaveNow(State->Slot).IsSuccess());
		TestTrue(TEXT("the only surviving backup is byte-identical"), UGameplayStatics::LoadDataFromSlot(Bytes, State->Backup, User) && Bytes == State->Newest);
		TestTrue(TEXT("the repaired copy can be loaded"), UGameplayStatics::LoadDataFromSlot(Bytes, State->Primary, User)
			&& ESaveFile::Unpack(Bytes) != nullptr);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveChangedDuringCaptureTest, "UnrealExtendedSave.ChangedDuringCapture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveChangedDuringCaptureTest::RunTest(const FString& Parameters)
{
	ESaveTest::FScopedSettings Settings;
	EFTest::FScopedGameInstance Game;
	UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
	const int32 User = UESaveSettings::Get()->UserIndex;
	const FString Slot = ESaveTest::MakeSlotName();
	const FString Primary = ESaveTest::GetFileName(Slot, 0);
	const FString Other = ESaveTest::GetFileName(Slot, 1);
	if (!TestNotNull(TEXT("the subsystem exists"), Save) || !TestTrue(TEXT("the slot is saved"), Save->SaveNow(Slot).IsSuccess())) return false;
	TArray<uint8> External;
	FESaveSeal Seal;
	if (!TestTrue(TEXT("the first copy is readable"), UGameplayStatics::LoadDataFromSlot(External, Primary, User) && ESaveFile::Check(External, Seal))) return false;
	Seal.Sequence += 10;
	Seal.Revision = FGuid::NewGuid();
	ESaveFile::Seal(External, Seal);

	UESaveTestObject* Object = NewObject<UESaveTestObject>();
	Save->RegisterSaveable(Object, EESaveTarget::Slot);
	Object->BeforeSave = [this, External, Other, User]()
	{
		TestTrue(TEXT("a later revision arrived during capture"), UGameplayStatics::SaveDataToSlot(External, Other, User));
	};
	TestTrue(TEXT("the unobserved revision blocks the write"), Save->SaveNow(Slot).HasCode(ESaveResultCodes::Blocked));
	Object->BeforeSave = nullptr;
	TArray<uint8> Kept;
	TestTrue(TEXT("no progress was overwritten"), UGameplayStatics::LoadDataFromSlot(Kept, Other, User) && Kept == External);
	TestTrue(TEXT("the next attempt learns the latest revision"), Save->SaveNow(Slot).IsSuccess()
		&& Save->GetActiveData()->Info.EarlierRevisions.Contains(Seal.Revision));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSingleCopyIndexTest, "UnrealExtendedSave.LostSingleCopyIndex",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSingleCopyIndexTest::RunTest(const FString& Parameters)
{
	ESaveTest::FScopedSettings Settings;
	const TGuardValue<bool> NoBackup(GetMutableDefault<UESaveSettings>()->bKeepBackup, false);
	const FString Slot = ESaveTest::MakeSlotName();
	const FString Different = ESaveTest::MakeSlotName();
	const int32 User = UESaveSettings::Get()->UserIndex;
	{
		EFTest::FScopedGameInstance Game;
		UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
		if (!TestNotNull(TEXT("the subsystem exists"), Save) || !TestTrue(TEXT("a single copy is written"), Save->SaveNow(Slot).IsSuccess())) return false;
	}
	ESaveTest::DeleteFiles(ESaveTest::GetFileName(Settings.IndexSlot, 0));
	TArray<uint8> Bytes;
	TestTrue(TEXT("an unrelated name contains the same bytes"), UGameplayStatics::LoadDataFromSlot(Bytes, ESaveTest::GetFileName(Slot, 0), User)
		&& UGameplayStatics::SaveDataToSlot(Bytes, ESaveTest::GetFileName(Different, 0), User));
	EFTest::FScopedGameInstance Reopened;
	UESaveSubsystem* Current = Reopened.GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the subsystem restarted"), Current)) return false;
	TestTrue(TEXT("the original file is listed"), ESaveTest::IsListed(Current, Slot));
	TestFalse(TEXT("a mismatched embedded slot name is skipped"), ESaveTest::IsListed(Current, Different));
	TestNull(TEXT("a debug read also rejects the mismatched name"), Current->PeekSlot(Different));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveAdoptionTest, "UnrealExtendedSave.InterruptedSteamAdoption",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveAdoptionTest::RunTest(const FString& Parameters)
{
	ESaveTest::FScopedSettings Settings;
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	const FString First = ESaveTest::MakeSlotName();
	const FString Second = ESaveTest::MakeSlotName();
	const FString Adopted = TEXT("Steam12345__");
	const FString Dest = ESaveTest::GetFileName(Adopted + Second, 0);
	const FString SharedIndex = ESaveTest::GetFileName(Settings.IndexSlot, 0);
	UESaveIndex* Shared = NewObject<UESaveIndex>();
	Shared->LastSteamUser = TEXT("12345");  // same offline path as starting without the Steam client
	Shared->WriteCount = 1;
	TArray<uint8> Source;
	for (const FString& Name : { First, Second })
	{
		UESaveGameData* Data = NewObject<UESaveGameData>();
		Data->Info.SlotName = Name;
		Data->Info.Revision = FGuid::NewGuid();
		Data->Info.FileFormat = ESaveFormat::Slot;
		Data->Info.SaveSequence = 1;
		Data->Info.SchemaVersion = 1;
		Shared->RecordSlot(Data->Info, 0);
		Source = ESaveFile::Pack(*Data);
		FESaveSeal Seal;
		Seal.Format = ESaveFormat::Slot;
		Seal.Revision = Data->Info.Revision;
		Seal.Sequence = 1;
		Seal.TimeUtc = FDateTime::UtcNow();
		ESaveFile::Seal(Source, Seal);
		TestTrue(TEXT("write the original"), UGameplayStatics::SaveDataToSlot(Source, ESaveTest::GetFileName(Name, 0), UserIndex));
	}
	TArray<uint8> Index;
	if (!TestTrue(TEXT("serialize the shared index"), UGameplayStatics::SaveGameToMemory(Shared, Index)))
	{
		return false;
	}
	FESaveSeal List;
	List.Format = ESaveFormat::List;
	List.Sequence = Shared->WriteCount;
	List.TimeUtc = FDateTime::UtcNow();
	ESaveFile::Seal(Index, List);
	TestTrue(TEXT("save the shared index"), UGameplayStatics::SaveDataToSlot(Index, SharedIndex, UserIndex));

	// The first attempt cannot copy the second slot. Its destination is occupied by different bytes.
	const TArray<uint8> Occupied = { 1, 2, 3, 4 };
	TestTrue(TEXT("occupy the second destination"), UGameplayStatics::SaveDataToSlot(Occupied, Dest, UserIndex));
	AddExpectedMessage(TEXT("Could not copy"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	{
		EFTest::FScopedGameInstance Game;
		UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
		if (!TestNotNull(TEXT("the first session starts"), Save)) return false;
		TestEqual(TEXT("the correct user was selected"), Save->GetFileName(Second, 0), Dest);
		TestTrue(TEXT("first slot copied"), ESaveTest::IsListed(Save, First));
		TestFalse(TEXT("second slot not falsely listed"), ESaveTest::IsListed(Save, Second));
		TArray<uint8> Existing;
		TestTrue(TEXT("unrelated data survived"), UGameplayStatics::LoadDataFromSlot(Existing, Dest, UserIndex) && Existing == Occupied);
		TestTrue(TEXT("the player can delete the first slot"), Save->DeleteSlot(First));
	}

	// A subsequent attempt found only a prefix of the original after interruption.
	const TArray<uint8> Partial(Source.GetData(), Source.Num() / 2);
	TestTrue(TEXT("simulate a partial copy"), UGameplayStatics::SaveDataToSlot(Partial, Dest, UserIndex));
	{
		EFTest::FScopedGameInstance Game;
		UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
		if (!TestNotNull(TEXT("the second session starts"), Save)) return false;
		TArray<uint8> Restored;
		TestFalse(TEXT("the first slot stays deleted"), Save->DoesSlotExist(First));
		TestTrue(TEXT("only the unfinished copy is retried"), ESaveTest::IsListed(Save, Second)
			&& UGameplayStatics::LoadDataFromSlot(Restored, Dest, UserIndex) && Restored == Source);
		TestTrue(TEXT("the source is kept"), UGameplayStatics::LoadDataFromSlot(Restored, ESaveTest::GetFileName(Second, 0), UserIndex) && Restored == Source);
		TestTrue(TEXT("delete the recovered slot"), Save->DeleteSlot(Second));
	}
	EFTest::FScopedGameInstance Reopened;
	UESaveSubsystem* Save = Reopened.GetSubsystem<UESaveSubsystem>();
	return TestTrue(TEXT("a completed transfer is never replayed"), Save && !Save->DoesSlotExist(First) && !Save->DoesSlotExist(Second));
}

#endif // WITH_DEV_AUTOMATION_TESTS
