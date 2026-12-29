// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGValidation.h"
#include "ESGWorld.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"

namespace ESG::Dialogue
{
	int32 DrawFrom(FJsonObject& Stream, int32 Bound)
	{
		FRandomStream Numbers(static_cast<int32>(Int(Stream, TEXT("seed"))));
		const int32 Value = Numbers.RandHelper(Bound);
		Stream.SetNumberField(TEXT("seed"), Numbers.GetCurrentSeed());
		return Value;
	}

	/** Whoever starts a talk with a seed wants the same luck every time. */
	static bool IsSeeded(const FJsonObject& S)
	{
		if (S.HasField(TEXT("seeded"))) return Bool(S, TEXT("seeded"));
		// The first release did not write down whether a seed was given. Without one every talk began its stream at zero.
		const int32 Now = static_cast<int32>(Int(S, TEXT("seed")));
		FRandomStream Plain(0);
		for (int32 Draws = 0; Draws < 4096; ++Draws)
		{
			if (Plain.GetCurrentSeed() == Now) return false;
			Plain.GetUnsignedInt();
		}
		return true;
	}

	FString PlaceOf(const FJsonObject& S)
	{
		// The mark of a talk stands for it, because whoever starts the talk chooses its name. An authored seed is no mark.
		const bool bMarked = S.HasField(TEXT("seeded")) && !Bool(S, TEXT("seeded"));
		return FString::Printf(TEXT("dialogue|%s|%lld|%lld"), bMarked ? TEXT("") : *Str(S, TEXT("session")), Int(S, TEXT("seed")), Int(S, TEXT("step")));
	}

	int32 Draw(FESGContext& C, FJsonObject& S, const TCHAR* Purpose, int32 Bound)
	{
		if (IsSeeded(S)) return DrawFrom(S, Bound);
		return FMath::Min(Bound - 1, static_cast<int32>(C.RandomOf(PlaceOf(S) + TEXT("|") + Purpose) * Bound));
	}

	double Luck(FESGContext& C, const FJsonObject& S, const FString& Name)
	{
		// The luck of a talk with a seed must not hang on the world in which it is held.
		if (!IsSeeded(S)) return C.RandomOf(PlaceOf(S) + TEXT("|luck|") + Name);
		return World::Draw(FString::Printf(TEXT("dialogue|%lld|%lld|%s"), Int(S, TEXT("seed")), Int(S, TEXT("step")), *Name), MAX_int32) / double(MAX_int32);
	}

	int32 FreshSeed(FESGContext& C, const FJsonObject& A, const FString& Purpose)
	{
		// An author may number the talks. Neighbouring numbers must not roll neighbouring dice.
		if (A.HasField(TEXT("seed"))) return static_cast<int32>(World::Draw(FString::Printf(TEXT("dialogue|%lld"), Int(A, TEXT("seed"))), MAX_int32));
		return static_cast<int32>(C.RandomOf(TEXT("dialogue|") + Purpose) * MAX_int32);
	}

	int32 FreshMark(FESGContext& C, const FJsonObject& A)
	{
		// The luck of a talk hangs on how many talks its player has begun, not on the name that the player gives it. A start
		// that is refused does not count, so trying again under another name draws the same.
		auto& Begun = Ensure(Ensure(C.State(TEXT("dialogue")), TEXT("begun")), C.Issuer);
		const int64 Count = Int(Begun, TEXT("count")) + 1;
		Begun.SetNumberField(TEXT("count"), Count);
		return FreshSeed(C, A, FString::Printf(TEXT("talk|%s|%lld"), *C.Issuer, Count));
	}

	// Resolve approved arguments at publication time. Replaying the same text never reads live facts. What a word says
	// depends on the world and on the people in it. Without an answer, or with one that is neither a text nor a number, it
	// is left out, so that no name and no missing provider ever keeps a player in front of a line.
	/** A text calls a person by the name that the game has given with rule_word, and by the ID as long as there is none. */
	static FString CalledIn(const FJsonObject& Root, const FString& Person)
	{
		const auto* Rules = Obj(Root, TEXT("rules"));
		const auto* Words = Rules ? Obj(*Rules, TEXT("words")) : nullptr;
		const auto* Own = Words ? Obj(*Words, Person) : nullptr;
		const FString Name = Own ? Str(*Own, TEXT("display_name")) : FString();
		return Name.IsEmpty() ? Person : Name;
	}

