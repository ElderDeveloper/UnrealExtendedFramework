// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContentFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGBlueprint.h"
#include "ESQLSubsystem.h"
#include "Misc/FileHelper.h"
#include "Testing/EFTestHelpers.h"

/** Try a file of the editor: -ESGContent=C:/My.db -ESGContentReport=C:/report.json. Without the first word there is nothing to do. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGContentFile, "UnrealExtendedSQLGameplay.Content.File", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGContentFile::RunTest(const FString&)
{
	using namespace ESG;
	FString File, Target;
	if (!FParse::Value(FCommandLine::Get(),TEXT("ESGContent="),File)) return true;
	Tests::FContentWorld World(*this,File);
	if (!World.Sql.Open() || !World.Watch()) return false;
	auto Out = MakeShared<FJsonObject>();
	Out->SetNumberField(TEXT("seconds"),World.Seconds);
	Out->SetObjectField(TEXT("report"),Clone(*World.Report));
	Out->SetStringField(TEXT("stalled"),World.Stalled);
	const auto State = World.Rows();
	int32 Rows = 0;
	for (const auto& Module : State->Values)
		if (const auto* Families = Obj(*State,Module.Key)) for (const auto& Family : Families->Values) if (const auto* All = Obj(*Families,Family.Key)) Rows += All->Values.Num();
	Out->SetNumberField(TEXT("rows"),Rows);
	const auto Notices = Content::Of(*World.Sql.Db);
	Out->SetNumberField(TEXT("definitions"),Notices ? Notices->Records.Num() : 0);
	// The second opening finds everything as it left it.
	if (!World.Sql.Reopen() || !World.Watch()) return false;
	Out->SetNumberField(TEXT("seconds_again"),World.Seconds);
	Out->SetObjectField(TEXT("report_again"),World.Report);
	if (FParse::Value(FCommandLine::Get(),TEXT("ESGContentReport="),Target))
	{
		if (FParse::Param(FCommandLine::Get(),TEXT("ESGContentState"))) Out->SetObjectField(TEXT("state"),State);
		FFileHelper::SaveStringToFile(Json(*Out),*Target,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
	return true;
}

namespace
{
	const TCHAR* const Example = TEXT("Saltmere/Saltmere.db");
	constexpr auto ContentFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	/** What the report says about one place of the file. */
	FString ReasonAt(const FJsonObject& Report, const FString& Place)
	{
		for (const auto& Problem : ESG::Arr(Report,TEXT("problems"))) if (ESG::Str(*Problem->AsObject(),TEXT("record")) == Place) return ESG::Str(*Problem->AsObject(),TEXT("reason"));
		return {};
	}
	/** All fourteen modules are here. A project that has fewer cannot take the whole example. */
	bool HasEverything(FAutomationTestBase& Test)
	{
		for (const TCHAR* Name : {TEXT("attributes"),TEXT("items"),TEXT("effects"),TEXT("dynamic_actions"),TEXT("progression"),TEXT("quests"),TEXT("loot"),TEXT("dialogue"),TEXT("interactions"),TEXT("director"),TEXT("scenarios"),TEXT("simulation")})
			if (!UESGBlueprint::IsGameplayFeatureLoaded(Name)) { Test.AddInfo(FString::Printf(TEXT("Skipped, because %s is not loaded."),Name)); return false; }
		return true;
	}
}

