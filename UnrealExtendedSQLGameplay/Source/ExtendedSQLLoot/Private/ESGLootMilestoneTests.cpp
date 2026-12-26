// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootRetiredReceiptTest, "UnrealExtendedSQLGameplay.Loot.RetiredReceipt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootRetiredReceiptTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	FESQLWorldPlan World;
	World.ProfileId = DB.Profile.Id;
	auto& Release = World.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = DB.Profile.InitialSchema;
	FESQLUpgradeReport Report;
	if (!TestTrue(TEXT("Prepare managed loot world"), FESQLWorld::Prepare(World,{},DB.Profile.Path,Report).IsSuccess())) return false;
	DB.Profile.InitialSchema.Reset();
	DB.Profile.OpenMode = EESQLOpenMode::OpenExisting;
	DB.Profile.bManagedWorld = true;
	if (!DB.Open()) return false;
	const auto Open = DB.Send(TEXT("open"),TEXT(R"({"do":"loot_roll","roll":"unique","choose":1,"seed":1,"entries":[
		{"id":"egg","chance":1,"most_times":1,"actions":[{"do":"rule_change","key":"eggs","amount":1}]}]})"));
	const FGuid Request = FGuid::NewGuid();
	FESGRequest R;
	R.Issuer = TEXT("alice");
	R.Scope = TEXT("test_world");
	R.Request = TEXT("guest_") + LexToString(DB.Db->GetWorldEpoch()) + TEXT("_") + Request.ToString(EGuidFormats::Digits);
	R.ExpectedRevision = Open.Revision;
	R.Input = TEXT(R"({"verb":"claim","target":"unique","selection":0,"version":1})");
	R.Resolve = [](const FJsonObject&,const FJsonObject&) -> TSharedPtr<FJsonObject>
	{
		return Parse(TEXT(R"({"do":"loot_choose","roll":"unique","revision":1,"picked":["option_1"]})"));
	};
	const auto Claim = DB.Run(R);
	if (!TestTrue(TEXT("Atomic payment ") + Claim.Reason, Claim.bAccepted)) return false;
	DB.Send(TEXT("compact"), TEXT(R"({"do":"loot_compact","roll":"unique","revision":2})"));
	auto Retired = MakeShared<bool>(false);
	PruneGuestReceipt(DB.Db.ToSharedRef(),R.Scope,R.Issuer,Request,[Retired](FESQLResult Result){ *Retired = Result.IsSuccess(); });
	DB.Drain();
	if (!TestTrue(TEXT("Prune request details"), *Retired) || !DB.Reopen()) return false;
	const auto Replayed = DB.Run(R);
	TestTrue(TEXT("Outcome survives without contents"), Replayed.bAccepted && Replayed.bReplay && Replayed.Output.IsEmpty());
	const auto Details = Parse(DB.Send(TEXT("recover"),TEXT(R"({"do":"loot_receipt","roll":"unique"})")).Output);
	TestTrue(TEXT("Stable evidence after pruning"), Bool(*Details,TEXT("value")) && Arr(*Details,TEXT("picked")).Num()==1 &&
		Arr(*Details,TEXT("outcomes")).Num()==1 && !Json(*Details).Contains(TEXT("actions")));
	DB.Send(TEXT("new_key"),TEXT(R"({"do":"loot_choose","roll":"unique","revision":2,"picked":["option_1"]})"),0,TEXT("stale_offer"));
	const auto Counter = Parse(DB.Send(TEXT("counter"),TEXT(R"({"do":"loot_times","group":"egg"})")).Output);
	TestTrue(TEXT("No second conversion"),Int(*Counter,TEXT("issued"))==1 && Int(*Counter,TEXT("reserved"))==0);
	TestEqual(TEXT("One payout"),Int(*Parse(DB.Send(TEXT("count"),TEXT(R"({"do":"rule_read","key":"eggs"})")).Output),TEXT("value")),int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootIndependentWeightsTest, "UnrealExtendedSQLGameplay.Loot.IndependentWeights",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootIndependentWeightsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	// Exact reference for the version-two stream, independently of the resolver's pool implementation.
	constexpr int32 Pages = 25, Size = 4000;
	constexpr double Tolerance = .004;
	const auto Query = Parse(TEXT(R"({"do":"loot_forecast","roll":"vault","stream_version":2,"seed":93,"entry":"a",
		"trials":4000,"picks":1,"entries":[
			{"id":"b","weight":1,"actions":[{"do":"rule_change","key":"b","amount":1}]},
			{"id":"a","weight":9,"count":3,"value":4,"actions":[{"do":"rule_change","key":"a","amount":1}]}]})"));
	int64 Overall = 0;
	for (int32 Page=0; Page<Pages; ++Page)
	{
		Query->SetNumberField(TEXT("offset"),Page*Size);
		const FString Request = FString::Printf(TEXT("forecast_%d"),Page);
		const auto Result = DB.Send(*Request,*Json(*Query));
		if (!Result.bAccepted) return false;
		const auto Actual = Parse(Result.Output);
		int64 Hits = 0;
		for (int32 I=Page*Size; I<(Page+1)*Size; ++I)
		{
			const FString Stream = TEXT("loot_forecast_v2|vault|alice|93|") + LexToString(I);
			uint32 Hash = 2166136261u;
			for (const TCHAR Character : Stream) Hash = (Hash ^ uint32(Character)) * 16777619u;
			Hash = (Hash ^ (Hash>>16))*0x7feb352du;
			Hash = (Hash ^ (Hash>>15))*0x846ca68bu;
			Hash ^= Hash>>16;
			const uint32 Seed = Hash ? Hash-1u : 0u;
			const uint32 Bits = (Seed * 196314165u + 907633515u) >> 9;
			Hits += (10u*Bits < 9u*(1u<<23));
		}
		TestEqual(TEXT("Independent 9:1 decisions"),Int(*Actual,TEXT("hits")),Hits);
		TestTrue(TEXT("Quantity and value agree"),FMath::Abs(Num(*Actual,TEXT("mean"))-3.*Hits/Size)<1.e-6 &&
			FMath::Abs(Num(*Actual,TEXT("mean_value"))-12.*Hits/Size)<1.e-6);
		Overall += Hits;
		if (Page==12 && !DB.Reopen()) return false;
	}
	AddInfo(FString::Printf(TEXT("Independent version 2 forecast %lld/100000, expected .9 +/- .004"),Overall));
	TestTrue(TEXT("Hit rate within predeclared tolerance"),FMath::Abs(double(Overall)/(Pages*Size)-.9)<Tolerance);
	Query->SetNumberField(TEXT("picks"),2);
	Query->SetNumberField(TEXT("trials"),32);
	TestEqual(TEXT("No replacement on second pick"), Int(*Parse(DB.Send(TEXT("both"),*Json(*Query)).Output),TEXT("hits")),int64(32));
	const auto Original = Parse(DB.Send(TEXT("unused"),TEXT(R"({"do":"loot_times","group":"a"})")).Output);
	TestTrue(TEXT("No forecast leakage"),Int(*Original,TEXT("issued"))==0 && Int(*Original,TEXT("reserved"))==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootBoostedParityTest, "UnrealExtendedSQLGameplay.Loot.BoostedParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootBoostedParityTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	auto A = Parse(TEXT(R"({"do":"loot_roll","roll":"sample","seed":1,"party":4,"fortune":100,"entries":[
		{"id":"a","chance":0.03,"help_step":0.001,"party_step":0.5,"actions":[{"do":"rule_change","key":"wins","amount":1}]},
		{"id":"b","chance":0.12,"party_step":0.5,"actions":[{"do":"rule_change","key":"other","amount":1}]}]})"));
	for (int32 I=0; I<12; ++I)
	{
		const FString Roll = FString::Printf(TEXT("roll_%d"),I);
		A->SetStringField(TEXT("roll"),Roll);
		if (I==11) A->SetNumberField(TEXT("seed"),42);
		const auto Outcome = Parse(DB.Send(*Roll,*Json(*A)).Output);
		TestEqual(TEXT("Two independent draws"),Int(*Outcome,TEXT("draws")),int64(2));
		TestEqual(TEXT("Final state"),Int(*Outcome,TEXT("stream")),int64(I==11 ? 905216364 : 1372837771));
		if (I==9 && !DB.Reopen()) return false;
		if (I==10)
		{
			TestEqual(TEXT("Second entry only"), Arr(*Outcome,TEXT("options")).Num(),1);
			TestEqual(TEXT("Eleven consecutive losses"),Int(*Parse(DB.Send(TEXT("losses"),TEXT(R"({"do":"loot_times","group":"a"})")).Output),TEXT("misses")),int64(11));
		}
	}
	const auto Stats = Parse(DB.Send(TEXT("counter"),TEXT(R"({"do":"loot_times","group":"a"})")).Output);
	TestTrue(TEXT("Hit resets assistance"),Int(*Stats,TEXT("issued"))==1 && Int(*Stats,TEXT("misses"))==0);
	for (const int32 Misses : {10,370})
	{
		FESGContext C;
		C.Issuer=TEXT("alice");
		auto& Counter = Ensure(Ensure(C.State(TEXT("loot")),TEXT("counters")),TEXT("alice/a"));
		Counter.SetNumberField(TEXT("misses"),Misses);
		A->SetNumberField(TEXT("seed"), Misses==10 ? 42 : 1);
		if (!TestTrue(TEXT("Boosted draw"),C.Run(TEXT("loot_roll"),*A))) return false;
		TestTrue(TEXT("Boosted certainty still draws"),Int(*C.Output,TEXT("draws"))==2 && Arr(*C.Output,TEXT("options")).Num()==2 &&
			Int(*C.Output,TEXT("stream"))==(Misses==10 ? 905216364 : 1372837771) && Int(Counter,TEXT("misses"))==0);
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootBoundSamplesTest, "UnrealExtendedSQLGameplay.Loot.BoundSamples",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootBoundSamplesTest::RunTest(const FString&)
{
	using namespace ESG;
	auto Samples = Parse(TEXT(R"({"rank":{"caller":"loot","issuer":"alice","value":5},
		"score":{"caller":"quests","issuer":"alice","value":7},"pass":{"caller":"dialogue","issuer":"alice","value":1}})"));
	FESGContext C;
	C.Issuer = TEXT("alice");
	C.SqlAnswers = &*Samples;
	const auto Eligible = Parse(TEXT(R"({"roll":"reward","seed":1,"entries":[{"id":"badge","chance":1,
		"only_when":{"ask":"rule_scalar","key":"rank","at_least":5},"actions":[{"do":"rule_change","key":"medals","amount":1}]}]})"));
	if (!TestTrue(TEXT("Sampled eligibility and claim"),C.Run(TEXT("loot_roll"),*Eligible))) return false;
	TestEqual(TEXT("One eligible prize"), Arr(*C.Output,TEXT("options")).Num(),1);
	if (IsFeatureLoaded(TEXT("quests")))
	{
		const auto Start = Parse(TEXT(R"({"run":"order","quest_id":"order","steps":[
			{"quest_step_id":"score","measure":{"ask":"rule_scalar","key":"score"},"target":10}]})"));
		if (!TestTrue(TEXT("Live sampled meter"),C.Run(TEXT("quest_start"),*Start))) return false;
		const auto Read = Parse(TEXT(R"({"run":"order","quest_step_id":"score"})"));
		if (!TestTrue(TEXT("Read sample"),C.Run(TEXT("quest_wait"),*Read))) return false;
		TestEqual(TEXT("Projected quest amount"),Int(*C.Output,TEXT("value")),int64(7));
	}
	if (IsFeatureLoaded(TEXT("dialogue")))
	{
		const auto Start = Parse(TEXT(R"({"session":"gate","membership":"m","nodes":{
			"start":{"type":"start","next":"check"},"check":{"type":"step","when":{"ask":"rule_scalar","key":"pass","is":1},
			"next":"ok","refused":"no"},"ok":{"type":"end","outcome":"allowed"},"no":{"type":"end"}}})"));
		if (!TestTrue(TEXT("Sampled gate"),C.Run(TEXT("dialogue_start"),*Start))) return false;
		TestEqual(TEXT("Correct caller"),Str(*C.Output,TEXT("outcome")),FString(TEXT("allowed")));
	}
	Ensure(*Samples,TEXT("rank")).SetStringField(TEXT("caller"),TEXT("rules"));
	Eligible->SetStringField(TEXT("roll"),TEXT("wrong"));
	TestFalse(TEXT("Misbound answer is unavailable"),C.Run(TEXT("loot_roll"),*Eligible));
	TestEqual(TEXT("No cross-feature access"),C.Error,FString(TEXT("eligibility_unknown")));
	return true;
}
#endif
