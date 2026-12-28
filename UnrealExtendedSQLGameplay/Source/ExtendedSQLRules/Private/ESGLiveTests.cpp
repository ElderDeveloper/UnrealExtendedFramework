// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGLive.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLiveCheckpointTest, "UnrealExtendedSQLGameplay.Rules.Live.Checkpoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLiveCheckpointTest::RunTest(const FString&)
{
	ESG::Tests::FSQLFixture Fixture(*this);
	if (!Fixture.Open()) return false;
	const FESGLiveConfig Config{TEXT("crew"), TEXT("host"), TEXT("ammo"), EESGLivePolicy::Checkpoint, 100, 8};
	auto Writer = FESGLive::Open(Fixture.Db.ToSharedRef(), Config);
	Fixture.Drain();
	if (!TestTrue(TEXT("Load checkpoint"), Writer && Writer->IsReady())) return false;
	TestFalse(TEXT("One owner per family"), FESGLive::Open(Fixture.Db.ToSharedRef(), Config).IsValid());
	const auto Player = Writer->Attach(TEXT("ada"));
	for (int32 I = 1; I <= 8; ++I) TestTrue(TEXT("Stage"), Writer->Set(Player, 20 - I, I));
	TestEqual(TEXT("Count threshold submits r8"), Writer->InFlightRevision(), int64(8));
	TestTrue(TEXT("Stage while r8 is pending"), Writer->Set(Player, 11, 9));
	Fixture.Drain();
	int32 Value = 0;
	TestTrue(TEXT("Committed snapshot"), Writer->Read(Player, Value, true) && Value == 12 && Writer->CommittedRevision() == 8);
	TestTrue(TEXT("Old acknowledgement does not erase r9"), Writer->Read(Player, Value) && Value == 11 &&
		Writer->CurrentRevision() == 9 && Writer->IsDirty() && Writer->DirtyAgeMs(15) == 6);
	// A later immediate transaction advanced the authoritative clock before the transition.
	FESGRequest Clock;
	Clock.Scope = Config.Scope;
	Clock.Issuer = Config.Issuer;
	Clock.Now = 20;
	Clock.Request = TEXT("later");
	Clock.Input = TEXT(R"({"do":"rule_fact","key":"keys","value":1})");
	if (!TestTrue(TEXT("Advance scope"), Fixture.Run(Clock).bAccepted)) return false;
	TestTrue(TEXT("Barrier drains the last change"), Writer->BeginBarrier(15) == EESGBarrier::Draining);
	Fixture.Drain();
	TestTrue(TEXT("Failed swap retains writer"), Writer->Barrier() == EESGBarrier::Blocked &&
		Writer->LastError() == TEXT("stale_clock") && Writer->IsDirty() && !Writer->Resume());
	TestFalse(TEXT("Frozen writer cannot edit"), Writer->Set(Player, 10, 20));
	TestTrue(TEXT("Retry refused snapshot"), Writer->Retry(20));
	Fixture.Drain();
	TestTrue(TEXT("Transfer allowed"), Writer->Barrier() == EESGBarrier::Ready && Writer->CommittedRevision() == 9);
	Writer.Reset();
	if (!Fixture.Reopen()) return false;
	Writer = FESGLive::Open(Fixture.Db.ToSharedRef(), Config);
	Fixture.Drain();
	if (!TestTrue(TEXT("Resume checkpoint"), Writer && Writer->IsReady())) return false;
	const auto Replacement = Writer->Attach(TEXT("ada"));
	TestFalse(TEXT("Reject a callback from the old world"), Writer->Set(Player, 0, 20));
	TestTrue(TEXT("Eleven on reopen"), Writer->Read(Replacement, Value, true) && Value == 11 && Writer->CommittedRevision() == 9);
	Writer->Set(Replacement, 10, 21);
	Writer->Tick(120);
	TestEqual(TEXT("Not yet due"), Writer->InFlightRevision(), int64(0));
	Writer->Tick(121);
	TestEqual(TEXT("Time threshold"), Writer->InFlightRevision(), int64(10));
	Writer->Set(Replacement, 9, 122);
	TestTrue(TEXT("Drain changes behind in-flight revision"), Writer->BeginBarrier(122) == EESGBarrier::Draining);
	Fixture.Drain();
	TestTrue(TEXT("Drained through eleven"), Writer->Barrier() == EESGBarrier::Ready && Writer->CommittedRevision() == 11);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLiveFrameTest, "UnrealExtendedSQLGameplay.Rules.Live.FrameAndTransient",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLiveFrameTest::RunTest(const FString&)
{
	ESG::Tests::FSQLFixture Fixture(*this);
	if (!Fixture.Open()) return false;
	FESGLiveConfig Config{TEXT("crew"), TEXT("host"), TEXT("stamina"), EESGLivePolicy::Frame};
	auto Writer = FESGLive::Open(Fixture.Db.ToSharedRef(), Config);
	Fixture.Drain();
	if (!TestTrue(TEXT("Open frame writer"), Writer && Writer->IsReady())) return false;
	const auto A = Writer->Attach(TEXT("ada")), B = Writer->Attach(TEXT("bo"));
	Writer->Set(A, 9, 1);
	Writer->Set(B, 5, 1, true);
	Writer->Set(A, 7, 1);
	TestFalse(TEXT("Keep dependent edits together"), Writer->Detach(A));
	TestTrue(TEXT("Skip explicitly independent departure"), Writer->Detach(B));
	int32 Value = -1;
	TestTrue(TEXT("Committed versus staged"), Writer->Read(A, Value, true) && Value == 0 && Writer->Read(A, Value) && Value == 7);
	int32 Deliveries = 0;
	FDelegateHandle Handle;
	Handle = Writer->OnSettled.AddLambda([&](const FESGResult& Reply)
	{
		++Deliveries;
		TestTrue(TEXT("Frame preserves both edits in order"), Reply.bAccepted && Reply.Events.Num() == 3 &&
			ESG::Int(*Reply.Events[0]->AsObject(), TEXT("value")) == 9 && ESG::Int(*Reply.Events[1]->AsObject(), TEXT("value")) == 7);
		// Unsubscribing frees this lambda with everything that it holds. What is still needed lies on the stack.
		FESGLive& Live = *Writer;
		const FESGLiveHandle Ada = A;
		Live.OnSettled.Remove(Handle);
		Live.Set(Ada, 6, 2);
		Live.BeginBarrier(2);
	});
	Writer->Tick(1);
	Fixture.Drain();
	TestTrue(TEXT("Unsubscribe and flush inside completion"), Deliveries == 1 && Writer->Barrier() == EESGBarrier::Ready &&
		Writer->Read(A, Value, true) && Value == 6);
	TestTrue(TEXT("Continue same authority"), Writer->Resume());
	const auto Returned = Writer->Attach(TEXT("bo"));
	TestTrue(TEXT("Skipped owner never committed"), Writer->Read(Returned, Value, true) && Value == 0);
	Config.Policy = EESGLivePolicy::Transient;
	Config.Family = TEXT("lock");
	const int64 Before = Fixture.Db->GetRevision();
	auto Temporary = FESGLive::Open(Fixture.Db.ToSharedRef(), Config);
	if (!Temporary) return false;
	const auto First = Temporary->Attach(TEXT("ada"));
	TestTrue(TEXT("Session-only lock"), Temporary->Set(First, 10, 3) && !Temporary->Read(First, Value, true));
	TestTrue(TEXT("Expire"), Temporary->Detach(First));
	const auto Next = Temporary->Attach(TEXT("ada"));
	TestTrue(TEXT("Old generation fenced"), !Temporary->Set(First, 5, 4) && Temporary->Read(Next, Value) && Value == 0);
	TestTrue(TEXT("No SQL work"), Temporary->BeginBarrier(4) == EESGBarrier::Ready &&
		Fixture.Db->GetRevision() == Before && !Fixture.Db->NumPending());
	return true;
}
#endif
