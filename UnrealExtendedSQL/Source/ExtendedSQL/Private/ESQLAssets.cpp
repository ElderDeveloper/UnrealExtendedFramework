// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAssets.h"
#include "ESQLAssetPath.h"

#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
#include "Assets/EFAssetLoadSubsystem.h"
#include "Engine/GameInstance.h"
#else
#include "Assets/EFAssetLoading.h"
#endif
#include "Misc/PackageName.h"

namespace ESQL::Assets
{
	static const FName Source(TEXT("ExtendedSQL"));

	FEFResult Parse(const FESQLValue* Value, FSoftObjectPath& Out)
	{
		if (!Value) return FEFResult::InvalidArgument(Source, TEXT("Missing SQL asset field."));
		if (Value->Type == EESQLType::Null) return FEFResult::Success(Source);
		if (Value->Type == EESQLType::Text && Value->TextValue.Len() < NAME_SIZE &&
			Value->TextValue.Len() == FCString::Strlen(*Value->TextValue))
		{
			const FString Path = FPackageName::ExportTextPathToObjectPath(Value->TextValue);
			if (Path.Contains(TEXT(".")) && FPackageName::IsValidObjectPath(Path))
			{
				const FSoftObjectPath Soft(Path);
				if (Soft.IsValid() && !Soft.IsSubobject())
				{
					Out = Soft;
					return FEFResult::Success(Source);
				}
			}
		}
		return FEFResult::InvalidArgument(Source, TEXT("Expected a top-level Unreal object or class path."));
	}
}

int64 UESQLAssetSubsystem::Request(const FESQLValue& Value, const FESQLAssetOptions& Options, FCallback Callback)
{
	return Preload(MakeArrayView(&Value, 1), Options, MoveTemp(Callback));
}

int64 UESQLAssetSubsystem::Preload(TConstArrayView<FESQLValue> Values, const FESQLAssetOptions& Options, FCallback Callback)
{
	return Start(Values.Num(), [Values](int32 I) { return &Values[I]; }, Options, MoveTemp(Callback));
}

int64 UESQLAssetSubsystem::PreloadColumn(const FESQLResult& Query, const FString& FieldId,
	const FESQLAssetOptions& Options, FCallback Callback)
{
	const auto& Names = Query.PinIds.IsEmpty() ? Query.Columns : Query.PinIds;
	const int32 Column = Names.IndexOfByPredicate([&](const FString& Name) { return Name.Equals(FieldId); });
	if (!Query.IsSuccess() || (Column == INDEX_NONE && Query.Rows.IsEmpty()))
	{
		if (Callback) Callback({}, Query.IsSuccess()
			? FEFResult::InvalidArgument(ESQL::Assets::Source, TEXT("Missing SQL asset field.")) : Query.ToEFResult());
		return 0;
	}
	return Start(Query.Rows.Num(), [&](int32 I)
	{
		return Query.Rows[I].IsValidIndex(Column) ? &Query.Rows[I][Column] : nullptr;
	}, Options, MoveTemp(Callback));
}

int64 UESQLAssetSubsystem::PreloadColumn(TConstArrayView<FESQLRecord> Rows, const FString& FieldId,
	const FESQLAssetOptions& Options, FCallback Callback)
{
	FESQLValue Value;
	return Start(Rows.Num(), [&](int32 I)
	{
		return UESQLRead::ReadField(Rows[I], FieldId, Value) ? &Value : nullptr;
	}, Options, MoveTemp(Callback));
}

