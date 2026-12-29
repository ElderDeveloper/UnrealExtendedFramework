// Copyright Moon Punch Games. All Rights Reserved.

#include "EELocalizationWorkbenchFeature.h"

#if WITH_EDITOR

#include "Framework/Docking/TabManager.h"
#include "Styling/AppStyle.h"
#include "Internationalization/PolyglotTextData.h"
#include "Internationalization/TextLocalizationManager.h"
#include "UI/SEELocalizationWorkbenchPanel.h"
#include "UI/EELocWorkbenchCommands.h"
#include "Widgets/Docking/SDockTab.h"

#define LOCTEXT_NAMESPACE "EELocalizationWorkbenchFeature"

const FName FEELocalizationWorkbenchFeature::TabId(TEXT("ExtendedLocalizationWorkbench"));

namespace EELocWorkbenchText
{
	// Register before the tab and commands construct their FText instances. No change to game culture.
	static void RegisterEditorTranslations()
	{
		struct FTranslation { const TCHAR* Namespace; const TCHAR* Key; const TCHAR* Source; const TCHAR* Turkish; };
		static const FTranslation Table[] =
		{
#include "UI/EELocTurkish.inl"
		};
		TArray<FPolyglotTextData> Entries;
		Entries.Reserve(UE_ARRAY_COUNT(Table));
		for (const auto& Row : Table)
		{
			FPolyglotTextData& Text = Entries.AddDefaulted_GetRef();
			Text.SetCategory(ELocalizedTextSourceCategory::Editor);
			Text.SetNativeCulture(TEXT("en"));
			Text.SetIdentity(Row.Namespace, Row.Key);
			Text.SetNativeString(Row.Source);
			Text.AddLocalizedString(TEXT("tr"), Row.Turkish);
		}
		FTextLocalizationManager::Get().RegisterPolyglotTextData(Entries, true);
	}
}

void FEELocalizationWorkbenchFeature::Register()
{
	EELocWorkbenchText::RegisterEditorTranslations();
	FEELocWorkbenchCommands::Register();
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabId, FOnSpawnTab::CreateRaw(this, &FEELocalizationWorkbenchFeature::SpawnTab))
		.SetDisplayName(LOCTEXT("TabTitle", "Localization Workbench"))
		.SetTooltipText(LOCTEXT("TabTooltip", "Discover, edit, review, and validate localized text on top of the standard Unreal localization pipeline."))
		.SetMenuType(ETabSpawnerMenuType::Hidden)
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LocalizationDashboard.MenuIcon"));

	bRegistered = true;
}

void FEELocalizationWorkbenchFeature::Unregister()
{
	if (bRegistered)
	{
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabId);
		FEELocWorkbenchCommands::Unregister();
		bRegistered = false;
	}
}

TSharedRef<SDockTab> FEELocalizationWorkbenchFeature::SpawnTab(const FSpawnTabArgs& Args)
{
	const TSharedRef<SEELocalizationWorkbenchPanel> Panel = SNew(SEELocalizationWorkbenchPanel);
	const TSharedRef<SDockTab> Tab = SNew(SDockTab)
		.TabRole(NomadTab)
		.OnCanCloseTab_Lambda([Panel]() { return Panel->CanClose(); })
		[Panel];
	Tab->SetOnTabClosed(SDockTab::FOnTabClosedCallback::CreateLambda([Panel](TSharedRef<SDockTab>) { Panel->OnClosed(); }));
	return Tab;
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_EDITOR
