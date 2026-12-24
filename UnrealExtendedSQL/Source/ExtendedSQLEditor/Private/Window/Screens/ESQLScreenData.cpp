// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLScreenData.h"

#include "ESQLPropertyData.h"
#include "ESQLScreenDataLooks.h"
#include "SESQLStudio.h"
#include "Window/ESQLWindowGrid.h"
#include "Window/ESQLWindowStyle.h"

namespace ESQL::Window
{
namespace
{
	const FString GridId = TEXT("#grid"), SearchSlot = FDataRows::SearchSlot, BlockSlot = FDataRows::BlockSlot;
	/** Rows that a search or an order needs more than a moment for. */
	constexpr int32 LongTable = 5000;

	/** Commands that take the selected row away, or show another one. The frame asks for its own. */
	bool LosesInput(const FString& Name)
	{
		static const TSet<FString> Names = {TEXT("new"), TEXT("duplicate"), TEXT("delete"), TEXT("refs"), TEXT("follow"), TEXT("filter"), TEXT("clearFilters"), TEXT("gridColumns"),
			TEXT("sort"), TEXT("jsonField"), TEXT("queryTable"), TEXT("browse"), TEXT("duplicateTable"), TEXT("dropTable"), TEXT("pasteBlock"), TEXT("goRow")};
		return Names.Contains(Name);
	}

