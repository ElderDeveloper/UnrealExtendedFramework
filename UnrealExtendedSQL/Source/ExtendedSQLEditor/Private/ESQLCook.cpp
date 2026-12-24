// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCook.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "ESQLProperties.h"
#include "ESQLFormat.h"
#include "Settings/ProjectPackagingSettings.h"
#include "ESQLWorkbench.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"

namespace ESQL::Cook
{
	struct FBuildJob
	{
		FString Source;
		FString Revision;
		FString Folder;
	};

	static bool IsStaged(const FString& Folder)
	{
		return GetDefault<UProjectPackagingSettings>()->DirectoriesToAlwaysStageAsUFS.ContainsByPredicate(
			[&Folder](const FDirectoryPath& Entry) { return FPaths::IsSamePath(Folder, Entry.Path); });
	}

	// Treat undeclared text as a hint only. Validate names against mounted roots
	// and disk, including plugin mounts. A native class has no asset to cook.
	static void InspectText(const FString& Column, const FString& Text, TMap<FString, TSet<FString>>& Locations)
	{
		FString Decoded;
		FEFJsonValue Parsed;
		if (Text.Contains(TEXT("\\")) && UEFJsonLibrary::ParseJsonValue(Text, Parsed))
			Decoded = UEFJsonLibrary::JsonValueToString(Parsed);
		const FString& Value = Decoded.IsEmpty() ? Text : Decoded;
		const auto InPath = [](TCHAR Ch)
		{
			return FCString::Strchr(INVALID_LONGPACKAGE_CHARACTERS TEXT("()[]{};="), Ch) == nullptr;
		};
		int32 Start = 0;
		while (Start < Value.Len())
		{
			if (Value[Start] != TEXT('/') || (Start > 0 && InPath(Value[Start - 1])))
			{
				++Start;
				continue;
			}
			int32 End = Start + 1;
			while (End < Value.Len() && InPath(Value[End])) ++End;
			const FString Path = Value.Mid(Start, End - Start);
			if (FPackageName::IsValidLongPackageName(Path, true) && !FPackageName::IsScriptPackage(Path))
				Locations.FindOrAdd(Path).Add(Column);
			Start = End;
		}
	}
}

static bool InspectSQLProfile(const FString& SourceDirectory, TArray<FName>& Packages,
	TArray<FString>& Notes, FString& Error, bool bScanText, ESQL::Cook::FBuildJob* Job)
{
	Packages.Reset();
	Notes.Reset();
	Error.Reset();
	const FString Source = FPaths::IsRelative(SourceDirectory) ? FPaths::ProjectDir() / SourceDirectory : SourceDirectory;
	if (SourceDirectory.IsEmpty() || !FPaths::FileExists(Source / TEXT("profile.json")))
	{
		Error = TEXT("Expected a SQL source directory containing profile.json.");
		return false;
	}

	// A clean private workspace sees exactly the authored SQL files, never
	// someone's unpublished edits. The complete candidate includes every page.
	const FString Work = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Cook-") + FGuid::NewGuid().ToString());
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Work) || !Files.MakeDirectory(*Work))
	{
		Error = TEXT("Could not create a temporary SQL cook workspace.");
		return false;
	}
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Work, false, true); };
	const FESQLWorkbench Bench(Source, Work);
	const auto Request = MakeShared<FJsonObject>();
	Request->SetBoolField(TEXT("include_candidate"), true);
	TSharedPtr<FJsonObject> Candidate;
	if (!Bench.Run(TEXT("init"), Request, Candidate, Error)) return false;
	if (Job)
	{
		const FString Id = Candidate->GetStringField(TEXT("profile"));
		if (!ESQL::Format::ValidName(Id) || !Candidate->TryGetStringField(TEXT("source_revision"), Job->Revision))
		{
			Error = TEXT("Missing catalog profile or revision.");
			return false;
		}
		Job->Source = Source;
		Job->Folder = TEXT("ExtendedSQLGenerated/") + Id;
	}

	auto& Registry = IAssetRegistry::GetChecked();
	if (!Registry.IsSearchAllAssets()) Registry.SearchAllAssets(true);
	else Registry.WaitForCompletion();
	TSet<FName> Collected;
	TMap<FString, TSet<FString>> Locations;
	TFunction<void(const FString&, const FString&)> Inspect;
	if (bScanText)
	{
		Inspect = [&Locations](const FString& Column, const FString& Text)
		{
			ESQL::Cook::InspectText(Column, Text, Locations);
		};
	}
	if (!ESQL::ValidateProperties(Bench, Error, &Collected, Candidate.Get(), MoveTemp(Inspect))) return false;
	for (FName Package : Collected)
	{
		if (!FPackageName::DoesPackageExist(Package.ToString()))
		{
			Error = TEXT("Save the SQL asset package before cooking: ") + Package.ToString();
			return false;
		}
	}
	for (const auto& Pair : Locations)
	{
		if (!FPackageName::DoesPackageExist(Pair.Key)) continue;
		Collected.Add(FName(*Pair.Key));
		for (const FString& Column : Pair.Value)
			Notes.Add(Column + TEXT(" references ") + Pair.Key + TEXT(" outside an asset or class column."));
	}
	Packages = Collected.Array();
	Packages.Sort(FNameLexicalLess());
	Notes.Sort();
	return true;
}

