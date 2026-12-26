// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTransfer.h"

// The isolated loopback maps a single remote seat to a project identity. Both
// authorities run on the server. Controllers never get source payloads or keys.
struct FESGWorldTransfer
{
	using EStage=EESGTransferStage;
	enum class EPart : uint8
	{
		Seed, Depart, Occupy, Collision, Local, Preview, Admit, Duplicate, Pay,
		ReplayPay, Void, Export, ReplayExport, StaleWriter, StaleCheckpoint,
		Blocked, FreeSpace, ReplayBlocked, Return, ReplayReturn, Balance
	};
	EPart Part=EPart::Seed;
	TWeakPtr<FESQLSession> Home, Host;
	TWeakObjectPtr<AESGProbeController> Who;
	TFunction<void(FString)> Done;
	FESGResult Departure, Export, Payment, Return, Blocked;
	FString Preview, Confirmation;
	int64 GuestWriter=0;

	static bool Enabled() { return FParse::Param(FCommandLine::Get(),TEXT("ESGTravel")); }

	void Start(bool bRecover,AESGProbeController* Controller,TWeakPtr<FESQLSession> Destination,TFunction<void(FString)> End)
	{
		using namespace ESQLProbe::GameplayNet;
		Done=MoveTemp(End);
		if (!Controller || !Destination.IsValid() || ESG::OwnerOf(TEXT("scenario_stake"))!=TEXT("scenarios"))
			return Done(TEXT("Travel needs the Scenarios module"));
		Who=Controller;
		Host=Destination;
		if (!bRecover)
		{
			auto* Instance=Controller->GetGameInstance();
			auto* SQL=Instance ? Instance->GetSubsystem<UESQLSubsystem>() : nullptr;
			if (!SQL) return Done(TEXT("transfer SQL subsystem"));
			FESQLProfile Profile;
			Profile.Id=TEXT("origin");
			Profile.Path=Directory()/TEXT("home.db");
			Profile.Storage=EESQLStorage::Durable;
			Profile.OpenMode=EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld=true;
			FESQLWorldPlan Plan;
			Plan.ProfileId=Profile.Id;
			auto& Release=Plan.Releases.AddDefaulted_GetRef();
			Release.Version=1;
			Release.Schema=ESG::Schema();
			FESQLUpgradeReport Upgrade;
			const auto Prepared=FESQLWorld::Prepare(Plan,{},Profile.Path,Upgrade);
			if (!Prepared.IsSuccess()) return Done(TEXT("home prepare ")+Prepared.Message);
			TSharedPtr<FESQLSession> Db;
			const auto Opened=SQL->OpenSession(Profile,Db);
			if (!Opened.IsSuccess()) return Done(TEXT("home open ")+Opened.Message);
			Home=Db;
		}
		else if (Part!=EPart::Pay || !Payment.bTerminal || !bLost || Connections!=2)
			return Done(TEXT("no interrupted transfer"));
		Part=bRecover ? EPart::ReplayPay : EPart::Seed;
		Submit();
	}

