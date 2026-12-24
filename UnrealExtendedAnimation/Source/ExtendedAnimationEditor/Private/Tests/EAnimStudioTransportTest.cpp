// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimProviders.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimRecords.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioTransportTest, "UnrealExtendedAnimation.Editor.StudioTransport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimStudioTransportTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
	FString Error;
	if (!EAnimEditor::FillExample(*Program, *NewObject<UEAnimRigBinding>(), *NewObject<UEAnimMotionBank>(), *Part, true, Error))
	{
		AddError(Error);
		return false;
	}
	for (FName Id : TArray<FName>{"giver","receiver"})
	{
		auto& Role = Program->Roles.AddDefaulted_GetRef();
		Role.Id = Role.Claim = Id;
		Role.State = Id == "giver" ? TEXT("move") : TEXT("reach");
		Role.Socket = TEXT("tool");
		Role.Beat = .45;
	}
	const FGuid Entity = FGuid::NewGuid();
	const TMap<FName,FGuid> Members = {{"giver",FGuid::NewGuid()},{"receiver",FGuid::NewGuid()}};
	FEAnimScene Host;
	FEAnimReplica Peer;
	TArray<FEAnimSnapshot> Snapshots;
	TArray<EEAnimDelivery> Deliveries;
	const auto Handle = FEAnimScene::OnObserved().AddLambda([&](const FEAnimSnapshot& Update, const void* Source,
		bool bBaseline, EEAnimDelivery Result)
	{
		if (Update.Entity != Entity) return;
		if (Source == &Peer) Deliveries.Add(Result);
		else if (!Source)
		{
			TestEqual(TEXT("Only admission is a baseline"), bBaseline, Snapshots.IsEmpty());
			Snapshots.Add(Update);
		}
	});
	ON_SCOPE_EXIT { FEAnimScene::OnObserved().Remove(Handle); };
	auto Admission = Host.Begin(*Program, Members, Entity, 1, 1, "giver", "receiver", .45);
	if (!Admission.bSuccess) { AddError(Admission.ToString()); return false; }
	Host.AdvanceTo(.45);
	if (!TestEqual(TEXT("Observed authority commands"), Snapshots.Num(), 2)) return false;
	TestEqual(TEXT("First owner retained"), Snapshots[0].Owner, FName("giver"));
	TestEqual(TEXT("Transferred owner"), Snapshots[1].Owner, FName("receiver"));
	for (int32 Index : {0, 1, 1})
	{
		TArray<uint8> Wire;
		FEAnimSnapshot Decoded;
		if (!TestTrue(TEXT("Wire round trip"), Snapshots[Index].Encode(Wire) && FEAnimSnapshot::Decode(Wire, Decoded))) return false;
		Peer.Receive(Decoded, Index == 0, FTransform::Identity, [](const FTransform&){});
	}
	TestTrue(TEXT("Replica capture preserves accepted and stale decisions"),
		Deliveries == TArray<EEAnimDelivery>{EEAnimDelivery::Accepted, EEAnimDelivery::Accepted, EEAnimDelivery::Stale});
	TestEqual(TEXT("Observation leaves ownership intact"), Peer.Get().Owner, Host.Snapshot.Owner);
	return true;
}
#endif
