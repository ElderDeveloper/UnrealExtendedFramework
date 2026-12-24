// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLJson.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Window/ESQLWindowSyntax.h"

namespace ESQL::Window::JsonTests
{
namespace
{
	using JsonText::FDocument;

	/** The case table is read with the reader it tests. Unreal's own would lose numbers, keys and characters. */
	class FCases
	{
	public:
		FDocument Doc;

		explicit FCases(FAutomationTestBase& Test)
		{
			FString Text, Error, File;
			if (!FParse::Value(FCommandLine::Get(), TEXT("-ESQLJsonCases="), File)) File = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQL"))->GetBaseDir() / TEXT("Tools/json_cases.json");
			bGood = FFileHelper::LoadFileToString(Text, *File) && Doc.Read(Text, Error);
			if (!bGood) Test.AddError(TEXT("Cannot read ") + File + TEXT(" ") + Error);
		}

		bool bGood = false;

		TArray<int32> List(int32 Parent) const
		{
			TArray<int32> Result;
			if (Parent != INDEX_NONE) for (int32 I = Doc.Node(Parent).First; I != INDEX_NONE; I = Doc.Node(I).Next) Result.Add(I);
			return Result;
		}

		TArray<int32> Part(const TCHAR* Name) const { return List(Doc.Child(0, Name)); }
		int32 Get(int32 Case, const TCHAR* Name) const { return Doc.Child(Case, Name); }
		FString Words(int32 At) const { return At != INDEX_NONE && Doc.Node(At).Kind == JsonText::EKind::String ? Doc.Words(At) : FString(); }
		FString Words(int32 Case, const TCHAR* Name) const { return Words(Get(Case, Name)); }
		int32 Number(int32 At) const { return At == INDEX_NONE ? 0 : FCString::Atoi(*Doc.Raw(At)); }
		bool Flag(int32 Case, const TCHAR* Name) const { return Doc.Raw(Get(Case, Name)) == TEXT("true"); }

		JsonText::FPath Path(int32 Case) const
		{
			JsonText::FPath Result;
			for (const int32 Step : List(Get(Case, TEXT("path")))) if (Doc.Node(Step).Kind == JsonText::EKind::String) Result.Add(Doc.Words(Step)); else Result.Add(Number(Step));
			return Result;
		}

		FString Text(int32 Case) const
		{
			FString Result = Words(Case, TEXT("text"));
			const FString Repeat = Words(Case, TEXT("repeat"));
			const int32 Times = Number(Get(Case, TEXT("times")));
			Result.Reserve(Result.Len() + Repeat.Len() * Times + 8);
			for (int32 I = 0; I < Times; ++I) Result += Repeat;
			return Result + Words(Case, TEXT("end"));
		}
	};

	/** The text after one edit, as the JSON screen makes it. */
	FString Edited(const FDocument& Doc, const FString& Operation, const JsonText::FPath& Path, const FString& Member, const FString& Raw, FString& Error)
	{
		const int32 At = Doc.Find(Path);
		if (At == INDEX_NONE) { Error = TEXT("Missing JSON member"); return {}; }
		const auto& Item = Doc.Node(At);
		if (Operation == TEXT("replace")) { FDocument New; return New.Read(Raw, Error) ? Doc.Replaced(At, Raw) : FString(); }
		if (Operation == TEXT("add")) { if (!Item.IsContainer()) Error = TEXT("Select an object or array"); return Item.IsContainer() ? Doc.Added(At, Member, Raw) : FString(); }
		if (Operation == TEXT("copy")) return Doc.Copied(At, Member);
		if (Operation == TEXT("remove")) return Doc.Removed(At);
		if (Operation == TEXT("rename")) { if (Item.KeyStart == INDEX_NONE) Error = TEXT("Only object keys can be renamed"); return Error.IsEmpty() ? Doc.Renamed(At, Member) : FString(); }
		const int32 Other = Item.Index + (Operation == TEXT("up") ? -1 : 1);
		if (Item.KeyStart != INDEX_NONE || Other < 0 || Other >= Doc.Node(Item.Parent).Count) { Error = TEXT("Cannot move this array entry"); return {}; }
		return Doc.Moved(Operation == TEXT("up") ? Doc.Child(Item.Parent, Other) : At);
	}

	/** Opens a value as the Data tab does. */
	bool OpenValue(FDriver& D, const TCHAR* Table, const TCHAR* Key, const TCHAR* Column)
	{
		D.Window().Table = Table;
		D.Window().Key = {MakeShared<FJsonValueObject>(Cell(TEXT("text"), Key))};
		D.Window().Dispatch(FString(TEXT("jsonField:")) + Column);
		D.Settle();
		return D.Window().Tab == TEXT("json") && D.Value(TEXT("bind:jColumn")) == Column;
	}

	/** What the draft holds. */
	FString Held(FDriver& D, const TCHAR* Table, const TCHAR* Key, const TCHAR* Column)
	{
		const auto Reply = D.Window().Call(TEXT("page"), Json({{TEXT("table"), Table}, {TEXT("limit"), 1}, {TEXT("find"), FCells{MakeShared<FJsonValueObject>(Cell(TEXT("text"), Key))}}, {TEXT("only"), TArray<FString>{Column}}}));
		if (!Reply || Items(*Reply, TEXT("rows")).IsEmpty()) return TEXT("(no row)");
		const auto Found = Items(*Reply, TEXT("rows"))[0]->AsArray()[0]->AsObject();
		return IsNull(*Found) ? TEXT("(SQL NULL)") : Str(*Found, TEXT("value"));
	}