	static bool Prepare(const FESGTransfer& Step,const FJsonObject& State,FJsonObject& Records,FJsonObject& Plan)
	{
		using namespace ESG;
		const auto* Rules=Obj(State,TEXT("rules"));
		const auto* Facts=Rules ? Obj(*Rules,TEXT("facts")) : nullptr;
		const auto* Local=Facts ? Obj(*Facts,Step.Player) : nullptr;
		auto Read=[Local](const TCHAR* Key){return Local ? Int(*Local,Key) : 0;};
		if (Step.Stage==EStage::Depart)
		{
			if (Read(TEXT("wallet"))!=20 || Read(TEXT("sea"))!=1 || Read(TEXT("pack"))!=1) return false;
			Records=*Parse(TEXT(R"({
				"pack":{"owner":"pilot","kind":"item","version":1,"data":{"count":1}},
				"pocket":{"owner":"pilot","kind":"attachment","version":1,"revision":7,"data":{},"refs":["pack"]},
				"sea":{"owner":"pilot","kind":"knowledge","version":1,"data":{}},
				"purse":{"owner":"pilot","kind":"wallet","version":1,"data":{"amount":20}}
			})"));
			return true;
		}
		auto* Purse=Obj(Records,TEXT("purse"));
		const auto* Data=Purse ? Obj(*Purse,TEXT("data")) : nullptr;
		const auto* Pocket=Obj(Records,TEXT("pocket"));
		if (!Data || !Pocket || Int(*Pocket,TEXT("revision"))!=7 || !Records.HasField(TEXT("sea"))) return false;
		const int64 Funds=Int(*Data,TEXT("amount"));
		if (Step.Stage==EStage::Admit)
		{
			if (Read(TEXT("occupied_pack")) || Funds!=20) return false;
			Plan=*Parse(TEXT(R"({"do":[{"do":"rule_fact","key":"wallet","value":20},{"do":"rule_fact","key":"power","value":1}]})"));
		}
		else if (Step.Stage==EStage::Visit)
		{
			if (Read(TEXT("wallet"))!=20 || Funds!=20) return false;
			Ensure(Ensure(Records,TEXT("purse")),TEXT("data")).SetNumberField(TEXT("amount"),15);
			Records.SetObjectField(TEXT("shore"),Parse(TEXT(R"({"owner":"pilot","kind":"knowledge","version":1,"data":{}})")));
			Records.SetObjectField(TEXT("gem"),Parse(TEXT(R"({"owner":"pilot","kind":"item","version":1,"refs":["pocket"],"data":{"count":1}})")));
			Plan=*Parse(TEXT(R"({"do":[
				{"do":"scenario_stake","run":"regatta","round":"heat","stake":"race","debit":"paid","choice":"red",
				 "participant":"pilot","amount":5,"revision":1,"roster":2,"life":1,"connection":1,
				 "payment":[{"do":"rule_change","key":"wallet","amount":-5}]},
				{"do":"rule_fact","key":"quest","value":2},{"do":"rule_fact","key":"shop","value":3}
			]})"));
		}
		else if (Step.Stage==EStage::Export)
		{
			const auto* Scenarios=Obj(State,TEXT("scenarios"));
			const auto* Stakes=Scenarios ? Obj(*Scenarios,TEXT("stakes")) : nullptr;
			const auto* Paid=Stakes ? Obj(*Stakes,TEXT("race")) : nullptr;
			if (!Paid || Str(*Paid,TEXT("state"))!=TEXT("refund_due") || Str(*Paid,TEXT("debit"))!=TEXT("paid") ||
				Int(*Paid,TEXT("claim"))!=5 || Read(TEXT("wallet"))!=15 || Funds!=15) return false;
			Records.SetObjectField(TEXT("refund"),Parse(TEXT(R"({"owner":"pilot","kind":"claim","version":1,
				"payment":"paid","claim":"race","data":{"amount":5}})")));
			// Transfer custody of the obligation to this export. No local wallet payout.
			Plan=*Parse(TEXT(R"({"do":[{"do":"scenario_claim","stake":"race","debit":"paid","asset":"gold","amount":5,
				"payment":[{"do":"rule_change","key":"exported","amount":5}]},{"do":"rule_fact","key":"power","value":0}]})"));
		}
		else if (Step.Stage==EStage::Return)
		{
			if (!Records.HasField(TEXT("shore")) || !Records.HasField(TEXT("gem")) || !Records.HasField(TEXT("refund")) ||
				Read(TEXT("wallet"))!=20 || Read(TEXT("position"))!=73 || Funds!=15) return false;
			Plan=*Parse(TEXT(R"({"do":[{"do":"rule_fact","key":"shore","value":1},{"do":"rule_fact","key":"gem","value":1},
				{"do":"rule_fact","key":"wallet","value":15}]})"));
		}
		else return false;
		return true;
	}

	void Submit()
	{
		using namespace ESG;
		const bool bOrigin=Part==EPart::Seed || Part==EPart::Depart || Part>=EPart::StaleCheckpoint;
		const auto Db=(bOrigin ? Home : Host).Pin();
		if (!Db || !Who.IsValid()) return Done(TEXT("transfer lost authority"));
		FESGTransfer T;
		T.Player=TEXT("crew"); T.Character=TEXT("pilot");
		T.Origin=TEXT("home"); T.Destination=TEXT("harbor");
		T.TransferId=TEXT("trip"); T.Catalog=TEXT("catalog_1");
		T.Now=Db->GetWorldTimeUs()/1000;
		T.Checkpoint=T.ProfileRevision=1;
		FString Local;
		switch (Part)
		{
		case EPart::Seed:
			T.Request=TEXT("seed");
			Local=TEXT(R"({"do":[{"do":"rule_fact","key":"wallet","value":20},{"do":"rule_fact","key":"position","value":73},
				{"do":"rule_fact","key":"sea","value":1},{"do":"rule_fact","key":"pack","value":1}]})");
			break;
		case EPart::Depart: T.Request=TEXT("depart"); T.Stage=EStage::Depart; break;
		case EPart::Occupy:
			T.Request=TEXT("occupy");
			Local=TEXT(R"({"do":"rule_fact","key":"occupied_pack","value":1})");
			break;
		case EPart::Local:
			T.Request=TEXT("local");
			Local=TEXT(R"({"when":[{"ask":"rule_read","key":"wallet","is":0},{"ask":"rule_read","key":"power","is":0}],
				"do":[{"do":"rule_fact","key":"occupied_pack","value":0},
				{"do":"scenario_create","run":"regatta","seats":1},{"do":"scenario_join","run":"regatta","roster":1,"participant":"pilot"},
				{"do":"scenario_ready","run":"regatta","roster":2,"participant":"pilot"},{"do":"scenario_start","run":"regatta","roster":2},
				{"do":"scenario_open_round","run":"regatta","round":"heat","cutoff":3600000,"asset":"gold"}]})");
			break;
		case EPart::Collision: case EPart::Preview: case EPart::Admit: case EPart::Duplicate:
			T.Stage=EStage::Admit; T.Payload=Str(*Parse(Departure.Output),TEXT("payload")); T.bPreview=Part==EPart::Preview;
			T.Request=Part==EPart::Collision ? TEXT("collision") : T.bPreview ? TEXT("preview") : TEXT("admit");
			if (Part==EPart::Duplicate) { T.Character=TEXT("other"); T.TransferId=TEXT("second"); T.Request=TEXT("duplicate"); }
			break;
		case EPart::Pay: case EPart::ReplayPay: case EPart::StaleWriter:
			T.Stage=EStage::Visit; T.Writer=GuestWriter; T.Sequence=Part==EPart::StaleWriter ? 2 : 1;
			T.Request=Part==EPart::StaleWriter ? TEXT("stale") : TEXT("pay");
			break;
		case EPart::Void:
			T.Request=TEXT("void");
			Local=TEXT(R"({"do":[{"do":"scenario_member","participant":"pilot","run":"regatta","action":"disconnect","life":1},
				{"do":"scenario_void_round","run":"regatta","round":"heat"}]})");
			break;
		case EPart::Export: case EPart::ReplayExport:
			T.Request=TEXT("export"); T.Stage=EStage::Export; T.Writer=GuestWriter; T.Sequence=1; T.Checkpoint=2;
			break;
		case EPart::StaleCheckpoint: case EPart::Blocked: case EPart::ReplayBlocked: case EPart::Return: case EPart::ReplayReturn:
			T.Stage=EStage::Return; T.Writer=Int(*Parse(Departure.Output),TEXT("writer")); T.Sequence=1;
			T.Payload=Str(*Parse(Export.Output),TEXT("payload")); T.Checkpoint=Part==EPart::StaleCheckpoint ? 1 : 2;
			T.Request=Part==EPart::StaleCheckpoint ? TEXT("old") : (Part==EPart::Blocked || Part==EPart::ReplayBlocked) ? TEXT("blocked") : TEXT("return");
			break;
		case EPart::FreeSpace:
			T.Request=TEXT("space");
			Local=TEXT(R"({"when":[{"ask":"rule_read","key":"gem","is":0},{"ask":"rule_read","key":"wallet","is":20}],
				"do":"rule_fact","key":"space","value":1})");
			break;
		case EPart::Balance:
			T.Request=TEXT("balance");
			Local=TEXT(R"({"when":[{"ask":"rule_read","key":"gem","is":1},{"ask":"rule_read","key":"shore","is":1},
				{"ask":"rule_read","key":"space","is":0}],"do":"rule_read","key":"wallet"})");
			break;
		}
		if (!Local.IsEmpty())
		{
			FESGRequest R;
			R.Scope=bOrigin ? T.Origin : T.Destination;
			R.Request=T.Request; R.Now=T.Now; R.Issuer=T.Player; R.Input=Local;
			ESG::Submit(Db.ToSharedRef(),MoveTemp(R),[this](FESGResult Result){ Advance(Result); });
			return;
		}
		FESGTransferPolicy Policy;
		Policy.Trust=[this,Bound=Who](const FESGTransfer& Step)
		{
			return Who==Bound && Bound.IsValid() && Step.Player==TEXT("crew") && Step.Catalog==TEXT("catalog_1");
		};
		Policy.Disclose=Policy.Trust;
		Policy.Versions={{TEXT("item"),1},{TEXT("wallet"),1},{TEXT("knowledge"),1},{TEXT("attachment"),1},{TEXT("claim"),1}};
		Policy.Prepare=&FESGWorldTransfer::Prepare;
		Policy.CommittedSource=[this](const FESGTransfer& Step,FESGResult& Source)
		{
			Source=Step.Stage==EStage::Admit ? Departure : Export;
			return true;
		};
		Policy.SettleClaim=[](const FESGTransfer&,const FJsonObject& Claim,FJsonObject& Plan)
		{
			if (Str(Claim,TEXT("payment"))!=TEXT("paid") || Str(Claim,TEXT("claim"))!=TEXT("race") ||
				Int(*Obj(Claim,TEXT("data")),TEXT("amount"))!=5) return false;
			Plan=*Parse(TEXT(R"({"do":[{"do":"rule_change","key":"wallet","amount":5},{"do":"rule_change","key":"space","amount":-1}]})"));
			return true;
		};
		SubmitTransfer(Db.ToSharedRef(),MoveTemp(T),MoveTemp(Policy),[this](FESGResult Result){ Advance(Result); });
	}

	void Advance(const FESGResult& R)
	{
		using namespace ESG;
		const FString Denied=Part==EPart::Collision ? TEXT("invalid_projection") : Part==EPart::Duplicate ? TEXT("duplicate_login") :
			Part==EPart::StaleWriter ? TEXT("stale_writer") : Part==EPart::StaleCheckpoint ? TEXT("stale_checkpoint") :
			(Part==EPart::Blocked || Part==EPart::ReplayBlocked) ? TEXT("insufficient") : TEXT("");
		const auto* Original=Part==EPart::ReplayPay ? &Payment : Part==EPart::ReplayExport ? &Export :
			Part==EPart::ReplayBlocked ? &Blocked : Part==EPart::ReplayReturn ? &Return : nullptr;
		if (!Who.IsValid() || R.bTerminal!=(Part!=EPart::Preview) || R.bAccepted!=Denied.IsEmpty() || R.Reason!=Denied ||
			R.bReplay!=(Original!=nullptr) || (Original && (Original->Output!=R.Output || Original->Revision!=R.Revision || R.Events.Num())))
			return Done(FString::Printf(TEXT("travel part %d expected [%s] got [%s]"),int32(Part),*Denied,*R.Reason));
		if (Part==EPart::Depart) Departure=R;
		if (Part==EPart::Preview) Preview=R.Output;
		if (Part==EPart::Admit)
		{
			if (Preview!=R.Output) return Done(TEXT("admission changed after preview"));
			GuestWriter=Int(*Parse(R.Output),TEXT("writer"));
		}
		if (Part==EPart::Pay)
		{
			Payment=R;
			return Done(FString()); // The guest process is killed before this answer.
		}
		if (Part==EPart::Export) Export=R;
		if (Part==EPart::Blocked) Blocked=R;
		if (Part==EPart::Return) Return=R;
		if (Part==EPart::Balance)
		{
			const auto Result=Parse(Return.Output);
			const int64 Funds=Int(*Parse(R.Output),TEXT("value"));
			if (Str(*Result,TEXT("status"))!=TEXT("home") || Funds!=20 || Int(*Result,TEXT("checkpoint"))!=2 ||
				Int(*Result,TEXT("source_revision"))!=Export.Revision) return Done(TEXT("return did not settle"));
			FJsonObject Public;
			Public.SetNumberField(TEXT("balance"),Funds);
			Public.SetNumberField(TEXT("checkpoint"),Int(*Result,TEXT("checkpoint")));
			Public.SetStringField(TEXT("status"),Str(*Result,TEXT("status")));
			Confirmation=Json(Public);
			return Done(FString());
		}
		Part=EPart(uint8(Part)+1);
		Submit();
	}
};
