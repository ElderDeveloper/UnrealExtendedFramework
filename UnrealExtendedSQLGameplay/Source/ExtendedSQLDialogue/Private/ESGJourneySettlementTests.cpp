// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueProvider.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGJourneyTrace.h"
#include "ESGWorld.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"

namespace ESG::Tests::Settlement
{
using FRow = FJsonObject;
using FDoc = TSharedRef<FJsonObject>;
using FList = TArray<TSharedPtr<FJsonValue>>;

struct FContract
{
	FString Item=TEXT("certified_pallet"), Buyer=TEXT("ocean_line"), Role=TEXT("dispatcher");
	FString Duty=TEXT("dispatch"), Desk=TEXT("harbor"), Quest=TEXT("shipments");
	int64 Commission=8;
	FDoc Gate=Parse(TEXT(R"({"quest_step_id":"expand","event":"dock_opened","filter":{"subject":"pier_two"},"target":1})"));
	FDoc Sale=Parse(TEXT(R"({"quest_step_id":"freight","event":"cargo_accepted","target":1,
		"filter":{"item_def_id":"certified_pallet","created_by":"fabricated","outcome":"delivered","npc_id":"ocean_line"}})"));

	bool Import(const FString& Narrative, const FString& WorldFile)
	{
		TSharedPtr<FRow> Catalog, Map;
		FString JsonText;
		if (!FFileHelper::LoadFileToString(JsonText,*WorldFile) || !Decode(JsonText,Map) || Int(*Map,TEXT("version"))!=1 ||
			!FFileHelper::LoadFileToString(JsonText,*Narrative) || !Decode(JsonText,Catalog) || Int(*Catalog,TEXT("version"))!=1) return false;
		const auto* Town=Obj(*Map,TEXT("town"));
		const auto* Quests=Obj(*Catalog,TEXT("quests"));
		if (!Town || !Quests) return false;
		Commission=Int(*Town,TEXT("commission"));
		Role=Str(*Town,TEXT("role"));
		Desk=Str(*Town,TEXT("post"));
		Duty=Str(*Town,TEXT("duty"));
		// Preserve the authored sale predicate. Adapt its prerequisite to the catalog's expansion gate.
		bool bSale=false, bGate=false;
		for (const auto& Case : Arr(*Quests,TEXT("cases")))
		{
			const auto* Row=World::AsRow(Case);
			const auto* Start=Row ? Obj(*Row,TEXT("start")) : nullptr;
			if (!Start) return false;
			const auto& Steps=Arr(*Start,TEXT("steps"));
			for (const auto& V : Steps)
			{
				const auto* Step=World::AsRow(V);
				if (!Step || Str(*Step,TEXT("event"))!=TEXT("item_sold") || Int(*Step,TEXT("target"))!=1) continue;
				const auto* Filter=Obj(*Step,TEXT("filter"));
				if (Filter && !Str(*Filter,TEXT("created_by")).IsEmpty() && Id(Str(*Filter,TEXT("npc_id"))) && Id(Str(*Filter,TEXT("item_def_id"))))
				{
					if (bSale) return false;
					bSale=true;
					Sale=Clone(*Step);
					Quest=Str(*Start,TEXT("quest_id"));
					Buyer=Str(*Filter,TEXT("npc_id"));
					Item=Str(*Filter,TEXT("item_def_id"));
				}
				for (const auto& Need : Arr(*Step,TEXT("needs")))
				{
					for (const auto& Candidate : Steps)
					{
						const auto* Parent=World::AsRow(Candidate);
						if (!Parent || Str(*Parent,TEXT("quest_step_id"))!=Need->AsString() ||
							Str(*Parent,TEXT("event"))!=TEXT("town_action_completed") || !Obj(*Parent,TEXT("filter"))) continue;
						if (bGate) return false;
						bGate=true;
						Gate=Clone(*Parent);
					}
				}
			}
		}
		return bGate && bSale && Id(Quest) && Id(Duty) && Id(Role) && Id(Desk) && Commission>0 && Commission<90;
	}

	FString Bind(FString S) const
	{
		return S.Replace(TEXT("@item"),*Item).Replace(TEXT("@buyer"),*Buyer).Replace(TEXT("@role"),*Role)
			.Replace(TEXT("@duty"),*Duty).Replace(TEXT("@desk"),*Desk);
	}

