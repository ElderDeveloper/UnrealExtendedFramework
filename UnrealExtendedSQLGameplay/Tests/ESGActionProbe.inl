// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Disposable loopback fixture. One host, one authenticated miner at a time.
// The launcher terminates the first client after SQL commit. Its replacement
// has only the original request ID and a newly authorized controller.
struct FESGActionNet
{
	TWeakPtr<FESQLSession> Session;
	TWeakObjectPtr<AESGProbeController> Player;
	FTimerHandle Poll;
	FGuid Grant, Request;
	FESGActionMirror Mirror;
	FESGActionView ActiveRow, CompletedRow;
	TArray<TSharedPtr<FJsonValue>> Trace;
	int32 Stage=-1, Calls=0, Replies=0;
	bool bBound=false, bSent=false, bFinished=false, bRevoked=false, bCue=false;
	bool bCorrected=false, bReadDenied=false, bSpectatorDenied=false, bSettlementReplay=false;

	static bool Enabled() { return FParse::Param(FCommandLine::Get(),TEXT("ESGActions")); }

	void Abort(const FString& Error)
	{
		if (bFinished) return;
		bFinished=true;
		ESQLProbe::GameplayNet::Finish(TEXT("action step ")+LexToString(Stage)+TEXT(" ")+Error);
	}

	void Record(const FESGActionView& Row)
	{
		auto Item=MakeShared<FJsonObject>();
		Item->SetNumberField(TEXT("revision"),Row.Revision);
		Item->SetNumberField(TEXT("action_revision"),Row.ActionRevision);
		Item->SetNumberField(TEXT("sequence"),Row.Sequence);
		Item->SetNumberField(TEXT("pulse"),Row.Pulse);
		Item->SetNumberField(TEXT("phase"),int32(Row.Phase));
		Trace.Add(MakeShared<FJsonValueObject>(MoveTemp(Item)));
	}

	void Save()
	{
		using namespace ESQLProbe::GameplayNet;
		if (bFinished) return;
		if (!bRevoked || !bCorrected || !bCue || Trace.Num()!=2) return Abort(TEXT("missing coverage"));
		bFinished=true;
		FJsonObject Result;
		Result.SetStringField(TEXT("role"),Role);
		Result.SetBoolField(TEXT("iris"),bIris);
		Result.SetBoolField(TEXT("passed"),true);
		Result.SetBoolField(TEXT("revoked"),bRevoked);
		Result.SetBoolField(TEXT("corrected"),bCorrected);
		Result.SetBoolField(TEXT("spectator_cue"),bCue);
		Result.SetStringField(TEXT("request"),Request.ToString(EGuidFormats::Digits));
		Result.SetArrayField(TEXT("trace"),Trace);
		Result.SetArrayField(TEXT("domains"),DomainViews);
		Result.SetNumberField(TEXT("domain_replays"),DomainReplays);
		Result.SetNumberField(TEXT("domain_calls"),DomainCalls);
		if (Role==TEXT("guest"))
			Result.SetNumberField(TEXT("replays"),Replies);
		else
		{
			Result.SetNumberField(TEXT("connections"),Connections);
			Result.SetBoolField(TEXT("disconnected"),bLost);
			Result.SetNumberField(TEXT("calls"),Calls);
			Result.SetBoolField(TEXT("pending_read_denied"),bReadDenied);
			Result.SetBoolField(TEXT("spectator_read_denied"),bSpectatorDenied);
			Result.SetBoolField(TEXT("settlement_replay"),bSettlementReplay);
		}
		Store(TEXT("Result.json"),ESG::Json(Result));
	}

