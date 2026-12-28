// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDirectorProvider.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace ESGDirectorTests
{
	/** A small world with a pool of actors. It outlives the host, as a saved level does. */
	struct FStage
	{
		struct FActor
		{
			FString Delivery, Place;
			int64 Life = 0;
			bool bActive = false;
		};
		TMap<FString,FActor> Actors;
		TSet<FString> Blocked;
		/** Places whose ground still loads, for so many looks. */
		TMap<FString,int32> Loading;
		TMap<FString,int32> Fails;
		TArray<TFunction<void()>> Replies;
		bool bLate = false, bLost = false;
		int32 Made = 0, Removed = 0, Looked = 0, Captured = 0;
		FGuid Handle;

		explicit FStage(int32 Version = 1)
		{
			FESGEncounterProvider P;
			P.Version = Version;
			P.Subjects = {TEXT("guard"),TEXT("archer")};
			P.Capture = [this](const FESGEncounterEntry& E, FESGPlaceFacts& Facts)
			{
				++Captured;
				if (int32* Left = Loading.Find(E.Destination); Left && (*Left)-- > 0) return false;
				Facts.bSafe = !Blocked.Contains(E.Destination);
				for (const auto& Pair : Actors) Facts.bOccupied |= Pair.Value.bActive && Pair.Value.Place == E.Destination;
				return true;
			};
			P.Realize = [this](const FESGEncounterEntry& E, TFunction<void(FESGEncounterBody)> Reply)
			{
				FESGEncounterBody Body;
				if (int32* Left = Fails.Find(E.Subject); Left && *Left > 0) --*Left;
				else Body = Spawn(E);
				if (bLost) return;
				if (bLate) Replies.Add([Reply,Body]{ Reply(Body); });
				else Reply(Body);
			};
			P.Lookup = [this](const FESGEncounterEntry& E, TFunction<void(EESGLookup,FESGEncounterBody)> Reply)
			{
				++Looked;
				for (const auto& Pair : Actors)
					if (Pair.Value.bActive && Pair.Value.Delivery == E.DeliveryKey()) return Reply(EESGLookup::Found,{Pair.Key,Pair.Value.Life});
				Reply(EESGLookup::Missing,{});
			};
			P.Release = [this](const FESGEncounterEntry&, const FESGEncounterBody& Body)
			{
				auto* Actor = Actors.Find(Body.Binding);
				if (!Actor || Actor->Life != Body.Generation || !Actor->bActive) return;
				Actor->bActive = false;
				++Removed;
			};
			P.Sites = [](const FESGEncounterEntry&) { return ESG::Parse(TEXT(R"({"yard":{"safe":true},"attic":{"safe":true}})")).ToSharedPtr(); };
			Handle = FESGEncounterProvider::Register(TEXT("stage"),MoveTemp(P));
		}
		~FStage() { FESGEncounterProvider::Unregister(TEXT("stage"),Handle); }
		FESGEncounterBody Spawn(const FESGEncounterEntry& E)
		{
			FString Name;
			for (const auto& Pair : Actors) if (!Pair.Value.bActive) { Name = Pair.Key; break; }
			if (Name.IsEmpty()) Name = FString::Printf(TEXT("actor_%d"),Actors.Num()+1);
			auto& Actor = Actors.FindOrAdd(Name);
			++Actor.Life;
			Actor.bActive = true;
			Actor.Delivery = E.DeliveryKey();
			Actor.Place = E.Destination;
			++Made;
			return {Name,Actor.Life};
		}
		int32 Active() const
		{
			int32 Count = 0;
			for (const auto& Pair : Actors) Count += Pair.Value.bActive;
			return Count;
		}
		void Answer()
		{
			auto Now = MoveTemp(Replies);
			Replies.Reset();
			for (auto& Reply : Now) Reply();
		}
	};

	/** The committed rows and the host over them. */
	struct FTheatre
	{
		ESG::Tests::FSQLFixture DB;
		FStage Stage;
		TSharedPtr<FESGEncounterHost> Host;
		TArray<FString> Problems;
		int32 Step = 0;

		explicit FTheatre(FAutomationTestBase& Test) : DB(Test) {}
		TSharedRef<FJsonObject> Do(const FString& Plan, const TCHAR* Failure = TEXT(""))
		{
			return ESG::Parse(DB.Send(*FString::Printf(TEXT("step_%d"),++Step),*Plan,DB.Db->GetWorldTimeUs()/1000,Failure).Output);
		}
		FString State(const FString& Entry) { return ESG::Str(*Do(FString::Printf(TEXT(R"({"do":"director_read","entry":"%s"})"),*Entry)),TEXT("state")); }
		bool Begin(const FString& HostSession)
		{
			Host = FESGEncounterHost::Start(DB.Db.ToSharedRef(),TEXT("test_world"),HostSession);
			if (Host) Host->OnProblem.AddLambda([this](const FESGEncounterEntry& E, const FString& Reason) { Problems.Add((E.Entry.IsEmpty() ? E.Source : E.Entry) + TEXT(" ") + Reason); });
			return Host.IsValid();
		}
		/** Run until the condition holds, or until the time is over. */
		bool Until(TFunctionRef<bool()> Done)
		{
			const double End = FPlatformTime::Seconds() + 8;
			while (!Done() && FPlatformTime::Seconds() < End) { DB.Db->Update(); Stage.Answer(); FPlatformProcess::SleepNoStats(.001f); }
			return Done();
		}
		bool Rest() { return Until([this]{ return Host->IsIdle(); }); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorProviderNames, "UnrealExtendedSQLGameplay.Director.ProviderNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorProviderNames::RunTest(const FString&)
{
	FESGEncounterProvider Half;
	Half.Capture = [](const FESGEncounterEntry&, FESGPlaceFacts&) { return true; };
	TestFalse(TEXT("All four functions are needed"),FESGEncounterProvider::Register(TEXT("half"),Half).IsValid());
	TestEqual(TEXT("Nobody"),FESGEncounterProvider::VersionOf(TEXT("stage")),0);
	FGuid Old;
	{
		ESGDirectorTests::FStage First(3);
		Old = First.Handle;
		TestTrue(TEXT("Registered"),Old.IsValid() && FESGEncounterProvider::VersionOf(TEXT("stage")) == 3);
		ESGDirectorTests::FStage Second(4);
		TestTrue(TEXT("The name is taken"),!Second.Handle.IsValid() && FESGEncounterProvider::VersionOf(TEXT("stage")) == 3);
	}
	ESGDirectorTests::FStage Third(5);
	TestTrue(TEXT("The name is free again"),Third.Handle.IsValid());
	TestFalse(TEXT("An old handle removes nothing"),FESGEncounterProvider::Unregister(TEXT("stage"),Old));
	TestEqual(TEXT("Still there"),FESGEncounterProvider::VersionOf(TEXT("stage")),5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorHostTest, "UnrealExtendedSQLGameplay.Director.HostKeepsBodies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorHostTest::RunTest(const FString&)
{
	ESGDirectorTests::FTheatre T(*this);
	if (!T.DB.Open()) return false;
	T.Do(TEXT(R"({"do":[{"do":"director_set_capacity","bucket":"room","capacity":9},{"do":"director_set_capacity","bucket":"hall","capacity":9},
		{"do":"director_start","source":"gate","session":"one","lifetime":"rebuildable","provider":"stage","version":1,"rewards":{"slain":[{"do":"rule_change","key":"gold","amount":5}]}},
		{"do":"director_start","source":"tale"}]})"));
	if (!TestTrue(TEXT("Host"),T.Begin(TEXT("one")))) return false;
	auto Reserve = [&](const TCHAR* Entry, const TCHAR* Subject, const TCHAR* Site)
	{
		T.Do(FString::Printf(TEXT(R"({"do":"director_reserve","source":"gate","session":"one","revision":1,"entry":"%s","subject":"%s","sites":{"%s":{"safe":true}},"costs":{"room":1}})"),Entry,Subject,Site));
	};
	T.Stage.Blocked.Add(TEXT("door"));
	T.Stage.Fails.Add(TEXT("archer"),1);
	Reserve(TEXT("a"),TEXT("guard"),TEXT("wall"));
	Reserve(TEXT("b"),TEXT("guard"),TEXT("door"));
	Reserve(TEXT("c"),TEXT("archer"),TEXT("roof"));
	Reserve(TEXT("d"),TEXT("ghost"),TEXT("cellar"));
	// An entry of a source without a provider belongs to somebody else.
	T.Do(TEXT(R"({"do":"director_reserve","source":"tale","revision":1,"entry":"story","subject":"guard","sites":{"hut":{"safe":true}},"costs":{"room":1}})"));
	TestTrue(TEXT("Three bodies"),T.Until([&]{ return T.Host->NumBodies() == 3; }));
	const auto* B = T.Host->BodyOf(TEXT("b"));
	TestTrue(TEXT("The unsafe place was left for another one"),B && T.Stage.Actors.FindRef(B->Binding).Place == TEXT("attic"));
	TestTrue(TEXT("One failure was repeated, one subject is unknown"),T.Problems.Contains(TEXT("c not_created")) && T.Problems.Contains(TEXT("d missing_provider")) && T.Problems.Num() == 2);
	TestEqual(TEXT("No other body was ever made"),T.Stage.Made,3);
	TestEqual(TEXT("The rows agree"),T.State(TEXT("c")),FString(TEXT("live")));
	TestEqual(TEXT("Not our entry"),T.State(TEXT("story")),FString(TEXT("pending")));

	bool bPaid = false;
	T.Host->Retire(TEXT("a"),TEXT("slain"),TEXT("alice"),[&](const FESGResult& R) { bPaid = R.bAccepted; });
	TestTrue(TEXT("Defeated and removed"),T.Until([&]{ return T.Stage.Active() == 2; }) && bPaid && !T.Host->BodyOf(TEXT("a")));
	TestEqual(TEXT("Paid once"),ESG::Int(*T.Do(TEXT(R"({"do":"rule_read","key":"gold"})")),TEXT("value")),int64(5));
	// The habitat sleeps while nobody is near, then its animal comes back with another body.
	T.Do(TEXT(R"({"do":"director_park","source":"gate","session":"one","entry":"b","generation":1,"delivery":2})"));
	TestTrue(TEXT("Parked entries keep no body"),T.Until([&]{ return T.Stage.Active() == 1; }));
	T.Do(TEXT(R"({"do":"director_wake","source":"gate","session":"one","entry":"b","generation":2,"delivery":2,"sites":{"wall":{"safe":true}}})"));
	TestTrue(TEXT("Awake again"),T.Until([&]{ return T.Host->BodyOf(TEXT("b")) != nullptr; }));
	// Survivors of a stopped source stay until somebody ends them.
	T.Do(TEXT(R"({"do":"director_stop","source":"gate","session":"one","revision":1})"));
	TestTrue(TEXT("Quiet"),T.Rest());
	TestEqual(TEXT("Two survivors"),T.Stage.Active(),2);
	T.Do(TEXT(R"({"do":"director_retire","source":"gate","session":"one","entry":"c","generation":1,"delivery":2,"outcome":"left"})"));
	TestTrue(TEXT("Ended by the host, removed by the driver"),T.Until([&]{ return T.Stage.Active() == 1; }));
	T.Host->Stop();
	T.Do(TEXT(R"({"do":"director_retire","source":"gate","session":"one","entry":"b","generation":2,"delivery":3,"outcome":"left"})"));
	T.DB.Drain();
	TestEqual(TEXT("A stopped host touches nothing"),T.Stage.Active(),1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorHostHorde, "UnrealExtendedSQLGameplay.Director.HostOfAHorde",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorHostHorde::RunTest(const FString&)
{
	ESGDirectorTests::FTheatre T(*this);
	if (!T.DB.Open()) return false;
	T.Do(TEXT(R"({"do":[{"do":"director_set_capacity","bucket":"room","capacity":999},{"do":"director_start","source":"gate","session":"one","provider":"stage","version":1}]})"));
	constexpr int32 Bodies = 240;
	for (int32 First=0; First<Bodies; First+=60)
	{
		FString Plans;
		for (int32 I=First; I<First+60; ++I)
			Plans += FString::Printf(TEXT(R"(%s{"do":"director_reserve","source":"gate","session":"one","revision":1,"entry":"e%d","subject":"guard","sites":{"p%d":{"safe":true}},"costs":{"room":1}})"),I>First ? TEXT(",") : TEXT(""),I,I);
		T.Do(TEXT(R"({"do":[)") + Plans + TEXT("]}"));
	}
	const TCHAR* Look = TEXT(R"({"do":"rule_read","key":"gold"})");
	const int64 First = T.DB.Send(TEXT("before"),Look).Revision;
	const double Start = FPlatformTime::Seconds();
	T.Begin(TEXT("one"));
	TestTrue(TEXT("The whole horde stands"),T.Until([&]{ return T.Host->NumBodies() == Bodies && T.Host->IsIdle(); }));
	const double Stood = (FPlatformTime::Seconds()-Start)*1000;
	const int64 Commits = T.DB.Send(TEXT("after"),Look).Revision - First - 1;
	TestTrue(FString::Printf(TEXT("%lld transactions for two orders of every body"),Commits),Commits >= 2 && Commits <= 24);
	TestTrue(TEXT("Every body was made once"),T.Stage.Made == Bodies && T.Stage.Active() == Bodies);
	// The world goes on. Nothing of it concerns the horde, so nobody looks at its places again.
	const int32 Before = T.Stage.Captured;
	const double Begin = FPlatformTime::Seconds();
	for (int32 I=0; I<20; ++I)
	{
		T.Do(TEXT(R"({"do":"rule_change","key":"gold","amount":1})"));
		T.Rest();
	}
	TestEqual(TEXT("No place was looked at"),T.Stage.Captured,Before);
	AddInfo(FString::Printf(TEXT("20 commits beside %d bodies took %.1f ms with their database writes. The bodies themselves took %.1f ms in %lld transactions."),Bodies,(FPlatformTime::Seconds()-Begin)*1000,Stood,Commits));
	T.Host->Retire(TEXT("e7"),TEXT("slain"));
	TestTrue(TEXT("One falls, the others stay"),T.Until([&]{ return T.Stage.Active() == Bodies-1; }) && T.Stage.Captured == Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorRestartedHost, "UnrealExtendedSQLGameplay.Director.HostAfterRestart",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorRestartedHost::RunTest(const FString&)
{
	ESGDirectorTests::FTheatre T(*this);
	if (!T.DB.Open()) return false;
	T.Do(TEXT(R"({"do":[{"do":"director_set_capacity","bucket":"room","capacity":9},{"do":"director_start","source":"gate","session":"one","provider":"stage","version":1},
		{"do":"director_start","source":"other","session":"one","provider":"stage","version":2}]})"));
	T.Begin(TEXT("one"));
	auto Reserve = [&](const TCHAR* Entry, const TCHAR* Site)
	{
		T.Do(FString::Printf(TEXT(R"({"do":"director_reserve","source":"gate","session":"one","revision":1,"entry":"%s","subject":"guard","sites":{"%s":{"safe":true}},"costs":{"room":1}})"),Entry,Site));
	};
	Reserve(TEXT("lives"),TEXT("wall"));
	Reserve(TEXT("gone"),TEXT("gate"));
	TestTrue(TEXT("Two live"),T.Until([&]{ return T.Host->NumBodies() == 2; }));
	// The process ends after the bodies were made and before anybody has heard of them.
	T.Stage.bLost = true;
	Reserve(TEXT("found"),TEXT("roof"));
	Reserve(TEXT("missing"),TEXT("yard"));
	TestTrue(TEXT("Both are on their way"),T.Until([&]{ return T.Stage.Made == 4; }));
	T.Host.Reset();
	if (!T.DB.Reopen()) return false;
	T.Stage.bLost = false;
	// Of the saved level two actors are missing: one that was confirmed and one that was not.
	for (auto& Pair : T.Stage.Actors) if (Pair.Value.Delivery.StartsWith(TEXT("gone")) || Pair.Value.Delivery.StartsWith(TEXT("missing"))) Pair.Value.bActive = false;
	T.Do(TEXT(R"({"do":"rule_open","session":"second"})"));
	T.Problems.Reset();
	T.Begin(TEXT("two"));
	TestTrue(TEXT("Everybody has a body"),T.Until([&]{ return T.Host->NumBodies() == 4 && T.Host->IsIdle(); }));
	TestTrue(TEXT("Four actors for four entries"),T.Stage.Active() == 4 && T.Stage.Made == 6);
	for (const TCHAR* Entry : {TEXT("lives"),TEXT("gone"),TEXT("found"),TEXT("missing")}) TestEqual(Entry,T.State(Entry),FString(TEXT("live")));
	TestTrue(TEXT("Only the source of another version rests"),T.Problems.Num() == 1 && T.Problems[0] == TEXT("other provider_missing"));
	TestEqual(TEXT("Nothing was charged twice"),ESG::Int(*T.Do(TEXT(R"({"do":"director_load","bucket":"room"})")),TEXT("used")),int64(4));
	T.Do(TEXT(R"({"do":"director_restore","source":"other","previous":"one","session":"two","revision":1})"),TEXT("stale_session"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorHostGroup, "UnrealExtendedSQLGameplay.Director.HostGroup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorHostGroup::RunTest(const FString&)
{
	ESGDirectorTests::FTheatre T(*this);
	if (!T.DB.Open()) return false;
	T.Do(TEXT(R"({"do":[{"do":"director_set_capacity","bucket":"room","capacity":9},{"do":"director_start","source":"gate","session":"one","provider":"stage","version":1}]})"));
	T.Stage.bLate = true;
	T.Stage.Fails.Add(TEXT("archer"),1);
	T.Begin(TEXT("one"));
	int32 Fewest = 3, Most = 0;
	bool bPartial = false;
	T.Do(TEXT(R"({"do":"director_reserve_group","source":"gate","session":"one","revision":1,"group":"crew","members":[
		{"entry":"a","subject":"guard","sites":{"s1":{"safe":true}},"costs":{"room":1}},{"entry":"b","subject":"archer","sites":{"s2":{"safe":true}},"costs":{"room":1}},
		{"entry":"c","subject":"guard","sites":{"s3":{"safe":true}},"costs":{"room":1}}]})"));
	TestTrue(TEXT("The whole group stands"),T.Until([&]
	{
		const int32 Bodies = T.Host->NumBodies();
		bPartial |= Bodies == 1 || Bodies == 2;
		Fewest = FMath::Min(Fewest,Bodies);
		Most = FMath::Max(Most,Bodies);
		return Bodies == 3;
	}));
	TestTrue(TEXT("Never a part of it"),!bPartial && Fewest == 0 && Most == 3);
	TestTrue(TEXT("The first try was cleaned up"),T.Stage.Made == 5 && T.Stage.Removed == 2 && T.Stage.Active() == 3);
	TestTrue(TEXT("Every member heard about it"),T.Problems.Contains(TEXT("a not_created")) && T.Problems.Contains(TEXT("c not_created")));
	T.Do(TEXT(R"({"do":"director_start","source":"den","session":"one","provider":"stage","version":1})"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorHostGroupWaits, "UnrealExtendedSQLGameplay.Director.HostGroupWaits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorHostGroupWaits::RunTest(const FString&)
{
	ESGDirectorTests::FTheatre T(*this);
	if (!T.DB.Open()) return false;
	T.Do(TEXT(R"({"do":[{"do":"director_set_capacity","bucket":"room","capacity":9},{"do":"director_start","source":"gate","session":"one","provider":"stage","version":1}]})"));
	// The ground under one of them loads for a while, and somebody else stands where another one should.
	T.Stage.Loading.Add(TEXT("s2"),3);
	T.Stage.Blocked.Add(TEXT("s3"));
	T.Begin(TEXT("one"));
	T.Do(TEXT(R"({"do":"director_reserve_group","source":"gate","session":"one","revision":1,"group":"crew","members":[
		{"entry":"a","subject":"guard","sites":{"s1":{"safe":true}},"costs":{"room":1}},{"entry":"b","subject":"archer","sites":{"s2":{"safe":true}},"costs":{"room":1}},
		{"entry":"c","subject":"guard","sites":{"s3":{"safe":true}},"costs":{"room":1}}]})"));
	TestTrue(TEXT("They wait together and start together"),T.Until([&]{ return T.Host->NumBodies() == 3 && T.Host->IsIdle(); }));
	TestTrue(TEXT("Nobody was made in vain"),T.Stage.Made == 3 && T.Stage.Removed == 0 && T.Problems.IsEmpty());
	const auto* C = T.Host->BodyOf(TEXT("c"));
	TestTrue(TEXT("One has gone to another place"),C && T.Stage.Actors.FindRef(C->Binding).Place == TEXT("attic"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorLateProvider, "UnrealExtendedSQLGameplay.Director.HostLateProvider",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorLateProvider::RunTest(const FString&)
{
	ESGDirectorTests::FTheatre T(*this);
	if (!T.DB.Open()) return false;
	T.Do(TEXT(R"({"do":"rule_open","session":"first"})"));
	T.Do(TEXT(R"({"do":[{"do":"director_start","source":"gate","session":"one","provider":"stage","version":1},
		{"do":"director_reserve","source":"gate","session":"one","revision":1,"entry":"a","subject":"guard","sites":{"wall":{"safe":true}}}]})"));
	if (!T.DB.Reopen()) return false;
	FESGEncounterProvider::Unregister(TEXT("stage"),T.Stage.Handle);
	T.Do(TEXT(R"({"do":"rule_open","session":"second"})"));
	T.Begin(TEXT("two"));
	TestTrue(TEXT("Nobody serves it yet"),T.Until([&]{ return T.Problems.Num() == 1 && T.Host->IsIdle(); }) && T.Problems[0] == TEXT("gate provider_missing"));
	const ESGDirectorTests::FStage Late(1);
	TestTrue(TEXT("It comes back with its provider"),T.Until([&]{ return T.Host->NumBodies() == 1 && T.Host->IsIdle(); }));
	TestTrue(TEXT("Told once, made once"),T.Problems.Num() == 1 && Late.Made == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorNewDefinitions, "UnrealExtendedSQLGameplay.Director.HostNewDefinitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorNewDefinitions::RunTest(const FString&)
{
	ESGDirectorTests::FTheatre T(*this);
	if (!T.DB.Open()) return false;
	T.Do(TEXT(R"({"do":"rule_open","session":"one_a","host":"one","catalog":"spring"})"));
	T.Do(TEXT(R"({"do":[{"do":"director_start","source":"gate","session":"one","provider":"stage","version":1},
		{"do":"director_start","source":"wave","session":"one","lifetime":"transient","provider":"stage","version":1,"rewards":{"slain":[{"do":"rule_change","key":"gold","amount":5}]}}]})"));
	T.Begin(TEXT("one"));
	for (const TCHAR* Source : {TEXT("gate"),TEXT("wave")})
		T.Do(FString::Printf(TEXT(R"({"do":"director_reserve","source":"%s","session":"one","revision":1,"entry":"%s_a","subject":"guard","sites":{"%s":{"safe":true}}})"),Source,Source,Source));
	TestTrue(TEXT("Two bodies"),T.Until([&]{ return T.Host->NumBodies() == 2 && T.Host->IsIdle(); }));
	T.Do(TEXT(R"({"do":"rule_open","session":"one_b","host":"one","catalog":"summer"})"));
	TestTrue(TEXT("Quiet"),T.Rest());
	TestTrue(TEXT("The same two bodies"),T.Host->NumBodies() == 2 && T.Stage.Made == 2 && T.Stage.Active() == 2);
	bool bPaid = false;
	T.Host->Retire(TEXT("wave_a"),TEXT("slain"),TEXT("alice"),[&](const FESGResult& R) { bPaid = R.bAccepted; });
	TestTrue(TEXT("Its end still pays"),T.Until([&]{ return T.Stage.Active() == 1; }) && bPaid);
	TestEqual(TEXT("Five coins"),ESG::Int(*T.Do(TEXT(R"({"do":"rule_read","key":"gold"})")),TEXT("value")),int64(5));
	TestTrue(TEXT("Nothing to report"),T.Problems.IsEmpty());
	return true;
}
#endif
