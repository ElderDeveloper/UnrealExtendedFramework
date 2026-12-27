// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGCanvas.h"

namespace ESG::Page
{
	namespace
	{
		void Curve(TArray<FVector2f>& Out, FVector2f A, FVector2f B, FVector2f C, FVector2f D, float Fine)
		{
			const float Bend = FMath::Max((A - 2 * B + C).Size(), (B - 2 * C + D).Size());
			const int32 Num = FMath::Clamp(FMath::CeilToInt(FMath::Sqrt(.75f * Bend / FMath::Max(Fine, 1e-5f))), 1, 64);
			for (int32 I = 1; I <= Num; ++I)
			{
				const float T = (float)I / Num, U = 1 - T;
				Out.Add(A * (U * U * U) + B * (3 * U * U * T) + C * (3 * U * T * T) + D * (T * T * T));
			}
		}

		/** An arc of an ellipse as SVG describes it, from here to there. */
		void Arc(TArray<FVector2f>& Out, FVector2f From, float Rx, float Ry, float Tilt, bool bLarge, bool bSweep, FVector2f To, float Fine)
		{
			Rx = FMath::Abs(Rx);
			Ry = FMath::Abs(Ry);
			if (Rx < 1e-6f || Ry < 1e-6f || From.Equals(To, 1e-6f)) { Out.Add(To); return; }
			const float Phi = FMath::DegreesToRadians(Tilt), Cos = FMath::Cos(Phi), Sin = FMath::Sin(Phi);
			const FVector2f Half = (From - To) / 2, P(Cos * Half.X + Sin * Half.Y, -Sin * Half.X + Cos * Half.Y);
			const float Big = P.X * P.X / (Rx * Rx) + P.Y * P.Y / (Ry * Ry);
			if (Big > 1) { Rx *= FMath::Sqrt(Big); Ry *= FMath::Sqrt(Big); }
			const float A = Rx * Rx * P.Y * P.Y + Ry * Ry * P.X * P.X;
			const float K = (bLarge == bSweep ? -1 : 1) * FMath::Sqrt(FMath::Max(0.f, (Rx * Rx * Ry * Ry - A) / A));
			const FVector2f C(K * Rx * P.Y / Ry, -K * Ry * P.X / Rx), Centre(Cos * C.X - Sin * C.Y + (From.X + To.X) / 2, Sin * C.X + Cos * C.Y + (From.Y + To.Y) / 2);
			const float Begin = FMath::Atan2((P.Y - C.Y) / Ry, (P.X - C.X) / Rx);
			float Way = FMath::Atan2((-P.Y - C.Y) / Ry, (-P.X - C.X) / Rx) - Begin;
			if (bSweep && Way < 0) Way += UE_TWO_PI; else if (!bSweep && Way > 0) Way -= UE_TWO_PI;
			const float R = FMath::Max(Rx, Ry);
			const int32 Num = FMath::Clamp(FMath::CeilToInt(FMath::Abs(Way) / FMath::Max(.05f, 2 * FMath::Acos(1 - FMath::Min(.5f, Fine / R)))), 1, 96);
			for (int32 I = 1; I <= Num; ++I)
			{
				const float T = Begin + Way * I / Num, X = Rx * FMath::Cos(T), Y = Ry * FMath::Sin(T);
				Out.Add(I == Num ? To : FVector2f(Centre.X + Cos * X - Sin * Y, Centre.Y + Sin * X + Cos * Y));
			}
		}
	}

