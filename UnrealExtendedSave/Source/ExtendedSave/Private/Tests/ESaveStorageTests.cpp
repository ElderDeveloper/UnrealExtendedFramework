// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESaveFile.h"
#include "ESaveTestFixture.h"
#include "ESaveValueList.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Math/RandomStream.h"
#include "Misc/Paths.h"
#include "PlatformFeatures.h"
#include "SaveGameSystem.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/StrongObjectPtr.h"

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

namespace ESaveStorageTest
{
	/** Unlike UGameplayStatics::SaveDataToSlot also when there is nothing to write. */
	bool PutFile(const FString& FileName, const TArray<uint8>& Bytes)
	{
		ISaveGameSystem* SaveSystem = IPlatformFeaturesModule::Get().GetSaveGameSystem();
		for (int32 Attempt = 0; SaveSystem && Attempt < 50; ++Attempt)
		{
			if (SaveSystem->SaveGame(/*bAttemptToUseUI*/ false, *FileName, UESaveSettings::Get()->UserIndex, Bytes))
			{
				return true;
			}
			FPlatformProcess::Sleep(0.01f);  // the plugin may still be reading it
		}
		return false;
	}

	bool IsWholeList(const FString& FileName)
	{
		TArray<uint8> Bytes;
		FESaveSeal Seal;
		return UGameplayStatics::LoadDataFromSlot(Bytes, FileName, UESaveSettings::Get()->UserIndex)
			&& ESaveFile::Check(Bytes, Seal) && Seal.Format == ESaveFormat::List;
	}

	/** A save file that cannot be written, as if another program held it. */
	struct FProtectedFile
	{
		explicit FProtectedFile(const FString& FileName)
			: Path(FPaths::ProjectSavedDir() / TEXT("SaveGames") / FileName + TEXT(".sav"))
		{
			IPlatformFile& Files = FPlatformFileManager::Get().GetPlatformFile();
			bProtected = Files.FileExists(*Path) && Files.SetReadOnly(*Path, true);
		}

		~FProtectedFile()
		{
			if (bProtected)
			{
				FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*Path, false);
			}
		}

		FProtectedFile(const FProtectedFile&) = delete;
		FProtectedFile& operator=(const FProtectedFile&) = delete;

		FString Path;
		/** Some platforms keep saves elsewhere. */
		bool bProtected = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveBlankFilesTest, "UnrealExtendedSave.BlankFiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveBlankFilesTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		ESaveTest::FScopedSettings Settings;
		EFTest::FScopedGameInstance Game;
		FString Slot = ESaveTest::MakeSlotName();
		TOptional<FEFResult> Saved;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->Game.GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the subsystem exists"), Save)) return false;
	using ESaveStorageTest::PutFile;
	const int32 User = UESaveSettings::Get()->UserIndex;
	const FString Profile = ESaveTest::GetFileName(UESaveSettings::Get()->ProfileSlotName, 0);

	// A full disk leaves a new file empty, and a power cut may leave it full of zeros.
	for (const int32 Size : { 0, 700 })
	{
		TArray<uint8> Blank;
		Blank.SetNumZeroed(Size);
		const FString Slot = ESaveTest::MakeSlotName();
		const FString File = ESaveTest::GetFileName(Slot, 0);
		if (!TestTrue(TEXT("the first save of a slot left a blank file"), PutFile(File, Blank) && UGameplayStatics::DoesSaveGameExist(File, User))) return false;
		TestFalse(TEXT("there is no save in it"), Save->DoesSlotExist(Slot));
		TestTrue(TEXT("the slot can be deleted"), Save->DeleteSlot(Slot));
		TestFalse(TEXT("together with the file"), UGameplayStatics::DoesSaveGameExist(File, User));
		TestTrue(TEXT("blank again"), PutFile(File, Blank));
		TestTrue(TEXT("or saved"), Save->SaveNow(Slot).IsSuccess() && ESaveTest::IsListed(Save, Slot));

		for (int32 Copy = 0; Copy < 2; ++Copy)
		{
			TestTrue(TEXT("the list of slots is blank"), PutFile(ESaveTest::GetFileName(State->Settings.IndexSlot, Copy), Blank));
		}
		TestTrue(TEXT("the next save"), Save->SaveNow(Slot).IsSuccess());
		TestTrue(TEXT("writes it again"), ESaveStorageTest::IsWholeList(ESaveTest::GetFileName(State->Settings.IndexSlot, 0))
			&& ESaveStorageTest::IsWholeList(ESaveTest::GetFileName(State->Settings.IndexSlot, 1)));
	}

