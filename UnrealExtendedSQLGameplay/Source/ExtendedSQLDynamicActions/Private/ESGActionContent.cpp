// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"

// Actions and modifiers of the Gameplay editor. An author writes a list of steps, and here it becomes the graph that
// Dynamic Actions runs. Every step keeps its ID and its tags. It gets a few more, so that an upgrade finds it in the words
// of its author: "step" for all of them, "step_give" for its kind, and "did_swing" for each tag that a reaction waits for.
namespace ESG::Content::Actions
{
	/** Whoever cannot pay in the middle of an action ends the closest step with this tag: what is held, or all of it. */
	static const TCHAR* Ends = TEXT("step_ends");
	/** A weight is a whole number in the runtime. An author may write 0.5. */
	static constexpr double Weights = 1000;

	static void Tag(FRow& N, const FString& Name)
	{
		FList Tags = Arr(N,TEXT("tags"));
		if (!Tags.ContainsByPredicate([&](const FValue& V) { return V->AsString() == Name; })) Tags.Add(MakeShared<FJsonValueString>(Name));
		N.SetArrayField(TEXT("tags"),Tags);
	}
	/** Those names that are not there yet, each of them once. */
	static void Join(FList& Out, std::initializer_list<FString> All)
	{
		for (const FString& Name : All)
			if (!Name.IsEmpty() && !Out.ContainsByPredicate([&](const FValue& V) { return V->AsString() == Name; })) Out.Add(MakeShared<FJsonValueString>(Name));
	}
	static FList Names(std::initializer_list<FString> All)
	{
		FList Out;
		Join(Out,All);
		return Out;
	}

	struct FProgram
	{
		FScribe& S;
		/** Steps of a modifier. Their numbers may follow its stacks, and nobody knows here where they will stand. */
		const bool bAdded;
		/** Time has passed since the action began, so what came before is done. */
		bool bLate;
		/** Something lasts as long as the button is down. */
		bool bHeld = false;
		/** The last step that has looked for targets. */
		const FRow* Finder = nullptr;
		/** The place of the present step in the graph, as a refusal names it. */
		FString Address;
		FVoice Voice;

		FProgram(FScribe& InS, bool bInAdded, const FString& Base) : S(InS), bAdded(bInAdded), bLate(bInAdded), Address(Base)
		{
			Voice.Who = {{TEXT("me"),TEXT("$issuer")},{TEXT("origin"),TEXT("$issuer")},{TEXT("actor"),TEXT("$issuer")},{TEXT("target"),TEXT("$target")}};
		}

		/** A number of a step. One that follows the stacks of its modifier becomes the formula of the runtime. */
		static FValue Number(const FRow& P, const TCHAR* Field, double Default, double Scale, const FString& Round, double Low, double High, bool bCommand)
		{
			if (const FRow* Stacks = Obj(P,Field))
			{
				auto Out = MakeShared<FRow>();
				for (const TCHAR* Part : {TEXT("base"),TEXT("per_stack")}) Out->SetNumberField(Part,Num(*Stacks,Part) * Scale);
				Out->SetNumberField(TEXT("min"),FMath::Max(Low,Num(*Stacks,TEXT("least"),Low / Scale) * Scale));
				Out->SetNumberField(TEXT("max"),FMath::Max(High,Num(*Out,TEXT("min"))));
				if (!Round.IsEmpty()) Out->SetStringField(TEXT("round"),Round);
				if (!bCommand) return MakeShared<FJsonValueObject>(Out);
				auto Whole = MakeShared<FRow>();
				Whole->SetObjectField(TEXT("stack_value"),Out);
				return MakeShared<FJsonValueObject>(Whole);
			}
			double Value = Num(P,Field,Default) * Scale;
			if (Round == TEXT("ceil")) Value = FMath::CeilToDouble(Value - 1.e-9);
			else if (Round == TEXT("nearest")) Value = FMath::RoundToDouble(Value);
			return MakeShared<FJsonValueNumber>(FMath::Clamp(Value,Low,High));
		}
		static FValue Time(const FRow& P, const TCHAR* Field, double Default) { return Number(P,Field,Default,1000,TEXT("nearest"),1,MAX_int32,false); }
		/** What the finished number of a command has to be, whatever upgrades have made of it. */
		static void Port(FRow& N, const TCHAR* Field, const TCHAR* Fit, bool bSkip)
		{
			FRow& Out = Ensure(Ensure(N,TEXT("inputs")),Field);
			Out.SetStringField(TEXT("type"),TEXT("integer"));
			Out.SetStringField(TEXT("fit"),Fit);
			Out.SetNumberField(TEXT("min"),0);
			if (bSkip) Out.SetStringField(TEXT("zero"),TEXT("skip"));
		}