	// Authority
	void Submit(const FString& Key, const FString& Body, int64 Revision, bool Replay, TFunction<void()> Then)
	{
		auto Db=Session.Pin();
		if (!Db || !Db->IsOpen() || !Player.IsValid()) return Abort(TEXT("missing host"));
		FESGRequest R;
		R.Scope=TEXT("quarry");
		R.Issuer=TEXT("miner");
		R.Request=Key;
		R.Input=Body;
		R.Now=Db->GetWorldTimeUs()/1000;
		ESG::Submit(Db.ToSharedRef(),R,[this,Key,Revision,Replay,Then=MoveTemp(Then)](FESGResult Result)
		{
			if (bFinished) return;
			if (!Player.IsValid() || !Result.bAccepted || !Result.bTerminal || Result.Revision!=Revision ||
				Result.bReplay!=Replay || (Replay && !Result.Events.IsEmpty()))
				return Abort(Key+TEXT(" ")+Result.Reason);
			Then();
		});
	}

	void ReadOwner(TFunction<void(FESGActionView)> Reply)
	{
		auto Db=Session.Pin();
		if (!Db || !Player.IsValid() || !bBound) return Abort(TEXT("missing owner"));
		FESGActionView::Read(Db.ToSharedRef(),TEXT("quarry"),TEXT("miner"),TEXT("dig_one"),Grant,
			[this,Ticket=Grant,Controller=Player]()
			{
				return !bFinished && bBound && Controller.IsValid() && Player==Controller && Grant==Ticket;
			},MoveTemp(Reply));
	}

