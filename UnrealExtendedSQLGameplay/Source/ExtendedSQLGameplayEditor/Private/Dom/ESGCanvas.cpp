// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGCanvas.h"

#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/Clipping.h"
#include "Misc/App.h"
#include "Rendering/DrawElements.h"
#include "TextureResource.h"

namespace ESG::Page
{
	// ---- the shared picture ----
	FSheetOfArt::FSheetOfArt(int32 InSize) : Size(InSize) { Make(); }

	bool FSheetOfArt::Grow()
	{
		if (Size >= 8192) return false;
		Size *= 2;
		Make();
		return true;
	}

	void FSheetOfArt::Make()
	{
		Pixels.Init(FColor(255, 255, 255, 0), Size * Size);
		if (FApp::CanEverRender())
		{
			UTexture2D* const Made = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
			Made->SRGB = true; // Slate turns every colour to linear and back
			Made->Filter = TF_Bilinear;
			Made->LODGroup = TEXTUREGROUP_UI;
			Made->NeverStream = true;
			Made->UpdateResource();
			Texture.Reset(Made);
			Brush.SetResourceObject(Made);
			Brush.ImageSize = FVector2D(Size, Size);
			Brush.DrawAs = ESlateBrushDrawType::Image;
		}
		Clear();
	}

	void FSheetOfArt::Clear()
	{
		++Era;
		Slots.Empty();
		Shelves.Empty();
		Bottom = 0;
		FMemory::Memzero(Pixels.GetData(), Pixels.Num() * sizeof(FColor));
		Changed = FIntRect(0, 0, Size, Size);
		TArray<FColor> White;
		White.Init(FColor::White, 16);
		Add(1, 4, 4, White);
	}

	FSlot FSheetOfArt::Add(uint64 Key, int32 W, int32 H, TConstArrayView<FColor> From)
	{
		FSlot S;
		S.W = W;
		S.H = H;
		S.bValid = true;
		if (W <= 0 || H <= 0 || W > Size - 2 || H > Size - 2) return Slots.Add(Key, S);
		FShelf* Best = nullptr;
		for (FShelf& Shelf : Shelves) if (Shelf.H >= H + 1 && Shelf.H <= H + 1 + FMath::Max(4, H / 3) && Shelf.X + W + 1 <= Size && (!Best || Shelf.H < Best->H)) Best = &Shelf;
		if (!Best)
		{
			const int32 High = (H + 1 + 3) / 4 * 4;
			if (Bottom + High > Size) { Clear(); return Add(Key, W, H, From); }
			Best = &Shelves.Add_GetRef({Bottom, High, 0});
			Bottom += High;
		}
		S.X = Best->X;
		S.Y = Best->Y;
		Best->X += W + 1;
		for (int32 Y = 0; Y < H; ++Y) FMemory::Memcpy(Pixels.GetData() + (S.Y + Y) * Size + S.X, From.GetData() + Y * W, W * sizeof(FColor));
		const FIntRect R(S.X, S.Y, S.X + W, S.Y + H);
		Changed = Changed.IsEmpty() ? R : FIntRect(Changed.Min.ComponentMin(R.Min), Changed.Max.ComponentMax(R.Max));
		return Slots.Add(Key, S);
	}

	void FSheetOfArt::Forget(uint32 Asset)
	{
		for (auto It = Slots.CreateIterator(); It; ++It) if (It.Key() >> 60 == 5 && (uint32)It.Key() == Asset) It.RemoveCurrent();
	}

	void FSheetOfArt::Upload()
	{
		if (Changed.IsEmpty() || !Texture.IsValid()) return;
		const int32 W = Changed.Width(), H = Changed.Height();
		uint8* const Copy = (uint8*)FMemory::Malloc(W * H * sizeof(FColor));
		for (int32 Y = 0; Y < H; ++Y) FMemory::Memcpy(Copy + Y * W * sizeof(FColor), Pixels.GetData() + (Changed.Min.Y + Y) * Size + Changed.Min.X, W * sizeof(FColor));
		FUpdateTextureRegion2D* const Region = new FUpdateTextureRegion2D(Changed.Min.X, Changed.Min.Y, 0, 0, W, H);
		Texture->UpdateTextureRegions(0, 1, Region, W * sizeof(FColor), sizeof(FColor), Copy, [](uint8* Data, const FUpdateTextureRegion2D* Of) { FMemory::Free(Data); delete Of; });
		Changed = FIntRect();
	}

	// ---- colours ----
	FInk FPageCanvas::FColours::operator()(const FInk& C) const
	{
		if (bPlain) return C;
		const auto Row = [&](int32 I) { return FMath::Clamp(M[I] * C.R + M[I + 1] * C.G + M[I + 2] * C.B, 0.f, 1.f); };
		return FInk(Row(0), Row(3), Row(6), C.A);
	}

	void FPageCanvas::FColours::Add(const FFilter& F)
	{
		float N[9];
		if (F.Kind == FFilter::Brightness) for (int32 I = 0; I < 9; ++I) N[I] = I % 4 == 0 ? F.Amount : 0;
		else if (F.Kind == FFilter::Saturate || F.Kind == FFilter::Grayscale)
		{
			const float S = F.Kind == FFilter::Saturate ? F.Amount : 1 - FMath::Min(1.f, F.Amount), Light[3] = {.2126f, .7152f, .0722f};
			for (int32 R = 0; R < 3; ++R) for (int32 C = 0; C < 3; ++C) N[R * 3 + C] = Light[C] * (1 - S) + (R == C ? S : 0);
		}
		else return;
		float Out[9] = {};
		for (int32 R = 0; R < 3; ++R) for (int32 C = 0; C < 3; ++C) for (int32 K = 0; K < 3; ++K) Out[R * 3 + C] += N[R * 3 + K] * M[K * 3 + C];
		FMemory::Memcpy(M, Out, sizeof(M));
		bPlain = false;
	}

	// ---- triangles ----
	void FPageCanvas::Start()
	{
		Vertices.Reset();
		Indices.Reset();
		Batches.Reset();
		T = FMatrix2();
		Alpha = 1;
		Colours = FColours();
		RoundBox = FBox2f(ForceInit);
		White = FVector2f(2.f / Art.Size, 2.f / Art.Size);
	}

	void FPageCanvas::Submit(FSlateWindowElementList& Out, int32 Layer, const FMatrix2& Window) const
	{
		if (!Art.Texture.IsValid()) return;
		const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(Art.Brush);
		TArray<FSlateVertex> Points;
		TArray<SlateIndex> Faces;
		for (int32 At = 0; At < Batches.Num(); ++At)
		{
			const FBatch& B = Batches[At];
			if (!B.Num) continue;
			const int32 End = At + 1 < Batches.Num() ? Batches[At + 1].FirstPoint : Vertices.Num();
			Points = TArray<FSlateVertex>(Vertices.GetData() + B.FirstPoint, End - B.FirstPoint);
			for (FSlateVertex& V : Points) V.Position = Window.TransformPoint(V.Position);
			Faces = TArray<SlateIndex>(Indices.GetData() + B.First, B.Num);
			for (SlateIndex& I : Faces) I -= B.FirstPoint;
			const FVector2f Min = Window.TransformPoint(B.Clip.Min), Max = Window.TransformPoint(B.Clip.Max);
			Out.PushClip(FSlateClippingZone(FSlateRect(Min.X, Min.Y, Max.X, Max.Y)));
			FSlateDrawElement::MakeCustomVerts(Out, Layer, Handle, Points, Faces, nullptr, 0, 0);
			Out.PopClip();
		}
	}

	bool FPageCanvas::Wants(const FBox2f& R)
	{
		if (Alpha <= 0 || !Clip.bIsValid || R.Min.X >= Clip.Max.X || R.Min.Y >= Clip.Max.Y || R.Max.X <= Clip.Min.X || R.Max.Y <= Clip.Min.Y) return false;
		const auto Holds = [&](const FBox2f& B) { return R.Min.X >= B.Min.X && R.Min.Y >= B.Min.Y && R.Max.X <= B.Max.X && R.Max.Y <= B.Max.Y; };
		if (Batches.Num())
		{
			const FBatch& B = Batches.Last();
			if (B.Clip == Clip || Holds(Clip) && Holds(B.Clip)) return true;
		}
		Batches.Add({Clip, Indices.Num(), 0, Vertices.Num()});
		return true;
	}

