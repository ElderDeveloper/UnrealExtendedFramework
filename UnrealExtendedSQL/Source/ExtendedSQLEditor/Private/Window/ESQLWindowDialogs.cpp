// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindow.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "ESQLCook.h"
#include "ESQLDesign.h"
#include "ESQLPropertyData.h"
#include "ESQLSetup.h"
#include "ESQLWindowStyle.h"
#include "File/ESQLFile.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/FileHelper.h"
#include "SESQLStudio.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Layout/SBox.h"

/** The commands and dialogs that belong to no single screen. */
namespace ESQL::Window
{
namespace
{
	/** The profile ID of a project folder. The folder's name while its profile cannot be read. */
	FString ProfileId(const FString& Folder)
	{
		FString Text, Id;
		FEFJsonObject Json;
		if (FFileHelper::LoadFileToString(Text, *(Folder / TEXT("profile.json"))) && UEFJsonLibrary::ParseJsonObject(Text, Json) && Json.IsValid()) Json.Object->TryGetStringField(TEXT("id"), Id);
		return Id.IsEmpty() ? FPaths::GetCleanFilename(Folder) : Id;
	}


	/** Native simulations and those made as Blueprints. */
	TArray<FOption> Simulations()
	{
		TArray<FOption> Result = {{UESQLSimulation::StaticClass()->GetPathName(), TEXT("Draw rows")}};
		TSet<FString> Seen = {Result[0].Value};
		for (TObjectIterator<UClass> It; It; ++It)
		{
			if (!It->IsChildOf(UESQLSimulation::StaticClass()) || It->HasAnyClassFlags(CLASS_Abstract | CLASS_NewerVersionExists | CLASS_Deprecated) || It->GetName().StartsWith(TEXT("SKEL_"))) continue;
			bool bKnown = false;
			Seen.Add(It->GetPathName(), &bKnown);
			if (!bKnown) Result.Add({It->GetPathName(), It->GetDisplayNameText().ToString()});
		}
		const auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TSet<FTopLevelAssetPath> Names;
		Registry.GetDerivedClassNames({UESQLSimulation::StaticClass()->GetClassPathName()}, {}, Names);
		for (const auto& Name : Names)
		{
			bool bKnown = false;
			Seen.Add(Name.ToString(), &bKnown);
			if (!bKnown && !Name.ToString().StartsWith(TEXT("/Script/"))) Result.Add({Name.ToString(), Name.GetAssetName().ToString().LeftChop(2)});
		}
		return Result;
	}

	/** The ranges of a histogram as small columns. */
	FWidget Spread(const FCells& Counts)
	{
		double Most = 1;
		for (const auto& Count : Counts) Most = FMath::Max(Most, Count->AsNumber());
		FItems Items;
		for (const auto& Count : Counts)
		{
			const float Height = 1 + FMath::RoundToFloat(17 * Count->AsNumber() / Most);
			FFlex Shape;
			Shape.Min = Shape.Max = FVector2f(6, Height);
			Shape.Back = Style::Box(TEXT("accent"));
			Items.Add(Pad(FMargin(0, 18 - Height, 0, 0), Flex({}, Shape)));
		}
		return Row(Items, 1);
	}

	/** At most three decimals, and none for a whole number. */
	FString Digits(double Number)
	{
		FString Text = FString::Printf(TEXT("%.3f"), Number);
		while (Text.EndsWith(TEXT("0"))) Text.LeftChopInline(1);
		Text.RemoveFromEnd(TEXT("."));
		return Text;
	}

