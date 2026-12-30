// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionRun.h"
#include "ESGActionLife.h"
#include "ESGValidation.h"

namespace ESG::Dynamic
{
	static FValue Text(const FString& V) { return MakeShared<FJsonValueString>(V); }
	static FValue Number(double V) { return MakeShared<FJsonValueNumber>(V); }

	int64 HeldMs(const FRow& S, int64 At)
	{
		return S.HasField(TEXT("held_ms")) ? Int(S, TEXT("held_ms")) : FMath::Max<int64>(0, At - Int(S, TEXT("started_at"), At));
	}
	int32 LevelOf(const FRow& Build, int64 Held)
	{
		int32 Level = 0;
		if (const auto* Hold = Obj(Build, TEXT("hold")))
			for (const auto& V : Arr(*Hold, TEXT("levels"))) Level += Held >= int64(V->AsNumber());
		return Level;
	}
	FString BeatId(const FString& Activation, int64 Beat) { return DigestText(Activation + TEXT("|beat|") + LexToString(Beat), TEXT('h')); }

	FList*& FActionRun::FPrice::Current()
	{
		static thread_local FList* List = nullptr;
		return List;
	}

	// Version 2 draws: the same purpose gives the next number of its own stream. Nothing else moves it.
	FString FActionRun::NextStream(const FString& Purpose)
	{
		// A pulse that waits saves these counters. A digest keeps them short.
		return Stream + TEXT("|") + Purpose + TEXT("|") + LexToString(++Ordinals.FindOrAdd(DigestText(Purpose, TEXT('d'))));
	}
	// A provider or a condition that rolls for itself gets another place for every visit.
	uint32 FActionRun::Place(const FString& Purpose) { return Draw(NextStream(TEXT("place|") + Purpose), MAX_uint32); }

	FValue FActionRun::Look(ERef Kind, const FString& Word, const FBranch* B, const FFrame* F, const FString& Unique, const FString& Beat) const
	{
		const auto* S = FindRow(C, TEXT("activations"), Key);
		auto Of = [&](const FRow* Row) { return Row ? Row->TryGetField(Word) : FValue(); };
		if (Kind == ERef::Read) return B ? Of(&B->Values) : FValue();
		if (Kind == ERef::Input) return S ? Of(Obj(*S, TEXT("inputs"))) : FValue();
		if (Kind == ERef::Answer) return S ? Of(Obj(*S, TEXT("answers"))) : FValue();
		if (Kind == ERef::Sample)
		{
			for (const FRow* Row : {B ? &B->Samples : nullptr, &Samples, S ? Obj(*S, TEXT("samples")) : nullptr})
				if (const auto V = Of(Row)) return V;
			return {};
		}
		if (Word == TEXT("event_point")) return F && F->Aim.Point ? FValue(MakeShared<FJsonValueObject>(F->Aim.Point)) : FValue();
		if (Word == TEXT("trigger")) return B && B->Cause ? FValue(MakeShared<FJsonValueObject>(B->Cause)) : FValue();
		if (Word == TEXT("issuer")) return Text(C.Issuer);
		if (Word == TEXT("target")) return Text(F ? F->Aim.Target : C.Issuer);
		if (Word == TEXT("target_generation")) return Number(F ? double(F->Aim.Epoch) : 0.);
		if (Word == TEXT("targets")) return Number(F ? F->Aim.Count : FMath::Max(1, Direct.Num()));
		if (Word == TEXT("activation")) return Text(Key);
		if (Word == TEXT("action")) return S ? Text(Str(*S, TEXT("action"))) : FValue();
		if (Word == TEXT("ordinal")) return Number(double(Pulse));
		if (Word == TEXT("unique")) return Text(Unique);
		if (Word == TEXT("beat")) return Text(Beat.IsEmpty() ? BeatId(Key, Pulse) : Beat);
		if (Word == TEXT("held_ms")) return Number(S ? double(HeldMs(*S, Clock)) : 0.);
		if (Word == TEXT("level")) return Number(S ? LevelOf(*Build, HeldMs(*S, Clock)) : 0);
		return {};
	}

	bool FActionRun::Bind(FRow& Row, const FBranch* B, const FFrame* F, const FString& Unique, const FString& Beat)
	{
		FString Missing;
		if (BindRow(Row, [&](ERef Kind, const FString& Name) { return Look(Kind, Name, B, F, Unique, Beat); }, Missing)) return true;
		if (Missing == TEXT("event_point") || Missing == TEXT("trigger")) return C.Fail(TEXT("missing_trigger_context"));
		return C.Fail(Missing.StartsWith(TEXT("answer:")) ? TEXT("missing_answer") : Missing.StartsWith(TEXT("sample:")) ? TEXT("missing_sample") : TEXT("invalid_input"));
	}

	bool FActionRun::Describe(FRow& Row, const FString& Target)
	{
		FFrame Frame;
		Frame.Aim.Target = Target;
		return Bind(Row, nullptr, &Frame, FString());
	}

	bool FActionRun::Test(const FValue& When, const FBranch& B, const FFrame& F, const FString& Where, bool& bPass, bool* bUnknown)
	{
		FRow Query;
		Query.SetField(TEXT("when"), Clone(When));
		if (!Bind(Query, &B, &F, FString())) return false;
		TGuardValue<uint32> Draws(C.Slot, Place(TEXT("when|") + Where + TEXT("|") + F.Aim.Target));
		if (!C.Run(TEXT("rule_evaluate"), Query)) return false;
		const FString Answer = Str(*C.Output, TEXT("answer"));
		bPass = Answer == TEXT("true");
		if (Answer != TEXT("unknown")) return true;
		if (!bUnknown) return C.Fail(TEXT("unknown"));
		*bUnknown = true;
		return true;
	}

	bool FActionRun::Sample(const TCHAR* At, FRow& Into, const FFrame* F, const FBranch* B)
	{
		const auto* Wanted = Obj(*Build, TEXT("samples"));
		if (!Wanted) return true;
		TArray<FString> Names;
		TArray<FNode> Asked;
		for (const FString& Sampled : SortedKeys(*Wanted))
		{
			const auto& Row = *Obj(*Wanted, Sampled);
			if (Str(Row, TEXT("at"), TEXT("start")) != At) continue;
			auto Question = Clone(*Obj(Row, TEXT("question")));
			if (!Bind(*Question, B, F, FString())) return false;
			Names.Add(Sampled);
			Asked.Add(Question);
		}
		if (Names.IsEmpty()) return true;
		TArray<FQuestion> Questions;
		for (int32 I = 0; I < Names.Num(); ++I) Questions.Add(FQuestion{&Asked[I].Get(), Str(*Obj(*Wanted, Names[I]), TEXT("type")), nullptr});
		if (!AskValues(C, Questions)) return false;
		for (int32 I = 0; I < Names.Num(); ++I)
		{
			const auto& Port = *Obj(*Wanted, Names[I]);
			const FValue Found = Questions[I].Value ? Questions[I].Value : Port.TryGetField(TEXT("default"));
			// An unknown value stays out. Only a step that needs it is refused.
			if (!Found) continue;
			if (!FitsPort(Port, Found)) return C.Fail(TEXT("invalid_sample"));
			Into.SetField(Names[I], Found);
		}
		return true;
	}

	bool FActionRun::List(const FList& Steps, const FString& Where, bool bAuthor, const FAim& Aim, const FString& Beat)
	{
		if (Steps.IsEmpty()) return true;
		FFrame Frame;
		Frame.Aim = Aim;
		FList Bound;
		for (int32 I = 0; I < Steps.Num(); ++I)
		{
			auto Step = Clone(*AsRow(Steps[I]));
			const FString Purpose = Where + TEXT("|") + LexToString(I) + TEXT("|") + Aim.Target + TEXT("|") + LexToString(Aim.Epoch) + TEXT("|") + Beat;
			if (!Bind(*Step, nullptr, &Frame, DigestText(NextStream(TEXT("unique|") + Purpose), TEXT('u')), Beat)) return false;
			Bound.Add(MakeShared<FJsonValueObject>(Step));
		}
		TGuardValue<uint32> Draws(C.Slot, Place(Where + TEXT("|") + Aim.Target));
		if (bAuthor && !Commands && !bDry ? !ESG::Actions(C, Bound) : !Walk(Bound, Where, bAuthor)) return false;
		C.Output = MakeShared<FRow>();
		return true;
	}

