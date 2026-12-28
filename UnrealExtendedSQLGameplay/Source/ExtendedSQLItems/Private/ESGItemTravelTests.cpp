// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemUpkeep.h"
#include "ESGSQLFixture.h"
#include "ESGTransfer.h"
#include "ESGView.h"
#include "ESGWorld.h"
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

// A character visits another world with a bag, worn equipment and a purse inside a sack. Somebody there already uses
// the same names, and the visited world does not know one of the items.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemTravel, "UnrealExtendedSQLGameplay.Items.TravelSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemTravel::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	Tests::FSQLFixture Home(*this), Host(*this);
	if (!Home.Open() || !Host.Open()) return false;
	const TCHAR* Shared = TEXT(R"({"do":"attribute_add","owner":"ada","attributes":{"speed":{"amount":100}}},
		{"do":"effect_define","effect":"light","lifetime":"endless","stacking":{"by":"source"},"while_active":[{"attribute":"speed","amount":10}]},
		{"do":"item_define","item":"ore","max_stack":10,"weight":1},{"do":"item_define","item":"mush","max_stack":10},{"do":"item_define","item":"berry","max_stack":5,"lasts":100,"turns_into":"mush"},
		{"do":"item_define","item":"ink","max_stack":9,"fields":{"maker":{"type":"id","merge":"origin","default":"nobody"}}},
		{"do":"item_define","item":"sack"},{"do":"item_define","item":"potion","max_stack":3},{"do":"item_define","item":"sword","tags":["weapon"],"bind":true,"gives":[{"effect":"light","in":["equipment"]}]},)");
	int32 Serial = 0;
	auto Run = [&](Tests::FSQLFixture& Sql, const FString& Input, int64 Now, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("ada"), bool bPreview = false)
	{
		FESGRequest R;
		R.Scope = &Sql == &Home ? TEXT("home") : TEXT("harbor");
		R.Issuer = Issuer;
		R.Request = FString::Printf(TEXT("step_%d"),++Serial);
		R.Input = Input;
		R.Now = Now;
		R.bPreview = bPreview;
		const auto Reply = Sql.Run(R);
		TestTrue(Input.Left(160) + TEXT(" ") + Reply.Reason,Reply.bAccepted == !*Failure && Reply.Reason == Failure);
		return Parse(Reply.Output);
	};
	auto Ask = [&](Tests::FSQLFixture& Sql, const FString& Input, const TCHAR* Issuer = TEXT("ada")) { return Run(Sql,Input,1000000000,TEXT(""),Issuer,true); };
	auto Inspect = [&](Tests::FSQLFixture& Sql, const TCHAR* Stack) { return Ask(Sql,FString::Printf(TEXT(R"({"do":"item_inspect","stack":"%s"})"),Stack)); };
	auto Speed = [&](Tests::FSQLFixture& Sql) { return Num(*Ask(Sql,TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"speed"})")),TEXT("amount")); };
	auto Units = [&](Tests::FSQLFixture& Sql, const TCHAR* Item, const TCHAR* Role = TEXT("storage"))
	{
		// Bags inside other bags count too. Nobody abroad knows the names of the containers beforehand.
		int64 Sum = 0;
		const auto Seen = Ask(Sql,TEXT(R"({"do":"item_bags"})"));
		for (const auto& Pair : Obj(*Seen,TEXT("bags"))->Values)
			if (!Pair.Value->AsObject()->HasField(TEXT("parent")) && Str(*Pair.Value->AsObject(),TEXT("role")) == Role)
				Sum += Int(*Ask(Sql,FString::Printf(TEXT(R"({"do":"item_tagged","from":"%s","item":"%s"})"),*Pair.Key,Item)),TEXT("count"));
		return Sum;
	};
	Run(Home,FString(TEXT(R"({"do":[)")) + Shared + TEXT(R"({"do":"item_define","item":"relic","fields":{"mark":{"type":"text"}}},
		{"do":"item_container_define","kind":"pack","revision":0,"slots":8,"travels":true},
		{"do":"item_container_add","container":"bag","owner":"ada","kind":"pack"},{"do":"item_container_add","container":"chest","owner":"ada","role":"house"},
		{"do":"item_container_add","container":"gear","owner":"ada","role":"equipment","travels":true,"slot_names":[{"name":"main_hand","accepts":["weapon"]},{"name":"off_hand"}]},
		{"do":"item_give","item":"ore","to":"bag","stack":"lot","count":5,"cost":17,"slot":3},{"do":"item_give","item":"berry","to":"bag","stack":"fruit","count":2,"cost":2},
		{"do":"item_give","item":"sack","to":"bag","stack":"pouch"},{"do":"item_container_add","container":"purse","parent":"pouch","slots":4},{"do":"item_give","item":"ore","to":"purse","stack":"coins","count":3,"cost":4,"quality":1},
		{"do":"item_give","item":"relic","to":"bag","stack":"relic","state":{"mark":"for ada"}},{"do":"item_give","item":"sword","to":"gear","stack":"blade","slot_name":"main_hand"},
		{"do":"item_give","item":"ink","to":"bag","stack":"ink","count":2,"state":{"maker":"eve"}},{"do":"item_give","item":"ink","to":"bag","count":3,"state":{"maker":"zoe"}},
		{"do":"item_give","item":"ore","to":"chest","stack":"stock","count":9},{"do":"item_pin","pin":"quick_1","stack":"lot"},{"do":"item_preset_save","preset":"fight","container":"gear"}]})"),0);
	Run(Host,FString(TEXT(R"({"do":[)")) + Shared + TEXT(R"({"do":"item_container_add","container":"bag","owner":"bob"},
		{"do":"item_give","item":"ore","to":"bag","stack":"lot","count":7,"cost":7},{"do":"item_give","item":"sword","to":"bag","stack":"blade"}]})"),1000,TEXT(""),TEXT("bob"));

	FESGResult Confirmed;
	FESGTransferPolicy Policy;
	Policy.Trust = [](const FESGTransfer&) { return true; };
	Policy.Disclose = [](const FESGTransfer&) { return true; };
	Policy.AllowCancel = [](const FESGTransfer&, FString& Evidence) { Evidence = TEXT("never_admitted"); return true; };
	UseDeclaredTravel(Policy);
	int64 Checkpoint = 0;
	auto Go = [&](Tests::FSQLFixture& Sql, const TCHAR* Trip, EStage Stage, int64 Now, int64 Writer, const TCHAR* Refusal = TEXT(""))
	{
		FESGTransfer T;
		T.Player = TEXT("player_1");
		T.Character = TEXT("ada");
		T.Origin = TEXT("home");
		T.Destination = TEXT("harbor");
		T.TransferId = Trip;
		T.Catalog = TEXT("catalog_1");
		T.Request = FString::Printf(TEXT("%s_%d_%d"),Trip,int32(Stage),++Serial);
		T.Stage = Stage;
		T.Now = Now;
		T.Writer = Writer;
		if (Stage != EStage::Admit) ++Checkpoint;
		T.Checkpoint = T.ProfileRevision = Checkpoint;
		if (Stage != EStage::Depart && Stage != EStage::Export) T.Payload = Str(*Parse(Confirmed.Output),TEXT("payload"));
		auto Reply = MakeShared<FESGResult>();
		SubmitTransfer(Sql.Db.ToSharedRef(),T,Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
		Sql.Drain();
		TestTrue(FString::Printf(TEXT("Stage %d of %s: %s"),int32(Stage),Trip,*Reply->Reason),Reply->Reason == Refusal && Reply->bAccepted == !*Refusal);
		if (Reply->bAccepted && (Stage == EStage::Depart || Stage == EStage::Export)) Confirmed = *Reply;
		return Int(*Parse(Reply->Output),TEXT("writer"));
	};

	// Something that is promised keeps the character at home.
	Run(Home,TEXT(R"({"do":"item_hold","hold":"sale","stacks":["coins"]})"),30);
	Go(Home,TEXT("early"),EStage::Depart,30,0,TEXT("reserved_cargo"));
	Run(Home,TEXT(R"({"do":"item_release","hold":"sale","generation":1})"),30);
	const int64 HomeWriter = Go(Home,TEXT("first"),EStage::Depart,40,0);
	const FString Luggage = Str(*Parse(Confirmed.Output),TEXT("payload"));
	TestTrue(TEXT("The chest stays, the relic comes along"),!Luggage.Contains(TEXT("stock")) && Luggage.Contains(TEXT("for ada")));
	TestTrue(TEXT("The bags at home are empty"),Units(Home,TEXT("ore")) == 0 && Units(Home,TEXT("sword"),TEXT("equipment")) == 0 && Units(Home,TEXT("ore"),TEXT("house")) == 9);
	TestTrue(TEXT("Its effect ended and the pin is free"),Speed(Home) == 100. && !Bool(*Ask(Home,TEXT(R"({"do":"item_pin_read","pin":"quick_1"})")),TEXT("value"),true));

	const int64 HostWriter = Go(Host,TEXT("first"),EStage::Admit,1000,0);
	TestTrue(TEXT("The same things abroad"),Units(Host,TEXT("ore")) == 8 && Units(Host,TEXT("berry")) == 2 && Units(Host,TEXT("sword"),TEXT("equipment")) == 1 && Speed(Host) == 110.);
	TestTrue(TEXT("Bob keeps his own"),Int(*Ask(Host,TEXT(R"({"do":"item_count","from":"bag","item":"ore"})"),TEXT("bob")),TEXT("count")) == 7);
	const auto Pinned = Ask(Host,TEXT(R"({"do":"item_pin_read","pin":"quick_1"})"));
	const FString Lot = Str(*Pinned,TEXT("stack"));
	const auto There = Inspect(Host,*Lot);
	TestTrue(TEXT("The pin came along to a stack with a name of its own"),Bool(*Pinned,TEXT("value")) && Lot != TEXT("lot") && Int(*There,TEXT("count")) == 5 && Int(*There,TEXT("cost")) == 17 && Int(*There,TEXT("slot")) == 3);
	const FString Bag = Str(*There,TEXT("container"));
	TestTrue(TEXT("The bag has a free name"),Bag != TEXT("bag") && !Bag.IsEmpty());
	// Two ore from the purse are spent, two potions are found, and one ore goes to Bob.
	Run(Host,FString::Printf(TEXT(R"({"do":[{"do":"item_take","from":"%s","item":"ore","quality":1,"count":2},{"do":"item_give","item":"potion","to":"%s","stack":"found","count":2,"cost":6},{"do":"item_move","stack":"%s","from":"%s","to":"bag","count":1}]})"),*Bag,*Bag,*Lot,*Bag),1010);
	Run(Host,TEXT(R"({"do":"item_preset_save","preset":"visit","container":"gear"})"),1010);
	Run(Host,FString::Printf(TEXT(R"({"do":"item_job_start","job":"late","duration":5,"from":"%s","price":[{"item":"potion"}],"output":{"item":"mush","to":"%s"}})"),*Bag,*Bag),1010);
	Go(Host,TEXT("first"),EStage::Export,1012,HostWriter,TEXT("outstanding_claim"));
	Run(Host,TEXT(R"({"do":"item_job_cancel","job":"late"})"),1013);
	Go(Host,TEXT("first"),EStage::Export,1030,HostWriter);
	const auto Rest = Ask(Host,TEXT(R"({"do":"item_bags"})"));
	TestTrue(TEXT("Nothing of hers stays abroad"),Obj(*Rest,TEXT("bags"))->Values.IsEmpty() && Obj(*Rest,TEXT("presets"))->Values.IsEmpty() && Speed(Host) == 100.);
	TestTrue(TEXT("Bob has one more"),Int(*Ask(Host,TEXT(R"({"do":"item_count","from":"bag","item":"ore"})"),TEXT("bob")),TEXT("count")) == 8);

	if (!Home.Reopen()) return false;
	Go(Home,TEXT("first"),EStage::Return,200,HomeWriter);
	const auto Back = Inspect(Home,TEXT("lot")), Coins = Inspect(Home,TEXT("coins")), Fruit = Inspect(Home,TEXT("fruit")), Blade = Inspect(Home,TEXT("blade"));
	TestTrue(TEXT("The old name, the old place and an exact cost"),Int(*Back,TEXT("count")) == 4 && Int(*Back,TEXT("cost")) == 14 && Int(*Back,TEXT("slot")) == 3 && Str(*Back,TEXT("container")) == TEXT("bag"));
	TestTrue(TEXT("The purse in the sack"),Int(*Coins,TEXT("count")) == 1 && Int(*Coins,TEXT("cost")) == 2 && Str(*Coins,TEXT("container")) == TEXT("purse"));
	TestTrue(TEXT("Seventy of a hundred are over for the berries"),Int(*Fruit,TEXT("count")) == 2 && Int(*Fruit,TEXT("expires")) == 230);
	TestTrue(TEXT("Worn again in the same hand"),Int(*Blade,TEXT("slot"),-1) == 0 && Str(*Blade,TEXT("bound")) == TEXT("ada") && Speed(Home) == 110.);
	TestEqual(TEXT("What nobody abroad knew"),Str(*Obj(*Inspect(Home,TEXT("relic")),TEXT("state")),TEXT("mark")),FString(TEXT("for ada")));
	TestTrue(TEXT("The find and the untouched chest"),Units(Home,TEXT("potion")) == 2 && Units(Home,TEXT("ore"),TEXT("house")) == 9);
	TestEqual(TEXT("The pin"),Str(*Ask(Home,TEXT(R"({"do":"item_pin_read","pin":"quick_1"})")),TEXT("stack")),FString(TEXT("lot")));
	Run(Home,TEXT(R"({"do":[{"do":"item_move","stack":"blade","from":"gear","to":"bag"},{"do":"item_preset_wear","preset":"fight","from":"bag"}]})"),200);
	TestTrue(TEXT("The preset finds the blade again"),Int(*Inspect(Home,TEXT("blade")),TEXT("slot"),-1) == 0 && Speed(Home) == 110.);
	// Each bottle still knows who made it.
	Run(Home,TEXT(R"({"do":"item_move","stack":"ink","from":"bag","to":"chest","count":2})"),200);
	TestEqual(TEXT("The three that stay"),Str(*Obj(*Inspect(Home,TEXT("ink")),TEXT("state")),TEXT("maker")),FString(TEXT("zoe")));
	Run(Home,TEXT(R"({"do":"item_migrate","revision":0,"updates":[]})"),200);

	// The next departure is called off. Everything lies as before.
	const auto Contents = [&] { auto Seen = Ask(Home,TEXT(R"({"do":"item_contents","container":"bag"})")); FString All; for (const auto& Pair : Obj(*Seen,TEXT("contents"))->Values) { const auto& Row = *Pair.Value->AsObject(); All += FString::Printf(TEXT("%s %lld %lld %lld, "),*Pair.Key,Int(Row,TEXT("count")),Int(Row,TEXT("slot")),Int(Row,TEXT("cost"),-1)); } TArray<FString> Parts; All.ParseIntoArray(Parts,TEXT(", ")); Parts.Sort(); return FString::Join(Parts,TEXT(", ")); };
	const FString Before = Contents();
	const int64 Second = Go(Home,TEXT("second"),EStage::Depart,210,0);
	TestTrue(TEXT("Empty again"),Contents().IsEmpty());
	Go(Home,TEXT("second"),EStage::Cancel,211,Second);
	TestEqual(TEXT("Everything lies as before"),Contents(),Before);

	// While she is away somebody fills the bag. What finds no place waits in the luggage, and only comes out of it.
	const int64 Third = Go(Home,TEXT("third"),EStage::Depart,220,0);
	Run(Home,TEXT(R"({"do":"item_give","item":"sack","to":"bag","count":7})"),221);
	Go(Home,TEXT("third"),EStage::Cancel,222,Third);
	TestTrue(TEXT("Nothing is lost"),Units(Home,TEXT("ore")) + Units(Home,TEXT("ore"),TEXT("luggage")) == 5 && Units(Home,TEXT("potion")) + Units(Home,TEXT("potion"),TEXT("luggage")) == 2 && Units(Home,TEXT("relic")) + Units(Home,TEXT("relic"),TEXT("luggage")) == 1 && Speed(Home) == 110.);
	TestTrue(TEXT("Some of it waits"),Units(Home,TEXT("sack"),TEXT("luggage")) + Units(Home,TEXT("ore"),TEXT("luggage")) + Units(Home,TEXT("relic"),TEXT("luggage")) + Units(Home,TEXT("potion"),TEXT("luggage")) > 0);
	Run(Home,TEXT(R"({"do":"item_move","stack":"stock","from":"chest","to":"luggage"})"),223,TEXT("no_deposits"));
	Run(Home,TEXT(R"({"do":"item_migrate","revision":1,"updates":[]})"),224);
	return true;
}