	FString SuggestedType(const FString& Descriptor)
	{
		FEFJsonObject Json;
		return UEFJsonLibrary::ParseJsonObject(Descriptor, Json) && Json.IsValid() ? Str(*Json.Object, TEXT("type")) : Descriptor;
	}
}

bool FWindow::Act(const FString& Name, const FString& Id, const FString& Sub)
{
	if (Name == TEXT("menu")) { Menu(Id); return true; }
	if (Name == TEXT("left") || Name == TEXT("right"))
	{
		const bool bLeft = Name == TEXT("left");
		const bool bShown = Style::Below(bLeft ? 945 : 745) ? (bLeft ? bOverLeft : bOverRight) : !(bLeft ? bLeftOff : bRightOff);
		ShowSide(Name, !bShown);
		return true;
	}
	if (Name == TEXT("workspace")) { ShowWorkspace(); return true; }
	if (Name == TEXT("about")) { ShowAbout(); return true; }
	if (Name == TEXT("keys")) { ShowKeys(); return true; }
	if (Name == TEXT("toResearch")) { OpenResearch(Id); return true; }
	if (Name == TEXT("openProject"))
	{
		FString Path;
		if (!Outside.PickFolder(TEXT("Choose the folder with profile.json"), Bench.GetSourceDirectory(), Path)) return true;
		if (!FPaths::FileExists(Path / TEXT("profile.json"))) Fail(TEXT("The selected folder has no profile.json."));
		else OpenProject(Path);
		return true;
	}
	if (Name == TEXT("openDb"))
	{
		for (const auto& Item : KnownProjects()) if (Item.Key == Id) { OpenProject(Item.Value); return true; }
		return true;
	}
	if (Name == TEXT("newProject")) { Remember(TEXT("new database"), {}, false); ShowNewProject(); return true; }
	if (Name == TEXT("fromDb"))
	{
		FString Path;
		if (!Outside.PickFile(TEXT("Choose a SQLite file"), FPaths::ProjectDir(), TEXT("SQLite files|*.db;*.sqlite;*.sqlite3|All files|*.*"), Path)) return true;
		Remember(TEXT("new database"), Path, false);
		Remember(TEXT("new database name"), FPaths::GetCleanFilename(Path), false);
		ShowNewProject();
		return true;
	}
	if (Name == TEXT("createProject")) { CreateProject(Id == TEXT("go")); return true; }
	if (Name == TEXT("recover"))
	{
		const auto Status = Call(TEXT("status"));
		if (!Status) return true;
		if (!Flag(*Status, TEXT("pending")))
		{
			Modal(TEXT("Recover publication?"), {P(TEXT("No publication was interrupted. There is nothing to recover.")), Btn(TEXT("dismiss"), TEXT("Done"), {}, TEXT("primary"))});
			return true;
		}
		TArray<FString> Files;
		for (const FString& File : Strings(*Status, TEXT("files"))) Files.Add(ShortPath(File));
		Modal(TEXT("Recover publication?"), {P(TEXT("A publication stopped halfway, for example by a crash. Recover writes the rest of it. All parts were checked before, so the result is what you published.")),
			Files.IsEmpty() ? None() : P(Plural(Files.Num(), TEXT("file")) + TEXT(" of this publication:"), TEXT("mute small")),
			Files.IsEmpty() ? None() : Pre(FString::Join(Files, TEXT("\n")), TEXT("small")), ModalBtns(TEXT("recoverOk"), TEXT("Recover"))});
		return true;
	}
	if (Name == TEXT("recoverOk"))
	{
		if (!Call(TEXT("recover"))) return true;
		OpenProject(Bench.GetSourceDirectory(), [this] { Tell(TEXT("The publication is complete.")); });
		return true;
	}
	if (Name == TEXT("openFile"))
	{
		if (Id.IsEmpty() && !Outside.PickFile(TEXT("Open SQLite file"), FPaths::ProjectDir(), TEXT("SQLite files|*.db;*.sqlite;*.sqlite3|All files|*.*"), NextFile)) return true;
		OpenFile(NextFile, Id == TEXT("sure"));
		return true;
	}
	if (Name == TEXT("abortOpen")) { Arriving.Reset(); CloseModal(); return true; }
	if (!IsOpen()) return false;
	if (Name == TEXT("tab")) { Go(Id); return true; }
	if (Name == TEXT("branch"))
	{
		const FString Fold = TEXT("branch ") + Id;
		Remember(Fold, Recall(Fold) == TEXT("shut") ? TEXT("open") : TEXT("shut"));
		RedrawPart(TEXT("tree"));
		return true;
	}
	if (Name == TEXT("open")) { OpenObject(Id); return true; }
	if (Name == TEXT("tableMenu")) { TableMenu(Id); return true; }
	if (Name == TEXT("browse")) { OpenTable(Id); return true; }
	if (Name == TEXT("beaconEdit")) { OpenTable(Project.Table(Table) || Project.Tables.IsEmpty() ? Table : Project.Tables[0].Name); return true; }
	if (Name == TEXT("undo") || Name == TEXT("redo"))
	{
		if (!(Name == TEXT("undo") ? Project.bCanUndo : Project.bCanRedo)) return true;
		const auto Take = [this, Name]
		{
			const int32 Before = Project.Changes;
			if (!Call(Name)) return;
			Redraw();
			StepSize = FMath::Abs(Project.Changes - Before);
		};
		// Undoing a pasted block takes a moment, and so does its return.
		if (FMath::Max(StepSize, Name == TEXT("undo") ? Project.Changes : 0) > 100) Busy(Name == TEXT("undo") ? TEXT("Undoing") : TEXT("Redoing"), Take);
		else Take();
		return true;
	}
	if (Name == TEXT("density"))
	{
		Remember(TEXT("compact"), Recall(TEXT("compact")) == TEXT("true") ? TEXT("false") : TEXT("true"));
		Go(TEXT("data"));
		return true;
	}
	if (Name == TEXT("save")) { SaveDraft(); return true; }
	if (Name == TEXT("discard"))
	{
		Modal(TEXT("Discard draft?"), {P(TEXT("All unpublished changes and the undo history are lost. The published files stay as they are.")),
			Row({Grow(), Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("discardOk"), TEXT("Discard draft"), TEXT("undo"), TEXT("danger"))})});
		return true;
	}
	if (Name == TEXT("discardOk"))
	{
		if (!Call(TEXT("discard"))) return true;
		CloseModal();
		for (const auto& Item : Screens) Item.Value->Reset();
		Key.Reset();
		Redraw();
		Tell(TEXT("Back to the published state."));
		return true;
	}
	if (Name == TEXT("handoff")) { ShowHandoff(); return true; }
	if (Name == TEXT("handoffOpen")) { if (!Outside.Launch(Bench.GetWorkDirectory() / TEXT("work.db"))) Outside.Explore(Bench.GetWorkDirectory()); return true; }
	if (Name == TEXT("handoffFolder")) { Outside.Explore(Bench.GetWorkDirectory()); return true; }
	if (Name == TEXT("checkLinks")) { Busy(TEXT("Checking relationships"), [this] { ShowRelationships(); }); return true; }
	if (Name == TEXT("simulate")) { ShowSimulation(); return true; }
	if (Name == TEXT("simulateRun")) { Busy(TEXT("Running the simulation"), [this] { RunSimulation(); }); return true; }
	if (Name == TEXT("profileTable")) { Busy(TEXT("Profiling ") + Table, [this] { ShowProfile(); }); return true; }
	if (Name == TEXT("suggestApply"))
	{
		TArray<FString> Chosen;
		for (const FString& Box : Ids(TEXT("suggest:"))) if (Checked(Box)) Chosen.Add(Box.RightChop(8));
		FString Error;
		if (Chosen.IsEmpty()) Fail(TEXT("Select at least one type."));
		else if (!UESQLStudioLibrary::ApplySQLSuggestions(Bench.GetSourceDirectory(), Bench.GetWorkDirectory(), Table, Recall(TEXT("suggest review")), Chosen, Error)) Fail(Error);
		else
		{
			bStale = true;
			CloseModal();
			Redraw();
			Tell(TEXT("Added ") + Plural(Chosen.Num(), TEXT("type")) + TEXT(" to ") + Table + TEXT("."));
		}
		return true;
	}
	if (Name == TEXT("tablePanel")) { ShowPanel(Id); return true; }
	return false;
}

