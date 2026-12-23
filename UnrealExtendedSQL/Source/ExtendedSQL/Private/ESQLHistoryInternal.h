// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLHistory.h"
#include "Containers/RingBuffer.h"

namespace ESQL
{
	// The worker stages a private, bounded group. Only a successful COMMIT
	// transfers its entries to the session's separate game-thread history.
	struct FHistory
	{
		static constexpr int32 MaxCapacity = 4096;
		static constexpr int64 MaxBytes = 4 * 1024 * 1024;
		struct FItem
		{
			FESQLHistoryEntry Entry;
			int64 Bytes;
		};
		TRingBuffer<FItem> Entries;
		int32 Capacity = 0;
		int64 Bytes = 0;
		int64 Version = 0;
		uint32 Epoch = 0;

		void Clear();
		void Record(const FESQLDelta& Delta, const FString& Command, int64 Ticket, int64 Revision);
		void Push(FItem Item);
		TArray<FESQLHistoryEntry> Read(int32 Limit, const FString& Table) const;
	};

	struct FHistoryBatch
	{
		struct FSource { FString Name; int64 Ticket; };
		TArray<FSource> Sources;
		FHistory Log;
		bool bCommitted = false;
	};
}
