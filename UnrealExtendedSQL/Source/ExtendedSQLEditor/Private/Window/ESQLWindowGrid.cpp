// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowGrid.h"

#include "ESQLWindowPan.h"
#include "ESQLWindowStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBar.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

namespace ESQL::Window
{
namespace
{
	using FLine = TSharedPtr<int32>;

	/** A list at its end stays there when it gets lower. The bar under a table takes its room only after the first layout, and
	 * would otherwise cut the last row. */
	class SLines final : public SListView<FLine>
	{
	public:
		virtual void Tick(const FGeometry& Geometry, const double Time, const float Delta) override
		{
			const float Height = Geometry.GetLocalSize().Y;
			if (Height < Before && GetScrollOffset() > 0 && GetScrollDistanceRemaining().Y < KINDA_SMALL_NUMBER) ScrollToBottom();
			Before = Height;
			SListView::Tick(Geometry, Time, Delta);
		}

	private:
		float Before = 0;
	};

	/** The column widths that all rows of one table share. */
	struct FWidths
	{
		TArray<float> Natural;
		TWeakPtr<SScrollBox> Sideways;
		float NumberWidth = 0;

		void Measure(int32 Column, float Width)
		{
			if (Natural.IsValidIndex(Column)) Natural[Column] = FMath::Max(Natural[Column], Width);
		}

		float Total() const
		{
			float Sum = NumberWidth;
			for (const float Width : Natural) Sum += Width;
			return Sum;
		}

		/** The right edges of the columns. Free room goes to every column by its size, but not to the numbers. */
		TArray<float> Edges(float Room) const
		{
			const float Sum = Total() - NumberWidth;
			const float Scale = Sum > 0 && Room - NumberWidth > Sum ? (Room - NumberWidth) / Sum : 1;
			TArray<float> Result;
			float At = NumberWidth;
			Result.Add(FMath::RoundToFloat(At));
			for (const float Width : Natural)
			{
				At += Width * Scale;
				Result.Add(FMath::RoundToFloat(At));
			}
			return Result;
		}

		float Offset() const
		{
			const auto Box = Sideways.Pin();
			return Box ? Box->GetScrollOffset() : 0;
		}
	};

	struct FRowStyle
	{
		bool bHead = false, bEven = false, bCompact = false, bClick = false;
		int32 Index = INDEX_NONE;
		TArray<bool> Right;
		TArray<FString> Ids;
		TFunction<bool(int32)> Selected;
		TWeakPtr<SWidget> Keyboard;
	};

	/** One line of a table, the head included. Child 0 is the numbered column. */
	class SCells final : public SPanel
	{
	public:
		class FSlot : public TSlotBase<FSlot>
		{
		public:
			using TSlotBase<FSlot>::TSlotBase;
		};

		SLATE_BEGIN_ARGS(SCells) {}
		SLATE_END_ARGS()

		SCells() : Children(this) { SetCanTick(false); }

		void Construct(const FArguments&, const TArray<FWidget>& Cells, const TSharedRef<FWidths>& InWidths, const FRowStyle& InStyle)
		{
			Widths = InWidths;
			Row = InStyle;
			for (const FWidget& Cell : Cells) Children.AddSlot(FSlot::FSlotArguments(MakeUnique<FSlot>(Cell)));
			if (Row.bClick) SetCursor(EMouseCursor::Hand);
		}

		virtual FChildren* GetChildren() override { return &Children; }

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			const float Side = SidePadding() * 2 + 1;
			float Tallest = 0;
			for (int32 I = 0; I < Children.Num(); ++I)
			{
				const FVector2D Size = Children[I].GetWidget()->GetDesiredSize();
				// CSS: max-width of a cell.
				if (I > 0) Widths->Measure(I - 1, FMath::Min(Size.X + Side, Row.bHead ? 1e6f : 320.f + Side));
				else if (Children[0].GetWidget() != SNullWidget::NullWidget) Widths->NumberWidth = FMath::Max(Widths->NumberWidth, FMath::Max(44.f, Size.X + 21));
				Tallest = FMath::Max(Tallest, Size.Y);
			}
			const float Height = Row.bHead ? 34 : Row.bCompact ? 32 : Style::Metrics().Row;
			return FVector2D(Widths->Total(), FMath::Max(Height, Row.bHead ? Tallest + 6 : 0.f));
		}

