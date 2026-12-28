// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAttributeWatch.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGPlan.h"
#include "ESGSQLFixture.h"
#include "ESQLSubsystem.h"
#include "ESQLWrites.h"
#include "Testing/EFTestHelpers.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeWatchTest, "UnrealExtendedSQLGameplay.Attributes.CommittedView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGAttributeWatchTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	FESQLProfile Profile;
	Profile.Id = TEXT("attribute_view");
	Profile.InitialSchema = ESG::Schema();
	Profile.Tracked = {TEXT("rule_scope")};
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	TSharedPtr<FESQLSession> Db;
	if (!Owner || !TestTrue(TEXT("open profile"),Owner->OpenSession(Profile,Db).IsSuccess())) return false;
	auto Drain = [&]()
	{
		const double End = FPlatformTime::Seconds() + 8.;
		while (Db->NumPending() && FPlatformTime::Seconds() < End)
		{
			Db->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		TestEqual(TEXT("drained"),Db->NumPending(),0);
	};
	auto Write = [&](const TCHAR* Key, const TCHAR* Input, bool bPreview = false)
	{
		FESGRequest R;
		R.Issuer = TEXT("alice");
		R.Scope = TEXT("vale");
		R.Request = Key;
		R.Input = Input;
		R.bPreview = bPreview;
		ESG::Submit(Db.ToSharedRef(),R,[this](FESGResult Reply)
		{
			TestTrue(TEXT("accepted ") + Reply.Reason,Reply.bAccepted);
		});
		Drain();
	};
	const TCHAR* Add = TEXT(R"({"do":"attribute_add","owner":"wolf","attributes":{
		"cap":{"amount":50},"health":{"kind":"pool","cap_id":"cap","when_cap_changes":"keep_share"},
		"secret":{"amount":0},"pending":{"writer":"external","provider":"motion"}}})");
	Write(TEXT("initial"),Add);
	auto Watch = [&](TArray<FString> Fields)
	{
		auto* View = UESGAttributeWatch::WatchAttributes(Game.Get(),Profile.Id,TEXT("vale"),TEXT("wolf"),1,Fields);
		View->Activate();
		return View;
	};
	auto* Private = Watch({TEXT("health"),TEXT("secret"),TEXT("pending")});
	auto* Nearby = Watch({TEXT("health")});
	auto* Spectator = Watch({});
	Drain();
	double Value = -1;
	TestTrue(TEXT("initial snapshot with held zero"),Private->ReadOwner().Sequence==1 && Private->ReadOwner().Amounts.Num()==2 &&
		Private->ReadAmount(TEXT("secret"),Value) && Value==0 && !Private->ReadAmount(TEXT("pending"),Value));
	TestTrue(TEXT("host redacts by viewer"),Nearby->ReadOwner().Amounts.Num()==1 && !Nearby->ReadAmount(TEXT("secret"),Value) &&
		Spectator->ReadOwner().Amounts.IsEmpty() && Spectator->ReadOwner().Sequence==1);
	Write(TEXT("masked"),TEXT(R"({"do":"attribute_change","owner":"wolf","attribute":"secret","amount":12})"));
	TestTrue(TEXT("no side channel for hidden writes"),Private->ReadOwner().Sequence==2 && Nearby->ReadOwner().Sequence==1);
	Write(TEXT("fraction"),TEXT(R"({"do":"attribute_change","owner":"wolf","attribute":"secret","amount":0.25})"));
	TestTrue(TEXT("projected fractional column"),Private->ReadOwner().Sequence==3 && Private->ReadAmount(TEXT("secret"),Value) &&
		Value==12.25 && Nearby->ReadOwner().Sequence==1);
	Private->SetAttributeVisibility(1,{TEXT("health"),TEXT("secret"),TEXT("pending"),TEXT("absent"),TEXT("extra")});
	Drain();
	TestTrue(TEXT("wide and narrow projections agree"),Private->ReadOwner().Sequence==3 && Private->ReadOwner().Amounts.Num()==2 &&
		Private->ReadAmount(TEXT("secret"),Value) && Value==12.25 && !Private->ReadAmount(TEXT("pending"),Value));
	Private->SetAttributeVisibility(1,{TEXT("health"),TEXT("secret"),TEXT("pending")});
	Drain();
	TestTrue(TEXT("narrowing retains exactly the same visible numbers"),Private->ReadOwner().Sequence==3);
	const TCHAR* Hits = TEXT(R"({"do":[{"do":"attribute_change","owner":"wolf","attribute":"health","amount":-5},{"do":"attribute_change","owner":"wolf","attribute":"health","amount":-7}]})");
	Write(TEXT("hits"),Hits,true);
	TestTrue(TEXT("preview invisible"),Nearby->ReadOwner().Sequence==1 && Nearby->ReadAmount(TEXT("health"),Value) && Value==50);
	Write(TEXT("hits"),Hits);
	TestTrue(TEXT("coalesced hits"),Nearby->ReadOwner().Sequence==2 && Nearby->ReadAmount(TEXT("health"),Value) && Value==38);
	auto* Meter = Watch({TEXT("health"),TEXT("cap")});
	Drain();
	Write(TEXT("boost"),TEXT(R"({"do":"attribute_modify","owner":"wolf","source":"coat","parts":[{"attribute":"cap","amount":50,"op":"add","key":"padding"}]})"));
	TestTrue(TEXT("cap contribution and proportional health appear together"),Meter->ReadOwner().Sequence==2 &&
		Meter->ReadAmount(TEXT("cap"),Value) && Value==100 && Meter->ReadAmount(TEXT("health"),Value) && Value==76);
	TestTrue(TEXT("derived change does not disclose its cap"),Nearby->ReadOwner().Sequence==3 &&
		Nearby->ReadAmount(TEXT("health"),Value) && Value==76 && !Nearby->ReadAmount(TEXT("cap"),Value));
	Nearby->SetAttributeVisibility(1,{});
	TestTrue(TEXT("leave area purges immediately"),Nearby->ReadOwner().Amounts.IsEmpty());
	Private->SetAttributeVisibility(1,{TEXT("health")});
	TestFalse(TEXT("identity change removes private keys"),Private->ReadAmount(TEXT("secret"),Value));
	Nearby->SetAttributeVisibility(1,{TEXT("health")});
	TestFalse(TEXT("malformed grant revokes"),Nearby->SetAttributeVisibility(1,{TEXT("secret"),TEXT("bad.name")}));
	Drain();
	TestTrue(TEXT("cannot restore late grant"),Nearby->ReadOwner().Amounts.IsEmpty());
	auto* Late = Watch({TEXT("health")});
	Late->SetAttributeVisibility(2,{TEXT("health")});
	Drain();
	TestTrue(TEXT("pending old actor reply ignored"),Late->ReadOwner().Sequence==1 && Late->ReadOwner().Amounts.IsEmpty());
	Write(TEXT("remove"),TEXT(R"({"do":"attribute_remove","owner":"wolf","generation":1})"));
	TestTrue(TEXT("tombstone"),Private->ReadOwner().Amounts.IsEmpty() && Meter->ReadOwner().Amounts.IsEmpty());
	Write(TEXT("new"),Add);
	TestTrue(TEXT("explicit new generation only"),Private->ReadOwner().Amounts.IsEmpty() &&
		Late->ReadAmount(TEXT("health"),Value) && Value==50 && Spectator->ReadOwner().Sequence==1);
	auto* Rejoin = Watch({});
	Rejoin->SetAttributeVisibility(2,{TEXT("health")});
	Drain();
	TestTrue(TEXT("rejoin receives current public state"),Rejoin->ReadOwner().Amounts.OrderIndependentCompareEqual(Late->ReadOwner().Amounts));
	Rejoin->Cancel();
	TestTrue(TEXT("release clears cached amount"),Rejoin->IsFinished() && !Rejoin->ReadAmount(TEXT("health"),Value));
	Late->OnNativeSnapshot.AddLambda([Late](const FESGAttributeSnapshot&){ Late->Cancel(); });
	Write(TEXT("again"),Hits);
	TestTrue(TEXT("cancel inside callback"),Late->IsFinished() && Late->ReadOwner().Amounts.IsEmpty());
	Db->Close();
	TestTrue(TEXT("closed session releases subscriptions"),Private->IsFinished() && Spectator->IsFinished() && Nearby->IsFinished());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSharedAttributeWatchTest, "UnrealExtendedSQLGameplay.Attributes.SharedWatchSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGSharedAttributeWatchTest::RunTest(const FString&)
{
	using namespace ESG;
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	if (!Owner) return false;
	Tests::FSQLFixture A(*this), B(*this);
	A.Profile.Limits.MaxCommandSteps = 150000;
	A.Profile.Limits.MaxQueueDepth = 2;
	B.Profile.Id = TEXT("other_watch");
	if (!Owner->OpenSession(A.Profile,A.Db).IsSuccess() || !Owner->OpenSession(B.Profile,B.Db).IsSuccess()) return false;
	B.Send(TEXT("other"),TEXT(R"({"do":"attribute_add","owner":"wolf_0","attributes":{"health":{"amount":77}}})"));
	for (int32 Batch=0; Batch<3; ++Batch)
	{
		FString Seed = TEXT(R"({"do":[)");
		for (int32 I=0; I<100; ++I)
		{
			if (I) Seed += TEXT(",");
			Seed += FString::Printf(TEXT(R"({"do":"attribute_add","owner":"wolf_%d","attributes":{"health":{"kind":"pool","amount":100},"secret":{"amount":777}}})"),100*Batch+I);
		}
		if (!A.Send(*FString::Printf(TEXT("seed_%d"),Batch),*(Seed + TEXT("]}"))).bAccepted) return false;
	}
	auto Watch = [&](const FString& Profile, int32 Index, TArray<FString> Fields)
	{
		auto* Node = UESGAttributeWatch::WatchAttributes(Game.Get(),Profile,TEXT("test_world"),
			TEXT("wolf_") + LexToString(Index),Index+1,Fields);
		Node->Activate();
		return Node;
	};
	auto* Other = Watch(B.Profile.Id,0,{TEXT("health")});
	UESGAttributeWatch* Public[300];
	UESGAttributeWatch* Personal[300];
	A.Db->SetProfiling(true);
	const int64 Start = A.Db->GetTraceSample().Completed;
	for (int32 I=0; I<300; ++I)
	{
		Public[I] = Watch(A.Profile.Id,I,{TEXT("health")});
		Personal[I] = Watch(A.Profile.Id,I,{TEXT("health"),TEXT("secret")});
	}
	A.Drain();
	B.Drain();
	TestTrue(TEXT("initial subscriptions share the in-flight queue"),A.Db->GetTraceSample().Completed-Start <= 2);
	double Value = -1;
	for (int32 I=0; I<300; ++I)
	{
		if (!TestTrue(TEXT("fresh grants"), Public[I]->ReadOwner().Sequence==1 && Public[I]->ReadOwner().Amounts.Num()==1 &&
			Public[I]->ReadAmount(TEXT("health"),Value) && Value==100 && !Public[I]->ReadAmount(TEXT("secret"),Value) &&
			Personal[I]->ReadOwner().Sequence==1 && Personal[I]->ReadAmount(TEXT("secret"),Value) && Value==777)) return false;
	}
	Public[0]->OnNativeSnapshot.AddLambda([Sibling=Personal[0]](const FESGAttributeSnapshot&){ Sibling->SetAttributeVisibility(1,{}); });
	const int64 Before = A.Db->GetTraceSample().Completed;
	const int64 Steps = Public[0]->GetSharedReadSteps();
	A.Send(TEXT("damage"),TEXT(R"({"do":"attribute_change","owner":"wolf_0","attribute":"health","amount":-4})"));
	const auto Sample = A.Db->GetTraceSample();
	const int64 Delta = Public[0]->GetSharedReadSteps()-Steps;
	// -ESGVerifyImages reads every commit back, so only an ordinary run can count the round trips.
	TestTrue(TEXT("one plan read, write and shared page"),(Tests::IsStrict() || Sample.Completed-Before==3) && Delta>0);
	TestTrue(TEXT("sibling revoked during delivery"), Personal[0]->ReadOwner().Sequence==2 && Personal[0]->ReadOwner().Amounts.IsEmpty());
	TestTrue(TEXT("one changed public owner"), Public[0]->ReadOwner().Sequence==2 && Public[0]->ReadAmount(TEXT("health"),Value) &&
		Value==96 && Public[299]->ReadOwner().Sequence==1 && Personal[1]->ReadOwner().Sequence==1);
	TestTrue(TEXT("same scope in another profile is isolated"), Other->ReadOwner().Sequence==1 && Other->ReadAmount(TEXT("health"),Value) && Value==77);
	AddInfo(FString::Printf(TEXT("SharedWatchSQL viewers=600 owners=300 pages=1 steps=%lld worker_us=%.1f callback_us=%.1f"),
		Delta,Sample.LastWorkerUs,Sample.LastCallbackUs));
	Personal[0]->SetAttributeVisibility(1,{TEXT("secret")});
	Personal[0]->Cancel();
	A.Drain();
	TestTrue(TEXT("cancel in flight keeps siblings"),Personal[0]->IsFinished() && Personal[0]->ReadOwner().Amounts.IsEmpty() &&
		Public[0]->ReadAmount(TEXT("health"),Value) && Value==96);
	if (!Owner->CloseSession(A.Profile.Id).IsSuccess()) return false;
	TestTrue(TEXT("profile close detaches only its listeners"),Public[299]->IsFinished() && Other->IsActive());
	A.Db.Reset();
	A.Profile.InitialSchema.Reset();
	A.Profile.OpenMode = EESQLOpenMode::OpenExisting;
	A.Profile.Limits.MaxRows = 4;
	A.Profile.Limits.MaxQueueDepth = 1;
	if (!Owner->OpenSession(A.Profile,A.Db).IsSuccess()) return false;
	A.Db->SetProfiling(true);
	FESQLStatement Occupied;
	Occupied.Sql = TEXT("SELECT 1");
	A.Db->Read(MoveTemp(Occupied),[](FESQLResult){});
	for (int32 I=0; I<12; ++I) Public[I] = Watch(A.Profile.Id,I,{TEXT("health")});
	A.Drain();
	TestEqual(TEXT("one busy predecessor then three bounded pages"),A.Db->GetTraceSample().Completed,int64(4));
	for (int32 I=0; I<12; ++I)
		TestTrue(TEXT("no cached answer from closed session"),Public[I]->ReadOwner().Sequence==1 &&
			Public[I]->ReadAmount(TEXT("health"),Value) && Value==(I ? 100 : 96));
	if (!Owner->CloseSession(A.Profile.Id).IsSuccess()) return false;
	A.Db.Reset();
	A.Profile.Limits.MaxRows = 1;
	if (!Owner->OpenSession(A.Profile,A.Db).IsSuccess()) return false;
	auto* Single = Watch(A.Profile.Id,0,{TEXT("health"),TEXT("secret")});
	Single->SetAttributeVisibility(1,{TEXT("health")});
	A.Drain();
	TestTrue(TEXT("single-row read honors a narrower grant while in flight"),Single->ReadOwner().Sequence==1 &&
		Single->ReadAmount(TEXT("health"),Value) && Value==96 && !Single->ReadAmount(TEXT("secret"),Value));
	Single->SetAttributeVisibility(1,{TEXT("health"),TEXT("secret")});
	A.Drain();
	TestTrue(TEXT("multiple field rows under a one-row profile"),Single->ReadOwner().Sequence==2 &&
		Single->ReadAmount(TEXT("secret"),Value) && Value==777 && Single->ReadAmount(TEXT("health"),Value) && Value==96);
	Single->SetAttributeVisibility(2,{TEXT("health")});
	A.Drain();
	TestTrue(TEXT("single-row read rejects stale generation"),Single->ReadOwner().Sequence==3 && Single->ReadOwner().Amounts.IsEmpty());
	Owner->CloseSession(A.Profile.Id);
	Owner->CloseSession(B.Profile.Id);
	return true;
}
#endif
