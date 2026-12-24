// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/Screens/ESQLScreenInspectorCopies.h"

#include "HAL/FileManager.h"
#include "Misc/ScopeExit.h"
#include "Widgets/Layout/SBox.h"
#include "Window/ESQLWindowGrid.h"
#include "Window/ESQLWindowStyle.h"

namespace ESQL::Window::Play
{
namespace
{
	constexpr int32 MaxShown = 5000, MaxAnswer = 50;

	FString Letter(int32 Side) { return Side ? TEXT("B") : TEXT("A"); }
	FInput Named(const TCHAR* Label) { FInput Options; Options.Label = Label; return Options; }
	FString Number(int64 Value) { return FText::AsNumber(Value).ToString(); }
}

FWidget ChangeTag(EESQLRowChange Kind)
{
	if (Kind == EESQLRowChange::Added) return Tag(TEXT("Added"), TEXT("ok"));
	return Kind == EESQLRowChange::Removed ? Tag(TEXT("Removed"), TEXT("bad")) : Tag(TEXT("Changed"), TEXT("info"));
}

FWidget BeforeAfter(const TArray<FString>& Columns, const TArray<FESQLValue>& Before, const TArray<FESQLValue>& After, const TCHAR* Left, const TCHAR* Right)
{
	TArray<TArray<FCell>> Lines;
	for (int32 I = 0; I < Columns.Num(); ++I)
	{
		const bool bSame = Before.IsValidIndex(I) && After.IsValidIndex(I) && Before[I] == After[I];
		const auto Side = [&](const TArray<FESQLValue>& Row) { return FCell(P(Row.IsValidIndex(I) ? Short(Row[I], 400) : FString(TEXT("—")), bSame ? TEXT("small mute") : TEXT("small gold"))); };
		Lines.Add({FCell(Text(Columns[I], TEXT("small"))), Side(Before), Side(After)});
	}
	return SimpleGrid({TEXT("Column"), Left, Right}, Lines);
}

void FCopies::Reset()
{
	Alive = MakeShared<bool>(true);
	for (auto& Copy : Copies) Copy = FCopy();
	Tables.Reset();
	Detail = FESQLTableDifference();
	Answer = FAnswer();
	Picked = INDEX_NONE;
}

bool FCopies::Act(const FString& Name, const FString& Key)
{
	const int32 Side = Key == TEXT("b");
	if (Name == TEXT("pieDraft")) TakeDraft(Side);
	else if (Name == TEXT("pieOpen")) OpenFile(Side);
	else if (Name == TEXT("pieReport")) AskReport(Side);
	else if (Name == TEXT("piePick")) PickReport(Key);
	else if (Name == TEXT("pieReportOk")) OpenReport(Side);
	else if (Name == TEXT("pieHow")) { How = Key; Picked = INDEX_NONE; W.Redraw(); }
	else if (Name == TEXT("pieTable")) { if (HasBoth()) Load(Key); W.Redraw(); }
	else if (Name == TEXT("pieRead")) ReadBoth();
	else return false;
	return true;
}

// Taking a copy

void FCopies::Keep(int32 Side, const TSharedPtr<FESQLInspection>& Copy, const FString& From)
{
	const int64 Revision = Copy->GetInfo().Revision;
	Copies[Side] = {Copy, From + (Revision < 0 ? FString() : FString::Printf(TEXT(" · revision %lld"), Revision))};
	CompareAll();
	W.Redraw();
	W.Tell(FString::Printf(TEXT("%s holds %s."), *Letter(Side), *Copies[Side].Title));
}

void FCopies::Capture(int32 Side, const FPlayer* Player)
{
	const auto Session = Player ? Player->Session.Pin() : nullptr;
	if (!Session) { W.Fail(TEXT("Start a game first.")); return; }
	const FString From = Player->Role + TEXT(" · ") + (Player->Info.bReplica ? FString(TEXT("replica")) : Player->Info.Profile);
	Copies[Side].bWaiting = true;
	// The game answers in one of its next updates, or at once with a refusal.
	FESQLPIE::Capture(*Session, [this, Weak = Alive.ToWeakPtr(), Side, From](FESQLResult Result, TSharedPtr<FESQLInspection> Copy)
	{
		if (!Weak.IsValid()) return;
		Copies[Side].bWaiting = false;
		if (Result.IsSuccess() && Copy) { Keep(Side, Copy, From); return; }
		W.Redraw();
		W.Fail(Result.Message);
	});
	W.Redraw();
}

void FCopies::TakeDraft(int32 Side)
{
	// The tool writes a file for a moment. The copy lives in memory.
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::CreateTempFilename(FPlatformProcess::UserTempDir(), TEXT("ESQL-Copy-"), TEXT(".db")));
	ON_SCOPE_EXIT { IFileManager::Get().Delete(*Path, false, true, true); };
	if (!W.Call(TEXT("export_file"), Json({{TEXT("what"), TEXT("draft_db")}, {TEXT("path"), Path}}))) return;
	TSharedPtr<FESQLInspection> Copy;
	const auto Result = FESQLInspection::OpenSave(Path, Copy);
	if (Result.IsSuccess()) Keep(Side, Copy, TEXT("Current draft"));
	else W.Fail(Result.Message);
}

