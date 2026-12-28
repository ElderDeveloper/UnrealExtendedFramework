// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDynamicCheckpoint.h"
#include "ESGValidation.h"

namespace ESG::Dynamic
{
	static bool Checkpoint(FESGContext& C,const FJsonObject& A)
	{
		// Never expose a live ammunition balance as a gameplay payment guard.
		if (C.bResolvedIntent || C.VisibleQuestions || C.Caller!=TEXT("rules") || C.CallingFeature!=TEXT("rules") || C.IsProviderReentry())
			return C.Fail(TEXT("access_denied"));
		const FString Resource=Str(A,TEXT("resource")), Source=Str(A,TEXT("source"));
		const auto Key=C.Issuer+TEXT("|")+Resource;
		if (!Id(Resource)) return C.Fail(TEXT("invalid_resource"));
		const auto* Module=Obj(*C.Root,TEXT("dynamic_actions"));
		const auto* Rows=Module ? Obj(*Module,TEXT("checkpoints")) : nullptr;
		const auto* Current=Rows ? Obj(*Rows,Key) : nullptr;
		const bool bClosed=Current && Current->HasField(TEXT("closed_at"));
		if (C.Operation==TEXT("dynamic_checkpoint_read"))
		{
			if (!Current || bClosed) return C.Fail(TEXT("missing_resource"));
			C.Output=Clone(*Current);
			return true;
		}
		if (C.Operation==TEXT("dynamic_checkpoint_close"))
		{
			// The generation stays for a while, so a late write of the old source cannot reach the next one.
			if (!Current || bClosed || Str(*Current,TEXT("source"))!=Source || Int(*Current,TEXT("generation"))!=Int(A,TEXT("generation")) ||
				Int(*Current,TEXT("revision"))!=Int(A,TEXT("revision"),-1)) return C.Fail(TEXT("stale_source"));
			auto& Last=Ensure(Ensure(C.State(TEXT("dynamic_actions")),TEXT("checkpoints")),Key);
			Last.SetNumberField(TEXT("closed_at"),C.Now);
			C.Output=Clone(Last);
			return true;
		}
		if (!Id(Source) || Int(A,TEXT("units"),-1)<0 || Int(A,TEXT("revision"),-1)<0 ||
			!OptionalIds(A,{TEXT("handoff")}) || Str(A,TEXT("handoff"))==Source) return C.Fail(TEXT("invalid_resource"));
		if (C.Operation==TEXT("dynamic_checkpoint_bind"))
		{
			if ((Current && !bClosed) || Int(A,TEXT("window_ms"))<1 || Int(A,TEXT("window_ms"))>60000 || A.HasField(TEXT("handoff")))
				return C.Fail(TEXT("invalid_binding"));
			const int64 Before=Current ? Int(*Current,TEXT("generation")) : 0;
			auto& Initial=Ensure(Ensure(C.State(TEXT("dynamic_actions")),TEXT("checkpoints")),Key);
			Initial.Values.Reset();
			Initial.SetStringField(TEXT("resource"),Resource);
			Initial.SetStringField(TEXT("scope"),C.Scope);
			Initial.SetStringField(TEXT("issuer"),C.Issuer);
			Initial.SetNumberField(TEXT("window_ms"),Int(A,TEXT("window_ms")));
			Initial.SetNumberField(TEXT("generation"),Before+1);
		}
		else
		{
			if (!Current || bClosed || Str(*Current,TEXT("source"))!=Source || Int(*Current,TEXT("generation"))!=Int(A,TEXT("generation")))
				return C.Fail(TEXT("stale_source"));
			if (Int(A,TEXT("base"),-1)!=Int(*Current,TEXT("revision")) || Int(A,TEXT("revision"))<Int(*Current,TEXT("revision")) ||
				(Int(A,TEXT("revision"))==Int(*Current,TEXT("revision")) && (!A.HasField(TEXT("handoff")) || Int(A,TEXT("units"))!=Int(*Current,TEXT("units")))))
				return C.Fail(TEXT("stale_checkpoint"));
		}
		auto& Next=Ensure(Ensure(C.State(TEXT("dynamic_actions")),TEXT("checkpoints")),Key);
		if (A.HasField(TEXT("handoff"))) Next.SetNumberField(TEXT("generation"),Int(Next,TEXT("generation"))+1);
		Next.SetStringField(TEXT("source"),Str(A,TEXT("handoff"),Source));
		Next.SetNumberField(TEXT("units"),Int(A,TEXT("units")));
		Next.SetNumberField(TEXT("revision"),Int(A,TEXT("revision")));
		Next.SetNumberField(TEXT("saved_at"),C.Now);
		C.Output=Clone(Next);
		return true;
	}
}

