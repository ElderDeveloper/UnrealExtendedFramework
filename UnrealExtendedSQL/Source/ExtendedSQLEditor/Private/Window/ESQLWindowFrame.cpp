// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindow.h"

#include "ESQLWindowGrid.h"
#include "ESQLWindowStyle.h"
#include "Misc/App.h"
#include "Misc/EngineVersion.h"
#include "Widgets/Images/SImage.h"

/** The parts around the screens: title, toolbar, tabs, explorer and status bar. */
namespace ESQL::Window
{
namespace
{
	struct FTabInfo { const TCHAR* Id; const TCHAR* Name; const TCHAR* Icon; };
	constexpr FTabInfo TabList[] = {{TEXT("data"), TEXT("Data"), TEXT("table")}, {TEXT("schema"), TEXT("Schema"), TEXT("schema")}, {TEXT("query"), TEXT("Queries"), TEXT("code")},
		{TEXT("bp"), TEXT("Blueprint"), TEXT("bp")}, {TEXT("net"), TEXT("Replication"), TEXT("net")}, {TEXT("sync"), TEXT("Changes"), TEXT("fork")},
		{TEXT("migration"), TEXT("Migrations"), TEXT("history")}, {TEXT("pie"), TEXT("PIE Inspector"), TEXT("pulse")}};

	/** A bar with a line under it or, for the status bar, above it. */
	FWidget Strip(const FItems& Items, float Height, float Gap, const FMargin& Pad, const TCHAR* Back, const TCHAR* Line, const FMargin& Edge)
	{
		FFlex Shape;
		Shape.Gap = Gap;
		Shape.Pad = Pad;
		Shape.Min = Shape.Max = FVector2f(0, Height - Edge.Top - Edge.Bottom);
		Shape.Max.X = 1e6f;
		Shape.Back = Style::Box(Back);
		FFlex Outer;
		Outer.bColumn = true;
		Outer.Align = EAlign::Stretch;
		Outer.Gap = 0;
		Outer.Pad = Edge;
		Outer.Back = Style::Box(Line);
		return Flex({Flex(Items, Shape)}, Outer);
	}