namespace ESG::World
{
	/** The journeys of one character in memory, without the ticket around the items. */
	struct FItemJourney
	{
		FESGTransfer Ticket;
		TSharedRef<FJsonObject> Records = MakeShared<FJsonObject>();

		explicit FItemJourney(const TCHAR* Who)
		{
			Ticket.Player = FString(TEXT("player_")) + Who;
			Ticket.Character = Who;
			Ticket.Origin = TEXT("home");
			Ticket.Destination = TEXT("harbor");
		}
		/** Pack what leaves, then run the steps that belong to the stage. The answer is empty, or why it was refused. */
		FString Go(FFixture& Side, EESGTransferStage Stage, int64 Now)
		{
			// Every departure has a ticket of its own.
			if (Stage == EESGTransferStage::Depart) Ticket.TransferId = FString::Printf(TEXT("trip_%lld"),Now);
			Ticket.Stage = Stage;
			Ticket.Now = Now;
			FString Problem;
			if ((Stage == EESGTransferStage::Depart || Stage == EESGTransferStage::Export) && !ESGItems::PackItems(Ticket,Ticket.Character,*Side.State,*Records,Problem)) return Problem;
			TArray<TSharedPtr<FJsonValue>> Steps;
			ESGItems::InstallItems(Ticket,Ticket.Character,*Side.State,*Records,Steps,Problem);
			for (const auto& Step : Steps) Side.Execute(Json(*Step->AsObject()),Now,TEXT("host"));
			return Problem;
		}
		/** The record of the first stack of an item. */
		FJsonObject& Data(const TCHAR* Item)
		{
			FString Found = TEXT("none");
			for (const auto& Pair : Records->Values) if (Str(*Obj(*Pair.Value->AsObject(),TEXT("data")),TEXT("item")) == Item) Found = Pair.Key;
			return Ensure(Ensure(*Records,Found),TEXT("data"));
		}
		/** The descriptions of the containers. */
		FJsonObject& Bags()
		{
			FString Found = TEXT("none");
			for (const auto& Pair : Records->Values) if (Str(*Pair.Value->AsObject(),TEXT("kind")) == TEXT("item_bags")) Found = Pair.Key;
			return Ensure(Ensure(Ensure(*Records,Found),TEXT("data")),TEXT("bags"));
		}
	};
}