/** The example of this plugin goes into a new world as a whole, and the next opening finds nothing to do. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGContentExample, "UnrealExtendedSQLGameplay.Content.Example", ContentFlags)
bool FESGContentExample::RunTest(const FString&)
{
	using namespace ESG;
	if (!HasEverything(*this)) return true;
	Tests::FContentWorld World(*this,Example);
	if (!World.Sql.Open() || !World.Watch()) return false;
	const auto Known = Content::Of(*World.Sql.Db);
	if (!TestTrue(TEXT("The file is read"),Known.IsValid())) return false;
	TestEqual(TEXT("Nothing is stalled"),World.Stalled,FString());
	TestEqual(TEXT("Nothing is refused"),Int(*World.Report,TEXT("problem_count")),int64(0));
	TestEqual(TEXT("Every definition is installed"),World.Count(TEXT("installed")),int64(Known->Records.Num()));
	TSet<FString> Kinds;
	for (const auto& Record : Known->Records) Kinds.Add(Record.Kind);
	for (const TCHAR* Kind : {TEXT("fact"),TEXT("event"),TEXT("setting"),TEXT("group"),TEXT("attribute"),TEXT("attribute_set"),TEXT("effect"),TEXT("use"),TEXT("container"),TEXT("item"),TEXT("recipe"),TEXT("loot_table"),
		TEXT("track"),TEXT("quest"),TEXT("dialogue"),TEXT("modifier"),TEXT("action"),TEXT("object"),TEXT("encounter"),TEXT("scenario"),TEXT("place"),TEXT("person"),TEXT("line"),TEXT("rule"),TEXT("schedule")})
		TestTrue(FString::Printf(TEXT("The example has a %s"),Kind),Kinds.Contains(Kind));
	// What the game has to do itself is named, and nothing else is left out.
	TSet<FString> Left;
	for (const auto& Line : Known->Summary()) Left.Add(Str(*Line->AsObject(),TEXT("table")) + TEXT(" ") + Str(*Line->AsObject(),TEXT("reason")));
	const TSet<FString> Expected = {TEXT("editor_translation outdated"),TEXT("director_query in_a_closed_area"),TEXT("item_recipe_def reserves_instead"),
		TEXT("rule_def debts_are_records"),TEXT("scenario_phase the_game_takes_the_stakes"),TEXT("scenario_phase the_game_shows_it"),TEXT("simulation_scene the_game_sells_it"),TEXT("rule_group the_game_joins_people"),TEXT("rule_setting belongs_to_a_job")};
	for (const FString& Line : Left.Difference(Expected)) AddError(TEXT("Left out: ") + Line);
	for (const FString& Line : Expected.Difference(Left)) AddError(TEXT("No longer left out: ") + Line);
	const FString Before = Json(*World.Rows()->GetObjectField(TEXT("rules"))->GetObjectField(TEXT("content")));
	if (!World.Sql.Reopen() || !World.Watch()) return false;
	for (const TCHAR* What : {TEXT("installed"),TEXT("changed"),TEXT("renamed"),TEXT("removed"),TEXT("refused"),TEXT("kept")}) TestEqual(FString(TEXT("The second time nothing is ")) + What,World.Count(What),int64(0));
	TestEqual(TEXT("The scope keeps its editions"),Json(*World.Rows()->GetObjectField(TEXT("rules"))->GetObjectField(TEXT("content"))),Before);
	return true;
}

/** A small page takes a part, and the next ones take the rest. Whatever the pages cut the work into, a definition that is
 * wrong is reported once. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGContentPages, "UnrealExtendedSQLGameplay.Content.Pages", ContentFlags)
bool FESGContentPages::RunTest(const FString&)
{
	using namespace ESG;
	if (!HasEverything(*this)) return true;
	auto OpenAll = [this](Tests::FContentWorld& World, int32 Limit, int32& Pages)
	{
		auto Answer = MakeShared<FJsonObject>();
		FString Problem = TEXT("not yet");
		if (!World.Sql.Open()) return Answer;
		Content::Load(World.Sql.Db.ToSharedRef(),[&](const FString& Reason) { Problem = Reason; });
		World.Sql.Drain();
		TestEqual(TEXT("The file is read"),Problem,FString());
		bool bMore = true;
		for (Pages = 0; bMore && Pages < 200;)
		{
			FESGRequest R;
			R.Scope = TEXT("test_world");
			R.Issuer = TEXT("host");
			R.Request = FString::Printf(TEXT("open_%d"),++Pages);
			R.Input = FString::Printf(TEXT(R"({"do":"rule_open","session":"first","limit":%d})"),Limit);
			const auto Reply = World.Sql.Run(R);
			if (!TestTrue(TEXT("The page is taken ") + Reply.Reason + TEXT(" ") + Reply.Where,Reply.bAccepted)) break;
			Answer = Parse(Reply.Output);
			bMore = Bool(*Answer,TEXT("more"));
		}
		return Answer;
	};
	int32 Pages = 0;
	{
		Tests::FContentWorld World(*this,Example);
		const auto Answer = OpenAll(World,1,Pages);
		TestTrue(FString::Printf(TEXT("%d small pages"),Pages),Pages > 14 && Pages < 200);
		TestEqual(TEXT("Together they have everything"),Int(Ensure(*Answer,TEXT("content")),TEXT("installed")),int64(Content::Of(*World.Sql.Db)->Records.Num()));
	}
	// The rows of a story that breaks one in every table.
	const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQLGameplay"));
	FString Story;
	if (!Plugin || !FFileHelper::LoadFileToString(Story,*(Plugin->GetBaseDir() / TEXT("Tests/Scenarios/content/a_broken_row_in_every_table.json")))) return TestTrue(TEXT("The story is there"),false);
	TArray<FString> Broken;
	const auto Steps = Parse(Story);
	for (const auto& Step : Arr(*Steps,TEXT("steps"))) for (const auto& V : Arr(*Step->AsObject(),TEXT("content"))) Broken.Add(V->AsString());
	FString Before;
	for (const int32 Limit : {1,3,64})
	{
		Tests::FContentWorld World(*this,Example);
		if (!World.File.Edit(Broken)) return false;
		const auto Answer = OpenAll(World,Limit,Pages);
		TArray<FString> Told;
		for (const auto& V : Arr(*Answer,TEXT("problems"))) Told.Add(Str(*V->AsObject(),TEXT("record")) + TEXT(" ") + Str(*V->AsObject(),TEXT("reason")));
		TestTrue(FString::Printf(TEXT("There are faults, on %d pages"),Pages),Told.Num() > 15);
		TestEqual(TEXT("Each of them is told once"),TSet<FString>(Told).Num(),Told.Num());
		TestEqual(TEXT("And counted once"),Int(*Answer,TEXT("problem_count")),int64(Told.Num()));
		Told.Sort();
		const FString All = FString::Join(Told,TEXT("\n"));
		if (!Before.IsEmpty()) TestEqual(TEXT("They are the same ones, however large a page is"),All,Before);
		Before = All;
	}
	return true;
}

/** Something that the file does not have can come from the game. A name that nobody knows holds back only what uses it. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGContentNames, "UnrealExtendedSQLGameplay.Content.NamesOfTheGame", ContentFlags)
bool FESGContentNames::RunTest(const FString&)
{
	using namespace ESG;
	if (!HasEverything(*this)) return true;
	Tests::FContentWorld World(*this,Example);
	if (!World.Sql.Open() || !World.Watch()) return false;
	const TCHAR* const Place = TEXT("item_recipe_def/smelt_iron/inputs[0].item");
	if (!World.Edit({TEXT(R"(UPDATE item_recipe_def SET inputs='[{"item":"meteor_ore","count":2}]' WHERE item_recipe_id='smelt_iron')")})) return false;
	TestEqual(TEXT("Nobody knows this ore"),ReasonAt(*World.Report,Place),FString(TEXT("unknown_item")));
	TestEqual(TEXT("One definition waits"),World.Count(TEXT("refused")),int64(1));
	TestEqual(TEXT("It keeps its last edition"),Str(*Arr(*Content::Held(*World.Rows(),TEXT("items"),TEXT("recipes"),TEXT("smelt_iron")),TEXT("price"))[0]->AsObject(),TEXT("item")),FString(TEXT("iron_ore")));
	// The game brings the ore along with a plan of its own.
	FESGRequest R;
	R.Scope = TEXT("test_world");
	R.Issuer = TEXT("host");
	R.Request = TEXT("ore");
	R.Input = TEXT(R"({"do":"item_define","item":"meteor_ore","max_stack":20})");
	const auto Defined = World.Sql.Run(R);
	TestTrue(TEXT("The game defines an item ") + Defined.Reason + TEXT(" ") + Defined.Where,Defined.bAccepted);
	if (!World.Sql.Reopen() || !World.Watch()) return false;
	TestEqual(TEXT("Now the recipe is there"),World.Count(TEXT("changed")),int64(1));
	TestEqual(TEXT("And nothing waits"),World.Count(TEXT("refused")),int64(0));
	return true;
}

/** A cell that cannot be read is the fault of one definition. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGContentUnreadable, "UnrealExtendedSQLGameplay.Content.UnreadableCell", ContentFlags)
bool FESGContentUnreadable::RunTest(const FString&)
{
	using namespace ESG;
	if (!HasEverything(*this)) return true;
	Tests::FContentWorld World(*this,Example);
	// SQLite takes this for JSON. It is deeper than the runtime reads.
	FString Deep = TEXT("{\"ask\":\"rule_fact\",\"fact\":\"trust\"}");
	for (int32 I = 0; I < 300; ++I) Deep = TEXT("{\"not\":") + Deep + TEXT("}");
	if (!World.File.Edit({TEXT("UPDATE quest_step SET done_when='") + Deep + TEXT("' WHERE quest_step_id='spare_oil'")}) || !World.Sql.Open() || !World.Watch()) return false;
	TestEqual(TEXT("The report names the cell"),ReasonAt(*World.Report,TEXT("quest_step/spare_oil/done_when")),FString(TEXT("unreadable")));
	TestEqual(TEXT("Only this quest is missing"),World.Count(TEXT("installed")),int64(Content::Of(*World.Sql.Db)->Records.Num() - 1));
	TestFalse(TEXT("It is not there with half of its steps"),Content::Held(*World.Rows(),TEXT("quests"),TEXT("$catalog"),TEXT("lost_lantern")) != nullptr);
	return true;
}

namespace ProbeContent
{
	using namespace ESG;
	using namespace ESG::Content;

	/** A word of a project: "weather" with a kind, answered by a fact that the game keeps. */
	static TSharedPtr<FJsonObject> Weather(FScribe& S, const FJsonObject& A)
	{
		if (Str(A,TEXT("kind")).IsEmpty()) { S.Refuse(TEXT("no_kind"),TEXT("kind")); return nullptr; }
		auto Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("ask"),TEXT("rule_fact"));
		Out->SetStringField(TEXT("owner"),TEXT("world"));
		Out->SetStringField(TEXT("fact"),TEXT("weather_") + Str(A,TEXT("kind")));
		return Out;
	}
	static void Read(FScribe& S)
	{
		for (const auto& Row : S.Rows(TEXT("probe_omen")))
		{
			const FString Id = Str(*Row,TEXT("probe_omen_id"));
			S.At(TEXT("probe_omen"),Id);
			FJsonObject& D = S.Define(TEXT("omen"),Id,*Row);
			D.SetNumberField(TEXT("value"),Num(*Row,TEXT("strength")));
			if (const FList Steps = S.StepsIn(*Row,TEXT("actions"),{{TEXT("me"),TEXT("@issuer")}}); Steps.Num()) D.SetArrayField(TEXT("actions"),Steps);
		}
	}
	/** This project keeps its definitions as settings of the runtime. */
	static bool Install(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& Context, const FRecord& R)
		{
			auto Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("key"),TEXT("omen_") + R.Id);
			Row->SetNumberField(TEXT("revision"),RevisionOf(*Context.Root,TEXT("rules"),TEXT("settings"),TEXT("omen_") + R.Id));
			Row->SetStringField(TEXT("type"),TEXT("number"));
			Row->SetField(TEXT("default"),R.Body()->TryGetField(TEXT("value")));
			return Do(Context,TEXT("rule_setting"),*Row);
		});
	}
	static bool Has(const FJsonObject& Root, const FString& Id) { return Held(Root,TEXT("rules"),TEXT("settings"),TEXT("omen_") + Id) != nullptr; }
}