	SlateIndex FPageCanvas::Point(FVector2f P, const FInk& C, FVector2f Uv)
	{
		FSlateVertex V;
		V.TexCoords[0] = Uv.X;
		V.TexCoords[1] = Uv.Y;
		V.TexCoords[2] = V.TexCoords[3] = 1;
		V.MaterialTexCoords = Uv;
		V.Position = P;
		const auto Byte = [](float X) { return (uint8)FMath::Clamp(FMath::RoundToInt(X * 255), 0, 255); };
		V.Color = FColor(Byte(C.R), Byte(C.G), Byte(C.B), Byte(C.A * Alpha));
		V.SecondaryColor = FColor(0, 0, 0, 0);
		V.PixelSize[0] = V.PixelSize[1] = 1;
		return (SlateIndex)Vertices.Add(V);
	}

	void FPageCanvas::Quad(const FBox2f& R, const FInk& Ink, const FBox2f& Uv)
	{
		const SlateIndex A = Point(R.Min, Ink, Uv.Min), B = Point(FVector2f(R.Max.X, R.Min.Y), Ink, FVector2f(Uv.Max.X, Uv.Min.Y)), C = Point(R.Max, Ink, Uv.Max), D = Point(FVector2f(R.Min.X, R.Max.Y), Ink, FVector2f(Uv.Min.X, Uv.Max.Y));
		Face(A, B, C);
		Face(A, C, D);
	}

	float FPageCanvas::Zoom() const
	{
		float A, B, C, D;
		T.GetMatrix().GetMatrix(A, B, C, D);
		return FMath::Sqrt(FMath::Abs(A * D - B * C));
	}

	bool FPageCanvas::IsUpright() const
	{
		float A, B, C, D;
		T.GetMatrix().GetMatrix(A, B, C, D);
		return FMath::Abs(B) < 1e-4f && FMath::Abs(C) < 1e-4f && A > 0 && D > 0;
	}

	FBox2f FPageCanvas::Snap(const FBox2f& R) const
	{
		const FVector2f A = T.TransformPoint(R.Min), B = T.TransformPoint(R.Max);
		return FBox2f(FVector2f(FMath::RoundToFloat(A.X), FMath::RoundToFloat(A.Y)), FVector2f(FMath::RoundToFloat(B.X), FMath::RoundToFloat(B.Y)));
	}

	void FPageCanvas::Corners(const FBox2f& R, const float (&Radius)[4], FBox2f& Screen, float (&Out)[4]) const
	{
		const float Z = Zoom();
		Screen = Snap(R);
		const float W = Screen.Max.X - Screen.Min.X, H = Screen.Max.Y - Screen.Min.Y;
		for (int32 I = 0; I < 4; ++I) Out[I] = Radius[I] * Z;
		if (RoundBox.bIsValid)
		{
			const auto Near = [](FVector2f A, FVector2f B) { return FMath::Abs(A.X - B.X) < 1.6f && FMath::Abs(A.Y - B.Y) < 1.6f; };
			if (Near(Screen.Min, RoundBox.Min)) Out[0] = FMath::Max(Out[0], Round[0]);
			if (Near(FVector2f(Screen.Max.X, Screen.Min.Y), FVector2f(RoundBox.Max.X, RoundBox.Min.Y))) Out[1] = FMath::Max(Out[1], Round[1]);
			if (Near(Screen.Max, RoundBox.Max)) Out[2] = FMath::Max(Out[2], Round[2]);
			if (Near(FVector2f(Screen.Min.X, Screen.Max.Y), FVector2f(RoundBox.Min.X, RoundBox.Max.Y))) Out[3] = FMath::Max(Out[3], Round[3]);
		}
		float F = 1;
		const auto Fit = [&](float Room, float Sum) { if (Sum > Room && Sum > 0) F = FMath::Min(F, Room / Sum); };
		Fit(W, Out[0] + Out[1]);
		Fit(W, Out[2] + Out[3]);
		Fit(H, Out[1] + Out[2]);
		Fit(H, Out[3] + Out[0]);
		for (float& V : Out) V *= F;
	}

	static int32 StepsOf(float R) { return R <= 0 ? 0 : FMath::Clamp(FMath::CeilToInt(FMath::Sqrt(R) * 1.7f), 2, 24); }

	void FPageCanvas::RoundPoints(const FBox2f& R, const float (&Radius)[4], TArray<FVector2f>& Out)
	{
		const FVector2f Corner[4] = {R.Min, FVector2f(R.Max.X, R.Min.Y), R.Max, FVector2f(R.Min.X, R.Max.Y)}, In[4] = {FVector2f(1, 1), FVector2f(-1, 1), FVector2f(-1, -1), FVector2f(1, -1)};
		for (int32 K = 0; K < 4; ++K)
		{
			const float Rad = Radius[K];
			if (Rad < .25f) { Out.Add(Corner[K]); continue; }
			const int32 Steps = StepsOf(Rad);
			const FVector2f C = Corner[K] + In[K] * Rad;
			for (int32 I = 0; I <= Steps; ++I) { const float A = UE_PI + UE_HALF_PI * (K + (float)I / Steps); Out.Add(C + FVector2f(FMath::Cos(A), FMath::Sin(A)) * Rad); }
		}
	}

	/** The way out of a line at each of its points, for half a pixel of soft edge. */
	static void Outwards(const TArray<FVector2f>& P, TArray<FVector2f>& Out)
	{
		const int32 N = P.Num();
		Out.SetNumUninitialized(N);
		float Area = 0;
		for (int32 I = 0; I < N; ++I) Area += FVector2f::CrossProduct(P[I], P[(I + 1) % N]);
		const float Way = Area >= 0 ? 1 : -1;
		for (int32 I = 0; I < N; ++I)
		{
			const FVector2f A = (P[I] - P[(I + N - 1) % N]).GetSafeNormal(), B = (P[(I + 1) % N] - P[I]).GetSafeNormal();
			const FVector2f Na(A.Y * Way, -A.X * Way), Nb(B.Y * Way, -B.X * Way);
			FVector2f M = Na + Nb;
			const float Len = M.SizeSquared();
			Out[I] = Len > .1f ? M * (2 / Len) : Na;
			if (Out[I].SizeSquared() > 6) Out[I] = Out[I].GetSafeNormal() * 2.4f;
		}
	}

	void FPageCanvas::Convex(const TArray<FVector2f>& P, TFunctionRef<FInk(FVector2f)> Ink, TFunctionRef<FVector2f(FVector2f)> Uv)
	{
		const int32 N = P.Num();
		if (N < 3) return;
		TArray<FVector2f> Off;
		Outwards(P, Off);
		TArray<SlateIndex> In, Rim;
		for (int32 I = 0; I < N; ++I)
		{
			const FVector2f A = P[I] - Off[I] * .5f, B = P[I] + Off[I] * .5f;
			const FInk C = Ink(P[I]);
			In.Add(Point(A, C, Uv(P[I])));
			Rim.Add(Point(B, FInk(C.R, C.G, C.B, 0), Uv(P[I])));
		}
		for (int32 I = 2; I < N; ++I) Face(In[0], In[I - 1], In[I]);
		for (int32 I = 0; I < N; ++I) { const int32 J = (I + 1) % N; Face(In[I], Rim[I], Rim[J]); Face(In[I], Rim[J], In[J]); }
	}

	void FPageCanvas::Box(const FBox2f& R, const float (&Radius)[4], const FInk& From)
	{
		if (From.A <= 0) return;
		const FInk Ink = Colours(From);
		if (!IsUpright())
		{
			TArray<FVector2f> P;
			RoundPoints(R, Radius, P);
			FBox2f B(ForceInit);
			for (FVector2f& V : P) { V = T.TransformPoint(V); B += V; }
			if (Wants(B.ExpandBy(1))) Convex(P, [&](FVector2f) { return Ink; }, [&](FVector2f) { return White; });
			return;
		}
		FBox2f S;
		float Rad[4];
		Corners(R, Radius, S, Rad);
		if (S.Max.X <= S.Min.X || S.Max.Y <= S.Min.Y) return;
		if (Rad[0] < .25f && Rad[1] < .25f && Rad[2] < .25f && Rad[3] < .25f) { if (Wants(S)) Quad(S, Ink); return; }
		if (!Wants(S.ExpandBy(1))) return;
		TArray<FVector2f> P;
		RoundPoints(S, Rad, P);
		Convex(P, [&](FVector2f) { return Ink; }, [&](FVector2f) { return White; });
	}