	void FreezeWords(FESGContext& C, const FJsonObject& S, const FString& Player, const FJsonObject& Source, FJsonObject& Out)
	{
		static constexpr int32 LongestWord = 1024;
		const auto* Words = Obj(Source, TEXT("words"));
		if (!Words) return;
		auto Frozen = MakeShared<FJsonObject>();
		for (const auto& Pair : Words->Values)
		{
			FString Reason;
			const auto V = Read(C, S, Pair.Value, Player, Reason);
			const bool bPerson = Pair.Value && Pair.Value->Type == EJson::String && Pair.Value->AsString().StartsWith(TEXT("@"));
			if (V && V->Type == EJson::String) Frozen->SetStringField(Pair.Key, (bPerson ? CalledIn(*C.Root, V->AsString()) : V->AsString()).Left(LongestWord));
			else if (V && V->Type == EJson::Number && FMath::IsFinite(V->AsNumber())) Frozen->SetField(Pair.Key, V);
		}
		Out.SetObjectField(TEXT("words"), Frozen);
	}

	/** One argument of a text pattern, with the plural, ordinal or gender forms that the engine's own patterns know. */
	struct FPiece
	{
		FString Literal, Name, Kind;
		TArray<TPair<FString, FString>> Forms;
	};

	// At stands behind the opening bracket and ends on the closing one.
	static bool ReadForms(const FString& P, int32& At, TArray<TPair<FString, FString>>& Out)
	{
		FString Part;
		int32 Depth = 0;
		bool bQuoted = false;
		auto Finish = [&]
		{
			FString Key, Text;
			Part.TrimStartAndEndInline();
			if (!Part.Split(TEXT("="), &Key, &Text)) Text = Part;
			if (Text.Len() > 1 && Text.StartsWith(TEXT("\"")) && Text.EndsWith(TEXT("\""))) Text = Text.Mid(1, Text.Len() - 2);
			Out.Add({Key.TrimStartAndEnd(), Text});
			Part.Reset();
		};
		for (; At < P.Len(); ++At)
		{
			const TCHAR Ch = P[At];
			if (Ch == TEXT('`') && At + 1 < P.Len())
			{
				Part.AppendChar(Ch);
				Part.AppendChar(P[++At]);
				continue;
			}
			if (Ch == TEXT('"')) bQuoted = !bQuoted;
			else if (!bQuoted && Ch == TEXT(')') && !Depth)
			{
				Finish();
				return true;
			}
			else if (!bQuoted && Ch == TEXT(',') && !Depth)
			{
				Finish();
				continue;
			}
			else if (!bQuoted && (Ch == TEXT('{') || Ch == TEXT('('))) ++Depth;
			else if (!bQuoted && (Ch == TEXT('}') || Ch == TEXT(')'))) --Depth;
			Part.AppendChar(Ch);
		}
		return false;
	}

