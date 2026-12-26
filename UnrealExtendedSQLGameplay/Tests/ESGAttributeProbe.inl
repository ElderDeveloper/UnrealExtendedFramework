// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// One disposable arena per process. All identities, area changes and grants
// originate at the host. No RPC accepts an owner, identity or field list.
struct FESGAttributeNet
{
	static constexpr int32 Owners = 300;
	static constexpr int32 SwapIdentity = 4, StepOutside = 5, RestrictAudience = 7;
	static constexpr int32 DisconnectAt = 10, Rejoined = 11, RestoreAudience = 12;
	static constexpr int32 Replaced = 16, Reauthorized = 17, Burst = 18;

	struct FView
	{
		int32 Generation = 0, Health = -1, Focus = -1;

		bool operator==(const FView& Other) const
		{
			return Generation == Other.Generation && Health == Other.Health && Focus == Other.Focus;
		}
	};

	struct FViewer
	{
		TWeakObjectPtr<AESGProbeController> Controller;
		TWeakObjectPtr<UESGAttributeWatch> Watches[Owners];
		FView Sent[Owners];
		int64 Sequence[Owners] = {};
		FString Player;
		int32 Resolved = -1;
	};

	TWeakPtr<FESQLSession> Session;
	FViewer Viewers[3];
	FTimerHandle Pump;
	int32 Phase = 0, Waiting = 0;
	int64 Revision = 0;
	bool bStopped = false, bReady = false, bMasked = false, bLeft = false;
	int32 Pulses[Owners] = {};
	double FrameStart = 0;
	int64 CommitCallbacks = 0, WatchSteps = 0;
	TArray<TSharedPtr<FJsonValue>> Samples;
	int32 Rows = 0, Clears = 0, Events = 0, Refusals = 0, Explanations = 0;

	// The two guest processes keep only their own sparse replacement cache.
	TWeakObjectPtr<AESGProbeController> Local;
	FView Cache[Owners];
	int32 Seat = 0, Bindings = 0;
	bool bReturning = false, bOffered = false, bPending = false;
	FESGIntent Offer;

	static bool Enabled() { return FParse::Param(FCommandLine::Get(), TEXT("ESGAttributes")); }
	static bool Configure(FESQLProfile& Profile)
	{
		if (ESG::OwnerOf(TEXT("attribute_settle")).IsEmpty()) return false;
		Profile.Tracked = {TEXT("rule_scope")};
		Profile.Limits.MaxRows = 2048;
		Profile.Limits.MaxReadSteps = 600000;
		Profile.Limits.MaxCommandSteps = 150000;
		Profile.Limits.ReadTimeoutMs = 500;
		return true;
	}

	void Abort(const FString& Why)
	{
		if (bStopped) return;
		bStopped = true;
		ESQLProbe::GameplayNet::Finish(TEXT("attributes phase ") + LexToString(Phase) + TEXT(" ") + Why);
	}

	static FString Wolf(int32 I) { return TEXT("wolf_") + LexToString(I); }
	static int32 Frame(int32 P)
	{
		if (P >= 1 && P <= 3) return P - 1;
		if (P >= 8 && P <= 10) return P - 5;
		if (P >= 13 && P <= 15) return P - 7;
		return -1;
	}

	// An independent receiving-side model checks every held and absent row.
	static FView Expected(int32 S, int32 P, int32 I)
	{
		if (I != 299 && ((S == 2 && P < StepOutside) || (S == 1 && P == StepOutside))) return {};
		if (P >= RestrictAudience && P < RestoreAudience && (I == 0 || (I == 1 && S != 1))) return {};
		if (P == Replaced && I == 1) return {};
		if (I == 1 && P >= Reauthorized) return {301, P == Burst ? 0 : 67, S == 1 ? 15 : -1};
		const int32 Batches = FMath::Clamp(P,0,3) + FMath::Clamp(P-7,0,3) + FMath::Clamp(P-12,0,3);
		const int32 Health = 100 - (Batches + 2 - I % 3) / 3;
		const int32 Focus = P < SwapIdentity ? 40 : P < Rejoined ? 41 : 42;
		return {I + 1, Health, S == 1 && I == int32(P >= SwapIdentity) ? Focus : -1};
	}

