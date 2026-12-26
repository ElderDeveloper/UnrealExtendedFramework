// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorHabitat,TEXT("UnrealExtendedSQLGameplay.Director.HabitatMigration"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGDirectorHabitat::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("habitat"),TEXT(R"({"do":[
		{"do":"director_set_capacity","bucket":"region","capacity":4},
		{"do":"director_start","source":"grove","session":"winter","lifetime":"rebuildable","catalog":1,"provider":"trees","version":3,
		 "rewards":{"harvested":[{"do":"rule_change","key":"timber","amount":2}]}},
		{"do":"director_reserve","source":"grove","revision":1,"session":"winter","entry":"spent","subject":"sapling",
		 "sites":{"hill":{"safe":true}},"costs":{"region":1}},
		{"do":"director_confirm","source":"grove","session":"winter","entry":"spent","generation":1,"delivery":1,
		 "binding":"pooled","binding_generation":1,"destination":"hill","safe":true},
		{"do":"director_retire","source":"grove","session":"winter","entry":"spent","generation":1,"delivery":1,
		 "outcome":"harvested","outcome_id":"first_harvest"},
		{"do":"director_reserve","source":"grove","revision":1,"session":"winter","entry":"tree","subject":"sapling",
		 "sites":{"pond":{"safe":true,"cells":["border"]}},"costs":{"region":1}},
		{"do":"director_confirm","source":"grove","session":"winter","entry":"tree","generation":1,"delivery":1,
		 "binding":"pooled","binding_generation":2,"destination":"pond","safe":true},
		{"do":"director_reserve","source":"grove","revision":1,"session":"winter","entry":"later","subject":"sapling",
		 "sites":{"north":{"safe":true}},"costs":{"region":1}},
		{"do":"director_reserve","source":"grove","revision":1,"session":"winter","entry":"lost","subject":"shrub",
		 "sites":{"east":{"safe":true}},"costs":{"region":1}},
		{"do":"director_dispatch","source":"grove","session":"winter","entry":"lost","generation":1,"delivery":1,
		 "destination":"east","safe":true},
		{"do":"director_reserve","source":"grove","revision":1,"session":"winter","entry":"temporary","subject":"shrub",
		 "kind":"ground","hold_ms":5,"sites":{"west":{"safe":true,"loaded":false}},"costs":{"region":1}}
	]})"));
	if (!SQL.Reopen()) return false;
	const auto Suspended=Parse(SQL.Send(TEXT("resume"),TEXT(R"({"do":"director_restore","source":"grove","previous":"winter",
		"session":"spring","revision":1,"catalog":2,"provider":"trees","version":4})"),10).Output);
	TestTrue(TEXT("No silent provider substitution"),Bool(*Suspended,TEXT("suspended")));
	const FString Migrate=TEXT(R"({"do":"director_migrate","source":"grove","session":"spring","revision":2,
		"catalog":1,"to_catalog":2,"provider":"trees","version":3,"to_version":4,
		"available":["oak","shrub"],"rename":{"sapling":"oak"}})");
	SQL.Send(TEXT("missing"),*Migrate.Replace(TEXT("\"shrub\""),TEXT("\"other\"")),10,TEXT("missing_subject"));
	if (!SQL.Reopen()) return false;
	const auto Old=Parse(SQL.Send(TEXT("old"),TEXT(R"({"do":"director_read","entry":"tree"})"),10).Output);
	TestEqual(TEXT("Rollback preserves previous subject"),Str(*Old,TEXT("subject")),FString(TEXT("sapling")));
	SQL.Send(TEXT("upgrade"),*Migrate,10);
	const TCHAR* Inspect=TEXT(R"({"do":"director_load","bucket":"region"})");
	TestEqual(TEXT("Expired pending hold recovered before refill"),Int(*Parse(SQL.Send(TEXT("used"),Inspect,10).Output),TEXT("used")),int64(3));
	const TCHAR* Refill=TEXT(R"({"do":"director_reserve","source":"grove","revision":3,"session":"spring","entry":"again","subject":"oak",
		"sites":{"hill":{"safe":true}},"costs":{"region":1}})");
	SQL.Send(TEXT("unsettled"),Refill,10,TEXT("unresolved"));
	SQL.Send(TEXT("lookup"),TEXT(R"({"do":"director_reconcile","source":"grove","session":"spring","entry":"lost",
		"generation":1,"delivery":1,"result":"missing","evidence":"lookup_1"})"),10);
	SQL.Send(TEXT("depleted"),Refill,10,TEXT("no_safe_destination"));
	SQL.Send(TEXT("old_plan"),TEXT(R"({"do":"director_confirm","source":"grove","session":"spring","entry":"later","generation":1,
		"delivery":1,"binding":"new_body","destination":"north","safe":true})"),10,TEXT("stale_entry"));
	SQL.Send(TEXT("new_plan"),TEXT(R"({"do":"director_confirm","source":"grove","session":"spring","entry":"later","generation":1,
		"delivery":2,"binding":"new_body","destination":"north","safe":true})"),10);
	const auto Rebound=SQL.Send(TEXT("rebind"),TEXT(R"({"do":"director_rebind","source":"grove","session":"spring","entry":"tree",
		"generation":1,"delivery":1,"previous":"pooled","previous_generation":2,"evidence":"staged","binding":"pooled",
		"binding_generation":3,"destination":"pond","safe":true})"),11);
	TestTrue(TEXT("Rebind existing subject once"),Rebound.Events.Num()==1 &&
		Str(*Rebound.Events[0]->AsObject(),TEXT("event"))==TEXT("entry_rebound") && Str(*Parse(Rebound.Output),TEXT("subject"))==TEXT("oak"));
	const FString Harvest=TEXT(R"({"do":"director_retire","source":"grove","session":"spring","entry":"tree","generation":1,"delivery":1,
		"binding":"pooled","binding_generation":3,"outcome":"harvested","outcome_id":"second_harvest"})");
	SQL.Send(TEXT("wrong_life"),*Harvest.Replace(TEXT("\"binding_generation\":3"),TEXT("\"binding_generation\":2")),11,TEXT("stale_binding"));
	const auto First=SQL.Send(TEXT("first"),*Harvest,11);
	FESQLCommand Clear;
	auto& Remove=Clear.Statements.AddDefaulted_GetRef();
	Remove.Sql=TEXT("DELETE FROM rule_receipt WHERE scope='test_world' AND issuer='alice' AND request='first'");
	Remove.ExpectedChanges=1;
	auto Removed=MakeShared<bool>(false);
	SQL.Db->Write(MoveTemp(Clear),[Removed](FESQLResult Response){ *Removed=Response.IsSuccess(); });
	SQL.Drain();
	if (!TestTrue(TEXT("Drop outer receipt"),*Removed) || !SQL.Reopen()) return false;
	const auto Repeat=SQL.Send(TEXT("first"),*Harvest,12);
	TestTrue(TEXT("Outcome survives transport pruning"),!Repeat.bReplay && Repeat.Output==First.Output && Repeat.Events.IsEmpty());
	SQL.Send(TEXT("conflict"),*Harvest.Replace(TEXT("\"harvested\""),TEXT("\"expired\"")),12,TEXT("outcome_conflict"));
	SQL.Send(TEXT("latest"),TEXT(R"({"do":"director_restore","source":"grove","previous":"spring","session":"summer","revision":3,
		"catalog":2,"provider":"trees","version":4})"),12);
	SQL.Send(TEXT("verify"),TEXT(R"({"when":[{"ask":"rule_fact","key":"timber","is":4},{"ask":"director_load","bucket":"region","is":2},
		{"ask":"director_read","entry":"spent","field":"subject","is":"sapling"}],"do":"director_read","entry":"tree"})"),12);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorTiming,TEXT("UnrealExtendedSQLGameplay.Director.TimedViews"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGDirectorTiming::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("start"),TEXT(R"({"do":[
		{"do":"director_start","source":"festival","session":"spring","catalog":1,"provider":"market","version":1,
		 "seed":100,"intensity":0,"first":10,"interval":30,"warning":5,"marker":"bell","duration":100},
		{"do":"director_publish","source":"festival","session":"spring","visibility":0,
		 "viewers":{"alice":"participant","bob":"spectator"}}
	]})"));
	const TCHAR* Page=TEXT(R"({"do":"director_advance","source":"festival","session":"spring","revision":1,"limit":2})");
	const auto Batch=SQL.Send(TEXT("catchup"),Page,70);
	const auto First=Parse(Batch.Output);
	TestTrue(TEXT("Two boundaries at zero pressure"),Int(*First,TEXT("fires"))==2 && Int(*First,TEXT("overdue"))==60 &&
		Bool(*First,TEXT("more")) && Int(*First,TEXT("next"))==70 && Batch.Events.Num()==2);
	if (!SQL.Reopen()) return false;
	TestTrue(TEXT("No second clock pass on lost answer"),SQL.Send(TEXT("catchup"),Page,70).bReplay);
	const auto Last=Parse(SQL.Send(TEXT("tail"),Page,70).Output);
	TestTrue(TEXT("Catch up remaining timer"),Int(*Last,TEXT("fires"))==3 && Int(*Last,TEXT("next"))==100 && !Bool(*Last,TEXT("more")));
	TestEqual(TEXT("Repeated boundary contributes nothing"),Int(*Parse(SQL.Send(TEXT("again"),Page,70).Output),TEXT("count")),int64(0));
	const TCHAR* View=TEXT(R"({"do":"director_view","source":"festival","visibility":1})");
	const auto Pilot=Parse(SQL.Send(TEXT("pilot"),View,70).Output);
	TestTrue(TEXT("Late participant gets only public marker and original time"),Str(*Pilot,TEXT("marker"))==TEXT("bell") &&
		Int(*Pilot,TEXT("due"))==15 && !Pilot->HasField(TEXT("warnings")) && !Pilot->HasField(TEXT("session")));
	const auto Spectator=Parse(SQL.Send(TEXT("spectator"),View,70,TEXT(""),TEXT("bob")).Output);
	TestTrue(TEXT("Spectator omits marker, draws and schedule"),!Spectator->HasField(TEXT("marker")) && !Spectator->HasField(TEXT("due")) &&
		!Spectator->HasField(TEXT("seed")) && !Spectator->HasField(TEXT("armed")));
	SQL.Send(TEXT("change"),TEXT(R"({"do":"director_publish","source":"festival","session":"spring","visibility":1,
		"viewers":{"bob":"participant"}})"),70);
	SQL.Send(TEXT("revoke"),View,70,TEXT("not_visible"));
	SQL.Send(TEXT("old"),View,70,TEXT("stale_view"),TEXT("bob"));
	SQL.Send(TEXT("missing"),TEXT(R"({"do":"director_restore","source":"festival","previous":"spring","session":"fall",
		"revision":1,"catalog":1})"),71);
	SQL.Send(TEXT("blocked"),TEXT(R"({"do":"director_advance","source":"festival","session":"fall","revision":2})"),71,TEXT("provider_missing"));
	SQL.Send(TEXT("recover"),TEXT(R"({"do":"director_restore","source":"festival","previous":"fall","session":"winter",
		"revision":2,"provider":"market","version":1,"catalog":1})"),72);
	SQL.Send(TEXT("no_old_grant"),View,72,TEXT("not_visible"),TEXT("bob"));
	const auto End=Parse(SQL.Send(TEXT("stop"),TEXT(R"({"do":"director_advance","source":"festival","session":"winter","revision":3})"),100).Output);
	TestTrue(TEXT("Stop precedes coincident timer"),Str(*End,TEXT("state"))==TEXT("closed") && Int(*End,TEXT("fires"))==3);
	return true;
}
#endif
