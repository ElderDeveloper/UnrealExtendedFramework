// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGLayout.h"

#include "Algo/BinarySearch.h"

namespace ESG::Page
{
	/** The letters and boxes of a run, one after the other, before they are cut into lines. */
	struct FInlineText
	{
		struct FPart { bool bBox = false; FElement* Of = nullptr; int32 From = 0, To = 0; TSharedPtr<const FShaped> Shaped; };
		struct FSpan { FElement* Of = nullptr; int32 From = 0, To = 0; float Start = 0, End = 0; };

		FString All;
		/** Where a letter begins, and where the one before it ends with everything that closes there. */
		TArray<float> Begins, Ends = {0};
		TArray<bool> bBreak, bHangs, bAnywhere;
		TArray<FPart> Parts;
		TArray<FSpan> Spans;
		/** Which letters came from which text. The node may be gone by now, so it is only compared. */
		struct FFrom { const FTextNode* Node = nullptr; int32 From = 0, To = 0; };
		TArray<FFrom> Texts;
		TArray<TPair<FElement*, int32>> Loose;
		float X = 0;
		bool bSpace = true;
		float LaidFor = -1;
	};

	namespace
	{
		constexpr TCHAR BoxMark = 0xfffc;

		bool Blank(TCHAR C) { return C == ' ' || C == '\t' || C == '\n' || C == '\r' || C == '\f'; }

		/** May a line end between A and B? As Chrome has it, measured for all pairs of the letters that the page uses. Before stands in front of A. */
		bool MayBreak(TCHAR Before, TCHAR A, TCHAR B)
		{
			const auto In = [](TCHAR C, const TCHAR* Set) { return FCString::Strchr(Set, C) != nullptr; };
			const auto Wide = [](TCHAR C) { return C > 0x2e80 && C != BoxMark; };
			if (B == ' ' || B == 0xa0 || A == 0xa0 || B >= 0xdc00 && B <= 0xdfff || B == 0xfe0f || B == 0x200d || A == 0x200d) return false;
			if (A == ' ' || A == 0x200b) return B != 0x200b;
			if (In(B, TEXT("!),./:;?]}\u2026\u2013\u201c\u201d\u2018\u2019\u2039\u203a\u00ab\u00bb\u200b")) || In(B, TEXT("\"'")) && A != '-') return false;
			if (In(A, TEXT("([{'\u201c\u201d\u2018\u2019\u2039\u203a\u00ab\u00bb"))) return false;
			if (A == BoxMark || B == BoxMark) return true;
			const bool bOpens = In(B, TEXT("(<[{")), bSign = In(B, TEXT("\u2014\u2212\u00b1\u00b0\u20ac\u00a3"));
			if (In(A, TEXT("!|}"))) return bOpens || B > 127;
			if (A == '"') return bOpens;
			if (In(A, TEXT("#&*=>~"))) return bOpens || B == 0x2014 || Wide(B);
			if (In(A, TEXT("%),.:;]"))) return bOpens || bSign || Wide(B);
			if (In(A, TEXT("+\\"))) return bOpens || bSign;
			if (A == '$') return bSign;
			if (A == '-') return B != '$' && (!FChar::IsDigit(B) || FChar::IsAlnum(Before));
			if (A == '/') return B > 127;
			if (A == '?') return true;
			if (In(A, TEXT("\u2026\u2013\u2014"))) return B != '-' && B != '|' && !(A == 0x2014 && B == 0x2014);
			if (In(A, TEXT("\u2212\u00b1\u20ac\u00a3\u00b0"))) return In(B, TEXT("$%(+[\\{")) || bSign || A == 0xb0 && Wide(B);
			if (Wide(A)) return !In(B, TEXT("-|%\u00b0"));
			return B == 0x2014 || Wide(B);
		}
	}

