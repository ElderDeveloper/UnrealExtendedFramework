// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldTransfer.inl"

// The disposable host maps two successive connections to one test identity.
// Only an acknowledgement crosses from the guest. Every plan is host-owned.
struct FESGWorldNet
{
	TWeakPtr<FESQLSession> Session;
	TWeakObjectPtr<AESGProbeController> Player;
	FESGWorldTransfer Transfer;
	TArray<TSharedPtr<FJsonValue>> Trace;
	TArray<TSharedPtr<FJsonValue>> Samples;
	double Origin=0;
	int32 Stage=0, Resolutions=0;
	bool bBusy=false, bDone=false;

	static bool Enabled() { return FParse::Param(FCommandLine::Get(),TEXT("ESGWorldProbe")); }

	void Fail(const FString& Reason)
	{
		if (bDone) return;
		bDone=true;
		ESQLProbe::GameplayNet::Finish(TEXT("simulation step ")+LexToString(Stage)+TEXT(" ")+Reason);
	}

	void Save(const FString& File)
	{
		using namespace ESQLProbe::GameplayNet;
		FJsonObject Result;
		Result.SetStringField(TEXT("role"),Role);
		Result.SetBoolField(TEXT("iris"),bIris);
		Result.SetBoolField(TEXT("passed"),true);
		Result.SetNumberField(TEXT("connections"),Connections);
		Result.SetBoolField(TEXT("disconnected"),bLost);
		Result.SetNumberField(TEXT("withdrawals"),Resolutions);
		Result.SetArrayField(TEXT("views"),Trace);
		if (!Samples.IsEmpty()) Result.SetArrayField(TEXT("sample_ms"),Samples);
		if (!Transfer.Confirmation.IsEmpty()) Result.SetObjectField(TEXT("return"),ESG::Parse(Transfer.Confirmation));
		Store(File,ESG::Json(Result));
		bDone=true;
	}

	// Full allow list applies at both ends, including any new provider fields.
	bool Record(int32 Step, const FString& Data)
	{
		using namespace ESG;
		if (Step==4)
		{
			if (!Transfer.Enabled()) return Data.IsEmpty();
			const auto Answer=Parse(Data);
			if (Answer->Values.Num()!=3 || Int(*Answer,TEXT("checkpoint"))!=2 || Int(*Answer,TEXT("balance"))!=20 ||
				Str(*Answer,TEXT("status"))!=TEXT("home")) return false;
			Transfer.Confirmation=Data;
			return true;
		}
		auto Row=Parse(Data);
		if (Step<1 || Step>3 || Row->Values.Num()!=(Step==3 ? 9 : 10) ||
			Str(*Row,TEXT("agent"))!=TEXT("train") || Str(*Row,TEXT("value"))!=TEXT("travelling") ||
			Int(*Row,TEXT("generation"))!=1 || Int(*Row,TEXT("revision"))!=(Step==3 ? 2 : 1) ||
			Int(*Row,TEXT("token"))!=2 || Int(*Row,TEXT("segment"))!=1 || !Row->HasField(TEXT("start")) ||
			Int(*Row,TEXT("end"))-Int(*Row,TEXT("start"))!=120000 || !Obj(*Row,TEXT("position")) ||
			Row->HasField(TEXT("goal"))!=(Step<3)) return false;
		Trace.Add(MakeShared<FJsonValueObject>(Row));
		return true;
	}

	void Send(int32 Step, const FString& View)
	{
		if (!Player.IsValid() || !Record(Step,View)) return Fail(TEXT("host projection"));
		Stage=Step;
		bBusy=false;
		Player->ClientWorldView(Step,View);
	}

