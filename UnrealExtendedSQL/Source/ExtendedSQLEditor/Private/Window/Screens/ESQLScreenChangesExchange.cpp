// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/Screens/ESQLScreenChanges.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/DataTable.h"
#include "ESQLDataTable.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

/** Databases, SQL and tables out of the project, and rows into the draft. */
namespace ESQL::Window
{
void FChangesScreen::ShowExport(const FString& Table)
{
	if (W.Project.Table(Table)) ExportTable = Table;
	else if (!W.Project.Table(ExportTable)) ExportTable = W.Project.Table(W.Table) ? W.Table : W.Project.Tables.IsEmpty() ? FString() : W.Project.Tables[0].Name;
	const FString Id = W.Project.Profile;
	TArray<FOption> Tables;
	for (const FTableInfo& Item : W.Project.Tables) Tables.Add({Item.Name});
	const bool bBuilt = !W.Project.Build.IsEmpty();
	W.Modal(TEXT("Export ") + W.Project.Title + TEXT(".db"), {P(TEXT("SQLite and SQL exports include every server-side value, including fields hidden from recipients."), TEXT("mute")),
		Btn(TEXT("exportDb:draft"), TEXT("Current draft · ") + Id + TEXT(".db"), TEXT("db"), TEXT("navline")),
		Btn(TEXT("exportDb:published"), TEXT("Published · ") + Id + TEXT("-published.db"), TEXT("db"), TEXT("navline")),
		Btn(TEXT("exportDb:built"), bBuilt ? TEXT("Built catalog · ") + Id + TEXT("-catalog.db · Revision ") + W.Project.Build : FString(TEXT("Built catalog")), TEXT("db"), TEXT("navline"),
			bBuilt ? TEXT("") : TEXT("Nothing is built yet"), !bBuilt),
		Btn(TEXT("sourceFile"), TEXT("Draft schema and rows · ") + Id + TEXT(".sql"), TEXT("code"), TEXT("navline")),
		Btn(TEXT("exportProject"), TEXT("Project folder with the draft · ") + Id + TEXT(".zip"), TEXT("file"), TEXT("navline")),
		Field(TEXT("One table"), Select(TEXT("bind:exportTable"), Tables, ExportTable)),
		Row({Grow(Btn(TEXT("exportTable:csv"), TEXT("CSV"), TEXT("table"), TEXT(""))), Grow(Btn(TEXT("exportTable:json"), TEXT("JSON"), TEXT("json"), TEXT(""))),
			Grow(Btn(TEXT("exportTable:asset"), TEXT("Data Table"), TEXT("bp"), TEXT("")))})});
}

void FChangesScreen::ExportFile(const FString& What, const TCHAR* Ending, const FString& Filter)
{
	FString Path;
	if (!W.Outside.SaveFile(TEXT("Export"), W.Recall(TEXT("exchange folder"), FPaths::ProjectDir()), W.Project.Profile + Ending, Filter, Path)) return;
	W.Remember(TEXT("exchange folder"), FPaths::GetPath(Path));
	W.Busy(TEXT("Exporting"), [this, What, Path]
	{
		if (!W.Call(TEXT("export_file"), Json({{TEXT("what"), What}, {TEXT("path"), Path}, {TEXT("content"), FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir())}}))) return;
		W.CloseModal();
		W.Tell(TEXT("Exported ") + FPaths::GetCleanFilename(Path) + TEXT("."));
	});
}

