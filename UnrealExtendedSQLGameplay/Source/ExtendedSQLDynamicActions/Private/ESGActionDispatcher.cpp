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
	check(Visits>0 && Visits<=Held);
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
	bBlocked=false;
}

bool FESGActionDispatcher::Peek(FESGActionHead& Out) const
{
	check(IsInGameThread());
	Out={};
	if (bBusy || !Ready.IsSet()) return false;
	Out=Ready.GetValue();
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
	if (bBlocked) return EState::Blocked;
	if (!Ready.IsSet())
	{
		if (!bScan) return EState::Idle;
		if (!Budget->Reserve(0)) return EState::FrameFull;
		bBusy=true;
		bScan=false;
		// Ask for the earliest head again after each commit. A newly exposed
		// sibling can predate another activation in a previously read page.
		FESGActionHead::Read(Session.ToSharedRef(),WorldScope,Player,0,1,
			[Self=AsShared()](bool Ok,TArray<FESGActionHead> Heads)
			{
				Self->bBusy=false;
				Self->bBlocked=!Ok;
				if (Ok && Heads.Num()==1) Self->Ready=MoveTemp(Heads[0]);
			});
		return EState::Reading;
	}

	const auto Head=Ready.GetValue();
	FESGRequest R;
	R.Input=Head.Plan(CurrentTargetGeneration);
	if (R.Input.IsEmpty() || !Reply || Request.IsEmpty() || Request.Len()>128 || Request.Len()!=FCString::Strlen(*Request) ||
		Now<0 || Now>9007199254740991LL || (!RetryRequest.IsEmpty() && !RetryRequest.Equals(Request,ESearchCase::CaseSensitive)))
		return EState::NeedsProof;
	if (!Budget->Reserve(Head.Remaining)) return EState::FrameFull;
	R.Now=Now;
	R.Request=Request;
	R.Scope=WorldScope;
	R.Issuer=Player;
	bBusy=true;
	const uint64 Frame=GFrameCounter;
	ESG::Submit(Session.ToSharedRef(),MoveTemp(R),
		[Self=AsShared(),Frame,Head,Request=MoveTemp(Request),Done=MoveTemp(Reply)](FESGResult Result) mutable
		{
			Self->Budget->Finish(Head.Remaining);
			Self->bBusy=false;
			Self->bBlocked=Result.bTerminal && !Result.bAccepted;
			if (Result.bTerminal)
			{
				Self->Ready.Reset();
				Self->RetryRequest.Reset();
				Self->bScan=true;
			}
			else Self->RetryRequest=Request;
			Done(FESGActionDelivery{Head,MoveTemp(Request),Frame,uint64(GFrameCounter),MoveTemp(Result)});
		});
	return EState::Submitted;
}