	void Join(AESGProbeController* Controller)
	{
		using namespace ESQLProbe::GameplayNet;
		if (!Controller || bFinished || Connections<1 || Connections>2 ||
			(Connections==1 ? Stage!=-1 : (!bLost || !bCommitted || Stage!=-2))) return Abort(TEXT("unexpected join"));
		Player=Controller;
		Grant=FGuid::NewGuid();
		Stage=0;
		if (Connections==2) return BindMiner();
		Submit(TEXT("setup"),TEXT(R"({"do":[
			{"do":"rule_fact","key":"energy","value":3},
			{"do":"dynamic_set_source","source":"rank","revision":0,"grants":{"training":1}},
			{"do":"dynamic_set_source","source":"tool","revision":0,"grants":{"echo":1}},
			{"do":"dynamic_set_source","source":"charm","revision":0,"grants":{"bonus":1}},
			{"do":"dynamic_define","action":"mine","revision":0,"definition":{
				"costs":[{"do":"rule_change","key":"energy","amount":-1}],
				"root":{"id":"core","type":"action","event":"swing","params":{"do":"rule_change","key":"ore","amount":2,"max":15}},
				"modifiers":{
					"training":{"ops":[{"op":"stat","target":{"id":"core"},"value":1}]},
					"echo":{"ops":[{"op":"wrap","match":"exact","target":{"id":"core"},
						"node":{"type":"repeat","id":"echo","params":{"times":2},"children":["$wrapped"]}}]},
					"bonus":{"ops":[{"op":"rule","event":"swing","key":"gem","frequency":2,
						"node":{"type":"action","id":"gem","params":{"do":"rule_change","key":"gems","amount":1}}}]}
				}
			}}
		]})"),1,false,[this]{ BindMiner(); });
	}

	void BindMiner()
	{
		using namespace ESQLProbe::GameplayNet;
		auto* Channel=Player->IntentChannel.Get();
		Channel->NativePolicy.BindLambda([this](const FString& Actor,const FString& Scope,const FESGIntent& Intent)
		{
			if (++Calls!=1 || !bBound || Stage!=0 || Actor!=TEXT("miner") || Scope!=TEXT("quarry") ||
				Intent.Verb!=TEXT("dynamic_start") || Intent.Target!=TEXT("pick") || Intent.Version!=1 ||
				Intent.Selection!=7 || Intent.OfferedRevision!=1) return FString();
			Request=Intent.RequestId;
			// Resolve the slot on the host. No activation ID, definition, power
			// source, target, price or seed is accepted from the connection.
			return FString::Printf(TEXT(R"({"do":"dynamic_start","activation":"dig_one","action":"mine",
				"input_slot":"pick","input_generation":3,"sequence":%d,"input_revision":3,"definition_revision":1})"),Intent.Selection);
		});
		bBound=Channel->BindGameplayPlayer(TEXT("intent"),TEXT("quarry"),TEXT("miner"));
		if (!bBound) return Abort(TEXT("bind miner"));
		Player->ClientActionOffer(Grant,1);
		if (Connections!=1) return;
		Player->GetWorldTimerManager().SetTimer(Poll,FTimerDelegate::CreateLambda([this]()
		{
			auto Db=Session.Pin();
			if (bFinished || !Player.IsValid() || !Db || !Calls || Db->NumPending()) return;
			ReadOwner([this](FESGActionView Row)
			{
				if (Row.Grant!=Grant || Row.Revision!=2 || Row.ActionRevision!=1 || Row.Sequence!=7 ||
					Row.Phase!=EESGActionPhase::Active || Row.Pulse!=0) return Abort(TEXT("uncommitted start"));
				Stage=-2;
				bBound=false;
				bCommitted=true;
				Store(TEXT("Committed.txt"),TEXT("active"));
			});
			Player->GetWorldTimerManager().ClearTimer(Poll);
		}),.05f,true);
	}

	void Publish(bool Complete)
	{
		ReadOwner([this,Complete](FESGActionView Row)
		{
			if (!Player.IsValid() || Row.Grant!=Grant || Row.Revision!=(Complete?4:2) || Row.ActionRevision!=(Complete?2:1) ||
				Row.Sequence!=7 || Row.Pulse!=int64(Complete) || Row.Phase!=(Complete?EESGActionPhase::Completed:EESGActionPhase::Active))
				return Abort(TEXT("unexpected authority view"));
			Record(Row);
			Player->ClientActionRow(Grant,Row.Revision,Row.ActionRevision,Row.Sequence,Row.Pulse,uint8(Row.Phase));
		});
	}

	void Settle()
	{
		const FString Body=TEXT(R"({"do":"dynamic_settle_pulse","activation":"dig_one","revision":1,"ordinal":1,"input_generation":3})");
		Submit(TEXT("settle"),Body,4,false,[this,Body]()
		{
			Submit(TEXT("settle"),Body,4,true,[this]()
			{
				bSettlementReplay=true;
				// Delay the complete view until the miner has acknowledged the
				// correction and hidden the earlier, still active presentation.
				Player->ClientActionCorrect(Grant,4,7);
			});
		});
	}

	// Keep the replacement connection. A separate binding leaves the original
	// mining ledger unchanged. Every offer permits only one authenticated slot.
	FGuid DomainTicket;
	FESGActionMirror DomainMirror;
	TArray<int64> DomainJobs;
	TArray<TSharedPtr<FJsonValue>> DomainViews;
	int64 DomainRevision=0;
	int32 DomainTurn=0, DomainCalls=0, DomainReplays=0;
	bool bDomainBound=false, bDomainPending=false, bDomainRetry=false;

	FString Name() const
	{
		static const TCHAR* Names[]={TEXT("fish"),TEXT("fish"),TEXT("harvest"),TEXT("harvest"),TEXT("harvest"),
			TEXT("cast"),TEXT("cast"),TEXT("manufacture"),TEXT("manufacture")};
		return Names[DomainTurn];
	}
	FString Activation() const { return Name()+TEXT("_")+LexToString(DomainTurn); }
	void DomainView(int64 Revision)
	{
		auto Row=MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("request"),DomainTicket.ToString(EGuidFormats::Digits));
		Row->SetNumberField(TEXT("revision"),Revision);
		Row->SetNumberField(TEXT("sequence"),DomainTurn+1);
		DomainViews.Add(MakeShared<FJsonValueObject>(MoveTemp(Row)));
	}

	void DomainWrite(const FString& Id,const FString& Body,TFunction<void()> Next,bool Replay=false)
	{
		auto Db=Session.Pin();
		if (!Db || !Player.IsValid()) return Abort(TEXT("missing domain owner"));
		FESGRequest R;
		R.Scope=TEXT("domains");
		R.Issuer=TEXT("miner");
		R.Request=Id;
		R.Input=Body;
		R.Now=Db->GetWorldTimeUs()/1000;
		ESG::Submit(Db.ToSharedRef(),R,[this,Id,Body,Next=MoveTemp(Next),Replay](FESGResult Answer) mutable
		{
			if (bFinished) return;
			if (!Player.IsValid() || !Answer.bAccepted || !Answer.bTerminal || Answer.bReplay!=Replay ||
				Answer.Revision!=DomainRevision+int64(!Replay)) return Abort(Id+TEXT(" ")+Answer.Reason);
			if (Replay)
			{
				if (!Answer.Events.IsEmpty()) return Abort(TEXT("duplicate domain callback"));
				++DomainReplays;
				return Next();
			}
			++DomainRevision;
			for (const auto& Event : Answer.Events)
			{
				const auto& Row=*Event->AsObject();
				if (ESG::Str(Row,TEXT("event"))!=TEXT("dynamic_trigger_queued")) continue;
				DomainJobs.Add(ESG::Int(Row,TEXT("seq")));
				if (Name()!=TEXT("cast") || DomainJobs.Num()>6 || ESG::Int(Row,TEXT("event_id"))!=DomainJobs.Num() ||
					ESG::Int(Row,TEXT("generation"))!=(DomainJobs.Num()+1)/2) return Abort(TEXT("wrong spell generation"));
			}
			DomainWrite(Id,Body,MoveTemp(Next),true);
		});
	}

	void BeginDomains()
	{
		using namespace ESG;
		auto Setup=Parse(TEXT(R"({"do":[{"do":"dynamic_set_source","source":"kit","revision":0,"grants":{"echo":1,"chain":1}}]})"));
		auto Steps=Arr(*Setup,TEXT("do"));
		for (const auto* Key : {TEXT("fish"),TEXT("harvest"),TEXT("cast"),TEXT("manufacture")})
		{
			const FString Action=Key;
			auto Fee=Parse(TEXT(R"({"do":"rule_fact","value":4})"));
			Fee->SetStringField(TEXT("key"),Action);
			Steps.Add(MakeShared<FJsonValueObject>(Fee));
			auto Define=Parse(TEXT(R"({"do":"dynamic_define","revision":0,"definition":{
				"wait_for":["result"],"callbacks":{"result":{"generation":9}},
				"costs":[{"do":"rule_change","amount":-1,"min":0}],
				"root":{"type":"action","id":"core","params":{"do":"rule_emit","event":"sample"}},
				"modifiers":{"echo":{"ops":[{"op":"wrap","target":{"id":"core"},"match":"exact",
					"node":{"type":"repeat","id":"double","params":{"times":2},"children":["$wrapped"]}}]}}}})"));
			Define->SetStringField(TEXT("action"),Action);
			auto& Def=Ensure(*Define,TEXT("definition"));
			Ensure(Ensure(Def,TEXT("callbacks")),TEXT("result")).SetStringField(TEXT("provider"),Action);
			Arr(Def,TEXT("costs"))[0]->AsObject()->SetStringField(TEXT("key"),Action);
			auto& Core=Ensure(Def,TEXT("root"));
			Ensure(Core,TEXT("params")).SetStringField(TEXT("event"),Action);
			if (Action==TEXT("harvest"))
				Def.SetObjectField(TEXT("root"),Parse(TEXT(R"({"type":"periodic","id":"core","params":{"frequency":5},"children":[
					{"type":"action","id":"rare","params":{"do":"rule_emit","event":"bonus"}},
					{"type":"action","id":"plain","params":{"do":"rule_emit","event":"harvest"}}]})")));
			if (Action==TEXT("cast"))
			{
				Core.SetStringField(TEXT("event"),TEXT("hit"));
				Def.SetNumberField(TEXT("generation_limit"),3);
				Ensure(Def,TEXT("modifiers")).SetObjectField(TEXT("chain"),Parse(TEXT(R"({"ops":[
					{"op":"rule","key":"chain","event":"hit","generation":4,"defer":true,
					"node":{"type":"action","id":"jump","event":"hit","params":{"do":"rule_change","key":"heat","amount":1}}}]})")));
			}
			Steps.Add(MakeShared<FJsonValueObject>(Define));
		}
		Setup->SetArrayField(TEXT("do"),Steps);
		DomainWrite(TEXT("setup"),Json(*Setup),[this]()
		{
			auto* Channel=Player->IntentChannel.Get();
			Channel->NativePolicy.BindLambda([this](const FString& Actor,const FString& Scope,const FESGIntent& I)
			{
				if (++DomainCalls!=DomainTurn+1 || Stage!=4 || !bBound || Actor!=TEXT("miner") || Scope!=TEXT("domains") ||
					I.RequestId!=DomainTicket || I.Verb!=TEXT("dynamic_start") || I.Version!=1 || I.Target!=Name() ||
					I.OfferedRevision!=DomainRevision || I.Selection!=DomainTurn+1) return FString();
				return FString::Printf(TEXT(R"({"do":"dynamic_start","action":"%s","activation":"%s","input_slot":"tool",
					"input_generation":4,"sequence":%d,"input_revision":%d,"definition_revision":1})"),
					*Name(),*Activation(),DomainTurn+1,DomainTurn*2+1);
			});
			if (!Channel->BindGameplayPlayer(TEXT("intent"),TEXT("domains"),TEXT("miner"))) return Abort(TEXT("domain binding"));
			OfferDomain();
		});
	}

	void OfferDomain()
	{
		DomainTicket=FGuid::NewGuid();
		DomainJobs.Reset();
		Player->ClientActionOffer(DomainTicket,DomainRevision);
	}
	void DispatchDomain(int32 Index)
	{
		if (DomainJobs.IsValidIndex(Index))
		{
			const FString Body=FString::Printf(TEXT(R"({"do":"dynamic_dispatch","activation":"%s","event":%d,"seq":%lld})"),
				*Activation(),Index+1,DomainJobs[Index]);
			return DomainWrite(TEXT("job_")+Activation()+TEXT("_")+LexToString(Index),Body,[this,Index](){ DispatchDomain(Index+1); });
		}
		if (DomainJobs.Num()!=(Name()==TEXT("cast") ? 6 : 0)) return Abort(TEXT("unfinished spell"));
		auto Db=Session.Pin();
		if (!Db) return Abort(TEXT("domain read"));
		FESGActionView::Read(Db.ToSharedRef(),TEXT("domains"),TEXT("miner"),Activation(),DomainTicket,
			[this,Ticket=DomainTicket](){return !bFinished && bBound && Player.IsValid() && Ticket==DomainTicket;},
			[this](FESGActionView V)
			{
				if (V.Grant!=DomainTicket || V.Phase!=EESGActionPhase::Completed || V.Revision!=DomainRevision ||
					V.Sequence!=DomainTurn+1 || V.ActionRevision!=2 || V.Pulse!=1) return Abort(TEXT("domain completion"));
				DomainView(V.Revision);
				Player->ClientActionRow(V.Grant,V.Revision,V.ActionRevision,V.Sequence,V.Pulse,uint8(V.Phase));
			});
	}
	void DomainAck(int32 Step)
	{
		if (DomainTurn>=9 || DomainCalls!=DomainTurn+1) return Abort(TEXT("domain admission"));
		if (Step==100+DomainTurn && DomainViews.Num()==DomainTurn)
		{
			++DomainRevision; // The owner acknowledged the committed start.
			const FString Remove=FString::Printf(TEXT(R"({"do":"dynamic_set_source","source":"kit","revision":%d,"grants":{}})"),DomainTurn*2+1);
			return DomainWrite(TEXT("remove_")+Activation(),Remove,[this]()
			{
				const FString Body=FString::Printf(TEXT(R"({"do":"dynamic_resume","activation":"%s","slot":"result",
					"generation":9,"provider":"%s","settle":true,"input_generation":4,"ordinal":1,"revision":1})"),*Activation(),*Name());
				DomainWrite(TEXT("resolve_")+Activation(),Body,[this](){ DispatchDomain(0); });
			});
		}
		if (Step!=200+DomainTurn || DomainViews.Num()!=DomainTurn+1) return Abort(TEXT("domain sequence"));
		if (++DomainTurn==9) return RevokeMiner();
		const FString Restore=FString::Printf(TEXT(R"({"do":"dynamic_set_source","source":"kit","revision":%d,"grants":{"echo":1,"chain":1}})"),DomainTurn*2);
		DomainWrite(TEXT("restore_")+Activation(),Restore,[this](){ OfferDomain(); });
	}

	void SendDomain()
	{
		if (bDomainPending || !bDomainBound || !DomainTicket.IsValid() || bFinished) return;
		FESGIntent Press;
		Press.Verb=TEXT("dynamic_start");
		Press.Target=Name();
		Press.Selection=DomainTurn+1;
		Press.OfferedRevision=DomainRevision;
		Press.Version=1;
		Press.RequestId=DomainTicket;
		bDomainPending=true;
		if (!Player.IsValid() || !Player->IntentChannel->SendGameplayIntent(Press)) Abort(TEXT("domain request"));
	}
	void DomainReceipt(FGuid Id,const FESGReceipt& Receipt)
	{
		if (Id!=DomainTicket || !bDomainPending || !Receipt.Accepted || !Receipt.Terminal || Receipt.Replay!=bDomainRetry ||
			Receipt.Revision!=DomainRevision+1 || Receipt.HasFailedStep || !Receipt.Output.IsEmpty() || !Receipt.Reason.IsEmpty())
			return Abort(TEXT("domain receipt ")+Receipt.Reason);
		bDomainPending=false;
		if (!bDomainRetry) return Player->ServerActionAck(100+DomainTurn);
		DomainTicket.Invalidate();
		bDomainRetry=false;
		++DomainReplays;
		Player->ServerActionAck(200+DomainTurn++);
	}


	void Ack(AESGProbeController* Controller, int32 Step)
	{
		if (Controller==Player.Get() && !bFinished && Stage==4 && Step>=100) return DomainAck(Step);
		if (Controller!=Player.Get() || bFinished || Stage!=Step || Calls!=1 ||
			ESQLProbe::GameplayNet::Connections!=2) return Abort(TEXT("wrong acknowledgement"));
		++Stage;
		if (Step==0) return Publish(false);
		if (Step==1)
			return Submit(TEXT("remove"),TEXT(R"({"do":"dynamic_set_source","source":"charm","revision":1,"grants":{}})"),
				3,false,[this]{ Settle(); });
		if (Step==2)
		{
			bCorrected=true;
			return Publish(true);
		}
		if (Step==3) return BeginDomains();
		if (Step==4)
		{
			auto Db=Session.Pin();
			if (!bRevoked || !Db || !Controller->IntentChannel->BindGameplayPlayer(TEXT("intent"),TEXT("quarry"),TEXT("spectator")))
				return Abort(TEXT("bind spectator"));
			// Deliberately allow the disclosure callback. SQL ownership must
			// independently refuse a different issuer. This ticket stays local.
			return FESGActionView::Read(Db.ToSharedRef(),TEXT("quarry"),TEXT("spectator"),TEXT("dig_one"),FGuid::NewGuid(),
				[]{ return true; },[this](FESGActionView Row)
			{
				if (!Player.IsValid() || Row.Grant.IsValid() || Row.Phase!=EESGActionPhase::Invalid)
					return Abort(TEXT("spectator disclosed"));
				bSpectatorDenied=true;
				bCue=true;
				Player->ClientPickCue();
			});
		}
		if (Step==5 && bRevoked && bReadDenied && bSpectatorDenied) return Save();
		Abort(TEXT("incomplete spectator transition"));
	}

	void RevokeMiner()
		{
			// Invalidate the exact viewer while a real SQL read is queued.
			ReadOwner([this](FESGActionView Row)
			{
				if (Row.Grant.IsValid() || Row.Phase!=EESGActionPhase::Invalid || bBound || !Player.IsValid())
					return Abort(TEXT("outstanding read disclosed"));
				bReadDenied=true;
				Player->IntentChannel->NativePolicy.Unbind();
				bRevoked=!Player->IntentChannel->BindGameplayPlayer(TEXT("intent"),TEXT("quarry"),{});
				if (!bRevoked) Abort(TEXT("revoke miner"));
			});
			bBound=false;
			return;
		}

	// Owning guest. The replicated subobject and controller RPCs may arrive
	// in either order, so wait for both the local binding and the offer.
	void StartClient(AESGProbeController* Controller)
	{
		Player=Controller;
		FString Key;
		if (!FParse::Value(FCommandLine::Get(),TEXT("ESGRequest="),Key) || !FGuid::Parse(Key,Request))
			return Abort(TEXT("missing stable request"));
		Controller->IntentChannel->OnNativeReceipt.AddLambda([this](FGuid Id,const FESGReceipt& Receipt)
		{
			if (Stage==4 && DomainTicket.IsValid()) return DomainReceipt(Id,Receipt);
			if (ESQLProbe::GameplayNet::LostGuest() || Stage!=0 || !bSent || Id!=Request || ++Replies!=1 ||
				!Receipt.Accepted || !Receipt.Terminal || !Receipt.Replay || Receipt.Revision!=2 ||
				!Receipt.Output.IsEmpty() || !Receipt.Reason.IsEmpty() || Receipt.HasFailedStep || !Player.IsValid())
				return Abort(TEXT("unexpected owner receipt"));
			Stage=1;
			Player->ServerActionAck(0);
		});
		Controller->IntentChannel->OnNativeBinding.AddLambda([this](bool Valid)
		{
			if (bFinished || !Player.IsValid()) return;
			bBound=Valid;
			if (Valid && Stage==4 && !bRevoked)
			{
				bDomainBound=true;
				return SendDomain();
			}
			if (Valid) return bRevoked ? CheckCue() : Send();
			if (Stage!=4 || bRevoked) return Abort(TEXT("premature revoke"));
			Mirror.Revoke(Grant);
			FESGActionView Now;
			if (Mirror.Current(Now) || Mirror.Accept(CompletedRow) || Mirror.Correct(Grant,5,8) || Mirror.Bind(Grant))
				return Abort(TEXT("stale grant reused"));
			bRevoked=true;
			Stage=5;
			Player->ServerActionAck(4);
		});
		Controller->ServerActionJoin();
	}

	void Offer(AESGProbeController* Controller, FGuid Ticket, int64 Revision)
	{
		if (Controller==Player.Get() && Stage==4 && !bRevoked && DomainTurn<9)
		{
			if (DomainTicket.IsValid() || !DomainMirror.Bind(Ticket) ||
				Revision!=1+DomainTurn*4+6*FMath::Clamp(DomainTurn-5,0,2)) return Abort(TEXT("domain offer"));
			DomainTicket=Ticket;
			DomainRevision=Revision;
			return SendDomain();
		}
		if (Controller!=Player.Get() || Grant.IsValid() || Revision!=1 || !Mirror.Bind(Ticket))
			return Abort(TEXT("wrong offer"));
		Grant=Ticket;
		Send();
	}

	void Send()
	{
		using namespace ESQLProbe::GameplayNet;
		if (bSent || !bBound || !Grant.IsValid() || bFinished || !Player.IsValid()) return;
		bSent=true;
		Stage=0;
		FESGIntent Press;
		Press.Verb=TEXT("dynamic_start");
		Press.Target=TEXT("pick");
		Press.Version=1;
		Press.Selection=7;
		Press.OfferedRevision=1;
		Press.RequestId=Request;
#if DO_ENABLE_NET_TEST
		if (LostGuest())
		{
			auto* Driver=Player->GetWorld()->GetNetDriver();
			auto Settings=Driver->PacketSimulationSettings;
			Settings.PktLoss=0;
			Settings.PktIncomingLoss=100;
			Driver->SetPacketSimulationSettings(Settings);
			if (Driver->PacketSimulationSettings.PktIncomingLoss!=100) return Abort(TEXT("failed packet cut"));
		}
#endif
		if (!Player->IntentChannel->SendGameplayIntent(Press) || Player->IntentChannel->SendGameplayIntent(Press))
			return Abort(TEXT("request admission"));
		if (LostGuest()) Store(TEXT("Waiting.txt"),TEXT("incoming loss"));
	}

	void Row(AESGProbeController* Controller, FGuid Ticket, int64 Revision, int64 ActionRevision,
		int64 Sequence, int64 Pulse, uint8 Phase)
	{
		if (Controller==Player.Get() && Stage==4 && DomainTicket.IsValid())
		{
			FESGActionView V;
			V.Grant=Ticket;
			V.Revision=Revision;
			V.ActionRevision=ActionRevision;
			V.Phase=EESGActionPhase(Phase);
			V.Pulse=Pulse;
			V.Sequence=Sequence;
			if (Ticket!=DomainTicket || Revision!=DomainRevision+(Name()==TEXT("cast") ? 9 : 3) ||
				ActionRevision!=2 || Sequence!=DomainTurn+1 || Pulse!=1 || V.Phase!=EESGActionPhase::Completed ||
				bDomainRetry || bDomainPending || !DomainMirror.Accept(V)) return Abort(TEXT("domain view"));
			DomainView(Revision);
			DomainMirror.Revoke(Ticket);
			if (DomainMirror.Accept(V)) return Abort(TEXT("child grant reused"));
			bDomainRetry=true;
			return SendDomain();
		}
		const bool Complete=Stage==3;
		if (!bBound || bRevoked || Controller!=Player.Get() || Ticket!=Grant || (!Complete && Stage!=1) ||
			Revision!=(Complete?4:2) || ActionRevision!=(Complete?2:1) || Pulse!=int64(Complete) || Sequence!=7 ||
			Phase!=uint8(Complete ? EESGActionPhase::Completed : EESGActionPhase::Active)) return Abort(TEXT("unexpected row"));
		FESGActionView Incoming;
		Incoming.Grant=Ticket;
		Incoming.Revision=Revision;
		Incoming.ActionRevision=ActionRevision;
		Incoming.Sequence=Sequence;
		Incoming.Pulse=Pulse;
		Incoming.Phase=EESGActionPhase(Phase);
		FESGActionView Now;
		if (!Mirror.Accept(Incoming) || !Mirror.Current(Now) || Now.Phase!=Incoming.Phase || Now.Revision!=Revision ||
			(Complete && (Mirror.Accept(ActiveRow) || Mirror.Correct(Grant,2,7)))) return Abort(TEXT("row regression"));
		Record(Now);
		if (Complete) CompletedRow=Now;
		else ActiveRow=Now;
		++Stage;
		Controller->ServerActionAck(Stage-1);
	}

	void Correct(AESGProbeController* Controller, FGuid Ticket, int64 Revision, int64 Sequence)
	{
		FESGActionView Now;
		if (!bBound || Controller!=Player.Get() || Stage!=2 || Ticket!=Grant || Revision!=4 || Sequence!=7 ||
			!Mirror.Correct(Ticket,Revision,Sequence) || Mirror.Current(Now) || Mirror.Accept(ActiveRow))
			return Abort(TEXT("correction did not hide old row"));
		bCorrected=true;
		Stage=3;
		Controller->ServerActionAck(2);
	}

	void Cue(AESGProbeController* Controller)
	{
		if (Controller!=Player.Get() || !bRevoked || Stage!=5 || bCue) return Abort(TEXT("wrong spectator cue"));
		bCue=true;
		CheckCue();
	}

	void CheckCue()
	{
		if (!bBound || !bCue || !bRevoked || bFinished) return;
		FESGActionView Current;
		if (Mirror.Current(Current) || Mirror.Accept(CompletedRow) || Mirror.Correct(Grant,4,7))
			return Abort(TEXT("spectator retained private view"));
		Player->ServerActionAck(5);
		Save();
	}
};

static FESGActionNet ActionNet;
