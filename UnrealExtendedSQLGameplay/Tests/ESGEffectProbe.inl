// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// One disposable authority and one owning guest. Timing records are written
// independently and compared only after both processes report completion.
struct FESGEffectNet
{
	static constexpr int32 Probes=7, Readings=12;
	TWeakPtr<FESQLSession> Session;
	TWeakObjectPtr<AESGProbeController> Player;
	FTimerHandle Pulse;
	FGuid View, StartKey, StopKey;
	FESGEffectTimer Timer;
	FESGEffectTimerAnchor Last;
	TArray<TSharedPtr<FJsonValue>> Trace;
	TArray<TSharedPtr<FJsonValue>> Timing;
	int64 Origin=0, Sent=0, Previous=0;
	int64 OfferRevision=0, RunningRevision=0, Occurrence=0;
	int32 Exchanges=0, Phase=-1, Samples=0, Replies=0, Calls=0;
	bool bBound=false, bMeasuring=false, bRemoved=false, bRevoked=false, bFinished=false;

	static bool Enabled() { return FParse::Param(FCommandLine::Get(),TEXT("ESGEffects")); }
	static int64 Now() { return int64(FPlatformTime::Seconds()*1000.); }

	void Abort(const FString& Error)
	{
		if (bFinished) return;
		bFinished=true;
		ESQLProbe::GameplayNet::Finish(TEXT("effects phase ")+LexToString(Phase)+TEXT(" ")+Error);
	}

	void Save()
	{
		using namespace ESQLProbe::GameplayNet;
		if (bFinished) return;
		bFinished=true;
		Player->GetWorldTimerManager().ClearTimer(Pulse);
		FJsonObject Result;
		Result.SetStringField(TEXT("role"),Role);
		Result.SetBoolField(TEXT("iris"),bIris);
		Result.SetBoolField(TEXT("passed"),true);
		Result.SetBoolField(TEXT("revoked"),bRevoked);
		Result.SetNumberField(TEXT("calls"),Calls);
		Result.SetNumberField(TEXT("replies"),Replies);
		Result.SetNumberField(TEXT("exchanges"),Exchanges);
		Result.SetNumberField(TEXT("origin_ms"),Origin);
		Result.SetArrayField(TEXT("trace"),Trace);
		Result.SetArrayField(TEXT("latency"),Timing);
		Store(TEXT("Result.json"),ESG::Json(Result));
	}

