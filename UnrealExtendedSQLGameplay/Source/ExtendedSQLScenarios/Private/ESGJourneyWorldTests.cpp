// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioAuthority.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGJourneyTrace.h"
#include "ESGSQLFixture.h"
#include "ESGWorld.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"

namespace ESG::Tests::Journeys
{
using namespace ESG::World;

struct FProof
{
	FAutomationTestBase& Test;
	bool Interrupted;
	FSQLFixture Current, Restored, Abandoned;
	FSQLFixture* Db=&Current;
	FESQLWorldPlan Plan;
	FESGResult Last;
	int64 At=0, LiveSequence=0, CopySequence=0;
	bool Valid=true, Retry=false, Reopened=false, Observer=false, Absent=false, RestoredEpoch=false;
	TArray<FValue> Receipts, Events;
	TMap<FString,FString> Names;
	TSharedRef<FRow> Data=MakeShared<FRow>();
	TSharedRef<FRow> Facts=MakeShared<FRow>();

	FProof(FAutomationTestBase& InTest,bool Replay)
		: Test(InTest),Interrupted(Replay),Current(Test),Restored(Test),Abandoned(Test)
	{
		Plan.ProfileId=Current.Profile.Id;
		Plan.Releases=Releases();
		for (auto* P : {&Current.Profile,&Restored.Profile,&Abandoned.Profile})
		{
			P->InitialSchema.Reset();
			P->bManagedWorld=true;
			P->OpenMode=EESQLOpenMode::OpenExisting;
			P->RequiredWorldVersion=Plan.Releases.Last().Version;
		}
		Data->SetNumberField(TEXT("version"),1);
		Data->SetNumberField(TEXT("world_version"),Plan.Releases.Last().Version);
		Data->SetStringField(TEXT("initial"),TEXT("empty managed world"));
	}
	bool Check(const FString& Label,bool Ok)
	{
		if (Valid) Valid=Test.TestTrue(Label,Ok);
		return Valid;
	}
	bool Start()
	{
		FESQLUpgradeReport Report;
		const auto Created=FESQLWorld::Prepare(Plan,{},Current.Profile.Path,Report);
		return Check(TEXT("Managed slot ")+Created.Message,Created.IsSuccess() && Current.Open());
	}
	bool Restore()
	{
		if (!Valid || !Interrupted) return Valid;
		const auto Id=Current.Db->GetWorldId();
		const int64 Epoch=Current.Db->GetWorldEpoch();
		Current.Db->Close();
		Current.Db.Reset();
		FESQLUpgradeReport Report;
		const auto Status=FESQLWorld::Prepare(Plan,Current.Profile.Path,Restored.Profile.Path,Report,true);
		RestoredEpoch=Status.IsSuccess() && Restored.Open() && Restored.Db->GetWorldId()==Id &&
			Restored.Db->GetWorldEpoch()==Epoch+1;
		Db=&Restored;
		return Check(TEXT("Restored same journey into a new epoch ")+Status.Message,RestoredEpoch);
	}

	FString Expand(FString Input) const
	{
		for (const auto& Pair : Names) Input.ReplaceInline(*Pair.Key,*Pair.Value,ESearchCase::CaseSensitive);
		return Input;
	}
	TSharedRef<FRow> Step(const FString& Key,const FString& Body,const FString& Reason=FString(),const FString& Actor=TEXT("alice"))
	{
		if (!Valid) return MakeShared<FRow>();
		FESGRequest R;
		R.Request=Key; R.Now=At+=10; R.Issuer=Actor; R.Scope=TEXT("journey"); R.Input=Expand(Body);
		Last=Db->Run(R);
		const FString Label=Key+TEXT(" expected [")+Reason+TEXT("] got [")+Last.Reason+TEXT("]");
		if (!Check(Label,Last.bTerminal && !Last.bReplay && Last.bAccepted==Reason.IsEmpty() && Last.Reason==Reason &&
			(Reason.IsEmpty() || Last.Events.IsEmpty()))) return MakeShared<FRow>();
		auto Entry=MakeShared<FRow>();
		Entry->SetStringField(TEXT("request"),R.Request);
		Entry->SetStringField(TEXT("issuer"),Actor);
		Entry->SetStringField(TEXT("branch"),Db==&Abandoned ? TEXT("copy") : TEXT("live"));
		Entry->SetStringField(TEXT("input"),R.Input);
		Entry->SetNumberField(TEXT("at"),At);
		Entry->SetNumberField(TEXT("revision"),Last.Revision);
		Entry->SetNumberField(TEXT("step"),Last.Step);
		Entry->SetNumberField(TEXT("events"),Last.Events.Num());
		Entry->SetStringField(TEXT("reason"),Last.Reason);
		Entry->SetStringField(TEXT("output"),Last.Output);
		Entry->SetBoolField(TEXT("accepted"),Last.bAccepted);
		Receipts.Add(MakeShared<FJsonValueObject>(Entry));
		for (const auto& V : Last.Events)
		{
			auto E=Clone(*V->AsObject());
			auto& Sequence=Db==&Abandoned ? CopySequence : LiveSequence;
			if (!Check(Key+TEXT(" contiguous event sequence"),Int(*E,TEXT("seq"))==++Sequence)) return MakeShared<FRow>();
			E->SetStringField(TEXT("journey_branch"),Str(*Entry,TEXT("branch")));
			E->SetStringField(TEXT("journey_request"),Key);
			Events.Add(MakeShared<FJsonValueObject>(E));
		}
		if (Reason.StartsWith(TEXT("missing_handler_custom_"))) Absent=true;
		if (Interrupted)
		{
			// Discard every acknowledgement, including denials. Rebuild the
			// session and recover by the original producer and business input.
			if (!Check(Key+TEXT(" reopen"),Db->Reopen())) return MakeShared<FRow>();
			Reopened=true;
			const auto Replay=Db->Run(R);
			Retry=Check(Key+TEXT(" durable receipt ")+Replay.Reason,Replay.bTerminal && Replay.bReplay &&
				Replay.bAccepted==Last.bAccepted && Replay.Revision==Last.Revision && Replay.Step==Last.Step &&
				Replay.Reason==Last.Reason && Replay.Events.IsEmpty() && Replay.Output.Equals(Last.Output,ESearchCase::CaseSensitive));
		}
		return Parse(Last.Output);
	}

