// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "ESGCommitEvents.h"
#include "ESGMessages.h"
#include "Messages/EFMessageSubsystem.h"
#endif
#include "ESGInspection.h"
#include "ESGStorage.h"
#include "ESGOccurrences.h"
#include "ESGOpening.h"
#include "ESGWorkerDispatch.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeRWLock.h"
#include "ESGNamedRules.h"
#include "ESQLAttachmentComponent.h"

namespace ESG
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	// Older SQL runtimes only support the explicit standalone context.
	template<typename TSession>
	static TWeakObjectPtr<const UObject> MessageSource(const TSession& Session, const FESGRequest& Request)
	{
		if constexpr (requires { Session.GetMessageContext(); })
		{
			const auto Owner = Session.GetMessageContext();
			if (!Owner.IsExplicitlyNull()) return Owner;
		}
		return Request.MessageContext;
	}

	static void NotifyCommit(const TWeakPtr<FESQLSession>& Database, const FESGRequest& Request, const FESGResult& Result)
	{
		check(IsInGameThread());
		if (!Result.bAccepted || !Result.bTerminal || Request.bPreview || Request.bReceiptOnly ||
			Result.bReplay || Result.bIdle || Result.Events.IsEmpty() || Result.Reason == TEXT("private")) return;

		const auto Session = Database.Pin();
		if (!Session || !Session->IsOpen()) return;
		const auto Source = MessageSource(*Session, Request);
		if (!Source.IsValid()) return;

		const FCommitEvents Events(Result);
		if (!Events.Changes) return;

		FESGCommitMessage Message;
		Message.ProfileId = Session->GetId();
		Message.Scope = Request.Scope;
		Message.Revision = Result.Revision;
		const auto Publish = [&](FGameplayTag Channel)
		{
			// The first notification can close the session or tear down its world.
			if (!Session->IsOpen() || !Source.IsValid()) return;
			if (auto* Bus = UEFMessageSubsystem::Get(Source.Get()))
				Bus->PublishFrom(Source.Get(), Channel, Message);
		};
		if (Events.Changes & FCommitEvents::Reward) Publish(ESGMessages::RewardCommitted);
		if (Events.Changes & FCommitEvents::Inventory) Publish(ESGMessages::InventoryChanged);
		if (Events.Changes & FCommitEvents::Quest) Publish(ESGMessages::QuestChanged);
		if (Events.Changes & FCommitEvents::Dialogue) Publish(ESGMessages::DialogueChanged);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
		if (Events.Changes & FCommitEvents::Rules) Publish(ESGMessages::RulesChanged);
		if (Events.Changes & FCommitEvents::Attributes) Publish(ESGMessages::AttributesChanged);
		if (Events.Changes & FCommitEvents::Effects) Publish(ESGMessages::EffectsChanged);
		if (Events.Changes & FCommitEvents::Progression) Publish(ESGMessages::ProgressionChanged);
		if (Events.Changes & FCommitEvents::Loot) Publish(ESGMessages::LootChanged);
		if (Events.Changes & FCommitEvents::DynamicActions) Publish(ESGMessages::DynamicActionsChanged);
		if (Events.Changes & FCommitEvents::Interactions) Publish(ESGMessages::InteractionsChanged);
		if (Events.Changes & FCommitEvents::Director) Publish(ESGMessages::DirectorChanged);
		if (Events.Changes & FCommitEvents::Scenarios) Publish(ESGMessages::ScenariosChanged);
		if (Events.Changes & FCommitEvents::Simulation) Publish(ESGMessages::SimulationChanged);
#endif
	}
#endif

	// One revision guards all modules in a scope, including absent rows. Keep receipts
	// separately so an old operation never has to re-run its resolver after a restart.
	FString Storage::RecordSchema()
	{
		return TEXT("CREATE TABLE rule_scope(scope TEXT PRIMARY KEY,revision INTEGER NOT NULL,clock_ms INTEGER NOT NULL) STRICT, WITHOUT ROWID;")
			TEXT("CREATE TABLE rule_state(scope TEXT NOT NULL,module TEXT NOT NULL,version INTEGER NOT NULL,body TEXT NOT NULL CHECK(json_valid(body)),PRIMARY KEY(scope,module)) STRICT, WITHOUT ROWID;")
			TEXT("CREATE TABLE rule_fact(scope TEXT NOT NULL,owner TEXT NOT NULL,fact TEXT NOT NULL,amount INTEGER NOT NULL CHECK(amount BETWEEN -9007199254740991 AND 9007199254740991),PRIMARY KEY(scope,owner,fact)) STRICT, WITHOUT ROWID;")
			TEXT("CREATE TABLE rule_event(scope TEXT NOT NULL,seq INTEGER NOT NULL CHECK(seq>0),event TEXT NOT NULL,clock_ms INTEGER NOT NULL CHECK(clock_ms>=0),payload TEXT NOT NULL CHECK(json_valid(payload)),PRIMARY KEY(scope,seq)) STRICT, WITHOUT ROWID;")
			TEXT("CREATE TABLE rule_record(scope TEXT NOT NULL,module TEXT NOT NULL,family TEXT NOT NULL,entity TEXT NOT NULL,body TEXT NOT NULL CHECK(json_valid(body)),PRIMARY KEY(scope,module,family,entity)) STRICT, WITHOUT ROWID;")
			TEXT("CREATE TABLE rule_receipt(scope TEXT NOT NULL,issuer TEXT NOT NULL,request TEXT NOT NULL,input TEXT NOT NULL,outcome TEXT NOT NULL,PRIMARY KEY(scope,issuer,request)) STRICT, WITHOUT ROWID;");
	}

	FString Schema()
	{
		return Storage::RecordSchema() + FESQLAttachmentStore::Schema() + Storage::AttributeSchema();
	}

#if !UE_BUILD_SHIPPING
	// A handler that writes to a shared row instead of asking Ensure would change a committed
	// revision. -ESGVerifyImages compares the text of the source around every plan.
	static bool VerifyImages()
	{
		static const bool bVerify = FParse::Param(FCommandLine::Get(),TEXT("ESGVerifyImages"));
		return bVerify;
	}
#endif

#if WITH_DEV_AUTOMATION_TESTS
	uint32& Storage::TestSeed()
	{
		static uint32 Seed = 0;
		return Seed;
	}
#endif
	static uint64 FreshEntropy()
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (Storage::TestSeed()) return Storage::TestSeed();
#endif
#if !UE_BUILD_SHIPPING
		// A repeatable session for tests and recorded scenarios.
		if (int32 Seed = 0; FParse::Value(FCommandLine::Get(),TEXT("ESGSeed="),Seed) && Seed > 0) return uint32(Seed);
