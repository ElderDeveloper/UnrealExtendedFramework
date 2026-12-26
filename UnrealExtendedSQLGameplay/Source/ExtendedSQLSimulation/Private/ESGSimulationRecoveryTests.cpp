// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationEpoch,TEXT("UnrealExtendedSQLGameplay.Simulation.RestoredDepotSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationEpoch::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Current(*this), Checkpoint(*this), Recovered(*this);
	FESQLWorldPlan Plan;
	Plan.ProfileId=Current.Profile.Id;
	Plan.Releases=Releases();
	FESQLUpgradeReport Report;
	for (auto* Profile : {&Current.Profile,&Recovered.Profile})
	{
		Profile->InitialSchema.Reset();
		Profile->bManagedWorld=true;
		Profile->OpenMode=EESQLOpenMode::OpenExisting;
		Profile->RequiredWorldVersion=Plan.Releases.Last().Version;
	}
	const auto Created=FESQLWorld::Prepare(Plan,{},Current.Profile.Path,Report);
	if (!TestTrue(TEXT("Create depot ")+Created.Message,Created.IsSuccess()) || !Current.Open()) return false;
	const auto Id=Current.Db->GetWorldId();
	const int64 Epoch=Current.Db->GetWorldEpoch();
	const auto Withdraw=TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"withdraw",
		"operation":"take","applied":0,"through":1,"recipient":"alice","amount":4,"space":true})");
	const FString Order=FString::Printf(TEXT(R"({"do":[
		{"do":"simulation_production","resource":"tray","generation":1,"action":"open","unit":"parts","balance":10,"owner":"alice"},
		{"do":"simulation_production","resource":"tray","generation":1,"action":"append","operation":"first","amount":3},
		%s,
		{"do":"rule_enqueue","delivery":"parcel","provider":"courier","version":3,"idempotent":false,"payload":{"operation":"take","count":4}},
		{"do":"rule_dispatch","delivery":"parcel","provider":"courier","version":3}
	]})"),Withdraw);
	if (!Current.Send(TEXT("order"),*Order,10).bAccepted) return false;
	// Preserve a real managed checkpoint after dispatch, before the provider
	// acknowledgement. Advance the original independently of the restore.
	Current.Db->Close();
	Current.Db.Reset();
	const auto Saved=FESQLWorld::Prepare(Plan,Current.Profile.Path,Checkpoint.Profile.Path,Report);
	if (!TestTrue(TEXT("Checkpoint depot ")+Saved.Message,Saved.IsSuccess()) || !Current.Open()) return false;
	const auto Confirm=TEXT(R"({"do":[
		{"do":"rule_reconcile","delivery":"parcel","attempt":1,"provider":"courier","version":3,"delivered":true,"evidence":"courier_log"},
		{"do":"rule_fact","key":"confirmed","value":1}
	]})");
	const auto Tail=TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"append","operation":"more","amount":2})");
	const auto Close=TEXT(R"({"when":{"ask":"rule_read","key":"confirmed","is":1},"do":"simulation_production",
		"resource":"tray","generation":1,"action":"close","operation":"done","applied":1})");
	const auto Pickup=TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"pickup",
		"operation":"return","applied":2,"recipient":"alice","space":true})");
	const auto Inspect=TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"inspect"})");
	Current.Send(TEXT("confirmed"),Confirm,20);
	Current.Send(TEXT("tail"),Tail,20);
	Current.Send(TEXT("close"),Close,20);
	Current.Send(TEXT("pickup"),Pickup,20);
	const auto Reference=Current.Send(TEXT("result"),Inspect,20);
	const auto Restore=FESQLWorld::Prepare(Plan,Checkpoint.Profile.Path,Recovered.Profile.Path,Report,true);
	if (!TestTrue(TEXT("Restore older depot ")+Restore.Message,Restore.IsSuccess()) || !Recovered.Open()) return false;
	if (!TestTrue(TEXT("Fresh writer epoch, same world"),Recovered.Db->GetWorldId()==Id &&
		Recovered.Db->GetWorldEpoch()==Epoch+1)) return false;
	const auto Before=Parse(Recovered.Send(TEXT("old"),Inspect,10).Output);
	TestTrue(TEXT("Earlier cutoff retained 9 and credited 4"),Int(*Before,TEXT("applied"))==1 &&
		Int(*Before,TEXT("balance"))==9 && Int(*Before,TEXT("credited"))==4 && !Bool(*Before,TEXT("retired")));
	const auto Replay=Recovered.Send(TEXT("new_request"),Withdraw,10);
	TestTrue(TEXT("New request matches the original business key"),!Replay.bReplay && Replay.Events.IsEmpty() &&
		Int(*Parse(Replay.Output),TEXT("delivered"))==4);
	Recovered.Send(TEXT("duplicate"),TEXT(R"({"do":"rule_dispatch","delivery":"parcel","provider":"courier","version":3})"),10,TEXT("reconcile_first"));
	Recovered.Send(TEXT("uncertain"),TEXT(R"({"do":"rule_ambiguous","delivery":"parcel","attempt":1,"provider":"courier","version":3})"),10);
	Recovered.Send(TEXT("tail"),Tail,20);
	Recovered.Send(TEXT("blocked"),Close,20,TEXT("condition"));
	Recovered.Send(TEXT("no_proof"),TEXT(R"({"do":"rule_reconcile","delivery":"parcel","attempt":1,"provider":"courier","version":3,"delivered":true})"),20,TEXT("missing_evidence"));
	if (!Recovered.Reopen()) return false;
	Recovered.Send(TEXT("confirmed"),Confirm,20);
	const auto Closed=Parse(Recovered.Send(TEXT("close"),Close,20).Output);
	TestTrue(TEXT("Ready for pickup"),Int(*Closed,TEXT("balance"))==11 && Int(*Closed,TEXT("applied"))==2);
	Recovered.Send(TEXT("full"),*FString(Pickup).Replace(TEXT("true"),TEXT("false")),20,TEXT("transfer_blocked"));
	Recovered.Send(TEXT("pickup"),Pickup,20);
	if (!Recovered.Reopen()) return false;
	const auto Final=Recovered.Send(TEXT("result"),Inspect,20);
	TestTrue(TEXT("No second pickup, same 15-unit result"),Recovered.Send(TEXT("pickup"),Pickup,20).bReplay &&
		Final.Output==Reference.Output && Int(*Parse(Final.Output),TEXT("credited"))==15 &&
		Bool(*Parse(Final.Output),TEXT("retired")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationCastLimit,TEXT("UnrealExtendedSQLGameplay.Simulation.CastBudgetSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationCastLimit::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	T.Profile.Limits=FESQLLimits();
	if (!T.Open()) return false;
	T.Send(TEXT("platform"),TEXT(R"({"do":[
		{"do":"simulation_resource","resource":"seat","generation":1,"capacity":1},
		{"do":"simulation_resource","resource":"aisle","generation":1,"capacity":1}]})"));
	auto Cast=[&](int32 Count,bool Missing)
	{
		FJsonObject Roles;
		for (int32 I=0; I<Count; ++I)
			Ensure(Roles,TEXT("role_")+LexToString(I)).SetBoolField(TEXT("person_")+LexToString(I),!Missing || I!=0);
		FESGRequest R;
		R.Scope=TEXT("test_world"); R.Issuer=TEXT("alice"); R.bTrace=true;
		R.Request=Missing ? TEXT("missing") : TEXT("cast_")+LexToString(Count);
		R.Input=FString::Printf(TEXT(R"({"do":"simulation_scene","scene":"depart","deadline":50,"roles":%s,
			"reserve":[{"do":"simulation_ticket","ticket":"crew","holder":"worker","wait":20,"ttl":100,
			 "costs":{"seat":1,"aisle":1},"generations":{"seat":1,"aisle":1}},{"do":"simulation_advance"}]})"),*Json(Roles));
		return T.Run(R);
	};
	TestEqual(TEXT("Seventeenth role refused"),Cast(17,false).Reason,FString(TEXT("invalid_scene")));
	TestEqual(TEXT("No eligible first role"),Cast(16,true).Reason,FString(TEXT("no_cast")));
	T.Send(TEXT("free"),TEXT(R"({"when":[{"ask":"simulation_capacity","resource":"seat","is":1},
		{"ask":"simulation_capacity","resource":"aisle","is":1}],"do":"rule_count","event":"scene_resolved"})"));
	const auto Full=Cast(16,false);
	if (!TestTrue(TEXT("Largest declared cast ")+Full.Reason,Full.bAccepted && Full.Cost.Statements>0 &&
		Full.Cost.Statements<=T.Profile.Limits.MaxStatements && Full.Cost.WriteSteps>0 &&
		Full.Cost.WriteSteps<=T.Profile.Limits.MaxCommandSteps)) return false;
	const auto Scene=Parse(Full.Output);
	TestTrue(TEXT("All sixteen roles bound"),Obj(*Scene,TEXT("cast")) && Obj(*Scene,TEXT("cast"))->Values.Num()==16);
	if (!T.Reopen()) return false;
	T.Send(TEXT("timeout"),TEXT(R"({"when":[{"ask":"simulation_capacity","resource":"seat","field":"reserved","is":1},
		{"ask":"simulation_capacity","resource":"aisle","field":"reserved","is":1}],
		"do":"simulation_signal","scene":"depart","generation":1,"timeout":true,
		"actions":[{"do":"simulation_lease","action":"release","holder":"worker","ticket":"crew","fence":1}]})"),50);
	T.Send(TEXT("late"),TEXT(R"({"do":"simulation_signal","scene":"depart","generation":1,"role":"role_1","member":"person_1"})"),50,TEXT("stale_wait"));
	const auto End=T.Send(TEXT("final"),TEXT(R"({"when":[{"ask":"simulation_capacity","resource":"seat","is":1},
		{"ask":"simulation_capacity","resource":"aisle","is":1}],"do":"rule_count","event":"scene_resolved"})"),50);
	TestEqual(TEXT("Exactly one outcome"),Int(*Parse(End.Output),TEXT("count")),int64(1));
	AddInfo(FString::Printf(TEXT("CastBudgetSQL roles=16 sql_steps=%lld statements=%d bound_bytes=%lld"),
		Full.Cost.WriteSteps,Full.Cost.Statements,Full.Cost.BoundBytes));
	return true;
}
#endif
