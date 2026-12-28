// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTransfer.h"
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueTravelTest, "UnrealExtendedSQLGameplay.Dialogue.MemoryTravels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** A character remembers abroad whom she met at home, and at home what she heard abroad. */
bool FESGDialogueTravelTest::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	World::FFixture Home{*this}, Harbor{*this};
	const TCHAR* Smith = TEXT(R"({"do":"dialogue_define","dialogue":"smith","nodes":{"start":{"type":"start","next":"hello"},
		"hello":{"type":"line","text":"hello","speaker":"smith","travels":true,"options":["gift","rumour"]},
		"gift":{"type":"option","button":"gift","memory":"gift","per":"relationship","cap":2,"travels":true,"next":"done"},
		"rumour":{"type":"option","button":"rumour","next":"done"},"done":{"type":"end"}}})");
	const TCHAR* Diver = TEXT(R"({"do":"dialogue_define","dialogue":"diver","nodes":{"start":{"type":"start","next":"done"},"done":{"type":"end","complete":true,"travels":true}}})");
	Home.Execute(Smith);
	// A dialogue that the visited world does not know.
	Home.Execute(Diver);
	Harbor.Execute(Smith);

	auto Talk = [&](World::FFixture& Here, const TCHAR* Session, const TCHAR* Edge, const TCHAR* Npc = TEXT("npc_7"))
	{
		Here.Execute(FString::Printf(TEXT(R"({"do":"dialogue_start","session":"%s","dialogue":"smith","membership":"m","speakers":{"smith":{"id":"%s"}}})"), Session, Npc), 5, TEXT("ada"));
		Here.Execute(FString::Printf(TEXT(R"({"do":"dialogue_deliver","session":"%s","membership":"m","step":2})"), Session), 5, TEXT("ada"));
		Here.Execute(FString::Printf(TEXT(R"({"do":"dialogue_choose","session":"%s","membership":"m","step":2,"offer":1,"edge":"%s"})"), Session, Edge), 5, TEXT("ada"));
	};
	auto Known = [&](World::FFixture& Here)
	{
		auto Count = [&](const FString& Question)
		{
			Here.Execute(Question, 9, TEXT("ada"));
			return Int(*Here.Result, TEXT("count"));
		};
		return FString::Printf(TEXT("hello %lld, gift %lld, rumour %lld, diver %lld"), Count(TEXT(R"({"do":"dialogue_times","dialogue":"smith","node":"hello"})")),
			Count(TEXT(R"({"do":"dialogue_times","key":"gift","event":"answered","per":"relationship","speaker":"npc_7"})")),
			Count(TEXT(R"({"do":"dialogue_times","dialogue":"smith","node":"rumour","event":"answered"})")),
			Count(TEXT(R"({"do":"dialogue_times","dialogue":"diver","node":"done","event":"completed"})")));
	};
	Talk(Home, TEXT("one"), TEXT("gift"));
	Talk(Home, TEXT("two"), TEXT("rumour"));
	Home.Execute(TEXT(R"({"do":"dialogue_start","session":"wet","dialogue":"diver","membership":"m"})"), 5, TEXT("ada"));
	TestEqual(TEXT("At home"), Known(Home), FString(TEXT("hello 2, gift 1, rumour 1, diver 1")));

	FESGTransferPolicy Policy;
	UseDeclaredTravel(Policy);
	auto Records = MakeShared<FJsonObject>();
	auto Go = [&](World::FFixture& Here, EStage Stage)
	{
		FESGTransfer T;
		T.Player = TEXT("player_1");
		T.Character = TEXT("ada");
		T.Stage = Stage;
		FJsonObject Plan;
		TestTrue(TEXT("Prepared"), Policy.Prepare(T, *Here.State, *Records, Plan));
		if (Plan.HasField(TEXT("do"))) Here.Execute(Json(Plan), 10, TEXT("host"));
		return Plan.HasField(TEXT("do"));
	};
	TestFalse(TEXT("Home keeps its rows"), Go(Home, EStage::Depart));
	TestTrue(TEXT("One record with an owner and a version"), Records->Values.Num() == 1 && Json(*Records).Contains(TEXT("\"kind\":\"talks\"")) && !Json(*Records).Contains(TEXT("rumour")));
	TestTrue(TEXT("Installed"), Go(Harbor, EStage::Admit));
	TestEqual(TEXT("Abroad, as far as the harbor knows the story"), Known(Harbor), FString(TEXT("hello 2, gift 1, rumour 0, diver 0")));
	TestFalse(TEXT("Once is enough"), Go(Harbor, EStage::Admit));

	// The second gift to the same smith is the last one, in whichever world.
	Talk(Harbor, TEXT("three"), TEXT("gift"));
	Harbor.Execute(TEXT(R"({"do":"dialogue_start","session":"four","dialogue":"smith","membership":"m","speakers":{"smith":{"id":"npc_7"}}})"), 6, TEXT("ada"));
	TestEqual(TEXT("No third gift"), Arr(*Harbor.Result, TEXT("options")).Num(), 1);
	TestTrue(TEXT("Cleared away"), Go(Harbor, EStage::Export));
	TestEqual(TEXT("Nothing of it stays abroad"), Known(Harbor), FString(TEXT("hello 0, gift 0, rumour 0, diver 0")));
	TestTrue(TEXT("The diver came along"), Json(*Records).Contains(TEXT("diver/done")));
	Home.Restart();
	TestTrue(TEXT("Merged"), Go(Home, EStage::Return));
	TestEqual(TEXT("At home again"), Known(Home), FString(TEXT("hello 3, gift 2, rumour 1, diver 1")));
	TestFalse(TEXT("A repeated return changes nothing"), Go(Home, EStage::Return));

	// The harbor has a later version already, in which a node has another ID.
	auto Gate = [](World::FFixture& Here, const TCHAR* Node, const TCHAR* Map)
	{
		Here.Execute(FString::Printf(TEXT(R"({"do":"dialogue_define","dialogue":"gate","nodes":{"start":{"type":"start","next":"%s"},"%s":{"type":"end","complete":true,"travels":true}},"node_map":{%s}})"), Node, Node, Map));
	};
	Gate(Home, TEXT("inside"), TEXT(""));
	Gate(Harbor, TEXT("entered"), TEXT("\"inside\":\"entered\""));
	Home.Execute(TEXT(R"({"do":"dialogue_start","session":"gate","dialogue":"gate","membership":"m"})"), 12, TEXT("ada"));
	Records = MakeShared<FJsonObject>();
	Go(Home, EStage::Depart);
	TestTrue(TEXT("Installed under the other ID"), Go(Harbor, EStage::Admit));
	Harbor.Execute(TEXT(R"({"do":"dialogue_times","dialogue":"gate","node":"entered","event":"completed"})"), 12, TEXT("ada"));
	TestEqual(TEXT("She has been inside"), Int(*Harbor.Result, TEXT("count")), int64(1));

	Home.Execute(TEXT(R"({"do":"dialogue_define","dialogue":"town","nodes":{"start":{"type":"start","next":"e"},"e":{"type":"end","complete":true,"per":"world","travels":true}}})"), 11, TEXT("host"), TEXT("unknown_holder"));
	return true;
}
#endif
