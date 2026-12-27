// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Isolated controller test. No gameplay data or platform identities are embedded.
// The host assigns an immutable seat. The client can acknowledge one outstanding
// choice but cannot name a plan, role, object, evidence, recipient or inventory.
struct FESGInventoryNet
{
	TWeakPtr<FESQLSession> Session;
	TWeakObjectPtr<AESGProbeController> Players[2];
	TSharedRef<FJsonObject> Fixture=MakeShared<FJsonObject>();
	FString Tokens[3], Choices[3], Scope, OriginalOutput;
	FESGRequest Original, Take;
	TArray<TSharedPtr<FJsonValue>> Views;
	int32 Seat=-1, Round=0, Phase=0, Waiting=0, Pending=0, Winner=-1, Recovered=0, Broken=0;
	bool bHolding=false, bReturn=false, bStopped=false;

	static bool Enabled() { return FParse::Param(FCommandLine::Get(),TEXT("ESGInventory")); }
	static FString Actor(int32 I) { return I==0 ? TEXT("alice") : I==1 ? TEXT("bob") : TEXT("keeper"); }
	int32 Turn() const { return Round*4+Phase; }
	void Abort(const FString& Error)
	{
		if (!bStopped) ESQLProbe::GameplayNet::Finish(TEXT("inventory ")+Error);
		bStopped=true;
	}
	void Report()
	{
		using namespace ESQLProbe::GameplayNet;
		FJsonObject Result;
		Result.SetBoolField(TEXT("passed"),true);
		Result.SetBoolField(TEXT("iris"),bIris);
		Result.SetStringField(TEXT("role"),Role);
		Result.SetNumberField(TEXT("connections"),Connections);
		Result.SetNumberField(TEXT("seat"),Seat);
		Result.SetNumberField(TEXT("recovered"),Recovered);
		Result.SetNumberField(TEXT("broken"),Broken);
		Result.SetArrayField(TEXT("views"),Views);
		Store(TEXT("Result.json"),ESG::Json(Result));
		bStopped=true;
	}

	FESGRequest Plan(int32 I,const FString& Key,const FString& Body) const
	{
		FESGRequest R;
		R.Issuer=Actor(I);
		R.Request=Key;
		R.Scope=Scope;
		R.Input=Body;
		return R;
	}
	void Send(FESGRequest R,TFunction<void(FESGResult)> Reply)
	{
		if (bStopped) return;
		const auto Db=Session.Pin();
		if (!Db) return Abort(TEXT("closed session"));
		ESG::Submit(Db.ToSharedRef(),MoveTemp(R),MoveTemp(Reply));
	}
	void Require(FESGRequest R,TFunction<void()> Next,const FString& Failure={})
	{
		const auto Key=R.Request;
		Send(MoveTemp(R),[this,Key,Next=MoveTemp(Next),Failure](FESGResult Answer)
		{
			if (!Answer.bTerminal || Answer.bAccepted!=Failure.IsEmpty() || Answer.Reason!=Failure ||
				Answer.bReplay || (!Answer.bAccepted && Answer.Events.Num())) return Abort(Key+TEXT(" ")+Answer.Reason);
			Next();
		});
	}

	void StartClient(AESGProbeController* Controller)
	{
		if (!FParse::Value(FCommandLine::Get(),TEXT("ESGSeat="),Seat) || Seat<0 || Seat>1) return Abort(TEXT("seat"));
		Controller->ServerInventoryJoin(Seat);
	}
	void Join(AESGProbeController* Controller,int32 I)
	{
		if (I<0 || I>1 || Players[I].IsValid() || Players[1-I].Get()==Controller || (bReturn && I!=0))
			return Abort(TEXT("unexpected seat"));
		Players[I]=Controller;
		if (!Players[0].IsValid() || !Players[1].IsValid()) return;
		if (bReturn) return Seed();
		FString Body;
		if (!FFileHelper::LoadFileToString(Body,*(ESQLProbe::GameplayNet::Directory()/TEXT("Inventory.json"))))
			return Abort(TEXT("missing fixture"));
		Fixture=ESG::Parse(Body);
		if (!ESG::Obj(*Fixture,TEXT("stock")) || !ESG::Obj(*Fixture,TEXT("door")) ||
			!ESG::IsFeatureLoaded(TEXT("interactions")) || !ESG::IsFeatureLoaded(TEXT("items")))
			return Abort(TEXT("fixture requires Items and Interactions"));
		Scope=TEXT("leaves");
		Door(0);
	}