	void Record(int64 Stamp, int64 Left, bool Frozen)
	{
		auto Row=MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("stage"),Phase);
		Row->SetNumberField(TEXT("stamp_ms"),Stamp);
		Row->SetNumberField(TEXT("remaining_ms"),Left);
		Row->SetBoolField(TEXT("paused"),Frozen);
		Trace.Add(MakeShared<FJsonValueObject>(Row));
	}

	// Authority. The worker clock advances with real elapsed milliseconds.
	bool Clock()
	{
		auto Db=Session.Pin();
		return Db && Db->IsOpen() && Db->SetWorldTimeUs((Now()-Origin)*1000);
	}

	void Submit(const FString& Key, const FString& Plan, bool Preview, TFunction<void(const FJsonObject&)> Done)
	{
		auto Db=Session.Pin();
		if (!Db || !Clock() || !Player.IsValid()) return Abort(TEXT("clock or world"));
		FESGRequest R;
		R.Scope=TEXT("dash_trial");
		R.Issuer=TEXT("server");
		R.Request=Key;
		R.Now=Db->GetWorldTimeUs()/1000;
		R.Input=Plan;
		R.bPreview=Preview;
		ESG::Submit(Db.ToSharedRef(),R,[this,R,Done=MoveTemp(Done)](FESGResult Result)
		{
			if (bFinished) return;
			if (!Player.IsValid() || !Result.bAccepted || Result.bReplay || Result.bTerminal==R.bPreview)
				return Abort(R.Request+TEXT(" ")+Result.Reason);
			auto Row=ESG::Parse(Result.Output);
			Row->SetNumberField(TEXT("clock_ms"),R.Now);
			Row->SetNumberField(TEXT("scope_revision"),Result.Revision-int64(R.bPreview));
			Done(*Row);
		});
	}

	void Join(AESGProbeController* Controller)
	{
		if (Player.IsValid() || ESQLProbe::GameplayNet::Connections!=1) return Abort(TEXT("duplicate login"));
		Player=Controller;
		View=FGuid::NewGuid();
		Origin=Now();
		Controller->GetWorldTimerManager().SetTimer(Pulse,FTimerDelegate::CreateLambda([this]()
		{
			if (!bFinished && !Clock()) Abort(TEXT("host clock"));
		}),.02f,true);
		Submit(TEXT("setup"),TEXT(R"({"do":[
			{"do":"attribute_add","owner":"ada","attributes":{"stamina":{"kind":"pool","amount":20,"whole":true},"private":{"amount":777}}},
			{"do":"effect_define","effect":"wind","duration_ms":20000},
			{"do":"effect_use_def","use":"dash","version":1,"cooldown_ms":30000,"cancellable":true,
			 "costs":[{"attribute":"stamina","amount":12}],"effects":[{"effect":"wind"}]}
		]})"),false,[this](const FJsonObject& Row)
		{
			if (ESG::Int(Row,TEXT("scope_revision"))!=1) return Abort(TEXT("first revision"));
			Phase=0;
			auto* Channel=Player->IntentChannel.Get();
			Channel->NativePolicy.BindLambda([this](const FString& Actor,const FString& Scope,const FESGIntent& Intent)
			{
				++Calls;
				const int64 Expected=Calls==1 ? 1 : Calls==2 ? 2 : 4;
				if (Actor!=TEXT("ada") || Scope!=TEXT("dash_trial") || Intent.OfferedRevision!=Expected ||
					!bBound || Calls>3 || Phase!=(Calls==3 ? 3 : 0)) return FString();
				return UESGEffectActionPolicy::ResolveEffectAction(Actor,Intent,TEXT("dash"),1,Calls==3 ? 1 : 0);
			});
			bBound=Channel->BindGameplayPlayer(TEXT("intent"),TEXT("dash_trial"),TEXT("ada"));
			if (!bBound) return Abort(TEXT("binding"));
			Player->ClientEffectOffer(View,ESG::Int(Row,TEXT("scope_revision")));
		});
	}

	void Ping(AESGProbeController* Controller, int32 Exchange)
	{
		if (Controller!=Player.Get() || !bBound || Phase!=0 || Exchange!=++Exchanges || Exchanges>Probes || !Clock())
			return Abort(TEXT("clock exchange"));
		Controller->ClientEffectPong(Exchange,Now()-Origin);
	}

	void Publish()
	{
		Submit(TEXT("time_")+LexToString(Phase),TEXT(R"({"do":"effect_left","owner":"ada","handle":"effect_1"})"),
			true,[this](const FJsonObject& Row)
		{
			const int64 Revision=ESG::Int(Row,TEXT("scope_revision"));
			if (Revision!=Phase+1) return Abort(TEXT("scope revision ")+LexToString(Revision));
			if (Phase==4)
			{
				if (ESG::Int(Row,TEXT("count"),-1)!=0 || Calls!=3) return Abort(TEXT("cancellation"));
				bBound=false;
				bRevoked=!Player->IntentChannel->BindGameplayPlayer(TEXT("intent"),TEXT("dash_trial"),{});
				if (!bRevoked) return Abort(TEXT("revoke"));
				Player->ClientEffectAnchor(View,Phase,{});
				return;
			}
			FESGEffectTimerAnchor A;
			if (ESG::Int(Row,TEXT("use_occurrence"))!=1 || !FESGEffectTimerAnchor::Project(bBound,View,TEXT("ada"),1,
				TEXT("effect_1"),ESG::Int(Row,TEXT("clock_ms")),Row,A) || A.Revision!=Phase || A.bPaused!=(Phase==2))
				return Abort(TEXT("projection"));
			Record(A.HostMs,A.RemainingMs,A.bPaused);
			Player->ClientEffectAnchor(View,Phase,{A.Generation,A.Revision,A.HostMs,A.RemainingMs,A.NextMs,
				int64(A.bPaused),Revision,ESG::Int(Row,TEXT("use_occurrence"))});
		});
	}

	void Step(AESGProbeController* Controller, int32 Index)
	{
		if (Controller!=Player.Get() || Phase!=Index || Exchanges!=Probes || Index<0 || Index>4)
			return Abort(TEXT("step"));
		if (Index==4)
		{
			if (bRevoked && Trace.Num()==3) return Save();
			return Abort(TEXT("missing revocation"));
		}
		++Phase;
		if (Index==0 || Index==3) return Publish();
		const bool Pause=Index==1;
		const FString Plan=FString::Printf(TEXT(R"({"do":"%s","owner":"ada","handle":"effect_1","generation":1,"revision":%d,"reason":"stasis"})"),
			Pause ? TEXT("effect_stop") : TEXT("effect_keep"),Index);
		Submit(Pause ? TEXT("freeze") : TEXT("resume"),Plan,false,[this](const FJsonObject&){ Publish(); });
	}

	// Guest. Binding and offer travel on different replicated objects.
	void StartClient(AESGProbeController* Controller)
	{
		Player=Controller;
		StartKey=FGuid::NewGuid();
		StopKey=FGuid::NewGuid();
		Controller->IntentChannel->OnNativeBinding.AddLambda([this](bool Valid)
		{
			if (Valid)
			{
				bBound=true;
				return BeginTiming();
			}
			if (Phase!=3 || Replies!=5) return Abort(TEXT("premature revocation"));
			bBound=false;
			bRevoked=true;
			Timer.Revoke(View);
			CheckRemoved();
		});
		Controller->ServerEffectJoin();
	}

	void Offer(AESGProbeController* Controller, FGuid Grant, int64 Revision)
	{
		if (Controller!=Player.Get() || View.IsValid() || Revision!=1 || !Timer.Bind(Grant,1)) return Abort(TEXT("offer"));
		View=Grant;
		OfferRevision=Revision;
		BeginTiming();
	}

	void BeginTiming()
	{
		if (bMeasuring || !bBound || !View.IsValid()) return;
		bMeasuring=true;
		Phase=0;
		Sent=Now();
		Player->ServerEffectPing(1);
	}

	void Pong(AESGProbeController* Controller, int32 Exchange, int64 HostMs)
	{
		const int64 Received=Now();
		if (Controller!=Player.Get() || Exchange!=++Exchanges || !Timer.Observe(View,Sent,Received,HostMs))
			return Abort(TEXT("stale synchronization"));
		Timing.Add(MakeShared<FJsonValueNumber>(Received-Sent));
		if (Exchanges==Probes) return Send();
		Sent=Now();
		Controller->ServerEffectPing(Exchange+1);
	}

	void Send()
	{
		if (bFinished || !Player.IsValid()) return;
		auto* Channel=Player->IntentChannel.Get();
		auto* Node=Replies>=3 ? UESGEffectAction::CancelEffectAction(Channel,Occurrence,1,RunningRevision,StopKey)
			: UESGEffectAction::UseEffectAction(Channel,TEXT("dash"),1,Replies==2 ? RunningRevision : OfferRevision,
				Replies==2 ? FGuid::NewGuid() : StartKey);
		const int64 Before=Now();
		Node->OnNativeResult.AddLambda([this,Before](const FESGReceipt& Receipt)
		{
			if (bFinished) return;
			const bool Allowed=Replies!=2;
			if (!Receipt.Terminal || Receipt.Accepted!=Allowed || Receipt.Replay!=(Replies==1 || Replies==4) ||
				Receipt.Revision!=(Replies>=3 ? 5 : 2) || !Receipt.Output.IsEmpty() || Receipt.HasFailedStep ||
				(Allowed ? !Receipt.Reason.IsEmpty() : Receipt.Reason!=TEXT("refused")))
				return Abort(TEXT("receipt ")+LexToString(Replies)+TEXT(" ")+Receipt.Reason);
			Timing.Add(MakeShared<FJsonValueNumber>(Now()-Before));
			if (Replies==0) RunningRevision=Receipt.Revision;
			if (++Replies==3 || Replies==5) Player->ServerEffectStep(Phase);
			else Player->GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateLambda([this]{ Send(); }));
		});
		Node->Activate();
	}

	void Anchor(AESGProbeController* Controller, FGuid Grant, int32 Index, const TArray<int64>& Fields)
	{
		if (Controller!=Player.Get() || Grant!=View || Index!=Phase+1) return Abort(TEXT("wrong timer"));
		if (Index==4)
		{
			if (!Fields.IsEmpty()) return Abort(TEXT("payload after withdrawal"));
			bRemoved=true;
			Timer.Revoke(View);
			return CheckRemoved();
		}
		if (!bBound || Fields.Num()!=8 || Fields[0]!=1 || Fields[1]!=Index || Fields[3]<=0 || Fields[4]!=-1 ||
			Fields[5]!=int64(Index==2) || Fields[6]!=Index+1 || Fields[7]!=1) return Abort(TEXT("timer shape"));
		FESGEffectTimerAnchor A;
		A.Grant=Grant;
		A.Generation=Fields[0];
		A.Revision=Fields[1];
		A.HostMs=Fields[2];
		A.RemainingMs=Fields[3];
		A.NextMs=Fields[4];
		A.bPaused=Fields[5]!=0;
		if (!Timer.Accept(A) || Timer.Accept(A) || (Index>1 && Timer.Accept(Last))) return Abort(TEXT("timer order"));
		Last=A;
		RunningRevision=Fields[6];
		Occurrence=Fields[7];
		Phase=Index;
		Samples=0;
		Player->GetWorldTimerManager().SetTimer(Pulse,FTimerDelegate::CreateLambda([this](){ Read(); }),.05f,true);
	}

	void Read()
	{
		if (bFinished) return;
		const int64 Stamp=Now();
		int64 Left=0;
		if (!Timer.Remaining(Stamp,Left) || Left<=0 || (Samples>0 && (Left>Previous || (Phase==2 && Left!=Previous))))
			return Abort(TEXT("presentation"));
		Record(Stamp,Left,Last.bPaused);
		Previous=Left;
		if (++Samples!=Readings) return;
		Player->GetWorldTimerManager().ClearTimer(Pulse);
		if (Phase==3) Send();
		else Player->ServerEffectStep(Phase);
	}

	void CheckRemoved()
	{
		if (!bRemoved || !bRevoked || bFinished) return;
		int64 Left=0;
		if (Timer.Remaining(Now(),Left) || Timer.Accept(Last)) return Abort(TEXT("revoked anchor visible"));
		auto* Node=UESGEffectAction::UseEffectAction(Player->IntentChannel.Get(),TEXT("dash"),1,5,FGuid::NewGuid());
		Node->OnNativeResult.AddLambda([this](const FESGReceipt& Result)
		{
			if (Result.Terminal || Result.Accepted || Result.Reason!=TEXT("not_submitted")) return Abort(TEXT("revoked action"));
			Player->ServerEffectStep(4);
			Save();
		});
		Node->Activate();
	}
};

static FESGEffectNet EffectNet;
