// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#if !UE_BUILD_SHIPPING
#include "ESGCommitEvents.h"
#include "Messages/EFGameplayTrace.h"

namespace ESG
{
	// Projects can return arbitrary strings (including user data) as a refusal. Use only known codes.
	inline const TCHAR* InspectionReason(const FString& Reason)
	{
		for (const TCHAR* Code : {TEXT("invalid_request"), TEXT("request_conflict"), TEXT("outcome_unknown"),
			TEXT("not_decided"), TEXT("alarm_first"),
			TEXT("stale_revision"), TEXT("permission_denied"), TEXT("denied"), TEXT("permission_expired"),
			TEXT("busy"), TEXT("closed"), TEXT("read_timeout"), TEXT("read_failed"), TEXT("write_failed"),
			TEXT("incompatible_state"), TEXT("scope_too_large"), TEXT("plan_too_large"), TEXT("action_budget"), TEXT("event_budget"),
			TEXT("duplicate_grant"), TEXT("reader_behind"), TEXT("insufficient"), TEXT("not_enough"),
			TEXT("no_room"), TEXT("missing_item"), TEXT("unknown_operation"), TEXT("stale_quest")})
		{
			if (Reason == Code) return Code;
		}
		return TEXT("Other refusal");
	}

	inline void InspectionResult(const EFGameplayTrace::FContinuation& Trace, const FESGRequest& Request,
		const FESGResult& Result)
	{
		if (Result.Reason == TEXT("private"))
		{
			Trace.Emit(TEXT("SQL.Result"), EEFTraceOutcome::Skipped, TEXT("Disclosure denied"));
			return;
		}
		const bool bCommit = Result.bAccepted && Result.bTerminal && !Request.bPreview && !Result.bReplay && !Result.bIdle;
		const EEFTraceOutcome Outcome = Result.bReplay ? EEFTraceOutcome::Duplicate :
			!Result.bAccepted ? EEFTraceOutcome::Rejected : Result.bIdle ? EEFTraceOutcome::Skipped :
			bCommit ? EEFTraceOutcome::Changed : EEFTraceOutcome::Accepted;
		const TCHAR* Decision = !Result.bAccepted ? InspectionReason(Result.Reason) :
			Result.bIdle ? TEXT("Idle") : bCommit ? TEXT("Committed") : TEXT("Accepted");
		Trace.Emit(TEXT("SQL.Result"), Outcome, FString::Printf(
			TEXT("%s%s%s  Revision=%s  FailedStep=%d  Terminal=%d"),
			Result.bReplay ? TEXT("Replay ") : TEXT(""), Request.bPreview ? TEXT("Preview ") : TEXT(""),
			Decision, *LexToString(Result.Revision), Result.Step, Result.bTerminal), Request.TraceContext.Get());
		if (!bCommit) return;

		const FCommitEvents Events(Result);
		for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(FCommitEvents::Kinds)); ++Index)
		{
			if (!Events.Counts[Index]) continue;
			const auto& Kind = FCommitEvents::Kinds[Index];
			Trace.Emit(Kind.Stage, EEFTraceOutcome::Changed,
				FString::Printf(TEXT("%s  Events=%d"), Kind.Event, Events.Counts[Index]));
		}
	}
}
#endif
