// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionOutbox.h"
#include "ESGPlan.h"

namespace ESGActionOutbox
{
	static constexpr int64 Maximum=9007199254740991LL;
	static bool Valid(const FESGActionHead& Row)
	{
		return ESG::Id(Row.Activation) && ESG::Id(Row.Target) && Row.Event>0 && Row.Event<=Maximum &&
			Row.Sequence>0 && Row.Sequence<=Maximum && Row.TargetGeneration>=0 && Row.TargetGeneration<=Maximum &&
			Row.Remaining>=0 && Row.Remaining<=192;
	}
}

void FESGActionHead::Read(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& Issuer,
	int64 After, int32 Limit, TFunction<void(bool,TArray<FESGActionHead>)> Reply)
{
	if (!Reply) return;
	if (!ESG::Id(Scope) || !ESG::Id(Issuer) || After<0 || After>ESGActionOutbox::Maximum || Limit<1 || Limit>64)
		return Reply(false,{});
	FESQLStatement Query;
	// The sequence is the original event sequence, not an index into the
	// retained history. Look up exactly through+1, never a later sibling.
	static const FString Sql = FString(TEXT(R"SQL(WITH heads AS (
		SELECT r.entity AS activation,r.body AS body,coalesce(json_extract(r.body,'$.v.through'),0)+1 AS number
		FROM rule_record r JOIN rule_state h USING(scope,module)
		WHERE r.scope=:scope AND r.module='dynamic_actions' AND r.family='activations' AND @layout
		AND json_extract(r.body,'$.v.issuer')=:issuer AND json_extract(r.body,'$.v.queued')>coalesce(json_extract(r.body,'$.v.through'),0)
	), jobs AS (
		SELECT activation,body,number,json_extract(body,'$.v.outbox.'||number) AS job FROM heads
	)
	SELECT activation,number,json_extract(job,'$.seq') AS seq,json_extract(job,'$.target') AS target,
		json_extract(job,'$.target_generation') AS generation,
		json_extract(body,'$.v.budgets.'||json_extract(job,'$.pulse')||'.remaining') AS remaining
	FROM jobs WHERE seq>:after OR seq IS NULL ORDER BY seq,activation LIMIT :page)SQL")).Replace(TEXT("@layout"),*ESG::ReadsLayout(TEXT("h.version")));
	Query.Sql = Sql;
	Query.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
	Query.Parameters.Add(TEXT("issuer"),FESQLValue::Text(Issuer));
	Query.Parameters.Add(TEXT("after"),FESQLValue::Integer(After));
	Query.Parameters.Add(TEXT("page"),FESQLValue::Integer(Limit));
	Session->Read(MoveTemp(Query),[After,Reply=MoveTemp(Reply)](FESQLResult Read)
	{
		if (!Read.IsSuccess()) return Reply(false,{});
		TArray<FESGActionHead> Heads;
		Heads.Reserve(Read.Rows.Num());
		int64 Last=After;
		for (const auto& Values : Read.Rows)
		{
			if (Values.Num()!=6 || Values[0].Type!=EESQLType::Text || Values[3].Type!=EESQLType::Text) return Reply(false,{});
			for (int32 I : {1,2,4,5}) if (Values[I].Type!=EESQLType::Integer) return Reply(false,{});
			if (Values[5].IntegerValue<0 || Values[5].IntegerValue>192) return Reply(false,{});
			auto& Row=Heads.AddDefaulted_GetRef();
			Row.Activation=Values[0].TextValue;
			Row.Event=Values[1].IntegerValue;
			Row.Sequence=Values[2].IntegerValue;
			Row.Target=Values[3].TextValue;
			Row.TargetGeneration=Values[4].IntegerValue;
			Row.Remaining=int32(Values[5].IntegerValue);
			if (Row.Sequence<=Last || !ESGActionOutbox::Valid(Row)) return Reply(false,{});
			Last=Row.Sequence;
		}
		Reply(true,MoveTemp(Heads));
	});
}

FString FESGActionHead::Plan(int64 CurrentTargetGeneration) const
{
	if (!ESGActionOutbox::Valid(*this) || CurrentTargetGeneration!=TargetGeneration || !Remaining) return {};
	FJsonObject Input;
	Input.SetStringField(TEXT("do"),TEXT("dynamic_dispatch"));
	Input.SetStringField(TEXT("activation"),Activation);
	Input.SetNumberField(TEXT("event"),Event);
	Input.SetNumberField(TEXT("seq"),Sequence);
	if (TargetGeneration) ESG::Ensure(Input,TEXT("candidates")).SetNumberField(Target,CurrentTargetGeneration);
	return ESG::Json(Input);
}

FString FESGActionHead::Discard(const FString& Reason) const
{
	if (!ESGActionOutbox::Valid(*this) || !ESG::Id(Reason)) return {};
	FJsonObject Input;
	Input.SetStringField(TEXT("do"),TEXT("dynamic_dispatch"));
	Input.SetStringField(TEXT("activation"),Activation);
	Input.SetNumberField(TEXT("event"),Event);
	Input.SetNumberField(TEXT("seq"),Sequence);
	Input.SetBoolField(TEXT("discard"),true);
	Input.SetStringField(TEXT("reason"),Reason);
	return ESG::Json(Input);
}
