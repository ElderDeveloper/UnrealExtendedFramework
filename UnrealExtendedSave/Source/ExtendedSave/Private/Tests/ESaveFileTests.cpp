// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESaveFile.h"
#include "Async/Async.h"
#include "CoreGlobals.h"
#include "ESaveGameData.h"
#include "ESaveTestFixture.h"
#include "HAL/PlatformProcess.h"
#include "Math/RandomStream.h"
#include "Testing/EFTestHelpers.h"
#include "Serialization/MemoryWriter.h"
#include "UObject/UnrealType.h"

namespace ESaveFileTestsPrivate
{
	/** Looks at every variable the struct has, so that one that is added later and forgotten in the file is noticed here. */
	template <typename T>
	void CheckCameBack(FAutomationTestBase& Test, const T& Saved, const T& Loaded)
	{
		const T Default;
		for (TFieldIterator<FProperty> It(T::StaticStruct()); It; ++It)
		{
			const FString Name = FString::Printf(TEXT("%s.%s"), *T::StaticStruct()->GetName(), *It->GetName());
			Test.TestFalse(*FString::Printf(TEXT("%s has its default value in this test"), *Name), It->Identical_InContainer(&Saved, &Default));
			Test.TestTrue(*FString::Printf(TEXT("%s comes back"), *Name), It->Identical_InContainer(&Saved, &Loaded));
		}
	}
}

