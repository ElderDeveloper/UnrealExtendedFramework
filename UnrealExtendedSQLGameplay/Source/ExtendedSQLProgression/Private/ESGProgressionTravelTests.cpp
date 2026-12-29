// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"
#include "ESGTransfer.h"
#include "ESGWorld.h"

#if WITH_DEV_AUTOMATION_TESTS

/** Two worlds in two databases, and one character that goes from one to the other. */
struct FESGJourneyPlay
{
	using EStage = EESGTransferStage;
	FAutomationTestBase& Test;
	ESG::Tests::FSQLFixture Home, Abroad;
	FESGTransferPolicy Policy;
	FESGResult Confirmed;
	int32 Serial = 0;

	explicit FESGJourneyPlay(FAutomationTestBase& InTest) : Test(InTest), Home(InTest), Abroad(InTest)
	{
		Policy.Trust = [](const FESGTransfer&) { return true; };
		Policy.Disclose = [](const FESGTransfer&) { return true; };
		Policy.AllowCancel = [](const FESGTransfer&, FString& Evidence) { Evidence = TEXT("never_admitted"); return true; };
		ESG::UseDeclaredTravel(Policy);
	}
	static const TCHAR* World(bool bHome) { return bHome ? TEXT("home") : TEXT("harbor"); }
	TSharedRef<FJsonObject> Do(bool bHome, const FString& Plan, int64 Now = 0, const TCHAR* Refusal = TEXT(""))
	{
		FESGRequest R;
		R.Scope = World(bHome);
		R.Issuer = TEXT("host");
		Clock[bHome] = R.Now = FMath::Max(Clock[bHome], Now);
		R.Request = TEXT("step_") + LexToString(++Serial);
		R.Input = Plan;
		const auto Reply = (bHome ? Home : Abroad).Run(R);
		if (Reply.Reason != Refusal) Test.AddError(Plan.Left(160) + TEXT(" => ") + Reply.Reason + TEXT(" ") + Reply.Where + TEXT(", expected ") + Refusal);
		return ESG::Parse(Reply.Output);
	}
	int64 Ask(bool bHome, const FString& Plan, const TCHAR* Field, int64 Now = 0) { return ESG::Int(*Do(bHome, Plan, Now), Field, -1); }
	int64 Rank(bool bHome, const TCHAR* Basis, int64 Now = 0)
	{
		return Ask(bHome, FString::Printf(TEXT(R"({"do":"progression_rank","track":"talents","of":"ada","node":"power","basis":"%s"})"), Basis), TEXT("rank"), Now);
	}
	/** World time never goes back, so a look happens at the last known moment. */
	int64 Clock[2] = {};
	int64 Amount(bool bHome, const TCHAR* Name) { return Ask(bHome, FString::Printf(TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"%s"})"), Name), TEXT("amount")); }
	int64 Fact(bool bHome, const TCHAR* Key) { return Ask(bHome, FString::Printf(TEXT(R"({"do":"rule_read","owner":"ada","key":"%s"})"), Key), TEXT("value")); }

	/** One stage of a trip. The answer of the last one is what the next one brings. */
	FESGResult Go(const TCHAR* Trip, EStage Stage, int64 Checkpoint, int64 Writer, int64 Now, const TCHAR* Refusal = TEXT(""))
	{
		const bool bHome = Stage == EStage::Depart || Stage == EStage::Return || Stage == EStage::Cancel;
		FESGTransfer T;
		T.Player = TEXT("host");
		T.Character = TEXT("ada");
		T.Origin = World(true);
		T.Destination = World(false);
		T.TransferId = Trip;
		T.Catalog = TEXT("catalog_1");
		T.Request = FString::Printf(TEXT("%s_%d_%d"), Trip, int32(Stage), ++Serial);
		T.Stage = Stage;
		T.Checkpoint = T.ProfileRevision = Checkpoint;
		T.Writer = Writer;
		Clock[bHome] = T.Now = FMath::Max(Clock[bHome], Now);
		if (Stage != EStage::Depart && Stage != EStage::Export) T.Payload = ESG::Str(*ESG::Parse(Confirmed.Output), TEXT("payload"));
		auto Reply = MakeShared<FESGResult>();
		auto& Sql = bHome ? Home : Abroad;
		ESG::SubmitTransfer(Sql.Db.ToSharedRef(), T, Policy, [Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
		Sql.Drain();
		Test.TestTrue(FString::Printf(TEXT("Stage %d of %s: %s %s"), int32(Stage), Trip, *Reply->Reason, *Reply->Where), Reply->Reason == Refusal && Reply->bAccepted == !*Refusal);
		return *Reply;
	}
	static int64 WriterOf(const FESGResult& Reply) { return ESG::Int(*ESG::Parse(Reply.Output), TEXT("writer")); }
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionJourneyTest, "UnrealExtendedSQLGameplay.Progression.ACharacterTakesItsRanksAlong",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGProgressionJourneyTest::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	FESGJourneyPlay T(*this);
	if (!T.Home.Open() || !T.Abroad.Open()) return false;
	const TCHAR* Shared = TEXT(R"({"do":[{"do":"rule_fact_define","key":"gold","revision":0,"min":0,"travels":"replace"},{"do":"rule_fact_define","key":"might","revision":0,"travels":"replace"},
		{"do":"progression_tree","tree":"talents","version":4,"travels":true,"nodes":{"power":{"entry":true,"price":10,"cap":4,"gives":[{"attribute":"atk","amount":5}],"on_gain":[{"do":"rule_change","owner":"@track.owner","key":"might","amount":1}]}},
			"metrics":{"xp":[{"at":5,"actions":[{"do":"rule_change","owner":"@track.recipient","key":"gold","amount":100}]}]},"collections":{"fish":{}}},
		{"do":"attribute_define","version":1,"definitions":{"atk":{"minimum":0},"strength":{"travels":"replace"},"record":{"travels":"max"},"mood":{}},"sets":{"hero":{"amounts":{"atk":10,"strength":1,"record":0,"mood":3}}}}]})");
	T.Do(true, Shared);
	T.Do(false, Shared);
	T.Do(true, TEXT(R"({"do":[{"do":"rule_fact","owner":"ada","key":"gold","value":50},{"do":"attribute_add","owner":"ada","set":"hero"},{"do":"progression_open","track":"talents","tree":"talents","of":"ada"},
		{"do":"progression_open","track":"garden","nodes":{"gate":{"entry":true}},"of":"ada"},
		{"do":"attribute_change","owner":"ada","attribute":"strength","amount":6},{"do":"attribute_change","owner":"ada","attribute":"record","amount":9},{"do":"attribute_change","owner":"ada","attribute":"mood","amount":1}]})"));
	T.Do(true, TEXT(R"({"do":"progression_assign","track":"talents","of":"ada","player":"host"})"));
	T.Do(true, TEXT(R"({"do":[{"do":"progression_buy","track":"talents","of":"ada","revision":1,"path":["power","power"],"total":20,"expires":9000},{"do":"progression_grant","track":"talents","of":"ada","revision":2,"node":"power","source":"tea","until":1500},
		{"do":"progression_research","track":"talents","of":"ada","revision":3,"node":"power","source":"study","duration":700,"cost":3,"auto":true},{"do":"progression_add","track":"talents","of":"ada","revision":4,"metric":"xp","amount":7,"occurrence":"fight"},
		{"do":"progression_discover","track":"talents","of":"ada","revision":5,"collection":"fish","entry":"eel","occurrence":"cast"}]})"), 1000);
	TestEqual(TEXT("Attack at home"), T.Amount(true, TEXT("atk")), int64(25));
	TestEqual(TEXT("Every rank raised it once"), T.Fact(true, TEXT("might")), int64(2));

	T.Confirmed = T.Go(TEXT("trip"), EStage::Depart, 1, 0, 1100);
	const int64 HomeWriter = FESGJourneyPlay::WriterOf(T.Confirmed);
	T.Do(true, TEXT(R"({"do":"progression_reset","track":"talents","of":"ada","revision":6,"remove":["power"],"net":20})"), 1100, TEXT("track_away"));
	const auto Admitted = T.Go(TEXT("trip"), EStage::Admit, 1, 0, 50000);
	TestEqual(TEXT("Owned abroad"), T.Rank(false, TEXT("owned"), 50000), int64(2));
	TestEqual(TEXT("With the tea"), T.Rank(false, TEXT("effective"), 50399), int64(3));
	TestEqual(TEXT("What on_gain has done came along, and is not done again"), T.Fact(false, TEXT("might")), int64(2));
	// The body is made after the arrival, as a game does it.
	T.Do(false, TEXT(R"({"do":"attribute_add","owner":"ada","set":"hero"})"), 50000);
	TestEqual(TEXT("Attack abroad"), T.Amount(false, TEXT("atk")), int64(25));
	TestEqual(TEXT("Trained"), T.Amount(false, TEXT("strength")), int64(7));
	TestEqual(TEXT("Moods stay at home"), T.Amount(false, TEXT("mood")), int64(3));
	// Tea and study go on where the character is.
	T.Do(false, TEXT(R"({"do":[{"do":"progression_advance"},{"do":"attribute_change","owner":"ada","attribute":"strength","amount":-2},{"do":"attribute_change","owner":"ada","attribute":"record","amount":-5}]})"), 50600);
	TestEqual(TEXT("The study has ended"), T.Rank(false, TEXT("effective"), 50600), int64(3));
	const auto& Seen = T.Do(false, TEXT(R"({"do":"progression_rank","track":"talents","of":"ada","node":"power"})"), 50600);
	T.Do(false, FString::Printf(TEXT(R"({"do":[{"do":"progression_buy","track":"talents","of":"ada","revision":%lld,"path":["power"],"total":10,"expires":60000},{"do":"progression_claim","track":"talents","of":"ada","revision":%lld,"metric":"xp","at":5,"recipient":"ada"}]})"),
		Int(*Seen, TEXT("revision")), Int(*Seen, TEXT("revision")) + 1), 50600);

	T.Do(false, FString::Printf(TEXT(R"({"do":"progression_grant","track":"talents","of":"ada","revision":%lld,"node":"power","source":"blessing","until":900000})"), Int(*Seen, TEXT("revision")) + 2), 50600);
	T.Do(true, TEXT(R"({"do":"progression_advance"})"), 9000);
	TestEqual(TEXT("At home nothing has happened"), T.Rank(true, TEXT("owned"), 9000), int64(2));
	T.Confirmed = T.Go(TEXT("trip"), EStage::Export, 2, FESGJourneyPlay::WriterOf(Admitted), 50700);
	// Nobody has ranks here any more. A question about them opens no track.
	TestEqual(TEXT("The ranks left the visited world"), T.Rank(false, TEXT("owned"), 50700), int64(0));
	T.Do(false, TEXT(R"({"do":"progression_close","track":"talents","of":"ada"})"), 50700, TEXT("track_unavailable"));
	TestEqual(TEXT("Its bonus left the visited world too"), T.Amount(false, TEXT("atk")), int64(10));
	if (!T.Home.Reopen()) return false;
	T.Go(TEXT("trip"), EStage::Return, 2, HomeWriter, 9100);
	TestEqual(TEXT("All four ranks"), T.Rank(true, TEXT("owned"), 9100), int64(4));
	TestEqual(TEXT("The blessing stayed with the world that gave it"), T.Ask(true, TEXT(R"({"do":"progression_rank","track":"talents","of":"ada","node":"power"})"), TEXT("temporary"), 9100), int64(0));
	TestEqual(TEXT("Attack with four ranks"), T.Amount(true, TEXT("atk")), int64(30));
	TestEqual(TEXT("Each rank raised it once"), T.Fact(true, TEXT("might")), int64(4));
	TestEqual(TEXT("The purse as it came back"), T.Fact(true, TEXT("gold")), int64(50 - 20 - 3 - 10 + 100));
	TestEqual(TEXT("Replaced"), T.Amount(true, TEXT("strength")), int64(5));
	TestEqual(TEXT("The better record"), T.Amount(true, TEXT("record")), int64(9));
	TestEqual(TEXT("Moods are what they were"), T.Amount(true, TEXT("mood")), int64(4));
	const int64 Revision = Int(*T.Do(true, TEXT(R"({"do":"progression_rank","track":"talents","of":"ada","node":"power"})"), 9100), TEXT("revision"));
	T.Do(true, FString::Printf(TEXT(R"({"do":"progression_claim","track":"talents","of":"ada","revision":%lld,"metric":"xp","at":5})"), Revision), 9100, TEXT("no_claim"));
	T.Do(true, FString::Printf(TEXT(R"({"do":"progression_grant","track":"talents","of":"ada","revision":%lld,"node":"power","source":"study"})"), Revision), 9100, TEXT("invalid_source"));
	TestEqual(TEXT("Three purchases are paid back"), T.Ask(true, TEXT(R"({"do":"progression_preview_reset","track":"talents","of":"ada","remove":["power"]})"), TEXT("net"), 9100), int64(30));

	// The second trip is called off. Everything goes on where it stopped.
	T.Confirmed = T.Go(TEXT("second"), EStage::Depart, 3, 0, 9200);
	T.Do(true, FString::Printf(TEXT(R"({"do":"progression_reset","track":"talents","of":"ada","revision":%lld,"remove":["power"],"net":30})"), Revision), 9200, TEXT("track_away"));
	T.Go(TEXT("second"), EStage::Cancel, 4, FESGJourneyPlay::WriterOf(T.Confirmed), 9300);
	T.Do(true, FString::Printf(TEXT(R"({"do":"progression_reset","track":"talents","of":"ada","revision":%lld,"remove":["power"],"net":30})"), Revision), 9300);
	TestEqual(TEXT("Only the study is left"), T.Rank(true, TEXT("owned"), 9300), int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionStrangeWorldTest, "UnrealExtendedSQLGameplay.Progression.AnotherWorldMayKnowLessOrMore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGProgressionStrangeWorldTest::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	FESGJourneyPlay T(*this);
	if (!T.Home.Open() || !T.Abroad.Open()) return false;
	// Home has the older trees. Abroad a node has another name, one is gone, and the second tree does not exist.
	T.Do(true, TEXT(R"({"do":[{"do":"progression_tree","tree":"talents","version":1,"travels":true,"nodes":{"power":{"entry":true,"price":10},"mud":{"entry":true,"price":4}},"metrics":{"xp":[{"at":5,"actions":[{"do":"rule_change","owner":"ada","key":"gold","amount":7}]}]}},{"do":"progression_tree","tree":"herbs","version":1,"travels":true,"nodes":{"mint":{"entry":true}}},
		{"do":"rule_fact","owner":"ada","key":"gold","value":50},{"do":"progression_open","track":"talents","tree":"talents","of":"ada","player":"host"},{"do":"progression_open","track":"herbs","tree":"herbs","of":"ada","player":"host"},
		{"do":"progression_buy","track":"talents","of":"ada","revision":0,"path":["power","mud"],"total":14,"expires":9000},{"do":"progression_buy","track":"herbs","of":"ada","revision":0,"path":["mint"],"total":0,"expires":9000},
		{"do":"progression_add","track":"talents","of":"ada","revision":1,"metric":"xp","amount":7,"occurrence":"fight"}]})"));
	T.Do(false, TEXT(R"({"do":"progression_tree","tree":"talents","version":2,"travels":true,"removed":{"mud":"refund"},"nodes":{"might":{"entry":true,"price":12,"was":["power"]}},"metrics":{"xp":[{"at":9}]}})"));
	T.Confirmed = T.Go(TEXT("trip"), EStage::Depart, 1, 0, 100);
	const int64 HomeWriter = FESGJourneyPlay::WriterOf(T.Confirmed);
	const auto Admitted = T.Go(TEXT("trip"), EStage::Admit, 1, 0, 100);
	TestEqual(TEXT("The rank has its new name"), T.Ask(false, TEXT(R"({"do":"progression_rank","track":"talents","of":"ada","node":"might"})"), TEXT("rank"), 100), int64(1));
	TestEqual(TEXT("The old name leads there"), T.Rank(false, TEXT("owned"), 100), int64(1));
	TestEqual(TEXT("What is gone was paid back"), T.Fact(false, TEXT("gold")), int64(4));
	T.Do(false, TEXT(R"({"do":"progression_rank","track":"herbs","of":"ada","node":"mint"})"), 100, TEXT("track_unavailable"));
	T.Do(false, FString::Printf(TEXT(R"({"do":"progression_claim","track":"talents","of":"ada","revision":%lld,"metric":"xp","at":5})"),
		T.Ask(false, TEXT(R"({"do":"progression_rank","track":"talents","of":"ada","node":"might"})"), TEXT("revision"), 100)), 100, TEXT("no_claim"));
	T.Confirmed = T.Go(TEXT("trip"), EStage::Export, 2, FESGJourneyPlay::WriterOf(Admitted), 200);
	// Home is older than what comes back. Nothing gets lost, the return waits for the update.
	T.Go(TEXT("trip"), EStage::Return, 2, HomeWriter, 200, TEXT("newer_edition"));
	T.Do(true, TEXT(R"({"do":"progression_tree","tree":"talents","version":2,"travels":true,"removed":{"mud":"refund"},"nodes":{"might":{"entry":true,"price":12,"was":["power"]}},"metrics":{"xp":[{"at":9}]}})"), 200);
	T.Go(TEXT("trip"), EStage::Return, 2, HomeWriter, 300);
	TestEqual(TEXT("Home again"), T.Rank(true, TEXT("owned"), 300), int64(1));
	TestEqual(TEXT("The herbs came home unchanged"), T.Ask(true, TEXT(R"({"do":"progression_rank","track":"herbs","of":"ada","node":"mint"})"), TEXT("rank"), 300), int64(1));
	// The reward was unknown abroad. At home it pays what was promised when it was earned.
	T.Do(true, FString::Printf(TEXT(R"({"do":"progression_claim","track":"talents","of":"ada","revision":%lld,"metric":"xp","at":5,"recipient":"ada"})"),
		T.Ask(true, TEXT(R"({"do":"progression_rank","track":"talents","of":"ada","node":"might"})"), TEXT("revision"), 300)), 300);
	TestEqual(TEXT("Fifty, less the purchases, and the reward"), T.Fact(true, TEXT("gold")), int64(50 - 14 + 7));
	TestEqual(TEXT("The old price is still known"), T.Ask(true, TEXT(R"({"do":"progression_preview_reset","track":"talents","of":"ada","remove":["might"]})"), TEXT("net"), 300), int64(10));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionLongTripTest, "UnrealExtendedSQLGameplay.Progression.ALongTripLosesNothing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGProgressionLongTripTest::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	FESGJourneyPlay T(*this);
	if (!T.Home.Open() || !T.Abroad.Open()) return false;
	const FString Shared = TEXT(R"({"do":[{"do":"rule_fact_define","key":"gold","revision":0,"min":0,"travels":"replace"},{"do":"rule_fact_define","key":"might","revision":0,"travels":"replace"},
		{"do":"progression_tree","tree":"talents","version":1,"travels":true,"wallet_cap":100,"metrics":{"xp":[{"at":500}]},"nodes":{
			"quiver":{"entry":true,"price":10,"gives":[{"attribute":"max_arrows","amount":20}]},"power":{"entry":true,"price":10,"cap":3,"gives":[{"attribute":"atk","amount":5}]},
			"relic":{"entry":true,"price":40,"on_gain":[{"do":"rule_change","key":"might","amount":10}],"on_lose":[{"do":"rule_change","key":"might","amount":-10}]}}},
		{"do":"attribute_define","version":1,"definitions":{"atk":{"minimum":0},"max_arrows":{"minimum":0,"travels":"replace"},
			"arrows":{"kind":"pool","cap_id":"max_arrows","when_cap_changes":"keep_share","travels":"replace"}},"sets":{"hero":{"amounts":{"atk":10,"max_arrows":100}}}}]})");
	T.Do(true, Shared);
	// The other world gives a smaller quiver to beginners.
	T.Do(false, Shared.Replace(TEXT("\"max_arrows\":100"), TEXT("\"max_arrows\":60")));
	T.Do(true, TEXT(R"({"do":[{"do":"rule_fact","owner":"ada","key":"gold","value":60},{"do":"rule_fact","owner":"guild","key":"gold","value":50},{"do":"attribute_add","owner":"ada","set":"hero"},
		{"do":"attribute_change","owner":"ada","attribute":"max_arrows","amount":30},
		{"do":"progression_open","track":"talents","tree":"talents","of":"ada","player":"host","season":{"id":"spring","ends_at":100000}},
		{"do":"progression_buy","track":"talents","of":"ada","revision":0,"path":["quiver","relic"],"total":50,"expires":9000}]})"));
	T.Do(true, TEXT(R"({"do":"progression_assign","track":"talents","of":"ada","payer":"guild"})"));
	T.Do(true, TEXT(R"({"do":[{"do":"progression_buy","track":"talents","of":"ada","revision":2,"path":["power"],"total":10,"expires":9000},
		{"do":"progression_grant","track":"talents","of":"ada","revision":3,"node":"power","source":"tea","until":1400},
		{"do":"progression_add","track":"talents","of":"ada","revision":4,"metric":"xp","amount":3,"season":"spring","sequence":1,"occurred_at":1000,"occurrence":"duel"},
		{"do":"attribute_change","owner":"ada","attribute":"arrows","amount":-15}]})"), 1000);
	TestEqual(TEXT("Arrows at home"), T.Amount(true, TEXT("arrows")), int64(135));
	TestEqual(TEXT("The steps of a rank raise its holder, not the host"), T.Fact(true, TEXT("might")), int64(10));

	T.Confirmed = T.Go(TEXT("long"), EStage::Depart, 1, 0, 1100);
	const int64 HomeWriter = FESGJourneyPlay::WriterOf(T.Confirmed);
	const auto Admitted = T.Go(TEXT("long"), EStage::Admit, 1, 0, 50000);
	T.Do(false, TEXT(R"({"do":"attribute_add","owner":"ada","set":"hero"})"), 50000);
	TestEqual(TEXT("A trained quiver, and the talent for it"), T.Amount(false, TEXT("max_arrows")), int64(150));
	TestEqual(TEXT("Not one arrow more or less"), T.Amount(false, TEXT("arrows")), int64(135));
	TestEqual(TEXT("With the tea"), T.Amount(false, TEXT("atk")), int64(20));
	T.Do(false, TEXT(R"({"do":[{"do":"progression_advance"},{"do":"attribute_change","owner":"ada","attribute":"arrows","amount":-20},{"do":"rule_change","owner":"ada","key":"gold","amount":85}]})"), 50400);
	TestEqual(TEXT("The tea is over"), T.Amount(false, TEXT("atk")), int64(15));
	T.Do(false, TEXT(R"({"do":"progression_preview_reset","track":"talents","of":"ada","remove":["power"]})"), 50400, TEXT("foreign_payment"));
	const int64 There = Int(*T.Do(false, TEXT(R"({"do":"progression_rank","track":"talents","of":"ada","node":"power"})"), 50400), TEXT("revision"));
	T.Do(false, FString::Printf(TEXT(R"({"do":"progression_add","track":"talents","of":"ada","revision":%lld,"metric":"xp","amount":4,"occurrence":"duel"})"), There), 50400);
	T.Confirmed = T.Go(TEXT("long"), EStage::Export, 2, FESGJourneyPlay::WriterOf(Admitted), 50700);

	// Meanwhile an update has taken the relic away. Its price does not fit into the purse any more.
	T.Do(true, TEXT(R"({"do":"progression_tree","tree":"talents","version":2,"travels":true,"wallet_cap":100,"metrics":{"xp":[{"at":500}]},"removed":{"relic":"refund"},"nodes":{
		"quiver":{"entry":true,"price":10,"gives":[{"attribute":"max_arrows","amount":20}]},"power":{"entry":true,"price":10,"cap":3,"gives":[{"attribute":"atk","amount":5}]}}})"), 9000);
	T.Go(TEXT("long"), EStage::Return, 2, HomeWriter, 9100);
	TestEqual(TEXT("The tea ended abroad and has left nothing"), T.Amount(true, TEXT("atk")), int64(15));
	TestEqual(TEXT("The quiver at home"), T.Amount(true, TEXT("max_arrows")), int64(150));
	TestEqual(TEXT("What was shot is gone"), T.Amount(true, TEXT("arrows")), int64(115));
	TestEqual(TEXT("The relic has taken its might along"), T.Fact(true, TEXT("might")), int64(0));
	TestEqual(TEXT("The purse"), T.Fact(true, TEXT("gold")), int64(95));
	TestEqual(TEXT("The season goes on"), T.Ask(true, TEXT(R"({"do":"progression_meter","track":"talents","of":"ada","metric":"xp","season":"spring"})"), TEXT("current"), 9100), int64(7));
	const auto View = T.Do(true, TEXT(R"({"do":"progression_view","track":"talents","of":"ada"})"), 9100);
	const auto* Waiting = Obj(*View, TEXT("refunds"));
	if (!TestTrue(TEXT("The price of the relic waits"), Waiting && Waiting->Values.Num() == 1)) return false;
	const FString Source = World::SortedKeys(*Waiting)[0];
	TestEqual(TEXT("Forty, for the one who had bought it and not for the guild that pays now"), Int(*Obj(*Waiting, Source), TEXT("gold@ada")), int64(40));
	T.Do(true, FString::Printf(TEXT(R"({"do":[{"do":"rule_change","owner":"ada","key":"gold","amount":-50},{"do":"progression_refund","track":"talents","of":"ada","revision":%lld,"source":"%s"}]})"), Int(*View, TEXT("revision")), *Source), 9100);
	TestEqual(TEXT("Paid to the one who had bought it"), T.Fact(true, TEXT("gold")), int64(85));
	T.Do(true, FString::Printf(TEXT(R"({"do":"progression_reset","track":"talents","of":"ada","revision":%lld,"remove":["power"],"net":10})"), Int(*View, TEXT("revision")) + 1), 9100);
	TestEqual(TEXT("The guild gets its money back"), T.Ask(true, TEXT(R"({"do":"rule_read","owner":"guild","key":"gold"})"), TEXT("value")), int64(50));
	return true;
}
#endif
