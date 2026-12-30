// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGPlan.h"
#include "ESGValidation.h"
#include "ESGWorld.h"

namespace ESG::Dialogue
{
	using World::AsRow;

	// The fields that the runtime reads, by kind of node. A misspelled one is refused, a name that begins with an
	// underline is a note of the author.
	static const TSet<FString>* FieldsOf(const FString& Kind)
	{
		static const TMap<FString, TSet<FString>> Known = []
		{
			const TPair<const TCHAR*, const TCHAR*> Rows[] = {
				{TEXT("start"), TEXT("next inputs role priority when guard needs memory travels")},
				{TEXT("line"), TEXT("text variants picks after fallback words speaker by_role shows memory travels cap cooldown per options next decides timeout late late_guard late_when guard interrupt interrupts empty waits_for terms shows_votes actor optional")},
				{TEXT("option"), TEXT("button next only guard when says words locked cap per memory travels all_when split price declined shows")},
				{TEXT("check"), TEXT("guard when yes no tests ask answers actor memory travels")},
				{TEXT("roll"), TEXT("bonus threshold die yes no save_as reveal actor memory travels")},
				{TEXT("step"), TEXT("actions next guard when refused try service operation external owner returns timeout late leaving acknowledge actor rights memory travels")},
				{TEXT("call"), TEXT("entry args returns next dialogue speakers limit refused memory travels")},
				{TEXT("end"), TEXT("outcome complete values next dialogue entry args credit memory travels cap per leaves")}};
			TMap<FString, TSet<FString>> Out;
			for (const auto& Row : Rows)
			{
				TArray<FString> Names;
				FString(Row.Value).ParseIntoArrayWS(Names);
				Names.Add(TEXT("type"));
				// Any plain node can be the first one of a called scene.
				if (FCString::Strcmp(Row.Key, TEXT("option")) != 0) Names.AddUnique(TEXT("inputs"));
				Out.Add(Row.Key, TSet<FString>(Names));
			}
			return Out;
		}();
		return Known.Find(Kind);
	}

	static bool OneOf(const FString& Value, std::initializer_list<const TCHAR*> Names)
	{
		for (const TCHAR* Name : Names) if (Value.Equals(Name, ESearchCase::CaseSensitive)) return true;
		return false;
	}

	static bool Refers(const FString& Name) { return Id(Name.StartsWith(TEXT("@")) ? Name.Mid(1) : Name); }

	/** A guard, a price or a value names one fact, as "key" or as "fact". */
	static bool NamesFact(const FJsonObject& Spec) { return Id(FactOf(Spec)) && Spec.HasField(TEXT("key")) != Spec.HasField(TEXT("fact")); }

	static bool IsWaiting(const FJsonObject& N)
	{
		const FString Kind = Str(N, TEXT("type"));
		return Kind == TEXT("line") || (Kind == TEXT("step") && N.HasField(TEXT("service")));
	}

	/** One finding per mistake, with its node and field. */
	struct FInspector
	{
		const FESGContext& C;
		const FJsonObject& Nodes;
		const FJsonObject* Texts;
		bool bSaved;
		/** A published dialogue remembers its nodes under its own name. */
		bool bNamed;
		TArray<FProblem>& Findings;
		TArray<FProblem>* Warnings;

		void Bad(const FString& Node, const FString& Field, const FString& Reason, bool bShape = true) { Findings.Add({Node, Field, Reason, bShape}); }
		void Doubt(const FString& Node, const FString& Field, const FString& Reason, bool bBetween = false) { if (Warnings) Warnings->Add({Node, Field, Reason, false, bBetween}); }

		// Every way out of a node. Edge options belong to a menu, all others lead to plain nodes.
		static void Ways(const FJsonObject& N, TFunctionRef<void(const FString& Field, const FString& To, bool bOption)> Visit)
		{
			for (const auto& Edge : Arr(N, TEXT("options"))) Visit(TEXT("options"), Edge->Type == EJson::String ? Edge->AsString() : FString(), true);
			for (const TCHAR* Field : {TEXT("tests"), TEXT("interrupts")})
				for (const auto& V : Arr(N, Field)) Visit(Field, AsRow(V) ? Str(*AsRow(V), TEXT("to")) : FString(), false);
			for (const TCHAR* Field : {TEXT("next"), TEXT("yes"), TEXT("no"), TEXT("entry"), TEXT("refused"), TEXT("late"), TEXT("interrupt"), TEXT("empty"), TEXT("declined")})
			{
				// The entry of another dialogue is checked where that dialogue is known.
				if (!N.HasField(Field) || (N.HasField(TEXT("dialogue")) && FCString::Strcmp(Field, TEXT("entry")) == 0)) continue;
				Visit(Field, Str(N, Field), false);
			}
		}

		void Guard(const FString& Key, const FJsonObject& N, const TCHAR* Field)
		{
			if (!N.HasField(Field)) return;
			const auto* G = Obj(N, Field);
			if (!G || !NamesFact(*G) || (G->HasField(TEXT("owner")) && !Refers(Str(*G, TEXT("owner")))) ||
				!OptionalIntegers(*G, {TEXT("min"), TEXT("max")})) return Bad(Key, Field, TEXT("invalid_guard"));
			if (bSaved) return;
			if (Int(*G, TEXT("min"), 1) > Int(*G, TEXT("max"), MAX_int64)) Bad(Key, Field, TEXT("invalid_bounds"));
			for (const auto& Pair : G->Values)
				if (!OneOf(FString(*Pair.Key), {TEXT("key"), TEXT("fact"), TEXT("owner"), TEXT("min"), TEXT("max")}) && !FString(*Pair.Key).StartsWith(TEXT("_")))
					Bad(Key, FString(Field) + TEXT(".") + FString(*Pair.Key), TEXT("unknown_argument_") + FString(*Pair.Key), false);
		}

		/** The core checks what every feature knows. A value of the talk is put in when the time has come, so a question of
		 * Rules stands here for a condition about it and a name for a number. Every place in a report stays the same. */
		static FValue StandIn(const FValue& V, bool bCondition)
		{
			if (!V) return V;
			if (V->Type == EJson::Array)
			{
				FValues Items = V->AsArray();
				for (FValue& Item : Items) Item = StandIn(Item, bCondition);
				return MakeShared<FJsonValueArray>(MoveTemp(Items));
			}
			const auto* O = AsRow(V);
			if (!O) return V;
			const bool bLocal = O->HasField(TEXT("local"));
			if (bLocal && !bCondition) return MakeShared<FJsonValueString>(TEXT("@local"));
			auto Row = MakeShared<FJsonObject>();
			for (const auto& Pair : O->Values)
				if (Pair.Key != TEXT("local"))
					Row->SetField(FString(*Pair.Key), StandIn(Pair.Value, FString(*Pair.Key).EndsWith(TEXT("when"), ESearchCase::CaseSensitive) || OneOf(FString(*Pair.Key), {TEXT("all"), TEXT("any"), TEXT("not"), TEXT("each"), TEXT("only")})));
			if (bLocal)
			{
				Row->SetStringField(TEXT("ask"), TEXT("rule_read"));
				Row->SetStringField(TEXT("key"), TEXT("local"));
				if (!Row->HasField(TEXT("is")) && !Row->HasField(TEXT("at_least")) && !Row->HasField(TEXT("at_most"))) Row->SetNumberField(TEXT("is"), 1);
			}
			return MakeShared<FJsonValueObject>(Row);
		}
		/** What the core has found, unless something better has been said about the same place. */
		void Found(const FString& Key, const FString& Where, const FString& Problem)
		{
			if (!Problem.IsEmpty() && !Findings.ContainsByPredicate([&](const FProblem& P) { return P.Node == Key && P.Field == Where; })) Bad(Key, Where, Problem, false);
		}

