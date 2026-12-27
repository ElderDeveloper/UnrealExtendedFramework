// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESGStyle.h"
#include "Rendering/RenderingCommon.h"
#include "Rendering/SlateRenderTransform.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"

class UTexture2D;
class FSlateWindowElementList;

namespace ESG::Page
{
	using FMatrix2 = FSlateRenderTransform;

	/** Lines of a drawing, with its curves cut into short pieces. */
	struct FOutline
	{
		struct FLine { TArray<FVector2f> Points; bool bClosed = false; };
		TArray<FLine> Lines;

		void ReadPath(FStringView D, float Fine);
		void AddEllipse(float Cx, float Cy, float Rx, float Ry, float Fine);
		void AddBox(float X, float Y, float W, float H, float Rx, float Ry, float Fine);
		void Turn(const FMatrix2& T);
		FBox2f Bounds() const;
		bool Holds(FVector2f P) const;
		float Distance(FVector2f P) const;
		/** The area that a pen of this width covers, as closed lines. Cap and join: 0 plain, 1 round, 2 square. */
		FOutline Stroke(float Width, uint8 Cap, uint8 Join, const TArray<float>& Dash, float DashFrom) const;
	};
	/** How much of each pixel an area covers, 0 to 1. */
	void Cover(const FOutline& Area, bool bEvenOdd, int32 W, int32 H, TArray<float>& Out);

	/** A part of the shared picture. */
	struct FSlot { int32 X = 0, Y = 0, W = 0, H = 0; bool bValid = false; };

	/** One texture for letters, small drawings and patterns. */
	class FSheetOfArt
	{
	public:
		/** Pixels in each direction. */
		int32 Size;

		explicit FSheetOfArt(int32 InSize = 2048);
		/** Takes a texture of twice the size, for a window that needs more than this one holds. */
		bool Grow();
		FSlot Find(uint64 Key) const { const FSlot* const S = Slots.Find(Key); return S ? *S : FSlot(); }
		/** Keeps a picture with one byte each for blue, green, red and cover. */
		FSlot Add(uint64 Key, int32 W, int32 H, TConstArrayView<FColor> Pixels);
		/** An asset looks different now. The painter will ask for it again. */
		void Forget(uint32 Asset);
		void Upload();
		/** Rises whenever everything was thrown away, so that what was drawn before is no longer right. */
		int32 Era = 0;
		TArray<FColor> Pixels;
		TStrongObjectPtr<UTexture2D> Texture;
		FSlateBrush Brush;

	private:
		void Make();
		void Clear();
		struct FShelf { int32 Y, H, X; };
		TArray<FShelf> Shelves;
		TMap<uint64, FSlot> Slots;
		FIntRect Changed;
		int32 Bottom = 0;
	};

	/** Collects triangles for Slate. All places are in pixels of the screen, from the corner of the page. */
	class FPageCanvas
	{
	public:
		struct FColours
		{
			/** Three rows, for saturate(), brightness() and grayscale(). */
			float M[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
			bool bPlain = true;
			FInk operator()(const FInk& C) const;
			void Add(const FFilter& F);
			uint32 Hash() const { return bPlain ? 0 : FCrc::MemCrc32(M, sizeof(M)); }
		};
		struct FBatch { FBox2f Clip; int32 First = 0, Num = 0, FirstPoint = 0; };

		explicit FPageCanvas(FSheetOfArt& InArt) : Art(InArt) {}
		void Start();
		void Submit(FSlateWindowElementList& Out, int32 Layer, const FMatrix2& Window) const;

		// ---- state ----
		FMatrix2 T;
		float Alpha = 1;
		FColours Colours;
		FBox2f Clip;
		/** Round corners of what cuts everything off, for boxes that fill them. */
		FBox2f RoundBox;
		float Round[4] = {};
		float Zoom() const;
		bool IsUpright() const;

		// ---- drawing, in the coordinates of T ----
		void Box(const FBox2f& R, const float (&Radius)[4], const FInk& Ink);
		void Gradient(const FBox2f& R, const float (&Radius)[4], const FGradient& G, const FBox2f& Of);
		void Tiles(const FBox2f& R, const float (&Radius)[4], const FGradient& G, FVector2f Origin, FVector2f Tile);
		void Border(const FBox2f& R, const float (&Radius)[4], const float (&Width)[4], const FInk (&Ink)[4], const EEdge (&Edge)[4]);
		void Shadow(const FBox2f& R, const float (&Radius)[4], const FShadow& S, bool bHollow);
		void Letters(const FShaped& Text, int32 From, int32 To, FVector2f Base, const FFont& Font, const FInk& Ink, float Blur = 0);
		void Picture(const FSlot& Slot, const FBox2f& R, const FInk& Ink, const float (&Radius)[4]);
		void Polygon(const TArray<FVector2f>& Points, const FInk& Ink);
		/** Any area, in pixels of the screen. */
		void Area(const FOutline& Screen, bool bEvenOdd, TFunctionRef<FInk(FVector2f)> Ink);
		void Lines(const FOutline& Screen, float Width, const FInk& Ink, bool bRound);
		void Line(FVector2f A, FVector2f B, float Width, const FInk& Ink);

		TArray<FSlateVertex> Vertices;
		TArray<SlateIndex> Indices;
		TArray<FBatch> Batches;
		FSheetOfArt& Art;

	private:
		FBox2f Snap(const FBox2f& R) const;
		void Corners(const FBox2f& R, const float (&Radius)[4], FBox2f& Screen, float (&Out)[4]) const;
		SlateIndex Point(FVector2f P, const FInk& Ink, FVector2f Uv);
		SlateIndex Point(FVector2f P, const FInk& Ink) { return Point(P, Ink, White); }
		void Face(SlateIndex A, SlateIndex B, SlateIndex C) { Indices.Add(A); Indices.Add(B); Indices.Add(C); Batches.Last().Num += 3; }
		void Quad(const FBox2f& R, const FInk& Ink, const FBox2f& Uv);
		void Quad(const FBox2f& R, const FInk& Ink) { Quad(R, Ink, FBox2f(White, White)); }
		/** Answers whether anything of this place is to be seen, and makes sure that the right part is cut off. */
		bool Wants(const FBox2f& Screen);
		/** A filled shape without dents, with soft edges. */
		void Convex(const TArray<FVector2f>& Points, TFunctionRef<FInk(FVector2f)> Ink, TFunctionRef<FVector2f(FVector2f)> Uv);
		static void RoundPoints(const FBox2f& R, const float (&Radius)[4], TArray<FVector2f>& Out);
		FVector2f White;
	};

	/** Colours of a gradient along its line or from its middle, with the places as shares of the way. */
	struct FRamp
	{
		TArray<TPair<float, FInk>> Stops;
		bool bRepeats = false;
		FInk At(float T) const;
		static FRamp Of(const FGradient& G, float Way, float Soft);
	};
	/** A piece of a gradient as a picture. */
	void DrawGradient(const FGradient& G, FVector2f Size, int32 W, int32 H, TArray<FColor>& Out);
}
