// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowCanvas.h"

#include "ESQLWindowPan.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SOverlay.h"

namespace ESQL::Window
{
namespace
{
	/** A node with its shadow and frame. Its head can be dragged. */
	class SNode final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SNode) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FNode& In, TFunction<void(FVector2f)> InMoved)
		{
			Data = In;
			Id = In.Id;
			Act = In.Act;
			Menu = In.Menu;
			bPick = In.bPick;
			bWhole = In.bControl;
			At = In.At;
			Moved = MoveTemp(InMoved);
			if (bWhole) SetCursor(EMouseCursor::Hand);
			if (!Data.Fill) Build(Data);
		}

		/** A node that is far away has only its size. */
		void Show(bool bShow)
		{
			if (!Data.Fill || bShow == bBuilt || (!bShow && (bHeld || HasFocusedDescendants()))) return;
			bBuilt = bShow;
			if (!bShow) { ChildSlot[None()]; return; }
			FNode Full = Data;
			Full.Fill(Full);
			Build(Full);
		}

		virtual FVector2D ComputeDesiredSize(float Scale) const override
		{
			return Data.Fill ? FVector2D(Data.Width, NodeHeight(Data.Lines)) : SCompoundWidget::ComputeDesiredSize(Scale);
		}

	private:
		void Build(const FNode& In)
		{
			FFlex Head;
			Head.Pad = FMargin(10, 0);
			Head.Min = Head.Max = FVector2f(0, 34);
			Head.Max.X = 1e6f;
			Head.Back = Style::Box(In.HeadColor, FLinearColor::Transparent, FVector4f(6, 6, 0, 0));
			FFlex Body;
			Body.bColumn = true;
			Body.Align = EAlign::Stretch;
			Body.Gap = 0;
			Body.Pad = FMargin(1);
			Body.Back = Style::Box(TEXT("#20242af7"), TEXT("#494f59"), 7);
			FItems Items = {Flex(In.Head, Head)};
			for (const FWidget& Line : In.Slots) Items.Add(Line);
			ChildSlot[Flex(Items, Body)];
		}

		FNode Data;
		bool bBuilt = false;

	public:
		FVector2f At;
		/** Lies over its neighbours while it moves. */
		bool IsHeld() const { return bHeld; }

		virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
		{
			const bool bHead = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()).Y < 35;
			if (Event.GetEffectingButton() == EKeys::RightMouseButton && bHead && !Menu.IsEmpty())
			{
				const TSharedRef<SWidget> Hold = AsShared();
				if (const auto Host = FindHost(Hold)) Host->Dispatch(Menu);
				return FReply::Handled();
			}
			if (Event.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			if (!bWhole && !bHead) return FReply::Unhandled();
			bHeld = true;
			bMoving = false;
			Grab = FVector2f(Event.GetScreenSpacePosition());
			From = At;
			return FReply::Handled().CaptureMouse(AsShared());
		}

		virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override
		{
			if (!HasMouseCapture()) return FReply::Unhandled();
			const FVector2f Way = FVector2f(Event.GetScreenSpacePosition()) - Grab;
			if (!Moved || (!bMoving && FMath::Abs(Way.X) + FMath::Abs(Way.Y) < 4)) return FReply::Handled();
			bMoving = true;
			Moved(From + Way / Geometry.Scale);
			return FReply::Handled();
		}

		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override
		{
			if (!HasMouseCapture()) return FReply::Unhandled();
			bHeld = false;
			if (!bMoving && !Act.IsEmpty())
				if (const auto Host = FindHost(AsShared())) Host->Dispatch(Act);
			return FReply::Handled().ReleaseMouseCapture();
		}

		virtual FCursorReply OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const override
		{
			if (Moved && Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()).Y < 35) return FCursorReply::Cursor(EMouseCursor::GrabHand);
			return SCompoundWidget::OnCursorQuery(Geometry, Event);
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Widget, bool bEnabled) const override
		{
			const FVector2f Size = Geometry.GetLocalSize();
			Style::Paint(Out, Layer++, Geometry.ToPaintGeometry(Size + FVector2f(36, 36), FSlateLayoutTransform(FVector2f(-18, -12))), Style::Shadow(), FLinearColor(1, 1, 1, .5f));
			Layer = SCompoundWidget::OnPaint(Args, Geometry, Cull, Out, Layer, Widget, bEnabled);
			if (bPick)
				Style::Paint(Out, ++Layer, Geometry.ToPaintGeometry(Size + FVector2f(4, 4), FSlateLayoutTransform(FVector2f(-2, -2))),
					Style::Box(FLinearColor::Transparent, Style::Color(TEXT("#418fe2")), FVector4f(9, 9, 9, 9), 2));
			return Layer;
		}

	private:
		FString Id, Act, Menu;
		TFunction<void(FVector2f)> Moved;
		FVector2f Grab, From;
		bool bPick = false, bWhole = false, bHeld = false, bMoving = false;
	};

	/** The scaled sheet with the wires and the nodes over them. */
	class SSheet final : public SPanel
	{
	public:
		class FSlot : public TSlotBase<FSlot>
		{
		public:
			using TSlotBase<FSlot>::TSlotBase;
		};

		SLATE_BEGIN_ARGS(SSheet) {}
		SLATE_END_ARGS()

		SSheet() : Children(this)
		{
			bHasRelativeLayoutScale = true;
		}

		void Construct(const FArguments&, const FCanvas& In)
		{
			Data = In;
			const TWeakPtr<SSheet> Weak = SharedThis(this);
			for (const FNode& Node : In.Nodes)
			{
				TFunction<void(FVector2f)> Drag;
				if (In.Moved) Drag = [Weak, Name = Node.Id](FVector2f To) { if (const auto Self = Weak.Pin()) Self->Move(Name, To); };
				const auto Widget = SNew(SNode, Node, MoveTemp(Drag));
				Mark(Widget, Node.bControl ? Node.Act : TEXT("drag:") + Node.Id, Node.bControl ? TEXT("item") : TEXT("node"), Words(Widget));
				Nodes.Add(Widget);
				Children.AddSlot(FSlot::FSlotArguments(MakeUnique<FSlot>(Widget)));
			}
			if (Data.Wires) Wires = Data.Wires();
			if (!In.Nodes.ContainsByPredicate([](const FNode& Node) { return Node.Fill != nullptr; })) { SetCanTick(false); return; }
			// The driver and the tests can ask for a node that is not built.
			const auto All = MakeShared<FVirtual>();
			All->Count = [Weak] { const auto Self = Weak.Pin(); return Self ? Self->Nodes.Num() : 0; };
			All->Make = [Weak](int32 Index) -> FWidget
			{
				const auto Self = Weak.Pin();
				if (!Self || !Self->Data.Nodes.IsValidIndex(Index)) return None();
				const auto Widget = SNew(SNode, Self->Data.Nodes[Index], nullptr);
				Widget->Show(true);
				return Widget;
			};
			All->Reveal = [Weak](int32 Index)
			{
				const auto Self = Weak.Pin();
				const auto Pan = Self ? Self->View() : nullptr;
				if (Pan && Self->Nodes.IsValidIndex(Index)) Pan->Reveal(Self->Nodes[Index]);
			};
			AddMetadata(All);
		}

		/** Builds the nodes in and around the view and drops the others. */
		virtual void Tick(const FGeometry& Geometry, double, float) override
		{
			const auto Pan = View();
			if (!Pan || Pan->View().X <= 0) return;
			const FVector2f Free = Margin(Geometry), Rim(200, 200);
			const FSlateRect Near(FVector2D((Pan->Offset - Free) / Data.Scale - Rim), FVector2D((Pan->Offset - Free + Pan->View()) / Data.Scale + Rim));
			for (int32 I = 0; I < Nodes.Num(); ++I)
			{
				if (!Data.Nodes[I].Fill) continue;
				const FVector2f At = Nodes[I]->At, Size(Data.Nodes[I].Width, NodeHeight(Data.Nodes[I].Lines));
				Nodes[I]->Show(FSlateRect::DoRectanglesIntersect(Near, FSlateRect(FVector2D(At), FVector2D(At + Size))));
				if (Nodes[I]->NeedsPrepass()) Nodes[I]->SlatePrepass(Geometry.Scale * Data.Scale); // It is drawn in this frame already.
			}
		}

		virtual FChildren* GetChildren() override { return &Children; }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Data.Size * Data.Scale); }
		virtual float GetRelativeLayoutScale(int32, float) const override { return Data.Scale; }

		virtual void OnArrangeChildren(const FGeometry& Geometry, FArrangedChildren& Out) const override
		{
			const FVector2f Free = Margin(Geometry);
			for (const bool bHeld : {false, true})
				for (int32 I = 0; I < Nodes.Num(); ++I)
					if (Nodes[I]->IsHeld() == bHeld)
						Out.AddWidget(Geometry.MakeChild(Nodes[I], FVector2f(Data.Nodes[I].Width, Nodes[I]->GetDesiredSize().Y),
							FSlateLayoutTransform(Data.Scale, Free + Nodes[I]->At * Data.Scale)));
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Widget, bool bEnabled) const override
		{
			const FVector2f Free = Margin(Geometry);
			const FPaintGeometry Whole = Geometry.ToPaintGeometry(Data.Size, FSlateLayoutTransform(Data.Scale, Free));
			const auto Ball = [&](FVector2f At, const FLinearColor& Color)
			{
				if (Color.A <= 0) return;
				Style::Paint(Out, Layer + 1, Geometry.ToPaintGeometry(FVector2f(8, 8), FSlateLayoutTransform(Data.Scale, Free + (At - FVector2f(4, 4)) * Data.Scale)),
					Style::Box(Color, FLinearColor::Transparent, FVector4f(4, 4, 4, 4)));
			};
			for (const FWire& Wire : Wires)
			{
				if (Wire.Path.Num() > 1)
				{
					FBox2f Around(Wire.Path);
					const FSlateRect Box(Geometry.LocalToAbsolute(FVector2D(Free + Around.Min * Data.Scale)), Geometry.LocalToAbsolute(FVector2D(Free + Around.Max * Data.Scale)));
					if (!FSlateRect::DoRectanglesIntersect(Cull, Box.ExtendBy(8))) continue;
				}
				for (int32 I = 0; I + 3 < Wire.Path.Num(); I += 3)
					FSlateDrawElement::MakeCubicBezierSpline(Out, Layer, Whole, Wire.Path[I], Wire.Path[I + 1], Wire.Path[I + 2], Wire.Path[I + 3],
						Wire.Width * Geometry.Scale * Data.Scale, ESlateDrawEffect::None, Wire.Color);
				if (Wire.Path.IsEmpty()) continue;
				Ball(Wire.Path[0], Wire.Start);
				Ball(Wire.Path.Last(), Wire.End);
			}
			return SPanel::OnPaint(Args, Geometry, Cull, Out, Layer + 2, Widget, bEnabled);
		}

		/** The empty sheet moves under the hand. */
		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override
		{
			const auto Pan = View();
			if (!Pan) return FReply::Unhandled();
			Grab = FVector2f(Event.GetScreenSpacePosition());
			Before = Pan->Offset;
			return FReply::Handled().CaptureMouse(AsShared());
		}

		virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override
		{
			const auto Pan = HasMouseCapture() ? View() : nullptr;
			if (!Pan) return FReply::Unhandled();
			Pan->ScrollTo(Before - (FVector2f(Event.GetScreenSpacePosition()) - Grab) / Geometry.Scale);
			return FReply::Handled();
		}

		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override
		{
			return HasMouseCapture() ? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
		}

		virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override
		{
			return HasMouseCapture() ? FCursorReply::Cursor(EMouseCursor::GrabHandClosed) : FCursorReply::Unhandled();
		}

		void Move(const FString& Name, FVector2f To)
		{
			const int32 Index = Data.Nodes.IndexOfByPredicate([&Name](const FNode& Node) { return Node.Id == Name; });
			if (Index == INDEX_NONE) return;
			const FVector2f Size(Data.Nodes[Index].Width + 5, Nodes[Index]->GetDesiredSize().Y);
			To = FVector2f(FMath::Clamp(To.X, 0.f, FMath::Max(0.f, Data.Size.X - Size.X)), FMath::Clamp(To.Y, 0.f, FMath::Max(0.f, Data.Size.Y - Size.Y)));
			Nodes[Index]->At = To;
			Data.Moved(Name, To);
			if (Data.Wires) Wires = Data.Wires();
			Invalidate(EInvalidateWidgetReason::Layout);
		}

	private:
		FCanvas Data;
		TArray<TSharedRef<SNode>> Nodes;
		TArray<FWire> Wires;
		TPanelChildren<FSlot> Children;
		FVector2f Grab = FVector2f::ZeroVector, Before = FVector2f::ZeroVector;

		TSharedPtr<SPan> View() const
		{
			const auto Parent = GetParentWidget();
			return Parent && Parent->GetType() == TEXT("SPan") ? StaticCastSharedPtr<SPan>(Parent) : nullptr;
		}

		FVector2f Margin(const FGeometry& Geometry) const
		{
			if (!Data.bCenter) return FVector2f::ZeroVector;
			return FVector2f(FMath::RoundToFloat(FMath::Max(0.f, (Geometry.GetLocalSize().X - Data.Size.X * Data.Scale) / 2)), 0);
		}
	};

	TSharedPtr<SPan> PanOf(const FWidget& Root, const FString& Id)
	{
		const auto Control = FindControl(Root, Id);
		const auto Widget = Control ? Control->Widget.Pin() : nullptr;
		return Widget ? StaticCastSharedPtr<SPan>(Widget) : nullptr;
	}
}