		void Condition(const FString& Key, const FString& Field, const FValue& V)
		{
			if (!V) return;
			if (V->Type != EJson::Object && V->Type != EJson::Array) return Bad(Key, Field, TEXT("invalid_condition"));
			if (bSaved) return;
			Leaves(Key, Field, V);
			FString Where;
			const FString Problem = CheckCondition(C, StandIn(V, true), Where, Field, true);
			Found(Key, Where, Problem);
		}

		/** Every part of a condition asks something, compares a value of the talk or joins other parts. With a misspelled
		 * "ask" it would do nothing of this, and nobody would hear of it before the talk stands still. */
		void Leaves(const FString& Key, const FString& Path, const FValue& V)
		{
			if (V && V->Type == EJson::Array)
			{
				const auto& Parts = V->AsArray();
				for (int32 I = 0; I < Parts.Num(); ++I) Leaves(Key, FString::Printf(TEXT("%s[%d]"), *Path, I), Parts[I]);
				return;
			}
			const auto* O = AsRow(V);
			if (!O) return Bad(Key, Path, TEXT("invalid_condition"), false);
			int32 Kinds = 0;
			for (const TCHAR* Kind : {TEXT("ask"), TEXT("local"), TEXT("chance"), TEXT("all"), TEXT("any"), TEXT("not"), TEXT("each")}) Kinds += O->HasField(Kind);
			if (Kinds != 1) return Bad(Key, Path, Kinds ? TEXT("mixed_operator") : TEXT("missing_question"), false);
			if (Str(*O, TEXT("ask")) == TEXT("dialogue_times") && O->HasField(TEXT("node")) && !O->HasField(TEXT("dialogue")) && Str(*O, TEXT("per")) != TEXT("session")) NeedsName(Key, Path);
			for (const TCHAR* Part : {TEXT("all"), TEXT("any"), TEXT("not"), TEXT("each")}) if (const auto Child = O->TryGetField(Part)) Leaves(Key, Path + TEXT(".") + Part, Child);
		}

		/** Nobody remembers a node beyond its talk if neither the dialogue nor the node has a name. A draft may still get one. */
		void NeedsName(const FString& Key, const FString& Field)
		{
			if (bNamed) return;
			if (Warnings) Doubt(Key, Field, TEXT("missing_memory"));
			else Bad(Key, Field, TEXT("missing_memory"), false);
		}

		/** The conditions of steps, also those inside their branches and lists. */
		void StepConditions(const FString& Key, const FString& Path, const FValues& Steps)
		{
			for (int32 I = 0; I < Steps.Num(); ++I)
			{
				const auto* Step = AsRow(Steps[I]);
				if (!Step) continue;
				const FString Place = FString::Printf(TEXT("%s[%d]"), *Path, I);
				if (const auto When = Step->TryGetField(TEXT("when"))) Leaves(Key, Place + TEXT(".when"), When);
				for (const TCHAR* Part : {TEXT("then"), TEXT("else"), TEXT("do")})
					if (Step->HasTypedField<EJson::Array>(Part)) StepConditions(Key, Place + TEXT(".") + Part, Arr(*Step, Part));
			}
		}

		/** A field that means nothing without another one is a mistake that nobody would notice. */
		void Needs(const FString& Key, const FJsonObject& N, std::initializer_list<const TCHAR*> Fields, bool bHas, const TCHAR* Reason)
		{
			if (!bHas) for (const TCHAR* Field : Fields) if (N.HasField(Field)) Bad(Key, Field, Reason, false);
		}

		/** A literal, {"local"}, a fact with a key, or a question. */
		bool Source(const FValue& V, bool bNumber) const
		{
			if (!V) return false;
			if (V->Type == EJson::Number) return FMath::IsFinite(V->AsNumber()) && (!bNumber || static_cast<int64>(V->AsNumber()) == V->AsNumber());
			if (V->Type == EJson::String) return !bNumber && Refers(V->AsString());
			const auto* O = AsRow(V);
			if (!O) return false;
			if (O->HasField(TEXT("local"))) return O->Values.Num() == 1 && Id(Str(*O, TEXT("local")));
			if (O->HasField(TEXT("ask"))) return Id(Str(*O, TEXT("ask")));
			return NamesFact(*O) && (!O->HasField(TEXT("owner")) || Refers(Str(*O, TEXT("owner"))));
		}

		void Number(const FString& Key, const FJsonObject& N, const TCHAR* Field, int64 Low, int64 High)
		{
			const auto V = N.TryGetField(Field);
			if (!V) return;
			if (!Source(V, true) || (V->Type == EJson::Number && (Int(N, Field) < Low || Int(N, Field) > High))) return Bad(Key, Field, TEXT("invalid_value"));
			Question(Key, Field, V);
		}

		/** The question behind a value, checked as if a condition asked it. */
		void Question(const FString& Key, const FString& Field, const FValue& V)
		{
			const auto* O = AsRow(V);
			if (bSaved || !O || !O->HasField(TEXT("ask"))) return;
			// A value is wanted here and no yes, so the author compares nothing.
			auto Asked = MakeShared<FJsonObject>(*O);
			if (!Asked->HasField(TEXT("is")) && !Asked->HasField(TEXT("at_least")) && !Asked->HasField(TEXT("at_most"))) Asked->SetNumberField(TEXT("at_least"), 0);
			FString Where;
			const FString Problem = CheckCondition(C, StandIn(MakeShared<FJsonValueObject>(Asked), true), Where, Field, true);
			if (!Problem.IsEmpty()) Bad(Key, Where, Problem, false);
		}

		void Speech(const FString& Key, const FString& Prefix, const FJsonObject& Row, std::initializer_list<const TCHAR*> Allowed)
		{
			if (!OptionalIds(Row, {TEXT("text"), TEXT("speaker")}) || !OptionalFields(Row, EJson::Object, {TEXT("words"), TEXT("shows")})) Bad(Key, Prefix, TEXT("invalid_speech"));
			if (bSaved) return;
			for (const auto& Pair : Row.Values)
				if (!OneOf(FString(*Pair.Key), Allowed) && !FString(*Pair.Key).StartsWith(TEXT("_"))) Bad(Key, Prefix + TEXT(".") + FString(*Pair.Key), TEXT("unknown_argument_") + FString(*Pair.Key), false);
			Words(Key, Prefix, Row);
		}

		void Words(const FString& Key, const FString& Prefix, const FJsonObject& Row)
		{
			const auto* List = Obj(Row, TEXT("words"));
			if (!List || bSaved) return;
			if (List->Values.Num() > 32) Bad(Key, Prefix, TEXT("invalid_words"), false);
			for (const auto& Pair : List->Values)
			{
				if (!Id(FString(*Pair.Key)) || !Source(Pair.Value, false)) Bad(Key, Prefix + TEXT("words.") + FString(*Pair.Key), TEXT("invalid_words"), false);
				Question(Key, Prefix + TEXT("words.") + Pair.Key, Pair.Value);
			}
		}

		/** A text of the catalog in every language: the same arguments, and each of them known. */
		void Text(const FString& Key, const FString& Field, const FString& Name, const FJsonObject* WordRow, bool bMayMiss = false)
		{
			if (bSaved || !Texts || Name.IsEmpty()) return;
			const auto* Languages = Obj(*Texts, Name);
			if (!Languages || !Languages->HasTypedField<EJson::String>(TEXT("en")) || Languages->Values.Num() > 32)
			{
				if (bMayMiss) return Doubt(Key, Field, TEXT("missing_text"));
				return Bad(Key, Field, TEXT("missing_text"), false);
			}
			TSet<FString> First, Numbers;
			if (!PatternNames(Str(*Languages, TEXT("en")), First, Numbers)) return Bad(Key, Field, TEXT("invalid_translation"), false);
			for (const auto& Pair : Languages->Values)
			{
				TSet<FString> Names;
				if (!Id(FString(*Pair.Key)) || Pair.Value->Type != EJson::String || !PatternNames(Pair.Value->AsString(), Names, Numbers) ||
					Names.Num() != First.Num() || !First.Includes(Names)) return Bad(Key, Field + TEXT(".") + Pair.Key, TEXT("invalid_translation"), false);
			}
			const auto* List = WordRow ? Obj(*WordRow, TEXT("words")) : nullptr;
			for (const FString& Argument : First)
			{
				const auto V = List ? List->TryGetField(Argument) : nullptr;
				if (!V || (Numbers.Contains(Argument) && V->Type == EJson::String)) return Bad(Key, Field, TEXT("invalid_translation"), false);
			}
		}