	TSharedRef<FRow> Observe(const FString& Body)
	{
		if (!Valid) return MakeShared<FRow>();
		FESGRequest R;
		R.Scope=TEXT("journey"); R.Issuer=TEXT("observer"); R.Request=TEXT("late_view"); R.Now=At;
		R.Input=TEXT("{}"); R.bPreview=true;
		R.Resolve=[Query=Expand(Body)](const FRow&,const FRow&){return Parse(Query);};
		const auto Answer=Db->Run(R);
		Observer=Check(TEXT("Late observer ")+Answer.Reason,Answer.bAccepted && !Answer.bTerminal &&
			Answer.Events.IsEmpty() && !Answer.Output.IsEmpty());
		auto Result=Parse(Answer.Output);
		Data->SetObjectField(TEXT("observer"),Result);
		return Result;
	}

	bool SaveCopy()
	{
		if (!Valid) return false;
		const auto Root=FPaths::Combine(FPlatformProcess::UserTempDir(),TEXT("ESG-Extract-")+FGuid::NewGuid().ToString());
		if (!IFileManager::Get().MakeDirectory(*Root,true)) return false;
		ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root,false,true); };
		FESQLSlot Slot{Root/TEXT("return")};
		if (!Check(TEXT("Bind abandonment transform"),ScenarioSaveCopy(Slot,Last))) return false;
		auto Saved=MakeShared<TOptional<FESQLResult>>();
		Db->Db->SaveSlot(Slot,{},[Saved](FESQLResult R,FESQLGeneration){ *Saved=MoveTemp(R); });
		Db->Drain();
		FESQLGeneration Latest;
		if (!Check(Saved->IsSet() ? TEXT("Isolated copy ")+Saved->GetValue().Message : FString(TEXT("No copy")),
			Saved->IsSet() && Saved->GetValue().IsSuccess() && Slot.Latest(Latest).IsSuccess())) return false;
		FESQLUpgradeReport Report;
		const auto Result=FESQLWorld::Prepare(Plan,Latest.Path,Abandoned.Profile.Path,Report,true);
		// Both authorities start at the saved position. Their new events have
		// overlapping numbers and must be checked against separate cursors.
		CopySequence=LiveSequence;
		return Check(TEXT("Reopen abandonment ")+Result.Message,Result.IsSuccess() && Abandoned.Open());
	}

	bool Record(FRow& Variant)
	{
		if (!Valid || !Check(TEXT("Release coverage"),Absent && Observer && (!Interrupted || (RestoredEpoch && Retry && Reopened)) &&
			!Events.IsEmpty() && !Receipts.IsEmpty() && !Facts->Values.IsEmpty())) return false;
		Data->SetArrayField(TEXT("events"),MoveTemp(Events));
		Data->SetArrayField(TEXT("receipts"),MoveTemp(Receipts));
		Data->SetObjectField(TEXT("facts"),Facts);
		Data->SetNumberField(TEXT("end_ms"),At);
		Variant.SetObjectField(Interrupted ? TEXT("interrupted") : TEXT("control"),Data);
		if (!Interrupted) return true;
		auto& Checks=Ensure(Variant,TEXT("checks"));
		Checks.SetBoolField(TEXT("retry"),Retry);
		Checks.SetBoolField(TEXT("reopen"),Reopened);
		Checks.SetBoolField(TEXT("restore"),RestoredEpoch);
		Checks.SetBoolField(TEXT("late_observer"),Observer);
		Checks.SetBoolField(TEXT("missing_provider"),Absent);
		return Check(TEXT("Same ordered events, receipts and balances"),
			Json(*Data).Equals(Json(*Obj(Variant,TEXT("control"))),ESearchCase::CaseSensitive));
	}
};