	void FPageCanvas::Polygon(const TArray<FVector2f>& Points, const FInk& From)
	{
		const FInk Ink = Colours(From);
		TArray<FVector2f> P;
		FBox2f B(ForceInit);
		for (const FVector2f& V : Points) { P.Add(T.TransformPoint(V)); B += P.Last(); }
		if (B.bIsValid && Ink.A > 0 && Wants(B.ExpandBy(1))) Convex(P, [&](FVector2f) { return Ink; }, [&](FVector2f) { return White; });
	}

	// ---- gradients ----
	FRamp FRamp::Of(const FGradient& G, float Way, float Soft)
	{
		FRamp R;
		R.bRepeats = G.bRepeats;
		const int32 N = G.Stops.Num();
		TArray<float> At;
		for (int32 I = 0; I < N; ++I) At.Add(G.Stops[I].At.IsSet() ? G.Stops[I].At.Px / FMath::Max(Way, 1e-4f) + G.Stops[I].At.Share : NAN);
		if (!N) return R;
		if (At[0] != At[0]) At[0] = 0;
		if (At[N - 1] != At[N - 1]) At[N - 1] = 1;
		for (int32 I = 1; I < N; ++I)
		{
			if (At[I] == At[I]) { At[I] = FMath::Max(At[I], At[I - 1]); continue; }
			int32 J = I;
			while (At[J] != At[J]) ++J;
			const float From = At[I - 1], To = FMath::Max(From, At[J]);
			for (int32 K = I; K < J; ++K) At[K] = From + (To - From) * (K - I + 1) / (J - I + 1);
		}
		for (int32 I = 0; I < N; ++I)
		{
			float P = At[I];
			// A hard change of colour gets one pixel to happen in.
			if (Soft > 0 && I + 1 < N && At[I + 1] - P < Soft) P -= Soft / 2;
			else if (Soft > 0 && I > 0 && P - At[I - 1] < Soft) P += Soft / 2;
			R.Stops.Emplace(P, G.Stops[I].Ink);
		}
		return R;
	}

	static FInk MixInk(const FInk& A, const FInk& B, float T) { return FInk::Mix(A, B, FMath::Clamp(T, 0.f, 1.f)); }

	FInk FRamp::At(float T) const
	{
		if (!Stops.Num()) return FInk();
		if (bRepeats)
		{
			const float From = Stops[0].Key, Len = Stops.Last().Key - From;
			if (Len > 0) T = From + (T - From) - FMath::FloorToFloat((T - From) / Len) * Len;
		}
		if (T <= Stops[0].Key) return Stops[0].Value;
		for (int32 I = 1; I < Stops.Num(); ++I) if (T <= Stops[I].Key) return MixInk(Stops[I - 1].Value, Stops[I].Value, Stops[I].Key > Stops[I - 1].Key ? (T - Stops[I - 1].Key) / (Stops[I].Key - Stops[I - 1].Key) : 1);
		return Stops.Last().Value;
	}

	static void LineOf(const FGradient& G, FVector2f Size, FVector2f& From, FVector2f& Way, float& Len)
	{
		const float A = FMath::DegreesToRadians(G.Angle);
		Way = FVector2f(FMath::Sin(A), -FMath::Cos(A));
		Len = FMath::Abs(Size.X * Way.X) + FMath::Abs(Size.Y * Way.Y);
		From = Size / 2 - Way * (Len / 2);
	}

	void DrawGradient(const FGradient& G, FVector2f Size, int32 W, int32 H, TArray<FColor>& Out)
	{
		Out.SetNumUninitialized(W * H);
		const float Pixel = Size.X / W;
		FVector2f From, Way, C(G.Cx.Get(Size.X), G.Cy.Get(Size.Y));
		float Len = 1, Rx = 1, Ry = 1;
		if (!G.bRadial) LineOf(G, Size, From, Way, Len);
		else
		{
			if (G.Rx.IsSet()) { Rx = G.Rx.Get(Size.X); Ry = G.Ry.Get(Size.Y); }
			else if (G.bClosest) { Rx = FMath::Min(FMath::Abs(C.X), FMath::Abs(Size.X - C.X)); Ry = FMath::Min(FMath::Abs(C.Y), FMath::Abs(Size.Y - C.Y)); if (G.bCircle) Rx = Ry = FMath::Min(Rx, Ry); }
			else
			{
				const float Fx = FMath::Max(FMath::Abs(C.X), FMath::Abs(Size.X - C.X)), Fy = FMath::Max(FMath::Abs(C.Y), FMath::Abs(Size.Y - C.Y));
				if (G.bCircle) Rx = Ry = FMath::Sqrt(Fx * Fx + Fy * Fy); else { Rx = Fx * UE_SQRT_2; Ry = Fy * UE_SQRT_2; }
			}
			Len = FMath::Max(Rx, 1e-3f);
			Ry = FMath::Max(Ry, 1e-3f);
			Rx = Len;
		}
		const FRamp R = FRamp::Of(G, Len, Pixel / Len);
		for (int32 Y = 0; Y < H; ++Y)
			for (int32 X = 0; X < W; ++X)
			{
				const FVector2f P((X + .5f) * Size.X / W, (Y + .5f) * Size.Y / H);
				const float At = G.bRadial ? FVector2f((P.X - C.X) / Rx, (P.Y - C.Y) / Ry).Size() : FVector2f::DotProduct(P - From, Way) / Len;
				const FInk I = R.At(At);
				Out[Y * W + X] = FColor((uint8)FMath::RoundToInt(I.R * 255), (uint8)FMath::RoundToInt(I.G * 255), (uint8)FMath::RoundToInt(I.B * 255), (uint8)FMath::RoundToInt(I.A * 255));
			}
	}

	static uint32 HashOf(const FGradient& G)
	{
		uint32 H = HashCombineFast(GetTypeHash(G.Angle), (uint32)G.bRadial | (uint32)G.bRepeats << 1 | (uint32)G.bCircle << 2 | (uint32)G.bClosest << 3);
		const auto Len = [&](const FLen& L) { H = HashCombineFast(H, HashCombineFast(GetTypeHash(L.Px), GetTypeHash(L.Share))); };
		Len(G.Cx);
		Len(G.Cy);
		Len(G.Rx);
		Len(G.Ry);
		for (const FGradient::FStop& S : G.Stops) { Len(S.At); H = HashCombineFast(H, FCrc::MemCrc32(&S.Ink, sizeof(S.Ink), (uint32)S.At.Kind)); }
		return H;
	}