		static bool Priorities(const FValues& Rows, FString& Reason)
		{
			TSet<int64> Seen;
			for (const auto& V : Rows)
			{
				const auto* R = AsRow(V);
				const int64 Priority = R ? Int(*R, TEXT("priority"), MIN_int64) : MIN_int64;
				if (Priority < MIN_int32 || Priority > MAX_int32 || !Id(Str(*R, TEXT("to")))) { Reason = TEXT("invalid_route"); return false; }
				if (Seen.Contains(Priority)) { Reason = TEXT("tied_priority"); return false; }
				Seen.Add(Priority);
			}
			return true;
		}

		void Routes(const FString& Key, const FJsonObject& N, const TCHAR* Field)
		{
			if (!N.HasField(Field)) return;
			const auto& Rows = Arr(N, Field);
			FString Reason;
			if (Rows.IsEmpty() || Rows.Num() > 32) return Bad(Key, Field, TEXT("invalid_route"));
			if (!Priorities(Rows, Reason)) return Bad(Key, Field, Reason);
			const bool bAnswers = N.HasField(TEXT("ask"));
			for (int32 I = 0; I < Rows.Num(); ++I)
			{
				const auto& R = *AsRow(Rows[I]);
				const FString Place = FString::Printf(TEXT("%s[%d]"), Field, I);
				const bool bCompares = R.HasField(TEXT("is")) || R.HasField(TEXT("at_least")) || R.HasField(TEXT("at_most"));
				if (!R.HasField(TEXT("when")) && !R.HasField(TEXT("guard")) && !(bAnswers && bCompares)) Bad(Key, Place, TEXT("missing_condition"));
				if (bCompares && !bAnswers) Bad(Key, Place, TEXT("missing_question"));
				Guard(Key, R, TEXT("guard"));
				Condition(Key, Place + TEXT(".when"), R.TryGetField(TEXT("when")));
				if (bSaved) continue;
				for (const auto& Pair : R.Values)
					if (!OneOf(FString(*Pair.Key), {TEXT("id"), TEXT("priority"), TEXT("to"), TEXT("when"), TEXT("guard"), TEXT("is"), TEXT("at_least"), TEXT("at_most")}) && !FString(*Pair.Key).StartsWith(TEXT("_")))
						Bad(Key, Place + TEXT(".") + FString(*Pair.Key), TEXT("unknown_argument_") + FString(*Pair.Key), false);
			}
		}

		void Line(const FString& Key, const FJsonObject& N)
		{
			const auto& Options = Arr(N, TEXT("options"));
			if (!IdList(N, TEXT("options")) || Options.Num() > 32) Bad(Key, TEXT("options"), TEXT("invalid_menu"));
			if (!Options.IsEmpty() && N.HasField(TEXT("next"))) Bad(Key, TEXT("next"), TEXT("mixed_menu"));
			if (!OneOf(Str(N, TEXT("decides"), TEXT("leader")), {TEXT("leader"), TEXT("anyone"), TEXT("vote")}) || !OptionalIds(N, {TEXT("decides")})) Bad(Key, TEXT("decides"), TEXT("invalid_policy"));
			if (!OptionalIntegers(N, {TEXT("timeout")}, 0, MAX_int32)) Bad(Key, TEXT("timeout"), TEXT("invalid_time"));
			if (N.HasField(TEXT("interrupt")) && !N.HasField(TEXT("guard"))) Bad(Key, TEXT("interrupt"), TEXT("missing_condition"));
			if (N.HasField(TEXT("interrupt")) && N.HasField(TEXT("interrupts"))) Bad(Key, TEXT("interrupts"), TEXT("mixed_routes"));
			const auto& Variants = Arr(N, TEXT("variants"));
			if (!bSaved && N.HasField(TEXT("variants")) && (!N.HasTypedField<EJson::Array>(TEXT("variants")) || Variants.IsEmpty() || Variants.Num() > 256)) Bad(Key, TEXT("variants"), TEXT("invalid_variants"));
			TSet<FString> Seen;
			bool bAlways = false;
			for (int32 I = 0; I < Variants.Num(); ++I)
			{
				const auto* O = AsRow(Variants[I]);
				const FString Place = FString::Printf(TEXT("variants[%d]"), I), Name = O ? Str(*O, TEXT("text")) : Variants[I]->Type == EJson::String ? Variants[I]->AsString() : FString();
				if (!Id(Name) || Seen.Contains(Name) || (O && (Num(*O, TEXT("weight"), 1) <= 0 || !OptionalFields(*O, EJson::Number, {TEXT("weight")}) || !OptionalIntegers(*O, {TEXT("rank")}))))
				{
					Bad(Key, Place, TEXT("invalid_variants"));
					continue;
				}
				Seen.Add(Name);
				bAlways |= !O || (!O->HasField(TEXT("when")) && !O->HasField(TEXT("guard")));
				if (O)
				{
					Speech(Key, Place, *O, {TEXT("text"), TEXT("speaker"), TEXT("words"), TEXT("shows"), TEXT("when"), TEXT("guard"), TEXT("weight"), TEXT("rank")});
					Guard(Key, *O, TEXT("guard"));
					Condition(Key, Place + TEXT(".when"), O->TryGetField(TEXT("when")));
				}
				Text(Key, Place, Name, O && O->HasField(TEXT("words")) ? O : &N);
			}
			if (const auto* Roles = Obj(N, TEXT("by_role")))
				for (const auto& Pair : Roles->Values)
				{
					const auto* Row = AsRow(Pair.Value);
					const FString Place = TEXT("by_role.") + FString(*Pair.Key);
					if (!Row)
					{
						if (!bSaved) Bad(Key, Place, TEXT("invalid_speech"));
						continue;
					}
					Speech(Key, Place, *Row, {TEXT("text"), TEXT("speaker"), TEXT("words"), TEXT("shows")});
					Text(Key, Place, Str(*Row, TEXT("text")), Row->HasField(TEXT("words")) ? Row : &N);
				}
			if (bSaved) return;
			if (!OptionalFields(N, EJson::Boolean, {TEXT("optional")})) Bad(Key, TEXT("optional"), TEXT("invalid_policy"));
			if (!Variants.IsEmpty() && !bAlways && !N.HasField(TEXT("fallback")) && !Bool(N, TEXT("optional"))) Bad(Key, TEXT("fallback"), TEXT("missing_fallback"), false);
			if (!OneOf(Str(N, TEXT("picks"), TEXT("shuffle")), {TEXT("first"), TEXT("random"), TEXT("sequence"), TEXT("shuffle"), TEXT("best")}) ||
				!OneOf(Str(N, TEXT("after"), TEXT("cycle")), {TEXT("cycle"), TEXT("stop")}) || !OptionalIds(N, {TEXT("picks"), TEXT("after")})) Bad(Key, TEXT("picks"), TEXT("invalid_policy"));
			const bool bTimed = Int(N, TEXT("timeout")) > 0;
			if (N.HasField(TEXT("waits_for")) && (!bTimed || Options.IsEmpty())) Bad(Key, TEXT("waits_for"), TEXT("missing_deadline"), false);
			Needs(Key, N, {TEXT("late")}, bTimed, TEXT("missing_deadline"));
			Needs(Key, N, {TEXT("late_when"), TEXT("late_guard")}, N.HasField(TEXT("late")), TEXT("missing_late"));
			Needs(Key, N, {TEXT("guard")}, N.HasField(TEXT("interrupt")), TEXT("missing_interrupt"));
			if (!IdList(N, TEXT("terms"))) Bad(Key, TEXT("terms"), TEXT("invalid_words"), false);
			else if (N.HasField(TEXT("terms")))
			{
				// Without its word a term would let every change pass.
				TSet<FString> Known;
				auto Named = [&](const FJsonObject* Row) { if (const auto* List = Row ? Obj(*Row, TEXT("words")) : nullptr) for (const auto& Pair : List->Values) Known.Add(FString(*Pair.Key)); };
				Named(&N);
				for (const auto& V : Variants) Named(AsRow(V));
				if (const auto* Roles = Obj(N, TEXT("by_role"))) for (const auto& Pair : Roles->Values) Named(AsRow(Pair.Value));
				for (const auto& Term : Arr(N, TEXT("terms"))) if (!Known.Contains(Term->AsString())) Bad(Key, TEXT("terms"), TEXT("unknown_word"), false);
			}
			if (!OptionalFields(N, EJson::Boolean, {TEXT("shows_votes")})) Bad(Key, TEXT("shows_votes"), TEXT("invalid_policy"));
			if (Bool(N, TEXT("shows_votes")))
				for (const auto& Edge : Options)
					if (const auto* O = Obj(Nodes, Edge->AsString()))
						for (const TCHAR* Field : {TEXT("only"), TEXT("guard"), TEXT("when"), TEXT("cap")})
							// Counting votes in public would tell of an answer that somebody cannot see.
							if (O->HasField(Field)) Bad(Key, TEXT("shows_votes"), TEXT("hidden_choice"), false);
			Text(Key, TEXT("text"), Str(N, TEXT("text")), &N);
			Text(Key, TEXT("fallback"), Str(N, TEXT("fallback")), &N);
			Words(Key, TEXT(""), N);
		}