// A souvenir from a world with more content never keeps a player out of the own world. It waits until home knows it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemTravelUnknown, "UnrealExtendedSQLGameplay.Items.TravelUnknown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemTravelUnknown::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	World::FFixture Home{*this}, Host{*this};
	World::FItemJourney Trip(TEXT("ada"));
	auto Inspect = [&](const TCHAR* Stack, int64 At) { Home.Execute(FString::Printf(TEXT(R"({"do":"item_inspect","stack":"%s"})"),Stack),At,TEXT("ada")); return Home.Result; };
	auto Parcels = [&](int64 At) { Home.Execute(TEXT(R"({"do":"item_due","kind":"parcel"})"),At,TEXT("host")); return Home.Result; };
	Home.Execute(TEXT(R"({"do":[{"do":"item_define","item":"ore","max_stack":10},{"do":"item_define","item":"herb","max_stack":5},{"do":"item_container_add","container":"bag","owner":"ada","slots":8,"travels":true},
		{"do":"item_give","item":"herb","to":"bag","stack":"tea","count":2,"cost":6}]})"));
	TestEqual(TEXT("She leaves"),Trip.Go(Home,EStage::Depart,10),FString());
	// Home gives the herb another name while she is away.
	Home.Execute(TEXT(R"({"do":"item_migrate","revision":0,"updates":[{"item":"herb","renamed":"tea_leaf"}]})"),20,TEXT("host"));
	Host.Execute(TEXT(R"({"do":[{"do":"item_define","item":"ore","max_stack":10},{"do":"item_define","item":"herb","max_stack":5},{"do":"item_define","item":"shell","max_stack":9},{"do":"item_define","item":"crate"}]})"));
	TestEqual(TEXT("She arrives"),Trip.Go(Host,EStage::Admit,1000),FString());
	Host.Execute(TEXT(R"({"do":[{"do":"item_give","item":"shell","to":"bag","stack":"shells","count":3,"cost":9},{"do":"item_give","item":"crate","to":"bag","stack":"crate"},
		{"do":"item_container_add","container":"crate_in","parent":"crate"},{"do":"item_give","item":"ore","to":"crate_in","stack":"lump","count":2,"cost":8}]})"),1001,TEXT("ada"));
	TestEqual(TEXT("She goes home"),Trip.Go(Host,EStage::Export,1002),FString());
	TestEqual(TEXT("She is home"),Trip.Go(Home,EStage::Return,30),FString());
	TestTrue(TEXT("Shells and crate wait"),Int(*Home.Result,TEXT("count")) == 2 && Arr(*Home.Result,TEXT("kept")).Num() == 2);
	const auto Tea = Inspect(TEXT("tea"),30);
	TestTrue(TEXT("The herb has its new name"),Str(*Tea,TEXT("item")) == TEXT("tea_leaf") && Int(*Tea,TEXT("count")) == 2 && Int(*Tea,TEXT("cost")) == 6);
	const auto Lump = Inspect(TEXT("lump"),30);
	TestTrue(TEXT("The ore from the crate is at hand"),Str(*Lump,TEXT("container")) == TEXT("bag") && Int(*Lump,TEXT("cost")) == 8);
	auto Waiting = Parcels(30);
	TestTrue(TEXT("The host sees both, and nothing is due"),Int(*Waiting,TEXT("count")) == 2 && !Waiting->HasField(TEXT("next")) && ESGItems::NextItemWork(*Home.State,30) == -1);
	const auto Seen = Look(*Home.State,TEXT("test_world"),TEXT("ada"),*Parse(TEXT(R"({"ask":"item_work"})")),30);
	TestTrue(TEXT("So does she"),Seen && Obj(*Seen,TEXT("parcels"))->Values.Num() == 2);
	const auto Others = Look(*Home.State,TEXT("test_world"),TEXT("bob"),*Parse(TEXT(R"({"ask":"item_work"})")),30);
	TestTrue(TEXT("Nobody else does"),Others && Obj(*Others,TEXT("parcels"))->Values.IsEmpty());
	Home.Restart();
	Home.Execute(TEXT(R"({"do":[{"do":"item_define","item":"shell","max_stack":9},{"do":"item_define","item":"crate"}]})"),40,TEXT("host"));
	TestTrue(TEXT("Now the alarm has work"),ESGItems::NextItemWork(*Home.State,40) >= 0);
	Home.Execute(TEXT(R"({"do":"item_wake"})"),40,TEXT("host"));
	TestTrue(TEXT("Both are unpacked"),Int(*Home.Result,TEXT("count")) == 2 && Int(*Home.Result,TEXT("deferred")) == 0 && ESGItems::NextItemWork(*Home.State,40) == -1);
	const auto Shells = Inspect(TEXT("shells"),40);
	TestTrue(TEXT("Three shells"),Int(*Shells,TEXT("count")) == 3 && Int(*Shells,TEXT("cost")) == 9 && Str(*Shells,TEXT("container")) == TEXT("bag"));
	TestFalse(TEXT("The crate has its interior again"),Str(*Inspect(TEXT("crate"),40),TEXT("inner")).IsEmpty());

	// A damaged record keeps nobody out either. After some tries it waits for the host.
	TestEqual(TEXT("She leaves again"),Trip.Go(Home,EStage::Depart,50),FString());
	Trip.Data(TEXT("shell")).SetNumberField(TEXT("count"),7);
	Trip.Data(TEXT("shell")).SetBoolField(TEXT("stuck"),true);
	// Her bag is gone as well, and what is left of its description makes no sense.
	Home.Execute(TEXT(R"({"do":"item_container_remove","container":"bag"})"),50,TEXT("ada"));
	Ensure(Trip.Bags(),TEXT("bag")).SetNumberField(TEXT("slots"),-3);
	TestEqual(TEXT("The journey is called off"),Trip.Go(Home,EStage::Cancel,51),FString());
	TestTrue(TEXT("All but the shells are back"),Int(*Home.Result,TEXT("count")) == 3 && Arr(*Home.Result,TEXT("kept")).Num() == 1);
	TestEqual(TEXT("In the luggage"),Str(*Inspect(TEXT("tea"),51),TEXT("container")),FString(TEXT("luggage")));
	int32 Tries = 0;
	for (int64 At = 51; Tries < 40; ++Tries)
	{
		const int64 Due = ESGItems::NextItemWork(*Home.State,At);
		if (Due < 0) break;
		At = FMath::Max(At,Due);
		Home.Execute(TEXT(R"({"do":"item_wake"})"),At,TEXT("host"));
	}
	Waiting = Parcels(100000000);
	const auto* Row = Arr(*Waiting,TEXT("rows")).Num() ? World::AsRow(Arr(*Waiting,TEXT("rows"))[0]) : nullptr;
	if (!TestTrue(TEXT("Twelve tries"),Row && Tries == 12 && Bool(*Row,TEXT("stuck")) && Str(*Row,TEXT("reason")) == TEXT("invalid_cargo"))) return false;
	Home.Execute(FString::Printf(TEXT(R"({"do":"item_retry","kind":"parcel","id":"%s","drop":true})"),*Str(*Row,TEXT("id"))),100000000,TEXT("host"));
	TestEqual(TEXT("The host decided"),Int(*Parcels(100000000),TEXT("count")),int64(0));
	Home.Execute(TEXT(R"({"do":"item_migrate","revision":1,"updates":[]})"),100000000,TEXT("host"));
	return true;
}

