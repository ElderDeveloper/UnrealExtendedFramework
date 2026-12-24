// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowKit.h"

#include "ESQLWindowPan.h"
#include "ESQLWindowPress.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBar.h"
#include "Widgets/Layout/SScrollBox.h"

namespace ESQL::Window
{
namespace
{
	bool GShowFocus = false;

	/** The colour word in a class, or nothing. */
	TOptional<FLinearColor> Ink(const FString& Class)
	{
		for (const TCHAR* Name : {TEXT("blue"), TEXT("green"), TEXT("gold"), TEXT("red"), TEXT("violet"), TEXT("mute"), TEXT("white"), TEXT("link")})
			if (Style::Has(Class, Name)) return Style::Color(Name);
		return {};
	}

	FVector4f Round(float Radius) { return FVector4f(Radius, Radius, Radius, Radius); }

	/** An icon that keeps its colour, or takes the one of the button. */
	FWidget Picture(const FSlateBrush* Brush, const TOptional<FLinearColor>& Color)
	{
		return SNew(SImage).Image(Brush).ColorAndOpacity(Color ? FSlateColor(Color.GetValue()) : FSlateColor::UseForeground()).Visibility(EVisibility::HitTestInvisible);
	}

	FFlex Line(float Gap, bool bColumn = false)
	{
		FFlex Shape;
		Shape.Gap = Gap;
		Shape.bColumn = bColumn;
		Shape.Align = bColumn ? EAlign::Stretch : EAlign::Center;
		return Shape;
	}
}

bool ShowsFocus() { return GShowFocus; }
void ShowFocus(bool bShow) { GShowFocus = bShow; }

void PaintRing(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, float Radius)
{
	Style::Paint(Out, Layer, Geometry.ToPaintGeometry(), Style::Box(FLinearColor::Transparent, Style::Color(TEXT("accent")), Round(Radius), 2));
}

void SLabel::Construct(const FArguments&, const FString& Words, const FString& InClass, bool bWrap)
{
	Class = InClass;
	const auto Color = Ink(Class);
	STextBlock::FArguments Args;
	Args.Text(FText::FromString(Words)).ColorAndOpacity(Color ? FSlateColor(Color.GetValue()) : FSlateColor::UseForeground()).AutoWrapText(bWrap)
		.LineHeightPercentage(bWrap ? 1.165f : 1.f)
		.WrappingPolicy(bWrap ? ETextWrappingPolicy::AllowPerCharacterWrapping : ETextWrappingPolicy::DefaultWrapping); // A path that is one long word breaks too.
	if (!bWrap) Args.OverflowPolicy(ETextOverflowPolicy::Ellipsis);
	STextBlock::Construct(Args);
	// Slate puts the ellipsis where the clip area ends. Without one of its own a long text runs under its neighbour.
	if (!bWrap) SetClipping(EWidgetClipping::OnDemand); // Construct ignores the one in its arguments.
	SetRenderTransform(FSlateRenderTransform(FVector2f(0, -1))); // Slate puts the letters one pixel lower than the browser.
	Inherit(13, 400);
	const auto Placed = MakeShared<FPlace>();
	Placed->Apply = [this](const FString& Where)
	{
		if (Where == TEXT("foot") || Where == TEXT("title") || Where == TEXT("seg")) Inherit(12, 400);
		if (Where == TEXT("grid")) Inherit(Style::Metrics().GridFont, 400);
	};
	AddMetadata(Placed);
}

void SLabel::Inherit(float Pixels, int32 Weight)
{
	if (Style::Has(Class, TEXT("small"))) Pixels = 12;
	if (Style::Has(Class, TEXT("tiny"))) Pixels = 11;
	if (Style::Has(Class, TEXT("h2"))) { Pixels = 17; Weight = 600; }
	if (Style::Has(Class, TEXT("title"))) { Pixels = 15; Weight = 600; }
	if (Style::Has(Class, TEXT("h3"))) { Pixels = 14; Weight = 600; }
	if (Style::Has(Class, TEXT("h4"))) { Pixels = 12; Weight = 600; }
	if (Style::Has(Class, TEXT("brand"))) { Pixels = 14; Weight = 650; }
	if (Style::Has(Class, TEXT("bold"))) Weight = 600;
	SetFont(Style::Font(Pixels, Weight, Style::Has(Class, TEXT("mono")), Style::Has(Class, TEXT("italic"))));
}

void SPress::Construct(const FArguments&, const FItems& Content, const FString& InClass, TFunction<void(SPress&)> InClick)
{
	Class = InClass;
	Click = MoveTemp(InClick);
	static const FButtonStyle Bare = FButtonStyle().SetNormal(*Style::None()).SetHovered(*Style::None()).SetPressed(*Style::None())
		.SetDisabled(*Style::None()).SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
	SButton::Construct(SButton::FArguments().ButtonStyle(&Bare).ContentPadding(FMargin(0)).Cursor(EMouseCursor::Hand)
		.OnClicked_Lambda([this] { if (Click) Click(*this); return FReply::Handled(); })
		[SAssignNew(Line, SFlex, Content, FFlex())]);
	Restyle();
	const auto Placed = MakeShared<FPlace>();
	Placed->Apply = [this](const FString& In) { Within(In); };
	AddMetadata(Placed);
}

void SPress::Within(const FString& In)
{
	if (Where == TEXT("seg")) return; // The inner container decides.
	Where = In;
	Restyle();
}

void SPress::Restyle()
{
	using Style::Color;
	const auto Is = [this](const TCHAR* Word) { return Style::Has(Class, Word); };
	float Pixels = 13;
	int32 Weight = 400;
	FMargin Pad(11, 5); // The CSS padding and the border of one pixel.
	Corners = Round(4);
	Least = FVector2f(0, 29);
	FFlex Shape = Line->Shape;
	Shape.Gap = 7;
	Shape.Justify = EJustify::Center;
	Normal = {Color(TEXT("#353940")), Color(TEXT("#484c53")), {}};
	Hovered = {Color(TEXT("#434a54")), Color(TEXT("#626975")), {}};
	if (Is(TEXT("clear")))
	{
		Normal = {FLinearColor::Transparent, FLinearColor::Transparent, Color(TEXT("clear"))};
		Hovered = {Color(TEXT("#363b42")), FLinearColor::Transparent, Color(TEXT("white"))};
	}
	if (Is(TEXT("icon"))) { Pad = FMargin(6, 5); Least.X = 28; }
	if (Is(TEXT("primary")))
	{
		Normal = {Color(TEXT("#1477d5")), Color(TEXT("#2c8ce8")), Color(TEXT("white"))};
		Hovered = {Color(TEXT("#1887f0")), Color(TEXT("#49abff")), Color(TEXT("white"))};
		Weight = 550;
	}
	if (Is(TEXT("active")))
	{
		Normal = {Color(TEXT("#184a75")), Color(TEXT("#246192")), Color(TEXT("#dff1ff"))};
		Hovered.Ink = Normal.Ink;
	}
	if (Is(TEXT("danger")))
	{
		Normal = {Color(TEXT("#87363c")), Color(TEXT("#aa454b")), Color(TEXT("white"))};
		Hovered.Ink = Normal.Ink;
	}
	if (Is(TEXT("navline")))
	{
		Normal.Fill = Color(TEXT("#30343c"));
		Pad = FMargin(11);
		Least.Y = 39;
		Shape.Justify = EJustify::Start;
	}
	if (Is(TEXT("linkrow"))) Pad = Is(TEXT("plain")) ? FMargin(11, 5) : FMargin(7, 5);
	if (Is(TEXT("head"))) { Pad = FMargin(0, 3); Least = FVector2f(0, 21); Pixels = 12; Weight = 600; }
	if (Is(TEXT("jsonpill")))
	{
		Normal = {Color(TEXT("#503c27aa")), Color(TEXT("#795a36")), Color(TEXT("#ffcc87"))};
		Hovered = {Normal.Fill, Color(TEXT("#626975")), Normal.Ink};
		Pad = FMargin(8, 4);
		Least.Y = 24;
		Pixels = 12;
	}
	if (Is(TEXT("option")))
	{
		Normal = {FLinearColor::Transparent, FLinearColor::Transparent, Color(TEXT("white"))};
		Hovered = {Color(TEXT("#214d74")), FLinearColor::Transparent, Color(TEXT("white"))};
		Least.Y = 24;
		Pad = FMargin(9, 2);
		Corners = Round(0);
		Shape.Justify = EJustify::Start;
	}
	bFaint = Is(TEXT("faint"));
	if (Is(TEXT("where"))) { Least.X = Style::Below(1100) ? 0 : 182; Most.X = Style::Below(745) ? 145 : 250; }
	if (Where == TEXT("title")) { Pixels = 12; Least.Y = 24; Pad = FMargin(8, 4); }
	if (Where == TEXT("foot")) { Pixels = 12; Least.Y = 23; Pad = FMargin(7, 3); }
	if (Where == TEXT("small")) Pixels = 12;
	if (Where == TEXT("seg")) { Pixels = 12; Least.Y = 24; Pad = FMargin(10, 4); }
	if (Where == TEXT("tools") && Is(TEXT("mini"))) Pad = FMargin(8, 5);
	if (Where == TEXT("head")) Weight = 600;
	if (Where == TEXT("bar"))
	{
		Normal = {Color(TEXT("#253547")), Color(TEXT("#3e566e")), Color(TEXT("#b7dcff"))};
		Hovered.Ink = Normal.Ink;
		Shape.Justify = EJustify::Start;
	}
	bTab = Where == TEXT("tabs");
	if (bTab)
	{
		const bool bOn = Is(TEXT("on"));
		Normal = {bOn ? Color(TEXT("bar")) : FLinearColor::Transparent, FLinearColor::Transparent, bOn ? Color(TEXT("white")) : Color(TEXT("#acb5c1"))};
		Hovered = {Color(TEXT("#33383f")), FLinearColor::Transparent, Normal.Ink};
		Corners = FVector4f(5, 5, 0, 0);
		Least.Y = 37;
		Pad = Style::Metrics().Tab;
		if (Style::Below(945)) Pixels = 12;
		Shape.Gap = Style::Below(1100) ? 5 : 8;
		bTab = bOn;
	}
	if (Where == TEXT("tree"))
	{
		const bool bBranch = Is(TEXT("branch"));
		Least.Y = 30;
		Corners = Round(3);
		Shape.Justify = EJustify::Start;
		Shape.Gap = bBranch ? 6 : 9;
		Pad = Is(TEXT("icon")) ? FMargin(5, 5) : FMargin(bBranch ? 5 : Is(TEXT("plain")) ? 7 : Style::Metrics().TreePad, 5, 9, 5);
		if (bBranch) { Weight = 600; Normal.Ink = Color(TEXT("#cfd3da")); }
		if (Is(TEXT("chosen"))) Normal = Hovered = {Color(TEXT("#214d74")), FLinearColor::Transparent, Color(TEXT("#f1f8ff"))};
		if (Style::Metrics().GridFont > 13) Pixels = 14;
	}
	if (Is(TEXT("red"))) Normal.Ink = Hovered.Ink = Color(TEXT("red"));
	Shape.Pad = Pad;
	Line->Shape = Shape;
	Line->Invalidate(EInvalidateWidgetReason::Layout);
	Walk(Line.ToSharedRef(), [&](const TSharedRef<SWidget>& Child)
	{
		if (Child->GetType() == TEXT("SLabel")) StaticCastSharedRef<SLabel>(Child)->Inherit(Pixels, Weight);
		return true;
	});
}

FVector2D SPress::ComputeDesiredSize(float) const
{
	const FVector2D Size = Line->GetDesiredSize();
	return FVector2D(FMath::Clamp(Size.X, Least.X, Most.X), FMath::Max(Size.Y, Least.Y));
}

int32 SPress::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Widget, bool) const
{
	const bool bOn = IsEnabled();
	const FLook& Look = bOn && (IsHovered() || (Marked && Marked())) ? Hovered : Normal;
	FWidgetStyle Inner(Widget);
	const float Opacity = !bOn ? .38f : bFaint && !IsHovered() ? .6f : 1, Light = bOn && IsPressed() ? .68f : 1; // CSS brightness(.84), in linear light.
	Inner.BlendOpacity(Opacity);
	Inner.BlendColorAndOpacityTint(FLinearColor(Light, Light, Light));
	const auto Shown = [&](const FLinearColor& Color) { return FLinearColor(Color.R * Light, Color.G * Light, Color.B * Light, Color.A * Opacity); };
	if (bTab)
	{
		// The line at the top follows the round corners.
		Style::Paint(Out, Layer++, Geometry.ToPaintGeometry(), Style::Box(Style::Color(TEXT("accent")), FLinearColor::Transparent, Corners));
		const FVector2f Size = Geometry.GetLocalSize();
		Style::Paint(Out, Layer++, Geometry.ToPaintGeometry(FVector2f(Size.X, Size.Y - 2), FSlateLayoutTransform(FVector2f(0, 2))),
			Style::Box(Look.Fill, FLinearColor::Transparent, Corners));
	}
	else if (Look.Fill.A > 0 || Look.Edge.A > 0)
		Style::Paint(Out, Layer++, Geometry.ToPaintGeometry(), Style::Box(Shown(Look.Fill), Shown(Look.Edge), Corners));
	if (Look.Ink) Inner.SetForegroundColor(Look.Ink.GetValue());
	FArrangedChildren Children(EVisibility::Visible);
	ArrangeChildren(Geometry, Children);
	// The content is drawn as enabled. Its opacity shows the state.
	for (int32 I = 0; I < Children.Num(); ++I)
		Layer = Children[I].Widget->Paint(Args.WithNewParent(this), Children[I].Geometry, Cull, Out, Layer + 1, Inner, true);
	if (bOn && GShowFocus && HasKeyboardFocus()) PaintRing(Out, ++Layer, Geometry, Corners.X);
	return Layer;
}

