// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimRecords.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimSubsystem.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/Blueprint.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/Script.h"
#include "UObject/StructOnScope.h"

namespace EAnimMigrationTrial
{
	// Synthetic pre-release source. This is a serialization fixture, not an old production package.
	static UEAnimMotionProgram* ReadV0()
	{
		auto* Source = NewObject<UEAnimMotionProgram>();
		Source->Bank = NewObject<UEAnimMotionBank>();
		FString Error;
		if (!FEAnimMotion::MakeFixture(*NewObject<UEAnimRigBinding>(),*Source->Bank,true,Error) ||
			!Source->PopulateFromBank()) return nullptr;
		Source->Version = Source->Capabilities = Source->Deadlines = Source->LocalDelta = 0;
		Source->Entry = NAME_None;
		Source->States[0].Clip = NAME_None;
		auto& Rule = Source->Rules.AddDefaulted_GetRef();
		Rule.Id = TEXT("accept");
		Rule.From = Source->States[0].Id;
		Rule.To = Source->States[1].Id;
		Rule.Trigger = TEXT("accept_order");
		auto& Cue = Source->Cues.AddDefaulted_GetRef();
		Cue.Id = TEXT("raise_hand");
		Cue.State = Rule.From;
		Cue.Time = .5;
		Cue.Trigger = Rule.Trigger;
		TArray<uint8> SourceBytes;
		FObjectWriter Writer(Source,SourceBytes,false,false,false);
		auto* Asset = NewObject<UEAnimMotionProgram>(GetTransientPackage(),NAME_None,RF_Transactional);
		FObjectReader Reader(Asset,SourceBytes);
		return Writer.IsError() || Reader.IsError() ? nullptr : Asset;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimUpgradeRollback, "UnrealExtendedAnimation.Editor.SourceUpgradeRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimUpgradeRollback::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> Source(EAnimMigrationTrial::ReadV0());
	if (!TestTrue(TEXT("Deserialize synthetic v0 source"),Source && Source->Version == 0 &&
		Source->Bank && Source->States.Num() == 2 && Source->Rules.Num() == 1 && Source->Cues.Num() == 1)) return false;
	auto& P = *Source;
	auto* OriginalBank = P.Bank.Get();
	const auto IDs = EAnimEditor::Ids(&P,"States");
	FString Message;
	TestFalse(TEXT("Runtime refuses an unconverted source"),P.Validate().bSuccess);
	P.LocalDelta = UEAnimMotionProgram::DeltaVersion+1;
	TestFalse(TEXT("Reject future delta conventions"),EAnimEditor::UpgradeSource(P,Message));
	P.LocalDelta = 0;
	P.Rules[0].To = TEXT("missing");
	TestFalse(TEXT("Broken link fails staging"),EAnimEditor::UpgradeSource(P,Message));
	TestTrue(TEXT("Failed staging leaves draft intact"),P.Version == 0 && P.Entry.IsNone() && P.States[0].Clip.IsNone());
	P.Rules[0].To = TEXT("reach");
	if (!TestTrue(TEXT("Upgrade source"),EAnimEditor::UpgradeSource(P,Message))) { AddError(Message); return false; }
	TestTrue(TEXT("Links, IDs and binding survive migration"),P.Bank.Get() == OriginalBank && P.Entry == "move" &&
		P.States[0].Clip == P.Entry && EAnimEditor::Ids(&P,"States") == IDs && P.Rules[0].Id == "accept" &&
		P.Rules[0].From == P.Entry && P.Rules[0].To == "reach" && P.Cues[0].State == P.Entry &&
		P.Cues[0].Trigger == P.Rules[0].Trigger && P.Cues[0].Id == "raise_hand");
	TestFalse(TEXT("Do not apply migration twice"),EAnimEditor::UpgradeSource(P,Message));
	const auto* History = GEditor->Trans.Get();
	const int32 Last = History ? History->GetQueueLength()-1 : INDEX_NONE;
	if (!TestTrue(TEXT("Own upgrade transaction"),Last >= 0 && History->GetUndoCount() == 0 &&
		History->GetTransaction(Last)->ContainsObject(&P))) return false;
	GEditor->UndoTransaction();
	TestTrue(TEXT("Rollback restores implicit references and schema"),P.Version == 0 && P.Entry.IsNone() &&
		P.States[0].Clip.IsNone() && P.Bank.Get() == OriginalBank && P.Rules[0].To == "reach");
	GEditor->RedoTransaction();
	FEAnimPlayback Runtime;
	if (!TestTrue(TEXT("Redo binds upgraded program"),Runtime.Bind(&P).bSuccess && Runtime.Start(P.Entry))) return false;
	Runtime.Advance(.6);
	TestEqual(TEXT("Preserved cue follows original link"),Runtime.CurrentState(),FName("reach"));
	const auto& Take = P.Bank->Takes[0];
	FEAnimSelection Choice{P.Entry,.12,Take.RigSignature,TEXT("stale_take")};
	TestFalse(TEXT("Reject stale cooked clip index"),Runtime.Select(Choice).bSuccess);
	Choice.DerivedKey = Take.DerivedKey;
	Choice.RigSignature ^= 1;
	TestFalse(TEXT("Reject stale rig index"),Runtime.Select(Choice).bSuccess);
	TestEqual(TEXT("Invalid indices do not mutate live state"),Runtime.CurrentState(),FName("reach"));
	Choice.RigSignature = Take.RigSignature;
	TestTrue(TEXT("Exact matching revision accepted"),Runtime.Select(Choice).bSuccess);
	return true;
}

// Build an actual K2 graph, reconstruct its pins across the upgrade, compile and execute the generated bytecode.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimBlueprintUpgrade, "UnrealExtendedAnimation.Editor.BlueprintUpgrade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimBlueprintUpgrade::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(EAnimMigrationTrial::ReadV0());
	if (!Program || Program->States.Num() != 2) return false;
	const FName Name = MakeUniqueObjectName(GetTransientPackage(),UBlueprint::StaticClass(),TEXT("AnimationMigrationTrial"));
	auto* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(),GetTransientPackage(),Name,BPTYPE_Normal);
	if (!TestNotNull(TEXT("Create transient actor blueprint"),Blueprint)) return false;
	ON_SCOPE_EXIT { Blueprint->ClearFlags(RF_Standalone); };
	const FName FunctionName(TEXT("StartThenPause"));
	auto* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint,FunctionName,UEdGraph::StaticClass(),UEdGraphSchema_K2::StaticClass());
	FBlueprintEditorUtils::AddFunctionGraph(Blueprint,Graph,true,static_cast<UFunction*>(nullptr));
	TArray<UK2Node_FunctionEntry*> Entries;
	Graph->GetNodesOfClass(Entries);
	if (!TestEqual(TEXT("Function entry created"),Entries.Num(),1)) return false;
	auto* Entry = Entries[0];
	using K2 = UEdGraphSchema_K2;
	const auto* Schema = GetDefault<K2>();
	FEdGraphPinType SubsystemType;
	SubsystemType.PinCategory = K2::PC_Object;
	SubsystemType.PinSubCategoryObject = UEAnimSubsystem::StaticClass();
	FEdGraphPinType HandleType;
	HandleType.PinCategory = K2::PC_Struct;
	HandleType.PinSubCategoryObject = FEAnimHandle::StaticStruct();
	Entry->CreateUserDefinedPin("AnimationWorld",SubsystemType,EGPD_Output);
	Entry->CreateUserDefinedPin("Instance",HandleType,EGPD_Output);
	auto Add = [&](FName Method)
	{
		auto* Function = UEAnimSubsystem::StaticClass()->FindFunctionByName(Method);
		if (!Function || !Function->HasAnyFunctionFlags(FUNC_BlueprintCallable)) return static_cast<UK2Node_CallFunction*>(nullptr);
		FGraphNodeCreator<UK2Node_CallFunction> Creator(*Graph);
		auto* Node = Creator.CreateNode();
		Node->SetFromFunction(Function);
		Creator.Finalize();
		return Node;
	};
	auto* Play = Add(GET_FUNCTION_NAME_CHECKED(UEAnimSubsystem,Play));
	auto* Pause = Add(GET_FUNCTION_NAME_CHECKED(UEAnimSubsystem,Pause));
	if (!TestTrue(TEXT("Find callable entry points"),Play && Pause)) return false;
	auto Wire = [&](UEdGraphNode* A,FName Source,UEdGraphNode* B,FName Target)
	{
		auto* Left = A->FindPin(Source,EGPD_Output);
		auto* Right = B->FindPin(Target,EGPD_Input);
		return TestTrue(Source.ToString() + TEXT(" to ") + Target.ToString(),Left && Right && Schema->TryCreateConnection(Left,Right));
	};
	if (!Wire(Entry,K2::PN_Then,Play,K2::PN_Execute) || !Wire(Play,K2::PN_Then,Pause,K2::PN_Execute) ||
		!Wire(Entry,"AnimationWorld",Play,K2::PN_Self) || !Wire(Entry,"AnimationWorld",Pause,K2::PN_Self) ||
		!Wire(Entry,"Instance",Play,"Handle") || !Wire(Play,K2::PN_ReturnValue,Pause,"Token")) return false;
	auto* State = Play->FindPin(FName("State"),EGPD_Input);
	auto* Paused = Pause->FindPin(FName("bPaused"),EGPD_Input);
	if (!TestTrue(TEXT("Stable input types"),State && Paused && State->PinType.PinCategory == K2::PC_Name &&
		Paused->PinType.PinCategory == K2::PC_Boolean)) return false;
	Schema->TrySetDefaultValue(*State,Program->States[1].Id.ToString());
	Schema->TrySetDefaultValue(*Paused,TEXT("true"));
	FString Message;
	if (!EAnimEditor::UpgradeSource(*Program,Message)) { AddError(Message); return false; }
	Play->ReconstructNode();
	Pause->ReconstructNode();
	auto* Output = Play->FindPin(K2::PN_ReturnValue,EGPD_Output);
	auto* Input = Pause->FindPin(FName("Token"),EGPD_Input);
	State = Play->FindPin(FName("State"),EGPD_Input);
	if (!TestTrue(TEXT("Handle, token and state pins survive reconstruction"),Input && Output && State &&
		Input->PinType.PinSubCategoryObject.Get() == FEAnimToken::StaticStruct() && Input->LinkedTo.Contains(Output) &&
		State->DefaultValue == TEXT("reach"))) return false;
	FKismetEditorUtilities::CompileBlueprint(Blueprint,EBlueprintCompileOptions::SkipGarbageCollection);
	if (!TestTrue(TEXT("Compile K2 calls"),Blueprint->GeneratedClass && Blueprint->Status != BS_Error)) return false;
	EFTest::FScopedGameInstance Scene;
	auto* Subsystem = Scene.GetWorld()->GetSubsystem<UEAnimSubsystem>();
	auto* Actor = Scene.GetWorld()->SpawnActor<AActor>(Blueprint->GeneratedClass);
	if (!Subsystem || !Actor) return false;
	auto* Func = Actor->FindFunction(FunctionName);
	if (!TestNotNull(TEXT("Generated function"),Func)) return false;
	auto* WorldInput = FindFProperty<FObjectPropertyBase>(Func,"AnimationWorld");
	auto* HandleInput = FindFProperty<FStructProperty>(Func,"Instance");
	if (!TestTrue(TEXT("Generated function signature"),WorldInput && HandleInput && HandleInput->Struct == FEAnimHandle::StaticStruct())) return false;
	FEFResult Result;
	const auto Handle = Subsystem->Acquire(Program.Get(),EEAnimDriver::Program,Result);
	if (!Handle.IsSet()) { AddError(Result.ToString()); return false; }
	ON_SCOPE_EXIT { Subsystem->Release(Handle); };
	FStructOnScope Arguments(Func);
	WorldInput->SetObjectPropertyValue_InContainer(Arguments.GetStructMemory(),Subsystem);
	*HandleInput->ContainerPtrToValuePtr<FEAnimHandle>(Arguments.GetStructMemory()) = Handle;
	{
		// The temporary world is initialized without entering a PIE session.
		FEditorScriptExecutionGuard AllowEditorScript;
		Actor->ProcessEvent(Func,Arguments.GetStructMemory());
	}
	const auto* Runtime = Subsystem->Inspect(Handle);
	if (!TestNotNull(TEXT("Blueprint execution retains the acquired handle"),Runtime)) return false;
	TestEqual(TEXT("Generated K2 selects the requested state"),Runtime->CurrentState(),FName("reach"));
	Subsystem->Advance(Handle,.125);
	TestEqual(TEXT("Generated K2 pauses the returned token"),Runtime->Time(),0.);
	return true;
}
#endif
