// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGDialogueHandle.h"
#include "ESGIntentComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueControllerRebindTest, "UnrealExtendedSQLGameplay.Dialogue.ControllerRebind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueControllerRebindTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("start"),TEXT(R"({"do":"dialogue_start","session":"gate","membership":"host","members":[
		{"player":"bo","membership":"seat","role":"rider"}],"role":"driver",
		"nodes":{"start":{"type":"start","next":"wait"},"wait":{"type":"line","decides":"anyone","text":"private",
		"by_role":{"rider":{"text":"guest"}},"options":["pass","secret"]},
		"pass":{"type":"option","button":"accept","next":"done"},"secret":{"type":"option","button":"hidden","only":"alice","next":"done"},
		"done":{"type":"end","complete":true}}})"));
	const TCHAR* Join=TEXT(R"({"do":"dialogue_join","session":"gate","membership":"seat"})");
	const auto Original=DB.Send(TEXT("first"),Join,0,TEXT(""),TEXT("bo"));
	FESGRequest R;
	R.Scope=TEXT("test_world");
	R.Issuer=TEXT("bo");
	R.ExpectedRevision=Original.Revision;
	R.Input=TEXT(R"({"verb":"dialogue_choose","target":"gate","selection":0,"version":1})");
	FESGDialogueHandle First, Replacement;
	FESGIntent Intent;
	Intent.Verb=TEXT("dialogue_choose");
	Intent.Target=TEXT("gate");
	Intent.OfferedRevision=Original.Revision;
	Intent.RequestId=FGuid::NewGuid();
	if (!TestTrue(TEXT("First device receives its view"),First.Publish(R.Scope,R.Issuer,Original.Revision,*Parse(Original.Output)))) return false;
	const auto Delayed=First.Resolve(R.Scope,R.Issuer,Intent);
	if (!TestFalse(TEXT("Queued input"),Delayed.IsEmpty())) return false;
	First.Reset();
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("restore"),TEXT(R"({"do":"dialogue_restore","session":"gate","step":2,"offer":1,"service_revision":0})"));
	DB.Send(TEXT("borrow"),Join,0,TEXT("invalid_membership"),TEXT("stranger"));
	const auto Rejoined=DB.Send(TEXT("replacement"),Join,0,TEXT(""),TEXT("bo"));
	TestEqual(TEXT("Same terms on a new device"),Rejoined.Output,Original.Output);
	TestTrue(TEXT("No private alternatives"),!Rejoined.Output.Contains(TEXT("hidden")) &&
		!Rejoined.Output.Contains(TEXT("private")) && Str(*Parse(Rejoined.Output),TEXT("text"))==TEXT("guest"));
	TestTrue(TEXT("Discarded binding unusable"),First.Resolve(R.Scope,R.Issuer,Intent).IsEmpty());
	if (!TestTrue(TEXT("New controller binds independently"),Replacement.Publish(R.Scope,R.Issuer,Rejoined.Revision,*Parse(Rejoined.Output)))) return false;
	TestTrue(TEXT("Old offer revision refused at new controller"),Replacement.Resolve(R.Scope,R.Issuer,Intent).IsEmpty());
	R.Request=TEXT("delayed");
	R.Resolve=[Delayed](const FJsonObject&,const FJsonObject&) -> TSharedPtr<FJsonObject>{ return Parse(Delayed); };
	TestEqual(TEXT("In-flight command from old controller fenced"),DB.Run(R).Reason,FString(TEXT("stale_revision")));
	Intent.OfferedRevision=Rejoined.Revision;
	Intent.RequestId=FGuid::NewGuid();
	Intent.Selection=1;
	TestTrue(TEXT("No hidden edge by index"),Replacement.Resolve(R.Scope,R.Issuer,Intent).IsEmpty());
	Intent.Selection=0;
	R.ExpectedRevision=Rejoined.Revision;
	R.Request=TEXT("fresh");
	R.Resolve=[Replacement,Scope=R.Scope,Issuer=R.Issuer,Intent](const FJsonObject&,const FJsonObject&) -> TSharedPtr<FJsonObject>
	{
		const FString Command=Replacement.Resolve(Scope,Issuer,Intent);
		if (Command.IsEmpty()) return nullptr;
		return Parse(Command);
	};
	const auto Accepted=DB.Run(R);
	if (!TestTrue(TEXT("New controller can finish"),Accepted.bAccepted && Str(*Parse(Accepted.Output),TEXT("phase"))==TEXT("closed"))) return false;
	Replacement.Reset();
	if (!DB.Reopen()) return false;
	const auto Retry=DB.Run(R);
	TestTrue(TEXT("Receipt independent of either device"),Retry.bReplay && Retry.bAccepted && Retry.Output==Accepted.Output);
	TestEqual(TEXT("Only one award event"),Int(*Parse(DB.Send(TEXT("total"),TEXT(R"({"do":"rule_count","event":"dialogue_completed"})")).Output),TEXT("count")),int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueDeckRecoveryTest, "UnrealExtendedSQLGameplay.Dialogue.DeckRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueDeckRecoveryTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("duplicates"),TEXT(R"({"do":"dialogue_start","session":"loop","membership":"a","nodes":{
		"start":{"type":"start","next":"line"},"line":{"type":"line","variants":["sun","sun"],"next":"line"}}})"),0,TEXT("invalid_dialogue"));
	const auto Opening=DB.Send(TEXT("reel"),TEXT(R"({"do":"dialogue_start","session":"loop","membership":"a","nodes":{
		"start":{"type":"start","next":"line"},"line":{"type":"line","variants":["sun","moon"],"next":"line"}}})"));
	const auto Second=DB.Send(TEXT("second"),TEXT(R"({"do":"dialogue_continue","session":"loop","membership":"a","step":2,"offer":1})"));
	TestTrue(TEXT("Distinct first pass"),Str(*Parse(Second.Output),TEXT("text"))!=Str(*Parse(Opening.Output),TEXT("text")));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("rename"),TEXT(R"({"do":"dialogue_restore","session":"loop","step":3,"offer":2,"service_revision":0,
		"graph_version":2,"node_map":{"line":"verse"},"text_map":{"sun":"dawn","moon":"night"}})"));
	auto Current=Parse(DB.Send(TEXT("renamed"),TEXT(R"({"do":"dialogue_view","session":"loop","membership":"a"})")).Output);
	FString Prior=Str(*Parse(Second.Output),TEXT("text"))==TEXT("sun") ? TEXT("dawn") : TEXT("night");
	TestEqual(TEXT("Renamed frozen caption"),Str(*Current,TEXT("text")),Prior);
	for (int32 I=0; I<8; ++I)
	{
		const auto Next=FString::Printf(TEXT(R"({"do":"dialogue_continue","session":"loop","membership":"a","step":%lld,"offer":%lld})"),
			Int(*Current,TEXT("step")),Int(*Current,TEXT("offer")));
		Current=Parse(DB.Send(*(TEXT("verse_")+LexToString(I)),*Next).Output);
		const auto Key=Str(*Current,TEXT("text"));
		TestTrue(TEXT("No immediate repetition across saved deck cycles"),(Key==TEXT("dawn") || Key==TEXT("night")) && Key!=Prior);
		Prior=Key;
	}
	FESGRequest Request;
	Request.Issuer=TEXT("bob");
	Request.Scope=TEXT("test_world");
	Request.Input=TEXT(R"({"verb":"cue","version":1})");
	for (const auto* Op : {TEXT("dialogue_deliver"),TEXT("dialogue_say_line")})
	{
		Request.Request=Op;
		Request.Resolve=[Op](const FJsonObject&,const FJsonObject&) -> TSharedPtr<FJsonObject>
		{
			auto Plan=Parse(TEXT(R"({"listener":"alice","occurrence":"stolen"})"));
			Plan->SetStringField(TEXT("do"),Op);
			return Plan;
		};
		TestEqual(TEXT("Audience cannot manufacture a hearing"),DB.Run(Request).Reason,FString(TEXT("host_only")));
	}
	DB.Send(TEXT("wrong_world"),TEXT(R"({"do":"dialogue_times","scope":"other","key":"sun"})"),0,TEXT("not_member"));
	return true;
}
#endif
