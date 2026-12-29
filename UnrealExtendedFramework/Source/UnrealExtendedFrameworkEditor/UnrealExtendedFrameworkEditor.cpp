// Copyright Moon Punch Games. All Rights Reserved.

#include "UnrealExtendedFrameworkEditor.h"

#if WITH_EDITOR
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "K2Node_DynamicCast.h"
#include "SGraphNode.h"
#include "SourceCodeNavigation.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UnrealEdGlobals.h"
#include "Editor/UnrealEdEngine.h"
#include "KismetNodes/SGraphNodeK2Base.h"
#include "Preferences/UnrealEdOptions.h"
#include "Localization/EELocalizationWorkbenchFeature.h"
#include "LogViewer/EELogViewerFeature.h"
#include "EFEditorMenu.h"
#include "ToolMenu.h"
#endif

#define LOCTEXT_NAMESPACE "FUnrealExtendedFrameworkEditorModule"



#if WITH_EDITOR
FDoubleClickCastInputProcessor& FDoubleClickCastInputProcessor::Get()
{
	static FDoubleClickCastInputProcessor Instance;
	return Instance;
}


bool FDoubleClickCastInputProcessor::HandleMouseButtonDoubleClickEvent(FSlateApplication& SlateApp,const FPointerEvent& MouseEvent)
{
    const FVector2D ScreenPos = MouseEvent.GetScreenSpacePosition();
    const TArray<TSharedRef<SWindow>>& TopLevelWindows = FSlateApplication::Get().GetInteractiveTopLevelWindows();
    const int32 UserIndex = MouseEvent.GetUserIndex();
    
    FWidgetPath WidgetsUnderCursor = FSlateApplication::Get().LocateWindowUnderMouse(ScreenPos, TopLevelWindows, false, UserIndex);

    for (int32 i = 0; i < WidgetsUnderCursor.Widgets.Num(); ++i)
    {
        TSharedPtr<SWidget> CurrentWidget = WidgetsUnderCursor.Widgets[i].GetWidgetPtr()->AsShared();
        if (CurrentWidget->GetType() != TEXT("SGraphNodeK2Default"))
            continue;

        const TSharedPtr<SGraphNode> GraphNodeWidget = StaticCastSharedPtr<SGraphNode>(CurrentWidget);
        UEdGraphNode* EdGraphNode = GraphNodeWidget->GetNodeObj();
        const UK2Node_DynamicCast* DynamicCastNode = Cast<UK2Node_DynamicCast>(EdGraphNode);
        
        if (!DynamicCastNode || !DynamicCastNode->TargetType)
            continue;

        const UClass* TargetType = DynamicCastNode->TargetType;

        if (TargetType->IsInBlueprint())
        {
            if (UAssetEditorSubsystem* AssetEditorSubsystem = GUnrealEd->GetEditorSubsystem<UAssetEditorSubsystem>())
            {
                AssetEditorSubsystem->OpenEditorForAsset(TargetType->ClassGeneratedBy);
            }
            continue;
        }

        if (!GUnrealEd || !GUnrealEd->GetUnrealEdOptions()->IsCPPAllowed())
            continue;

        FString NativeHeaderPath;
        const bool bFoundHeader = FSourceCodeNavigation::FindClassHeaderPath(TargetType, NativeHeaderPath);

        if (const bool bHeaderExists = IFileManager::Get().FileSize(*NativeHeaderPath) != INDEX_NONE; bFoundHeader && bHeaderExists)
        {
            const FString AbsPath = FPaths::ConvertRelativePathToFull(NativeHeaderPath);
            FSourceCodeNavigation::OpenSourceFile(AbsPath);
        }
    }
    return IInputProcessor::HandleMouseButtonDoubleClickEvent(SlateApp, MouseEvent);
}
#endif // WITH_EDITOR

void FUnrealExtendedFrameworkEditorModule::StartupModule()
{
#if WITH_EDITOR
    InputProcessor = MakeShared<FDoubleClickCastInputProcessor>();
    if (FSlateApplication::IsInitialized())
    {
        FSlateApplication::Get().RegisterInputPreProcessor(InputProcessor.ToSharedRef());
    }

    RegisterEditorFeatures();
#endif
}


void FUnrealExtendedFrameworkEditorModule::ShutdownModule()
{
#if WITH_EDITOR
    UnregisterEditorFeatures();
#endif
}


#if WITH_EDITOR
void FUnrealExtendedFrameworkEditorModule::RegisterEditorFeatures()
{
    // Tabs require a live Slate application; commandlets and headless runs skip registration.
    if (!FSlateApplication::IsInitialized())
    {
        return;
    }

    LocalizationWorkbenchFeature = MakeUnique<FEELocalizationWorkbenchFeature>();
    LocalizationWorkbenchFeature->Register();

    LogViewerFeature = MakeUnique<FEELogViewerFeature>();
    LogViewerFeature->Register();

    FEFEditorMenu::Register(this, TEXT("Framework"), LOCTEXT("Framework", "Framework"),
        LOCTEXT("FrameworkTip", "Open localization and logging tools."),
        FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
        {
            FToolMenuSection& Tools = Menu->AddSection(TEXT("Tools"));
            FEFEditorMenu::AddTab(Tools, FEELocalizationWorkbenchFeature::TabId);
            FEFEditorMenu::AddTab(Tools, FEELogViewerFeature::TabId);
        }));
}


void FUnrealExtendedFrameworkEditorModule::UnregisterEditorFeatures()
{
    FEFEditorMenu::Unregister(this);

    if (LocalizationWorkbenchFeature)
    {
        LocalizationWorkbenchFeature->Unregister();
        LocalizationWorkbenchFeature.Reset();
    }

    if (LogViewerFeature)
    {
        LogViewerFeature->Unregister();
        LogViewerFeature.Reset();
    }
}
#endif // WITH_EDITOR


#undef LOCTEXT_NAMESPACE
	
#if WITH_EDITOR
IMPLEMENT_MODULE(FUnrealExtendedFrameworkEditorModule, UnrealExtendedFrameworkEditor)
#endif // WITH_EDITOR
