// Copyright Moon Punch Games. All Rights Reserved.
#include "SEAStudio.h"

#include "EAStudioSettings.h"
#include "EAStudioSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Analytics/EFAnalyticsSettings.h"
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Misc/MessageDialog.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Json/EFJsonTypes.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "EAStudio"

namespace ExtendedAnalytics
{
    namespace
    {
        constexpr const TCHAR* Preferences = TEXT("ExtendedAnalytics.Studio");
        const FLinearColor Accent(.23f, .78f, .88f);
        const FLinearColor Caution(1.f, .69f, .25f);

        FString Label(const std::string& Value)
        {
            return Value.empty() ? TEXT("—") : UTF8_TO_TCHAR(Value.c_str());
        }

        FText Heading(const FString& Value) { return FText::FromString(Value); }

        FString ErrorSummary(const FSnapshot& Data)
        {
            static const TCHAR* const Reasons[] = {
                TEXT(""), TEXT("Long rows"), TEXT("Invalid UTF-8"), TEXT("Malformed JSON"), TEXT("Duplicate keys"),
                TEXT("Unknown schema"), TEXT("Missing project (set Legacy project and reload)"), TEXT("Invalid identity"),
                TEXT("Invalid UTC time"), TEXT("Invalid sequence"), TEXT("Unapproved event"), TEXT("Invalid field")
            };
            static_assert(UE_ARRAY_COUNT(Reasons) == static_cast<int32>(EReadError::Count));
            TArray<FString> Parts;
            for (int32 Index = 1; Index < static_cast<int32>(UE_ARRAY_COUNT(Reasons)); ++Index)
                if (Data.Errors[Index]) Parts.Add(FString::Printf(TEXT("%s  %d"), Reasons[Index], int32(Data.Errors[Index])));
            if (Data.Conflicts) Parts.Add(FString::Printf(TEXT("Conflicting rows  %d"), int32(Data.Conflicts)));
            if (Data.bDeferredTail) Parts.Add(TEXT("Deferred an active file tail. Reload after the next flush."));
            return FString::Join(Parts, TEXT("    ·    "));
        }

        FSlateColor EventColor(const FEvent& Event)
        {
            if (Event.Name == "level_failed") return FLinearColor(1.f, .39f, .32f);
            if (Event.Name == "level_completed") return FLinearColor(.24f, .87f, .58f);
            if (Event.Name == "level_started") return Accent;
            return FSlateColor::UseForeground();
        }
    }