	void FOutline::ReadPath(FStringView D, float Fine)
	{
		int32 At = 0;
		const auto Skip = [&] { while (At < D.Len() && (FChar::IsWhitespace(D[At]) || D[At] == ',')) ++At; };
		const auto Number = [&](float& Out)
		{
			Skip();
			int32 End = At;
			if (End < D.Len() && (D[End] == '-' || D[End] == '+')) ++End;
			bool bDot = false, bAny = false;
			while (End < D.Len() && (FChar::IsDigit(D[End]) || D[End] == '.' && !bDot)) { bDot |= D[End] == '.'; bAny |= FChar::IsDigit(D[End]); ++End; }
			if (!bAny) return false;
			if (End < D.Len() && (D[End] == 'e' || D[End] == 'E')) { int32 E = End + 1; if (E < D.Len() && (D[E] == '-' || D[E] == '+')) ++E; if (E < D.Len() && FChar::IsDigit(D[E])) { while (E < D.Len() && FChar::IsDigit(D[E])) ++E; End = E; } }
			TCHAR Buffer[40];
			const int32 Len = FMath::Min(End - At, 39);
			FMemory::Memcpy(Buffer, D.GetData() + At, Len * sizeof(TCHAR));
			Buffer[Len] = 0;
			Out = FCString::Atof(Buffer);
			At = End;
			return true;
		};
		const auto Flag = [&](float& Out) { Skip(); if (At >= D.Len() || D[At] != '0' && D[At] != '1') return false; Out = D[At++] - '0'; return true; };
		FVector2f Now(0, 0), Start(0, 0), Hand(0, 0);
		TCHAR Command = 0, Before = 0;
		FLine* L = nullptr;
		const auto Open = [&]() -> TArray<FVector2f>& { if (!L) { L = &Lines.AddDefaulted_GetRef(); L->Points.Add(Now); Start = Now; } return L->Points; };
		while (true)
		{
			Skip();
			if (At >= D.Len()) break;
			if (FChar::IsAlpha(D[At])) Command = D[At++];
			else if (!Command) break;
			const bool bRelative = FChar::IsLower(Command);
			const FVector2f Base = bRelative ? Now : FVector2f::ZeroVector;
			const TCHAR C = FChar::ToUpper(Command);
			float V[7];
			const auto Take = [&](int32 Num) { for (int32 I = 0; I < Num; ++I) if (!Number(V[I])) return false; return true; };
			if (C == 'Z') { if (L) { L->bClosed = true; Now = Start; L = nullptr; } Before = C; Command = 0; continue; }
			if (C == 'M') { if (!Take(2)) break; Now = Base + FVector2f(V[0], V[1]); L = nullptr; Open(); Command = bRelative ? 'l' : 'L'; }
			else if (C == 'L') { if (!Take(2)) break; Open(); Now = Base + FVector2f(V[0], V[1]); L->Points.Add(Now); }
			else if (C == 'H') { if (!Take(1)) break; Open(); Now.X = Base.X + V[0]; L->Points.Add(Now); }
			else if (C == 'V') { if (!Take(1)) break; Open(); Now.Y = Base.Y + V[0]; L->Points.Add(Now); }
			else if (C == 'C') { if (!Take(6)) break; const FVector2f E = Base + FVector2f(V[4], V[5]); Hand = Base + FVector2f(V[2], V[3]); Curve(Open(), Now, Base + FVector2f(V[0], V[1]), Hand, E, Fine); Now = E; }
			else if (C == 'S') { if (!Take(4)) break; const FVector2f First = Before == 'C' || Before == 'S' ? 2 * Now - Hand : Now, E = Base + FVector2f(V[2], V[3]); Hand = Base + FVector2f(V[0], V[1]); Curve(Open(), Now, First, Hand, E, Fine); Now = E; }
			else if (C == 'Q' || C == 'T')
			{
				if (!Take(C == 'Q' ? 4 : 2)) break;
				const FVector2f E = Base + (C == 'Q' ? FVector2f(V[2], V[3]) : FVector2f(V[0], V[1]));
				Hand = C == 'Q' ? Base + FVector2f(V[0], V[1]) : Before == 'Q' || Before == 'T' ? 2 * Now - Hand : Now;
				Curve(Open(), Now, Now + (Hand - Now) * (2.f / 3), E + (Hand - E) * (2.f / 3), E, Fine);
				Now = E;
			}
			else if (C == 'A')
			{
				if (!Take(3) || !Flag(V[3]) || !Flag(V[4]) || !Number(V[5]) || !Number(V[6])) break;
				const FVector2f E = Base + FVector2f(V[5], V[6]);
				Arc(Open(), Now, V[0], V[1], V[2], V[3] != 0, V[4] != 0, E, Fine);
				Now = E;
			}
			else break;
			Before = C;
		}
	}