	FString Joined(const FString& Name, const FString& Key, const FString& Sub)
	{
		return Name + (Key.IsEmpty() && Sub.IsEmpty() ? FString() : TEXT(":") + Key) + (Sub.IsEmpty() ? FString() : TEXT(":") + Sub);
	}

}

void FDataScreen::Reset()
{
	Rows = FDataRows();
	Form = MakeShared<FRowForm>();
	Entry.Reset();
	Next = nullptr;
	Parents.Reset();
	Notes.Reset();
	Links.Reset();
	CellColumn.Reset();
	Drawn.Reset();
	Pick = 0;
	Coming = INDEX_NONE;
}

/** Without a key somebody opened the table anew. With one the tab came back, or a certain row is wanted. */
void FDataScreen::Opened()
{
	bLeft = true;
	if (!W.Key.IsEmpty() || Rows.Table != W.Table || Rows.bView) return;
	ForgetFilter();
	Rows.Revision.Reset();
	Pick = 0;
	bTop = true;
}

FString FDataScreen::Locked() const
{
	const auto* Table = Info();
	return !Table ? FString(TEXT("A view shows the rows of its tables.")) : Table->bEditable ? FString() : Table->Reason.IsEmpty() ? FString(TEXT("This table is read-only.")) : Table->Reason;
}

bool FDataScreen::IsPending() const { return W.Tab == TEXT("data") && Form->Locked.IsEmpty() && Form->IsChanged(); }

void FDataScreen::ForgetFilter() { Rows.Ask = FDataRows::FAsk(); }

void FDataScreen::Sync()
{
	if (W.Table.IsEmpty()) return;
	const bool bOther = Rows.Table != W.Table, bWanted = !W.Key.IsEmpty() && !SameCells(W.Key, Form->Key);
	if (!bOther && !bWanted && Rows.Revision == W.Project.Revision) return;
	if (bOther)
	{
		ForgetFilter();
		CellColumn.Reset();
		Pick = 0;
	}
	int32 Found = Rows.Load(W, W.Table, W.Key);
	if (Found == INDEX_NONE && bWanted && Rows.Ask.IsFiltered())
	{
		ForgetFilter(); // The filter hides the row that somebody wants to see.
		Found = Rows.Load(W, W.Table, W.Key);
	}
	bReveal |= bWanted && Found != INDEX_NONE;
	Choose(Found == INDEX_NONE ? Pick : Found);
}

void FDataScreen::Choose(int32 Index)
{
	Pick = FMath::Clamp(Index, 0, FMath::Max(0, Rows.Matched - 1));
	if (Rows.Matched > 0) Rows.LoadBlock(W, Pick);
	const auto* Cells = Rows.At(Pick);
	const auto* Table = Info();
	const FCells Key = Rows.Key(Pick);
	if (!Cells || !Table)
	{
		// Nothing is shown. The key stays, so the row is selected again when the filter goes.
		Form = MakeShared<FRowForm>();
		Form->Key = W.Key;
		return;
	}
	W.Key = Key;
	const bool bSame = Form->Table == W.Table && !Key.IsEmpty() && SameCells(Key, Form->Key);
	if (bSame && Form->IsChanged())
	{
		Form->Locked = Locked(); // The draft changed under a form with unsaved input. The input stays, and Apply compares with the old cells.
		return;
	}
	Form = MakeShared<FRowForm>();
	Form->Mode = TEXT("record");
	Form->Locked = Locked();
	Form->Open(*Table, Rows, *Cells, Key);
	Notes.Reset();
}

void FDataScreen::Reload(bool bFromTop)
{
	bTop = bFromTop;
	if (Rows.Total > LongTable) { Search(0); return; }
	const int32 Found = Rows.Load(W, W.Table, W.Key);
	Choose(Found == INDEX_NONE ? 0 : Found);
	W.RedrawPart(TEXT("tools"));
	RedrawRows();
}

void FDataScreen::Search(double Delay)
{
	W.Later(SearchSlot, TEXT("page"), Rows.Request(W.Key), [this, Key = W.Key](const TSharedPtr<FJsonObject>& Reply, const FString& Error)
	{
		if (W.Tab != TEXT("data")) { Rows.Revision.Reset(); return; } // Loaded again when the tab comes back.
		if (IsPending())
		{
			// Somebody began to edit before the rows came. The old list stays.
			Rows.Ask = Before;
			W.RedrawPart(TEXT("tools"));
			W.RedrawPart(TEXT("foot"));
			return;
		}
		Rows.Problem = Error;
		int32 Found = Rows.Accept(W, Reply);
		if (!SameCells(Key, W.Key)) Found = Rows.Load(W, W.Table, W.Key); // Another row was selected meanwhile.
		Choose(Found == INDEX_NONE ? 0 : Found);
		W.RedrawPart(TEXT("tools"));
		RedrawRows();
	}, Delay);
	if (Rows.Total > LongTable) W.RedrawPart(TEXT("foot"));
}

/** Loads the block of a row that has just come into view. */
void FDataScreen::Bring(int32 Index)
{
	const int32 Block = Index / FDataRows::Block;
	if (Coming == Block && W.IsWaiting(BlockSlot)) return;
	Coming = Block;
	W.Later(BlockSlot, TEXT("page"), Rows.BlockRequest(Index), [this, Revision = Rows.Revision, Table = Rows.Table](const TSharedPtr<FJsonObject>& Reply, const FString& Error)
	{
		if (Rows.Revision != Revision || Rows.Table != Table) return;
		if (!Reply) { W.Tell(Error); return; }
		Rows.Take(Reply.ToSharedRef(), false);
		// The list stays as it is, because the user may still hold its scroll bar.
		const auto Control = W.Find(GridId);
		if (const auto Widget = Control ? Control->Widget.Pin() : nullptr) RemakeRows(Widget.ToSharedRef());
	}, Rows.HasNeighbour(Index) ? 0 : .06, true);
}

void FDataScreen::RedrawRows()
{
	W.RedrawPart(TEXT("body"));
	W.RedrawPart(TEXT("foot"));
	W.RedrawPart(TEXT("details"));
}

TArray<FString> FDataScreen::AllColumns() const
{
	TArray<FString> Result;
	if (const auto* Table = Info()) for (const FColumnInfo& Item : Table->Columns) Result.Add(Item.Name);
	else if (const auto* Shown = View()) Result = Shown->Columns;
	return Result;
}

TArray<FString> FDataScreen::ShownColumns() const
{
	TArray<FString> Hidden, Result = AllColumns();
	W.Recall(TEXT("hidden ") + W.Project.Profile + TEXT(" ") + W.Table).ParseIntoArray(Hidden, TEXT("|"));
	Result.RemoveAll([&Hidden](const FString& Name) { return Hidden.Contains(Name); });
	return Result.IsEmpty() ? AllColumns() : Result; // A schema change can leave only hidden columns.
}

FItems FDataScreen::Tools()
{
	Sync();
	if (W.Table.IsEmpty()) return {};
	const auto* Table = Info();
	const bool bView = !Table;
	const FString Why = Locked(), NoRow = Rows.Matched ? FString() : FString(TEXT("Select a row first"));
	const auto Tip = [](const FString& Reason, const TCHAR* Usual) { return Reason.IsEmpty() ? FString(Usual) : Reason; };
	FItems Result = {Ic(bView ? TEXT("eye") : TEXT("table"), TEXT("blue")), Clip(Text(W.Table, TEXT("title"))), Tag(LexToString(Rows.Total))};
	if (bView) Result.Add(Tag(TEXT("View")));
	else
	{
		const FString Off = NoRow.IsEmpty() ? Why : NoRow;
		const FString Design = Table->bManaged ? FString() : TEXT("schema/") + W.Table + TEXT(".sql is written by hand. Change it with a migration.");
		Result.Append({Sep(), Btn(TEXT("new"), TEXT("Add row"), TEXT("plus"), TEXT("primary"), Why, !Why.IsEmpty()),
			Btn(TEXT("duplicate"), {}, TEXT("copy"), TEXT("clear"), Tip(Off, TEXT("Duplicate selected row")), !Off.IsEmpty()),
			Btn(TEXT("delete"), {}, TEXT("trash"), TEXT("clear"), Tip(Off, TEXT("Delete selected row")), !Off.IsEmpty()),
			Btn(TEXT("editTable:") + W.Table, TEXT("Edit table"), TEXT("edit"), TEXT("clear"), Design, !Design.IsEmpty())});
	}
	const bool bFilter = !Rows.Ask.Column.IsEmpty() || Rows.Ask.Mode != TEXT("contains");
	Result.Append({Grow(), Window::Find(TEXT("#gridFind"), TEXT("Filter rows"), Rows.Ask.Search),
		Btn(TEXT("filter"), {}, TEXT("filter"), bFilter ? TEXT("active") : TEXT("clear"), TEXT("Filter by column")),
		Btn(TEXT("gridColumns"), {}, TEXT("gear"), TEXT("clear"), TEXT("Choose columns and row density"))});
	if (!bView) Result.Add(Btn(TEXT("tableMenu:") + W.Table, TEXT("More"), TEXT("down")));
	return Result;
}

FWidget FDataScreen::Body()
{
	Sync();
	if (W.Table.IsEmpty()) return Blank(TEXT("This project has no tables yet."), {Btn(TEXT("newTable"), TEXT("New table"), TEXT("plus"), TEXT("primary"))});
	if (!Rows.Problem.IsEmpty()) return Blank(Rows.Problem, {Btn(TEXT("tab:sync"), TEXT("Review changes"), TEXT("fork"), TEXT(""))});
	const bool bOther = Drawn != W.Table;
	if (bTop || bOther) W.Remember(TEXT("scroll #grid"), TEXT("0"), false);
	if (bLeft || bOther) W.Remember(TEXT("scroll x #grid"), TEXT("0"), false);
	if (bReveal) W.Remember(TEXT("scroll #grid"), LexToString(Pick < 8 ? 0 : Pick - 4), false);
	bTop = bReveal = bLeft = false;
	Drawn = W.Table;

	const auto* Table = Info();
	const auto Shown = MakeShared<TArray<FColumnInfo>>();
	FGrid Data;
	for (const FString& Name : ShownColumns())
	{
		FColumnInfo Column;
		if (const auto* Known = Table ? Table->Column(Name) : nullptr) Column = *Known;
		Column.Name = Name;
		FGridColumn Head;
		Head.Id = Name;
		Head.bSort = true;
		Head.Tip = Name + TEXT(" · ") + (Table ? Column.Type : FString(TEXT("view"))) + (Column.RefTable.IsEmpty() ? FString() : TEXT(" → ") + Column.RefTable + TEXT(".") + Column.RefColumn);
		if (Column.bKey)
		{
			Head.Head.Add(Ic(TEXT("key"), TEXT("gold"), 13));
			if (Table->Keys.Num() > 1) Head.Head.Add(Text(LexToString(Table->Keys.IndexOfByKey(Name) + 1), TEXT("h4")));
		}
		else if (!Column.RefTable.IsEmpty()) Head.Head.Add(Ic(TEXT("link"), TEXT("blue"), 13));
		Head.Head.Add(Text(Column.Title(), TEXT("h4")));
		if (Rows.Ask.Sort == Name) Head.Head.Add(Ic(Rows.Ask.bDown ? TEXT("down") : TEXT("up"), TEXT("blue"), 13));
		const auto First = Table ? nullptr : Rows.Cell(0, Name);
		const FString Stored = First ? Str(*First, TEXT("type")) : FString();
		Head.bRight = !Column.bKey && !Name.EndsWith(TEXT("_id")) && (Column.Type == TEXT("INTEGER") || Column.Type == TEXT("REAL") || Column.Type == TEXT("BOOLEAN") ||
			Stored == TEXT("integer") || Stored == TEXT("real"));
		Data.Columns.Add(Head);
		Shown->Add(MoveTemp(Column));
	}
	Data.Id = GridId;
	Data.Rows = Rows.Matched;
	Data.bClick = true;
	Data.bCompact = W.Recall(TEXT("compact")) == TEXT("true");
	Data.Selected = [this](int32 Index) { return Index == Pick; };
	if (!Style::Below(1100)) Data.Number = [this](int32 Index) { return NumberOf(Index); };
	Data.Cell = [this, Shown](int32 Index, int32 Column) -> FWidget { return CellOf(Index, (*Shown)[Column]); };
	const FWidget Whole = Window::Grid(Data);
	if (Rows.Matched) return Whole;
	const FString Why = Locked();
	return Col({Whole, Rows.Total ? Blank(TEXT("No matching rows."), {Btn(TEXT("clearFilters"), TEXT("Clear filters"), TEXT("undo"), TEXT(""))})
		: Table ? Blank(TEXT("This table is empty."), {Btn(TEXT("new"), TEXT("Add first row"), TEXT("plus"), TEXT(""), Why, !Why.IsEmpty())})
		: Blank(TEXT("This view has no rows.")), Grow()}, 0);
}

FWidget FDataScreen::NumberOf(int32 Index) const
{
	const bool bMarked = Rows.IsMarked(Index);
	const FWidget Result = Item(FString::Printf(TEXT("row:%d:"), Index), Text(bMarked ? FString(TEXT("●")) : LexToString(Index + 1), bMarked ? TEXT("mono small gold") : TEXT("mono small")));
	// The HTML has a button here without a name of its own.
	const auto Control = Result->GetMetaData<FControl>();
	Control->Id.Reset();
	Control->Kind = TEXT("button");
	return Result;
}

FWidget FDataScreen::CellOf(int32 Index, const FColumnInfo& Column)
{
	const auto Cell = Rows.Cell(Index, Column.Name);
	if (!Cell)
	{
		Bring(Index);
		return Text(TEXT("…"), TEXT("mute"));
	}
	const auto Plain = [](const FWidget& Widget) { Place(Widget, TEXT("grid")); return Widget; };
	const FString Value = Str(*Cell, TEXT("value")), Stored = Str(*Cell, TEXT("type")), Look = Looks::As(Column);
	if (Column.Type == TEXT("JSON"))
		return Pill(FString::Printf(TEXT("jsonCell:%d:%s"), Index, *Column.Name), Looks::Summary(*Cell), TEXT("json"), TEXT("Edit ") + Column.Name + TEXT(" · ") + KeyName(Rows.Key(Index)));
	if (IsNull(*Cell)) return Text(TEXT("NULL"), TEXT("violet mono italic"));
	if (Column.Type == TEXT("BOOLEAN"))
	{
		const bool bOn = Value != TEXT("0");
		if (!Locked().IsEmpty()) return Looks::Tick(bOn);
		return Item(FString::Printf(TEXT("tick:%d:%s"), Index, *Column.Name), Looks::Tick(bOn));
	}
	// Line breaks would make the row taller than the others.
	const FString Words = OneLine(Value.Left(400));
	const auto* Table = Info();
	const auto MedalOf = [&](const FColumnInfo& Icon) -> FWidget
	{
		const auto Name = Rows.Cell(Index, Icon.Name);
		const FString Source = Looks::With(Icon).IsEmpty() ? Icon.Name : Looks::With(Icon);
		const auto Tone = Rows.Cell(Index, Source);
		return Name ? Looks::Medal(Str(*Name, TEXT("value")), Looks::Accent(Table ? Table->Column(Source) : nullptr, Tone ? Str(*Tone, TEXT("value")) : FString())) : None();
	};
	if (Look == TEXT("title"))
	{
		const auto* Icon = Table ? Table->Column(Looks::With(Column)) : nullptr;
		return Row({Icon ? MedalOf(*Icon) : None(), Clip(Plain(Text(Words, TEXT("bold"))))});
	}
	if (Look == TEXT("badge")) return Looks::Badge(Words, Looks::Accent(&Column, Value));
	if (Look == TEXT("icon")) return MedalOf(Column);
	if (Look == TEXT("amount"))
	{
		const FString Icon = Str(*Column.Display, TEXT("icon"));
		return Row({Ic(Style::HasIcon(Icon) ? Icon : FString(TEXT("coin")), TEXT("gold")), Text(Words, TEXT("mono"))});
	}
	if (const FString* Label = Rows.Label(Column.Name, Value)) return Plain(Text(*Label));
	if (Column.bKey || Column.Name.EndsWith(TEXT("_id")))
	{
		FFlex Shape;
		Shape.Ink = Style::Color(TEXT("#add3fd"));
		return Flex({Clip(Plain(Text(Words, TEXT("mono"))))}, Shape);
	}
	if (Stored == TEXT("integer") || Stored == TEXT("real")) return Text(Words, TEXT("mono"));
	return Plain(Text(Words));
}

FItems FDataScreen::Foot()
{
	Sync();
	if (W.Table.IsEmpty() || !Rows.Problem.IsEmpty()) return {};
	FItems Result = {Small(Rows.Total > LongTable && W.IsWaiting(SearchSlot) ? FString(TEXT("Searching…")) : FString::Printf(TEXT("%d of %d rows"), Rows.Matched, Rows.Total))};
	const auto Icon = [](const TCHAR* Name) { return FString(Style::Below(700) ? TEXT("") : Name); };
	if (Rows.Ask.IsFiltered())
		Result.Add(Btn(TEXT("clearFilters"), (Rows.Ask.Column.IsEmpty() ? FString(TEXT("All")) : Rows.Ask.Column) + TEXT(" · Clear"), Icon(TEXT("close"))));
	Result.Add(Grow());
	if (View()) Result.Add(Small(TEXT("Derived view · edit source rows")));
	else Result.Append({Btn(TEXT("rowSchema"), TEXT("Schema"), Icon(TEXT("schema"))), Btn(TEXT("rulesFor:") + W.Table, TEXT("Replication"), Icon(TEXT("net"))),
		Btn(TEXT("visualFor:") + W.Table, TEXT("Query"), Icon(TEXT("code")))});
	Result.Add(Btn(TEXT("ddl"), TEXT("SQL"), Icon(TEXT("file")), TEXT("clear"), TEXT("View SQL")));
	return Result;
}

void FDataScreen::Ask(TFunction<void()> Then)
{
	Next = MoveTemp(Then);
	W.Modal(TEXT("Keep your row edits?"), {P(TEXT("You changed fields in ") + W.Table + TEXT(". Apply the row before leaving or discard the edits.")),
		Wrap({Btn(TEXT("dismiss"), TEXT("Stay")), Btn(TEXT("rowDiscard"), TEXT("Discard edits")),
			Btn(TEXT("rowKeep"), TEXT("Apply and continue"), TEXT("check"), TEXT("primary"))})});
}

bool FDataScreen::CanLeave(const FString& Command)
{
	if (!IsPending()) return true;
	if (Command == TEXT("save")) return ApplyRow();
	Ask([this, Command]
	{
		// The tab itself is closed by the editor, not by a command.
		if (Command != TEXT("close")) W.Dispatch(Command);
		else W.Tell(TEXT("Close the tab again."));
	});
	return false;
}

void FDataScreen::PickRow(int32 Index, bool bEdit)
{
	if (!Rows.LoadBlock(W, Index)) return;
	if (IsPending() && Index != Pick)
	{
		// The row can move when the edits are applied, but it keeps its key.
		Ask([this, Key = Rows.Key(Index)] { W.Key = Key; W.Redraw(); });
		return;
	}
	if (Index != Pick || !IsPending()) Choose(Index);
	if (Style::Below(745) || W.Recall(TEXT("right off")) == TEXT("true")) W.ShowSide(TEXT("right"), true);
	else W.RedrawPart(TEXT("details"));
	if (!bEdit) return;
	const FString Field = TEXT("record:") + CellColumn;
	const auto Control = W.Find(Field);
	W.Focus(Control ? Field : TEXT("jsonField:") + CellColumn);
	if (Control && Control->SetCaret && Control->Kind == TEXT("input")) Control->SetCaret(FTextSelection(FTextLocation(0, 0), FTextLocation(0, Control->Get().Len())));
}

void FDataScreen::MoveTo(int32 Index)
{
	Index = FMath::Clamp(Index, 0, Rows.Matched - 1);
	if (Index == Pick) return;
	if (IsPending()) { W.Tell(TEXT("Apply the selected row before moving.")); return; }
	if (!Rows.LoadBlock(W, Index)) return;
	Choose(Index);
	const auto Control = W.Find(GridId);
	if (const auto Widget = Control ? Control->Widget.Pin() : nullptr) ShowRow(Widget.ToSharedRef(), GridId, Index);
	W.RedrawPart(TEXT("details"));
}

bool FDataScreen::OnKey(const FKeyEvent& Event, const FString& Id)
{
	const FKey Key = Event.GetKey();
	const bool bCtrl = Event.IsControlDown() || Event.IsCommandDown();
	const auto Control = Id.IsEmpty() ? nullptr : W.Find(Id);
	if (Key == EKeys::Enter && (Id.StartsWith(TEXT("record:")) || Id.StartsWith(TEXT("entry:")) || Id == TEXT("#filterVal")) && Control &&
		Control->Kind != TEXT("select") && (Control->Kind != TEXT("text") || bCtrl))
	{
		W.Dispatch(Id[0] == 'r' ? TEXT("applyRecord") : Id[0] == 'e' ? TEXT("addRecord") : TEXT("filterBy"));
		return true;
	}
	if (W.HasModal()) return false;
	if (bCtrl && Key == EKeys::F) { W.Focus(TEXT("#gridFind")); return true; }
	if (Id != GridId || !Rows.Matched) return false;
	if (Key == EKeys::Down || Key == EKeys::Up) { MoveTo(Pick + (Key == EKeys::Down ? 1 : -1)); return true; }
	if (Key == EKeys::PageDown || Key == EKeys::PageUp) { MoveTo(Pick + (Key == EKeys::PageDown ? 15 : -15)); return true; }
	if (Key == EKeys::Home || Key == EKeys::End) { MoveTo(Key == EKeys::Home ? 0 : Rows.Matched - 1); return true; }
	if (View()) return false;
	if (Key == EKeys::Enter)
	{
		if (CellColumn.IsEmpty()) CellColumn = AllColumns()[0];
		PickRow(Pick, true);
		return true;
	}
	if (Key == EKeys::Delete) { W.Dispatch(TEXT("delete")); return true; }
	if (bCtrl && Key == EKeys::D) { W.Dispatch(TEXT("duplicate")); return true; }
	if (bCtrl && Key == EKeys::V) { W.Dispatch(TEXT("pasteBlock::clipboard")); return true; }
	return false;
}

void FDataScreen::OnInput(const FString& Id, const FString& Value)
{
	if (Id == TEXT("#gridFind"))
	{
		if (IsPending())
		{
			W.SetValue(Id, Rows.Ask.Search);
			Ask([this, Value] { Rows.Ask.Search = Value; Reload(true); W.Focus(TEXT("#gridFind")); });
			return;
		}
		if (!W.IsWaiting(SearchSlot)) Before = Rows.Ask;
		Rows.Ask.Search = Value;
		bTop = true;
		Search(.12);
	}
	else if (Id == TEXT("#pickFind")) FindPicks();
	else if (Id == TEXT("#pasteText")) { PasteText = Value; PasteReview.Reset(); W.SetDisabled(TEXT("pasteApply"), true); }
	else ReadField(Id, Value, false);
}

void FDataScreen::OnChange(const FString& Id, const FString& Value)
{
	if (Id == TEXT("bind:pasteColumn")) { PasteColumn = Value; PasteReview.Reset(); ShowPaste(); }
	else ReadField(Id, Value, true);
}

bool FDataScreen::Act(const FString& Name, const FString& Key, const FString& Sub)
{
	// The grid's own commands. Other tabs have rows too.
	const bool bHere = W.Tab == TEXT("data");
	if (bHere && IsPending() && LosesInput(Name))
	{
		Ask([this, Command = Joined(Name, Key, Sub)] { W.Dispatch(Command); });
		return true;
	}
	if (bHere && (Name == TEXT("row") || Name == TEXT("openRow")))
	{
		if (!Sub.IsEmpty()) CellColumn = Sub;
		if (!W.HasModal()) PickRow(FCString::Atoi(*Key), Name == TEXT("openRow") && Info());
		return true;
	}
	if (bHere && Name == TEXT("jsonCell"))
	{
		const auto Go = [this, Wanted = Rows.Key(FCString::Atoi(*Key)), Sub] { W.Key = Wanted; Sync(); W.Dispatch(TEXT("jsonField:") + Sub); };
		if (IsPending()) Ask(Go);
		else Go();
		return true;
	}
	if (bHere && Name == TEXT("tick"))
	{
		PickRow(FCString::Atoi(*Key));
		if (W.HasModal()) return true;
		if (auto* Field = Form->Find(Sub)) { Field->Text = Field->Text == TEXT("1") ? TEXT("0") : TEXT("1"); ApplyRow(); }
		return true;
	}
	if (bHere && Name == TEXT("sort"))
	{
		Before = Rows.Ask;
		Rows.Ask.bDown = Rows.Ask.Sort == Key && !Rows.Ask.bDown;
		Rows.Ask.Sort = Key;
		Reload(false);
		return true;
	}
	if (Name == TEXT("clearFilters")) { const auto Old = Rows.Ask; bLeft = true; ForgetFilter(); Rows.Ask.Sort = Old.Sort; Rows.Ask.bDown = Old.bDown; Reload(true); return true; }
	if (Name == TEXT("filter")) { ShowFilter(); return true; }
	if (Name == TEXT("filterBy"))
	{
		Rows.Ask.Mode = W.Value(TEXT("bind:filterOp"));
		Rows.Ask.Column = W.Value(TEXT("bind:filterCol"));
		Rows.Ask.Search = Rows.Ask.Mode == TEXT("null") ? FString() : W.Value(TEXT("#filterVal"));
		W.CloseModal();
		bLeft = true;
		Reload(true);
		return true;
	}
	if (Name == TEXT("gridColumns")) { ShowColumns(); return true; }
	if (Name == TEXT("allCols")) { for (const FString& Id : W.Ids(TEXT("show:"))) W.SetValue(Id, TEXT("true")); return true; }
	if (Name == TEXT("setCols")) { SetColumns(); return true; }
	if (Name == TEXT("ddl")) { ShowSql(); return true; }
	if (Name == TEXT("queryTable"))
	{
		W.CloseModal();
		W.Remember(TEXT("query text"), TEXT("SELECT * FROM \"") + W.Table.Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\" LIMIT 100;"), false);
		W.Dispatch(TEXT("queryText:scratch"));
		return true;
	}
	if (Name == TEXT("refs")) { ShowReferences(); return true; }
	if (Name == TEXT("goRow")) { const FCells Wanted = Links.FindRef(Key + TEXT(":") + Sub); W.CloseModal(); W.OpenTable(Key, Wanted); return true; }
	if (Name == TEXT("follow")) { Follow(Key); return true; }
	if (Name == TEXT("new") || Name == TEXT("duplicate")) { OpenEntry(Name == TEXT("duplicate")); return true; }
	if (Name == TEXT("addRecord")) { AddRow(); return true; }
	if (Name == TEXT("delete")) { ShowDelete(); return true; }
	if (Name == TEXT("removeRecord")) { RemoveRow(); return true; }
	if (Name == TEXT("applyRecord")) { ApplyRow(); return true; }
	if (Name == TEXT("discardRow")) { Form = MakeShared<FRowForm>(); Choose(Pick); W.RedrawPart(TEXT("details")); return true; }
	if (Name == TEXT("rowReload"))
	{
		W.CloseModal();
		W.Refresh(); // Files that changed on disk belong to the new values too.
		Rows.Revision.Reset();
		Sync();
		if (const auto* Cells = Rows.At(Pick)) Form->Rebase(Rows, *Cells);
		W.Redraw();
		return true;
	}
	if (Name == TEXT("rowKeep") || Name == TEXT("rowDiscard"))
	{
		const auto Then = MoveTemp(Next);
		Next = nullptr;
		if (Name == TEXT("rowDiscard")) { W.CloseModal(); Form = MakeShared<FRowForm>(); Choose(Pick); W.RedrawPart(TEXT("details")); }
		else if (!ApplyRow()) { Next = Then; return true; }
		if (Then) Then();
		return true;
	}
	if (Name == TEXT("pick")) { OpenPick(W.HasModal() ? TEXT("entry") : TEXT("record"), Key); return true; }
	if (Name == TEXT("picked")) { TakePick(FCString::Atoi(*Key)); return true; }
	if (Name == TEXT("pickBack")) { W.CloseModal(); if (Entry) ShowEntry(); return true; }
	if (Name == TEXT("import") && bHere) { ImportField(Key); return true; }
	if (Name == TEXT("pasteBlock"))
	{
		if (!Key.IsEmpty() && Key != W.Table) W.OpenTable(Key);
		W.CloseModal();
		OpenPaste(Sub == TEXT("clipboard") ? W.Outside.Clipboard() : FString());
		return true;
	}
	if (Name == TEXT("pasteReview")) { W.Busy(TEXT("Checking the block"), [this] { ReviewPaste(); }); return true; }
	if (Name == TEXT("pasteApply")) { W.Busy(TEXT("Pasting the block"), [this] { ApplyPaste(); }); return true; }
	return false;
}

