// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetReport.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "TraceServices/AnalysisService.h"
#include "TraceServices/Model/AnalysisSession.h"
#include "TraceServices/Model/LoadTimeProfiler.h"

// The capture summary and full report consume the same provider tables. The projection
// is intentionally independent of the report size limit and never emits object names.
bool FEFAssetInspectorBridge::ReadTimings(const TraceServices::IAnalysisSession& Session, double Start, double End, FEFAssetTimingWindow& Out)
{
	Out = {};
	const auto* Provider = TraceServices::ReadLoadTimeProfilerProvider(Session);
	if (!Provider || !FMath::IsFinite(Start) || !FMath::IsFinite(End) || Start < 0 || End < Start) return false;
	{
		using FRow = TraceServices::FPackagesTableRow;
		TUniquePtr<TraceServices::ITable<FRow>> Table(Provider->CreatePackageDetailsTable(Start, End));
		TUniquePtr<TraceServices::ITableReader<FRow>> Reader(Table ? Table->CreateReader() : nullptr);
		Out.bHasWork = Reader.IsValid();
		for (; Reader && Reader->IsValid(); Reader->NextRow())
		{
			if (const auto* Row = Reader->GetCurrentRow())
			{
				Out.MainThreadMs += Row->MainThreadTime * 1000.;
				Out.AsyncThreadMs += Row->AsyncLoadingThreadTime * 1000.;
			}
		}
	}
	{
		using FRow = TraceServices::FRequestsTableRow;
		TUniquePtr<TraceServices::ITable<FRow>> Table(Provider->CreateRequestsTable(Start, End));
		TUniquePtr<TraceServices::ITableReader<FRow>> Reader(Table ? Table->CreateReader() : nullptr);
		for (; Reader && Reader->IsValid(); Reader->NextRow())
		{
			if (const auto* Row = Reader->GetCurrentRow())
				Out.Requests.Add(FEFAssetTimingWindow::FRequest{ LexToString(Row->Id), Row->StartTime, Row->Duration * 1000. });
		}
	}
	return true;
}

