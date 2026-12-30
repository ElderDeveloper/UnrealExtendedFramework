// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGPlan.h"
#include "ESGValidation.h"
#include "ESGWorld.h"

namespace ESG::Dialogue
{
	static const FJsonObject Nothing{};

	FJsonObject& FTalk::Row() const { return Ensure(Ensure(C.State(TEXT("dialogue")), TEXT("sessions")), Key); }

	const FJsonObject& FTalk::Nodes() const
	{
		const auto* S = FindTalk(*C.Root, Key);
		const auto* Graph = S ? GraphPart(*C.Root, *S, *S, TEXT("nodes")) : nullptr;
		return Graph ? *Graph : Nothing;
	}

	const FJsonObject* FTalk::Node() const
	{
		const auto* S = FindTalk(*C.Root, Key);
		return S ? Obj(Nodes(), Str(*S, TEXT("node"))) : nullptr;
	}

	bool FTalk::Break(const FString& Reason)
	{
		bBroken = true;
		return C.Fail(Reason);
	}

	const FJsonObject* FindTalk(const FJsonObject& Root, const FString& Key)
	{
		const auto* State = Obj(Root, TEXT("dialogue"));
		if (!State) return nullptr;
		for (const TCHAR* Family : {TEXT("sessions"), TEXT("finished")})
			if (const auto* Rows = Obj(*State, Family))
				if (const auto* S = Obj(*Rows, Key)) return S;
		return nullptr;
	}

	// The newest version lies under the name of its dialogue. An older one stays beside it while a talk uses it.
	const FJsonObject* Definition(const FJsonObject& Root, const FString& Dialogue, int64 Version)
	{
		const auto* State = Obj(Root, TEXT("dialogue"));
		const auto* Catalog = State ? Obj(*State, TEXT("catalog")) : nullptr;
		const auto* Latest = Catalog ? Obj(*Catalog, Dialogue) : nullptr;
		if (!Latest || Version <= 0 || Int(*Latest, TEXT("version")) == Version) return Latest;
		// Of a version that no talk needs any more only some words may be left.
		const auto* Old = Obj(*Catalog, Dialogue + TEXT("/") + LexToString(Version));
		return Old && Old->HasField(TEXT("nodes")) ? Old : nullptr;
	}

	const FJsonObject* GraphPart(const FJsonObject& Root, const FJsonObject& S, const FJsonObject& Place, const TCHAR* Part)
	{
		if (!Place.HasField(TEXT("dialogue"))) return Obj(S, Part);
		const auto* D = Definition(Root, Str(Place, TEXT("dialogue")), Int(Place, TEXT("version")));
		return D ? Obj(*D, Part) : nullptr;
	}

	FString NodeKey(const FJsonObject& S, const FString& Node)
	{
		const FString Dialogue = Str(S, TEXT("dialogue"));
		return Dialogue == Str(S, TEXT("first")) ? Node : Dialogue + TEXT("/") + Node;
	}

	bool IsRevoked(const FJsonObject& S, const FString& Player)
	{
		const auto* Revoked = Obj(S, TEXT("revoked"));
		return Revoked && Revoked->HasField(Player);
	}

	bool HasRole(const FJsonObject& Member, const FString& Role)
	{
		return Str(Member, TEXT("role")) == Role || Arr(Member, TEXT("roles")).ContainsByPredicate([&](const FValue& V) { return V->AsString() == Role; });
	}

	FString Cast(const FJsonObject& S, const FString& Speaker)
	{
		const auto* Bound = Obj(S, TEXT("cast"));
		return Bound ? Str(*Bound, Speaker, Speaker) : Speaker;
	}

	FString MainSpeaker(const FJsonObject& S)
	{
		const auto* Speakers = Obj(S, TEXT("speakers"));
		if (!Speakers) return {};
		auto Among = [&](const TArray<FString>& Slots)
		{
			if (Slots.Num() == 1) return Slots[0];
			for (const FString& Slot : Slots) if (const auto* Bound = Obj(*Speakers, Slot); Bound && Bool(*Bound, TEXT("main"))) return Slot;
			return FString();
		};
		const auto& Frames = Arr(S, TEXT("frames"));
		TArray<FString> Guests;
		if (const auto* Frame = Frames.IsEmpty() ? nullptr : World::AsRow(Frames.Last())) for (const auto& V : Arr(*Frame, TEXT("guests"))) Guests.Add(V->AsString());
		const FString Here = Among(Guests);
		return Here.IsEmpty() ? Among(World::SortedKeys(*Speakers)) : Here;
	}

	FString PartnerOf(const FJsonObject& S, const FJsonObject& N)
	{
		const FString Own = Cast(S, Str(N, TEXT("speaker"))), Slot = Own.IsEmpty() ? MainSpeaker(S) : Own;
		return Slot.IsEmpty() ? Slot : SpeakerId(S, Slot);
	}

	static FString NamedPerson(const FJsonObject& S, const FString& Name)
	{
		if (Name == TEXT("leader")) return Str(S, TEXT("leader"));
		if (Name == TEXT("chooser")) return Str(S, TEXT("chooser"), Str(S, TEXT("leader")));
		// Several members may share a role. The one who came first speaks for it, a listener only if nobody else has it.
		FString Found;
		int64 First = MAX_int64;
		bool bListens = true;
		if (const auto* Members = Obj(S, TEXT("members")))
			for (const auto& Pair : Members->Values)
			{
				const auto& M = *Pair.Value->AsObject();
				const bool bOnlyListens = Bool(M, TEXT("observer"));
				if (!HasRole(M, Name) || IsRevoked(S, FString(*Pair.Key)) || (bOnlyListens && !bListens) || (bOnlyListens == bListens && Int(M, TEXT("joined")) >= First)) continue;
				Found = Pair.Key;
				First = Int(M, TEXT("joined"));
				bListens = bOnlyListens;
			}
		if (!Found.IsEmpty()) return Found;
		const auto* Speakers = Obj(S, TEXT("speakers"));
		const auto* Bound = Speakers ? Obj(*Speakers, Cast(S, Name)) : nullptr;
		return Bound ? Str(*Bound, TEXT("id")) : FString();
	}

