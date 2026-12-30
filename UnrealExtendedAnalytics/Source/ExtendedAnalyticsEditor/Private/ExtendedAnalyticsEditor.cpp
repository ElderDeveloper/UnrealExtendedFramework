// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioSettings.h"
#include "EFEditorMenu.h"
#include "SEAStudio.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Docking/TabManager.h"
#include "Modules/ModuleManager.h"
#include "Styling/AppStyle.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuSection.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "ExtendedAnalyticsEditor"

class FExtendedAnalyticsEditorModule final : public IModuleInterface
{
    static FName TabId() { return TEXT("ExtendedAnalytics.Studio"); }
    TSharedPtr<ExtendedAnalytics::FStudioLoader> Loader;
    TWeakPtr<ExtendedAnalytics::SAnalyticsStudio> View;

    TSharedRef<SDockTab> Spawn(const FSpawnTabArgs&)
    {
        TSharedRef<ExtendedAnalytics::SAnalyticsStudio> Studio = SNew(ExtendedAnalytics::SAnalyticsStudio, Loader.ToSharedRef());
        View = Studio;
        TSharedRef<SDockTab> Tab = SNew(SDockTab).TabRole(ETabRole::NomadTab)[Studio];
        Tab->SetOnTabClosed(SDockTab::FOnTabClosedCallback::CreateLambda(
            [Weak = View](TSharedRef<SDockTab>)
            {
                if (auto Widget = Weak.Pin()) Widget->Close();
            }));
        return Tab;
    }

public:
    bool SupportsDynamicReloading() override { return false; }

    void StartupModule() override
    {
        if (!GIsEditor || IsRunningCommandlet()) return;
        Loader = MakeShared<ExtendedAnalytics::FStudioLoader>();
        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabId(), FOnSpawnTab::CreateRaw(this, &FExtendedAnalyticsEditorModule::Spawn))
            .SetDisplayName(LOCTEXT("Title", "Analytics Studio"))
            .SetTooltipText(LOCTEXT("Description", "Inspect local Foundation recordings and gameplay attempts."))
            .SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Search"))
            .SetMenuType(ETabSpawnerMenuType::Hidden);
        FEFEditorMenu::Register(this, TEXT("Analytics"), LOCTEXT("Menu", "Analytics"),
            LOCTEXT("MenuTip", "Open offline recordings or adjust the preview policy."),
            FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
            {
                auto& Section = Menu->AddSection(TEXT("AnalyticsStudio"));
                FEFEditorMenu::AddTab(Section, TabId());
                Section.AddMenuEntry(TEXT("EAImportSettings"), LOCTEXT("Settings", "Analytics Studio Settings"),
                    LOCTEXT("SettingsTip", "Configure legacy project identity and approved custom event names."),
                    FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([] { GetDefault<UEAStudioSettings>()->OpenInEditor(); })));
            }));
    }

    void ShutdownModule() override
    {
        if (!Loader) return;
        FEFEditorMenu::Unregister(this);
        if (auto Studio = View.Pin()) Studio->Close();
        Loader->Shutdown();
        if (auto Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(TabId())))
        {
            // A tab may refuse closure. Detach the module's content and delegates in either case.
            Tab->SetOnTabClosed(SDockTab::FOnTabClosedCallback());
            Tab->SetContent(SNullWidget::NullWidget);
            Tab->RequestCloseTab();
        }
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabId());
        Loader.Reset();
    }
};

IMPLEMENT_MODULE(FExtendedAnalyticsEditorModule, ExtendedAnalyticsEditor)
#undef LOCTEXT_NAMESPACE