	FDoc Evidence(const FRow& Step, const FString& Lot = {}) const
	{
		auto E=Clone(*Obj(Step,TEXT("filter")));
		E->SetStringField(TEXT("do"),TEXT("rule_emit"));
		E->SetStringField(TEXT("event"),Str(Step,TEXT("event")));
		if (!Lot.IsEmpty())
		{
			E->SetStringField(TEXT("copy"),Lot);
			E->SetStringField(TEXT("crafter"),TEXT("alice"));
			E->SetStringField(TEXT("subject"),Item);
		}
		return E;
	}

	FString Order(int64 Opening) const
	{
		const bool bRepeat=Opening>0;
		auto A=Parse(TEXT(R"({"do":"quest_start","repeats":"always","rewards":[{"reward_id":"bonus","allocation":"owner",
			"actions":[{"do":"rule_change","key":"vouchers","amount":3}]}]})"));
		A->SetStringField(TEXT("run"),bRepeat ? TEXT("current") : TEXT("prior"));
		A->SetStringField(TEXT("quest_id"),Quest);
		A->SetNumberField(TEXT("after"),Opening);
		FList Steps, Needs;
		if (bRepeat)
		{
			Steps.Add(MakeShared<FJsonValueObject>(Gate));
			Needs.Add(MakeShared<FJsonValueString>(Str(*Gate,TEXT("quest_step_id"))));
			auto Reward=Arr(*A,TEXT("rewards"))[0]->AsObject();
			Arr(*Reward,TEXT("actions"))[0]->AsObject()->SetNumberField(TEXT("amount"),11);
		}
		auto Step=Clone(*Sale);
		Step->SetArrayField(TEXT("needs"),Needs);
		Steps.Add(MakeShared<FJsonValueObject>(Step));
		A->SetArrayField(TEXT("steps"),Steps);
		return Json(*A);
	}
};

// Keep the full canonical stream for the private comparison. The public summary consumes only counts.
struct FPlayback
{
	FAutomationTestBase& Test;
	FSQLFixture Original, Recovered;
	FSQLFixture* DB;
	FESQLWorldPlan Plan;
	FList Events, Receipts;
	TArray<FESGRequest> Requests;
	FDoc Facts=MakeShared<FRow>();

	FPlayback(FAutomationTestBase& InTest)
		: Test(InTest), Original(Test), Recovered(Test), DB(&Original)
	{
		Plan.ProfileId=Original.Profile.Id;
		Plan.Releases=Releases();
		for (auto* Profile : {&Original.Profile,&Recovered.Profile})
		{
			Profile->InitialSchema.Reset();
			Profile->bManagedWorld=true;
			Profile->OpenMode=EESQLOpenMode::OpenExisting;
			Profile->RequiredWorldVersion=Plan.Releases.Last().Version;
		}
	}

	bool Open()
	{
		FESQLUpgradeReport Report;
		const auto Result=FESQLWorld::Prepare(Plan,{},DB->Profile.Path,Report);
		return Test.TestTrue(TEXT("Open journey ")+Result.Message,Result.IsSuccess()) && DB->Open();
	}

	bool Restore()
	{
		const auto Identity=DB->Db->GetWorldId();
		const int64 Epoch=DB->Db->GetWorldEpoch();
		DB->Db->Close();
		DB->Db.Reset();
		FESQLUpgradeReport Report;
		const auto Result=FESQLWorld::Prepare(Plan,DB->Profile.Path,Recovered.Profile.Path,Report,true);
		DB=&Recovered;
		return Test.TestTrue(TEXT("Restore sale ")+Result.Message,Result.IsSuccess()) && DB->Open() &&
			Test.TestTrue(TEXT("Same world, fresh epoch"),DB->Db->GetWorldId()==Identity && DB->Db->GetWorldEpoch()==Epoch+1);
	}

