// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGLayout.h"

namespace ESG::Page
{
	static bool Known(float V) { return V == V; }
	static constexpr float Unknown = std::numeric_limits<float>::quiet_NaN();
	static constexpr float ThinBar = 10;

	static bool IsFlex(const FStyle& S) { return S.Display == EDisplay::Flex || S.Display == EDisplay::InlineFlex; }
	static bool IsGrid(const FStyle& S) { return S.Display == EDisplay::Grid || S.Display == EDisplay::InlineGrid; }
	static bool IsLoose(const FStyle& S) { return S.Position == EPosition::Absolute || S.Position == EPosition::Fixed; }
	static bool IsInLine(const FElement& E)
	{
		const EDisplay D = E.Style->Display;
		return D == EDisplay::Inline || D == EDisplay::InlineBlock || D == EDisplay::InlineFlex || D == EDisplay::InlineGrid;
	}

	bool FLayout::IsControl(const FElement& E)
	{
		static const FStr* const Button = FStr::Intern(TEXT("button"));
		return E.Tag == Button || E.IsField();
	}

	bool FLayout::SamePlace(const FStyle& A, const FStyle& B)
	{
		const auto Four = [](const FLen (&X)[4], const FLen (&Y)[4]) { return X[0] == Y[0] && X[1] == Y[1] && X[2] == Y[2] && X[3] == Y[3]; };
		const auto Tracks = [](const FTracks& X, const FTracks& Y)
		{
			const auto Same = [](const TArray<FTrack>& P, const TArray<FTrack>& Q)
			{
				if (P.Num() != Q.Num()) return false;
				for (int32 I = 0; I < P.Num(); ++I) if (!(P[I].Min == Q[I].Min) || !(P[I].Max == Q[I].Max)) return false;
				return true;
			};
			return X.FillAt == Y.FillAt && Same(X.List, Y.List) && Same(X.Fill, Y.Fill);
		};
		const auto Place = [](const FGridPlace& X, const FGridPlace& Y) { return X.From == Y.From && X.To == Y.To && X.bSpan == Y.bSpan; };
		return A.Display == B.Display && A.Position == B.Position && A.bBorderBox == B.bBorderBox && A.Font == B.Font && A.Leading == B.Leading && A.TextAlign == B.TextAlign && A.Space == B.Space && A.bAnywhere == B.bAnywhere
			&& A.Width == B.Width && A.Height == B.Height && A.MinWidth == B.MinWidth && A.MinHeight == B.MinHeight && A.MaxWidth == B.MaxWidth && A.MaxHeight == B.MaxHeight
			&& Four(A.Margin, B.Margin) && Four(A.Padding, B.Padding) && Four(A.Inset, B.Inset) && FMemory::Memcmp(A.Border, B.Border, sizeof(A.Border)) == 0
			&& A.OverflowX == B.OverflowX && A.OverflowY == B.OverflowY && A.bEllipsis == B.bEllipsis && A.bGutter == B.bGutter && A.Clamp == B.Clamp && A.bThinBar == B.bThinBar && A.bNoBar == B.bNoBar
			&& A.bColumn == B.bColumn && A.bReverse == B.bReverse && A.bWrap == B.bWrap && A.Grow == B.Grow && A.Shrink == B.Shrink && A.Basis == B.Basis && A.Order == B.Order && A.GapX == B.GapX && A.GapY == B.GapY
			&& A.AlignItems == B.AlignItems && A.AlignSelf == B.AlignSelf && A.AlignContent == B.AlignContent && A.JustifyItems == B.JustifyItems && A.JustifySelf == B.JustifySelf && A.JustifyContent == B.JustifyContent
			&& Tracks(A.Columns, B.Columns) && Tracks(A.Rows, B.Rows) && Place(A.Column, B.Column) && Place(A.Row, B.Row) && A.PaperColumns == B.PaperColumns && A.PaperWidth == B.PaperWidth && A.bKeepTogether == B.bKeepTogether
			&& A.Aspect == B.Aspect && A.Vertical == B.Vertical && A.Raise == B.Raise && A.bCollapse == B.bCollapse && A.bFieldSizing == B.bFieldSizing && A.Content == B.Content && (A.Moves.Num() > 0) == (B.Moves.Num() > 0);
	}

	FElement* FLayout::FrameOf(const FElement& E, FElement& Root)
	{
		for (FElement* U = E.Parent; U; U = U->Parent)
			if (U->Style && U->Style->Display != EDisplay::Contents && (U->Style->Moves.Num() || E.Style->Position == EPosition::Absolute && U->Style->Position != EPosition::Static)) return U;
		return &Root;
	}

	// ---- children ----
	void FLayout::GatherFrom(FElement& From, FElement& E, int32& Open)
	{
		const bool bItems = IsFlex(*E.Style) || IsGrid(*E.Style);
		const auto Inline = [&](FNode* N)
		{
			if (Open < 0) { Open = E.Runs.AddDefaulted(); E.Kids.Add(FKid{nullptr, Open}); }
			E.Runs[Open].Nodes.Add(N);
		};
		const auto Take = [&](FNode* N)
		{
			if (FTextNode* T = N->TextNode())
			{
				const bool bKeeps = From.Style->Space == ESpace::Pre || From.Style->Space == ESpace::PreWrap;
				bool bBlank = !bKeeps;
				for (const TCHAR C : T->Data) if (!FChar::IsWhitespace(C) || C == 0xa0) { bBlank = false; break; }
				if (T->Data.IsEmpty() || bBlank && (Open < 0 || bItems)) return;
				Inline(N);
				return;
			}
			FElement& C = *N->Element();
			if (!C.Style || C.Style->Display == EDisplay::None) return;
			if (!IsLoose(*C.Style)) { C.Untie(); C.Holder = &E; }
			if (C.Style->Display == EDisplay::Contents) { GatherFrom(C, E, Open); return; }
			if (IsLoose(*C.Style) && Open >= 0 && !bItems) { Inline(N); return; }
			if (IsLoose(*C.Style))
			{
				C.Tie(*FrameOf(C, *Root));
				E.Kids.Add(FKid{&C, -2});
				return;
			}
			if (!bItems && IsInLine(C)) { Inline(N); return; }
			Open = -1;
			E.Kids.Add(FKid{&C, -1});
		};
		if (From.Before && From.Before->Shows()) Take(From.Before);
		for (FNode* N = From.First; N; N = N->Next) Take(N);
		if (From.After && From.After->Shows()) Take(From.After);
	}

	void FLayout::Gather(FElement& E)
	{
		E.bKids = false;
		E.Kids.Reset();
		E.Runs.Reset();
		int32 Open = -1;
		GatherFrom(E, E, Open);
		// Spaces between two blocks are nothing.
		E.Kids.RemoveAll([&](const FKid& K)
		{
			if (K.Run < 0) return false;
			for (const FNode* N : E.Runs[K.Run].Nodes)
			{
				if (!N->bText) return false;
				for (const TCHAR C : ((const FTextNode*)N)->Data) if (!FChar::IsWhitespace(C) || C == 0xa0) return false;
			}
			return E.Style->Space != ESpace::Pre && E.Style->Space != ESpace::PreWrap;
		});
		if (IsFlex(*E.Style) || IsGrid(*E.Style)) E.Kids.StableSort([](const FKid& A, const FKid& B) { return (A.Box ? A.Box->Style->Order : 0) < (B.Box ? B.Box->Style->Order : 0); });
	}

	// ---- sizes ----
	void FLayout::Edges(FElement& E, float Around) const
	{
		const FStyle& S = *E.Style;
		if (!Known(Around)) Around = 0;
		for (int32 I = 0; I < 4; ++I)
		{
			E.Border[I] = S.Border[I];
			E.Padding[I] = S.Padding[I].Get(Around);
			E.Margin[I] = S.Margin[I].IsSet() ? S.Margin[I].Get(Around) : 0;
		}
		if (E.SharedTop >= 0) { E.Border[0] = E.SharedTop; E.Border[2] = E.SharedEnd; }
	}

	float FLayout::SizeOf(const FElement& E, const FLen& Len, float Around, bool bAcross) const
	{
		if (!Len.IsSet() || Len.HasShare() && !Known(Around)) return Unknown;
		const float V = FMath::Max(0.f, Len.Get(Around));
		return E.Style->bBorderBox ? FMath::Max(V, Frame(E, bAcross)) : V + Frame(E, bAcross);
	}

	float FLayout::Limit(const FElement& E, float Size, float Around, bool bAcross) const
	{
		const float Most = SizeOf(E, bAcross ? E.Style->MaxWidth : E.Style->MaxHeight, Around, bAcross), Least = SizeOf(E, bAcross ? E.Style->MinWidth : E.Style->MinHeight, Around, bAcross);
		if (Known(Most)) Size = FMath::Min(Size, Most);
		if (Known(Least)) Size = FMath::Max(Size, Least);
		return Size;
	}

	/** Width and height that a drawing brings along, from its viewBox. */
	static bool IsPicture(const FElement& E)
	{
		static const FStr* const Image = FStr::Intern(TEXT("img"));
		return E.bSvg || E.Tag == Image;
	}

	static float ShapeOf(const FElement& E)
	{
		static const FStr* const ViewBox = FStr::Intern(TEXT("viewBox"));
		if (const FStr* const V = E.Attr(ViewBox))
		{
			TArray<FString> Parts;
			FString(V->View()).Replace(TEXT(","), TEXT(" ")).ParseIntoArrayWS(Parts);
			if (Parts.Num() == 4 && FCString::Atof(*Parts[3]) > 0) return FCString::Atof(*Parts[2]) / FCString::Atof(*Parts[3]);
		}
		return 0;
	}

