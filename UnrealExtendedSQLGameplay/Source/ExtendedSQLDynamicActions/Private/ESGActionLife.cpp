// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionLife.h"
#include "ESGOpening.h"
#include "ESGValidation.h"

namespace ESG::Dynamic
{
	static const TCHAR* Running = TEXT("activations");

	bool ValidLease(int64 Now, int64 Until) { return Until > Now && Until - Now <= 10000; }

	const FRow* AnyActivation(const FESGContext& C, const FString& Key)
	{
		const auto* Row = FindRow(C, Running, Key);
		return Row ? Row : FindRow(C, TEXT("closed"), Key);
	}

	TSharedPtr<FRow> PinnedBuild(FESGContext& C, const FString& Key)
	{
		AdoptActivation(C, Key);
		const auto* S = FindRow(C, Running, Key);
		const auto Build = S ? FindBuild(C, Str(*S, TEXT("build"))) : nullptr;
		if (!Build) C.Fail(!S ? TEXT("activation_unavailable") : FindRow(C, TEXT("builds"), Str(*S, TEXT("build"))) ? TEXT("build_damaged") : TEXT("missing_build"));
		return Build;
	}

	int64 NumberOf(const FRow& S, const FRow& Build, const FString& Path, int64 Default)
	{
		const auto* Timing = Obj(S, TEXT("timing"));
		if (Timing && Timing->HasField(Path)) return Int(*Timing, Path);
		const auto V = ValueAt(Build, Path);
		return V && V->Type == EJson::Number && FMath::Abs(V->AsNumber()) <= double(Largest) ? int64(V->AsNumber()) : Default;
	}

	FActionRun PulseRun(FESGContext& C, const FString& Key, const TSharedRef<FRow>& Build, int64 Ordinal)
	{
		FActionRun Run(C, Key, Build);
		const auto& S = Run.Activation();
		Run.Name = TEXT("p") + LexToString(Ordinal);
		Run.Origin = LexToString(Ordinal);
		Run.Stream = Key + TEXT("|") + LexToString(Int(S, TEXT("seed"))) + TEXT("|") + LexToString(Ordinal);
		Run.Pulse = Ordinal;
		Run.bTrace = Bool(S, TEXT("trace"));
		return Run;
	}

	FAim SelfAim(const FESGContext& C, const FString& Key)
	{
		FAim Aim;
		Aim.Target = C.Issuer;
		if (const auto* S = FindRow(C, Running, Key))
			if (const auto* Point = Obj(*S, TEXT("event_point"))) Aim.Point = Clone(*Point);
		return Aim;
	}

	void Notify(FESGContext& C, const FString& Key, const FString& Event, TFunctionRef<void(FRow&)> More)
	{
		const auto* S = AnyActivation(C, Key);
		auto Payload = MakeShared<FRow>();
		Payload->SetStringField(TEXT("subject"), Str(*S, TEXT("action")));
		Payload->SetStringField(TEXT("activation"), Key);
		Payload->SetStringField(TEXT("owner"), Str(*S, TEXT("issuer")));
		Payload->SetNumberField(TEXT("ordinal"), Int(*S, TEXT("ordinal")));
		if (S->HasField(TEXT("input_slot"))) Payload->SetField(TEXT("slot"), S->TryGetField(TEXT("input_slot")));
		More(*Payload);
		C.EmitOwned(Event, Payload);
	}

	void ShowCues(FESGContext& C, const FString& Key, const FRow& Build, const TCHAR* On, const FString& Target, const FRow* Point, const FString& Event)
	{
		const auto* Cues = Obj(Build, TEXT("cues"));
		if (!Cues) return;
		for (const FString& Name : SortedKeys(*Cues))
		{
			const auto& Cue = *Obj(*Cues, Name);
			if (Str(Cue, TEXT("on")) != On || Str(Cue, TEXT("event")) != Event) continue;
			const auto* S = FindRow(C, Running, Key);
			// The marks below change this row, so take what is needed of it first.
			const int64 Ordinal = Int(*S, TEXT("ordinal")), Told = Int(*S, TEXT("cues_told")) + 1;
			const bool bHidden = Bool(*S, TEXT("hidden"));
			const FString Once = Str(Cue, TEXT("once"));
			// The key lets a client drop a cue that it already has. Two hits of one pulse are two cues.
			FString Id_ = Key + TEXT("|") + Name;
			if (Once.IsEmpty()) Id_ += TEXT("|n") + LexToString(Told);
			else if (Once != TEXT("activation")) Id_ += TEXT("|") + LexToString(Ordinal + (FCString::Strcmp(On, TEXT("pulse")) == 0 ? 0 : 1));
			if (Once == TEXT("target")) Id_ += TEXT("|") + Target;
			const FString Mark = DigestText(Id_, TEXT('c'));
			if (!Once.IsEmpty())
			{
				// Marks of one pulse are dropped with the next one.
				const TCHAR* Marks = Once == TEXT("activation") ? TEXT("shown") : TEXT("shown_now");
				const auto* Shown = Obj(*S, Marks);
				if (Shown && Shown->HasField(Mark)) continue;
				Ensure(ChangeRow(C, Running, Key), Marks).SetBoolField(Mark, true);
			}
			ChangeRow(C, Running, Key).SetNumberField(TEXT("cues_told"), Told);
			if (Bool(Cue, TEXT("persistent"))) Ensure(Ensure(ChangeRow(C, Running, Key), TEXT("cues")), Name).SetNumberField(TEXT("since"), C.Now);
			auto Run = PulseRun(C, Key, MakeShared<FRow>(Build), Ordinal);
			FNode Payload = MakeShared<FRow>();
			for (const TCHAR* Field : {TEXT("surface"), TEXT("magnitude")}) if (const auto V = Cue.TryGetField(Field)) Payload->SetField(Field, V);
			if (!Run.Describe(*Payload, Target.IsEmpty() ? C.Issuer : Target)) return;
			Payload->SetStringField(TEXT("cue"), Name);
			Payload->SetStringField(TEXT("on"), On);
			Payload->SetStringField(TEXT("audience"), bHidden ? FString(TEXT("host")) : Str(Cue, TEXT("audience"), TEXT("all")));
			Payload->SetStringField(TEXT("location"), Str(Cue, TEXT("location"), Target.IsEmpty() ? TEXT("owner") : TEXT("target")));
			Payload->SetStringField(TEXT("key"), Mark);
			if (!Target.IsEmpty()) Payload->SetStringField(TEXT("target"), Target);
			if (Point) Payload->SetObjectField(TEXT("point"), Clone(*Point));
			if (Bool(Cue, TEXT("persistent"))) Payload->SetBoolField(TEXT("persistent"), true);
			Notify(C, Key, TEXT("dynamic_cue"), [&](FRow& Row) { Row.Values.Append(Payload->Values); });
		}
	}

