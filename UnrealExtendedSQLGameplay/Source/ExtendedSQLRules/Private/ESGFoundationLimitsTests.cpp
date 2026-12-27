// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESQLLedger.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGFoundationLimits,"UnrealExtendedSQLGameplay.Rules.FoundationLimits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESGFoundationLimits::RunTest(const FString&)
{
	ESG::Tests::FSQLFixture Host(*this);
	Host.Profile.Limits.MaxStatements=128;
	Host.Profile.Limits.MaxCommandSteps=150000;
	Host.Profile.bManagedWorld=true;
	Host.Profile.OpenMode=EESQLOpenMode::OpenExisting;
	Host.Profile.InitialSchema.Reset();
	FESQLWorldPlan Plan;
	Plan.ProfileId=Host.Profile.Id;
	auto& Release=Plan.Releases.AddDefaulted_GetRef();
	Release.Version=1;
	Release.Schema=ESG::Schema()+TEXT("CREATE TABLE sample(id INTEGER PRIMARY KEY, seen INTEGER NOT NULL) STRICT;");
	Release.WorldSeed=TEXT("INSERT INTO sample VALUES(1,0),(2,0),(3,0);");
	FESQLUpgradeReport Report;
	const auto Prepared=FESQLWorld::Prepare(Plan,{},Host.Profile.Path,Report);
	if (!TestTrue(TEXT("Managed sample ")+Prepared.Message,Prepared.IsSuccess()) || !Host.Open()) return false;

	// 160 independent registrations, a 128-step batch and the first oversized request.
	TArray<FESQLNamedCommand> Calls;
	for (int32 N=0;N<160;++N)
	{
		FESQLNamedCommand Call;
		Call.Command=FString::Printf(TEXT("tag_sample_%d"),N);
		Call.Inputs.Add(TEXT("n"),FESQLValue::Integer(1));
		const FString Contract=FString::Printf(TEXT(R"({"id":"%s","version":1,"mode":"write",
			"parameters":[{"id":"in_n","name":"n","type":"int64"}],"expect_rows":[{"min":2}],"refused_as":["too_few"]})"),*Call.Command);
		const auto Loaded=Host.Db->LoadContract(TEXT("UPDATE sample SET seen=esql_now_us() WHERE id>=:n"),Contract);
		if (!TestTrue(Call.Command+TEXT(" ")+Loaded.Message,Loaded.IsSuccess())) return false;
		if (N>=32) Calls.Add(MoveTemp(Call));
	}
	FESQLCommand Full, Oversized;
	if (!TestTrue(TEXT("Expanded batch"),Host.Db->BindBatch(Calls,Full).IsSuccess() && Full.Statements.Num()==128)) return false;
	const auto First=Calls[0];
	Calls.Add(First);
	TestFalse(TEXT("Reject 129 before enqueue"),Host.Db->BindBatch(Calls,Oversized).IsSuccess());
	Full.bPreview=true;
	auto Preview=MakeShared<FESQLResult>();
	Host.Db->Write(MoveTemp(Full),[Preview](FESQLResult R){ *Preview=MoveTemp(R); });
	Host.Drain();
	TestTrue(TEXT("128 checked statements, no publication"),Preview->IsSuccess() && Preview->bPreview && Preview->Changes==384);

	constexpr int64 Clock=123456789;
	if (!Host.Db->SetWorldTimeUs(Clock)) return false;
	{
		FESQLLedger Ledger(Host.Db.ToSharedRef());
		auto Attempt=[&](int64 Number,int64 MinimumId)
		{
			auto Call=First;
			Call.Inputs[TEXT("n")]=FESQLValue::Integer(MinimumId);
			FESQLCommand Body;
			auto Answer=MakeShared<FESQLResult>();
			if (!TestTrue(TEXT("Bind guest command"),Host.Db->BindBatch({Call},Body).IsSuccess())) return *Answer;
			FESQLRequestId Id{Host.Db->GetWorldId(),Host.Db->GetWorldEpoch(),TEXT("ada"),Number};
			Ledger.Submit(Id,Call.Command,1,MoveTemp(Body),[Answer](FESQLResult R){ *Answer=MoveTemp(R); });
			Host.Drain();
			return *Answer;
		};
		const auto Short=Attempt(1,3);
		TestTrue(TEXT("One row rolls back ")+Short.Message,Short.Status==EESQLStatus::Refused && Short.Message==TEXT("too_few"));
		const auto Enough=Attempt(2,2);
		TestTrue(TEXT("Two rows commit ")+Enough.Message,Enough.IsSuccess() && !Enough.bReceiptReplay);
		const auto Again=Attempt(2,2);
		TestTrue(TEXT("Replay exact decision ")+Again.Message,Again.IsSuccess() && Again.bReceiptReplay);
	}
	if (!Host.Reopen()) return false;
	TestEqual(TEXT("Microseconds survive reopen"),Host.Db->GetWorldTimeUs(),Clock);
	FESQLStatement Read;
	Read.Sql=TEXT("SELECT seen,esql_now_us() AS micros,esql_now() AS seconds FROM sample ORDER BY id");
	auto Out=MakeShared<FESQLResult>();
	Host.Db->Read(MoveTemp(Read),[Out](FESQLResult R){ *Out=MoveTemp(R); });
	Host.Drain();
	if (!TestTrue(TEXT("Sample clock ")+Out->Message,Out->IsSuccess() && Out->Rows.Num()==3)) return false;
	for (int32 I=0;I<3;++I)
	{
		const auto& Row=Out->Rows[I];
		TestTrue(TEXT("Exact queue time"),Row[0].IntegerValue==(I?Clock:0) && Row[1].IntegerValue==Clock &&
			Row[2].RealValue==double(Clock)/1000000.);
	}
	return true;
}
#endif
