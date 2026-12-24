// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWindowKit.h"
#include "Widgets/SPanel.h"

class SScrollBar;

namespace ESQL::Window
{
	/** A thin scroll bar with the browser's small arrows at its ends. It takes no room while everything is in view.
	 * Bar is the scroll bar in it, to pass to a list or a text as its external one. */
	FItem ThinBar(EOrientation Way, TSharedPtr<SScrollBar>& Bar);

	/** Shows a part of larger content and scrolls both ways, with both bars at the edges of the view. */
	class SPan final : public SPanel
	{
	public:
		SLATE_BEGIN_ARGS(SPan) {}
		SLATE_END_ARGS()

		SPan();
		void Construct(const FArguments&, const FWidget& Content);

		FVector2f Offset = FVector2f::ZeroVector;
		FVector2f View() const { return Room; }
		void ScrollTo(FVector2f NewOffset);
		/** Scrolls until the widget is in view. A new view does it as soon as it knows its size. */
		void Reveal(const TSharedRef<SWidget>& Widget);

		virtual void OnArrangeChildren(const FGeometry& Geometry, FArrangedChildren& Out) const override;
		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Widget, bool bEnabled) const override;
		virtual FVector2D ComputeDesiredSize(float) const override;
		virtual FChildren* GetChildren() override { return &Children; }
		virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
		virtual void Tick(const FGeometry& Geometry, double, float) override;

	private:
		class FSlot : public TSlotBase<FSlot>
		{
		public:
			using TSlotBase<FSlot>::TSlotBase;
		};
		TPanelChildren<FSlot> Children; // The content, the bar at the right, the bar at the bottom.
		TSharedPtr<SScrollBar> Bars[2];
		FVector2f Room = FVector2f::ZeroVector;
		TWeakPtr<SWidget> Awaited;

		FVector2f Need() const { return FVector2f(Children[0].GetWidget()->GetDesiredSize()); }
		/** The view without the bars that are needed. */
		FVector2f Inside(FVector2f Size) const;
	};
}