	void FOutline::AddEllipse(float Cx, float Cy, float Rx, float Ry, float Fine)
	{
		if (Rx <= 0 || Ry <= 0) return;
		FLine& L = Lines.AddDefaulted_GetRef();
		L.bClosed = true;
		const int32 Num = FMath::Clamp(FMath::CeilToInt(UE_TWO_PI / (2 * FMath::Acos(1 - FMath::Min(.5f, Fine / FMath::Max(Rx, Ry))))), 12, 128);
		for (int32 I = 0; I < Num; ++I) L.Points.Add(FVector2f(Cx + Rx * FMath::Cos(UE_TWO_PI * I / Num), Cy + Ry * FMath::Sin(UE_TWO_PI * I / Num)));
	}

	void FOutline::AddBox(float X, float Y, float W, float H, float Rx, float Ry, float Fine)
	{
		if (W <= 0 || H <= 0) return;
		Rx = FMath::Min(Rx, W / 2);
		Ry = FMath::Min(Ry, H / 2);
		FLine& L = Lines.AddDefaulted_GetRef();
		L.bClosed = true;
		if (Rx <= 0 || Ry <= 0) { L.Points = {FVector2f(X, Y), FVector2f(X + W, Y), FVector2f(X + W, Y + H), FVector2f(X, Y + H)}; return; }
		const int32 Num = FMath::Clamp(FMath::CeilToInt(UE_HALF_PI / (2 * FMath::Acos(1 - FMath::Min(.5f, Fine / FMath::Max(Rx, Ry))))), 2, 24);
		const FVector2f C[4] = {FVector2f(X + W - Rx, Y + Ry), FVector2f(X + W - Rx, Y + H - Ry), FVector2f(X + Rx, Y + H - Ry), FVector2f(X + Rx, Y + Ry)};
		for (int32 K = 0; K < 4; ++K) for (int32 I = 0; I <= Num; ++I) { const float A = -UE_HALF_PI + UE_HALF_PI * (K + (float)I / Num); L.Points.Add(C[K] + FVector2f(Rx * FMath::Cos(A), Ry * FMath::Sin(A))); }
	}

	void FOutline::Turn(const FMatrix2& T)
	{
		for (FLine& L : Lines) for (FVector2f& P : L.Points) P = T.TransformPoint(P);
	}

	FBox2f FOutline::Bounds() const
	{
		FBox2f B(ForceInit);
		for (const FLine& L : Lines) for (const FVector2f& P : L.Points) B += P;
		return B;
	}

	bool FOutline::Holds(FVector2f P) const
	{
		int32 Winds = 0;
		for (const FLine& L : Lines)
			for (int32 I = 0, N = L.Points.Num(); I < N; ++I)
			{
				const FVector2f A = L.Points[I], B = L.Points[(I + 1) % N];
				if ((A.Y <= P.Y) == (B.Y <= P.Y)) continue;
				if (A.X + (P.Y - A.Y) / (B.Y - A.Y) * (B.X - A.X) > P.X) Winds += B.Y > A.Y ? 1 : -1;
			}
		return Winds != 0;
	}