	FLayout::FPoint FLayout::Box(FElement& E, const FFit& Fit, bool bMeasure)
	{
		if (E.bLast && E.Last_ == Fit) return FPoint(E.W, E.H);
		if (bMeasure) for (const FMemo& M : E.Memo) if (M.Fit == Fit) { E.Baseline = M.Base; return FPoint(M.W, M.H); }
		++Boxes;
		if (E.bKids) Gather(E);
		Edges(E, Fit.W);
		const FStyle& S = *E.Style;
		const float FrameW = Frame(E, true), FrameH = Frame(E, false);
		const bool bSvg = IsPicture(E);
		const float Shape = S.Aspect > 0 ? S.Aspect : bSvg ? ShapeOf(E) : 0;

		// The height of a cell counts for its row.
		float H = Known(Fit.SetH) ? Fit.SetH : S.Display == EDisplay::TableCell || Fit.bOwnHeight ? Unknown : SizeOf(E, S.Height, Fit.H, false);
		if (Known(H) && !Known(Fit.SetH)) H = Limit(E, H, Fit.H, false);
		float W = Known(Fit.SetW) ? Fit.SetW : SizeOf(E, S.Width, Fit.W, true);
		if (!Known(W))
		{
			const float Room = Known(Fit.W) ? FMath::Max(0.f, Fit.W - Outside(E, true)) : Unknown;
			if (Shape > 0 && Known(H)) W = (H - (S.bBorderBox ? 0 : FrameH)) * Shape + (S.bBorderBox ? 0 : FrameW);
			else if (bSvg) W = Shape > 0 && Known(Room) ? Room : 300;
			else if (S.Width.Kind == FLen::MaxContent || S.Width.Kind == FLen::MinContent || Fit.bShrink || !Known(Room) || IsControl(E))
			{
				float Least, Most;
				Widths(E, Least, Most);
				W = S.Width.Kind == FLen::MinContent ? Least : S.Width.Kind == FLen::MaxContent || !Known(Room) ? Most : FMath::Min(FMath::Max(Least, Room), Most);
			}
			else W = Room;
		}
		if (!Known(Fit.SetW)) W = Limit(E, W, Fit.W, true);
		if (S.Display == EDisplay::Table) { float Least, Most; Widths(E, Least, Most, true); W = FMath::Max(W, Least); Edges(E, Fit.W); }
		W = Unit(FMath::Max(W, FrameW));
		if (Shape > 0 && !Known(H)) H = Limit(E, (W - (S.bBorderBox && S.Aspect > 0 ? 0 : FrameW)) / Shape + (S.bBorderBox && S.Aspect > 0 ? 0 : FrameH), Fit.H, false);
		if (bSvg && !Known(H)) H = 150;

		// What is inside, with room for a bar once it is too high.
		E.W = W;
		E.BarX = S.bGutter && S.OverflowY == EOverflow::Auto && !S.bNoBar ? ThinBar : 0;
		E.BarY = 0;
		float Content = 0, Total = H;
		if (!bSvg)
		{
			const bool bMayX = S.OverflowX == EOverflow::Auto && !S.bNoBar, bMayY = S.OverflowY == EOverflow::Auto && !S.bNoBar;
			for (int32 Try = 0; Try < 3; ++Try)
			{
				const float InW = FMath::Max(0.f, W - FrameW - E.BarX), InH = Known(H) ? FMath::Max(0.f, H - FrameH - E.BarY) : Unknown;
				E.SpanW = E.SpanH = 0;
				Content = Inside(E, InW, InH);
				Total = Known(H) ? H : FMath::Max(Limit(E, Content + FrameH + E.BarY, Fit.H, false), FrameH);
				// Rows and items share the room that a least height gives, or stay within a largest one.
				if (!Known(H) && (IsFlex(S) || IsGrid(S)) && FMath::Abs(Total - Content - FrameH - E.BarY) > .01f) Inside(E, InW, FMath::Max(0.f, Total - FrameH - E.BarY));
				Total = Unit(Total);
				E.H = Total;
				if (!bMayX && !bMayY) break;
				// How far it reaches: boxes, lines and the padding after them, and what stands out of the boxes.
				Reach(E, false);
				float Right = FMath::Max(E.SpanW, E.ReachX - E.Border[3]), Bottom = FMath::Max3(E.SpanH, Content + E.Padding[0] + E.Padding[2], E.ReachY - E.Border[0]);
				for (const FKid& K : E.Kids)
				{
					if (K.Run >= 0) { const FRun& R = E.Runs[K.Run]; for (const FLine& L : R.Lines) Right = FMath::Max(Right, R.X - E.Border[3] + L.W + E.Padding[1]); }
					else if (K.Run == -1) Right = FMath::Max(Right, K.Box->X - E.Border[3] + K.Box->W + FMath::Max(0.f, K.Box->Margin[1]) + E.Padding[1]);
				}
				E.SpanW = Right;
				E.SpanH = Bottom;
				const bool bY = bMayY && E.BarX == 0 && Bottom > Total - E.Border[0] - E.Border[2] - E.BarY + .5f, bX = bMayX && E.BarY == 0 && Right > W - E.Border[1] - E.Border[3] - E.BarX + .5f;
				if (!bY && !bX) break;
				if (bY) E.BarX = ThinBar;
				if (bX) E.BarY = ThinBar;
			}
		}
		E.H = Total;
		// What a button holds stands in the middle of its height.
		if (IsControl(E) && !E.IsField() && !IsFlex(S) && !IsGrid(S)) if (const float Free = Total - FrameH - E.BarY - Content; Free > .01f) Lower(E, Free / 2);
		if (E.bSvg) Foreign(E, E);
		if (E.BarX == 0 && E.BarY == 0 && !S.Scrolls()) { E.SpanW = E.ViewWidth(); E.SpanH = FMath::Max3(E.IsField() ? E.SpanH : 0.f, E.ViewHeight(), Content + E.Padding[0] + E.Padding[2]); }
		PlaceAll(E);
		Reach(E, true);
		if (S.Scrolls()) { E.SpanW = FMath::Max(E.SpanW, E.ReachX - E.Border[3]); E.SpanH = FMath::Max(E.SpanH, E.ReachY - E.Border[0]); }
		if (S.Clips()) { E.ReachX = E.W; E.ReachY = E.H; } else { E.ReachX = FMath::Max(E.ReachX, E.W); E.ReachY = FMath::Max(E.ReachY, E.H); }
		E.bLast = true;
		E.Last_ = Fit;
		if (E.Memo.Num() >= 6) E.Memo.RemoveAt(0);
		E.Memo.Add(FMemo{Fit, W, Total, E.Baseline});
		return FPoint(W, Total);
	}

	void FLayout::Foreign(FElement& In, FElement& Svg)
	{
		static const FStr* const Tag = FStr::Intern(TEXT("foreignObject"));
		static const FStr* const Wide = FStr::Intern(TEXT("width"));
		static const FStr* const High = FStr::Intern(TEXT("height"));
		for (FNode* N = In.First; N; N = N->Next)
		{
			FElement* const C = N->Element();
			if (!C || !C->Shows()) continue;
			if (C->Tag != Tag) { Foreign(*C, Svg); continue; }
			const auto Size = [&](const FStr* Name) { const FStr* const V = C->Attr(Name); return V ? FCString::Atof(V->Text) : 0.f; };
			FFit Fit;
			Fit.W = Fit.SetW = Size(Wide);
			Fit.H = Fit.SetH = Size(High);
			C->Holder = &Svg;
			Box(*C, Fit);
		}
	}

	void FLayout::Reach(FElement& E, bool bLoose) const
	{
		E.ReachX = E.ReachY = 0;
		const auto Add = [&](const FElement& C)
		{
			float X = C.X + C.ReachX, Y = C.Y + C.ReachY;
			for (const FMove& M : C.Style->Moves) if (M.Kind == FMove::Translate) { X += M.X.Get(C.W); Y += M.Y.Get(C.H); }
			E.ReachX = FMath::Max(E.ReachX, X);
			E.ReachY = FMath::Max(E.ReachY, Y);
		};
		for (const FKid& K : E.Kids)
			if (K.Run == -1) Add(*K.Box);
			else if (K.Run >= 0)
			{
				const FRun& R = E.Runs[K.Run];
				E.ReachY = FMath::Max(E.ReachY, R.Y + R.H);
				for (const FLine& L : R.Lines) E.ReachX = FMath::Max(E.ReachX, R.X + L.W);
				for (const FPiece& P : R.Pieces) if (P.Kind == FPiece::Atom) Add(*P.Of);
			}
		if (bLoose) for (const FElement* L : E.Loose) if (L->Shows()) Add(*L);
	}

	void FLayout::Put(FElement& E, FElement& Holder, float X, float Y, float W, float H)
	{
		const FStyle& S = *E.Style;
		E.Holder = &Holder;
		if (S.Position == EPosition::Relative)
		{
			if (S.Inset[3].IsSet()) X += S.Inset[3].Get(W); else if (S.Inset[1].IsSet()) X -= S.Inset[1].Get(W);
			if (S.Inset[0].IsSet() && !(S.Inset[0].HasShare() && !Known(H))) Y += S.Inset[0].Get(H); else if (S.Inset[2].IsSet() && !(S.Inset[2].HasShare() && !Known(H))) Y -= S.Inset[2].Get(H);
		}
		E.X = Unit(X);
		E.Y = Unit(Y);
	}

	// ---- widths that the content asks for ----
	void FLayout::KidWidths(FElement& E, const FKid& Kid, float& Least, float& Most)
	{
		if (Kid.Run >= 0) { FRun& R = E.Runs[Kid.Run]; RunWidths(E, R); Least = R.Least; Most = R.Most; return; }
		Edges(*Kid.Box, Unknown);
		Widths(*Kid.Box, Least, Most);
		Least += Outside(*Kid.Box, true);
		Most += Outside(*Kid.Box, true);
	}

