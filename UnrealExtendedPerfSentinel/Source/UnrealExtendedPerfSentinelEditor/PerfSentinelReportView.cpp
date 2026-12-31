// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "PerfSentinelReportView.h"

#include "PerfSentinelSettings.h"
#include "PerfSentinelAgentService.h"
#include "PerfSentinelEditorMenu.h"
#include "PerfSentinelInspectorLibrary.h"
#include "Json/EFJsonTypes.h"
#include "Serialization/JsonWriter.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SWrapBox.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

#define LOCTEXT_NAMESPACE "PerfSentinelReportView"

const FName PerfSentinelReportTabName(TEXT("PerfSentinel.Report"));

namespace
{
bool IsReportSessionKey(const FString& Id)
{
	return !Id.IsEmpty() && Id != TEXT(".") && Id != TEXT("..")
		&& !Id.Contains(TEXT("\r")) && !Id.Contains(TEXT("\n"))
		&& !Id.Contains(TEXT("/")) && !Id.Contains(TEXT("\\")) && !Id.Contains(TEXT(":"));
}

bool IsPinnedPage(const FString& Expected, const FString& Returned)
{
	return !Returned.IsEmpty() && (Expected.IsEmpty() || Expected == Returned);
}

bool MatchesPlaytest(const TSharedPtr<FJsonObject>& Data, const FString& Requested)
{
	FString Id;
	return !Requested.IsEmpty() && Data && Data->HasTypedField<EJson::String>(TEXT("run_id"))
		&& Data->TryGetStringField(TEXT("run_id"), Id) && Id.Equals(Requested, ESearchCase::CaseSensitive);
}

FString ReadString(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, const FString& Default = TEXT("-"))
{
	FString Value;
	return Object.IsValid() && Object->TryGetStringField(Field, Value) ? Value : Default;
}

double ReadNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, double Default = 0.0)
{
	double Value = Default;
	return Object.IsValid() && Object->TryGetNumberField(Field, Value) ? Value : Default;
}

TSharedPtr<FJsonObject> ReportObject(const TSharedPtr<FJsonObject>& Parent, const TCHAR* Field)
{
	const TSharedPtr<FJsonObject>* Child = nullptr;
	return Parent.IsValid() && Parent->TryGetObjectField(Field, Child) && Child ? *Child : nullptr;
}

bool HasTraceInterval(const TSharedPtr<FJsonObject>& Row)
{
	const double Start = ReadNumber(Row, TEXT("start_seconds"), -1.0);
	const double End = ReadNumber(Row, TEXT("end_seconds"), -1.0);
	return ReadString(Row, TEXT("timebase")) == TEXT("trace_seconds") &&
		FMath::IsFinite(Start) && FMath::IsFinite(End) && Start >= 0.0 && End > Start;
}

FPerfSentinelTraceSelection MakeInspectorSelection(const TSharedPtr<FJsonObject>& DashboardData,
	const TSharedPtr<FJsonObject>& Row, const TSharedPtr<FJsonObject>& Record)
{
	FPerfSentinelTraceSelection Selection;
	const TSharedPtr<FJsonObject> Context = ReportObject(DashboardData, TEXT("context"));
	Selection.BuildId = ReadString(Context, TEXT("build_id"), TEXT(""));
	if (Selection.BuildId == TEXT("unknown")) { Selection.BuildId.Reset(); }
	Selection.RunId = ReadString(Context, TEXT("run_id"), TEXT(""));
	Selection.SessionId = ReadString(Context, TEXT("session_id"), TEXT(""));
	Selection.ProcessId = ReadString(Context, TEXT("process_id"), TEXT(""));
	if (Context && Context->HasTypedField<EJson::Number>(TEXT("process_id")))
	{
		Selection.ProcessId = FString::Printf(TEXT("%.0f"), ReadNumber(Context, TEXT("process_id")));
	}
	Selection.StartSeconds = ReadNumber(Row, TEXT("start_seconds"), -1.0);
	Selection.EndSeconds = ReadNumber(Row, TEXT("end_seconds"), -1.0);
	if (ReadString(Row, TEXT("table_name")) == TEXT("load_requests"))
	{
		Selection.RequestId = ReadString(Record, TEXT("id"), TEXT(""));
	}
	// Only derive a path below the configured trace directory. A report cannot nominate an arbitrary file.
	const FString TraceName = ReadString(DashboardData, TEXT("trace_name"), TEXT(""));
	const FString Base = FPaths::GetBaseFilename(TraceName);
	if (IsReportSessionKey(TraceName) && IsReportSessionKey(Base) && TraceName.EndsWith(TEXT(".utrace")))
	{
		Selection.TraceName = TraceName;
	}
	return Selection;
}

FString FormatReportMetric(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, const TCHAR* Unit, bool bSigned = false)
{
	double Value = 0.0;
	if (!Object.IsValid() || !Object->HasTypedField<EJson::Number>(Field)
		|| !Object->TryGetNumberField(Field, Value) || !FMath::IsFinite(Value))
	{
		return TEXT("unavailable");
	}
	return FString::Printf(TEXT("%s%.2f%s"), bSigned && Value > 0.0 ? TEXT("+") : TEXT(""), Value, Unit);
}

// These rows read the analyzer's decisions. In particular, ci.passed is always true in advisory mode.
TArray<FString> BuildBudgetRows(const TSharedPtr<FJsonObject>& Root)
{
	TArray<FString> Rows;
	const TSharedPtr<FJsonObject> Metrics = ReportObject(Root, TEXT("metrics"));
	const TSharedPtr<FJsonObject> Context = ReportObject(Metrics, TEXT("capture_context"));
	if (Context.IsValid())
	{
		Rows.Add(FString::Printf(TEXT("%s  |  %s  |  %s  |  frames: %s  |  memory: %s"),
			*ReadString(Context, TEXT("map_name")), *ReadString(Context, TEXT("process_role")),
			*ReadString(Context, TEXT("build_configuration")), *ReadString(Metrics, TEXT("frame_source")),
			*ReadString(Metrics, TEXT("memory_source"))));
	}
	const TSharedPtr<FJsonObject> Regression = ReportObject(Root, TEXT("regression"));
	const TSharedPtr<FJsonObject> P99 = ReportObject(ReportObject(Regression, TEXT("deltas")), TEXT("p99"));
	const bool bInvalidReference = P99.IsValid() && ReadNumber(P99, TEXT("baseline")) <= 0.0;
	if (P99.IsValid())
	{
		// Older reports incorrectly recorded a zero percent change from a zero reference.
		const FString Percent = bInvalidReference ? FString(TEXT("unavailable"))
			: FormatReportMetric(P99, TEXT("percent"), TEXT("%"), true);
		Rows.Add(FString::Printf(TEXT("P99 baseline %s  |  current %s  |  change %s (%s)"),
			*FormatReportMetric(P99, TEXT("baseline"), TEXT(" ms")), *FormatReportMetric(P99, TEXT("current"), TEXT(" ms")),
			*FormatReportMetric(P99, TEXT("absolute_ms"), TEXT(" ms"), true), *Percent));
	}
	else if (Regression.IsValid())
	{
		Rows.Add(FString::Printf(TEXT("Baseline comparison  |  %s  %s"),
			*ReadString(Regression, TEXT("status")), *ReadString(Regression, TEXT("reason"), TEXT(""))));
	}
	bool bUpdated = false;
	if (Regression.IsValid() && Regression->TryGetBoolField(TEXT("baseline_updated"), bUpdated))
	{
		Rows.Add(bUpdated ? TEXT("Baseline update: saved") : TEXT("Baseline update: skipped"));
	}

	const TSharedPtr<FJsonObject> Ci = ReportObject(Root, TEXT("ci"));
	bool bEnabled = false;
	if (!Ci.IsValid() || !Ci->TryGetBoolField(TEXT("enabled"), bEnabled))
	{
		return Rows;
	}
	bool bPassed = false;
	if (bInvalidReference && P99->HasTypedField<EJson::Number>(TEXT("percent")))
	{
		Rows.Add(TEXT("Invalid P99 reference. Reanalyze this legacy report before using its gate result."));
	}
	else if (Ci->TryGetBoolField(bEnabled ? TEXT("passed") : TEXT("advisory_all_passed"), bPassed))
	{
		Rows.Add(bEnabled ? (bPassed ? TEXT("CI gates: PASS") : TEXT("CI gates: FAIL"))
			: (bPassed ? TEXT("Advisory checks: PASS") : TEXT("Advisory checks: review required")));
	}
	const TArray<TSharedPtr<FJsonValue>>* Gates = nullptr;
	if (Ci->TryGetArrayField(TEXT("gates"), Gates) && Gates)
	{
		for (const TSharedPtr<FJsonValue>& Item : *Gates)
		{
			if (!Item.IsValid() || Item->Type != EJson::Object)
			{
				continue;
			}
			const TSharedPtr<FJsonObject> Gate = Item->AsObject();
			const FString Name = ReadString(Gate, TEXT("name"));
			if (Name == TEXT("baseline_available") || Name == TEXT("frame_metrics_available")
				|| (Name == TEXT("p99_regression_percent") && bInvalidReference && Gate->HasTypedField<EJson::Number>(TEXT("value"))))
			{
				continue;
			}
			const TCHAR* Unit = Name.EndsWith(TEXT("_percent")) ? TEXT("%")
				: Name.EndsWith(TEXT("_ms")) ? TEXT(" ms")
				: Name == TEXT("memory_growth_mb") ? TEXT(" MiB")
				: Name.EndsWith(TEXT("_kib_per_second")) ? TEXT(" KiB/s") : TEXT("");
			bool bGatePassed = false;
			const bool bKnown = Gate.IsValid() && Gate->TryGetBoolField(TEXT("passed"), bGatePassed);
			const FString Label = Name == TEXT("p99_regression_percent") ? FString(TEXT("P99 regression"))
				: Name == TEXT("memory_growth_mb") ? FString(TEXT("Memory growth")) : Name.Replace(TEXT("_"), TEXT(" "));
			Rows.Add(FString::Printf(TEXT("%s  |  %s  |  limit %s  |  %s"), *Label,
				*FormatReportMetric(Gate, TEXT("value"), Unit), *FormatReportMetric(Gate, TEXT("limit"), Unit),
				!bKnown ? TEXT("unknown") : bGatePassed ? TEXT("pass") : bEnabled ? TEXT("fail") : TEXT("review")));
		}
	}
	return Rows;
}

