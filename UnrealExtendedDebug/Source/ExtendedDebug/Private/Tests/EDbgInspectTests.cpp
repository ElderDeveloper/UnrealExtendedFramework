// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && EXTENDED_DEBUG_ENABLED
#include "EDbgInspect.h"
#include "EDbgSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformProperties.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDbgInspectTest, "UnrealExtendedDebug.Inspection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDbgInspectTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	auto* Debug = Game.GetSubsystem<UEDbgSubsystem>();
	if (!TestNotNull(TEXT("Enabled game"), Debug) || !TestNotNull(TEXT("Test world"), Game.GetWorld())) return false;
	const auto Inspector = Debug->GetInspector();
	if (!TestTrue(TEXT("Inspector installed"), Inspector.IsValid())) return false;
	AActor* Door = Game.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Actor"), Door)) return false;
	int32 Reads = 0;
	TMap<FString, FEDbgActorField> Fields;
	Fields.Add(TEXT("Door.Open"), [&Reads](const AActor&) -> TOptional<FEDbgValue> { return FEDbgValue::Boolean(++Reads > 1); });
	TestTrue(TEXT("Expose an approved target"), Inspector->RegisterActor(TEXT("Door"), Door, MoveTemp(Fields)));
	TestTrue(TEXT("Select from the menu"), Inspector->NextActor(Debug));
	Inspector->Tick(Debug, 1.0);
	Inspector->Tick(Debug, 1.1);
	Inspector->Tick(Debug, 1.3);
	TestEqual(TEXT("Bounded sampling"), Reads, 2);
	TestTrue(TEXT("Exactly one change"), Inspector->Describe().Contains(TEXT("changes 1")));
	Door->Destroy();
	Door->MarkAsGarbage();
	Inspector->Tick(Debug, 2.0);
	TestTrue(TEXT("Disposed actor is invalid"), Inspector->Describe().Contains(TEXT("invalid actor")));
	TestEqual(TEXT("No access to disposed actor"), Reads, 2);
	Inspector->ClearActor();

	TestFalse(TEXT("No paths in a save summary"), Inspector->AddSaveSample({1, TEXT("Save/slot"), 4}));
	TestTrue(TEXT("Snapshot A"), Inspector->AddSaveSample({1, TEXT("L_Menu"), 4}));
	TestTrue(TEXT("Snapshot B"), Inspector->AddSaveSample({2, TEXT("L_Harbor"), 7}));
	TestTrue(TEXT("Sequence delta"), Inspector->Describe().Contains(TEXT("sequence change 3")));
	TestFalse(TEXT("Invalid format"), Inspector->AddSaveSample({2, TEXT("L_Menu"), 8, -2}));
	TestTrue(TEXT("Known legacy format"), Inspector->AddSaveSample({2, TEXT("L_Harbor"), 8, 0}));
	TestTrue(TEXT("Missing version is not reported as a change"), Inspector->Describe().Contains(TEXT("format unknown")));
	TestTrue(TEXT("Container version changes without schema migration"), Inspector->AddSaveSample({2, TEXT("L_Harbor"), 9, 1}));
	TestTrue(TEXT("Format delta"), Inspector->Describe().Contains(TEXT("Schema unchanged   |   format changed")));

	const FGuid First = FGuid::NewGuid(), Second = FGuid::NewGuid(), Third = FGuid::NewGuid();
	using EStage = EEDbgRequestStage;
	TestTrue(TEXT("Local request"), Inspector->ObserveRequest(First, EStage::Sent, 2.0));
	TestTrue(TEXT("Remote clock is unrelated"), Inspector->ObserveRequest(First, EStage::Accepted, 3420.0));
	TestTrue(TEXT("Local completion"), Inspector->ObserveRequest(First, EStage::Applied, 2.25));
	TestTrue(TEXT("Only local times subtracted"), Inspector->Describe().Contains(TEXT("250.00 ms")));
	TestFalse(TEXT("Reject conflicting decisions"), Inspector->ObserveRequest(First, EStage::Rejected, 3.0));
	TestTrue(TEXT("Different request rejected"), Inspector->ObserveRequest(Second, EStage::Rejected, 6.0));
	TestFalse(TEXT("No apply after rejection"), Inspector->ObserveRequest(Second, EStage::Applied, 7.0));
	TestTrue(TEXT("Another request disconnected"), Inspector->ObserveRequest(Third, EStage::Disconnected, 5.0));
	TestFalse(TEXT("No apply after disconnect"), Inspector->ObserveRequest(Third, EStage::Applied, 8.0));
	TestFalse(TEXT("No conflicting rejection after disconnect"), Inspector->ObserveRequest(Third, EStage::Rejected, 8.0));
	TestFalse(TEXT("Disconnect cannot predate local send"), Inspector->ObserveRequest(Third, EStage::Sent, 6.0));
	TestTrue(TEXT("Out-of-order local observation within time range"), Inspector->ObserveRequest(Third, EStage::Sent, 4.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDbgVisualTest, "UnrealExtendedDebug.VisualComparison",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDbgVisualTest::RunTest(const FString& Parameters)
{
	FEDbgVisualScenario Config;
	Config.Id = TEXT("DepotDoor");
	Config.Camera = TEXT("Fixed");
	Config.Graphics = TEXT("High");
	Config.Platform = FPlatformProperties::PlatformName();
	Config.Size = FIntPoint(3, 1);
	Config.Masks.Add(FIntRect(0, 0, 1, 1));
	Config.ChannelTolerance = 10;
	Config.AllowedFraction = 0.5;
	const TArray<FColor> Reference{ FColor::Black, FColor::Black, FColor::Black };
	const TArray<FColor> Frame{ FColor::White, FColor(0, 10, 0), FColor(11, 0, 0) };
	FEDbgImageComparison Result;
	TestTrue(TEXT("Valid images"), FEDbgImageComparison::Compare(Config, Reference, Frame, Result));
	TestTrue(TEXT("Tolerance and ratio are inclusive"), Result.bPassed && Result.Compared == 2 && Result.Changed == 1);
	Config.AllowedFraction = 0.49;
	TestTrue(TEXT("Comparison is valid but fails"), FEDbgImageComparison::Compare(Config, Reference, Frame, Result) && !Result.bPassed);
	TestFalse(TEXT("Missing reference never passes"), FEDbgImageComparison::Compare(Config, {}, Frame, Result));
	Config.Masks.Add(FIntRect(1, 0, 3, 1));
	TestFalse(TEXT("An entirely masked image has no evidence"), FEDbgImageComparison::Compare(Config, Reference, Frame, Result));
	const auto Inspector = MakeShared<FEDbgInspect>();
	TestFalse(TEXT("Cannot accept a fully masked initial baseline"), Inspector->ConfigureVisual(Config, TArray<FColor>(), []() { return true; }));
	Config.Masks.Add(FIntRect(0, 0, 4, 1));
	TestFalse(TEXT("Off-image mask"), Config.IsValid());
	return true;
}
#endif