void SPress::OnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event)
{
	SButton::OnMouseEnter(Geometry, Event);
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SPress::OnMouseLeave(const FPointerEvent& Event)
{
	SButton::OnMouseLeave(Event);
	Invalidate(EInvalidateWidgetReason::Paint);
}

FReply SPress::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Menu.IsEmpty() || Event.GetEffectingButton() != EKeys::RightMouseButton) return SButton::OnMouseButtonDown(Geometry, Event);
	const TSharedRef<SWidget> Hold = AsShared();
	if (const auto Host = FindHost(Hold)) Host->Dispatch(Menu);
	return FReply::Handled();
}

FWidget None() { return SNullWidget::NullWidget; }

FItem Grow()
{
	FItem Item(StaticCastSharedRef<SWidget>(SNew(SBox)));
	Item.Grow = 1;
	return Item;
}

FItem Grow(const FWidget& Widget, float Share)
{
	FItem Item(Widget);
	Item.Grow = Share;
	Item.bFill = Widget->GetMetaData<FKept>().IsValid(); // Something that scrolls takes the whole height of a row.
	return Item;
}

FItem Clip(const FWidget& Widget)
{
	FItem Item(Widget);
	Item.Shrink = 1;
	return Item;
}

FItem Fixed(const FWidget& Widget, float Pixels)
{
	FItem Item(Widget);
	Item.Basis = Pixels;
	return Item;
}

