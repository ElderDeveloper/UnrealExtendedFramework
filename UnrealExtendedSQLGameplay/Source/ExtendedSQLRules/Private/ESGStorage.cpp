// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGStorage.h"
#include "Tasks/Pipe.h"

namespace ESG::Storage
{
	static TUniquePtr<UE::Tasks::FPipe> Cleaner;
	void StartCleaner() { Cleaner = MakeUnique<UE::Tasks::FPipe>(TEXT("ESG_OldRows")); }
	void StopCleaner()
	{
		if (Cleaner) Cleaner->WaitUntilEmpty();
		Cleaner.Reset();
	}
	TSharedRef<FScope> NewScope()
	{
		return TSharedRef<FScope>(new FScope,[](FScope* Old)
		{
			if (!IsInGameThread() || !Cleaner || Old->Rows < 64) delete Old;
			else Cleaner->Launch(UE_SOURCE_LOCATION,[Old] { delete Old; },UE::Tasks::ETaskPriority::BackgroundNormal);
		});
	}

	// Branch numbers in SnapshotSql. ESGEvidence joins its receipts as number 6.
	enum class EKind : uint8 { Receipt, Scope, Header, Fact, Event, Record, Evidence, Owner, Value, Source, Count };
	struct FKey
	{
		EKind Kind;
		FString Module, Family, Entity;
	};
	// In a field row the extra integer is an optional payment balance. In an
	// owner row it is the generation. No SQL null gets converted to numeric zero.
	struct FNumbers
	{
		int64 Extra = MIN_int64;
		double Amount = 0, Rounded = 0;
		TOptional<double> Share;
		bool operator==(const FNumbers&) const = default;
	};
	struct FCell
	{
		FString Body;
		int64 Number = 0;
		FNumbers Numbers;
	};

	FString SnapshotSql(bool bReceipt, bool bRows)
	{
		// Read every relation at the same revision. A duplicate request touches no state
		// after the indexed receipt lookup, even if its old module is no longer loaded.
		FString Sql;
		if (bReceipt)
		{
			Sql = TEXT("WITH prior AS (SELECT input,outcome FROM rule_receipt WHERE scope=:scope AND issuer=:issuer AND request=:request) ")
				TEXT("SELECT 0 AS kind,input AS name,'' AS family,'' AS entity,outcome AS body,0 AS rev,0 AS stamp,NULL AS amount,NULL AS rounded,NULL AS share FROM prior UNION ALL ");
		}
		const FString Where = bReceipt ? TEXT(" WHERE scope=:scope AND NOT EXISTS(SELECT 1 FROM prior)") : TEXT(" WHERE scope=:scope");
		Sql += TEXT("SELECT 1 AS kind,'' AS name,'' AS family,'' AS entity,'' AS body,revision AS rev,clock_ms AS stamp,NULL AS amount,NULL AS rounded,NULL AS share FROM rule_scope") + Where;
		if (!bRows) return Sql;
		return Sql +
			TEXT(" UNION ALL SELECT 2,module,'','',body,version,0,NULL,NULL,NULL FROM rule_state") + Where +
			TEXT(" UNION ALL SELECT 3,'rules',owner,fact,'',amount,0,NULL,NULL,NULL FROM rule_fact") + Where +
			TEXT(" UNION ALL SELECT 4,'rules',event,CAST(seq AS TEXT),payload,clock_ms,0,NULL,NULL,NULL FROM rule_event") + Where +
			TEXT(" UNION ALL SELECT 5,module,family,entity,body,0,0,NULL,NULL,NULL FROM rule_record") + Where +
			TEXT(" UNION ALL SELECT 7,'attributes',owner,'',body,changes,generation,NULL,NULL,NULL FROM attribute_owner") + Where +
			TEXT(" UNION ALL SELECT 8,'attributes',owner,field,body,changes,units,amount,rounded,share FROM attribute_value") + Where +
			TEXT(" UNION ALL SELECT 9,'attributes',owner,provider||'/'||source,body,sequence,0,NULL,NULL,NULL FROM attribute_source") + Where;
	}

	// Walk both arms and computed bounds. Unknown providers may depend on any module,
	// so even one opaque question requires the complete snapshot.
	static bool CollectFacts(const FJsonObject& Node, const FString& Issuer, FJsonObject& Keys, int32& Budget)
	{
		if (--Budget < 0) return false;
		// The members of a group are rows of their own.
		if (Node.HasField(TEXT("each"))) return false;
		if (Node.HasField(TEXT("ask")))
		{
			const FString Op = Str(Node,TEXT("ask"));
			if (Op == TEXT("rule_read") || Op == TEXT("rule_fact"))
			{
				const FString Owner = Str(Node,TEXT("owner"),Issuer);
				const FString Key = Str(Node,TEXT("key"),Str(Node,TEXT("fact")));
				if (!Id(Owner) || !Id(Key)) return false;
				Ensure(Keys,Owner).SetBoolField(Key,true);
			}
			else if (Op != TEXT("rule_now") && Op != TEXT("rule_world")) return false;
		}
		for (const auto& Pair : Node.Values)
		{
			const auto& Value = Pair.Value;
			if (Value->Type == EJson::Object && !CollectFacts(*Value->AsObject(),Issuer,Keys,Budget)) return false;
			if (Value->Type == EJson::Array)
			{
				for (const auto& Entry : Value->AsArray())
				{
					if (Entry->Type == EJson::Array) return false;
					if (Entry->Type == EJson::Object && !CollectFacts(*Entry->AsObject(),Issuer,Keys,Budget)) return false;
				}
			}
		}
		return true;
	}