	FString Resolve(const FJsonObject& S, const FString& Reference)
	{
		return Reference.StartsWith(TEXT("@")) ? NamedPerson(S, Reference.Mid(1)) : Reference;
	}

	static bool IsLocal(const FJsonObject& O) { return O.Values.Num() == 1 && O.HasField(TEXT("local")); }

	/** A question about the talk in which it stands, or about a node of the same dialogue, that names neither. */
	static bool AsksHere(const FJsonObject& O)
	{
		const FString Question = Str(O, TEXT("ask"));
		if (Question == TEXT("dialogue_visited")) return !O.HasField(TEXT("session"));
		if (Question != TEXT("dialogue_times")) return false;
		return (Str(O, TEXT("per")) == TEXT("session") && !O.HasField(TEXT("session"))) || (O.HasField(TEXT("node")) && !O.HasField(TEXT("dialogue")) && !O.HasField(TEXT("key")));
	}

	enum class ERef : uint8 { Name, Local, Here, Graph, Luck };
	static bool Mentions(const FValue& V, ERef Kind)
	{
		if (!V) return false;
		if (V->Type == EJson::String) return Kind == ERef::Name && V->AsString().StartsWith(TEXT("@"));
		if (V->Type == EJson::Array) return V->AsArray().ContainsByPredicate([Kind](const FValue& Item) { return Mentions(Item, Kind); });
		if (V->Type != EJson::Object) return false;
		const auto& O = *V->AsObject();
		if ((Kind == ERef::Local && O.HasField(TEXT("local"))) || (Kind == ERef::Here && AsksHere(O)) || (Kind == ERef::Graph && O.HasTypedField<EJson::Object>(TEXT("nodes"))) ||
			(Kind == ERef::Luck && O.HasField(TEXT("chance")))) return true;
		for (const auto& Pair : O.Values) if (Mentions(Pair.Value, Kind)) return true;
		return false;
	}

	/** The members and speakers of a talk in the place of their names. "@member" belongs to a loop, and a name with a dot
	 * to the feature that runs the steps later. */
	static bool BindNames(FESGContext& C, const FJsonObject& S, FValue& V)
	{
		return !Mentions(V, ERef::Name) || FillNames(C, V, [&](const FString& Name, FValue& Out)
		{
			if (Name == TEXT("member") || Name.Contains(TEXT("."))) return true;
			const FString Person = NamedPerson(S, Name);
			if (Person.IsEmpty()) return C.Fail(TEXT("unbound_role_") + (Id(Name) ? Name : FString(TEXT("name"))));
			Out = MakeShared<FJsonValueString>(Person);
			return true;
		});
	}

	/** An author who asks whether this talk came past a node cannot know the ID of the talk. */
	static void BindTalk(const FJsonObject& S, FValue& V)
	{
		if (!Mentions(V, ERef::Here)) return;
		if (V->Type == EJson::Array)
		{
			auto Items = V->AsArray();
			for (auto& Item : Items) BindTalk(S, Item);
			V = MakeShared<FJsonValueArray>(MoveTemp(Items));
			return;
		}
		auto Copy = MakeShared<FJsonObject>(*V->AsObject());
		if (AsksHere(*Copy))
		{
			const bool bHere = Str(*Copy, TEXT("ask")) == TEXT("dialogue_visited") || Str(*Copy, TEXT("per")) == TEXT("session");
			if (bHere && !Copy->HasField(TEXT("session")) && S.HasField(TEXT("session"))) Copy->SetField(TEXT("session"), S.TryGetField(TEXT("session")));
			if (!Copy->HasField(TEXT("dialogue")) && !Copy->HasField(TEXT("key")) && S.HasField(TEXT("dialogue"))) Copy->SetField(TEXT("dialogue"), S.TryGetField(TEXT("dialogue")));
		}
		for (auto& Pair : Copy->Values) BindTalk(S, Pair.Value);
		V = MakeShared<FJsonValueObject>(Copy);
	}

	static bool Compare(const FValue& Have, const FJsonObject& Test, FString& Reason)
	{
		bool bCompared = false, bPass = true;
		if (const auto Wanted = Test.TryGetField(TEXT("is")))
		{
			bCompared = true;
			bPass = false;
			const FValues Items = Wanted->Type == EJson::Array ? Wanted->AsArray() : FValues{Wanted};
			for (const auto& Item : Items)
			{
				if (!Item || Item->Type != Have->Type) { Reason = TEXT("invalid_test"); return false; }
				bPass |= Same(*Have, *Item);
			}
		}
		for (const TCHAR* Bound : {TEXT("at_least"), TEXT("at_most")})
			if (const auto Limit = Test.TryGetField(Bound))
			{
				bCompared = true;
				if (Limit->Type != EJson::Number || Have->Type != EJson::Number) { Reason = TEXT("invalid_test"); return false; }
				const bool bLow = FCString::Strcmp(Bound, TEXT("at_least")) == 0;
				bPass &= bLow ? Have->AsNumber() >= Limit->AsNumber() : Have->AsNumber() <= Limit->AsNumber();
			}
		if (bCompared) return bPass;
		if (Have->Type != EJson::Boolean) Reason = TEXT("invalid_test");
		return Have->Type == EJson::Boolean && Have->AsBool();
	}

