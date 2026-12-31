// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace TraceServices { class IAnalysisSession; }

/** Performance-only projection. Package identities and export data stay in the Inspector. */
struct FEFAssetTimingWindow
{
	struct FRequest
	{
		FString Id;
		double StartSeconds, DurationMs;
	};
	TArray<FRequest> Requests;
	double MainThreadMs = 0., AsyncThreadMs = 0.;
	bool bHasWork = false;
};

/** Capture context only. The Inspector resolves packages locally on the trace clock. */
struct FEFAssetInspectorSelection
{
	FString BuildId, RunId, SessionId, ProcessId, RequestId;
	FString TracePath, ReportPath;
	double StartSeconds = -1, EndSeconds = -1;
};

struct EXTENDEDFOUNDATIONEDITOR_API FEFAssetInspectorBridge
{
	/** Caller holds the TraceServices session read scope. No provider references escape this call. */
	static bool ReadTimings(const TraceServices::IAnalysisSession& Session, double Start, double End, FEFAssetTimingWindow& Out);
	static bool IsAvailable();
	static bool Open(const FEFAssetInspectorSelection& Selection);
};