	void FLayout::Widths(FElement& E, float& Least, float& Most, bool bInside)
	{
		if (!bInside && E.Least >= 0) { Least = E.Least; Most = E.Most; return; }
		if (bInside && E.InLeast >= 0) { Least = E.InLeast; Most = E.InMost; return; }
		if (E.bKids) Gather(E);
		const FStyle& S = *E.Style;
		Edges(E, Unknown);
		const float Frame_ = Frame(E, true);
		Least = Most = 0;
		const float Set = bInside ? Unknown : SizeOf(E, S.Width, Unknown, true);
		if (Known(Set)) Least = Most = Set;
		else
		{
			if (IsPicture(E))
			{
				const float Height = SizeOf(E, S.Height, Unknown, false), Shape = ShapeOf(E);
				Most = Known(Height) && Shape > 0 ? Height * Shape : Shape > 0 ? 0 : 300;
				Least = S.Width.HasShare() ? 0 : Most;
			}
			else if (E.IsField())
			{
				if (S.bFieldSizing)
				{
					const FString Text = E.Value.IsEmpty() && E.Attr(FStr::Intern(TEXT("placeholder"))) ? FString(E.Attr(FStr::Intern(TEXT("placeholder")))->View()) : E.Value;
					Most = Least = Fonts.Shape(Text, S.Font)->Width;
				}
				else { const FFontSize& Size = Fonts.SizeOf(S.Font); Most = FMath::CeilToFloat(Size.Letter * 20 + FMath::Max(0.f, Size.Widest - Size.Letter)); Least = S.Width.HasShare() ? 0 : Most; }
			}
			else if (IsFlex(S) && !S.bColumn)
			{
				int32 Num = 0;
				for (const FKid& K : E.Kids)
				{
					if (K.Run == -2) continue;
					float L, M;
					KidWidths(E, K, L, M);
					if (K.Box && K.Box->Style->Basis.IsSet() && !K.Box->Style->Basis.HasShare() && K.Box->Style->Shrink == 0) L = M = FMath::Max(L, K.Box->Style->Basis.Px + Outside(*K.Box, true));
					Most += M;
					if (S.bWrap) Least = FMath::Max(Least, L); else Least += L;
					++Num;
				}
				if (Num > 1) { Most += (Num - 1) * S.GapX; if (!S.bWrap) Least += (Num - 1) * S.GapX; }
			}
			else if (IsGrid(S))
			{
				TArray<FCell> Cells;
				int32 Cols = 0, Rows = 0;
				TArray<FTrack> Tracks;
				GridTracks(S.Columns, Unknown, S.GapX, E.Kids.Num(), Tracks);
				Cols = Tracks.Num();
				PlaceCells(E, Cells, Cols, Rows);
				while (Tracks.Num() < Cols) Tracks.Add(FTrack());
				for (int32 Pass = 0; Pass < 2; ++Pass)
				{
					const TArray<FTrackSize> Sizes = SizeTracks(Tracks, Unknown, S.GapX, false, [&](int32 C, float& L, float& M, float& A)
					{
						KidWidths(E, Cells[C].Kid, L, M);
						A = L;
						if (Pass) return;
						M = L;
						// A flexible track shrinks as far as its items let it, whatever is in them.
						const FElement* const B = Cells[C].Kid.Box;
						bool bFlex = false;
						for (int32 T = Cells[C].Col; T < Cells[C].Col + Cells[C].Cols && T < Tracks.Num(); ++T) bFlex |= Tracks[T].Max.Kind == FLen::Fraction;
						if (!B || !bFlex || Known(SizeOf(*B, B->Style->Width, Unknown, true))) return;
						if (const float Low = SizeOf(*B, B->Style->MinWidth, Unknown, true); Known(Low)) A = Low + Outside(*B, true); else if (B->Style->Clips()) A = Frame(*B, true) + Outside(*B, true);
					}, Cells, true, Pass == 0);
					float Total = FMath::Max(0, Sizes.Num() - 1) * S.GapX;
					for (const FTrackSize& T : Sizes) Total += T.Base;
					(Pass ? Most : Least) = Total;
				}
			}
			else if (S.Display == EDisplay::Table)
			{
				TArray<TArray<FElement*>> Rows;
				TArray<FElement*> RowBoxes;
				TableRows(E, Rows, RowBoxes);
				TArray<float> L, M, Fixed, Share;
				TableWidths(E, Rows, L, M, Fixed, Share);
				for (const float V : L) Least += V;
				for (const float V : M) Most += V;
			}
			else for (const FKid& K : E.Kids)
			{
				if (K.Run == -2) continue;
				float L, M;
				KidWidths(E, K, L, M);
				Least = FMath::Max(Least, L);
				Most = FMath::Max(Most, M);
			}
			Least += Frame_;
			Most += Frame_;
			if (S.OverflowY == EOverflow::Auto && S.bGutter) { Least += ThinBar; Most += ThinBar; }
			if (S.Width.HasShare() && E.IsField()) Least = Frame_;
		}
		if (bInside) { E.InLeast = Least; E.InMost = FMath::Max(Least, Most); return; }
		Least = Limit(E, Least, Unknown, true);
		Most = FMath::Max(Least, Limit(E, Most, Unknown, true));
		E.Least = Least;
		E.Most = Most;
	}

	void FLayout::Lower(FElement& E, float By)
	{
		for (const FKid& K : E.Kids) if (K.Run >= 0) MoveRun(E, E.Runs[K.Run], E.Runs[K.Run].X, E.Runs[K.Run].Y + By); else if (K.Run == -1) K.Box->Y += By; else K.Box->FlowY += By;
		if (Known(E.Baseline)) E.Baseline += By;
	}

	float FLayout::Inside(FElement& E, float W, float H)
	{
		const FStyle& S = *E.Style;
		E.Baseline = Unknown;
		if (E.IsField()) return Field(E, W, H);
		if (IsFlex(S)) return Flex(E, W, H);
		if (IsGrid(S)) return Grid(E, W, H);
		if (S.Display == EDisplay::Table) return Table(E, W, H);
		if (S.PaperColumns > 0 || S.PaperWidth > 0) return Paper(E, W, H);
		return Flow(E, W, H);
	}

	float FLayout::Field(FElement& E, float W, float H)
	{
		const FFontSize& Size = Fonts.SizeOf(E.Style->Font);
		const float Line = FMath::Max(E.Style->LineHeight(Fonts), Size.Ascent + Size.Descent);
		static const FStr* const Area = FStr::Intern(TEXT("textarea"));
		if (E.Tag == Area)
		{
			// Its text is laid out by the lines of a run that belongs to nobody else.
			E.Runs.SetNum(1);
			E.Kids.Reset();
			FRun& R = E.Runs[0];
			R.Nodes.Reset();
			if (!E.First) E.Insert(new FTextNode(FStringView()), nullptr);
			FTextNode* const T = E.First->TextNode();
			T->Data = E.Value.IsEmpty() || E.Value.EndsWith(TEXT("\n")) ? E.Value + TEXT("\x200b") : E.Value;
			R.Nodes.Add(T);
			R.Text.Reset();
			R.LaidW = -1;
			const float Text = LayRun(E, R, W, H);
			MoveRun(E, R, E.Border[3] + E.Padding[3], E.Border[0] + E.Padding[0]);
			E.SpanH = Text + E.Padding[0] + E.Padding[2];
			if (E.Style->bFieldSizing) return FMath::Max(Text, Line);
			const FStr* const RowsOf = E.Attr(FStr::Intern(TEXT("rows")));
			return Line * (RowsOf ? FMath::Max(1, FCString::Atoi(*FString(RowsOf->View()))) : 2);
		}
		if (E.Style->Width.IsSet() && E.Style->Width.Px == 13 && E.Style->Border[0] == 0 && E.Attr(FStr::Intern(TEXT("type")))) return 13;
		E.Baseline = E.Border[0] + E.Padding[0] + (Known(H) ? (H - Line) / 2 : 0) + FMath::FloorToFloat((Line - Size.Ascent - Size.Descent) / 2) + Size.Ascent;
		return Line;
	}

	// ---- blocks ----
	/** Does this box keep the margins of its children inside? */
	static bool KeepsMargins(const FElement& E)
	{
		const FStyle& S = *E.Style;
		return S.Display != EDisplay::Block && S.Display != EDisplay::ListItem || S.Clips() || S.Position != EPosition::Static && S.Position != EPosition::Relative || S.PaperColumns > 0 || S.PaperWidth > 0
			|| E.Parent && E.Parent->Style && (IsFlex(*E.Parent->Style) || IsGrid(*E.Parent->Style)) || E.bRoot || E.IsField();
	}

	float FLayout::Flow(FElement& E, float W, float H)
	{
		const float Left = E.Border[3] + E.Padding[3], Top = E.Border[0] + E.Padding[0];
		const bool bOpenTop = !KeepsMargins(E) && Top == 0, bOpenEnd = !KeepsMargins(E) && E.Border[2] + E.Padding[2] == 0 && E.Style->Height.IsAuto();
		float Y = 0, Gap = 0;
		bool bFirst = true;
		const auto Join = [](float A, float B) { return A >= 0 && B >= 0 ? FMath::Max(A, B) : A < 0 && B < 0 ? FMath::Min(A, B) : A + B; };
		// The margins that stick out of a child that has nothing between them and its own first or last child.
		TFunction<float(FElement&, bool)> Out = [&](FElement& C, bool bTop) -> float
		{
			float M = C.Margin[bTop ? 0 : 2];
			if (KeepsMargins(C) || C.Border[bTop ? 0 : 2] + C.Padding[bTop ? 0 : 2] != 0 || !bTop && !C.Style->Height.IsAuto()) return M;
			if (C.bKids) Gather(C);
			const FKid* Edge = nullptr;
			for (const FKid& K : C.Kids) if (K.Run != -2) { Edge = &K; if (bTop) break; }
			if (!Edge || Edge->Run >= 0) return M;
			Edges(*Edge->Box, W);
			return Join(M, Out(*Edge->Box, bTop));
		};
		for (const FKid& K : E.Kids)
		{
			if (K.Run == -2) { K.Box->FlowX = Left; K.Box->FlowY = Top + Y + Gap; continue; }
			if (K.Run >= 0)
			{
				FRun& R = E.Runs[K.Run];
				const float Height = LayRun(E, R, W, H);
				if (Height > 0) { Y += Gap; Gap = 0; }
				MoveRun(E, R, Left, Top + Y);
				if (!Known(E.Baseline) && R.Lines.Num()) E.Baseline = R.Y + R.Lines[0].Base;
				if (R.Lines.Num()) E.Lines.SetNum(1), E.Lines[0] = R.Y + R.Lines.Last().Base;
				Y += Height;
				if (Height > 0) bFirst = false;
				continue;
			}
			FElement& C = *K.Box;
			Edges(C, W);
			const float MarginTop = Out(C, true), MarginEnd = Out(C, false);
			FFit Fit;
			Fit.W = W;
			Fit.H = H;
			const FPoint Size = Box(C, Fit);
			Edges(C, W);
			float X = C.Margin[3];
			if (C.Style->Margin[3].IsAuto() && C.Style->Margin[1].IsAuto()) X = FMath::Max(0.f, (W - Size.X) / 2);
			else if (C.Style->Margin[3].IsAuto()) X = FMath::Max(0.f, W - Size.X - C.Margin[1]);
			if (bFirst && bOpenTop) Gap = 0; else Gap = Join(Gap, MarginTop);
			bFirst = false;
			Y += Gap;
			Put(C, E, Left + X, Top + Y, W, H);
			if (!Known(E.Baseline) && Known(C.Baseline)) E.Baseline = Top + Y + C.Baseline;
			Y += Size.Y;
			Gap = MarginEnd;
		}
		return FMath::Max(0.f, Y + (bOpenEnd ? 0 : Gap));
	}

