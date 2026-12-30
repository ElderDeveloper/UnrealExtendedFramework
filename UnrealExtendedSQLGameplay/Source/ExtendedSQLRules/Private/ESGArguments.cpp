// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGExtensions.h"
#include "ESGPlan.h"
#include "ESGValidation.h"
#include "ESGWorkerDispatch.h"

namespace ESG
{
	const FProvider* FindProvider(const FString& Action);
}

namespace ESG::Arguments
{
	static bool KindOf(const FString& Name, EArgument& Out)
	{
		static const TMap<FString,EArgument> Kinds = {
			{TEXT("id"),EArgument::Id}, {TEXT("ids"),EArgument::Ids}, {TEXT("text"),EArgument::Text}, {TEXT("int"),EArgument::Int},
			{TEXT("count"),EArgument::Count}, {TEXT("number"),EArgument::Number}, {TEXT("bool"),EArgument::Bool}, {TEXT("object"),EArgument::Object},
			{TEXT("array"),EArgument::Array}, {TEXT("steps"),EArgument::Steps}, {TEXT("condition"),EArgument::Condition}, {TEXT("any"),EArgument::Any}};
		const auto* Found = Kinds.Find(Name);
		if (Found) Out = *Found;
		return Found != nullptr;
	}

	bool Parse(const FString& Text, FProvider& Out)
	{
		TArray<FString> Tokens;
		Text.ParseIntoArrayWS(Tokens);
		Out.bDeclared = true;
		bool bOutput = false;
		for (const FString& Token : Tokens)
		{
			if (Token == TEXT("...")) { Out.bOpen = true; continue; }
			if (Token == TEXT("ask")) { Out.bQuestion = true; continue; }
			if (Token == TEXT("live")) { Out.bQuestion = Out.bLive = true; continue; }
			if (Token == TEXT("view")) { Out.bQuestion = Out.bView = true; continue; }
			if (Token == TEXT("host")) { Out.bHost = true; continue; }
			if (Token == TEXT(">") && !bOutput) { bOutput = true; continue; }
			auto& Fields = bOutput ? Out.Outputs : Out.Arguments;
			FArgument Entry;
			FString Type, Default;
			if (!Token.Split(TEXT(":"),&Entry.Name,&Type) || !Id(Entry.Name) || Fields.ContainsByPredicate([&](const FArgument& A){ return A.Name == Entry.Name; })) return false;
			if (Type.Split(TEXT("="),&Type,&Default)) Entry.bOptional = !Default.IsEmpty();
			else if (Type.RemoveFromEnd(TEXT("?"))) Entry.bOptional = true;
			if (Type.Contains(TEXT("|")))
			{
				Entry.Kind = EArgument::Choice;
				Type.ParseIntoArray(Entry.Choices,TEXT("|"),false);
				for (const FString& Choice : Entry.Choices) if (!Id(Choice)) return false;
			}
			else if (!KindOf(Type,Entry.Kind)) return false;
			Fields.Add(MoveTemp(Entry));
		}
		return true;
	}

	static bool Matches(const FArgument& A, const FJsonObject& Args, const FJsonValue& V)
	{
		switch (A.Kind)
		{
		case EArgument::Id: return V.Type == EJson::String && Id(V.AsString());
		case EArgument::Ids: return IdList(Args,A.Name);
		case EArgument::Text: return V.Type == EJson::String;
		case EArgument::Int: return Int(Args,A.Name,MIN_int64) != MIN_int64;
		case EArgument::Count: return Int(Args,A.Name) > 0;
		case EArgument::Number: return V.Type == EJson::Number && FMath::IsFinite(V.AsNumber());
		case EArgument::Bool: return V.Type == EJson::Boolean;
		case EArgument::Object: return V.Type == EJson::Object;
		case EArgument::Array: case EArgument::Steps: return V.Type == EJson::Array;
		case EArgument::Condition: return V.Type == EJson::Object || V.Type == EJson::Array;
		case EArgument::Choice: return V.Type == EJson::String && A.Choices.Contains(V.AsString());
		default: return true;
		}
	}