	FDoc Send(const TCHAR* Key, int64 Now, const FString& Body, const TCHAR* Issuer=TEXT("alice"),
		const TCHAR* Failure=TEXT(""), int64 ExpectedRevision=-1)
	{
		FESGRequest R;
		R.Scope=TEXT("settlement");
		R.Issuer=Issuer;
		R.Request=Key;
		R.Input=Body;
		R.Now=Now;
		R.ExpectedRevision=ExpectedRevision;
		const auto Reply=DB->Run(R);
		Test.TestTrue(FString(Key)+TEXT(" ")+Reply.Reason,Reply.bTerminal && !Reply.bReplay &&
			Reply.bAccepted==!*Failure && Reply.Reason==Failure && (!*Failure || Reply.Events.IsEmpty()));
		Requests.Add(R);
		auto Receipt=MakeShared<FRow>();
		Receipt->SetStringField(TEXT("request"),Key);
		Receipt->SetStringField(TEXT("issuer"),Issuer);
		Receipt->SetNumberField(TEXT("at"),Now);
		Receipt->SetNumberField(TEXT("expected_revision"),ExpectedRevision);
		Receipt->SetNumberField(TEXT("revision"),Reply.Revision);
		Receipt->SetNumberField(TEXT("events"),Reply.Events.Num());
		Receipt->SetBoolField(TEXT("accepted"),Reply.bAccepted);
		Receipt->SetStringField(TEXT("reason"),Reply.Reason);
		Receipt->SetNumberField(TEXT("step"),Reply.Step);
		Receipt->SetStringField(TEXT("output"),Reply.Output);
		Receipt->SetObjectField(TEXT("input"),Parse(Body));
		Receipts.Add(MakeShared<FJsonValueObject>(Receipt));
		for (const auto& Event : Reply.Events)
		{
			Events.Add(Event);
			Test.TestTrue(TEXT("Monotonic evidence"),Int(*Event->AsObject(),TEXT("seq"))==Events.Num() &&
				Int(*Event->AsObject(),TEXT("at"))==Now);
		}
		return Reply.Output.IsEmpty() ? MakeShared<FRow>() : Parse(Reply.Output);
	}

	bool Retry(int32 Index, bool bReceiptOnly=false)
	{
		auto R=Requests[Index];
		R.bReceiptOnly=bReceiptOnly;
		const auto Reply=DB->Run(R);
		const auto& OriginalReply=*Receipts[Index]->AsObject();
		return Test.TestTrue(TEXT("Receipt ")+R.Request,Reply.bReplay && Reply.bTerminal && Reply.Events.IsEmpty() &&
			Reply.Revision==Int(OriginalReply,TEXT("revision")) && Reply.Step==Int(OriginalReply,TEXT("step")) &&
			Reply.Reason==Str(OriginalReply,TEXT("reason")) && Reply.Output==Str(OriginalReply,TEXT("output")) &&
			Reply.bAccepted==Bool(OriginalReply,TEXT("accepted")));
	}

	bool Verify(FRow& Out)
	{
		for (int32 I=0;I<Requests.Num();++I) if (!Retry(I,true)) return false;
		FESQLStatement Check;
		Check.Sql=TEXT("SELECT seq,payload,(SELECT count(*) FROM rule_receipt WHERE scope='settlement') FROM rule_event WHERE scope='settlement' ORDER BY seq");
		auto Rows=MakeShared<FESQLResult>();
		DB->Db->Read(MoveTemp(Check),[Rows](FESQLResult R){ *Rows=MoveTemp(R); });
		DB->Drain();
		if (!Test.TestTrue(TEXT("Every durable event"),Rows->IsSuccess() && Rows->Rows.Num()==Events.Num() && !Events.IsEmpty())) return false;
		for (int32 I=0;I<Events.Num();++I)
		{
			const auto& Row=Rows->Rows[I];
			if (!Test.TestTrue(TEXT("SQL receipt count and event identity"),Row[0].IntegerValue==I+1 &&
				Json(*Parse(Row[1].TextValue))==Json(*Events[I]->AsObject()) && Row[2].IntegerValue==Receipts.Num())) return false;
		}
		Out.SetArrayField(TEXT("events"),Events);
		Out.SetArrayField(TEXT("receipts"),Receipts);
		Out.SetObjectField(TEXT("facts"),Facts);
		return true;
	}
};