	static bool Compares(const FJsonObject& O)
	{
		return O.HasField(TEXT("is")) || O.HasField(TEXT("at_least")) || O.HasField(TEXT("at_most"));
	}

	static bool BindLocals(FESGContext& C, const FJsonObject& S, FValue& V, bool bCondition);

	/** Replace the test of a local by its result, as a condition that Rules can join with others. */
	static bool TestLocal(FESGContext& C, const FJsonObject& S, FValue& V)
	{
		const auto& O = *V->AsObject();
		const auto* Locals = Obj(S, TEXT("locals"));
		const auto Have = Locals ? Locals->TryGetField(Str(O, TEXT("local"))) : nullptr;
		if (!Have) return C.Fail(TEXT("missing_local"));
		// The bound of a comparison may itself be a local.
		auto Test = MakeShared<FJsonObject>(O);
		Test->RemoveField(TEXT("local"));
		for (auto& Pair : Test->Values) if (!BindLocals(C, S, Pair.Value, false)) return false;
		FString Reason;
		const bool bPass = Compare(Have, *Test, Reason);
		if (!Reason.IsEmpty()) return C.Fail(Reason);
		auto Constant = MakeShared<FJsonObject>();
		Constant->SetArrayField(bPass ? TEXT("all") : TEXT("any"), {});
		V = MakeShared<FJsonValueObject>(Constant);
		return true;
	}

	/** Fields of steps and questions that hold a condition: when, ready_when, the filter of a loop. */
	static bool HoldsCondition(const FString& Field)
	{
		return Field == TEXT("when") || Field == TEXT("only") || Field == TEXT("condition") || Field.EndsWith(TEXT("_when"), ESearchCase::CaseSensitive);
	}

	/** In a condition {"local"} is a test, everywhere else it is the value. */
	static bool BindLocals(FESGContext& C, const FJsonObject& S, FValue& V, bool bCondition)
	{
		if (!Mentions(V, ERef::Local)) return true;
		if (V->Type == EJson::Array)
		{
			auto Items = V->AsArray();
			for (auto& Item : Items) if (!BindLocals(C, S, Item, bCondition)) return false;
			V = MakeShared<FJsonValueArray>(MoveTemp(Items));
			return true;
		}
		const auto& O = *V->AsObject();
		if (O.HasField(TEXT("local")))
		{
			if (bCondition || Compares(O)) return TestLocal(C, S, V);
			const auto* Locals = Obj(S, TEXT("locals"));
			V = Locals && IsLocal(O) ? Locals->TryGetField(Str(O, TEXT("local"))) : nullptr;
			return V.IsValid() || C.Fail(TEXT("missing_local"));
		}
		auto Copy = MakeShared<FJsonObject>(O);
		for (auto& Pair : Copy->Values)
		{
			const bool bPart = Pair.Key == TEXT("all") || Pair.Key == TEXT("any") || Pair.Key == TEXT("not") || Pair.Key == TEXT("each");
			if (!BindLocals(C, S, Pair.Value, HoldsCondition(FString(*Pair.Key)) || (bCondition && bPart))) return false;
		}
		V = MakeShared<FJsonValueObject>(Copy);
		return true;
	}

	static bool CarriesGraph(const FJsonObject& Step) { return Step.HasField(TEXT("nodes")) && Str(Step, TEXT("do")).StartsWith(TEXT("dialogue_"), ESearchCase::CaseSensitive); }

	/** Take the graphs out of steps that publish or start another dialogue. Their names and values belong to that talk. */
	static void SetAside(FValue& V, FValues& Graphs)
	{
		if (!V) return;
		if (V->Type == EJson::Array)
		{
			auto Items = V->AsArray();
			for (auto& Item : Items) SetAside(Item, Graphs);
			V = MakeShared<FJsonValueArray>(MoveTemp(Items));
		}
		if (V->Type != EJson::Object) return;
		auto Copy = MakeShared<FJsonObject>(*V->AsObject());
		for (auto& Pair : Copy->Values)
			if (Pair.Key == TEXT("nodes") && Pair.Value && Pair.Value->Type == EJson::Object && CarriesGraph(*Copy))
			{
				Graphs.Add(Pair.Value);
				Pair.Value = MakeShared<FJsonValueNumber>(Graphs.Num() - 1);
			}
			else SetAside(Pair.Value, Graphs);
		V = MakeShared<FJsonValueObject>(Copy);
	}
	static void PutBack(FValue& V, const FValues& Graphs)
	{
		if (!V) return;
		if (V->Type == EJson::Array)
		{
			auto Items = V->AsArray();
			for (auto& Item : Items) PutBack(Item, Graphs);
			V = MakeShared<FJsonValueArray>(MoveTemp(Items));
		}
		if (V->Type != EJson::Object) return;
		auto Copy = MakeShared<FJsonObject>(*V->AsObject());
		for (auto& Pair : Copy->Values)
			if (const int64 Graph = Pair.Key == TEXT("nodes") && CarriesGraph(*Copy) ? Int(*Copy, TEXT("nodes"), -1) : -1; Graph >= 0 && Graph < Graphs.Num()) Pair.Value = Graphs[static_cast<int32>(Graph)];
			else PutBack(Pair.Value, Graphs);
		V = MakeShared<FJsonValueObject>(Copy);
	}

