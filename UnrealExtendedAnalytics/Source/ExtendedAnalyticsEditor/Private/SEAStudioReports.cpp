// Copyright Moon Punch Games. All Rights Reserved.
#include "SEAStudio.h"

#include "EAStudioSettings.h"
#include "Analytics/EFAnalyticsSettings.h"
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace ExtendedAnalytics::StudioReportsPrivate
{
    static FString Display(const std::string& Value) { return UTF8_TO_TCHAR(Value.c_str()); }
    static FText Title(const FString& Value) { return FText::FromString(Value); }
    static FText EntryText(const std::string& Value) { return Title(Display(Value)); }

    static bool ProfileName(const FString& Name)
    {
        if (Name.IsEmpty() || Name.Len() > 32) return false;
        for (const auto C : Name)
            if (!FChar::IsAlnum(C) && C != '-' && C != '_') return false;
        return true;
    }

    static FString JoinLimited(const std::set<std::string>& Values)
    {
        TArray<FString> Parts;
        for (const auto& Value : Values)
        {
            if (Parts.Num() == 12)
            {
                Parts.Add(TEXT("…"));
                break;
            }
            Parts.Add(Display(Value));
        }
        return Parts.IsEmpty() ? FString(TEXT("—")) : FString::Join(Parts, TEXT(", "));
    }
}

namespace ExtendedAnalytics
{
    using namespace StudioReportsPrivate;

