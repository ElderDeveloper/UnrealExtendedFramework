// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGWorld.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"

namespace ESG::Tests::Routes
{
	using namespace ESG::World;

	// The private host's named stream. The reviewed rank has unit weights,
	// one slot per quest and one matching card per quest and map.
	struct FDraw
	{
		uint32 State = 2166136261u;

		explicit FDraw(int32 Seed)
		{
			for (const ANSICHAR* P = "challenge"; *P; ++P) State = (State ^ uint32(*P)) * 16777619u;
			State ^= uint32(Seed);
		}

		int32 Pick(int32 Size)
		{
			State += 0x6d2b79f5u;
			uint32 X = (State ^ (State >> 15)) * (State | 1u);
			X ^= X + (X ^ (X >> 7)) * (X | 61u);
			return int32((uint64(X ^ (X >> 14)) * uint64(Size)) >> 32);
		}
	};

	static bool Build(const FRow& Trial, int32 Seed, int32 Count, double Spacing, TArray<FString>& Out)
	{
		FDraw Draw(Seed);
		TArray<const FRow*> Standard, Last;
		for (const auto& Value : Arr(Trial,TEXT("routes")))
		{
			const auto* Route = AsRow(Value);
			if (!Route || !Id(Str(*Route,TEXT("quest"))) || !Id(Str(*Route,TEXT("card"))) ||
				!Id(Str(*Route,TEXT("tag")))) return false;
			(Bool(*Route,TEXT("boss")) ? Last : Standard).Add(Route);
		}
		const auto& Sites = Arr(Trial,TEXT("sites"));
		if (Standard.Num() < Count || Last.Num()!=1 || Sites.IsEmpty() || Sites.Num()>128) return false;
		for (const auto& Site : Sites)
			if (!AsRow(Site) || !Id(Str(*AsRow(Site),TEXT("tag"))) || Num(*AsRow(Site),TEXT("m"),-1)<0) return false;
		TArray<int32> Reserved;
		for (int32 Attempt = 0; Attempt <= 8; ++Attempt)
		{
			const bool bBoss = Attempt == 8;
			auto Pool = bBoss ? Last : Standard;
			TArray<int32> Taken;
			TArray<FString> Stops;
			if (bBoss) Taken = Reserved;
			while (!Pool.IsEmpty() && Stops.Num() < (bBoss ? 1 : Count))
			{
				const int32 Index = Draw.Pick(Pool.Num());
				const auto& Route = *Pool[Index];
				Pool.RemoveAt(Index);
				TArray<int32> Free;
				for (int32 Site = 0; Site < Sites.Num(); ++Site)
				{
					const auto& Marker = *AsRow(Sites[Site]);
					if (Taken.Contains(Site) || Str(Marker,TEXT("tag")) != Str(Route,TEXT("tag"))) continue;
					if (!bBoss && Taken.ContainsByPredicate([&](int32 Other)
						{ return FMath::Abs(Num(Marker,TEXT("m")) - Num(*AsRow(Sites[Other]),TEXT("m"))) < Spacing; })) continue;
					Free.Add(Site);
				}
				if (Free.IsEmpty()) continue;
				Draw.Pick(1); // Weight draw for the only fitting card.
				const int32 Choice = Free.Num() == 1 ? Free[0] : Free[Draw.Pick(Free.Num())];
				Taken.Add(Choice);
				Stops.Add(Str(Route,TEXT("quest")) / Str(Route,TEXT("card")) / LexToString(Choice));
			}
			if (bBoss) Out.Append(Stops);
			else if (Stops.Num() > Out.Num())
			{
				Reserved = MoveTemp(Taken);
				Out = MoveTemp(Stops);
				if (Out.Num() == Count) Attempt = 7;
			}
		}
		return !Out.IsEmpty();
	}

