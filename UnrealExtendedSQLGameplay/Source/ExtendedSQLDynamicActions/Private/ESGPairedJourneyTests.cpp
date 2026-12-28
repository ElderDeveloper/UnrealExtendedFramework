// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGDynamicCheckpoint.h"
#include "ESGActionView.h"
#include "ESGTransfer.h"
#include "ESGJourneyTrace.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"

namespace ESG::Journeys
{
using EStage = EESGTransferStage;
using FRow = FJsonObject;
using FDatabase = Tests::FSQLFixture;
using FList = TArray<TSharedPtr<FJsonValue>>;

struct FRun
{
	FAutomationTestBase& Test;
	bool Interrupt;
	FList Events, Receipts;
	FRow Facts;
	bool Ok = true;
	int32 Reopens = 0, Retries = 0;
	bool Observer = false, Missing = false;

	FRun(FAutomationTestBase& T, bool Interrupted) : Test(T), Interrupt(Interrupted) {}

	bool Check(bool Value, const FString& Label)
	{
		Ok &= Test.TestTrue(Label, Value);
		return Value;
	}
	void Record(FString Key, FString Scope, int64 Time, const FESGResult& R, FString Failure, FString Input)
	{
		Check(R.bAccepted == Failure.IsEmpty() && R.bTerminal && !R.bReplay && R.Reason == Failure,
			Key + TEXT(" first receipt ") + R.Reason);
		if (!R.bAccepted) Check(R.Events.IsEmpty(), Key + TEXT(" no events on failure"));
		auto Row = MakeShared<FRow>();
		Row->SetStringField(TEXT("issuer"),TEXT("alice"));
		Row->SetObjectField(TEXT("input"),Parse(Input));
		Row->SetNumberField(TEXT("step"),R.Step);
		Row->SetStringField(TEXT("request"),Key);
		Row->SetStringField(TEXT("scope"),Scope);
		Row->SetNumberField(TEXT("at"),Time);
		Row->SetNumberField(TEXT("revision"),R.Revision);
		Row->SetNumberField(TEXT("events"),R.Events.Num());
		Row->SetBoolField(TEXT("accepted"),R.bAccepted);
		Row->SetStringField(TEXT("reason"),R.Reason);
		Row->SetStringField(TEXT("output"),R.Output);
		Receipts.Add(MakeShared<FJsonValueObject>(Row));
		Events.Append(R.Events);
	}
	bool Restore(FDatabase& Db)
	{
		if (!Interrupt) return true;
		++Reopens;
		return Check(Db.Reopen(), TEXT("Reopen existing save"));
	}
	void Compare(const FESGResult& R, const FESGResult& Retry, const FString& Key)
	{
		++Retries;
		Check(Retry.bReplay && Retry.bTerminal && Retry.Events.IsEmpty() && R.Revision == Retry.Revision &&
			R.Step == Retry.Step && R.Output == Retry.Output && R.Reason == Retry.Reason && R.bAccepted == Retry.bAccepted,Key + TEXT(" exact replay"));
	}
	TSharedRef<FRow> Send(FDatabase& Db, FString Key, FString Body, int64 At = 0, FString Failure = {},
		bool Retry = false, FString Scope = TEXT("home"))
	{
		FESGRequest Q;
		Q.Request = Key;
		Q.Issuer = TEXT("alice");
		Q.Scope = Scope;
		Q.Input = Body;
		Q.Now = At;
		auto Reply = Db.Run(Q);
		Record(Key, Scope, At, Reply, Failure, Body);
		if (Retry && Interrupt && Restore(Db)) Compare(Reply,Db.Run(Q),Key);
		return Parse(Reply.Output);
	}
	bool InOrder(std::initializer_list<const TCHAR*> Expected)
	{
		int32 Cursor = 0;
		for (auto Kind : Expected)
		{
			while (Cursor < Events.Num() && Str(*Events[Cursor]->AsObject(),TEXT("event")) != Kind) ++Cursor;
			if (!Check(Cursor < Events.Num(), FString(TEXT("Ordered event ")) + Kind)) return false;
			++Cursor;
		}
		return true;
	}
	bool Match(const FString& Request, std::initializer_list<const TCHAR*> Names)
	{
		int32 First = 0;
		for (const auto& V : Receipts)
		{
			const auto& Receipt = *V->AsObject();
			const int32 Count = int32(Int(Receipt,TEXT("events")));
			if (Str(Receipt,TEXT("request")) == Request)
			{
				FString Actual, Expected;
				for (int32 I = 0; I < Count; ++I) Actual += Str(*Events[First + I]->AsObject(),TEXT("event")) + TEXT(" ");
				for (const auto* Name : Names) Expected += FString(Name) + TEXT(" ");
				return Check(Actual == Expected,Request + TEXT(" events ") + Actual);
			}
			First += Count;
		}
		return Check(false,Request + TEXT(" receipt absent"));
	}
	bool Save(FRow& Pair)
	{
		auto Out = MakeShared<FRow>();
		Out->SetArrayField(TEXT("events"),Events);
		Out->SetArrayField(TEXT("receipts"),Receipts);
		Out->SetObjectField(TEXT("facts"),Clone(Facts));
		Pair.SetObjectField(Interrupt ? TEXT("interrupted") : TEXT("control"),Out);
		if (Interrupt)
		{
			Pair.SetNumberField(TEXT("reopen_count"),Reopens);
			Pair.SetNumberField(TEXT("retry_count"),Retries);
			auto& Checks = Ensure(Pair,TEXT("checks"));
			Checks.SetBoolField(TEXT("retry"),Retries > 0);
			Checks.SetBoolField(TEXT("reopen"),Reopens > 0);
			Checks.SetBoolField(TEXT("late_observer"),Observer);
			Checks.SetBoolField(TEXT("missing_provider"),Missing);
			Check(Retries && Reopens && Observer && Missing,TEXT("All perturbations exercised"));
			Check(Json(*Out) == Json(Ensure(Pair,TEXT("control"))),TEXT("Ordered events, receipts and final facts match control"));
		}
		return Ok;
	}
};

static const FRow* Child(const FRow* Parent, const TCHAR* Key)
{
	return Parent ? Obj(*Parent,Key) : nullptr;
}

static bool Workshop(FRun& Run, const FRow& Catalog, FRow& Pair)
{
	FDatabase Home(Run.Test), Host(Run.Test);
	if (!Home.Open() || !Host.Open()) return false;
	const auto Part = Str(Catalog,TEXT("object")), Fee = Str(Catalog,TEXT("item")), Ward = Str(Catalog,TEXT("key"));
	const auto* Stock = Obj(Catalog,TEXT("stock"));
	if (!Run.Check(Id(Part) && Id(Fee) && Id(Ward) && Stock,TEXT("Workshop identities"))) return false;
	auto Pricing = Parse(TEXT(R"({"level":1,"bars":2,"gold":20,"chance":0.7})"));
	if (const auto* Upgrade = Obj(Catalog,TEXT("upgrade"))) Pricing = Clone(*Upgrade);
	const int64 Level = Int(*Pricing,TEXT("level")), Bars = Int(*Pricing,TEXT("bars")), Gold = Int(*Pricing,TEXT("gold"));
	if (!Run.Check(Level > 0 && Level < 64 && Bars > 0 && Bars < 5 && Gold > 0 && Gold <= 1000000,TEXT("Eligible protected recipe"))) return false;
	const int64 PaidCost = 17 * Bars / 5;
	Pair.SetObjectField(TEXT("upgrade"),Pricing);
	if (Catalog.HasField(TEXT("digest"))) Pair.SetStringField(TEXT("catalog_digest"),Str(Catalog,TEXT("digest")));
	auto Define = Parse(TEXT(R"({"do":"item_define"})"));
	Define->SetStringField(TEXT("item"),Part);
	if (const auto* Imported = Obj(Catalog,TEXT("target"))) Define = Clone(*Imported);
	if (!Run.Check(Str(*Define,TEXT("item")) == Part && Str(*Define,TEXT("do")) == TEXT("item_define"),TEXT("Target definition"))) return false;
	auto Format = [&](const FString& Text){ return Text.Replace(TEXT("part_id"),*Part).Replace(TEXT("fee_id"),*Fee).Replace(TEXT("ward_id"),*Ward); };
	auto Setup = Parse(Format(TEXT(R"({"do":[
		{"do":"item_container_add","container":"bag","owner":"alice","slots":6},
		{"do":"item_container_add","container":"tray","owner":"alice","slots":2},
		{"do":"item_container_add","container":"safe","owner":"alice","slots":1},
		{"do":"rule_fact","key":"gold"},
		{"do":"item_give","item":"part_id","stack":"blade","to":"bag","slot":0,"quality":1},
		{"do":"item_give","item":"fee_id","stack":"lot","to":"bag","count":5,"cost":17,"quality":2,"variant":"fine","state":{"maker":"smith"}},
		{"do":"item_give","item":"ward_id","stack":"ward","to":"bag","cost":4,"bound":"alice"},
		{"do":"item_give","item":"part_id","stack":"block","to":"tray"}]})")));
	FList Steps;
	for (const auto& Entry : Arr(*Stock,TEXT("do")))
	{
		const auto& Def = *Entry->AsObject();
		if (Str(Def,TEXT("do")) == TEXT("item_define") && (Str(Def,TEXT("item")) == Fee || Str(Def,TEXT("item")) == Ward))
			Steps.Add(Entry);
	}
	if (!Run.Check(Steps.Num() == 2,TEXT("Imported charge and protection definitions"))) return false;
	Steps.Add(MakeShared<FJsonValueObject>(Define));
	for (const auto& V : Arr(*Setup,TEXT("do")))
	{
		auto& Row = *V->AsObject();
		if (Str(Row,TEXT("stack")) == TEXT("blade")) Row.SetNumberField(TEXT("quality"),Level);
		if (Str(Row,TEXT("do")) == TEXT("rule_fact")) Row.SetNumberField(TEXT("value"),Gold);
	}
	Steps.Append(Arr(*Setup,TEXT("do")));
	Setup->SetArrayField(TEXT("do"),Steps);
	Pair.SetObjectField(TEXT("initial"),Setup);
	Pair.SetStringField(TEXT("random"),TEXT("item_attempt_v1 seed 17, no draw before disconnect or forfeiture"));
	Pair.SetNumberField(TEXT("version"),1);
	auto Payment = Parse(Format(TEXT(R"({"do":[{"do":"rule_change","key":"gold"},
		{"do":"item_attempt_start","attempt":"network","seed":17,"deadline":1000,"stack":"blade","failure":"destroy",
		"fee":{"from":"bag","item":"fee_id","variant":"fine"},"protection":{"item":"ward_id","from":"bag"}}]})")));
	auto& AttemptPlan = *Arr(*Payment,TEXT("do")).Last()->AsObject();
	Ensure(AttemptPlan,TEXT("fee")).SetNumberField(TEXT("count"),Bars);
	AttemptPlan.SetNumberField(TEXT("chance"),Num(*Pricing,TEXT("chance")));
	Arr(*Payment,TEXT("do"))[0]->AsObject()->SetNumberField(TEXT("amount"),-Gold);
	const auto Pay = Json(*Payment);
	Run.Send(Home,TEXT("setup"),Json(*Setup));
	Run.Send(Home,TEXT("pay"),Pay,0,{},true);
	Run.Match(TEXT("pay"),{TEXT("fact_changed"),TEXT("item_taken"),TEXT("item_taken"),TEXT("item_attempt_started"),TEXT("item_lost"),TEXT("item_lost")});
	const auto Lost = Run.Send(Home,TEXT("disconnect"),TEXT(R"({"do":"item_attempt_end","attempt":"network","disconnect":true})"),0,{},true);
	if (!Run.Check(Str(*Lost,TEXT("status")) == TEXT("refund_due") && !Lost->HasField(TEXT("draw")),TEXT("No draw"))) return false;

	FESGTransfer T;
	T.Player = TEXT("alice");
	T.Character = TEXT("pilot");
	T.Origin = TEXT("home");
	T.Destination = TEXT("harbor");
	T.TransferId = TEXT("trip");
	T.Catalog = TEXT("catalog_1");
	T.Checkpoint = T.ProfileRevision = 1;
	FESGResult Confirmed;
	FESGTransferPolicy Policy;
	Policy.Trust = [](const FESGTransfer& Step){ return Step.Player == TEXT("alice") && Step.Character == TEXT("pilot") && Step.Catalog == TEXT("catalog_1"); };
	Policy.Disclose = [](const FESGTransfer&){ return true; };
	Policy.CommittedSource = [&Confirmed](const FESGTransfer&, FESGResult& Out){ Out = Confirmed; return true; };
	Policy.Versions = {{TEXT("item"),1},{TEXT("claim"),1}};
	Policy.Prepare = [&](const FESGTransfer& Step, const FRow& State, FRow& Records, FRow& Plan)
	{
		const auto* Items = Obj(State,TEXT("items"));
		const auto* Target = Child(Child(Items,TEXT("stacks")),TEXT("blade"));
		const auto* Attempt = Child(Child(Items,TEXT("attempts")),TEXT("network"));
		if (Step.Stage == EStage::Depart)
		{
			if (!Target || !Attempt || Str(*Attempt,TEXT("status")) != TEXT("refund_due") || Arr(*Attempt,TEXT("escrow")).Num() != 2) return false;
			const auto& Slices = Arr(*Attempt,TEXT("escrow"));
			const auto* Paid = Obj(*Slices[0]->AsObject(),TEXT("piece"));
			const auto* Protected = Obj(*Slices[1]->AsObject(),TEXT("piece"));
			const auto* Wallet = Child(Child(Obj(State,TEXT("rules")),TEXT("facts")),TEXT("alice"));
			if (!Wallet || Int(*Wallet,TEXT("gold"),-1) != 0 || !Paid || !Protected ||
				Str(*Paid,TEXT("item")) != Fee || Int(*Paid,TEXT("count")) != Bars ||
				Int(*Paid,TEXT("cost")) != PaidCost || Str(*Paid,TEXT("variant")) != TEXT("fine") ||
				Str(*Slices[1]->AsObject(),TEXT("stack")) != TEXT("ward") || Str(*Protected,TEXT("item")) != Ward ||
				Str(*Protected,TEXT("bound")) != TEXT("alice") || Int(*Protected,TEXT("cost")) != 4) return false;
			Records = *Parse(TEXT(R"({"blade":{"owner":"pilot","kind":"item","version":1},
				"refund":{"owner":"pilot","kind":"claim","payment":"paid","claim":"network","version":1,"refs":["blade"]}})"));
			Ensure(Records,TEXT("blade")).SetObjectField(TEXT("data"),Clone(*Target));
			Ensure(Records,TEXT("refund")).SetObjectField(TEXT("data"),Clone(*Attempt));
			Ensure(Records,TEXT("refund")).SetNumberField(TEXT("gold"),Gold);
			Plan = *Parse(TEXT(R"({"do":[{"do":"item_move","from":"bag","to":"safe","stack":"blade"}]})"));
			return true;
		}
		const auto* Payload = Child(Obj(Records,TEXT("blade")),TEXT("data"));
		const auto* Refund = Child(Obj(Records,TEXT("refund")),TEXT("data"));
		if (!Payload || !Refund || Str(*Payload,TEXT("item")) != Part || Int(*Payload,TEXT("quality")) != Level) return false;
		if (Step.Stage == EStage::Admit)
		{
			if (Target) return false;
			Plan = *Parse(Format(TEXT(R"({"do":[{"do":"item_container_add","container":"visit","owner":"alice","slots":1},
				{"do":"item_define","item":"part_id"},{"do":"item_give","item":"part_id","stack":"blade","to":"visit","quality":1}]})")));
			*Arr(Plan,TEXT("do"))[1]->AsObject() = *Clone(*Define);
			Arr(Plan,TEXT("do")).Last()->AsObject()->SetNumberField(TEXT("quality"),Int(*Payload,TEXT("quality")));
			return true;
		}
		if (!Target || Str(*Target,TEXT("item")) != Part || Int(*Target,TEXT("quality")) != Int(*Payload,TEXT("quality"))) return false;
		if (Step.Stage == EStage::Visit)
			Plan = *Parse(TEXT(R"({"do":[{"do":"item_inspect","stack":"blade"},{"do":"rule_fact","key":"checked","value":1}]})"));
		else if (Step.Stage == EStage::Export)
			Plan = *Parse(TEXT(R"({"do":[{"do":"item_take","stack":"blade","from":"visit"}]})"));
		else if (Step.Stage == EStage::Return)
		{
			if (!Attempt || Json(*Refund) != Json(*Attempt) || Int(*Payload,TEXT("birth")) != Int(*Target,TEXT("birth"))) return false;
			Plan = *Parse(TEXT(R"({"do":[{"do":"item_move","from":"safe","to":"bag","stack":"blade"}]})"));
		}
		else return false;
		return true;
	};
	Policy.SettleClaim = [Gold](const FESGTransfer&, const FRow& Claim, FRow& Plan)
	{
		if (Str(Claim,TEXT("claim")) != TEXT("network") || Str(Claim,TEXT("payment")) != TEXT("paid") || Int(Claim,TEXT("gold")) != Gold) return false;
		Plan = *Parse(TEXT(R"({"do":[{"do":"rule_change","key":"gold"},{"do":"item_attempt_end","attempt":"network","to":"tray"}]})"));
		Arr(Plan,TEXT("do"))[0]->AsObject()->SetNumberField(TEXT("amount"),Gold);
		return true;
	};
	auto Transfer = [&](FDatabase& Db)
	{
		auto Out = MakeShared<FESGResult>();
		SubmitTransfer(Db.Db.ToSharedRef(),T,Policy,[Out](FESGResult R){ *Out = MoveTemp(R); });
		Db.Drain();
		return *Out;
	};
	auto Step = [&](FDatabase& Db, EStage Stage, FString Name, FString Expected = {})
	{
		T.Stage = Stage;
		T.Request = Name;
		auto R = Transfer(Db);
		FRow Input;
		Input.SetStringField(TEXT("do"),TEXT("rule_transfer"));
		Input.SetStringField(TEXT("transfer"),T.TransferId);
		Input.SetStringField(TEXT("character"),T.Character);
		Input.SetStringField(TEXT("catalog"),T.Catalog);
		Input.SetStringField(TEXT("origin"),T.Origin);
		Input.SetStringField(TEXT("destination"),T.Destination);
		Input.SetStringField(TEXT("payload"),T.Payload);
		Input.SetNumberField(TEXT("stage"),static_cast<uint8>(Stage));
		Input.SetNumberField(TEXT("writer"),T.Writer);
		Input.SetNumberField(TEXT("sequence"),T.Sequence);
		Input.SetNumberField(TEXT("checkpoint"),T.Checkpoint);
		Input.SetNumberField(TEXT("profile_revision"),T.ProfileRevision);
		Run.Record(Name,&Db == &Home ? T.Origin : T.Destination,0,R,Expected,Json(Input));
		if (Run.Interrupt && Run.Restore(Db)) Run.Compare(R,Transfer(Db),Name);
		return R;
	};
	Confirmed = Step(Home,EStage::Depart,TEXT("depart"));
	if (!Run.Ok) return false;
	const auto HomeWriter = Int(*Parse(Confirmed.Output),TEXT("writer"));
	T.Payload = Str(*Parse(Confirmed.Output),TEXT("payload"));
	const auto Original = T.Payload;
	Run.Facts.SetObjectField(TEXT("paid_projection"),Parse(Original));
	if (Run.Interrupt)
	{
		T.Stage = EStage::Admit;
		T.Request = TEXT("unavailable");
		Policy.Versions.Remove(TEXT("claim"));
		const auto Missing = Transfer(Host);
		Policy.Versions.Add(TEXT("claim"),1);
		Run.Missing = Run.Check(Missing.Reason == TEXT("incompatible_projection") && Missing.Events.IsEmpty(),TEXT("No unsupported admission"));
	}
	const auto Welcome = Step(Host,EStage::Admit,TEXT("admit"));
	if (!Run.Ok) return false;
	T.Writer = Int(*Parse(Welcome.Output),TEXT("writer"));
	T.Payload.Reset();
	T.Sequence = 1;
	Step(Host,EStage::Visit,TEXT("visit"));
	T.Checkpoint = T.ProfileRevision = 2;
	Confirmed = Step(Host,EStage::Export,TEXT("export"));
	if (!Run.Ok) return false;
	if (Run.Interrupt)
	{
		Policy.Disclose = [](const FESGTransfer&){ return false; };
		const auto Hidden = Transfer(Host);
		Policy.Disclose = [](const FESGTransfer&){ return true; };
		Run.Observer = Run.Check(Hidden.bReplay && Hidden.Output.IsEmpty() && Hidden.Reason == TEXT("private") && Hidden.Events.IsEmpty(),TEXT("Late observer cannot recover private transfer"));
		Run.Compare(Confirmed,Transfer(Host),T.Request);
	}
	T.Payload = Str(*Parse(Confirmed.Output),TEXT("payload"));
	Run.Check(!Original.IsEmpty() && T.Payload == Original,TEXT("Host returned exact target, fee and protection payload"));
	T.Writer = HomeWriter;
	const auto Blocked = Step(Home,EStage::Return,TEXT("blocked"),TEXT("no_room"));
	const auto Still = Run.Send(Home,TEXT("pending"),TEXT(R"({"do":"item_attempt_status","attempt":"network"})"));
	const auto Kept = Run.Send(Home,TEXT("locked"),TEXT(R"({"do":"item_inspect","stack":"blade"})"));
	const auto Empty = Run.Send(Home,TEXT("unpaid"),TEXT(R"({"do":"rule_read","key":"gold"})"));
	Run.Check(Int(*Empty,TEXT("value"),-1) == 0,TEXT("Blocked refund also rolled back the gold"));
	Run.Check(Str(*Still,TEXT("status")) == TEXT("refund_due") && Str(*Kept,TEXT("container")) == TEXT("safe"),TEXT("Blocked refund rolled back the entire return"));
	Run.Send(Home,TEXT("free"),TEXT(R"({"do":"item_take","stack":"block","from":"tray"})"));
	if (Run.Interrupt) Run.Compare(Blocked,Transfer(Home),T.Request);
	const auto Back = Step(Home,EStage::Return,TEXT("return"));
	if (!Run.Check(Back.bAccepted && Int(*Parse(Back.Output),TEXT("source_revision")) == Confirmed.Revision,TEXT("Committed export settled once"))) return false;
	Run.Match(TEXT("depart"),{TEXT("item_moved"),TEXT("transfer_changed")});
	Run.Match(TEXT("visit"),{TEXT("fact_changed"),TEXT("transfer_changed")});
	Run.Match(TEXT("export"),{TEXT("item_taken"),TEXT("item_lost"),TEXT("transfer_changed")});
	Run.Match(TEXT("blocked"),{});
	Run.Match(TEXT("return"),{TEXT("item_moved"),TEXT("fact_changed"),TEXT("item_attempt_refunded"),TEXT("item_gained"),TEXT("item_gained"),TEXT("transfer_changed")});
	const auto Collected = Run.Send(Home,TEXT("collected"),TEXT(R"({"do":"item_attempt_status","attempt":"network"})"));
	Run.Facts.SetObjectField(TEXT("claim"),Collected);
	Run.Check(Str(*Collected,TEXT("status")) == TEXT("refunded") && !Collected->HasField(TEXT("draw")),TEXT("Claim refunded without a draw"));
	Run.Send(Home,TEXT("again"),TEXT(R"({"do":"item_attempt_end","attempt":"network","to":"tray"})"),0,TEXT("settled"));
	auto Inspect = [&](const FString& Stack)
	{
		auto Result = Run.Send(Home,TEXT("inspect_") + Stack,TEXT("{\"do\":\"item_inspect\",\"stack\":\"") + Stack + TEXT("\"}"));
		Run.Facts.SetObjectField(Stack,Result);
		return Result;
	};
	auto Blade = Inspect(TEXT("blade")), Seal = Inspect(TEXT("ward")), Lot = Inspect(TEXT("lot")), Repaid = Inspect(TEXT("stack_1"));
	const auto Wallet = Run.Send(Home,TEXT("wallet"),TEXT(R"({"do":"rule_read","key":"gold"})"));
	Run.Check(Int(*Wallet,TEXT("value")) == Gold,TEXT("Original gold refunded once"));
	Run.Facts.SetNumberField(TEXT("gold"),Int(*Wallet,TEXT("value")));
	Run.Check(Str(*Blade,TEXT("container")) == TEXT("bag") && Int(*Blade,TEXT("quality")) == Level,TEXT("Portable target returned"));
	Run.Check(Str(*Seal,TEXT("container")) == TEXT("tray") && Str(*Seal,TEXT("item")) == Ward && Int(*Seal,TEXT("count")) == 1 &&
		Str(*Seal,TEXT("bound")) == TEXT("alice") && Int(*Seal,TEXT("cost")) == 4,TEXT("One bound protection restored"));
	Run.Check(Int(*Lot,TEXT("count")) == 5 - Bars && Int(*Lot,TEXT("cost")) == 17 - PaidCost && Int(*Repaid,TEXT("count")) == Bars &&
		Int(*Repaid,TEXT("cost")) == PaidCost && Int(*Repaid,TEXT("quality")) == 2 && Str(*Repaid,TEXT("variant")) == TEXT("fine") &&
		Str(Ensure(*Repaid,TEXT("state")),TEXT("maker")) == TEXT("smith"),TEXT("Exact fee pieces restored"));
	Run.Send(Home,TEXT("setup_moved"),Json(*Setup),0,{},false,TEXT("moved"));
	Run.Send(Home,TEXT("pay_moved"),Pay,0,{},false,TEXT("moved"));
	Run.Send(Home,TEXT("move"),TEXT(R"({"do":"item_move","stack":"blade","from":"bag","to":"safe"})"),0,{},false,TEXT("moved"));
	auto Moved = Run.Send(Home,TEXT("moved_end"),TEXT(R"({"do":"item_attempt_end","attempt":"network","disconnect":true})"),0,{},true,TEXT("moved"));
	Run.Facts.SetObjectField(TEXT("moved"),Moved);
	Run.Check(Str(*Moved,TEXT("status")) == TEXT("forfeited") && Str(*Moved,TEXT("reason")) == TEXT("target_changed") && !Moved->HasField(TEXT("draw")),TEXT("Changed custody stopped roll"));
	Run.InOrder({TEXT("item_attempt_started"),TEXT("item_attempt_refund_due"),TEXT("item_moved"),TEXT("transfer_changed"),
		TEXT("transfer_changed"),TEXT("transfer_changed"),TEXT("transfer_changed"),TEXT("item_moved"),TEXT("item_attempt_refunded"),
		TEXT("transfer_changed"),TEXT("item_attempt_started"),TEXT("item_moved"),TEXT("item_attempt_forfeited")});
	return Run.Save(Pair);
}

struct FBuild
{
	TSharedRef<FRow> Nodes = MakeShared<FRow>();
	TSharedRef<FRow> Answer = MakeShared<FRow>();
	FString Grant, Target;
	int64 Power = 18, Bonus = 9, Ammo = 8, Lock = 750, Interval = 250;
};

static bool Import(const FRow& Atlas, const FRow& Actions, FBuild& Build)
{
	const auto* All = Obj(Atlas,TEXT("nodes"));
	const auto& Cases = Arr(Atlas,TEXT("cases"));
	Build.Grant = Str(Atlas,TEXT("grant"));
	if (!All || !Obj(*All,Build.Grant) || Cases.IsEmpty() || Cases[0]->Type != EJson::Object ||
		Int(*Cases[0]->AsObject(),TEXT("offset"),-1) != 0 || Int(Actions,TEXT("version")) != 2) return false;
	const auto* Answers = Obj(*Cases[0]->AsObject(),TEXT("answers"));
	if (!Answers) return false;
	// Keep both alternatives for a nontrivial destination. Check the resulting
	// purchase against the independent whole-catalog answer from the adapter.
	TArray<FString> Keys;
	Answers->Values.GetKeys(Keys);
	Keys.Sort();
	for (const auto& Key : Keys)
	{
		const auto* Answer = Obj(*Answers,Key);
		const auto* Target = Obj(*All,Key);
		if (!Answer || !Target || Arr(*Answer,TEXT("path")).Num() < 4 || Arr(*Target,TEXT("from")).Num() != 2) continue;
		Build.Target = Key;
		Build.Answer = Clone(*Answer);
		TSet<FString> Selected;
		Selected.Add(Build.Grant);
		Selected.Add(Key);
		for (const auto& Link : Arr(*Target,TEXT("from")))
		{
			const auto* Alternative = Obj(*Answers,Link->AsString());
			if (!Alternative) return false;
			for (const auto& Leg : Arr(*Alternative,TEXT("path"))) Selected.Add(Leg->AsString());
		}
		for (const auto& Name : Selected)
		{
			const auto* Raw = Obj(*All,Name);
			if (!Raw) return false;
			auto Node = Clone(*Raw);
			FList Links;
			for (const auto& Link : Arr(*Raw,TEXT("from")))
				if (Selected.Contains(Link->AsString())) Links.Add(Link);
			Node->SetArrayField(TEXT("from"),Links);
			Build.Nodes->SetObjectField(Name,Node);
		}
		break;
	}
	if (Build.Target.IsEmpty()) return false;
	for (const auto& Item : Arr(Actions,TEXT("programs")))
	{
		if (Item->Type != EJson::Object) return false;
		const auto& Graph = *Item->AsObject();
		const auto* Stats = Child(Obj(Graph,TEXT("params")),TEXT("stats"));
		const auto& Branches = Arr(Graph,TEXT("children"));
		if (!Stats || Branches.IsEmpty() || Branches[0]->Type != EJson::Object) continue;
		const auto* Data = Child(Obj(*Branches[0]->AsObject(),TEXT("params")),TEXT("data"));
		if (!Data || !Data->HasField(TEXT("scope_mark_seconds"))) continue;
		const double Rate = Num(*Stats,TEXT("fire_rate"));
		if (Rate < .5 || Rate > 100) return false;
		Build.Interval = FMath::RoundToInt64(1000. / Rate);
		Build.Power = Int(*Stats,TEXT("damage"));
		Build.Ammo = Int(*Stats,TEXT("clip_size"));
		Build.Lock = FMath::RoundToInt64(1000. * Num(*Data,TEXT("scope_mark_seconds")));
		Build.Bonus = FMath::RoundToInt64(Build.Power * (Num(*Data,TEXT("scope_mark_scale")) - 1.));
		return Build.Ammo > 1 && Build.Power > 0 && Build.Bonus > 0 && Build.Lock > 0 && Build.Lock < 2500;
	}
	return false;
}

static bool Research(FRun& Run, const FBuild& B, FRow& Pair)
{
	FDatabase Db(Run.Test);
	if (!Db.Open()) return false;
	const int64 Price = Int(*B.Answer,TEXT("cost"));
	const int64 Fired = B.Lock + 200, Denied = Fired + B.Interval;
	auto Track = Parse(TEXT(R"({"do":"progression_open","track":"research"})"));
	Track->SetObjectField(TEXT("nodes"),Clone(*B.Nodes));
	auto& Target = Ensure(Ensure(*Track,TEXT("nodes")),B.Target);
	Target.SetArrayField(TEXT("on_buy"),Arr(*Parse(TEXT(R"({"steps":[
		{"do":"dynamic_set_source","source":"rank","revision":0,"grants":{"training":1}}]})")),TEXT("steps")));
	Pair.SetNumberField(TEXT("version"),1);
	Pair.SetStringField(TEXT("random"),TEXT("activation seed 41, deterministic stat edits and split"));
	auto& Initial = Ensure(Pair,TEXT("initial"));
	Initial.SetObjectField(TEXT("track"),Track);
	Initial.SetNumberField(TEXT("wallet"),Price + 20);
	Initial.SetNumberField(TEXT("ammo"),B.Ammo);
	Initial.SetStringField(TEXT("grant"),B.Grant);
	Initial.SetObjectField(TEXT("reference"),B.Answer);
	Run.Send(Db,TEXT("open"),Json(*Track));
	auto Grant = Parse(TEXT(R"({"do":"progression_grant","track":"research","revision":0,"source":"initial"})"));
	Grant->SetStringField(TEXT("node"),B.Grant);
	Run.Send(Db,TEXT("grant"),Json(*Grant));
	auto Funds = Parse(TEXT(R"({"do":"rule_fact","key":"gold"})"));
	Funds->SetNumberField(TEXT("value"),Price + 20);
	Run.Send(Db,TEXT("fund"),Json(*Funds));
	auto Ask = Parse(TEXT(R"({"do":"progression_quote","track":"research"})"));
	Ask->SetStringField(TEXT("node"),B.Target);
	const auto Quote = Run.Send(Db,TEXT("quote"),Json(*Ask));
	const auto& Path = Arr(*Quote,TEXT("path"));
	const auto& Expected = Arr(*B.Answer,TEXT("path"));
	if (!Run.Check(Int(*Quote,TEXT("total")) == Price && Path.Num() == Expected.Num() && Path.Num() >= 2,TEXT("Cheapest route cost"))) return false;
	for (int32 I = 0; I < Path.Num(); ++I)
		Run.Check(Path[I]->AsString() == Expected[I]->AsString(),TEXT("Cheapest route leg"));
	auto Buy = Clone(*Quote);
	Buy->SetStringField(TEXT("do"),TEXT("progression_buy"));
	Buy->SetStringField(TEXT("track"),TEXT("research"));
	auto Bought = Run.Send(Db,TEXT("purchase"),Json(*Buy),0,{},true);
	Run.Check(Int(*Bought,TEXT("total")) == Price && Int(*Bought,TEXT("balance_after")) == 20,TEXT("Exact debit"));
	Run.Facts.SetObjectField(TEXT("purchase"),Bought);
	Run.Send(Db,TEXT("equipment"),TEXT(R"({"do":[{"do":"rule_fact","key":"energy","value":1},
		{"do":"dynamic_set_source","source":"tool","revision":0,"grants":{"lens":1}},
		{"do":"dynamic_set_source","source":"charm","revision":0,"grants":{"focus":1}}]})"));
	auto Bind = Parse(TEXT(R"({"do":"dynamic_checkpoint_bind","resource":"ammo","source":"probe","revision":7,"window_ms":100})"));
	Bind->SetNumberField(TEXT("units"),B.Ammo);
	FESGRequest Request;
	Request.Scope = TEXT("home");
	Request.Issuer = TEXT("alice");
	Request.Request = TEXT("bind");
	Request.Input = Json(*Bind);
	const auto Bound = Db.Run(Request);
	Run.Record(Request.Request,Request.Scope,0,Bound,{},Request.Input);
	auto Cost = FESGDynamicCheckpoint::Restore(Bound);
	if (!Run.Check(Cost.IsValid(),TEXT("Restored checkpoint writer"))) return false;
	const auto Start = Parse(TEXT(R"({"do":"dynamic_start","activation":"first","action":"survey","seed":41,"held_until":5000,
		"input_slot":"tool","input_generation":3,"sequence":1,"candidates":{"alpha":1,"pooled":1},
		"definition":{"targets":true,"pulses":4,"costs":[{"do":"rule_change","key":"energy","amount":-1}],
		"root":{"type":"action","id":"core","shared":true,"params":{"do":"rule_change","owner":"$target","key":"signal"}},
		"modifiers":{
			"training":{"ops":[{"op":"stat","target":{"id":"core"}}]},
			"lens":{"ops":[{"op":"stat","target":{"id":"core"},"value":2}]},
			"focus":{"ops":[{"op":"stat","target":{"id":"core"},"value":1}]}
		}}})"));
	auto& Definition = Ensure(*Start,TEXT("definition"));
	Definition.SetNumberField(TEXT("lock_ms"),B.Lock);
	Definition.SetNumberField(TEXT("warmup"),Fired);
	Definition.SetNumberField(TEXT("interval"),B.Interval);
	Ensure(Ensure(Definition,TEXT("root")),TEXT("params")).SetNumberField(TEXT("amount"),B.Power);
	auto& Training = Ensure(Ensure(Definition,TEXT("modifiers")),TEXT("training"));
	Arr(Training,TEXT("ops"))[0]->AsObject()->SetNumberField(TEXT("value"),B.Bonus);
	Initial.SetObjectField(TEXT("activation"),Start);
	if (Run.Interrupt)
	{
		Request.Request = TEXT("optional");
		// Isolate the absent handler to the effect so the price itself remains well-formed.
		auto Unsupported = Clone(*Start);
		auto& Node = Ensure(Ensure(*Unsupported,TEXT("definition")),TEXT("root"));
		Ensure(Node,TEXT("params")).SetStringField(TEXT("do"),TEXT("missing_provider"));
		Request.Input = Json(*Unsupported);
		const auto Failure = Db.Run(Request);
		Run.Missing = Run.Check(Failure.bTerminal && !Failure.bAccepted && Failure.Events.IsEmpty() &&
			Failure.Reason == TEXT("invalid_graph") && Failure.Revision == Bound.Revision,TEXT("Missing handler cannot consume an activation"));
		if (!Run.Restore(Db)) return false;
		Run.Compare(Failure,Db.Run(Request),Request.Request);
	}
	Run.Send(Db,TEXT("start"),Json(*Start),0,{},true);
	Run.Send(Db,TEXT("second"),TEXT(R"({"do":"dynamic_update_targets","activation":"first","revision":1,"input_generation":3,"candidates":{"alpha":1,"beta":2,"pooled":1}})"),100);
	Run.Send(Db,TEXT("third"),TEXT(R"({"do":"dynamic_update_targets","activation":"first","revision":2,"input_generation":3,"candidates":{"alpha":1,"beta":2,"gamma":3,"pooled":1}})"),200,{},true);
	Run.Send(Db,TEXT("remove"),TEXT(R"({"do":"dynamic_set_source","source":"charm","revision":1,"grants":{}})"),200);
	const auto Pulse = Run.Send(Db,TEXT("fire"),TEXT(R"({"do":"dynamic_settle_pulse","activation":"first","ordinal":1,"revision":3,
		"input_generation":3,"candidates":{"alpha":1,"beta":2,"gamma":3,"pooled":2}})"),Fired,{},true);
	if (!Run.Check(Int(*Pulse,TEXT("settled")) == 1 && Cost->Spend(1,Fired),TEXT("One paid pulse and checkpoint debit"))) return false;
	auto Saved = MakeShared<FESGResult>();
	auto Accept = [Saved](FESGResult Result){ *Saved = MoveTemp(Result); };
	FESGRequest Check;
	Check.Now = Fired;
	Check.Request = TEXT("flush");
	if (!Run.Check(Cost->Flush(Db.Db.ToSharedRef(),Check,TEXT(""),Accept),TEXT("Flush started"))) return false;
	Check.Request = TEXT("swap");
	Run.Check(Cost->IsBusy() && !Cost->Flush(Db.Db.ToSharedRef(),Check,TEXT("next"),Accept),TEXT("Swap cannot pass a pending flush"));
	Db.Drain();
	auto Write = Parse(TEXT(R"({"do":"dynamic_checkpoint_write","source":"probe","resource":"ammo","generation":1,"base":7,"revision":8})"));
	Write->SetNumberField(TEXT("units"),B.Ammo - 1);
	Run.Record(TEXT("flush"),TEXT("home"),Fired,*Saved,{},Json(*Write));
	if (!Run.Check(Cost->Flush(Db.Db.ToSharedRef(),Check,TEXT("next"),Accept),TEXT("Retry swap after checkpoint"))) return false;
	Run.Check(!Cost->Spend(1,Fired),TEXT("Handoff freezes old source"));
	Db.Drain();
	Write->SetStringField(TEXT("handoff"),TEXT("next"));
	Write->SetNumberField(TEXT("base"),8);
	Run.Record(TEXT("swap"),TEXT("home"),Fired,*Saved,{},Json(*Write));
	if (!Run.Restore(Db)) return false;
	if (Run.Interrupt)
	{
		Request.Request = Check.Request;
		Request.Now = Fired;
		Request.Input = Json(*Write);
		Run.Compare(*Saved,Db.Run(Request),Check.Request);
	}
	Run.Send(Db,TEXT("short"),TEXT(R"({"do":"dynamic_settle_pulse","activation":"first","ordinal":2,"revision":4,
		"input_generation":3,"candidates":{"alpha":1}})"),Denied,TEXT("insufficient"),true);
	const auto Skipped = Run.Send(Db,TEXT("skip"),TEXT(R"({"do":"dynamic_reject_pulse","activation":"first","ordinal":2,"revision":4,"input_generation":3})"),Denied,{},true);
	Run.Check(Str(*Skipped,TEXT("phase")) == TEXT("active") && Int(*Skipped,TEXT("due")) == Denied + B.Interval,TEXT("Rejection retained cadence and hold"));
	Run.Send(Db,TEXT("hold"),TEXT(R"({"do":"dynamic_held","activation":"first","revision":5,"input_generation":3,"sequence":2,"until":6000})"),Denied);
	Run.Send(Db,TEXT("release"),TEXT(R"({"do":"dynamic_release","activation":"first","revision":6,"input_generation":3,"sequence":3})"),Denied,{},true);
	if (Run.Interrupt)
	{
		const auto GrantId = FGuid::NewGuid();
		auto Read = [&](bool Visible)
		{
			auto Out = MakeShared<FESGActionView>();
			FESGActionView::Read(Db.Db.ToSharedRef(),TEXT("home"),TEXT("alice"),TEXT("first"),GrantId,
				[Visible](){ return Visible; }, [Out](FESGActionView View){ *Out = View; });
			Db.Drain();
			return *Out;
		};
		const auto Private = Read(false), Late = Read(true);
		Run.Observer = Run.Check(!Private.Grant.IsValid() && Late.Grant == GrantId && Late.Phase == EESGActionPhase::Released &&
			Late.Pulse == 2 && Late.Sequence == 3 && Late.ActionRevision == 7,TEXT("Delayed observer gets authorized final frame"));
	}
	auto Ammo = Run.Send(Db,TEXT("balance"),TEXT(R"({"do":"dynamic_checkpoint_read","resource":"ammo"})"),Denied);
	Run.Check(Int(*Ammo,TEXT("units")) == B.Ammo - 1 && Int(*Ammo,TEXT("revision")) == 8 &&
		Int(*Ammo,TEXT("generation")) == 2 && Str(*Ammo,TEXT("source")) == TEXT("next"),TEXT("One fewer round on new source"));
	Run.Facts.SetObjectField(TEXT("ammo"),Ammo);
	auto Status = Run.Send(Db,TEXT("status"),TEXT(R"({"do":"dynamic_status","activation":"first"})"),Denied);
	Run.Check(Str(*Status,TEXT("phase")) == TEXT("released") && Int(*Status,TEXT("settled")) == 1,TEXT("Only one settled pulse"));
	Run.Facts.SetObjectField(TEXT("status"),Status);
	Ask->SetStringField(TEXT("do"),TEXT("progression_rank"));
	const auto Rank = Run.Send(Db,TEXT("rank"),Json(*Ask),Denied);
	Run.Check(Int(*Rank,TEXT("purchased")) == 1,TEXT("Rank purchased once"));
	Run.Facts.SetObjectField(TEXT("rank"),Rank);
	auto Read = [&](const FString& Key, const FString& Actor, int64 Value)
	{
		auto Query = Parse(TEXT(R"({"do":"rule_read"})"));
		Query->SetStringField(TEXT("owner"),Actor);
		Query->SetStringField(TEXT("key"),Key);
		const FString Name = Key + TEXT("_") + Actor;
		const auto Result = Run.Send(Db,Name,Json(*Query),Denied);
		const int64 Actual = Int(*Result,TEXT("value"),-1);
		Run.Check(Actual == Value,Name + TEXT(" exact balance"));
		Run.Facts.SetNumberField(Name,Actual);
	};
	Read(TEXT("gold"),TEXT("alice"),20);
	Read(TEXT("energy"),TEXT("alice"),0);
	const int64 Total = B.Power + B.Bonus + 3;
	int64 Index = 0;
	for (auto* Actor : {TEXT("alpha"),TEXT("beta"),TEXT("gamma")})
		Read(TEXT("signal"),Actor,Total / 3 + int64(Index++ < Total % 3));
	Read(TEXT("signal"),TEXT("pooled"),0);
	Run.Match(TEXT("fire"),{TEXT("fact_changed"),TEXT("fact_changed"),TEXT("fact_changed"),TEXT("fact_changed"),TEXT("dynamic_pulse_settled")});
	Run.Match(TEXT("short"),{});
	Run.Match(TEXT("skip"),{TEXT("dynamic_pulse_denied")});
	Run.Match(TEXT("release"),{TEXT("dynamic_released")});
	int32 Leg = 0, Hit = 0;
	const TCHAR* Sites[] = {TEXT("alpha"),TEXT("beta"),TEXT("gamma")};
	for (const auto& V : Run.Events)
	{
		const auto& Event = *V->AsObject();
		const auto Kind = Str(Event,TEXT("event"));
		if (Kind == TEXT("rank_changed") && Str(Event,TEXT("subject")) != B.Grant)
		{
			Run.Check(Leg < Expected.Num() && Str(Event,TEXT("subject")) == Expected[Leg]->AsString(),TEXT("Ordered rank event"));
			++Leg;
		}
		if (Kind == TEXT("fact_changed") && Str(Event,TEXT("key")) == TEXT("signal"))
		{
			Run.Check(Hit < 3 && Str(Event,TEXT("owner")) == Sites[Hit] && Int(Event,TEXT("at")) == Fired,TEXT("Ordered site identity and time"));
			++Hit;
		}
	}
	Run.Check(Leg == Expected.Num() && Hit == 3,TEXT("One rank event per leg and one hit per valid site"));
	Run.InOrder({TEXT("rank_changed"),TEXT("dynamic_started"),TEXT("dynamic_pulse_settled"),TEXT("dynamic_pulse_denied"),TEXT("dynamic_released")});
	return Run.Save(Pair);
}

static bool Load(FAutomationTestBase& Test, const FString& Path, TSharedPtr<FRow>& Root)
{
	FString Text;
	return Test.TestTrue(TEXT("Read optional project fixture"),FFileHelper::LoadFileToString(Text,*Path) && Decode(Text,Root));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGResearchJourneyTest,"UnrealExtendedSQLGameplay.Journeys.ResearchSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGResearchJourneyTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Journeys;
	if (!IsFeatureLoaded(TEXT("progression"))) { AddInfo(TEXT("Requires progression")); return true; }
	FJsonObject Results;
	auto Execute = [&](FBuild& B, const TCHAR* Variant)
	{
		auto& Pair = Ensure(Results,Variant);
		for (bool Interrupted : {false,true})
		{
			FRun Replay(*this,Interrupted);
			if (!Research(Replay,B,Pair)) return false;
		}
		return true;
	};
	FBuild Public;
	Public.Nodes = Parse(TEXT(R"({"foundation":{"entry":true,"price":0},"cheap":{"entry":true,"price":80},
		"other":{"entry":true,"price":220},"survey":{"from":["cheap","other"],"price":100}})"));
	Public.Answer = Parse(TEXT(R"({"path":["cheap","survey"],"cost":180})"));
	Public.Grant = TEXT("foundation");
	Public.Target = TEXT("survey");
	if (!Execute(Public,TEXT("public"))) return false;
	FString AtlasPath, ActionPath;
	if (FParse::Value(FCommandLine::Get(),TEXT("ESGProgressionFixture="),AtlasPath) &&
		FParse::Value(FCommandLine::Get(),TEXT("ESGActionFixture="),ActionPath))
	{
		TSharedPtr<FJsonObject> Atlas, Actions;
		FBuild Private;
		if (!Load(*this,AtlasPath,Atlas) || !Load(*this,ActionPath,Actions) ||
			!TestTrue(TEXT("Select connected rank routes and scoped program"),Import(*Atlas,*Actions,Private)) ||
			!Execute(Private,TEXT("private"))) return false;
	}
	else AddInfo(TEXT("Supply -ESGProgressionFixture and -ESGActionFixture for project comparison"));
	return ESG::Tests::WriteJourneyTrace(*this,1,Results);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGWorkshopJourneyTest,"UnrealExtendedSQLGameplay.Journeys.WorkshopSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGWorkshopJourneyTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Journeys;
	if (!IsFeatureLoaded(TEXT("items"))) { AddInfo(TEXT("Requires items")); return true; }
	FJsonObject Results;
	auto Execute = [&](const FJsonObject& Catalog, const TCHAR* Variant)
	{
		auto& Pair = Ensure(Results,Variant);
		for (bool Interrupted : {false,true})
		{
			FRun Replay(*this,Interrupted);
			if (!Workshop(Replay,Catalog,Pair)) return false;
		}
		return true;
	};
	const auto Catalog = Parse(TEXT(R"({"object":"component","item":"alloy","key":"shield","stock":{"do":[
		{"do":"item_define","item":"alloy","max_stack":20},{"do":"item_define","item":"shield","max_stack":1}]}})"));
	if (!Execute(*Catalog,TEXT("public"))) return false;
	FString Path;
	if (FParse::Value(FCommandLine::Get(),TEXT("ESGWorkshopFixture="),Path))
	{
		TSharedPtr<FJsonObject> Private;
		if (!Load(*this,Path,Private) || !Execute(*Private,TEXT("private"))) return false;
	}
	else AddInfo(TEXT("Supply -ESGWorkshopFixture for project comparison"));
	return ESG::Tests::WriteJourneyTrace(*this,2,Results);
}
#endif
