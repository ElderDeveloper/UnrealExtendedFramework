// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowPress.h"

#include "ESQLWindowGrid.h"
#include "ESQLWindowSyntax.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/EngineVersionComparison.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Input/SMenuAnchor.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBar.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/SMultiLineEditableText.h"

namespace ESQL::Window
{
namespace
{
	/** A number field accepts what the browser's does. The data layer decides whether the number is valid. */
	bool FitsNumber(TCHAR Letter) { return FChar::IsDigit(Letter) || Letter == '-' || Letter == '+' || Letter == '.' || Letter == 'e' || Letter == 'E'; }

	void SetTip(const TSharedRef<SWidget>& Widget, const TSharedRef<FControl>& Control, const FString& Tip)
	{
		if (Tip.IsEmpty()) return;
		Widget->SetToolTipText(FText::FromString(Tip));
		if (Tip != Control->Label) Control->Tip = Tip;
	}

	/** The box around every input: dark, with an edge that turns blue while it has the keyboard. */
	class SInputBox : public SCompoundWidget
	{
	public:
		virtual FVector2D ComputeDesiredSize(float Scale) const override
		{
			const FVector2D Size = SCompoundWidget::ComputeDesiredSize(Scale);
			return FVector2D(Least.X, FMath::CeilToDouble(FMath::Max<double>(Least.Y, Size.Y))); // A part of a pixel would give a dialog a scroll bar.
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Widget, bool) const override
		{
			const bool bFocus = HasAnyUserFocusOrFocusedDescendants() || bOpen;
			if (bFrame)
			{
				const FVector4f Radius(4, 4, 4, 4);
				if (bFocus)
				{
					const FVector2f Size = Geometry.GetLocalSize();
					Style::Paint(Out, Layer++, Geometry.ToPaintGeometry(Size + FVector2f(2, 2), FSlateLayoutTransform(FVector2f(-1, -1))),
						Style::Box(FLinearColor::Transparent, Style::Color(TEXT("#398ff55c")), FVector4f(5, 5, 5, 5)));
				}
				Style::Paint(Out, Layer++, Geometry.ToPaintGeometry(),
					Style::Box(Style::Color(bReadOnly ? TEXT("#23262c") : TEXT("#15181c")), Style::Color(bFocus ? TEXT("accent") : TEXT("#42464c")), Radius));
			}
			else if (Fill) Style::Paint(Out, Layer++, Geometry.ToPaintGeometry(), Fill);
			FWidgetStyle Inner(Widget);
			if (!IsEnabled()) Inner.BlendOpacity(.74f);
			Inner.SetForegroundColor(Ink);
			FArrangedChildren Children(EVisibility::Visible);
			ArrangeChildren(Geometry, Children);
			for (int32 I = 0; I < Children.Num(); ++I)
				Layer = Children[I].Widget->Paint(Args.WithNewParent(this), Children[I].Geometry, Cull, Out, Layer + 1, Inner, true);
			if (bCode && bFocus) PaintRing(Out, ++Layer, Geometry, 0);
			return Layer;
		}

	protected:
		FVector2D Least = FVector2D(165, 30); // The browser's width of an input in this font.
		FLinearColor Ink = Style::Color(TEXT("txt"));
		const FSlateBrush* Fill = nullptr;
		bool bFrame = true, bCode = false, bReadOnly = false, bOpen = false;

		/** Input for every step, Change once for each finished value. */
		void Report(const FString& Id, const FString& Value, bool bDone)
		{
			if (bQuiet) return;
			const auto Host = FindHost(AsShared());
			if (!Host) return;
			if (!bDone) { Host->OnInput(Id, Value); return; }
			if (Value.Equals(Known, ESearchCase::CaseSensitive)) return;
			Known = Value;
			Host->OnChange(Id, Value);
		}

		FString Known;
		bool bQuiet = false;
	};

	/** Calls a widget's function while the widget lives. A text field reports its last focus change after a redraw has dropped its box. */
	template <typename W, typename F>
	auto Safe(const TSharedRef<W>& Widget, F Function)
	{
		return [Weak = TWeakPtr<W>(Widget), Function](auto&&... Args)
		{
			const auto Self = Weak.Pin();
			using FResult = decltype(Function(*Self, Forward<decltype(Args)>(Args)...));
			if constexpr (std::is_void_v<FResult>) { if (Self) Function(*Self, Forward<decltype(Args)>(Args)...); }
			else return Self ? Function(*Self, Forward<decltype(Args)>(Args)...) : FResult();
		};
	}

