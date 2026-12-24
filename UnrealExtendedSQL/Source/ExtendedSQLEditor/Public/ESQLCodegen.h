// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Commandlets/Commandlet.h"
#include "ESQLMapping.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESQLCodegen.generated.h"

class UBlueprint;
class UEdGraphNode;

/** One place that runs a named query or command: a node of a Blueprint, or a generated C++ struct. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLUse
{
	GENERATED_BODY()

	/** The Blueprint or the level, or the path of the struct. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FSoftObjectPath Asset;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString Graph;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString Title;
	/** Null for a struct. */
	TWeakObjectPtr<UEdGraphNode> Node;
};

/** Native and Editor Utility access to generated contracts. Profiles come from Extended SQL Cooking. */
UCLASS()
class EXTENDEDSQLEDITOR_API UESQLCodegen final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Refresh the Blueprint action menu after publishing a new profile or contract. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Generation")
	static void RefreshSQLNodes();

	/** Preview the complete generated header before adding it to a C++ module. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Generation")
	static bool PreviewSQLHeader(const FString& ProfileId, const FString& HeaderName, FString& Source, FString& Error);

	/** Writes a new header under the project's Source directory. Replacing a generated file requires explicit opt-in. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Generation")
	static bool GenerateSQLHeader(const FString& ProfileId, const FString& OutputFile, FString& Error, bool bReplaceGenerated = false);

	/** Scan Blueprint assets and loaded generated native bindings. Dynamic calls remain review notes. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Generation")
	static bool ValidateSQLUsage(TArray<FString>& Errors, TArray<FString>& Notes, bool bValidateSources = true);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Generation")
	static bool CheckSQLBlueprint(UBlueprint* Blueprint, TArray<FString>& Errors, TArray<FString>& Notes);

	/** Every node and generated struct that names this query or command, in Blueprints of the game and its plugins.
	 * Also finds a contract that is no longer registered. Names that a graph computes cannot be found. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Generation")
	static bool FindSQLUses(const FString& ProfileId, const FString& ContractId, TArray<FESQLUse>& Uses, FString& Error);

	/** Inspect a reflected struct against the named input or output fields without executing SQL. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Generation", meta=(AutoCreateRefTerm="Options"))
	static bool CheckSQLStruct(const FString& ProfileId, const FString& ContractId, UScriptStruct* StructType,
		bool bInputs, const FESQLMappingOptions& Options, FString& Error);
};

/** -run=ESQLGenerateBindings -Profile=expedition -Output=Source/MyGame/ExpeditionSQL.h [-ReplaceGenerated] */
UCLASS()
class EXTENDEDSQLEDITOR_API UESQLGenerateBindingsCommandlet final : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