FWidget Flex(const FItems& Items, const FFlex& Shape) { return SNew(SFlex, Items, Shape); }
FWidget Row(const FItems& Items, float Gap) { return Flex(Items, Line(Gap)); }
FWidget Col(const FItems& Items, float Gap) { return Flex(Items, Line(Gap, true)); }

FWidget Bar(const FItems& Items, float Gap)
{
	FFlex Shape = Line(Gap);
	Shape.Justify = EJustify::Between;
	return Flex(Items, Shape);
}

FWidget Wrap(const FItems& Items, float Gap)
{
	FFlex Shape = Line(Gap);
	Shape.bWrap = true;
	return Flex(Items, Shape);
}

FWidget Pad(const FMargin& Margin, const FWidget& Widget)
{
	FFlex Shape = Line(0, true);
	Shape.Pad = Margin;
	return Flex({Grow(Widget)}, Shape);
}

FWidget Sep()
{
	FFlex Shape;
	Shape.Back = Style::Box(TEXT("#454850"));
	Shape.Min = FVector2f(1, 20);
	Shape.Pad = FMargin(1, 0, 0, 0);
	return Pad(FMargin(3, 0), Flex({}, Shape));
}

FWidget Scroll(const FString& Id, const FWidget& Content, bool bSideways)
{
	const FString Name = TEXT("scroll ") + Id;
	if (bSideways)
	{
		const auto Pan = SNew(SPan, Content);
		const TWeakPtr<SPan> Weak = Pan;
		return Keep(Pan, Name, [Weak] { const auto Self = Weak.Pin(); return Self ? Self->Offset.ToString() : FString(); },
			[Weak](const FString& Value) { if (const auto Self = Weak.Pin()) Self->Offset.InitFromString(Value); });
	}
	static const FScrollBoxStyle Plain = FScrollBoxStyle().SetTopShadowBrush(*Style::None()).SetBottomShadowBrush(*Style::None())
		.SetLeftShadowBrush(*Style::None()).SetRightShadowBrush(*Style::None());
	TSharedPtr<SScrollBar> Bar;
	const FItem Side = ThinBar(Orient_Vertical, Bar);
	const auto Box = SNew(SScrollBox).Style(&Plain).ExternalScrollbar(Bar).AnimateWheelScrolling(false).ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
		+ SScrollBox::Slot()[Content];
	const TWeakPtr<SScrollBox> Weak = Box;
	FItem Shown = Grow(Box);
	Shown.bFill = true;
	return Keep(Row({Shown, Side}, 0), Name, [Weak] { const auto Self = Weak.Pin(); return LexToString(Self ? Self->GetScrollOffset() : 0); },
		[Weak](const FString& Value) { if (const auto Self = Weak.Pin()) Self->SetScrollOffset(FCString::Atof(*Value)); });
}