void FDataScreen::ShowFilter()
{
	TArray<FOption> Columns = {{FString(), TEXT("Any column")}};
	for (const FString& Name : AllColumns()) Columns.Add({Name});
	FInput Condition;
	Condition.Label = TEXT("Condition");
	W.Modal(TEXT("Filter rows"), {Field(TEXT("Column"), Select(TEXT("bind:filterCol"), Columns, Rows.Ask.Column)),
		Field(TEXT("Match"), Select(TEXT("bind:filterOp"), {{TEXT("contains"), TEXT("Contains")}, {TEXT("equals"), TEXT("Equals")}, {TEXT("greater"), TEXT("Greater than")},
			{TEXT("less"), TEXT("Less than")}, {TEXT("null"), TEXT("Is NULL")}}, Rows.Ask.Mode, Condition)),
		Field(TEXT("Value"), Input(TEXT("#filterVal"), Rows.Ask.Search)), ModalBtns(TEXT("filterBy"), TEXT("Apply filter"))});
}

void FDataScreen::ShowColumns()
{
	const auto Shown = ShownColumns();
	const auto* Table = Info();
	FItems Items;
	for (const FString& Name : AllColumns())
	{
		const auto* Column = Table ? Table->Column(Name) : nullptr;
		const FString Type = Column ? Column->Type : FString(TEXT("TEXT"));
		FInput Look;
		Look.Label = Name + TEXT(" ") + Type;
		Items.Add(Row({Check(TEXT("show:") + Name, Name, Shown.Contains(Name), Look), Grow(), Tag(Type)}));
	}
	Items.Append({Check(TEXT("#denseRows"), TEXT("Compact rows"), W.Recall(TEXT("compact")) == TEXT("true")),
		Row({Btn(TEXT("allCols"), TEXT("Show all")), Grow(), Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("setCols"), TEXT("Apply"), TEXT("check"), TEXT("primary"))})});
	W.Modal(TEXT("Visible columns"), Items);
}

