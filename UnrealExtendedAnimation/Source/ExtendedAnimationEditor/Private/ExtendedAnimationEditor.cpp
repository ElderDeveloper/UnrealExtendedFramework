// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimToolkit.h"
#include "EAnimRecords.h"
#include "Studio/SEAnimStudio.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#include "EFFoundationVersion.h"
#include "Engine/DataAsset.h"
#include "Modules/ModuleManager.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Docking/SDockTab.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 3, "UnrealExtendedAnimation");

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
				.SetGroup(WorkspaceMenu::GetMenuStructure().GetLevelEditorCategory())
				.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.AnimSequence"));
			FGlobalTabmanager::Get()->RegisterNomadTabSpawner(EAnimEditor::ValidationId, FOnSpawnTab::CreateStatic(&EAnimEditor::ValidationTab))
				.SetDisplayName(NSLOCTEXT("EAnim", "Validation", "Extended Animation Validation"));
		}
	}
	virtual void ShutdownModule() override
	{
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
