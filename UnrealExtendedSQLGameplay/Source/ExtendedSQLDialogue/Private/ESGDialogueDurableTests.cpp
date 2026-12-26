// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueDurableTest, "UnrealExtendedSQLGameplay.Dialogue.PrivateFare",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueDurableTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("crew");
	R.Issuer = TEXT("ada");
	auto Send = [&](const FString& Key, const FString& Plan, bool bAccept = true)
	{
		R.Request = Key;
		R.Input = Plan;
		const auto Result = DB.Run(R);
		TestEqual(Key + TEXT(" ") + Result.Reason, Result.bAccepted, bAccept);
		return Result;
	};
	Send(TEXT("fund"), TEXT(R"({"do":"rule_fact","owner":"bo","key":"gold","value":7})"));
	Send(TEXT("cross"), TEXT(R"({"do":"dialogue_start","session":"cross","membership":"a",
		"members":[{"player":"bo","membership":"b"},{"player":"cam","membership":"c"}],
		"nodes":{"start":{"type":"start","next":"fare"},
			"fare":{"type":"line","decides":"vote","timeout":100,"options":["pay","walk"]},
			"pay":{"type":"option","button":"boat","price":{"payer":"bo","key":"gold","amount":5},"next":"ticket"},
			"walk":{"type":"option","button":"road","next":"end"},
			"ticket":{"type":"step","actions":[{"do":"rule_change","key":"tickets","amount":1}],"next":"end"},
			"end":{"type":"end","complete":true}}})"));
	Send(TEXT("first"), TEXT(R"({"do":"dialogue_choose","session":"cross","membership":"a","step":2,"offer":1,"edge":"pay"})"));
	R.Now = 42;
	Send(TEXT("new_offer"), TEXT(R"({"do":"dialogue_refresh","session":"cross","step":2,"offer":1})"));
	const auto View = Send(TEXT("view"), TEXT(R"({"do":"dialogue_view","session":"cross"})"));
	TestEqual(TEXT("Original clock"), Int(*Parse(View.Output), TEXT("ends_at")), int64(100));
	Send(TEXT("old_button"), TEXT(R"({"do":"dialogue_choose","session":"cross","membership":"a","step":2,"offer":1,"edge":"pay"})"), false);
	R.Issuer = TEXT("dee");
	const auto Listen = Send(TEXT("listen"), TEXT(R"({"do":"dialogue_join","session":"cross","membership":"d"})"));
	TestEqual(TEXT("Late arrival listens"), Arr(*Parse(Listen.Output), TEXT("options")).Num(), 0);
	R.Issuer = TEXT("bo");
	Send(TEXT("vote"), TEXT(R"({"do":"dialogue_choose","session":"cross","membership":"b","step":2,"offer":2,"edge":"pay"})"));
	R.Issuer = TEXT("cam");
	const auto Waiting = Send(TEXT("vote"), TEXT(R"({"do":"dialogue_choose","session":"cross","membership":"c","step":2,"offer":2,"edge":"walk"})"));
	TestEqual(TEXT("Revoked ballot is absent"), Str(*Parse(Waiting.Output), TEXT("phase")), FString(TEXT("waiting")));
	R.Issuer = TEXT("ada");
	const auto Proposal = Send(TEXT("vote"), TEXT(R"({"do":"dialogue_choose","session":"cross","membership":"a","step":2,"offer":2,"edge":"pay"})"));
	TestEqual(TEXT("Ballots cannot pay"), Str(*Parse(Proposal.Output), TEXT("phase")), FString(TEXT("confirming")));
	TestFalse(TEXT("Payer terms private"), Parse(Proposal.Output)->HasField(TEXT("amount")));
	Send(TEXT("forged"), TEXT(R"({"do":"dialogue_confirm","session":"cross","membership":"a","step":2,"offer":3,"accept":true})"), false);
	if (!DB.Reopen()) return false;
	R.Issuer = TEXT("bo");
	const auto Terms = Send(TEXT("terms"), TEXT(R"({"do":"dialogue_join","session":"cross","membership":"b"})"));
	TestEqual(TEXT("Payer recovers personal quote"), Int(*Parse(Terms.Output), TEXT("amount")), int64(5));
	const TCHAR* Accept = TEXT(R"({"do":"dialogue_confirm","session":"cross","membership":"b","step":2,"offer":3,"accept":true})");
	Send(TEXT("pay"), Accept);
	if (!DB.Reopen()) return false;
	const auto Replay = Send(TEXT("pay"), Accept);
	TestTrue(TEXT("Restore receipt with no additional events"), Replay.bReplay && Replay.Events.IsEmpty());
	const auto Wallet = Send(TEXT("wallet"), TEXT(R"({"do":"rule_read","key":"gold"})"));
	const auto Tickets = Send(TEXT("tickets"), TEXT(R"({"do":"rule_read","key":"tickets"})"));
	TestEqual(TEXT("One debit"), Int(*Parse(Wallet.Output), TEXT("value")), int64(2));
	TestEqual(TEXT("One ticket"), Int(*Parse(Tickets.Output), TEXT("value")), int64(1));
	return true;
}
#endif