// The same through the real ticket. Bob leaves with the sword of Ada while she is still there.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemTravelTogether, "UnrealExtendedSQLGameplay.Items.TravelTogetherSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemTravelTogether::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	Tests::FSQLFixture Home(*this), Host(*this);
	if (!Home.Open() || !Host.Open()) return false;
	const TCHAR* Known = TEXT(R"({"do":"item_define","item":"ore","max_stack":10},{"do":"item_define","item":"sword"},{"do":"item_define","item":"coin","max_stack":100})");
	int32 Serial = 0;
	auto Run = [&](Tests::FSQLFixture& Sql, const FString& Input, int64 Now, const TCHAR* Issuer)
	{
		FESGRequest R;
		R.Scope = &Sql == &Home ? TEXT("home") : TEXT("harbor");
		R.Issuer = Issuer;
		R.Request = FString::Printf(TEXT("step_%d"),++Serial);
		R.Input = Input;
		R.Now = Now;
		const auto Reply = Sql.Run(R);
		TestTrue(Input.Left(120) + TEXT(" ") + Reply.Reason,Reply.bAccepted);
		return Parse(Reply.Output);
	};
	Run(Home,FString(TEXT("{\"do\":[")) + Known + TEXT(R"(,{"do":"item_container_add","container":"bag","owner":"ada","travels":true},{"do":"item_container_add","container":"bobs","owner":"bob","travels":true},
		{"do":"item_give","item":"ore","to":"bag","stack":"ore_a","count":6,"cost":12},{"do":"item_give","item":"sword","to":"bag","stack":"sword_a"},{"do":"item_give","item":"ore","to":"bobs","stack":"ore_b","count":3},
		{"do":"item_define","item":"relic"},{"do":"item_container_add","container":"cleos","owner":"cleo","travels":true},{"do":"item_give","item":"relic","to":"cleos"},{"do":"item_give","item":"ore","to":"cleos","stack":"ore_c","count":8,"cost":80}]})"),0,TEXT("host"));
	// Bought one by one, for a hundred million each.
	FString Coins = TEXT(R"({"do":"item_give","item":"coin","to":"cleos","stack":"coins","cost":100000000})");
	for (int32 I=1; I<40; ++I) Coins += TEXT(R"(,{"do":"item_give","item":"coin","to":"cleos","cost":100000000})");
	Run(Home,TEXT("{\"do\":[") + Coins + TEXT("]}"),1,TEXT("cleo"));
	Run(Host,FString(TEXT("{\"do\":[")) + Known + TEXT("]}"),1000,TEXT("host"));
	FESGTransferPolicy Policy;
	Policy.Trust = [](const FESGTransfer&) { return true; };
	Policy.Disclose = [](const FESGTransfer&) { return true; };
	Policy.AllowCancel = [](const FESGTransfer&, FString& Evidence) { Evidence = TEXT("player_decision"); return true; };
	UseDeclaredTravel(Policy);
	struct FTraveller { FString Payload; int64 Checkpoint = 0, HomeWriter = 0, HostWriter = 0; };
	TMap<FString,FTraveller> All;
	auto Go = [&](Tests::FSQLFixture& Sql, const TCHAR* Who, EStage Stage, int64 Now)
	{
		auto& Mine = All.FindOrAdd(Who);
		FESGTransfer T;
		T.Player = FString(TEXT("player_")) + Who;
		T.Character = Who;
		T.Origin = TEXT("home");
		T.Destination = TEXT("harbor");
		T.TransferId = FString(TEXT("trip_of_")) + Who;
		T.Catalog = TEXT("catalog_1");
		T.Request = FString::Printf(TEXT("%s_%d_%d"),Who,int32(Stage),++Serial);
		T.Stage = Stage;
		T.Now = Now;
		T.Writer = &Sql == &Home ? Mine.HomeWriter : Mine.HostWriter;
		if (Stage != EStage::Admit) ++Mine.Checkpoint;
		T.Checkpoint = T.ProfileRevision = Mine.Checkpoint;
		if (Stage != EStage::Depart && Stage != EStage::Export) T.Payload = Mine.Payload;
		auto Reply = MakeShared<FESGResult>();
		SubmitTransfer(Sql.Db.ToSharedRef(),T,Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
		Sql.Drain();
		TestTrue(FString::Printf(TEXT("Stage %d of %s: %s"),int32(Stage),Who,*Reply->Reason),Reply->bAccepted);
		const auto Out = Parse(Reply->Output);
		(&Sql == &Home ? Mine.HomeWriter : Mine.HostWriter) = Int(*Out,TEXT("writer"));
		if (Stage == EStage::Depart || Stage == EStage::Export) Mine.Payload = Str(*Out,TEXT("payload"));
	};
	for (const TCHAR* Who : {TEXT("ada"),TEXT("bob")}) { Go(Home,Who,EStage::Depart,10); Go(Host,Who,EStage::Admit,1000); }
	Run(Host,TEXT(R"({"do":"item_move","moves":[{"stack":"sword_a","from":"bag","to":"bobs"},{"stack":"ore_a","from":"bag","to":"bobs","count":2}]})"),1001,TEXT("ada"));
	Go(Host,TEXT("bob"),EStage::Export,1002);
	Go(Home,TEXT("bob"),EStage::Return,20);
	Go(Home,TEXT("ada"),EStage::Cancel,30);
	auto Count = [&](const TCHAR* Bag, const TCHAR* Item, const TCHAR* Who) { return Int(*Run(Home,FString::Printf(TEXT(R"({"do":"item_count","from":"%s","item":"%s"})"),Bag,Item),40,Who),TEXT("count")); };
	TestTrue(TEXT("The sword and two ore are with Bob"),Count(TEXT("bobs"),TEXT("sword"),TEXT("bob")) == 1 && Count(TEXT("bobs"),TEXT("ore"),TEXT("bob")) == 5);
	TestTrue(TEXT("And only there"),Count(TEXT("bag"),TEXT("sword"),TEXT("ada")) == 0 && Count(TEXT("bag"),TEXT("ore"),TEXT("ada")) == 4);

	// The harbor does not know the relic, so it stays packed. Everything comes home, and a release can follow.
	Go(Home,TEXT("cleo"),EStage::Depart,50);
	Go(Host,TEXT("cleo"),EStage::Admit,1100);
	Run(Host,TEXT(R"({"do":"item_take","item":"ore","from":"cleos","count":3})"),1101,TEXT("cleo"));
	Run(Host,TEXT(R"({"do":"item_give","item":"sword","to":"cleos"})"),1102,TEXT("cleo"));
	Go(Host,TEXT("cleo"),EStage::Export,1103);
	Go(Home,TEXT("cleo"),EStage::Return,60);
	const auto Purse = Run(Home,TEXT(R"({"do":"item_inspect","stack":"coins"})"),61,TEXT("cleo"));
	TestTrue(TEXT("Forty coins for four thousand million"),Int(*Purse,TEXT("count")) == 40 && Int(*Purse,TEXT("cost")) == 4000000000LL);
	TestTrue(TEXT("The relic, five ore and a new sword"),Int(*Run(Home,TEXT(R"({"do":"item_count","from":"cleos","item":"relic"})"),61,TEXT("cleo")),TEXT("count")) == 1 &&
		Int(*Run(Home,TEXT(R"({"do":"item_count","from":"cleos","item":"ore"})"),61,TEXT("cleo")),TEXT("count")) == 5 && Int(*Run(Home,TEXT(R"({"do":"item_count","from":"cleos","item":"sword"})"),61,TEXT("cleo")),TEXT("count")) == 1);
	Run(Home,TEXT(R"({"do":"item_migrate","revision":0,"updates":[{"item":"ore","title":"Iron ore"}]})"),62,TEXT("host"));
	return true;
}