	/** Put the locals and names of a talk into an authored value. The value itself stays as it is. */
	bool Bind(FESGContext& C, const FJsonObject& S, FValue& V)
	{
		FValues Graphs;
		if (Mentions(V, ERef::Graph)) SetAside(V, Graphs);
		BindTalk(S, V);
		if (!BindNames(C, S, V) || !BindLocals(C, S, V, false)) return false;
		if (Graphs.Num()) PutBack(V, Graphs);
		return true;
	}

	/** Luck in a condition belongs to this visit of the node. Whoever looks again, a moment later or for another member,
	 * finds the same, and the next visit draws anew. */
	static void BindLuck(FESGContext& C, const FJsonObject& S, FValue& V, const FString& Place, int32& Index)
	{
		if (!V) return;
		if (V->Type == EJson::Array)
		{
			auto Items = V->AsArray();
			for (auto& Item : Items) BindLuck(C, S, Item, Place, Index);
			V = MakeShared<FJsonValueArray>(MoveTemp(Items));
		}
		if (V->Type != EJson::Object) return;
		auto Copy = MakeShared<FJsonObject>(*V->AsObject());
		if (Copy->HasField(TEXT("chance")))
		{
			const bool bWon = Luck(C, S, Place + TEXT("|") + Str(*Copy, TEXT("slot"), LexToString(++Index))) < Num(*Copy, TEXT("chance"));
			Copy = MakeShared<FJsonObject>();
			Copy->SetArrayField(bWon ? TEXT("all") : TEXT("any"), {});
		}
		else for (const TCHAR* Part : {TEXT("all"), TEXT("any"), TEXT("not"), TEXT("each")}) if (auto* Child = Copy->Values.Find(Part)) BindLuck(C, S, *Child, Place, Index);
		V = MakeShared<FJsonValueObject>(Copy);
	}

	static bool BindCondition(FESGContext& C, const FJsonObject& S, FValue& V)
	{
		BindTalk(S, V);
		return BindNames(C, S, V) && BindLocals(C, S, V, true);
	}

	TSharedRef<FJsonObject> Cues(FESGContext& C, const FJsonObject& S, const FJsonObject& Shows)
	{
		auto Out = MakeShared<FJsonObject>();
		for (const auto& Pair : Shows.Values)
		{
			FValue V = Pair.Value;
			if (Bind(C, S, V)) Out->SetField(Pair.Key, V);
			else C.Error.Reset();
		}
		return Out;
	}

	FString FactOf(const FJsonObject& Spec) { return Str(Spec, TEXT("fact"), Str(Spec, TEXT("key"))); }

	bool ReadFact(const FJsonObject& Root, const FString& Owner, const FString& Key, int64& Value)
	{
		const auto* Rules = Obj(Root, TEXT("rules"));
		const auto* Types = Rules ? Obj(*Rules, TEXT("fact_types")) : nullptr;
		const auto* Type = Types ? Obj(*Types, Key) : nullptr;
		if (Type && Str(*Type, TEXT("type")) != TEXT("int")) return false;
		const auto* Facts = Rules ? Obj(*Rules, TEXT("facts")) : nullptr;
		const auto* Held = Facts ? Obj(*Facts, Owner) : nullptr;
		Value = Type ? Int(*Type, TEXT("default")) : 0;
		if (Held) Value = Int(*Held, Key, Value);
		return true;
	}

	/** Whose fact an author means: that of a named person, or of the one whom the question is about. */
	static FString OwnerIn(const FJsonObject& S, const FJsonObject& Spec, const FString& Subject)
	{
		const FString Named = Str(Spec, TEXT("owner"), Subject);
		return Named == TEXT("@issuer") ? Subject : Resolve(S, Named);
	}

	/** A whole number, or the words of a fact that is declared as a text. */
	static FValue ReadValue(const FJsonObject& Root, const FString& Owner, const FString& Key)
	{
		if (int64 Value = 0; ReadFact(Root, Owner, Key, Value)) return MakeShared<FJsonValueNumber>(Value);
		const auto& Rules = *Obj(Root, TEXT("rules"));
		const auto& Type = *Obj(*Obj(Rules, TEXT("fact_types")), Key);
		const auto* Words = Obj(Rules, TEXT("words"));
		const auto* Held = Words ? Obj(*Words, Owner) : nullptr;
		if (Str(Type, TEXT("type")) != TEXT("text")) return {};
		return MakeShared<FJsonValueString>(Held ? Str(*Held, Key, Str(Type, TEXT("default"))) : Str(Type, TEXT("default")));
	}

	// Questions run on a view of their own. They see the running move, change nothing and cost no step of its plan.
	// The author of the graph asks them, not the player, so the limits of a guest do not hide an answer from the graph.
	static FESGContext Observer(const FESGContext& C, const FString& Subject)
	{
		FESGContext Eye;
		Eye.CallingFeature = TEXT("dialogue");
		Eye.SqlAnswers = C.SqlAnswers;
		Eye.Authority = C.Authority;
		Eye.Root = Share(*C.Root);
		Eye.Now = C.Now;
		Eye.Issuer = Subject;
		Eye.Scope = C.Scope;
		Eye.Events = C.Events;
		return Eye;
	}