		/** A command of another feature, in the words that its reader knows. */
		void Command(FRow& N, const TSharedRef<FRow>& Authored)
		{
			N.SetStringField(TEXT("type"),TEXT("action"));
			const FList Done = S.Steps(MakeShared<FJsonValueArray>(FList{MakeShared<FJsonValueObject>(Authored)}),Voice);
			if (Done.Num() == 1) N.SetObjectField(TEXT("params"),Done[0]->AsObject());
		}
		static TSharedRef<FRow> Word(const TCHAR* Do, const FRow& P, const TCHAR* Fields)
		{
			auto Out = MakeShared<FRow>();
			Out->SetStringField(TEXT("do"),Do);
			Copy(P,*Out,Fields);
			return Out;
		}

		FList List(const FRow& Holder, const TCHAR* Column, const FString& Below = {})
		{
			TGuardValue<FString> Deeper(Address,Below.IsEmpty() ? Address : Address + TEXT("|") + Below);
			FScribe::FInside In(S,Column);
			FList Out;
			const auto& All = Arr(Holder,Column);
			for (int32 I = 0; I < All.Num(); ++I)
			{
				FScribe::FInside Here(S,I);
				if (All[I]->Type == EJson::String) Out.Add(All[I]); // "$wrapped", the place of the step that a modifier wraps.
				else if (All[I]->Type == EJson::Object) Out.Add(MakeShared<FJsonValueObject>(Step(*All[I]->AsObject())));
			}
			if (Out.IsEmpty()) S.Refuse(TEXT("empty_step"));
			return Out;
		}
		/** How long these steps take at least, in seconds. */
		static double Lasts(const FList& Steps)
		{
			double Sum = 0;
			for (const auto& V : Steps)
			{
				if (V->Type != EJson::Object) continue;
				const FRow& A = *V->AsObject();
				const FString Kind = Str(A,TEXT("type"));
				const FRow* P = Obj(A,TEXT("params"));
				if (Kind == TEXT("wait")) Sum += P ? Num(*P,TEXT("seconds"),.5) : .5;
				else if (Kind == TEXT("channel")) Sum += P ? Num(*P,TEXT("every"),.5) : .5;
				else if (Kind == TEXT("repeat")) Sum += Lasts(Arr(A,TEXT("run"))) * (P ? FMath::Max(0.,Num(*P,TEXT("times"),2)) : 2);
			}
			return Sum;
		}

		/** A step of its own that holds others. */
		static FValue Part(const FString& Id, const TCHAR* Type, FList Children)
		{
			auto Out = MakeShared<FRow>();
			Out->SetStringField(TEXT("id"),Id);
			Out->SetStringField(TEXT("type"),Type);
			if (Children.Num()) Out->SetArrayField(TEXT("children"),Children);
			return MakeShared<FJsonValueObject>(Out);
		}
		static FValue Nothing(const FString& Id)
		{
			const auto Out = Part(Id,TEXT("signal"),{});
			Out->AsObject()->SetStringField(TEXT("event"),TEXT("nothing"));
			return Out;
		}
		FValue Entry(const FRow& E)
		{
			const FString Id = TEXT("pick_") + Str(E,TEXT("key"));
			const auto Out = Arr(E,TEXT("run")).IsEmpty() ? Nothing(Id) : Part(Id,TEXT("sequence"),List(E,TEXT("run"),Id));
			Out->AsObject()->SetNumberField(TEXT("weight"),FMath::RoundToDouble(FMath::Max(0.,Num(E,TEXT("weight"),1)) * Weights));
			return Out;
		}

