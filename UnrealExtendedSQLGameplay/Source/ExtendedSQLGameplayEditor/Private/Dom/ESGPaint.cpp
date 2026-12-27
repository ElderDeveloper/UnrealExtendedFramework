// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGPainter.h"

namespace ESG::Page
{
	namespace
	{
		FStr* Keep(const TCHAR* Text)
		{
			FStr* const Atom = FStr::Intern(Text);
			Atom->AddRef();
			return Atom;
		}
		struct FDrawNames
		{
			FStr *Svg = Keep(TEXT("svg")), *G = Keep(TEXT("g")), *Path = Keep(TEXT("path")), *Circle = Keep(TEXT("circle")), *Ellipse = Keep(TEXT("ellipse")), *Rect = Keep(TEXT("rect")), *Line = Keep(TEXT("line")), *Polyline = Keep(TEXT("polyline")),
				*Polygon = Keep(TEXT("polygon")), *Text = Keep(TEXT("text")), *Defs = Keep(TEXT("defs")), *LinearGradient = Keep(TEXT("linearGradient")), *Pattern = Keep(TEXT("pattern")), *Stop = Keep(TEXT("stop")), *Title = Keep(TEXT("title")),
				*D = Keep(TEXT("d")), *Cx = Keep(TEXT("cx")), *Cy = Keep(TEXT("cy")), *R = Keep(TEXT("r")), *Rx = Keep(TEXT("rx")), *Ry = Keep(TEXT("ry")), *X = Keep(TEXT("x")), *Y = Keep(TEXT("y")), *W = Keep(TEXT("width")), *H = Keep(TEXT("height")),
				*X1 = Keep(TEXT("x1")), *Y1 = Keep(TEXT("y1")), *X2 = Keep(TEXT("x2")), *Y2 = Keep(TEXT("y2")), *Points = Keep(TEXT("points")), *Transform = Keep(TEXT("transform")), *ViewBox = Keep(TEXT("viewBox")), *Aspect = Keep(TEXT("preserveAspectRatio")),
				*Offset = Keep(TEXT("offset")), *GradientUnits = Keep(TEXT("gradientUnits")), *EvenOdd = Keep(TEXT("fill-rule")), *Type = Keep(TEXT("type")), *Placeholder = Keep(TEXT("placeholder")), *Area = Keep(TEXT("textarea")), *PathLength = Keep(TEXT("pathLength")), *Foreign = Keep(TEXT("foreignObject")), *Image = Keep(TEXT("img")), *Source = Keep(TEXT("src"));
		};
		const FDrawNames& N()
		{
			static const FDrawNames Names;
			return Names;
		}

		float NumberOf(const FElement& E, const FStr* Name, float Else = 0, float Whole = 1)
		{
			const FStr* const V = E.Attr(Name);
			if (!V) return Else;
			const float Out = FCString::Atof(V->Text);
			return V->View().EndsWith(TEXT("%")) ? Out / 100 * Whole : Out;
		}

		TArray<float> NumbersOf(FStringView S)
		{
			TArray<float> Out;
			for (int32 At = 0; At < S.Len();)
			{
				if (!FChar::IsDigit(S[At]) && S[At] != '-' && S[At] != '.' && S[At] != '+') { ++At; continue; }
				int32 End = At + 1;
				while (End < S.Len() && (FChar::IsDigit(S[End]) || S[End] == '.' || S[End] == 'e')) ++End;
				Out.Add(FCString::Atof(*FString(S.Mid(At, End - At))));
				At = End;
			}
			return Out;
		}

		FMatrix2 MatrixOf(const FElement& E)
		{
			FMatrix2 M;
			const FStr* const V = E.Attr(N().Transform);
			if (!V) return M;
			const FStringView S = V->View();
			for (int32 At = 0; At < S.Len();)
			{
				int32 Open = At;
				while (Open < S.Len() && S[Open] != '(') ++Open;
				int32 End = Open;
				while (End < S.Len() && S[End] != ')') ++End;
				if (Open >= S.Len()) break;
				const FStringView Name = S.Mid(At, Open - At).TrimStartAndEnd();
				const TArray<float> A = NumbersOf(S.Mid(Open + 1, End - Open - 1));
				FMatrix2 One;
				if (Name == TEXT("translate") && A.Num()) One = FMatrix2(FVector2f(A[0], A.Num() > 1 ? A[1] : 0));
				else if (Name == TEXT("scale") && A.Num()) One = FMatrix2(FScale2f(A[0], A.Num() > 1 ? A[1] : A[0]));
				else if (Name == TEXT("rotate") && A.Num())
				{
					const FVector2f C = A.Num() > 2 ? FVector2f(A[1], A[2]) : FVector2f::ZeroVector;
					One = FMatrix2(-C).Concatenate(FMatrix2(FQuat2f(FMath::DegreesToRadians(A[0])))).Concatenate(FMatrix2(C));
				}
				M = One.Concatenate(M);
				At = End + 1;
				while (At < S.Len() && (FChar::IsWhitespace(S[At]) || S[At] == ',')) ++At;
			}
			return M;
		}

		FBox2f Meet(const FBox2f& A, const FBox2f& B)
		{
			FBox2f R(FVector2f::Max(A.Min, B.Min), FVector2f::Min(A.Max, B.Max));
			R.bIsValid = R.Max.X > R.Min.X && R.Max.Y > R.Min.Y;
			return R;
		}

		FBox2f ScreenBox(const FMatrix2& T, const FBox2f& R)
		{
			FBox2f B(ForceInit);
			for (const FVector2f P : {R.Min, R.Max, FVector2f(R.Min.X, R.Max.Y), FVector2f(R.Max.X, R.Min.Y)}) B += T.TransformPoint(P);
			return B;
		}
	}

	// ---- the walk ----
	bool FPainter::IsContext(const FElement& E)
	{
		const FStyle& S = *E.Style;
		if (S.Opacity < 1 || S.Moves.Num() || S.Filters.Num() || S.Clip || S.Position == EPosition::Fixed || S.Position == EPosition::Sticky) return true;
		if (!S.bZ) return false;
		const EDisplay D = E.Parent && E.Parent->Style ? E.Parent->Style->Display : EDisplay::Block;
		return S.Position != EPosition::Static || D == EDisplay::Flex || D == EDisplay::InlineFlex || D == EDisplay::Grid || D == EDisplay::InlineGrid;
	}

	void FPainter::Number(FElement& E, int32& Next)
	{
		E.Order = Next++;
		if (E.Before) E.Before->Order = Next++;
		if (!E.bSvg) for (FNode* K = E.First; K; K = K->Next) if (FElement* C = K->Element()) if (C->Shows()) Number(*C, Next);
		if (E.After) E.After->Order = Next++;
	}

	FPainter::FNow FPainter::Enter(const FElement& E, const FNow& Around) const
	{
		FNow Now = Around;
		const FStyle& S = *E.Style;
		const FMatrix2 Place(FVector2f(E.X, E.Y) + FPage::StickyShift(E));
		Now.T = S.Moves.Num() ? FPage::MovesOf(E).Concatenate(Place).Concatenate(Around.T) : Place.Concatenate(Around.T);
		Now.Alpha *= S.Opacity;
		for (const FFilter& F : S.Filters) if (F.Kind == FFilter::Drop) Now.Drops.Add(F.Shadow); else Now.Colours.Add(F);
		return Now;
	}

	void FPainter::Load(const FNow& Now)
	{
		Canvas->T = Now.T;
		Canvas->Alpha = Now.Alpha;
		Canvas->Colours = Now.Colours;
		Canvas->Clip = Now.Clip;
		Canvas->RoundBox = Now.RoundBox;
		FMemory::Memcpy(Canvas->Round, Now.Round, sizeof(Now.Round));
	}

