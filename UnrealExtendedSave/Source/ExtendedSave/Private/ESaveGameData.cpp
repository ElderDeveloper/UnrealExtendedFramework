// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveGameData.h"

#include "ESaveFile.h"
#include "ESaveReader.h"
#include "ESaveSettings.h"
#include "ESaveValueArchive.h"
#include "ESaveValueList.h"
#include "ESaveValueText.h"
#include "ESaveWriter.h"
#include "ExtendedSaveModule.h"
#include "Misc/EngineVersion.h"
#include "Serialization/CustomVersion.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "UObject/ObjectVersion.h"

namespace ESaveGameDataPrivate
{
	/** For values that belong to no actor or object: nothing can be found by its id. */
	class FNoDirectory : public IESaveDirectory
	{
	public:
		virtual FName GetId(const UObject&) override { return FName(); }
		virtual UObject* Find(FName) override { return nullptr; }
		virtual void Report(const FString& Subject, const FString& Problem) override
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("%s %s"), *Subject, *Problem);
		}
	};

	/** In front of the class in the id of a save object. */
	const TCHAR* GetPrefix(const EESaveTarget Target)
	{
		return Target == EESaveTarget::Profile ? TEXT("Profile:") : TEXT("Object:");
	}
}

bool FESaveRecord::HasSameState(const FESaveRecord& Other) const
{
	return Values == Other.Values && Components == Other.Components && Inner == Other.Inner && Version == Other.Version && Build == Other.Build && Class == Other.Class;
}

// The list of slots

FESaveSlotInfo* UESaveIndex::FindSlot(const FString& SlotName)
{
	return Slots.FindByPredicate([&SlotName](const FESaveSlotInfo& Info) { return Info.SlotName == SlotName; });
}

const FESaveSlotInfo* UESaveIndex::FindSlot(const FString& SlotName) const
{
	return Slots.FindByPredicate([&SlotName](const FESaveSlotInfo& Info) { return Info.SlotName == SlotName; });
}

void UESaveIndex::RecordSlot(const FESaveSlotInfo& Info, int32 Copy)
{
	PendingLocalWrites.Remove(Info.SlotName);
	RecentRotations.Remove(Info.SlotName);
	NewestCopy.Add(Info.SlotName, Copy);
	LastSaveSequence = FMath::Max(LastSaveSequence, Info.SaveSequence);
	FESaveSlotInfo* Listed = FindSlot(Info.SlotName);
	if (!Listed)
	{
		Listed = &Slots.AddDefaulted_GetRef();
	}
	*Listed = Info;
	Listed->LeaveOutThumbnail();
}

void UESaveIndex::RemoveSlot(const FString& SlotName)
{
	Slots.RemoveAll([&SlotName](const FESaveSlotInfo& Info) { return Info.SlotName == SlotName; });
	PendingLocalWrites.Remove(SlotName);
	RecentRotations.Remove(SlotName);
	NewestCopy.Remove(SlotName);
}

TArray<FGuid> UESaveIndex::GetRevisions(const FString& SlotName) const
{
	TArray<FGuid> Revisions;
	if (const FESaveSlotInfo* Listed = FindSlot(SlotName))
	{
		if (Listed->Revision.IsValid())
		{
			Revisions.Add(Listed->Revision);
		}
		Revisions.Append(Listed->EarlierRevisions);
	}
	else if (const FESaveDeletedSlot* Deleted = DeletesDue.Find(SlotName))
	{
		Revisions = Deleted->Revisions;
	}
	return Revisions;
}

// Names

uint64 FESaveNames::GetNumber(const FString& Name, const FString& Type)
{
	// FNV-1a. A packaged game may spell a name with other capital letters than the editor, so those count as the same.
	uint64 Hash = 0xcbf29ce484222325;
	const auto Take = [&Hash](const TCHAR Character)
	{
		const bool bCapital = Character >= TEXT('A') && Character <= TEXT('Z');
		Hash = (Hash ^ static_cast<uint16>(bCapital ? Character - TEXT('A') + TEXT('a') : Character)) * 0x100000001b3;
	};
	for (const TCHAR Character : Name)
	{
		Take(Character);
	}
	Take(TEXT('\n'));
	for (const TCHAR Character : Type)
	{
		Take(Character);
	}
	return Hash == 0 ? 1 : Hash;
}

uint64 FESaveNames::Add(const FString& Name, const FString& Type)
{
	const uint64 Number = GetNumber(Name, Type);
	if (!Variables.Contains(Number))
	{
		Variables.Add(Number, { Name, Type });
	}
	return Number;
}

void FESaveNames::Append(const FESaveNames& Other)
{
	for (const TPair<uint64, FVariable>& Pair : Other.Variables)
	{
		Add(Pair.Value.Name, Pair.Value.Type);
	}
}

