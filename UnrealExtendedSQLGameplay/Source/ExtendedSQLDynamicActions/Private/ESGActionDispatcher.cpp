// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionDispatcher.h"
#include "CoreGlobals.h"

FESGActionFrameBudget::FESGActionFrameBudget(int32 VisitLimit, int32 OperationLimit)
	: MaxVisits(FMath::Clamp(VisitLimit,192,192*64)), MaxOperations(FMath::Clamp(OperationLimit,1,128))
{
}

void FESGActionFrameBudget::Sync()
{
	check(IsInGameThread());
	if (Frame==GFrameCounter) return;
	Frame=GFrameCounter;
	Finished=Operations=0;
}

bool FESGActionFrameBudget::Reserve(int32 Visits)
{
	Sync();
	if (Visits<0 || Visits>192 || Operations>=MaxOperations || Held+Finished+Visits>MaxVisits) return false;
	Held+=Visits;
	++Operations;
	return true;
}

void FESGActionFrameBudget::Finish(int32 Visits)
{
	Sync();
	check(Visits>=0 && Visits<=Held);
	// If completion fell in another frame, keep this reservation charged for
	// the entire completion frame too, including any reentrant receipt handler.
	Held-=Visits;
	Finished+=Visits;
}

FESGActionDispatcher::FESGActionDispatcher(TSharedRef<FESQLSession> Session, FString Scope, FString Issuer,
	TSharedRef<FESGActionFrameBudget> FrameBudget)
	: Database(Session), WorldScope(MoveTemp(Scope)), Player(MoveTemp(Issuer)), Budget(MoveTemp(FrameBudget))
{
}

void FESGActionDispatcher::Wake()
{
	check(IsInGameThread());
	bScan=true;
	bBlocked=bLeft=false;
	After=0;
	// Somebody may have settled or dropped it. A request without a known result keeps its head.
	if (!bBusy && RetryRequest.IsEmpty()) Ready.Reset();
}

bool FESGActionDispatcher::Peek(FESGActionHead& Out) const
{
	check(IsInGameThread());
	Out={};
	if (bBusy || !Ready.IsSet()) return false;
	Out=Ready.GetValue();
	return true;
}

bool FESGActionDispatcher::Skip()
{
	check(IsInGameThread());
	if (bBusy || !Ready.IsSet() || !RetryRequest.IsEmpty()) return false;
	After=Ready->Sequence;
	Ready.Reset();
	bScan=bLeft=true;
	return true;
}

EESGActionSlice FESGActionDispatcher::Pump(int64 Now, FString Request, int64 CurrentTargetGeneration,
	TFunction<void(FESGActionDelivery)> Reply)
{
	check(IsInGameThread());
	using EState=EESGActionSlice;
	const auto Session=Database.Pin();
	if (!Session || !Session->IsOpen() || !ESG::Id(WorldScope) || !ESG::Id(Player)) return EState::Closed;
	if (bBusy) return EState::InFlight;
	if (Ready.IsSet())
	{
		const auto Head=Ready.GetValue();
		return Send(Now,MoveTemp(Request),Head.Plan(CurrentTargetGeneration),Head.Remaining,MoveTemp(Reply));
	}
	if (!bScan) return bBlocked ? EState::Blocked : EState::Idle;
	if (!Budget->Reserve(0)) return EState::FrameFull;
	bBusy=true;
	bScan=false;
	// Ask for the earliest head again after each commit. A newly exposed
	// sibling can predate another activation in a previously read page.
	FESGActionHead::Read(Session.ToSharedRef(),WorldScope,Player,After,1,
		[Self=AsShared()](bool Ok,TArray<FESGActionHead> Heads)
		{
			Self->bBusy=false;
			if (Ok && Heads.Num()==1) Self->Ready=MoveTemp(Heads[0]);
			else Self->bBlocked=!Ok || Self->bLeft;
		});
	return EState::Reading;
}

EESGActionSlice FESGActionDispatcher::Discard(int64 Now, FString Request, const FString& Reason, TFunction<void(FESGActionDelivery)> Reply)
{
	check(IsInGameThread());
	const auto Session=Database.Pin();
	if (!Session || !Session->IsOpen()) return EESGActionSlice::Closed;
	if (bBusy) return EESGActionSlice::InFlight;
	if (!Ready.IsSet()) return EESGActionSlice::Idle;
	// A reaction that is dropped visits nothing.
	return Send(Now,MoveTemp(Request),Ready->Discard(Reason),0,MoveTemp(Reply));
}

EESGActionSlice FESGActionDispatcher::Send(int64 Now, FString Request, FString Plan, int32 Visits, TFunction<void(FESGActionDelivery)> Reply)
{
	using EState=EESGActionSlice;
	if (Plan.IsEmpty() || !Reply || Request.IsEmpty() || Request.Len()>128 || Request.Len()!=FCString::Strlen(*Request) ||
		Now<0 || Now>9007199254740991LL || (!RetryRequest.IsEmpty() && !RetryRequest.Equals(Request,ESearchCase::CaseSensitive)))
		return EState::NeedsProof;
	if (!Budget->Reserve(Visits)) return EState::FrameFull;
	FESGRequest R;
	R.Input=MoveTemp(Plan);
	R.Now=Now;
	R.Request=Request;
	R.Scope=WorldScope;
	R.Issuer=Player;
	bBusy=true;
	const uint64 Frame=GFrameCounter;
	ESG::Submit(Database.Pin().ToSharedRef(),MoveTemp(R),
		[Self=AsShared(),Frame,Visits,Head=Ready.GetValue(),Request=MoveTemp(Request),Done=MoveTemp(Reply)](FESGResult Result) mutable
		{
			Self->Budget->Finish(Visits);
			Self->bBusy=false;
			if (Result.bTerminal)
			{
				Self->Ready.Reset();
				Self->RetryRequest.Reset();
				Self->bScan=true;
				if (!Result.bAccepted)
				{
					// It keeps its place in the queue of its action. The others do not wait for it.
					Self->After=Head.Sequence;
					Self->bLeft=true;
				}
			}
			else Self->RetryRequest=Request;
			Done(FESGActionDelivery{Head,MoveTemp(Request),Frame,uint64(GFrameCounter),MoveTemp(Result)});
		});
	return EState::Submitted;
}