void FDataScreen::SetColumns()
{
	TArray<FString> Hidden;
	const auto Boxes = W.Ids(TEXT("show:"));
	for (const FString& Id : Boxes) if (!W.Checked(Id)) Hidden.Add(Id.RightChop(5));
	if (!Hidden.IsEmpty() && Hidden.Num() == Boxes.Num()) { W.Fail(TEXT("Keep a visible column.")); return; }
	W.Remember(TEXT("hidden ") + W.Project.Profile + TEXT(" ") + W.Table, FString::Join(Hidden, TEXT("|")));
	W.Remember(TEXT("compact"), W.Value(TEXT("#denseRows")));
	bLeft = true;
	W.CloseModal();
	W.Redraw();
}

void FDataScreen::ShowSql()
{
	FString Sql;
	if (const auto* Shown = View()) Sql = Shown->Sql.TrimEnd() + TEXT(";");
	else if (const auto Reply = W.Call(TEXT("schema_info"), Json({{TEXT("table"), W.Table}}))) Sql = Str(*Reply, TEXT("sql")).TrimEnd();
	else return;
	if (Sql.StartsWith(TEXT("-- esql-design:"))) Sql.RightChopInline(Sql.Find(TEXT("\n")) + 1); // That line is for the tools.
	W.Modal(W.Table + TEXT(" · SQL"), {Pre(Sql, TEXT("sql")), Btn(TEXT("queryTable"), TEXT("Query this relation"), TEXT("play"), TEXT("primary"))}, TEXT("wide"));
}