	// Two leaves use one physical resource. Interrupt the left holder while
	// the opposite leaf and a host agent are blocked. Replace the actor, admit
	// the right holder and deliver the delayed release under the old fence.
	void Door(int32 Step)
	{
		using namespace ESG;
		static const TCHAR* Keys[]={TEXT("register"),TEXT("hold"),TEXT("opposite"),TEXT("agent"),
			TEXT("lost"),TEXT("replace"),TEXT("next"),TEXT("late"),TEXT("check"),TEXT("cancel")};
		static constexpr int32 Seats[]={2,0,1,2,0,2,1,0,2,1};
		const auto* Action=Obj(*Obj(*Fixture,TEXT("door")),Keys[Step]);
		if (!Action) return Abort(TEXT("missing door plan"));
		const FString Expected=Step==2 || Step==3 || Step==8 ? TEXT("resource_busy") : Step==7 ? TEXT("closed_input") : TEXT("");
		Require(Plan(Seats[Step],Keys[Step],Json(*Action)),[this,Step]()
		{
			if (Step==3)
			{
				bHolding=true;
				ESQLProbe::GameplayNet::Store(TEXT("Holding.txt"),TEXT("left"));
			}
			else if (Step==9)
			{
				bReturn=true;
				ESQLProbe::GameplayNet::Store(TEXT("Recovered.txt"),TEXT("released"));
			}
			else Door(Step+1);
		},Expected);
	}
	void Left(AESGProbeController* Controller)
	{
		if (bStopped) return;
		if (!bHolding || !Controller || Players[0].Get()!=Controller) return Abort(TEXT("unexpected disconnect"));
		bHolding=false;
		Players[0].Reset();
		Door(4);
	}

	void Seed()
	{
		if (Round==6)
		{
			if (Recovered!=6 || !Broken || Broken==6) return Abort(TEXT("missing outcome"));
			return Report();
		}
		Winner=-1;
		Scope=TEXT("inventory_")+LexToString(Round);
		Phase=1;
		Require(Plan(2,TEXT("setup"),ESG::Json(*ESG::Obj(*Fixture,TEXT("stock")))),[this](){ Offers(0); });
	}

	TSharedRef<FJsonObject> Evidence(int32 I) const
	{
		auto A=ESG::Parse(TEXT(R"({"do":"interaction_offers","verified":true,"generation":1,"binding":1})"));
		A->SetStringField(TEXT("object"),ESG::Str(*Fixture,TEXT("object")));
		if (I==2)
		{
			A->SetStringField(TEXT("performer"),TEXT("porter"));
			A->SetStringField(TEXT("assignment"),TEXT("shift"));
		}
		return A;
	}
	FString Expected(int32 I) const
	{
		if (Phase==1 || Phase==4) return I==0 ? TEXT("unlock") : I==1 ? TEXT("break_lock") : TEXT("service");
		if (Phase==2 && I==Winner) return I ? TEXT("right") : TEXT("left");
		if (Phase==3 && I==2) return TEXT("restock");
		return {};
	}