#endif
		// As many bits as a number in JSON keeps. Nobody who knows some results can try every secret.
		const FGuid Fresh = FGuid::NewGuid();
		return FMath::Max<uint64>(1,((uint64(Fresh.A ^ Fresh.C) << 32) | (Fresh.B ^ Fresh.D)) & ((uint64(1) << 53) - 2));
	}

	// Shutdown waits for already executing module code. Jobs which have not
	// entered the projection yet fall back when a provider is replaced or unloaded.
	static FRWLock ProjectionLock;
	static uint64 ProjectionGeneration = 0;

	static TMap<FString,FESGFollowUp>& FollowUps()
	{
		static TMap<FString,FESGFollowUp> All;
		return All;
	}
	bool IsNotNow(const FString& Reason, bool bAlone)
	{
		if (Reason == TEXT("alarm_first") || Reason == TEXT("pending_ticks")) return true;
		return !bAlone && (Reason == TEXT("action_budget") || Reason == TEXT("event_budget"));
	}
	bool RegisterFollowUp(const FString& Feature, const FESGFollowUp& FollowUp)
	{
		check(IsInGameThread());
		if (!Id(Feature) || !FollowUp.Settle || FollowUp.Watches.IsEmpty() || FollowUps().Contains(Feature)) return false;
		FWriteScopeLock Lock(ProjectionLock);
		++ProjectionGeneration;
		FollowUps().Add(Feature,FollowUp);
		return true;
	}
	void UnregisterFollowUp(const FString& Feature)
	{
		check(IsInGameThread());
		FWriteScopeLock Lock(ProjectionLock);
		++ProjectionGeneration;
		FollowUps().Remove(Feature);
	}

	/** The rows of every feature as the plan found them. A changed feature has rows of its own afterwards. */
	struct FStart
	{
		TMap<FString,const FJsonObject*> Rows;
		// The strict mode also runs plans on a private copy, where changes happen in place. It compares the content.
		bool bContent = false;
		bool Changed(const FJsonObject& Root, const FString& Feature) const
		{
			const auto* Now = Obj(Root,Feature);
			const auto* Before = Rows.FindRef(Feature);
			return Now != Before && (!bContent || !Now || !Before || Json(*Now) != Json(*Before));
		}
		bool ChangedAny(const FJsonObject& Root) const
		{
			for (const auto& Pair : Root.Values) if (Changed(Root,FString(*Pair.Key))) return true;
			for (const auto& Pair : Rows) if (!Root.HasField(Pair.Key)) return true;
			return false;
		}
	};
	static bool Follow(FESGContext& C, const FStart& Start)
	{
		// A worker has a copy of its own and never looks at the live registry.
		const auto& All = C.Worker ? C.Worker->FollowUps : FollowUps();
		if (All.IsEmpty()) return true;
		TArray<FString> Names;
		All.GenerateKeyArray(Names);
		// Triggers that cause each other through this work form a circle like any other.
		TGuardValue<int64> Round(C.Chain,FMath::Max<int64>(0,C.LeastChain));
		for (const FString& Feature : Opening::InOrder(Names))
		{
			const auto Entry = All.FindRef(Feature);
			if (!Entry.Watches.ContainsByPredicate([&](const FString& Watched) { return Watched == TEXT("*") ? Start.ChangedAny(*C.Root) : Start.Changed(*C.Root,Watched); })) continue;
			const auto Output = C.Output;
			TGuardValue<FString> Module(C.Module,Feature);
			TGuardValue<FString> Operation(C.Operation,TEXT("follow_up"));
			TGuardValue<FString> Calling(C.CallingFeature,Feature);
			TGuardValue<bool> Host(C.bResolvedIntent,false);
			FString Refusal;
			if (!C.Attempt([&] { return Entry.Settle(C); },Refusal))
				UE_LOG(LogExtendedSQLGameplay,Verbose,TEXT("The follow-up of %s was refused: %s"),*Feature,*Refusal);
			C.Output = Output;
			if (!C.Error.IsEmpty()) return false;
		}
		return true;
	}

	// Looking for work creates the family that would hold it. An empty one that was not there before is no change,
	// so a plan that found nothing to do writes nothing.
	static void DropEmpty(FJsonObject& Root, const FStart& Start)
	{
		TArray<FString> Modules;
		for (const auto& Pair : Root.Values) if (Obj(Root,FString(*Pair.Key)) && Start.Changed(Root,FString(*Pair.Key))) Modules.Add(FString(*Pair.Key));
		for (const FString& Module : Modules)
		{
			const auto* Before = Start.Rows.FindRef(Module);
			TArray<FString> Hollow;
			for (const auto& Family : Obj(Root,Module)->Values)
				if (Family.Value->Type == EJson::Object && Family.Value->AsObject()->Values.IsEmpty() && !(Before && Before->HasField(FString(*Family.Key)))) Hollow.Add(FString(*Family.Key));
			if (Hollow.IsEmpty()) continue;
			auto& Rows = Ensure(Root,Module);
			for (const FString& Family : Hollow) Rows.RemoveField(Family);
			if (!Before && Rows.Values.IsEmpty()) Root.RemoveField(Module);
		}
	}

	/** Every record that differs, in a stable order. */
	static void ListChanges(const FJsonObject& Root, const FStart& Start, TArray<TSharedPtr<FJsonValue>>& Out)
	{
		static constexpr int32 MaxChanges = 256;
		auto Sorted = [](const FJsonObject* A, const FJsonObject* B)
		{
			TSet<FString> Keys;
			for (const auto* Row : {A,B}) if (Row) for (const auto& Pair : Row->Values) Keys.Add(FString(*Pair.Key));
			TArray<FString> List = Keys.Array();
			List.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
			return List;
		};
		auto Differ = [](const TSharedPtr<FJsonValue>& L, const TSharedPtr<FJsonValue>& R) { return !L != !R || (L && !Same(*L,*R)); };
		auto Add = [&Out](const FString& Record, const TSharedPtr<FJsonValue>& Before, const TSharedPtr<FJsonValue>& After)
		{
			auto Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("record"),Record);
			if (Before) Row->SetField(TEXT("before"),ESG::Clone(Before));
			if (After) Row->SetField(TEXT("after"),ESG::Clone(After));
			Out.Add(MakeShared<FJsonValueObject>(Row));
		};
		TArray<FString> Modules;
		ESG::JsonKeys(Root.Values, Modules);
		Modules.Sort();
		for (const FString& Module : Modules)
		{
			const auto* After = Obj(Root,Module);
			const auto* Before = Start.Rows.FindRef(Module);
			if (!Start.Changed(Root,Module)) continue;
			for (const FString& Family : Sorted(Before,After))
			{
				// Rules keeps its own books of the event history. The events themselves are part of the result.
				if (Module == TEXT("rules") && (Family == TEXT("history") || Family == TEXT("seq") || Family == TEXT("trimmed"))) continue;
				const auto L = Before ? Before->TryGetField(Family) : nullptr, R = After->TryGetField(Family);
				const auto* Old = Before ? Obj(*Before,Family) : nullptr;
				const auto* New = Obj(*After,Family);
				if (Old == New && Old) continue;
				if (!Old && !New) { if (Differ(L,R) && Out.Num() < MaxChanges) Add(Module + TEXT("/") + Family,L,R); continue; }
				for (const FString& Key : Sorted(Old,New))
				{
					const auto A = Old ? Old->TryGetField(Key) : nullptr, B = New ? New->TryGetField(Key) : nullptr;
					if (!Differ(A,B)) continue;
					if (Out.Num() >= MaxChanges) return;
					Add(Module + TEXT("/") + Family + TEXT("/") + Key,A,B);
				}
			}
		}
	}

	/** Root is a view of Found, or a private copy with bStrict. On success Changed holds the scope after the plan, also
	 * for a preview. */
	static FESGResult EvaluateOnce(const FESGRequest& Request, const FJsonObject& Plan, const TSharedRef<FJsonObject>& Root, TSharedPtr<FJsonObject>& Changed,
		TWeakPtr<FESQLSession> Authority, FESQLCommand* ExtraWrites, const FJsonObject* SqlAnswers, FWorkerDispatch* Worker, FNoteIndex* NoteIndex, uint64 Entropy, const FJsonObject& Found, bool bStrict = false)
	{
		FESGContext C;
		C.Authority = Authority;
		C.Worker = Worker;
		C.NoteIndex = NoteIndex;
		C.ExtraWrites = ExtraWrites;
		C.SqlAnswers = SqlAnswers;
		C.Issuer = Request.Issuer;
		C.Scope = Request.Scope;
		C.Request = Request.Request;
		C.Now = Request.Now;
		C.bPreview = Request.bPreview;
		C.Entropy = Entropy;
		if (const auto Session = Authority.Pin())
		{
			C.RowLimit = Session->GetLimits().MaxRows;
			C.ByteLimit = Session->GetLimits().MaxResultBytes;
		}
		C.Root = Root;
		C.Found = &Found;
		C.bResolvedIntent = bool(Request.Resolve);
		if (!Request.Resolve && Str(Plan,TEXT("do")) == TEXT("rule_page")) C.Page = &Plan;
		FESGResult Result;
		if (!Worker)
		{
			Result.Reason = Arguments::Check(C,Plan,Result.Where);
			if (!Result.Reason.IsEmpty()) return Result;
		}
		FStart Start;
		Start.bContent = bStrict;
		const FJsonObject& Kept = bStrict ? Found : *C.Root;
		for (const auto& Pair : Kept.Values) Start.Rows.Add(FString(*Pair.Key),Obj(Kept,FString(*Pair.Key)));
		if (Request.bExplain) C.Trace = &Result.Trace;
		if (!C.Run(TEXT("rule_plan"),Plan) || !Follow(C,Start))
		{
			Result.Reason = C.Error;
			Result.Step = C.FailedStep;
			Result.Where = C.Where;
			return Result;
		}
		if (!Worker && !C.bPreview && Start.ChangedAny(*C.Root)) C.Secret();
		if (C.Events.Num() || Obj(*C.Root,TEXT("rules")))
		{
			auto& Rules = C.State(TEXT("rules"));
			auto& History = Ensure(Rules, TEXT("history"));
			int64 Seq = Int(Rules, TEXT("seq"));
			int64 Trimmed = Int(Rules,TEXT("trimmed"),FMath::Max<int64>(0,Seq-512));
			int64 Through = FMath::Max<int64>(0, Seq+C.Events.Num()-512);
			if (const auto* Readers = Obj(Rules,TEXT("readers")))
				for (const auto& Reader : Readers->Values)
					Through = FMath::Min(Through,Int(*Readers,FString(*Reader.Key)));
			// Slow readers can pin older evidence. Apply backpressure instead of
			// acknowledging a write that would permanently strand an active reader.
			if (Seq + C.Events.Num() - Through > 4096)
			{
				Result.Reason = TEXT("reader_behind");
				return Result;
			}
			for (const auto& Event : C.Events)
			{
				Event->AsObject()->SetNumberField(TEXT("seq"), ++Seq);
				// Preview history only lives through SQL validation. Committed
				// history must remain independent of events returned to the caller.
				History.SetObjectField(LexToString(Seq), Request.bPreview ? Event->AsObject() : Clone(*Event->AsObject()));
			}
			// A backlog that a reader has released leaves in parts, or the plan that ends a reader would pay for all of it.
			const int64 Cut = FMath::Min(Through, Trimmed + C.Events.Num() + 256);
			while (Trimmed < Cut) History.RemoveField(LexToString(++Trimmed));
			Rules.SetNumberField(TEXT("trimmed"),Trimmed);
			Rules.SetNumberField(TEXT("seq"), Seq);
		}
		DropEmpty(*C.Root,Start);
		if (Request.bExplain) ListChanges(*C.Root,Start,Result.Changes);
		Changed = C.Root;
		Result.bAccepted = true;
		Result.Output = Json(*C.Output);
		Result.Events = MoveTemp(C.Events);
		return Result;
	}

	/** The oldest events make place in a scope that is full, as far as every reader has read them. */
	static bool ShortenHistory(FJsonObject& Root)
	{
		auto& Rules = Ensure(Root,TEXT("rules"));
		const int64 Seq = Int(Rules,TEXT("seq")), First = Int(Rules,TEXT("trimmed"),FMath::Max<int64>(0,Seq - 512));
		int64 Through = FMath::Min(Seq,First + 64);
		if (const auto* Readers = Obj(Rules,TEXT("readers"))) for (const auto& Reader : Readers->Values) Through = FMath::Min(Through,Int(*Readers,FString(*Reader.Key)));
		if (Through <= First) return false;
		auto& History = Ensure(Rules,TEXT("history"));
		for (int64 Event = First; Event < Through;) History.RemoveField(LexToString(++Event));
		Rules.SetNumberField(TEXT("trimmed"),Through);
		return true;
	}

	static FESGResult EvaluateFor(const FESGRequest& Request, const FJsonObject& Plan, const FJsonObject& State, TSharedPtr<FJsonObject>& Changed,
		TWeakPtr<FESQLSession> Authority, FESQLCommand* ExtraWrites = nullptr, const FJsonObject* SqlAnswers = nullptr, FWorkerDispatch* Worker = nullptr, FNoteIndex* NoteIndex = nullptr, uint64 Entropy = 0)
	{
#if !UE_BUILD_SHIPPING
		if (VerifyImages() && !Worker)
		{
			// Run the plan on a complete private copy first. Both runs must agree, and the source must
			// stay as it is. A handler that keeps a pointer over a change would tell them apart.
			const FString Untouched = Json(State);
			TSharedPtr<FJsonObject> Copied;
			FESQLCommand Discarded;
			FNoteIndex Notes;
			if (NoteIndex) Notes = *NoteIndex;
			const auto Expected = EvaluateOnce(Request,Plan,Clone(State),Copied,Authority,ExtraWrites ? &Discarded : nullptr,SqlAnswers,nullptr,NoteIndex ? &Notes : nullptr,Entropy,State,true);
			auto Actual = EvaluateOnce(Request,Plan,Share(State),Changed,Authority,ExtraWrites,SqlAnswers,nullptr,NoteIndex,Entropy,State,true);
			auto Text = [](const FESGResult& R, const TSharedPtr<FJsonObject>& After)
			{
				FString Out = FString::Printf(TEXT("%d %s %d %s "),R.bAccepted,*R.Reason,R.Step,*R.Output);
				for (const auto& E : R.Events) Out += Json(*E->AsObject());
				return Out + (After ? Json(*After) : FString());
			};
			const FString A = Text(Expected,Copied), B = Text(Actual,Changed);
			if (!A.Equals(B,ESearchCase::CaseSensitive))
			{
				int32 At = 0;
				while (At < A.Len() && At < B.Len() && A[At] == B[At]) ++At;
				UE_LOG(LogExtendedSQLGameplay,Error,TEXT("Shared rows change the result of %s\n copy   ...%s\n shared ...%s"),*Json(Plan).Left(300),*A.Mid(FMath::Max(0,At-80),220),*B.Mid(FMath::Max(0,At-80),220));
			}
			if (!Untouched.Equals(Json(State),ESearchCase::CaseSensitive))
				UE_LOG(LogExtendedSQLGameplay,Error,TEXT("A gameplay handler changed a shared row in place while running %s"),*Json(Plan).Left(400));
			return Actual;
		}
#endif
		return EvaluateOnce(Request,Plan,Share(State),Changed,Authority,ExtraWrites,SqlAnswers,Worker,NoteIndex,Entropy,State);
	}

	FESGResult Evaluate(const FESGRequest& Request, const FJsonObject& Plan, TSharedRef<FJsonObject>& State)
	{
		TSharedPtr<FJsonObject> Changed;
		auto Result = EvaluateFor(Request,Plan,*State,Changed,{},nullptr,nullptr,nullptr,nullptr,FreshEntropy());
		if (Changed && !Request.bPreview) State = Changed.ToSharedRef();
		return Result;
	}

	// Enough to write every row of a full scope again.
	static constexpr int32 HostSteps = 1000000;
	void SetSessionLimits(FESQLLimits& Limits)
	{
		Limits.MaxRows = 8192;
		Limits.MaxReadSteps = 600000;
		Limits.MaxCommandSteps = HostSteps;
		// A statement holds up to 96 rows. A save writes the live values of all scopes in one command, five statements for each.
		Limits.MaxStatements = 256;
		// The steps bound a read. A short time as well would keep a slow machine out of a large scope for good.
		Limits.ReadTimeoutMs = 1000;
	}

	using FBindings = TMap<FString,FESQLValue>;
	static FBindings Keys(const FESGRequest& R)
	{
		return {{TEXT("scope"),FESQLValue::Text(R.Scope)}, {TEXT("issuer"),FESQLValue::Text(R.Issuer)},
			{TEXT("request"),FESQLValue::Text(R.Request)}};
	}

	// The projection updates numeric columns in place. These totals exclude
	// the mutable rules header and the rolling event window.
	struct FFrameFootprint
	{
		int64 SessionRevision = -1, ScopeRevision = -1;
		int64 Rows = 0, Bytes = 0, Largest = 0;
	};

	// One lane per open scope. The tip is the scope after every submitted write, so the plans of one
	// frame build on each other instead of racing for the same revision. The fence in SQL still
	// decides. If a write fails, every later one of its epoch fails with it and starts again.
	struct FLane
	{
		Storage::FScopePtr Tip;
		FFrameFootprint Footprint;
		// Pool frames that a worker settled in SQL after the tip. They join it when somebody needs the rows.
		TArray<TSharedPtr<const FESGResult>> Frames;
		uint32 Epoch = 0, Writes = 0;
		/** Operations and holds that need these rows. The last reference to an operation may end on the SQL worker. */
		std::atomic<int32> Busy = 0;
		int32 Held = 0;
		bool bLoading = false, bFolding = false;
		/** Somebody has used the rows since the last frames were taken in. Rows that nobody wants are given up. */
		bool bUsed = false;
		uint64 Used = 0;
		int64 Revision() const { return Tip ? Tip->Revision + Frames.Num() : -1; }
		void Forget() { Tip.Reset(); Frames.Reset(); Footprint = {}; ++Epoch; }
		/** The tip with every waiting frame, now and here. */
		const Storage::FScopePtr& Fold()
		{
			bUsed = true;
			if (Tip && Frames.Num())
			{
				Tip = Storage::ApplyFrames(*Tip,Frames);
				if (!Tip) ++Epoch;
			}
			Frames.Reset();
			return Tip;
		}
		/** Take in frames that a worker has folded meanwhile, if nothing else has replaced the rows. */
		void Adopt(const Storage::FRecall& From, const Storage::FScopePtr& Folded)
		{
			if (!Folded || !From.Tip || From.Tip != Tip || From.Frames.IsEmpty() || Frames.Num() < From.Frames.Num()) return;
			Tip = Folded;
			Frames.RemoveAt(0,From.Frames.Num());
		}
	};
	using FLanes = TMap<FString,TSharedPtr<FLane>>;
	static TMap<FESQLSession*,FLanes>& AllLanes()
	{
		static TMap<FESQLSession*,FLanes> Sessions;
		return Sessions;
	}
	static TSharedRef<FLane> LaneOf(FESQLSession& Db, const FString& Scope)
	{
		// A host keeps the scopes in use. The least used idle ones give their rows back.
		static constexpr int32 MaxLanes = 64;
		static uint64 Uses = 0;
		check(IsInGameThread());
		if (!AllLanes().Contains(&Db))
		{
			AllLanes().Add(&Db);
			Db.OnClosed().AddLambda([Key=&Db]() { AllLanes().Remove(Key); });
		}
		auto& Lanes = AllLanes().FindChecked(&Db);
		if (!Lanes.Contains(Scope) && Lanes.Num() >= MaxLanes)
		{
			const FString* Oldest = nullptr;
			for (const auto& Pair : Lanes)
				if (!Pair.Value->Busy && (!Oldest || Pair.Value->Used < Lanes[*Oldest]->Used)) Oldest = &Pair.Key;
			if (Oldest) Lanes.Remove(FString(*Oldest));
		}
		auto& Lane = Lanes.FindOrAdd(Scope);
		if (!Lane) Lane = MakeShared<FLane>();
		Lane->Used = ++Uses;
		return Lane.ToSharedRef();
	}

	static FLane* FindLane(FESQLSession& Db, const FString& Scope)
	{
		const auto* Lanes = AllLanes().Find(&Db);
		const auto* Lane = Lanes ? Lanes->Find(Scope) : nullptr;
		return Lane ? Lane->Get() : nullptr;
	}

	Storage::FScopePtr Storage::FRecall::At(int64 Revision) const
	{
		if (!Tip || Tip->Revision + Frames.Num() != Revision) return nullptr;
		return Frames.IsEmpty() ? Tip : ApplyFrames(*Tip,Frames);
	}
	Storage::FRecall Storage::Recall(FESQLSession& Db, const FString& Scope)
	{
		auto* Lane = FindLane(Db,Scope);
		if (!Lane || !Lane->Tip) return {};
		Lane->bUsed = true;
		return {Lane->Tip,Lane->Frames};
	}
	void Storage::Adopt(FESQLSession& Db, const FString& Scope, const FRecall& From, const FScopePtr& Folded)
	{
		if (auto* Lane = FindLane(Db,Scope)) Lane->Adopt(From,Folded);
	}
	Storage::FMark Storage::Mark(FESQLSession& Db, const FString& Scope)
	{
		auto* Lane = FindLane(Db,Scope);
		if (!Lane) return {};
		const auto Tip = Lane->Fold();
		return {Tip,Lane->Epoch};
	}
	void Storage::Restore(FESQLSession& Db, const FString& Scope, const FMark& To, bool bSent)
	{
		auto* Lane = FindLane(Db,Scope);
		if (!Lane || Lane->Epoch != To.Epoch) return;
		if (bSent) Lane->Forget();
		Lane->Tip = To.Tip;
		Lane->Frames.Reset();
	}

	void Storage::Fetch(TSharedRef<FESQLSession> Session, const FString& Scope, TFunction<void(FScopePtr, EESQLStatus)> Reply)
	{
		check(IsInGameThread());
		if (!Session->IsOpen()) return Reply({},EESQLStatus::Closed);
		// The rows in memory hold every write that is in the queue before this read. The worker takes the frames in, so
		// that costs nothing here.
		struct FFound { int64 Revision = -1; FScopePtr Scope; };
		auto Found = MakeShared<FFound>();
		const auto Known = Recall(*Session,Scope);
		const auto Lane = LaneOf(*Session,Scope);
		FESQLStatement Head;
		Head.Sql = SnapshotSql(false,false);
		Head.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
		const TWeakPtr<FESQLSession> Weak = Session;
		Session->ReadProjected(MoveTemp(Head),[Found,Known](const FESQLResult& Data)
		{
			if (Data.Rows.IsEmpty()) return;
			Found->Revision = Data.Rows[0][5].IntegerValue;
			Found->Scope = Known.At(Found->Revision);
		},[Weak,Scope,Found,Known,Lane,Reply=MoveTemp(Reply)](FESQLResult Result) mutable
		{
			const auto Db = Weak.Pin();
			if (!Result.IsSuccess() || !Db || !Db->IsOpen()) return Reply({},Result.IsSuccess() ? EESQLStatus::Closed : Result.Status);
			if (Found->Revision < 0) return Reply(MakeShared<FScope>(),EESQLStatus::Completed);
			if (Found->Scope)
			{
				Lane->Adopt(Known,Found->Scope);
				return Reply(Found->Scope,EESQLStatus::Completed);
			}
			FESQLStatement All;
			All.Sql = SnapshotSql(false);
			All.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
			auto Rows = MakeShared<FScopePtr>();
			const uint32 Before = Lane->Writes;
			Db->ReadProjected(MoveTemp(All),[Rows](const FESQLResult& Data) { *Rows = DecodeScope(Data); },
				[Rows,Lane,Before,Reply=MoveTemp(Reply)](FESQLResult Data)
			{
				// Nothing was written since this read began, so the next one finds the rows in memory.
				if (Data.IsSuccess() && *Rows && !Lane->Tip && Lane->Writes == Before && (*Rows)->Revision) Lane->Tip = *Rows;
				Reply(Data.IsSuccess() ? *Rows : nullptr,!Data.IsSuccess() ? Data.Status : *Rows ? EESQLStatus::Completed : EESQLStatus::Damaged);
			});
		});
	}

	struct FFrameDraft;
	class FOperation : public TSharedFromThis<FOperation>
	{
	public:
		// A plan that keeps losing its revision has a foreign writer. The caller retries later.
		static constexpr int32 MaxAttempts = 8;

		TWeakPtr<FESQLSession> Database;
		TSharedPtr<FLane> Lane;
		FESGRequest R;
#if !UE_BUILD_SHIPPING
		EFGameplayTrace::FContinuation Inspection;
#endif
		TFunction<void(FESGResult)> Reply;
		TSharedPtr<FJsonObject> Input;
		FString Canonical;
		FNoteIndex Notes;
		int32 Attempts = 0;
		int32 Projections = 0;
		int32 PageSize = 0;
		int32 ReadRetries = 0;
		FESGCost Cost;
		/** The same for every attempt of this request, so a retry repeats its draws. */
		const uint64 Entropy = FreshEntropy();
		FString PendingRefusal, Damage;
		int64 RefusedAt = -1;
		/** Clock of the scope when this request first met it. */
		int64 Met = -1;
		int32 RefusedStep = 0;
		double Started = 0;
		/** The session is taking a write. An answer in this moment refuses it as a whole. */
		bool bSending = false;
		/** Part of a save or a close. What does not fit now has no later chance. */
		bool bLastChance = false;
		~FOperation() { if (Lane) --Lane->Busy; }
		// Match FTCHARToUTF8(*Text).Length(), including its first-NUL boundary,
		// without allocating a converted buffer before the SQL bind.
		static int32 Utf8Bytes(const FString& Text)
		{
			return FPlatformString::ConvertedLength<UTF8CHAR>(*Text,FCString::Strlen(*Text));
		}
		void Measure(const FESQLCommand& Batch)
		{
			Cost.Statements += Batch.Statements.Num();
			for (const auto& Statement : Batch.Statements)
				for (const auto& Pair : Statement.Parameters)
				{
					const auto& Value=Pair.Value;
					switch (Value.Type)
					{
					case EESQLType::Text: Cost.BoundBytes+=Utf8Bytes(Value.TextValue); break;
					case EESQLType::Blob: Cost.BoundBytes+=Value.BlobValue.Num(); break;
					case EESQLType::Null: break;
					default: Cost.BoundBytes+=8; break;
					}
				}
		}
		void Capacity(const FString& Reason)
		{
			if (PageSize <= 1)
			{
				const auto Db = Database.Pin();
				if (Db && Reason == TEXT("plan_too_large") && !Steps(Db->GetLimits()) && Db->GetLimits().MaxCommandSteps < HostSteps)
					UE_LOG(LogExtendedSQLGameplay,Warning,TEXT("A plan of the host for %s does not fit into one commit. The profile allows %d steps and %d statements. ESG::SetSessionLimits has more room."),
						*R.Scope,Db->GetLimits().MaxCommandSteps,Db->GetLimits().MaxStatements);
				return Stop(Reason);
			}
			// Re-read after rollback. The full input remains the receipt identity, including
			// the part that will be submitted separately with a new cursor and request ID.
			++Cost.Reductions;
			PageSize /= 2;
			Load();
		}
		void Finish(FESGResult Result)
		{
			if (R.Disclose && !R.Disclose())
			{
				Result.Output.Reset();
				Result.Events.Reset();
				Result.Trace.Reset();
				Result.Changes.Reset();
				Result.Step = 0;
				Result.Where.Reset();
				Result.Reason = TEXT("private");
			}
			else if (R.bTrace)
			{
				Cost.ElapsedMs = (FPlatformTime::Seconds()-Started)*1000.;
				Result.Cost = Cost;
			}
#if !UE_BUILD_SHIPPING
			// Record only the final, disclosure-filtered reply. Internal retries and rolled-back plans
			// must never look like awarded items. A save started in the callback inherits this chain.
			EFGameplayTrace::FScope Scope(Inspection);
			if (Inspection.Id && EFGameplayTrace::IsEnabled()) InspectionResult(Inspection, R, Result);
#endif
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
			NotifyCommit(Database, R, Result);
#endif
			Reply(MoveTemp(Result));
		}
		void Stop(FString Reason)
		{
			FESGResult Result;
			Result.Reason = MoveTemp(Reason);
			Finish(MoveTemp(Result));
		}
		void Begin()
		{
			Cost.bProjected = false;
			if (!Input && !Decode(R.Input, Input)) return Stop(TEXT("invalid_request"));
			Canonical = LexToString(R.ExpectedRevision) + TEXT("/") + Json(*Input);
			if (!R.Resolve && Str(*Input,TEXT("do")) == TEXT("rule_page"))
			{
				const auto& Units = Arr(*Input,TEXT("units"));
				if (Units.Num() > 256) return Stop(TEXT("invalid_page"));
				for (const auto& Unit : Units)
					if (!Unit || Unit->Type != EJson::Object || !Unit->AsObject()->HasField(TEXT("do")))
						return Stop(TEXT("invalid_page"));
				PageSize = Units.Num();
			}
			Load();
		}
		/** What this commit may take. A guest, a pool frame and work that can be divided keep to an ordinary share, so the
		 * queue never waits long for one of them. Zero stands for the limit of the session. */
		int32 Steps(const FESQLLimits& Limits, bool bProjecting = false) const
		{
			// A project that has set less keeps one limit for all of its plans.
			const int32 Share = Limits.MaxCommandSteps < HostSteps ? Limits.MaxCommandSteps : PlanSteps;
			return R.Resolve || R.bDivisible || PageSize > 1 || bProjecting || Cost.bProjected ? Share : 0;
		}
		bool TryFrame(TSharedRef<FESQLSession> Session);
		bool TryAdvance(TSharedRef<FESQLSession> Session);
		void ReadProjection(TSharedRef<FESQLSession> Session, FESQLStatement Query,
			TSharedRef<FFrameDraft> Draft, TFunction<void(const FESQLResult&)> Prepare, bool (FOperation::*Again)(TSharedRef<FESQLSession>));

		/** Look for the first answer and the current revision. The rows come along only while no
		 * earlier plan holds them. Checking and attaching them happens on the SQL worker. */
		void Load(bool bRows = false)
		{
			auto Db = Database.Pin();
			if (!Db) return Stop(TEXT("closed"));
			FESQLStatement Q;
			Q.Parameters = Keys(R);
			if (R.bReceiptOnly)
			{
				// Keep the receipt layout used by Prepare, without loading scope state.
				Q.Sql = TEXT("SELECT 0 AS kind,input,0 AS family,0 AS entity,outcome FROM rule_receipt WHERE scope=:scope AND issuer=:issuer AND request=:request");
				Db->Read(MoveTemp(Q), [Self=AsShared()](FESQLResult Res) { Self->Prepare(MoveTemp(Res),{},false); });
				return;
			}
			bRows |= !Lane->Tip && !Lane->bLoading;
			Q.Sql = Storage::SnapshotSql(true,bRows);
			Notes.Include(Q);
			if (!bRows)
			{
				Db->Read(MoveTemp(Q), [Self=AsShared()](FESQLResult Res) { Self->Prepare(MoveTemp(Res),{},false); });
				return;
			}
			Lane->bLoading = true;
			// A projected read delivers no rows. Keep the few that Prepare needs beside the scope.
			struct FLoaded { Storage::FScopePtr Scope; TArray<TArray<FESQLValue>> Head; FString Problem; };
			auto Loaded = MakeShared<FLoaded>();
			Db->ReadProjected(MoveTemp(Q), [Loaded](const FESQLResult& Res)
			{
				for (const auto& Row : Res.Rows)
					if (Row.Num() == 10 && (Row[0].IntegerValue <= 1 || Row[0].IntegerValue == 6)) Loaded->Head.Add(Row);
				if (Loaded->Head.IsEmpty() || Loaded->Head[0][0].IntegerValue != 0) Loaded->Scope = Storage::DecodeScope(Res,&Loaded->Problem);
			}, [Self=AsShared(),Loaded](FESQLResult Res)
			{
				Res.Rows = MoveTemp(Loaded->Head);
				Self->Damage = MoveTemp(Loaded->Problem);
				Self->Prepare(MoveTemp(Res),Loaded->Scope,true);
			});
		}
		void Prepare(FESQLResult Res, Storage::FScopePtr Loaded, bool bRows)
		{
			if (bRows) Lane->bLoading = false;
			++Cost.Reads;
			Cost.ReadSteps += Res.Steps;
			if (Res.Status == EESQLStatus::TimedOut)
			{
				if (ReadRetries++ < 2) return Load(bRows);
				return Stop(TEXT("read_timeout"));
			}
			if (Res.Status == EESQLStatus::TooLarge || Res.Status == EESQLStatus::TooManyRows) return Stop(TEXT("scope_too_large"));
			if (!Res.IsSuccess()) return Stop(Res.Status == EESQLStatus::Busy ? TEXT("busy") : TEXT("read_failed"));
			auto Db = Database.Pin();
			if (!Db || !Db->IsOpen()) return Stop(TEXT("closed"));
			FESGResult Result;
			if (!Res.Rows.IsEmpty() && Res.Rows[0][0].IntegerValue == 0)
			{
				const auto& Row = Res.Rows[0];
				if (Res.Rows.Num()!=1 || !Row[1].TextValue.Equals(Canonical, ESearchCase::CaseSensitive)) return Stop(TEXT("request_conflict"));
				TSharedPtr<FJsonObject> Data;
				if (!Decode(Row[4].TextValue,Data) || !Data->HasTypedField<EJson::Boolean>(TEXT("accepted"))) return Stop(TEXT("outcome_unknown"));
				Result.bAccepted = Bool(*Data, TEXT("accepted"));
				Result.bReplay = Result.bTerminal = true;
				Result.Reason = Str(*Data, TEXT("reason"));
				Result.Output = Str(*Data, TEXT("output"));
				Result.Step = Int(*Data, TEXT("step"));
				Result.Revision = Int(*Data, TEXT("revision"));
				return Finish(MoveTemp(Result));
			}
			if (R.bReceiptOnly) return Stop(TEXT("outcome_unknown"));
			if (!Notes.Capture(Res)) return Stop(TEXT("incompatible_state"));
			int64 Stored = 0;
			for (const auto& Row : Res.Rows) if (Row[0].IntegerValue == 1) Stored = Row[5].IntegerValue;
			if (bRows)
			{
				if (!Loaded)
				{
					UE_LOG(LogExtendedSQLGameplay,Error,TEXT("The gameplay scope %s cannot be read. The first bad record is %s."),*R.Scope,*Damage);
					FESGResult Failure;
					Failure.Reason = TEXT("incompatible_state");
					Failure.Where = Damage;
					return Finish(MoveTemp(Failure));
				}
				if (Lane->Revision() < Loaded->Revision)
				{
					Lane->Forget();
					Lane->Tip = Loaded;
				}
			}
			// The tip may be ahead of this read by writes that were queued before it returned.
			else if (Lane->Revision() < Stored || !Lane->Tip) return Load(true);
			if (Met < 0) Met = Lane->Tip->Clock;
			// Never read a changing project value to replay an earlier answer. If the
			// named write rolled back, retain its denial at the same scope revision.
			if (Input->HasField(TEXT("sql_reads")) && RefusedAt!=Lane->Revision())
			{
				Named::Sample(Db.ToSharedRef(),R,*Input,[Self=AsShared()](Named::FAnswers Answers) mutable
				{
					Self->Settle(MoveTemp(Answers));
				});
				return;
			}
			Settle({});
		}
		void Settle(Named::FAnswers Answers)
		{
			Cost.Reads += Answers.Reads;
			Cost.ReadSteps += Answers.Steps;
			if (Answers.bTransient) return Stop(Answers.Failure);
			auto Db = Database.Pin();
			if (!Db || !Db->IsOpen()) return Stop(TEXT("closed"));
			if (!Catch()) return Load(true);
			const auto Before = Lane->Tip;
			FESGResult Result;
			FESQLCommand ExtraWrites;
			TSharedPtr<FJsonObject> Changed;
			const int64 Revision = Before->Revision, Stamp = Before->Clock;
			// A plan that arrived later may have been settled first. That does not make this one stale.
			if (R.Now < Stamp && R.Now >= Met) R.Now = Stamp;
			if (RefusedAt==Revision) { Result.Reason = PendingRefusal; Result.Step = RefusedStep; }
			else if (!Answers.Failure.IsEmpty()) Result.Reason = Answers.Failure;
			else if (R.ExpectedRevision >= 0 && R.ExpectedRevision != Revision) Result.Reason = TEXT("stale_revision");
			else if (R.Now < Stamp) Result.Reason = TEXT("stale_clock");
			// The pages of rule_open settle first. Nothing is stored, so the same request can come again.
			else if (!Opening::IsReady(*Before->Root) && (R.Resolve || !Opening::RunsWhileOpening(Str(*Input,TEXT("do"))))) return Stop(TEXT("world_not_ready"));
			else
			{
				auto Plan = R.Resolve ? R.Resolve(*Input, *Before->Root) : Input;
				if (PageSize > 0 && PageSize < Arr(*Input,TEXT("units")).Num())
				{
					Plan = Clone(*Input);
					auto Units = Arr(*Plan,TEXT("units"));
					Units.SetNum(PageSize);
					Plan->SetArrayField(TEXT("units"),MoveTemp(Units));
				}
				if (!Plan) Result.Reason = TEXT("denied");
				else
				{
					// Even a preview goes through SQLite, exercising constraints, cost and the revision fence.
					Answers.Values.SetStringField(TEXT("@issuer"),R.Issuer);
					Result = EvaluateFor(R, *Plan, *Before->Root, Changed, Database, &ExtraWrites, &Answers.Values, nullptr, &Notes, Entropy);
				}
			}
			// A provisional attempt only discovers keys. Even its refusal must
			// be recomputed with the original occurrence receipts in the snapshot.
			if (Notes.bProbe) return Load();
			// The first units of a page may still find room.
			if (Result.Reason == TEXT("reader_behind") || (PageSize && IsNotNow(Result.Reason,false))) return Capacity(Result.Reason);
			// Nothing is decided and nothing is stored. The same request may come again.
			if (Result.Reason == TEXT("alarm_first") || Result.Reason == TEXT("not_decided")) return Stop(Result.Reason);
			if (R.bTransient && !Result.bAccepted)
			{
				Result.Revision = Revision;
				Result.bTerminal = true;
				return Finish(MoveTemp(Result));
			}
			FESQLCommand Batch;
			Batch.Statements = MoveTemp(Answers.Guards);
			Storage::FScopePtr After;
			const FString Error = WriteScope(*Before,Changed,Result,Batch,ExtraWrites,Db->GetLimits(),After);
			if (Error==TEXT("plan_too_large") || Error==TEXT("scope_too_large")) return Capacity(Error);
			if (!Error.IsEmpty()) return Stop(Error);
			if (R.bTransient && Batch.Statements.Num() == 1 && Result.Events.IsEmpty())
			{
				// Only the fence is left. Nothing was due.
				Result.bIdle = true;
				Result.Revision = Revision;
				Result.bTerminal = true;
				return Finish(MoveTemp(Result));
			}
			Commit(MoveTemp(Batch), MoveTemp(Result), Before, After);
		}

		/** Bring the tip up to the frames that a worker settled without it. */
		bool Catch()
		{
			return Lane->Fold().IsValid();
		}

		FString WriteScope(const Storage::FScope& Before, const TSharedPtr<FJsonObject>& Changed, FESGResult& Result, FESQLCommand& Batch,
			FESQLCommand& ExtraWrites, const FESQLLimits& Limits, Storage::FScopePtr& After)
		{
			Result.Revision = Before.Revision + int64(Result.bAccepted);
			Batch.bPreview = R.bPreview;
			Batch.bFullSync = !R.bPreview;
			Batch.DebugName = TEXT("gameplay_plan");
			Fence(Batch, Result, Limits, Before.Revision, Before.Clock);
			if (Result.bAccepted)
			{
				// A full scope keeps some room, or nobody could open or clean it.
				const bool bMakesRoom = Input && !R.Resolve && Opening::MakesRoom(*Input);
				FESQLLimits Room = Limits;
				if (!bLastChance && !bMakesRoom)
				{
					Room.MaxRows -= FMath::Min(16,Limits.MaxRows / 64);
					Room.MaxResultBytes -= FMath::Min(65536,Limits.MaxResultBytes / 64);
					// As long as the history is not complete, every event is a new row. An opening that took these places as well
					// would leave a world in which nothing can happen any more.
					if (Input && Str(*Input,TEXT("do")) == TEXT("rule_open"))
					{
						const auto* Rules = Obj(*Changed,TEXT("rules"));
						const auto* History = Rules ? Obj(*Rules,TEXT("history")) : nullptr;
						Room.MaxRows -= FMath::Max(0,FMath::Min(512,Limits.MaxRows / 2) - (History ? History->Values.Num() : 0));
					}
				}
				FString Problem = Storage::Difference(Before,R.Scope,Changed.ToSharedRef(),R.Now,Room,Batch,After);
				if (bMakesRoom && Problem == TEXT("scope_too_large") && ShortenHistory(*Changed)) Problem = Storage::Difference(Before,R.Scope,Changed.ToSharedRef(),R.Now,Room,Batch,After);
				if (!Problem.IsEmpty()) return Problem;
				if (!Notes.Append(R.Scope,Before.Revision + 1,Batch,Limits)) return TEXT("plan_too_large");
				for (auto& Step : ExtraWrites.Statements)
				{
					if (!Step.BeginCommandBudget && !Step.Guard && !Step.RefusalReason.StartsWith(TEXT("project_refusal/"))) Step.BeginCommandBudget = Limits.MaxCommandSteps;
					Batch.Statements.Add(MoveTemp(Step));
				}
			}
			if (Batch.Statements.Num()+int32(!R.bTransient) > Limits.MaxStatements) return TEXT("plan_too_large");
			if (!R.bTransient && !Receipt(Batch, Result, Limits)) return TEXT("receipt_too_large");
			return {};
		}

		void AddOne(FESQLCommand& Batch, const TCHAR* Sql, FBindings Args, int64 Count = 1)
		{
			auto& S = Batch.Statements.AddDefaulted_GetRef();
			S.Sql = Sql;
			S.Parameters = MoveTemp(Args);
			S.Parameters.Add(TEXT("scope"), FESQLValue::Text(R.Scope));
			S.ExpectedChanges = Count;
			S.RefusalReason = TEXT("revision_conflict");
		}

		void Fence(FESQLCommand& Batch, const FESGResult& Result, const FESQLLimits& Limits, int64 Revision, int64 Stamp)
		{
			AddOne(Batch,TEXT("INSERT INTO rule_scope(scope,revision,clock_ms) SELECT :scope,:next,:clock WHERE :previous=0 OR EXISTS(SELECT 1 FROM rule_scope WHERE scope=:scope) ")
				TEXT("ON CONFLICT(scope) DO UPDATE SET revision=excluded.revision,clock_ms=excluded.clock_ms WHERE revision=:previous"),
				{{TEXT("next"),FESQLValue::Integer(Result.Revision)}, {TEXT("clock"),FESQLValue::Integer(Result.bAccepted ? R.Now : Stamp)},
				 {TEXT("previous"),FESQLValue::Integer(Revision)}});
			Batch.Statements.Last().BeginCommandBudget = Limits.MaxCommandSteps;
		}

		bool Receipt(FESQLCommand& Batch, const FESGResult& Result, const FESQLLimits& Limits)
		{
			FJsonObject Outcome;
			Outcome.SetBoolField(TEXT("accepted"), Result.bAccepted);
			Outcome.SetStringField(TEXT("reason"), Result.Reason);
			Outcome.SetNumberField(TEXT("step"), Result.Step);
			Outcome.SetNumberField(TEXT("revision"), Result.Revision);
			Outcome.SetStringField(TEXT("output"), Result.Output);
			auto Values = Keys(R);
			Values.Add(TEXT("input"), FESQLValue::Text(Canonical));
			const FString Stored = Json(Outcome);
			const int32 Size = Utf8Bytes(Stored), InputSize = Utf8Bytes(Canonical);
			if (Size > Limits.MaxValueBytes || InputSize > Limits.MaxValueBytes || 29LL + FMath::Max(Size,1) + FMath::Max(InputSize,1) > Limits.MaxResultBytes)
				return false;
			Values.Add(TEXT("outcome"), FESQLValue::Text(Stored));
			AddOne(Batch,TEXT("INSERT INTO rule_receipt(scope,issuer,request,input,outcome) VALUES(:scope,:issuer,:request,:input,:outcome) ON CONFLICT DO NOTHING"), MoveTemp(Values));
			Batch.Statements.Last().BeginCommandBudget = Limits.MaxCommandSteps;
			return true;
		}

		TSharedPtr<const FESGResult> TrackWrite(const FESGResult& Result, const Storage::FScopePtr& After)
		{
			++Lane->Writes;
			if (After) { Lane->Tip = After; Lane->Frames.Reset(); }
			// A settled pool frame knows its events. Without the rows it needs none.
			else if (Lane->Tip) return Lane->Frames.Add_GetRef(MakeShared<FESGResult>(Result));
			return {};
		}

		void FinishWrite(FESGResult Result, FESQLResult Done, bool bMoves)
		{
			Cost.WriteSteps += Done.Steps;
			if (Done.Status == EESQLStatus::Refused && Done.Message == TEXT("revision_conflict") && ++Attempts <= MaxAttempts)
			{
				if (Cost.bProjected && Projections < 4)
				{
					const auto Session = Database.Pin();
					Cost.bProjected = false;
					if (Session && Session->IsOpen() && (TryFrame(Session.ToSharedRef()) || TryAdvance(Session.ToSharedRef()))) return;
				}
				return Begin();
			}
			if (Done.Status == EESQLStatus::Refused && Done.Message.StartsWith(TEXT("project_refusal/")) &&
				Result.bAccepted && ++Attempts <= MaxAttempts)
			{
				const auto Refusal = Done.Message.RightChop(FCString::Strlen(TEXT("project_refusal/")));
				FString Step;
				if (!Refusal.Split(TEXT("/"),&Step,&PendingRefusal)) return Stop(TEXT("write_failed"));
				RefusedStep = FCString::Atoi(*Step);
				RefusedAt = Result.Revision - 1;
				return Load();
			}
			if (Done.IsBudgetRefusal() || Done.Status == EESQLStatus::TooLarge)
			{
				if (Cost.bProjected) return Begin();
				return Capacity(TEXT("plan_too_large"));
			}
			if (!Done.IsSuccess()) return Stop(Done.Status == EESQLStatus::OutcomeUnknown ? TEXT("outcome_unknown") :
				Done.Status == EESQLStatus::Busy || Done.Status == EESQLStatus::Refused ? TEXT("busy") : TEXT("write_failed"));
			Result.bTerminal = !R.bPreview;
			if (R.bPreview && !R.bExplain) Result.Events.Reset();
#if !UE_BUILD_SHIPPING
			if (VerifyImages() && bMoves) VerifyTip();
#endif
			Finish(MoveTemp(Result));
		}

		/** Before is the scope that this decision used. After, when set, is the scope that it creates. */
		void Commit(FESQLCommand Batch, FESGResult Result, Storage::FScopePtr Before, Storage::FScopePtr After)
		{
			auto Db = Database.Pin();
			if (!Db || !Db->IsOpen()) return Stop(TEXT("closed"));
			// The project supplies the host simulation clock. Local plans and controller
			// intents use the same high-water mark, including after a managed-world reopen.
			if (!R.bPreview && Result.bAccepted && R.Now > Db->GetWorldTimeUs() / 1000 &&
				!Db->SetWorldTimeUs(R.Now * 1000)) return Stop(TEXT("clock_unavailable"));
			if (R.bTrace && !Cost.bProjected) Measure(Batch);
			const bool bMoves = Result.bAccepted && !R.bPreview;
			auto Frame = bMoves ? TrackWrite(Result,After) : nullptr;
			Batch.MaxSteps = Steps(Db->GetLimits());
			bSending = true;
			Db->Write(MoveTemp(Batch), [Self=AsShared(), Result=MoveTemp(Result), Before=MoveTemp(Before), After=MoveTemp(After),
				Frame=MoveTemp(Frame), bMoves, Epoch=Lane->Epoch](FESQLResult Done) mutable
			{
				auto& Lane = *Self->Lane;
				if (!Done.IsSuccess() && Self->bSending)
				{
					// The session took nothing. Earlier writes of this scope are still on their way and stay the tip.
					if (bMoves && Lane.Epoch == Epoch && After && Lane.Tip == After) Lane.Tip = Before;
					else if (Frame && Lane.Epoch == Epoch && Lane.Frames.Num() && Lane.Frames.Last() == Frame) Lane.Frames.Pop();
				}
				else if (!Done.IsSuccess() && Lane.Epoch == Epoch && (bMoves || Done.Message == TEXT("revision_conflict")))
				{
					// A rolled back write leaves the rows that this decision started from. After a lost
					// fence or an uncertain result read them again.
					const bool bKnown = Before && Done.Message != TEXT("revision_conflict") && (Done.Status == EESQLStatus::Refused ||
						Done.Status == EESQLStatus::Constraint || Done.Status == EESQLStatus::Busy || Done.Status == EESQLStatus::TooLarge || Done.IsBudgetRefusal());
					Lane.Forget();
					if (bKnown) Lane.Tip = Before;
				}
				Self->FinishWrite(MoveTemp(Result), MoveTemp(Done), bMoves);
			});
			bSending = false;
			Trim();
		}

		/** Many frames in a row leave a tail behind the rows. A worker takes it in, or it goes with rows that nobody uses. */
		void Trim()
		{
			static constexpr int32 MaxTail = 32;
			const auto Db = Database.Pin();
			if (Lane->Frames.Num() < MaxTail || Lane->bFolding || !Db || !Db->IsOpen()) return;
			if (!Lane->Held && !Lane->bUsed) { Lane->Tip.Reset(); Lane->Frames.Reset(); return; }
			Lane->bFolding = true;
			Storage::Fetch(Db.ToSharedRef(),R.Scope,[Lane=Lane](Storage::FScopePtr,EESQLStatus) { Lane->bFolding = Lane->bUsed = false; });
		}

#if !UE_BUILD_SHIPPING
		/** Compare the rows in memory with a complete read of the same revision. */
		void VerifyTip()
		{
			auto Db = Database.Pin();
			if (!Db || !Db->IsOpen() || !Catch()) return;
			FESQLStatement Q;
			Q.Sql = Storage::SnapshotSql(false);
			Q.Parameters.Add(TEXT("scope"),FESQLValue::Text(R.Scope));
			Db->Read(MoveTemp(Q),[Tip=Lane->Tip,Name=R.Scope](FESQLResult Res)
			{
				if (!Res.IsSuccess()) return;
				const auto Stored = Storage::DecodeScope(Res);
				if (!Stored) { UE_LOG(LogExtendedSQLGameplay,Error,TEXT("The stored scope %s cannot be read back"),*Name); return; }
				if (Stored->Revision != Tip->Revision) return;
				const FString A = Json(*Tip->Root), B = Json(*Stored->Root);
				if (!A.Equals(B,ESearchCase::CaseSensitive) || Tip->Rows != Stored->Rows || Tip->Bytes != Stored->Bytes || Tip->Clock != Stored->Clock || Tip->Layout != Stored->Layout)
				{
					int32 At = 0;
					while (At < A.Len() && At < B.Len() && A[At] == B[At]) ++At;
					UE_LOG(LogExtendedSQLGameplay,Error,TEXT("Scope %s differs from its rows at revision %lld. Rows %d and %d, bytes %lld and %lld, memory ...%s stored ...%s"),
						*Name,Stored->Revision,Tip->Rows,Stored->Rows,Tip->Bytes,Stored->Bytes,*A.Mid(FMath::Max(0,At-60),160),*B.Mid(FMath::Max(0,At-60),160));
				}
			});
		}
#endif
	};