	// One step after the other. This feature must be able to give back what it took, so its own steps stay its own behind a
	// condition too. A quote walks here as well and writes down what is really paid.
	bool FActionRun::Walk(const FList& Steps, const FString& Where, bool bAuthor)
	{
		bool bRefused = false;
		for (const auto& V : Steps)
		{
			const auto& Step = *AsRow(V);
			const bool bBranch = Step.HasField(TEXT("when")) && !Step.HasField(TEXT("do"));
			// Too little of one thing must not hide the rest of the price.
			if ((bRefused || bDry) && bBranch) continue;
			TGuardValue<uint32> Draws(C.Slot, Place(TEXT("step|") + Where));
			if (bBranch)
			{
				FRow Query;
				Query.SetField(TEXT("when"), Step.TryGetField(TEXT("when")));
				if (!C.Run(TEXT("rule_evaluate"), Query)) return false;
				const FString Answer = Str(*C.Output, TEXT("answer"));
				if (Answer == TEXT("unknown")) return C.Fail(TEXT("unknown"));
				bRefused = !Walk(Arr(Step, Answer == TEXT("true") ? TEXT("then") : TEXT("else")), Where, bAuthor);
				if (bRefused && !Commands) return false;
				continue;
			}
			if (Commands)
			{
				static const TSet<FString> Prices = {TEXT("costs"), TEXT("target_costs"), TEXT("opening_costs"), TEXT("window_costs")};
				auto Row = MakeShared<FRow>();
				Row->SetStringField(TEXT("path"), Where);
				Row->SetBoolField(TEXT("cost"), Prices.Contains(Where));
				Row->SetObjectField(TEXT("command"), Clone(Step));
				Commands->Add(MakeShared<FJsonValueObject>(Row));
				if (bRefused || bDry) continue;
				bRefused = bAuthor ? !ESG::Actions(C, {V}) : !C.Run(Str(Step, TEXT("do")), Step);
				continue;
			}
			// A missing main provider must not prevent cancelling a hold owned by someone
			// else. Only the command in use must still match.
			if (const auto* Owners = Obj(*Build, TEXT("handlers")))
			{
				const FString Handler = HandlerKey(Step), Owner = Str(*Owners, Handler);
				if (!Id(Owner) || HandlerOwner(C, Handler) != Owner) return C.Fail(TEXT("handler_changed"));
			}
			if (!C.Run(Str(Step, TEXT("do")), Step)) return false;
		}
		return !bRefused;
	}

	const FRow* FActionRun::GraphOf(const FString& Entry) const
	{
		if (Entry == TEXT("root") || Entry == TEXT("otherwise")) return Obj(*Build, Entry);
		for (const auto& V : Arr(*Build, TEXT("rules"))) if (RuleKey(*AsRow(V)) == Entry) return Obj(*AsRow(V), TEXT("node"));
		return nullptr;
	}

	FString FActionRun::MemoryFor(const FRow& Row) const { return MemoryOf(C, Activation(), Str(Row, TEXT("scope")), Str(Row, TEXT("memory_key"))); }

	// An each points its children at one item after the other.
	static FAim AimOf(const FFrame& F) { return F.Items.IsValidIndex(F.Turn) ? F.Items[F.Turn] : F.Aim; }

	void FActionRun::Push(FBranch& B, const FRow& Node, const FPlace& At, const FAim& Aim, const TSet<FString>& Path)
	{
		FFrame F;
		F.Node = &Node;
		F.At = At;
		F.Address = At.Address(Node);
		F.Aim = Aim;
		F.Path = Path;
		for (const auto& Tag : Arr(Node, TEXT("tags"))) F.Path.Add(Tag->AsString());
		B.Stack.Add(MoveTemp(F));
	}

	void FActionRun::Raise(const FBranch& B, const FFrame& F, const TSharedPtr<FRow>& Contact)
	{
		const FRow& N = *F.Node;
		if (!N.HasField(TEXT("event"))) return;
		FSignal E;
		E.Name = Str(N, TEXT("event"));
		E.Source = Str(N, TEXT("id"));
		E.Address = F.Address;
		E.Target = F.Aim.Target;
		E.TargetGeneration = F.Aim.Epoch;
		E.Generation = B.Generation;
		E.Coefficient = B.Coefficient;
		E.Slot = EdgeOf(N);
		E.Path = F.Path;
		E.Point = Contact ? Contact : F.Aim.Point;
		for (const auto& V : Arr(N, TEXT("carry")))
			if (const auto Carried = B.Values.TryGetField(V->AsString()))
			{
				if (!E.Carry) E.Carry = MakeShared<FRow>();
				E.Carry->SetField(V->AsString(), Carried);
			}
		ShowCues(C, Key, *Build, TEXT("signal"), E.Target, E.Point.Get(), E.Name);
		Signals.Add(MoveTemp(E));
	}

	bool FActionRun::Start(const FString& Entry, const FRow& Graph, const FAim& Aim, int32 Generation, double Coefficient, const TSharedPtr<FRow>& Cause, const FRow* Values)
	{
		auto B = MakeShared<FBranch>();
		B->Entry = Entry;
		B->Generation = Generation;
		B->Coefficient = Coefficient;
		B->Cause = Cause;
		FillEmpty(Graph, B->Values);
		if (Values) B->Values.Values.Append(Values->Values);
		FFrame Above;
		Above.Aim = Aim;
		if (!Sample(TEXT("target"), B->Samples, &Above, &B.Get())) return false;
		Push(*B, Graph, FPlace{Entry}, Aim, {});
		Branches.Add(B);
		return Walk(B);
	}

	bool FActionRun::Walk(const FBranchRef& B)
	{
		B->State = FBranch::EState::Running;
		while (B->Stack.Num() > B->Floor)
		{
			if (!B->Stack.Last().bEntered)
			{
				if (!Enter(B)) return false;
				if (B->State != FBranch::EState::Running) return true;
			}
			else
			{
				if (!Next(*B)) return false;
				if (B->State != FBranch::EState::Running) return true;
			}
		}
		return Finish(B);
	}

	/** The closest step above that a stop means: by its ID or a tag, or the closest one that repeats. */
	static int32 StopAt(const FBranch& B, const FString& Of)
	{
		for (int32 I = B.Stack.Num() - 2; I >= B.Floor; --I)
		{
			const FRow& N = *B.Stack[I].Node;
			const FString Type = Str(N, TEXT("type"));
			if (Of.IsEmpty() ? Type == TEXT("repeat") || Type == TEXT("each") : Str(N, TEXT("id")) == Of || Arr(N, TEXT("tags")).ContainsByPredicate([&](const FValue& Tag) { return Tag->AsString() == Of; })) return I;
		}
		return INDEX_NONE;
	}

	/** This step of the way is over at once. Without one the whole line of work is. */
	void FActionRun::Leave(FBranch& B, int32 Frame)
	{
		B.Stack.SetNum(FMath::Max(Frame + 1, B.Floor));
		if (Frame < B.Floor) return;
		FFrame& F = B.Stack.Last();
		F.Turn = F.Turns;
		F.Ends = 0;
	}

	/** The turns of a loop that nobody has counted. */
	static constexpr int32 Endless = MAX_int32;

	bool FActionRun::Enter(const FBranchRef& Ref)
	{
		FBranch& B = *Ref;
		FFrame& F = B.Stack.Last();
		const FRow& N = *F.Node;
		F.bEntered = true;
		if ((Remaining -= int32(Int(N, TEXT("work"), 1))) < 0) return C.Fail(TEXT("action_budget"));
		const FString Type = Str(N, TEXT("type"));
		if (Type == TEXT("action")) return Action(B);
		if (Type == TEXT("wait")) return Pause(B);
		if (Type == TEXT("group")) return Group(Ref);
		if (Type == TEXT("each")) return Each(B);
		if (Type == TEXT("cycle") || Type == TEXT("weighted")) return Choose(B);
		if (Type == TEXT("signal")) Raise(B, F, nullptr);
		if (Type == TEXT("stop"))
		{
			const auto* Params = Obj(N, TEXT("params"));
			Leave(B, StopAt(B, Params ? Str(*Params, TEXT("of")) : FString()));
			return true;
		}
		if (Type == TEXT("branch"))
		{
			bool bPass = false;
			if (!Test(N.TryGetField(TEXT("when")), B, F, F.Address, bPass)) return false;
			F.bSingle = true;
			F.Child = bPass ? 0 : 1;
		}
		else if (Type == TEXT("periodic"))
		{
			const FString Memory = MemoryFor(N);
			if (Memory.IsEmpty()) return false;
			auto& Visits = Ensure(EditMemory(C, Memory), TEXT("periodic"));
			const int64 Visit = Int(Visits, F.Address) + 1;
			if (Visit > Largest) return C.Fail(TEXT("counter_limit"));
			Visits.SetNumberField(F.Address, Visit);
			F.bSingle = true;
			F.Child = Visit % Int(*Obj(N, TEXT("params")), TEXT("frequency")) == 0 ? 0 : 1;
		}
		else if (Type == TEXT("repeat"))
		{
			FRow Params;
			Params.Values = Obj(N, TEXT("params"))->Values;
			for (auto& Pair : Params.Values) Pair.Value = Clone(Pair.Value);
			if (!Bind(Params, &B, &F, FString())) return false;
			int64 Times = Int(Params, TEXT("times"), -1), Most = 64;
			if (Params.HasField(TEXT("every")))
			{
				const int64 Length = Int(Params, TEXT("ms"), -1);
				F.Every = Int(Params, TEXT("every"));
				if (F.Every < 1 || F.Every > MAX_int32 || (Params.HasField(TEXT("ms")) && (Length < 0 || Length > MAX_int32))) return C.Fail(TEXT("invalid_repeat"));
				F.Since = Clock;
				if (Length >= 0)
				{
					F.Ends = Clock + Length;
					Times = Length / F.Every;
				}
				Most = 1024;
				// With nothing but a beat it goes on until something ends it.
				if (Length < 0 && !Params.HasField(TEXT("times"))) Times = Most = Endless;
			}
			// A count from a value may be zero. It never exceeds what the budget reserved.
			if (Times < 0 || Times > Most) return C.Fail(TEXT("invalid_repeat"));
			F.Turns = int32(Times);
			F.bHeld = Bool(Params, TEXT("held"));
			// Nobody holds the button any more. An action that began without one goes its whole time.
			if (F.bHeld && Activation().HasField(TEXT("held_ms"))) Leave(B, B.Stack.Num() - 1);
		}
		return true;
	}

