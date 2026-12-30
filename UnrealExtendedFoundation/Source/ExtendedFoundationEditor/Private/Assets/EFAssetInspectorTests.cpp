// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetInspector.h"

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetInspectorHistoryTest, "ExtendedFoundation.Assets.Inspector",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetInspectorHistoryTest::RunTest(const FString&)
{
	using namespace EFAssetInspector;
	FHistory History;
	FEFAssetLoadEvent E;
	E.Stage = TEXT("Requested");
	E.Session = FGuid::NewGuid();
	E.RequestId = 3;
	E.NetMode = TEXT("Client");
	E.Playtest = TEXT("PlacementPreview");
	E.World = TEXT("Harbor");
	E.TotalItems = 1;
	E.Items.AddDefaulted_GetRef().Path = TEXT("/Game/Crate.Crate");
	E.Items[0].Expected = TEXT("StaticMesh");
	History.Append(E);
	const FGuid Client = E.Session;
	E.Session = FGuid::NewGuid();
	E.NetMode = TEXT("ListenServer");
	History.Append(E);
	E.Stage = TEXT("Pending");
	History.UpdateLive({ E });
	const auto Requests = History.Filter(EPage::Requests, TEXT("harbor mesh preview crate"), {});
	if (!TestEqual(TEXT("Pending replaces only its own request"), Requests.Num(), 2)) return false;
	TestTrue(TEXT("Current waits first"), Requests[0]->Stage == TEXT("Pending") && Requests[1]->Session == Client);
	TestEqual(TEXT("Sessions with the same request ID stay isolated"), History.Filter(EPage::Requests, TEXT("3"), Client).Num(), 1);
	TestEqual(TEXT("Discover both sessions"), History.Sessions().Num(), 2);

	E.Stage = TEXT("LiveLease");
	E.LeaseId = 3;
	History.UpdateLive({ E });
	E = {};
	E.Stage = TEXT("Sync");
	E.Code = TEXT("NotFound");
	History.Append(E);
	TestEqual(TEXT("Process events ignore session filter on Sync tab"), History.Filter(EPage::Sync, TEXT("notfound"), Client).Num(), 1);
	TestEqual(TEXT("Sync rows stay out of Requests"), History.Filter(EPage::Requests, TEXT(""), {}).Num(), 2);
	TestEqual(TEXT("Export includes captured and currently held rows"), History.Snapshot().Num(), 4);
	History.Clear();
	TestEqual(TEXT("Clearing history leaves the live snapshot intact"), History.Filter(EPage::Leases, TEXT("crate"), {}).Num(), 1);
	History.UpdateLive({});
	TestTrue(TEXT("Releasing removes the lease from view"), History.Filter(EPage::Leases, TEXT(""), {}).IsEmpty());

	for (int32 I = 0; I < FHistory::MaxEvents + 2; ++I)
	{
		E.RequestId = I;
		History.Append(E);
	}
	const auto Snapshot = History.Snapshot();
	TestTrue(TEXT("Event limit drops oldest first"), Snapshot.Num() == FHistory::MaxEvents &&
		Snapshot[0].RequestId == 2 && Snapshot.Last().RequestId == E.RequestId && History.Dropped() == 2);
	History.Clear();
	E.Items.SetNum(FEFAssetLoadEvent::MaxRows);
	const int32 Capacity = FHistory::MaxItems / E.Items.Num();
	for (int32 I = 0; I <= Capacity; ++I) History.Append(E);
	TestTrue(TEXT("Large groups also obey an item budget"), History.Num() == Capacity && History.Dropped() == 1);
	return true;
}
#endif
