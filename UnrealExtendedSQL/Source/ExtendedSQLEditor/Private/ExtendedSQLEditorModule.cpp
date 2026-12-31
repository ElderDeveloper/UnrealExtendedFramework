// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFFoundationVersion.h"
#include "ESQLCook.h"
#include "ESQLCodegen.h"
#include "ESQLFormat.h"
#include "ESQLWorkbenchTab.h"
#include "K2Node_ESQLContract.h"
#include "ESQLProperties.h"
#include "ESQLReleaseReview.h"
#include "ESQLToolHost.h"
#include "Framework/Docking/TabManager.h"
#include "GameDelegates.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Window/ESQLWindow.h"
#include "EFEditorMenu.h"
#include "ToolMenu.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
#include "Assets/EFAssetAuditSources.h"
#endif

EF_REQUIRE_FOUNDATION_VERSION(1, 6, "UnrealExtendedSQL");
DEFINE_LOG_CATEGORY_STATIC(LogESQLCook, Log, All);

namespace ESQL::WorkbenchTab
{
	static const FName Id(TEXT("ExtendedSQLWorkbench"));
	// Only set for the duration of TryInvokeTab. Ordinary opens still restore the last project.
	static FString InitialSource;

	static bool Resolve(const FString& ProfileId, const TArray<FString>& Sources, FString& Source, FText& Error)
	{
		Source.Reset();
		Error = FText::GetEmpty();
		if (!Format::ValidName(ProfileId))
		{
			Error = NSLOCTEXT("ExtendedSQL", "BadWorkbenchId", "Choose a SQL profile ID, using lowercase letters, digits and underscores.");
			return false;
		}
		for (const FString& Entry : Sources)
		{
			if (Entry.IsEmpty()) continue;
			const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::IsRelative(Entry) ? FPaths::ProjectDir() / Entry : Entry);
			FString Json, Name;
			FEFJsonObject Profile;
			if (!FFileHelper::LoadFileToString(Json, *(Folder / TEXT("profile.json"))) ||
				!UEFJsonLibrary::ParseJsonObject(Json, Profile) || !Profile.IsValid() ||
				!Profile.Object->TryGetStringField(TEXT("id"), Name) || !Name.Equals(ProfileId, ESearchCase::CaseSensitive)) continue;
			if (!Source.IsEmpty() && !FPaths::IsSamePath(Folder, Source))
			{
				Source.Reset();
				Error = FText::Format(NSLOCTEXT("ExtendedSQL", "DuplicateWorkbenchId", "More than one SQL project uses the ID '{0}'. Check Source Directories in Extended SQL Cooking."), FText::FromString(ProfileId));
				return false;
			}
			Source = Folder;
		}
		if (!Source.IsEmpty()) return true;
		Error = FText::Format(NSLOCTEXT("ExtendedSQL", "MissingWorkbenchId", "No project in Extended SQL Cooking's Source Directories declares '{0}' in profile.json."), FText::FromString(ProfileId));
		return false;
	}
}

bool ESQL::ResolveWorkbenchProfile(const FString& ProfileId, FString& Source, FText& Error)
{
	return WorkbenchTab::Resolve(ProfileId, GetDefault<UESQLCookSettings>()->SourceDirectories, Source, Error);
}

bool ESQL::OpenWorkbenchProfile(const FString& ProfileId, FText& Error)
{
	FString Source;
	if (!ResolveWorkbenchProfile(ProfileId, Source, Error)) return false;
	TGuardValue<FString> Requested(WorkbenchTab::InitialSource, Source);
	const auto Tab = FGlobalTabmanager::Get()->TryInvokeTab(FTabId(WorkbenchTab::Id));
	const auto Open = Tab ? Window::WindowOf(Tab->GetContent()) : nullptr;
	if (!Open)
	{
		Error = NSLOCTEXT("ExtendedSQL", "NoWorkbenchTab", "The SQL Workbench is unavailable.");
		return false;
	}
	if (Open->GetGuest())
	{
		Error = NSLOCTEXT("ExtendedSQL", "CloseWorkbenchFile", "Close the SQLite file in the SQL Workbench before switching projects.");
		return false;
	}
	if (FPaths::IsSamePath(Open->Bench.GetSourceDirectory(), Source)) return true;
	if (Open->IsBusy() || Open->HasModal())
	{
		Error = NSLOCTEXT("ExtendedSQL", "BusyWorkbench", "Finish the current SQL Workbench operation before switching projects.");
		return false;
	}
	// Other screens can have their own pending input. Keep the native openDb prompt for the
	// active screen and never discard edits in a query hidden behind it.
	if (Open->Tab != TEXT("query") && !Open->Queries.Pending().IsEmpty())
	{
		Error = NSLOCTEXT("ExtendedSQL", "PendingWorkbenchQueries", "Save or discard your pending query edits in the SQL Workbench before switching projects.");
		return false;
	}
	if (!Open->IsOpen() || Open->Screen()->CanLeave(TEXT("openDb:") + ProfileId)) Open->OpenProject(Source);
	return true;
}

class FExtendedSQLEditorModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		ESQL::Bindings::SetDirectorySource([]{ return GetDefault<UESQLCookSettings>()->SourceDirectories; });
		CookHandle = FGameDelegates::Get().GetModifyCookDelegate().AddStatic(&FExtendedSQLEditorModule::AddPackages);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
		AuditHandle = EFAssetAudit::OnGatherSources().AddStatic(&FExtendedSQLEditorModule::GatherAuditSources);
#endif
		if (IsRunningCommandlet()) return;
		StartupHandle = FCoreDelegates::OnFEngineLoopInitComplete.AddStatic(&FExtendedSQLEditorModule::RefreshCatalogs);
		ESQL::RegisterProperties();
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(ESQL::WorkbenchTab::Id,
			FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
			{
				ESQL::Window::FOptions Options;
				Options.bRemember = true;
				if (!ESQL::WorkbenchTab::InitialSource.IsEmpty())
					Options.Bench = FESQLWorkbench::ForSource(ESQL::WorkbenchTab::InitialSource);
				const auto Content = ESQL::Window::MakeWindow(Options);
				return SNew(SDockTab).TabRole(ETabRole::NomadTab).OnCanCloseTab_Lambda([Content] { return ESQL::Window::CanClose(Content); })[Content];
			}))
			.SetDisplayName(NSLOCTEXT("ExtendedSQL", "Workbench", "Extended SQL"))
			.SetTooltipText(NSLOCTEXT("ExtendedSQL", "WorkbenchTip", "Edit the tables, rows and queries of a SQL project."))
			.SetMenuType(ETabSpawnerMenuType::Hidden);

		FEFEditorMenu::Register(this, TEXT("SQL"), NSLOCTEXT("ExtendedSQL", "Menu", "SQL"),
			NSLOCTEXT("ExtendedSQL", "MenuTip", "Open SQL authoring tools."),
			FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
			{
				FEFEditorMenu::AddTab(Menu->AddSection(TEXT("Tools")), ESQL::WorkbenchTab::Id,
					NSLOCTEXT("ExtendedSQL", "OpenWorkbench", "SQL Workbench"));
			}));
	}

	virtual void ShutdownModule() override
	{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
		EFAssetAudit::OnGatherSources().Remove(AuditHandle);
#endif
		FEFEditorMenu::Unregister(this);
		ESQL::FToolHost::Get().Stop();
		ESQL::Bindings::SetDirectorySource({});
		FGameDelegates::Get().GetModifyCookDelegate().Remove(CookHandle);
		FCoreDelegates::OnFEngineLoopInitComplete.Remove(StartupHandle);
		UESQLReleaseLibrary::EndMonitoring();
		if (IsRunningCommandlet()) return;
		if (auto Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(ESQL::WorkbenchTab::Id))) Tab->RequestCloseTab();
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(ESQL::WorkbenchTab::Id);
		ESQL::UnregisterProperties();
	}

private:
	FDelegateHandle CookHandle;
	FDelegateHandle StartupHandle;

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
	FDelegateHandle AuditHandle;

	// Invoked only by an explicit source scan. Even when automatic builds are enabled, inspect the
	// published inputs in a temporary workspace without staging or touching the cooker lists.
	static void GatherAuditSources(EFAssetAudit::FSources& Sources)
	{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 14)
		Sources.Active.Add(TEXT("SQL"));
#endif
		const UESQLCookSettings* Settings = GetDefault<UESQLCookSettings>();
		if (Settings->SourceDirectories.IsEmpty())
		{
			Sources.Gaps.Add(TEXT("SQL has no source profiles configured in Extended SQL Cooking."));
			return;
		}

		TArray<FName> Packages;
		TArray<FString> Notes;
		FString Error;
		if (!UESQLCookLibrary::ValidateCookProfiles(Packages, Notes, Error))
		{
			Sources.Gaps.Add(TEXT("SQL catalog validation failed. No SQL roots were added. ") + Error.Left(512));
			return;
		}
		for (FName Package : Packages) Sources.Add(Package, TEXT("SQL"));
		Sources.Notes.Add(FString::Printf(TEXT("SQL validated %d configured profiles and found %d packages. Runtime-generated paths and unpublished edits are outside this scan."),
			Settings->SourceDirectories.Num(), Packages.Num()));
		if (Settings->bScanText)
		{
			Sources.Notes.Add(FString::Printf(TEXT("SQL found %d references outside declared asset and class columns. Text and JSON matches are hints for existing packages only."), Notes.Num()));
		}
		else
		{
			Sources.Gaps.Add(TEXT("SQL Scan Text is disabled. Only declared asset and class columns were checked."));
		}
	}
