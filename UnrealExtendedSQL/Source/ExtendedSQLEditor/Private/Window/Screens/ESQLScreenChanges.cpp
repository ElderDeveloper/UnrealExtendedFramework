// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/Screens/ESQLScreenChanges.h"

#include "Window/ESQLWindowGrid.h"
#include "Widgets/Layout/SBox.h"
#include "Window/ESQLWindowStyle.h"

/** The review: every difference between the draft and the published files, and the conflicts with other people's changes. */
namespace ESQL::Window
{
namespace
{
	/** Very long values are cut. The files hold them completely. */
	FString CutText(const FString& Words, int32 Most = 1500)
	{
		return Words.Len() > Most ? Words.Left(Most) + FString::Printf(TEXT("… (%d more characters)"), Words.Len() - Most) : Words;
	}

	FString FileFolder(const FString& Path) { return Path.Left(FMath::Max(0, Path.Find(TEXT("/")))); }

	/** The table or query that a source file belongs to. */
	FString FileOwner(const FString& Path)
	{
		FString Name = FPaths::GetCleanFilename(Path);
		for (const TCHAR* End : {TEXT(".contract.json"), TEXT(".policy.json"), TEXT(".generated.sql"), TEXT(".rows.sql"), TEXT(".sql"), TEXT(".json")})
			if (Name.RemoveFromEnd(End)) break;
		return Name;
	}

	/** One difference: its place, the old value and the new one. */
	FWidget DiffLine(const FString& Where, const FWidget& Old, const FWidget& New)
	{
		FFlex Shape;
		Shape.Gap = 12;
		Shape.Pad = FMargin(12, 8);
		Shape.Align = EAlign::Start;
		FFlex Under;
		Under.Min = FVector2f(0, 1);
		Under.Back = Style::Box(TEXT("#ffffff0e"));
		return Col({Flex({Grow(P(Where, TEXT("mono small")), 1.3f), Grow(Old), Grow(New)}, Shape), Flex({}, Under)}, 0);
	}

	FWidget DiffValue(const TSharedPtr<FJsonObject>& Cell, const TCHAR* Class)
	{
		const FCell Shown = CellShown(Cell);
		return P(Shown.bNull ? FString(TEXT("NULL")) : Shown.Text, FString(TEXT("mono small ")) + Class);
	}