	static bool Replay(FAutomationTestBase& T, const FRow& Fixture, TArray<FString>& Plans)
	{
		const int64 Count = Int(Fixture,TEXT("count"));
		const double Gap = Num(Fixture,TEXT("spacing"));
		if (Count<1 || Count>16 || Gap<=0 || Int(Fixture,TEXT("version"))!=1 ||
			Arr(Fixture,TEXT("trials")).IsEmpty()) return false;
		for (const auto& Item : Arr(Fixture,TEXT("trials")))
		{
			const auto* Trial = AsRow(Item);
			if (!Trial || Arr(*Trial,TEXT("draws")).Num()!=64) return false;
			int32 Seed=0;
			for (const auto& Expected : Arr(*Trial,TEXT("draws")))
			{
				const auto* Case = AsRow(Expected);
				TArray<FString> Draw;
				++Seed;
				if (!Case || Int(*Case,TEXT("seed"))!=Seed || !Build(*Trial,Seed,int32(Count),Gap,Draw) ||
					Draw.Num()!=Arr(*Case,TEXT("stops")).Num()) return false;
				if (!T.TestEqual(TEXT("Number of main stops and final stop"),int64(Draw.Num()),
					Bool(*Trial,TEXT("sparse")) ? int64(2) : Count+1)) return false;
				for (int32 I=0; I<Draw.Num(); ++I)
					if (!T.TestTrue(TEXT("Exact seeded quest, card and marker"),
						Draw[I].Equals(Arr(*Case,TEXT("stops"))[I]->AsString(),ESearchCase::CaseSensitive))) return false;
				Plans.Add(FString::Join(Draw,TEXT(",")));
			}
		}
		return !Plans.IsEmpty();
	}

	static bool Travel(FAutomationTestBase& T, const FRow& Projection)
	{
		// Two independent databases. The same viewer and run name have different
		// meanings locally and in the host replica. Never merge the two trackers.
		FSQLFixture Host(T), Home(T);
		if (!Home.Open() || !Host.Open()) return false;
		const auto* Publish = TEXT(R"({"do":"quest_publish","travel":1,"revision":0,"after":0})");
		Home.Send(TEXT("local"),TEXT(R"({"do":[
			{"do":"quest_start","run":"board","quest_id":"personal","steps":[{"quest_step_id":"local","event":"back","poi":"porch"}]},
			{"do":"quest_track","run":"board"}]})"),0,TEXT(""),TEXT("bob"));
		Home.Send(TEXT("initial"),Publish,0,TEXT(""),TEXT("bob"));
		TMap<FString,TArray<FValue>> Cases;
		if (Arr(Projection,TEXT("visible")).Num()!=2 || Arr(Projection,TEXT("quiet")).IsEmpty()) return false;
		for (const auto* Kind : {TEXT("visible"),TEXT("quiet")})
			for (const auto& Item : Arr(Projection,Kind))
			{
				const auto* Sample=AsRow(Item);
				if (!Sample || !Obj(*Sample,TEXT("step")) || !Id(Str(*Sample,TEXT("quest_id")))) return false;
				Cases.FindOrAdd(Str(*Sample,TEXT("quest_id"))).Add(Sample->TryGetField(TEXT("step")));
			}
		int32 Index=0;
		for (const auto& Pair : Cases)
		{
			const FString Key=Index ? TEXT("run_")+LexToString(Index) : FString(TEXT("board"));
			++Index;
			auto Begin=Parse(TEXT(R"({"do":"quest_start","members":["bob"],"share":true})"));
			Begin->SetStringField(TEXT("run"),Key);
			Begin->SetStringField(TEXT("quest_id"),Pair.Key);
			Begin->SetArrayField(TEXT("steps"),Pair.Value);
			if (!Host.Send(*(TEXT("start_")+Key),*Json(*Begin)).bAccepted) return false;
			const FString Track=FString::Printf(TEXT(R"({"do":"quest_track","run":"%s","shared":true})"),*Key);
			Host.Send(*(TEXT("track_")+Key),*Track);
		}
		const auto First=Parse(Host.Send(TEXT("first"),Publish,0,TEXT(""),TEXT("bob")).Output);
		auto& Markers=Ensure(*First,TEXT("markers"));
		if (!T.TestTrue(TEXT("One shared destination, no local markers"),
			Markers.Values.Num()==1 && Int(Ensure(Markers,Str(Projection,TEXT("point"))),TEXT("count"))==2 &&
			Arr(*First,TEXT("tracker")).Num()==Cases.Num() && !First->HasField(TEXT("feedback")))) return false;
		for (const auto& Item : Arr(Projection,TEXT("quiet")))
			T.TestFalse(TEXT("Quiet objective stayed hidden"),Json(*First).Contains(Str(*Obj(*AsRow(Item),TEXT("step")),TEXT("quest_step_id"))));
		if (!Host.Reopen() || !Home.Reopen()) return false;
		const auto Again=Parse(Host.Send(TEXT("again"),TEXT(R"({"do":"quest_publish","revision":1,"travel":2,"after":0})"),0,TEXT(""),TEXT("bob")).Output);
		T.TestTrue(TEXT("Host republished a silent baseline"),!Again->HasField(TEXT("feedback")) &&
			Json(Ensure(*Again,TEXT("markers")))==Json(Markers));
		const auto* Read=TEXT(R"({"do":"quest_tracker","travel":1,"after":0})");
		Host.Send(TEXT("late"),Read,0,TEXT("stale_guidance"),TEXT("bob"));
		const auto Returned=Parse(Home.Send(TEXT("back"),Read,0,TEXT(""),TEXT("bob")).Output);
		return T.TestTrue(TEXT("Return restores a single personal marker"),Ensure(*Returned,TEXT("markers")).HasField(TEXT("porch")) &&
			Ensure(*Returned,TEXT("journal")).Values.Num()==1 && !Returned->HasField(TEXT("feedback")));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestRiftRecovery, "UnrealExtendedSQLGameplay.Quests.RiftRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestRiftRecovery::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	FString File, Subject=TEXT("trial");
	TArray<FString> Plans;
	if (FParse::Value(FCommandLine::Get(),TEXT("ESGQuestRouteFixture="),File))
	{
		FString Data;
		TSharedPtr<FJsonObject> Fixture;
		if (!FFileHelper::LoadFileToString(Data,*File) || !Decode(Data,Fixture) || !Obj(*Fixture,TEXT("travel")) ||
			!Tests::Routes::Replay(*this,*Fixture,Plans) || !Tests::Routes::Travel(*this,*Obj(*Fixture,TEXT("travel"))))
		{
			AddError(TEXT("Invalid or incompatible private quest route fixture"));
			return false;
		}
		Subject=Plans[0].Left(Plans[0].Find(TEXT("/")));
		if (!Id(Subject)) return false;
	}
	else AddInfo(TEXT("Using built-in run. Supply -ESGQuestRouteFixture for private draw and tracker comparison."));