	void Offers(int32 I)
	{
		using namespace ESG;
		if (I==3)
		{
			Waiting=3;
			for (int32 J=0; J<2; ++J)
			{
				if (!Players[J].IsValid()) return Abort(TEXT("absent guest"));
				FJsonObject View;
				View.SetStringField(TEXT("choice"),Choices[J]);
				View.SetNumberField(TEXT("cycle"),Phase==4 ? 2 : 1);
				// Never send the original attempt, provider inputs, private item
				// data or another viewer's outcome through the controller.
				if (Phase==4 && J==Winner)
					View.SetStringField(TEXT("receipt"),Str(*Parse(OriginalOutput),TEXT("result")));
				Players[J]->ClientInventoryView(Turn(),Phase,Json(View));
			}
			return;
		}
		auto R=Plan(I,TEXT("offer_")+LexToString(Phase),Json(*Evidence(I)));
		R.bPreview=true;
		R.Resolve=[](const FJsonObject& A,const FJsonObject&){return Clone(A);};
		Send(MoveTemp(R),[this,I](FESGResult Answer)
		{
			auto View=Parse(Answer.Output);
			const bool Hold=I==2 && (Phase==1 || Phase==4);
			const auto* Prompt=Obj(*View,Hold ? TEXT("hold") : TEXT("tap"));
			Choices[I]=Prompt ? Str(*Prompt,TEXT("verb")) : FString();
			Tokens[I]=Prompt ? Str(*Prompt,TEXT("offer")) : FString();
			if (!Answer.bAccepted || Int(*View,TEXT("revision"))!=Phase || Int(*View,TEXT("cycle"))!=(Phase==4 ? 2 : 1) ||
				Choices[I]!=Expected(I) || (!Choices[I].IsEmpty() && !Id(Tokens[I])) || View->HasField(Hold ? TEXT("tap") : TEXT("hold")) ||
				Answer.Output.Contains(TEXT("private_action")) || Answer.Output.Contains(TEXT("keyring")) ||
				Answer.Output.Contains(TEXT("porter"))) return Abort(TEXT("offer ")+LexToString(I)+TEXT(" ")+Answer.Reason);
			Offers(I+1);
		});
	}

	FESGRequest Press(int32 I,const FString& Key,const FString& Verb) const
	{
		using namespace ESG;
		auto A=Evidence(I);
		A->SetStringField(TEXT("do"),TEXT("interaction_input"));
		A->SetStringField(TEXT("activation"),Key);
		A->SetStringField(TEXT("edge"),TEXT("press"));
		A->SetStringField(TEXT("tap"),Verb);
		A->SetStringField(TEXT("tap_offer"),Tokens[I]);
		A->SetNumberField(TEXT("revision"),Phase);
		FJsonObject Input;
		Input.SetStringField(TEXT("verb"),Verb);
		Input.SetStringField(TEXT("offer"),Tokens[I]);
		auto R=Plan(I,Key,Json(Input));
		R.Resolve=[A](const FJsonObject&,const FJsonObject&){return Clone(*A);};
		return R;
	}

	void Choose(AESGProbeController* Controller,int32 Offered,int64 Revision)
	{
		const int32 I=Players[0].Get()==Controller ? 0 : Players[1].Get()==Controller ? 1 : -1;
		if (I<0 || Offered!=Turn() || Revision!=Phase || !(Waiting&(1<<I))) return Abort(TEXT("late choice"));
		Waiting&=~(1<<I);
		if (Waiting) return;
		if (Phase==1) return Race();
		if (Phase==2)
		{
			Take=Press(Winner,TEXT("old_take"),Choices[Winner]);
			return Require(Press(Winner,TEXT("take"),Choices[Winner]),[this](){ Phase=3; Offers(0); });
		}
		if (Phase==3)
			return Require(Press(2,TEXT("refill"),TEXT("restock")),[this](){ VerifyRetry(); });
		auto Sweep=Plan(2,TEXT("sweep"),TEXT(R"({"do":"interaction_recover"})"));
		Send(MoveTemp(Sweep),[this](FESGResult R)
		{
			if (!R.bAccepted || ESG::Int(*ESG::Parse(R.Output),TEXT("pending"),-1)!=0) return Abort(TEXT("orphan lease"));
			++Round;
			Seed();
		});
	}