	bool FPainter::Touches(const FNow& Now, const FBox2f& R) const
	{
		if (!Now.Clip.IsInside(Probe)) return false;
		// The pointer covers the whole pixel at its place.
		const FMatrix2 Back = Now.T.Inverse();
		const float Pixel = 1 / FMath::Max(.01f, Page.Scale);
		const FVector2f P = Back.TransformPoint(Probe), Q = Back.TransformPoint(Probe + FVector2f(Pixel, Pixel));
		return FMath::Max(P.X, Q.X) > R.Min.X && FMath::Max(P.Y, Q.Y) > R.Min.Y && FMath::Min(P.X, Q.X) < R.Max.X && FMath::Min(P.Y, Q.Y) < R.Max.Y;
	}

	void FPainter::FLayers::Add(FLayered&& L)
	{
		Heap.HeapPush({L.Z, L.Order, List.Num()}, [](const FPlace& A, const FPlace& B) { return A.Z != B.Z ? A.Z < B.Z : A.Order < B.Order; });
		List.Add(MoveTemp(L));
	}

	bool FPainter::FLayers::Take(FLayered& Out)
	{
		if (!Heap.Num()) return false;
		FPlace First;
		Heap.HeapPop(First, [](const FPlace& A, const FPlace& B) { return A.Z != B.Z ? A.Z < B.Z : A.Order < B.Order; }, EAllowShrinking::No);
		Out = MoveTemp(List[First.At]);
		return true;
	}

	bool FPainter::Near(const FElement& E, const FNow& Now) const
	{
		return E.bFar || Waiting.Contains(&E) || (Canvas ? Meet(ScreenBox(Now.T, E.Reach), Now.Clip).bIsValid : Touches(Now, E.Reach));
	}

	void FPainter::Measure()
	{
		if (!Page.bReach) return;
		Page.bReach = false;
		int32 Next = 0;
		Number(*Page.Html, Next);
		Reach(*Page.Html);
	}

	void FPainter::Reach(FElement& E)
	{
		const FStyle& S = *E.Style;
		const bool bCuts = S.Clips() && S.Display != EDisplay::Inline;
		FBox2f R(FVector2f::ZeroVector, FVector2f(E.W, E.H));
		bool bFar = false;
		const auto Take = [&](FElement& C, const FVector2f& From)
		{
			Reach(C);
			const FMatrix2 Place(FVector2f(C.X, C.Y) + From);
			if (C.bFar) bFar = true; else if (!bCuts) R += ScreenBox(C.Style->Moves.Num() ? FPage::MovesOf(C).Concatenate(Place) : Place, C.Reach);
		};
		const auto TakeLoose = [&](const FElement& Holder, const FVector2f& From)
		{
			for (FElement* L : Holder.Loose)
			{
				if (!L->Shows()) continue;
				Take(*L, From);
				// It is drawn with the layers of an element between the two, which does not know how far it stands out.
				for (FElement* U = L->Parent; U && U != &Holder; U = U->Parent) U->bFar = true;
			}
		};
		if (E.bSvg) bFar = !bCuts;
		else if (E.Tag != N().Image && !E.IsField())
		{
			for (const FKid& K : E.Kids)
				if (K.Run == -1) { if (K.Box->Shows()) Take(*K.Box, FVector2f::ZeroVector); }
				else if (K.Run >= 0)
					for (const FPiece& P : E.Runs[K.Run].Pieces)
					{
						const FRun& Run = E.Runs[K.Run];
						if (P.Kind == FPiece::Atom) { if (P.Of->Shows()) Take(*P.Of, FVector2f::ZeroVector); continue; }
						if (!bCuts) R += FBox2f(FVector2f(Run.X + P.X - P.H, Run.Y + P.Y - P.H * 1.5f), FVector2f(Run.X + P.X + P.W + P.H, Run.Y + P.Y + P.H * 1.5f));
						if (P.Kind == FPiece::Span) TakeLoose(*P.Of, FVector2f(P.Of->X, P.Of->Y));
					}
			TakeLoose(E, FVector2f::ZeroVector);
		}
		float Rim = 2 + (S.OutlineEdge != EEdge::None ? FMath::Max(0.f, S.Outline + S.OutlineOffset) : 0);
		for (const FShadow& Sh : S.Shadows) if (!Sh.bInset) Rim = FMath::Max(Rim, FMath::Max(FMath::Abs(Sh.X), FMath::Abs(Sh.Y)) + Sh.Blur * 1.5f + FMath::Max(0.f, Sh.Spread) + 2);
		for (const FShadow& Sh : S.TextShadow) Rim = FMath::Max(Rim, FMath::Max(FMath::Abs(Sh.X), FMath::Abs(Sh.Y)) + Sh.Blur * 1.5f + 2);
		for (const FFilter& F : S.Filters) if (F.Kind == FFilter::Drop) Rim += FMath::Max(FMath::Abs(F.Shadow.X), FMath::Abs(F.Shadow.Y)) + F.Shadow.Blur * 2;
		E.Reach = FBox2f(R.Min - FVector2f(Rim, Rim), R.Max + FVector2f(Rim, Rim));
		E.bFar = bFar && !bCuts || S.Position == EPosition::Sticky || S.Position == EPosition::Fixed;
	}

	void FPainter::Context(FElement& E, const FNow& Now)
	{
		FLayers Own;
		if (TArray<FLayered>* Known = Waiting.Find(&E)) { for (FLayered& L : *Known) Own.Add(MoveTemp(L)); Waiting.Remove(&E); }
		TGuardValue<FLayers*> Guard(Layers, &Own);
		Flow(E, Now);
		// What stands out of the flow. Those without a layer of their own can bring more.
		for (FLayered L; Own.Take(L);)
		{
			const FNow Inner = Enter(*L.E, L.Around);
			if (!Near(*L.E, Inner)) continue;
			if (Canvas && (Inner.Alpha <= 0 || !Inner.Clip.bIsValid)) continue;
			if (IsContext(*L.E)) Context(*L.E, Inner); else Flow(*L.E, Inner);
		}
	}

	void FPainter::Layer(FElement& L, const FElement& Holder, const FNow& Around)
	{
		FLayered Made = {&L, Around, L.Style->bZ ? L.Style->Z : 0, L.Order};
		// Its place counts from the holder, but its layer from the nearest element around it that keeps its layers together.
		const FElement* Of = nullptr;
		for (const FElement* U = L.Parent; U && U != &Holder; U = U->Parent)
		{
			if (!U->Style) continue;
			Made.Around.Alpha *= U->Style->Opacity;
			if (!Of && IsContext(*U)) Of = U;
		}
		if (Of) Waiting.FindOrAdd(Of).Add(MoveTemp(Made)); else Layers->Add(MoveTemp(Made));
	}

	void FPainter::Child(FElement& E, const FNow& Around)
	{
		if (!E.Shows()) return;
		const FNow Inner = Enter(E, Around);
		if (!Near(E, Inner)) return;
		if (IsLayered(E)) Layers->Add({&E, Around, E.Style->bZ ? E.Style->Z : 0, E.Order}); else Flow(E, Inner);
	}

	void FPainter::Flow(FElement& E, const FNow& Now)
	{
		// Nothing of it is to be seen: a box that cuts off what is inside can be left out with all of it.
		if (Canvas && E.Style->Clips() && E.Style->Display != EDisplay::Inline && !Meet(ScreenBox(Now.T, FBox2f(FVector2f(-40, -40), FVector2f(E.W + 40, E.H + 40))), Now.Clip).bIsValid) return;
		Frame(E, Now);
		Content(E, Now);
		Bars(E, Now);
		const FStyle& S = *E.Style;
		if (Canvas && !S.bHidden && S.Outline > 0 && S.OutlineEdge != EEdge::None && S.OutlineInk.A > 0)
		{
			Load(Now);
			float Rad[4];
			Radii(E, Rad);
			const float Out = S.OutlineOffset + S.Outline, W[4] = {S.Outline, S.Outline, S.Outline, S.Outline};
			for (float& V : Rad) V = V > 0 ? V + Out : 0;
			const FInk C[4] = {S.OutlineInk, S.OutlineInk, S.OutlineInk, S.OutlineInk};
			const EEdge K[4] = {S.OutlineEdge, S.OutlineEdge, S.OutlineEdge, S.OutlineEdge};
			Canvas->Border(FBox2f(FVector2f(-Out, -Out), FVector2f(E.W + Out, E.H + Out)), Rad, W, C, K);
		}
	}