	FESQLStatement WatchQuery(const FString& Scope, const FString& Issuer, const FJsonObject& Predicate, bool* bPartial)
	{
		FESQLStatement Query;
		if (bPartial) *bPartial = true;
		Query.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
		int32 Budget = 128;
		FJsonObject Keys;
		if (!CollectFacts(Predicate,Issuer,Keys,Budget))
		{
			if (bPartial) *bPartial = false;
			Query.Sql = SnapshotSql(false, false);
			return Query;
		}
		// This partial image is read-only. Do not return history counters without the
		// corresponding events. Use the stored header version to reject old saves.
		Query.Sql = TEXT("SELECT 1 AS kind,'' AS name,'' AS family,'' AS entity,'' AS body,revision AS rev,clock_ms AS stamp,NULL AS amount,NULL AS rounded,NULL AS share FROM rule_scope WHERE scope=:scope");
		if (Keys.Values.Num())
		{
			Query.Sql += TEXT(" UNION ALL SELECT 2,'rules','','','{\"fact_types\":{},\"fact_versions\":{},\"facts\":{}}',version,0,NULL,NULL,NULL FROM rule_state WHERE scope=:scope AND module='rules'")
				// A declared fact answers with its default, so its type belongs to the question.
				TEXT(" UNION ALL SELECT 5,'rules',family,entity,body,0,0,NULL,NULL,NULL FROM rule_record WHERE scope=:scope AND module='rules' AND ")
				TEXT("((family='fact_types' AND entity IN (SELECT k.key FROM json_each(:keys) o,json_each(o.value) k)) OR (family='fact_versions' AND entity IN (SELECT key FROM json_each(:keys))))")
				TEXT(" UNION ALL SELECT 3,'rules',f.owner,f.fact,'',f.amount,0,NULL,NULL,NULL FROM json_each(:keys) AS o")
				TEXT(" CROSS JOIN json_each(o.value) AS k CROSS JOIN rule_fact AS f")
				TEXT(" WHERE f.scope=:scope AND f.owner=o.key AND f.fact=k.key");
			Query.Parameters.Add(TEXT("keys"),FESQLValue::Text(Json(Keys)));
		}
		return Query;
	}

	static bool ValidEvent(const FKey& Key, const FJsonObject& Event, int64 Clock)
	{
		return Id(Key.Family) && Clock >= 0 && Int(Event,TEXT("at"),-1) == Clock &&
			Str(Event,TEXT("event")).Equals(Key.Family) && Int(Event,TEXT("seq")) > 0 &&
			LexToString(Int(Event,TEXT("seq"))).Equals(Key.Entity);
	}


	// The worker charges one byte per SQL null, eight per number, in all ten columns.
	static int32 ScalarBytes(EKind Kind, const FNumbers& N)
	{
		if (Kind != EKind::Value) return 27;
		return 34 + (N.Extra != MIN_int64 ? 7 : 0) + (N.Share.IsSet() ? 7 : 0);
	}

	static int64 RowBytes(const FKey& Key, int32 BodyBytes, const FNumbers& N)
	{
		int64 Bytes = ScalarBytes(Key.Kind,N) + FMath::Max(BodyBytes,1);
		for (const FString* Cell : {&Key.Module,&Key.Family,&Key.Entity}) Bytes += FMath::Max(FTCHARToUTF8(**Cell).Length(),1);
		return Bytes;
	}

	static bool SourceKey(const FString& Key, FString& Provider, FString& Source)
	{
		return Key.Split(TEXT("/"),&Provider,&Source) && Id(Provider) && Id(Source);
	}

	static bool Positive(int64 Number)
	{
		return Number > 0 && Number <= 9007199254740991LL;
	}

	static bool ReadNumbers(const FKey& Key, const TArray<FESQLValue>& Row, FNumbers& N)
	{
		if (Key.Module != TEXT("attributes") || !Id(Key.Family) || !Positive(Row[5].IntegerValue)) return false;
		if (Key.Kind == EKind::Owner)
		{
			N.Extra = Row[6].IntegerValue;
			return Key.Entity.IsEmpty() && Positive(N.Extra);
		}
		if (Key.Kind == EKind::Source)
		{
			FString Provider, Source;
			return SourceKey(Key.Entity,Provider,Source);
		}
		if (!Id(Key.Entity) || Row[7].Type!=EESQLType::Real || Row[8].Type!=EESQLType::Real) return false;
		N.Amount = Row[7].RealValue;
		N.Rounded = Row[8].RealValue;
		if (!FMath::IsFinite(N.Amount) || !FMath::IsFinite(N.Rounded)) return false;
		if (Row[6].Type!=EESQLType::Null)
		{
			N.Extra = Row[6].IntegerValue;
			if (Row[6].Type!=EESQLType::Integer || N.Extra < -9007199254740991LL || N.Extra > 9007199254740991LL) return false;
		}
		if (Row[9].Type!=EESQLType::Null)
		{
			if (Row[9].Type!=EESQLType::Real || !FMath::IsFinite(Row[9].RealValue)) return false;
			N.Share = Row[9].RealValue;
		}
		return true;
	}