		TSharedRef<FRow> Step(const FRow& A)
		{
			auto Made = MakeShared<FRow>();
			FRow& N = *Made;
			const FString Id = Str(A,TEXT("id")), Kind = Str(A,TEXT("type"));
			const FRow None;
			const FRow& P = Obj(A,TEXT("params")) ? *Obj(A,TEXT("params")) : None;
			TGuardValue<FString> Here(Address,Address + TEXT("|") + Id);
			S.Part(Address);
			N.SetStringField(TEXT("id"),Id);
			for (const auto& V : Arr(A,TEXT("tags"))) Tag(N,V->AsString());
			Tag(N,TEXT("step"));
			Tag(N,TEXT("step_") + Kind);
			if (bAdded) Tag(N,TEXT("step_added"));
			if (Kind == TEXT("charge"))
			{
				N.SetStringField(TEXT("type"),TEXT("action"));
				FRow& Pay = Ensure(N,TEXT("params"));
				Pay.SetStringField(TEXT("do"),TEXT("attribute_spend"));
				Pay.SetStringField(TEXT("owner"),TEXT("$issuer"));
				Copy(P,Pay,TEXT("attribute"));
				if (!Obj(P,TEXT("amount")) && FMath::Frac(Num(P,TEXT("amount"),1)) != 0) S.Refuse(TEXT("whole_number"),TEXT("params.amount"));
				Pay.SetField(TEXT("amount"),Number(P,TEXT("amount"),1,1,FString(),0,MAX_int32,true));
				Port(N,TEXT("amount"),TEXT("nearest"),true);
				Tag(N,TEXT("cost"));
				if (bLate)
				{
					// The beginning is refused as a whole. Later there is nothing to take back, so the action just ends.
					N.SetBoolField(TEXT("try"),true);
					const auto Stop = Part(Id + TEXT("_stop"),TEXT("stop"),{});
					Stop->AsObject()->SetStringField(TEXT("on"),TEXT("refused"));
					Ensure(*Stop->AsObject(),TEXT("params")).SetStringField(TEXT("of"),Ends);
					N.SetArrayField(TEXT("children"),{Stop});
				}
			}
			else if (Kind == TEXT("wait"))
			{
				N.SetStringField(TEXT("type"),TEXT("wait"));
				Ensure(N,TEXT("params")).SetField(TEXT("ms"),Time(P,TEXT("seconds"),.5));
				bLate = true;
			}
			else if (Kind == TEXT("give"))
			{
				Command(N,Word(TEXT("item_give"),P,TEXT("item")));
				Ensure(N,TEXT("params")).SetField(TEXT("count"),Number(P,TEXT("amount"),1,1,FString(),0,MAX_int32,true));
				Port(N,TEXT("count"),TEXT("nearest"),true);
			}
			else if (Kind == TEXT("effect"))
			{
				if (Str(P,TEXT("whom")) != TEXT("each target")) Command(N,Word(TEXT("effect_apply"),P,TEXT("effect")));
				else
				{
					const auto Apply = Word(TEXT("effect_apply"),P,TEXT("effect"));
					Apply->SetStringField(TEXT("of"),TEXT("target"));
					const auto One = Part(Id + TEXT("_one"),TEXT("action"),{});
					Command(*One->AsObject(),Apply);
					N.SetStringField(TEXT("type"),TEXT("each"));
					FRow& Whom = Ensure(N,TEXT("params"));
					FRow& Set = Ensure(Whom,TEXT("set"));
					Set.SetStringField(TEXT("read"),TEXT("found"));
					Set.SetArrayField(TEXT("default"),{});
					// The question keeps to its count. This is the room that an upgrade of it needs here as well.
					double Most = 16;
					if (Finder)
					{
						const FRow* Asked = Obj(*Finder,TEXT("params"));
						Most = Asked ? Num(*Asked,TEXT("count"),1) : 1;
						Tag(N,TEXT("aims"));
						Tag(N,TEXT("aims_id_") + Str(*Finder,TEXT("id")));
						for (const auto& V : Arr(*Finder,TEXT("tags"))) Tag(N,TEXT("aims_tag_") + V->AsString());
					}
					Whom.SetNumberField(TEXT("limit"),FMath::Clamp(FMath::CeilToDouble(Most),1.,64.));
					N.SetArrayField(TEXT("children"),{One});
				}
			}
			else if (Kind == TEXT("target"))
			{
				N.SetStringField(TEXT("type"),TEXT("action"));
				N.SetStringField(TEXT("kind"),TEXT("value"));
				// Only the level knows who is there. It answers under the names "allies", "enemies" and "sites" of UESGWorldFacts.
				FRow& Ask = Ensure(N,TEXT("params"));
				Ask.SetStringField(TEXT("do"),TEXT("rule_found"));
				Ask.SetStringField(TEXT("name"),Flat(Str(P,TEXT("who")),TEXT("allies")));
				Ask.SetNumberField(TEXT("version"),1);
				Ask.SetStringField(TEXT("target"),TEXT("$issuer"));
				Ask.SetField(TEXT("range"),Number(P,TEXT("range"),8,1,FString(),0,MAX_int32,true));
				Ask.SetField(TEXT("count"),Number(P,TEXT("count"),1,1,FString(),0,MAX_int32,true));
				Port(N,TEXT("count"),TEXT("ceil"),false);
				FRow& Found = Ensure(Ensure(N,TEXT("outputs")),TEXT("found"));
				Found.SetStringField(TEXT("type"),TEXT("array"));
				Found.SetStringField(TEXT("field"),TEXT("found"));
				Found.SetStringField(TEXT("reduce"),TEXT("last"));
				Found.SetArrayField(TEXT("empty"),{});
				Finder = &A;
			}
			else if (Kind == TEXT("send"))
			{
				N.SetStringField(TEXT("type"),TEXT("action"));
				N.SetStringField(TEXT("kind"),TEXT("delivery"));
				FRow& Send = Ensure(N,TEXT("params"));
				Send.SetStringField(TEXT("do"),TEXT("rule_enqueue"));
				FRow& Told = Ensure(Send,TEXT("payload"));
				Copy(P,Told,TEXT("message place"));
				Told.SetStringField(TEXT("from"),TEXT("$issuer"));
				Told.SetStringField(TEXT("action"),TEXT("$action"));
			}
			else if (Kind == TEXT("note")) Command(N,Word(TEXT("rule_note"),P,TEXT("event")));
			else if (Kind == TEXT("repeat"))
			{
				// The second turn begins when the first one has taken its time.
				bLate |= Lasts(Arr(A,TEXT("run"))) > 0;
				N.SetStringField(TEXT("type"),TEXT("repeat"));
				Ensure(N,TEXT("params")).SetField(TEXT("times"),Number(P,TEXT("times"),2,1,TEXT("ceil"),0,20,false));
				N.SetArrayField(TEXT("children"),List(A,TEXT("run")));
			}
			else if (Kind == TEXT("every"))
			{
				const FString Due = Id + TEXT("_due");
				N.SetStringField(TEXT("type"),TEXT("periodic"));
				Ensure(N,TEXT("params")).SetField(TEXT("frequency"),Number(P,TEXT("n"),2,1,TEXT("nearest"),1,MAX_int32,false));
				N.SetArrayField(TEXT("children"),{Part(Due,TEXT("sequence"),List(A,TEXT("run"),Due)),Nothing(Id + TEXT("_rest"))});
			}
			else if (Kind == TEXT("chance"))
			{
				// The draw belongs to what is inside. So a step that is wrapped in a repeat draws again each time.
				const FString Lucky = Id + TEXT("_lucky");
				N.SetStringField(TEXT("type"),TEXT("sequence"));
				const auto Inside = Part(Lucky,TEXT("sequence"),List(A,TEXT("run"),Lucky));
				Ensure(*Inside->AsObject(),TEXT("when")).SetField(TEXT("chance"),Number(P,TEXT("p"),.5,1,FString(),0,1,true));
				N.SetArrayField(TEXT("children"),{Inside});
			}
			else if (Kind == TEXT("channel"))
			{
				N.SetStringField(TEXT("type"),TEXT("repeat"));
				Tag(N,Ends);
				FRow& Beat = Ensure(N,TEXT("params"));
				Beat.SetField(TEXT("every"),Time(P,TEXT("every"),.5));
				Beat.SetField(TEXT("ms"),Time(P,TEXT("seconds"),3));
				Beat.SetBoolField(TEXT("held"),true);
				bHeld = bLate = true;
				N.SetArrayField(TEXT("children"),List(A,TEXT("run")));
			}
			else if (Kind == TEXT("pool"))
			{
				N.SetStringField(TEXT("type"),TEXT("weighted"));
				FList Entries;
				{
					FScribe::FInside In(S,TEXT("entries"));
					const auto& All = Arr(A,TEXT("entries"));
					for (int32 I = 0; I < All.Num(); ++I)
						if (const FRow* E = All[I]->Type == EJson::Object ? All[I]->AsObject().Get() : nullptr)
						{
							FScribe::FInside At(S,I);
							Entries.Add(Entry(*E));
						}
				}
				if (Entries.IsEmpty()) S.Refuse(TEXT("nothing_to_draw"),TEXT("entries"));
				N.SetArrayField(TEXT("children"),Entries);
			}
			else S.Refuse(TEXT("unknown_step"),TEXT("type"));
			// Upgrades react to what a player gets out of an action.
			if (Kind == TEXT("give") || Kind == TEXT("effect") || Kind == TEXT("send"))
			{
				N.SetStringField(TEXT("event"),TEXT("step"));
				Tag(N,TEXT("did_") + Kind);
				for (const auto& V : Arr(A,TEXT("tags"))) Tag(N,TEXT("did_") + V->AsString());
			}
			return Made;
		}
	};

