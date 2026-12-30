// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDirectorState.h"

namespace ESG::Director
{
static const TCHAR* BankName(const FRow& A) { return Bool(A,TEXT("permit")) ? TEXT("permits") : TEXT("population"); }

static bool Capacity(FContext& C, const FRow& A)
{
	const FString Bucket = Str(A,TEXT("bucket"));
	const int64 Limit = Int(A,TEXT("capacity"),-1);
	if (!HostOnly(C)) return false;
	int64 Bonus = 0;
	if (const auto* Bonuses = Obj(A,TEXT("bonuses")))
		for (const auto& Pair : Bonuses->Values)
		{
			if (Int(*Bonuses,FString(*Pair.Key),-1) < 0 || Int(*Bonuses,FString(*Pair.Key)) > MAX_int32) return C.Fail(TEXT("invalid_capacity"));
			Bonus = FMath::Max(Bonus,Int(*Bonuses,FString(*Pair.Key)));
		}
	if (Limit < 0 || Limit > MAX_int32 || !OptionalIntegers(A,{TEXT("generation")},1,MAX_int32) || !OptionalFields(A,EJson::Boolean,{TEXT("permit")}) ||
		(A.HasField(TEXT("bonuses")) && !Obj(A,TEXT("bonuses"))) || (A.HasField(TEXT("lifetime")) && !Bool(A,TEXT("permit"))) ||
		!Allocation::Configure(Edit(C,BankName(A)),Bucket,Int(A,TEXT("generation"),1),Limit+Bonus)) return C.Fail(TEXT("invalid_capacity"));
	auto& B = Ensure(Ensure(Edit(C,BankName(A)),TEXT("buckets")),Bucket);
	for (const TCHAR* Field : {TEXT("visible"),TEXT("lifetime")}) if (A.HasField(Field)) B.SetStringField(Field,Str(A,Field));
	C.Output->SetNumberField(TEXT("used"),Int(B,TEXT("used")));
	C.Output->SetNumberField(TEXT("capacity"),Limit+Bonus);
	return true;
}

// With a limit for every player the list would grow with everybody who has ever played.
static bool RemoveCapacity(FContext& C, const FRow& A)
{
	const FString Bucket = Str(A,TEXT("bucket"));
	const auto* Known = Allocation::BucketOf(Bank(*C.Root,BankName(A)),Bucket);
	if (!HostOnly(C)) return false;
	if (!Known) return C.Fail(TEXT("unknown_bucket"));
	if (Int(*Known,TEXT("used"))) return Refuse(C,TEXT("limit_in_use"),Bucket);
	auto& All = Edit(C,BankName(A));
	Ensure(All,TEXT("buckets")).RemoveField(Bucket);
	if (Obj(All,TEXT("rotation"))) Ensure(All,TEXT("rotation")).RemoveField(Bucket);
	C.Output->SetStringField(TEXT("bucket"),Bucket);
	return true;
}

static bool Inspect(FContext& C, const FRow& A)
{
	const auto* B = Allocation::BucketOf(Bank(*C.Root,BankName(A)),Str(A,TEXT("bucket")));
	if (!B) return C.Fail(TEXT("unknown_bucket"));
	if (IsGuest(C) && Str(*B,TEXT("visible")) == TEXT("host")) return C.Fail(TEXT("private"));
	for (const TCHAR* K : {TEXT("capacity"),TEXT("used")}) C.Output->SetNumberField(K,Int(*B,K));
	C.Output->SetNumberField(TEXT("generation"),Int(*B,TEXT("generation"),1));
	C.Output->SetNumberField(TEXT("value"),Int(*B,C.Operation == TEXT("director_capacity") ? TEXT("capacity") : TEXT("used")));
	return true;
}

FString TightLimit(const FRow& Limits, const FRow& Costs)
{
	for (const FString& Name : SortedKeys(Costs))
	{
		const auto* B = Allocation::BucketOf(Limits,Name);
		if (!B || Positive(Costs,Name) > Int(*B,TEXT("capacity"))-Int(*B,TEXT("used"))) return Name;
	}
	return {};
}

// Whether a price fits now, and which limit stands in the way first.
static bool Fits(FContext& C, const FRow& A)
{
	const auto* Costs = Obj(A,TEXT("costs"));
	const auto& All = Bank(*C.Root,BankName(A));
	if (!Costs || Costs->Values.Num() > 64) return C.Fail(TEXT("bad_plan"));
	for (const auto& Pair : Costs->Values)
	{
		const auto* B = Allocation::BucketOf(All,FString(*Pair.Key));
		if (!Positive(*Costs,FString(*Pair.Key))) return C.Fail(TEXT("bad_plan"));
		if (IsGuest(C) && B && Str(*B,TEXT("visible")) == TEXT("host")) return C.Fail(TEXT("private"));
	}
	const FString Tight = TightLimit(All,*Costs);
	C.Output->SetBoolField(TEXT("value"),Tight.IsEmpty());
	if (Tight.IsEmpty()) return true;
	const auto* B = Allocation::BucketOf(All,Tight);
	C.Output->SetStringField(TEXT("limit"),Tight);
	C.Output->SetNumberField(TEXT("used"),B ? Int(*B,TEXT("used")) : 0);
	C.Output->SetNumberField(TEXT("capacity"),B ? Int(*B,TEXT("capacity")) : 0);
	return true;
}

// The holder that had the last turn of a lane in one priority. An earlier release remembered one for the whole lane.
static FString LastTurn(const FRow& All, const FString& Lane, int64 Priority)
{
	const auto* Rotation = Obj(All,TEXT("rotation"));
	const auto* Turns = Rotation ? Obj(*Rotation,Lane) : nullptr;
	return Turns ? Str(*Turns,LexToString(Priority)) : Rotation ? Str(*Rotation,Lane) : FString();
}
static void RememberTurn(FContext& C, const FString& Lane, int64 Priority, const FString& Holder)
{
	auto& Rotation = Ensure(Edit(C,TEXT("permits")),TEXT("rotation"));
	if (!Obj(Rotation,Lane)) Rotation.SetObjectField(Lane,MakeShared<FRow>());
	auto& Turns = Ensure(Rotation,Lane);
	Turns.SetStringField(LexToString(Priority),Holder);
	while (Turns.Values.Num() > 32)
	{
		int64 Lowest = MAX_int64;
		for (const auto& Pair : Turns.Values) Lowest = FMath::Min(Lowest,FCString::Atoi64(*Pair.Key));
		Turns.RemoveField(LexToString(Lowest));
	}
}

static bool AcquirePermit(FContext& C, const FRow& A)
{
	const auto& All = Bank(*C.Root,TEXT("permits"));
	const FString Lane = Str(A,TEXT("lane"));
	const auto* Picked = &A;
	FString Holder = Str(A,TEXT("holder"));
	int64 Best = -1;
	if (A.HasField(TEXT("candidates")))
	{
		// The host supplies the ready contenders. Rotate stable holder IDs in the
		// winning priority class only after every simultaneous cost fits.
		const auto* Candidates = Obj(A,TEXT("candidates"));
		if (!Candidates || !Id(Lane) || Candidates->Values.Num() > 128 || !Allocation::BucketOf(All,Lane)) return C.Fail(TEXT("invalid_lane"));
		bool bWrapped = true;
		for (const FString& Member : SortedKeys(*Candidates))
		{
			const auto* Candidate = Obj(*Candidates,Member);
			const auto* Charges = Candidate ? Obj(*Candidate,TEXT("costs")) : nullptr;
			if (!Id(Member) || !Charges || !Positive(*Charges,Lane) || !Id(Str(*Candidate,TEXT("permit"))) || !Positive(*Candidate,TEXT("ttl")) ||
				!OptionalIntegers(*Candidate,{TEXT("priority")},0,MAX_int32) || !OptionalIntegers(*Candidate,{TEXT("from"),TEXT("until")},0) ||
				!OptionalFields(*Candidate,EJson::Boolean,{TEXT("eligible")})) return C.Fail(TEXT("invalid_permit"));
			const int64 Priority = Int(*Candidate,TEXT("priority"));
			// Every priority has its own rotation, so a busy higher class never costs a lower one its next turn.
			const bool bWrap = Member.Compare(LastTurn(All,Lane,Priority),ESearchCase::CaseSensitive) <= 0;
			if (!Bool(*Candidate,TEXT("eligible"),true) || Int(*Candidate,TEXT("from")) > C.Now || Int(*Candidate,TEXT("until"),MAX_int64) <= C.Now ||
				Priority < Best || (Priority == Best && (!bWrapped || bWrap)) ||
				Allocation::Lease(All,Str(*Candidate,TEXT("permit"))) || !Allocation::Fits(All,*Charges)) continue;
			Picked = Candidate;
			Holder = Member;
			Best = Priority;
			bWrapped = bWrap;
		}
		if (Best < 0) return Refuse(C,TEXT("permit_unavailable"),Lane);
	}
	const FString Key = Str(*Picked,TEXT("permit"));
	const int64 Ttl = Positive(*Picked,TEXT("ttl"));
	const auto* Costs = Obj(*Picked,TEXT("costs"));
	if (!Costs || !Ttl || !Id(Key) || !Id(Holder)) return C.Fail(TEXT("invalid_permit"));
	const int64 Fence = Allocation::Reserve(Edit(C,TEXT("permits")),Key,Holder,C.Now+Ttl,*Costs);
	if (!Fence) return Refuse(C,TEXT("permit_unavailable"),TightLimit(Bank(*C.Root,TEXT("permits")),*Costs));
	if (Best >= 0)
	{
		RememberTurn(C,Lane,Best,Holder);
		C.Output->SetNumberField(TEXT("wait"),C.Now-Int(*Picked,TEXT("from"),C.Now));
	}
	C.Output->SetStringField(TEXT("holder"),Holder);
	C.Output->SetStringField(TEXT("permit"),Key);
	C.Output->SetNumberField(TEXT("fence"),Fence);
	C.Output->SetNumberField(TEXT("until"),C.Now+Ttl);
	return true;
}

static bool ReleasePermit(FContext& C, const FRow& A)
{
	const FString Key = Str(A,TEXT("permit")), Holder = Str(A,TEXT("holder"));
	const int64 Fence = Int(A,TEXT("fence"));
	return (Allocation::Live(Bank(*C.Root,TEXT("permits")),Key,Holder,Fence,C.Now) && Allocation::Release(Edit(C,TEXT("permits")),Key,Holder,Fence)) || C.Fail(TEXT("stale_permit"));
}

static bool TransferPermit(FContext& C, const FRow& A)
{
	const FString Key = Str(A,TEXT("permit")), Receiver = Str(A,TEXT("receiver"));
	if (!Allocation::Live(Bank(*C.Root,TEXT("permits")),Key,Str(A,TEXT("holder")),Int(A,TEXT("fence")),C.Now) || !Id(Receiver)) return C.Fail(TEXT("stale_permit"));
	auto& All = Edit(C,TEXT("permits"));
	const int64 Fence = Int(All,TEXT("sequence"))+1;
	if (Fence > MaxTick) return C.Fail(TEXT("permit_overflow"));
	All.SetNumberField(TEXT("sequence"),Fence);
	auto& L = Ensure(Ensure(All,TEXT("leases")),Key);
	L.SetStringField(TEXT("holder"),Receiver);
	L.SetNumberField(TEXT("fence"),Fence);
	C.Output = Clone(L);
	return true;
}

int32 ExpirePermits(FContext& C, int32 Limit)
{
	TArray<FString> Over;
	if (const auto* Leases = Obj(Bank(*C.Root,TEXT("permits")),TEXT("leases")))
		for (const FString& Key : SortedKeys(*Leases)) if (Over.Num() < Limit && Int(*Obj(*Leases,Key),TEXT("until")) <= C.Now) Over.Add(Key);
	for (const FString& Key : Over)
	{
		const auto L = Clone(*Allocation::Lease(Bank(*C.Root,TEXT("permits")),Key));
		if (!Allocation::Release(Edit(C,TEXT("permits")),Key,Str(*L,TEXT("holder")),Int(*L,TEXT("fence")))) { C.Fail(TEXT("stale_permit")); return 0; }
	}
	return Over.Num();
}

static bool Expired(FContext& C, const FRow& A)
{
	const int64 Budget = Positive(A,TEXT("limit"),32,128);
	if (!Budget) return C.Fail(TEXT("invalid_limit"));
	const int32 Count = ExpirePermits(C,int32(Budget));
	C.Output->SetNumberField(TEXT("expired"),Count);
	return C.Error.IsEmpty();
}

// Who holds what, for a host that lost its memory.
static bool Holders(FContext& C, const FRow& A)
{
	const FString Holder = Str(A,TEXT("holder")), Bucket = Str(A,TEXT("bucket"));
	const int64 Limit = Positive(A,TEXT("limit"),64,256);
	if (!HostOnly(C)) return false;
	if (!Limit || !OptionalIds(A,{TEXT("holder"),TEXT("bucket"),TEXT("after")})) return C.Fail(TEXT("invalid_limit"));
	auto Out = MakeShared<FRow>();
	if (const auto* Leases = Obj(Bank(*C.Root,TEXT("permits")),TEXT("leases")))
		for (const FString& Key : SortedKeys(*Leases))
		{
			const auto& L = *Obj(*Leases,Key);
			if (Key.Compare(Str(A,TEXT("after")),ESearchCase::CaseSensitive) <= 0 || (!Holder.IsEmpty() && Str(L,TEXT("holder")) != Holder) ||
				(!Bucket.IsEmpty() && !Obj(L,TEXT("costs"))->HasField(Bucket)) || Int(L,TEXT("until")) <= C.Now) continue;
			if (Out->Values.Num() >= Limit) { C.Output->SetStringField(TEXT("next"),SortedKeys(*Out).Last()); break; }
			Out->SetObjectField(Key,Clone(L));
		}
	C.Output->SetObjectField(TEXT("permits"),Out);
	C.Output->SetNumberField(TEXT("count"),Out->Values.Num());
	return true;
}

void RegisterPermits()
{
	FESGContext::Register(TEXT("director"), TEXT("director_set_capacity"), &ESG::Director::Capacity, TEXT("host bucket:id capacity:int permit:bool? generation:count? bonuses:object? visible:all|host? lifetime:durable|transient? > used:int capacity:int"));
	FESGContext::Register(TEXT("director"), TEXT("director_remove_capacity"), &ESG::Director::RemoveCapacity, TEXT("host bucket:id permit:bool? > bucket:id"));
	FESGContext::Register(TEXT("director"), TEXT("director_capacity"), &ESG::Director::Inspect, TEXT("ask bucket:id permit:bool? > value:int capacity:int used:int generation:int"));
	FESGContext::Register(TEXT("director"), TEXT("director_load"), &ESG::Director::Inspect, TEXT("ask bucket:id permit:bool? > value:int capacity:int used:int generation:int"));
	FESGContext::Register(TEXT("director"), TEXT("director_fits"), &ESG::Director::Fits, TEXT("ask costs:object permit:bool? > value:bool limit:id? used:int? capacity:int?"));
	FESGContext::Register(TEXT("director"), TEXT("director_acquire_permit"), &ESG::Director::AcquirePermit, TEXT("permit:id? holder:id? costs:object? ttl:count? lane:id? candidates:object? > holder:id permit:id fence:int until:int wait:int?"));
	FESGContext::Register(TEXT("director"), TEXT("director_transfer_permit"), &ESG::Director::TransferPermit, TEXT("permit:id holder:id receiver:id fence:int > holder:id until:int fence:int costs:object"));
	FESGContext::Register(TEXT("director"), TEXT("director_release_permit"), &ESG::Director::ReleasePermit, TEXT("permit:id holder:id fence:int"));
	FESGContext::Register(TEXT("director"), TEXT("director_expire_permits"), &ESG::Director::Expired, TEXT("limit:count? > expired:int"));
	FESGContext::Register(TEXT("director"), TEXT("director_permits"), &ESG::Director::Holders, TEXT("host holder:id? bucket:id? after:id? limit:count? > permits:object count:int next:id?"));
}
}