void FESaveNames::Serialize(FArchive& Ar)
{
	int32 Count = Variables.Num();
	Ar << Count;
	if (Ar.IsLoading())
	{
		Variables.Reset();
		// Even an empty name and type need two serialized string lengths.
		if (Ar.IsError() || Count < 0 || (Ar.TotalSize() >= 0 && Count > (Ar.TotalSize() - Ar.Tell()) / (2 * static_cast<int64>(sizeof(int32)))))
		{
			Ar.SetError();
			return;
		}
		for (int32 Index = 0; Index < Count && !Ar.IsError(); ++Index)
		{
			FVariable Variable;
			Ar << Variable.Name << Variable.Type;
			if (Ar.IsError() || FESaveLayouts::GetPlainName(Variable.Name).Len() >= NAME_SIZE)
			{
				Ar.SetError();
				return;
			}
			Add(Variable.Name, Variable.Type);
		}
		return;
	}
	for (TPair<uint64, FVariable>& Pair : Variables)
	{
		Ar << Pair.Value.Name << Pair.Value.Type;
	}
}

// Builds

FESaveBuild FESaveBuild::GetCurrent()
{
	FESaveBuild Build;
	FMemoryWriter Writer(Build.Versions, /*bIsPersistent*/ true);
	FPackageFileVersion Package = Writer.UEVer();
	FEngineVersion Engine = FEngineVersion::Current();
	FCustomVersionContainer Custom = FCurrentCustomVersions::GetAll();
	Writer << Package.FileVersionUE4;
	Writer << Package.FileVersionUE5;
	Writer << Engine;
	Custom.Serialize(Writer);
	// Keep the policy with the build that wrote each record. A slot can contain
	// old records and new ones after a partial update.
	uint8 FilterEditorOnly = 1;
	Writer << FilterEditorOnly;
	return Build;
}

FArchive& FESaveBuild::Prepare(FArchive& Reader, const FESaveBuild* Build)
{
	if (!Build || Build->Versions.Num() == 0)
	{
		Reader.SetFilterEditorOnly(true);
		return Reader;
	}
	FESaveBoundedReader VersionReader(Build->Versions);
	FPackageFileVersion Package;
	FEngineVersion Engine;
	FCustomVersionContainer Custom;
	VersionReader << Package.FileVersionUE4;
	VersionReader << Package.FileVersionUE5;
	VersionReader << Engine;
	// The optimized custom-version array starts with its count, then GUID/version pairs.
	// Check that the array can fit before asking Unreal to allocate it.
	const int64 CustomStart = VersionReader.Tell();
	int32 Count = 0;
	VersionReader << Count;
	constexpr int64 VersionSize = sizeof(FGuid) + sizeof(int32);
	if (VersionReader.IsError() || Count < 0 || Count > (VersionReader.TotalSize() - VersionReader.Tell()) / VersionSize)
	{
		Reader.SetError();
		return Reader;
	}
	VersionReader.Seek(CustomStart);
	Custom.Serialize(VersionReader);
	// A build without the trailing byte used the native archive defaults.
	uint8 FilterEditorOnly = 0;
	if (!VersionReader.AtEnd())
	{
		VersionReader << FilterEditorOnly;
	}
	if (VersionReader.IsError() || FilterEditorOnly > 1)
	{
		Reader.SetError();
		return Reader;
	}
	Reader.SetFilterEditorOnly(FilterEditorOnly != 0);
	Reader.SetUEVer(Package);
	Reader.SetEngineVer(Engine);
	Reader.SetCustomVersions(Custom);
	return Reader;
}

int32 UESaveGameData::FindOrAddCurrentBuild()
{
	return Builds.AddUnique(FESaveBuild::GetCurrent());
}

void UESaveGameData::RemoveUnusedBuilds()
{
	TArray<FESaveBuild> Used;
	for (TPair<FName, FESaveRecord>& Pair : Records)
	{
		int32& Build = Pair.Value.Build;
		Build = Builds.IsValidIndex(Build) ? Used.AddUnique(Builds[Build]) : INDEX_NONE;
	}
	Builds = MoveTemp(Used);
}

// Save objects

FName UESaveGameData::GetSaveObjectId(TSubclassOf<USaveGame> Class, EESaveTarget Target)
{
	return Class ? FName(*(ESaveGameDataPrivate::GetPrefix(Target) + Class->GetPathName())) : FName();
}

bool UESaveGameData::ReadSaveObjectId(FName Id, EESaveTarget& OutTarget, FSoftClassPath& OutClass)
{
	const FString Text = Id.ToString();
	for (const EESaveTarget Target : { EESaveTarget::Slot, EESaveTarget::Profile })
	{
		const FString Prefix = ESaveGameDataPrivate::GetPrefix(Target);
		if (Text.StartsWith(Prefix + TEXT("/")))
		{
			OutTarget = Target;
			OutClass = FSoftClassPath(Text.RightChop(Prefix.Len()));
			return true;
		}
	}
	return false;
}

