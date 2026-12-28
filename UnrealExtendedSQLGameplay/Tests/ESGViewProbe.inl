// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// A guest watches the own purse over a lossy connection while the host writes twenty times a second, buys from what
// it sees, and hands the connection to another player.
struct FESGViewNet
{
	TWeakObjectPtr<AESGProbeController> Player;
	FTimerHandle Beat;
	FESGIntent Buy;
	int32 Beats=0, Visible=0, Stage=0, Updates=0, Unknown=0, Stale=0, Bought=0, Asked=0;
	int64 Version=0, Offer=0, Gold=-1;
	double SentAt=0, LongestMs=0;
	static constexpr int32 Lamps=12;
	bool bWaiting=false, bDone=false;

	static bool Enabled() { return FParse::Param(FCommandLine::Get(),TEXT("ESGViews")); }
	static FString Purse() { return TEXT(R"({"ask":"rule_facts_view"})"); }

	void Fail(const FString& Reason)
	{
		if (!bDone) ESQLProbe::GameplayNet::Finish(TEXT("views ")+LexToString(Stage)+TEXT(" / ")+LexToString(Updates)+TEXT(" ")+Reason);
		bDone=true;
	}

	void Report()
	{
		using namespace ESQLProbe::GameplayNet;
		bDone=true;
		FJsonObject Result;
		Result.SetStringField(TEXT("role"),Role);
		Result.SetBoolField(TEXT("iris"),bIris);
		Result.SetBoolField(TEXT("passed"),true);
		Result.SetNumberField(TEXT("beats"),Beats);
		Result.SetNumberField(TEXT("visible"),Visible);
		Result.SetNumberField(TEXT("updates"),Updates);
		Result.SetNumberField(TEXT("unknown"),Unknown);
		Result.SetNumberField(TEXT("stale"),Stale);
		Result.SetNumberField(TEXT("bought"),Bought);
		Result.SetNumberField(TEXT("asked"),Asked);
		Result.SetNumberField(TEXT("version"),Version);
		Result.SetNumberField(TEXT("gold"),Gold);
		Result.SetNumberField(TEXT("longest_ms"),LongestMs);
		Store(TEXT("Result.json"),ESG::Json(Result));
	}

	void Send(const FString& Request, const FString& Plan, TFunction<void()> Next={})
	{
		const auto Db=UESQLSubsystem::FindOpenSession(Player.Get(),TEXT("intent"));
		if (!Db) return Fail(TEXT("session"));
		FESGRequest R;
		R.Scope=TEXT("camp");
		R.Issuer=TEXT("host");
		R.Request=Request;
		R.Input=Plan;
		ESG::Submit(Db.ToSharedRef(),MoveTemp(R),[this,Next=MoveTemp(Next)](FESGResult A)
		{
			if (!A.bAccepted) return Fail(TEXT("host plan ")+A.Reason);
			if (Next) Next();
		});
	}

