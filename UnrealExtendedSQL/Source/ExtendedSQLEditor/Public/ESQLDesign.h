// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESQLRowRef.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESQLDesign.generated.h"

namespace ESQL::Properties { struct FCatalog; }

/** Exact comparison on the stored value or a nested JSON field. With no test value, match non-null fields. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLRowFilter
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	FString Column;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	FString JsonPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	FString Value;

	/** Enable this for an explicit empty string comparison. Nonempty values imply equality. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	bool bMatchEmptyString = false;
};

/** An optional additional rule for checking a draft. Persist rules in columns/<table>.json. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLRelationshipRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	FString Table;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	FString Column;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	FString TargetTable;

	/** Empty for a regular column. Use [*] to visit every element in a JSON array. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	FString JsonPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	bool bOptional = false;

	/** Rules sharing a nonempty graph name must form an acyclic graph. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	FString Graph;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL", meta=(ClampMin="0"))
	int32 MaxDepth = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL", meta=(ClampMin="0"))
	int32 MaxChildren = 0;

	/** If any roots are given, every row must be reachable from at least one. Text keys only here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ExtendedSQL")
	TArray<FString> Roots;
};

/** A synchronous, immutable view of one workbench revision. No open database handles. */
UCLASS(BlueprintType, Transient)
class EXTENDEDSQLEDITOR_API UESQLDesignSnapshot final : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category="ExtendedSQL|Design")
	int32 GetRowCount(const FString& Table) const;

	/** Cell type is null, text, blob, integer or real. Value is exact text or hex for blobs. */
	UFUNCTION(BlueprintPure, Category="ExtendedSQL|Design")
	bool GetCell(const FString& Table, int32 RowIndex, const FString& Column, FString& Type, FString& Value) const;

	UFUNCTION(BlueprintCallable, Category="ExtendedSQL|Design")
	TArray<FESQLRowRef> GetFilteredRows(const FString& Table, const FESQLRowFilter& Filter) const;

private:
	friend class UESQLDesignLibrary;
	friend class UESQLSimulation;
	friend class UESQLTablePanel;
	TSharedPtr<const ESQL::Properties::FCatalog> Catalog;
};

/** Override Prepare and Trial to test project rules. Each input gets a separate instance. */
UCLASS(Blueprintable, BlueprintType)
class EXTENDEDSQLEDITOR_API UESQLSimulation : public UObject
{
	GENERATED_BODY()

public:
	/** The default simulator draws primary keys uniformly or using the specified numeric weight column. */
	UFUNCTION(BlueprintNativeEvent, Category="ExtendedSQL|Design")
	bool Prepare(UESQLDesignSnapshot* Snapshot, const FString& Table, const FString& WeightColumn, FString& Error);

	UFUNCTION(BlueprintNativeEvent, Category="ExtendedSQL|Design")
	bool Trial(int32 TrialIndex, int32 TrialSeed, FString& Outcome, FString& Error);

private:
	TArray<FString> Keys;
	TArray<double> Cumulative;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLSimulationOutcome
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	FString Outcome;

	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	int32 DraftCount = 0;

	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	double DraftPercent = 0;

	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	int32 BaselineCount = 0;

	UPROPERTY(BlueprintReadOnly, Category="ExtendedSQL")
	double BaselinePercent = 0;
};

UCLASS()
class EXTENDEDSQLEDITOR_API UESQLDesignLibrary final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Use the directories of an initialized workbench. These functions are available in Editor Utility Blueprints. */
	UFUNCTION(BlueprintCallable, Category="ExtendedSQL|Design")
	static UESQLDesignSnapshot* LoadSQLDraft(const FString& SourceDirectory, const FString& WorkDirectory, FString& Error);

	UFUNCTION(BlueprintCallable, Category="ExtendedSQL|Design", meta=(AutoCreateRefTerm="AdditionalRules"))
	static bool ValidateSQLRelationships(const FString& SourceDirectory, const FString& WorkDirectory,
		const TArray<FESQLRelationshipRule>& AdditionalRules, FString& Report);

	/** Up to 100,000 trials. Comparison uses the retained workbench base and identical trial seeds. */
	UFUNCTION(BlueprintCallable, Category="ExtendedSQL|Design")
	static bool RunSQLSimulation(const FString& SourceDirectory, const FString& WorkDirectory,
		const FString& Table, TSubclassOf<UESQLSimulation> Simulation, const FString& WeightColumn,
		int32 Iterations, int32 Seed, bool bCompareBaseline, TArray<FESQLSimulationOutcome>& Outcomes, FString& Error);
};