void FChangesScreen::ExportRows(const FString& Format)
{
	const FString Table = W.Find(TEXT("bind:exportTable")) ? W.Value(TEXT("bind:exportTable")) : ExportTable;
	if (Format != TEXT("asset"))
	{
		FString Path;
		if (!W.Outside.SaveFile(TEXT("Export ") + Table, W.Recall(TEXT("exchange folder"), FPaths::ProjectDir()), Table + TEXT(".") + Format, Format.ToUpper() + TEXT("|*.") + Format, Path)) return;
		W.Remember(TEXT("exchange folder"), FPaths::GetPath(Path));
		const auto Reply = W.Call(TEXT("export"), Json({{TEXT("table"), Table}, {TEXT("format"), Format}, {TEXT("path"), Path}}));
		if (!Reply) return;
		W.CloseModal();
		W.Tell(TEXT("Exported ") + Plural(Int(*Reply, TEXT("count")), TEXT("row")) + TEXT(" to ") + FPaths::GetCleanFilename(Path) + TEXT("."));
		return;
	}
	FString ObjectPath, Error;
	if (!W.Outside.SaveTable(TEXT("DT_") + Table, ObjectPath)) return;
	const FString Package = FPackageName::ObjectPathToPackageName(ObjectPath);
	// The table is a copy for editing. Under any other folder a game could load it instead of the catalog.
	if (!Package.StartsWith(TEXT("/Game/Editor/"))) { W.Fail(TEXT("Choose a new asset below /Game/Editor, so the game does not ship this copy.")); return; }
	if (FindPackage(nullptr, *Package) || FPackageName::DoesPackageExist(Package)) { W.Fail(TEXT("This asset exists already. Choose a new name.")); return; }
	const auto Reply = W.Call(TEXT("export"), Json({{TEXT("table"), Table}, {TEXT("format"), TEXT("typed")}}));
	if (!Reply) return;
	UPackage* Outer = CreatePackage(*Package);
	Outer->SetPackageFlags(PKG_EditorOnly);
	auto* Asset = NewObject<UDataTable>(Outer, FName(*FPackageName::ObjectPathToObjectName(ObjectPath)), RF_Public | RF_Transactional);
	if (!FillDataTable(*Reply, *Asset, Error)) { W.Fail(Error); return; }
	Asset->SetFlags(RF_Standalone);
	FAssetRegistryModule::AssetCreated(Asset);
	Asset->MarkPackageDirty();
	W.CloseModal();
	W.Tell(TEXT("Data Table ") + Package + TEXT(" created. Save it in the Content Browser."));
}

TSharedPtr<FJsonObject> FChangesScreen::ImportRequest(FString& Error) const
{
	const auto Request = Json({{TEXT("table"), ImportTable}});
	if (ImportAsset.IsValid())
	{
		const auto* Info = W.Project.Table(ImportTable);
		TArray<FString> Columns;
		if (Info) for (const FColumnInfo& Item : Info->Columns) Columns.Add(Item.Name);
		if (!ReadDataTable(*ImportAsset, Columns, *Request, Error)) return nullptr;
	}
	else
	{
		Request->SetStringField(TEXT("format"), FPaths::GetExtension(ImportPath).ToLower());
		Request->SetStringField(TEXT("path"), ImportPath);
	}
	const auto Choices = MakeShared<FJsonObject>();
	for (const auto& Choice : ImportChoices) Choices->SetStringField(Choice.Key, Choice.Value);
	Request->SetObjectField(TEXT("choices"), Choices);
	return Request;
}

/** Reads the file without changing the draft. */
void FChangesScreen::Preview()
{
	FString Error;
	// The choices stay out, so every conflict keeps its place in the list.
	const auto Chosen = MoveTemp(ImportChoices);
	ImportChoices.Reset();
	const auto Request = ImportRequest(Error);
	ImportChoices = Chosen;
	Import = Request ? W.Call(TEXT("import_preview"), Request, &Error) : nullptr;
	ShowImport(Import ? FString() : Error);
}

FWidget FChangesScreen::ImportConflict(const FJsonObject& Item, int32 Index) const
{
	const FString Id = LexToString(Index), Side = ImportChoices.FindRef(Str(Item, TEXT("id")));
	const bool bRow = Str(Item, TEXT("kind")) == TEXT("row");
	const auto Words = [&Item, bRow](const TCHAR* Which) -> FCell
	{
		const auto Value = Member(Item, Which);
		return bRow ? FCell(Value ? TEXT("Has the row") : TEXT("No row")) : CellShown(Value);
	};
	return Card({Clip(Text(Str(Item, TEXT("label")) + (bRow ? FString() : TEXT(" / ") + Str(Item, TEXT("column"))), TEXT("h4"))), Grow(),
		Btn(TEXT("importKeep:") + Id + TEXT(":source"), TEXT("Keep the draft"), {}, Side == TEXT("source") ? TEXT("active mini") : TEXT("mini")),
		Btn(TEXT("importKeep:") + Id + TEXT(":local"), TEXT("Use the file"), {}, Side == TEXT("local") ? TEXT("active mini") : TEXT("mini"))},
		{SimpleGrid({TEXT("When it was exported"), TEXT("Draft"), TEXT("File")}, {{Words(TEXT("before")), Words(TEXT("theirs")), Words(TEXT("mine"))}})});
}

