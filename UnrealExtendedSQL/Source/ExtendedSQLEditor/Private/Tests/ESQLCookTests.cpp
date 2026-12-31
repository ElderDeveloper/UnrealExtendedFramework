// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCook.h"
#include "ESQLSetup.h"
#include "ESQLWorkbench.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
#include "Assets/EFAssetAuditSources.h"
#endif
#include "ESQLSubsystem.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/Class.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLCookTest, "UnrealExtendedSQL.Editor.CookPackages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLCookTest::RunTest(const FString& Parameters)
{
	const FString Source = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-CookTest-") + FGuid::NewGuid().ToString());
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Source) || !Files.MakeDirectory(*Source)) return false;
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Source, false, true); };
	for (const TCHAR* Directory : { TEXT("schema"), TEXT("rows"), TEXT("columns") })
		if (!Files.MakeDirectory(*(Source / Directory))) return false;
	const auto Save = [&Source](const TCHAR* Relative, const FString& Text)
	{
		return FFileHelper::SaveStringToFile(Text, *(Source / Relative), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	if (!Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"cook_fixture","databases":{"catalog":{"storage":"image","tables":["objects"]}}})")) ||
		!Save(TEXT("schema/objects.sql"), TEXT("CREATE TABLE objects(id INTEGER PRIMARY KEY,mesh TEXT,actor TEXT,data TEXT,note TEXT) STRICT;\n")) ||
		!Save(TEXT("columns/objects.json"), TEXT(R"({"columns":{"mesh":{"type":"asset","class":"/Script/Engine.StaticMesh"},"actor":{"type":"class","base":"/Script/Engine.Actor"},"data":{"type":"json"}}})")))
		return false;

	// Put the only declared asset on the second workbench page.
	FString Rows;
	for (int32 I = 0; I < 100; ++I)
		Rows += FString::Printf(TEXT("INSERT INTO objects VALUES(%d,NULL,NULL,NULL,NULL);\n"), I);
	Rows += TEXT("INSERT INTO objects VALUES(100,'/Engine/BasicShapes/Cube.Cube','/Script/Engine.Actor',")
		TEXT(R"('{"nested":["\/Engine\/BasicShapes\/Sphere.Sphere"]}','/Engine/BasicShapes/Plane /Engine/BasicShapes/Plane 1/2 /Script/Engine.Actor /Game/ESQLMissing');)")
		TEXT("\n");
	if (!Save(TEXT("rows/objects.rows.sql"), Rows)) return false;

	TArray<FName> Packages;
	TArray<FString> Notes;
	FString Error;
	if (!UESQLCookLibrary::DiscoverCookPackages(Source, Packages, Notes, Error, false))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("Typed asset only, no native package"),
		Packages.Num() == 1 && Packages.Contains(FName(TEXT("/Engine/BasicShapes/Cube"))) && Notes.IsEmpty());
	auto* Settings = GetMutableDefault<UESQLCookSettings>();
	TGuardValue<TArray<FString>> RestoreDirectories(Settings->SourceDirectories, TArray<FString>{Source});
	TGuardValue<bool> RestoreScan(Settings->bScanText, true);
	if (!UESQLCookLibrary::ValidateCookProfiles(Packages, Notes, Error))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("Text and escaped JSON add each existing package once"), Packages.Num() == 3 &&
		Packages.Contains(FName(TEXT("/Engine/BasicShapes/Plane"))) &&
		Packages.Contains(FName(TEXT("/Engine/BasicShapes/Sphere"))) && Notes.Num() == 2);
	const UFunction* Preview = UESQLCookLibrary::StaticClass()->FindFunctionByName(
		GET_FUNCTION_NAME_CHECKED(UESQLCookLibrary, ValidateCookProfiles));
	TestTrue(TEXT("Blueprint callable preview"), Preview && Preview->HasAnyFunctionFlags(FUNC_BlueprintCallable));

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
	// Check SQL attribution specifically. Other installed providers may have roots of their own.
	const auto Gather = []()
	{
		EFAssetAudit::FSources Sources;
		EFAssetAudit::OnGatherSources().Broadcast(Sources);
		return Sources;
	};
	const auto HasSQLRoot = [](const EFAssetAudit::FSources& Sources, const TCHAR* Package)
	{
		return Sources.Roots.FindRef(FName(Package)).Contains(TEXT("SQL"));
	};
	const auto HasSQLGap = [](const EFAssetAudit::FSources& Sources)
	{
		return Sources.Gaps.ContainsByPredicate([](const FString& Gap) { return Gap.StartsWith(TEXT("SQL ")); });
	};
	{
		const auto Audit = Gather();
		TestTrue(TEXT("Audit includes SQL metadata and literal JSON references"),
			HasSQLRoot(Audit, TEXT("/Engine/BasicShapes/Cube")) && HasSQLRoot(Audit, TEXT("/Engine/BasicShapes/Sphere")));
		TestFalse(TEXT("Configured fixture scanned"), HasSQLGap(Audit));
	}
	{
		TGuardValue<bool> DisableText(Settings->bScanText, false);
		const auto Audit = Gather();
		TestTrue(TEXT("Metadata-only audit reports limited coverage"), HasSQLGap(Audit) &&
			HasSQLRoot(Audit, TEXT("/Engine/BasicShapes/Cube")) && !HasSQLRoot(Audit, TEXT("/Engine/BasicShapes/Sphere")));
	}
	{
		TGuardValue<TArray<FString>> NoProfiles(Settings->SourceDirectories, TArray<FString>{});
		const auto Empty = Gather();
		TestTrue(TEXT("Empty profile list is a gap"), HasSQLGap(Empty));
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 14)
		TestTrue(TEXT("An empty scan still identifies the SQL provider"), Empty.Active.Contains(TEXT("SQL")));
