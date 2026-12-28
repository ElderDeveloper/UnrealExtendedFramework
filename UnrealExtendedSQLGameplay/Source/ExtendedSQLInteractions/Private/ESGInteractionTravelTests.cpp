// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTransfer.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionJourney, TEXT("UnrealExtendedSQLGameplay.Interactions.JourneyWithAnOpenStake"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGInteractionJourney::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	ESG::Tests::FSQLFixture Db(*this);
	if (!Db.Open()) return false;
	FESGTransferPolicy Policy;
	Policy.Trust = Policy.Disclose = [](const FESGTransfer&) { return true; };
	UseDeclaredTravel(Policy, true);
	FESGTransfer T;
	T.Player = TEXT("alice");
	T.Character = TEXT("pilot");
	T.Origin = TEXT("home");
	T.Destination = TEXT("harbor");
	T.TransferId = TEXT("trip");
	T.Catalog = TEXT("catalog_1");
	T.Checkpoint = T.ProfileRevision = 1;
	const auto Depart = [&](const TCHAR* Key, const TCHAR* Refusal = TEXT(""))
	{
		T.Stage = EStage::Depart;
		T.Request = Key;
		auto Reply = MakeShared<FESGResult>();
		SubmitTransfer(Db.Db.ToSharedRef(), T, Policy, [Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
		Db.Drain();
		TestEqual(FString(Key) + TEXT(" is refused with"), Reply->Reason, FString(Refusal));
		TestEqual(FString(Key) + TEXT(" is accepted"), Reply->bAccepted, !*Refusal);
		return Parse(Reply->Output);
	};
	const auto Do = [&](const TCHAR* Key, const TCHAR* Body, const TCHAR* Issuer = TEXT("alice"))
	{
		FESGRequest R;
		R.Scope = TEXT("home");
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Body;
		const auto Reply = Db.Run(R);
		TestTrue(FString(Key) + TEXT(" ") + Reply.Reason, Reply.bTerminal && Reply.bAccepted);
		return Parse(Reply.Output);
	};
	Do(TEXT("world"), TEXT(R"({"do":[{"do":"rule_fact_define","key":"gold","revision":0,"min":0,"travels":"replace"},
		{"do":"rule_fact","key":"gold","value":100,"owner":"alice"},
		{"do":"interaction_register","object":"lock","state":"shut","verbs":{"pick":{"state":"shut","hold":1000,"reserve":[{"do":"rule_change","key":"gold","amount":-50}],"refund":[{"do":"rule_change","key":"gold","amount":50}]}}},
		{"do":"interaction_register","object":"chair","state":"free","capacity":1,"verbs":{"sit":{"state":"free","session_ttl":60000,"session_actions":{}}}}]})"), TEXT("host"));
	Do(TEXT("hold"), TEXT(R"({"do":"interaction_begin","attempt":"pick_1","verb":"pick","object":"lock","generation":1,"revision":1,"binding":1,"verified":true})"));
	Do(TEXT("sit"), TEXT(R"({"do":"interaction_begin","attempt":"seat","verb":"sit","object":"chair","generation":1,"revision":1,"binding":1,"verified":true})"));
	// The stake is neither in the purse nor in the luggage, so the journey names what has to end first.
	Depart(TEXT("too_early"), TEXT("open_use_pick_1"));
	TestEqual(TEXT("The hold ends with its refund"), Int(*Do(TEXT("let_go"), TEXT(R"({"do":[{"do":"interaction_cancel","attempt":"pick_1","fence":1},{"do":"rule_read","key":"gold"}]})")), TEXT("value")), int64(100));
	const auto Left = Depart(TEXT("leave"));
	TestTrue(TEXT("All of the gold travels"), Str(*Left, TEXT("payload")).Contains(TEXT("\"gold\":100")));
	// A place without a stake is simply free again.
	TestEqual(TEXT("The chair does not wait for a traveller"), Int(*Do(TEXT("look"), TEXT(R"({"do":"interaction_inspect","object":"chair"})"), TEXT("host")), TEXT("used"), -1), int64(0));
	return true;
}
#endif
