// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#if !UE_BUILD_SHIPPING
#include "ESGPlan.h"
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

		// Count committed event types, never serialize payloads. item_given and item_gained
		// can describe the same grant. Keep their counts separate, never add them as quantities.
		struct FSummary { const TCHAR* Event; const TCHAR* Stage; int32 Count = 0; };
		FSummary Summaries[] = {
			{TEXT("loot_paid"), TEXT("SQL.Reward")}, {TEXT("quest_reward_paid"), TEXT("SQL.Reward")},
			{TEXT("quest_rewarded"), TEXT("SQL.Reward")}, {TEXT("item_given"), TEXT("SQL.Inventory")},
			{TEXT("item_gained"), TEXT("SQL.Inventory")}, {TEXT("item_lost"), TEXT("SQL.Inventory")},
			{TEXT("item_moved"), TEXT("SQL.Inventory")}, {TEXT("item_used"), TEXT("SQL.Inventory")},
			{TEXT("item_taken"), TEXT("SQL.Inventory")}, {TEXT("item_changed"), TEXT("SQL.Inventory")}
		};
		for (const auto& Value : Result.Events)
		{
			FString Name;
			if (!Value || Value->Type != EJson::Object || !Value->AsObject()->TryGetStringField(TEXT("event"), Name)) continue;
			for (auto& Summary : Summaries)
				if (Name == Summary.Event) { ++Summary.Count; break; }
		}
		for (const auto& Summary : Summaries)
			if (Summary.Count) Trace.Emit(Summary.Stage, EEFTraceOutcome::Changed,
				FString::Printf(TEXT("%s  Events=%d"), Summary.Event, Summary.Count));
	}
}
#endif
