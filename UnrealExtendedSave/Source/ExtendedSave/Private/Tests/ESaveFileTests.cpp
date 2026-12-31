// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESaveFile.h"
#include "ESaveGameData.h"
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
	Info.Extra.Add(TEXT("Difficulty"), TEXT("Hard"));

	const uint64 Health = Data->Names.Add(TEXT("Health"), TEXT("i32"));
	Data->Builds.Add({ { 7, 8 } });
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

#endif // WITH_DEV_AUTOMATION_TESTS