	FString PolicyFor(const FRow& Build, const TCHAR* Event, const TCHAR* Default)
	{
		const auto* Ends = Obj(Build, TEXT("ends"));
		return Ends ? Str(*Ends, Event, Default) : FString(Default);
	}

	bool IsLeaseOver(const FRow& S, const FRow& Build, int64 At)
	{
		return Int(S, TEXT("held_until")) && At >= Int(S, TEXT("held_until")) && PolicyFor(Build, TEXT("lease"), TEXT("release")) != TEXT("keep");
	}

	// A follow-up belongs to the player and the slot, because the action that opened it may be over.
	static void OpenWindows(FESGContext& C, const FString& Key, const FRow& Build, const TCHAR* After, int64 Ordinal)
	{
		const auto* Windows = Obj(Build, TEXT("follow_ups"));
		if (!Windows) return;
		for (const FString& Name : SortedKeys(*Windows))
		{
			const auto& Window = *Obj(*Windows, Name);
			const auto& S = *FindRow(C, Running, Key);
			const FString Place = TEXT("follow_ups.") + Name;
			if (Str(Window, TEXT("after"), TEXT("finish")) != After || (Window.HasField(TEXT("ordinal")) && Int(Window, TEXT("ordinal")) != Ordinal)) continue;
			auto Row = MakeShared<FRow>();
			for (const TCHAR* Field : {TEXT("action"), TEXT("slot"), TEXT("costs"), TEXT("interrupt")}) if (const auto V = Window.TryGetField(Field)) Row->SetField(Field, Clone(V));
			Row->SetStringField(TEXT("window"), Name);
			Row->SetStringField(TEXT("activation"), Key);
			Row->SetNumberField(TEXT("opens"), C.Now + NumberOf(S, Build, Place + TEXT(".opens_ms"), 0));
			Row->SetNumberField(TEXT("closes"), C.Now + NumberOf(S, Build, Place + TEXT(".closes_ms"), 0));
			// The kick may have a window of the same name as the jab.
			const FString Opened = Str(S, TEXT("action")) + TEXT("|") + Name;
			auto& Open = Ensure(ChangeRow(C, TEXT("holders"), C.Issuer), TEXT("windows"));
			for (const FString& Old : SortedKeys(Open)) if (C.Now >= Int(*Obj(Open, Old), TEXT("closes"))) Open.RemoveField(Old);
			Open.SetObjectField(Opened, Row);
			Notify(C, Key, TEXT("dynamic_window_opened"), [&](FRow& Payload)
			{
				Payload.SetStringField(TEXT("window"), Name);
				Payload.SetField(TEXT("opens"), Row->TryGetField(TEXT("opens")));
				Payload.SetField(TEXT("closes"), Row->TryGetField(TEXT("closes")));
			});
		}
	}

	void Settle(FESGContext& C, const FString& Key)
	{
		if (!C.Error.IsEmpty() || TryClose(C, Key)) return;
		Reschedule(C, Key);
	}

	bool WriteView(FESGContext& C, const FString& Key)
	{
		const auto* S = AnyActivation(C, Key);
		C.Output = MakeShared<FRow>();
		if (!S) return C.Fail(TEXT("activation_unavailable"));
		for (const TCHAR* Field : {TEXT("activation"), TEXT("action"), TEXT("phase"), TEXT("cause"), TEXT("revision"), TEXT("ordinal"), TEXT("due"),
			TEXT("held_until"), TEXT("sequence"), TEXT("accepted"), TEXT("settled"), TEXT("input_slot"), TEXT("input_generation"), TEXT("started_at"), TEXT("expires")})
			if (const auto V = S->TryGetField(Field)) C.Output->SetField(Field, V);
		// How often others used a shared machine, and what a player owns, is nobody else's business.
		if (!IsGuest(C))
			for (const TCHAR* Field : {TEXT("input_revision"), TEXT("definition_revision"), TEXT("compiles"), TEXT("reactions"), TEXT("truncated"), TEXT("scope"),
				TEXT("scope_generation"), TEXT("memory_revision"), TEXT("queued"), TEXT("through"), TEXT("stuck"), TEXT("wake")})
				if (const auto V = S->TryGetField(Field)) C.Output->SetField(Field, V);
		if (S->HasField(TEXT("open"))) C.Output->SetBoolField(TEXT("waiting"), true);
		return true;
	}