bool UESQLCookLibrary::DiscoverCookPackages(const FString& SourceDirectory, TArray<FName>& Packages,
	TArray<FString>& Notes, FString& Error, bool bScanText)
{
	return InspectSQLProfile(SourceDirectory, Packages, Notes, Error, bScanText, nullptr);
}

namespace ESQL::Cook
{
	static FString Absolute(const FString& Folder)
	{
		FString Path = FPaths::ConvertRelativePathToFull(FPaths::IsRelative(Folder) ? FPaths::ProjectDir() / Folder : Folder);
		FPaths::NormalizeDirectoryName(Path);
		return Path;
	}

	static bool IsListed(const FString& Source)
	{
		return GetDefault<UESQLCookSettings>()->SourceDirectories.ContainsByPredicate(
			[&Source](const FString& Entry) { return FPaths::IsSamePath(Absolute(Entry), Absolute(Source)); });
	}

	static bool Stage(const FBuildJob& Job, TArray<FString>& Notes, FString& Error)
	{
		const auto Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("content"), FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()));
		Request->SetStringField(TEXT("source_revision"), Job.Revision);
		TSharedPtr<FJsonObject> Result;
		if (!FESQLWorkbench(Job.Source).Run(TEXT("stage_catalog"), Request, Result, Error)) return false;
		Notes.Add(Job.Folder + (Result->GetBoolField(TEXT("changed")) ? TEXT(" rebuilt") : TEXT(" current")));
		return true;
	}
}

static bool ProcessSQLProfiles(TArray<FName>& Packages, TArray<FString>& Notes, FString& Error,
	TArray<ESQL::Cook::FBuildJob>* Jobs, bool bRequireStaging)
{
	Packages.Reset();
	Notes.Reset();
	Error.Reset();
	const auto* Settings = GetDefault<UESQLCookSettings>();
	TSet<FName> Collected;
	TArray<FString> Results;
	for (const FString& Source : Settings->SourceDirectories)
	{
		TArray<FName> Found;
		TArray<FString> Details;
		ESQL::Cook::FBuildJob Job;
		if (!InspectSQLProfile(Source, Found, Details, Error, Settings->bScanText, Jobs ? &Job : nullptr))
		{
			Error = Source + TEXT(" - ") + Error;
			return false;
		}
		if (Jobs)
		{
			if (Jobs->ContainsByPredicate([&](const auto& Item) { return Item.Folder == Job.Folder; }))
			{
				Error = TEXT("Duplicate SQL catalog output ") + Job.Folder;
				return false;
			}
			if (bRequireStaging && !ESQL::Cook::IsStaged(Job.Folder))
			{
				Error = TEXT("Run Configure SQL Catalog Staging before packaging ") + Job.Folder;
				return false;
			}
			Jobs->Add(MoveTemp(Job));
		}
		Collected.Append(Found);
		for (const FString& Note : Details) Results.Add(Source + TEXT(" - ") + Note);
	}
	if (Jobs)
	{
		for (const auto& Job : *Jobs)
			if (!ESQL::Cook::Stage(Job, Results, Error)) return false;
	}
	Packages = Collected.Array();
	Packages.Sort(FNameLexicalLess());
	Notes = MoveTemp(Results);
	return true;
}

