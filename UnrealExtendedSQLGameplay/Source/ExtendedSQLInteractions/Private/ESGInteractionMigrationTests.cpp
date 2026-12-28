// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ESG::Interactions::Tests
{
/** A scope as the first release left it: one bank for all places, one row per attempt for good, a queue of open
 * claims and the usage inside the object. Alice holds a press on the desk, and Bob has one of two seats. */
static const TCHAR* const FirstRelease = TEXT(R"({"interactions":{
	"activations":{"h":{"closed":false,"fence":3,"holder":"alice","input":{},"ready":40,"tap":""},"a2":{"closed":true,"fence":2,"holder":"alice","tap":"edit"}},
	"attempts":{
		"a2":{"ancestors":"","attempt":"a2","binding":1,"cycle":1,"expiry":110,"fence":2,"finished":20,"generation":1,"grant":3,"holder":"alice","limit":110,"object":"desk","part":"","quote":"",
			"ready":20,"result":"ready","revision":1,"role":"clerk","slot":"pen","start":10,"status":"committed","verb":"edit","won":true},
		"h":{"ancestors":"","attempt":"h","binding":1,"earlier":"","expiry":130,"fence":3,"generation":1,"grant":3,"holder":"alice","later":"s","limit":130,"object":"desk","part":"","quote":"","ready":40,
			"revision":2,"role":"clerk","slot":"stamp","start":30,"status":"open","verb":"stamp"},
		"s":{"ancestors":"","attempt":"s","binding":1,"earlier":"h","expiry":500,"fence":4,"generation":1,"grant":0,"holder":"bob","limit":500,"object":"bench","part":"","quote":"","ready":31,
			"revision":1,"role":"","slot":"","start":31,"status":"session","verb":"sit","result":"ready","won":true,"cycle":1,"finished":31}},
	"bank":{"buckets":{"desk":{"capacity":1,"generation":1,"used":1},"bench":{"capacity":1,"generation":1,"used":0},"seats":{"capacity":2,"generation":1,"used":1}},
		"leases":{"h":{"costs":{"desk":1},"fence":3,"holder":"alice","until":130},"s":{"costs":{"seats":1},"fence":4,"holder":"bob","until":500}},"sequence":4},
	"instances":{
		"desk":{"access_revision":3,"audience":{"alice":"clerk"},"binding":1,"cycle":1,"generation":1,"grants":{"alice":3},"kind":"logical","object":"desk","offer_ttl":1000,"revision":2,"state":"ready",
			"usage":{"alice":{"edit":{"count":1,"next":20,"period":0}}},
			"verbs":{"edit":{"role":"clerk","slot":"pen","state":"ready","quota":2},"stamp":{"hold":10,"role":"clerk","slot":"stamp","state":"ready","ttl":100,"actions":[{"do":"rule_change","key":"stamps","amount":1}],
				"refund":[{"do":"rule_change","key":"back","amount":1}]}}},
		"bench":{"binding":1,"cycle":1,"generation":1,"kind":"logical","object":"bench","revision":1,"state":"ready","verbs":{"sit":{"state":"ready","costs":{"seats":1},"session_ttl":469,"session_actions":{}}}},
		"gone":{"binding":1,"cycle":1,"generation":2,"kind":"logical","object":"gone","removed":true,"revision":4,"state":"ready","usage":{"alice":{"use":{"count":5}}},"verbs":{}}},
	"pending":{"head":"h","size":2,"tail":"s"}}})");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionsFirstRelease, TEXT("UnrealExtendedSQLGameplay.Interactions.FirstRelease"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionsFirstRelease::RunTest(const FString&)
{
	using namespace ESG;
	World::FFixture T{*this};
	const auto Begin = [&T] { T.State = Parse(Interactions::Tests::FirstRelease); };
	const auto Rows = [&T](const TCHAR* Name) { const auto* State = Obj(*T.State, TEXT("interactions")); return State ? Obj(*State, Name) : nullptr; };

	// Questions answer from the old rows and leave them alone.
	Begin();
	T.Execute(TEXT(R"({"do":"interaction_read","object":"desk"})"), 35);
	TestTrue(TEXT("Object of the first release"), Str(*T.Result, TEXT("state")) == TEXT("ready") && Int(*T.Result, TEXT("revision")) == 2);
	T.Execute(TEXT(R"({"do":"interaction_outcome","attempt":"a2"})"), 35);
	TestEqual(TEXT("A finished use keeps its answer"), Str(*T.Result, TEXT("status")), FString(TEXT("committed")));
	T.Execute(TEXT(R"({"do":"interaction_occupancy","object":"desk"})"), 35);
	TestTrue(TEXT("The held place counts"), Int(*T.Result, TEXT("used")) == 1 && Int(*T.Result, TEXT("own")) == 1);
	TestTrue(TEXT("Nothing converted by reading"), Rows(TEXT("bank")) && !Rows(TEXT("usage")));

	// A press that was held over the update is released under its old number.
	T.Execute(TEXT(R"({"do":"interaction_input","activation":"h","edge":"release","verified":true,"role":"clerk","slot":"stamp"})"), 41);
	TestEqual(TEXT("Released after the update"), Str(*T.Result, TEXT("status")), FString(TEXT("committed")));
	T.Execute(TEXT(R"({"do":"rule_read","key":"stamps"})"), 41);
	TestEqual(TEXT("Paid once"), Int(*T.Result, TEXT("value")), int64(1));
	T.Execute(TEXT(R"({"do":"interaction_input","activation":"h","edge":"release","verified":true,"role":"clerk","slot":"stamp"})"), 41, TEXT("alice"), TEXT("closed_input"));

	// One old use counts against the quota of two.
	const FString Use = TEXT(R"({"do":"interaction_offers","object":"desk","slot":"pen","verified":true})");
	for (const TCHAR* Key : {TEXT("n1"), TEXT("n2")})
	{
		T.Execute(Use, 45);
		const auto* Tap = Obj(*T.Result, TEXT("tap"));
		const bool bFree = Tap && !Bool(*Tap, TEXT("disabled"));
		TestEqual(FString(TEXT("Quota with the use of the old save, ")) + Key, bFree, FCString::Strcmp(Key, TEXT("n1")) == 0);
		if (!bFree) break;
		T.Execute(FString::Printf(TEXT(R"({"do":"interaction_input","activation":"%s","edge":"press","object":"desk","slot":"pen","generation":1,"revision":%lld,"binding":1,"verified":true,"tap":"edit","tap_offer":"%s"})"), Key, Int(*T.Result, TEXT("revision")), *Str(*Tap, TEXT("offer"))), 45);
	}

	// Opening the world converts what is left, ends what no player holds any more and forgets the old rows.
	Begin();
	T.Execute(TEXT(R"({"do":"rule_open","session":"next"})"), 50, TEXT("host"));
	for (const TCHAR* Name : {TEXT("bank"), TEXT("activations"), TEXT("pending")}) TestNull(FString(TEXT("Old rows gone: ")) + Name, Rows(Name));
	T.Execute(TEXT(R"({"do":"interaction_outcome","attempt":"h"})"), 50);
	TestEqual(TEXT("The press ended with its session"), Str(*T.Result, TEXT("status")), FString(TEXT("cancelled")));
	T.Execute(TEXT(R"({"do":"rule_read","key":"back"})"), 50);
	TestEqual(TEXT("Its reservation came back once"), Int(*T.Result, TEXT("value")), int64(1));
	T.Execute(TEXT(R"({"do":"interaction_occupancy","object":"bench"})"), 50);
	TestEqual(TEXT("Nobody sits there"), Int(*T.Result, TEXT("used")), int64(0));
	T.Restart();
	// The shared resource keeps its two seats, and the count of fences goes on.
	for (int32 Seat = 0; Seat < 2; ++Seat)
	{
		const FString Who = FString::Printf(TEXT("guest_%d"), Seat);
		T.Execute(FString::Printf(TEXT(R"({"do":"interaction_begin","attempt":"sit_%d","verb":"sit","object":"%s","generation":1,"revision":1,"binding":1,"verified":true})"), Seat, Seat ? TEXT("stool") : TEXT("bench")), 60, Who, Seat ? TEXT("unknown_object") : TEXT(""));
		if (!Seat) TestEqual(TEXT("Next fence"), Int(*T.Result, TEXT("fence")), int64(5));
	}
	T.Execute(TEXT(R"({"do":"interaction_inspect","object":"gone"})"), 60, TEXT("host"));
	TestTrue(TEXT("A removed object keeps only its mark"), Bool(*T.Result, TEXT("removed")) && Int(*T.Result, TEXT("generation")) == 2);
	return true;
}
#endif