	bool FActionRun::Next(FBranch& B)
	{
		FFrame& F = B.Stack.Last();
		const FRow& N = *F.Node;
		const auto& Children = Arr(N, TEXT("children"));
		while (F.Turn < F.Turns)
		{
			// A loop with a beat rests before each turn. Then the turn has the visits of a whole plan.
			if (F.Every && !F.Child && F.Outcome.IsEmpty()) return Rest(B, F.Since + (F.Turn + 1) * F.Every);
			int32 Chosen = INDEX_NONE;
			if (F.bSingle)
			{
				Chosen = F.Child;
				F.Turn = F.Turns;
			}
			while (Chosen == INDEX_NONE && F.Child < Children.Num())
			{
				const int32 I = F.Child++;
				const auto& Child = *AsRow(Children[I]);
				if (Child.HasField(TEXT("on")) && Str(Child, TEXT("on")) != F.Outcome) continue;
				if (Str(N, TEXT("type")) == TEXT("group") && !Child.HasField(TEXT("on"))) continue;
				bool bPass = true;
				if (const auto Gate = GateOf(Child))
				{
					FFrame Below;
					Below.Aim = AimOf(F);
					if (!Test(Gate, B, Below, F.At.Below(N, Child).Address(Child), bPass)) return false;
				}
				if (bPass) Chosen = I;
			}
			if (Chosen != INDEX_NONE)
			{
				const auto& Child = *AsRow(Children[Chosen]);
				Push(B, Child, F.At.Below(N, Child), AimOf(F), F.Path);
				return true;
			}
			F.Child = 0;
			if (F.Every) F.Outcome.Reset();
			if (F.Turns != Endless) { ++F.Turn; continue; }
			// The next beat counts from the beginning of this turn. A turn that took longer leaves nothing to make up for.
			F.Since = FMath::Max(F.Since + F.Every, Clock - F.Every);
		}
		// It lasts as long as it says, also when the last turn was earlier.
		if (F.Ends > Clock && F.Outcome.IsEmpty()) return Rest(B, F.Ends);
		// What follows does not need the button. Letting it go now ends nothing.
		if (F.bHeld && Int(Activation(), TEXT("held_until"))) ChangeRow(C, TEXT("activations"), Key).SetBoolField(TEXT("let_go"), true);
		// An action reports its result before its children run, everything else when it is complete.
		const FString Type = Str(N, TEXT("type"));
		if (Type != TEXT("action") && Type != TEXT("signal")) Raise(B, F, nullptr);
		B.Stack.Pop();
		return true;
	}

	bool FActionRun::Action(FBranch& B)
	{
		FFrame& F = B.Stack.Last();
		const FRow& N = *F.Node;
		auto Call = Clone(*Obj(N, TEXT("params")));
		const FAim Aim = F.Aim;
		const FString Purpose = F.Address + TEXT("|") + Aim.Target + TEXT("|") + LexToString(Aim.Epoch) + TEXT("|") + LexToString(B.Generation);
		const FString Unique = DigestText(NextStream(TEXT("unique|") + Purpose), TEXT('u'));
		if (!Bind(*Call, &B, &F, Unique)) return false;
		FitInputs(N, *Call);
		// A repeated delivery needs a key of its own each time.
		if (Str(*Call, TEXT("do")) == TEXT("rule_enqueue") && !Call->HasField(TEXT("delivery"))) Call->SetStringField(TEXT("delivery"), Unique);
		if (!CheckInputs(N, *Call)) return C.Fail(TEXT("invalid_input"));
		// Upgrades can bring a number down to nothing. Then there is nothing to do.
		const bool bNothing = SkipsZero(N, *Call);
		bool bSkip = bNothing;
		if (const auto Shared = N.TryGetField(TEXT("shared")); Shared && (Shared->Type == EJson::String || Shared->AsBool()))
		{
			const FString Field = Shared->Type == EJson::String ? Shared->AsString() : FString(TEXT("amount"));
			const int64 Amount = Int(*Call, Field, MIN_int64);
			if (Amount == MIN_int64) return C.Fail(TEXT("invalid_share"));
			// A loss is divided like a gift.
			const int64 Whole = FMath::Abs(Amount), Share = Whole / Aim.Count + (Aim.Index < Whole % Aim.Count);
			Call->SetNumberField(Field, Amount < 0 ? -Share : Share);
			// Three targets cannot share one unit. The others get nothing instead of a refused command.
			bSkip |= !Share && Aim.Count > 1;
		}
		if (const auto* Outputs = Obj(N, TEXT("outputs")))
			for (const auto& Pair : Outputs->Values) bSkip &= AsRow(Pair.Value)->HasField(TEXT("empty"));
		if (bSkip)
		{
			if (bNothing && Bool(N, TEXT("try"))) F.Outcome = TEXT("done");
			return true;
		}
		if (Commands)
		{
			auto Row = MakeShared<FRow>();
			Row->SetStringField(TEXT("path"), F.Address);
			Row->SetBoolField(TEXT("cost"), F.Path.Contains(TEXT("cost")));
			Row->SetObjectField(TEXT("command"), Clone(*Call));
			Commands->Add(MakeShared<FJsonValueObject>(Row));
		}
		TSharedPtr<FRow> Contact;
		FNode Reply = MakeShared<FRow>();
		auto Do = [&]
		{
			TGuardValue<uint32> Draws(C.Slot, Place(Purpose));
			if (!C.Run(Str(*Call, TEXT("do")), *Call)) return false;
			Reply = C.Output;
			if (N.HasField(TEXT("point_from")))
			{
				const auto* Output = Obj(*Reply, Str(N, TEXT("point_from")));
				if (!ValidPoint(Output)) return C.Fail(TEXT("invalid_event_point"));
				if (B.Cause && Aim.Point && Json(*Output) != Json(*Aim.Point)) return C.Fail(TEXT("event_point_changed"));
				Contact = Clone(*Output);
			}
			return true;
		};
		// A step that only computes keeps its answer and nothing else.
		auto Ask = [&](FString& Refusal)
		{
			bool bAnswered = false;
			C.Attempt([&] { bAnswered = Do(); return false; }, Refusal);
			return bAnswered;
		};
		const bool bValue = Str(N, TEXT("kind")) == TEXT("value");
		if (Bool(N, TEXT("try")))
		{
			FString Refusal;
			const bool bDone = bValue ? Ask(Refusal) : C.Attempt(Do, Refusal);
			// A plan without room and effects that are due first say nothing about this step.
			if (!bDone && (IsNotNow(Refusal, false) || !C.Error.IsEmpty())) return C.Fail(Refusal);
			F.Outcome = bDone ? TEXT("done") : TEXT("refused");
			if (!bDone) return true;
		}
		else if (bValue)
		{
			FString Refusal;
			if (!Ask(Refusal)) return C.Fail(Refusal);
		}
		else if (!Do()) return false;
		if (!CaptureOutputs(N, *Reply, B.Values)) return C.Fail(TEXT("invalid_output"));
		if (N.HasField(TEXT("outcome")))
		{
			F.Outcome = Str(*Reply, Str(N, TEXT("outcome")));
			if (!Arr(N, TEXT("continues")).ContainsByPredicate([&](const FValue& V) { return V->AsString() == F.Outcome; })) return C.Fail(TEXT("invalid_outcome"));
		}
		Raise(B, F, Contact);
		return true;
	}

