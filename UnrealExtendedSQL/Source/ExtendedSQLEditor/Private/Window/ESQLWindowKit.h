// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWindowControl.h"
#include "ESQLWindowLayout.h"
#include "Styling/SlateTypes.h"

/** The helper functions of the HTML editor (btn, tag, field, section, find ...) for Slate.
 * A screen builds its page from them again on every redraw and keeps no widget.
 * Class is a list of words from the CSS: clear primary danger active icon mini navline chosen, blue green gold red violet mute,
 * small tiny mono bold clip h2 h3 h4. The window of a control is found through its parents, so nothing here takes one. */
namespace ESQL::Window
{
	using FWidget = TSharedRef<SWidget>;

	// Layout. Every gap is in CSS pixels.
	/** Nothing. Rows and columns leave it out without a gap, as they do with an empty string in the HTML. */
	FWidget None();
	/** The free room, which pushes the rest to the other side. */
	FItem Grow();
	FItem Grow(const FWidget& Widget, float Share = 1);
	/** May become smaller than its content. A text then ends in an ellipsis. */
	FItem Clip(const FWidget& Widget);
	FItem Fixed(const FWidget& Widget, float Pixels);
	FWidget Flex(const FItems& Items, const FFlex& Shape);
	FWidget Row(const FItems& Items, float Gap = 8);
	/** The first entry on the left, the last one on the right. */
	FWidget Bar(const FItems& Items, float Gap = 8);
	FWidget Col(const FItems& Items, float Gap = 8);
	/** A row that starts a new line when it is full. */
	FWidget Wrap(const FItems& Items, float Gap = 8);
	FWidget Pad(const FMargin& Margin, const FWidget& Widget);
	FWidget Sep();
	/** Id keeps the position through a redraw. Put the table's name into it to start at the top for another table. */
	FWidget Scroll(const FString& Id, const FWidget& Content, bool bSideways = false);
	/** A scrolled column with the margins of a page. */
	FWidget Page(const FString& Id, const FItems& Items);

	// Text
	FWidget Text(const FString& Words, const FString& Class = {});
	FWidget Small(const FString& Words);
	FWidget Mute(const FString& Words);
	FWidget Mono(const FString& Words);
	/** A paragraph that uses as many lines as it needs. */
	FWidget P(const FString& Words, const FString& Class = {});
	FWidget Ic(const FString& Name, const FString& Class = {}, float Size = 16);
	FWidget Dot(const TCHAR* Color, float Size = 7);
	/** "1 row", "2 rows". */
	FString Plural(int32 Count, const TCHAR* Word);
	/** A text for a cell of one line. */
	FString OneLine(const FString& Words);
	FWidget Tag(const FString& Words, const FString& Class = {});
	/** Gives a drawing its words, as aria-label: a tick in a table is "True". */
	FWidget Alt(const FWidget& Widget, const FString& Words);

	// Controls that send a command. The command is also the name of the control.
	FWidget Btn(const FString& Act, const FString& Label, const FString& Icon = {}, const FString& Class = TEXT("clear"),
		const FString& Tip = {}, bool bDisabled = false);
	/** A button with more than one text in it. */
	FWidget BtnOf(const FString& Act, const FItems& Content, const FString& Icon = {}, const FString& Class = TEXT("clear"),
		const FString& Tip = {}, bool bDisabled = false);
	/** A button from Btn or BtnOf that also answers to a right click. */
	FWidget WithMenu(const FWidget& Button, const FString& Act);
	/** Something from Item or Slot that also answers to a double click. The first click has sent its own command by then. */
	FWidget WithDouble(const FWidget& Item, const FString& Act);
	/** The gold button of a structured value. */
	FWidget Pill(const FString& Act, const FString& Label, const FString& Icon = TEXT("json"), const FString& Tip = {});
	/** A wide button with an arrow at its end. bPlain shows the label in the font of the page. */
	FWidget LinkRow(const FString& Act, const FString& Label, const FString& Icon, const FString& Tip = {}, bool bPlain = false);
	/** Any content that can be clicked, such as a line of a tree or a field of a diagram. Its kind is item. */
	FWidget Item(const FString& Act, const FWidget& Content, const FString& Tip = {}, const FSlateBrush* Hover = nullptr);