// The reasons that keep a character at home. Nothing changes until they are gone.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemTravelRefusals, "UnrealExtendedSQLGameplay.Items.TravelRefusals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemTravelRefusals::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	World::FFixture Home{*this};
	World::FItemJourney Trip(TEXT("ada"));
	auto Refused = [&](const TCHAR* Reason)
	{
		const FString Before = Json(*Home.State);
		TestEqual(Reason,Trip.Go(Home,EStage::Depart,5),FString(Reason));
		TestEqual(TEXT("Unchanged"),Json(*Home.State),Before);
	};
	Home.Execute(TEXT(R"({"do":[{"do":"item_define","item":"blade"},{"do":"item_define","item":"idol","portable":false},{"do":"item_define","item":"sack"},{"do":"item_container_add","container":"bag","owner":"ada","travels":true},
		{"do":"item_give","item":"sack","to":"bag","stack":"sack"},{"do":"item_container_add","container":"inside","parent":"sack"},{"do":"item_give","item":"blade","to":"inside","stack":"blade"},{"do":"item_give","item":"idol","to":"inside","stack":"idol"}]})"),0,TEXT("ada"));
	Refused(TEXT("excluded_cargo"));
	Home.Execute(TEXT(R"({"do":"item_take","from":"inside","stack":"idol"})"),1,TEXT("ada"));
	Home.Execute(TEXT(R"({"do":"item_hold","hold":"sale","stacks":["blade"]})"),1,TEXT("ada"));
	Refused(TEXT("reserved_cargo"));
	Home.Execute(TEXT(R"({"do":"item_release","hold":"sale","generation":1})"),1,TEXT("ada"));
	Home.Execute(TEXT(R"({"do":[{"do":"item_define","item":"coin"},{"do":"item_container_add","container":"chest","owner":"ada"},{"do":"item_give","item":"coin","to":"chest"},
		{"do":"item_attempt_start","attempt":"polish","stack":"blade","deadline":90,"chance":0.5,"fee":{"from":"chest","item":"coin"}}]})"),1,TEXT("ada"));
	Refused(TEXT("outstanding_claim"));
	Home.Execute(TEXT(R"({"do":"item_attempt_end","attempt":"polish","disconnect":true})"),2,TEXT("ada"));
	Home.Execute(TEXT(R"({"do":"item_attempt_end","attempt":"polish","refund":true})"),2,TEXT("ada"));
	const auto Clean = Parse(Json(*Home.State));
	Ensure(Ensure(Ensure(Ensure(Ensure(*Home.State,TEXT("items")),TEXT("stacks")),TEXT("blade")),TEXT("links")),TEXT("engraving")).SetNumberField(TEXT("base"),1);
	Refused(TEXT("linked_cargo"));
	Home.State = Clean;
	TestEqual(TEXT("Now she can go"),Trip.Go(Home,EStage::Depart,5),FString());
	TestTrue(TEXT("And took everything"),Int(*Home.Result,TEXT("count")) == 2);
	return true;
}