	void FLayout::ReadRun(FElement& E, FRun& Run, FInlineText& T)
	{
		// Pieces of text that stand side by side in one element are shaped as one.
		FString Text;
		FElement* TextOf = nullptr;
		const auto Flush = [&]
		{
			if (Text.IsEmpty()) return;
			const FStyle& S = *TextOf->Style;
			const bool bWraps = S.Space != ESpace::NoWrap && S.Space != ESpace::Pre;
			FInlineText::FPart& P = T.Parts.AddDefaulted_GetRef();
			P.Of = TextOf;
			P.From = T.All.Len();
			P.To = P.From + Text.Len();
			P.Shaped = Fonts.Shape(Text, S.Font);
			T.All += Text;
			int32 Glyph = 0;
			const float Zero = T.X;
			for (int32 I = 0; I < Text.Len(); ++I)
			{
				T.Begins.Add(T.X);
				for (; Glyph < P.Shaped->Glyphs.Num() && P.Shaped->Glyphs[Glyph].At <= I; ++Glyph) T.X += P.Shaped->Glyphs[Glyph].Advance;
				T.Ends.Add(T.X);
				const int32 At = P.From + I;
				T.bBreak.Add(At > 0 && (I > 0 ? bWraps : E.Style->Space != ESpace::NoWrap && E.Style->Space != ESpace::Pre) && MayBreak(At > 1 ? T.All[At - 2] : 0, T.All[At - 1], T.All[At]));
				T.bHangs.Add(Text[I] == ' ' && S.Space != ESpace::Pre);
				T.bAnywhere.Add(S.bAnywhere && bWraps);
			}
			T.X = Zero + FMath::CeilToFloat((T.X - Zero) * 64 - .01f) / 64; // whole units, as for every box
			T.Ends.Last() = T.X;
			Text.Reset();
		};
		const auto Letters = [&](FElement& Of, const FString& Data)
		{
			const FStyle& S = *Of.Style;
			const bool bCollapse = S.Space == ESpace::Normal || S.Space == ESpace::NoWrap || S.Space == ESpace::PreLine, bLines = S.Space != ESpace::Normal && S.Space != ESpace::NoWrap;
			if (TextOf != &Of) Flush();
			TextOf = &Of;
			for (const TCHAR C : Data)
			{
				if (bLines && C == '\n')
				{
					Flush();
					T.All.AppendChar('\n');
					T.Begins.Add(T.X);
					T.Ends.Add(T.X);
					T.bBreak.Add(false);
					T.bHangs.Add(false);
					T.bAnywhere.Add(false);
					T.bSpace = true;
				}
				else if (bCollapse && Blank(C)) { if (!T.bSpace) Text.AppendChar(' '); T.bSpace = true; }
				else if (C != '\r') { Text.AppendChar(C); T.bSpace = false; }
			}
		};
		TFunction<void(FNode*, FElement&)> Take = [&](FNode* N, FElement& Of)
		{
			if (const FTextNode* Node = N->TextNode())
			{
				if (TextOf != &Of) Flush();
				const int32 From = T.All.Len() + Text.Len();
				Letters(Of, Node->Data);
				Node->bLaid = true;
				if (const int32 To = T.All.Len() + Text.Len(); To > From) T.Texts.Add({Node, From, To});
				return;
			}
			FElement& C = *N->Element();
			if (!C.Style || C.Style->Display == EDisplay::None) return;
			const auto Inside = [&](FElement& From)
			{
				if (From.Before && From.Before->Shows()) Take(From.Before, From);
				for (FNode* K = From.First; K; K = K->Next) Take(K, From);
				if (From.After && From.After->Shows()) Take(From.After, From);
			};
			Flush();
			if (C.Style->Position == EPosition::Absolute || C.Style->Position == EPosition::Fixed)
			{
				C.Tie(*FrameOf(C, *Root));
				T.Loose.Emplace(&C, T.All.Len());
				return;
			}
			C.Untie();
			C.Holder = &E;
			if (C.Style->Display == EDisplay::Contents) { Inside(C); return; }
			static const FStr* const Br = FStr::Intern(TEXT("br"));
			if (C.Tag == Br)
			{
				T.All.AppendChar('\n');
				T.Begins.Add(T.X);
				T.Ends.Add(T.X);
				T.bBreak.Add(false);
				T.bHangs.Add(false);
				T.bAnywhere.Add(false);
				T.bSpace = true;
				return;
			}
			if (C.Style->Display == EDisplay::Inline && !C.bSvg)
			{
				Edges(C, 0);
				const int32 At = T.Spans.AddDefaulted();
				T.X += C.Margin[3];
				T.Spans[At].Of = &C;
				T.Spans[At].From = T.All.Len();
				T.Spans[At].Start = T.X;
				T.X += C.Border[3] + C.Padding[3];
				const bool bOpen = C.Border[3] + C.Padding[3] + C.Margin[3] != 0;
				if (C.bKids) { C.bKids = false; C.Kids.Reset(); C.Runs.Reset(); }
				Inside(C);
				Flush();
				T.X += C.Border[1] + C.Padding[1];
				T.Spans[At].To = T.All.Len();
				T.Spans[At].End = T.X;
				T.X += C.Margin[1];
				if (!bOpen || T.All.Len() > T.Spans[At].From) T.Ends.Last() = T.X;
				return;
			}
			// A box in the line.
			FInlineText::FPart& P = T.Parts.AddDefaulted_GetRef();
			P.bBox = true;
			P.Of = &C;
			P.From = T.All.Len();
			P.To = P.From + 1;
			T.All.AppendChar(BoxMark);
			T.Begins.Add(T.X);
			T.Ends.Add(T.X);
			T.bBreak.Add(P.From > 0 && E.Style->Space != ESpace::NoWrap && E.Style->Space != ESpace::Pre && MayBreak(0, T.All[P.From - 1], BoxMark));
			T.bHangs.Add(false);
			T.bAnywhere.Add(false);
			T.bSpace = false;
		};
		for (FNode* N : Run.Nodes)
		{
			FElement* Of = N->Parent;
			while (Of != &E && Of && Of->Style && Of->Style->Display == EDisplay::Contents && Of->Parent) { if (Of == &E) break; Of = Of->Parent; }
			// Text in an element without a box of its own still has that element's letters.
			Take(N, N->bText && N->Parent && N->Parent->Style ? *N->Parent : E);
		}
		Flush();
	}

