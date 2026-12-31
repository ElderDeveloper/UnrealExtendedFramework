// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/JsonReader.h"

namespace ESGAttributes::Frames
{
	using namespace ESG;

	// Read only the requested pool in each entity. The last field's metadata is
	// needed for the reply. Other rows need only the numbers for payment and
	// events. A filtered, missing, duplicate or extra step rejects the fast path.
	// Test the canonical empty index directly. All other owner headers use the
	// full reader checks. Field metadata is often identical across a group.
	// Step zero must pass every predicate. Subsequent rows may reuse that check
	// only for the identical metadata bytes in this same SQLite read snapshot.
	// Every row still checks its own owner, field, balances and revisions.
	static const TCHAR* Select()
	{
		return TEXT(R"SQL(SELECT step.key,a.owner,v.field,a.generation,a.changes,v.changes,v.units,
			coalesce(json_extract(v.body,'$.minimum'),0),json_extract(v.body,'$.maximum'),
			CASE WHEN step.key+1=json_array_length(:plan,'$.steps') THEN v.body ELSE '' END,0,0
		FROM active CROSS JOIN json_each(:plan,'$.steps') step
		CROSS JOIN attribute_owner a CROSS JOIN attribute_value v
		WHERE json_array_length(:plan,'$.steps') BETWEEN 1 AND 128 AND step.type='object'
		  AND a.scope=:scope AND a.owner=json_extract(step.value,'$.owner')
		  AND v.scope=:scope AND v.owner=a.owner AND v.field=json_extract(step.value,'$.attribute')
		  AND (a.body='{"attributes":{},"readers":{},"sources":{}}' OR
		       (json_type(a.body,'$.quarantine') IS NULL
		        AND json_extract(a.body,'$.attributes','$.sources')='[{},{}]'
		        AND json_type(a.body,'$.generation') IS NULL AND json_type(a.body,'$.changes') IS NULL AND json_type(a.body,'$.ends_at') IS NULL
		        AND json_type(a.body,'$.readers')='object' AND json_type(a.body,'$.readers.'||v.field) IS NULL))
		  AND v.amount=v.units AND v.rounded=v.units AND v.share BETWEEN 0 AND 1
		  AND ((step.key>0 AND v.body=(SELECT sample.body FROM attribute_value sample
		        WHERE sample.scope=:scope AND sample.owner=json_extract(:plan,'$.steps[0].owner')
		          AND sample.field=json_extract(:plan,'$.steps[0].attribute')))
		       OR (json_type(v.body,'$.changes') IS NULL AND json_type(v.body,'$.amount') IS NULL
		        AND json_type(v.body,'$.rounded') IS NULL AND json_type(v.body,'$.units') IS NULL
		        AND json_type(v.body,'$.share') IS NULL
		        AND json_extract(v.body,'$.kind')='pool' AND json_extract(v.body,'$.writer')='resource'
		        AND json_type(v.body,'$.whole')='true' AND json_type(v.body,'$.available')='true'
		        AND coalesce(json_extract(v.body,'$.scale'),1)=1 AND json_type(v.body,'$.cap_id') IS NULL
		        AND json_type(v.body,'$.absorbed_by') IS NULL AND json_type(v.body,'$.formula') IS NULL
		        AND json_type(v.body,'$.held') IS NULL AND json_type(v.body,'$.commands') IS NULL
		        AND json_extract(v.body,'$.maximum')=json_extract(v.body,'$.limit'))))SQL");
	}

	// Consume the bounded plan with the same engine reader as Decode. A projected
	// hit needs no mutable step object. Any unrecognised shape, type, duplicate,
	// or incomplete token stream falls back to the full evaluator.
	struct FHit
	{
		int64 Delta=0;
		FString Source;
		int32 OwnerEnd=INDEX_NONE;
		bool HasGeneration=false, HasRevision=false, HasOp=false, HasSource=false;

