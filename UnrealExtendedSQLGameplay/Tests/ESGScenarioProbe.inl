// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// One live pilot, one simulated teammate. The host changes teams during
// transfer and withdraws access after the final chunk of another transfer.
struct FESGScenarioNet
{
	TWeakPtr<FESQLSession> Session;
	TWeakObjectPtr<AESGProbeController> Pilot;
	TUniquePtr<ESG::FScenarioViewTransfer> Stream;
	ESG::FScenarioViewReceiver Receiver;
	int32 Serial=0, Offset=0, Applied=0, Withdrawn=0, Chunks=0;
	FGuid Grant;
	bool bAllowed=true, bLast=false, bWaitingForApply=false, bDone=false;
	static bool Enabled() { return FParse::Param(FCommandLine::Get(),TEXT("ESGScenarios")); }

	void End(const FString& Error={})
	{
		using namespace ESQLProbe::GameplayNet;
		if (bDone) return;
		bDone=true;
		Stream.Reset();
		FJsonObject Data;
		Data.SetStringField(TEXT("role"),Role);
		Data.SetBoolField(TEXT("iris"),bIris);
		Data.SetStringField(TEXT("error"),Error);
		Data.SetBoolField(TEXT("passed"),Error.IsEmpty() && Applied==2 && Withdrawn==2 && Serial==4);
		Data.SetNumberField(TEXT("applied"),Applied);
		Data.SetNumberField(TEXT("withdrawn"),Withdrawn);
		Data.SetNumberField(TEXT("chunks"),Chunks);
		Store(TEXT("Result.json"),ESG::Json(Data));
	}

	void Change(const TCHAR* Key,const TCHAR* Player,const TCHAR* Body,TFunction<void()> Continue)
	{
		auto Db=Session.Pin();
		if (!Db || !Db->IsOpen()) return End(TEXT("no session"));
		auto Plan=ESG::Parse(Body);
		for (const auto& Step : ESG::Arr(*Plan,TEXT("do")))
		{
			Step->AsObject()->SetStringField(TEXT("authority"),ESG::ScenarioAuthority(Db.ToSharedRef()));
			Step->AsObject()->SetNumberField(TEXT("epoch"),1);
		}
		FESGRequest R;
		R.Scope=TEXT("voyage");
		R.Issuer=Player;
		R.Request=Key;
		R.Input=ESG::Json(*Plan);
		R.Now=Db->GetWorldTimeUs()/1000;
		ESG::Submit(Db.ToSharedRef(),MoveTemp(R),[this,Continue=MoveTemp(Continue)](FESGResult Result)
		{
			if (!Result.bAccepted || !Result.bTerminal || !Pilot.IsValid()) return End(TEXT("scenario commit ")+Result.Reason);
			Continue();
		});
	}