    void SAnalyticsStudio::Construct(const FArguments&, TSharedRef<FStudioLoader> InLoader)
    {
        Loader = InLoader;
        GConfig->GetBool(Preferences, TEXT("FailuresOnly"), bFailures, GEditorPerProjectIni);
        GConfig->GetBool(Preferences, TEXT("RememberSelection"), bRemember, GEditorPerProjectIni);
        if (bRemember) GConfig->GetArray(Preferences, TEXT("RecentFiles"), RecentFiles, GEditorPerProjectIni);
        else ForgetFiles(); // Also clear paths left by older builds with remembering disabled.
        FVector Widths;
        if (!GConfig->GetVector(Preferences, TEXT("SessionColumns"), Widths, GEditorPerProjectIni) ||
            Widths.ContainsNaN() || Widths.GetMin() < .01 || Widths.GetMax() > 1.)
        {
            Widths = FVector(.23, .51, .26);
        }
        Source = LOCTEXT("Start", "Open a Foundation .jsonl recording or explore the two-session sample.");
        Details = LOCTEXT("Hint", "Select an event to inspect its approved fields.");
        ChildSlot
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [
                // All dimensions are Slate units. A wrapped toolbar must leave room for the report.
                SNew(SBox).MaxDesiredHeight_Lambda([this]()
                {
                    return FOptionalSize(Layout().ControlsHeight);
                })
                [
                    SNew(SScrollBox).ScrollWhenFocusChanges(EScrollWhenFocusChanges::InstantScroll)
                    + SScrollBox::Slot()[ Controls() ]
                ]
            ]
            + SVerticalBox::Slot().FillHeight(1).Padding(6)
            [
                SNew(SWidgetSwitcher).WidgetIndex_Lambda([this]() { return Panel == EPanel::Sessions ? 1 : 0; })
                + SWidgetSwitcher::Slot()[ BrowseReports() ]
                + SWidgetSwitcher::Slot()
                [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(6)[ SessionBar() ]
                + SVerticalBox::Slot().FillHeight(1)
                [
                SAssignNew(SessionColumns, SSplitter)
                .OnSplitterFinishedResizing(this, &SAnalyticsStudio::SaveColumnWidths)
                + SSplitter::Slot().Value(float(Widths.X))
                [
                    SNew(SVerticalBox).Visibility_Lambda([this]() { return PaneVisibility(ESessionPane::Windows); })
                    + SVerticalBox::Slot().AutoHeight().Padding(8)
                    [
                        SNew(STextBlock).ColorAndOpacity(Accent).Text(LOCTEXT("Windows", "SESSIONS  /  WINDOWS"))
                    ]
                    + SVerticalBox::Slot().FillHeight(1)
                    [
                        SAssignNew(WindowList, FList).ListItemsSource(&WindowRows).SelectionMode(ESelectionMode::Single)
                        .OnGenerateRow(this, &SAnalyticsStudio::WindowRow)
                        .OnSelectionChanged(this, &SAnalyticsStudio::SelectWindow)
                    ]
                ]
                + SSplitter::Slot().Value(float(Widths.Y))
                [ SNew(SBox).Visibility_Lambda([this]() { return PaneVisibility(ESessionPane::Events); })[ Timeline() ] ]
                + SSplitter::Slot().Value(float(Widths.Z))
                [ SNew(SBox).Visibility_Lambda([this]() { return PaneVisibility(ESessionPane::Details); })[ Inspector() ] ]
                ]
                ]
            ]
        ];
        UpdateReport();
        RefreshRecording(0, 0);
        RegisterActiveTimer(1.f, FWidgetActiveTimerDelegate::CreateSP(this, &SAnalyticsStudio::RefreshRecording));
    }

    EVisibility SAnalyticsStudio::PaneVisibility(ESessionPane Pane) const
    {
        return !Layout().bSinglePane || SessionPane == Pane ? EVisibility::Visible : EVisibility::Collapsed;
    }

    TSharedRef<SWidget> SAnalyticsStudio::Controls()
    {
        return SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(10, 8)[ Toolbar() ]
            + SVerticalBox::Slot().AutoHeight().Padding(12, 0, 12, 6)
            [
                SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Caution)
                .Text_Lambda([this]() { return Notice; })
                .Visibility_Lambda([this]() { return Notice.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
            ]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder")).Padding(12, 8)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
                        .AutoWrapText(true).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
                        .Text_Lambda([this]() { return Source; }).ToolTipText_Lambda([this]() { return Source; })
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 3)
                    [
                        SNew(STextBlock).AutoWrapText(true).Text_Lambda([this]() { return Counts; })
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Caution).Text_Lambda([this]() { return Warnings; })
                    ]
                ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(10, 4)[ Navigation() ]
            + SVerticalBox::Slot().AutoHeight().Padding(10, 2)
            [
                SNew(SBox)
                .Visibility_Lambda([this]() { return bShowFilters ? EVisibility::Visible : EVisibility::Collapsed; })
                [ FilterBar() ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(12, 4)
            [
                SNew(STextBlock).AutoWrapText(true).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
                .ColorAndOpacity(Accent).Text_Lambda([this]() { return Scope; })
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(12, 4)
            [
                SNew(STextBlock).AutoWrapText(true)
                .Text_Lambda([this]() { return Recording; })
                .ToolTipText_Lambda([this]() { return Heading(Destinations); })
            ];
    }

    void SAnalyticsStudio::ForgetFiles()
    {
        RecentFiles.Reset();
        GConfig->RemoveKey(Preferences, TEXT("RecentFiles"), GEditorPerProjectIni);
        GConfig->RemoveKey(Preferences, TEXT("LastFolder"), GEditorPerProjectIni);
    }

    void SAnalyticsStudio::SaveColumnWidths()
    {
        const FVector Sizes(SessionColumns->SlotAt(0).GetSizeValue(), SessionColumns->SlotAt(1).GetSizeValue(),
            SessionColumns->SlotAt(2).GetSizeValue());
        GConfig->SetVector(Preferences, TEXT("SessionColumns"), Sizes, GEditorPerProjectIni);
    }

    EActiveTimerReturnType SAnalyticsStudio::RefreshRecording(double, float)
    {
        if (bClosed) return EActiveTimerReturnType::Stop;
        TArray<FString> Lines, Outputs;
        TSet<UGameInstance*> Seen;
        if (GEngine)
        {
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                auto* World = Context.World();
                if (!World || !World->IsGameWorld()) continue;
                auto* Game = World->GetGameInstance();
                if (!Game || Seen.Contains(Game)) continue;
                Seen.Add(Game);
                const auto* Studio = Game->GetSubsystem<UEAStudioSubsystem>();
                if (!Studio) continue;
                const auto Status = Studio->GetRecordingStatus();
                Lines.Add(FString::Printf(TEXT("Instance %d   ·   %s   ·   %lld recorded   ·   %d queued   ·   %lld dropped   ·   %d erasing   ·   %d erase errors   %s"),
                    Seen.Num(), *Status.Phase, Status.Recorded, Status.Queued, Status.Dropped,
                    Status.PendingErasures, Status.FailedErasures.Num(), *Status.Error));
                Outputs.Add(Studio->GetDestinationSummary());
            }
        }
        Destinations = FString::Join(Outputs, TEXT("\n"));
        Recording = Lines.IsEmpty() ? LOCTEXT("NoRuntime", "No active game instances   ·   Library reads sealed recordings on refresh")
            : Heading(FString::Join(Lines, TEXT("\n")));
        return EActiveTimerReturnType::Continue;
    }

    TSharedRef<SWidget> SAnalyticsStudio::Toolbar()
    {
        const auto Idle = [this]() { return !bClosed && !Loader->IsBusy(); };
        return SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(7, 5))
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(LOCTEXT("Open", "Open session…")).IsEnabled_Lambda(Idle)
                .OnClicked(this, &SAnalyticsStudio::PickFiles)
                .ToolTipText(LOCTEXT("OpenHelp", "Select up to 16 JSONL recordings. Preview only, no changes to the files."))
            ]
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(LOCTEXT("OpenFolder", "Folder…")).IsEnabled_Lambda(Idle)
                .OnClicked(this, &SAnalyticsStudio::PickFolder)
                .ToolTipText(LOCTEXT("FolderInfo", "Preview up to 16 JSONL files in one folder. No subfolders."))
            ]
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(LOCTEXT("Example", "Open sample")).IsEnabled_Lambda(Idle)
                .OnClicked_Lambda([this]() { return Open({ FStudioLoader::SamplePath() }, true); })
            ]
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(LOCTEXT("TryReports", "Report sample")).IsEnabled_Lambda(Idle)
                .OnClicked_Lambda([this]() { return Open({ FStudioLoader::SamplePath(true) }, true); })
            ]
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(LOCTEXT("OpenLibrary", "Library")).IsEnabled_Lambda(Idle)
                .OnClicked_Lambda([this]() { return Library(EStudioAction::Library); })
                .ToolTipText_Lambda([]() { return Heading(FStudioLoader::LibraryPath()); })
            ]
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(LOCTEXT("Rebuild", "Rebuild index")).IsEnabled_Lambda(Idle)
                .OnClicked_Lambda([this]() { return Library(EStudioAction::Rebuild); })
            ]
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(LOCTEXT("Accept", "Add to library…"))
                .IsEnabled_Lambda([this, Idle]() { return Idle() && View && !View->Input->bLibrary && !View->Input->bLive && Data().Accepted > 0; })
                .OnClicked_Lambda([this]() { return Library(EStudioAction::Accept); })
            ]
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(LOCTEXT("Refresh", "Reload"))
                .IsEnabled_Lambda([this, Idle]() { return Idle() && !Files.IsEmpty(); })
                .OnClicked_Lambda([this]() { return Open(Files, !bLive); })
            ]
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(LOCTEXT("Cancel", "Cancel"))
                .Visibility_Lambda([this]() { return Loader->CanCancel() ? EVisibility::Visible : EVisibility::Collapsed; })
                .OnClicked_Lambda([this]() { Loader->Cancel(); return FReply::Handled(); })
            ]
            + SWrapBox::Slot()
            [
                SNew(SCheckBox).IsEnabled_Lambda(Idle)
                .ToolTipText(LOCTEXT("LiveHelp", "Skip a final row without a newline in each selected file. Reload to read new rows."))
                .OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bLive = State == ECheckBoxState::Checked; })
                [ SNew(STextBlock).Text(LOCTEXT("Live", "Live files")) ]
            ]
            + SWrapBox::Slot()
            [
                SNew(SBox).WidthOverride(155)
                [
                    SAssignNew(Project, SEditableTextBox).IsEnabled_Lambda(Idle)
                    .HintText(LOCTEXT("LegacyProject", "Legacy project"))
                    .ToolTipText(LOCTEXT("LegacyHelp", "Fallback project ID for Foundation files without a project attribute. Enter a short project slug and reload."))
                    .Text(Heading(GetDefault<UEAStudioSettings>()->LegacyProjectId))
                ]
            ]
            + SWrapBox::Slot()
            [
                SNew(SCheckBox).IsEnabled_Lambda(Idle)
                .IsChecked_Lambda([this]() { return bRemember ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                .ToolTipText(LOCTEXT("RememberPaths", "Store paths of the last external selection in local editor preferences. Uncheck to forget them."))
                .OnCheckStateChanged_Lambda([this](ECheckBoxState State)
                {
                    bRemember = State == ECheckBoxState::Checked;
                    GConfig->SetBool(Preferences, TEXT("RememberSelection"), bRemember, GEditorPerProjectIni);
                    if (!bRemember) ForgetFiles();
                })
                [ SNew(STextBlock).Text(LOCTEXT("Remember", "Remember files")) ]
            ]
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(LOCTEXT("Recent", "Reopen last"))
                .IsEnabled_Lambda([this, Idle]() { return Idle() && !RecentFiles.IsEmpty(); })
                .ToolTipText_Lambda([this]() { return Heading(FString::Join(RecentFiles, TEXT("\n"))); })
                .OnClicked_Lambda([this]() { return Open(RecentFiles, !bLive); })
            ]
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(LOCTEXT("Clear", "Clear preview")).IsEnabled_Lambda(Idle)
                .OnClicked_Lambda([this]()
                {
                    Files.Reset();
                    Install({});
                    Notice = FText::GetEmpty();
                    Source = LOCTEXT("ClearState", "Preview cleared. Source files are unchanged.");
                    return FReply::Handled();
                })
            ];
    }

    TSharedRef<SWidget> SAnalyticsStudio::Timeline()
    {
        return SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(8)
            [
                SNew(STextBlock).AutoWrapText(true).Text_Lambda([this]() { return Summary; })
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(5, 0, 5, 6)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1)
                [
                    SAssignNew(Search, SSearchBox).HintText(LOCTEXT("Find", "Event, level or field value"))
                    .DelayChangeNotificationsWhileTyping(true)
                    .OnTextChanged_Lambda([this](const FText& Query) { SearchTerm = Query.ToString().TrimStartAndEnd(); Filter(); })
                ]
                + SHorizontalBox::Slot().AutoWidth().Padding(7, 0)
                [
                    SNew(SCheckBox).IsChecked_Lambda([this]() { return bFailures ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                    .OnCheckStateChanged_Lambda([this](ECheckBoxState State)
                    {
                        bFailures = State == ECheckBoxState::Checked;
                        GConfig->SetBool(Preferences, TEXT("FailuresOnly"), bFailures, GEditorPerProjectIni);
                        Filter();
                    })
                    [ SNew(STextBlock).Text(LOCTEXT("Fails", "Failures only")) ]
                ]
            ]
            + SVerticalBox::Slot().FillHeight(1)
            [
                SAssignNew(EventList, FList).ListItemsSource(&PageRows).SelectionMode(ESelectionMode::Single)
                .OnGenerateRow(this, &SAnalyticsStudio::EventRow)
                .OnSelectionChanged(this, &SAnalyticsStudio::SelectEvent)
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(6)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SButton).Text(LOCTEXT("Previous", "Previous")).IsEnabled_Lambda([this]() { return Page > 0; })
                    .OnClicked_Lambda([this]() { SetPage(Page - 1); return FReply::Handled(); })
                ]
                + SHorizontalBox::Slot().FillWidth(1).HAlign(HAlign_Center).VAlign(VAlign_Center)
                [
                    SNew(STextBlock).Text_Lambda([this]() { return Range; })
                ]
                + SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SButton).Text(LOCTEXT("Next", "Next")).IsEnabled_Lambda([this]() { return (Page + 1) * PageSize < Matches.Num(); })
                    .OnClicked_Lambda([this]() { SetPage(Page + 1); return FReply::Handled(); })
                ]
            ];
    }

    TSharedRef<SWidget> SAnalyticsStudio::Inspector()
    {
        return SNew(SBorder).Padding(10).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
        [
            SNew(SScrollBox)
            + SScrollBox::Slot().Padding(0, 0, 0, 10)
            [
                SNew(SButton).Text_Lambda([this]()
                {
                    return ActiveAttempt.empty() ? LOCTEXT("AttemptOnly", "Isolate attempt") : LOCTEXT("AllAttempts", "Clear attempt filter");
                })
                .IsEnabled_Lambda([this]() { return !ActiveAttempt.empty() || !SelectedAttempt.empty(); })
                .OnClicked_Lambda([this]()
                {
                    if (ActiveAttempt.empty())
                    {
                        ActiveLevel = SelectedLevel;
                        ActiveAttempt = SelectedAttempt;
                        bFullWindow = true;
                        bFailures = false;
                        SearchTerm.Reset();
                        Search->SetText(FText::GetEmpty());
                    }
                    else
                    {
                        ActiveLevel.clear();
                        ActiveAttempt.clear();
                    }
                    Filter();
                    return FReply::Handled();
                })
            ]
            + SScrollBox::Slot().Padding(0, 0, 0, 10)
            [
                SNew(STextBlock).ColorAndOpacity(Accent).Text(LOCTEXT("Inspector", "EVENT DETAILS"))
            ]
            + SScrollBox::Slot()
            [
                SNew(STextBlock).AutoWrapText(true).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
                .Text_Lambda([this]() { return Details; })
            ]
        ];
    }

    FReply SAnalyticsStudio::PickFiles()
    {
        IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
        if (!Desktop)
        {
            Notice = LOCTEXT("NoDesktop", "Desktop file selection is unavailable in this editor.");
            return FReply::Handled();
        }
        const auto* Settings = UEFAnalyticsSettings::Get();
        const FString Folder = Settings->FileSinkFolder.IsEmpty() ? TEXT("Analytics") : Settings->FileSinkFolder;
        FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / Folder);
        FString Recent;
        if (bRemember && GConfig->GetString(Preferences, TEXT("LastFolder"), Recent, GEditorPerProjectIni) &&
            IFileManager::Get().DirectoryExists(*Recent)) Root = MoveTemp(Recent);
        if (!IFileManager::Get().DirectoryExists(*Root)) Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
        TArray<FString> Paths;
        const void* Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
        if (Desktop->OpenFileDialog(Parent, TEXT("Open analytics sessions"), Root, TEXT(""),
                TEXT("Session recordings (*.jsonl)|*.jsonl"), EFileDialogFlags::Multiple, Paths) && !Paths.IsEmpty())
            return Open(MoveTemp(Paths), !bLive);
        return FReply::Handled();
    }

    FReply SAnalyticsStudio::PickFolder()
    {
        auto* Desktop = FDesktopPlatformModule::Get();
        FString Root;
        if (!Desktop || !Desktop->OpenDirectoryDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared()),
            TEXT("Preview JSONL folder"), FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()), Root)) return FReply::Handled();
        Root = FPaths::ConvertRelativePathToFull(Root);
        if (!EFJson::IsFileAccessAllowed(Root, false, TEXT("AnalyticsStudio")))
        {
            Notice = LOCTEXT("DeniedFolder", "The project denied access to this folder.");
            return FReply::Handled();
        }
        TArray<FString> Paths;
        int32 Seen = 0;
        const bool bListed = IFileManager::Get().IterateDirectory(*Root, [&Paths, &Seen](const TCHAR* Name, bool bDirectory)
        {
            if (!bDirectory && FPaths::GetExtension(Name).Equals(TEXT("jsonl"), ESearchCase::IgnoreCase)) Paths.Add(Name);
            return ++Seen <= 1024 && Paths.Num() <= FStudioLoader::MaxFiles;
        });
        if (!bListed || Seen > 1024 || Paths.IsEmpty() || Paths.Num() > FStudioLoader::MaxFiles)
        {
            Notice = LOCTEXT("FolderLimit", "Choose a readable folder with 1 to 16 JSONL files and at most 1,024 entries.");
            return FReply::Handled();
        }
        Paths.Sort();
        return Open(MoveTemp(Paths), !bLive);
    }

    FReply SAnalyticsStudio::Open(TArray<FString> Paths, bool bSealed)
    {
        FStudioRequest Request;
        Request.Paths = MoveTemp(Paths);
        Request.bSealed = bSealed;
        if (View && Files == Request.Paths) Request.Filters = View->Filters;
        return Run(MoveTemp(Request));
    }

    FReply SAnalyticsStudio::Run(FStudioRequest Request)
    {
        if (bClosed || Loader->IsBusy()) return FReply::Handled();
        Request.LegacyProject = Project->GetText().ToString().TrimStartAndEnd();
        Request.View = View;
        PendingFiles = Request.Paths;
        if (Loader->Submit(MoveTemp(Request), Notice))
        {
            Notice = LOCTEXT("Reading", "Processing locally…");
            RegisterActiveTimer(.05f, FWidgetActiveTimerDelegate::CreateSP(this, &SAnalyticsStudio::Poll));
        }
        else PendingFiles.Reset();
        return FReply::Handled();
    }

    FReply SAnalyticsStudio::Library(EStudioAction Action)
    {
        FStudioRequest Request;
        Request.Action = Action;
        if (Action == EStudioAction::Accept && View)
        {
            const auto Message = PreviewSummary().ToString() +
                TEXT("\n\nStore all approved events in this preview? Current dashboard filters do not limit the import. Original files will stay in place.");
            if (FMessageDialog::Open(EAppMsgType::YesNo, Heading(Message)) != EAppReturnType::Yes) return FReply::Handled();
        }
        if (Action == EStudioAction::Erase)
        {
            const auto* W = Current();
            if (!W || !View->Input->bLibrary) return FReply::Handled();
            Request.EraseProject = W->ProjectId;
            Request.EraseSession = W->SessionId;
            const auto Message = TEXT("Permanently erase all managed windows of this session?\n\n") +
                Label(W->ProjectId) + TEXT("  /  ") + Label(W->SessionId) +
                TEXT("\n\nA deletion record will prevent reimport. External originals, exports and other providers are unaffected.");
            if (FMessageDialog::Open(EAppMsgType::YesNo, Heading(Message)) != EAppReturnType::Yes) return FReply::Handled();
        }
        if (View && View->Input->bLibrary) Request.Filters = View->Filters;
        return Run(MoveTemp(Request));
    }

    void SAnalyticsStudio::Close()
    {
        if (bClosed) return;
        bClosed = true;
        PendingReport.Reset();
        Loader->Discard();
    }

    EActiveTimerReturnType SAnalyticsStudio::Poll(double, float)
    {
        if (bClosed || !Loader->IsBusy()) return EActiveTimerReturnType::Stop;
        FLoadResult Result;
        if (!Loader->Poll(Result)) return EActiveTimerReturnType::Continue;
        // Only move to the saved panel when the matching query actually succeeded.
        const auto Definition = MoveTemp(PendingReport);
        PendingReport.Reset();
        if (Result.bInvalidate) Install({});
        if (Result.bCancelled) Notice = LOCTEXT("Cancelled", "Request cancelled.");
        else if (!Result.Error.IsEmpty()) Notice = Result.Error;
        else if (Result.Export)
        {
            Notice = FText::GetEmpty();
            ConfirmExport(Result);
        }
        else if (Result.bSaved) Notice = LOCTEXT("Saved", "Export saved locally.");
        else if (Result.View)
        {
            Notice = FText::GetEmpty();
            if (Result.Action != EStudioAction::Analyze)
            {
                Files = MoveTemp(PendingFiles);
                if (Files.Num() && Files[0] != FStudioLoader::SamplePath() && Files[0] != FStudioLoader::SamplePath(true))
                {
                    if (bRemember)
                    {
                        GConfig->SetString(Preferences, TEXT("LastFolder"), *FPaths::GetPath(Files[0]), GEditorPerProjectIni);
                        RecentFiles = Files;
                        GConfig->SetArray(Preferences, TEXT("RecentFiles"), RecentFiles, GEditorPerProjectIni);
                    }
                }
                if (Result.Action == EStudioAction::Open)
                    Panel = Files.Num() && Files[0] == FStudioLoader::SamplePath() ? EPanel::Sessions : EPanel::Overview;
            }
            if (Definition.IsSet() && Result.Action == EStudioAction::Analyze)
            {
                Panel = Definition->Panel;
                bByName = Definition->bByName;
                bTable = Definition->bTable;
                bShowFilters = false;
            }
            Install(MoveTemp(Result.View));
        }
        PendingFiles.Reset();
        return EActiveTimerReturnType::Stop;
    }

    void SAnalyticsStudio::Install(std::shared_ptr<const FDashboard> Next)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(EAStudio_RefreshView);
        WindowList->ClearSelection();
        SelectedWindow = INDEX_NONE;
        DrillIndex = INDEX_NONE;
        SessionPane = ESessionPane::Windows;
        ActiveLevel.clear();
        ActiveAttempt.clear();
        bFullWindow = false;
        TablePage = 0;
        bScanning = false;
        Scan = {};
        View = std::move(Next);
        Source = Counts = Scope = Warnings = DrillDescription = FText::GetEmpty();
        if (View)
        {
            TArray<FString> Names;
            for (const auto& Path : Files) Names.Add(FPaths::GetCleanFilename(Path));
            const auto& Input = *View->Input;
            const auto& Snapshot = Data();
            const auto Name = Input.bLibrary ? TEXT("Library   /   ") + FStudioLoader::LibraryPath() : FString::Join(Names, TEXT("   ·   "));
            Source = Heading(Name + TEXT("    ·    ") + Label(Input.ReadUtc));
            Counts = Heading(FString::Printf(TEXT("%d sources    ·    %d accepted    ·    %d rejected    ·    %d duplicates    ·    %d superseded    ·    %d omitted fields    ·    %d windows"),
                int32(Input.Sources), int32(Snapshot.Accepted), int32(Snapshot.Rejected), int32(Snapshot.Duplicates),
                int32(Input.Superseded), int32(Snapshot.IgnoredFields), int32(Snapshot.Windows.size())));
            Warnings = Heading((ErrorSummary(Snapshot) + TEXT("   ") + UTF8_TO_TCHAR(View->Warning.c_str())).TrimStartAndEnd());
            Scope = Heading(Label(View->Scope));
            for (std::size_t I = 0; I < View->Filters.size(); ++I)
                FilterInputs[I]->SetText(Heading(UTF8_TO_TCHAR(View->Filters[I].c_str())));
        }
        if (Panel == EPanel::Sessions) ListWindows();
        else
        {
            WindowRows.Reset();
            WindowList->RequestListRefresh();
            Matches.Reset();
            SetPage(0);
        }
        UpdateReport();
    }

    const FWindow* SAnalyticsStudio::Current() const
    {
        return View && SelectedWindow >= 0 && SelectedWindow < int32(Data().Windows.size()) ?
            &Data().Windows[SelectedWindow] : nullptr;
    }

    TSharedRef<ITableRow> SAnalyticsStudio::WindowRow(FIndex Index, const TSharedRef<STableViewBase>& Owner)
    {
        if (!Index || !View || !WindowRows.Contains(Index))
            return SNew(STableRow<FIndex>, Owner)[ SNew(STextBlock) ];
        const FWindow& W = Data().Windows[*Index];
        const auto& First = W.Events.front();
        const FString WindowName = W.bLegacy ? TEXT("Legacy") : Label(W.CaptureId).Left(8);
        const FString WindowInfo = FString::Printf(TEXT("%s    ·    %s    ·    %d events"),
            *Label(W.SessionId).Left(8), *WindowName, int32(W.Events.size()));
        return SNew(STableRow<FIndex>, Owner).Padding(8)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 10)).Text(Heading(Label(W.ProjectId)))
                .AutoWrapText(true).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 3)
            [
                SNew(STextBlock).AutoWrapText(true).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
                .Text(Heading(WindowInfo + TEXT("   ·   ") + Label(First.Build)))
            ]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(STextBlock).ColorAndOpacity(FSlateColor::UseSubduedForeground())
                .Text(Heading(Label(First.Timestamp).Left(19) + TEXT(" UTC")))
            ]
        ];
    }

    TSharedRef<ITableRow> SAnalyticsStudio::EventRow(FIndex Index, const TSharedRef<STableViewBase>& Owner)
    {
        const FWindow* W = Current();
        if (!W || !Index || *Index < 0 || *Index >= int32(W->Events.size()) || !PageRows.Contains(Index))
            return SNew(STableRow<FIndex>, Owner)[ SNew(STextBlock) ];
        const FEvent& Event = W->Events[*Index];
        const auto Level = Event.Attributes.find("level");
        const FString Context = Level == Event.Attributes.end() ? FString() : Label(Level->second);
        const FText Time = Heading(Label(Event.Timestamp).Mid(11, 8));
        return SNew(STableRow<FIndex>, Owner).Padding(FMargin(7, 5))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 9, 0)
            [
                SNew(STextBlock).ColorAndOpacity(FSlateColor::UseSubduedForeground())
                .Text(Heading(FString::Printf(TEXT("#%lld"), static_cast<long long>(Event.Sequence))))
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
            [
                SNew(STextBlock).Text(Time).ToolTipText(Heading(Label(Event.Timestamp)))
            ]
            + SHorizontalBox::Slot().FillWidth(1)
            [
                SNew(STextBlock).ColorAndOpacity(EventColor(Event)).Text(Heading(Label(Event.Name)))
                .AutoWrapText(true).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
            ]
            + SHorizontalBox::Slot().FillWidth(.48f).HAlign(HAlign_Right)
            [
                SNew(STextBlock).Text(Heading(Context)).AutoWrapText(true)
                .WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
            ]
        ];
    }

    void SAnalyticsStudio::SelectWindow(FIndex Index, ESelectInfo::Type)
    {
        ActiveLevel.clear();
        ActiveAttempt.clear();
        SelectedWindow = Index && WindowRows.Contains(Index) ? *Index : INDEX_NONE;
        if (const FWindow* W = Current())
        {
            FString Info = FString::Printf(TEXT("Whole window   /   %d started    ·    %d won    ·    %d failed    ·    %d unfinished"),
                int32(W->Started), int32(W->Completed), int32(W->Failed), int32(W->Unfinished));
            if (W->Completed + W->Failed)
                Info += FString::Printf(TEXT("    ·    %.1f%% win rate (resolved)"), 100. * W->Completed / (W->Completed + W->Failed));
            if (W->Started)
                Info += FString::Printf(TEXT("    ·    %.1f%% completed (starts)"), 100. * W->Completed / W->Started);
            if (!W->bHasStart) Info += TEXT("    ·    Missing session start");
            if (!W->bHasEnd) Info += TEXT("    ·    Missing session end");
            if (W->Gaps) Info += FString::Printf(TEXT("    ·    %d sequence gaps"), int32(W->Gaps));
            if (W->Unmatched) Info += FString::Printf(TEXT("    ·    %d unmatched"), int32(W->Unmatched));
            if (W->bLegacy) Info += TEXT("    ·    Legacy window, account boundaries unknown");
            if (View)
            {
                const auto It = View->Input->Coverage.find(W->CaptureId);
                if (It != View->Input->Coverage.end())
                    Info += FString::Printf(TEXT("   ·   Capture %.1f s   ·   %d drops"), double(It->second.ElapsedMs) / 1000., int32(It->second.Dropped));
            }
            Summary = Heading(Info);
        }
        else Summary = LOCTEXT("Empty", "No accepted events to display.");
        Filter();
    }

    void SAnalyticsStudio::Filter()
    {
        if (!EventList) return;
        Matches.Reset();
        Scan = {};
        Scan.Term = TCHAR_TO_UTF8(*SearchTerm);
        Scan.Level = ActiveLevel;
        Scan.Attempt = ActiveAttempt;
        Scan.bFullWindow = bFullWindow;
        Scan.bFailuresOnly = bFailures;
        bScanning = Current() != nullptr;
        if (!bScanning) { SetPage(0); return; }
        if (AdvanceScan()) return;

        // Keep a single active timer. A new search simply replaces the outstanding cursor.
        SetPage(0);
        Range = LOCTEXT("Scanning", "Searching timeline…");
        if (!bScanTimer)
        {
            bScanTimer = true;
            RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SAnalyticsStudio::ScanTick));
        }
    }

    bool SAnalyticsStudio::AdvanceScan()
    {
        if (!Scan.Advance(*View, std::size_t(SelectedWindow), Drill(), 4096)) return false;
        bScanning = false;
        if (!Scan.Matches.empty()) Matches.Append(Scan.Matches.data(), int32(Scan.Matches.size()));
        Scan = {};
        SetPage(0);
        return true;
    }

    EActiveTimerReturnType SAnalyticsStudio::ScanTick(double, float)
    {
        if (!bClosed && bScanning && Panel == EPanel::Sessions && Current() && !AdvanceScan())
            return EActiveTimerReturnType::Continue;
        bScanTimer = false;
        return EActiveTimerReturnType::Stop;
    }

    void SAnalyticsStudio::SetPage(int32 Number)
    {
        EventList->ClearSelection();
        PageRows.Reset();
        Page = FMath::Clamp(Number, 0, FMath::Max(0, (Matches.Num() - 1) / PageSize));
        const int32 Begin = Page * PageSize;
        const int32 End = FMath::Min(Begin + PageSize, Matches.Num());
        for (int32 Row = Begin; Row < End; ++Row) PageRows.Add(MakeShared<int32>(Matches[Row]));
        Range = Matches.IsEmpty() ? LOCTEXT("NoMatches", "No matching events") :
            Heading(FString::Printf(TEXT("%d–%d of %d    ·    UTC"), Begin + 1, End, Matches.Num()));
        EventList->RequestListRefresh();
        if (PageRows.IsEmpty()) SelectEvent(nullptr, ESelectInfo::Direct);
        else
        {
            EventList->SetSelection(PageRows[0]);
            EventList->RequestScrollIntoView(PageRows[0]);
        }
    }

    void SAnalyticsStudio::SelectEvent(FIndex Index, ESelectInfo::Type)
    {
        SelectedAttempt.clear();
        SelectedLevel.clear();
        const FWindow* W = Current();
        if (!W || !Index || *Index < 0 || *Index >= int32(W->Events.size()) || !PageRows.Contains(Index))
        {
            Details = W ? LOCTEXT("TryFilter", "Clear the search or disable Failures only to see other events.") : FText::GetEmpty();
            return;
        }
        const FEvent& Event = W->Events[*Index];
        const auto Attempt = Event.Attributes.find("attempt_id");
        const auto Level = Event.Attributes.find("level");
        if (Attempt != Event.Attributes.end() && Level != Event.Attributes.end())
        {
            SelectedAttempt = Attempt->second;
            SelectedLevel = Level->second;
        }
        FString Info = FString::Printf(TEXT("%s\n#%lld    ·    %s\n\nProject\n%s\n\nSession\n%s\n\nCapture\n%s\n\nBuild / Platform / Environment\n%s   ·   %s   ·   %s\n\nAPPROVED FIELDS\n"),
            *Label(Event.Name), static_cast<long long>(Event.Sequence), *Label(Event.Timestamp),
            *Label(Event.ProjectId), *Label(Event.SessionId), *Label(Event.CaptureId),
            *Label(Event.Build), *Label(Event.Platform), *Label(Event.Environment));
        FDateTime First, Now;
        if (FDateTime::ParseIso8601(*Label(W->Events.front().Timestamp), First) &&
            FDateTime::ParseIso8601(*Label(Event.Timestamp), Now))
            Info = FString::Printf(TEXT("From first event    %+.3f s\n"), (Now - First).GetTotalSeconds()) + Info;
        for (const auto& Pair : Event.Attributes)
            Info += TEXT("\n") + Label(Pair.first) + TEXT("     ") + Label(Pair.second);
        if (Event.Attributes.empty()) Info += TEXT("\n—");
        Details = Heading(Info);
    }
}

#undef LOCTEXT_NAMESPACE