// Two friends leave the same home and give things to each other abroad. Whatever happens afterwards, home never has
// more than it had before.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemTravelGifts, "UnrealExtendedSQLGameplay.Items.TravelGifts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemTravelGifts::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	World::FFixture Home{*this}, Host{*this};
	World::FItemJourney Ada(TEXT("ada")), Bob(TEXT("bob"));
	auto Units = [&](World::FFixture& Side, const TCHAR* Bag, const TCHAR* Item)
	{
		if (!Obj(*Obj(*Side.State,TEXT("items")),TEXT("containers"))->HasField(Bag)) return int64(0);
		Side.Execute(FString::Printf(TEXT(R"({"do":"item_count","from":"%s","item":"%s"})"),Bag,Item),90,TEXT("host"));
		return Int(*Side.Result,TEXT("count"));
	};
	auto Total = [&](const TCHAR* Text) { TestTrue(Text,Units(Home,TEXT("bag"),TEXT("ore")) + Units(Home,TEXT("bobs"),TEXT("ore")) == 15 && Units(Home,TEXT("bag"),TEXT("potion")) + Units(Home,TEXT("bobs"),TEXT("potion")) == 8 &&
		Units(Home,TEXT("bag"),TEXT("sword")) + Units(Home,TEXT("bobs"),TEXT("sword")) == 1 && Units(Home,TEXT("bag"),TEXT("coin")) == 40); };
	const FString Known = TEXT(R"({"do":"item_define","item":"ore","max_stack":20},{"do":"item_define","item":"potion","max_stack":20},{"do":"item_define","item":"sword"},{"do":"item_define","item":"coin","max_stack":1000})");
	Home.Execute(TEXT("{\"do\":[") + Known + TEXT(R"(,{"do":"item_define","item":"relic"},{"do":"item_container_add","container":"bag","owner":"ada","travels":true},{"do":"item_container_add","container":"bobs","owner":"bob","travels":true}]})"));
	// Things that harbor does not know lie between the others, so numbers of both worlds come home together.
	Home.Execute(TEXT(R"({"do":[{"do":"item_give","item":"relic","to":"bag"},{"do":"item_give","item":"ore","to":"bag","stack":"ore_a","count":10,"cost":50},{"do":"item_give","item":"relic","to":"bag"},{"do":"item_give","item":"potion","to":"bag","stack":"pot_a","count":6},
		{"do":"item_give","item":"relic","to":"bag"},{"do":"item_give","item":"sword","to":"bag","stack":"sword_a"},{"do":"item_give","item":"ore","to":"bobs","stack":"ore_b","count":5,"cost":10},{"do":"item_give","item":"potion","to":"bobs","stack":"pot_b","count":2}]})"));
	for (int32 I=0; I<40; ++I) Home.Execute(TEXT(R"({"do":"item_give","item":"coin","to":"bag","cost":100000000})"));
	Host.Execute(TEXT("{\"do\":[") + Known + TEXT(R"(,{"do":"item_container_add","container":"carls","owner":"carl"}]})"));
	Total(TEXT("At the beginning"));

	for (auto* Trip : {&Ada,&Bob}) TestTrue(TEXT("Off they go"),Trip->Go(Home,EStage::Depart,10).IsEmpty() && Trip->Go(Host,EStage::Admit,1000).IsEmpty());
	Host.Execute(TEXT(R"({"do":"item_move","moves":[{"stack":"ore_a","from":"bag","to":"bobs","count":4},{"stack":"pot_a","from":"bag","to":"bobs"},{"stack":"sword_a","from":"bag","to":"bobs"}]})"),1001,TEXT("ada"));
	TestTrue(TEXT("The gifts joined his own"),Units(Host,TEXT("bobs"),TEXT("ore")) == 9 && Units(Host,TEXT("bobs"),TEXT("potion")) == 8);
	TestTrue(TEXT("Bob comes home with them"),Bob.Go(Host,EStage::Export,1002).IsEmpty() && Bob.Go(Home,EStage::Return,20).IsEmpty() && Units(Home,TEXT("bobs"),TEXT("ore")) == 9);
	TestTrue(TEXT("The journey of Ada is called off"),Ada.Go(Home,EStage::Cancel,30).IsEmpty() && Int(*Home.Result,TEXT("void")) == 11);
	Total(TEXT("What Bob brought is not there twice"));
	Home.Execute(TEXT(R"({"do":"item_inspect","stack":"ore_a"})"),30,TEXT("ada"));
	TestTrue(TEXT("Six ore at their exact price"),Int(*Home.Result,TEXT("count")) == 6 && Int(*Home.Result,TEXT("cost")) == 30);
	Home.Execute(TEXT(R"({"do":"item_migrate","revision":0,"updates":[]})"),31,TEXT("host"));

	// The other way round. Ada is home again before Bob brings something of hers.
	for (auto* Trip : {&Ada,&Bob}) TestTrue(TEXT("Off again"),Trip->Go(Home,EStage::Depart,40).IsEmpty() && Trip->Go(Host,EStage::Admit,2000).IsEmpty());
	Host.Execute(TEXT(R"({"do":"item_move","moves":[{"stack":"ore_a","from":"bag","to":"bobs","count":2},{"stack":"ore_a","from":"bag","to":"carls","count":1}]})"),2001,TEXT("ada"));
	bool bMarks = false;
	for (const auto& Pair : Obj(*Obj(*Host.State,TEXT("items")),TEXT("stacks"))->Values)
		bMarks |= Str(*Pair.Value->AsObject(),TEXT("container")) == TEXT("carls") && Json(*Pair.Value->AsObject()).Contains(TEXT("mark"));
	TestTrue(TEXT("Also with somebody who lives there the ore remembers its journey"),bMarks);
	TestTrue(TEXT("Everything of hers is back"),Ada.Go(Home,EStage::Cancel,50).IsEmpty() && Units(Home,TEXT("bag"),TEXT("ore")) == 6);
	TestTrue(TEXT("Bob comes later"),Bob.Go(Host,EStage::Export,2002).IsEmpty() && Bob.Go(Home,EStage::Return,60).IsEmpty() && Int(*Home.Result,TEXT("void")) == 2);
	Total(TEXT("Her two ore came back only once"));

	// An ordinary journey. What was given stays given. Nothing is left of the visit that Ada never ended.
	for (auto* Trip : {&Ada,&Bob}) TestTrue(TEXT("Off once more"),Trip->Go(Home,EStage::Depart,70).IsEmpty() && Trip->Go(Host,EStage::Admit,3000).IsEmpty());
	TestTrue(TEXT("Only what she brought this time"),Units(Host,TEXT("bag"),TEXT("ore")) == 6 && Units(Host,TEXT("bag"),TEXT("coin")) == 40);
	Host.Execute(TEXT(R"({"do":"item_move","stack":"ore_a","from":"bag","to":"bobs","count":3})"),3001,TEXT("ada"));
	for (auto* Trip : {&Ada,&Bob}) TestTrue(TEXT("Both come home"),Trip->Go(Host,EStage::Export,3002).IsEmpty() && Trip->Go(Home,EStage::Return,80).IsEmpty() && !Home.Result->HasField(TEXT("void")));
	Total(TEXT("At the end"));
	TestTrue(TEXT("Three more for Bob"),Units(Home,TEXT("bobs"),TEXT("ore")) == 12 && Units(Home,TEXT("bag"),TEXT("relic")) == 3);
	Home.Execute(TEXT(R"({"do":"item_migrate","revision":1,"updates":[{"item":"ore","title":"Iron ore"}]})"),91,TEXT("host"));
	Host.Execute(TEXT(R"({"do":"item_migrate","revision":0,"updates":[]})"),3100,TEXT("host"));
	return true;
}