void FDataScreen::ShowReferences()
{
	constexpr int32 Most = 100;
	const auto Reply = W.Call(TEXT("row_references"), Json({{TEXT("table"), W.Table}, {TEXT("key"), W.Key}, {TEXT("limit"), Most}}));
	if (!Reply) return;
	Links.Reset();
	FItems Items;
	for (const auto& Value : Window::Items(*Reply, TEXT("references")))
	{
		const auto Item = Value->AsObject();
		const FString Name = Str(*Item, TEXT("table")), Id = Name + TEXT(":") + LexToString(Int(*Item, TEXT("index")));
		Links.Add(Id, Window::Items(*Item, TEXT("key")));
		Items.Add(Btn(TEXT("goRow:") + Id, Name + TEXT(".") + Str(*Item, TEXT("column")) + TEXT(" · ") + Str(*Item, TEXT("label")), TEXT("link"), TEXT("navline")));
	}
	const int32 Total = Int(*Reply, TEXT("total"));
	if (!Total) Items.Add(P(TEXT("No incoming foreign keys reference this record.")));
	if (Total > Most) Items.Add(Mute(FString::Printf(TEXT("The first %d of %d rows."), Most, Total)));
	FESQLRowRef Self;
	Self.Profile = W.Project.Profile;
	Self.Table = W.Table;
	Self.Key = Properties::RowKey(W.Key);
	Self.bHasKey = true;
	auto Others = Properties::FindReferences(Self);
	Others.Append(Strings(*Reply, TEXT("values")));
	if (!Others.IsEmpty()) Items.Append({Text(TEXT("Saved assets and JSON values"), TEXT("h4")), Pre(FString::Join(Others, TEXT("\n")), TEXT("small"))});
	Items.Add(P(TEXT("Saved assets are searched in the Unreal Editor. Names that code puts together are not found."), TEXT("mute small")));
	W.Modal(TEXT("References · ") + KeyName(W.Key), Items);
}