	void FPageCanvas::Gradient(const FBox2f& R, const float (&Radius)[4], const FGradient& G, const FBox2f& Of)
	{
		FBox2f S;
		float Rad[4];
		TArray<FVector2f> P;
		if (IsUpright()) { Corners(R, Radius, S, Rad); RoundPoints(S, Rad, P); }
		else { RoundPoints(R, Radius, P); S = FBox2f(ForceInit); for (FVector2f& V : P) { V = T.TransformPoint(V); S += V; } }
		if (S.Max.X <= S.Min.X || S.Max.Y <= S.Min.Y || !Wants(S.ExpandBy(1))) return;
		const FMatrix2 Back = T.Inverse();
		const FVector2f Size = Of.Max - Of.Min;
		if (G.bRadial)
		{
			// It changes slowly, so a small picture of it is enough.
			const int32 W = FMath::Clamp(FMath::CeilToInt(Size.X * Zoom()), 1, 128), H = FMath::Clamp(FMath::CeilToInt(Size.Y * Zoom()), 1, 128);
			const uint64 Key = (uint64)HashOf(G) << 32 | HashCombineFast(HashCombineFast(GetTypeHash(Size), W * 4096 + H), Colours.Hash());
			FSlot Slot = Art.Find(Key);
			if (!Slot.bValid)
			{
				TArray<FColor> Pixels;
				DrawGradient(G, Size, W, H, Pixels);
				if (!Colours.bPlain) for (FColor& C : Pixels) { const FInk I = Colours(FInk(C.R / 255.f, C.G / 255.f, C.B / 255.f, C.A / 255.f)); C.R = (uint8)(I.R * 255); C.G = (uint8)(I.G * 255); C.B = (uint8)(I.B * 255); }
				Slot = Art.Add(Key, W, H, Pixels);
			}
			const FVector2f One(1.f / Art.Size, 1.f / Art.Size), Uv0 = (FVector2f(Slot.X, Slot.Y) + .5f) * One, Uv1 = (FVector2f(Slot.X + Slot.W, Slot.Y + Slot.H) - .5f) * One;
			Convex(P, [](FVector2f) { return FInk(1, 1, 1, 1); }, [&](FVector2f V)
			{
				const FVector2f Q = (Back.TransformPoint(V) - Of.Min) / Size;
				return FVector2f(FMath::Lerp(Uv0.X, Uv1.X, FMath::Clamp(Q.X, 0.f, 1.f)), FMath::Lerp(Uv0.Y, Uv1.Y, FMath::Clamp(Q.Y, 0.f, 1.f)));
			});
			return;
		}
		FVector2f From, Way;
		float Len;
		LineOf(G, Size, From, Way, Len);
		const FRamp Ramp = FRamp::Of(G, Len, 1 / FMath::Max(1e-3f, Len * Zoom()));
		if (!Ramp.Stops.Num()) return;
		const auto At = [&](FVector2f V) { return FVector2f::DotProduct(Back.TransformPoint(V) - Of.Min - From, Way) / Len; };
		float Low = MAX_flt, High = -MAX_flt;
		for (const FVector2f& V : P) { const float X = At(V); Low = FMath::Min(Low, X); High = FMath::Max(High, X); }
		TArray<TPair<float, FInk>> Stops;
		const float First = Ramp.Stops[0].Key, Turn = Ramp.Stops.Last().Key - First;
		if (Ramp.bRepeats && Turn > 1e-4f)
		{
			const int32 N0 = FMath::FloorToInt((Low - First) / Turn), N1 = FMath::Min(N0 + 2000, FMath::CeilToInt((High - First) / Turn));
			for (int32 N = N0; N < N1; ++N) for (const auto& S_ : Ramp.Stops) Stops.Emplace(S_.Key + N * Turn, S_.Value);
		}
		else
		{
			if (Low < First) Stops.Emplace(Low - 1, Ramp.Stops[0].Value);
			Stops.Append(Ramp.Stops);
			if (High > Ramp.Stops.Last().Key) Stops.Emplace(High + 1, Ramp.Stops.Last().Value);
		}
		// The rim first: the edges get a point wherever a stop crosses them.
		TArray<FVector2f> Edge;
		for (int32 I = 0, N = P.Num(); I < N; ++I)
		{
			const FVector2f A = P[I], B = P[(I + 1) % N];
			const float Ta = At(A), Tb = At(B);
			Edge.Add(A);
			TArray<float, TInlineAllocator<8>> Cuts;
			for (const auto& S_ : Stops) if ((S_.Key > Ta) != (S_.Key > Tb) && FMath::Abs(Tb - Ta) > 1e-6f) { const float K = (S_.Key - Ta) / (Tb - Ta); if (K > 1e-3f && K < 1 - 1e-3f) Cuts.Add(K); }
			Cuts.Sort();
			for (const float K : Cuts) Edge.Add(A + (B - A) * K);
		}
		TArray<FVector2f> Off;
		Outwards(Edge, Off);
		const auto InkAt = [&](float X)
		{
			for (int32 I = 1; I < Stops.Num(); ++I) if (X <= Stops[I].Key) return Colours(MixInk(Stops[I - 1].Value, Stops[I].Value, Stops[I].Key > Stops[I - 1].Key ? (X - Stops[I - 1].Key) / (Stops[I].Key - Stops[I - 1].Key) : 1));
			return Colours(Stops.Last().Value);
		};
		TArray<FVector2f> In;
		{
			TArray<SlateIndex> A, B;
			for (int32 I = 0; I < Edge.Num(); ++I)
			{
				const FInk C = InkAt(At(Edge[I]));
				In.Add(Edge[I] - Off[I] * .5f);
				A.Add(Point(In.Last(), C));
				B.Add(Point(Edge[I] + Off[I] * .5f, FInk(C.R, C.G, C.B, 0)));
			}
			for (int32 I = 0, N = Edge.Num(); I < N; ++I) { const int32 J = (I + 1) % N; Face(A[I], B[I], B[J]); Face(A[I], B[J], A[J]); }
		}
		TArray<FVector2f> Part, Cut;
		const auto Half = [&](const TArray<FVector2f>& Q, float Limit, bool bAbove, TArray<FVector2f>& Out)
		{
			Out.Reset();
			for (int32 I = 0, N = Q.Num(); I < N; ++I)
			{
				const FVector2f A = Q[I], B = Q[(I + 1) % N];
				const float Ta = At(A) - Limit, Tb = At(B) - Limit;
				const bool bA = bAbove ? Ta >= 0 : Ta <= 0, bB = bAbove ? Tb >= 0 : Tb <= 0;
				if (bA) Out.Add(A);
				if (bA != bB && FMath::Abs(Ta - Tb) > 1e-9f) Out.Add(A + (B - A) * (Ta / (Ta - Tb)));
			}
		};
		for (int32 I = 0; I + 1 < Stops.Num(); ++I)
		{
			const float A = Stops[I].Key, B = Stops[I + 1].Key;
			if (B <= A || B < Low || A > High || Stops[I].Value.A <= 0 && Stops[I + 1].Value.A <= 0) continue;
			Half(In, A, true, Part);
			Half(Part, B, false, Cut);
			if (Cut.Num() < 3) continue;
			TArray<SlateIndex> Ids;
			for (const FVector2f& V : Cut) Ids.Add(Point(V, Colours(MixInk(Stops[I].Value, Stops[I + 1].Value, (At(V) - A) / (B - A)))));
			for (int32 K = 2; K < Ids.Num(); ++K) Face(Ids[0], Ids[K - 1], Ids[K]);
		}
	}

	void FPageCanvas::Tiles(const FBox2f& R, const float (&Radius)[4], const FGradient& G, FVector2f Origin, FVector2f Tile)
	{
		const FBox2f S = Snap(R);
		if (Tile.X < 1 || Tile.Y < 1 || S.Max.X <= S.Min.X || S.Max.Y <= S.Min.Y || !Wants(S)) return;
		const float Z = Zoom();
		const int32 W = FMath::Clamp(FMath::RoundToInt(Tile.X * Z), 1, 2000), H = FMath::Clamp(FMath::RoundToInt(Tile.Y * Z), 1, 2000);
		const FVector2f Start = T.TransformPoint(R.Min + Origin);
		// Lines along a whole side are one box each, however wide the tile is.
		const uint64 Key = (uint64)HashOf(G) << 32 | HashCombineFast(HashCombineFast(GetTypeHash(Tile), W * 4096 + H), Colours.Hash() + 77);
		const bool bLine = !G.bRadial && (G.Angle == 180 || G.Angle == 90) && G.Stops.Num() >= 2 && G.Stops[0].At.IsSet() && G.Stops[0].At.HasShare() == false && G.Stops[1].Ink.A == 0;
		const FBox2f See(FVector2f::Max(S.Min, Clip.Min), FVector2f::Min(S.Max, Clip.Max));
		if (bLine)
		{
			const float Wide = FMath::Max(1.f, FMath::RoundToFloat(G.Stops[0].At.Px * Z));
			const FInk Ink = Colours(G.Stops[0].Ink);
			const bool bDown = G.Angle == 180;
			const float Step = (bDown ? Tile.Y : Tile.X) * Z, From = bDown ? Start.Y : Start.X, Low = bDown ? See.Min.Y : See.Min.X, High = bDown ? See.Max.Y : See.Max.X;
			for (int32 N = FMath::FloorToInt((Low - From) / Step); From + N * Step < High; ++N)
			{
				const float A = FMath::Max(Low, FMath::RoundToFloat(From + N * Step)), B = FMath::Min(High, FMath::RoundToFloat(From + N * Step) + Wide);
				if (B > A) Quad(bDown ? FBox2f(FVector2f(See.Min.X, A), FVector2f(See.Max.X, B)) : FBox2f(FVector2f(A, See.Min.Y), FVector2f(B, See.Max.Y)), Ink);
			}
			return;
		}
		FSlot Slot = Art.Find(Key);
		if (!Slot.bValid)
		{
			TArray<FColor> Pixels;
			DrawGradient(G, Tile, W, H, Pixels);
			Slot = Art.Add(Key, W, H, Pixels);
		}
		const float One = 1.f / Art.Size;
		for (int32 Ny = FMath::FloorToInt((See.Min.Y - Start.Y) / (Tile.Y * Z)); Start.Y + Ny * Tile.Y * Z < See.Max.Y; ++Ny)
			for (int32 Nx = FMath::FloorToInt((See.Min.X - Start.X) / (Tile.X * Z)); Start.X + Nx * Tile.X * Z < See.Max.X; ++Nx)
			{
				const FVector2f A(FMath::RoundToFloat(Start.X + Nx * Tile.X * Z), FMath::RoundToFloat(Start.Y + Ny * Tile.Y * Z)), B = A + FVector2f(W, H), P = FVector2f::Max(A, See.Min), Q = FVector2f::Min(B, See.Max);
				if (Q.X <= P.X || Q.Y <= P.Y) continue;
				Quad(FBox2f(P, Q), FInk(1, 1, 1, 1), FBox2f((FVector2f(Slot.X, Slot.Y) + P - A) * One, (FVector2f(Slot.X, Slot.Y) + Q - A) * One));
			}
	}