	FString Mismatch(const FProvider& Provider, const FJsonObject& Args)
	{
		for (const auto& A : Provider.Arguments)
		{
			const auto* Slot = Args.Values.Find(*A.Name);
			if (!Slot || !*Slot)
			{
				if (!A.bOptional) return TEXT("missing_argument_") + A.Name;
			}
			else if (!Matches(A,Args,**Slot)) return TEXT("invalid_argument_") + A.Name;
		}
		return {};
	}

	FString BadOutput(const FProvider& Provider, const FJsonObject& Output)
	{
		for (const auto& A : Provider.Outputs)
		{
			const auto* Slot = Output.Values.Find(*A.Name);
			if (!Slot || !*Slot ? !A.bOptional : !Matches(A,Output,**Slot)) return A.Name;
		}
		return {};
	}

	/** A value that is filled in later, such as "@event.shop" or a parameter "$amount". */
	static bool IsName(const TSharedPtr<FJsonValue>& V)
	{
		if (!V || V->Type != EJson::String) return false;
		const FString Text = V->AsString();
		return Text.Len() > 1 && (Text[0] == TEXT('@') || Text[0] == TEXT('$'));
	}

	/** A whole plan may hold its steps as a list behind a condition, and bind names. The root may read SQL too. */
	enum class EPlace : uint8 { Step, Unit, Root };

	/** Walks authored steps and conditions as they are written, in every arm. The reasons are those of the run. */
	struct FWalk
	{
		const FESGContext& C;
		FString& Where;
		/** Nobody adds anything to these steps before they run, so what an operation needs has to be there. */
		bool bComplete = false;
		/** Nobody compares the answer of a question by itself, as a quest does with its measure. */
		bool bCompared = false;
		int32 Budget = 16384;

		FString Bad(const FString& Reason, const FString& Path) { Where = Path; return Reason; }
		FString Unknown(const FString& Key, const FString& Path)
		{
			return Bad(TEXT("unknown_argument_") + (Id(Key) ? Key : FString(TEXT("name"))),Path + TEXT(".") + Key);
		}
		// A name that starts with an underline is a note of the author.
		static bool IsNote(const FString& Key) { return Key.StartsWith(TEXT("_")); }

		FString Steps(const TArray<TSharedPtr<FJsonValue>>& List, const FString& Path, EPlace Place = EPlace::Step)
		{
			// Each of them is a call.
			if (List.Num() > 255) return Bad(TEXT("action_budget"),Path);
			for (int32 I=0; I<List.Num(); ++I)
			{
				const FString At = Path + FString::Printf(TEXT("[%d]"),I);
				if (!List[I] || List[I]->Type != EJson::Object) return Bad(TEXT("invalid_step"),At);
				if (const FString Problem = Step(*List[I]->AsObject(),At,Place); !Problem.IsEmpty()) return Problem;
			}
			return {};
		}