FWidget Slot(const FString& Act, const FItems& Content, const FString& Tip, bool bHighlight)
{
	FFlex Shape;
	Shape.Pad = FMargin(10, 0);
	Shape.Gap = 7;
	Shape.Min = Shape.Max = FVector2f(0, 28);
	Shape.Max.X = 1e6f;
	if (bHighlight) Shape.Back = Style::Box(TEXT("#1a527f"));
	FFlex Under;
	Under.bColumn = true;
	Under.Align = EAlign::Stretch;
	const FWidget Line = SNew(SOverlay) + SOverlay::Slot()[Flex(Content, Shape)]
		+ SOverlay::Slot().VAlign(VAlign_Bottom)[SNew(SImage).Image(Style::Box(TEXT("#ffffff09"))).DesiredSizeOverride(FVector2D(1, 1))];
	Place(Line, TEXT("foot"));
	return Act.IsEmpty() ? Line : Item(Act, Line, Tip, bHighlight ? nullptr : Style::Box(TEXT("#39495a")));
}

float NodeHeight(int32 Slots) { return 36 + 28.f * Slots; }

FWidget Canvas(const FCanvas& Data)
{
	const auto Pan = SNew(SPan, SNew(SSheet, Data));
	const TWeakPtr<SPan> Weak = Pan;
	Mark(Pan, Data.Id, TEXT("canvas"));
	Keep(Pan, TEXT("scroll ") + Data.Id, [Weak] { const auto Self = Weak.Pin(); return Self ? Self->Offset.ToString() : FString(); },
		[Weak](const FString& Value) { if (const auto Self = Weak.Pin()) Self->Offset.InitFromString(Value); });
	return SNew(SOverlay) + SOverlay::Slot()[SNew(SImage).Image(Style::Box(TEXT("#17191e")))]
		+ SOverlay::Slot()[SNew(SImage).Image(Style::Dots())] + SOverlay::Slot()[Pan];
}

FVector2f CanvasRoom(const FWidget& Root, const FString& Id)
{
	const auto Pan = PanOf(Root, Id);
	return Pan ? FVector2f(Pan->GetPaintSpaceGeometry().GetLocalSize()) : FVector2f::ZeroVector;
}

void ShowNode(const FWidget& Root, const FString& Id, const FString& Node)
{
	const auto Pan = PanOf(Root, Id);
	const auto Control = Pan ? FindControl(Pan.ToSharedRef(), TEXT("drag:") + Node) : nullptr;
	if (const auto Widget = Control ? Control->Widget.Pin() : nullptr) Pan->Reveal(Widget.ToSharedRef());
}
}