static bool Play(FAutomationTestBase& Test, const FContract& C, bool Cut, FRow& Out)
{
	FPlayback P(Test);
	if (!P.Open()) return false;
	auto& Facts=*P.Facts;
	const FString Provider=TEXT("journey_offer");
	int32 Calls=0;
	auto Generate=[&C,&Calls](const FRow& Inputs) -> FString
	{
		++Calls;
		if (Str(Inputs,TEXT("lot"))!=TEXT("batch") || Str(Inputs,TEXT("buyer"))!=C.Buyer) return {};
		return C.Bind(TEXT(R"({"graph_version":1,"nodes":{"start":{"type":"start","next":"waiting"},
			"waiting":{"type":"line","variants":["queue_one","queue_two"],"next":"order"},
			"order":{"type":"step","service":"@desk","operation":"@duty","next":"done"},
			"done":{"type":"end","outcome":"fulfilled","complete":true}}})"));
	};
	auto Handle=FESGDialogueProvider::Register(Provider,1,TEXT("order_v1"),Generate);
	ON_SCOPE_EXIT { FESGDialogueProvider::Unregister(Provider,Handle); };
	if (!Test.TestTrue(TEXT("Register same contract"),Handle.IsValid())) return false;
	const auto Setup=C.Bind(TEXT(R"({"do":[
		{"do":"rule_fact","owner":"@buyer","key":"funds","value":100},
		{"do":"item_define","item":"materials","max_stack":5},
		{"do":"item_define","item":"@item","max_stack":3},
		{"do":"item_container_add","container":"shelf","owner":"alice","slots":4},
		{"do":"item_container_add","container":"delivery","owner":"@buyer","slots":2},
		{"do":"item_give","stack":"supply","to":"shelf","item":"materials","count":2},
		{"do":"item_give","stack":"unqualified","to":"shelf","item":"@item","provenance":"resale"},
		{"do":"simulation_register","agent":"operator","generation":1,"role":"@role","hired":true,"seed":812}
	]})"));
	P.Send(TEXT("setup"),0,Setup);
	// Earlier test evidence predates the live order. Keep its award unpaid, then change the terms.
	P.Send(TEXT("old_terms"),1,C.Order(0));
	P.Send(TEXT("last_shift"),2,Json(*C.Evidence(*C.Sale,TEXT("historical"))));
	const auto Earned=P.Send(TEXT("old_earned"),3,TEXT(R"({"do":"quest_advance","run":"prior"})"));
	const int64 Opening=Int(*Earned,TEXT("cursor"));
	if (!Test.TestTrue(TEXT("Earlier entitlement"),Opening>0 && Str(*Earned,TEXT("status"))==TEXT("done"))) return false;
	P.Send(TEXT("prior_sale"),4,Json(*C.Evidence(*C.Sale,TEXT("before_expansion"))));
	P.Send(TEXT("expand"),5,Json(*C.Evidence(*C.Gate)));
	auto Other=C.Evidence(*C.Sale,TEXT("other_origin"));
	Other->SetStringField(TEXT("created_by"),TEXT("resale"));
	P.Send(TEXT("wrong_origin"),6,Json(*Other));
	const auto Waiting=P.Send(TEXT("waiting"),10,C.Bind(TEXT(R"({"do":"dialogue_start","session":"contract","membership":"a",
		"members":[{"player":"bo","membership":"b"}],"seed":812,"provider":"journey_offer","provider_version":1,
		"generated":true,"generator_inputs":{"lot":"batch","buyer":"@buyer"}})")));
	// An authored seed is mixed once, so that neighbouring seeds give unrelated draws.
	FRandomStream ExpectedDraw(static_cast<int32>(World::Draw(TEXT("dialogue|812"),MAX_int32)));
	const FString Words=ExpectedDraw.RandHelper(2)==0 ? TEXT("queue_one") : TEXT("queue_two");
	if (!Test.TestTrue(TEXT("Buyer waiting"),Str(*Waiting,TEXT("phase"))==TEXT("waiting") && Int(*Waiting,TEXT("offer"))==1 &&
		Str(*Waiting,TEXT("text"))==Words)) return false;
	Facts.SetStringField(TEXT("draw"),Str(*Waiting,TEXT("text")));
	P.Send(TEXT("fabricate"),30,C.Bind(TEXT(R"({"do":[
		{"do":"item_take","stack":"supply","item":"materials","from":"shelf","count":2},
		{"do":"item_give","stack":"batch","to":"shelf","item":"@item","provenance":"crafted","state":{"crafter":"alice","lot":"batch"},"cost":13}
	]})")));
	const TCHAR* View=TEXT(R"({"do":"dialogue_view","session":"contract"})");
	const TCHAR* TakeOrder=TEXT(R"({"do":"dialogue_continue","session":"contract","membership":"a","step":2,"offer":1})");
	if (Cut)
	{
		if (!FESGDialogueProvider::Unregister(Provider,Handle) || !P.DB->Reopen()) return false;
		FESGRequest Preview;
		Preview.Scope=TEXT("settlement"); Preview.Issuer=TEXT("alice"); Preview.Request=TEXT("disconnected");
		Preview.Now=31; Preview.bPreview=true; Preview.Input=View;
		const auto Held=P.DB->Run(Preview);
		Preview.Input=TakeOrder;
		const auto Blocked=P.DB->Run(Preview);
		if (!Test.TestTrue(TEXT("Absent optional provider suspends the line and rejects progression"),
			Held.bAccepted && Str(*Parse(Held.Output),TEXT("phase"))==TEXT("suspended") &&
			!Parse(Held.Output)->HasField(TEXT("text")) && !Blocked.bAccepted && Blocked.Reason==TEXT("dialogue_suspended"))) return false;
		Handle=FESGDialogueProvider::Register(Provider,1,TEXT("order_v1"),Generate);
		if (!Handle.IsValid()) return false;
	}
	const auto Restored=P.Send(TEXT("resume_queue"),32,TEXT(R"({"do":"dialogue_restore","session":"contract","step":2,"offer":1,"service_revision":0})"));
	if (!Test.TestTrue(TEXT("No extra draw on resume"),Str(*Restored,TEXT("phase"))==TEXT("waiting") && Calls==ESG::Tests::Calls(1))) return false;
	const auto Ticket=P.Send(TEXT("order"),40,TakeOrder);
	if (!Test.TestTrue(TEXT("Order awaiting settlement"),Str(*Ticket,TEXT("phase"))==TEXT("service") && Int(*Ticket,TEXT("service_revision"))==1)) return false;
	P.Send(TEXT("handoff"),45,TEXT(R"({"do":"dialogue_transfer","session":"contract","step":3,"offer":1,"service_revision":1,"membership":"a","to":"bo"})"));
	P.Send(TEXT("old_controller"),46,C.Bind(TEXT(R"({"do":"dialogue_resume","session":"contract","step":3,"offer":1,"service_revision":1,
		"service":"@desk","operation":"@duty","receipt":"wrong"})")),TEXT("alice"),TEXT("stale_offer"));
	const auto Due=P.Send(TEXT("open_shift"),90,C.Bind(TEXT(R"({"do":"simulation_interval","interval":"shift","from":0,"to":90,
		"overdue":7,"timeline":[{"to":90,"day":1,"due":3},
		{"to":100,"day":1,"due":@cut,"sale":{"gross":100,
		"when":{"ask":"item_count","from":"shelf","item":"@item","stack":"batch","provenance":"crafted","traits":{"crafter":"alice","lot":"batch"},"is":1},
		"actions":[
			{"do":"rule_change","owner":"@buyer","key":"funds","amount":-100},
			{"do":"item_move","from":"shelf","to":"delivery","stack":"batch","count":1},
			{"do":"dialogue_resume","session":"contract","step":3,"offer":2,"service_revision":2,
			 "service":"@desk","operation":"@duty","receipt":"sale_once"},
			@sale]}},
		{"to":200,"day":2,"gross":5,"due":12}]})")).Replace(TEXT("@cut"),*LexToString(C.Commission))
		.Replace(TEXT("@sale"),*Json(*C.Evidence(*C.Sale,TEXT("batch")))),TEXT("bo"));
	if (!Test.TestTrue(TEXT("Previous debt and due wages"),Int(*Due,TEXT("debt"))==10 && Int(*Due,TEXT("sales"))==0)) return false;
	const TCHAR* Collect=TEXT(R"({"do":"simulation_interval","interval":"shift","from":90,"to":100})");
	// A late failure must roll the stock, debit, service receipt and payroll back together.
	const int32 Before=P.Events.Num();
	P.Send(TEXT("no_commit"),100,FString::Printf(TEXT(R"({"do":[%s,{"do":"rule_change","key":"absent","amount":-1}]})"),Collect),TEXT("bo"),TEXT("insufficient"));
	if (P.Events.Num()!=Before) return false;
	const auto Paid=P.Send(TEXT("sale_once"),100,Collect,TEXT("bo"));
	if (!Test.TestTrue(TEXT("Arrears before the day boundary"),Int(*Paid,TEXT("sales"))==1 && Int(*Paid,TEXT("paid"))==10+C.Commission &&
		Int(*Paid,TEXT("income"))==90-C.Commission && Int(*Paid,TEXT("debt"))==0)) return false;
	int32 SaleSeq=0, PaidSeq=0;
	for (int32 I=Before;I<P.Events.Num();++I)
	{
		const auto& E=*P.Events[I]->AsObject();
		if (Str(E,TEXT("event"))==Str(*C.Sale,TEXT("event")) && Str(E,TEXT("copy"))==TEXT("batch"))
		{
			if (SaleSeq || Str(E,TEXT("actor"))!=TEXT("bo")) return false;
			SaleSeq=I+1;
		}
		if (Str(E,TEXT("event"))==TEXT("simulation_boundary") && Bool(E,TEXT("sold")) &&
			Int(E,TEXT("paid"))==C.Commission+10 && Int(E,TEXT("logical_at"))==100) PaidSeq=I+1;
	}
	if (!Test.TestTrue(TEXT("One sale precedes payroll"),SaleSeq>Opening && PaidSeq>SaleSeq)) return false;
	if (Cut && (!P.Restore() || !P.Retry(P.Requests.Num()-1))) return false;
	const auto Observer=P.Send(TEXT("late"),110,TEXT(R"({"do":"dialogue_join","session":"contract","membership":"observer","observer":true})"),TEXT("witness"));
	const int64 DelayedRevision=Int(*P.Receipts.Last()->AsObject(),TEXT("revision"));
	const auto Former=P.Send(TEXT("former"),110,View);
	const auto Successor=P.Send(TEXT("reconnect"),111,TEXT(R"({"do":"dialogue_join","session":"contract","membership":"b"})"),TEXT("bo"));
	if (!Test.TestTrue(TEXT("Receipt only for the new controller"),Str(*Observer,TEXT("phase"))==TEXT("settled") &&
		!Observer->HasField(TEXT("receipt")) && !Former->HasField(TEXT("receipt")) && Str(*Successor,TEXT("receipt"))==TEXT("sale_once"))) return false;
	const auto Closed=P.Send(TEXT("accept"),112,TEXT(R"({"do":"dialogue_continue","session":"contract","membership":"b","step":3,"offer":2,"service_revision":2})"),TEXT("bo"));
	if (!Test.TestTrue(TEXT("Fulfil once"),Str(*Closed,TEXT("outcome"))==TEXT("fulfilled"))) return false;
	// The observer's next poll still names the settlement snapshot when the close arrives first.
	P.Send(TEXT("delayed"),113,View,TEXT("witness"),TEXT("stale_revision"),DelayedRevision);
	const auto Watch=P.Send(TEXT("late_close"),113,View,TEXT("witness"));
	if (!Test.TestTrue(TEXT("Late observer sees completion only"),Str(*Watch,TEXT("phase"))==TEXT("closed") && !Watch->HasField(TEXT("receipt")))) return false;
	const auto Rollover=P.Send(TEXT("day_two"),200,TEXT(R"({"do":"simulation_interval","interval":"shift","from":100,"to":200})"),TEXT("bo"));
	const auto* Days=Obj(*Rollover,TEXT("days"));
	const auto* First=Days ? Obj(*Days,TEXT("1")) : nullptr;
	const auto* Second=Days ? Obj(*Days,TEXT("2")) : nullptr;
	if (!Test.TestTrue(TEXT("Payroll day attribution"),First && Second && Int(*First,TEXT("paid"))==10+C.Commission &&
		Int(*Second,TEXT("paid"))==5 && Int(*Rollover,TEXT("sales"))==1 && Int(*Rollover,TEXT("debt"))==7 &&
		Int(*Rollover,TEXT("paid"))==15+C.Commission && Int(*Rollover,TEXT("income"))==90-C.Commission)) return false;
	for (const auto* Field : {TEXT("paid"),TEXT("sales"),TEXT("debt"),TEXT("income")}) Facts.SetNumberField(Field,Int(*Rollover,Field));

	// The reader starts after both days. Include the pre-expansion sale and the wrong provenance.
	auto Rewound=Parse(C.Order(Opening));
	Rewound->SetNumberField(TEXT("after"),0);
	P.Send(TEXT("rewind"),210,Json(*Rewound),TEXT("alice"),TEXT("reused_evidence"));
	P.Send(TEXT("repeat"),210,C.Order(Opening));
	const auto Part=P.Send(TEXT("history"),211,FString::Printf(TEXT(R"({"do":"quest_advance","run":"current","limit":%lld})"),SaleSeq-Opening-1));
	const auto* Progress=Obj(*Part,TEXT("steps"));
	const auto* Step=Progress ? Obj(*Progress,Str(*C.Sale,TEXT("quest_step_id"))) : nullptr;
	if (!Test.TestTrue(TEXT("Before the live sale"),Step && Int(*Step,TEXT("count"),-1)==0 && Str(*Step,TEXT("status"))==TEXT("open") &&
		Int(*Part,TEXT("cursor"))==SaleSeq-1 && Str(*Part,TEXT("status"))==TEXT("active"))) return false;
	const auto Draft=P.Send(TEXT("draft"),212,TEXT(R"({"do":"quest_recount","run":"current","revision":2,"limit":1})"));
	if (!Test.TestTrue(TEXT("Partial recount"),Draft->HasField(TEXT("recount_cursor")))) return false;
	if (Cut && (!P.DB->Reopen() || !P.Retry(P.Requests.Num()-1))) return false;
	const auto Counted=P.Send(TEXT("verify"),213,TEXT(R"({"do":"quest_recount","run":"current","revision":3,"limit":128})"));
	if (!Test.TestTrue(TEXT("Repaired through exact prior boundary"),Int(*Counted,TEXT("recounted_through"))==SaleSeq-1)) return false;
	const auto Completed=P.Send(TEXT("advance"),214,TEXT(R"({"do":"quest_advance","run":"current","revision":4,"limit":1})"));
	if (!Test.TestTrue(TEXT("Only the crafted delivery counts"),Str(*Completed,TEXT("status"))==TEXT("done") &&
		Int(*Completed,TEXT("cursor"))==SaleSeq && Str(*P.Events.Last()->AsObject(),TEXT("event"))==TEXT("quest_done") &&
		Int(*P.Events.Last()->AsObject(),TEXT("decisive_seq"))==SaleSeq)) return false;
	const TCHAR* Redeem=TEXT(R"({"do":"quest_claim","run":"prior","reward_id":"bonus"})");
	P.Send(TEXT("wrong_claimant"),215,Redeem,TEXT("bo"),TEXT("claim_unavailable"));
	P.Send(TEXT("voucher"),216,Redeem);
	if (Cut && (!P.DB->Reopen() || !P.Retry(P.Requests.Num()-1))) return false;
	P.Send(TEXT("double"),217,Redeem,TEXT("alice"),TEXT("claim_unavailable"));
	const auto Old=P.Send(TEXT("paid_claim"),220,TEXT(R"({"do":"quest_view","run":"prior"})"));
	const auto Current=P.Send(TEXT("new_claim"),220,TEXT(R"({"do":"quest_view","run":"current"})"));
	const auto* PriorReceipts=Obj(*Old,TEXT("receipts"));
	const auto* Claims=Obj(*Current,TEXT("claims"));
	if (!Test.TestTrue(TEXT("Old voucher consumed, new claim retained"),PriorReceipts && Str(*PriorReceipts,TEXT("bonus"))==TEXT("voucher") &&
		Claims && Claims->HasField(TEXT("bonus")) && !Bool(*Claims,TEXT("bonus")))) return false;
	const auto Final=P.Send(TEXT("final"),221,C.Bind(TEXT(R"({"when":{"all":[
		{"ask":"rule_read","owner":"@buyer","key":"funds","is":0},
		{"ask":"rule_read","key":"vouchers","is":3},
		{"ask":"item_count","from":"shelf","item":"materials","is":0},
		{"ask":"item_count","from":"shelf","item":"@item","provenance":"resale","is":1},
		{"ask":"item_count","from":"shelf","item":"@item","provenance":"crafted","is":0}
	]},"do":"item_count","from":"delivery","stack":"batch","item":"@item","provenance":"crafted",
	"traits":{"crafter":"alice","lot":"batch"}})")));
	if (!Test.TestTrue(TEXT("Exact delivery"),Int(*Final,TEXT("count"))==1 && Calls==ESG::Tests::Calls(1))) return false;
	Facts.SetNumberField(TEXT("delivered"),Int(*Final,TEXT("count")));
	Facts.SetNumberField(TEXT("vouchers"),3);
	Facts.SetNumberField(TEXT("buyer_funds"),0);
	Facts.SetNumberField(TEXT("sale_seq"),SaleSeq);
	Facts.SetNumberField(TEXT("payment_seq"),PaidSeq);
	Facts.SetStringField(TEXT("receipt"),Str(*Successor,TEXT("receipt")));
	Facts.SetStringField(TEXT("prior_claim"),Str(*PriorReceipts,TEXT("bonus")));
	Facts.SetBoolField(TEXT("repeat_pending"),!Bool(*Claims,TEXT("bonus")));
	int32 Clerk=0, DayTwo=0, Delivery=0, Credit=0, ClosedAt=0, Reward=0;
	for (const auto& V : P.Events)
	{
		const auto& E=*V->AsObject();
		const auto Name=Str(E,TEXT("event"));
		const int32 Seq=static_cast<int32>(Int(E,TEXT("seq")));
		if (Name==TEXT("item_moved") && Str(E,TEXT("stack"))==TEXT("batch")) { if (Delivery) return false; Delivery=Seq; }
		if (Name==TEXT("simulation_boundary") && Int(E,TEXT("logical_at"))==90 && Int(E,TEXT("debt"))==10) Clerk=Seq;
		if (Name==TEXT("simulation_boundary") && Int(E,TEXT("day"))==2 && Int(E,TEXT("paid"))==5) DayTwo=Seq;
		if (Name==TEXT("dialogue_completed") && Str(E,TEXT("actor"))==TEXT("bo")) { if (ClosedAt) return false; ClosedAt=Seq; }
		if (Name==TEXT("quest_done") && Str(E,TEXT("run"))==TEXT("current")) Credit=Seq;
		if (Name==TEXT("quest_reward_paid") && Str(E,TEXT("run"))==TEXT("prior")) { if (Reward) return false; Reward=Seq; }
	}
	if (!Test.TestTrue(TEXT("Arrears, transfer, sale, pay, acknowledgement, rollover, historical credit and prior redemption"),
		Clerk>0 && Clerk<Delivery && Delivery<SaleSeq && SaleSeq<PaidSeq && PaidSeq<ClosedAt && ClosedAt<DayTwo &&
		DayTwo<Credit && Credit<Reward)) return false;
	return P.Verify(Out);
}