	static bool Attach(FJsonObject& Module, const FKey& Key, const TSharedPtr<FJsonObject>& Body, int64 Number, const FNumbers& N)
	{
		if (!Obj(Module,TEXT("owners"))) return false;
		auto& Owners = Ensure(Module,TEXT("owners"));
		if (Key.Kind==EKind::Owner)
		{
			const auto* Fields = Obj(*Body,TEXT("attributes"));
			const auto* Sources = Obj(*Body,TEXT("sources"));
			if (Owners.HasField(Key.Family) || Body->HasField(TEXT("generation")) || Body->HasField(TEXT("changes")) ||
				!Fields || !Fields->Values.IsEmpty() || (Body->HasField(TEXT("sources")) && (!Sources || !Sources->Values.IsEmpty()))) return false;
			Body->SetNumberField(TEXT("generation"),N.Extra);
			Body->SetNumberField(TEXT("changes"),Number);
			Owners.SetObjectField(Key.Family,Body);
			return true;
		}
		if (!Obj(Owners,Key.Family)) return false;
		auto& Owner = Ensure(Owners,Key.Family);
		if (Key.Kind==EKind::Source)
		{
			if (!Obj(Owner,TEXT("sources")) || Body->HasField(TEXT("sequence"))) return false;
			Body->SetNumberField(TEXT("sequence"),Number);
			Ensure(Owner,TEXT("sources")).SetObjectField(Key.Entity,Body);
			return true;
		}
		if (Owner.HasField(TEXT("quarantine"))) return false;
		for (const TCHAR* Column : {TEXT("changes"),TEXT("amount"),TEXT("rounded"),TEXT("units"),TEXT("share")})
			if (Body->HasField(Column)) return false;
		Body->SetNumberField(TEXT("changes"),Number);
		Body->SetNumberField(TEXT("amount"),N.Amount);
		Body->SetNumberField(TEXT("rounded"),N.Rounded);
		if (N.Extra!=MIN_int64) Body->SetNumberField(TEXT("units"),N.Extra);
		if (N.Share.IsSet()) Body->SetNumberField(TEXT("share"),N.Share.GetValue());
		Ensure(Owner,TEXT("attributes")).SetObjectField(Key.Entity,Body);
		return true;
	}

	static bool AttachRow(FJsonObject& Root, const FKey& Key, const FString& Body, int64 Number, const FNumbers& N)
	{
		if (Key.Kind==EKind::Record && Key.Module==TEXT("attributes") && Key.Family==TEXT("owners")) return false;
		TSharedPtr<FJsonObject> Value;
		if (Key.Kind != EKind::Fact && !ESG::Decode(Body, Value)) return false;
		if (Key.Kind == EKind::Header)
		{
			if (Number < OldestLayout || Number > NewestLayout || Root.HasField(Key.Module)) return false;
			for (const auto& Field : Value->Values)
				if (Field.Value->Type == EJson::Object && Field.Value->AsObject()->Values.Num()) return false;
			Root.SetObjectField(Key.Module, Value);
			return true;
		}
		if (!Root.HasTypedField<EJson::Object>(Key.Module)) return false;
		auto& Module = Ensure(Root,Key.Module);
		if (Key.Kind>=EKind::Owner) return Attach(Module,Key,Value,Number,N);
		if (Key.Kind == EKind::Fact)
		{
			if (!Id(Key.Family) || !Id(Key.Entity) || Number < -9007199254740991LL || Number > 9007199254740991LL ||
				!Obj(Module,TEXT("facts"))) return false;
			Ensure(Ensure(Module,TEXT("facts")),Key.Family).SetNumberField(Key.Entity,Number);
			return true;
		}
		if (Key.Kind == EKind::Event)
		{
			if (!ValidEvent(Key,*Value,Number) || !Obj(Module,TEXT("history"))) return false;
			Ensure(Module,TEXT("history")).SetObjectField(Key.Entity,Value);
			return true;
		}
		if (!Obj(Module,Key.Family) || !Value->HasField(TEXT("v")) || Value->Values.Num()!=1 ||
			(Key.Module == TEXT("rules") && (Key.Family == TEXT("facts") || Key.Family == TEXT("history")))) return false;
		auto& Family = Ensure(Module,Key.Family);
		if (Family.HasField(Key.Entity)) return false;
		Family.SetField(Key.Entity,Value->TryGetField(TEXT("v")));
		return true;
	}

	static bool CompleteHistory(const FJsonObject& Root)
	{
		const auto* Rules = Obj(Root,TEXT("rules"));
		if (!Rules) return true;
		const auto* History = Obj(*Rules,TEXT("history"));
		const int64 Seq = Int(*Rules,TEXT("seq")), Trimmed = Int(*Rules,TEXT("trimmed"),FMath::Max<int64>(0,Seq-512));
		if ((Rules->HasField(TEXT("seq")) && Int(*Rules,TEXT("seq"),-1) < 0) ||
			(Rules->HasField(TEXT("trimmed")) && Int(*Rules,TEXT("trimmed"),-1) < 0)) return false;
		if (Trimmed < 0 || Seq < Trimmed || Seq-Trimmed != (History ? History->Values.Num() : 0) || Seq-Trimmed > 4096) return false;
		for (int64 N=Trimmed+1; N<=Seq; ++N) if (!History->HasField(LexToString(N))) return false;
		return true;
	}