	TSharedPtr<FJsonObject> ColumnOf(const TSharedPtr<FJsonObject>& Row, const FString& Column) { return Row ? Member(*Row, *Column) : nullptr; }
	bool SameCell(const TSharedPtr<FJsonObject>& A, const TSharedPtr<FJsonObject>& B)
	{
		return A.IsValid() == B.IsValid() && (!A || (Str(*A, TEXT("type")) == Str(*B, TEXT("type")) && Str(*A, TEXT("value")).Equals(Str(*B, TEXT("value")), ESearchCase::CaseSensitive)));
	}
}

FWidget PathText(const FString& Path, const FString& Class)
{
	const FString Whole = ShortPath(Path);
	TArray<FString> Parts;
	Whole.ParseIntoArray(Parts, TEXT("/"));
	FString Words = Whole;
	while (Words.Len() > 28 && Parts.Num() > 1) { Parts.RemoveAt(0); Words = TEXT("…/") + FString::Join(Parts, TEXT("/")); }
	const FWidget Widget = Text(Words, Class + TEXT(" clip"));
	Widget->SetToolTipText(FText::FromString(Whole));
	return Widget;
}

FCell CellShown(const TSharedPtr<FJsonObject>& Cell, const TCHAR* Missing)
{
	if (!Cell) return FCell(Missing);
	if (IsNull(*Cell)) return FCell::Null();
	const FString Text = Str(*Cell, TEXT("value"));
	return FCell(CutText(Str(*Cell, TEXT("type")) == TEXT("blob") ? TEXT("X'") + Text.ToUpper() + TEXT("'") : Text));
}

FWidget Panes(const TArray<TTuple<FString, FString, FString>>& Items)
{
	FFlex Shape;
	Shape.Gap = 12;
	Shape.Align = EAlign::Start;
	FItems Result;
	for (const auto& Item : Items)
		Result.Add(Grow(Col({Text(Item.Get<0>(), TEXT("small ") + Item.Get<1>()), SNew(SBox).MinDesiredHeight(70)[Pre(CutText(Item.Get<2>(), 20000), TEXT("small"))]}, 6)));
	return Flex(Result, Shape);
}

void FChangesScreen::Opened()
{
	// Somebody else can have changed the files since the window looked at them.
	W.Refresh();
}

/** The import dialog can lie over any tab. */
void FChangesScreen::OnChange(const FString& Id, const FString& Value)
{
	if (Id == TEXT("bind:exportTable")) { ExportTable = Value; return; }
	if (Id != TEXT("bind:importTable") || Value == ImportTable) return;
	ImportTable = Value;
	ImportChoices.Reset();
	if (!ImportPath.IsEmpty() || ImportAsset.IsValid()) W.Busy(TEXT("Reading the rows"), [this] { Preview(); });
}

void FChangesScreen::Reset()
{
	Review.Reset();
	Loaded.Reset();
	Wanted.Reset();
	Known.Reset();
	Example.Reset();
	Faults.Reset();
	Plan.Reset();
	Import.Reset();
	ImportAsset.Reset();
	ImportPath.Reset();
	ImportTable.Reset();
	ExportTable.Reset();
	ImportChoices.Reset();
}

bool FChangesScreen::Load()
{
	if (Review && Known == W.Project.Revision) return true;
	FString Error;
	Review = W.Call(TEXT("changes"), Json({{TEXT("limit"), PageRows}}), &Error);
	Known = W.Project.Revision;
	Loaded.Reset();
	Wanted.Reset();
	if (!Review) { Review = Json({{TEXT("problem"), Error}}); return false; }
	Loaded.Add(0, Items(*Review, TEXT("rows")));
	return true;
}

int32 FChangesScreen::Total(const TCHAR* Part) const
{
	const auto Counts = Review ? Member(*Review, TEXT("changes")) : nullptr;
	return Counts ? Int(*Counts, Part) : 0;
}

FCells FChangesScreen::Conflicts() const { return Review ? Items(*Review, TEXT("conflicts")) : FCells(); }

/** Null while the page of this row is not loaded. A visible card asks for it, and the next frame loads it. */
TSharedPtr<FJsonObject> FChangesScreen::RowAt(int32 Index)
{
	const int32 Page = Index / PageRows;
	if (const FCells* Rows = Loaded.Find(Page)) return Rows->IsValidIndex(Index % PageRows) ? (*Rows)[Index % PageRows]->AsObject() : nullptr;
	if (Wanted.IsEmpty()) W.Busy(TEXT("Loading more changes"), [this]
	{
		for (const int32 Number : Wanted.Array())
			if (const auto Reply = W.Call(TEXT("changes"), Json({{TEXT("limit"), PageRows}, {TEXT("offset"), Number * PageRows}}))) Loaded.Add(Number, Items(*Reply, TEXT("rows")));
		Wanted.Reset();
		W.RedrawPart(TEXT("body"));
	});
	Wanted.Add(Page);
	return nullptr;
}

FItems FChangesScreen::Tools()
{
	Load();
	const int32 Count = Total(TEXT("total"));
	const bool bOpen = Example || !Conflicts().IsEmpty(), bShort = Style::Below(1100);
	return {Ic(TEXT("fork"), TEXT("blue")), Text(TEXT("Change review"), TEXT("h3")), Tag(FString::Printf(TEXT("%d local"), Count)), Grow(),
		Btn(TEXT("example"), bShort ? FString() : FString(TEXT("Try a conflict")), TEXT("fork"), TEXT("clear"), TEXT("Try a conflict with a change that nobody made"), bOpen || !W.Project.Problem.IsEmpty()),
		Btn(TEXT("discard"), bShort ? FString() : FString(TEXT("Discard draft")), TEXT("undo"), TEXT("clear"), TEXT("Go back to the published state"), !Count && Conflicts().IsEmpty()),
		Btn(TEXT("sync"), TEXT("Publish"), TEXT("check"), TEXT("primary"), bOpen ? TEXT("Resolve the conflicts first") : TEXT("Write the changed files into the project"),
			bOpen || !Count || !W.Project.Problem.IsEmpty())};
}

FWidget FChangesScreen::ConflictCard(const FJsonObject& Item, const FString& Name) const
{
	const FString Kind = Str(Item, TEXT("kind")), Column = Str(Item, TEXT("column"));
	const bool bExample = Flag(Item, TEXT("example"));
	const auto Before = Member(Item, TEXT("before")), Mine = Member(Item, TEXT("mine")), Theirs = Member(Item, TEXT("theirs"));
	FString Title = Str(Item, TEXT("table"));
	for (const FString& Part : {Str(Item, TEXT("label")), Column}) if (!Part.IsEmpty()) Title += (Title.IsEmpty() ? TEXT("") : TEXT(" / ")) + Part;
	FItems Body;
	if (Kind == TEXT("cell"))
		Body.Add(SimpleGrid({TEXT("Before"), TEXT("Yours"), TEXT("Theirs")}, {{CellShown(Before), CellShown(Mine), CellShown(Theirs)}}));
	else if (Kind == TEXT("row"))
	{
		// The sides that still have the row, and the columns in which they differ.
		const auto Has = [](const TSharedPtr<FJsonObject>& Row) { return FCell(Row ? TEXT("Has the row") : TEXT("Deleted")); };
		TArray<TArray<FCell>> Lines = {{TEXT("Row"), Has(Before), Has(Mine), Has(Theirs)}};
		if (!Before) Lines[0][1] = FCell(TEXT("No row"));
		const auto Cell = [](const TSharedPtr<FJsonObject>& Row, const FString& Id) { return Row ? CellShown(ColumnOf(Row, Id)) : FCell(TEXT("")); };
		for (const FString& Id : Strings(Item, TEXT("columns")))
		{
			const auto A = ColumnOf(Before, Id), B = ColumnOf(Mine, Id), C = ColumnOf(Theirs, Id);
			if ((Before && Mine && !SameCell(A, B)) || (Before && Theirs && !SameCell(A, C)) || (Mine && Theirs && !SameCell(B, C))) Lines.Add({Id, Cell(Before, Id), Cell(Mine, Id), Cell(Theirs, Id)});
		}
		Body.Add(SimpleGrid({TEXT("Column"), TEXT("Before"), TEXT("Yours"), TEXT("Theirs")}, Lines));
	}
	else
	{
		// SQL of a table, or the texts of one or two files.
		const auto Words = [&Item](const TCHAR* Side)
		{
			FString Result = Str(Item, Side);
			if (const auto Files = Member(Item, Side))
				for (const auto& File : Files->Values)
				{
					FString Content;
					if (!File.Value->TryGetString(Content)) Content = TEXT("No file");
					Result += (Result.IsEmpty() ? TEXT("") : TEXT("\n")) + (Files->Values.Num() > 1 ? TEXT("-- ") + FString(File.Key) + TEXT("\n") : FString()) + Content;
				}
			return Result.IsEmpty() ? FString(TEXT("Absent")) : Result.TrimEnd();
		};
		Body.Add(Inset({Panes({{TEXT("Before"), TEXT("mute"), Words(TEXT("before"))}, {TEXT("Yours"), TEXT("green"), Words(TEXT("mine"))}, {TEXT("Theirs"), TEXT("red"), Words(TEXT("theirs"))}})}));
	}
	FItems Choices = {Btn(TEXT("resolve:") + Name + TEXT(":local"), TEXT("Keep mine"), {}, TEXT("")), Btn(TEXT("resolve:") + Name + TEXT(":source"), TEXT("Use theirs"), {}, TEXT("primary"))};
	if (bExample) Choices.Add(Btn(TEXT("cancelConflict"), TEXT("Cancel example")));
	Body.Add(Inset({Wrap(Choices)}));
	return Card({Clip(Text(Title, TEXT("h3"))), Grow(), Tag(bExample ? TEXT("Example") : TEXT("Resolve conflict"), bExample ? TEXT("info") : TEXT("warn"))}, Body);
}

FWidget FChangesScreen::SchemaCard(const FJsonObject& Item) const
{
	const FString Table = Str(Item, TEXT("table")), Kind = Str(Item, TEXT("kind")), Id = Str(Item, TEXT("id"));
	const bool bDropped = Kind == TEXT("Dropped");
	const auto Sql = [&Item](const TCHAR* Side, const TCHAR* Storage)
	{
		const FString Words = Str(Item, Side).TrimEnd(), Where = Str(Item, Storage);
		return Words.IsEmpty() ? FString(TEXT("Absent")) : FString(Where == TEXT("world") ? TEXT("-- World\n") : TEXT("-- Catalog\n")) + Words;
	};
	FItems Facts;
	for (const FString& Fact : Strings(Item, TEXT("items"))) Facts.Add(Tag(Fact));
	return Card({Clip(Text(Table, TEXT("h3"))), Tag(bDropped ? TEXT("Dropped · ") + Plural(Int(Item, TEXT("rows")), TEXT("row")) : Kind, bDropped ? TEXT("bad") : TEXT("info")), Grow(),
			bDropped ? None() : Btn(TEXT("editTable:") + Table, TEXT("Edit table"), TEXT("edit")),
			Btn(TEXT("revertTable:") + Table, TEXT("Revert"), TEXT("undo"), TEXT("clear"), TEXT("Put this table back as published"), !Conflicts().IsEmpty())},
		{Inset({Wrap(Facts, 6), Panes({{TEXT("Base"), TEXT("mute"), Sql(TEXT("before"), TEXT("storage_before"))}, {TEXT("Draft"), TEXT("mute"), Sql(TEXT("after"), TEXT("storage_after"))}})})});
}

FWidget FChangesScreen::FileCard(const FJsonObject& Item) const
{
	const FString Path = Str(Item, TEXT("path"));
	const bool bNew = !Item.HasTypedField<EJson::String>(TEXT("before")), bGone = !Item.HasTypedField<EJson::String>(TEXT("after"));
	return Card({Clip(Text(Path, TEXT("h3"))), Tag(bNew ? TEXT("New file") : bGone ? TEXT("Deleted") : TEXT("Edited"), bGone ? TEXT("bad") : TEXT("info")), Grow(),
			bGone ? None() : Btn(TEXT("editFile:") + Path, TEXT("Edit"), TEXT("edit")),
			Btn(TEXT("revertFile:") + Path, TEXT("Revert"), TEXT("undo"), TEXT("clear"), TEXT("Revert this file"), !Conflicts().IsEmpty())},
		{Inset({Panes({{TEXT("Published"), TEXT("red"), bNew ? FString(TEXT("No file")) : Str(Item, TEXT("before")).TrimEnd()},
			{TEXT("Draft"), TEXT("green"), bGone ? FString(TEXT("No file")) : Str(Item, TEXT("after")).TrimEnd()}})})});
}

FWidget FChangesScreen::RowCard(int32 Index)
{
	const auto Item = RowAt(Index);
	if (!Item) return Card({}, {Inset({Mute(TEXT("Loading…"))})});
	const FString Table = Str(*Item, TEXT("table")), Kind = Str(*Item, TEXT("kind")), Number = LexToString(Index);
	const auto Before = Member(*Item, TEXT("before")), After = Member(*Item, TEXT("after"));
	const auto* Info = W.Project.Table(Table);
	FItems Body;
	TSet<FString> Nested;
	for (const auto& Value : Items(*Item, TEXT("json"))) Nested.Add(Str(*Value->AsObject(), TEXT("column")));
	FItems Lines;
	for (const FString& Column : Strings(*Item, TEXT("columns")))
		if (!Nested.Contains(Column)) Lines.Add(DiffLine(Column, DiffValue(ColumnOf(Before, Column), TEXT("red")), DiffValue(ColumnOf(After, Column), TEXT("green"))));
	if (!Lines.IsEmpty()) Body.Add(Pad(FMargin(2, 4, 2, 0), Col(Lines, 0)));
	for (const auto& Entry : Items(*Item, TEXT("json")))
	{
		const auto Object = Entry->AsObject();
		FItems Changes = {Text(Str(*Object, TEXT("column")), TEXT("gold bold"))};
		const FCells& Edits = Items(*Object, TEXT("edits"));
		for (const auto& Edit : Edits)
		{
			const auto& Parts = Edit->AsArray();
			Changes.Add(DiffLine(Parts[0]->AsString(), P(CutText(Parts[1]->AsString()), TEXT("mono small red")), P(CutText(Parts[2]->AsString()), TEXT("mono small green"))));
		}
		if (Edits.IsEmpty()) Changes.Add(P(TEXT("Text representation changed. Compare the SQL below."), TEXT("mute small")));
		if (Flag(*Object, TEXT("more"))) Changes.Add(P(TEXT("First 100 changes. See the complete SQL below."), TEXT("mute small")));
		Body.Add(Inset(Changes));
	}
	const auto Sql = [&Item](const TCHAR* Side) { const FString Words = Str(*Item, Side); return Words.IsEmpty() ? FString(TEXT("No row")) : Words; };
	Body.Add(Section(TEXT("SQL comparison"), {Panes({{TEXT("Base"), TEXT("red"), Sql(TEXT("sql_before"))}, {TEXT("Draft"), TEXT("green"), Sql(TEXT("sql_after"))}})},
		Body.IsEmpty(), TEXT("change ") + Str(*Item, TEXT("id"))));
	return Card({Clip(Text(Table + TEXT(" / ") + Str(*Item, TEXT("label")), TEXT("h3"))), Tag(Kind, After ? TEXT("info") : TEXT("bad")), Grow(),
		After && Info ? Btn(TEXT("editChange:") + Number, TEXT("Edit"), TEXT("edit")) : None(),
		Btn(TEXT("revert:") + Number, TEXT("Revert"), TEXT("undo"), TEXT("clear"), TEXT("Revert this row"), !Conflicts().IsEmpty())}, Body);
}

FWidget FChangesScreen::Body()
{
	Load();
	TArray<TFunction<FWidget()>> Cards;
	const FString Problem = W.Project.Problem.IsEmpty() ? Str(*Review, TEXT("problem")) : W.Project.Problem, Notes = W.Recall(TEXT("merge notes"));
	if (!Problem.IsEmpty())
		Cards.Add([Problem] { return Col({Notice(Problem, TEXT("warn")), Wrap({Btn(TEXT("merge"), TEXT("Try again"), TEXT("undo"), TEXT(""), TEXT("Read the files on disk again"))})}, 10); });
	if (!Notes.IsEmpty()) Cards.Add([Notes] { return Col({Notice(Notes, TEXT("warn")), Wrap({Btn(TEXT("mergeNoted"), TEXT("Got it"), TEXT("check"), TEXT(""))})}, 10); });
	const FCells Open = Conflicts();
	if (Open.Num() > 1)
		Cards.Add([Count = Open.Num()]
		{
			return Bar({Clip(P(FString::Printf(TEXT("%d places changed on both sides. Choose a version for each."), Count))), Grow(),
				Btn(TEXT("resolveAll:local"), TEXT("Keep mine for all"), {}, TEXT("")), Btn(TEXT("resolveAll:source"), TEXT("Use theirs for all"), {}, TEXT(""))});
		});
	if (Example) Cards.Add([this] { return ConflictCard(*Example, TEXT("example")); });
	for (int32 I = 0; I < Open.Num(); ++I) Cards.Add([this, Item = Open[I]->AsObject(), I] { return ConflictCard(*Item, LexToString(I)); });
	for (const auto& Item : Items(*Review, TEXT("schema"))) Cards.Add([this, Item = Item->AsObject()] { return SchemaCard(*Item); });
	for (const auto& Item : Items(*Review, TEXT("files"))) Cards.Add([this, Item = Item->AsObject()] { return FileCard(*Item); });
	const int32 Rows = Int(*Review, TEXT("rows_total"));
	if (!Rows && Cards.IsEmpty())
		Cards.Add([]
		{
			return Card({}, {Inset({Text(TEXT("No local changes"), TEXT("h3")), P(TEXT("Edit a table or a record to compare the new values with the published files."), TEXT("mute")),
				Row({Btn(TEXT("beaconEdit"), TEXT("Browse data"), TEXT("table"), TEXT("primary"))})})});
		});
	const int32 First = Cards.Num();
	const float Side = Style::Below(745) ? 10 : 18;
	return List(TEXT("changes"), First + Rows, [this, Cards, First, Side](int32 Index) -> FWidget
	{
		return Pad(FMargin(Side, Index == 0 ? Side : 0, Side, 15), Index < First ? Cards[Index]() : RowCard(Index - First));
	});
}

FItems FChangesScreen::Foot()
{
	return {Clip(Small(TEXT("Publishes into ") + ShortPath(W.Bench.GetSourceDirectory()))), Grow(), Btn(TEXT("sourceFile"), TEXT("Export SQL"), TEXT("download"))};
}

FPanel FChangesScreen::Details()
{
	Load();
	const auto Number = [](int32 Count, const TCHAR* Class = TEXT("")) { return Tag(LexToString(Count), Class); };
	const int32 Open = Conflicts().Num();
	FItems Files;
	const FCells& Written = Items(*Review, TEXT("written"));
	constexpr int32 Most = 100;
	for (int32 I = 0; I < FMath::Min(Written.Num(), Most); ++I)
	{
		const auto& Entry = Written[I]->AsArray();
		const FString Kind = Entry[1]->AsString();
		Files.Add(Row({Grow(P(Entry[0]->AsString(), TEXT("mono small"))), Tag(Kind, Kind == TEXT("Deleted") ? TEXT("bad") : Kind == TEXT("New") ? TEXT("ok") : TEXT("info"))}));
	}
	if (Written.Num() > Most) Files.Add(Mute(FString::Printf(TEXT("and %d more"), Written.Num() - Most)));
	FItems Body = {Section(TEXT("Comparison"), {Field(TEXT("Local"), PathText(W.Bench.GetWorkDirectory() / TEXT("work.db"))),
		Field(TEXT("Source"), PathText(W.Bench.GetSourceDirectory())), Field(TEXT("Rows"), Number(Total(TEXT("rows")))), Field(TEXT("Tables"), Number(Total(TEXT("schema")))),
		Field(TEXT("Files"), Number(Total(TEXT("files")))), Field(TEXT("Conflicts"), Number(Open, Open ? TEXT("warn") : TEXT("ok")))})};
	if (!Files.IsEmpty()) Body.Add(Section(TEXT("Files to write"), Files));
	Body.Append({Section(TEXT("Checkout"), {CheckoutState()}),
		Section(TEXT("Workflow"), {P(TEXT("Publish checks the draft and writes the changed files. Build then makes the shipped catalog. Commit the files with your source control."), TEXT("mute small")),
			Btn(TEXT("validate"), TEXT("Validate draft"), TEXT("valid"), TEXT("")), Btn(TEXT("toResearch"), TEXT("Read merge design"), TEXT("book"))})});
	return {TEXT("Source control"), Body};
}

void FChangesScreen::Resolve(const FString& Which, const FString& Side)
{
	const auto Request = Json({{TEXT("side"), Side}});
	if (!Which.IsEmpty())
	{
		const FCells Open = Conflicts();
		const int32 Index = FCString::Atoi(*Which);
		if (!Open.IsValidIndex(Index)) return;
		Request->SetArrayField(TEXT("ids"), {MakeShared<FJsonValueString>(Str(*Open[Index]->AsObject(), TEXT("id")))});
	}
	const auto Reply = W.Call(TEXT("resolve"), Request);
	if (!Reply) return;
	W.Redraw();
	const int32 Left = Int(*Reply, TEXT("conflicts"));
	W.Tell(Left ? Plural(Left, TEXT("conflict")) + TEXT(" left.") : TEXT("All conflicts are resolved. Review the changes, then publish."));
}

/** The choice of an example is a real edit of the draft, as it would be after a real conflict. */
void FChangesScreen::FinishExample(const FString& Side)
{
	const auto Item = Example;
	const auto Chosen = Member(*Item, Side == TEXT("source") ? TEXT("theirs") : TEXT("mine"));
	const auto Values = MakeShared<FJsonObject>();
	Values->SetObjectField(Str(*Item, TEXT("column")), Chosen);
	if (!W.Call(TEXT("row_apply"), Json({{TEXT("table"), Str(*Item, TEXT("table"))}, {TEXT("op"), TEXT("update")}, {TEXT("key"), Items(*Item, TEXT("key"))}, {TEXT("values"), Values}}))) return;
	Example.Reset();
	W.Redraw();
	W.Tell(TEXT("The draft has the chosen value. Undo takes it back."));
}

/** Opens the editor of a source file. */
void FChangesScreen::Edit(const FString& Path)
{
	const FString Where = FileFolder(Path), Name = FileOwner(Path);
	if (Where == TEXT("policies")) W.Dispatch(TEXT("rulesFor:") + Name);
	else if (Where == TEXT("columns") || Where == TEXT("schema")) W.Dispatch(TEXT("editTable:") + Name);
	else W.Dispatch(TEXT("open:") + Name);
}

void FChangesScreen::Revert(const FString& Id)
{
	if (!W.Call(TEXT("change_revert"), Json({{TEXT("id"), Id}}))) return;
	W.Redraw();
	W.Tell(TEXT("Back to the published state. Undo brings your change back."));
}

bool FChangesScreen::Act(const FString& Name, const FString& Key, const FString& Sub)
{
	if (Name == TEXT("validate")) { W.Busy(TEXT("Validating the draft"), [this] { Validate(); }); return true; }
	if (Name == TEXT("build")) { Build(TEXT("ask")); return true; }
	if (Name == TEXT("buildPublish") || Name == TEXT("buildPublished") || Name == TEXT("buildSetup")) { Build(Name); return true; }
	if (Name == TEXT("place")) { GoTo(FCString::Atoi(*Key)); return true; }
	if (Name == TEXT("sync")) { bThenBuild = false; W.Busy(TEXT("Preparing the publication"), [this] { if (Ready()) ShowPublish(); }); return true; }
	if (Name == TEXT("syncOk")) { W.Busy(TEXT("Publishing"), [this] { Publish(); }); return true; }
	if (Name == TEXT("export")) { ShowExport(Key); return true; }
	if (Name == TEXT("exportDb"))
	{
		if (Key == TEXT("draft")) ExportFile(TEXT("draft_db"), TEXT(".db"), TEXT("SQLite files|*.db"));
		else if (Key == TEXT("published")) ExportFile(TEXT("published_db"), TEXT("-published.db"), TEXT("SQLite files|*.db"));
		else ExportFile(TEXT("built_db"), TEXT("-catalog.db"), TEXT("SQLite files|*.db"));
		return true;
	}
	if (Name == TEXT("sourceFile")) { ExportFile(TEXT("draft_sql"), TEXT(".sql"), TEXT("SQL files|*.sql")); return true; }
	if (Name == TEXT("exportProject")) { ExportFile(TEXT("project_zip"), TEXT(".zip"), TEXT("Zip files|*.zip")); return true; }
	if (Name == TEXT("exportTable")) { ExportRows(Key); return true; }
	if (Name == TEXT("importData"))
	{
		Import.Reset();
		ImportAsset.Reset();
		ImportPath.Reset();
		ImportChoices.Reset();
		ImportTable = W.Project.Table(Key) ? Key : W.Project.Table(W.Table) ? W.Table : W.Project.Tables.IsEmpty() ? FString() : W.Project.Tables[0].Name;
		ShowImport();
		return true;
	}
	if (Name == TEXT("importFile") || Name == TEXT("importAsset"))
	{
		ImportTable = W.Value(TEXT("bind:importTable"));
		if (Name == TEXT("importFile"))
		{
			FString Path;
			if (!W.Outside.PickFile(TEXT("Choose a CSV or JSON file"), W.Recall(TEXT("exchange folder"), FPaths::ProjectDir()), TEXT("Table data|*.csv;*.json"), Path)) return true;
			W.Remember(TEXT("exchange folder"), FPaths::GetPath(Path));
			ImportPath = Path;
			ImportAsset.Reset();
			// A file with the name of a table is meant for it.
			if (const FString Base = FPaths::GetBaseFilename(Path); W.Project.Table(Base)) ImportTable = Base;
		}
		else
		{
			auto* Asset = W.Outside.PickTable();
			if (!Asset) return true;
			ImportAsset.Reset(Asset);
			ImportPath.Reset();
		}
		ImportChoices.Reset();
		W.Busy(TEXT("Reading the rows"), [this] { Preview(); });
		return true;
	}
	if (Name == TEXT("importKeep"))
	{
		const FCells Open = Import ? Items(*Import, TEXT("conflicts")) : FCells();
		for (int32 I = 0; I < Open.Num(); ++I) if (Key == TEXT("all") || Key == LexToString(I)) ImportChoices.Add(Str(*Open[I]->AsObject(), TEXT("id")), Sub);
		ShowImport();
		return true;
	}
	if (Name == TEXT("importOk")) { W.Busy(TEXT("Importing the rows"), [this] { ImportNow(); }); return true; }

	if (Name == TEXT("merge")) { W.Reload(); return true; }
	if (Name == TEXT("mergeNoted")) { W.Remember(TEXT("merge notes"), {}, false); W.Redraw(); return true; }
	if (Name == TEXT("resolve")) { if (Key == TEXT("example") && Example) FinishExample(Sub); else Resolve(Key, Sub); return true; }
	if (Name == TEXT("resolveAll")) { Resolve({}, Key); return true; }
	if (Name == TEXT("example")) { Example = W.Call(TEXT("conflict_example")); W.Redraw(); return true; }
	if (Name == TEXT("cancelConflict")) { Example.Reset(); W.Redraw(); return true; }
	if (Name == TEXT("editChange"))
	{
		if (const auto Item = RowAt(FCString::Atoi(*Key))) W.OpenTable(Str(*Item, TEXT("table")), Items(*Item, TEXT("key")));
		return true;
	}
	if (Name == TEXT("editFile")) { Edit(Key); return true; }
	if (Name == TEXT("revert")) { if (const auto Item = RowAt(FCString::Atoi(*Key))) Revert(Str(*Item, TEXT("id"))); return true; }
	if (Name == TEXT("revertFile")) { Revert(TEXT("file:") + Key); return true; }
	if (Name == TEXT("revertTable"))
	{
		for (const auto& Item : Items(*Review, TEXT("schema")))
			if (Str(*Item->AsObject(), TEXT("table")) == Key) { Revert(Str(*Item->AsObject(), TEXT("id"))); break; }
		return true;
	}
	return false;
}

namespace
{
	const FScreenEntry ChangesEntry(TEXT("sync"), [](FWindow& W) { return MakeShared<FChangesScreen>(W); });
}
}
