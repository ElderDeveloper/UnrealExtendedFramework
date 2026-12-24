// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Layout/ArrangedChildren.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Window/ESQLWindowCanvas.h"
#include "Widgets/Layout/SBox.h"
#include "Window/ESQLWindowGrid.h"

namespace ESQL::Window::KitTests
{
namespace
{
	/** Every part of the kit on one page. It notes what the controls report. */
	class FKitScreen final : public IScreen
	{
	public:
		using IScreen::IScreen;
		static inline TArray<FString> Heard;
		static inline int32 Clicks = 0;
		static inline bool bBlock = false;

		virtual FItems Tools() override
		{
			return {Ic(TEXT("table"), TEXT("blue")), Clip(Text(TEXT("mission"), TEXT("title"))), Tag(TEXT("16")), Sep(), Btn(TEXT("add"), TEXT("Add row"), TEXT("plus"), TEXT("primary")),
				Btn(TEXT("copy"), {}, TEXT("copy"), TEXT("clear"), TEXT("Duplicate selected row")), Btn(TEXT("plain"), TEXT("Edit table"), TEXT("edit"), TEXT("")),
				Seg({Btn(TEXT("showGraph"), TEXT("Diagram"), TEXT("schema"), TEXT("active")), Btn(TEXT("showSql"), TEXT("DDL"), TEXT("code"))}), Grow(), Window::Find(TEXT("#gridFind"), TEXT("Filter rows")),
				Btn(TEXT("off"), {}, TEXT("undo"), TEXT("clear"), TEXT("Cannot be used"), true)};
		}

		virtual FWidget Body() override
		{
			FInput Named;
			Named.Label = TEXT("Difficulty");
			FInput Off;
			Off.bDisabled = true;
			TArray<FOption> Many;
			for (int32 I = 0; I < 3000; ++I) Many.Add({FString::Printf(TEXT("row_%d"), I)});
			return Page(TEXT("kit"), {
				Brow(TEXT("FROM"), {Select(TEXT("bind:kind"), {{TEXT("easy"), TEXT("Easy")}, {TEXT("hard"), TEXT("Hard")}, {TEXT("elite"), TEXT("Elite")}}, TEXT("hard"), Named), Tag(TEXT("mission AS m"), TEXT("info")),
					Check(TEXT("proj:title"), TEXT("title"), true), Check(TEXT("proj:region"), TEXT("region"), false), Check(TEXT("proj:fixed"), TEXT("fixed"), true, Off), Check(TEXT("proj:none"), TEXT("none"), false, Off)}),
				Row({Select(TEXT("bind:many"), Many, TEXT("row_2500")), Btn(TEXT("bad"), TEXT("Delete"), TEXT("trash"), TEXT("danger")), Btn(TEXT("red"), TEXT("Drop"), TEXT("trash"), TEXT("clear red")), Pill(TEXT("json:1"), TEXT("1 item"))}),
				Row({Tag(TEXT("Plain")), Tag(TEXT("Passed"), TEXT("ok")), Tag(TEXT("Careful"), TEXT("warn")), Tag(TEXT("Broken"), TEXT("bad")), Dot(TEXT("green")), Mute(TEXT("In sync"))}),
				Notice(TEXT("Receive a baseline at one consistent revision.")), Notice(TEXT("This would violate two references. Update the linked records first, then delete the row. A longer text goes to the next line when the window is too narrow for it, and the box grows with it."), TEXT("warn")),
				Card({Text(TEXT("Visible state"), TEXT("h3")), Tag(TEXT("Preview"), TEXT("info"))}, {SimpleGrid({TEXT("Relation"), TEXT("Key"), TEXT("Value")}, {{TEXT("crew_state"), TEXT("orion"), 6}, {TEXT("progress"), TEXT("beacon"), FCell::Null()}})}),
				Pre(TEXT("SELECT id, title\nFROM mission;")), TextArea(TEXT("#note"), TEXT("Line one\nLine two"), 2), Text(TEXT("Heading"), TEXT("h2")), P(TEXT("A paragraph."), TEXT("mute small"))});
		}

