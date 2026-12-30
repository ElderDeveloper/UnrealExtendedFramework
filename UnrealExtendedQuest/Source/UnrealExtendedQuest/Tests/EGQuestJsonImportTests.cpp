// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UnrealExtendedQuest/EGQuestEdge.h"
#include "UnrealExtendedQuest/EGQuestGraph.h"
#include "UnrealExtendedQuest/EGQuestTracker.h"
#include "UnrealExtendedQuest/IO/EGQuestJsonParser.h"
#include "UnrealExtendedQuest/IO/EGQuestJsonWriter.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_End.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_Objective.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_Stage.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_Start.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestJsonImportTest, "QuestPlugin.IO.AtomicGraphImport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestJsonImportTest::RunTest(const FString& Parameters)
{
	// Exercise the real sidecar path and the one-time sync flag on a unique, unsaved asset.
	TGuardValue<EEGQuestGraphTextFormat> Format(GetMutableDefault<UEGQuestPluginSettings>()->QuestTextFormat,
		EEGQuestGraphTextFormat::JSON);
	const FString AssetName = TEXT("QuestImportTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*(TEXT("/Game/") + AssetName));
	UEGQuestGraph* Graph = NewObject<UEGQuestGraph>(Package, FName(*AssetName), RF_Transient);
	const FString Path = Graph->GetTextFilePathName();
	if (!Path.EndsWith(AssetName + TEXT(".quest.json")) || IFileManager::Get().FileExists(*Path))
	{
		AddError(TEXT("Expected an unused, unique sidecar path"));
		return false;
	}
	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*Path);
		Package->SetDirtyFlag(false);
	};

	Graph->RegenerateGUID();
	const FGuid OriginalId = Graph->GetGUID();
	Graph->SetDefinitionId(TEXT("Test.Original"));
	UEGQuestNode_Start* OldStart = Graph->ConstructQuestNode<UEGQuestNode_Start>();
	UEGQuestNode_End* OldEnd = Graph->ConstructQuestNode<UEGQuestNode_End>();
	OldStart->RegenerateGUID();
	OldEnd->RegenerateGUID();
	OldStart->SetNodeChildren({FEGQuestEdge(0)});
	Graph->SetStartNodes({OldStart});
	Graph->SetNodes({OldEnd});

	UEGQuestGraph* Source = NewObject<UEGQuestGraph>();
	Source->RegenerateGUID();
	Source->SetDefinitionId(TEXT("Test.Replacement"));
	UEGQuestNode_Start* Start = Source->ConstructQuestNode<UEGQuestNode_Start>();
	UEGQuestNode_Stage* Stage = Source->ConstructQuestNode<UEGQuestNode_Stage>();
	UEGQuestNode_Objective* Objective = Source->ConstructQuestNode<UEGQuestNode_Objective>();
	for (UEGQuestNode* Node : TArray<UEGQuestNode*>{Start, Stage, Objective})
	{
		Node->RegenerateGUID();
	}
	Objective->SetTracker(NewObject<UEGQuestTracker_Timer>(Objective));
	Start->SetNodeChildren({FEGQuestEdge(0)});
	Stage->SetNodeChildren({FEGQuestEdge(1)});
	Source->SetStartNodes({Start});
	Source->SetNodes({Stage, Objective});
	FEGQuestJsonWriter Writer;
	Writer.Write(Source->GetClass(), Source);
	const FString Valid = Writer.GetAsString();

	const auto MustReject = [&](const TCHAR* Case)
	{
		TestFalse(Case, Graph->InitialSyncWithTextFile());
		TestTrue(TEXT("Original quest identity preserved"), Graph->HasGUID() && Graph->GetGUID() == OriginalId &&
			Graph->GetDefinitionId() == FName(TEXT("Test.Original")));
		TestTrue(TEXT("Original nodes, edge and index preserved"), Graph->GetStartNodes().Num() == 1 &&
			Graph->GetStartNodes()[0] == OldStart && OldStart->GetNodeChildren().Num() == 1 &&
			OldStart->GetNodeChildren()[0].TargetIndex == 0 && Graph->GetNodes().Num() == 1 &&
			Graph->GetNodes()[0] == OldEnd && Graph->GetMutableNodeFromGUID(OldEnd->GetGUID()) == OldEnd);
	};
	AddExpectedError(TEXT("Could not import "), EAutomationExpectedErrorFlags::Contains, 8);
	AddExpectedError(TEXT("Failed to load config file"), EAutomationExpectedErrorFlags::Contains, 1);
	MustReject(TEXT("Missing sidecar"));
	AddExpectedError(TEXT("Unable to parse JSON for"), EAutomationExpectedErrorFlags::Contains, 1);
	if (!FFileHelper::SaveStringToFile(Valid.Left(Valid.Len() / 2), *Path)) return false;
	MustReject(TEXT("Truncated data"));
	if (!FFileHelper::SaveStringToFile(TEXT("{}"), *Path)) return false;
	MustReject(TEXT("Missing graph fields"));
	if (!FFileHelper::SaveStringToFile(TEXT(R"({"Version":0,"Nodes":[]})"), *Path)) return false;
	MustReject(TEXT("Empty legacy shell"));

	Stage->SetNodeChildren({FEGQuestEdge(2)});
	Writer.Write(Source->GetClass(), Source);
	if (!Writer.ExportToFile(Path)) return false;
	MustReject(TEXT("Dangling edge"));
	Stage->SetNodeChildren({});
	Writer.Write(Source->GetClass(), Source);
	if (!Writer.ExportToFile(Path)) return false;
	MustReject(TEXT("Objective without a stage"));
	Stage->SetNodeChildren({FEGQuestEdge(1)});
	Source->SetNodes({Stage, Objective, Stage});
	Writer.Write(Source->GetClass(), Source);
	if (!Writer.ExportToFile(Path)) return false;
	MustReject(TEXT("Duplicate node GUID"));
	Source->SetNodes({Stage, nullptr});
	Writer.Write(Source->GetClass(), Source);
	if (!Writer.ExportToFile(Path)) return false;
	MustReject(TEXT("Null node"));

	if (!FFileHelper::SaveStringToFile(Valid, *Path) || !TestTrue(TEXT("Corrected file succeeds in the same session"),
		Graph->InitialSyncWithTextFile())) return false;
	TestTrue(TEXT("Imported identity"), Graph->GetGUID() == Source->GetGUID() &&
		Graph->GetDefinitionId() == Source->GetDefinitionId());
	TestTrue(TEXT("Rebuilt GUID lookup"), Graph->GetNodeIndexForGUID(OldEnd->GetGUID()) == INDEX_NONE &&
		Graph->GetNodeIndexForGUID(Stage->GetGUID()) == 0 && Graph->GetNodeIndexForGUID(Objective->GetGUID()) == 1);
	const auto* Imported = Cast<UEGQuestNode_Objective>(Graph->GetMutableNodeFromIndex(1));
	TestTrue(TEXT("New nodes and nested tracker have durable owners"), Imported && Imported->GetOuter() == Graph &&
		Imported->GetTracker() && Imported->GetTracker()->GetOuter() == Imported);
	if (!FFileHelper::SaveStringToFile(TEXT("{}"), *Path)) return false;
	TestTrue(TEXT("Successful initial sync is cached"), Graph->InitialSyncWithTextFile());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestNestedJsonFailureTest, "QuestPlugin.IO.RejectMalformedEdge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestNestedJsonFailureTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("Unable to parse EGQuestEdge.TargetIndex"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("Unable to deserialize JSON for"), EAutomationExpectedErrorFlags::Contains, 1);
	FEGQuestEdge Edge;
	FEGQuestJsonParser Parser;
	Parser.InitializeParserFromString(TEXT("{\"TargetIndex\":\"not-an-index\"}"));
	Parser.ReadAllProperty(FEGQuestEdge::StaticStruct(), &Edge);
	TestFalse(TEXT("Property conversion failure propagates to the caller"), Parser.IsValidFile());
	TestEqual(TEXT("Malformed index does not silently become node zero"), Edge.TargetIndex, INDEX_NONE);
	return true;
}

#endif