void FCopies::OpenFile(int32 Side)
{
	FString Path;
	if (!W.Outside.PickFile(TEXT("Open SQLite file"), FPaths::ProjectSavedDir(), TEXT("SQLite (*.db;*.sqlite;*.sqlite3)|*.db;*.sqlite;*.sqlite3|All files|*.*"), Path)) return;
	TSharedPtr<FESQLInspection> Copy;
	const auto Result = FESQLInspection::OpenSave(FPaths::ConvertRelativePathToFull(Path), Copy);
	if (Result.IsSuccess()) Keep(Side, Copy, FPaths::GetCleanFilename(Path));
	else W.Fail(Result.Message);
}

void FCopies::AskReport(int32 Side)
{
	W.Modal(TEXT("Open report"), {P(TEXT("A support report is a folder with report.json and a copy of the world. If the session used a catalog, choose the archived catalog of that build too."), TEXT("small mute")),
		Field(TEXT("Report folder"), Row({Grow(Input(TEXT("#pieFolder"), FString(), Named(TEXT("Report folder")))), Btn(TEXT("piePick:folder"), {}, TEXT("file"), TEXT("icon"), TEXT("Browse"))})),
		Field(TEXT("Catalog"), Row({Grow(Input(TEXT("#pieCatalog"), FString(), Named(TEXT("Catalog")))), Btn(TEXT("piePick:catalog"), {}, TEXT("file"), TEXT("icon"), TEXT("Browse"))})),
		ModalBtns(TEXT("pieReportOk:") + Letter(Side).ToLower(), TEXT("Open report"))});
}

void FCopies::PickReport(const FString& What)
{
	const bool bFolder = What == TEXT("folder");
	FString Path;
	if (bFolder ? W.Outside.PickFolder(TEXT("Report folder"), FPaths::ProjectSavedDir(), Path) : W.Outside.PickFile(TEXT("Archived catalog"), FPaths::ProjectSavedDir(), TEXT("SQLite (*.db)|*.db"), Path))
		W.SetValue(bFolder ? TEXT("#pieFolder") : TEXT("#pieCatalog"), FPaths::ConvertRelativePathToFull(Path));
}

void FCopies::OpenReport(int32 Side)
{
	const FString Folder = W.Value(TEXT("#pieFolder"));
	TSharedPtr<FESQLInspection> Copy;
	const auto Result = FESQLInspection::OpenReport(Folder, W.Value(TEXT("#pieCatalog")), Copy);
	if (!Result.IsSuccess()) { W.Fail(Result.Message); return; }
	W.CloseModal();
	Keep(Side, Copy, TEXT("Report ") + FPaths::GetCleanFilename(Folder));
}

// Comparing