	bool UpdateTargets(FESGContext& C, const FString& Key, const FRow& Build, const FRow& A)
	{
		const auto* Given = Obj(A, TEXT("candidates"));
		if (A.HasField(TEXT("candidates")) && !Given) return C.Fail(TEXT("missing_candidates"));
		TSharedPtr<FRow> Asked;
		if (!Given)
		{
			// The definition can name who knows the targets. Then no caller has to bring them.
			const auto* Question = Obj(Build, TEXT("target_question"));
			if (!Question) return C.Fail(TEXT("missing_candidates"));
			auto Bound = Clone(*Question);
			auto Run = PulseRun(C, Key, MakeShared<FRow>(Build), Int(*FindRow(C, Running, Key), TEXT("ordinal")) + 1);
			if (!Run.Describe(*Bound, C.Issuer)) return false;
			TArray<FQuestion> Questions{FQuestion{&Bound.Get(), TEXT("object"), nullptr}};
			if (!AskValues(C, Questions)) return false;
			if (!Questions[0].Value) return C.Fail(TEXT("missing_candidates"));
			Asked = Questions[0].Value->AsObject();
			Given = Asked.Get();
		}
		if (Given->Values.Num() > 64) return C.Fail(TEXT("too_many_targets"));
		const auto* S = FindRow(C, Running, Key);
		const auto Previous = Obj(*S, TEXT("locks")) ? Clone(*Obj(*S, TEXT("locks"))) : MakeShared<FRow>();
		const int64 Grace = NumberOf(*S, Build, TEXT("grace_ms"), 0), Age = NumberOf(*S, Build, TEXT("target_age_ms"), 0);
		const bool bClosed = Bool(*S, TEXT("snapshot"));
		auto Next = MakeShared<FRow>();
		for (const auto& Pair : Given->Values)
		{
			const auto* Sample = AsRow(Pair.Value);
			const int64 Generation = Sample ? Positive(*Sample, TEXT("generation")) : Positive(*Given, FString(*Pair.Key));
			if (!Id(FString(*Pair.Key)) || !Generation || (Sample && (!OptionalFields(*Sample, EJson::Boolean, {TEXT("eligible")}) || !OptionalIntegers(*Sample, {TEXT("at")}, 0) || !OptionalFields(*Sample, EJson::Number, {TEXT("order")}) ||
				(Sample->HasField(TEXT("point")) && !ValidPoint(Obj(*Sample, TEXT("point"))))))) return C.Fail(TEXT("invalid_target"));
			const int64 At = Sample ? Int(*Sample, TEXT("at"), C.Now) : C.Now;
			if (At > C.Now) return C.Fail(TEXT("invalid_target"));
			if ((Sample && !Bool(*Sample, TEXT("eligible"), true)) || (Age && C.Now - At > Age)) continue;
			const auto* Last = Obj(*Previous, FString(*Pair.Key));
			const bool bSame = Last && Int(*Last, TEXT("generation")) == Generation &&
				(!Last->HasField(TEXT("lost")) || C.Now - Int(*Last, TEXT("lost")) <= Grace);
			// A closed set can only lose members. A recycled actor is somebody else.
			if (bClosed && !bSame) continue;
			auto& Lock = Ensure(*Next, FString(*Pair.Key));
			Lock.SetNumberField(TEXT("generation"), Generation);
			Lock.SetNumberField(TEXT("since"), bSame ? Int(*Last, TEXT("since")) : C.Now);
			if (bSame && Bool(*Last, TEXT("kept"))) Lock.SetBoolField(TEXT("kept"), true);
			if (Sample) for (const TCHAR* Field : {TEXT("order"), TEXT("point")}) if (const auto V = Sample->TryGetField(Field)) Lock.SetField(Field, Clone(V));
		}
		// Retain acquisition time briefly across occlusion. Missing targets never enter settlement.
		if (Grace > 0)
			for (const FString& Target : SortedKeys(*Previous))
			{
				if (Next->Values.Num() >= 64) break;
				if (Next->HasField(Target)) continue;
				const auto& Prior = *Obj(*Previous, Target);
				const int64 Lost = Int(Prior, TEXT("lost"), C.Now);
				if (C.Now - Lost > Grace) continue;
				auto Kept = Clone(Prior);
				Kept->SetNumberField(TEXT("lost"), Lost);
				Next->SetObjectField(Target, Kept);
			}
		auto& Row = ChangeRow(C, Running, Key);
		if (Str(Build, TEXT("target_set")) == TEXT("snapshot") && Next->Values.Num()) Row.SetBoolField(TEXT("snapshot"), true);
		Row.SetObjectField(TEXT("locks"), Next);
		return true;
	}

	// The targets of this pulse in their declared order.
	static TArray<FString> AcceptedTargets(FESGContext& C, const FString& Key, const FRow& Build)
	{
		const auto& S = *FindRow(C, Running, Key);
		TArray<FString> Valid;
		const auto* Locks = Obj(S, TEXT("locks"));
		if (!Locks) return Valid;
		const int64 Time = NumberOf(S, Build, TEXT("lock_ms"), 0), Limit = NumberOf(S, Build, TEXT("target_limit"), 64);
		for (const FString& Target : SortedKeys(*Locks))
			if (const auto& Lock = *Obj(*Locks, Target); !Lock.HasField(TEXT("lost")) && C.Now - Int(Lock, TEXT("since")) >= Time) Valid.Add(Target);
		const FString Sort = Str(Build, TEXT("target_sort"), TEXT("id"));
		const bool bKeep = Bool(Build, TEXT("target_keep"));
		if (Sort != TEXT("id") || bKeep)
			Valid.StableSort([&](const FString& L, const FString& R)
			{
				const auto& A = *Obj(*Locks, L);
				const auto& B = *Obj(*Locks, R);
				if (bKeep && Bool(A, TEXT("kept")) != Bool(B, TEXT("kept"))) return Bool(A, TEXT("kept"));
				if (Sort == TEXT("order")) return Num(A, TEXT("order"), MAX_dbl) < Num(B, TEXT("order"), MAX_dbl);
				if (Sort == TEXT("oldest")) return Int(A, TEXT("since")) < Int(B, TEXT("since"));
				if (Sort == TEXT("newest")) return Int(A, TEXT("since")) > Int(B, TEXT("since"));
				return false;
			});
		if (Valid.Num() > Limit) Valid.SetNum(int32(Limit));
		return Valid;
	}