	float FOutline::Distance(FVector2f P) const
	{
		float Best = MAX_flt;
		for (const FLine& L : Lines)
			for (int32 I = 0, N = L.Points.Num(); I < (L.bClosed ? N : N - 1); ++I)
			{
				const FVector2f A = L.Points[I], D = L.Points[(I + 1) % N] - A;
				const float Len = D.SizeSquared(), T = Len > 0 ? FMath::Clamp(FVector2f::DotProduct(P - A, D) / Len, 0.f, 1.f) : 0;
				Best = FMath::Min(Best, (P - A - D * T).Size());
			}
		return Best;
	}

	FOutline FOutline::Stroke(float Width, uint8 Cap, uint8 Join, const TArray<float>& Dash, float DashFrom) const
	{
		FOutline Out;
		const float R = Width / 2;
		const auto Add = [&](TArray<FVector2f>&& Points)
		{
			// All pieces turn the same way, so that they add up to one area.
			float Area = 0;
			for (int32 I = 0, N = Points.Num(); I < N; ++I) Area += FVector2f::CrossProduct(Points[I], Points[(I + 1) % N]);
			if (Area < 0) Algo::Reverse(Points);
			FLine& L = Out.Lines.AddDefaulted_GetRef();
			L.bClosed = true;
			L.Points = MoveTemp(Points);
		};
		const auto Dot = [&](FVector2f C)
		{
			const int32 Num = FMath::Clamp(FMath::CeilToInt(R * 4), 8, 40);
			TArray<FVector2f> P;
			for (int32 I = 0; I < Num; ++I) P.Add(C + FVector2f(FMath::Cos(UE_TWO_PI * I / Num), FMath::Sin(UE_TWO_PI * I / Num)) * R);
			Add(MoveTemp(P));
		};
		const auto Pen = [&](const TArray<FVector2f>& In, bool bClosed)
		{
			TArray<FVector2f> P;
			for (const FVector2f& V : In) if (!P.Num() || !P.Last().Equals(V, 1e-4f)) P.Add(V);
			if (bClosed && P.Num() > 1 && P.Last().Equals(P[0], 1e-4f)) P.Pop();
			const int32 N = P.Num();
			if (N == 1) { if (Cap == 1) Dot(P[0]); return; }
			for (int32 I = 0; I < (bClosed ? N : N - 1); ++I)
			{
				FVector2f A = P[I], B = P[(I + 1) % N];
				const FVector2f D = (B - A).GetSafeNormal(), Side(-D.Y * R, D.X * R);
				if (!bClosed && Cap == 2) { if (I == 0) A -= D * R; if (I == N - 2) B += D * R; }
				Add({A + Side, B + Side, B - Side, A - Side});
				const bool bJoins = bClosed || I + 2 < N;
				if (!bJoins) continue;
				const FVector2f C = P[(I + 1) % N], E = (P[(I + 2) % N] - C).GetSafeNormal();
				const float Cross = FVector2f::CrossProduct(D, E), Cos = FVector2f::DotProduct(D, E);
				if (FMath::Abs(Cross) < .02f && Cos > 0) continue;
				if (Join == 1) { Dot(C); continue; }
				const float S = Cross > 0 ? -1 : 1;
				const FVector2f N1(-D.Y * R * S, D.X * R * S), N2(-E.Y * R * S, E.X * R * S), Mid = (N1 + N2).GetSafeNormal();
				const float Half = FMath::Sqrt(FMath::Max(1e-6f, (1 + Cos) / 2));
				if (1 / Half <= 4) Add({C, C + N1, C + Mid * (R / Half), C + N2}); else Add({C, C + N1, C + N2});
			}
			if (!bClosed && Cap == 1) { Dot(P[0]); Dot(P.Last()); }
		};
		float Sum = 0;
		for (const float D : Dash) Sum += D;
		for (const FLine& L : Lines)
		{
			if (Dash.Num() == 0 || Sum <= 1e-4f) { Pen(L.Points, L.bClosed); continue; }
			int32 Part = 0;
			const float Turn_ = Dash.Num() % 2 ? Sum * 2 : Sum;
			float Left = FMath::Fmod(FMath::Fmod(DashFrom, Turn_) + Turn_, Turn_);
			while (Left >= Dash[Part % Dash.Num()]) Left -= Dash[Part++ % Dash.Num()];
			Left = Dash[Part % Dash.Num()] - Left;
			TArray<FVector2f> Now;
			TArray<FVector2f> P = L.Points;
			if (L.bClosed && P.Num()) P.Add(FVector2f(P[0]));
			if (P.Num() && Part % 2 == 0) Now.Add(P[0]);
			for (int32 I = 0; I + 1 < P.Num(); ++I)
			{
				const FVector2f A = P[I], B = P[I + 1];
				const float Len = (B - A).Size();
				float At = 0;
				while (Len - At > Left)
				{
					At += Left;
					const FVector2f Q = A + (B - A) * (At / Len);
					if (Part % 2 == 0) { Now.Add(Q); Pen(Now, false); Now.Reset(); } else Now = {Q};
					++Part;
					Left = FMath::Max(1e-4f, Dash[Part % Dash.Num()]);
				}
				Left -= Len - At;
				if (Part % 2 == 0) Now.Add(B);
			}
			if (Now.Num() > 1) Pen(Now, false);
		}
		return Out;
	}