	FScopePtr DecodeScope(const FESQLResult& Read, FString* Problem)
	{
		auto Bad = [&](const FString& Where) { if (Problem) *Problem = Where; return FScopePtr(); };
		auto Scope = NewScope();
		auto Root = MakeShared<FJsonObject>();
		Scope->Rows = 1;
		Scope->Bytes = 31;
		bool bFound = false;
		// SQL does not guarantee UNION ALL branch order. Load headers before checking
		// and attaching children, without charging a sort to the worker query.
		for (int32 Pass=0; Pass<3; ++Pass)
			for (const auto& Row : Read.Rows)
			{
				if (Row.Num() != 10 || Row[0].IntegerValue < 1 || Row[0].IntegerValue >= int64(EKind::Count)) return Bad(TEXT("unknown record kind"));
				const EKind Kind = EKind(Row[0].IntegerValue);
				if (Kind==EKind::Evidence) continue;
				if (Pass != (Kind==EKind::Header ? 0 : Kind==EKind::Value || Kind==EKind::Source ? 2 : 1)) continue;
				const int64 Number = Row[5].IntegerValue;
				if (Kind == EKind::Scope)
				{
					if (bFound || Number < 0 || Number >= 9007199254740991LL || Row[6].IntegerValue < 0) return Bad(TEXT("revision or clock"));
					Scope->Revision = Number;
					Scope->Clock = Row[6].IntegerValue;
					bFound = true;
					continue;
				}
				const FKey Key{Kind,Row[1].TextValue,Row[2].TextValue,Row[3].TextValue};
				if (Kind == EKind::Header)
				{
					if (Number > NewestLayout) return Bad(Key.Module + TEXT(", saved by a later version"));
					Scope->Layout = FMath::Min(Scope->Layout,int32(Number));
				}
				FNumbers N;
				if (!Id(Key.Module) || (Kind>=EKind::Owner && !ReadNumbers(Key,Row,N)) ||
					!AttachRow(*Root,Key,Row[4].TextValue,Number,N))
					return Bad(Key.Module + (Key.Family.IsEmpty() ? FString() : TEXT("/") + Key.Family) + (Key.Entity.IsEmpty() ? FString() : TEXT("/") + Key.Entity));
				++Scope->Rows;
				Scope->Bytes += RowBytes(Key,FTCHARToUTF8(*Row[4].TextValue).Length(),N);
			}
		if (!Scope->Revision && Scope->Rows > 1) return Bad(TEXT("records without a revision"));
		if (!CompleteHistory(*Root)) return Bad(TEXT("rules/history"));
		SealRoot(*Root);
		Scope->Root = Root;
		return Scope;
	}

	// Build set-based writes in bounded groups. Values always remain bound parameters.
	// Table names and column sets are owned here and never read from an incoming plan.
	struct FChangeSet
	{
		using FRow = TArray<FESQLValue>;
		TArray<FRow> Put, Remove;
		void Append(FESQLCommand& Batch, const FString& Scope, const FString& Table, const FString& Keys,
			const FString& Values, const FString& Update) const
		{
			for (bool bDelete : {true,false})
			{
				const auto& Rows = bDelete ? Remove : Put;
				for (int32 Start=0; Start<Rows.Num(); Start+=96)
				{
					auto& Write = Batch.Statements.AddDefaulted_GetRef();
					Write.ExpectedChanges = FMath::Min(Rows.Num()-Start,96);
					Write.RefusalReason = TEXT("revision_conflict");
					Write.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
					FString Tuples;
					for (int32 I=0; I<Write.ExpectedChanges; ++I)
					{
						if (I) Tuples += TEXT(",");
						Tuples += TEXT("(:scope");
						for (const auto& Cell : Rows[Start+I])
						{
							const FString Name = TEXT("p") + LexToString(Write.Parameters.Num());
							Write.Parameters.Add(Name,Cell);
							Tuples += TEXT(",:") + Name;
						}
						Tuples += TEXT(")");
					}
					Write.Sql = bDelete ?
						TEXT("DELETE FROM ") + Table + TEXT(" WHERE (scope,") + Keys + TEXT(") IN (VALUES ") + Tuples + TEXT(")") :
						TEXT("INSERT INTO ") + Table + TEXT("(scope,") + Keys + TEXT(",") + Values + TEXT(") VALUES ") + Tuples +
							TEXT(" ON CONFLICT(scope,") + Keys + TEXT(") DO UPDATE SET ") + Update;
				}
			}
		}
	};

	static FChangeSet::FRow MakeKey(const FKey& Key)
	{
		using V = FESQLValue;
		switch (Key.Kind)
		{
		case EKind::Header: return {V::Text(Key.Module)};
		case EKind::Owner: return {V::Text(Key.Family)};
		case EKind::Source:
		{
			FString Provider, Source;
			SourceKey(Key.Entity,Provider,Source);
			return {V::Text(Key.Family),V::Text(Provider),V::Text(Source)};
		}
		case EKind::Value:
		case EKind::Fact: return {V::Text(Key.Family), V::Text(Key.Entity)};
		case EKind::Event: return {V::Integer(FCString::Atoi64(*Key.Entity))};
		default: return {V::Text(Key.Module), V::Text(Key.Family), V::Text(Key.Entity)};
		}
	}

