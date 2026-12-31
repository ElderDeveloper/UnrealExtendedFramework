// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Analytics/EFAnalyticsSettings.h"
#include "Analytics/EFAnalyticsSubsystem.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/Script.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAStudioBlueprintTest, "UnrealExtendedAnalytics.Editor.Blueprint",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEAStudioBlueprintTest::RunTest(const FString&)
{
    // Build and run a transient actor graph so the VM supplies the WorldContextObject
    // and moves a real attempt handle between the two generated call sites.
    using K2 = UEdGraphSchema_K2;
    const auto* Schema = GetDefault<K2>();
    const FName Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("AnalyticsTest"));
    auto* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal);
    if (!TestNotNull(TEXT("Transient Blueprint"), Blueprint)) return false;
    ON_SCOPE_EXIT { Blueprint->ClearFlags(RF_Standalone); };
    const FName Action(TEXT("RecordAttempt"));
    auto* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, Action, UEdGraph::StaticClass(), K2::StaticClass());
    FBlueprintEditorUtils::AddFunctionGraph(Blueprint, Graph, true, static_cast<UFunction*>(nullptr));
    TArray<UK2Node_FunctionEntry*> Entries;
    Graph->GetNodesOfClass(Entries);
    if (!TestEqual(TEXT("One entry point"), Entries.Num(), 1)) return false;
    auto Add = [&](UClass* Owner, FName FunctionName)
    {
        auto* Function = Owner->FindFunctionByName(FunctionName);
        if (!Function || !Function->HasAnyFunctionFlags(FUNC_BlueprintCallable))
            return static_cast<UK2Node_CallFunction*>(nullptr);
        FGraphNodeCreator<UK2Node_CallFunction> Creator(*Graph);
        auto* Call = Creator.CreateNode();
        Call->SetFromFunction(Function);
        Creator.Finalize();
        return Call;
    };
    // Inspect both subsystem nodes without opening a capture in the actor test below.
    auto* Legacy = Add(UEAStudioSubsystem::StaticClass(), GET_FUNCTION_NAME_CHECKED(UEAStudioSubsystem, StartLocalRecording));
    auto* Detailed = Add(UEAStudioSubsystem::StaticClass(), GET_FUNCTION_NAME_CHECKED(UEAStudioSubsystem, TryStartLocalRecording));
    if (!TestTrue(TEXT("Both recording nodes remain callable"), Legacy && Detailed)) return false;
    const auto* LegacyId = Legacy->FindPin(K2::PN_ReturnValue, EGPD_Output);
    const auto* CaptureId = Detailed->FindPin(TEXT("OutCaptureId"), EGPD_Output);
    const auto* Result = Detailed->FindPin(K2::PN_ReturnValue, EGPD_Output);
    TestTrue(TEXT("Existing capture GUID and new output GUID have the same pin type"),
        LegacyId && CaptureId && LegacyId->PinType.PinCategory == K2::PC_Struct &&
        CaptureId->PinType.PinCategory == K2::PC_Struct &&
        LegacyId->PinType.PinSubCategoryObject.Get() == CaptureId->PinType.PinSubCategoryObject.Get());
    TestTrue(TEXT("Account input and Foundation result output"),
        Detailed->FindPin(TEXT("ExpectedUserId"), EGPD_Input) && Result &&
        Result->PinType.PinSubCategoryObject.Get() == FEFResult::StaticStruct());
    Graph->RemoveNode(Legacy);
    Graph->RemoveNode(Detailed);
    auto* Start = Add(UEAStudioLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UEAStudioLibrary, StartAttempt));
    auto* Finish = Add(UEAStudioLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UEAStudioLibrary, CompleteAttempt));
    if (!TestTrue(TEXT("Callable library functions"), Start && Finish)) return false;
    auto Wire = [&](UEdGraphNode* From, FName Output, UEdGraphNode* To, FName Input)
    {
        auto* Source = From->FindPin(Output, EGPD_Output);
        auto* Destination = To->FindPin(Input, EGPD_Input);
        return Source && Destination && Schema->TryCreateConnection(Source, Destination);
    };
    auto* Level = Start->FindPin(TEXT("Level"), EGPD_Input);
    auto* Score = Finish->FindPin(TEXT("Score"), EGPD_Input);
    if (!TestTrue(TEXT("Connect execution and pass the handle"), Level && Score &&
        Wire(Entries[0], K2::PN_Then, Start, K2::PN_Execute) && Wire(Start, K2::PN_Then, Finish, K2::PN_Execute) &&
        Wire(Start, K2::PN_ReturnValue, Finish, TEXT("Attempt")))) return false;
    Schema->TrySetDefaultValue(*Level, TEXT("harbor"));
    Schema->TrySetDefaultValue(*Score, TEXT("-12345"));
    FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipSave |
        EBlueprintCompileOptions::SkipFiBSearchMetaUpdate);
    if (!TestTrue(TEXT("Compile actor"), Blueprint->GeneratedClass && Blueprint->Status != BS_Error)) return false;

    auto* Policy = GetMutableDefault<UEFAnalyticsSettings>();
    TGuardValue<bool> Enabled(Policy->bEnabled, false);
    TGuardValue<bool> Consent(Policy->bRequireConsent, true);
    TGuardValue<bool> Remember(Policy->bRememberConsent, false);
    TGuardValue<bool> Sessions(Policy->bRecordSessionEvents, false);
    TGuardValue<bool> File(Policy->bFileSink, false);
    TGuardValue<bool> Log(Policy->bLogSink, false);
    TGuardValue<FString> Endpoint(Policy->HttpEndpoint, FString());
    TGuardValue<TArray<FGameplayTag>> Channels(Policy->ForwardedMessageChannels, TArray<FGameplayTag>());
    EFTest::FScopedGameInstance Game;
    auto* Stream = Game.GetSubsystem<UEFAnalyticsSubsystem>();
    auto* Studio = Game.GetSubsystem<UEAStudioSubsystem>();
    auto* Actor = Game.GetWorld()->SpawnActor<AActor>(Blueprint->GeneratedClass);
    if (!TestTrue(TEXT("Isolated test world"), Stream && Studio && Actor)) return false;
    for (const auto& Sink : Stream->GetSinks()) Stream->RemoveSink(Sink->GetSinkName());
    Policy->bEnabled = true;
    Stream->SetConsent(EEFAnalyticsConsent::Granted);
    auto* Function = Actor->FindFunction(Action);
    if (!TestTrue(TEXT("Function and approved scope"), Function && !Function->ParmsSize &&
        Studio->BeginInstrumentation())) return false;
    const auto& Events = Stream->GetRecentEvents();
    const int32 Base = Events.Num();
    {
        FEditorScriptExecutionGuard Guard;
        Actor->ProcessEvent(Function, nullptr);
    }
    if (!TestEqual(TEXT("Two events from bytecode"), Events.Num() - Base, 2) ||
        !TestTrue(TEXT("Complete native attempt"), Studio->CompleteAttempt(Studio->StartAttempt(TEXT("harbor")), -12345)) ||
        !TestEqual(TEXT("Two native events"), Events.Num() - Base, 4)) return false;
    for (int32 Offset : {0, 2})
    {
        const auto& Open = Events[Base + Offset];
        const auto& Closed = Events[Base + Offset + 1];
        TestTrue(TEXT("Canonical pair with matching identity and score"),
            Open.Name == TEXT("level_started") && Closed.Name == TEXT("level_completed") &&
            Open.Attributes.FindRef(TEXT("level")) == TEXT("harbor") &&
            Closed.Attributes.FindRef(TEXT("level")) == TEXT("harbor") &&
            Open.Attributes.FindRef(TEXT("attempt_id")).Len() == 32 &&
            Open.Attributes.FindRef(TEXT("attempt_id")) == Closed.Attributes.FindRef(TEXT("attempt_id")) &&
            Closed.Attributes.FindRef(TEXT("score")) == TEXT("-12345") &&
            Closed.Attributes.FindRef(TEXT("duration_ms")).IsNumeric());
    }
    return true;
}
#endif
