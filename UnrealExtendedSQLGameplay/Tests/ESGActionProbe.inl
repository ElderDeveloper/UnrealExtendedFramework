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

	void Ack(AESGProbeController* Controller, int32 Step)
	{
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
		if (Step==3)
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