	/** What an author means by {"tag":"repeatable"}, {"type":"give"} or {"id":"core"}, with more tags that are needed. */
	static TSharedRef<FRow> Selector(const FRow* Wants, std::initializer_list<FString> More = {}, bool bAuthored = false)
	{
		auto Out = MakeShared<FRow>();
		FList Tags = Names({Wants && !IsEmpty(*Wants,TEXT("type")) ? TEXT("step_") + Str(*Wants,TEXT("type")) : FString(TEXT("step"))});
		if (Wants)
		{
			Copy(*Wants,*Out,TEXT("id"));
			Join(Tags,{Str(*Wants,TEXT("tag"))});
		}
		Join(Tags,More);
		Out->SetArrayField(TEXT("all_tags"),Tags);
		if (bAuthored) Out->SetArrayField(TEXT("without_tags"),Names({TEXT("step_added")}));
		return Out;
	}

	static void ReadModifier(FScribe& S, const FRow& Row)
	{
		// A number of an author, the steps that have it, and where it stands in them.
		struct FNumber { const TCHAR* Field; const TCHAR* Kind; const TCHAR* Param; double Scale; const TCHAR* Round; double High; };
		static const FNumber Numbers[] = {{TEXT("amount"),TEXT("give"),TEXT("count"),1,nullptr,0},{TEXT("amount"),TEXT("charge"),TEXT("amount"),1,nullptr,0},
			{TEXT("seconds"),TEXT("wait"),TEXT("ms"),1000,nullptr,0},{TEXT("seconds"),TEXT("channel"),TEXT("ms"),1000,nullptr,0},{TEXT("every"),TEXT("channel"),TEXT("every"),1000,nullptr,0},
			{TEXT("count"),TEXT("target"),TEXT("count"),1,nullptr,0},{TEXT("range"),TEXT("target"),TEXT("range"),1,nullptr,0},{TEXT("times"),TEXT("repeat"),TEXT("times"),1,TEXT("ceil"),20},
			{TEXT("n"),TEXT("every"),TEXT("frequency"),1,TEXT("nearest"),0}};
		const FString Id = Str(Row,TEXT("dynamic_modifier_id")), Layer = Str(Row,TEXT("layer"),TEXT("equipment"));
		S.At(TEXT("dynamic_modifier"),Id);
		FRow& D = S.Define(TEXT("modifier"),Id,Row);
		// The layer comes first, then the priority. The layers of the runtime belong to the sources of a player.
		D.SetNumberField(TEXT("priority"),(Layer == TEXT("rank") ? 0 : Layer == TEXT("effect") ? 2 : 1) * 10000000 + FMath::Clamp<int64>(Int(Row,TEXT("priority")),-4999999,4999999));
		D.SetObjectField(TEXT("applies"),Selector(Obj(Row,TEXT("applies"))));
		S.Part(TEXT("modifier|") + Id + TEXT(".applies"),TEXT("applies"));
		FScribe::FInside In(S,TEXT("ops"));
		FList Ops;
		const auto& All = Arr(Row,TEXT("ops"));
		for (int32 I = 0; I < All.Num(); ++I)
		{
			if (All[I]->Type != EJson::Object) continue;
			const FRow& A = *All[I]->AsObject();
			const FRow* Target = Obj(A,TEXT("target"));
			const FString Op = Str(A,TEXT("op")), Key = Str(A,TEXT("key"),FString::Printf(TEXT("op_%d"),I + 1));
			FScribe::FInside Here(S,I);
			auto Add = [&](const TCHAR* Kind, const FString& Name)
			{
				S.Part(FString::Printf(TEXT("modifier|%s.ops[%d]"),*Id,Ops.Num()));
				auto Out = MakeShared<FRow>();
				Out->SetStringField(TEXT("op"),Kind);
				Out->SetStringField(TEXT("key"),Name);
				Ops.Add(MakeShared<FJsonValueObject>(Out));
				return Out;
			};
			auto Node = [&](const TCHAR* Field)
			{
				FProgram Program(S,true,FString::Printf(TEXT("modifier|%s.ops[%d]"),*Id,Ops.Num()));
				const FRow None;
				FScribe::FInside Inside(S,Field);
				return Program.Step(Obj(A,Field) ? *Obj(A,Field) : None);
			};
			if (Op == TEXT("stat"))
			{
				const FString Field = Str(A,TEXT("field"),TEXT("amount")), How = Str(A,TEXT("how"),TEXT("add")), Kind = Target ? Str(*Target,TEXT("type")) : FString();
				bool bAny = false;
				auto Change = [&](const TSharedRef<FRow>& Whom, const FString& Param, double Scale, const TCHAR* Round, double High)
				{
					auto Out = Add(TEXT("stat"),bAny ? Key + FString::Printf(TEXT("_%d"),Ops.Num() + 1) : Key);
					bAny = true;
					Out->SetObjectField(TEXT("target"),Whom);
					Out->SetStringField(TEXT("field"),Param);
					Out->SetStringField(TEXT("mode"),How);
					FRow& Value = Ensure(*Out,TEXT("value"));
					const double Unit = How == TEXT("multiply") ? 1 : Scale;
					for (const TCHAR* Part : {TEXT("base"),TEXT("per_stack")}) Value.SetNumberField(Part,Num(A,Part) * Unit);
					if (A.HasField(TEXT("least"))) Value.SetNumberField(TEXT("min"),Num(A,TEXT("least")) * Unit);
					if (Round) Out->SetStringField(TEXT("round"),Round);
					if (High > 0) Out->SetNumberField(TEXT("max"),High);
				};
				for (const FNumber& One : Numbers)
				{
					if (Field != One.Field || (!Kind.IsEmpty() && Kind != One.Kind)) continue;
					Change(Selector(Target,{FString(TEXT("step_")) + One.Kind},true),One.Param,One.Scale,One.Round,One.High);
					if (FCString::Strcmp(One.Param,TEXT("count")) != 0 || FCString::Strcmp(One.Kind,TEXT("target")) != 0) continue;
					// Whoever acts on the found ones needs the same room.
					auto Aims = MakeShared<FRow>();
					const FString Named = Target ? Str(*Target,TEXT("id")) : FString(), Tagged = Target ? Str(*Target,TEXT("tag")) : FString();
					Aims->SetArrayField(TEXT("all_tags"),Names({TEXT("aims"),Named.IsEmpty() ? Named : TEXT("aims_id_") + Named,Tagged.IsEmpty() ? Tagged : TEXT("aims_tag_") + Tagged}));
					Aims->SetArrayField(TEXT("without_tags"),Names({TEXT("step_added")}));
					Change(Aims,TEXT("limit"),1,TEXT("ceil"),64);
				}
				if (!bAny) S.Refuse(TEXT("no_such_number"),TEXT("field"));
			}
			else if (Op == TEXT("rule"))
			{
				const auto Reaction = Node(TEXT("node"));
				auto Out = Add(TEXT("rule"),Key);
				Out->SetStringField(TEXT("event"),TEXT("step"));
				Out->SetArrayField(TEXT("path_tags"),Names({TEXT("did_") + Str(A,TEXT("on"))}));
				Out->SetField(TEXT("frequency"),FProgram::Number(A,TEXT("every"),1,1,TEXT("nearest"),1,MAX_int32,false));
				Out->SetObjectField(TEXT("node"),Reaction);
			}
			else if (Op == TEXT("wrap") || Op == TEXT("replace") || Op == TEXT("child"))
			{
				auto Made = Node(TEXT("node"));
				if (Op == TEXT("child"))
				{
					// "After a step" also holds for a step with others inside. So both of them stand in a small list.
					FList Both = Names({TEXT("$wrapped")});
					Both.Add(MakeShared<FJsonValueObject>(Made));
					Made = FProgram::Part(Str(*Made,TEXT("id")) + TEXT("_after"),TEXT("sequence"),Both)->AsObject().ToSharedRef();
				}
				auto Out = Add(Op == TEXT("replace") ? TEXT("replace") : TEXT("wrap"),Key);
				Out->SetObjectField(TEXT("target"),Selector(Target));
				Out->SetObjectField(TEXT("node"),Made);
				if (Op == TEXT("replace")) Out->SetArrayField(TEXT("keep"),Names({TEXT("id")}));
			}
			else if (Op == TEXT("entry"))
			{
				const FRow* E = Obj(A,TEXT("entry"));
				if (!E) { S.Refuse(TEXT("nothing_to_draw"),TEXT("entry")); continue; }
				FProgram Program(S,true,FString::Printf(TEXT("modifier|%s.ops[%d]"),*Id,Ops.Num()));
				FScribe::FInside Inside(S,TEXT("entry"));
				const auto Made = Program.Entry(*E);
				auto Out = Add(TEXT("entry"),Key);
				Out->SetObjectField(TEXT("target"),Selector(Target,{TEXT("step_pool")}));
				Out->SetField(TEXT("node"),Made);
				// Two upgrades may bring the same thing.
				Out->SetBoolField(TEXT("once"),true);
			}
			else if (Op == TEXT("weight"))
			{
				auto Out = Add(TEXT("weight"),Key);
				Out->SetObjectField(TEXT("target"),Selector(Target,{TEXT("step_pool")}));
				Out->SetStringField(TEXT("entry"),TEXT("pick_") + Str(A,TEXT("entry_key")));
				Out->SetField(TEXT("value"),FProgram::Number(A,TEXT("to"),1,Weights,TEXT("nearest"),0,MAX_int32,false));
			}
			else S.Refuse(TEXT("unknown_edit"),TEXT("op"));
		}
		if (Ops.IsEmpty()) S.Refuse(TEXT("empty_modifier"));
		D.SetArrayField(TEXT("ops"),Ops);
	}

