// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueFullInventoryTest, "UnrealExtendedSQLGameplay.Dialogue.FullInventory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueFullInventoryTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	if (OwnerOf(TEXT("item_room")).IsEmpty())
	{
		AddInfo(TEXT("FullInventory requires the optional Items module."));
		return true;
	}
	DB.Send(TEXT("load"), TEXT(R"({"do":[
		{"do":"item_define","item":"ore","max_stack":1},{"do":"item_define","item":"ticket","max_stack":1},
		{"do":"item_container_add","container":"bag","owner":"alice","slots":1},
		{"do":"item_give","to":"bag","item":"ore","count":1,"stack":"stone"}]})"));
	auto Plan = Parse(TEXT(R"({"do":"dialogue_start","session":"bag","membership":"a","nodes":{
		"start":{"type":"start","next":"step"},
		"step":{"type":"step","when":{"ask":"item_room","item":"ticket","to":"bag","at_least":1},"refused":"store",
			"actions":[{"do":"item_give","to":"bag","item":"ticket","count":1,"stack":"pass"}],"next":"end"},
		"store":{"type":"end","outcome":"storage"},"end":{"type":"end"}}})"));
	const auto Full = DB.Send(TEXT("full"), *Json(*Plan));
	TestEqual(TEXT("Physical capacity routes to storage"), Str(*Parse(Full.Output), TEXT("outcome")), FString(TEXT("storage")));
	Plan->SetStringField(TEXT("session"), TEXT("missing"));
	auto& Step = Ensure(Ensure(*Plan, TEXT("nodes")), TEXT("step"));
	Ensure(Step, TEXT("when")).SetStringField(TEXT("to"), TEXT("deleted"));
	DB.Send(TEXT("missing_bag"), *Json(*Plan), 0, TEXT("unknown"));
	DB.Send(TEXT("free"), TEXT(R"({"do":"item_take","from":"bag","item":"ore","count":1})"));
	Ensure(Step, TEXT("when")).SetStringField(TEXT("to"), TEXT("bag"));
	DB.Send(TEXT("accepted"), *Json(*Plan));
	TestEqual(TEXT("Exactly one ticket"), Int(*Parse(DB.Send(TEXT("count"), TEXT(R"({"do":"item_count","from":"bag","item":"ticket"})")).Output), TEXT("count")), int64(1));
	return true;
}
#endif
