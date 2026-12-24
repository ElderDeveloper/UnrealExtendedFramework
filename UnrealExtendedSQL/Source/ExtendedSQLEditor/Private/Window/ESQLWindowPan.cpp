// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowPan.h"

#include "ESQLWindowStyle.h"
#include "Layout/ArrangedChildren.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SScrollBar.h"
#include "Widgets/SOverlay.h"

namespace ESQL::Window
{
namespace { constexpr float BarSize = 10; }

FItem ThinBar(EOrientation Way, TSharedPtr<SScrollBar>& Bar)
{
	const bool bDown = Way == Orient_Vertical;
	const FWidget Widget = SNew(SOverlay) + SOverlay::Slot()[SNew(SImage).Image(Style::ScrollTrack(bDown))]
		+ SOverlay::Slot()[SAssignNew(Bar, SScrollBar).Orientation(Way).Style(&Style::ScrollBar()).Thickness(FVector2D(6, 6)).Padding(bDown ? FMargin(2, 12) : FMargin(12, 2))];
	const TWeakPtr<SScrollBar> Weak = Bar;
	// Heights are rounded to pixels. A lost part of a pixel is no reason for a bar.
	Widget->SetVisibility(TAttribute<EVisibility>::CreateLambda([Weak] { const auto Self = Weak.Pin(); return Self && Self->ThumbSizeFraction() < .998f ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; }));
	FItem Item(Widget);
	Item.Basis = BarSize;
	Item.bFill = true;
	return Item;
}

SPan::SPan() : Children(this) {}

void SPan::Construct(const FArguments&, const FWidget& Content)
{
	SetClipping(EWidgetClipping::ClipToBounds);
	const TWeakPtr<SPan> Weak = SharedThis(this);
	Children.AddSlot(FSlot::FSlotArguments(MakeUnique<FSlot>(Content)));
	for (const EOrientation Way : {Orient_Vertical, Orient_Horizontal})
	{
		const int32 Axis = Way == Orient_Vertical;
		auto& Bar = Bars[1 - Axis];
		Children.AddSlot(FSlot::FSlotArguments(MakeUnique<FSlot>(ThinBar(Way, Bar).Widget)));
		Bar->SetOnUserScrolled(FOnUserScrolled::CreateLambda([Weak, Axis](float Fraction)
		{
			const auto Self = Weak.Pin();
			if (!Self) return;
			FVector2f New = Self->Offset;
			New[Axis] = Fraction * Self->Need()[Axis];
			Self->ScrollTo(New);
		}));
	}
}

FVector2f SPan::Inside(FVector2f Size) const
{
	const FVector2f Wanted = Need() - FVector2f(1, 1); // A box on whole pixels can be a part of one too small.
	const bool bSideways = Wanted.X > Size.X;
	const bool bDown = Wanted.Y > Size.Y - (bSideways ? BarSize : 0);
	return FVector2f(Size.X - (bDown ? BarSize : 0), Size.Y - (bSideways || (bDown && Wanted.X > Size.X - BarSize) ? BarSize : 0));
}

void SPan::ScrollTo(FVector2f New)
{
	const FVector2f Most = Need() - Room;
	Offset = FVector2f(FMath::Clamp(New.X, 0.f, FMath::Max(0.f, Most.X)), FMath::Clamp(New.Y, 0.f, FMath::Max(0.f, Most.Y)));
	Invalidate(EInvalidateWidgetReason::Layout);
}

void SPan::Reveal(const TSharedRef<SWidget>& Widget)
{
	if (Room.X <= 0) { Awaited = Widget; return; }
	// A widget outside of the view is not painted and does not know its place. The layout does.
	TArray<TSharedPtr<SWidget>> Way;
	for (TSharedPtr<SWidget> At = Widget; At && At.Get() != this; At = At->GetParentWidget()) Way.Insert(At, 0);
	const FGeometry& Mine = GetPaintSpaceGeometry();
	FGeometry Theirs = Mine;
	TSharedRef<SWidget> Parent = AsShared();
	for (const auto& Step : Way)
	{
		FArrangedChildren Placed(EVisibility::Visible);
		Parent->ArrangeChildren(Theirs, Placed);
		for (int32 I = 0; I < Placed.Num(); ++I) if (Placed[I].Widget == Step) { Theirs = Placed[I].Geometry; break; }
		Parent = Step.ToSharedRef();
	}
	const FVector2f From = FVector2f(Mine.AbsoluteToLocal(Theirs.GetAbsolutePosition())), To = From + FVector2f(Theirs.GetAbsoluteSize()) / Mine.Scale;
	FVector2f New = Offset;
	for (int32 I = 0; I < 2; ++I)
	{
		if (From[I] < 0) New[I] += From[I];
		else if (To[I] > Room[I]) New[I] += FMath::Min(To[I] - Room[I], From[I]);
	}
	ScrollTo(New);
}

void SPan::OnArrangeChildren(const FGeometry& Geometry, FArrangedChildren& Out) const
{
	const FVector2f Size = Geometry.GetLocalSize(), Shown = Inside(Size), Wanted = Need();
	Out.AddWidget(Geometry.MakeChild(Children[0].GetWidget(), -Offset, FVector2f(FMath::Max(Wanted.X, Shown.X), FMath::Max(Wanted.Y, Shown.Y))));
	if (Shown.X < Size.X) Out.AddWidget(EVisibility::Visible, Geometry.MakeChild(Children[1].GetWidget(), FVector2f(Shown.X, 0), FVector2f(BarSize, Shown.Y)));
	if (Shown.Y < Size.Y) Out.AddWidget(EVisibility::Visible, Geometry.MakeChild(Children[2].GetWidget(), FVector2f(0, Shown.Y), FVector2f(Shown.X, BarSize)));
}

int32 SPan::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Widget, bool bEnabled) const
{
	FArrangedChildren All(EVisibility::Visible), Content(EVisibility::Visible), Sides(EVisibility::Visible);
	ArrangeChildren(Geometry, All);
	for (int32 I = 0; I < All.Num(); ++I) (All[I].Widget == Children[0].GetWidget() ? Content : Sides).AddWidget(All[I]);
	// The content ends where the bars start.
	Out.PushClip(FSlateClippingZone(Geometry.MakeChild(Inside(Geometry.GetLocalSize()), FSlateLayoutTransform())));
	const int32 Top = PaintArrangedChildren(Args, Content, Geometry, Cull, Out, Layer, Widget, bEnabled);
	Out.PopClip();
	return PaintArrangedChildren(Args, Sides, Geometry, Cull, Out, Top, Widget, bEnabled);
}