	// ---- borders ----
	void FPageCanvas::Border(const FBox2f& R, const float (&Radius)[4], const float (&Width)[4], const FInk (&InkOf)[4], const EEdge (&Edge)[4])
	{
		if (Width[0] + Width[1] + Width[2] + Width[3] <= 0) return;
		const float Z = Zoom();
		FBox2f S;
		float Rad[4], Wide[4];
		const bool bUp = IsUpright();
		if (bUp) Corners(R, Radius, S, Rad); else { S = R; for (int32 I = 0; I < 4; ++I) Rad[I] = Radius[I]; }
		if (S.Max.X <= S.Min.X || S.Max.Y <= S.Min.Y || bUp && !Wants(S.ExpandBy(1))) return;
		if (!bUp) { FBox2f B(ForceInit); for (const FVector2f P : {S.Min, S.Max, FVector2f(S.Min.X, S.Max.Y), FVector2f(S.Max.X, S.Min.Y)}) B += T.TransformPoint(P); if (!Wants(B.ExpandBy(1))) return; }
		for (int32 I = 0; I < 4; ++I) Wide[I] = Width[I] > 0 ? bUp ? FMath::Max(1.f, FMath::FloorToFloat(Width[I] * Z + .01f)) : Width[I] : 0;
		// One dashed line all around follows the corners.
		if (Edge[0] == EEdge::Dashed && Edge[1] == EEdge::Dashed && Edge[2] == EEdge::Dashed && Edge[3] == EEdge::Dashed && Wide[0] == Wide[1] && Wide[1] == Wide[2] && Wide[2] == Wide[3] && InkOf[0] == InkOf[1] && InkOf[1] == InkOf[2] && InkOf[2] == InkOf[3])
		{
			const float W = Wide[0], Half = W / 2, In[4] = {FMath::Max(0.f, Rad[0] - Half), FMath::Max(0.f, Rad[1] - Half), FMath::Max(0.f, Rad[2] - Half), FMath::Max(0.f, Rad[3] - Half)};
			FOutline O;
			FOutline::FLine& L = O.Lines.AddDefaulted_GetRef();
			L.bClosed = true;
			RoundPoints(S.ExpandBy(-Half), In, L.Points);
			if (!bUp) O.Turn(T);
			float Long = 0;
			for (int32 I = 0, N = L.Points.Num(); I < N; ++I) Long += (L.Points[(I + 1) % N] - L.Points[I]).Size();
			const float Pen = bUp ? W : W * Z, Dash = Pen * (Pen >= 3 ? 2 : 3), Gap = Pen * (Pen >= 3 ? 1 : 2);
			const int32 Num = FMath::Max(1, FMath::RoundToInt(Long / (Dash + Gap)));
			const FInk C = InkOf[0];
			if (C.A > 0) Area(O.Stroke(Pen, 0, 0, {Dash, FMath::Max(.5f, Long / Num - Dash)}, 0), false, [&](FVector2f) { return C; });
			return;
		}
		const bool bSquare = Rad[0] < .25f && Rad[1] < .25f && Rad[2] < .25f && Rad[3] < .25f;
		const auto Put = [&](FVector2f P, const FInk& C) { return Point(bUp ? P : T.TransformPoint(P), C); };
		for (int32 Side = 0; Side < 4; ++Side)
		{
			if (Wide[Side] <= 0 || InkOf[Side].A <= 0 || Edge[Side] == EEdge::None) continue;
			const FInk C = Colours(InkOf[Side]);
			const int32 K0 = Side, K1 = (Side + 1) % 4;
			// The middle line of a dashed side, cut into pieces.
			if (Edge[Side] == EEdge::Dashed)
			{
				const float W = Wide[Side], Half = W / 2, Dash = W * (W >= 3 ? 2 : 3), Space = W * (W >= 3 ? 1 : 2);
				const bool bAcross = Side == 0 || Side == 2;
				const float From = (bAcross ? S.Min.X : S.Min.Y) + Rad[Side == 0 ? 0 : Side == 1 ? 1 : Side == 2 ? 3 : 0] * .3f, To = (bAcross ? S.Max.X : S.Max.Y) - Rad[Side == 0 ? 1 : Side == 1 ? 2 : Side == 2 ? 2 : 3] * .3f;
				const float Mid = Side == 0 ? S.Min.Y + Half : Side == 1 ? S.Max.X - Half : Side == 2 ? S.Max.Y - Half : S.Min.X + Half;
				const int32 Num = FMath::Max(1, FMath::RoundToInt((To - From + Space) / (Dash + Space)));
				const float Gap = Num > 1 ? (To - From - Num * Dash) / (Num - 1) : 0;
				for (int32 N = 0; N < Num; ++N)
				{
					const float A = From + N * (Dash + Gap), B = FMath::Min(To, A + Dash);
					if (bUp) Quad(bAcross ? FBox2f(FVector2f(A, Mid - Half), FVector2f(B, Mid + Half)) : FBox2f(FVector2f(Mid - Half, A), FVector2f(Mid + Half, B)), C);
					else { const SlateIndex P0 = Put(bAcross ? FVector2f(A, Mid - Half) : FVector2f(Mid - Half, A), C), P1 = Put(bAcross ? FVector2f(B, Mid - Half) : FVector2f(Mid + Half, A), C), P2 = Put(bAcross ? FVector2f(B, Mid + Half) : FVector2f(Mid + Half, B), C), P3 = Put(bAcross ? FVector2f(A, Mid + Half) : FVector2f(Mid - Half, B), C); Face(P0, P1, P2); Face(P0, P2, P3); }
				}
				continue;
			}
			if (bSquare && bUp)
			{
				// Corners go to the sides above and below, unless those have another colour.
				FBox2f B = S;
				if (Side == 0) B.Max.Y = S.Min.Y + Wide[0];
				else if (Side == 2) B.Min.Y = S.Max.Y - Wide[2];
				else { B.Min.Y += Edge[0] == EEdge::Solid && InkOf[0].A > 0 ? Wide[0] : 0; B.Max.Y -= Edge[2] == EEdge::Solid && InkOf[2].A > 0 ? Wide[2] : 0; if (Side == 1) B.Min.X = S.Max.X - Wide[1]; else B.Max.X = S.Min.X + Wide[3]; }
				Quad(B, C);
				continue;
			}
			// From the middle of one corner to the middle of the next, outer and inner line side by side.
			TArray<FVector2f, TInlineAllocator<32>> Out, In, Way;
			const auto Corner = [&](int32 K, float From, float To)
			{
				const FVector2f At[4] = {S.Min, FVector2f(S.Max.X, S.Min.Y), S.Max, FVector2f(S.Min.X, S.Max.Y)}, Dir[4] = {FVector2f(1, 1), FVector2f(-1, 1), FVector2f(-1, -1), FVector2f(1, -1)};
				const float Wx = K == 0 || K == 3 ? Wide[3] : Wide[1], Wy = K < 2 ? Wide[0] : Wide[2], Rx = FMath::Max(0.f, Rad[K] - Wx), Ry = FMath::Max(0.f, Rad[K] - Wy);
				const FVector2f Co = At[K] + Dir[K] * Rad[K], Ci = At[K] + Dir[K] * FVector2f(FMath::Max(Rad[K], Wx), FMath::Max(Rad[K], Wy));
				const int32 Steps = FMath::Max(1, StepsOf(Rad[K] * (bUp ? 1 : Z)));
				for (int32 I = 0; I <= Steps; ++I)
				{
					const float A = UE_PI + UE_HALF_PI * (K + FMath::Lerp(From, To, (float)I / Steps));
					const FVector2f D(FMath::Cos(A), FMath::Sin(A));
					Out.Add(Rad[K] < .25f ? At[K] : Co + D * Rad[K]);
					In.Add(Rad[K] < .25f ? Ci : Ci + D * FVector2f(Rx, Ry));
					Way.Add(D);
					if (Rad[K] < .25f) break;
				}
			};
			Corner(K0, .5f, 1);
			Corner(K1, 0, .5f);
			const float Soft = bUp ? .5f : .5f / FMath::Max(Z, 1e-3f);
			const FInk None(C.R, C.G, C.B, 0);
			TArray<SlateIndex, TInlineAllocator<128>> Ids;
			for (int32 I = 0; I < Out.Num(); ++I)
			{
				const bool bThin = (Out[I] - In[I]).Size() < 2 * Soft;
				const FVector2f D = Way[I] * Soft, Mid = (Out[I] + In[I]) / 2;
				Ids.Add(Put(Out[I] + D, None));
				Ids.Add(Put(bThin ? Mid : Out[I] - D, C));
				Ids.Add(Put(bThin ? Mid : In[I] + D, C));
				Ids.Add(Put(In[I] - D, None));
			}
			for (int32 I = 0; I + 1 < Out.Num(); ++I) for (int32 K = 0; K < 3; ++K) { const int32 A = I * 4 + K; Face(Ids[A], Ids[A + 1], Ids[A + 5]); Face(Ids[A], Ids[A + 5], Ids[A + 4]); }
		}
	}