/** The few commands of the frame that also work while a file is open. */
bool FWindow::ActForGuest(const FString& Name, const FString& Id, const FString& Sub)
{
	static const TSet<FString> Names = {TEXT("left"), TEXT("right"), TEXT("openFile"), TEXT("abortOpen"), TEXT("newProject"), TEXT("fromDb"), TEXT("createProject")};
	return Names.Contains(Name) && Act(Name, Id, Sub);
}

/** The file is copied and read beside the editor. Until then the project, or the file before it, stays on the page. */
void FWindow::OpenFile(const FString& Path, bool bSure)
{
	const FString Name = FPaths::GetCleanFilename(Path);
	if (Guest && !bSure)
	{
		Modal(TEXT("Open ") + Name + TEXT("?"), {P(FString(TEXT("This closes the current working copy. ")) + (Guest->IsDirty() ? TEXT("Unsaved database changes will be lost. Save them first to keep them.") : TEXT(""))),
			Row({Grow(), Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("openFile:sure"), TEXT("Open copy"), {}, TEXT("primary"))})});
		return;
	}
	Modal(TEXT("Reading ") + Name, {Notice(TEXT("Inspecting tables, views, keys and indexes in a private copy…")), Btn(TEXT("abortOpen"), TEXT("Cancel"))});
	Arriving = OpenDatabase(*this, Path, [this, Name](const TSharedRef<IGuest>& Ready, const FString& Error)
	{
		if (Arriving != Ready) return;
		Arriving.Reset();
		if (!bModal || ModalTitle != TEXT("Reading ") + Name) return; // The user closed the dialog, which means the same as Cancel.
		if (Error.IsEmpty()) { Host(Ready); return; }
		Modal(TEXT("Could not open database"), {Notice(Error, TEXT("warn")), P(TEXT("Use a standalone SQLite backup. The current workspace has not been replaced.")),
			Row({Btn(TEXT("dismiss"), TEXT("Close")), Grow(), Btn(TEXT("openFile"), TEXT("Choose another file"), TEXT("file"), TEXT("primary"))})});
	});
}

void FWindow::Menu(const FString& Name)
{
	struct FEntryInfo { const TCHAR* Id; const TCHAR* Label; const TCHAR* Icon; };
	static const TMap<FString, TArray<FEntryInfo>> Menus = {
		{TEXT("File"), {{TEXT("newProject"), TEXT("New SQL project…"), TEXT("db")}, {TEXT("openProject"), TEXT("Open SQL project…"), TEXT("book")}, {TEXT("openFile"), TEXT("Open SQLite file…"), TEXT("file")},
			{TEXT("newTable"), TEXT("New table"), TEXT("plus")}, {TEXT("workspace"), TEXT("Switch project"), TEXT("db")}, {TEXT("save"), TEXT("Save draft · Ctrl+S"), TEXT("save")},
			{TEXT("importData"), TEXT("Import table data…"), TEXT("arrow")}, {TEXT("export"), TEXT("Export…"), TEXT("download")}, {TEXT("discard"), TEXT("Discard draft…"), TEXT("undo")},
			{TEXT("recover"), TEXT("Recover publication…"), TEXT("history")}}},
		{TEXT("Edit"), {{TEXT("undo"), TEXT("Undo · Ctrl+Z"), TEXT("undo")}, {TEXT("redo"), TEXT("Redo · Ctrl+Y"), TEXT("redo")}, {TEXT("beaconEdit"), TEXT("Browse data"), TEXT("table")},
			{TEXT("tab:sync"), TEXT("Review changes"), TEXT("fork")}}},
		{TEXT("View"), {{TEXT("left"), TEXT("Toggle database explorer"), TEXT("panel")}, {TEXT("right"), TEXT("Toggle details"), TEXT("details")}, {TEXT("density"), TEXT("Toggle compact rows"), TEXT("table")},
			{TEXT("tab:pie"), TEXT("PIE inspector"), TEXT("pulse")}}},
		{TEXT("Tools"), {{TEXT("checkLinks"), TEXT("Check relationships"), TEXT("link")}, {TEXT("simulate"), TEXT("Run simulation…"), TEXT("play")}, {TEXT("profileTable"), TEXT("Profile table and suggest types"), TEXT("pulse")},
			{TEXT("tablePanel"), TEXT("Custom table panel"), TEXT("details")}, {TEXT("handoff"), TEXT("Hand off working database"), TEXT("arrow")}}},
		{TEXT("Help"), {{TEXT("about"), TEXT("About Extended SQL"), TEXT("db")}, {TEXT("toResearch"), TEXT("Open research document"), TEXT("book")}, {TEXT("toResearch:plan"), TEXT("Implementation plan"), TEXT("valid")},
			{TEXT("keys"), TEXT("Keyboard shortcuts"), TEXT("gear")}}}};
	const auto* Entries = Menus.Find(Name);
	if (!Entries) return;
	FItems Items;
	for (const FEntryInfo& Item : *Entries)
	{
		const FString Reason = WhyNot(Item.Id);
		Items.Add(Btn(Item.Id, Item.Label, Item.Icon, TEXT("navline"), Reason, !Reason.IsEmpty()));
	}
	Modal(Name, Items);
}

