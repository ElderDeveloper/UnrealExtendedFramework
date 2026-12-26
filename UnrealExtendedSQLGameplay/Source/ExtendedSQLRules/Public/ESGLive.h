// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"

/** Immediate value transfers and zero-loss operations use ESG::Submit directly. */
enum class EESGLivePolicy : uint8 { Frame, Checkpoint, Transient };
enum class EESGBarrier : uint8 { Open, Draining, Blocked, Ready };

struct FESGLiveConfig
{
	FString Scope, Issuer, Family;
	EESGLivePolicy Policy = EESGLivePolicy::Frame;
	/** Required for Checkpoint. Tick in world milliseconds even on frames without changes. */
	int64 MaxDelayMs = 0;
	int32 MaxChanges = 0;
};

/** A handle is valid only in this writer, for this incarnation of the owner. */
struct FESGLiveHandle
{
	FString Owner;
	FGuid Generation;
};

/**
 * Game-thread writer of one family of integer Rules facts. Open once per session, scope and
 * family. Keep the writer alive until BeginBarrier reports Ready. No automatic ticker or
 * implicit save hook. Never settle a permanent reward against an unflushed value.
 */
class EXTENDEDSQLRULES_API FESGLive final : public TSharedFromThis<FESGLive>
{
public:
	static TSharedPtr<FESGLive> Open(TSharedRef<FESQLSession> Session, const FESGLiveConfig& Config);
	bool IsReady() const;
	FESGLiveHandle Attach(const FString& Owner);
	/** Refuses to discard pending work unless all affected frame edits are explicitly independent. */
	bool Detach(const FESGLiveHandle& Handle);
	bool Read(const FESGLiveHandle& Handle, int32& Out, bool bCommitted = false) const;
	bool Set(const FESGLiveHandle& Handle, int32 Value, int64 Now, bool bIndependent = false);

	/** Call after actor updates. Frame writers submit every dirty frame. Checkpoints obey both limits. */
	void Tick(int64 Now);
	bool Flush(int64 Now);
	bool Retry(int64 Now);
	/** Freeze input and drain through the current sequence. Poll Barrier() before transferring ownership. */
	EESGBarrier BeginBarrier(int64 Now);
	EESGBarrier Barrier() const;
	bool Resume();
	bool IsDirty() const { return !Pending.IsEmpty() || !Flight.IsEmpty(); }
	int64 CommittedRevision() const { return Committed; }
	int64 InFlightRevision() const { return bBusy ? FlightRevision : 0; }
	int64 CurrentRevision() const { return Current; }
	int64 DirtyAgeMs(int64 Now) const;
	const FString& LastError() const { return Error; }

	/** Fires once per attempt. A callback may release its own reference or unsubscribe. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnSettled, const FESGResult&);
	FOnSettled OnSettled;

private:
	FESGLive() = default;
	FESGLive(const FESGLive&) = delete;
	FESGLive& operator=(const FESGLive&) = delete;
	struct FEdit
	{
		FString Owner;
		int32 Value;
		int64 Time;
		bool bIndependent;
	};
	void Loaded(FESQLResult Result);
	bool Bound(const FESGLiveHandle& Handle) const;
	void Prepare();
	void Dispatch();
	void Finish(uint64 Attempt, FESGResult Result);
	bool Due() const;

	TWeakPtr<FESQLSession> Database;
	FESGLiveConfig Options;
	TMap<FString, FGuid> Attached;
	TMap<FString, int32> Saved, Staged;
	TArray<FEdit> Pending, Flight;
	FString Error, RequestId, Plan;
	int64 Committed = 0, Current = 0, FlightRevision = 0, Clock = 0;
	uint64 Serial = 0;
	bool bLoaded = false, bBusy = false, bFrozen = false, bRequested = false, bNotifying = false;
};
