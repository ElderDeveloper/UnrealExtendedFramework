// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSetup.h"
#include "ESQLCodegen.h"
#include "ESQLCook.h"
#include "ESQLFormat.h"
#include "ESQLWorkbench.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

bool UESQLSetupLibrary::SetupSQLProject(const FString& ProfileId, FESQLSetupResult& Result, FString& Error,
	bool bDurable, bool bConfigurePackaging, bool bPreview, const FString& FirstTable, const FString& DatabaseFile)
{
	Result = {};
	Error.Reset();
	if (!ESQL::Format::ValidName(ProfileId))
	{
		Error = TEXT("Choose a profile ID starting with a lowercase letter. Use up to 64 lowercase letters, digits or underscores.");
		return false;
	}
	if (FPaths::DirectoryExists(FPaths::ProjectContentDir() / TEXT("SQL") / ProfileId))
	{
		Error = TEXT("A hand-authored SQL bundle already uses this profile ID.");
		return false;
	}
	const FString Relative = TEXT("Database/") + ProfileId;
	const FString Source = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / Relative);
	const auto* Settings = GetDefault<UESQLCookSettings>();
	for (const auto& Entry : Settings->SourceDirectories)
	{
		const FString Folder = FPaths::IsRelative(Entry) ? FPaths::ProjectDir() / Entry : Entry;
		if (FPaths::IsSamePath(Folder, Source)) continue;
		FString Json, OtherId;
		FEFJsonObject Config;
		if (FFileHelper::LoadFileToString(Json, *(Folder / TEXT("profile.json"))) &&
			UEFJsonLibrary::ParseJsonObject(Json, Config) && Config.IsValid() &&
			Config.Object->TryGetStringField(TEXT("id"), OtherId) && OtherId == ProfileId)
		{
			Error = TEXT("Another registered project uses that profile ID.");
			return false;
		}
	}
	const auto Request = MakeShared<FJsonObject>();
	Request->SetStringField(TEXT("profile"), ProfileId);
	Request->SetBoolField(TEXT("durable"), bDurable);
	Request->SetBoolField(TEXT("preview"), bPreview);
	if (!FirstTable.IsEmpty()) Request->SetStringField(TEXT("table"), FirstTable);
	if (!DatabaseFile.IsEmpty()) Request->SetStringField(TEXT("database"), FPaths::ConvertRelativePathToFull(DatabaseFile));
	TSharedPtr<FJsonObject> Reply;
	if (!FESQLWorkbench::ForSource(Source).Run(DatabaseFile.IsEmpty() ? TEXT("setup_project") : TEXT("project_from_db"), Request, Reply, Error)) return false;
	Reply->TryGetStringArrayField(TEXT("notes"), Result.Notes);
	Result.SourceDirectory = Source;
	Reply->TryGetStringArrayField(TEXT("files"), Result.Files);
	Reply->TryGetBoolField(TEXT("existing"), Result.bExisting);
	Result.Instructions = bDurable ? TEXT("Open SQL Durable Profile with slot main and profile ") :
		TEXT("Open SQL Memory Profile with profile ");
	Result.Instructions += ProfileId + TEXT(".");
	if (FirstTable.IsEmpty() && DatabaseFile.IsEmpty())
		Result.Instructions += TEXT(" Run read_counter or increment_counter with the text input id set to example.");
	if (!bConfigurePackaging)
	{
		Result.Instructions = TEXT("Register this folder in Extended SQL Cooking and run Configure SQL Catalog Staging before play. ") +
			Result.Instructions;
		return true;
	}
	if (bPreview) return true;
	TArray<FString> Notes;
	if (!UESQLCookLibrary::AddSQLProject(Source, Notes, Error))
	{
		Error += TEXT(" Source saved in ") + Source + TEXT(". Correct the issue and repeat setup with the same options.");
		return false;
	}
	Result.bConfigured = true;
	UESQLCodegen::RefreshSQLNodes();
	return true;
}