	bool TakeInputs(FESGContext& C, const FRow& A, const FRow& Build, FRow& Into, bool bGuest)
	{
		const auto* Ports = Obj(Build, TEXT("inputs"));
		const auto* Given = Obj(A, TEXT("with"));
		if (A.HasField(TEXT("with")) && !Given) return C.Fail(TEXT("invalid_input"));
		if (Given)
			for (const auto& Pair : Given->Values)
			{
				const auto* Port = Ports ? Obj(*Ports, FString(*Pair.Key)) : nullptr;
				if (!Port) return C.Fail(TEXT("unknown_input"));
				if (bGuest && Bool(*Port, TEXT("host"))) return C.Fail(TEXT("access_denied"));
			}
		if (!Ports) return true;
		for (const FString& Name : SortedKeys(*Ports))
		{
			const auto& Port = *Obj(*Ports, Name);
			FValue V = Given ? Given->TryGetField(Name) : FValue();
			if (!V) V = Port.TryGetField(TEXT("default"));
			if (!V && Bool(Port, TEXT("optional"))) continue;
			if (!FitsPort(Port, V)) return C.Fail(V ? TEXT("invalid_input") : TEXT("missing_input"));
			Ensure(Into, TEXT("inputs")).SetField(Name, Clone(V));
		}
		return Obj(Into, TEXT("inputs")) == nullptr || Json(*Obj(Into, TEXT("inputs"))).Len() <= 16384 || C.Fail(TEXT("invalid_input"));
	}

	// Numbers of the definition that this start decides, such as the rounds that a reload has to put in.
	static bool TakeTiming(FESGContext& C, FActionRun& Run, const FRow& Build)
	{
		auto Bound = MakeShared<FRow>();
		TArray<FNumber> Later;
		EachNumber(Build, [&](const FNumber& Number)
		{
			const auto V = ValueAt(Build, Number.Path);
			if (!V || V->Type == EJson::Number) return;
			Bound->SetField(Number.Path, Clone(V));
			Later.Add(Number);
		});
		if (Later.IsEmpty()) return true;
		if (!Run.Describe(*Bound, C.Issuer)) return false;
		for (const auto& Number : Later)
		{
			const double N = Rounded(Num(*Bound, Number.Path, NAN), TEXT("floor"));
			if (!FMath::IsFinite(N) || N < double(Number.Low) || N > double(Number.High)) return C.Fail(TEXT("invalid_timing"));
			Bound->SetNumberField(Number.Path, N);
		}
		ChangeRow(C, Running, Run.Key).SetObjectField(TEXT("timing"), Bound);
		return true;
	}

