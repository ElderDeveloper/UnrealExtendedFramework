// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGInteractionFocus.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "ESQLWrites.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionFocusLoadSQL, TEXT("UnrealExtendedSQLGameplay.Interactions.FocusLoadSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionFocusLoadSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("mount"),TEXT(R"({"do":"interaction_register","object":"frame","state":"mounted","verbs":{}})"));
	for (int32 Batch=0; Batch<4; ++Batch)
	{
		TArray<FString> Steps;
		for (int32 J=0; J<8; ++J)
		{
			const int32 I=Batch*8+J;
			Steps.Add(FString::Printf(TEXT(R"({"do":"interaction_register","object":"box_%d","state":"lit","offer_ttl":500,
				"audience":{"v_0":"keeper","v_1":"guest","v_2":"guest","v_3":"guest","v_4":"guest","v_5":"guest","v_6":"guest","v_7":"guest"},
				"verbs":{"fill":{"state":"lit","role":"keeper"},"look":{"state":"lit","role":"guest"},
					"secret":{"state":"lit","hidden":true}}})"),I));
			Steps.Add(FString::Printf(TEXT(R"({"do":"interaction_attach","object":"box_%d","generation":1,"revision":1,
				"support":"frame","support_generation":1,"support_revision":1,"verified":true})"),I));
		}
		const auto Plan = TEXT("{\"do\":[")+FString::Join(Steps,TEXT(","))+TEXT("]}");
		if (!SQL.Send(*FString::Printf(TEXT("shelf_%d"),Batch),*Plan).bAccepted) return false;
	}
	const auto Offers = TEXT(R"({"do":"interaction_offers","object":"box_0","generation":1,"binding":1})");
	const auto Initial = SQL.Send(TEXT("reference"),Offers,0,TEXT(""),TEXT("v_0"));
	SQL.Send(TEXT("replaced"),TEXT(R"({"do":"interaction_offers","object":"box_0","generation":2,"binding":1})"),0,TEXT("stale_offer"),TEXT("v_0"));
	SQL.Send(TEXT("old_shape"),TEXT(R"({"do":"interaction_offers","object":"box_0","generation":1,"binding":2})"),0,TEXT("stale_offer"),TEXT("v_0"));
	SQL.Db->SetProfiling(true);
	Interactions::FFocusQueue Queue(SQL.Db.ToSharedRef(),TEXT("test_world"));
	TArray<uint64> Handles;
	TArray<int32> Calls;
	Calls.Init(0,256);
	bool bAllowed = true;
	auto Add = [&](int32 I)
	{
		return Queue.Watch(FString::Printf(TEXT("v_%d"),I%8),FString::Printf(TEXT("box_%d"),I/8),
			[&,I](FJsonObject& A)
			{
				A.SetNumberField(TEXT("generation"),1);
				A.SetNumberField(TEXT("binding"),1);
				return I!=2 || bAllowed;
			},[&,I](const FJsonObject* Grant)
			{
				++Calls[I];
				if (!Grant) return;
				const auto* Tap = Obj(*Grant,TEXT("tap"));
				TestTrue(TEXT("Only authorized prompt"),Tap && Str(*Tap,TEXT("verb"))==(I%8==0 ? TEXT("fill") : TEXT("look")) &&
					!Grant->HasField(TEXT("hold")) && !Json(*Grant).Contains(TEXT("secret")));
				if (I==0 && Calls[I]==1) TestEqual(TEXT("Matches direct token including support"),Json(*Grant),Initial.Output);
			});
	};
	for (int32 I=0;I<256;++I) Handles.Add(Add(I));
	if (!TestEqual(TEXT("Bounded subscriber count"),Queue.Stats().Active,256)) return false;
	TestEqual(TEXT("Overflow fails closed"),Add(0),uint64(0));
	auto Pump = [&](int64 Now)
	{
		int32 Total=0;
		for (int32 Batch=0;Batch<40;++Batch)
		{
			const int32 Count=Queue.Pump(Now,8);
			if (!Count) break;
			TestTrue(TEXT("Bounded page, no overlap"),Count<=8 && Queue.Pump(Now,8)==0);
			SQL.Drain();
			Total+=Count;
		}
		return Total;
	};
	TestEqual(TEXT("All serviced in 32 pages"),Pump(0),256);
	auto InitialStats=Queue.Stats();
	if (!TestTrue(TEXT("Grouped on one object, ancestor and buckets plus header"),
		InitialStats.Queries==32 && InitialStats.SourceRows==128 && InitialStats.Rows==256 &&
		InitialStats.Failures==0 && InitialStats.Bytes>0 && Queue.RefreshAt()==500)) return false;
	const int64 BeforeIdle=SQL.Db->GetTraceSample().Completed;
	for (int32 I=0;I<10000;++I) if (Queue.Pump(I/21,8)) return TestTrue(TEXT("Unexpected idle read"),false);
	TestEqual(TEXT("Ten thousand idle checks issue zero SQL"),SQL.Db->GetTraceSample().Completed,BeforeIdle);
	TestNull(TEXT("Deadline closes stale offer"),Queue.Offers(Handles[0],500));
	TestEqual(TEXT("Page at expiry"),Queue.Pump(500,8),8);
	Queue.Invalidate(Handles[0]);
	Queue.Drop(Handles[1]);
	SQL.Drain();
	TestTrue(TEXT("Obsolete callbacks discarded"),Calls[0]==1 && Calls[1]==1 && Queue.Stats().Discarded==2);
	Handles[1]=Add(1);
	TestEqual(TEXT("Invalidated and new listeners return after the tail"),Pump(500),250);
	for (int32 Count : Calls) if (Count!=2) return TestTrue(TEXT("Expired grant starved"),false);
	bAllowed=false;
	Queue.Invalidate(Handles[2]);
	TestTrue(TEXT("Project authorization revoked"),!Queue.Offers(Handles[2],500) && Pump(500)==1 && Calls[2]==3 && !Queue.Offers(Handles[2],500));
	SQL.Send(TEXT("deny"),TEXT(R"({"do":"interaction_access","object":"box_0","generation":1,"revision":2,"viewer":"v_0","access_revision":1})"),501);
	TestNull(TEXT("Withdraw before next pump"),Queue.Offers(Handles[0],501));
	TestEqual(TEXT("Scope notifications serviced"),Pump(501),256);
	TestTrue(TEXT("Only SQL revocation produced a new delivery"),Queue.Stats().Denials==2 && Queue.Stats().Rows==512 &&
		!Queue.Offers(Handles[0],501) && Queue.Offers(Handles[1],501) && Calls[255]==2);
	SQL.Send(TEXT("unload"),TEXT(R"({"do":"interaction_rebind","object":"frame","generation":1,"revision":1,"binding":1,"unbound":true})"),502);
	Pump(502);
	TestTrue(TEXT("All descendants suspended without new hit"),Queue.Stats().Denials==256 && !Queue.Offers(Handles[255],502));
	SQL.Send(TEXT("reload"),TEXT(R"({"do":"interaction_rebind","object":"frame","generation":1,"revision":1,"binding":2})"),503);
	Pump(503);
	TestTrue(TEXT("Only authorized listeners resume"),Queue.Stats().Rows==766 && Queue.Offers(Handles[255],503) &&
		!Queue.Offers(Handles[2],503) && !Queue.Offers(Handles[0],503));
	const auto Stats=Queue.Stats();
	AddInfo(FString::Printf(TEXT("Focus %d active, 10000 idle checks, 0 idle queries, %lld SQL pages, max %d viewers, peak %lld SQL steps, %lld source rows / %lld UTF-8 body bytes, %lld changed grants / %lld UTF-8 bytes, %lld withdrawals, %lld discarded replies"),
		Stats.PeakActive,Stats.Queries,Stats.PeakPage,Stats.PeakSteps,Stats.SourceRows,Stats.SourceBytes,Stats.Rows,Stats.Bytes,Stats.Denials,Stats.Discarded));
	TestTrue(TEXT("Measured bounds"),Stats.PeakPage==8 && Stats.PeakSteps>0 && Stats.Failures==0);
	for (uint64 Handle : Handles) Queue.Drop(Handle);
	SQL.Send(TEXT("stream_out"),TEXT(R"({"do":"interaction_rebind","object":"frame","generation":1,"revision":1,"binding":3,"unbound":true})"),504);
	TestTrue(TEXT("No watches after focus loss"),Queue.Stats().Active==0 && !Pump(504) && Queue.Stats().Queries==Stats.Queries);
	return true;
}
#endif