	void Cover(const FOutline& Area, bool bEvenOdd, int32 W, int32 H, TArray<float>& Out)
	{
		constexpr int32 Rows = 5;
		Out.Init(0, W * H);
		struct FSide { float X0, Y0, X1, Y1; int32 Way; };
		TArray<FSide> Sides;
		for (const FOutline::FLine& L : Area.Lines)
			for (int32 I = 0, N = L.Points.Num(); I < N && N > 2; ++I)
			{
				const FVector2f A = L.Points[I], B = L.Points[(I + 1) % N];
				if (A.Y == B.Y) continue;
				Sides.Add(A.Y < B.Y ? FSide{A.X, A.Y, B.X, B.Y, 1} : FSide{B.X, B.Y, A.X, A.Y, -1});
			}
		Sides.Sort([](const FSide& A, const FSide& B) { return A.Y0 < B.Y0; });
		TArray<int32> Active;
		int32 Next = 0;
		TArray<TPair<float, int32>> Hits;
		for (int32 Row = 0; Row < H * Rows; ++Row)
		{
			const float Y = (Row + .5f) / Rows;
			while (Next < Sides.Num() && Sides[Next].Y0 <= Y) Active.Add(Next++);
			Active.RemoveAllSwap([&](int32 S) { return Sides[S].Y1 <= Y; });
			if (!Active.Num()) { if (Next >= Sides.Num()) break; continue; }
			Hits.Reset();
			for (const int32 S : Active) { const FSide& D = Sides[S]; Hits.Emplace(D.X0 + (Y - D.Y0) / (D.Y1 - D.Y0) * (D.X1 - D.X0), D.Way); }
			Hits.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
			float* const Line = Out.GetData() + Row / Rows * W;
			int32 Winds = 0;
			for (int32 I = 0; I + 1 < Hits.Num(); ++I)
			{
				Winds += Hits[I].Value;
				if (bEvenOdd ? !(Winds & 1) : !Winds) continue;
				const float X0 = FMath::Clamp(Hits[I].Key, 0.f, (float)W), X1 = FMath::Clamp(Hits[I + 1].Key, 0.f, (float)W);
				if (X1 <= X0) continue;
				const int32 P0 = (int32)X0, P1 = FMath::Min((int32)X1, W - 1);
				if (P0 >= W) continue;
				if (P0 == P1) { Line[P0] += (X1 - X0) / Rows; continue; }
				Line[P0] += (P0 + 1 - X0) / Rows;
				for (int32 P = P0 + 1; P < P1; ++P) Line[P] += 1.f / Rows;
				Line[P1] += (X1 - P1) / Rows;
			}
		}
		for (float& V : Out) V = FMath::Min(V, 1.f);
	}
}
