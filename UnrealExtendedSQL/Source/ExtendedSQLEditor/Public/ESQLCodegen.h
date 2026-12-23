// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Commandlets/Commandlet.h"
#include "ESQLMapping.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESQLCodegen.generated.h"

class UBlueprint;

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