	// ---- flex ----
	float FLayout::Flex(FElement& E, float W, float H)
	{
		const FStyle& S = *E.Style;
		const bool bRow = !S.bColumn;
		const float Main = bRow ? W : H, Cross = bRow ? H : W, GapMain = bRow ? S.GapX : S.GapY, GapCross = bRow ? S.GapY : S.GapX;
		const float Left = E.Border[3] + E.Padding[3], Top = E.Border[0] + E.Padding[0];
		struct FItem { FKid Kid; float Basis = 0, Least = 0, Most = MAX_flt, Size = 0, Cross = 0, Margins = 0, CrossMargins = 0, Grow = 0, Shrink = 1, Inner = 0, Base = NAN; EPlace Align = EPlace::Stretch; bool bFixed = false, bCrossAuto = true, bAuto[4] = {}; };
		TArray<FItem, TInlineAllocator<16>> Items;
		const auto Sheet = [](EPlace P) { return P == EPlace::Normal ? EPlace::Stretch : P; };
		for (const FKid& K : E.Kids)
		{
			if (K.Run == -2) { K.Box->FlowX = Left; K.Box->FlowY = Top; continue; }
			FItem& I = Items.AddDefaulted_GetRef();
			I.Kid = K;
			I.Align = Sheet(S.AlignItems);
			if (K.Run >= 0)
			{
				FRun& R = E.Runs[K.Run];
				RunWidths(E, R);
				if (bRow) { I.Basis = R.Most; I.Least = R.Least; } else I.Basis = I.Least = LayRun(E, R, W, H);
				continue;
			}
			FElement& C = *K.Box;
			const FStyle& Cs = *C.Style;
			Edges(C, W);
			for (int32 M = 0; M < 4; ++M) I.bAuto[M] = Cs.Margin[M].IsAuto();
			if (Cs.bAlignSelf) I.Align = Sheet(Cs.AlignSelf);
			I.Margins = Outside(C, bRow);
			I.CrossMargins = Outside(C, !bRow);
			I.Grow = Cs.Grow;
			I.Shrink = Cs.Shrink;
			I.Inner = Frame(C, bRow);
			const FLen& CrossSize = bRow ? Cs.Height : Cs.Width;
			I.bCrossAuto = !Known(SizeOf(C, CrossSize, bRow ? H : W, !bRow));
			const float Set = SizeOf(C, bRow ? Cs.Width : Cs.Height, Main, bRow);
			// A basis of nothing counts only if there is a size to share out.
			const bool bBasis = Cs.Basis.IsSet() && !(!Known(Main) && (Cs.Basis.HasShare() || Cs.Basis.Px == 0));
			float Content = Unknown;
			const auto ContentSize = [&]
			{
				if (Known(Content)) return Content;
				if (bRow)
				{
					float Least, Most;
					Widths(C, Least, Most);
					Content = Most;
					if (const float Shape = Cs.Aspect > 0 ? Cs.Aspect : IsPicture(C) ? ShapeOf(C) : 0; Shape > 0 && !Cs.Width.IsSet()) { const float High = SizeOf(C, Cs.Height, H, false); if (Known(High)) Content = High * Shape; }
				}
				else
				{
					FFit Fit;
					Fit.W = W;
					Fit.H = H;
					if (I.Align == EPlace::Stretch && I.bCrossAuto && !I.bAuto[1] && !I.bAuto[3]) Fit.SetW = Limit(C, FMath::Max(0.f, W - I.CrossMargins), W, true); else Fit.bShrink = true;
					Content = Box(C, Fit, true).Y;
				}
				return Content;
			};
			I.Basis = bBasis ? FMath::Max(I.Inner, SizeOf(C, Cs.Basis, Main, bRow)) : Known(Set) ? Set : ContentSize();
			const FLen& Low = bRow ? Cs.MinWidth : Cs.MinHeight;
			const FLen& High = bRow ? Cs.MaxWidth : Cs.MaxHeight;
			if (const float V = SizeOf(C, High, Main, bRow); Known(V)) I.Most = V;
			if (const float V = SizeOf(C, Low, Main, bRow); Known(V)) I.Least = V;
			else if (Low.IsAuto() && !Cs.Clips())
			{
				float Least = 0;
				if (bRow) { float Most; Widths(C, Least, Most, !IsPicture(C) && !C.IsField()); if (Known(Set)) Least = FMath::Min(Least, Set); }
				else if (IsPicture(C) && Known(Set)) Least = Set;
				else if (Known(Set))
				{
					FFit Fit;
					Fit.W = W;
					Fit.H = H;
					Fit.bOwnHeight = true;
					if (I.Align == EPlace::Stretch && I.bCrossAuto && !I.bAuto[1] && !I.bAuto[3]) Fit.SetW = Limit(C, FMath::Max(0.f, W - I.CrossMargins), W, true); else Fit.bShrink = true;
					Least = FMath::Min(Set, Box(C, Fit, true).Y);
				}
				else Least = ContentSize();
				I.Least = FMath::Min(Least, I.Most);
			}
			I.Least = FMath::Max(I.Least, I.Inner);
		}
		for (FItem& I : Items) I.Size = FMath::Max(I.Least, FMath::Min(I.Basis, I.Most));

		// Lines
		struct FRow { int32 From = 0, To = 0; float Cross = 0, Base = 0, At = 0; };
		TArray<FRow, TInlineAllocator<4>> Rows;
		Rows.AddDefaulted();
		if (S.bWrap && Known(Main))
		{
			float Used = 0;
			for (int32 At = 0; At < Items.Num(); ++At)
			{
				const float Take = Items[At].Size + Items[At].Margins;
				if (At > Rows.Last().From && Used + GapMain + Take > Main + .03f) { Rows.Last().To = At; Rows.Add(FRow{At, At}); Used = Take; }
				else Used += (At > Rows.Last().From ? GapMain : 0) + Take;
			}
		}
		Rows.Last().To = Items.Num();

		// Sizes along the line
		for (const FRow& Row : Rows)
		{
			if (!Known(Main)) continue;
			const float Room = Main - FMath::Max(0, Row.To - Row.From - 1) * GapMain;
			float Used = 0;
			for (int32 At = Row.From; At < Row.To; ++At) Used += Items[At].Size + Items[At].Margins;
			const bool bGrow = Used < Room;
			for (int32 At = Row.From; At < Row.To; ++At)
			{
				FItem& I = Items[At];
				const float Factor = bGrow ? I.Grow : I.Shrink;
				I.bFixed = Factor == 0 || (bGrow ? I.Basis > I.Size : I.Basis < I.Size);
			}
			for (int32 Turn = 0; Turn < Items.Num() + 1; ++Turn)
			{
				float Free = Room, Factors = 0, Scaled = 0;
				bool bOpen = false;
				for (int32 At = Row.From; At < Row.To; ++At)
				{
					const FItem& I = Items[At];
					Free -= I.Margins + (I.bFixed ? I.Size : I.Basis);
					if (I.bFixed) continue;
					bOpen = true;
					Factors += bGrow ? I.Grow : I.Shrink;
					Scaled += I.Shrink * FMath::Max(0.f, I.Basis - I.Inner);
				}
				if (!bOpen) break;
				if (Factors < 1 && bGrow) Free *= Factors;
				float Wrong = 0;
				TArray<float, TInlineAllocator<16>> Off;
				for (int32 At = Row.From; At < Row.To; ++At)
				{
					FItem& I = Items[At];
					Off.Add(0);
					if (I.bFixed) continue;
					float Size = I.Basis;
					if (bGrow && Free > 0 && Factors > 0) Size += Free * I.Grow / Factors;
					else if (!bGrow && Free < 0 && Scaled > 0) Size += Free * I.Shrink * FMath::Max(0.f, I.Basis - I.Inner) / Scaled;
					const float Held = FMath::Max(I.Least, FMath::Min(Size, I.Most));
					Off.Last() = Held - Size;
					Wrong += Held - Size;
					I.Size = Held;
				}
				bool bAny = false;
				for (int32 At = Row.From; At < Row.To; ++At)
				{
					FItem& I = Items[At];
					const float O = Off[At - Row.From];
					if (I.bFixed) continue;
					if (FMath::Abs(Wrong) < .001f || Wrong > 0 && O > 0 || Wrong < 0 && O < 0) I.bFixed = true; else bAny = true;
				}
				if (!bAny) break;
			}
		}

		// Sizes across
		const auto FitOf = [&](const FItem& I, float CrossSize)
		{
			FFit Fit;
			Fit.W = W;
			Fit.H = H;
			if (bRow) { Fit.SetW = I.Size; Fit.SetH = CrossSize; }
			else { Fit.SetH = I.Size; Fit.SetW = CrossSize; Fit.bShrink = !Known(CrossSize); }
			return Fit;
		};
		const auto Stretches = [&](const FItem& I) { return I.Kid.Box && I.Align == EPlace::Stretch && I.bCrossAuto && !(bRow ? I.bAuto[0] || I.bAuto[2] : I.bAuto[1] || I.bAuto[3]); };
		const bool bOne = !S.bWrap && Known(Cross);
		for (FRow& Row : Rows)
		{
			float Above = 0, Below = 0;
			for (int32 At = Row.From; At < Row.To; ++At)
			{
				FItem& I = Items[At];
				if (I.Kid.Run >= 0) { FRun& R = E.Runs[I.Kid.Run]; I.Cross = bRow ? LayRun(E, R, FMath::Max(0.f, I.Size), H) : W; if (R.Lines.Num()) I.Base = R.Lines[0].Base; }
				else if (bOne && Stretches(I))
				{
					I.Cross = Limit(*I.Kid.Box, FMath::Max(0.f, Cross - I.CrossMargins), Cross, !bRow);
					if (S.AlignItems == EPlace::Baseline) { Box(*I.Kid.Box, FitOf(I, I.Cross)); I.Base = I.Kid.Box->Baseline; }
				}
				else
				{
					const FPoint Size = Box(*I.Kid.Box, FitOf(I, Unknown), true);
					I.Cross = bRow ? Size.Y : Size.X;
					I.Base = I.Kid.Box->Baseline;
				}
				if (bRow && I.Align == EPlace::Baseline)
				{
					const float Up = Known(I.Base) ? I.Base + (I.Kid.Box ? I.Kid.Box->Margin[0] : 0) : I.Cross + I.CrossMargins;
					Above = FMath::Max(Above, Up);
					Below = FMath::Max(Below, I.Cross + I.CrossMargins - Up);
				}
				else Row.Cross = FMath::Max(Row.Cross, I.Cross + I.CrossMargins);
			}
			Row.Base = Above;
			Row.Cross = FMath::Max(Row.Cross, Above + Below);
			if (bOne) Row.Cross = Cross;
		}
		float Total = FMath::Max(0, Rows.Num() - 1) * GapCross;
		for (const FRow& Row : Rows) Total += Row.Cross;
		float Start = 0, Between = 0;
		if (S.bWrap && Known(Cross))
		{
			const float Free = Cross - Total; // below nothing when the lines stand out of the box
			switch (S.AlignContent)
			{
			case EPlace::Center: Start = Free / 2; break;
			case EPlace::End: Start = Free; break;
			case EPlace::Start: break;
			case EPlace::Between: if (Rows.Num() > 1 && Free > 0) Between = Free / (Rows.Num() - 1); break;
			default: if (Free > 0) for (FRow& Row : Rows) Row.Cross += Free / Rows.Num();
			}
		}

		// Places
		float CrossAt = Start, Longest = 0;
		for (FRow& Row : Rows)
		{
			Row.At = CrossAt;
			float Used = FMath::Max(0, Row.To - Row.From - 1) * GapMain;
			int32 Autos = 0;
			for (int32 At = Row.From; At < Row.To; ++At)
			{
				const FItem& I = Items[At];
				Used += I.Size + I.Margins;
				Autos += (bRow ? I.bAuto[1] : I.bAuto[2]) + (bRow ? I.bAuto[3] : I.bAuto[0]);
			}
			Longest = FMath::Max(Longest, Used);
			const float Free = Known(Main) ? Main - Used : 0, Whole = Known(Main) ? Main : Used;
			float At_ = 0, Space = 0, Auto = 0;
			if (Autos && Free > 0) Auto = Free / Autos;
			else if (S.JustifyContent == EPlace::Center) At_ = Free / 2;
			else if (S.JustifyContent == EPlace::End) At_ = Free;
			else if (S.JustifyContent == EPlace::Between && Free > 0 && Row.To - Row.From > 1) Space = Free / (Row.To - Row.From - 1);
			for (int32 At = Row.From; At < Row.To; ++At)
			{
				FItem& I = Items[At];
				FElement* const C = I.Kid.Box;
				if (C)
				{
					const bool bStretch = Stretches(I);
					const float Size = bStretch ? Limit(*C, FMath::Max(0.f, Row.Cross - I.CrossMargins), Cross, !bRow) : Unknown;
					const FPoint Got = Box(*C, FitOf(I, Size));
					I.Cross = bRow ? Got.Y : Got.X;
				}
				const float Lead = C ? C->Margin[bRow ? 3 : 0] + ((bRow ? I.bAuto[3] : I.bAuto[0]) ? Auto : 0) : 0, Trail = C ? C->Margin[bRow ? 1 : 2] + ((bRow ? I.bAuto[1] : I.bAuto[2]) ? Auto : 0) : 0;
				const float CrossLead = C ? C->Margin[bRow ? 0 : 3] : 0;
				const float Rest = Row.Cross - I.Cross - I.CrossMargins;
				float Off = CrossLead;
				const bool bAutoA = bRow ? I.bAuto[0] : I.bAuto[3], bAutoB = bRow ? I.bAuto[2] : I.bAuto[1];
				if ((bAutoA || bAutoB) && Rest > 0) Off += bAutoA && bAutoB ? Rest / 2 : bAutoA ? Rest : 0;
				else if (I.Align == EPlace::Center) Off += Rest / 2;
				else if (I.Align == EPlace::End) Off += Rest;
				else if (I.Align == EPlace::Baseline && bRow) Off = Row.Base - (Known(I.Base) ? I.Base : I.Cross);
				At_ += S.bReverse ? Trail : Lead;
				const float Along = S.bReverse ? Whole - At_ - I.Size : At_, X = Left + (bRow ? Along : CrossAt + Off), Y = Top + (bRow ? CrossAt + Off : Along);
				if (C)
				{
					Put(*C, E, X, Y, W, H);
					if (!Known(E.Baseline)) E.Baseline = Y + (Known(C->Baseline) ? C->Baseline : C->H);
				}
				else
				{
					FRun& R = E.Runs[I.Kid.Run];
					LayRun(E, R, bRow ? I.Size : W, H);
					MoveRun(E, R, Left + (bRow ? Along : 0), Y);
					if (!Known(E.Baseline) && R.Lines.Num()) E.Baseline = Y + R.Lines[0].Base;
				}
				At_ += I.Size + (S.bReverse ? Lead : Trail) + GapMain + Space;
			}
			CrossAt += Row.Cross + GapCross + Between;
		}
		return bRow ? Total : Longest;
	}