	void FPainter::Radii(const FElement& E, float (&Out)[4])
	{
		const float Side = FMath::Min(E.W, E.H);
		for (int32 I = 0; I < 4; ++I) Out[I] = E.Style->Radius[I].Get(Side);
	}

	void FPainter::Frame(FElement& E, const FNow& Now)
	{
		const FStyle& S = *E.Style;
		if (S.bHidden || S.Clip == 1) return;
		const FBox2f R(FVector2f::ZeroVector, FVector2f(E.W, E.H));
		if (!Canvas)
		{
			if (!S.bNoPointer && Touches(Now, R)) Hit = E.Pseudo == EPseudo::None ? &E : E.Parent;
			return;
		}
		Load(Now);
		float Rad[4];
		Radii(E, Rad);
		if (S.Clip == 2)
		{
			// A cut-out paper: its shape takes the place of the box.
			TArray<FVector2f> P;
			for (const auto& Q : S.ClipPoints) P.Add(FVector2f(Q.Key.Get(E.W), Q.Value.Get(E.H)));
			if (S.Back.A > 0)
			{
				FOutline O;
				O.Lines.Add({P, true});
				O.Turn(Now.T);
				Canvas->Area(O, false, [&](FVector2f) { return S.Back; });
			}
			return;
		}
		const bool bSolid = S.Back.A >= 1 || S.Layers.Num() && S.Layers.Last().Gradient->Stops.Num() && S.Layers.Last().Gradient->Stops[0].Ink.A >= 1;
		for (int32 I = S.Shadows.Num() - 1; I >= 0; --I) if (!S.Shadows[I].bInset) Canvas->Shadow(R, Rad, S.Shadows[I], !bSolid);
		Canvas->Box(R, Rad, S.Back);
		if (S.Layers.Num())
		{
			const FBox2f Of(FVector2f(E.Border[3], E.Border[0]), FVector2f(E.W - E.Border[1], E.H - E.Border[2]));
			const FVector2f Size = Of.Max - Of.Min;
			for (int32 I = S.Layers.Num() - 1; I >= 0; --I)
			{
				const FLayer& L = S.Layers[I];
				if (L.W.IsSet() || L.H.IsSet())
				{
					const FVector2f Tile(L.W.IsSet() ? L.W.Get(Size.X) : Size.X, L.H.IsSet() ? L.H.Get(Size.Y) : Size.Y);
					Canvas->Tiles(R, Rad, *L.Gradient, Of.Min + FVector2f(L.X.Get(Size.X - Tile.X), L.Y.Get(Size.Y - Tile.Y)), Tile);
				}
				else Canvas->Gradient(R, Rad, *L.Gradient, Of);
			}
		}
		for (int32 I = S.Shadows.Num() - 1; I >= 0; --I) if (S.Shadows[I].bInset) Canvas->Shadow(FBox2f(FVector2f(E.Border[3], E.Border[0]), FVector2f(E.W - E.Border[1], E.H - E.Border[2])), Rad, S.Shadows[I], false);
		if (S.Border[0] + S.Border[1] + S.Border[2] + S.Border[3] > 0)
		{
			FInk C[4];
			for (int32 I = 0; I < 4; ++I) C[I] = S.bEdgeInk[I] ? S.EdgeInk[I] : S.Ink;
			if (E.SharedTop >= 0)
			{
				// A line between cells lies half in each of them.
				const FBox2f B(FVector2f(0, -E.SharedTop), FVector2f(E.W, E.H + E.SharedEnd));
				const float W[4] = {S.Border[0], S.Border[1], S.Border[2], S.Border[3]};
				Canvas->Border(FBox2f(FVector2f(0, S.Border[0] > 0 ? B.Min.Y : 0), FVector2f(E.W, S.Border[2] > 0 ? B.Max.Y : E.H)), Rad, W, C, S.Edge);
			}
			else Canvas->Border(R, Rad, S.Border, C, S.Edge);
		}
	}

	void FPainter::Content(FElement& E, const FNow& Now)
	{
		const FStyle& S = *E.Style;
		if (S.Clip == 1) return;
		FNow Inner = Now;
		if (S.Clips() && E.Style->Display != EDisplay::Inline)
		{
			const FBox2f Pad(FVector2f(E.Border[3], E.Border[0]), FVector2f(E.W - E.Border[1] - E.BarX, E.H - E.Border[2] - E.BarY));
			Inner.Clip = Meet(Now.Clip, ScreenBox(Now.T, Pad));
			if (!Inner.Clip.bIsValid) return;
			float Rad[4];
			Radii(E, Rad);
			if (Canvas && (Rad[0] > 0 || Rad[1] > 0 || Rad[2] > 0 || Rad[3] > 0))
			{
				const FBox2f B = ScreenBox(Now.T, Pad);
				Canvas->T = Now.T;
				const float Z = Canvas->Zoom();
				Inner.RoundBox = FBox2f(FVector2f(FMath::RoundToFloat(B.Min.X), FMath::RoundToFloat(B.Min.Y)), FVector2f(FMath::RoundToFloat(B.Max.X), FMath::RoundToFloat(B.Max.Y)));
				for (int32 I = 0; I < 4; ++I) Inner.Round[I] = FMath::Max(0.f, Rad[I] - FMath::Max(E.Border[I == 0 || I == 1 ? 0 : 2], E.Border[I == 0 || I == 3 ? 3 : 1])) * Z;
			}
			if (E.ScrollX != 0 || E.ScrollY != 0) Inner.T = FMatrix2(FVector2f(-E.ScrollX, -E.ScrollY)).Concatenate(Now.T);
		}
		if (E.bSvg) { Drawing(E, Inner); return; }
		if (E.Tag == N().Image) { Asset(E, Inner); return; }
		if (E.IsField()) { Field(E, Inner); return; }
		for (const FKid& K : E.Kids)
			if (K.Run >= 0) Run(E, E.Runs[K.Run], Inner);
			else if (K.Run == -1) Child(*K.Box, Inner);
		for (FElement* L : E.Loose) if (L->Shows()) Layer(*L, E, Inner);
	}