int64 UESQLAssetSubsystem::Start(int32 Count, TFunctionRef<const FESQLValue*(int32)> ValueAt,
	const FESQLAssetOptions& Options, FCallback Callback)
{
	check(IsInGameThread());
	if (bClosing)
	{
		if (Callback) Callback({}, FEFResult::NotAvailable(ESQL::Assets::Source, TEXT("SQL asset resolver")));
		return 0;
	}
	const int64 Ticket = Callbacks.Add(MoveTemp(Callback));
	FRequest& Load = Pending.Add(Ticket);
	Load.Scope = Options.Scope;
	Load.bClassReference = Options.bClassReference;
	Load.bPin = Options.bPin;
	if (!Load.Scope.IsNone()) Scopes.FindOrAdd(Load.Scope);
	Load.Required.Reset(Options.ExpectedClass.Get());
	Load.Fields.Reserve(Count);
	TSet<FSoftObjectPath> Paths;
	for (int32 I = 0; I < Count; ++I)
	{
		FESQLLoadedAsset& Field = Load.Fields.AddDefaulted_GetRef();
		Field.Result = ESQL::Assets::Parse(ValueAt(I), Field.Path);
		if (Field.Path.IsNull() || Load.Retained.Contains(Field.Path) || Paths.Contains(Field.Path)) continue;
		if (UObject* Cached = FindCached(Load.Scope, Field.Path)) Load.Retained.Add(Field.Path).Reset(Cached);
		else Paths.Add(Field.Path);
	}
	if (Paths.IsEmpty())
	{
		Complete(Ticket, false);
		return 0;
	}

	const TWeakObjectPtr<UESQLAssetSubsystem> Weak(this);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
	// A missing or incompatible field must not discard the successful rows' lease.
	TArray<FEFAssetItem> Items;
	Items.Reserve(Paths.Num());
	for (const auto& Path : Paths)
	{
		auto& Item = Items.AddDefaulted_GetRef();
		Item.Path = Path;
		Item.bRequired = false;
		Item.bClassReference = Options.bClassReference;
		Item.ExpectedClass = Options.ExpectedClass;
	}
	FEFAssetRequestOptions Policy;
	Policy.Scope = EEFAssetLoadScope::GameInstance;
	Policy.Group = TEXT("SQL.Fields");
	Policy.Priority = Options.Priority;
	const TWeakObjectPtr<UEFAssetLoadSubsystem> Service(GetGameInstance()->GetSubsystem<UEFAssetLoadSubsystem>());
	FEFAssetRequestId AssetTicket;
	if (Service.IsValid())
	{
		AssetTicket = Service->RequestAssets(this, Items, Policy, [Weak, Service, Ticket](const FEFAssetBatchResult& Batch)
		{
			auto* Owner = Weak.Get();
			if (FRequest* Current = Owner ? Owner->Pending.Find(Ticket) : nullptr)
			{
				Current->CancelLoad = nullptr;
				TMap<FSoftObjectPath, const FEFResult*> Failures;
				for (const auto& Row : Batch.Items)
				{
					if (Row.Result.IsSuccess()) Current->Retained.Add(Row.Path).Reset(Row.Object.Get());
					else Failures.Add(Row.Path, &Row.Result);
				}
				for (auto& Field : Current->Fields)
					if (const auto* Failure = Failures.Find(Field.Path))
					{
						Field.Result = **Failure;
						Field.Result.Source = ESQL::Assets::Source;
					}
				Owner->Complete(Ticket, Batch.Result.IsCancelled());
			}
			// SQL holds individual objects through delivery. Never pin the group in the cache.
			if (Batch.Lease.IsValid() && Service.IsValid()) Service->ReleaseLease(Batch.Lease);
		});
	}
	// Submission can notify observers that cancel this scope or start another request.
	FRequest* Current = Pending.Find(Ticket);
	if (!Current)
	{
		if (AssetTicket.IsValid() && Service.IsValid()) Service->CancelRequest(AssetTicket);
		return 0;
	}
	if (!AssetTicket.IsValid())
	{
		for (auto& Field : Current->Fields)
			if (Paths.Contains(Field.Path))
				Field.Result = FEFResult::NotAvailable(ESQL::Assets::Source, TEXT("Asset loader"));
		Complete(Ticket, false);
		return 0;
	}
	Current->CancelLoad = [Service, AssetTicket]()
	{
		if (Service.IsValid()) Service->CancelRequest(AssetTicket);
	};
#else
	// Foundation 1.3–1.8 has only the process-wide preload API.
	TSharedPtr<FStreamableHandle> Handle = EFAssets::Preload(Paths.Array(), [Weak, Ticket]
	{
		if (auto* Owner = Weak.Get()) Owner->Complete(Ticket, false);
	}, Options.Priority);
	FRequest* Current = Pending.Find(Ticket);
	if (!Current) return 0;
	const bool bCancelled = Handle && Handle->WasCanceled();
	if (!Handle || bCancelled)
	{
		Complete(Ticket, bCancelled);
		return 0;
	}
	Current->CancelLoad = [Handle]() { if (Handle->IsActive()) Handle->CancelHandle(); };
	Handle->BindCancelDelegate(FStreamableDelegate::CreateUObject(this, &UESQLAssetSubsystem::Complete, Ticket, true));
#endif
	return Ticket;
}

