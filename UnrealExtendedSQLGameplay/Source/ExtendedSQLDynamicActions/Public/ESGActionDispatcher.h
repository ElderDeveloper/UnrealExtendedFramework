// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGActionOutbox.h"
#include "ESGPlan.h"

/** Game-thread admission budget. Share one instance between dispatchers in
 * the same host frame. Work awaiting a SQL reply retains its visit allowance. */
class EXTENDEDSQLDYNAMICACTIONS_API FESGActionFrameBudget
{
public:
	explicit FESGActionFrameBudget(int32 VisitLimit=192, int32 OperationLimit=8);
private:
	friend class FESGActionDispatcher;
	const int32 MaxVisits, MaxOperations;
	uint64 Frame=0;
	int32 Held=0, Finished=0, Operations=0;
	void Sync();
	bool Reserve(int32 Visits);
	void Finish(int32 Visits);
};

enum class EESGActionSlice : uint8
{
	Idle, Reading, InFlight, NeedsProof, FrameFull, Submitted, Blocked, Closed
};

/** Host-only diagnostics for a single submission, including a refusal or replay. */
struct EXTENDEDSQLDYNAMICACTIONS_API FESGActionDelivery
{
	FESGActionHead Head;
	FString Request;
	uint64 SubmittedFrame=0, CompletedFrame=0;
	FESGResult Result;
};

/** One ordered consumer per session, scope and authenticated issuer. Construct
 * with MakeShared. Wake on a committed queue notification. A new consumer
 * always scans durable state once, including after a world reopen. */
class EXTENDEDSQLDYNAMICACTIONS_API FESGActionDispatcher : public TSharedFromThis<FESGActionDispatcher>
{
public:
	FESGActionDispatcher(TSharedRef<FESQLSession> Session, FString Scope, FString Issuer,
		TSharedRef<FESGActionFrameBudget> FrameBudget);

	/** Look again from the start. A head that nobody has submitted yet is read again too. */
	void Wake();
	bool Peek(FESGActionHead& Out) const;

	/** Start at most one read or checked branch. When Peek returns a head,
	 * supply the durable request ID, a fresh target generation (0 if unlocked)
	 * and a receipt handler. A submitted operation delivers exactly one reply.
	 * After a nonterminal reply retry the same ID. A reaction with a terminal
	 * refusal stays queued, and the other actions of the player go on. Blocked
	 * means that only such reactions are left, or that a read failed. Wake tries
	 * them again. Idle, Blocked and FrameFull never query the database. */
	EESGActionSlice Pump(int64 Now, FString Request={}, int64 CurrentTargetGeneration=0,
		TFunction<void(FESGActionDelivery)> Reply={});

	/** Leave the current head for the next Wake and look at the other actions. False while it is in flight. */
	bool Skip();

	/** Drop the current head for good and say why. Reply as in Pump. */
	EESGActionSlice Discard(int64 Now, FString Request, const FString& Reason, TFunction<void(FESGActionDelivery)> Reply);
private:
	EESGActionSlice Send(int64 Now, FString Request, FString Plan, int32 Visits, TFunction<void(FESGActionDelivery)> Reply);
	TWeakPtr<FESQLSession> Database;
	FString WorldScope, Player, RetryRequest;
	TSharedRef<FESGActionFrameBudget> Budget;
	TOptional<FESGActionHead> Ready;
	/** Heads up to this sequence had their turn since the last Wake. */
	int64 After=0;
	bool bBusy=false, bScan=true, bBlocked=false, bLeft=false;
};