FWidget Page(const FString& Id, const FItems& Items)
{
	FFlex Shape = Line(15, true);
	Shape.Pad = FMargin(Style::Below(745) ? 10 : 18);
	return Scroll(Id, Flex(Items, Shape));
}

FWidget Text(const FString& Words, const FString& Class) { return SNew(SLabel, Words, Class, false); }
FWidget Small(const FString& Words) { return Text(Words, TEXT("small")); }
FWidget Mute(const FString& Words) { return Text(Words, TEXT("mute small")); }
FWidget Mono(const FString& Words) { return Text(Words, TEXT("mono")); }
FWidget P(const FString& Words, const FString& Class) { return SNew(SLabel, Words, Class, true); }
FWidget Ic(const FString& Name, const FString& Class, float Size) { return Picture(Style::Icon(Name, FVector2f(Size, Size)), Ink(Class)); }

FWidget Alt(const FWidget& Widget, const FString& Words)
{
	Widget->AddMetadata(MakeShared<FAlt>(Words));
	return Widget;
}

FWidget Dot(const TCHAR* Color, float Size)
{
	FFlex Shape;
	Shape.Back = Style::Box(Color, TEXT("#0000"), Size / 2);
	Shape.Min = Shape.Max = FVector2f(Size, Size);
	return Flex({}, Shape);
}

