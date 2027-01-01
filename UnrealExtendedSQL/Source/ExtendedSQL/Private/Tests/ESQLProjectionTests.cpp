// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESQLSession.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLProjectionTest, "UnrealExtendedSQL.Session.ProjectedRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLProjectionTest::RunTest(const FString&)
{
	FESQLProfile Profile;
	Profile.Id=TEXT("projection");
	Profile.Storage=EESQLStorage::Memory;
	Profile.InitialSchema=TEXT("CREATE TABLE entry(id INTEGER PRIMARY KEY) STRICT;");
	Profile.Limits.MaxRows=2;
	Profile.Limits.MaxQueueDepth=3;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open projected session"),FESQLSession::Open(Profile,Session).IsSuccess())) return false;

	int32 Deliveries=0;
	int64 Sum=0;
	bool bWorker=false;
	TAtomic<int32> Unexpected{0};
	FESQLStatement Read;
	Read.Sql=TEXT("SELECT 3 UNION ALL SELECT 5");
	Session->ReadProjected(Read,[&](const FESQLResult& Data)
	{
		bWorker=!IsInGameThread();
		for (const auto& Row : Data.Rows) Sum+=Row[0].IntegerValue;
	},[&](FESQLResult Answer)
	{
		++Deliveries;
		TestTrue(TEXT("Detached projection, game thread status"),IsInGameThread() && bWorker && Answer.IsSuccess() &&
			Answer.Rows.IsEmpty() && Answer.Steps>0 && Sum==8);
	});
	const auto Ticket=Session->ReadProjected(Read,[](const FESQLResult&){},[&](FESQLResult Answer)
	{
		++Deliveries;
		TestTrue(TEXT("Cancellation fences delivery"),IsInGameThread() && Answer.Status==EESQLStatus::Cancelled);
	});
	TestTrue(TEXT("Cancel while awaiting delivery"),Session->Cancel(Ticket));
	auto Reject=[&](const FESQLResult&){++Unexpected;};
	FESQLStatement Oversize;
	Oversize.Sql=TEXT("SELECT 1 UNION ALL SELECT 2 UNION ALL SELECT 3");
	Session->ReadProjected(Oversize,Reject,[&](FESQLResult Answer)
	{
		++Deliveries;
		TestTrue(TEXT("Row limit precedes projection"),!Answer.IsSuccess());
	});
	Session->ReadProjected(Read,Reject,[&](FESQLResult Answer)
	{
		++Deliveries;
		TestTrue(TEXT("Full queue has no projection"),Answer.Status==EESQLStatus::Busy);
	});
	Session->Close();
	Session->ReadProjected(Read,Reject,[&](FESQLResult Answer)
	{
		++Deliveries;
		TestTrue(TEXT("Closed sessions do not run the projector"),Answer.Status==EESQLStatus::Closed);
	});
	TestEqual(TEXT("Every request completed once"),Deliveries,5);
	TestEqual(TEXT("Rejected reads never reached projection"),Unexpected.Load(),0);
	return true;
}
#endif
