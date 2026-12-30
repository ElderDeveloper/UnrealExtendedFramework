// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAttributeWatch.h"
#include "ESGPlan.h"
#include "ESGContext.h"

// No game objects or per-connection policy on the worker. Generation zero
// denotes an absent owner. A damaged record fails only its own recipients.
struct FESGWatchAmounts
{
	int64 Generation = 0;
	TMap<FString,double> Values;

	void DecodeColumns(const TArray<FESQLValue>& Row, const TArray<FString>& Names)
	{
		const auto& Cell = Row[1];
		const double Number = Cell.Type == EESQLType::Integer ? double(Cell.IntegerValue) :
			Cell.Type == EESQLType::Real ? Cell.RealValue : 0.;
		if (!FMath::IsFinite(Number) || Number < 1 || Number > 9007199254740991. || Number != int64(Number))
		{
			Generation = -1;
			return;
		}
		if (Row[2].IntegerValue) return; // Quarantined.
		Generation = int64(Number);
		if (Names.IsEmpty())
		{
			TSharedPtr<FJsonObject> Amounts;
			if (!ESG::Decode(Row[3].TextValue,Amounts)) { Generation = -1; return; }
			for (const auto& Pair : Amounts->Values)
			{
				double Value;
				if (Pair.Value->TryGetNumber(Value) && FMath::IsFinite(Value)) Values.Add(FString(*Pair.Key),Value);
			}
			return;
		}
		for (int32 I = 0; I < Names.Num(); ++I)
		{
			const auto& Amount = Row[3+I];
			if (Amount.Type == EESQLType::Integer) Values.Add(Names[I], double(Amount.IntegerValue));
			else if (Amount.Type == EESQLType::Real && FMath::IsFinite(Amount.RealValue)) Values.Add(Names[I], Amount.RealValue);
		}
	}

};

// One row subscription and at most one in-flight page per session and scope.
// Only the active nodes retain this group. No decoded records survive dispatch.
struct FESGAttributeReads : TSharedFromThis<FESGAttributeReads>
{
	using FNode = TWeakObjectPtr<UESGAttributeWatch>;
	using FPage = TMap<FString,FESGWatchAmounts>;
	TWeakPtr<FESQLSession> Session;
	FString Scope;
	TMap<FString,TArray<FNode>> Members;
	TSet<FString> Dirty;
	FDelegateHandle Retry;
	int64 Subscription = 0, Ticket = 0, Required = 0, TotalSteps = 0;
	int32 Limit = 0, Count = 0;
	bool bDispatching = false;

	static TSharedPtr<FESGAttributeReads> Find(TSharedRef<FESQLSession> Db, const FString& Key)
	{
		check(IsInGameThread());
		static TArray<TWeakPtr<FESGAttributeReads>> Groups;
		Groups.RemoveAllSwap([](const auto& Weak){ return !Weak.IsValid(); });
		for (const auto& Weak : Groups)
			if (auto G = Weak.Pin(); G && G->Subscription && G->Session.Pin().Get() == &Db.Get() && G->Scope == Key)
				return G;
		auto G = MakeShared<FESGAttributeReads>();
		G->Session = Db;
		G->Scope = Key;
		G->Limit = FMath::Min(512,Db->GetLimits().MaxRows);
		G->Subscription = Db->WatchRow(TEXT("rule_scope"), FESQLKey({FESQLValue::Text(Key)}),
			[Weak = G.ToWeakPtr()](int64 Revision, TConstArrayView<FESQLDelta>)
			{
				if (auto Group = Weak.Pin()) Group->Changed(Revision);
			});
		if (!G->Subscription) return {};
		Groups.Add(G);
		return G;
	}

	void Changed(int64 Revision)
	{
		Required = Revision;
		for (const auto& Pair : Members)
			if (Pair.Value.ContainsByPredicate([](const FNode& Node){ return Node.IsValid() && !Node->Fields.IsEmpty(); }))
				Dirty.Add(Pair.Key);
		Flush();
	}

	void Refresh(UESGAttributeWatch* Node)
	{
		if (Node->Fields.IsEmpty()) return Node->Deliver({});
		Dirty.Add(Node->OwnerId);
		Flush();
	}