	// The rows of a scope are compared pair by pair, but only below a node that a plan replaced.
	// Shared nodes are immutable, so the same object is the same content.
	struct FDifference
	{
		const FESQLLimits& Limits;
		FChangeSet Changes[int32(EKind::Count)];
		int64 Bytes;
		int32 Rows;
		const int32 Layout;
		FString Error;
		/** Holders without a single fact. Storage has no row for them, so the scope drops them too. */
		TArray<FString> Empty;

		FDifference(const FScope& Before, const FESQLLimits& InLimits) : Limits(InLimits), Bytes(Before.Bytes), Rows(Before.Rows), Layout(Before.Layout) {}

		bool Fail(const TCHAR* Reason) { if (Error.IsEmpty()) Error = Reason; return false; }

		bool Stage(const FKey& Key, const TOptional<FCell>& Old, const TOptional<FCell>& New)
		{
			if (Old)
			{
				--Rows;
				Bytes -= RowBytes(Key,FTCHARToUTF8(*Old->Body).Length(),Old->Numbers);
			}
			auto& Set = Changes[int32(Key.Kind)];
			if (!New)
			{
				if (Old) Set.Remove.Add(MakeKey(Key));
				return true;
			}
			const int32 Size = FTCHARToUTF8(*New->Body).Length();
			++Rows;
			Bytes += RowBytes(Key,Size,New->Numbers);
			if (Old && Old->Number == New->Number && Old->Numbers == New->Numbers && New->Body.Equals(Old->Body,ESearchCase::CaseSensitive)) return true;
			for (const FString* Cell : {&Key.Module,&Key.Family,&Key.Entity,&New->Body})
				if (Cell->Len()!=FCString::Strlen(**Cell) || FTCHARToUTF8(**Cell).Length() > Limits.MaxValueBytes) return Fail(TEXT("scope_too_large"));
			if (!SafeDepth(New->Body)) return Fail(TEXT("scope_too_large"));
			auto Row = MakeKey(Key);
			if (Key.Kind == EKind::Event) Row.Add(FESQLValue::Text(Key.Family));
			if (Key.Kind != EKind::Record) Row.Add(FESQLValue::Integer(New->Number));
			if (Key.Kind == EKind::Owner) Row.Add(FESQLValue::Integer(New->Numbers.Extra));
			if (Key.Kind == EKind::Value)
			{
				const auto& N = New->Numbers;
				Row.Add(FESQLValue::Real(N.Amount));
				Row.Add(FESQLValue::Real(N.Rounded));
				Row.Add(N.Extra!=MIN_int64 ? FESQLValue::Integer(N.Extra) : FESQLValue::Null());
				Row.Add(N.Share.IsSet() ? FESQLValue::Real(N.Share.GetValue()) : FESQLValue::Null());
			}
			if (Key.Kind != EKind::Fact) Row.Add(FESQLValue::Text(New->Body));
			Set.Put.Add(MoveTemp(Row));
			return true;
		}

		static const FJsonValue* Slot(const FJsonObject* Rows, const FString& Key)
		{
			const auto* Found = Rows ? Rows->Values.Find(*Key) : nullptr;
			return Found ? Found->Get() : nullptr;
		}
		static const FJsonObject* Node(const FJsonValue* Value)
		{
			return Value && Value->Type == EJson::Object ? Value->AsObject().Get() : nullptr;
		}
		static bool Same(const FJsonValue* A, const FJsonValue* B)
		{
			return A == B || (Node(A) && Node(A) == Node(B));
		}

		/** Visit every key of both maps whose content may differ. */
		static bool Pairs(const FJsonObject* Old, const FJsonObject* New,
			TFunctionRef<bool(const FString&,const FJsonValue*,const FJsonValue*)> Visit)
		{
			if (Old == New) return true;
			if (New)
				for (const auto& Pair : New->Values)
				{
					const auto* Before = Slot(Old,FString(*Pair.Key));
					if (!Same(Before,Pair.Value.Get()) && !Visit(FString(*Pair.Key),Before,Pair.Value.Get())) return false;
				}
			if (Old)
				for (const auto& Pair : Old->Values)
					if (!Slot(New,FString(*Pair.Key)) && !Visit(FString(*Pair.Key),Pair.Value.Get(),nullptr)) return false;
			return true;
		}

		static FString Without(const FJsonObject& Row, std::initializer_list<const TCHAR*> Columns, std::initializer_list<const TCHAR*> Emptied = {})
		{
			FJsonObject Body;
			Body.Values = Row.Values;
			for (const TCHAR* Column : Columns) Body.RemoveField(Column);
			for (const TCHAR* Map : Emptied)
				if (Body.HasField(Map)) Body.SetObjectField(Map,MakeShared<FJsonObject>());
			return Json(Body);
		}