	const FEditableTextStyle& PlainText()
	{
		static const FEditableTextStyle Result = FEditableTextStyle().SetFont(Style::Font()).SetColorAndOpacity(FSlateColor::UseForeground())
			.SetBackgroundImageSelected(*Style::Box(TEXT("#2a6cb0"))).SetBackgroundImageComposing(*Style::None()).SetCaretImage(*Style::Box(TEXT("txt")));
		return Result;
	}

	class SLineInput final : public SInputBox
	{
	public:
		SLATE_BEGIN_ARGS(SLineInput) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FString& Id, const FString& Value, const FInput& Options, bool bNumber, bool bFind)
		{
			const auto Self = SharedThis(this);
			Known = Value;
			bReadOnly = Options.bReadOnly;
			const bool bMono = Style::Has(Options.Class, TEXT("mono"));
			const int32 Limit = Options.MaxLength;
			SAssignNew(Edit, SEditableText).Style(&PlainText()).Font(Style::Font(bMono ? 12 : 13, 400, bMono))
				.Text(FText::FromString(Value)).IsReadOnly(Options.bReadOnly)
				.ClearKeyboardFocusOnCommit(false).SelectAllTextWhenFocused(false).RevertTextOnEscape(false)
				.OnIsTypedCharValid_Lambda([bNumber](const TCHAR Letter) { return !bNumber || FitsNumber(Letter); })
				.OnTextChanged_Lambda(Safe(Self, [Id, Limit](SLineInput& In, const FText& Text)
				{
					const FString Now = Text.ToString();
					if (Limit > 0 && Now.Len() > Limit) { In.Edit->SetText(FText::FromString(Now.Left(Limit))); return; }
					In.Report(Id, Now, false);
				}))
				.OnTextCommitted_Lambda(Safe(Self, [Id](SLineInput& In, const FText& Text, ETextCommit::Type Why)
				{
					if (Why == ETextCommit::OnUserMovedFocus) In.Edit->GoTo(ETextLocation::BeginningOfDocument); // A long text shows its start again.
					In.Report(Id, Text.ToString(), true);
				}));
			if (bNumber) Edit->SetOnKeyDownHandler(FOnKeyDown::CreateSP(this, &SLineInput::Step));
			Edit->SetRenderTransform(FSlateRenderTransform(FVector2f(0, -1)));
			FItems Items;
			if (bFind) Items.Add(SNew(SImage).Image(Style::Icon(TEXT("search"), FVector2f(14, 14))).ColorAndOpacity(Style::Color(TEXT("#99a4b1"))));
			// Slate would draw the hint in a shade of the text, which is too dark here.
			const auto Hint = SNew(STextBlock).Text(FText::FromString(Options.Hint)).Font(Edit->GetFont()).ColorAndOpacity(Style::Color(TEXT("#89929e"))).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.Visibility_Lambda(Safe(Self, [](SLineInput& In) { return In.Edit->GetText().IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Hidden; }));
			Hint->SetRenderTransform(FSlateRenderTransform(FVector2f(1, -1)));
			Items.Add(Grow(SNew(SOverlay) + SOverlay::Slot()[Hint] + SOverlay::Slot()[Edit.ToSharedRef()]));
			FFlex Shape;
			Shape.Gap = 7;
			Shape.Pad = FMargin(8, 5);
			ChildSlot.VAlign(VAlign_Center)[Flex(Items, Shape)];
			if (bFind) Least.X = Style::Metrics().FindWidth;
			SetEnabled(!Options.bDisabled);
			const auto Control = Mark(SharedThis(this), Id, TEXT("input"), Options.Label.IsEmpty() ? Options.Hint : Options.Label);
			Control->Focus = Edit;
			Control->Initial = Value;
			Control->Get = Safe(Self, [](SLineInput& In) { return In.Edit->GetText().ToString(); });
			Control->Set = Safe(Self, [](SLineInput& In, const FString& Text) { TGuardValue<bool> Guard(In.bQuiet, true); In.Edit->SetText(FText::FromString(Text)); });
			Control->Caret = Safe(Self, [](SLineInput& In) { return In.Edit->GetSelection(); });
			Control->SetCaret = Safe(Self, [](SLineInput& In, const FTextSelection& Place)
			{
				const int32 Most = In.Edit->GetText().ToString().Len(); // The text of a redraw can be shorter.
				In.Edit->SelectText(FTextLocation(0, FMath::Min(Place.GetBeginning().GetOffset(), Most)), FTextLocation(0, FMath::Min(Place.GetEnd().GetOffset(), Most)));
			});
			Control->Commit = Safe(Self, [Id](SLineInput& In) { In.Report(Id, In.Edit->GetText().ToString(), true); });
			SetTip(SharedThis(this), Control, Options.Tip);
		}

		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override
		{
			return FReply::Handled().SetUserFocus(Edit.ToSharedRef(), EFocusCause::Mouse); // The margin belongs to the field.
		}

