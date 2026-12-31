// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "PerfSentinelInspectorLibrary.h"

#include "Dom/JsonObject.h"
#include "EFFoundationVersion.h"
#include "HAL/FileManager.h"
#include "Json/EFJsonTypes.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PerfSentinelSettings.h"

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 12)
#include "Assets/EFAssetInspectorBridge.h"

namespace PerfSentinelInspector
{
	bool IsTraceName(const FString& Name)
	{
		const FString Base = FPaths::GetBaseFilename(Name);
		return !Base.IsEmpty() && Base != TEXT(".") && Base != TEXT("..") &&
			Name.EndsWith(TEXT(".utrace")) && !Name.Contains(TEXT("/")) &&
			!Name.Contains(TEXT("\\")) && !Name.Contains(TEXT(":")) && Name == FPaths::MakeValidFileName(Name);
	}

	bool MatchesCapture(const FPerfSentinelTraceSelection& Selection, const FJsonObject& Metadata)
	{
		const auto Matches = [&Metadata](const TCHAR* Key, const FString& Expected)
		{
			FString Value;
			return Metadata.HasTypedField<EJson::String>(Key) && Metadata.TryGetStringField(Key, Value)
				&& Value.Equals(Expected, ESearchCase::CaseSensitive);
		};
		double Schema = 0.0;
		FString RecordedPath;
		if (Selection.SessionId.IsEmpty() || Selection.RunId.IsEmpty() ||
			!Metadata.TryGetNumberField(TEXT("schema_version"), Schema) || Schema != 4.0 ||
			!Metadata.TryGetStringField(TEXT("trace_file"), RecordedPath) ||
			!FPaths::GetCleanFilename(RecordedPath).Equals(Selection.TraceName, ESearchCase::CaseSensitive) ||
			!Matches(TEXT("session_id"), Selection.SessionId) || !Matches(TEXT("run_id"), Selection.RunId) ||
			(!Selection.BuildId.IsEmpty() && !Matches(TEXT("build_id"), Selection.BuildId)))
		{
			return false;
		}
		if (Selection.ProcessId.IsEmpty()) { return true; }
		double Pid = 0.0;
		return Metadata.HasTypedField<EJson::Number>(TEXT("process_id")) && Metadata.TryGetNumberField(TEXT("process_id"), Pid)
			&& Pid > 0.0 && Pid <= MAX_uint32 && Pid == static_cast<uint32>(Pid)
			&& Selection.ProcessId == LexToString(static_cast<uint32>(Pid));
	}

	FString ResolveTrace(const FPerfSentinelTraceSelection& Selection)
	{
		// Match BuildTraceFilePath's layout, even if the whole capture moved between machines.
		const FString& Name = Selection.TraceName;
		if (!IsTraceName(Name)) { return {}; }
		const FString Path = FPaths::Combine(UPerfSentinelSettings::Get()->GetResolvedTraceOutputDirectory(),
			FPaths::GetBaseFilename(Name), Name);
		const FString Sidecar = FPaths::ChangeExtension(Path, TEXT(".metadata.json"));
		const int64 Size = IFileManager::Get().FileSize(*Sidecar);
		FString Contents;
		TSharedPtr<FJsonObject> Metadata;
		if (Size <= 0 || Size > 1024 * 1024 || IFileManager::Get().FileSize(*Path) <= 0 ||
			!FFileHelper::LoadFileToString(Contents, *Sidecar) || !EFJson::ParseObject(Contents, Metadata) ||
			!Metadata || !MatchesCapture(Selection, *Metadata))
		{
			return {};
		}
		return Path;
	}
}
#endif

bool UPerfSentinelInspectorLibrary::IsFoundationInspectorAvailable()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 12)
	return FEFAssetInspectorBridge::IsAvailable();
#else
	return false;
#endif
}

bool UPerfSentinelInspectorLibrary::OpenFoundationAssetInspector(const FPerfSentinelTraceSelection& Selection)
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 12)
	if (!FEFAssetInspectorBridge::IsAvailable()) { return false; }
	FEFAssetInspectorSelection Target;
	if (FMath::IsFinite(Selection.StartSeconds) && FMath::IsFinite(Selection.EndSeconds) &&
		Selection.StartSeconds >= 0.0 && Selection.EndSeconds > Selection.StartSeconds)
	{
		Target.TracePath = PerfSentinelInspector::ResolveTrace(Selection);
	}
	if (Target.TracePath.IsEmpty())
	{
		// Clear the previous selection even when the recording is missing or belongs to another run.
		FEFAssetInspectorBridge::Open(Target);
		return false;
	}
	Target.BuildId = Selection.BuildId;
	Target.RunId = Selection.RunId;
	Target.SessionId = Selection.SessionId;
	Target.ProcessId = Selection.ProcessId;
	Target.RequestId = Selection.RequestId;
	Target.StartSeconds = Selection.StartSeconds;
	Target.EndSeconds = Selection.EndSeconds;
	return FEFAssetInspectorBridge::Open(Target);
#else
	return false;
#endif
}

#if WITH_DEV_AUTOMATION_TESTS && EF_FOUNDATION_VERSION_AT_LEAST(1, 12)
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPerfSentinelInspectorSelectionTest,
	"PerfSentinel.Analysis.InspectorSelection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPerfSentinelInspectorSelectionTest::RunTest(const FString& Parameters)
{
	using namespace PerfSentinelInspector;
	FPerfSentinelTraceSelection Selection;
	Selection.TraceName = TEXT("Harbor.utrace");
	Selection.BuildId = TEXT("rev-1");
	Selection.SessionId = TEXT("session-A");
	Selection.RunId = TEXT("run-A");
	Selection.ProcessId = TEXT("57");
	FJsonObject Metadata;
	Metadata.SetNumberField(TEXT("schema_version"), 4.0);
	Metadata.SetStringField(TEXT("trace_file"), TEXT("Copied/Harbor.utrace"));
	Metadata.SetStringField(TEXT("build_id"), Selection.BuildId);
	Metadata.SetStringField(TEXT("session_id"), Selection.SessionId);
	Metadata.SetStringField(TEXT("run_id"), Selection.RunId);
	Metadata.SetNumberField(TEXT("process_id"), 57);
	TestTrue(TEXT("Leaf trace name"), IsTraceName(Selection.TraceName));
	TestFalse(TEXT("Reject other folders"), IsTraceName(TEXT("../Harbor.utrace")));
	TestFalse(TEXT("Reject traversal base"), IsTraceName(TEXT("...utrace")));
	TestTrue(TEXT("Moved capture matches"), MatchesCapture(Selection, Metadata));
	for (const TCHAR* Field : { TEXT("session_id"), TEXT("run_id"), TEXT("build_id"), TEXT("trace_file") })
	{
		FJsonObject Other = Metadata;
		Other.SetStringField(Field, TEXT("other"));
		TestFalse(Field, MatchesCapture(Selection, Other));
	}
	Metadata.SetNumberField(TEXT("process_id"), 58);
	TestFalse(TEXT("Reject other process"), MatchesCapture(Selection, Metadata));
	Selection.ProcessId.Reset();
	TestTrue(TEXT("PID is optional"), MatchesCapture(Selection, Metadata));
	Metadata.SetNumberField(TEXT("schema_version"), 400);
	TestFalse(TEXT("Unknown metadata schema"), MatchesCapture(Selection, Metadata));
	return true;
}
#endif