	// ---- shadows ----
	static float Bell(float X) // the area under the bell curve up to here
	{
		const float T = 1 / (1 + .2316419f * FMath::Abs(X)), D = .3989423f * FMath::Exp(-X * X / 2);
		const float P = D * T * (.3193815f + T * (-.3565638f + T * (1.781478f + T * (-1.821256f + T * 1.330274f))));
		return X > 0 ? 1 - P : P;
	}

	void FPageCanvas::Shadow(const FBox2f& R, const float (&Radius)[4], const FShadow& Sh, bool bHollow)
	{
		if (Sh.Ink.A <= 0) return;
		const float Z = Zoom();
		if (Sh.bInset)
		{
			// Without blur, which is all that the page uses: what the moved and smaller box leaves free inside.
			const float W[4] = {FMath::Max(0.f, Sh.Spread + Sh.Y), FMath::Max(0.f, Sh.Spread - Sh.X), FMath::Max(0.f, Sh.Spread - Sh.Y), FMath::Max(0.f, Sh.Spread + Sh.X)};
			const FInk C[4] = {Sh.Ink, Sh.Ink, Sh.Ink, Sh.Ink};
			const EEdge E[4] = {EEdge::Solid, EEdge::Solid, EEdge::Solid, EEdge::Solid};
			Border(R, Radius, W, C, E);
			return;
		}
		FBox2f B = R.ExpandBy(Sh.Spread).ShiftBy(FVector2f(Sh.X, Sh.Y));
		float Rad[4];
		for (int32 I = 0; I < 4; ++I) Rad[I] = Radius[I] > 0 ? FMath::Max(0.f, Radius[I] + Sh.Spread) : 0;
		if (Sh.Blur <= 0)
		{
			if (bHollow && Sh.X == 0 && Sh.Y == 0)
			{
				const float W[4] = {Sh.Spread, Sh.Spread, Sh.Spread, Sh.Spread};
				const FInk C[4] = {Sh.Ink, Sh.Ink, Sh.Ink, Sh.Ink};
				const EEdge E[4] = {EEdge::Solid, EEdge::Solid, EEdge::Solid, EEdge::Solid};
				Border(B, Rad, W, C, E);
			}
			else Box(B, Rad, Sh.Ink);
			return;
		}
		if (!IsUpright()) return;
		const FBox2f Own = Snap(R), S(T.TransformPoint(B.Min), T.TransformPoint(B.Max));
		const float Sigma = Sh.Blur * Z / 2, Reach = Sigma * 2.6f;
		if (!Wants(S.ExpandBy(Reach))) return;
		const FInk C = Colours(Sh.Ink);
		// The curve does not know round corners, so the box that casts the shadow is a little smaller there.
		const float Round_ = FMath::Max3(Rad[0], Rad[1], FMath::Max(Rad[2], Rad[3])) * Z, Less = FMath::Min(Round_ * .12f, Sigma * .5f);
		const FBox2f Cast(S.Min + Less, S.Max - Less);
		TArray<float, TInlineAllocator<32>> X, Y;
		const auto Marks = [&](TArray<float, TInlineAllocator<32>>& M, float A, float D, float OwnA, float OwnB)
		{
			for (const float K : {-2.6f, -1.8f, -1.2f, -.7f, -.3f, 0.f, .3f, .7f, 1.2f, 1.8f, 2.6f}) { M.Add(FMath::Min(A + K * Sigma, FMath::Max((A + D) / 2, A - 2.6f * Sigma))); M.Add(FMath::Max(D - K * Sigma, FMath::Min((A + D) / 2, D + 2.6f * Sigma))); }
			if (bHollow) { M.Add(OwnA); M.Add(OwnB); }
			M.Sort();
			for (int32 I = M.Num() - 1; I > 0; --I) if (M[I] - M[I - 1] < .05f) M.RemoveAt(I);
		};
		Marks(X, S.Min.X, S.Max.X, Own.Min.X, Own.Max.X);
		Marks(Y, S.Min.Y, S.Max.Y, Own.Min.Y, Own.Max.Y);
		const auto Dark = [&](float Px, float Py) { return FMath::Max(0.f, Bell((Px - Cast.Min.X) / Sigma) - Bell((Px - Cast.Max.X) / Sigma)) * FMath::Max(0.f, Bell((Py - Cast.Min.Y) / Sigma) - Bell((Py - Cast.Max.Y) / Sigma)); };
		TArray<SlateIndex> Ids;
		for (const float Py : Y) for (const float Px : X)
		{
			const bool bRim = Px == X[0] || Px == X.Last() || Py == Y[0] || Py == Y.Last();
			Ids.Add(Point(FVector2f(Px, Py), FInk(C.R, C.G, C.B, bRim ? 0 : C.A * Dark(Px, Py))));
		}
		for (int32 J = 0; J + 1 < Y.Num(); ++J)
			for (int32 I = 0; I + 1 < X.Num(); ++I)
			{
				if (bHollow && X[I] >= Own.Min.X - .01f && X[I + 1] <= Own.Max.X + .01f && Y[J] >= Own.Min.Y - .01f && Y[J + 1] <= Own.Max.Y + .01f) continue;
				const int32 A = J * X.Num() + I, D = A + X.Num();
				Face(Ids[A], Ids[A + 1], Ids[D + 1]);
				Face(Ids[A], Ids[D + 1], Ids[D]);
			}
		if (!bHollow) return;
		// Between a round corner and the square one that was left out.
		float OwnRad[4];
		FBox2f Same;
		Corners(R, Radius, Same, OwnRad);
		const FVector2f At[4] = {Own.Min, FVector2f(Own.Max.X, Own.Min.Y), Own.Max, FVector2f(Own.Min.X, Own.Max.Y)}, Dir[4] = {FVector2f(1, 1), FVector2f(-1, 1), FVector2f(-1, -1), FVector2f(1, -1)};
		for (int32 K = 0; K < 4; ++K)
		{
			if (OwnRad[K] < 1) continue;
			const int32 Steps = StepsOf(OwnRad[K]);
			const SlateIndex Tip = Point(At[K], FInk(C.R, C.G, C.B, C.A * Dark(At[K].X, At[K].Y)));
			SlateIndex Last = 0;
			for (int32 I = 0; I <= Steps; ++I)
			{
				const float A = UE_PI + UE_HALF_PI * (K + (float)I / Steps);
				const FVector2f P = At[K] + (Dir[K] + FVector2f(FMath::Cos(A), FMath::Sin(A))) * OwnRad[K];
				const SlateIndex Now = Point(P, FInk(C.R, C.G, C.B, C.A * Dark(P.X, P.Y)));
				if (I) Face(Tip, Last, Now);
				Last = Now;
			}
		}
	}