	// Controls that hold a value. They report to IScreen::Input on every keystroke and to IScreen::Change when a change is finished.
	struct FInput
	{
		FString Hint, Label, Tip, Class;
		int32 MaxLength = 0;
		bool bDisabled = false, bReadOnly = false;
	};
	/** One value of a select and the text that is shown for it. */
	struct FOption
	{
		FString Value, Text;
		FOption(const TCHAR* InValue) : Value(InValue), Text(InValue) {}
		FOption(const FString& InValue) : Value(InValue), Text(InValue) {}
		FOption(const FString& InValue, const FString& InText) : Value(InValue), Text(InText) {}
	};
	FWidget Input(const FString& Id, const FString& Value, const FInput& Options = {});
	FWidget Number(const FString& Id, const FString& Value, const FInput& Options = {});
	FWidget Find(const FString& Id, const FString& Hint, const FString& Value = {});
	FWidget Check(const FString& Id, const FString& Label, bool bChecked, const FInput& Options = {});
	FWidget Select(const FString& Id, const TArray<FOption>& Values, const FString& Value, const FInput& Options = {});
	/** Class "sql" is the borderless code editor, which takes the room it gets. "sql json" colours JSON, "nowrap" keeps long lines. */
	FWidget TextArea(const FString& Id, const FString& Value, int32 Rows = 3, const FInput& Options = {});
	/** Read-only code that can be selected and copied. SQL and JSON are coloured. Class "sql" or "json" says which one it is, "path" is a narrow box for one line, "bare" has no frame, for a card that already has one. */
	FWidget Pre(const FString& Words, const FString& Class = {});

	// Parts of a page
	/** A title on the left and a control on the right. The title names a control that has no name of its own. */
	FWidget Field(const FString& Title, const FWidget& Control, const FString& Tip = {});
	FWidget Field(const FWidget& Title, const FString& Name, const FWidget& Control, const FString& Tip = {});
	/** A column of fields with their margins. */
	FWidget Fields(const FItems& Items);
	/** A titled part that folds. The window remembers its state by name, or by Key when the same name stands on many cards. */
	FWidget Section(const FString& Name, const FItems& Items, bool bOpen = true, const FString& Key = {});
	FWidget Notice(const FString& Words, const FString& Class = {});
	/** A framed box. Head is one title or a row, Body gets no margin of its own. */
	FWidget Card(const FItems& Head, const FItems& Body);
	FWidget Inset(const FItems& Items, float Margin = 14);
	FWidget Blank(const FString& Words, const FItems& More = {});
	/** Joined buttons of which one is active. */
	FWidget Seg(const FItems& Items);
	/** The bar above and the bar below the work area. */
	FWidget Tools(const FItems& Items);
	FWidget Foot(const FItems& Items);
	/** One line of a query: a word on the left and its controls. */
	FWidget Brow(const FString& Word, const FItems& Items);
	/** Side is left, right or empty. */
	FWidget PanelHead(const FString& Title, const FString& Icon, const FString& Side = {});
	/** The right panel: its head, a scrolled body and, if given, a bar that stays at the bottom. */
	FWidget Details(const FString& Title, const FItems& Body, const FWidget& Bottom = None());
	/** The bar with Reset and Apply at the bottom of a form. */
	FWidget RowActions(const FItems& Items);
	/** Cancel and one blue button. */
	FWidget ModalBtns(const FString& Act, const FString& Label, bool bDisabled = false);

	/** A cell of a small table: a text, NULL or a widget. */
	struct FCell
	{
		FString Text;
		bool bNull = false;
		TSharedPtr<SWidget> Widget;
		FCell(const TCHAR* In) : Text(In) {}
		FCell(const FString& In) : Text(In) {}
		FCell(int32 In) : Text(LexToString(In)) {}
		FCell(const FWidget& In) : Widget(In) {}
		static FCell Null() { FCell Cell(TEXT("")); Cell.bNull = true; return Cell; }
	};
	/** A table with a few rows, all of them drawn. Use Grid (ESQLWindowGrid.h) for data. */
	FWidget SimpleGrid(const TArray<FString>& Columns, const TArray<TArray<FCell>>& Rows, TFunction<bool(int32 Row)> Selected = nullptr);

	/** The ring around a button is shown after a key and not after a click. */
	void ShowFocus(bool bShow);
}