	void Join(AESGProbeController* Who)
	{
		auto Db=Session.Pin();
		if (!Db || !Who || Pilot.IsValid()) return End(TEXT("bad pilot"));
		Pilot=Who;
		Stream=MakeUnique<ESG::FScenarioViewTransfer>(Db.ToSharedRef(),TEXT("voyage"),TEXT("survey"),TEXT("alice"),
			[this]{return bAllowed && Pilot.IsValid() && !bDone;});
		Change(TEXT("start"),TEXT("alice"),TEXT(R"({"do":[
			{"do":"scenario_create","run":"survey","seed":811,"seats":3,"teams":{"sea":2,"land":1},"late_phase":"camp"},
			{"do":"scenario_join","run":"survey","participant":"pilot","team":"sea","roster":1},
			{"do":"scenario_ready","run":"survey","participant":"pilot","roster":2},
			{"do":"scenario_start","run":"survey","roster":2,"sequence":17}]})"),[this]
		{
			Change(TEXT("join"),TEXT("bob"),TEXT(R"({"do":[
				{"do":"scenario_join","run":"survey","participant":"mate","team":"sea","roster":2,"phase":"camp","sequence":20}]})"),
				[this]{ Offer(); });
		});
	}

	void Offer()
	{
		++Serial;
		Offset=0;
		bWaitingForApply=bLast=false;
		if (!Stream->Refresh([this](FGuid Id)
		{
			if (!Id.IsValid() || !Pilot.IsValid()) return End(TEXT("no view"));
			Grant=Id;
			Send();
		})) End(TEXT("watch unavailable"));
	}
	void Send()
	{
		TArray<uint8> Part;
		if (!Stream->Next(Grant,TEXT("alice"),Offset,113,Part,bLast)) return End(TEXT("missing chunk"));
		Pilot->ClientScenarioPart(Grant,Serial,Offset,Part,bLast);
		Offset+=Part.Num();
		++Chunks;
	}
	void Seal(bool Apply)
	{
		if (Apply) ++Applied;
		else ++Withdrawn;
		bWaitingForApply=true;
		Pilot->ClientScenarioSeal(Grant,Apply);
	}

	void Ack(AESGProbeController* Who,FGuid Id,int32 Received)
	{
		if (bDone) return;
		if (Pilot!=Who || Grant!=Id || !Stream) return End(TEXT("unexpected grant"));
		if (bWaitingForApply)
		{
			if (Received!=-1) return End(TEXT("bad confirmation"));
			if (Serial==4) return End();
			return Offer();
		}
		if (Received!=Offset) return End(TEXT("unexpected offset"));
		if (Serial==2)
		{
			if (bLast) return End(TEXT("expected partial view"));
			Change(TEXT("transfer"),TEXT("alice"),TEXT(R"({"do":[
				{"do":"scenario_member","run":"survey","participant":"mate","life":1,"roster":3,"action":"team","team":"land"}]})"),
				[this]
			{
				TArray<uint8> Leak;
				if (Stream->Next(Grant,TEXT("alice"),Offset,113,Leak,bLast) || !Leak.IsEmpty() ||
					Stream->Confirm(Grant,TEXT("alice"))) return End(TEXT("stale teammate data"));
				Seal(false);
			});
			return;
		}
		if (!bLast) return Send();
		bAllowed=Serial!=4;
		if (Stream->Confirm(Grant,TEXT("alice"))!=bAllowed || Stream->Confirm(Grant,TEXT("alice")))
			return End(TEXT("confirmation fence"));
		Seal(bAllowed);
	}

	void Part(AESGProbeController* Who,FGuid Id,int32 OfferId,int32 At,const TArray<uint8>& Data,bool Final)
	{
		if (!At)
		{
			if (OfferId!=Serial+1 || !Receiver.Begin(Id,OfferId,TEXT("survey"),TEXT("alice"))) return End(TEXT("unexpected offer"));
			Grant=Id;
			Serial=OfferId;
		}
		if (Receiver.Current() || OfferId!=Serial || !Receiver.Append(Id,At,Data,Final) || Receiver.Current())
			return End(TEXT("premature presentation"));
		++Chunks;
		Who->ServerScenarioAck(Id,At+Data.Num());
	}

	void Resolve(AESGProbeController* Who,FGuid Id,bool Apply)
	{
		if (Grant!=Id || Apply!=(Serial==1 || Serial==3)) return End(TEXT("unexpected approval"));
		if (Apply)
		{
			if (!Receiver.Apply(Id) || Receiver.Apply(Id)) return End(TEXT("bad grant"));
			const auto* View=Receiver.Current();
			const auto* Team=View ? ESG::Obj(*View,TEXT("teammates")) : nullptr;
			if (!Team || (Serial==1 ? ESG::Str(*Team,TEXT("mate"))!=TEXT("standing") : !Team->Values.IsEmpty()))
				return End(TEXT("wrong team"));
			const auto Payload=ESG::Json(*View);
			for (const auto* Key : {TEXT("authority"),TEXT("definition"),TEXT("seed"),TEXT("sites")})
				if (Payload.Contains(Key)) return End(TEXT("private field"));
			++Applied;
		}
		else
		{
			Receiver.Revoke(Id);
			if (Receiver.Current() || Receiver.Apply(Id) || Receiver.Begin(Id,Serial,TEXT("survey"),TEXT("alice")))
				return End(TEXT("revocation failed"));
			++Withdrawn;
		}
		Who->ServerScenarioAck(Id,-1);
		if (Serial==4) End();
	}
};
static FESGScenarioNet ScenarioNet;