	void Detach(UESGAttributeWatch* Node)
	{
		if (auto* List = Members.Find(Node->OwnerId))
		{
			Count -= List->RemoveAllSwap([Node](const FNode& Weak){ return !Weak.IsValid() || Weak.Get() == Node; });
			if (List->IsEmpty())
			{
				Members.Remove(Node->OwnerId);
				Dirty.Remove(Node->OwnerId);
			}
		}
		if (Count) return;
		if (auto Db = Session.Pin())
		{
			Db->Unwatch(Subscription);
			Subscription = 0;
			if (Retry.IsValid()) Db->OnUpdated().Remove(Retry);
			if (Ticket > 0) Db->Cancel(Ticket);
		}
	}

	// A health display usually needs one or two columns. Fetch those directly
	// instead of constructing hundreds of full owner documents on the worker.
	TArray<FString> NarrowFields(const TArray<FString>& Keys) const
	{
		TArray<FString> Names;
		for (const FString& Key : Keys)
		{
			const auto* Nodes = Members.Find(Key);
			if (!Nodes) continue;
			for (const auto& Weak : *Nodes)
				if (const auto* Node = Weak.Get())
					for (const auto& Name : Node->Fields)
					{
						Names.AddUnique(Name);
						if (Names.Num() > 4) return {};
					}
		}
		return Names;
	}

	static FString Select(FESQLStatement& Q, const TArray<FString>& Names)
	{
		FString Sql = TEXT("SELECT o.owner,CASE WHEN ") + ESG::ReadsLayout(TEXT("s.version")) + TEXT(" AND json_type(o.body,'$.attributes')='object' THEN o.generation END,")
			TEXT("json_type(o.body,'$.quarantine') IS NOT NULL");
		// Wide watches and single-row profiles still need exactly one result per
		// owner. Return only amounts, with enough digits to match the REAL path.
		if (Names.IsEmpty())
			Sql += TEXT(",(SELECT json_group_object(v.field,json(printf('%!.17g',v.amount))) FROM attribute_value v ")
				TEXT("WHERE v.scope=o.scope AND v.owner=o.owner AND json_type(v.body,'$.available') IS NOT 'false')");
		for (int32 I = 0; I < Names.Num(); ++I)
		{
			Q.Parameters.Add(TEXT("field_") + LexToString(I),FESQLValue::Text(Names[I]));
			Sql += FString::Printf(TEXT(",(SELECT v.amount FROM attribute_value v WHERE v.scope=o.scope AND v.owner=o.owner ")
				TEXT("AND v.field=:field_%d AND json_type(v.body,'$.available') IS NOT 'false')"),I);
		}
		return Sql + TEXT(" FROM attribute_owner o LEFT JOIN rule_state s ON s.scope=o.scope AND s.module='attributes' WHERE o.scope=:scope");
	}

	void Flush()
	{
		auto Db = Session.Pin();
		if (!Db || !Db->IsOpen() || Ticket || bDispatching || Retry.IsValid() || Dirty.IsEmpty()) return;
		TArray<FString> Keys;
		Keys.Reserve(FMath::Min(Limit,Dirty.Num()));
		for (auto It = Dirty.CreateIterator(); It && Keys.Num() < Limit; ++It)
		{
			Keys.Add(*It);
			It.RemoveCurrent();
		}
		// All keys passed the flat ID check. The list is bound as a value.
		FESQLStatement Q;
		auto Names = NarrowFields(Keys);
		const TCHAR* Filter = TEXT(" AND o.owner IN (SELECT value FROM json_each(:owners))");
		Q.Sql = Select(Q,Names) + Filter;
		if (Q.Sql.Len() > Db->GetLimits().MaxSqlBytes && !Names.IsEmpty())
		{
			Names.Reset();
			Q.Parameters.Reset();
			Q.Sql = Select(Q,Names) + Filter;
		}
		Q.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
		Q.Parameters.Add(TEXT("owners"),FESQLValue::Text(TEXT("[\"") + FString::Join(Keys,TEXT("\",\"")) + TEXT("\"]")));
		auto Page = MakeShared<FPage>();
		const auto Keep = AsShared(); // Immediate refusal or a listener can release the last node.
		Ticket = Db->ReadProjected(MoveTemp(Q), [Page, Names = MoveTemp(Names)](const FESQLResult& Rows)
		{
			Page->Reserve(Rows.Rows.Num());
			for (const auto& Row : Rows.Rows)
			{
				Page->Add(Row[0].TextValue).DecodeColumns(Row,Names);
			}
		}, [Weak = Keep.ToWeakPtr(), Keys = MoveTemp(Keys), Page](FESQLResult Result)
		{
			if (auto G = Weak.Pin()) G->Receive(Keys,*Page,Result);
		});
	}