/** A project adds a table and a word of its own in the same way as the modules. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGContentProject, "UnrealExtendedSQLGameplay.Content.Project", ContentFlags)
bool FESGContentProject::RunTest(const FString&)
{
	using namespace ESG;
	if (!HasEverything(*this)) return true;
	Content::FReader Reader;
	Reader.Tables = TEXT("probe_omen(probe_omen_id):actions");
	Reader.Names = TEXT("omen:probe_omen:omen");
	Reader.Read = &ProbeContent::Read;
	Content::FKind Omen;
	Omen.Name = TEXT("omen");
	Omen.Order = 1000;
	Omen.Install = &ProbeContent::Install;
	Omen.Has = &ProbeContent::Has;
	Reader.Kinds = {Omen};
	Reader.Questions = {{TEXT("weather"),&ProbeContent::Weather}};
	if (!TestTrue(TEXT("The project registers"),Content::Register(TEXT("probe_content"),Reader))) return false;
	ON_SCOPE_EXIT { Content::Unregister(TEXT("probe_content")); };
	AddExpectedErrorPlain(TEXT("registers a kind of content that is incomplete or belongs to another feature"),EAutomationExpectedErrorFlags::Contains,1);
	TestFalse(TEXT("A kind has one owner"),Content::Register(TEXT("probe_other"),Reader));

	// A small file with the table of the project. The tables of the editor have a few of their columns, as in an old one.
	Tests::FContentWorld World(*this,Example);
	if (!World.File.Make(TEXT(R"(
		CREATE TABLE probe_omen(probe_omen_id TEXT PRIMARY KEY, strength REAL NOT NULL, actions TEXT NOT NULL DEFAULT '[]') STRICT;
		CREATE TABLE item_def(item_id TEXT PRIMARY KEY, title TEXT NOT NULL) STRICT;
		CREATE TABLE quest_def(quest_id TEXT PRIMARY KEY, title TEXT NOT NULL, start_when TEXT NOT NULL) STRICT;
		CREATE TABLE quest_step(quest_step_id TEXT PRIMARY KEY, quest_id TEXT NOT NULL, event TEXT NOT NULL) STRICT;
		CREATE TABLE rule_event_def(type TEXT PRIMARY KEY, title TEXT NOT NULL) STRICT;
		INSERT INTO item_def VALUES('coin','Coin');
		INSERT INTO rule_event_def VALUES('bell','A bell rings');
		INSERT INTO probe_omen VALUES('raven',3,'[{"do":"item_give","item":"coin","count":1}]'),('comet',7,'[{"do":"item_give","item":"star_dust","count":1}]');
		INSERT INTO quest_def VALUES('tide_bells','The tide bells','{"ask":"weather","kind":"storm","at_least":2}'),('winter_stores','Winter stores','{"ask":"weather"}');
		INSERT INTO quest_step VALUES('ring','tide_bells','bell'),('store','winter_stores','bell');)")) || !World.Sql.Open() || !World.Watch()) return false;
	const auto State = World.Rows();
	TestTrue(TEXT("The raven is there"),ProbeContent::Has(*State,TEXT("raven")));
	TestEqual(TEXT("The comet names dust that nobody knows"),ReasonAt(*World.Report,TEXT("probe_omen/comet/actions[0].item")),FString(TEXT("unknown_item")));
	TestEqual(TEXT("A word says what is wrong with it"),ReasonAt(*World.Report,TEXT("quest_def/winter_stores/start_when.kind")),FString(TEXT("no_kind")));
	const auto* Bells = Content::Held(*State,TEXT("quests"),TEXT("$catalog"),TEXT("tide_bells"));
	TestTrue(TEXT("The word of the project stands in the quest"),Bells && Json(*Bells).Contains(TEXT("weather_storm")));
	return true;
}

/** Try something out: a sandbox on the file, watched by the alarm of the game. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGContentSandbox, "UnrealExtendedSQLGameplay.Content.Sandbox", ContentFlags)
bool FESGContentSandbox::RunTest(const FString&)
{
	using namespace ESG;
	if (!HasEverything(*this)) return true;
	EFTest::FScopedGameInstance Game;
	if (!TestTrue(TEXT("The sandbox opens on the file"),UESGBlueprint::OpenGameplaySandbox(Game.Get(),TEXT("trial"),Tests::ContentAt(Example)))) return false;
	const auto Session = UESQLSubsystem::FindOpenSession(Game.Get(),TEXT("trial"));
	auto* Alarms = Game.Get()->GetSubsystem<UESGAlarmSubsystem>();
	if (!TestNotNull(TEXT("The game has alarms"),Alarms) || !TestTrue(TEXT("The scope is watched"),Alarms->WatchGameplayScope(TEXT("trial"),TEXT("harbour")))) return false;
	FESGResult Answer;
	bool bDone = false;
	const double End = FPlatformTime::Seconds() + 60;
	// A plan of a player comes in as soon as the world is open.
	for (int32 Try = 0; !bDone && FPlatformTime::Seconds() < End; ++Try)
	{
		bool bBack = false;
		FESGRequest R;
		R.Scope = TEXT("harbour");
		R.Issuer = TEXT("ada");
		R.Request = FString::Printf(TEXT("hello_%d"),Try);
		R.Input = TEXT(R"({"do":[{"do":"attribute_add","owner":"ada","player":"ada","set":"scout"},{"do":"item_container_add","container":"bag","owner":"ada","kind":"shoulder_bag"},{"do":"item_give","item":"field_tonic","to":"bag"}]})");
		Submit(Session.ToSharedRef(),MoveTemp(R),[&](FESGResult Result) { Answer = MoveTemp(Result); bBack = true; bDone = Answer.bAccepted; });
		while (!bBack && FPlatformTime::Seconds() < End) { Session->Update(); FTSTicker::GetCoreTicker().Tick(.05f); FPlatformProcess::SleepNoStats(.001f); }
	}
	TestTrue(TEXT("Ada has a tonic ") + Answer.Reason + TEXT(" ") + Answer.Where,bDone);
	Alarms->UnwatchGameplayScope(TEXT("trial"),TEXT("harbour"));
	return true;
}
#endif
