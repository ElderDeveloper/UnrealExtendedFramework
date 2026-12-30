// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "ESGWorld.h"

// What a player's client may draw from the shared state of Rules. Every view answers for C.Issuer alone. It holds
// only what a definition declares as visible, and it does not tell that there is more.
namespace ESG::Views
{
using namespace ESG::World;

static const FRow* Family(const FContext& C, const TCHAR* Name)
{
	const FRow* Rules = Obj(*C.Root, TEXT("rules"));
	return Rules ? Obj(*Rules, Name) : nullptr;
}

/** Declared facts and words of one holder, by default the own ones. */
static bool Facts(FContext& C, const FRow& A)
{
	const FString Owner = Str(A, TEXT("owner"), C.Issuer);
	const FRow* Types = Family(C, TEXT("fact_types"));
	const FRow* AllFacts = Family(C, TEXT("facts"));
	const FRow* AllWords = Family(C, TEXT("words"));
	const FRow* Numbers = AllFacts ? Obj(*AllFacts, Owner) : nullptr;
	const FRow* Texts = AllWords ? Obj(*AllWords, Owner) : nullptr;
	auto Values = MakeShared<FRow>();
	if (Types)
		for (const auto& Pair : Types->Values)
		{
			const FRow& Type = *AsRow(Pair.Value);
			const FString Audience = Str(Type, TEXT("visible"));
			if (Audience != TEXT("all") && (Audience != TEXT("holder") || Owner != C.Issuer)) continue;
			const bool bText = Str(Type, TEXT("type")) == TEXT("text");
			const FRow* Held = bText ? Texts : Numbers;
			if (const auto Value = Held ? Held->TryGetField(Pair.Key) : nullptr) Values->SetField(Pair.Key, Value);
			else if (const auto Default = Type.TryGetField(TEXT("default"))) Values->SetField(Pair.Key, Default);
			else if (bText) Values->SetStringField(Pair.Key, TEXT(""));
			else Values->SetNumberField(Pair.Key, 0);
		}
	C.Output->SetStringField(TEXT("owner"), Owner);
	C.Output->SetObjectField(TEXT("facts"), Values);
	return true;
}

/** Every setting that its writer made public, with its present value. */
static bool Settings(FContext& C, const FRow&)
{
	auto Values = MakeShared<FRow>();
	if (const FRow* All = Family(C, TEXT("settings")))
		for (const auto& Pair : All->Values)
		{
			if (!Bool(*AsRow(Pair.Value), TEXT("public"))) continue;
			FContext Read;
			Read.Root = C.Root;
			Read.Issuer = C.Issuer;
			Read.Now = C.Now;
			FRow Question;
			Question.SetStringField(TEXT("key"), Pair.Key);
			if (Read.Run(TEXT("rule_setting_read"), Question)) Values->SetField(Pair.Key, Read.Output->TryGetField(TEXT("value")));
		}
	C.Output->SetObjectField(TEXT("settings"), Values);
	return true;
}

/** The own plans for later: what runs, what waits and what can be collected. */
static bool Jobs(FContext& C, const FRow&)
{
	auto Own = MakeShared<FRow>();
	if (const FRow* All = Family(C, TEXT("jobs")))
		for (const auto& Pair : All->Values)
		{
			const FRow& Job = *AsRow(Pair.Value);
			if (Str(Job, TEXT("issuer")) != C.Issuer) continue;
			auto Row = MakeShared<FRow>();
			for (const TCHAR* Field : {TEXT("status"), TEXT("clock"), TEXT("line"), TEXT("due"), TEXT("remaining"), TEXT("completed"), TEXT("units"), TEXT("generation")})
				if (const auto Value = Job.TryGetField(Field)) Row->SetField(Field, Value);
			Own->SetObjectField(Pair.Key, Row);
		}
	C.Output->SetObjectField(TEXT("jobs"), Own);
	return true;
}

/** One group: the own membership, and the roster for those who may see it. */
static bool Group(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("group"));
	const FRow* Groups = Family(C, TEXT("groups"));
	const FRow* Members = Groups ? Obj(*Groups, Key) : nullptr;
	const FRow* Types = Family(C, TEXT("group_types"));
	const FRow* Type = Types ? Obj(*Types, Key) : nullptr;
	const FString Audience = Type ? Str(*Type, TEXT("visible"), TEXT("members")) : FString(TEXT("members"));
	const bool bInside = Members && Members->HasField(C.Issuer);
	if (!Members || (!bInside && Audience != TEXT("all"))) return C.Fail(TEXT("private"));
	C.Output->SetBoolField(TEXT("member"), bInside);
	if (Audience == TEXT("host")) return true;
	const FRow* Rosters = Family(C, TEXT("rosters"));
	const FRow* Roster = Rosters ? Obj(*Rosters, Key) : nullptr;
	const FRow* Roles = Roster ? Obj(*Roster, TEXT("roles")) : nullptr;
	auto List = MakeShared<FRow>();
	for (const auto& Pair : Members->Values) List->SetStringField(FString(*Pair.Key), Roles ? Str(*Roles, FString(*Pair.Key)) : FString());
	C.Output->SetObjectField(TEXT("members"), List);
	if (Type) C.Output->SetNumberField(TEXT("capacity"), Int(*Type, TEXT("capacity")));
	return true;
}

