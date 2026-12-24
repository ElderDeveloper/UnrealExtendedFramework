// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLFile.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/App.h"
#include "Misc/EngineVersion.h"
#include "Misc/Guid.h"
#include "Widgets/Images/SImage.h"
#include "Window/ESQLWindowGrid.h"
#include "Window/ESQLWindowStyle.h"

namespace ESQL::Window
{
using namespace File;

namespace
{
	/** What an opened file lacks for a tab. A project made from it has it. */
	struct FNeed { FString Title, Words; };
	const TMap<FString, FNeed>& Needs()
	{
		static const TMap<FString, FNeed> Tabs = {
			{TEXT("bp"), {TEXT("Blueprint"), TEXT("A Blueprint node runs a named query of a project. An opened file has tables and rows, but no named queries.")}},
			{TEXT("net"), {TEXT("Replication"), TEXT("Replication rules belong to the world tables of a project. An opened file has no rules.")}},
			{TEXT("pie"), {TEXT("PIE Inspector"), TEXT("The inspector follows the databases of a running game. An opened file does not belong to a game.")}}};
		return Tabs;
	}

	FString Folder(const TCHAR* Name) { return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ExtendedSQL") / Name); }
	FString Size(int64 Bytes) { return FString::Printf(TEXT("%.2f MiB"), Bytes / 1048576.0); }
	const TCHAR* Filters = TEXT("SQLite files|*.db;*.sqlite;*.sqlite3|All files|*.*");

	FRelation ReadRelation(const FJsonObject& In)
	{
		FRelation Out;
		Out.Name = Str(In, TEXT("name"));
		Out.Sql = Str(In, TEXT("sql"));
		Out.KeyProblem = Str(In, TEXT("key_problem"));
		Out.Alias = Str(In, TEXT("alias"));
		Out.bView = Str(In, TEXT("kind")) == TEXT("view");
		Out.bStrict = Flag(In, TEXT("strict"));
		Out.bWithoutRowid = Flag(In, TEXT("without_rowid"));
		Out.Keys = Strings(In, TEXT("keys"));
		In.TryGetNumberField(TEXT("count"), Out.Count);
		for (const auto& Value : Items(In, TEXT("columns")))
		{
			const auto& Item = *Value->AsObject();
			FColumn& Column = Out.Columns.AddDefaulted_GetRef();
			Column.Name = Str(Item, TEXT("name"));
			Column.Declared = Str(Item, TEXT("declared"));
			Column.Affinity = Str(Item, TEXT("affinity"));
			Column.Type = Str(Item, TEXT("type"));
			Column.Hint = Str(Item, TEXT("hint"));
			Column.Key = Int(Item, TEXT("key"));
			Column.Hidden = Int(Item, TEXT("hidden"));
			Column.bRequired = Flag(Item, TEXT("required"));
			Column.bDefault = Item.TryGetStringField(TEXT("default"), Column.Default);
		}
		for (const auto& Value : Items(In, TEXT("indexes")))
		{
			const auto& Item = *Value->AsObject();
			FIndex& Index = Out.Indexes.AddDefaulted_GetRef();
			Index.Name = Str(Item, TEXT("name"));
			Index.Sql = Str(Item, TEXT("sql"));
			Index.Origin = Str(Item, TEXT("origin"));
			Index.bUnique = Flag(Item, TEXT("unique"));
			Index.bPartial = Flag(Item, TEXT("partial"));
			for (const auto& Part : Items(Item, TEXT("columns")))
				Index.Columns.Add({Str(*Part->AsObject(), TEXT("name")), Str(*Part->AsObject(), TEXT("collation")), Flag(*Part->AsObject(), TEXT("desc"))});
		}
		for (const auto& Value : Items(In, TEXT("links")))
		{
			const auto& Item = *Value->AsObject();
			Out.Links.Add({Str(Item, TEXT("target")), Str(Item, TEXT("from")), Str(Item, TEXT("to")), Str(Item, TEXT("update")), Str(Item, TEXT("delete")), Int(Item, TEXT("id")), Int(Item, TEXT("seq"))});
		}
		for (const auto& Value : Items(In, TEXT("triggers"))) Out.Triggers.Add({Str(*Value->AsObject(), TEXT("name")), Str(*Value->AsObject(), TEXT("sql"))});
		return Out;
	}
}

const FColumn* FRelation::Column(const FString& Id) const
{
	return Columns.FindByPredicate([&Id](const FColumn& Item) { return Item.Name.Equals(Id, ESearchCase::CaseSensitive); });
}

TArray<FString> FRelation::Structured() const
{
	TArray<FString> Result;
	for (const FColumn& Item : Columns) if (Item.Type == TEXT("JSON")) Result.Add(Item.Name);
	return Result;
}

TSharedRef<IGuest> OpenDatabase(FWindow& Window, const FString& Path, TFunction<void(const TSharedRef<IGuest>&, const FString&)> Done)
{
	const auto Guest = MakeShared<FFileGuest>(Window, Path);
	Guest->Open(MoveTemp(Done));
	return Guest;
}

FFileGuest::FFileGuest(FWindow& Window, const FString& InPath)
	: IGuest(Window), Bench(InPath, Folder(TEXT("Files")) / FGuid::NewGuid().ToString()), FilePath(InPath), Title(FPaths::GetCleanFilename(InPath))
{
	// While this file is open nobody takes the session for one that a crash left behind.
	const FString Work = Bench.GetWorkDirectory();
	IFileManager::Get().MakeDirectory(*Work, true);
	Lock.Reset(FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*(Work / TEXT("lock"))));
}

FFileGuest::~FFileGuest()
{
	for (const TCHAR* Slot : {TEXT("db open"), TEXT("db page"), TEXT("db edit"), TEXT("db form"), TEXT("db save")}) W.Drop(Slot);
	if (bEnded) return;
	Lock.Reset();
	FString Error;
	TSharedPtr<FJsonObject> Reply;
	if (!Bench.Run(TEXT("db_close"), MakeShared<FJsonObject>(), Reply, Error)) IFileManager::Get().DeleteDirectory(*Bench.GetWorkDirectory(), false, true);
}

/** The copies of a large file take a moment to delete. The window does not wait for it. */
void FFileGuest::Ended()
{
	bEnded = true;
	Lock.Reset();
	W.Later(TEXT("db close ") + Bench.GetWorkDirectory(), TEXT("db_close"), MakeShared<FJsonObject>(), [](const TSharedPtr<FJsonObject>&, const FString&) {}, 0, false, &Bench);
}

void FFileGuest::Open(FDone Done)
{
	W.Later(TEXT("db open"), TEXT("db_open"), MakeShared<FJsonObject>(), [this, Done](const TSharedPtr<FJsonObject>& Reply, const FString& Error)
	{
		const auto Self = StaticCastSharedRef<IGuest>(AsShared());
		if (!Reply) { Done(Self, Error); return; }
		Read(*Reply);
		Now.Bytes = static_cast<int64>(Reply->GetNumberField(TEXT("size")));
		const auto* First = Relations.FindByPredicate([](const FRelation& Item) { return !Item.bView && Item.Count > 0 && !Item.Structured().IsEmpty(); });
		Done(Self, FString());
		if (W.GetGuest() != Self) return;
		if (Relations.IsEmpty()) { Tab = TEXT("schema"); Redraw(); }
		else Show(First ? First->Name : Relations[0].Name);
	}, 0, false, &Bench);
}

TSharedRef<FJsonObject> FFileGuest::Ask(std::initializer_list<FEntry> Entries) const
{
	const auto Request = Json(Entries);
	Request->SetNumberField(TEXT("version"), Now.Id);
	return Request;
}

void FFileGuest::Send(const FString& Slot, const FString& Action, const TSharedRef<FJsonObject>& Request, FAnswer Answer, TFunction<void(const FString&)> Failed)
{
	W.Later(Slot, Action, Request, [this, Answer = MoveTemp(Answer), Failed = MoveTemp(Failed)](const TSharedPtr<FJsonObject>& Reply, const FString& Error)
	{
		if (Reply) Answer(*Reply);
		else if (Failed) Failed(Error);
		else W.Fail(Error);
	}, 0, false, &Bench);
}

void FFileGuest::Read(const FJsonObject& Catalog)
{
	const TArray<FRelation> Old = MoveTemp(Relations);
	Relations.Reset();
	for (const auto& Value : Items(Catalog, TEXT("relations")))
	{
		FRelation& New = Relations.Add_GetRef(ReadRelation(*Value->AsObject()));
		// What the user or a page found out about a column stays while the table is the same.
		const auto* Before = Old.FindByPredicate([&New](const FRelation& Item) { return Item.Name.Equals(New.Name, ESearchCase::CaseSensitive) && Item.Sql.Equals(New.Sql, ESearchCase::CaseSensitive); });
		if (!Before || Before->Columns.Num() != New.Columns.Num()) continue;
		for (int32 I = 0; I < New.Columns.Num(); ++I)
			if (New.Columns[I].Hint.IsEmpty() && !Before->Columns[I].Hint.IsEmpty()) { New.Columns[I].Hint = Before->Columns[I].Hint; New.Columns[I].Type = Before->Columns[I].Type; }
	}
	Targets.Reset();
	for (const auto& Value : Items(Catalog, TEXT("targets"))) if (const auto& Pair = Value->AsArray(); Pair.Num() == 2) Targets.Emplace(Pair[0]->AsString(), Pair[1]->AsString());
	Broken.Reset();
	if (const auto Views = Member(Catalog, TEXT("broken"))) for (const auto& View : Views->Values) Broken.Add(FString(View.Key) + TEXT(" · ") + View.Value->AsString());
	Skipped = Int(Catalog, TEXT("skipped"));
	UserVersion = Int(Catalog, TEXT("revision"));
	Application = Int(Catalog, TEXT("application"));
	Encoding = Str(Catalog, TEXT("encoding"));
	SQLite = Str(Catalog, TEXT("sqlite"));
}

const FRelation* FFileGuest::Relation(const FString& Name) const
{
	return Relations.FindByPredicate([&Name](const FRelation& Item) { return Item.Name.Equals(Name, ESearchCase::CaseSensitive); });
}

const FRelation& FFileGuest::Table() const
{
	static const FRelation None;
	const auto* Found = Relation(Now.View.Table);
	return Found ? *Found : None;
}

void FFileGuest::Redraw() { if (W.GetGuest().Get() == this) W.Redraw(); }

void FFileGuest::Show(const FString& Name)
{
	Now.View = FView();
	Now.View.Table = Name;
	Mode = TEXT("columns");
	if (IsQuery()) QueryPage().Act(TEXT("visualFor"), Name, {}); // A new query of this table.
	LoadPage();
}

void FFileGuest::LoadPage(const TSharedPtr<FJsonObject>& Focus)
{
	bReady = false;
	PageError.Reset();
	Rows.Reset();
	Redraw();
	const FView& View = Now.View;
	const auto Request = Ask({{TEXT("table"), View.Table}, {TEXT("limit"), PageSize}, {TEXT("search"), View.Search}, {TEXT("sort"), View.Sort},
		{TEXT("ascending"), View.bAscending}, {TEXT("json"), Table().Structured()}});
	Request->SetNumberField(TEXT("offset"), static_cast<double>(View.Offset));
	if (Focus) Request->SetObjectField(TEXT("focus"), Focus);
	Send(TEXT("db page"), TEXT("db_page"), Request, [this](const FJsonObject& Page) { TakePage(Page); }, [this](const FString& Error)
	{
		PageError = Error;
		Redraw();
	});
}

void FFileGuest::TakePage(const FJsonObject& Page)
{
	Rows.Reset();
	for (const auto& Value : Items(Page, TEXT("rows")))
	{
		const auto& Item = *Value->AsObject();
		FRow& Row = Rows.AddDefaulted_GetRef();
		for (const auto& Cell : Items(Item, TEXT("values"))) Row.Values.Add(Cell->IsNull() ? TOptional<FString>() : Cell->AsString());
		Row.Types = Strings(Item, TEXT("types"));
		for (const auto& Place : Items(Item, TEXT("omitted"))) Row.Omitted.Add(static_cast<int32>(Place->AsNumber()));
		if (const auto Trees = Member(Item, TEXT("json"))) for (const auto& Tree : Trees->Values) Row.Trees.Add(FCString::Atoi(*FString(Tree.Key)), Tree.Value->AsString());
		Row.Identity = Member(Item, TEXT("identity"));
	}
	Page.TryGetNumberField(TEXT("count"), Count);
	Page.TryGetNumberField(TEXT("start"), Now.View.Offset);
	const int32 Found = Int(Page, TEXT("selected"));
	Now.View.Selected = Found >= 0 ? Found : FMath::Clamp(Now.View.Selected, 0, FMath::Max(0, Rows.Num() - 1));
	if (auto* Shown = Relations.FindByPredicate([this](const FRelation& Item) { return Item.Name.Equals(Now.View.Table, ESearchCase::CaseSensitive); }))
	{
		const auto Structured = Member(Page, TEXT("structured"));
		for (FColumn& Column : Shown->Columns)
		{
			const auto Stats = Structured ? Member(*Structured, *Column.Name) : nullptr;
			Column.Containers = Stats ? Int(*Stats, TEXT("containers")) : 0;
			Column.Blank = Stats ? Int(*Stats, TEXT("blank")) : 0;
			Column.Broken = Stats ? Int(*Stats, TEXT("broken")) : 0;
			if (Column.Hint.IsEmpty() && Column.Containers) { Column.Type = TEXT("JSON"); Column.Hint = TEXT("Object or array in loaded rows"); }
		}
	}
	bReady = true;
	Redraw();
	if (Found >= 0) W.ShowGridRow(TEXT("#fileGrid"), Now.View.Selected);
}

void FFileGuest::Edit(const FString& Label, const TSharedRef<FJsonObject>& Request, const FString& Next)
{
	Request->SetNumberField(TEXT("version"), Now.Id);
	Request->SetNumberField(TEXT("to"), LastId + 1);
	// The history ends at 20 steps, or earlier when the versions of a large file fill the disk. The last step always stays.
	constexpr int64 Budget = 1024ll * 1024 * 1024;
	int64 Used = Now.Bytes;
	int32 Kept = 0;
	while (Kept < FMath::Min(Back.Num(), 19) && (Used += Back[Back.Num() - 1 - Kept].Bytes) <= Budget) ++Kept;
	FCells Keep;
	for (int32 I = Back.Num() - Kept; I < Back.Num(); ++I) Keep.Add(MakeShared<FJsonValueNumber>(Back[I].Id));
	Request->SetArrayField(TEXT("keep"), Keep);
	W.Wait(TEXT("Applying changes and checking SQLite integrity…"));
	Send(TEXT("db edit"), TEXT("db_edit"), Request, [this, Label, Next, Kept](const FJsonObject& Reply)
	{
		W.Wait({});
		Back.RemoveAt(0, Back.Num() - Kept);
		Back.Add(Now);
		Forward.Reset();
		FVersion Version = Now;
		Version.Id = ++LastId;
		Version.Label = Label;
		Version.Bytes = static_cast<int64>(Reply.GetNumberField(TEXT("size")));
		if (!Next.IsEmpty() && Next != Now.View.Table) { Version.View = FView(); Version.View.Table = Next; }
		Install(Reply, Version, Member(Reply, TEXT("focus")), Label + TEXT(" · working copy updated"));
	}, [this](const FString& Error)
	{
		++LastId; // The tool may have begun to write it.
		W.Wait({});
		W.Fail(Error);
	});
}

void FFileGuest::Restore(bool bRedo)
{
	auto& From = bRedo ? Forward : Back;
	if (From.IsEmpty()) return;
	const FVersion Entry = From.Last();
	W.Wait(TEXT("Restoring working copy…"));
	const auto Request = Json({});
	Request->SetNumberField(TEXT("version"), Entry.Id);
	Send(TEXT("db edit"), TEXT("db_catalog"), Request, [this, bRedo, Entry](const FJsonObject& Reply)
	{
		W.Wait({});
		const FString Undone = Now.Label;
		(bRedo ? Back : Forward).Add(Now);
		(bRedo ? Forward : Back).Pop();
		Install(Reply, Entry, nullptr, bRedo ? TEXT("Redid ") + Entry.Label : TEXT("Undid ") + Undone);
	}, [this](const FString& Error) { W.Wait({}); W.Fail(Error); });
}

void FFileGuest::Install(const FJsonObject& Catalog, const FVersion& Version, const TSharedPtr<FJsonObject>& Focus, const FString& Message)
{
	const FString OldTable = Now.View.Table, OldSql = Table().Sql;
	Now = Version;
	Read(Catalog);
	W.CloseModal();
	Form.Reset();
	Schema.Reset();
	FView& View = Now.View;
	if (Relations.IsEmpty())
	{
		View = FView();
		Rows.Reset();
		Tab = TEXT("schema");
		bReady = true;
		Redraw();
		W.Tell(Message);
		return;
	}
	if (!Relation(View.Table)) { View = FView(); View.Table = Relations[0].Name; }
	if (View.Table != OldTable || Table().Sql != OldSql) { Filter.Reset(); KindFilter = TEXT("all"); }
	Mode = TEXT("columns");
	View.Field = FMath::Clamp(View.Field, 0, FMath::Max(0, Table().Columns.Num() - 1));
	if (!Table().Column(View.Sort)) View.Sort.Reset();
	if (Focus) View.Search.Reset();
	RefreshQueries();
	LoadPage(Focus);
	W.Tell(Message);
}

void FFileGuest::Save(const FString& Target, TFunction<void()> Then)
{
	const bool bCopy = !Target.IsEmpty();
	const auto Request = Ask({{TEXT("backups"), Folder(TEXT("Backups"))}});
	if (bCopy) Request->SetStringField(TEXT("path"), Target);
	W.Wait(bCopy ? TEXT("Saving a copy…") : TEXT("Saving…"));
	Send(TEXT("db save"), TEXT("db_save"), Request, [this, bCopy, Then](const FJsonObject& Reply)
	{
		W.Wait({});
		(bCopy ? Copied : Saved) = Now.Id;
		if (!bCopy) Backup = Str(Reply, TEXT("backup"));
		W.CloseModal();
		Redraw();
		const FString Name = FPaths::GetCleanFilename(Str(Reply, TEXT("path")));
		W.Tell(bCopy ? TEXT("Saved a copy as ") + Name + TEXT(".") : TEXT("Saved ") + Name + TEXT(". The file as it was is in Saved/ExtendedSQL/Backups."));
		if (Then) Then();
	}, [this](const FString& Error) { W.Wait({}); W.Fail(Error); });
}

// ---- Commands ----

bool FFileGuest::Act(const FString& Name, const FString& Id, const FString& Sub)
{
	const int32 Place = FCString::Atoi(*Id);
	if (Name.StartsWith(TEXT("dbSchema")) || Name.StartsWith(TEXT("dbColumn"))) return ActOnSchema(Name, Id);
	if (Name.StartsWith(TEXT("dbRow"))) return ActOnRow(Name, Id, Sub);
	if (Name.StartsWith(TEXT("dbCellJ")))
	{
		if (!CellTree || !CellTree->Lines.IsValidIndex(Place)) return true;
		if (Name == TEXT("dbCellJSelect")) CellTree->Path = CellTree->Place(Id);
		else CellTree->Toggle(CellTree->Place(Id));
		W.RedrawPart(TEXT("cell tree"));
		return true;
	}
	if (Name == TEXT("dbSave") || Name == TEXT("save"))
	{
		if (IsDirty() || Now.Id != Saved) Save({});
		else W.Tell(TEXT("There are no unsaved changes."));
	}
	else if (Name == TEXT("dbSaveAs")) ShowSaveAs();
	else if (Name == TEXT("dbDownload") || Name == TEXT("fileDownload"))
	{
		const bool bRaw = Name == TEXT("fileDownload");
		FString Target, Wanted = bRaw ? FPaths::GetBaseFilename(Title) + TEXT("-copy.db") : W.Value(TEXT("#dbOutputName")).TrimStartAndEnd();
		if (Wanted.IsEmpty() || Wanted != FPaths::MakeValidFileName(Wanted)) { W.Fail(TEXT("Choose a valid filename without a folder path.")); return true; }
		if (!W.Outside.SaveFile(TEXT("Save database as"), FPaths::GetPath(FilePath), Wanted, Filters, Target)) return true;
		if (FPaths::IsSamePath(Target, FilePath)) { W.Fail(TEXT("Give the new file a different name from the opened database.")); return true; }
		if (!bRaw) { Save(Target); return true; }
		Send(TEXT("db save"), TEXT("db_original"), Ask({{TEXT("path"), Target}}), [this](const FJsonObject& Reply) { W.Tell(TEXT("Saved ") + FPaths::GetCleanFilename(Str(Reply, TEXT("path"))) + TEXT(".")); });
	}
	else if (Name == TEXT("dbUndo") || Name == TEXT("undo")) Restore(false);
	else if (Name == TEXT("dbRedo") || Name == TEXT("redo")) Restore(true);
	else if (Name == TEXT("dbSQL")) ShowSql();
	else if (Name == TEXT("dbRunSQL")) Edit(TEXT("SQL batch"), Json({{TEXT("sql"), W.Value(TEXT("#dbWriteSQL"))}}));
	else if (Name == TEXT("endFile")) ShowClose();
	else if (Name == TEXT("closeFile"))
	{
		auto& Window = W;
		const FString Words = TEXT("Returned to ") + (W.Project.Title.IsEmpty() ? FString(TEXT("the start page")) : W.Project.Title + TEXT(".db")) + (Saved ? TEXT(".") : TEXT(". The opened file was not changed."));
		Window.Host(nullptr); // From here on this object may be gone.
		Window.Tell(Words);
	}
	else if (Name == TEXT("fileInfo")) ShowInfo();
	else if (Name == TEXT("fileCheck")) ShowCheck();
	else if (Name == TEXT("fileFolder")) W.Outside.Explore(FPaths::GetPath(Id == TEXT("backup") ? Backup : FilePath));
	else if (Name == TEXT("newProject"))
	{
		W.CloseModal();
		W.Remember(TEXT("new database"), Bench.GetWorkDirectory() / FString::Printf(TEXT("%d.db"), Now.Id), false);
		W.Remember(TEXT("new database name"), Title, false);
		W.ShowNewProject();
	}
	else if (Name == TEXT("tab"))
	{
		W.CloseModal();
		if (Relations.IsEmpty()) return true;
		Tab = Id;
		W.CloseSides();
		Redraw();
	}
	else if (Name == TEXT("fileTable")) { W.CloseModal(); W.CloseSides(); if (Relations.IsValidIndex(Place)) Show(Relations[Place].Name); }
	else if (Name == TEXT("fileMode")) { Mode = Id; Redraw(); }
	else if (Name == TEXT("fileColumn"))
	{
		W.CloseModal();
		Now.View.Field = Place;
		Mode = TEXT("columns");
		Tab = TEXT("schema");
		Redraw();
		if (Style::Below(745)) W.ShowSide(TEXT("right"), true);
	}
	else if (IsSchema() && (Name == TEXT("row") || Name == TEXT("openRow"))) return Act(TEXT("fileColumn"), Id, {});
	else if (Name == TEXT("filePick") || (Tab == TEXT("data") && Name == TEXT("row")) || Name == TEXT("fileCell"))
	{
		if (!Rows.IsValidIndex(Place)) return true;
		const int32 Column = FCString::Atoi(*Sub);
		Now.View.Selected = Place; // The grid asks for it when it paints. A redraw would take the keyboard from it.
		W.RedrawPart(TEXT("tools"));
		W.RedrawPart(TEXT("details"));
		if (Name == TEXT("fileCell")) ShowCell(Place, Column);
		else if (Style::Below(745)) W.ShowSide(TEXT("right"), true);
	}
	else if (Tab == TEXT("data") && Name == TEXT("openRow"))
	{
		if (!Rows.IsValidIndex(Place)) return true;
		Now.View.Selected = Place;
		if (CanEdit()) return ActOnRow(TEXT("dbRowEdit"), Sub, {});
	}
	else if (Name == TEXT("fileFind") || Name == TEXT("fileClear"))
	{
		Now.View.Search = Name == TEXT("fileFind") ? W.Value(TEXT("#fileSearch")) : FString();
		Now.View.Offset = 0;
		LoadPage();
	}
	else if (Name == TEXT("fileSort"))
	{
		if (!Table().Columns.IsValidIndex(Place)) return true;
		const FString& Column = Table().Columns[Place].Name;
		Now.View.bAscending = Now.View.Sort != Column || !Now.View.bAscending;
		Now.View.Sort = Column;
		Now.View.Offset = 0;
		LoadPage();
	}
	else if (Name == TEXT("filePrev") || Name == TEXT("fileNext"))
	{
		Now.View.Offset = FMath::Max<int64>(0, Now.View.Offset + (Name == TEXT("fileNext") ? PageSize : -PageSize));
		LoadPage();
	}
	else if (Name == TEXT("retryFile"))
	{
		PageSize = 10;
		Now.View.Search.Reset();
		Now.View.Offset = 0;
		LoadPage();
	}
	else if (Name == TEXT("fileHint"))
	{
		if (auto* Shown = Relations.FindByPredicate([this](const FRelation& Item) { return Item.Name == Now.View.Table; }); Shown && Shown->Columns.IsValidIndex(Place))
		{
			Shown->Scanned = -1;
			Shown->Columns[Place].Type = TEXT("JSON");
			Shown->Columns[Place].Hint = TEXT("Session type hint");
			LoadPage();
			W.Tell(TEXT("Type hint set for this session."));
		}
	}
	else if (Name == TEXT("scanPaths"))
	{
		const FString Of = Now.View.Table;
		W.Modal(TEXT("Scan ") + Of, {P(TEXT("Looking for nested fields across the entire relation, including rows outside the current filter.")), Btn(TEXT("dismiss"), TEXT("Cancel"))});
		Send(TEXT("db form"), TEXT("db_scan"), Ask({{TEXT("table"), Of}, {TEXT("json"), Table().Structured()}}), [this, Of](const FJsonObject& Reply)
		{
			auto* Shown = Relations.FindByPredicate([&Of](const FRelation& Item) { return Item.Name.Equals(Of, ESearchCase::CaseSensitive); });
			if (!Shown || !W.HasModal()) return;
			Shown->Scanned = Int(Reply, TEXT("checked"));
			Shown->Paths = Items(Reply, TEXT("keys")).Num();
			const TArray<FString> Found = Strings(Reply, TEXT("inferred"));
			for (FColumn& Column : Shown->Columns)
				if (Column.Hint.IsEmpty() && Found.Contains(Column.Name)) { Column.Type = TEXT("JSON"); Column.Hint = TEXT("Object or array found by full scan"); }
			W.CloseModal();
			LoadPage();
			W.Tell(FString::Printf(TEXT("Scanned %lld rows. %d distinct typed paths. %d values skipped."), Shown->Scanned, Shown->Paths, Int(Reply, TEXT("invalid"))));
		});
	}
	else return IsQuery() && QueryPage().Act(Name, Id, Sub);
	return true;
}

void FFileGuest::OnInput(const FString& Id, const FString& Value)
{
	if (Id == TEXT("#treeFind")) { Filter = Value; W.RedrawPart(TEXT("file objects")); }
	else if (Form) RowInput(Id, Value, false);
	else if (Schema) SchemaInput(Id, Value, false);
	else if (IsQuery()) QueryPage().OnInput(Id, Value);
}

void FFileGuest::OnChange(const FString& Id, const FString& Value)
{
	if (Id == TEXT("bind:fileKind")) { KindFilter = Value; W.RedrawPart(TEXT("file objects")); }
	else if (Id == TEXT("bind:fileSize")) { PageSize = FCString::Atoi(*Value); Now.View.Offset = 0; LoadPage(); }
	else if (Id == TEXT("bind:fileField")) W.Dispatch(TEXT("fileColumn:") + Value);
	else if (Form && RowInput(Id, Value, true)) return;
	else if (Schema) SchemaInput(Id, Value, true);
	else if (IsQuery()) QueryPage().OnChange(Id, Value);
}

bool FFileGuest::OnKey(const FKeyEvent& Event, const FString& Id)
{
	const FKey Key = Event.GetKey();
	const bool bCtrl = Event.IsControlDown() || Event.IsCommandDown();
	if (Key == EKeys::Enter && !bCtrl)
	{
		if (Id == TEXT("#dbOutputName")) { W.Dispatch(TEXT("dbDownload")); return true; }
		if (Id == TEXT("#fileSearch")) { W.Dispatch(TEXT("fileFind")); return true; }
		if (Id == TEXT("#dbLookup")) { W.Dispatch(TEXT("dbRowFind")); return true; }
	}
	if (IsQuery() && QueryPage().OnKey(Event, Id)) return true;
	if (W.HasModal()) return false;
	const bool bEditing = Id == TEXT("#fileSearch") || Id == TEXT("#treeFind");
	if (bCtrl && Key == EKeys::F && Tab == TEXT("data")) { W.Focus(TEXT("#fileSearch")); return true; }
	if (!bEditing && Tab == TEXT("data") && Key == EKeys::Delete && Id == TEXT("#fileGrid") && CanEdit()) { W.Dispatch(TEXT("dbRowDelete")); return true; }
	return false;
}

bool FFileGuest::CanLeave(const FString& Command)
{
	if (!IsDirty()) return true;
	ShowClose();
	return false;
}

bool FFileGuest::CanDismiss()
{
	Form.Reset();
	Schema.Reset();
	CellTree.Reset();
	return !IsQuery() || QueryPage().CanDismiss();
}

/** The settings under the list of columns follow the row with the keyboard. */
void FFileGuest::OnFocus(const FString& Id)
{
	if (Schema && Id.StartsWith(TEXT("db-col:"))) SchemaInput(Id, W.Value(Id), false);
	else if (IsQuery()) QueryPage().OnFocus(Id);
}

// ---- Dialogs ----

void FFileGuest::ShowSaveAs()
{
	FInput Look;
	Look.MaxLength = 200;
	W.Modal(TEXT("Save database as"), {P(TEXT("Save the current working copy as a new standalone SQLite database. The opened file stays unchanged.")),
		Field(TEXT("New filename"), Input(TEXT("#dbOutputName"), FPaths::GetBaseFilename(Title) + TEXT("-edited.db"), Look)),
		Notice(Now.Label + TEXT(" · ") + Size(Now.Bytes)),
		ModalBtns(TEXT("dbDownload"), TEXT("Save .db"))});
}

void FFileGuest::ShowClose()
{
	const FString Home = W.Project.Title.IsEmpty() ? FString(TEXT("the start page")) : W.Project.Title + TEXT(".db");
	W.Modal(TEXT("Close working copy?"), {IsDirty() ? Notice(TEXT("This copy has unsaved database changes. Closing will discard them."), TEXT("warn")) : None(),
		P(TEXT("Return to ") + Home + TEXT(".")),
		Row({Btn(TEXT("dismiss"), TEXT("Cancel")), Grow(), Btn(TEXT("closeFile"), IsDirty() ? TEXT("Discard changes") : TEXT("Close copy"), {}, TEXT("")),
			Btn(TEXT("dbSaveAs"), TEXT("Save as .db"), TEXT("save"), TEXT("primary"))})});
}

void FFileGuest::ShowInfo()
{
	int64 Total = 0;
	int32 Tables = 0, Columns = 0;
	for (const FRelation& Item : Relations)
	{
		Tables += !Item.bView;
		Total += FMath::Max<int64>(0, Item.Count);
		Columns += Item.Columns.Num();
	}
	TArray<TArray<FCell>> Lines = {{TEXT("Tables"), LexToString(Tables)}, {TEXT("Views"), LexToString(Relations.Num() - Tables)}, {TEXT("Table rows"), LexToString(Total)},
			{TEXT("Columns"), LexToString(Columns)}, {TEXT("Skipped virtual or shadow relations"), LexToString(Skipped)}};
	if (!Broken.IsEmpty()) Lines.Add({TEXT("Views that cannot be read"), FString::Join(Broken, TEXT("\n"))});
	Lines.Append({{TEXT("Encoding"), Encoding}, {TEXT("User version"), LexToString(UserVersion)}, {TEXT("Application ID"), LexToString(Application)}, {TEXT("Last change"), Now.Label}});
	W.Modal(Title, {Notice(TEXT("Edits stay in a private SQLite copy. Type hints last until you close the file.")), P(ShortPath(FilePath), TEXT("mute small")), SimpleGrid({TEXT("Database"), TEXT("Value")}, Lines),
		Row({Btn(TEXT("dbSaveAs"), TEXT("Save as .db"), TEXT("save"), TEXT("primary")), Btn(TEXT("fileDownload"), TEXT("Download original bytes"), TEXT("download")), Btn(TEXT("fileCheck"), TEXT("Check"), TEXT("valid"))}),
		Backup.IsEmpty() ? None() : Btn(TEXT("fileFolder:backup"), TEXT("Show the backup"), TEXT("history"), TEXT("navline"), Backup),
		Btn(TEXT("newProject"), TEXT("Create a project from this file…"), TEXT("db"), TEXT("")), Btn(TEXT("openFile"), TEXT("Open another file"), TEXT("file"), TEXT("")),
		Btn(TEXT("endFile"), TEXT("Return to editor"), TEXT("left"), TEXT(""))});
}

void FFileGuest::ShowSql()
{
	const FString Typed = W.Value(TEXT("#sqlText")); // What stands in the query page is where the user was.
	FInput Look;
	Look.Class = TEXT("sql");
	Look.Label = TEXT("Database edit SQL");
	Look.Hint = TEXT("ALTER TABLE …");
	W.Modal(TEXT("Edit working copy with SQL"), {Notice(TEXT("This runs write statements on your private copy. Review the affected rows, triggers and foreign-key actions. You can undo the entire batch."), TEXT("warn")),
		TextArea(TEXT("#dbWriteSQL"), Typed, 9, Look),
		P(TEXT("Use CREATE, ALTER, DROP, INSERT, UPDATE or DELETE. Up to 100 statements run together. The editor manages the transaction and checks the result. Use Queries for read-only SQL."), TEXT("small mute")),
		ModalBtns(TEXT("dbRunSQL"), TEXT("Apply to copy"))}, TEXT("wide"));
}

void FFileGuest::ShowCheck()
{
	W.Modal(TEXT("Checking database"), {Notice(TEXT("Running SQLite quick_check and foreign_key_check…"))});
	Send(TEXT("db form"), TEXT("db_check"), Ask({}), [this](const FJsonObject& Reply)
	{
		if (!W.HasModal()) return;
		const auto& Issues = Items(Reply, TEXT("issues"));
		FItems Body = {SimpleGrid({TEXT("Check"), TEXT("Result")}, {{TEXT("Quick check"), FString::Join(Strings(Reply, TEXT("checks")), TEXT("\n"))},
			{TEXT("Foreign key violations"), Issues.Num() > 10 ? FString(TEXT("10+")) : LexToString(Issues.Num())}})};
		TArray<TArray<FCell>> Lines;
		for (int32 I = 0; I < FMath::Min(10, Issues.Num()); ++I)
			for (TArray<FCell>& Line = Lines.AddDefaulted_GetRef(); const auto& Value : Issues[I]->AsArray()) Line.Add(Value->IsNull() ? FCell::Null() : FCell(Value->AsString()));
		if (!Lines.IsEmpty()) Body.Add(SimpleGrid({TEXT("Table"), TEXT("Row ID"), TEXT("Parent"), TEXT("FK")}, Lines));
		Body.Add(Btn(TEXT("dismiss"), TEXT("Done"), {}, TEXT("")));
		W.Modal(TEXT("SQLite checks"), Body);
	});
}

// ---- The frame ----

FWidget FFileGuest::Part(const FString& Name)
{
	if (Name == TEXT("explorer")) return Explorer();
	if (Name == TEXT("toolbar")) return Toolbar();
	const FString Home = W.Project.Title.IsEmpty() ? FString(TEXT("the start page")) : W.Project.Title + TEXT(".db");
	if (Name == TEXT("title"))
	{
		const auto Version = FEngineVersion::Current();
		return W.TitleBar({Btn(TEXT("openFile"), Style::Below(480) ? FString() : FString(TEXT("Open database")), TEXT("file"), TEXT("clear"), TEXT("Open database")), Grow(),
			Style::Below(945) ? None() : Text(FString::Printf(TEXT("UE %d.%d  /  %s"), Version.GetMajor(), Version.GetMinor(), *FString(FApp::GetProjectName()).ToUpper()), TEXT("mute tiny")), Sep(),
			Btn(TEXT("endFile"), TEXT("Return to ") + Home, TEXT("left"))}, Ic(TEXT("db"), TEXT("blue"), 24));
	}
	if (Name == TEXT("tabs")) return W.TabBar(Relations.IsEmpty() ? TArray<FString>{TEXT("data"), TEXT("schema")} : TArray<FString>{TEXT("data"), TEXT("schema"), TEXT("query"), TEXT("bp"), TEXT("net"), TEXT("pie")}, Tab);
	return W.StatusLine({Row({Dot(TEXT("green")), Text(TEXT("SQLite ") + SQLite, TEXT("small"))}), Sep(),
		Clip(Small(FString(TEXT("Private copy · ")) + (IsDirty() ? TEXT("Save to keep changes") : *Now.Label)))}, Now.View.Table);
}

FWidget FFileGuest::Toolbar()
{
	const bool bDirty = IsDirty();
	const FWidget State = Tag(bDirty ? TEXT("Unsaved changes") : Now.Id ? TEXT("Saved") : TEXT("Working copy"), bDirty ? TEXT("warn") : TEXT("info"));
	FItems Items;
	if (Style::Below(945)) Items.Add(Btn(TEXT("left"), {}, TEXT("panel"), TEXT("clear"), TEXT("Database explorer")));
	Items.Append({BtnOf(TEXT("fileInfo"), {Clip(Text(Title, TEXT("bold"))), Ic(TEXT("down"))}, TEXT("db"), TEXT("where"), TEXT("File details")), Style::Below(740) ? None() : State,
		Btn(TEXT("dbSave"), TEXT("Save"), TEXT("save"), TEXT("primary"), TEXT("Replace the opened file, with a backup (Ctrl+S)"), Now.Id == Saved),
		Btn(TEXT("dbSaveAs"), TEXT("Save as .db"), TEXT("download"), TEXT("clear"), TEXT("Save working copy as a new .db")), Sep(),
		Btn(TEXT("dbUndo"), {}, TEXT("undo"), TEXT("clear"), Back.IsEmpty() ? FString(TEXT("Undo")) : TEXT("Undo ") + Now.Label, Back.IsEmpty()),
		Btn(TEXT("dbRedo"), {}, TEXT("redo"), TEXT("clear"), Forward.IsEmpty() ? FString(TEXT("Redo")) : TEXT("Redo ") + Forward.Last().Label, Forward.IsEmpty()),
		Btn(TEXT("dbSQL"), TEXT("Edit SQL"), TEXT("code")), Style::Below(740) ? None() : Btn(TEXT("fileCheck"), TEXT("Check"), TEXT("valid")), Grow(),
		Style::Below(945) ? None() : Text(FString::Printf(TEXT("%d relations · %s"), Relations.Num(), *Size(Now.Bytes)), TEXT("mute small")), Btn(TEXT("endFile"), TEXT("Close"), TEXT("close"))});
	if (Style::Below(745)) Items.Add(Btn(TEXT("right"), {}, TEXT("details"), TEXT("clear"), TEXT("Show details")));
	return W.ToolBar(Items);
}

FWidget FFileGuest::Explorer()
{
	static const TArray<FOption> Kinds = {{TEXT("all"), TEXT("All relations")}, {TEXT("table"), TEXT("Tables")}, {TEXT("view"), TEXT("Views")}, {TEXT("json"), TEXT("With JSON fields")},
		{TEXT("key"), TEXT("Composite keys")}, {TEXT("empty"), TEXT("Empty tables")}};
	FInput KindLook;
	KindLook.Label = TEXT("Kind of relation");
	return W.ExplorerPanel(Window::Find(TEXT("#treeFind"), TEXT("Find table or column"), Filter), Btn(TEXT("dbSchemaNew"), TEXT("New table"), TEXT("plus"), TEXT("")),
		Col({Pad(FMargin(10, 0, 10, 5), Select(TEXT("bind:fileKind"), Kinds, KindFilter, KindLook)), Grow(W.Live(TEXT("file objects"), [this] { return Objects(); }))}, 0),
		{Bar({Small(TEXT("User version")), Text(LexToString(UserVersion), TEXT("small bold"))}), Pad(FMargin(0, 8, 0, 0), Btn(TEXT("fileInfo"), TEXT("Database details"), TEXT("db")))});
}

FWidget FFileGuest::Objects()
{
	const auto Shown = MakeShared<TArray<int32>>();
	for (int32 I = 0; I < Relations.Num(); ++I)
	{
		const FRelation& Item = Relations[I];
		const bool bKind = KindFilter == TEXT("all") || (KindFilter == TEXT("table") && !Item.bView) || (KindFilter == TEXT("view") && Item.bView) || (KindFilter == TEXT("json") && !Item.Structured().IsEmpty()) ||
			(KindFilter == TEXT("key") && Item.Keys.Num() > 1) || (KindFilter == TEXT("empty") && Item.Count == 0);
		if (bKind && (Item.Name.Contains(Filter) || Item.Columns.ContainsByPredicate([this](const FColumn& Column) { return Column.Name.Contains(Filter); }))) Shown->Add(I);
	}
	if (Shown->IsEmpty()) return Blank(TEXT("No matches"));
	return List(TEXT("file objects"), Shown->Num(), [this, Shown](int32 Index) -> FWidget
	{
		if (!Relations.IsValidIndex((*Shown)[Index])) return None();
		const FRelation& Item = Relations[(*Shown)[Index]];
		const auto* Match = Filter.IsEmpty() ? nullptr : Item.Columns.FindByPredicate([this](const FColumn& Column) { return Column.Name.Contains(Filter); });
		const bool bChosen = Item.Name == Now.View.Table;
		const FWidget Button = BtnOf(FString::Printf(TEXT("fileTable:%d"), (*Shown)[Index]), {Ic(Item.bView ? TEXT("eye") : TEXT("table"), TEXT("blue")), Clip(Text(Item.Name)), Grow(),
			Text(Item.bView ? FString(TEXT("view")) : Item.Rows(), TEXT("tiny mono mute"))}, {}, bChosen ? TEXT("clear chosen plain") : TEXT("clear plain"), Match ? Item.Name + TEXT(" · ") + Match->Name : Item.Name);
		const FWidget Line = Row({Grow(Button)}, 1);
		Place(Line, TEXT("tree"));
		return Pad(FMargin(7, Index ? 0 : 4, 7, Index == Shown->Num() - 1 ? 15 : 0), Line);
	});
}

// ---- The work area ----

FItems FFileGuest::Tools()
{
	if (Relations.IsEmpty()) return {};
	if (IsQuery()) return QueryPage().Tools();
	return IsSchema() ? SchemaTools() : Tab == TEXT("data") && bReady ? DataTools() : FItems();
}

FWidget FFileGuest::Body()
{
	if (Relations.IsEmpty())
		return Page(TEXT("empty file"), {Text(Title, TEXT("h2")), P(TEXT("There are no ordinary tables or views in this database."), TEXT("mute")),
			Row({Btn(TEXT("dbSchemaNew"), TEXT("Create first table"), TEXT("plus"), TEXT("primary")), Btn(TEXT("dbSQL"), TEXT("Edit SQL"), TEXT("code"), TEXT(""))})});
	if (IsSchema()) return SchemaBody();
	if (IsQuery()) return QueryPage().Body();
	if (const FNeed* Need = Needs().Find(Tab))
		return Page(TEXT("file ") + Tab, {Text(Need->Title, TEXT("h2")), P(Need->Words, TEXT("mute")), Row({Btn(TEXT("newProject"), TEXT("Create a project from this file…"), TEXT("db"), TEXT("primary"))})});
	if (!PageError.IsEmpty())
		return Blank({}, {P(PageError, TEXT("red")), Btn(TEXT("retryFile"), TEXT("Retry with 10 rows"), TEXT("history"), TEXT("")), Btn(TEXT("tab:schema"), TEXT("View schema"), TEXT("schema"), TEXT(""))});
	return bReady ? DataBody() : Blank(TEXT("Reading ") + Now.View.Table + TEXT("…"));
}

FItems FFileGuest::Foot()
{
	if (Relations.IsEmpty()) return {};
	if (IsQuery()) return QueryPage().Foot();
	return IsSchema() ? SchemaFoot() : Tab == TEXT("data") && bReady ? Pages() : FItems();
}

FPanel FFileGuest::Details()
{
	if (Relations.IsEmpty())
		return {TEXT("Database"), {Section(TEXT("Working copy"), {Field(TEXT("User version"), Text(LexToString(UserVersion))), Field(TEXT("Encoding"), Text(Encoding)), Field(TEXT("Skipped relations"), Text(LexToString(Skipped)))})}};
	if (IsSchema()) return ColumnDetails();
	if (IsQuery()) return QueryPage().Details();
	return Tab == TEXT("data") && bReady ? RowDetails() : FPanel{TEXT("Details")};
}

FString FFileGuest::RowName(const FRow& Row) const
{
	TArray<FString> Parts;
	for (const FString& Key : Table().Keys)
	{
		const int32 Place = Table().Columns.IndexOfByPredicate([&Key](const FColumn& Item) { return Item.Name.Equals(Key, ESearchCase::CaseSensitive); });
		if (Row.Values.IsValidIndex(Place)) Parts.Add(Row.Values[Place].Get(TEXT("null")));
	}
	return Parts.IsEmpty() ? FString::Printf(TEXT("Row %lld"), Now.View.Offset + Now.View.Selected + 1) : FString::Join(Parts, TEXT(" / "));
}
}
