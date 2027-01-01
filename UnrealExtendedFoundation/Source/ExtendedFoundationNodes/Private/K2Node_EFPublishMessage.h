// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "K2Node_CallFunction.h"
#include "K2Node_EFPublishMessage.generated.h"

/** A regular runtime function call with additional checks before wildcard nodes expand. */
UCLASS()
class UK2Node_EFPublishMessage final : public UK2Node_CallFunction
{
	GENERATED_BODY()
public:
	virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& Registrar) const override;
	virtual FText GetMenuCategory() const override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual void AllocateDefaultPins() override;
	virtual void EarlyValidation(FCompilerResultsLog& MessageLog) const override;
};