FString OneLine(const FString& Words) { return Words.Replace(TEXT("\r"), TEXT("")).Replace(TEXT("\n"), TEXT(" ")); }
FString Plural(int32 Count, const TCHAR* Word) { return FString::Printf(TEXT("%d %s%s"), Count, Word, Count == 1 ? TEXT("") : TEXT("s")); }

FWidget Tag(const FString& Words, const FString& Class)
{
	const TCHAR* Fill = TEXT("#ffffff0c");
	const TCHAR* Color = TEXT("#bac3ce");
	if (Style::Has(Class, TEXT("ok"))) { Fill = TEXT("#193c34"); Color = TEXT("#7de4bc"); }
	if (Style::Has(Class, TEXT("warn"))) { Fill = TEXT("#453724"); Color = TEXT("gold"); }
	if (Style::Has(Class, TEXT("bad"))) { Fill = TEXT("#4b272b"); Color = TEXT("#ff9b9b"); }
	if (Style::Has(Class, TEXT("info"))) { Fill = TEXT("#1e405e"); Color = TEXT("#93cfff"); }
	FFlex Shape = Line(6);
	Shape.Pad = FMargin(8, 3);
	Shape.Min = FVector2f(0, 22);
	Shape.Ink = Style::Color(Color);
	Shape.Back = Style::Box(Fill, TEXT("#ffffff0a"), 4);
	return Flex({Clip(Text(Words, TEXT("tiny ") + Class))}, Shape);
}

FWidget BtnOf(const FString& Act, const FItems& Content, const FString& Icon, const FString& Class, const FString& Tip, bool bDisabled)
{
	const auto Is = [&Class](const TCHAR* Word) { return Style::Has(Class, Word); };
	FItems Items;
	if (!Icon.IsEmpty())
	{
		// Some buttons colour their icon apart from their text.
		TOptional<FLinearColor> Color;
		if (Is(TEXT("where"))) Color = Style::Color(TEXT("#6eb7fc"));
		if (Is(TEXT("linkrow"))) Color = Style::Color(TEXT("#83bdf9"));
		if (Is(TEXT("on"))) Color = Style::Color(TEXT("#5fabff"));
		const float Size = Is(TEXT("jsonpill")) ? 13 : Is(TEXT("branch")) ? 15 : 16;
		Items.Add(Picture(Style::Icon(Icon, FVector2f(Size, Size)), Color));
	}
	Items.Append(Content);
	const auto Press = SNew(SPress, Items, Content.IsEmpty() ? Class + TEXT(" icon") : Class, [Act](SPress& Self)
	{
		if (const auto Host = FindHost(Self.AsShared())) Host->Dispatch(Act);
	});
	Press->SetEnabled(!bDisabled);
	const auto Control = Mark(Press, Act, TEXT("button"), Window::Words(Press));
	if (Control->Label.IsEmpty()) Control->Label = Tip;
	else if (Tip != Control->Label) Control->Tip = Tip;
	if (!Tip.IsEmpty()) Press->SetToolTipText(FText::FromString(Tip));
	return Press;
}

FWidget Btn(const FString& Act, const FString& Label, const FString& Icon, const FString& Class, const FString& Tip, bool bDisabled)
{
	if (Label.IsEmpty()) return BtnOf(Act, {}, Icon, Class, Tip, bDisabled);
	return BtnOf(Act, {Clip(Text(Label))}, Icon, Class, Tip, bDisabled);
}

FWidget WithMenu(const FWidget& Button, const FString& Act)
{
	StaticCastSharedRef<SPress>(Button)->SetMenu(Act);
	return Button;
}

FWidget Pill(const FString& Act, const FString& Label, const FString& Icon, const FString& Tip)
{
	return BtnOf(Act, {Clip(Text(Label, TEXT("mono")))}, Icon, TEXT("jsonpill"), Tip);
}