	void FPainter::Run(FElement& E, const FRun& R, const FNow& Now)
	{
		if (Canvas && !R.Lines.Num()) return;
		// Lines outside of what is to be seen are left out.
		const FBox2f See = Canvas ? FBox2f(Now.T.Inverse().TransformPoint(Now.Clip.Min), Now.T.Inverse().TransformPoint(Now.Clip.Max)) : FBox2f(ForceInit);
		const bool bLoose = R.Pieces.ContainsByPredicate([](const FPiece& P) { return P.Kind == FPiece::Span && P.Of->Loose.Num(); });
		for (const FLine& Line : R.Lines)
		{
			if (Canvas && Now.T.GetMatrix().IsIdentity() && !bLoose && (R.Y + Line.Y > See.Max.Y + 30 || R.Y + Line.Y + Line.H < See.Min.Y - 30)) continue;
			for (int32 I = Line.First; I < Line.First + Line.Num; ++I)
			{
				const FPiece& P = R.Pieces[I];
				const FStyle& S = *P.Of->Style;
				if (P.Kind == FPiece::Atom) { Child(*P.Of, Now); continue; }
				float Seen = 1;
				for (const FElement* U = P.Of; U && U != &E; U = U->Parent) Seen *= U->Style->Opacity;
				const FBox2f B = P.Kind == FPiece::Span ? FBox2f(FVector2f(R.X + P.X, R.Y + P.Y), FVector2f(R.X + P.X + P.W, R.Y + P.Y + P.H))
					: FBox2f(FVector2f(R.X + P.X, R.Y + P.Y - P.H * .8f), FVector2f(R.X + P.X + P.W, R.Y + P.Y + P.H * .2f));
				if (!Canvas)
				{
					if (!S.bHidden && !S.bNoPointer && Touches(Now, B)) Hit = P.Of->Pseudo == EPseudo::None ? P.Of : P.Of->Parent;
					if (P.Kind == FPiece::Span) for (FElement* L : P.Of->Loose) if (L->Shows()) { FNow In = Now; In.T = FMatrix2(FVector2f(P.Of->X, P.Of->Y)).Concatenate(Now.T); Layer(*L, *P.Of, In); }
					continue;
				}
				if (S.bHidden) continue;
				Load(Now);
				Canvas->Alpha *= Seen;
				if (P.Kind == FPiece::Span)
				{
					float Rad[4];
					for (int32 K = 0; K < 4; ++K) Rad[K] = S.Radius[K].Get(FMath::Min(P.W, P.H));
					Canvas->Box(B, Rad, S.Back);
					for (int32 K = S.Layers.Num() - 1; K >= 0; --K) Canvas->Gradient(B, Rad, *S.Layers[K].Gradient, B);
					if (S.Border[0] + S.Border[1] + S.Border[2] + S.Border[3] > 0)
					{
						FInk C[4];
						for (int32 K = 0; K < 4; ++K) C[K] = S.bEdgeInk[K] ? S.EdgeInk[K] : S.Ink;
						Canvas->Border(B, Rad, S.Border, C, S.Edge);
					}
					if (P.bOpens) for (FElement* L : P.Of->Loose) if (L->Shows()) { FNow In = Now; In.T = FMatrix2(FVector2f(P.Of->X, P.Of->Y)).Concatenate(Now.T); Layer(*L, *P.Of, In); }
					continue;
				}
				const FVector2f Base(R.X + P.X, R.Y + P.Y);
				for (int32 K = S.TextShadow.Num() - 1; K >= 0; --K) Canvas->Letters(*P.Shaped, P.From, P.To, Base + FVector2f(S.TextShadow[K].X, S.TextShadow[K].Y), S.Font, S.TextShadow[K].Ink, S.TextShadow[K].Blur);
				Canvas->Letters(*P.Shaped, P.From, P.To, Base, S.Font, S.Ink);
				// A line through or under the letters comes from any element around them.
				for (const FElement* U = P.Of; U; U = U->Parent)
				{
					if (!U->Style || !(U->Style->bStrike || U->Style->bUnderline)) { if (U->Style && (U->Style->Display == EDisplay::InlineBlock || U->Style->Display == EDisplay::InlineFlex || U->Style->Position == EPosition::Absolute)) break; continue; }
					const float Thick = FMath::Max(1.f, S.Font.Size / 16), Up = U->Style->bStrike ? -S.Font.Size * .28f : S.Font.Size * .12f;
					const float None[4] = {};
					Canvas->Box(FBox2f(Base + FVector2f(0, Up), Base + FVector2f(P.W, Up + Thick)), None, U->Style->Ink);
					break;
				}
			}
		}
	}

	void FPainter::Bars(const FElement& E, const FNow& Now)
	{
		if (E.BarX <= 0 && E.BarY <= 0) return;
		const FStyle& S = *E.Style;
		const float Wide = E.ViewWidth(), High = E.ViewHeight();
		if (!Canvas)
		{
			if (Touches(Now, FBox2f(FVector2f::ZeroVector, FVector2f(E.W, E.H))) && !S.bHidden)
			{
				const FVector2f P = Now.T.Inverse().TransformPoint(Probe);
				if (P.X >= E.Border[3] + Wide || P.Y >= E.Border[0] + High) Hit = const_cast<FElement*>(&E);
			}
			return;
		}
		Load(Now);
		for (const bool bDown : {true, false})
		{
			const float Bar = bDown ? E.BarX : E.BarY, Room = bDown ? High : Wide, Span = bDown ? E.SpanH : E.SpanW;
			if (Bar <= 0 || Span <= Room + .5f) continue;
			const float Long = FMath::Max(20.f, Room * Room / Span), At = (Room - Long) * (bDown ? E.ScrollY : E.ScrollX) / (Span - Room), In = 2;
			const FVector2f A = bDown ? FVector2f(E.Border[3] + Wide + In, E.Border[0] + At + In) : FVector2f(E.Border[3] + At + In, E.Border[0] + High + In), Z = bDown ? FVector2f(Bar - 2 * In, Long - 2 * In) : FVector2f(Long - 2 * In, Bar - 2 * In);
			const float R = (Bar - 2 * In) / 2, Rad[4] = {R, R, R, R};
			Canvas->Box(FBox2f(A, A + Z), Rad, S.Thumb);
		}
	}

	// ---- fields ----
	void FPainter::Field(const FElement& E, const FNow& Now)
	{
		if (!Canvas || E.Style->bHidden) return;
		const FStyle& S = *E.Style;
		const FStr* const Type = E.Attr(N().Type);
		FNow In = Now;
		const FBox2f Box(FVector2f(E.Border[3] + E.Padding[3], E.Border[0] + E.Padding[0]), FVector2f(E.W - E.Border[1] - E.Padding[1], E.H - E.Border[2] - E.Padding[2]));
		if (Type && SameText(Type->View(), TEXT("checkbox")))
		{
			Load(Now);
			const float Rad[4] = {2.5f, 2.5f, 2.5f, 2.5f}, One[4] = {1, 1, 1, 1};
			const FBox2f R(FVector2f::ZeroVector, FVector2f(E.W, E.H));
			const FInk Gold(.784f, .573f, .188f), Edge_(.522f, .522f, .522f), Dark(.231f, .231f, .231f), Mark(.07f, .07f, .07f);
			if (!E.bChecked && !E.bHalf)
			{
				Canvas->Box(R, Rad, Dark);
				const FInk C[4] = {Edge_, Edge_, Edge_, Edge_};
				const EEdge K[4] = {EEdge::Solid, EEdge::Solid, EEdge::Solid, EEdge::Solid};
				Canvas->Border(R, Rad, One, C, K);
				return;
			}
			Canvas->Box(R, Rad, Gold);
			FOutline L;
			if (E.bHalf) L.Lines.Add({{FVector2f(E.W * .23f, E.H * .5f), FVector2f(E.W * .77f, E.H * .5f)}, false});
			else L.Lines.Add({{FVector2f(E.W * .2f, E.H * .52f), FVector2f(E.W * .41f, E.H * .73f), FVector2f(E.W * .8f, E.H * .28f)}, false});
			L.Turn(Now.T);
			Canvas->Lines(L, 1.8f * Canvas->Zoom(), Mark, false);
			return;
		}
		In.Clip = Meet(In.Clip, ScreenBox(Now.T, FBox2f(Box.Min - FVector2f(1, 3), Box.Max + FVector2f(1, 3))));
		if (!In.Clip.bIsValid) return;
		Load(In);
		const float None[4] = {};
		const FInk Chosen(.42f, .333f, .133f), White(1, 1, 1);
		const bool bHere = Page.Active.Get() == &E;
		const int32 From = bHere ? FMath::Min(Page.Caret.From, Page.Caret.To) : 0, To = bHere ? FMath::Max(Page.Caret.From, Page.Caret.To) : 0;
		// Letters in three parts: before, in and after what is chosen.
		const auto Letters = [&](const FShaped& Text, int32 First, int32 End, FVector2f Base, int32 Offset)
		{
			for (int32 G = First; G < End;)
			{
				const auto IsIn = [&](int32 I) { const int32 At = Text.Glyphs[I].At + Offset; return At >= From && At < To; };
				const bool bIn = IsIn(G);
				int32 Next = G + 1;
				while (Next < End && IsIn(Next) == bIn) ++Next;
				Canvas->Letters(Text, G, Next, Base + FVector2f(Text.Glyphs[G].X - Text.Glyphs[First].X, 0), S.Font, bIn ? White : S.Ink);
				G = Next;
			}
		};
		if (E.Value.IsEmpty())
		{
			if (const FStr* Hint = E.Attr(N().Placeholder))
			{
				const TSharedRef<const FShaped> Text = Page.Fonts.Shape(Hint->View(), S.Font);
				Canvas->Letters(*Text, 0, Text->Glyphs.Num(), Page.TextStart(E, *Text), S.Font, Page.Sheet.Compute(E, E.Base, EPseudo::Placeholder, Page.View)->Ink);
			}
		}
		else if (E.Tag == N().Area && E.Runs.Num())
		{
			const FRun& R = E.Runs[0];
			for (const FLine& L : R.Lines)
			{
				if (To > From && From <= L.To && To > L.From)
				{
					// The end of a line that is chosen too shows as one more letter.
					const float A = FLayout::LetterX(R, L, From), Z = FLayout::LetterX(R, L, To) + (To > L.To ? S.Font.Size * .3f : 0);
					Canvas->Box(FBox2f(FVector2f(R.X + A, R.Y + L.Y), FVector2f(R.X + Z, R.Y + L.Y + L.H)), None, Chosen);
				}
				for (int32 I = L.First; I < L.First + L.Num; ++I)
					if (const FPiece& P = R.Pieces[I]; P.Kind == FPiece::Letters && P.To > P.From) Letters(*P.Shaped, P.From, P.To, FVector2f(R.X + P.X, R.Y + P.Y), L.From - P.Shaped->Glyphs[P.From].At);
			}
		}
		else
		{
			const TSharedRef<const FShaped> Text = Page.Fonts.Shape(E.Value, S.Font);
			const FVector2f Base = Page.TextStart(E, *Text);
			const FFontSize& Size = Page.Fonts.SizeOf(S.Font);
			if (To > From) Canvas->Box(FBox2f(Base + FVector2f(Text->To(From), -Size.Ascent), Base + FVector2f(Text->To(To), Size.Descent)), None, Chosen);
			Letters(*Text, 0, Text->Glyphs.Num(), Base, 0);
		}
		if (bHere && Page.Caret.bShown && To == From) Canvas->Box(Page.CaretBox(E, Page.Caret.To), None, S.Ink);
	}