#include "ESGFrame.inl"

	Storage::FScopePtr Storage::Latest(FESQLSession& Db, const FString& Scope)
	{
		auto* Lane = FindLane(Db,Scope);
		return Lane ? Lane->Fold() : nullptr;
	}

	TSharedPtr<void> Storage::Hold(TSharedRef<FESQLSession> Session, const FString& Scope)
	{
		struct FHold
		{
			TSharedRef<FLane> Lane;
			explicit FHold(TSharedRef<FLane> In) : Lane(In) { ++Lane->Busy; ++Lane->Held; }
			~FHold() { --Lane->Busy; --Lane->Held; }
		};
		if (!Session->IsOpen()) return nullptr;
		auto Out = MakeShared<FHold>(LaneOf(*Session,Scope));
		if (!Out->Lane->Tip)
		{
			// A plan that changes nothing writes nothing. It leaves the rows behind.
			FESGRequest Look;
			Look.Scope = Scope;
			Look.Issuer = Look.Request = TEXT("hold");
			Look.Input = TEXT(R"({"do":"rule_readers"})");
			Look.bTransient = true;
			Submit(Session,MoveTemp(Look),[](FESGResult) {});
		}
		return Out;
	}

	bool Storage::AppendPlan(TSharedRef<FESQLSession> Session, FESGRequest Request, FESQLCommand& Command, FString& Refusal)
	{
		auto Op = MakeShared<FOperation>();
		Op->Database = Session;
		Op->R = MoveTemp(Request);
		Op->R.bTransient = Op->bLastChance = true;
		Op->Lane = LaneOf(*Session,Op->R.Scope);
		++Op->Lane->Busy;
		TSharedPtr<FJsonObject> Plan;
		if (!Decode(Op->R.Input,Plan)) { Refusal = TEXT("invalid_request"); return false; }
		if (!Op->Catch()) { Refusal = TEXT("not_loaded"); return false; }
		const auto Before = Op->Lane->Tip;
		Op->R.Now = FMath::Max(Op->R.Now,Before->Clock);
		TSharedPtr<FJsonObject> Changed;
		FESQLCommand Extra, Batch;
		FScopePtr After;
		auto Result = EvaluateFor(Op->R,*Plan,*Before->Root,Changed,Session,&Extra,nullptr,nullptr,nullptr,Op->Entropy);
		Refusal = Result.bAccepted ? Op->WriteScope(*Before,Changed,Result,Batch,Extra,Session->GetLimits(),After) : Result.Reason;
		if (Refusal.IsEmpty() && Command.Statements.Num() + Batch.Statements.Num() > Session->GetLimits().MaxStatements) Refusal = TEXT("plan_too_large");
		if (!Refusal.IsEmpty()) return false;
		Command.Statements.Append(MoveTemp(Batch.Statements));
		Command.bFullSync = true;
		// If the command fails after all, the next plan notices it at its fence and reads again.
		++Op->Lane->Writes;
		if (After) Op->Lane->Tip = After;
		else Op->Lane->Forget();
		return true;
	}

	void ForgetReceipts(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& Issuer, int64 ThroughRevision,
		int32 Limit, TFunction<void(FESQLResult)> Reply)
	{
		check(IsInGameThread());
		if (!Id(Scope) || (!Id(Issuer) && Issuer != Occurrences) || ThroughRevision < 0 || Limit < 1 || Limit > 1000)
			return Reply(FESQLResult::Error(EESQLStatus::InvalidArgument,TEXT("A scope, an issuer, a revision and 1 to 1000 answers are required.")));
		FESQLCommand Work;
		Work.DebugName = TEXT("gameplay_forget_receipts");
		auto& S = Work.Statements.AddDefaulted_GetRef();
		S.Sql = TEXT("DELETE FROM rule_receipt WHERE scope=:scope AND issuer=:issuer AND request IN (SELECT request FROM rule_receipt ")
			TEXT("WHERE scope=:scope AND issuer=:issuer AND coalesce(json_extract(outcome,'$.revision'),0)<=:through LIMIT :many)");
		S.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
		S.Parameters.Add(TEXT("issuer"),FESQLValue::Text(Issuer));
		S.Parameters.Add(TEXT("through"),FESQLValue::Integer(ThroughRevision));
		S.Parameters.Add(TEXT("many"),FESQLValue::Integer(Limit));
		Session->Write(MoveTemp(Work),MoveTemp(Reply));
	}

	void Submit(TSharedRef<FESQLSession> Session, FESGRequest Request, TFunction<void(FESGResult)> Reply)
	{
		check(IsInGameThread());
		auto Op = MakeShared<FOperation>();
		Op->Database = Session;
		Op->R = MoveTemp(Request);
		Op->Reply = MoveTemp(Reply);
		const auto& R = Op->R;
#if !UE_BUILD_SHIPPING
		if (!R.TraceContext.IsStale())
		{
			Op->Inspection = EFGameplayTrace::Capture(R.TraceContext.Get());
			if (Op->Inspection.Id)
				Op->Inspection.Emit(TEXT("SQL.Request"), EEFTraceOutcome::Info,
					R.bPreview ? TEXT("Preview") : R.bReceiptOnly ? TEXT("Receipt lookup") : TEXT("Submit plan"), R.TraceContext.Get());
		}
#endif
		if (R.bTrace) Op->Started = FPlatformTime::Seconds();
		if (!Id(R.Scope) || !Id(R.Issuer) || R.Request.IsEmpty() || R.Request.Len() > 128 ||
			R.Request.Len() != FCString::Strlen(*R.Request) || R.Now < 0 || R.Now > 9007199254740991LL ||
			R.ExpectedRevision < -1 || R.Input.Len() > 131072 || (R.bTransient && (R.Resolve || R.bReceiptOnly)))
			return Op->Stop(TEXT("invalid_request"));
		// A session that has ended keeps nothing. Its address may belong to the next world soon.
		if (!Session->IsOpen()) return Op->Stop(TEXT("closed"));
		Op->Lane = LaneOf(*Session,R.Scope);
		if (Op->Lane->Tip) Op->Met = Op->Lane->Tip->Clock;
		++Op->Lane->Busy;
		if (!R.bReceiptOnly && !R.bExplain && (Op->TryFrame(Session) || Op->TryAdvance(Session))) return;
		Op->Begin();
	}
}
