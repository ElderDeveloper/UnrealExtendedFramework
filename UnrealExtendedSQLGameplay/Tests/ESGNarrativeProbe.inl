// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueHandle.h"

// The disposable test authority maps the only admitted loopback guest to Alice.
// The external ticket office is a separate SQLite database in the driver process.
struct FESGNarrativeNet
{
	TWeakPtr<FESQLSession> Session;
	TWeakObjectPtr<AESGProbeController> Player;
	FESGDialogueHandle Handle;
	FGuid Choice, Continue;
	int32 Expected=0, Calls=0;
	bool bFinished=false, bBound=false, bSent=false;
	int64 Offer=0;
	FString Baseline;
	FESGContext Local;

	static bool Enabled() { return FParse::Param(FCommandLine::Get(),TEXT("ESGNarrative")); }
	static bool Recovery() { return FParse::Param(FCommandLine::Get(),TEXT("ESGRecoverTicket")); }
	void Fail(const FString& Error)
	{
		if (bFinished) return;
		bFinished=true;
		ESQLProbe::GameplayNet::Finish(TEXT("narrative step ")+LexToString(Expected)+TEXT(" ")+Error);
	}
	void Done()
	{
		bFinished=true;
		ESQLProbe::GameplayNet::Finish({},Calls,-1,TEXT("aboard"));
	}
	void Run(const TCHAR* Key,const TCHAR* Body,bool Replay,TFunction<void(const FESGResult&)> Next,
		const TCHAR* Actor=TEXT("alice"))
	{
		auto Db=Session.Pin();
		if (!Db || !Player.IsValid()) return Fail(TEXT("missing host"));
		FESGRequest R;
		R.Scope=TEXT("voyage");
		R.Issuer=Actor;
		R.Request=Key;
		R.Now=Db->GetWorldTimeUs()/1000;
		R.Input=Body;
		ESG::Submit(Db.ToSharedRef(),MoveTemp(R),[this,Name=FString(Key),Replay,Next=MoveTemp(Next)](FESGResult Reply)
		{
			if (bFinished) return;
			if (!Reply.bAccepted || !Reply.bTerminal || Replay!=Reply.bReplay ||
				(Replay && !Reply.Events.IsEmpty()) || !Player.IsValid()) return Fail(Name+TEXT(" ")+Reply.Reason);
			Next(Reply);
		});
	}