bool UESQLCookLibrary::ValidateCookProfiles(TArray<FName>& Packages, TArray<FString>& Notes, FString& Error)
{
	return ProcessSQLProfiles(Packages, Notes, Error, nullptr, false);
}

bool UESQLCookLibrary::BuildSQLCatalogs(TArray<FName>& Packages, TArray<FString>& Notes, FString& Error, bool bRequireStaging)
{
	TArray<ESQL::Cook::FBuildJob> Jobs;
	return ProcessSQLProfiles(Packages, Notes, Error, &Jobs, bRequireStaging);
}

bool UESQLCookLibrary::ConfigureSQLCatalogStaging(TArray<FString>& Notes, FString& Error)
{
	TArray<FName> Packages;
	TArray<ESQL::Cook::FBuildJob> Jobs;
	if (!ProcessSQLProfiles(Packages, Notes, Error, &Jobs, false)) return false;
	if (Jobs.IsEmpty())
	{
		Error = TEXT("Configure at least one source directory in Extended SQL Cooking.");
		return false;
	}
	auto* Packaging = GetMutableDefault<UProjectPackagingSettings>();
	const int32 Previous = Packaging->DirectoriesToAlwaysStageAsUFS.Num();
	for (const auto& Job : Jobs)
		if (!ESQL::Cook::IsStaged(Job.Folder))
			Packaging->DirectoriesToAlwaysStageAsUFS.AddDefaulted_GetRef().Path = Job.Folder;
	if (Previous != Packaging->DirectoriesToAlwaysStageAsUFS.Num() && !Packaging->TryUpdateDefaultConfigFile())
	{
		Packaging->DirectoriesToAlwaysStageAsUFS.SetNum(Previous);
		Error = TEXT("Could not write packaging settings. Check out DefaultGame.ini.");
		return false;
	}
	auto* Settings = GetMutableDefault<UESQLCookSettings>();
	const bool bWasEnabled = Settings->bBuildCatalogs;
	Settings->bBuildCatalogs = true;
	if (!Settings->TryUpdateDefaultConfigFile())
	{
		Settings->bBuildCatalogs = bWasEnabled;
		Error = TEXT("UFS staging configured. Check out DefaultEditor.ini and retry to enable automatic builds.");
		return false;
	}
	return true;
}

bool UESQLCookLibrary::BuildSQLCatalog(const FString& SourceDirectory, TArray<FString>& Notes, FString& Error)
{
	TArray<FName> Packages;
	ESQL::Cook::FBuildJob Job;
	return InspectSQLProfile(SourceDirectory, Packages, Notes, Error, GetDefault<UESQLCookSettings>()->bScanText, &Job)
		&& ESQL::Cook::Stage(Job, Notes, Error);
}

bool UESQLCookLibrary::IsSQLProjectConfigured(const FString& SourceDirectory)
{
	using namespace ESQL::Cook;
	FString Text, Id;
	FEFJsonObject Profile;
	return IsListed(SourceDirectory) && FFileHelper::LoadFileToString(Text, *(Absolute(SourceDirectory) / TEXT("profile.json")))
		&& UEFJsonLibrary::ParseJsonObject(Text, Profile) && Profile.IsValid() && Profile.Object->TryGetStringField(TEXT("id"), Id)
		&& GetDefault<UESQLCookSettings>()->bBuildCatalogs && IsStaged(TEXT("ExtendedSQLGenerated/") + Id);
}

bool UESQLCookLibrary::AddSQLProject(const FString& SourceDirectory, TArray<FString>& Notes, FString& Error)
{
	using namespace ESQL::Cook;
	auto* Settings = GetMutableDefault<UESQLCookSettings>();
	const bool bAdd = !IsListed(SourceDirectory);
	FString Path = Absolute(SourceDirectory);
	const FString Home = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	if (Path.StartsWith(Home)) Path.RightChopInline(Home.Len()); // Another checkout of the project lies elsewhere.
	if (bAdd) Settings->SourceDirectories.Add(Path);
	if (ConfigureSQLCatalogStaging(Notes, Error)) return true;
	if (bAdd) Settings->SourceDirectories.Pop();
	return false;
}
