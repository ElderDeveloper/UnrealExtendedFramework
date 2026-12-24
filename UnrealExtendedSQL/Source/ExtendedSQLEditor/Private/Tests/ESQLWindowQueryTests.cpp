// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLToolHost.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Widgets/Layout/SScrollBox.h"

namespace ESQL::Window::QueryTests
{
	/** The text of a file in the draft. */
	FString Draft(const FDriver& D, const FString& Path)
	{
		FString Error;
		const auto Reply = D.Window().Call(TEXT("file_read"), Json({{TEXT("paths"), TArray<FString>{Path}}}), &Error);
		return Reply ? Reply->GetObjectField(TEXT("files"))->GetStringField(Path) : FString();
	}

	TSharedPtr<FJsonObject> Contract(const FDriver& D, const FString& Id, const TCHAR* Folder = TEXT("queries/"))
	{
		FEFJsonObject Parsed;
		UEFJsonLibrary::ParseJsonObject(Draft(D, Folder + Id + TEXT(".contract.json")), Parsed);
		return Parsed.Object;
	}

	/** "out_01 id text, out_02 title text" */
	FString Pins(const FJsonObject& From, const TCHAR* List)
	{
		TArray<FString> Result;
		for (const auto& Item : Items(From, List))
		{
			const auto& Pin = *Item->AsObject();
			Result.Add(Str(Pin, TEXT("id")) + TEXT(" ") + (Pin.HasField(TEXT("alias")) ? Str(Pin, TEXT("alias")) : Str(Pin, TEXT("name"))) + TEXT(" ") + Str(Pin, TEXT("type")));
		}
		return FString::Join(Result, TEXT(", "));
	}

	TSharedPtr<FOpenQuery> Open(const FDriver& D) { return D.Window().Queries.Open(); }

	bool Publish(const FDriver& D, FString& Error)
	{
		TSharedPtr<FJsonObject> Reply;
		const bool bDone = D.Window().Bench.Run(TEXT("sync"), MakeShared<FJsonObject>(), Reply, Error);
		D.Window().Refresh();
		return bDone;
	}

	/** Empty when the whole control can be seen in the part of the page that scrolls, else where both are. */
	FString OutOfView(const FDriver& D, const TCHAR* Id)
	{
		const auto Control = D.Find(Id);
		TArray<TSharedRef<SWidget>> Way;
		TSharedPtr<SWidget> Box = Control ? Control->Widget.Pin() : nullptr;
		for (; Box && Box->GetType() != TEXT("SScrollBox"); Box = Box->GetParentWidget()) Way.Insert(Box.ToSharedRef(), 0);
		if (!Box) return TEXT("Nothing scrolls it, or there is no such control.");
		// A widget out of view is not drawn and still tells its last place. The layout knows the present one.
		const FGeometry View = Box->GetPaintSpaceGeometry();
		FGeometry Mine = View;
		TSharedRef<SWidget> Parent = Box.ToSharedRef();
		for (const auto& Step : Way)
		{
			FArrangedChildren Placed(EVisibility::Visible);
			Parent->ArrangeChildren(Mine, Placed);
			const int32 Index = Placed.GetInternalArray().IndexOfByPredicate([&Step](const FArrangedWidget& Item) { return Item.Widget == Step; });
			if (Index == INDEX_NONE) return TEXT("It has no place in the layout.");
			Mine = Placed[Index].Geometry;
			Parent = Step;
		}
		const FSlateRect Own = Mine.GetLayoutBoundingRect(), Page = View.GetLayoutBoundingRect();
		if (Own.Bottom > Own.Top && Own.Top >= Page.Top - 1 && Own.Bottom <= Page.Bottom + 1) return {};
		return FString::Printf(TEXT("%s is at %.0f to %.0f, the page shows %.0f to %.0f"), Id, Own.Top, Own.Bottom, Page.Top, Page.Bottom);
	}

	const TCHAR* Endless = TEXT("WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM n) SELECT count(*) AS total FROM n;");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowQueryBuildTest, "UnrealExtendedSQL.Window.Query.Build", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A query with two joins, a parameter, a fixed value and a sort from nothing: run, saved, changed, published. */
bool FESQLWindowQueryBuildTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::QueryTests;
	const FProjectCopy Project;
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:query")) && D.Value(TEXT("vq:table")) == TEXT("mission"))) return false;
	TestTrue(TEXT("The first graph has run"), D.Words(TEXT("work")).Contains(TEXT("16 rows")) && D.Words(TEXT("work")).Contains(TEXT("Crown of fire")));
	TestTrue(TEXT("Nothing to save yet"), D.IsDisabled(TEXT("saveQuery")) && D.IsDisabled(TEXT("resetQuery")));

	TestTrue(TEXT("Another table starts another query. ") + D.Error(), D.Pick(TEXT("vq:table"), TEXT("progress")) && D.Window().Query == TEXT("select_progress"));
	TestTrue(TEXT("Join by the reference. ") + D.Error(), D.Pick(TEXT("vq:join"), TEXT("mission")) && D.Value(TEXT("vq:left")) == TEXT("a.mission_id") && D.Value(TEXT("vq:right")) == TEXT("b.id"));
	TestTrue(TEXT("A second join. ") + D.Error(), D.Click(TEXT("vqJoin")) && D.Pick(TEXT("vq:join:1"), TEXT("pilot")) && D.Value(TEXT("vq:left:1.0")) == TEXT("a.pilot_id"));
	TestTrue(TEXT("Columns. ") + D.Error(), D.Click(TEXT("proj:state")) && D.Click(TEXT("proj:mission_title")) && D.Click(TEXT("proj:pilot_display_name")));
	TestTrue(TEXT("A parameter with the choices of the column. ") + D.Error(), D.Pick(TEXT("vq:where"), TEXT("b.difficulty")) && D.Pick(TEXT("param:difficulty"), TEXT("Standard")));
	TestTrue(TEXT("A fixed value. ") + D.Error(), D.Click(TEXT("vqFilter")) && D.Pick(TEXT("vq:where:1"), TEXT("a.stars")) && D.Pick(TEXT("vq:op:1"), TEXT(">=")) && D.Pick(TEXT("vq:by:1"), TEXT("value")) && D.Type(TEXT("vq:value:1"), TEXT("1")));
	TestTrue(TEXT("A sort. ") + D.Error(), D.Pick(TEXT("vq:order"), TEXT("stars")) && D.Pick(TEXT("bind:order"), TEXT("DESC")));
	const FString Sql = Open(D)->Sql;
	TestTrue(TEXT("The SQL. ") + Sql, Sql.Contains(TEXT("FROM \"main\".\"progress\" AS a\nLEFT JOIN \"catalog\".\"mission\" AS b\n  ON a.\"mission_id\" = b.\"id\"\nLEFT JOIN \"main\".\"pilot\" AS c\n  ON a.\"pilot_id\" = c.\"id\"\nWHERE b.\"difficulty\" = :difficulty AND a.\"stars\" >= 1\nORDER BY \"stars\" DESC")));
	TestTrue(TEXT("The SQL on the page"), D.Words(TEXT("work")).Contains(TEXT("a.\"stars\" >= 1")));
	TestTrue(TEXT("Two results"), D.Words(TEXT("work")).Contains(TEXT("2 rows")) && D.Words(TEXT("work")).Contains(TEXT("Trace the signal")));
	TestEqual(TEXT("The draft is untouched"), D.Window().Project.Changes, 0);