	bool Same(const FString& A, const FString& B) { return A.Equals(B, ESearchCase::CaseSensitive); }
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLJsonRulesTest, "UnrealExtendedSQL.Window.Json.Rules", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** The same table as in Tools/test_esql_json.py. A run with -ESQLJsonCases=<file> takes another one. */
bool FESQLJsonRulesTest::RunTest(const FString&)
{
	using namespace ESQL;
	using namespace ESQL::Window;
	using namespace ESQL::Window::JsonTests;
	const FCases Cases(*this);
	if (!Cases.bGood) return false;
	int32 Count = 0;
	for (const int32 Case : Cases.Part(TEXT("documents")))
	{
		const FString Text = Cases.Text(Case);
		FString Error;
		JsonText::FDocument Doc;
		const bool bRead = Doc.Read(Text, Error);
		if (!Same(Error, Cases.Words(Case, TEXT("error"))) || bRead != Error.IsEmpty()) AddError(JsonText::Quote(Text.Left(90), true) + TEXT(" says ") + Error + TEXT(" instead of ") + Cases.Words(Case, TEXT("error")));
		++Count;
	}
	for (const int32 Case : Cases.Part(TEXT("edits")))
	{
		FString Error, Result;
		JsonText::FDocument Doc, After;
		if (Doc.Read(Cases.Text(Case), Error))
			Result = Edited(Doc, Cases.Words(Case, TEXT("operation")), Cases.Path(Case), Cases.Words(Case, TEXT("member")), Cases.Words(Case, TEXT("raw")), Error);
		if (Error.IsEmpty() && !After.Read(Result, Error)) Result.Reset();
		if (!Same(Error, Cases.Words(Case, TEXT("error"))) || !Same(Result, Cases.Words(Case, TEXT("result")))) AddError(Cases.Doc.Raw(Case) + TEXT(" gives ") + JsonText::Quote(Result) + TEXT(" ") + Error);
		++Count;
	}
	for (const int32 Case : Cases.Part(TEXT("formats")))
	{
		FString Error;
		JsonText::FDocument Doc;
		Doc.Read(Cases.Text(Case), Error);
		TestTrue(TEXT("Format ") + Cases.Doc.Raw(Case), Same(Doc.Formatted(true), Cases.Words(Case, TEXT("format"))));
		TestTrue(TEXT("Minify ") + Cases.Doc.Raw(Case), Same(Doc.Formatted(false), Cases.Words(Case, TEXT("minify"))));
		++Count;
	}
	for (const int32 Case : Cases.Part(TEXT("paths")))
	{
		TestTrue(TEXT("Path ") + Cases.Doc.Raw(Case), Same(JsonText::PathText(Cases.Path(Case)), Cases.Words(Case, TEXT("text"))));
		++Count;
	}
	for (const int32 Case : Cases.Part(TEXT("quotes")))
	{
		const FString Words = Cases.Words(Case, TEXT("words")), Visible = JsonText::Quote(Words, true);
		FString Back;
		TestTrue(TEXT("Quote ") + Cases.Doc.Raw(Case), Same(JsonText::Quote(Words), Cases.Words(Case, TEXT("quoted"))) && Same(Visible, Cases.Words(Case, TEXT("visible"))) &&
			JsonText::NeedsEscapes(Words, false) == Cases.Flag(Case, TEXT("field")) && JsonText::NeedsEscapes(Words, true) == Cases.Flag(Case, TEXT("line")) &&
			JsonText::Unquote(Visible.Mid(1, Visible.Len() - 2), Back) && Same(Back, Words));
		++Count;
	}
	for (const int32 Case : Cases.Part(TEXT("inks")))
	{
		const FString Text = Cases.Text(Case);
		FString Wanted, Found;
		for (const int32 Run : Cases.List(Cases.Get(Case, TEXT("runs")))) { const auto Parts = Cases.List(Run); Wanted += FString::Printf(TEXT("%d-%d %s, "), Cases.Number(Parts[0]), Cases.Number(Parts[1]), *Cases.Words(Parts[2])); }
		for (const FInkRun& Run : Cases.Words(Case, TEXT("language")) == TEXT("sql") ? InkSql(Text) : InkJson(Text)) Found += FString::Printf(TEXT("%d-%d %s, "), Run.Start, Run.End, InkName(Run.Ink));
		if (Wanted != Found) AddError(Cases.Doc.Raw(Case) + TEXT(" is coloured ") + Found);
		++Count;
	}
	for (const int32 Case : Cases.Part(TEXT("languages")))
	{
		TestEqual(TEXT("Language of ") + Cases.Doc.Raw(Case), LanguageOf(Cases.Text(Case)), Cases.Words(Case, TEXT("language")));
		++Count;
	}
	AddInfo(FString::Printf(TEXT("%d cases"), Count));
	return TestTrue(TEXT("The table has its cases"), Count > 50) && !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLJsonTreeTest, "UnrealExtendedSQL.Window.Json.Tree", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Every change of the tree, the local undo, and one step in the draft. */
bool FESQLJsonTreeTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::JsonTests;
	const FProjectCopy Project;
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error(), OpenValue(D, TEXT("mission"), TEXT("beacon"), TEXT("objectives")))) return false;
	const FString Start = TEXT("[{\"kind\":\"activate\",\"target\":\"beacon\",\"count\":1}]");
	const auto Text = [&D] { D.Click(TEXT("jRaw")); const FString Result = D.Value(TEXT("#jText")); D.Click(TEXT("jTree")); return Result; };
	const auto Check = [&](const TCHAR* What, bool bDone, const TCHAR* Wanted)
	{
		const FString Now = Text();
		TestTrue(FString(What) + TEXT(". ") + D.Error() + D.Window().Message() + TEXT(" ") + Now, bDone && Same(Now, Wanted));
	};
	TestTrue(TEXT("Five lines"), D.Has(TEXT("jSelect:4")) && !D.Has(TEXT("jSelect:5")) && D.Label(TEXT("jSelect:4")) == TEXT("count number 1") && D.IsDisabled(TEXT("jApply")) && D.IsDisabled(TEXT("jUndo")));
	TestTrue(TEXT("Status ") + D.Words(TEXT("work.foot")), D.Words(TEXT("work.foot")).Contains(TEXT("49 bytes")));