void FDataScreen::ShowDelete()
{
	const FString Why = Locked();
	if (!Why.IsEmpty() || !Rows.Matched) { W.Fail(Why.IsEmpty() ? FString(TEXT("Select a row first")) : Why); return; }
	const auto Reply = W.Call(TEXT("row_references"), Json({{TEXT("table"), W.Table}, {TEXT("key"), W.Key}, {TEXT("limit"), 1}}));
	if (!Reply) return;
	const FString Heading = TEXT("Delete ") + KeyName(W.Key) + TEXT("?");
	if (const int32 Count = Int(*Reply, TEXT("total")))
	{
		W.Modal(Heading, {Notice(TEXT("This would violate ") + Plural(Count, TEXT("foreign key reference")) + TEXT(". Update the linked records first."), TEXT("warn")),
			Btn(TEXT("refs"), TEXT("Inspect references"), TEXT("link"), TEXT(""))});
		return;
	}
	FESQLRowRef Self;
	Self.Profile = W.Project.Profile;
	Self.Table = W.Table;
	Self.Key = Properties::RowKey(W.Key);
	Self.bHasKey = true;
	const int32 Others = Properties::FindReferences(Self).Num() + Int(*Reply, TEXT("total_values"));
	W.Modal(Heading, {Others ? Notice(Plural(Others, TEXT("saved asset or JSON value")) + TEXT(" would lose this row. Find references shows them."), TEXT("warn")) : None(),
		P(TEXT("Remove this record from the draft?")), ModalBtns(TEXT("removeRecord"), TEXT("Delete row"))});
}