/** Why a menu entry cannot be used now, or nothing. */
FString FWindow::WhyNot(const FString& Id) const
{
	static const TSet<FString> Always = {TEXT("newProject"), TEXT("openProject"), TEXT("openFile"), TEXT("workspace"), TEXT("left"), TEXT("right"),
		TEXT("about"), TEXT("toResearch"), TEXT("toResearch:plan"), TEXT("keys")};
	if (Always.Contains(Id)) return {};
	if (Id == TEXT("recover")) return Project.bPending ? FString() : FString(TEXT("No interrupted publication"));
	if (!IsOpen()) return TEXT("No project is open.");
	const auto* Shown = Project.Table(Table);
	if (Id == TEXT("undo") && !Project.bCanUndo) return TEXT("Nothing to undo");
	if (Id == TEXT("redo") && !Project.bCanRedo) return TEXT("Nothing to redo");
	if (Id == TEXT("discard") && !Project.Changes && !Project.Conflicts && !Project.bDraft) return TEXT("There is no draft.");
	if ((Id == TEXT("simulate") || Id == TEXT("profileTable") || Id == TEXT("tablePanel")) && !Shown) return TEXT("Select a table first");
	if (Id == TEXT("importData")) return !Shown ? FString(TEXT("Select a table first")) : Shown->bEditable ? FString() : Shown->Reason;
	return {};
}

void FWindow::OpenObject(const FString& Id)
{
	if (Project.Table(Id) || Project.View(Id))
	{
		if (Tab == TEXT("schema") && Project.Table(Id))
		{
			SchemaTable = Id;
			Column.Reset();
			bStale = true;
			Screen()->Opened();
			Redraw();
		}
		else if (Tab == TEXT("net") && Project.Table(Id)) { PolicyTable = Id; Screen()->Opened(); Redraw(); }
		else OpenTable(Id);
	}
	else if (Project.Query(Id)) { Query = Id; Go(TEXT("query")); }
	else if (Project.Migrations.Contains(Id)) { Remember(TEXT("migration"), Id, false); Go(TEXT("migration")); }
}

void FWindow::TableMenu(const FString& Name)
{
	const auto* Item = Project.Table(Name);
	if (!Item) return;
	const auto Line = [&Name](const TCHAR* Act, const TCHAR* Label, const TCHAR* Icon, const FString& Reason = {}, const TCHAR* Class = TEXT("navline"))
	{
		return Btn(FString(Act) + TEXT(":") + Name, Label, Icon, Class, Reason, !Reason.IsEmpty());
	};
	const FString Fixed = Item->DesignLock();
	Modal(Name + TEXT(" · ") + Plural(Item->Rows, TEXT("row")), {Line(TEXT("browse"), TEXT("Browse data"), TEXT("table")), Line(TEXT("editTable"), TEXT("Edit table"), TEXT("edit"), Fixed),
		Line(TEXT("newColumn"), TEXT("Add column"), TEXT("plus"), Fixed), Line(TEXT("duplicateTable"), TEXT("Duplicate table"), TEXT("copy")), Line(TEXT("schemaFor"), TEXT("Locate in diagram"), TEXT("schema")),
		Line(TEXT("visualFor"), TEXT("Build a query"), TEXT("code")), Line(TEXT("rulesFor"), TEXT("Replication settings"), TEXT("net")),
		Line(TEXT("pasteBlock"), TEXT("Paste a block…"), TEXT("copy"), Item->Reason), Line(TEXT("importData"), TEXT("Import table data…"), TEXT("arrow"), Item->Reason),
		Line(TEXT("export"), TEXT("Export…"), TEXT("download")), Line(TEXT("tableDDL"), TEXT("Show SQL"), TEXT("file")),
		Line(TEXT("dropTable"), TEXT("Drop table"), TEXT("trash"), Fixed, TEXT("navline red"))});
}

TArray<TPair<FString, FString>> FWindow::KnownProjects() const
{
	TArray<FString> Folders, Recent;
	for (const FString& Entry : GetDefault<UESQLCookSettings>()->SourceDirectories) Folders.Add(FPaths::ConvertRelativePathToFull(FPaths::IsRelative(Entry) ? FPaths::ProjectDir() / Entry : Entry));
	Recall(TEXT("recent")).ParseIntoArray(Recent, TEXT("|"));
	Folders.Append(Recent);
	TArray<TPair<FString, FString>> Result;
	for (const FString& Folder : Folders)
	{
		if (!FPaths::FileExists(Folder / TEXT("profile.json")) || FPaths::IsSamePath(Folder, Bench.GetSourceDirectory())) continue;
		if (Result.ContainsByPredicate([&Folder](const auto& Item) { return FPaths::IsSamePath(Item.Value, Folder); })) continue;
		const FString Id = ProfileId(Folder);
		FString Name = Id;
		for (int32 I = 2; Result.ContainsByPredicate([&Name](const auto& Item) { return Item.Key == Name; }); ++I) Name = FString::Printf(TEXT("%s-%d"), *Id, I);
		Result.Emplace(Name, Folder);
	}
	return Result;
}

void FWindow::ShowWorkspace()
{
	FItems Items = {Notice(IsOpen() ? TEXT("Project folder ") + ShortPath(Bench.GetSourceDirectory()) + TEXT(". Edits stay in a local draft until you publish them.") : TEXT("No project is open."))};
	if (IsOpen())
		Items.Add(SimpleGrid({TEXT("Workspace"), TEXT("State")}, {{TEXT("Current draft"), Plural(Project.Tables.Num(), TEXT("table")) + TEXT(" · ") + Plural(Project.Rows(), TEXT("row"))},
			{TEXT("Last build"), Project.Build.IsEmpty() ? FString(TEXT("Not built")) : TEXT("Revision ") + Project.Build}, {TEXT("SQLite"), Project.SQLite}}));
	Items.Append({Btn(TEXT("openProject"), TEXT("Open SQL project…"), TEXT("book"), TEXT("navline")), Btn(TEXT("openFile"), TEXT("Open SQLite file…"), TEXT("file"), TEXT("navline")),
		Btn(TEXT("newProject"), TEXT("New SQL project…"), TEXT("db"), TEXT("navline"))});
	for (const auto& Item : KnownProjects()) Items.Add(Btn(TEXT("openDb:") + Item.Key, Item.Key + TEXT(".db"), TEXT("db"), TEXT("navline"), ShortPath(Item.Value)));
	Items.Add(Btn(TEXT("about"), TEXT("About Extended SQL"), TEXT("book"), TEXT("navline")));
	Modal(IsOpen() ? Project.Title + TEXT(".db") : TEXT("Projects"), Items);
}