#endif
	}
#endif

	Rows.ReplaceInline(TEXT("/Engine/BasicShapes/Cube.Cube"), TEXT("/Game/ESQLMissing.ESQLMissing"));
	if (!Save(TEXT("rows/objects.rows.sql"), Rows)) return false;
	TestFalse(TEXT("Fresh profile catches missing declared path"), UESQLCookLibrary::ValidateCookProfiles(Packages, Notes, Error));
	TestTrue(TEXT("Failed discovery gives field and key without partial results"),
		Error.Contains(TEXT("objects.mesh")) && Error.Contains(TEXT("100")) && Packages.IsEmpty() && Notes.IsEmpty());
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
	const auto Invalid = Gather();
	TestTrue(TEXT("Failed catalog yields a gap without partial SQL roots"),
		HasSQLGap(Invalid) && !HasSQLRoot(Invalid, TEXT("/Engine/BasicShapes/Sphere")));
#endif
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLSetupTest, "UnrealExtendedSQL.Editor.ProjectSetup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLSetupTest::RunTest(const FString&)
{
	const FString Id = TEXT("setup_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
	FESQLSetupResult Result;
	FString Error;
	if (!UESQLSetupLibrary::SetupSQLProject(Id, Result, Error))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("Preview confirms files without writes"), Result.Files.Num() == 3 &&
		Result.Files.Contains(TEXT("schema/entry.generated.sql")) && !Result.bConfigured &&
		!FPaths::DirectoryExists(Result.SourceDirectory));
	TestFalse(TEXT("Profile path refused"), UESQLSetupLibrary::SetupSQLProject(TEXT("../bad"), Result, Error));
	const auto* Function = UESQLSetupLibrary::StaticClass()->FindFunctionByName(
		GET_FUNCTION_NAME_CHECKED(UESQLSetupLibrary, SetupSQLProject));
	TestTrue(TEXT("Editor utility action"), Function && Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-SetupTest-") + FGuid::NewGuid().ToString());
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Root) || !Files.MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Root, false, true); };
	const FString Source = Root / TEXT("Database") / Id;
	FESQLWorkbench Workbench(Source, Root / TEXT("Saved"));
	auto Request = MakeShared<FJsonObject>();
	Request->SetStringField(TEXT("profile"), Id);
	Request->SetBoolField(TEXT("durable"), true);
	Request->SetBoolField(TEXT("preview"), false);
	TSharedPtr<FJsonObject> Reply;
	TArray<FName> Packages;
	TArray<FString> Notes;
	if (!Workbench.Run(TEXT("setup_project"), Request, Reply, Error) ||
		!UESQLCookLibrary::DiscoverCookPackages(Source, Packages, Notes, Error))
	{
		AddError(Error);
		return false;
	}
	Request->SetStringField(TEXT("source_revision"), Reply->GetStringField(TEXT("source_revision")));
	Request->SetStringField(TEXT("content"), Root / TEXT("Content"));
	if (!Workbench.Run(TEXT("stage_catalog"), Request, Reply, Error))
	{
		AddError(Error);
		return false;
	}
	const FString Folder = Reply->GetStringField(TEXT("directory"));
	const FString Generation = Reply->GetStringField(TEXT("generation"));
	TestTrue(TEXT("Complete bundle"), FPaths::FileExists(Folder / TEXT("Manifest.json")) &&
		FPaths::FileExists(Folder / Generation / TEXT("Catalog.db")) &&
		FPaths::FileExists(Folder / Generation / TEXT("contracts.txt")) &&
		!FPaths::FileExists(Folder / Generation / TEXT("binding_000.contract.json")));

	EFTest::FScopedGameInstance Game;
	auto* SQL = Game.GetSubsystem<UESQLSubsystem>();
	if (!TestNotNull(TEXT("SQL subsystem"), SQL)) return false;
	const auto Open = [&]() { return SQL->OpenBundle(Id, TEXT("main"), true, FPaths::GetPath(Folder), Root / TEXT("Slots")); };
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const auto Opened = Open();
		if (!TestTrue(TEXT("Open generated profile. ") + Opened.Message, Opened.IsSuccess())) return false;
		const auto Session = SQL->FindSession(Id);
		if (!Session) return false;
		TestTrue(TEXT("The empty profile has a catalog"), Session->HasCatalog());
		if (!SQL->CloseProfile(Id, Error)) return false;
	}
	const FString Invalid = FString::Printf(TEXT(R"({"id":"%s","generation":"../outside"})"), *Id);
	if (!FFileHelper::SaveStringToFile(Invalid, *(Folder / TEXT("Manifest.json")))) return false;
	TestFalse(TEXT("Reject invalid generation paths"), Open().IsSuccess());
	return !HasAnyErrors();
}

#endif