		virtual FItems Foot() override { return {Small(TEXT("16 of 16 rows")), Grow(), Btn(TEXT("ddl"), TEXT("SQL"), TEXT("file"))}; }

		virtual FPanel Details() override
		{
			FInput Mono;
			Mono.Class = TEXT("mono");
			return {TEXT("Row details"), {Section(TEXT("Properties"), {Field(TEXT("Title"), Input(TEXT("record:title"), TEXT("Light the beacon"))), Field(TEXT("Reward"), Number(TEXT("record:reward"), TEXT("120"))),
					Field(TEXT("Region"), Select(TEXT("record:region"), {{TEXT("dusk"), TEXT("dusk · Dusk Valley")}, {TEXT("frost"), TEXT("frost · Frost Basin")}}, TEXT("dusk"))), Field(TEXT("Repeatable"), Check(TEXT("record:repeatable"), {}, true)),
					Field(TEXT("objectives"), LinkRow(TEXT("jsonField:objectives"), TEXT("1 item"), TEXT("json"))), Field(TEXT("Storage"), Tag(TEXT("Catalog")))}),
				Section(TEXT("Relationships"), {Btn(TEXT("refs"), TEXT("Find references"), TEXT("link"), TEXT("")), Btn(TEXT("rowSchema"), TEXT("View schema"), TEXT("schema"))}, false)},
				RowActions({Btn(TEXT("discardRow"), TEXT("Reset"), TEXT("undo")), Btn(TEXT("applyRecord"), TEXT("Apply row"), TEXT("check"), TEXT("primary"), {}, true)})};
		}

		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) override
		{
			Heard.Add(TEXT("act ") + Name + TEXT("|") + Key + TEXT("|") + Sub);
			if (Name == TEXT("add")) { ++Clicks; W.Redraw(); return true; }
			if (Name == TEXT("bad")) { W.Modal(TEXT("Delete?"), {P(TEXT("Really?")), Input(TEXT("#why"), {}), ModalBtns(TEXT("sure"), TEXT("Delete"))}); return true; }
			if (Name == TEXT("sure")) { W.Fail(TEXT("It is still used.")); return true; }
			return Name != TEXT("tab");
		}
		virtual void OnInput(const FString& Id, const FString& Value) override { Heard.Add(TEXT("input ") + Id + TEXT("=") + Value); }
		virtual void OnChange(const FString& Id, const FString& Value) override
		{
			Heard.Add(TEXT("change ") + Id + TEXT("=") + Value);
			if (Id == TEXT("#note")) W.Redraw();
		}
		virtual bool CanLeave(const FString& Command) override { if (bBlock) Heard.Add(TEXT("stay ") + Command); return !bBlock; }
	};

	/** 100,000 rows, of which only the visible ones exist. */
	class FGridScreen final : public IScreen
	{
	public:
		using IScreen::IScreen;
		static inline int32 Selected = 0, Made = 0;
		static inline FString Last;

