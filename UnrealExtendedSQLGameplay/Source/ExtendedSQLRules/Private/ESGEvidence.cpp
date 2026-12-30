// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "ESGContext.h"
#include "ESGOccurrences.h"
#include "ESGRenames.h"

namespace ESG
{
	// '~' is outside the accepted issuer grammar. A normal request can
	// neither claim nor prune one of these producer-owned evidence keys.
	void FNoteIndex::Include(FESQLStatement& Query)
	{
		if (Keys.Values.IsEmpty()) return;
		Query.Sql+=TEXT(" UNION ALL SELECT 6,'rules','occurrences',request,input,0,0,NULL,NULL,NULL FROM rule_receipt ")
			TEXT("WHERE scope=:scope AND issuer='~evidence' AND request IN (SELECT key FROM json_each(:notes)) ")
			TEXT("AND NOT EXISTS(SELECT 1 FROM prior)");
		Query.Parameters.Add(TEXT("notes"),FESQLValue::Text(Json(Keys)));
	}

	bool FNoteIndex::Capture(FESQLResult& Read)
	{
		if (Keys.Values.IsEmpty()) return true;
		bProbe=false;
		Prior.Values.Reset();
		New.Values.Reset();
		bool Valid=true;
		Read.Rows.RemoveAll([&](const auto& Row)
		{
			if (Row.Num()!=10 || Row[0].IntegerValue!=6) return false;
			const auto& Key=Row[3].TextValue;
			if (!Keys.HasField(Key) || Prior.HasField(Key) || Row[4].TextValue.IsEmpty()) Valid=false;
			else Prior.SetStringField(Key,Row[4].TextValue);
			return true;
		});
		return Valid;
	}

	bool FNoteIndex::Append(const FString& Scope, int64 Revision, FESQLCommand& Batch, const FESQLLimits& Limits) const
	{
		if (New.Values.IsEmpty()) return true;
		FString Rows=Json(New);
		if (FTCHARToUTF8(*Rows).Length()>Limits.MaxValueBytes) return false;
		auto& Write=Batch.Statements.AddDefaulted_GetRef();
		Write.Sql=TEXT("INSERT INTO rule_receipt(scope,issuer,request,input,outcome) ")
			TEXT("SELECT :scope,'~evidence',key,value,json_object('revision',:revision) FROM json_each(:rows) WHERE true ON CONFLICT DO NOTHING");
		Write.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
		Write.Parameters.Add(TEXT("revision"),FESQLValue::Integer(Revision));
		Write.Parameters.Add(TEXT("rows"),FESQLValue::Text(MoveTemp(Rows)));
		Write.ExpectedChanges=New.Values.Num();
		Write.RefusalReason=TEXT("revision_conflict");
		return true;
	}
}

namespace ESG::Evidence
{
	static constexpr int64 MaxExact = 9007199254740991LL;

	static int64 Through(const FESGContext& C, const FJsonObject& Rules)
	{
		return Int(Rules,TEXT("seq")) + C.Events.Num();
	}

