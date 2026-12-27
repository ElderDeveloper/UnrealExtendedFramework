// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGStyle.h"

#include "../Script/ESGScript.h"
#include "ESGNode.h"

namespace ESG::Page
{
	/** What a browser gives an element before the page's own rules. */
	static const TCHAR* const BrowserRules = TEXT(R"(
		foreignObject,div,section,main,aside,header,nav,footer,p,h1,h2,h3,h4,ol,ul,hr,html,body{display:block}
		li{display:list-item}
		b,strong,th{font-weight:700}
		h1{font-size:2em}h2{font-size:1.5em}h3{font-size:1.17em}
		i,em{font-style:italic}
		s{text-decoration:line-through}
		u,a{text-decoration:underline}
		a{cursor:pointer}
		small{font-size:.8333334em}
		ol,ul{margin:1em 0;padding-left:40px}
		table{display:table;border-collapse:separate}
		thead{display:table-header-group;vertical-align:middle}tbody{display:table-row-group;vertical-align:middle}tr{display:table-row}
		td,th{display:table-cell;padding:1px;vertical-align:middle}
		th{text-align:center}
		button,input,textarea{display:inline-block;cursor:default}
		input,textarea{cursor:text;padding:1px 2px;border:2px solid #767676}
		textarea{white-space:pre-wrap;padding:2px;border:1px solid #767676}
		input[type=checkbox]{cursor:default;margin:3px 3px 3px 4px;width:13px;height:13px;padding:0;border:0;box-sizing:border-box}
		svg{overflow:hidden}
		br{display:inline}
	)");

	EProp PropOf(FStringView Name)
	{
		static const TMap<FString, EProp> Names = []
		{
			TMap<FString, EProp> Made;
			#define X(N) Made.Add(FString(TEXT(#N)).Replace(TEXT("_"), TEXT("-")), EProp::N);
			ESG_PROPS(X)
			#undef X
			Made.Add(TEXT("-webkit-line-clamp"), EProp::line_clamp);
			return Made;
		}();
		const EProp* const Found = Names.FindByHash(GetTypeHash(FString(Name)), Name);
		return Found ? *Found : EProp::None;
	}

	FInk FInk::Mix(const FInk& A, const FInk& B, float T)
	{
		// The amount of colour counts, not the colour of nothing.
		const float Alpha = FMath::Lerp(A.A, B.A, T);
		if (Alpha <= 0) return FInk(B.R, B.G, B.B, 0);
		const float Wa = A.A * (1 - T) / Alpha, Wb = B.A * T / Alpha;
		return FInk(A.R * Wa + B.R * Wb, A.G * Wa + B.G * Wb, A.B * Wa + B.B * Wb, Alpha);
	}

	const FString* FVars::Find(const FStr* Name) const
	{
		for (const FVars* V = this; V; V = V->Up.Get()) for (const TPair<FStr*, FString>& Pair : V->Own) if (Pair.Key == Name) return &Pair.Value;
		return nullptr;
	}

	void FStyle::Inherit(FStyle& C, const FStyle& P)
	{
		C.Vars = P.Vars;
		C.Font = P.Font;
		C.Ink = P.Ink;
		C.Leading = P.Leading;
		C.TextAlign = P.TextAlign;
		C.Space = P.Space;
		C.Cursor = P.Cursor;
		C.bAnywhere = P.bAnywhere;
		C.bHidden = P.bHidden;
		C.bNoPointer = P.bNoPointer;
		C.bStrokePointer = P.bStrokePointer;
		C.bNoSelect = P.bNoSelect;
		C.TextShadow = P.TextShadow;
		C.Fill = P.Fill;
		C.Stroke = P.Stroke;
		C.StrokeWidth = P.StrokeWidth;
		C.DashOffset = P.DashOffset;
		C.FillOpacity = P.FillOpacity;
		C.StrokeOpacity = P.StrokeOpacity;
		C.Dash = P.Dash;
		C.Cap = P.Cap;
		C.Join = P.Join;
		C.Anchor = P.Anchor;
		C.bStrokeFirst = P.bStrokeFirst;
		C.Thumb = P.Thumb;
	}

	float FStyle::LineHeight(FFonts& Fonts) const
	{
		if (Leading > 0) return Unit(Leading);
		if (Leading < 0) return Unit(-Leading * Font.Size);
		const FFontSize& Size = Fonts.SizeOf(Font);
		return Size.Ascent + Size.Descent;
	}

	// ---- tokens ----
	static int32 HexOf(TCHAR C) { return C >= '0' && C <= '9' ? C - '0' : C >= 'a' && C <= 'f' ? C - 'a' + 10 : C >= 'A' && C <= 'F' ? C - 'A' + 10 : -1; }

	static bool HexInk(FStringView S, FInk& Out)
	{
		int32 V[8];
		if (S.Len() != 3 && S.Len() != 4 && S.Len() != 6 && S.Len() != 8) return false;
		for (int32 At = 0; At < S.Len(); ++At) if ((V[At] = HexOf(S[At])) < 0) return false;
		const bool bShort = S.Len() < 5;
		const auto Part = [&](int32 At) { return (bShort ? V[At] * 17 : V[At * 2] * 16 + V[At * 2 + 1]) / 255.f; };
		Out = FInk(Part(0), Part(1), Part(2), S.Len() == 4 || S.Len() == 8 ? Part(3) : 1);
		return true;
	}

	static void ReadTokens(FStringView S, int32& At, FTokens& Out)
	{
		while (At < S.Len())
		{
			const TCHAR C = S[At];
			if (FChar::IsWhitespace(C)) { ++At; continue; }
			if (C == ')') return;
			FToken& T = Out.AddDefaulted_GetRef();
			if (C == ',') { T.Kind = FToken::Comma; ++At; continue; }
			if (C == '/') { T.Kind = FToken::Slash; ++At; continue; }
			if (C == '\'' || C == '"')
			{
				T.Kind = FToken::Text;
				for (++At; At < S.Len() && S[At] != C; ++At) T.Text_.AppendChar(S[At]);
				++At;
				continue;
			}
			if (C == '#')
			{
				int32 End = At + 1;
				while (End < S.Len() && (FChar::IsAlnum(S[End]) || S[End] == '-' || S[End] == '_')) ++End;
				if (HexInk(S.Mid(At + 1, End - At - 1), T.Ink)) T.Kind = FToken::Colour; else T.Text_ = S.Mid(At, End - At);
				At = End;
				continue;
			}
			if (C == '*') { T.Text_ = TEXT("*"); ++At; continue; }
			if (C == '(') { T.Kind = FToken::Function; ++At; ReadTokens(S, At, T.Args); ++At; continue; }
			const TCHAR Next = At + 1 < S.Len() ? S[At + 1] : 0;
			if (FChar::IsDigit(C) || C == '.' && FChar::IsDigit(Next) || (C == '-' || C == '+') && (FChar::IsDigit(Next) || Next == '.'))
			{
				int32 End = At + 1;
				while (End < S.Len() && (FChar::IsDigit(S[End]) || S[End] == '.' || S[End] == 'e' && End + 1 < S.Len() && (S[End + 1] == '-' || FChar::IsDigit(S[End + 1])) || S[End] == '-' && S[End - 1] == 'e')) ++End;
				T.Kind = FToken::Number;
				T.Number_ = FCString::Atof(*FString(S.Mid(At, End - At)));
				int32 Unit = End;
				while (Unit < S.Len() && (FChar::IsAlpha(S[Unit]) || S[Unit] == '%')) ++Unit;
				const FStringView U = S.Mid(End, Unit - End);
				if (U == TEXT("px")) T.Unit = 1;
				else if (U == TEXT("%")) T.Unit = 2;
				else if (U == TEXT("fr")) T.Unit = 3;
				else if (U == TEXT("deg")) T.Unit = 4;
				else if (U == TEXT("s")) T.Unit = 5;
				else if (U == TEXT("ms")) { T.Unit = 5; T.Number_ /= 1000; }
				else if (U == TEXT("em")) T.Unit = 6;
				else if (U == TEXT("vw")) T.Unit = 7;
				else if (U == TEXT("vh")) T.Unit = 8;
				else if (U == TEXT("ch")) T.Unit = 9;
				At = Unit;
				continue;
			}
			int32 End = At + 1;
			while (End < S.Len() && !FChar::IsWhitespace(S[End]) && S[End] != ',' && S[End] != '(' && S[End] != ')' && S[End] != '/') ++End;
			T.Text_ = S.Mid(At, End - At);
			At = End;
			if (At < S.Len() && S[At] == '(')
			{
				T.Kind = FToken::Function;
				++At;
				if (T.Text_ == TEXT("url"))
				{
					FToken& Link = T.Args.AddDefaulted_GetRef();
					while (At < S.Len() && S[At] != ')') { if (S[At] != '"' && S[At] != '\'' && S[At] != '#') Link.Text_.AppendChar(S[At]); ++At; }
				}
				else ReadTokens(S, At, T.Args);
				++At;
			}
		}
	}

	TSharedRef<const FTokens> FSheet::Tokenize(FStringView Text)
	{
		static TTextMap<TSharedRef<const FTokens>> Known;
		const FString Key(Text);
		if (const TSharedRef<const FTokens>* Found = Known.Find(Key)) return *Found;
		if (Known.Num() > 20000) Known.Empty();
		const TSharedRef<FTokens> New = MakeShared<FTokens>();
		int32 At = 0;
		ReadTokens(Text, At, *New);
		return Known.Add(Key, New);
	}

	namespace
	{
		/** Puts values into a style. */
		struct FSetter
		{
			FStyle& S;
			const FStyle& Parent;
			const FView& View;
			bool bKnown = true;

			static bool Is(const FToken& T, const TCHAR* Word) { return T.Kind == FToken::Word && T.Text_.Equals(Word, ESearchCase::CaseSensitive); }

			// ---- colours ----
			bool Ink(const FToken& T, FInk& Out) const
			{
				if (T.Kind == FToken::Colour) { Out = T.Ink; return true; }
				if (T.Kind == FToken::Word)
				{
					if (T.Text_ == TEXT("transparent")) Out = FInk();
					else if (T.Text_.Equals(TEXT("currentColor"), ESearchCase::IgnoreCase)) Out = S.Ink;
					else if (T.Text_ == TEXT("white")) Out = FInk(1, 1, 1);
					else if (T.Text_ == TEXT("black")) Out = FInk(0, 0, 0);
					else return false;
					return true;
				}
				if (T.Kind != FToken::Function) return false;
				if (T.Text_ == TEXT("rgba") || T.Text_ == TEXT("rgb"))
				{
					float V[4] = {0, 0, 0, 1};
					int32 Num = 0;
					for (const FToken& A : T.Args) if (A.Kind == FToken::Number && Num < 4) { V[Num] = A.Unit == 2 ? A.Number_ / 100 * (Num < 3 ? 255 : 1) : A.Number_; ++Num; }
					Out = FInk(V[0] / 255, V[1] / 255, V[2] / 255, V[3]);
					return true;
				}
				if (T.Text_ == TEXT("color-mix"))
				{
					FInk C[2];
					float Part[2] = {-1, -1};
					int32 At = -1; // the first part says "in srgb"
					for (const FToken& A : T.Args)
					{
						if (A.Kind == FToken::Comma) ++At;
						else if (At >= 0 && At < 2)
						{
							FLen L;
							if (A.Kind == FToken::Number) Part[At] = A.Number_ / 100;
							else if (A.Kind == FToken::Function && A.Text_ == TEXT("calc") && Length(A, L)) Part[At] = FMath::Clamp(L.Share, 0.f, 1.f);
							else if (!Ink(A, C[At])) return false;
						}
					}
					if (Part[0] < 0 && Part[1] < 0) Part[0] = .5f;
					Out = FInk::Mix(C[0], C[1], Part[0] < 0 ? Part[1] : 1 - Part[0]);
					return true;
				}
				return false;
			}

			// ---- lengths ----
			float Pixels(const FToken& T) const
			{
				switch (T.Unit)
				{
				case 6: return T.Number_ * S.Font.Size;
				case 7: return T.Number_ * View.Width / 100;
				case 8: return T.Number_ * View.Height / 100;
				case 9: return T.Number_ * FFonts::Get().Shape(TEXT("0"), S.Font)->Width;
				default: return T.Number_;
				}
			}
			FLen Sum(const FTokens& A, int32& At) const
			{
				FLen Out = Product(A, At);
				while (At < A.Num() && A[At].Kind == FToken::Word && (A[At].Text_ == TEXT("+") || A[At].Text_ == TEXT("-")))
				{
					const float Sign = A[At++].Text_ == TEXT("+") ? 1 : -1;
					const FLen B = Product(A, At);
					Out.Px += Sign * B.Px;
					Out.Share += Sign * B.Share;
				}
				return Out;
			}
			FLen Product(const FTokens& A, int32& At) const
			{
				FLen Out;
				if (At >= A.Num() || !Length(A[At++], Out)) return FLen::Of(0);
				while (At < A.Num() && (A[At].Kind == FToken::Slash || A[At].Kind == FToken::Word && A[At].Text_ == TEXT("*")))
				{
					const bool bInto = A[At++].Kind == FToken::Slash;
					FLen B;
					if (At >= A.Num() || !Length(A[At++], B)) break;
					const float By = bInto ? 1 / B.Px : B.Px;
					if (Out.Share == 0 && B.Share != 0 && !bInto) { const float K = Out.Px; Out = B; Out.Px *= K; Out.Share *= K; continue; } // 2 * 50%
					Out.Px *= By;
					Out.Share *= By;
				}
				return Out;
			}
			bool Length(const FToken& T, FLen& Out) const
			{
				if (T.Kind == FToken::Number)
				{
					if (T.Unit == 3) { Out = FLen::Of(T.Number_); Out.Kind = FLen::Fraction; return true; }
					Out = T.Unit == 2 ? FLen::Of(0, T.Number_ / 100) : FLen::Of(Pixels(T));
					return T.Unit != 4 && T.Unit != 5;
				}
				if (T.Kind == FToken::Word)
				{
					Out = FLen();
					if (T.Text_ == TEXT("auto")) Out.Kind = FLen::Auto;
					else if (T.Text_ == TEXT("none")) Out.Kind = FLen::None;
					else if (T.Text_ == TEXT("min-content")) Out.Kind = FLen::MinContent;
					else if (T.Text_ == TEXT("max-content")) Out.Kind = FLen::MaxContent;
					else if (T.Text_ == TEXT("center")) Out = FLen::Of(0, .5f);
					else if (T.Text_ == TEXT("left") || T.Text_ == TEXT("top")) Out = FLen::Of(0);
					else if (T.Text_ == TEXT("right") || T.Text_ == TEXT("bottom")) Out = FLen::Of(0, 1);
					else return false;
					return true;
				}
				if (T.Kind != FToken::Function) return false;
				if (T.Text_ == TEXT("calc") || T.Text_.IsEmpty()) { int32 At = 0; Out = Sum(T.Args, At); return true; }
				if (T.Text_ == TEXT("min") || T.Text_ == TEXT("max") || T.Text_ == TEXT("clamp"))
				{
					TArray<FLen, TInlineAllocator<3>> L;
					for (int32 At = 0; At < T.Args.Num(); ++At) L.Add(Sum(T.Args, At));
					if (L.Num() == 1) { Out = L[0]; return true; }
					if (L.Num() < 2) return false;
					if (T.Text_ == TEXT("clamp"))
					{
						Out = FLen::Of(FMath::Clamp(L[1].Px, L[0].Px, L[2].Px));
						return !L[0].HasShare() && !L[1].HasShare() && !L[2].HasShare();
					}
					const bool bMin = T.Text_ == TEXT("min");
					Out = L[0];
					if (!L[0].HasShare() && !L[1].HasShare()) { Out.Px = bMin ? FMath::Min(L[0].Px, L[1].Px) : FMath::Max(L[0].Px, L[1].Px); return true; }
					Out.Pick = bMin ? 1 : 2;
					Out.Px2 = L[1].Px;
					Out.Share2 = L[1].Share;
					return true;
				}
				return false;
			}
			FLen One(const FTokens& T, const FLen& Else = FLen())
			{
				FLen L;
				if (T.Num() == 1 && Length(T[0], L)) return L;
				bKnown = false;
				return Else;
			}
			float Number(const FTokens& T, float Else = 0)
			{
				if (T.Num() && T[0].Kind == FToken::Number) return T[0].Unit == 2 ? T[0].Number_ / 100 : Pixels(T[0]);
				bKnown = false;
				return Else;
			}
			/** One to four lengths for top, right, bottom and left. */
			void Four(const FTokens& T, FLen (&Out)[4])
			{
				FLen L[4];
				int32 Num = 0;
				for (const FToken& X : T) { if (Num == 4 || !Length(X, L[Num])) { bKnown = false; return; } ++Num; }
				if (!Num) { bKnown = false; return; }
				Out[0] = L[0];
				Out[1] = Num > 1 ? L[1] : L[0];
				Out[2] = Num > 2 ? L[2] : L[0];
				Out[3] = Num > 3 ? L[3] : Out[1];
			}

			// ---- borders ----
			void Edge(const FTokens& T, int32 Side)
			{
				float Width = 0;
				EEdge Kind = EEdge::None;
				bool bInk = false;
				FInk Colour;
				for (const FToken& X : T)
				{
					if (X.Kind == FToken::Number) Width = Pixels(X);
					else if (Is(X, TEXT("solid"))) Kind = EEdge::Solid;
					else if (Is(X, TEXT("dashed")) || Is(X, TEXT("dotted"))) Kind = EEdge::Dashed;
					else if (Is(X, TEXT("none"))) Kind = EEdge::None;
					else if (Ink(X, Colour)) bInk = true;
					else bKnown = false;
				}
				for (int32 I = 0; I < 4; ++I)
				{
					if (Side >= 0 && I != Side) continue;
					S.Border[I] = Width;
					S.Edge[I] = Kind;
					S.EdgeInk[I] = Colour;
					S.bEdgeInk[I] = bInk;
				}
			}

			// ---- pictures behind a box ----
			TSharedPtr<const FGradient> Gradient(const FToken& T)
			{
				const bool bLinear = T.Text_.EndsWith(TEXT("linear-gradient"));
				if (!bLinear && !T.Text_.EndsWith(TEXT("radial-gradient"))) return nullptr;
				const TSharedRef<FGradient> G = MakeShared<FGradient>();
				G->bRadial = !bLinear;
				G->bRepeats = T.Text_.StartsWith(TEXT("repeating-"));
				TArray<FTokens> Parts;
				Parts.AddDefaulted();
				for (const FToken& A : T.Args) if (A.Kind == FToken::Comma) Parts.AddDefaulted(); else Parts.Last().Add(A);
				FInk Try;
				int32 First = 0;
				if (Parts[0].Num() && !Ink(Parts[0][0], Try))
				{
					First = 1;
					if (bLinear)
					{
						if (Parts[0][0].Kind == FToken::Number) G->Angle = Parts[0][0].Number_;
						else bKnown = false;
					}
					else
					{
						TArray<FLen> Sizes, Centre;
						bool bAt = false;
						for (const FToken& A : Parts[0])
						{
							FLen L;
							if (Is(A, TEXT("at"))) bAt = true;
							else if (Is(A, TEXT("circle"))) G->bCircle = true;
							else if (Is(A, TEXT("closest-side"))) G->bClosest = true;
							else if (Length(A, L)) (bAt ? Centre : Sizes).Add(L);
							else bKnown = false;
						}
						if (Sizes.Num()) { G->Rx = Sizes[0]; G->Ry = Sizes.Num() > 1 ? Sizes[1] : Sizes[0]; }
						if (Centre.Num()) { G->Cx = Centre[0]; G->Cy = Centre.Num() > 1 ? Centre[1] : FLen::Of(0, .5f); }
					}
				}
				for (int32 At = First; At < Parts.Num(); ++At)
				{
					FGradient::FStop Stop;
					TArray<FLen> Places;
					for (const FToken& A : Parts[At]) { FLen L; if (Ink(A, Stop.Ink)) continue; if (Length(A, L)) Places.Add(L); else bKnown = false; }
					if (Places.Num()) Stop.At = Places[0];
					G->Stops.Add(Stop);
					if (Places.Num() > 1) { Stop.At = Places[1]; G->Stops.Add(Stop); }
				}
				return G;
			}

			void Background(const FTokens& T)
			{
				S.Back = FInk();
				S.Layers.Reset();
				FLayer Layer;
				TArray<FLen, TInlineAllocator<4>> Place, Size;
				bool bSize = false;
				const auto Finish = [&]
				{
					if (Layer.Gradient)
					{
						if (Place.Num()) { Layer.X = Place[0]; Layer.Y = Place.Num() > 1 ? Place[1] : FLen::Of(0, .5f); }
						if (Size.Num()) { Layer.W = Size[0]; Layer.H = Size.Num() > 1 ? Size[1] : FLen(); }
						S.Layers.Add(Layer);
					}
					Layer = FLayer();
					Place.Reset();
					Size.Reset();
					bSize = false;
				};
				for (const FToken& X : T)
				{
					FLen L;
					if (X.Kind == FToken::Comma) Finish();
					else if (X.Kind == FToken::Slash) bSize = true;
					else if (Is(X, TEXT("none")) || Is(X, TEXT("no-repeat"))) continue;
					else if (Ink(X, S.Back)) continue;
					else if (X.Kind == FToken::Function && (Layer.Gradient = Gradient(X))) continue;
					else if (Length(X, L)) (bSize ? Size : Place).Add(L);
					else bKnown = false;
				}
				Finish();
			}

			FShadow Shadow(TConstArrayView<FToken> T)
			{
				FShadow Out;
				Out.Ink = S.Ink;
				int32 Num = 0;
				for (const FToken& X : T)
				{
					if (X.Kind == FToken::Number) { (Num == 0 ? Out.X : Num == 1 ? Out.Y : Num == 2 ? Out.Blur : Out.Spread) = Pixels(X); ++Num; }
					else if (Is(X, TEXT("inset"))) Out.bInset = true;
					else if (!Ink(X, Out.Ink)) bKnown = false;
				}
				return Out;
			}
			void Shadows(const FTokens& T, TArray<FShadow>& Out)
			{
				Out.Reset();
				if (T.Num() == 1 && Is(T[0], TEXT("none"))) return;
				for (int32 At = 0; At < T.Num();)
				{
					int32 End = At;
					while (End < T.Num() && T[End].Kind != FToken::Comma) ++End;
					Out.Add(Shadow(TConstArrayView<FToken>(T.GetData() + At, End - At)));
					At = End + 1;
				}
			}

			// ---- time ----
			static bool EaseOf(const FToken& T, float (&E)[4])
			{
				const auto Put = [&](float A, float B, float C, float D) { E[0] = A; E[1] = B; E[2] = C; E[3] = D; return true; };
				if (T.Kind == FToken::Function && T.Text_ == TEXT("cubic-bezier"))
				{
					int32 Num = 0;
					for (const FToken& A : T.Args) if (A.Kind == FToken::Number && Num < 4) E[Num++] = A.Number_;
					return Num == 4;
				}
				if (Is(T, TEXT("ease"))) return Put(.25f, .1f, .25f, 1);
				if (Is(T, TEXT("ease-in"))) return Put(.42f, 0, 1, 1);
				if (Is(T, TEXT("ease-out"))) return Put(0, 0, .58f, 1);
				if (Is(T, TEXT("ease-in-out"))) return Put(.42f, 0, .58f, 1);
				if (Is(T, TEXT("linear"))) return Put(0, 0, 1, 1);
				return false;
			}
			void Transition(const FTokens& T)
			{
				S.Transitions.Reset();
				if (T.Num() == 1 && Is(T[0], TEXT("none"))) return;
				FMotionOf M;
				M.bAll = true;
				bool bTime = false;
				for (int32 At = 0; At <= T.Num(); ++At)
				{
					if (At == T.Num() || T[At].Kind == FToken::Comma) { S.Transitions.Add(M); M = FMotionOf(); M.bAll = true; bTime = false; continue; }
					const FToken& X = T[At];
					if (X.Kind == FToken::Number) { (bTime ? M.Delay : M.Time) = X.Number_; bTime = true; }
					else if (EaseOf(X, M.Ease)) continue;
					else if (Is(X, TEXT("all"))) M.bAll = true;
					else { M.bAll = false; M.Prop = PropOf(X.Text_); if (M.Prop == EProp::None) bKnown = false; }
				}
			}
			void Animation(const FTokens& T)
			{
				S.Plays.Reset();
				if (T.Num() == 1 && Is(T[0], TEXT("none"))) return;
				FPlay P;
				bool bTime = false;
				for (int32 At = 0; At <= T.Num(); ++At)
				{
					if (At == T.Num() || T[At].Kind == FToken::Comma) { if (P.Name) S.Plays.Add(P); P = FPlay(); bTime = false; continue; }
					const FToken& X = T[At];
					if (X.Kind == FToken::Number && X.Unit == 5) { (bTime ? P.Delay : P.Time) = X.Number_; bTime = true; }
					else if (X.Kind == FToken::Number) P.Times = X.Number_;
					else if (EaseOf(X, P.Ease)) continue;
					else if (Is(X, TEXT("infinite"))) P.Times = MAX_flt;
					else if (Is(X, TEXT("forwards"))) P.bForwards = true;
					else if (Is(X, TEXT("backwards"))) P.bBackwards = true;
					else if (Is(X, TEXT("both"))) P.bForwards = P.bBackwards = true;
					else P.Name = FStr::Intern(X.Text_);
				}
			}

			// ---- grid ----
			bool Track(const FToken& T, FTrack& Out) const
			{
				if (T.Kind == FToken::Function && T.Text_ == TEXT("minmax"))
				{
					int32 Comma = T.Args.IndexOfByPredicate([](const FToken& A) { return A.Kind == FToken::Comma; });
					if (Comma < 0) return false;
					int32 At = 0;
					if (Comma == 1) { if (!Length(T.Args[0], Out.Min)) return false; } else Out.Min = Sum(T.Args, At);
					return Comma + 1 < T.Args.Num() && Length(T.Args[Comma + 1], Out.Max);
				}
				if (!Length(T, Out.Max)) return false;
				Out.Min = Out.Max.Kind == FLen::Fraction ? FLen() : Out.Max;
				return true;
			}
			void Tracks(TConstArrayView<FToken> T, FTracks& Out)
			{
				for (const FToken& X : T)
				{
					FTrack Track_;
					if (X.Kind == FToken::Function && X.Text_ == TEXT("repeat") && X.Args.Num() > 2)
					{
						FTracks In;
						Tracks(TConstArrayView<FToken>(X.Args.GetData() + 2, X.Args.Num() - 2), In);
						if (X.Args[0].Kind == FToken::Number) for (int32 N = 0; N < (int32)X.Args[0].Number_; ++N) Out.List.Append(In.List);
						else { Out.Fill = In.List; Out.FillAt = Out.List.Num(); Out.bFit = Is(X.Args[0], TEXT("auto-fit")); }
					}
					else if (Track(X, Track_)) Out.List.Add(Track_);
					else if (!Is(X, TEXT("none"))) bKnown = false;
				}
			}
			FGridPlace Place(const FTokens& T)
			{
				FGridPlace P;
				bool bTo = false, bSpan = false;
				for (const FToken& X : T)
				{
					if (X.Kind == FToken::Slash) { bTo = true; bSpan = false; }
					else if (Is(X, TEXT("span"))) bSpan = true;
					else if (X.Kind == FToken::Number)
					{
						if (bSpan) { P.bSpan = true; P.To = (int32)X.Number_; }
						else (bTo ? P.To : P.From) = (int32)X.Number_;
					}
					else if (!Is(X, TEXT("auto"))) bKnown = false;
				}
				return P;
			}
			EPlace PlaceOf(const FTokens& T)
			{
				static const TPair<const TCHAR*, EPlace> Names[] = {{TEXT("center"), EPlace::Center}, {TEXT("start"), EPlace::Start}, {TEXT("flex-start"), EPlace::Start}, {TEXT("left"), EPlace::Start}, {TEXT("end"), EPlace::End},
					{TEXT("flex-end"), EPlace::End}, {TEXT("right"), EPlace::End}, {TEXT("stretch"), EPlace::Stretch}, {TEXT("baseline"), EPlace::Baseline}, {TEXT("space-between"), EPlace::Between}, {TEXT("normal"), EPlace::Normal}, {TEXT("auto"), EPlace::Normal}};
				if (T.Num() == 1) for (const auto& N : Names) if (Is(T[0], N.Key)) return N.Value;
				bKnown = false;
				return EPlace::Normal;
			}

			FDye Dye(const FTokens& T)
			{
				FDye D;
				if (!T.Num()) { bKnown = false; return D; }
				if (Is(T[0], TEXT("none"))) return D;
				if (T[0].Kind == FToken::Word && T[0].Text_.Equals(TEXT("currentColor"), ESearchCase::IgnoreCase)) D.Kind = FDye::Current;
				else if (T[0].Kind == FToken::Function && T[0].Text_ == TEXT("url")) { D.Kind = FDye::Link; D.Id = FStr::Intern(T[0].Args[0].Text_); }
				else if (Ink(T[0], D.Colour)) D.Kind = FDye::Ink;
				else bKnown = false;
				return D;
			}

			void Family(const FToken& T)
			{
				const FString& N = T.Text_;
				if (N.Contains(TEXT("Mono")) || N == TEXT("Consolas") || N == TEXT("monospace")) S.Font.Family = EFamily::Mono;
				else if (N == TEXT("Marcellus") || N == TEXT("Georgia") || N == TEXT("serif")) S.Font.Family = EFamily::Display;
				else S.Font.Family = EFamily::Sans;
			}
			void Weight(const FToken& T)
			{
				if (T.Kind == FToken::Number) S.Font.Weight = (uint16)T.Number_;
				else if (Is(T, TEXT("bold"))) S.Font.Weight = 700;
				else if (Is(T, TEXT("normal"))) S.Font.Weight = 400;
				else bKnown = false;
			}
			void Leading(const FToken& T)
			{
				if (T.Kind == FToken::Number) S.Leading = T.Unit == 0 ? -T.Number_ : T.Unit == 2 ? T.Number_ / 100 * S.Font.Size : Pixels(T);
				else if (Is(T, TEXT("normal"))) S.Leading = 0;
				else bKnown = false;
			}
			float FontSize(const FToken& T)
			{
				if (T.Kind != FToken::Number) { bKnown = false; return S.Font.Size; }
				return T.Unit == 6 ? T.Number_ * Parent.Font.Size : T.Unit == 2 ? T.Number_ / 100 * Parent.Font.Size : Pixels(T);
			}

			/** Fonts and the colour come first, as other values are counted in them. */
			static bool IsEarly(EProp P)
			{
				return P == EProp::font || P == EProp::font_size || P == EProp::font_family || P == EProp::font_weight || P == EProp::color;
			}

			void Put(EProp P, const FTokens& T)
			{
				if (!T.Num() && P != EProp::content) return;
				if (T.Num() == 1 && Is(T[0], TEXT("inherit"))) { Inherit(P); return; }
				FLen* const Sides = P >= EProp::margin && P <= EProp::margin_top ? S.Margin : P >= EProp::padding && P <= EProp::padding_top ? S.Padding : S.Inset;
				switch (P)
				{
				// fonts
				case EProp::font:
				{
					S.Font.Weight = 400;
					S.Font.bItalic = S.Font.bTabular = false;
					S.Leading = 0;
					bool bSize = false;
					for (int32 At = 0; At < T.Num(); ++At)
					{
						const FToken& X = T[At];
						if (X.Kind == FToken::Number && !bSize && X.Unit == 0) S.Font.Weight = (uint16)X.Number_;
						else if (X.Kind == FToken::Number && !bSize) { S.Font.Size = FontSize(X); bSize = true; }
						else if (X.Kind == FToken::Slash && At + 1 < T.Num()) Leading(T[++At]);
						else if (Is(X, TEXT("italic"))) S.Font.bItalic = true;
						else if (Is(X, TEXT("bold"))) S.Font.Weight = 700;
						else if (bSize) { Family(X); break; }
					}
					break;
				}
				case EProp::font_family: Family(T[0]); break;
				case EProp::font_size: S.Font.Size = FontSize(T[0]); break;
				case EProp::font_weight: Weight(T[0]); break;
				case EProp::font_style: S.Font.bItalic = Is(T[0], TEXT("italic")); break;
				case EProp::font_variant_numeric: S.Font.bTabular = Is(T[0], TEXT("tabular-nums")); break;
				case EProp::line_height: Leading(T[0]); break;
				case EProp::letter_spacing: S.Font.Spacing = Is(T[0], TEXT("normal")) ? 0 : Number(T); break;
				case EProp::color: if (!Ink(T[0], S.Ink)) bKnown = false; break;
				case EProp::text_align: S.TextAlign = PlaceOf(T); break;
				case EProp::white_space:
					S.Space = Is(T[0], TEXT("nowrap")) ? ESpace::NoWrap : Is(T[0], TEXT("pre")) ? ESpace::Pre : Is(T[0], TEXT("pre-wrap")) ? ESpace::PreWrap : Is(T[0], TEXT("pre-line")) ? ESpace::PreLine : ESpace::Normal;
					break;
				case EProp::overflow_wrap: S.bAnywhere = Is(T[0], TEXT("anywhere")) || Is(T[0], TEXT("break-word")); break;
				case EProp::text_overflow: S.bEllipsis = Is(T[0], TEXT("ellipsis")); break;
				case EProp::line_clamp: S.Clamp = T[0].Kind == FToken::Number ? (int32)T[0].Number_ : 0; break;
				case EProp::text_decoration: S.bStrike = Is(T[0], TEXT("line-through")); S.bUnderline = Is(T[0], TEXT("underline")); break;
				case EProp::text_shadow: Shadows(T, S.TextShadow); break;
				case EProp::visibility: S.bHidden = Is(T[0], TEXT("hidden")); break;
				case EProp::user_select: S.bNoSelect = Is(T[0], TEXT("none")); break;
				case EProp::pointer_events: S.bNoPointer = Is(T[0], TEXT("none")); S.bStrokePointer = Is(T[0], TEXT("stroke")); break;
				case EProp::cursor:
				{
					static const TPair<const TCHAR*, ECursor> Names[] = {{TEXT("pointer"), ECursor::Pointer}, {TEXT("default"), ECursor::Default}, {TEXT("auto"), ECursor::Auto}, {TEXT("grab"), ECursor::Grab}, {TEXT("grabbing"), ECursor::Grabbing},
						{TEXT("text"), ECursor::Text}, {TEXT("crosshair"), ECursor::Crosshair}, {TEXT("move"), ECursor::Move}, {TEXT("ew-resize"), ECursor::ResizeX}, {TEXT("col-resize"), ECursor::ResizeX}, {TEXT("ns-resize"), ECursor::ResizeY},
						{TEXT("row-resize"), ECursor::ResizeY}, {TEXT("nwse-resize"), ECursor::ResizeBoth}};
					bKnown = false;
					for (const auto& N : Names) if (Is(T[0], N.Key)) { S.Cursor = N.Value; bKnown = true; }
					break;
				}
				case EProp::scrollbar_color: if (T.Num() < 2 || !Ink(T[0], S.Thumb)) bKnown = false; break;
				case EProp::scrollbar_width: S.bThinBar = Is(T[0], TEXT("thin")); S.bNoBar = Is(T[0], TEXT("none")); break;
				case EProp::scrollbar_gutter: S.bGutter = Is(T[0], TEXT("stable")); break;

				// drawings
				case EProp::fill: S.Fill = Dye(T); break;
				case EProp::stroke: S.Stroke = Dye(T); break;
				case EProp::fill_opacity: S.FillOpacity = Number(T, 1); break;
				case EProp::stroke_opacity: S.StrokeOpacity = Number(T, 1); break;
				case EProp::stroke_width: S.StrokeWidth = Number(T, 1); break;
				case EProp::stroke_dasharray: S.Dash.Reset(); for (const FToken& X : T) if (X.Kind == FToken::Number) S.Dash.Add(X.Number_); break;
				case EProp::stroke_dashoffset: S.DashOffset = Number(T); break;
				case EProp::stroke_linecap: S.Cap = Is(T[0], TEXT("round")) ? 1 : Is(T[0], TEXT("square")) ? 2 : 0; break;
				case EProp::stroke_linejoin: S.Join = Is(T[0], TEXT("round")) ? 1 : 0; break;
				case EProp::text_anchor: S.Anchor = Is(T[0], TEXT("middle")) ? 1 : Is(T[0], TEXT("end")) ? 2 : 0; break;
				case EProp::paint_order: S.bStrokeFirst = Is(T[0], TEXT("stroke")); break;
				case EProp::stop_color: if (!Ink(T[0], S.StopInk)) bKnown = false; break;
				case EProp::stop_opacity: S.StopOpacity = Number(T, 1); break;

				// boxes
				case EProp::display:
				{
					static const TPair<const TCHAR*, EDisplay> Names[] = {{TEXT("none"), EDisplay::None}, {TEXT("block"), EDisplay::Block}, {TEXT("inline"), EDisplay::Inline}, {TEXT("inline-block"), EDisplay::InlineBlock}, {TEXT("flex"), EDisplay::Flex},
						{TEXT("inline-flex"), EDisplay::InlineFlex}, {TEXT("grid"), EDisplay::Grid}, {TEXT("inline-grid"), EDisplay::InlineGrid}, {TEXT("contents"), EDisplay::Contents}, {TEXT("table"), EDisplay::Table}, {TEXT("table-row"), EDisplay::TableRow},
						{TEXT("table-cell"), EDisplay::TableCell}, {TEXT("table-header-group"), EDisplay::TableHead}, {TEXT("table-row-group"), EDisplay::TableBody}, {TEXT("list-item"), EDisplay::ListItem}, {TEXT("-webkit-box"), EDisplay::Block}};
					bKnown = false;
					for (const auto& N : Names) if (Is(T[0], N.Key)) { S.Display = N.Value; bKnown = true; }
					break;
				}
				case EProp::position:
					S.Position = Is(T[0], TEXT("absolute")) ? EPosition::Absolute : Is(T[0], TEXT("relative")) ? EPosition::Relative : Is(T[0], TEXT("fixed")) ? EPosition::Fixed : Is(T[0], TEXT("sticky")) ? EPosition::Sticky : EPosition::Static;
					break;
				case EProp::box_sizing: S.bBorderBox = Is(T[0], TEXT("border-box")); break;
				case EProp::width: S.Width = One(T); break;
				case EProp::height: S.Height = One(T); break;
				case EProp::min_width: S.MinWidth = One(T); break;
				case EProp::min_height: S.MinHeight = One(T); break;
				case EProp::max_width: S.MaxWidth = One(T); break;
				case EProp::max_height: S.MaxHeight = One(T); break;
				case EProp::aspect_ratio: S.Aspect = T.Num() == 3 ? T[0].Number_ / T[2].Number_ : Number(T); break;
				case EProp::margin: Four(T, S.Margin); break;
				case EProp::padding: Four(T, S.Padding); break;
				case EProp::inset: Four(T, S.Inset); break;
				case EProp::margin_top: case EProp::padding_top: case EProp::top: Sides[0] = One(T); break;
				case EProp::margin_right: case EProp::padding_right: case EProp::right: Sides[1] = One(T); break;
				case EProp::margin_bottom: case EProp::padding_bottom: case EProp::bottom: Sides[2] = One(T); break;
				case EProp::margin_left: case EProp::padding_left: case EProp::left: Sides[3] = One(T); break;
				case EProp::border: Edge(T, -1); break;
				case EProp::border_top: Edge(T, 0); break;
				case EProp::border_right: Edge(T, 1); break;
				case EProp::border_bottom: Edge(T, 2); break;
				case EProp::border_left: Edge(T, 3); break;
				case EProp::border_width: { FLen L[4]; Four(T, L); for (int32 I = 0; I < 4; ++I) S.Border[I] = L[I].Px; break; }
				case EProp::border_top_width: S.Border[0] = Number(T); break;
				case EProp::border_right_width: S.Border[1] = Number(T); break;
				case EProp::border_bottom_width: S.Border[2] = Number(T); break;
				case EProp::border_left_width: S.Border[3] = Number(T); break;
				case EProp::border_style: for (int32 I = 0; I < 4; ++I) { const FToken& X = T[T.Num() == 4 ? I : T.Num() > 1 ? I % 2 : 0]; S.Edge[I] = Is(X, TEXT("solid")) ? EEdge::Solid : Is(X, TEXT("none")) ? EEdge::None : EEdge::Dashed; } break;
				case EProp::border_color:
				{
					FInk C[4];
					for (int32 I = 0; I < T.Num() && I < 4; ++I) if (!Ink(T[I], C[I])) bKnown = false;
					const int32 N = T.Num();
					const FInk All[4] = {C[0], N > 1 ? C[1] : C[0], N > 2 ? C[2] : C[0], N > 3 ? C[3] : N > 1 ? C[1] : C[0]};
					for (int32 I = 0; I < 4; ++I) { S.EdgeInk[I] = All[I]; S.bEdgeInk[I] = true; }
					break;
				}
				case EProp::border_top_color: case EProp::border_right_color: case EProp::border_bottom_color: case EProp::border_left_color:
				{
					const int32 I = P == EProp::border_top_color ? 0 : P == EProp::border_right_color ? 1 : P == EProp::border_bottom_color ? 2 : 3;
					if (Ink(T[0], S.EdgeInk[I])) S.bEdgeInk[I] = true; else bKnown = false;
					break;
				}
				case EProp::border_radius:
				{
					FLen L[4];
					Four(T, L);
					for (int32 I = 0; I < 4; ++I) S.Radius[I] = L[I];
					break;
				}
				case EProp::border_collapse: S.bCollapse = Is(T[0], TEXT("collapse")); break;
				case EProp::background: Background(T); break;
				case EProp::background_color: if (!Ink(T[0], S.Back)) bKnown = false; break;
				case EProp::box_shadow: Shadows(T, S.Shadows); break;
				case EProp::opacity: S.Opacity = Number(T, 1); break;
				case EProp::z_index: S.bZ = T[0].Kind == FToken::Number; S.Z = S.bZ ? (int32)T[0].Number_ : 0; break;
				case EProp::overflow:
				{
					const auto Of = [](const FToken& X) { return Is(X, TEXT("hidden")) ? EOverflow::Hidden : Is(X, TEXT("clip")) ? EOverflow::Cut : Is(X, TEXT("auto")) || Is(X, TEXT("scroll")) ? EOverflow::Auto : EOverflow::Visible; };
					S.OverflowX = Of(T[0]);
					S.OverflowY = T.Num() > 1 ? Of(T[1]) : S.OverflowX;
					break;
				}
				case EProp::outline:
				{
					S.Outline = 0;
					S.OutlineEdge = EEdge::None;
					S.OutlineInk = S.Ink;
					for (const FToken& X : T)
					{
						if (X.Kind == FToken::Number) S.Outline = Pixels(X);
						else if (Is(X, TEXT("solid"))) S.OutlineEdge = EEdge::Solid;
						else if (Is(X, TEXT("dashed"))) S.OutlineEdge = EEdge::Dashed;
						else if (!Is(X, TEXT("none")) && !Ink(X, S.OutlineInk)) bKnown = false;
					}
					break;
				}
				case EProp::outline_offset: S.OutlineOffset = Number(T); break;
				case EProp::outline_style: S.OutlineEdge = Is(T[0], TEXT("solid")) ? EEdge::Solid : Is(T[0], TEXT("dashed")) ? EEdge::Dashed : EEdge::None; break;
				case EProp::transform:
					S.Moves.Reset();
					for (const FToken& X : T)
					{
						if (Is(X, TEXT("none"))) continue;
						if (X.Kind != FToken::Function) { bKnown = false; continue; }
						FMove M;
						FTokens A;
						for (const FToken& Y : X.Args) if (Y.Kind != FToken::Comma) A.Add(Y);
						if (!A.Num()) { bKnown = false; continue; }
						if (X.Text_.StartsWith(TEXT("translate")))
						{
							FLen L[2] = {FLen::Of(0), FLen::Of(0)};
							for (int32 I = 0; I < A.Num() && I < 2; ++I) if (!Length(A[I], L[I])) bKnown = false;
							M.X = X.Text_ == TEXT("translateY") ? FLen::Of(0) : L[0];
							M.Y = X.Text_ == TEXT("translateY") ? L[0] : L[1];
						}
						else if (X.Text_ == TEXT("scale")) { M.Kind = FMove::Scale; M.A = A[0].Number_; M.B = A.Num() > 1 ? A[1].Number_ : M.A; }
						else if (X.Text_ == TEXT("rotate")) { M.Kind = FMove::Rotate; M.A = A[0].Number_; }
						else bKnown = false;
						S.Moves.Add(M);
					}
					break;
				case EProp::transform_origin: { FLen L; if (Length(T[0], L)) S.OriginX = L; if (T.Num() > 1 && Length(T[1], L)) S.OriginY = L; break; }
				case EProp::filter:
					S.Filters.Reset();
					for (const FToken& X : T)
					{
						if (Is(X, TEXT("none"))) continue;
						if (X.Kind != FToken::Function) { bKnown = false; continue; }
						FFilter F;
						if (X.Text_ == TEXT("drop-shadow")) F.Shadow = Shadow(X.Args);
						else
						{
							F.Kind = X.Text_ == TEXT("saturate") ? FFilter::Saturate : X.Text_ == TEXT("brightness") ? FFilter::Brightness : X.Text_ == TEXT("grayscale") ? FFilter::Grayscale : FFilter::Blur;
							F.Amount = Number(X.Args, 1);
						}
						S.Filters.Add(F);
					}
					break;
				case EProp::clip_path:
					S.Clip = 0;
					S.ClipPoints.Reset();
					if (T[0].Kind == FToken::Function && T[0].Text_ == TEXT("inset")) S.Clip = 1;
					else if (T[0].Kind == FToken::Function && T[0].Text_ == TEXT("polygon"))
					{
						S.Clip = 2;
						TArray<FLen> L;
						for (const FToken& X : T[0].Args) if (FLen V; X.Kind != FToken::Comma && Length(X, V)) L.Add(V);
						for (int32 I = 0; I + 1 < L.Num(); I += 2) S.ClipPoints.Emplace(L[I], L[I + 1]);
					}
					else if (!Is(T[0], TEXT("none"))) bKnown = false;
					break;

				// flex, grid and columns
				case EProp::flex_direction: S.bColumn = T[0].Text_.StartsWith(TEXT("column")); S.bReverse = T[0].Text_.EndsWith(TEXT("reverse")); break;
				case EProp::flex_wrap: S.bWrap = Is(T[0], TEXT("wrap")); break;
				case EProp::flex:
					if (Is(T[0], TEXT("none"))) { S.Grow = S.Shrink = 0; S.Basis = FLen(); }
					else if (T[0].Kind == FToken::Number)
					{
						S.Grow = T[0].Number_;
						S.Shrink = 1;
						S.Basis = FLen::Of(0, 0);
						for (int32 I = 1; I < T.Num(); ++I) if (T[I].Kind == FToken::Number && T[I].Unit == 0 && I == 1) S.Shrink = T[I].Number_; else if (!Length(T[I], S.Basis)) bKnown = false;
					}
					else bKnown = false;
					break;
				case EProp::order: S.Order = (int32)Number(T); break;
				case EProp::gap: S.GapY = Number(T); S.GapX = T.Num() > 1 ? Pixels(T[1]) : S.GapY; break;
				case EProp::column_gap: S.GapX = Number(T); break;
				case EProp::row_gap: S.GapY = Number(T); break;
				case EProp::align_items: S.AlignItems = PlaceOf(T); break;
				case EProp::align_self: S.AlignSelf = PlaceOf(T); S.bAlignSelf = S.AlignSelf != EPlace::Normal; break;
				case EProp::align_content: S.AlignContent = PlaceOf(T); break;
				case EProp::justify_items: S.JustifyItems = PlaceOf(T); break;
				case EProp::justify_self: S.JustifySelf = PlaceOf(T); S.bJustifySelf = S.JustifySelf != EPlace::Normal; break;
				case EProp::justify_content: S.JustifyContent = PlaceOf(T); break;
				case EProp::place_items: S.AlignItems = S.JustifyItems = PlaceOf(T); break;
				case EProp::grid_template_columns: S.Columns = FTracks(); Tracks(T, S.Columns); break;
				case EProp::grid_template_rows: S.Rows = FTracks(); Tracks(T, S.Rows); break;
				case EProp::grid_column: S.Column = Place(T); break;
				case EProp::grid_row: S.Row = Place(T); break;
				case EProp::columns: for (const FToken& X : T) if (X.Kind == FToken::Number) { if (X.Unit) S.PaperWidth = X.Number_; else S.PaperColumns = (int32)X.Number_; } break;
				case EProp::break_inside: S.bKeepTogether = Is(T[0], TEXT("avoid")); break;

				case EProp::vertical_align:
					S.Vertical = Is(T[0], TEXT("middle")) ? 1 : Is(T[0], TEXT("bottom")) || Is(T[0], TEXT("text-bottom")) ? 2 : Is(T[0], TEXT("top")) ? 3 : T[0].Kind == FToken::Number ? 4 : 0;
					S.Raise = T[0].Kind == FToken::Number ? Pixels(T[0]) : 0;
					break;
				case EProp::field_sizing: S.bFieldSizing = Is(T[0], TEXT("content")); break;
				case EProp::container: S.Container = FStr::Intern(T[0].Text_); break;
				case EProp::content: S.bContent = !T.Num() || T[0].Kind == FToken::Text; S.Content = T.Num() ? T[0].Text_ : FString(); break;
				case EProp::transition: Transition(T); break;
				case EProp::animation: Animation(T); break;
				case EProp::animation_delay: for (FPlay& Play : S.Plays) Play.Delay = Number(T); break;
				default: bKnown = false;
				}
			}

			void Inherit(EProp P)
			{
				switch (P)
				{
				case EProp::font: S.Font = Parent.Font; S.Leading = Parent.Leading; break;
				case EProp::font_family: S.Font.Family = Parent.Font.Family; break;
				case EProp::font_size: S.Font.Size = Parent.Font.Size; break;
				case EProp::font_weight: S.Font.Weight = Parent.Font.Weight; break;
				case EProp::line_height: S.Leading = Parent.Leading; break;
				case EProp::color: S.Ink = Parent.Ink; break;
				case EProp::cursor: S.Cursor = Parent.Cursor; break;
				case EProp::text_align: S.TextAlign = Parent.TextAlign; break;
				case EProp::border_radius: for (int32 I = 0; I < 4; ++I) S.Radius[I] = Parent.Radius[I]; break;
				case EProp::background: S.Back = Parent.Back; S.Layers = Parent.Layers; break;
				case EProp::border_color: for (int32 I = 0; I < 4; ++I) { S.EdgeInk[I] = Parent.EdgeInk[I]; S.bEdgeInk[I] = Parent.bEdgeInk[I]; } break;
				default: bKnown = false;
				}
			}
		};

		/** Replaces each var() by what the name stands for. */
		FString Substitute(FStringView Value, TFunctionRef<const FString*(FStr*)> Find)
		{
			FString Out;
			int32 At = 0;
			while (true)
			{
				const int32 Found = Value.Find(TEXT("var("), At, ESearchCase::CaseSensitive);
				if (Found < 0) { Out += Value.Mid(At); return Out; }
				Out += Value.Mid(At, Found - At);
				int32 End = Found + 4, Depth = 1, Comma = -1;
				for (; End < Value.Len(); ++End)
				{
					if (Value[End] == '(') ++Depth;
					else if (Value[End] == ')' && --Depth == 0) break;
					else if (Value[End] == ',' && Depth == 1 && Comma < 0) Comma = End;
				}
				const FStringView Name = Value.Mid(Found + 4, (Comma < 0 ? End : Comma) - Found - 4).TrimStartAndEnd();
				if (const FString* Got = Find(TRef<FStr>(FStr::Intern(Name)))) Out += *Got;
				else if (Comma >= 0) Out += Substitute(Value.Mid(Comma + 1, End - Comma - 1), Find);
				At = FMath::Min(End + 1, Value.Len());
			}
		}
	}

	TSet<FString>& UnknownStyles()
	{
		static TSet<FString> Set;
		return Set;
	}

	void FSheet::Apply(FStyle& Style, const TArray<FDecl>& Decls, const FStyle& Parent, const FView& View) const
	{
		TArray<const FDecl*> List;
		for (const FDecl& D : Decls) List.Add(&D);
		FSetter Set{Style, Parent, View};
		for (const bool bEarly : {true, false})
			for (const FDecl* D : List)
				if (D->Prop != EProp::None && D->Prop != EProp::Custom && FSetter::IsEarly(D->Prop) == bEarly)
					Set.Put(D->Prop, *Tokenize(D->bVar ? FStringView(Substitute(D->Value, [&](FStr* Name) { return Style.Vars ? Style.Vars->Find(Name) : nullptr; })) : FStringView(D->Value)));
	}

	// ---- reading a sheet ----
	void FSheet::ParseDecls(FStringView Text, TArray<FDecl>& Out)
	{
		for (int32 At = 0; At < Text.Len();)
		{
			int32 End = At, Depth = 0, Colon = -1;
			TCHAR Quote = 0;
			for (; End < Text.Len(); ++End)
			{
				const TCHAR C = Text[End];
				if (Quote) { if (C == Quote) Quote = 0; continue; }
				if (C == '\'' || C == '"') Quote = C;
				else if (C == '(') ++Depth;
				else if (C == ')') --Depth;
				else if (C == ':' && Colon < 0) Colon = End;
				else if (C == ';' && Depth <= 0) break;
			}
			if (Colon > 0)
			{
				const FStringView Name = Text.Mid(At, Colon - At).TrimStartAndEnd();
				FStringView Value = Text.Mid(Colon + 1, End - Colon - 1).TrimStartAndEnd();
				FDecl D;
				if (Value.EndsWith(TEXT("!important"))) { D.bImportant = true; Value = Value.LeftChop(10).TrimEnd(); }
				if (Name.StartsWith(TEXT("--"))) { D.Prop = EProp::Custom; D.Custom = FStr::Intern(Name); }
				else D.Prop = PropOf(Name);
				D.Value = Value;
				D.bVar = D.Value.Contains(TEXT("var("), ESearchCase::CaseSensitive);
				if (D.Prop != EProp::None) Out.Add(MoveTemp(D));
				else if (!Name.StartsWith(TEXT("-webkit-")) && Name != TEXT("color-scheme") && Name != TEXT("touch-action") && Name != TEXT("resize") && Name != TEXT("will-change") && Name != TEXT("tab-size") && Name != TEXT("list-style") && Name != TEXT("accent-color"))
					UnknownStyles().Add(FString(Name));
			}
			At = End + 1;
		}
	}

	static bool ParseSimple(FStringView S, int32& At, TArray<FSimple>& Out, int32& Weight, EPseudo& Pseudo)
	{
		const auto Name = [&]
		{
			const int32 From = At;
			while (At < S.Len() && (FChar::IsAlnum(S[At]) || S[At] == '-' || S[At] == '_')) ++At;
			return S.Mid(From, At - From);
		};
		const TCHAR C = S[At];
		FSimple X;
		if (C == '*') { ++At; return true; }
		if (C == '.') { ++At; X.Kind = FSimple::Class; X.Name = FStr::Intern(Name()); Weight += 100; }
		else if (C == '#') { ++At; X.Kind = FSimple::Id; X.Name = FStr::Intern(Name()); Weight += 10000; }
		else if (C == '[')
		{
			++At;
			X.Kind = FSimple::Attr;
			X.Name = FStr::Intern(Name());
			if (S[At] == '=')
			{
				++At;
				X.bValue = true;
				const int32 From = At;
				while (At < S.Len() && S[At] != ']') ++At;
				X.Value = FString(S.Mid(From, At - From)).TrimQuotes();
			}
			++At;
			Weight += 100;
		}
		else if (C == ':')
		{
			++At;
			const bool bTwo = At < S.Len() && S[At] == ':';
			if (bTwo) ++At;
			const FStringView N = Name();
			const auto Is = [&](const TCHAR* Text) { return N == Text; };
			if (Is(TEXT("before"))) { Pseudo = EPseudo::Before; ++Weight; return true; }
			if (Is(TEXT("after"))) { Pseudo = EPseudo::After; ++Weight; return true; }
			if (Is(TEXT("placeholder"))) { Pseudo = EPseudo::Placeholder; ++Weight; return true; }
			if (Is(TEXT("selection"))) { Pseudo = EPseudo::Selection; ++Weight; return true; }
			static const TPair<const TCHAR*, FSimple::EKind> Kinds[] = {{TEXT("first-child"), FSimple::First}, {TEXT("last-child"), FSimple::Last}, {TEXT("last-of-type"), FSimple::LastOfType}, {TEXT("hover"), FSimple::Hover}, {TEXT("focus"), FSimple::Focus},
				{TEXT("focus-visible"), FSimple::FocusVisible}, {TEXT("focus-within"), FSimple::FocusWithin}, {TEXT("active"), FSimple::Active}, {TEXT("disabled"), FSimple::Disabled}, {TEXT("root"), FSimple::Root}, {TEXT("not"), FSimple::Not}, {TEXT("has"), FSimple::Has}};
			bool bKnown = false;
			for (const auto& K : Kinds) if (Is(K.Key)) { X.Kind = K.Value; bKnown = true; }
			if (!bKnown) return false;
			if (X.Kind == FSimple::Not || X.Kind == FSimple::Has)
			{
				++At;
				EPseudo None = EPseudo::None;
				while (At < S.Len() && S[At] != ')') if (!ParseSimple(S, At, X.Inner, Weight, None)) return false;
				++At;
			}
			else Weight += 100;
		}
		else
		{
			const FStringView N = Name();
			if (N.IsEmpty()) return false;
			X.Kind = FSimple::Tag;
			X.Name = FStr::Intern(N);
			++Weight;
		}
		Out.Add(MoveTemp(X));
		return true;
	}

	bool ParseSelectors(FStringView Text, TArray<FSelector>& Out)
	{
		int32 At = 0;
		while (At < Text.Len())
		{
			FSelector S;
			TArray<FCompound> Chain;
			TCHAR Link = 0;
			while (At < Text.Len() && Text[At] != ',')
			{
				if (FChar::IsWhitespace(Text[At])) { if (!Link && Chain.Num()) Link = ' '; ++At; continue; }
				if (Text[At] == '>' || Text[At] == '+' || Text[At] == '~') { Link = Text[At++]; continue; }
				FCompound C;
				C.Link = Link;
				Link = 0;
				while (At < Text.Len() && Text[At] != ',' && !FChar::IsWhitespace(Text[At]) && Text[At] != '>' && Text[At] != '+' && Text[At] != '~') if (!ParseSimple(Text, At, C.Parts, S.Weight, S.Pseudo)) return false;
				Chain.Add(MoveTemp(C));
			}
			++At;
			if (!Chain.Num()) continue;
			for (int32 I = Chain.Num() - 1; I >= 0; --I) S.Chain.Add(MoveTemp(Chain[I]));
			Out.Add(MoveTemp(S));
		}
		return Out.Num() > 0;
	}

	static bool MatchesSimple(const FElement& E, const FSimple& S);

	static bool MatchesAll(const FElement& E, const TArray<FSimple>& Parts)
	{
		for (const FSimple& P : Parts) if (!MatchesSimple(E, P)) return false;
		return true;
	}

	static bool HasInside(const FElement& E, const TArray<FSimple>& Parts)
	{
		for (const FNode* N = E.First; N; N = N->Next) if (const FElement* C = N->Element()) if (MatchesAll(*C, Parts) || HasInside(*C, Parts)) return true;
		return false;
	}

	static bool MatchesSimple(const FElement& E, const FSimple& S)
	{
		switch (S.Kind)
		{
		case FSimple::Tag: return E.Tag == S.Name;
		case FSimple::Id: return E.Id == S.Name;
		case FSimple::Class: return E.HasClass(S.Name);
		case FSimple::Attr: { const FStr* const V = E.Attr(S.Name); return V && (!S.bValue || SameText(V->View(), S.Value)); }
		case FSimple::First: return !E.Beside(-1);
		case FSimple::Last: return !E.Beside(1);
		case FSimple::LastOfType: for (const FElement* N = E.Beside(1); N; N = N->Beside(1)) if (N->Tag == E.Tag) return false; return true;
		case FSimple::Hover: return E.bHover;
		case FSimple::Focus: return E.bFocus;
		case FSimple::FocusVisible: return E.bFocus && E.bFocusSeen;
		case FSimple::FocusWithin: return E.bFocusIn;
		case FSimple::Active: return E.bActive;
		case FSimple::Disabled: return E.bDisabled;
		case FSimple::Root: return E.IsRoot();
		case FSimple::Not: return !MatchesAll(E, S.Inner);
		case FSimple::Has: return HasInside(E, S.Inner);
		default: return false;
		}
	}

	static bool MatchesFrom(const FElement& E, const FSelector& S, int32 At)
	{
		if (!MatchesAll(E, S.Chain[At].Parts)) return false;
		if (At + 1 == S.Chain.Num()) return true;
		switch (S.Chain[At].Link)
		{
		case '>': return E.Parent && MatchesFrom(*E.Parent, S, At + 1);
		case '+': { const FElement* const B = E.Beside(-1); return B && MatchesFrom(*B, S, At + 1); }
		case '~': for (const FElement* B = E.Beside(-1); B; B = B->Beside(-1)) if (MatchesFrom(*B, S, At + 1)) return true; return false;
		default: for (const FElement* U = E.Parent; U; U = U->Parent) if (MatchesFrom(*U, S, At + 1)) return true; return false;
		}
	}

	bool Matches(const FElement& Element, const FSelector& Selector)
	{
		return MatchesFrom(Element, Selector, 0);
	}

	void FSheet::Read(FStringView Css, float Window, float Around, FStr* Container, bool bReduced)
	{
		int32 At = 0;
		while (At < Css.Len())
		{
			while (At < Css.Len() && FChar::IsWhitespace(Css[At])) ++At;
			int32 Open = At;
			while (Open < Css.Len() && Css[Open] != '{') ++Open;
			if (Open >= Css.Len()) return;
			int32 End = Open + 1;
			for (int32 Depth = 1; End < Css.Len(); ++End) { if (Css[End] == '{') ++Depth; else if (Css[End] == '}' && --Depth == 0) break; }
			const FStringView Head = Css.Mid(At, Open - At).TrimStartAndEnd(), Body = Css.Mid(Open + 1, End - Open - 1);
			At = End + 1;
			if (Head.StartsWith(TEXT("@")))
			{
				float Limit = MAX_flt;
				if (const int32 Max = Head.Find(TEXT("max-width:")); Max >= 0) Limit = FCString::Atof(*FString(Head.Mid(Max + 10)));
				if (Head.StartsWith(TEXT("@keyframes")))
				{
					TArray<FFrame>& Frames = Keyframes.Add(FStr::Intern(Head.Mid(10).TrimStartAndEnd()));
					FStr::Intern(Head.Mid(10).TrimStartAndEnd())->AddRef();
					for (int32 B = 0; B < Body.Len();)
					{
						int32 O = B;
						while (O < Body.Len() && Body[O] != '{') ++O;
						int32 C = O;
						while (C < Body.Len() && Body[C] != '}') ++C;
						if (O >= Body.Len()) break;
						const FStringView Name = Body.Mid(B, O - B).TrimStartAndEnd();
						FFrame& F = Frames.AddDefaulted_GetRef();
						F.At = Name == TEXT("from") ? 0 : Name == TEXT("to") ? 1 : FCString::Atof(*FString(Name)) / 100;
						ParseDecls(Body.Mid(O + 1, C - O - 1), F.Decls);
						B = C + 1;
					}
				}
				else if (Head.StartsWith(TEXT("@container")))
				{
					FStringView Name = Head.Mid(10).TrimStart();
					int32 Space = 0;
					while (Space < Name.Len() && !FChar::IsWhitespace(Name[Space])) ++Space;
					FStr* const Atom = FStr::Intern(Name.Left(Space));
					Atom->AddRef();
					Read(Body, Window, Limit, Atom, bReduced);
				}
				else Read(Body, FMath::Min(Window, Limit), Around, Container, bReduced || Head.Contains(TEXT("prefers-reduced-motion")));
				continue;
			}
			TArray<FSelector> Selectors;
			if (!ParseSelectors(Head, Selectors)) { UnknownStyles().Add(FString(Head)); continue; }
			const int32 Block = Blocks.AddDefaulted();
			ParseDecls(Body, Blocks[Block]);
			for (FSelector& S : Selectors)
			{
				const int32 Index = Rules.AddDefaulted();
				FRule& R = Rules[Index];
				bPseudo[(int32)S.Pseudo] = true;
				R.Selector = MoveTemp(S);
				R.Block = Block;
				R.Order = Index;
				R.Window = Window;
				R.Around = Around;
				R.Container = Container;
				OnlyReduced.Add(bReduced);
			}
		}
	}

	void FSheet::Load(const FString& Css)
	{
		FString Clean;
		Clean.Reserve(Css.Len());
		for (int32 At = 0; At < Css.Len(); ++At)
		{
			if (Css[At] == '/' && At + 1 < Css.Len() && Css[At + 1] == '*') { At = Css.Find(TEXT("*/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 2); if (At < 0) break; ++At; continue; }
			Clean.AppendChar(Css[At]);
		}
		Read(BrowserRules, MAX_flt, MAX_flt, nullptr, false);
		for (FRule& R : Rules) R.Selector.Weight -= 100000000; // below everything that the page says
		Read(Clean, MAX_flt, MAX_flt, nullptr, false);
		for (int32 Index = 0; Index < Rules.Num(); ++Index)
		{
			const FSelector& S = Rules[Index].Selector;
			const FSimple* Key = nullptr;
			for (const FSimple& P : S.Chain[0].Parts) if (P.Kind == FSimple::Id || P.Kind == FSimple::Class && (!Key || Key->Kind != FSimple::Id) || P.Kind == FSimple::Tag && !Key) Key = &P;
			FBuckets& B = Buckets[(int32)S.Pseudo];
			(!Key ? B.Everywhere : Key->Kind == FSimple::Id ? B.ById.FindOrAdd(Key->Name) : Key->Kind == FSimple::Class ? B.ByClass.FindOrAdd(Key->Name) : B.ByTag.FindOrAdd(Key->Name)).Add(Index);
			for (const FCompound& C : S.Chain) if (C.Parts.ContainsByPredicate([](const FSimple& P) { return P.Kind == FSimple::Hover; })) Hovering.Add(&C);
		}
	}

	bool FSheet::ReactsToHover(const FElement& Element) const
	{
		for (const FCompound* C : Hovering)
		{
			bool bAll = true;
			for (const FSimple& P : C->Parts) if (P.Kind != FSimple::Hover && P.Kind != FSimple::Active && !MatchesSimple(Element, P)) { bAll = false; break; }
			if (bAll) return true;
		}
		return false;
	}

	void FSheet::Collect(const FElement& Element, EPseudo Pseudo, const FView& View, TArray<int32, TInlineAllocator<64>>& Out) const
	{
		const auto Look = [&](const TArray<int32>* List)
		{
			if (!List) return;
			for (const int32 Index : *List)
			{
				const FRule& R = Rules[Index];
				if (R.Window < View.Width || OnlyReduced[Index] && !View.bReduced) continue;
				if (R.Container)
				{
					const FElement* Up = Element.Parent;
					while (Up && !(Up->Style && Up->Style->Container == R.Container)) Up = Up->Parent;
					if (!Up || Up->InnerWidth() > R.Around) continue;
				}
				if (Matches(Element, R.Selector)) Out.Add(Index);
			}
		};
		const FBuckets& B = Buckets[(int32)Pseudo];
		for (const TRef<FStr>& C : Element.Classes) Look(B.ByClass.Find(C.Get()));
		Look(B.ByTag.Find(Element.Tag.Get()));
		if (Element.Id) Look(B.ById.Find(Element.Id.Get()));
		Look(&B.Everywhere);
		Out.Sort([this](int32 A, int32 B) { const int32 Wa = Rules[A].Selector.Weight, Wb = Rules[B].Selector.Weight; return Wa != Wb ? Wa < Wb : Rules[A].Order < Rules[B].Order; });
	}

	TSharedRef<const FStyle> FSheet::Compute(const FElement& Element, const TSharedPtr<const FStyle>& Parent, EPseudo Pseudo, const FView& View)
	{
		TArray<int32, TInlineAllocator<64>> Found;
		Collect(Element, Pseudo, View, Found);
		static const FString NoText;
		const FString& Own = Pseudo == EPseudo::None ? Element.OwnStyle() : NoText;
		uint32 Hash = HashCombineFast(PointerHash(Parent.Get()), (uint32)Pseudo);
		for (const int32 R : Found) Hash = HashCombineFast(Hash, R);
		if (!Own.IsEmpty()) Hash = HashCombineFast(Hash, FCrc::MemCrc32(*Own, Own.Len() * sizeof(TCHAR)));
		for (auto It = Shared.CreateConstKeyIterator(Hash); It; ++It)
			if (It.Value().Parent == Parent && It.Value().Rules.Num() == Found.Num() && FMemory::Memcmp(It.Value().Rules.GetData(), Found.GetData(), Found.Num() * sizeof(int32)) == 0 && It.Value().Inline.Equals(Own, ESearchCase::CaseSensitive)) return It.Value().Style;

		const TSharedRef<FStyle> New = MakeShared<FStyle>();
		static const FStyle Start;
		const FStyle& Up = Parent ? *Parent : Start;
		FStyle::Inherit(*New, Up);
		TArray<const FDecl*> List;
		TArray<FDecl> Attributes;
		if (Pseudo == EPseudo::None) Element.DrawingAttributes(Attributes);
		for (const FDecl& D : Attributes) List.Add(&D);
		for (const int32 R : Found) for (const FDecl& D : Blocks[Rules[R].Block]) if (!D.bImportant) List.Add(&D);
		if (Pseudo == EPseudo::None) for (const FDecl& D : Element.Inline) List.Add(&D);
		for (const int32 R : Found) for (const FDecl& D : Blocks[Rules[R].Block]) if (D.bImportant) List.Add(&D);

		TArray<TPair<FStr*, const FString*>> Raw;
		for (const FDecl* D : List) if (D->Prop == EProp::Custom) Raw.Emplace(D->Custom.Get(), &D->Value);
		if (Raw.Num())
		{
			const TSharedRef<FVars> Vars = MakeShared<FVars>();
			Vars->Up = Up.Vars;
			TFunction<FString(FStringView, int32)> Resolve = [&](FStringView Value, int32 Depth)
			{
				TArray<TUniquePtr<FString>> Keep;
				return Substitute(Value, [&](FStr* Name) -> const FString*
				{
					for (int32 I = Raw.Num() - 1; I >= 0 && Depth < 8; --I) if (Raw[I].Key == Name) return Keep.Add_GetRef(MakeUnique<FString>(Resolve(*Raw[I].Value, Depth + 1))).Get();
					return Up.Vars ? Up.Vars->Find(Name) : nullptr;
				});
			};
			for (int32 I = Raw.Num() - 1; I >= 0; --I)
				if (!Vars->Own.ContainsByPredicate([&](const TPair<FStr*, FString>& O) { return O.Key == Raw[I].Key; })) Vars->Own.Emplace(Raw[I].Key, Resolve(*Raw[I].Value, 0));
			New->Vars = Vars;
		}
		FSetter Set{*New, Up, View};
		for (const bool bEarly : {true, false})
			for (const FDecl* D : List)
			{
				if (D->Prop == EProp::Custom || FSetter::IsEarly(D->Prop) != bEarly) continue;
				Set.bKnown = true;
				if (D->bVar)
				{
					const FString Value = Substitute(D->Value, [&](FStr* Name) { return New->Vars ? New->Vars->Find(Name) : nullptr; });
					Set.Put(D->Prop, *Tokenize(Value));
				}
				else
				{
					if (!D->Tokens) D->Tokens = Tokenize(D->Value);
					Set.Put(D->Prop, *D->Tokens);
				}
				if (!Set.bKnown) UnknownStyles().Add(FString::Printf(TEXT("%d: %s"), (int32)D->Prop, *D->Value));
			}
		// What a box is depends on where it stands.
		if (New->Position == EPosition::Absolute || New->Position == EPosition::Fixed || Up.Display == EDisplay::Flex || Up.Display == EDisplay::InlineFlex || Up.Display == EDisplay::Grid || Up.Display == EDisplay::InlineGrid)
		{
			if (New->Display == EDisplay::Inline || New->Display == EDisplay::InlineBlock) New->Display = EDisplay::Block;
			else if (New->Display == EDisplay::InlineFlex) New->Display = EDisplay::Flex;
			else if (New->Display == EDisplay::InlineGrid) New->Display = EDisplay::Grid;
		}
		for (int32 I = 0; I < 4; ++I) if (New->Edge[I] == EEdge::None) New->Border[I] = 0; else if (New->Border[I] > 0) New->Border[I] = New->Border[I] < 1 ? 1 : FMath::FloorToFloat(New->Border[I]);
		if (New->OverflowX == EOverflow::Visible && New->OverflowY != EOverflow::Visible) New->OverflowX = EOverflow::Auto;
		if (New->OverflowY == EOverflow::Visible && New->OverflowX != EOverflow::Visible) New->OverflowY = EOverflow::Auto;
		if (Shared.Num() > 12000) Shared.Empty();
		Shared.Add(Hash, FShare{TArray<int32>(Found), Parent, Own, New});
		return New;
	}
}