		virtual FWidget Body() override
		{
			FGrid Data;
			Data.Id = TEXT("#grid");
			Data.Rows = 100000;
			Data.bClick = true;
			for (const TCHAR* Name : {TEXT("id"), TEXT("title"), TEXT("reward"), TEXT("done")})
				Data.Columns.Add({Name, {Text(Name, TEXT("h4"))}, FString(Name) + TEXT(" · TEXT"), FCString::Strcmp(Name, TEXT("reward")) == 0, true});
			Data.Selected = [](int32 Index) { return Index == Selected; };
			Data.Number = [](int32 Index) { return Text(LexToString(Index + 1), TEXT("mono small")); };
			Data.Cell = [](int32 Index, int32 Column) -> FWidget
			{
				++Made;
				if (Column == 3) return Pill(FString::Printf(TEXT("jsonCell:%d"), Index), TEXT("1 item"));
				return Text(FString::Printf(TEXT("cell %d %d"), Index, Column), Column == 1 ? TEXT("bold") : TEXT("mono"));
			};
			return Grid(Data);
		}

		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) override
		{
			if (Name == TEXT("row")) Selected = FCString::Atoi(*Key);
			Last = Name + TEXT(":") + Key + TEXT(":") + Sub;
			return Name != TEXT("tab");
		}
	};

	/** Two nodes and a wire, larger than the view. */
	class FCanvasScreen final : public IScreen
	{
	public:
		using IScreen::IScreen;
		static inline FString Last;
		static inline FVector2f At = FVector2f(340, 62);
		static inline float Scale = 1;

		virtual FWidget Body() override
		{
			FCanvas Data;
			Data.Id = TEXT("#diagram");
			Data.Scale = Scale;
			Data.Size = FVector2f(1500, 1400);
			const auto Lines = [](const TCHAR* Table, std::initializer_list<const TCHAR*> Names)
			{
				TArray<FWidget> Result;
				for (const TCHAR* Name : Names)
					Result.Add(Slot(FString::Printf(TEXT("col:%s:%s"), Table, Name), {Ic(TEXT("key"), TEXT("gold"), 13), Clip(Text(Name)), Grow(), Text(TEXT("TEXT"), TEXT("mono mute"))}, {}, Result.IsEmpty()));
				return Result;
			};
			const auto Head = [](const TCHAR* Name) { return FItems{Ic(TEXT("table")), Clip(Text(Name, TEXT("bold"))), Grow(), Tag(TEXT("Catalog")), Btn(FString(TEXT("editTable:")) + Name, {}, TEXT("edit"), TEXT("clear"), TEXT("Edit"))}; };
			FNode Region, Mission, Far;
			Region.Id = TEXT("region"); Region.At = FVector2f(24, 32); Region.Head = Head(TEXT("region")); Region.Slots = Lines(TEXT("region"), {TEXT("id"), TEXT("name")}); Region.Act = TEXT("col:region:id");
			Mission.Id = TEXT("mission"); Mission.At = At; Mission.Head = Head(TEXT("mission")); Mission.Slots = Lines(TEXT("mission"), {TEXT("id"), TEXT("title"), TEXT("region")}); Mission.bPick = true;
			Far.Id = TEXT("far"); Far.At = FVector2f(1200, 1250); Far.Head = Head(TEXT("far")); Far.Slots = Lines(TEXT("far"), {TEXT("id")});
			Data.Nodes = {Region, Mission, Far};
			Data.Wires = []
			{
				const FVector2f From(244, 81), To = At + FVector2f(0, 105);
				const float Half = (To.X - From.X) * .52f;
				return TArray<FWire>{{{From, From + FVector2f(Half, 0), To - FVector2f(Half, 0), To}, Style::Color(TEXT("#69baff")), 2, Style::Color(TEXT("#ffcb73")), Style::Color(TEXT("#6fbaff"))}};
			};
			Data.Moved = [](const FString& Id, FVector2f To) { if (Id == TEXT("mission")) At = To; };
			return Canvas(Data);
		}
		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) override { Last = Name + TEXT(":") + Key + TEXT(":") + Sub; return Name != TEXT("tab"); }
	};

	/** Puts a screen of the test in the place of a tab. */
	struct FScreenSwap
	{
		FString Tab;
		FScreenEntry::FMake Old;
		FScreenSwap(const TCHAR* In, FScreenEntry::FMake Make) : Tab(In), Old(FScreenEntry::All().FindRef(In)) { FScreenEntry::All().Add(Tab, MoveTemp(Make)); }
		~FScreenSwap() { FScreenEntry::All().Add(Tab, Old); }
	};

	void Picture(FDriver& Driver, const TCHAR* Name)
	{
		FString Out;
		if (FApp::CanEverRender() && FParse::Value(FCommandLine::Get(), TEXT("-ESQLOut="), Out)) Driver.Shot(Out / Name + TEXT(".png"));
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowKitTest, "UnrealExtendedSQL.Window.Kit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowKitTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::KitTests;
	const FScreenSwap Swap(TEXT("pie"), [](FWindow& W) { return MakeShared<FKitScreen>(W); });
	const FProjectCopy Project;
	FDriver D(Project);
	auto& Heard = FKitScreen::Heard;
	const auto Said = [&Heard](const TCHAR* Text) { return Heard.Contains(FString(Text)); };
	FKitScreen::bBlock = false;
	if (!TestTrue(TEXT("Open the page. ") + D.Error(), D.Click(TEXT("tab:pie")) && D.Has(TEXT("proj:title")))) return false;
	Picture(D, TEXT("kit"));
	// Slate cuts a text, and writes the dots, only where a clip area of its own ends.
	TestTrue(TEXT("A long text stays in its box"), Text(TEXT("A long name"))->GetClipping() == EWidgetClipping::OnDemand);

	Heard.Reset();
	TestTrue(TEXT("A click arrives once"), D.Click(TEXT("json:1")) && Heard.Num() == 1 && Said(TEXT("act json|1|")));
	TestFalse(TEXT("A disabled button cannot be clicked"), D.Click(TEXT("off")));
	TestTrue(TEXT("It says so"), D.Error().Contains(TEXT("disabled")));

	Heard.Reset();
	TestTrue(TEXT("Tick"), D.Click(TEXT("proj:region")) && D.Value(TEXT("proj:region")) == TEXT("true"));
	TestTrue(TEXT("A tick reports input and change"), Heard.Num() == 2 && Said(TEXT("input proj:region=true")) && Said(TEXT("change proj:region=true")));

	Heard.Reset();
	TestTrue(TEXT("Pick by text. ") + D.Error(), D.Pick(TEXT("bind:kind"), TEXT("Elite")) && D.Value(TEXT("bind:kind")) == TEXT("elite"));
	TestTrue(TEXT("A choice reports its value"), Said(TEXT("change bind:kind=elite")));
	TestTrue(TEXT("Pick from 3000 entries. ") + D.Error(), D.Pick(TEXT("bind:many"), TEXT("row_17")) && D.Value(TEXT("bind:many")) == TEXT("row_17"));
	TestTrue(TEXT("The keyboard stays on the select"), D.Focused() == TEXT("bind:many"));
	TestTrue(TEXT("Arrow keys change a closed select"), D.Key(TEXT("ArrowDown")) && D.Value(TEXT("bind:many")) == TEXT("row_18"));

	Heard.Reset();
	TestTrue(TEXT("Type. ") + D.Error(), D.Write(TEXT("record:title"), TEXT("Bö\"rn")) && D.Value(TEXT("record:title")) == TEXT("Bö\"rn"));
	TestTrue(TEXT("Every keystroke reports input"), Said(TEXT("input record:title=B")) && Said(TEXT("input record:title=Bö\"rn")) && !Said(TEXT("change record:title=Bö\"rn")));
	TestTrue(TEXT("Enter finishes the change once"), D.Key(TEXT("Enter")) && Heard.FilterByPredicate([](const FString& Item) { return Item.StartsWith(TEXT("change record:title")); }).Num() == 1);
	TestTrue(TEXT("Several lines"), D.Type(TEXT("#note"), TEXT("a\nb\nc")) && D.Value(TEXT("#note")) == TEXT("a\nb\nc"));
	TestTrue(TEXT("Letters do not enter a number"), D.Type(TEXT("record:reward"), TEXT("1x5")) && D.Value(TEXT("record:reward")) == TEXT("15"));
	TestTrue(TEXT("Arrow keys count"), D.Key(TEXT("ArrowUp")) && D.Value(TEXT("record:reward")) == TEXT("16"));

	// A redraw while somebody types keeps the keyboard, the text and the place in it.
	TestTrue(TEXT("Type into a field"), D.Write(TEXT("record:title"), TEXT("Half a wor")));
	D.Window().Redraw();
	D.Settle();
	TestEqual(TEXT("The text survives a redraw"), D.Value(TEXT("record:title")), FString(TEXT("Half a wor")));
	TestEqual(TEXT("The keyboard survives a redraw"), D.Focused(), FString(TEXT("record:title")));
	TestTrue(TEXT("Typing goes on at the end"), D.Key(TEXT("d")) && D.Value(TEXT("record:title")) == TEXT("Half a word"));
	TestEqual(TEXT("Other fields show the data again"), D.Value(TEXT("record:reward")), FString(TEXT("120")));

	// A click that ends the typing in a field arrives, although the finished change redraws the page.
	Heard.Reset();
	const int32 Before = FKitScreen::Clicks;
	TestTrue(TEXT("Type and click at once"), D.Write(TEXT("#note"), TEXT("typed")) && D.Click(TEXT("add")) && Said(TEXT("change #note=typed")));
	TestEqual(TEXT("The click arrived"), FKitScreen::Clicks, Before + 1);

	// A redraw shows the final layout at once, although wrapped texts change the height of everything under them.
	D.Resize(FIntPoint(1000, 960));
	const auto PlaceOf = [&D](const TCHAR* Id) { return FVector2f(D.Window().Find(Id)->Widget.Pin()->GetPaintSpaceGeometry().GetAbsolutePosition()); };
	const FVector2f Final = PlaceOf(TEXT("#note"));
	D.Window().Redraw();
	D.Frame();
	TestEqual(TEXT("The first frame after a redraw"), PlaceOf(TEXT("#note")).Y, Final.Y);
	D.Resize(FIntPoint(1600, 960));
	TestTrue(TEXT("The text was wrapped"), PlaceOf(TEXT("#note")).Y < Final.Y - 10);

	// Folds are remembered, and what is folded is not on the page.
	TestFalse(TEXT("A closed section hides its content"), D.Has(TEXT("refs")));
	const auto Sections = [&D] { int32 Count = 0; for (const auto& Item : D.List()) Count += Item->AsObject()->GetStringField(TEXT("kind")) == TEXT("section"); return Count; };
	TestEqual(TEXT("Both heads are listed"), Sections(), 2);

	// The dialog hides the page, shows errors in it, and gives the keyboard back.
	TestTrue(TEXT("Open a dialog"), D.Click(TEXT("bad")) && D.Has(TEXT("#why")) && !D.Has(TEXT("json:1")));
	Picture(D, TEXT("kit-dialog"));
	TestEqual(TEXT("Its first field has the keyboard"), D.Focused(), FString(TEXT("#why")));
	TestTrue(TEXT("An error appears in the dialog"), D.Click(TEXT("sure")) && D.Words(TEXT("modal")).Contains(TEXT("It is still used.")) && D.Window().Message() == TEXT("It is still used."));
	TestTrue(TEXT("Only the dialog is listed"), D.List().Num() == 4);
	TestTrue(TEXT("Escape closes it"), D.Key(TEXT("Escape")) && !D.Has(TEXT("#why")) && D.Has(TEXT("json:1")));
	TestEqual(TEXT("The button has the keyboard again"), D.Focused(), FString(TEXT("bad")));

	// A screen with unsaved input decides whether the user may leave.
	FKitScreen::bBlock = true;
	Heard.Reset();
	TestTrue(TEXT("Leaving is refused"), D.Click(TEXT("tab:data")) && D.Window().Tab == TEXT("pie") && Said(TEXT("stay tab:data")));
	FKitScreen::bBlock = false;
	TestTrue(TEXT("Then allowed"), D.Click(TEXT("tab:data")) && D.Window().Tab == TEXT("data"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowPaintTest, "UnrealExtendedSQL.Window.Paint", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** What only a picture would show. */
bool FESQLWindowPaintTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::KitTests;
	const auto Edge = [](const TCHAR* Fill, const TCHAR* Line) { return Style::Box(Fill, Line, 4)->OutlineSettings.Color.GetSpecifiedColor().ToFColor(true).ToHex(); };
	TestEqual(TEXT("A transparent border on a background, as in CSS"), Edge(TEXT("#193c34"), TEXT("#ffffff0a")), FString(TEXT("22443CFF")));
	TestEqual(TEXT("A border of its own color"), Edge(TEXT("#193c34"), TEXT("#484c53")), FString(TEXT("484C53FF")));
	TestEqual(TEXT("A border without a background"), Edge(TEXT("#0000"), TEXT("#ffffff0a")), FString(TEXT("FFFFFF0A")));
	TestTrue(TEXT("A long label ends in its own box"), Text(TEXT("mission"))->GetClipping() == EWidgetClipping::OnDemand);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowLayoutTest, "UnrealExtendedSQL.Window.Layout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESQLWindowLayoutTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	// Whole pixels never take room that a child needs. A dialog would show a scroll bar for half a pixel.
	for (const bool bColumn : {false, true})
	{
		FFlex Shape;
		Shape.bColumn = bColumn;
		const auto Line = Flex({SNew(SBox).WidthOverride(60.4f).HeightOverride(94.4f)}, Shape);
		Line->SlatePrepass(1);
		FArrangedChildren Out(EVisibility::Visible);
		Line->ArrangeChildren(FGeometry::MakeRoot(FVector2f(60.4f, 94.4f), FSlateLayoutTransform()), Out);
		const FVector2f Size = Out.Num() ? FVector2f(Out[0].Geometry.GetLocalSize()) : FVector2f::ZeroVector;
		TestTrue(FString::Printf(TEXT("The child has its size: %s"), *Size.ToString()), Size.X > 60.39f && Size.Y > 94.39f);
	}
	// A path that is one long word breaks and does not run under its neighbour.
	const auto Path = P(TEXT("season_missions_of_every_region_and_pilot.contract.json"), TEXT("mono small"));
	StaticCastSharedRef<STextBlock>(Path)->SetWrapTextAt(120);
	Path->SlatePrepass(1);
	TestTrue(FString::Printf(TEXT("A long word breaks: %s"), *Path->GetDesiredSize().ToString()), Path->GetDesiredSize().X < 125 && Path->GetDesiredSize().Y > 40);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowGridTest, "UnrealExtendedSQL.Window.Grid", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowGridTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::KitTests;
	const FScreenSwap Swap(TEXT("pie"), [](FWindow& W) { return MakeShared<FGridScreen>(W); });
	const FProjectCopy Project;
	FDriver D(Project);
	FGridScreen::Made = FGridScreen::Selected = 0;
	const double Start = FPlatformTime::Seconds();
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:pie")) && D.Has(TEXT("row:0")))) return false;
	AddInfo(FString::Printf(TEXT("100,000 rows open in %.0f ms with %d cells"), (FPlatformTime::Seconds() - Start) * 1000, FGridScreen::Made));
	TestTrue(TEXT("Only visible rows exist"), FGridScreen::Made < 2000);
	Picture(D, TEXT("grid"));
	TestTrue(TEXT("Click a row"), D.Click(TEXT("row:3")) && FGridScreen::Selected == 3 && FGridScreen::Last.StartsWith(TEXT("row:3:")));
	TestEqual(TEXT("The table has the keyboard"), D.Focused(), FString(TEXT("#grid")));
	TestTrue(TEXT("A double click opens"), D.Click(TEXT("row:4"), true) && FGridScreen::Last.StartsWith(TEXT("openRow:4:")));
	TestTrue(TEXT("A button in a cell is not a click on the row"), D.Click(TEXT("jsonCell:5")) && FGridScreen::Last == TEXT("jsonCell:5:") && FGridScreen::Selected == 4);
	TestTrue(TEXT("Sort"), D.Click(TEXT("sort:reward")) && FGridScreen::Last == TEXT("sort:reward:"));
	ShowRow(D.Root(), TEXT("#grid"), 77777);
	D.Settle();
	TestTrue(TEXT("A far row comes into view"), D.Window().Find(TEXT("row:77777")).IsValid() && !D.Window().Find(TEXT("row:3")).IsValid());
	D.Window().Redraw();
	D.Settle();
	TestTrue(TEXT("A redraw keeps the place"), D.Window().Find(TEXT("row:77777")).IsValid());
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowCanvasTest, "UnrealExtendedSQL.Window.Canvas", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowCanvasTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::KitTests;
	const FScreenSwap Swap(TEXT("pie"), [](FWindow& W) { return MakeShared<FCanvasScreen>(W); });
	const FProjectCopy Project;
	FDriver D(Project);
	auto& Last = FCanvasScreen::Last;
	auto& At = FCanvasScreen::At;
	At = FVector2f(340, 62);
	FCanvasScreen::Scale = 1;
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:pie")) && D.Has(TEXT("drag:mission")))) return false;
	Picture(D, TEXT("canvas"));
	TestTrue(TEXT("Click a line"), D.Click(TEXT("col:mission:title")) && Last == TEXT("col:mission:title"));
	TestTrue(TEXT("Click a button in a head"), D.Click(TEXT("editTable:mission")) && Last == TEXT("editTable:mission:"));
	TestTrue(TEXT("Drag a node by its middle does nothing"), D.Drag(TEXT("drag:mission"), FVector2f(50, 0)) && At == FVector2f(340, 62));
	TestTrue(TEXT("Drag a node by its head. ") + D.Error(), D.Drag(TEXT("drag:mission"), FVector2f(60, 40), FVector2f(60, 17)) && At.Equals(FVector2f(400, 102), 1.f));
	TestTrue(TEXT("A click on a head is no drag"), D.Drag(TEXT("drag:region"), FVector2f(0, 0), FVector2f(60, 17)) && Last == TEXT("col:region:id"));
	TestTrue(TEXT("Drag stops at the edge"), D.Drag(TEXT("drag:mission"), FVector2f(-900, -600), FVector2f(60, 17)) && At.IsNearlyZero());
	TestTrue(TEXT("A far node is scrolled into view. ") + D.Error(), D.Click(TEXT("col:far:id")) && Last == TEXT("col:far:id"));
	D.Window().Redraw();
	D.Settle();
	Picture(D, TEXT("canvas-far"));
	FVector2f Before = FVector2f(D.Window().Find(TEXT("drag:far"))->Widget.Pin()->GetPaintSpaceGeometry().GetAbsolutePosition());
	TestTrue(TEXT("A redraw keeps the place"), Before.X > 0 && Before.X < 1282);
	FCanvasScreen::Scale = .5f;
	D.Window().Redraw();
	D.Settle();
	Picture(D, TEXT("canvas-half"));
	TestTrue(TEXT("Half as large"), FMath::IsNearlyEqual(D.Window().Find(TEXT("drag:far"))->Widget.Pin()->GetPaintSpaceGeometry().GetAbsoluteSize().X, 110, 1));
	At = FVector2f(340, 62);
	D.Window().Redraw();
	D.Settle();
	TestTrue(TEXT("Dragging follows the pointer at any scale. ") + D.Error(), D.Drag(TEXT("drag:mission"), FVector2f(60, 40), FVector2f(60, 17)) && At.Equals(FVector2f(460, 142), 2.f));
	return !HasAnyErrors();
}

#endif