void UESQLAssetSubsystem::Complete(int64 Ticket, bool bCancelled)
{
	check(IsInGameThread());
	FRequest Load;
	if (!Pending.RemoveAndCopyValue(Ticket, Load)) return;
	if (bCancelled && Load.CancelLoad) Load.CancelLoad();

	using namespace ESQL::Assets;
	FEFResult Outcome = bCancelled ? FEFResult::Cancelled(Source) : FEFResult::Success(Source);
	for (FESQLLoadedAsset& Field : Load.Fields)
	{
		if (bCancelled)
		{
			Field.Result = Outcome;
			continue;
		}
		if (!Field.Path.IsNull() && Field.Result.IsSuccess())
		{
			const auto* Held = Load.Retained.Find(Field.Path);
			UObject* Asset = Held ? Held->Get() : Field.Path.ResolveObject();
			UClass* Class = Load.bClassReference ? Cast<UClass>(Asset) : nullptr;
			if (!IsValid(Asset))
				Field.Result = FEFResult::Failure(Source, TEXT("NotFound"), TEXT("SQL asset could not be loaded."));
			else if (Load.bClassReference ? (!Class || (Load.Required && !Class->IsChildOf(Load.Required.Get()))) :
				(Load.Required && !Asset->IsA(Load.Required.Get())))
				Field.Result = FEFResult::Failure(Source, TEXT("TypeMismatch"), TEXT("SQL asset has the wrong type."));
			else
			{
				Field.Object = Asset;
				Field.AssetClass = Class;
				if (!Load.Scope.IsNone())
				{
					auto& Cache = Scopes.FindOrAdd(Load.Scope);
					auto& Entry = Cache.Entries.FindOrAdd(Field.Path);
					Entry.Asset.Reset(Asset);
					Entry.bPinned |= Load.bPin;
					Cache.Touch(Entry);
				}
			}
		}
		if (!Field.Result.IsSuccess() && Outcome.IsSuccess()) Outcome = Field.Result;
	}
	if (!bCancelled)
		if (auto* Cache = Scopes.Find(Load.Scope)) Cache->Trim();
	// The request retains every successful row across reentrant scope release.
	Callbacks.Complete(Ticket, Load.Fields, Outcome);
}

bool UESQLAssetSubsystem::Cancel(int64 Ticket)
{
	if (!Pending.Contains(Ticket)) return false;
	Complete(Ticket, true);
	return true;
}

void UESQLAssetSubsystem::ReleaseScope(FName Scope)
{
	if (Scope.IsNone()) return;
	Scopes.Remove(Scope);
	TArray<int64> Tickets;
	for (const auto& Pair : Pending)
		if (Pair.Value.Scope == Scope) Tickets.Add(Pair.Key);
	for (int64 Ticket : Tickets) Cancel(Ticket);
}

UObject* UESQLAssetSubsystem::FindCached(FName Scope, const FSoftObjectPath& Path) const
{
	auto* Cache = Scopes.Find(Scope);
	if (!Cache) return nullptr;
	if (auto* Entry = Cache->Entries.Find(Path))
	{
		if (IsValid(Entry->Asset.Get()) && (Entry->bPinned || !Cache->IdleSeconds ||
			FPlatformTime::Seconds() - Entry->Touched < Cache->IdleSeconds))
		{
			Cache->Touch(*Entry);
			++Cache->Stats.Hits;
			return Entry->Asset.Get();
		}
		Cache->Entries.Remove(Path);
		++Cache->Stats.Evictions;
	}
	++Cache->Stats.Misses;
	return nullptr;
}

void UESQLAssetSubsystem::FScope::Touch(FEntry& Entry)
{
	Entry.Touched = FPlatformTime::Seconds();
	Entry.Order = ++Counter;
}

void UESQLAssetSubsystem::FScope::Trim()
{
	if (IdleSeconds > 0)
	{
		const double Cutoff = FPlatformTime::Seconds() - IdleSeconds;
		for (auto It = Entries.CreateIterator(); It; ++It)
			if (!It.Value().bPinned && It.Value().Touched <= Cutoff)
			{
				It.RemoveCurrent();
				++Stats.Evictions;
			}
	}
	if (!Capacity || Entries.Num() <= Capacity) return;
	// A full scope usually evicts one entry per request. A heap finds it without sorting all the others.
	TArray<TPair<uint64, FSoftObjectPath>> Candidates;
	Candidates.Reserve(Entries.Num());
	for (const auto& Pair : Entries)
		if (!Pair.Value.bPinned) Candidates.Emplace(Pair.Value.Order, Pair.Key);
	const auto Older = [](const auto& A, const auto& B){ return A.Key < B.Key; };
	Candidates.Heapify(Older);
	while (Entries.Num() > Capacity && !Candidates.IsEmpty())
	{
		TPair<uint64, FSoftObjectPath> Oldest;
		Candidates.HeapPop(Oldest, Older, EAllowShrinking::No);
		Entries.Remove(Oldest.Value);
		++Stats.Evictions;
	}
}

