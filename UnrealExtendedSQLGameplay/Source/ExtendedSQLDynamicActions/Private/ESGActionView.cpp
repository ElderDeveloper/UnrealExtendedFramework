// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionView.h"
#include "ESGPlan.h"

namespace ESGActionView
{
	static constexpr int64 Maximum = 9007199254740991LL;
	static bool Valid(const FESGActionView& V)
	{
		return V.Grant.IsValid() && V.Phase >= EESGActionPhase::Active && V.Phase <= EESGActionPhase::Released &&
			V.Revision > 0 && V.Revision <= Maximum && V.ActionRevision > 0 && V.ActionRevision <= Maximum &&
			V.Sequence >= 0 && V.Sequence <= Maximum && V.Pulse >= 0 && V.Pulse <= Maximum &&
			(V.Phase!=EESGActionPhase::Completed || V.Pulse>0);
	}
}

void FESGActionView::Read(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& Issuer,
	const FString& Activation, FGuid Grant, TFunction<bool()> CanDisclose, TFunction<void(FESGActionView)> Reply)
{
	if (!Reply) return;
	if (!Grant.IsValid() || !ESG::Id(Scope) || !ESG::Id(Issuer) || !ESG::Id(Activation) || !CanDisclose)
		return Reply({});
	FESQLStatement Query;
	// Check ownership in the same snapshot. The build, internal errors, chosen
	// targets and even the activation ID stay out of the worker result.
	static const FString Sql = FString(TEXT(R"SQL(SELECT s.revision AS resource_revision,json_extract(r.body,'$.v.revision') AS action_revision,
		CASE WHEN json_type(r.body,'$.v.sequence') IS NULL THEN 0 ELSE json_extract(r.body,'$.v.sequence') END AS input_sequence,
		json_extract(r.body,'$.v.ordinal') AS ordinal,
		CASE json_extract(r.body,'$.v.phase') WHEN 'active' THEN 1 WHEN 'completed' THEN 2
			WHEN 'cancelled' THEN 3 WHEN 'released' THEN 4 ELSE 0 END AS phase
		FROM rule_scope s JOIN rule_record r USING(scope) JOIN rule_state h USING(scope,module)
		WHERE s.scope=:scope AND r.module='dynamic_actions' AND @layout AND r.family IN ('activations','closed')
		AND r.entity=:activation AND json_extract(r.body,'$.v.activation')=:activation
		AND json_extract(r.body,'$.v.issuer')=:issuer
		AND json_type(r.body,'$.v.revision')='integer' AND json_type(r.body,'$.v.ordinal')='integer'
		AND coalesce(json_type(r.body,'$.v.sequence'),'integer')='integer')SQL")).Replace(TEXT("@layout"),*ESG::ReadsLayout(TEXT("h.version")));
	Query.Sql = Sql;
	Query.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
	Query.Parameters.Add(TEXT("issuer"),FESQLValue::Text(Issuer));
	Query.Parameters.Add(TEXT("activation"),FESQLValue::Text(Activation));
	Session->Read(MoveTemp(Query),[Grant,CanDisclose=MoveTemp(CanDisclose),Reply=MoveTemp(Reply)](FESQLResult Result)
	{
		if (!Result.IsSuccess() || Result.Rows.Num()!=1 || Result.Rows[0].Num()!=5) return Reply({});
		const auto& Row=Result.Rows[0];
		for (const auto& Field : Row) if (Field.Type!=EESQLType::Integer) return Reply({});
		FESGActionView View;
		View.Grant=Grant;
		View.Revision=Row[0].IntegerValue;
		View.ActionRevision=Row[1].IntegerValue;
		View.Sequence=Row[2].IntegerValue;
		View.Pulse=Row[3].IntegerValue;
		View.Phase=EESGActionPhase(Row[4].IntegerValue);
		Reply(ESGActionView::Valid(View) && CanDisclose() ? View : FESGActionView{});
	});
}

bool FESGActionMirror::Bind(FGuid Grant)
{
	if (!Grant.IsValid() || Retired.Contains(Grant)) return false;
	if (Active==Grant) return true;
	Revoke(Active);
	Active=Grant;
	return true;
}

void FESGActionMirror::Revoke(FGuid Grant)
{
	if (!Active.IsValid() || Active!=Grant) return;
	auto Ended=MoveTemp(Retired);
	*this={};
	if (Ended.Num()>=64) Ended.RemoveAt(0);
	Ended.Add(Grant);
	Retired=MoveTemp(Ended);
}

bool FESGActionMirror::Correct(FGuid Grant, int64 Revision, int64 Sequence)
{
	if (Grant!=Active || !Active.IsValid() || Revision<1 || Revision>ESGActionView::Maximum ||
		Sequence<0 || Sequence>ESGActionView::Maximum || Revision<RequiredRevision || Sequence<RequiredSequence ||
		Revision<Latest.Revision || Sequence<Latest.Sequence ||
		(Revision==Latest.Revision && Sequence!=Latest.Sequence) ||
		(Revision==RequiredRevision && Sequence!=RequiredSequence)) return false;
	RequiredRevision=Revision;
	RequiredSequence=Sequence;
	return true;
}

bool FESGActionMirror::Accept(const FESGActionView& Update)
{
	if (!ESGActionView::Valid(Update) || Active!=Update.Grant || Update.Revision<RequiredRevision ||
		Update.Sequence<RequiredSequence || (Update.Revision==RequiredRevision && Update.Sequence!=RequiredSequence) ||
		Update.Revision<Latest.Revision || Update.ActionRevision<Latest.ActionRevision ||
		Update.Sequence<Latest.Sequence || Update.Pulse<Latest.Pulse) return false;
	if (Latest.Grant.IsValid())
	{
		const bool SameAction=Update.ActionRevision==Latest.ActionRevision;
		if (SameAction && (Update.Phase!=Latest.Phase || Update.Sequence!=Latest.Sequence || Update.Pulse!=Latest.Pulse))
			return false;
		if (!SameAction && (Update.Revision==Latest.Revision || Latest.Phase!=EESGActionPhase::Active)) return false;
	}
	Latest=Update;
	return true;
}

bool FESGActionMirror::Current(FESGActionView& Out) const
{
	Out={};
	if (!Active.IsValid() || Latest.Grant!=Active || Latest.Revision<RequiredRevision || Latest.Sequence<RequiredSequence)
		return false;
	Out=Latest;
	return true;
}
