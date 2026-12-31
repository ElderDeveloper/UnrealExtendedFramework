// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SComboBox.h"

class FJsonObject;
extern const FName PerfSentinelReportTabName;

/** Read-only, generation-aware report browser. The query service owns worker and process lifetimes. */
class SPerfSentinelReportView : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPerfSentinelReportView) {}
	SLATE_END_ARGS()

	virtual ~SPerfSentinelReportView() override;
	void Construct(const FArguments& InArgs);
	void RefreshReport();
	bool OpenPlaytest(const FString& RunId);

private:
	using FChoice = TSharedPtr<FString>;
	using FObject = TSharedPtr<FJsonObject>;
	FReply HandleRefresh();
	FReply HandleOpenReport();
	FReply HandleOpenFolder();
	FReply HandleHome();
	FReply HandleAnalyze();
	void AddInspectorLink(const FObject& Row, const FObject& Record);
	FReply FetchPage(bool bForward);
	void SessionSelected(FChoice Item, ESelectInfo::Type Selection);
	void TableSelected(FChoice Item, ESelectInfo::Type Selection);
	void ListSessions(int32 Offset);
	void ResetReport();
	void ReadSession();
	void ReadTable(const FString& Table, const FObject& Filter = nullptr);
	void Submit(const FString& Operation, const TSharedRef<FJsonObject>& Request);
	void CancelPending();
	EActiveTimerReturnType Poll(double Time, float DeltaTime);
	void Receive(const FString& Operation, const FObject& Data);
	void DisplayReport(const FObject& Root);
	void DisplayPage(const FObject& Data);
	void AddMessage(const FText& Message);
	void AddLink(const FString& Label, const FString& Table, const FObject& Filter = nullptr);
	void AddNavigation();

	TSharedPtr<class STextBlock> StatusText;
	TSharedPtr<class SVerticalBox> ResultsBox;
	TSharedPtr<class SScrollBox> Scroll;
	TSharedPtr<SComboBox<FChoice>> SessionPicker;
	TSharedPtr<SComboBox<FChoice>> TablePicker;
	TArray<FChoice> Sessions;
	TArray<FChoice> Tables;
	TMap<FString, FString> SessionGenerations;
	FObject Dashboard;
	FObject PageRequest;
	FString PageOperation;
	FString ReportPath;
	FString Session;
	FString RequestedPlaytest;
	TArray<FChoice> PlaytestMatches;
	FString ListingId;
	FString Table;
	FString Generation;
	FString RequestId;
	TArray<int32> PreviousOffsets;
	int32 NextOffset = INDEX_NONE;
	bool bPolling = false;
	bool bChangingOptions = false;
};