	// ---- grid ----
	void FLayout::GridTracks(const FTracks& From, float Room, float Gap, int32 Kids, TArray<FTrack>& Out) const
	{
		Out = From.List;
		if (!From.Fill.Num()) return;
		float Each_ = 0, Other = 0;
		const auto Fixed = [&](const FTrack& T) { return T.Max.IsSet() ? T.Max.Get(Known(Room) ? Room : 0) : T.Min.IsSet() ? T.Min.Get(Known(Room) ? Room : 0) : 0; };
		for (const FTrack& T : From.Fill) Each_ += FMath::Max(1.f, T.Min.IsSet() && T.Max.Kind == FLen::Fraction ? T.Min.Get(Known(Room) ? Room : 0) : Fixed(T)) + Gap;
		for (const FTrack& T : From.List) Other += Fixed(T) + Gap;
		int32 Num = Known(Room) ? FMath::Max(1, FMath::FloorToInt((Room + Gap - Other + .01f) / Each_)) : 1;
		if (From.bFit) Num = FMath::Clamp(Num, 1, FMath::Max(1, Kids));
		TArray<FTrack> Many;
		for (int32 N = 0; N < Num; ++N) Many.Append(From.Fill);
		Out.Insert(Many, From.FillAt);
	}

	void FLayout::PlaceCells(FElement& E, TArray<FCell>& Cells, int32& Cols, int32& Rows)
	{
		TSet<FIntPoint> Taken;
		const auto Line = [](const FGridPlace& P, int32 Num, int32& From, int32& Span)
		{
			const auto At = [Num](int32 L) { return L > 0 ? L - 1 : Num + L + 1; };
			From = P.From ? At(P.From) : -1;
			Span = P.bSpan ? FMath::Max(1, P.To) : P.From && P.To ? FMath::Max(1, At(P.To) - From) : 1;
		};
		const int32 Explicit = FMath::Max(1, Cols), ExplicitRows = E.Style->Rows.List.Num();
		for (const FKid& K : E.Kids)
		{
			if (K.Run == -2) continue;
			FCell C;
			C.Kid = K;
			C.Col = C.Row = -1;
			if (K.Box) { Line(K.Box->Style->Column, Explicit, C.Col, C.Cols); Line(K.Box->Style->Row, ExplicitRows, C.Row, C.Rows); }
			Cells.Add(C);
			if (C.Col >= 0) Cols = FMath::Max(Cols, C.Col + C.Cols);
			else Cols = FMath::Max(Cols, C.Cols);
		}
		Cols = FMath::Max(1, Cols);
		const auto Free = [&](const FCell& C, int32 X, int32 Y) { for (int32 Dy = 0; Dy < C.Rows; ++Dy) for (int32 Dx = 0; Dx < C.Cols; ++Dx) if (X + Dx >= Cols || Taken.Contains(FIntPoint(X + Dx, Y + Dy))) return false; return true; };
		const auto Take = [&](FCell& C, int32 X, int32 Y) { C.Col = X; C.Row = Y; for (int32 Dy = 0; Dy < C.Rows; ++Dy) for (int32 Dx = 0; Dx < C.Cols; ++Dx) Taken.Add(FIntPoint(X + Dx, Y + Dy)); Rows = FMath::Max(Rows, Y + C.Rows); };
		Rows = FMath::Max(Rows, ExplicitRows);
		for (FCell& C : Cells) if (C.Col >= 0 && C.Row >= 0) Take(C, C.Col, C.Row);
		for (FCell& C : Cells) if (C.Col < 0 && C.Row >= 0) for (int32 X = 0;; ++X) if (X + C.Cols > Cols || Free(C, X, C.Row)) { Take(C, FMath::Min(X, FMath::Max(0, Cols - C.Cols)), C.Row); break; }
		int32 X = 0, Y = 0;
		TSet<const FCell*> Done;
		for (FCell& C : Cells)
		{
			const bool bPlaced = C.Row >= 0;
			if (bPlaced) continue;
			if (C.Col >= 0)
			{
				if (C.Col < X) ++Y;
				while (!Free(C, C.Col, Y)) ++Y;
				X = C.Col;
			}
			else while (!Free(C, X, Y)) if (++X + C.Cols > Cols) { X = 0; ++Y; }
			Take(C, X, Y);
		}
	}