	// ---- drawings ----
	FMatrix2 FPainter::ViewOf(const FElement& Svg)
	{
		const FVector2f In(Svg.Border[3] + Svg.Padding[3], Svg.Border[0] + Svg.Padding[0]), Size(Svg.W - Svg.Border[1] - Svg.Border[3] - Svg.Padding[1] - Svg.Padding[3], Svg.H - Svg.Border[0] - Svg.Border[2] - Svg.Padding[0] - Svg.Padding[2]);
		const FStr* const Box = Svg.Attr(N().ViewBox);
		if (!Box) return FMatrix2(In);
		const TArray<float> V = NumbersOf(Box->View());
		if (V.Num() < 4 || V[2] <= 0 || V[3] <= 0) return FMatrix2(In);
		float Sx = Size.X / V[2], Sy = Size.Y / V[3];
		const FStr* const Aspect = Svg.Attr(N().Aspect);
		FVector2f Off = FVector2f::ZeroVector;
		if (!Aspect || !SameText(Aspect->View(), TEXT("none")))
		{
			const bool bSlice = Aspect && Aspect->View().Contains(TEXT("slice"));
			const float S = bSlice ? FMath::Max(Sx, Sy) : FMath::Min(Sx, Sy);
			Off = (Size - FVector2f(V[2], V[3]) * S) / 2;
			Sx = Sy = S;
		}
		return FMatrix2(FVector2f(-V[0], -V[1])).Concatenate(FMatrix2(FScale2f(Sx, Sy))).Concatenate(FMatrix2(In + Off));
	}

	bool FPainter::Outline(const FElement& E, float Fine, FOutline& Out) const
	{
		const FDrawNames& A = N();
		const FStr* const Tag = E.Tag;
		if (Tag == A.Path) { if (const FStr* const D = E.Attr(A.D)) Out.ReadPath(D->View(), Fine); }
		else if (Tag == A.Circle) { const float R = NumberOf(E, A.R); Out.AddEllipse(NumberOf(E, A.Cx), NumberOf(E, A.Cy), R, R, Fine); }
		else if (Tag == A.Ellipse) Out.AddEllipse(NumberOf(E, A.Cx), NumberOf(E, A.Cy), NumberOf(E, A.Rx), NumberOf(E, A.Ry), Fine);
		else if (Tag == A.Rect)
		{
			const FElement* Svg = &E;
			while (Svg->Tag != A.Svg && Svg->Parent) Svg = Svg->Parent;
			float VW = Svg->W, VH = Svg->H;
			if (const FStr* const B = Svg->Attr(A.ViewBox)) { const TArray<float> V = NumbersOf(B->View()); if (V.Num() == 4) { VW = V[2]; VH = V[3]; } }
			const float Rx = NumberOf(E, A.Rx, -1), Ry = NumberOf(E, A.Ry, -1);
			Out.AddBox(NumberOf(E, A.X, 0, VW), NumberOf(E, A.Y, 0, VH), NumberOf(E, A.W, 0, VW), NumberOf(E, A.H, 0, VH), Rx >= 0 ? Rx : FMath::Max(0.f, Ry), Ry >= 0 ? Ry : FMath::Max(0.f, Rx), Fine);
		}
		else if (Tag == A.Line) Out.Lines.Add({{FVector2f(NumberOf(E, A.X1), NumberOf(E, A.Y1)), FVector2f(NumberOf(E, A.X2), NumberOf(E, A.Y2))}, false});
		else if (Tag == A.Polyline || Tag == A.Polygon)
		{
			const FStr* const P = E.Attr(A.Points);
			const TArray<float> V = P ? NumbersOf(P->View()) : TArray<float>();
			FOutline::FLine& L = Out.Lines.AddDefaulted_GetRef();
			L.bClosed = Tag == A.Polygon;
			for (int32 I = 0; I + 1 < V.Num(); I += 2) L.Points.Add(FVector2f(V[I], V[I + 1]));
		}
		else return Tag == A.Text;
		return true;
	}

	void FPainter::Shapes(const FElement& E, const FMatrix2& M, float Alpha, float Fine, TFunctionRef<void(const FShape&)> Each) const
	{
		const FDrawNames& A = N();
		for (const FNode* K = E.First; K; K = K->Next)
		{
			const FElement* const C = K->Element();
			if (!C || !C->Shows() || C->Tag == A.Defs || C->Tag == A.LinearGradient || C->Tag == A.Pattern || C->Tag == A.Title || C->Tag == A.Foreign) continue;
			FMatrix2 Own = MatrixOf(*C).Concatenate(M);
			if (C->Style->Moves.Num())
			{
				// Moves of a style turn around its point of origin, in the units of the drawing.
				FVector2f O(C->Style->OriginX.HasShare() ? 0 : C->Style->OriginX.Px, C->Style->OriginY.HasShare() ? 0 : C->Style->OriginY.Px);
				FMatrix2 T(-O);
				for (int32 I = C->Style->Moves.Num() - 1; I >= 0; --I)
				{
					const FMove& V = C->Style->Moves[I];
					T = T.Concatenate(V.Kind == FMove::Translate ? FMatrix2(FVector2f(V.X.Px, V.Y.Px)) : V.Kind == FMove::Scale ? FMatrix2(FScale2f(V.A, V.B)) : FMatrix2(FQuat2f(FMath::DegreesToRadians(V.A))));
				}
				Own = T.Concatenate(FMatrix2(O)).Concatenate(Own);
			}
			const float Seen = Alpha * C->Style->Opacity;
			if (C->Tag == A.G) { Shapes(*C, Own, Seen, Fine, Each); continue; }
			if (!Canvas && !bMeasures && (C->Style->bHidden || C->Style->bNoPointer)) continue;
			FShape S{C, FOutline(), Own, Seen};
			if (Outline(*C, Fine, S.Outline)) Each(S);
		}
	}

