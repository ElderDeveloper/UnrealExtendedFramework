// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveProof.h"

#include "ESaveGameData.h"
#include "ESaveProofTypes.h"
#include "ESaveSerialization.h"
#include "Engine/World.h"
#include "ExtendedSaveModule.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProperties.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Compression.h"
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

namespace ESaveProofPrivate
{
	/** Of the files the proof writes. Raised when the examples in them change. */
	constexpr int32 SampleFormat = 1;
	constexpr int32 NumActors = 500;

	const FName FirstId = TEXT("First");
	const FName SecondId = TEXT("Second");
	const FName GoneId = TEXT("Gone");

	const TCHAR* GetFilterName(const int32 Filter)
	{
		switch (static_cast<EESaveProofFilter>(Filter))
		{
		case EESaveProofFilter::Own: return TEXT("own");
		case EESaveProofFilter::Unreal: return TEXT("unreal");
		case EESaveProofFilter::Switched: return TEXT("switched");
		default: return TEXT("marked");
		}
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
		Redirects.Emplace(ECoreRedirectFlags::Type_Property, Module + TEXT("ESaveProofNew.Health"), Module + TEXT("ESaveProofNew.Vigour"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Struct, Module + TEXT("ESaveProofOldPack"), Module + TEXT("ESaveProofNewPack"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Struct, Module + TEXT("ESaveProofOldCrate"), Module + TEXT("ESaveProofNewCrate"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Property, Module + TEXT("ESaveProofNewPack.Amount"), Module + TEXT("ESaveProofNewPack.Number"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Class, Module + TEXT("ESaveProofOldScope"), Module + TEXT("ESaveProofScope"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Class, Module + TEXT("ESaveProofOldTrap"), Module + TEXT("ESaveProofTrap"));
		FCoreRedirects::AddRedirectList(Redirects, TEXT("UnrealExtendedSave proof"));
	}

	/** Values as the class makes them for 0, or one of the sets of Fill. */
	UESaveProofValues* MakeValues(const int32 Set)
	{
		UESaveProofValues* Values = NewObject<UESaveProofValues>();
		if (Set > 0)
		{
			Values->Fill(Set);
		}
		return Values;
	}

	bool IsSamePack(const FESaveProofNewPack& Pack, const FName Item, const int32 Number)
	{
		return Pack.Item == Item && Pack.Number == Number && Pack.bLocked;
	}

	/** The names of the saved variables that did not come back. */
	TArray<FString> Compare(const UESaveProofValues& Saved, const UESaveProofValues& Loaded)
	{
		TArray<FString> Wrong;
		for (TFieldIterator<FProperty> It(UESaveProofValues::StaticClass()); It; ++It)
		{
			const FString Name = It->GetName();
			// The texts, and Entry, Entries and EntriesByName, have their own comparison below. Observe looks at Pouches.
			const bool bSkipped = CastField<FTextProperty>(*It) || Name.StartsWith(TEXT("Entr")) || Name == TEXT("Pouches");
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
		for (const TPair<FName, FESaveProofEntry>& Entry : Saved.EntriesByName)
		{
			const FESaveProofEntry* Other = Loaded.EntriesByName.Find(Entry.Key);
			bSameByName &= Other && Other->Marked == Entry.Value.Marked;
		}
		if (!bSameByName)
		{
			Wrong.Add(TEXT("EntriesByName"));
		}
		return Wrong;
	}

	/** The names of the variables that are not saved, but changed during the load. */
	TArray<FString> CompareUnsaved(const UESaveProofValues& Before, const UESaveProofValues& Loaded)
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
		// The entries of a list are made anew, or still have what they had before.
		for (int32 Index = 0; Index < Loaded.Entries.Num(); ++Index)
		{
			const FESaveProofEntry& Entry = Loaded.Entries[Index];
			const FESaveProofEntry Old = Before.Entries.IsValidIndex(Index) ? Before.Entries[Index] : FESaveProofEntry();
			if (Entry.Unmarked != 1 && Entry.Unmarked != Old.Unmarked)
			{
				Wrong.AddUnique(TEXT("Entries.Unmarked"));
			}
			if (Entry.Inherited != 1 && Entry.Inherited != Old.Inherited)
			{
				Wrong.AddUnique(TEXT("Entries.Inherited"));
			}
		}
		for (const TPair<FName, FESaveProofEntry>& Entry : Loaded.EntriesByName)
		{
			if (Entry.Value.Unmarked != 1)
			{
				Wrong.AddUnique(TEXT("EntriesByName.Unmarked"));
			}
			if (Entry.Value.Inherited != 1)
			{
				Wrong.AddUnique(TEXT("EntriesByName.Inherited"));
			}
		}
		return Wrong;
	}

	int32 GetCompressedSize(const TArray<uint8>& Bytes)
	{
		const FName Oodle = TEXT("Oodle");
		const FName Format = FCompression::IsFormatValid(Oodle) ? Oodle : FName(NAME_Zlib);
		int32 Size = FCompression::CompressMemoryBound(Format, Bytes.Num());
		TArray<uint8> Compressed;
		Compressed.SetNumUninitialized(Size);
		return FCompression::CompressMemory(Format, Compressed.GetData(), Size, Bytes.GetData(), Bytes.Num()) ? Size : 0;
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

void FESaveProofSample::Serialize(FArchive& Ar)
{
	Ar << Values;
	Ar << Progress;
	Ar << Old;
	Ar << FirstActor;
	Ar << SecondActor;
}

FESaveProof::FESaveProof(UWorld& InWorld)
	: World(InWorld)
{
	if (!FParse::Value(FCommandLine::Get(), TEXT("ProofDir="), Folder))
	{
		Folder = FPaths::ProjectSavedDir() / TEXT("ExtendedSave") / TEXT("Proof");
	}
	const FEngineVersion& Engine = FEngineVersion::Current();
	Build = FString::Printf(TEXT("%d.%d.%d %s"), static_cast<int32>(Engine.GetMajor()), static_cast<int32>(Engine.GetMinor()), static_cast<int32>(Engine.GetPatch()),
		FPlatformProperties::RequiresCookedData() ? TEXT("packaged") : TEXT("editor"));
}

bool FESaveProof::Run()
{
	ESaveProofPrivate::AddRedirects();

	for (int32 Filter = 0; Filter < NumFilters; ++Filter)
	{
		Rules.Filter = static_cast<EESaveProofFilter>(Filter);
		RunChecks();
	}

	// The file does not depend on the way it was written, only on a way that works.
	const TOptional<EESaveProofFilter> Writer = FindBest();
	if (Writer.IsSet())
	{
		Rules.Filter = Writer.GetValue();
		WriteSampleFile();
	}
	// Not with Unreal's flag alone. It skips fields of structs that Unreal writes without names, and reading a
	// file that has them would stop the program.
	for (const EESaveProofFilter Filter : { EESaveProofFilter::Own, EESaveProofFilter::Switched, EESaveProofFilter::Marked })
	{
		Rules.Filter = Filter;
		CheckFiles();
	}
	const TOptional<EESaveProofFilter> Best = FindBest();

	Report.Reset();
	Report.Add(FString::Printf(TEXT("Extended Save proof: Unreal %s, %s"), *Build, *FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M"))));
	Report.Add(FString::Printf(TEXT("%s, files in %s"), *FEngineVersion::Current().ToString(), *FPaths::ConvertRelativePathToFull(Folder)));
	Report.Add(FString());
	Report.Add(FString::Printf(TEXT("%-46s%-10s%-10s%-10s%s"), TEXT("Ways to take variables:"), TEXT("own"), TEXT("unreal"), TEXT("switched"), TEXT("marked")));
	for (const FRow& Row : Rows)
	{
		FString Line = FString::Printf(TEXT("%-46s"), *Row.Check);
		for (int32 Filter = 0; Filter < NumFilters; ++Filter)
		{
			Line += FString::Printf(TEXT("%-10s"), !Row.bChecked[Filter] ? TEXT("-") : Row.Problems[Filter].IsEmpty() ? TEXT("ok") : TEXT("FAILED"));
		}
		Report.Add(Line.TrimEnd());
	}

	Report.Add(FString());
	Report.Add(TEXT("What failed:"));
	for (int32 Filter = 0; Filter < NumFilters; ++Filter)
	{
		for (const FRow& Row : Rows)
		{
			if (!Row.Problems[Filter].IsEmpty())
			{
				Report.Add(FString::Printf(TEXT("  %s, %s: %s"), ESaveProofPrivate::GetFilterName(Filter), *Row.Check, *FString::Join(Row.Problems[Filter], TEXT(", "))));
			}
		}
	}

	Rules.Filter = Best.Get(EESaveProofFilter::Switched);
	Observe();
	Measure();

	TArray<FString> Working;
	for (int32 Filter = 0; Filter < NumFilters; ++Filter)
	{
		if (Passes(Filter))
		{
			Working.Add(ESaveProofPrivate::GetFilterName(Filter));
		}
	}
	Report.Add(FString());
	Report.Add(Working.IsEmpty()
		? FString(TEXT("RESULT: FAILED, no way to take variables passes every check."))
		: FString::Printf(TEXT("RESULT: PASSED with %s."), *FString::Join(Working, TEXT(", "))));

	FString FileName = Build;
	FileName.ReplaceInline(TEXT(" "), TEXT("_"));
	FFileHelper::SaveStringToFile(FString::Join(Report, TEXT("\n")) + TEXT("\n"), *(Folder / FString::Printf(TEXT("Report_%s.txt"), *FileName)), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	return Best.IsSet();
}

// Notes

void FESaveProof::Note(const TCHAR* Check, const TArray<FString>& Problems)
{
	const FString Name = FileRow.IsEmpty() ? FString(Check) : FileRow;
	FRow* Row = Rows.FindByPredicate([&Name](const FRow& Candidate) { return Candidate.Check == Name; });
	if (!Row)
	{
		Row = &Rows.AddDefaulted_GetRef();
		Row->Check = Name;
	}
	Row->bChecked[static_cast<int32>(Rules.Filter)] = true;
	for (const FString& Problem : Problems)
	{
		Row->Problems[static_cast<int32>(Rules.Filter)].AddUnique(FileRow.IsEmpty() ? Problem : FString::Printf(TEXT("%s (%s)"), Check, *Problem));
	}
}

void FESaveProof::Expect(const TCHAR* Check, const bool bPassed, const TCHAR* Problem)
{
	Note(Check, bPassed ? TArray<FString>() : TArray<FString>({ FString(Problem) }));
}

bool FESaveProof::Passes(const int32 Filter) const
{
	return !Rows.ContainsByPredicate([Filter](const FRow& Row) { return !Row.Problems[Filter].IsEmpty(); });
}

TOptional<EESaveProofFilter> FESaveProof::FindBest() const
{
	// The simplest one first. Unreal's flag alone is only there to compare with.
	for (const EESaveProofFilter Filter : { EESaveProofFilter::Own, EESaveProofFilter::Switched, EESaveProofFilter::Marked })
	{
		if (Passes(static_cast<int32>(Filter)))
		{
			return Filter;
		}
	}
	return {};
}

// Checks

void FESaveProof::RunChecks()
{
	CheckSample(MakeSample());

	const TCHAR* const Unmarked = TEXT("What is not marked is left alone");
	TArray<FString> Changed;
	Note(TEXT("Values that equal the default"), RoundTrip(0, 1, Rules, &Changed));
	Note(Unmarked, Changed);
	Note(TEXT("Lists that have other entries now"), RoundTrip(1, 2, Rules, &Changed));
	Note(Unmarked, Changed);
	Note(TEXT("Lists that have other entries now"), RoundTrip(2, 1, Rules, &Changed));
	Note(Unmarked, Changed);
}

TArray<FString> FESaveProof::RoundTrip(const int32 SavedSet, const int32 CurrentSet, const FESaveProofRules& WithRules, TArray<FString>* OutChanged) const
{
	UESaveProofValues* Saved = ESaveProofPrivate::MakeValues(SavedSet);
	UESaveProofValues* Loaded = ESaveProofPrivate::MakeValues(CurrentSet);
	FESaveProofContext Context;
	const TArray<uint8> Bytes = ESaveProof::Write(*Saved, WithRules, Context);
	const bool bRead = ESaveProof::Read(*Loaded, Bytes, WithRules, Context);

	TArray<FString> Wrong = ESaveProofPrivate::Compare(*Saved, *Loaded);
	if (!bRead)
	{
		Wrong.Add(TEXT("the reader lost its place"));
	}
	if (OutChanged)
	{
		*OutChanged = ESaveProofPrivate::CompareUnsaved(*ESaveProofPrivate::MakeValues(CurrentSet), *Loaded);
	}
	return Wrong;
}

FESaveProofSample FESaveProof::MakeSample()
{
	using namespace ESaveProofPrivate;
	FESaveProofSample Sample;
	FESaveProofContext Context;
	Sample.Values = ESaveProof::Write(*MakeValues(1), Rules, Context);

	FESaveProofRules Whole = Rules;
	Whole.bWhole = true;
	UESaveProofProgress* Progress = NewObject<UESaveProofProgress>();
	Progress->Fill();
	Sample.Progress = ESaveProof::Write(*Progress, Whole, Context);

	UESaveProofOld* Old = NewObject<UESaveProofOld>();
	Old->Fill();
	Sample.Old = ESaveProof::Write(*Old, Rules, Context);

	AESaveProofActor* First = SpawnActor();
	AESaveProofActor* Second = SpawnActor();
	AESaveProofActor* Gone = SpawnActor();
	if (!First || !Second || !Gone)
	{
		return Sample;
	}
	Context.Add(*First, FirstId);
	Context.Add(*Second, SecondId);
	Context.Add(*Gone, GoneId);

	First->FillValues(42);
	First->Friend = Second;
	First->Watched = Second;
	First->Party = { Second, nullptr, First, Gone };
	First->Seats.Add(TEXT("Left"), Second);
	First->Seats.Add(TEXT("Right"), First);
	First->Bond.Partner = Second;
	First->Bond.Reason = TEXT("Oath");
	First->Socket = Second->Pouch;
	First->Asset = UMaterial::GetDefaultMaterial(MD_Surface);
	First->Shape = AESaveProofActor::StaticClass();

	UESaveProofScope* Rifle = NewObject<UESaveProofScope>(First);
	Rifle->Item = TEXT("Rifle");
	Rifle->Charges = 0;
	Rifle->Zoom = 4.f;
	Rifle->Holder = Second;
	Rifle->NotMarked = 5;
	Rifle->Attachment = NewObject<UESaveProofItem>(Rifle);
	Rifle->Attachment->Item = TEXT("Strap");
	// Back to the item it hangs on.
	Rifle->Attachment->Attachment = Rifle;
	UESaveProofItem* Rope = NewObject<UESaveProofItem>(First);
	Rope->Item = TEXT("Rope");
	UESaveProofItem* Hook = NewObject<UESaveProofItem>(Rope);
	Hook->Item = TEXT("Hook");
	Hook->Parts.Reset();
	Rope->Parts.Reset();
	Rope->Parts.Add(TEXT("End"), Hook);
	First->Weapon = Rifle;
	First->Bag = { Rope, nullptr, Rifle, Rifle->Attachment };
	First->BuiltIn->Charges = 9;

	Second->FillValues(7);
	Second->Friend = First;
	// Made for the first actor and given to the second one.
	UESaveProofItem* Gift = NewObject<UESaveProofItem>(First);
	Gift->Item = TEXT("Gift");
	Second->Bag = { Gift };

	Sample.FirstActor = ESaveProof::Write(*First, Rules, Context);
	Sample.SecondActor = ESaveProof::Write(*Second, Rules, Context);
	Sample.Lost = Context.Lost;

	First->Destroy();
	Second->Destroy();
	Gone->Destroy();
	return Sample;
}

void FESaveProof::CheckSample(const FESaveProofSample& Sample)
{
	using namespace ESaveProofPrivate;
	FESaveProofContext Context;
	UESaveProofValues* Loaded = MakeValues(0);
	const bool bRead = ESaveProof::Read(*Loaded, Sample.Values, Rules, Context);
	Note(TEXT("Every kind of value"), Compare(*MakeValues(1), *Loaded));
	Expect(TEXT("Every kind of value"), bRead, TEXT("the reader lost its place"));
	Note(TEXT("What is not marked is left alone"), CompareUnsaved(*MakeValues(0), *Loaded));

	CheckProgress(Sample.Progress);
	CheckOldVersion(Sample.Old);
	CheckActors(Sample);
}

void FESaveProof::CheckProgress(const TArray<uint8>& Bytes)
{
	const TCHAR* const Check = TEXT("A save object is saved whole");
	UESaveProofProgress* Saved = NewObject<UESaveProofProgress>();
	Saved->Fill();
	UESaveProofProgress* Loaded = NewObject<UESaveProofProgress>();
	FESaveProofContext Context;
	FESaveProofRules Whole = Rules;
	Whole.bWhole = true;
	Expect(Check, ESaveProof::Read(*Loaded, Bytes, Whole, Context), TEXT("the reader lost its place"));

	for (TFieldIterator<FProperty> It(UESaveProofProgress::StaticClass()); It; ++It)
	{
		if (!It->HasAnyPropertyFlags(CPF_Transient) && !CastField<FObjectPropertyBase>(*It) && !It->Identical_InContainer(Saved, Loaded))
		{
			Note(Check, { It->GetName() });
		}
	}
	const UESaveProofItem* Keepsake = Loaded->Keepsake;
	Expect(Check, Keepsake && Keepsake != Saved->Keepsake.Get() && Keepsake->GetOuter() == Loaded, TEXT("Keepsake"));
	Expect(Check, Keepsake && Keepsake->Item == Saved->Keepsake->Item && Keepsake->Charges == 0 && Keepsake->NotMarked == Saved->Keepsake->NotMarked, TEXT("the values of Keepsake"));
	Expect(Check, Loaded->Cached == 1, TEXT("Cached is Transient and was saved"));
}

void FESaveProof::CheckOldVersion(const TArray<uint8>& Bytes)
{
	using namespace ESaveProofPrivate;
	UESaveProofNew* Loaded = NewObject<UESaveProofNew>();
	FESaveProofContext Context;
	const bool bRead = ESaveProof::Read(*Loaded, Bytes, Rules, Context);

	Expect(TEXT("A renamed variable"), Loaded->Vigour == 42, TEXT("Vigour"));

	const TCHAR* const Renamed = TEXT("A renamed struct with a renamed field");
	Expect(Renamed, IsSamePack(Loaded->Pack, TEXT("Nails"), 4), TEXT("on its own"));
	Expect(Renamed, Loaded->Packs.Num() == 2 && IsSamePack(Loaded->Packs[0], TEXT("Nails"), 5) && IsSamePack(Loaded->Packs[1], TEXT("Wood"), 6), TEXT("in an array"));
	const FESaveProofNewPack* Shed = Loaded->PacksByName.Find(TEXT("Shed"));
	Expect(Renamed, Loaded->PacksByName.Num() == 1 && Shed && IsSamePack(*Shed, TEXT("Wood"), 8), TEXT("in a map"));
	Expect(Renamed, IsSamePack(Loaded->Crate.Inside, TEXT("Glass"), 9), TEXT("in another struct"));
	const TArray<FESaveProofNewPack>& PackRow = Loaded->Crate.Row;
	Expect(Renamed, PackRow.Num() == 2 && IsSamePack(PackRow[0], TEXT("Rope"), 10) && IsSamePack(PackRow[1], TEXT("Glass"), 11), TEXT("in an array in another struct"));
	const FESaveProofNewPack* Top = Loaded->Crate.ByName.Find(TEXT("Top"));
	Expect(Renamed, Loaded->Crate.ByName.Num() == 1 && Top && IsSamePack(*Top, TEXT("Straw"), 12), TEXT("in a map in another struct"));

	const TCHAR* const RenamedClass = TEXT("A renamed class");
	const UESaveProofScope* Scope = Cast<UESaveProofScope>(Loaded->Scope);
	Expect(RenamedClass, Loaded->SoftClass.ToSoftObjectPath() == FSoftObjectPath(UESaveProofScope::StaticClass()), TEXT("in a soft class variable"));
	Expect(RenamedClass, Loaded->AnyClass == UESaveProofScope::StaticClass(), TEXT("in a class variable"));
	Expect(RenamedClass, Scope && Scope->Zoom == 4.f && Scope->Item == TEXT("Scope"), TEXT("of an object inside"));

	const TCHAR* const Changed = TEXT("A variable of another type now");
	Expect(Changed, Loaded->IntToFloat == 7.f, TEXT("int32 to float"));
	Expect(Changed, Loaded->FloatToDouble == 0.5, TEXT("float to double"));
	Expect(Changed, Loaded->IntToBig == -3, TEXT("int32 to int64"));
	Expect(Changed, Loaded->NameToString == TEXT("Door_3"), TEXT("Name to String"));
	Expect(Changed, Loaded->OtherType == nullptr, TEXT("an object that no longer fits"));

	const TCHAR* const Gone = TEXT("Variables that are gone or new");
	Expect(Gone, bRead, TEXT("the reader lost its place"));
	Expect(Gone, Loaded->Added == 7, TEXT("a new one"));
	Expect(Gone, !Loaded->Trap, TEXT("an object of a class that is abstract now"));
	Expect(Gone, Loaded->Last == 99, TEXT("the one behind them"));
	Expect(Gone, Loaded->KeptItem && Loaded->KeptItem->Item == TEXT("Rope") && Loaded->KeptItem->Charges == 1, TEXT("an object that was also in one that is gone"));
}

void FESaveProof::CheckActors(const FESaveProofSample& Sample)
{
	using namespace ESaveProofPrivate;
	const TCHAR* const Pointing = TEXT("Actors that point to each other");
	const TCHAR* const Inside = TEXT("Objects inside an actor");
	Expect(Pointing, !Sample.FirstActor.IsEmpty() && !Sample.SecondActor.IsEmpty(), TEXT("no actors were saved"));
	if (Sample.FirstActor.IsEmpty() || Sample.SecondActor.IsEmpty())
	{
		return;
	}

	// New actors, as after a restart. The third one of the save is gone.
	AESaveProofActor* Second = SpawnActor();
	AESaveProofActor* First = SpawnActor();
	if (!First || !Second)
	{
		Expect(Pointing, false, TEXT("no actor could be spawned"));
		return;
	}
	FESaveProofContext Context;
	Context.Add(*First, FirstId);
	Context.Add(*Second, SecondId);
	Second->Watched = First;
	Second->Seats.Add(TEXT("Old"), First);
	const UESaveProofItem* BuiltIn = First->BuiltIn;

	const bool bRead = ESaveProof::Read(*First, Sample.FirstActor, Rules, Context) && ESaveProof::Read(*Second, Sample.SecondActor, Rules, Context);
	Note(Pointing, Sample.Lost);
	Expect(Pointing, bRead, TEXT("the reader lost its place"));

	Expect(Pointing, First->Health == 42 && First->Title == TEXT("Actor 42") && First->Stats.Num() == 3 && First->Held.Amount == 2, TEXT("the actor's own values"));
	Expect(Pointing, First->Friend == Second && Second->Friend == First, TEXT("a variable"));
	Expect(Pointing, First->Watched == Second, TEXT("a weak variable"));
	Expect(Pointing, First->Party.Num() == 4 && First->Party[0] == Second && First->Party[2] == First, TEXT("an array"));
	Expect(Pointing, First->Party.Num() == 4 && First->Party[1] == nullptr && First->Party[3] == nullptr, TEXT("nothing, or an actor that is gone"));
	const TObjectPtr<AActor>* Left = First->Seats.Find(TEXT("Left"));
	const TObjectPtr<AActor>* Right = First->Seats.Find(TEXT("Right"));
	Expect(Pointing, First->Seats.Num() == 2 && Left && *Left == Second && Right && *Right == First, TEXT("a map"));
	Expect(Pointing, First->Bond.Partner == Second && First->Bond.Reason == TEXT("Oath"), TEXT("a struct"));
	Expect(Pointing, First->Socket.Get() == Second->Pouch.Get(), TEXT("a component"));
	Expect(Pointing, First->Asset && First->Asset->IsA<UMaterialInterface>(), TEXT("an asset"));
	Expect(Pointing, First->Shape == AESaveProofActor::StaticClass(), TEXT("a class"));
	Expect(Pointing, !Second->Watched.IsValid() && Second->Seats.IsEmpty(), TEXT("a variable that was empty when it was saved"));

	const UESaveProofScope* Rifle = Cast<UESaveProofScope>(First->Weapon);
	const UESaveProofItem* Strap = Rifle ? Rifle->Attachment.Get() : nullptr;
	Expect(Inside, Rifle && Rifle->GetOuter() == First && Rifle->Item == TEXT("Rifle") && Rifle->Charges == 0 && Rifle->Zoom == 4.f, TEXT("one object"));
	Expect(Inside, Rifle && Rifle->Holder == Second, TEXT("an actor it points to"));
	Expect(Inside, Rifle && Rifle->NotMarked == 1, TEXT("what is not marked in it"));
	Expect(Inside, Strap && Strap->Item == TEXT("Strap") && Strap->Attachment.Get() == Rifle, TEXT("an object in an object"));
	Expect(Inside, First->Bag.Num() == 4 && First->Bag[0] && First->Bag[0]->Item == TEXT("Rope") && !First->Bag[1], TEXT("an array of objects"));
	const UESaveProofItem* Rope = First->Bag.IsEmpty() ? nullptr : First->Bag[0].Get();
	const TObjectPtr<UESaveProofItem>* End = Rope ? Rope->Parts.Find(TEXT("End")) : nullptr;
	const UESaveProofItem* Hook = End ? End->Get() : nullptr;
	Expect(Inside, Rope && Rope->Parts.Num() == 1 && Hook && Hook->Item == TEXT("Hook") && Hook->GetOuter() == Rope, TEXT("a map of objects in an object"));
	Expect(Inside, Hook && Hook->Parts.IsEmpty(), TEXT("a map that was empty, in an object in a map"));
	Expect(Inside, First->Bag.Num() == 4 && Rifle && First->Bag[2].Get() == Rifle && First->Bag[3].Get() == Strap, TEXT("the same object in two variables"));
	Expect(Inside, BuiltIn && First->BuiltIn.Get() == BuiltIn && BuiltIn->Charges == 9, TEXT("one the constructor makes"));
	Expect(Inside, Second->Bag.Num() == 1 && Second->Bag[0] && Second->Bag[0]->Item == TEXT("Gift"), TEXT("one made for another actor"));

	First->Destroy();
	Second->Destroy();
}

AESaveProofActor* FESaveProof::SpawnActor() const
{
	return World.SpawnActor<AESaveProofActor>();
}

// Files of other runs

void FESaveProof::WriteSampleFile()
{
	const FEngineVersion& Engine = FEngineVersion::Current();
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	int32 Format = ESaveProofPrivate::SampleFormat;
	int32 Major = Engine.GetMajor();
	int32 Minor = Engine.GetMinor();
	Writer << Format << Major << Minor << Build;
	FESaveProofSample Sample = MakeSample();
	Sample.Serialize(Writer);

	FString FileName = Build;
	FileName.ReplaceInline(TEXT(" "), TEXT("_"));
	FFileHelper::SaveArrayToFile(Bytes, *(Folder / FileName + TEXT(".proof")));
}

void FESaveProof::CheckFiles()
{
	const FEngineVersion& Engine = FEngineVersion::Current();
	TArray<FString> FileNames;
	IFileManager::Get().FindFiles(FileNames, *(Folder / TEXT("*.proof")), true, false);
	FileNames.Sort();
	for (const FString& FileName : FileNames)
	{
		TArray<uint8> Bytes;
		FFileHelper::LoadFileToArray(Bytes, *(Folder / FileName));
		FMemoryReader Reader(Bytes);
		int32 Format = 0;
		int32 Major = 0;
		int32 Minor = 0;
		Reader << Format << Major << Minor;
		// A save moves to a newer Unreal with its game, never back.
		if (Format != ESaveProofPrivate::SampleFormat || Major > Engine.GetMajor() || (Major == Engine.GetMajor() && Minor > Engine.GetMinor()))
		{
			continue;
		}
		FString WrittenBy;
		Reader << WrittenBy;
		FESaveProofSample Sample;
		Sample.Serialize(Reader);

		FileRow = FString::Printf(TEXT("The file of Unreal %s"), *WrittenBy);
		Expect(TEXT("The file"), !Reader.IsError(), TEXT("cut short"));
		if (!Reader.IsError())
		{
			CheckSample(Sample);
		}
	}
	FileRow.Reset();
}

// What Unreal does on its own

void FESaveProof::Observe()
{
	struct FProbe
	{
		const TCHAR* Text;
		bool FESaveProofRules::* Rule;
	};
	const FProbe Probes[] =
	{
		{ TEXT("values that are zero are not written"), &FESaveProofRules::bWriteZeros },
		{ TEXT("a saved map or set is added to the one that is there"), &FESaveProofRules::bEmptyFirst },
		{ TEXT("a marked variable is not saved when it is also Transient"), &FESaveProofRules::bTakeTransient },
		{ TEXT("nothing is said about the entries of a list"), &FESaveProofRules::bKnowPlace }
	};

	Report.Add(FString());
	Report.Add(TEXT("What Unreal does when the archive does not help, and the variables that come back wrong:"));
	for (const FProbe& Probe : Probes)
	{
		FESaveProofRules Without = Rules;
		Without.*Probe.Rule = false;
		TArray<FString> Changed;
		TArray<FString> Wrong = RoundTrip(1, 2, Without, &Changed);
		Wrong.Append(Changed);
		const FString Names = FString::Join(Wrong, TEXT(", "));
		Report.Add(FString::Printf(TEXT("  %s: %s"), Probe.Text, Wrong.IsEmpty() ? TEXT("no") : *(TEXT("yes. ") + Names)));
	}

	// Unreal makes these structs and fills them in one go. The archive cannot empty their maps in between.
	UESaveProofValues* Saved = ESaveProofPrivate::MakeValues(1);
	UESaveProofValues* Loaded = ESaveProofPrivate::MakeValues(0);
	FESaveProofContext Context;
	ESaveProof::Read(*Loaded, ESaveProof::Write(*Saved, Rules, Context), Rules, Context);
	const bool bSame = Loaded->Pouches.Num() == 1 && Loaded->Pouches[0].Ammo.Num() == Saved->Pouches[0].Ammo.Num();
	Report.Add(TEXT("What the archive cannot help with:"));
	Report.Add(FString::Printf(TEXT("  a map of a struct in a list also gets the entries the struct has by default: %s"), bSame ? TEXT("no") : TEXT("yes")));

	// If a check with a new name fails, this tells whether Unreal does not know the name or does not ask for it.
	const FName NewVariable = FProperty::FindRedirectedPropertyName(UESaveProofNew::StaticClass(), TEXT("Health"));
	FSoftObjectPath NewStruct(FString(TEXT("/Script/ExtendedSave.ESaveProofOldPack")));
	NewStruct.FixupCoreRedirects();
	Report.Add(TEXT("What Unreal knows about new names:"));
	Report.Add(FString::Printf(TEXT("  Health is now %s, and OldPack is now %s"), *NewVariable.ToString(), *NewStruct.ToString()));
}

void FESaveProof::Measure()
{
	using namespace ESaveProofPrivate;
	TArray<AESaveProofActor*> Actors;
	TArray<FName> Ids;
	FESaveProofContext Context;
	for (int32 Index = 0; Index < NumActors; ++Index)
	{
		if (AESaveProofActor* Actor = SpawnActor())
		{
			Actor->FillValues(Index);
			Actor->Friend = Actors.IsEmpty() ? nullptr : Actors.Last();
			Actors.Add(Actor);
			Ids.Add(*FString::Printf(TEXT("ESaveProofActor_%d"), Index));
			Context.Add(*Actor, Ids.Last());
		}
	}

	TArray<uint8> TextBytes;
	const double TextSave = MeasureTime([&Actors, &Ids, &TextBytes]()
	{
		UESaveGameData* Data = NewObject<UESaveGameData>();
		for (int32 Index = 0; Index < Actors.Num(); ++Index)
		{
			FESaveRecord& Record = Data->Records.Add(Ids[Index]);
			ESaveSerialization::Capture(Actors[Index], Record.Properties);
		}
		UGameplayStatics::SaveGameToMemory(Data, TextBytes);
	});
	const double TextLoad = MeasureTime([&Actors, &Ids, &TextBytes]()
	{
		const UESaveGameData* Data = Cast<UESaveGameData>(UGameplayStatics::LoadGameFromMemory(TextBytes));
		for (int32 Index = 0; Data && Index < Actors.Num(); ++Index)
		{
			ESaveSerialization::Restore(Actors[Index], Data->Records.FindChecked(Ids[Index]).Properties);
		}
	});

	TArray<uint8> NewBytes;
	const double NewSave = MeasureTime([this, &Actors, &Ids, &Context, &NewBytes]()
	{
		UESaveProofFile* File = NewObject<UESaveProofFile>();
		for (int32 Index = 0; Index < Actors.Num(); ++Index)
		{
			FMemoryWriter Writer(File->Records.Add(Ids[Index]).Bytes, true);
			FESaveProofArchive(Writer, Rules, Context).SerializeValues(*Actors[Index]);
		}
		UGameplayStatics::SaveGameToMemory(File, NewBytes);
	});
	const double NewLoad = MeasureTime([this, &Actors, &Ids, &Context, &NewBytes]()
	{
		const UESaveProofFile* File = Cast<UESaveProofFile>(UGameplayStatics::LoadGameFromMemory(NewBytes));
		for (int32 Index = 0; File && Index < Actors.Num(); ++Index)
		{
			FMemoryReader Reader(File->Records.FindChecked(Ids[Index]).Bytes, true);
			FESaveProofArchive(Reader, Rules, Context).SerializeValues(*Actors[Index]);
		}
	});

	int32 NumMarked = 0;
	for (TFieldIterator<FProperty> It(AESaveProofActor::StaticClass()); It; ++It)
	{
		NumMarked += It->HasAnyPropertyFlags(CPF_SaveGame) ? 1 : 0;
	}
	Report.Add(FString());
	Report.Add(FString::Printf(TEXT("%d actors, %d marked variables each:"), Actors.Num(), NumMarked));
	Report.Add(FString::Printf(TEXT("  text:       %6d KB, %4d KB compressed, saved in %.1f ms, loaded in %.1f ms"), TextBytes.Num() / 1024, GetCompressedSize(TextBytes) / 1024, TextSave, TextLoad));
	Report.Add(FString::Printf(TEXT("  new format: %6d KB, %4d KB compressed, saved in %.1f ms, loaded in %.1f ms"), NewBytes.Num() / 1024, GetCompressedSize(NewBytes) / 1024, NewSave, NewLoad));

	for (AESaveProofActor* Actor : Actors)
	{
		Actor->Destroy();
	}
}

// Ways to run it

#if !UE_BUILD_SHIPPING
namespace ESaveProofPrivate
{
	FAutoConsoleCommandWithWorldAndArgs ProofCommand(
		TEXT("Extended.Save.Proof"),
		TEXT("Checks how the planned save format has to work in this Unreal and writes a report to Saved/ExtendedSave/Proof, or to -ProofDir=."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (!World)
			{
				UE_LOG(LogExtendedSave, Display, TEXT("Extended.Save.Proof needs a running level."));
				return;
			}
			FESaveProof Proof(*World);
			Proof.Run();
			for (const FString& Line : Proof.GetReport())
			{
				UE_LOG(LogExtendedSave, Display, TEXT("%s"), *Line);
			}
		}));
}
#endif // !UE_BUILD_SHIPPING

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveProofTest, "UnrealExtendedSave.Proof",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveProofTest::RunTest(const FString& Parameters)
{
	// One of the checks loads an object into a variable that no longer takes it.
	AddExpectedMessagePlain(TEXT("Reference will be nulled"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

	const EFTest::FScopedGameInstance Game;
	UWorld* World = Game.GetWorld();
	if (!TestNotNull(TEXT("the test world exists"), World))
	{
		return false;
	}
	FESaveProof Proof(*World);
	TestTrue(TEXT("a way to take variables passes every check"), Proof.Run());
	for (const FString& Line : Proof.GetReport())
	{
		AddInfo(Line);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