	bool Admit(FESGContext& C, const FRow& A, const FChosen& Chosen, const FList* WindowCosts, bool bGuest)
	{
		const FString Action = Str(A, TEXT("action")), Key = Str(A, TEXT("activation"));
		if (!Id(Key) || AnyActivation(C, Key)) return C.Fail(TEXT("invalid_activation"));
		const auto Build = Chosen.Build.ToSharedRef();
		// Another press may have started in between and made room in the cache.
		const FString Kept = Chosen.Key.IsEmpty() || !FindRow(C, TEXT("builds"), Chosen.Key) ? KeepBuild(C, Build) : Chosen.Key;
		{
			auto& S = ChangeRow(C, Running, Key);
			S.SetStringField(TEXT("issuer"), C.Issuer);
			S.SetStringField(TEXT("activation"), Key);
			S.SetStringField(TEXT("action"), Action);
			S.SetStringField(TEXT("build"), Kept);
			S.SetStringField(TEXT("phase"), TEXT("active"));
			for (const TCHAR* Field : {TEXT("input_slot"), TEXT("input_generation"), TEXT("sequence")}) if (const auto V = A.TryGetField(Field)) S.SetField(Field, V);
			S.SetNumberField(TEXT("input_revision"), Chosen.Inputs);
			S.SetNumberField(TEXT("definition_revision"), Chosen.Definition);
			S.SetNumberField(TEXT("compiles"), Chosen.Compiles);
			S.SetNumberField(TEXT("started_at"), C.Now);
			S.SetNumberField(TEXT("held_until"), Int(A, TEXT("held_until")));
			S.SetNumberField(TEXT("ordinal"), 0);
			S.SetNumberField(TEXT("revision"), 1);
			S.SetNumberField(TEXT("draw_version"), 2);
			// Whoever proposes the activation ID must not be able to look for one that wins.
			S.SetNumberField(TEXT("seed"), A.HasField(TEXT("seed")) ? double(Int(A, TEXT("seed"))) : FMath::FloorToDouble(C.Random(TEXT("dynamic_seed|") + Key) * 4294967296.));
			if (Bool(A, TEXT("trace"))) S.SetBoolField(TEXT("trace"), true);
			// Nobody holds a button longer than the process that holds the world.
			if (const FString Host = Opening::Host(C); !Host.IsEmpty()) S.SetStringField(TEXT("session"), Host);
			if (Str(*Build, TEXT("visible")) == TEXT("host")) S.SetBoolField(TEXT("hidden"), true);
			for (const TCHAR* Field : {TEXT("held_ms"), TEXT("follows")}) if (const auto V = A.TryGetField(Field)) S.SetField(Field, V);
			if (A.HasField(TEXT("event_point")))
			{
				if (!ValidPoint(Obj(A, TEXT("event_point")))) return C.Fail(TEXT("invalid_event_point"));
				S.SetObjectField(TEXT("event_point"), Clone(*Obj(A, TEXT("event_point"))));
			}
			const FString Kind = Str(*Build, TEXT("scope"), TEXT("owner"));
			S.SetStringField(TEXT("scope"), Kind);
			if (Build->HasField(TEXT("memory_key"))) S.SetStringField(TEXT("memory_key"), Str(*Build, TEXT("memory_key")));
			if (SharedScope(Kind))
			{
				if (!Id(Str(A, TEXT("holder"))) || !Positive(A, TEXT("scope_generation"))) return C.Fail(TEXT("invalid_scope"));
				S.SetStringField(TEXT("holder"), Str(A, TEXT("holder")));
				S.SetNumberField(TEXT("scope_generation"), Int(A, TEXT("scope_generation")));
			}
			if (const auto* Extra = Obj(A, TEXT("scopes")))
			{
				for (const auto& Pair : Extra->Values)
					if (!SharedScope(FString(*Pair.Key)) || !AsRow(Pair.Value) || !Id(Str(*AsRow(Pair.Value), TEXT("holder"))) || !Positive(*AsRow(Pair.Value), TEXT("scope_generation"))) return C.Fail(TEXT("invalid_scope"));
				S.SetObjectField(TEXT("scopes"), Clone(*Extra));
			}
			if (!TakeInputs(C, A, *Build, S, bGuest)) return false;
		}
		const FString Memory = MemoryOf(C, *FindRow(C, Running, Key));
		if (Memory.IsEmpty()) return false;
		const int64 Revision = MemoryRevision(C, Memory);
		if (A.HasField(TEXT("memory_revision")) && Int(A, TEXT("memory_revision"), -1) != Revision) return C.Fail(TEXT("memory_changed"));
		{
			auto& S = ChangeRow(C, Running, Key);
			S.SetNumberField(TEXT("memory_revision"), Revision);
			S.SetNumberField(TEXT("generation"), MemoryEpoch(C, Memory));
		}
		if (const TCHAR* Blocked = ReadinessOf(C, *Build, SeeMemory(C, Memory)).Blocked) return C.Fail(Blocked);

		auto Run = PulseRun(C, Key, Build, 0);
		FRow Sampled;
		if (!Run.Sample(TEXT("start"), Sampled)) return false;
		if (Sampled.Values.Num()) ChangeRow(C, Running, Key).SetObjectField(TEXT("samples"), Clone(Sampled));
		if (!TakeTiming(C, Run, *Build)) return false;
		{
			auto& S = ChangeRow(C, Running, Key);
			S.SetNumberField(TEXT("due"), C.Now + NumberOf(S, *Build, TEXT("warmup"), 0));
			if (Build->HasField(TEXT("timeout_ms"))) S.SetNumberField(TEXT("expires"), C.Now + NumberOf(S, *Build, TEXT("timeout_ms"), 0));
			// Every open slot carries its own contract. The build is shared and never changes.
			auto& Pending = Ensure(S, TEXT("pending"));
			const auto* Contracts = Obj(*Build, TEXT("callbacks"));
			for (const auto& V : Arr(*Build, TEXT("wait_for")))
			{
				const FString Slot = V->AsString();
				const auto* Contract = Contracts ? Obj(*Contracts, Slot) : nullptr;
				if (Pending.HasField(Slot)) return C.Fail(TEXT("invalid_slot"));
				Pending.SetObjectField(Slot, Contract ? Clone(*Contract) : MakeShared<FRow>());
			}
			if (Pending.Values.IsEmpty()) S.RemoveField(TEXT("pending"));
		}
		if (Bool(*Build, TEXT("targets")) && (A.HasField(TEXT("candidates")) || Build->HasField(TEXT("target_question")) || Bool(A, TEXT("immediate"))))
		{
			if (!UpdateTargets(C, Key, *Build, A)) return false;
			auto& S = ChangeRow(C, Running, Key);
			if (Obj(S, TEXT("pending")))
				for (const FString& Slot : SortedKeys(*Obj(S, TEXT("pending"))))
				{
					const FString Target = Str(*Obj(*Obj(S, TEXT("pending")), Slot), TEXT("target"));
					if (Target.IsEmpty()) continue;
					const auto* Lock = Obj(*Obj(S, TEXT("locks")), Target);
					if (!Lock) return C.Fail(TEXT("missing_target"));
					auto& Bound = Ensure(Ensure(S, TEXT("bound")), Slot);
					Bound.SetStringField(TEXT("target"), Target);
					Bound.SetNumberField(TEXT("generation"), Int(*Lock, TEXT("generation")));
				}
		}
		const FAim Self = SelfAim(C, Key);
		if (!Run.List(Arr(*Build, TEXT("permission")), TEXT("permission"), true, Self)) return false;
		// A permission step may change what the player owns. Then this build is not the right one.
		if (InputRevision(C, C.Issuer) != Chosen.Inputs) return C.Fail(TEXT("build_changed"));
		if (Chosen.Definition)
			if (const auto* Entry = FindRow(C, TEXT("definitions"), Action); !Entry || Int(*Entry, TEXT("revision")) != Chosen.Definition) return C.Fail(TEXT("build_changed"));
		if (!Run.List(WindowCosts ? *WindowCosts : Arr(*Build, TEXT("opening_costs")), WindowCosts ? TEXT("window_costs") : TEXT("opening_costs"), true, Self) ||
			!Run.List(Arr(*Build, TEXT("reserve")), TEXT("reserve"), false, Self)) return false;
		if (const auto* Burst = Obj(*Build, TEXT("burst")))
		{
			const int64 Pulses = NumberOf(*FindRow(C, Running, Key), *Build, TEXT("pulses"), 1);
			int64 Ready = 0;
			for (int64 I = 1; I <= Pulses; ++I)
			{
				FString Refusal;
				auto One = [&] { return Run.List(Arr(*Burst, TEXT("reserve")), TEXT("burst_reserve"), false, Self, BeatId(Key, I)); };
				if (!Bool(*Burst, TEXT("partial"))) { if (!One()) return false; }
				else if (!Run.Alone(One, Refusal))
				{
					// Two rounds left make a burst of two. None at all is a refusal with its own reason. A plan that has no
					// room for the rest says nothing about the rounds.
					if (!Ready || IsNotNow(Refusal, false) || !C.Error.IsEmpty()) return C.Fail(Refusal);
					break;
				}
				++Ready;
			}
			auto& S = ChangeRow(C, Running, Key);
			S.SetNumberField(TEXT("beats"), Ready);
			if (Ready != Pulses) Ensure(S, TEXT("timing")).SetNumberField(TEXT("pulses"), Ready);
		}
		SpendReadiness(C, Key, *Build, Memory, TEXT("start"), C.Now);
		Notify(C, Key, TEXT("dynamic_started"), [&](FRow& Row) { if (A.HasField(TEXT("follows"))) Row.SetField(TEXT("follows"), A.TryGetField(TEXT("follows"))); });
		ShowCues(C, Key, *Build, TEXT("start"));
		OpenWindows(C, Key, *Build, TEXT("start"), 0);
		return C.Error.IsEmpty();
	}