		// Extracted numbers never remain in a JSON body.
		TOptional<FCell> OwnerCell(const FJsonObject* Row)
		{
			if (!Row) return {};
			FCell Cell;
			Cell.Number = Int(*Row,TEXT("changes"));
			Cell.Numbers.Extra = Int(*Row,TEXT("generation"));
			Cell.Body = Without(*Row,{TEXT("changes"),TEXT("generation")},{TEXT("attributes"),TEXT("sources")});
			return Cell;
		}
		TOptional<FCell> ValueCell(const FJsonObject* Row)
		{
			if (!Row) return {};
			FCell Cell;
			Cell.Number = Int(*Row,TEXT("changes"));
			Cell.Numbers.Amount = Num(*Row,TEXT("amount"),1.e101);
			Cell.Numbers.Rounded = Num(*Row,TEXT("rounded"),1.e101);
			if (Row->HasField(TEXT("units"))) Cell.Numbers.Extra = Int(*Row,TEXT("units"),MIN_int64);
			if (Row->HasField(TEXT("share"))) Cell.Numbers.Share = Num(*Row,TEXT("share"),-1.);
			Cell.Body = Without(*Row,{TEXT("changes"),TEXT("amount"),TEXT("rounded"),TEXT("units"),TEXT("share")});
			return Cell;
		}
		TOptional<FCell> SourceCell(const FJsonObject* Row)
		{
			if (!Row) return {};
			FCell Cell;
			Cell.Number = Int(*Row,TEXT("sequence"));
			Cell.Body = Without(*Row,{TEXT("sequence")});
			return Cell;
		}

		bool Owner(const FString& Name, const FJsonObject* Old, const FJsonObject* New)
		{
			static const FString Module(TEXT("attributes"));
			if (New)
			{
				const auto* Fields = Obj(*New,TEXT("attributes"));
				if (!Id(Name) || !Positive(Int(*New,TEXT("changes"))) || !Positive(Int(*New,TEXT("generation"))) || !Fields ||
					(New->HasField(TEXT("sources")) && !Obj(*New,TEXT("sources"))) ||
					(New->HasField(TEXT("quarantine")) && !Fields->Values.IsEmpty())) return Fail(TEXT("invalid_owner"));
			}
			if (!Stage({EKind::Owner,Module,Name,{}},OwnerCell(Old),OwnerCell(New))) return false;
			const bool bFields = Pairs(Old ? Obj(*Old,TEXT("attributes")) : nullptr,New ? Obj(*New,TEXT("attributes")) : nullptr,
				[&](const FString& Key, const FJsonValue* A, const FJsonValue* B)
			{
				const auto* Field = Node(B);
				if (B)
				{
					if (!Id(Key) || !Field || !Positive(Int(*Field,TEXT("changes")))) return Fail(TEXT("invalid_attribute"));
					if (FMath::Abs(Num(*Field,TEXT("amount"),1.e101))>1.e100 || FMath::Abs(Num(*Field,TEXT("rounded"),1.e101))>1.e100) return Fail(TEXT("invalid_magnitude"));
					if (Field->HasField(TEXT("units")) && Int(*Field,TEXT("units"),MIN_int64)==MIN_int64) return Fail(TEXT("invalid_balance"));
					const double Share = Num(*Field,TEXT("share"),Field->HasField(TEXT("share")) ? -1. : 0.);
					if (Share<0 || Share>1) return Fail(TEXT("invalid_bounds"));
				}
				return Stage({EKind::Value,Module,Name,Key},ValueCell(Node(A)),ValueCell(Field));
			});
			return bFields && Pairs(Old ? Obj(*Old,TEXT("sources")) : nullptr,New ? Obj(*New,TEXT("sources")) : nullptr,
				[&](const FString& Key, const FJsonValue* A, const FJsonValue* B)
			{
				FString Provider, Source;
				if (B && (!Node(B) || !SourceKey(Key,Provider,Source) || !Positive(Int(*Node(B),TEXT("sequence"))))) return Fail(TEXT("invalid_source"));
				return Stage({EKind::Source,Module,Name,Key},SourceCell(Node(A)),SourceCell(Node(B)));
			});
		}

		bool Facts(const FString& Name, const FJsonObject* Old, const FJsonObject* New)
		{
			if (New && !Id(Name)) return Fail(TEXT("invalid_fact"));
			if (New && New->Values.IsEmpty()) Empty.Add(Name);
			auto Cell = [](const FJsonObject* Row, const FString& Key, const FJsonValue* Value) -> TOptional<FCell>
			{
				if (!Value) return {};
				FCell Result;
				Result.Number = Int(*Row,Key,MIN_int64);
				return Result;
			};
			return Pairs(Old,New,[&](const FString& Key, const FJsonValue* A, const FJsonValue* B)
			{
				if (B && (!Id(Key) || Int(*New,Key,MIN_int64)==MIN_int64)) return Fail(TEXT("invalid_fact"));
				return Stage({EKind::Fact,TEXT("rules"),Name,Key},Cell(Old,Key,A),Cell(New,Key,B));
			});
		}

		bool Event(const FString& Entry, const FJsonObject* Old, const FJsonObject* New)
		{
			const auto& Row = New ? *New : *Old;
			const FKey Key{EKind::Event,TEXT("rules"),Str(Row,TEXT("event")),Entry};
			if (New && !ValidEvent(Key,Row,Int(Row,TEXT("at"),-1))) return Fail(TEXT("invalid_event"));
			auto Cell = [](const FJsonObject* E) -> TOptional<FCell>
			{
				if (!E) return {};
				return FCell{Json(*E),Int(*E,TEXT("at"),-1)};
			};
			return Stage(Key,Cell(Old),Cell(New));
		}