		void Option(const FString& Key, const FJsonObject& N)
		{
			if (!Id(Str(N, TEXT("button")))) Bad(Key, TEXT("button"), TEXT("missing_button"));
			if (const auto Only = N.TryGetField(TEXT("only")))
			{
				const FValues List = Only->Type == EJson::Array ? Only->AsArray() : FValues{Only};
				if (List.IsEmpty() || List.ContainsByPredicate([](const FValue& V) { return !V || V->Type != EJson::String || !Refers(V->AsString()); })) Bad(Key, TEXT("only"), TEXT("invalid_audience"));
			}
			if (N.HasField(TEXT("price")))
			{
				const auto* Price = Obj(N, TEXT("price"));
				if (!Price || !Refers(Str(*Price, TEXT("payer"))) || NamesFact(*Price) != Price->HasField(TEXT("amount")) || !OptionalIds(*Price, {TEXT("key"), TEXT("fact")}) ||
					!OptionalIntegers(*Price, {TEXT("timeout")}, 1, MAX_int32)) Bad(Key, TEXT("price"), TEXT("invalid_price"));
				else
				{
					Number(Key, *Price, TEXT("amount"), 1, MAX_int32);
					if (!bSaved)
						for (const auto& Pair : Price->Values)
							if (!OneOf(FString(*Pair.Key), {TEXT("payer"), TEXT("key"), TEXT("fact"), TEXT("amount"), TEXT("timeout")}) && !FString(*Pair.Key).StartsWith(TEXT("_")))
								Bad(Key, TEXT("price.") + FString(*Pair.Key), TEXT("unknown_argument_") + FString(*Pair.Key), false);
				}
			}
			if (bSaved) return;
			if (N.HasField(TEXT("declined")) && !N.HasField(TEXT("price"))) Bad(Key, TEXT("declined"), TEXT("missing_price"), false);
			if (N.HasField(TEXT("cap")) && !N.HasField(TEXT("memory")) && !OneOf(Str(N, TEXT("per"), TEXT("session")), {TEXT("session")})) NeedsName(Key, TEXT("per"));
			if (!OptionalIds(N, {TEXT("says"), TEXT("locked")}) || !OptionalFields(N, EJson::Boolean, {TEXT("split")}) || (N.HasField(TEXT("split")) && !N.HasField(TEXT("all_when")))) Bad(Key, TEXT("says"), TEXT("invalid_option"));
			Condition(Key, TEXT("all_when"), N.TryGetField(TEXT("all_when")));
			Words(Key, TEXT(""), N);
			Text(Key, TEXT("button"), Str(N, TEXT("button")), &N, true);
			Text(Key, TEXT("says"), Str(N, TEXT("says")), &N);
			Text(Key, TEXT("locked"), Str(N, TEXT("locked")), &N);
		}

		void Check(const FString& Key, const FJsonObject& N)
		{
			if (!N.HasField(TEXT("tests")))
			{
				if (!N.HasField(TEXT("guard")) && !N.HasField(TEXT("when"))) Bad(Key, TEXT("guard"), TEXT("missing_condition"));
				if (!N.HasField(TEXT("yes"))) Bad(Key, TEXT("yes"), TEXT("missing_target"));
				if (!N.HasField(TEXT("no"))) Bad(Key, TEXT("no"), TEXT("missing_fallback"));
				return;
			}
			if (N.HasField(TEXT("yes")) || N.HasField(TEXT("guard")) || N.HasField(TEXT("when"))) Bad(Key, TEXT("tests"), TEXT("mixed_routes"));
			if (const auto Ask = N.TryGetField(TEXT("ask")))
			{
				if (Ask->Type != EJson::Object && !Id(Ask->Type == EJson::String ? Ask->AsString() : FString())) Bad(Key, TEXT("ask"), TEXT("missing_question"));
				if (!bSaved && Ask->Type == EJson::Object && !Source(Ask, false)) Bad(Key, TEXT("ask"), TEXT("invalid_value"));
				Question(Key, TEXT("ask"), Ask);
			}
			if (N.HasField(TEXT("no"))) return;
			// Without a fallback the tests have to name every answer that the question can give.
			auto Domain = Arr(N, TEXT("answers"));
			for (const auto& V : Arr(N, TEXT("tests")))
			{
				const auto* R = AsRow(V);
				if (!R || R->HasField(TEXT("when")) || R->HasField(TEXT("guard")) || R->HasField(TEXT("at_least")) || R->HasField(TEXT("at_most"))) continue;
				const auto Is = R->TryGetField(TEXT("is"));
				if (!Is) continue;
				const FValues Items = Is->Type == EJson::Array ? Is->AsArray() : FValues{Is};
				Domain.RemoveAll([&](const FValue& Answer) { return Items.ContainsByPredicate([&](const FValue& Item) { return Item && Answer && Same(*Item, *Answer); }); });
			}
			if (!N.HasField(TEXT("ask")) || Arr(N, TEXT("answers")).IsEmpty() || !Domain.IsEmpty()) Bad(Key, TEXT("no"), TEXT("missing_fallback"));
		}