	EAnswer Decide(FESGContext& C, const FJsonObject& S, const FValue& Condition, const FString& Subject, FString& Reason, const FJsonObject* Row)
	{
		auto Eye = Observer(C, Subject);
		FValue Bound = Condition;
		if (Mentions(Bound, ERef::Luck))
		{
			// Two answers with the same odds are two draws, so what stands around the condition is part of its name.
			int32 Index = 0;
			BindLuck(C, S, Bound, Row ? Json(*Row) : FString(), Index);
		}
		if (!BindCondition(Eye, S, Bound))
		{
			Reason = Eye.Error;
			return EAnswer::Unknown;
		}
		FJsonObject Query;
		Query.SetField(TEXT("when"), Bound);
		const bool bAnswered = Eye.Run(TEXT("rule_evaluate"), Query);
		C.bLiveQuestion |= Eye.bLiveQuestion;
		if (!bAnswered)
		{
			Reason = Eye.Error;
			return EAnswer::Unknown;
		}
		const FString Answer = Str(*Eye.Output, TEXT("answer"));
		return Answer == TEXT("true") ? EAnswer::Yes : Answer == TEXT("false") ? EAnswer::No : EAnswer::Unknown;
	}

	static EAnswer Guarded(FESGContext& C, const FJsonObject& S, const FJsonObject& Guard, const FString& Subject, FString& Reason)
	{
		const FString Owner = OwnerIn(S, Guard, Subject);
		int64 Value = 0;
		if (Owner.IsEmpty()) return EAnswer::Unknown;
		if (!ReadFact(*C.Root, Owner, FactOf(Guard), Value))
		{
			Reason = TEXT("fact_type_conflict");
			return EAnswer::Unknown;
		}
		return Value >= Int(Guard, TEXT("min"), 1) && Value <= Int(Guard, TEXT("max"), MAX_int64) ? EAnswer::Yes : EAnswer::No;
	}

	EAnswer Passes(FESGContext& C, const FJsonObject& S, const FJsonObject& Row, const FString& Subject, FString& Reason)
	{
		EAnswer Answer = EAnswer::Yes;
		if (const auto* Guard = Obj(Row, TEXT("guard"))) Answer = Guarded(C, S, *Guard, Subject, Reason);
		if (Answer == EAnswer::Yes)
			if (const auto When = Row.TryGetField(TEXT("when"))) Answer = Decide(C, S, When, Subject, Reason, &Row);
		return Answer;
	}

	FValue Read(FESGContext& C, const FJsonObject& S, const FValue& Spec, const FString& Subject, FString& Reason)
	{
		auto Eye = Observer(C, Subject);
		FValue V = Spec;
		if (!V || !Bind(Eye, S, V))
		{
			Reason = V ? Eye.Error : FString(TEXT("invalid_value"));
			return {};
		}
		if (V->Type != EJson::Object) return V;
		const auto& O = *V->AsObject();
		const double Times = Num(O, TEXT("times"), 1), Plus = Num(O, TEXT("plus"));
		FValue Answer;
		if (O.HasField(TEXT("ask")))
		{
			// The same choice of a field that a condition makes.
			const FString Name = Str(O, TEXT("ask")) == TEXT("rule_fact") ? FString(TEXT("rule_read")) : Str(O, TEXT("ask")), Field = Str(O, TEXT("field"));
			auto Args = MakeShared<FJsonObject>(O);
			for (const TCHAR* Own : {TEXT("ask"), TEXT("field"), TEXT("times"), TEXT("plus")}) Args->RemoveField(Own);
			if (Name.StartsWith(TEXT("custom_"), ESearchCase::CaseSensitive)) { Reason = TEXT("invalid_value"); return {}; }
			const bool bRead = Eye.Run(Name, *Args);
			C.bLiveQuestion |= Eye.bLiveQuestion;
			if (!bRead) return {};
			if (!Field.IsEmpty()) Answer = Eye.Output->TryGetField(Field);
			else
				for (const TCHAR* Known : {TEXT("value"), TEXT("count"), TEXT("amount"), TEXT("rank"), TEXT("status"), TEXT("phase")})
					if ((Answer = Eye.Output->TryGetField(Known))) break;
		}
		else
		{
			Answer = Id(FactOf(O)) ? ReadValue(*C.Root, OwnerIn(S, O, Subject), FactOf(O)) : nullptr;
			if (!Answer)
			{
				Reason = TEXT("invalid_value");
				return {};
			}
		}
		if (!Answer || Answer->Type != EJson::Number || (Times == 1 && Plus == 0)) return Answer;
		return MakeShared<FJsonValueNumber>(Answer->AsNumber() * Times + Plus);
	}

	bool ReadNumber(FESGContext& C, const FJsonObject& S, const FValue& Spec, const FString& Subject, int64& Out, FString& Reason)
	{
		const auto V = Read(C, S, Spec, Subject, Reason);
		if (!V)
		{
			if (Reason.IsEmpty()) Reason = TEXT("unknown");
			return false;
		}
		const double N = V->Type == EJson::Number ? FMath::FloorToDouble(V->AsNumber()) : MAX_dbl;
		if (!FMath::IsFinite(N) || FMath::Abs(N) > 9007199254740991.)
		{
			Reason = TEXT("invalid_value");
			return false;
		}
		Out = static_cast<int64>(N);
		return true;
	}

	bool Typed(const FString& Type, const FValue& Value)
	{
		if (!Value) return false;
		if (Type == TEXT("bool")) return Value->Type == EJson::Boolean;
		if (Type == TEXT("id")) return Value->Type == EJson::String && Id(Value->AsString());
		return Type == TEXT("integer") && Value->Type == EJson::Number && FMath::Abs(Value->AsNumber()) <= 9007199254740991. &&
			static_cast<int64>(Value->AsNumber()) == Value->AsNumber();
	}