	Check(TEXT("Number keeps its digits"), D.Click(TEXT("jSelect:4")) && D.Type(TEXT("#jVal"), TEXT("1.10")) && D.Click(TEXT("jUpdate")), TEXT("[{\"kind\":\"activate\",\"target\":\"beacon\",\"count\":1.10}]"));
	Check(TEXT("Text"), D.Click(TEXT("jSelect:3")) && D.Type(TEXT("#jVal"), TEXT("two\nlines \"x\"")) && D.Click(TEXT("jUpdate")), TEXT("[{\"kind\":\"activate\",\"target\":\"two\\nlines \\\"x\\\"\",\"count\":1.10}]"));
	Check(TEXT("Rename in place"), D.Click(TEXT("jSelect:2")) && D.Type(TEXT("#jKey"), TEXT("what")) && D.Key(TEXT("Enter")), TEXT("[{\"what\":\"activate\",\"target\":\"two\\nlines \\\"x\\\"\",\"count\":1.10}]"));
	Check(TEXT("Change type"), D.Click(TEXT("jSelect:3")) && D.Pick(TEXT("bind:jType"), TEXT("null")) && D.Click(TEXT("jUpdate")), TEXT("[{\"what\":\"activate\",\"target\":null,\"count\":1.10}]"));
	Check(TEXT("Boolean"), D.Click(TEXT("jSelect:3")) && D.Pick(TEXT("bind:jType"), TEXT("boolean")) && D.Pick(TEXT("bind:jBool"), TEXT("true")) && D.Click(TEXT("jUpdate")), TEXT("[{\"what\":\"activate\",\"target\":true,\"count\":1.10}]"));
	Check(TEXT("Duplicate a member"), D.Click(TEXT("jCopy:4")), TEXT("[{\"what\":\"activate\",\"target\":true,\"count\":1.10,\"count_copy\":1.10}]"));
	Check(TEXT("Remove a member"), D.Click(TEXT("jDelete:2")), TEXT("[{\"target\":true,\"count\":1.10,\"count_copy\":1.10}]"));
	Check(TEXT("Add a member"), D.Click(TEXT("jAdd:1")) && D.Type(TEXT("#addjKey"), TEXT("tags")) && D.Pick(TEXT("bind:chooseKind"), TEXT("array")) && D.Value(TEXT("#addjKey")) == TEXT("tags") && D.Click(TEXT("jInsert")),
		TEXT("[{\"target\":true,\"count\":1.10,\"count_copy\":1.10,\"tags\":[]}]"));
	Check(TEXT("Add an entry with Enter"), D.Click(TEXT("jAdd:5")) && D.Pick(TEXT("bind:chooseKind"), TEXT("number")) && D.Type(TEXT("#addjVal"), TEXT("7")) && D.Key(TEXT("Enter")) && !D.Window().HasModal(),
		TEXT("[{\"target\":true,\"count\":1.10,\"count_copy\":1.10,\"tags\":[7]}]"));
	Check(TEXT("Duplicate an entry"), D.Click(TEXT("jCopy:6")) && D.Click(TEXT("jSelect:7")) && D.Type(TEXT("#jVal"), TEXT("8")) && D.Click(TEXT("jUpdate")), TEXT("[{\"target\":true,\"count\":1.10,\"count_copy\":1.10,\"tags\":[7,8]}]"));
	Check(TEXT("Move up"), D.Click(TEXT("jSelect:7")) && D.IsDisabled(TEXT("jDown")) && D.Click(TEXT("jUp")) && D.IsDisabled(TEXT("jUp")), TEXT("[{\"target\":true,\"count\":1.10,\"count_copy\":1.10,\"tags\":[8,7]}]"));
	Check(TEXT("Undo"), D.Click(TEXT("jUndo")), TEXT("[{\"target\":true,\"count\":1.10,\"count_copy\":1.10,\"tags\":[7,8]}]"));
	Check(TEXT("Redo"), D.Click(TEXT("jRedo")) && D.IsDisabled(TEXT("jRedo")), TEXT("[{\"target\":true,\"count\":1.10,\"count_copy\":1.10,\"tags\":[8,7]}]"));
	TestTrue(TEXT("Fold"), D.Click(TEXT("jCollapse")) && !D.Has(TEXT("jSelect:2")) && D.Click(TEXT("jFold:1")) && D.Has(TEXT("jSelect:2")) && D.Click(TEXT("jExpand")) && D.Has(TEXT("jSelect:7")));