/** Everything that belongs to a save is in the slot's file. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSlotFileTest, "UnrealExtendedSave.SlotFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSlotFileTest::RunTest(const FString& Parameters)
{
	using namespace ESaveFileTestsPrivate;

	UESaveGameData* Data = NewObject<UESaveGameData>();
	FESaveSlotInfo& Info = Data->Info;
	Info.SlotName = TEXT("Slot");
	Info.DisplayName = TEXT("Çadır, \"camp\"");
	Info.SaveTimeUtc = FDateTime(2026, 12, 30, 1, 2, 3, 4);
	Info.PlayTimeSeconds = 12.5;
	Info.LevelName = TEXT("/Game/Maps/Town");
	Info.SchemaVersion = 3;
	Info.FileFormat = ESaveFormat::Slot;
	Info.BuildVersion = TEXT("1.2");
	Info.SaveSequence = 1LL << 40;
	Info.Revision = FGuid(1, 2, 3, 4);
	Info.EarlierRevisions = { FGuid(5, 6, 7, 8), FGuid(9, 10, 11, 12) };
	Info.Thumbnail = { 5, 6 };
	Info.bHasThumbnail = true;
	Info.Extra.Add(TEXT("Difficulty"), TEXT("Hard"));

	const uint64 Health = Data->Names.Add(TEXT("Health"), TEXT("i32"));
	Data->Builds.Add(FESaveBuild::GetCurrent());
	FESaveRecord Record;
	Record.Id = TEXT("Actor");
	Record.World = TEXT("/Game/Maps/Town");
	Record.bSpawned = true;
	Record.bPlayer = true;
	Record.Class = FSoftClassPath(TEXT("/Script/Engine.Actor"));
	Record.bDestroyed = true;
	Record.bHasTransform = true;
	Record.Transform = FTransform(FRotator(10.0, 20.0, 30.0), FVector(1.5, -2.0e7, 3.0), FVector(1.0, 2.0, 3.0));
	Record.Version = 9;
	Record.Build = 0;
	Record.Values = { 1, 2, 3 };
	FESaveComponentRecord& Component = Record.Components.AddDefaulted_GetRef();
	Component.Name = TEXT("Stats");
	Component.Values = { 4 };
	FESaveInnerObject& Inner = Record.Inner.AddDefaulted_GetRef();
	Inner.Class = FSoftClassPath(TEXT("/Script/CoreUObject.Object"));
	Inner.Path = TEXT("Inventory.Sword");
	Inner.Owner = TEXT("Other");
	Inner.Values = { 5, 6 };
	Data->Records.Add(Record.Id, Record);

	TArray<uint8> Bytes = ESaveFile::Pack(*Data);
	FESaveSlotInfo LoadedInfo;
	TestFalse(TEXT("without a seal it is not a slot's file yet"), ESaveFile::UnpackInfo(Bytes, LoadedInfo) || ESaveFile::Unpack(Bytes));
	FESaveSeal Seal;
	Seal.Format = Info.FileFormat;
	Seal.Sequence = Info.SaveSequence;
	Seal.Revision = Info.Revision;
	Seal.TimeUtc = Info.SaveTimeUtc;
	ESaveFile::Seal(Bytes, Seal);
	TestTrue(TEXT("the info can be read alone"), ESaveFile::UnpackInfo(Bytes, LoadedInfo));
	CheckCameBack(*this, Info, LoadedInfo);

	const UESaveGameData* Loaded = ESaveFile::Unpack(Bytes);
	if (!TestNotNull(TEXT("the file can be read"), Loaded))
	{
		return false;
	}
	CheckCameBack(*this, Info, Loaded->Info);
	const FESaveRecord* LoadedRecord = Loaded->Records.Find(Record.Id);
	if (!TestNotNull(TEXT("the record comes back"), LoadedRecord) || !TestTrue(TEXT("with its component and its object"), LoadedRecord->Components.Num() == 1 && LoadedRecord->Inner.Num() == 1))
	{
		return false;
	}
	CheckCameBack(*this, Record, *LoadedRecord);
	CheckCameBack(*this, Component, LoadedRecord->Components[0]);
	CheckCameBack(*this, Inner, LoadedRecord->Inner[0]);
	const FESaveNames::FVariable* Variable = Loaded->Names.Find(Health);
	TestTrue(TEXT("the names come back"), Variable && Variable->Name == TEXT("Health") && Variable->Type == TEXT("i32"));
	TestTrue(TEXT("the builds come back"), Loaded->Builds == Data->Builds);

	// Format 3 is the same without the saves that were in the slot before.
	TArray<uint8> Earlier;
	FMemoryWriter EarlierWriter(Earlier, /*bIsPersistent*/ true);
	EarlierWriter << Info.EarlierRevisions;
	TArray<uint8> Older = ESaveFile::Pack(*Data);
	int32 Place = 0;
	while (Place + Earlier.Num() < Older.Num() && FMemory::Memcmp(Older.GetData() + Place, Earlier.GetData(), Earlier.Num()) != 0)
	{
		++Place;
	}
	Older.RemoveAt(Place, Earlier.Num());
	Seal.Format = 3;
	ESaveFile::Seal(Older, Seal);
	const UESaveGameData* LoadedOlder = ESaveFile::Unpack(Older);
	if (TestNotNull(TEXT("a file of format 3 can be read"), LoadedOlder))
	{
		TestEqual(TEXT("it names no saves before it"), LoadedOlder->Info.EarlierRevisions.Num(), 0);
		TestEqual(TEXT("what comes before that in the file is right"), LoadedOlder->Info.Extra.FindRef(TEXT("Difficulty")), FString(TEXT("Hard")));
		TestTrue(TEXT("and what comes after it"), LoadedOlder->Records.Contains(Record.Id) && LoadedOlder->Builds == Data->Builds);
	}
	TestFalse(TEXT("the formats before 3 are not read"), ESaveFile::CanRead(2));

	for (const int32 Format : { ESaveFormat::OldestSlot - 1, ESaveFormat::Slot + 1 })
	{
		Seal.Format = Format;
		ESaveFile::Seal(Bytes, Seal);
		TestNull(TEXT("another format is not read, whatever the file holds"), ESaveFile::Unpack(Bytes));
		TestTrue(TEXT("its seal still tells the format"), ESaveFile::UnpackInfo(Bytes, LoadedInfo) && LoadedInfo.FileFormat == Format);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveVerifiedFileTest, "UnrealExtendedSave.VerifiedFileReads",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveVerifiedFileTest::RunTest(const FString& Parameters)
{
	UESaveGameData* Data = NewObject<UESaveGameData>();
	Data->Info.SlotName = TEXT("Large");
	Data->Info.FileFormat = ESaveFormat::Slot;
	const FName Id(TEXT("Inventory"));
	FESaveRecord& Record = Data->Records.FindOrAdd(Id);
	Record.Id = Id;
	Record.Values.SetNumZeroed(2 * 1024 * 1024);
	FESaveSeal Seal;
	Seal.Format = ESaveFormat::Slot;
	Seal.Sequence = 1;
	Seal.Revision = FGuid::NewGuid();
	Seal.TimeUtc = FDateTime::UtcNow();

	for (const bool bDense : { false, true })
	{
		if (bDense)
		{
			// High-entropy bytes exercise the uncompressed fallback in addition to the zero-filled case.
			FRandomStream Random(21);
			for (uint8& Byte : Record.Values)
			{
				Byte = static_cast<uint8>(Random.GetUnsignedInt() >> 24);
			}
		}
		TArray<uint8> Bytes = ESaveFile::Pack(*Data);
		ESaveFile::Seal(Bytes, Seal);
		FESaveSeal Candidate;
		FESaveSlotInfo Info;
		if (!TestTrue(TEXT("the footer can order the copy"), ESaveFile::ReadSeal(Bytes, Candidate) && Candidate.Revision == Seal.Revision))
		{
			return false;
		}
		TestFalse(TEXT("a footer alone cannot verify the header"), ESaveFile::UnpackInfoVerified(Bytes, Candidate, Info));
		TestNull(TEXT("a footer alone cannot verify records"), ESaveFile::UnpackVerified(Bytes, Candidate));
		TestFalse(TEXT("a footer alone cannot authorize a reseal"), ESaveFile::ResealVerified(Bytes, Candidate, Seal));

		FESaveSeal Checked;
		if (!TestTrue(TEXT("one full pass checks the body and reads metadata"),
			ESaveFile::UnpackInfo(Bytes, Info, Checked) && Info.SlotName == Data->Info.SlotName)) return false;
		FESaveSlotInfo Validated;
		TestTrue(TEXT("full validation returns the same revision without creating a live save"),
			ESaveFile::ValidateBodyVerified(Bytes, Checked, &Validated) && Validated.Revision == Info.Revision);
		const UESaveGameData* Loaded = ESaveFile::UnpackVerified(Bytes, Checked);
		const FESaveRecord* Restored = Loaded ? Loaded->Records.Find(Id) : nullptr;
		TestTrue(TEXT("the entire record is intact"), Restored && Restored->Values == Record.Values);

		const int32 Length = Bytes.Num();
		FESaveSeal Local = Checked;
		++Local.Sequence;
		TestTrue(TEXT("a verified reseal replaces just the trailer"), ESaveFile::ResealVerified(Bytes, Checked, Local) && Bytes.Num() == Length);
		TestNull(TEXT("the prior seal no longer matches"), ESaveFile::UnpackVerified(Bytes, Checked));
		TestTrue(TEXT("a fresh full read validates the new sequence"), ESaveFile::UnpackInfo(Bytes, Info, Checked) && Info.SaveSequence == Local.Sequence);

		// Simulate a new platform read whose payload is damaged but whose trailer is intact.
		Bytes[Bytes.Num() / 2] ^= 1;
		TestTrue(TEXT("the footer still has the sequence"), ESaveFile::ReadSeal(Bytes, Candidate) && Candidate.Sequence == Local.Sequence);
		TestFalse(TEXT("a full read rejects the damaged body"), ESaveFile::Check(Bytes, Checked));
		TestNull(TEXT("a failed check invalidates its previous output"), ESaveFile::UnpackVerified(Bytes, Checked));
		TestFalse(TEXT("the normal metadata reader rejects damage"), ESaveFile::UnpackInfo(Bytes, Info));
		TestNull(TEXT("the normal slot reader rejects damage"), ESaveFile::Unpack(Bytes));
		Bytes.Pop();
		TestFalse(TEXT("a short trailer cannot be used for ordering"), ESaveFile::ReadSeal(Bytes, Candidate));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESavePackForWriteTest, "UnrealExtendedSave.PackForWrite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESavePackForWriteTest::RunTest(const FString& Parameters)
{
	UESaveGameData* Data = NewObject<UESaveGameData>();
	Data->Info.SlotName = TEXT("Snapshot");
	Data->Info.FileFormat = ESaveFormat::Slot;
	FESaveSeal Seal;
	Seal.Format = ESaveFormat::Slot;
	Seal.Sequence = 1;
	Seal.Revision = FGuid::NewGuid();
	Seal.TimeUtc = FDateTime::UtcNow();
	const TSharedRef<TArray<uint8>> Bytes = MakeShared<TArray<uint8>>();
	TFuture<void> Small = ESaveFile::PackForWrite(FESaveSnapshot(*Data), Seal, Bytes);
	if (!TestFalse(TEXT("small slots complete inline"), Small.IsValid())) return false;
	FESaveSeal Checked;
	TestTrue(TEXT("the small slot is sealed on return"), ESaveFile::Check(*Bytes, Checked) && Checked.Revision == Seal.Revision);

	const FName Id(TEXT("Inventory"));
	FESaveRecord& Record = Data->Records.FindOrAdd(Id);
	Record.Id = Id;
	Record.Values.SetNumZeroed(512 * 1024);
	Record.Values.Last() = 42;
	TArray<uint8> Expected = ESaveFile::Pack(*Data);
	ESaveFile::Seal(Expected, Seal);

	const bool bCanDispatch = FPlatformProcess::SupportsMultithreading() && GThreadPool != nullptr && !IsEngineExitRequested();
	const TSharedRef<TOptional<bool>> OnGameThread = MakeShared<TOptional<bool>>();
	TFuture<void> Large = ESaveFile::PackForWrite(FESaveSnapshot(*Data), Seal, Bytes, [OnGameThread]()
	{
		*OnGameThread = IsInGameThread();
	});
	// Neither the data nor the caller's seal has to stay unchanged after capture.
	Data->Info.SlotName = TEXT("Later");
	Data->Records.Reset();
	++Seal.Sequence;
	TestTrue(TEXT("large bodies use an available thread pool"), Large.IsValid() == bCanDispatch);
	if (Large.IsValid() && !TestTrue(TEXT("completion needs no game thread callbacks"), Large.WaitFor(FTimespan::FromSeconds(10)))) return false;
	TestTrue(TEXT("compression ran on the expected thread"), OnGameThread->IsSet() && OnGameThread->GetValue() == !bCanDispatch);
	TestTrue(TEXT("the snapshot is byte-identical to synchronous packing"), *Bytes == Expected);
	TestTrue(TEXT("the original revision and sequence survived"), ESaveFile::Check(*Bytes, Checked)
		&& Checked.Revision == Seal.Revision && Checked.Sequence == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveMalformedSlotTest, "UnrealExtendedSave.MalformedSlot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveMalformedSlotTest::RunTest(const FString& Parameters)
{
	FESaveSeal Seal;
	Seal.Format = ESaveFormat::Slot;
	Seal.Revision = FGuid::NewGuid();
	Seal.Sequence = 1;
	Seal.TimeUtc = FDateTime::UtcNow();
	UESaveGameData* Data = NewObject<UESaveGameData>();
	Data->Info.SlotName = TEXT("Slot");
	FESaveSlotInfo Info;

	// A valid checksum does not guarantee a valid payload. Neither the index nor the loader should
	// accept payload bytes in the seal or extra bytes between the payload and the seal.
	for (const int32 Difference : { -1, 1 })
	{
		TArray<uint8> Bytes = ESaveFile::Pack(*Data);
		Bytes.SetNumZeroed(Bytes.Num() + Difference);
		ESaveFile::Seal(Bytes, Seal);
		TestFalse(TEXT("the index rejects a wrong payload length"), ESaveFile::UnpackInfo(Bytes, Info));
		TestNull(TEXT("the loader rejects a wrong payload length"), ESaveFile::Unpack(Bytes));
	}

	// An empty uncompressed payload is three counts. Supply the fields separately to test malformed declarations.
	const auto MakeSlot = [&Seal](int32 Records, int32 PlainSize, FString Compression, bool bExtra)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes, /*bIsPersistent*/ true);
		uint32 Mark = 0x56415345;
		FESaveSlotInfo Header;
		Header.SlotName = TEXT("Slot");
		Header.FileFormat = Seal.Format;
		int64 Ticks = Seal.TimeUtc.GetTicks();
		Writer << Mark << Header.SlotName << Header.DisplayName << Ticks;
		Writer << Header.PlayTimeSeconds << Header.LevelName << Header.SchemaVersion << Header.FileFormat << Header.BuildVersion;
		Writer << Header.SaveSequence << Header.Revision << Header.Thumbnail << Header.Extra << Header.EarlierRevisions;
		int32 PackedSize = bExtra ? 16 : 12;
		int32 Empty = 0;
		Writer << Compression << PlainSize << PackedSize << Empty << Empty << Records;
		if (bExtra)
		{
			Writer << Empty;
		}
		ESaveFile::Seal(Bytes, Seal);
		return Bytes;
	};
	TestNotNull(TEXT("empty slot"), ESaveFile::Unpack(MakeSlot(0, 12, TEXT(""), false)));
	TestNull(TEXT("negative record count"), ESaveFile::Unpack(MakeSlot(-1, 12, TEXT(""), false)));
	TestNull(TEXT("trailing record bytes"), ESaveFile::Unpack(MakeSlot(0, 16, TEXT(""), true)));
	TestNull(TEXT("wrong plain size"), ESaveFile::Unpack(MakeSlot(0, 24, TEXT(""), false)));
	TestFalse(TEXT("impossible compressed size"), ESaveFile::UnpackInfo(MakeSlot(0, MAX_int32, TEXT("Zlib"), false), Info));
	TestFalse(TEXT("unknown compression"), ESaveFile::UnpackInfo(MakeSlot(0, 12, TEXT("Unknown"), false), Info));

	FESaveRecord Record;
	Record.Id = TEXT("Actor");
	Data->Records.Add(Record.Id, Record);
	Data->Records.Add(TEXT("Duplicate"), Record);
	TArray<uint8> Duplicate = ESaveFile::Pack(*Data);
	ESaveFile::Seal(Duplicate, Seal);
	TestNull(TEXT("duplicate record ids cannot replace each other"), ESaveFile::Unpack(Duplicate));

	Data->Records.Remove(TEXT("Duplicate"));
	Data->Records.FindChecked(Record.Id).Build = 0;
	TArray<uint8> MissingBuild = ESaveFile::Pack(*Data);
	ESaveFile::Seal(MissingBuild, Seal);
	TestNull(TEXT("missing build"), ESaveFile::Unpack(MissingBuild));
	Data->Builds.Add({ { 7, 8 } });
	TArray<uint8> BadBuild = ESaveFile::Pack(*Data);
	ESaveFile::Seal(BadBuild, Seal);
	TestNull(TEXT("truncated build descriptor"), ESaveFile::Unpack(BadBuild));

	Seal.bDeleted = true;
	TArray<uint8> FalseDelete = ESaveFile::Pack(*Data);
	ESaveFile::Seal(FalseDelete, Seal);
	FESaveSeal Read;
	TestFalse(TEXT("a slot cannot double as a deletion marker"), ESaveFile::Check(FalseDelete, Read));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveInterruptedIndexTest, "UnrealExtendedSave.InterruptedIndex",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveInterruptedIndexTest::RunTest(const FString& Parameters)
{
	ESaveTest::FScopedSettings Settings;
	const int32 UserIndex = GetDefault<UESaveSettings>()->UserIndex;
	const FString Reused = ESaveTest::MakeSlotName();
	const FString Download = ESaveTest::MakeSlotName();
	UESaveIndex* Index = NewObject<UESaveIndex>();
	Index->WriteCount = 1;
	const auto WriteSlot = [this, UserIndex](const FString& SlotName, int32 Copy, int64 Sequence)
	{
		UESaveGameData* Data = NewObject<UESaveGameData>();
		Data->Info.SlotName = SlotName;
		Data->Info.SaveSequence = Sequence;
		Data->Info.FileFormat = ESaveFormat::Slot;
		Data->Info.Revision = FGuid::NewGuid();
		FESaveSeal Seal;
		Seal.Format = ESaveFormat::Slot;
		Seal.Sequence = Sequence;
		Seal.Revision = Data->Info.Revision;
		Seal.TimeUtc = FDateTime::UtcNow();
		TArray<uint8> Bytes = ESaveFile::Pack(*Data);
		ESaveFile::Seal(Bytes, Seal);
		TestTrue(TEXT("slot written"), UGameplayStatics::SaveDataToSlot(Bytes, ESaveTest::GetFileName(SlotName, Copy), UserIndex));
		return Data->Info;
	};

	const FESaveSlotInfo Older = WriteSlot(Reused, 0, 1);
	Index->RecordSlot(Older, 0);
	Index->DeletesDue.FindOrAdd(Reused).Revisions.Add(Older.Revision);
	const FESaveSlotInfo Newer = WriteSlot(Reused, 1, 2);
	// A download can reach disk before the first local entry for its slot was added.
	Index->BeingWritten.Add(Download);
	WriteSlot(Download, 0, 3);
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("index serialized"), UGameplayStatics::SaveGameToMemory(Index, Bytes)))
	{
		return false;
	}
	FESaveSeal Seal;
	Seal.Format = ESaveFormat::List;
	Seal.Sequence = Index->WriteCount;
	Seal.TimeUtc = FDateTime::UtcNow();
	ESaveFile::Seal(Bytes, Seal);
	TestTrue(TEXT("interrupted index written"), UGameplayStatics::SaveDataToSlot(Bytes, ESaveTest::GetFileName(Settings.IndexSlot, 0), UserIndex));

	EFTest::FScopedGameInstance Game;
	UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("save subsystem"), Save))
	{
		return false;
	}
	TestTrue(TEXT("a pending deletion preserves a new revision"), UGameplayStatics::DoesSaveGameExist(ESaveTest::GetFileName(Reused, 1), UserIndex));
	TestTrue(TEXT("the list learns the new revision"), Save->GetSlots().ContainsByPredicate([&Newer](const FESaveSlotInfo& Listed)
	{
		return Listed.SlotName == Newer.SlotName && Listed.Revision == Newer.Revision;
	}));
	TestTrue(TEXT("a first download is found even when its index entry was never written"), ESaveTest::IsListed(Save, Download));

	TestTrue(TEXT("the listed copy disappears"), UGameplayStatics::DeleteGameInSlot(ESaveTest::GetFileName(Reused, 1), UserIndex));
	TestTrue(TEXT("the next save succeeds"), Save->SaveNow(Reused).IsSuccess());
	TArray<uint8> Backup;
	FESaveSeal BackupSeal;
	TestTrue(TEXT("the sole remaining backup is untouched"), UGameplayStatics::LoadDataFromSlot(Backup, ESaveTest::GetFileName(Reused, 0), UserIndex)
		&& ESaveFile::Check(Backup, BackupSeal) && BackupSeal.Revision == Older.Revision);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