static TSharedRef<FRow> Roll(const FRow& Base,const FRow& Sample,const FString& Id)
{
	auto R=Clone(Base);
	R->SetStringField(TEXT("roll"),Id);
	for (const auto* Key : {TEXT("seed"),TEXT("level"),TEXT("fortune"),TEXT("party")})
		R->SetNumberField(Key,Int(Sample,Key));
	R->SetNumberField(TEXT("amount_multiplier"),Num(Sample,TEXT("multiplier")));
	return R;
}

static bool Extraction(FProof& J,const FRow* WorldData,const FRow* Catalog)
{
	FString Run=TEXT("rescue"), Origin=TEXT("weather"), Goal=TEXT("crystal"), Asset=TEXT("specimen");
	auto Miss=Parse(TEXT(R"({"do":"loot_roll","roll":"encounter","seed":1,"entries":[
		{"id":"cache","chance":0.01,"group":"crystal","help_step":0.001,"pity_scope":"party","actions":[{"do":"rule_emit","event":"awarded"}]}]})"));
	auto Hit=Parse(TEXT(R"({"do":"loot_roll","roll":"rescue_crate","seed":36,"picks":1,"entries":[
		{"id":"specimen","weight":1,"group":"crystal","pity_scope":"party","actions":[{"do":"rule_emit","event":"awarded"}]}]})"));
	int64 MissStream=0, HitStream=0;
	if (Catalog)
	{
		const auto& Cases=Arr(*WorldData,TEXT("cases"));
		const auto* Survey=Cases.Num() ? AsRow(Cases[0]) : nullptr;
		if (!Survey || !Obj(*Survey,TEXT("bindings"))) return false;
		Origin=Str(*Survey,TEXT("lost"));
		const auto* Binding=Obj(*Obj(*Survey,TEXT("bindings")),Origin);
		if (!Binding) return false;
		Run=Str(*Binding,TEXT("quest"));
		const auto* Special=Obj(*Catalog,TEXT("special"));
		const auto& Tables=Arr(*Catalog,TEXT("tests"));
		if (!Special || !Obj(*Special,TEXT("marker"))) return false;
		const int32 I=int32(Int(*Special,TEXT("helper"),-1)), K=int32(Int(*Special,TEXT("chest"),-1));
		if (!Tables.IsValidIndex(I) || !Tables.IsValidIndex(K) || I==K || !AsRow(Tables[I]) || !AsRow(Tables[K])) return false;
		const auto& Samples=Arr(*AsRow(Tables[I]),TEXT("cases"));
		const auto* Marker=Obj(*Special,TEXT("marker"));
		const auto& Grants=Arr(*Marker,TEXT("grants"));
		if (!Samples.IsValidIndex(4) || !AsRow(Samples[4]) || !Obj(*AsRow(Tables[I]),TEXT("plan")) ||
			!Obj(*AsRow(Tables[K]),TEXT("plan")) || Grants.Num()!=1 || !AsRow(Grants[0])) return false;
		Miss=Roll(*Obj(*AsRow(Tables[I]),TEXT("plan")),*AsRow(Samples[4]),TEXT("encounter"));
		Hit=Roll(*Obj(*AsRow(Tables[K]),TEXT("plan")),*Marker,TEXT("rescue_crate"));
		Asset=Str(*AsRow(Grants[0]),TEXT("item"));
		Goal=Asset;
		MissStream=Int(*AsRow(Samples[4]),TEXT("stream"));
		HitStream=Int(*Marker,TEXT("stream"));
		J.Data->SetStringField(TEXT("catalog"),Str(*Catalog,TEXT("digest")));
	}
	if (!Id(Run) || !Id(Origin) || !Id(Asset) || Arr(*Hit,TEXT("entries")).Num()!=1) return false;
	J.Names={{TEXT("$run"),Run},{TEXT("$source"),Origin},{TEXT("$asset"),Asset},{TEXT("$group"),Goal}};
	// The winning entry grants one sealed package containing six samples.
	auto Entry=Arr(*Hit,TEXT("entries"))[0]->AsObject();
	auto Grant=Arr(*Entry,TEXT("actions"));
	Grant.Add(MakeShared<FJsonValueObject>(Parse(J.Expand(TEXT(R"({"do":"scenario_lot","run":"$run","lot":"samples",
		"participant":"pilot","asset":"$asset","count":6,"provider":"loot"})")))));
	Entry->SetArrayField(TEXT("actions"),Grant);
	J.Step(TEXT("expedition"),TEXT(R"({"do":[
		{"do":"item_define","item":"$asset","max_stack":12},
		{"do":"item_container_add","container":"pack","owner":"alice","slots":2},
		{"do":"director_set_capacity","bucket":"land","capacity":1},
		{"do":"director_start","source":"$source","lifetime":"transient","session":"$run"},
		{"do":"director_reserve","source":"$source","session":"$run","revision":1,"entry":"survivor","subject":"guard",
		 "costs":{"land":1},"sites":{"gate":{"safe":true}}},
		{"do":"director_confirm","source":"$source","session":"$run","entry":"survivor","delivery":1,"generation":1,
		 "binding":"pawn","destination":"gate","safe":true},
		{"do":"scenario_create","run":"$run","seats":2,"home":"home","seed":772,
		 "cleanup":[{"do":"director_stop","source":"$source","session":"$run","revision":1},
			{"do":"director_transfer","source":"$source","session":"$run","entry":"survivor","delivery":1,"generation":1,
			 "receiver":"cleanup","accepted":true,"costs":{"land":1}}],
		 "rollover":[{"do":"rule_change","key":"day","amount":1}]},
		{"do":"scenario_join","run":"$run","participant":"pilot","roster":1}
	]})"));
	J.Step(TEXT("join"),TEXT(R"({"do":[{"do":"scenario_join","run":"$run","participant":"mate","roster":2},
		{"do":"scenario_ready","run":"$run","participant":"mate","roster":3}]})"),TEXT(""),TEXT("bob"));
	J.Step(TEXT("launch"),TEXT(R"({"do":[{"do":"scenario_ready","run":"$run","participant":"pilot","roster":3},
		{"do":"scenario_start","run":"$run","roster":3}]})"));
	const FString Counter=TEXT(R"({"do":"loot_times","group":"$group","scope":"party"})");
	const auto Loss=J.Step(TEXT("first_table"),Json(*Miss));
	const auto Before=J.Step(TEXT("miss"),Counter);
	auto Outside=Clone(*Miss);
	Outside->SetStringField(TEXT("roll"),TEXT("town"));
	for (const auto& V : Arr(*Outside,TEXT("entries"))) V->AsObject()->SetStringField(TEXT("pity_scope"),TEXT("town"));
	J.Step(TEXT("separate_wave"),Json(*Outside));
	const auto Protected=J.Step(TEXT("protected"),Counter);
	const auto Win=J.Step(TEXT("second_table"),Json(*Hit),TEXT(""),TEXT("bob"));
	const auto After=J.Step(TEXT("clear"),Counter);
	if (!J.Check(TEXT("Shared counter, isolated wave and weighted claim"),Int(*Before,TEXT("misses"))==1 &&
		Int(*Protected,TEXT("misses"))==1 && Int(*After,TEXT("misses"),-1)==0 && Arr(*Win,TEXT("options")).Num()==1 &&
		(!Catalog || (Int(*Loss,TEXT("stream"))==MissStream && Int(*Win,TEXT("stream"))==HitStream)))) return false;
	auto& Random=Ensure(*J.Data,TEXT("random"));
	Random.SetNumberField(TEXT("miss"),Int(*Loss,TEXT("stream")));
	Random.SetNumberField(TEXT("hit"),Int(*Win,TEXT("stream")));
	J.Step(TEXT("split"),TEXT(R"({"do":"scenario_move_lot","run":"$run","participant":"pilot","inventory":2,
		"lot":"samples","count":2,"action":"split","new_lot":"take"})"));
	J.Step(TEXT("recover"),TEXT(R"({"do":[
		{"do":"scenario_member","run":"$run","participant":"pilot","life":1,"action":"fall"},
		{"do":"scenario_move_lot","run":"$run","participant":"pilot","to":"mate","inventory":3,"lot":"samples","action":"recover"},
		{"do":"scenario_member","run":"$run","participant":"pilot","life":1,"action":"revive"},
		{"do":"scenario_member","run":"$run","participant":"pilot","life":2,"action":"extract","gate":true},
		{"do":"scenario_member","run":"$run","participant":"mate","life":1,"action":"disconnect","grace":500}
	]})"));
	J.Step(TEXT("prepare"),TEXT(R"({"do":"scenario_prepare_save","run":"$run","destination":"home"})"));
	if (!J.SaveCopy() || !J.Restore()) return false;
	auto* Live=J.Db;
	for (bool Copy : {true,false})
	{
		J.Db=Copy ? &J.Abandoned : Live;
		if (!Copy)
		{
			const FString End=TEXT(R"({"do":"scenario_settle","run":"$run","success":true})");
			J.Step(TEXT("no_receiver"),End,TEXT("transfer_denied"));
			J.Step(TEXT("receiver"),TEXT(R"({"do":[{"do":"director_start","source":"cleanup"},
				{"do":"director_publish","source":"cleanup","visibility":0,"viewers":{"observer":"spectator"}}]})"));
			J.Step(TEXT("stopped_handoff"),End);
			auto EventIndex=[&](const TCHAR* Name)
			{
				return J.Last.Events.IndexOfByPredicate([Name](const auto& E){return Str(*E->AsObject(),TEXT("event"))==Name;});
			};
			if (!J.Check(TEXT("Handoff drains the stopped source before rollover"),
				EventIndex(TEXT("entry_transferred"))>=0 && EventIndex(TEXT("entry_transferred"))<EventIndex(TEXT("encounter_settled")) &&
				EventIndex(TEXT("encounter_settled"))<EventIndex(TEXT("fact_changed")) &&
				EventIndex(TEXT("fact_changed"))<EventIndex(TEXT("scenario_settled")))) return false;
			const auto Visible=J.Observe(TEXT(R"({"do":"director_view","source":"cleanup","visibility":1})"));
			if (!J.Check(TEXT("Spectator sees one survivor without its binding"),Int(*Visible,TEXT("live"))==1 && !Visible->HasField(TEXT("binding")) &&
				!Visible->HasField(TEXT("seed")) && !Visible->HasField(TEXT("entries")))) return false;
		}
		const auto Take=J.Step(TEXT("taken"),TEXT(R"({"do":"scenario_lot_status","run":"$run","lot":"take"})"));
		const auto Pack=J.Step(TEXT("recovered"),TEXT(R"({"do":"scenario_lot_status","run":"$run","lot":"samples"})"));
		const auto Actor=J.Step(TEXT("owner"),TEXT(R"({"do":"director_read","entry":"survivor"})"));
		const auto Source=J.Step(TEXT("spawner"),TEXT(R"({"do":"director_read","source":"$source"})"));
		if (!J.Check(TEXT("Only the save copy forfeits the four recovered units"),Int(*Take,TEXT("count"))==2 &&
			Str(*Take,TEXT("asset"))==Asset && Str(*Pack,TEXT("asset"))==Asset &&
			Str(*Take,TEXT("origin"))==TEXT("samples") && Str(*Take,TEXT("state"))==TEXT("claimable") &&
			Int(*Pack,TEXT("recovered_life"))==1 && Int(*Pack,TEXT("count"))==4 &&
			Str(*Pack,TEXT("state"))==(Copy ? TEXT("forfeited") : TEXT("claimable")) &&
			Int(*Actor,TEXT("generation"))==(Copy ? 1 : 2) && Str(*Actor,TEXT("binding"))==TEXT("pawn") &&
			Str(*Actor,TEXT("state"))==TEXT("live") && (Str(*Source,TEXT("state"))==TEXT("closed"))==!Copy &&
			Str(*Actor,TEXT("source"))==(Copy ? Origin : FString(TEXT("cleanup"))))) return false;
		const int32 Amount=int32(Int(*Take,TEXT("count"))+(Str(*Pack,TEXT("state"))==TEXT("claimable") ? Int(*Pack,TEXT("count")) : 0));
		const FString Apply=FString::Printf(TEXT(R"({"do":"scenario_return","run":"$run","participant":"pilot","destination":"home",
			"actions":[{"do":"item_give","to":"pack","item":"$asset","stack":"cargo","count":%d}]})"),Amount);
		J.Step(TEXT("no_porter"),Apply.Replace(TEXT("]"),TEXT(",{\"do\":\"custom_porter\",\"version\":1}]")),TEXT("missing_handler_custom_porter"));
		J.Step(TEXT("arrive"),Apply);
		J.Step(TEXT("duplicate"),Apply,TEXT("stale_arrival"));
		J.Step(TEXT("mate"),TEXT(R"({"do":"scenario_return","run":"$run","participant":"mate","destination":"home"})"),TEXT(""),TEXT("bob"));
		const auto Bag=J.Step(TEXT("bag"),TEXT(R"({"do":"item_count","from":"pack","item":"$asset"})"));
		const auto Day=J.Step(TEXT("calendar"),TEXT(R"({"do":"rule_read","key":"day"})"));
		const auto Charge=J.Step(TEXT("bodies"),TEXT(R"({"do":"director_load","bucket":"land"})"));
		if (!J.Check(TEXT("Inventory and one active owner"),Int(*Bag,TEXT("count"))==Amount &&
			Int(*Day,TEXT("value"))==int64(!Copy) && Int(*Charge,TEXT("value"))==1)) return false;
		auto& End=Ensure(*J.Facts,Copy ? TEXT("copy") : TEXT("live"));
		End.SetNumberField(TEXT("inventory"),Int(*Bag,TEXT("count")));
		End.SetNumberField(TEXT("day"),Int(*Day,TEXT("value")));
		End.SetStringField(TEXT("owner"),Str(*Actor,TEXT("source")));
		End.SetStringField(TEXT("spawner"),Str(*Source,TEXT("state")));
		End.SetNumberField(TEXT("generation"),Int(*Actor,TEXT("generation")));
		End.SetStringField(TEXT("cargo"),Str(*Pack,TEXT("state")));
	}
	return true;
}