    TSharedRef<SWidget> SAnalyticsStudio::Navigation()
    {
        auto Bar = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(5, 5));
        for (std::size_t I = 0; I < PanelNames.size(); ++I)
        {
            const auto Next = static_cast<EPanel>(I);
            Bar->AddSlot()
            [
                SNew(SButton).Text(EntryText(PanelNames[I]))
                .ButtonColorAndOpacity_Lambda([this, Next]()
                {
                    return Panel == Next ? FLinearColor(.10f, .64f, .77f) : FLinearColor::White;
                })
                .OnClicked_Lambda([this, Next]() { Navigate(Next); return FReply::Handled(); })
            ];
        }
        Bar->AddSlot()
        [
            SNew(SButton).Text(Title(TEXT("Filters…")))
            .OnClicked_Lambda([this]() { bShowFilters = !bShowFilters; return FReply::Handled(); })
        ];
        Bar->AddSlot()
        [
            SNew(SButton).Text(Title(TEXT("Source details")))
            .IsEnabled_Lambda([this]() { return bool(View); })
            .OnClicked_Lambda([this]()
            {
                FMessageDialog::Open(EAppMsgType::Ok, PreviewSummary());
                return FReply::Handled();
            })
        ];
        for (auto Action : {EStudioAction::Csv, EStudioAction::Jsonl})
        {
            Bar->AddSlot()
            [
                SNew(SButton).Text(Title(Action == EStudioAction::Csv ? TEXT("Export CSV…") : TEXT("Export JSONL…")))
                .IsEnabled_Lambda([this]() { return View && !View->Input->bLive && View->Report.Events && !Loader->IsBusy(); })
                .OnClicked_Lambda([this, Action]() { return Export(Action); })
            ];
        }
        return Bar;
    }

    TSharedRef<SWidget> SAnalyticsStudio::FilterBar()
    {
        auto Bar = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 4))
            .IsEnabled_Lambda([this]() { return !Loader->IsBusy(); });
        for (std::size_t I = 0; I < FilterNames.size(); ++I)
        {
            const FString Hint = I == 10 ? TEXT("any / complete / partial") :
                I == 11 ? TEXT("level_started > level_completed") :
                I >= 7 && I <= 9 ? TEXT("YYYY-MM-DD or UTC") : I == 12 ? TEXT("No limit") :
                I == 0 ? TEXT("First project") : I == 2 ? TEXT("Optional") : TEXT("All");
            Bar->AddSlot()
            [
                SNew(SBox).WidthOverride(I == 11 ? 290.f : I >= 7 && I <= 10 ? 166.f : 122.f)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()[ SNew(STextBlock).Text(EntryText(FilterNames[I])) ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SAssignNew(FilterInputs[I], SEditableTextBox).HintText(Title(Hint))
                        .ToolTipText(Title(I == 11 ? TEXT("Ordered steps. Example: level_started > level_failed[reason=fall]") : Hint))
                        .OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type Reason)
                        {
                            if (Reason == ETextCommit::OnEnter) ApplyFilters();
                        })
                    ]
                ]
            ];
        }
        Bar->AddSlot().VAlign(VAlign_Bottom)
        [
            SNew(SButton).Text(Title(TEXT("Apply"))).OnClicked(this, &SAnalyticsStudio::ApplyFilters)
        ];
        Bar->AddSlot().VAlign(VAlign_Bottom)
        [
            SNew(SButton).Text(Title(TEXT("Reset")))
            .OnClicked_Lambda([this]()
            {
                for (auto& Input : FilterInputs) Input->SetText(FText::GetEmpty());
                Search->SetText(FText::GetEmpty());
                WindowSearch->SetText(FText::GetEmpty());
                bFailures = false;
                GConfig->SetBool(TEXT("ExtendedAnalytics.Studio"), TEXT("FailuresOnly"), false, GEditorPerProjectIni);
                return ApplyFilters();
            })
        ];
        Bar->AddSlot().VAlign(VAlign_Bottom)
        [
            SNew(SBox).WidthOverride(125)
            [
                SAssignNew(Preset, SEditableTextBox).HintText(Title(TEXT("Preset name")))
            ]
        ];
        for (bool bSave : {true, false})
            Bar->AddSlot().VAlign(VAlign_Bottom)
            [
                SNew(SButton).Text(Title(bSave ? TEXT("Save preset") : TEXT("Load preset")))
                .OnClicked_Lambda([this, bSave]() { return PresetAction(bSave); })
            ];
        return Bar;
    }

    FReply SAnalyticsStudio::ApplyFilters()
    {
        if (!View)
        {
            Notice = Title(TEXT("Open a sample, a recording or the library before applying filters."));
            return FReply::Handled();
        }
        FStudioRequest Request;
        Request.Action = EStudioAction::Analyze;
        for (std::size_t I = 0; I < FilterNames.size(); ++I)
            Request.Filters[I] = TCHAR_TO_UTF8(*FilterInputs[I]->GetText().ToString().TrimStartAndEnd());
        return Run(MoveTemp(Request));
    }

    FReply SAnalyticsStudio::PresetAction(bool bSave)
    {
        const FString Name = Preset->GetText().ToString().TrimStartAndEnd();
        if (!ProfileName(Name))
        {
            Notice = Title(TEXT("Preset names use 1–32 letters, digits, underscores or dashes."));
            return FReply::Handled();
        }
        const auto Section = TEXT("ExtendedAnalytics.Studio.Preset1.") + Name;
        if (bSave)
        {
            if (!View) return FReply::Handled();
            for (std::size_t I = 0; I < FilterNames.size(); ++I)
                GConfig->SetString(*Section, *FString::FromInt(int32(I)), *Display(View->Filters[I]), GEditorPerProjectIni);
            Notice = Title(TEXT("Saved the applied filters to local editor preferences."));
            return FReply::Handled();
        }
        FString Value;
        if (!GConfig->GetString(*Section, TEXT("0"), Value, GEditorPerProjectIni))
        {
            Notice = Title(TEXT("No local preset with that name."));
            return FReply::Handled();
        }
        for (std::size_t I = 0; I < FilterNames.size(); ++I)
        {
            Value.Reset();
            GConfig->GetString(*Section, *FString::FromInt(int32(I)), Value, GEditorPerProjectIni);
            FilterInputs[I]->SetText(Title(Value));
        }
        return ApplyFilters();
    }

    FText SAnalyticsStudio::PreviewSummary() const
    {
        if (!View) return FText::GetEmpty();
        const auto& Input = *View->Input;
        const auto& Inventory = Input.Inventory;
        FString Info = Counts.ToString() + TEXT("\n") + Warnings.ToString() +
            TEXT("\n\nProjects    ") + JoinLimited(Inventory.Projects) +
            TEXT("\nBuilds    ") + JoinLimited(Inventory.Builds) +
            TEXT("\nPlatforms    ") + JoinLimited(Inventory.Platforms) +
            TEXT("\nEnvironments    ") + JoinLimited(Inventory.Environments) +
            TEXT("\nLevels    ") + JoinLimited(Inventory.Levels) +
            TEXT("\nApproved fields    ") + JoinLimited(Inventory.Fields) +
            TEXT("\nUTC range    ") + Display(Inventory.First) + TEXT("  —  ") + Display(Inventory.Last) +
            TEXT("\nLegacy mapping v1. Source labels are unverified.");
        if (!Input.bLibrary)
        {
            Info += FString::Printf(TEXT("\nSelected input    %lld bytes"), static_cast<long long>(Input.Bytes));
            for (const auto& Path : Files) Info += TEXT("\n") + FPaths::GetPath(Path);
        }
        else Info += TEXT("\n") + FStudioLoader::LibraryPath();
        const auto* Config = UEFAnalyticsSettings::Get();
        Info += TEXT("\n\nFoundation destinations and configured forwarding");
        if (Config->bFileSink || !Config->HttpEndpoint.IsEmpty() || Config->bLogSink)
            Info += TEXT("\nAdditional File, HTTP or Log output configured. Check independent copies.");
        if (Config->ForwardedMessageChannels.Num()) Info += TEXT("\nMessage forwarding configured. Avoid duplicate helper calls.");
        if (!Destinations.IsEmpty()) Info += TEXT("\n") + Destinations;
        Info += TEXT("\nCheck active sinks per game instance in Extended.Status. Other SDK state is unknown.");
        return Title(Info);
    }

    FReply SAnalyticsStudio::Export(EStudioAction Action)
    {
        FStudioRequest Request;
        Request.Action = Action;
        return Run(MoveTemp(Request));
    }

    void SAnalyticsStudio::ConfirmExport(const FLoadResult& Result)
    {
        if (!View || !Result.Export) return;
        const bool bCsv = Result.Action == EStudioAction::Csv;
        const auto& Plan = *Result.Export;
        const FString Intro = bCsv ? TEXT("Aggregates for the applied filters") : TEXT("Approved version 1 events for the applied filters");
        TArray<FString> Fields;
        for (const auto& Key : Plan.Fields) Fields.Add(Display(Key));
        const FString Message = Intro + TEXT("\n") + Scope.ToString() +
            TEXT("\nDrill-down and timeline search are display only. Comparison build B is excluded.") +
            FString::Printf(TEXT("\n\n%d rows   /   %d omitted fields   /   %d legacy events excluded"),
                int32(Plan.Rows), int32(Plan.OmittedFields), int32(Plan.ExcludedLegacy)) +
            TEXT("\nFields    ") + FString::Join(Fields, TEXT(", ")) +
            TEXT("\n\nExports are separate copies outside managed history. Continue?");
        if (FMessageDialog::Open(EAppMsgType::YesNo, Title(Message)) != EAppReturnType::Yes) return;
        auto* Desktop = FDesktopPlatformModule::Get();
        TArray<FString> Paths;
        if (!Desktop || !Desktop->SaveFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared()),
            TEXT("Export selected analytics"), FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()),
            bCsv ? TEXT("Analytics.csv") : TEXT("Analytics.jsonl"),
            bCsv ? TEXT("CSV (*.csv)|*.csv") : TEXT("JSONL (*.jsonl)|*.jsonl"),
            EFileDialogFlags::None, Paths) || Paths.Num() != 1) return;
        FStudioRequest Request;
        Request.Action = Result.Action;
        Request.Destination = Paths[0];
        Run(MoveTemp(Request));
    }

    TSharedRef<SWidget> SAnalyticsStudio::BrowseReports()
    {
        return SAssignNew(ReportBox, SScrollBox);
    }

    void SAnalyticsStudio::Navigate(EPanel Next)
    {
        Panel = Next;
        TablePage = 0;
        if (Next == EPanel::Sessions) SetDrill(Next, INDEX_NONE);
        else UpdateReport();
    }

    void SAnalyticsStudio::UpdateReport()
    {
        ReportBox->ClearChildren();
        ReportBox->ScrollToStart();
        const auto Note = [this](FString Content)
        {
            ReportBox->AddSlot().Padding(12, 6)
            [
                SNew(STextBlock).Text(Title(Content)).AutoWrapText(true)
            ];
        };
        if (!View)
        {
            Note(TEXT("Choose Report sample to compare two playtest builds, or Library to open your own recordings."));
            return;
        }
        if (Panel == EPanel::Sessions) return;
        const auto& Rows = View->Tables[static_cast<std::size_t>(Panel)];
        if (Panel == EPanel::Comparison && Rows.empty())
        {
            Note(TEXT("Open Filters, enter two distinct build labels under Build and Compare with, then Apply. The report sample uses A and B."));
            return;
        }
        if (Panel == EPanel::Funnels)
            Note(TEXT("Capture windows   /   Strict sequence order   /   One match per event. Legacy boundaries are unknown."));
        if (Panel == EPanel::Economy) Note(TEXT("Integer base units, grouped by currency and scale. Net flow excludes any opening balance."));
        if (Rows.empty() || (!View->Report.Events && Panel != EPanel::Comparison))
            Note(TEXT("No matching data. Use Source details to check the available labels or reset the filters."));
        if (Rows.empty()) return;
        TArray<int32> Order;
        for (int32 I = 0; I < int32(Rows.size()); ++I) Order.Add(I);
        if (bByName && Panel != EPanel::Funnels && Panel != EPanel::Comparison)
            Order.StableSort([&Rows](int32 A, int32 B) { return Rows[A].Label < Rows[B].Label; });
        const int32 Begin = TablePage * ReportPageSize;
        const int32 End = FMath::Min(Begin + ReportPageSize, Order.Num());
        ReportBox->AddSlot().Padding(10, 4)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
            [
                SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                .Text(EntryText(PanelNames[static_cast<std::size_t>(Panel)]))
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(5, 0)
            [
                SNew(SButton).Text(Title(bByName ? TEXT("Default order") : TEXT("Sort by name")))
                .IsEnabled(Panel != EPanel::Funnels && Panel != EPanel::Comparison)
                .OnClicked_Lambda([this]() { bByName = !bByName; TablePage = 0; UpdateReport(); return FReply::Handled(); })
            ]
            + SHorizontalBox::Slot().AutoWidth()
            [
                SNew(SButton).Text(Title(TEXT("Previous"))).IsEnabled(TablePage > 0)
                .OnClicked_Lambda([this]() { --TablePage; UpdateReport(); return FReply::Handled(); })
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6, 0)
            [
                SNew(STextBlock).Text(Title(FString::Printf(TEXT("%d–%d of %d"), Begin + 1, End, Order.Num())))
            ]
            + SHorizontalBox::Slot().AutoWidth()
            [
                SNew(SButton).Text(Title(TEXT("Next"))).IsEnabled(End < Order.Num())
                .OnClicked_Lambda([this]() { ++TablePage; UpdateReport(); return FReply::Handled(); })
            ]
        ];
        for (int32 I = Begin; I < End; ++I)
        {
            const auto Index = Order[I];
            const auto& Row = Rows[Index];
            const auto Width = FMath::Clamp(float(Row.Fraction.value_or(0)), 0.f, 1.f);
            ReportBox->AddSlot().Padding(10, 3)
            [
                SNew(SButton).ContentPadding(FMargin(12, 9)).HAlign(HAlign_Fill)
                .OnClicked_Lambda([this, Index]()
                {
                    if (View && Panel != EPanel::Sessions)
                    {
                        const auto& CurrentRows = View->Tables[static_cast<std::size_t>(Panel)];
                        if (Index < int32(CurrentRows.size()) && !CurrentRows[Index].Windows.empty()) SetDrill(Panel, Index);
                    }
                    return FReply::Handled();
                })
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(.30f).Padding(0, 0, 10, 0)
                        [
                            SNew(STextBlock).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
                            .Text(EntryText(Row.Label))
                        ]
                        + SHorizontalBox::Slot().FillWidth(.60f)
                        [
                            SNew(STextBlock).AutoWrapText(true).Text(EntryText(Row.Detail))
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(8, 0)
                        [
                            SNew(STextBlock).Text(Title(Row.Windows.empty() ? FString() :
                                FString::Printf(TEXT("%d  ›"), int32(Row.Windows.size()))))
                            .ToolTipText(Title(TEXT("Inspect contributing windows")))
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
                    [
                        SNew(SBox).HeightOverride(5)
                        .Visibility(Row.Fraction ? EVisibility::Visible : EVisibility::Collapsed)
                        [
                            SNew(SProgressBar).Percent(Width).FillColorAndOpacity(FLinearColor(.15f, .74f, .87f))
                        ]
                    ]
                ]
            ];
        }
    }

    TSharedRef<SWidget> SAnalyticsStudio::SessionBar()
    {
        return SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 4))
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(Title(TEXT("Back to report")))
                .Visibility_Lambda([this]() { return Drill() ? EVisibility::Visible : EVisibility::Collapsed; })
                .OnClicked_Lambda([this]() { Panel = ReturnPanel; UpdateReport(); return FReply::Handled(); })
            ]
            + SWrapBox::Slot()
            [
                SNew(SBox).WidthOverride(210)
                [
                    SAssignNew(WindowSearch, SSearchBox).HintText(Title(TEXT("Session, capture or build")))
                    .DelayChangeNotificationsWhileTyping(true)
                    .OnTextChanged_Lambda([this](const FText& Query)
                    {
                        WindowTerm = Query.ToString().TrimStartAndEnd();
                        ListWindows();
                    })
                ]
            ]
            + SWrapBox::Slot()
            [
                SNew(SButton).Text(Title(TEXT("Erase session…")))
                .IsEnabled_Lambda([this]() { return Current() && View->Input->bLibrary && !Loader->IsBusy(); })
                .OnClicked_Lambda([this]() { return Library(EStudioAction::Erase); })
            ]
            + SWrapBox::Slot()
            [
                SNew(SCheckBox)
                .IsChecked_Lambda([this]() { return bFullWindow ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                .OnCheckStateChanged_Lambda([this](ECheckBoxState State)
                {
                    bFullWindow = State == ECheckBoxState::Checked;
                    Filter();
                })
                [ SNew(STextBlock).Text(Title(TEXT("Full window"))) ]
            ]
            + SWrapBox::Slot().VAlign(VAlign_Center)
            [
                SNew(STextBlock).Text_Lambda([this]() { return DrillDescription; })
            ];
    }

    const FDrillRow* SAnalyticsStudio::Drill() const
    {
        if (!View || DrillIndex < 0) return nullptr;
        const auto& Rows = View->Tables[static_cast<std::size_t>(ReturnPanel)];
        return DrillIndex < int32(Rows.size()) ? &Rows[DrillIndex] : nullptr;
    }

    void SAnalyticsStudio::SetDrill(EPanel Origin, int32 Index)
    {
        Panel = EPanel::Sessions;
        ReturnPanel = Origin;
        DrillIndex = Index;
        bFullWindow = false;
        const auto* Row = Drill();
        DrillDescription = Row ? EntryText(Row->Label) : FText::GetEmpty();
        if (Row)
        {
            SearchTerm.Reset();
            WindowTerm.Reset();
            WindowSearch->SetText(FText::GetEmpty());
            Search->SetText(FText::GetEmpty());
            bFailures = false;
        }
        ListWindows();
    }

    void SAnalyticsStudio::ListWindows()
    {
        if (!WindowList || !EventList) return;
        WindowList->ClearSelection();
        SelectedWindow = INDEX_NONE;
        WindowRows.Reset();
        if (View)
        {
            const auto* Row = Drill();
            for (const auto I : (Row ? Row->Windows : View->Report.WindowIndices))
            {
                if (I >= Data().Windows.size()) continue;
                const auto& W = Data().Windows[I];
                if (!WindowTerm.IsEmpty() && !Display(W.SessionId).Contains(WindowTerm) &&
                    !Display(W.CaptureId).Contains(WindowTerm) && !Display(W.Events.front().Build).Contains(WindowTerm)) continue;
                WindowRows.Add(MakeShared<int32>(int32(I)));
            }
        }
        WindowList->RequestListRefresh();
        if (WindowRows.IsEmpty()) SelectWindow(nullptr, ESelectInfo::Direct);
        else
        {
            WindowList->SetSelection(WindowRows[0]);
            WindowList->RequestScrollIntoView(WindowRows[0]);
        }
    }
}
