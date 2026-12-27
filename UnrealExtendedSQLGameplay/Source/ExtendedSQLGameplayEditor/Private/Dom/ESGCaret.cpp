// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGDocument.h"

/** Text in a field: where its letters stand, which one lies at a place, and what of it stays in sight. */
namespace ESG::Page
{
	namespace
	{
		const FRun* RunOf(const FElement& Field)
		{
			static const FStr* const Area = FStr::Intern(TEXT("textarea"));
			return Field.Tag == Area && Field.Runs.Num() && Field.Runs[0].Lines.Num() ? &Field.Runs[0] : nullptr;
		}

		int32 LineOf(const FRun& Run, int32 Letter)
		{
			int32 At = Run.Lines.Num() - 1;
			while (At > 0 && Run.Lines[At].From > Letter) --At;
			return At;
		}

		/** The last place for the caret in a line. Behind a line that was wrapped it would already stand in the next one. */
		int32 LastIn(const FRun& Run, int32 Line, int32 Len)
		{
			const FLine& L = Run.Lines[Line];
			const bool bWrapped = Run.Lines.IsValidIndex(Line + 1) && Run.Lines[Line + 1].From == L.To;
			return FMath::Min(FMath::Max(L.From, L.To - (bWrapped ? 1 : 0)), Len);
		}

		/** The gap between two letters that is nearest to X. */
		int32 Nearest(int32 From, int32 To, float X, TFunctionRef<float(int32)> PlaceOf)
		{
			int32 Best = From;
			float Way = MAX_flt;
			for (int32 At = From; At <= To; ++At) if (const float D = FMath::Abs(PlaceOf(At) - X); D < Way) { Way = D; Best = At; }
			return Best;
		}
	}

	FVector2f FPage::TextStart(const FElement& Field, const FShaped& Text)
	{
		const FStyle& S = *Field.Style;
		const FFontSize& Size = Fonts.SizeOf(S.Font);
		const FVector2f In(Field.Border[3] + Field.Padding[3], Field.Border[0] + Field.Padding[0]);
		const float Room = Field.InnerWidth(), High = Field.InnerHeight();
		static const FStr* const Area = FStr::Intern(TEXT("textarea"));
		if (Field.Tag == Area) return In + FVector2f(0, FMath::FloorToFloat((S.LineHeight(Fonts) - Size.Ascent - Size.Descent) / 2) + Size.Ascent);
		const float Free = FMath::Max(0.f, Room - Text.Width), X = S.TextAlign == EPlace::Center ? Free / 2 : S.TextAlign == EPlace::End ? Free : 0;
		return In + FVector2f(X - Field.ScrollX, FMath::RoundToFloat((High - Size.Ascent - Size.Descent) / 2) + Size.Ascent);
	}

	FBox2f FPage::CaretBox(const FElement& Field, int32 Letter)
	{
		const FFontSize& Size = Fonts.SizeOf(Field.Style->Font);
		FVector2f At;
		if (const FRun* Run = RunOf(Field))
		{
			const FLine& L = Run->Lines[LineOf(*Run, Letter)];
			At = FVector2f(Run->X + FLayout::LetterX(*Run, L, Letter), Run->Y + L.Base);
		}
		else
		{
			const TSharedRef<const FShaped> Text = Fonts.Shape(Field.Value, Field.Style->Font);
			At = TextStart(Field, *Text) + FVector2f(Text->To(Letter), 0);
		}
		return FBox2f(At - FVector2f(0, Size.Ascent), At + FVector2f(1, Size.Descent));
	}

	int32 FPage::LetterAt(const FElement& Field, FVector2f At)
	{
		const int32 Len = Field.Value.Len();
		int32 Found;
		if (const FRun* Run = RunOf(Field))
		{
			const float X = At.X + Field.ScrollX - Run->X, Y = At.Y + Field.ScrollY - Run->Y;
			int32 Line = 0;
			while (Line + 1 < Run->Lines.Num() && Y >= Run->Lines[Line].Y + Run->Lines[Line].H) ++Line;
			Found = Nearest(Run->Lines[Line].From, LastIn(*Run, Line, Len), X, [&](int32 I) { return FLayout::LetterX(*Run, Run->Lines[Line], I); });
		}
		else
		{
			const TSharedRef<const FShaped> Text = Fonts.Shape(Field.Value, Field.Style->Font);
			Found = Nearest(0, Len, At.X - TextStart(Field, *Text).X, [&](int32 I) { return Text->To(I); });
		}
		// Never between the two halves of one sign.
		if (Found > 0 && Found < Len && StringConv::IsLowSurrogate(Field.Value[Found])) --Found;
		return Found;
	}

