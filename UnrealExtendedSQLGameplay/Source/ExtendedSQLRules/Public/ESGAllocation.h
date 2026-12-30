// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

// A bank belongs to one module and scope. Expiry denies use immediately. Its owner
// explicitly releases the allocation after settling any reservation or compensation.
namespace ESG::Allocation
{
	inline const FJsonObject* BucketOf(const FJsonObject& Bank, const FString& Bucket)
	{
		const FJsonObject* Buckets = Obj(Bank, TEXT("buckets"));
		return Buckets ? Obj(*Buckets, Bucket) : nullptr;
	}

	inline const FJsonObject* Lease(const FJsonObject& Bank, const FString& Key)
	{
		const FJsonObject* Leases = Obj(Bank, TEXT("leases"));
		return Leases ? Obj(*Leases, Key) : nullptr;
	}

	inline int64 Load(const FJsonObject& Bank, const FString& Bucket)
	{
		const FJsonObject* B = BucketOf(Bank, Bucket);
		return B ? Int(*B, TEXT("used")) : 0;
	}

	inline bool Configure(FJsonObject& Bank, const FString& Bucket, int64 Generation, int64 Capacity)
	{
		if (!Id(Bucket) || Capacity < 0 || Capacity > MAX_int32 || Generation <= 0 || Generation > MAX_int32) return false;
		FJsonObject& B = Ensure(Ensure(Bank, TEXT("buckets")), Bucket);
		const int64 Previous = Int(B, TEXT("generation"));
		if (Generation < Previous || (Generation != Previous && Int(B, TEXT("used")) != 0)) return false;
		B.SetNumberField(TEXT("capacity"), Capacity);
		B.SetNumberField(TEXT("generation"), Generation);
		return true;
	}

	inline bool Fits(const FJsonObject& Bank, const FJsonObject& Costs)
	{
		if (Costs.Values.IsEmpty() || Costs.Values.Num() > 64) return false;
		for (const auto& Pair : Costs.Values)
		{
			const FJsonObject* B = BucketOf(Bank, FString(*Pair.Key));
			const int64 Units = Int(Costs, FString(*Pair.Key));
			if (!B || Units <= 0 || Units > Int(*B, TEXT("capacity")) - Int(*B, TEXT("used"))) return false;
		}
		return true;
	}

	inline int64 Reserve(FJsonObject& Bank, const FString& Key, const FString& Holder, int64 Until, const FJsonObject& Costs)
	{
		if (!Id(Key) || !Id(Holder) || Until <= 0 || Until > 9007199254740991LL || Lease(Bank, Key) || !Fits(Bank, Costs)) return 0;
		const int64 Fence = Int(Bank, TEXT("sequence")) + 1;
		if (Fence > 9007199254740991LL) return 0;
		Bank.SetNumberField(TEXT("sequence"), Fence);
		FJsonObject& L = Ensure(Ensure(Bank, TEXT("leases")), Key);
		L.SetStringField(TEXT("holder"), Holder);
		L.SetNumberField(TEXT("until"), Until);
		L.SetNumberField(TEXT("fence"), Fence);
		L.SetObjectField(TEXT("costs"), Clone(Costs));
		for (const auto& Pair : Costs.Values)
		{
			FJsonObject& B = Ensure(Ensure(Bank, TEXT("buckets")), FString(*Pair.Key));
			B.SetNumberField(TEXT("used"), Int(B, TEXT("used")) + Int(Costs, FString(*Pair.Key)));
		}
		return Fence;
	}

	inline bool Matches(const FJsonObject* L, const FString& Holder, int64 Fence)
	{
		return L && Fence > 0 && Int(*L, TEXT("fence")) == Fence && Str(*L, TEXT("holder")) == Holder;
	}

	inline bool Live(const FJsonObject& Bank, const FString& Key, const FString& Holder, int64 Fence, int64 Now)
	{
		const FJsonObject* L = Lease(Bank, Key);
		return Matches(L, Holder, Fence) && Now < Int(*L, TEXT("until"));
	}

	inline bool Release(FJsonObject& Bank, const FString& Key, const FString& Holder, int64 Fence)
	{
		const FJsonObject* L = Lease(Bank, Key);
		if (!Matches(L, Holder, Fence)) return false;
		const FJsonObject* Costs = Obj(*L, TEXT("costs"));
		if (!Costs || Costs->Values.IsEmpty()) return false;
		for (const auto& Pair : Costs->Values)
		{
			if (Int(*Costs, FString(*Pair.Key)) <= 0 || Int(*Costs, FString(*Pair.Key)) > Load(Bank, FString(*Pair.Key))) return false;
		}
		for (const auto& Pair : Costs->Values)
		{
			FJsonObject& B = Ensure(Ensure(Bank, TEXT("buckets")), FString(*Pair.Key));
			B.SetNumberField(TEXT("used"), Int(B, TEXT("used")) - Int(*Costs, FString(*Pair.Key)));
		}
		Ensure(Bank, TEXT("leases")).RemoveField(Key);
		return true;
	}
}
