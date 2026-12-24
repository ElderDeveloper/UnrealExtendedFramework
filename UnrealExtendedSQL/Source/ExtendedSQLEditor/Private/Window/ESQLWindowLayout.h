// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SPanel.h"

struct FSlateBrush;

namespace ESQL::Window
{
	/** One entry of a row or column. A widget becomes one by itself, None() is left out without a gap. */
	struct FItem
	{
		TSharedRef<SWidget> Widget;
		/** Takes this share of the free room, as flex: 1. */
		float Grow = 0;
		/** Gives way when there is too little room, as min-width: 0. */
		float Shrink = 0;
		/** A fixed length in the direction of the row or column. */
		float Basis = -1;
		/** A part of the whole length, from 0 to 1. */
		float Share = 0;
		/** The full height of the row, or the full width of a column. */
		bool bFill = false;

		template <typename T, typename = std::enable_if_t<std::is_base_of_v<SWidget, T>>>
		FItem(const TSharedRef<T>& In) : Widget(In) {}
	};
	using FItems = TArray<FItem>;

	enum class EJustify : uint8 { Start, Center, Between, End };
	enum class EAlign : uint8 { Center, Stretch, Start };

	struct FFlex
	{
		bool bColumn = false, bWrap = false;
		float Gap = 8;
		FMargin Pad = FMargin(0);
		EJustify Justify = EJustify::Start;
		EAlign Align = EAlign::Center;
		const FSlateBrush* Back = nullptr;
		FVector2f Min = FVector2f::ZeroVector;
		FVector2f Max = FVector2f(1e6f, 1e6f);
		TOptional<FLinearColor> Ink;
	};

	/** A CSS flex box with a background. The rows, columns, bars, cards and sections of the kit are made of it. */
	class SFlex final : public SPanel
	{
	public:
		class FSlot : public TSlotBase<FSlot>
		{
		public:
			explicit FSlot(const FItem& In) : TSlotBase<FSlot>(In.Widget), Item(In) {}
			FItem Item;
		};

		SLATE_BEGIN_ARGS(SFlex) {}
		SLATE_END_ARGS()

		SFlex();
		void Construct(const FArguments&, const FItems& Items, const FFlex& InShape);
		void SetItems(const FItems& Items);
		/** Changes the fixed length of one entry. */
		void SetBasis(int32 Index, float Pixels);

		FFlex Shape;

		virtual void OnArrangeChildren(const FGeometry& Geometry, FArrangedChildren& Out) const override;
		virtual FVector2D ComputeDesiredSize(float) const override;
		virtual FChildren* GetChildren() override { return &Children; }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32, const FWidgetStyle&, bool) const override;
		virtual void Tick(const FGeometry& Geometry, double, float) override;

	private:
		struct FPlaced { int32 Index; float Main, Cross; };
		struct FLine { TArray<FPlaced> Items; float Main = 0, Cross = 0; };

		TPanelChildren<FSlot> Children;
		/** The width of the last frame. A wrapped row needs it to know its height. */
		mutable float Width = 0;

		TArray<FLine> Lines(float Room) const;
		void Flex(FLine& Line, float Room) const;
	};
}