		FString Condition(const TSharedPtr<FJsonValue>& V, const FString& Path)
		{
			int32 Nodes = 128;
			return V ? Part(V,Path,0,Nodes) : FString();
		}
		FString Parts(const TArray<TSharedPtr<FJsonValue>>& List, const FString& Path, int32 Depth, int32& Nodes)
		{
			for (int32 I=0; I<List.Num(); ++I)
				if (const FString Problem = Part(List[I],Path + FString::Printf(TEXT("[%d]"),I),Depth+1,Nodes); !Problem.IsEmpty()) return Problem;
			return {};
		}
		FString Part(const TSharedPtr<FJsonValue>& V, const FString& Path, int32 Depth, int32& Nodes)
		{
			if (--Budget < 0) return {};
			if (Depth > 16 || --Nodes < 0) return Bad(TEXT("condition_budget"),Path);
			if (V && V->Type == EJson::Array) return Parts(V->AsArray(),Path,Depth,Nodes);
			if (!V || V->Type != EJson::Object) return Bad(TEXT("invalid_condition"),Path);
			const auto& O = *V->AsObject();
			static const TArray<FString> Operators = {TEXT("all"),TEXT("any"),TEXT("not"),TEXT("each"),TEXT("chance"),TEXT("ask")};
			FString Operator;
			int32 Found = 0;
			for (const FString& Key : Operators) if (O.HasField(Key)) { Operator = Key; ++Found; }
			if (Found != 1) return Bad(TEXT("mixed_operator"),Path);
			if (Operator == TEXT("ask"))
			{
				if (const FString Problem = Call(O,Path,true); !Problem.IsEmpty()) return Problem;
				return bCompared && NeedsComparison(O) ? Bad(TEXT("missing_comparison"),Path) : Bounds(O,Path);
			}
			static const TSet<FString> OfMembers = {TEXT("group"),TEXT("members"),TEXT("every"),TEXT("empty"),TEXT("at_least"),TEXT("at_most"),TEXT("is")};
			for (const auto& Pair : O.Values)
				if (!IsNote(FString(*Pair.Key)) && FString(*Pair.Key) != Operator && !(Operator == TEXT("each") && OfMembers.Contains(FString(*Pair.Key))) && !(Operator == TEXT("chance") && FString(*Pair.Key) == TEXT("slot")))
					return Unknown(FString(*Pair.Key),Path);
			const auto Child = O.TryGetField(Operator);
			const FString Inner = Path + TEXT(".") + Operator;
			if (Operator == TEXT("chance"))
			{
				const auto Slot = O.TryGetField(TEXT("slot"));
				const bool bOdds = IsName(Child) || (Child->Type == EJson::Number && Child->AsNumber() >= 0 && Child->AsNumber() <= 1);
				return bOdds && (!Slot || IsName(Slot) || (Slot->Type == EJson::String && Id(Slot->AsString()))) ? FString() : Bad(TEXT("invalid_chance"),Path);
			}
			if (Operator == TEXT("all") || Operator == TEXT("any"))
				return Child->Type == EJson::Array ? Parts(Child->AsArray(),Inner,Depth,Nodes) : Bad(TEXT("invalid_list"),Inner);
			if (Operator == TEXT("not")) return Part(Child,Inner,Depth+1,Nodes);
			const auto Group = O.TryGetField(TEXT("group"));
			const bool bEvery = Bool(O,TEXT("every")), bCounted = O.HasField(TEXT("at_least")) || O.HasField(TEXT("at_most")) || O.HasField(TEXT("is"));
			bool bMembers = Group ? !O.HasField(TEXT("members")) && (IsName(Group) || (Group->Type == EJson::String && Id(Group->AsString()))) : O.HasTypedField<EJson::Array>(TEXT("members"));
			for (const auto& Member : Arr(O,TEXT("members"))) bMembers &= IsName(Member) || (Member && Member->Type == EJson::String && Id(Member->AsString()));
			if (!bMembers || !OptionalFields(O,EJson::Boolean,{TEXT("every"),TEXT("empty")}) || bEvery == bCounted || (bEvery && !O.HasField(TEXT("empty"))))
				return Bad(TEXT("invalid_members"),Path);
			if (const FString Problem = Bounds(O,Path); !Problem.IsEmpty()) return Problem;
			int32 Own = 128;
			return Part(Child,Inner,Depth+1,Own);
		}