	bool Signature(const FJsonObject& N, const FString& Field)
	{
		if (!N.HasField(Field)) return true;
		const auto* Ports = Obj(N, Field);
		if (!Ports || Ports->Values.Num() > 32) return false;
		for (const auto& P : Ports->Values)
		{
			const FString Type = Str(*Ports, FString(*P.Key));
			if (!Id(FString(*P.Key)) || (Type != TEXT("integer") && Type != TEXT("id") && Type != TEXT("bool"))) return false;
		}
		return true;
	}

	bool Matches(const FJsonObject* SignatureRow, const FJsonObject* Data, bool bAllowReference)
	{
		if ((SignatureRow ? SignatureRow->Values.Num() : 0) != (Data ? Data->Values.Num() : 0)) return false;
		if (SignatureRow)
			for (const auto& P : SignatureRow->Values)
			{
				const auto V = Data->TryGetField(P.Key);
				if (bAllowReference && V)
				{
					const auto* Ref = Obj(*Data, FString(*P.Key));
					if ((Ref && Id(Str(*Ref, TEXT("local")))) || (V->Type == EJson::String && V->AsString().StartsWith(TEXT("@")))) continue;
				}
				if (!Typed(Str(*SignatureRow, FString(*P.Key)), V)) return false;
			}
		return true;
	}

	static bool ValidLocals(const FJsonObject& State)
	{
		const auto* Locals = Obj(State, TEXT("locals"));
		if (!Locals) return false;
		for (const auto& P : Locals->Values)
			if (!Id(FString(*P.Key)) || (!Typed(TEXT("id"), P.Value) && !Typed(TEXT("integer"), P.Value) &&
				!Typed(TEXT("bool"), P.Value))) return false;
		return true;
	}

	bool CompatibleFrames(const FJsonObject& Root, const FJsonObject& S, const FJsonObject* Inline)
	{
		auto GraphOf = [&](const FJsonObject& Place) { return Place.HasField(TEXT("dialogue")) ? GraphPart(Root, S, Place, TEXT("nodes")) : Inline; };
		const auto* Here = GraphOf(S);
		const auto* At = Here ? Obj(*Here, Str(S, TEXT("node"))) : nullptr;
		if (!At || (S.HasField(TEXT("locals")) && !ValidLocals(S)) ||
			!OptionalFields(S, EJson::Array, {TEXT("frames")})) return false;
		const FString Saved = Str(S, TEXT("phase"));
		const FString Phase = Saved == TEXT("suspended") ? Str(S, TEXT("held")) : Saved;
		if (Phase == TEXT("waiting") || Phase == TEXT("confirming"))
		{
			if (Str(*At, TEXT("type")) != TEXT("line")) return false;
			if (Phase == TEXT("confirming"))
			{
				const auto* Choice = Obj(*Here, Str(S, TEXT("proposal")));
				if (!Choice || !Obj(*Choice, TEXT("price"))) return false;
			}
		}
		else if ((Phase != TEXT("service") && Phase != TEXT("reconciling") && Phase != TEXT("settled")) ||
			Str(*At, TEXT("type")) != TEXT("step") || !At->HasField(TEXT("service")) ||
			Str(*At, TEXT("operation")) != Str(S, TEXT("operation"))) return false;
		const auto& Frames = Arr(S, TEXT("frames"));
		if (Frames.Num() > MaxFrames) return false;
		for (const auto& V : Frames)
		{
			// The initial save format stored only a continuation ID.
			if (V->Type == EJson::String)
			{
				if (!Inline || !Obj(*Inline, V->AsString())) return false;
				continue;
			}
			if (V->Type != EJson::Object) return false;
			const auto& Frame = *V->AsObject();
			const auto* Nodes = GraphOf(Frame);
			const auto Next = Str(Frame, TEXT("next"));
			if (!Nodes || !Obj(*Nodes, Next) || !ValidLocals(Frame) || !Signature(Frame, TEXT("returns"))) return false;
			if (!Frame.HasField(TEXT("call"))) continue;
			const auto* Call = Obj(*Nodes, Str(Frame, TEXT("call")));
			if (!Call || Str(*Call, TEXT("type")) != TEXT("call") || Str(*Call, TEXT("next")) != Next) return false;
			const auto* Types = Obj(*Call, TEXT("returns"));
			const auto* Stored = Obj(Frame, TEXT("returns"));
			if ((Types != nullptr) != (Stored != nullptr)) return false;
			if (Types)
			{
				if (Types->Values.Num() != Stored->Values.Num()) return false;
				for (const auto& P : Types->Values)
					if (Str(*Types, FString(*P.Key)) != Str(*Stored, FString(*P.Key))) return false;
			}
		}
		return true;
	}

	TArray<FString> StartsOf(const FJsonObject& Nodes)
	{
		TArray<FString> All, Own;
		TSet<FString> Scenes;
		for (const FString& Key : World::SortedKeys(Nodes))
		{
			const auto* N = Obj(Nodes, Key);
			const FString Type = N ? Str(*N, TEXT("type")) : FString();
			if (Type == TEXT("start")) All.Add(Key);
			if (Type == TEXT("call") && !N->HasField(TEXT("dialogue"))) Scenes.Add(Str(*N, TEXT("entry")));
			if (Type == TEXT("end") && N->HasField(TEXT("next"))) Scenes.Add(Str(*N, TEXT("next")));
		}
		for (const FString& Key : All) if (!Scenes.Contains(Key)) Own.Add(Key);
		// A talk may also begin with a scene that calls itself.
		return Own.IsEmpty() ? All : Own;
	}

