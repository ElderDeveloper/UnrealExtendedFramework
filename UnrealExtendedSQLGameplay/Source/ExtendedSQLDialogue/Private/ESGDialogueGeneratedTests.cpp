// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueProvider.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueGeneratedRecoveryTest, "UnrealExtendedSQLGameplay.Dialogue.GeneratedRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueGeneratedRecoveryTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const FString Provider = TEXT("fixture_ferry");
	const TCHAR* Open = TEXT(R"({"do":"dialogue_start","session":"trip","membership":"ticket","generated":true,
		"provider":"fixture_ferry","provider_version":2,"generator_inputs":{"place":"docks"}})");
	DB.Send(TEXT("absent"), Open, 0, TEXT("missing_provider"));
	int32 Calls = 0;
	auto Factory = [&Calls](const FJsonObject& Inputs) -> FString
	{
		++Calls;
		if (Str(Inputs, TEXT("place")) != TEXT("docks")) return {};
		return TEXT(R"({"graph_version":3,"texts":{"welcome":{"en":"Board now"}},"nodes":{
			"start":{"type":"start","next":"check"},
			"check":{"type":"step","actions":[{"when":{"ask":"rule_read","key":"tickets","at_most":0},"then":[{"do":"rule_change","key":"tickets","amount":1}]}],"next":"board"},
			"board":{"type":"call","entry":"show","next":"done"},
			"show":{"type":"line","text":"welcome","memory":"warning","next":"return"},
			"return":{"type":"end"},
			"done":{"type":"end","outcome":"aboard"}}})");
	};
	auto Handle = FESGDialogueProvider::Register(Provider, 2, TEXT("ferry_two"), Factory);
	ON_SCOPE_EXIT { FESGDialogueProvider::Unregister(Provider, Handle); };
	if (!TestTrue(TEXT("Install provider"), Handle.IsValid())) return false;
	const auto Original = Parse(DB.Send(TEXT("open"), Open).Output);
	TestEqual(TEXT("Provider selected localized text"), Str(*Original, TEXT("localized")), FString(TEXT("Board now")));
	TestEqual(TEXT("Pinned definition version"), Int(*Original, TEXT("graph_version")), int64(3));
	const auto Old = Handle;
	TestTrue(TEXT("Provider unloaded"), FESGDialogueProvider::Unregister(Provider, Handle));
	const TCHAR* View = TEXT(R"({"do":"dialogue_view","session":"trip","membership":"ticket"})");
	const TCHAR* Deliver = TEXT(R"({"do":"dialogue_deliver","session":"trip","membership":"ticket","step":4})");
	TestFalse(TEXT("No prompt on provider loss"), Parse(DB.Send(TEXT("view"), View).Output)->HasField(TEXT("text")));
	DB.Send(TEXT("block"), Deliver, 0, TEXT("dialogue_suspended"));
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Receipt replay requires no generator"), DB.Send(TEXT("open"), Open).bReplay);
	const TCHAR* Restore = TEXT(R"({"do":"dialogue_restore","session":"trip","step":4,"offer":1,"service_revision":0})");
	const auto Attested = DB.Send(TEXT("attest"), TEXT(R"({"do":"dialogue_restore","session":"trip","step":4,
		"offer":1,"service_revision":0,"provider":"fixture_ferry","provider_version":2})"));
	TestEqual(TEXT("Attestation cannot replace a provider"), Str(*Parse(Attested.Output), TEXT("reason")), FString(TEXT("missing_provider")));
	Handle = FESGDialogueProvider::Register(Provider, 3, TEXT("ferry_two"), Factory);
	TestEqual(TEXT("Reject wrong version"), Str(*Parse(DB.Send(TEXT("version"), Restore).Output), TEXT("phase")), FString(TEXT("suspended")));
	FESGDialogueProvider::Unregister(Provider, Handle);
	Handle = FESGDialogueProvider::Register(Provider, 2, TEXT("ferry_incompatible"), Factory);
	TestEqual(TEXT("Reject wrong contract"), Str(*Parse(DB.Send(TEXT("contract"), Restore).Output), TEXT("phase")), FString(TEXT("suspended")));
	FESGDialogueProvider::Unregister(Provider, Handle);
	if (!DB.Reopen()) return false;
	Handle = FESGDialogueProvider::Register(Provider, 2, TEXT("ferry_two"), [&Calls](const FJsonObject&) -> FString { ++Calls; return {}; });
	TestFalse(TEXT("Unload callback cannot remove a newer provider"), FESGDialogueProvider::Unregister(Provider, Old));
	const auto Migrated = DB.Send(TEXT("recover"), TEXT(R"({"do":"dialogue_restore","session":"trip","step":4,"offer":1,
		"service_revision":0,"graph_version":4,"node_map":{"board":"embark","show":"greet","done":"sailed"}})"));
	TestEqual(TEXT("Recovered inner line"), Str(*Parse(Migrated.Output), TEXT("phase")), FString(TEXT("waiting")));
	TestTrue(TEXT("No events during recovery"), Migrated.Events.IsEmpty());
	TestEqual(TEXT("Old graph retained"), Str(*Parse(DB.Send(TEXT("new_view"), View).Output), TEXT("localized")), FString(TEXT("Board now")));
	DB.Send(TEXT("heard"), Deliver);
	if (!DB.Reopen()) return false;
	const auto Crossed = DB.Send(TEXT("cross"), TEXT(R"({"do":"dialogue_continue","session":"trip","membership":"ticket","step":4,"offer":2})"));
	TestEqual(TEXT("Renamed continuation completed"), Str(*Parse(Crossed.Output), TEXT("outcome")), FString(TEXT("aboard")));
	const auto Tickets = DB.Send(TEXT("count"), TEXT(R"({"do":"rule_read","key":"tickets"})"));
	TestEqual(TEXT("No duplicate charge"), Int(*Parse(Tickets.Output), TEXT("value")), int64(1));
	TestEqual(TEXT("No graph rebuild on replay or migration"), Calls, Tests::Calls(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueLostSettlementTest, "UnrealExtendedSQLGameplay.Dialogue.LostSettlement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueLostSettlementTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const FString Provider = TEXT("fixture_market");
	auto Factory = [](const FJsonObject&) -> FString
	{
		return TEXT(R"({"nodes":{"start":{"type":"start","next":"sale"},
			"sale":{"type":"step","service":"stall","operation":"ticket","external":true,"next":"leave"},
			"leave":{"type":"end","outcome":"bought"}}})");
	};
	auto Handle = FESGDialogueProvider::Register(Provider, 1, TEXT("market"), Factory);
	ON_SCOPE_EXIT { FESGDialogueProvider::Unregister(Provider, Handle); };
	DB.Send(TEXT("open"), TEXT(R"({"do":"dialogue_start","session":"shop","membership":"a","members":[{"player":"bo","membership":"b"}],
		"provider":"fixture_market","provider_version":1,"generated":true})"));
	DB.Send(TEXT("send"), TEXT(R"({"do":"dialogue_dispatch","session":"shop","step":2,"offer":0,"service_revision":1,
		"service":"stall","operation":"ticket","dispatch":"pending"})"));
	FESGDialogueProvider::Unregister(Provider, Handle);
	if (!DB.Reopen()) return false;
	const TCHAR* Restore = TEXT(R"({"do":"dialogue_restore","session":"shop","step":2,"offer":0,"service_revision":1})");
	TestEqual(TEXT("Hold while absent"), Str(*Parse(DB.Send(TEXT("held"), Restore).Output), TEXT("phase")), FString(TEXT("suspended")));
	DB.Send(TEXT("bad"), TEXT(R"({"do":"dialogue_resume","session":"shop","step":2,"offer":0,"service_revision":1,
		"service":"stall","operation":"ticket","dispatch":"wrong","receipt":"paid"})"), 0, TEXT("invalid_service"));
	const TCHAR* Finish = TEXT(R"({"do":"dialogue_resume","session":"shop","step":2,"offer":0,"service_revision":1,
		"service":"stall","operation":"ticket","dispatch":"pending","receipt":"paid"})");
	TestTrue(TEXT("Capture payment without advancing"), DB.Send(TEXT("finish"), Finish).Events.IsEmpty());
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Stable payment replay"), DB.Send(TEXT("finish"), Finish).bReplay);
	const TCHAR* View = TEXT(R"({"do":"dialogue_view","session":"shop"})");
	const auto Own = Parse(DB.Send(TEXT("owner"), View).Output);
	TestEqual(TEXT("Stay suspended"), Str(*Own, TEXT("phase")), FString(TEXT("suspended")));
	TestEqual(TEXT("Recover receipt while unavailable"), Str(*Own, TEXT("receipt")), FString(TEXT("paid")));
	TestFalse(TEXT("No other member can read the receipt"), Parse(DB.Send(TEXT("other"), View, 0, TEXT(""), TEXT("bo")).Output)->HasField(TEXT("receipt")));
	const TCHAR* Continue = TEXT(R"({"do":"dialogue_continue","session":"shop","membership":"a","step":2,"offer":0,"service_revision":1})");
	DB.Send(TEXT("too_soon"), Continue, 0, TEXT("dialogue_suspended"));
	Handle = FESGDialogueProvider::Register(Provider, 1, TEXT("market"), Factory);
	TestEqual(TEXT("Receipt persisted"), Str(*Parse(DB.Send(TEXT("restored"), Restore).Output), TEXT("phase")), FString(TEXT("settled")));
	TestEqual(TEXT("Continuation executes once"), Str(*Parse(DB.Send(TEXT("continue"), Continue).Output), TEXT("outcome")), FString(TEXT("bought")));
	DB.Send(TEXT("repeat"), Continue, 0, TEXT("session_closed"));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueGeneratedContractTest, "UnrealExtendedSQLGameplay.Dialogue.GeneratedContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueGeneratedContractTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const FString Provider = TEXT("fixture_system");
	const auto Supplier = [](const FJsonObject&) -> FString
	{
		return TEXT(R"({"nodes":{"start":{"type":"start","next":"stop"},
			"stop":{"type":"line","text":"choose","next":"grant"},
			"grant":{"type":"step","actions":[{"do":"fixture_put","key":"tokens","amount":2}],"next":"done"},
			"done":{"type":"end","outcome":"ok"}}})");
	};
	auto Handle = FESGDialogueProvider::Register(Provider, 1, TEXT("system"), Supplier);
	ON_SCOPE_EXIT
	{
		FESGDialogueProvider::Unregister(Provider, Handle);
		FESGContext::Unregister(TEXT("fixture_store"));
		FESGContext::Unregister(TEXT("fixture_new_store"));
	};
	const TCHAR* Start = TEXT(R"({"do":"dialogue_start","session":"buy","membership":"a","generated":true,
		"provider":"fixture_system","provider_version":1})");
	DB.Send(TEXT("no_action"), Start, 0, TEXT("missing_provider"));
	const auto Store = [](FESGContext& C, const FJsonObject& Args) { return C.Run(TEXT("rule_change"), Args); };
	if (!FESGContext::Register(TEXT("fixture_store"), TEXT("fixture_put"), Store)) return false;
	DB.Send(TEXT("start"), Start);
	FESGContext::Unregister(TEXT("fixture_store"));
	if (!DB.Reopen()) return false;
	const TCHAR* Restore = TEXT(R"({"do":"dialogue_restore","session":"buy","step":2,"offer":1,"service_revision":0})");
	TestEqual(TEXT("Future action missing"), Str(*Parse(DB.Send(TEXT("missing"), Restore).Output), TEXT("reason")), FString(TEXT("missing_provider")));
	if (!FESGContext::Register(TEXT("fixture_new_store"), TEXT("fixture_put"), Store)) return false;
	TestEqual(TEXT("Reject handler owned by another feature"), Str(*Parse(DB.Send(TEXT("replace"), Restore).Output), TEXT("reason")), FString(TEXT("missing_provider")));
	FESGContext::Unregister(TEXT("fixture_new_store"));
	if (!FESGContext::Register(TEXT("fixture_store"), TEXT("fixture_put"), Store)) return false;
	TestEqual(TEXT("Resume when feature returns"), Str(*Parse(DB.Send(TEXT("resume"), Restore).Output), TEXT("phase")), FString(TEXT("waiting")));
	DB.Send(TEXT("next"), TEXT(R"({"do":"dialogue_continue","session":"buy","membership":"a","step":2,"offer":1})"));
	TestEqual(TEXT("Held action runs once"), Int(*Parse(DB.Send(TEXT("read"), TEXT(R"({"do":"rule_read","key":"tokens"})")).Output), TEXT("value")), int64(2));
	FESGDialogueProvider::Unregister(Provider, Handle);
	const TCHAR* Request = TEXT(R"({"do":"dialogue_start","session":"new","membership":"b","generated":true,
		"provider":"fixture_system","provider_version":1})");
	// Every call replaces the provider by an equal one. The graph then belongs to nobody.
	TFunction<FString(const FJsonObject&)> Swap = [&](const FJsonObject& Inputs)
	{
		FESGDialogueProvider::Unregister(Provider, Handle);
		Handle = FESGDialogueProvider::Register(Provider, 1, TEXT("system"), Swap);
		return Supplier(Inputs);
	};
	Handle = FESGDialogueProvider::Register(Provider, 1, TEXT("system"), Swap);
	DB.Send(TEXT("switch"), Request, 0, TEXT("missing_provider"));
	TestTrue(TEXT("New binding remains live"), Handle.IsValid());
	FESGDialogueProvider::Unregister(Provider, Handle);
	Handle = FESGDialogueProvider::Register(Provider, 1, TEXT("system"), [](const FJsonObject&) -> FString
	{
		return TEXT(R"({"nodes":{},"members":[{"player":"stranger","membership":"z"}]})");
	});
	DB.Send(TEXT("forged"), Request, 0, TEXT("invalid_generator"));
	FESGDialogueProvider::Unregister(Provider, Handle);
	Handle = FESGDialogueProvider::Register(Provider, 1, TEXT("system"), [](const FJsonObject&) -> FString
	{
		return TEXT(R"({"nodes":{"start":{"type":"start","next":"start"}}})");
	});
	DB.Send(TEXT("cycle"), Request, 0, TEXT("invalid_dialogue"));
	FESGDialogueProvider::Unregister(Provider, Handle);
	Handle = FESGDialogueProvider::Register(Provider, 1, TEXT("system"), Supplier);
	DB.Send(TEXT("valid"), Request);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueFrameIntegrityTest, "UnrealExtendedSQLGameplay.Dialogue.FrameIntegrity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueFrameIntegrityTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("start"), TEXT(R"({"do":"dialogue_start","session":"trip","membership":"a","nodes":{
		"start":{"type":"start","next":"board"},
		"board":{"type":"call","entry":"say","next":"done"},
		"say":{"type":"line","text":"hello","next":"return"},
		"return":{"type":"end"},"done":{"type":"end","outcome":"safe"}}})"));
	// Model a project importer that stored an existing node but the wrong
	// continuation. The rest of the graph remains structurally valid.
	if (!FESGContext::Register(TEXT("fixture_frame"), TEXT("fixture_import_frame"), [](FESGContext& C, const FJsonObject& A)
	{
		const auto& Session = Ensure(Ensure(C.State(TEXT("dialogue")), TEXT("sessions")), TEXT("trip"));
		const auto& Stack = Arr(Session, TEXT("frames"));
		if (Stack.Num() != 1 || Stack[0]->Type != EJson::Object) return C.Fail(TEXT("missing_frame"));
		Stack[0]->AsObject()->SetStringField(TEXT("next"), Str(A, TEXT("next")));
		return true;
	})) return false;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_frame")); };
	DB.Send(TEXT("damage"), TEXT(R"({"do":"fixture_import_frame","next":"board"})"));
	if (!DB.Reopen()) return false;
	const TCHAR* Restore = TEXT(R"({"do":"dialogue_restore","session":"trip","step":3,"offer":1,"service_revision":0})");
	const auto Halt = Parse(DB.Send(TEXT("suspend"), Restore).Output);
	TestEqual(TEXT("Invalid continuation suspends"), Str(*Halt, TEXT("reason")), FString(TEXT("invalid_frame")));
	const TCHAR* Continue = TEXT(R"({"do":"dialogue_continue","session":"trip","membership":"a","step":3,"offer":1})");
	DB.Send(TEXT("held"), Continue, 0, TEXT("dialogue_suspended"));
	DB.Send(TEXT("repair"), TEXT(R"({"do":"fixture_import_frame","next":"done"})"));
	if (!DB.Reopen()) return false;
	TestEqual(TEXT("Resume after host repair"), Str(*Parse(DB.Send(TEXT("recover"), Restore).Output), TEXT("phase")), FString(TEXT("waiting")));
	TestEqual(TEXT("Original outcome"), Str(*Parse(DB.Send(TEXT("finish"), Continue).Output), TEXT("outcome")), FString(TEXT("safe")));
	return true;
}
#endif
