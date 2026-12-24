// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLMakeSampleCommandlet.h"

#include "ESQLExpedition.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/SaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "K2Node_AsyncAction.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Event.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"

namespace
{
	template<class T, class F>
	T* Node(UEdGraph* Graph, int32 X, int32 Y, F Configure)
	{
		FGraphNodeCreator<T> Creator(*Graph);
		T* Created = Creator.CreateNode();
		Created->NodePosX = X;
		Created->NodePosY = Y;
		Configure(Created);
		Creator.Finalize();
		return Created;
	}
}

int32 UESQLMakeSampleCommandlet::Main(const FString& Params)
{
	// No binary asset in source control and no overwriting an edited graph.
	const bool bBlank = FParse::Param(*Params, TEXT("Blank"));
	const FString PackageName = bBlank ? TEXT("/Game/Starter/BP_Starter") : TEXT("/Game/Probe/BP_Expedition");
	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	if (!FPaths::FileExists(FPaths::ProjectDir() / TEXT(".esql-acceptance-host")) || FPaths::FileExists(Filename))
	{
		UE_LOG(LogTemp, Error, TEXT("Generate the sample only in a fresh, prepared ESQLProbe host."));
		return 1;
	}
	UPackage* Package = CreatePackage(*PackageName);
	UBlueprint* BP = FKismetEditorUtilities::CreateBlueprint(bBlank ? AGameModeBase::StaticClass() : AESQLExpedition::StaticClass(),
		Package, *FPackageName::GetShortName(PackageName), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	UEdGraph* Graph = BP ? FBlueprintEditorUtils::FindEventGraph(BP) : nullptr;
	if (!Graph) return 2;
	const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
	auto* Start = Node<UK2Node_Event>(Graph, -760, 672, [bBlank](UK2Node_Event* N)
	{
		if (bBlank) N->EventReference.SetExternalMember(TEXT("ReceiveBeginPlay"), AActor::StaticClass());
		else N->EventReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(AESQLExpedition, ListMissions), AESQLExpedition::StaticClass());
		N->bOverrideFunction = true;
	});
	auto Call = [Graph](UClass* Owner, FName Function, int32 X, int32 Y)
	{
		return Node<UK2Node_CallFunction>(Graph, X, Y, [&](UK2Node_CallFunction* N)
		{
			N->SetFromFunction(Owner->FindFunctionByName(Function));
		});
	};
	auto* Bind = Call(UESQLRead::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLRead, BindInteger), -350, 850);
	auto* Query = Node<UK2Node_AsyncAction>(Graph, 0, 672, [](UK2Node_AsyncAction* N)
	{
		N->InitializeProxyFromFunction(UESQLRead::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UESQLRead, ReadNamed)));
	});
	auto Link = [Schema](UK2Node* A, FName Output, UK2Node* B, FName Input)
	{
		UEdGraphPin* From = A->FindPin(Output, EGPD_Output);
		UEdGraphPin* To = B->FindPin(Input, EGPD_Input);
		if (From && To && Schema->TryCreateConnection(From, To)) return true;
		UE_LOG(LogTemp, Error, TEXT("Cannot connect %s to %s"), *Output.ToString(), *Input.ToString());
		return false;
	};
	auto Set = [Schema](UK2Node* N, FName Input, const TCHAR* Value)
	{
		UEdGraphPin* Pin = N->FindPin(Input, EGPD_Input);
		if (!Pin) return false;
		Schema->TrySetDefaultValue(*Pin, Value);
		return Pin->DefaultValue.Equals(Value);
	};
	if (!Set(Bind, TEXT("Name"), TEXT("minimum")) ||
		!Link(Bind, UEdGraphSchema_K2::PN_ReturnValue, Query, TEXT("Inputs"))) return 3;
	if (bBlank)
	{
		// Leave a regular save-game receipt on the success pin only. No host classes in either asset.
		const FString ReceiptPath = TEXT("/Game/Starter/BP_Receipt");
		const FString ReceiptFile = FPackageName::LongPackageNameToFilename(ReceiptPath, FPackageName::GetAssetPackageExtension());
		if (FPaths::FileExists(ReceiptFile)) return 6;
		UPackage* ReceiptPackage = CreatePackage(*ReceiptPath);
		UBlueprint* Receipt = FKismetEditorUtilities::CreateBlueprint(USaveGame::StaticClass(), ReceiptPackage,
			TEXT("BP_Receipt"), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		if (!Receipt) return 6;
		FKismetEditorUtilities::CompileBlueprint(Receipt);
		FSavePackageArgs ReceiptArgs;
		ReceiptArgs.TopLevelFlags = RF_Public | RF_Standalone;
		if (!Receipt->GeneratedClass || !UPackage::SavePackage(ReceiptPackage, Receipt, *ReceiptFile, ReceiptArgs)) return 6;
		auto* Open = Call(UESQLRead::StaticClass(), GET_FUNCTION_NAME_CHECKED(UESQLRead, OpenMemory), -480, 580);
		auto* Create = Call(UGameplayStatics::StaticClass(), TEXT("CreateSaveGameObject"), 420, 590);
		auto* Save = Call(UGameplayStatics::StaticClass(), TEXT("SaveGameToSlot"), 810, 590);
		auto* Quit = Call(UKismetSystemLibrary::StaticClass(), TEXT("QuitGame"), 1180, 590);
		UEdGraphPin* ClassPin = Create->FindPinChecked(TEXT("SaveGameClass"));
		Schema->TrySetDefaultObject(*ClassPin, Receipt->GeneratedClass);
		auto Exec = [&](UK2Node* From, UK2Node* To)
		{
			return Link(From, UEdGraphSchema_K2::PN_Then, To, UEdGraphSchema_K2::PN_Execute);
		};
		if (!Set(Open, TEXT("ProfileId"), TEXT("starter")) || !Set(Bind, TEXT("Value"), TEXT("42")) ||
			!Set(Query, TEXT("ProfileId"), TEXT("starter")) || !Set(Query, TEXT("Query"), TEXT("answer")) ||
			!Set(Save, TEXT("SlotName"), TEXT("SQLVerified")) || !Exec(Start, Open) || !Exec(Open, Query) ||
			!Link(Query, TEXT("OnSuccess"), Create, UEdGraphSchema_K2::PN_Execute) ||
			!Link(Create, UEdGraphSchema_K2::PN_ReturnValue, Save, TEXT("SaveGameObject")) ||
			!Exec(Create, Save) || !Exec(Save, Quit)) return 7;
	}
	else
	{
		auto* Success = Call(AESQLExpedition::StaticClass(), GET_FUNCTION_NAME_CHECKED(AESQLExpedition, ReceiveMissions), 480, 656);
		auto* Failure = Call(AESQLExpedition::StaticClass(), GET_FUNCTION_NAME_CHECKED(AESQLExpedition, ReadFailed), 480, 900);
		if (!Set(Query, TEXT("ProfileId"), TEXT("expedition")) ||
			!Link(Start, TEXT("QueryName"), Query, TEXT("Query")) ||
			!Link(Start, UEdGraphSchema_K2::PN_Then, Query, UEdGraphSchema_K2::PN_Execute) ||
			!Link(Start, TEXT("Minimum"), Bind, TEXT("Value")) ||
			!Link(Query, TEXT("OnSuccess"), Success, UEdGraphSchema_K2::PN_Execute) ||
			!Link(Query, TEXT("Rows"), Success, TEXT("Rows")) ||
			!Link(Query, TEXT("OnFailure"), Failure, UEdGraphSchema_K2::PN_Execute)) return 3;
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	FKismetEditorUtilities::CompileBlueprint(BP);
	if (BP->Status != BS_UpToDate || !BP->GeneratedClass) return 4;
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, BP, *Filename, Args)) return 5;
	UE_LOG(LogTemp, Display, TEXT("ESQLMakeSample PASS. Generated and compiled %s."), *PackageName);
	return 0;
}