	bool FActionRun::Choose(FBranch& B)
	{
		FFrame& F = B.Stack.Last();
		const FRow& N = *F.Node;
		const auto& Children = Arr(N, TEXT("children"));
		const bool bCycle = Str(N, TEXT("type")) == TEXT("cycle");
		const FString Fallback = Str(N, TEXT("fallback"));
		TArray<int32> Eligible;
		FList Order;
		uint32 Total = 0;
		int32 Selected = INDEX_NONE;
		for (int32 I = 0; I < Children.Num(); ++I)
		{
			const auto& Child = *AsRow(Children[I]);
			if (!Fallback.IsEmpty() && EdgeOf(Child) == Fallback) { Selected = I; continue; }
			Order.Add(Text(EntryOf(Child)));
			bool bAllowed = true;
			if (const auto Gate = GateOf(Child); Gate && !Test(Gate, B, F, F.At.Below(N, Child).Address(Child), bAllowed)) return false;
			const uint32 Weight = uint32(Int(Child, TEXT("weight"), 1));
			if (!bAllowed || (!bCycle && !Weight)) continue;
			Eligible.Add(I);
			Total += Weight;
		}
		F.bSingle = true;
		if (Eligible.IsEmpty())
		{
			// Without a declared last resort the whole pulse is taken back, with its price.
			if (Selected == INDEX_NONE) return C.Fail(TEXT("empty_choice"));
			F.Child = Selected;
			return true;
		}
		Selected = Eligible[0];
		if (bCycle)
		{
			const FString Key_ = MemoryFor(N);
			if (Key_.IsEmpty()) return false;
			auto& Memory = EditMemory(C, Key_);
			auto& Cycles = Ensure(Memory, TEXT("cycles"));
			auto& Orders = Ensure(Memory, TEXT("orders"));
			const FString Last = Str(Cycles, F.Address);
			const auto Previous = Arr(Orders, F.Address);
			const auto IsLast = [&](const FValue& V) { return V->AsString() == Last; };
			auto EntryAt = [&](int32 I) { return EntryOf(*AsRow(Children[I])); };
			// An older release remembered an added entry by its plain name.
			auto Named = [&](int32 I, const FString& Entry) { return EntryAt(I) == Entry || EdgeOf(*AsRow(Children[I])) == Entry; };
			int32 Current = INDEX_NONE;
			for (int32 I = 0; I < Children.Num() && Current == INDEX_NONE; ++I) if (Named(I, Last)) Current = I;
			const int32 Prior = Previous.IndexOfByPredicate(IsLast);
			if ((Prior == INDEX_NONE || Previous.Num() == 1) && Current != INDEX_NONE)
			{
				for (int32 I : Eligible) if (I > Current) { Selected = I; break; }
			}
			else if (Prior != INDEX_NONE)
				for (int32 Offset = 1; Offset < Previous.Num(); ++Offset)
				{
					const FString Successor = Previous[(Prior + Offset) % Previous.Num()]->AsString();
					const auto* Found = Eligible.FindByPredicate([&](int32 I) { return Named(I, Successor); });
					if (Found) { Selected = *Found; break; }
				}
			Cycles.SetStringField(F.Address, EntryAt(Selected));
			Orders.SetArrayField(F.Address, Order);
		}
		else
		{
			FString Purpose = F.Address + TEXT("|") + F.Aim.Target;
			if (F.Aim.Epoch && Int(Activation(), TEXT("draw_version")) >= 2) Purpose += TEXT("|") + LexToString(F.Aim.Epoch) + TEXT("|") + LexToString(B.Generation);
			int64 Roll = Draw(NextStream(Purpose), Total);
			for (int32 I : Eligible)
				if ((Roll -= Int(*AsRow(Children[I]), TEXT("weight"), 1)) < 0) { Selected = I; break; }
		}
		F.Child = Selected;
		return true;
	}

	bool FActionRun::Each(FBranch& B)
	{
		FFrame& F = B.Stack.Last();
		FRow Params;
		Params.Values = Clone(*Obj(*F.Node, TEXT("params")))->Values;
		// A plain name is a value that an earlier step returned.
		const auto Source = Params.TryGetField(TEXT("set"));
		FString Word;
		if (Source->Type == EJson::String && TokenOf(Source->AsString(), Word) == ERef::None) Params.SetField(TEXT("set"), B.Values.TryGetField(Source->AsString()));
		else if (!Bind(Params, &B, &F, FString())) return false;
		const auto Set = Params.TryGetField(TEXT("set"));
		TArray<FAim> Items;
		auto Add = [&](const FString& Target, int64 Epoch, const FRow* Point)
		{
			auto& Item = Items.AddDefaulted_GetRef();
			Item.Target = Target;
			Item.Epoch = Epoch;
			Item.Point = Point ? TSharedPtr<FRow>(Clone(*Point)) : F.Aim.Point;
			return Id(Target) && Epoch >= 0 && (!Point || ValidPoint(Point));
		};
		bool bValid = Set && (Set->Type == EJson::Array || Set->Type == EJson::Object);
		if (bValid && Set->Type == EJson::Object)
			for (const FString& Target : SortedKeys(*Set->AsObject())) bValid &= Add(Target, Int(*Set->AsObject(), Target, -1), nullptr);
		else if (bValid)
			for (const auto& V : Set->AsArray())
			{
				const auto* Row = AsRow(V);
				bValid &= Row ? Add(Str(*Row, TEXT("target")), Int(*Row, TEXT("generation")), Obj(*Row, TEXT("point"))) : V->Type == EJson::String && Add(V->AsString(), 0, nullptr);
			}
		if (!bValid) return C.Fail(TEXT("invalid_set"));
		const int64 Limit = Int(Params, TEXT("limit"), 16);
		const FString Once = Str(Params, TEXT("once"));
		for (const auto& Item : Items)
		{
			if (F.Items.Num() >= Limit) break;
			if (Bool(Params, TEXT("skip_direct")) && Direct.Contains(Item.Target)) continue;
			if (!Once.IsEmpty())
			{
				// Overlapping areas of one pulse reach everybody at most once.
				auto& Seen = Ensure(Handled, Once);
				if (Seen.HasField(Item.Target)) continue;
				Seen.SetBoolField(Item.Target, true);
			}
			F.Items.Add(Item);
		}
		for (int32 I = 0; I < F.Items.Num(); ++I)
		{
			F.Items[I].Index = I;
			F.Items[I].Count = F.Items.Num();
		}
		F.Turns = F.Items.Num();
		return true;
	}

	bool FActionRun::Pause(FBranch& B)
	{
		FFrame& F = B.Stack.Last();
		FRow Params;
		Params.Values = Clone(*Obj(*F.Node, TEXT("params")))->Values;
		if (!Bind(Params, &B, &F, FString())) return false;
		const int64 Time = Int(Params, TEXT("ms"), Params.HasField(TEXT("ms")) ? -1 : 0);
		if (Time < 0 || Time > MAX_int32) return C.Fail(TEXT("invalid_wait"));
		B.Slot = Str(Params, TEXT("slot"));
		B.Provider = Str(Params, TEXT("provider"));
		return Rest(B, Params.HasField(TEXT("ms")) ? Clock + Time : 0);
	}

	/** Stop here until this time, or until an answer comes. */
	bool FActionRun::Rest(FBranch& B, int64 Until)
	{
		B.Due = Until ? FMath::Max<int64>(1, FMath::Max(Clock, Until)) : 0;
		B.State = FBranch::EState::Waiting;
		auto& S = ChangeRow(C, TEXT("activations"), Key);
		B.Number = Int(S, TEXT("branch_count")) + 1;
		S.SetNumberField(TEXT("branch_count"), B.Number);
		return true;
	}

	bool FActionRun::Group(const FBranchRef& Ref)
	{
		// Members walk now, one after the other. The group itself goes on when all of them are done.
		const int32 Top = Ref->Stack.Num();
		const FRow& N = *Ref->Stack.Last().Node;
		const FPlace Here = Ref->Stack.Last().At;
		const auto* Params = Obj(N, TEXT("params"));
		const bool bAtomic = Params && Str(*Params, TEXT("mode")) == TEXT("atomic");
		if (Params && Params->HasField(TEXT("ms")))
		{
			FRow Bound;
			Bound.Values = Clone(*Params)->Values;
			if (!Bind(Bound, &Ref.Get(), &Ref->Stack.Last(), FString())) return false;
			const int64 Time = Int(Bound, TEXT("ms"), -1);
			if (Time < 1 || Time > MAX_int32) return C.Fail(TEXT("invalid_wait"));
			Ref->Due = Clock + Time;
		}
		TArray<FBranchRef> Members;
		for (const auto& V : Arr(N, TEXT("children")))
		{
			const auto& Child = *AsRow(V);
			if (Child.HasField(TEXT("on"))) continue;
			bool bPass = true;
			const FPlace At = Here.Below(N, Child);
			if (const auto Gate = GateOf(Child); Gate && !Test(Gate, *Ref, Ref->Stack.Last(), At.Address(Child), bPass)) return false;
			if (!bPass) continue;
			auto Member = MakeShared<FBranch>();
			Member->Entry = Ref->Entry;
			Member->Generation = Ref->Generation;
			Member->Coefficient = Ref->Coefficient;
			Member->Cause = Ref->Cause;
			Member->Values.Values = Ref->Values.Values;
			Member->Samples.Values = Ref->Samples.Values;
			Member->Stack = Ref->Stack;
			Member->Floor = Top;
			Member->Parent = Ref;
			Member->Member = EntryOf(Child);
			Push(*Member, Child, At, Ref->Stack.Last().Aim, Ref->Stack.Last().Path);
			Members.Add(Member);
		}
		Ref->Results.Values.Reset();
		Ref->Open = Members.Num();
		Ref->State = FBranch::EState::Joining;
		// Keep the last member from finishing the group while its siblings have not started.
		++Ref->Open;
		for (const auto& Member : Members)
		{
			Branches.Add(Member);
			if (!bAtomic) { if (!Walk(Member)) return false; }
			else if (Str(*Member->Stack.Last().Node, TEXT("type")) != TEXT("wait")) { Member->State = FBranch::EState::Arrived; --Ref->Open; }
			else if (!Enter(Member)) return false;
		}
		if (--Ref->Open) return true;
		if (!Join(Ref, false)) return false;
		return true;
	}

