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
	/** For tools and tests on the host. Fills Trace and Changes of the result. Slower, and never for a guest. */
	bool bExplain = false;
	/** Stable client input. Supply a host resolver for untrusted requests, never a client plan. */
	FString Input;
	/** Called after receipt lookup, on the game thread. Return null to deny. */
	TFunction<TSharedPtr<FJsonObject>(const FJsonObject&, const FJsonObject&)> Resolve;
	/** Optional final authorization filter, also called when replaying. */
	TFunction<bool()> Disclose;
	/** Exact receipt lookup only. Missing evidence returns outcome_unknown without planning or writing. */
	bool bReceiptOnly = false;
	/** Host work that finds its own progress in the scope, such as an alarm. It stores no answer, so the
	 * save does not grow with every wake, and a plan that changes nothing writes nothing. After a lost
	 * reply look at the scope. Never use it for a purchase, a reward or a guest. */
	bool bTransient = false;
	/** The sender can divide this work, such as a page of the alarm. Its commit keeps to the share of an ordinary plan
	 * (ESG::PlanSteps), like one for a guest, and plan_too_large asks for a smaller part. Any other plan of the host may
	 * take all that the session allows. */
	bool bDivisible = false;
#if !UE_BUILD_SHIPPING
	/** Optional owner for local inspection outside a gameplay action. Never part of the SQL input or receipt. */
	TWeakObjectPtr<const UObject> TraceContext;
#endif
	/** Optional game-thread source for a standalone session. An owning SQL subsystem always wins.
	 * No context means no game message. Never used in the input, authorization or receipt. */
	TWeakObjectPtr<const UObject> MessageContext;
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
	/** An accepted transient request that found nothing to do. Nothing was written and the revision is the old one. */
	bool bIdle = false;
	int64 Revision = 0;
	int32 Step = 0;
	FString Reason, Output;
	/** Host diagnostics. The place of a misspelled operation or argument, such as plan.do[1].then[0].count, or the
	 * damaged record behind incompatible_state, such as items/stacks/sword. */
	FString Where;
	FESGCost Cost;
	/** New commits only. Read them, never change them. Never send the host event stream to a guest. */
	TArray<TSharedPtr<FJsonValue>> Events;
	/** With bExplain: every operation in its order with depth, arguments, answer, the conditions that it asked and
	 * its refusal. "undone" marks steps whose changes a later refusal took back. Empty for a stored answer. */
	TArray<TSharedPtr<FJsonValue>> Trace;
	/** With bExplain: up to 256 records that the plan changed, with their content before and after. */
	TArray<TSharedPtr<FJsonValue>> Changes;
};

/** Work of a feature that follows from what a plan changed in another one, such as an effect whose strength reads
 * an attribute. It runs once at the end of a successful plan, inside its transaction and with the authority of the
 * host, but only if rows of a watched feature changed. A refusal undoes this work alone, never the plan: leave
 * it to an alarm to try again. Native, pure and quick when nothing concerns it. After effect_advance it may run on the
 * SQL worker. There Context.Authority is not set, and nothing but the context may be touched. */
struct EXTENDEDSQLRULES_API FESGFollowUp
{
	bool (*Settle)(FESGContext& Context) = nullptr;
	/** Names of features, or "*" for every one, also those of a project. Context.Found holds the rows before the change.
	 * A plan that only reports events changes no rows and calls nobody. Read those from the log. */
	TArray<FString> Watches;
	/** Optional, for a follow-up that watches attributes or everything. Many hits at once are settled in SQL without the evaluator. That
	 * is only right for an owner whose pools no follow-up reads. Return true if a new amount of a pool of this owner
	 * can matter here. Without this function every hit takes the full way. Native, pure and safe on any thread. */
	bool (*Concerns)(const FJsonObject& Root, const FString& Owner) = nullptr;
};

namespace ESG
{
	/** Steps of SQLite that an ordinary commit may take: a plan for a guest, a pool frame, a part of divided work. */
	inline constexpr int32 PlanSteps = 30000;
	/** The limits of a session for gameplay. They leave room for work of the host that is rare and cannot be divided, such as
	 * opening an old world, a rename or the live values of a save. Open Gameplay World and the sandbox have them. Call
	 * this for a profile of your own, or set the same budgets in its file. With less room every plan may take all of it. */
	EXTENDEDSQLRULES_API void SetSessionLimits(FESQLLimits& Limits);