FLinearColor SeverityColor(const FString& Severity)
{
	if (Severity.Equals(TEXT("error"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.36f, 0.04f, 0.04f, 0.9f);
	}
	if (Severity.Equals(TEXT("warning"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.34f, 0.20f, 0.03f, 0.9f);
	}
	return FLinearColor(0.04f, 0.16f, 0.27f, 0.9f);
}
}

SPerfSentinelReportView::~SPerfSentinelReportView()
{
	CancelPending();
}

void SPerfSentinelReportView::Construct(const FArguments& InArgs)
{
	(void)InArgs;
	auto ChoiceWidget = [](FChoice Choice) -> TSharedRef<SWidget>
	{
		return SNew(STextBlock).Text(FText::FromString(Choice ? *Choice : FString()));
	};
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(6.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).Padding(2)
			[
				SAssignNew(SessionPicker, SComboBox<FChoice>)
				.OptionsSource(&Sessions).OnGenerateWidget_Lambda(ChoiceWidget)
				.OnSelectionChanged(this, &SPerfSentinelReportView::SessionSelected)
				[
					SNew(STextBlock).Text_Lambda([this] { return Session.IsEmpty() ? LOCTEXT("Session", "Select session") : FText::FromString(Session); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2)
			[
				SNew(SButton).Text(LOCTEXT("Refresh", "Refresh")).OnClicked(this, &SPerfSentinelReportView::HandleRefresh)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2)
			[
				SNew(SButton).Text(LOCTEXT("Analyze", "Analyze trace…")).OnClicked(this, &SPerfSentinelReportView::HandleAnalyze)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2)
			[
				SNew(SButton).Text(LOCTEXT("OpenReport", "Open JSON")).OnClicked(this, &SPerfSentinelReportView::HandleOpenReport)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2)
			[
				SNew(SButton).Text(LOCTEXT("OpenFolder", "Open folder")).OnClicked(this, &SPerfSentinelReportView::HandleOpenFolder)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(6, 0)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(2)
			[
				SNew(SButton).Text(LOCTEXT("Dashboard", "Dashboard")).OnClicked(this, &SPerfSentinelReportView::HandleHome)
			]
			+ SHorizontalBox::Slot().FillWidth(1).Padding(2)
			[
				SAssignNew(TablePicker, SComboBox<FChoice>)
				.OptionsSource(&Tables).OnGenerateWidget_Lambda(ChoiceWidget)
				.OnSelectionChanged(this, &SPerfSentinelReportView::TableSelected)
				[
					SNew(STextBlock).Text_Lambda([this] { return Table.IsEmpty() ? LOCTEXT("Inspect", "Inspect metrics or evidence…") : FText::FromString(Table); })
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 4)
		[
			SAssignNew(StatusText, STextBlock).AutoWrapText(true)
		]
		+ SVerticalBox::Slot().FillHeight(1).Padding(6)
		[
			SAssignNew(Scroll, SScrollBox)
			+ SScrollBox::Slot()
			[
				SAssignNew(ResultsBox, SVerticalBox)
			]
		]
	];
	RefreshReport();
}

FReply SPerfSentinelReportView::HandleRefresh()
{
	RefreshReport();
	return FReply::Handled();
}

FReply SPerfSentinelReportView::HandleAnalyze()
{
	FPerfSentinelEditorMenu::AnalyzeExistingTrace();
	return FReply::Handled();
}

FReply SPerfSentinelReportView::HandleHome()
{
	CancelPending();
	Table.Reset();
	PageRequest.Reset();
	PreviousOffsets.Reset();
	NextOffset = INDEX_NONE;
	TablePicker->ClearSelection();
	ResultsBox->ClearChildren();
	Scroll->ScrollToStart();
	if (Dashboard)
	{
		DisplayReport(ReportObject(Dashboard, TEXT("report")));
	}
	else
	{
		RefreshReport();
	}
	return FReply::Handled();
}

bool SPerfSentinelReportView::OpenPlaytest(const FString& RunId)
{
	if (RunId.IsEmpty() || RunId.Len() > 64) return false;
	RequestedPlaytest = RunId;
	Session.Reset();
	// A freshly spawned tab already has its first catalog page in flight.
	if (Sessions.IsEmpty() && ListingId.IsEmpty() && !RequestId.IsEmpty()) return true;
	RefreshReport();
	return !RequestId.IsEmpty();
}

void SPerfSentinelReportView::RefreshReport()
{
	ResetReport();
	TGuardValue<bool> Guard(bChangingOptions, true);
	Sessions.Reset();
	PlaytestMatches.Reset();
	SessionPicker->ClearSelection();
	SessionPicker->RefreshOptions();
	ListingId.Reset();
	SessionGenerations.Reset();
	ListSessions(0);
}

void SPerfSentinelReportView::ListSessions(int32 Offset)
{
	const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
	Params->SetNumberField(TEXT("offset"), Offset);
	Params->SetNumberField(TEXT("limit"), 100);
	Params->SetBoolField(TEXT("newest_first"), true);
	Params->SetStringField(TEXT("expected_listing_id"), ListingId);
	Submit(TEXT("list_sessions"), Params);
}

void SPerfSentinelReportView::SessionSelected(FChoice Item, ESelectInfo::Type Selection)
{
	if (Item && !bChangingOptions)
	{
		RequestedPlaytest.Reset();
		Session = *Item;
		ReadSession();
	}
}

void SPerfSentinelReportView::TableSelected(FChoice Item, ESelectInfo::Type Selection)
{
	if (Item && !bChangingOptions)
	{
		ReadTable(*Item);
	}
}

void SPerfSentinelReportView::ResetReport()
{
	TGuardValue<bool> Guard(bChangingOptions, true);
	Dashboard.Reset();
	Generation.Reset();
	PreviousOffsets.Reset();
	NextOffset = INDEX_NONE;
	ReportPath.Reset();
	PageRequest.Reset();
	Table.Reset();
	Tables.Reset();
	TablePicker->ClearSelection();
	TablePicker->RefreshOptions();
}

void SPerfSentinelReportView::ReadSession()
{
	ResetReport();
	Generation = SessionGenerations.FindRef(Session);
	const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
	Params->SetStringField(TEXT("session_id"), Session);
	Params->SetStringField(TEXT("expected_generation_id"), Generation);
	Submit(TEXT("dashboard"), Params);
}

void SPerfSentinelReportView::CancelPending()
{
	if (!RequestId.IsEmpty())
	{
		FPerfSentinelAgentService::Cancel(RequestId);
		RequestId.Reset();
	}
}

void SPerfSentinelReportView::Submit(const FString& Operation, const TSharedRef<FJsonObject>& Request)
{
	CancelPending();
	ResultsBox->ClearChildren();
	Scroll->ScrollToStart();
	StatusText->SetText(FText::FromString(FString::Printf(TEXT("Reading %s…"), *Operation)));
	const FPerfSentinelAgentResponse Response = FPerfSentinelAgentService::Submit(Operation, Request);
	RequestId = Response.RequestId;
	if (RequestId.IsEmpty())
	{
		StatusText->SetText(FText::FromString(Response.Error));
		return;
	}
	if (!bPolling)
	{
		bPolling = true;
		RegisterActiveTimer(0.1f, FWidgetActiveTimerDelegate::CreateSP(this, &SPerfSentinelReportView::Poll));
	}
}

EActiveTimerReturnType SPerfSentinelReportView::Poll(double Time, float DeltaTime)
{
	if (!RequestId.IsEmpty())
	{
		const FPerfSentinelAgentResponse Response = FPerfSentinelAgentService::Status(RequestId);
		if (Response.State == TEXT("queued") || Response.State == TEXT("running"))
		{
			return EActiveTimerReturnType::Continue;
		}
		RequestId.Reset();
		FObject Envelope;
		if (!Response.bSuccess || !EFJson::ParseObject(Response.ResultJson, Envelope) || !ReportObject(Envelope, TEXT("data")))
		{
			const bool bStale = Response.Error.Contains(TEXT("analysis_in_progress"));
			if (bStale)
			{
				ResetReport();
			}
			StatusText->SetText(FText::FromString(bStale ? TEXT("Analysis changed. Refresh sessions before continuing.")
				: FString::Printf(TEXT("Unable to load report. %s  Refresh or analyze the trace again."), *Response.Error)));
		}
		else
		{
			Receive(Response.Operation, ReportObject(Envelope, TEXT("data")));
		}
	}
	bPolling = !RequestId.IsEmpty();
	return bPolling ? EActiveTimerReturnType::Continue : EActiveTimerReturnType::Stop;
}

void SPerfSentinelReportView::Receive(const FString& Operation, const FObject& Data)
{
	if (Operation == TEXT("list_sessions"))
	{
		ListingId = ReadString(Data, TEXT("listing_id"), TEXT(""));
		const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
		if (Data->TryGetArrayField(TEXT("rows"), Rows))
		{
			for (const auto& Value : *Rows)
			{
				const FObject Row = Value->AsObject();
				const FString Id = ReadString(Row, TEXT("session_id"), TEXT(""));
				if (!IsReportSessionKey(Id))
				{
					continue;
				}
				const FChoice Candidate = MakeShared<FString>(Id);
				if (MatchesPlaytest(Row, RequestedPlaytest))
				{
					PlaytestMatches.Add(Candidate);
				}
				if (SessionGenerations.Contains(Id)) continue;
				SessionGenerations.Add(Id, ReadString(Row, TEXT("report_generation_id"), TEXT("")));
				Sessions.Add(Candidate);
			}
		}
		const int32 Next = static_cast<int32>(ReadNumber(Data, TEXT("next_offset"), INDEX_NONE));
		if (Next > 0 && Next < 4096)
		{
			ListSessions(Next);
			return;
		}
		TGuardValue<bool> Guard(bChangingOptions, true);
		SessionPicker->RefreshOptions();
		if (!RequestedPlaytest.IsEmpty())
		{
			// Only the directory key returned by the bounded catalog can select a session.
			// A partial listing cannot establish that a run uniquely identifies a report.
			bool bTruncated = false;
			Data->TryGetBoolField(TEXT("directory_scan_truncated"), bTruncated);
			if (bTruncated || Next > 0 || PlaytestMatches.Num() != 1)
			{
				Session.Reset();
				SessionPicker->ClearSelection();
				StatusText->SetText(bTruncated || Next > 0
					? LOCTEXT("PlaytestTruncated", "The report catalog is incomplete. Select a session manually.")
					: PlaytestMatches.IsEmpty()
						? LOCTEXT("PlaytestMissing", "No report matches this playtest. Analyze its trace and refresh.")
						: LOCTEXT("PlaytestAmbiguous", "Multiple reports match this playtest. Select a session manually."));
				return;
			}
			if (SessionGenerations.FindRef(*PlaytestMatches[0]).IsEmpty())
			{
				StatusText->SetText(LOCTEXT("PlaytestNoGeneration", "The matching report has no analysis generation. Reanalyze its trace and refresh."));
				return;
			}
			Session = *PlaytestMatches[0];
			SessionPicker->SetSelectedItem(PlaytestMatches[0]);
			ReadSession();
			return;
		}
		if (Sessions.IsEmpty())
		{
			Session.Reset();
			SessionPicker->ClearSelection();
			Tables.Reset();
			TablePicker->RefreshOptions();
			Dashboard.Reset();
			ReportPath.Reset();
			StatusText->SetText(LOCTEXT("NoReport", "No reports yet. Analyze a trace to begin."));
			return;
		}
		const FChoice* Existing = Sessions.FindByPredicate([this](const FChoice& Choice) { return *Choice == Session; });
		const FChoice Current = Existing ? *Existing : Sessions[0];
		Session = *Current;
		SessionPicker->SetSelectedItem(Current);
		ReadSession();
		return;
	}
	if (Operation == TEXT("dashboard"))
	{
		const FString Incoming = ReadString(Data, TEXT("report_generation_id"), TEXT(""));
		if (!ReadString(Data, TEXT("session_id"), TEXT("")).Equals(Session, ESearchCase::CaseSensitive)
			|| (!Generation.IsEmpty() && !IsPinnedPage(Generation, Incoming))
			|| (!RequestedPlaytest.IsEmpty() && !MatchesPlaytest(Data, RequestedPlaytest)))
		{
			ResetReport();
			StatusText->SetText(LOCTEXT("RefreshDashboard", "The selected report changed. Refresh before continuing."));
			return;
		}
		Dashboard = Data;
		Generation = Incoming;
		ReportPath = FPaths::Combine(UPerfSentinelSettings::Get()->GetResolvedReportOutputDirectory(), Session, TEXT("findings.json"));
		bool bIndexed = false;
		Data->TryGetBoolField(TEXT("indexed"), bIndexed);
		if (bIndexed)
		{
			Tables.Add(MakeShared<FString>(TEXT("Metrics")));
			if (!ReadString(Data, TEXT("run_id"), TEXT("")).IsEmpty())
			{
				Tables.Add(MakeShared<FString>(TEXT("Run timeline")));
			}
			if (const FObject Counts = ReportObject(Data, TEXT("tables")))
			{
				TArray<FString> Keys;
				Keys.Reserve(Counts->Values.Num());
				for (const auto& Pair : Counts->Values)
				{
					Keys.Emplace(Pair.Key.Len(), *Pair.Key);
				}
				Keys.Sort();
				for (const FString& Key : Keys)
				{
					Tables.Add(MakeShared<FString>(Key));
				}
			}
		}
		TablePicker->RefreshOptions();
		HandleHome();
		return;
	}
	DisplayPage(Data);
}

FReply SPerfSentinelReportView::HandleOpenReport()
{
	if (FPaths::FileExists(ReportPath))
	{
		FPlatformProcess::LaunchFileInDefaultExternalApplication(*ReportPath);
	}
	return FReply::Handled();
}

FReply SPerfSentinelReportView::HandleOpenFolder()
{
	const FString Directory = ReportPath.IsEmpty()
		? UPerfSentinelSettings::Get()->GetResolvedReportOutputDirectory()
		: FPaths::GetPath(ReportPath);
	IFileManager::Get().MakeDirectory(*Directory, true);
	FPlatformProcess::ExploreFolder(*Directory);
	return FReply::Handled();
}

void SPerfSentinelReportView::ReadTable(const FString& Name, const FObject& Filter)
{
	if (!Dashboard || Generation.IsEmpty())
	{
		return;
	}
	Table = Name;
	PreviousOffsets.Reset();
	NextOffset = INDEX_NONE;
	PageRequest = MakeShared<FJsonObject>();
	if (Filter)
	{
		PageRequest->Values = Filter->Values;
	}
	PageRequest->SetStringField(TEXT("session_id"), Session);
	PageRequest->SetNumberField(TEXT("offset"), 0);
	PageRequest->SetNumberField(TEXT("limit"), 12);
	if (Name == TEXT("Run timeline"))
	{
		PageOperation = TEXT("run_timeline");
		PageRequest->SetStringField(TEXT("origin_generation_id"), Generation);
		PageRequest->SetStringField(TEXT("run_id"), ReadString(Filter, TEXT("run_id"), ReadString(Dashboard, TEXT("run_id"), TEXT(""))));
	}
	else
	{
		PageRequest->SetStringField(TEXT("expected_generation_id"), Generation);
		PageOperation = Name == TEXT("Metrics") ? TEXT("metrics") : TEXT("evidence");
		if (Name != TEXT("Metrics") && Name != TEXT("Evidence"))
		{
			PageRequest->SetStringField(TEXT("table"), Name);
		}
	}
	Submit(PageOperation, PageRequest.ToSharedRef());
}

FReply SPerfSentinelReportView::FetchPage(bool bForward)
{
	if (PageRequest && (bForward ? NextOffset >= 0 : !PreviousOffsets.IsEmpty()))
	{
		if (bForward)
		{
			PreviousOffsets.Add(static_cast<int32>(ReadNumber(PageRequest, TEXT("offset"))));
		}
		PageRequest->SetNumberField(TEXT("offset"), bForward ? NextOffset : PreviousOffsets.Pop());
		Submit(PageOperation, PageRequest.ToSharedRef());
	}
	return FReply::Handled();
}

void SPerfSentinelReportView::AddNavigation()
{
	ResultsBox->AddSlot().AutoHeight().Padding(4)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(2)
		[
			SNew(SButton).Text(LOCTEXT("Previous", "Previous")).IsEnabled(!PreviousOffsets.IsEmpty())
			.OnClicked(this, &SPerfSentinelReportView::FetchPage, false)
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(2)
		[
			SNew(SButton).Text(LOCTEXT("Next", "Next")).IsEnabled(NextOffset >= 0)
			.OnClicked(this, &SPerfSentinelReportView::FetchPage, true)
		]
	];
}

void SPerfSentinelReportView::AddLink(const FString& Label, const FString& Name, const FObject& Filter)
{
	ResultsBox->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(4, 2)
	[
		SNew(SButton).Text(FText::FromString(Label)).OnClicked_Lambda([this, Name, Filter]
		{
			ReadTable(Name, Filter);
			return FReply::Handled();
		})
	];
}

void SPerfSentinelReportView::AddInspectorLink(const FObject& Row, const FObject& Record)
{
	if (!HasTraceInterval(Row)) { return; }
	const TSharedRef<SButton> Button = SNew(SButton)
		.Text(LOCTEXT("FoundationInspector", "Inspect in Foundation Asset Inspector"));
	const FPerfSentinelTraceSelection Selection = MakeInspectorSelection(Dashboard, Row, Record);
	Button->SetEnabled(UPerfSentinelInspectorLibrary::IsFoundationInspectorAvailable());
	Button->SetOnClicked(FOnClicked::CreateLambda([this, Selection]
	{
		if (!UPerfSentinelInspectorLibrary::OpenFoundationAssetInspector(Selection))
		{
			StatusText->SetText(LOCTEXT("InspectorUnavailable", "Foundation could not open the selected trace interval."));
		}
		return FReply::Handled();
	}));
	ResultsBox->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(4)[Button];
}

void SPerfSentinelReportView::DisplayPage(const FObject& Data)
{
	if (!PageRequest)
	{
		return;
	}
	const FString Returned = ReadString(Data, TEXT("report_generation_id"), TEXT(""));
	const FString Expected = ReadString(PageRequest, TEXT("expected_generation_id"), TEXT(""));
	if (!IsPinnedPage(Expected, Returned))
	{
		ResetReport();
		StatusText->SetText(LOCTEXT("RefreshRequired", "The report changed. Refresh before continuing."));
		return;
	}
	PageRequest->SetStringField(TEXT("expected_generation_id"), Returned);
	NextOffset = static_cast<int32>(ReadNumber(Data, TEXT("next_offset"), INDEX_NONE));
	const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
	const int32 Offset = static_cast<int32>(ReadNumber(Data, TEXT("offset")));
	const int32 Count = Data->TryGetArrayField(TEXT("rows"), Rows) && Rows ? Rows->Num() : 0;
	StatusText->SetText(FText::FromString(FString::Printf(TEXT("%s   |   %s   |   %d records starting at %d"), *Session, *Table, Count, Offset + 1)));
	AddNavigation();
	if (Table == TEXT("timer_costs"))
	{
		FObject Sort = MakeShared<FJsonObject>();
		const bool bCalls = PageRequest->HasField(TEXT("sort_by"));
		if (!bCalls) { Sort->SetStringField(TEXT("sort_by"), TEXT("calls")); }
		AddLink(bCalls ? TEXT("Sort by self time") : TEXT("Sort by call count"), Table, Sort);
	}
	if (Table == TEXT("Run timeline"))
	{
		AddMessage(LOCTEXT("TimelinePolicy", "Only local durations are shown. Missing stages do not establish packet loss."));
		bool bTruncated = false;
		if (Data->TryGetBoolField(TEXT("event_scan_truncated"), bTruncated) && bTruncated)
		{
			AddMessage(LOCTEXT("RunLimit", "Run scan is partial. Filter by occurrence from a telemetry row."));
		}
	}
	if (Count == 0)
	{
		AddMessage(LOCTEXT("NoEvidence", "No matching measurements were retained. Check capture coverage."));
		return;
	}
	for (const auto& Item : *Rows)
	{
		const FObject Row = Item->AsObject();
		const FObject Record = ReportObject(Row, TEXT("record"));
		if (!Record)
		{
			AddMessage(LOCTEXT("UnavailableEvidence", "The recorded payload is invalid or exceeds the row size limit."));
			continue;
		}
		FString Label = ReadString(Record, TEXT("label"), TEXT(""));
		if (Table == TEXT("Metrics"))
		{
			Label = FString::Printf(TEXT("%s   %s %s   %s   %s"), *ReadString(Row, TEXT("metric_id")),
				*FormatReportMetric(Row, TEXT("value"), TEXT("")), *ReadString(Row, TEXT("unit")),
				*ReadString(Row, TEXT("status")), *ReadString(Row, TEXT("collector_id")));
		}
		else if (Table == TEXT("Run timeline"))
		{
			Label = FString::Printf(TEXT("%s   %s   %s   local delta %s"), *ReadString(Row, TEXT("process_role")),
				*ReadString(Record, TEXT("operation")), *ReadString(Record, TEXT("stage")),
				*FormatReportMetric(Row, TEXT("local_delta_ms"), TEXT(" ms")));
		}
		else if (Table == TEXT("load_requests"))
		{
			Label = FString::Printf(TEXT("Load request   %s elapsed   at %s"),
				*FormatReportMetric(Record, TEXT("duration_ms"), TEXT(" ms")), *FormatReportMetric(Record, TEXT("start_seconds"), TEXT(" s")));
		}
		else if (Table == TEXT("loading_work"))
		{
			Label = FString::Printf(TEXT("Loading work   main %s   async %s"),
				*FormatReportMetric(Record, TEXT("main_thread_ms"), TEXT(" ms")), *FormatReportMetric(Record, TEXT("async_loading_thread_ms"), TEXT(" ms")));
		}
		else if (Table == TEXT("game_frames"))
		{
			Label = FString::Printf(TEXT("Frame %.0f   %s   at %s"), ReadNumber(Record, TEXT("index")),
				*FormatReportMetric(Record, TEXT("duration_ms"), TEXT(" ms")), *FormatReportMetric(Record, TEXT("start_seconds"), TEXT(" s")));
		}
		else if (Table == TEXT("timing_events"))
		{
			Label = FString::Printf(TEXT("%s   %s   inclusive %s   depth %.0f"), *ReadString(Record, TEXT("thread")),
				*ReadString(Record, TEXT("timer")), *FormatReportMetric(Record, TEXT("duration_ms"), TEXT(" ms")), ReadNumber(Record, TEXT("depth")));
		}
		else if (Table == TEXT("runtime_network_samples"))
		{
			Label = FString::Printf(TEXT("%s   RTT %s   outgoing loss %s   %s"), *ReadString(Record, TEXT("identity")),
				*FormatReportMetric(Record, TEXT("avg_rtt_ms"), TEXT(" ms")), *FormatReportMetric(Record, TEXT("out_loss_percent"), TEXT("%")),
				*ReadString(Record, TEXT("counter_status")));
		}
		else if (Table == TEXT("runtime_engine_events"))
		{
			Label = FString::Printf(TEXT("%s   %s   %s"), *FormatReportMetric(Record, TEXT("capture_elapsed_seconds"), TEXT(" s")),
				*ReadString(Record, TEXT("event")), *ReadString(Record, TEXT("level"), TEXT("")));
		}
		else if (Label.IsEmpty())
		{
			Label = FString::Printf(TEXT("%s   %s   %s"), *ReadString(Row, TEXT("table_name")),
				*ReadString(Record, TEXT("timer"), ReadString(Record, TEXT("event"), ReadString(Record, TEXT("event_type")))),
				*ReadString(Record, TEXT("status"), TEXT("")));
		}
		FString JsonText;
		FJsonSerializer::Serialize(Record.ToSharedRef(), TJsonWriterFactory<>::Create(&JsonText));
		if (JsonText.Len() > 12000)
		{
			JsonText.LeftInline(12000);
			JsonText += TEXT("\n… Display truncated. Full row in evidence.sqlite.");
		}
		ResultsBox->AddSlot().AutoHeight().Padding(4, 6)
		[
			SNew(SExpandableArea)
			.InitiallyCollapsed(true)
			.HeaderContent()[SNew(STextBlock).Text(FText::FromString(Label)).Font(FAppStyle::GetFontStyle(TEXT("BoldFont"))).AutoWrapText(true)]
			.BodyContent()[SNew(STextBlock).Text(FText::FromString(JsonText)).AutoWrapText(true)]
		];
		if (Table == TEXT("game_frames") && Record->HasTypedField<EJson::Number>(TEXT("index")))
		{
			const FObject Budgets = ReportObject(ReportObject(Dashboard, TEXT("report")), TEXT("budgets"));
			if (ReadNumber(Record, TEXT("duration_ms"), -1.0) >= ReadNumber(Budgets, TEXT("hitch_threshold_ms"), DBL_MAX))
			{
				FObject Filter = MakeShared<FJsonObject>();
				Filter->SetNumberField(TEXT("frame_index"), ReadNumber(Record, TEXT("index")));
				AddLink(TEXT("Inspect hitch and thread costs"), TEXT("hitch_details"), Filter);
			}
		}
		if (Table == TEXT("hitch_details") || Table == TEXT("transition_phases"))
		{
			if (Table == TEXT("transition_phases"))
			{
				bool bTimeout = false;
				Record->TryGetBoolField(TEXT("framework_timeout_reported"), bTimeout);
				AddMessage(FText::FromString(FString::Printf(TEXT("Hitches %s   |   physical change %s   |   %s"),
					*FormatReportMetric(Record, TEXT("hitch_count"), TEXT("")), *FormatReportMetric(Record, TEXT("physical_growth_mib"), TEXT(" MiB"), true),
					bTimeout ? TEXT("Framework reported timeout") : TEXT("No timeout marker"))));
			}
			const TArray<TSharedPtr<FJsonValue>>* Scopes = nullptr;
			if (Record->TryGetArrayField(TEXT("top_contributors"), Scopes) && Scopes)
			{
				for (int32 Index = 0; Index < FMath::Min(3, Scopes->Num()); ++Index)
				{
					const FObject Scope = (*Scopes)[Index]->AsObject();
					AddMessage(FText::FromString(FString::Printf(TEXT("    %s  ·  %s  ·  %s    self %s"),
						*ReadString(Scope, TEXT("kind")), *ReadString(Scope, TEXT("thread")), *ReadString(Scope, TEXT("timer")),
						*FormatReportMetric(Scope, TEXT("self_ms"), TEXT(" ms")))));
				}
			}
			if (Table == TEXT("hitch_details") && Scopes && !Scopes->IsEmpty())
			{
				FObject Frame = MakeShared<FJsonObject>();
				Frame->SetNumberField(TEXT("frame_index"), ReadNumber(Record, TEXT("frame_index")));
				AddLink(TEXT("All retained thread scopes for this frame"), TEXT("timing_events"), Frame);
			}
		}
		if (Table == TEXT("telemetry_events") && !ReadString(Record, TEXT("occurrence_id"), TEXT("")).IsEmpty()
			&& !ReadString(Record, TEXT("run_id"), TEXT("")).IsEmpty())
		{
			FObject Filter = MakeShared<FJsonObject>();
			Filter->SetStringField(TEXT("run_id"), ReadString(Record, TEXT("run_id")));
			Filter->SetStringField(TEXT("occurrence_id"), ReadString(Record, TEXT("occurrence_id")));
			AddLink(TEXT("Same occurrence across processes"), TEXT("Run timeline"), Filter);
		}
		if (Table == TEXT("Metrics"))
		{
			const FObject Source = ReportObject(Record, TEXT("source"));
			const TArray<TSharedPtr<FJsonValue>>* Ids = nullptr;
			if (Source && Source->TryGetArrayField(TEXT("evidence_ids"), Ids) && Ids)
			{
				for (int32 Index = 0; Index < FMath::Min(3, Ids->Num()); ++Index)
				{
					FObject Filter = MakeShared<FJsonObject>();
					Filter->SetStringField(TEXT("evidence_id"), (*Ids)[Index]->AsString());
					AddLink(FString::Printf(TEXT("Evidence %d"), Index + 1), TEXT("Evidence"), Filter);
				}
			}
		}
		if (ReadString(Row, TEXT("table_name")) == TEXT("evidence_table_summaries"))
		{
			const FString Source = ReadString(Record, TEXT("table_name"));
			AddLink(FString::Printf(TEXT("Inspect %s"), *Source), Source);
			if (Source == TEXT("game_frames") && ReadNumber(ReportObject(Dashboard, TEXT("tables")), TEXT("hitch_details")) > 0)
			{
				AddLink(TEXT("Slowest frames first"), TEXT("hitch_details"));
			}
		}
		AddInspectorLink(Row, Record);
	}
	AddNavigation();
}

void SPerfSentinelReportView::AddMessage(const FText& Message)
{
	ResultsBox->AddSlot().AutoHeight().Padding(4.0f)
	[
		SNew(STextBlock).Text(Message).AutoWrapText(true)
	];
}

void SPerfSentinelReportView::DisplayReport(const FObject& Root)
{
	if (!Root)
	{
		StatusText->SetText(LOCTEXT("InvalidReport", "The selected report could not be read."));
		return;
	}
	const TSharedPtr<FJsonObject>* SummaryPtr = nullptr;
	const TSharedPtr<FJsonObject> Summary = Root->TryGetObjectField(TEXT("summary"), SummaryPtr) && SummaryPtr ? *SummaryPtr : nullptr;
	const FString Scenario = ReadString(Root, TEXT("scenario"));
	const FString Status = ReadString(Summary, TEXT("status"), TEXT("not_available"));
	const int32 FindingCount = static_cast<int32>(ReadNumber(Summary, TEXT("finding_count")));
	const TSharedPtr<FJsonObject>* MetricsPtr = nullptr;
	bool bFrameMetricsAvailable = false;
	if (Root->TryGetObjectField(TEXT("metrics"), MetricsPtr) && MetricsPtr && MetricsPtr->IsValid())
	{
		(*MetricsPtr)->TryGetBoolField(TEXT("frame_metrics_available"), bFrameMetricsAvailable);
	}
	StatusText->SetText(FText::Format(
		LOCTEXT("Summary", "{0}  |  {1}  |  {2} findings  |  p99 {3}  |  {4} hitches/min\n{5}"),
		FText::FromString(Scenario), FText::FromString(Status), FText::AsNumber(FindingCount),
		bFrameMetricsAvailable ? FText::FromString(FormatReportMetric(Summary, TEXT("p99_frame_ms"), TEXT(" ms"))) : LOCTEXT("UnavailableFrameMetric", "unavailable"),
		bFrameMetricsAvailable ? FText::FromString(FormatReportMetric(Summary, TEXT("hitches_per_minute"), TEXT(""))) : LOCTEXT("UnavailableHitchMetric", "unavailable"), FText::FromString(ReportPath)));

	bool bLegacy = false;
	Dashboard->TryGetBoolField(TEXT("legacy"), bLegacy);
	if (bLegacy)
	{
		AddMessage(LOCTEXT("Legacy", "Legacy findings. Analyze the trace again for the complete evidence browser."));
	}
	const FObject Studies = ReportObject(Root, TEXT("studies"));
	const FObject Metrics = ReportObject(Root, TEXT("metrics"));
	const FObject Regression = ReportObject(Root, TEXT("regression"));
	if (Studies)
	{
		FString Profile = ReadString(Studies, TEXT("profile"), TEXT(""));
		if (Profile.IsEmpty()) { Profile = FormatReportMetric(Studies, TEXT("profile"), TEXT("")); }
		AddMessage(FText::FromString(FString::Printf(TEXT("Profile %s   |   %s cache   |   baseline %s (%s)"),
			*Profile, *ReadString(Studies, TEXT("cache_state")), *ReadString(Dashboard, TEXT("baseline_key")), *ReadString(Regression, TEXT("status")))));
	}
	if (Metrics)
	{
		AddMessage(FText::FromString(FString::Printf(TEXT("Analyzed frame time %s   |   %s samples   |   memory change %s"),
			*FormatReportMetric(Metrics, TEXT("duration_seconds"), TEXT(" s")),
			*FormatReportMetric(Metrics, TEXT("sample_count"), TEXT("")),
			*FormatReportMetric(Metrics, TEXT("memory_growth_mb"), TEXT(" MiB"), true))));
	}
	if (!Tables.IsEmpty())
	{
		const FObject Counts = ReportObject(Dashboard, TEXT("tables"));
		const TArray<TSharedPtr<FJsonValue>>* Sources = nullptr;
		if (Root->TryGetArrayField(TEXT("budget_sources"), Sources) && Sources)
		{
			for (const auto& Entry : *Sources)
			{
				const FObject Metric = Entry->AsObject();
				const FObject Window = ReportObject(Metric, TEXT("window"));
				const FString Id = ReadString(Metric, TEXT("metric_id"));
				FObject Filter = MakeShared<FJsonObject>();
				Filter->SetStringField(TEXT("metric_id"), Id);
				FString Span = ReadString(Window, TEXT("timebase"));
				if (Window && Window->HasTypedField<EJson::Number>(TEXT("start_seconds")) && Window->HasTypedField<EJson::Number>(TEXT("end_seconds")))
				{
					Span += FString::Printf(TEXT(" %.3f–%.3f"), ReadNumber(Window, TEXT("start_seconds")), ReadNumber(Window, TEXT("end_seconds")));
				}
				else if (Id == TEXT("memory.growth") && ReadString(Metrics, TEXT("memory_source")) == TEXT("allocation_trace"))
				{
					Span = TEXT("entire trace");
				}
				else
				{
					Span = TEXT("no common time window");
				}
				const FString Label = FString::Printf(TEXT("%s   %s %s   |   %s   |   %s"), *Id, *FormatReportMetric(Metric, TEXT("value"), TEXT("")),
					*ReadString(Metric, TEXT("unit")), *ReadString(Metric, TEXT("collector")), *Span);
				AddLink(Label, TEXT("Metrics"), Filter);
			}
		}
		const TSharedRef<SWrapBox> Links = SNew(SWrapBox).UseAllottedSize(true);
		ResultsBox->AddSlot().AutoHeight().Padding(4)[Links];
		for (const TCHAR* Key : { TEXT("Metrics"), TEXT("hitch_details"), TEXT("transition_phases"), TEXT("phase_memory"), TEXT("load_requests"), TEXT("loading_work"),
			TEXT("class_trends"), TEXT("timer_costs"), TEXT("pipeline_activity"), TEXT("world_cells"),
			TEXT("runtime_engine_events"), TEXT("runtime_network_samples"), TEXT("telemetry_events"), TEXT("Run timeline") })
		{
			const FString Name(Key);
			const int32 Count = static_cast<int32>(ReadNumber(Counts, Key));
			if (Name == TEXT("Run timeline") && ReadString(Dashboard, TEXT("run_id"), TEXT("")).IsEmpty()) { continue; }
			if (Count <= 0 && Name != TEXT("Metrics") && Name != TEXT("Run timeline")) { continue; }
			const FString Title = Name.Replace(TEXT("_"), TEXT(" ")) + (Count > 0 ? FString::Printf(TEXT(" (%d)"), Count) : FString());
			Links->AddSlot().Padding(2)
			[
				SNew(SButton).Text(FText::FromString(Title)).OnClicked_Lambda([this, Name]
				{
					ReadTable(Name);
					return FReply::Handled();
				})
			];
		}
		bool bThresholdMismatch = false;
		if (Studies && Studies->TryGetBoolField(TEXT("hitch_threshold_mismatch"), bThresholdMismatch) && bThresholdMismatch)
		{
			AddMessage(LOCTEXT("ThresholdMismatch", "Native scope extraction used a different hitch threshold. Re-extract the trace with matching budgets for full coverage."));
		}
		const FObject ScopeStatus = ReportObject(Studies, TEXT("scope_status_counts"));
		if (ReadNumber(Metrics, TEXT("hitch_count")) > 0 && ReadNumber(Counts, TEXT("hitch_details")) == 0)
		{
			AddMessage(LOCTEXT("NoNativeHitches", "Slow frame samples exist, but no native hitch windows were retained. Inspect the frame samples for timing only."));
		}
		if (ReadNumber(ScopeStatus, TEXT("truncated")) + ReadNumber(ScopeStatus, TEXT("window_unavailable"))
			+ ReadNumber(ScopeStatus, TEXT("no_retained_scopes")) > 0.0)
		{
			AddMessage(LOCTEXT("PartialHitches", "Some slow frames have incomplete or unavailable scopes. Inspect hitch details for per-frame coverage."));
		}
		if (ReadNumber(Studies, TEXT("dropped_event_rows")) > 0 || ReadNumber(Studies, TEXT("dropped_screenshot_requests")) > 0)
		{
			AddMessage(FText::FromString(FString::Printf(TEXT("Capture omissions   |   dropped event rows %.0f   |   skipped screenshots %.0f"),
				ReadNumber(Studies, TEXT("dropped_event_rows")), ReadNumber(Studies, TEXT("dropped_screenshot_requests")))));
		}
	}

	for (const FString& Row : BuildBudgetRows(Root))
	{
		AddMessage(FText::FromString(Row));
	}

	const TSharedPtr<FJsonObject>* CoveragePtr = nullptr;
	if (Root->TryGetObjectField(TEXT("coverage"), CoveragePtr) && CoveragePtr && CoveragePtr->IsValid())
	{
		bool bLaunchRequirementsSatisfied = true;
		(*CoveragePtr)->TryGetBoolField(TEXT("launch_requirements_satisfied"), bLaunchRequirementsSatisfied);
		if (!bLaunchRequirementsSatisfied)
		{
			AddMessage(LOCTEXT("LaunchCoverageWarning", "Coverage warning: this process was not launched with the selected profile's required startup arguments."));
		}
		const TArray<TSharedPtr<FJsonValue>>* Unsupported = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Unavailable = nullptr;
		if ((*CoveragePtr)->TryGetArrayField(TEXT("unavailable_requested_providers"), Unavailable) && Unavailable)
		{
			for (const auto& Entry : *Unavailable)
			{
				AddMessage(FText::FromString(FString::Printf(TEXT("Requested provider unavailable: %s"), *ReadString(Entry->AsObject(), TEXT("provider")))));
			}
		}
		if ((*CoveragePtr)->TryGetArrayField(TEXT("unsupported"), Unsupported) && Unsupported && !Unsupported->IsEmpty())
		{
			TArray<FString> Names;
			for (const auto& Item : *Unsupported) { Names.Add(Item->AsString()); }
			AddMessage(FText::FromString(FString::Printf(TEXT("Unavailable in this capture or engine version: %s"), *FString::Join(Names, TEXT(", ")))));
		}
		const TArray<TSharedPtr<FJsonValue>>* Missing = nullptr;
		if ((*CoveragePtr)->TryGetArrayField(TEXT("missing_requested_providers"), Missing) && Missing && Missing->Num() > 0)
		{
			TArray<FString> Names;
			for (const TSharedPtr<FJsonValue>& Value : *Missing)
			{
				Names.Add(Value->AsString());
			}
			AddMessage(FText::FromString(FString::Printf(TEXT("Coverage warning: missing %s"), *FString::Join(Names, TEXT(", ")))));
		}
	}

	const TSharedPtr<FJsonObject>* NetworkPtr = nullptr;
	if (Root->TryGetObjectField(TEXT("network"), NetworkPtr) && NetworkPtr && NetworkPtr->IsValid())
	{
		const TSharedPtr<FJsonObject> Network = *NetworkPtr;
		AddMessage(FText::FromString(FString::Printf(
			TEXT("Network: %s | %.0f packet/status entries | %.0f traced Unreal packet bytes\nTrace-reported statuses: %.0f Delivered, %.0f Dropped, %.0f Unknown. Delivered does not confirm an ACK. Trace bytes do not establish complete transport wire cost."),
			*ReadString(Network, TEXT("status"), TEXT("not_available")), ReadNumber(Network, TEXT("packet_count")),
			ReadNumber(Network, TEXT("total_socket_bytes")), ReadNumber(Network, TEXT("delivered_packets")),
			ReadNumber(Network, TEXT("dropped_packets")), ReadNumber(Network, TEXT("unknown_packets")))));
		const TSharedPtr<FJsonObject>* NetworkMetricsPtr = nullptr;
		if (Network->TryGetObjectField(TEXT("metrics"), NetworkMetricsPtr) && NetworkMetricsPtr && NetworkMetricsPtr->IsValid())
		{
			for (const TCHAR* Metric : { TEXT("peak_outgoing_kib_per_second"), TEXT("peak_incoming_kib_per_second"),
				TEXT("peak_rtt_ms"), TEXT("peak_loss_percent"), TEXT("peak_reliable_backlog") })
			{
				double Value = 0.0;
				const bool bMeasured = (*NetworkMetricsPtr)->TryGetNumberField(Metric, Value);
				AddMessage(FText::FromString(FString::Printf(TEXT("%s: %s"), Metric,
					bMeasured ? *FString::Printf(TEXT("%.3f"), Value) : TEXT("unavailable"))));
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* ContentCosts = nullptr;
		if (Network->TryGetArrayField(TEXT("top_content_costs"), ContentCosts) && ContentCosts)
		{
			AddMessage(LOCTEXT("PacketContentCosts", "Largest named serialized scopes (inclusive bits overlap; names do not prove RPC/property type):"));
			for (int32 Index = 0; Index < FMath::Min(15, ContentCosts->Num()); ++Index)
			{
				const TSharedPtr<FJsonObject> Row = (*ContentCosts)[Index]->AsObject();
				AddMessage(FText::FromString(FString::Printf(TEXT("%s [%s] | %.0f calls | %.0f exclusive bits | %.0f inclusive bits"),
					*ReadString(Row, TEXT("name")), *ReadString(Row, TEXT("mode")), ReadNumber(Row, TEXT("event_count")),
					ReadNumber(Row, TEXT("exclusive_bits")), ReadNumber(Row, TEXT("inclusive_bits")))));
			}
		}
		AddMessage(LOCTEXT("NetworkEvidenceFiles", "The report folder contains network_summary.json, network CSV timelines/content costs/runtime samples, and evidence.sqlite. RTT and queue measurements require the runtime sampler; trace packet spacing cannot measure latency."));
	}

	const TArray<TSharedPtr<FJsonValue>>* Findings = nullptr;
	if (!Root->TryGetArrayField(TEXT("findings"), Findings) || !Findings)
	{
		AddMessage(LOCTEXT("NoFindingsField", "The report contains no findings array."));
		return;
	}

	if (FindingCount > Findings->Num())
	{
		AddMessage(LOCTEXT("MoreFindings", "Showing a bounded selection of findings. Open JSON for the complete list."));
	}

	for (const TSharedPtr<FJsonValue>& Value : *Findings)
	{
		const TSharedPtr<FJsonObject> Finding = Value.IsValid() ? Value->AsObject() : nullptr;
		if (!Finding.IsValid())
		{
			continue;
		}
		const FString Severity = ReadString(Finding, TEXT("severity"), TEXT("info"));
		const FString Title = ReadString(Finding, TEXT("title"));
		const FString Category = ReadString(Finding, TEXT("category"));
		const FString EvidenceLevel = ReadString(Finding, TEXT("evidence_level"), TEXT(""));
		const FString RuleId = ReadString(Finding, TEXT("rule_id"));
		double LegacyConfidence = 0.0;
		const bool bHasLegacyConfidence = Finding->TryGetNumberField(TEXT("confidence"), LegacyConfidence);
		const FString EvidenceLabel = !EvidenceLevel.IsEmpty()
			? FString::Printf(TEXT("%s | evidence: %s | rule: %s"), *Category, *EvidenceLevel, *RuleId)
			: (bHasLegacyConfidence ? FString::Printf(TEXT("%s | legacy confidence %.0f%%"), *Category, LegacyConfidence * 100.0)
				: FString::Printf(TEXT("%s | evidence level unavailable"), *Category));
		FString EvidenceText;
		const TArray<TSharedPtr<FJsonValue>>* Evidence = nullptr;
		if (Finding->TryGetArrayField(TEXT("evidence"), Evidence) && Evidence)
		{
			TArray<FString> Lines;
			for (const TSharedPtr<FJsonValue>& Item : *Evidence)
			{
				Lines.Add(FString::Printf(TEXT("• %s"), *Item->AsString()));
			}
			EvidenceText = FString::Join(Lines, TEXT("\n"));
		}
		const TArray<TSharedPtr<FJsonValue>>* EvidenceIds = nullptr;
		if (!Tables.IsEmpty() && Finding->TryGetArrayField(TEXT("evidence_ids"), EvidenceIds) && EvidenceIds && !EvidenceIds->IsEmpty())
		{
			FObject Filter = MakeShared<FJsonObject>();
			Filter->SetStringField(TEXT("evidence_id"), (*EvidenceIds)[0]->AsString());
			AddLink(FString::Printf(TEXT("Evidence for %s"), *Title.Left(80)), TEXT("Evidence"), Filter);
		}
		const FString NextStep = ReadString(Finding, TEXT("suggested_next_step"), TEXT(""));

		ResultsBox->AddSlot().AutoHeight().Padding(3.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
			.BorderBackgroundColor(SeverityColor(Severity))
			.Padding(8.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock)
					.Text(FText::FromString(FString::Printf(TEXT("[%s] %s"), *Severity.ToUpper(), *Title)))
					.Font(FAppStyle::GetFontStyle(TEXT("BoldFont")))
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f)
				[
					SNew(STextBlock).Text(FText::FromString(EvidenceLabel)).AutoWrapText(true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f)
				[
					SNew(STextBlock).Text(FText::FromString(EvidenceText)).AutoWrapText(true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 3.0f)
				[
					SNew(STextBlock).Text(FText::FromString(NextStep.IsEmpty() ? TEXT("") : FString::Printf(TEXT("Next: %s"), *NextStep))).AutoWrapText(true)
				]
			]
		];
	}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerfSentinelDashboardNavigationTest,
	"PerfSentinel.Analysis.DashboardNavigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPerfSentinelDashboardNavigationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TestTrue(TEXT("Use a short session key"), IsReportSessionKey(TEXT("Harbor_2026")));
	for (const TCHAR* Key : { TEXT(".."), TEXT(""), TEXT("../run"), TEXT("other\\run"), TEXT("C:trace"), TEXT("trace\n") })
	{
		TestFalse(TEXT("Never treat a path as a session key"), IsReportSessionKey(Key));
	}
	TestTrue(TEXT("Page from pinned generation"), IsPinnedPage(TEXT("abc"), TEXT("abc")));
	TestFalse(TEXT("Reject missing generation"), IsPinnedPage(TEXT("abc"), TEXT("")));
	TestFalse(TEXT("Reject stale cursor"), IsPinnedPage(TEXT("abc"), TEXT("def")));
	const TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
	Row->SetStringField(TEXT("session_id"), TEXT("Run_Test"));
	TestFalse(TEXT("Session name is not a playtest ID"), MatchesPlaytest(Row, TEXT("Run_Test")));
	Row->SetStringField(TEXT("run_id"), TEXT("Run_Test"));
	TestTrue(TEXT("Exact run matches"), MatchesPlaytest(Row, TEXT("Run_Test")));
	TestFalse(TEXT("Run ID is case-sensitive"), MatchesPlaytest(Row, TEXT("run_test")));
	TestFalse(TEXT("Run prefix is not a match"), MatchesPlaytest(Row, TEXT("Run")));
	Row->SetNumberField(TEXT("run_id"), 42);
	TestFalse(TEXT("Run ID must be a string"), MatchesPlaytest(Row, TEXT("42")));
	Row->SetStringField(TEXT("run_id"), TEXT(""));
	TestFalse(TEXT("A missing playtest cannot match legacy reports"), MatchesPlaytest(Row, TEXT("")));
	Row->SetNumberField(TEXT("start_seconds"), 1.0);
	Row->SetNumberField(TEXT("end_seconds"), 1.08);
	Row->SetStringField(TEXT("timebase"), TEXT("process_platform_seconds"));
	TestFalse(TEXT("Reject unrelated clocks"), HasTraceInterval(Row));
	Row->SetStringField(TEXT("timebase"), TEXT("trace_seconds"));
	TestTrue(TEXT("Trace interval can be inspected"), HasTraceInterval(Row));
	const TSharedRef<FJsonObject> Context = MakeShared<FJsonObject>();
	Context->SetStringField(TEXT("run_id"), TEXT("Run_Test"));
	Context->SetStringField(TEXT("session_id"), TEXT("capture-guid"));
	Context->SetNumberField(TEXT("process_id"), 57);
	const TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
	Data->SetObjectField(TEXT("context"), Context);
	Data->SetStringField(TEXT("trace_name"), TEXT("../untrusted.utrace"));
	Row->SetStringField(TEXT("table_name"), TEXT("load_requests"));
	Row->SetStringField(TEXT("id"), TEXT("99"));
	const FPerfSentinelTraceSelection Selection = MakeInspectorSelection(Data, Row, Row);
	TestTrue(TEXT("Reject trace outside the configured directory"), Selection.TraceName.IsEmpty());
	TestEqual(TEXT("Capture session, not report directory"), Selection.SessionId, FString(TEXT("capture-guid")));
	TestEqual(TEXT("Numeric PID"), Selection.ProcessId, FString(TEXT("57")));
	TestEqual(TEXT("Preserve request id"), Selection.RequestId, FString(TEXT("99")));
	TestEqual(TEXT("Preserve interval"), Selection.EndSeconds, 1.08);
	Row->SetNumberField(TEXT("end_seconds"), 0.5);
	TestFalse(TEXT("Reject reversed interval"), HasTraceInterval(Row));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerfSentinelBudgetRowsTest,
	"PerfSentinel.Analysis.ReportBudgetRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPerfSentinelBudgetRowsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FString Fixture = TEXT(R"json({
		"regression":{"baseline_updated":false,"deltas":{"p99":{"baseline":0,"current":78.8,"absolute_ms":78.8,"percent":null}}},
		"ci":{"enabled":false,"passed":true,"advisory_all_passed":false,
			"gates":[{"name":"p99_regression_percent","value":null,"limit":15,"passed":false}]}
	})json");
	TSharedPtr<FJsonObject> Root;
	if (!TestTrue(TEXT("Read budget fixture"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Fixture), Root)))
	{
		return false;
	}
	const FString Rows = FString::Join(BuildBudgetRows(Root), TEXT("\n"));
	TestTrue(TEXT("Absolute change is preserved"), Rows.Contains(TEXT("+78.80 ms (unavailable)")));
	TestTrue(TEXT("Missing percentage is not zero"), Rows.Contains(TEXT("unavailable  |  limit 15.00%")));
	TestTrue(TEXT("Skipped update remains visible"), Rows.Contains(TEXT("Baseline update: skipped")));
	TestTrue(TEXT("Use advisory outcome when CI is off"), Rows.Contains(TEXT("Advisory checks: review required")));
	TestFalse(TEXT("No false CI pass"), Rows.Contains(TEXT("CI gates: PASS")));
	const TSharedPtr<FJsonObject> Ci = ReportObject(Root, TEXT("ci"));
	if (!Ci.IsValid())
	{
		return false;
	}
	Ci->SetBoolField(TEXT("enabled"), true);
	Ci->SetBoolField(TEXT("passed"), false);
	TestTrue(TEXT("Honor explicit failure"), BuildBudgetRows(Root).Contains(FString(TEXT("CI gates: FAIL"))));
	return true;
}
#endif

#undef LOCTEXT_NAMESPACE
