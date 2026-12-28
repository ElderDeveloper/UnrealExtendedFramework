// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemReleaseSQL,"UnrealExtendedSQLGameplay.Items.CatalogReleaseSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemReleaseSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Old(*this), T(*this);
	FESQLWorldPlan Plan;
	Plan.ProfileId=Old.Profile.Id;
	Plan.Releases=Releases();
	const int32 Current=Plan.Releases.Last().Version;
	Plan.Releases.SetNum(1);
	FESQLUpgradeReport Report;
	if (!TestTrue(TEXT("Create original world"),FESQLWorld::Prepare(Plan,{},Old.Profile.Path,Report).IsSuccess())) return false;
	for (auto* Profile : {&Old.Profile,&T.Profile})
	{
		Profile->bManagedWorld=true;
		Profile->InitialSchema.Reset();
		Profile->OpenMode=EESQLOpenMode::OpenExisting;
	}
	Old.Profile.RequiredWorldVersion=1;
	T.Profile.RequiredWorldVersion=Current;
	if (!Old.Open()) return false;
	FESGRequest R;
	R.Issuer=TEXT("alice");
	R.Scope=TEXT("test_world");
	R.Request=TEXT("seed");
	auto State=MakeShared<FJsonObject>();
	const auto Seed=Parse(TEXT(R"({"do":[
		{"do":"item_define","item":"ore","max_stack":10,"weight":1},
		{"do":"item_define","item":"fuel"},
		{"do":"item_define","item":"ingot","weight":2},
		{"do":"item_container_add","owner":"alice","container":"bag","slots":6},
		{"do":"item_container_add","owner":"alice","container":"chest","slots":2},
		{"do":"item_give","item":"ore","stack":"lot","count":8,"to":"bag","cost":17,"state":{"mark":"old"}},
		{"do":"item_pin","stack":"lot","pin":"primary"},
		{"do":"item_hold","hold":"watch","stacks":["lot"]},
		{"do":"item_give","item":"fuel","stack":"coal","to":"bag"},
		{"do":"item_job_start","job":"smelt","duration":20,"stacks":["coal"],"output":{"item":"ingot","to":"bag"}}
	]})"));
	if (!TestTrue(TEXT("Seed a pinned reservation and a paid job"),Evaluate(R,*Seed,State).bAccepted)) return false;
	const auto Migrate=TEXT(R"({"do":"item_migrate","revision":0,"updates":[{"item":"ore","max_stack":3},{"item":"ingot","retired":true}]})");
	auto Invalid=[&](const TCHAR* Reason,auto Damage)
	{
		auto Broken=Clone(*State);
		Damage(Ensure(*Broken,TEXT("items")));
		const FString Before=Json(*Broken);
		const auto Refusal=Evaluate(R,*Parse(Migrate),Broken);
		TestTrue(FString(Reason)+TEXT(" ")+Refusal.Reason,!Refusal.bAccepted && Refusal.Reason==Reason && Refusal.Events.IsEmpty() && Before==Json(*Broken));
	};
	Invalid(TEXT("missing_definition"),[](FJsonObject& I){Ensure(I,TEXT("catalog")).RemoveField(TEXT("ore"));});
	Invalid(TEXT("invalid_pin"),[](FJsonObject& I){Ensure(Ensure(I,TEXT("pins")),TEXT("alice/primary")).SetStringField(TEXT("stack"),TEXT("gone"));});
	Invalid(TEXT("wrong_hold"),[](FJsonObject& I){Ensure(I,TEXT("holds")).RemoveField(TEXT("watch"));});
	Invalid(TEXT("invalid_lots"),[](FJsonObject& I)
	{
		auto& Lot=Ensure(Ensure(I,TEXT("stacks")),TEXT("lot"));
		Arr(Lot,TEXT("lots"))[0]->AsObject()->SetNumberField(TEXT("units"),0);
	});
	Invalid(TEXT("missing_attachment"),[](FJsonObject& I)
	{
		Ensure(Ensure(Ensure(I,TEXT("stacks")),TEXT("lot")),TEXT("links")).SetStringField(TEXT("image"),TEXT("gone"));
	});
	FESQLCommand Write;
	auto& Scope=Write.Statements.AddDefaulted_GetRef();
	Scope.Sql=TEXT("INSERT INTO rule_scope VALUES('test_world',1,0)");
	Scope.ExpectedChanges=1;
	auto& Items=Write.Statements.AddDefaulted_GetRef();
	Items.Sql=TEXT("INSERT INTO rule_state VALUES('test_world','items',1,:body)");
	Items.Parameters.Add(TEXT("body"),FESQLValue::Text(Json(Ensure(*State,TEXT("items")))));
	Items.ExpectedChanges=1;
	auto Saved=MakeShared<FESQLResult>();
	Old.Db->Write(MoveTemp(Write),[Saved](FESQLResult Result){ *Saved=MoveTemp(Result); });
	Old.Drain();
	const auto World=Old.Db->GetWorldId();
	Old.Db->Close();
	Old.Db.Reset();
	Plan.Releases=Releases();
	const auto Upgraded=FESQLWorld::Prepare(Plan,Old.Profile.Path,T.Profile.Path,Report);
	if (!TestTrue(TEXT("Storage migration ")+Upgraded.Message,Saved->IsSuccess() && Upgraded.IsSuccess() && Report.SourceVersion==1 &&
		Report.Version==Current) || !T.Open()) return false;
	TestTrue(TEXT("Original world identity"),T.Db->GetWorldId()==World);
	R.Request=TEXT("guest");
	R.Input=Migrate;
	R.Resolve=[](const FJsonObject& Input,const FJsonObject&){return Clone(Input);};
	TestEqual(TEXT("No guest changes"),T.Run(R).Reason,FString(TEXT("host_only")));
	T.Send(TEXT("missing"),TEXT(R"({"do":"item_migrate","revision":0,"updates":[{"item":"ore","max_stack":1},{"item":"bad","retired":true}]})"),0,TEXT("missing_definition"));
	T.Send(TEXT("duplicate"),TEXT(R"({"do":"item_migrate","revision":0,"updates":[{"item":"ore","max_stack":1},{"item":"ore","retired":true}]})"),0,TEXT("invalid_migration"));
	T.Send(TEXT("untyped"),TEXT(R"({"do":"item_migrate","revision":0,"updates":[{"item":"ore","max_stack":true}]})"),0,TEXT("invalid_migration"));
	auto Done=T.Send(TEXT("release"),Migrate);
	if (!TestTrue(TEXT("One oversized stack"),Int(*Parse(Done.Output),TEXT("oversized"))==1) || !T.Reopen()) return false;
	TestTrue(TEXT("Migration retry"),T.Send(TEXT("release"),Migrate).bReplay);
	T.Send(TEXT("new_release"),Migrate,0,TEXT("stale_catalog"));
	auto Pin=T.Send(TEXT("pin"),TEXT(R"({"do":"item_pin_read","pin":"primary"})"));
	TestTrue(TEXT("Pin still live"),Bool(*Parse(Pin.Output),TEXT("value")));
	const auto Move=TEXT(R"({"do":"item_move","stack":"lot","from":"bag","to":"chest"})");
	T.Send(TEXT("reserved"),Move,0,TEXT("not_free"));
	T.Send(TEXT("free"),TEXT(R"({"do":"item_release","hold":"watch","generation":1})"));
	T.Send(TEXT("intact"),Move);
	const auto Check=TEXT(R"({"do":"item_inspect","stack":"lot"})");
	auto Lot=Parse(T.Send(TEXT("moved"),Check).Output);
	TestTrue(TEXT("Identity, cost and traits"),Bool(*Lot,TEXT("oversized")) && Int(*Lot,TEXT("count"))==8 &&
		Int(*Lot,TEXT("cost"))==17 && Str(Ensure(*Lot,TEXT("state")),TEXT("mark"))==TEXT("old"));
	TestEqual(TEXT("One remaining place"),Int(*Parse(T.Send(TEXT("room"),TEXT(R"({"do":"item_room","item":"ore","to":"chest"})")).Output),TEXT("count")),int64(3));
	T.Send(TEXT("fresh"),TEXT(R"({"do":"item_give","item":"ore","to":"chest","stack":"new_ore","count":3})"));
	T.Send(TEXT("growth"),TEXT(R"({"do":"item_give","item":"ore","to":"chest"})"),0,TEXT("no_room"));
	T.Send(TEXT("split"),TEXT(R"({"do":"item_hold","hold":"bundle","stacks":[{"stack":"lot","count":4}]})"),0,TEXT("no_room"));
	T.Send(TEXT("shrink"),TEXT(R"({"do":"item_take","stack":"lot","from":"chest","count":5})"));
	Lot=Parse(T.Send(TEXT("shrunk"),Check).Output);
	TestTrue(TEXT("No further exception"),!Lot->HasField(TEXT("oversized")) && Int(*Lot,TEXT("count"))==3 && Int(*Lot,TEXT("cost"))==7);
	T.Send(TEXT("retired"),TEXT(R"({"do":"item_give","item":"ingot","to":"bag"})"),0,TEXT("retired_item"));
	T.Send(TEXT("early"),TEXT(R"({"do":"item_job_complete","job":"smelt"})"),19,TEXT("not_ready"));
	T.Send(TEXT("complete"),TEXT(R"({"do":"item_job_complete","job":"smelt"})"),20);
	T.Send(TEXT("claim"),TEXT(R"({"do":"item_job_collect","job":"smelt"})"),20);
	if (!T.Reopen()) return false;
	TestTrue(TEXT("Grant already earned"),T.Send(TEXT("claim"),TEXT(R"({"do":"item_job_collect","job":"smelt"})"),20).bReplay);
	auto Cargo=Parse(T.Send(TEXT("delivered"),TEXT(R"({"do":"item_count","from":"bag","item":"ingot"})"),20).Output);
	TestTrue(TEXT("One physical ingot"),Int(*Cargo,TEXT("count"))==1 && Num(*Cargo,TEXT("weight"))==2.);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemReleaseBudget,"UnrealExtendedSQLGameplay.Items.CommandBudgetSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemReleaseBudget::RunTest(const FString&)
{
	// One statement short is refused on purpose, and the core tells the host about it.
	AddExpectedMessagePlain(TEXT("does not fit into one commit"),ELogVerbosity::Warning,EAutomationExpectedMessageFlags::Contains,1);
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	// The limits of a profile that sets none.
	T.Profile.Limits.MaxStatements=32;
	T.Profile.Limits.MaxCommandSteps=30000;
	if (!T.Open()) return false;
	const auto Setup=T.Send(TEXT("seed"),TEXT(R"({"do":[
		{"do":"item_define","item":"ore","max_stack":10},
		{"do":"item_container_add","owner":"alice","container":"bag","slots":1},
		{"do":"item_container_add","owner":"alice","container":"chest","slots":1},
		{"do":"item_give","item":"ore","stack":"lot","to":"bag","count":5},
		{"do":"rule_fact","key":"cash","value":5}
	]})"),50);
	FESGRequest R;
	R.Scope=TEXT("test_world");
	R.Issuer=TEXT("alice");
	R.ExpectedRevision=Setup.Revision;
	R.Input=TEXT(R"({"do":[
		{"do":"rule_change","key":"cash","amount":-5},
		{"do":"item_move","stack":"lot","from":"bag","to":"chest","revision":1,"count":2}
	]})");
	R.Request=TEXT("past");
	R.Now=49;
	if (!TestEqual(TEXT("No clock rollback"),T.Run(R).Reason,FString(TEXT("stale_clock")))) return false;
	R.Now=75;
	R.Request=TEXT("stale");
	++R.ExpectedRevision;
	TestEqual(TEXT("Guarded scope"),T.Run(R).Reason,FString(TEXT("stale_revision")));
	--R.ExpectedRevision;
	R.Request=TEXT("purchase");
	R.bPreview=R.bTrace=true;
	const auto Dry=T.Run(R);
	const int32 Needed=Dry.Cost.Statements;
	if (!TestTrue(TEXT("Default profile accepts preview ")+Dry.Reason,Dry.bAccepted && Needed>2 && Needed<=32)) return false;
	R.bPreview=false;
	T.Profile.Limits.MaxStatements=Needed-1;
	if (!T.Reopen()) return false;
	const auto Blocked=T.Run(R);
	TestTrue(TEXT("One statement short leaves no receipt"),Blocked.Reason==TEXT("plan_too_large") && !Blocked.bTerminal && Blocked.Events.IsEmpty());
	T.Profile.Limits.MaxStatements=Needed;
	if (!T.Reopen()) return false;
	const auto Paid=T.Run(R);
	TestTrue(TEXT("Exact statement count after retry ")+Paid.Reason,Paid.bAccepted && Paid.Cost.Statements==Needed &&
		Paid.Revision==Setup.Revision+1 && Paid.Events.Num()==2 && Paid.Output==Dry.Output);
	AddInfo(FString::Printf(TEXT("Item transfer with debit and receipt: %d statements, %lld read steps, %lld write steps, %lld bound bytes"),
		Needed,Paid.Cost.ReadSteps,Paid.Cost.WriteSteps,Paid.Cost.BoundBytes));
	T.Profile.Limits.MaxStatements=32;
	if (!T.Reopen()) return false;
	const auto Again=T.Run(R);
	TestTrue(TEXT("Replayed writer"),Again.bReplay && Again.Events.IsEmpty() && Again.Output==Paid.Output);
	TestEqual(TEXT("One debit"),Int(*Parse(T.Send(TEXT("balance"),TEXT(R"({"do":"rule_read","key":"cash"})"),75).Output),TEXT("value")),int64(0));
	TestEqual(TEXT("Two units moved"),Int(*Parse(T.Send(TEXT("cargo"),TEXT(R"({"do":"item_count","from":"chest"})"),75).Output),TEXT("count")),int64(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsArchiveCases,"UnrealExtendedSQLGameplay.Items.ArchiveCasesSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemsArchiveCases::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	T.Send(TEXT("seed"),TEXT(R"({"do":[
		{"do":"item_define","item":"ore","max_stack":10,"weight":1},
		{"do":"item_container_add","owner":"alice","container":"p","slots":5},
		{"do":"item_container_add","owner":"alice","container":"p2","slots":2},
		{"do":"item_container_add","owner":"alice","container":"single","slots":1},
		{"do":"item_give","item":"ore","stack":"a_1","to":"p","count":5,"slot":1,"cost":5},
		{"do":"item_give","item":"ore","stack":"b_1","to":"p","count":5,"slot":2,"cost":45},
		{"do":"item_give","item":"ore","stack":"c_1","to":"p2","count":5,"cost":0}
	]})"));
	auto Transfer=Parse(TEXT(R"({"do":"item_move","moves":[
		{"stack":"a_1","from":"p","to":"p2"},{"stack":"b_1","from":"p","to":"p2"}
	]})"));
	T.Send(TEXT("merge"),*Json(*Transfer));
	auto Inspect=[&](const TCHAR* Key,const TCHAR* ID)
	{
		const auto Call=FString::Printf(TEXT(R"({"do":"item_inspect","stack":"%s"})"),ID);
		return Parse(T.Send(Key,*Call).Output);
	};
	// The last line fills what lies there. The first one keeps its stack and takes the free place.
	auto C=Inspect(TEXT("c"),TEXT("c_1")), A=Inspect(TEXT("a"),TEXT("a_1"));
	TestTrue(TEXT("All lots across the last five spaces"),Int(*C,TEXT("count"))==10 && Int(*C,TEXT("cost"))==45 && Arr(*C,TEXT("lots")).Num()==2 &&
		Int(*A,TEXT("count"))==5 && Int(*A,TEXT("cost"))==5);
	for (const auto& Line : Arr(*Transfer,TEXT("moves"))) Line->AsObject()->SetStringField(TEXT("to"),TEXT("single"));
	T.Send(TEXT("again"),TEXT(R"({"do":[
		{"do":"item_take","from":"p2","stack":"a_1","count":5},
		{"do":"item_give","item":"ore","stack":"a_1","to":"p","count":5,"slot":1,"cost":5},
		{"do":"item_give","item":"ore","stack":"b_2","to":"p","count":5,"slot":2,"cost":45}
	]})"));
	Arr(*Transfer,TEXT("moves"))[1]->AsObject()->SetStringField(TEXT("stack"),TEXT("b_2"));
	T.Send(TEXT("one_place"),*Json(*Transfer));
	C=Inspect(TEXT("one"),TEXT("a_1"));
	TestTrue(TEXT("Two inputs, one place"),Int(*C,TEXT("count"))==10 && Int(*C,TEXT("cost"))==50 && Arr(*C,TEXT("lots")).Num()==2);
	T.Send(TEXT("first"),TEXT(R"({"do":"item_give","item":"ore","stack":"start","to":"p"})"));
	const auto Retry=TEXT(R"({"do":"item_give","item":"ore","to":"p","count":2})");
	T.Send(TEXT("add"),Retry);
	if (!T.Reopen()) return false;
	TestTrue(TEXT("Absorbed grant replays"),T.Send(TEXT("add"),Retry).bReplay);
	FESGRequest Clash;
	Clash.Scope=TEXT("test_world");
	Clash.Issuer=TEXT("alice");
	Clash.Request=TEXT("add");
	Clash.Input=TEXT(R"({"do":"item_give","item":"ore","to":"p","count":3})");
	TestEqual(TEXT("Changed retry"),T.Run(Clash).Reason,FString(TEXT("request_conflict")));
	TestEqual(TEXT("Three, never five"),Int(*Inspect(TEXT("three"),TEXT("start")),TEXT("count")),int64(3));
	T.Send(TEXT("bool"),TEXT(R"({"do":"item_move","stack":"start","from":"p","to":"p2","count":true})"),0,TEXT("not_free"));
	T.Send(TEXT("take"),TEXT(R"({"do":"item_take","stack":"start","from":"p","count":1})"));
	T.Send(TEXT("hold"),TEXT(R"({"do":"item_hold","hold":"job","stacks":["start"]})"));
	T.Send(TEXT("split"),TEXT(R"({"do":"item_move","stack":"start","from":"p","to":"p2","count":1})"),0,TEXT("not_free"));
	T.Send(TEXT("free"),TEXT(R"({"do":"item_release","hold":"job","generation":1})"));
	T.Send(TEXT("top_up"),TEXT(R"({"do":"item_give","item":"ore","to":"p","count":6})"));
	T.Send(TEXT("pin"),TEXT(R"({"do":"item_pin","stack":"start","pin":"quick"})"));
	T.Send(TEXT("again_hold"),TEXT(R"({"do":"item_hold","hold":"job","stacks":["start"]})"));
	T.Send(TEXT("resize"),TEXT(R"({"do":"item_container_set","container":"p","max_weight":1})"),0,TEXT("too_heavy"));
	T.Send(TEXT("force"),TEXT(R"({"do":"item_container_remove","container":"p","contents":"destroy"})"),0,TEXT("not_empty"));
	C=Inspect(TEXT("eight"),TEXT("start"));
	TestTrue(TEXT("Hold, quantity and pin still intact"),Int(*C,TEXT("count"))==8 && Str(*C,TEXT("hold"))==TEXT("job") &&
		Bool(*Parse(T.Send(TEXT("pinned"),TEXT(R"({"do":"item_pin_read","pin":"quick"})")).Output),TEXT("value")));
	T.Send(TEXT("eggs"),TEXT(R"({"do":[
		{"do":"item_define","item":"gem"},{"do":"item_define","item":"egg","max_stack":2,"lasts":1,"turns_into":"gem"},
		{"do":"item_container_add","owner":"alice","container":"tray","slots":1},
		{"do":"item_give","item":"egg","stack":"pair","to":"tray","count":2}
	]})"));
	const auto Expire=TEXT(R"({"do":"item_expire","stack":"pair"})");
	T.Send(TEXT("early"),Expire,0,TEXT("blocked"));
	T.Send(TEXT("tight"),Expire,1,TEXT("no_room"));
	T.Send(TEXT("overdue"),TEXT(R"({"do":"item_take","from":"tray","item":"egg"})"),1,TEXT("missing"));
	T.Send(TEXT("expand"),TEXT(R"({"do":"item_container_set","container":"tray","slots":2})"),1);
	T.Send(TEXT("spoil"),Expire,1);
	if (!T.Reopen()) return false;
	TestEqual(TEXT("Two single gems"),Int(*Parse(T.Send(TEXT("converted"),TEXT(R"({"do":"item_count","from":"tray","item":"gem"})"),1).Output),TEXT("count")),int64(2));
	TestEqual(TEXT("No room left"),Int(*Parse(T.Send(TEXT("full"),TEXT(R"({"do":"item_room","to":"tray","item":"gem"})"),1).Output),TEXT("count")),int64(0));
	return true;
}
#endif