	void Run(const FString& Key, const FString& Plan, bool Preview, TFunction<void(const FESGResult&)> Next)
	{
		auto Db=Session.Pin();
		if (!Db || !Db->IsOpen() || !Player.IsValid()) return Fail(TEXT("no session"));
		// The SQL clock belongs to the host. It continues while the first
		// controller is gone, even though there are no intervening submissions.
		const int64 Us=int64((FPlatformTime::Seconds()-Origin)*1.e6);
		if (!Db->SetWorldTimeUs(Us)) return Fail(TEXT("world clock"));
		FESGRequest R;
		R.Scope=TEXT("depot");
		R.Issuer=TEXT("crew");
		R.Request=Key;
		R.Input=Plan;
		R.Now=Db->GetWorldTimeUs()/1000;
		if (Preview && Key.StartsWith(TEXT("read_"))) Samples.Add(MakeShared<FJsonValueNumber>(R.Now));
		R.bPreview=Preview;
		if (Preview || Key==TEXT("withdraw"))
		{
			R.Input=TEXT("{}");
			R.Resolve=[this,Preview,Plan](const FJsonObject&,const FJsonObject&) -> TSharedPtr<FJsonObject>
			{
				if (!Preview) ++Resolutions;
				return ESG::Parse(Plan);
			};
		}
		R.Disclose=[this,Bound=Player](){ return !bDone && Bound.IsValid() && Player==Bound; };
		ESG::Submit(Db.ToSharedRef(),MoveTemp(R),[this,Key,Preview,Next=MoveTemp(Next)](FESGResult Result)
		{
			if (bDone) return;
			if (!Player.IsValid() || (!Preview && (!Result.bTerminal || !Result.bAccepted)) || Result.Reason==TEXT("private"))
				return Fail(Key+TEXT(" ")+Result.Reason);
			Next(Result);
		});
	}

	void Read(int32 Step)
	{
		auto Query=ESG::Parse(TEXT(R"({"do":"simulation_work_state","agent":"train","generation":1})"));
		Query->SetNumberField(TEXT("revision"),Step==3 ? 2 : 1);
		Run(TEXT("read_")+LexToString(Step),ESG::Json(*Query),true,[this,Step](const FESGResult& R)
		{
			if (!R.bAccepted || R.bTerminal || !R.Events.IsEmpty()) return Fail(TEXT("view ")+R.Reason);
			Send(Step,R.Output);
		});
	}