	static bool SplitPattern(const FString& P, TArray<FPiece>& Out)
	{
		static const FString Escaped(TEXT("`{}|()"));
		if (P.IsEmpty() || P.Len() > 4096) return false;
		FPiece Piece;
		for (int32 I = 0; I < P.Len(); ++I)
		{
			int32 Known = INDEX_NONE;
			if (P[I] == TEXT('`') && I + 1 < P.Len() && Escaped.FindChar(P[I + 1], Known))
			{
				Piece.Literal.AppendChar(P[++I]);
				continue;
			}
			if (P[I] == TEXT('}')) return false;
			if (P[I] != TEXT('{'))
			{
				Piece.Literal.AppendChar(P[I]);
				continue;
			}
			const int32 End = P.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, I + 1);
			if (End == INDEX_NONE) return false;
			Piece.Name = P.Mid(I + 1, End - I - 1);
			if (!Id(Piece.Name)) return false;
			I = End;
			for (const TCHAR* Kind : {TEXT("plural"), TEXT("ordinal"), TEXT("gender")})
			{
				const FString Head = FString::Printf(TEXT("|%s("), Kind);
				if (!P.Mid(I + 1, Head.Len()).Equals(Head, ESearchCase::CaseSensitive)) continue;
				I += 1 + Head.Len();
				if (!ReadForms(P, I, Piece.Forms)) return false;
				Piece.Kind = Kind;
				break;
			}
			Out.Add(MoveTemp(Piece));
			Piece = FPiece();
		}
		if (!Piece.Literal.IsEmpty()) Out.Add(MoveTemp(Piece));
		return true;
	}

	bool PatternNames(const FString& Pattern, TSet<FString>& Names, TSet<FString>& Numbers)
	{
		TArray<FPiece> Pieces;
		if (!SplitPattern(Pattern, Pieces)) return false;
		for (const auto& Piece : Pieces)
		{
			if (Piece.Name.IsEmpty()) continue;
			Names.Add(Piece.Name);
			if (Piece.Kind == TEXT("plural") || Piece.Kind == TEXT("ordinal")) Numbers.Add(Piece.Name);
			for (const auto& Form : Piece.Forms)
				if (!Form.Value.IsEmpty() && !PatternNames(Form.Value, Names, Numbers)) return false;
		}
		return true;
	}

	static FString Written(const FJsonValue& V)
	{
		if (V.Type != EJson::Number) return V.AsString();
		const double N = V.AsNumber();
		return FMath::Abs(N) <= 9007199254740991. && static_cast<int64>(N) == N ? LexToString(static_cast<int64>(N)) : FString::SanitizeFloat(N);
	}

	static FString FormOf(const FPiece& Piece, const FJsonValue& V, const FString& Culture)
	{
		if (Piece.Kind == TEXT("gender"))
		{
			const FString Gender = V.Type == EJson::String ? V.AsString() : FString();
			const int32 Index = Gender == TEXT("feminine") ? 1 : Gender == TEXT("neuter") ? 2 : 0;
			return Piece.Forms.IsValidIndex(Index) ? Piece.Forms[Index].Value : FString();
		}
		const double N = V.Type == EJson::Number ? V.AsNumber() : 0;
		auto Plural = N == 1 ? ETextPluralForm::One : ETextPluralForm::Other;
		if (const auto Rules = FInternationalization::Get().GetCulture(Culture.Replace(TEXT("_"), TEXT("-"))))
			Plural = Rules->GetPluralForm(N, Piece.Kind == TEXT("ordinal") ? ETextPluralType::Ordinal : ETextPluralType::Cardinal);
		static const TCHAR* Names[] = {TEXT("zero"), TEXT("one"), TEXT("two"), TEXT("few"), TEXT("many"), TEXT("other")};
		const TCHAR* Wanted = Names[FMath::Min(static_cast<int32>(Plural), 5)];
		const auto* Form = Piece.Forms.FindByPredicate([&](const auto& P) { return P.Key == Wanted; });
		if (!Form) Form = Piece.Forms.FindByPredicate([](const auto& P) { return P.Key == TEXT("other"); });
		return Form ? Form->Value : FString();
	}

	static FString RenderPattern(const FString& Pattern, const FString& Culture, const FJsonObject* Words, int32 Depth = 0)
	{
		TArray<FPiece> Pieces;
		if (Depth > 4 || !SplitPattern(Pattern, Pieces)) return Pattern;
		FString Out;
		for (const auto& Piece : Pieces)
		{
			Out += Piece.Literal;
			if (Piece.Name.IsEmpty()) continue;
			const auto V = Words ? Words->TryGetField(Piece.Name) : nullptr;
			if (!V) Out += TEXT("{") + Piece.Name + TEXT("}");
			else Out += Piece.Kind.IsEmpty() ? Written(*V) : RenderPattern(FormOf(Piece, *V, Culture), Culture, Words, Depth + 1);
		}
		return Out;
	}

	// A regional culture falls back to its language, a language to English.
	FString Localize(const FJsonObject* Languages, const FString& Culture, const FJsonObject* Words)
	{
		if (!Languages) return {};
		FString Name = Culture;
		while (!Name.IsEmpty() && !Languages->HasTypedField<EJson::String>(Name))
		{
			int32 Cut = INDEX_NONE;
			Name = Name.FindLastChar(TEXT('_'), Cut) ? Name.Left(Cut) : FString();
		}
		if (Name.IsEmpty()) Name = TEXT("en");
		const FString Pattern = Str(*Languages, Name);
		return Pattern.IsEmpty() ? FString() : RenderPattern(Pattern, Name, Words);
	}

	struct FFit
	{
		FString Text, Group;
		double Weight = 1;
		int64 Rank = 0;
	};

	static FString VariantText(const FValue& V)
	{
		const auto* O = World::AsRow(V);
		return O ? Str(*O, TEXT("text")) : V->AsString();
	}

	// How much a variant asks for. The tightest group that fits speaks first.
	static int64 Chips(const FJsonObject& O)
	{
		const auto When = O.TryGetField(TEXT("when"));
		const int64 Parts = !When ? 0 : When->Type == EJson::Array ? When->AsArray().Num() : 1;
		return Int(O, TEXT("rank"), Parts + int64(O.HasField(TEXT("guard"))));
	}

	bool PickText(FESGContext& C, const FJsonObject& S, const FJsonObject& N, const FString& Subject, const FDeck& Deck, FString& Text, FString& Reason)
	{
		const auto& Variants = Arr(N, TEXT("variants"));
		Text = Str(N, TEXT("text"));
		if (Variants.IsEmpty()) return true;
		const FString Mode = Str(N, TEXT("picks"), TEXT("shuffle"));
		const bool bBest = Mode == TEXT("best"), bStop = Str(N, TEXT("after")) == TEXT("stop");
		TArray<FFit> Fit;
		TMap<FString, FValues> Groups;
		for (const auto& V : Variants)
		{
			FFit One;
			One.Text = VariantText(V);
			auto Answer = EAnswer::Yes;
			if (const auto* O = World::AsRow(V))
			{
				One.Weight = Num(*O, TEXT("weight"), 1);
				if (bBest)
				{
					FJsonObject Tags;
					for (const TCHAR* Field : {TEXT("when"), TEXT("guard")})
						if (const auto Tag = O->TryGetField(Field)) Tags.SetField(Field, Tag);
					One.Group = Json(Tags);
					One.Rank = Chips(*O);
				}
				// A question without an answer only means that this text does not fit now.
				FString Unanswered;
				Answer = Passes(C, S, *O, Subject, Unanswered);
			}
			else if (bBest) One.Group = TEXT("{}");
			Groups.FindOrAdd(One.Group).Add(MakeShared<FJsonValueString>(One.Text));
			if (Answer == EAnswer::Yes) Fit.Add(MoveTemp(One));
		}
		Text = Str(N, TEXT("fallback"));
		if (Fit.IsEmpty()) return true;
		FString LeftKey = Deck.LeftKey, LastKey = Deck.LastKey;
		if (bBest)
		{
			const FFit* Best = &Fit[0];
			for (const auto& One : Fit) if (One.Rank > Best->Rank) Best = &One;
			const FString Group = Best->Group;
			Fit.RemoveAll([&](const FFit& One) { return One.Group != Group; });
			// Each group keeps a deck of its own.
			const FString Mark = TEXT("/") + Groups[Group][0]->AsString();
			LeftKey += Mark;
			LastKey += Mark;
		}
		auto Take = [&](const FString& Chosen)
		{
			Text = Chosen;
			Deck.Last.SetStringField(LastKey, Chosen);
			return true;
		};
		if (Mode == TEXT("first")) return Take(Fit[0].Text);
		if (Mode == TEXT("random"))
		{
			double Total = 0;
			for (const auto& One : Fit) Total += One.Weight;
			double Roll = Deck.Draw(1 << 23) / double(1 << 23) * Total;
			for (const auto& One : Fit)
				if ((Roll -= One.Weight) < 0) return Take(One.Text);
			return Take(Fit.Last().Text);
		}
		const auto& All = Groups[Fit[0].Group];
		const bool bStarted = Deck.Left.HasField(LeftKey);
		FValues Left = Arr(Deck.Left, LeftKey);
		const FString Last = Str(Deck.Last, LastKey);
		auto Pool = [&]
		{
			TArray<FString> Out;
			for (const auto& One : Fit)
				if (Left.ContainsByPredicate([&](const FValue& V) { return V->AsString() == One.Text; })) Out.Add(One.Text);
			return Out;
		};
		if (!bStarted) Left = All;
		auto Choices = Pool();
		if (Choices.IsEmpty())
		{
			// Everything that fits was said. Stop here or begin another round.
			if (bStop)
			{
				if (Text.IsEmpty()) Text = Last;
				return true;
			}
			Left = All;
			Choices = Pool();
		}
		int32 Index = 0;
		if (Mode != TEXT("sequence"))
		{
			// A new round never opens with the line that closed the last one. It stays in the deck for later.
			if (Choices.Num() > 1) Choices.Remove(Last);
			Index = Deck.Draw(Choices.Num());
		}
		const FString Chosen = Choices[Index];
		Left.RemoveAll([&](const FValue& V) { return V->AsString() == Chosen; });
		Deck.Left.SetArrayField(LeftKey, Left);
		return Take(Chosen);
	}

	void SelectText(FESGContext& C, const FJsonObject& S, const FJsonObject& N, const FString& Shared, const FString& Player, FJsonObject& Out)
	{
		const auto* Members = Obj(S, TEXT("members"));
		const auto* M = Members ? Obj(*Members, Player) : nullptr;
		const auto* Private = Obj(N, TEXT("by_role"));
		const FJsonObject* Own = nullptr;
		if (Private && M)
		{
			// The first role of a member that has words of its own.
			TArray<FString> Roles = {Str(*M, TEXT("role"))};
			for (const auto& Role : Arr(*M, TEXT("roles"))) Roles.AddUnique(Role->AsString());
			for (const FString& Role : Roles)
				if ((Own = Obj(*Private, Role))) break;
		}
		const FJsonObject* Variant = nullptr;
		for (const auto& V : Arr(N, TEXT("variants")))
			if (const auto* O = World::AsRow(V); O && Str(*O, TEXT("text")) == Shared) Variant = O;
		auto From = [&](const TCHAR* Field) -> const FJsonObject*
		{
			for (const auto* Row : {Own, Variant, &N}) if (Row && Row->HasField(Field)) return Row;
			return nullptr;
		};
		Out.SetStringField(TEXT("text"), Own ? Str(*Own, TEXT("text"), Shared) : Shared);
		if (const auto* Row = From(TEXT("speaker"))) Out.SetStringField(TEXT("speaker"), Cast(S, Str(*Row, TEXT("speaker"))));
		if (const auto* Row = From(TEXT("shows"))) if (const auto* Shows = Obj(*Row, TEXT("shows"))) Out.SetObjectField(TEXT("shows"), Cues(C, S, *Shows));
		if (const auto* Words = From(TEXT("words"))) FreezeWords(C, S, Player, *Words, Out);
	}

	void Caption(const FJsonObject& Frozen, const FJsonObject* Languages, const FString& Culture, FJsonObject& Out)
	{
		for (const TCHAR* Key : {TEXT("text"), TEXT("speaker"), TEXT("words"), TEXT("shows")})
			if (const auto V = Frozen.TryGetField(Key)) Out.SetField(Key, V);
		if (const auto* Own = Obj(Frozen, TEXT("translations"))) Languages = Own;
		const FString Text = Localize(Languages, Culture, Obj(Frozen, TEXT("words")));
		if (!Text.IsEmpty()) Out.SetStringField(TEXT("localized"), Text);
	}
}