	static int32 Target(int32 P) { return P <= SwapIdentity ? 0 : 1; }
	static bool Explains(int32 P) { return P == 0 || P == Reauthorized; }
	static bool Priced(int32 P) { return P == RestrictAudience || P == Rejoined; }
	static bool Prompt(int32 S, int32 P)
	{
		return (S == 1 && Explains(P)) || P == SwapIdentity || P == StepOutside || Priced(P);
	}

	// Host policy intersects area and audience. One global wolf is visible
	// everywhere. Focus additionally requires the current authenticated owner.
	TArray<FString> Fields(const FString& Player, int32 I) const
	{
		const bool InArea = Player == TEXT("cam") ? Phase >= StepOutside : Phase != StepOutside;
		const bool Own = (I == 0 && Player == TEXT("ada")) || (I == 1 && Player == TEXT("bob"));
		const bool OnlyOwner = I <= 1 && Phase >= RestrictAudience && Phase < RestoreAudience;
		if (Player.IsEmpty() || (!InArea && I != 299) || (OnlyOwner && !Own)) return {};
		if (Own) return {TEXT("health"),TEXT("focus")};
		return {TEXT("health")};
	}

	FString Resolve(int32 S, const FString& Player, const FString& Scope, const FESGIntent& Intent)
	{
		FViewer& V = Viewers[S];
		const int32 I = Target(Phase);
		if (Player != V.Player || Scope != TEXT("arena") || !Prompt(S,Phase) || V.Resolved == Phase ||
			Intent.Verb != (Priced(Phase) ? TEXT("spend") : TEXT("inspect")) || Intent.Target != Wolf(I) ||
			Intent.Version != 1 || Intent.Selection != 0 || Intent.OfferedRevision != Revision)
		{
			Abort(TEXT("invalid bound offer"));
			return {};
		}
		V.Resolved = Phase;
		if (Explains(Phase)) ++Explanations;
		else ++Refusals;
		if (!Fields(Player,I).Contains(TEXT("focus"))) return {};
		if (Priced(Phase))
			return TEXT(R"({"do":"attribute_spend","owner":"wolf_1","generation":2,"attribute":"health","amount":999})");
		return FString::Printf(TEXT(R"({"do":"attribute_explain","owner":"wolf_%d","generation":%d,"attribute":"focus"})"),
			I, I ? 301 : 1);
	}

	bool Bind(int32 S, const FString& Identity)
	{
		FViewer& V = Viewers[S];
		V.Player = Identity;
		auto* Channel = V.Controller->IntentChannel.Get();
		Channel->NativePolicy.BindLambda([this, S](const FString& Player, const FString& Scope, const FESGIntent& Intent)
		{
			return Resolve(S,Player,Scope,Intent);
		});
		return Channel->BindGameplayPlayer(TEXT("intent"), TEXT("arena"), Identity);
	}

	void Join(AESGProbeController* Controller)
	{
		using namespace ESQLProbe::GameplayNet;
		if (bStopped) return;
		const int32 S = Connections == 2 ? 2 : 1;
		if (Connections < 1 || Connections > 3 || Viewers[S].Controller.IsValid() ||
			(Connections == 3 && (!bLeft || Phase != DisconnectAt))) return Abort(TEXT("unexpected login"));
		Viewers[S].Controller = Controller;
		if (!Bind(S, Connections == 1 ? TEXT("ada") : Connections == 2 ? TEXT("cam") : TEXT("bob")))
			return Abort(TEXT("bind"));
		if (Connections == 1) return Store(TEXT("Owner.txt"),TEXT("ready for observer"));
		if (Connections == 3)
		{
			++Phase;
			Watch(1);
			bReady = true;
			return;
		}
		const auto Db = Session.Pin();
		if (!Db || !Viewers[1].Controller.IsValid()) return Abort(TEXT("missing world or owner"));
		Db->SetProfiling(true);
		Controller->GetWorldTimerManager().SetTimer(Pump, FTimerDelegate::CreateLambda([this] { Publish(); }), .01f, true);
		Seed(0);
	}