void FWindow::ShowNewProject()
{
	const FString Database = Recall(TEXT("new database"));
	const auto Old = [this](const TCHAR* Id, const TCHAR* Default) { const auto Control = Find(Id); return Control ? Control->Get() : FString(Default); };
	const FString Shown = Recall(TEXT("new database name"), FPaths::GetCleanFilename(Database));
	// The name of the file, as far as it can be the name of a project.
	FString Offer;
	for (const TCHAR Letter : Database.IsEmpty() ? FString() : FPaths::GetBaseFilename(Shown).ToLower())
	{
		const bool bWord = (Letter >= 'a' && Letter <= 'z') || FChar::IsDigit(Letter);
		if (Offer.IsEmpty() ? bWord && !FChar::IsDigit(Letter) : bWord || !Offer.EndsWith(TEXT("_"))) Offer.AppendChar(bWord ? Letter : TEXT('_'));
	}
	const FString Typed = Old(TEXT("#dbName"), TEXT("")), Name = Typed.IsEmpty() ? Offer : Typed, First = Old(TEXT("#firstTable"), TEXT("items"));
	const bool bDurable = Old(TEXT("#durable"), TEXT("true")) == TEXT("true"), bPackage = Old(TEXT("#packaging"), TEXT("true")) == TEXT("true");
	FInput NameLook, TableLook;
	NameLook.Hint = TEXT("game_data");
	NameLook.MaxLength = TableLook.MaxLength = 40;
	FItems Items = {Field(TEXT("Project name"), Input(TEXT("#dbName"), Name, NameLook))};
	Items.Add(Database.IsEmpty() ? Field(TEXT("First table"), Input(TEXT("#firstTable"), First, TableLook)) : Notice(TEXT("All tables and rows of ") + Shown + TEXT(" go into the new project.")));
	Items.Append({Check(TEXT("#durable"), TEXT("Save changes between launches"), bDurable), Check(TEXT("#packaging"), TEXT("Build and configure packaging"), bPackage),
		Database.IsEmpty() ? Btn(TEXT("fromDb"), TEXT("Start from an existing .db…"), TEXT("file"), TEXT("")) : None(),
		ModalBtns(TEXT("createProject"), TEXT("Continue"))});
	Modal(TEXT("New SQL project"), Items);
}

/** The first call checks everything and lists the files. The second one writes them. */
void FWindow::CreateProject(bool bSure)
{
	if (!bSure)
	{
		Remember(TEXT("new name"), Value(TEXT("#dbName")).TrimStartAndEnd(), false);
		Remember(TEXT("new table"), Value(TEXT("#firstTable")).TrimStartAndEnd(), false);
		Remember(TEXT("new durable"), Value(TEXT("#durable")), false);
		Remember(TEXT("new packaging"), Value(TEXT("#packaging")), false);
	}
	const FString Name = Recall(TEXT("new name")), Database = Recall(TEXT("new database")), First = Database.IsEmpty() ? Recall(TEXT("new table")) : FString();
	const bool bDurable = Recall(TEXT("new durable")) == TEXT("true"), bPackage = Recall(TEXT("new packaging")) == TEXT("true");
	const auto ValidName = [](const FString& Id)
	{
		if (Id.IsEmpty() || !FChar::IsLower(Id[0]) || Id.StartsWith(TEXT("sqlite_"))) return false;
		for (const TCHAR Letter : Id) if (!(Letter >= 'a' && Letter <= 'z') && !FChar::IsDigit(Letter) && Letter != '_') return false;
		return true;
	};
	if (!ValidName(Name)) { Fail(TEXT("Enter a lower_case name beginning with a letter.")); return; }
	if (Database.IsEmpty() && !ValidName(First)) { Fail(TEXT("Enter a lower_case table name beginning with a letter.")); return; }
	FESQLSetupResult Result;
	FString Error;
	if (!UESQLSetupLibrary::SetupSQLProject(Name, Result, Error, bDurable, bPackage, !bSure, First, Database)) { Fail(Error); return; }
	if (!bSure)
	{
		Modal(TEXT("Create ") + Name + TEXT("?"), {Notice(ShortPath(Result.SourceDirectory)), Pre(FString::Join(Result.Files, TEXT("\n")), TEXT("small")),
			Result.Notes.IsEmpty() ? None() : Notice(FString::Join(Result.Notes, TEXT("\n")), TEXT("warn")),
			P(FString(Result.bExisting ? TEXT("The identical files are there already and are used again.") : TEXT("These files are written.")) +
				(bPackage ? TEXT(" The project's cooking settings are updated.") : TEXT("")), TEXT("mute")),
			ModalBtns(TEXT("createProject:go"), TEXT("Create project"))});
		return;
	}
	OpenProject(Result.SourceDirectory, [this, Name] { Tell(TEXT("Created ") + Name + TEXT(".")); });
}

bool FWindow::SaveDraft()
{
	Tell(TEXT("Draft saved in ") + ShortPath(Bench.GetWorkDirectory()) + TEXT("."));
	Redraw();
	return true;
}