	bool FActionRun::Finish(const FBranchRef& B)
	{
		B->State = FBranch::EState::Done;
		Branches.RemoveAll([&](const FBranchRef& Other) { return &Other.Get() == &B.Get(); });
		const auto Parent = B->Parent;
		if (!Parent) return true;
		auto Result = MakeShared<FRow>();
		for (const auto& Pair : B->Values.Values)
			if (const auto Before = Parent->Values.TryGetField(Pair.Key); !Before || !Same(*Before, *Pair.Value)) Result->SetField(Pair.Key, Pair.Value);
		Parent->Results.SetObjectField(B->Member, Result);
		if (--Parent->Open > 0) return true;
		return Join(Parent.ToSharedRef(), false) && Walk(Parent.ToSharedRef());
	}

	static bool IsBelow(const FBranch& B, const FBranch& Ancestor)
	{
		for (auto Up = B.Parent; Up; Up = Up->Parent) if (Up.Get() == &Ancestor) return true;
		return false;
	}
	void FActionRun::Forget(const FBranch& Ancestor)
	{
		Branches.RemoveAll([&](const FBranchRef& B) { return IsBelow(*B, Ancestor); });
	}

	static FString ReduceOf(const FRow& N, const FString& Name)
	{
		const auto* Outputs = Obj(N, TEXT("outputs"));
		const auto* Port = Outputs ? Obj(*Outputs, Name) : nullptr;
		if (!Port && Obj(N, TEXT("answer")) && Str(*Obj(N, TEXT("params")), TEXT("result")) == Name) Port = Obj(N, TEXT("answer"));
		if (Port) return Str(*Port, TEXT("reduce"));
		for (const auto& V : Arr(N, TEXT("children")))
			if (const FString Found = ReduceOf(*AsRow(V), Name); !Found.IsEmpty()) return Found;
		return {};
	}

	bool FActionRun::Join(const FBranchRef& Parent, bool bTimeout)
	{
		const FRow& N = *Parent->Stack.Last().Node;
		const auto* Params = Obj(N, TEXT("params"));
		TArray<FBranchRef> Members;
		for (const auto& B : Branches) if (B->Parent.Get() == &Parent.Get()) Members.Add(B);
		if (Members.Num() && !bTimeout && Params && Str(*Params, TEXT("mode")) == TEXT("atomic"))
		{
			// An answer that did not come ends the group. A plain timer is done when its time is over.
			for (const auto& Member : Members)
			{
				const auto& First = Member->Stack.Last();
				const auto* Wait = Obj(*First.Node, TEXT("params"));
				bTimeout |= First.Outcome == TEXT("timeout") && Wait && Wait->HasField(TEXT("slot"));
			}
			if (!bTimeout)
			{
				// Every answer has arrived. Now all commands run in declared order, all or none.
				Parent->Open = Members.Num() + 1;
				for (const auto& Member : Members) if (!Walk(Member)) return false;
			}
		}
		if (bTimeout) Forget(*Parent);
		const auto Before = Parent->Values.Values;
		for (const auto& V : Arr(N, TEXT("children")))
		{
			const auto* Result = Obj(Parent->Results, EntryOf(*AsRow(V)));
			if (!Result) continue;
			for (const auto& Pair : Result->Values)
			{
				// Members that add to the same sum or list started from the same value. Put their parts together.
				const auto* Base = Before.Find(Pair.Key);
				const auto Now = Parent->Values.TryGetField(Pair.Key);
				const FString Reduce = Base && Now ? ReduceOf(N, FString(*Pair.Key)) : FString();
				if (Reduce == TEXT("sum")) Parent->Values.SetNumberField(Pair.Key, Now->AsNumber() + Pair.Value->AsNumber() - (*Base)->AsNumber());
				else if (Reduce == TEXT("list"))
				{
					FList Items = Now->AsArray();
					const auto& Added = Pair.Value->AsArray();
					for (int32 I = (*Base)->AsArray().Num(); I < Added.Num(); ++I) Items.Add(Added[I]);
					if (Items.Num() > 192) return C.Fail(TEXT("invalid_output"));
					Parent->Values.SetArrayField(Pair.Key, Items);
				}
				else Parent->Values.SetField(Pair.Key, Pair.Value);
			}
		}
		Parent->Results.Values.Reset();
		Parent->Stack.Last().Outcome = bTimeout ? TEXT("timeout") : TEXT("done");
		Parent->Due = Parent->Open = 0;
		Parent->State = FBranch::EState::Running;
		return true;
	}

	bool FActionRun::Alone(TFunctionRef<bool()> Body, FString& Refusal)
	{
		const int32 Raised = Signals.Num(), Listed = Commands ? Commands->Num() : 0;
		const auto Open = Branches;
		const auto Seen = Clone(Handled);
		if (C.Attempt(Body, Refusal)) return true;
		Signals.SetNum(Raised);
		Branches = Open;
		Handled.Values = Seen->Values;
		if (Commands) Commands->SetNum(Listed);
		return false;
	}

	const FRow* RuleOf(const FRow& Build, const FRow& Job)
	{
		if (const auto* Rule = Obj(Job, TEXT("rule"))) return Rule;
		const FString Wanted = Str(Job, TEXT("rule_key"));
		for (const auto& V : Arr(Build, TEXT("rules"))) if (RuleKey(*AsRow(V)) == Wanted) return AsRow(V);
		return nullptr;
	}

	FNode CauseOf(const FRow& Job)
	{
		auto Context = MakeShared<FRow>();
		for (const auto* Field : {TEXT("activation"), TEXT("issuer"), TEXT("action"), TEXT("signal"), TEXT("target"), TEXT("target_generation"),
			TEXT("pulse"), TEXT("generation"), TEXT("rule_key"), TEXT("source"), TEXT("slot"), TEXT("occurrence"),
			TEXT("coefficient"), TEXT("incoming"), TEXT("eligible"), TEXT("draw"), TEXT("draw_version"), TEXT("event_point"), TEXT("carry"),
			TEXT("event_id"), TEXT("origin_seq")})
			if (Job.HasField(Field)) Context->SetField(Field, Job.TryGetField(Field));
		return Context;
	}

	bool FActionRun::Queue(const FRow& Rule, const FSignal& E, const TSharedRef<FRow>& Cause)
	{
		if (--Remaining < 0) return C.Fail(TEXT("action_budget"));
		auto& S = ChangeRow(C, TEXT("activations"), Key);
		auto& Jobs = Ensure(S, TEXT("outbox"));
		if (Jobs.Values.Num() >= 64) return C.Fail(TEXT("reaction_limit"));
		const int64 Event = Int(S, TEXT("queued")) + 1;
		S.SetNumberField(TEXT("queued"), Event);
		const auto* Rules = Obj(*C.Root, TEXT("rules"));
		const int64 Sequence = (Rules ? Int(*Rules, TEXT("seq")) : 0) + C.Events.Num() + 1;
		auto& Job = Ensure(Jobs, LexToString(Event));
		Job.Values = Cause->Values;
		Job.SetNumberField(TEXT("seq"), Sequence);
		Job.SetNumberField(TEXT("origin_seq"), Sequence);
		Job.SetNumberField(TEXT("event_id"), Event);
		C.Emit(TEXT("dynamic_trigger_queued"), Job);
		if (Origin != LexToString(Pulse)) Job.SetStringField(TEXT("origin"), Origin);
		Job.SetNumberField(TEXT("queued_at"), Clock);
		Job.SetStringField(TEXT("stream"), NextStream(TEXT("deferred|") + RuleKey(Rule) + TEXT("|") + E.Address + TEXT("|") + E.Target + TEXT("|") + LexToString(E.TargetGeneration)));
		auto& Budget = Ensure(Ensure(S, TEXT("budgets")), Origin);
		Budget.SetNumberField(TEXT("pending"), Int(Budget, TEXT("pending")) + 1);
		return true;
	}