	FWidget Inked(const TCHAR* Color, const FItems& Items, float Gap = 8)
	{
		FFlex Shape;
		Shape.Gap = Gap;
		Shape.Ink = Style::Color(Color);
		return Flex(Items, Shape);
	}
}

FWidget FWindow::TitleBar(const FItems& Items, const FWidget& Sign) const
{
	FItems All = {Row({Sign, Text(TEXT("Extended SQL"), TEXT("brand"))}, 9)};
	if (!Style::Below(945)) All.Add(Fixed(Text(FString()), 2)); // The brand has a margin.
	All.Append(Items);
	const FWidget Bar = Strip(All, 37, 6, FMargin(11, 0), TEXT("#15171b"), TEXT("#101115"), FMargin(0, 0, 0, 1));
	Place(Bar, TEXT("title"));
	return Bar;
}

FWidget FWindow::ToolBar(const FItems& Items) const
{
	const bool bTiny = Style::Below(745);
	return Strip(Items, 47, bTiny ? 2 : 5, FMargin(bTiny ? 6 : 12, 0), TEXT("#25282d"), TEXT("#25282d"), FMargin(0));
}

FWidget FWindow::TabBar(const TArray<FString>& Ids, const FString& Active) const
{
	FItems Items;
	for (const FTabInfo& Item : TabList)
	{
		if (!Ids.Contains(Item.Id)) continue;
		FItems Content = {Text(Item.Name)};
		if (FString(Item.Id) == TEXT("sync") && Project.Conflicts) Content.Add(Tag(LexToString(Project.Conflicts), TEXT("warn")));
		Items.Add(BtnOf(FString(TEXT("tab:")) + Item.Id, Content, Style::Below(745) ? FString() : FString(Item.Icon), Active == Item.Id ? TEXT("on") : TEXT("off"), {}, !IsOpen()));
	}
	const FWidget Bar = Strip(Items, 43, 2, FMargin(9, 5, 9, 0), TEXT("#1a1c20"), TEXT("edge"), FMargin(0, 0, 0, 1));
	Place(Bar, TEXT("tabs"));
	return Bar;
}

FWidget FWindow::Title()
{
	if (Guest) return Guest->Part(TEXT("title"));
	const auto Version = FEngineVersion::Current();
	const FString Where = FString::Printf(TEXT("UNREAL ENGINE %d.%d  /  %s"), Version.GetMajor(), Version.GetMinor(), *FString(FApp::GetProjectName()).ToUpper());
	FItems Items;
	for (const TCHAR* Name : {TEXT("File"), TEXT("Edit"), TEXT("View"), TEXT("Tools"), TEXT("Help")})
		if (!Style::Below(745) || FCString::Strcmp(Name, TEXT("File")) == 0) Items.Add(Btn(FString(TEXT("menu:")) + Name, Name));
	Items.Add(Grow());
	if (!Style::Below(945)) Items.Add(Text(Where, TEXT("mute tiny")));
	Items.Add(Sep());
	const FWidget Link = BtnOf(TEXT("toResearch"), Style::Below(480) ? FItems() : FItems{Text(TEXT("Research"))}, TEXT("book"), TEXT("clear doc"), TEXT("Open research document"));
	if (const auto Control = Link->GetMetaData<FControl>())
	{
		Control->Kind = TEXT("link");
		Control->Id.Reset();
		Control->Tip.Reset();
	}
	Items.Add(Link);
	return TitleBar(Items, SNew(SImage).Image(Style::Icon(TEXT("brand"), FVector2f(24, 24))));
}

FWidget FWindow::Toolbar()
{
	if (Guest) return Guest->Part(TEXT("toolbar"));
	const bool bOpen = IsOpen();
	const auto Short = [](const TCHAR* Name, float Width) { return Style::Below(Width) ? FString() : FString(Name); };
	const FString Name = bOpen ? Project.Title + TEXT(".db") : TEXT("No project");
	FItems Items;
	if (Style::Below(945)) Items.Add(Btn(TEXT("left"), {}, TEXT("panel"), TEXT("clear"), TEXT("Database explorer")));
	Items.Append({BtnOf(TEXT("workspace"), {Clip(Text(Name, TEXT("bold"))), SNew(SImage).Image(Style::Icon(TEXT("down"))).ColorAndOpacity(Style::Color(TEXT("#6eb7fc")))},
			TEXT("db"), TEXT("where"), TEXT("Project settings")), Sep(),
		Btn(TEXT("openFile"), TEXT("Open .db"), TEXT("file"), TEXT("clear"), TEXT("Open existing SQLite file (Ctrl+O)")),
		Btn(TEXT("save"), Short(TEXT("Save draft"), 870), TEXT("save"), TEXT("clear"), TEXT("Save draft · Ctrl+S"), !bOpen),
		Btn(TEXT("undo"), {}, TEXT("undo"), TEXT("clear"), TEXT("Undo · Ctrl+Z"), !Project.bCanUndo),
		Btn(TEXT("redo"), {}, TEXT("redo"), TEXT("clear"), TEXT("Redo · Ctrl+Y"), !Project.bCanRedo), Sep(),
		Btn(TEXT("validate"), Short(TEXT("Validate"), 745), TEXT("valid"), TEXT("clear"), TEXT("Validate the draft"), !bOpen),
		Btn(TEXT("export"), Short(TEXT("Export"), 1100), TEXT("download"), TEXT("clear"), TEXT("Export database or SQL"), !bOpen), Grow()});
	const int32 Count = Project.Changes;
	if (!Style::Below(945) && bOpen)
		Items.Add(Row({Dot(Count ? TEXT("gold") : TEXT("green")), Text(Count ? FString::Printf(TEXT("%d draft change%s"), Count, Count == 1 ? TEXT("") : TEXT("s")) : TEXT("In sync"), TEXT("mute small"))}));
	FItems Review;
	if (!Style::Below(870)) Review.Add(Text(TEXT("Review changes")));
	if (Count) Review.Add(Tag(LexToString(Count), TEXT("warn")));
	Items.Add(BtnOf(TEXT("tab:sync"), Review, TEXT("fork"), TEXT("clear"), TEXT("Review changes"), !bOpen));
	Items.Add(Btn(TEXT("build"), Short(TEXT("Build"), 745), TEXT("play"), TEXT("primary"), TEXT("Build the shipped catalog"), !bOpen));
	if (Style::Below(745)) Items.Add(Btn(TEXT("right"), {}, TEXT("details"), TEXT("clear"), TEXT("Show details")));
	return ToolBar(Items);
}

FWidget FWindow::Tabs()
{
	if (Guest) return Guest->Part(TEXT("tabs"));
	TArray<FString> Ids;
	for (const FTabInfo& Item : TabList) Ids.Add(Item.Id);
	return TabBar(Ids, Tab == TEXT("json") ? TEXT("data") : Tab);
}

FWidget FWindow::ExplorerPanel(const FWidget& Search, const FWidget& Add, const FWidget& Objects, const FItems& Base) const
{
	FFlex Bar, Under, Over;
	Bar.bColumn = Under.bColumn = Over.bColumn = true;
	Bar.Align = Under.Align = Over.Align = EAlign::Stretch;
	Bar.Pad = FMargin(10, 0, 10, 4);
	Under.Gap = 0;
	Under.Pad = FMargin(14, 13);
	Under.Back = Style::Box(TEXT("pane"));
	Over.Pad = FMargin(0, 1, 0, 0);
	Over.Back = Style::Box(TEXT("line"));
	const FWidget New = Flex({Add}, Bar), Box = Flex(Base, Under);
	Place(New, TEXT("bar"));
	Place(Box, TEXT("small"));
	return Col({PanelHead(TEXT("Database explorer"), TEXT("db"), TEXT("left")), Window::Pad(FMargin(10), Search), New, Grow(Objects), Flex({Box}, Over)}, 0);
}

FWidget FWindow::Explorer()
{
	if (Guest) return Guest->Part(TEXT("explorer"));
	const auto Line = [](const TCHAR* Name, const FWidget& Value)
	{
		FFlex Shape;
		Shape.Justify = EJustify::Between;
		Shape.Min = FVector2f(0, 23);
		return Flex({Text(Name, TEXT("mute small")), Value}, Shape);
	};
	return ExplorerPanel(Window::Find(TEXT("#treeFind"), TEXT("Find an object"), TreeSearch), Btn(TEXT("newTable"), TEXT("New table"), TEXT("plus"), TEXT(""), {}, !IsOpen()),
		Live(TEXT("tree"), [this] { return Tree(); }), {Line(TEXT("Source"), Small(!IsOpen() ? TEXT("None") : Project.bDraft ? TEXT("Local draft") : TEXT("Published"))),
		Line(TEXT("Last build"), Row({Ic(TEXT("valid"), Project.Build.IsEmpty() ? TEXT("mute") : Project.bBuilt ? TEXT("green") : TEXT("gold")), Small(Project.Build.IsEmpty() ? FString(TEXT("Not built")) : TEXT("Revision ") + Project.Build)})),
		Window::Pad(FMargin(0, 8, 0, 0), Btn(TEXT("workspace"), TEXT("Project settings"), TEXT("gear")))});
}

FWidget FWindow::Tree()
{
	struct FObject { FString Id; int32 Count = -1; bool bTable = false; };
	struct FGroup { const TCHAR* Name; const TCHAR* Icon; const TCHAR* Color; TArray<FObject> Items; };
	FGroup Groups[] = {{TEXT("Tables"), TEXT("table"), TEXT("blue"), {}}, {TEXT("Views"), TEXT("eye"), TEXT("violet"), {}}, {TEXT("Queries"), TEXT("code"), TEXT("green"), {}},
		{TEXT("Commands"), TEXT("play"), TEXT("gold"), {}}, {TEXT("Migrations"), TEXT("history"), TEXT("gold"), {}}};
	for (const FTableInfo& Item : Project.Tables) Groups[0].Items.Add({Item.Name, Item.Rows, true});
	for (const FViewInfo& Item : Project.Views) Groups[1].Items.Add({Item.Name});
	for (const FQueryInfo& Item : Project.Queries) Groups[Item.bCommand ? 3 : 2].Items.Add({Item.Id});
	for (const FString& Id : Project.Migrations) Groups[4].Items.Add({Id});

	struct FLine { FString Branch, Icon, Color; FObject Object; int32 Total = 0; bool bShut = false, bChosen = false; };
	const auto Lines = MakeShared<TArray<FLine>>();
	const FString Shown = Tab == TEXT("schema") ? SchemaTable : Tab == TEXT("net") ? PolicyTable : Tab == TEXT("query") || Tab == TEXT("bp") ? Query
		: Tab == TEXT("data") || Tab == TEXT("json") ? Table : Tab == TEXT("migration") ? Recall(TEXT("migration"), Project.Migrations.IsEmpty() ? FString() : Project.Migrations.Last()) : FString();
	for (const FGroup& Group : Groups)
	{
		const auto Hit = [this](const FObject& Item) { return TreeSearch.IsEmpty() || Item.Id.Contains(TreeSearch); };
		if (!Group.Items.ContainsByPredicate(Hit)) continue;
		const bool bShut = TreeSearch.IsEmpty() && Recall(FString(TEXT("branch ")) + Group.Name) == TEXT("shut");
		Lines->Add({Group.Name, {}, {}, {}, Group.Items.Num(), bShut});
		if (bShut) continue;
		for (const FObject& Item : Group.Items)
		{
			if (!Hit(Item)) continue;
			Lines->Add({{}, Group.Icon, Group.Color, Item, 0, false, !Shown.IsEmpty() && Shown == Item.Id});
		}
	}
	if (Lines->IsEmpty()) return Blank(IsOpen() ? TEXT("No matching objects") : IsBusy() ? TEXT("") : TEXT("No project is open"));
	return List(TEXT("tree"), Lines->Num(), [Lines](int32 Index) -> FWidget
	{
		const FLine& Line = (*Lines)[Index];
		FItems Items;
		if (!Line.Branch.IsEmpty())
			Items.Add(Grow(BtnOf(TEXT("branch:") + Line.Branch, {Text(Line.Branch), Grow(), Inked(TEXT("#98a5b3"), {Text(LexToString(Line.Total), TEXT("tiny mono"))})},
				Line.bShut ? TEXT("right") : TEXT("down"), TEXT("clear branch"))));
		else
		{
			FItems Content = {Ic(Line.Icon, Line.Color, 15), Clip(Text(Line.Object.Id)), Grow()};
			if (Line.Object.Count >= 0) Content.Add(Inked(Line.bChosen ? TEXT("#a9d6ff") : TEXT("#98a5b3"), {Text(LexToString(Line.Object.Count), TEXT("tiny mono"))}));
			const FWidget Name = BtnOf(TEXT("open:") + Line.Object.Id, Content, {}, Line.bChosen ? TEXT("clear chosen") : TEXT("clear"), Line.Object.Id);
			Items.Add(Grow(Line.Object.bTable ? WithMenu(Name, TEXT("tableMenu:") + Line.Object.Id) : Name));
			if (Line.Object.bTable) Items.Add(Fixed(BtnOf(TEXT("tableMenu:") + Line.Object.Id, {}, TEXT("down"), TEXT("clear faint"), TEXT("Table actions · ") + Line.Object.Id), 28));
		}
		const FWidget Widget = Row(Items, 1);
		Place(Widget, TEXT("tree"));
		const bool bLast = Index == Lines->Num() - 1;
		return Window::Pad(FMargin(7, Index == 0 ? 4 : Line.Branch.IsEmpty() ? 0 : 6, 7, bLast ? 15 : 0), Widget);
	});
}

FWidget FWindow::StatusBar()
{
	if (Guest) return Guest->Part(TEXT("status"));
	if (Publication == EPublication::WaitingForEdits)
		return StatusLine({Dot(TEXT("gold")), Clip(Text(TEXT("New project changes. Finish or discard your edits to refresh."), TEXT("small")))}, {});
	FString Path = Project.Title + TEXT(" / ");
	if (Tab == TEXT("data")) Path += Table;
	else if (Tab == TEXT("json")) Path += Table + TEXT(" / ") + Recall(TEXT("json column"));
	else for (const FTabInfo& Item : TabList) if (Tab == Item.Id) Path += Item.Name;
	return StatusLine({Row({Dot(IsOpen() ? TEXT("green") : TEXT("gold")), Text(TEXT("SQLite ") + (Project.SQLite.IsEmpty() ? TEXT("not loaded") : Project.SQLite), TEXT("small"))}), Sep(),
		Clip(Small(!IsOpen() ? FString(IsBusy() ? TEXT("Opening…") : TEXT("No project")) : (Project.Changes ? TEXT("Draft · ") : TEXT("Published files · ")) + ShortPath(Bench.GetSourceDirectory())))}, IsOpen() && !Style::Below(945) ? Path : FString());
}

FWidget FWindow::StatusLine(const FItems& Items, const FString& Place) const
{
	const bool bShort = Style::Below(480);
	FItems All = {Btn(TEXT("left"), bShort ? FString() : FString(TEXT("Explorer")), TEXT("panel"), TEXT("clear"), TEXT("Toggle explorer"))};
	All.Append(Items);
	All.Add(Grow());
	if (!Place.IsEmpty()) All.Add(Clip(Small(Place)));
	All.Add(Btn(TEXT("right"), bShort ? FString() : FString(TEXT("Details")), TEXT("details"), TEXT("clear"), TEXT("Toggle details")));
	FFlex Shape;
	Shape.Ink = Style::Color(TEXT("#aab1bd"));
	Shape.Gap = Style::Below(745) ? 5 : 12;
	Shape.Pad = FMargin(12, 0);
	Shape.Min = FVector2f(0, 28);
	Shape.Max = FVector2f(1e6f, 28);
	Shape.Back = Style::Box(TEXT("#222529"));
	FFlex Outer;
	Outer.bColumn = true;
	Outer.Align = EAlign::Stretch;
	Outer.Pad = FMargin(0, 2, 0, 0);
	Outer.Back = Style::Box(TEXT("#111318"));
	const FWidget Bar = Flex({Flex(All, Shape)}, Outer);
	Window::Place(Bar, TEXT("foot"));
	return Bar;
}

FWidget FWindow::WorkArea()
{
	if (!IsOpen()) return IsBusy() ? None() : NoProject();
	const auto Current = Screen();
	return Col({Live(TEXT("tools"), [this] { const FItems Items = Screen()->Tools(); return Items.IsEmpty() ? None() : Window::Tools(Items); }),
		Grow(Live(TEXT("body"), [this] { return Screen()->Body(); })),
		Live(TEXT("foot"), [this] { const FItems Items = Screen()->Foot(); return Items.IsEmpty() ? None() : Window::Foot(Items); })}, 0);
}

FWidget FWindow::DetailsPanel()
{
	if (!IsOpen()) return PanelHead(TEXT("Details"), TEXT("gear"), TEXT("right"));
	const FPanel Panel = Screen()->Details();
	return Window::Details(Panel.Title.IsEmpty() ? TEXT("Details") : Panel.Title, Panel.Body, Panel.Bottom);
}

FWidget FWindow::NoProject()
{
	const FString Problem = Recall(TEXT("problem"), TEXT("Open a SQL project to start."));
	if (Project.bPending) return Blank(Problem, {Btn(TEXT("recover"), TEXT("Recover publication…"), TEXT("history"), TEXT("primary")), Btn(TEXT("openProject"), TEXT("Open SQL project…"), TEXT("book"), TEXT(""))});
	return Blank(Problem, {Btn(TEXT("openProject"), TEXT("Open SQL project…"), TEXT("book"), TEXT("primary")), Btn(TEXT("newProject"), TEXT("New SQL project…"), TEXT("db"), TEXT(""))});
}
}
