// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EAStudioLoader.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class SEditableTextBox;
class SSearchBox;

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
        using FIndex = TSharedPtr<int32>;
        using FList = SListView<FIndex>;
        static constexpr int32 PageSize = 250;

        TSharedPtr<FStudioLoader> Loader;
        TSharedPtr<SEditableTextBox> Project;
        TSharedPtr<SSearchBox> Search;
        TSharedPtr<FList> WindowList, EventList;
        TArray<FIndex> WindowRows, PageRows;
        TArray<int32> Matches;
        TArray<FString> PendingFiles, Files;
        FSnapshot Preview;
        FString SearchTerm;
        FText Source, Counts, Warnings, Notice, Summary, Details, Range;
        int32 SelectedWindow = INDEX_NONE;
        int32 Page = 0;
        bool bClosed = false;
        bool bLive = false;
        bool bFailures = false;

        TSharedRef<SWidget> Toolbar();
        TSharedRef<SWidget> Timeline();
        TSharedRef<SWidget> Inspector();
        TSharedRef<ITableRow> WindowRow(FIndex Index, const TSharedRef<STableViewBase>& Owner);
        TSharedRef<ITableRow> EventRow(FIndex Index, const TSharedRef<STableViewBase>& Owner);
        FReply PickFiles();
        FReply Open(TArray<FString> Paths, bool bSealed);
        EActiveTimerReturnType Poll(double Time, float Interval);
        void Install(FSnapshot&& Data);
        void Filter();
        void SetPage(int32 Number);
        void SelectWindow(FIndex Index, ESelectInfo::Type);
        void SelectEvent(FIndex Index, ESelectInfo::Type);
        const FWindow* Current() const;
    };
}