	void FLayout::RunWidths(FElement& E, FRun& Run)
	{
		if (Run.Least >= 0) return;
		if (!Run.Text) { Run.Text = MakeShared<FInlineText>(); ReadRun(E, Run, *Run.Text); }
		const FInlineText& T = *Run.Text;
		// Boxes in the line bring their own widths, which are not in the places of the letters.
		TArray<float> Least, Most;
		Least.Init(0, T.All.Len());
		Most.Init(0, T.All.Len());
		for (const FInlineText::FPart& P : T.Parts)
			if (P.bBox)
			{
				float L, M;
				Edges(*P.Of, NAN);
				Widths(*P.Of, L, M);
				Least[P.From] = L + Outside(*P.Of, true);
				Most[P.From] = M + Outside(*P.Of, true);
			}
		float Narrow = 0, Wide = 0, LineMost = 0, WordLeast = 0;
		int32 Line = 0, Word = 0;
		const auto Trim = [&](int32 From, int32 End) { while (End > From && T.bHangs[End - 1]) --End; return End; };
		const auto EndWord = [&](int32 End) { Narrow = FMath::Max(Narrow, T.Ends[Trim(Word, End)] - T.Ends[Word] + WordLeast); Word = End; WordLeast = 0; };
		const auto EndLine = [&](int32 End) { Wide = FMath::Max(Wide, T.Ends[Trim(Line, End)] - T.Ends[Line] + LineMost); Line = End; LineMost = 0; };
		for (int32 I = 0; I < T.All.Len(); ++I)
		{
			if (T.All[I] == '\n') { EndWord(I); EndLine(I); Word = Line = I + 1; continue; }
			if (T.bBreak[I] || T.bAnywhere[I] && I > Word) EndWord(I);
			WordLeast += Least[I];
			LineMost += Most[I];
		}
		EndWord(T.All.Len());
		EndLine(T.All.Len());
		Run.Least = FMath::CeilToFloat(Narrow * 64) / 64;
		Run.Most = FMath::CeilToFloat(FMath::Max(Wide, Narrow) * 64) / 64;
	}