	TestTrue(TEXT("A name that is taken stays in the dialog. ") + D.Error(), D.Click(TEXT("nameQuery")) && D.Type(TEXT("#newQuery"), TEXT("region_rewards")) && D.Click(TEXT("createQuery")));
	TestEqual(TEXT("The reason"), D.Window().Message(), FString(TEXT("region_rewards is already used. Choose another name.")));
	TestTrue(TEXT("Save. ") + D.Error(), D.Type(TEXT("#newQuery"), TEXT("pilot_results")) && D.Click(TEXT("createQuery")) && !D.Window().HasModal());
	TestTrue(TEXT("It is a query of the project"), D.Window().Query == TEXT("pilot_results") && D.Window().Project.Query(TEXT("pilot_results")) && D.Window().Project.Query(TEXT("pilot_results"))->bVisual);
	TestTrue(TEXT("Nothing left to save"), D.IsDisabled(TEXT("saveQuery")) && D.Has(TEXT("open:pilot_results")));
	const auto Saved = Contract(D, TEXT("pilot_results"));
	if (!TestTrue(TEXT("A contract"), Saved.IsValid())) return false;
	TestEqual(TEXT("Outputs"), Pins(*Saved, TEXT("columns")), FString(TEXT("out_01 pilot_id text, out_02 mission_id text, out_03 stars int64, out_04 mission_title text?, out_05 pilot_display_name text?")));
	TestEqual(TEXT("Only the parameter is an input"), Pins(*Saved, TEXT("parameters")), FString(TEXT("in_01 difficulty text")));
	FString Error;
	TestTrue(TEXT("Publish. ") + Error, Publish(D, Error));
	TestEqual(TEXT("The published SQL"), Project.Read(TEXT("queries/pilot_results.sql")), Sql);

