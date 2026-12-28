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
	/** Values that another feature keeps, for example a pool of attributes. Leave both empty for facts named like
	 * the family. Read builds the question for the saved value of an owner, Write the step that stores a new
	 * one. Nothing else may write these values while the writer is open. */
	TFunction<FString(const FString& Owner)> Read;
	TFunction<FString(const FString& Owner, int32 Before, int32 After)> Write;
};

/** A handle is valid only in this writer, for this incarnation of the owner. */
struct FESGLiveHandle
{
	FString Owner;
	FGuid Generation;
};

/**
 * Game-thread writer of one family of integer values that change many times a second. Open once per
 * session, scope and family. Keep the writer alive until BeginBarrier reports Ready, or let it Leave. A save or
 * a close takes the staged values of every open writer along. Never settle a permanent reward against an
 * unflushed value.
 */
class EXTENDEDSQLRULES_API FESGLive final : public TSharedFromThis<FESGLive>
{
public:
	/** The owner of the facts in which every family counts its changes. */
	static constexpr const TCHAR* Counters = TEXT("rule_live_revision");

	static TSharedPtr<FESGLive> Open(TSharedRef<FESQLSession> Session, const FESGLiveConfig& Config);
	/** Give a writer up without a barrier. What is staged still goes out, and nobody else can open the family before
	 * that. A change that is refused now is lost, and the log says so. */
	static void Leave(TSharedPtr<FESGLive>& Writer, int64 Now);
	~FESGLive();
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
	/** After a refusal that Retry repeats, or while the values could not be read: read the saved values again and put the
	 * staged ones on top. For an owner with staged changes they replace what somebody else has written meanwhile. */
	bool Reload();
	/** Give up the changes of one owner that are not saved, for example when it was removed while they were on their way.
	 * It goes on with its saved value. */
	bool Discard(const FESGLiveHandle& Handle);
	/** Freeze input and drain through the current sequence. Poll Barrier() before transferring ownership. */
	EESGBarrier BeginBarrier(int64 Now);
	EESGBarrier Barrier() const;
	bool Resume();
	bool IsDirty() const { return !Pending.IsEmpty() || !Flight.IsEmpty(); }
	int64 CommittedRevision() const { return Committed; }
	int64 InFlightRevision() const { return bBusy ? FlightRevision : 0; }
	int64 CurrentRevision() const { return Current; }
	int64 DirtyAgeMs(int64 Now) const;
	/** load_failed is tried again by itself. Every other reason waits for Retry, Reload or Discard. */
	const FString& LastError() const { return Error; }

	/** Fires once per attempt. A save has two more reasons. live_refused: no plan accepts the change of the owner in Where, so it
	 * was given up. live_left_behind: the save went without the changes of this writer, for the reason in Where. They
	 * are still staged. A callback may release its own reference or unsubscribe. */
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
	/** What a save has taken along from the writers of one scope, until the file has answered. */
	struct FSave;
	struct FPart;
	struct FSession;
	static TMap<FESQLSession*, FSession>& Sessions();
	static void Collect(FESQLSession* Session, FESQLCommand& Command);
	static FString Gather(FESQLSession& Session, TConstArrayView<TSharedPtr<FESGLive>> Together, FESQLCommand& Command, int64& Steps, FSave& Save);
	static void Confirm(FESQLSession* Session);
	static void Ask(FESQLSession* Session, const TSharedRef<FSave>& Save);
	static void Answered(FESQLSession* Session, const TSharedRef<FSave>& Save, const FESQLResult& Result);
	void Load();
	void Loaded(bool bRead);
	void Fail(const TCHAR* Reason);
	bool SavedValue(const FString& Owner, int32& Out) const;
	bool Take(const FJsonObject& Root, TArray<TPair<FString, TSharedPtr<FJsonValue>>>& Values) const;
	void Settle(const FPart& Part, bool bSaved);
	void Tell(const TCHAR* Reason, const FString& Where);
	TSharedPtr<FJsonValue> WriteStep(const FString& Owner, int32 Before, int32 After) const;
	bool Bound(const FESGLiveHandle& Handle) const;
	void Requeue();
	void Prepare();
	void Dispatch();
	void Finish(uint64 Attempt, FESGResult Result);
	void GoOn();
	bool Due() const;

	TWeakPtr<FESQLSession> Database;
	TSharedPtr<void> Rows;
	FESGLiveConfig Options;
	TMap<FString, FGuid> Attached;
	/** The values of the attached owners. */
	TMap<FString, int32> Saved, Staged;
	TArray<FEdit> Pending, Flight;
	/** Changes up to this number that a save had to leave out, by owner. They are given up when it is confirmed. */
	TMap<FString, int64> Refused;
	FString Error, RequestId, Plan;
	/** Why the last save went without this writer. */
	FString LeftBehind;
	int64 Committed = 0, Current = 0, FlightRevision = 0, Clock = 0;
	/** Everything up to here went into a save or a close. The file has not confirmed it yet. Zero when nothing is open. */
	int64 Taken = 0;
	double LoadAt = 0;
	uint64 Serial = 0;
	/** How many changes the next write takes. Less after one that had too many steps for a plan. */
	int32 Portion = 0;
	bool bLoaded = false, bLoading = false, bBusy = false, bFrozen = false, bRequested = false, bNotifying = false, bAsking = false;
};
