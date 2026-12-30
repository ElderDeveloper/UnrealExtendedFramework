// Copyright Moon Punch Games. All Rights Reserved.
#include "SEAStudio.h"

#include "EAStudioSettings.h"
#include "Analytics/EFAnalyticsSettings.h"
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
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
        Source = LOCTEXT("Start", "Open a Foundation .jsonl recording or explore the two-session sample.");
        Details = LOCTEXT("Hint", "Select an event to inspect its approved fields.");
        ChildSlot
        [
            SNew(SVerticalBox)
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
            + SVerticalBox::Slot().FillHeight(1).Padding(6)
            [
                SNew(SSplitter)
                + SSplitter::Slot().Value(.23f)
                [
                    SNew(SVerticalBox)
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
                + SSplitter::Slot().Value(.51f)[ Timeline() ]
                + SSplitter::Slot().Value(.26f)[ Inspector() ]
            ]
        ];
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
                SNew(SButton).Text(LOCTEXT("Example", "Open sample")).IsEnabled_Lambda(Idle)
                .OnClicked_Lambda([this]() { return Open({ FStudioLoader::SamplePath() }, true); })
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
                .Visibility_Lambda([this]() { return Loader->IsBusy() ? EVisibility::Visible : EVisibility::Collapsed; })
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
                SNew(SButton).Text(LOCTEXT("Clear", "Clear preview")).IsEnabled_Lambda(Idle)
                .OnClicked_Lambda([this]()
                {
                    Files.Reset();
                    Install(FSnapshot{});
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
        if (GConfig->GetString(Preferences, TEXT("LastFolder"), Recent, GEditorPerProjectIni) &&
            IFileManager::Get().DirectoryExists(*Recent)) Root = MoveTemp(Recent);
        if (!IFileManager::Get().DirectoryExists(*Root)) Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
        TArray<FString> Paths;
        const void* Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
        if (Desktop->OpenFileDialog(Parent, TEXT("Open analytics sessions"), Root, TEXT(""),
                TEXT("Session recordings (*.jsonl)|*.jsonl"), EFileDialogFlags::Multiple, Paths) && !Paths.IsEmpty())
            return Open(MoveTemp(Paths), !bLive);
        return FReply::Handled();
    }

    FReply SAnalyticsStudio::Open(TArray<FString> Paths, bool bSealed)
    {
        if (bClosed || Loader->IsBusy()) return FReply::Handled();
        const FString Fallback = Project->GetText().ToString().TrimStartAndEnd();
        if (Loader->Start(Paths, Fallback, bSealed, Notice))
        {
            PendingFiles = MoveTemp(Paths);
            Notice = LOCTEXT("Reading", "Reading recordings locally…");
            RegisterActiveTimer(.05f, FWidgetActiveTimerDelegate::CreateSP(this, &SAnalyticsStudio::Poll));
        }
        return FReply::Handled();
    }

    void SAnalyticsStudio::Close()
    {
        if (bClosed) return;
        bClosed = true;
        Loader->Discard();
    }

    EActiveTimerReturnType SAnalyticsStudio::Poll(double, float)
    {
        if (bClosed || !Loader->IsBusy()) return EActiveTimerReturnType::Stop;
        FLoadResult Result;
        if (!Loader->Poll(Result)) return EActiveTimerReturnType::Continue;
        if (Result.bCancelled)
            Notice = LOCTEXT("Cancelled", "Import cancelled. The preview is unchanged.");
        else if (!Result.Error.IsEmpty())
            Notice = Result.Error;
        else
        {
            Notice = FText::GetEmpty();
            Files = MoveTemp(PendingFiles);
            if (Files.Num() && Files[0] != FStudioLoader::SamplePath())
                GConfig->SetString(Preferences, TEXT("LastFolder"), *FPaths::GetPath(Files[0]), GEditorPerProjectIni);
            Install(MoveTemp(Result.Data));
        }
        PendingFiles.Reset();
        return EActiveTimerReturnType::Stop;
    }

    void SAnalyticsStudio::Install(FSnapshot&& Data)
    {
        WindowList->ClearSelection();
        SelectedWindow = INDEX_NONE;
        WindowRows.Reset();
        Preview = MoveTemp(Data);
        TArray<FString> Names;
        for (const auto& Path : Files) Names.Add(FPaths::GetCleanFilename(Path));
        Source = Heading(FString::Join(Names, TEXT("   ·   ")));
        Counts = Heading(FString::Printf(TEXT("%d accepted    ·    %d rejected    ·    %d duplicates    ·    %d omitted fields    ·    %d windows"),
            int32(Preview.Accepted), int32(Preview.Rejected), int32(Preview.Duplicates),
            int32(Preview.IgnoredFields), int32(Preview.Windows.size())));
        Warnings = Heading(ErrorSummary(Preview));
        for (int32 Index = 0; Index < int32(Preview.Windows.size()); ++Index)
            WindowRows.Add(MakeShared<int32>(Index));
        WindowList->RequestListRefresh();
        if (WindowRows.IsEmpty()) SelectWindow(nullptr, ESelectInfo::Direct);
        else
        {
            WindowList->SetSelection(WindowRows[0]);
            WindowList->RequestScrollIntoView(WindowRows[0]);
        }
    }

    const FWindow* SAnalyticsStudio::Current() const
    {
        return WindowRows.IsValidIndex(SelectedWindow) ? &Preview.Windows[SelectedWindow] : nullptr;
    }

    TSharedRef<ITableRow> SAnalyticsStudio::WindowRow(FIndex Index, const TSharedRef<STableViewBase>& Owner)
    {
        if (!Index || !WindowRows.IsValidIndex(*Index) || WindowRows[*Index] != Index)
            return SNew(STableRow<FIndex>, Owner)[ SNew(STextBlock) ];
        const FWindow& W = Preview.Windows[*Index];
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
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 3)
            [
                SNew(STextBlock).AutoWrapText(true).Text(Heading(WindowInfo))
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
            ]
            + SHorizontalBox::Slot().FillWidth(.48f).HAlign(HAlign_Right)
            [
                SNew(STextBlock).Text(Heading(Context))
            ]
        ];
    }

    void SAnalyticsStudio::SelectWindow(FIndex Index, ESelectInfo::Type)
    {
        SelectedWindow = Index && WindowRows.IsValidIndex(*Index) && WindowRows[*Index] == Index ? *Index : INDEX_NONE;
        if (const FWindow* W = Current())
        {
            FString Info = FString::Printf(TEXT("Attempts   %d started    ·    %d won    ·    %d failed    ·    %d unfinished"),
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
            Summary = Heading(Info);
        }
        else Summary = LOCTEXT("Empty", "No accepted events to display.");
        Filter();
    }

    void SAnalyticsStudio::Filter()
    {
        if (!EventList) return;
        Matches.Reset();
        if (const FWindow* W = Current())
        {
            const std::string Term(TCHAR_TO_UTF8(*SearchTerm));
            for (int32 Index = 0; Index < int32(W->Events.size()); ++Index)
            {
                const FEvent& Event = W->Events[Index];
                if (bFailures && Event.Name != "level_failed") continue;
                bool bMatch = Term.empty() || Event.Name.find(Term) != std::string::npos;
                if (!bMatch)
                {
                    for (const auto& Pair : Event.Attributes)
                    {
                        if (Pair.second.find(Term) == std::string::npos) continue;
                        bMatch = true;
                        break;
                    }
                }
                if (bMatch) Matches.Add(Index);
            }
        }
        SetPage(0);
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
        const FWindow* W = Current();
        if (!W || !Index || *Index < 0 || *Index >= int32(W->Events.size()) || !PageRows.Contains(Index))
        {
            Details = W ? LOCTEXT("TryFilter", "Clear the search or disable Failures only to see other events.") : FText::GetEmpty();
            return;
        }
        const FEvent& Event = W->Events[*Index];
        FString Info = FString::Printf(TEXT("%s\n#%lld    ·    %s\n\nProject\n%s\n\nSession\n%s\n\nCapture\n%s\n\nBuild / Platform / Environment\n%s   ·   %s   ·   %s\n\nAPPROVED FIELDS\n"),
            *Label(Event.Name), static_cast<long long>(Event.Sequence), *Label(Event.Timestamp),
            *Label(Event.ProjectId), *Label(Event.SessionId), *Label(Event.CaptureId),
            *Label(Event.Build), *Label(Event.Platform), *Label(Event.Environment));
        for (const auto& Pair : Event.Attributes)
            Info += TEXT("\n") + Label(Pair.first) + TEXT("     ") + Label(Pair.second);
        if (Event.Attributes.empty()) Info += TEXT("\n—");
        Details = Heading(Info);
    }
}

#undef LOCTEXT_NAMESPACE
