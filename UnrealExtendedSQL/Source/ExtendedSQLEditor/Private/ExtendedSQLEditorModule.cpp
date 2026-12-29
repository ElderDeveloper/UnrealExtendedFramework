// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFFoundationVersion.h"
#include "ESQLCook.h"
#include "ESQLCodegen.h"
#include "K2Node_ESQLContract.h"
#include "ESQLProperties.h"
#include "ESQLReleaseReview.h"
#include "ESQLToolHost.h"
#include "Framework/Docking/TabManager.h"
#include "GameDelegates.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Window/ESQLWindow.h"
#include "EFEditorMenu.h"
#include "ToolMenu.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 6, "UnrealExtendedSQL");
DEFINE_LOG_CATEGORY_STATIC(LogESQLCook, Log, All);

class FExtendedSQLEditorModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		ESQL::Bindings::SetDirectorySource([]{ return GetDefault<UESQLCookSettings>()->SourceDirectories; });
		CookHandle = FGameDelegates::Get().GetModifyCookDelegate().AddStatic(&FExtendedSQLEditorModule::AddPackages);
		if (IsRunningCommandlet()) return;
		StartupHandle = FCoreDelegates::OnFEngineLoopInitComplete.AddStatic(&FExtendedSQLEditorModule::RefreshCatalogs);
		ESQL::RegisterProperties();
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(WorkbenchTabId,
			FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
			{
				ESQL::Window::FOptions Options;
				Options.bRemember = true;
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
				FEFEditorMenu::AddTab(Menu->AddSection(TEXT("Tools")), WorkbenchTabId,
					NSLOCTEXT("ExtendedSQL", "OpenWorkbench", "SQL Workbench"));
			}));
	}

	virtual void ShutdownModule() override
	{
		FEFEditorMenu::Unregister(this);
		ESQL::FToolHost::Get().Stop();
		ESQL::Bindings::SetDirectorySource({});
		FGameDelegates::Get().GetModifyCookDelegate().Remove(CookHandle);
		FCoreDelegates::OnFEngineLoopInitComplete.Remove(StartupHandle);
		UESQLReleaseLibrary::EndMonitoring();
		if (IsRunningCommandlet()) return;
		if (auto Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(WorkbenchTabId))) Tab->RequestCloseTab();
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(WorkbenchTabId);
		ESQL::UnregisterProperties();
	}

private:
	inline static const FName WorkbenchTabId{TEXT("ExtendedSQLWorkbench")};
	FDelegateHandle CookHandle;
	FDelegateHandle StartupHandle;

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
