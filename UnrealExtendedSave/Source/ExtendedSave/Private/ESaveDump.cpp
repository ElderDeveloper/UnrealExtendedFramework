// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveGameData.h"
#include "ESaveInternal.h"
#include "ESaveSettings.h"
#include "ESaveSubsystem.h"
#include "ESaveValueList.h"
#include "ESaveValueText.h"
#include "ExtendedSaveModule.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

/**
 * A save as text: to look into it, to put it into a bug report, or to compare two of them.
 */

namespace ESaveDumpPrivate
{
	/** A list or struct whose text is longer gets a line for each of its parts. */
	constexpr int32 MaxLineLength = 100;

	class FDump
	{
	public:
		explicit FDump(const UESaveGameData& InData)
			: Data(InData)
		{
			AddInfo(Data.Info);
			TArray<FName> Ids = Data.GetRecordIds();
			Ids.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
			for (const FName& Id : Ids)
			{
				AddRecord(Data.Records.FindChecked(Id));
			}
		}

		FString GetText() const { return FString::Join(Lines, TEXT("\n")) + TEXT("\n"); }

	private:
		void Add(const int32 Depth, const FString& Line)
		{
			Lines.Add(FString::ChrN(Depth, TEXT('\t')) + Line);
		}

		void AddInfo(const FESaveSlotInfo& Info)
		{
			Add(0, Info.DisplayName.IsEmpty() ? Info.SlotName : FString::Printf(TEXT("%s \"%s\""), *Info.SlotName, *Info.DisplayName));
			if (Info.SaveTimeUtc.GetTicks() > 0)
			{
				Add(1, FString::Printf(TEXT("[saved %s UTC by build %s, number %lld]"), *Info.SaveTimeUtc.ToString(), *Info.BuildVersion, Info.SaveSequence));
				Add(1, FString::Printf(TEXT("[file format %d, schema version %d]"), Info.FileFormat, Info.SchemaVersion));
			}
			if (!Info.LevelName.IsEmpty())
			{
				Add(1, FString::Printf(TEXT("[in %s, %.0f seconds played]"), *Info.LevelName, Info.PlayTimeSeconds));
			}
			if (Info.Thumbnail.Num() > 0)
			{
				Add(1, FString::Printf(TEXT("[thumbnail of %d bytes]"), Info.Thumbnail.Num()));
			}
			TArray<FString> Keys;
			Info.Extra.GetKeys(Keys);
			Keys.Sort();
			for (const FString& Key : Keys)
			{
				Add(1, FString::Printf(TEXT("%s = %s"), *Key, *Info.Extra.FindChecked(Key)));
			}
		}

		void AddRecord(const FESaveRecord& Record)
		{
			Add(0, FString());
			Add(0, Record.Id.ToString());
			if (!Record.World.IsEmpty())
			{
				Add(1, FString::Printf(TEXT("[%s in %s]"), Record.bDestroyed ? TEXT("destroyed") : Record.bPlayer ? TEXT("player") : Record.bSpawned ? TEXT("spawned") : TEXT("placed"), *Record.World));
			}
			if (Record.Class.IsValid())
			{
				Add(1, FString::Printf(TEXT("[%s%s]"), *Record.Class.ToString(), *(Record.Version > 0 ? FString::Printf(TEXT(", version %d"), Record.Version) : FString())));
			}
			if (Record.bHasTransform)
			{
				Add(1, FString::Printf(TEXT("[at %s, turned %s, scaled %s]"), *Record.Transform.GetLocation().ToString(), *Record.Transform.Rotator().ToString(), *Record.Transform.GetScale3D().ToString()));
			}
			const FESaveBuild* Build = Data.Builds.IsValidIndex(Record.Build) ? &Data.Builds[Record.Build] : nullptr;
			AddVariables(1, Record.Values, Build);
			for (const FESaveComponentRecord& Component : Record.Components)
			{
				Add(1, FString::Printf(TEXT("Component %s"), *Component.Name.ToString()));
				AddVariables(2, Component.Values, Build);
			}
			for (int32 Index = 0; Index < Record.Inner.Num(); ++Index)
			{
				const FESaveInnerObject& Inner = Record.Inner[Index];
				Add(1, FString::Printf(TEXT("Object %d"), Index));  // the variables that point to it say the same
				Add(2, FString::Printf(TEXT("[%s, %s%s]"), *Inner.Class.ToString(), *Inner.Path, *(Inner.Owner.IsNone() ? FString() : TEXT(" of ") + Inner.Owner.ToString())));
				AddVariables(2, Inner.Values, Build);
			}
		}

