// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ESG::Scenarios::Tests
{
/** The names in one part of an answer, in order. */
static FString NamesIn(const FJsonObject& Answer, const TCHAR* Part)
{
	const FJsonObject* Rows = Obj(Answer, Part);
	return Rows ? FString::Join(World::SortedKeys(*Rows), TEXT(" ")) : FString(TEXT("nothing"));
}
}

/** What the view of a run must not show. Alice and Bob are red, Carl is blue, Eve only watches. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenariosVisibility, TEXT("UnrealExtendedSQLGameplay.Scenarios.Visibility"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGScenariosVisibility::RunTest(const FString&)
{
	using namespace ESG;
	using Scenarios::Tests::NamesIn;
	struct FSetting { const TCHAR* Visible; const TCHAR* Members; const TCHAR* Teams; const TCHAR* Progress; const TCHAR* Watching; const TCHAR* Shared; };
	const FSetting Settings[] = {
		{TEXT(""), TEXT("a b"), TEXT("blue red"), TEXT("hers open reds"), TEXT("eye"), TEXT("open")},
		{TEXT("team"), TEXT("a b"), TEXT("blue red"), TEXT("hers open reds"), TEXT("eye"), TEXT("open")},
		{TEXT("all"), TEXT("a b c eye"), TEXT("blue red"), TEXT("blues hers his open reds"), TEXT("a b c eye"), TEXT("blues hers his open reds")},
		{TEXT("self"), TEXT("a"), TEXT(""), TEXT("hers reds"), TEXT("eye"), TEXT("")}};
	for (const FSetting& Setting : Settings)
	{
		World::FFixture T{*this};
		const FString Policy = *Setting.Visible ? FString::Printf(TEXT(R"(,"roster_visible":"%s","progress_visible":"%s")"), Setting.Visible, Setting.Visible) : FString();
		const FString Label = *Setting.Visible ? Setting.Visible : TEXT("no setting");
		T.Execute(TEXT(R"({"do":"scenario_create","run":"run","seats":3,"teams":{"red":2,"blue":1})") + Policy + TEXT("}"), 0);
		T.Execute(TEXT(R"({"do":"scenario_join","run":"run","participant":"a","roster":1,"team":"red"})"), 0);
		T.Execute(TEXT(R"({"do":"scenario_join","run":"run","participant":"b","roster":2,"team":"red"})"), 0, TEXT("bob"));
		T.Execute(TEXT(R"({"do":"scenario_join","run":"run","participant":"c","roster":3,"team":"blue"})"), 0, TEXT("carl"));
		for (const TCHAR* Who : {TEXT("alice a"), TEXT("bob b"), TEXT("carl c")})
		{
			FString Player, Seat;
			FString(Who).Split(TEXT(" "), &Player, &Seat);
			T.Execute(FString::Printf(TEXT(R"({"do":"scenario_ready","run":"run","participant":"%s","roster":4})"), *Seat), 0, Player);
		}
		T.Execute(TEXT(R"({"do":[{"do":"scenario_start","run":"run","roster":4},
			{"do":"scenario_fork","run":"run","fork":"open","branches":{"x":1}},
			{"do":"scenario_fork","run":"run","fork":"reds","branches":{"x":1},"scope":"team","team":"red"},
			{"do":"scenario_fork","run":"run","fork":"blues","branches":{"x":1},"scope":"team","team":"blue"},
			{"do":"scenario_fork","run":"run","fork":"hers","branches":{"x":1},"scope":"member","participant":"a"},
			{"do":"scenario_fork","run":"run","fork":"his","branches":{"x":1},"scope":"member","participant":"b"}]})"), 1);
		T.Execute(TEXT(R"({"do":"scenario_join","run":"run","participant":"eye","roster":4,"role":"spectator"})"), 2, TEXT("eve"));

		const TCHAR* const View = TEXT(R"({"do":"scenario_run_view","run":"run"})");
		T.Execute(View, 3);
		TestEqual(Label + TEXT(": members for a player"), NamesIn(*T.Result, TEXT("members")), FString(Setting.Members));
		TestEqual(Label + TEXT(": teams for a player"), NamesIn(*T.Result, TEXT("teams")), FString(Setting.Teams));
		TestEqual(Label + TEXT(": progress for a player"), NamesIn(*T.Result, TEXT("progress")), FString(Setting.Progress));
		T.Execute(View, 3, TEXT("eve"));
		TestEqual(Label + TEXT(": members for a spectator"), NamesIn(*T.Result, TEXT("members")), FString(Setting.Watching));
		TestEqual(Label + TEXT(": progress for a spectator"), NamesIn(*T.Result, TEXT("progress")), FString(Setting.Shared));

		// Whoever has left still sees the own seat and claims, and nothing of those who go on.
		T.Execute(TEXT(R"({"do":"scenario_member","run":"run","participant":"a","action":"withdraw","life":1,"roster":5})"), 4);
		T.Execute(View, 5);
		TestTrue(Label + TEXT(": own seat after leaving"), Obj(*T.Result, TEXT("me")) && Obj(*T.Result, TEXT("lots")) && Obj(*T.Result, TEXT("awards")));
		for (const TCHAR* Hidden : {TEXT("members"), TEXT("teams"), TEXT("progress"), TEXT("leader"), TEXT("roster"), TEXT("objectives")})
			TestFalse(Label + TEXT(": hidden after leaving, ") + Hidden, T.Result->HasField(Hidden));
		T.Execute(View, 5, TEXT("mallory"), TEXT("not_member"));
	}
	return true;
}
#endif