	// A saved pin keeps its ID while it is hidden, and nobody else gets it.
	TestTrue(TEXT("Hide and save. ") + D.Error(), D.Click(TEXT("proj:mission_title")) && D.Click(TEXT("proj:state")) && D.Click(TEXT("saveQuery")));
	TestEqual(TEXT("A new pin gets a new ID"), Pins(*Contract(D, TEXT("pilot_results")), TEXT("columns")), FString(TEXT("out_01 pilot_id text, out_02 mission_id text, out_03 stars int64, out_05 pilot_display_name text?, out_06 state text")));
	TestTrue(TEXT("Show it again. ") + D.Error(), D.Click(TEXT("proj:mission_title")) && D.Click(TEXT("saveQuery")));
	TestTrue(TEXT("The same ID"), Pins(*Contract(D, TEXT("pilot_results")), TEXT("columns")).Contains(TEXT("out_04 mission_title text?")));
	TestTrue(TEXT("Undo. ") + D.Error(), D.Click(TEXT("undo")) && D.Value(TEXT("proj:mission_title")) == TEXT("false"));
	TestTrue(TEXT("The copy follows the draft"), D.IsDisabled(TEXT("saveQuery")));
	// A breaking change of a published query asks for a new version.
	TestTrue(TEXT("Another join type. ") + D.Error(), D.Pick(TEXT("bind:join:1"), TEXT("INNER JOIN")) && D.Has(TEXT("vqVersion")));
	TestTrue(TEXT("Save refuses. ") + D.Error(), D.Click(TEXT("saveQuery")) && D.Window().Message().Contains(TEXT("Raise the version")));
	TestTrue(TEXT("Raise and save. ") + D.Error(), D.Click(TEXT("vqVersion")) && !D.Has(TEXT("vqVersion")) && D.Click(TEXT("saveQuery")) && D.IsDisabled(TEXT("saveQuery")));
	TestEqual(TEXT("Version 2"), Int(*Contract(D, TEXT("pilot_results")), TEXT("version")), 2);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowQueryLongKeyTest, "UnrealExtendedSQL.Window.Query.LongKey", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A join takes all columns of a longer reference, from both ends. Looking for it costs no request for each table. */
bool FESQLWindowQueryLongKeyTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::QueryTests;
	const FProjectCopy Project;
	const FString Profile = Project.Read(TEXT("profile.json")).Replace(TEXT("\"crew_state\","), TEXT("\"crew_state\", \"rating\","));
	const TCHAR* Table = TEXT("CREATE TABLE rating(pilot_id TEXT NOT NULL, mission_id TEXT NOT NULL, words TEXT, PRIMARY KEY(pilot_id, mission_id), FOREIGN KEY(mission_id, pilot_id) REFERENCES progress(mission_id, pilot_id));\n");
	if (!TestTrue(TEXT("Write the project"), Profile.Contains(TEXT("rating")) && FFileHelper::SaveStringToFile(Profile, *(Project.Source / TEXT("profile.json"))) &&
		FFileHelper::SaveStringToFile(Table, *(Project.Source / TEXT("schema/rating.sql"))))) return false;
	FDriver D(Project);
	const auto Pairs = [&D]
	{
		TArray<FString> Result;
		const auto Joins = Open(D)->Joins();
		for (const auto& Pair : Joins.Last().Pairs) Result.Add(Pair.Key + TEXT("=") + Pair.Value);
		return FString::Join(Result, TEXT(" "));
	};
	const FString Whole = TEXT("mission_id=mission_id pilot_id=pilot_id");
	TestTrue(TEXT("From the child. ") + D.Error(), D.Click(TEXT("tab:query")) && D.Pick(TEXT("vq:table"), TEXT("rating")) && D.Pick(TEXT("vq:join"), TEXT("progress")));
	TestEqual(TEXT("Both columns"), Pairs(), Whole);
	TestTrue(TEXT("From the parent. ") + D.Error(), D.Pick(TEXT("vq:table"), TEXT("progress")) && D.Pick(TEXT("vq:join"), TEXT("rating")));
	TestEqual(TEXT("Both columns again"), Pairs(), Whole);
	const int32 Before = ESQL::FToolHost::Get().NumRequests;
	TestTrue(TEXT("The next join. ") + D.Error(), D.Click(TEXT("vqJoin")) && Open(D)->Joins().Num() == 2);
	TestTrue(FString::Printf(TEXT("It asked %d times"), ESQL::FToolHost::Get().NumRequests - Before), ESQL::FToolHost::Get().NumRequests - Before <= 3);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowQueryGraphTest, "UnrealExtendedSQL.Window.Query.Graph", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Nothing that a saved graph contains gets lost, and joins can be changed and removed in any order. */
bool FESQLWindowQueryGraphTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::QueryTests;
	const FProjectCopy Project;
	FDriver D(Project);
	FEFJsonObject Rich;
	UEFJsonLibrary::ParseJsonObject(TEXT(R"({"id":"rich","table":"progress","node":"Rich results","row":"FRichRow","version":3,"retired":["in_07","out_09"],
		"budget":{"class":"background","max_rows":150,"max_steps":9000},
		"join":{"table":"mission","kind":"INNER","pairs":[{"left":"mission_id","right":"id"}]},
		"joins":[{"side":"c","from":"right","table":"region","kind":"LEFT","pairs":[{"left":"region","right":"id"}]},{"side":"d","table":"pilot","kind":"INNER","pairs":[{"left":"pilot_id","right":"id"}]}],
		"columns":[{"id":"out_01","side":"d","column":"display_name","alias":"pilot","member":"PilotName","pin":"localized"},{"id":"out_02","side":"c","column":"name","alias":"region"},
			{"id":"out_03","column":"stars","alias":"best","aggregate":"MAX","type":"int32","nullable":true},{"id":"out_04","side":"right","column":"title","alias":"title","hidden":true}],
		"filters":[{"id":"in_01","column":"stars","op":">=","name":"least","default":1},{"id":"in_02","side":"c","column":"name","op":"!=","value":{"type":"text","value":"Nowhere"},"on":true},
			{"id":"in_03","side":"right","column":"title","op":"IS NOT NULL"}],
		"order":[{"id":"out_03","direction":"DESC"},{"id":"out_01","direction":"ASC"}]})"), Rich);
	if (!TestTrue(TEXT("The graph is JSON"), Rich.IsValid())) return false;
	FString Error;
	if (!TestTrue(TEXT("Save it. ") + Error, D.Window().Call(TEXT("query_save"), Json({{TEXT("id"), TEXT("rich")}, {TEXT("new"), true}, {TEXT("design"), Rich.Object.ToSharedRef()}}), &Error).IsValid())) { AddError(Error); return false; }
	const FString Text = Draft(D, TEXT("queries/rich.contract.json"));
	D.Window().Refresh();
	D.Window().Redraw();
	TestTrue(TEXT("Open it. ") + D.Error(), D.Click(TEXT("tab:query")) && D.Click(TEXT("open:rich")));
	TestTrue(TEXT("Opening changes nothing"), !Open(D)->IsPending() && Compact(Open(D)->Design) == Compact(Rich.Object));
	TestTrue(TEXT("Everything is on the page"), D.Value(TEXT("vq:left:1.0")) == TEXT("b.region") && D.Value(TEXT("vq:join:2")) == TEXT("pilot") && D.Value(TEXT("vq:value:1")) == TEXT("Nowhere")
		&& D.Value(TEXT("vq:on:1")) == TEXT("true") && D.Value(TEXT("vq:op:2")) == TEXT("IS NOT NULL") && D.Value(TEXT("param:least")) == TEXT("1") && D.Value(TEXT("vq:order:1")) == TEXT("out_01"));
	TestTrue(TEXT("Totals and groups"), D.Words(TEXT("work")).Contains(TEXT("Maximum")) && D.Words(TEXT("work")).Contains(TEXT("GROUP BY")));
	TestTrue(TEXT("A sort there and back. ") + D.Error(), D.Pick(TEXT("bind:order"), TEXT("ASC")) && Open(D)->IsPending() && D.Pick(TEXT("bind:order"), TEXT("DESC")) && !Open(D)->IsPending());
	TestTrue(TEXT("Save a change. ") + D.Error(), D.Pick(TEXT("bind:order:1"), TEXT("DESC")) && D.Click(TEXT("saveQuery")));
	TestEqual(TEXT("Only the sort differs"), Draft(D, TEXT("queries/rich.contract.json")), Text.Replace(TEXT("{\"direction\":\"ASC\",\"id\":\"out_01\"}"), TEXT("{\"direction\":\"DESC\",\"id\":\"out_01\"}")));

	// Without its first join the graph loses what hangs on it. The next join takes the place.
	TestTrue(TEXT("Remove the first join. ") + D.Error(), D.Pick(TEXT("vq:join"), TEXT("")) && D.Value(TEXT("vq:join")) == TEXT("pilot") && !D.Has(TEXT("vq:join:1")));
	TestTrue(TEXT("The pilot moved with it. ") + Open(D)->Sql, Open(D)->Sql.Contains(TEXT("b.\"display_name\" AS \"pilot\"")) && Open(D)->Sql.Contains(TEXT("INNER JOIN \"main\".\"pilot\" AS b")));
	TestEqual(TEXT("Removed pins are retired"), FString::Join(Strings(*Open(D)->Design, TEXT("retired")), TEXT(" ")), FString(TEXT("in_02 in_03 in_07 out_02 out_04 out_09")));
	TestTrue(TEXT("Reset. ") + D.Error(), D.Click(TEXT("resetQuery")) && !Open(D)->IsPending() && D.Value(TEXT("vq:join:2")) == TEXT("pilot"));