		virtual void OnArrangeChildren(const FGeometry& Geometry, FArrangedChildren& Out) const override
		{
			const FVector2f Size = Geometry.GetLocalSize();
			const auto Edges = Widths->Edges(Size.X);
			const float Side = SidePadding();
			for (int32 I = 1; I <= Children.Num(); ++I)
			{
				// The numbered column comes last, because it lies over the others when they scroll.
				const int32 Child = I == Children.Num() ? 0 : I;
				const FWidget& Widget = Children[Child].GetWidget();
				if (Widget == SNullWidget::NullWidget) continue;
				const float Left = Child == 0 ? Widths->Offset() : Edges[Child - 1];
				const float Room = (Child == 0 ? Edges[0] : Edges[Child] - Edges[Child - 1]) - 1;
				const FVector2f Wanted(Widget->GetDesiredSize());
				const float Width = FMath::Min(Wanted.X, FMath::Max(0.f, Room - Side * 2)), Height = FMath::Min(Wanted.Y, Size.Y);
				const bool bRight = Child == 0 || (Row.Right.IsValidIndex(Child - 1) && Row.Right[Child - 1]);
				const float X = bRight ? Left + Room - Side - Width : Left + Side;
				Out.AddWidget(Geometry.MakeChild(Widget, FVector2f(FMath::RoundToFloat(X), FMath::RoundToFloat((Size.Y - 1 - Height) / 2)), FVector2f(FMath::CeilToFloat(Width), Height)));
			}
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Widget, bool bEnabled) const override
		{
			const FVector2f Size = Geometry.GetLocalSize();
			const bool bSelected = Row.Selected && Row.Selected(Row.Index);
			const auto Fill = [&](const TCHAR* Color, float X, float Y, float Width, float Height)
			{
				Style::Paint(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Width, Height), FSlateLayoutTransform(FVector2f(X, Y))), Style::Box(Color));
			};
			if (Row.bHead) Fill(TEXT("#2c3036"), 0, 0, Size.X, Size.Y);
			else if (bSelected) Fill(TEXT("#194871"), 0, 0, Size.X, Size.Y);
			else if (Row.bClick && IsHovered()) Fill(TEXT("#303740"), 0, 0, Size.X, Size.Y);
			else if (Row.bEven) Fill(TEXT("#ffffff04"), 0, 0, Size.X, Size.Y);
			++Layer;
			const auto Edges = Widths->Edges(Size.X);
			for (int32 I = 1; I < Edges.Num(); ++I) Fill(Row.bHead || !bSelected ? TEXT("#ffffff0d") : TEXT("#ffffff10"), Edges[I] - 1, 0, 1, Size.Y);
			Fill(Row.bHead ? TEXT("edge") : bSelected ? TEXT("#ffffff10") : TEXT("#ffffff08"), 0, Size.Y - 1, Size.X, 1);
			FArrangedChildren Arranged(EVisibility::Visible);
			ArrangeChildren(Geometry, Arranged);
			const bool bNumbered = Children.Num() > 0 && Children[0].GetWidget() != SNullWidget::NullWidget;
			FWidgetStyle Inner(Widget);
			if (bSelected) Inner.SetForegroundColor(FLinearColor::White);
			if (Row.bHead) Inner.SetForegroundColor(Style::Color(TEXT("#b7c1ce")));
			int32 Top = Layer;
			for (int32 I = 0; I < Arranged.Num(); ++I)
			{
				const bool bNumber = bNumbered && I == Arranged.Num() - 1;
				if (bNumber)
				{
					Layer = Top + 1;
					const float X = Widths->Offset();
					Fill(!Row.bHead && bSelected ? TEXT("#214f78") : TEXT("#22272d"), X, 0, Edges[0], Size.Y);
					++Layer;
					Fill(TEXT("#ffffff0d"), X + Edges[0] - 1, 0, 1, Size.Y);
					Fill(Row.bHead ? TEXT("edge") : TEXT("#ffffff08"), X, Size.Y - 1, Edges[0], 1);
					if (bSelected) Fill(TEXT("#48a6ff"), X, 0, 3, Size.Y);
					Inner.SetForegroundColor(Style::Color(bSelected ? TEXT("#afd8ff") : TEXT("#929daa")));
				}
				// Cells that are scrolled away sideways cost nothing.
				const FSlateRect Box = Arranged[I].Geometry.GetLayoutBoundingRect();
				if (Box.Right < Cull.Left || Box.Left > Cull.Right) continue;
				Top = FMath::Max(Top, Arranged[I].Widget->Paint(Args.WithNewParent(this), Arranged[I].Geometry, Cull, Out, Layer + 1, Inner, bEnabled));
			}
			return Top;
		}

		virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override { return Send(TEXT("row"), Geometry, Event); }
		virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override { return Send(TEXT("openRow"), Geometry, Event); }

	private:
		TPanelChildren<FSlot> Children;
		TSharedPtr<FWidths> Widths;
		FRowStyle Row;

		float SidePadding() const { return Row.bCompact ? 10 : Style::Metrics().CellPad; }

		FReply Send(const TCHAR* Command, const FGeometry& Geometry, const FPointerEvent& Event)
		{
			if (!Row.bClick || Event.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			const FVector2f Size = Geometry.GetLocalSize();
			const float X = FVector2f(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition())).X;
			const auto Edges = Widths->Edges(Size.X);
			int32 Column = 0;
			while (Column < Row.Ids.Num() - 1 && X >= Edges[Column + 1]) ++Column;
			FReply Reply = FReply::Handled();
			// A double click opens something, which may take the keyboard itself.
			if (const auto Focus = Row.Keyboard.Pin(); Focus && FCString::Strcmp(Command, TEXT("row")) == 0) Reply.SetUserFocus(Focus.ToSharedRef(), EFocusCause::Mouse);
			if (const auto Host = FindHost(AsShared()))
				Host->Dispatch(FString::Printf(TEXT("%s:%d:%s"), Command, Row.Index, Row.Ids.IsValidIndex(Column) ? *Row.Ids[Column] : TEXT("")));
			return Reply;
		}
	};

	/** Takes the keyboard for the table in it. */
	class SKeyboardBox final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SKeyboardBox) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&, const FWidget& Content) { ChildSlot[Content]; }
		virtual bool SupportsKeyboardFocus() const override { return true; }
		virtual const FSlateBrush* GetFocusBrush() const override { return Style::None(); }
	};

	const FTableRowStyle& PlainRow()
	{
		static const FTableRowStyle Result = []
		{
			const FSlateBrush& No = *Style::None();
			return FTableRowStyle().SetEvenRowBackgroundBrush(No).SetEvenRowBackgroundHoveredBrush(No).SetOddRowBackgroundBrush(No).SetOddRowBackgroundHoveredBrush(No)
				.SetSelectorFocusedBrush(No).SetActiveBrush(No).SetActiveHoveredBrush(No).SetInactiveBrush(No).SetInactiveHoveredBrush(No)
				.SetTextColor(FSlateColor::UseForeground()).SetSelectedTextColor(FSlateColor::UseForeground());
		}();
		return Result;
	}

	/** The driver compares inputs in a table as controls, not as text of their cell. */
	bool HoldsInput(const FWidget& Cell)
	{
		bool bFound = false;
		Walk(Cell, [&bFound](const FWidget& Widget)
		{
			if (const auto Control = Widget->GetMetaData<FControl>())
				bFound |= Control->Kind == TEXT("input") || Control->Kind == TEXT("select") || Control->Kind == TEXT("check") || Control->Kind == TEXT("text");
			return !bFound;
		});
		return bFound;
	}

	void Describe(const FWidget& Table, const TArray<FWidget>& Head, TFunction<int32()> Count, TFunction<TArray<FWidget>(int32)> Row)
	{
		const auto Text = [](const TArray<FWidget>& Cells)
		{
			TArray<FString> Result;
			for (const FWidget& Cell : Cells) if (&Cell != &Cells[0] || Cell != SNullWidget::NullWidget) Result.Add(HoldsInput(Cell) ? FString() : Words(Cell));
			return Result;
		};
		const auto Sheet = MakeShared<FSheet>();
		Sheet->Columns = Text(Head);
		Sheet->Rows = MoveTemp(Count);
		Sheet->Row = [Text, Row = MoveTemp(Row)](int32 Index) { return Text(Row(Index)); };
		Table->AddMetadata(Sheet);
	}

	struct FLines : TSharedFromThis<FLines>
	{
		TArray<FLine> Items;
		TFunction<FWidget(int32)> Make;
		TWeakPtr<SLines> View;
	};

	TSharedRef<SLines> MakeLines(const TSharedRef<FLines>& Source, int32 Count, const TSharedPtr<SScrollBar>& Bar, const FString& Id)
	{
		Source->Items.Reserve(Count);
		for (int32 I = 0; I < Count; ++I) Source->Items.Add(MakeShared<int32>(I));
		static const FTableViewStyle Plain = FTableViewStyle().SetBackgroundBrush(*Style::None());
		const auto View = SNew(SLines).ListItemsSource(&Source->Items).SelectionMode(ESelectionMode::None).ListViewStyle(&Plain).IsFocusable(false)
			.ExternalScrollbar(Bar).EnableAnimatedScrolling(false)
			.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible).AllowOverscroll(EAllowOverscroll::No)
			.OnGenerateRow_Lambda([Source](FLine Line, const TSharedRef<STableViewBase>& Owner) -> TSharedRef<ITableRow>
			{
				return SNew(STableRow<FLine>, Owner).Style(&PlainRow()).Padding(FMargin(0)).ShowSelection(false).ShowWires(false)[Source->Make(*Line)];
			});
		Source->View = View;
		const TWeakPtr<SLines> Weak = View;
		Keep(View, TEXT("scroll ") + Id, [Weak] { const auto Pinned = Weak.Pin(); return LexToString(Pinned ? Pinned->GetScrollOffset() : 0); },
			[Weak](const FString& Value) { if (const auto Pinned = Weak.Pin()) Pinned->SetScrollOffset(FCString::Atof(*Value)); });
		const auto Virtual = MakeShared<FVirtual>();
		Virtual->Count = [Source] { return Source->Items.Num(); };
		Virtual->Make = [Source](int32 Index) { return Source->Make(Index); };
		Virtual->Reveal = [Source](int32 Index)
		{
			if (const auto Pinned = Source->View.Pin(); Pinned && Source->Items.IsValidIndex(Index)) Pinned->RequestScrollIntoView(Source->Items[Index]);
		};
		Virtual->Remake = [Source] { if (const auto Pinned = Source->View.Pin()) Pinned->RebuildList(); };
		View->AddMetadata(Virtual);
		return View;
	}

	FWidget HeadCell(const FGridColumn& Column)
	{
		const FWidget Title = Row(Column.Head, 4);
		if (!Column.bSort)
		{
			if (!Column.Tip.IsEmpty()) Title->SetToolTipText(FText::FromString(Column.Tip));
			return Title;
		}
		return Item(TEXT("sort:") + Column.Id, Title, Column.Tip);
	}

	TArray<FWidget> Cells(const FGrid& Data, int32 Index)
	{
		TArray<FWidget> Result = {Data.Number ? Data.Number(Index) : None()};
		for (int32 I = 0; I < Data.Columns.Num(); ++I) Result.Add(Data.Cell(Index, I));
		return Result;
	}
}