	DB.Send(TEXT("bad_terms"),TEXT(R"({"do":"quest_start","run":"bad","quest_id":"bad","steps":[{
		"quest_step_id":"x","event":"won","eligible_key":"standing","rewards":[{"reward_id":"offer",
		"allocation":"eligible","actions":[{"do":"rule_change","key":"offers","amount":1}]}]}]})"),0,TEXT("invalid_audience"));
	const bool Scenario=IsFeatureLoaded(TEXT("scenarios"));
	if (Scenario)
	{
		DB.Send(TEXT("host"),TEXT(R"({"do":[
			{"do":"scenario_create","run":"expedition","seats":2,"seed":1},
			{"do":"scenario_join","run":"expedition","participant":"lead","roster":1}]})"));
		DB.Send(TEXT("mate"),TEXT(R"({"do":[
			{"do":"scenario_join","run":"expedition","participant":"mate","roster":2},
			{"do":"scenario_ready","run":"expedition","participant":"mate","roster":3}]})"),0,TEXT(""),TEXT("bob"));
		DB.Send(TEXT("depart"),TEXT(R"({"do":[
			{"do":"scenario_ready","run":"expedition","participant":"lead","roster":3},
			{"do":"scenario_start","run":"expedition","roster":3}]})"));
		DB.Send(TEXT("fall"),TEXT(R"({"do":"scenario_member","run":"expedition","participant":"mate","action":"fall","life":1})"),0,TEXT(""),TEXT("bob"));
	}

	const auto Start=Parse(TEXT(R"({"do":"quest_start","run":"expedition","quest_id":"expedition_credit",
		"members":["bob"],"share":true,"steps":[{"quest_step_id":"visit","event":"rift_quest_completed",
			"duration":10,"if_missed":"restart","run_key":"expedition","attempt_key":"attempt",
			"participants_key":"participant_ids","eligible_key":"standing_ids",
			"rewards":[{"reward_id":"stamp","allocation":"participants","actions":[{"do":"rule_change","key":"stamps","amount":1}]},
				{"reward_id":"offer","allocation":"eligible","actions":[{"do":"rule_change","key":"offers","amount":1}]}]}]})"));
	Arr(*Start,TEXT("steps"))[0]->AsObject()->SetStringField(TEXT("subject"),Subject);
	DB.Send(TEXT("start"),*Json(*Start));
	if (!DB.Reopen()) return false;
	if (!File.IsEmpty())
	{
		FString Data;
		TSharedPtr<FJsonObject> Reloaded;
		TArray<FString> Rebuilt;
		if (!FFileHelper::LoadFileToString(Data,*File) || !Decode(Data,Reloaded) ||
			!Tests::Routes::Replay(*this,*Reloaded,Rebuilt) || Rebuilt!=Plans)
		{
			AddError(TEXT("Private plan changed after restart"));
			return false;
		}
		AddInfo(FString::Printf(TEXT("QuestRouteFixture draws=%d quests=%lld cards=%lld board=2 quiet=%d scenarios=%d"),
			Plans.Num(),Int(*Reloaded,TEXT("quests")),Int(*Reloaded,TEXT("cards")),
			Arr(*Obj(*Reloaded,TEXT("travel")),TEXT("quiet")).Num(),int32(Scenario)));
	}
	const auto Evidence=Parse(TEXT(R"({"do":"rule_emit","event":"rift_quest_completed","expedition":"expedition",
		"attempt":2,"participant_ids":["alice","bob"],"standing_ids":["alice"]})"));
	Evidence->SetStringField(TEXT("subject"),Subject);
	auto Bad=[&](const TCHAR* Key,const TCHAR* Patch)
	{
		auto Copy=Clone(*Evidence);
		const auto Fields=Parse(Patch);
		for (const auto& Field : Fields->Values) Copy->SetField(Field.Key,Field.Value);
		DB.Send(Key,*Json(*Copy),11);
	};
	Bad(TEXT("stale"),TEXT(R"({"attempt":1})"));
	Bad(TEXT("wrong_run"),TEXT(R"({"expedition":"another"})"));
	Bad(TEXT("uninvited"),TEXT(R"({"standing_ids":["other"]})"));
	Bad(TEXT("duplicate"),TEXT(R"({"participant_ids":["alice","alice"]})"));
	Bad(TEXT("empty"),TEXT(R"({"participant_ids":[],"standing_ids":[]})"));
	Bad(TEXT("invalid"),TEXT(R"({"standing_ids":"alice"})"));
	const TCHAR* Advance=TEXT(R"({"do":"quest_advance","run":"expedition"})");
	const auto Earlier=Parse(DB.Send(TEXT("before"),Advance,11).Output);
	TestEqual(TEXT("Invalid lists, stale attempt and foreign run cannot satisfy credit"),Str(*Earlier,TEXT("status")),FString(TEXT("active")));
	TestEqual(TEXT("Reloaded attempt after elapsed deadline"),Int(Ensure(Ensure(*Earlier,TEXT("steps")),TEXT("visit")),TEXT("attempt")),int64(2));
	DB.Send(TEXT("finished"),*Json(*Evidence),11);
	if (Scenario)
		DB.Send(TEXT("stand"),TEXT(R"({"do":"scenario_member","run":"expedition","participant":"mate","action":"revive","life":1})"),11,TEXT(""),TEXT("bob"));
	if (!DB.Reopen()) return false;
	TestEqual(TEXT("Delayed event closed once"),Str(*Parse(DB.Send(TEXT("after"),Advance,11).Output),TEXT("status")),FString(TEXT("done")));
	const TCHAR* Stamp=TEXT(R"({"do":"quest_claim","run":"expedition","reward_id":"stamp"})");
	const TCHAR* Offer=TEXT(R"({"do":"quest_claim","run":"expedition","reward_id":"offer"})");
	DB.Send(TEXT("spectator"),Stamp,11,TEXT(""),TEXT("bob"));
	DB.Send(TEXT("no_offer"),Offer,11,TEXT("claim_unavailable"),TEXT("bob"));
	DB.Send(TEXT("uninvited_claim"),Stamp,11,TEXT("claim_unavailable"),TEXT("other"));
	DB.Send(TEXT("standing"),Offer,11);
	const auto* Close=Scenario ? TEXT(R"({"do":"scenario_settle","run":"expedition","success":true,
		"actions":[{"do":"quest_claim","run":"expedition","reward_id":"stamp"}]})") : Stamp;
	DB.Send(TEXT("close"),Close,11);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Repeated settlement returns its receipt"),DB.Send(TEXT("close"),Close,11).bReplay);
	DB.Send(TEXT("double"),Stamp,11,TEXT("claim_unavailable"));
	const auto* Read=TEXT(R"({"do":"rule_read","key":"stamps"})");
	for (const auto* Person : {TEXT("alice"),TEXT("bob")})
		TestEqual(TEXT("One participation credit"),Int(*Parse(DB.Send(TEXT("total"),Read,11,TEXT(""),Person).Output),TEXT("value")),int64(1));
	const auto* Offers=TEXT(R"({"do":"rule_read","key":"offers"})");
	TestEqual(TEXT("No temporary spectator offer"),Int(*Parse(DB.Send(TEXT("offers"),Offers,11,TEXT(""),TEXT("bob")).Output),TEXT("value")),int64(0));
	TestEqual(TEXT("One temporary offer"),Int(*Parse(DB.Send(TEXT("offers"),Offers,11).Output),TEXT("value")),int64(1));
	return true;
}
#endif
