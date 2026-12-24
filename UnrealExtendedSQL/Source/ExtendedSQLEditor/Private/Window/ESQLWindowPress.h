// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWindowKit.h"
#include "ESQLWindowStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

namespace ESQL::Window
{
	/** A text that takes its size and weight from the container it is in, unless its class sets them. */
	class SLabel final : public STextBlock
	{
	public:
		SLATE_BEGIN_ARGS(SLabel) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FString& Words, const FString& InClass, bool bWrap);
		/** What CSS would inherit. */
		void Inherit(float Pixels, int32 Weight);

	private:
		FString Class;
	};

	/** Every button of the window. It draws its own box, because CSS dims a disabled button and Slate greys it. */
	class SPress final : public SButton
	{
	public:
		SLATE_BEGIN_ARGS(SPress) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FItems& Content, const FString& InClass, TFunction<void(SPress&)> InClick);
		/** The container around the button: title tabs tree seg foot tools bar. */
		void Within(const FString& Where);
		/** Shows the hover look while this is true. A list marks its current line with it. */
		void SetMarked(TFunction<bool()> In) { Marked = MoveTemp(In); }
		/** The command of a right click. */
		void SetMenu(const FString& In) { Menu = In; }

		virtual FVector2D ComputeDesiredSize(float) const override;
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32, const FWidgetStyle&, bool) const override;
		virtual const FSlateBrush* GetFocusBrush() const override { return Style::None(); }
		virtual void OnMouseEnter(const FGeometry&, const FPointerEvent&) override;
		virtual void OnMouseLeave(const FPointerEvent&) override;
		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override;

	private:
		struct FLook
		{
			FLinearColor Fill = FLinearColor::Transparent, Edge = FLinearColor::Transparent;
			TOptional<FLinearColor> Ink;
		};
		FString Class, Where, Menu;
		TFunction<void(SPress&)> Click;
		TFunction<bool()> Marked;
		TSharedPtr<SFlex> Line;
		FLook Normal, Hovered;
		FVector2f Least = FVector2f(0, 29), Most = FVector2f(1e6f, 1e6f);
		FVector4f Corners = FVector4f(4, 4, 4, 4);
		bool bTab = false, bFaint = false;

		void Restyle();
	};

	/** The ring that shows which control has the keyboard. */
	bool ShowsFocus();
	void PaintRing(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, float Radius);
}