void FCopies::CompareAll()
{
	Tables.Reset();
	Detail = FESQLTableDifference();
	Answer = FAnswer();
	Picked = INDEX_NONE;
	if (!HasBoth()) return;
	TArray<FString> Names;
	for (const auto& Copy : Copies)
	{
		TArray<FESQLInspectedTable> Found;
		if (const auto Result = Copy.View->Tables(Found); !Result.IsSuccess()) { W.Fail(Result.Message); return; }
		for (const auto& Known : Found) Names.AddUnique(Known.Name);
	}
	Names.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
	for (const FString& Name : Names)
		if (const auto Result = FESQLInspection::Compare(*Copies[0].View, *Copies[1].View, Name, 0, 0, Tables.AddDefaulted_GetRef()); !Result.IsSuccess()) { W.Fail(Result.Message); return; }
	const auto* First = Tables.FindByPredicate([](const auto& Item) { return !Item.IsSame(); });
	if (First) Load(First->Name);
}

void FCopies::Load(const FString& Table)
{
	Picked = INDEX_NONE;
	const auto Result = FESQLInspection::Compare(*Copies[0].View, *Copies[1].View, Table, 0, MaxShown, Detail);
	if (!Result.IsSuccess()) W.Fail(Result.Message);
}

void FCopies::SetSql(const FString& Text)
{
	Sql = Text;
	Answer = FAnswer();
	W.RedrawPart(TEXT("pieAnswer"));
}

void FCopies::ReadBoth()
{
	Answer = FAnswer();
	Answer.bRead = true;
	FESQLStatement Query;
	Query.Sql = Sql;
	for (int32 I = 0; I < 2 && Answer.Problem.IsEmpty(); ++I)
	{
		if (!Copies[I].View) continue;
		Answer.Data[I] = Copies[I].View->Read(Query);
		if (!Answer.Data[I].IsSuccess()) Answer.Problem = Letter(I) + TEXT(" · ") + Answer.Data[I].Message;
	}
	if (Answer.Problem.IsEmpty() && HasBoth() && Answer.Data[0].Columns != Answer.Data[1].Columns) Answer.Problem = TEXT("The result columns differ between A and B.");
	const auto &Left = Answer.Data[0].Rows, &Right = Answer.Data[1].Rows;
	if (Answer.Problem.IsEmpty())
		for (int32 I = 0; I < FMath::Max(Left.Num(), Right.Num()); ++I)
			if (!HasBoth() || !Left.IsValidIndex(I) || !Right.IsValidIndex(I) || Left[I] != Right[I]) Answer.Rows.Add(I);
	W.RedrawPart(TEXT("pieAnswer"));
}

// Drawing

FWidget FCopies::Summary(bool bLink) const
{
	FItems Lines;
	for (int32 I = 0; I < 2; ++I)
	{
		const auto& Copy = Copies[I];
		Lines.Add(Field(Letter(I), P(Copy.bWaiting ? FString(TEXT("Copying…")) : Copy.View ? Copy.Title : FString(TEXT("Empty")), Copy.View ? TEXT("small") : TEXT("small mute"))));
	}
	if (bLink) Lines.Add(Btn(TEXT("pieDiff"), TEXT("Compare copies"), TEXT("fork"), TEXT("")));
	return Section(TEXT("Copies"), Lines);
}

FItems FCopies::Details() const
{
	if (How == TEXT("tables") && Detail.Rows.IsValidIndex(Picked))
		return {Summary(false), Section(TEXT("Row"), {BeforeAfter(Detail.Columns, Detail.Rows[Picked].Before, Detail.Rows[Picked].After, TEXT("A"), TEXT("B"))})};
	return {Summary(false), Section(TEXT("Row"), {P(TEXT("Choose a different row to see every column of both copies."), TEXT("small mute"))})};
}

FString FCopies::Note() const
{
	if (!HasBoth()) return TEXT("Read-only copies in memory");
	int64 Sum = 0;
	for (const auto& Item : Tables) Sum += Item.Total();
	return Number(Sum) + (Sum == 1 ? TEXT(" different row") : TEXT(" different rows"));
}

FWidget FCopies::CopyCard(int32 Side, bool bGame)
{
	const FString Which = Letter(Side).ToLower();
	const auto& Copy = Copies[Side];
	const FWidget Name = Copy.View ? Text(Copy.Title, TEXT("clip")) : Text(Copy.bWaiting ? TEXT("Copying…") : TEXT("Choose what to compare"), TEXT("mute clip"));
	return Card({Text(Letter(Side), TEXT("h3")), Clip(Name), Grow()}, {Inset({Wrap({
		Btn(TEXT("pieTake:") + Which, TEXT("Running game"), TEXT("play"), TEXT(""), bGame ? TEXT("Freeze a copy of the session in Live") : TEXT("Start a game first"), !bGame),
		Btn(TEXT("pieDraft:") + Which, TEXT("Current draft"), TEXT("db"), TEXT("")), Btn(TEXT("pieOpen:") + Which, TEXT("Open .db…"), TEXT("file"), TEXT("")),
		Btn(TEXT("pieReport:") + Which, TEXT("Open report…"), TEXT("book"), TEXT(""))})}, 12)});
}

