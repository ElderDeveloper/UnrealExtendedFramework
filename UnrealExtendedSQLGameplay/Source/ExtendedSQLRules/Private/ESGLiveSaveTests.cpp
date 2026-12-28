// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLive.h"
#include "ESGStorage.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

namespace ESG::Tests
{
	static TSharedPtr<FESGLive> OpenAmmo(FSQLFixture& Sql, const TCHAR* Scope = TEXT("test_world"))
	{
		return FESGLive::Open(Sql.Db.ToSharedRef(),{Scope,TEXT("host"),TEXT("ammo"),EESGLivePolicy::Checkpoint,100000,64});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLiveCounterTest, "UnrealExtendedSQLGameplay.Rules.Live.CounterHasNoRange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGLiveCounterTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	Sql.Send(TEXT("define"),TEXT(R"({"do":"rule_fact_define","key":"ammo","revision":0,"default":30,"min":5,"max":99,"visible":"all"})"));
	auto Gun = Tests::OpenAmmo(Sql);
	Sql.Drain();
	const auto Ada = Gun->Attach(TEXT("ada"));
	// The first write of a new world meets the default, and after some minutes of play there are more changes than the range allows.
	for (int32 Shot = 1; Shot <= 150; ++Shot)
	{
		if (!TestTrue(TEXT("Fire"),Gun->Set(Ada,10 + Shot % 80,Shot))) return false;
		if (Shot % 10) continue;
		Gun->Flush(Shot);
		Sql.Drain();
		if (!TestEqual(FString::Printf(TEXT("Saved after %d"),Shot),Gun->LastError(),FString())) return false;
	}
	TestEqual(TEXT("In the file"),Sql.Value(TEXT("ammo"),TEXT("ada")),int64(80));
	TestTrue(TEXT("Fire"),Gun->Set(Ada,7,151));
	if (!Sql.Reopen()) return false;
	Gun.Reset();
	TestEqual(TEXT("The close takes the last one along"),Sql.Value(TEXT("ammo"),TEXT("ada")),int64(7));
	// Everybody may see the ammunition. How often it has changed is nobody's business.
	FESGRequest Nosy;
	Nosy.Scope = TEXT("test_world");
	Nosy.Issuer = TEXT("guest");
	Nosy.Request = TEXT("nosy");
	Nosy.Now = 200;
	Nosy.Input = TEXT(R"({"do":"rule_read","owner":"rule_live_revision","key":"ammo"})");
	Nosy.Resolve = [](const FJsonObject& Input, const FJsonObject&) { return TSharedPtr<FJsonObject>(Clone(Input)); };
	TestEqual(TEXT("The counter stays with the host"),Sql.Run(Nosy).Reason,FString(TEXT("private")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLiveSavesInARowTest, "UnrealExtendedSQLGameplay.Rules.Live.SavesInARow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGLiveSavesInARowTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	Sql.Send(TEXT("define"),TEXT(R"({"do":"rule_fact_define","key":"ammo","revision":0,"max":99})"));
	auto Gun = Tests::OpenAmmo(Sql);
	Sql.Drain();
	const auto Ada = Gun->Attach(TEXT("ada")), Bo = Gun->Attach(TEXT("bo"));
	TArray<FString> LeftOut;
	Gun->OnSettled.AddLambda([&](const FESGResult& Result) { if (!Result.bAccepted) LeftOut.Add(Result.Reason + TEXT(" ") + Result.Where); });
	int32 Now = 0;
	auto Save = [&] { return Sql.Db->Suspend().IsSuccess(); };

	// The second save comes before the first one has been confirmed.
	AddExpectedErrorPlain(TEXT("The staged ammo of bo in test_world cannot be saved: limit"),EAutomationExpectedErrorFlags::Contains,2);
	TestTrue(TEXT("Save"),Gun->Set(Ada,20,1) && Gun->Set(Bo,200,1) && Save());
	Sql.Db->Update();
	TestTrue(TEXT("Save again"),Gun->Set(Ada,19,2) && Gun->Set(Bo,300,2) && Save());
	TestTrue(TEXT("Go on"),Gun->Set(Ada,18,3) && Gun->Flush(3));
	Sql.Until(TEXT("Both are confirmed and the last change is written"),[&] { return !Gun->IsDirty() || !Gun->LastError().IsEmpty(); });
	TestTrue(TEXT("Nothing was refused"),Gun->LastError().IsEmpty() && Sql.Value(TEXT("ammo"),TEXT("ada")) == 18);
	TestTrue(TEXT("Each save names what it had to leave out"),LeftOut == TArray<FString>{TEXT("live_refused bo"),TEXT("live_refused bo")} && Gun->Read(Bo,Now) && Now == 0 && Sql.Value(TEXT("ammo"),TEXT("bo")) == 0);

	// Two saves that both fail, because somebody else writes in the last moment. The rows are there again at once.
	auto Foreign = [&]
	{
		FESQLCommand Command;
		auto& Step = Command.Statements.AddDefaulted_GetRef();
		Step.Sql = TEXT("UPDATE rule_scope SET revision=revision+100 WHERE scope='test_world'");
		Sql.Db->Write(MoveTemp(Command),[](FESQLResult) {});
	};
	Gun->Set(Ada,17,4);
	Foreign();
	TestFalse(TEXT("The first save fails"),Save());
	Gun->Set(Ada,16,5);
	TestFalse(TEXT("So does the second"),Save());
	Sql.Db->Update();
	Sql.Until(TEXT("Both have an answer"),[&] { return Sql.Db->NumPending() == 0; });
	TestTrue(TEXT("Everything is still staged"),Gun->IsDirty() && Gun->LastError().IsEmpty() && Gun->Read(Ada,Now) && Now == 16 && Gun->Read(Ada,Now,true) && Now == 18);
	TestTrue(TEXT("The rows are in memory"),Storage::Latest(*Sql.Db,TEXT("test_world")).IsValid());
	TestTrue(TEXT("It goes out with the next write"),Gun->Flush(6));
	Sql.Until(TEXT("Written"),[&] { return !Gun->IsDirty() || !Gun->LastError().IsEmpty(); });
	TestTrue(TEXT("In the file"),Gun->LastError().IsEmpty() && Sql.Value(TEXT("ammo"),TEXT("ada")) == 16);

	// A write that has just started meets the values of a save in the rows. That is no refusal.
	LeftOut.Reset();
	Gun->Set(Ada,15,7);
	Gun->Flush(7);
	TestTrue(TEXT("Save over a write"),Save());
	Sql.Until(TEXT("Settled"),[&] { return !Gun->IsDirty() || !Gun->LastError().IsEmpty(); });
	TestTrue(TEXT("Written once"),LeftOut.IsEmpty() && Gun->LastError().IsEmpty() && Gun->CommittedRevision() == Gun->CurrentRevision() && Sql.Value(TEXT("ammo"),TEXT("ada")) == 15);

	// Somebody gives the writer up while a save is on its way. The last change still arrives.
	Gun->Set(Ada,14,8);
	TestTrue(TEXT("Save"),Save());
	Gun->Set(Ada,13,9);
	FESGLive::Leave(Gun,9);
	TestFalse(TEXT("Gone"),Gun.IsValid());
	TestFalse(TEXT("Nobody else gets the family before that"),Tests::OpenAmmo(Sql).IsValid());
	Sql.Until(TEXT("The last writer is gone"),[&]
	{
		if (!Gun) Gun = Tests::OpenAmmo(Sql);
		return Gun.IsValid();
	});
	TestEqual(TEXT("The last change"),Sql.Value(TEXT("ammo"),TEXT("ada")),int64(13));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLiveManyScopesTest, "UnrealExtendedSQLGameplay.Rules.Live.ManyScopes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGLiveManyScopesTest::RunTest(const FString&)
{
	using namespace ESG;
	auto Name = [](int32 I) { return FString::Printf(TEXT("camp_%02d"),I); };
	struct FCamp { TSharedPtr<FESGLive> Writer; TArray<FESGLiveHandle> Guards; };
	auto Open = [&](Tests::FSQLFixture& Sql, TArray<FCamp>& Camps, int32 Count)
	{
		for (int32 I = 0; I < Count; ++I) Camps.AddDefaulted_GetRef().Writer = Tests::OpenAmmo(Sql,*Name(I));
		Sql.Drain();
		for (auto& Camp : Camps) for (int32 G = 0; G < 40; ++G) Camp.Guards.Add(Camp.Writer->Attach(FString::Printf(TEXT("guard_%d"),G)));
	};
	auto Shoot = [](TArray<FCamp>& Camps, int32 Value, int64 Now) { for (auto& Camp : Camps) for (const auto& Guard : Camp.Guards) Camp.Writer->Set(Guard,Value,Now); };
	{
		Tests::FSQLFixture Sql(*this);
		if (!Sql.Open()) return false;
		TArray<FCamp> Camps;
		Open(Sql,Camps,40);
		Shoot(Camps,7,1);
		if (!Sql.Reopen()) return false;
		Camps.Reset();
		int32 Saved = 0;
		for (int32 I = 0; I < 40; ++I) Saved += Sql.Value(TEXT("ammo"),TEXT("guard_39"),*Name(I)) == 7;
		TestEqual(TEXT("A close saves the values of forty scopes"),Saved,40);
	}
	// With the limits of an ordinary database there is less room. The save works, and those that had to stay behind are told.
	Tests::FSQLFixture Sql(*this);
	const FESQLLimits Ordinary;
	Sql.Profile.Limits.MaxStatements = Ordinary.MaxStatements;
	Sql.Profile.Limits.MaxCommandSteps = Ordinary.MaxCommandSteps;
	if (!Sql.Open()) return false;
	TArray<FCamp> Camps;
	Open(Sql,Camps,9);
	int32 Behind = 0;
	for (auto& Camp : Camps) Camp.Writer->OnSettled.AddLambda([&](const FESGResult& Result) { Behind += Result.Reason == TEXT("live_left_behind") && Result.Where == TEXT("plan_too_large"); });
	Shoot(Camps,5,1);
	AddExpectedErrorPlain(TEXT("are not part of this save: plan_too_large"),EAutomationExpectedErrorFlags::Contains,0);
	TestTrue(TEXT("The save itself works"),Sql.Db->Suspend().IsSuccess());
	Sql.Db->Update();
	const int32 Dirty = Camps.FilterByPredicate([](const FCamp& Camp) { return Camp.Writer->IsDirty(); }).Num();
	TestTrue(FString::Printf(TEXT("%d of 9 stayed behind and know it"),Behind),Behind > 0 && Behind < 9 && Dirty >= Behind);
	for (auto& Camp : Camps) Camp.Writer->Flush(2);
	Sql.Until(TEXT("They follow"),[&] { return !Camps.ContainsByPredicate([](const FCamp& Camp) { return Camp.Writer->IsDirty(); }); });
	int32 Saved = 0;
	for (int32 I = 0; I < 9; ++I) Saved += Sql.Value(TEXT("ammo"),TEXT("guard_39"),*Name(I)) == 5;
	TestEqual(TEXT("Everything is saved"),Saved,9);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLiveCrowdTest, "UnrealExtendedSQLGameplay.Rules.Live.Crowd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGLiveCrowdTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	Sql.Send(TEXT("start"),TEXT(R"({"do":[{"do":"rule_fact","owner":"unit_4999","key":"ammo","value":3},{"do":"rule_trigger","trigger":"never","event":"bell","revision":0,"actions":[{"do":"rule_change","key":"n","amount":1}]}]})"),1);
	auto Gun = Tests::OpenAmmo(Sql);
	Sql.Drain();
	// Enemies come and go all evening. Only those who are there count.
	int32 Attached = 0, Now = 0;
	FESGLiveHandle Last;
	for (int32 I = 0; I < 5000; ++I)
	{
		if (Last.Generation.IsValid()) Gun->Detach(Last);
		Last = Gun->Attach(FString::Printf(TEXT("unit_%d"),I));
		Attached += Last.Generation.IsValid();
	}
	TestTrue(TEXT("Five thousand units, one after the other"),Attached == 5000 && Gun->Read(Last,Now) && Now == 3);
	// What somebody else has given a unit before it comes is there.
	Sql.Send(TEXT("gift"),TEXT(R"({"do":"rule_fact","owner":"late","key":"ammo","value":12})"),2);
	const auto Late = Gun->Attach(TEXT("late"));
	TestTrue(TEXT("The present value"),Gun->Read(Late,Now) && Now == 12);

	// A family whose values take several calls each. Sixty-four of them do not fit into one plan.
	FESGLiveConfig Energy{TEXT("test_world"),TEXT("host"),TEXT("stamina"),EESGLivePolicy::Checkpoint,100000,64};
	Energy.Read = [](const FString& Owner) { return FString::Printf(TEXT(R"({"ask":"rule_read","owner":"%s","key":"energy"})"),*Owner); };
	Energy.Write = [](const FString& Owner, int32 Before, int32 After)
	{
		return FString::Printf(TEXT(R"({"when":{"ask":"rule_read","owner":"%s","key":"energy","at_least":0},"then":[{"do":"rule_change","owner":"%s","key":"energy","amount":%d},{"do":"rule_change","owner":"%s","key":"used","amount":1}]})"),
			*Owner,*Owner,After - Before,*Owner);
	};
	auto Lungs = FESGLive::Open(Sql.Db.ToSharedRef(),Energy);
	Sql.Drain();
	TArray<FESGLiveHandle> Crowd;
	for (int32 I = 0; I < 64; ++I) Crowd.Add(Lungs->Attach(FString::Printf(TEXT("unit_%d"),I)));
	for (const auto& Unit : Crowd) TestTrue(TEXT("Breathe"),Lungs->Set(Unit,50,3));
	Sql.Until(TEXT("In several writes"),[&] { return !Lungs->IsDirty() || !Lungs->LastError().IsEmpty(); });
	TestTrue(TEXT("All of them ") + Lungs->LastError(),Lungs->LastError().IsEmpty() && Sql.Value(TEXT("energy"),TEXT("unit_0")) == 50 && Sql.Value(TEXT("used"),TEXT("unit_63")) == 1);
	for (const auto& Unit : Crowd) Lungs->Set(Unit,49,4);
	for (const auto& Unit : Crowd) Lungs->Set(Unit,48,4);
	TestTrue(TEXT("Save"),Sql.Db->Suspend().IsSuccess());
	Sql.Until(TEXT("A save takes them in several plans"),[&] { return !Lungs->IsDirty() || !Lungs->LastError().IsEmpty(); });
	TestTrue(TEXT("Once each ") + Lungs->LastError(),Lungs->LastError().IsEmpty() && Sql.Value(TEXT("energy"),TEXT("unit_63")) == 48);

	// Nobody reads the events for the trigger, so the scope takes no more of them. Nothing is wrong with the value.
	FString Bells;
	for (int32 I = 0; I < 250; ++I) Bells += (I ? TEXT(",") : TEXT("")) + FString(TEXT(R"({"do":"rule_emit","event":"drum"})"));
	FString Refusal;
	for (int32 I = 0; I < 20 && Refusal.IsEmpty(); ++I)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("host");
		R.Request = TEXT("drums_") + LexToString(I);
		R.Now = 5;
		R.Input = TEXT("{\"do\":[") + Bells + TEXT("]}");
		Refusal = Sql.Run(R).Reason;
	}
	TestEqual(TEXT("The scope is full of unread events"),Refusal,FString(TEXT("reader_behind")));
	TArray<FString> Told;
	Gun->OnSettled.AddLambda([&](const FESGResult& Result) { Told.Add(Result.Reason + TEXT(" ") + Result.Where); });
	// Some room is left, so take more than that.
	for (int32 I = 0; I < 60; ++I) Gun->Set(Late,40 + I,6);
	for (int32 I = 0; I < 200 && Refusal == TEXT("reader_behind"); ++I)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("host");
		R.Request = TEXT("drum_") + LexToString(I);
		R.Now = 6;
		R.Input = TEXT(R"({"do":"rule_emit","event":"drum"})");
		if (!Sql.Run(R).bAccepted) break;
	}
	AddExpectedErrorPlain(TEXT("are not part of this save: reader_behind"),EAutomationExpectedErrorFlags::Contains,1);
	TestTrue(TEXT("The save works"),Sql.Db->Suspend().IsSuccess());
	Sql.Db->Update();
	TestTrue(TEXT("The value stays staged"),Told == TArray<FString>{TEXT("live_left_behind reader_behind")} && Gun->IsDirty() && Gun->Read(Late,Now) && Now == 99);
	Sql.Send(TEXT("drop"),TEXT(R"({"do":"rule_reader_drop","reader":"triggers"})"),7);
	Gun->Flush(8);
	Sql.Until(TEXT("Written when there is room"),[&] { return !Gun->IsDirty() || !Gun->LastError().IsEmpty(); });
	TestTrue(TEXT("The last value ") + Gun->LastError(),Gun->LastError().IsEmpty() && Sql.Value(TEXT("ammo"),TEXT("late")) == 99);
	return true;
}

// A pool frame that the session does not take leaves the rows as they are.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGRefusedFrameTest, "UnrealExtendedSQLGameplay.Rules.RefusedFrame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGRefusedFrameTest::RunTest(const FString&)
{
	using namespace ESG;
	if (OwnerOf(TEXT("attribute_settle")).IsEmpty()) { AddInfo(TEXT("Attributes are not enabled")); return true; }
	Tests::FSQLFixture Sql(*this);
	Sql.Profile.Limits.MaxQueueDepth = 6;
	if (!Sql.Open()) return false;
	Sql.Send(TEXT("start"),TEXT(R"({"do":"attribute_add","owner":"wolf","attributes":{"health":{"kind":"pool","amount":5000,"maximum":9000,"whole":true}}})"));
	auto Rows = Storage::Hold(Sql.Db.ToSharedRef(),TEXT("test_world"));
	Sql.Drain();
	int32 Refused = 0, Accepted = 0;
	for (int32 I = 0; I < 40; ++I)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = TEXT("hit_") + LexToString(I);
		R.Now = 1;
		R.Input = TEXT(R"({"do":"attribute_settle","steps":[{"do":"attribute_change","owner":"wolf","attribute":"health","amount":-1}]})");
		Submit(Sql.Db.ToSharedRef(),R,[&](FESGResult Result) { Accepted += Result.bAccepted; Refused += Result.Reason == TEXT("busy"); });
		// Somebody else fills the queue before the write of the frame comes.
		while (Sql.Db->NumPending() < 6)
		{
			FESQLStatement Q;
			Q.Sql = TEXT("SELECT count(*) FROM rule_scope");
			Sql.Db->Read(MoveTemp(Q),[](FESQLResult) {});
		}
		Sql.Db->Update();
		if (!Storage::Latest(*Sql.Db,TEXT("test_world"))) { AddError(FString::Printf(TEXT("No rows in memory after hit %d"),I)); break; }
		if (I % 4 == 3) Sql.Drain();
	}
	Sql.Drain();
	TestTrue(FString::Printf(TEXT("%d hits, %d without room"),Accepted,Refused),Accepted > 0 && Refused > 0);
	const auto Known = Storage::Latest(*Sql.Db,TEXT("test_world"));
	TestTrue(TEXT("Memory and file agree"),Known && Known->Revision == 1 + Accepted);
	return true;
}
#endif
