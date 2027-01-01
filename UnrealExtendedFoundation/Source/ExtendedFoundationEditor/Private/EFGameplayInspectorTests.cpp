// Copyright Moon Punch Games. All Rights Reserved.

#include "EFGameplayInspector.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFGameplayInspectorHistoryTest, "ExtendedFoundation.GameplayTrace.History",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFGameplayInspectorHistoryTest::RunTest(const FString& Parameters)
{
	using namespace EFGameplayInspector;
	FHistory History;
	FEFGameplayTraceEntry E;
	E.Stage = TEXT("Action");
	E.Id = 11;
	E.NetMode = TEXT("ListenServer");
	E.Detail = TEXT("InteractionCompleted");
	History.Append(E);
	E.Id = 12;
	E.NetMode = TEXT("Client");
	E.Detail = TEXT("Receipt");
	History.Append(E);
	E.Id = 11;
	E.NetMode = TEXT("ListenServer");
	E.Stage = TEXT("Quest.Route");
	E.Detail = TEXT("WrongPlayer");
	E.Outcome = EEFTraceOutcome::Rejected;
	History.Append(E);
	E.Stage = TEXT("Quest.Objective");
	E.Detail = TEXT("Chest 1 -> 2");
	E.Outcome = EEFTraceOutcome::Changed;
	History.Append(E);

	auto Matches = History.Filter(TEXT("interaction Chest"), TEXT("ListenServer"), TEXT("Rejected"));
	if (!TestEqual(TEXT("Any host can match a filter"), Matches.Num(), 1)) return false;
	TestEqual(TEXT("Full matching chain despite nested dispatch"), Matches[0]->Steps.Num(), 3);
	TestTrue(TEXT("A rejecting peer cannot hide real progress"), Matches[0]->Highlight->Outcome == EEFTraceOutcome::Changed);
	TestTrue(TEXT("Unrelated peers stay separate"), History.Filter(TEXT("Chest"), TEXT("Client"), TEXT("")).IsEmpty());
	TestEqual(TEXT("IDs are searchable"), History.Filter(TEXT("12"), TEXT(""), TEXT("")).Num(), 1);
	E.Stage = TEXT("Cloud.Result");
	E.Outcome = EEFTraceOutcome::Rejected;
	E.Operation = 42;
	E.Playtest = TEXT("Depot");
	E.Attempt = 1;
	E.Step = 3;
	E.Detail = TEXT("Conflict");
	History.Append(E);
	auto Recent = History.Filter(TEXT(""), TEXT(""), TEXT(""));
	TestTrue(TEXT("Follow includes late completions"), Recent.Num() == 2 && Recent.Last()->Steps[0]->Id == 11);
	auto Failed = History.Filter(TEXT("op:42 step:1.3 Chest"), TEXT(""), TEXT("Rejected"), TEXT("Cloud."));
	TestTrue(TEXT("Keep failed delivery visible beside quest progress"), Failed.Num() == 1 &&
		Failed[0]->bDownstreamFailure && Failed[0]->Steps.Num() == 4);
	TestTrue(TEXT("Stage filter excludes unrelated steps"), History.Filter(TEXT(""), TEXT(""), TEXT(""), TEXT("SQL.")).IsEmpty());
	TestEqual(TEXT("Find step matches the exact playtest"), History.Filter(TEXT("playtest:Depot step:1.3"), TEXT(""), TEXT("")).Num(), 1);
	TestTrue(TEXT("Distinct playtests at the same step"), History.Filter(TEXT("playtest:depot step:1.3"), TEXT(""), TEXT("")).IsEmpty());
	E.Id = 13;
	E.Stage = TEXT("SQL.Request");
	E.Operation = 55;
	E.Outcome = EEFTraceOutcome::Info;
	History.Append(E);
	E.Operation = 56;
	E.Stage = TEXT("SQL.Result");
	E.Outcome = EEFTraceOutcome::Changed;
	History.Append(E);
	auto Pending = History.Filter(TEXT("op:55"), TEXT(""), TEXT(""));
	TestTrue(TEXT("A sibling result cannot settle an open request"), Pending.Num() == 1 &&
		Pending[0]->bAwaitingResult && !Pending[0]->bDownstreamFailure);
	E.Operation = 55;
	History.Append(E);
	Pending = History.Filter(TEXT("op:55"), TEXT(""), TEXT(""));
	TestTrue(TEXT("Matching result closes the operation"), Pending.Num() == 1 && !Pending[0]->bAwaitingResult);
	History.Reset(2);
	for (int32 Index = 1; Index <= EFGameplayTrace::MaxRows + 3; ++Index)
	{
		E.Id = Index;
		History.Append(E);
	}
	const auto Snapshot = History.Snapshot();
	TestEqual(TEXT("Bounded history"), Snapshot.Num(), EFGameplayTrace::MaxRows);
	TestEqual(TEXT("Carry over previous losses"), History.Dropped(), 5);
	if (Snapshot.IsEmpty()) return false;
	TestEqual(TEXT("Oldest retained step comes first"), Snapshot[0].Id, uint64(4));
	TestEqual(TEXT("Latest step comes last"), Snapshot.Last().Id, E.Id);
	History.Reset();
	TestTrue(TEXT("Clear resets drops"), History.Dropped() == 0 && History.Num() == 0);
	FEFGameplayTraceEntry Message;
	Message.Id = 23;
	Message.Stage = TEXT("Bus");
	Message.World = TEXT("Harbor");
	Message.Origin.Scope = TEXT("Game");
	Message.Origin.ChainId = 22;
	Message.Origin.PublicationId = 2;
	Message.Origin.ParentPublicationId = 1;
	Message.Origin.Channel = TEXT("Game.Items.Collected");
	Message.Origin.OwnerModule = TEXT("Items");
	Message.Origin.PublisherClass = TEXT("Pickup");
	Message.Origin.PayloadType = TEXT("ItemEvent");
	Message.Origin.Player = TEXT("Local.1");
	Message.Origin.Instance = TEXT("4");
	History.Append(Message);
	Message.Id = 22;
	Message.Origin.PublicationId = 1;
	Message.Origin.ParentPublicationId = 0;
	Message.Origin.Channel = TEXT("Game.Inventory");
	History.Append(Message);
	auto Filtered = History.Filter(TEXT("channel:Game.Items owner:Items publisher:Pickup type:ItemEvent world:Harbor instance:4 player:Local.1 chain:22 publication:2 scope:Game"), {}, {});
	TestTrue(TEXT("Child delivery closes first but stays with the root"), Filtered.Num() == 1 && Filtered[0]->Steps.Num() == 2);
	TestTrue(TEXT("Channel tree uses full segments"), History.Channels().Num() == 4 &&
		History.Filter(TEXT("channel:Game.Item"), {}, {}).IsEmpty() && History.Filter(TEXT("scope:Process"), {}, {}).IsEmpty());

	return true;
}

#endif
