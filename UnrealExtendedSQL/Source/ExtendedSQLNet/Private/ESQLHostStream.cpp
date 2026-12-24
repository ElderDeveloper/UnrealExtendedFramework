// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLHostStream.h"

#include "Async/ManualResetEvent.h"

struct FESQLHostStream::FRequest
{
	TSharedPtr<const FESQLPolicy> Policy;
	TSharedPtr<const FESQLResidentCut> Cut;
	FESQLViewer Viewer;
	FString Scope;
	int64 PriorStream = 0, PriorBatch = 0;
	double AwaySeconds = 0;
	int64 Number = 0;
};

struct FESQLHostStream::FJob
{
	FESQLStreamServer Stream;
	UE::FManualResetEvent Ready;
	bool bSuccess = false;
	double WorkerUs = 0;

	bool Run(const TArray<TArray<uint8>>& Replies, const TSharedPtr<FRequest>& Request)
	{
		// Applying a terminal acknowledgment can encode the merged successor
		// or a recovery baseline and retire thousands of previously sent rows.
		for (const auto& Reply : Replies)
			if (!Stream.Acknowledge(Reply)) return false;
		if (!Request) return true;
		if (!Stream.Stream() && !Request->Scope.IsEmpty())
			return Stream.BeginPinned(Request->Scope, *Request->Policy, *Request->Cut, Request->Viewer, Request->PriorStream);
		if (Request->Scope.IsEmpty() && Request->Policy->IsCurrent(*Request->Cut, Request->Viewer, Stream.View)) return true;
		if (!Stream.ExpandPinned() || !Stream.Project(*Request->Policy, *Request->Cut, Request->Viewer)) return false;
		if (Request->Scope.IsEmpty()) return Stream.PublishProjected(
			[&Request](const FESQLProjectedRow& Before, const FESQLProjectedRow* After)
			{
				return Request->Policy->Withholds(*Request->Cut, Request->Viewer, Before, After);
			});
		return Stream.BeginProjected(Request->Scope, Request->PriorStream, Request->PriorBatch, Request->AwaySeconds);
	}
};

FESQLHostStream::~FESQLHostStream()
{
	// A player who leaves can release thousands of rows, and the end of a match releases those of every player at
	// once. Let a worker do it. At exit no frame is waiting.
	if (IsInGameThread() && !IsEngineExitRequested() && (Active || Sender.HoldsRows())) Fail();
}

bool FESQLHostStream::Begin(const FString& Scope, TSharedRef<const FESQLPolicy> Policy,
	TSharedRef<const FESQLResidentCut> Cut, FESQLViewer Viewer, int64 PriorStream, int64 PriorBatch, double AwaySeconds)
{
	check(IsInGameThread());
	if (Scope.IsEmpty() || PriorStream < 0 || PriorBatch < 0 || !FMath::IsFinite(AwaySeconds) || AwaySeconds < 0)
		return Fail();
	// A replacement actor must not inherit unconfirmed state from an old
	// worker. A fresh sender will use the guest's serial to start a new baseline.
	if (Active || bFailed)
	{
		FESQLSession::LaunchStreamTask([Old = MoveTemp(Active), Waiting = MoveTemp(Next),
			Retired = MoveTemp(Sender)]() {});
		Sender = FESQLStreamServer();
	}
	bFailed = false;
	Feedback.Reset();
	Next = MakeShared<FRequest>();
	Next->Policy = Policy;
	Next->Cut = Cut;
	Next->Viewer = MoveTemp(Viewer);
	Next->Scope = Scope;
	Next->PriorStream = PriorStream;
	Next->PriorBatch = PriorBatch;
	Next->AwaySeconds = AwaySeconds;
	Next->Number = ++Submitted;
	Start();
	return true;
}

bool FESQLHostStream::Publish(TSharedRef<const FESQLPolicy> Policy,
	TSharedRef<const FESQLResidentCut> Cut, FESQLViewer Viewer)
{
	check(IsInGameThread());
	if (bFailed || (!Active && !Sender.Stream())) return false;
	// A commit that touched none of this policy's tables needs no worker.
	if (!Active && Policy->IsCurrent(*Cut, Viewer, Sender.View)) return true;
	// One latest cut, including its matching membership data. Block Pop until
	// the worker has accounted for any permissions revoked by this update.
	if (Next) FESQLSession::LaunchStreamTask([Old = MoveTemp(Next)]() {});
	Next = MakeShared<FRequest>();
	Next->Policy = Policy;
	Next->Cut = Cut;
	Next->Viewer = MoveTemp(Viewer);
	Next->Number = ++Submitted;
	if (!Active) Start();
	return true;
}

void FESQLHostStream::Start()
{
	check(!Active);
	if (Next) WorkerUs = 0;
	Active = MakeShared<FJob>();
	Active->Stream = MoveTemp(Sender);
	FESQLSession::LaunchStreamTask([Job = Active, Request = MoveTemp(Next), Replies = MoveTemp(Feedback)]() mutable
	{
		const double Before = FPlatformTime::Seconds();
		// UE can retract queued tasks onto the caller during module shutdown.
		// Fail closed and signal completion without running a policy there.
		Job->bSuccess = !IsInGameThread() && Job->Run(Replies, Request);
		if (Request && Job->bSuccess)
		{
			Job->WorkerUs = (FPlatformTime::Seconds() - Before) * 1e6;
			Job->Stream.Mark(Request->Number);
		}
		// Run owns the encoded stream now. Wake the consumer before dropping
		// the worker's pin, which may own the last references to old buckets.
		Job->Ready.Notify();
		Request.Reset();
	}, true);
}

#if ESQL_PROBE
bool FESQLHostStream::WaitForProbe(double Seconds)
{
	check(IsInGameThread());
	return Active && Seconds > 0 && Active->Ready.WaitFor(UE::FMonotonicTimeSpan::FromSeconds(Seconds));
}
#endif

bool FESQLHostStream::Pump()
{
	check(IsInGameThread());
	if (bFailed) return false;
	if (!Active || !Active->Ready.IsNotified()) return true;
	if (!Active->bSuccess) return Fail();
	Sender = MoveTemp(Active->Stream);
	if (Active->WorkerUs > 0) WorkerUs = Active->WorkerUs;
	Active.Reset();
	if (Next || !Feedback.IsEmpty()) Start();
	return true;
}

bool FESQLHostStream::Fail()
{
	bFailed = true;
	Feedback.Reset();
	FESQLSession::LaunchStreamTask([Old = MoveTemp(Active), Waiting = MoveTemp(Next),
		Retired = MoveTemp(Sender)]() {});
	return false;
}

bool FESQLHostStream::Pop(TArray<uint8>& Packet)
{
	check(IsInGameThread());
	Packet.Reset();
	return !bFailed && !Pending() && Sender.Pop(Packet);
}

bool FESQLHostStream::Acknowledge(const TArray<uint8>& Ack)
{
	check(IsInGameThread());
	if (bFailed) return false;
	// At most one window of outstanding fragments plus its terminal reply.
	if (Ack.Num() != 21 || Feedback.Num() >= 33) return Fail();
	if (!Pending() && FESQLStreamServer::IsFragmentReceipt(Ack))
		return Sender.Acknowledge(Ack) || Fail();
	Feedback.Add(Ack);
	if (!Pending()) Start();
	return true;
}