void FWindow::ShowHandoff()
{
	const auto Reply = Call(TEXT("handoff"));
	if (!Reply) return;
	const FString Path = Str(*Reply, TEXT("path"));
	if (!FPaths::IsSamePath(Path, Bench.GetWorkDirectory() / TEXT("work.db")) || !FPaths::FileExists(Path)) { Fail(TEXT("Unexpected working database path.")); return; }
	Modal(TEXT("Hand off working database"), {P(TEXT("Another program can edit this copy. Close that program before you go on here. The draft then takes over its changes.")), Pre(Path, TEXT("small")),
		Btn(TEXT("handoffOpen"), TEXT("Open in the default program"), TEXT("arrow"), TEXT("navline")), Btn(TEXT("handoffFolder"), TEXT("Show folder"), TEXT("book"), TEXT("navline"))});
}

void FWindow::ShowRelationships()
{
	FString Report;
	const bool bValid = UESQLDesignLibrary::ValidateSQLRelationships(Bench.GetSourceDirectory(), Bench.GetWorkDirectory(), {}, Report);
	Modal(TEXT("Relationships"), {bValid ? Row({Ic(TEXT("valid"), TEXT("green")), Text(TEXT("All relationships are valid."), TEXT("green"))}) : Notice(Report, TEXT("warn")),
		bValid ? P(Report, TEXT("mute small")) : None(), P(TEXT("Checks references between tables, references inside JSON values, and the project's own rules in columns/<table>.json."), TEXT("mute small")),
		Btn(TEXT("dismiss"), TEXT("Done"), {}, TEXT("primary"))});
}

void FWindow::ShowSimulation()
{
	const auto* Shown = Project.Table(Table);
	if (!Shown) { Fail(TEXT("Open a table first.")); return; }
	Outcome = nullptr;
	TArray<FOption> Weights = {{FString(), TEXT("Same chance for every row")}};
	for (const FColumnInfo& Item : Shown->Columns) if (Item.Type == TEXT("INTEGER") || Item.Type == TEXT("REAL")) Weights.Add({Item.Name});
	const auto Now = [this](const TCHAR* Name, const TCHAR* Default) { return Recall(FString(TEXT("simulate ")) + Name, Default); };
	Modal(TEXT("Run simulation · ") + Table, {Field(TEXT("Simulation"), Select(TEXT("bind:simClass"), Simulations(), Now(TEXT("class"), TEXT("")))),
		Field(TEXT("Weight column"), Select(TEXT("bind:simWeight"), Weights, Now(TEXT("weight"), TEXT("")))), Field(TEXT("Trials"), Number(TEXT("#simTrials"), Now(TEXT("trials"), TEXT("1000")))),
		Field(TEXT("Seed"), Number(TEXT("#simSeed"), Now(TEXT("seed"), TEXT("12345")))), Check(TEXT("#simCompare"), TEXT("Compare with the published data"), Now(TEXT("compare"), TEXT("false")) == TEXT("true")),
		Row({Grow(), Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("simulateRun"), TEXT("Run simulation"), TEXT("play"), TEXT("primary"))}),
		Live(TEXT("simulation"), [this] { return Outcome ? Outcome() : None(); })}, TEXT("wide"));
}

void FWindow::RunSimulation()
{
	const FString ClassName = Value(TEXT("bind:simClass")), Weight = Value(TEXT("bind:simWeight")), Trials = Value(TEXT("#simTrials")), Seed = Value(TEXT("#simSeed"));
	const bool bCompare = Checked(TEXT("#simCompare"));
	for (const auto& Item : {TPair<const TCHAR*, FString>(TEXT("class"), ClassName), {TEXT("weight"), Weight}, {TEXT("trials"), Trials}, {TEXT("seed"), Seed}, {TEXT("compare"), Value(TEXT("#simCompare"))}})
		Remember(FString(TEXT("simulate ")) + Item.Key, Item.Value, false);
	int32 Count = 0, Start = 0;
	UClass* Class = LoadObject<UClass>(nullptr, *ClassName);
	const auto Whole = [](const FString& Text, int32& Number) { return Text.IsNumeric() && !Text.Contains(TEXT(".")) && LexTryParseString(Number, *Text); };
	if (!Whole(Trials, Count) || !Whole(Seed, Start)) { Fail(TEXT("Enter whole numbers for trials and seed.")); return; }
	if (!Class) { Fail(TEXT("The simulation class could not be loaded.")); return; }
	TArray<FESQLSimulationOutcome> Results;
	FString Error;
	if (!UESQLDesignLibrary::RunSQLSimulation(Bench.GetSourceDirectory(), Bench.GetWorkDirectory(), Table, Class, Weight, Count, Start, bCompare, Results, Error)) { Fail(Error); return; }
	Results.Sort([](const auto& A, const auto& B) { return A.DraftCount > B.DraftCount; });
	TArray<FString> Columns = {TEXT("Outcome"), TEXT("Count"), TEXT("Percent")};
	if (bCompare) Columns.Append({TEXT("Published"), TEXT("Difference")});
	TArray<TArray<FCell>> Lines;
	for (int32 I = 0; I < FMath::Min(Results.Num(), 100); ++I)
	{
		const auto& Item = Results[I];
		TArray<FCell> Line = {Item.Outcome, Item.DraftCount, FString::Printf(TEXT("%.3f%%"), Item.DraftPercent)};
		if (bCompare) Line.Append({FString::Printf(TEXT("%.3f%%"), Item.BaselinePercent), FString::Printf(TEXT("%+.3f"), Item.DraftPercent - Item.BaselinePercent)});
		Lines.Add(Line);
	}
	const FString Summary = Plural(Count, TEXT("trial")) + TEXT(" · seed ") + Seed + TEXT(" · ") + Plural(Results.Num(), TEXT("outcome")) + (Results.Num() > 100 ? TEXT(", the first 100 are shown") : TEXT(""));
	ModalError.Reset();
	RedrawPart(TEXT("message"));
	Outcome = [Columns, Lines, Summary]() -> FWidget { return Col({Mute(Summary), SimpleGrid(Columns, Lines)}); };
	RedrawPart(TEXT("simulation"));
}

