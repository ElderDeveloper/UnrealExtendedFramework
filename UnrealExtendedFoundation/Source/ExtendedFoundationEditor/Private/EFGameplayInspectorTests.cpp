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
	return true;
}

#endif