	FMatrix2 FPainter::ForeignOf(const FElement& E)
	{
		FMatrix2 M = FMatrix2(FVector2f(NumberOf(E, N().X), NumberOf(E, N().Y)));
		const FElement* U = E.Parent;
		for (; U && U->Tag != N().Svg; U = U->Parent) M = M.Concatenate(MatrixOf(*U));
		return U ? M.Concatenate(ViewOf(*U)) : M;
	}

	void FPainter::Foreign(const FElement& E, const FMatrix2& M, const FNow& Now)
	{
		for (FNode* K = E.First; K; K = K->Next)
		{
			FElement* const C = K->Element();
			if (!C || !C->Shows()) continue;
			if (C->Tag != N().Foreign) { if (C->Tag == N().G) Foreign(*C, M, Now); continue; }
			int32 Next = 0;
			Number(*C, Next);
			FNow In = Now;
			In.T = ForeignOf(*C).Concatenate(M);
			In.Alpha *= C->Style->Opacity;
			Context(*C, In);
		}
	}

	const FElement* FPainter::Linked(const FElement& From, const FStr* Id)
	{
		TFunction<const FElement*(const FElement&)> Look = [&](const FElement& In) -> const FElement*
		{
			for (const FNode* K = In.First; K; K = K->Next) if (const FElement* C = K->Element()) { if (C->Id == Id) return C; if (const FElement* F = Look(*C)) return F; }
			return nullptr;
		};
		const FElement* Svg = &From;
		while (Svg->Tag != N().Svg && Svg->Parent) Svg = Svg->Parent;
		return Look(*Svg);
	}

	FInk FPainter::FPaint::At(FVector2f Screen) const
	{
		if (!Ramp) return Ink;
		FInk C = Ramp->At(FVector2f::DotProduct(Back.TransformPoint(Screen) - From, Way));
		C.A *= Ink.A;
		return C;
	}

	bool FPainter::PaintOf(const FDye& Dye, const FElement& E, const FShape& Shape, float Opacity, FPaint& Out) const
	{
		if (Dye.Kind == FDye::None) return false;
		Out.Ink = Dye.Kind == FDye::Current ? E.Style->Ink : Dye.Colour;
		if (Dye.Kind == FDye::Link)
		{
			const FElement* const L = Linked(E, Dye.Id);
			if (!L) return false;
			Out.Ink = FInk(1, 1, 1, 1);
			if (L->Tag == N().Pattern) { Out.Pattern = L; Out.Ink.A = Opacity; return true; }
			FGradient G;
			for (const FNode* K = L->First; K; K = K->Next)
				if (const FElement* C = K->Element(); C && C->Tag == N().Stop && C->Style)
				{
					FGradient::FStop S;
					S.At = FLen::Of(0, NumberOf(*C, N().Offset));
					S.Ink = C->Style->StopInk;
					S.Ink.A *= C->Style->StopOpacity;
					G.Stops.Add(S);
				}
			Out.Ramp = MakeShared<FRamp>(FRamp::Of(G, 1, 0));
			FVector2f A(NumberOf(*L, N().X1, 0), NumberOf(*L, N().Y1, 0)), B(NumberOf(*L, N().X2, 1), NumberOf(*L, N().Y2, 0));
			const FStr* const Units = L->Attr(N().GradientUnits);
			if (!Units || !SameText(Units->View(), TEXT("userSpaceOnUse")))
			{
				const FBox2f Box = Shape.Outline.Bounds();
				const FVector2f Size = Box.Max - Box.Min;
				A = Box.Min + A * Size;
				B = Box.Min + B * Size;
			}
			Out.From = A;
			Out.Way = (B - A) / FMath::Max(1e-6f, (B - A).SizeSquared());
			Out.Back = Shape.M.Inverse();
		}
		Out.Ink.A *= Opacity;
		return Out.Ink.A > 0;
	}

	void FPainter::Patterned(const FElement& Pattern, const FShape& Shape, const FNow& Now)
	{
		const float W = NumberOf(Pattern, N().W), H = NumberOf(Pattern, N().H);
		const FBox2f B = Shape.Outline.Bounds();
		if (W <= 0 || H <= 0 || !B.bIsValid) return;
		FNow In = Now;
		In.Clip = Meet(Now.Clip, ScreenBox(Shape.M, B));
		if (!In.Clip.bIsValid) return;
		Load(In);
		Canvas->Alpha = Now.Alpha * Shape.Alpha;
		const FBox2f See = ScreenBox(Shape.M.Inverse(), In.Clip);
		for (int32 Y = FMath::FloorToInt(See.Min.Y / H); Y * H < See.Max.Y; ++Y)
			for (int32 X = FMath::FloorToInt(See.Min.X / W); X * W < See.Max.X; ++X)
			{
				const FMatrix2 At = MatrixOf(Pattern).Concatenate(FMatrix2(FVector2f(X * W, Y * H))).Concatenate(Shape.M);
				Shapes(Pattern, At, 1, .1f, [&](const FShape& S)
				{
					FOutline O = S.Outline;
					O.Turn(S.M);
					FPaint P;
					if (PaintOf(S.E->Style->Fill, *S.E, S, S.Alpha * S.E->Style->FillOpacity, P) && !P.Pattern) Canvas->Area(O, false, [&](FVector2f V) { return P.At(V); });
					if (PaintOf(S.E->Style->Stroke, *S.E, S, S.Alpha * S.E->Style->StrokeOpacity, P)) { Canvas->T = S.M; Canvas->Lines(O, S.E->Style->StrokeWidth * Canvas->Zoom(), P.Ink, S.E->Style->Cap == 1); }
				});
			}
	}

