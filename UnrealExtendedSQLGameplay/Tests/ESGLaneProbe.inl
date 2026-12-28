// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Overload an actual player window, then restore the managed world while the guest is online.
struct FESGLaneNet
{
	TWeakObjectPtr<AESGProbeController> Player;
	TArray<FESGIntent> Noise, Orders;
	FESGIntent Missing;
	int32 Batch=0, Left=0, Busy=0, Completed=0, Calls=0, Stage=0;
	bool bDone=false;

	static bool Enabled() { return FParse::Param(FCommandLine::Get(),TEXT("ESGLane")); }

	void Fail(const FString& Reason)
	{
		bDone=true;
		ESQLProbe::GameplayNet::Finish(TEXT("ordered ")+LexToString(Stage)+TEXT(" / ")+LexToString(Completed)+TEXT(" ")+Reason);
	}

	void Report()
	{
		using namespace ESQLProbe::GameplayNet;
		bDone=true;
		FJsonObject Result;
		Result.SetStringField(TEXT("role"),Role);
		Result.SetBoolField(TEXT("iris"),bIris);
		Result.SetBoolField(TEXT("passed"),true);
		Result.SetNumberField(TEXT("busy"),Busy);
		Result.SetNumberField(TEXT("committed"),Completed);
		Result.SetNumberField(TEXT("resolutions"),Calls);
		Result.SetNumberField(TEXT("saturation_attempts"),Batch*15);
		Store(TEXT("Result.json"),ESG::Json(Result));
	}

