// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "EFAssetAudit.h"
#include "Assets/EFAssetInspectorBridge.h"

class FJsonObject;
namespace TraceServices { class IAnalysisService; }

namespace EFAssetAudit
{
	struct FReportInputs
	{
		FOptions ScanOptions;
		FString Profile, Inventory, Baseline, Graph, Trace, Html;
		FEFAssetInspectorSelection Selection;
		bool bRequireComplete = false;
		bool bFailOnPolicy = false;
	};

	/** Per-invocation work files. Game-thread policy checks and UObject queries precede background work. */
	struct FReportJob
	{
		~FReportJob();
		void Cancel() { bCancelled.Store(true); }
		bool Prepare(FReportInputs Inputs, const FString& Destination, FString& Error);
		int32 Execute(FString& Error);
		bool Save(const FString& Destination) const;

		FString Document;
		TSharedPtr<FJsonObject> Result;
	private:
		TAtomic<bool> bCancelled{false};
		FString Python, Arguments, GraphFile, TraceFile, OutputFile;
		TArray<FString> InputFiles;
		FEFAssetInspectorSelection Selection;
		TSharedPtr<TraceServices::IAnalysisService> Service;
		bool ExtractTrace(FString& Error) const;
	};

	bool ExportCookRecords(const FString& Registry, const FString& Profile, const FString& Destination, FString& Error);
	bool AllowedPath(const FString& Path, bool bWrite);
	bool ReadReport(const FString& File, FString& Document, TSharedPtr<FJsonObject>& Result, FString& Error);
	bool ParseReport(const FString& Document, TSharedPtr<FJsonObject>& Result);
}