	void FPainter::Drawing(const FElement& Svg, const FNow& Now)
	{
		if (Svg.Tag != N().Svg || Svg.Style->bHidden) return;
		const FMatrix2 M = ViewOf(Svg).Concatenate(Now.T);
		float A, B, C, D;
		M.GetMatrix().GetMatrix(A, B, C, D);
		const float Zoom = FMath::Max(1e-4f, FMath::Sqrt(FMath::Abs(A * D - B * C)));
		if (!Canvas)
		{
			if (!Now.Clip.IsInside(Probe)) return;
			Shapes(Svg, M, 1, .4f / Zoom, [&](const FShape& S)
			{
				const FStyle& St = *S.E->Style;
				if (St.bHidden || St.bNoPointer) return;
				const FVector2f P = S.M.Inverse().TransformPoint(Probe);
				bool bIn = !St.bStrokePointer && St.Fill.Kind != FDye::None && S.Outline.Holds(P) || (St.Stroke.Kind != FDye::None || St.bStrokePointer) && S.Outline.Distance(P) <= St.StrokeWidth / 2;
				if (S.E->Tag == N().Text) { const FBox2f R = DrawnBox(Page, *S.E); bIn = R.IsInside(Probe); }
				if (bIn) Hit = const_cast<FElement*>(S.E);
			});
			Foreign(Svg, Now.T, Now);
			return;
		}
		if (!Meet(ScreenBox(Now.T, FBox2f(FVector2f(-60, -60), FVector2f(Svg.W + 60, Svg.H + 60))), Now.Clip).bIsValid && Svg.Style->Clips()) return;
		Load(Now);
		const float Dpi = Canvas->Zoom();
		const int32 Pw = FMath::RoundToInt(Svg.W * Dpi), Ph = FMath::RoundToInt(Svg.H * Dpi);
		const bool bSmall = Pw > 0 && Ph > 0 && Pw <= 200 && Ph <= 200 && Svg.Style->Clips() && !(Svg.Motion && Svg.Motion->Shows.Num());
		if (bSmall)
		{
			// Small ones are kept as pictures. Those of one colour are kept white and get their colour when they are drawn.
			TArray<FShape> List;
			bool bText = false, bOne = true, bAny = false;
			FInk One;
			uint32 Key = HashCombineFast(Pw * 4096 + Ph, 5);
			const FMatrix2 Local = ViewOf(Svg).Concatenate(FMatrix2(FScale2f(Pw / Svg.W, Ph / Svg.H)));
			if (Svg.DrawnHash == 0)
			{
				uint32 H = 17;
				TFunction<void(const FElement&)> Mix = [&](const FElement& E)
				{
					H = HashCombineFast(H, E.Tag->Hash);
					for (const auto& At : E.Attrs) { At.Value->Seal(); H = HashCombineFast(H, HashCombineFast(At.Key->Hash, At.Value->Hash)); }
					for (const FNode* K = E.First; K; K = K->Next) if (const FElement* X = K->Element()) Mix(*X);
				};
				Mix(Svg);
				Svg.DrawnHash = H ? H : 1;
			}
			Key = HashCombineFast(Key, Svg.DrawnHash);
			Shapes(Svg, Local, 1, .12f / Zoom, [&](const FShape& S)
			{
				bText |= S.E->Tag == N().Text;
				const FStyle& St = *S.E->Style;
				if (St.bHidden) return;
				for (const FDye* Dye : {&St.Fill, &St.Stroke})
				{
					if (Dye->Kind == FDye::None) continue;
					const FInk I = Dye->Kind == FDye::Current ? St.Ink : Dye->Colour;
					if (Dye->Kind == FDye::Link || bAny && !(I == One)) bOne = false;
					One = I;
					bAny = true;
				}
				Key = HashCombineFast(Key, HashCombineFast(GetTypeHash(St.StrokeWidth), GetTypeHash(S.Alpha * 7 + St.FillOpacity * 3 + St.StrokeOpacity)));
				Key = HashCombineFast(Key, (uint32)St.Fill.Kind | (uint32)St.Stroke.Kind << 4 | (uint32)St.Cap << 8 | (uint32)St.Join << 12);
				for (const float V : St.Dash) Key = HashCombineFast(Key, GetTypeHash(V + St.DashOffset));
				List.Add(S);
			});
			if (!bText)
			{
				if (!bAny) return;
				if (!bOne) for (const FShape& S : List) for (const FDye* Dye : {&S.E->Style->Fill, &S.E->Style->Stroke}) if (Dye->Kind != FDye::None) { const FInk I = Dye->Kind == FDye::Current ? S.E->Style->Ink : Dye->Colour; Key = HashCombineFast(Key, FCrc::MemCrc32(&I, sizeof(I))); }
				if (!bOne) Key = HashCombineFast(Key, Now.Colours.Hash());
				const uint64 Full = (uint64)3 << 60 | (uint64)bOne << 40 | Key;
				FSlot Slot = Canvas->Art.Find(Full);
				if (!Slot.bValid)
				{
					TArray<FVector4f> Sum;
					Sum.Init(FVector4f(0, 0, 0, 0), Pw * Ph);
					const auto Add = [&](const FOutline& O, bool bEven, const FPaint& P)
					{
						TArray<float> Mask;
						Cover(O, bEven, Pw, Ph, Mask);
						for (int32 I = 0; I < Mask.Num(); ++I)
						{
							if (Mask[I] <= 0) continue;
							FInk K = P.At(FVector2f(I % Pw + .5f, I / Pw + .5f));
							if (bOne) K.R = K.G = K.B = 1; else K = Now.Colours(K);
							const float Al = K.A * Mask[I];
							Sum[I] = Sum[I] * (1 - Al) + FVector4f(K.R * Al, K.G * Al, K.B * Al, Al);
						}
					};
					for (const FShape& S : List)
					{
						const FStyle& St = *S.E->Style;
						FOutline O = S.Outline;
						O.Turn(S.M);
						FPaint P;
						const FStr* const Rule = S.E->Attr(N().EvenOdd);
						const auto Inside = [&] { FPaint F; if (PaintOf(St.Fill, *S.E, S, S.Alpha * St.FillOpacity, F) && !F.Pattern) Add(O, Rule && SameText(Rule->View(), TEXT("evenodd")), F); };
						if (!St.bStrokeFirst) Inside();
						if (PaintOf(St.Stroke, *S.E, S, S.Alpha * St.StrokeOpacity, P))
						{
							float Ma, Mb, Mc, Md;
							S.M.GetMatrix().GetMatrix(Ma, Mb, Mc, Md);
							const float Z = FMath::Sqrt(FMath::Abs(Ma * Md - Mb * Mc));
							TArray<float> Dash = St.Dash;
							for (float& V : Dash) V *= Z;
							Add(O.Stroke(St.StrokeWidth * Z, St.Cap, St.Join, Dash, St.DashOffset * Z), false, P);
						}
						if (St.bStrokeFirst) Inside();
					}
					TArray<FColor> Pixels;
					Pixels.SetNumUninitialized(Sum.Num());
					for (int32 I = 0; I < Sum.Num(); ++I)
					{
						const FVector4f& V = Sum[I];
						const auto Byte = [](float X) { return (uint8)FMath::Clamp(FMath::RoundToInt(X * 255), 0, 255); };
						Pixels[I] = V.W > 0 ? FColor(Byte(V.X / V.W), Byte(V.Y / V.W), Byte(V.Z / V.W), Byte(V.W)) : FColor(255, 255, 255, 0);
					}
					Slot = Canvas->Art.Add(Full, Pw, Ph, Pixels);
				}
				const FBox2f R(FVector2f::ZeroVector, FVector2f(Svg.W, Svg.H));
				for (const FShadow& Drop : Now.Drops)
				{
					// The shape of the picture, soft and in one colour, a little further down.
					const float Sigma = Drop.Blur * Dpi / 2;
					const int32 Rim = FMath::CeilToInt(Sigma * 2.5f);
					const uint64 Soft = (uint64)4 << 60 | HashCombineFast(Key, GetTypeHash(Sigma));
					FSlot Under = Canvas->Art.Find(Soft);
					if (!Under.bValid)
					{
						const int32 W = Pw + 2 * Rim, H = Ph + 2 * Rim;
						TArray<float> In, Mid;
						In.Init(0, W * H);
						Mid.Init(0, W * H);
						const FSlot From = Canvas->Art.Find(Full);
						for (int32 Y = 0; Y < Ph; ++Y) for (int32 X = 0; X < Pw; ++X) In[(Y + Rim) * W + X + Rim] = Canvas->Art.Pixels[(From.Y + Y) * Canvas->Art.Size + From.X + X].A / 255.f;
						TArray<float> Kernel;
						float Whole = 0;
						for (int32 I = -Rim; I <= Rim; ++I) { Kernel.Add(Sigma > .1f ? FMath::Exp(-I * I / (2 * Sigma * Sigma)) : I == 0 ? 1.f : 0.f); Whole += Kernel.Last(); }
						for (int32 Y = 0; Y < H; ++Y) for (int32 X = 0; X < W; ++X) { float V = 0; for (int32 I = -Rim; I <= Rim; ++I) if (X + I >= 0 && X + I < W) V += In[Y * W + X + I] * Kernel[I + Rim]; Mid[Y * W + X] = V / Whole; }
						TArray<FColor> Pixels;
						Pixels.SetNumUninitialized(W * H);
						for (int32 Y = 0; Y < H; ++Y) for (int32 X = 0; X < W; ++X) { float V = 0; for (int32 I = -Rim; I <= Rim; ++I) if (Y + I >= 0 && Y + I < H) V += Mid[(Y + I) * W + X] * Kernel[I + Rim]; Pixels[Y * W + X] = FColor(255, 255, 255, (uint8)FMath::Clamp(FMath::RoundToInt(V / Whole * 255), 0, 255)); }
						Under = Canvas->Art.Add(Soft, W, H, Pixels);
					}
					const FVector2f Off(Drop.X - Rim / Dpi, Drop.Y - Rim / Dpi);
					const float None[4] = {};
					Canvas->Picture(Under, FBox2f(R.Min + Off, R.Min + Off + FVector2f(Under.W, Under.H) / Dpi), Drop.Ink, None);
				}
				float Rad[4];
				Radii(Svg, Rad);
				if (Slot.bValid && Canvas->Art.Find(Full).bValid) Canvas->Picture(Slot, R, bOne ? Now.Colours(FInk(One.R, One.G, One.B, 1)) : FInk(1, 1, 1, 1), Rad);
				return;
			}
		}
		Shapes(Svg, M, 1, .15f / Zoom, [&](const FShape& S)
		{
			const FStyle& St = *S.E->Style;
			if (St.bHidden) return;
			FPaint P;
			if (S.E->Tag == N().Text)
			{
				const FString Text = S.E->TextInside();
				const TSharedRef<const FShaped> Shaped = Page.Fonts.Shape(Text, St.Font);
				const FVector2f At(NumberOf(*S.E, N().X) - (St.Anchor == 1 ? Shaped->Width / 2 : St.Anchor == 2 ? Shaped->Width : 0), NumberOf(*S.E, N().Y));
				Load(Now);
				Canvas->T = S.M;
				if (PaintOf(St.Stroke, *S.E, S, S.Alpha * St.StrokeOpacity, P)) for (int32 I = 0; I < 8; ++I) Canvas->Letters(*Shaped, 0, Shaped->Glyphs.Num(), At + FVector2f(FMath::Cos(UE_PI * I / 4), FMath::Sin(UE_PI * I / 4)) * (St.StrokeWidth / 2), St.Font, P.Ink);
				if (PaintOf(St.Fill, *S.E, S, S.Alpha * St.FillOpacity, P)) Canvas->Letters(*Shaped, 0, Shaped->Glyphs.Num(), At, St.Font, P.Ink);
				return;
			}
			FOutline O = S.Outline;
			O.Turn(S.M);
			const auto Inside = [&]
			{
				FPaint F;
				if (!PaintOf(St.Fill, *S.E, S, S.Alpha * St.FillOpacity, F)) return;
				if (F.Pattern) { Patterned(*F.Pattern, S, Now); return; }
				Load(Now);
				const FStr* const Rule = S.E->Attr(N().EvenOdd);
				Canvas->Area(O, Rule && SameText(Rule->View(), TEXT("evenodd")), [&](FVector2f V) { return F.At(V); });
			};
			if (!St.bStrokeFirst) Inside();
			if (PaintOf(St.Stroke, *S.E, S, S.Alpha * St.StrokeOpacity, P))
			{
				Load(Now);
				Canvas->T = S.M;
				const float Z = Canvas->Zoom();
				if (St.Dash.Num())
				{
					TArray<float> Dash = St.Dash;
					float Unit = Z;
					if (const float Len = NumberOf(*S.E, N().PathLength); Len > 0) { float Real = 0; for (const FOutline::FLine& L : O.Lines) for (int32 I = 0; I + 1 < L.Points.Num() + (L.bClosed ? 1 : 0); ++I) Real += (L.Points[(I + 1) % L.Points.Num()] - L.Points[I]).Size(); Unit = Real / Len; }
					for (float& V : Dash) V *= Unit;
					Canvas->Area(O.Stroke(FMath::Max(1.f, St.StrokeWidth * Z), St.Cap, St.Join, Dash, St.DashOffset * Unit), false, [&](FVector2f V) { return P.At(V); });
				}
				else Canvas->Lines(O, St.StrokeWidth * Z, P.Ramp ? P.At(O.Bounds().GetCenter()) : P.Ink, St.Cap == 1 || St.Join == 1);
			}
			if (St.bStrokeFirst) Inside();
		});
		Foreign(Svg, Now.T, Now);
	}

