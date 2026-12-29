// Copyright Moon Punch Games. All Rights Reserved.

#include "EELocalizationWorkbenchFeature.h"

#if WITH_EDITOR

#include "Framework/Docking/TabManager.h"
#include "Styling/AppStyle.h"
#include "UI/SEELocalizationWorkbenchPanel.h"
#include "Widgets/Docking/SDockTab.h"

#define LOCTEXT_NAMESPACE "EELocalizationWorkbenchFeature"

const FName FEELocalizationWorkbenchFeature::TabId(TEXT("ExtendedLocalizationWorkbench"));

void FEELocalizationWorkbenchFeature::Register(const TSharedRef<FWorkspaceItem>& InGroup)
{
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabId, FOnSpawnTab::CreateRaw(this, &FEELocalizationWorkbenchFeature::SpawnTab))
		.SetDisplayName(LOCTEXT("TabTitle", "Localization Workbench"))
		.SetTooltipText(LOCTEXT("TabTooltip", "Discover, edit, review, and validate localized text on top of the standard Unreal localization pipeline."))
		.SetGroup(InGroup)
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LocalizationDashboard.MenuIcon"));

	bRegistered = true;
}

void FEELocalizationWorkbenchFeature::Unregister()
{
	if (bRegistered)
	{
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabId);
		bRegistered = false;
	}
}

TSharedRef<SDockTab> FEELocalizationWorkbenchFeature::SpawnTab(const FSpawnTabArgs& Args)
{
	const TSharedRef<SEELocalizationWorkbenchPanel> Panel = SNew(SEELocalizationWorkbenchPanel);
	return SNew(SDockTab)
		.TabRole(NomadTab)
		.OnCanCloseTab_Lambda([Panel]() { return Panel->CanClose(); })
		[Panel];
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_EDITOR
