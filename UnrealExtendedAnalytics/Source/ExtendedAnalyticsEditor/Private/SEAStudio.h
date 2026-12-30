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
class SButton;
class FConfigFile;

namespace ExtendedAnalytics
{
    // Geometry is already in Slate units, including the window's DPI transform.
    struct FStudioReportLayout
    {
        explicit FStudioReportLayout(const FGeometry& Geometry)
        {
            const auto Size = Geometry.GetLocalSize();
            bStacked = Size.X < 640.f;
            bSinglePane = Size.X > 0.f && Size.X < 850.f;
            ControlsHeight = FMath::Max(96.f, float(Size.Y) * .42f);
        }
        bool bStacked, bSinglePane;
        float ControlsHeight;
    };

    // A report describes how to query the current source. Never persist a drill index or a recording path.
    struct FStudioReportDefinition
    {
        FFilters Filters;
        EPanel Panel = EPanel::Overview;
        bool bByName = false;
        bool bTable = false;

        void Save(FConfigFile& Config, const FString& Name) const;
        bool Load(const FConfigFile& Config, const FString& Name);
    };

    class SAnalyticsStudio final : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SAnalyticsStudio) {}
        SLATE_END_ARGS()
        void Construct(const FArguments&, TSharedRef<FStudioLoader> InLoader);
        void Close();
        virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

    private:
#if WITH_DEV_AUTOMATION_TESTS
        friend struct FStudioHostTrial;
        friend struct FStudioReportTest;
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
        TArray<TSharedPtr<SButton>> ReportButtons;
        TArray<int32> ReportIndices;
        TOptional<FStudioReportDefinition> PendingReport;
        TSharedPtr<SEditableTextBox> FilterInputs[FilterNames.size()], Preset;
        TSharedPtr<SSearchBox> WindowSearch;
        FString WindowTerm;
        FText Scope, DrillDescription, Recording;
        FString Destinations;
        EPanel Panel = EPanel::Overview;
        EPanel ReturnPanel = EPanel::Overview;
        int32 DrillIndex = INDEX_NONE;
        int32 TablePage = 0;
        bool bByName = false, bTable = false, bFullWindow = false, bShowFilters = false;
        enum class ESessionPane { Windows, Events, Details };
        ESessionPane SessionPane = ESessionPane::Windows;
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
        TSharedRef<SWidget> Controls();
        FStudioReportLayout Layout() const { return FStudioReportLayout(GetCachedGeometry()); }
        EVisibility PaneVisibility(ESessionPane Pane) const;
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
        FReply ChangePage(int32 Delta);
        FReply BackToReport();
        FReply FocusRow(int32 Position);
        TSharedRef<SWidget> ReportCells(const FText& Metric, const FText& Value, const FText& Windows, bool bHeader) const;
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
