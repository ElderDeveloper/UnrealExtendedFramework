// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLQueryCache.h"

#include "ESQLSubsystem.h"

namespace ESQL
{
	bool FQueryCache::FKey::Matches(const FKey& Other) const
	{
		if (Hash != Other.Hash || !Name.Equals(Other.Name) || Options.Policy != Other.Options.Policy ||
			Options.Tables != Other.Options.Tables || Options.Seconds != Other.Options.Seconds ||
			Arguments.Parts.Num() != Other.Arguments.Parts.Num()) return false;
		for (int32 I = 0; I < Arguments.Parts.Num(); ++I)
		{
			const auto& A = Arguments.Parts[I];
			const auto& B = Other.Arguments.Parts[I];
			if (!(A == B)) return false;
			if (A.Type == EESQLType::Real && FMemory::Memcmp(&A.RealValue, &B.RealValue, sizeof(double))) return false;
		}
		return true;
	}

	bool FQueryCache::FEntry::CanExpire() const
	{
		return Key.Options.Policy == EESQLCachePolicy::Frame || Key.Options.Policy == EESQLCachePolicy::Timed;
	}

	bool FQueryCache::FEntry::HasExpired() const
	{
		return CanExpire() && (Key.Options.Policy == EESQLCachePolicy::Frame ? Frame != GFrameCounter :
			FPlatformTime::Seconds() - Published >= Key.Options.Seconds);
	}

	void FQueryCache::Uncount(const FEntry& Entry)
	{
		Stats.ResultBytes -= Entry.Bytes;
		++Stats.ResultEvictions;
		Expiring -= int32(Entry.CanExpire());
	}

	// One pass for any number of entries. Every other entry stays in place.
	void FQueryCache::Remove(TFunctionRef<bool(const FEntry&)> Predicate)
	{
		Results.RemoveByPredicate([&](const FLookup&, const TSharedPtr<FEntry>& Entry)
		{
			if (!Predicate(*Entry)) return false;
			Uncount(*Entry);
			return true;
		});
		Stats.Results = Results.Num();
	}

	void FQueryCache::Configure(int32 Capacity, int64 MaxBytes)
	{
		Barrier();
		Stats.ResultEvictions += Results.Num();
		Results.Empty(Capacity);
		ByteLimit = MaxBytes;
		Expiring = 0;
		Stats.ResultBytes = 0;
		Stats.Results = 0;
	}

	void FQueryCache::Invalidate(TConstArrayView<FESQLDelta> Changes)
	{
		if (Results.IsEmpty()) return;
		TSet<FString> Changed;
		for (const auto& Delta : Changes) Changed.Add(Delta.Table);
		Remove([&](const FEntry& Entry)
		{
			const auto& Options = Entry.Key.Options;
			return Options.Policy == EESQLCachePolicy::Frame ||
				(Options.Policy == EESQLCachePolicy::UntilChanged && (Options.Tables.IsEmpty() ||
				Options.Tables.ContainsByPredicate([&](const FString& Table){ return Changed.Contains(Table); })));
		});
	}

	void FQueryCache::Remember(FKey&& Key, const FESQLResult& Answer)
	{
		int64 Bytes = sizeof(FEntry) + Key.Name.GetAllocatedSize() + ESQLResidentCost(Key.Arguments.Parts, 0, 0);
		for (const auto& Table : Key.Options.Tables) Bytes += sizeof(FString) + Table.GetAllocatedSize();
		for (const auto& Row : Answer.Rows) Bytes += ESQLResidentCost(Row, 0, 0);
		for (const auto& Label : Answer.Columns) Bytes += sizeof(FString) + Label.GetAllocatedSize();
		for (const auto& Pin : Answer.PinIds) Bytes += sizeof(FString) + Pin.GetAllocatedSize();
		if (!Results.Max() || Bytes > ByteLimit) return;
		if (const auto* Old = Results.Find({&Key}))
		{
			Uncount(**Old);
			Results.Remove({&Key});
		}
		while (Results.Num() >= Results.Max() || Stats.ResultBytes > ByteLimit - Bytes) Uncount(*Results.RemoveLeastRecent());
		const TSharedPtr<FEntry> Entry = MakeShared<FEntry>(FEntry{MoveTemp(Key), Answer, Bytes, GFrameCounter, FPlatformTime::Seconds()});
		Results.Add({&Entry->Key}, Entry);
		Expiring += int32(Entry->CanExpire());
		Stats.Results = Results.Num();
		Stats.ResultBytes += Bytes;
	}

	bool FQueryCache::Cancel(int64 Ticket)
	{
		const auto* Work = Subscribers.Find(Ticket);
		auto* Reader = Work ? (*Work)->Readers.FindByPredicate([&](const FReader& Item){ return Item.Id == Ticket; }) : nullptr;
		if (!Reader || Reader->bCancelled) return false;
		Reader->bCancelled = true;
		return true;
	}

