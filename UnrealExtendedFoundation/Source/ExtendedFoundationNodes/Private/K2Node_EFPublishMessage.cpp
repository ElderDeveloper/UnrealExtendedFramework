// Copyright Moon Punch Games. All Rights Reserved.

#include "K2Node_EFPublishMessage.h"
#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintNodeSpawner.h"
#include "EdGraphSchema_K2.h"
#include "KismetCompiler.h"
#include "Messages/EFMessageCatalog.h"
#include "Messages/EFMessageLibrary.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, ExtendedFoundationNodes)

namespace EFMessageNode
{
	static const FEFMessageContract* Literal(const UEdGraphPin* Tag)
	{
		if (!Tag || !Tag->LinkedTo.IsEmpty() || Tag->DefaultValue.IsEmpty()) return nullptr;
		FGameplayTag Channel;
		if (!FGameplayTag::StaticStruct()->ImportText(*Tag->DefaultValue, &Channel, nullptr, PPF_None, GWarn,
			TEXT("GameplayTag"))) return nullptr;
		return EFMessages::Find(Channel.GetTagName());
	}

	static const UScriptStruct* StaticPayload(const UEdGraphPin& Pin)
	{
		if (Pin.LinkedTo.Num() != 1) return nullptr;
		const auto* Make = Cast<UK2Node_CallFunction>(Pin.LinkedTo[0]->GetOwningNode());
		if (!Make || !Make->GetTargetFunction() || Make->GetTargetFunction()->GetFName() != TEXT("MakeInstancedStruct")) return nullptr;
		for (const auto* Input : Make->Pins)
			if (Input && Input->Direction == EGPD_Input && Input->PinType.PinCategory == UEdGraphSchema_K2::PC_Struct)
				return Cast<UScriptStruct>(Input->PinType.PinSubCategoryObject.Get());
		return nullptr;
	}
}

void UK2Node_EFPublishMessage::GetMenuActions(FBlueprintActionDatabaseRegistrar& Registrar) const
{
	if (Registrar.IsOpenForRegistration(GetClass()))
		Registrar.AddBlueprintAction(GetClass(), UBlueprintNodeSpawner::Create(GetClass()));
}

FText UK2Node_EFPublishMessage::GetMenuCategory() const
{
	return NSLOCTEXT("EFMessages", "Category", "Extended Framework|Messages");
}

void UK2Node_EFPublishMessage::AllocateDefaultPins()
{
	FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(UEFMessageLibrary, TryBroadcastMessage), UEFMessageLibrary::StaticClass());
	Super::AllocateDefaultPins();
}

FText UK2Node_EFPublishMessage::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	const auto* Contract = EFMessageNode::Literal(FindPin(TEXT("Channel")));
	const FText Title = NSLOCTEXT("EFMessages", "Publish", "Publish Checked Message");
	if (!Contract || TitleType == ENodeTitleType::MenuTitle) return Title;
	const auto* Type = Contract->Resolve ? Contract->Resolve() : nullptr;
	return FText::FromString(FString::Printf(TEXT("%s\n%s · %s · %s"), *Title.ToString(),
		Type ? *Type->GetName() : TEXT("Signal"), Contract->bAuthorityOnly ? TEXT("Authority") : TEXT("Local"),
		Contract->bAllowEmpty ? TEXT("Optional") : TEXT("Required")));
}

void UK2Node_EFPublishMessage::EarlyValidation(FCompilerResultsLog& MessageLog) const
{
	Super::EarlyValidation(MessageLog);
	const auto* Contract = EFMessageNode::Literal(FindPin(TEXT("Channel")));
	const auto* Payload = FindPin(TEXT("Payload"));
	if (!Contract || !Payload) return; // Dynamic tags and existing project channels use runtime validation.
	const auto* Type = EFMessageNode::StaticPayload(*Payload);
	if ((Type && !Contract->Accepts(Type)) || (Payload->LinkedTo.IsEmpty() && !Contract->bAllowEmpty))
		MessageLog.Error(TEXT("@@ requires a payload matching the selected Foundation channel."), this);
}