	TArray<FLayout::FTrackSize> FLayout::SizeTracks(TArray<FTrack>& Tracks, float Room, float Gap, bool bStretch, TFunctionRef<void(int32, float&, float&, float&)> Contribution, const TArray<FCell>& Cells, bool bCols, bool bLeast)
	{
		TArray<FTrackSize> Sizes;
		for (const FTrack& T : Tracks)
		{
			FTrackSize& S = Sizes.AddDefaulted_GetRef();
			const bool bMinSet = T.Min.IsSet() && !(T.Min.HasShare() && !Known(Room)), bMaxSet = T.Max.IsSet() && !(T.Max.HasShare() && !Known(Room));
			if (bMinSet) S.Base = T.Min.Get(Room);
			else { S.bMinAuto = T.Min.IsAuto() || T.Min.IsSet(); S.bMinContent = T.Min.Kind == FLen::MinContent; S.bMaxContent = T.Min.Kind == FLen::MaxContent; }
			if (T.Max.Kind == FLen::Fraction) { S.Flex = T.Max.Px; S.Limit = S.Base; }
			else if (bMaxSet) S.Limit = FMath::Max(S.Base, T.Max.Get(Room));
			else { S.bIntrinsicMax = true; S.bLimitMin = T.Max.Kind == FLen::MinContent; S.bAutoMax = T.Max.IsAuto() || T.Max.IsSet(); S.Limit = -1; }
		}
		// What the content asks for, first from what stands in one track.
		TArray<float> Needs, Wants;
		Needs.Init(0, Cells.Num());
		Wants.Init(0, Cells.Num());
		TArray<int32> Order;
		for (int32 C = 0; C < Cells.Num(); ++C) Order.Add(C);
		Order.StableSort([&](int32 A, int32 B) { return (bCols ? Cells[A].Cols : Cells[A].Rows) < (bCols ? Cells[B].Cols : Cells[B].Rows); });
		for (const int32 C : Order)
		{
			const int32 From = bCols ? Cells[C].Col : Cells[C].Row, Span = bCols ? Cells[C].Cols : Cells[C].Rows;
			bool bAsk = false, bFlex = false;
			for (int32 T = From; T < From + Span && T < Sizes.Num(); ++T) { const FTrackSize& S = Sizes[T]; bAsk |= S.bMinAuto || S.bMinContent || S.bMaxContent || S.bIntrinsicMax || S.Flex > 0 && !Known(Room); bFlex |= S.Flex > 0; }
			if (!bAsk) continue;
			float Least = 0, Most = 0, Auto = 0;
			Contribution(C, Least, Most, Auto);
			Wants[C] = Most;
			if (Span == 1)
			{
				FTrackSize& S = Sizes[From];
				if (S.bMinAuto) S.Base = FMath::Max(S.Base, S.bIntrinsicMax || S.Flex > 0 ? Auto : FMath::Min(Auto, S.Limit));
				else if (S.bMinContent) S.Base = FMath::Max(S.Base, Least);
				else if (S.bMaxContent) S.Base = FMath::Max(S.Base, Most);
				if (S.bIntrinsicMax) S.Limit = FMath::Max3(S.Limit, S.bLimitMin ? Least : Most, S.Base);
				continue;
			}
			// More than one track: what is missing goes to those that take their size from the content, or to the flexible ones among them.
			for (int32 Pass = 0; Pass < (bFlex ? 1 : 2); ++Pass)
			{
				float Has = (Span - 1) * Gap;
				TArray<int32, TInlineAllocator<8>> Open;
				for (int32 T = From; T < From + Span && T < Sizes.Num(); ++T)
				{
					FTrackSize& S = Sizes[T];
					Has += Pass ? FMath::Max(S.Limit, S.Base) : S.Base;
					if (Pass ? S.bIntrinsicMax : bFlex ? S.Flex > 0 && S.bMinAuto : S.bMinAuto || S.bMinContent || S.bMaxContent) Open.Add(T);
				}
				const float Missing = (Pass ? Most : Auto) - Has;
				if (Missing <= 0 || !Open.Num()) continue;
				for (const int32 T : Open) { FTrackSize& S = Sizes[T]; if (Pass) S.Limit = FMath::Max(S.Limit, S.Base) + Missing / Open.Num(); else { S.Base += Missing / Open.Num(); if (S.bIntrinsicMax) S.Limit = FMath::Max(S.Limit, S.Base); } }
			}
		}
		for (FTrackSize& S : Sizes) S.Limit = FMath::Max(S.Limit, S.Base);

		const float Gaps = FMath::Max(0, Sizes.Num() - 1) * Gap;
		const auto Sum = [&] { float T = Gaps; for (const FTrackSize& S : Sizes) T += S.Base; return T; };
		float Flexes = 0;
		for (const FTrackSize& S : Sizes) Flexes += S.Flex;
		// Up to their largest size.
		if (!Known(Room)) { for (FTrackSize& S : Sizes) if (S.Flex == 0) S.Base = S.Limit; }
		else for (float Free = Room - Sum(); Free > .01f;)
		{
			TArray<int32, TInlineAllocator<16>> Open;
			for (int32 T = 0; T < Sizes.Num(); ++T) if (Sizes[T].Flex == 0 && Sizes[T].Limit > Sizes[T].Base + .001f) Open.Add(T);
			if (!Open.Num()) break;
			const float Part = Free / Open.Num();
			for (const int32 T : Open) { const float Add = FMath::Min(Part, Sizes[T].Limit - Sizes[T].Base); Sizes[T].Base += Add; Free -= Add; }
		}
		if (Flexes > 0)
		{
			float One = 0;
			if (Known(Room))
			{
				TArray<bool> bHeld;
				bHeld.Init(false, Sizes.Num());
				for (bool bAgain = true; bAgain;)
				{
					bAgain = false;
					float Left = Room - Gaps, Parts = 0;
					for (int32 T = 0; T < Sizes.Num(); ++T) if (Sizes[T].Flex > 0 && !bHeld[T]) Parts += Sizes[T].Flex; else Left -= Sizes[T].Base;
					One = FMath::Max(0.f, Left) / FMath::Max(1.f, Parts);
					for (int32 T = 0; T < Sizes.Num(); ++T) if (Sizes[T].Flex > 0 && !bHeld[T] && Sizes[T].Base > One * Sizes[T].Flex) { bHeld[T] = true; bAgain = true; }
				}
			}
			else if (!bLeast)
			{
				for (const FTrackSize& S : Sizes) if (S.Flex > 0) One = FMath::Max(One, S.Base / FMath::Max(1.f, S.Flex));
				for (int32 C = 0; C < Cells.Num(); ++C)
				{
					const int32 From = bCols ? Cells[C].Col : Cells[C].Row, Span = bCols ? Cells[C].Cols : Cells[C].Rows;
					float Parts = 0, Fixed = (Span - 1) * Gap;
					for (int32 T = From; T < From + Span && T < Sizes.Num(); ++T) if (Sizes[T].Flex > 0) Parts += Sizes[T].Flex; else Fixed += Sizes[T].Base;
					if (Parts > 0) One = FMath::Max(One, (Wants[C] - Fixed) / FMath::Max(1.f, Parts));
				}
			}
			for (FTrackSize& S : Sizes) if (S.Flex > 0) S.Base = FMath::Max(S.Base, One * S.Flex);
		}
		if (bStretch && Known(Room))
		{
			int32 Autos = 0;
			for (const FTrackSize& S : Sizes) Autos += S.bAutoMax;
			if (const float Free = Room - Sum(); Autos && Free > 0) for (FTrackSize& S : Sizes) if (S.bAutoMax) S.Base += Free / Autos;
		}
		return Sizes;
	}

	float FLayout::Grid(FElement& E, float W, float H)
	{
		const FStyle& S = *E.Style;
		const float Left = E.Border[3] + E.Padding[3], Top = E.Border[0] + E.Padding[0];
		for (const FKid& K : E.Kids) if (K.Run == -2) { K.Box->FlowX = Left; K.Box->FlowY = Top; }
		TArray<FTrack> ColTracks, RowTracks;
		GridTracks(S.Columns, W, S.GapX, E.Kids.Num(), ColTracks);
		GridTracks(S.Rows, H, S.GapY, E.Kids.Num(), RowTracks);
		TArray<FCell> Cells;
		int32 Cols = ColTracks.Num(), Rows = 0;
		PlaceCells(E, Cells, Cols, Rows);
		while (ColTracks.Num() < Cols) ColTracks.Add(FTrack());
		while (RowTracks.Num() < Rows) RowTracks.Add(FTrack());
		const auto Stretched = [](EPlace P) { return P == EPlace::Normal || P == EPlace::Stretch; };
		const TArray<FTrackSize> X = SizeTracks(ColTracks, W, S.GapX, Stretched(S.JustifyContent), [&](int32 C, float& Least, float& Most, float& Auto)
		{
			KidWidths(E, Cells[C].Kid, Least, Most);
			Auto = Least;
			if (const FElement* B = Cells[C].Kid.Box)
			{
				// A width of its own that is no share is the least it takes. One that may shrink to nothing asks for nothing.
				const FStyle& Bs = *B->Style;
				const float Low = SizeOf(*B, Bs.MinWidth, Unknown, true);
				if (!Known(SizeOf(*B, Bs.Width, Unknown, true))) { if (Known(Low)) Auto = Low + Outside(*B, true); else if (Bs.Clips()) Auto = Frame(*B, true) + Outside(*B, true); }
			}
		}, Cells, true);
		TArray<float> ColAt, RowAt;
		const auto Starts = [](const TArray<FTrackSize>& T, float Gap, float From, float Extra, TArray<float>& Out) { float At = From; for (const FTrackSize& S_ : T) { Out.Add(At); At += S_.Base + Gap + Extra; } Out.Add(At); };
		const auto Total = [](const TArray<FTrackSize>& T, float Gap) { float V = FMath::Max(0, T.Num() - 1) * Gap; for (const FTrackSize& S_ : T) V += S_.Base; return V; };
		const auto Shift = [](EPlace P, float Free, int32 Num, float& Start, float& Extra) { Start = Extra = 0; if (P == EPlace::Center) Start = Free / 2; else if (P == EPlace::End) Start = Free; else if (P == EPlace::Between && Free > 0 && Num > 1) Extra = Free / (Num - 1); };
		float Start, Extra;
		Shift(S.JustifyContent, W - Total(X, S.GapX), X.Num(), Start, Extra);
		Starts(X, S.GapX, Start, Extra, ColAt);
		const auto WidthOf = [&](const FCell& C) { const int32 End = FMath::Min(C.Col + C.Cols, X.Num()) - 1; return ColAt[End] + X[End].Base - ColAt[C.Col]; };
		const auto Justify = [&](const FElement& B) { const EPlace P = B.Style->bJustifySelf ? B.Style->JustifySelf : S.JustifyItems; return P == EPlace::Normal ? IsPicture(B) || B.Style->Aspect > 0 ? EPlace::Start : EPlace::Stretch : P; };
		const auto Align = [&](const FElement& B) { const EPlace P = B.Style->bAlignSelf ? B.Style->AlignSelf : S.AlignItems; return P == EPlace::Normal ? IsPicture(B) ? EPlace::Start : EPlace::Stretch : P; };
		const auto FitOf = [&](const FCell& C, float High)
		{
			FElement& B = *C.Kid.Box;
			FFit Fit;
			Fit.W = WidthOf(C);
			Fit.H = High;
			Edges(B, Fit.W);
			if (Justify(B) == EPlace::Stretch && !B.Style->Margin[1].IsAuto() && !B.Style->Margin[3].IsAuto()) { if (!Known(SizeOf(B, B.Style->Width, Fit.W, true))) Fit.SetW = Limit(B, FMath::Max(0.f, Fit.W - Outside(B, true)), Fit.W, true); }
			else Fit.bShrink = true;
			return Fit;
		};
		const TArray<FTrackSize> Y = SizeTracks(RowTracks, H, S.GapY, Stretched(S.AlignContent), [&](int32 C, float& Least, float& Most, float& Auto)
		{
			const FCell& Cell = Cells[C];
			if (Cell.Kid.Run >= 0) Least = LayRun(E, E.Runs[Cell.Kid.Run], WidthOf(Cell), Unknown);
			else Least = Box(*Cell.Kid.Box, FitOf(Cell, Unknown), true).Y + Outside(*Cell.Kid.Box, false);
			Most = Auto = Least;
			if (const FElement* B = Cell.Kid.Box; B && !Known(SizeOf(*B, B->Style->Height, Unknown, false)))
			{
				const float Low = SizeOf(*B, B->Style->MinHeight, Unknown, false);
				if (Known(Low)) Auto = FMath::Min(Least, Low + Outside(*B, false)); else if (B->Style->Clips()) Auto = Frame(*B, false) + Outside(*B, false);
			}
		}, Cells, false);
		const float High = Total(Y, S.GapY);
		Shift(S.AlignContent, Known(H) ? H - High : 0, Y.Num(), Start, Extra);
		Starts(Y, S.GapY, Start, Extra, RowAt);
		for (const FCell& C : Cells)
		{
			const int32 End = FMath::Min(C.Row + C.Rows, Y.Num()) - 1;
			const float AreaW = WidthOf(C), AreaH = RowAt[End] + Y[End].Base - RowAt[C.Row];
			float Cx = Left + ColAt[C.Col], Cy = Top + RowAt[C.Row];
			if (C.Kid.Run >= 0) { FRun& R = E.Runs[C.Kid.Run]; LayRun(E, R, AreaW, Unknown); MoveRun(E, R, Cx, Cy); if (!Known(E.Baseline) && R.Lines.Num()) E.Baseline = Cy + R.Lines[0].Base; continue; }
			FElement& B = *C.Kid.Box;
			FFit Fit = FitOf(C, AreaH);
			const EPlace A = Align(B), J = Justify(B);
			const bool bAutoY = B.Style->Margin[0].IsAuto() || B.Style->Margin[2].IsAuto();
			if (A == EPlace::Stretch && !bAutoY && !Known(SizeOf(B, B.Style->Height, AreaH, false)) && B.Style->Aspect == 0) Fit.SetH = Limit(B, FMath::Max(0.f, AreaH - Outside(B, false)), AreaH, false);
			const FPoint Size = Box(B, Fit);
			const float FreeX = AreaW - Size.X - Outside(B, true), FreeY = AreaH - Size.Y - Outside(B, false);
			Cx += B.Margin[3];
			Cy += B.Margin[0];
			const bool bAutoL = B.Style->Margin[3].IsAuto(), bAutoR = B.Style->Margin[1].IsAuto();
			if (bAutoL || bAutoR) Cx += FreeX > 0 ? bAutoL && bAutoR ? FreeX / 2 : bAutoL ? FreeX : 0 : 0;
			else if (J == EPlace::Center) Cx += FreeX / 2;
			else if (J == EPlace::End) Cx += FreeX;
			if (bAutoY) Cy += FreeY > 0 ? B.Style->Margin[0].IsAuto() && B.Style->Margin[2].IsAuto() ? FreeY / 2 : B.Style->Margin[0].IsAuto() ? FreeY : 0 : 0;
			else if (A == EPlace::Center) Cy += FreeY / 2;
			else if (A == EPlace::End) Cy += FreeY;
			else if (A == EPlace::Baseline && Known(B.Baseline))
			{
				float Lowest = 0;
				for (const FCell& O : Cells) if (O.Row == C.Row && O.Kid.Box) { Box(*O.Kid.Box, FitOf(O, AreaH), true); if (Known(O.Kid.Box->Baseline)) Lowest = FMath::Max(Lowest, O.Kid.Box->Baseline + O.Kid.Box->Margin[0]); }
				Box(B, Fit);
				Cy += FMath::Max(0.f, Lowest - B.Baseline - B.Margin[0]);
			}
			Put(B, E, Cx, Cy, AreaW, AreaH);
			if (!Known(E.Baseline)) E.Baseline = Cy + (Known(B.Baseline) ? B.Baseline : B.H);
		}
		if (X.Num()) E.SpanW = Left - E.Border[3] + ColAt[X.Num() - 1] + X.Last().Base + E.Padding[1];
		return High;
	}