	void FPainter::Asset(const FElement& E, const FNow& Now)
	{
		const FStr* const Path = E.Attr(N().Source);
		if (!Canvas || !Path || !Page.Outside.Picture || E.Style->bHidden) return;
		Load(Now);
		const int32 Size = FMath::Clamp(FMath::RoundToInt(FMath::Max(E.W, E.H) * Canvas->Zoom()), 1, 512);
		const uint64 Key = (uint64)5 << 60 | (uint64)Size << 32 | GetTypeHash(Path->View());
		const FSlot Slot = Canvas->Art.Find(Key);
		if (!Slot.bValid)
		{
			if (!Page.Wishes.ContainsByPredicate([&](const FPage::FWish& W) { return W.Key == Key; })) Page.Wishes.Add({FString(Path->View()), Size, Key});
			return;
		}
		float Rad[4];
		Radii(E, Rad);
		Canvas->Picture(Slot, FBox2f(FVector2f::ZeroVector, FVector2f(E.W, E.H)), FInk(1, 1, 1, 1), Rad);
	}

	FBox2f FPainter::DrawnBox(FPage& Page, const FElement& E)
	{
		const FElement* Svg = &E;
		while (Svg->Tag != N().Svg && Svg->Parent) Svg = Svg->Parent;
		FPainter P(Page, nullptr);
		P.bMeasures = true;
		FBox2f Out(ForceInit);
		P.Shapes(*Svg, ViewOf(*Svg).Concatenate(Page.ToScreen(*Svg)), 1, .01f, [&](const FShape& S)
		{
			if (!E.Contains(S.E)) return;
			FOutline O = S.Outline;
			if (S.E->Tag == N().Text)
			{
				const FStyle& St = *S.E->Style;
				const float W = Page.Fonts.Shape(S.E->TextInside(), St.Font)->Width, X = NumberOf(*S.E, N().X) - (St.Anchor == 1 ? W / 2 : St.Anchor == 2 ? W : 0), Y = NumberOf(*S.E, N().Y);
				O.AddBox(X, Y - St.Font.Size * .95f, W, St.Font.Size * 1.2f, 0, 0, 1);
			}
			O.Turn(S.M);
			const FBox2f B = O.Bounds();
			if (B.bIsValid) Out += B;
		});
		return Out.bIsValid ? Out : FBox2f(FVector2f::ZeroVector, FVector2f::ZeroVector);
	}

	// ---- from outside ----
	void FPainter::Paint(float Scale)
	{
		for (int32 Turn = 0;; ++Turn)
		{
			const int32 Era = Canvas->Art.Era;
			Canvas->Start();
			Measure();
			FNow Now;
			Now.T = FMatrix2(FScale2f(Scale));
			Now.Clip = FBox2f(FVector2f::ZeroVector, FVector2f(Page.View.Width, Page.View.Height) * Scale);
			Context(*Page.Html, Now);
			if (Era == Canvas->Art.Era) break;
			// The shared picture was full and began anew. If that happens twice, this window needs a larger one.
			if (Turn && !Canvas->Art.Grow()) break;
		}
	}

	FElement* FPainter::Find(FVector2f At)
	{
		Probe = At;
		Measure();
		FNow Now;
		Now.Clip = FBox2f(FVector2f::ZeroVector, FVector2f(Page.View.Width, Page.View.Height));
		if (Now.Clip.IsInside(At)) Context(*Page.Html, Now);
		return Hit;
	}

	FElement* FPage::ElementAt(FVector2f At)
	{
		return Html && Html->Style ? FPainter(*this, nullptr).Find(At) : nullptr;
	}

	FBox2f DrawnBox(FPage& Page, const FElement& E) { return FPainter::DrawnBox(Page, E); }
	FMatrix2 ForeignPlace(const FElement& E) { return FPainter::ForeignOf(E); }
}