		void Step(const FString& Key, const FJsonObject& N)
		{
			if (!OptionalFields(N, EJson::Array, {TEXT("actions")})) Bad(Key, TEXT("actions"), TEXT("invalid_step"));
			if (N.HasField(TEXT("refused")) && !N.HasField(TEXT("guard")) && !N.HasField(TEXT("when")) && !N.HasField(TEXT("service")) && !Bool(N, TEXT("try"))) Bad(Key, TEXT("refused"), TEXT("missing_condition"));
			if (N.HasField(TEXT("try")) && (!OptionalFields(N, EJson::Boolean, {TEXT("try")}) || !N.HasField(TEXT("refused")) || N.HasField(TEXT("service")))) Bad(Key, TEXT("try"), TEXT("missing_fallback"));
			if (N.HasField(TEXT("service")))
			{
				if (!Id(Str(N, TEXT("service"))) || !Id(Str(N, TEXT("operation"))) || N.HasField(TEXT("actions")) || !OptionalFields(N, EJson::Boolean, {TEXT("external"), TEXT("acknowledge")}) || !OptionalIds(N, {TEXT("owner")})) Bad(Key, TEXT("service"), TEXT("invalid_service"));
				if (!OptionalIntegers(N, {TEXT("timeout")}, 0, MAX_int32)) Bad(Key, TEXT("timeout"), TEXT("invalid_time"));
				if (!bSaved) Needs(Key, N, {TEXT("late")}, Int(N, TEXT("timeout")) > 0, TEXT("missing_deadline"));
			}
			else if (!bSaved)
				for (const TCHAR* Field : {TEXT("operation"), TEXT("external"), TEXT("owner"), TEXT("returns"), TEXT("timeout"), TEXT("late"), TEXT("leaving"), TEXT("acknowledge")})
					if (N.HasField(Field)) Bad(Key, Field, TEXT("missing_service"), false);
			if (!bSaved && !ValidSettings(N)) Bad(Key, TEXT("leaving"), TEXT("invalid_policy"));
			if (bSaved) return;
			if (!OneOf(Str(N, TEXT("rights"), TEXT("host")), {TEXT("host"), TEXT("player")}) || !OptionalIds(N, {TEXT("rights")})) Bad(Key, TEXT("rights"), TEXT("invalid_policy"));
			const auto& Work = Arr(N, TEXT("actions"));
			if (Work.Num() > 64) Bad(Key, TEXT("actions"), TEXT("step_limit"), false);
			for (int32 I = 0; I < Work.Num(); ++I)
				if (!AsRow(Work[I])) return Bad(Key, FString::Printf(TEXT("actions[%d]"), I), TEXT("invalid_step"), false);
			// With the rights of a player a step can do nothing that is reserved for the host.
			FESGContext Doer;
			Doer.Root = C.Root;
			Doer.bResolvedIntent = Str(N, TEXT("rights")) == TEXT("player");
			StepConditions(Key, TEXT("actions"), Work);
			FString Where;
			const FString Problem = CheckSteps(Doer, StandIn(MakeShared<FJsonValueArray>(Work), false)->AsArray(), Where, TEXT("actions"), true);
			Found(Key, Where, Problem);
		}

		void Call(const FString& Key, const FJsonObject& N)
		{
			const bool bAway = N.HasField(TEXT("dialogue"));
			if (!OptionalIds(N, {TEXT("dialogue"), TEXT("entry")})) Bad(Key, TEXT("dialogue"), TEXT("missing_dialogue"));
			if (!OptionalIntegers(N, {TEXT("limit")}, 1, MaxFrames)) Bad(Key, TEXT("limit"), TEXT("invalid_limit"));
			if (N.HasField(TEXT("limit")) && !N.HasField(TEXT("refused"))) Bad(Key, TEXT("refused"), TEXT("missing_fallback"));
			if (const auto* Names = Obj(N, TEXT("speakers")))
			{
				for (const auto& Pair : Names->Values) if (!Id(FString(*Pair.Key)) || !Id(Str(*Names, FString(*Pair.Key)))) Bad(Key, TEXT("speakers.") + FString(*Pair.Key), TEXT("invalid_speaker"));
			}
			else if (N.HasField(TEXT("speakers"))) Bad(Key, TEXT("speakers"), TEXT("invalid_speaker"));
			if (bAway) return;
			const auto* Entry = Obj(Nodes, Str(N, TEXT("entry")));
			if (!Entry) Bad(Key, TEXT("entry"), TEXT("missing_target"));
			else if (!Matches(Obj(*Entry, TEXT("inputs")), Obj(N, TEXT("args")), true)) Bad(Key, TEXT("args"), TEXT("invalid_arguments"));
		}

		void Node(const FString& Key, const FJsonObject& N)
		{
			const FString Kind = Str(N, TEXT("type"));
			const auto* Fields = FieldsOf(Kind);
			if (!Id(Key)) return Bad(Key, TEXT(""), TEXT("invalid_id"));
			if (!Fields) return Bad(Key, TEXT("type"), TEXT("unknown_kind"));
			if (!bSaved)
				for (const auto& Pair : N.Values)
					if (!Fields->Contains(FString(*Pair.Key)) && !FString(*Pair.Key).StartsWith(TEXT("_"))) Bad(Key, FString(*Pair.Key), TEXT("unknown_argument_") + (Id(FString(*Pair.Key)) ? FString(*Pair.Key) : FString(TEXT("name"))), false);
			for (const TCHAR* Field : {TEXT("inputs"), TEXT("returns")}) if (!Signature(N, Field)) Bad(Key, Field, TEXT("invalid_signature"));
			for (const TCHAR* Field : {TEXT("args"), TEXT("values"), TEXT("words"), TEXT("by_role")}) if (!OptionalFields(N, EJson::Object, {Field})) Bad(Key, Field, TEXT("invalid_speech"));
			for (const TCHAR* Field : {TEXT("speaker"), TEXT("save_as"), TEXT("text"), TEXT("memory")}) if (!OptionalIds(N, {Field})) Bad(Key, Field, TEXT("invalid_id"));
			if (!OptionalIntegers(N, {TEXT("cap")}, 1, MAX_int32)) Bad(Key, TEXT("cap"), TEXT("invalid_limit"));
			if (!OptionalIntegers(N, {TEXT("cooldown")}, 0, MAX_int32)) Bad(Key, TEXT("cooldown"), TEXT("invalid_time"));
			if (Kind != TEXT("line") && N.HasField(TEXT("options"))) Bad(Key, TEXT("options"), TEXT("mixed_menu"));
			Guard(Key, N, TEXT("guard"));
			Guard(Key, N, TEXT("late_guard"));
			for (const TCHAR* Field : {TEXT("when"), TEXT("late_when")}) Condition(Key, Field, N.TryGetField(Field));
			Routes(Key, N, TEXT("tests"));
			Routes(Key, N, TEXT("interrupts"));
			if (!bSaved)
			{
				if (N.HasField(TEXT("actor")) && !Refers(Str(N, TEXT("actor")))) Bad(Key, TEXT("actor"), TEXT("invalid_actor"));
				if (!OptionalFields(N, EJson::Object, {TEXT("shows")}) || (Obj(N, TEXT("shows")) && Json(*Obj(N, TEXT("shows"))).Len() > 2048)) Bad(Key, TEXT("shows"), TEXT("invalid_speech"));
				if (N.HasField(TEXT("per")) && !OneOf(Str(N, TEXT("per")), {TEXT("session"), TEXT("listener"), TEXT("speaker"), TEXT("relationship"), TEXT("group"), TEXT("world")})) Bad(Key, TEXT("per"), TEXT("unknown_holder"), false);
				// A character takes along what the character knows, not what a town or a talk remembers.
				const bool bHere = Kind == TEXT("option") && N.HasField(TEXT("cap")) && !N.HasField(TEXT("memory"));
				if (!OptionalFields(N, EJson::Boolean, {TEXT("travels")}) || (Bool(N, TEXT("travels")) && !OneOf(Str(N, TEXT("per"), bHere ? TEXT("session") : TEXT("listener")), {TEXT("listener"), TEXT("relationship")}))) Bad(Key, TEXT("travels"), TEXT("unknown_holder"), false);
			}
			if (Kind == TEXT("line")) Line(Key, N);
			else if (Kind == TEXT("option")) Option(Key, N);
			else if (Kind == TEXT("check")) Check(Key, N);
			else if (Kind == TEXT("step")) Step(Key, N);
			else if (Kind == TEXT("call")) Call(Key, N);
			else if (Kind == TEXT("roll"))
			{
				Number(Key, N, TEXT("bonus"), MIN_int32, MAX_int32);
				Number(Key, N, TEXT("threshold"), MIN_int32, MAX_int32);
				if (!OptionalIntegers(N, {TEXT("die")}, 2, 1000)) Bad(Key, TEXT("die"), TEXT("invalid_value"));
				for (const TCHAR* Field : {TEXT("yes"), TEXT("no")}) if (!N.HasField(Field)) Bad(Key, Field, TEXT("missing_target"));
				if (!bSaved && (!IdList(N, TEXT("reveal")) || Arr(N, TEXT("reveal")).ContainsByPredicate([](const FValue& V) { return !OneOf(V->AsString(), {TEXT("die"), TEXT("bonus"), TEXT("threshold"), TEXT("total"), TEXT("passed")}); })))
					Bad(Key, TEXT("reveal"), TEXT("invalid_policy"), false);
			}
			else if (Kind == TEXT("start"))
			{
				if (!bSaved && (!IdList(N, TEXT("needs")) || !OptionalIds(N, {TEXT("role")}) || !OptionalIntegers(N, {TEXT("priority")}, MIN_int32, MAX_int32))) Bad(Key, TEXT("needs"), TEXT("invalid_entry"));
			}
			else if (Kind == TEXT("end"))
			{
				if (!OptionalFields(N, EJson::Boolean, {TEXT("complete"), TEXT("leaves")})) Bad(Key, TEXT("complete"), TEXT("invalid_policy"));
				if (Bool(N, TEXT("leaves")) && (N.HasField(TEXT("next")) || N.HasField(TEXT("dialogue")) || N.HasField(TEXT("values")))) Bad(Key, TEXT("leaves"), TEXT("mixed_routes"));
				if (!bSaved && !OptionalIds(N, {TEXT("outcome"), TEXT("dialogue"), TEXT("entry")})) Bad(Key, TEXT("outcome"), TEXT("invalid_id"));
				if (!bSaved && N.HasField(TEXT("credit")) && !OneOf(Str(N, TEXT("credit")), {TEXT("everyone")}) && !Refers(Str(N, TEXT("credit")))) Bad(Key, TEXT("credit"), TEXT("invalid_actor"));
				if (N.HasField(TEXT("next")) && N.HasField(TEXT("dialogue"))) Bad(Key, TEXT("dialogue"), TEXT("mixed_routes"));
				if (!bSaved) Needs(Key, N, {TEXT("credit"), TEXT("cap"), TEXT("per"), TEXT("memory")}, Bool(N, TEXT("complete")), TEXT("missing_complete"));
				if (const auto* Page = Obj(Nodes, Str(N, TEXT("next"))); Page && !bSaved && !Matches(Obj(*Page, TEXT("inputs")), Obj(N, TEXT("args")), true)) Bad(Key, TEXT("args"), TEXT("invalid_arguments"));
			}
			const bool bNeedsNext = Kind == TEXT("start") || Kind == TEXT("option") || Kind == TEXT("step") || Kind == TEXT("call");
			if (bNeedsNext && !N.HasField(TEXT("next"))) Bad(Key, TEXT("next"), TEXT("missing_target"));
			Ways(N, [&](const FString& Field, const FString& To, bool bOption)
			{
				const auto* Target = Obj(Nodes, To);
				if (!Target) return Bad(Key, Field, TEXT("missing_target"));
				// Option nodes are reachable only by resolving their owning menu. Time or a change in the world can choose one too,
				// but it can never agree to a price.
				const bool bIsOption = Str(*Target, TEXT("type")) == TEXT("option");
				const bool bChooses = bIsOption && !Target->HasField(TEXT("price")) && OneOf(Field, {TEXT("late"), TEXT("interrupts"), TEXT("interrupt")});
				if (bIsOption != bOption && !bChooses) Bad(Key, Field, TEXT("wrong_target"));
			});
		}