void FChangesScreen::ShowImport(const FString& Error)
{
	TArray<FOption> Tables;
	for (const FTableInfo& Item : W.Project.Tables) if (Item.bEditable) Tables.Add({Item.Name});
	const FString File = ImportAsset.IsValid() ? ImportAsset->GetName() : FPaths::GetCleanFilename(ImportPath);
	FItems Body = {Field(TEXT("Table"), Select(TEXT("bind:importTable"), Tables, ImportTable)),
		Btn(TEXT("importFile"), TEXT("Choose a CSV or JSON file…"), TEXT("file"), TEXT("navline")), Btn(TEXT("importAsset"), TEXT("Choose a Data Table…"), TEXT("bp"), TEXT("navline")),
		P(TEXT("Rows are added, or replace the row with the same key. All other rows stay. The first line of a CSV file names the columns."), TEXT("mute small"))};
	int32 Open = 0, Changes = 0;
	if (Import && Error.IsEmpty())
	{
		const int32 New = Int(*Import, TEXT("inserted")), Changed = Int(*Import, TEXT("changed"));
		const FCells& Conflicts = Items(*Import, TEXT("conflicts"));
		Changes = New + Changed;
		for (const auto& Item : Conflicts) Open += !ImportChoices.Contains(Str(*Item->AsObject(), TEXT("id")));
		Body.Add(Notice(FString::Printf(TEXT("%s has %s. %d new, %d changed, %d equal."), *File, *Plural(Int(*Import, TEXT("total")), TEXT("row")), New, Changed, Int(*Import, TEXT("same")))));
		if (!Conflicts.IsEmpty())
		{
			Body.Add(Bar({Clip(P(Plural(Conflicts.Num(), TEXT("place")) + TEXT(" changed in the draft and in the file since the export."))), Grow(),
				Btn(TEXT("importKeep:all:source"), TEXT("Keep the draft for all"), {}, TEXT("")), Btn(TEXT("importKeep:all:local"), TEXT("Use the file for all"), {}, TEXT(""))}));
			for (int32 I = 0; I < FMath::Min(Conflicts.Num(), 50); ++I) Body.Add(ImportConflict(*Conflicts[I]->AsObject(), I));
			if (Conflicts.Num() > 50) Body.Add(Mute(FString::Printf(TEXT("and %d more. The buttons for all cover them."), Conflicts.Num() - 50)));
		}
		// The first rows that change, column by column.
		const TArray<FString> Columns = Strings(*Import, TEXT("columns"));
		TArray<TArray<FCell>> Lines;
		for (const auto& Value : Items(*Import, TEXT("rows")))
		{
			const auto Item = Value->AsObject();
			const FCells &Old = Items(*Item, TEXT("before")), &Now = Items(*Item, TEXT("after"));
			if (Lines.Num() >= 100) break;
			if (Old.IsEmpty()) { Lines.Add({Str(*Item, TEXT("label")), TEXT("New row"), TEXT(""), TEXT("")}); continue; }
			for (int32 I = 0; I < Columns.Num(); ++I)
				if (!SameCells({Old[I]}, {Now[I]})) Lines.Add({Str(*Item, TEXT("label")), Columns[I], CellShown(Old[I]->AsObject()), CellShown(Now[I]->AsObject())});
		}
		if (!Lines.IsEmpty()) Body.Add(Section(TEXT("Changes"), {SimpleGrid({TEXT("Row"), TEXT("Column"), TEXT("Draft"), TEXT("File")}, Lines)}));
	}
	const bool bReady = Import && Error.IsEmpty() && !Open && (Changes || !ImportChoices.IsEmpty());
	Body.Add(ModalBtns(TEXT("importOk"), Changes ? TEXT("Import ") + Plural(Changes, TEXT("row")) : FString(TEXT("Import rows")), !bReady));
	W.Modal(TEXT("Import table data"), Body, TEXT("wide"));
	if (!Error.IsEmpty()) W.Fail(File + TEXT("\n") + Error);
}

void FChangesScreen::ImportNow()
{
	FString Error;
	const auto Request = ImportRequest(Error);
	if (!Request || !W.Call(TEXT("import"), Request, &Error)) { W.Fail(Error); return; }
	const int32 Rows = Int(*Import, TEXT("inserted")) + Int(*Import, TEXT("changed"));
	Import.Reset();
	ImportAsset.Reset();
	ImportPath.Reset();
	W.CloseModal();
	W.OpenTable(ImportTable);
	W.Tell(TEXT("Imported ") + Plural(Rows, TEXT("row")) + TEXT(" into ") + ImportTable + TEXT(". Undo takes them back."));
}
}
