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
#include "Input/SEFInputInspector.h"
#include "Audio/SEFAudioInspector.h"
#include "Rendering/SEFRenderInspector.h"
#include "Settings/SEFSettingsInspector.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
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
namespace EFSettingsInspectors
{
    static const FName Modular(TEXT("EF.ModularSettingsInspector"));
    static const FName Input(TEXT("EF.InputInspector"));
    static const FName Audio(TEXT("EF.AudioInspector"));
    static const FName Render(TEXT("EF.RenderInspector"));

    static void Register(FName Name, const FText& Title, const FText& Tip, TSharedRef<SWidget> (*Create)())
    {
        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(Name, FOnSpawnTab::CreateLambda(
            [Create](const FSpawnTabArgs&) -> TSharedRef<SDockTab>
            {
                return SNew(SDockTab).TabRole(ETabRole::NomadTab)[Create()];
            }))
            .SetDisplayName(Title).SetTooltipText(Tip).SetMenuType(ETabSpawnerMenuType::Hidden);
    }

    static void Unregister(FName Name)
    {
        if (const auto Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(Name)))
            Tab->RequestCloseTab();
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(Name);
    }
}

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

    EFSettingsInspectors::Register(EFSettingsInspectors::Modular,
        LOCTEXT("SettingsTitle", "Modular Settings Inspector"),
        LOCTEXT("SettingsTip", "Compare applied, pending and saved values by scope, player and device profile in PIE."),
        []() -> TSharedRef<SWidget> { return SNew(SEFSettingsInspector); });
    EFSettingsInspectors::Register(EFSettingsInspectors::Input,
        LOCTEXT("InputTitle", "Input Inspector"), LOCTEXT("InputTip", "Inspect local players, contexts, bindings and modifier samples in PIE."),
        []() -> TSharedRef<SWidget> { return SNew(SEFInputInspector); });
    EFSettingsInspectors::Register(EFSettingsInspectors::Audio,
        LOCTEXT("AudioTitle", "Audio Inspector"), LOCTEXT("AudioTip", "Inspect live routing, mix controls, ducking and levels in PIE."),
        []() -> TSharedRef<SWidget> { return SNew(SEFAudioInspector); });
    EFSettingsInspectors::Register(EFSettingsInspectors::Render,
        LOCTEXT("RenderTitle", "Render Inspector"), LOCTEXT("RenderTip", "Compare requested scaling, estimated resolution and measured scene pixels in PIE."),
        []() -> TSharedRef<SWidget> { return SNew(SEFRenderInspector); });

    FEFEditorMenu::Register(this, TEXT("Framework"), LOCTEXT("Framework", "Framework"),
        LOCTEXT("FrameworkTip", "Open localization, logging, settings, input, audio and rendering tools."),
        FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
        {
            FToolMenuSection& Tools = Menu->AddSection(TEXT("Tools"));
            FEFEditorMenu::AddTab(Tools, FEELocalizationWorkbenchFeature::TabId);
            FEFEditorMenu::AddTab(Tools, FEELogViewerFeature::TabId);
            FEFEditorMenu::AddTab(Tools, EFSettingsInspectors::Modular);
            FEFEditorMenu::AddTab(Tools, EFSettingsInspectors::Input);
            FEFEditorMenu::AddTab(Tools, EFSettingsInspectors::Audio);
            FEFEditorMenu::AddTab(Tools, EFSettingsInspectors::Render);
        }));
}


void FUnrealExtendedFrameworkEditorModule::UnregisterEditorFeatures()
{
    FEFEditorMenu::Unregister(this);
    if (FSlateApplication::IsInitialized() && LogViewerFeature)
    {
        EFSettingsInspectors::Unregister(EFSettingsInspectors::Modular);
        EFSettingsInspectors::Unregister(EFSettingsInspectors::Input);
        EFSettingsInspectors::Unregister(EFSettingsInspectors::Audio);
        EFSettingsInspectors::Unregister(EFSettingsInspectors::Render);
    }
    if (FSlateApplication::IsInitialized() && InputProcessor)
        FSlateApplication::Get().UnregisterInputPreProcessor(InputProcessor.ToSharedRef());
    InputProcessor.Reset();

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