FWidget LinkRow(const FString& Act, const FString& Label, const FString& Icon, const FString& Tip, bool bPlain)
{
	return BtnOf(Act, {Grow(Text(Label, bPlain ? TEXT("") : TEXT("mono small"))), Picture(Style::Icon(TEXT("right")), Style::Color(TEXT("#83bdf9")))}, Icon, bPlain ? TEXT("linkrow plain") : TEXT("linkrow"), Tip);
}

/** Content that can be clicked and gets no frame. */
class SClickItem final : public SButton
{
public:
	SLATE_BEGIN_ARGS(SClickItem) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, const FWidget& Content, const FString& InAct, const FSlateBrush* InHover)
	{
		Act = InAct;
		Hover = InHover;
		static const FButtonStyle Bare = FButtonStyle().SetNormal(*Style::None()).SetHovered(*Style::None()).SetPressed(*Style::None())
			.SetDisabled(*Style::None()).SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
		SButton::Construct(SButton::FArguments().ButtonStyle(&Bare).ContentPadding(FMargin(0)).Cursor(EMouseCursor::Hand).OnClicked_Lambda([this]
		{
			if (const auto Host = FindHost(AsShared())) Host->Dispatch(Act);
			return FReply::Handled();
		})[Content]);
	}

	/** Sent by a double click. */
	FString Twice;

	virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (Twice.IsEmpty() || Event.GetEffectingButton() != EKeys::LeftMouseButton) return SButton::OnMouseButtonDoubleClick(Geometry, Event);
		const TSharedRef<SWidget> Hold = AsShared();
		if (const auto Host = FindHost(Hold)) Host->Dispatch(Twice);
		return FReply::Handled();
	}

	virtual const FSlateBrush* GetFocusBrush() const override { return Style::None(); }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Widget, bool) const override
	{
		if (Hover && IsHovered()) Style::Paint(Out, Layer++, Geometry.ToPaintGeometry(), Hover);
		FArrangedChildren Children(EVisibility::Visible);
		ArrangeChildren(Geometry, Children);
		for (int32 I = 0; I < Children.Num(); ++I)
			Layer = Children[I].Widget->Paint(Args.WithNewParent(this), Children[I].Geometry, Cull, Out, Layer + 1, Widget, true);
		if (GShowFocus && HasKeyboardFocus()) PaintRing(Out, ++Layer, Geometry, 0);
		return Layer;
	}

private:
	FString Act;
	const FSlateBrush* Hover = nullptr;
};

FWidget Item(const FString& Act, const FWidget& Content, const FString& Tip, const FSlateBrush* Hover)
{
	const auto Widget = SNew(SClickItem, Content, Act, Hover);
	const auto Control = Mark(Widget, Act, TEXT("item"), Words(Content));
	if (Tip != Control->Label) Control->Tip = Tip;
	if (!Tip.IsEmpty()) Widget->SetToolTipText(FText::FromString(Tip));
	return Widget;
}

FWidget WithDouble(const FWidget& Item, const FString& Act)
{
	StaticCastSharedRef<SClickItem>(Item)->Twice = Act;
	return Item;
}

FWidget Field(const FString& Title, const FWidget& Control, const FString& Tip)
{
	const auto Label = SNew(SLabel, Title, TEXT("small"), true);
	Label->SetLineHeightPercentage(1); // It wraps, but it has no leading of a paragraph.
	return Field(Label, Title, Control, Tip);
}

FWidget Field(const FWidget& Title, const FString& Name, const FWidget& Control, const FString& Tip)
{
	bool bCheck = false;
	Walk(Control, [&](const FWidget& Widget)
	{
		const auto Known = Widget->GetMetaData<FControl>();
		if (!Known) return true;
		if (Known->Label.IsEmpty()) Known->Label = Name;
		bCheck |= Widget == Control && Known->Kind == TEXT("check");
		return false;
	});
	FFlex Shape = Line(5);
	FFlex Left = Line(4);
	Left.Ink = Style::Color(TEXT("#b3bdca"));
	FItem Head(Flex({Clip(Title)}, Left));
	Head.Share = Style::Metrics().LabelShare;
	// A tick box keeps its size. Everything else fills the column, tags included.
	const auto Widget = Flex({Head, Grow(bCheck ? Row({Control}) : Control)}, Shape);
	if (!Tip.IsEmpty()) Widget->SetToolTipText(FText::FromString(Tip));
	return Widget;
}

FWidget Fields(const FItems& Items)
{
	FFlex Shape = Line(11, true);
	Shape.Pad = Style::Metrics().Fields;
	return Flex(Items, Shape);
}

