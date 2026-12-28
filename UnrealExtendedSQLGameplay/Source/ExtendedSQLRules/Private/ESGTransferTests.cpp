// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTransfer.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLiveTransferTest, TEXT("UnrealExtendedSQLGameplay.Rules.PortableVisit"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLiveTransferTest::RunTest(const FString& Parameters)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	Tests::FSQLFixture Fixture(*this);
	if (!Fixture.Open()) return false;
	bool Authorized = true;
	FESGTransferPolicy Policy;
	Policy.Trust = [](const FESGTransfer& T){ return T.Catalog == TEXT("catalog_1"); };
	Policy.Disclose = [&Authorized](const FESGTransfer&){ return Authorized; };
	Policy.Prepare = [](const FESGTransfer& T, const FJsonObject&, FJsonObject& Records, FJsonObject& Plan)
	{
		if (T.Stage == EStage::Depart)
		{
			Records = *Parse(TEXT("{\"tool\":{\"owner\":\"pilot\",\"kind\":\"item\",\"version\":1,\"data\":{\"quantity\":1}}}"));
			Plan = *Parse(TEXT("{\"do\":\"rule_fact\",\"key\":\"home_position\",\"value\":17}"));
		}
		if (T.Stage == EStage::Visit)
		{
			Records.SetObjectField(TEXT("refund"), Parse(TEXT("{\"owner\":\"pilot\",\"kind\":\"claim\",\"version\":1,\"claim\":\"refund_1\",\"payment\":\"debit_1\",\"data\":{\"amount\":5},\"refs\":[\"tool\"]}")));
			Plan = *Parse(TEXT("{\"do\":\"rule_change\",\"key\":\"host_story\",\"amount\":1}"));
		}
		if (T.Stage == EStage::Return)
		{
			if (!Records.HasField(TEXT("refund"))) return false;
			Plan = *Parse(TEXT("{\"do\":\"rule_change\",\"key\":\"refund\",\"amount\":5}"));
		}
		return true;
	};
	auto SubmitStep = [&Fixture, &Policy](FESGTransfer Ticket)
	{
		auto Reply = MakeShared<FESGResult>();
		SubmitTransfer(Fixture.Db.ToSharedRef(), Ticket, Policy, [Reply](FESGResult Result){ *Reply = MoveTemp(Result); });
		Fixture.Drain();
		return *Reply;
	};

	FESGTransfer T;
	T.Player = TEXT("alice");
	T.Character = TEXT("pilot");
	T.Origin = TEXT("home");
	T.Destination = TEXT("harbor");
	T.TransferId = TEXT("trip");
	T.Catalog = TEXT("catalog_1");
	T.Checkpoint = T.ProfileRevision = 1;
	T.Stage = EStage::Depart;
	T.Request = TEXT("leave");
	const auto Departure = SubmitStep(T);
	if (!TestTrue(TEXT("Home is fenced ") + Departure.Reason, Departure.bAccepted && Departure.bTerminal)) return false;
	T.Payload = Str(*Parse(Departure.Output), TEXT("payload"));
	const int64 HomeWriter = Int(*Parse(Departure.Output), TEXT("writer"));
	T.Stage = EStage::Admit;
	T.Request = TEXT("admit");
	T.bPreview = true;
	const auto Preview = SubmitStep(T);
	TestTrue(TEXT("Admission preview"), Preview.bAccepted && !Preview.bTerminal);
	T.bPreview = false;
	const auto Admission = SubmitStep(T);
	if (!TestTrue(TEXT("Live admission"), Admission.bAccepted && Admission.Output == Preview.Output)) return false;
	auto Other = T;
	Other.Request = TEXT("duplicate");
	Other.TransferId = TEXT("other_trip");
	TestEqual(TEXT("Second login denied"), SubmitStep(Other).Reason, FString(TEXT("ownership_conflict")));
	Other.Request = TEXT("collision");
	Other.Player = TEXT("bob");
	Other.Character = TEXT("sailor");
	Other.Payload = T.Payload.Replace(TEXT("pilot"), TEXT("sailor"));
	const auto Second = SubmitStep(Other);
	TestTrue(TEXT("A second tool stays in the luggage"), Second.bAccepted && Arr(*Parse(Second.Output), TEXT("left_out")).Num() == 1);
	T.Writer = Int(*Parse(Admission.Output), TEXT("writer"));
	T.Sequence = 1;
	T.Stage = EStage::Visit;
	T.Request = TEXT("visit");
	T.Payload.Reset();
	TestTrue(TEXT("Host writes"), SubmitStep(T).bAccepted);
	auto Stale = T;
	Stale.Sequence = 2;
	Stale.Request = TEXT("stale_write");
	T.Stage = EStage::Export;
	T.Request = TEXT("old_checkpoint");
	TestEqual(TEXT("Old checkpoint"), SubmitStep(T).Reason, FString(TEXT("stale_checkpoint")));
	T.Request = TEXT("export");
	T.Checkpoint = T.ProfileRevision = 2;
	const auto Checkpoint = SubmitStep(T);
	if (!TestTrue(TEXT("Final checkpoint"), Checkpoint.bAccepted)) return false;
	if (!Fixture.Reopen()) return false;
	TestEqual(TEXT("Old writer fenced"), SubmitStep(Stale).Reason, FString(TEXT("stale_writer")));
	T.Payload = Str(*Parse(Checkpoint.Output), TEXT("payload"));
	T.Stage = EStage::Return;
	T.Request = TEXT("restore");
	T.Writer = HomeWriter;
	const auto Returned = SubmitStep(T);
	TestTrue(TEXT("Install and repair at home"), Returned.bAccepted);
	if (!Fixture.Reopen()) return false;
	const auto Replay = SubmitStep(T);
	TestTrue(TEXT("Return receipt survives"), Replay.bAccepted && Replay.bReplay && Replay.Events.IsEmpty());
	Authorized = false;
	const auto Private = SubmitStep(T);
	TestTrue(TEXT("No disclosure on replay"), Private.bReplay && Private.Output.IsEmpty() && Private.Reason == TEXT("private"));
	for (const auto& Key : TMap<FString, int64>{{TEXT("refund"), 5}, {TEXT("home_position"), 17}, {TEXT("host_story"), 0}})
	{
		FESGRequest Read;
		Read.Scope = T.Origin;
		Read.Issuer = T.Player;
		Read.Request = TEXT("verify_") + Key.Key;
		Read.bPreview = true;
		Read.Input = TEXT("{\"do\":\"rule_read\",\"key\":\"") + Key.Key + TEXT("\"}");
		const auto Result = Fixture.Run(Read);
		TestTrue(Key.Key, Result.bAccepted && Int(*Parse(Result.Output), TEXT("value")) == Key.Value);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTwoFileTransferTest, TEXT("UnrealExtendedSQLGameplay.Rules.TwoFileTransfer"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGTwoFileTransferTest::RunTest(const FString& Parameters)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	Tests::FSQLFixture Home(*this), Host(*this);
	if (!Home.Open() || !Host.Open()) return false;
	TestNotEqual(TEXT("Independent files"), Home.Profile.Path, Host.Profile.Path);

	FESGTransfer T;
	T.Player = TEXT("alice");
	T.Character = TEXT("pilot");
	T.Origin = TEXT("home");
	T.Destination = TEXT("harbor");
	T.TransferId = TEXT("trip");
	T.Catalog = TEXT("catalog_1");
	T.Checkpoint = T.ProfileRevision = 1;

	FESGTransferPolicy Policy;
	FESGResult Confirmed;
	Policy.Trust = [](const FESGTransfer& Step){ return Step.Player == TEXT("alice") && Step.Catalog.Equals(TEXT("catalog_1")); };
	Policy.Disclose = [](const FESGTransfer&){ return true; };
	Policy.CommittedSource = [&Confirmed](const FESGTransfer&, FESGResult& Result){ Result = Confirmed; return true; };
	Policy.Versions = {{TEXT("item"),1},{TEXT("wallet"),1},{TEXT("knowledge"),1},{TEXT("attachment"),1},{TEXT("claim"),1}};
	Policy.Prepare = [](const FESGTransfer& Step, const FJsonObject& State, FJsonObject& Records, FJsonObject& Plan)
	{
		const auto* Rules = Obj(State, TEXT("rules"));
		const auto* Facts = Rules ? Obj(*Rules, TEXT("facts")) : nullptr;
		const auto* Local = Facts ? Obj(*Facts, Step.Player) : nullptr;
		auto Read = [Local](const TCHAR* Key){ return Local ? Int(*Local, Key) : 0; };
		if (Step.Stage == EStage::Depart)
		{
			if (Read(TEXT("wallet")) != 20 || Read(TEXT("sea")) != 1) return false;
			if (Records.Values.IsEmpty())
				Records = *Parse(TEXT(R"({
					"pack":{"owner":"pilot","kind":"item","version":1,"data":{"count":1}},
					"pocket":{"owner":"pilot","kind":"attachment","version":1,"revision":7,"data":{},"refs":["pack"]},
					"sea":{"owner":"pilot","kind":"knowledge","version":1,"data":{}},
					"purse":{"owner":"pilot","kind":"wallet","version":1,"data":{"amount":20}}
				})"));
			Ensure(Ensure(Records, TEXT("purse")), TEXT("data")).SetNumberField(TEXT("amount"), Read(TEXT("wallet")));
		}
		else if (Step.Stage == EStage::Admit)
		{
			if (Read(TEXT("occupied_pack")) || !Records.HasField(TEXT("pack")) || !Records.HasField(TEXT("sea"))) return false;
			Plan = *Parse(TEXT(R"({"do":[{"do":"rule_fact","key":"wallet","value":20},{"do":"rule_fact","key":"power","value":1}]})"));
		}
		else if (Step.Stage == EStage::Visit)
		{
			if (Read(TEXT("wallet")) != 20) return false;
			Ensure(Ensure(Records, TEXT("purse")), TEXT("data")).SetNumberField(TEXT("amount"), 15);
			Records.SetObjectField(TEXT("shore"), Parse(TEXT(R"({"owner":"pilot","kind":"knowledge","version":1,"data":{}})")));
			Records.SetObjectField(TEXT("gem"), Parse(TEXT(R"({"owner":"pilot","kind":"item","version":1,"refs":["pocket"],"data":{"count":1}})")));
			Records.SetObjectField(TEXT("refund"), Parse(TEXT(R"({"owner":"pilot","kind":"claim","version":1,"payment":"paid","claim":"fee","data":{"amount":5}})")));
			Plan = *Parse(TEXT(R"({"do":[{"do":"rule_change","key":"wallet","amount":-5},
				{"do":"rule_fact","key":"quest","value":2},{"do":"rule_fact","key":"shop","value":3}]})"));
		}
		else if (Step.Stage == EStage::Export)
		{
			Plan = *Parse(TEXT(R"({"do":[{"do":"rule_fact","key":"power","value":0},{"do":"rule_change","key":"exit","amount":-1}]})"));
		}
		else if (Step.Stage == EStage::Return)
		{
			if (!Records.HasField(TEXT("shore")) || !Records.HasField(TEXT("gem")) || !Records.HasField(TEXT("refund")) ||
				Int(Ensure(Records, TEXT("pocket")), TEXT("revision")) != 7) return false;
			const int64 Balance = Int(Ensure(Ensure(Records, TEXT("purse")), TEXT("data")), TEXT("amount"));
			if (Read(TEXT("wallet")) != 20 || Balance != (Step.Sequence ? 15 : 20)) return false;
			Plan = *Parse(TEXT(R"({"do":[{"do":"rule_fact","key":"shore","value":1},{"do":"rule_fact","key":"gem","value":1},
				{"do":"rule_fact","key":"wallet"}]})"));
			Arr(Plan, TEXT("do")).Last()->AsObject()->SetNumberField(TEXT("value"), Balance);
		}
		return true;
	};
	int32 Settlements = 0;
	Policy.SettleClaim = [&Settlements](const FESGTransfer&, const FJsonObject& Claim, FJsonObject& Plan)
	{
		if (Str(Claim, TEXT("payment")) != TEXT("paid") || Str(Claim, TEXT("claim")) != TEXT("fee") ||
			Int(*Obj(Claim, TEXT("data")), TEXT("amount")) != 5) return false;
		++Settlements;
		Plan = *Parse(TEXT(R"({"do":[{"do":"rule_change","key":"wallet","amount":5},{"do":"rule_change","key":"space","amount":-1}]})"));
		return true;
	};
	auto Step = [&](FESGTransfer Ticket)
	{
		auto& Db = (Ticket.Stage == EStage::Depart || Ticket.Stage == EStage::Return) ? Home : Host;
		auto Reply = MakeShared<FESGResult>();
		SubmitTransfer(Db.Db.ToSharedRef(), Ticket, Policy, [Reply](FESGResult Result){ *Reply = MoveTemp(Result); });
		Db.Drain();
		return *Reply;
	};
	auto Local = [&](Tests::FSQLFixture& Db, FString Key, FString Plan, bool Preview = false)
	{
		FESGRequest R;
		R.Scope = &Db == &Home ? T.Origin : T.Destination;
		R.Issuer = T.Player;
		R.Request = Key;
		R.Input = Plan;
		R.Now = T.Now;
		R.bPreview = Preview;
		const auto Result = Db.Run(R);
		TestTrue(Key + TEXT(" ") + Result.Reason, Result.bAccepted);
		return Int(*Parse(Result.Output), TEXT("value"));
	};
	auto Verify = [&](Tests::FSQLFixture& Db, FString Key, int64 Expected)
	{
		TestEqual(Key, Local(Db, TEXT("check_") + Key, TEXT("{\"do\":\"rule_read\",\"key\":\"") + Key + TEXT("\"}"), true), Expected);
	};
	Local(Home, TEXT("home_setup"), TEXT(R"({"do":[{"do":"rule_fact","key":"wallet","value":20},
		{"do":"rule_fact","key":"position","value":17},{"do":"rule_fact","key":"sea","value":1}]})"));
	T.Stage = EStage::Depart;
	T.Request = TEXT("leave");
	T.bPreview = true;
	Confirmed = Step(T);
	T.bPreview = false;
	const auto Departure = Step(T);
	if (!TestTrue(TEXT("Committed departure ") + Departure.Reason, Departure.bAccepted && Departure.bTerminal)) return false;
	const int64 HomeWriter = Int(*Parse(Departure.Output), TEXT("writer"));
	if (!Home.Reopen()) return false;
	const auto Recovered = Step(T);
	TestTrue(TEXT("Recovered departure"), Recovered.bReplay && Recovered.Output == Departure.Output);
	T.Stage = EStage::Admit;
	T.Payload = Str(*Parse(Recovered.Output), TEXT("payload"));
	T.Request = TEXT("preview_source");
	TestEqual(TEXT("Preview cannot admit"), Step(T).Reason, FString(TEXT("unconfirmed_source")));
	Confirmed = Recovered;
	auto Other = T;
	Other.Request = TEXT("tamper");
	Other.Payload = T.Payload.Replace(TEXT("20"), TEXT("21"));
	TestEqual(TEXT("Unattested wallet"), Step(Other).Reason, FString(TEXT("unconfirmed_source")));
	Other.Request = TEXT("duplicate_record");
	Other.Payload = T.Payload.LeftChop(1) + TEXT(",") + T.Payload.RightChop(1);
	TestEqual(TEXT("Duplicate inventory key"), Step(Other).Reason, FString(TEXT("invalid_projection")));
	Policy.Versions.Remove(TEXT("attachment"));
	T.Request = TEXT("unsupported");
	TestEqual(TEXT("Missing attachment provider"), Step(T).Reason, FString(TEXT("incompatible_projection")));
	Policy.Versions.Add(TEXT("attachment"),1);
	Local(Host, TEXT("occupy"), TEXT(R"({"do":"rule_fact","key":"occupied_pack","value":1})"));
	T.Request = TEXT("occupied");
	TestEqual(TEXT("Inventory collision"), Step(T).Reason, FString(TEXT("invalid_projection")));
	if (!Host.Reopen()) return false;
	Verify(Host, TEXT("power"), 0);
	Verify(Host, TEXT("wallet"), 0);
	Local(Host, TEXT("clear"), TEXT(R"({"do":"rule_fact","key":"occupied_pack","value":0})"));
	T.Request = TEXT("admit");
	const auto Admission = Step(T);
	if (!TestTrue(TEXT("Host admits ") + Admission.Reason, Admission.bAccepted)) return false;
	if (!Host.Reopen()) return false;
	TestTrue(TEXT("Admission confirmation lost"), Step(T).bReplay);
	Other = T;
	Other.Character = TEXT("other");
	Other.TransferId = TEXT("second");
	Other.Request = TEXT("duplicate");
	TestEqual(TEXT("Duplicate login"), Step(Other).Reason, FString(TEXT("duplicate_login")));
	T.Writer = Int(*Parse(Admission.Output), TEXT("writer"));
	T.Stage = EStage::Visit;
	T.Payload.Reset();
	T.Sequence = 1;
	T.Request = TEXT("payment");
	if (!TestTrue(TEXT("Attempt paid"), Step(T).bAccepted) || !Host.Reopen()) return false;
	TestTrue(TEXT("Recover payment"), Step(T).bReplay);
	Verify(Host, TEXT("wallet"), 15);
	auto Stale = T;
	Stale.Sequence++;
	Stale.Request = TEXT("old_writer");
	T.Stage = EStage::Export;
	T.Checkpoint = T.ProfileRevision = 2;
	T.Request = TEXT("blocked_exit");
	TestEqual(TEXT("Export blocked"), Step(T).Reason, FString(TEXT("insufficient")));
	if (!Host.Reopen()) return false;
	Verify(Host, TEXT("power"), 1);
	Local(Host, TEXT("ready"), TEXT(R"({"do":"rule_fact","key":"exit","value":2})"));
	T.Request = TEXT("export");
	const auto Sent = Step(T);
	if (!TestTrue(TEXT("Final export ") + Sent.Reason, Sent.bAccepted) || !Host.Reopen()) return false;
	Confirmed = Step(T);
	TestTrue(TEXT("Recovered export"), Confirmed.bReplay && Confirmed.Output == Sent.Output);
	TestEqual(TEXT("Disconnected writer fenced"), Step(Stale).Reason, FString(TEXT("stale_writer")));
	Verify(Host, TEXT("power"), 0);
	Verify(Host, TEXT("quest"), 2);
	Verify(Host, TEXT("shop"), 3);
	T.Stage = EStage::Return;
	T.Payload = Str(*Parse(Confirmed.Output), TEXT("payload"));
	T.Writer = HomeWriter;
	Other = T;
	Other.Checkpoint = 1;
	Other.Request = TEXT("old_checkpoint");
	TestEqual(TEXT("Old checkpoint"), Step(Other).Reason, FString(TEXT("stale_checkpoint")));
	T.Request = TEXT("blocked_refund");
	TestEqual(TEXT("Refund blocked"), Step(T).Reason, FString(TEXT("insufficient")));
	if (!Home.Reopen()) return false;
	Verify(Home, TEXT("shore"), 0);
	Verify(Home, TEXT("gem"), 0);
	Verify(Home, TEXT("wallet"), 20);
	Local(Home, TEXT("free_space"), TEXT(R"({"do":"rule_fact","key":"space","value":1})"));
	TestTrue(TEXT("Refusal is durable"), Step(T).bReplay);
	T.Request = TEXT("retry");
	const auto Back = Step(T);
	if (!TestTrue(TEXT("Successful return ") + Back.Reason, Back.bAccepted) || !Home.Reopen()) return false;
	TestEqual(TEXT("Source revision stored"), Int(*Parse(Back.Output), TEXT("source_revision")), Sent.Revision);
	const auto Replay = Step(T);
	TestTrue(TEXT("Recovered return"), Replay.bReplay && Replay.Output == Back.Output && Replay.Events.IsEmpty());
	Verify(Home, TEXT("wallet"), 20);
	Verify(Home, TEXT("space"), 0);
	Verify(Home, TEXT("position"), 17);
	Verify(Home, TEXT("sea"), 1);
	Verify(Home, TEXT("shore"), 1);
	Verify(Home, TEXT("gem"), 1);
	Verify(Home, TEXT("quest"), 0);
	Verify(Home, TEXT("shop"), 0);
	Verify(Home, TEXT("power"), 0);

	// A new trip can carry the original paid claim again. Receipt replay alone
	// cannot protect this case because every request and both writer epochs changed.
	// The payment is remembered as long as the claim travels, whatever the host has cleaned.
	Local(Home, TEXT("space_again"), TEXT(R"({"do":"rule_fact","key":"space","value":1})"));
	FESGRequest Clean;
	Clean.Scope = TEXT("home");
	Clean.Issuer = TEXT("host");
	Clean.Request = TEXT("clean");
	Clean.Now = T.Now = 1000;
	Clean.Input = TEXT(R"({"do":"rule_prune","before":900})");
	TestTrue(TEXT("Clean home"), Home.Run(Clean).bAccepted);
	T.Stage = EStage::Depart;
	T.TransferId = TEXT("next_trip");
	T.Writer = T.Sequence = 0;
	T.Checkpoint = T.ProfileRevision = 3;
	T.Payload.Reset();
	T.Request = TEXT("leave_again");
	Confirmed = Step(T);
	if (!TestTrue(TEXT("Second departure"), Confirmed.bAccepted)) return false;
	const int64 NextWriter = Int(*Parse(Confirmed.Output), TEXT("writer"));
	T.Stage = EStage::Admit;
	T.Payload = Str(*Parse(Confirmed.Output), TEXT("payload"));
	T.Request = TEXT("admit_again");
	const auto Next = Step(T);
	if (!TestTrue(TEXT("Second admission"), Next.bAccepted)) return false;
	T.Writer = Int(*Parse(Next.Output), TEXT("writer"));
	T.Payload.Reset();
	T.Stage = EStage::Export;
	T.Checkpoint = T.ProfileRevision = 4;
	T.Request = TEXT("export_again");
	Confirmed = Step(T);
	if (!TestTrue(TEXT("Second export"), Confirmed.bAccepted)) return false;
	T.Stage = EStage::Return;
	T.Payload = Str(*Parse(Confirmed.Output), TEXT("payload"));
	T.Writer = NextWriter;
	T.Request = TEXT("return_again");
	TestTrue(TEXT("Previously settled claim follows the character"), Step(T).bAccepted);
	TestEqual(TEXT("Only blocked and successful first settlement prepared"), Settlements, Tests::Calls(2));
	Verify(Home, TEXT("wallet"), 20);
	return true;
}
#endif