		void AddVariables(const int32 Depth, const TArray<uint8>& Values, const FESaveBuild* Build)
		{
			FESaveValueText Text(Values, Data.Names, Build);
			for (const ESaveValueList::FEntry& Entry : ESaveValueList::GetEntries(Values))
			{
				const FESaveNames::FVariable* Variable = Data.Names.Find(Entry.Number);
				if (!Variable)
				{
					continue;
				}
				const FString Name = FESaveLayouts::GetPlainName(Variable->Name);
				const FString Value = Text.GetText(Entry.ValueStart, Variable->Type, true);
				const TArray<FString> Parts = Value.Len() > MaxLineLength ? Text.GetParts(Entry.ValueStart, Variable->Type) : TArray<FString>();
				if (Parts.Num() < 2)
				{
					Add(Depth, Name + TEXT(" = ") + Value);
					continue;
				}
				Add(Depth, FString::Printf(TEXT("%s = %d parts"), *Name, Parts.Num()));
				for (const FString& Part : Parts)
				{
					Add(Depth + 1, Part);
				}
			}
		}

		const UESaveGameData& Data;
		TArray<FString> Lines;
	};
}

FString UESaveGameData::Describe() const
{
	return ESaveDumpPrivate::FDump(*this).GetText();
}

UESaveGameData* UESaveSubsystem::PeekSlot(const FString& SlotName)
{
	if (IsOwnSlotName(SlotName) && FinishWrites())
	{
		for (const FESaveCopy& Copy : ReadCopiesNow(SlotName))
		{
			FESaveSlotInfo Info;
			if (!ESaveFile::UnpackInfoVerified(Copy.Bytes, Copy.Seal, Info) || (ESaveFile::CanRead(Info.FileFormat) && Info.SlotName != SlotName))
			{
				continue;
			}
			if (!ESaveFile::CanRead(Info.FileFormat) || IsFromNewerVersion(Info))
			{
				return nullptr;  // match LoadSlot: the older backup would misrepresent the player's progress
			}
			if (UESaveGameData* Data = ESaveFile::UnpackVerified(Copy.Bytes, Copy.Seal))
			{
				return Data;
			}
		}
	}
	return nullptr;
}

#if !UE_BUILD_SHIPPING
namespace ESaveDumpPrivate
{
	/** So many lines go to the log as well. */
	constexpr int32 MaxLoggedLines = 200;

	void Dump(const TArray<FString>& Args, UWorld* World)
	{
		UESaveSubsystem* Save = UESaveSubsystem::Get(World);
		if (!Save)
		{
			UE_LOG(LogExtendedSave, Display, TEXT("Extended.Save.Dump needs a running game."));
			return;
		}

		const FString Name = FString::Join(Args, TEXT(" "));  // a slot's name may have spaces
		const UESaveGameData* Data = nullptr;
		if (Name.IsEmpty())
		{
			Save->CaptureWorldState();
			Data = Save->GetActiveData();
		}
		else
		{
			Data = Save->PeekSlot(Name.Equals(TEXT("profile"), ESearchCase::IgnoreCase) ? UESaveSettings::Get()->ProfileSlotName : Name);
		}
		if (!Data)
		{
			TArray<FString> SlotNames;
			for (const FESaveSlotInfo& Slot : Save->GetSlots())
			{
				SlotNames.Add(Slot.SlotName);
			}
			UE_LOG(LogExtendedSave, Display, TEXT("There is no save %s that can be read. Slots: %s. Without a name, Extended.Save.Dump shows the running game; Extended.Save.Dump profile shows the player's profile."),
				*Name, SlotNames.Num() > 0 ? *FString::Join(SlotNames, TEXT(", ")) : TEXT("none"));
			return;
		}

		const FString Text = Data->Describe();
		const FString FileName = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ExtendedSave/Dump") / (Name.IsEmpty() ? FString(TEXT("Running game")) : Name) + TEXT(".txt"));
		const bool bWritten = FFileHelper::SaveStringToFile(Text, *FileName, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines, /*bCullEmpty*/ false);
		for (int32 Index = 0; Index < Lines.Num() && Index < MaxLoggedLines; ++Index)
		{
			UE_LOG(LogExtendedSave, Display, TEXT("%s"), *Lines[Index]);
		}
		UE_LOG(LogExtendedSave, Display, TEXT("%d line(s), %s %s"), Lines.Num(), bWritten ? TEXT("all of them in") : TEXT("which could not be written to"), *FileName);
	}

	FAutoConsoleCommandWithWorldAndArgs DumpCommand(
		TEXT("Extended.Save.Dump"),
		TEXT("Writes a save as text to Saved/ExtendedSave/Dump and to the log. Extended.Save.Dump Slot1 reads a slot, Extended.Save.Dump profile the player's profile, and without a name it shows what the running game would save now."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Dump));
}
#endif // !UE_BUILD_SHIPPING