	void TellTarget(FESGContext& C, const FString& Key, const FRow& Build, int64 Ordinal, const FAim& Aim, const FString& Reason)
	{
		if (!Bool(Build, TEXT("target_events"))) return;
		Notify(C, Key, Reason.IsEmpty() ? TEXT("dynamic_target_settled") : TEXT("dynamic_target_failed"), [&](FRow& Row)
		{
			Row.SetNumberField(TEXT("ordinal"), Ordinal);
			Row.SetStringField(TEXT("target"), Aim.Target);
			Row.SetNumberField(TEXT("target_generation"), Aim.Epoch);
			if (!Reason.IsEmpty()) Row.SetStringField(TEXT("reason"), Reason);
		});
	}

	/** A beat was paid, it had nobody to reach, or it was denied. Only a paid one uses its reservation and is seen. */
	enum class EClosing : uint8 { Paid, Empty, Denied };

	// Close a beat. The last one ends the action. Clock is the time for which the beat was planned.
	static bool CloseBeat(FESGContext& C, const FString& Key, const TSharedRef<FRow>& Build, int64 Ordinal, EClosing Kind, const FString& Reason, int64 Targets, int64 Failed, int64 Clock)
	{
		const bool bAccepted = Kind != EClosing::Denied;
		{
			auto& S = ChangeRow(C, Running, Key);
			S.SetNumberField(TEXT("ordinal"), Ordinal);
			S.SetBoolField(TEXT("accepted"), bAccepted);
			S.SetStringField(TEXT("phase"), TEXT("active"));
			for (const TCHAR* Field : {TEXT("open"), TEXT("reached"), TEXT("failed")}) S.RemoveField(Field);
			if (bAccepted) S.SetNumberField(TEXT("settled"), Int(S, TEXT("settled")) + 1);
		}
		ClearAside(C, Key, TEXT("beat"));
		const FString Memory = bAccepted ? MemoryOf(C, *FindRow(C, Running, Key)) : FString();
		if (bAccepted && Memory.IsEmpty()) return false;
		if (Kind == EClosing::Paid) SpendReadiness(C, Key, *Build, Memory, TEXT("pulse"), Clock);
		else if (const auto* Burst = Obj(*Build, TEXT("burst")))
		{
			// The beat gives its own reservation back. The others keep theirs and their time.
			auto Run = PulseRun(C, Key, Build, Ordinal);
			if (!Run.List(Arr(*Burst, TEXT("release")), TEXT("burst_release"), false, SelfAim(C, Key), BeatId(Key, Ordinal))) return false;
		}
		Notify(C, Key, bAccepted ? TEXT("dynamic_pulse_settled") : TEXT("dynamic_pulse_denied"), [&](FRow& Row)
		{
			if (bAccepted) Row.SetNumberField(TEXT("targets"), Targets);
			if (!Reason.IsEmpty()) Row.SetStringField(TEXT("reason"), Reason);
			if (Failed) Row.SetNumberField(TEXT("failed"), Failed);
		});
		if (Kind == EClosing::Paid)
		{
			ShowCues(C, Key, *Build, TEXT("pulse"));
			OpenWindows(C, Key, *Build, TEXT("pulse"), Ordinal);
		}
		const auto& S = *FindRow(C, Running, Key);
		if (Ordinal >= NumberOf(S, *Build, TEXT("pulses"), 1))
		{
			if (bAccepted) SpendReadiness(C, Key, *Build, Memory, TEXT("finish"), Clock);
			return End(C, Key, bAccepted ? TEXT("completed") : TEXT("cancelled"), bAccepted ? TEXT("finished") : TEXT("denied"));
		}
		const int64 Next = Int(S, TEXT("due")) + NumberOf(S, *Build, TEXT("interval"), 0);
		ChangeRow(C, Running, Key).SetNumberField(TEXT("due"), Next);
		return C.Error.IsEmpty();
	}

	bool FinishRun(FESGContext& C, const FString& Key, const TSharedRef<FRow>& Build, FActionRun& Run)
	{
		Run.Save();
		const FString Memory = MemoryOf(C, Run.Activation());
		if (Memory.IsEmpty()) return false;
		if (MemoryEpoch(C, Memory) != Int(Run.Activation(), TEXT("generation"))) return C.Fail(TEXT("scope_reset"));
		if (NeedsMemory(*Build))
		{
			const int64 Revision = MemoryRevision(C, Memory) + 1;
			EditMemory(C, Memory).SetNumberField(TEXT("revision"), Revision);
			ChangeRow(C, Running, Key).SetNumberField(TEXT("memory_revision"), Revision);
		}
		if (Run.bTrace)
		{
			auto& S = ChangeRow(C, Running, Key);
			S.SetArrayField(TEXT("reactions"), Run.Trace);
			S.SetBoolField(TEXT("truncated"), Run.bTruncated);
		}
		return true;
	}

