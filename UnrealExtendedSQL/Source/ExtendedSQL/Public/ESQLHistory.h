// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESQLStatement.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESQLHistory.generated.h"

struct FESQLDelta;

/** A copy of a committed change. An absent row is an empty array, SQL NULL is a typed value. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLChange
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString Table;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FESQLKey Key;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FESQLValue> Before;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	TArray<FESQLValue> After;

	/** Bit 63 covers all columns from index 63 onwards. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 Mask = 0;

	static FESQLChange FromDelta(const FESQLDelta& Delta);
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLHistoryEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 Revision = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 Ticket = 0;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString Command;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FESQLChange Change;
};

UCLASS()
class EXTENDEDSQL_API UESQLHistoryLibrary final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Start a fresh history of up to 4096 row changes. Zero stops capture and clears the buffer. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(WorldContext="WorldContextObject", DisplayName="Set SQL History Capacity"))
	static bool SetCapacity(UObject* WorldContextObject, const FString& ProfileId, int32 MaxEntries = 256);

	/** Read recent history, newest first. Leave Table empty to include all tracked tables. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(WorldContext="WorldContextObject", DisplayName="Get SQL Change History", AutoCreateRefTerm="Table"))
	static TArray<FESQLHistoryEntry> GetHistory(UObject* WorldContextObject, const FString& ProfileId,
		const FString& Table, int32 MaxEntries = 100);

	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(WorldContext="WorldContextObject", DisplayName="Clear SQL Change History"))
	static bool ClearHistory(UObject* WorldContextObject, const FString& ProfileId);

	/** Column names in the same order as Before and After, including tracked-only tables. */
	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(WorldContext="WorldContextObject", DisplayName="Get SQL Change Columns"))
	static TArray<FString> GetColumns(UObject* WorldContextObject, const FString& ProfileId, const FString& Table);
};
