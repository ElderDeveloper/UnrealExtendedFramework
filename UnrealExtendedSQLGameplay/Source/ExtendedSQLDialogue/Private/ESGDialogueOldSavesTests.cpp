// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

// Rows as the release before wrote them: no offer per member, translations inside the speech, one row for all
// lines of a player, and finished talks between the open ones.
static const TCHAR* EarlierTalks = TEXT(R"({
"vote":{"admissions":{"a":"alice","b":"bo","c":"cara"},"after_load":"continue","ends_at":100,"entry":"start","graph_version":1,"leader":"alice","locals":{},
 "members":{"alice":{"edges":["boat","road"],"joined":1,"joined_at":0,"membership":"a","observer":false,"speech":{"text":"fare","translations":{"en":"Fare {n}","fr":"Tarif {n}"},"words":{"n":5}},"vote":"boat"},
  "bo":{"edges":["boat","road"],"joined":2,"joined_at":0,"membership":"b","observer":false,"speech":{"text":"fare","translations":{"en":"Fare {n}","fr":"Tarif {n}"},"words":{"n":5}}},
  "cara":{"edges":["road"],"joined":3,"joined_at":0,"membership":"c","observer":false,"speech":{"text":"fare","translations":{"en":"Fare {n}","fr":"Tarif {n}"},"words":{"n":5}}}},
 "node":"ask","nodes":{"start":{"type":"start","next":"ask"},"ask":{"type":"line","text":"fare","decides":"vote","timeout":100,"options":["boat","road"],"words":{"n":{"key":"fare","owner":"dock"}}},
  "boat":{"type":"option","button":"sail","next":"done","guard":{"key":"may_buy"}},"road":{"type":"option","button":"walk","next":"done"},"done":{"type":"end","outcome":"left"}},
 "offer":3,"phase":"waiting","seed":77,"session":"vote","step":2,"text":"fare","texts":{"fare":{"en":"Fare {n}","fr":"Tarif {n}"}},"visits":{"start":1,"ask":1}},
"price":{"admissions":{"d":"dan"},"after_load":"continue","ends_at":0,"entry":"start","graph_version":1,"leader":"dan","locals":{},
 "members":{"dan":{"edges":["buy"],"joined":1,"joined_at":0,"membership":"d","observer":false,"speech":{"text":""}}},
 "node":"ask","nodes":{"start":{"type":"start","next":"ask"},"ask":{"type":"line","options":["buy"]},"buy":{"type":"option","button":"boat","price":{"payer":"dan","key":"gold","amount":5},"next":"give"},
  "give":{"type":"step","actions":[{"do":"rule_change","key":"tickets","amount":1}],"next":"done"},"done":{"type":"end","outcome":"sold"}},
 "offer":2,"phase":"confirming","proposal":"buy","seed":0,"session":"price","step":2,"text":"","visits":{"start":1,"ask":1}},
"scene":{"admissions":{"e":"eve"},"after_load":"continue","ends_at":0,"entry":"start","frames":["back",{"call":"outer","next":"sum","locals":{"base":2},"returns":{"got":"integer"}}],"graph_version":1,"leader":"eve","locals":{"n":7},
 "members":{"eve":{"edges":[],"joined":1,"joined_at":0,"membership":"e","observer":false,"speech":{"text":"hello"}}},
 "node":"say","nodes":{"start":{"type":"start","inputs":{"base":"integer"},"next":"outer"},"outer":{"type":"call","entry":"say","args":{"n":7},"returns":{"got":"integer"},"next":"sum"},
  "say":{"type":"line","inputs":{"n":"integer"},"text":"hello","next":"ret"},"ret":{"type":"end","values":{"got":{"local":"n"}}},
  "sum":{"type":"step","actions":[{"do":"rule_change","key":"total","amount":{"local":"got"}}],"next":"back"},"back":{"type":"end","outcome":"counted"}},
 "offer":1,"phase":"waiting","seed":5,"session":"scene","step":3,"text":"hello","visits":{"start":1,"outer":1,"say":1}},
"trade":{"admissions":{"f":"fay"},"after_load":"end","dispatch":"d1","dispatches":{"d1":1},"ends_at":0,"entry":"start","graph_version":1,"leader":"fay","locals":{},
 "members":{"fay":{"joined":1,"joined_at":0,"membership":"f","observer":false}},"node":"sale",
 "nodes":{"start":{"type":"start","next":"sale"},"sale":{"type":"step","service":"stall","operation":"ticket","external":true,"next":"done"},"done":{"type":"end"}},
 "offer":0,"operation":"ticket","phase":"reconciling","seed":0,"service_revision":1,"session":"trade","step":2,"visits":{"start":1,"sale":1}},
"over":{"admissions":{"g":"alice","h":"bo"},"after_load":"continue","ends_at":0,"entry":"start","graph_version":1,"leader":"alice","locals":{},
 "members":{"alice":{"edges":[],"joined":1,"joined_at":0,"membership":"g","observer":false,"speech":{"text":"hello"}},"bo":{"edges":[],"joined":2,"joined_at":0,"membership":"h","observer":false,"speech":{"text":"hello"}}},
 "node":"done","nodes":{"start":{"type":"start","next":"done"},"done":{"type":"end"}},"offer":2,"operation":"ticket","outcome":"crossed","phase":"closed","receipt":"seat_one","receipt_for":"g","seed":0,"service_revision":1,"session":"over","step":5,"text":"hello","texts":{"hello":{"en":"Hello"}},"visits":{"start":1,"done":1}}})");