void UESaveGameData::FollowRenamedClasses()
{
	for (const FName Id : GetRecordIds())
	{
		EESaveTarget Target = EESaveTarget::Slot;
		FSoftClassPath Class;
		if (ReadSaveObjectId(Id, Target, Class) && Class.FixupCoreRedirects())
		{
			const FName NewId(*(ESaveGameDataPrivate::GetPrefix(Target) + Class.ToString()));
			if (NewId != Id && !Records.Contains(NewId))
			{
				RenameRecord(Id, NewId);
			}
		}
	}
}

bool UESaveGameData::IsProfile() const
{
	return Info.SlotName == UESaveSettings::Get()->ProfileSlotName;
}

// Migrations

bool UESaveGameData::RenameRecord(FName OldId, FName NewId)
{
	FESaveRecord Record;
	if (OldId == NewId || NewId.IsNone() || !Records.RemoveAndCopyValue(OldId, Record))
	{
		return false;
	}
	Record.Id = NewId;
	Records.Add(NewId, MoveTemp(Record));
	return true;
}

int32 UESaveGameData::RenameSavedProperty(FName OldName, FName NewName)
{
	const FString Old = OldName.ToString();
	const FString New = NewName.ToString();
	int32 Renamed = 0;
	for (TPair<FName, FESaveRecord>& Pair : Records)
	{
		Renamed += ESaveValueList::Rename(Names, Pair.Value.Values, Old, New) ? 1 : 0;
		for (FESaveComponentRecord& Component : Pair.Value.Components)
		{
			Renamed += ESaveValueList::Rename(Names, Component.Values, Old, New) ? 1 : 0;
		}
		for (FESaveInnerObject& Inner : Pair.Value.Inner)
		{
			Renamed += ESaveValueList::Rename(Names, Inner.Values, Old, New) ? 1 : 0;
		}
	}
	return Renamed;
}

TArray<FName> UESaveGameData::GetRecordIds() const
{
	TArray<FName> Ids;
	Records.GetKeys(Ids);
	return Ids;
}

TArray<uint8>* UESaveGameData::FindValues(FName Id, FName Component)
{
	FESaveRecord* Record = Records.Find(Id);
	if (!Record || Component.IsNone())
	{
		return Record ? &Record->Values : nullptr;
	}
	FESaveComponentRecord* Found = Record->Components.FindByPredicate([Component](const FESaveComponentRecord& Candidate) { return Candidate.Name == Component; });
	return Found ? &Found->Values : nullptr;
}

bool UESaveGameData::GetSavedVariable(FName Id, FName Variable, FString& OutValue, FName Component) const
{
	OutValue.Reset();
	const TArray<uint8>* Saved = const_cast<UESaveGameData*>(this)->FindValues(Id, Component);
	if (!Saved)
	{
		return false;
	}
	const TArray<ESaveValueList::FEntry> Entries = ESaveValueList::GetEntries(*Saved);
	const ESaveValueList::FEntry* Entry = ESaveValueList::FindEntry(Names, Entries, Variable.ToString());
	if (!Entry)
	{
		return false;
	}
	const int32 Build = Records.FindChecked(Id).Build;
	FESaveValueText Text(*Saved, Names, Builds.IsValidIndex(Build) ? &Builds[Build] : nullptr);
	OutValue = Text.GetText(Entry->ValueStart, Names.Find(Entry->Number)->Type, false);
	if (Text.IsError())
	{
		OutValue.Reset();
		return false;
	}
	return true;
}

bool UESaveGameData::SetSavedVariable(FName Id, FName Variable, const FString& Value, FName Component)
{
	TArray<uint8>* Saved = FindValues(Id, Component);
	if (!Saved || Variable.IsNone())
	{
		return false;
	}
	return ESaveValueList::SetText(Names, *Saved, Variable.ToString(), Value);
}

bool UESaveGameData::RemoveSavedVariable(FName Id, FName Variable, FName Component)
{
	TArray<uint8>* Saved = FindValues(Id, Component);
	return Saved && ESaveValueList::Remove(Names, *Saved, Variable.ToString());
}

bool UESaveGameData::ReadSavedVariables(FName Id, const UScriptStruct* Struct, void* OutVariables, FName Component) const
{
	const TArray<uint8>* Saved = const_cast<UESaveGameData*>(this)->FindValues(Id, Component);
	if (!Saved || !Struct || !OutVariables)
	{
		return false;
	}
	ESaveGameDataPrivate::FNoDirectory Directory;
	return FESaveReader(Directory, *this).ReadStruct(*Saved, Records.FindChecked(Id).Build, Struct, OutVariables);
}

bool UESaveGameData::WriteSavedVariables(FName Id, const UScriptStruct* Struct, const void* Variables, FName Component)
{
	TArray<uint8>* Saved = FindValues(Id, Component);
	if (!Saved || !Struct || !Variables)
	{
		return false;
	}
	ESaveGameDataPrivate::FNoDirectory Directory;
	return FESaveWriter(Directory, Names).WriteOver(Struct, Variables, *Saved);
}