namespace EFAssetAudit
{
	bool FReportJob::ExtractTrace(FString& Error) const
	{
		const auto Session = Service->Analyze(*Selection.TracePath);
		if (!Session || !Session->IsAnalysisComplete())
		{
			Error = TEXT("Could not analyze selected trace.");
			return false;
		}
		TraceServices::FAnalysisSessionReadScope ReadScope(*Session);
		const auto* Provider = TraceServices::ReadLoadTimeProfilerProvider(*Session);
		const double Start = Selection.StartSeconds < 0 ? 0. : Selection.StartSeconds;
		const double End = Selection.EndSeconds < 0 ? Session->GetDurationSeconds() : Selection.EndSeconds;
		if (!Provider || !FMath::IsFinite(Start) || !FMath::IsFinite(End) || End < Start || Start > Session->GetDurationSeconds())
		{
			Error = TEXT("No load-time provider or invalid trace window. Capture the loadtime channel and verify trace seconds.");
			return false;
		}
		const auto Root = MakeShared<FJsonObject>();
		const auto Context = MakeShared<FJsonObject>();
		Context->SetStringField(TEXT("buildId"), Selection.BuildId);
		Context->SetStringField(TEXT("runId"), Selection.RunId);
		Context->SetStringField(TEXT("processId"), Selection.ProcessId);
		Context->SetStringField(TEXT("sessionId"), Selection.SessionId);
		Context->SetStringField(TEXT("timebase"), TEXT("trace_seconds"));
		Context->SetNumberField(TEXT("start"), Start);
		Context->SetNumberField(TEXT("end"), End);
		Root->SetStringField(TEXT("schema"), TEXT("Extended.AssetLoads.1"));
		Root->SetObjectField(TEXT("context"), Context);
		TArray<FString> Gaps;
		if (End > Session->GetDurationSeconds()) Gaps.Add(TEXT("Trace ends inside the selected window"));
		{
			using FRowType = TraceServices::FPackagesTableRow;
			TUniquePtr<TraceServices::ITable<FRowType>> Table(Provider->CreatePackageDetailsTable(Start, End));
			TUniquePtr<TraceServices::ITableReader<FRowType>> Reader(Table ? Table->CreateReader() : nullptr);
			TArray<TSharedPtr<FJsonValue>> Rows;
			if (!Reader) Gaps.Add(TEXT("Missing package_loads"));
			for (; Reader && Reader->IsValid(); Reader->NextRow())
			{
				if (bCancelled.Load()) return false;
				if (Rows.Num() >= 50000) { Gaps.Add(TEXT("Truncated package_loads")); break; }
				const auto* Row = Reader->GetCurrentRow();
				if (!Row || !Row->PackageInfo) { Gaps.AddUnique(TEXT("Incomplete package_loads")); continue; }
				const auto Item = MakeShared<FJsonObject>();
				Item->SetNumberField(TEXT("id"), Row->PackageInfo->Id);
				Item->SetStringField(TEXT("package"), Row->PackageInfo->Name ? Row->PackageInfo->Name : TEXT(""));
				Item->SetStringField(TEXT("request_id"), LexToString(Row->PackageInfo->RequestId));
				Item->SetNumberField(TEXT("serialized_bytes"), static_cast<double>(Row->TotalSerializedSize));
				Item->SetNumberField(TEXT("header_bytes"), static_cast<double>(Row->SerializedHeaderSize));
				Item->SetNumberField(TEXT("export_count"), static_cast<double>(Row->SerializedExportsCount));
				Item->SetNumberField(TEXT("export_bytes"), static_cast<double>(Row->SerializedExportsSize));
				Item->SetNumberField(TEXT("main_thread_ms"), Row->MainThreadTime * 1000.0);
				Item->SetNumberField(TEXT("async_loading_thread_ms"), Row->AsyncLoadingThreadTime * 1000.0);
				Item->SetNumberField(TEXT("total_ms"), (Row->MainThreadTime + Row->AsyncLoadingThreadTime) * 1000.0);
				Rows.Add(MakeShared<FJsonValueObject>(Item));
			}
			Root->SetArrayField(TEXT("package_loads"), Rows);
		}
		{
			using FRowType = TraceServices::FExportsTableRow;
			TUniquePtr<TraceServices::ITable<FRowType>> Table(Provider->CreateExportDetailsTable(Start, End));
			TUniquePtr<TraceServices::ITableReader<FRowType>> Reader(Table ? Table->CreateReader() : nullptr);
			TArray<TSharedPtr<FJsonValue>> Rows;
			if (!Reader) Gaps.Add(TEXT("Missing export_loads"));
			for (; Reader && Reader->IsValid(); Reader->NextRow())
			{
				if (bCancelled.Load()) return false;
				if (Rows.Num() >= 50000) { Gaps.Add(TEXT("Truncated export_loads")); break; }
				const auto* Row = Reader->GetCurrentRow();
				if (!Row || !Row->ExportInfo) { Gaps.AddUnique(TEXT("Incomplete export_loads")); continue; }
				const auto Item = MakeShared<FJsonObject>();
				Item->SetNumberField(TEXT("id"), Row->ExportInfo->Id);
				Item->SetStringField(TEXT("package"), Row->ExportInfo->Package && Row->ExportInfo->Package->Name ? Row->ExportInfo->Package->Name : TEXT(""));
				Item->SetStringField(TEXT("class"), Row->ExportInfo->Class && Row->ExportInfo->Class->Name ? Row->ExportInfo->Class->Name : TEXT(""));
				Item->SetStringField(TEXT("event"), TraceServices::GetLoadTimeProfilerObjectEventTypeString(Row->EventType));
				Item->SetNumberField(TEXT("serialized_bytes"), static_cast<double>(Row->SerializedSize));
				Item->SetNumberField(TEXT("main_thread_ms"), Row->MainThreadTime * 1000.0);
				Item->SetNumberField(TEXT("async_loading_thread_ms"), Row->AsyncLoadingThreadTime * 1000.0);
				Item->SetNumberField(TEXT("total_ms"), (Row->MainThreadTime + Row->AsyncLoadingThreadTime) * 1000.0);
				if (Row->ExportInfo->Package) Item->SetNumberField(TEXT("package_id"), Row->ExportInfo->Package->Id);
				Rows.Add(MakeShared<FJsonValueObject>(Item));
			}
			Root->SetArrayField(TEXT("export_loads"), Rows);
		}
		{
			using FRowType = TraceServices::FRequestsTableRow;
			TUniquePtr<TraceServices::ITable<FRowType>> Table(Provider->CreateRequestsTable(Start, End));
			TUniquePtr<TraceServices::ITableReader<FRowType>> Reader(Table ? Table->CreateReader() : nullptr);
			TArray<TSharedPtr<FJsonValue>> Rows;
			if (!Reader) Gaps.Add(TEXT("Missing load_requests"));
			for (; Reader && Reader->IsValid(); Reader->NextRow())
			{
				if (bCancelled.Load()) return false;
				if (Rows.Num() >= 50000) { Gaps.Add(TEXT("Truncated load_requests")); break; }
				const auto* Row = Reader->GetCurrentRow();
				if (!Row) { Gaps.AddUnique(TEXT("Incomplete load_requests")); continue; }
				const auto Item = MakeShared<FJsonObject>();
				Item->SetStringField(TEXT("id"), LexToString(Row->Id));
				Item->SetStringField(TEXT("name"), Row->Name ? Row->Name : TEXT(""));
				Item->SetNumberField(TEXT("start_seconds"), Row->StartTime);
				Item->SetNumberField(TEXT("duration_ms"), Row->Duration * 1000.0);
				Item->SetNumberField(TEXT("package_count"), Row->Packages.Num());
				Rows.Add(MakeShared<FJsonValueObject>(Item));
			}
			Root->SetArrayField(TEXT("load_requests"), Rows);
		}
		TArray<TSharedPtr<FJsonValue>> Reasons;
		for (const auto& Gap : Gaps) Reasons.Add(MakeShared<FJsonValueString>(Gap));
		Root->SetArrayField(TEXT("gaps"), Reasons);
		FString Json;
		auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
		if (!FJsonSerializer::Serialize(Root, Writer) || FTCHARToUTF8(*Json).Length() > 64 * 1024 * 1024 ||
			!FFileHelper::SaveStringToFile(Json, *TraceFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			Error = TEXT("Cannot save load tables. Select a shorter capture window.");
			return false;
		}
		return true;
	}
}