FVector2D SPan::ComputeDesiredSize(float) const { return FVector2D(Need()); }

FReply SPan::OnMouseWheel(const FGeometry&, const FPointerEvent& Event)
{
	const FVector2f Before = Offset;
	const float Way = -Event.GetWheelDelta() * 60;
	// Shift, or content that is only too wide, scrolls sideways.
	ScrollTo(Offset + (Event.IsShiftDown() || Need().Y <= Room.Y ? FVector2f(Way, 0) : FVector2f(0, Way)));
	return Offset == Before ? FReply::Unhandled() : FReply::Handled();
}

void SPan::Tick(const FGeometry& Geometry, double, float)
{
	Room = Inside(Geometry.GetLocalSize());
	const FVector2f All = Need();
	ScrollTo(Offset);
	if (const auto Target = Awaited.Pin())
	{
		Awaited.Reset();
		Reveal(Target.ToSharedRef());
	}
	Bars[0]->SetState(All.Y > 0 ? Offset.Y / All.Y : 0, All.Y > 0 ? FMath::Min(1.f, Room.Y / All.Y) : 1);
	Bars[1]->SetState(All.X > 0 ? Offset.X / All.X : 0, All.X > 0 ? FMath::Min(1.f, Room.X / All.X) : 1);
}
}
