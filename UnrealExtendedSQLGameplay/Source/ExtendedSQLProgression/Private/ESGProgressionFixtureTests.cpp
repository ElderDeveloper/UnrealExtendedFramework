// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorld.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionFixtureTest, "UnrealExtendedSQLGameplay.Progression.ImportedRoutes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGProgressionFixtureTest::RunTest(const FString&)
{
	using namespace ESG;
	FString Path;
	if (!FParse::Value(FCommandLine::Get(), TEXT("ESGProgressionFixture="), Path))
	{
		AddInfo(TEXT("Skipped external catalog comparison. Supply -ESGProgressionFixture=<file> to run it."));
		return true;
	}
	FString Body;
	TSharedPtr<FJsonObject> Fixture;
	if (!TestTrue(TEXT("Load normalized host fixture"), FFileHelper::LoadFileToString(Body, *Path) && Decode(Body, Fixture))) return false;
	const auto* Nodes = Obj(*Fixture, TEXT("nodes"));
	const FString Root = Str(*Fixture, TEXT("grant"));
	if (!TestTrue(TEXT("Complete catalog and initial grant"), Nodes && Obj(*Nodes, Root) && !Arr(*Fixture, TEXT("cases")).IsEmpty())) return false;
	int32 Compared = 0;
	int32 Longest = 0;
	for (const auto& V : Arr(*Fixture, TEXT("cases")))
	{
		const auto* Case = World::AsRow(V);
		const auto* Answers = Case ? Obj(*Case, TEXT("answers")) : nullptr;
		if (!TestTrue(TEXT("Every other first rank"), Answers && Answers->Values.Num() == Nodes->Values.Num() - 1)) return false;
		FESGContext C;
		C.Scope = TEXT("survey");
		C.Issuer = TEXT("player");
		C.Request = TEXT("fixture");
		FJsonObject Open;
		Open.SetStringField(TEXT("track"), TEXT("survey"));
		Open.SetField(TEXT("nodes"), Fixture->Values[TEXT("nodes")]);
		auto& Offsets = Ensure(Open, TEXT("paid_before"));
		for (const auto& Pair : Nodes->Values)
		{
			const auto* Def = World::AsRow(Pair.Value);
			if (!Def) return false;
			Offsets.SetNumberField(Str(*Def, TEXT("category")), Int(*Case, TEXT("offset")));
		}
		if (!TestTrue(TEXT("Open track"), C.Run(TEXT("progression_open"), Open))) return false;
		auto Grant = Parse(TEXT(R"({"track":"survey","revision":0,"source":"initial"})"));
		Grant->SetStringField(TEXT("node"), Root);
		if (!TestTrue(TEXT("Seed granted root"), C.Run(TEXT("progression_grant"), *Grant))) return false;
		int64 Total = 0;
		for (const auto& Pair : Answers->Values)
		{
			FJsonObject Q;
			Q.SetStringField(TEXT("track"), TEXT("survey"));
			Q.SetStringField(TEXT("node"), Pair.Key);
			const auto* Expected = World::AsRow(Pair.Value);
			if (!Expected || !C.Run(TEXT("progression_quote"), Q))
			{
				AddError(TEXT("Route unavailable for ") + Pair.Key + TEXT(" ") + C.Error);
				return false;
			}
			const int64 Cost = Int(*C.Output, TEXT("total"), -1);
			const auto& Route = Arr(*C.Output, TEXT("path"));
			const auto& Reference = Arr(*Expected, TEXT("path"));
			if (!TestEqual(Pair.Key + TEXT(" gold"), Cost, Int(*Expected, TEXT("cost"), -2)) ||
				!TestEqual(Pair.Key + TEXT(" length"), Route.Num(), Reference.Num())) return false;
			for (int32 I = 0; I < Route.Num(); ++I)
				if (!TestEqual(Pair.Key + TEXT(" ordered path"), Route[I]->AsString(), Reference[I]->AsString())) return false;
			Total += Cost;
			Longest = FMath::Max(Longest, Route.Num());
			++Compared;
		}
		AddInfo(FString::Printf(TEXT("Prior paid %lld, first-rank sum %lld"), Int(*Case, TEXT("offset")), Total));
		if (!TestEqual(TEXT("Cost sum"), Total, Int(*Case, TEXT("total")))) return false;
	}
	AddInfo(FString::Printf(TEXT("Compared %d routes through %d nodes, longest %d steps"), Compared, Nodes->Values.Num(), Longest));
	return true;
}
#endif