	void Race()
	{
		static constexpr int32 Orders[][3]={{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};
		Pending=3;
		for (int32 I : Orders[Round])
		{
			// The worker has only a service choice. Substituting the future
			// restock verb with that token must fail at this revision.
			auto R=Press(I,TEXT("open"),I==2 ? FString(TEXT("restock")) : Choices[I]);
			R.ExpectedRevision=1;
			Send(R,[this,I,R](FESGResult Reply)
			{
				if (bStopped) return;
				if (!Reply.bTerminal || Reply.bReplay) return Abort(TEXT("race ")+Reply.Reason);
				if (Reply.bAccepted)
				{
					if (I==2 || Winner!=-1) return Abort(TEXT("multiple settlements"));
					Winner=I;
					Original=R;
					OriginalOutput=Reply.Output;
					if (I==1) ++Broken;
				}
				else if (Reply.Events.Num() || (Reply.Reason!=TEXT("stale_revision") && Reply.Reason!=TEXT("stale_offer")))
					return Abort(TEXT("refusal ")+Reply.Reason);
				if (--Pending) return;
				if (Winner==-1) return Abort(TEXT("no settlement"));
				// Suppress the original answer. Continue on authorized current
				// prompts, then replay only after the new cycle has committed.
				Phase=2;
				CheckStock(0);
			});
		}
	}
	void CheckStock(int32 I)
	{
		const FString Body=FString::Printf(TEXT(R"({"do":"item_count","from":"store","item":"%s","verified":true,"access":{"store":2}})"),
			*ESG::Str(*Fixture,TEXT("item")));
		auto R=Plan(I,Phase==2 ? TEXT("stock") : TEXT("stale_stock"),Body);
		const bool Allowed=Phase==2 && I==Winner;
		Send(MoveTemp(R),[this,I,Allowed](FESGResult Answer)
		{
			if (!Answer.bTerminal || Answer.bAccepted!=Allowed ||
				(Allowed ? ESG::Int(*ESG::Parse(Answer.Output),TEXT("count"))!=2-Winner : Answer.Reason!=TEXT("access_expired")))
				return Abort(TEXT("access ")+Answer.Reason);
			if (!I) return CheckStock(1);
			Offers(0);
		});
	}
	void VerifyRetry()
	{
		auto Replay=Original;
		Replay.Resolve=[](const FJsonObject&,const FJsonObject&) -> TSharedPtr<FJsonObject> { return {}; };
		Send(MoveTemp(Replay),[this](FESGResult Answer)
		{
			if (!Answer.bReplay || !Answer.bAccepted || Answer.Events.Num() || Answer.Output!=OriginalOutput)
				return Abort(TEXT("lost reply ")+Answer.Reason);
			++Recovered;
			Phase=4;
			Require(Take,[this](){ CheckStock(0); },TEXT("stale_offer"));
		});
	}

	void Receive(AESGProbeController* Controller,int32 Offered,int64 Revision,const FString& Snapshot)
	{
		using namespace ESG;
		auto Row=Parse(Snapshot);
		const int32 Stage=(Offered-1)%4+1;
		const auto Choice=Str(*Row,TEXT("choice"));
		const FString Locked=Seat ? TEXT("break_lock") : TEXT("unlock");
		const FString Transfer=Seat ? TEXT("right") : TEXT("left");
		const auto Receipt=Str(*Row,TEXT("receipt"));
		if (Offered!=Views.Num()+1 || Offered>24 || Revision!=Stage || Int(*Row,TEXT("cycle"))!=(Stage==4 ? 2 : 1) ||
			Row->Values.Num()!=2+int32(!Receipt.IsEmpty()) || !Row->HasTypedField<EJson::String>(TEXT("choice")) ||
			((Stage==1 || Stage==4) && Choice!=Locked) || (Stage==2 && !Choice.IsEmpty() && Choice!=Transfer) ||
			(Stage==3 && !Choice.IsEmpty()) || (!Receipt.IsEmpty() && (Stage!=4 || Receipt!=(Seat ? TEXT("broken") : TEXT("unlocked")))))
			return Abort(TEXT("unauthorized guest copy"));
		Views.Add(MakeShared<FJsonValueObject>(Row));
		Controller->ServerInventoryChoice(Offered,Revision);
		if (Offered==24) Report();
	}
};

static FESGInventoryNet InventoryNet;

void AESGProbeController::ServerInventoryJoin_Implementation(int32 Seat)
{
	if (InventoryNet.Enabled()) InventoryNet.Join(this,Seat);
}
void AESGProbeController::ServerInventoryChoice_Implementation(int32 Turn,int64 Revision)
{
	if (InventoryNet.Enabled()) InventoryNet.Choose(this,Turn,Revision);
}
void AESGProbeController::ClientInventoryView_Implementation(int32 Turn,int64 Revision,const FString& Snapshot)
{
	if (InventoryNet.Enabled()) InventoryNet.Receive(this,Turn,Revision,Snapshot);
}