	bool FActionRun::Drain()
	{
		const int64 Version = Int(Activation(), TEXT("draw_version"), 1);
		for (int32 I = 0; I < Signals.Num(); ++I)
		{
			const FSignal E = Signals[I]; // A reaction can grow the queue.
			for (const auto& V : Arr(*Build, TEXT("rules")))
			{
				const auto& Rule = *AsRow(V);
				if (!Hears(*Build, Rule, E)) continue;
				const FString RuleName = RuleKey(Rule), Memory = MemoryFor(Rule);
				if (Memory.IsEmpty()) return false;
				auto Cause = MakeShared<FRow>();
				Cause->SetStringField(TEXT("activation"), Key);
				Cause->SetStringField(TEXT("issuer"), C.Issuer);
				Cause->SetStringField(TEXT("action"), Str(Activation(), TEXT("action")));
				Cause->SetStringField(TEXT("signal"), E.Name);
				Cause->SetStringField(TEXT("source"), E.Source);
				Cause->SetStringField(TEXT("slot"), E.Slot);
				Cause->SetStringField(TEXT("target"), E.Target);
				Cause->SetStringField(TEXT("rule_key"), RuleName);
				Cause->SetStringField(TEXT("occurrence"), E.Address);
				Cause->SetNumberField(TEXT("pulse"), Pulse);
				Cause->SetNumberField(TEXT("generation"), E.Generation + 1);
				Cause->SetNumberField(TEXT("target_generation"), E.TargetGeneration);
				Cause->SetNumberField(TEXT("incoming"), E.Coefficient);
				if (E.Point) Cause->SetObjectField(TEXT("event_point"), E.Point);
				if (E.Carry) Cause->SetObjectField(TEXT("carry"), E.Carry);
				FAim Aim;
				Aim.Target = E.Target;
				Aim.Epoch = E.TargetGeneration;
				Aim.Point = E.Point;
				const double Chance = FMath::Clamp(Num(Rule, TEXT("chance"), 1.) * E.Coefficient, 0., 1.);
				const TCHAR* Outcome = TEXT("fired");
				int64 Count = 0, Roll = -1;
				bool bPass = true, bUnknown = false;
				if (Rule.HasField(TEXT("when")))
				{
					FBranch Listener;
					Listener.Cause = Cause;
					if (E.Carry) Listener.Values.Values = E.Carry->Values;
					FFrame Frame;
					Frame.Aim = Aim;
					// A reaction to something unknown does not happen. It neither counts nor stops the action.
					if (!Test(Rule.TryGetField(TEXT("when")), Listener, Frame, RuleName + TEXT("|") + E.Address, bPass, &bUnknown)) return false;
				}
				if (!bPass) Outcome = bUnknown ? TEXT("unknown") : TEXT("condition");
				else
				{
					auto& Saved = Ensure(Ensure(EditMemory(C, Memory), TEXT("reactions")), RuleName);
					Count = Int(Saved, TEXT("count")) + 1;
					if (Count > Largest) return C.Fail(TEXT("counter_limit"));
					Saved.SetNumberField(TEXT("count"), Count);
					if (Count % Int(Rule, TEXT("frequency"), 1)) Outcome = TEXT("frequency");
					else if (Clock < Int(Saved, TEXT("next"))) Outcome = TEXT("cooldown");
					else
					{
						const FString Purpose = RuleName + TEXT("|") + E.Address + TEXT("|") + E.Target + TEXT("|") + LexToString(E.TargetGeneration) + TEXT("|") + LexToString(E.Generation);
						Roll = Draw(NextStream(Version >= 2 ? Purpose : RuleName + TEXT("|") + E.Target));
						if (Roll >= Chance * 1000000.) Outcome = TEXT("miss");
						else Saved.SetNumberField(TEXT("next"), Clock + Int(Rule, TEXT("cooldown")));
					}
				}
				const double Factor = Num(Rule, TEXT("factor"), 1.);
				if (bTrace && Trace.Num() < 32)
				{
					auto Row = MakeShared<FRow>();
					Row->SetStringField(TEXT("rule"), RuleName);
					Row->SetStringField(TEXT("event"), E.Name);
					Row->SetStringField(TEXT("address"), E.Address);
					Row->SetStringField(TEXT("source"), E.Source);
					if (E.Point) Row->SetObjectField(TEXT("event_point"), E.Point);
					Row->SetStringField(TEXT("target"), E.Target);
					Row->SetNumberField(TEXT("target_generation"), E.TargetGeneration);
					Row->SetNumberField(TEXT("generation"), E.Generation);
					Row->SetNumberField(TEXT("eligible"), Count);
					Row->SetNumberField(TEXT("chance"), Chance);
					Row->SetStringField(TEXT("outcome"), Outcome);
					Row->SetStringField(TEXT("slot"), E.Slot);
					Row->SetNumberField(TEXT("incoming"), E.Coefficient);
					Row->SetNumberField(TEXT("outgoing"), E.Coefficient * Factor);
					Row->SetNumberField(TEXT("draw_version"), Version);
					if (Roll >= 0) Row->SetNumberField(TEXT("draw"), Roll);
					Trace.Add(MakeShared<FJsonValueObject>(Row));
				}
				else if (bTrace) bTruncated = true;
				if (FCString::Strcmp(Outcome, TEXT("fired")) != 0) continue;
				Cause->SetNumberField(TEXT("coefficient"), E.Coefficient * Factor);
				Cause->SetNumberField(TEXT("eligible"), Count);
				Cause->SetNumberField(TEXT("draw"), Roll);
				Cause->SetNumberField(TEXT("draw_version"), Version);
				if (Bool(Rule, TEXT("defer")))
				{
					if (!Queue(Rule, E, Cause)) return false;
				}
				else if (!Start(RuleName, *Obj(Rule, TEXT("node")), Aim, E.Generation + 1, E.Coefficient * Factor, Cause, E.Carry.Get())) return false;
			}
		}
		Signals.Reset();
		return true;
	}

	const FAim* FActionRun::TargetOf(const FBranch& Branch) const
	{
		const FBranch* Top = &Branch;
		while (Top->Parent) Top = Top->Parent.Get();
		return Top->Entry == TEXT("root") ? &Top->Stack[0].Aim : nullptr;
	}
	static bool IsSame(const FAim* Aim, const FAim& Target) { return Aim && Aim->Epoch == Target.Epoch && Aim->Target.Equals(Target.Target, ESearchCase::CaseSensitive); }
	bool FActionRun::IsWaiting(const FAim& Target) const { return Branches.ContainsByPredicate([&](const FBranchRef& B) { return IsSame(TargetOf(*B), Target); }); }
	void FActionRun::Drop(const FAim& Target)
	{
		TArray<FBranchRef> Left;
		for (const auto& B : Branches) if (!IsSame(TargetOf(*B), Target)) Left.Add(B);
		Branches = MoveTemp(Left);
	}

	int32 FActionRun::Waiting() const { return Branches.Num(); }
	FBranch* FActionRun::Find(int64 Number)
	{
		for (const auto& B : Branches) if (B->Number == Number) return &B.Get();
		return nullptr;
	}

	static void WriteAim(FRow& Row, const FAim& Aim)
	{
		Row.SetStringField(TEXT("target"), Aim.Target);
		if (Aim.Epoch) Row.SetNumberField(TEXT("generation"), Aim.Epoch);
		if (Aim.Index) Row.SetNumberField(TEXT("index"), Aim.Index);
		if (Aim.Count != 1) Row.SetNumberField(TEXT("count"), Aim.Count);
		if (Aim.Point) Row.SetObjectField(TEXT("point"), Clone(*Aim.Point));
	}
	static FAim ReadAim(const FRow& Row)
	{
		FAim Aim;
		Aim.Target = Str(Row, TEXT("target"));
		Aim.Epoch = Int(Row, TEXT("generation"));
		Aim.Index = int32(Int(Row, TEXT("index")));
		Aim.Count = int32(FMath::Max<int64>(1, Int(Row, TEXT("count"), 1)));
		if (const auto* Point = Obj(Row, TEXT("point"))) Aim.Point = Clone(*Point);
		return Aim;
	}