	// ---- letters and pictures ----
	void FPageCanvas::Letters(const FShaped& Text, int32 From, int32 To, FVector2f Base, const FFont& Font, const FInk& InkOf, float Blur)
	{
		if (From >= To || InkOf.A <= 0) return;
		const float Z = Zoom();
		float Pixels = Font.Size * Z;
		if (Pixels < 1.5f) return;
		Pixels = Pixels < 24 ? FMath::RoundToFloat(Pixels * 8) / 8 : FMath::RoundToFloat(Pixels * 2) / 2;
		const float X0 = Text.Glyphs[From].X, Wide = Text.Glyphs[To - 1].X + Text.Glyphs[To - 1].Advance - X0;
		const bool bUp = IsUpright();
		{
			FBox2f B(ForceInit);
			for (const FVector2f P : {FVector2f(-Font.Size * .3f, -Font.Size * 1.2f), FVector2f(Wide + Font.Size * .4f, Font.Size * .45f), FVector2f(-Font.Size * .3f, Font.Size * .45f), FVector2f(Wide + Font.Size * .4f, -Font.Size * 1.2f)}) B += T.TransformPoint(Base + P);
			if (!Wants(B.ExpandBy(1 + Blur * Z))) return;
		}
		const FInk Ink = Colours(InkOf);
		const float One = 1.f / Art.Size;
		FFonts& Fonts = FFonts::Get();
		TArray<FVector2f, TInlineAllocator<8>> Copies;
		float Part = 1;
		if (Blur > 0)
		{
			const float R = Blur * Z * .5f;
			for (int32 I = 0; I < 8; ++I) Copies.Add(FVector2f(FMath::Cos(UE_PI * I / 4), FMath::Sin(UE_PI * I / 4)) * R * (I % 2 ? 1 : .6f));
			Part = .24f;
		}
		else Copies.Add(FVector2f::ZeroVector);
		const FInk Thin(Ink.R, Ink.G, Ink.B, Ink.A * Part);
		// Light letters on a dark ground look thinner than dark ones on a light ground, so they get more cover, as in a browser.
		const int32 Light = FMath::Clamp(FMath::RoundToInt((.2126f * Ink.R + .7152f * Ink.G + .0722f * Ink.B) * 4), 0, 4);
		for (int32 I = From; I < To; ++I)
		{
			const FGlyph& G = Text.Glyphs[I];
			const FVector2f P = T.TransformPoint(Base + FVector2f(G.X - X0 + G.Dx, G.Dy));
			const float X = bUp ? FMath::FloorToFloat(P.X * 4 + .5f) / 4 : P.X, Y = bUp ? FMath::RoundToFloat(P.Y) : P.Y;
			const int32 Quarter = bUp ? FMath::RoundToInt((X - FMath::FloorToFloat(X)) * 4) & 3 : 0;
			const uint64 Key = (uint64)2 << 60 | (uint64)Light << 48 | (uint64)G.Face << 40 | (uint64)G.Id << 24 | (uint64)(FMath::RoundToInt(Pixels * 8) & 0xfffff) << 3 | (uint64)Quarter << 1 | (uint64)Font.bItalic;
			struct FPlace { int16 Left, Top; };
			static TMap<uint64, FPlace> Places;
			FSlot Slot = Art.Find(Key);
			if (!Slot.bValid)
			{
				const FGlyphImage Drawn = Fonts.Draw(G.Face, G.Id, Pixels, Quarter, Font.bItalic);
				TArray<FColor> Colour;
				Colour.SetNumUninitialized(Drawn.Grey.Num());
				static TArray<uint8> Curves[5];
				TArray<uint8>& Curve = Curves[Light];
				if (!Curve.Num()) for (int32 K = 0; K < 256; ++K) Curve.Add((uint8)FMath::RoundToInt(FMath::Pow(K / 255.f, 1 - .125f * Light) * 255));
				for (int32 K = 0; K < Drawn.Grey.Num(); ++K) Colour[K] = FColor(255, 255, 255, Curve[Drawn.Grey[K]]);
				Slot = Art.Add(Key, Drawn.Width, Drawn.Height, Colour);
				Places.Add(Key, {(int16)Drawn.Left, (int16)Drawn.Top});
			}
			if (Slot.W <= 0) continue;
			const FPlace Place = Places.FindRef(Key);
			const FBox2f Uv(FVector2f(Slot.X, Slot.Y) * One, FVector2f(Slot.X + Slot.W, Slot.Y + Slot.H) * One);
			for (const FVector2f& Copy : Copies)
			{
				if (bUp)
				{
					const FVector2f A(FMath::FloorToFloat(X) + Place.Left + Copy.X, Y - Place.Top + Copy.Y);
					Quad(FBox2f(A, A + FVector2f(Slot.W, Slot.H)), Thin, Uv);
					continue;
				}
				const FVector2f Ax = T.TransformVector(FVector2f(1 / Z, 0)), Ay = T.TransformVector(FVector2f(0, 1 / Z)), A = P + Ax * Place.Left - Ay * Place.Top + Copy;
				const SlateIndex V0 = Point(A, Thin, Uv.Min), V1 = Point(A + Ax * Slot.W, Thin, FVector2f(Uv.Max.X, Uv.Min.Y)), V2 = Point(A + Ax * Slot.W + Ay * Slot.H, Thin, Uv.Max), V3 = Point(A + Ay * Slot.H, Thin, FVector2f(Uv.Min.X, Uv.Max.Y));
				Face(V0, V1, V2);
				Face(V0, V2, V3);
			}
		}
	}

	void FPageCanvas::Picture(const FSlot& Slot, const FBox2f& R, const FInk& Ink, const float (&Radius)[4])
	{
		if (Slot.W <= 0) return;
		const float One = 1.f / Art.Size;
		const FBox2f Uv(FVector2f(Slot.X, Slot.Y) * One, FVector2f(Slot.X + Slot.W, Slot.Y + Slot.H) * One);
		if (IsUpright())
		{
			const FVector2f A = T.TransformPoint(R.Min), P(FMath::RoundToFloat(A.X), FMath::RoundToFloat(A.Y)), Size = T.TransformPoint(R.Max) - A;
			const FBox2f S(P, P + (FMath::Abs(Size.X - Slot.W) < 1.01f && FMath::Abs(Size.Y - Slot.H) < 1.01f ? FVector2f(Slot.W, Slot.H) : Size));
			if (!Wants(S)) return;
			FBox2f Same;
			float Rad[4];
			Corners(R, Radius, Same, Rad);
			if (Rad[0] < .25f && Rad[1] < .25f && Rad[2] < .25f && Rad[3] < .25f) { Quad(S, Ink, Uv); return; }
			TArray<FVector2f> Points;
			RoundPoints(S, Rad, Points);
			const FVector2f Of = S.Max - S.Min, Share = Uv.Max - Uv.Min;
			Convex(Points, [&](FVector2f) { return Ink; }, [&](FVector2f V) { return Uv.Min + (V - S.Min) / Of * Share; });
			return;
		}
		FVector2f P[4] = {R.Min, FVector2f(R.Max.X, R.Min.Y), R.Max, FVector2f(R.Min.X, R.Max.Y)};
		FBox2f B(ForceInit);
		for (FVector2f& V : P) { V = T.TransformPoint(V); B += V; }
		if (!Wants(B)) return;
		const SlateIndex A = Point(P[0], Ink, Uv.Min), C = Point(P[1], Ink, FVector2f(Uv.Max.X, Uv.Min.Y)), D = Point(P[2], Ink, Uv.Max), E = Point(P[3], Ink, FVector2f(Uv.Min.X, Uv.Max.Y));
		Face(A, C, D);
		Face(A, D, E);
	}