	static bool Define(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent || C.CallingFeature!=TEXT("rules")) return C.Fail(TEXT("host_only"));
		const auto Name=Str(A,TEXT("type")), Credit=Str(A,TEXT("credit"));
		if (Bool(A,TEXT("remove")))
		{
			auto& State=C.State(TEXT("rules"));
			auto& Known=Ensure(State,TEXT("event_types"));
			if (!Known.HasField(Name)) return C.Fail(TEXT("unknown_event"));
			Known.RemoveField(Name);
			auto& Totals=Ensure(State,TEXT("totals"));
			TArray<FString> Gone;
			for (const auto& Pair : Totals.Values) if (FString(*Pair.Key).StartsWith(Name+TEXT("/"),ESearchCase::CaseSensitive)) Gone.Add(FString(*Pair.Key));
			for (const FString& Key : Gone) Totals.RemoveField(Key);
			return true;
		}
		if (A.HasField(TEXT("counted")))
		{
			// An event that a feature reports by itself. The feature says what is in it. A project can only have it counted.
			if (!Bool(A,TEXT("counted")) || FESGContext::EventOwner(Name).IsEmpty()) return C.Fail(TEXT("invalid_event_type"));
			for (const TCHAR* Own : {TEXT("producer"),TEXT("unit"),TEXT("subject_kind"),TEXT("credit"),TEXT("fields"),TEXT("visible")}) if (A.HasField(Own)) return C.Fail(TEXT("invalid_event_type"));
			auto& Rules=C.State(TEXT("rules"));
			auto& Types=Ensure(Rules,TEXT("event_types"));
			const auto* Old=Obj(Types,Name);
			if (Old && Int(A,TEXT("version"),1)<=Int(*Old,TEXT("version"))) return C.Fail(TEXT("event_type_exists"));
			auto Counted=MakeShared<FJsonObject>();
			Counted->SetBoolField(TEXT("counted"),true);
			Counted->SetStringField(TEXT("unit"),TEXT("times"));
			Counted->SetNumberField(TEXT("version"),Int(A,TEXT("version"),1));
			Counted->SetNumberField(TEXT("from_seq"),Old ? Int(*Old,TEXT("from_seq")) : Through(C,Rules));
			Types.SetObjectField(Name,Counted);
			return true;
		}
		const auto* Fields=Obj(A,TEXT("fields"));
		const auto Version=Int(A,TEXT("version"));
		if (!Id(Name) || !Id(Str(A,TEXT("unit"))) || !Id(Str(A,TEXT("producer"))) ||
			!Id(Str(A,TEXT("subject_kind"))) || Version<1 || Version>MAX_int32 ||
			(Credit!=TEXT("actor") && Credit!=TEXT("roster")) || !Fields || Fields->Values.Num()>32)
			return C.Fail(TEXT("invalid_event_type"));
		for (const auto& Field : Fields->Values)
		{
			const auto Kind=Str(*Fields,FString(*Field.Key));
			if (!Id(FString(*Field.Key)) || (Kind!=TEXT("integer") && Kind!=TEXT("boolean") && Kind!=TEXT("id") && Kind!=TEXT("text")))
				return C.Fail(TEXT("invalid_event_field"));
		}
		if (A.HasField(TEXT("visible")) && Str(A,TEXT("visible"))!=TEXT("holder") && Str(A,TEXT("visible"))!=TEXT("host")) return C.Fail(TEXT("invalid_event_type"));
		auto& Rules=C.State(TEXT("rules"));
		auto& Types=Ensure(Rules,TEXT("event_types"));
		// A later version replaces the declaration. The totals go on.
		const auto* Old=Obj(Types,Name);
		if (Old && Version<=Int(*Old,TEXT("version"))) return C.Fail(TEXT("event_type_exists"));
		const int64 From=Old ? Int(*Old,TEXT("from_seq")) : Through(C,Rules);
		auto Definition=MakeShared<FJsonObject>();
		for (const auto* Field : {TEXT("unit"),TEXT("producer"),TEXT("subject_kind"),TEXT("credit"),TEXT("version")})
			Definition->SetField(Field,A.TryGetField(Field));
		if (A.HasField(TEXT("visible"))) Definition->SetStringField(TEXT("visible"),Str(A,TEXT("visible")));
		Definition->SetObjectField(TEXT("fields"),Clone(*Fields));
		Definition->SetNumberField(TEXT("from_seq"),From);
		Types.SetObjectField(Name,Definition);
		return true;
	}

	static bool ValidFields(const FJsonObject& Fields, const FJsonObject& Payload)
	{
		if (Fields.Values.Num()!=Payload.Values.Num()) return false;
		for (const auto& Field : Fields.Values)
		{
			const auto Kind=Str(Fields,FString(*Field.Key));
			if (Kind==TEXT("id") && Id(Str(Payload,FString(*Field.Key)))) continue;
			if (Kind==TEXT("integer") && Int(Payload,FString(*Field.Key),MIN_int64)!=MIN_int64) continue;
			if (Kind==TEXT("boolean") && Payload.HasTypedField<EJson::Boolean>(Field.Key)) continue;
			if (Kind==TEXT("text") && Payload.HasTypedField<EJson::String>(Field.Key)) continue;
			return false;
		}
		const FString Body=Json(Payload);
		return Body.Len()<=4096 && FTCHARToUTF8(*Body).Length()<=4096;
	}

	static bool Add(FJsonObject& Total, const TCHAR* Field, int64 Delta)
	{
		const int64 Value=Int(Total,Field)+Delta;
		if (Value < -MaxExact || Value > MaxExact) return false;
		Total.SetNumberField(Field,Value);
		return true;
	}

	/** Everybody together, under a name that nobody can have. */
	static bool Tally(FESGContext& C, const FString& Type, int64 Amount)
	{
		auto& Total=Ensure(Ensure(C.State(TEXT("rules")),TEXT("totals")),Type+TEXT("/~/all"));
		return (Add(Total,TEXT("events"),1) && Add(Total,TEXT("quantity"),Amount)) || C.Fail(TEXT("total_overflow"));
	}

	/** One person has one row for each event, however many subjects it has. So many of them are told apart. More only count in the sum. */
	static constexpr int32 MostSubjects = 256;
	static FString RowOf(const FString& Type, const FString& Holder) { return Type+TEXT("/")+Holder+TEXT("/~"); }

	/** A declared event has happened. Who did it and what it was about are counted for good, also after the log has let it go.
	 * What rule_note records has totals of its own. */
	bool Count(FESGContext& C, const FString& Type, const FJsonObject& Event)
	{
		const auto* Rules=Obj(*C.Root,TEXT("rules"));
		const auto* Types=Rules ? Obj(*Rules,TEXT("event_types")) : nullptr;
		const auto* Known=Types ? Obj(*Types,Type) : nullptr;
		if (!Known || (!Bool(*Known,TEXT("counted")) && !FESGContext::EventOwner(Type).IsEmpty())) return true;
		const auto Many=FESGContext::EventValue(Event,TEXT("amount")), About=FESGContext::EventValue(Event,Content::SubjectOf(Type));
		const int64 Amount=FMath::Max<int64>(1,int64(FMath::RoundToDouble(FMath::Clamp(Many && Many->Type==EJson::Number ? Many->AsNumber() : 1.,1.,double(MAX_int32)))));
		if (!Tally(C,Type,Amount)) return false;
		const FString Subject=About && About->Type==EJson::String ? About->AsString() : FString();
		for (const FString& Holder : FESGContext::EventPeople(*C.Root,Event))
		{
			auto& Row=Ensure(Ensure(C.State(TEXT("rules")),TEXT("totals")),RowOf(Type,Holder));
			bool bFits=Add(Row,TEXT("events"),1) && Add(Row,TEXT("quantity"),Amount);
			if (Id(Subject))
			{
				auto& By=Ensure(Row,TEXT("by"));
				if (By.HasField(Subject) || By.Values.Num()<MostSubjects)
				{
					auto& One=Ensure(By,Subject);
					bFits=bFits && Add(One,TEXT("events"),1) && Add(One,TEXT("quantity"),Amount);
				}
			}
			if (!bFits) return C.Fail(TEXT("total_overflow"));
		}
		return true;
	}

	/** What Count has written for one person: everything, one subject, or what had none. An amount is never below one here. */
	int64 Counted(const FJsonObject& Root, const FString& Type, const FString& Holder, const FString& Select, const FString& Subject, const FString& Measure)
	{
		const auto* Rules=Obj(Root,TEXT("rules"));
		const auto* Totals=Rules ? Obj(*Rules,TEXT("totals")) : nullptr;
		const auto* Row=Totals ? Obj(*Totals,RowOf(Type,Holder)) : nullptr;
		if (!Row) return 0;
		const FString Field=Measure==TEXT("events") ? TEXT("events") : TEXT("quantity");
		const auto* By=Obj(*Row,TEXT("by"));
		if (Select==TEXT("one"))
		{
			const auto* One=By ? Obj(*By,Subject) : nullptr;
			return One ? Int(*One,Field) : 0;
		}
		int64 Value=Int(*Row,Field);
		if (Select==TEXT("none") && By) for (const auto& Pair : By->Values) Value-=Int(*Obj(*By,FString(*Pair.Key)),Field);
		return FMath::Max<int64>(0,Value);
	}

	static bool Note(FESGContext& C, const FJsonObject& A)
	{
		auto& Rules=C.State(TEXT("rules"));
		const FString Name=Str(A,TEXT("type"));
		const auto* Types=Obj(Rules,TEXT("event_types"));
		const auto* Def=Types ? Obj(*Types,Name) : nullptr;
		if (!Id(Name) || !Def || C.bResolvedIntent || Str(*Def,TEXT("producer"))!=C.CallingFeature)
			return C.Fail(TEXT("event_not_owned"));
		const auto* Fields=Obj(*Def,TEXT("fields"));
		const auto* Payload=Obj(A,TEXT("payload"));
		const int64 Ordinal=Int(A,TEXT("ordinal"),-1), Quantity=Int(A,TEXT("quantity"),-1);
		const int64 Delta=Int(A,TEXT("delta"),MIN_int64);
		const auto Occurrence=Str(A,TEXT("occurrence")), Subject=Str(A,TEXT("subject"));
		if (!Id(Occurrence) || Ordinal<0 || Ordinal>MAX_int32 || Quantity<1 || Delta==MIN_int64 ||
			(A.HasField(TEXT("cause")) && !Id(Str(A,TEXT("cause")))) ||
			(A.HasField(TEXT("subject")) && !Id(Subject)) || Int(A,TEXT("version"))!=Int(*Def,TEXT("version")) ||
			!Fields || !Payload || !ValidFields(*Fields,*Payload)) return C.Fail(TEXT("invalid_evidence"));

		// Fix the earning roster once. Overlapping membership and personal credit
		// never increase a holder's total twice for the same occurrence.
		TArray<FString> Holders{C.Issuer};
		if (Str(*Def,TEXT("credit"))==TEXT("roster"))
		{
			const auto& Members=Arr(A,TEXT("roster"));
			if (Members.IsEmpty() || Members.Num()>32) return C.Fail(TEXT("invalid_roster"));
			for (const auto& Member : Members)
			{
				if (!Member || Member->Type!=EJson::String || !Id(Member->AsString())) return C.Fail(TEXT("invalid_roster"));
				Holders.AddUnique(Member->AsString());
			}
		}
		else if (A.HasField(TEXT("roster"))) return C.Fail(TEXT("invalid_roster"));
		Holders.Sort();
		TArray<TSharedPtr<FJsonValue>> Credits;
		for (const auto& Holder : Holders) Credits.Add(MakeShared<FJsonValueString>(Holder));
		auto Row=MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("type"),Name);
		Row->SetStringField(TEXT("actor"),C.Issuer);
		Row->SetStringField(TEXT("producer"),C.CallingFeature);
		Row->SetStringField(TEXT("occurrence"),Occurrence);
		Row->SetStringField(TEXT("cause"),Str(A,TEXT("cause"),Occurrence));
		if (!Subject.IsEmpty()) Row->SetStringField(TEXT("subject"),Subject);
		for (const auto* Key : {TEXT("version"),TEXT("unit"),TEXT("subject_kind")}) Row->SetField(Key,Def->TryGetField(Key));
		Row->SetObjectField(TEXT("payload"),Clone(*Payload));
		Row->SetNumberField(TEXT("ordinal"),Ordinal);
		Row->SetNumberField(TEXT("quantity"),Quantity);
		Row->SetNumberField(TEXT("delta"),Delta);
		Row->SetArrayField(TEXT("roster"),MoveTemp(Credits));
		const FString Identity=C.CallingFeature+TEXT("/")+Occurrence+TEXT("/")+LexToString(Ordinal);
		auto* Index=C.NoteIndex;
		if (Index && !Index->Keys.HasField(Identity))
		{
			if (Index->Keys.Values.Num()>=256) return C.Fail(TEXT("action_budget"));
			Index->Keys.SetBoolField(Identity,true);
			Index->bProbe=true;
		}
		auto& Seen=Index ? Index->New : Ensure(Rules,TEXT("occurrences"));
		const auto& Known=Index && Index->Prior.HasField(Identity) ? Index->Prior : Seen;
		const FString Fingerprint=Json(*Row);
		if (Known.HasField(Identity))
		{
			// The same delivery may come again after its item was renamed, with either name.
			auto Now=[&](const FJsonObject& Record) { return Json(*Renames::Today(C,Record,TEXT("rules"))); };
			if (!Str(Known,Identity).Equals(Fingerprint,ESearchCase::CaseSensitive) && !Now(*Parse(Str(Known,Identity))).Equals(Now(*Row),ESearchCase::CaseSensitive))
				return C.Fail(TEXT("occurrence_conflict"));
			C.Output->SetBoolField(TEXT("duplicate"),true);
			return true;
		}
		auto& Totals=Ensure(Rules,TEXT("totals"));
		for (const auto& Holder : Holders)
		{
			const FString Prefix=Name+TEXT("/")+Holder+TEXT("/");
			const FString Match=Subject.IsEmpty() ? TEXT("none") : TEXT("one/")+Subject;
			for (const FString& Key : {Prefix+TEXT("all"),Prefix+Match})
			{
				auto& Total=Ensure(Totals,Key);
				if (!Add(Total,TEXT("events"),1) || !Add(Total,TEXT("quantity"),Quantity) ||
					!Add(Total,TEXT("signed"),Delta)) return C.Fail(TEXT("total_overflow"));
			}
		}
		if (!Tally(C,Name,Quantity)) return false;
		Seen.SetStringField(Identity,Fingerprint);
		C.EmitOwned(TEXT("rule_noted"),MoveTemp(Row));
		C.Output->SetBoolField(TEXT("duplicate"),false);
		return C.Error.IsEmpty();
	}

	static bool Total(FESGContext& C, const FJsonObject& A)
	{
		const auto& Rules=C.State(TEXT("rules"));
		const auto Name=Str(A,TEXT("type")), Holder=Str(A,TEXT("holder"),C.Issuer);
		const auto Measure=Str(A,TEXT("measure")), Select=Str(A,TEXT("select"));
		const auto* Types=Obj(Rules,TEXT("event_types"));
		const auto* Def=Types ? Obj(*Types,Name) : nullptr;
		const auto Cut=Through(C,Rules);
		if (!Id(Holder) || (A.HasField(TEXT("holder")) && !A.HasTypedField<EJson::String>(TEXT("holder"))) ||
			((C.bResolvedIntent || C.VisibleQuestions) && Holder!=C.Issuer)) return C.Fail(TEXT("private"));
		if (!Id(Name) || !Def || !Id(Str(A,TEXT("unit"))) || Str(A,TEXT("unit"))!=Str(*Def,TEXT("unit")) || Int(A,TEXT("version"))!=Int(*Def,TEXT("version")) ||
			(A.HasField(TEXT("through")) && Int(A,TEXT("through"),-1)!=Cut) ||
			Int(A,TEXT("from_seq"),A.HasField(TEXT("from_seq"))?-1:0)!=Int(*Def,TEXT("from_seq")))
			return C.Fail(TEXT("coverage_unavailable"));
		if (!Id(Measure) || !Id(Select) || (Measure!=TEXT("events") && Measure!=TEXT("quantity") && Measure!=TEXT("signed")) ||
			(Select!=TEXT("all") && Select!=TEXT("none") && Select!=TEXT("one")) ||
			(Select==TEXT("one") ? !Id(Str(A,TEXT("subject"))) : A.HasField(TEXT("subject"))))
			return C.Fail(TEXT("invalid_measure"));
		const FString Key=Name+TEXT("/")+Holder+TEXT("/")+Select+(Select==TEXT("one") ? TEXT("/")+Str(A,TEXT("subject")) : FString());
		const auto* Totals=Obj(Rules,TEXT("totals"));
		const auto* Entry=Totals ? Obj(*Totals,Key) : nullptr;
		C.Output->SetNumberField(TEXT("value"),(Entry ? Int(*Entry,Measure) : 0)+Counted(*C.Root,Name,Holder,Select,Str(A,TEXT("subject")),Measure));
		C.Output->SetNumberField(TEXT("through"),Cut);
		C.Output->SetNumberField(TEXT("from_seq"),Int(*Def,TEXT("from_seq")));
		return true;
	}
}

void RegisterESGEvidence()
{
	FESGContext::Register(TEXT("rules"),TEXT("rule_register_event"),&ESG::Evidence::Define, TEXT("host type:id version:count? producer:id? unit:id? subject_kind:id? credit:actor|roster? fields:object? visible:holder|host? counted:bool? remove:bool?"));
	FESGContext::Register(TEXT("rules"),TEXT("rule_note"),&ESG::Evidence::Note, TEXT("host type:id version:count occurrence:id ordinal:int quantity:count delta:int payload:object cause:id? subject:id? roster:array? > duplicate:bool"));
	FESGContext::Register(TEXT("rules"),TEXT("rule_total"),&ESG::Evidence::Total, TEXT("ask type:id version:count unit:id measure:events|quantity|signed select:all|none|one subject:id? holder:id? through:int? from_seq:int? > value:int through:int from_seq:int"));
}