	// Pairs of a join.
	TestTrue(TEXT("Match another column. ") + D.Error(), D.Click(TEXT("vqPair:0")) && D.Has(TEXT("vqPairDrop:0.1")) && D.Has(TEXT("vq:left:0.1")));
	TestTrue(TEXT("Take it away. ") + D.Error(), D.Click(TEXT("vqPairDrop:0.1")) && !Open(D)->IsPending());
	TestTrue(TEXT("A join from another table. ") + D.Error(), D.Pick(TEXT("vq:left:1.0"), TEXT("a.pilot_id")) && Open(D)->Joins()[1].From == TEXT("left") && D.Pick(TEXT("vq:left:1.0"), TEXT("b.region")) && !Open(D)->IsPending());
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowQueryColumnsTest, "UnrealExtendedSQL.Window.Query.Columns", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Order, names and totals of the outputs. */
bool FESQLWindowQueryColumnsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::QueryTests;
	const FProjectCopy Project;
	FDriver D(Project);
	TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:query")) && D.Pick(TEXT("vq:table"), TEXT("mission")) && D.Click(TEXT("vqColumns")));
	TestTrue(TEXT("The first line cannot go up"), D.IsDisabled(TEXT("outUp:0")) && D.IsDisabled(TEXT("outDown:3")) && !D.IsDisabled(TEXT("outUp:1")));
	TestTrue(TEXT("Rename and move. ") + D.Error(), D.Type(TEXT("vq:outname:2"), TEXT("Gold")) && D.Click(TEXT("applyColumns")) && D.Window().HasModal());
	TestEqual(TEXT("A wrong name"), D.Window().Message(), FString(TEXT("Use lower-case letters, digits and _ for the name of reward.")));
	TestTrue(TEXT("A name twice. ") + D.Error(), D.Type(TEXT("vq:outname:2"), TEXT("title")) && D.Click(TEXT("applyColumns")) && D.Window().Message() == TEXT("Two columns have the name title."));
	TestTrue(TEXT("A good one. ") + D.Error(), D.Type(TEXT("vq:outname:2"), TEXT("gold")) && D.Click(TEXT("outUp:2")) && D.Click(TEXT("applyColumns")) && !D.Window().HasModal());
	TestTrue(TEXT("The new order. ") + Open(D)->Sql, Open(D)->Sql.StartsWith(TEXT("SELECT a.\"id\" AS \"mission_id\",\n       a.\"reward\" AS \"gold\",\n       a.\"title\" AS \"title\",")) && Open(D)->Sql.Contains(TEXT("ORDER BY \"gold\" DESC")));
	TestTrue(TEXT("Cancel changes nothing. ") + D.Error(), D.Click(TEXT("vqColumns")) && D.Click(TEXT("outDrop:0")) && D.Click(TEXT("dismiss")) && Open(D)->Sql.Contains(TEXT("\"mission_id\"")));
	// Missions by region.
	TestTrue(TEXT("Totals. ") + D.Error(), D.Click(TEXT("tab:data")) && D.Click(TEXT("tab:query")) && D.Pick(TEXT("vq:join"), TEXT("")) && D.Click(TEXT("proj:region")) && D.Click(TEXT("proj:title")) && D.Click(TEXT("vqColumns"))
		&& D.Pick(TEXT("vq:outvalue:0"), TEXT("COUNT")) && D.Pick(TEXT("vq:outvalue:1"), TEXT("SUM")) && D.Pick(TEXT("vq:outadd"), TEXT("a.reward")) && D.Click(TEXT("applyColumns")));
	TestTrue(TEXT("Grouped by the rest. ") + Open(D)->Sql, Open(D)->Sql.Contains(TEXT("COUNT(a.\"id\") AS \"mission_id\"")) && Open(D)->Sql.Contains(TEXT("SUM(a.\"reward\") AS \"gold\"")) && Open(D)->Sql.Contains(TEXT("GROUP BY ")));
	TestTrue(TEXT("The page says so"), D.Words(TEXT("work")).Contains(TEXT("GROUP BY")) && D.Words(TEXT("work")).Contains(TEXT("Count")));
	// At least one output stays.
	TestTrue(TEXT("Hide all but one. ") + D.Error(), D.Click(TEXT("proj:mission_id")) && D.Click(TEXT("proj:gold")) && D.Click(TEXT("proj:reward")) && D.Value(TEXT("proj:region")) == TEXT("true"));
	TestTrue(TEXT("The last one. ") + D.Error(), D.Click(TEXT("proj:region")) && D.Value(TEXT("proj:region")) == TEXT("true") && D.Window().Message() == TEXT("The query needs at least one output field."));
	TestTrue(TEXT("Select all. ") + D.Error(), D.Click(TEXT("vq-all")) && D.Value(TEXT("proj:icon")) == TEXT("true") && D.Value(TEXT("proj:objectives_count")) == TEXT("true"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowQuerySqlTest, "UnrealExtendedSQL.Window.Query.Sql", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Handwritten SQL with its contract: typing, inputs, types, budget, errors, saving. */
bool FESQLWindowQuerySqlTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::QueryTests;
	const FProjectCopy Project;
	FDriver D(Project);
	TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:query")) && D.Click(TEXT("open:mission_json")));
	TestTrue(TEXT("It has run"), D.Words(TEXT("work")).Contains(TEXT("16 rows")) && D.Has(TEXT("vq:pin:out_05")) && D.Value(TEXT("vq:maxrows")) == TEXT("100"));
	const FString Sql = TEXT("SELECT id, title, objectives, optional\nFROM mission\nWHERE reward > :least\nORDER BY id;");
	TestTrue(TEXT("Type SQL. ") + D.Error(), D.Type(TEXT("#sqlText"), Sql) && !D.IsDisabled(TEXT("saveQuery")) && D.Value(TEXT("#sqlText")) == Sql);
	TestTrue(TEXT("The old result is marked"), D.Words(TEXT("work")).Contains(TEXT("Result out of date")) || D.Words(TEXT("work")).Contains(TEXT("rows")));
	TestTrue(TEXT("A new input"), D.Has(TEXT("param:least")));
	TestTrue(TEXT("Its value filters. ") + D.Error(), D.Type(TEXT("param:least"), TEXT("300")) && D.Key(TEXT("Ctrl+Enter")) && D.Words(TEXT("work")).Contains(TEXT("3 rows")));
	TestTrue(TEXT("Save. ") + D.Error(), D.Click(TEXT("saveQuery")) && D.IsDisabled(TEXT("saveQuery")));
	auto Saved = Contract(D, TEXT("mission_json"));
	TestEqual(TEXT("Known pins stay, new ones follow"), Pins(*Saved, TEXT("columns")), FString(TEXT("out_01 id text, out_06 title text, out_07 objectives text, out_03 optional bool")));
	TestEqual(TEXT("The input is a number"), Pins(*Saved, TEXT("parameters")), FString(TEXT("in_01 least int64")));
	TestTrue(TEXT("The JSON pin"), Draft(D, TEXT("queries/mission_json.contract.json")).Contains(TEXT("\"pin\": \"json\"")));

	TestTrue(TEXT("A JSON cell opens. ") + D.Error(), D.Click(TEXT("resultJson:0:2")) && D.Words(TEXT("modal")).Contains(TEXT("\"kind\": \"activate\"")) && D.Click(TEXT("dismiss")));
	TestTrue(TEXT("Plan. ") + D.Error(), D.Click(TEXT("plan")) && D.Words(TEXT("work")).Contains(TEXT("Plan ·")) && D.Words(TEXT("work")).Contains(TEXT("SCAN mission")));
	TestTrue(TEXT("The cost check keeps the numbers of the run. ") + D.Words(TEXT("details")), D.Words(TEXT("details")).Contains(TEXT("3 of 100")));

	// The contract.
	TestTrue(TEXT("A default. ") + D.Error(), D.Type(TEXT("vq:default:in_01"), TEXT("many")) && D.Window().Message() == TEXT("Enter a valid Int64 for :least."));
	TestTrue(TEXT("Now a number. ") + D.Error(), D.Type(TEXT("vq:default:in_01"), TEXT("250")) && D.Pick(TEXT("vq:pin:in_01"), TEXT("double")) && D.Type(TEXT("vq:default:in_01"), TEXT("0.1")));
	TestTrue(TEXT("Limits. ") + D.Error(), D.Type(TEXT("vq:maxrows"), TEXT("0")) && D.Window().Message() == TEXT("Enter a whole number of at least 1.") && D.Type(TEXT("vq:maxrows"), TEXT("50")) && D.Pick(TEXT("vq:budget"), TEXT("background")) && D.Type(TEXT("vq:version"), TEXT("2")));
	TestTrue(TEXT("A type that does not fit is shown at its pin. ") + D.Error(), D.Pick(TEXT("vq:pin:out_06"), TEXT("int64")) && D.Click(TEXT("run")) && D.Words(TEXT("details")).Contains(TEXT("Expected int64 for title")));
	TestTrue(TEXT("Back to a text that can be empty. ") + D.Error(), D.Pick(TEXT("vq:pin:out_06"), TEXT("text?")) && D.Click(TEXT("saveQuery")) && D.IsDisabled(TEXT("saveQuery")));
	Saved = Contract(D, TEXT("mission_json"));
	TestTrue(TEXT("All of it is saved"), Int(*Saved, TEXT("version")) == 2 && Int(*Member(*Saved, TEXT("budget")), TEXT("max_rows")) == 50 && Str(*Member(*Saved, TEXT("budget")), TEXT("class")) == TEXT("background"));
	TestTrue(TEXT("The short number"), Draft(D, TEXT("queries/mission_json.contract.json")).Contains(TEXT("\"default\": 0.1\n")));
	// A frame query needs values that every build measures it with.
	TestTrue(TEXT("Frame. ") + D.Error(), D.Pick(TEXT("vq:budget"), TEXT("frame")) && D.Words(TEXT("details")).Contains(TEXT("least = ")) && D.Has(TEXT("vqFixture")) && D.Click(TEXT("resetQuery")));

	// What a person types by mistake.
	const auto Shows = [&](const TCHAR* Text, const TCHAR* Reason)
	{
		TestTrue(FString(Text) + TEXT(" → ") + Reason + TEXT(". ") + D.Error(), D.Type(TEXT("#sqlText"), Text) && D.Click(TEXT("run")) && D.Words(TEXT("work")).Contains(Reason) && D.Words(TEXT("work")).Contains(TEXT("Query failed")));
	};
	Shows(TEXT("DELETE FROM pilot"), TEXT("A query only reads. Save it as a command to change data."));
	Shows(TEXT("SELECT nope FROM mission"), TEXT("no such column: nope"));
	Shows(TEXT("SELECT 1 AS a; SELECT 2 AS b"), TEXT("Run one statement at a time."));
	Shows(TEXT(""), TEXT("Enter a single query that returns columns."));
	TestTrue(TEXT("Saving it is refused too. ") + D.Error(), D.Click(TEXT("saveQuery")) && !D.IsDisabled(TEXT("saveQuery")) && !D.Window().Message().IsEmpty());
	TestEqual(TEXT("And the draft still has the good text"), Draft(D, TEXT("queries/mission_json.sql")), Sql + TEXT("\n"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowQueryRunTest, "UnrealExtendedSQL.Window.Query.Run", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A slow query leaves the window usable, can be cancelled, and stops at its limit. */
bool FESQLWindowQueryRunTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::QueryTests;
	const FProjectCopy Project;
	FDriver D(Project);
	TestTrue(TEXT("Scratch SQL from the graph. ") + D.Error(), D.Click(TEXT("tab:query")) && D.Click(TEXT("manual")) && D.Window().Query == TEXT("scratch"));
	TestTrue(TEXT("It keeps the result and the values"), D.Words(TEXT("work")).Contains(TEXT("16 rows")) && D.Value(TEXT("param:pilot")) == TEXT("ada") && D.Value(TEXT("param:minimum")) == TEXT("0"));
	TestTrue(TEXT("Type. ") + D.Error(), D.Type(TEXT("#sqlText"), Endless));
	D.Patience = .3;
	const double Start = FPlatformTime::Seconds();
	TestTrue(TEXT("Run. ") + D.Error(), D.Click(TEXT("run")) && D.Has(TEXT("cancelRun")) && D.Words(TEXT("work")).Contains(TEXT("Running")));
	TestTrue(TEXT("Other tabs work meanwhile. ") + D.Error(), D.Click(TEXT("tab:data")) && D.Click(TEXT("tab:query")) && D.Has(TEXT("cancelRun")));
	TestTrue(TEXT("Cancel. ") + D.Error(), D.Click(TEXT("cancelRun")) && !D.Has(TEXT("cancelRun")) && D.Words(TEXT("work")).Contains(TEXT("Cancelled.")));
	TestTrue(TEXT("Long before the limit"), FPlatformTime::Seconds() - Start < 3.5);
	D.Patience = 10;
	const double Second = FPlatformTime::Seconds();
	TestTrue(TEXT("Run to the limit. ") + D.Error(), D.Click(TEXT("run")) && D.Words(TEXT("work")).Contains(TEXT("Preview stopped at the 4 second limit.")));
	const double Took = FPlatformTime::Seconds() - Second;
	TestTrue(FString::Printf(TEXT("Four seconds, not %.1f"), Took), Took > 3.5 && Took < 7);
	TestTrue(TEXT("A newer run takes the place of an older one. ") + D.Error(), D.Type(TEXT("#sqlText"), TEXT("SELECT 7 AS seven")) && D.Click(TEXT("run")) && D.Words(TEXT("work")).Contains(TEXT("seven")));
	TestTrue(TEXT("Rows are capped"), D.Type(TEXT("#sqlText"), TEXT("WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM n WHERE x < 500) SELECT x FROM n")) && D.Click(TEXT("run")) && D.Words(TEXT("work")).Contains(TEXT("200+ rows")) && D.Words(TEXT("details")).Contains(TEXT("200+ of 200")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowQueryCommandTest, "UnrealExtendedSQL.Window.Query.Command", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A command is rehearsed on a copy, shows its changed rows, and is refused when the numbers do not fit. */
bool FESQLWindowQueryCommandTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::QueryTests;
	const FProjectCopy Project;
	FDriver D(Project);
	const FString Sql = TEXT("UPDATE progress SET stars = min(3, stars + 1) WHERE pilot_id = :pilot_id AND mission_id = :mission_id;");
	D.Window().Remember(TEXT("query text"), Sql, false);
	D.Window().Dispatch(TEXT("queryText:json_path"));
	D.Settle();
	TestTrue(TEXT("Another screen opened SQL text, not run"), D.Window().Tab == TEXT("query") && D.Value(TEXT("#sqlText")) == Sql && D.Words(TEXT("work")).Contains(TEXT("Run the query to see its rows.")));
	TestTrue(TEXT("A write is a command. ") + D.Error(), D.Click(TEXT("nameQuery")) && D.Value(TEXT("bind:queryKind")) == TEXT("command") && D.Type(TEXT("#newQuery"), TEXT("add_star")) && D.Click(TEXT("createQuery")));
	TestTrue(TEXT("It is in the project"), D.Window().Project.Query(TEXT("add_star")) && D.Window().Project.Query(TEXT("add_star"))->bCommand && D.Label(TEXT("run")) == TEXT("Rehearse") && D.IsDisabled(TEXT("plan")));
	TestTrue(TEXT("It waits"), D.Words(TEXT("work")).Contains(TEXT("Rehearse the command to see what it changes.")));
	const int32 Changes = D.Window().Project.Changes;
	TestTrue(TEXT("Rehearse. ") + D.Error(), D.Pick(TEXT("param:mission_id"), TEXT("beacon")) && D.Click(TEXT("run")) && D.Words(TEXT("work")).Contains(TEXT("UPDATE \"progress\" SET \"stars\"=3 WHERE \"pilot_id\"='ada' AND \"mission_id\"='beacon';")) && D.Words(TEXT("work")).Contains(TEXT("1 statement")));
	D.Window().Refresh();
	TestEqual(TEXT("Nothing of it stays"), D.Window().Project.Changes, Changes);
	TestTrue(TEXT("Refused. ") + D.Error(), D.Pick(TEXT("param:mission_id"), TEXT("rift")) && D.Click(TEXT("run")) && D.Words(TEXT("work")).Contains(TEXT("add_star statement 1: affected row check failed")));
	TestTrue(TEXT("With a reason of its own. ") + D.Error(), D.Type(TEXT("vq:refused:0"), TEXT("no_result")) && D.Click(TEXT("run")) && D.Words(TEXT("work")).Contains(TEXT("add_star statement 1: no_result")));
	D.Window().Remember(TEXT("query text"), TEXT("SELECT 1 AS one"), false);
	D.Window().Dispatch(TEXT("queryText:json_path"));
	D.Settle();
	TestTrue(TEXT("Another query does not show the error of this one"), D.Words(TEXT("work")).Contains(TEXT("Run the query to see its rows.")) && !D.Words(TEXT("work")).Contains(TEXT("no_result")));
	TestTrue(TEXT("Back. ") + D.Error(), D.Click(TEXT("open:add_star")) && D.Value(TEXT("vq:refused:0")) == TEXT("no_result"));
	TestTrue(TEXT("Or with no row expected. ") + D.Error(), D.Type(TEXT("vq:expect:0"), TEXT("0")) && D.Click(TEXT("run")) && D.Words(TEXT("work")).Contains(TEXT("No row changes.")));
	TestTrue(TEXT("Save. ") + D.Error(), D.Click(TEXT("saveQuery")) && Draft(D, TEXT("commands/add_star.contract.json")).Contains(TEXT("\"refused_as\"")));
	FString Error;
	TestTrue(TEXT("Publish. ") + Error, Publish(D, Error));
	TestEqual(TEXT("The published command"), Project.Read(TEXT("commands/add_star.sql")), Sql + TEXT("\n"));
	TestTrue(TEXT("Delete. ") + D.Error(), D.Click(TEXT("deleteQuery")) && D.Click(TEXT("deleteQueryOk:add_star")) && !D.Window().Project.Query(TEXT("add_star")) && D.Window().Query != TEXT("add_star"));
	TestTrue(TEXT("Undo brings it back. ") + D.Error(), D.Click(TEXT("undo")) && D.Window().Project.Query(TEXT("add_star")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowQueryCostTest, "UnrealExtendedSQL.Window.Query.Cost", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** The cost check uses SQLite's plan, and its index goes into the design of the table. */
bool FESQLWindowQueryCostTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::QueryTests;
	const FProjectCopy Project;
	FDriver D(Project);
	FString Copied;
	D.Window().Outside.Copy = [&Copied](const FString& Text) { Copied = Text; };
	TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:query")) && D.Pick(TEXT("vq:table"), TEXT("region")) && D.Pick(TEXT("vq:table"), TEXT("audit_log")) && D.Window().Query == TEXT("select_audit_log"));
	D.Window().Dispatch(TEXT("visualFor:progress"));
	D.Settle();
	TestTrue(TEXT("A filter without an index. ") + D.Error(), D.Pick(TEXT("vq:where"), TEXT("mission_id")) && D.Pick(TEXT("vq:order"), TEXT("")) && D.Pick(TEXT("vq:order"), TEXT("")));
	const FString Before = D.Words(TEXT("details"));
	TestTrue(TEXT("Warned. ") + Before, Before.Contains(TEXT("Frame budget warning")) && Before.Contains(TEXT("It reads every row of progress.")) && Before.Contains(TEXT("CREATE INDEX \"ix_progress__mission_id\" ON \"progress\" (\"mission_id\");")));
	TestTrue(TEXT("The real numbers. ") + Before, Before.Contains(TEXT("Interaction")) && Before.Contains(TEXT("of 100")) && Before.Contains(TEXT("of 60000")) && !Before.Contains(TEXT("Up to")));
	TestTrue(TEXT("Copy. ") + D.Error(), D.Click(TEXT("copyIndex")) && Copied == TEXT("CREATE INDEX \"ix_progress__mission_id\" ON \"progress\" (\"mission_id\");"));
	TestTrue(TEXT("Copy SQL. ") + D.Error(), D.Click(TEXT("copyQuery")) && Copied == Open(D)->Sql);
	TestTrue(TEXT("Add it. ") + D.Error(), D.Click(TEXT("addIndex")) && D.Window().Project.Table(TEXT("progress"))->Column(TEXT("mission_id"))->bIndexed);
	const FString After = D.Words(TEXT("details"));
	TestTrue(TEXT("The warning is gone. ") + After, After.Contains(TEXT("No plan warnings")) && !D.Has(TEXT("addIndex")));
	FString Error;
	TestTrue(TEXT("Publish. ") + Error, Publish(D, Error));
	TestTrue(TEXT("The index is in the schema"), Project.Read(TEXT("schema/progress.generated.sql")).Contains(TEXT("CREATE INDEX \"ix_progress__mission_id\" ON \"progress\" (\"mission_id\");")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowQueryUnsavedTest, "UnrealExtendedSQL.Window.Query.Unsaved", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Unsaved changes survive other tabs, never overwrite a newer file, and are asked for before they would be lost. */
bool FESQLWindowQueryUnsavedTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::QueryTests;
	const FProjectCopy Project;
	FDriver D(Project);
	TestTrue(TEXT("Change a graph and a text. ") + D.Error(), D.Click(TEXT("tab:query")) && D.Click(TEXT("proj:region")) && D.Click(TEXT("open:pilot_scores")) && D.Type(TEXT("#sqlText"), TEXT("SELECT pilot_id FROM progress;")));
	TestTrue(TEXT("Elsewhere and back. ") + D.Error(), D.Click(TEXT("tab:schema")) && D.Click(TEXT("tab:query")) && D.Value(TEXT("#sqlText")) == TEXT("SELECT pilot_id FROM progress;") && !D.IsDisabled(TEXT("saveQuery")));
	TestTrue(TEXT("The graph too. ") + D.Error(), D.Click(TEXT("visual")) && D.Window().Query == TEXT("list_missions") && D.Value(TEXT("proj:region")) == TEXT("true"));
	TestFalse(TEXT("Closing asks"), CanClose(D.Root()));
	D.Settle();
	TestTrue(TEXT("Both are named. ") + D.Words(TEXT("modal")), D.Words(TEXT("modal")).Contains(TEXT("list_missions")) && D.Words(TEXT("modal")).Contains(TEXT("pilot_scores")));
	TestTrue(TEXT("Stay. ") + D.Error(), D.Click(TEXT("dismiss")) && D.Click(TEXT("tab:data")));
	TestFalse(TEXT("Also from another tab"), CanClose(D.Root()));
	D.Settle();
	TestTrue(TEXT("Save and go on. ") + D.Error(), D.Click(TEXT("queryKeep")) && D.Window().Project.Changes == 4);
	TestTrue(TEXT("Now it closes"), CanClose(D.Root()));

	// Ctrl+S saves the open query. Another program's change is not overwritten.
	TestTrue(TEXT("Ctrl+S. ") + D.Error(), D.Click(TEXT("tab:query")) && D.Click(TEXT("proj:icon")) && D.Key(TEXT("Ctrl+S")) && D.IsDisabled(TEXT("saveQuery")) && Draft(D, TEXT("queries/list_missions.sql")).Contains(TEXT("\"icon\"")));
	TestTrue(TEXT("Change again. ") + D.Error(), D.Click(TEXT("proj:optional")));
	const FString Path = TEXT("queries/list_missions"), Newer = Draft(D, Path + TEXT(".sql"));
	FString Error;
	const auto Other = D.Window().Bench;
	TSharedPtr<FJsonObject> Reply;
	TestTrue(TEXT("Somebody undoes the save"), Other.Run(TEXT("undo"), MakeShared<FJsonObject>(), Reply, Error));
	TestTrue(TEXT("Refused. ") + D.Error(), D.Click(TEXT("saveQuery")) && D.Window().Message().Contains(TEXT("changed since it was opened")));
	TestTrue(TEXT("Reset takes the newer text. ") + D.Error(), D.Click(TEXT("resetQuery")) && D.Value(TEXT("proj:icon")) == TEXT("false") && D.IsDisabled(TEXT("saveQuery")));

	// A table that a graph uses can change.
	TestTrue(TEXT("Discard. ") + D.Error(), D.Click(TEXT("proj:icon")) && D.Click(TEXT("menu:File")) && D.Click(TEXT("discard")) && D.Click(TEXT("discardOk")) && D.Value(TEXT("proj:icon")) == TEXT("false") && D.Window().Project.Changes == 0);
	return !HasAnyErrors();
}

namespace ESQL::Window::QueryTests
{
	/** Another project in place of an opened file: it answers the same requests and refuses to save. */
	class FOtherSource final : public IQuerySource
	{
	public:
		explicit FOtherSource(const FESQLWorkbench& InBench) : Bench(InBench)
		{
			if (const auto Reply = Call(TEXT("overview"))) Data = FProject::Read(Reply.ToSharedRef());
			Data.Queries.Reset(); // A file has none.
		}

		virtual const FProject& Project() const override { return Data; }
		virtual TSharedPtr<FJsonObject> Call(const FString& Action, const TSharedPtr<FJsonObject>& Request = nullptr, FString* OutError = nullptr) override
		{
			TSharedPtr<FJsonObject> Reply;
			FString Error;
			Actions.Add(Action);
			const bool bDone = Bench.Run(Action, Request ? Request.ToSharedRef() : MakeShared<FJsonObject>(), Reply, Error);
			if (OutError) *OutError = Error;
			return bDone ? Reply : nullptr;
		}
		virtual void Later(const FString& Slot, const FString& Action, const TSharedRef<FJsonObject>& Request, FDone Done, double Delay) override
		{
			// The answer comes in a later frame, as from every real source.
			W->Later(TEXT("other ") + Slot, TEXT("query_info"), MakeShared<FJsonObject>(), [this, Action, Request, Done = MoveTemp(Done)](const TSharedPtr<FJsonObject>&, const FString&)
			{
				FString Error;
				const auto Reply = Call(Action, Request, &Error);
				Done(Reply, Error);
			}, Delay);
		}
		virtual void Drop(const FString& Slot) override { W->Drop(TEXT("other ") + Slot); }
		virtual FString Locked() const override { return TEXT("Belongs to a project"); }
		virtual bool IsShown() const override { return true; }
		virtual void Show() override { W->Redraw(); }
		virtual FString& Query() override { return OpenId; }
		virtual FString& Table() override { return First; }

		/** The window that shows the page. */
		FWindow* W = nullptr;
		FESQLWorkbench Bench;
		FProject Data;
		FString OpenId, First = TEXT("pilot");
		TArray<FString> Actions;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowQuerySourceTest, "UnrealExtendedSQL.Window.Query.Source", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** The page on something that is no project. What the project has open waits untouched. */
bool FESQLWindowQuerySourceTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::QueryTests;
	const FProjectCopy Project, Other;
	FDriver D(Project);
	TestTrue(TEXT("An unsaved change of the project. ") + D.Error(), D.Click(TEXT("tab:query")) && D.Click(TEXT("proj:region")) && !D.IsDisabled(TEXT("saveQuery")));

	const auto Source = MakeShared<FOtherSource>(Other.Bench());
	const auto Tabs = FScreenEntry::All().FindRef(TEXT("pie"));
	FScreenEntry::All().Add(TEXT("pie"), [Source](FWindow& W) { Source->W = &W; return MakeQueryScreen(W, Source); });
	ON_SCOPE_EXIT { FScreenEntry::All().Add(TEXT("pie"), Tabs); };
	FDriver File(Project);
	Source->Actions.Reset();
	TestTrue(TEXT("The page of the file. ") + File.Error(), File.Click(TEXT("tab:pie")) && File.Value(TEXT("vq:table")) == TEXT("pilot") && Source->OpenId == TEXT("select_pilot"));
	TestTrue(TEXT("Saving is off, with the reason"), File.IsDisabled(TEXT("saveQuery")) && File.IsDisabled(TEXT("resetQuery")) && File.IsDisabled(TEXT("nameQuery")) && File.Find(TEXT("nameQuery"))->Tip == TEXT("Belongs to a project"));
	TestTrue(TEXT("Edit SQL instead"), File.Has(TEXT("dbSQL")) && !File.Has(TEXT("vq:benchmark")) && File.Words(TEXT("details")).Contains(TEXT("reads the opened file")));
	TestTrue(TEXT("The builder works. ") + File.Error(), File.Pick(TEXT("vq:where"), TEXT("crew_id")) && File.Pick(TEXT("vq:by"), TEXT("value")) && File.Words(TEXT("work")).Contains(TEXT("rows")) && File.Click(TEXT("plan")));
	TestTrue(TEXT("An index to copy, not to add. ") + File.Error(), File.Pick(TEXT("vq:table"), TEXT("progress")) && File.Pick(TEXT("vq:where"), TEXT("mission_id")) && File.Pick(TEXT("vq:order"), TEXT("")) && File.Pick(TEXT("vq:order"), TEXT(""))
		&& File.Has(TEXT("copyIndex")) && !File.Has(TEXT("addIndex")));
	TestTrue(TEXT("SQL works. ") + File.Error(), File.Click(TEXT("manual")) && File.Type(TEXT("#sqlText"), TEXT("SELECT count(*) AS pilots FROM pilot")) && File.Click(TEXT("run")) && File.Words(TEXT("work")).Contains(TEXT("pilots")));
	TestTrue(TEXT("Back to the graph. ") + File.Error(), File.Click(TEXT("visual")) && Source->OpenId == TEXT("select_progress"));
	TestTrue(TEXT("Ctrl+S has nothing to save. ") + File.Error(), File.Key(TEXT("Ctrl+S")));
	for (const TCHAR* Action : {TEXT("file_read"), TEXT("file_save"), TEXT("query_save"), TEXT("schema_info"), TEXT("schema_apply")})
		TestFalse(FString(TEXT("Never asked for ")) + Action, Source->Actions.Contains(Action));
	TestTrue(TEXT("The project's queries know nothing of it"), !File.Window().Queries.Has(TEXT("select_pilot")) && !File.Window().Queries.Has(TEXT("scratch")));
	TestTrue(TEXT("The project's own change still waits"), !D.IsDisabled(TEXT("saveQuery")) && D.Value(TEXT("proj:region")) == TEXT("true"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowQueryScrollTest, "UnrealExtendedSQL.Window.Query.Scroll", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Every change draws a long page again. The control that made it stays in view, also in a small window. */
bool FESQLWindowQueryScrollTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::QueryTests;
	for (const FIntPoint Size : {FIntPoint(1280, 800), FIntPoint(900, 700)})
	{
		const FProjectCopy Project;
		FDriver D(Project, Size);
		TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:query")));
		const auto Pick = [&](const TCHAR* Id, const TCHAR* Value)
		{
			const FString Title = FString::Printf(TEXT("%dx%d, %s = %s. "), Size.X, Size.Y, Id, Value);
			TestTrue(Title + D.Error(), D.Pick(Id, Value));
			TestEqual(Title, OutOfView(D, Id), FString());
		};
		// Two joins make a page that is much longer than the window, with a SELECT of many lines.
		Pick(TEXT("vq:table"), TEXT("progress"));
		Pick(TEXT("vq:join"), TEXT("mission"));
		TestTrue(TEXT("Another join. ") + D.Error(), D.Click(TEXT("vqJoin")));
		Pick(TEXT("vq:join:1"), TEXT("pilot"));
		TestTrue(TEXT("A tick. ") + D.Error(), D.Click(TEXT("proj:pilot_display_name")));
		TestEqual(TEXT("A tick stays in view"), OutOfView(D, TEXT("proj:pilot_display_name")), FString());
		Pick(TEXT("vq:where"), TEXT("b.difficulty"));
		Pick(TEXT("vq:op"), TEXT("!="));
		Pick(TEXT("vq:order"), TEXT("stars"));
		Pick(TEXT("bind:order"), TEXT("DESC"));
		Pick(TEXT("bind:order"), TEXT("ASC"));
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowQuerySizesTest, "UnrealExtendedSQL.Window.Query.Sizes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** The page works at every size that people use, also in a narrow docked tab. */
bool FESQLWindowQuerySizesTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::QueryTests;
	const FProjectCopy Project;
	FDriver D(Project);
	FString Exported;
	const FString Target = Project.Root / TEXT("export.sql");
	D.Window().Outside.SaveFile = [&](const FString&, const FString&, const FString& Name, const FString&, FString& Path) { Exported = Name; Path = Target; return true; };
	TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:query")));
	for (const FIntPoint Size : {FIntPoint(1600, 960), FIntPoint(1280, 800), FIntPoint(900, 700)})
	{
		D.Resize(Size);
		const FString Title = FString::Printf(TEXT("%dx%d. "), Size.X, Size.Y);
		// Click fails when a control is cut off or covered.
		TestTrue(Title + D.Error(), D.Click(TEXT("proj:rewards")) && D.Click(TEXT("proj:rewards")) && D.Click(TEXT("vqColumns")) && D.Click(TEXT("dismiss")) && D.Click(TEXT("run")) && D.Click(TEXT("plan")) && D.Click(TEXT("run")));
		TestTrue(Title + D.Error(), D.Pick(TEXT("bind:order"), TEXT("ASC")) && D.Pick(TEXT("bind:order"), TEXT("DESC")));
		TestTrue(Title + D.Error(), D.Click(TEXT("copyQuery")) && D.Click(TEXT("queryFile")));
	}
	FString Text;
	FFileHelper::LoadFileToString(Text, *Target);
	TestTrue(TEXT("The exported file"), Exported == TEXT("list_missions.sql") && Text == Project.Read(TEXT("queries/list_missions.sql")));
	return !HasAnyErrors();
}

#endif
