// Copyright Moon Punch Games. All Rights Reserved.

#include "K2Node_EFPublishMessage.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "K2Node_FunctionEntry.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Messages/EFMessageCatalog.h"
#include "Messages/EFMessageLibrary.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/Script.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFMessageNodeTest, "ExtendedFoundation.Messages.BlueprintNode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFMessageNodeTest::RunTest(const FString&)
{
	using K2 = UEdGraphSchema_K2;
	// Use the project's own tag in PlanTrial. An unrelated game's combat channel is never modified.
	const FName Key(FCString::Strcmp(FApp::GetProjectName(), TEXT("PlanTrial")) == 0
		? TEXT("Game.Combat.EnemyKilled") : TEXT("Game.Test.Combat.EnemyKilled"));
	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Key);
	const FName Owner(TEXT("EFNodeTest"));
	if (!EFMessages::RegisterSignal(Key, Owner)) return false;
	ON_SCOPE_EXIT { EFMessages::UnregisterOwner(Owner); };
	const auto Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("MessageTest"));
	auto* BP = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal);
	if (!BP) return false;
	ON_SCOPE_EXIT { BP->ClearFlags(RF_Standalone); };
	const FName FunctionName(TEXT("SendMessages"));
	auto* Graph = FBlueprintEditorUtils::CreateNewGraph(BP, FunctionName, UEdGraph::StaticClass(), K2::StaticClass());
	FBlueprintEditorUtils::AddFunctionGraph(BP, Graph, true, static_cast<UFunction*>(nullptr));
	TArray<UK2Node_FunctionEntry*> Entries;
	Graph->GetNodesOfClass(Entries);
	if (Entries.Num() != 1) return false;
	FGraphNodeCreator<UK2Node_CallFunction> LegacyCreator(*Graph);
	auto* Legacy = LegacyCreator.CreateNode();
	Legacy->SetFromFunction(UEFMessageLibrary::StaticClass()->FindFunctionByName(
		GET_FUNCTION_NAME_CHECKED(UEFMessageLibrary, BroadcastMessage)));
	LegacyCreator.Finalize();
	FGraphNodeCreator<UK2Node_EFPublishMessage> CheckedCreator(*Graph);
	auto* Checked = CheckedCreator.CreateNode();
	CheckedCreator.Finalize();
	const auto* Schema = GetDefault<K2>();
	for (UK2Node_CallFunction* Call : {Legacy, static_cast<UK2Node_CallFunction*>(Checked)})
	{
		auto* Channel = Call->FindPin(TEXT("Channel"));
		if (!Channel || !Call->FindPin(TEXT("Payload")) || !Call->FindPin(TEXT("WorldContextObject"))) return false;
		Schema->TrySetDefaultValue(*Channel, FString::Printf(TEXT("(TagName=\"%s\")"), *Tag.ToString()));
	}
	if (!Schema->TryCreateConnection(Entries[0]->FindPin(K2::PN_Then), Legacy->GetExecPin()) ||
		!Schema->TryCreateConnection(Legacy->GetThenPin(), Checked->GetExecPin())) return false;
	TestTrue(TEXT("Static channel metadata"), Checked->GetNodeTitle(ENodeTitleType::FullTitle).ToString().Contains(TEXT("Signal")));
	FKismetEditorUtilities::CompileBlueprint(BP, EBlueprintCompileOptions::SkipSave | EBlueprintCompileOptions::SkipFiBSearchMetaUpdate);
	if (!TestTrue(TEXT("Compile old and new calls"), BP->GeneratedClass && BP->Status != BS_Error)) return false;

	EFTest::FScopedGameInstance Game;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus || !Game.GetWorld()) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	auto* Actor = Game.GetWorld()->SpawnActor<AActor>(BP->GeneratedClass);
	auto* Function = Actor ? Actor->FindFunction(FunctionName) : nullptr;
	if (!Function || Function->ParmsSize) return false;
	int32 Exact = 0, Partial = 0, All = 0;
	auto Listener = Bus->RegisterListener(Tag, [&](FGameplayTag, const FInstancedStruct&) { ++Exact; });
	auto Parent = Bus->RegisterListener(Tag.RequestDirectParent(), [&](FGameplayTag, const FInstancedStruct&) { ++Partial; },
		EEFMessageMatch::PartialMatch);
	const auto Observer = Bus->OnAnyMessage.AddLambda([&](FGameplayTag Actual, const FInstancedStruct&) { if (Tag == Actual) ++All; });
	{
		FEditorScriptExecutionGuard Guard;
		Actor->ProcessEvent(Function, nullptr);
	}
	TestTrue(TEXT("Both Blueprint nodes deliver once"), Exact == 2 && Partial == 2 && All == 2);
	Bus->BroadcastMessage(Tag, FInstancedStruct());
	TestTrue(TEXT("Native publication shares the path"), Exact == 3 && Partial == 3 && All == 3);
	Listener.Unregister();
	Parent.Unregister();
	Bus->OnAnyMessage.Remove(Observer);
	return true;
}
#endif
