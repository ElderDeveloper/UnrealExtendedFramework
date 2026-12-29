// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "PerfSentinelReportView.h"

#include "PerfSentinelSettings.h"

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

void SPerfSentinelReportView::Construct(const FArguments& InArgs)
{
	(void)InArgs;
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(6.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f)
			[
				SNew(SButton).Text(LOCTEXT("Refresh", "Refresh")).OnClicked(this, &SPerfSentinelReportView::HandleRefresh)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f)
			[
				SNew(SButton).Text(LOCTEXT("OpenReport", "Open JSON")).OnClicked(this, &SPerfSentinelReportView::HandleOpenReport)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2.0f)
			[
				SNew(SButton).Text(LOCTEXT("OpenFolder", "Open Folder")).OnClicked(this, &SPerfSentinelReportView::HandleOpenFolder)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8.0f, 2.0f)
		[
			SAssignNew(StatusText, STextBlock).AutoWrapText(true)
		]
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(6.0f)
		[
			SNew(SScrollBox)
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

FString SPerfSentinelReportView::FindNewestReport() const
{
	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	if (!Settings)
	{
		return FString();
	}

	TArray<FString> Files;
	IFileManager::Get().FindFilesRecursive(Files, *Settings->GetResolvedReportOutputDirectory(), TEXT("findings.json"), true, false, false);
	FString Newest;
	FDateTime NewestTime = FDateTime::MinValue();
	for (const FString& File : Files)
	{
		const FDateTime Timestamp = IFileManager::Get().GetTimeStamp(*File);
		if (Newest.IsEmpty() || Timestamp > NewestTime)
		{
			Newest = File;
			NewestTime = Timestamp;
		}
	}
	return Newest;
}

void SPerfSentinelReportView::AddMessage(const FText& Message)
{
	ResultsBox->AddSlot().AutoHeight().Padding(4.0f)
	[
		SNew(STextBlock).Text(Message).AutoWrapText(true)
	];
}

void SPerfSentinelReportView::RefreshReport()
{
	if (!ResultsBox.IsValid() || !StatusText.IsValid())
	{
		return;
	}
	ResultsBox->ClearChildren();
	ReportPath = FindNewestReport();
	if (ReportPath.IsEmpty())
	{
		StatusText->SetText(LOCTEXT("NoReport", "No PerfSentinel report has been generated yet."));
		return;
	}

	FString Contents;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Contents, *ReportPath)
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Contents), Root)
		|| !Root.IsValid())
	{
		StatusText->SetText(FText::Format(LOCTEXT("InvalidReport", "Could not read report: {0}"), FText::FromString(ReportPath)));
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
		const FString EvidenceLevel = ReadString(Finding, TEXT("evidence_level"));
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