	// The service request is sent only after the reconciling state commits.
	// Wait here until the driver forces a process interruption, without acknowledging it.
	void Dispatch()
	{
		Run(TEXT("dispatch"),TEXT(R"({"do":"dialogue_dispatch","session":"ferry","step":4,"offer":1,
			"service_revision":1,"service":"office","operation":"ticket","dispatch":"crossing"})"),false,
			[this](const FESGResult&)
			{
				if (Calls!=1) return Fail(TEXT("choice policy"));
				ESQLProbe::GameplayNet::Store(TEXT("Dispatched.json"),
					TEXT(R"({"dispatch":"crossing","operation":"ticket","player":"alice","fare":5})"));
			});
	}

	void Resume()
	{
		using namespace ESG;
		FString Body;
		if (!FFileHelper::LoadFileToString(Body,*(ESQLProbe::GameplayNet::Directory()/TEXT("Lookup.json"))))
			return Fail(TEXT("missing office lookup"));
		const auto Payment=Parse(Body);
		if (Str(*Payment,TEXT("dispatch"))!=TEXT("crossing") || Str(*Payment,TEXT("player"))!=TEXT("alice") ||
			Str(*Payment,TEXT("receipt"))!=TEXT("seat_one") || Int(*Payment,TEXT("fare"))!=5 || Calls!=0)
			return Fail(TEXT("wrong receipt or reconstructed choice"));
		Run(TEXT("rejoin"),TEXT(R"({"do":"dialogue_join","session":"ferry","membership":"passenger"})"),false,
			[this](const FESGResult& R)
			{
				const auto S=ESG::Parse(R.Output);
				if (ESG::Str(*S,TEXT("phase"))!=TEXT("reconciling") || S->HasField(TEXT("receipt")))
					return Fail(TEXT("missing pending dispatch"));
				Settle(false);
			});
	}

	void Settle(bool Replay)
	{
		Run(TEXT("settle"),TEXT(R"({"do":[{"do":"rule_change","key":"gold","amount":-5},
			{"do":"dialogue_resume","session":"ferry","step":4,"offer":1,"service_revision":1,
				"service":"office","operation":"ticket","dispatch":"crossing","receipt":"seat_one"}]})"),Replay,
			[this,Replay](const FESGResult&)
			{
				if (!Replay) return Settle(true);
				Run(TEXT("observer"),TEXT(R"({"do":"dialogue_view","session":"ferry"})"),false,
					[this](const FESGResult& R)
					{
						if (ESG::Parse(R.Output)->HasField(TEXT("receipt"))) return Fail(TEXT("spectator receipt leak"));
						Publish(1);
					},TEXT("bob"));
			});
	}

	void Publish(int32 Step)
	{
		const bool bRetry=!Step && Recovery();
		Run(Step?TEXT("paid"):TEXT("offer"),TEXT(R"({"do":"dialogue_view","session":"ferry","membership":"passenger"})"),
			bRetry,[this,Step,bRetry](const FESGResult& R)
			{
				using namespace ESG;
				auto View=Parse(R.Output);
				if (!bRetry && !Handle.Publish(TEXT("voyage"),TEXT("alice"),R.Revision,*View))
					return Fail(TEXT("missing offer"));
				if (Step)
				{
					if (Str(*View,TEXT("receipt"))!=TEXT("seat_one") || Str(*View,TEXT("phase"))!=TEXT("settled"))
						return Fail(TEXT("unsettled ticket"));
					Player->ClientNarrativeView(1,R.Revision,TEXT("seat_one"));
				}
				else
				{
					const auto& Options=Arr(*View,TEXT("options"));
					if (Options.Num()!=1 || Str(*Options[0]->AsObject(),TEXT("button"))!=TEXT("book"))
						return Fail(TEXT("wrong conversation"));
					// The retry uses the saved intent. No stale offer or host membership is republished.
					FJsonObject Menu;
					if (!bRetry)
					{
						Menu.SetObjectField(TEXT("tracker"),Parse(Baseline));
						Menu.SetStringField(TEXT("button"),Str(*Options[0]->AsObject(),TEXT("button")));
					}
					Player->ClientNarrativeView(0,R.Revision,bRetry ? FString(TEXT("retry")) : Json(Menu));
				}
			});
	}

	void Admit(AESGProbeController* Controller)
	{
		Player=Controller;
		auto* Channel=Controller->IntentChannel.Get();
		Channel->NativePolicy.BindLambda([this](const FString& Actor,const FString& Scope,const FESGIntent& Intent)
		{
			++Calls;
			if (Actor!=TEXT("alice") || Scope!=TEXT("voyage") ||
				Intent.Verb!=(Recovery()?TEXT("dialogue_continue"):TEXT("dialogue_choose"))) return FString();
			return Handle.Resolve(Scope,Actor,Intent);
		});
		if (!Channel->BindGameplayPlayer(TEXT("intent"),TEXT("voyage"),TEXT("alice"))) return Fail(TEXT("bind"));
		if (Recovery()) return Publish(0);
		Run(TEXT("setup"),TEXT(R"({"do":[
			{"do":"rule_fact","key":"gold","value":19},
			{"do":"quest_start","run":"board","quest_id":"port","members":["bob"],"share":true,
			 "steps":[{"quest_step_id":"go","event":"dialogue_completed","subject":"aboard","poi":"pier"},
				{"quest_step_id":"side","event":"wave","poi":"pier","optional":true},
				{"quest_step_id":"secret","event":"quiet","poi":"vault","optional":true,"quiet":true}]},
			{"do":"quest_track","run":"board","shared":true},
			{"do":"dialogue_start","session":"ferry","membership":"passenger",
			 "members":[{"player":"bob","membership":"watcher","observer":true}],
			 "nodes":{"start":{"type":"start","next":"line"},"line":{"type":"line","options":["buy"]},
				"buy":{"type":"option","button":"book","next":"desk"},
				"desk":{"type":"step","service":"office","operation":"ticket","external":true,"next":"end"},
				"end":{"type":"end","outcome":"aboard","complete":true}}},
			{"do":"quest_publish","travel":1,"revision":0}
		]})"),false,[this](const FESGResult& R)
		{
			Baseline=R.Output;
			Publish(0);
		});
	}

	void Credit()
	{
		if (Calls!=1) return Fail(TEXT("replay repeated policy"));
		Run(TEXT("advance"),TEXT(R"({"do":"quest_advance","run":"board"})"),false,
			[this](const FESGResult& R)
			{
				if (ESG::Str(*ESG::Parse(R.Output),TEXT("status"))!=TEXT("done")) return Fail(TEXT("quest credit"));
				Run(TEXT("credit"),TEXT(R"({"do":"quest_tracker","scope":"voyage","travel":1,"after":0})"),false,
					[this](const FESGResult& S)
					{
						Player->ClientNarrativeView(2,S.Revision,S.Output);
					});
			});
	}

	void Step(AESGProbeController* Controller,int32 Index)
	{
		if (bFinished || Index!=Expected || (Index && Player.Get()!=Controller)) return Fail(TEXT("unexpected guest"));
		++Expected;
		Handle.Reset();
		if (Index==0) return Admit(Controller);
		if (Index==1) return Recovery()?Resume():Dispatch();
		if (Index==2 && Recovery()) return Credit();
		if (Index==3 && Recovery()) return Done();
		Fail(TEXT("unknown step"));
	}

	// The guest's local slot uses the same run ID. The local projection survives
	// replacing the entire visible tracker with a remote publication.
	bool LocalSlot(bool Create)
	{
		using namespace ESG;
		if (Create)
		{
			Local.Scope=TEXT("home");
			Local.Issuer=TEXT("alice");
			if (!Local.Run(TEXT("quest_start"),*Parse(TEXT(R"({"run":"board","quest_id":"personal",
				"steps":[{"quest_step_id":"go","event":"finish","poi":"porch"}]})"))) ||
				!Local.Run(TEXT("quest_track"),*Parse(TEXT(R"({"run":"board"})"))) ||
				!Local.Run(TEXT("quest_publish"),*Parse(TEXT(R"({"travel":1,"revision":0})")))) return false;
		}
		if (!Local.Run(TEXT("quest_tracker"),*Parse(TEXT(R"({"scope":"home","travel":1,"after":0})")))) return false;
		return Ensure(*Local.Output,TEXT("markers")).HasField(TEXT("porch")) && !Local.Output->HasField(TEXT("feedback"));
	}

	void StartClient(AESGProbeController* Controller)
	{
		Player=Controller;
		FString Id;
		if (!LocalSlot(true) || !FParse::Value(FCommandLine::Get(),TEXT("ESGRequest="),Id) || !FGuid::Parse(Id,Choice))
			return Fail(TEXT("local slot or choice ID"));
		Continue=FGuid::NewGuid();
		Controller->IntentChannel->OnNativeBinding.AddLambda([this](bool Valid)
		{
			if (!Valid) return Fail(TEXT("lost authority"));
			bBound=true;
			Send();
		});
		Controller->IntentChannel->OnNativeReceipt.AddLambda([this](FGuid Request,const FESGReceipt& R)
		{
			if (bFinished || !Player.IsValid() || !bSent || Request!=(Expected?Continue:Choice) ||
				!R.Accepted || !R.Terminal || R.Replay!=(!Expected && Recovery()) || R.Revision!=Offer+1 ||
				!R.Output.IsEmpty() || !R.Reason.IsEmpty() || R.HasFailedStep) return Fail(TEXT("wrong receipt"));
			Offer=0;
			bSent=false;
			Player->ServerNarrativeStep(++Expected);
		});
		Controller->ServerNarrativeStep(0);
	}

	void Send()
	{
		if (!bBound || !Offer || bSent || bFinished) return;
		FESGIntent Intent;
		Intent.RequestId=Expected?Continue:Choice;
		Intent.OfferedRevision=Offer;
		Intent.Target=TEXT("ferry");
		Intent.Verb=Expected?TEXT("dialogue_continue"):TEXT("dialogue_choose");
		Intent.Selection=0;
		Intent.Version=1;
		if (!Player.IsValid()) return Fail(TEXT("guest disappeared"));
		auto* Channel=Player->IntentChannel.Get();
		if (!Expected && Recovery())
		{
			FString Saved;
			if (!FParse::Value(FCommandLine::Get(),TEXT("ESGSavedWorld="),Saved) ||
				!FGuid::Parse(Saved,Intent.WorldId) ||
				!FParse::Value(FCommandLine::Get(),TEXT("ESGSavedEpoch="),Intent.Epoch) || Intent.Epoch<1)
				return Fail(TEXT("missing saved world"));
		}
		if (!Channel->PinGameplayIntent(Intent)) return Fail(TEXT("bind world"));
		if (!Expected && !Recovery())
		{
			FJsonObject Record;
			Record.SetStringField(TEXT("world"),Intent.WorldId.ToString(EGuidFormats::Digits));
			Record.SetNumberField(TEXT("epoch"),Intent.Epoch);
			Record.SetNumberField(TEXT("revision"),Intent.OfferedRevision);
			ESQLProbe::GameplayNet::Store(TEXT("Intent.json"),ESG::Json(Record));
		}
		bSent=true;
		if (!Channel->SendGameplayIntent(Intent)) Fail(TEXT("guest admission"));
	}

	void View(AESGProbeController* Controller,int32 Index,int64 Revision,const FString& Snapshot)
	{
		using namespace ESG;
		if (bFinished || Index!=Expected || Player.Get()!=Controller || Revision<1 || Offer)
			return Fail(TEXT("stale publication"));
		if (!Index && Recovery())
		{
			if (Snapshot!=TEXT("retry")) return Fail(TEXT("prior offer disclosed"));
		}
		else if (Index==1)
		{
			if (Snapshot!=TEXT("seat_one")) return Fail(TEXT("missing ticket"));
		}
		else
		{
			auto V=Parse(Snapshot);
			if (Index==0)
			{
				if (V->Values.Num()!=2 || Str(*V,TEXT("button"))!=TEXT("book") || !Obj(*V,TEXT("tracker")))
					return Fail(TEXT("missing guest button"));
				V=Clone(*Obj(*V,TEXT("tracker")));
			}
			auto& Points=Ensure(*V,TEXT("markers"));
			if (Str(*V,TEXT("scope"))!=TEXT("voyage") || Int(*V,TEXT("travel"))!=1 ||
				Snapshot.Contains(TEXT("porch")) || Snapshot.Contains(TEXT("secret")) || Snapshot.Contains(TEXT("vault")))
				return Fail(TEXT("wrong tracker scope"));
			if (Index==2)
			{
				auto& Feedback=Ensure(*V,TEXT("feedback"));
				if (Points.Values.Num() || Feedback.Values.Num()!=1 || !Feedback.HasField(TEXT("board")) ||
					!LocalSlot(false)) return Fail(TEXT("credit or local return"));
				Controller->ServerNarrativeStep(3);
				return Done();
			}
			if (Points.Values.Num()!=1 || Int(Ensure(Points,TEXT("pier")),TEXT("count"))!=2 || V->HasField(TEXT("feedback")))
				return Fail(TEXT("shared marker"));
		}
		Offer=Revision;
		Send();
	}
};

static FESGNarrativeNet NarrativeNet;
void AESGProbeController::ServerNarrativeStep_Implementation(int32 Step)
{
	if (NarrativeNet.Enabled()) NarrativeNet.Step(this,Step);
}
void AESGProbeController::ClientNarrativeView_Implementation(int32 Step,int64 Revision,const FString& Snapshot)
{
	if (NarrativeNet.Enabled()) NarrativeNet.View(this,Step,Revision,Snapshot);
}
