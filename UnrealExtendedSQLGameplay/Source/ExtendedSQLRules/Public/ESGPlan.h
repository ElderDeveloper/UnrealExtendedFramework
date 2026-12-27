// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGContext.h"
#include "ESQLSession.h"
#include "ESQLWorld.h"

/** Authenticated, host-only input. Retries keep the same scope, issuer, request and canonical intent. */
struct EXTENDEDSQLRULES_API FESGRequest
{
	FString Scope, Issuer, Request;
	int64 Now = 0;
	int64 ExpectedRevision = -1;
	bool bPreview = false;
	/** Optional host diagnostics. Costs describe this execution, never an earlier receipt. */
	bool bTrace = false;
	/** Stable client input. Supply a host resolver for untrusted requests, never a client plan. */
	FString Input;
	/** Called after receipt lookup, on the game thread. Return null to deny. */
	TFunction<TSharedPtr<FJsonObject>(const FJsonObject&, const FJsonObject&)> Resolve;
	/** Optional final authorization filter, also called when replaying. */
	TFunction<bool()> Disclose;
	/** Exact receipt lookup only. Missing evidence returns outcome_unknown without planning or writing. */
	bool bReceiptOnly = false;
};

struct EXTENDEDSQLRULES_API FESGCost
{
	int64 ReadSteps = 0, WriteSteps = 0, BoundBytes = 0;
	int32 Statements = 0, Reads = 0, Reductions = 0;
	/** True if a native projection prepared this settlement on the SQL worker. */
	bool bProjected = false;
	double ElapsedMs = 0;
	/** Worker time spent in the provider projection, including serialization. */
	double ProjectionUs = 0;
};

struct EXTENDEDSQLRULES_API FESGResult
{
	bool bAccepted = false, bReplay = false, bTerminal = false;
	int64 Revision = 0;
	int32 Step = 0;
	FString Reason, Output;
	FESGCost Cost;
	/** New commits only. Never send the host event stream to a guest. */
	TArray<TSharedPtr<FJsonValue>> Events;
};

namespace ESG
{
	/** One validated whole-pool change. Rules assigns sequence numbers in submission order. */
	using FPoolEvent = TFunctionRef<void(const FString& Owner, const FString& Field, const FString& Source,
		int64 BeforeUnits, int64 AfterUnits)>;
	/** Provider-specific batch projection. Both functions are native and pure. A false
	 * preparation selects the normal evaluator, including its durable refusal semantics.
	 * The projection may only prepare changes to its own records. Rules fences the scope,
	 * appends events and stores the same receipt as an ordinary gameplay plan. */
	struct FFrameProjection
	{
		const TCHAR* (*Select)() = nullptr;
		bool (*Prepare)(const FString& Input, const FESQLResult& Read, FESGContext& Context,
			FESQLStatement& Write, FESQLStatement& OwnerWrite, FString& CanonicalPlan, FPoolEvent Emit) = nullptr;
	};
	EXTENDEDSQLRULES_API void SetAttributeFrameProjection(FFrameProjection Projection);
	/** Inspect all headers and programs before decoding fields. Name every owner the worker
	 * may access. False requests a full evaluation. No callback may reach the host. */
	using FAdvanceOwners = bool (*)(const FJsonObject& State, int64 Now, TSet<FString>& Owners);
	/** Effects opts in only for detached, self-contained deadlines. Unregister on shutdown. */
	EXTENDEDSQLRULES_API void SetAdvanceProjection(bool (*CanAdvance)(const FJsonObject& State), FAdvanceOwners PickOwners = nullptr);
	/** Append before creating the world. Reopening an existing profile requires the same schema. */
	EXTENDEDSQLRULES_API FString Schema();
	/** Immutable history for managed bundles, including the original module-document format. */
	EXTENDEDSQLRULES_API TArray<FESQLRelease> Releases();
	/** Install a trusted registry produced by Tools/sqlrules.py after loading project contracts. */
	EXTENDEDSQLRULES_API bool InstallSQLRules(TSharedRef<FESQLSession> Session, const FString& Registry, FString& Error);
	/** Synchronous validation for UESQLSubsystem::OpenCheckedBundle. */
	EXTENDEDSQLRULES_API FESQLResult CheckCatalog(FESQLSession& Candidate);
	/** Host-only in-memory evaluation. State changes only on success. */
	EXTENDEDSQLRULES_API FESGResult Evaluate(const FESGRequest& Request, const FJsonObject& Plan, TSharedRef<FJsonObject>& State);
	/** Authority-only retention. Remove guest reply details and keep durable conflict and outcome evidence. */
	EXTENDEDSQLRULES_API void PruneGuestReceipt(TSharedRef<FESQLSession> Session, const FString& Scope,
		const FString& Issuer, FGuid RequestId, TFunction<void(FESQLResult)> Reply);
	/** Exactly one reply. The session's normal Update/Close pump delivers it. */
	EXTENDEDSQLRULES_API void Submit(TSharedRef<FESQLSession> Session, FESGRequest Request, TFunction<void(FESGResult)> Reply);
	EXTENDEDSQLRULES_API bool Actions(FESGContext& C, const TArray<TSharedPtr<FJsonValue>>& Steps);
}
