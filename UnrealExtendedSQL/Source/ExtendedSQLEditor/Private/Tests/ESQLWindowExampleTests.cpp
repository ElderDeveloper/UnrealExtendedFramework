// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Window/ESQLWindowGrid.h"

/** A complete small screen and its test, to copy from: a table, a form with unsaved input, a real edit. */
namespace ESQL::Window::ExampleTests
{
namespace
{
	class FExampleScreen final : public IScreen
	{
	public:
		using IScreen::IScreen;

		virtual void Opened() override { Load(); }
		virtual void Reset() override { Page.Reset(); Row = 0; }

		virtual FItems Tools() override
		{
			return {Ic(TEXT("table"), TEXT("blue")), Clip(Text(TEXT("region"), TEXT("title"))), Tag(LexToString(Rows().Num())), Grow(), Btn(TEXT("exReload"), TEXT("Reload"), TEXT("undo"))};
		}

		virtual FWidget Body() override
		{
			FGrid Data;
			Data.Id = TEXT("#exGrid");
			Data.Rows = Rows().Num();
			Data.bClick = true;
			for (const FString& Name : Columns()) Data.Columns.Add({Name, {Text(Name, TEXT("h4"))}, Name});
			Data.Selected = [this](int32 Index) { return Index == Row; };
			Data.Cell = [this](int32 Index, int32 Column) -> FWidget { return Text(Str(*At(Index, Column), TEXT("value"))); };
			return Grid(Data);
		}

		virtual FItems Foot() override { return {Small(FString::Printf(TEXT("%d rows"), Rows().Num()))}; }

		virtual FPanel Details() override
		{
			if (Rows().IsEmpty()) return {TEXT("Row details"), {Blank(TEXT("No rows to inspect."))}};
			return {TEXT("Row details"), {Section(TEXT("Properties"), {Field(TEXT("Name"), Input(TEXT("record:name"), Str(*At(Row, 1), TEXT("value"))))})},
				RowActions({Btn(TEXT("discardRow"), TEXT("Reset"), TEXT("undo")), Btn(TEXT("applyRecord"), TEXT("Apply row"), TEXT("check"), TEXT("primary"), {}, true)})};
		}

		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) override
		{
			if (Name == TEXT("exReload")) { Load(); W.Redraw(); return true; }
			if (W.Tab != TEXT("pie")) return false; // Rows of other tabs are not ours.
			if (Name == TEXT("row"))
			{
				if (!CanLeave(TEXT("row:") + Key)) return true;
				Row = FCString::Atoi(*Key);
				W.RedrawPart(TEXT("details"));
				return true;
			}
			if (Name == TEXT("discardRow")) { W.SetValue(TEXT("record:name"), Str(*At(Row, 1), TEXT("value"))); W.SetDisabled(TEXT("applyRecord"), true); return true; }
			if (Name == TEXT("applyRecord")) { Apply(); return true; }
			if (Name == TEXT("rowKeep") || Name == TEXT("rowDiscard"))
			{
				if (Name == TEXT("rowKeep") ? !Apply() : !Act(TEXT("discardRow"), {}, {})) return true;
				W.CloseModal();
				W.Dispatch(Next);
				return true;
			}
			return false;
		}

		virtual void OnInput(const FString& Id, const FString&) override { if (Id == TEXT("record:name")) W.SetDisabled(TEXT("applyRecord"), !Pending()); }

		virtual bool OnKey(const FKeyEvent& Event, const FString& Id) override
		{
			if (Id != TEXT("record:name") || Event.GetKey() != EKeys::Enter) return false;
			Apply();
			return true;
		}

		virtual bool CanLeave(const FString& Command) override
		{
			if (!Pending()) return true;
			if (Command == TEXT("save")) return Apply();
			Next = Command;
			W.Modal(TEXT("Keep your row edits?"), {P(TEXT("You changed fields in region. Apply the row before leaving or discard the edits.")),
				Wrap({Btn(TEXT("dismiss"), TEXT("Stay")), Btn(TEXT("rowDiscard"), TEXT("Discard edits")), Btn(TEXT("rowKeep"), TEXT("Apply and continue"), TEXT("check"), TEXT("primary"))})});
			return false;
		}

	private:
		TSharedPtr<FJsonObject> Page;
		int32 Row = 0;
		FString Next;

		void Load() { Page = W.Call(TEXT("page"), Json({{TEXT("table"), TEXT("region")}, {TEXT("limit"), 100}})); }
		const FCells& Rows() const { static const FCells None; return Page ? Items(*Page, TEXT("rows")) : None; }
		TArray<FString> Columns() const { return Page ? Strings(*Page, TEXT("columns")) : TArray<FString>(); }
		TSharedPtr<FJsonObject> At(int32 Index, int32 Column) const { return Rows()[Index]->AsArray()[Column]->AsObject(); }
		bool Pending() const { return !Rows().IsEmpty() && W.Find(TEXT("record:name")) && W.Value(TEXT("record:name")) != Str(*At(Row, 1), TEXT("value")); }

		bool Apply()
		{
			const auto Reply = W.Call(TEXT("row_apply"), Json({{TEXT("table"), TEXT("region")}, {TEXT("op"), TEXT("update")}, {TEXT("limit"), 100}, {TEXT("key"), FCells{Rows()[Row]->AsArray()[0]}},
				{TEXT("expected"), Json({{TEXT("name"), At(Row, 1).ToSharedRef()}})}, {TEXT("values"), Json({{TEXT("name"), Cell(TEXT("text"), W.Value(TEXT("record:name")))}})}}));
			if (!Reply) return false; // The window has shown the error.
			Page = Reply;
			W.Redraw();
			W.Tell(TEXT("Applied row to region."));
			return true;
		}
	};
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowExampleTest, "UnrealExtendedSQL.Window.Example", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowExampleTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ExampleTests;
	// A real screen registers itself at the end of its file. The test puts this one in the place of a tab for a moment.
	const auto Old = FScreenEntry::All().FindRef(TEXT("pie"));
	const FScreenEntry Entry(TEXT("pie"), [](FWindow& W) { return MakeShared<FExampleScreen>(W); });
	ON_SCOPE_EXIT { FScreenEntry::All().Add(TEXT("pie"), Old); };

	const FProjectCopy Project; // A private copy of Samples/Expedition.
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:pie")) && D.Value(TEXT("record:name")) == TEXT("Dusk Valley"))) return false;
	TestTrue(TEXT("Nothing to apply yet"), D.IsDisabled(TEXT("applyRecord")));
	TestTrue(TEXT("Edit. ") + D.Error(), D.Type(TEXT("record:name"), TEXT("Dawn Valley")) && !D.IsDisabled(TEXT("applyRecord")));
	TestTrue(TEXT("Leaving asks first"), D.Click(TEXT("tab:data")) && D.Has(TEXT("rowKeep")) && D.Window().Tab == TEXT("pie"));
	TestTrue(TEXT("Apply and go on. ") + D.Error(), D.Click(TEXT("rowKeep")) && D.Window().Tab == TEXT("data"));
	TestTrue(TEXT("The draft has one change"), D.Window().Project.Changes == 1 && D.Label(TEXT("tab:sync")).Contains(TEXT("1")));
	TestTrue(TEXT("Undo. ") + D.Error(), D.Key(TEXT("Ctrl+Z")) && D.Window().Project.Changes == 0 && !D.IsDisabled(TEXT("redo")));
	TestTrue(TEXT("The published files are untouched"), Project.Read(TEXT("rows/region.rows.sql")).Contains(TEXT("Dusk Valley")));
	return !HasAnyErrors();
}

#endif