#endif

	static void RefreshCatalogs()
	{
		if (!GIsEditor) return;
		if (GetDefault<UESQLCookSettings>()->bBuildCatalogs) GenerateCatalogs();
		UESQLReleaseLibrary::BeginMonitoring();
		UESQLCodegen::RefreshSQLNodes();
	}

	static void GenerateCatalogs()
	{
		TArray<FName> Packages;
		TArray<FString> Notes;
		FString Error;
		if (!UESQLCookLibrary::BuildSQLCatalogs(Packages, Notes, Error))
			UE_LOG(LogESQLCook, Error, TEXT("SQL catalog refresh failed. %s"), *Error);
		for (const FString& Note : Notes) UE_LOG(LogESQLCook, Display, TEXT("%s"), *Note);
	}

	static void AddPackages(TConstArrayView<const ITargetPlatform*>, TArray<FName>& Packages, TArray<FName>& NeverCook)
	{
		if (GetDefault<UESQLCookSettings>()->SourceDirectories.IsEmpty()) return;
		TArray<FName> Found;
		TArray<FString> Notes;
		FString Error;
		const bool bValid = GetDefault<UESQLCookSettings>()->bBuildCatalogs
			? UESQLCookLibrary::BuildSQLCatalogs(Found, Notes, Error, true)
			: UESQLCookLibrary::ValidateCookProfiles(Found, Notes, Error);
		if (!bValid)
		{
			UE_LOG(LogESQLCook, Error, TEXT("SQL cook validation failed. %s"), *Error);
			return;
		}
		for (const FString& Note : Notes) UE_LOG(LogESQLCook, Display, TEXT("%s"), *Note);
		TArray<FString> UsageErrors, UsageNotes;
		const bool bBindingsValid = UESQLCodegen::ValidateSQLUsage(UsageErrors, UsageNotes, false);
		for (const FString& Issue : UsageErrors) UE_LOG(LogESQLCook, Error, TEXT("SQL binding validation failed. %s"), *Issue);
		for (const FString& Note : UsageNotes) UE_LOG(LogESQLCook, Display, TEXT("%s"), *Note);
		if (!bBindingsValid) return;
		const TSet<FName> Excluded(NeverCook);
		const TSet<FName> Existing(Packages);
		for (FName Package : Found)
		{
			if (Excluded.Contains(Package))
			{
				UE_LOG(LogESQLCook, Error, TEXT("SQL references a package marked NeverCook. %s"), *Package.ToString());
				return;
			}
		}
		const int32 Before = Packages.Num();
		for (FName Package : Found)
			if (!Existing.Contains(Package)) Packages.Add(Package);
		UE_LOG(LogESQLCook, Display, TEXT("Added %d of %d SQL asset packages to the cook."), Packages.Num() - Before, Found.Num());
	}
};

IMPLEMENT_MODULE(FExtendedSQLEditorModule, ExtendedSQLEditor)

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWorkbenchProfileTest, "UnrealExtendedSQL.Editor.WorkbenchProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWorkbenchProfileTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Profile-") + FGuid::NewGuid().ToString());
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Root) || !Files.MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Root, false, true); };
	const TArray<FString> Folders = {Root / TEXT("example"), Root / TEXT("different_folder")};
	for (const FString& Folder : Folders) if (!Files.MakeDirectory(*Folder)) return false;
	const FString First = Folders[0] / TEXT("profile.json");
	const FString Selected = TEXT(R"({"format":1,"id":"example"})");
	if (!FFileHelper::SaveStringToFile(TEXT(R"({"format":1,"id":"other"})"), *First) ||
		!FFileHelper::SaveStringToFile(Selected, *(Folders[1] / TEXT("profile.json")))) return false;

	FText Error;
	FString Source;
	using ESQL::WorkbenchTab::Resolve;
	TestTrue(TEXT("Select by profile id, independent of folder name"), Resolve(TEXT("example"), Folders, Source, Error) &&
		FPaths::IsSamePath(Source, Folders[1]) && Error.IsEmpty());
	TestFalse(TEXT("A folder name is not a profile id"), Resolve(TEXT("different_folder"), Folders, Source, Error));
	TestTrue(TEXT("Missing profile reports the problem and clears the selection"), !Error.IsEmpty() && Source.IsEmpty());
	TestFalse(TEXT("Reject paths"), Resolve(TEXT("../example"), Folders, Source, Error));
	if (!FFileHelper::SaveStringToFile(TEXT(R"({"format":1,"id":"Example"})"), *First)) return false;
	TestTrue(TEXT("Ignore invalid mixed-case IDs"), Resolve(TEXT("example"), Folders, Source, Error) &&
		FPaths::IsSamePath(Source, Folders[1]));
	if (!FFileHelper::SaveStringToFile(Selected, *First)) return false;
	TestFalse(TEXT("Duplicate id cannot open an arbitrary project"), Resolve(TEXT("example"), Folders, Source, Error));
	TestTrue(TEXT("No selection on ambiguity"), !Error.IsEmpty() && Source.IsEmpty());
	return true;
}
#endif