	void Open()
	{
		Origin=FPlatformTime::Seconds();
		Run(TEXT("start"),TEXT(R"({"do":[
			{"do":"simulation_register","agent":"train","generation":1,"role":"freight","seed":717},
			{"do":"simulation_publish","agent":"train","generation":1,"revision":0,"viewers":{"crew":"member"}},
			{"do":"simulation_resource","resource":"bay","generation":1,"capacity":1},
			{"do":"simulation_resource","resource":"lane","generation":1,"capacity":1},
			{"do":"simulation_ticket","ticket":"inbound","holder":"train","wait":1000,"ttl":180000,
			 "costs":{"bay":1,"lane":1},"generations":{"bay":1,"lane":1},"route_revision":1},
			{"do":"simulation_advance"},
			{"do":"simulation_travel","agent":"train","generation":1,"token":1,"duration":120000,"ticket":"inbound","fence":1,
			 "route_revision":1,"origin":{"x":0,"y":0,"z":0},"goal":{"x":1200,"y":0,"z":0},"complete":true,"verified":true},
			{"do":"simulation_production","resource":"tray","generation":1,"owner":"crew","action":"open","unit":"packages","balance":10},
			{"do":"simulation_production","resource":"tray","generation":1,"action":"append","operation":"first","amount":3}
		]})"),false,[this](const FESGResult&){ Read(1); });
	}

	void Withdraw(bool Replay)
	{
		Run(TEXT("withdraw"),TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"withdraw",
			"operation":"delivery","amount":4,"applied":0,"through":1,"recipient":"crew","space":true})"),false,
			[this,Replay](const FESGResult& R)
		{
			if (Resolutions!=1 || R.bReplay!=Replay || ESG::Int(*ESG::Parse(R.Output),TEXT("delivered"))!=4 ||
				R.Events.Num()!=(Replay ? 0 : 1)) return Fail(TEXT("withdrawal replay"));
			auto Continue=[this,Replay](FString Failure)
			{
				if (!Failure.IsEmpty()) return Fail(Failure);
				if (Replay) return Read(2);
				// The first client will never receive its acknowledgement.
				Stage=-1;
				bBusy=false;
				ESQLProbe::GameplayNet::Store(TEXT("Committed.txt"),TEXT("withdrawn"));
			};
			if (Transfer.Enabled()) Transfer.Start(Replay,Player.Get(),Session,MoveTemp(Continue));
			else Continue(FString());
		});
	}

	void Revoke(bool Final)
	{
		const auto* Plan=Final ?
			TEXT(R"({"do":[
				{"do":"simulation_publish","agent":"train","generation":1,"revision":2,"viewers":{}},
				{"do":"simulation_production","resource":"tray","generation":1,"action":"append","operation":"tail","amount":2},
				{"do":"simulation_production","resource":"tray","generation":1,"action":"close","operation":"end","applied":1}
			]})") :
			TEXT(R"({"do":"simulation_publish","agent":"train","generation":1,"revision":1,"viewers":{"crew":"spectator"}})");
		Run(Final ? TEXT("close") : TEXT("demote"),Plan,false,[this,Final](const FESGResult& R)
		{
			if (Final && ESG::Int(*ESG::Parse(R.Output),TEXT("balance"))!=11) return Fail(TEXT("retained balance"));
			Run(Final ? TEXT("revoked") : TEXT("stale"),
				TEXT(R"({"do":"simulation_work_state","agent":"train","generation":1,"revision":1})"),true,
				[this,Final](const FESGResult& Answer)
			{
				if (Answer.bAccepted || !Answer.Output.IsEmpty() || !Answer.Events.IsEmpty() ||
					Answer.Reason!=(Final ? TEXT("not_visible") : TEXT("stale_view"))) return Fail(TEXT("cached access ")+Answer.Reason);
				if (Final) Send(4,Transfer.Confirmation);
				else Read(3);
			});
		});
	}

	void Ack(AESGProbeController* Who, int32 Step)
	{
		using namespace ESQLProbe::GameplayNet;
		if (bBusy || bDone || !Who) return Fail(TEXT("unexpected reply"));
		bBusy=true;
		if (!Step)
		{
			Player=Who;
			if (!Stage && Connections==1 && !bLost) return Open();
			if (Stage==-1 && Connections==2 && bLost) return Withdraw(true);
			return Fail(TEXT("unexpected login"));
		}
		if (Player.Get()!=Who || Step!=Stage) return Fail(TEXT("old controller"));
		if (Step==1) return Withdraw(false);
		if (Step==2 || Step==3) return Revoke(Step==3);
		if (Step==4 && Trace.Num()==3) return Save(TEXT("Result.json"));
		Fail(TEXT("sequence"));
	}

	void View(AESGProbeController* Who, int32 Step, const FString& Data)
	{
		using namespace ESQLProbe::GameplayNet;
		if (bDone || !Who || Step!=(Stage ? Stage+1 : LostGuest() ? 1 : 2) || !Record(Step,Data))
			return Fail(TEXT("guest projection"));
		Stage=Step;
		if (Step==1) Save(TEXT("Waiting.json"));
		if (Step==4) Save(TEXT("Result.json"));
		Who->ServerWorldAck(Step);
	}
};

static FESGWorldNet WorldNet;

void AESGProbeController::ServerWorldAck_Implementation(int32 Step)
{
	if (WorldNet.Enabled()) WorldNet.Ack(this,Step);
}

void AESGProbeController::ClientWorldView_Implementation(int32 Step, const FString& View)
{
	if (WorldNet.Enabled()) WorldNet.View(this,Step,View);
}