		static TOptional<FCell> RecordCell(const FJsonValue* Value, const TSharedPtr<FJsonValue>& Held)
		{
			if (!Value) return {};
			FJsonObject Encoded;
			Encoded.SetField(TEXT("v"),Held);
			return FCell{Json(Encoded)};
		}

		bool Family(const FString& Module, const FString& Name, const FJsonObject* Old, const FJsonObject* New)
		{
			const bool bRules = Module == TEXT("rules");
			return Pairs(Old,New,[&](const FString& Key, const FJsonValue* A, const FJsonValue* B)
			{
				if (bRules && Name == TEXT("facts"))
					return B && !Node(B) ? Fail(TEXT("invalid_fact")) : Facts(Key,Node(A),Node(B));
				if (bRules && Name == TEXT("history"))
					return B && !Node(B) ? Fail(TEXT("invalid_event")) : Event(Key,Node(A),Node(B));
				if (Name == TEXT("owners") && Module == TEXT("attributes"))
					return B && !Node(B) ? Fail(TEXT("invalid_owner")) : Owner(Key,Node(A),Node(B));
				return Stage({EKind::Record,Module,Name,Key},RecordCell(A,A ? Old->Values.FindChecked(*Key) : nullptr),
					RecordCell(B,B ? New->Values.FindChecked(*Key) : nullptr));
			});
		}

		static TOptional<FCell> HeaderCell(const FJsonObject* Module, int32 Number)
		{
			if (!Module) return {};
			FJsonObject Header;
			for (const auto& Field : Module->Values)
			{
				if (Field.Value->Type == EJson::Object) Header.SetObjectField(Field.Key,MakeShared<FJsonObject>());
				else Header.SetField(Field.Key,Field.Value);
			}
			return FCell{Json(Header),Number};
		}

		bool Module(const FString& Name, const FJsonValue* A, const FJsonValue* B)
		{
			const auto* Old = Node(A);
			const auto* New = Node(B);
			if (B && (!New || !Id(Name))) return Fail(TEXT("invalid_module"));
			return Stage({EKind::Header,Name,{},{}},HeaderCell(Old,Layout),HeaderCell(New,NewestLayout)) &&
				Pairs(Old,New,[&](const FString& Key, const FJsonValue* C, const FJsonValue* D)
			{
				return Family(Name,Key,Node(C),Node(D));
			});
		}
	};

	FString Difference(const FScope& Before, const FString& Scope, const TSharedRef<FJsonObject>& Root, int64 Clock,
		const FESQLLimits& Limits, FESQLCommand& Batch, FScopePtr& Next)
	{
		FDifference D(Before,Limits);
		if (!FDifference::Pairs(&*Before.Root,&*Root,[&](const FString& Name, const FJsonValue* A, const FJsonValue* B)
			{ return D.Module(Name,A,B); })) return D.Error;
		// Modules that this plan left alone get the new number too. One of them alone would not stop an earlier build
		// from changing the others.
		if (Before.Layout < NewestLayout)
			for (const auto& Pair : Root->Values)
			{
				const auto* Kept = Pair.Value.Get();
				if (!FDifference::Same(FDifference::Slot(&*Before.Root,FString(*Pair.Key)),Kept)) continue;
				const auto* Module = FDifference::Node(Kept);
				if (!D.Stage({EKind::Header,FString(*Pair.Key),{},{}},FDifference::HeaderCell(Module,Before.Layout),FDifference::HeaderCell(Module,NewestLayout))) return D.Error;
			}
		// Whatever makes a full scope smaller passes, also while it is still above the limit.
		if ((D.Bytes > Limits.MaxResultBytes && D.Bytes > Before.Bytes) || (D.Rows > Limits.MaxRows && D.Rows > Before.Rows)) return TEXT("scope_too_large");
		auto Append = [&](EKind Kind, const TCHAR* Table, const TCHAR* Keys, const TCHAR* Values, const TCHAR* Update)
		{
			D.Changes[int32(Kind)].Append(Batch,Scope,Table,Keys,Values,Update);
		};
		Append(EKind::Header,TEXT("rule_state"),TEXT("module"),TEXT("version,body"),TEXT("version=excluded.version,body=excluded.body WHERE version<=excluded.version"));
		Append(EKind::Fact,TEXT("rule_fact"),TEXT("owner,fact"),TEXT("amount"),TEXT("amount=excluded.amount"));
		Append(EKind::Record,TEXT("rule_record"),TEXT("module,family,entity"),TEXT("body"),TEXT("body=excluded.body"));
		Append(EKind::Owner,TEXT("attribute_owner"),TEXT("owner"),TEXT("changes,generation,body"),
			TEXT("changes=excluded.changes,generation=excluded.generation,body=excluded.body"));
		Append(EKind::Value,TEXT("attribute_value"),TEXT("owner,field"),TEXT("changes,amount,rounded,units,share,body"),
			TEXT("changes=excluded.changes,amount=excluded.amount,rounded=excluded.rounded,units=excluded.units,share=excluded.share,body=excluded.body"));
		Append(EKind::Source,TEXT("attribute_source"),TEXT("owner,provider,source"),TEXT("sequence,body"),
			TEXT("sequence=excluded.sequence,body=excluded.body"));
		Append(EKind::Event,TEXT("rule_event"),TEXT("seq"),TEXT("event,clock_ms,payload"),
			TEXT("event=excluded.event,clock_ms=excluded.clock_ms,payload=excluded.payload"));
		// The preview still runs the complete SQL batch and rolls it back.
		// No lane can adopt its speculative rows. Avoid sealing and handing
		// that disposable tree to the background scope cleaner.
		if (Batch.bPreview)
		{
			Next.Reset();
			return {};
		}
		for (const FString& Holder : D.Empty) Ensure(Ensure(*Root,TEXT("rules")),TEXT("facts")).RemoveField(Holder);
		SealRoot(*Root);
		auto After = NewScope();
		After->Revision = Before.Revision + 1;
		After->Clock = Clock;
		After->Root = Root;
		After->Rows = D.Rows;
		After->Bytes = D.Bytes;
		Next = After;
		return {};
	}

