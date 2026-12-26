// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionCustodySQL, TEXT("UnrealExtendedSQLGameplay.Interactions.ItemCustodySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionCustodySQL::RunTest(const FString&)
{
	using namespace ESG;
	if (!IsFeatureLoaded(TEXT("items"))) { AddInfo(TEXT("Requires Items and Interactions.")); return true; }
	const TCHAR* Issuers[] = {TEXT("alice"),TEXT("bob"),TEXT("keeper")};
	const TCHAR* Initial[] = {TEXT("unlock"),TEXT("break_lock"),TEXT("service")};
	const int32 Orders[][3]={{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};
	int64 PeakSteps=0, PeakBytes=0;
	int32 Broken=0;
	for (const auto& Order : Orders)
	{
		Tests::FSQLFixture SQL(*this);
		if (!SQL.Open()) return false;
		if (!SQL.Send(TEXT("stock"),TEXT(R"({"do":[
			{"do":"item_define","item":"key"},{"do":"item_define","item":"ore","max_stack":10},{"do":"item_define","item":"plug"},
			{"do":"item_container_add","container":"keyring","owner":"alice","slots":1},
			{"do":"item_container_add","container":"left_bag","owner":"alice","slots":1},
			{"do":"item_container_add","container":"right_bag","owner":"bob","slots":1},
			{"do":"item_container_add","container":"stockroom","owner":"keeper","slots":1},
			{"do":"item_container_add","container":"store","owner":"keeper","slots":1,"shared":true},
			{"do":"item_give","item":"key","to":"keyring"},
			{"do":"item_give","item":"plug","to":"left_bag"},{"do":"item_give","item":"plug","to":"right_bag"},
			{"do":"item_give","item":"ore","stack":"refill","count":2,"to":"stockroom"},
			{"do":"item_open","container":"store","verified":true,"ttl":100},
			{"do":"item_give","item":"ore","stack":"lot","count":2,"to":"store","verified":true,"access":{"store":1}},
			{"do":"item_close","container":"store","generation":1}]})"),0,TEXT(""),TEXT("keeper")).bAccepted) return false;
		// This isolated case starts in a new scope. The setup, successful open and restock
		// issue generations 1, 2 and 3. A live resolver obtains these from its access grants.
		if (!SQL.Send(TEXT("lock"),TEXT(R"({"do":[
			{"do":"interaction_register","object":"chest","state":"locked","audience":{"alice":"owner","bob":"raider","keeper":"worker"},
			 "verbs":{
				"service":{"role":"worker","state":"locked","hold":50},
				"unlock":{"role":"owner","state":"locked","next":"unlocked","actions":[
					{"do":"item_take","item":"key","from":"keyring"},
					{"do":"item_open","container":"store","ttl":100,"verified":true}]},
				"break_lock":{"role":"raider","state":"locked","next":"broken","actions":[
					{"do":"item_open","container":"store","ttl":100,"verified":true},
					{"do":"item_take","item":"ore","count":1,"from":"store","access":{"store":2},"verified":true}]},
				"left":{"role":"owner","state":"unlocked","next":"empty","actions":[
					{"do":"item_move","stack":"lot","from":"store","to":"left_bag","verified":true,"access":{"store":2}},
					{"do":"item_close","container":"store","generation":2}]},
				"right":{"role":"raider","state":"broken","next":"empty","actions":[
					{"do":"item_move","stack":"lot","from":"store","to":"right_bag","verified":true,"access":{"store":2}},
					{"do":"item_close","container":"store","generation":2}]},
				"restock":{"role":"worker","state":"empty","next":"locked","restock":true,"actions":[
					{"do":"item_open","container":"store","ttl":100,"verified":true},
					{"do":"item_move","stack":"refill","from":"stockroom","to":"store","verified":true,"access":{"store":3}},
					{"do":"item_close","container":"store","generation":3}]},
				"private_action":{"state":"locked","hidden":true}}},
			{"do":"interaction_delegate","object":"chest","generation":1,"revision":1,"principal":"keeper","performer":"porter","assignment":"shift","version":0}]})")).bAccepted) return false;

		int64 Binding=1;
		auto Evidence=[&](int32 User)
		{
			auto A=Parse(TEXT(R"({"do":"interaction_offers","object":"chest","generation":1,"verified":true})"));
			A->SetNumberField(TEXT("binding"),Binding);
			if (User==2)
			{
				A->SetStringField(TEXT("performer"),TEXT("porter"));
				A->SetStringField(TEXT("assignment"),TEXT("shift"));
			}
			return A;
		};
		auto Choice=[&](int32 User, const TCHAR* Step, const TCHAR* Verb, int64 Revision)
		{
			const auto R=SQL.Send(*FString::Printf(TEXT("offer_%s_%d"),Step,User),*Json(*Evidence(User)),0,TEXT(""),Issuers[User]);
			const auto V=Parse(R.Output);
			const bool bHold=FString(Verb)==TEXT("service");
			const auto* Prompt=Obj(*V,bHold ? TEXT("hold") : TEXT("tap"));
			TestTrue(TEXT("Filtered choice ")+FString(Step),Int(*V,TEXT("revision"))==Revision && !V->HasField(bHold ? TEXT("tap") : TEXT("hold")) &&
				(*Verb ? Prompt && Str(*Prompt,TEXT("verb"))==Verb : !Prompt) &&
				!R.Output.Contains(TEXT("private_action")) && !R.Output.Contains(TEXT("porter")) && !R.Output.Contains(TEXT("keyring")));
			return Prompt ? Str(*Prompt,TEXT("offer")) : FString();
		};
		auto Press=[&](int32 User, const TCHAR* Key, const TCHAR* Verb, int64 Revision, const FString& Token)
		{
			auto A=Evidence(User);
			const bool bHold=FString(Verb)==TEXT("service");
			A->SetStringField(TEXT("do"),TEXT("interaction_input"));
			A->SetStringField(TEXT("activation"),Key);
			A->SetStringField(TEXT("edge"),TEXT("press"));
			A->SetStringField(bHold ? TEXT("hold") : TEXT("tap"),Verb);
			A->SetStringField(bHold ? TEXT("hold_offer") : TEXT("tap_offer"),Token);
			A->SetNumberField(TEXT("revision"),Revision);
			FESGRequest R;
			R.Issuer=Issuers[User];
			R.Scope=TEXT("test_world");
			R.Request=Key;
			R.bTrace=true;
			R.Input=FString::Printf(TEXT(R"({"verb":"%s","offer":"%s"})"),Verb,*Token);
			R.Resolve=[Plan=Json(*A)](const FJsonObject&,const FJsonObject&) -> TSharedPtr<FJsonObject> { return Parse(Plan); };
			return R;
		};
		auto Measure=[&](const FESGResult& R)
		{
			PeakSteps=FMath::Max(PeakSteps,R.Cost.ReadSteps+R.Cost.WriteSteps);
			PeakBytes=FMath::Max(PeakBytes,R.Cost.BoundBytes);
		};
		SQL.Send(TEXT("outsider"),*Json(*Evidence(0)),0,TEXT("unknown_object"),TEXT("porter"));
		const auto OldToken=Choice(0,TEXT("old"),TEXT("unlock"),1);
		const auto Held=SQL.Run(Press(2,TEXT("repair"),TEXT("service"),1,Choice(2,TEXT("old"),TEXT("service"),1)));
		if (!TestTrue(TEXT("Agent holds shared lock"),Held.bAccepted)) return false;
		const auto Busy=SQL.Run(Press(0,TEXT("early"),TEXT("unlock"),1,OldToken));
		TestEqual(TEXT("Shared lock admits no second holder"),Busy.Reason,FString(TEXT("resource_busy")));
		SQL.Send(TEXT("lost_actor"),TEXT(R"({"do":[{"do":"interaction_disconnect","attempt":"repair","fence":1},
			{"do":"interaction_rebind","object":"chest","generation":1,"revision":1,"binding":1}]})"),0,TEXT(""),TEXT("keeper"));
		Binding=2;
		TestEqual(TEXT("Old presentation cannot target replacement"),SQL.Run(Press(0,TEXT("late"),TEXT("unlock"),1,OldToken)).Reason,FString(TEXT("stale_offer")));
		TArray<FESGRequest> Race;
		for (int32 I=0;I<3;++I)
		{
			const auto Token=Choice(I,TEXT("race"),Initial[I],1);
			const auto* Name=I==2 ? TEXT("restock") : Initial[I];
			Race.Add(Press(I,Name,Name,1,Token));
		}
		auto Replies=MakeShared<TMap<int32,FESGResult>>();
		for (int32 I : Order)
			Submit(SQL.Db.ToSharedRef(),Race[I],[Replies,I](FESGResult R){ Replies->Add(I,MoveTemp(R)); });
		SQL.Drain();
		if (!TestEqual(TEXT("Three terminal answers"),Replies->Num(),3)) return false;
		for (const auto& Pair : *Replies)
		{
			const auto& R=Pair.Value;
			Measure(R);
			TestTrue(TEXT("One settlement or clean refusal ")+R.Reason,R.bTerminal && (R.bAccepted || R.Events.IsEmpty()));
		}
		if (!TestTrue(TEXT("Only a valid opener can win"),(*Replies)[0].bAccepted!=(*Replies)[1].bAccepted && !(*Replies)[2].bAccepted)) return false;
		const int32 Winner=(*Replies)[0].bAccepted ? 0 : 1;
		Broken+=Winner;
		auto& Original=Race[Winner];
		const auto* Take=Winner ? TEXT("right") : TEXT("left");
		const auto* Bag=Winner ? TEXT("right_bag") : TEXT("left_bag");
		if (!SQL.Reopen()) return false;
		SQL.Send(TEXT("old_release"),TEXT(R"({"do":"interaction_input","activation":"repair","edge":"release","verified":true})"),0,TEXT("closed_input"),TEXT("keeper"));
		const auto Token=Choice(Winner,TEXT("take"),Take,2);
		Choice(1-Winner,TEXT("take"),TEXT(""),2);
		Choice(2,TEXT("take"),TEXT(""),2);
		const auto* See=TEXT(R"({"do":"item_count","item":"ore","from":"store","access":{"store":2},"verified":true})");
		SQL.Send(TEXT("no_copy"),See,0,TEXT("access_expired"),Issuers[1-Winner]);
		const auto Full=SQL.Run(Press(Winner,TEXT("full"),Take,2,Token));
		TestTrue(TEXT("Capacity failure leaves the claim and transfer uncommitted"),Full.bTerminal && Full.Reason==TEXT("no_room") && Full.Events.IsEmpty());
		TestEqual(TEXT("Stock retained"),Int(*Parse(SQL.Send(TEXT("still_there"),See,0,TEXT(""),Issuers[Winner]).Output),TEXT("count")),int64(2-Winner));
		SQL.Send(TEXT("make_room"),*FString::Printf(TEXT(R"({"do":"item_take","from":"%s","item":"plug"})"),Bag),0,TEXT(""),Issuers[Winner]);
		const auto Transfer=SQL.Run(Press(Winner,TEXT("transfer"),Take,2,Token));
		Measure(Transfer);
		if (!TestTrue(TEXT("Successful take ")+Transfer.Reason,Transfer.bAccepted)) return false;
		SQL.Send(TEXT("access_ended"),See,0,TEXT("access_expired"),Issuers[Winner]);
		Choice(0,TEXT("empty"),TEXT(""),3);
		Choice(1,TEXT("empty"),TEXT(""),3);
		const auto Fill=SQL.Run(Press(2,TEXT("new_cycle"),TEXT("restock"),3,Choice(2,TEXT("empty"),TEXT("restock"),3)));
		Measure(Fill);
		if (!TestTrue(TEXT("Restock advances once ")+Fill.Reason,Fill.bAccepted && Int(*Parse(Fill.Output),TEXT("cycle"))==2)) return false;
		if (!SQL.Reopen()) return false;
		Original.Resolve=[](const FJsonObject&,const FJsonObject&) -> TSharedPtr<FJsonObject> { return {}; };
		const auto Replay=SQL.Run(Original);
		TestTrue(TEXT("Resolve lost answer before evaluating current lock"),Replay.bAccepted && Replay.bReplay && Replay.Events.IsEmpty() && Replay.Output==(*Replies)[Winner].Output);
		TestEqual(TEXT("Late transfer cannot draw from cycle two"),SQL.Run(Press(Winner,TEXT("old_take"),Take,2,Token)).Reason,FString(TEXT("stale_offer")));
		SQL.Send(TEXT("stale_access"),See,0,TEXT("access_expired"),Issuers[Winner]);
		for (int32 I=0;I<3;++I) Choice(I,TEXT("restocked"),Initial[I],4);
		SQL.Send(TEXT("audit"),TEXT(R"({"do":"item_open","container":"store","verified":true,"read_only":true,"ttl":10})"),0,TEXT(""),TEXT("keeper"));
		auto Amount=[&](const TCHAR* Container,const TCHAR* Item)
		{
			const auto Read=FString::Printf(TEXT(R"({"do":"item_count","item":"%s","from":"%s","access":{"store":4},"verified":true})"),Item,Container);
			return Int(*Parse(SQL.Send(*FString::Printf(TEXT("read_%s"),Container),*Read,0,TEXT(""),TEXT("keeper")).Output),TEXT("count"),-1);
		};
		TestEqual(TEXT("Payment only for key owner win"),Amount(TEXT("keyring"),TEXT("key")),int64(Winner));
		TestEqual(TEXT("Custody left"),Amount(TEXT("left_bag"),TEXT("ore")),Winner ? int64(0) : int64(2));
		TestEqual(TEXT("Custody right after damage"),Amount(TEXT("right_bag"),TEXT("ore")),int64(Winner));
		TestEqual(TEXT("Warehouse empty"),Amount(TEXT("stockroom"),TEXT("ore")),int64(0));
		TestEqual(TEXT("One sealed refill"),Amount(TEXT("store"),TEXT("ore")),int64(2));
		SQL.Send(TEXT("end_audit"),TEXT(R"({"do":"item_close","container":"store","generation":4})"),0,TEXT(""),TEXT("keeper"));
		const auto Final=Parse(SQL.Send(TEXT("recover"),TEXT(R"({"do":"interaction_recover"})")).Output);
		TestEqual(TEXT("No orphan claims"),Int(*Final,TEXT("pending"),-1),int64(0));
	}
	AddInfo(FString::Printf(TEXT("Six submission orders, %d unlocks, %d breaks, peak %lld SQL steps / %lld bound bytes"),6-Broken,Broken,PeakSteps,PeakBytes));
	TestTrue(TEXT("Exercised both settlements"),Broken>0 && Broken<6);
	return true;
}
#endif
