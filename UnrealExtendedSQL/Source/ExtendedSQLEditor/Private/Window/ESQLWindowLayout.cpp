// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowLayout.h"

#include "Layout/ArrangedChildren.h"
#include "Rendering/DrawElements.h"
#include "Styling/SlateBrush.h"

namespace ESQL::Window
{
SFlex::SFlex() : Children(this)
{
	SetCanTick(false);
}

void SFlex::Construct(const FArguments&, const FItems& Items, const FFlex& InShape)
{
	Shape = InShape;
	SetCanTick(Shape.bWrap);
	SetItems(Items);
}

void SFlex::SetItems(const FItems& Items)
{
	Children.Empty();
	for (const FItem& Item : Items)
		if (Item.Widget != SNullWidget::NullWidget) Children.AddSlot(FSlot::FSlotArguments(MakeUnique<FSlot>(Item)));
	Invalidate(EInvalidateWidgetReason::Layout);
}

void SFlex::SetBasis(int32 Index, float Pixels)
{
	if (Index < 0 || Index >= Children.Num()) return;
	Children[Index].Item.Basis = Pixels;
	Invalidate(EInvalidateWidgetReason::Layout);
}

TArray<SFlex::FLine> SFlex::Lines(float Room) const
{
	TArray<FLine> Result;
	Result.AddDefaulted();
	for (int32 I = 0; I < Children.Num(); ++I)
	{
		const FSlot& Slot = Children[I];
		if (Slot.GetWidget()->GetVisibility() == EVisibility::Collapsed) continue;
		const FVector2D Size = Slot.GetWidget()->GetDesiredSize();
		const float Natural = Shape.bColumn ? Size.Y : Size.X;
		const float Main = Slot.Item.Basis >= 0 ? Slot.Item.Basis : Slot.Item.Share > 0 ? Slot.Item.Share * Room : Slot.Item.Grow > 0 ? 0 : Natural;
		if (Shape.bWrap && !Result.Last().Items.IsEmpty() && Room > 0 && Result.Last().Main + Shape.Gap + Main > Room + .5f) Result.AddDefaulted();
		FLine& Line = Result.Last();
		Line.Main += Main + (Line.Items.IsEmpty() ? 0 : Shape.Gap);
		const float Cross = Shape.bColumn ? Size.X : Size.Y;
		Line.Cross = FMath::Max(Line.Cross, Cross);
		Line.Items.Add({I, Main, Cross});
	}
	return Result;
}

void SFlex::Flex(FLine& Line, float Room) const
{
	const float Free = Room - Line.Main;
	float Weight = 0;
	for (const FPlaced& Item : Line.Items)
	{
		const FItem& Spec = Children[Item.Index].Item;
		Weight += Free > 0 ? Spec.Grow : Spec.Shrink * Item.Main;
	}
	if (Weight <= 0) return;
	for (FPlaced& Item : Line.Items)
	{
		const FItem& Spec = Children[Item.Index].Item;
		Item.Main = FMath::Max(0.f, Item.Main + Free * (Free > 0 ? Spec.Grow : Spec.Shrink * Item.Main) / Weight);
	}
	Line.Main = Free > 0 ? Room : FMath::Max(Room, 0.f);
}

void SFlex::OnArrangeChildren(const FGeometry& Geometry, FArrangedChildren& Out) const
{
	const FVector2f Size = Geometry.GetLocalSize();
	const FVector2f Inner(Size.X - Shape.Pad.Left - Shape.Pad.Right, Size.Y - Shape.Pad.Top - Shape.Pad.Bottom);
	if (!Shape.bColumn) Width = Inner.X;
	const float Room = Shape.bColumn ? Inner.Y : Inner.X;
	// A browser puts every box on whole pixels, which keeps edges and letters sharp.
	const auto Snap = [Scale = Geometry.Scale](float Value) { return FMath::RoundToFloat(Value * Scale) / Scale; };
	auto Rows = Lines(Room);
	float Across = Shape.bColumn ? Shape.Pad.Left : Shape.Pad.Top;
	for (FLine& Line : Rows)
	{
		Flex(Line, Room);
		const float Free = FMath::Max(0.f, Room - Line.Main);
		const float Between = Shape.Justify == EJustify::Between && Line.Items.Num() > 1 ? Free / (Line.Items.Num() - 1) : 0;
		const float Cross = Shape.bWrap ? Line.Cross : Shape.bColumn ? Inner.X : Inner.Y;
		float Along = (Shape.bColumn ? Shape.Pad.Top : Shape.Pad.Left) + (Shape.Justify == EJustify::Center ? Free / 2 : Shape.Justify == EJustify::End ? Free : 0);
		for (const FPlaced& Item : Line.Items)
		{
			const FSlot& Slot = Children[Item.Index];
			const bool bFill = Slot.Item.bFill || Shape.Align == EAlign::Stretch;
			const float Depth = bFill ? Cross : FMath::Min(Item.Cross, Cross);
			const float Side = Across + (bFill || Shape.Align == EAlign::Start ? 0 : (Cross - Depth) / 2);
			const float From = Snap(Along), To = Snap(Along + Item.Main), Near = Snap(Side), Far = Snap(Side + Depth);
			const FVector2f Offset = Shape.bColumn ? FVector2f(Near, From) : FVector2f(From, Near);
			const float Length = Line.Main <= Room + .01f ? FMath::Max(To - From, Item.Main) : To - From; // Less than a pixel too short would give a list a scroll bar.
			const float Breadth = Item.Cross <= Cross + .01f ? FMath::Max(Far - Near, FMath::Min(Item.Cross, Depth)) : Far - Near; // The same across.
			const FVector2f Extent = Shape.bColumn ? FVector2f(Breadth, Length) : FVector2f(Length, Breadth);
			Out.AddWidget(Slot.GetWidget()->GetVisibility(), Geometry.MakeChild(Slot.GetWidget(), Offset, Extent));
			Along += Item.Main + Shape.Gap + Between;
		}
		Across += Cross + Shape.Gap;
	}
}

FVector2D SFlex::ComputeDesiredSize(float) const
{
	const auto Rows = Lines(Shape.bWrap ? Width : 0);
	float Main = 0, Cross = 0;
	for (const FLine& Line : Rows)
	{
		float Natural = 0;
		for (const FPlaced& Item : Line.Items)
		{
			const FSlot& Slot = Children[Item.Index];
			const FVector2D Size = Slot.GetWidget()->GetDesiredSize();
			Natural += Slot.Item.Basis >= 0 ? Slot.Item.Basis : Shape.bColumn ? Size.Y : Size.X;
		}
		Main = FMath::Max(Main, Natural + Shape.Gap * FMath::Max(0, Line.Items.Num() - 1));
		Cross += Line.Cross + (&Line == &Rows[0] ? 0 : Shape.Gap);
	}
	const FVector2f Size = Shape.bColumn ? FVector2f(Cross, Main) : FVector2f(Main, Cross);
	return FVector2D(FMath::Clamp(Size.X + Shape.Pad.Left + Shape.Pad.Right, Shape.Min.X, Shape.Max.X),
		FMath::Clamp(Size.Y + Shape.Pad.Top + Shape.Pad.Bottom, Shape.Min.Y, Shape.Max.Y));
}

int32 SFlex::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Widget, bool bEnabled) const
{
	if (Shape.Back && Shape.Back->DrawAs != ESlateBrushDrawType::NoDrawType)
		FSlateDrawElement::MakeBox(Out, Layer++, Geometry.ToPaintGeometry(), Shape.Back, ESlateDrawEffect::None,
			Shape.Back->GetTint(Widget) * Widget.GetColorAndOpacityTint());
	if (!Shape.Ink) return SPanel::OnPaint(Args, Geometry, Cull, Out, Layer, Widget, bEnabled);
	return SPanel::OnPaint(Args, Geometry, Cull, Out, Layer, FWidgetStyle(Widget).SetForegroundColor(Shape.Ink.GetValue()), bEnabled);
}

void SFlex::Tick(const FGeometry& Geometry, double, float)
{
	const float Now = Geometry.GetLocalSize().X - Shape.Pad.Left - Shape.Pad.Right;
	if (FMath::IsNearlyEqual(Now, Width, .1f)) return;
	Width = Now;
	Invalidate(EInvalidateWidgetReason::Layout);
}
}
