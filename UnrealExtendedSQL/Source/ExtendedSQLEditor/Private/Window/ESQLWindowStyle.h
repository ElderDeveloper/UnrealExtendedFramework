// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Layout/Margin.h"

struct FSlateBrush;
struct FScrollBarStyle;
struct FPaintGeometry;
class FSlateWindowElementList;

/** The colours, fonts, boxes and icons of Documents/UnrealExtendedSQLEditor.html. All sizes are CSS pixels. */
namespace ESQL::Window::Style
{
	/** "#rgb", "#rgba", "#rrggbb", "#rrggbbaa" or a name of the CSS: txt sub blue green gold red violet white ... */
	FLinearColor Color(const TCHAR* Text);
	FLinearColor Color(const FString& Text);

	/** Weight is the CSS number. Segoe UI and Consolas, else the engine's fonts. */
	FSlateFontInfo Font(float Pixels = 13, int32 Weight = 400, bool bMono = false, bool bItalic = false);

	/** One filled box with an edge. The same arguments return the same brush, which stays valid. */
	const FSlateBrush* Box(const FLinearColor& Fill, const FLinearColor& Edge = FLinearColor::Transparent,
		FVector4f Radius = FVector4f(0, 0, 0, 0), float EdgeWidth = 1);
	const FSlateBrush* Box(const TCHAR* Fill, const TCHAR* Edge = TEXT("#0000"), float Radius = 0);

	/** A white picture from Resources/Icons, tinted by whoever draws it. */
	const FSlateBrush* Icon(const FString& Name, FVector2f Size = FVector2f(16, 16));
	bool HasIcon(const FString& Name);
	const FSlateBrush* Shadow();
	const FSlateBrush* Dots();
	const FSlateBrush* None();
	const FScrollBarStyle& ScrollBar();
	/** The arrows at both ends of a scroll bar. */
	const FSlateBrush* ScrollTrack(bool bDown);
	/** Draws a brush in its own colour, which FSlateDrawElement::MakeBox does not do by itself. */
	void Paint(FSlateWindowElementList& Out, int32 Layer, const FPaintGeometry& Where, const FSlateBrush* Brush, const FLinearColor& Tint = FLinearColor::White);

	/** True when a class list such as "clear icon" holds this word. */
	bool Has(const FString& Class, const TCHAR* Word);

	/** Sizes that depend on the window's width, as in the CSS media rules. */
	struct FMetrics
	{
		float Width = 1600;
		float Left = 225, Right = 315, Row = 42;
		float CellPad = 12, TreePad = 27, FindWidth = 180, LabelShare = .34f;
		float GridFont = 13;
		FMargin Tab = FMargin(15, 8), Tools = FMargin(11, 9), Fields = FMargin(12, 13, 12, 15);

		static FMetrics For(float Width);
		/** A width in the same range needs no redraw. */
		static int32 Range(float Width);
	};

	/** The measures of the window that is being drawn. */
	const FMetrics& Metrics();
	void SetMetrics(const FMetrics& Value);
	/** The CSS rule max-width. Use it to leave out what the HTML hides there. */
	bool Below(float Width);
}