	void Unwatch(int32 S)
	{
		FViewer& V = Viewers[S];
		for (auto& Weak : V.Watches)
		{
			auto* W = Weak.Get();
			if (!W) return Abort(TEXT("lost watch"));
			W->Cancel();
			if (!W->IsFinished() || !W->ReadOwner().Amounts.IsEmpty()) return Abort(TEXT("cached after cancel"));
		}
		V = FViewer();
	}

	void Left(AESGProbeController* Controller)
	{
		if (bStopped) return;
		if (!Controller || Controller != Viewers[1].Controller.Get(true) || Phase != DisconnectAt || bLeft || Waiting)
			return Abort(TEXT("unexpected logout"));
		Unwatch(1);
		if (bStopped) return;
		bLeft = true;
		// A returning client must read the current grant, not its last display.
		Submit(TEXT("offline_focus"), TEXT(R"({"do":"attribute_change","owner":"wolf_1","generation":2,"attribute":"focus","amount":1})"),
			[this](const FESGResult& R)
		{
			if (ESG::Int(*ESG::Parse(R.Output),TEXT("amount")) != 42 || !R.Events.IsEmpty()) return Abort(TEXT("offline focus"));
			ESQLProbe::GameplayNet::Store(TEXT("Logout.txt"),TEXT("all owner grants released and focus changed"));
		});
	}

	void Watch(int32 S)
	{
		FViewer& V = Viewers[S];
		for (int32 I = 0; I < Owners; ++I)
		{
			auto* W = UESGAttributeWatch::WatchAttributes(V.Controller.Get(),TEXT("intent"),TEXT("arena"),
				Wolf(I),I+1,Fields(V.Player,I));
			V.Watches[I] = W;
			W->Activate();
			if (!W->IsActive()) return Abort(TEXT("watch disabled ") + Wolf(I));
		}
	}

	void Reproject()
	{
		for (int32 S = 1; S <= 2; ++S)
		{
			FViewer& V = Viewers[S];
			for (int32 I = 0; I < Owners; ++I)
			{
				auto* W = V.Watches[I].Get();
				const auto Approved = Fields(V.Player,I);
				if (!W || !W->SetAttributeVisibility(Phase == Reauthorized && I == 1 ? 301 : I+1, Approved))
					return Abort(TEXT("invalid grant"));
				for (const auto& Field : W->ReadOwner().Amounts)
					if (!Approved.Contains(Field.Key)) return Abort(TEXT("asynchronous revocation"));
			}
		}
		bReady = true;
	}

	void Submit(FString Key, FString Body, TFunction<void(const FESGResult&)> Next)
	{
		const auto Db = Session.Pin();
		if (!Db) return Abort(TEXT("world closed"));
		FESGRequest R;
		R.Scope = TEXT("arena");
		R.Issuer = TEXT("server");
		R.Request = MoveTemp(Key);
		R.Input = MoveTemp(Body);
		R.ExpectedRevision = Revision;
		R.Now = Revision + 1;
		R.bTrace = true;
		ESG::Submit(Db.ToSharedRef(),MoveTemp(R),[this,Next=MoveTemp(Next)](FESGResult Result)
		{
			if (bStopped) return;
			if (!Result.bTerminal || !Result.bAccepted || Result.bReplay || Result.Revision != Revision+1)
				return Abort(TEXT("transaction ") + Result.Reason);
			Revision = Result.Revision;
			Next(Result);
		});
	}