/** The head of a section: a triangle and a title. */
class SSection final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSection) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, const FString& Name, const FItems& Items, bool bOpen, const FString& Key)
	{
		static const FButtonStyle Bare = FButtonStyle().SetNormal(*Style::None()).SetHovered(*Style::None()).SetPressed(*Style::None())
			.SetDisabled(*Style::None()).SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
		FFlex Head = Line(5);
		Head.Pad = FMargin(12, 7);
		Head.Min = FVector2f(0, 33);
		Head.Back = Style::Box(TEXT("#2d3137"));
		const auto Button = SNew(SButton).ButtonStyle(&Bare).ContentPadding(FMargin(0)).Cursor(EMouseCursor::Hand)
			.OnClicked_Lambda([this] { Fold(!bShown); if (const auto Host = FindHost(AsShared())) Host->OnKept(*GetMetaData<FKept>()); return FReply::Handled(); })
			[Flex({SAssignNew(Arrow, SImage).ColorAndOpacity(Style::Color(TEXT("#abb3c1"))), Clip(Text(Name, TEXT("h4")))}, Head)];
		const auto Control = Mark(Button, FString(), TEXT("section"), Name);
		Control->Get = [this] { return FString(bShown ? TEXT("true") : TEXT("false")); };
		FFlex Shape = Line(0, true);
		Shape.Back = Style::Box(TEXT("#131519"));
		Shape.Pad = FMargin(0, 0, 0, 1);
		FFlex Inner = Line(0, true);
		Inner.Back = Style::Box(TEXT("pane"));
		ChildSlot[Flex({Button, SAssignNew(Body, SBox)[Flex({Fields(Items)}, Inner)]}, Shape)];
		Keep(SharedThis(this), TEXT("section ") + (Key.IsEmpty() ? Name : Key), [this] { return FString(bShown ? TEXT("true") : TEXT("false")); },
			[this](const FString& Value) { Fold(Value == TEXT("true")); }, Key.IsEmpty());
		Fold(bOpen);
	}

private:
	TSharedPtr<SBox> Body;
	TSharedPtr<SImage> Arrow;
	bool bShown = true;

	void Fold(bool bOpen)
	{
		bShown = bOpen;
		Body->SetVisibility(bOpen ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
		Arrow->SetImage(Style::Icon(bOpen ? TEXT("fold-open") : TEXT("fold-shut"), FVector2f(8, 8)));
	}
};

FWidget Section(const FString& Name, const FItems& Items, bool bOpen, const FString& Key) { return SNew(SSection, Name, Items, bOpen, Key); }

FWidget Notice(const FString& Words, const FString& Class)
{
	const bool bWarn = Style::Has(Class, TEXT("warn"));
	FFlex Shape = Line(8, true);
	Shape.Pad = FMargin(13, 11);
	Shape.Ink = Style::Color(bWarn ? TEXT("#f2c883") : TEXT("#bfdafa"));
	Shape.Back = bWarn ? Style::Box(TEXT("#352f25"), TEXT("#564626"), 5) : Style::Box(TEXT("#222e3c"), TEXT("#304258"), 5);
	return Flex({P(Words, TEXT("small"))}, Shape);
}

FWidget Card(const FItems& Head, const FItems& Body)
{
	FFlex Shape = Line(0, true);
	Shape.Back = Style::Box(TEXT("#24282e"), TEXT("#393e47"), 6);
	Shape.Pad = FMargin(1);
	FItems Items;
	if (!Head.IsEmpty())
	{
		FFlex Title = Line(8);
		Title.Justify = EJustify::Between;
		Title.Pad = FMargin(14, 11, 14, 12);
		Title.Back = Style::Box(Style::Color(TEXT("#2b3037")), FLinearColor::Transparent, FVector4f(5, 5, 0, 0));
		FFlex Under = Line(0, true);
		Under.Back = Style::Box(TEXT("#191c20"));
		Under.Min = FVector2f(0, 1);
		Items.Add(Flex(Head, Title));
		Items.Add(Flex({}, Under));
	}
	Items.Append(Body);
	const auto Widget = Flex(Items, Shape);
	Widget->SetClipping(EWidgetClipping::ClipToBounds);
	return Widget;
}

FWidget Inset(const FItems& Items, float Margin)
{
	FFlex Shape = Line(8, true);
	Shape.Pad = FMargin(Margin);
	return Flex(Items, Shape);
}

FWidget Blank(const FString& Words, const FItems& More)
{
	FFlex Shape = Line(8);
	Shape.bColumn = !More.IsEmpty();
	Shape.Align = EAlign::Center;
	Shape.Justify = EJustify::Center;
	Shape.Pad = FMargin(25);
	Shape.Min = FVector2f(0, 115);
	Shape.Ink = Style::Color(TEXT("sub"));
	FItems Items = {Clip(P(Words))};
	Items.Append(More);
	return Flex(Items, Shape);
}