	// ---- drawings ----
	void FPageCanvas::Area(const FOutline& Screen, bool bEvenOdd, TFunctionRef<FInk(FVector2f)> Ink)
	{
		const FBox2f B = Screen.Bounds();
		if (!B.bIsValid || !Wants(B.ExpandBy(1))) return;
		// One line without dents is drawn as it is.
		if (Screen.Lines.Num() == 1)
		{
			const TArray<FVector2f>& P = Screen.Lines[0].Points;
			int32 Left = 0, Right = 0;
			float Turn = 0;
			for (int32 I = 0, N = P.Num(); I < N; ++I)
			{
				const FVector2f A = P[(I + 1) % N] - P[I], C = P[(I + 2) % N] - P[(I + 1) % N];
				const float X = FVector2f::CrossProduct(A, C);
				if (X > 1e-4f) ++Left; else if (X < -1e-4f) ++Right;
				Turn += FMath::Atan2(X, FVector2f::DotProduct(A, C));
			}
			if ((!Left || !Right) && FMath::Abs(FMath::Abs(Turn) - UE_TWO_PI) < .1f)
			{
				Convex(P, [&](FVector2f V) { return Colours(Ink(V)); }, [&](FVector2f) { return White; });
				return;
			}
		}
		const FVector2f A(FMath::FloorToFloat(FMath::Max(B.Min.X, Clip.Min.X)), FMath::FloorToFloat(FMath::Max(B.Min.Y, Clip.Min.Y))), E(FMath::CeilToFloat(FMath::Min(B.Max.X, Clip.Max.X)), FMath::CeilToFloat(FMath::Min(B.Max.Y, Clip.Max.Y)));
		const int32 W = (int32)(E.X - A.X), H = (int32)(E.Y - A.Y);
		if (W <= 0 || H <= 0) return;
		FOutline Local = Screen;
		Local.Turn(FMatrix2(-A));
		TArray<float> Mask;
		Cover(Local, bEvenOdd, W, H, Mask);
		struct FOpen { int32 X0, X1, Y0; };
		TArray<FOpen> Open, Next;
		const auto Emit = [&](int32 X0, int32 X1, int32 Y0, int32 Y1, float Part)
		{
			const FBox2f R(A + FVector2f(X0, Y0), A + FVector2f(X1, Y1));
			const auto P = [&](FVector2f V) { FInk C = Colours(Ink(V)); C.A *= Part; return Point(V, C); };
			const SlateIndex V0 = P(R.Min), V1 = P(FVector2f(R.Max.X, R.Min.Y)), V2 = P(R.Max), V3 = P(FVector2f(R.Min.X, R.Max.Y));
			Face(V0, V1, V2);
			Face(V0, V2, V3);
		};
		for (int32 Y = 0; Y <= H; ++Y)
		{
			Next.Reset();
			if (Y < H)
			{
				const float* const Row = Mask.GetData() + Y * W;
				for (int32 X = 0; X < W;)
				{
					const int32 V = FMath::RoundToInt(Row[X] * 255);
					int32 End = X + 1;
					while (End < W && FMath::RoundToInt(Row[End] * 255) == V) ++End;
					if (V >= 255)
					{
						const FOpen* const Same = Open.FindByPredicate([&](const FOpen& O) { return O.X0 == X && O.X1 == End; });
						Next.Add({X, End, Same ? Same->Y0 : Y});
					}
					else if (V > 0) Emit(X, End, Y, Y + 1, V / 255.f);
					X = End;
				}
			}
			for (const FOpen& O : Open) if (!Next.ContainsByPredicate([&](const FOpen& N) { return N.X0 == O.X0 && N.X1 == O.X1 && N.Y0 == O.Y0; })) Emit(O.X0, O.X1, O.Y0, Y, 1);
			Swap(Open, Next);
		}
	}

	void FPageCanvas::Line(FVector2f A, FVector2f B, float Width, const FInk& Ink)
	{
		FOutline L;
		L.Lines.Add({{T.TransformPoint(A), T.TransformPoint(B)}, false});
		Lines(L, Width * Zoom(), Ink, false);
	}

	void FPageCanvas::Lines(const FOutline& Screen, float Width, const FInk& InkOf, bool bRound)
	{
		if (Width <= 0 || InkOf.A <= 0) return;
		FInk Ink = Colours(InkOf);
		if (Width < 1) { Ink.A *= Width; Width = 1; }
		const float Half = Width / 2;
		const FInk None(Ink.R, Ink.G, Ink.B, 0);
		for (const FOutline::FLine& L : Screen.Lines)
		{
			TArray<FVector2f> P;
			for (const FVector2f& V : L.Points) if (!P.Num() || !P.Last().Equals(V, .05f)) P.Add(V);
			if (L.bClosed && P.Num() > 2 && P.Last().Equals(P[0], .05f)) P.Pop();
			const int32 N = P.Num();
			FBox2f B(ForceInit);
			for (const FVector2f& V : P) B += V;
			if (!B.bIsValid || !Wants(B.ExpandBy(Half + 1))) continue;
			if (N == 1) { if (bRound) { TArray<FVector2f> C; for (int32 I = 0; I < 12; ++I) C.Add(P[0] + FVector2f(FMath::Cos(UE_TWO_PI * I / 12), FMath::Sin(UE_TWO_PI * I / 12)) * Half); Convex(C, [&](FVector2f) { return Ink; }, [&](FVector2f) { return White; }); } continue; }
			const bool bClosed = L.bClosed && N > 2;
			SlateIndex Last[4] = {};
			bool bLast = false;
			const auto Row = [&](FVector2f C, FVector2f Side, float Seen)
			{
				const FInk K(Ink.R, Ink.G, Ink.B, Ink.A * Seen);
				const float In = FMath::Max(0.f, Half - .5f), Out = Half + .5f;
				const SlateIndex Now[4] = {Point(C + Side * Out, None), Point(C + Side * In, K), Point(C - Side * In, K), Point(C - Side * Out, None)};
				if (bLast) for (int32 I = 0; I < 3; ++I) { Face(Last[I], Last[I + 1], Now[I + 1]); Face(Last[I], Now[I + 1], Now[I]); }
				FMemory::Memcpy(Last, Now, sizeof(Last));
				bLast = true;
			};
			const auto Dir = [&](int32 I) { return (P[(I + 1) % N] - P[I]).GetSafeNormal(); };
			const auto SideOf = [](FVector2f D) { return FVector2f(-D.Y, D.X); };
			const int32 Segments = bClosed ? N : N - 1;
			const auto Join = [&](FVector2f C, FVector2f D0, FVector2f D1)
			{
				const FVector2f S0 = SideOf(D0), S1 = SideOf(D1), M = S0 + S1;
				const float Len = M.SizeSquared();
				if (Len > 1.2f) { Row(C, M * (2 / Len), 1); return; }
				// A sharp turn: end here and begin again, with a round knee between.
				Row(C, S0, 1);
				bLast = false;
				if (Half > .8f) { TArray<FVector2f> K; const int32 Num = FMath::Clamp((int32)(Half * 3), 8, 24); for (int32 I = 0; I < Num; ++I) K.Add(C + FVector2f(FMath::Cos(UE_TWO_PI * I / Num), FMath::Sin(UE_TWO_PI * I / Num)) * Half); Convex(K, [&](FVector2f) { return Ink; }, [&](FVector2f) { return White; }); }
				Row(C, S1, 1);
			};
			const float Cap = bRound && !bClosed ? Half : 0;
			if (!bClosed)
			{
				const FVector2f D = Dir(0), S = SideOf(D);
				if (Cap > .8f) for (int32 I = 0; I < 5; ++I) { const float A = UE_HALF_PI * I / 5; Row(P[0] - D * (Cap * FMath::Cos(A)), S * FMath::Max(.02f, FMath::Sin(A)), I ? 1 : 0); }
				else Row(P[0] - D * (Cap + .5f), S, 0);
				Row(P[0] + D * (Cap > .8f ? 0 : .5f), S, 1);
			}
			else Join(P[0], Dir(N - 1), Dir(0));
			for (int32 I = 1; I < Segments; ++I) Join(P[I % N], Dir(I - 1), Dir(I % N));
			if (!bClosed)
			{
				const FVector2f D = Dir(N - 2), S = SideOf(D);
				Row(P[N - 1] - D * (Cap > .8f ? 0 : .5f), S, 1);
				if (Cap > .8f) for (int32 I = 4; I >= 0; --I) { const float A = UE_HALF_PI * I / 5; Row(P[N - 1] + D * (Cap * FMath::Cos(A)), S * FMath::Max(.02f, FMath::Sin(A)), I ? 1 : 0); }
				else Row(P[N - 1] + D * (Cap + .5f), S, 0);
			}
			else Join(P[0], Dir(N - 1), Dir(0));
		}
	}
}