static bool Machine(FProof& J,const FRow* WorldData,const FRow* Inventory)
{
	FString Object=TEXT("sinterer"), Item=TEXT("tiles"), Left=TEXT("hangar"), Right=TEXT("platform"), Role=TEXT("dispatcher");
	auto Define=Parse(TEXT(R"({"do":"item_define","item":"tiles","max_stack":16,"weight":2})"));
	if (Inventory)
	{
		const auto* Town=Obj(*WorldData,TEXT("town"));
		const auto* Setup=Obj(*Inventory,TEXT("stock"));
		if (!Town || !Setup || Arr(*Town,TEXT("seats")).Num()!=2) return false;
		Object=Str(*Inventory,TEXT("object")); Item=Str(*Inventory,TEXT("item"));
		Left=Arr(*Town,TEXT("seats"))[0]->AsString();
		Right=Arr(*Town,TEXT("seats"))[1]->AsString();
		Role=Str(*Town,TEXT("role"));
		for (const auto& V : Arr(*Setup,TEXT("do")))
		{
			const auto* Def=AsRow(V);
			if (Def && Str(*Def,TEXT("do"))==TEXT("item_define") && Str(*Def,TEXT("item"))==Item) Define=Clone(*Def);
		}
	}
	if (!Id(Object) || !Id(Item) || !Id(Left) || !Id(Right) || Left==Right || !Id(Role) ||
		Str(*Define,TEXT("item"))!=Item || Int(*Define,TEXT("max_stack"))<4) return false;
	J.Names={{TEXT("$machine"),Object},{TEXT("$item"),Item},{TEXT("$left"),Left},{TEXT("$right"),Right},{TEXT("$role"),Role}};
	J.Data->SetStringField(TEXT("random"),TEXT("no random draws"));
	J.Step(TEXT("stock"),Json(*Define));
	J.Step(TEXT("install"),TEXT(R"({"do":[
		{"do":"item_container_add","container":"shipment","owner":"alice","slots":1},
		{"do":"interaction_register","state":"ready","object":"$left","verbs":{}},
		{"do":"interaction_register","state":"ready","object":"$right","verbs":{}},
		{"do":"interaction_register","state":"ready","object":"$machine","verbs":{"collect":{"state":"ready"}},
		 "audience":{"alice":"owner","observer":"$role"}},
		{"do":"interaction_attach","object":"$machine","generation":1,"revision":1,"support":"$left",
		 "support_generation":1,"support_revision":1,"verified":true},
		{"do":"simulation_production","resource":"$machine","generation":1,"owner":"alice","unit":"$item","action":"open","balance":10}
	]})"));
	const FString Offers=TEXT(R"({"do":"interaction_offers","object":"$machine"})");
	const FString Inspect=TEXT(R"({"do":"simulation_production","resource":"$machine","generation":1,"action":"inspect"})");
	const FString Withdraw=TEXT(R"({"do":"simulation_production","resource":"$machine","generation":1,
		"action":"withdraw","operation":"collect","amount":4,"applied":0,"through":1,"space":true,"recipient":"alice"})");
	const FString Count=TEXT(R"({"do":"item_count","from":"shipment","item":"$item"})");
	J.Step(TEXT("unload"),TEXT(R"({"do":"interaction_rebind","object":"$left","generation":1,"revision":1,"binding":1,"unbound":true})"));
	J.Step(TEXT("hidden"),Offers,TEXT("support_unavailable"));
	J.Step(TEXT("produce"),TEXT(R"({"do":"simulation_production","resource":"$machine","generation":1,
		"action":"append","operation":"first","amount":3})"));
	J.Step(TEXT("failed_flush"),TEXT(R"({"do":[
		{"do":"simulation_production","resource":"$machine","generation":1,"action":"flush","operation":"attempt","applied":0,"through":1},
		{"do":"rule_change","key":"blocked","amount":-1}
	]})"),TEXT("insufficient"));
	const auto Prefix=J.Step(TEXT("unflushed"),Inspect);
	if (!J.Check(TEXT("Failed flush preserves all three unapplied units"),Int(*Prefix,TEXT("pending"))==3 &&
		Int(*Prefix,TEXT("balance"))==10 && Int(*Prefix,TEXT("applied"))==0)) return false;
	const FString Ship=FString::Printf(TEXT(R"({"when":{"ask":"rule_read","key":"shipped","is":0},"do":[
		%s,{"do":"item_give","to":"shipment","item":"$item","count":4,"stack":"collected"},
		{"do":"rule_change","key":"shipped","amount":1}
	]})"),*Withdraw);
	J.Step(TEXT("absent_carrier"),Ship.Replace(TEXT("]"),TEXT(",{\"do\":\"custom_carrier\",\"version\":1}]")),
		TEXT("missing_handler_custom_carrier"));
	if (!J.Check(TEXT("No shipment before handoff"),Int(*J.Step(TEXT("empty"),Count),TEXT("count"),-1)==0)) return false;
	J.Step(TEXT("dispatch"),Ship);
	J.Step(TEXT("tail"),TEXT(R"({"do":"simulation_production","resource":"$machine","generation":1,
		"action":"append","operation":"tail","amount":2})"));
	if (!J.Restore()) return false;
	const auto Existing=J.Step(TEXT("lost_reply"),Withdraw);
	if (!J.Check(TEXT("Original business delivery without a second event"),
		Int(*Existing,TEXT("delivered"))==4 && J.Last.Events.IsEmpty())) return false;
	const auto Journal=J.Step(TEXT("after_restore"),Inspect);
	if (!J.Check(TEXT("Prefix applied while the tail remains"),Int(*Journal,TEXT("credited"))==4 &&
		Int(*Journal,TEXT("balance"))==9 && Int(*Journal,TEXT("pending"))==2)) return false;
	J.Step(TEXT("load"),TEXT(R"({"do":"interaction_rebind","object":"$left","generation":1,"revision":1,"binding":2})"));
	if (!J.Check(TEXT("Restored child becomes usable"),Obj(*J.Step(TEXT("visible"),Offers),TEXT("tap"))!=nullptr)) return false;
	const auto Fence=J.Step(TEXT("decommission"),TEXT(R"({"do":"interaction_retire","object":"$left","generation":1,"revision":1})"));
	const auto* Children=Obj(*Fence,TEXT("children"));
	if (!J.Check(TEXT("Removal owns this machine generation"),Children && Int(*Children,Object)==1)) return false;
	J.Step(TEXT("fenced"),Offers,TEXT("support_unavailable"));
	const FString Move=TEXT(R"({"do":[
		{"do":"interaction_attach","object":"$machine","generation":1,"revision":2,"verified":true,
		 "support":"$right","support_generation":1,"support_revision":1,"pose":{"bay":2}},
		{"do":"interaction_retire","object":"$left","generation":1,"revision":2,"custody_resolved":true,
		 "recovery":[{"do":"simulation_production","resource":"$machine","generation":1,
			"action":"flush","operation":"recover","applied":1,"through":2},
			{"do":"rule_change","key":"space","amount":-1}]}
	]})");
	J.Step(TEXT("changed_geometry"),Move.Replace(TEXT("\"verified\":true"),TEXT("\"verified\":false")),TEXT("unverified_placement"));
	J.Step(TEXT("full"),Move,TEXT("insufficient"));
	J.Step(TEXT("still_fenced"),Offers,TEXT("support_unavailable"));
	if (!J.Check(TEXT("Blocked retirement keeps the pending journal"),
		Json(*J.Step(TEXT("unchanged"),Inspect))==Json(*Journal))) return false;
	J.Step(TEXT("make_space"),TEXT(R"({"do":"rule_change","key":"space","amount":1})"));
	J.Step(TEXT("relocate"),Move);
	J.Step(TEXT("old_support"),TEXT(R"({"do":"interaction_read","object":"$left"})"),TEXT("unknown_object"));
	const auto View=J.Observe(TEXT(R"({"do":"interaction_read","object":"$machine"})"));
	if (!J.Check(TEXT("Late viewer sees relocated generation without support, pose or ledger details"),
		Str(*View,TEXT("object"))==Object && Int(*View,TEXT("revision"))==3 && Int(*View,TEXT("generation"))==1 &&
		!View->HasField(TEXT("support")) && !View->HasField(TEXT("pose")) && !View->HasField(TEXT("balance")))) return false;
	// Independent evidence of the actual new parent. A stale link to the old
	// support, or accidental detachment, would remain usable at this point.
	J.Step(TEXT("check_parent"),TEXT(R"({"do":"interaction_rebind","object":"$right","generation":1,"revision":1,"binding":1,"unbound":true})"));
	J.Step(TEXT("child_hidden"),Offers,TEXT("support_unavailable"));
	J.Step(TEXT("restore_parent"),TEXT(R"({"do":"interaction_rebind","object":"$right","generation":1,"revision":1,"binding":2})"));
	const auto Grant=J.Step(TEXT("restored"),Offers);
	const auto End=J.Step(TEXT("machine"),Inspect);
	const auto Bag=J.Step(TEXT("shipment"),Count);
	const auto Delivered=J.Step(TEXT("shipped"),TEXT(R"({"do":"rule_read","key":"shipped"})"));
	if (!J.Check(TEXT("One four-unit shipment leaves eleven on the relocated machine"),Obj(*Grant,TEXT("tap")) &&
		Int(*End,TEXT("balance"))==11 && Int(*End,TEXT("applied"))==2 && Int(*End,TEXT("admitted"))==2 &&
		!Int(*End,TEXT("pending")) && !Bool(*End,TEXT("closed")) && Int(*End,TEXT("credited"))==4 &&
		Int(*Bag,TEXT("count"))==4 && Int(*Delivered,TEXT("value"))==1)) return false;
	J.Facts->SetStringField(TEXT("machine"),Object);
	J.Facts->SetStringField(TEXT("unit"),Item);
	J.Facts->SetStringField(TEXT("support"),Right);
	J.Facts->SetNumberField(TEXT("inventory"),Int(*Bag,TEXT("count")));
	J.Facts->SetNumberField(TEXT("shipments"),Int(*Delivered,TEXT("value")));
	J.Facts->SetObjectField(TEXT("production"),End);
	return true;
}

