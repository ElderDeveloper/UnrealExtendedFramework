// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"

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
		        AND json_type(a.body,'$.generation') IS NULL AND json_type(a.body,'$.changes') IS NULL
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
		        AND json_extract(v.body,'$.maximum')=json_extract(v.body,'$.limit'))))SQL");
	}

	static bool Prepare(const FJsonObject& Plan, const FESQLResult& Read, FESGContext& C,
		FESQLStatement& Write, FESQLStatement& OwnerWrite, FString& CanonicalPlan)
	{
		const auto& Steps=Arr(Plan,TEXT("steps"));
		if (Plan.Values.Num()!=2 || !Str(Plan,TEXT("do")).Equals(TEXT("attribute_settle"),ESearchCase::CaseSensitive) ||
			Steps.Num()+1!=Read.Rows.Num() || Steps.IsEmpty() || Steps.Num()>128) return false;
		CanonicalPlan.Reset(Steps.Num()*106);
		CanonicalPlan+=TEXT(R"({"do":"attribute_settle","steps":[)");
		// The immutable SQL rows outlive this temporary set.
		TSet<FStringView> Seen;
		Seen.Reserve(Steps.Num());
		FString Rows, Owners;
		// For identical pool changes bind the values once. The owner map still
		// carries every individual generation and revision for the second guard.
		struct FPoolChange
		{
			FStringView Field;
			int64 Before, After, Low, Span, Revision;
			bool operator==(const FPoolChange&) const = default;
		};
		TOptional<FPoolChange> Common;
		Rows.Reserve(Steps.Num()*64);
		Owners.Reserve(Steps.Num()*32);
		Rows+=TEXT("{");
		Owners+=TEXT("{");
		C.Events.Reserve(Steps.Num());
		for (int32 I=0; I<Steps.Num(); ++I)
		{
			const auto& Row=Read.Rows[I+1];
			if (Row.Num()!=12 || Row[0].Type!=EESQLType::Integer || Row[0].IntegerValue!=I ||
				Row[1].Type!=EESQLType::Text || Row[2].Type!=EESQLType::Text ||
				!Steps[I] || Steps[I]->Type!=EJson::Object) return false;
			const auto& Step=*Steps[I]->AsObject();
			if (!Str(Step,TEXT("do")).Equals(TEXT("attribute_change"),ESearchCase::CaseSensitive) ||
				(Step.HasField(TEXT("op")) && !Str(Step,TEXT("op")).Equals(TEXT("add"),ESearchCase::CaseSensitive))) return false;
			const bool HasGeneration=Step.HasField(TEXT("generation")), HasRevision=Step.HasField(TEXT("owner_revision"));
			const bool HasOp=Step.HasField(TEXT("op")), HasSource=Step.HasField(TEXT("source"));
			if (Step.Values.Num()!=4+HasGeneration+HasRevision+HasSource+HasOp) return false;
			const FString& Owner=Row[1].TextValue;
			const FString& Field=Row[2].TextValue;
			const FString Source=Str(Step,TEXT("source"));
			if (!Id(Owner) || !Id(Field) || Owner!=Str(Step,TEXT("owner")) ||
				Field!=Str(Step,TEXT("attribute")) || (HasSource && !Id(Source))) return false;
			bool Duplicate=false;
			Seen.Add(FStringView(Owner),&Duplicate);
			if (Duplicate) return false;
			for (int32 J=3; J<=8; ++J) if (Row[J].Type!=EESQLType::Integer) return false;
			const int64 Generation=Row[3].IntegerValue, Revision=Row[4].IntegerValue, Changed=Row[5].IntegerValue;
			const int64 Before=Row[6].IntegerValue, Low=Row[7].IntegerValue, High=Row[8].IntegerValue;
			const int64 Delta=Int(Step,TEXT("amount"));
			if (Generation<1 || Generation>9007199254740991LL || Revision<1 || Changed<1 || Revision>=9007199254740991LL || Changed>=9007199254740991LL ||
				Low<MIN_int32 || High>MAX_int32 || Before<Low || Before>High || Delta==0 || Delta<MIN_int32 || Delta>MAX_int32 ||
				(HasGeneration && Int(Step,TEXT("generation"),-1)!=Generation) ||
				(HasRevision && Int(Step,TEXT("owner_revision"),-1)!=Revision)) return false;
			const int64 After=Before+Delta;
			// Hitting a bound can produce extra events and must use the full ordered settlement.
			if (After<=Low || After>=High) return false;
			const FPoolChange Change{FStringView(Field),Before,After,Low,High-Low,Changed};
			if (I==0) Common=Change;
			else if (Common.IsSet() && !(Common.GetValue()==Change)) Common.Reset();
			auto Event=MakeShared<FJsonObject>();
			Event->Values.Reserve(9);
			Event->SetStringField(TEXT("owner"),Owner);
			Event->SetStringField(TEXT("attribute"),Field);
			Event->SetStringField(TEXT("source"),Source);
			Event->SetNumberField(TEXT("before"),Before);
			Event->SetNumberField(TEXT("after"),After);
			C.EmitOwned(TEXT("attribute_changed"),MoveTemp(Event));
			if (I)
			{
				Rows+=TEXT(",");
				Owners+=TEXT(",");
				CanonicalPlan+=TEXT(",");
			}
			// Match Json(Plan) exactly, including the distinction between implicit
			// and explicit defaults. Every string here has passed the flat id check.
			CanonicalPlan+=TEXT("{\"amount\":");
			AppendInteger(CanonicalPlan,Delta);
			CanonicalPlan+=TEXT(",\"attribute\":\"");
			CanonicalPlan+=Field;
			CanonicalPlan+=TEXT("\",\"do\":\"attribute_change\"");
			if (HasGeneration)
			{
				CanonicalPlan+=TEXT(",\"generation\":");
				AppendInteger(CanonicalPlan,Generation);
			}
			if (HasOp) CanonicalPlan+=TEXT(R"(,"op":"add")");
			CanonicalPlan+=TEXT(",\"owner\":\"");
			CanonicalPlan+=Owner;
			CanonicalPlan.AppendChar(TEXT('"'));
			if (HasRevision)
			{
				CanonicalPlan+=TEXT(",\"owner_revision\":");
				AppendInteger(CanonicalPlan,Revision);
			}
			if (HasSource)
			{
				CanonicalPlan+=TEXT(",\"source\":\"");
				CanonicalPlan+=Source;
				CanonicalPlan.AppendChar(TEXT('"'));
			}
			CanonicalPlan.AppendChar(TEXT('}'));
			// One operation per owner. Each update also checks the exact revision
			// read here. A mismatch in either statement aborts the entire batch.
			Rows.AppendChar(TEXT('"'));
			Rows+=Owner;
			Rows+=TEXT("\":[\"");
			Rows+=Field;
			Rows.AppendChar(TEXT('"'));
			for (const int64 N : {Before,After,Low,High-Low,Changed})
			{
				Rows.AppendChar(TEXT(','));
				AppendInteger(Rows,N);
			}
			Rows.AppendChar(TEXT(']'));
			Owners.AppendChar(TEXT('"'));
			Owners+=Owner;
			Owners+=TEXT("\":[");
			AppendInteger(Owners,Generation);
			Owners.AppendChar(TEXT(','));
			AppendInteger(Owners,Revision);
			Owners.AppendChar(TEXT(']'));
			if (I+1==Steps.Num())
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
		Rows+=TEXT("}");
		Owners+=TEXT("}");
		CanonicalPlan+=TEXT("]}");
		OwnerWrite.Parameters.Add(TEXT("owners"),FESQLValue::Text(MoveTemp(Owners)));
		// LIMIT prevents flattening. Unary + removes the affinity of json_each.key
		// without converting its value, allowing both joins to seek the full PK.
		OwnerWrite.Sql=TEXT(R"SQL(UPDATE attribute_owner AS a SET changes=a.changes+1
			FROM (SELECT +key AS who,json_extract(value,'$[0]') AS gen,json_extract(value,'$[1]') AS rev
				FROM json_each(:owners) LIMIT 129 OFFSET 0) AS d
			WHERE a.scope=:scope AND a.owner=d.who AND a.generation=d.gen AND a.changes=d.rev)SQL");
		if (Common.IsSet() && Steps.Num()>1)
		{
			const FPoolChange& D=Common.GetValue();
			Write.Parameters.Add(TEXT("owners"),OwnerWrite.Parameters.FindChecked(TEXT("owners")));
			Write.Parameters.Add(TEXT("f"),FESQLValue::Text(FString(D.Field)));
			Write.Parameters.Add(TEXT("n"),FESQLValue::Integer(D.After));
			Write.Parameters.Add(TEXT("low"),FESQLValue::Integer(D.Low));
			Write.Parameters.Add(TEXT("span"),FESQLValue::Integer(D.Span));
			Write.Parameters.Add(TEXT("rev"),FESQLValue::Integer(D.Revision));
			Write.Parameters.Add(TEXT("prior"),FESQLValue::Integer(D.Before));
			Write.Sql=TEXT(R"SQL(UPDATE attribute_value AS v
				SET amount=:n,rounded=:n,units=:n,changes=changes+1,share=1.0*(:n-:low)/:span
				WHERE scope=:scope AND owner IN (SELECT +key FROM json_each(:owners))
					AND field=:f AND changes=:rev AND units=:prior)SQL");
		}
		else
		{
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