	void Receive(const TArray<FString>& Keys, const FPage& Page, const FESQLResult& Result)
	{
		Ticket = 0;
		TotalSteps += Result.Steps;
		auto Db = Session.Pin();
		if (!Db || !Db->IsOpen()) return;
		const bool Busy = Result.Status == EESQLStatus::Busy;
		const bool Split = Keys.Num() > 1 && (Result.Status == EESQLStatus::TooLarge ||
			Result.Status == EESQLStatus::TimedOut || Result.Status == EESQLStatus::TooManyRows);
		if (Busy || Split || (Result.IsSuccess() && Result.Revision < Required))
		{
			for (const FString& Key : Keys) if (Members.Contains(Key)) Dirty.Add(Key);
			if (Busy)
			{
				Retry = Db->OnUpdated().AddLambda([Weak = AsShared().ToWeakPtr()]
				{
					if (auto G = Weak.Pin())
					{
						if (auto Active = G->Session.Pin()) Active->OnUpdated().Remove(G->Retry);
						G->Retry.Reset();
						G->Flush();
					}
				});
				return;
			}
			if (Split) Limit = Keys.Num()/2;
			return Flush();
		}
		bDispatching = true;
		const FESGWatchAmounts Absent;
		for (const auto& Key : Keys)
		{
			const auto* Found = Page.Find(Key);
			const auto& Amounts = Found ? *Found : Absent;
			// Copy weak listeners. A callback may revoke a sibling, replace a
			// generation, cancel itself or add a viewer for this same owner.
			const auto* List = Members.Find(Key);
			if (!List) continue;
			TArray<FNode,TInlineAllocator<4>> Viewers;
			Viewers.Append(*List);
			for (const auto& Weak : Viewers)
			{
				if (Dirty.Contains(Key)) break;
				auto* Node = Weak.Get();
				if (!Node || Node->SharedReads.Get() != this || !Node->IsActive() || Node->Fields.IsEmpty()) continue;
				if (!Node->GetWorldContextObject()) { Node->CancelWork(); Node->FinishAction(); }
				else if (!Result.IsSuccess()) { Node->CancelWork(); Node->FailAction(Result.ToEFResult()); }
				else Node->PublishOwner(Amounts.Generation,Amounts.Values);
			}
		}
		bDispatching = false;
		Flush();
	}
};

UESGAttributeWatch* UESGAttributeWatch::WatchAttributes(UObject* WorldContextObject, const FString& Profile,
	const FString& Scope, const FString& Owner, int64 Generation, const TArray<FString>& ApprovedAttributes)
{
	auto* Node = NewObject<UESGAttributeWatch>();
	Node->InitAsyncAction(WorldContextObject);
	Node->ProfileId = Profile;
	Node->ScopeId = Scope;
	Node->OwnerId = Owner;
	Node->SetAttributeVisibility(Generation,ApprovedAttributes);
	return Node;
}

bool UESGAttributeWatch::SetAttributeVisibility(int64 Generation, const TArray<FString>& ApprovedAttributes)
{
	if (IsFinished()) return false;
	TSet<FString> Next;
	bool bValid = Generation > 0 && ApprovedAttributes.Num() <= 512;
	if (bValid)
	{
		for (const auto& Name : ApprovedAttributes)
		{
			if (!ESG::Id(Name)) { bValid = false; break; }
			Next.Add(Name);
		}
	}
	if (!bValid) Next.Reset();
	const bool bReplaced = Binding != Generation;
	if (bValid && !bReplaced && Next.Num() == Fields.Num() && Next.Includes(Fields)) return true;
	Binding = bValid ? Generation : 0;
	Fields = MoveTemp(Next);
	if (OwnerSession.IsValid())
	{
		// Drop old data synchronously, even when the SQL worker is busy. Never
		// replay values from an earlier authorization on a subsequent grant.
		TMap<FString,double> Kept;
		if (!bReplaced)
			for (const auto& Pair : Cached.Amounts)
				if (Fields.Contains(Pair.Key)) Kept.Add(Pair.Key,Pair.Value);
		if (const auto Group = SharedReads) Group->Refresh(this);
		else InvalidateSnapshot();
		if (Cached.Sequence && IsActive()) Deliver(MoveTemp(Kept));
	}
	return bValid;
}

