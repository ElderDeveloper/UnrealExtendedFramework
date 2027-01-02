// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimToolkit.h"
#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedAnimation");

#include "EAnimRecords.h"
#include "Studio/SEAnimStudio.h"
#include "EFEditorMenu.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Styling/AppStyle.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"

#include "Engine/DataAsset.h"
#include "Modules/ModuleManager.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Docking/SDockTab.h"

class FExtendedAnimationEditorModule : public IModuleInterface
{
	FDelegateHandle PreSave;
public:
	virtual void StartupModule() override
	{
		PreSave = FCoreUObjectDelegates::OnObjectPreSave.AddLambda([](UObject* Asset, FObjectPreSaveContext Context)
		{
			if (!Context.IsCooking() || !Asset || Asset->IsTemplate() || !Asset->IsA<UDataAsset>()) return;
			if (!EAnimEditor::AssetClasses().ContainsByPredicate([Asset](const UClass* Type){ return Asset->IsA(Type); })) return;
			FString Issue;
			if (!EAnimEditor::Validate(Asset, Issue))
				UE_LOG(LogCore, Error, TEXT("Extended Animation %s: %s"), *Asset->GetPathName(), *Issue);
		});
		if (!IsRunningCommandlet())
		{
			FGlobalTabmanager::Get()->RegisterNomadTabSpawner(SEAnimStudio::TabId, FOnSpawnTab::CreateStatic(&SEAnimStudio::Spawn))
				.SetDisplayName(NSLOCTEXT("EAnim", "Studio", "Extended Animation"))
				.SetTooltipText(NSLOCTEXT("EAnim", "OpenStudio", "Author, preview and inspect animation programs and their linked assets."))
				.SetMenuType(ETabSpawnerMenuType::Hidden)
				.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.AnimSequence"));
			FGlobalTabmanager::Get()->RegisterNomadTabSpawner(EAnimEditor::ValidationId, FOnSpawnTab::CreateStatic(&EAnimEditor::ValidationTab))
				.SetDisplayName(NSLOCTEXT("EAnim", "Validation", "Extended Animation Validation"))
				.SetTooltipText(NSLOCTEXT("EAnim", "OpenValidation", "Validate Extended Animation assets."))
				.SetMenuType(ETabSpawnerMenuType::Hidden);

			FEFEditorMenu::Register(this, TEXT("Animation"), NSLOCTEXT("EAnim", "Menu", "Animation"),
				NSLOCTEXT("EAnim", "MenuTip", "Author and validate animation programs."),
				FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
				{
					FToolMenuSection& Tools = Menu->AddSection(TEXT("Tools"));
					FEFEditorMenu::AddTab(Tools, SEAnimStudio::TabId, NSLOCTEXT("EAnim", "StudioMenu", "Animation Studio"));
					FEFEditorMenu::AddTab(Tools, EAnimEditor::ValidationId, NSLOCTEXT("EAnim", "ValidationMenu", "Animation Validation"));
				}));
		}
	}
	virtual void ShutdownModule() override
	{
		FEFEditorMenu::Unregister(this);
		FCoreUObjectDelegates::OnObjectPreSave.Remove(PreSave);
		if (!IsRunningCommandlet() && FSlateApplication::IsInitialized())
		{
			const auto Tabs = FGlobalTabmanager::Get();
			if (auto Tab = Tabs->FindExistingLiveTab(SEAnimStudio::TabId))
			{
				Tab->SetCanCloseTab(SDockTab::FCanCloseTab());
				Tab->RequestCloseTab();
			}
			Tabs->UnregisterNomadTabSpawner(SEAnimStudio::TabId);
			Tabs->UnregisterNomadTabSpawner(EAnimEditor::ValidationId);
		}
	}
};

IMPLEMENT_MODULE(FExtendedAnimationEditorModule, ExtendedAnimationEditor)
