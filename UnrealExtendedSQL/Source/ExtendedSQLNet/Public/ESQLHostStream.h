// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLPolicy.h"
#include "ESQLStream.h"

/** One game-thread controller per authenticated viewer. While a worker owns
 * the sender, hold transport feedback and only the newest requested cut. */
class EXTENDEDSQLNET_API FESQLHostStream final
{
public:
	FESQLHostStream() = default;
	~FESQLHostStream();
	FESQLHostStream(const FESQLHostStream&) = delete;
	FESQLHostStream& operator=(const FESQLHostStream&) = delete;
	FESQLHostStream(FESQLHostStream&&) = default;
	FESQLHostStream& operator=(FESQLHostStream&&) = default;

	bool Begin(const FString& Scope, TSharedRef<const FESQLPolicy> Policy,
		TSharedRef<const FESQLResidentCut> Cut, FESQLViewer Viewer,
		int64 PriorStream = 0, int64 PriorBatch = 0, double AwaySeconds = 0);
	bool Publish(TSharedRef<const FESQLPolicy> Policy, TSharedRef<const FESQLResidentCut> Cut, FESQLViewer Viewer);
	/** Poll before sending. False means authorization, serialization or feedback failed. */
	bool Pump();
	bool Pop(TArray<uint8>& Packet);
	bool Acknowledge(const TArray<uint8>& Ack);
	bool Pending() const { return Active.IsValid(); }
#if ESQL_PROBE
	/** Standalone headless measurement only. Never executes the job on the caller. */
	bool WaitForProbe(double Seconds);
#endif
	bool Idle() const { return !Pending() && !bFailed && Sender.Idle(); }
	bool IsBaseline() const { return !Pending() && !bFailed && Sender.IsBaseline(); }
	double LastWorkerUs() const { return WorkerUs; }
	int64 Stream() const { return Sender.Stream(); }
	int64 Confirmed() const { return Sender.Confirmed(); }
	/** Begin and Publish number their cuts. A guest that applied one also has the data of every earlier cut. */
	int64 SubmittedCut() const { return Submitted; }
	int64 AppliedCut() const { return Sender.AppliedCut; }
	/** Changes when the guest is granted a new baseline at its own request. */
	double LastRecovery() const { return Sender.LastRecovery; }
	int32 UnansweredBytes() const { return Sender.UnansweredBytes(); }
	int32 UnansweredCount() const { return Sender.UnansweredCount(); }

private:
	struct FRequest;
	struct FJob;
	void Start();
	bool Fail();

	FESQLStreamServer Sender;
	TSharedPtr<FJob> Active;
	TSharedPtr<FRequest> Next;
	TArray<TArray<uint8>> Feedback;
	int64 Submitted = 0;
	bool bFailed = false;
	double WorkerUs = 0;
};
