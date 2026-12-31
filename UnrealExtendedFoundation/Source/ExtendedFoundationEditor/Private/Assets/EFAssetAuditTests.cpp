// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetAudit.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "EFAssetPackageModel.h"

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
	Options = {};
	Options.ExpectedSources.Add(TEXT("SQL"));
	auto Diamond = [&](FName Name, TArray<FLink>& Links)
	{
		if (Name == Map)
		{
			Links.Add(FLink{ Mesh, TEXT("Hard") });
			Links.Add(FLink{ Mesh, TEXT("Hard") });
			Links.Add(FLink{ Class, TEXT("Soft") });
		}
		if (Name == Class || Name == Mesh || Name == Icon) Links.Add(FLink{ Sound, TEXT("Hard") });
		if (Name == Sound) Links.Add(FLink{ Map, TEXT("Soft") });
		return true;
	};
	auto Shared = Traverse(Options, Sources, {}, Diamond);
	TestTrue(TEXT("Missing expected provider"), Shared.Gaps.Contains(TEXT("Missing source: SQL")));
	Sources.Active.Add(TEXT("SQL"));
	Shared = Traverse(Options, Sources, {}, Diamond);
	TestTrue(TEXT("All independent incoming links survive BFS"), Shared.Incoming.Num(Sound) == 3 &&
		Shared.Edges.Num() == 6 && Shared.Gaps.IsEmpty());
	Options.MaxEdges = 1;
	Shared = Traverse(Options, Sources, {}, Diamond);
	TestTrue(TEXT("Edge cap reported"), Shared.Edges.Num() == 1 && Shared.Gaps.Contains(TEXT("Edge limit reached.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetReportTest, "ExtendedFoundation.Assets.Report",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetReportTest::RunTest(const FString&)
{
	using namespace EFAssetAudit;
	FObject Data;
	const FString Doc = TEXT(R"JSON({
		"schema":"Extended.AssetReport.1","coverage":{"gaps":[]},"comparison":{},"context":{"sameBuild":true},
		"packages":[{"package":"/Game/A"},{"package":"/Game/B"},{"package":"/Game/Icon","bytes":67108864}],
		"roots":[{"package":"/Game/A"},{"package":"/Game/B"}],
		"edges":[{"from":"/Game/A","to":"/Game/Icon","kind":"Soft"},{"from":"/Game/B","to":"/Game/Icon","kind":"Hard"}],
		"usage":[{"context":{"sessionId":"PIE-1","timebase":"trace_seconds"},
			"load_requests":[{"id":"12","start_seconds":1.0,"duration_ms":30,"packages":[0]}],
			"package_loads":[{"request_id":"12","match":"matched","package":"/Game/Icon"}]}],"findings":[]
	})JSON");
	if (!TestTrue(TEXT("Read without PerfSentinel or Python"), ParseReport(Doc, Data))) return false;
	FReportJob Cancelled;
	Cancelled.Result = Data;
	Cancelled.Document = Doc;
	Cancelled.Cancel();
	FString Reason;
	TestTrue(TEXT("Cancelled analysis cannot publish"), Cancelled.Execute(Reason) == 2 && !Cancelled.Result &&
		Cancelled.Document.IsEmpty());
	{
		FReportInputs Inputs;
		Inputs.Graph = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / (FGuid::NewGuid().ToString() + TEXT(".json")));
		if (!TestTrue(TEXT("Create graph input"), FFileHelper::SaveStringToFile(TEXT("{}"), *Inputs.Graph))) return false;
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*Inputs.Graph); };
		FReportJob Export;
		if (!TestTrue(TEXT("Prepare with a deferred output path"), Export.Prepare(Inputs, FString(), Reason))) return false;
		Export.Result = Data;
		Export.Document = Doc;
		TestFalse(TEXT("Editor export cannot replace its graph input"), Export.Save(Inputs.Graph));
	}
	FPackageModel Model(Data);
	TestTrue(TEXT("Virtual removal keeps shared icon"), Model.Preview(TEXT("/game/a"), 0).Contains(TEXT("1 retained")));
	TestEqual(TEXT("Graph unchanged"), Model.Reach(Model.Roots).Num(), 3);
	FEFAssetInspectorSelection Capture;
	Capture.SessionId = TEXT("PIE-1");
	Capture.RequestId = TEXT("12");
	Capture.StartSeconds = 1.01;
	Capture.EndSeconds = 1.02;
	FString Message;
	TestTrue(TEXT("Interval intersects request"), Model.Focus(Capture, Message) && Model.Selection.Contains(TEXT("/game/icon")));
	Capture.SessionId = TEXT("PIE-2");
	TestTrue(TEXT("Different session clears focus"), !Model.Focus(Capture, Message) && Model.Selection.IsEmpty());
	const FString MixedSession = Doc.Replace(TEXT("\"packages\":[0]}"), TEXT("\"packages\":[0]},"
		"{\"id\":\"12\",\"start_seconds\":1.0,\"duration_ms\":30,\"sessionId\":\"PIE-2\",\"packages\":[]}"));
	if (!TestTrue(TEXT("Two PIE sessions"), ParseReport(MixedSession, Data))) return false;
	FPackageModel Mixed(Data);
	Capture.SessionId.Reset();
	Capture.RequestId.Reset();
	TestFalse(TEXT("Same stream cannot be guessed across sessions"), Mixed.Focus(Capture, Message));
	Capture.SessionId = TEXT("PIE-1");
	TestTrue(TEXT("Explicit session disambiguates"), Mixed.Focus(Capture, Message));
	TestFalse(TEXT("Incomplete report"), ParseReport(Doc.LeftChop(5), Data));
	TestFalse(TEXT("Previous result cleared"), Data.IsValid());
	TestFalse(TEXT("Unsupported schema"), ParseReport(Doc.Replace(TEXT("AssetReport.1"), TEXT("AssetReport.2")), Data));
	return true;
}
#endif
