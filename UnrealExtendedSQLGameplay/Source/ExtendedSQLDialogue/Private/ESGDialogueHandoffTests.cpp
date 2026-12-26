// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueUncertainHandoffTest, "UnrealExtendedSQLGameplay.Dialogue.UncertainHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueUncertainHandoffTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("start"), TEXT(R"({"do":[{"do":"rule_fact","key":"gold","value":19},
		{"do":"dialogue_start","session":"service","membership":"a","members":[{"player":"bo","membership":"b"}],"nodes":{
			"start":{"type":"start","next":"trade"},
			"trade":{"type":"step","service":"shop","operation":"ticket","external":true,"next":"end"},
			"end":{"type":"end","complete":true}}}]})"));
	DB.Send(TEXT("dispatch"), TEXT(R"({"do":"dialogue_dispatch","session":"service","step":2,"offer":0,"service_revision":1,
		"service":"shop","operation":"ticket","dispatch":"original"})"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("frozen"), TEXT(R"({"do":"dialogue_transfer","session":"service","step":2,"offer":0,"service_revision":1,
		"membership":"a","to":"bo"})"), 0, TEXT("transfer_denied"));
	DB.Send(TEXT("unconfirmed"), TEXT(R"({"do":"dialogue_reconcile","session":"service","step":2,"offer":0,"service_revision":1,
		"service":"shop","operation":"ticket","dispatch":"original","not_applied":false})"), 0, TEXT("invalid_service"));
	DB.Send(TEXT("clear"), TEXT(R"({"do":"dialogue_reconcile","session":"service","step":2,"offer":0,"service_revision":1,
		"service":"shop","operation":"ticket","dispatch":"original","not_applied":true})"));
	DB.Send(TEXT("handoff"), TEXT(R"({"do":"dialogue_transfer","session":"service","step":2,"offer":1,"service_revision":2,
		"membership":"a","to":"bo"})"));
	DB.Send(TEXT("old"), TEXT(R"({"do":"dialogue_resume","session":"service","step":2,"offer":0,"service_revision":1,
		"service":"shop","operation":"ticket","dispatch":"original","receipt":"wrong"})"), 0, TEXT("stale_offer"));
	DB.Send(TEXT("retry_dispatch"), TEXT(R"({"do":"dialogue_dispatch","session":"service","step":2,"offer":2,"service_revision":3,
		"service":"shop","operation":"ticket","dispatch":"retry"})"));
	const TCHAR* Commit = TEXT(R"({"do":[{"do":"rule_change","key":"gold","amount":-5},
		{"do":"dialogue_resume","session":"service","step":2,"offer":2,"service_revision":3,
		"service":"shop","operation":"ticket","dispatch":"retry","receipt":"paid_once"}]})");
	DB.Send(TEXT("pay"), Commit);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Unknown acknowledgement recovered"), DB.Send(TEXT("pay"), Commit).bReplay);
	DB.Send(TEXT("double"), Commit, 0, TEXT("invalid_service"));
	const TCHAR* View = TEXT(R"({"do":"dialogue_view","session":"service"})");
	TestFalse(TEXT("Revoked controller cannot read receipt"), Parse(DB.Send(TEXT("old_view"), View).Output)->HasField(TEXT("receipt")));
	const auto Reconnect = DB.Send(TEXT("return"), TEXT(R"({"do":"dialogue_join","session":"service","membership":"b"})"), 0, TEXT(""), TEXT("bo"));
	TestEqual(TEXT("Successor sees settled result"), Str(*Parse(Reconnect.Output), TEXT("receipt")), FString(TEXT("paid_once")));
	const TCHAR* Continue = TEXT(R"({"do":"dialogue_continue","session":"service","membership":"b","step":2,"offer":2,"service_revision":3})");
	DB.Send(TEXT("accept"), Continue, 0, TEXT(""), TEXT("bo"));
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Lost final acknowledgement"), DB.Send(TEXT("accept"), Continue, 0, TEXT(""), TEXT("bo")).bReplay);
	const auto Receipt = DB.Send(TEXT("history"), View, 0, TEXT(""), TEXT("bo"));
	TestEqual(TEXT("Receipt readable after close"), Str(*Parse(Receipt.Output), TEXT("receipt")), FString(TEXT("paid_once")));
	TestEqual(TEXT("Exactly one charge"), Int(*Parse(DB.Send(TEXT("wallet"), TEXT(R"({"do":"rule_read","key":"gold"})")).Output), TEXT("value")), int64(14));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueGuardedRefusalTest, "UnrealExtendedSQLGameplay.Dialogue.GuardedRefusal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueGuardedRefusalTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("full"), TEXT(R"({"do":"dialogue_start","session":"bag","membership":"a","nodes":{
		"start":{"type":"start","next":"ask"},"ask":{"type":"line","next":"exchange"},
		"exchange":{"type":"step","guard":{"key":"room"},"refused":"store","actions":[{"do":"rule_change","key":"tickets","amount":1}],"next":"end"},
		"store":{"type":"end","outcome":"storage"},"end":{"type":"end"}}})"));
	const auto Store = DB.Send(TEXT("store"), TEXT(R"({"do":"dialogue_continue","session":"bag","membership":"a","step":2,"offer":1})"));
	TestEqual(TEXT("Business refusal"), Str(*Parse(Store.Output), TEXT("outcome")), FString(TEXT("storage")));
	DB.Send(TEXT("admit"), TEXT(R"({"do":[{"do":"rule_fact","key":"room","value":1},
		{"do":"dialogue_start","session":"retry","membership":"b","nodes":{
			"start":{"type":"start","next":"ask"},"ask":{"type":"line","next":"exchange"},
			"exchange":{"type":"step","guard":{"key":"room"},"refused":"store","actions":[{"do":"rule_change","key":"tickets","amount":1},
				{"do":"rule_change","key":"gold","amount":-5}],"next":"end"},
			"store":{"type":"end","outcome":"storage"},"end":{"type":"end"}}}]})"));
	DB.Send(TEXT("failed"), TEXT(R"({"do":"dialogue_continue","session":"retry","membership":"b","step":2,"offer":1})"), 0, TEXT("insufficient"));
	if (!DB.Reopen()) return false;
	const auto View = DB.Send(TEXT("read"), TEXT(R"({"do":"dialogue_view","session":"retry"})"));
	TestEqual(TEXT("Failed command did not take business route"), Str(*Parse(View.Output), TEXT("phase")), FString(TEXT("waiting")));
	TestEqual(TEXT("No partial ticket"), Int(*Parse(DB.Send(TEXT("tickets"), TEXT(R"({"do":"rule_read","key":"tickets"})")).Output), TEXT("value")), int64(0));
	return true;
}
#endif
