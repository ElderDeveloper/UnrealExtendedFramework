// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGStorage.h"

namespace ESG::Storage
{
	FString SnapshotSql(bool bReceipt)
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
		return Sql +
			TEXT("SELECT 1 AS kind,'' AS name,'' AS family,'' AS entity,'' AS body,revision AS rev,clock_ms AS stamp,NULL AS amount,NULL AS rounded,NULL AS share FROM rule_scope") + Where +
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

	FESQLStatement WatchQuery(const FString& Scope, const FString& Issuer, const FJsonObject& Predicate)
	{
		FESQLStatement Query;
		Query.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
		int32 Budget = 128;
		FJsonObject Keys;
		if (!CollectFacts(Predicate,Issuer,Keys,Budget))
		{
			Query.Sql = SnapshotSql(false);
			return Query;
		}
		// This partial image is read-only. Do not return history counters without the
		// corresponding events. Use the stored header version to reject old saves.
		Query.Sql = TEXT("SELECT 1 AS kind,'' AS name,'' AS family,'' AS entity,'' AS body,revision AS rev,clock_ms AS stamp,NULL AS amount,NULL AS rounded,NULL AS share FROM rule_scope WHERE scope=:scope");
		if (Keys.Values.Num())
		{
			Query.Sql += TEXT(" UNION ALL SELECT 2,'rules','','','{\"facts\":{}}',version,0,NULL,NULL,NULL FROM rule_state WHERE scope=:scope AND module='rules'")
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

	// These two built-in steps only visit one owner's values, modifiers, cap,
	// shields and formula dependencies. Opaque plans and conditions use every row.
	static bool LocalOwners(const FJsonObject* Plan, TSet<FString>& Owners)
	{
		if (!Plan || Plan->HasField(TEXT("when")) || Plan->HasField(TEXT("sql_reads")) ||
			Str(*Plan,TEXT("do"))!=TEXT("attribute_settle") || OwnerOf(TEXT("attribute_settle"))!=TEXT("attributes"))
			return false;
		for (const auto& V : Arr(*Plan,TEXT("steps")))
		{
			if (!V || V->Type!=EJson::Object) return false;
			const auto& Step = *V->AsObject();
			const FString Op = Str(Step,TEXT("do")), Owner = Str(Step,TEXT("owner"));
			if ((Op!=TEXT("attribute_change") && Op!=TEXT("attribute_spend")) || !Id(Owner)) return false;
			Owners.Add(Owner);
		}
		return !Owners.IsEmpty();
	}

	// The worker charges one byte per SQL null, eight per number. All ten
	// snapshot columns count even if this operation skips a nonparticipant.
	static int32 ScalarBytes(EKind Kind, const FNumbers& N)
	{
		if (Kind != EKind::Value) return 27;
		return 34 + (N.Extra != MIN_int64 ? 7 : 0) + (N.Share.IsSet() ? 7 : 0);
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
			if (Body->HasField(TEXT("generation")) || Body->HasField(TEXT("changes")) ||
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

	bool FImage::DecodeRows(const FESQLResult& Read, const FJsonObject* Plan,
		FAdvanceOwners PickOwners, int64 Through)
	{
		TSet<FString> Owners;
		if (PickOwners && Plan) return false;
		const bool bLocal = LocalOwners(Plan,Owners);
		// SQL does not guarantee UNION ALL branch order. Load headers before checking
		// and attaching children, without charging a sort to the worker query.
		bool bFound = false;
		auto DecodePass = [&](int32 Pass) -> bool
		{
			for (const auto& Row : Read.Rows)
			{
				if (Row.Num() != 10 || Row[0].IntegerValue < 1 || Row[0].IntegerValue >= int64(EKind::Count)) return false;
				const EKind Kind = EKind(Row[0].IntegerValue);
				if (Kind==EKind::Evidence) return false;
				if (Pass != (Kind==EKind::Header ? 0 : Kind==EKind::Value || Kind==EKind::Source ? 2 : 1)) continue;
				const int64 Number = Row[5].IntegerValue;
				if (Kind == EKind::Scope)
				{
					if (bFound || Number < 0 || Number >= 9007199254740991LL || Row[6].IntegerValue < 0) return false;
					Revision = Number;
					Clock = Row[6].IntegerValue;
					bFound = true;
					continue;
				}
				const FKey Key{Kind,Row[1].TextValue,Row[2].TextValue,Row[3].TextValue};
				if (!Id(Key.Module) || Records.Contains(Key)) return false;
				const FString& Body = Row[4].TextValue;
				FNumbers N;
				if (Kind==EKind::Record && Key.Module==TEXT("attributes") && Key.Family==TEXT("owners")) return false;
				if (Kind>=EKind::Owner)
				{
					if (!ReadNumbers(Key,Row,N)) return false;
					if ((bLocal || (PickOwners && Kind > EKind::Owner)) && !Owners.Contains(Key.Family))
					{
						const auto* Module = Obj(*Root,Key.Module);
						const auto* Table = Module ? Obj(*Module,TEXT("owners")) : nullptr;
						if (!Table || !SafeDepth(Body)) return false;
						if (PickOwners)
						{
							const auto* Owner = Obj(*Table,Key.Family);
							if (!Owner || (Kind == EKind::Source && !Obj(*Owner,TEXT("sources"))) ||
								(Kind == EKind::Value && Owner->HasField(TEXT("quarantine")))) return false;
						}
						// A skipped row never enters Records, so the diff cannot delete it.
						if (Kind==EKind::Owner) ++RetainedOwners;
						++RetainedRows;
						RetainedBytes += ScalarBytes(Kind,N) + Key.Module.Len() + Key.Family.Len() +
							FMath::Max(1,Key.Entity.Len()) + FTCHARToUTF8(*Body).Length();
						continue;
					}
				}
				TSharedPtr<FJsonObject> Value;
				if (Kind != EKind::Fact && !Decode(Body, Value)) return false;
				if (Kind == EKind::Header)
				{
					if (Number != 2) return false;
					for (const auto& Field : Value->Values)
						if (Field.Value->Type == EJson::Object && Field.Value->AsObject()->Values.Num()) return false;
					Root->SetObjectField(Key.Module, Value);
				}
				else
				{
					if (!Root->HasTypedField<EJson::Object>(Key.Module)) return false;
					auto& Module = Ensure(*Root,Key.Module);
					if (Kind>=EKind::Owner)
					{
						if (!Attach(Module,Key,Value,Number,N)) return false;
					}
					else if (Kind == EKind::Fact)
					{
						if (!Id(Key.Family) || !Id(Key.Entity) || Number < -9007199254740991LL || Number > 9007199254740991LL ||
							!Obj(Module,TEXT("facts"))) return false;
						Ensure(Ensure(Module,TEXT("facts")),Key.Family).SetNumberField(Key.Entity,Number);
					}
					else if (Kind == EKind::Event)
					{
						if (!ValidEvent(Key,*Value,Number) || !Obj(Module,TEXT("history"))) return false;
						Ensure(Module,TEXT("history")).SetObjectField(Key.Entity,Value);
					}
					else
					{
						if (!Obj(Module,Key.Family) || !Value->HasField(TEXT("v")) || Value->Values.Num()!=1 ||
							(Key.Module == TEXT("rules") && (Key.Family == TEXT("facts") || Key.Family == TEXT("history")))) return false;
						Ensure(Module,Key.Family).SetField(Key.Entity,Value->TryGetField(TEXT("v")));
					}
				}
				Records.Add(Key,FValue{Body,Number,N});
			}
			return true;
		};
		if (!DecodePass(0) || !DecodePass(1)) return false;
		if (PickOwners && !PickOwners(*Root,Through,Owners)) return false;
		if (!DecodePass(2)) return false;
		if (!Revision && Records.Num()) return false;
		if (const auto* Rules = Obj(*Root,TEXT("rules")))
		{
			const auto* History = Obj(*Rules,TEXT("history"));
			const int64 Seq = Int(*Rules,TEXT("seq")), Trimmed = Int(*Rules,TEXT("trimmed"),FMath::Max<int64>(0,Seq-512));
			if ((Rules->HasField(TEXT("seq")) && Int(*Rules,TEXT("seq"),-1) < 0) ||
				(Rules->HasField(TEXT("trimmed")) && Int(*Rules,TEXT("trimmed"),-1) < 0)) return false;
			if (bLocal) OriginalSequence = Seq;
			if (Trimmed < 0 || Seq < Trimmed || Seq-Trimmed != (History ? History->Values.Num() : 0) || Seq-Trimmed > 4096) return false;
			for (int64 N=Trimmed+1; N<=Seq; ++N) if (!History->HasField(LexToString(N))) return false;
		}
		return true;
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

	// Rebuild only metadata objects. Their nested values are shared read-only
	// with the evaluated image. Extracted numbers never remain in a JSON body.
	static FString StageOwner(const FString& Owner, const FJsonObject& Input,
		TFunctionRef<bool(const FKey&,const FString&,int64,const FNumbers&)> Stage)
	{
		const auto* Fields = Obj(Input,TEXT("attributes"));
		const auto* Sources = Obj(Input,TEXT("sources"));
		const int64 Revision = Int(Input,TEXT("changes"));
		FNumbers Identity;
		Identity.Extra = Int(Input,TEXT("generation"));
		if (!Id(Owner) || !Positive(Revision) || !Positive(Identity.Extra) || !Fields ||
			(Input.HasField(TEXT("sources")) && !Sources) || (Input.HasField(TEXT("quarantine")) && !Fields->Values.IsEmpty()))
			return TEXT("invalid_owner");
		FJsonObject Header;
		Header.Values = Input.Values;
		Header.RemoveField(TEXT("changes"));
		Header.RemoveField(TEXT("generation"));
		Header.SetObjectField(TEXT("attributes"),MakeShared<FJsonObject>());
		if (Sources) Header.SetObjectField(TEXT("sources"),MakeShared<FJsonObject>());
		if (!Stage({EKind::Owner,TEXT("attributes"),Owner,{}},Json(Header),Revision,Identity)) return TEXT("scope_too_large");
		for (const auto& Entry : Fields->Values)
		{
			const auto* Field = Obj(*Fields,Entry.Key);
			if (!Id(Entry.Key) || !Field || !Positive(Int(*Field,TEXT("changes")))) return TEXT("invalid_attribute");
			FNumbers N;
			N.Amount = Num(*Field,TEXT("amount"),1.e101);
			N.Rounded = Num(*Field,TEXT("rounded"),1.e101);
			if (FMath::Abs(N.Amount)>1.e100 || FMath::Abs(N.Rounded)>1.e100) return TEXT("invalid_magnitude");
			if (Field->HasField(TEXT("units")))
			{
				N.Extra = Int(*Field,TEXT("units"),MIN_int64);
				if (N.Extra==MIN_int64) return TEXT("invalid_balance");
			}
			if (Field->HasField(TEXT("share")))
			{
				N.Share = Num(*Field,TEXT("share"),-1.);
				if (N.Share.GetValue()<0 || N.Share.GetValue()>1) return TEXT("invalid_bounds");
			}
			FJsonObject Body;
			Body.Values = Field->Values;
			for (const TCHAR* Column : {TEXT("changes"),TEXT("amount"),TEXT("rounded"),TEXT("units"),TEXT("share")})
				Body.RemoveField(Column);
			if (!Stage({EKind::Value,TEXT("attributes"),Owner,Entry.Key},Json(Body),Int(*Field,TEXT("changes")),N))
				return TEXT("scope_too_large");
		}
		if (Sources)
		for (const auto& Entry : Sources->Values)
		{
			FString Provider, Source;
			const auto* Set = Obj(*Sources,Entry.Key);
			if (!SourceKey(Entry.Key,Provider,Source) || !Set || !Positive(Int(*Set,TEXT("sequence")))) return TEXT("invalid_source");
			FJsonObject Body;
			Body.Values = Set->Values;
			Body.RemoveField(TEXT("sequence"));
			if (!Stage({EKind::Source,TEXT("attributes"),Owner,Entry.Key},Json(Body),Int(*Set,TEXT("sequence")),{}))
				return TEXT("scope_too_large");
		}
		return {};
	}

	FString FImage::AppendChanges(const FString& Scope, const FJsonObject& Updated, const FESQLLimits& Limits, FESQLCommand& Batch)
	{
		FChangeSet Changes[int32(EKind::Count)];
		int64 ReadBytes = 31 + RetainedBytes;
		int32 ReadRows = 1 + RetainedRows;
		auto Stage = [&](const FKey& Key, const FString& Body, int64 Number=0, const FNumbers& N=FNumbers())
		{
			++ReadRows;
			ReadBytes += ScalarBytes(Key.Kind,N);
			for (const FString* Cell : {&Key.Module,&Key.Family,&Key.Entity,&Body})
			{
				const int32 Size = FTCHARToUTF8(**Cell).Length();
				if (Size > Limits.MaxValueBytes || Cell->Len()!=FCString::Strlen(**Cell)) return false;
				ReadBytes += FMath::Max(Size,1);
			}
			if (ReadBytes > Limits.MaxResultBytes || ReadRows > Limits.MaxRows || !SafeDepth(Body)) return false;
			FValue Old;
			const bool bFound = Records.RemoveAndCopyValue(Key,Old);
			if (bFound && Number == Old.Number && N == Old.Numbers && Body.Equals(Old.Body,ESearchCase::CaseSensitive)) return true;
			auto Row = MakeKey(Key);
			if (Key.Kind == EKind::Event) Row.Add(FESQLValue::Text(Key.Family));
			if (Key.Kind != EKind::Record) Row.Add(FESQLValue::Integer(Number));
			if (Key.Kind == EKind::Owner) Row.Add(FESQLValue::Integer(N.Extra));
			if (Key.Kind == EKind::Value)
			{
				Row.Add(FESQLValue::Real(N.Amount));
				Row.Add(FESQLValue::Real(N.Rounded));
				Row.Add(N.Extra!=MIN_int64 ? FESQLValue::Integer(N.Extra) : FESQLValue::Null());
				Row.Add(N.Share.IsSet() ? FESQLValue::Real(N.Share.GetValue()) : FESQLValue::Null());
			}
			if (Key.Kind != EKind::Fact) Row.Add(FESQLValue::Text(Body));
			Changes[int32(Key.Kind)].Put.Add(MoveTemp(Row));
			return true;
		};

		for (const auto& Pair : Updated.Values)
		{
			const auto& Name = Pair.Key;
			if (!Id(Name) || Pair.Value->Type != EJson::Object) return TEXT("invalid_module");
			FJsonObject Header;
			for (const auto& Field : Pair.Value->AsObject()->Values)
			{
				if (Field.Value->Type != EJson::Object)
				{
					Header.SetField(Field.Key,Field.Value);
					continue;
				}
				Header.SetObjectField(Field.Key,MakeShared<FJsonObject>());
				for (const auto& Entry : Field.Value->AsObject()->Values)
				{
					if (Name == TEXT("attributes") && Field.Key == TEXT("owners"))
					{
						if (Entry.Value->Type!=EJson::Object) return TEXT("invalid_owner");
						auto Error = StageOwner(Entry.Key,*Entry.Value->AsObject(),Stage);
						if (!Error.IsEmpty()) return Error;
					}
					else if (Name == TEXT("rules") && Field.Key == TEXT("facts"))
					{
						if (!Id(Entry.Key) || Entry.Value->Type != EJson::Object) return TEXT("invalid_fact");
						const auto& Facts = *Entry.Value->AsObject();
						for (const auto& Fact : Facts.Values)
						{
							const int64 Amount = Int(Facts, Fact.Key, MIN_int64);
							if (!Id(Fact.Key) || Amount == MIN_int64) return TEXT("invalid_fact");
							if (!Stage({EKind::Fact,Name,Entry.Key,Fact.Key},{},Amount)) return TEXT("scope_too_large");
						}
					}
					else if (Name == TEXT("rules") && Field.Key == TEXT("history"))
					{
						if (Entry.Value->Type != EJson::Object) return TEXT("invalid_event");
						const auto& Event = *Entry.Value->AsObject();
						const FKey Key{EKind::Event,Name,Str(Event,TEXT("event")),Entry.Key};
						const int64 Tick = Int(Event,TEXT("at"),-1);
						if (!ValidEvent(Key,Event,Tick)) return TEXT("invalid_event");
						// Local settlement may trim evidence or append to it, never rewrite a prior event.
						const auto* Existing = OriginalSequence && Int(Event,TEXT("seq"))<=OriginalSequence ? Records.Find(Key) : nullptr;
						const FString Encoded = Existing ? Existing->Body : Json(Event);
						if (!Stage(Key,Encoded,Tick)) return TEXT("scope_too_large");
					}
					else
					{
						FJsonObject Encoded;
						Encoded.SetField(TEXT("v"),Entry.Value);
						if (!Stage({EKind::Record,Name,Field.Key,Entry.Key},Json(Encoded))) return TEXT("scope_too_large");
					}
				}
			}
			if (!Stage({EKind::Header,Name,{},{}},Json(Header),2)) return TEXT("scope_too_large");
		}
		// All unchanged entries were consumed above. Any remaining old key was removed.
		for (const auto& Old : Records)
			Changes[int32(Old.Key.Kind)].Remove.Add(MakeKey(Old.Key));
		Changes[int32(EKind::Header)].Append(Batch, Scope, TEXT("rule_state"),TEXT("module"),TEXT("version,body"),
			TEXT("body=excluded.body WHERE version=2"));
		Changes[int32(EKind::Fact)].Append(Batch, Scope, TEXT("rule_fact"),TEXT("owner,fact"),TEXT("amount"),
			TEXT("amount=excluded.amount"));
		Changes[int32(EKind::Record)].Append(Batch, Scope, TEXT("rule_record"),TEXT("module,family,entity"),TEXT("body"),
			TEXT("body=excluded.body"));
		Changes[int32(EKind::Owner)].Append(Batch,Scope,TEXT("attribute_owner"),TEXT("owner"),TEXT("changes,generation,body"),
			TEXT("changes=excluded.changes,generation=excluded.generation,body=excluded.body"));
		Changes[int32(EKind::Value)].Append(Batch,Scope,TEXT("attribute_value"),TEXT("owner,field"),TEXT("changes,amount,rounded,units,share,body"),
			TEXT("changes=excluded.changes,amount=excluded.amount,rounded=excluded.rounded,units=excluded.units,share=excluded.share,body=excluded.body"));
		Changes[int32(EKind::Source)].Append(Batch,Scope,TEXT("attribute_source"),TEXT("owner,provider,source"),TEXT("sequence,body"),
			TEXT("sequence=excluded.sequence,body=excluded.body"));
		Changes[int32(EKind::Event)].Append(Batch, Scope, TEXT("rule_event"),TEXT("seq"),TEXT("event,clock_ms,payload"),
			TEXT("event=excluded.event,clock_ms=excluded.clock_ms,payload=excluded.payload"));
		return {};
	}
}
