// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLFile.h"

#include "Window/ESQLWindowGrid.h"
#include "Window/ESQLWindowStyle.h"

/** The rows of an opened file, a page at a time, and the inspector of one value. */
namespace ESQL::Window
{
using namespace File;

namespace
{
	/** What a value looks like in a line. NULL and the empty text are not the same. */
	FWidget Shown(const TOptional<FString>& Value, int32 Limit)
	{
		if (!Value) return Text(TEXT("NULL"), TEXT("violet italic"));
		return Value->IsEmpty() ? Text(TEXT("Empty string"), TEXT("mute italic")) : Text(OneLine(Value->Left(Limit)));
	}

	/** Sixteen bytes in a line: their place, their digits and their letters. */
	FString Dump(const FString& Hex)
	{
		FString Result;
		for (int32 At = 0; At < Hex.Len(); At += 32)
		{
			FString Digits, Letters;
			for (int32 I = At; I < At + 32; I += 2)
			{
				if (I == At + 16) Digits += TEXT(" ");
				if (I >= Hex.Len()) { Digits += TEXT("   "); continue; }
				Digits += Hex.Mid(I, 2) + TEXT(" ");
				const int32 Code = FParse::HexNumber(*Hex.Mid(I, 2));
				Letters.AppendChar(Code >= 32 && Code < 127 ? static_cast<TCHAR>(Code) : TEXT('.'));
			}
			Result += FString::Printf(TEXT("%08x  %s %s\n"), At / 2, *Digits, *Letters);
		}
		return Result.TrimEnd();
	}
}

FItems FFileGuest::DataTools()
{
	const FRelation& Shown = Table();
	FItems Items = {Clip(Text(Shown.Name, TEXT("h2")))};
	if (Shown.bView) Items.Add(Tag(TEXT("View · read-only")));
	else
	{
		const bool bOff = !CanEdit();
		Items.Append({Btn(TEXT("dbRowNew"), TEXT("Add row"), TEXT("plus"), TEXT("primary")), Btn(TEXT("dbRowEdit"), TEXT("Edit"), TEXT("edit"), TEXT("clear"), TEXT("Edit row"), bOff),
			Btn(TEXT("dbRowDuplicate"), {}, TEXT("copy"), TEXT("clear"), TEXT("Duplicate row"), bOff), Btn(TEXT("dbRowDelete"), {}, TEXT("trash"), TEXT("clear"), TEXT("Delete row"), bOff)});
	}
	Items.Append({Grow(), Window::Find(TEXT("#fileSearch"), TEXT("Search this relation"), Now.View.Search), Btn(TEXT("fileFind"), {}, TEXT("search"), TEXT("clear"), TEXT("Search all rows"))});
	if (!Now.View.Search.IsEmpty()) Items.Add(Btn(TEXT("fileClear"), {}, TEXT("close"), TEXT("clear"), TEXT("Clear filter")));
	Items.Add(Btn(TEXT("tab:schema"), TEXT("Schema"), TEXT("schema")));
	return Items;
}

FWidget FFileGuest::DataBody()
{
	const FRelation& Of = Table();
	FGrid Grid;
	Grid.Id = TEXT("#fileGrid");
	Grid.bClick = true;
	Grid.Rows = Rows.Num();
	for (int32 I = 0; I < Of.Columns.Num(); ++I)
	{
		const FColumn& Column = Of.Columns[I];
		FItems Head;
		if (Column.Key) Head.Add(Ic(TEXT("key"), TEXT("gold"), 13));
		Head.Add(Text((Column.Key && Of.Keys.Num() > 1 ? LexToString(Column.Key) : FString()) + Column.Name));
		if (Now.View.Sort.Equals(Column.Name, ESearchCase::CaseSensitive)) Head.Add(Ic(Now.View.bAscending ? TEXT("up") : TEXT("down"), {}, 13));
		FItems Kind = {Text(Column.Declared.IsEmpty() ? TEXT("untyped") : Column.Declared, TEXT("tiny mute bold"))};
		if (Column.Type == TEXT("JSON")) Kind.Append({Text(TEXT("·"), TEXT("tiny mute bold")), Text(TEXT("JSON"), TEXT("tiny gold bold"))});
		FFlex Shape;
		Shape.bColumn = true;
		Shape.Align = EAlign::Start;
		Shape.Gap = 1;
		FGridColumn& Out = Grid.Columns.AddDefaulted_GetRef();
		Out.Id = LexToString(I);
		Out.Head = {Flex({BtnOf(FString::Printf(TEXT("fileSort:%d"), I), Head, {}, TEXT("clear head"), TEXT("Sort by ") + Column.Name), Row(Kind, 3)}, Shape)};
	}
	Grid.Number = [this](int32 Index) { return Btn(FString::Printf(TEXT("filePick:%d"), Index), LexToString(Now.View.Offset + Index + 1), {}, TEXT("clear mini")); };
	Grid.Selected = [this](int32 Index) { return Index == Now.View.Selected; };
	Grid.Cell = [this](int32 Index, int32 Place) -> FWidget
	{
		if (!Rows.IsValidIndex(Index) || !Rows[Index].Values.IsValidIndex(Place)) return None();
		const FRow& Item = Rows[Index];
		const auto& Columns = Table().Columns;
		if (const FString* Tree = Item.Trees.Find(Place))
			return Pill(FString::Printf(TEXT("fileCell:%d:%d"), Index, Place), Tree->Left(60), TEXT("json"), TEXT("Inspect ") + (Columns.IsValidIndex(Place) ? Columns[Place].Name : FString()));
		return Shown(Item.Values[Place], 140);
	};
	if (!Rows.IsEmpty()) return Window::Grid(Grid);
	return Col({Fixed(Window::Grid(Grid), 60), Grow(Blank(Now.View.Search.IsEmpty() ? TEXT("No rows in this relation") : TEXT("No matches")))}, 0);
}

FItems FFileGuest::Pages()
{
	const int64 End = Now.View.Offset + Rows.Num();
	const FString Range = Count ? FString::Printf(TEXT("%lld–%lld"), Now.View.Offset + 1, End) : FString(TEXT("0"));
	return {Clip(Text(FString::Printf(TEXT("%s of %lld%s rows"), *Range, Count, Now.View.Search.IsEmpty() ? TEXT("") : TEXT(" filtered")))), Grow(),
		Row({Select(TEXT("bind:fileSize"), {TEXT("10"), TEXT("50"), TEXT("100"), TEXT("250"), TEXT("500")}, LexToString(PageSize), [] { FInput Look; Look.Label = TEXT("Rows per page"); return Look; }()),
			Btn(TEXT("filePrev"), {}, TEXT("left"), TEXT("clear"), TEXT("Previous page"), !Now.View.Offset), Btn(TEXT("fileNext"), {}, TEXT("right"), TEXT("clear"), TEXT("Next page"), End >= Count)})};
}

FPanel FFileGuest::RowDetails()
{
	const FRow* Item = Picked();
	if (!Item) return {TEXT("Row details"), {Blank(TEXT("Select a row to inspect its values."))}};
	FItems Properties;
	const auto& Columns = Table().Columns;
	for (int32 I = 0; I < Columns.Num() && Item->Values.IsValidIndex(I); ++I)
	{
		const auto& Value = Item->Values[I];
		const FString* Tree = Item->Trees.Find(I);
		const FString Words = !Value ? FString(TEXT("NULL")) : Tree ? *Tree : Value->IsEmpty() ? FString(TEXT("Empty string")) : Value->Left(220);
		FItems Name;
		if (Columns[I].Key) Name.Add(Ic(TEXT("key"), TEXT("gold"), 13));
		Name.Add(Clip(Mono(Columns[I].Name)));
		FFlex Line;
		Line.bColumn = true;
		Line.Align = EAlign::Stretch;
		Line.Gap = 4;
		Line.Pad = FMargin(0, 6);
		FFlex Under;
		Under.Min = FVector2f(0, 1);
		Under.Back = Style::Box(TEXT("line"));
		Properties.Add(Col({Flex({Bar({Clip(Row(Name, 4)), Tag(Item->Types[I])}),
			LinkRow(FString::Printf(TEXT("fileCell:%d:%d"), Now.View.Selected, I), OneLine(Words), Tree ? TEXT("json") : TEXT(""), TEXT("Inspect ") + Columns[I].Name, true)}, Line), Flex({}, Under)}, 0));
	}
	return {TEXT("Row details"), {Inset({Bar({Clip(Mono(RowName(*Item))), CanEdit() ? Btn(TEXT("dbRowEdit"), TEXT("Edit row"), TEXT("edit")) : Tag(TEXT("Read-only"))})}),
		Section(TEXT("Properties"), Properties), Row({Btn(TEXT("tab:schema"), TEXT("Inspect schema"), TEXT("schema"))})}};
}

void FFileGuest::ShowCell(int32 Index, int32 Place)
{
	if (!Rows.IsValidIndex(Index) || !Table().Columns.IsValidIndex(Place)) return;
	const auto Request = Ask({{TEXT("table"), Now.View.Table}, {TEXT("column"), Table().Columns[Place].Name}});
	if (Rows[Index].Identity) Request->SetObjectField(TEXT("identity"), Rows[Index].Identity);
	// A view has only the order that the page has. Without a sort and a filter it is the order of the view itself.
	Request->SetNumberField(TEXT("place"), static_cast<double>(Now.View.Offset + Index));
	Request->SetStringField(TEXT("search"), Now.View.Search);
	Request->SetStringField(TEXT("sort"), Now.View.Sort);
	Request->SetBoolField(TEXT("ascending"), Now.View.bAscending);
	Now.View.Field = Place;
	Send(TEXT("db form"), TEXT("db_cell"), Request, [this, Index, Place](const FJsonObject& Reply) { if (Rows.IsValidIndex(Index)) DrawCell(Index, Place, Reply); });
}

void FFileGuest::DrawCell(int32 Index, int32 Place, const FJsonObject& Value)
{
	const FColumn& Column = Table().Columns[Place];
	const FRow& Item = Rows[Index];
	const FString Type = Str(Value, TEXT("type")), Words = Str(Value, TEXT("text")), Hex = Str(Value, TEXT("hex"));
	const int32 Bytes = Int(Value, TEXT("size"));
	CellTree = nullptr;
	FString Problem;
	if (Column.Type == TEXT("JSON") && Type == TEXT("text") && !Flag(Value, TEXT("cut")))
	{
		const auto Tree = MakeShared<FJsonTree>();
		Tree->Root = TEXT("$");
		Tree->Act = TEXT("dbCellJ");
		Tree->bLocked = true;
		if (Tree->Doc.Read(Words, Problem)) CellTree = Tree;
		else Problem = TEXT("This cell cannot be projected as JSON. ") + Problem;
	}
	FItems Body = {Wrap({Tag(Column.Declared.IsEmpty() ? TEXT("No declaration") : Column.Declared), Text(TEXT("Storage ") + Type, TEXT("mute")), Tag(FString::Printf(TEXT("Row %lld"), Now.View.Offset + Index + 1)),
		Bytes ? Tag(FString::Printf(TEXT("%d bytes"), Bytes)) : None()})};
	if (!Problem.IsEmpty()) Body.Add(Notice(Problem, TEXT("warn")));
	if (Flag(Value, TEXT("cut"))) Body.Add(Notice(TEXT("Only the first MiB of this value is shown."), TEXT("warn")));
	if (CellTree) Body.Add(Fixed(W.Live(TEXT("cell tree"), [this] { return CellTree ? JsonLines(CellTree.ToSharedRef(), TEXT("#cellTree")) : None(); }), W.Height * .3f));
	Body.Add(Section(TEXT("Stored value"), {Pre(Type == TEXT("null") ? TEXT("SQL NULL") : Type == TEXT("blob") ? FString::Printf(TEXT("BLOB · %d bytes"), Bytes) : Words.IsEmpty() ? TEXT("Empty string") : Words)}, !CellTree && Type != TEXT("blob")));
	if (!Hex.IsEmpty())
	{
		// Four kilobytes are 256 lines. Nobody reads more of them here.
		FItems Lines = {Pre(Dump(Hex.Left(8192)), TEXT("small"))};
		if (Bytes > 4096) Lines.Add(P(FString::Printf(TEXT("The first 4096 of %d bytes."), Bytes), TEXT("mute small")));
		Body.Add(Section(TEXT("Bytes"), Lines, Type == TEXT("blob")));
	}
	const bool bEdit = Item.Identity && !Column.Hidden && !Item.Omitted.Contains(Place);
	Body.Add(Row({bEdit ? Btn(FString::Printf(TEXT("dbRowEdit:%d"), Place), TEXT("Edit value"), TEXT("edit"), TEXT("primary")) : None(),
		Btn(FString::Printf(TEXT("fileColumn:%d"), Place), TEXT("Column details"), TEXT("schema"), TEXT("")), Grow(), Btn(TEXT("dismiss"), TEXT("Done"), TEXT("check"), TEXT("primary"))}));
	W.Modal(Now.View.Table + TEXT(" · ") + Column.Name, Body, TEXT("wide"));
}
}