FWidget List(const FString& Id, int32 Count, TFunction<FWidget(int32)> Make, const FMargin& Margin)
{
	const auto Source = MakeShared<FLines>();
	Source->Make = MoveTemp(Make);
	TSharedPtr<SScrollBar> Bar;
	const FItem Side = ThinBar(Orient_Vertical, Bar);
	FItem Lines = Grow(Window::Pad(Margin, MakeLines(Source, Count, Bar, Id)));
	Lines.bFill = true; // A short list starts at the top and does not float in the middle.
	return Window::Row({Lines, Side}, 0);
}

FWidget Grid(const FGrid& Data)
{
	const auto Shared = MakeShared<FGrid>(Data);
	const auto Widths = MakeShared<FWidths>();
	Widths->Natural.SetNumZeroed(Data.Columns.Num());
	FRowStyle Look;
	Look.bCompact = Data.bCompact;
	for (const FGridColumn& Column : Data.Columns)
	{
		Look.Right.Add(Column.bRight);
		Look.Ids.Add(Column.Id);
	}
	FRowStyle HeadLook = Look;
	HeadLook.bHead = true;
	HeadLook.Right.Reset(); // As in the browser, where only the values stand on the right.
	TArray<FWidget> Head = {Data.Number ? Text(TEXT("#"), TEXT("mono small")) : None()};
	for (const FGridColumn& Column : Data.Columns) Head.Add(HeadCell(Column));

	const auto Source = MakeShared<FLines>();
	TSharedPtr<SScrollBar> Bar, Across;
	const FItem Side = ThinBar(Orient_Vertical, Bar), Under = ThinBar(Orient_Horizontal, Across);
	TSharedPtr<SKeyboardBox> Outer;
	const auto Keyboard = MakeShared<TWeakPtr<SWidget>>();
	Look.bClick = Data.bClick;
	Look.Selected = Data.Selected;
	Source->Make = [Shared, Widths, Look, Keyboard](int32 Index) -> FWidget
	{
		FRowStyle Mine = Look;
		Mine.Index = Index;
		Mine.bEven = Index % 2 == 1;
		Mine.Keyboard = *Keyboard;
		const auto Line = SNew(SCells, Cells(*Shared, Index), Widths, Mine);
		// The driver can find a row by this name. The inventory leaves it out, as in the HTML.
		if (Look.bClick) Mark(Line, FString::Printf(TEXT("row:%d"), Index), TEXT("row"));
		return Line;
	};
	const auto Rows = MakeLines(Source, Data.Rows, Bar, Data.Id);
	static const FScrollBoxStyle Plain = FScrollBoxStyle().SetTopShadowBrush(*Style::None()).SetBottomShadowBrush(*Style::None())
		.SetLeftShadowBrush(*Style::None()).SetRightShadowBrush(*Style::None());
	TSharedPtr<SScrollBox> Sideways;
	const FWidget Table = Col({SNew(SCells, Head, Widths, HeadLook), Grow(Rows)}, 0);
	SAssignNew(Sideways, SScrollBox).Orientation(Orient_Horizontal).Style(&Plain).ExternalScrollbar(Across)
		.ConsumeMouseWheel(EConsumeMouseWheel::Never).AnimateWheelScrolling(false)
		+ SScrollBox::Slot().FillSize(1.f)[Table];
	Widths->Sideways = Sideways;
	const TWeakPtr<SScrollBox> Weak = Sideways;
	Keep(Sideways.ToSharedRef(), TEXT("scroll x ") + Data.Id, [Weak] { const auto Pinned = Weak.Pin(); return LexToString(Pinned ? Pinned->GetScrollOffset() : 0); },
		[Weak](const FString& Value) { if (const auto Pinned = Weak.Pin()) Pinned->SetScrollOffset(FCString::Atof(*Value)); });
	FItem Wide = Grow(Col({Grow(Sideways.ToSharedRef()), Under}, 0));
	Wide.bFill = true;
	SAssignNew(Outer, SKeyboardBox, Window::Row({Wide, Side}, 0));
	*Keyboard = Outer;
	Mark(Outer.ToSharedRef(), Data.Id, TEXT("grid"));
	Describe(Outer.ToSharedRef(), Head, [Shared] { return Shared->Rows; }, [Shared](int32 Index) { return Cells(*Shared, Index); });
	return Outer.ToSharedRef();
}