	/** True for a refusal that says nothing about the work itself, only "not now": the plan has no calls or events left, or
	 * effects that are due have to be settled first. Leave the work as it is, end the page and answer `more`. Do not count
	 * it as a failed try and do not put the work aside. bAlone says that nothing else has used this plan before. Then a
	 * full plan is the fault of the work, but effects that come first still are not. */
	EXTENDEDSQLRULES_API bool IsNotNow(const FString& Reason, bool bAlone);
	/** One entry per feature, registered in StartupModule. Attributes come first, then the features that use them. */
	EXTENDEDSQLRULES_API bool RegisterFollowUp(const FString& Feature, const FESGFollowUp& FollowUp);
	EXTENDEDSQLRULES_API void UnregisterFollowUp(const FString& Feature);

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
	/** Effects opts in only for detached, self-contained deadlines. The check runs on a worker and
	 * reads immutable rows. No callback may reach the host. Unregister on shutdown. */
	EXTENDEDSQLRULES_API void SetAdvanceProjection(bool (*CanAdvance)(const FJsonObject& State));
	/** Append before creating the world. Reopening an existing profile requires the same schema. */
	EXTENDEDSQLRULES_API FString Schema();
	/** For SQL that reads the rows of a scope by itself: the row layouts that this build understands, as a condition on the
	 * version of the module header, "h.version BETWEEN 2 AND 4". */
	EXTENDEDSQLRULES_API FString ReadsLayout(const TCHAR* Version);
	/** Immutable history for managed bundles, including the original module-document format. */
	EXTENDEDSQLRULES_API TArray<FESQLRelease> Releases();
	/** Install a trusted registry produced by Tools/sqlrules.py after loading project contracts. */
	EXTENDEDSQLRULES_API bool InstallSQLRules(TSharedRef<FESQLSession> Session, const FString& Registry, FString& Error);
	/** Synchronous validation for UESQLSubsystem::OpenCheckedBundle. */
	EXTENDEDSQLRULES_API FESQLResult CheckCatalog(FESQLSession& Candidate);
	/** Host-only in-memory evaluation. State changes only on success. */
	EXTENDEDSQLRULES_API FESGResult Evaluate(const FESGRequest& Request, const FJsonObject& Plan, TSharedRef<FJsonObject>& State);
	/** Authority-only retention. Remove guest reply details and keep durable conflict and outcome evidence. Name the
	 * epoch of the request for an answer from before a restore. Zero stands for the running one. */
	EXTENDEDSQLRULES_API void PruneGuestReceipt(TSharedRef<FESQLSession> Session, const FString& Scope,
		const FString& Issuer, FGuid RequestId, TFunction<void(FESQLResult)> Reply, int64 Epoch = 0);
	/** The issuer of the marks that keep an occurrence of rule_note from counting twice. */
	inline constexpr const TCHAR* Occurrences = TEXT("~evidence");
	/** Host maintenance. Delete up to Limit stored answers of one issuer that are not newer than a scope
	 * revision. Repeat while the result reports that many changes. A deleted answer is gone: the same
	 * request would run again as new work. Keep answers as long as their sender may still repeat them.
	 * With Occurrences as the issuer it deletes the marks of rule_note. Then an old occurrence would count again. */
	EXTENDEDSQLRULES_API void ForgetReceipts(TSharedRef<FESQLSession> Session, const FString& Scope,
		const FString& Issuer, int64 ThroughRevision, int32 Limit, TFunction<void(FESQLResult)> Reply);
	/** Exactly one reply. The session's normal Update/Close pump delivers it. */
	EXTENDEDSQLRULES_API void Submit(TSharedRef<FESQLSession> Session, FESGRequest Request, TFunction<void(FESGResult)> Reply);
	EXTENDEDSQLRULES_API bool Actions(FESGContext& C, const TArray<TSharedPtr<FJsonValue>>& Steps);
	/** Fill names such as "@event.shop" into authored steps or a condition before they run. Find receives each name
	 * without its @ and sets the value, or leaves it alone if the name belongs to somebody else. It returns false after
	 * Context.Fail to refuse. A name with a dot belongs to the feature that runs the steps later: "bind" of a plan lets
	 * it pass. So does a refused name inside content that another feature keeps and fills in by itself, such as the nodes
	 * of a dialogue in a step. The given value itself is never changed. Find never sees "@issuer", which stands for whoever
	 * runs a step at last, "@member" in an inner loop and "@event.shop" in the actions of an inner trigger. */
	EXTENDEDSQLRULES_API bool FillNames(FESGContext& C, TSharedPtr<FJsonValue>& Value,
		TFunctionRef<bool(const FString& Name, TSharedPtr<FJsonValue>& Out)> Find);
	/** Check the names of operations and arguments in authored steps or in a condition that a feature keeps for later,
	 * as a plan is checked before it starts. Empty, or the reason. Where receives the place below Path. Values
	 * that are filled in later, such as "@name", pass. With bComplete an argument that an operation needs and the author
	 * has left out is refused too, as missing_argument_amount. Only for steps to which the feature adds nothing. */
	EXTENDEDSQLRULES_API FString CheckSteps(const FESGContext& C, const TArray<TSharedPtr<FJsonValue>>& Steps, FString& Where, const FString& Path = TEXT("steps"), bool bComplete = false);
	EXTENDEDSQLRULES_API FString CheckCondition(const FESGContext& C, const TSharedPtr<FJsonValue>& Condition, FString& Where, const FString& Path = TEXT("condition"), bool bComplete = false);
}