static bool Load(const FString& Path,TSharedPtr<FRow>& Object)
{
	FString Body;
	return FFileHelper::LoadFileToString(Body,*Path) && Decode(Body,Object);
}

static bool Compare(FAutomationTestBase& Test,int32 Number)
{
	FString Prefix,WorldPath,Content;
	const bool bExtract=Number==3;
	const bool bArchive=FParse::Value(FCommandLine::Get(),TEXT("ESGJourneyTrace="),Prefix);
	const bool bPrivate=FParse::Value(FCommandLine::Get(),TEXT("ESGWorldFixture="),WorldPath) &&
		FParse::Value(FCommandLine::Get(),bExtract ? TEXT("ESGLootFixture=") : TEXT("ESGInventoryFixture="),Content);
	if (!Enable(TEXT("items")) || (bExtract ? (!Enable(TEXT("loot")) || !Enable(TEXT("director"))) :
		(!Enable(TEXT("interactions")) || !Enable(TEXT("simulation")))))
	{
		if (bArchive) return Test.TestTrue(TEXT("Required journey modules enabled"),false);
		Test.AddInfo(TEXT("Skipped integrated journey. Select all participating runtime modules."));
		return true;
	}
	TSharedPtr<FRow> WorldData,Catalog;
	if (bPrivate && !Test.TestTrue(TEXT("Read private fixture"),Load(WorldPath,WorldData) && Load(Content,Catalog) &&
		Int(*WorldData,TEXT("version"))==1)) return false;
	if (!bPrivate) Test.AddInfo(bExtract ? TEXT("Supply -ESGWorldFixture and -ESGLootFixture for private extraction.") :
		TEXT("Supply -ESGWorldFixture and -ESGInventoryFixture for private relocation."));
	FRow Report;
	for (bool Private : {false,true})
	{
		if (Private && !bPrivate) break;
		auto& Variant=Ensure(Report,Private ? TEXT("private") : TEXT("public"));
		Variant.SetStringField(TEXT("input"),Private ? Str(*WorldData,TEXT("source")) :
			bExtract ? TEXT("rescue_specimens_v1") : TEXT("hangar_sinterer_v1"));
		for (bool Interrupted : {false,true})
		{
			FProof J(Test,Interrupted);
			if (Private) J.Data->SetStringField(TEXT("world_source"),Str(*WorldData,TEXT("source")));
			if (!J.Start() || !(bExtract ? Extraction : Machine)(J,Private ? WorldData.Get() : nullptr,
				Private ? Catalog.Get() : nullptr) || !J.Record(Variant))
			{
				Test.AddError(FString::Printf(TEXT("Journey %d private=%d interrupted=%d"),Number,Private,Interrupted));
				return false;
			}
		}
	}
	return WriteJourneyTrace(Test,Number,Report);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGJourneyExtraction,TEXT("UnrealExtendedSQLGameplay.Scenarios.JourneyExtraction"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGJourneyExtraction::RunTest(const FString&)
{
	return ESG::Tests::Journeys::Compare(*this,3);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGJourneyMachine,TEXT("UnrealExtendedSQLGameplay.Simulation.JourneyMachine"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGJourneyMachine::RunTest(const FString&)
{
	return ESG::Tests::Journeys::Compare(*this,5);
}
#endif
