// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLScreenData.h"

/** A block of cells from a spreadsheet, pasted over the shown rows from the selected one on. */
namespace ESQL::Window
{
void FDataScreen::OpenPaste(const FString& Text)
{
	const auto* Table = Info();
	const FString Why = Locked();
	if (!Table || !Why.IsEmpty()) { W.Fail(Why); return; }
	if (!Rows.Matched) { W.Fail(TEXT("A block replaces the values of rows. Add a row first.")); return; }
	const auto IsFree = [Table](const FString& Name) { const auto* Column = Table->Column(Name); return Column && !Column->bKey; };
	PasteColumn = IsFree(CellColumn) ? CellColumn : FString();
	for (const FColumnInfo& Column : Table->Columns) if (PasteColumn.IsEmpty() && !Column.bKey) PasteColumn = Column.Name;
	if (PasteColumn.IsEmpty()) { W.Fail(TEXT("Every column of this table belongs to its key.")); return; }
	PasteText = Text;
	PasteReview.Reset();
	ShowPaste();
	if (!Text.IsEmpty()) ReviewPaste();
}

void FDataScreen::ShowPaste()
{
	TArray<FOption> Columns;
	for (const FColumnInfo& Column : Info()->Columns) if (!Column.bKey) Columns.Add({Column.Name});
	FInput Look;
	Look.Hint = Look.Label = TEXT("Paste cells here");
	Look.Class = TEXT("nowrap");
	FItems Review;
	if (PasteReview)
	{
		TArray<TArray<FCell>> Lines;
		const auto Shown = [](const TSharedPtr<FJsonValue>& Value) { const auto Cell = Value->AsObject(); return IsNull(*Cell) ? FCell::Null() : FCell(Str(*Cell, TEXT("value")).Left(80)); };
		for (const auto& Value : Items(*PasteReview, TEXT("cells")))
		{
			const auto& Part = Value->AsArray();
			Lines.Add({Part[1]->AsString(), Part[2]->AsString(), Shown(Part[3]), Shown(Part[4])});
		}
		const int32 Count = Int(*PasteReview, TEXT("changed"));
		Review.Add(Mute(FString::Printf(TEXT("%d cell%s change%s"), Count, Count == 1 ? TEXT("") : TEXT("s"), Count == 1 ? TEXT("s") : TEXT("")) + (Count > Lines.Num() ? FString::Printf(TEXT(", the first %d are shown"), Lines.Num()) : FString())));
		if (Count) Review.Add(SimpleGrid({TEXT("Row"), TEXT("Column"), TEXT("Before"), TEXT("After")}, Lines));
	}
	W.Modal(TEXT("Paste a block · ") + W.Table, {P(TEXT("Copy cells in a spreadsheet. The block starts at the row ") + KeyName(W.Key) + TEXT(" and goes down the shown rows. \\N stands for NULL. Keys cannot be pasted."), TEXT("mute")),
		Field(TEXT("First column"), Select(TEXT("bind:pasteColumn"), Columns, PasteColumn)), TextArea(TEXT("#pasteText"), PasteText, 7, Look), Col(Review),
		Row({Grow(), Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("pasteReview"), TEXT("Review"), TEXT("eye"), TEXT("")),
			Btn(TEXT("pasteApply"), TEXT("Apply block"), TEXT("check"), TEXT("primary"), {}, !PasteReview || !Int(*PasteReview, TEXT("changed")))})}, TEXT("wide"));
}

TSharedPtr<FJsonObject> FDataScreen::PasteRequest(FString& Error)
{
	FString Text = PasteText.Replace(TEXT("\r\n"), TEXT("\n"));
	while (Text.EndsWith(TEXT("\n"))) Text.LeftChopInline(1); // A spreadsheet ends its last line.
	if (Text.IsEmpty()) { Error = TEXT("Paste cells first."); return nullptr; }
	int32 Lines = 1;
	for (const TCHAR Letter : Text) Lines += Letter == '\n';
	FCells Targets;
	for (int32 Index = Pick; Index < FMath::Min(Rows.Matched, Pick + Lines); ++Index)
	{
		if (!Rows.LoadBlock(W, Index)) { Error = Rows.Problem; return nullptr; }
		Targets.Add(MakeShared<FJsonValueObject>(Json({{TEXT("key"), Rows.Key(Index)}, {TEXT("cells"), *Rows.At(Index)}})));
	}
	return Json({{TEXT("table"), W.Table}, {TEXT("column"), PasteColumn}, {TEXT("tsv"), Text}, {TEXT("targets"), Targets}});
}

void FDataScreen::ReviewPaste()
{
	FString Error;
	const auto Request = PasteRequest(Error);
	if (!Request) { W.Fail(Error); return; }
	Request->SetBoolField(TEXT("validate_only"), true);
	const auto Reply = W.Call(TEXT("paste"), Request);
	if (!Reply) return;
	PasteReview = Reply;
	ShowPaste();
}

void FDataScreen::ApplyPaste()
{
	FString Error;
	const auto Request = PasteReview ? PasteRequest(Error) : nullptr;
	if (!Request) { W.Fail(Error.IsEmpty() ? FString(TEXT("Review the block first.")) : Error); return; }
	Request->SetStringField(TEXT("expected_revision"), Str(*PasteReview, TEXT("revision")));
	Request->SetStringField(TEXT("expected_candidate_digest"), Str(*PasteReview, TEXT("candidate_digest")));
	if (!W.Call(TEXT("paste"), Request)) return;
	const int32 Count = Int(*PasteReview, TEXT("changed"));
	PasteReview.Reset();
	PasteText.Reset();
	W.CloseModal();
	W.Redraw();
	W.Tell(FString::Printf(TEXT("Pasted %d cell%s into "), Count, Count == 1 ? TEXT("") : TEXT("s")) + W.Table + TEXT("."));
}
}