FWidget FCopies::Page(const FPlayer* Player)
{
	const bool bGame = Player != nullptr;
	FItems Items = {Row({Grow(CopyCard(0, bGame)), Grow(CopyCard(1, bGame))}, 14)};
	if (Style::Below(1100)) Items = {CopyCard(0, bGame), CopyCard(1, bGame)};
	if (!Copies[0].View && !Copies[1].View) Items.Add(Notice(TEXT("Choose two copies to see which rows differ. Both are read-only and stay in memory until you choose others.")));
	else
	{
		const auto Part = [this](const TCHAR* Key, const TCHAR* Label, const TCHAR* Icon) { return Btn(FString(TEXT("pieHow:")) + Key, Label, Icon, How == Key ? TEXT("active") : TEXT("clear")); };
		Items.Add(Row({Seg({Part(TEXT("tables"), TEXT("Tables"), TEXT("table")), Part(TEXT("sql"), TEXT("SQL"), TEXT("code"))}), Grow()}));
		if (How == TEXT("sql")) Items.Add(SqlCard());
		else if (!HasBoth()) Items.Add(Notice(TEXT("Choose the second copy to compare them.")));
		else Items.Append({TablesCard(), RowsCard()});
	}
	return Window::Page(TEXT("diff"), Items);
}

FWidget FCopies::TablesCard()
{
	const auto Count = [](int64 Rows) { return Rows < 0 ? FCell(Text(TEXT("—"), TEXT("mute"))) : FCell(LexToString(Rows)); };
	const auto Changes = [](int64 Rows, const TCHAR* Class) { return FCell(Text(LexToString(Rows), Rows ? Class : TEXT("mute"))); };
	TArray<TArray<FCell>> Lines;
	int32 Different = 0;
	for (const auto& Item : Tables)
	{
		Different += !Item.IsSame();
		const TCHAR* State = Item.IsSame() ? TEXT("Same") : Item.RowsA < 0 ? TEXT("Only in B") : Item.RowsB < 0 ? TEXT("Only in A") : Item.Total() ? TEXT("Different") : TEXT("Other columns");
		Lines.Add({FCell(Btn(TEXT("pieTable:") + Item.Name, Item.Name, TEXT("table"), Detail.Name == Item.Name ? TEXT("active mini") : TEXT("clear mini"))), Count(Item.RowsA), Count(Item.RowsB),
			Changes(Item.Added, TEXT("green")), Changes(Item.Removed, TEXT("red")), Changes(Item.Changed, TEXT("blue")), FCell(Tag(State, Item.IsSame() ? TEXT("ok") : TEXT("warn")))});
	}
	return Card({Text(TEXT("Tables"), TEXT("h3")), Grow(), Tag(FString::Printf(TEXT("%d of %d differ"), Different, Tables.Num()))},
		{SimpleGrid({TEXT("Table"), TEXT("Rows A"), TEXT("Rows B"), TEXT("Added"), TEXT("Removed"), TEXT("Changed"), TEXT("State")}, Lines)});
}