/** One line for each column of the draft. Where the published numbers differ, they follow in a line of their own. */
void FWindow::ShowProfile()
{
	const auto* Shown = Project.Table(Table);
	if (!Shown) { Fail(TEXT("Select a table first")); return; }
	const bool bAgain = HasModal();
	const FString Group = bAgain ? Value(TEXT("bind:profileGroup")) : FString();
	const auto Report = Call(TEXT("profile_table"), Json({{TEXT("table"), Table}, {TEXT("group"), Group}, {TEXT("bins"), 10}}));
	if (!Report) return;
	TArray<FString> Heads = {TEXT("Column"), TEXT("Rows"), TEXT("Empty"), TEXT("Different"), TEXT("Lowest"), TEXT("Highest"), TEXT("Mean"), TEXT("Median"), TEXT("Spread"), TEXT("Unusual")};
	if (!Group.IsEmpty()) Heads.Insert(TEXT("Group"), 0);
	TArray<TArray<FCell>> Lines;
	const auto Add = [&Lines](const FJsonObject& Stats, const FString& Name, const FString* Label)
	{
		TArray<FCell> Line;
		if (Label) Line.Add(*Label);
		Line.Append({Name, Int(Stats, TEXT("count")) + Int(Stats, TEXT("nulls")), Int(Stats, TEXT("nulls")), Int(Stats, TEXT("distinct"))});
		const bool bNumbers = Stats.HasField(TEXT("mean"));
		for (const TCHAR* Part : {TEXT("minimum"), TEXT("maximum"), TEXT("mean"), TEXT("median")}) Line.Add(bNumbers ? Digits(Stats.GetNumberField(Part)) : FString());
		Line.Add(bNumbers ? FCell(Spread(Items(Stats, TEXT("histogram")))) : FCell(TEXT("")));
		FString Keys;
		for (const auto& Item : Items(Stats, TEXT("outliers"))) Keys += (Keys.IsEmpty() ? TEXT("") : TEXT(", ")) + KeyName(Items(*Item->AsObject(), TEXT("key")));
		const FWidget Unusual = Text(bNumbers ? LexToString(Int(Stats, TEXT("outlier_count"))) : FString());
		if (!Keys.IsEmpty()) Unusual->SetToolTipText(FText::FromString(Keys));
		Line.Add(Unusual);
		Lines.Add(Line);
	};
	const auto& Columns = Items(*Report, TEXT("columns"));
	if (Group.IsEmpty())
		for (const auto& Item : Columns)
		{
			const auto Stats = Item->AsObject();
			const FString Name = Str(*Stats, TEXT("column"));
			Add(*Stats, Name, nullptr);
			const auto Published = Member(*Stats, TEXT("baseline"));
			if (!Published) continue;
			bool bSame = true;
			for (const TCHAR* Part : {TEXT("count"), TEXT("nulls"), TEXT("distinct"), TEXT("minimum"), TEXT("maximum"), TEXT("mean"), TEXT("median")})
			{
				double Now = 0, Old = 0;
				Stats->TryGetNumberField(Part, Now);
				Published->TryGetNumberField(Part, Old);
				bSame &= Now == Old;
			}
			if (!bSame) Add(*Published, Name + TEXT(" · published"), nullptr);
		}
	else
	{
		// Every group with all its numbers, as somebody compares them.
		int32 Count = 0;
		for (const auto& Item : Columns) Count = FMath::Max(Count, Items(*Item->AsObject(), TEXT("groups")).Num());
		for (int32 I = 0; I < Count; ++I)
			for (const auto& Item : Columns)
			{
				const auto& Groups = Items(*Item->AsObject(), TEXT("groups"));
				if (!Groups.IsValidIndex(I) || !Groups[I]->AsObject()->HasField(TEXT("mean"))) continue;
				const auto Label = Member(*Groups[I]->AsObject(), TEXT("group"));
				const FString Name = !Label || IsNull(*Label) ? FString(TEXT("NULL")) : Str(*Label, TEXT("value"));
				Add(*Groups[I]->AsObject(), Str(*Item->AsObject(), TEXT("column")), &Name);
			}
	}
	TArray<FOption> Groups = {{FString(), TEXT("No groups")}};
	for (int32 I = 0; I < Shown->Columns.Num(); ++I)
	{
		const FColumnInfo& Item = Shown->Columns[I];
		if (Item.Type == TEXT("JSON") || Item.Type == TEXT("BLOB")) continue;
		const int32 Values = Columns.IsValidIndex(I) ? Int(*Columns[I]->AsObject(), TEXT("distinct")) + (Int(*Columns[I]->AsObject(), TEXT("nulls")) > 0) : 0;
		if (Values <= 200) Groups.Add({Item.Name});
	}
	FItems Content = {Field(TEXT("Group by"), Select(TEXT("bind:profileGroup"), Groups, Group)), SNew(SBox).MaxDesiredHeight(Height * .45f)[Scroll(TEXT("profile"), SimpleGrid(Heads, Lines), true)],
		Text(TEXT("Suggested types"), TEXT("h4"))};
	TArray<FESQLColumnSuggestion> Suggestions;
	FString Review, Error;
	if (!UESQLStudioLibrary::SuggestSQLColumns(Bench.GetSourceDirectory(), Bench.GetWorkDirectory(), Table, Suggestions, Review, Error)) Content.Add(Notice(Error, TEXT("warn")));
	Remember(TEXT("suggest review"), Review, false);
	for (const auto& Item : Suggestions)
	{
		FInput Look;
		Look.Tip = Item.DescriptorJson;
		Content.Add(Row({Check(TEXT("suggest:") + Item.Column, Item.Column, true, Look), Grow(), Tag(Item.DescriptorJson.IsEmpty() ? Item.Pattern : SuggestedType(Item.DescriptorJson), TEXT("info"))}));
	}
	if (Suggestions.IsEmpty())
		Content.Append({P(TEXT("No column name matches a rule. Types come from endings such as _json, _tag or _asset_path."), TEXT("mute small")), Btn(TEXT("dismiss"), TEXT("Done"), {}, TEXT("primary"))});
	else Content.Add(ModalBtns(TEXT("suggestApply"), TEXT("Add selected types")));
	Modal(TEXT("Profile · ") + Table, Content, TEXT("wide"));
}