	TestTrue(TEXT("the profile is blank"), PutFile(Profile, TArray<uint8>()));
	Save->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Add(TEXT("Hat"));
	TestTrue(TEXT("and is written all the same"), Save->SaveProfileNow().IsSuccess());

	TestTrue(TEXT("one more blank slot"), PutFile(ESaveTest::GetFileName(State->Slot, 0), TArray<uint8>()));
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("an asynchronous save over a blank file"), [State]()
	{
		return State->Saved.IsSet() && !State->Game.GetSubsystem<UESaveSubsystem>()->IsBusy();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("it succeeded"), State->Saved->IsSuccess() && State->Game.GetSubsystem<UESaveSubsystem>()->DoesSlotExist(State->Slot));
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveListFileHeldTest, "UnrealExtendedSave.ListFileHeld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveListFileHeldTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		UESaveSubsystem* GetSave() const { return Game->GetSubsystem<UESaveSubsystem>(); }

		ESaveTest::FScopedSettings Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game = MakeShared<EFTest::FScopedGameInstance>();
		TArray<FString> Slots = { ESaveTest::MakeSlotName(), ESaveTest::MakeSlotName(), ESaveTest::MakeSlotName() };
		FString File = ESaveTest::GetFileName(Settings.IndexSlot, 0);
		TUniquePtr<ESaveStorageTest::FProtectedFile> Held;
		TOptional<FEFResult> Saved;
		TOptional<bool> Written;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	if (!TestNotNull(TEXT("the subsystem exists"), State->GetSave())) return false;
	const auto Done = [State]() { return State->Saved.IsSet() && !State->GetSave()->IsBusy(); };
	State->GetSave()->SaveSlot(State->Slots[0], [State](const FEFResult& Result) { State->Saved = Result; });
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the first save"), Done));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the list is written"), State->Saved->IsSuccess());
		State->Held = MakeUnique<ESaveStorageTest::FProtectedFile>(State->File);
		if (!State->Held->bProtected)
		{
			AddInfo(TEXT("This platform has no file that could be protected."));
			State->Written = false;
			return;
		}
		const TSharedRef<TArray<uint8>> Bytes = MakeShared<TArray<uint8>>();
		TestTrue(TEXT("the list can still be read"), UGameplayStatics::LoadDataFromSlot(*Bytes, State->File, UESaveSettings::Get()->UserIndex) && Bytes->Num() > 0);
		Bytes->Pop();
		// The answer that this failed comes on a later frame. Save Now must neither wait for it nor fail because of it.
		const double Start = FPlatformTime::Seconds();
		ESaveFile::Write(State->File, Bytes, [State](bool bWritten) { State->Written = bWritten; });
		TestTrue(TEXT("a save at once while one file of the list is held"), State->GetSave()->SaveNow(State->Slots[1]).IsSuccess());
		TestTrue(TEXT("the game did not stand still for it"), FPlatformTime::Seconds() - Start < 2.0);
		State->Saved.Reset();
		State->GetSave()->SaveSlot(State->Slots[2], [State](const FEFResult& Result) { State->Saved = Result; });
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("an asynchronous save while the file is held"), [State, Done]()
	{
		return State->Written.IsSet() && Done();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		if (!State->Held->bProtected) return;
		TestFalse(TEXT("the file was held all the time"), *State->Written);
		TestTrue(TEXT("the slot was saved"), State->Saved->IsSuccess());
		State->Game.Reset();
		State->Game = MakeShared<EFTest::FScopedGameInstance>();
		for (const FString& Slot : State->Slots)
		{
			TestTrue(TEXT("the list knows every slot after a restart"), ESaveTest::IsListed(State->GetSave(), Slot));
		}
		State->Held.Reset();
		TestTrue(TEXT("a save when the file is free again"), State->GetSave()->SaveNow(State->Slots[0]).IsSuccess());
		TArray<uint8> First;
		TArray<uint8> Other;
		const int32 User = UESaveSettings::Get()->UserIndex;
		TestTrue(TEXT("brings both files in line"), ESaveStorageTest::IsWholeList(State->File)
			&& UGameplayStatics::LoadDataFromSlot(First, State->File, User)
			&& UGameplayStatics::LoadDataFromSlot(Other, ESaveTest::GetFileName(State->Settings.IndexSlot, 1), User) && First == Other);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveIndexUserTest, "UnrealExtendedSave.UserIndexDuringSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveIndexUserTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		ESaveTest::FScopedSettings Settings;
		EFTest::FScopedGameInstance Game;
		FString Slot = ESaveTest::MakeSlotName();
		FGuid Original;
		TOptional<FEFResult> Result;
		int32 Answers = 0;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->Game.GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the subsystem exists"), Save) || !TestTrue(TEXT("a slot exists"), Save->SaveNow(State->Slot).IsSuccess())) return false;
	State->Original = Save->GetActiveData()->Info.Revision;
	Save->SaveSlot(State->Slot, [State](const FEFResult& Answer)
	{
		++State->Answers;
		State->Result = Answer;
	});
	{
		// The blocking save takes over an outstanding asynchronous scan on the game thread.
		UESaveSettings* Settings = GetMutableDefault<UESaveSettings>();
		const TGuardValue<int32> ChangeUser(Settings->UserIndex, Settings->UserIndex == 0 ? 1 : 0);
		TestTrue(TEXT("another platform user cannot see this list"), Save->GetSlots().IsEmpty());
		TestFalse(TEXT("the previous profile cannot be saved for this user"), Save->CanSaveProfile());
		TestTrue(TEXT("the blocking save is cancelled"), Save->SaveNow(State->Slot).IsCancelled());
		TestFalse(TEXT("the other user cannot delete this slot"), Save->DeleteSlot(State->Slot));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the original read callback"), [State]()
	{
		return State->Result.IsSet() && !State->Game.GetSubsystem<UESaveSubsystem>()->IsBusy();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Current = State->Game.GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("the takeover cancelled the original capture once"), State->Result.IsSet() && State->Result->IsCancelled() && State->Answers == 1);
		const UESaveGameData* Stored = Current->PeekSlot(State->Slot);
		TestTrue(TEXT("the original data is intact"), Stored && Stored->Info.Revision == State->Original);
		TestTrue(TEXT("the original user can save again"), Current->SaveNow(State->Slot).IsSuccess());
	}));
	return true;
}