/** Open offers to the viewer. Terms are what the host wrote for the eyes of the parties. */
static bool Offers(FContext& C, const FRow&)
{
	auto Own = MakeShared<FRow>();
	if (const FRow* All = Family(C, TEXT("quotes")))
		for (const auto& Pair : All->Values)
		{
			const FRow& Quote = *AsRow(Pair.Value);
			const FRow* Consent = Obj(Quote, TEXT("consent"));
			if (!Consent || !Consent->HasField(C.Issuer) || Quote.HasField(TEXT("closed")) || Int(Quote, TEXT("expires")) <= C.Now) continue;
			auto Row = MakeShared<FRow>();
			Row->SetNumberField(TEXT("revision"), Int(Quote, TEXT("revision")));
			Row->SetNumberField(TEXT("expires"), Int(Quote, TEXT("expires")));
			Row->SetObjectField(TEXT("consent"), Clone(*Consent));
			if (const FRow* Terms = Obj(Quote, TEXT("terms"))) Row->SetObjectField(TEXT("terms"), Clone(*Terms));
			Own->SetObjectField(Pair.Key, Row);
		}
	C.Output->SetObjectField(TEXT("offers"), Own);
	return true;
}

/** Open debts of the viewer and the ones that others owe the viewer. */
static bool Debts(FContext& C, const FRow&)
{
	auto Own = MakeShared<FRow>();
	if (const FRow* All = Family(C, TEXT("debts")))
		for (const auto& Pair : All->Values)
		{
			const FRow& Debt = *AsRow(Pair.Value);
			if (Debt.HasField(TEXT("closed_at")) || (Str(Debt, TEXT("owner")) != C.Issuer && Str(Debt, TEXT("beneficiary")) != C.Issuer)) continue;
			auto Row = MakeShared<FRow>();
			for (const TCHAR* Field : {TEXT("owner"), TEXT("beneficiary"), TEXT("asset"), TEXT("balance"), TEXT("due"), TEXT("cap")})
				if (const auto Value = Debt.TryGetField(Field)) Row->SetField(Field, Value);
			Own->SetObjectField(Pair.Key, Row);
		}
	C.Output->SetObjectField(TEXT("debts"), Own);
	return true;
}

/** Totals of one registered event type for the viewer, over everything and by subject. */
static bool Totals(FContext& C, const FRow& A)
{
	const FString Name = Str(A, TEXT("type")), Prefix = Name + TEXT("/") + C.Issuer + TEXT("/");
	const FRow* Types = Family(C, TEXT("event_types"));
	const FRow* Type = Types ? Obj(*Types, Name) : nullptr;
	if (!Type || Str(*Type, TEXT("visible")) != TEXT("holder")) return C.Fail(TEXT("private"));
	auto Subjects = MakeShared<FRow>();
	for (const TCHAR* Measure : {TEXT("events"), TEXT("quantity"), TEXT("signed")}) C.Output->SetNumberField(Measure, 0);
	if (const FRow* All = Family(C, TEXT("totals")))
		for (const auto& Pair : All->Values)
		{
			if (!FString(*Pair.Key).StartsWith(Prefix, ESearchCase::CaseSensitive)) continue;
			const FString Select = FString(*Pair.Key).Mid(Prefix.Len());
			// What was recorded with proof stands in rows of its own, and what was only reported in one for the person.
			auto AddTo = [](FRow& Sum, const FRow& More)
			{
				for (const TCHAR* Measure : {TEXT("events"), TEXT("quantity"), TEXT("signed")})
					Sum.SetNumberField(Measure, Int(Sum, Measure) + Int(More, More.HasField(Measure) ? Measure : TEXT("quantity")));
			};
			if (Select == TEXT("all") || Select == TEXT("~")) AddTo(*C.Output, *AsRow(Pair.Value));
			else if (Select.StartsWith(TEXT("one/"))) AddTo(Ensure(*Subjects, Select.Mid(4)), *AsRow(Pair.Value));
			if (const FRow* By = Select == TEXT("~") ? Obj(*AsRow(Pair.Value), TEXT("by")) : nullptr)
				for (const auto& One : By->Values) AddTo(Ensure(*Subjects, FString(*One.Key)), *Obj(*By, FString(*One.Key)));
		}
	C.Output->SetObjectField(TEXT("subjects"), Subjects);
	return true;
}
}

void RegisterESGRuleViews()
{
	FESGContext::Register(TEXT("rules"), TEXT("rule_facts_view"), &ESG::Views::Facts, TEXT("view owner:id? > owner:id facts:object"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_settings_view"), &ESG::Views::Settings, TEXT("view live > settings:object"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_jobs_view"), &ESG::Views::Jobs, TEXT("view > jobs:object"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_group_view"), &ESG::Views::Group, TEXT("view group:id > member:bool members:object? capacity:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_offers_view"), &ESG::Views::Offers, TEXT("view live > offers:object"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_debts_view"), &ESG::Views::Debts, TEXT("view > debts:object"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_totals_view"), &ESG::Views::Totals, TEXT("view type:id > events:int quantity:int signed:int subjects:object"));
}
