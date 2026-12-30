// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetAudit.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetAuditTest, "ExtendedFoundation.Assets.Audit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetAuditTest::RunTest(const FString&)
{
	using namespace EFAssetAudit;
	const FName Map(TEXT("/Game/Map")), Class(TEXT("/Game/BP_Chest")), Icon(TEXT("/Game/Icon"));
	const FName Label(TEXT("/Game/Label")), Mesh(TEXT("/Game/Mesh")), Sound(TEXT("/Game/Sound")), Other(TEXT("/Game/Other"));
	FSources Sources;
	Sources.Add(Map, TEXT("Explicit"));
	Sources.Add(Icon, TEXT("SQL"));
	Sources.Add(Label, TEXT("Asset Manager AlwaysCook"));
	FOptions Options;
	int32 Calls = 0;
	auto Expand = [&](FName Name, TArray<FLink>& Links)
	{
		++Calls;
		if (Name == Map) Links.Add(FLink{Mesh, TEXT("Hard")});
		if (Name == Mesh) Links.Add(FLink{Sound, TEXT("Soft")});
		if (Name == Sound) Links.Add(FLink{Map, TEXT("Hard")});
		if (Name == Label) Links.Add(FLink{Class, TEXT("Manage")});
		return true;
	};

	const auto Report = Traverse(Options, Sources, {Class, Icon, Other, Sound}, Expand);
	if (!TestEqual(TEXT("Four explicit candidates"), Report.Rows.Num(), 4)) return false;
	TestTrue(TEXT("Cycle ends after one expansion per package"), Calls == 6 && Report.Visited == 6);
	TestTrue(TEXT("Management evidence"), Report.Rows[0].Source == TEXT("Asset Manager AlwaysCook") &&
		Report.Rows[0].Chain.Contains(TEXT("[Manage]")));
	TestEqual(TEXT("SQL-only icon remains referenced"), Report.Rows[1].Source, FString(TEXT("SQL")));
	TestEqual(TEXT("Negative result limited to scanned roots"), Report.Rows[2].Status, FString(TEXT("Not reached from scanned roots")));
	TestEqual(TEXT("Forward path with relation types"), Report.Rows[3].Chain,
		FString(TEXT("/Game/Map -> [Hard] /Game/Mesh -> [Soft] /Game/Sound")));

	Options.Gaps = TEXT("DLC not mounted");
	auto Partial = Traverse(Options, Sources, {Icon, Other}, Expand);
	if (Partial.Rows.Num() != 2) return false;
	TestTrue(TEXT("Missing DLC preserves positive evidence only"), Partial.Rows[0].Status == TEXT("Referenced") &&
		Partial.Rows[1].Status == TEXT("Coverage incomplete"));
	Options.Gaps.Reset();
	Options.MaxDepth = 1;
	Partial = Traverse(Options, Sources, {Sound}, Expand);
	TestTrue(TEXT("Truncated traversal cannot imply absence"), !Partial.Gaps.IsEmpty() && Partial.Rows.Num() == 1 &&
		Partial.Rows[0].Status == TEXT("Coverage incomplete"));
	Options.MaxPackages = 1;
	Partial = Traverse(Options, Sources, {}, Expand);
	TestTrue(TEXT("Bound applies to roots too"), Partial.Visited == 1 && !Partial.Gaps.IsEmpty());
	Options = {};
	const auto Missing = Traverse(Options, Sources, {Other}, [](FName, TArray<FLink>&) { return false; });
	TestTrue(TEXT("Unavailable metadata is visible"), !Missing.Gaps.IsEmpty() &&
		Missing.Rows.Num() == 1 && Missing.Rows[0].Status == TEXT("Coverage incomplete"));
	return true;
}
#endif
