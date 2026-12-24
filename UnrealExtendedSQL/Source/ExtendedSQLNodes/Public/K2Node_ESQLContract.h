// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLContractPins.h"
#include "K2Node_AsyncAction.h"
#include "K2Node_ESQLContract.generated.h"

namespace ESQL::Bindings
{
	struct FEntry
	{
		FString Profile, Json;
		FDeclaredContract Shape;
	};

	/** Called from the editor module to include unsaved source-directory settings. */
	EXTENDEDSQLNODES_API void SetDirectorySource(TFunction<TArray<FString>()> Source);
	EXTENDEDSQLNODES_API bool Discover(TArray<FEntry>& Out, FString& Error);
	EXTENDEDSQLNODES_API FString Signature(const FDeclaredContract& Shape);
}

/** One action per registered contract, expanded to ordinary runtime calls during compilation. */
UCLASS()
class EXTENDEDSQLNODES_API UK2Node_ESQLContract final : public UK2Node_AsyncAction
{
	GENERATED_BODY()

public:
	void Configure(const ESQL::Bindings::FEntry& Entry);
	bool CheckBinding(const TArray<ESQL::Bindings::FEntry>& Entries, FString& Error) const;
	const FString& GetProfileId() const { return ProfileId; }
	const FString& GetContractId() const { return ContractId; }

	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetMenuCategory() const override;
	virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& Registrar) const override;
	virtual FBlueprintNodeSignature GetSignature() const override;
	virtual void AllocateDefaultPins() override;
	virtual void ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph) override;

private:
	UPROPERTY()
	FString ProfileId;
	UPROPERTY()
	FString ContractId;
	/** The title that the contract gave when the node was placed. */
	UPROPERTY()
	FString Title;
	/** Serialized pin schema keeps existing links inspectable after deletion or incompatible changes. */
	UPROPERTY()
	FString Declaration;
};
