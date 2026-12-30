// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCheckArchiveCommandlet.h"

#include "ESQLPersistence.h"
#include "ESQLArchivePlan.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY_STATIC(LogESQLCheckArchive, Log, All);

namespace ESQL::Archive
{
	// JsonObjectConverter allows missing fields for defaults. Reject unknown fields so that
	// a typo in a project invariant or a copy rule cannot silently weaken the gate.
	static bool ValidKeys(const TSharedPtr<FJsonObject>& Object, const UStruct* Type)
	{
		if (!Object) return false;
		for (const auto& Pair : Object->Values)
		{
			const FProperty* Field = Type->FindPropertyByName(*Pair.Key);
			if (!Field || !MakeStringView(Pair.Key).Equals(Field->GetName()) || !Pair.Value || Pair.Value->IsNull()) return false;
			const auto* Array = CastField<FArrayProperty>(Field);
			const auto* Inner = Array ? CastField<FStructProperty>(Array->Inner) : nullptr;
			if (!Inner) continue;
			const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
			if (!Pair.Value->TryGetArray(Children)) return false;
			for (const auto& Child : *Children)
			{
				const TSharedPtr<FJsonObject>* Entry = nullptr;
				if (!Child || !Child->TryGetObject(Entry) || !ValidKeys(*Entry, Inner->Struct)) return false;
			}
		}
		return true;
	}

	bool ReadPlan(const FString& File, FESQLWorldPlan& Plan, bool bResolveRelativeCatalog)
	{
		Plan = {};
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (!FFileHelper::LoadFileToString(Text, *File) ||
			!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) ||
			!ValidKeys(Json, FESQLWorldPlan::StaticStruct()) ||
			!FJsonObjectConverter::JsonObjectToUStruct(Json.ToSharedRef(), &Plan) ||
			Plan.ProfileId.IsEmpty() || Plan.Releases.IsEmpty()) return false;
		if (!Plan.CatalogPath.IsEmpty() && FPaths::IsRelative(Plan.CatalogPath))
		{
			if (!bResolveRelativeCatalog) return false;
			Plan.CatalogPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Plan.CatalogPath);
		}
		return true;
	}
}

UESQLCheckArchiveCommandlet::UESQLCheckArchiveCommandlet()
{
	IsServer = false;
	IsClient = false;
	IsEditor = true;
	LogToConsole = true;
	UseCommandletResultAsExitCode = true;
}

int32 UESQLCheckArchiveCommandlet::Main(const FString& Params)
{
	FString PlanFile, Directory, Extension = TEXT("db");
	if (!FParse::Value(*Params, TEXT("-Plan="), PlanFile) || FPaths::IsRelative(PlanFile) ||
		!FParse::Value(*Params, TEXT("-Directory="), Directory) || FPaths::IsRelative(Directory))
	{
		UE_LOG(LogESQLCheckArchive, Display, TEXT("Expected -Plan=<absolute JSON file> -Directory=<absolute archive directory> [-Extension=db]"));
		return 2;
	}
	FParse::Value(*Params, TEXT("-Extension="), Extension);
	FESQLWorldPlan Plan;
	if (!ESQL::Archive::ReadPlan(PlanFile, Plan))
	{
		UE_LOG(LogESQLCheckArchive, Display, TEXT("Invalid world plan file %s"), *PlanFile);
		return 2;
	}

	TArray<FESQLSaveCheck> Checks;
	FString Error;
	const bool bPassed = UESQLPersistenceLibrary::CheckSQLSaveArchive(Plan, Directory, Checks, Error, Extension);
	for (const auto& Check : Checks)
	{
		const FESQLUpgradeReport& Report = Check.Upgrade;
		UE_LOG(LogESQLCheckArchive, Display, TEXT("%s %s (v%d to v%d, %d removed columns, %d unresolved references) %s"),
			Check.bPassed ? TEXT("PASS") : TEXT("FAIL"), *Check.File, Report.SourceVersion, Report.Version,
			Report.RemovedColumns.Num(), Report.Unresolved.Num(), *Check.Error);
		for (const auto& Copy : Report.Copies)
			UE_LOG(LogESQLCheckArchive, Display, TEXT("  v%d %s to %s copied %lld, excluded %lld"),
				Copy.Version, *Copy.SourceTable, *Copy.Table, Copy.Copied, Copy.Excluded);
	}
	if (!bPassed) UE_LOG(LogESQLCheckArchive, Display, TEXT("Archive check failed. %s"), *Error);
	return bPassed ? 0 : 1;
}

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLCheckArchiveCommandletTest, "UnrealExtendedSQL.World.ArchiveCommandlet",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLCheckArchiveCommandletTest::RunTest(const FString&)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL Archive ") + FGuid::NewGuid().ToString());
	if (IFileManager::Get().DirectoryExists(*Root) || !IFileManager::Get().MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };

	const FString File = Root / TEXT("plan.json");
	const FString Params = FString::Printf(TEXT("-Plan=\"%s\" -Directory=\"%s\""), *File, *Root);
	const FString Source = TEXT(R"({"ProfileId":"archive","Releases":[{"Version":1,"Schema":"CREATE TABLE sample(id TEXT PRIMARY KEY) STRICT;"}]})");
	if (!FFileHelper::SaveStringToFile(Source, *File)) return false;
	auto* Gate = NewObject<UESQLCheckArchiveCommandlet>();
	TestEqual(TEXT("Empty archive fails"), Gate->Main(Params), 1);
	FESQLWorldPlan Plan;
	if (!FJsonObjectConverter::JsonObjectStringToUStruct(Source, &Plan)) return false;
	FESQLUpgradeReport Report;
	if (!FESQLWorld::Prepare(Plan, {}, Root / TEXT("valid.db"), Report).IsSuccess()) return false;
	TestEqual(TEXT("Exact plan passes"), Gate->Main(Params), 0);
	Plan.ProfileId = TEXT("other");
	if (!FESQLWorld::Prepare(Plan, {}, Root / TEXT("foreign.db"), Report).IsSuccess()) return false;
	TestEqual(TEXT("Incompatible world fails"), Gate->Main(Params), 1);
	if (!FFileHelper::SaveStringToFile(Source.Replace(TEXT("\"Version\""), TEXT("\"Versoin\"")), *File)) return false;
	TestEqual(TEXT("Unknown plan fields fail"), Gate->Main(Params), 2);
	return true;
}
#endif
