// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class FUICommandList;

/** Adds the Atlassian submenu under Extended Framework. */
class FExtendedAtlassianEditorMenu
{
public:
	void Register();
	void Unregister();

private:
	void RegisterMenus();
	void BindCommands();
	void BindShortcuts();

	void OpenIssueBrowser();
	void RefreshIssues();
	void OpenConfluenceBrowser();
	void OpenSettings();

	TSharedPtr<FUICommandList> CommandList;
	TWeakPtr<FUICommandList> LevelActions;
};