	static void ReadAction(FScribe& S, const FRow& Row)
	{
		const FString Id = Str(Row,TEXT("dynamic_action_id"));
		S.At(TEXT("dynamic_action"),Id);
		FRow& D = S.Define(TEXT("action"),Id,Row);
		// Its waits and its beats go on by themselves.
		D.SetBoolField(TEXT("auto"),true);
		const FString Gesture = Str(Row,TEXT("gesture"),TEXT("press"));
		const bool bHold = Gesture == TEXT("hold"), bAlways = Gesture == TEXT("auto");
		FProgram Program(S,false,bAlways ? TEXT("root|root|again|turn") : TEXT("root|root"));
		Program.bLate = bAlways;
		const auto& Steps = Arr(Row,TEXT("steps"));
		FList Children = Program.List(Row,TEXT("steps"));
		FRow& Root = Ensure(D,TEXT("root"));
		Root.SetStringField(TEXT("id"),TEXT("root"));
		Root.SetStringField(TEXT("type"),TEXT("sequence"));
		if (bAlways)
		{
			// By itself, again and again. A turn that cannot be paid ends, and the next one tries it anew. Steps that take no
			// time come once in a second.
			const auto Turn = FProgram::Part(TEXT("turn"),TEXT("sequence"),Children);
			Tag(*Turn->AsObject(),Ends);
			const auto Again = FProgram::Part(TEXT("again"),TEXT("repeat"),{Turn});
			Ensure(*Again->AsObject(),TEXT("params")).SetNumberField(TEXT("every"),FProgram::Lasts(Steps) >= .05 ? 50 : 1000);
			Children = {Again};
		}
		else Tag(Root,Ends);
		if (bHold && !Program.bHeld)
		{
			// What it looks for and waits for at the beginning happens while the button is down. The rest is done when it comes up.
			int32 Until = 0;
			for (int32 I = 0; I < Steps.Num(); ++I)
			{
				const FString Kind = Steps[I]->Type == EJson::Object ? Str(*Steps[I]->AsObject(),TEXT("type")) : FString();
				if (Kind == TEXT("wait") || Kind == TEXT("target")) Until = I + 1;
				else if (Kind != TEXT("charge")) break;
			}
			const auto Held = FProgram::Part(TEXT("until_let_go"),TEXT("repeat"),{FProgram::Nothing(TEXT("still_held"))});
			FRow& Wait = Ensure(*Held->AsObject(),TEXT("params"));
			Wait.SetNumberField(TEXT("every"),MAX_int32);
			Wait.SetNumberField(TEXT("times"),1);
			Wait.SetBoolField(TEXT("held"),true);
			Children.Insert(Held,FMath::Min(Until,Children.Num()));
		}
		Root.SetArrayField(TEXT("children"),Children);
		// Whoever lets go before that ends an action that is held. The others go on, and only what lasts as long as the button
		// is down is over.
		Ensure(D,TEXT("hold")).SetStringField(TEXT("on_release"),bHold ? TEXT("stop") : TEXT("keep"));
		Copy(Row,D,TEXT("loadout>grants"));
		if (const FRow* Loadout = Obj(Row,TEXT("loadout"))) for (const auto& Pair : Loadout->Values) S.Names(TEXT("modifier"),FString(*Pair.Key),TEXT("loadout.") + FString(*Pair.Key));
		S.Part(TEXT("grants"),TEXT("loadout"));
		if (!IsEmpty(Row,TEXT("tags"))) Copy(Row,Ensure(D,TEXT("public")),TEXT("tags"));
	}