FWidget Seg(const FItems& Items)
{
	FFlex Shape = Line(1);
	Shape.Pad = FMargin(2);
	Shape.Back = Style::Box(TEXT("#15171c"), TEXT("#0000"), 5);
	const auto Widget = Flex(Items, Shape);
	Place(Widget, TEXT("seg"));
	return Widget;
}

FWidget Tools(const FItems& Items)
{
	FFlex Shape = Line(6);
	Shape.bWrap = true;
	Shape.Pad = Style::Metrics().Tools;
	Shape.Min = FVector2f(0, 46);
	Shape.Back = Style::Box(TEXT("bar"));
	const auto Bar = Flex(Items, Shape);
	Place(Bar, TEXT("tools"));
	FFlex Under = Line(0, true);
	Under.Back = Style::Box(TEXT("#111317"));
	Under.Pad = FMargin(0, 0, 0, 1);
	return Area(TEXT("work.tools"), Flex({Bar}, Under));
}

FWidget Foot(const FItems& Items)
{
	FFlex Shape = Line(Style::Below(745) ? 5 : 8);
	Shape.bWrap = true;
	Shape.Justify = EJustify::Between;
	Shape.Pad = FMargin(12, 5);
	Shape.Min = FVector2f(0, 33);
	Shape.Back = Style::Box(TEXT("#22262c"));
	Shape.Ink = Style::Color(TEXT("#aab4c0"));
	const auto Bar = Flex(Items, Shape);
	Place(Bar, TEXT("foot"));
	FFlex Over = Line(0, true);
	Over.Back = Style::Box(TEXT("#111318"));
	Over.Pad = FMargin(0, 1, 0, 0);
	return Area(TEXT("work.foot"), Flex({Bar}, Over));
}

FWidget Brow(const FString& Word, const FItems& Items)
{
	FFlex Shape = Line(9);
	Shape.bWrap = true;
	Shape.Pad = FMargin(Style::Below(745) ? 7 : 10);
	FItems All;
	if (!Word.IsEmpty())
	{
		FFlex Left;
		Left.Ink = Style::Color(TEXT("#7dbaff"));
		All.Add(Fixed(Flex({Text(Word, TEXT("mono bold"))}, Left), 72));
	}
	All.Append(Items);
	FFlex Under = Line(0, true);
	Under.Back = Style::Box(TEXT("line"));
	Under.Pad = FMargin(0, 0, 0, 1);
	FFlex Fill = Line(0, true);
	Fill.Back = Style::Box(TEXT("#1c1f24"));
	return Flex({Flex({Flex(All, Shape)}, Fill)}, Under);
}

FWidget PanelHead(const FString& Title, const FString& Icon, const FString& Side)
{
	FFlex Shape = Line(8);
	Shape.Pad = FMargin(11, 0);
	Shape.Min = FVector2f(0, 38);
	Shape.Back = Style::Box(TEXT("bar"));
	FItems Items;
	if (!Icon.IsEmpty()) Items.Add(Ic(Icon));
	Items.Add(Grow(Text(Title, TEXT("bold"))));
	if (!Side.IsEmpty()) Items.Add(Btn(Side, {}, Side == TEXT("left") ? TEXT("panel") : TEXT("details"), TEXT("clear"), TEXT("Toggle panel")));
	FFlex Under = Line(0, true);
	Under.Back = Style::Box(TEXT("edge"));
	Under.Pad = FMargin(0, 0, 0, 1);
	return Flex({Flex(Items, Shape)}, Under);
}

FWidget Details(const FString& Title, const FItems& Body, const FWidget& Bottom)
{
	return Col({PanelHead(Title, TEXT("gear"), TEXT("right")), Grow(Scroll(TEXT("details ") + Title, Col(Body, 0))), Bottom}, 0);
}

FWidget RowActions(const FItems& Items)
{
	FFlex Shape = Line(8);
	Shape.Justify = EJustify::Between;
	Shape.Pad = FMargin(12, 10);
	Shape.Back = Style::Box(TEXT("#252a31"));
	FFlex Over = Line(0, true);
	Over.Back = Style::Box(TEXT("#39424d"));
	Over.Pad = FMargin(0, 1, 0, 0);
	return Flex({Flex(Items, Shape)}, Over);
}

FWidget ModalBtns(const FString& Act, const FString& Label, bool bDisabled)
{
	return Row({Grow(), Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(Act, Label, {}, TEXT("primary"), {}, bDisabled)});
}
}
