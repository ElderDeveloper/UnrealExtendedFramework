// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EAStudioLoader.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class SEditableTextBox;
class SSearchBox;
class SVerticalBox;
class SScrollBox;
class SSplitter;

namespace ExtendedAnalytics
{
    class SAnalyticsStudio final : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SAnalyticsStudio) {}
        SLATE_END_ARGS()
        void Construct(const FArguments&, TSharedRef<FStudioLoader> InLoader);
        void Close();

    private:
#if WITH_DEV_AUTOMATION_TESTS
        friend struct FStudioHostTrial;
#endif
        using FIndex = TSharedPtr<int32>;
        using FList = SListView<FIndex>;
        static constexpr int32 PageSize = 250;

        TSharedPtr<FStudioLoader> Loader;
        TSharedPtr<SEditableTextBox> Project;
        TSharedPtr<SSearchBox> Search;
        TSharedPtr<FList> WindowList, EventList;
        TSharedPtr<SSplitter> SessionColumns;
        TArray<FIndex> WindowRows, PageRows;
        TArray<int32> Matches;
        FTimelineScan Scan;
        bool bScanning = false, bScanTimer = false;
        TArray<FString> PendingFiles, Files;
        std::shared_ptr<const FDashboard> View;
        TSharedPtr<SScrollBox> ReportBox;
        TSharedPtr<SEditableTextBox> FilterInputs[FilterNames.size()], Preset;
        TSharedPtr<SSearchBox> WindowSearch;
        FString WindowTerm;
        FText Scope, DrillDescription, Recording;
        FString Destinations;
        EPanel Panel = EPanel::Overview;
        EPanel ReturnPanel = EPanel::Overview;
        int32 DrillIndex = INDEX_NONE;
        int32 TablePage = 0;
        bool bByName = false, bFullWindow = false, bShowFilters = false;
        static constexpr int32 ReportPageSize = 24;
        FString SearchTerm;
        std::string ActiveLevel, ActiveAttempt, SelectedLevel, SelectedAttempt;
        bool bRemember = false;
        TArray<FString> RecentFiles;
        FText Source, Counts, Warnings, Notice, Summary, Details, Range;
        int32 SelectedWindow = INDEX_NONE;
        int32 Page = 0;
        bool bClosed = false;
        bool bLive = false;
        bool bFailures = false;

        TSharedRef<SWidget> Toolbar();
        void ForgetFiles();
        void SaveColumnWidths();
        TSharedRef<SWidget> Timeline();
        TSharedRef<SWidget> Inspector();
        TSharedRef<ITableRow> WindowRow(FIndex Index, const TSharedRef<STableViewBase>& Owner);
        TSharedRef<ITableRow> EventRow(FIndex Index, const TSharedRef<STableViewBase>& Owner);
        FReply PickFiles();
        FReply Open(TArray<FString> Paths, bool bSealed);
        EActiveTimerReturnType RefreshRecording(double Time, float Interval);
        EActiveTimerReturnType Poll(double Time, float Interval);
        FReply Run(FStudioRequest Request);
        FReply Library(EStudioAction Action);
        FReply PickFolder();
        FReply ApplyFilters();
        FReply PresetAction(bool bSave);
        void ConfirmExport(const FLoadResult& Result);
        FReply Export(EStudioAction Action);
        FText PreviewSummary() const;
        TSharedRef<SWidget> FilterBar();
        TSharedRef<SWidget> Navigation();
        TSharedRef<SWidget> SessionBar();
        TSharedRef<SWidget> BrowseReports();
        void Install(std::shared_ptr<const FDashboard> Data);
        void UpdateReport();
        void Navigate(EPanel Next);
        void SetDrill(EPanel Origin, int32 Index);
        void ListWindows();
        const FDrillRow* Drill() const;
        const FSnapshot& Data() const { return View->Input->Snapshot; }
        void Filter();
        bool AdvanceScan();
        EActiveTimerReturnType ScanTick(double Time, float Interval);
        void SetPage(int32 Number);
        void SelectWindow(FIndex Index, ESelectInfo::Type);
        void SelectEvent(FIndex Index, ESelectInfo::Type);
        const FWindow* Current() const;
    };
}