void UESGAttributeWatch::ExecuteAction()
{
	if (!ESG::Id(OwnerId) || !Binding)
	{
		FailInvalidArgument(TEXT("A stable owner, positive generation and valid fields are required."));
		return;
	}
	StartScopeWatch();
}

bool UESGAttributeWatch::StartSharedWatch()
{
	const auto Db = OwnerSession.Pin();
	// Keep the direct, single-row query for profiles with a one-row result limit.
	if (!Db || Db->GetLimits().MaxRows == 1) return false;
	const auto Group = FESGAttributeReads::Find(Db.ToSharedRef(), ScopeId);
	if (!Group || Group->Count >= 4096)
	{
		CancelWork();
		FailInvalidArgument(TEXT("Track rule_scope and check the SQL watcher limit."));
		return true;
	}
	SharedReads = Group;
	Group->Members.FindOrAdd(OwnerId).Add(this);
	++Group->Count;
	Group->Refresh(this);
	return true;
}

FESQLStatement UESGAttributeWatch::Snapshot() const
{
	FESQLStatement Q;
	Q.Sql = FESGAttributeReads::Select(Q,{}) + TEXT(" AND o.owner=:owner");
	Q.Parameters.Add(TEXT("scope"),FESQLValue::Text(ScopeId));
	Q.Parameters.Add(TEXT("owner"),FESQLValue::Text(OwnerId));
	return Q;
}

void UESGAttributeWatch::Publish(const FESQLResult& Data)
{
	FESGWatchAmounts Amounts;
	if (!Fields.IsEmpty() && !Data.Rows.IsEmpty())
	{
		Amounts.DecodeColumns(Data.Rows[0],{});
	}
	PublishOwner(Amounts.Generation,Amounts.Values);
}

void UESGAttributeWatch::PublishOwner(int64 Generation, const TMap<FString,double>& Available)
{
	if (Generation < 0)
	{
		CancelWork();
		FailInvalidArgument(TEXT("Incompatible attribute record."));
		return;
	}
	TMap<FString,double> Values;
	if (Generation > 0 && Generation == Binding)
	{
		if (Cached.Sequence)
		{
			int32 Found = 0;
			bool Same = true;
			for (const auto& Key : Fields)
				if (const double* Amount = Available.Find(Key))
				{
					const double* Previous = Cached.Amounts.Find(Key);
					if (!Previous || *Previous != *Amount) { Same = false; break; }
					++Found;
				}
			if (Same && Found == Cached.Amounts.Num()) return;
		}
		for (const auto& Key : Fields)
			if (const double* Amount = Available.Find(Key)) Values.Add(Key,*Amount);
	}
	Deliver(MoveTemp(Values));
}

void UESGAttributeWatch::Deliver(TMap<FString,double> Values)
{
	if (Cached.Sequence && Cached.Amounts.OrderIndependentCompareEqual(Values)) return;
	Cached.Amounts = MoveTemp(Values);
	++Cached.Sequence;
	const auto Sent = Cached;
	OnNativeSnapshot.Broadcast(Sent);
	if (IsActive() && Sent.Sequence == Cached.Sequence)
		OnSnapshot.Broadcast(Sent,FEFResult::Success(GetResultSource()));
}

bool UESGAttributeWatch::ReadAmount(const FString& Attribute, double& Amount) const
{
	const double* Value = Cached.Amounts.Find(Attribute);
	Amount = Value ? *Value : 0;
	return Value != nullptr;
}

int64 UESGAttributeWatch::GetSharedReadSteps() const
{
	return SharedReads ? SharedReads->TotalSteps : 0;
}

void UESGAttributeWatch::CancelWork()
{
	if (const auto Group = MoveTemp(SharedReads)) Group->Detach(this);
	Cached = {};
	Fields.Reset();
	Super::CancelWork();
}

void UESGAttributeWatch::BroadcastFailure(const FEFResult& Result)
{
	OnFailure.Broadcast(Cached,Result);
}