	float FLayout::LayRun(FElement& E, FRun& Run, float W, float H)
	{
		if (!Run.Text) { Run.Text = MakeShared<FInlineText>(); ReadRun(E, Run, *Run.Text); }
		if (Run.LaidW == W) return Run.H;
		Run.LaidW = W;
		FInlineText& T = *Run.Text;
		const FStyle& S = *E.Style;
		Run.W = W;
		Run.Lines.Reset();
		Run.Pieces.Reset();
		const int32 Num = T.All.Len();
		const float Room = W == W ? W + .02f : MAX_flt;

		// The boxes in the lines have to know their size first.
		TArray<float> Begins = T.Begins, Ends = T.Ends;
		bool bBoxes = false;
		for (const FInlineText::FPart& P : T.Parts) bBoxes |= P.bBox;
		TArray<float> Extra;
		if (bBoxes)
		{
			Extra.Init(0, Num + 1);
			for (const FInlineText::FPart& P : T.Parts)
			{
				if (!P.bBox) continue;
				FFit Fit;
				Fit.W = W;
				Fit.H = H;
				Fit.bShrink = true;
				const FPoint Size = Box(*P.Of, Fit);
				Edges(*P.Of, W);
				Extra[P.From] = Size.X + Outside(*P.Of, true);
			}
			float Sum = 0;
			for (int32 I = 0; I < Num; ++I) { Begins[I] += Sum; Sum += Extra[I]; Ends[I + 1] += Sum; }
		}
		const auto Moved = [&](float X, int32 At) { float Sum = 0; if (bBoxes) for (int32 I = 0; I < At; ++I) Sum += Extra[I]; return X + Sum; };
		const auto Trim = [&](int32 From, int32 End) { while (End > From && T.bHangs[End - 1]) --End; return End; };

		/** To leaves out the spaces that hang over the end of the line. */
		struct FCut { int32 From, To, Hung; };
		TArray<FCut> Cuts;
		for (int32 From = 0; From < Num;)
		{
			int32 Hard = From;
			while (Hard < Num && T.All[Hard] != '\n') ++Hard;
			int32 To = Hard;
			if (Ends[Trim(From, Hard)] - Ends[From] > Room)
			{
				int32 Best = -1, Next = Hard;
				for (int32 I = From + 1; I <= Hard; ++I)
				{
					if (I < Hard && !T.bBreak[I]) continue;
					if (Ends[Trim(From, I)] - Ends[From] > Room) { Next = I; break; }
					Best = I;
				}
				if (Best < 0)
				{
					Best = Next;
					if (T.bAnywhere[From])
					{
						int32 I = From + 1;
						while (I < Next && (Ends[I + 1] - Ends[From] <= Room || Begins[I] == Ends[I + 1])) ++I;
						Best = I;
					}
				}
				To = Best;
			}
			Cuts.Add({From, Trim(From, To), To});
			From = To < Num && T.All[To] == '\n' ? To + 1 : To;
			if (To < Hard) while (From < Num && T.bHangs[From]) ++From;
		}
		const int32 Clamp = S.Clamp > 0 ? S.Clamp : MAX_int32;
		const bool bClamped = Cuts.Num() > Clamp;
		if (bClamped) Cuts.SetNum(Clamp);

		const FFontSize& Strut = Fonts.SizeOf(S.Font);
		const float StrutLine = S.LineHeight(Fonts), StrutUp = Strut.Ascent + FMath::FloorToFloat((StrutLine - Strut.Ascent - Strut.Descent) / 2);
		// How far an element's letters stand above the base line of the run.
		const auto Raised = [&](const FElement* Of) { float Up = 0; for (; Of && Of != &E; Of = Of->Parent) if (Of->Style->Display == EDisplay::Inline && Of->Style->Vertical == 4) Up += Of->Style->Raise; return Up; };
		float Y = 0;
		int32 PartAt = 0;
		for (const FCut& Cut : Cuts)
		{
			FLine& Line = Run.Lines.AddDefaulted_GetRef();
			Line.First = Run.Pieces.Num();
			Line.From = Cut.From;
			Line.To = Cut.Hung;
			Line.Y = Y;
			const float Zero = Ends[Cut.From];
			Line.W = Ends[Cut.To] - Zero;
			float Above = StrutUp, Below = StrutLine - StrutUp, Least = 0;
			// Backgrounds of the inline elements first, so that they lie below the letters.
			for (const FInlineText::FSpan& Span : T.Spans)
			{
				if (Span.To < Cut.From || Span.From > Cut.To || Span.To == Cut.From && Span.From < Cut.From || Span.From == Cut.To && Span.To > Cut.To && Cut.To > Cut.From) continue;
				FPiece& P = Run.Pieces.AddDefaulted_GetRef();
				P.Kind = FPiece::Span;
				P.Of = Span.Of;
				P.bOpens = Span.From >= Cut.From;
				P.bEnds = Span.To <= Cut.To;
				P.X = P.bOpens ? Moved(Span.Start, Span.From) - Zero : 0;
				P.W = (P.bEnds ? Moved(Span.End, Span.To) - Zero : S.Space == ESpace::PreWrap ? Ends[Cut.Hung] - Zero : Line.W) - P.X;
				if (Span.To > Span.From)
				{
					// It keeps the line as high as its own lines are, also where it holds no letters.
					const FFontSize& Size = Fonts.SizeOf(Span.Of->Style->Font);
					const float High = Span.Of->Style->LineHeight(Fonts), Top = Size.Ascent + FMath::FloorToFloat((High - Size.Ascent - Size.Descent) / 2) + Raised(Span.Of);
					Above = FMath::Max(Above, Top);
					Below = FMath::Max(Below, High - Top);
				}
			}
			while (PartAt > 0 && T.Parts[PartAt - 1].To > Cut.From) --PartAt;
			while (PartAt < T.Parts.Num() && T.Parts[PartAt].To <= Cut.From) ++PartAt;
			for (int32 At = PartAt; At < T.Parts.Num() && T.Parts[At].From < Cut.To; ++At)
			{
				const FInlineText::FPart& Part = T.Parts[At];
				const int32 From = FMath::Max(Part.From, Cut.From), To = FMath::Min(Part.To, Cut.To);
				if (From >= To) continue;
				FPiece& P = Run.Pieces.AddDefaulted_GetRef();
				P.Of = Part.Of;
				P.X = Begins[From] - Zero;
				const FStyle& Ps = *Part.Of->Style;
				if (Part.bBox)
				{
					P.Kind = FPiece::Atom;
					P.W = Extra[Part.From];
					P.H = Part.Of->H + Outside(*Part.Of, false);
					const float Up = Raised(Part.Of->Parent);
					float Top;
					if (Ps.Vertical == 1) Top = P.H / 2 + Fonts.SizeOf(Part.Of->Parent ? Part.Of->Parent->Style->Font : S.Font).XHeight / 2 + Up;
					else if (Ps.Vertical == 2 || Ps.Vertical == 3) { Least = FMath::Max(Least, P.H); P.Y = MAX_flt; continue; }
					else Top = (Part.Of->Baseline == Part.Of->Baseline && !(Ps.Display == EDisplay::InlineBlock && Ps.Clips() && !IsControl(*Part.Of)) ? Part.Of->Margin[0] + LastBase(*Part.Of) : P.H) + Up + (Ps.Vertical == 4 ? Ps.Raise : 0);
					P.Y = -Top;
					Above = FMath::Max(Above, Top);
					Below = FMath::Max(Below, P.H - Top);
					continue;
				}
				P.Shaped = Part.Shaped;
				P.W = Ends[To] - Begins[From];
				int32 G = 0;
				const TArray<FGlyph>& Glyphs = Part.Shaped->Glyphs;
				while (G < Glyphs.Num() && Glyphs[G].At < From - Part.From) ++G;
				P.From = G;
				while (G < Glyphs.Num() && Glyphs[G].At < To - Part.From) ++G;
				P.To = G;
				P.Begin = From;
				P.End = To;
				P.W = P.To > P.From ? Glyphs[P.To - 1].X + Glyphs[P.To - 1].Advance - Glyphs[P.From].X : 0;
				const FFontSize& Size = Fonts.SizeOf(Ps.Font);
				const float High = Ps.LineHeight(Fonts), Up = Raised(Part.Of), Top = Size.Ascent + FMath::FloorToFloat((High - Size.Ascent - Size.Descent) / 2) + Up;
				P.Y = -Up;
				P.H = Size.Ascent + Size.Descent;
				Above = FMath::Max(Above, Top);
				Below = FMath::Max(Below, High - Top);
			}
			if (Above + Below < Least) Below = Least - Above;
			Line.H = Above + Below;
			Line.Base = Y + Above;
			Line.Num = Run.Pieces.Num() - Line.First;
			const bool bLast = &Cut == &Cuts.Last();
			if (S.bEllipsis && S.Clips() && Line.W > Room || bClamped && bLast)
			{
				const TSharedRef<const FShaped> Dots = Fonts.Shape(TEXT("…"), S.Font);
				const float End = FMath::Max(0.f, W - Dots->Width);
				float X = 0;
				for (int32 I = Line.First; I < Run.Pieces.Num(); ++I)
				{
					FPiece& P = Run.Pieces[I];
					if (P.Kind == FPiece::Span) continue; // cut off with everything else that stands out of the box
					if (P.Kind == FPiece::Letters && P.X < End)
					{
						const TArray<FGlyph>& Glyphs = P.Shaped->Glyphs;
						while (P.To > P.From && P.X + Glyphs[P.To - 1].X + Glyphs[P.To - 1].Advance - Glyphs[P.From].X > End + .02f) --P.To;
						P.W = P.To > P.From ? Glyphs[P.To - 1].X + Glyphs[P.To - 1].Advance - Glyphs[P.From].X : 0;
						if (P.To > P.From) { X = P.X + P.W; continue; }
					}
					else if (P.Kind == FPiece::Atom && P.X + P.W <= End) { X = P.X + P.W; continue; }
					Run.Pieces.RemoveAt(I--);
				}
				FPiece& P = Run.Pieces.AddDefaulted_GetRef();
				P.Of = &E;
				P.Shaped = Dots;
				P.To = Dots->Glyphs.Num();
				P.X = X;
				P.W = Dots->Width;
				P.H = Strut.Ascent + Strut.Descent;
				Line.Num = Run.Pieces.Num() - Line.First;
				Line.W = X + P.W;
				Run.bCut = true;
			}
			const float Free = W == W ? FMath::Max(0.f, W - Line.W) : 0, Shift = S.TextAlign == EPlace::Center ? Free / 2 : S.TextAlign == EPlace::End ? Free : 0;
			for (int32 I = Line.First; I < Run.Pieces.Num(); ++I)
			{
				FPiece& P = Run.Pieces[I];
				P.X += Shift;
				if (P.Kind == FPiece::Span)
				{
					const FFontSize& Size = Fonts.SizeOf(P.Of->Style->Font);
					P.Y = Line.Base - Raised(P.Of) - Size.Ascent - P.Of->Padding[0] - P.Of->Border[0];
					P.H = Size.Ascent + Size.Descent + P.Of->Padding[0] + P.Of->Padding[2] + P.Of->Border[0] + P.Of->Border[2];
				}
				else if (P.Y == MAX_flt) P.Y = P.Of->Style->Vertical == 2 ? Line.Y + Line.H - P.H : Line.Y;
				else P.Y += Line.Base;
			}
			for (const auto& L : T.Loose) if (L.Value >= Cut.From && (L.Value <= Cut.To || bLast)) { L.Key->RunX = Shift + Ends[FMath::Min(L.Value, Cut.To)] - Zero; L.Key->RunY = Line.Y; }
			Y += Line.H;
		}
		Run.H = Y;
		return Y;
	}

