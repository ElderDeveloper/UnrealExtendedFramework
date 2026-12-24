// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimToolkit.h"
#include "EAnimRecords.h"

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
			FGlobalTabmanager::Get()->RegisterNomadTabSpawner(EAnimEditor::ValidationId, FOnSpawnTab::CreateStatic(&EAnimEditor::ValidationTab))
				.SetDisplayName(NSLOCTEXT("EAnim", "Validation", "Extended Animation Validation"));
		}
	}
	virtual void ShutdownModule() override
	{
		FCoreUObjectDelegates::OnObjectPreSave.Remove(PreSave);
		if (!IsRunningCommandlet()) FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(EAnimEditor::ValidationId);
	}
};

IMPLEMENT_MODULE(FExtendedAnimationEditorModule, ExtendedAnimationEditor)