	bool Beat(FESGContext& C, const FString& Key, const FRow& A, EBeat Kind)
	{
		const auto Pinned = PinnedBuild(C, Key);
		if (!Pinned) return false;
		const auto Build = Pinned.ToSharedRef();
		if (!HandlersCurrent(C, *Build)) return C.Fail(TEXT("handler_changed"));
		const auto* S = FindRow(C, Running, Key);
		const int64 Ordinal = Int(*S, TEXT("ordinal")) + 1;
		const int64 Clock = Kind == EBeat::Due || Kind == EBeat::Skip ? Int(*S, TEXT("due")) : C.Now;
		if (Int(A, TEXT("ordinal"), -1) != Ordinal || Clock < Int(*S, TEXT("due")) || IsEndOwed(*S) || IsLeaseOver(*S, *Build, Clock) || (S->HasField(TEXT("expires")) && Clock >= Int(*S, TEXT("expires")))) return C.Fail(TEXT("pulse_unavailable"));
		const auto* Pending = Obj(*S, TEXT("pending"));
		if ((Pending && Pending->Values.Num()) || S->HasField(TEXT("open"))) return C.Fail(TEXT("waiting_callback"));
		const FString Memory = MemoryOf(C, *S);
		if (Memory.IsEmpty()) return false;
		if (A.HasField(TEXT("memory_revision")) && Int(A, TEXT("memory_revision"), -1) != MemoryRevision(C, Memory)) return C.Fail(TEXT("memory_changed"));
		if (MemoryEpoch(C, Memory) != Int(*S, TEXT("generation"))) return C.Fail(TEXT("scope_reset"));
		if (Kind == EBeat::Deny || Kind == EBeat::Skip)
		{
			auto& Row = ChangeRow(C, Running, Key);
			Row.RemoveField(TEXT("reactions"));
			Row.RemoveField(TEXT("truncated"));
			return CloseBeat(C, Key, Build, Ordinal, EClosing::Denied, Str(A, TEXT("reason")), 0, 0, Clock);
		}
		{
			auto& Row = ChangeRow(C, Running, Key);
			Row.SetStringField(TEXT("phase"), TEXT("settling"));
			Row.RemoveField(TEXT("shown_now"));
		}
		auto Run = PulseRun(C, Key, Build, Ordinal);
		Run.Clock = Clock;
		FAim Self = SelfAim(C, Key);
		if (A.HasField(TEXT("event_point")))
		{
			if (!ValidPoint(Obj(A, TEXT("event_point")))) return C.Fail(TEXT("invalid_event_point"));
			Self.Point = Clone(*Obj(A, TEXT("event_point")));
		}
		else if (Self.Point && !ValidPoint(Self.Point.Get())) return C.Fail(TEXT("invalid_event_point"));
		if (!Run.List(Arr(*Build, TEXT("permission")), TEXT("permission"), true, Self)) return false;
		TArray<FAim> Aims;
		bool bOtherwise = false, bSkip = false;
		if (Bool(*Build, TEXT("targets")))
		{
			if (!UpdateTargets(C, Key, *Build, A)) return false;
			const auto Valid = AcceptedTargets(C, Key, *Build);
			const auto& Row = *FindRow(C, Running, Key);
			const auto Locks = Clone(*Obj(Row, TEXT("locks")));
			if (const auto* Bound = Obj(Row, TEXT("bound")))
				for (const auto& Pair : Bound->Values)
				{
					const FString Target = Str(*AsRow(Pair.Value), TEXT("target"));
					if (!Valid.Contains(Target) || Int(*Obj(*Locks, Target), TEXT("generation")) != Int(*AsRow(Pair.Value), TEXT("generation"))) return C.Fail(TEXT("stale_callback"));
				}
			if (Valid.Num() < NumberOf(Row, *Build, TEXT("target_min"), 1))
			{
				const FString Empty = Str(*Build, TEXT("target_empty"), TEXT("refuse"));
				if (Empty == TEXT("refuse")) return C.Fail(TEXT("no_targets"));
				bSkip = Empty == TEXT("skip");
				bOtherwise = !bSkip;
			}
			else
				for (int32 I = 0; I < Valid.Num(); ++I)
				{
					const auto& Lock = *Obj(*Locks, Valid[I]);
					auto& Aim = Aims.AddDefaulted_GetRef();
					Aim.Target = Valid[I];
					Aim.Epoch = Int(Lock, TEXT("generation"));
					Aim.Index = I;
					Aim.Count = Valid.Num();
					Aim.Point = Obj(Lock, TEXT("point")) ? TSharedPtr<FRow>(Clone(*Obj(Lock, TEXT("point")))) : Self.Point;
				}
			if (Bool(*Build, TEXT("target_keep")))
			{
				auto& Kept = Ensure(ChangeRow(C, Running, Key), TEXT("locks"));
				for (const FString& Target : SortedKeys(Kept))
					if (Valid.Contains(Target)) Ensure(Kept, Target).SetBoolField(TEXT("kept"), true);
					else Ensure(Kept, Target).RemoveField(TEXT("kept"));
			}
			Run.Direct = Valid;
		}
		else Aims.Add(Self);
		// An empty beat keeps the rhythm and costs nothing.
		if (bSkip) return CloseBeat(C, Key, Build, Ordinal, EClosing::Empty, FString(), 0, 0, Clock);
		if (Int(*Build, TEXT("work")) * Aims.Num() > 192) return C.Fail(TEXT("action_budget"));
		if (Arr(*Build, TEXT("rules")).Num())
		{
			FReactionBounds Bounds{*Build, {}};
			if (!Bounds.Fits(C, Run.Activation(), Run.Origin, 192, Aims.Num())) return false;
		}
		if (!Run.Sample(TEXT("pulse"), Run.Samples)) return false;
		const auto& TargetCosts = Arr(*Build, TEXT("target_costs"));
		const double Coefficient = Num(*Build, TEXT("coefficient"), 1.);
		FRow Failed;
		if (!Run.List(Arr(*Build, TEXT("costs")), TEXT("costs"), true, Self)) return false;
		if (bOtherwise)
		{
			if (!Run.Start(TEXT("otherwise"), *Obj(*Build, TEXT("otherwise")), Self, 0, Coefficient)) return false;
		}
		else if (Str(*Build, TEXT("target_failure")) == TEXT("each"))
		{
			FString First;
			for (const FAim& Aim : Aims)
			{
				FString Refusal;
				if (Run.Alone([&] { return Run.List(TargetCosts, TEXT("target_costs"), true, Aim) && Run.Start(TEXT("root"), *Obj(*Build, TEXT("root")), Aim, 0, Coefficient); }, Refusal)) continue;
				if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
				if (First.IsEmpty()) First = Refusal;
				Failed.SetStringField(Aim.Target, Refusal);
			}
			// Nobody could be reached, so nobody pays.
			if (Failed.Values.Num() == Aims.Num()) return C.Fail(First);
		}
		else
		{
			for (const FAim& Aim : Aims) if (!Run.List(TargetCosts, TEXT("target_costs"), true, Aim)) return false;
			for (const FAim& Aim : Aims) if (!Run.Start(TEXT("root"), *Obj(*Build, TEXT("root")), Aim, 0, Coefficient)) return false;
		}
		if (!Run.Drain() || !FinishRun(C, Key, Build, Run)) return false;
		// A target that still waits is told about when its graph is done.
		for (const FAim& Aim : Aims) if (!Run.IsWaiting(Aim)) TellTarget(C, Key, *Build, Ordinal, Aim, Str(Failed, Aim.Target));
		const int64 Reached = bOtherwise ? 0 : Aims.Num() - Failed.Values.Num();
		if (Run.Waiting())
		{
			// The price is paid. The beat is settled when its last branch is done.
			auto& Row = ChangeRow(C, Running, Key);
			Row.SetNumberField(TEXT("open"), Ordinal);
			Row.SetNumberField(TEXT("reached"), Reached);
			if (Failed.Values.Num()) Row.SetNumberField(TEXT("failed"), Failed.Values.Num());
			Row.SetStringField(TEXT("phase"), TEXT("active"));
			return true;
		}
		return CloseBeat(C, Key, Build, Ordinal, EClosing::Paid, FString(), Reached, Failed.Values.Num(), Clock);
	}