		/** How many nodes one move visits from here, until somebody has to act and until the scene ends. */
		struct FRun { int32 Stop = 0, End = -1; };
		TMap<FString, FRun> Runs;
		TSet<FString> Visiting;
		bool bLoop = false;

		FRun Run(const FString& Key)
		{
			if (const auto* Known = Runs.Find(Key)) return *Known;
			const auto* N = Obj(Nodes, Key);
			if (!N || bLoop) return {};
			if (Visiting.Contains(Key))
			{
				bLoop = true;
				Bad(Key, TEXT(""), TEXT("silent_loop"));
				return {};
			}
			// Far longer than any legal way. Do not follow it to its end.
			if (Visiting.Num() > 2 * MaxHops) return {MaxHops + 1, MaxHops + 1};
			Visiting.Add(Key);
			FRun Out{1, -1};
			auto Follow = [&](const FString& To)
			{
				const FRun Next = Run(To);
				Out.Stop = FMath::Max(Out.Stop, 1 + Next.Stop);
				if (Next.End >= 0) Out.End = FMath::Max(Out.End, 1 + Next.End);
			};
			const FString Kind = Str(*N, TEXT("type"));
			if (Kind == TEXT("line"))
			{
				if (N->HasField(TEXT("empty"))) Follow(Str(*N, TEXT("empty")));
				if (Bool(*N, TEXT("optional")) && N->HasField(TEXT("next"))) Follow(Str(*N, TEXT("next")));
			}
			else if (Kind == TEXT("end"))
			{
				if (N->HasField(TEXT("next"))) Follow(Str(*N, TEXT("next")));
				else if (!Bool(*N, TEXT("leaves"))) Out.End = 1;
			}
			else if (Kind == TEXT("call"))
			{
				const FRun Scene = N->HasField(TEXT("dialogue")) || (N->HasField(TEXT("limit")) && Visiting.Contains(Str(*N, TEXT("entry")))) ? FRun() : Run(Str(*N, TEXT("entry")));
				Out.Stop = FMath::Max(Out.Stop, 1 + Scene.Stop);
				if (Scene.End >= 0)
				{
					// A scene without a pause comes straight back to its caller.
					const FRun Next = Run(Str(*N, TEXT("next")));
					Out.Stop = FMath::Max(Out.Stop, 1 + Scene.End + Next.Stop);
					if (Next.End >= 0) Out.End = FMath::Max(Out.End, 1 + Scene.End + Next.End);
				}
				if (N->HasField(TEXT("refused"))) Follow(Str(*N, TEXT("refused")));
			}
			else
			{
				if (N->HasField(TEXT("tests"))) for (const auto& V : Arr(*N, TEXT("tests"))) if (AsRow(V)) Follow(Str(*AsRow(V), TEXT("to")));
				const bool bService = Kind == TEXT("step") && N->HasField(TEXT("service"));
				for (const TCHAR* Field : {TEXT("next"), TEXT("yes"), TEXT("no"), TEXT("refused")})
					if (N->HasField(Field) && !(bService && FCString::Strcmp(Field, TEXT("next")) == 0)) Follow(Str(*N, Field));
			}
			Visiting.Remove(Key);
			return Runs.Add(Key, Out);
		}

		/** Nodes that share one set of locals: everything behind an entry, but not the scenes that it calls. */
		TSet<FString> Scene(const FString& Entry, TSet<FString>* Pages = nullptr) const
		{
			TSet<FString> Seen;
			TArray<FString> Open{Entry};
			while (!Open.IsEmpty())
			{
				const FString Key = Open.Pop();
				const auto* N = Obj(Nodes, Key);
				if (!N || Seen.Contains(Key)) continue;
				Seen.Add(Key);
				const bool bEnd = Str(*N, TEXT("type")) == TEXT("end");
				Ways(*N, [&](const FString& Field, const FString& To, bool)
				{
					if (Field == TEXT("entry")) return;
					if (!bEnd) Open.Add(To);
					else if (Pages) Pages->Add(To);
				});
			}
			return Seen;
		}

		void References(const FString& Key, const FString& Path, const FValue& V, const TMap<FString, FString>& Known)
		{
			if (!V) return;
			if (V->Type == EJson::Array)
			{
				const auto& Items = V->AsArray();
				for (int32 I = 0; I < Items.Num(); ++I) References(Key, FString::Printf(TEXT("%s[%d]"), *Path, I), Items[I], Known);
				return;
			}
			const auto* O = AsRow(V);
			if (!O) return;
			if (O->HasField(TEXT("local")))
			{
				const auto* Type = Known.Find(Str(*O, TEXT("local")));
				if (!Type) return Bad(Key, Path, TEXT("missing_local"), false);
				if (const auto Is = O->TryGetField(TEXT("is")))
				{
					const FValues Items = Is->Type == EJson::Array ? Is->AsArray() : FValues{Is};
					for (const auto& Item : Items) if (Item && Item->Type != EJson::Object && !Typed(*Type, Item)) return Bad(Key, Path, TEXT("invalid_test"), false);
				}
				if ((O->HasField(TEXT("at_least")) || O->HasField(TEXT("at_most"))) && *Type != TEXT("integer")) return Bad(Key, Path, TEXT("invalid_test"), false);
			}
			for (const auto& Pair : O->Values) References(Key, Path.IsEmpty() ? FString(*Pair.Key) : Path + TEXT(".") + FString(*Pair.Key), Pair.Value, Known);
		}

