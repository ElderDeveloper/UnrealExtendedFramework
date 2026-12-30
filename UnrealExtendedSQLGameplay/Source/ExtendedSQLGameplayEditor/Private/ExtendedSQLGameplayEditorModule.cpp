// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Brushes/SlateImageBrush.h"
#include "Host/ESGProfileDocument.h"
#include "Framework/Docking/TabManager.h"
#include "Misc/MessageDialog.h"
#include "Modules/ModuleManager.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Textures/SlateIcon.h"
#include "Widgets/Docking/SDockTab.h"
#include "Window/SESGPage.h"
#include "EFEditorMenu.h"
#include "ToolMenu.h"

namespace
{
	const FName TabName(TEXT("ExtendedSQLGameplay"));
}

class FExtendedSQLGameplayEditorModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		if (IsRunningCommandlet()) return;
		Style = MakeShared<FSlateStyleSet>(TabName);
		Style->Set(TabName, new FSlateVectorImageBrush(ESG::Page::FFonts::Folder() / TEXT("Editor/tab.svg"), FVector2f(16, 16)));
		FSlateStyleRegistry::RegisterSlateStyle(*Style);
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabName, FOnSpawnTab::CreateStatic(&FExtendedSQLGameplayEditorModule::Spawn))
			.SetDisplayName(NSLOCTEXT("ExtendedSQLGameplay", "Tab", "Extended SQL Gameplay"))
			.SetTooltipText(NSLOCTEXT("ExtendedSQLGameplay", "TabTip", "Edit items, effects, quests and everything else of a gameplay database, and rehearse it."))
			.SetIcon(FSlateIcon(TabName, TabName))
			.SetMenuType(ETabSpawnerMenuType::Hidden);

		FEFEditorMenu::Register(this, TEXT("SQLGameplay"), NSLOCTEXT("ExtendedSQLGameplay", "Menu", "SQL Gameplay"),
			NSLOCTEXT("ExtendedSQLGameplay", "MenuTip", "Author and rehearse a gameplay database."),
			FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
			{
				FEFEditorMenu::AddTab(Menu->AddSection(TEXT("Tools")), TabName,
					NSLOCTEXT("ExtendedSQLGameplay", "OpenWorkbench", "Gameplay Database"));
			}));
		FGlobalTabmanager::Get()->RegisterDefaultTabWindowSize(TabName, FVector2D(1440, 860));
	}

	virtual void ShutdownModule() override
	{
		FEFEditorMenu::Unregister(this);
		if (!Style) return;
		if (const TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(TabName))) Tab->RequestCloseTab();
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabName);
		FGlobalTabmanager::Get()->UnregisterDefaultTabWindowSize(TabName);
		FSlateStyleRegistry::UnRegisterSlateStyle(*Style);
		ESG::Page::FFonts::Shut();
	}

private:
	TSharedPtr<FSlateStyleSet> Style;

	static TSharedRef<SDockTab> Spawn(const FSpawnTabArgs& Args)
	{
		using namespace ESG::Page;
		FOutside Outside = FOutside::Source()();
		if (!Outside.Profile) Outside.Profile = ConfiguredDocument();
		const TSharedRef<FPage> Page = MakeShared<FPage>(MoveTemp(Outside));
		Page->Resize(1280, 800, 1);
		Page->Start();
		const TSharedRef<SESGPage> Widget = SNew(SESGPage, Page);
		const TSharedRef<SDockTab> Tab = SNew(SDockTab).TabRole(ETabRole::NomadTab)[Widget];
		Tab->SetCanCloseTab(SDockTab::FCanCloseTab::CreateLambda([Weak = Page.ToWeakPtr()]
		{
			// The draft is kept by itself. The page only objects when that did not work.
			const TSharedPtr<FPage> Open = Weak.Pin();
			return !Open || Open->AskToClose() || FMessageDialog::Open(EAppMsgType::YesNo, NSLOCTEXT("ExtendedSQLGameplay", "CloseAnyway", "The draft of this database could not be kept. Close the window and lose the changes?")) == EAppReturnType::Yes;
		}));
		Widget->FollowAssets();
		// A shortcut works at once, without a click into the page.
		Widget->TakeKeys();
		Tab->SetOnTabActivated(SDockTab::FOnTabActivatedCallback::CreateLambda([Weak = TWeakPtr<SESGPage>(Widget)](TSharedRef<SDockTab>, ETabActivationCause) { if (const TSharedPtr<SESGPage> Front = Weak.Pin()) Front->TakeKeys(); }));
		// The page ends here and not with the last one who holds the tab, so that the next one can begin.
		Tab->SetOnTabClosed(SDockTab::FOnTabClosedCallback::CreateLambda([](TSharedRef<SDockTab> Closed) { Closed->SetContent(SNullWidget::NullWidget); }));
		return Tab;
	}
};

IMPLEMENT_MODULE(FExtendedSQLGameplayEditorModule, ExtendedSQLGameplayEditor);