	static FString AddOwner(int32 I, int32 HP, int32 Focus)
	{
		return FString::Printf(TEXT(R"({"do":"attribute_add","owner":"wolf_%d","attributes":{
			"health":{"kind":"pool","whole":true,"amount":%d,"maximum":100},
			"focus":{"amount":%d},"private":{"kind":"pool","amount":777}}})"), I,HP,Focus);
	}

	void Seed(int32 Batch)
	{
		FString Plan = TEXT(R"({"do":[)");
		for (int32 J = 0; J < 100; ++J)
		{
			const int32 I = Batch*100 + J;
			if (J) Plan += TEXT(",");
			Plan += AddOwner(I,100,40+I);
		}
		Submit(TEXT("seed_") + LexToString(Batch),Plan + TEXT("]}"), [this,Batch](const FESGResult& R)
		{
			if (ESG::Int(*ESG::Parse(R.Output),TEXT("generation")) != 100*(Batch+1)) return Abort(TEXT("seed generation"));
			if (Batch < 2) return Seed(Batch+1);
			Watch(1);
			Watch(2);
			bReady = true;
		});
	}

	void HiddenChange()
	{
		Submit(TEXT("hidden"),TEXT(R"({"do":"attribute_change","owner":"wolf_0","attribute":"private","amount":13,"source":"masked_cause"})"),
			[this](const FESGResult& R)
		{
			if (R.Events.Num() != 1 || ESG::Str(*R.Events[0]->AsObject(),TEXT("source")) != TEXT("masked_cause") ||
				ESG::Int(*R.Events[0]->AsObject(),TEXT("after")) != 790) return Abort(TEXT("missing private event"));
			// No notification, even an empty update, may signal this commit.
			bMasked = bReady = true;
		});
	}

	void Hits(int32 Batch)
	{
		FString Plan = TEXT(R"({"do":"attribute_settle","steps":[)");
		for (int32 J = 0; J < 100; ++J)
		{
			if (J) Plan += TEXT(",");
			Plan += FString::Printf(TEXT(R"({"do":"attribute_change","owner":"wolf_%d","attribute":"health","amount":-1})"),
				(J*3 + Batch) % Owners);
		}
		FrameStart = FPlatformTime::Seconds();
		Submit(TEXT("hits_") + LexToString(Batch), Plan + TEXT("]}"), [this,Batch](const FESGResult& R)
		{
			using namespace ESG;
			const auto Db = Session.Pin();
			if (!Db || R.Events.Num() != 100) return Abort(TEXT("missing health events"));
			auto Sample = MakeShared<FJsonObject>();
			Sample->SetNumberField(TEXT("batch"),Batch);
			Sample->SetNumberField(TEXT("read_steps"),R.Cost.ReadSteps);
			Sample->SetNumberField(TEXT("write_steps"),R.Cost.WriteSteps);
			Sample->SetNumberField(TEXT("commit_ms"),R.Cost.ElapsedMs);
			const auto Trace = Db->GetTraceSample();
			if (!Viewers[2].Watches[299].IsValid()) return Abort(TEXT("lost global watch"));
			CommitCallbacks = Trace.Completed;
			WatchSteps = Viewers[2].Watches[299]->GetSharedReadSteps();
			Sample->SetNumberField(TEXT("scope_publish_us"),Trace.LastPublishUs);
			Samples.Add(MakeShared<FJsonValueObject>(Sample));
			for (int32 J = 0; J < 100; ++J)
			{
				const int32 I = (J*3 + Batch) % Owners;
				const auto& Event = *R.Events[J]->AsObject();
				if (Str(Event,TEXT("event")) != TEXT("attribute_changed") || Str(Event,TEXT("owner")) != Wolf(I) ||
					Str(Event,TEXT("attribute")) != TEXT("health") || Int(Event,TEXT("before")) != 100 - Batch/3 ||
					Int(Event,TEXT("after")) != 99 - Batch/3) return Abort(TEXT("hit order ") + Wolf(I));
				Pulses[I] = 1;
			}
			bReady = true;
		});
	}

	void Advance()
	{
		++Phase;
		FMemory::Memzero(Pulses);
		if (Frame(Phase) >= 0) return Hits(Frame(Phase));
		if (Phase == SwapIdentity && !Bind(1,TEXT("bob"))) return Abort(TEXT("identity swap"));
		if (Phase == Replaced)
		{
			Submit(TEXT("replace"),TEXT(R"({"do":[{"do":"attribute_remove","owner":"wolf_1","generation":2},)") +
				AddOwner(1,67,15) + TEXT("]}"),[this](const FESGResult& R)
			{
				if (ESG::Int(*ESG::Parse(R.Output),TEXT("generation")) != 301) return Abort(TEXT("replacement generation"));
				bReady = true;
			});
			return;
		}
		if (Phase == Burst)
		{
			Submit(TEXT("clip"),TEXT(R"({"do":"attribute_settle","steps":[
				{"do":"attribute_change","owner":"wolf_1","generation":301,"attribute":"health","amount":-1},
				{"do":"attribute_change","owner":"wolf_1","generation":301,"attribute":"health","amount":-2},
				{"do":"attribute_change","owner":"wolf_1","generation":301,"attribute":"health","amount":-99}
			]})"),[this](const FESGResult& R)
			{
				if (R.Events.Num() != 4 || ESG::Str(*R.Events[3]->AsObject(),TEXT("event")) != TEXT("attribute_empty"))
					return Abort(TEXT("clipped burst"));
				Pulses[1] = 2;
				bReady = true;
			});
			return;
		}
		Reproject();
	}

	// Read only the production replacement snapshots. Neither the plan nor
	// the raw event, SQL record, explanation or source crosses this boundary.
	bool Delta(int32 S, int32 I, TArray<int32>& Out)
	{
		FViewer& V = Viewers[S];
		auto* W = V.Watches[I].Get();
		if (!W || !W->IsActive()) return false;
		const auto& Snapshot = W->ReadOwner();
		FView Value;
		double Amount = 0;
		const bool HP = W->ReadAmount(TEXT("health"),Amount);
		if (HP)
		{
			if (Amount < 0 || Amount > 100 || Amount != int32(Amount)) return false;
			Value.Health = int32(Amount);
			Value.Generation = Phase >= Reauthorized && I == 1 ? 301 : I+1;
		}
		const bool Focus = W->ReadAmount(TEXT("focus"),Amount);
		if (Focus)
		{
			if (!HP || Amount < 0 || Amount > 50 || Amount != int32(Amount)) return false;
			Value.Focus = int32(Amount);
		}
		if (Snapshot.Amounts.Num() != int32(HP) + int32(Focus) || !(Value == Expected(S,Phase,I))) return false;
		const bool Changed = !(Value == V.Sent[I]);
		const int64 Next = V.Sequence[I] ? V.Sequence[I] + int32(Changed) : 1;
		if (Snapshot.Sequence != Next || (bMasked && Changed)) return false;
		V.Sequence[I] = Next;
		if (Changed)
		{
			// Tombstones reveal no replacement generation or amount.
			const int32 Pulse = HP && V.Sent[I].Generation == Value.Generation ? Pulses[I] : 0;
			Out.Append({I, Value.Generation, Value.Health, Value.Focus, Pulse});
			++Rows;
			Clears += int32(!HP);
			Events += int32(Pulse > 0);
			V.Sent[I] = Value;
		}
		return true;
	}

	void Publish()
	{
		if (bStopped || !bReady) return;
		const auto Db = Session.Pin();
		if (!Db) return Abort(TEXT("world closed while publishing"));
		if (Db->NumPending()) return;
		bReady = false;
		TArray<int32> Changes[3];
		for (int32 S = 1; S <= 2; ++S)
		{
			if (!Viewers[S].Controller.IsValid()) return Abort(TEXT("missing recipient"));
			for (int32 I = 0; I < Owners; ++I)
				if (!Delta(S,I,Changes[S])) return Abort(TEXT("snapshot or sequence ") + Wolf(I) + TEXT(" seat ") + LexToString(S));
		}
		if (bMasked)
		{
			bMasked = false;
			return Advance();
		}
		if (Frame(Phase) >= 0)
		{
			const auto Trace = Db->GetTraceSample();
			const int64 Reads = Trace.Completed - CommitCallbacks;
			const int64 Steps = Viewers[2].Watches[299]->GetSharedReadSteps() - WatchSteps;
			if (Reads != 1 || Steps <= 0) return Abort(TEXT("shared view reads ") + LexToString(Reads));
			auto Sample = Samples.Last()->AsObject();
			Sample->SetNumberField(TEXT("watch_reads"),Reads);
			Sample->SetNumberField(TEXT("watch_steps"),Steps);
			Sample->SetNumberField(TEXT("watch_worker_us"),Trace.LastWorkerUs);
			Sample->SetNumberField(TEXT("watch_callback_us"),Trace.LastCallbackUs);
			Sample->SetNumberField(TEXT("view_ms"),(FPlatformTime::Seconds()-FrameStart)*1000.);
		}
		Waiting = (1 << 1) | (1 << 2);
		for (int32 S = 1; S <= 2; ++S)
			Viewers[S].Controller->ClientAttributeView(Phase,Changes[S],Prompt(S,Phase) ? Revision : -1);
	}

	void Ack(AESGProbeController* Controller, int32 Completed)
	{
		if (bStopped) return;
		const int32 S = Controller == Viewers[1].Controller.Get() ? 1 : 2;
		if (Controller != Viewers[S].Controller.Get() || Phase != Completed || !(Waiting & (1 << S)) ||
			(Prompt(S,Phase) && Viewers[S].Resolved != Phase)) return Abort(TEXT("unexpected acknowledgement"));
		Waiting &= ~(1 << S);
		if (Waiting) return;
		if (Frame(Phase) >= 0)
			Samples.Last()->AsObject()->SetNumberField(TEXT("ack_ms"),(FPlatformTime::Seconds()-FrameStart)*1000.);
		if (Explains(Phase)) ++Revision; // A successful host-only explanation committed its receipt.
		if (!Phase) return HiddenChange();
		if (Phase == DisconnectAt)
		{
			FMemory::Memzero(Pulses);
			return ESQLProbe::GameplayNet::Store(TEXT("Committed.txt"),TEXT("owner verified before interruption"));
		}
		if (Phase == Burst)
		{
			Controller->GetWorldTimerManager().ClearTimer(Pump);
			Unwatch(1);
			Unwatch(2);
			return Report(false);
		}
		Advance();
	}

	void Report(bool Partial)
	{
		using namespace ESQLProbe::GameplayNet;
		if (bStopped) return;
		FJsonObject Data;
		Data.SetBoolField(TEXT("iris"),bIris);
		Data.SetStringField(TEXT("role"),Role);
		Data.SetBoolField(TEXT("passed"),true);
		Data.SetNumberField(TEXT("seat"),Seat);
		Data.SetNumberField(TEXT("phase"),Phase);
		Data.SetNumberField(TEXT("rows"),Rows);
		Data.SetNumberField(TEXT("tombstones"),Clears);
		Data.SetNumberField(TEXT("events"),Events);
		Data.SetNumberField(TEXT("refused"),Refusals);
		Data.SetNumberField(TEXT("explained"),Explanations);
		if (!Seat)
		{
			Data.SetNumberField(TEXT("connections"),Connections);
			Data.SetNumberField(TEXT("revision"),Revision);
			Data.SetBoolField(TEXT("disconnected"),bLeft);
			Data.SetArrayField(TEXT("batches"),Samples);
		}
		else
		{
			int32 Held = 0, Sum = 0;
			for (const auto& Value : Cache)
				if (Value.Generation) { ++Held; Sum += Value.Health; }
			Data.SetNumberField(TEXT("owners"),Held);
			Data.SetNumberField(TEXT("health"),Sum);
			Data.SetNumberField(TEXT("bindings"),Bindings);
		}
		Store(Partial ? TEXT("Partial.json") : TEXT("Result.json"),ESG::Json(Data));
		bStopped = !Partial;
	}

	void StartClient(AESGProbeController* Controller)
	{
		if (!FParse::Value(FCommandLine::Get(),TEXT("ESGSeat="),Seat) || (Seat != 1 && Seat != 2))
			return Abort(TEXT("invalid recipient"));
		Local = Controller;
		bReturning = FParse::Param(FCommandLine::Get(),TEXT("ESGReturn"));
		Phase = bReturning ? Rejoined-1 : -1;
		Controller->IntentChannel->OnNativeBinding.AddLambda([this](bool Bound)
		{
			if (!Bound) return Abort(TEXT("unexpected guest revocation"));
			++Bindings;
			MaybeOffer();
		});
		Controller->IntentChannel->OnNativeReceipt.AddLambda([this](FGuid RequestId, const FESGReceipt& Receipt)
		{
			const bool Accept = Explains(Phase);
			if (!bPending || RequestId != Offer.RequestId || !Receipt.Terminal || Receipt.Replay ||
				Receipt.Accepted != Accept || Receipt.Revision != Offer.OfferedRevision + int64(Accept) ||
				!Receipt.Output.IsEmpty() || Receipt.HasFailedStep || Receipt.FailedStep != 0 ||
				(Accept ? !Receipt.Reason.IsEmpty() : Receipt.Reason != TEXT("refused")))
				return Abort(TEXT("private or incorrect receipt"));
			if (Accept) ++Explanations;
			else ++Refusals;
			bPending = false;
			Confirm();
		});
		Controller->ServerAttributeJoin();
	}

	// Iris can deliver the actor RPC and the binding on different frames.
	void MaybeOffer()
	{
		if (!bOffered || bStopped) return;
		const int32 Required = Seat == 1 && !bReturning && Phase >= SwapIdentity ? 2 : 1;
		if (Bindings < Required) return;
		if (Bindings != Required || !Local.IsValid()) return Abort(TEXT("unexpected binding"));
		bOffered = false;
		bPending = true;
		if (!Local->IntentChannel->SendGameplayIntent(Offer)) Abort(TEXT("offer unavailable"));
	}

	void Confirm()
	{
		if (!Local.IsValid()) return Abort(TEXT("missing guest controller"));
		if (Phase == DisconnectAt && Seat == 1) Report(true);
		Local->ServerAttributeAck(Phase);
		if (Phase == Burst) Report(false);
	}

	void Apply(AESGProbeController* Controller, int32 P, const TArray<int32>& Changes, int64 OfferedRevision)
	{
		if (bStopped || bOffered || bPending || Local.Get() != Controller || P != Phase+1 || P > Burst ||
			Changes.Num() > Owners*5 || Changes.Num()%5 || (Prompt(Seat,P) ? OfferedRevision <= 0 : OfferedRevision != -1))
			return Abort(TEXT("unexpected guest update"));
		Phase = P;
		int32 Offset = 0;
		for (int32 I = 0; I < Owners; ++I)
		{
			const auto Want = Expected(Seat,P,I);
			if (Want == Cache[I]) continue;
			const bool Hit = Want.Generation && Want.Generation == Cache[I].Generation && Want.Health != Cache[I].Health;
			const int32 Pulse = Hit ? (Want.Health ? 1 : 2) : 0;
			if (Offset+5 > Changes.Num() || Changes[Offset] != I || Changes[Offset+1] != Want.Generation ||
				Changes[Offset+2] != Want.Health || Changes[Offset+3] != Want.Focus || Changes[Offset+4] != Pulse)
				return Abort(TEXT("wrong or unauthorized row ") + Wolf(I));
			Cache[I] = {Changes[Offset+1],Changes[Offset+2],Changes[Offset+3]};
			Offset += 5;
			++Rows;
			Clears += int32(!Want.Generation);
			Events += int32(Hit);
		}
		if (Offset != Changes.Num()) return Abort(TEXT("extra fields or duplicate rows"));
		if (!Prompt(Seat,P)) return Confirm();
		Offer.RequestId = FGuid::NewGuid();
		Offer.OfferedRevision = OfferedRevision;
		Offer.Verb = Priced(P) ? TEXT("spend") : TEXT("inspect");
		Offer.Target = Wolf(Target(P));
		bOffered = true;
		MaybeOffer();
	}
};

static FESGAttributeNet AttributeNet;
