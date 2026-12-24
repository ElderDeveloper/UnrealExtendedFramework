// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLPolicy.h"

/** Read-only SQL view. A complete projection is published in one bounded local transaction. */
class EXTENDEDSQLNET_API FESQLReplica
{
public:
	FESQLResult Open(TSharedRef<const FESQLPolicy> Policy, const FString& CatalogPath = {});
	bool Apply(const FESQLProjection& Rows);
	bool CanApply() const { return Local && Local->CanApplyReplica(); }
	/** Submit any complete cut. Decode must own its inputs and use worker-safe native data. */
	bool BeginApply(TFunction<bool(FESQLProjection&)> Decode);
	/** Poll on the game thread. False while pending. Only successful publication replaces Out. */
	bool FinishApply(TSharedPtr<FESQLProjection>& Out, bool& bSuccess);
	double LastApplyWorkerUs() const { return WorkerUs; }
	bool CanLoadInitial() const;
	/** Transfer a complete wire body to the worker. Decode must own its inputs
	 * and may only access worker-safe native data. Poll FinishInitial on the game thread. */
	bool BeginInitial(TFunction<bool(FESQLProjection&)> Decode);
	/** False while pending. A terminal success transfers the decoded projection to Out. */
	bool FinishInitial(FESQLProjection& Out, bool& bSuccess);
	double LastInitialWorkerUs() const { return WorkerUs; }
	void Reset();
	TSharedPtr<FESQLSession> Session() const { return Local; }

private:
	friend class FESQLStreamClient;
	// The ordered proof applies to serial and parallel resident builds alike.
	// Keep the helper's independent admission threshold in the SQL worker.
	static constexpr int32 MinMatchedRows = 256;
	static TFunction<FESQLProjection()> PrepareSlots(TSharedPtr<const FESQLProjection> Prior);
	using FDecode = TFunction<bool(FESQLProjection&, bool* OutOrderedRewrite)>;
	bool BeginStreamApply(FDecode Decode);
	TSharedPtr<uint8> HoldReads() const { return Local ? Local->HoldReplicaReads() : nullptr; }
	bool Submit(FDecode Decode, bool bCheckedIdentities);
	static bool Build(const FESQLPolicy& Policy, const ESQL::FReplicaView& PriorView,
		const FESQLProjection& Rows, FESQLCommand& Command, TArray<ESQL::FReplicaBatch>& Batches,
		bool bCheckedIdentities = false, bool bOrderedRewrite = false);
	TSharedPtr<FESQLSession> Local;
	TSharedPtr<const FESQLPolicy> Layout;
	TWeakPtr<FESQLProjection> Incoming;
	double WorkerUs = 0;
};