		static void Declare(const FJsonObject& N, const TCHAR* Field, TMap<FString, FString>& Known)
		{
			if (const auto* Ports = Obj(N, Field)) for (const auto& Pair : Ports->Values) Known.Add(FString(*Pair.Key), Str(*Ports, FString(*Pair.Key)));
		}

		/** Every local that a scene can set, with its type. */
		TMap<FString, FString> LocalsOf(const FString& Entry, const TSet<FString>& Members) const
		{
			TMap<FString, FString> Known;
			if (const auto* N = Obj(Nodes, Entry)) Declare(*N, TEXT("inputs"), Known);
			for (const FString& Key : Members)
			{
				const auto& N = *Obj(Nodes, Key);
				if (N.HasField(TEXT("save_as"))) Known.Add(Str(N, TEXT("save_as")), TEXT("integer"));
				Declare(N, TEXT("returns"), Known);
			}
			return Known;
		}

		void Locals(const FString& Entry)
		{
			const auto Members = Scene(Entry);
			const auto Known = LocalsOf(Entry, Members);
			if (Known.Num() > 64) Bad(Entry, TEXT("inputs"), TEXT("too_many_locals"), false);
			for (const FString& Key : Members)
			{
				const auto& N = *Obj(Nodes, Key);
				for (const auto& Pair : N.Values) References(Key, FString(*Pair.Key), Pair.Value, Known);
			}
		}

		void Returns(const FString& Key, const FJsonObject& Call)
		{
			const auto* Types = Obj(Call, TEXT("returns"));
			TSet<FString> Pages{Str(Call, TEXT("entry"))}, Done;
			while (Pages.Num())
			{
				const FString Entry = *Pages.CreateIterator();
				Pages.Remove(Entry);
				if (Done.Contains(Entry)) continue;
				Done.Add(Entry);
				const auto Members = Scene(Entry, &Pages);
				const auto Known = LocalsOf(Entry, Members);
				for (const FString& Member : Members)
				{
					const auto& N = *Obj(Nodes, Member);
					if (Str(N, TEXT("type")) != TEXT("end") || N.HasField(TEXT("next")) || N.HasField(TEXT("dialogue")) || Bool(N, TEXT("leaves"))) continue;
					const auto* Values = Obj(N, TEXT("values"));
					bool bFits = Matches(Types, Values, true);
					if (bFits && Values)
						for (const auto& Pair : Values->Values)
							if (const auto* Ref = AsRow(Pair.Value))
								if (const auto* Type = Known.Find(Str(*Ref, TEXT("local")))) bFits &= *Type == Str(*Types, FString(*Pair.Key));
					if (!bFits) Bad(Member, TEXT("values"), TEXT("invalid_return"), false);
				}
			}
		}

		void Whole(const FString& Entry)
		{
			TArray<FString> Entries, Open;
			TArray<TPair<int64, FString>> Order;
			TSet<FString> Libraries;
			for (const auto& Pair : Nodes.Values)
			{
				const auto& N = *AsRow(Pair.Value);
				const FString Kind = Str(N, TEXT("type"));
				if (Kind == TEXT("start")) Entries.Add(FString(*Pair.Key));
				// A page may hold loose lines for Say Line. They need no entry.
				if (Kind == TEXT("line") && Arr(N, TEXT("options")).IsEmpty() && !N.HasField(TEXT("next")))
				{
					Libraries.Add(FString(*Pair.Key));
					if (bSaved) Bad(FString(*Pair.Key), TEXT("next"), TEXT("missing_target"));
				}
			}
			// Which of two entries comes first has to be written down. The entry of an open talk is known.
			if (!bSaved) for (const FString& Key : StartsOf(Nodes)) Order.Add({Int(*Obj(Nodes, Key), TEXT("priority")), Key});
			Order.Sort([](const auto& L, const auto& R) { return L.Key < R.Key; });
			for (int32 I = 1; I < Order.Num(); ++I) if (Order[I].Key == Order[I - 1].Key) Bad(Order[I].Value, TEXT("priority"), TEXT("tied_priority"));
			if (!Entry.IsEmpty() && !Entries.Contains(Entry)) Bad(Entry, TEXT("type"), TEXT("missing_entry"));
			if (Entries.IsEmpty() && Libraries.Num() != Nodes.Values.Num()) Bad(TEXT(""), TEXT(""), TEXT("missing_entry"));
			TSet<FString> Reached;
			Open = Entries;
			while (!Open.IsEmpty())
			{
				const FString Key = Open.Pop();
				if (Reached.Contains(Key)) continue;
				Reached.Add(Key);
				Ways(*Obj(Nodes, Key), [&](const FString&, const FString& To, bool) { Open.Add(To); });
			}
			for (const auto& Pair : Nodes.Values)
			{
				if (!Reached.Contains(FString(*Pair.Key)) && !Libraries.Contains(FString(*Pair.Key))) Bad(FString(*Pair.Key), TEXT(""), TEXT("unreachable"));
				if (Reached.Contains(FString(*Pair.Key)) && Libraries.Contains(FString(*Pair.Key)) && !bSaved) Bad(FString(*Pair.Key), TEXT("next"), TEXT("missing_target"));
			}
			for (const auto& Pair : Nodes.Values) Run(FString(*Pair.Key));
			if (bSaved || bLoop || Findings.Num()) return;
			Reach(Entries);
			for (const FString& Key : Entries) Locals(Key);
			TSet<FString> Scenes;
			for (const auto& Pair : Nodes.Values)
			{
				const auto& N = *AsRow(Pair.Value);
				const FString Kind = Str(N, TEXT("type"));
				if (Kind == TEXT("call") && !N.HasField(TEXT("dialogue"))) { Scenes.Add(Str(N, TEXT("entry"))); Returns(FString(*Pair.Key), N); }
				if (Kind == TEXT("end") && N.HasField(TEXT("next"))) Scenes.Add(Str(N, TEXT("next")));
				if (FString Field; const TCHAR* Problem = CallProblem(C, N, Field)) Doubt(FString(*Pair.Key), Field, Problem, true);
			}
			for (const FString& Key : Scenes) if (!Entries.Contains(Key)) Locals(Key);
		}

