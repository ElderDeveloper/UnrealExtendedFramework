// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLPolicy.h"

class AESQLChannel;
class FESQLReplica;
struct FESQLGuest;

/** Retain one sender per authenticated viewer across map changes. Ordered, reliable transport. */
class EXTENDEDSQLNET_API FESQLStreamServer
{
public:
	/** Replace the actor channel. World includes the negotiated visibility and catalog identity. */
	bool Begin(const FString& World, const FESQLProjection& Current, int64 PriorStream = 0,
		int64 PriorBatch = 0, double AwaySeconds = 0);
	bool Begin(const FString& World, FESQLProjection&& Current, int64 PriorStream = 0,
		int64 PriorBatch = 0, double AwaySeconds = 0);
	/** Supply the complete authorized projection at a committed cut, even when access alone changed. */
	bool Publish(const FESQLProjection& Current);
	bool Publish(FESQLProjection&& Current);
	bool Pop(TArray<uint8>& Packet);
	bool Acknowledge(const TArray<uint8>& Ack);
	static bool IsFragmentReceipt(const TArray<uint8>& Ack);

	int64 Stream() const { return Serial; }
	int64 Confirmed() const { return LastConfirmed; }
	bool IsBaseline() const { return bBaseline && !Wire.IsEmpty(); }
	bool Idle() const { return !Scope.IsEmpty() && Wire.IsEmpty(); }
	int32 UnansweredBytes() const { return OutstandingBytes; }
	int32 UnansweredCount() const { return Window.Num(); }

private:
	struct FTicket
	{
		int64 StreamId;
		int64 BatchId;
		int32 End;
		int32 Bytes;
	};

	friend class FESQLHostStream;
	// One cut, as a list of blocks for each table. The cuts of a pinned store share every table and block that did
	// not change. Rows from a direct caller are one block, only lent until the stream keeps the cut.
	using FBlocks = FESQLPolicy::FBlocks;
	using FCut = TArray<TSharedPtr<const FBlocks>>;
	static FCut Lend(const FESQLProjection& Rows);
	static FCut Take(FESQLProjection&& Rows);
	void Keep(FCut& Cut);
	bool BeginPinned(const FString& World, const FESQLPolicy& Policy, const FESQLResidentCut& Cut,
		const FESQLViewer& Viewer, int64 PriorStream);
	bool ExpandPinned();
	/** Bring View up to a newer cut and check the budget of the whole projection. */
	bool Project(const FESQLPolicy& Policy, const FESQLResidentCut& Cut, const FESQLViewer& Viewer);
	bool BeginProjected(const FString& World, int64 PriorStream, int64 PriorBatch, double AwaySeconds);
	bool BeginImpl(const FString& World, FCut Current, int64 PriorStream, int64 PriorBatch, double AwaySeconds,
		bool bUnique = false);
	/** Whether the newest cut withholds what a row of the unfinished batch shows. After is null if it left the view. */
	using FWithheld = TFunctionRef<bool(const FESQLProjectedRow& Before, const FESQLProjectedRow* After)>;
	bool PublishProjected(FWithheld Withheld);
	bool PublishImpl(FCut Current, FWithheld Withheld, bool bUnique = false);
	bool Start(FCut Current, bool bFull, bool bResume, bool bUnique = false, bool bRestart = false);
	bool Reject();
	bool HoldsRows() const { return !View.Rows.IsEmpty() || !Wire.IsEmpty() || !ConfirmedBody.IsEmpty(); }
	FESQLPolicy::FView View;
	FString Scope;
	int64 Serial = 0;
	int64 LastConfirmed = 0;
	FCut ConfirmedRows;
	FCut Sending;
	TOptional<FCut> Waiting;
	TArray<uint8> Wire;
	// Before the first diff, the full wire body owns all authorized cells.
	// Only one of Wire and ConfirmedBody holds the compact snapshot.
	TArray<uint8> ConfirmedBody;
	bool bCompact = false;
	// The first batch of a resumed stream travels even if nothing changed.
	bool bCatchUp = false;
	TArray<FTicket> Window;
	int32 OutstandingBytes = 0;
	int32 Offset = 0;
	uint32 Checksum = 0;
	bool bBaseline = false;
	double LastRecovery = -1.0;
	// Numbers from the host stream. Waiting always holds the newest cut, so without it the sent one is as new.
	int64 LatestCut = 0, SendingCut = 0, AppliedCut = 0;
	void Mark(int64 Cut)
	{
		LatestCut = Cut;
		if (!Waiting) SendingCut = Cut;
		if (Idle()) AppliedCut = Cut;
	}
};

/** Keep the last complete replica until Apply accepts its entire successor. */
class EXTENDEDSQLNET_API FESQLStreamClient
{
public:
	/** Forward both nonempty replies in order, even on an error requesting a new baseline. */
	bool Receive(const TArray<uint8>& Packet, TFunctionRef<bool(const FESQLProjection&)> Apply,
		TArray<uint8>& Receipt, TArray<uint8>& Confirmation);
	/** Baselines and deltas return a receipt before publication. While PendingReplica(),
	 * hold further packets and call PumpReplica on the game thread with the same target.
	 * Reads already queued on the target finish first. Keep updating its session. */
	bool ReceiveReplica(const TArray<uint8>& Packet, FESQLReplica& Target,
		TArray<uint8>& Receipt, TArray<uint8>& Confirmation);
	/** A failed load may return a recovery reply. Forward it just like a confirmation. */
	bool PumpReplica(FESQLReplica& Target, TArray<uint8>& Confirmation);
	bool PendingReplica() const { return PendingBatch != 0; }
	/** Forget rows at a player or world switch. Preserve completed rows across travel.
	 * When abandoning a pending apply, forget the rows and reset the associated target. */
	void Disconnect(bool bForget = false);
	int64 Stream() const { return Serial; }
	int64 Applied() const { return LastApplied; }
	bool Stale() const { return bStale; }
	/** Valid until the next publication or forget. Pending work never mutates this view. */
	const FESQLProjection& Rows() const { return *Replica; }

private:
	friend class AESQLChannel;
	friend struct FESQLGuest;
	bool ReceiveImpl(const TArray<uint8>& Packet, TFunctionRef<bool(const FESQLProjection&)>* Apply,
		FESQLReplica* Target, TArray<uint8>& Receipt, TArray<uint8>& Confirmation);
	bool StartReplica(FESQLReplica& Target);
	bool Recover(int64 Batch, TArray<uint8>& Confirmation);
	bool Publish(int64 Batch, TArray<uint8>& Confirmation);

	int64 Serial = 0;
	int64 LastApplied = 0;
	int64 PendingBatch = 0;
	TWeakPtr<FESQLSession> PendingSession;
	// Until the worker has a complete body, queued reads may still own the connection.
	bool bApplying = false;
	TSharedPtr<uint8> ReadHold;
	// A prior wire projection can stand in for the resident rows only
	// while it represents this exact session and committed revision.
	TWeakPtr<FESQLSession> PublishedSession;
	int64 PublishedRevision = -1;
	bool bFinishing = false;
	int32 Expected = 0;
	uint32 Checksum = 0;
	bool bStale = true;
	bool bNeedNewStream = true;
	bool bBaseline = false;
	TArray<uint8> Staging;
	friend class FESQLNetworkAsyncUpdatesTest;
	TOptional<uint64> FirstDeliveryFrame;
	TFunction<FESQLProjection()> TakeSlots;
	TSharedPtr<FESQLProjection> Replica = MakeShared<FESQLProjection>();
};