	int32 FPage::LetterBeside(const FElement& Field, int32 Letter, int32 Lines)
	{
		const FRun* const Run = RunOf(Field);
		const int32 Len = Field.Value.Len();
		if (!Run) return Lines < 0 ? 0 : Len;
		const int32 Line = LineOf(*Run, Letter), To = Line + Lines;
		// The caret keeps to its column over shorter lines.
		if (Caret.Wish < 0) Caret.Wish = FLayout::LetterX(*Run, Run->Lines[Line], Letter);
		if (To < 0) return 0;
		if (To >= Run->Lines.Num()) return Len;
		return Nearest(Run->Lines[To].From, LastIn(*Run, To, Len), Caret.Wish, [&](int32 I) { return FLayout::LetterX(*Run, Run->Lines[To], I); });
	}

	int32 FPage::LineEnd(const FElement& Field, int32 Letter, bool bEnd)
	{
		const FRun* const Run = RunOf(Field);
		if (!Run) return bEnd ? Field.Value.Len() : 0;
		const int32 Line = LineOf(*Run, Letter);
		return bEnd ? LastIn(*Run, Line, Field.Value.Len()) : Run->Lines[Line].From;
	}

	TPair<int32, int32> FPage::WordAt(const FElement& Field, int32 Letter) const
	{
		const FString& T = Field.Value;
		const auto Kind = [](TCHAR C) { return C == '\n' ? 0 : FChar::IsWhitespace(C) ? 1 : FChar::IsAlnum(C) || C == '_' || C > 0x2e80 ? 2 : 3; };
		if (T.IsEmpty()) return {0, 0};
		int32 From = FMath::Min(Letter, T.Len() - 1), To = From;
		const int32 Of = Kind(T[From]);
		while (From > 0 && Kind(T[From - 1]) == Of) --From;
		while (To < T.Len() && Kind(T[To]) == Of) ++To;
		return {From, To};
	}

	void FPage::SetCaret(int32 From, int32 To, bool bKeepWish)
	{
		if (!Active || !Active->IsField() || !Active->Style) return;
		FElement& Field = *Active;
		Caret.From = FMath::Clamp(From, 0, Field.Value.Len());
		Caret.To = FMath::Clamp(To, 0, Field.Value.Len());
		Caret.Since = Now;
		if (!bKeepWish) Caret.Wish = -1;
		bDirty = true;
		// The end that moves stays in sight.
		Update();
		const FBox2f Box = CaretBox(Field, Caret.To);
		if (const FRun* Run = RunOf(Field))
		{
			if (!Field.Style->Clips()) return;
			const auto Way = [](float Low, float High, float First, float Room) { return Low < First ? Low - First : High > First + Room ? High - First - Room : 0; };
			const FLine& L = Run->Lines[LineOf(*Run, Caret.To)];
			ScrollBy(Field, Way(Box.Min.X - Field.Border[3] - 8, Box.Max.X - Field.Border[3] + 8, Field.ScrollX, Field.ViewWidth()), Way(Run->Y + L.Y - Field.Border[0] - Field.Padding[0], Run->Y + L.Y + L.H - Field.Border[0] + Field.Padding[2], Field.ScrollY, Field.ViewHeight()));
			Reveal(Field, [&] { const FSlateRenderTransform T = ToScreen(Field); const FBox2f C = CaretBox(Field, Caret.To); const FVector2f Off(Field.ScrollX, Field.ScrollY); return FBox2f(T.TransformPoint(C.Min - Off), T.TransformPoint(C.Max - Off)); }, EShow::Nearest);
			return;
		}
		const TSharedRef<const FShaped> Text = Fonts.Shape(Field.Value, Field.Style->Font);
		const float X = Text->To(Caret.To), Room = Field.InnerWidth(), Most = FMath::Max(0.f, FMath::RoundToFloat(Text->Width) - Room);
		Field.ScrollX = FMath::Clamp(X < Field.ScrollX ? X : X > Field.ScrollX + Room ? X - Room : Field.ScrollX, 0.f, Most);
		Reveal(Field, [&] { const FSlateRenderTransform T = ToScreen(Field); const FBox2f C = CaretBox(Field, Caret.To); return FBox2f(T.TransformPoint(C.Min), T.TransformPoint(C.Max)); }, EShow::Nearest);
	}
}
