// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "ESGWorld.h"
#include "Misc/ScopeExit.h"

namespace ESG::Scheduler { int64 NextWake(const FJsonObject& Root, int64 Now); }
namespace ESG::Tests
{
	/** A feature that has to catch up before anybody else may go on, as effects do after a late frame. */
	namespace LateWork
	{
		static int32 Wakes = 0;
		static bool bStuck = false;
		/** The names of the requests that have done this work. */
		static TSet<FString> RequestNames;
		static int64 Left(const FJsonObject& Root)
		{
			const auto* Rules = Obj(Root,TEXT("rules"));
			const auto* Facts = Rules ? Obj(*Rules,TEXT("facts")) : nullptr;
			const auto* Clock = Facts ? Obj(*Facts,TEXT("clock")) : nullptr;
			return Clock ? Int(*Clock,TEXT("late")) : 0;
		}
		static bool Step(FESGContext& C, const FJsonObject&) { return !Left(*C.Root) || C.Fail(TEXT("alarm_first")); }
		static bool Advance(FESGContext& C, const FJsonObject&)
		{
			RequestNames.Add(C.Request);
			if (bStuck || !Left(*C.Root)) return true;
			const auto Lower = Parse(TEXT(R"({"owner":"clock","key":"late","amount":-1})"));
			return C.Run(TEXT("rule_change"),*Lower);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGWakePageTest, "UnrealExtendedSQLGameplay.Rules.WorkThatWaits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGWakePageTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::LateWork;
	// Count the pages of the jobs beside the pages of a feature that comes first.
	auto Jobs = [](bool bCount)
	{
		UnregisterAlarm(TEXT("rules"));
		FESGAlarmSource Source;
		Source.Next = &Scheduler::NextWake;
		if (bCount) Source.Plan = [](int32 Limit) { ++Wakes; return FString::Printf(TEXT(R"({"do":"rule_wake","limit":%d})"),Limit); };
		else Source.Plan = [](int32 Limit) { return FString::Printf(TEXT(R"({"do":"rule_wake","limit":%d})"),Limit); };
		RegisterAlarm(TEXT("rules"),Source);
	};
	Jobs(true);
	FESGContext::Register(TEXT("late_work"),TEXT("late_step"),&Step);
	FESGContext::Register(TEXT("late_work"),TEXT("late_advance"),&Advance);
	FESGAlarmSource Late;
	Late.bReadsOthers = true;
	Late.Next = [](const FJsonObject& Root, int64) { return Left(Root) ? int64(500) : int64(-1); };
	Late.Plan = [](int32) { return FString(TEXT(R"({"do":"late_advance"})")); };
	RegisterAlarm(TEXT("late_work"),Late);
	ON_SCOPE_EXIT
	{
		UnregisterAlarm(TEXT("late_work"));
		FESGContext::Unregister(TEXT("late_work"));
		Jobs(false);
	};
	Wakes = 0;
	bStuck = false;
	RequestNames.Reset();

	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	Sql.Send(TEXT("setup"),TEXT(R"({"do":[{"do":"rule_fact","owner":"clock","key":"late","value":5},
		{"do":"rule_schedule","job":"bread","duration":10,"units":2,"interval":1000,"actions":[{"do":"late_step"},{"do":"rule_change","owner":"oven","key":"bread","amount":1}]},
		{"do":"rule_quote","quote":"swap","revision":0,"expires":20,"parties":["bo"],"settle":[{"do":"rule_change","key":"sold","amount":1}],
			"release":[{"do":"late_step"},{"do":"rule_change","owner":"oven","key":"back","amount":1}]},
		{"do":"rule_trigger","trigger":"smell","event":"knock","revision":0,"holder":"scope","actions":[{"do":"late_step"},{"do":"rule_change","owner":"oven","key":"smell","amount":1}]},
		{"do":"rule_emit","event":"knock"}]})"));
	int64 Serial = 0;
	auto Oven = [&](const TCHAR* Key)
	{
		return Int(*Parse(Sql.Send(*(TEXT("read_") + LexToString(++Serial)),*FString::Printf(TEXT(R"({"do":"rule_read","owner":"oven","key":"%s"})"),Key),Sql.Db->GetWorldTimeUs() / 1000).Output),TEXT("value"));
	};
	auto Pump = [&](double Seconds, TFunctionRef<bool()> Done)
	{
		const double End = FPlatformTime::Seconds() + Seconds;
		while (!Done() && FPlatformTime::Seconds() < End) { Sql.Db->Update(); FPlatformProcess::SleepNoStats(.001f); }
		return Done();
	};
	auto Alarm = FESGAlarm::Start(Sql.Db.ToSharedRef(),TEXT("test_world"));
	if (!TestTrue(TEXT("started"),Alarm.IsValid()) || !TestTrue(TEXT("opens"),Pump(60,[&] { return Alarm->IsOpen(); }))) return false;
	Sql.Db->SetWorldTimeUs(900000);
	TestTrue(TEXT("Everything is settled in the end"),Pump(60,[&] { return Alarm->NextDue() == 1010 && Sql.Db->NumPending() == 0; }));
	TestTrue(TEXT("A job, an offer and a trigger have waited and lost nothing"),Oven(TEXT("bread")) == 1 && Oven(TEXT("back")) == 1 && Oven(TEXT("smell")) == 1);
	TestTrue(FString::Printf(TEXT("%d pages for it"),Wakes),Wakes <= 12);

	// The other feature does not get on. The jobs look again from time to time and write nothing.
	bStuck = true;
	Sql.Send(TEXT("late"),TEXT(R"({"do":"rule_fact","owner":"clock","key":"late","value":1})"),900);
	Sql.Db->SetWorldTimeUs(1100000);
	Wakes = 0;
	Pump(.2,[] { return false; });
	const int64 Revision = Sql.Db->GetRevision();
	Pump(1.5,[] { return false; });
	TestTrue(FString::Printf(TEXT("%d pages without progress"),Wakes),Wakes > 0 && Wakes <= 8 && Sql.Db->GetRevision() == Revision);
	bStuck = false;
	TestTrue(TEXT("It goes on by itself"),Pump(60,[&] { return Alarm->NextDue() == -1 && Sql.Db->NumPending() == 0; }));
	TestEqual(TEXT("With the second loaf"),Oven(TEXT("bread")),int64(2));

	// A chance belongs to its request. The alarm of the next session names its own ones anew, or their luck would come again.
	Alarm.Reset();
	if (!Sql.Reopen()) return false;
	const TSet<FString> Earlier = RequestNames;
	RequestNames.Reset();
	Sql.Send(TEXT("late_again"),TEXT(R"({"do":"rule_fact","owner":"clock","key":"late","value":1})"),1100);
	Alarm = FESGAlarm::Start(Sql.Db.ToSharedRef(),TEXT("test_world"));
	TestTrue(TEXT("The next session works too"),Alarm.IsValid() && Pump(60,[&] { return RequestNames.Num() > 0; }));
	TestTrue(TEXT("No name comes again"),Earlier.Num() > 0 && Earlier.Intersect(RequestNames).IsEmpty());
	Alarm.Reset();
	return true;
}
#endif