	void Host(AESGProbeController* Controller, int32 Step)
	{
		using namespace ESQLProbe::GameplayNet;
		if (bDone || Stage!=Step || (Step && Player.Get()!=Controller)) return Fail(TEXT("unexpected step"));
		Player=Controller;
		auto* Sql=Controller->GetGameInstance()->GetSubsystem<UESQLSubsystem>();
		const FString ProfileId=TEXT("intent");
		auto Db=Sql->FindSession(ProfileId);
		if (!Db || Db->NumPending()) return Fail(TEXT("not drained"));
		++Stage;
		if (Step==0)
		{
			if (!Db->SetWorldTimeUs(123456789)) return Fail(TEXT("set clock"));
			FESGRequest R;
			R.Now=Db->GetWorldTimeUs()/1000;
			R.Scope=TEXT("quarry");
			R.Issuer=TEXT("miner");
			R.Request=TEXT("setup");
			R.Input=TEXT(R"({"do":[{"do":"rule_fact","key":"energy","value":12},
				{"do":"dynamic_set_source","source":"rank","revision":0,"grants":{"training":1}},
				{"do":"dynamic_define","action":"mine","revision":0,"definition":{
					"root":{"id":"core","type":"action","params":{"do":"rule_change","key":"ore","amount":1}},
					"modifiers":{"training":{"ops":[{"op":"stat","target":{"id":"core"},"value":1}]}}}}]})");
			ESG::Submit(Db.ToSharedRef(),R,[this](FESGResult A)
			{
				if (!A.bAccepted || A.Revision!=1 || !Player.IsValid()) return Fail(TEXT("setup ")+A.Reason);
				auto* Channel=Player->IntentChannel.Get();
				Channel->NativePolicy.BindLambda([this](const FString& Who,const FString& Scope,const FESGIntent& I)
				{
					if (Stage!=1 || Who!=TEXT("miner") || Scope!=TEXT("quarry") || I.Selection!=Calls ||
						I.OfferedRevision!=Calls+1 || I.Target!=TEXT("pick") || I.Verb!=TEXT("mine")) return FString();
					const int32 Index=Calls++/2+1;
					if (I.Selection%2)
						return FString::Printf(TEXT(R"({"do":"dynamic_cancel","activation":"dig_%d","revision":1})"),Index);
					// Non-refundable entry charge. Only authority can settle a pulse.
					return FString::Printf(TEXT(R"({"do":[{"do":"rule_change","key":"energy","amount":-1},
						{"do":"dynamic_start","activation":"dig_%d","action":"mine","input_slot":"pick",
						"input_generation":3,"sequence":%d,"input_revision":1,"definition_revision":1}]})"),Index,Index);
				});
				if (!Channel->BindGameplayPlayer(TEXT("intent"),TEXT("quarry"),TEXT("miner"))) Fail(TEXT("bind"));
			});
			return;
		}
		if (Calls!=16) return Fail(TEXT("policy count"));
		if (Step==2 && Db->GetWorldEpoch()==2) return Report();
		if (Step!=1 || Db->GetWorldEpoch()!=1 || !Sql->CloseSession(ProfileId).IsSuccess()) return Fail(TEXT("close"));
		Db.Reset();
		FESQLWorldPlan Plan;
		Plan.ProfileId=ProfileId;
		auto& Release=Plan.Releases.AddDefaulted_GetRef();
		Release.Version=1;
		Release.Schema=ESG::Schema();
		FESQLProfile Profile;
		Profile.Id=ProfileId;
		Profile.Path=Directory()/TEXT("restored.db");
		Profile.Storage=EESQLStorage::Durable;
		Profile.OpenMode=EESQLOpenMode::OpenExisting;
		Profile.bManagedWorld=true;
		FESQLUpgradeReport Upgrade;
		const auto Prepared=FESQLWorld::Prepare(Plan,Directory()/TEXT("host.db"),Profile.Path,Upgrade,true);
		if (!Prepared.IsSuccess() || !Sql->OpenSession(Profile,Db).IsSuccess() || Db->GetWorldEpoch()!=2 ||
			!Controller->IntentChannel->BindGameplayPlayer(ProfileId,TEXT("quarry"),TEXT("miner")))
			return Fail(TEXT("restore ")+Prepared.Message);
	}

	void Flood()
	{
		auto* Channel=Player->IntentChannel.Get();
		++Batch;
		Left=Noise.Num();
		for (const auto& I:Noise)
			if (!Channel->SendGameplayIntent(I)) return Fail(TEXT("flood refused locally"));
		if (Batch==2)
		{
			for (const auto& I:Orders)
				if (!Channel->QueueGameplayIntent(I)) return Fail(TEXT("queue"));
			if (Channel->QueueGameplayIntent(Missing) || Channel->SendGameplayIntent(Orders[0]))
				return Fail(TEXT("queue limit or duplicate"));
		}
	}

	void Client(AESGProbeController* Controller)
	{
		Player=Controller;
		auto* Channel=Player->IntentChannel.Get();
		Channel->OnNativeBinding.AddLambda([this,Channel](bool Valid)
		{
			if (!Valid || bDone) return Fail(TEXT("unexpected revocation"));
			if (Stage==1)
			{
				Stage=2;
				FESGIntent Next=Missing;
				Next.WorldId.Invalidate();
				Next.Epoch=0;
				Next.RequestId=FGuid::NewGuid();
				if (!Channel->PinGameplayIntent(Next) || Next.Epoch!=2 || Next.WorldId!=Missing.WorldId ||
					!Channel->QueueGameplayIntent(Orders[0]) || !Channel->QueueGameplayIntent(Missing) ||
					!Channel->QueueGameplayIntent(Next)) return Fail(TEXT("pin after restore"));
				return;
			}
			for (int32 Index=0;Index<16;++Index)
			{
				FESGIntent I;
				I.RequestId=FGuid::NewGuid();
				I.Target=TEXT("pick");
				I.Verb=TEXT("mine");
				I.Selection=Index;
				if (!Channel->PinGameplayIntent(I) || I.Epoch!=1) return Fail(TEXT("pin"));
				if (Index<15) Noise.Add(I);
				I.RequestId=FGuid::NewGuid();
				I.OfferedRevision=Index+1;
				Orders.Add(I);
			}
			Missing=Orders.Last();
			Missing.RequestId=FGuid::NewGuid();
			Missing.OfferedRevision=17;
			Flood();
		});
		Channel->OnNativeReceipt.AddLambda([this,Channel](FGuid Key,const FESGReceipt& A)
		{
			if (bDone || !Player.IsValid() || !A.Output.IsEmpty() || A.HasFailedStep) return Fail(TEXT("late or private answer"));
			if (A.Terminal && A.WorldTimeUs!=123456789) return Fail(TEXT("guest clock"));
			if (Noise.ContainsByPredicate([Key](const auto& I){return Key==I.RequestId;}))
			{
				if (A.Accepted || (!A.Terminal && A.Reason!=TEXT("busy"))) return Fail(TEXT("noise"));
				if (--Left==0 && Batch<8) Flood();
				return;
			}
			if (Stage==2 && Key==Orders[0].RequestId && A.Replay && A.Terminal && A.Accepted && A.Revision==2)
			{
				Stage=3;
				return;
			}
			if (Stage==3 && Key==Missing.RequestId && !A.Terminal && !A.Accepted && A.Reason==TEXT("outcome_unknown"))
			{
				Stage=4;
				if (Channel->QueueGameplayIntent(Orders[1])) return Fail(TEXT("uncertain successor"));
				FTimerHandle Wait;
				Player->GetWorldTimerManager().SetTimer(Wait,FTimerDelegate::CreateLambda([this]()
				{
					if (bDone || !Player.IsValid()) return;
					Player->ServerLaneStep(2);
					Report();
				}),.8f,false);
				return;
			}
			if (Stage!=0 || !Orders.IsValidIndex(Completed) || Key!=Orders[Completed].RequestId) return Fail(TEXT("order ")+A.Reason+TEXT(" revision ")+LexToString(A.Revision));
			if (!A.Terminal && A.Reason==TEXT("busy"))
			{
				++Busy;
				return;
			}
			if (!A.Terminal || A.Replay || !A.Accepted || A.Revision!=Completed+2) return Fail(TEXT("settlement ")+A.Reason);
			if (++Completed==16)
			{
				if (!Busy || Batch!=8 || Left!=0) return Fail(TEXT("did not saturate"));
				Stage=1;
				Player->ServerLaneStep(1);
			}
		});
		Controller->ServerLaneStep(0);
	}
};
static FESGLaneNet LaneNet;

void AESGProbeController::ServerLaneStep_Implementation(int32 Step)
{
	if (LaneNet.Enabled()) LaneNet.Host(this,Step);
	else if (ViewNet.Enabled()) ViewNet.Host(this,Step);
}