bool UESQLAssetSubsystem::ConfigureScope(FName Scope, int32 Capacity, double IdleSeconds)
{
	if (bClosing || Scope.IsNone() || Capacity < 0 || IdleSeconds < 0 || !FMath::IsFinite(IdleSeconds)) return false;
	auto& Cache = Scopes.FindOrAdd(Scope);
	Cache.Capacity = Capacity;
	Cache.IdleSeconds = IdleSeconds;
	Cache.Trim();
	if (IdleSeconds > 0 && !IdleTicker.IsValid())
		IdleTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UESQLAssetSubsystem::Expire), 0.25f);
	return true;
}

bool UESQLAssetSubsystem::Expire(float)
{
	bool bActive = false;
	for (auto& Pair : Scopes)
		if (Pair.Value.IdleSeconds > 0)
		{
			Pair.Value.Trim();
			bActive = true;
		}
	if (!bActive) IdleTicker.Reset();
	return bActive;
}

bool UESQLAssetSubsystem::SetPinned(FName Scope, const FSoftObjectPath& Path, bool bPinned)
{
	auto* Cache = Scopes.Find(Scope);
	if (!Cache || !FindCached(Scope, Path)) return false;
	Cache->Entries.FindChecked(Path).bPinned = bPinned;
	Cache->Trim();
	return true;
}

bool UESQLAssetSubsystem::Evict(FName Scope, const FSoftObjectPath& Path)
{
	auto* Cache = Scopes.Find(Scope);
	if (!Cache || !Cache->Entries.Remove(Path)) return false;
	++Cache->Stats.Evictions;
	return true;
}

FESQLAssetCacheStats UESQLAssetSubsystem::GetCacheStats(FName Scope) const
{
	const auto* Cache = Scopes.Find(Scope);
	if (!Cache) return {};
	auto Stats = Cache->Stats;
	Stats.Entries = Cache->Entries.Num();
	for (const auto& Pair : Cache->Entries) Stats.Pinned += int32(Pair.Value.bPinned);
	return Stats;
}

void UESQLAssetSubsystem::Deinitialize()
{
	bClosing = true;
	FTSTicker::GetCoreTicker().RemoveTicker(IdleTicker);
	IdleTicker.Reset();
	TArray<int64> Tickets;
	Pending.GetKeys(Tickets);
	for (int64 Ticket : Tickets) Cancel(Ticket);
	Scopes.Empty();
	Super::Deinitialize();
}

UESQLLoadAssets* UESQLLoadAssets::LoadAsset(UObject* WorldContextObject, const FESQLValue& Value,
	const FESQLAssetOptions& Options)
{
	auto* Node = NewObject<UESQLLoadAssets>();
	Node->InitAsyncAction(WorldContextObject);
	Node->LoadOptions = Options;
	Node->Single = Value;
	return Node;
}

UESQLLoadAssets* UESQLLoadAssets::LoadColumn(UObject* WorldContextObject, const TArray<FESQLRecord>& Rows,
	const FString& FieldId, const FESQLAssetOptions& Options)
{
	auto* Node = NewObject<UESQLLoadAssets>();
	Node->InitAsyncAction(WorldContextObject);
	Node->LoadOptions = Options;
	Node->Records = Rows;
	Node->Id = FieldId;
	return Node;
}

void UESQLLoadAssets::ExecuteAction()
{
	auto* Owner = RequireGameInstanceSubsystem<UESQLAssetSubsystem>();
	if (!Owner) return;
	Resolver = Owner;
	auto Reply = MakeWeakCallback<const TArray<FESQLLoadedAsset>&, const FEFResult&>(
		[this](const TArray<FESQLLoadedAsset>& Assets, const FEFResult& Result)
	{
		if (!FinishAction()) return;
		if (Result.IsSuccess()) OnSuccess.Broadcast(Assets, Result);
		else OnFailure.Broadcast(Assets, Result);
	});
	Ticket = Single.IsSet() ? Owner->Request(Single.GetValue(), LoadOptions, MoveTemp(Reply))
		: Owner->PreloadColumn(Records, Id, LoadOptions, MoveTemp(Reply));
	Records.Empty();
	Single.Reset();
}

void UESQLLoadAssets::CancelWork()
{
	if (auto* Owner = Resolver.Get()) Owner->Cancel(Ticket);
}

void UESQLLoadAssets::BroadcastFailure(const FEFResult& Result)
{
	OnFailure.Broadcast(TArray<FESQLLoadedAsset>(), Result);
}