	TestTrue(TEXT("Nothing has reached the draft"), Same(Held(D, TEXT("mission"), TEXT("beacon"), TEXT("objectives")), Start) && D.Window().Project.Changes == 0);
	TestTrue(TEXT("Apply. ") + D.Error(), D.Click(TEXT("jApply")) && D.IsDisabled(TEXT("jApply")) && D.Window().Message().Contains(TEXT("Applied objectives")));
	const FString After = TEXT("[{\"target\":true,\"count\":1.10,\"count_copy\":1.10,\"tags\":[8,7]}]");
	TestTrue(TEXT("The draft has it as one change"), Same(Held(D, TEXT("mission"), TEXT("beacon"), TEXT("objectives")), After) && D.Window().Project.Changes == 1);
	TestTrue(TEXT("One undo of the draft takes all of it back, and the screen follows. ") + D.Error(), D.Click(TEXT("jSelect:0")) && D.Key(TEXT("Ctrl+Z")) && D.Window().Project.Changes == 0 && Same(Text(), Start));
	TestTrue(TEXT("Redo"), D.Click(TEXT("redo")) && Same(Text(), After));
	const auto Published = D.Window().Call(TEXT("sync"));
	TestTrue(TEXT("The published file has the exact text"), Published && Project.Read(TEXT("rows/mission.rows.sql")).Contains(TEXT("'") + After + TEXT("'"), ESearchCase::CaseSensitive));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLJsonErrorsTest, "UnrealExtendedSQL.Window.Json.Errors", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Wrong input is refused with its reason and changes nothing. */
bool FESQLJsonErrorsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::JsonTests;
	const FProjectCopy Project;
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error(), OpenValue(D, TEXT("pilot"), TEXT("ada"), TEXT("loadout")))) return false;
	const auto Refused = [&](const TCHAR* What, bool bDone, const TCHAR* Reason) { TestTrue(FString(What) + TEXT(" says ") + D.Window().Message() + TEXT(" ") + D.Error(), bDone && D.Window().Message().Contains(Reason)); };
	// $ tools [0] id level [1] id level preferences alerts
	TestTrue(TEXT("The lines"), D.Label(TEXT("jSelect:4")) == TEXT("level number 2") && D.Label(TEXT("jSelect:9")) == TEXT("alerts boolean true"));
	for (const auto& [Words, Reason] : TArray<TPair<const TCHAR*, const TCHAR*>>{{TEXT("1e400"), TEXT("Unsafe JSON integer")}, {TEXT("9007199254740993"), TEXT("Unsafe JSON integer")}, {TEXT("0.10000000000000001"), TEXT("Lossy JSON number")},
		{TEXT(""), TEXT("Enter a number")}, {TEXT("01"), TEXT("cannot start with 0")}, {TEXT("1."), TEXT("Expected a digit")}, {TEXT("-"), TEXT("Expected a digit")}})
		Refused(Words, D.Click(TEXT("jSelect:4")) && D.Type(TEXT("#jVal"), Words) && D.Click(TEXT("jUpdate")), Reason);
	Refused(TEXT("Another command with a wrong value"), D.Click(TEXT("jRaw")) && D.Has(TEXT("jSelect:4")), TEXT("Expected a digit"));
	TestTrue(TEXT("The first undo drops the typed value"), D.Click(TEXT("jUndo")) && D.Value(TEXT("#jVal")) == TEXT("2") && D.IsDisabled(TEXT("jUndo")) && D.IsDisabled(TEXT("jApply")));
	Refused(TEXT("A known name"), D.Type(TEXT("#jKey"), TEXT("id")) && D.Click(TEXT("jUpdate")), TEXT("unique nonempty name"));
	Refused(TEXT("No name"), D.Type(TEXT("#jKey"), TEXT("")) && D.Click(TEXT("jUpdate")), TEXT("unique nonempty name"));
	TestTrue(TEXT("Names have a case"), D.Type(TEXT("#jKey"), TEXT("ID")) && D.Click(TEXT("jUpdate")) && D.Label(TEXT("jSelect:4")) == TEXT("ID number 2") && D.Click(TEXT("jUndo")));
	Refused(TEXT("A known name in the dialog"), D.Click(TEXT("jAdd:2")) && D.Type(TEXT("#addjKey"), TEXT("level")) && D.Click(TEXT("jInsert")) && D.Window().HasModal(), TEXT("unique nonempty name"));
	TestTrue(TEXT("Cancel"), D.Click(TEXT("dismiss")) && !D.Window().HasModal());

	TestTrue(TEXT("Raw. ") + D.Error(), D.Click(TEXT("jRaw")) && D.Type(TEXT("#jText"), TEXT("{\n \"a\": 1,\n \"a\": 2\n}")));
	TestTrue(TEXT("Place of the fault. ") + D.Words(TEXT("work.foot")), D.Words(TEXT("work.foot")).Contains(TEXT("Line 3, column 2: Duplicate JSON member")));
	TestTrue(TEXT("Nothing to do with a wrong text"), D.IsDisabled(TEXT("jApply")) && D.IsDisabled(TEXT("jTree")) && D.IsDisabled(TEXT("jFormat")) && D.IsDisabled(TEXT("jMin")) && !D.IsDisabled(TEXT("jDownload")));
	TestTrue(TEXT("Typing was one step"), D.Click(TEXT("jUndo")) && D.IsDisabled(TEXT("jUndo")) && D.Value(TEXT("#jText")).StartsWith(TEXT("{\"tools\"")));
	TestTrue(TEXT("Nothing reached the draft"), D.Window().Project.Changes == 0);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLJsonExactTest, "UnrealExtendedSQL.Window.Json.Exact", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** What the user does not touch keeps every byte, on the screen, in the draft and in the published file. */
