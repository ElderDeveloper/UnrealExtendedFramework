// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTransfer.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTravelNamesTest, "UnrealExtendedSQLGameplay.Rules.TravelNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGTravelNamesTest::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	// An update comes while ada is away, once to her home and once to the harbour. Her money gets another name, and at
	// home the house becomes something that travels.
	for (const bool bAbroad : {false,true})
	{
		Tests::FSQLFixture Home(*this), Host(*this);
		if (!Home.Open() || !Host.Open()) return false;
		int32 Serial = 0;
		auto Plan = [&](Tests::FSQLFixture& Sql, const FString& Input)
		{
			FESGRequest R;
			R.Scope = &Sql == &Home ? TEXT("home") : TEXT("harbor");
			R.Issuer = TEXT("host");
			R.Request = TEXT("plan_") + LexToString(++Serial);
			R.Input = Input;
			const auto Reply = Sql.Run(R);
			TestTrue(Input.Left(80) + TEXT(" ") + Reply.Reason,Reply.bAccepted);
			return Reply;
		};
		auto Read = [&](Tests::FSQLFixture& Sql, const TCHAR* Key)
		{
			return Int(*Parse(Plan(Sql,FString::Printf(TEXT(R"({"do":"rule_read","owner":"ada","key":"%s"})"),Key)).Output),TEXT("value"));
		};
		const FString Shared = TEXT(R"({"do":"rule_fact_define","key":"gold","revision":0,"travels":"replace"},{"do":"rule_fact_define","key":"luck","revision":0,"travels":"replace"})");
		Plan(Home,TEXT(R"({"do":[)") + Shared + TEXT(R"(,{"do":"rule_fact_define","key":"house","revision":0},{"do":"rule_fact","owner":"ada","key":"house","value":1},
			{"do":"rule_carry_facts","owner":"ada","facts":{"gold":20,"luck":3}}]})"));
		Plan(Host,TEXT(R"({"do":[)") + Shared + TEXT("]}"));
		FESGResult Confirmed;
		FESGTransferPolicy Policy;
		Policy.Trust = [](const FESGTransfer&) { return true; };
		Policy.Disclose = [](const FESGTransfer&) { return true; };
		Policy.CommittedSource = [&Confirmed](const FESGTransfer&, FESGResult& Source) { Source = Confirmed; return true; };
		UseDeclaredTravel(Policy);
		auto Go = [&](Tests::FSQLFixture& Sql, EStage Stage, int64 Checkpoint, int64 Writer, const FString& Payload)
		{
			FESGTransfer T;
			T.Player = TEXT("player_1");
			T.Character = TEXT("ada");
			T.Origin = TEXT("home");
			T.Destination = TEXT("harbor");
			T.TransferId = TEXT("trip");
			T.Catalog = TEXT("catalog_1");
			T.Request = TEXT("trip_") + LexToString(int32(Stage));
			T.Stage = Stage;
			T.Checkpoint = T.ProfileRevision = Checkpoint;
			T.Writer = Writer;
			T.Payload = Payload;
			auto Reply = MakeShared<FESGResult>();
			SubmitTransfer(Sql.Db.ToSharedRef(),T,Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
			Sql.Drain();
			TestTrue(FString::Printf(TEXT("Stage %d: %s"),int32(Stage),*Reply->Reason),Reply->bAccepted);
			return *Reply;
		};
		auto Writer = [](const FESGResult& Reply) { return Int(*Parse(Reply.Output),TEXT("writer")); };
		auto Payload = [](const FESGResult& Reply) { return Str(*Parse(Reply.Output),TEXT("payload")); };
		Confirmed = Go(Home,EStage::Depart,1,0,{});
		const int64 HomeWriter = Writer(Confirmed);
		const int64 Visitor = Writer(Go(Host,EStage::Admit,1,0,Payload(Confirmed)));
		TestTrue(TEXT("The purse arrives"),Read(Host,TEXT("gold")) == 20 && Read(Host,TEXT("luck")) == 3);
		Plan(Host,TEXT(R"({"do":[{"do":"rule_change","owner":"ada","key":"gold","amount":-8},{"do":"rule_fact","owner":"ada","key":"luck","clear":true}]})"));
		Plan(Home,TEXT(R"({"do":"rule_fact_define","key":"house","revision":1,"travels":"replace"})"));
		Plan(bAbroad ? Host : Home,TEXT(R"({"do":"rule_rename","kind":"fact","from":"gold","to":"coin"})"));
		if (bAbroad) TestEqual(TEXT("She keeps her money under its new name"),Read(Host,TEXT("coin")),int64(12));
		Confirmed = Go(Host,EStage::Export,2,Visitor,{});
		Go(Home,EStage::Return,2,HomeWriter,Payload(Confirmed));
		TestEqual(TEXT("The purse came home"),Read(Home,bAbroad ? TEXT("gold") : TEXT("coin")),int64(12));
		TestEqual(TEXT("What was cleared abroad is cleared"),Read(Home,TEXT("luck")),int64(0));
		TestEqual(TEXT("Nobody abroad knew the house"),Read(Home,TEXT("house")),int64(1));
	}
	return true;
}
#endif