	static void Read(FScribe& S)
	{
		for (const auto& Row : S.Rows(TEXT("dynamic_modifier"))) ReadModifier(S,*Row);
		for (const auto& Row : S.Rows(TEXT("dynamic_action"))) ReadAction(S,*Row);
	}

	// ---- Into a scope

	static FString KeyOf(bool bModifier, const FString& Id) { return bModifier ? TEXT("modifier|") + Id : Id; }
	static const TCHAR* RowsOf(bool bModifier) { return bModifier ? TEXT("library") : TEXT("definitions"); }

	template <bool bModifier>
	static bool Install(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			FRow Step;
			if (bModifier) Step.SetStringField(TEXT("kind"),TEXT("modifier"));
			Step.SetStringField(bModifier ? TEXT("name") : TEXT("action"),R.Id);
			Step.SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("dynamic_actions"),RowsOf(bModifier),KeyOf(bModifier,R.Id)));
			Step.SetObjectField(bModifier ? TEXT("body") : TEXT("definition"),R.Body());
			return Do(C,bModifier ? TEXT("dynamic_library") : TEXT("dynamic_define"),Step);
		});
	}
	template <bool bModifier>
	static FKind KindOf(const TCHAR* Name, int32 Order)
	{
		FKind Out;
		Out.Name = Name;
		Out.Order = Order;
		Out.Install = &Install<bModifier>;
		Out.Has = [](const FJsonObject& Root, const FString& Id) { return Held(Root,TEXT("dynamic_actions"),RowsOf(bModifier),KeyOf(bModifier,Id)) != nullptr; };
		Out.Rename = [](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("dynamic_rename"),{{bModifier ? TEXT("modifier") : TEXT("action"),From},{TEXT("to"),To}}); };
		Out.Remove = [](FESGContext& C, const FString& Id)
		{
			FRow Step;
			Step.SetStringField(TEXT("kind"),bModifier ? TEXT("modifier") : TEXT("action"));
			Step.SetStringField(TEXT("name"),Id);
			Step.SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("dynamic_actions"),RowsOf(bModifier),KeyOf(bModifier,Id)));
			return Do(C,TEXT("dynamic_withdraw"),Step);
		};
		return Out;
	}
}

void RegisterESGDynamicActionContent()
{
	using namespace ESG::Content;
	namespace Own = ESG::Content::Actions;
	FReader Reader;
	Reader.Tables = TEXT("dynamic_modifier(dynamic_modifier_id):applies,ops dynamic_action(dynamic_action_id):tags,steps,loadout");
	Reader.Names = TEXT("modifier:dynamic_modifier:modifier");
	Reader.Read = &Own::Read;
	// An action names the modifiers that it has from the start.
	Reader.Kinds = {Own::KindOf<true>(TEXT("modifier"),90),Own::KindOf<false>(TEXT("action"),91)};
	Register(TEXT("dynamic_actions"),Reader);
}