	float FLayout::LetterX(const FRun& Run, const FLine& Line, int32 Letter)
	{
		const TArray<float>& Ends = Run.Text->Ends;
		return Ends[FMath::Clamp(Letter, Line.From, FMath::Min(Line.To, Ends.Num() - 1))] - Ends[Line.From];
	}

	bool FLayout::TextBox(const FElement& Block, const FTextNode& Node, FHint& Hint, FBox2f& Out) const
	{
		if (!Node.bLaid || !Node.Parent || !Node.Parent->Style) return false;
		if (Hint.Block != &Block) Hint = {&Block, 0, 0};
		const FInlineText::FFrom* Found = nullptr;
		const FRun* Run = nullptr;
		for (int32 Turn = 0, First = Hint.Run; Turn <= Block.Runs.Num() && !Found && Block.Runs.Num(); ++Turn)
		{
			// From where the last one was found to the end, and then from the start.
			const int32 At = (First + Turn) % Block.Runs.Num();
			Run = &Block.Runs[At];
			if (!Run->Text) continue;
			for (int32 I = Turn == 0 ? Hint.At : 0; I < Run->Text->Texts.Num(); ++I) if (Run->Text->Texts[I].Node == &Node) { Found = &Run->Text->Texts[I]; Hint.Run = At; Hint.At = I; break; }
		}
		if (!Found) return false;
		const float Ascent = Fonts.SizeOf(Node.Parent->Style->Font).Ascent;
		Out = FBox2f(ForceInit);
		for (int32 I = Algo::LowerBoundBy(Run->Lines, Found->From + 1, [](const FLine& L) { return L.To; }); I < Run->Lines.Num() && Run->Lines[I].From < Found->To; ++I)
			for (int32 K = Run->Lines[I].First; K < Run->Lines[I].First + Run->Lines[I].Num; ++K)
			{
				const FPiece& P = Run->Pieces[K];
				if (P.Kind != FPiece::Letters || P.End <= Found->From || P.Begin >= Found->To) continue;
				const FVector2f At(Run->X + P.X, Run->Y + P.Y - Ascent);
				Out += FBox2f(At, At + FVector2f(P.W, P.H));
			}
		return Out.bIsValid != 0;
	}