	// ---- tables ----
	void FLayout::TableRows(FElement& E, TArray<TArray<FElement*>>& Rows, TArray<FElement*>& RowBoxes)
	{
		TFunction<void(FElement&)> Look = [&](FElement& From)
		{
			if (From.bKids) Gather(From);
			for (const FKid& K : From.Kids)
			{
				if (!K.Box || K.Run == -2) continue;
				if (K.Box->Style->Display == EDisplay::TableRow)
				{
					if (K.Box->bKids) Gather(*K.Box);
					RowBoxes.Add(K.Box);
					TArray<FElement*>& Row = Rows.AddDefaulted_GetRef();
					for (const FKid& C : K.Box->Kids) if (C.Box && C.Run == -1) Row.Add(C.Box);
				}
				else if (K.Box->Style->Display == EDisplay::TableBody || K.Box->Style->Display == EDisplay::TableHead) Look(*K.Box);
			}
		};
		Look(E);
	}

	static int32 SpanOf(const FElement& Cell)
	{
		static const FStr* const ColSpan = FStr::Intern(TEXT("colspan"));
		const FStr* const V = Cell.Attr(ColSpan);
		return V ? FMath::Max(1, FCString::Atoi(*FString(V->View()))) : 1;
	}

	void FLayout::TableWidths(FElement& E, const TArray<TArray<FElement*>>& Rows, TArray<float>& Least, TArray<float>& Most, TArray<float>& Set, TArray<float>& Share)
	{
		int32 Cols = 0;
		for (const TArray<FElement*>& Row : Rows) { int32 N = 0; for (const FElement* C : Row) N += SpanOf(*C); Cols = FMath::Max(Cols, N); }
		Least.Init(0, Cols);
		Most.Init(0, Cols);
		Set.Init(-1, Cols);
		Share.Init(0, Cols);
		for (int32 Pass = 0; Pass < 2; ++Pass)
			for (const TArray<FElement*>& Row : Rows)
			{
				int32 At = 0;
				for (FElement* C : Row)
				{
					const int32 Span = SpanOf(*C);
					if ((Span == 1) == (Pass == 0))
					{
						float L, M;
						Edges(*C, Unknown);
						Widths(*C, L, M);
						if (Pass == 0)
						{
							if (C->Style->Width.HasShare()) Share[At] = FMath::Max(Share[At], C->Style->Width.Share);
							else if (C->Style->Width.IsSet())
							{
								// Where there is too little room it gives up its width as far as its content lets it.
								Set[At] = FMath::Max(Set[At], L);
								Widths(*C, L, M, true);
							}
							Least[At] = FMath::Max(Least[At], L);
							Most[At] = FMath::Max(Most[At], M);
						}
						else
						{
							float HasL = 0, HasM = 0;
							for (int32 I = At; I < At + Span && I < Cols; ++I) { HasL += Least[I]; HasM += Most[I]; }
							for (int32 I = At; I < At + Span && I < Cols; ++I) { if (L > HasL) Least[I] += (L - HasL) / Span; if (M > HasM) Most[I] += (M - HasM) / Span; }
						}
					}
					At += Span;
				}
			}
		for (int32 I = 0; I < Cols; ++I) { if (Set[I] >= 0) Most[I] = FMath::Max(Least[I], Set[I]); Most[I] = FMath::Max(Most[I], Least[I]); }
	}

	float FLayout::Table(FElement& E, float W, float H)
	{
		const float Left = E.Border[3] + E.Padding[3], Top = E.Border[0] + E.Padding[0], Spacing = E.Style->bCollapse ? 0 : 2;
		TArray<TArray<FElement*>> Rows;
		TArray<FElement*> RowBoxes;
		TableRows(E, Rows, RowBoxes);
		if (E.Style->bCollapse)
			for (int32 R = 0; R < Rows.Num(); ++R)
				for (FElement* C : Rows[R])
				{
					float Above = 0, Below = 0;
					if (R > 0) for (const FElement* O : Rows[R - 1]) Above = FMath::Max(Above, O->Style->Border[2]);
					if (R + 1 < Rows.Num()) for (const FElement* O : Rows[R + 1]) Below = FMath::Max(Below, O->Style->Border[0]);
					C->SharedTop = FMath::Max(C->Style->Border[0], Above) / 2;
					C->SharedEnd = FMath::Max(C->Style->Border[2], Below) / 2;
				}
		TArray<float> Least, Most, Set, Share;
		TableWidths(E, Rows, Least, Most, Set, Share);
		const int32 Cols = Least.Num();
		const float Room = W - (Cols + 1) * Spacing;
		TArray<float> Widths_ = Least;
		// Shares first, then the columns with a width, then what is left by how much each one wants.
		float Used = 0;
		for (const float V : Widths_) Used += V;
		const auto Give = [&](TFunctionRef<bool(int32)> Takes, TFunctionRef<float(int32)> Want)
		{
			float Free = Room - Used, Wants = 0;
			if (Free <= 0) return;
			for (int32 I = 0; I < Cols; ++I) if (Takes(I)) Wants += FMath::Max(0.f, Want(I) - Widths_[I]);
			if (Wants <= 0) return;
			const float Part = FMath::Min(1.f, Free / Wants);
			for (int32 I = 0; I < Cols; ++I) if (Takes(I)) { const float Add = FMath::Max(0.f, Want(I) - Widths_[I]) * Part; Widths_[I] += Add; Used += Add; }
		};
		Give([&](int32 I) { return Share[I] > 0; }, [&](int32 I) { return Share[I] * W; });
		Give([&](int32 I) { return Set[I] >= 0; }, [&](int32 I) { return Set[I]; });
		Give([&](int32 I) { return Set[I] < 0 && Share[I] == 0; }, [&](int32 I) { return Most[I]; });
		if (Used < Room && Cols)
		{
			float Sum = 0;
			bool bAuto = false;
			for (int32 I = 0; I < Cols; ++I) bAuto |= Set[I] < 0 && Share[I] == 0;
			for (int32 I = 0; I < Cols; ++I) if (!bAuto || Set[I] < 0 && Share[I] == 0) Sum += FMath::Max(1.f, Most[I]);
			const float Free = Room - Used;
			for (int32 I = 0; I < Cols; ++I) if (!bAuto || Set[I] < 0 && Share[I] == 0) Widths_[I] += Free * FMath::Max(1.f, Most[I]) / Sum;
		}
		E.Lines.Reset();
		float Y = Spacing;
		TSet<FElement*> Groups;
		for (int32 R = 0; R < Rows.Num(); ++R)
		{
			FElement& Row = *RowBoxes[R];
			float High = 0, Above = 0;
			const float RowSet = SizeOf(Row, Row.Style->Height, H, false);
			for (int32 Pass = 0; Pass < 2; ++Pass)
			{
				int32 At = 0;
				float X = Spacing;
				for (FElement* C : Rows[R])
				{
					const int32 Span = SpanOf(*C);
					float Wide = (Span - 1) * Spacing;
					for (int32 I = At; I < At + Span && I < Cols; ++I) Wide += Widths_[I];
					FFit Fit;
					Fit.W = Wide;
					Fit.SetW = Wide;
					Edges(*C, W);
					const float CellSet = SizeOf(*C, C->Style->Height, Unknown, false);
					if (Pass == 0) { const FPoint Size = Box(*C, Fit, true); High = FMath::Max(High, Known(CellSet) ? FMath::Max(CellSet, Size.Y) : Size.Y); }
					else
					{
						// The cell is as high as its row, and what it holds stands where it is told to.
						if (C->Kids.ContainsByPredicate([](const FKid& K) { return K.Box && K.Run == -1 && K.Box->Style->Height.HasShare(); }) || C->Runs.ContainsByPredicate([](const FRun& R) { return R.Pieces.ContainsByPredicate([](const FPiece& P) { return P.Kind == FPiece::Atom && P.Of->Style->Height.HasShare(); }); })) Fit.SetH = High;
						const float Own = Box(*C, Fit).Y, Shift = C->Style->Vertical == 1 ? (High - Own) / 2 : C->Style->Vertical == 2 ? High - Own : 0;
						if (Shift > 0) Lower(*C, Shift);
						C->H = High;
						C->bLast = false;
						PlaceAll(*C);
						Put(*C, Row, X, 0, W, H);
					}
					X += Wide + Spacing;
					At += Span;
				}
				if (Pass == 0 && Known(RowSet)) High = FMath::Max(High, RowSet);
			}
			Edges(Row, W);
			Row.W = W;
			Row.H = High;
			Row.bLast = false;
			FElement* const Group = Row.Parent && Row.Parent != &E ? Row.Parent : nullptr;
			Row.X = Left;
			Row.Y = Top + Y;
			Row.Holder = &E;
			if (Group)
			{
				if (!Groups.Contains(Group)) { Group->X = Left; Group->Y = Top + Y; Group->W = W; Group->Holder = &E; Groups.Add(Group); }
				Group->H = Top + Y + High - Group->Y;
				Row.X -= Group->X;
				Row.Y -= Group->Y;
				Row.Holder = Group;
			}
			PlaceAll(Row);
			if (!Known(E.Baseline)) for (const FElement* C : Rows[R]) if (Known(C->Baseline)) { E.Baseline = Top + Y + C->Baseline; break; }
			Y += High + Spacing;
		}
		for (FElement* G : Groups) PlaceAll(*G);
		for (FNode* N = E.First; N; N = N->Next)
			if (FElement* G = N->Element(); G && G->Shows() && G->Style->Display == EDisplay::TableBody && !Groups.Contains(G)) { G->X = Left; G->Y = Top + Y; G->W = W; G->H = 0; G->Holder = &E; }
		E.SpanW = FMath::Max(0.f, Used) + E.Padding[1] + E.Padding[3];
		if (!Rows.Num()) return 0;
		float Rim = 0;
		if (E.Style->bCollapse) for (const FElement* C : Rows.Last()) Rim = FMath::Max(Rim, C->SharedEnd); // half of the last line lies outside of the cells
		return Y + Rim;
	}