	// Every step is saved under its address, never under its position in a list.
	static FNode WriteFrame(const FFrame& F)
	{
		auto Row = MakeShared<FRow>();
		Row->SetStringField(TEXT("at"), F.Address);
		const auto& Children = Arr(*F.Node, TEXT("children"));
		if (Children.IsValidIndex(F.Child)) Row->SetStringField(TEXT("next"), F.At.Below(*F.Node, *AsRow(Children[F.Child])).Address(*AsRow(Children[F.Child])));
		if (F.Turn) Row->SetNumberField(TEXT("turn"), F.Turn);
		if (F.Turns != 1) Row->SetNumberField(TEXT("turns"), F.Turns);
		if (F.bSingle) Row->SetBoolField(TEXT("single"), true);
		if (F.Every) Row->SetNumberField(TEXT("every"), F.Every);
		if (F.Since) Row->SetNumberField(TEXT("since"), F.Since);
		if (F.Ends) Row->SetNumberField(TEXT("ends"), F.Ends);
		if (F.bHeld) Row->SetBoolField(TEXT("held"), true);
		// The member of a group that waits for the others has not begun.
		if (!F.bEntered) Row->SetBoolField(TEXT("ahead"), true);
		if (!F.Outcome.IsEmpty()) Row->SetStringField(TEXT("outcome"), F.Outcome);
		WriteAim(Ensure(*Row, TEXT("aim")), F.Aim);
		if (F.Items.Num())
		{
			FList Items;
			for (const auto& Item : F.Items)
			{
				auto Aim = MakeShared<FRow>();
				WriteAim(*Aim, Item);
				Items.Add(MakeShared<FJsonValueObject>(Aim));
			}
			Row->SetArrayField(TEXT("items"), Items);
		}
		return Row;
	}

	static bool ReadFrame(const FRow& Row, const FRow& Graph, const FString& Entry, FBranch& B)
	{
		const FString Address = Str(Row, TEXT("at"));
		FFrame F;
		if (B.Stack.IsEmpty())
		{
			F.Node = &Graph;
			F.At = FPlace{Entry};
		}
		else
		{
			const auto& Above = B.Stack.Last();
			F.Path = Above.Path;
			for (const auto& V : Arr(*Above.Node, TEXT("children")))
				if (const FPlace At = Above.At.Below(*Above.Node, *AsRow(V)); At.Address(*AsRow(V)) == Address)
				{
					F.Node = AsRow(V);
					F.At = At;
					break;
				}
		}
		if (!F.Node || F.At.Address(*F.Node) != Address) return false;
		F.Address = Address;
		for (const auto& Tag : Arr(*F.Node, TEXT("tags"))) F.Path.Add(Tag->AsString());
		const auto& Children = Arr(*F.Node, TEXT("children"));
		F.Child = Children.Num();
		if (Row.HasField(TEXT("next")))
			F.Child = Children.IndexOfByPredicate([&](const FValue& V) { return F.At.Below(*F.Node, *AsRow(V)).Address(*AsRow(V)) == Str(Row, TEXT("next")); });
		if (F.Child == INDEX_NONE) return false;
		F.Turn = int32(Int(Row, TEXT("turn")));
		F.Turns = int32(Int(Row, TEXT("turns"), 1));
		F.bSingle = Bool(Row, TEXT("single"));
		F.Every = Int(Row, TEXT("every"));
		F.Since = Int(Row, TEXT("since"));
		F.Ends = Int(Row, TEXT("ends"));
		F.bHeld = Bool(Row, TEXT("held"));
		F.Outcome = Str(Row, TEXT("outcome"));
		F.bEntered = !Bool(Row, TEXT("ahead"));
		if (const auto* Aim = Obj(Row, TEXT("aim"))) F.Aim = ReadAim(*Aim);
		for (const auto& V : Arr(Row, TEXT("items"))) if (AsRow(V)) F.Items.Add(ReadAim(*AsRow(V)));
		B.Stack.Add(MoveTemp(F));
		return true;
	}

	static const TCHAR* States[] = {TEXT("running"), TEXT("waiting"), TEXT("joining"), TEXT("arrived"), TEXT("done")};

	FString OriginOf(const FRow& Job) { return Str(Job, TEXT("origin"), LexToString(Int(Job, TEXT("pulse")))); }

	void CloseBudgets(FRow& S, const FRow& Build)
	{
		TSet<FString> Origins, Pulses;
		for (const TCHAR* Open : {TEXT("runs"), TEXT("outbox")})
			if (const auto* Rows = Obj(S, Open))
				for (const auto& Pair : Rows->Values)
				{
					Origins.Add(OriginOf(*AsRow(Pair.Value)));
					Pulses.Add(LexToString(Int(*AsRow(Pair.Value), TEXT("pulse"))));
				}
		// The world may still answer one of the last pulses.
		const auto* Reports = Obj(Build, TEXT("signals"));
		const int64 Since = Reports && Reports->Values.Num() ? Int(S, TEXT("ordinal")) - 8 : MAX_int64;
		auto Clean = [&](const TCHAR* Field, TFunctionRef<bool(const FString&)> Keep)
		{
			if (!Obj(S, Field)) return;
			auto& Rows = Ensure(S, Field);
			for (const FString& Name : SortedKeys(Rows)) if (!Keep(Name)) Rows.RemoveField(Name);
			if (Rows.Values.IsEmpty()) S.RemoveField(Field);
		};
		Clean(TEXT("budgets"), [&](const FString& Name) { return Origins.Contains(Name); });
		Clean(TEXT("areas"), [&](const FString& Name) { return Pulses.Contains(Name) || FCString::Atoi64(*Name) > Since; });
	}

	static bool SkipsDirect(const FRow& N)
	{
		const auto* Params = Obj(N, TEXT("params"));
		return (Params && Bool(*Params, TEXT("skip_direct"))) || Arr(N, TEXT("children")).ContainsByPredicate([](const FValue& V) { return AsRow(V) && SkipsDirect(*AsRow(V)); });
	}
	void FActionRun::LoadAreas()
	{
		const auto* Areas = Obj(Activation(), TEXT("areas"));
		const auto* Area = Areas ? Obj(*Areas, LexToString(Pulse)) : nullptr;
		if (!Area) return;
		if (const auto* Kept = Obj(*Area, TEXT("handled"))) Handled.Values = Clone(*Kept)->Values;
		for (const auto& V : Arr(*Area, TEXT("direct"))) Direct.Add(V->AsString());
	}

	void FActionRun::Save()
	{
		auto& S = ChangeRow(C, TEXT("activations"), Key);
		const bool bDirect = Direct.Num() && (SkipsDirect(*Obj(*Build, TEXT("root"))) || Arr(*Build, TEXT("rules")).ContainsByPredicate([](const FValue& V) { return SkipsDirect(*Obj(*AsRow(V), TEXT("node"))); }));
		if (bDirect || Handled.Values.Num())
		{
			// One list for the whole pulse. Its reactions and its waits all look at the same one.
			auto& Area = Ensure(Ensure(S, TEXT("areas")), LexToString(Pulse));
			if (Handled.Values.Num()) Area.SetObjectField(TEXT("handled"), Clone(Handled));
			FList Names;
			for (const FString& Target : Direct) Names.Add(MakeShared<FJsonValueString>(Target));
			if (bDirect) Area.SetArrayField(TEXT("direct"), Names);
		}
		auto& Rows = Ensure(S, TEXT("branches"));
		for (const FString& Number : SortedKeys(Rows)) if (Str(*Obj(Rows, Number), TEXT("run")) == Name) Rows.RemoveField(Number);
		auto& Runs = Ensure(S, TEXT("runs"));
		if (Branches.IsEmpty())
		{
			Runs.RemoveField(Name);
			if (Rows.Values.IsEmpty()) S.RemoveField(TEXT("branches"));
			if (Runs.Values.IsEmpty()) S.RemoveField(TEXT("runs"));
		}
		else
		{
			auto Row = MakeShared<FRow>();
			Row->SetStringField(TEXT("stream"), Stream);
			Row->SetNumberField(TEXT("pulse"), Pulse);
			if (Origin != LexToString(Pulse)) Row->SetStringField(TEXT("origin"), Origin);
			if (Samples.Values.Num()) Row->SetObjectField(TEXT("samples"), Clone(Samples));
			auto& Draws = Ensure(*Row, TEXT("draws"));
			for (const auto& Pair : Ordinals) Draws.SetNumberField(Pair.Key, Pair.Value);
			Runs.SetObjectField(Name, Row);
			// A group that waits for its members has no number of its own yet.
			for (const auto& B : Branches)
				if (!B->Number)
				{
					B->Number = Int(S, TEXT("branch_count")) + 1;
					S.SetNumberField(TEXT("branch_count"), B->Number);
				}
			for (const auto& B : Branches)
			{
				auto& Out = Ensure(Rows, LexToString(B->Number));
				Out.Values.Reset();
				Out.SetStringField(TEXT("run"), Name);
				Out.SetStringField(TEXT("entry"), B->Entry);
				Out.SetStringField(TEXT("state"), States[int32(B->State)]);
				Out.SetNumberField(TEXT("generation"), B->Generation);
				Out.SetNumberField(TEXT("coefficient"), B->Coefficient);
				if (B->Values.Values.Num()) Out.SetObjectField(TEXT("values"), Clone(B->Values));
				if (B->Samples.Values.Num()) Out.SetObjectField(TEXT("samples"), Clone(B->Samples));
				if (B->Cause) Out.SetObjectField(TEXT("cause"), Clone(*B->Cause));
				if (!B->Slot.IsEmpty()) Out.SetStringField(TEXT("slot"), B->Slot);
				if (!B->Provider.IsEmpty()) Out.SetStringField(TEXT("provider"), B->Provider);
				if (B->Due) Out.SetNumberField(TEXT("due"), B->Due);
				if (B->Parent)
				{
					Out.SetNumberField(TEXT("parent"), B->Parent->Number);
					Out.SetStringField(TEXT("member"), B->Member);
					Out.SetNumberField(TEXT("floor"), B->Floor);
				}
				if (B->Open) Out.SetNumberField(TEXT("open"), B->Open);
				if (B->Results.Values.Num()) Out.SetObjectField(TEXT("results"), Clone(B->Results));
				FList Frames;
				for (const auto& F : B->Stack) Frames.Add(MakeShared<FJsonValueObject>(WriteFrame(F)));
				Out.SetArrayField(TEXT("frames"), Frames);
			}
		}
		// The visits that are left belong to the pulse. Its reactions and its waits share them.
		Ensure(Ensure(S, TEXT("budgets")), Origin).SetNumberField(TEXT("remaining"), Remaining);
		CloseBudgets(S, *Build);
	}

