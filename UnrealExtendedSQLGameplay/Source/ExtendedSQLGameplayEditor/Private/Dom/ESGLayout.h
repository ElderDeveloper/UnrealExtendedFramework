// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESGNode.h"

namespace ESG::Page
{
	/** Gives each element its place, as CSS describes it. Only what changed is worked out again. */
	class FLayout
	{
	public:
		explicit FLayout(FFonts& InFonts) : Fonts(InFonts) {}

		/** Lays out the whole page for a window of this size. */
		void Run(FElement& Root, float Width, float Height);
		/** The box that a loose element is placed in. */
		static FElement* FrameOf(const FElement& Element, FElement& Root);
		/** Whether two styles put a box at different places. */
		static bool SamePlace(const FStyle& A, const FStyle& B);
		/** Buttons and fields are as wide as their content, also as blocks. */
		static bool IsControl(const FElement& E);

		/** Where a letter of a run begins, from the start of its line. */
		static float LetterX(const FRun& Run, const FLine& Line, int32 Letter);

		/** Where a text stood in the last layout, from the corner of the box that holds its lines. Who asks for one after the other keeps the hint. */
		struct FHint { const FElement* Block = nullptr; int32 Run = 0, At = 0; };
		bool TextBox(const FElement& Block, const FTextNode& Node, FHint& Hint, FBox2f& Out) const;

		int32 Boxes = 0;

	private:
		using FPoint = FVector2f;
		struct FTrackSize { float Base = 0, Limit = 0, Flex = 0; bool bMinAuto = false, bMinContent = false, bMaxContent = false, bAutoMax = false, bIntrinsicMax = false, bLimitMin = false; };
		struct FCell { FKid Kid; int32 Col = 0, Row = 0, Cols = 1, Rows = 1; };

		void Gather(FElement& E);
		void GatherFrom(FElement& From, FElement& E, int32& Open);
		void Edges(FElement& E, float Around) const;
		static float Frame(const FElement& E, bool bAcross) { return bAcross ? E.Border[1] + E.Border[3] + E.Padding[1] + E.Padding[3] : E.Border[0] + E.Border[2] + E.Padding[0] + E.Padding[2]; }
		static float Outside(const FElement& E, bool bAcross) { return bAcross ? E.Margin[1] + E.Margin[3] : E.Margin[0] + E.Margin[2]; }
		float Limit(const FElement& E, float Size, float Around, bool bAcross) const;
		float SizeOf(const FElement& E, const FLen& Len, float Around, bool bAcross) const;

		FPoint Box(FElement& E, const FFit& Fit, bool bMeasure = false);
		void Widths(FElement& E, float& Least, float& Most, bool bInside = false);
		void KidWidths(FElement& E, const FKid& Kid, float& Least, float& Most);

		float Inside(FElement& E, float W, float H);
		float Flow(FElement& E, float W, float H);
		float Flex(FElement& E, float W, float H);
		float Grid(FElement& E, float W, float H);
		float Table(FElement& E, float W, float H);
		float Paper(FElement& E, float W, float H);
		float Field(FElement& E, float W, float H);
		void PlaceLoose(FElement& Of, FElement& E);
		void PlaceAll(FElement& E);
		/** Boxes inside of a drawing, in the units of the drawing. */
		void Foreign(FElement& In, FElement& Svg);
		void Reach(FElement& E, bool bLoose) const;
		void Put(FElement& E, FElement& Holder, float X, float Y, float W, float H);

		void GridTracks(const FTracks& From, float Room, float Gap, int32 Kids, TArray<FTrack>& Out) const;
		void PlaceCells(FElement& E, TArray<FCell>& Cells, int32& Cols, int32& Rows);
		TArray<FTrackSize> SizeTracks(TArray<FTrack>& Tracks, float Room, float Gap, bool bStretch, TFunctionRef<void(int32 Cell, float& Least, float& Most, float& Auto)> Contribution, const TArray<FCell>& Cells, bool bCols, bool bLeast = false);
		void TableRows(FElement& E, TArray<TArray<FElement*>>& Rows, TArray<FElement*>& RowBoxes);
		void TableWidths(FElement& E, const TArray<TArray<FElement*>>& Rows, TArray<float>& Least, TArray<float>& Most, TArray<float>& Set, TArray<float>& Share);

		// lines, ESGLines.cpp
		void ReadRun(FElement& E, FRun& Run, struct FInlineText& Out);
		void RunWidths(FElement& E, FRun& Run);
		float LayRun(FElement& E, FRun& Run, float W, float H);
		void MoveRun(FElement& E, FRun& Run, float X, float Y);
		/** Moves everything inside a box down. */
		void Lower(FElement& E, float By);
		static float LastBase(const FElement& E);

		FFonts& Fonts;
		FElement* Root = nullptr;
	};
}
