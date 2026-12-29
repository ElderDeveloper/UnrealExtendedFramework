// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "PerfSentinelPythonRunner.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "PerfSentinelSettings.h"
#include "PerfSentinelTelemetry.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerfSentinelBaselineScenarioTest,
	"PerfSentinel.Analysis.BaselineScenario",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPerfSentinelBaselineScenarioTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	// Exercise both opt-in flags without running the recorder or writing any baseline.
	UPerfSentinelSettings* Settings = GetMutableDefault<UPerfSentinelSettings>();
	TGuardValue<bool> Update(Settings->bUpdateBaselineAfterSuccessfulAnalysis, true);
	TGuardValue<bool> Ci(Settings->bCiMode, true);
	FPerfSentinelTraceSession Session;
	Session.TracePath = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("PerfSentinelTest"), TEXT(".utrace"));
	Session.MetadataPath = FPaths::ChangeExtension(Session.TracePath, TEXT(".metadata.json"));
	Session.ScenarioName = TEXT("HarborEntry");
	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*Session.MetadataPath);
	};

	const FPerfSentinelPythonRunner Runner;
	FPerfSentinelAnalysisRequest Live;
	FPerfSentinelAnalysisRequest Imported;
	FString Error;
	if (!TestTrue(TEXT("Create a request for the completed session"), Runner.BuildRequestForSession(Session, Live, Error)))
	{
		return false;
	}
	TestEqual(TEXT("The session key is stable"), Live.BaselineKey, Session.ScenarioName);
	TestTrue(TEXT("Settings enable CI and baseline updates"), Live.bCiMode && Live.bUpdateBaseline && !Live.BaselineDirectory.IsEmpty());
	auto CheckUnidentifiedTrace = [&]()
	{
		TestTrue(TEXT("An unidentified trace still permits analysis"), Runner.BuildRequestForTrace(Session.TracePath, Imported, Error));
		TestTrue(TEXT("No guessed baseline key"), Imported.BaselineKey.IsEmpty());
		TestTrue(TEXT("No implicit comparison with the default key"), Imported.BaselineDirectory.IsEmpty());
		TestFalse(TEXT("Cannot replace a baseline"), Imported.bUpdateBaseline);
		TestEqual(TEXT("CI stays enabled when configured"), Imported.bCiMode, Live.bCiMode);
	};
	CheckUnidentifiedTrace();

	if (!TestTrue(TEXT("Save the scenario"), FFileHelper::SaveStringToFile(TEXT("{\"scenario\":\"HarborEntry\"}"), *Session.MetadataPath)))
	{
		return false;
	}
	TestTrue(TEXT("Reopen the trace"), Runner.BuildRequestForTrace(Session.TracePath, Imported, Error));
	TestEqual(TEXT("Both paths use the same key"), Imported.BaselineKey, Live.BaselineKey);
	TestEqual(TEXT("Both paths use the same directory"), Imported.BaselineDirectory, Live.BaselineDirectory);
	TestEqual(TEXT("Both paths respect the update setting"), Imported.bUpdateBaseline, Live.bUpdateBaseline);

	for (const TCHAR* Json : { TEXT("{}"), TEXT("{"), TEXT("{\"scenario\":123}"), TEXT("{\"scenario\":\"   \"}"),
		TEXT("{\"scenario\":\"...\"}"), TEXT("{\"scenario\":\"--ci\"}") })
	{
		if (!TestTrue(TEXT("Save invalid metadata"), FFileHelper::SaveStringToFile(Json, *Session.MetadataPath)))
		{
			return false;
		}
		CheckUnidentifiedTrace();
	}
	const FString Oversized = FString::Printf(TEXT("{\"scenario\":\"%s\"}"), *FString::ChrN(201, TEXT('A')));
	TestTrue(TEXT("Save an overlong scenario name"), FFileHelper::SaveStringToFile(Oversized, *Session.MetadataPath));
	CheckUnidentifiedTrace();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerfSentinelStudyInputsTest,
	"PerfSentinel.Analysis.StudyInputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPerfSentinelStudyInputsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FGuid Visit = UPerfSentinelTelemetryLibrary::NewOccurrenceId();
	TestTrue(TEXT("Visit id assigned"), Visit.IsValid());
	TestFalse(TEXT("A missing cell is never guessed from a level"),
		UPerfSentinelTelemetryLibrary::ReportWorldPartitionCell(Visit, TEXT("North"), NAME_None, EPerfSentinelCellPhase::Loaded));
	TestFalse(TEXT("No cell timing without an occurrence"),
		UPerfSentinelTelemetryLibrary::ReportWorldPartitionCell(FGuid(), TEXT("North"), TEXT("Pier"), EPerfSentinelCellPhase::Requested));
	TestFalse(TEXT("Reject negative PSO duration"), UPerfSentinelTelemetryLibrary::ReportPipelineStateCreated(-1.0f));
	UPerfSentinelSettings* Settings = GetMutableDefault<UPerfSentinelSettings>();
	TGuardValue<float> CensusWindow(Settings->PostGcWindowSeconds, 12.0f);
	TGuardValue<FString> Cook(Settings->CookManifest.FilePath, FPaths::ProjectSavedDir() / TEXT("CookCurrent.json"));
	TGuardValue<FString> Baseline(Settings->BaselineCookManifest.FilePath, FPaths::ProjectSavedDir() / TEXT("CookBefore.json"));
	FPerfSentinelAnalysisRequest Request;
	FString Error;
	const FPerfSentinelPythonRunner Runner;
	TestTrue(TEXT("Study options copied into the worker request"),
		Runner.BuildRequestForTrace(FPaths::ProjectSavedDir() / TEXT("StudyOptions.utrace"), Request, Error));
	TestEqual(TEXT("Census window"), Request.PostGcWindowSeconds, 12.0f);
	TestTrue(TEXT("Current manifest"), Request.CookManifestPath.EndsWith(TEXT("CookCurrent.json")));
	TestTrue(TEXT("Reference manifest"), Request.BaselineCookManifestPath.EndsWith(TEXT("CookBefore.json")));
	return true;
}

#endif