	int64 Measure(const FJsonObject& Root)
	{
		const FScope Nothing;
		FESQLLimits Open;
		Open.MaxValueBytes = MAX_int32;
		FDifference Whole(Nothing,Open);
		FDifference::Pairs(nullptr,&Root,[&](const FString& Name, const FJsonValue* A, const FJsonValue* B) { return Whole.Module(Name,A,B); });
		return Whole.Bytes;
	}

	FScopePtr ApplyFrames(const FScope& Tip, const TArray<TSharedPtr<const FESGResult>>& Frames)
	{
		// The settlement in SQL adds to whole pools between their limits, one per owner. Repeat its
		// arithmetic on the same rows. Anything unexpected returns null and the scope is read again.
		auto Root = Share(*Tip.Root);
		if (!Obj(*Root,TEXT("attributes")) || !Obj(*Obj(*Root,TEXT("attributes")),TEXT("owners"))) return {};
		auto& Owners = Ensure(Ensure(*Root,TEXT("attributes")),TEXT("owners"));
		const auto* Before = Obj(*Root,TEXT("rules"));
		FESQLLimits Limits;
		Limits.MaxValueBytes = MAX_int32;
		FDifference Size(Tip,Limits);
		const auto Header = FDifference::HeaderCell(Before,Tip.Layout);
		auto& Rules = Ensure(*Root,TEXT("rules"));
		int64 Clock = Tip.Clock;
		for (const auto& Frame : Frames)
		{
			auto& History = Ensure(Rules,TEXT("history"));
			const int64 Seq = Int(Rules,TEXT("seq"));
			int64 Trimmed = Int(Rules,TEXT("trimmed"),FMath::Max<int64>(0,Seq-512));
			for (const auto& Value : Frame->Events)
			{
				const auto& E = *Value->AsObject();
				const FString Name = Str(E,TEXT("owner")), Key = Str(E,TEXT("attribute"));
				const auto* Known = Obj(Owners,Name);
				const auto* Fields = Known ? Obj(*Known,TEXT("attributes")) : nullptr;
				const auto* Pool = Fields ? Obj(*Fields,Key) : nullptr;
				const int64 Prior = Int(E,TEXT("before"),MIN_int64), After = Int(E,TEXT("after"),MIN_int64);
				if (!Pool || Int(*Pool,TEXT("units"),MAX_int64) != Prior || After == MIN_int64) return {};
				const int64 Low = Int(*Pool,TEXT("minimum")), High = Int(*Pool,TEXT("maximum"),Low);
				if (After <= Low || After >= High) return {};
				auto& Owner = Ensure(Owners,Name);
				Owner.SetNumberField(TEXT("changes"),Int(Owner,TEXT("changes"))+1);
				auto& Field = Ensure(Ensure(Owner,TEXT("attributes")),Key);
				for (const TCHAR* Column : {TEXT("amount"),TEXT("rounded"),TEXT("units")}) Field.SetNumberField(Column,After);
				Field.SetNumberField(TEXT("share"),double(After-Low)/double(High-Low));
				Field.SetNumberField(TEXT("changes"),Int(Field,TEXT("changes"))+1);
				const FString Entry = LexToString(Int(E,TEXT("seq")));
				Clock = FMath::Max(Clock,Int(E,TEXT("at")));
				if (!Size.Event(Entry,nullptr,&E)) return {};
				History.SetObjectField(Entry,Clone(E));
			}
			const int64 Latest = Seq+Frame->Events.Num(), Through = FMath::Max(Trimmed,Latest-512);
			while (Trimmed < Through)
			{
				const FString Entry = LexToString(++Trimmed);
				const auto* Old = Obj(History,Entry);
				if (!Old || !Size.Event(Entry,Old,nullptr)) return {};
				History.RemoveField(Entry);
			}
			Rules.SetNumberField(TEXT("seq"),Latest);
			Rules.SetNumberField(TEXT("trimmed"),Through);
		}
		if (!Size.Stage({EKind::Header,TEXT("rules"),{},{}},Header,FDifference::HeaderCell(&Rules,Tip.Layout))) return {};
		SealRoot(*Root);
		auto After = NewScope();
		After->Revision = Tip.Revision + Frames.Num();
		After->Clock = Clock;
		After->Root = Root;
		After->Rows = Size.Rows;
		After->Bytes = Size.Bytes;
		After->Layout = Tip.Layout;
		return After;
	}
}