	bool CompleteBeat(FESGContext& C, const FString& Key, const TSharedRef<FRow>& Build, int64 Clock)
	{
		const auto& S = *FindRow(C, Running, Key);
		return CloseBeat(C, Key, Build, Int(S, TEXT("open")), EClosing::Paid, FString(), Int(S, TEXT("reached")), Int(S, TEXT("failed")), Clock);
	}

	bool End(FESGContext& C, const FString& Key, const FString& Phase, const FString& Cause, bool bSteps, bool bNext)
	{
		AdoptActivation(C, Key);
		// Whoever gives an action up does not need its definition any more. It may be the reason.
		const auto Pinned = bSteps ? PinnedBuild(C, Key) : nullptr;
		const auto* S = FindRow(C, Running, Key);
		if (!S) return C.Fail(TEXT("activation_unavailable"));
		if (bSteps && !Pinned) return false;
		const auto Kept = bSteps ? Pinned : FindBuild(C, Str(*S, TEXT("build")));
		const auto Build = Kept ? Kept.ToSharedRef() : MakeShared<FRow>();
		const bool bCompleted = Phase == TEXT("completed");
		// A beat that is paid and waits for an answer has used its reservation.
		const int64 Ordinal = Int(*S, TEXT("ordinal")), Beats = Int(*S, TEXT("beats")), Unfired = Ordinal + 1 + int64(S->HasField(TEXT("open")));
		const FString Slot = Str(*S, TEXT("input_slot"));
		if (bSteps)
		{
			auto Run = PulseRun(C, Key, Build, Ordinal);
			const FAim Self = SelfAim(C, Key);
			if (bCompleted && !Run.Sample(TEXT("finish"), Run.Samples)) return false;
			if (!Run.List(Arr(*Build, bCompleted ? TEXT("on_finish") : TEXT("on_cancel")), bCompleted ? TEXT("on_finish") : TEXT("on_cancel"), false, Self)) return false;
			if (const auto* Burst = Obj(*Build, TEXT("burst")))
				for (int64 I = Unfired; I <= Beats; ++I)
					if (!Run.List(Arr(*Burst, TEXT("release")), TEXT("burst_release"), false, Self, BeatId(Key, I))) return false;
		}
		{
			auto& Row = ChangeRow(C, Running, Key);
			Row.SetStringField(TEXT("phase"), Phase);
			Row.SetStringField(TEXT("cause"), Cause);
			for (const TCHAR* Field : {TEXT("pending"), TEXT("bound"), TEXT("open"), TEXT("reached"), TEXT("failed"), TEXT("locks"), TEXT("cues"), TEXT("expires"), TEXT("linger_until"), TEXT("snapshot")}) Row.RemoveField(Field);
			if (Phase != TEXT("completed")) Row.SetNumberField(TEXT("held_until"), 0);
			for (const TCHAR* Piece : {TEXT("end"), TEXT("beat"), TEXT("build")}) ClearAside(C, Key, Piece);
			// Waits of the pulse end with the action. A confirmed reaction is still owed.
			if (const auto* Branches = Obj(Row, TEXT("branches")))
			{
				TArray<FString> Gone;
				for (const auto& Pair : Branches->Values) if (Str(*AsRow(Pair.Value), TEXT("run")).StartsWith(TEXT("p"))) Gone.Add(FString(*Pair.Key));
				auto& Left = Ensure(Row, TEXT("branches"));
				for (const FString& Number : Gone) { Left.RemoveField(Number); ClearAside(C, Key, TEXT("wait|") + Number); }
				if (Left.Values.IsEmpty()) Row.RemoveField(TEXT("branches"));
				auto& Runs = Ensure(Row, TEXT("runs"));
				for (const FString& Name : SortedKeys(Runs)) if (Name.StartsWith(TEXT("p"))) Runs.RemoveField(Name);
				if (Runs.Values.IsEmpty()) Row.RemoveField(TEXT("runs"));
			}
			CloseBudgets(Row, *Build);
			if (bCompleted && Build->HasField(TEXT("listen_ms"))) Row.SetNumberField(TEXT("listen_until"), C.Now + Int(*Build, TEXT("listen_ms")));
		}
		Notify(C, Key, bCompleted ? TEXT("dynamic_completed") : Phase == TEXT("released") ? TEXT("dynamic_released") : TEXT("dynamic_cancelled"), [&](FRow& Row)
		{
			Row.SetStringField(TEXT("cause"), Cause);
			if (!bSteps) Row.SetBoolField(TEXT("abandoned"), true);
		});
		ShowCues(C, Key, *Build, bCompleted ? TEXT("finish") : Phase == TEXT("released") ? TEXT("release") : TEXT("cancel"));
		if (bCompleted) OpenWindows(C, Key, *Build, TEXT("finish"), Ordinal);
		if (!C.Error.IsEmpty()) return false;
		return !bNext || Slot.IsEmpty() || StartBuffered(C, Slot);
	}
}