namespace ESaveStorageTest
{
	void FillSnapshot(TArray<uint8>& Bytes)
	{
		// Use the high bits to avoid easily compressed patterns.
		FRandomStream Random(1717);
		Bytes.SetNumUninitialized(2 * 1024 * 1024);
		for (uint8& Byte : Bytes)
		{
			Byte = static_cast<uint8>(Random.GetUnsignedInt() >> 24);
		}
	}

	/** Compare the saved byte array directly without formatting millions of numbers as text. */
	bool HasSnapshot(const UESaveGameData& Data, const TArray<uint8>& Expected)
	{
		const FName Id = UESaveGameData::GetSaveObjectId(UESaveTestBulkProgress::StaticClass());
		const FESaveRecord* Record = Data.Records.Find(Id);
		if (!Record) return false;
		const TArray<ESaveValueList::FEntry> Entries = ESaveValueList::GetEntries(Record->Values);
		const ESaveValueList::FEntry* Bytes = ESaveValueList::FindEntry(Data.Names, Entries, TEXT("Bytes"));
		constexpr int32 CountBytes = sizeof(int32);
		return Bytes && Bytes->End - Bytes->ValueStart == CountBytes + Expected.Num()
			&& FMemory::Memcmp(Record->Values.GetData() + Bytes->ValueStart + CountBytes, Expected.GetData(), Expected.Num()) == 0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveLargeSlotRotationTest, "UnrealExtendedSave.LargeSlotRotation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveLargeSlotRotationTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		ESaveTest::FScopedSettings Settings;
		EFTest::FScopedGameInstance Game;
		FString Slot = ESaveTest::MakeSlotName();
		FString Backup = ESaveTest::GetFileName(Slot, 1);
		TArray<uint8> Previous;
		TArray<uint8> Expected;
		FESaveSeal PreviousSeal;
		FGuid Latest;
		TOptional<FEFResult> Saved;
		TOptional<FEFResult> Loaded;
		bool bUsedBackup = false;
		double SaveMs = 0;
		double LoadMs = 0;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->Game.GetSubsystem<UESaveSubsystem>();
	UESaveTestBulkProgress* Progress = Save ? Save->GetSaveObject<UESaveTestBulkProgress>() : nullptr;
	if (!TestNotNull(TEXT("the bulk save object exists"), Progress)) return false;

	ESaveStorageTest::FillSnapshot(Progress->Bytes);
	if (!TestTrue(TEXT("write the primary"), Save->SaveNow(State->Slot).IsSuccess())) return false;
	Progress->Bytes[0] ^= 1;
	if (!TestTrue(TEXT("write the other copy"), Save->SaveNow(State->Slot).IsSuccess())) return false;
	const int32 User = UESaveSettings::Get()->UserIndex;
	if (!TestTrue(TEXT("the second snapshot is on disk"), UGameplayStatics::LoadDataFromSlot(State->Previous, State->Backup, User)
		&& ESaveFile::Check(State->Previous, State->PreviousSeal)
		&& State->PreviousSeal.Revision == Save->GetActiveData()->Info.Revision)) return false;

	Progress->Bytes.Last() ^= 1;
	State->Expected = Progress->Bytes;
	ESavePrivate::CountSlotReads(State->Slot);
	Save->SaveSlot(State->Slot, [State, Start = FPlatformTime::Seconds()](const FEFResult& Result)
	{
		State->SaveMs = (FPlatformTime::Seconds() - Start) * 1000.0;
		State->Saved = Result;
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("rotate two large copies"), [State]()
	{
		return State->Saved.IsSet() && !State->Game.GetSubsystem<UESaveSubsystem>()->IsBusy();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, User]()
	{
		TestEqual(TEXT("the third asynchronous save reads each file once"), ESavePrivate::GetSlotReadCount(), 2);
		ESavePrivate::CountSlotReads(FString());
		if (!TestTrue(TEXT("the third save completed"), State->Saved.IsSet() && State->Saved->IsSuccess())) return;
		UESaveSubsystem* Current = State->Game.GetSubsystem<UESaveSubsystem>();
		const FESaveSlotInfo& Info = Current->GetActiveData()->Info;
		State->Latest = Info.Revision;
		TestTrue(TEXT("the third revision follows the second"), State->Latest.IsValid() && State->Latest != State->PreviousSeal.Revision
			&& Info.SaveSequence > State->PreviousSeal.Sequence && !Info.EarlierRevisions.IsEmpty()
			&& Info.EarlierRevisions[0] == State->PreviousSeal.Revision);
		TArray<uint8> Kept;
		TestTrue(TEXT("rotation preserved every byte of the backup"), UGameplayStatics::LoadDataFromSlot(Kept, State->Backup, User)
			&& Kept == State->Previous);
		Current->StartNewGame();
		TestTrue(TEXT("the new game begins empty"), Current->GetSaveObject<UESaveTestBulkProgress>()->Bytes.IsEmpty());
		Current->LoadSlot(State->Slot, EESaveLoadMode::DataOnly, [State, Start = FPlatformTime::Seconds()](const FEFResult& Result, bool bBackup)
		{
			State->LoadMs = (FPlatformTime::Seconds() - Start) * 1000.0;
			State->Loaded = Result;
			State->bUsedBackup = bBackup;
		});
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("restore the large slot"), [State]()
	{
		return !State->Saved.IsSet() || !State->Saved->IsSuccess() || State->Loaded.IsSet();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		if (!State->Saved.IsSet() || !State->Saved->IsSuccess()) return;
		UESaveSubsystem* Current = State->Game.GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("load chose the newest revision"), State->Loaded.IsSet() && State->Loaded->IsSuccess() && !State->bUsedBackup
			&& Current->GetActiveData()->Info.Revision == State->Latest);
		TestTrue(TEXT("all 2 MiB survived rotation and restore"), Current->GetSaveObject<UESaveTestBulkProgress>()->Bytes == State->Expected);
		AddInfo(FString::Printf(TEXT("2 MiB async rotation took %.1f ms and load took %.1f ms, including platform I/O and frame waits."),
			State->SaveMs, State->LoadMs));
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveLargeSlotTakeoverTest, "UnrealExtendedSave.LargeSlotTakeover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveLargeSlotTakeoverTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		ESaveTest::FScopedSettings Settings;
		EFTest::FScopedGameInstance Game;
		FString Slot = ESaveTest::MakeSlotName();
		FString Primary = ESaveTest::GetFileName(Slot, 0);
		TStrongObjectPtr<UESaveTestObject> Observer;
		TOptional<FEFResult> Result;
		int32 Answers = 0;
		FGuid Latest;
		TArray<uint8> LatestFile;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->Game.GetSubsystem<UESaveSubsystem>();
	UESaveTestBulkProgress* Progress = Save ? Save->GetSaveObject<UESaveTestBulkProgress>() : nullptr;
	if (!TestNotNull(TEXT("the bulk save object exists"), Progress)) return false;
	ESaveStorageTest::FillSnapshot(Progress->Bytes);
	const TArray<uint8> Original = Progress->Bytes;
	const int32 User = UESaveSettings::Get()->UserIndex;
	State->Observer.Reset(NewObject<UESaveTestObject>());
	Save->RegisterSaveable(State->Observer.Get(), EESaveTarget::Slot);

	// An empty slot starts capture immediately, with no platform read before the worker.
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result)
	{
		++State->Answers;
		State->Result = Result;
	});
	Progress->Bytes[0] ^= 1;
	const UESaveGameData* Taken = Save->PeekSlot(State->Slot);
	if (!TestTrue(TEXT("peek returned the pre-edit snapshot"), Taken
		&& Taken->Info.Revision == Save->GetActiveData()->Info.Revision && ESaveStorageTest::HasSnapshot(*Taken, Original))) return false;
	TestEqual(TEXT("peek did not capture twice"), State->Observer->BeforeSaveCalls, 1);
	const FGuid Previous = Taken->Info.Revision;

	if (!TestTrue(TEXT("a blocking save captures the live edit"), Save->SaveNow(State->Slot).IsSuccess())) return false;
	const UESaveGameData* Next = Save->PeekSlot(State->Slot);
	TestTrue(TEXT("the new bytes follow the original snapshot"), Next && Next->Info.Revision == Save->GetActiveData()->Info.Revision
		&& !Next->Info.EarlierRevisions.IsEmpty() && Next->Info.EarlierRevisions[0] == Previous
		&& ESaveStorageTest::HasSnapshot(*Next, Progress->Bytes));

	// Reuse the pending write's destination before its late callback gets a chance to run.
	Progress->Bytes.Last() ^= 1;
	if (!TestTrue(TEXT("a later snapshot takes the same file"), Save->SaveNow(State->Slot).IsSuccess()
		&& UGameplayStatics::LoadDataFromSlot(State->LatestFile, State->Primary, User))) return false;
	State->Latest = Save->GetActiveData()->Info.Revision;
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the delayed large write callback"), [State]()
	{
		return State->Result.IsSet() && !State->Game.GetSubsystem<UESaveSubsystem>()->IsBusy();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, User]()
	{
		TestTrue(TEXT("the pending request succeeded exactly once"), State->Result.IsSet() && State->Result->IsSuccess() && State->Answers == 1);
		TestEqual(TEXT("the late write callback never recaptured"), State->Observer->BeforeSaveCalls, 3);
		UESaveSubsystem* Current = State->Game.GetSubsystem<UESaveSubsystem>();
		const UESaveGameData* Latest = Current->PeekSlot(State->Slot);
		TArray<uint8> Stored;
		TestTrue(TEXT("the last revision and all of its bytes survived"), Latest && Latest->Info.Revision == State->Latest
			&& Current->GetActiveData()->Info.Revision == State->Latest
			&& ESaveStorageTest::HasSnapshot(*Latest, Current->GetSaveObject<UESaveTestBulkProgress>()->Bytes)
			&& UGameplayStatics::LoadDataFromSlot(Stored, State->Primary, User) && Stored == State->LatestFile);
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

	// With both files written in this session, the destination is checked only after capture.
	const FString Known = ESaveTest::MakeSlotName();
	if (!TestTrue(TEXT("establish both copies"), Save->SaveNow(Known).IsSuccess() && Save->SaveNow(Known).IsSuccess())) return false;
	ESavePrivate::CountSlotReads(Known);
	const FEFResult Third = Save->SaveNow(Known);
	TestEqual(TEXT("the third blocking save reads each file once"), ESavePrivate::GetSlotReadCount(), 2);
	ESavePrivate::CountSlotReads(FString());
	if (!TestTrue(TEXT("the third blocking save succeeded"), Third.IsSuccess())) return false;

	const FString Destination = ESaveTest::GetFileName(Known, 1);
	if (!TestTrue(TEXT("the existing backup is readable"), UGameplayStatics::LoadDataFromSlot(External, Destination, User)
		&& ESaveFile::Check(External, Seal))) return false;
	const FGuid Before = Save->GetActiveData()->Info.Revision;
	Seal.Sequence = Save->GetActiveData()->Info.SaveSequence + 10;
	Seal.Revision = FGuid::NewGuid();
	ESaveFile::Seal(External, Seal);
	if (!TestTrue(TEXT("an external writer replaced the existing backup"), UGameplayStatics::SaveDataToSlot(External, Destination, User))) return false;
	const int32 Captures = Object->BeforeSaveCalls;
	TestTrue(TEXT("an unexpected newer destination blocks the write"), Save->SaveNow(Known).HasCode(ESaveResultCodes::Blocked));
	TestEqual(TEXT("the blocked write never recaptured"), Object->BeforeSaveCalls, Captures + 1);
	TestTrue(TEXT("the failed attempt preserved both revisions"), Save->GetActiveData()->Info.Revision == Before
		&& UGameplayStatics::LoadDataFromSlot(Kept, Destination, User) && Kept == External);
	TestTrue(TEXT("the next request rescans and follows the external revision"), Save->SaveNow(Known).IsSuccess()
		&& Save->GetActiveData()->Info.SaveSequence > Seal.Sequence && !Save->GetActiveData()->Info.EarlierRevisions.IsEmpty()
		&& Save->GetActiveData()->Info.EarlierRevisions[0] == Seal.Revision);
	TestEqual(TEXT("the retry captured exactly once"), Object->BeforeSaveCalls, Captures + 2);
	TestTrue(TEXT("the new backup remains byte-identical"), UGameplayStatics::LoadDataFromSlot(Kept, Destination, User) && Kept == External);

	// Losing the verified source after preflight must not redirect a fast rotation.
	const FString Source = ESaveTest::GetFileName(Known, 0);
	Object->BeforeSave = [this, Source, User]()
	{
		TestTrue(TEXT("the verified source disappeared during capture"), UGameplayStatics::DeleteGameInSlot(Source, User));
	};
	TestTrue(TEXT("a missing source stops the rotation"), Save->SaveNow(Known).HasCode(ESaveResultCodes::Blocked));
	Object->BeforeSave = nullptr;
	TestTrue(TEXT("the remaining backup is untouched"), !UGameplayStatics::DoesSaveGameExist(Source, User)
		&& UGameplayStatics::LoadDataFromSlot(Kept, Destination, User) && Kept == External);
	TestTrue(TEXT("the following attempt repairs the missing copy"), Save->SaveNow(Known).IsSuccess()
		&& UGameplayStatics::DoesSaveGameExist(Source, User)
		&& UGameplayStatics::LoadDataFromSlot(Kept, Destination, User) && Kept == External);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveThumbnailTest, "UnrealExtendedSave.SlotThumbnails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveThumbnailTest::RunTest(const FString& Parameters)
{
	struct FAnswer
	{
		FEFResult Result;
		TArray<uint8> Image;
	};
	struct FState
	{
		UESaveSubsystem* GetSave() const { return Game->GetSubsystem<UESaveSubsystem>(); }

		FESaveSlotInfo GetListed(const FString& SlotName) const
		{
			const TArray<FESaveSlotInfo> Slots = GetSave()->GetSlots();
			const FESaveSlotInfo* Info = Slots.FindByPredicate([&SlotName](const FESaveSlotInfo& Candidate) { return Candidate.SlotName == SlotName; });
			return Info ? *Info : FESaveSlotInfo();
		}

		/** The list of slots as it is on disk. */
		UESaveIndex* ReadList() const
		{
			TArray<uint8> Bytes;
			FESaveSeal Seal;
			return UGameplayStatics::LoadDataFromSlot(Bytes, ESaveTest::GetFileName(Settings->IndexSlot, 0), UESaveSettings::Get()->UserIndex) && ESaveFile::Check(Bytes, Seal)
				? Cast<UESaveIndex>(UGameplayStatics::LoadGameFromMemory(Bytes)) : nullptr;
		}

		TSharedPtr<ESaveTest::FScopedSettings> Settings = MakeShared<ESaveTest::FScopedSettings>();
		TSharedPtr<EFTest::FScopedGameInstance> Game = MakeShared<EFTest::FScopedGameInstance>();
		FString Slot = ESaveTest::MakeSlotName();
		FString Plain = ESaveTest::MakeSlotName();
		TArray<uint8> Older = { 1, 2, 3 };
		TArray<uint8> Newer;
		TArray<FAnswer> Answers;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->GetSave();
	if (!TestNotNull(TEXT("the subsystem exists"), Save)) return false;
	const auto Ask = [State](const FString& SlotName)
	{
		State->GetSave()->LoadSlotThumbnail(SlotName, [State](const FEFResult& Result, const TArray<uint8>& Image) { State->Answers.Add({ Result, Image }); });
	};

	Save->SetNextSaveThumbnail(State->Older);
	TestTrue(TEXT("a save with an image"), Save->SaveNow(State->Slot).IsSuccess());
	State->Newer.Init(7, 100000);
	Save->SetNextSaveThumbnail(State->Newer);
	TestTrue(TEXT("and another one over it"), Save->SaveNow(State->Slot).IsSuccess());
	Ask(State->Slot);
	TestEqual(TEXT("nobody is answered before the call returns"), State->Answers.Num(), 0);
	TestTrue(TEXT("the list says that there is an image"), State->GetListed(State->Slot).bHasThumbnail);
	TestTrue(TEXT("and leaves it out"), State->GetListed(State->Slot).Thumbnail.IsEmpty());
	const UESaveIndex* List = State->ReadList();
	const FESaveSlotInfo* Written = List ? List->FindSlot(State->Slot) : nullptr;
	TestTrue(TEXT("on disk as well"), Written && Written->bHasThumbnail && Written->Thumbnail.IsEmpty());

	// Another game has no image of its own.
	Save->StartNewGame();
	TestTrue(TEXT("a save without an image"), Save->SaveNow(State->Plain).IsSuccess());
	TestFalse(TEXT("the list says so"), State->GetListed(State->Plain).bHasThumbnail);
	Ask(State->Plain);
	Ask(State->Slot);
	Ask(TEXT("No such slot"));
	Ask(TEXT("../Other"));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("five answers"), [State]() { return State->Answers.Num() == 5; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, Ask]()
	{
		int32 Found = 0;
		int32 Empty = 0;
		int32 Missing = 0;
		int32 Invalid = 0;
		for (const FAnswer& Answer : State->Answers)
		{
			Found += Answer.Result.IsSuccess() && Answer.Image == State->Newer ? 1 : 0;
			Empty += Answer.Result.IsSuccess() && Answer.Image.IsEmpty() ? 1 : 0;
			Missing += Answer.Result.HasCode(ESaveResultCodes::NotFound) ? 1 : 0;
			Invalid += Answer.Result.HasCode(EFResultCodes::InvalidArgument) ? 1 : 0;
		}
		TestEqual(TEXT("the newer image comes from the active save and from disk"), Found, 2);
		TestEqual(TEXT("a slot without one is no failure"), Empty, 1);
		TestEqual(TEXT("a slot that is not there is"), Missing, 1);
		TestEqual(TEXT("and so is an invalid name"), Invalid, 1);

		// The newest file is damaged. The menu shows the save that a load would use.
		const FString Newest = ESaveTest::GetFileName(State->Slot, 1);
		const int32 User = UESaveSettings::Get()->UserIndex;
		TArray<uint8> Bytes;
		TestTrue(TEXT("the newest file is cut short"), UGameplayStatics::LoadDataFromSlot(Bytes, Newest, User));
		Bytes.SetNum(Bytes.Num() / 2);
		TestTrue(TEXT("on disk"), UGameplayStatics::SaveDataToSlot(Bytes, Newest, User));
		State->Answers.Reset();
		Ask(State->Slot);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the image of a damaged slot"), [State]() { return State->Answers.Num() == 1; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("it is the one in the backup"), State->Answers[0].Result.IsSuccess() && State->Answers[0].Image == State->Older);

		// An earlier version of the plugin wrote the images into the list.
		State->Game.Reset();
		UESaveIndex* Old = State->ReadList();
		FESaveSlotInfo* Entry = Old ? Old->FindSlot(State->Slot) : nullptr;
		if (!TestNotNull(TEXT("the slot is in the list"), Entry)) return;
		Entry->bHasThumbnail = false;
		Entry->Thumbnail = State->Newer;
		++Old->WriteCount;
		TArray<uint8> Bytes;
		TestTrue(TEXT("an old list"), UGameplayStatics::SaveGameToMemory(Old, Bytes));
		FESaveSeal Seal;
		Seal.Format = ESaveFormat::List;
		Seal.Sequence = Old->WriteCount;
		Seal.TimeUtc = FDateTime::UtcNow();
		ESaveFile::Seal(Bytes, Seal);
		TestTrue(TEXT("is written"), UGameplayStatics::SaveDataToSlot(Bytes, ESaveTest::GetFileName(State->Settings->IndexSlot, 0), UESaveSettings::Get()->UserIndex));
		State->Game = MakeShared<EFTest::FScopedGameInstance>();
		TestTrue(TEXT("its image counts"), State->GetListed(State->Slot).bHasThumbnail);
		TestTrue(TEXT("and is dropped"), State->GetListed(State->Slot).Thumbnail.IsEmpty());
		TestTrue(TEXT("the next save writes the list"), State->GetSave()->SaveNow(State->Plain).IsSuccess());
		const UESaveIndex* Now = State->ReadList();
		const FESaveSlotInfo* Listed = Now ? Now->FindSlot(State->Slot) : nullptr;
		TestTrue(TEXT("without the image"), Listed && Listed->bHasThumbnail && Listed->Thumbnail.IsEmpty());
	}));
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