	void FQueryCache::Finish(const TSharedPtr<FPending>& Work, FESQLResult Answer)
	{
		if (Work->Fence == Fence) Joinable.Remove({&Work->Key});
		for (const auto& Reader : Work->Readers) Subscribers.Remove(Reader.Id);
		if (Work->Fence == Fence && Answer.IsSuccess() &&
			Work->Readers.ContainsByPredicate([](const FReader& Reader){ return !Reader.bCancelled; }))
			Remember(MoveTemp(Work->Key), Answer);
		for (auto& Reader : Work->Readers)
		{
			if (!Reader.Reply) continue;
			if (Reader.bCancelled) Reader.Reply(FESQLResult::Error(EESQLStatus::Cancelled, TEXT("Read cancelled.")));
			else if (&Reader == &Work->Readers.Last()) Reader.Reply(MoveTemp(Answer));
			else Reader.Reply(Answer);
		}
	}

	int64 FQueryCache::Request(const FString& Name, TArray<FESQLValue> Arguments, FESQLQueryCacheOptions Options,
		bool bIdle, int32 MaxSubscribers, FCallback Reply, TFunctionRef<int64(FCallback)> Submit)
	{
		FKey Key{Name, FESQLKey(MoveTemp(Arguments)), MoveTemp(Options)};
		Key.Hash = HashCombineFast(GetTypeHash(Key.Name), GetTypeHash(Key.Arguments));
		if (bIdle)
		{
			// Expired answers must not push out live ones. Every hit still checks its own age.
			if (Expiring && LastSweep != GFrameCounter) Remove([](const FEntry& Entry){ return Entry.HasExpired(); });
			LastSweep = GFrameCounter;
			if (const auto* Found = Results.FindAndTouch({&Key}))
			{
				if (!(*Found)->HasExpired())
				{
					++Stats.ResultHits;
					if (Reply) Reply((*Found)->Answer);
					return 0;
				}
				Uncount(**Found);
				Results.Remove({&Key});
				Stats.Results = Results.Num();
			}
		}
		if (Subscribers.Num() >= MaxSubscribers)
		{
			if (Reply) Reply(FESQLResult::Error(EESQLStatus::Busy, TEXT("Too many cached query subscribers.")));
			return 0;
		}
		const int64 Ticket = NextId--;
		if (const auto Work = Joinable.FindRef({&Key}))
		{
			++Stats.Coalesced;
			Work->Readers.Add({Ticket, MoveTemp(Reply)});
			Subscribers.Add(Ticket, Work);
			return Ticket;
		}
		++Stats.ResultMisses;
		auto Work = MakeShared<FPending>();
		Work->Key = MoveTemp(Key);
		Work->Fence = Fence;
		Work->Readers.Add({Ticket, MoveTemp(Reply)});
		Joinable.Add({&Work->Key}, Work);
		Subscribers.Add(Ticket, Work);
		return Submit([this, Work](FESQLResult Answer){ Finish(Work, MoveTemp(Answer)); }) ? Ticket : 0;
	}
}

bool UESQLCacheLibrary::ConfigureSQLCaches(UObject* WorldContextObject, const FString& ProfileId,
	int32 StatementCapacity, int32 ResultCapacity, int64 ResultByteLimit)
{
	const auto Session = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	return Session && Session->ConfigureCaches(StatementCapacity, ResultCapacity, ResultByteLimit);
}

bool UESQLCacheLibrary::ClearSQLQueryCache(UObject* WorldContextObject, const FString& ProfileId)
{
	const auto Session = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	if (!Session) return false;
	Session->ClearQueryCache();
	return true;
}

bool UESQLCacheLibrary::GetSQLQueryDependencies(UObject* WorldContextObject, const FString& ProfileId,
	const FString& Query, FESQLDependencies& Dependencies)
{
	const auto Session = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	Dependencies = {};
	return Session && Session->GetQueryDependencies(Query, Dependencies);
}

bool UESQLCacheLibrary::SetSQLDeliveryBudget(UObject* WorldContextObject, const FString& ProfileId,
	int32 MaxGroupsPerUpdate, double MaxMilliseconds)
{
	const auto Session = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	return Session && Session->SetDeliveryBudget(MaxGroupsPerUpdate, MaxMilliseconds);
}

bool UESQLCacheLibrary::GetSQLCacheStats(UObject* WorldContextObject, const FString& ProfileId, FESQLCacheStats& Stats)
{
	const auto Session = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	Stats = Session ? Session->GetCacheStats() : FESQLCacheStats{};
	return Session.IsValid();
}