	// ---- columns of a page ----
	float FLayout::Paper(FElement& E, float W, float H)
	{
		const FStyle& S = *E.Style;
		const float Gap = S.GapX, Left = E.Border[3] + E.Padding[3], Top = E.Border[0] + E.Padding[0];
		int32 Num = S.PaperWidth > 0 ? FMath::Max(1, FMath::FloorToInt((W + Gap) / (S.PaperWidth + Gap))) : S.PaperColumns;
		if (S.PaperColumns > 0) Num = FMath::Min(Num, S.PaperColumns);
		const float Wide = (W - (Num - 1) * Gap) / Num;
		const float Whole = Flow(E, Wide, H);
		struct FPart { FElement* Box; FRun* Run; float Y, H; };
		TArray<FPart> Parts;
		for (const FKid& K : E.Kids) if (K.Run >= 0) Parts.Add({nullptr, &E.Runs[K.Run], E.Runs[K.Run].Y, E.Runs[K.Run].H}); else if (K.Run == -1) Parts.Add({K.Box, nullptr, K.Box->Y, K.Box->H});
		// Answers what the columns lack until one more piece fits into one of them, or 0 when all pieces have found room.
		const auto Lacks = [&](float High, bool bPlace)
		{
			int32 Col = 0;
			float From = Parts.Num() ? Parts[0].Y : 0, Least = MAX_flt;
			for (const FPart& P : Parts)
			{
				const float Over = P.Y + P.H - From - High;
				if (Over > .01f && P.Y > From) { Least = FMath::Min(Least, Over); ++Col; From = P.Y; }
				if (Col >= Num) return Least;
				if (!bPlace) continue;
				if (P.Box) { P.Box->X += Col * (Wide + Gap); P.Box->Y = Top + P.Y - From; }
				else MoveRun(E, *P.Run, Left + Col * (Wide + Gap), Top + P.Y - From);
			}
			return 0.f;
		};
		// An equal share for each column, and more where that is not enough.
		float High = Whole / Num;
		for (const FPart& P : Parts) High = FMath::Max(High, P.H);
		for (float More = 1; More > 0;) High += More = Lacks(High, false);
		Lacks(High, true);
		return High;
	}

	// ---- boxes outside the flow ----
	void FLayout::PlaceAll(FElement& E)
	{
		for (int32 At = 0; At < E.Loose.Num(); ++At) if (E.Loose[At]->Shows()) PlaceLoose(*E.Loose[At], E); // the list can grow while it is worked off
	}

	void FLayout::PlaceLoose(FElement& C, FElement& E)
	{
		const FStyle& S = *C.Style;
		const float Wide = E.ViewWidth(), High = E.ViewHeight();
		Edges(C, Wide);
		const auto At = [&](int32 Side, float Around) { return S.Inset[Side].IsSet() ? S.Inset[Side].Get(Around) : Unknown; };
		const float T = At(0, High), R = At(1, Wide), B = At(2, High), L = At(3, Wide);
		FFit Fit;
		Fit.W = Wide;
		Fit.H = High;
		// Where it would stand in the flow, seen from here.
		float FlowX = C.FlowX, FlowY = C.FlowY;
		FElement* From = C.Parent;
		while (From && From->Style && (From->Style->Display == EDisplay::Contents || From->Style->Display == EDisplay::Inline)) From = From->Parent;
		FElement* const Own = From;
		if (E.Style->Display == EDisplay::Inline) { FlowX -= E.X; FlowY -= E.Y; }
		else for (; From && From != &E; From = From->Holder) { FlowX += From->X; FlowY += From->Y; }
		FlowX -= E.Border[3];
		FlowY -= E.Border[0];
		const bool bW = Known(SizeOf(C, S.Width, Wide, true)), bH = Known(SizeOf(C, S.Height, High, false));
		if (!bW)
		{
			if (Known(L) && Known(R) && !(IsPicture(C) && ShapeOf(C) > 0)) Fit.SetW = Limit(C, FMath::Max(0.f, Wide - L - R - Outside(C, true)), Wide, true);
			else { Fit.bShrink = true; Fit.W = FMath::Max(0.f, Wide - (Known(L) ? L : Known(R) ? R : FMath::Max(0.f, FlowX))); }
		}
		if (!bH && Known(T) && Known(B) && S.Aspect == 0) Fit.SetH = Limit(C, FMath::Max(0.f, High - T - B - Outside(C, false)), High, false);
		FPoint Size = Box(C, Fit);
		Edges(C, Wide);
		float X, Y;
		const bool bAutoX = S.Margin[3].IsAuto() && S.Margin[1].IsAuto(), bAutoY = S.Margin[0].IsAuto() && S.Margin[2].IsAuto();
		if (Known(L) && Known(R) && bAutoX) X = L + FMath::Max(0.f, (Wide - L - R - Size.X) / 2);
		else if (Known(L)) X = L + C.Margin[3];
		else if (Known(R)) X = Wide - R - Size.X - C.Margin[1];
		else
		{
			X = FlowX + C.Margin[3];
			if (Own && IsFlex(*Own->Style))
			{
				const EPlace P = Own->Style->bColumn ? S.bAlignSelf ? S.AlignSelf : Own->Style->AlignItems : Own->Style->JustifyContent;
				const float Free = Own->InnerWidth() - Size.X - Outside(C, true);
				X += P == EPlace::Center ? Free / 2 : P == EPlace::End ? Free : 0;
			}
			else if (Own && IsGrid(*Own->Style)) { const EPlace P = S.bJustifySelf ? S.JustifySelf : Own->Style->JustifyItems; const float Free = Own->InnerWidth() - Size.X - Outside(C, true); X += P == EPlace::Center ? Free / 2 : P == EPlace::End ? Free : 0; }
		}
		if (Known(T) && Known(B) && bAutoY) Y = T + FMath::Max(0.f, (High - T - B - Size.Y) / 2);
		else if (Known(T)) Y = T + C.Margin[0];
		else if (Known(B)) Y = High - B - Size.Y - C.Margin[2];
		else
		{
			Y = FlowY + C.Margin[0];
			if (Own && IsFlex(*Own->Style))
			{
				const EPlace P = Own->Style->bColumn ? Own->Style->JustifyContent : S.bAlignSelf ? S.AlignSelf : Own->Style->AlignItems;
				const float Free = Own->InnerHeight() - Size.Y - Outside(C, false);
				Y += P == EPlace::Center ? Free / 2 : P == EPlace::End ? Free : 0;
			}
			else if (Own && IsGrid(*Own->Style)) { const EPlace P = S.bAlignSelf ? S.AlignSelf : Own->Style->AlignItems; const float Free = Own->InnerHeight() - Size.Y - Outside(C, false); Y += P == EPlace::Center ? Free / 2 : P == EPlace::End ? Free : 0; }
		}
		C.Holder = &E;
		C.X = Unit(E.Border[3] + X);
		C.Y = Unit(E.Border[0] + Y);
		if (E.Style->Scrolls()) { E.SpanW = FMath::Max(E.SpanW, X + Size.X); E.SpanH = FMath::Max(E.SpanH, Y + Size.Y); }
	}

	void FLayout::Run(FElement& InRoot, float Width, float Height)
	{
		Root = &InRoot;
		FFit Fit;
		Fit.W = Width;
		Fit.H = Height;
		Fit.SetW = Width;
		Fit.SetH = Height;
		Box(InRoot, Fit);
		InRoot.X = InRoot.Y = 0;
	}
}