		/** The longest move over the ends of called scenes. A caller may itself be called, so its rest counts too. */
		void Reach(const TArray<FString>& Entries)
		{
			TMap<FString, int32> Rest; // the longest way on after the end of a scene
			TMap<FString, TSet<FString>> Members;
			TArray<FString> Path;
			bool bDeep = false;
			TFunction<void(const FString&, int32)> Visit = [&](const FString& Entry, int32 After)
			{
				if (const auto* Known = Rest.Find(Entry); bDeep || (Known && *Known >= After)) return;
				Rest.Add(Entry, After);
				Path.Add(Entry);
				if (!Members.Contains(Entry))
				{
					// A page belongs to the scene that turned to it.
					TSet<FString> Pages, All = Scene(Entry, &Pages);
					TArray<FString> More = Pages.Array();
					while (!More.IsEmpty())
					{
						const FString Page = More.Pop();
						if (All.Contains(Page)) continue;
						TSet<FString> Next;
						All.Append(Scene(Page, &Next));
						More.Append(Next.Array());
					}
					Members.Add(Entry, All);
				}
				const TSet<FString> Inside = Members[Entry];
				for (const FString& Key : Inside)
				{
					const auto& N = *Obj(Nodes, Key);
					Ways(N, [&](const FString& Field, const FString& To, bool)
					{
						// A move begins where somebody acted: behind a line, an answer, a service or a refused price.
						if ((!IsWaiting(N) || Field == TEXT("empty")) && Field != TEXT("declined")) return;
						const FRun Way = Runs.FindRef(To);
						const int32 Length = FMath::Max(Way.Stop, Way.End >= 0 ? Way.End + After : 0);
						if (Length > MaxHops && !bDeep) { bDeep = true; Bad(Key, Field, TEXT("dialogue_hop_limit"), false); }
					});
					if (Str(N, TEXT("type")) != TEXT("call") || N.HasField(TEXT("dialogue"))) continue;
					const FString Target = Str(N, TEXT("entry"));
					if (Path.Contains(Target))
					{
						if (!N.HasField(TEXT("limit"))) { bDeep = true; Bad(Key, TEXT("entry"), TEXT("recursive_call"), false); }
						continue;
					}
					if (Path.Num() > MaxFrames) { bDeep = true; Bad(Key, TEXT("entry"), TEXT("dialogue_depth"), false); continue; }
					const FRun Next = Runs.FindRef(Str(N, TEXT("next")));
					Visit(Target, FMath::Max(Next.Stop, Next.End >= 0 ? Next.End + After : 0));
				}
				Path.Pop();
			};
			for (const FString& Entry : Entries)
			{
				if (Runs.FindRef(Entry).Stop > MaxHops) Bad(Entry, TEXT("next"), TEXT("dialogue_hop_limit"), false);
				Visit(Entry, 0);
			}
		}
	};

	const TCHAR* CallProblem(const FESGContext& C, const FJsonObject& N, FString& Field)
	{
		const FString Other = Str(N, TEXT("dialogue")), Kind = Str(N, TEXT("type")), Wanted = Str(N, TEXT("entry"));
		if (Other.IsEmpty() || !OneOf(Kind, {TEXT("call"), TEXT("end")})) return nullptr;
		Field = TEXT("dialogue");
		const auto* D = Definition(*C.Root, Other);
		if (!D) return TEXT("missing_dialogue");
		const auto& Nodes = *Obj(*D, TEXT("nodes"));
		TArray<FString> Entries;
		if (Wanted.IsEmpty()) Entries = StartsOf(Nodes);
		else if (const auto* At = Obj(Nodes, Wanted); At && Str(*At, TEXT("type")) != TEXT("option")) Entries.Add(Wanted);
		Field = TEXT("entry");
		if (Entries.IsEmpty()) return TEXT("missing_entry");
		// Which of several entries is taken depends on the moment. One that fits is enough.
		Entries.RemoveAll([&](const FString& Key) { return !Matches(Obj(*Obj(Nodes, Key), TEXT("inputs")), Obj(N, TEXT("args")), true); });
		Field = TEXT("args");
		if (Entries.IsEmpty()) return TEXT("invalid_arguments");
		if (Kind != TEXT("call")) return nullptr;
		Field = TEXT("returns");
		for (const FString& Key : Entries)
		{
			TArray<FProblem> Found;
			FInspector Scene{C, Nodes, nullptr, false, true, Found, nullptr};
			auto Call = MakeShared<FJsonObject>();
			Call->SetStringField(TEXT("entry"), Key);
			if (const auto* Types = Obj(N, TEXT("returns"))) Call->SetObjectField(TEXT("returns"), Clone(*Types));
			Scene.Returns(Key, *Call);
			if (Found.IsEmpty()) return nullptr;
		}
		return TEXT("invalid_return");
	}

	TArray<FProblem> Inspect(const FESGContext& C, const FJsonObject& D, const FString& Entry, bool bSaved, TArray<FProblem>* Warnings)
	{
		TArray<FProblem> Out;
		const auto* Nodes = Obj(D, TEXT("nodes"));
		if (!Nodes || Nodes->Values.IsEmpty() || Nodes->Values.Num() > 512)
		{
			Out.Add({FString(), TEXT("nodes"), TEXT("invalid_nodes"), true});
			return Out;
		}
		// One order for every report, whatever order the fields have in the file.
		const auto Keys = World::SortedKeys(*Nodes);
		for (const FString& Key : Keys) if (!Obj(*Nodes, Key)) Out.Add({Key, FString(), TEXT("invalid_node"), true});
		if (Out.Num()) return Out;
		FInspector Inspector{C, *Nodes, Obj(D, TEXT("texts")), bSaved, D.HasField(TEXT("dialogue")), Out, Warnings};
		for (const FString& Key : Keys) Inspector.Node(Key, *Obj(*Nodes, Key));
		if (!Out.ContainsByPredicate([](const FProblem& P) { return P.bShape; })) Inspector.Whole(Entry);
		return Out;
	}

	bool Accept(FESGContext& C, const FJsonObject& D, const FString& Entry)
	{
		const auto Problems = Inspect(C, D, Entry, false);
		if (Problems.IsEmpty()) return true;
		// The shape first: a missing target explains more than a missing text behind it.
		const auto* First = Problems.FindByPredicate([](const FProblem& P) { return P.bShape; });
		if (!First) First = &Problems[0];
		C.Where = TEXT("nodes.") + First->Node + (First->Field.IsEmpty() ? FString() : TEXT(".") + First->Field);
#if !UE_BUILD_SHIPPING
		UE_LOG(LogExtendedSQLGameplay, Log, TEXT("Dialogue graph refused at %s: %s"), *C.Where, *First->Reason);
#endif
		return C.Fail(First->bShape ? FString(TEXT("invalid_dialogue")) : First->Reason);
	}

	static void NameFact(FJsonObject& Row, const TCHAR* Field)
	{
		const auto* Spec = Obj(Row, Field);
		if (!Spec || Spec->HasField(TEXT("ask")) || !Spec->HasTypedField<EJson::String>(TEXT("key"))) return;
		auto& Own = Ensure(Row, Field);
		Own.SetField(TEXT("fact"), Own.TryGetField(TEXT("key")));
		Own.RemoveField(TEXT("key"));
	}

	/** Guards and words, wherever a node has them. */
	static void NameFacts(FJsonObject& Row)
	{
		for (const TCHAR* Field : {TEXT("guard"), TEXT("late_guard"), TEXT("bonus"), TEXT("threshold"), TEXT("price")}) NameFact(Row, Field);
		if (Obj(Row, TEXT("price"))) NameFact(Ensure(Row, TEXT("price")), TEXT("amount"));
		if (Obj(Row, TEXT("words")))
		{
			auto& Words = Ensure(Row, TEXT("words"));
			for (const FString& Word : World::SortedKeys(Words)) NameFact(Words, *Word);
		}
	}

	void PrepareGraph(FJsonObject& Nodes)
	{
		for (const FString& Key : World::SortedKeys(Nodes))
		{
			if (!Obj(Nodes, Key)) continue;
			auto& N = Ensure(Nodes, Key);
			NameFacts(N);
			for (const TCHAR* Field : {TEXT("tests"), TEXT("interrupts"), TEXT("variants")})
			{
				if (!N.HasTypedField<EJson::Array>(Field)) continue;
				auto Rows = Arr(N, Field);
				for (auto& V : Rows)
					if (const auto* Row = AsRow(V))
					{
						auto Own = Clone(*Row);
						NameFacts(*Own);
						V = MakeShared<FJsonValueObject>(Own);
					}
				if (FCString::Strcmp(Field, TEXT("variants")) != 0)
					Rows.StableSort([](const FValue& L, const FValue& R) { return (AsRow(L) ? Int(*AsRow(L), TEXT("priority")) : 0) < (AsRow(R) ? Int(*AsRow(R), TEXT("priority")) : 0); });
				N.SetArrayField(Field, Rows);
			}
			if (Obj(N, TEXT("by_role")))
			{
				auto& Roles = Ensure(N, TEXT("by_role"));
				for (const FString& Role : World::SortedKeys(Roles)) if (Obj(Roles, Role)) NameFacts(Ensure(Roles, Role));
			}
		}
	}
}