	/** The named entry, or the first one in order of priority whose role is present and whose condition holds. Every
	 * speaker and role that the entry needs must be bound. */
	bool PickEntry(FTalk& T, const FJsonObject& Nodes, const FString& Wanted, EEntry Who, FString& Entry)
	{
		const auto& S = *FindTalk(*T.C.Root, T.Key);
		const FString Leader = Str(S, TEXT("leader"));
		TArray<TPair<int64, FString>> Entries;
		if (Wanted.IsEmpty()) for (const FString& Key : StartsOf(Nodes)) Entries.Add({Int(*Obj(Nodes, Key), TEXT("priority")), Key});
		else
		{
			const auto* N = Obj(Nodes, Wanted);
			if (!N) return T.Break(TEXT("missing_node"));
			// Whoever could begin at any node would begin behind the payment.
			const FString Type = Str(*N, TEXT("type"));
			if (Who == EEntry::Scene ? Type == TEXT("option") : Type != TEXT("start")) return T.Break(TEXT("missing_entry"));
			Entries.Add({0, Wanted});
		}
		Entries.Sort([](const auto& L, const auto& R) { return L.Key != R.Key ? L.Key < R.Key : L.Value.Compare(R.Value, ESearchCase::CaseSensitive) < 0; });
		FString Missing = TEXT("no_entry");
		for (const auto& Pair : Entries)
		{
			const auto* N = Obj(Nodes, Pair.Value);
			if (Wanted.IsEmpty() || Who == EEntry::Player)
			{
				const FString Role = Str(*N, TEXT("role"));
				FString Reason;
				if ((!Role.IsEmpty() && NamedPerson(S, Role).IsEmpty()) || Passes(T.C, S, *N, Leader, Reason) != EAnswer::Yes) continue;
			}
			bool bBound = true;
			for (const auto& Need : Arr(*N, TEXT("needs")))
				if (NamedPerson(S, Need->AsString()).IsEmpty())
				{
					bBound = false;
					Missing = TEXT("unbound_role_") + Need->AsString();
				}
			if (!bBound) continue;
			Entry = Pair.Value;
			return true;
		}
		return T.Break(Missing);
	}

	bool BindArguments(FTalk& T, const FJsonObject& Entry, const FJsonObject* Args)
	{
		if (!Matches(Obj(Entry, TEXT("inputs")), Args, false)) return T.Break(TEXT("invalid_arguments"));
		T.Row().SetObjectField(TEXT("locals"), Args ? Clone(*Args) : MakeShared<FJsonObject>());
		return true;
	}

	static void SetPlace(FJsonObject& Row, const FJsonObject& Place)
	{
		for (const TCHAR* Field : {TEXT("dialogue"), TEXT("version"), TEXT("cast")})
			if (const auto V = Place.TryGetField(Field)) Row.SetField(Field, V);
			else Row.RemoveField(Field);
	}

	/** A dialogue brings the speakers that its own definition binds, unless the talk or the caller has put somebody behind
	 * the name. They leave with the scene. */
	static void BindGuests(FJsonObject& S, const FJsonObject& D)
	{
		const auto* Own = Obj(D, TEXT("speakers"));
		if (!Own) return;
		auto Frames = Arr(S, TEXT("frames"));
		const auto* Top = Frames.IsEmpty() ? nullptr : World::AsRow(Frames.Last());
		auto Guests = Top ? Arr(*Top, TEXT("guests")) : FValues();
		const int32 Before = Guests.Num();
		for (const FString& Slot : World::SortedKeys(*Own))
		{
			const auto* Known = Obj(S, TEXT("speakers"));
			const auto* Bound = Obj(*Own, Slot);
			if (!Bound || Cast(S, Slot) != Slot || (Known && Known->HasField(Slot))) continue;
			Ensure(S, TEXT("speakers")).SetObjectField(Slot, Clone(*Bound));
			Guests.Add(MakeShared<FJsonValueString>(Slot));
		}
		if (!Top || Guests.Num() == Before) return;
		auto Frame = Clone(*Top);
		Frame->SetArrayField(TEXT("guests"), Guests);
		Frames.Last() = MakeShared<FJsonValueObject>(Frame);
		S.SetArrayField(TEXT("frames"), Frames);
	}

	/** Point the talk at the scene that a call or a page names, in its own graph or in another dialogue. */
	static bool OpenScene(FTalk& T, const FJsonObject& N, const FString& Local, FString& To)
	{
		auto& S = T.Row();
		To = Local;
		if (N.HasField(TEXT("dialogue")))
		{
			const auto* D = Definition(*T.C.Root, Str(N, TEXT("dialogue")));
			if (!D) return T.Break(TEXT("missing_dialogue"));
			S.SetStringField(TEXT("dialogue"), Str(*D, TEXT("dialogue")));
			S.SetNumberField(TEXT("version"), Int(*D, TEXT("version")));
			BindGuests(S, *D);
			if (!PickEntry(T, T.Nodes(), Local, EEntry::Scene, To)) return false;
		}
		return true;
	}

