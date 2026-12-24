// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "UnrealExtendedGameplayEditor.h"

#include "Editor/UnrealEdEngine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/EngineVersionComparison.h"
#include "Placement/EGPlacementComponentVisualizers.h"
#include "UnrealEdGlobals.h"
#include "UnrealExtendedGameplay/Systems/Placement/Spatial/EGPlacementAnchorComponent.h"
#include "UnrealExtendedGameplay/Systems/Placement/Spatial/EGPlacementRegionComponent.h"

namespace
{
	FSimpleMulticastDelegate& GetPostEngineInitDelegate()
	{
#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 8, 0)
		return FCoreDelegates::GetOnPostEngineInit();
#else
		return FCoreDelegates::OnPostEngineInit;
#endif
	}
}

void FUnrealExtendedGameplayEditorModule::StartupModule()
{
	if (GUnrealEd)
	{
		RegisterVisualizers();
	}
	else
	{
		PostEngineInitHandle = GetPostEngineInitDelegate().AddRaw(this, &FUnrealExtendedGameplayEditorModule::RegisterVisualizers);
	}
}

void FUnrealExtendedGameplayEditorModule::ShutdownModule()
{
	GetPostEngineInitDelegate().Remove(PostEngineInitHandle);
	if (GUnrealEd)
	{
		for (const FName& Name : RegisteredVisualizers)
		{
			GUnrealEd->UnregisterComponentVisualizer(Name);
		}
	}
	RegisteredVisualizers.Reset();
}

void FUnrealExtendedGameplayEditorModule::RegisterVisualizers()
{
	if (!GUnrealEd || RegisteredVisualizers.Num() > 0)
	{
		return;
	}
	auto Register = [this](UClass* Class, TSharedPtr<FComponentVisualizer> Visualizer)
	{
		GUnrealEd->RegisterComponentVisualizer(Class->GetFName(), Visualizer);
		Visualizer->OnRegister();
		RegisteredVisualizers.Add(Class->GetFName());
	};
	Register(UEGPlacementRegionComponent::StaticClass(), MakeShared<FEGPlacementRegionVisualizer>());
	Register(UEGPlacementAnchorComponent::StaticClass(), MakeShared<FEGPlacementAnchorVisualizer>());
}

IMPLEMENT_MODULE(FUnrealExtendedGameplayEditorModule, UnrealExtendedGameplayEditor)
