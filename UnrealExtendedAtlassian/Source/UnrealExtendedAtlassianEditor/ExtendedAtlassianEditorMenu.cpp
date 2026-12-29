// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedAtlassianEditorMenu.h"

#include "EFEditorMenu.h"
#include "ExtendedAtlassianBugReportDialog.h"
#include "ExtendedAtlassianEditorCommands.h"
#include "UnrealExtendedAtlassianEditor.h"

#include "Framework/Commands/UICommandList.h"
#include "ISettingsModule.h"
#include "LevelEditor.h"
#include "Modules/ModuleManager.h"
#include "ToolMenu.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"

#define LOCTEXT_NAMESPACE "ExtendedAtlassianEditorMenu"

void FExtendedAtlassianEditorMenu::Register()
{
	BindCommands();
	UToolMenus::RegisterStartupCallback(
		FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FExtendedAtlassianEditorMenu::BindShortcuts));
	RegisterMenus();
}

void FExtendedAtlassianEditorMenu::Unregister()
{
	UToolMenus::UnRegisterStartupCallback(this);
	FEFEditorMenu::Unregister(this);
	if (const TSharedPtr<FUICommandList> Actions = LevelActions.Pin())
	{
		Actions->UnmapAction(FExtendedAtlassianEditorCommands::Get().ReportBug);
		Actions->UnmapAction(FExtendedAtlassianEditorCommands::Get().ReportBugLegacy);
	}
	LevelActions.Reset();
	CommandList.Reset();
}

void FExtendedAtlassianEditorMenu::BindCommands()
{
	CommandList = MakeShared<FUICommandList>();
	const FExtendedAtlassianEditorCommands& Commands = FExtendedAtlassianEditorCommands::Get();

	CommandList->MapAction(
		Commands.OpenIssueBrowser,
		FExecuteAction::CreateRaw(this, &FExtendedAtlassianEditorMenu::OpenIssueBrowser));

	CommandList->MapAction(
		Commands.RefreshIssues,
		FExecuteAction::CreateRaw(this, &FExtendedAtlassianEditorMenu::RefreshIssues));

	CommandList->MapAction(
		Commands.NewIssue,
		FExecuteAction::CreateStatic(&FUnrealExtendedAtlassianEditorModule::OpenNewIssueDialog));

	CommandList->MapAction(
		Commands.ReportBug,
		FExecuteAction::CreateStatic(&SExtendedAtlassianBugReportDialog::Open));
	CommandList->MapAction(
		Commands.ReportBugLegacy,
		FExecuteAction::CreateStatic(&SExtendedAtlassianBugReportDialog::Open));

	CommandList->MapAction(
		Commands.OpenConfluenceBrowser,
		FExecuteAction::CreateRaw(this, &FExtendedAtlassianEditorMenu::OpenConfluenceBrowser));

	CommandList->MapAction(
		Commands.OpenSettings,
		FExecuteAction::CreateRaw(this, &FExtendedAtlassianEditorMenu::OpenSettings));
}

void FExtendedAtlassianEditorMenu::BindShortcuts()
{
	// Bind Report Bug into the level editor's own action list so the chord still fires while the
	// viewport (including PIE) has focus, rather than only when a menu is open.
	if (FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>(TEXT("LevelEditor")))
	{
		if (const TSharedPtr<FUICommandList> GlobalActions = LevelEditorModule->GetGlobalLevelEditorActions())
		{
			LevelActions = GlobalActions;
			GlobalActions->MapAction(
				FExtendedAtlassianEditorCommands::Get().ReportBug,
				FExecuteAction::CreateStatic(&SExtendedAtlassianBugReportDialog::Open));
			GlobalActions->MapAction(
				FExtendedAtlassianEditorCommands::Get().ReportBugLegacy,
				FExecuteAction::CreateStatic(&SExtendedAtlassianBugReportDialog::Open));
		}
	}
}

void FExtendedAtlassianEditorMenu::RegisterMenus()
{
	FEFEditorMenu::Register(this,
		TEXT("Atlassian"),
		LOCTEXT("AtlassianMenuLabel", "Atlassian"),
		LOCTEXT("AtlassianMenuTooltip", "Jira and Confluence tools."),
		FNewToolMenuDelegate::CreateLambda([this](UToolMenu* InMenu)
		{
			const FExtendedAtlassianEditorCommands& Commands = FExtendedAtlassianEditorCommands::Get();

			FToolMenuSection& Workspace = InMenu->AddSection(TEXT("Workspace"));
			FEFEditorMenu::AddTab(Workspace, ExtendedAtlassianWorkspaceTabName);

			FToolMenuSection& JiraSection = InMenu->AddSection(TEXT("Jira"), LOCTEXT("JiraSection", "Jira"));
			JiraSection.AddMenuEntryWithCommandList(Commands.ReportBug, CommandList);
			JiraSection.AddMenuEntryWithCommandList(Commands.NewIssue, CommandList);
			JiraSection.AddMenuEntryWithCommandList(Commands.OpenIssueBrowser, CommandList);
			JiraSection.AddMenuEntryWithCommandList(Commands.RefreshIssues, CommandList);

			FToolMenuSection& ConfluenceSection = InMenu->AddSection(TEXT("Confluence"), LOCTEXT("ConfluenceSection", "Confluence"));
			ConfluenceSection.AddMenuEntryWithCommandList(Commands.OpenConfluenceBrowser, CommandList);

			FToolMenuSection& Standalone = InMenu->AddSection(TEXT("Standalone"), LOCTEXT("Standalone", "Standalone Tabs"));
			FEFEditorMenu::AddTab(Standalone, ExtendedAtlassianIssueBrowserTabName,
				LOCTEXT("JiraTab", "Jira Issues (Standalone)"));
			FEFEditorMenu::AddTab(Standalone, ExtendedAtlassianConfluenceBrowserTabName,
				LOCTEXT("DocsTab", "Confluence Docs (Standalone)"));

			FToolMenuSection& ConfigSection = InMenu->AddSection(TEXT("Configuration"), LOCTEXT("ConfigSection", "Configuration"));
			ConfigSection.AddMenuEntryWithCommandList(Commands.OpenSettings, CommandList);
		}));
}

void FExtendedAtlassianEditorMenu::OpenIssueBrowser()
{
	FUnrealExtendedAtlassianEditorModule::OpenIssueBrowser();
}

void FExtendedAtlassianEditorMenu::RefreshIssues()
{
	FUnrealExtendedAtlassianEditorModule::RefreshIssueBrowser();
}

void FExtendedAtlassianEditorMenu::OpenConfluenceBrowser()
{
	FUnrealExtendedAtlassianEditorModule::OpenConfluenceBrowser();
}

void FExtendedAtlassianEditorMenu::OpenSettings()
{
	if (ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>(TEXT("Settings")))
	{
		SettingsModule->ShowViewer(TEXT("Project"), TEXT("Extended Framework"), TEXT("ExtendedAtlassian"));
	}
}

#undef LOCTEXT_NAMESPACE