	bool Enter(FTalk& T, const FJsonObject& Call, FString& To)
	{
		auto& S = T.Row();
		auto Frames = Arr(S, TEXT("frames"));
		const FString Here = Str(S, TEXT("node"));
		const int64 Limit = Int(Call, TEXT("limit"));
		int64 Nested = 0;
		for (const auto& V : Frames)
			Nested += V->Type == EJson::Object && Str(*V->AsObject(), TEXT("call")) == Here && Str(*V->AsObject(), TEXT("dialogue")) == Str(S, TEXT("dialogue"));
		if (Frames.Num() >= MaxFrames || (Limit > 0 && Nested >= Limit))
		{
			To = Str(Call, TEXT("refused"));
			return !To.IsEmpty() || T.Break(TEXT("dialogue_depth"));
		}
		auto Frame = MakeShared<FJsonObject>();
		Frame->SetStringField(TEXT("call"), Here);
		Frame->SetStringField(TEXT("next"), Str(Call, TEXT("next")));
		Frame->SetObjectField(TEXT("locals"), Clone(Ensure(S, TEXT("locals"))));
		if (const auto* Types = Obj(Call, TEXT("returns"))) Frame->SetObjectField(TEXT("returns"), Clone(*Types));
		SetPlace(*Frame, S);
		// A called scene speaks with its own names. The caller says who stands behind them.
		auto Bound = MakeShared<FJsonObject>();
		if (const auto* Names = Obj(Call, TEXT("speakers")))
			for (const auto& Pair : Names->Values) Bound->SetStringField(FString(*Pair.Key), Cast(S, Str(*Names, FString(*Pair.Key))));
		FValue Args = Call.TryGetField(TEXT("args"));
		if (Args && !Bind(T.C, S, Args)) return T.Break(T.C.Error);
		Frames.Add(MakeShared<FJsonValueObject>(Frame));
		S.SetArrayField(TEXT("frames"), Frames);
		if (Bound->Values.Num()) S.SetObjectField(TEXT("cast"), Bound);
		else S.RemoveField(TEXT("cast"));
		if (!OpenScene(T, Call, Str(Call, TEXT("entry")), To)) return false;
		const auto* Entry = Obj(T.Nodes(), To);
		return Entry ? BindArguments(T, *Entry, Args && Args->Type == EJson::Object ? Args->AsObject().Get() : nullptr) : T.Break(TEXT("missing_node"));
	}

	bool Return(FTalk& T, const FJsonObject& End, FString& To)
	{
		auto& S = T.Row();
		auto Frames = Arr(S, TEXT("frames"));
		const auto Last = Frames.Pop();
		if (Last->Type == EJson::String) To = Last->AsString(); // v1 continuation
		else
		{
			if (Last->Type != EJson::Object) return T.Break(TEXT("invalid_frame"));
			const auto Frame = Last->AsObject();
			To = Str(*Frame, TEXT("next"));
			FValue Values = End.TryGetField(TEXT("values"));
			if (Values && !Bind(T.C, S, Values)) return T.Break(T.C.Error);
			const auto* Returned = World::AsRow(Values);
			if (!Matches(Obj(*Frame, TEXT("returns")), Returned, false)) return T.Break(TEXT("invalid_return"));
			auto Locals = Obj(*Frame, TEXT("locals")) ? Clone(*Obj(*Frame, TEXT("locals"))) : MakeShared<FJsonObject>();
			if (Returned) for (const auto& Pair : Returned->Values) Locals->SetField(Pair.Key, Pair.Value);
			S.SetObjectField(TEXT("locals"), Locals);
			SetPlace(S, *Frame);
			for (const auto& Guest : Arr(*Frame, TEXT("guests"))) Ensure(S, TEXT("speakers")).RemoveField(Guest->AsString());
			if (const auto* Rest = Obj(S, TEXT("speakers")); Rest && Rest->Values.IsEmpty()) S.RemoveField(TEXT("speakers"));
		}
		S.SetArrayField(TEXT("frames"), Frames);
		return true;
	}

	/** A page replaces the scene that ends. A caller above it still gets its return from the last page. */
	bool TurnPage(FTalk& T, const FJsonObject& End, FString& To)
	{
		FValue Args = End.TryGetField(TEXT("args"));
		if (Args && !Bind(T.C, T.Row(), Args)) return T.Break(T.C.Error);
		if (!OpenScene(T, End, Str(End, End.HasField(TEXT("dialogue")) ? TEXT("entry") : TEXT("next")), To)) return false;
		const auto* Entry = Obj(T.Nodes(), To);
		return Entry ? BindArguments(T, *Entry, World::AsRow(Args)) : T.Break(TEXT("missing_node"));
	}

	bool Route(FTalk& T, const FJsonObject& N, const FString& Field, FString& To)
	{
		const auto& S = *FindTalk(*T.C.Root, T.Key);
		const FString Subject = Resolve(S, Str(N, TEXT("actor"), TEXT("@leader")));
		FString Reason;
		FValue Answer;
		if (const auto Question = N.TryGetField(TEXT("ask")))
		{
			// One question and several tests of its answer. A bare name asks without arguments.
			FValue Spec = Question;
			if (Question->Type == EJson::String)
			{
				auto Plain = MakeShared<FJsonObject>();
				Plain->SetField(TEXT("ask"), Question);
				Spec = MakeShared<FJsonValueObject>(Plain);
			}
			Answer = Read(T.C, S, Spec, Subject, Reason);
			if (!Reason.IsEmpty()) return T.Break(Reason);
			if (!Answer || Answer->Type == EJson::Null) return T.C.Fail(TEXT("unknown"));
		}
		for (const auto& V : Arr(N, Field))
		{
			const auto& Row = *V->AsObject();
			auto Pass = EAnswer::Yes;
			if (Answer && Compares(Row)) Pass = Compare(Answer, Row, Reason) ? EAnswer::Yes : EAnswer::No;
			if (Pass == EAnswer::Yes && Reason.IsEmpty()) Pass = Passes(T.C, S, Row, Subject, Reason);
			if (!Reason.IsEmpty()) return T.Break(Reason);
			// A missing answer never selects another way.
			if (Pass == EAnswer::Unknown) return T.C.Fail(TEXT("unknown"));
			if (Pass == EAnswer::Yes)
			{
				To = Str(Row, TEXT("to"));
				break;
			}
		}
		return true;
	}
}
