// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESGCanvas.h"
#include "ESGDocument.h"

namespace ESG::Page
{
	/** Goes through the page in the order in which it is painted. It paints it, or finds out what lies on top at a place. */
	class FPainter
	{
	public:
		FPainter(FPage& InPage, FPageCanvas* InCanvas) : Page(InPage), Canvas(InCanvas) {}

		void Paint(float Scale);
		FElement* Find(FVector2f At);
		/** The place of a part of a drawing, without the width of its lines. */
		static FBox2f DrawnBox(FPage& Page, const FElement& E);
		/** Where a drawing's own coordinates lie in its box. */
		static FMatrix2 ViewOf(const FElement& Svg);
		/** Where a box in a drawing lies, seen from the box around the drawing. */
		static FMatrix2 ForeignOf(const FElement& E);

	private:
		struct FNow
		{
			FMatrix2 T;
			FBox2f Clip;
			float Alpha = 1;
			FPageCanvas::FColours Colours;
			TArray<FShadow> Drops;
			FBox2f RoundBox = FBox2f(ForceInit);
			float Round[4] = {};
		};
		struct FLayered { FElement* E; FNow Around; int32 Z; int32 Order; };
		/** The boxes of one element that stand out of the flow. They come out from the lowest layer to the highest. */
		struct FLayers
		{
			void Add(FLayered&& L);
			bool Take(FLayered& Out);

		private:
			struct FPlace { int32 Z, Order, At; };
			TArray<FLayered> List;
			TArray<FPlace> Heap;
		};
		struct FShape { const FElement* E; FOutline Outline; FMatrix2 M; float Alpha; };

		static bool IsContext(const FElement& E);
		static bool IsLayered(const FElement& E) { return E.Style->Position != EPosition::Static || IsContext(E); }
		FNow Enter(const FElement& E, const FNow& Around) const;
		/** Whether anything in it can lie where we look. */
		bool Near(const FElement& E, const FNow& Now) const;
		/** Numbers all elements and finds out how far each one reaches, once after every change. */
		void Measure();
		static void Reach(FElement& E);
		void Context(FElement& E, const FNow& Now);
		void Flow(FElement& E, const FNow& Now);
		void Child(FElement& E, const FNow& Around);
		/** Puts a box that stands outside of the flow into the layers where it belongs. */
		void Layer(FElement& L, const FElement& Holder, const FNow& Around);
		void Frame(FElement& E, const FNow& Now);
		void Content(FElement& E, const FNow& Now);
		void Run(FElement& E, const FRun& R, const FNow& Now);
		void Bars(const FElement& E, const FNow& Now);
		void Field(const FElement& E, const FNow& Now);
		void Drawing(const FElement& Svg, const FNow& Now);
		void Asset(const FElement& E, const FNow& Now);
		void Shapes(const FElement& E, const FMatrix2& M, float Alpha, float Fine, TFunctionRef<void(const FShape&)> Each) const;
		void Foreign(const FElement& E, const FMatrix2& M, const FNow& Now);
		bool Outline(const FElement& E, float Fine, FOutline& Out) const;
		void Load(const FNow& Now);
		bool Touches(const FNow& Now, const FBox2f& R) const;
		static void Number(FElement& E, int32& Next);
		static void Radii(const FElement& E, float (&Out)[4]);

		/** The colour of a place, for a fill or a line of a drawing. */
		struct FPaint
		{
			FInk Ink;
			TSharedPtr<FRamp> Ramp;
			FVector2f From = FVector2f::ZeroVector, Way = FVector2f::ZeroVector;
			FMatrix2 Back;
			const FElement* Pattern = nullptr;
			FInk At(FVector2f Screen) const;
		};
		bool PaintOf(const FDye& Dye, const FElement& E, const FShape& Shape, float Opacity, FPaint& Out) const;
		static const FElement* Linked(const FElement& From, const FStr* Id);
		void Patterned(const FElement& Pattern, const FShape& Shape, const FNow& Now);

		FPage& Page;
		FPageCanvas* Canvas;
		FVector2f Probe = FVector2f::ZeroVector;
		FElement* Hit = nullptr;
		FLayers* Layers = nullptr;
		/** Looks for places and not for what the pointer can hit. */
		bool bMeasures = false;
		/** Boxes for the layers of an element that comes later. */
		TMap<const FElement*, TArray<FLayered>> Waiting;
	};
}