		bool Read(TJsonReader<>& Reader,FArchive& Stream,const FString& Owner,const FString& Field,int64 Generation,int64 Revision)
		{
			EJsonNotation Token;
			if (!Reader.ReadNext(Token) || Token!=EJsonNotation::ObjectStart) return false;
			bool HasAction=false, HasOwner=false, HasField=false, HasAmount=false;
			while (Reader.ReadNext(Token))
			{
				if (Token==EJsonNotation::ObjectEnd) return HasAction && HasOwner && HasField && HasAmount;
				const FStringView Key(Reader.GetIdentifier());
				if (Token==EJsonNotation::String)
				{
					const FStringView Value(Reader.GetValueAsString());
					if (Key.Equals(TEXT("do"),ESearchCase::CaseSensitive) && !HasAction && Value.Equals(TEXT("attribute_change"),ESearchCase::CaseSensitive)) HasAction=true;
					else if (Key.Equals(TEXT("owner"),ESearchCase::CaseSensitive) && !HasOwner && Value.Equals(FStringView(Owner),ESearchCase::CaseSensitive))
					{
						HasOwner=true;
						OwnerEnd=int32(Stream.Tell()/sizeof(TCHAR))-1;
					}
					else if (Key.Equals(TEXT("attribute"),ESearchCase::CaseSensitive) && !HasField && Value.Equals(FStringView(Field),ESearchCase::CaseSensitive)) HasField=true;
					else if (Key.Equals(TEXT("op"),ESearchCase::CaseSensitive) && !HasOp && Value.Equals(TEXT("add"),ESearchCase::CaseSensitive)) HasOp=true;
					else if (Key.Equals(TEXT("source"),ESearchCase::CaseSensitive) && !HasSource && !Value.IsEmpty())
					{
						Source=Reader.GetValueAsString();
						HasSource=true;
					}
					else return false;
				}
				else if (Token==EJsonNotation::Number)
				{
					const double Value=Reader.GetValueAsNumber();
					if (Key.Equals(TEXT("generation"),ESearchCase::CaseSensitive) && !HasGeneration && Value==double(Generation)) HasGeneration=true;
					else if (Key.Equals(TEXT("owner_revision"),ESearchCase::CaseSensitive) && !HasRevision && Value==double(Revision)) HasRevision=true;
					else if (Key.Equals(TEXT("amount"),ESearchCase::CaseSensitive) && !HasAmount && Value>=MIN_int32 && Value<=MAX_int32 &&
						Value!=0 && Value==double(int64(Value)))
					{
						Delta=int64(Value);
						HasAmount=true;
					}
					else return false;
				}
				else return false;
			}
			return false;
		}
	};

	// A group often applies the same change to many owners. Remember the exact
	// bytes before and after the first unescaped owner token, including quotes.
	// One complete ",{...}" leaves the reader in the same array state. Only
	// advance over that exact sequence. Any variation uses Read as usual.
	struct FRepeatedHit
	{
		FHit Sample;
		FStringView Prefix, Suffix;

		void Capture(FStringView Input,int32 Start,int32 End,const FString& Owner,const FHit& Hit)
		{
			const int32 Begin=Hit.OwnerEnd-Owner.Len();
			if (Begin<=Start || Hit.OwnerEnd>=End || Input[Begin-1]!=TEXT('"') || Input[Hit.OwnerEnd]!=TEXT('"') ||
				!Input.Mid(Begin,Owner.Len()).Equals(FStringView(Owner),ESearchCase::CaseSensitive)) return;
			Prefix=Input.Mid(Start,Begin-Start);
			Suffix=Input.Mid(Hit.OwnerEnd,End-Hit.OwnerEnd);
			Sample=Hit;
		}

		bool Consume(FStringView Input,FArchive& Stream,const FString& Owner) const
		{
			auto Next=Input.Mid(int32(Stream.Tell()/sizeof(TCHAR)));
			if (Prefix.IsEmpty() || !Next.StartsWith(TEXT(','))) return false;
			Next.RemovePrefix(1);
			for (const auto Part : {Prefix,FStringView(Owner),Suffix})
			{
				if (!Next.StartsWith(Part,ESearchCase::CaseSensitive)) return false;
				Next.RemovePrefix(Part.Len());
			}
			Stream.Seek((Input.Len()-Next.Len())*sizeof(TCHAR));
			return true;
		}
	};

	// A bound IN list lets SQLite update each primary key in one pass.
	// Build the eight statement shapes once. Only parameter names go into
	// SQL. The final group uses NULL for missing (non-nullable) owners.
	struct FUniformUpdates
	{
		static constexpr int32 Width=16;
		TArray<FString> Keys, Statements;