// Ada gives things to Carl, who lives in the harbor, and Carl travels to her home. Once he has got a whole stack, once a
// part of one, and once units that joined his own. In every order of events her home has each of them once.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemTravelResident, "UnrealExtendedSQLGameplay.Items.TravelGiftsToResidents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemTravelResident::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	const FString Known = TEXT(R"({"do":"item_define","item":"ore","max_stack":20},{"do":"item_define","item":"potion","max_stack":20},{"do":"item_define","item":"sword"},)");
	struct FOrder { const TCHAR* Steps; bool bCarlHasThem; };
	// Ada's journey is called off (x) or she comes home (h). Carl leaves (l), arrives (a), or his journey is called off (c).
	for (const FOrder Order : {FOrder{TEXT("xla"),false},{TEXT("lxa"),false},{TEXT("xlcla"),false},{TEXT("lax"),true},{TEXT("laclax"),true},{TEXT("hla"),true}})
	{
		World::FFixture Home{*this}, Host{*this};
		World::FItemJourney Ada(TEXT("ada")), Carl(TEXT("carl"));
		Swap(Carl.Ticket.Origin,Carl.Ticket.Destination);
		Home.Execute(TEXT("{\"do\":[") + Known + TEXT(R"({"do":"item_container_add","container":"bag","owner":"ada","travels":true},{"do":"item_give","item":"ore","to":"bag","stack":"ore_a","count":10},
			{"do":"item_give","item":"potion","to":"bag","stack":"pot_a","count":6},{"do":"item_give","item":"sword","to":"bag","stack":"sword_a"}]})"));
		Host.Execute(TEXT("{\"do\":[") + Known + TEXT(R"({"do":"item_container_add","container":"carls","owner":"carl","travels":true},{"do":"item_give","item":"potion","to":"carls","count":2}]})"));
		TestTrue(TEXT("Ada visits the harbor"),Ada.Go(Home,EStage::Depart,10).IsEmpty() && Ada.Go(Host,EStage::Admit,1000).IsEmpty());
		Host.Execute(TEXT(R"({"do":"item_move","moves":[{"stack":"ore_a","from":"bag","to":"carls","count":4},{"stack":"pot_a","from":"bag","to":"carls"},{"stack":"sword_a","from":"bag","to":"carls"}]})"),1001,TEXT("ada"));
		int64 Now = 1001, Void = 0;
		for (const TCHAR* Step = Order.Steps; *Step; ++Step)
		{
			++Now;
			FString Problem;
			if (*Step == TEXT('h'))
			{
				Problem = Ada.Go(Host,EStage::Export,Now);
				Problem += Ada.Go(Home,EStage::Return,Now);
			}
			else if (*Step == TEXT('x')) Problem = Ada.Go(Home,EStage::Cancel,Now);
			else if (*Step == TEXT('a')) Problem = Carl.Go(Home,EStage::Admit,Now);
			else Problem = Carl.Go(Host,*Step == TEXT('l') ? EStage::Depart : EStage::Cancel,Now);
			TestEqual(FString(Order.Steps) + TEXT(" ") + *Step,Problem,FString());
			if (*Step == TEXT('x') || *Step == TEXT('a')) Void += Int(*Home.Result,TEXT("void"));
		}
		auto Has = [&](const TCHAR* Bag)
		{
			FString Out;
			for (const TCHAR* Item : {TEXT("ore"),TEXT("potion"),TEXT("sword")})
			{
				Home.Execute(FString::Printf(TEXT(R"({"do":"item_count","from":"%s","item":"%s"})"),Bag,Item),Now,TEXT("host"));
				Out += FString::Printf(TEXT("%lld "),Int(*Home.Result,TEXT("count")));
			}
			return Out;
		};
		TestEqual(FString(Order.Steps) + TEXT(": Ada has"),Has(TEXT("bag")),FString(Order.bCarlHasThem ? TEXT("6 0 0 ") : TEXT("10 6 1 ")));
		TestEqual(FString(Order.Steps) + TEXT(": Carl has"),Has(TEXT("carls")),FString(Order.bCarlHasThem ? TEXT("4 8 1 ") : TEXT("0 2 0 ")));
		TestEqual(FString(Order.Steps) + TEXT(": What stayed out"),Void,int64(*Order.Steps == TEXT('h') ? 0 : 11));
		Home.Execute(TEXT(R"({"do":"item_migrate","revision":0,"updates":[]})"),Now,TEXT("host"));
	}
	return true;
}