FWidget FCopies::RowsCard()
{
	if (Detail.Name.IsEmpty()) return Notice(TEXT("Both copies hold the same rows."));
	const auto Remark = [](const FString& Words, const TCHAR* Class) { return Inset({P(Words, Class)}, 12); };
	FItems Lines;
	if (Detail.Keys.IsEmpty()) Lines.Add(Remark(TEXT("The two sides have no common primary key, so whole rows are compared."), TEXT("small mute")));
	for (int32 I = 0; I < 2; ++I)
		if (const auto& Only = I ? Detail.OnlyB : Detail.OnlyA; !Only.IsEmpty()) Lines.Add(Remark(FString::Printf(TEXT("Columns only in %s: %s"), *Letter(I), *FString::Join(Only, TEXT(", "))), TEXT("small gold")));
	if (Detail.Rows.IsEmpty()) Lines.Add(Remark(TEXT("Every row is the same."), TEXT("small mute")));
	else
	{
		FGrid Data;
		Data.Id = TEXT("#pieDiff");
		Data.Rows = Detail.Rows.Num();
		Data.bClick = true;
		Data.Selected = [this](int32 Index) { return Index == Picked; };
		for (const TCHAR* Name : {TEXT("Change"), TEXT("Key"), TEXT("Values")})
		{
			FGridColumn Column;
			Column.Id = Name;
			Column.Head = {Text(Name)};
			Data.Columns.Add(Column);
		}
		Data.Cell = [this](int32 Index, int32 Column) -> FWidget
		{
			const auto& Row = Detail.Rows[Index];
			if (Column == 0) return ChangeTag(Row.Kind);
			if (Column == 1) return Text(KeyText(Detail.Columns, Row.Before.IsEmpty() ? Row.After : Row.Before, Detail.Keys), TEXT("clip"));
			return Text(Story(Detail.Columns, Row.Before, Row.After, Detail.Keys), TEXT("clip"));
		};
		Lines.Add(SNew(SBox).HeightOverride(FMath::Min(420.f, 40.f + 42.f * Detail.Rows.Num()))[Grid(Data)]);
	}
	if (Detail.Total() > Detail.Rows.Num()) Lines.Add(Remark(FString::Printf(TEXT("The first %s of %s differences."), *Number(Detail.Rows.Num()), *Number(Detail.Total())), TEXT("small mute")));
	return Card({Text(Detail.Name, TEXT("h3")), Grow(), Tag(Number(Detail.Total()) + (Detail.Total() == 1 ? TEXT(" difference") : TEXT(" differences")))}, Lines);
}

FWidget FCopies::SqlCard()
{
	return Col({TextArea(TEXT("#pieSql"), Sql, 4, Named(TEXT("SQL"))),
		Row({Btn(TEXT("pieRead"), TEXT("Read and compare"), TEXT("play"), TEXT("primary"), TEXT("Read both copies · Ctrl+Enter")), Grow(), Small(TEXT("Read-only. Use ORDER BY to compare rows by position."))}),
		W.Live(TEXT("pieAnswer"), [this] { return AnswerCard(); })}, 11);
}

FWidget FCopies::AnswerCard() const
{
	if (!Answer.bRead) return None();
	if (!Answer.Problem.IsEmpty()) return Notice(Answer.Problem, TEXT("warn"));
	if (Answer.Rows.IsEmpty()) return Notice(HasBoth() ? TEXT("Both copies give the same rows.") : TEXT("The query returns no rows."));
	TArray<FString> Columns = {TEXT("Copy"), TEXT("Row")};
	Columns.Append(Answer.Data[Copies[0].View ? 0 : 1].Columns);
	TArray<TArray<FCell>> Lines;
	for (int32 N = 0; N < FMath::Min(MaxAnswer, Answer.Rows.Num()); ++N)
		for (int32 I = 0; I < 2; ++I)
		{
			if (!Copies[I].View) continue;
			const int32 At = Answer.Rows[N];
			auto& Line = Lines.AddDefaulted_GetRef();
			Line = {FCell(Tag(Letter(I), I ? TEXT("ok") : TEXT("info"))), FCell(At + 1)};
			for (int32 C = 2; C < Columns.Num(); ++C) Line.Add(Answer.Data[I].Rows.IsValidIndex(At) ? CellOf(Answer.Data[I].Rows[At][C - 2]) : FCell(Text(TEXT("—"), TEXT("mute"))));
		}
	const FString Shown = Answer.Rows.Num() > MaxAnswer ? FString::Printf(TEXT("%d of %d"), MaxAnswer, Answer.Rows.Num()) : LexToString(Answer.Rows.Num());
	return Card({Text(HasBoth() ? TEXT("Different rows") : TEXT("Rows"), TEXT("h3")), Grow(), Tag(Shown)}, {SimpleGrid(Columns, Lines)});
}
}