		FUniformUpdates()
		{
			const FString Update=TEXT(R"SQL(UPDATE attribute_value AS v
				SET amount=:n,rounded=:n,units=:n,changes=:rev+1,share=1.0*(:n-:low)/:span
				WHERE scope=:scope AND owner IN (@keys)
					AND field=:f AND changes=:rev AND units=:prior)SQL");
			Keys.Reserve(128);
			FString Names;
			for (int32 I=0; I<128; ++I)
			{
				Names+=I ? TEXT(",:") : TEXT(":");
				Names+=Keys.Add_GetRef(TEXT("o")+LexToString(I));
				if ((I+1)%Width==0) Statements.Add(Update.Replace(TEXT("@keys"),*Names));
			}
		}
	};

	static bool Prepare(const FString& Input, const FESQLResult& Read, FESGContext& C,
		FESQLStatement& Write, FESQLStatement& OwnerWrite, FString& CanonicalPlan, FPoolEvent Emit)
	{
		const int32 Count=Read.Rows.Num()-1;
		if (Count<1 || Count>128) return false;
		FMemoryReaderView Stream(FMemoryView(*Input, Input.Len() * sizeof(TCHAR)));
		auto Reader=TJsonReaderFactory<>::Create(&Stream);
		EJsonNotation Token;
		auto Action=[&]()
		{
			return Token==EJsonNotation::String && FStringView(Reader->GetIdentifier()).Equals(TEXT("do"),ESearchCase::CaseSensitive) &&
				FStringView(Reader->GetValueAsString()).Equals(TEXT("attribute_settle"),ESearchCase::CaseSensitive);
		};
		if (!Reader->ReadNext(Token) || Token!=EJsonNotation::ObjectStart || !Reader->ReadNext(Token)) return false;
		const bool StepsFirst=Token==EJsonNotation::ArrayStart;
		if (!StepsFirst && (!Action() || !Reader->ReadNext(Token))) return false;
		if (Token!=EJsonNotation::ArrayStart || !FStringView(Reader->GetIdentifier()).Equals(TEXT("steps"),ESearchCase::CaseSensitive)) return false;
		CanonicalPlan.Reset(Count*106);
		CanonicalPlan+=TEXT(R"({"do":"attribute_settle","steps":[)");
		// The immutable SQL rows outlive this temporary set.
		TSet<FStringView> Seen;
		Seen.Reserve(Count);
		// SQL rows live until the worker returns. Keep only the new units until we
		// know whether we need individual deltas or a shared set of parameters.
		TArray<int64,TInlineAllocator<128>> NewUnits;
		const auto& First=Read.Rows[1];
		const int32 Start=int32(Stream.Tell()/sizeof(TCHAR));
		FRepeatedHit Repeated;
		bool bSamePool=Count>1;
		bool bSameRevision=Count>1;
		for (int32 I=0; I<Count; ++I)
		{
			const auto& Row=Read.Rows[I+1];
			if (Row.Num()!=12 || Row[0].Type!=EESQLType::Integer || Row[0].IntegerValue!=I ||
				Row[1].Type!=EESQLType::Text || Row[2].Type!=EESQLType::Text) return false;
			const FString& Owner=Row[1].TextValue;
			const FString& Field=Row[2].TextValue;
			bool Duplicate=false;
			Seen.Add(FStringView(Owner),&Duplicate);
			if (Duplicate) return false;
			for (int32 J=3; J<=8; ++J) if (Row[J].Type!=EESQLType::Integer) return false;
			const int64 Generation=Row[3].IntegerValue, Revision=Row[4].IntegerValue, Changed=Row[5].IntegerValue;
			const int64 Before=Row[6].IntegerValue, Low=Row[7].IntegerValue, High=Row[8].IntegerValue;
			if (Generation<1 || Generation>9007199254740991LL || Revision<1 || Changed<1 || Revision>=9007199254740991LL || Changed>=9007199254740991LL ||
				Low<MIN_int32 || High>MAX_int32 || Before<Low || Before>High) return false;
			FHit Hit;
			if (I && Field.Equals(First[2].TextValue,ESearchCase::CaseSensitive) &&
				(!Repeated.Sample.HasGeneration || Generation==First[3].IntegerValue) &&
				(!Repeated.Sample.HasRevision || Revision==First[4].IntegerValue) && Repeated.Consume(Input,Stream,Owner))
				Hit=Repeated.Sample;
			else if (!Hit.Read(*Reader,Stream,Owner,Field,Generation,Revision)) return false;
			if (!I && Count>1) Repeated.Capture(Input,Start,int32(Stream.Tell()/sizeof(TCHAR)),Owner,Hit);
			const int64 Delta=Hit.Delta;
			const auto& Source=Hit.Source;
			const int64 After=Before+Delta;
			// Hitting a bound can produce extra events and must use the full ordered settlement.
			if (After<=Low || After>=High) return false;
			NewUnits.Add(After);
			bSameRevision &= Revision==First[4].IntegerValue;
			bSamePool = bSamePool && Field==First[2].TextValue && Before==First[6].IntegerValue &&
				After==NewUnits[0] && Low==First[7].IntegerValue && High==First[8].IntegerValue && Changed==First[5].IntegerValue;
			Emit(Owner,Field,Source,Before,After);
			if (!C.Error.IsEmpty()) return false;
			if (I) CanonicalPlan+=TEXT(",");
			// Match Json(Plan) exactly, including the distinction between implicit
			// and explicit defaults. Every string here has passed the flat id check.
			CanonicalPlan+=TEXT("{\"amount\":");
			AppendInteger(CanonicalPlan,Delta);
			CanonicalPlan+=TEXT(",\"attribute\":\"");
			CanonicalPlan+=Field;
			CanonicalPlan+=TEXT("\",\"do\":\"attribute_change\"");
			if (Hit.HasGeneration)
			{
				CanonicalPlan+=TEXT(",\"generation\":");
				AppendInteger(CanonicalPlan,Generation);
			}
			if (Hit.HasOp) CanonicalPlan+=TEXT(R"(,"op":"add")");
			CanonicalPlan+=TEXT(",\"owner\":\"");
			CanonicalPlan+=Owner;
			CanonicalPlan.AppendChar(TEXT('"'));
			if (Hit.HasRevision)
			{
				CanonicalPlan+=TEXT(",\"owner_revision\":");
				AppendInteger(CanonicalPlan,Revision);
			}
			if (Hit.HasSource)
			{
				CanonicalPlan+=TEXT(",\"source\":\"");
				CanonicalPlan+=Source;
				CanonicalPlan.AppendChar(TEXT('"'));
			}
			CanonicalPlan.AppendChar(TEXT('}'));
			if (I+1==Count)
			{
				TSharedPtr<FJsonObject> D;
				if (!Decode(Row[9].TextValue,D)) return false;
				for (const auto* Key : {TEXT("amount"),TEXT("rounded"),TEXT("units")}) D->SetNumberField(Key,After);
				D->SetNumberField(TEXT("changes"),Changed+1);
				D->SetNumberField(TEXT("share"),double(After-Low)/double(High-Low));
				D->SetNumberField(TEXT("generation"),Generation);
				D->SetNumberField(TEXT("owner_revision"),Revision+1);
				D->SetNumberField(TEXT("earned"),Num(*D,TEXT("base"))-Num(*D,TEXT("initial")));
				C.Output=D.ToSharedRef();
			}
		}
		if (!Reader->ReadNext(Token) || Token!=EJsonNotation::ArrayEnd ||
			(StepsFirst && (!Reader->ReadNext(Token) || !Action())) ||
			!Reader->ReadNext(Token) || Token!=EJsonNotation::ObjectEnd ||
			Reader->ReadNext(Token) || !Reader->GetErrorMessage().IsEmpty()) return false;
		CanonicalPlan+=TEXT("]}");
		FString Rows,Owners;
		Owners.Reserve(Count*32);
		if (!bSamePool) Rows.Reserve(Count*64);
		// Order only the independent writes by primary key. The canonical
		// input, events and last-owner reply above retain request order.
		TArray<int32,TInlineAllocator<128>> Order;
		for (int32 I=0; I<Count; ++I) Order.Add(I);
		Order.Sort([&](int32 A,int32 B)
		{
			return Read.Rows[A+1][1].TextValue.Compare(Read.Rows[B+1][1].TextValue,ESearchCase::CaseSensitive)<0;
		});
		for (const int32 I : Order)
		{
			const auto& Row=Read.Rows[I+1];
			const FString& Owner=Row[1].TextValue;
			Owners+=Owners.IsEmpty() ? TEXT("{\"") : TEXT(",\"");
			Owners+=Owner;
			Owners+=bSameRevision ? TEXT("\":") : TEXT("\":[");
			AppendInteger(Owners,Row[3].IntegerValue);
			if (!bSameRevision)
			{
				Owners.AppendChar(TEXT(','));
				AppendInteger(Owners,Row[4].IntegerValue);
				Owners.AppendChar(TEXT(']'));
			}
			if (!bSamePool)
			{
				Rows+=Rows.IsEmpty() ? TEXT("{\"") : TEXT(",\"");
				Rows+=Owner;
				Rows+=TEXT("\":[\"");
				Rows+=Row[2].TextValue;
				Rows.AppendChar(TEXT('"'));
				for (const int64 N : {Row[6].IntegerValue,NewUnits[I],Row[7].IntegerValue,
					Row[8].IntegerValue-Row[7].IntegerValue,Row[5].IntegerValue})
				{
					Rows.AppendChar(TEXT(','));
					AppendInteger(Rows,N);
				}
				Rows.AppendChar(TEXT(']'));
			}
		}
		Owners.AppendChar(TEXT('}'));
		OwnerWrite.Parameters.Add(TEXT("owners"),FESQLValue::Text(MoveTemp(Owners)));
		// The scope lookup depends on the generation's type so SQLite can
		// drive the join from json_each without a materialized staging table.
		// Unary + removes key affinity without converting the owner name.
		if (bSameRevision)
		{
			OwnerWrite.Parameters.Add(TEXT("owner_rev"),FESQLValue::Integer(First[4].IntegerValue));
			OwnerWrite.Sql=TEXT(R"SQL(UPDATE attribute_owner AS a SET changes=:owner_rev+1
				FROM json_each(:owners) AS d
				WHERE a.scope=CASE WHEN d.type='integer' THEN :scope END
					AND a.owner=+d.key AND a.generation=d.value AND a.changes=:owner_rev)SQL");
		}
		else
		{
			OwnerWrite.Sql=TEXT(R"SQL(UPDATE attribute_owner AS a SET changes=a.changes+1
				FROM (SELECT +key AS who,json_extract(value,'$[0]') AS gen,json_extract(value,'$[1]') AS rev
					FROM json_each(:owners) LIMIT 129 OFFSET 0) AS d
				WHERE a.scope=:scope AND a.owner=d.who AND a.generation=d.gen AND a.changes=d.rev)SQL");
		}
		if (bSamePool)
		{
			static const FUniformUpdates Updates;
			const int32 Slots=Align(Count,FUniformUpdates::Width);
			Write.Sql=Updates.Statements[Slots/FUniformUpdates::Width-1];
			Write.Parameters.Reserve(Slots+7);
			for (int32 Index=0; Index<Slots; ++Index)
				Write.Parameters.Add(Updates.Keys[Index],Index<Count ? Read.Rows[Order[Index]+1][1] : FESQLValue::Null());
			Write.Parameters.Add(TEXT("f"),First[2]);
			Write.Parameters.Add(TEXT("n"),FESQLValue::Integer(NewUnits[0]));
			Write.Parameters.Add(TEXT("low"),First[7]);
			Write.Parameters.Add(TEXT("span"),FESQLValue::Integer(First[8].IntegerValue-First[7].IntegerValue));
			Write.Parameters.Add(TEXT("rev"),First[5]);
			Write.Parameters.Add(TEXT("prior"),First[6]);
		}
		else
		{
			Rows.AppendChar(TEXT('}'));
			Write.Parameters.Add(TEXT("deltas"),FESQLValue::Text(MoveTemp(Rows)));
			Write.Sql=TEXT(R"SQL(UPDATE attribute_value AS v
				SET amount=d.n,rounded=d.n,units=d.n,changes=v.changes+1,share=1.0*(d.n-d.low)/d.span
				FROM (SELECT +key AS who,json_extract(value,'$[0]') AS f,json_extract(value,'$[1]') AS prior,
					json_extract(value,'$[2]') AS n,json_extract(value,'$[3]') AS low,
					json_extract(value,'$[4]') AS span,json_extract(value,'$[5]') AS rev
					FROM json_each(:deltas) LIMIT 129 OFFSET 0) AS d
				WHERE v.scope=:scope AND v.owner=d.who AND v.field=d.f AND v.changes=d.rev AND v.units=d.prior)SQL");
		}
		return true;
	}
}

void RegisterESGAttributeFrames()
{
	ESG::SetAttributeFrameProjection({&ESGAttributes::Frames::Select,&ESGAttributes::Frames::Prepare});
}