void FDataScreen::Follow(const FString& Column)
{
	const auto* Table = Info();
	const auto* From = Table ? Table->Column(Column) : nullptr;
	const auto* Parent = From ? W.Project.Table(From->RefTable) : nullptr;
	const auto Value = Rows.Cell(Pick, Column);
	if (!Parent || !Value) return;
	if (Parent->Keys.Num() == 1 && Parent->Keys[0] == From->RefColumn) { W.OpenTable(Parent->Name, {MakeShared<FJsonValueObject>(Value)}); return; }
	// The reference names another unique column of the parent.
	const auto Reply = W.Call(TEXT("page"), Json({{TEXT("table"), Parent->Name}, {TEXT("limit"), 1}, {TEXT("filter"), Json({{TEXT("column"), From->RefColumn}, {TEXT("op"), TEXT("equals")}, {TEXT("value"), Str(*Value, TEXT("value"))}})}}));
	if (!Reply || Items(*Reply, TEXT("rows")).IsEmpty()) return;
	const auto Names = Strings(*Reply, TEXT("columns"));
	FCells Key;
	for (const FString& Name : Parent->Keys) Key.Add(Items(*Reply, TEXT("rows"))[0]->AsArray()[Names.IndexOfByKey(Name)]);
	W.OpenTable(Parent->Name, Key);
}

namespace
{
	const FScreenEntry DataEntry(TEXT("data"), [](FWindow& W) { return MakeShared<FDataScreen>(W); });
}
}
