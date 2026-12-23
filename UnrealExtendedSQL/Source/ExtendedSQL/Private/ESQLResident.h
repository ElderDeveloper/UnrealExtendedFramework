// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

namespace ESQL::Resident
{
	using FRow = TArray<FESQLValue>;
	int32 Compare(const FESQLValue& A, const FESQLValue& B);

	// Only the builder holds writable references. The prior view stays immutable
	// even if the session closes while this transaction is being prepared.
	struct FReplicaEdit
	{
		using FBucket = FReplicaRows::FBucket;
		TArray<TSharedPtr<FBucket>> Edited;
		FBucket& Edit(FReplicaRows& Rows, uint32 Hash, int32 Reserve = 0)
		{
			if (Edited.IsEmpty()) Edited.SetNum(Rows.Buckets.Num());
			const int32 Index = Rows.IndexOf(Hash);
			auto& Copy = Edited[Index];
			if (!Copy)
			{
				auto& Source = Rows.Buckets[Index];
				Copy = Source ? MakeShared<FBucket>(*Source) : MakeShared<FBucket>();
				if (Reserve && !Source) Copy->Reserve(Reserve);
				Source = Copy;
			}
			return *Copy;
		}
	};

	// Prepared from the committed feed. No session, delegates or subscription
	// handles cross to the worker.
	struct FReplicaTable
	{
		TSharedPtr<const FReplicaRows> Rows;
		TArray<FESQLDelta> Changes;
		// The changes already own the typed keys. Resolve hash collisions
		// against those keys at lookup instead of duplicating every array.
		TMultiMap<uint32, int32> Indices;
	};

	struct FReplicaImage
	{
		FReplicaView Prior;
		TMap<FString, FReplicaTable> Tables;
		int64 Bytes = 0;
		void Build(TArray<FESQLDelta> Changes);
		void PrepareMatchedNotifications();
	};

	class FStore final
	{
	public:
		void Open(const TArray<FESQLResidentSpec>& Specs, TArray<FESQLTableImage>& Images, bool bReplica = false);
		/** One commit already holds a single net change per key, table by table. Several must be merged first. */
		void Publish(int64 Revision, TArray<FESQLDelta> Changes, bool bOneCommit = false);
		void PublishReplica(int64 Revision, FReplicaImage& Image);
		const FRow* Find(const FString& Name, const FESQLKey& Key) const;
		FReplicaView Snapshot() const;
		const TArray<FString>* Columns(const FString& Name, bool bResidentOnly = true) const;
		const TArray<FString>* KeyColumns(const FString& Name, bool bWorldOnly = false) const
		{
			const auto* Table = Tables.Find(Name);
			return Table && !(bWorldOnly && Table->bCatalog) ? &Table->Keys : nullptr;
		}
		bool Capture(const TArray<FString>& Names, TArray<FESQLTableImage>& Images) const;
		TSharedPtr<const FESQLResidentCut> Pin(const TArray<FString>& Names) const;
		bool ListKeys(const FString& Name, const FString& Column, const FESQLValue& Value, TArray<FESQLKey>& Out) const;
		int64 Watch(const FString& Name, FESQLKey Key, const FString& Column, FESQLSession::FWatcher Handler);
		bool HasWatchers() const { return !Watches.IsEmpty(); }
		bool Unwatch(int64 Id);
		int64 Bytes = 0;

	private:
		using FHandles = TArray<int64, TInlineAllocator<1>>;
		struct FList
		{
			int32 Column = INDEX_NONE;
			TMap<FESQLKey, TSet<FESQLKey>> Buckets;
			TMap<FESQLKey, FHandles> Watches;
		};
		struct FTable
		{
			bool bResident = false;
			bool bCatalog = false;
			TArray<FString> Keys;
			TArray<FString> Columns;
			TArray<int32> KeyFields;
			// Pins share these rows. The next change copies the list of buckets, then each bucket that it writes.
			TSharedPtr<FReplicaRows> Rows;
			TSharedPtr<const FReplicaRows> Replica;
			const FReplicaRows* View() const { return Replica ? Replica.Get() : Rows.Get(); }
			TMap<FString, FList> Lists;
			// Subscribers by what they wait for. A publication looks up its own keys and
			// list values here, so it never visits a watcher of something else.
			TMap<FESQLKey, FHandles> RowWatches;
			FHandles Watches;
		};
		struct FWatch
		{
			FString Name;
			FESQLKey Key;
			FString Column;
			FESQLSession::FWatcher Handler;
		};
		// One subscriber and its borrowed part of the publication.
		struct FCall
		{
			int64 Handle;
			TConstArrayView<FESQLDelta> Changes;
		};

		static FReplicaRows::FBucket& Edit(FTable& Table, uint32 Hash);
		void Put(FTable& Table, FESQLKey Key, FRow Row);
		void Dispatch(int64 Revision, TArray<FCall> Calls);
		TMap<FString, FTable> Tables;
		TMap<int64, TSharedPtr<FWatch>> Watches;
		FHandles AllWatches;
		int64 LastHandle = 0;
	};
}
