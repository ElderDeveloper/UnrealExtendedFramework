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

#endif