static bool Compare(FAutomationTestBase& Test, const FContract& C, FRow& Case)
{
	auto& Control=Ensure(Case,TEXT("control"));
	auto& Interrupted=Ensure(Case,TEXT("interrupted"));
	if (!Play(Test,C,false,Control) || !Play(Test,C,true,Interrupted)) return false;
	if (!Test.TestTrue(TEXT("Equivalent receipts, logical clocks, events and final facts"),
		Json(Control).Equals(Json(Interrupted),ESearchCase::CaseSensitive))) return false;
	Case.SetNumberField(TEXT("version"),1);
	Case.SetNumberField(TEXT("storage"),Releases().Last().Version);
	auto& Input=Ensure(Case,TEXT("input"));
	Input.SetStringField(TEXT("item"),C.Item);
	Input.SetStringField(TEXT("buyer"),C.Buyer);
	Input.SetStringField(TEXT("desk"),C.Desk);
	Input.SetStringField(TEXT("role"),C.Role);
	Input.SetStringField(TEXT("duty"),C.Duty);
	Input.SetStringField(TEXT("quest"),C.Quest);
	Input.SetObjectField(TEXT("gate"),C.Gate);
	Input.SetObjectField(TEXT("sale"),C.Sale);
	Case.SetObjectField(TEXT("checks"),Parse(TEXT(R"({"retry":true,"reopen":true,"restore":true,"late_observer":true,
		"missing_provider":true,"rollback":true,"handoff":true,"payroll":true,"recount":true,"older_claim":true})")));
	Case.SetObjectField(TEXT("initial"),Parse(TEXT(R"({"materials":2,"resale":1,"buyer_funds":100,"debt":7,"vouchers":0})")));
	Ensure(Case,TEXT("initial")).SetNumberField(TEXT("commission"),C.Commission);
	Case.SetObjectField(TEXT("random"),Parse(TEXT(R"({"dialogue_seed":812,"operator_seed":812,"dialogue_draws":1})")));
	Case.SetStringField(TEXT("clock"),TEXT("host_ms"));
	return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGJourneySettlement,"UnrealExtendedSQLGameplay.Rules.JourneySettlement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGJourneySettlement::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::Settlement;
	for (const auto* Feature : {TEXT("items"),TEXT("simulation"),TEXT("quests")})
		if (!IsFeatureLoaded(Feature)) { AddInfo(TEXT("Requires Items, Simulation, Quests and Dialogue.")); return true; }
	FJsonObject Report;
	FContract Public;
	if (!Compare(*this,Public,Ensure(Report,TEXT("public")))) return false;
	FString Narrative,WorldFile;
	const bool bPrivate=FParse::Value(FCommandLine::Get(),TEXT("ESGNarrativeFixture="),Narrative) &&
		FParse::Value(FCommandLine::Get(),TEXT("ESGWorldFixture="),WorldFile);
	if (bPrivate)
	{
		FContract Private;
		if (!TestTrue(TEXT("Project sale filter, expansion and clerk"),Private.Import(Narrative,WorldFile)) ||
			!Compare(*this,Private,Ensure(Report,TEXT("private")))) return false;
	}
	else AddInfo(TEXT("Supply -ESGNarrativeFixture=<file> and -ESGWorldFixture=<file> for the private comparison."));
	return !HasAnyErrors() && ESG::Tests::WriteJourneyTrace(*this,4,Report);
}
#endif
