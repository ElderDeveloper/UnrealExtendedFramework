// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeRows,"UnrealExtendedSQLGameplay.Attributes.TypedRowsSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGAttributeRows::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	auto Check = [&](const TCHAR* Description, const TCHAR* Query)
	{
		auto Answer = MakeShared<FESQLResult>();
		FESQLStatement Q;
		Q.Sql = Query;
		T.Db->Read(MoveTemp(Q),[Answer](FESQLResult Data){ *Answer=MoveTemp(Data); });
		T.Drain();
		return TestTrue(FString(Description)+TEXT(" ")+Answer->Message,Answer->IsSuccess() &&
			Answer->Rows.Num()==1 && Answer->Rows[0].Num()==1 && Answer->Rows[0][0].IntegerValue==1);
	};
	const TCHAR* Start = TEXT(R"({"do":[
		{"do":"attribute_add","owner":"wolf","attributes":{
			"claw":{"amount":1.125},
			"token":{"kind":"pool","whole":true,"amount":0,"maximum":5}}},
		{"do":"attribute_modify","owner":"wolf","source":"badge","parts":[
			{"attribute":"claw","amount":0.25,"key":"bonus","op":"add"}]}]})");
	if (!T.Send(TEXT("join"),Start).bAccepted || !T.Reopen()) return false;
	if (!Check(TEXT("each number has one authority and zero units survive"),
		TEXT(R"SQL(SELECT (SELECT count(*) FROM attribute_owner WHERE owner='wolf' AND generation=1 AND changes=2
		AND json_extract(body,'$.attributes')='{}' AND json_extract(body,'$.sources')='{}'
		AND json_type(body,'$.changes') IS NULL AND json_type(body,'$.generation') IS NULL)=1
		AND (SELECT count(*) FROM attribute_value WHERE field='claw' AND amount=1.375 AND rounded=1.375
		AND units IS NULL AND share IS NULL AND json_type(body,'$.amount') IS NULL AND json_type(body,'$.changes') IS NULL)=1
		AND (SELECT count(*) FROM attribute_value WHERE field='token' AND amount=0 AND units=0 AND share=0)=1
		AND (SELECT count(*) FROM attribute_source WHERE owner='wolf' AND source='badge' AND sequence=1
		AND json_type(body,'$.sequence') IS NULL AND json_extract(body,'$.parts[0].key')='bonus')=1
		AND NOT EXISTS(SELECT 1 FROM rule_record WHERE module='attributes' AND family='owners'))SQL"))) return false;
	auto Replay=T.Send(TEXT("join"),Start);
	TestTrue(TEXT("reopen replays the receipt"),Replay.bReplay && Replay.Revision==1);
	const auto Rejected=T.Send(TEXT("denied"),TEXT(R"({"do":[
		{"do":"attribute_modify","owner":"wolf","source":"badge","parts":[]},
		{"do":"attribute_change","owner":"wolf","generation":2,"attribute":"token","amount":1}]})"),0,TEXT("stale_owner"));
	TestTrue(TEXT("refusal has no effects"),Rejected.Revision==1 && Rejected.Events.IsEmpty());
	if (!T.Reopen()) return false;
	const auto Read=T.Send(TEXT("read"),TEXT(R"({"do":"attribute_amount","owner":"wolf","attribute":"claw"})"));
	TestTrue(TEXT("fraction and owner revision restored"),Num(*Parse(Read.Output),TEXT("amount"))==1.375 &&
		Int(*Parse(Read.Output),TEXT("owner_revision"))==2);
	T.Send(TEXT("take"),TEXT(R"({"do":"attribute_modify","owner":"wolf","source":"badge","parts":[]})"));
	Check(TEXT("source removed without deleting the owner"),TEXT("SELECT NOT EXISTS(SELECT 1 FROM attribute_source) AND "
		"(SELECT amount FROM attribute_value WHERE field='claw')=1.125"));
	T.Send(TEXT("replace"),TEXT(R"({"do":[
		{"do":"attribute_remove","owner":"wolf"},
		{"do":"attribute_add","owner":"wolf","attributes":{"token":{"amount":2.5}}}]})"));
	if (!T.Reopen()) return false;
	Check(TEXT("identity replacement clears retired fields and stale units"),
		TEXT("SELECT (SELECT generation FROM attribute_owner WHERE owner='wolf')=2 AND (SELECT count(*) FROM attribute_value)=1 "
		"AND (SELECT amount=2.5 AND units IS NULL AND share IS NULL FROM attribute_value WHERE field='token')"));
	T.Send(TEXT("leave"),TEXT(R"({"do":"attribute_remove","owner":"wolf"})"));
	return Check(TEXT("no orphan rows after removal"),TEXT("SELECT NOT EXISTS(SELECT 1 FROM attribute_owner) "
		"AND NOT EXISTS(SELECT 1 FROM attribute_value) AND NOT EXISTS(SELECT 1 FROM attribute_source)"));
}
#endif
