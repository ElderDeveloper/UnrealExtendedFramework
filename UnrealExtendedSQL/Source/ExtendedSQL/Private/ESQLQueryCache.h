// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Containers/LruCache.h"
#include "ESQLSession.h"

namespace ESQL
{
	/** Game thread only. One worker request can serve multiple independently cancellable readers. */
	class FQueryCache
	{
		using FCallback = FESQLSession::FCallback;
		struct FKey
		{
			FString Name;
			FESQLKey Arguments;
			FESQLQueryCacheOptions Options;
			uint32 Hash;
			bool Matches(const FKey& Other) const;
		};
		struct FEntry
		{
			FKey Key;
			FESQLResult Answer;
			int64 Bytes;
			uint64 Frame;
			double Published;
			bool CanExpire() const;
			bool HasExpired() const;
		};
		/** Points to the key inside its own entry, or to the request's during a lookup. */
		struct FLookup
		{
			const FKey* Key;
			bool operator==(const FLookup& Other) const { return Key->Matches(*Other.Key); }
			friend uint32 GetTypeHash(const FLookup& Lookup) { return Lookup.Key->Hash; }
		};
		struct FReader
		{
			int64 Id;
			FCallback Reply;
			bool bCancelled = false;
		};
		struct FPending
		{
			FKey Key;
			uint64 Fence;
			TArray<FReader> Readers;
		};

		TLruCache<FLookup, TSharedPtr<FEntry>> Results{64};
		TMap<FLookup, TSharedPtr<FPending>> Joinable; // Since the last barrier.
		TMap<int64, TSharedPtr<FPending>> Subscribers;
		int32 Expiring = 0;
		uint64 LastSweep = 0;
		int64 ByteLimit = 4194304;
		int64 NextId = -1;
		uint64 Fence = 0;
		void Uncount(const FEntry& Entry);
		void Remove(TFunctionRef<bool(const FEntry&)> Predicate);
		void Remember(FKey&& Key, const FESQLResult& Answer);
		void Finish(const TSharedPtr<FPending>& Work, FESQLResult Answer);

	public:
		FESQLCacheStats Stats;
		void Barrier() { ++Fence; Joinable.Reset(); }
		void Clear() { Configure(Results.Max(), ByteLimit); }
		void Configure(int32 Capacity, int64 MaxBytes);
		void Invalidate(TConstArrayView<FESQLDelta> Changes);
		bool Cancel(int64 Ticket);
		int64 Request(const FString& Name, TArray<FESQLValue> Arguments, FESQLQueryCacheOptions Options,
			bool bIdle, int32 MaxSubscribers, FCallback Reply, TFunctionRef<int64(FCallback)> Submit);
	};
}