// A full bag travels in one ticket and comes back as it was.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemTravelFullBag, "UnrealExtendedSQLGameplay.Items.TravelFullBag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemTravelFullBag::RunTest(const FString&)
{
	using namespace ESG;
	const int32 Stacks = 450;
	World::FFixture T{*this};
	T.Execute(TEXT(R"({"do":[{"do":"item_define","item":"ore","max_stack":10},{"do":"item_container_add","container":"bag","owner":"ada","slots":500,"travels":true}]})"));
	for (int32 I=0; I<Stacks;)
	{
		FString Gifts;
		for (const int32 End = FMath::Min(I + 90,Stacks); I<End; ++I)
			Gifts += FString::Printf(TEXT(R"(%s{"do":"item_give","item":"ore","to":"bag","count":%d,"cost":%d,"separate":true})"),Gifts.IsEmpty() ? TEXT("") : TEXT(","),1 + I % 10,I);
		T.Execute(TEXT("{\"do\":[") + Gifts + TEXT("]}"));
	}
	const auto Rows = [&]
	{
		TArray<FString> All;
		for (const auto& Pair : Obj(*Obj(*T.State,TEXT("items")),TEXT("stacks"))->Values)
		{
			const auto& Row = *Pair.Value->AsObject();
			All.Add(FString::Printf(TEXT("%s %lld %lld %lld"),*Pair.Key,Int(Row,TEXT("count")),Int(Row,TEXT("slot"),-1),Int(Row,TEXT("cost"),-1)));
		}
		All.Sort();
		return All;
	};
	const auto Before = Rows();
	FESGTransfer Ticket;
	Ticket.Player = TEXT("player_1");
	Ticket.Character = TEXT("ada");
	Ticket.Origin = TEXT("home");
	Ticket.Destination = TEXT("harbor");
	Ticket.Stage = EESGTransferStage::Depart;
	auto Records = MakeShared<FJsonObject>();
	FString Problem;
	double Clock = FPlatformTime::Seconds();
	TestTrue(TEXT("Everything is packed ") + Problem,ESGItems::PackItems(Ticket,TEXT("ada"),*T.State,*Records,Problem));
	const double Packed = FPlatformTime::Seconds() - Clock;
	const FString Text = Json(*Records);
	int32 Quotes = 0;
	for (const TCHAR Letter : Text) Quotes += Letter == TEXT('"') || Letter == TEXT('\\');
	TestTrue(TEXT("One record for each stack and one for the bag"),Records->Values.Num() == Stacks + 1);
	TestTrue(FString::Printf(TEXT("It fits into one ticket: %d characters, %d in a request"),Text.Len(),Text.Len() + Quotes),Text.Len() <= 100000 && Text.Len() + Quotes <= 120000);
	auto Install = [&](EESGTransferStage Stage)
	{
		Ticket.Stage = Stage;
		TArray<TSharedPtr<FJsonValue>> Steps;
		if (!TestTrue(TEXT("Installed ") + Problem,ESGItems::InstallItems(Ticket,TEXT("ada"),*T.State,*Records,Steps,Problem))) return;
		auto Plan = MakeShared<FJsonObject>();
		Plan->SetArrayField(TEXT("do"),Steps);
		T.Execute(Json(*Plan));
	};
	Clock = FPlatformTime::Seconds();
	Install(EESGTransferStage::Depart);
	const double Left = FPlatformTime::Seconds() - Clock;
	TestTrue(TEXT("The bag waits, it is empty"),Rows().IsEmpty() && Obj(*Obj(*T.State,TEXT("items")),TEXT("containers"))->HasField(TEXT("bag")));
	Clock = FPlatformTime::Seconds();
	Install(EESGTransferStage::Cancel);
	const double Back = FPlatformTime::Seconds() - Clock;
	TestTrue(TEXT("Everything lies as before"),Rows() == Before);
	// A hundred purses that were filled coin by coin at different prices. The ticket averages prices, never a total.
	{
		World::FFixture Rich{*this};
		Rich.Execute(TEXT(R"({"do":[{"do":"item_define","item":"coin","max_stack":100},{"do":"item_container_add","container":"bag","owner":"ada","slots":200,"travels":true}]})"));
		auto& Stacks_ = Ensure(Ensure(*Rich.State,TEXT("items")),TEXT("stacks"));
		int64 Total = 0;
		for (int32 I=0; I<100; ++I)
		{
			auto& Row = Ensure(Stacks_,FString::Printf(TEXT("purse_%d"),I));
			TArray<TSharedPtr<FJsonValue>> Lots;
			int64 Cost = 0;
			for (int32 K=0; K<32; ++K)
			{
				auto Lot = MakeShared<FJsonObject>();
				Lot->SetNumberField(TEXT("birth"),1 + I * 32 + K);
				Lot->SetStringField(TEXT("origin"),TEXT("test"));
				for (const auto* F : {TEXT("units"),TEXT("end")}) Lot->SetNumberField(F,1);
				Lot->SetNumberField(TEXT("cost"),100000 + 977 * K);
				Cost += 100000 + 977 * K;
				Lots.Add(MakeShared<FJsonValueObject>(Lot));
			}
			Row.SetStringField(TEXT("item"),TEXT("coin"));
			Row.SetStringField(TEXT("container"),TEXT("bag"));
			for (const auto& Pair : TMap<FString,int64>{{TEXT("count"),32},{TEXT("slot"),I},{TEXT("birth"),1 + I * 32},{TEXT("revision"),1},{TEXT("custody"),1},{TEXT("quality"),0},{TEXT("cost"),Cost}}) Row.SetNumberField(Pair.Key,Pair.Value);
			Row.SetArrayField(TEXT("lots"),Lots);
			Total += Cost;
		}
		Ensure(*Rich.State,TEXT("items")).SetNumberField(TEXT("created"),3300);
		World::FItemJourney Trip(TEXT("ada"));
		TestEqual(TEXT("They fit"),Trip.Go(Rich,EESGTransferStage::Depart,10),FString());
		TestTrue(TEXT("In one ticket"),Json(*Trip.Records).Len() < 100000);
		TestEqual(TEXT("They come back"),Trip.Go(Rich,EESGTransferStage::Cancel,11),FString());
		int64 After = 0;
		for (const auto& Pair : Obj(*Obj(*Rich.State,TEXT("items")),TEXT("stacks"))->Values) After += Int(*Pair.Value->AsObject(),TEXT("cost"));
		TestEqual(TEXT("At the same total"),After,Total);
		Rich.Execute(TEXT(R"({"do":"item_migrate","revision":0,"updates":[]})"),12,TEXT("host"));
	}
	AddInfo(FString::Printf(TEXT("%d stacks: %d characters, %d in a request. Packed in %.1f ms, taken out in %.1f ms, laid back in %.1f ms."),Stacks,Text.Len(),Text.Len() + Quotes,Packed * 1000.,Left * 1000.,Back * 1000.));
	return true;
}
#endif