static const TCHAR* EarlierLines = TEXT(R"({"alice":{"over|g|2":{"cap":2147483647,"cooldown":0,"delivered":true,"key":"hello","text":"hello","translations":{"en":"Hello","fr":"Salut"}},
 "bark_1":{"cap":2,"cooldown":10,"delivered":true,"key":"bark","text":"b1"},"bark_2":{"cap":2,"cooldown":10,"key":"bark","text":"b2"}}})");

/** A row of the module by the names of its families, or null. */
static const FJsonObject* DialogueRow(const FJsonObject& State, std::initializer_list<const TCHAR*> Path)
{
	const auto* At = ESG::Obj(State, TEXT("dialogue"));
	for (const TCHAR* Name : Path) At = At ? ESG::Obj(*At, Name) : nullptr;
	return At;
}

static TSharedRef<FJsonObject> EarlierSave()
{
	using namespace ESG;
	auto State = Parse(TEXT(R"({"rules":{"facts":{"dock":{"fare":5},"alice":{"may_buy":1},"bo":{"may_buy":1},"dan":{"gold":9}}},
		"dialogue":{"heard":{"alice":{"hello":{"count":1,"next":0},"bark":{"count":1,"next":10}}},"shuffle":{"alice":{"bark":{"deck":["b3"],"original":["b1","b2","b3"],"previous":"b2","seed":1109503666}}},"memory_aliases":{"greeting":"hello"}}})"));
	auto& Dialogue = Ensure(*State, TEXT("dialogue"));
	Dialogue.SetObjectField(TEXT("sessions"), Parse(EarlierTalks));
	Dialogue.SetObjectField(TEXT("announcements"), Parse(EarlierLines));
	return State;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueOldSavesTest, "UnrealExtendedSQLGameplay.Dialogue.OldSaves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueOldSavesTest::RunTest(const FString&)
{
	using namespace ESG;
	for (const bool bOpened : {false, true})
	{
		// A project may open its world with rule_open or go on at once. Both read the earlier rows.
		World::FFixture F{*this};
		F.State = EarlierSave();
		if (bOpened)
		{
			F.Execute(TEXT(R"({"do":"rule_open","session":"next","limit":3})"), 1, TEXT("alarm"));
			for (int32 Page = 0; Page < 8 && Bool(*F.Result, TEXT("more")); ++Page) F.Execute(TEXT(R"({"do":"rule_open","session":"next","limit":3})"), 1, TEXT("alarm"));
			TestEqual(TEXT("Nothing to repair"), Arr(*F.Result, TEXT("problems")).Num(), 0);
			const auto* Over = DialogueRow(*F.State, {TEXT("finished"), TEXT("over")});
			TestTrue(TEXT("Finished talks are small rows of their own"), Over && !Over->HasField(TEXT("nodes")) && !DialogueRow(*F.State, {TEXT("sessions"), TEXT("over")}));
			TestTrue(TEXT("Lines of the last evening are gone"), !DialogueRow(*F.State, {TEXT("queue")}) && !DialogueRow(*F.State, {TEXT("announcements")}));
		}
		F.Execute(TEXT(R"({"do":"dialogue_view","session":"vote","culture":"fr"})"), 2, TEXT("bo"));
		TestEqual(TEXT("Saved words"), Str(*F.Result, TEXT("localized")), FString(TEXT("Tarif 5")));
		TestEqual(TEXT("Saved number of the offer"), Int(*F.Result, TEXT("offer")), int64(3));
		F.Execute(TEXT(R"({"do":"dialogue_view","session":"vote"})"), 2);
		TestEqual(TEXT("Saved ballot"), Str(*F.Result, TEXT("vote")), FString(TEXT("boat")));
		F.Execute(TEXT(R"({"do":"dialogue_choose","session":"vote","membership":"c","step":2,"offer":3,"edge":"road"})"), 3, TEXT("cara"));
		F.Execute(TEXT(R"({"do":"dialogue_choose","session":"vote","membership":"b","step":2,"offer":3,"edge":"boat"})"), 4, TEXT("bo"));
		TestEqual(TEXT("The vote of the last evening counts"), Str(*F.Result, TEXT("outcome")), FString(TEXT("left")));
		F.Execute(TEXT(R"({"do":"dialogue_confirm","session":"price","membership":"d","step":2,"offer":2,"accept":true})"), 5, TEXT("dan"));
		TestEqual(TEXT("Agreed price"), Str(*F.Result, TEXT("outcome")), FString(TEXT("sold")));
		F.Execute(TEXT(R"({"do":"dialogue_continue","session":"scene","membership":"e","step":3,"offer":1})"), 6, TEXT("eve"));
		TestEqual(TEXT("Both kinds of return address"), Str(*F.Result, TEXT("outcome")), FString(TEXT("counted")));
		F.Execute(TEXT(R"({"do":[{"do":"rule_check","owner":"dan","key":"gold","at_least":4,"at_most":4},{"do":"rule_check","owner":"eve","key":"total","at_least":7,"at_most":7}]})"), 6);
		F.Execute(TEXT(R"({"do":"dialogue_resume","session":"trade","step":2,"offer":0,"service_revision":1,"service":"stall","operation":"ticket","dispatch":"d1","receipt":"paid"})"), 7, TEXT("host"));
		F.Execute(TEXT(R"({"do":"dialogue_view","session":"trade"})"), 7, TEXT("fay"));
		TestEqual(TEXT("Payment on its way"), Str(*F.Result, TEXT("receipt")), FString(TEXT("paid")));
		TestEqual(TEXT("Ends with the session only when that was opened"), Str(*F.Result, TEXT("phase")), FString(bOpened ? TEXT("closed") : TEXT("settled")));
		F.Execute(TEXT(R"({"do":"dialogue_view","session":"over"})"), 8);
		TestEqual(TEXT("Earlier receipt"), Str(*F.Result, TEXT("receipt")), FString(TEXT("seat_one")));
		F.Execute(TEXT(R"({"do":"dialogue_view","session":"over"})"), 8, TEXT("bo"));
		TestFalse(TEXT("It belongs to the buyer"), F.Result->HasField(TEXT("receipt")));
		F.Execute(TEXT(R"({"do":"dialogue_replay","session":"over","membership":"g","step":2,"culture":"fr"})"), 9);
		TestEqual(TEXT("Earlier line in another language"), Str(*F.Result, TEXT("localized")), FString(TEXT("Salut")));
		F.Execute(TEXT(R"({"do":"dialogue_replay","occurrence":"bark_1"})"), 9);
		F.Execute(TEXT(R"({"do":"dialogue_times","key":"greeting"})"), 9);
		TestEqual(TEXT("Memory under its later name"), Int(*F.Result, TEXT("count")), int64(1));
		if (bOpened) F.Execute(TEXT(R"({"do":"dialogue_deliver","occurrence":"bark_2"})"), 9, TEXT("alice"), TEXT("unknown_line"));
		else
		{
			F.Execute(TEXT(R"({"do":"dialogue_deliver","occurrence":"bark_2"})"), 9, TEXT("alice"), TEXT("line_unavailable"));
			F.Execute(TEXT(R"({"do":"dialogue_deliver","occurrence":"bark_2"})"), 10);
		}
		F.Execute(TEXT(R"({"do":"dialogue_say_line","occurrence":"bark_3","key":"bark","variants":["b1","b2","b3"]})"), 30);
		TestEqual(TEXT("The round goes on where it stood"), Str(*F.Result, TEXT("text")), FString(TEXT("b3")));
		// The next write of the player brings the rest over.
		TestTrue(TEXT("One place for the lines"), !DialogueRow(*F.State, {TEXT("announcements")}) && DialogueRow(*F.State, {TEXT("history"), TEXT("alice/over")}));
		F.Restart();
		F.Execute(TEXT(R"({"do":"dialogue_replay","session":"over","membership":"g","step":2})"), 31);
	}
	return true;
}

// A sale that was opened from a menu with a deadline, a payer who is asked behind one, and a scene that begins with a
// start of its own. The deadlines are left over from the last line. No clock ran for a service or a payer.
static const TCHAR* EarlierClocks = TEXT(R"({
"sale":{"admissions":{"a":"alice"},"after_load":"continue","ends_at":100,"entry":"start","graph_version":1,"leader":"alice","locals":{},
 "members":{"alice":{"edges":["buy"],"joined":1,"joined_at":0,"membership":"a","observer":false,"speech":{"text":"q"}}},"node":"trade",
 "nodes":{"start":{"type":"start","next":"m"},"m":{"type":"line","text":"q","options":["buy"],"timeout":90,"late":"gone"},"buy":{"type":"option","button":"b","next":"trade"},
  "trade":{"type":"step","service":"shop","operation":"ticket","refused":"gone","guard":{"key":"open","max":0,"min":0},"next":"sold"},"sold":{"type":"end","outcome":"sold"},"gone":{"type":"end","outcome":"gone"}},
 "offer":2,"operation":"ticket","phase":"service","seed":0,"service_revision":1,"session":"sale","step":4,"text":"q","visits":{"start":1,"m":1,"buy":1,"trade":1}},
"payer":{"admissions":{"b":"bo"},"after_load":"continue","ends_at":100,"entry":"start","graph_version":1,"leader":"bo","locals":{},
 "members":{"bo":{"edges":["buy"],"joined":1,"joined_at":0,"membership":"b","observer":false,"speech":{"text":"q"}}},"node":"m",
 "nodes":{"start":{"type":"start","next":"m"},"m":{"type":"line","text":"q","options":["buy"],"timeout":90,"late":"gone"},"buy":{"type":"option","button":"b","price":{"payer":"bo","key":"gold","amount":5},"next":"sold"},
  "sold":{"type":"end","outcome":"sold"},"gone":{"type":"end","outcome":"gone"}},
 "offer":2,"phase":"confirming","proposal":"buy","seed":0,"session":"payer","step":2,"text":"q","visits":{"start":1,"m":1}},
"scene":{"admissions":{"c":"cara"},"after_load":"continue","ends_at":0,"entry":"start","frames":[{"call":"c","next":"x","locals":{}}],"graph_version":1,"leader":"cara","locals":{},
 "members":{"cara":{"edges":[],"joined":1,"joined_at":0,"membership":"c","observer":false,"speech":{"text":"inside"}}},"node":"l",
 "nodes":{"start":{"type":"start","next":"c"},"c":{"type":"call","entry":"scene","next":"x"},"scene":{"type":"start","next":"l"},"l":{"type":"line","text":"inside","next":"e"},"e":{"type":"end"},"x":{"type":"end","outcome":"home"}},
 "offer":1,"phase":"waiting","seed":0,"session":"scene","step":4,"text":"inside","visits":{"start":1,"c":1,"scene":1,"l":1}}})");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueOldClocksTest, "UnrealExtendedSQLGameplay.Dialogue.OldClocks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueOldClocksTest::RunTest(const FString&)
{
	using namespace ESG;
	for (const bool bOpened : {false, true})
	{
		World::FFixture F{*this};
		F.State = Parse(TEXT(R"({"rules":{"facts":{"bo":{"gold":9}}},"dialogue":{}})"));
		auto& Module = Ensure(*F.State, TEXT("dialogue"));
		Module.SetObjectField(TEXT("sessions"), Parse(EarlierClocks));
		Module.SetObjectField(TEXT("announcements"), Parse(EarlierLines));
		if (bOpened)
		{
			// The whole world fits into one page.
			F.Execute(TEXT(R"({"do":"rule_open","session":"next"})"), 500, TEXT("alarm"));
			TestTrue(TEXT("One page without a problem"), !Bool(*F.Result, TEXT("more")) && Arr(*F.Result, TEXT("problems")).IsEmpty());
			F.Execute(TEXT(R"({"do":"dialogue_lines"})"), 500);
			TestTrue(TEXT("Nobody hears the calls of the last evening"), Obj(*F.Result, TEXT("lines")) && Obj(*F.Result, TEXT("lines"))->Values.IsEmpty());
			F.Execute(TEXT(R"({"do":"dialogue_history"})"), 500);
			TestEqual(TEXT("What was heard stays"), Obj(*F.Result, TEXT("lines"))->Values.Num(), 1);
		}
		TestEqual(TEXT("No clock runs"), Dialogue::NextLook(*F.State, 500), int64(-1));
		F.Execute(TEXT(R"({"do":"dialogue_advance"})"), 500, TEXT("alarm"));
		TestEqual(TEXT("Nothing is due"), Int(*F.Result, TEXT("count")), int64(0));
		F.Execute(TEXT(R"({"do":"dialogue_view","session":"sale"})"), 500);
		TestTrue(TEXT("The sale is open"), Str(*F.Result, TEXT("phase")) == TEXT("service") && !F.Result->HasField(TEXT("ends_at")));
		F.Execute(TEXT(R"({"do":"dialogue_resume","session":"sale","step":4,"offer":2,"service_revision":1,"service":"shop","operation":"ticket","receipt":"r1"})"), 510, TEXT("host"));
		F.Execute(TEXT(R"({"do":"dialogue_continue","session":"sale","membership":"a","step":4,"offer":2,"service_revision":1})"), 520);
		TestEqual(TEXT("And goes on"), Str(*F.Result, TEXT("outcome")), FString(TEXT("sold")));
		F.Execute(TEXT(R"({"do":"dialogue_view","session":"payer"})"), 520, TEXT("bo"));
		TestTrue(TEXT("The payer is still asked"), Str(*F.Result, TEXT("phase")) == TEXT("confirming") && Int(*F.Result, TEXT("ends_at"), -1) == 0);
		{
			World::FFixture No{*this};
			No.State = Parse(Json(*F.State));
			No.Execute(TEXT(R"({"do":"dialogue_confirm","session":"payer","membership":"b","step":2,"offer":2,"accept":false})"), 530, TEXT("bo"));
			TestEqual(TEXT("Behind a no stands the menu with its own time, which is over"), Str(*No.Result, TEXT("outcome")), FString(TEXT("gone")));
		}
		F.Execute(TEXT(R"({"do":"dialogue_confirm","session":"payer","membership":"b","step":2,"offer":2,"accept":true})"), 530, TEXT("bo"));
		TestEqual(TEXT("And may agree"), Str(*F.Result, TEXT("outcome")), FString(TEXT("sold")));
		F.Execute(TEXT(R"({"do":"dialogue_continue","session":"scene","membership":"c","step":4,"offer":1})"), 540, TEXT("cara"));
		TestEqual(TEXT("A scene with a start of its own"), Str(*F.Result, TEXT("outcome")), FString(TEXT("home")));
	}
	return true;
}
#endif