	bool FActionRun::Load(const FString& RunName)
	{
		const auto& S = Activation();
		const auto* Runs = Obj(S, TEXT("runs"));
		const auto* Row = Runs ? Obj(*Runs, RunName) : nullptr;
		const auto* Rows = Obj(S, TEXT("branches"));
		if (!Row || !Rows) return C.Fail(TEXT("stale_callback"));
		Name = RunName;
		Stream = Str(*Row, TEXT("stream"));
		Pulse = Int(*Row, TEXT("pulse"));
		Origin = OriginOf(*Row);
		bTrace = Bool(S, TEXT("trace"));
		if (const auto* Kept = Obj(*Row, TEXT("samples"))) Samples.Values = Clone(*Kept)->Values;
		LoadAreas();
		if (const auto* Draws = Obj(*Row, TEXT("draws"))) for (const auto& Pair : Draws->Values) Ordinals.Add(FString(*Pair.Key), int32(Pair.Value->AsNumber()));
		const auto* Budgets = Obj(S, TEXT("budgets"));
		const auto* Budget = Budgets ? Obj(*Budgets, Origin) : nullptr;
		Remaining = Budget ? int32(FMath::Clamp<int64>(Int(*Budget, TEXT("remaining")), 0, 192)) : 0;
		TArray<int64> Numbers;
		for (const auto& Pair : Rows->Values) if (Str(*AsRow(Pair.Value), TEXT("run")) == RunName) Numbers.Add(FCString::Atoi64(*Pair.Key));
		Numbers.Sort();
		for (const int64 Number : Numbers)
		{
			const auto& In = *Obj(*Rows, LexToString(Number));
			auto B = MakeShared<FBranch>();
			B->Number = Number;
			B->Entry = Str(In, TEXT("entry"));
			B->Generation = int32(Int(In, TEXT("generation")));
			B->Coefficient = Num(In, TEXT("coefficient"), 1.);
			for (int32 I = 0; I < UE_ARRAY_COUNT(States); ++I) if (Str(In, TEXT("state")) == States[I]) B->State = FBranch::EState(I);
			if (const auto* Kept = Obj(In, TEXT("values"))) B->Values.Values = Clone(*Kept)->Values;
			if (const auto* Kept = Obj(In, TEXT("samples"))) B->Samples.Values = Clone(*Kept)->Values;
			if (const auto* Kept = Obj(In, TEXT("results"))) B->Results.Values = Clone(*Kept)->Values;
			if (const auto* Kept = Obj(In, TEXT("cause"))) B->Cause = Clone(*Kept);
			B->Slot = Str(In, TEXT("slot"));
			B->Provider = Str(In, TEXT("provider"));
			B->Due = Int(In, TEXT("due"));
			B->Floor = int32(Int(In, TEXT("floor")));
			B->Open = int32(Int(In, TEXT("open")));
			B->Member = Str(In, TEXT("member"));
			const auto* Graph = GraphOf(B->Entry);
			if (!Graph) return C.Fail(TEXT("invalid_branch"));
			for (const auto& V : Arr(In, TEXT("frames"))) if (!AsRow(V) || !ReadFrame(*AsRow(V), *Graph, B->Entry, *B)) return C.Fail(TEXT("invalid_branch"));
			if (B->Stack.IsEmpty()) return C.Fail(TEXT("invalid_branch"));
			Branches.Add(B);
		}
		for (const auto& B : Branches)
			if (const int64 Parent = Int(*Obj(*Rows, LexToString(B->Number)), TEXT("parent")))
				for (const auto& Other : Branches) if (Other->Number == Parent) B->Parent = Other;
		return true;
	}

	bool FActionRun::Answer(FBranch& Waiting, const FValue& Given)
	{
		const FRow& N = *Waiting.Stack.Last().Node;
		if (Waiting.State != FBranch::EState::Waiting) return C.Fail(TEXT("stale_callback"));
		FRow Contract;
		if (const auto Result = Obj(N, TEXT("params"))->TryGetField(TEXT("result"))) Contract.SetField(TEXT("result"), Result);
		if (const auto Port = N.TryGetField(TEXT("answer"))) Contract.SetField(TEXT("answer"), Port);
		return CaptureAnswer(Contract, Given, Waiting.Values) || C.Fail(TEXT("invalid_callback"));
	}

	bool FActionRun::Resume(FBranch& Waiting, const FString& Outcome)
	{
		const auto* Found = Branches.FindByPredicate([&](const FBranchRef& Other) { return &Other.Get() == &Waiting; });
		if (!Found) return C.Fail(TEXT("stale_callback"));
		const FBranchRef B = *Found;
		FFrame& F = B->Stack.Last();
		if (B->State != FBranch::EState::Waiting) return C.Fail(TEXT("stale_callback"));
		if (Outcome == TEXT("timeout") && !bAgain) Clock = B->Due;
		F.Outcome = Outcome;
		F.Child = 0;
		// Every turn of a loop with a beat is settled by itself, so it may do as much as a pulse.
		if (F.Every) Remaining = 192;
		B->Slot.Reset();
		B->Provider.Reset();
		B->Due = 0;
		const auto Parent = B->Parent;
		const auto* Params = Parent ? Obj(*Parent->Stack.Last().Node, TEXT("params")) : nullptr;
		if (!Params || Str(*Params, TEXT("mode")) != TEXT("atomic")) return Walk(B);
		// The answer is kept. Nothing of the group happens before the last one is here.
		B->State = FBranch::EState::Arrived;
		if (--Parent->Open > 0) return true;
		return Join(Parent.ToSharedRef(), false) && Walk(Parent.ToSharedRef());
	}

	/** The first step of its own way that lasts as long as the button is down. */
	static int32 HeldFrame(const FBranch& B)
	{
		for (int32 I = B.Floor; I < B.Stack.Num(); ++I) if (B.Stack[I].bHeld) return I;
		return INDEX_NONE;
	}

	int64 HeldBranch(const FRow& S)
	{
		int64 First = 0;
		if (const auto* Rows = Obj(S, TEXT("branches")))
			for (const auto& Pair : Rows->Values)
			{
				const auto& Row = *AsRow(Pair.Value);
				const auto& Frames = Arr(Row, TEXT("frames"));
				for (int32 I = int32(Int(Row, TEXT("floor"))); I < Frames.Num(); ++I)
					if (const int64 Number = FCString::Atoi64(*Pair.Key); AsRow(Frames[I]) && Bool(*AsRow(Frames[I]), TEXT("held")) && (!First || Number < First)) First = Number;
			}
		return First;
	}

	bool FActionRun::Release(FBranch& Held)
	{
		for (const auto& B : TArray<FBranchRef>(Branches))
			if (&B.Get() == &Held)
			{
				const int32 Frame = HeldFrame(Held);
				if (Frame == INDEX_NONE) break;
				// What still waits inside of it ends here, the open members of a group too.
				Forget(Held);
				B->Slot.Reset();
				B->Provider.Reset();
				B->Due = 0;
				B->Open = 0;
				B->Results.Values.Reset();
				Leave(*B, Frame);
				return Walk(B);
			}
		return C.Fail(TEXT("stale_callback"));
	}

	bool FActionRun::Expire(FBranch& Group_)
	{
		for (const auto& B : TArray<FBranchRef>(Branches))
			if (&B.Get() == &Group_)
			{
				if (!bAgain) Clock = B->Due;
				return Join(B, true) && Walk(B);
			}
		return C.Fail(TEXT("stale_callback"));
	}
}
