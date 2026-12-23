// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "K2Node_ESQLContract.h"

#include "ESQLFormat.h"
#include "HAL/FileManager.h"
#include "Hash/Blake3.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, ExtendedSQLNodes)

namespace ESQL::Bindings
{
	static TFunction<TArray<FString>()> Directories;

	void SetDirectorySource(TFunction<TArray<FString>()> Source)
	{
		Directories = MoveTemp(Source);
	}

	FString Signature(const FDeclaredContract& Shape)
	{
		// Names and order do not identify K2 pins. Stored pin IDs and their wire types do.
		TArray<FString> Parts;
		for (const auto& Field : Shape.Fields)
			Parts.Add(FString(Field.bInput ? TEXT("in-") : TEXT("out-")) + Field.Id + TEXT("-") + Field.Type +
				(Field.bNullable ? TEXT("-null") : TEXT("")));
		Parts.Sort();
		const FString Mode = (Shape.bWrite ? TEXT("w-") : TEXT("r-")) + Shape.Cardinality + TEXT("-");
		const FString Fields = FString::Join(Parts, TEXT("-"));
		// Generated structs keep this text as metadata. Unreal Header Tool refuses 1,024 characters including the quotes,
		// so a longer text never compiled and every existing header stays valid.
		if (Mode.Len() + Fields.Len() <= 1021) return Mode + Fields;
		const FTCHARToUTF8 Utf8(*Fields);
		return Mode + LexToString(FBlake3::HashBuffer(Utf8.Get(), Utf8.Length()));
	}

	/** Every typed node asks for all contracts when it compiles. Parse a file again only after it changed on disk. */
	struct FParsed
	{
		FEntry Entry;
		int64 Size = -1;
		FDateTime Modified;
		bool bValid = false;
	};
	static TMap<FString, FParsed> Parsed;

	static const FEntry* Parse(const FString& Path, const FFileStatData& Stat, TMap<FString, FParsed>& Current)
	{
		auto& File = Current.Add(Path);
		if (auto* Known = Parsed.Find(Path); Known && Known->Size == Stat.FileSize && Known->Modified == Stat.ModificationTime) File = MoveTemp(*Known);
		else
		{
			File.Size = Stat.FileSize;
			File.Modified = Stat.ModificationTime;
			File.bValid = FFileHelper::LoadFileToString(File.Entry.Json, *Path) && DescribeContract(File.Entry.Json, File.Entry.Shape);
		}
		return File.bValid ? &File.Entry : nullptr;
	}

	bool Discover(TArray<FEntry>& Out, FString& Error)
	{
		Error.Reset();
		Out.Reset();
		TArray<FString> Folders;
		if (Directories) Folders = Directories();
		else if (GConfig)
			GConfig->GetArray(TEXT("/Script/ExtendedSQLEditor.ESQLCookSettings"), TEXT("SourceDirectories"), Folders, GEditorIni);
		TSet<FString> Profiles;
		TArray<FEntry> Entries;
		TMap<FString, FParsed> Current;
		ON_SCOPE_EXIT { Parsed = MoveTemp(Current); };
		for (const FString& Directory : Folders)
		{
			const FString Base = FPaths::IsRelative(Directory) ? FPaths::ProjectDir() / Directory : Directory;
			FString Text, Profile;
			FEFJsonObject Config;
			if (!FFileHelper::LoadFileToString(Text, *(Base / TEXT("profile.json"))) ||
				!UEFJsonLibrary::ParseJsonObject(Text, Config) || !Config.IsValid() ||
				!Config.Object->TryGetStringField(TEXT("id"), Profile) || !Format::ValidName(Profile) || Profiles.Contains(Profile))
			{
				Error = TEXT("Invalid or duplicate SQL profile in ") + Base;
				return false;
			}
			Profiles.Add(Profile);
			TSet<FString> Seen;
			for (const FString& Folder : { FString(TEXT("queries")), FString(TEXT("commands")) })
			{
				TMap<FString, FFileStatData> Found;
				IFileManager::Get().IterateDirectoryStat(*(Base / Folder), [&Found](const TCHAR* Path, const FFileStatData& Stat)
				{
					if (!Stat.bIsDirectory) Found.Add(FPaths::GetCleanFilename(Path), Stat);
					return true;
				});
				TArray<FString> Names;
				for (const auto& File : Found)
					if (File.Key.EndsWith(TEXT(".contract.json"))) Names.Add(File.Key);
				Names.Sort();
				for (const auto& Name : Names)
				{
					const FString Stem = Name.LeftChop(14);
					const auto* Contract = Found.Contains(Stem + TEXT(".sql")) ? Parse(Base / Folder / Name, Found[Name], Current) : nullptr;
					if (!Contract || !Contract->Shape.Id.Equals(Stem) ||
						Contract->Shape.bWrite != (Folder == TEXT("commands")) || Seen.Contains(Contract->Shape.Id))
					{
						Error = TEXT("Missing SQL or invalid or duplicate contract in ") + (Base / Folder / Name);
						return false;
					}
					Seen.Add(Contract->Shape.Id);
					Entries.Add_GetRef(*Contract).Profile = Profile;
				}
			}
		}
		Out = MoveTemp(Entries);
		return true;
	}
}
