// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveCheck.h"

#include "ESaveCheckTypes.h"
#include "ESaveFile.h"
#include "ESaveGameData.h"
#include "ESaveReader.h"
#include "ESaveValueArchive.h"
#include "ESaveValueList.h"
#include "ESaveWriter.h"
#include "Engine/World.h"
#include "ExtendedSaveModule.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProperties.h"
#include "HAL/PlatformTime.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "UObject/CoreRedirects.h"
#include "UObject/Package.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Testing/EFTestHelpers.h"
#endif

namespace ESaveCheckPrivate
{
	constexpr int32 NumActors = 500;

	const FName ValuesId = TEXT("Values");
	const FName ProgressId = TEXT("Progress");
	const FName OldId = TEXT("Old");
	const FName FirstId = TEXT("First");
	const FName SecondId = TEXT("Second");
	const FName GoneId = TEXT("Gone");

	/** Knows the examples by the ids they are given. */
	class FDirectory : public IESaveDirectory
	{
	public:
		void Add(UObject& Object, const FName Id)
		{
			Objects.Add(Id, &Object);
		}

		virtual FName GetId(const UObject& Object) override
		{
			for (const TPair<FName, TWeakObjectPtr<UObject>>& Pair : Objects)
			{
				if (Pair.Value.Get() == &Object)
				{
					return Pair.Key;
				}
			}
			return FName();
		}

		virtual UObject* Find(const FName Id) override
		{
			return Objects.FindRef(Id).Get();
		}

		virtual void Report(const FString& Subject, const FString& Problem) override
		{
			Reports.AddUnique(Subject + TEXT(" ") + Problem);
		}

		/** What a developer would have been told. */
		TArray<FString> Reports;

	private:
		TMap<FName, TWeakObjectPtr<UObject>> Objects;
	};

	void Write(UObject& Object, const FName Id, const bool bWhole, IESaveDirectory& Directory, UESaveGameData& Data)
	{
		FESaveRecord Record;
		Record.Id = Id;
		Record.Build = Data.FindOrAddCurrentBuild();
		TArray<UActorComponent*> Components;
		if (const AESaveCheckActor* Actor = Cast<AESaveCheckActor>(&Object))
		{
			Components.Add(Actor->Pouch);
		}
		FESaveWriter(Directory, Data.Names).Write(Object, Components, bWhole, Record);
		Data.Records.Add(Id, MoveTemp(Record));
	}

	void Read(UObject& Object, const FName Id, const bool bWhole, IESaveDirectory& Directory, const UESaveGameData& Data)
	{
		if (const FESaveRecord* Record = Data.Records.Find(Id))
		{
			FESaveReader Reader(Directory, Data);
			Reader.Add(Object, *Record, bWhole);
			Reader.ReadValues();
		}
	}

	// Unreal deliberately skips a redirect if the original class still exists. Both
	// versions of our fixtures are compiled together, so give the sample the paths
	// of two retired classes that really are absent from this process.
	const FString RetiredScope = TEXT("/Script/ExtendedSave.ESaveCheckV01Scope");
	const FString RetiredTrap = TEXT("/Script/ExtendedSave.ESaveCheckV01Trap");

	bool UseRetiredClassPaths(UESaveGameData& Data)
	{
		FESaveRecord& Old = Data.Records.FindChecked(OldId);
		const auto Entries = ESaveValueList::GetEntries(Old.Values);
		const FString LivePath = UESaveCheckOldScope::StaticClass()->GetPathName();
		for (const FString& Name : { FString(TEXT("SoftClass")), FString(TEXT("AnyClass")) })
		{
			const auto* Entry = ESaveValueList::FindEntry(Data.Names, Entries, Name);
			if (!Entry)
			{
				return false;
			}
			FMemoryReader Reader(Old.Values, true);
			Reader.Seek(Entry->ValueStart);
			if (Name == TEXT("AnyClass"))
			{
				uint8 Kind = 0;
				Reader << Kind;
				if (Kind != static_cast<uint8>(EESaveReferenceKind::Path))
				{
					return false;
				}
			}
			const int64 Offset = Reader.Tell();
			FString Path;
			Reader << Path;
			// The replacement is also ASCII and occupies exactly the same field.
			if (Path != LivePath || Reader.Tell() != Entry->End || Path.Len() != RetiredScope.Len())
			{
				return false;
			}
			Path = RetiredScope;
			FMemoryWriter Writer(Old.Values, true);
			Writer.Seek(Offset);
			Writer << Path;
		}
		for (FESaveInnerObject& Item : Old.Inner)
		{
			if (Item.Class == FSoftClassPath(UESaveCheckOldScope::StaticClass()))
			{
				Item.Class = FSoftClassPath(RetiredScope);
			}
			else if (Item.Class == FSoftClassPath(UESaveCheckOldTrap::StaticClass()))
			{
				Item.Class = FSoftClassPath(RetiredTrap);
			}
		}
		return true;
	}