void RegisterESGDynamicCheckpoint()
{
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_checkpoint_bind"), &ESG::Dynamic::Checkpoint, TEXT("host resource:id source:id units:int revision:int window_ms:count handoff:any? > resource:id source:id units:int revision:int generation:int window_ms:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_checkpoint_write"), &ESG::Dynamic::Checkpoint, TEXT("host resource:id source:id units:int generation:int base:int revision:int handoff:id? > resource:id source:id units:int revision:int generation:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_checkpoint_read"), &ESG::Dynamic::Checkpoint, TEXT("host resource:id > resource:id source:id units:int revision:int generation:int window_ms:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_checkpoint_close"), &ESG::Dynamic::Checkpoint, TEXT("host resource:id source:id generation:int revision:int > resource:id closed_at:int"));
}

TSharedPtr<FESGDynamicCheckpoint> FESGDynamicCheckpoint::Restore(const FESGResult& Result)
{
	using namespace ESG;
	if (!Result.bAccepted || !Result.bTerminal || Result.bReplay) return nullptr;
	const auto Data=Parse(Result.Output);
	auto W=MakeShared<FESGDynamicCheckpoint>();
	W->Source=Str(*Data,TEXT("source"));
	W->Resource=Str(*Data,TEXT("resource"));
	W->Issuer=Str(*Data,TEXT("issuer"));
	W->Scope=Str(*Data,TEXT("scope"));
	W->Units=Int(*Data,TEXT("units"),-1);
	W->Generation=Int(*Data,TEXT("generation"));
	W->Revision=W->Saved=Int(*Data,TEXT("revision"),-1);
	W->Window=Int(*Data,TEXT("window_ms"));
	W->Last=Int(*Data,TEXT("saved_at"));
	if (!Id(W->Source) || !Id(W->Resource) || !Id(W->Issuer) || !Id(W->Scope) ||
		W->Units<0 || W->Revision<0 || W->Window<1 || W->Window>60000 || W->Generation<1) return nullptr;
	return W;
}

bool FESGDynamicCheckpoint::Due(int64 Now) const
{
	return DirtySince>=0 && Now>=DirtySince && Now-DirtySince>=Window;
}

bool FESGDynamicCheckpoint::Stage(int64 NewUnits,int64 Now)
{
	if (NewUnits<0 || NewUnits>9007199254740991LL || Revision>=9007199254740991LL ||
		!To.IsEmpty() || Now<Last || Due(Now) || !Generation) return false;
	if (DirtySince<0) DirtySince=Now;
	if ((bBusy || bRetry) && AfterSend<0) AfterSend=Now;
	Last=Now;
	Units=NewUnits;
	++Revision;
	return true;
}

bool FESGDynamicCheckpoint::Spend(int64 Amount,int64 Now)
{
	return Amount>0 && Amount<=Units && Stage(Units-Amount,Now);
}

bool FESGDynamicCheckpoint::Flush(TSharedRef<FESQLSession> Db,FESGRequest Request,FString Handoff,TFunction<void(FESGResult)> Reply)
{
	if (bBusy || bRetry || !Reply || Request.Request.IsEmpty() || Request.bPreview || Request.Resolve || Request.Disclose ||
		Request.Now<Last || !Generation || (!Handoff.IsEmpty() && (!ESG::Id(Handoff) || Handoff==Source)) ||
		(Handoff.IsEmpty() && !IsDirty())) return false;
	FJsonObject Body;
	Body.SetStringField(TEXT("do"),TEXT("dynamic_checkpoint_write"));
	Body.SetStringField(TEXT("source"),Source);
	Body.SetStringField(TEXT("resource"),Resource);
	Body.SetNumberField(TEXT("units"),Units);
	Body.SetNumberField(TEXT("generation"),Generation);
	Body.SetNumberField(TEXT("base"),Saved);
	Body.SetNumberField(TEXT("revision"),Revision);
	To=MoveTemp(Handoff);
	if (!To.IsEmpty()) Body.SetStringField(TEXT("handoff"),To);
	Request.Scope=Scope;
	Request.Issuer=Issuer;
	Request.Input=ESG::Json(Body);
	Last=Request.Now;
	Sent=Revision;
	AfterSend=-1;
	Pending=MoveTemp(Request);
	Send(Db,MoveTemp(Reply));
	return true;
}

bool FESGDynamicCheckpoint::Retry(TSharedRef<FESQLSession> Db,TFunction<void(FESGResult)> Reply)
{
	if (bBusy || !bRetry || !Reply) return false;
	Send(Db,MoveTemp(Reply));
	return true;
}

void FESGDynamicCheckpoint::Send(TSharedRef<FESQLSession> Db,TFunction<void(FESGResult)> Reply)
{
	bBusy=true;
	ESG::Submit(Db,Pending,[Self=AsShared(),Done=MoveTemp(Reply)](FESGResult R) mutable
	{
		Self->bBusy=false;
		Self->bRetry=!R.bTerminal;
		if (R.bTerminal)
		{
			if (R.bAccepted)
			{
				Self->Saved=Self->Sent;
				Self->DirtySince=Self->AfterSend;
				if (!Self->To.IsEmpty())
				{
					Self->Source=Self->To;
					++Self->Generation;
				}
			}
			Self->To.Reset();
			Self->Pending=FESGRequest();
		}
		Done(MoveTemp(R));
	});
}