	void Host(AESGProbeController* Controller, int32 Step)
	{
		if (bDone || Stage!=Step) return Fail(TEXT("unexpected step"));
		Player=Controller;
		++Stage;
		auto* Channel=Player->IntentChannel.Get();
		if (Step==0)
			return Send(TEXT("setup"),TEXT(R"({"do":[{"do":"rule_fact_define","key":"gold","revision":0,"visible":"holder"},{"do":"rule_fact_define","key":"lamps","revision":0,"visible":"holder"},
				{"do":"rule_fact_define","key":"debt","revision":0,"visible":"host"},{"do":"rule_fact","owner":"ada","key":"gold","value":100},{"do":"rule_fact","owner":"ada","key":"debt","value":7},
				{"do":"rule_fact","owner":"bo","key":"gold","value":500}]})"),[this,Channel]()
			{
				Channel->NativePolicy.BindLambda([this](const FString& Who,const FString&,const FESGIntent& I) -> FString
				{
					++Asked;
					return Who==TEXT("ada") && I.Verb==TEXT("buy") && I.Target==TEXT("lamp") ?
						FString(TEXT(R"({"do":[{"do":"rule_change","key":"gold","amount":-5},{"do":"rule_change","key":"lamps","amount":1}]})")) : FString();
				});
				if (!Channel->BindGameplayPlayer(TEXT("intent"),TEXT("camp"),TEXT("ada"))) return Fail(TEXT("bind"));
				Player->GetWorldTimerManager().SetTimer(Beat,FTimerDelegate::CreateLambda([this]()
				{
					if (bDone || !Player.IsValid()) return;
					// Every fifth commit concerns the guest. The others must neither reach it nor cost it a decision.
					const bool bShown=++Beats%5==0;
					Visible+=bShown;
					Send(TEXT("beat_")+LexToString(Beats),FString::Printf(TEXT(R"({"do":"rule_change","owner":"%s","key":"gold","amount":1})"),bShown ? TEXT("ada") : TEXT("bo")));
				}),.05f,true);
			});
		if (Step==1)
		{
			// The guest is done. Settle the writes on their way, then give the connection to somebody else.
			Player->GetWorldTimerManager().ClearTimer(Beat);
			return Send(TEXT("last"),TEXT(R"({"do":"rule_fact","owner":"bo","key":"gold","value":77})"),[this,Channel]()
			{
				if (!Channel->BindGameplayPlayer(TEXT("intent"),TEXT("camp"),TEXT("bo"))) Fail(TEXT("rebind"));
			});
		}
		Report();
	}

	void TryBuy()
	{
		if (bWaiting || Bought>=Lamps || Gold<5 || Stage!=0) return;
		Buy.Verb=TEXT("buy");
		Buy.Target=TEXT("lamp");
		Buy.View=Purse();
		Buy.OfferedRevision=Offer;
		Buy.RequestId=FGuid::NewGuid();
		bWaiting=Player->IntentChannel->SendGameplayIntent(Buy);
		SentAt=FPlatformTime::Seconds();
	}

	void Client(AESGProbeController* Controller)
	{
		Player=Controller;
		auto* Channel=Player->IntentChannel.Get();
		Channel->OpenGameplayView(Purse());
		Channel->OnNativeView.AddLambda([this](const FString&,const FESGView& View)
		{
			if (bDone || !Player.IsValid()) return;
			if (!View.Known)
			{
				++Unknown;
				if (Stage!=1) return Fail(TEXT("lost the view"));
				Stage=2;
				Version=0;
				return;
			}
			++Updates;
			const FString Owner=UESGDataLibrary::GetGameplayText(View.Data,TEXT("owner"));
			if (View.Version!=Version+1) return Fail(TEXT("a version is missing"));
			if (UESGDataLibrary::HasGameplayData(View.Data,TEXT("facts.debt"))) return Fail(TEXT("saw a private fact"));
			if (Owner!=(Stage==2 ? TEXT("bo") : TEXT("ada"))) return Fail(TEXT("saw somebody else: ")+Owner);
			Version=View.Version;
			Offer=View.Offer;
			Gold=UESGDataLibrary::GetGameplayInteger(View.Data,TEXT("facts.gold"),-1);
			if (Stage==2)
			{
				if (Gold!=77) return Fail(TEXT("the new player's purse"));
				Player->ServerLaneStep(2);
				return Report();
			}
			TryBuy();
		});
		Channel->OnNativeReceipt.AddLambda([this](FGuid Key,const FESGReceipt& A)
		{
			if (bDone || !Player.IsValid() || Key!=Buy.RequestId) return;
			LongestMs=FMath::Max(LongestMs,(FPlatformTime::Seconds()-SentAt)*1000);
			bWaiting=false;
			if (A.Accepted) ++Bought;
			else if (A.Terminal && A.Reason==TEXT("stale_offer")) ++Stale;
			else return Fail(TEXT("refused ")+A.Reason);
			if (Bought<Lamps) return;
			Stage=1;
			Player->ServerLaneStep(1);
		});
		// The next purchase waits for the content that shows the last one.
		Controller->ServerLaneStep(0);
	}
};
static FESGViewNet ViewNet;