bool FESQLJsonExactTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::JsonTests;
	const FProjectCopy Project;
	FDriver D(Project);
	// Slate measures the gap at a possible line break with two UTF-16 units, so it asks for the glyph of half an emoji. The emoji itself is drawn.
	AddExpectedMessagePlain(TEXT("Could not find Glyph Index"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	const FString Rocket = FString::Chr(0xD83D) + FString::Chr(0xDE80), Line = FString::Chr(0x2028);
	const FString Odd = TEXT(" {\t\"10\" : 1.10, \"9\":1E3 ,\n\r\n \"\\u0042\":\"\\u00e9\\/\", \"a\":-0,\"A\":\"") + Rocket + TEXT("\\ud83d\\ude80") + Line + TEXT("\", \"cr\":\"x\\r\\ny\\u0000\", \"n\" : null } ");
	const auto Put = D.Window().Call(TEXT("row_apply"), Json({{TEXT("table"), TEXT("pilot")}, {TEXT("op"), TEXT("update")}, {TEXT("key"), FCells{MakeShared<FJsonValueObject>(Cell(TEXT("text"), TEXT("bo")))}},
		{TEXT("values"), Json({{TEXT("loadout"), Cell(TEXT("text"), Odd)}})}}));
	if (!TestTrue(TEXT("Open. ") + D.Error(), Put && OpenValue(D, TEXT("pilot"), TEXT("bo"), TEXT("loadout")))) return false;
	TestTrue(TEXT("The tokens in the tree"), D.Label(TEXT("jSelect:1")) == TEXT("10 number 1.10") && D.Label(TEXT("jSelect:2")) == TEXT("9 number 1E3") && D.Label(TEXT("jSelect:3")) == TEXT("B string \"\\u00e9\\/\"") && D.Label(TEXT("jSelect:4")) == TEXT("a number -0"));
	TestTrue(TEXT("Raw shows and returns it"), D.Click(TEXT("jRaw")) && Same(D.Value(TEXT("#jText")), Odd) && D.Click(TEXT("jTree")));
	TestTrue(TEXT("Update without a change is no change. ") + D.Error(), D.Click(TEXT("jSelect:3")) && D.Click(TEXT("jUpdate")) && D.Click(TEXT("jSelect:1")) && D.Click(TEXT("jUpdate")) && D.IsDisabled(TEXT("jApply")));
	TestTrue(TEXT("CR and zero are shown as escapes. ") + D.Value(TEXT("#jVal")), D.Click(TEXT("jSelect:6")) && D.Value(TEXT("#jVal")) == TEXT("x\\r\\ny\\u0000") && D.Click(TEXT("jUpdate")) && D.IsDisabled(TEXT("jApply")));
	TestTrue(TEXT("So is a line separator"), D.Click(TEXT("jSelect:5")) && D.Value(TEXT("#jVal")).EndsWith(TEXT("\\u2028")) && D.Click(TEXT("jUpdate")) && D.IsDisabled(TEXT("jApply")));
	D.Click(TEXT("jSelect:6"));
	TestTrue(TEXT("Wrong escapes are refused"), D.Type(TEXT("#jVal"), TEXT("x\\q")) && D.Click(TEXT("jUpdate")) && D.Window().Message().Contains(TEXT("Use JSON escapes")) && D.Click(TEXT("jUndo")));
	TestTrue(TEXT("One changed value"), D.Click(TEXT("jSelect:7")) && D.Pick(TEXT("bind:jType"), TEXT("number")) && D.Type(TEXT("#jVal"), TEXT("2.50")) && D.Click(TEXT("jApply")));
	const FString After = Odd.Replace(TEXT("\"n\" : null"), TEXT("\"n\" : 2.50"), ESearchCase::CaseSensitive);
	TestTrue(TEXT("Only its bytes changed"), Same(Held(D, TEXT("pilot"), TEXT("bo"), TEXT("loadout")), After));
	TestTrue(TEXT("Publish"), D.Window().Call(TEXT("sync")).IsValid());
	const FString Stored = After.Replace(TEXT("\r"), TEXT("'||char(13)||'"), ESearchCase::CaseSensitive).Replace(TEXT("\n"), TEXT("'||char(10)||'"), ESearchCase::CaseSensitive);
	TestTrue(TEXT("The file has the exact text"), Project.Read(TEXT("seeds/pilot.rows.sql")).Contains(Stored, ESearchCase::CaseSensitive));

	TestTrue(TEXT("Format keeps the tokens. ") + D.Error(), D.Click(TEXT("jRaw")) && D.Click(TEXT("jFormat")) && D.Value(TEXT("#jText")).StartsWith(TEXT("{\n  \"10\": 1.10,\n  \"9\": 1E3,\n  \"\\u0042\": \"\\u00e9\\/\",")));
	TestTrue(TEXT("Minify"), D.Click(TEXT("jMin")) && D.Value(TEXT("#jText")).StartsWith(TEXT("{\"10\":1.10,\"9\":1E3,\"\\u0042\":\"\\u00e9\\/\",\"a\":-0,")));
	TestTrue(TEXT("Reset"), D.Click(TEXT("jDiscard")) && Same(D.Value(TEXT("#jText")), After) && D.IsDisabled(TEXT("jApply")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLJsonLeaveTest, "UnrealExtendedSQL.Window.Json.Unsaved", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Input that has not reached the row is asked about, whatever the user does next. */
bool FESQLJsonLeaveTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::JsonTests;
	const FProjectCopy Project;
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error(), OpenValue(D, TEXT("mission"), TEXT("beacon"), TEXT("rewards")))) return false;
	const auto Change = [&D](const TCHAR* Amount) { return D.Click(TEXT("jSelect:3")) && D.Type(TEXT("#jVal"), Amount); };
	TestTrue(TEXT("A typed value counts. ") + D.Error(), Change(TEXT("3")) && D.Words(TEXT("work.foot")).Contains(TEXT("Pending value")) && !D.IsDisabled(TEXT("jApply")));
	for (const TCHAR* Command : {TEXT("tab:schema"), TEXT("open:pilot"), TEXT("jBack"), TEXT("jQuery")})
		TestTrue(FString(Command) + TEXT(" asks. ") + D.Error(), D.Click(Command) && D.Has(TEXT("jKeep")) && D.Window().Tab == TEXT("json") && D.Click(TEXT("dismiss")) && D.Label(TEXT("jSelect:3")) == TEXT("amount number 3"));
	TestTrue(TEXT("Another row asks, and the picker stays. ") + D.Error(), D.Pick(TEXT("bind:jRow"), TEXT("relay")) && D.Has(TEXT("jKeep")) && D.Click(TEXT("dismiss")) && D.Value(TEXT("bind:jRow")) == TEXT("2"));
	TestTrue(TEXT("Closing the tab asks"), !CanClose(D.Root()) && D.Has(TEXT("jLeave")) && D.Click(TEXT("dismiss")));
	TestTrue(TEXT("Apply and continue. ") + D.Error(), D.Pick(TEXT("bind:jRow"), TEXT("relay")) && D.Click(TEXT("jKeep")) && D.Words(TEXT("details")).Contains(TEXT("relay")) && D.Label(TEXT("jSelect:3")) == TEXT("amount number 3"));
	TestTrue(TEXT("The first row has the change"), Held(D, TEXT("mission"), TEXT("beacon"), TEXT("rewards")).Contains(TEXT("\"amount\":3")) && D.Window().Project.Changes == 1);
	TestTrue(TEXT("Discard and continue. ") + D.Error(), Change(TEXT("99")) && D.Click(TEXT("tab:schema")) && D.Click(TEXT("jLeave")) && D.Window().Tab == TEXT("schema") && D.Window().Project.Changes == 1);
	TestTrue(TEXT("The discarded value is gone"), !Held(D, TEXT("mission"), TEXT("relay"), TEXT("rewards")).Contains(TEXT("99")));
	TestTrue(TEXT("Ctrl+S applies"), OpenValue(D, TEXT("mission"), TEXT("relay"), TEXT("rewards")) && Change(TEXT("5")) && D.Key(TEXT("Ctrl+S")) && D.IsDisabled(TEXT("jApply")) && Held(D, TEXT("mission"), TEXT("relay"), TEXT("rewards")).Contains(TEXT("\"amount\":5")));
	TestTrue(TEXT("Another table and column. ") + D.Error(), D.Pick(TEXT("bind:jTable"), TEXT("pilot")) && D.Value(TEXT("bind:jColumn")) == TEXT("profile") && D.Pick(TEXT("bind:jColumn"), TEXT("loadout")) && D.Label(TEXT("jSelect:0")).StartsWith(TEXT("loadout object")));
	TestTrue(TEXT("Back to the row"), D.Click(TEXT("jBack")) && D.Window().Tab == TEXT("data") && D.Window().Table == TEXT("pilot") && KeyName(D.Window().Key) == TEXT("ada"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLJsonFilesTest, "UnrealExtendedSQL.Window.Json.Files", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Import, export, a value that somebody else changed, and the SQL for Queries. */
bool FESQLJsonFilesTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::JsonTests;
	const FProjectCopy Project;
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error(), OpenValue(D, TEXT("mission"), TEXT("beacon"), TEXT("objectives")))) return false;
	const FString File = Project.Root / TEXT("value.json");
	FString Offered;
	D.Window().Outside.SaveFile = [&](const FString&, const FString&, const FString& Name, const FString&, FString& Path) { Offered = Name; Path = File; return true; };
	D.Window().Outside.PickFile = [&](const FString&, const FString&, const FString&, FString& Path) { Path = File; return true; };
	const auto Save = [&File](const TArray<uint8>& Data) { return FFileHelper::SaveArrayToFile(Data, *File); };
	TArray<uint8> Data;
	TestTrue(TEXT("Export writes the exact text"), D.Click(TEXT("jDownload")) && Offered == TEXT("mission-objectives.json") && FFileHelper::LoadFileToArray(Data, *File) && Data.Num() == 49 && Data[0] == '[');
	TestTrue(TEXT("Import. ") + D.Error(), Save({0xEF, 0xBB, 0xBF, '[', '1', '.', '1', '0', ',', ' ', '"', 0xE2, 0x82, 0xAC, '"', ']'}) && D.Click(TEXT("jImport")) && Same(D.Value(TEXT("#jText")), TEXT("[1.10, \"€\"]")) && !D.IsDisabled(TEXT("jApply")));
	TestTrue(TEXT("Another encoding is refused"), Save({'"', 0xE9, '"'}) && D.Click(TEXT("jImport")) && D.Window().Message().Contains(TEXT("UTF-8")) && D.Value(TEXT("#jText")).StartsWith(TEXT("[1.10")));
	TestTrue(TEXT("A wrong file can be repaired"), Save({'[', '1', ',', ']'}) && D.Click(TEXT("jImport")) && D.Words(TEXT("work.foot")).Contains(TEXT("Line 1, column 3: Remove the comma before ]")) && D.IsDisabled(TEXT("jApply")));
	Data.Init('1', 1024 * 1024 + 4);
	TestTrue(TEXT("A file has a limit"), Save(Data) && D.Click(TEXT("jImport")) && D.Window().Message().Contains(TEXT("1 MiB")) && D.Value(TEXT("#jText")) == TEXT("[1,]"));
	TestTrue(TEXT("Reset"), D.Click(TEXT("jDiscard")) && D.IsDisabled(TEXT("jApply")) && D.Click(TEXT("jTree")));

	// Another window of the editor changes the same value.
	TSharedPtr<FJsonObject> Reply;
	FString Error;
	const bool bOther = Project.Bench().Run(TEXT("row_apply"), Json({{TEXT("table"), TEXT("mission")}, {TEXT("op"), TEXT("update")}, {TEXT("key"), D.Window().Key}, {TEXT("values"), Json({{TEXT("objectives"), Cell(TEXT("text"), TEXT("[\"other\"]"))}})}}), Reply, Error);
	TestTrue(TEXT("A changed value is not overwritten. ") + D.Error(), bOther && D.Click(TEXT("jDelete:4")) && D.Click(TEXT("jApply")) && D.Window().Message().Contains(TEXT("changed meanwhile")) && !D.IsDisabled(TEXT("jApply")));
	TestTrue(TEXT("Reset loads it"), D.Click(TEXT("jDiscard")) && D.Label(TEXT("jSelect:1")) == TEXT("[0] string \"other\"") && D.IsDisabled(TEXT("jApply")));
	TestTrue(TEXT("Undo brings back the own one, now to apply on purpose. ") + D.Error(), D.Click(TEXT("jUndo")) && D.Label(TEXT("jSelect:3")) == TEXT("target string \"beacon\"") && D.Click(TEXT("jApply")) &&
		Same(Held(D, TEXT("mission"), TEXT("beacon"), TEXT("objectives")), TEXT("[{\"kind\":\"activate\",\"target\":\"beacon\"}]")));

	TestTrue(TEXT("Query. ") + D.Error(), D.Click(TEXT("jSelect:2")) && D.Click(TEXT("jQuery")) && D.Window().Tab == TEXT("query") && Same(D.Window().Recall(TEXT("query text")),
		TEXT("SELECT \"id\",\n       json_type(\"objectives\", '$[0].kind') AS value_type,\n       json_extract(\"objectives\", '$[0].kind') AS value\nFROM \"mission\";")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLJsonNullTest, "UnrealExtendedSQL.Window.Json.Null", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** SQL NULL, JSON null, an empty text and a row of a seed script are four different things. */
bool FESQLJsonNullTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::JsonTests;
	const FProjectCopy Project;
	FString Schema = Project.Read(TEXT("schema/pilot.generated.sql"));
	Schema.ReplaceInline(TEXT("{\"default\":{\"type\":\"text\",\"value\":\"{}\"},\"name\":\"loadout\",\"not_null\":true,\"type\":\"JSON\"}"), TEXT("{\"name\":\"loadout\",\"type\":\"JSON\"}"), ESearchCase::CaseSensitive);
	Schema.ReplaceInline(TEXT("\"loadout\" TEXT NOT NULL DEFAULT ('{}') CHECK"), TEXT("\"loadout\" TEXT CHECK"), ESearchCase::CaseSensitive);
	FString Columns = Project.Read(TEXT("columns/pilot.json"));
	Columns.ReplaceInline(TEXT("\"loadout\":{\"type\":\"json\"}"), TEXT("\"loadout\":{\"shape\":\"object\",\"type\":\"json\"}"), ESearchCase::CaseSensitive);
	Project.Write(TEXT("schema/pilot.generated.sql"), Schema);
	Project.Write(TEXT("columns/pilot.json"), Columns);
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error() + D.Window().Message(), OpenValue(D, TEXT("pilot"), TEXT("ada"), TEXT("profile")))) return false;
	TestTrue(TEXT("A required column"), D.IsDisabled(TEXT("jNull")));
	TestTrue(TEXT("An optional one"), D.Pick(TEXT("bind:jColumn"), TEXT("loadout")) && !D.IsDisabled(TEXT("jNull")));
	const FString Before = Held(D, TEXT("pilot"), TEXT("ada"), TEXT("loadout"));
	TestTrue(TEXT("Set SQL NULL. ") + D.Error(), D.Click(TEXT("jNull")) && Held(D, TEXT("pilot"), TEXT("ada"), TEXT("loadout")) == TEXT("(SQL NULL)") && D.Words(TEXT("work.foot")).Contains(TEXT("SQL NULL until applied")) && D.IsDisabled(TEXT("jNull")));
	TestTrue(TEXT("The own text is one undo away"), D.Click(TEXT("jUndo")) && D.Label(TEXT("jSelect:1")).StartsWith(TEXT("tools array")) && D.Click(TEXT("jRedo")));
	TestTrue(TEXT("The offered value can be applied"), D.Click(TEXT("jApply")) && Held(D, TEXT("pilot"), TEXT("ada"), TEXT("loadout")) == TEXT("{}"));
	TestTrue(TEXT("JSON null does not fit the shape. ") + D.Words(TEXT("work.foot")), D.Click(TEXT("jRaw")) && D.Type(TEXT("#jText"), TEXT("null")) && D.Words(TEXT("work.foot")).Contains(TEXT("Expected a JSON object")) && D.IsDisabled(TEXT("jApply")));
	TestTrue(TEXT("In the other column it is a value"), D.Click(TEXT("jDiscard")) && D.Pick(TEXT("bind:jColumn"), TEXT("profile")) && D.Click(TEXT("jRaw")) && D.Type(TEXT("#jText"), TEXT("null")) && D.Click(TEXT("jApply")) &&
		Held(D, TEXT("pilot"), TEXT("ada"), TEXT("profile")) == TEXT("null"));
	TestTrue(TEXT("An empty text is no JSON"), D.Type(TEXT("#jText"), TEXT("")) && D.Words(TEXT("work.foot")).Contains(TEXT("Empty text is not JSON")) && D.IsDisabled(TEXT("jApply")));
	TestTrue(TEXT("Undo of the draft"), D.Click(TEXT("jDiscard")) && D.Click(TEXT("undo")) && D.Click(TEXT("undo")) && D.Click(TEXT("undo")) && Same(Held(D, TEXT("pilot"), TEXT("ada"), TEXT("loadout")), Before) && D.Window().Project.Changes == 0);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLJsonLockedTest, "UnrealExtendedSQL.Window.Json.Locked", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A row that only a script creates can be read and not changed. */
bool FESQLJsonLockedTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::JsonTests;
	const FProjectCopy Project;
	Project.Write(TEXT("seeds/world.sql"), Project.Read(TEXT("seeds/audit_log.rows.sql")));
	IFileManager::Get().Delete(*(Project.Source / TEXT("seeds/audit_log.rows.sql")));
	FDriver D(Project);
	D.Window().Table = TEXT("audit_log");
	D.Window().Key = {MakeShared<FJsonValueObject>(Cell(TEXT("integer"), TEXT("2")))};
	D.Window().Dispatch(TEXT("jsonField:payload"));
	D.Settle();
	if (!TestTrue(TEXT("Open. ") + D.Window().Message(), D.Label(TEXT("jSelect:1")) == TEXT("action string \"record_set\""))) return false;
	TestTrue(TEXT("The reason is shown. ") + D.Words(TEXT("work.foot")), D.Words(TEXT("work.foot")).Contains(TEXT("Created by seeds/world.sql")));
	for (const TCHAR* Id : {TEXT("jApply"), TEXT("jAdd:0"), TEXT("jDelete:1"), TEXT("jCopy:1"), TEXT("jUpdate"), TEXT("bind:jType"), TEXT("jImport")}) TestTrue(FString(Id) + TEXT(" is off"), D.IsDisabled(Id));
	TestTrue(TEXT("Reading works"), D.Click(TEXT("jSelect:3")) && D.Click(TEXT("jCollapse")) && D.Click(TEXT("jRaw")) && !D.IsDisabled(TEXT("jDownload")) && D.IsDisabled(TEXT("jFormat")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLJsonLargeTest, "UnrealExtendedSQL.Window.Json.Large", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A value of 700 KB opens and changes. The log has the times. The limits are wide, because a busy PC must not fail the test. */
bool FESQLJsonLargeTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::JsonTests;
	const FProjectCopy Project;
	FDriver D(Project);
	FString Text = TEXT("[");
	int32 Entries = 0;
	while (Text.Len() < 700000) Text += FString::Printf(TEXT("%s{\"id\":\"item_%d\",\"amount\":%d.50}"), Entries ? TEXT(",") : TEXT(""), Entries, Entries), ++Entries;
	Text += TEXT("]");
	const auto Put = D.Window().Call(TEXT("row_apply"), Json({{TEXT("table"), TEXT("pilot")}, {TEXT("op"), TEXT("update")}, {TEXT("key"), FCells{MakeShared<FJsonValueObject>(Cell(TEXT("text"), TEXT("mina")))}},
		{TEXT("values"), Json({{TEXT("loadout"), Cell(TEXT("text"), Text)}})}}));
	if (!TestTrue(TEXT("Open. ") + D.Error(), Put && OpenValue(D, TEXT("pilot"), TEXT("mina"), TEXT("loadout")))) return false;
	const auto Timed = [this, &D](const TCHAR* What, double Limit, TFunctionRef<bool()> Work)
	{
		const double Begin = FPlatformTime::Seconds();
		const bool bDone = Work();
		const double Time = (FPlatformTime::Seconds() - Begin) * 1000;
		AddInfo(FString::Printf(TEXT("%s %.0f ms"), What, Time));
		TestTrue(FString::Printf(TEXT("%s in %.0f ms. "), What, Time) + D.Error(), bDone && Time < Limit);
	};
	ESQL::JsonText::FDocument Doc;
	FString Error;
	Timed(TEXT("Read"), 20000, [&] { return Doc.Read(Text, Error); });
	Timed(TEXT("Click a line with all its frames"), 10000, [&] { return D.Click(TEXT("jSelect:3")); });
	Timed(TEXT("Remove a line"), 10000, [&] { return D.Click(TEXT("jDelete:3")); });
	Timed(TEXT("Undo"), 10000, [&] { return D.Click(TEXT("jUndo")); });
	D.Window().Dispatch(TEXT("jRaw"));
	TestTrue(TEXT("The window says that it works before it does"), D.Window().IsBusy() && !D.Has(TEXT("#jText")));
	Timed(TEXT("Raw"), 20000, [&] { D.Settle(); return D.Has(TEXT("#jText")) && !D.Window().IsBusy(); });
	D.Click(TEXT("#jText"));
	Timed(TEXT("Type in one line of 1 MB"), 20000, [&] { return D.Key(TEXT("a")); });
	TestEqual(TEXT("One letter more"), D.Value(TEXT("#jText")).Len(), Text.Len() + 1);
	Timed(TEXT("Reset and format"), 20000, [&] { return D.Click(TEXT("jDiscard")) && D.Click(TEXT("jRaw")) && D.Click(TEXT("jFormat")); });
	D.Click(TEXT("#jText"));
	Timed(TEXT("Type in 180,000 lines"), 20000, [&] { return D.Key(TEXT("a")); });
	Timed(TEXT("One frame"), 4000, [&] { D.Frame(); return true; });
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLCodeEditorTest, "UnrealExtendedSQL.Window.Json.CodeEditor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Tab, Shift+Tab and Enter in a code area, and line ends that come back as they were. */
bool FESQLCodeEditorTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::JsonTests;
	const FProjectCopy Project;
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error(), OpenValue(D, TEXT("mission"), TEXT("beacon"), TEXT("objectives")) && D.Click(TEXT("jRaw")))) return false;
	const auto Text = [&D] { return D.Value(TEXT("#jText")); };
	TestTrue(TEXT("Enter keeps the indentation"), D.Write(TEXT("#jText"), TEXT("{")) && D.Key(TEXT("Enter")) && D.Key(TEXT("a")) && D.Key(TEXT("Enter")) && D.Key(TEXT("b")) && Same(Text(), TEXT("{\n  a\n  b")));
	TestTrue(TEXT("Tab adds two spaces"), D.Key(TEXT("Tab")) && Same(Text(), TEXT("{\n  a\n  b  ")) && D.Focused() == TEXT("#jText"));
	TestTrue(TEXT("Tab on selected lines"), D.Key(TEXT("Ctrl+A")) && D.Key(TEXT("Tab")) && Same(Text(), TEXT("  {\n    a\n    b  ")));
	TestTrue(TEXT("Shift+Tab takes it back"), D.Key(TEXT("Shift+Tab")) && Same(Text(), TEXT("{\n  a\n  b  ")) && D.Key(TEXT("Shift+Tab")) && Same(Text(), TEXT("{\na\nb  ")));
	TestTrue(TEXT("Undo in the area. ") + Text(), D.Key(TEXT("Ctrl+Z")) && Same(Text(), TEXT("{\n  a\n  b  ")));
	TestTrue(TEXT("Escape and Tab leave the area"), D.Key(TEXT("Escape")) && D.Key(TEXT("Tab")) && D.Focused() != TEXT("#jText") && Same(Text(), TEXT("{\n  a\n  b  ")));

	const FString Mixed = TEXT("[1,\r\n2,\n3]");
	const auto Put = D.Window().Call(TEXT("row_apply"), Json({{TEXT("table"), TEXT("mission")}, {TEXT("op"), TEXT("update")}, {TEXT("key"), D.Window().Key}, {TEXT("values"), Json({{TEXT("rewards"), Cell(TEXT("text"), Mixed)}})}}));
	TestTrue(TEXT("Line ends stay"), Put && D.Click(TEXT("jDiscard")) && OpenValue(D, TEXT("mission"), TEXT("beacon"), TEXT("rewards")) && D.Click(TEXT("jRaw")) && Same(Text(), Mixed) && D.IsDisabled(TEXT("jApply")));
	TestTrue(TEXT("An edited text with CRLF keeps CRLF"), D.Write(TEXT("#jText"), TEXT("[1,\n2]")) && Same(Text(), TEXT("[1,\r\n2]")));
	return !HasAnyErrors();
}

#endif