void FWindow::ShowPanel(const FString& Kind)
{
	const FString Heading = TEXT("Custom panel · ") + Table;
	const bool bHasRow = !Key.IsEmpty() && !Studio::FindPanel(Project.Profile, Table, true).IsNull(), bHasTable = !Studio::FindPanel(Project.Profile, Table, false).IsNull();
	if (bHasRow && bHasTable && Kind.IsEmpty())
	{
		Modal(Heading, {Btn(TEXT("tablePanel:table"), TEXT("The whole table"), TEXT("table"), TEXT("navline")), Btn(TEXT("tablePanel:row"), TEXT("Row ") + KeyName(Key), TEXT("details"), TEXT("navline"))});
		return;
	}
	const bool bRow = bHasRow && Kind != TEXT("table");
	const auto Soft = Studio::FindPanel(Project.Profile, Table, bRow);
	if (Soft.IsNull())
	{
		Modal(Heading, {P(TEXT("No panel is registered for this table.")), P(TEXT("A project can add its own editor for a table or a row in Project Settings, Extended SQL Workbench, Panels."), TEXT("mute small")),
			Btn(TEXT("dismiss"), TEXT("Done"), {}, TEXT("primary"))});
		return;
	}
	UClass* Class = Soft.LoadSynchronous();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World || !Class || Class->HasAnyClassFlags(CLASS_Abstract)) { Fail(TEXT("Cannot load the registered SQL editor panel.")); return; }
	const TStrongObjectPtr<UESQLTablePanel> Panel(CreateWidget<UESQLTablePanel>(World, Class));
	const TWeakPtr<FWindow> Weak = AsShared();
	FString Error;
	const auto* Info = Project.Table(Table);
	if (!Panel.IsValid() || !Panel->OpenSQLPanel(Bench, Table, bRow && Info ? Info->Keys[0] : FString(), Properties::RowKey(Key), [Weak]
	{
		const auto Self = Weak.Pin();
		if (!Self) return;
		Self->bStale = true;
		Self->CloseModal();
		Self->Redraw();
	}, Error))
	{
		Fail(Error.IsEmpty() ? TEXT("Could not create the SQL panel.") : Error);
		return;
	}
	Modal(Heading, {Panel->TakeWidget()}, TEXT("wide"));
}

void FWindow::ShowAbout()
{
	const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQL"));
	Modal(TEXT("About Extended SQL"), {P(TEXT("Edits the SQL files of this Unreal project: tables, rows, queries, commands, migrations and replication rules.")),
		P(TEXT("Every change goes into a local draft with undo and redo. Publish writes the project's files after a check. Build makes the catalog that ships with the game.")),
		P(FString::Printf(TEXT("SQLite %s · plugin %s"), Project.SQLite.IsEmpty() ? TEXT("not loaded") : *Project.SQLite, Plugin ? *Plugin->GetDescriptor().VersionName : TEXT("?")), TEXT("mute small")),
		Btn(TEXT("toResearch"), TEXT("Open research"), TEXT("book"), TEXT(""))});
}

void FWindow::ShowKeys()
{
	Modal(TEXT("Keyboard shortcuts"), {SimpleGrid({TEXT("Shortcut"), TEXT("Action")}, {{TEXT("Ctrl + O"), TEXT("Open a SQLite file")}, {TEXT("Ctrl + S"), TEXT("Save draft")}, {TEXT("Ctrl + Z / Y"), TEXT("Undo / redo")},
		{TEXT("Ctrl + F"), TEXT("Find a row")}, {TEXT("Ctrl + D"), TEXT("Duplicate selected row")}, {TEXT("Ctrl + Enter"), TEXT("Run query")}, {TEXT("↑ / ↓"), TEXT("Move selection")}, {TEXT("Enter"), TEXT("Edit the row, then apply it")},
		{TEXT("Ctrl + V"), TEXT("Paste a block from a spreadsheet")}, {TEXT("Delete"), TEXT("Delete selected row")},
		{TEXT("Escape"), TEXT("Dismiss panel")}})});
}

void FWindow::OpenResearch(const FString& Part)
{
	const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQL"));
	const FString Page = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Documents/UnrealExtendedSQL.html"));
	const FString Anchor = Part == TEXT("plan") ? TEXT("#implementation-plan") : Tab == TEXT("sync") ? TEXT("#git") : Tab == TEXT("json") ? TEXT("#json-fields") : TEXT("#editor");
	// A project without the page has the plugin's own guide.
	const FString Target = FPaths::FileExists(Page) ? TEXT("file:///") + Page + Anchor : Plugin ? FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("README.md")) : FString();
	if (Target.IsEmpty() || !Outside.Launch(Target)) Fail(TEXT("The document could not be opened."));
}
}