	private:
		TSharedPtr<SEditableText> Edit;

		FReply Step(const FGeometry&, const FKeyEvent& Event)
		{
			const int32 Delta = Event.GetKey() == EKeys::Up ? 1 : Event.GetKey() == EKeys::Down ? -1 : 0;
			int64 Number = 0;
			if (!Delta || bReadOnly || !LexTryParseString(Number, *Edit->GetText().ToString())) return FReply::Unhandled();
			Edit->SetText(FText::FromString(LexToString(Number + Delta)));
			return FReply::Handled();
		}
	};

	class STextInput final : public SInputBox
	{
	public:
		SLATE_BEGIN_ARGS(STextInput) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FString& Id, const FString& Value, int32 Rows, const FInput& Options)
		{
			const auto Self = SharedThis(this);
			Known = Original = Value;
			const auto Is = [&Options](const TCHAR* Word) { return Style::Has(Options.Class, Word); };
			const bool bPre = Is(TEXT("pre")), bSql = Is(TEXT("sql")) && !bPre;
			const float Pixels = Is(TEXT("small")) ? 12 : Is(TEXT("json")) && bSql ? 14 : 13;
			bReadOnly = Options.bReadOnly && !bPre && !bSql;
			bFrame = !bSql && !bPre;
			bCode = bSql;
			static FTextBlockStyle Look = FTextBlockStyle(FTextBlockStyle::GetDefault()).SetFont(Style::Font(13, 400, true)).SetColorAndOpacity(FSlateColor::UseForeground())
				.SetSelectedBackgroundColor(Style::Color(TEXT("#2a6cb0")));
			// Lines that wrap never move sideways, but Slate counts the space at the end of a line and would show a bar for it.
			const auto MakeBar = [](EOrientation Way) { return SNew(SScrollBar).Orientation(Way).Style(&Style::ScrollBar()).Thickness(FVector2D(6, 6)).Padding(FMargin(2)); };
			const auto Down = MakeBar(Orient_Vertical), Across = MakeBar(Orient_Horizontal);
			SAssignNew(Edit, SMultiLineEditableText).TextStyle(&Look).Font(Style::Font(Pixels, 400, true)).Text(FText::FromString(Value))
				.Marshaller(MakeMarshaller(Is(TEXT("json")) ? TEXT("json") : Is(TEXT("sql")) ? TEXT("sql") : bPre ? LanguageOf(Value) : FString())).VScrollBar(Down).HScrollBar(Is(TEXT("nowrap")) ? Across.ToSharedPtr() : nullptr)
				.HintText(FText::FromString(Options.Hint)).IsReadOnly(Options.bReadOnly).AutoWrapText(!Is(TEXT("nowrap"))).LineHeightPercentage(bSql ? Pixels > 13 ? 1.447f : 1.41f : 1.32f)
				.ClearKeyboardFocusOnCommit(false).RevertTextOnEscape(false)
				.OnTextChanged_Lambda(Safe(Self, [Id](STextInput& In, const FText&) { In.Report(Id, In.Now(), false); }))
				.OnTextCommitted_Lambda(Safe(Self, [Id](STextInput& In, const FText&, ETextCommit::Type) { In.Report(Id, In.Now(), true); }));
			if (bSql && !Options.bReadOnly) Edit->SetOnKeyDownHandler(FOnKeyDown::CreateSP(this, &STextInput::Indent));
			const float Line = Pixels * 1.55f;
			Least = FVector2D(170, bPre ? 0 : bSql ? 105 : FMath::Max(1, Rows) * Line + 12);
			if (bSql) { Fill = Style::Box(TEXT("#15171c")); Ink = Style::Color(TEXT("#bfe0f9")); }
			if (bPre) { Fill = Is(TEXT("bare")) ? Style::Box(TEXT("#181a1f")) : Style::Box(TEXT("#181a1f"), TEXT("#363b45"), 5); Ink = Style::Color(TEXT("#d4dfeb")); }
			if (Is(TEXT("gold"))) Ink = Style::Color(TEXT("#ffc477"));
			// A long text in a form scrolls. Only text to read takes the room it needs.
			const FMargin Room = bPre ? FMargin(Is(TEXT("path")) ? 9 : 15) + FMargin(0, 3, 0, 2) : bSql ? FMargin(16, 15, 16, 12) : FMargin(9, 6);
			ChildSlot
			[
				SNew(SBox).MaxDesiredHeight(bFrame ? FOptionalSize(FMath::Max(12, Rows) * Line + 12) : FOptionalSize())
				[
					SNew(SOverlay)
					+ SOverlay::Slot().Padding(Room)[Edit.ToSharedRef()]
					+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Fill)[Down]
					+ SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Bottom)[Is(TEXT("nowrap")) ? StaticCastSharedRef<SWidget>(Across) : None()]
				]
			];
			SetEnabled(!Options.bDisabled);
			if (bPre) return; // Text to read is not a control.
			const auto Control = Mark(SharedThis(this), Id, TEXT("text"), Options.Label.IsEmpty() ? Options.Hint : Options.Label);
			Control->Focus = Edit;
			Control->Initial = Value;
			Control->Get = Safe(Self, [](STextInput& In) { return In.Now(); });
			Control->Set = Safe(Self, [](STextInput& In, const FString& Text) { TGuardValue<bool> Guard(In.bQuiet, true); In.Original = Text; In.Edit->SetText(FText::FromString(Text)); });
			Control->Caret = Safe(Self, [](STextInput& In) { return In.Edit->GetSelection(); });
			Control->SetCaret = Safe(Self, [](STextInput& In, const FTextSelection& Place) { In.Edit->SelectText(In.Inside(Place.GetBeginning()), In.Inside(Place.GetEnd())); });
			Control->Commit = Safe(Self, [Id](STextInput& In) { In.Report(Id, In.Now(), true); });
			SetTip(SharedThis(this), Control, Options.Tip);
		}

		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override
		{
			return FReply::Handled().SetUserFocus(Edit.ToSharedRef(), EFocusCause::Mouse);
		}

	private:
		TSharedPtr<SMultiLineEditableText> Edit;
		FString Original;
		bool bLeave = false;

		/** The area works with LF. A text that came with CRLF goes back with it, and one that was not changed keeps every character. */
		FString Now() const
		{
			const auto Plain = [](const FString& Text) { return Text.Replace(TEXT("\r\n"), TEXT("\n"), ESearchCase::CaseSensitive).Replace(TEXT("\r"), TEXT("\n"), ESearchCase::CaseSensitive); };
			const FString Text = Plain(Edit->GetText().ToString()); // Slate returns an untouched text as it was given.
			if (!Original.Contains(TEXT("\r"), ESearchCase::CaseSensitive)) return Text;
			if (Text.Equals(Plain(Original), ESearchCase::CaseSensitive)) return Original;
			return Original.Contains(TEXT("\r\n"), ESearchCase::CaseSensitive) ? Text.Replace(TEXT("\n"), TEXT("\r\n"), ESearchCase::CaseSensitive) : Text;
		}

		/** The text of a redraw can be shorter, and Slate crashes at a place behind its end. */
		FTextLocation Inside(const FTextLocation& Place) const
		{
#if UE_VERSION_OLDER_THAN(5, 8, 0)
			const int32 LineCount = Edit->GetTextLineCount();
#else
			const SMultiLineEditableText& TextBox = *Edit;
			const int32 LineCount = TextBox.GetTextLineCount();
#endif
			const int32 Line = FMath::Clamp(Place.GetLineIndex(), 0, FMath::Max(0, LineCount - 1));
			FString Text;
			Edit->GetTextLine(Line, Text);
			return FTextLocation(Line, Line == Place.GetLineIndex() ? FMath::Clamp(Place.GetOffset(), 0, Text.Len()) : Text.Len());
		}

		/** The keys of a code editor. Tab indents by two spaces, Shift+Tab takes them back, Enter keeps the indentation.
		 * Shift+Enter is a plain line end. After Escape the next Tab leaves the area, for people who work without a mouse. */
		FReply Indent(const FGeometry&, const FKeyEvent& Event)
		{
			const FKey Key = Event.GetKey();
			const bool bLeaves = bLeave;
			bLeave = Key == EKeys::Escape;
			if (Event.IsControlDown() || Event.IsAltDown() || Event.IsCommandDown()) return FReply::Unhandled();
			const FTextSelection Range = Edit->GetSelection();
			const FTextLocation From = Range.GetBeginning(), To = Range.GetEnd();
			const int32 First = From.GetLineIndex();
			FString Text;
			if (Key == EKeys::Enter && !Event.IsShiftDown())
			{
				Edit->GetTextLine(First, Text);
				Text.LeftInline(From.GetOffset());
				int32 Room = 0;
				while (Room < Text.Len() && (Text[Room] == ' ' || Text[Room] == '\t')) ++Room;
				const FString Words = Text.TrimEnd();
				const bool bDeeper = Words.EndsWith(TEXT("{")) || Words.EndsWith(TEXT("[")) || Words.EndsWith(TEXT("("));
				Edit->InsertTextAtCursor(TEXT("\n") + Text.Left(Room) + (bDeeper ? TEXT("  ") : TEXT("")));
				return FReply::Handled();
			}
			if (Key != EKeys::Tab || bLeaves) return FReply::Unhandled();
			if (!Event.IsShiftDown() && First == To.GetLineIndex()) { Edit->InsertTextAtCursor(FString(TEXT("  "))); return FReply::Handled(); }
			// A selection that ends at the start of a line does not include that line.
			const int32 Last = To.GetLineIndex() > First && To.GetOffset() == 0 ? To.GetLineIndex() - 1 : To.GetLineIndex();
			FString New;
			int32 Change = 0, FirstChange = 0, End = 0;
			for (int32 Line = First; Line <= Last; ++Line)
			{
				Edit->GetTextLine(Line, Text);
				End = Text.Len();
				const int32 Old = Text.Len();
				if (!Event.IsShiftDown()) { if (!Text.IsEmpty()) Text.InsertAt(0, TEXT("  ")); }
				else if (Text.StartsWith(TEXT("\t"))) Text.RightChopInline(1);
				else Text.RightChopInline(Text.StartsWith(TEXT("  ")) ? 2 : Text.StartsWith(TEXT(" ")) ? 1 : 0);
				Change = Text.Len() - Old;
				if (Line == First) FirstChange = Change;
				New += (Line > First ? TEXT("\n") : TEXT("")) + Text;
			}
			Edit->SelectText(FTextLocation(First, 0), FTextLocation(Last, End));
			Edit->InsertTextAtCursor(New);
			const int32 Start = FMath::Max(0, From.GetOffset() + FirstChange), Stop = Last == To.GetLineIndex() ? FMath::Max(0, To.GetOffset() + Change) : To.GetOffset();
			Edit->SelectText(FTextLocation(First, Start), FTextLocation(To.GetLineIndex(), Stop));
			return FReply::Handled();
		}
	};

	/** The closed box of a select, its list and its keys. The keyboard stays on the box while the list is open. */
	class SPick final : public SInputBox
	{
	public:
		SLATE_BEGIN_ARGS(SPick) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FString& InId, const TArray<FOption>& InValues, const FString& Value, const FInput& Options)
		{
			const auto Self = SharedThis(this);
			Id = InId;
			Values = InValues;
			const bool bMono = Style::Has(Options.Class, TEXT("mono"));
			const FSlateFontInfo Font = Style::Font(bMono ? 12 : 13, 400, bMono);
			Chosen = Values.IndexOfByPredicate([&Value](const FOption& Item) { return Item.Value.Equals(Value, ESearchCase::CaseSensitive); });
			// A browser shows the first entry for a value that is not in the list.
			if (Chosen == INDEX_NONE && !Values.IsEmpty()) Chosen = 0;
			Known = Now();
			float Widest = 0;
			const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
			int32 Longest = 0;
			for (int32 I = 0; I < Values.Num(); ++I)
			{
				// Measuring thousands of texts takes too long. The one with the most letters is wide enough.
				if (Values[I].Text.Len() > Longest) Longest = Values[I].Text.Len();
				else if (I >= 200) continue;
				Widest = FMath::Max<float>(Widest, Measure->Measure(Values[I].Text, Font).X);
			}
			Least = FVector2D(Widest + 34, 31);
			FFlex Shape;
			Shape.Pad = FMargin(13, 5, 5, 5);
			Shape.Gap = 6;
			Shape.Min = FVector2f(0, 31);
			ChildSlot
			[
				SAssignNew(Anchor, SMenuAnchor).Placement(MenuPlacement_ComboBox).Method(TOptional<EPopupMethod>()).OnGetMenuContent(this, &SPick::MakeList)
				.OnMenuOpenChanged_Lambda(Safe(Self, [](SPick& In, bool bNow) { In.bOpen = bNow; }))
				[Flex({Grow(SAssignNew(Shown, STextBlock).Font(Font).ColorAndOpacity(FSlateColor::UseForeground()).OverflowPolicy(ETextOverflowPolicy::Ellipsis).Clipping(EWidgetClipping::OnDemand)),
					SNew(SImage).Image(Style::Icon(TEXT("pick"), FVector2f(10, 6))).ColorAndOpacity(FSlateColor::UseForeground())}, Shape)]
			];
			Shown->SetRenderTransform(FSlateRenderTransform(FVector2f(0, -1)));
			Show();
			SetCursor(EMouseCursor::Hand);
			SetEnabled(!Options.bDisabled);
			bReadOnly = Options.bDisabled;
			const auto Control = Mark(SharedThis(this), Id, TEXT("select"), Options.Label);
			Control->Initial = Now();
			for (const FOption& Item : Values) Control->Options.Emplace(Item.Value, Item.Text);
			Control->Get = Safe(Self, [](SPick& In) { return In.Now(); });
			Control->Set = Safe(Self, [](SPick& In, const FString& Text)
			{
				const int32 Index = In.Values.IndexOfByPredicate([&Text](const FOption& Item) { return Item.Value.Equals(Text, ESearchCase::CaseSensitive); });
				if (Index != INDEX_NONE) { In.Chosen = Index; In.Known = Text; In.Show(); }
			});
			Control->Commit = Safe(Self, [](SPick& In) { In.Report(In.Id, In.Now(), true); });
			SetTip(SharedThis(this), Control, Options.Tip);
		}

		virtual bool SupportsKeyboardFocus() const override { return IsEnabled(); }
		virtual const FSlateBrush* GetFocusBrush() const override { return Style::None(); }

		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override
		{
			if (!IsEnabled() || Event.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			Toggle(!Anchor->IsOpen() && Anchor->ShouldOpenDueToClick());
			return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
		}

		virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent& Event) override
		{
			const FKey Key = Event.GetKey();
			const bool bListed = Anchor->IsOpen();
			if (Key == EKeys::Up || Key == EKeys::Down)
			{
				if (Event.IsAltDown()) { Toggle(!bListed); return FReply::Handled(); }
				Move(FMath::Clamp((bListed ? Marked : Chosen) + (Key == EKeys::Down ? 1 : -1), 0, Values.Num() - 1));
				return FReply::Handled();
			}
			if (Key == EKeys::Home || Key == EKeys::End) { Move(Key == EKeys::Home ? 0 : Values.Num() - 1); return FReply::Handled(); }
			if (Key == EKeys::Enter || Key == EKeys::SpaceBar)
			{
				if (bListed) Choose(Marked);
				else Toggle(true);
				return FReply::Handled();
			}
			if (Key == EKeys::Escape && bListed) { Toggle(false); return FReply::Handled(); }
			return FReply::Unhandled();
		}

		virtual FReply OnKeyChar(const FGeometry&, const FCharacterEvent& Event) override
		{
			const TCHAR Letter = Event.GetCharacter();
			if (Letter <= ' ' || Event.IsControlDown() || Event.IsAltDown() || Values.IsEmpty()) return FReply::Unhandled();
			// Letters typed in a row search for a word, as in the browser.
			const double Time = FSlateApplication::Get().GetCurrentTime();
			Typed = Time - TypedAt < 1 ? Typed + Letter : FString(1, &Letter);
			TypedAt = Time;
			const int32 From = Anchor->IsOpen() ? Marked : Chosen;
			for (int32 I = 0; I < Values.Num(); ++I)
			{
				const int32 Index = (FMath::Max(From, 0) + I + (Typed.Len() == 1)) % Values.Num();
				if (Values[Index].Text.StartsWith(Typed)) { Move(Index); break; }
			}
			return FReply::Handled();
		}

	private:
		FString Id, Typed;
		TArray<FOption> Values;
		TSharedPtr<SMenuAnchor> Anchor;
		TSharedPtr<STextBlock> Shown;
		TSharedPtr<SWidget> Listed;
		int32 Chosen = INDEX_NONE, Marked = INDEX_NONE;
		double TypedAt = -1;

		FString Now() const { return Values.IsValidIndex(Chosen) ? Values[Chosen].Value : FString(); }
		void Show() { Shown->SetText(FText::FromString(Values.IsValidIndex(Chosen) ? Values[Chosen].Text : FString())); }

		void Toggle(bool bShow)
		{
			Marked = Chosen;
			Anchor->SetIsOpen(bShow, false);
			if (bShow && Listed) ShowRow(Listed.ToSharedRef(), TEXT("options"), Marked);
		}

		/** An open list only marks. A closed box takes the value at once. */
		void Move(int32 Index)
		{
			if (!Values.IsValidIndex(Index)) return;
			if (!Anchor->IsOpen()) { Choose(Index); return; }
			Marked = Index;
			if (Listed) ShowRow(Listed.ToSharedRef(), TEXT("options"), Index);
		}

		void Choose(int32 Index)
		{
			if (Anchor->IsOpen())
			{
				Anchor->SetIsOpen(false);
				FSlateApplication::Get().SetKeyboardFocus(AsShared(), EFocusCause::SetDirectly); // The click on the list took it.
			}
			if (!Values.IsValidIndex(Index) || Index == Chosen) return;
			Chosen = Index;
			Show();
			const auto Self = AsShared(); // The answer can be a redraw that drops this widget.
			Report(Id, Now(), false);
			Report(Id, Now(), true);
		}

		TSharedRef<SWidget> MakeList()
		{
			const TWeakPtr<SPick> Weak = SharedThis(this);
			const FWidget Lines = List(TEXT("options"), Values.Num(), [Weak](int32 Index) -> FWidget
			{
				const auto Self = Weak.Pin();
				if (!Self || !Self->Values.IsValidIndex(Index)) return None();
				const auto Press = SNew(SPress, FItems{Clip(Text(Self->Values[Index].Text))}, TEXT("clear option"), [Weak, Index](SPress&)
				{
					if (const auto Pinned = Weak.Pin()) Pinned->Choose(Index);
				});
				Press->SetMarked([Weak, Index] { const auto Pinned = Weak.Pin(); return Pinned && Pinned->Marked == Index; });
				Mark(Press, TEXT("option:") + Self->Values[Index].Value, TEXT("option"), Self->Values[Index].Text);
				return Press;
			});
			Mark(Lines, TEXT("options"), TEXT("grid"));
			Listed = Lines;
			FFlex Shape;
			Shape.bColumn = true;
			Shape.Align = EAlign::Stretch;
			Shape.Pad = FMargin(1);
			Shape.Back = Style::Box(TEXT("#262b31"), TEXT("#535862"), 0);
			Shape.Ink = FLinearColor::White;
			return SNew(SBox).HeightOverride(FMath::Clamp(Values.Num(), 1, 18) * 24 + 2)[Flex({Grow(Lines)}, Shape)];
		}
	};

	/** The browser's tick box and its text. */
	class STick final : public SButton
	{
	public:
		SLATE_BEGIN_ARGS(STick) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FString& Id, const FString& Label, bool bChecked, const FInput& Options)
		{
			const auto Self = SharedThis(this);
			bOn = bChecked;
			static const FButtonStyle Bare = FButtonStyle().SetNormal(*Style::None()).SetHovered(*Style::None()).SetPressed(*Style::None())
				.SetDisabled(*Style::None()).SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
			SButton::Construct(SButton::FArguments().ButtonStyle(&Bare).ContentPadding(FMargin(22, 0, 0, 0)).VAlign(VAlign_Center).Cursor(EMouseCursor::Hand)
				.OnClicked_Lambda([this, Id]
				{
					bOn = !bOn;
					const TSharedRef<SWidget> Hold = AsShared(); // The answer can be a redraw that drops this widget.
					if (const auto Host = FindHost(Hold)) { Host->OnInput(Id, Now()); Host->OnChange(Id, Now()); }
					return FReply::Handled();
				})
				[Label.IsEmpty() ? None() : Text(Label, Options.Class)]);
			bLabel = !Label.IsEmpty();
			SetEnabled(!Options.bDisabled);
			const auto Control = Mark(SharedThis(this), Id, TEXT("check"), Options.Label.IsEmpty() ? Label : Options.Label);
			Control->Initial = Now();
			Control->Get = Safe(Self, [](STick& In) { return In.Now(); });
			Control->Set = Safe(Self, [](STick& In, const FString& Value) { In.bOn = Value == TEXT("true") || Value == TEXT("1"); });
			Control->Commit = Safe(Self, [Id](STick& In) { if (const auto Host = FindHost(In.AsShared())) Host->OnChange(Id, In.Now()); });
			SetTip(SharedThis(this), Control, Options.Tip);
		}

		virtual const FSlateBrush* GetFocusBrush() const override { return Style::None(); }

		virtual FVector2D ComputeDesiredSize(float Scale) const override
		{
			const FVector2D Size = SButton::ComputeDesiredSize(Scale);
			return FVector2D(bLabel ? Size.X : 15, FMath::Max(Size.Y, bLabel ? 18. : 15.));
		}

		virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override
		{
			return Event.GetKey() == EKeys::Enter ? FReply::Unhandled() : SButton::OnKeyDown(Geometry, Event); // Enter belongs to the form.
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Widget, bool) const override
		{
			const bool bFree = IsEnabled();
			const float Top = FMath::RoundToFloat((Geometry.GetLocalSize().Y - 15) / 2);
			const auto Paint = Geometry.ToPaintGeometry(FVector2f(15, 15), FSlateLayoutTransform(FVector2f(0, Top)));
			const TCHAR* Fill = bOn ? bFree ? IsHovered() ? TEXT("#5aadff") : TEXT("accent") : TEXT("#616264") : bFree ? TEXT("#3b3b3b") : TEXT("#363739");
			const TCHAR* Edge = bOn ? Fill : bFree ? IsHovered() ? TEXT("#a8a8a8") : TEXT("#858585") : TEXT("#525355");
			Style::Paint(Out, Layer++, Paint, Style::Box(Fill, Edge, 2.5f));
			if (bOn) Style::Paint(Out, Layer++, Paint, Style::Icon(TEXT("box-tick"), FVector2f(15, 15)),
				Style::Color(bFree ? TEXT("#3b3b3b") : TEXT("#363739")));
			FArrangedChildren Children(EVisibility::Visible);
			ArrangeChildren(Geometry, Children);
			for (int32 I = 0; I < Children.Num(); ++I)
				Layer = Children[I].Widget->Paint(Args.WithNewParent(this), Children[I].Geometry, Cull, Out, Layer + 1, Widget, true);
			if (bFree && ShowsFocus() && HasKeyboardFocus())
				Style::Paint(Out, ++Layer, Geometry.ToPaintGeometry(FVector2f(19, 19), FSlateLayoutTransform(FVector2f(-2, Top - 2))),
					Style::Box(FLinearColor::Transparent, Style::Color(TEXT("accent")), FVector4f(4, 4, 4, 4), 2));
			return Layer;
		}

	private:
		bool bOn = false, bLabel = false;
		FString Now() const { return bOn ? TEXT("true") : TEXT("false"); }
	};
}

FWidget Input(const FString& Id, const FString& Value, const FInput& Options) { return SNew(SLineInput, Id, Value, Options, false, false); }
FWidget Number(const FString& Id, const FString& Value, const FInput& Options) { return SNew(SLineInput, Id, Value, Options, true, false); }

FWidget Find(const FString& Id, const FString& Hint, const FString& Value)
{
	FInput Options;
	Options.Hint = Hint;
	return SNew(SLineInput, Id, Value, Options, false, true);
}

FWidget Check(const FString& Id, const FString& Label, bool bChecked, const FInput& Options) { return SNew(STick, Id, Label, bChecked, Options); }
FWidget Select(const FString& Id, const TArray<FOption>& Values, const FString& Value, const FInput& Options) { return SNew(SPick, Id, Values, Value, Options); }
FWidget TextArea(const FString& Id, const FString& Value, int32 Rows, const FInput& Options) { return SNew(STextInput, Id, Value, Rows, Options); }

FWidget Pre(const FString& Words, const FString& Class)
{
	FInput Options;
	Options.Class = TEXT("pre ") + Class;
	Options.bReadOnly = true;
	return SNew(STextInput, FString(), Words, 1, Options);
}
}