void RemakeRows(const FWidget& Root)
{
	Walk(Root, [](const FWidget& Child)
	{
		const auto Virtual = Child->GetMetaData<FVirtual>();
		if (Virtual) Virtual->Remake();
		return !Virtual;
	});
}

void ShowRow(const FWidget& Root, const FString& Id, int32 Row)
{
	const auto Control = FindControl(Root, Id);
	const auto Widget = Control ? Control->Widget.Pin() : nullptr;
	if (!Widget) return;
	Walk(Widget.ToSharedRef(), [Row](const FWidget& Child)
	{
		const auto Virtual = Child->GetMetaData<FVirtual>();
		if (Virtual) Virtual->Reveal(Row);
		return !Virtual;
	});
}

FWidget SimpleGrid(const TArray<FString>& Columns, const TArray<TArray<FCell>>& Rows, TFunction<bool(int32)> Selected)
{
	const auto Widths = MakeShared<FWidths>();
	Widths->Natural.SetNumZeroed(Columns.Num());
	FRowStyle Look;
	Look.bCompact = Look.bHead = true;
	TArray<FWidget> Head = {None()};
	for (const FString& Column : Columns) Head.Add(Text(Column, TEXT("h4")));
	FItems Lines = {SNew(SCells, Head, Widths, Look)};
	Look.bHead = false;
	Look.Selected = MoveTemp(Selected);
	const auto All = MakeShared<TArray<TArray<FWidget>>>();
	for (const auto& Row : Rows)
	{
		TArray<FWidget> Line = {None()};
		for (const FCell& Cell : Row)
			Line.Add(Cell.Widget ? Cell.Widget.ToSharedRef() : Cell.bNull ? Text(TEXT("NULL"), TEXT("violet mono")) : Text(Cell.Text));
		Look.bEven = Lines.Num() % 2 == 0;
		Look.Index = Lines.Num() - 1;
		Lines.Add(SNew(SCells, Line, Widths, Look));
		All->Add(Line);
	}
	if (Rows.IsEmpty()) Lines.Add(Blank(TEXT("No matching rows")));
	const FWidget Table = Col(Lines, 0);
	Describe(Table, Head, [All] { return All->Num(); }, [All](int32 Index) { return (*All)[Index]; });
	return Table;
}
}