	float FLayout::LastBase(const FElement& E)
	{
		// A block in a line stands on its last line, a flex or grid box on its first.
		if (E.Style->Display == EDisplay::InlineBlock && E.Lines.Num() == 1) return E.Lines[0];
		return E.Baseline;
	}

	void FLayout::MoveRun(FElement& E, FRun& Run, float X, float Y)
	{
		Run.X = X;
		Run.Y = Y;
		if (!Run.Text) return;
		for (const auto& L : Run.Text->Loose) { L.Key->FlowX = L.Key->RunX + X; L.Key->FlowY = L.Key->RunY + Y; }
		for (const FInlineText::FSpan& S : Run.Text->Spans) { S.Of->W = S.Of->H = 0; S.Of->bPlaced = false; }
		for (const FPiece& P : Run.Pieces)
		{
			FElement& C = *P.Of;
			if (P.Kind == FPiece::Atom) Put(C, E, X + P.X + C.Margin[3], Y + P.Y + C.Margin[0], Run.W, NAN);
			else if (P.Kind == FPiece::Span)
			{
				if (!C.bPlaced) { C.bPlaced = true; C.X = X + P.X; C.Y = Y + P.Y; C.W = P.W; C.H = P.H; continue; }
				const float R = FMath::Max(C.X + C.W, X + P.X + P.W), B = FMath::Max(C.Y + C.H, Y + P.Y + P.H);
				C.X = FMath::Min(C.X, X + P.X);
				C.Y = FMath::Min(C.Y, Y + P.Y);
				C.W = R - C.X;
				C.H = B - C.Y;
			}
		}
		for (const FInlineText::FSpan& S : Run.Text->Spans) PlaceAll(*S.Of);
	}
}