		/** True if the answer is declared as something else than yes or no and nothing is compared with it. */
		static bool NeedsComparison(const FJsonObject& O)
		{
			for (const TCHAR* Key : {TEXT("is"),TEXT("at_least"),TEXT("at_most")}) if (O.HasField(Key)) return false;
			const FString Name = Str(O,TEXT("ask")), Field = Str(O,TEXT("field"));
			const auto* P = FindProvider(Name == TEXT("rule_fact") ? FString(TEXT("rule_read")) : Name);
			if (!P || !P->bDeclared) return false;
			bool bKnown = false;
			for (const FString& Key : Field.IsEmpty() ? TArray<FString>{TEXT("value"),TEXT("count"),TEXT("amount"),TEXT("rank"),TEXT("status"),TEXT("phase")} : TArray<FString>{Field})
			{
				const auto* Known = P->Outputs.FindByPredicate([&](const FArgument& A){ return A.Name == Key; });
				if (!Known) continue;
				if (Known->Kind == EArgument::Bool || Known->Kind == EArgument::Any) return false;
				bKnown = true;
				if (!Known->bOptional) break;
			}
			return bKnown;
		}
		FString Bounds(const FJsonObject& O, const FString& Path)
		{
			for (const TCHAR* Key : {TEXT("at_least"),TEXT("at_most")})
			{
				const auto Bound = O.TryGetField(Key);
				if (!Bound || IsName(Bound) || Bound->Type == EJson::Number) continue;
				const FString Place = Path + TEXT(".") + Key;
				if (Bound->Type != EJson::Object) return Bad(TEXT("comparison_type"),Place);
				const auto& Formula = *Bound->AsObject();
				for (const TCHAR* Other : {TEXT("is"),TEXT("at_least"),TEXT("at_most")}) if (Formula.HasField(Other)) return Bad(TEXT("invalid_formula"),Place);
				for (const TCHAR* Scale : {TEXT("times"),TEXT("plus")})
					if (const auto V = Formula.TryGetField(Scale); V && V->Type != EJson::Number && !IsName(V)) return Bad(TEXT("invalid_formula"),Place);
				if (Str(Formula,TEXT("ask")).IsEmpty()) return Bad(TEXT("invalid_formula"),Place);
				if (const FString Problem = Call(Formula,Place,true); !Problem.IsEmpty()) return Problem;
			}
			return O.HasTypedField<EJson::Number>(TEXT("at_least")) && O.HasTypedField<EJson::Number>(TEXT("at_most")) && Num(O,TEXT("at_least")) > Num(O,TEXT("at_most")) ?
				Bad(TEXT("invalid_bounds"),Path) : FString();
		}

		static bool Common(const FString& Key, bool bQuestion, EPlace Place)
		{
			if (IsNote(Key)) return true;
			if (!bQuestion) return Key == TEXT("do") || Key == TEXT("when") || (Place != EPlace::Step && Key == TEXT("bind")) || (Place == EPlace::Root && Key == TEXT("sql_reads"));
			return Key == TEXT("ask") || Key == TEXT("is") || Key == TEXT("at_least") || Key == TEXT("at_most") || Key == TEXT("field") ||
				Key == TEXT("times") || Key == TEXT("plus");
		}

		FString Call(const FJsonObject& O, const FString& Path, bool bQuestion, EPlace At = EPlace::Step)
		{
			const FString Name = Str(O,bQuestion ? TEXT("ask") : TEXT("do"));
			if (--Budget < 0 || Name.StartsWith(TEXT("custom_"))) return {}; // Versions decide at the call.
			const auto* P = FindProvider(bQuestion && Name == TEXT("rule_fact") ? FString(TEXT("rule_read")) : Name);
			if (!P || (bQuestion && !P->bQuestion)) return Bad((bQuestion ? TEXT("unknown_question") : TEXT("missing_handler_") + Name),Path);
			// The plan of a guest keeps the limits of a guest, also in what it leaves for later.
			if (P->bHost && C.bResolvedIntent && bComplete) return Bad(TEXT("host_only"),Path);
			if (!P->bDeclared) return {};
			if (!P->bOpen)
				for (const auto& Pair : O.Values)
					if (!Common(FString(*Pair.Key),bQuestion,At) && !P->Arguments.ContainsByPredicate([&](const FArgument& A){ return A.Name.Equals(FString(*Pair.Key),ESearchCase::CaseSensitive); }))
						return Unknown(FString(*Pair.Key),Path);
			for (const auto& A : P->Arguments)
			{
				const auto* Slot = O.Values.Find(*A.Name);
				if (!Slot && bComplete && !A.bOptional) return Bad(TEXT("missing_argument_") + A.Name,Path);
				if (!Slot || !*Slot) continue;
				// A job, a trigger or an offer runs its steps as they are, perhaps much later. Another feature may
				// complete the ones that it keeps.
				const bool bOurs = P->Owner == TEXT("rules");
				TGuardValue<bool> Inner(bComplete,bOurs);
				TGuardValue<bool> Asked(bCompared,bOurs);
				const FString Place = Path + TEXT(".") + A.Name;
				FString Problem;
				if (A.Kind == EArgument::Steps && (*Slot)->Type == EJson::Array) Problem = Steps((*Slot)->AsArray(),Place,Name == TEXT("rule_page") ? EPlace::Unit : EPlace::Step);
				else if (A.Kind == EArgument::Condition && !IsName(*Slot)) Problem = Condition(*Slot,Place);
				if (!Problem.IsEmpty()) return Problem;
			}
			return {};
		}