	/** What has another name since the old version of the example classes. */
	void AddRedirects()
	{
		static bool bAdded = false;
		if (bAdded)
		{
			return;
		}
		bAdded = true;

		const FString Module = TEXT("/Script/ExtendedSave.");
		TArray<FCoreRedirect> Redirects;
		Redirects.Emplace(ECoreRedirectFlags::Type_Property, Module + TEXT("ESaveCheckNew.Health"), Module + TEXT("ESaveCheckNew.Vigour"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Struct, Module + TEXT("ESaveCheckOldPack"), Module + TEXT("ESaveCheckNewPack"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Struct, Module + TEXT("ESaveCheckOldCrate"), Module + TEXT("ESaveCheckNewCrate"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Property, Module + TEXT("ESaveCheckNewPack.Amount"), Module + TEXT("ESaveCheckNewPack.Number"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Class, RetiredScope, Module + TEXT("ESaveCheckScope"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Class, RetiredTrap, Module + TEXT("ESaveCheckTrap"));
		FCoreRedirects::AddRedirectList(Redirects, TEXT("UnrealExtendedSave check"));
	}

	TArray<uint8> MakeFile(UESaveGameData& Data)
	{
		TArray<uint8> Bytes = ESaveFile::Pack(Data);
		FESaveSeal Seal;
		Seal.Format = ESaveFormat::Slot;
		Seal.Revision = FGuid::NewGuid();  // no slot is read without one
		ESaveFile::Seal(Bytes, Seal);
		return Bytes;
	}

	/** Values as the class makes them for 0, or one of the sets of Fill. */
	UESaveCheckValues* MakeValues(const int32 Set)
	{
		UESaveCheckValues* Values = NewObject<UESaveCheckValues>();
		if (Set > 0)
		{
			Values->Fill(Set);
		}
		return Values;
	}

	bool IsSamePack(const FESaveCheckNewPack& Pack, const FName Item, const int32 Number)
	{
		return Pack.Item == Item && Pack.Number == Number && Pack.bLocked;
	}

	/** The names of the saved variables that did not come back. */
	TArray<FString> Compare(const UESaveCheckValues& Saved, const UESaveCheckValues& Loaded)
	{
		TArray<FString> Wrong;
		for (TFieldIterator<FProperty> It(UESaveCheckValues::StaticClass()); It; ++It)
		{
			// The texts, and Entry, Entries and EntriesByName, have their own comparison below.
			const FString Name = It->GetName();
			const bool bSkipped = It->IsA<FTextProperty>() || Name.StartsWith(TEXT("Entr"));
			for (int32 Index = 0; Index < It->ArrayDim && !bSkipped && It->HasAnyPropertyFlags(CPF_SaveGame); ++Index)
			{
				if (!It->Identical_InContainer(&Saved, &Loaded, Index))
				{
					Wrong.AddUnique(Name);
				}
			}
		}

		// Some versions of Unreal compare only what is a variable to them, and these keep their value elsewhere.
		if (Saved.Date != Loaded.Date)
		{
			Wrong.AddUnique(TEXT("Date"));
		}
		if (Saved.Span != Loaded.Span)
		{
			Wrong.AddUnique(TEXT("Span"));
		}
		if (Saved.Random.GetInitialSeed() != Loaded.Random.GetInitialSeed() || Saved.Random.GetCurrentSeed() != Loaded.Random.GetCurrentSeed())
		{
			Wrong.AddUnique(TEXT("Random"));
		}
		if (Saved.Maybe != Loaded.Maybe)
		{
			Wrong.AddUnique(TEXT("Maybe"));
		}
		// Texts have to read the same. Only the localized one needs its key; the editor may give one to others.
		if (!Saved.Plain.ToString().Equals(Loaded.Plain.ToString()))
		{
			Wrong.Add(TEXT("Plain"));
		}
		if (!Saved.Localized.ToString().Equals(Loaded.Localized.ToString())
			|| FTextInspector::GetKey(Saved.Localized).Get(FString()) != FTextInspector::GetKey(Loaded.Localized).Get(FString()))
		{
			Wrong.Add(TEXT("Localized"));
		}
		if (!Saved.Formatted.ToString().Equals(Loaded.Formatted.ToString()))
		{
			Wrong.Add(TEXT("Formatted"));
		}

		// Only one field of an entry is saved. In a list the others start with their defaults.
		if (Saved.Entry.Marked != Loaded.Entry.Marked)
		{
			Wrong.Add(TEXT("Entry"));
		}
		bool bSameEntries = Saved.Entries.Num() == Loaded.Entries.Num();
		for (int32 Index = 0; bSameEntries && Index < Saved.Entries.Num(); ++Index)
		{
			bSameEntries = Saved.Entries[Index].Marked == Loaded.Entries[Index].Marked;
		}
		if (!bSameEntries)
		{
			Wrong.Add(TEXT("Entries"));
		}
		bool bSameByName = Saved.EntriesByName.Num() == Loaded.EntriesByName.Num();
		for (const TPair<FName, FESaveCheckEntry>& Entry : Saved.EntriesByName)
		{
			const FESaveCheckEntry* Other = Loaded.EntriesByName.Find(Entry.Key);
			bSameByName &= Other && Other->Marked == Entry.Value.Marked;
		}
		if (!bSameByName)
		{
			Wrong.Add(TEXT("EntriesByName"));
		}
		return Wrong;
	}

	/** The names of the variables that are not saved, but changed during the load. */
	TArray<FString> CompareUnsaved(const UESaveCheckValues& Before, const UESaveCheckValues& Loaded)
	{
		TArray<FString> Wrong;
		if (Before.NotMarked != Loaded.NotMarked)
		{
			Wrong.Add(TEXT("NotMarked"));
		}
		if (Before.Entry.Unmarked != Loaded.Entry.Unmarked)
		{
			Wrong.Add(TEXT("Entry.Unmarked"));
		}
		if (Before.Entry.Inherited != Loaded.Entry.Inherited)
		{
			Wrong.Add(TEXT("Entry.Inherited"));
		}
		// The entries of a list are made anew.
		for (const FESaveCheckEntry& Entry : Loaded.Entries)
		{
			if (Entry.Unmarked != 1 || Entry.Inherited != 1)
			{
				Wrong.AddUnique(TEXT("Entries"));
			}
		}
		for (const TPair<FName, FESaveCheckEntry>& Entry : Loaded.EntriesByName)
		{
			if (Entry.Value.Unmarked != 1 || Entry.Value.Inherited != 1)
			{
				Wrong.AddUnique(TEXT("EntriesByName"));
			}
		}
		return Wrong;
	}

	/** The shortest of five runs, in milliseconds. The first ones also fill caches. */
	double MeasureTime(TFunctionRef<void()> Work)
	{
		double Best = MAX_dbl;
		for (int32 Round = 0; Round < 5; ++Round)
		{
			const double Start = FPlatformTime::Seconds();
			Work();
			Best = FMath::Min(Best, FPlatformTime::Seconds() - Start);
		}
		return Best * 1000.0;
	}
}

FESaveCheck::FESaveCheck(UWorld& InWorld)
	: World(InWorld)
{
	if (!FParse::Value(FCommandLine::Get(), TEXT("SaveCheckDir="), Folder))
	{
		Folder = FPaths::ProjectSavedDir() / TEXT("ExtendedSave") / TEXT("Check");
	}
	const FEngineVersion& Engine = FEngineVersion::Current();
	Build = FString::Printf(TEXT("%d.%d.%d %s"), static_cast<int32>(Engine.GetMajor()), static_cast<int32>(Engine.GetMinor()), static_cast<int32>(Engine.GetPatch()),
		FPlatformProperties::RequiresCookedData() ? TEXT("packaged") : TEXT("editor"));
}

bool FESaveCheck::Run()
{
	ESaveCheckPrivate::AddRedirects();

	CheckSample(*MakeSample());
	TArray<FString> Changed;
	Note(TEXT("Values that equal the default"), RoundTrip(0, 1, Changed));
	Note(TEXT("Lists that have other entries now"), RoundTrip(1, 2, Changed));
	Note(TEXT("Lists that have other entries now"), RoundTrip(2, 1, Changed));
	Note(TEXT("What is not marked is left alone"), Changed);
	CheckMigration();
	WriteSampleFile();
	CheckFiles();
	const FString Measured = Measure();

	Report.Reset();
	Report.Add(FString::Printf(TEXT("Extended Save check: Unreal %s, %s"), *Build, *FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M"))));
	Report.Add(FString::Printf(TEXT("%s, files in %s"), *FEngineVersion::Current().ToString(), *FPaths::ConvertRelativePathToFull(Folder)));
	Report.Add(FString());
	bool bPassed = true;
	for (const FRow& Row : Rows)
	{
		bPassed &= Row.Problems.IsEmpty();
		Report.Add(Row.Problems.IsEmpty() ? FString::Printf(TEXT("ok      %s"), *Row.Check) : FString::Printf(TEXT("FAILED  %s: %s"), *Row.Check, *FString::Join(Row.Problems, TEXT(", "))));
	}
	Report.Add(FString());
	Report.Add(Measured);
	Report.Add(FString());
	Report.Add(bPassed ? TEXT("RESULT: PASSED") : TEXT("RESULT: FAILED"));

	FString FileName = Build;
	FileName.ReplaceInline(TEXT(" "), TEXT("_"));
	FFileHelper::SaveStringToFile(FString::Join(Report, TEXT("\n")) + TEXT("\n"), *(Folder / FString::Printf(TEXT("Report_%s.txt"), *FileName)), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	return bPassed;
}

// Notes

void FESaveCheck::Note(const TCHAR* Check, const TArray<FString>& Problems)
{
	const FString Name = FileRow.IsEmpty() ? FString(Check) : FileRow;
	FRow* Row = Rows.FindByPredicate([&Name](const FRow& Candidate) { return Candidate.Check == Name; });
	if (!Row)
	{
		Row = &Rows.AddDefaulted_GetRef();
		Row->Check = Name;
	}
	for (const FString& Problem : Problems)
	{
		Row->Problems.AddUnique(FileRow.IsEmpty() ? Problem : FString::Printf(TEXT("%s (%s)"), Check, *Problem));
	}
}

void FESaveCheck::Expect(const TCHAR* Check, const bool bPassed, const TCHAR* Problem)
{
	Note(Check, bPassed ? TArray<FString>() : TArray<FString>({ FString(Problem) }));
}

// Checks

TArray<FString> FESaveCheck::RoundTrip(const int32 SavedSet, const int32 CurrentSet, TArray<FString>& OutChanged) const
{
	using namespace ESaveCheckPrivate;
	UESaveCheckValues* Saved = MakeValues(SavedSet);
	UESaveCheckValues* Loaded = MakeValues(CurrentSet);
	UESaveGameData* Data = NewObject<UESaveGameData>();
	FDirectory Directory;
	Write(*Saved, ValuesId, false, Directory, *Data);
	Read(*Loaded, ValuesId, false, Directory, *Data);

	OutChanged.Append(CompareUnsaved(*MakeValues(CurrentSet), *Loaded));
	TArray<FString> Wrong = Compare(*Saved, *Loaded);
	Wrong.Append(Directory.Reports);

	// The same state gives the same bytes, or the profile would be written again and again.
	const TArray<uint8> Before = Data->Records.FindChecked(ValuesId).Values;
	Write(*Loaded, ValuesId, false, Directory, *Data);
	if (Data->Records.FindChecked(ValuesId).Values != Before)
	{
		Wrong.Add(TEXT("other bytes when it is saved again"));
	}
	return Wrong;
}

UESaveGameData* FESaveCheck::MakeSample()
{
	using namespace ESaveCheckPrivate;
	UESaveGameData* Data = NewObject<UESaveGameData>();
	FDirectory Directory;
	Write(*MakeValues(1), ValuesId, false, Directory, *Data);

	UESaveCheckProgress* Progress = NewObject<UESaveCheckProgress>();
	Progress->Fill();
	Write(*Progress, ProgressId, true, Directory, *Data);

	UESaveCheckOld* Old = NewObject<UESaveCheckOld>();
	Old->Fill();
	Write(*Old, OldId, false, Directory, *Data);
	Expect(TEXT("A renamed class"), UseRetiredClassPaths(*Data), TEXT("writing the former class paths"));

	AESaveCheckActor* First = SpawnActor();
	AESaveCheckActor* Second = SpawnActor();
	AESaveCheckActor* Gone = SpawnActor();
	AESaveCheckActor* Unknown = SpawnActor();
	if (First && Second && Gone && Unknown)
	{
		Directory.Add(*First, FirstId);
		Directory.Add(*Second, SecondId);
		Directory.Add(*Gone, GoneId);

		First->FillValues(42);
		First->Friend = Second;
		First->Watched = Second;
		First->Party = { Second, nullptr, First, Gone };
		First->Seats.Add(TEXT("Left"), Second);
		First->Seats.Add(TEXT("Right"), First);
		First->Bond.Partner = Second;
		First->Bond.Reason = TEXT("Oath");
		First->Socket = Second->Pouch;
		First->OwnSocket = First->Pouch.Get();
		First->Known = { Second, Gone };
		First->Asset = UMaterial::GetDefaultMaterial(MD_Surface);
		First->Shape = AESaveCheckActor::StaticClass();
		First->Pouch->Count = 6;

		UESaveCheckScope* Rifle = NewObject<UESaveCheckScope>(First);
		Rifle->Item = TEXT("Rifle");
		Rifle->Charges = 0;
		Rifle->Zoom = 4.f;
		Rifle->Holder = Second;
		Rifle->NotMarked = 5;
		Rifle->Attachment = NewObject<UESaveCheckItem>(Rifle);
		Rifle->Attachment->Item = TEXT("Strap");
		// Back to the item it hangs on.
		Rifle->Attachment->Attachment = Rifle;
		UESaveCheckItem* Rope = NewObject<UESaveCheckItem>(First);
		Rope->Item = TEXT("Rope");
		UESaveCheckItem* Hook = NewObject<UESaveCheckItem>(Rope);
		Hook->Item = TEXT("Hook");
		Hook->Parts.Reset();
		Rope->Parts.Reset();
		Rope->Parts.Add(TEXT("End"), Hook);
		First->Weapon = Rifle;
		First->Speaker = Rifle;
		First->Bag = { Rope, nullptr, Rifle, Rifle->Attachment };
		First->BuiltIn->Charges = 9;
		First->Glow = UMaterialInstanceDynamic::Create(UMaterial::GetDefaultMaterial(MD_Surface), First);

		Second->FillValues(7);
		Second->Friend = First;
		Second->Bond.Partner = Unknown;
		// Made for the first actor and given to the second one, and one that both have.
		UESaveCheckItem* Gift = NewObject<UESaveCheckItem>(First);
		Gift->Item = TEXT("Gift");
		Second->Bag = { Gift, Rope };

		// In this order the second one is written while the first one's objects are not known yet.
		Write(*Second, SecondId, false, Directory, *Data);
		Write(*First, FirstId, false, Directory, *Data);
		Expect(TEXT("Objects inside an actor"), Rope->BeforeSaveCalls == 2 && Hook->BeforeSaveCalls == 2 && Gift->BeforeSaveCalls == 1, TEXT("On Before Save of the objects"));
	}
	Expect(TEXT("What is not saved is reported"), Directory.Reports.Num() == 2 && Directory.Reports[0].StartsWith(TEXT("ESaveCheckActor.Bond points to"))
		&& Directory.Reports[1].StartsWith(TEXT("ESaveCheckActor.Glow points to")), *FString::Join(Directory.Reports, TEXT(" ")));

	for (AESaveCheckActor* Actor : { First, Second, Gone, Unknown })
	{
		if (Actor)
		{
			Actor->Destroy();
		}
	}
	return Data;
}

void FESaveCheck::CheckSample(const UESaveGameData& Sample)
{
	CheckValues(Sample);
	CheckSaveObject(Sample);
	CheckOldVersion(Sample);
	CheckActors(Sample);
}

void FESaveCheck::CheckValues(const UESaveGameData& Sample)
{
	using namespace ESaveCheckPrivate;
	FDirectory Directory;
	UESaveCheckValues* Loaded = MakeValues(0);
	Read(*Loaded, ValuesId, false, Directory, Sample);
	Note(TEXT("Every kind of value"), Compare(*MakeValues(1), *Loaded));
	Note(TEXT("Every kind of value"), Directory.Reports);
	Note(TEXT("What is not marked is left alone"), CompareUnsaved(*MakeValues(0), *Loaded));

	// Tools and migrations read them without the object.
	const TCHAR* const AsText = TEXT("Values as text");
	const auto IsText = [&Sample](const FName Variable, const TCHAR* Expected)
	{
		FString Text;
		return Sample.GetSavedVariable(ValuesId, Variable, Text) && Text.Equals(Expected);
	};
	Expect(AsText, IsText(TEXT("bFlag"), TEXT("False")) && IsText(TEXT("Kind"), TEXT("None")) && IsText(TEXT("Big"), TEXT("9007199254740994")) && IsText(TEXT("Number"), TEXT("0")), TEXT("plain ones"));
	Expect(AsText, IsText(TEXT("Exact"), TEXT("0.33333333333333331")) && IsText(TEXT("Single"), TEXT("0.100000001")), TEXT("numbers with a fraction"));
	Expect(AsText, IsText(TEXT("Numbers"), TEXT("(0,1)")) && IsText(TEXT("Entry"), TEXT("(Marked=5)")) && IsText(TEXT("Pouch"), TEXT("(Ammo=((\"Bolt\", 1)))")), TEXT("lists and structs"));
	Expect(AsText, IsText(TEXT("Maybe"), TEXT("<4 bytes>")) || Sample.Records.Contains(ValuesId), TEXT("an unknown one"));
}

void FESaveCheck::CheckSaveObject(const UESaveGameData& Sample)
{
	using namespace ESaveCheckPrivate;
	const TCHAR* const Check = TEXT("A save object is saved whole");
	UESaveCheckProgress* Saved = NewObject<UESaveCheckProgress>();
	Saved->Fill();
	UESaveCheckProgress* Loaded = NewObject<UESaveCheckProgress>();
	FDirectory Directory;
	Read(*Loaded, ProgressId, true, Directory, Sample);

	Note(Check, Directory.Reports);
	for (TFieldIterator<FProperty> It(UESaveCheckProgress::StaticClass()); It; ++It)
	{
		if (!It->HasAnyPropertyFlags(CPF_Transient) && !It->IsA<FObjectPropertyBase>() && !It->Identical_InContainer(Saved, Loaded))
		{
			Note(Check, { It->GetName() });
		}
	}
	const UESaveCheckItem* Keepsake = Loaded->Keepsake;
	Expect(Check, Keepsake && Keepsake != Saved->Keepsake.Get() && Keepsake->GetOuter() == Loaded, TEXT("Keepsake"));
	Expect(Check, Keepsake && Keepsake->Item == Saved->Keepsake->Item && Keepsake->Charges == 0 && Keepsake->NotMarked == Saved->Keepsake->NotMarked, TEXT("the values of Keepsake"));
	Expect(Check, Loaded->Cached == 1, TEXT("Cached is Transient and was saved"));
}

void FESaveCheck::CheckOldVersion(const UESaveGameData& Sample)
{
	using namespace ESaveCheckPrivate;
	UESaveCheckNew* Loaded = NewObject<UESaveCheckNew>();
	FDirectory Directory;
	Read(*Loaded, OldId, false, Directory, Sample);

	Expect(TEXT("A renamed variable"), Loaded->Vigour == 42, TEXT("Vigour"));

	const TCHAR* const Renamed = TEXT("A renamed struct with a renamed field");
	Expect(Renamed, IsSamePack(Loaded->Pack, TEXT("Nails"), 4), TEXT("on its own"));
	Expect(Renamed, Loaded->Packs.Num() == 2 && IsSamePack(Loaded->Packs[0], TEXT("Nails"), 5) && IsSamePack(Loaded->Packs[1], TEXT("Wood"), 6), TEXT("in an array"));
	const FESaveCheckNewPack* Shed = Loaded->PacksByName.Find(TEXT("Shed"));
	Expect(Renamed, Loaded->PacksByName.Num() == 1 && Shed && IsSamePack(*Shed, TEXT("Wood"), 8), TEXT("in a map"));
	Expect(Renamed, IsSamePack(Loaded->Crate.Inside, TEXT("Glass"), 9), TEXT("in another struct"));
	const TArray<FESaveCheckNewPack>& PackRow = Loaded->Crate.Row;
	Expect(Renamed, PackRow.Num() == 2 && IsSamePack(PackRow[0], TEXT("Rope"), 10) && IsSamePack(PackRow[1], TEXT("Glass"), 11), TEXT("in an array in another struct"));
	const FESaveCheckNewPack* Top = Loaded->Crate.ByName.Find(TEXT("Top"));
	Expect(Renamed, Loaded->Crate.ByName.Num() == 1 && Top && IsSamePack(*Top, TEXT("Straw"), 12), TEXT("in a map in another struct"));

	const TCHAR* const RenamedClass = TEXT("A renamed class");
	const UESaveCheckScope* Scope = Cast<UESaveCheckScope>(Loaded->Scope);
	Expect(RenamedClass, Loaded->SoftClass.ToSoftObjectPath() == FSoftObjectPath(UESaveCheckScope::StaticClass()), TEXT("in a soft class variable"));
	Expect(RenamedClass, Loaded->AnyClass == UESaveCheckScope::StaticClass(), TEXT("in a class variable"));
	Expect(RenamedClass, Scope && Scope->Zoom == 4.f && Scope->Item == TEXT("Scope"), TEXT("of an object inside"));

	const TCHAR* const Changed = TEXT("A variable of another type now");
	Expect(Changed, Loaded->IntToFloat == 7.f, TEXT("int32 to float"));
	Expect(Changed, Loaded->FloatToDouble == 0.5, TEXT("float to double"));
	Expect(Changed, Loaded->IntToBig == -3, TEXT("int32 to int64"));
	Expect(Changed, Loaded->IntToByte == 255, TEXT("a number that is too large now"));
	Expect(Changed, Loaded->NameToString == TEXT("Door_3"), TEXT("Name to String"));
	Expect(Changed, Loaded->StringToInt == 12, TEXT("String to int32"));
	Expect(Changed, Loaded->NameToKind == EESaveCheckKind::Potion, TEXT("Name to enum"));
	Expect(Changed, Loaded->bBoolToInt == 1, TEXT("bool to int32"));
	Expect(Changed, Loaded->IntsToFloats.Num() == 2 && Loaded->IntsToFloats[1] == 2.f, TEXT("the numbers in an array"));
	Expect(Changed, Loaded->NamesToSet.Num() == 2 && Loaded->NamesToSet.Contains(TEXT("Tower")), TEXT("an array to a set"));
	Expect(Changed, Loaded->ListToInt == 5, TEXT("an array to a number, which cannot be"));
	Expect(Changed, Loaded->OtherType == nullptr, TEXT("an object that no longer fits"));

	const TCHAR* const Gone = TEXT("Variables that are gone or new");
	Expect(Gone, Loaded->Added == 7, TEXT("a new one"));
	Expect(Gone, !Loaded->Trap, TEXT("an object of a class that is abstract now"));
	Expect(Gone, Loaded->MarkedTransient == 3 && Loaded->Last == 99, TEXT("those behind them"));
	Expect(Gone, Loaded->KeptItem && Loaded->KeptItem->Item == TEXT("Rope") && Loaded->KeptItem->Charges == 1, TEXT("an object that was also in one that is gone"));

	const TCHAR* const Reported = TEXT("What no longer fits is reported");
	const auto IsReported = [&Directory](const TCHAR* Subject) { return Directory.Reports.ContainsByPredicate([Subject](const FString& Line) { return Line.Contains(Subject); }); };
	Expect(Reported, Directory.Reports.Num() == 3 && IsReported(TEXT("ESaveCheckNew.ListToInt was saved as list(i32)")) && IsReported(TEXT("ESaveCheckNew.OtherType pointed to a ESaveCheckItem")) && IsReported(TEXT("Trap is the class")),
		*FString::Join(Directory.Reports, TEXT(" ")));
}

void FESaveCheck::CheckMigration()
{
	using namespace ESaveCheckPrivate;
	const TCHAR* const Check = TEXT("A migration");
	FDirectory Directory;
	UESaveGameData* Data = NewObject<UESaveGameData>();
	UESaveCheckOld* Old = NewObject<UESaveCheckOld>();
	Old->Fill();
	Write(*Old, OldId, false, Directory, *Data);

	Expect(Check, Data->RenameSavedProperty(TEXT("Last"), TEXT("Added")) == 1, TEXT("renames a variable"));
	Expect(Check, Data->RenameSavedProperty(TEXT("NotThere"), TEXT("Added")) == 0, TEXT("does not find one to rename"));
	Expect(Check, Data->RemoveSavedVariable(OldId, TEXT("IntToBig")) && !Data->RemoveSavedVariable(OldId, TEXT("IntToBig")), TEXT("removes a variable"));

	FESaveCheckReadVariables Read;
	Expect(Check, Data->ReadSavedVariables(OldId, Read) && Read.IntToFloat == 7 && Read.Pack.Item == TEXT("Nails") && Read.Pack.Amount == 4, TEXT("reads variables into a struct"));
	Expect(Check, !Data->ReadSavedVariables(TEXT("NotThere"), Read), TEXT("does not find a record"));
	FESaveCheckWrittenVariables Written;
	Written.Added = Read.IntToFloat * 3;
	Written.Pack.Item = Read.Pack.Item;
	Written.Pack.Number = 40;
	Written.Pack.bLocked = true;
	Expect(Check, Data->WriteSavedVariables(OldId, Written), TEXT("writes variables from a struct"));

	Expect(Check, Data->SetSavedVariable(OldId, TEXT("StringToInt"), TEXT("34")) && Data->SetSavedVariable(OldId, TEXT("NameToKind"), TEXT("Sword"))
		&& Data->SetSavedVariable(OldId, TEXT("IntsToFloats"), TEXT("(1.5,2.5)")) && !Data->SetSavedVariable(TEXT("NotThere"), TEXT("A"), TEXT("B")), TEXT("sets variables from text"));

	UESaveCheckNew* Loaded = NewObject<UESaveCheckNew>();
	ESaveCheckPrivate::Read(*Loaded, OldId, false, Directory, *Data);
	Expect(Check, Loaded->Added == 21 && IsSamePack(Loaded->Pack, TEXT("Nails"), 40), TEXT("what it wrote from a struct"));
	Expect(Check, Loaded->IntToBig == 0, TEXT("what it removed"));
	Expect(Check, Loaded->StringToInt == 34 && Loaded->NameToKind == EESaveCheckKind::Sword, TEXT("what it set from text"));
	Expect(Check, Loaded->IntsToFloats.Num() == 2 && Loaded->IntsToFloats[0] == 1.5f && Loaded->IntsToFloats[1] == 2.5f, TEXT("a list it set from text"));
	Expect(Check, Loaded->Vigour == 42 && Loaded->Packs.Num() == 2 && Loaded->Crate.Row.Num() == 2 && Loaded->Scope, TEXT("what it did not touch"));
}

void FESaveCheck::CheckActors(const UESaveGameData& Sample)
{
	using namespace ESaveCheckPrivate;
	const TCHAR* const Pointing = TEXT("Actors that point to each other");
	const TCHAR* const Inside = TEXT("Objects inside an actor");
	const FESaveRecord* FirstRecord = Sample.Records.Find(FirstId);
	const FESaveRecord* SecondRecord = Sample.Records.Find(SecondId);
	// New actors, as after a restart. The third one of the save is gone.
	AESaveCheckActor* Second = SpawnActor();
	AESaveCheckActor* First = SpawnActor();
	Expect(Pointing, First && Second && FirstRecord && SecondRecord, TEXT("no actors"));
	if (!First || !Second || !FirstRecord || !SecondRecord)
	{
		return;
	}
	FDirectory Directory;
	Directory.Add(*First, FirstId);
	Directory.Add(*Second, SecondId);
	Second->Watched = First;
	Second->Seats.Add(TEXT("Old"), First);
	const UESaveCheckItem* BuiltIn = First->BuiltIn;
	UObject* Glow = UMaterialInstanceDynamic::Create(UMaterial::GetDefaultMaterial(MD_Surface), First);
	First->Glow = Glow;

	FESaveReader Reader(Directory, Sample);
	Reader.Add(*Second, *SecondRecord, false);
	Reader.Add(*First, *FirstRecord, false);
	Reader.ReadValues();
	Note(Pointing, Directory.Reports);

	Expect(Pointing, First->Health == 42 && First->Title == TEXT("Actor 42") && First->Stats.Num() == 3 && First->Held.Amount == 2 && First->Pouch->Count == 6, TEXT("the actor's own values"));
	Expect(Pointing, First->Friend == Second && Second->Friend == First, TEXT("a variable"));
	Expect(Pointing, First->Watched == Second, TEXT("a weak variable"));
	Expect(Pointing, First->Party.Num() == 4 && First->Party[0] == Second && First->Party[2] == First, TEXT("an array"));
	Expect(Pointing, First->Party.Num() == 4 && First->Party[1] == nullptr && First->Party[3] == nullptr, TEXT("nothing, or an actor that is gone"));
	Expect(Pointing, First->Known.Num() == 1 && First->Known.Contains(Second), TEXT("a set, without the actor that is gone"));
	const TObjectPtr<AActor>* Left = First->Seats.Find(TEXT("Left"));
	const TObjectPtr<AActor>* Right = First->Seats.Find(TEXT("Right"));
	Expect(Pointing, First->Seats.Num() == 2 && Left && *Left == Second && Right && *Right == First, TEXT("a map"));
	Expect(Pointing, First->Bond.Partner == Second && First->Bond.Reason == TEXT("Oath"), TEXT("a struct"));
	Expect(Pointing, First->Socket.Get() == Second->Pouch.Get() && First->OwnSocket.Get() == First->Pouch.Get(), TEXT("a component"));
	Expect(Pointing, First->Asset && First->Asset->IsA<UMaterialInterface>(), TEXT("an asset"));
	Expect(Pointing, First->Shape == AESaveCheckActor::StaticClass(), TEXT("a class"));
	Expect(Pointing, !Second->Watched.IsValid() && Second->Seats.IsEmpty() && !Second->Bond.Partner, TEXT("a variable that was empty when it was saved"));

	const UESaveCheckScope* Rifle = Cast<UESaveCheckScope>(First->Weapon);
	const UESaveCheckItem* Strap = Rifle ? Rifle->Attachment.Get() : nullptr;
	Expect(Inside, Rifle && Rifle->GetOuter() == First && Rifle->Item == TEXT("Rifle") && Rifle->Charges == 0 && Rifle->Zoom == 4.f, TEXT("one object"));
	Expect(Inside, Rifle && Rifle->Holder == Second, TEXT("an actor it points to"));
	Expect(Inside, Rifle && Rifle->NotMarked == 1, TEXT("what is not marked in it"));
	Expect(Inside, Strap && Strap->GetOuter() == Rifle && Strap->Item == TEXT("Strap") && Strap->Attachment.Get() == Rifle, TEXT("an object in an object"));
	Expect(Inside, First->Speaker.GetObject() == Rifle && Rifle, TEXT("an interface variable"));
	Expect(Inside, First->Bag.Num() == 4 && First->Bag[0] && First->Bag[0]->Item == TEXT("Rope") && !First->Bag[1], TEXT("an array of objects"));
	const UESaveCheckItem* Rope = First->Bag.IsEmpty() ? nullptr : First->Bag[0].Get();
	const TObjectPtr<UESaveCheckItem>* End = Rope ? Rope->Parts.Find(TEXT("End")) : nullptr;
	const UESaveCheckItem* Hook = End ? End->Get() : nullptr;
	Expect(Inside, Rope && Rope->Parts.Num() == 1 && Hook && Hook->Item == TEXT("Hook") && Hook->GetOuter() == Rope, TEXT("a map of objects in an object"));
	Expect(Inside, Hook && Hook->Parts.IsEmpty(), TEXT("a map that was empty, in an object in a map"));
	Expect(Inside, First->Bag.Num() == 4 && Rifle && First->Bag[2].Get() == Rifle && First->Bag[3].Get() == Strap, TEXT("the same object in two variables"));
	Expect(Inside, BuiltIn && First->BuiltIn.Get() == BuiltIn && BuiltIn->Charges == 9, TEXT("one the constructor makes"));
	Expect(Inside, First->Glow.Get() == Glow, TEXT("one the game makes itself"));
	Expect(Inside, Second->Bag.Num() == 2 && Second->Bag[0] && Second->Bag[0]->Item == TEXT("Gift") && Second->Bag[0]->GetOuter() == First, TEXT("one made for another actor"));
	Expect(Inside, Second->Bag.Num() == 2 && Rope && Second->Bag[1].Get() == Rope, TEXT("one that two actors have"));

	if (Second->Bag.Num() == 2 && Second->Bag[0])
	{
		UESaveCheckItem* Gift = Second->Bag[0].Get();
		Gift->Item = TEXT("Changed");
		FESaveReader Again(Directory, Sample);
		Again.Add(*Second, *SecondRecord, false);
		Again.Add(*First, *FirstRecord, false);
		Again.ReadValues();
		Expect(Inside, Second->Bag.Num() == 2 && Second->Bag[0].Get() == Gift && Gift->Item == TEXT("Gift"), TEXT("an in-place load of an item only saved by another actor"));
	}

	First->Destroy();
	Second->Destroy();
}

AESaveCheckActor* FESaveCheck::SpawnActor() const
{
	return World.SpawnActor<AESaveCheckActor>();
}

// Files of other runs

void FESaveCheck::WriteSampleFile()
{
	const FEngineVersion& Engine = FEngineVersion::Current();
	UESaveGameData* Sample = MakeSample();
	Sample->Info.DisplayName = Build;
	// Says which Unreal it is from, for the check whether this one is newer.
	Sample->Info.SchemaVersion = Engine.GetMajor() * 100 + Engine.GetMinor();

	const TArray<uint8> Bytes = ESaveCheckPrivate::MakeFile(*Sample);
	FString FileName = Build;
	FileName.ReplaceInline(TEXT(" "), TEXT("_"));
	Expect(TEXT("The file"), FFileHelper::SaveArrayToFile(Bytes, *(Folder / FileName + TEXT(".save"))), TEXT("could not be written"));
}

void FESaveCheck::CheckFiles()
{
	const FEngineVersion& Engine = FEngineVersion::Current();
	TArray<FString> FileNames;
	IFileManager::Get().FindFiles(FileNames, *(Folder / TEXT("*.save")), true, false);
	FileNames.Sort();
	for (const FString& FileName : FileNames)
	{
		TArray<uint8> Bytes;
		FFileHelper::LoadFileToArray(Bytes, *(Folder / FileName));
		FESaveSeal Seal;
		if (ESaveFile::Check(Bytes, Seal) && !ESaveFile::CanRead(Seal.Format))
		{
			continue;
		}
		const UESaveGameData* Sample = ESaveFile::Unpack(Bytes);
		// A save moves to a newer Unreal with its game, never back.
		if (Sample && Sample->Info.SchemaVersion > Engine.GetMajor() * 100 + Engine.GetMinor())
		{
			continue;
		}
		FileRow = FString::Printf(TEXT("The file of Unreal %s"), Sample ? *Sample->Info.DisplayName : *FileName);
		Expect(TEXT("The file"), Sample != nullptr, TEXT("cannot be read. If it is from before version 0.4.1 of the plugin, delete it"));
		if (Sample)
		{
			CheckSample(*Sample);
		}
	}
	FileRow.Reset();
}

FString FESaveCheck::Measure()
{
	using namespace ESaveCheckPrivate;
	TArray<AESaveCheckActor*> Actors;
	FDirectory Directory;
	for (int32 Index = 0; Index < NumActors; ++Index)
	{
		if (AESaveCheckActor* Actor = SpawnActor())
		{
			Actor->FillValues(Index);
			Actors.Add(Actor);
		}
	}

	TArray<uint8> Bytes;
	int32 Size = 0;
	const double SaveTime = MeasureTime([&Actors, &Directory, &Bytes, &Size]()
	{
		UESaveGameData* Data = NewObject<UESaveGameData>();
		FESaveWriter Writer(Directory, Data->Names);
		const int32 CurrentBuild = Data->FindOrAddCurrentBuild();
		Size = 0;
		for (int32 Index = 0; Index < Actors.Num(); ++Index)
		{
			const FName Id(*FString::Printf(TEXT("ESaveCheckActor_%d"), Index));
			FESaveRecord Record;
			Record.Id = Id;
			Record.Build = CurrentBuild;
			Writer.Write(*Actors[Index], {}, false, Record);
			Size += Record.Values.Num();
			Data->Records.Add(Id, MoveTemp(Record));
		}
		Bytes = MakeFile(*Data);
	});
	bool bRead = true;
	const double LoadTime = MeasureTime([&Actors, &Directory, &Bytes, &bRead]()
	{
		const UESaveGameData* Data = ESaveFile::Unpack(Bytes);
		if (!Data)
		{
			bRead = false;
			return;
		}
		FESaveReader Reader(Directory, *Data);
		for (int32 Index = 0; Index < Actors.Num(); ++Index)
		{
			Reader.Add(*Actors[Index], Data->Records.FindChecked(FName(*FString::Printf(TEXT("ESaveCheckActor_%d"), Index))), false);
		}
		Reader.ReadValues();
	});
	Expect(TEXT("The file"), bRead, TEXT("with many actors cannot be read"));

	int32 NumMarked = 0;
	for (TFieldIterator<FProperty> It(AESaveCheckActor::StaticClass()); It; ++It)
	{
		NumMarked += It->HasAnyPropertyFlags(CPF_SaveGame) ? 1 : 0;
	}
	const FString Measured = FString::Printf(TEXT("%d actors with %d marked variables each: %d KB of values in a file of %d KB, saved in %.1f ms, loaded in %.1f ms"),
		Actors.Num(), NumMarked, Size / 1024, Bytes.Num() / 1024, SaveTime, LoadTime);
	for (AESaveCheckActor* Actor : Actors)
	{
		Actor->Destroy();
	}
	return Measured;
}

// Ways to run it

#if !UE_BUILD_SHIPPING
namespace ESaveCheckPrivate
{
	FAutoConsoleCommandWithWorldAndArgs CheckCommand(
		TEXT("Extended.Save.Check"),
		TEXT("Saves and loads examples of every kind of variable, compares them, and writes a report to Saved/ExtendedSave/Check, or to -SaveCheckDir=."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (!World)
			{
				UE_LOG(LogExtendedSave, Display, TEXT("Extended.Save.Check needs a running level."));
				return;
			}
			FESaveCheck Check(*World);
			Check.Run();
			for (const FString& Line : Check.GetReport())
			{
				UE_LOG(LogExtendedSave, Display, TEXT("%s"), *Line);
			}
		}));
}
#endif // !UE_BUILD_SHIPPING

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveValuesTest, "UnrealExtendedSave.Values",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveValuesTest::RunTest(const FString& Parameters)
{
	const EFTest::FScopedGameInstance Game;
	UWorld* World = Game.GetWorld();
	if (!TestNotNull(TEXT("the test world exists"), World))
	{
		return false;
	}
	FESaveCheck Check(*World);
	TestTrue(TEXT("every kind of variable comes back"), Check.Run());
	for (const FString& Line : Check.GetReport())
	{
		AddInfo(Line);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