		FString Step(const FJsonObject& O, const FString& Path, EPlace Place = EPlace::Step)
		{
			if (--Budget < 0) return {};
			const FString Name = Str(O,TEXT("do"));
			// A list of steps or a branch has no operation that could know another name.
			if (Name.IsEmpty())
				for (const auto& Pair : O.Values)
				{
					const bool bKnown = FString(*Pair.Key) == TEXT("when") || FString(*Pair.Key) == TEXT("do") || (O.HasField(TEXT("do")) ? Common(FString(*Pair.Key),false,Place) :
						Pair.Key == TEXT("then") || Pair.Key == TEXT("else"));
					if (!bKnown && !IsNote(FString(*Pair.Key))) return Unknown(FString(*Pair.Key),Path);
				}
			// These two ask by themselves. For every other operation "when" is the condition of a plan.
			const auto When = Name == TEXT("rule_evaluate") || Name == TEXT("rule_explain") ? nullptr : O.TryGetField(TEXT("when"));
			const bool bList = O.HasTypedField<EJson::Array>(TEXT("do"));
			if (Name == TEXT("rule_plan") || (Place != EPlace::Step && Name.IsEmpty() && !bList)) return Bad(TEXT("invalid_plan"),Path);
			if (Name == TEXT("rule_branch")) return Bad(TEXT("invalid_branch"),Path);
			if (Place == EPlace::Step)
			{
				if (When && (O.HasField(TEXT("do")) || !O.HasTypedField<EJson::Array>(TEXT("then")) || (O.HasField(TEXT("else")) && !O.HasTypedField<EJson::Array>(TEXT("else")))))
					return Bad(TEXT("invalid_branch"),Path);
				if (!When && Name.IsEmpty()) return Bad(TEXT("invalid_step"),Path);
			}
			for (const TCHAR* Arm : {TEXT("then"),TEXT("else")})
				if (When && Place == EPlace::Step)
					if (const FString Problem = Steps(Arr(O,Arm),Path + TEXT(".") + Arm); !Problem.IsEmpty()) return Problem;
			if (When)
				if (const FString Problem = Condition(When,Path + TEXT(".when")); !Problem.IsEmpty()) return Problem;
			return bList ? Steps(Arr(O,TEXT("do")),Path + TEXT(".do")) : Name.IsEmpty() ? FString() : Call(O,Path,false,Place);
		}
	};

	FString Check(const FESGContext& C, const FJsonObject& Plan, FString& Where)
	{
		FWalk Walk{C,Where,false,true};
		return Walk.Step(Plan,TEXT("plan"),EPlace::Root);
	}
}

FString ESG::CheckSteps(const FESGContext& C, const TArray<TSharedPtr<FJsonValue>>& Steps, FString& Where, const FString& Path, bool bComplete)
{
	Arguments::FWalk Walk{C,Where,bComplete,bComplete};
	return Walk.Steps(Steps,Path);
}
FString ESG::CheckCondition(const FESGContext& C, const TSharedPtr<FJsonValue>& Condition, FString& Where, const FString& Path, bool bComplete)
{
	Arguments::FWalk Walk{C,Where,bComplete,bComplete};
	return Walk.Condition(Condition,Path);
}
